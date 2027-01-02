/* The command lists of the PlayStation's GPU, as vertices of the PowerVR. Every polygon is nearer than the one before, so opaque ones need not be
 * drawn where later ones cover them, and the order between opaque, punch through and translucent ones stays right.
 * Consulted: psx-spx ("GPU Render Polygon Commands" and the following), gpulib (gpu.c, gpu_timing.h), gpu_unai/gpulib_if.cpp (what is returned).
 * Part of the PlayStation emulator. SPDX-License-Identifier: GPL-2.0-or-later */
#include <kos.h>
#include <stdlib.h>
#include <string.h>
#include "gpudc.h"
#include <plugins/gpulib/gpu_timing.h>

int picture_skipped;
static uint32_t e1, e2; static float qx, qy, tx, ty, kx, ky; static int ofx, ofy, steady; static uint32_t epoch = 1;
static uint32_t ids = 1; static uint64_t cols[8][8], rows[8][8];        /* cells of a page from column a to b */
typedef struct { float x, y, u, v; uint32_t c; } Corner;
enum { MODULATED, HALF, QUARTER, WHITE, BARE };
struct pass { pvr_poly_hdr_t h; uint8_t list, colour; };
static struct work {                             /* everything that is worked out for a page, a palette and a kind of translucency */
	uint32_t key, clut, window, scene, id, epoch, used; int good, passes, texes, full; struct tex *tex[3]; float *u, *v; uint8_t has_bright;
	struct pass pass[5], bright; int pieces, bu, bv, bw, bh;         /* with colours in the texture: the piece of the page */
} looks[256], *lk = looks;
#define look (*lk)
/* Where it is kept. A page whose colours are in the texture has one entry for each piece; the second place is for those that the first does not hold. */
#define PLACE(key, clut) (((key) ^ (key) >> 5 ^ (clut) ^ (clut) >> 6) & 255)
#define SECOND(at, u, v) (((at) ^ 0x55 ^ (u >> 5) * 5 ^ (v >> 5) * 37) & 255)
static inline int beside(const struct work *k, int u0, int v0, int u1, int v1) { return k->pieces && (u0 < k->bu || v0 < k->bv || u1 >= k->bu + k->bw || v1 >= k->bv + k->bh); }
static struct pass plain[10]; static uint32_t plain_id; static float uvw[5][256];

/* The mask (E6): while a picture is built the PowerVR keeps an alpha for each pixel. 0 is "has bit 15"; opaque polygons leave it where the program
 * sets the mask, and textures where they have bit 15, as soon as a program has asked for the test; everything else leaves 1. Polygons that must not
 * touch masked pixels are blended by it. Left out: the test for polygons with texture. */
static uint32_t e6; static int tested;
void draw_forget(void);
static void mask_set(uint32_t v) { e6 = v & 3; if (v & 2 && !tested) { tested = 1; draw_forget(); } }

void draw_forget(void) { epoch++; steady = 0; }
void draw_elsewhere(void) { steady = 0; }
void draw_ecmds(const uint32_t *e) { e1 = e[1]; e2 = e[2]; mask_set(e[6]); ofx = (int32_t)(e[5] << 21) >> 21; ofy = (int32_t)(e[5] << 10) >> 21; steady = 0; }

/* ---- states */
static void made(struct pass *p, int list, int src, int dst, int colour, const struct tex *t, int bank) {
	p->list = list; p->colour = colour;
	if (!t) { header(&p->h, list, src, dst, 0, 0, 0, 0); return; }
	const int f = t->mode == 0 ? PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_4BPP_PAL(bank) : t->mode == 1 ? PVR_TXRFMT_PAL8BPP | PVR_TXRFMT_8BPP_PAL(bank >> 4) : PVR_TXRFMT_ARGB1555;
	header(&p->h, list, src, dst, f | PVR_TXRFMT_TWIDDLED, t->w, t->h, t->copy[t->now]->at);
}
static int any(const uint32_t *a, const uint32_t *b, int words) { uint32_t n = 0; for (int i = 0; i < words; i++) n |= a[i] & b[i]; return n != 0; }
static void look_state(struct scene *s, int semi) {                          /* the textures are loaded, which states does the polygon need? */
	struct tex *t = look.tex[0]; struct pass *p = look.pass; const int mode = t->mode; look.has_bright = 0;
	if (mode < 2) {
		const struct clut *c = clut_info(look.clut, mode); const int w = mode ? 8 : 1, zero = any(t->used, c->zero, w), stp = semi >= 0 && any(t->used, c->stp, w); int b = -1, b2, b3;
		if (!stp) {
			if ((b = palette(s, look.clut, mode, ALL)) < 0) goto full;
			made(p++, zero ? PT : OP, PVR_BLEND_ONE, PVR_BLEND_ZERO, MODULATED, t, b); made(&look.bright, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, BARE, t, b); look.has_bright = 1;
		} else if (semi == 2) {
			uint32_t rest[8]; for (int i = 0; i < w; i++) rest[i] = ~(c->zero[i] | c->stp[i]);
			if (any(t->used, rest, w)) { if ((b = palette(s, look.clut, mode, NOSTP)) < 0) goto full; made(p++, PT, PVR_BLEND_ONE, PVR_BLEND_ZERO, MODULATED, t, b); }
			if ((b2 = palette(s, look.clut, mode, MASK)) < 0 || (b3 = palette(s, look.clut, mode, STP)) < 0) goto full;
			made(p++, TR, PVR_BLEND_INVDESTCOLOR, PVR_BLEND_INVSRCCOLOR, WHITE, t, b2); made(p++, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, BARE, t, b3);
			made(p++, TR, PVR_BLEND_INVDESTCOLOR, PVR_BLEND_INVSRCCOLOR, WHITE, t, b2);
		} else {
			if ((b = palette(s, look.clut, mode, semi == 0 ? MIX0 : semi == 1 ? MIX1 : MIX3)) < 0) goto full;
			made(p++, TR, semi ? PVR_BLEND_ONE : PVR_BLEND_SRCALPHA, PVR_BLEND_INVSRCALPHA, MODULATED, t, b);
			made(&look.bright, TR, semi ? PVR_BLEND_ONE : PVR_BLEND_SRCALPHA, PVR_BLEND_ONE, semi ? BARE : MODULATED, t, b); look.has_bright = 1;
		}
		if (stp && tested && (b = palette(s, look.clut, mode, MARK)) >= 0) made(p++, TR, PVR_BLEND_DESTCOLOR, PVR_BLEND_ZERO, WHITE, t, b);
	} else if (semi < 0) {
		made(p++, t->used[0] & 1 ? PT : OP, PVR_BLEND_ONE, PVR_BLEND_ZERO, MODULATED, t, 0); made(&look.bright, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, MODULATED, t, 0); look.has_bright = 1;
	} else {
		if (t->used[0] & 2) made(p++, PT, PVR_BLEND_ONE, PVR_BLEND_ZERO, MODULATED, t, 0);
		if (t->used[0] & 4) {
			struct tex *q = look.tex[1];
			if (semi == 0) made(p++, TR, PVR_BLEND_SRCALPHA, PVR_BLEND_INVSRCALPHA, HALF, q, 0);
			else if (semi == 2) { made(p++, TR, PVR_BLEND_INVDESTCOLOR, PVR_BLEND_INVSRCCOLOR, WHITE, look.tex[2], 0); made(p++, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, BARE, q, 0);
				made(p++, TR, PVR_BLEND_INVDESTCOLOR, PVR_BLEND_INVSRCCOLOR, WHITE, look.tex[2], 0); }
			else made(p++, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, semi == 3 ? QUARTER : MODULATED, q, 0);
		}
	}
	look.passes = p - look.pass; look.id = ids; ids += 8; look.good = 1; return;
full:
	look.good = -1; COUNT(no_palette, 1);                              /* all palettes are in use: the texture gets its colours itself */
}
static int look_textures(int page, int mode, int semi) {
	uint32_t window = look.window;
	look.pieces |= mode & 4;
	if (look.pieces && !(window & 0x3FF)) {         /* only a piece of the page around the polygon */
		window = (256 - look.bw) >> 3 | (256 - look.bh) >> 3 << 5 | (look.bu >> 3) << 10 | (look.bv >> 3) << 15 | 1 << 20;
	}
	static const uint8_t F[2][3] = { { ALL }, { NOSTP, STP, MASK } };
	look.texes = mode < 2 || semi < 0 ? 1 : semi == 2 ? 3 : 2; look.good = 0;
	for (int i = 0; i < look.texes; i++) if (!(look.tex[i] = tex_find(page, mode, window, look.clut, mode < 2 ? 0 : F[semi >= 0][i]))) return -1;
	struct tex *t = look.tex[0];
	look.u = uvw[t->w > 127 ? t->w == 256 ? 0 : 1 : t->w == 64 ? 2 : t->w == 32 ? 3 : 4]; look.v = uvw[t->h > 127 ? t->h == 256 ? 0 : 1 : t->h == 64 ? 2 : t->h == 32 ? 3 : 4];
	static float small[2][256]; if (t->w < 16) { for (int i = 0; i < 256; i++) small[0][i] = i / 8.0f; look.u = small[0]; } if (t->h < 16) { for (int i = 0; i < 256; i++) small[1][i] = i / 8.0f; look.v = small[1]; }
	return 0;
}
/* Works out everything for a polygon with texture; the corners of its piece of the texture are known. NULL: it cannot be drawn. */
static int side(int *from, int to) { int n = 32; *from &= ~31; while (*from + n <= to) n *= 2; if (n == 256) *from = 0; return n; }
static void piece(int u0, int v0, int u1, int v1) { look.bu = u0; look.bw = side(&look.bu, u1); look.bv = v0; look.bh = side(&look.bv, v1); }
/* The texture is a picture that the PowerVR has drawn, in another area: no need to fetch it. Its colours have no bit 15, unless the program had it
 * set for everything it draws (E6). */
static struct work own; static float own_u[256], own_v[256];
static int own_picture(int page, int semi, int u0, int v0, int u1, int v1) {
	const int x = (page & 15) * 64, y = (page >> 4 & 1) * 256; if (x + u1 > 1023) return 0;
	const struct area *a = area_texture(x + u0, y + v0, u1 - u0 + 1, v1 - v0 + 1); if (!a) return 0;
	lk = &own; if (!a->stp) semi = -1;
	const uint32_t key = (page & 0x1F) | (semi + 1) << 5 | ((uint32_t)(a->x << 8) ^ (uint32_t)a->y << 20 ^ 1u << 31);
	if (look.key == key && look.clut == a->surf && look.epoch == epoch) return 1;
	look.key = key; look.clut = a->surf; look.epoch = epoch; look.id = ids; ids += 8; look.good = 1; look.passes = 1; look.u = own_u; look.v = own_v; look.has_bright = 1; look.full = 0;
	for (int i = 0; i < 256; i++) { own_u[i] = ((x + i - a->x) * a->kx + a->ox + 0.25f) / 1024; own_v[i] = ((y + i - a->y) * a->ky + a->oy + 0.25f) / 512; }
	struct pass *p = look.pass; const uint32_t f = SURF_FORMAT(a);
#define PASS(q, l, s, d, c) { (q)->list = l; (q)->colour = c; header(&(q)->h, l, s, d, f, 1024, 512, a->surf); }
	if (semi < 0) PASS(p, a->is_screen ? OP : PT, PVR_BLEND_ONE, PVR_BLEND_ZERO, MODULATED)
	else if (!semi) PASS(p, TR, PVR_BLEND_SRCALPHA, PVR_BLEND_INVSRCALPHA, HALF)
	else if (semi != 2) PASS(p, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, semi == 1 ? MODULATED : QUARTER)
	else { p[0] = p[2] = plain[2]; PASS(p + 1, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, BARE) look.passes = 3; }
	PASS(&look.bright, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, MODULATED) look.has_bright = semi < 0;
	COUNT(own, 1); return 1;
}
static struct scene *try_textured(int page, int clut, int semi, int u0, int v0, int u1, int v1) {
	struct scene *s = draw_begin(); if (!s) return NULL;
	if (page & 0x100 && drawn_any && !(e2 & 0x3FF) && own_picture(page, semi, u0, v0, u1, v1)) return cur->s;
	const uint32_t key = (page & 0x1FF) | (semi + 1) << 10, window = e2 & 0xFFFFF;
	const unsigned at = PLACE(key, clut); lk = looks + at;
	if (beside(lk, u0, v0, u1, v1) && !(window & 0x3FF) && look.key == key && look.clut == clut && look.epoch == epoch && look.scene == s->number) lk = looks + SECOND(at, u0, v0);
	if (look.good > 0 && beside(lk, u0, v0, u1, v1) && !(window & 0x3FF)) look.good = 0;
	if (look.epoch != epoch || key != look.key || clut != look.clut || window != look.window || s->number != look.scene || look.good < 1) {
		int mode = (page >> 7 & 3) > 1 ? 2 : page >> 7 & 3; if (mode < 2 && !palette_free(s, clut, mode)) { mode |= 4; piece(u0, v0, u1, v1); COUNT(no_palette, 1); }
		look.key = key; look.clut = clut; look.window = window; look.full = 0; look.scene = s->number; look.pieces = 0;
		if (look_textures(page & 31, mode, semi) && (piece(u0, v0, u1, v1), look.pieces = 1, look_textures(page & 31, mode, semi))) { look.good = 0; COUNT(no_texture, 1); return NULL; }
		look.epoch = epoch; COUNT(looks, 1);
	}
	for (int turn = 0; turn < 4 && !look.full; turn++) {
		const struct tex *t = look.tex[0]; const uint64_t cells = t->n == 64 && t->w == 256 ? cols[u0 >> 5][u1 >> 5] & rows[v0 >> 5][v1 >> 5] : t->all; int moved = 0, full = 1;
		if (drawn_any && cells & ~t->ok) {       /* the program's own picture as a texture */
#ifdef TRACE
			printf("PS gpu: own page %03x clut %04x semi %d window %05x uv %d,%d-%d,%d\n", page, clut, semi, (unsigned)window, u0, v0, u1, v1);
#endif
			tex_fetch(look.tex[0], cells); if (!(s = draw_begin())) return NULL;
			if (look.epoch != epoch || s->number != look.scene) { look.scene = s->number; if (look_textures(page & 31, t->mode, semi)) return NULL; look.epoch = epoch; }
		}
		for (int i = 0; i < look.texes; i++) { struct tex *q = look.tex[i]; moved |= tex_need(q, s, q->full ? q->all : cells); full &= q->full; }
		if (moved) { look.good = 0; draw_forget(); look.epoch = epoch; }                     /* others may have the old address */
		if (look.used != look.tex[0]->changes) look.good = 0;
		if (!look.good) { look_state(s, semi); look.used = look.tex[0]->changes; }
		if (look.good > 0) { look.full = full && !look.pieces; break; }
		piece(u0, v0, u1, v1); if (look_textures(page & 31, look.tex[0]->mode | 4, semi)) { COUNT(no_texture, 1); return NULL; }
	}
	if (look.good > 0) return s;
	COUNT(no_state, 1); return NULL;
}
static struct scene *textured(int page, int clut, int semi, int u0, int v0, int u1, int v1) {
	struct scene *s = try_textured(page, clut, semi, u0, v0, u1, v1); if (s || !cur) return s;
	COUNT(splits, 1); return draw_split() ? try_textured(page, clut, semi, u0, v0, u1, v1) : NULL;
}
static void plain_init(void) {
	made(plain + 0, TR, PVR_BLEND_SRCALPHA, PVR_BLEND_INVSRCALPHA, HALF, NULL, 0); made(plain + 1, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, MODULATED, NULL, 0);
	made(plain + 2, TR, PVR_BLEND_INVDESTCOLOR, PVR_BLEND_ZERO, WHITE, NULL, 0); made(plain + 3, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, QUARTER, NULL, 0);
	made(plain + 4, OP, PVR_BLEND_ONE, PVR_BLEND_ZERO, MODULATED, NULL, 0); made(plain + 5, TR, PVR_BLEND_DESTALPHA, PVR_BLEND_ONE, BARE, NULL, 0);
	made(plain + 6, TR, PVR_BLEND_DESTALPHA, PVR_BLEND_INVDESTALPHA, MODULATED, NULL, 0); made(plain + 7, TR, PVR_BLEND_INVDESTALPHA, PVR_BLEND_ONE, BARE, NULL, 0);
	made(plain + 8, TR, PVR_BLEND_ONE, PVR_BLEND_ONE, BARE, NULL, 0); made(plain + 9, TR, PVR_BLEND_DESTCOLOR, PVR_BLEND_ZERO, BARE, NULL, 0); plain_id = ids; ids += 16;
	for (int i = 0; i < 256; i++) for (int k = 0; k < 5; k++) uvw[k][i] = i / (float)(256 >> k);
	for (int a = 0; a < 8; a++) for (int b = a; b < 8; b++) for (int c = 0; c < 64; c++) {
		int x = 0, y = 0; for (int i = 0; i < 3; i++) { y |= (c >> (2 * i) & 1) << i; x |= (c >> (2 * i + 1) & 1) << i; }
		if (x >= a && x <= b) cols[a][b] |= 1ull << c;
		if (y >= a && y <= b) rows[a][b] |= 1ull << c;
	}
}

/* ---- corners */
static inline uint32_t flip_rb(uint32_t c) { return __builtin_bswap32(c) >> 8; }
static inline uint32_t twice(uint32_t c) {       /* 0x80 is a texture's own brightness */
	const uint32_t t = c & 0x808080; return ((c & 0x7F7F7F) << 1) | ((t - (t >> 7)) | t);
}
static inline uint32_t rest(uint32_t c) {        /* and this much of it is missing then */
	const uint32_t t = c & 0x808080; return (c & (t - (t >> 7))) << 1;
}
static uint32_t colour(uint32_t c, int how) {
	switch (how) { case MODULATED: return 0xFF000000 | c; case HALF: return 0x80000000 | c; case QUARTER: return 0xFF000000 | (c >> 2 & 0x3F3F3F); case BARE: return c; default: return 0xFFFFFFFF; }
}
static void emit(struct scene *s, const struct pass *p, uint32_t id, const Corner *c, int n) {
	Vertex *v = room(s, p->list); if (!v) { COUNT(no_room, 1); return; } COUNT(vertices, n);
	if (s->head[p->list] != (void *)id) { s->head[p->list] = (void *)id; memcpy(v, &p->h, 32); line_out(v); v++; }
	const float z = s->z; const uint32_t keep = p->list == OP && e6 & 1 && cur->is_screen ? 0xFFFFFF : ~0u;
	for (int i = 0; i < n; i++, c++, v++) {
		line_new(v, i == n - 1 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX); v->x = c->x * kx + tx; v->y = c->y * ky + ty; v->z = z; v->u = c->u; v->v = c->v;
		v->argb = colour(c->c, p->colour) & keep; v->oargb = 0; line_out(v);
	}
	s->out[p->list] = (uint32_t *)v;
}
/* One polygon of 3 or 4 corners in all its passes. c: colours as the PowerVR has them; bright: what is missing in them, or NULL */
static void emit_all(struct scene *s, int tex, int semi, const Corner *c, int n, const uint32_t *bright) {
	if (tex) {
		for (int i = 0; i < look.passes; i++) emit(s, look.pass + i, look.id + i, c, n);
		if (bright && look.has_bright) { Corner d[4]; for (int i = 0; i < n; i++) { d[i] = c[i]; d[i].c = bright[i]; } emit(s, &look.bright, look.id + 5, d, n); }
	} else if (e6 & 2 && semi) {
		if (semi == 2) { emit(s, plain + 2, plain_id + 2, c, n); emit(s, plain + 7, plain_id + 7, c, n); emit(s, plain + 2, plain_id + 2, c, n); }
		else if (semi == 3) { Corner d[4]; for (int i = 0; i < n; i++) { d[i] = c[i]; d[i].c = d[i].c >> 2 & 0x3F3F3F; } emit(s, plain + 5, plain_id + 5, d, n); }
		else emit(s, plain + (semi < 0 ? 6 : 5), plain_id + (semi < 0 ? 6 : 5), c, n);
	} else if (semi < 0) emit(s, plain + 4, plain_id + 4, c, n);
	else if (semi == 2) { emit(s, plain + 2, plain_id + 2, c, n); emit(s, plain + 8, plain_id + 8, c, n); emit(s, plain + 2, plain_id + 2, c, n); }
	else emit(s, plain + semi, plain_id + semi, c, n);
	if (!tex && (e6 & 1) && tested && (semi >= 0 || e6 & 2)) { Corner d[4]; for (int i = 0; i < n; i++) { d[i] = c[i]; d[i].c = 0xFFFFFF; } emit(s, plain + 9, plain_id + 9, d, n); }
	s->z += 1;
}
/* ---- the drawing area, when it is smaller than the picture */
static Corner between(const Corner *a, const Corner *b, float t) {
	Corner o = { a->x + (b->x - a->x) * t, a->y + (b->y - a->y) * t, a->u + (b->u - a->u) * t, a->v + (b->v - a->v) * t, a->c };
	if (a->c != b->c) { o.c = 0; for (int i = 0; i < 32; i += 8) { const int p = a->c >> i & 255, q = b->c >> i & 255; o.c |= (uint32_t)(p + (int)((q - p) * t)) << i; } }
	return o;
}
static int cut(const Corner *in, int n, Corner *out, int side) {
	int m = 0;
#define D(c) (side == 0 ? (c).x - clip_x0 : side == 1 ? clip_x1 - (c).x : side == 2 ? (c).y - clip_y0 : clip_y1 - (c).y)
	for (int i = 0; i < n; i++) {
		const Corner *a = in + i, *b = in + (i + 1 == n ? 0 : i + 1); const float p = D(*a), q = D(*b);
		if (p >= 0) out[m++] = *a;
		if ((p >= 0) != (q >= 0)) out[m++] = between(a, b, p / (p - q));
	}
	return m;
}
static void clipped(struct scene *s, int tex, int semi, const Corner *c, int n, const uint32_t *bright) {
	float x0 = c[0].x, x1 = x0, y0 = c[0].y, y1 = y0;
	for (int i = 1; i < n; i++) { if (c[i].x < x0) x0 = c[i].x; if (c[i].x > x1) x1 = c[i].x; if (c[i].y < y0) y0 = c[i].y; if (c[i].y > y1) y1 = c[i].y; }
	if (x1 <= clip_x0 || x0 >= clip_x1 || y1 <= clip_y0 || y0 >= clip_y1) return;
	if (x0 >= clip_x0 && x1 <= clip_x1 && y0 >= clip_y0 && y1 <= clip_y1) { emit_all(s, tex, semi, c, n, bright); return; }
	for (int k = 0; k < n - 2; k++) {
		Corner a[12], b[12]; int m = 3; memcpy(a, c + k, 3 * sizeof *a);
		m = cut(a, m, b, 0); m = cut(b, m, a, 1); m = cut(a, m, b, 2); m = cut(b, m, a, 3);
		for (int i = 2; i < m; i++) { const Corner t[3] = { a[0], a[i - 1], a[i] }; emit_all(s, tex, semi, t, 3, NULL); }
	}
}
static void out(struct scene *s, int tex, int semi, const Corner *c, int n, const uint32_t *bright) {
	if (!cur->covered) {
		float a = __builtin_fabsf((c[1].x - c[0].x) * (c[2].y - c[0].y) - (c[2].x - c[0].x) * (c[1].y - c[0].y)); const float most = 2.0f * cur->w * cur->h;
		if (n == 4) a += __builtin_fabsf((c[1].x - c[3].x) * (c[2].y - c[3].y) - (c[2].x - c[3].x) * (c[1].y - c[3].y));
		if ((cur->sum += (a < most ? a : most) * 0.5f) >= cur->w * cur->h * 1.25f) cur->covered = 1;
	}
	if (cur->twin || cur->few < FEW) {
		float x0 = 9999, y0 = 9999, x1 = -9999, y1 = -9999;
		for (int i = 0; i < n; i++) {
			const float x = (c[i].x * kx + tx - cur->ox) / kx + cur->x, y = (c[i].y * ky + ty - cur->oy) / ky + cur->y;
			if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
		}
		if (cur->twin) { if (x0 < cur->dx0) cur->dx0 = x0; if (x1 > cur->dx1) cur->dx1 = x1; if (y0 < cur->dy0) cur->dy0 = y0; if (y1 > cur->dy1) cur->dy1 = y1; }
		if (cur->few < FEW) draw_mark(x0, y0, x1, y1);
	}
	steady = !cur->twin && cur->few >= FEW;
	if (clipping) clipped(s, tex, semi, c, n, bright); else emit_all(s, tex, semi, c, n, bright);
}
#define S11(v) ((int)((uint32_t)(v) << 21) >> 21)
static void place(void) { kx = cur->kx; ky = cur->ky; tx = (ofx - cur->x) * kx + cur->ox; ty = (ofy - cur->y) * ky + cur->oy; }

/* ---- commands */
static void polygon(const uint32_t *p, int cmd) {
	const int g = cmd & 16, t = cmd & 4, n = cmd & 8 ? 4 : 3, raw = t && cmd & 1; int semi = cmd & 2 ? e1 >> 5 & 3 : -1;
	int x[4], y[4]; uint32_t uv[4], c[4], lost[4], bright = 0; Corner k[4]; c[0] = *p;
	for (int i = 0; i < n; i++) {
		if (!i || g) c[i] = *p++ & 0xFFFFFF; else c[i] = c[0];
		if (!i && !g) c[0] &= 0xFFFFFF;
		x[i] = S11(*p); y[i] = S11(*p >> 16); p++; if (t) uv[i] = *p++;
	}
#define BIG(a, b) ((unsigned)(x[a] - x[b] + 1023) > 2046 || (unsigned)(y[a] - y[b] + 511) > 1022)
	int from = 0, to = n;
	if (BIG(0, 1) || BIG(1, 2) || BIG(0, 2)) { if (n == 3) return; from = 1; }
	if (n == 4 && (BIG(1, 3) || BIG(2, 3) || BIG(1, 2))) { if (from) return; to = 3; }
	struct scene *s;
	if (t) {
		const int page = uv[1] >> 16 & 0x1FF; if (semi >= 0) semi = page >> 5 & 3;
		e1 = (e1 & ~0x1FF) | page;
		int u0 = 255, u1 = 0, v0 = 255, v1 = 0;
		for (int i = 0; i < n; i++) { const int u = uv[i] & 255, v = uv[i] >> 8 & 255; if (u < u0) u0 = u; if (u > u1) u1 = u; if (v < v0) v0 = v; if (v > v1) v1 = v; }
		if (u1 > u0) u1--;                       /* the edge itself is not seen */
		if (v1 > v0) v1--;
		if (!(s = textured(page, uv[0] >> 16 & 0x7FFF, semi, u0, v0, u1, v1))) return;
		if (raw) for (int i = 0; i < n; i++) c[i] = 0xFFFFFF;
		else for (int i = 0; i < n; i++) { const uint32_t a = flip_rb(c[i]); lost[i] = rest(a); bright |= lost[i] & 0xF0F0F0; c[i] = twice(a); }
		for (int i = 0; i < n; i++) { k[i].u = look.u[uv[i] & 255]; k[i].v = look.v[uv[i] >> 8 & 255]; }
	} else {
		if (!(s = draw_begin())) return;
		for (int i = 0; i < n; i++) { c[i] = flip_rb(c[i]); k[i].u = k[i].v = 0; }
	}
	place(); qx = tx; qy = ty; const float ox = clipping ? ofx : 0, oy = clipping ? ofy : 0; if (clipping) { tx -= ofx * kx; ty -= ofy * ky; }
	for (int i = 0; i < n; i++) { k[i].x = x[i] + ox; k[i].y = y[i] + oy; k[i].c = c[i]; }
	out(s, t, semi, k + from, to - from, bright ? lost + from : NULL);
}
static void rectangle(const uint32_t *p, int cmd) {
	static const int8_t S[4] = { 0, 1, 8, 16 }; const int t = cmd & 4, size = cmd >> 3 & 3; const int semi = cmd & 2 ? e1 >> 5 & 3 : -1;
	uint32_t c = flip_rb(p[0] & 0xFFFFFF), lost[4], bright = 0; const int x = S11(p[1]) + ofx, y = S11(p[1] >> 16) + ofy; const uint32_t uv = t ? p[2] : 0;
	const int w = size ? S[size] : p[2 + !!t] & 1023, h = size ? S[size] : p[2 + !!t] >> 16 & 511; if (!w || !h) return;
	struct scene *s; float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
	if (t) {
		const int u = uv & 255, v = uv >> 8 & 255, wu = u + w > 256, wv = v + h > 256, fx = e1 >> 12 & 1, fy = e1 >> 13 & 1;
		if (!(s = textured(e1, uv >> 16 & 0x7FFF, semi, wu || fx ? 0 : u, wv || fy ? 0 : v, wu || fx ? 255 : u + w - 1, wv || fy ? 255 : v + h - 1))) return;
		const float uo = look.u[0], vo = look.v[0], a = look.u[1] - uo, b = look.v[1] - vo;
		if (fx) { u0 = (u | 1) + 1; u1 = u0 - w; } else { u0 = u; u1 = u + w; }
		if (fy) { v0 = v + 1; v1 = v0 - h; } else { v0 = v; v1 = v + h; }
		u0 = uo + u0 * a; u1 = uo + u1 * a; v0 = vo + v0 * b; v1 = vo + v1 * b;
		if (cmd & 1) c = 0xFFFFFF; else { const uint32_t r = rest(c); bright = r & 0xF0F0F0; lost[0] = lost[1] = lost[2] = lost[3] = r; c = twice(c); }
	} else if (!(s = draw_begin())) return;
	place(); qx = tx; qy = ty; tx -= ofx * kx; ty -= ofy * ky;
	const Corner k[4] = { { x, y, u0, v0, c }, { x + w, y, u1, v0, c }, { x, y + h, u0, v1, c }, { x + w, y + h, u1, v1, c } };
	out(s, t, semi, k, 4, bright ? lost : NULL);
}
static void line(uint32_t a, uint32_t b, uint32_t ca, uint32_t cb, int is_semi) {
	float x0 = S11(a), y0 = S11(a >> 16), x1 = S11(b), y1 = S11(b >> 16); const float dx = __builtin_fabsf(x1 - x0), dy = __builtin_fabsf(y1 - y0);
	if (dx > 1023 || dy > 511) return;
	struct scene *s = draw_begin(); if (!s) return;
	ca = flip_rb(ca & 0xFFFFFF); cb = flip_rb(cb & 0xFFFFFF);
	x0 += ofx; x1 += ofx; y0 += ofy; y1 += ofy; place(); qx = tx; qy = ty; tx -= ofx * kx; ty -= ofy * ky; Corner k[4];
	if (dx >= dy) {                              /* both ends belong to it */
		if (x1 < x0) { float f = x0; x0 = x1; x1 = f; f = y0; y0 = y1; y1 = f; uint32_t c = ca; ca = cb; cb = c; }
		x1 += 1; k[0] = (Corner){ x0, y0, 0, 0, ca }; k[1] = (Corner){ x1, y1, 0, 0, cb }; k[2] = (Corner){ x0, y0 + 1, 0, 0, ca }; k[3] = (Corner){ x1, y1 + 1, 0, 0, cb };
	} else {
		if (y1 < y0) { float f = x0; x0 = x1; x1 = f; f = y0; y0 = y1; y1 = f; uint32_t c = ca; ca = cb; cb = c; }
		y1 += 1; k[0] = (Corner){ x0, y0, 0, 0, ca }; k[1] = (Corner){ x0 + 1, y0, 0, 0, ca }; k[2] = (Corner){ x1, y1, 0, 0, cb }; k[3] = (Corner){ x1 + 1, y1, 0, 0, cb };
	}
	out(s, 0, is_semi ? e1 >> 5 & 3 : -1, k, 4, NULL);
}

/* ---- the quick way for most polygons of most programs. gpulib's GPUdmaChain() asks here first, for a packet with one command. It is taken when nothing
 * has changed since the last polygon: no clipping, everything ready, one pass, no colour that needs a second one. 0: not taken. */
#define POINT(i, w, last) { const uint32_t p_ = w; line_new(v, last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX); v->x = S11(p_) * kx_ + tx_; v->y = S11(p_ >> 16) * ky_ + ty_; v->z = z; }
int renderer_quick(const uint32_t *p, int len, int *sum, int *last) {
	static const uint8_t L[16] = { 4, 7, 5, 9, 6, 9, 8, 12 }; static const uint16_t C[8] = { gput_poly_base(), gput_poly_base_t(), gput_quad_base(), gput_quad_base_t(), gput_poly_base_g(), gput_poly_base_gt(), gput_quad_base_g(), gput_quad_base_gt() };
	const uint32_t cmd = *p >> 24, kind = cmd >> 2 & 7;
	if (!steady || cmd - 0x20 > 0x1F || len != L[kind]) return 0;
	struct scene *s = cur->s; const int g = cmd & 16, t = cmd & 4, n = cmd & 8 ? 4 : 3, step = 1 + !!t + !!g; const uint32_t *xy = p + 1;
	uint32_t far = 0; for (int i = 0; i < n; i++) far |= xy[i * step] + 0x01000200;
	int outside = 0;
	if (far & 0x06000400 || clipping) {          /* too large, or not quite inside? */
		int x0 = 9999, x1 = -9999, y0 = 9999, y1 = -9999;
		for (int i = 0; i < n; i++) { const int x = S11(xy[i * step]), y = S11(xy[i * step] >> 16); if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
		if (x1 - x0 > 1023 || y1 - y0 > 511) return 0;
		if (clipping) {
			x0 += ofx; x1 += ofx; y0 += ofy; y1 += ofy; outside = x1 <= clip_x0 || x0 >= clip_x1 || y1 <= clip_y0 || y0 >= clip_y1;
			if (!outside && (x0 < clip_x0 || x1 > clip_x1 || y0 < clip_y0 || y1 > clip_y1)) return 0;
		}
	}
	const struct pass *a, *b = NULL; uint32_t id; const float *uu = NULL, *vv = NULL;
	if (t) {
		const uint32_t page = p[2 + step] >> 16 & 0x1FF; if (outside) { gpu.ex_regs[1] = e1 = (e1 & ~0x1FF) | page; gput_sum(*sum, *last, C[kind]); return 1; }
		const uint32_t clut = p[2] >> 16 & 0x7FFF, key = page | (cmd & 2 ? (page >> 5 & 3) + 1 : 0) << 10;
		const unsigned at = PLACE(key, clut); struct work *k = looks + at;
	again:
		if (k->epoch != epoch || k->key != key || k->clut != clut || k->window != (e2 & 0xFFFFF) || k->good < 1 || k->scene != s->number || k->passes != 1) return 0;
		if (!k->full) {                          /* are its cells there? */
			int u0 = 255, u1 = 0, v0 = 255, v1 = 0; struct tex *q = k->tex[0]; if (k->texes > 1) return 0;
			for (int i = 0; i < n; i++) { const uint32_t w = xy[i * step + 1]; const int u_ = w & 255, v_ = w >> 8 & 255; if (u_ < u0) u0 = u_; if (u_ > u1) u1 = u_; if (v_ < v0) v0 = v_; if (v_ > v1) v1 = v_; }
			if (u1 > u0) u1--;
			if (v1 > v0) v1--;
			if (beside(k, u0, v0, u1, v1)) { if (k != looks + at || (k = looks + SECOND(at, u0, v0)) == looks + at) return 0; goto again; }
			const uint64_t cells = q->n == 64 && q->w == 256 ? cols[u0 >> 5][u1 >> 5] & rows[v0 >> 5][v1 >> 5] : q->all;
			if (cells & ~q->ok || q->scene != s->number || k->used != q->changes) return 0;
			q->touched |= cells;
		}
		if (!(cmd & 1)) {
			uint32_t r = rest(*p & 0xFFFFFF); if (g) for (int i = 1; i < n; i++) r |= rest(p[i * step] & 0xFFFFFF);
			if (r & 0xF0F0F0) { if (!k->has_bright || s->out[TR] + 128 >= s->end[TR]) return 0; b = &k->bright; }
		}
		a = k->pass; id = k->id; uu = k->u; vv = k->v; gpu.ex_regs[1] = e1 = (e1 & ~0x1FF) | page;
	} else {
		const int semi = cmd & 2 ? e1 >> 5 & 3 : 4; if (semi == 2 || e6 & 2 || (semi < 4 && e6 & 1 && tested)) return 0;
		if (outside) { gput_sum(*sum, *last, C[kind]); return 1; }
		a = plain + semi; id = plain_id + semi;
	}
	Vertex *v = (Vertex *)s->out[a->list]; if (s->out[a->list] >= s->end[a->list]) return 0;
	if (s->head[a->list] != (void *)id) { s->head[a->list] = (void *)id; memcpy(v, &a->h, 32); line_out(v); v++; }
	const float kx_ = kx, ky_ = ky, tx_ = qx, ty_ = qy, z = s->z; uint32_t c = 0xFFFFFFFF; const uint32_t keep = a->list == OP && e6 & 1 && cur->is_screen ? 0xFFFFFF : ~0u;
	for (int i = 0; i < n; i++, v++, xy += step) {
		if (t) {
			POINT(i, xy[0], i == n - 1); const uint32_t uv = xy[1]; v->u = uu[uv & 255]; v->v = vv[uv >> 8 & 255];
			if (!(cmd & 1) && (g || !i)) c = 0xFF000000 | twice(flip_rb(xy[-1] & 0xFFFFFF));
			v->argb = c & keep;
		} else { POINT(i, xy[0], i == n - 1); if (g || !i) c = colour(flip_rb(xy[-1] & 0xFFFFFF), a->colour); v->argb = c & keep; }
		line_out(v);
	}
	s->out[a->list] = (uint32_t *)v;
	if (b) {                                     /* colours above 0x80: what is missing is added */
		v = (Vertex *)s->out[TR]; xy = p + 1; if (s->head[TR] != (void *)(id + 5)) { s->head[TR] = (void *)(id + 5); memcpy(v, &b->h, 32); line_out(v); v++; }
		for (int i = 0; i < n; i++, v++, xy += step) {
			POINT(i, xy[0], i == n - 1); const uint32_t uv = xy[1]; v->u = uu[uv & 255]; v->v = vv[uv >> 8 & 255];
			if (g || !i) c = colour(rest(flip_rb(xy[-1] & 0xFFFFFF)), b->colour);
			v->argb = c; line_out(v);
		}
		s->out[TR] = (uint32_t *)v; COUNT(vertices, n);
	}
	s->z = z + 1; COUNT(vertices, n); COUNT(quick, 1);
	if (!cur->covered) {
		xy = p + 1; const int x0 = S11(xy[0]), y0 = S11(xy[0] >> 16), x1 = S11(xy[step]), y1 = S11(xy[step] >> 16), x2 = S11(xy[2 * step]), y2 = S11(xy[2 * step] >> 16);
		float f = __builtin_fabsf((float)((x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0))); if (n == 4) { const int x3 = S11(xy[3 * step]), y3 = S11(xy[3 * step] >> 16); f += __builtin_fabsf((float)((x1 - x3) * (y2 - y3) - (x2 - x3) * (y1 - y3))); }
		const float most = 2.0f * cur->w * cur->h; if ((cur->sum += (f < most ? f : most) * 0.5f) >= cur->w * cur->h * 1.25f) cur->covered = 1;
	}
	lists = 1; gput_sum(*sum, *last, C[kind]); return 1;
}

int renderer_do_cmd_list(uint32_t *list, int count, uint32_t *ex, int *sum_out, int *last, int *last_cmd) {
	uint32_t sum = 0, cyc = *last; int pos = 0, cmd = 0;
	if (!plain_id) plain_init();
	e1 = ex[1]; e2 = ex[2]; mask_set(ex[6]);
	while (pos < count) {
		uint32_t *p = list + pos; cmd = *p >> 24; int len = 1 + cmd_lengths[cmd];
		if (pos + len > count) { cmd = -1; break; }
		switch (cmd >> 4) {
		case 0:
			if (cmd == 2) {
				const int w = ((p[2] & 0x3FF) + 15) & ~15, h = p[2] >> 16 & 0x1FF;
				if (w && h) { area_fill(p[1] & 0x3F0, p[1] >> 16 & 0x1FF, w, h, p[0] & 0xFFFFFF); } gput_sum(sum, cyc, gput_fill(w, h));
			}
			break;
		case 1: if (cmd == 0x1F) goto end; break;
		case 2: case 3: {
			static const uint16_t C[8] = { gput_poly_base(), gput_poly_base_t(), gput_quad_base(), gput_quad_base_t(), gput_poly_base_g(), gput_poly_base_gt(), gput_quad_base_g(), gput_quad_base_gt() };
			if (renderer_quick(p, len, (int *)&sum, (int *)&cyc)) break;
			polygon(p, cmd); gput_sum(sum, cyc, C[cmd >> 2 & 7]); break; }
		case 4: case 5: {
			const int g = cmd & 16, step = g ? 2 : 1;
			if (!(cmd & 8)) { line(p[1], g ? p[3] : p[2], p[0], g ? p[2] : p[0], cmd & 2); gput_sum(sum, cyc, gput_line(0)); break; }
			/* a chain of lines up to the mark behind it; it is not begun before all of it is there */
			int n = 2; for (;; n++) {
				const int at = g ? n * 2 : n + 1; if (pos + at >= count) { cmd = -1; goto end; }
				if ((p[at] & 0xF000F000) == 0x50005000) { len = at + 1; break; }
			}
			for (int i = 1; i < n; i++) { const uint32_t *a = p + 1 + (i - 1) * step, *b = a + step; line(a[0], b[0], g ? a[-1] : p[0], g ? b[-1] : p[0], cmd & 2); gput_sum(sum, cyc, gput_line(0)); }
			break; }
		case 6: case 7: {
			static const uint8_t S[4] = { 0, 1, 8, 16 }; const int k = cmd >> 3 & 3, t = cmd >> 2 & 1; const int w = k ? S[k] : p[2 + t] & 1023, h = k ? S[k] : p[2 + t] >> 16 & 511;
			rectangle(p, cmd); gput_sum(sum, cyc, gput_sprite(w, h)); break; }
		case 8: case 9: case 10: case 11: case 12: case 13: goto end;
		case 14:
			if (cmd >= 0xE1 && cmd <= 0xE6) {
				ex[1] = e1; ex[cmd & 7] = *p;
				if (cmd == 0xE1) e1 = *p; else if (cmd == 0xE2) e2 = *p; else if (cmd == 0xE6) mask_set(*p);
				else if (cmd < 0xE6) { area_set(ex); ofx = (int32_t)(ex[5] << 21) >> 21; ofy = (int32_t)(ex[5] << 10) >> 21; }
			}
			break;
		}
		pos += len;
	}
end:
	ex[1] = (ex[1] & ~0x1FF) | (e1 & 0x1FF);
	*sum_out += sum; *last = cyc; *last_cmd = cmd; return pos;
}
