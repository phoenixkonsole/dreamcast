/* The two picture processors for tiles, bitmaps and sprites. Nothing is painted point by point: a whole layer becomes one texture of the PowerVR,
 * in which only tiles that changed are made again, and each sprite becomes one. The four palettes of the DS are exactly the 1024 colours of the
 * palette memory of the PowerVR: a program that changes colours costs nothing.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "draw.h"

/* ---- the registers of each line, lines with the same ones together */
typedef struct { u32 dispcnt; u16 cnt[4], ofs[8]; s16 aff[2][4]; s32 ref[2][2]; u16 win[6], mosaic, blend, alpha, y; u16 bright, from, to; } Strip;
static Strip strips[2][192]; static int nstrips[2]; u8 ref_written[2], gpu_written[2];
static void take(const u8 *r, Strip *s) {
	memset(s, 0, sizeof *s); s->dispcnt = R32(r); memcpy(s->cnt, r + 8, 8); memcpy(s->ofs, r + 0x10, 16); memcpy(s->aff[0], r + 0x20, 8); memcpy(s->aff[1], r + 0x30, 8);
	memcpy(s->win, r + 0x40, 12); s->mosaic = 0; s->blend = R16(r + 0x50) & 0x3FFF; s->alpha = R16(r + 0x52) & 0x1F1F; s->y = R16(r + 0x54) & 31; s->bright = R16(r + 0x6C) & 0xC01F;
}
void gpu_line(int line) {
	static s32 ref[2][2][2]; static u8 raw[2][0x70];
	for (int e = 0; e < 2; e++) {
		const u8 *r = io9 + e * 0x1000; int fresh = !line || ref_written[e] || (gpu_written[e] && (memcmp(raw[e] + 8, r + 8, 0x68) || R32(raw[e]) != R32(r))); gpu_written[e] = 0;
		if (!fresh) { strips[e][nstrips[e] - 1].to = line + 1; continue; }
		if (line) { Strip *o = &strips[e][nstrips[e] - 1]; for (int b = 0; b < 2; b++) for (int k = 0; k < 2; k++) ref[e][b][k] = o->ref[b][k] + o->aff[b][k * 2 + 1] * (line - o->from); } else nstrips[e] = 0;
		for (int b = 0; b < 2; b++) for (int k = 0; k < 2; k++) if (!line || ref_written[e] >> (b * 2 + k) & 1) ref[e][b][k] = (s32)(R32(r + 0x28 + b * 16 + k * 4) << 4) >> 4;
		ref_written[e] = 0; memcpy(raw[e], r, 0x70); Strip *s = &strips[e][nstrips[e]++]; take(r, s); memcpy(s->ref, ref[e], sizeof s->ref); s->from = line; s->to = line + 1;
	}
}

/* ---- video memory as a layer sees it */
static inline const u8 *seen(const s8 *map, u32 mask, u32 a) { static const u8 none[0x4000]; int k = map[a >> 14 & mask]; return (k < 0 ? none : vram + k * 0x4000) + (a & 0x3FFF); }
static inline u32 gen_of(const u8 *p) { u32 o = p - vram; return o < VRAM_SIZE ? vram_gen[o >> 10] : 0; }
static u32 newest(const s8 *map, u32 mask, u32 a, u32 n) { u32 g = 0; for (u32 k = a & ~1023u; k < a + n; k += 1024) { u32 v = gen_of(seen(map, mask, k)); if (v > g) g = v; } return g; }
static u32 pages_of(const s8 *map, u32 mask, u32 a, u32 n) { u32 h = 5381; for (u32 k = a >> 14; k <= (a + n - 1) >> 14; k++) h = h * 33 + (u8)map[k & mask]; return h; }
static const u16 *ext_palette(const s8 *map, int slot, int obj) { int k = obj ? map[0] : map[slot >> 1]; static const u16 none[4096]; return k < 0 ? none : (const u16 *)(vram + k * 0x4000 + (obj ? 0 : (slot & 1) * 0x2000)); }

/* ---- layers that are textures already */
enum { K_TEXT, K_AFFINE, K_EXT, K_BITS8, K_BITS16, K_DIRECT };
typedef struct { u32 kind, map, tiles, pages; u16 w, h; u8 engine, deep, ext; s8 slot; } Key;
typedef struct { Key k; int tex; u32 built, used, xgen; u16 *was; } Layer;
#define LAYERS 20
static Layer layers[LAYERS]; static u32 picture_no;
static Layer *layer_get(const Key *k, int format) {
	Layer *old = NULL; for (int i = 0; i < LAYERS; i++) { Layer *l = &layers[i]; if (l->used && !memcmp(&l->k, k, sizeof *k)) { l->used = picture_no; return l; } if (!old || l->used < old->used) old = l; }
	if (old->used == picture_no) return NULL; if (old->used) { tex_free(old->tex); free(old->was); }
	memset(old, 0, sizeof *old); old->k = *k; old->tex = tex_new(k->w, k->h, format); if (old->tex < 0) { for (int i = 0; i < LAYERS; i++) if (layers[i].used && layers[i].used < picture_no) { tex_free(layers[i].tex); free(layers[i].was); layers[i].used = 0; } old->tex = tex_new(k->w, k->h, format); if (old->tex < 0) return NULL; }
	if (k->kind < K_BITS8) old->was = malloc(k->w * k->h / 64 * 2); old->used = picture_no; return old;
}
static void tile4(const u8 *s, u32 e, u8 *d) {      /* e: flips in bits 10 and 11, palette in 12 to 15 */
	static u8 order[4][64]; if (!order[1][0]) for (int f = 0; f < 4; f++) for (int i = 0; i < 64; i++) order[f][i] = TW((f & 1 ? 7 - i : i) & 7, (f & 2 ? 63 - i : i) >> 3);
	const u8 *o = order[e >> 10 & 3]; u32 p = e >> 8 & 0xF0;
	for (int y = 0; y < 8; y++, o += 8) { u32 v = R32(s + y * 4); if (!v) { for (int x = 0; x < 8; x++) d[o[x]] = 0; continue; } for (int x = 0; x < 8; x++, v >>= 4) { u32 c = v & 15; d[o[x]] = c ? c | p : 0; } }
}
static void tile8(const u8 *s, u32 e, u8 *d) { int fx = e & 0x400 ? 7 : 0, fy = e & 0x800 ? 7 : 0; for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) d[TW(x ^ fx, y ^ fy)] = s[y * 8 + x]; }
static u16 x_pal[16][256]; static u32 x_done;       /* the colours as the PowerVR wants them, for one layer or sprite */
static void tile_x(const u8 *s, u32 e, const u16 *pal, u16 *d) {
	static u8 order[4][64]; if (!order[1][0]) for (int f = 0; f < 4; f++) for (int i = 0; i < 64; i++) order[f][i] = TW((f & 1 ? 7 - i : i) & 7, (f & 2 ? 63 - i : i) >> 3);
	const u8 *o = order[e >> 10 & 3]; u16 *q = x_pal[e >> 12]; if (!(x_done >> (e >> 12) & 1)) { x_done |= 1u << (e >> 12); pal += (e >> 12) * 256; q[0] = 0; for (int i = 1; i < 256; i++) q[i] = swap_rb(pal[i] | 0x8000); }
	for (int y = 0; y < 16; y++, o += 4) { const u32 v = R32(s + y * 4); if (!v) { d[o[0]] = d[o[1]] = d[o[2]] = d[o[3]] = 0; continue; } d[o[0]] = q[v & 255]; d[o[1]] = q[v >> 8 & 255]; d[o[2]] = q[v >> 16 & 255]; d[o[3]] = q[v >> 24]; }
}
static int empty(const u8 *s) { for (int i = 0; i < 64; i += 8) if (R32(s + i) | R32(s + i + 4)) return 0; return 1; }
static int layer_tiles(Key *k) {                    /* text, affine and its extension; -1: no space */
	const s8 *map = v_bg[k->engine]; const u32 mask = 31; int cols = k->w / 8, rows = k->h / 8, size = k->deep ? 64 : 32; u32 mapn = k->kind == K_AFFINE ? cols * rows : cols * rows * 2, chars = k->kind == K_AFFINE ? 256 * 64 : 1024 * size;
	k->pages = pages_of(map, mask, k->map, mapn) * 31 + pages_of(map, mask, k->tiles, chars); Layer *l = layer_get(k, k->ext ? T_1555 : T_PAL8); if (!l) return -1;
	const u16 *pal = k->ext ? ext_palette(v_bgx[k->engine], k->slot, 0) : NULL; u32 xg = pal ? newest(v_bgx[k->engine], 1, k->slot * 0x2000, 0x2000) : 0; int all = !l->built || (pal && xg > l->built);
	if (!all && newest(map, mask, k->map, mapn) <= l->built && newest(map, mask, k->tiles, chars) <= l->built) return l->tex;
	u8 d[64] __attribute__((aligned(32))); u16 dx[64] __attribute__((aligned(32))); x_done = 0; u32 last = ~0u, clear = ~0u;      /* most are one and the same empty one */
	const u8 *page[4]; for (int i = 0; i < 4; i++) page[i] = seen(map, mask, k->tiles + i * 0x4000); const int drawn = !all && newest(map, mask, k->tiles, chars) <= l->built, text = k->kind == K_TEXT;      /* drawn: only the map may be another */
	for (int y = 0; y < rows; y++) for (int from = 0, n = text ? 32 : cols; from < cols; from += n) {
		/* a piece of a row of the map lies together */
		const u8 *m = seen(map, mask, k->map + (text ? (y & 31) * 64 + (from >> 5) * 2048 + (y >> 5) * (cols > 32 ? 4096 : 2048) : k->kind == K_AFFINE ? y * cols : y * cols * 2)); if (drawn && (k->kind == K_AFFINE ? gen_of(m) <= l->built : !memcmp(m, &l->was[y * cols + from], n * 2))) continue;
		for (int i = 0; i < n; i++) {
		const int x = from + i; const u32 e = k->kind == K_AFFINE ? m[i] : ((const u16 *)m)[i], so = (e & 1023) * size; const u8 *s = page[so >> 14] + (so & 0x3FFF); u16 *w = &l->was[y * cols + x]; if (*w == e && gen_of(s) <= l->built && l->built && (!all || (so == clear ? 1 : empty(s) ? clear = so, 1 : 0))) continue; *w = e; stats.tiles++;
		if (pal) { if (e != last) tile_x(s, e, pal, dx), last = e; tex_tile16(l->tex, x, y, dx); } else { if (k->deep) tile8(s, e, d); else tile4(s, e, d); tex_tile8(l->tex, x, y, d); }
	} }
	tex_done(); l->built = vram_time; return l->tex;
}
static int layer_bits(Key *k) {
	const s8 *map = v_bg[k->engine]; static const s8 whole[64] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
	int deep = k->kind != K_BITS8, rows = k->h / 8; u32 mask = 31, pitch = k->w << deep; if (k->kind == K_DIRECT) { map = whole; mask = 63; rows = 24; } k->pages = pages_of(map, mask, k->map, pitch * rows * 8);
	Layer *l = layer_get(k, deep ? T_1555 : T_PAL8); if (!l) return -1; int did = 0;
	for (int y = 0; y < rows; y++) {
		u32 a = k->map + y * 8 * pitch; if (l->built && newest(map, mask, a, pitch * 8) <= l->built) continue; did = 1; stats.tiles += k->w / 8;
		const u8 *row[8]; for (int i = 0; i < 8; i++) row[i] = seen(map, mask, a + i * pitch);      /* a row never lies in two pages */
		if (deep) { u32 d[32] __attribute__((aligned(32))); const u32 orr = k->kind == K_DIRECT ? 0x80008000 : 0; for (int x = 0; x < k->w / 8; x++) {
			for (int by = 0; by < 8; by += 2) { const u32 *p = (const u32 *)(row[by] + x * 16), *q = (const u32 *)(row[by + 1] + x * 16); for (int bx = 0; bx < 4; bx++) { u32 v = p[bx] | orr, w = q[bx] | orr; v = (v & 0x83E083E0) | (v & 0x001F001F) << 10 | (v >> 10 & 0x001F001F); w = (w & 0x83E083E0) | (w & 0x001F001F) << 10 | (w >> 10 & 0x001F001F); u32 *o = d + (TW(bx * 2, by) >> 1); o[0] = (v & 0xFFFF) | w << 16; o[1] = v >> 16 | (w & 0xFFFF0000); } }
			tex_tile16(l->tex, x, y, (u16 *)d); } }
		else { u8 d[64] __attribute__((aligned(32))); for (int x = 0; x < k->w / 8; x++) { for (int by = 0; by < 8; by++) { const u8 *p = row[by] + x * 8; for (int bx = 0; bx < 8; bx++) d[TW(bx, by)] = p[bx]; } tex_tile8(l->tex, x, y, d); } }
	}
	if (did) tex_done(); l->built = vram_time; return l->tex;
}

/* ---- polygons: everything that lies flat on a screen. Corners in points of the screen and of the texture */
typedef struct { float x, y, u, v; } Flat;
static const struct Place *at; static float z_now, z_step; static Look look; static u32 col, off; static float tw, th;
static int cut(const Flat *a, int n, Flat *b, int axis, float lim, int upper) {
	int m = 0; for (int i = 0; i < n; i++) { const Flat *p = &a[i], *q = &a[(i + 1) % n]; float s = ((const float *)p)[axis] - lim, t = ((const float *)q)[axis] - lim; if (upper) s = -s, t = -t; if (s >= 0) b[m++] = *p; if ((s > 0 && t < 0) || (s < 0 && t > 0)) { float k = s / (s - t); b[m].x = p->x + (q->x - p->x) * k; b[m].y = p->y + (q->y - p->y) * k; b[m].u = p->u + (q->u - p->u) * k; b[m++].v = p->v + (q->v - p->v) * k; } } return m;
}
static void flat(const Flat *p, int n) {            /* a convex polygon as one strip */
	if (n < 3) return; Corner *c = draw_room(n); int a = 1, b = n - 1; const float s = at->s, x = at->x, y = at->y, iw = 1 / tw, ih = 1 / th;
	for (int i = 0; i < n; i++) { const Flat *f = i ? i & 1 ? &p[a++] : &p[b--] : p; c[i].flags = i == n - 1 ? END : VERTEX; c[i].x = x + f->x * s; c[i].y = y + f->y * s; c[i].z = z_now; c[i].u = f->u * iw; c[i].v = f->v * ih; c[i].argb = col; c[i].oargb = off; }
	draw_done(n); stats.tris2d += n - 2;
}
/* x, y and the region of the screen; u = u0 + (x - x0) * ux + (y - y0) * uy. inside: only where the texture is */
static void area(float x0, float y0, float x1, float y1, float u0, float v0, float ux, float vx, float uy, float vy, int inside) {
	Flat a[12] = { { x0, y0, u0, v0 }, { x1, y0, u0 + (x1 - x0) * ux, v0 + (x1 - x0) * vx }, { x1, y1, u0 + (x1 - x0) * ux + (y1 - y0) * uy, v0 + (x1 - x0) * vx + (y1 - y0) * vy }, { x0, y1, u0 + (y1 - y0) * uy, v0 + (y1 - y0) * vy } }, b[12]; int n = 4;
	if (x1 <= x0 || y1 <= y0) return;
	if (inside) { n = cut(a, n, b, 2, 0, 0); n = cut(b, n, a, 2, tw, 1); n = cut(a, n, b, 3, 0, 0); n = cut(b, n, a, 3, th, 1); }
	flat(a, n);
}

/* ---- windows: what may be seen from x0 to x1 */
typedef struct { s16 x0, x1, y0, y1; u8 on; } Span;
/* inner: what shows within the shape of sprites that make a window. Their shape is laid on top of the finished picture, and all that belongs in it is drawn
 * once more, a little behind it and only where it is */
static int inner;
static int spans(const Strip *s, Span *o) {
	const int rest = inner ? s->win[5] >> 8 & 63 : s->win[5] & 63;
	int w = s->dispcnt >> 13 & 7, n = 0; if (!w || w == 4) { o[0] = (Span){ 0, 256, s->from, s->to, w == 4 ? rest : inner ? 0 : 63 }; return 1; }
	int ys[6], yn = 0; ys[yn++] = s->from; for (int i = 0; i < 2; i++) if (w >> i & 1) { int a = s->win[2 + i] >> 8, b = s->win[2 + i] & 255; if (a > s->from && a < s->to) ys[yn++] = a; if (b > s->from && b < s->to) ys[yn++] = b; } ys[yn++] = s->to;
	for (int i = 1; i < yn; i++) for (int k = i; k && ys[k] < ys[k - 1]; k--) { int t = ys[k]; ys[k] = ys[k - 1]; ys[k - 1] = t; }
	for (int i = 0; i + 1 < yn; i++) { int y = ys[i]; if (y == ys[i + 1]) continue; int xs[6], xn = 0, in[2]; xs[xn++] = 0;
		for (int k = 0; k < 2; k++) { int a = s->win[2 + k] >> 8, b = s->win[2 + k] & 255; in[k] = (w >> k & 1) && (a <= b ? y >= a && y < b : y >= a || y < b); if (in[k]) { int c = s->win[k] >> 8, d = s->win[k] & 255; if (!d && c) d = 256; xs[xn++] = c; xs[xn++] = d; } } xs[xn++] = 256;
		for (int p = 1; p < xn; p++) for (int k = p; k && xs[k] < xs[k - 1]; k--) { int t = xs[k]; xs[k] = xs[k - 1]; xs[k - 1] = t; }
		for (int p = 0; p + 1 < xn; p++) if (xs[p] < xs[p + 1]) { int x = xs[p], on = rest; for (int k = 1; k >= 0; k--) if (in[k]) { int c = s->win[k] >> 8, d = s->win[k] & 255; if (!d && c) d = 256; if (c <= d ? x >= c && x < d : x >= c || x < d) on = inner ? 0 : s->win[4] >> (k * 8) & 63; }
			if (n && o[n - 1].on == on && o[n - 1].y0 == y && o[n - 1].x1 == x) o[n - 1].x1 = xs[p + 1]; else o[n++] = (Span){ x, xs[p + 1], y, ys[i + 1], on }; } }
	return n;
}
/* colours and list for a layer with these effects; alpha: a sprite that wants to be seen through anyway */
static void effects_of(const Strip *s, int layer, int on, int forced);
static void effects(const Strip *s, int layer, int on, int forced) {
	effects_of(s, layer, on, forced); if (!inner) return; look.depth = F_BEHIND; look.write = 0; if (look.list == L_CUT) { look.list = L_BLEND; look.src = B_ALPHA; look.dst = B_REST; }
}
static void effects_of(const Strip *s, int layer, int on, int forced) {
	int mode = s->blend >> 6 & 3, first = s->blend >> layer & 1, a = s->alpha & 31, b = s->alpha >> 8 & 31; if (a > 16) a = 16; if (b > 16) b = 16;
	col = 0xFFFFFFFF; off = 0; look.offset = 0; look.list = L_CUT; look.src = B_ONE; look.dst = B_ZERO; look.depth = F_NEAR_OR_SAME; look.write = 1;
	if (!(on & 32) && !forced) return;
	if (forced || (mode == 1 && first)) { if (!(s->blend >> 8 & 63)) return; look.list = L_BLEND; look.src = B_ALPHA; look.dst = b == 16 ? B_ONE : B_REST; look.write = 0; col = (u32)(a * 255 / 16) << 24 | 0xFFFFFF; if (a == 16 && !b) { look.list = L_CUT; look.src = B_ONE; look.dst = B_ZERO; look.write = 1; } return; }
	if (mode > 1 && first) { int y = s->y > 16 ? 16 : s->y; if (!y) return; u32 k = (16 - y) * 255 / 16, q = y * 255 / 16; col = 0xFF000000 | k * 0x10101; if (mode == 2) { off = q * 0x10101; look.offset = 1; } }
}

/* ---- sprites */
typedef struct { u32 key, built, used; s16 tex; u8 w, h; u32 pages; } Sprite;
#define SPRITES 384
static Sprite sprites[SPRITES]; static u16 sprite_hash[512], sprite_next[SPRITES + 1];
static void sprites_rehash(void) { memset(sprite_hash, 0, sizeof sprite_hash); for (int i = 0; i < SPRITES; i++) if (sprites[i].used) { int h = (sprites[i].key * 2654435761u) >> 23; sprite_next[i + 1] = sprite_hash[h]; sprite_hash[h] = i + 1; } }
static Sprite *sprite_get(u32 key, int w, int h, int format) {
	int hh = (key * 2654435761u) >> 23; for (int i = sprite_hash[hh]; i; i = sprite_next[i]) { Sprite *s = &sprites[i - 1]; if (s->key == key && s->used) { s->used = picture_no; return s; } }
	Sprite *o = &sprites[0]; for (int i = 0; i < SPRITES; i++) { if (!sprites[i].used) { o = &sprites[i]; break; } if (sprites[i].used < o->used) o = &sprites[i]; } if (o->used == picture_no) return NULL; if (o->used) { tex_free(o->tex); o->used = 0; sprites_rehash(); }
	o->tex = tex_new(w, h, format); if (o->tex < 0) { for (int i = 0; i < SPRITES; i++) if (sprites[i].used && sprites[i].used < picture_no) { tex_free(sprites[i].tex); sprites[i].used = 0; } sprites_rehash(); o->tex = tex_new(w, h, format); if (o->tex < 0) return NULL; }
	o->key = key; o->built = 0; o->used = picture_no; o->w = w; o->h = h; int i = o - sprites; sprite_next[i + 1] = sprite_hash[hh]; sprite_hash[hh] = i + 1; return o;
}
static const u8 obj_w[3][4] = { { 8, 16, 32, 64 }, { 16, 32, 32, 64 }, { 8, 8, 16, 32 } }, obj_h[3][4] = { { 8, 16, 32, 64 }, { 8, 8, 16, 32 }, { 16, 32, 32, 64 } };
static Sprite *sprite_make(int e, u32 dispcnt, u16 a0, u16 a2, int w, int h) {
	int mode = a0 >> 10 & 3, deep = a0 >> 13 & 1, pal = a2 >> 12, tile = a2 & 1023, one = dispcnt >> 4 & 1, ext = deep && dispcnt >> 31; const s8 *map = v_obj[e]; u32 start, pitch, size = deep ? 64 : 32;
	if (mode == 3) { one = dispcnt >> 6 & 1; if (one) { start = tile << (7 + (dispcnt >> 22 & 1)); pitch = w * 2; } else { int wide = dispcnt >> 5 & 1; start = (tile & (wide ? 31 : 15)) * 16 + (tile & ~(wide ? 31 : 15)) * 128; pitch = wide ? 512 : 256; } }
	else if (one) { start = tile << (5 + (dispcnt >> 20 & 3)); pitch = w / 8 * size; } else { start = tile * 32; pitch = 1024; }
	u32 key = tile | (deep && !ext ? 0 : pal) << 10 | deep << 14 | (w == 8 ? 0 : w == 16 ? 1 : w == 32 ? 2 : 3) << 15 | (h == 8 ? 0 : h == 16 ? 1 : h == 32 ? 2 : 3) << 17 | (mode == 3) << 19 | ext << 20 | e << 21 | one << 22 | (dispcnt >> (mode == 3 ? 22 : 20) & 3) << 23 | 1u << 31;
	Sprite *s = sprite_get(key, w, h, mode == 3 || ext ? T_1555 : T_PAL8); if (!s) return NULL;
	u32 rows = mode == 3 ? h : h / 8, bytes = mode == 3 ? w * 2 : w / 8 * size, g = 0, pg = pages_of(map, 15, start, pitch * (rows - 1) + bytes); if (one || mode == 3) g = newest(map, 15, start, pitch * rows); else for (u32 y = 0; y < rows; y++) { u32 v = newest(map, 15, start + y * pitch, bytes); if (v > g) g = v; }
	if (ext) { u32 v = newest(&v_objx[e], 0, 0, 0x2000); if (v > g) g = v; }
	if (s->built && g <= s->built && pg == s->pages) return s; s->built = vram_time; s->pages = pg; stats.tiles += w * h / 64;
	u8 d[64] __attribute__((aligned(32))); u16 dx[64] __attribute__((aligned(32))); x_done = 0;
	for (int y = 0; y < h / 8; y++) for (int x = 0; x < w / 8; x++) {
		if (mode == 3) { for (int i = 0; i < 8; i++) { const u16 *p = (const u16 *)seen(map, 15, start + (y * 8 + i) * pitch + x * 16); for (int k = 0; k < 8; k++) dx[TW(k, i)] = swap_rb(p[k]); } tex_tile16(s->tex, x, y, dx); continue; }
		const u8 *p = seen(map, 15, start + y * pitch + x * size); if (ext) { tile_x(p, pal << 12, ext_palette(&v_objx[e], 0, 1), dx); tex_tile16(s->tex, x, y, dx); continue; } if (deep) tile8(p, 0, d); else tile4(p, pal << 12, d); tex_tile8(s->tex, x, y, d);
	}
	tex_done(); return s;
}
static int shot_of(u32 phys);
static int sprite_shot(int e, u32 dispcnt, u16 a2, float *u, float *v) {     /* a sprite made of a picture that the program took of its screen: the texture of that, and where in it */
	if ((dispcnt & 0x60) != 0x20) return -1; u32 start = (a2 & 31) * 16 + (a2 & 1023 & ~31) * 128; int pg = v_obj[e][start >> 14 & 15]; if (pg < 0) return -1;
	u32 phys = pg * 0x4000 + (start & 0x3FFF); int t = shot_of(phys & ~0x1FFFF); *u = (phys & 511) / 2; *v = (phys & 0x1FFFF) / 512; return t;
}
static s8 on_prio[2][5][129]; static int prio_n[2][5]; static u32 behind;      /* the fifth: those that make a window; behind: the colour where nothing is */
static void sort_sprites(int e) {
	const u16 *o = (const u16 *)(oam + e * 1024); for (int p = 0; p < 5; p++) prio_n[e][p] = 0;
	for (int i = 127; i >= 0; i--) { const u16 *a = o + i * 4; if ((a[0] >> 8 & 3) == 2 || (a[0] >> 14) == 3) continue; int p = (a[0] >> 10 & 3) == 2 ? 4 : a[2] >> 10 & 3; on_prio[e][p][prio_n[e][p]++] = i; }
}
static void draw_sprites(int e, int prio, const Strip *from, const Strip *to) {
	const u16 *o = (const u16 *)(oam + e * 1024); int n = 0; if (!prio_n[e][prio]) return;
	static Span many[192 * 5]; for (const Strip *s = from; s < to; s++) {
		int k = spans(s, many + n); if (!(s->dispcnt & 0x1000)) k = 0; for (int i = 0; i < k; i++) { Span *q = &many[n + i]; if (n + i && s > from && many[n + i - k].y1 == q->y0 && k && many[n + i - k].x0 == q->x0 && many[n + i - k].x1 == q->x1 && many[n + i - k].on == q->on && s->blend == s[-1].blend && s->alpha == s[-1].alpha && s->y == s[-1].y) { if (i == k - 1) { for (int j = 0; j < k; j++) many[n + j - k].y1 = many[n + j].y1; n -= k; } } else { i = k; } } n += k; if (n > 192 * 5 - 20) break; }
	for (int i = 0; i < prio_n[e][prio]; i++) {
		const u16 *a = o + on_prio[e][prio][i] * 4; int shape = a[0] >> 14, size = a[1] >> 14, w = obj_w[shape][size], h = obj_h[shape][size], y = a[0] & 255, x = (s16)(a[1] << 7) >> 7, rot = a[0] >> 8 & 1, twice = rot && a[0] & 0x200, mode = a[0] >> 10 & 3;
		int bw = w << twice, bh = h << twice; if (y >= 192 && y + bh <= 256) continue; if (y + bh > 256) y -= 256; if (x >= 256 || x + bw <= 0 || y >= 192) continue;
		float su = 0, sv = 0; int tex = mode == 3 && !rot ? sprite_shot(e, from->dispcnt, a[2], &su, &sv) : -1; tw = th = 256;
		if (tex < 0) { Sprite *s = sprite_make(e, from->dispcnt, a[0], a[2], w, h); if (!s) continue; tex = s->tex; tw = w; th = h; su = sv = 0; }
		z_now += z_step;
		float ux = 1, vx = 0, uy = 0, vy = 1, u0 = 0, v0 = 0;
		if (rot) { const s16 *m = (const s16 *)o + (a[1] >> 9 & 31) * 16 + 3; ux = m[0] / 256.f; uy = m[4] / 256.f; vx = m[8] / 256.f; vy = m[12] / 256.f; float cx = bw / 2, cy = bh / 2; u0 = w / 2 - cx * ux - cy * uy; v0 = h / 2 - cx * vx - cy * vy; }
		else { if (a[1] & 0x1000) { ux = -1; u0 = w; } if (a[1] & 0x2000) { vy = -1; v0 = h; } }
		const Strip *st = from; for (int k = 0; k < n; k++) { Span *q = &many[k]; if (!(q->on & 16) && (prio < 4 || !q->on)) continue; while (st + 1 < to && st->to <= q->y0) st++;
			int x0 = x < q->x0 ? q->x0 : x, x1 = x + bw > q->x1 ? q->x1 : x + bw, y0 = y < q->y0 ? q->y0 : y, y1 = y + bh > q->y1 ? q->y1 : y + bh; if (x0 >= x1 || y0 >= y1) continue;
			look.tex = tex; look.bank = e * 2 + 1; look.clamp_u = look.clamp_v = 1; effects(st, 4, q->on, mode == 1 || (mode == 3 && a[2] >> 12 < 15)); if (mode == 3) { if (!(a[2] >> 12)) continue; col = (col & 0xFFFFFF) | (u32)((a[2] >> 12) + 1) * 255 / 16 << 24; if (look.list == L_BLEND) look.dst = B_REST; }
			if (prio == 4) { look.list = L_CUT; look.src = B_ONE; look.dst = B_ZERO; look.write = 1; look.depth = F_NEAR_OR_SAME; look.offset = 1; col = 0xFF000000; off = behind & 0xFFFFFF; }
			draw_look(&look); area(x0, y0, x1, y1, su + u0 + (x0 - x) * ux + (y0 - y) * uy, sv + v0 + (x0 - x) * vx + (y0 - y) * vy, ux, vx, uy, vy, rot); }
	}
}

/* ---- a picture of a 3D scene or a whole screen that a program keeps in video memory: a texture takes its place */
static struct { int tex, bank; u32 built; } shot[4]; 
static int shot_of(u32 phys) { int b = phys >> 17; if (b > 3 || phys & 0x1FFFF || !shot[b].built) return -1; u32 g = 0; for (int i = 0; i < 96; i++) if (vram_gen[b * 128 + i] > g) g = vram_gen[b * 128 + i]; return g > shot[b].built ? -1 : shot[b].tex; }

/* ---- layers */
static int kind_of(const Strip *s, int e, int b) {  /* 0 nothing, 1 text, 2 affine, 3 extended, 4 3D, 5 large bitmap */
	int m = s->dispcnt & 7; if (!(s->dispcnt >> (8 + b) & 1)) return 0; if (b == 0 && !e && s->dispcnt & 8) return 4;
	static const u8 k[8][4] = { { 1, 1, 1, 1 }, { 1, 1, 1, 2 }, { 1, 1, 2, 2 }, { 1, 1, 1, 3 }, { 1, 1, 2, 3 }, { 1, 1, 3, 3 }, { 0, 0, 5, 0 }, { 0, 0, 0, 0 } }; return k[m][b];
}
static int same(const Strip *a, const Strip *b, int l) {
	if ((a->dispcnt ^ b->dispcnt) & 0x7FFFFFFF || a->cnt[l] != b->cnt[l] || a->ofs[l * 2] != b->ofs[l * 2] || a->ofs[l * 2 + 1] != b->ofs[l * 2 + 1] || memcmp(a->win, b->win, 12) || a->blend != b->blend || a->alpha != b->alpha || a->y != b->y) return 0;
	if (l < 2) return 1; const s16 *m = a->aff[l - 2]; return !memcmp(m, b->aff[l - 2], 8) && b->ref[l - 2][0] == a->ref[l - 2][0] + m[1] * (b->from - a->from) && b->ref[l - 2][1] == a->ref[l - 2][1] + m[3] * (b->from - a->from);
}
static void draw_layer(int e, int b, const Strip *s, int to) {
	int kind = kind_of(s, e, b), c = s->cnt[b], sz = c >> 14, inside = 0, t = -1; if (!kind) return; Key k; memset(&k, 0, sizeof k); k.engine = e; k.slot = -1; u32 wide = e ? 0 : (s->dispcnt >> 27 & 7) << 16, deepc = e ? 0 : (s->dispcnt >> 24 & 7) << 16; Strip one = *s; one.to = to; Span sp[24]; int n = spans(&one, sp);
	z_now += z_step;
	if (kind == 4 && inner) return;
	if (kind == 4) { extern u32 gx_mul, gx_add; for (int i = 0; i < n; i++) if (sp[i].on & 1) { effects(s, 0, sp[i].on & ((s->blend >> 6 & 3) > 1 ? 63 : 31), 0); gx_mul = col; gx_add = off; gx_draw(at, sp[i].x0, sp[i].y0, sp[i].x1, sp[i].y1, -((s16)(s->ofs[0] << 7) >> 7), z_now); } gx_mul = 0xFFFFFFFF; gx_add = 0; z_now = 1e5f; z_step = 1e3f; return; }
	if (kind == 1) { k.kind = K_TEXT; k.map = (c >> 8 & 31) * 2048 + wide; k.tiles = (c >> 2 & 15) * 0x4000 + deepc; k.w = sz & 1 ? 512 : 256; k.h = sz & 2 ? 512 : 256; k.deep = c >> 7 & 1; if (k.deep && s->dispcnt >> 30 & 1) { k.ext = 1; k.slot = b < 2 && c & 0x2000 ? b + 2 : b; } t = layer_tiles(&k); }
	else if (kind == 2) { k.kind = K_AFFINE; k.map = (c >> 8 & 31) * 2048 + wide; k.tiles = (c >> 2 & 15) * 0x4000 + deepc; k.w = k.h = 128 << sz; k.deep = 1; t = layer_tiles(&k); }
	else if (kind == 5) { k.kind = K_BITS8; k.w = sz & 1 ? 1024 : 512; k.h = sz & 1 ? 512 : 1024; t = layer_bits(&k); }
	else if (!(c & 0x80)) { k.kind = K_EXT; k.map = (c >> 8 & 31) * 2048 + wide; k.tiles = (c >> 2 & 15) * 0x4000 + deepc; k.w = k.h = 128 << sz; k.deep = 1; if (s->dispcnt >> 30 & 1) { k.ext = 1; k.slot = b; } t = layer_tiles(&k); }
	else { static const u16 w[4] = { 128, 256, 512, 512 }, h[4] = { 128, 256, 256, 512 }; k.kind = c & 4 ? K_BITS16 : K_BITS8; k.map = (c >> 8 & 31) * 0x4000; k.w = w[sz]; k.h = h[sz]; int pg = v_bg[e][k.map >> 14 & 31]; if (k.kind == K_BITS16 && sz == 1 && pg >= 0) t = shot_of(pg * 0x4000); if (t < 0) t = layer_bits(&k); }
	if (t < 0) return; look.tex = t; look.bank = e * 2; tw = k.w; th = k.h; look.clamp_u = look.clamp_v = 0; if (kind > 1 && !(c & 0x2000)) { inside = 1; look.clamp_u = look.clamp_v = 1; }
	for (int i = 0; i < n; i++) { Span *q = &sp[i]; if (!(q->on >> b & 1)) continue; effects(s, b, q->on, 0); draw_look(&look);
		if (kind == 1) { float u = (s->ofs[b * 2] & 511) % k.w + q->x0, v = ((s->ofs[b * 2 + 1] & 511) + q->y0) % k.h; area(q->x0, q->y0, q->x1, q->y1, u, v, 1, 0, 0, 1, 0); }
		else { const s16 *m = s->aff[b - 2]; const s32 *r = s->ref[b - 2]; float f = 1 / 256.f, dy = q->y0 - s->from, u = (r[0] + m[1] * dy + m[0] * q->x0) * f, v = (r[1] + m[3] * dy + m[2] * q->x0) * f; area(q->x0, q->y0, q->x1, q->y1, u, v, m[0] * f, m[2] * f, m[1] * f, m[3] * f, inside); } }
}
static void plain_box(int y0, int y1, u32 c, int list) { look.tex = -1; look.list = list; look.src = list == L_OPAQUE ? B_ONE : B_ALPHA; look.dst = list == L_OPAQUE ? B_ZERO : B_REST; look.write = list == L_OPAQUE; look.depth = F_NEAR_OR_SAME; look.offset = 0; col = c; off = 0; tw = th = 1; draw_look(&look); area(0, y0, 256, y1, 0, 0, 0, 0, 0, 0, 0); }
static u32 rgb(u16 v) { return 0xFF000000 | (v & 31) * 255 / 31 << 16 | (v >> 5 & 31) * 255 / 31 << 8 | (v >> 10 & 31) * 255 / 31; }
static void engine(int e, int shown) {              /* the whole screen; shown 0: for a capture, without the brightness of it */
	memset(&look, 0, sizeof look); look.smooth = smooth_all; look.texalpha = 1; z_now = 1e-6f; z_step = 1e-8f; int n = nstrips[e]; Strip *s = strips[e]; const u16 *pal = (const u16 *)(palette + e * 1024);
	int power = e ? IO9(0x304) >> 9 & 1 : IO9(0x304) >> 1 & 1;
	for (int i = 0, k; i < n; i = k) {
		int mode = s[i].dispcnt >> 16 & 3; if (e) mode &= 1; if (!shown) mode = 1; if (!power) mode = 4; else if (s[i].dispcnt & 0x80 && mode == 1) mode = 0;
		for (k = i + 1; k < n && !((s[k].dispcnt ^ s[i].dispcnt) & 0xFF0B00FF); k++) ; int y0 = s[i].from, y1 = s[k - 1].to;
		if (mode == 1) {
			u32 back = rgb(pal[0]); for (int q = i; q < k; q++) if (s[q].blend & 0x20 && s[q].blend >> 7) { int y = s[q].y > 16 ? 16 : s[q].y, up = (s[q].blend >> 6 & 3) == 2; u32 r = 0xFF000000; for (int j = 0; j < 24; j += 8) { int v = back >> j & 255; r |= (u32)(up ? v + (255 - v) * y / 16 : v - v * y / 16) << j; } plain_box(s[q].from, s[q].to, r, L_OPAQUE); } else { int j = q; while (j + 1 < k && !(s[j + 1].blend & 0x20 && s[j + 1].blend >> 7)) j++; plain_box(s[q].from, s[j].to, back, L_OPAQUE); q = j; }
			again: for (int p = 3; p >= 0; p--) { for (int b = 3; b >= 0; b--) for (int a = i, z; a < k; a = z) { for (z = a + 1; z < k && same(&s[a], &s[z], b); z++) ; if ((s[a].cnt[b] & 3) == p) draw_layer(e, b, &s[a], s[z - 1].to); }
				draw_sprites(e, p, &s[i], &s[k]); }
			if (inner) { inner = 0; z_now *= 1.02f; z_step = z_now * 1e-2f; } else if (s[i].dispcnt >> 12 & 8 && prio_n[e][4]) { inner = 1; behind = back; float z = z_now * 1.01f; z_now *= 1.02f; z_step = 0; draw_sprites(e, 4, &s[i], &s[k]); z_now = z; goto again; }
		} else if (mode == 2) {
			Key q; memset(&q, 0, sizeof q); q.kind = K_DIRECT; q.slot = -1; q.map = (s[i].dispcnt >> 18 & 3) * 0x20000; q.w = q.h = 256; int t = shot_of(q.map); if (t < 0) t = layer_bits(&q);
			if (t >= 0) { look.tex = t; look.list = L_OPAQUE; look.src = B_ONE; look.dst = B_ZERO; look.write = 1; look.depth = F_NEAR_OR_SAME; look.offset = 0; look.clamp_u = look.clamp_v = 1; look.texalpha = 0; col = 0xFFFFFFFF; tw = th = 256; draw_look(&look); area(0, y0, 256, y1, 0, y0, 1, 0, 0, 1, 0); look.texalpha = 1; }
		} else plain_box(y0, y1, mode == 4 ? 0xFF000000 : 0xFFFFFFFF, L_OPAQUE);
	}
	if (shown) { z_now = 1e8f; for (int i = 0, k; i < n; i = k) { for (k = i + 1; k < n && s[k].bright == s[i].bright; k++) ; int m = s[i].bright >> 14, f = s[i].bright & 31; if (f > 16) f = 16; if (f && (m == 1 || m == 2)) plain_box(s[i].from, s[k - 1].to, (u32)(f * 255 / 16) << 24 | (m == 1 ? 0xFFFFFF : 0), L_BLEND); } }
}
static void palettes(void) {
	static u32 was; if (was == palette_gen) return; was = palette_gen; static u16 p[1024], old[1024]; static int first = 1;
	for (int b = 0; b < 4; b++) { const u16 *s = (const u16 *)palette + b * 256; u16 *d = p + b * 256; for (int i = 0; i < 256; i++) d[i] = swap_rb(s[i] | 0x8000); d[0] = 0; if (first || memcmp(d, old + b * 256, 512)) { memcpy(old + b * 256, d, 512); draw_palette(b * 256, 256, d); } }
	first = 0;
}
static u32 picture_cap = (u32)-1000;
int gpu_captures(void) { return picture_no - picture_cap < 8; }
/* A program that takes its pictures again and again, as those that show 3D on both screens do: what is taken into a bank is seen until it is taken anew.
   It is needed only if a picture is shown before that. It has to do so steadily: one that stops shows the last ones for long */
static u32 cap_at[4]; static int cap_per[4], cap_run, ahead_;
static void cap_seen(int b) { int p = picture_no - cap_at[b]; cap_at[b] = picture_no; if (p > 4) cap_run = 0; else { if (p != cap_per[b]) cap_run = 0; cap_run++; } cap_per[b] = p; }
static int cap_vis(int b) { return cap_per[b] - (cap_per[b] > 1); }
/* ahead: in so many pictures one is shown again and not earlier, and then every every-th; 0: nobody knows */
void gpu_plan(int ahead, int every) {
	int before = 0; if (picture_no - picture_cap < 600) { if (cap_run < 30 || picture_no - picture_cap > 4) ahead = 0; else for (int b = 0; b < 4; b++) if (picture_no - cap_at[b] < 8) { int v = cap_vis(b); if (v > before) before = v; } }
	gx_ahead = ahead; gx_every = every; gx_before = before; ahead_ = ahead;
}
void gpu_picture(void) {
	u32 cap = IO9L(0x64); int late = draw_late(); picture_no++; if (cap >> 31) picture_cap = picture_no;
	if (late && !(cap >> 31)) { vram_time++; return; }
	if (cap >> 31) {                                /* a picture that shows the video memory itself shows what was just taken */
		cap_seen(cap >> 16 & 3); if ((late || (IO9L(0) >> 16 & 3) != 2) && ahead_ > cap_vis(cap >> 16 & 3) && cap_run > 30) { IO9L(0x64) &= 0x7FFFFFFF; cap = 0; if (late) { vram_time++; return; } } }
	palettes(); sort_sprites(0); sort_sprites(1);
	if (cap >> 31) {                                /* the program wants it in its video memory: a texture of the PowerVR stands for it */
		int b = cap >> 16 & 3, size = cap >> 20 & 3, src = cap >> 29 & 3;
		if (size == 3 && src != 1 && !(cap >> 18 & 3) && (v_cnt[b] & 0x80)) {
			static const struct Place p = { 0, 0, 1, 1 }; if (!shot[b].built) shot[b].tex = -1; int t = tex_target(shot[b].tex);
			if (t >= 0) { shot[b].tex = t; if (draw_capture(t) >= 0) { at = &p; if (cap >> 24 & 1) { memset(&look, 0, sizeof look); z_now = 1e-6f; z_step = 1e-8f; gx_draw(&p, 0, 0, 256, 192, 0, z_now); } else engine(0, 0); draw_capture(-1); shot[b].built = vram_time; } }
		}
		IO9L(0x64) &= 0x7FFFFFFF;
	}
	if (!late) { int swap = !(IO9(0x304) >> 15); for (int i = 0; i < 2; i++) { at = &place[i]; if (at->on) engine(i ^ swap, 1); } draw_show(1); }
	vram_time++;
}
void gpu_reset(void) {
	for (int i = 0; i < LAYERS; i++) if (layers[i].used) { tex_free(layers[i].tex); free(layers[i].was); layers[i].used = 0; } for (int i = 0; i < SPRITES; i++) if (sprites[i].used) { tex_free(sprites[i].tex); sprites[i].used = 0; } sprites_rehash();
	memset(shot, 0, sizeof shot); nstrips[0] = nstrips[1] = 0; memset(strips, 0, sizeof strips);
}
