/* Textures: from the formats of the GameCube to those of the PowerVR, and what is known already. What the program's processor has in
 * its cache the graphics chip does not see; so it has to write textures out, and only then they are looked at again.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include "gx.h"
#define ENTRIES 512
typedef struct { TexWanted w; u32 bake, sum, sign, gen, used; int tex; float su, sv; u8 alpha, moves; u16 next; } Entry;        /* moves: so often in a row it was another picture */
static Entry known[ENTRIES]; static u16 head[256]; static u32 frame; u32 tex_gen = 2;
#define page_gen tex_lines
u16 page_gen[(RAM_SIZE >> 10) + 1];       /* when each KB was written out of the cache the last time */
static int count = 1;
static struct { u32 at, sign, when; int w, h, tex; float su, sv; } target[8];
void tex_flushed(u32 a, u32 n) { for (u32 p = a >> 10, e = (a + n - 1) >> 10; p <= e && p <= RAM_SIZE >> 10; p++) page_gen[p] = tex_gen; }
void tex_frame(void) { frame++; if (tex_gen > 60000) { tex_forget(); memset(page_gen, 0, sizeof page_gen); tex_gen = 2; } }
static const struct { u8 w, h, bits; } block[16] = { { 8, 8, 4 }, { 8, 4, 8 }, { 8, 4, 8 }, { 4, 4, 16 }, { 4, 4, 16 }, { 4, 4, 16 }, { 4, 4, 32 }, { 4, 4, 16 }, { 8, 8, 4 }, { 8, 4, 8 }, { 4, 4, 16 }, { 4, 4, 16 }, { 4, 4, 16 }, { 4, 4, 16 }, { 8, 8, 4 }, { 8, 8, 4 } };
static u32 size_of(const TexWanted *w) { int bw = block[w->format].w, bh = block[w->format].h; return (u32)((w->w + bw - 1) / bw * bw) * ((w->h + bh - 1) / bh * bh) * block[w->format].bits / 8; }
static u32 pal_size(int f) { return f == 8 ? 32 : f == 9 ? 512 : f == 10 ? 32768 : 0; }
static u32 sum(u32 at, u32 n, u32 h, u32 step) {
	const u32 *p = &RAM32(at & ~3u), *e = p + n / 4; if (step > 1) { for (; p < e; p += step) h = (h ^ *p) * 0x9E3779B1u, h ^= h >> 15; return h; }
	u32 a = h, b = 0; for (; p + 8 <= e; p += 8) { __builtin_prefetch(p + 16); a += p[0]; b += a; a += p[1]; b += a; a += p[2]; b += a; a += p[3]; b += a; a += p[4]; b += a; a += p[5]; b += a; a += p[6]; b += a; a += p[7]; b += a; }        /* without a product: whole pictures come here */
	for (; p < e; p++) { a += *p; b += a; } return (a ^ b * 0x9E3779B1u) * 0x85EBCA77u ^ b >> 15;
}
static int newer(u32 a, u32 n, u32 than) { for (u32 p = a >> 10, e = (a + n - 1) >> 10; p <= e; p++) if (page_gen[p] > than) return 1; return 0; }
static u32 sign_of(u32 at, u32 n) { return sum(at, n, 5, n / 64 | 1); }

static u32 c565(u32 v) { return 0xFF000000 | ((v >> 11) * 0x21 >> 2) << 16 | ((v >> 5 & 63) * 0x41 >> 4) << 8 | (v & 31) * 0x21 >> 2; }
static u32 c5a3(u32 v) { return v & 0x8000 ? 0xFF000000 | ((v >> 10 & 31) * 0x21 >> 2) << 16 | ((v >> 5 & 31) * 0x21 >> 2) << 8 | (v & 31) * 0x21 >> 2 : ((v >> 12) * 0x49 >> 1 & 255) << 24 | (v >> 8 & 15) * 0x110000 | (v >> 4 & 15) * 0x1100 | (v & 15) * 0x11; }
static u32 cia8(u32 v) { return v >> 8 << 24 | (v & 255) * 0x10101; }
static u32 pal_colour(const TexWanted *w, u32 i) { u32 a = w->pal + i * 2; if (a >= RAM_SIZE) return 0; u32 v = RAM16(a); return w->pal_format == 0 ? cia8(v) : w->pal_format == 1 ? c565(v) : c5a3(v); }
static u32 colour(const TexWanted *w, u32 v) {       /* what the number in the texture stands for */
	switch (w->format) {
	case 0: return v * 0x11111111; case 1: return v * 0x01010101; case 2: return (v >> 4) * 0x11000000 | (v & 15) * 0x111111;
	case 3: return cia8(v); case 4: return c565(v); case 5: return c5a3(v); case 8: case 9: return pal_colour(w, v); case 10: return pal_colour(w, v & 0x3FFF);
	}
	return v;
}
static u16 shrink(u32 c, int f) {
	return f == T_565 ? (c >> 8 & 0xF800) | (c >> 5 & 0x7E0) | (c >> 3 & 31) : f == T_1555 ? (c >> 16 & 0x8000) | (c >> 9 & 0x7C00) | (c >> 6 & 0x3E0) | (c >> 3 & 31) : (c >> 16 & 0xF000) | (c >> 12 & 0xF00) | (c >> 8 & 0xF0) | (c >> 4 & 15);
}
static int alpha_of(u32 c, int was) { u32 a = c >> 24; return a == 255 ? was : a < 8 ? was | 1 : a > 247 ? was : 2; }
#define WORD(a) RAM32(a)
static void cmpr_colours(u32 v, u32 *c) {
	u32 a = v >> 16, b = v & 0xFFFF; c[0] = c565(a); c[1] = c565(b);
	u32 r = 0, s = 0; for (int i = 0; i < 24; i += 8) { u32 x = c[0] >> i & 255, y = c[1] >> i & 255; if (a > b) r |= (x * 5 + y * 3) >> 3 << i, s |= (x * 3 + y * 5) >> 3 << i; else r |= (x + y) >> 1 << i; }
	c[2] = r | 0xFF000000; c[3] = a > b ? s | 0xFF000000 : r;
}
/* Into lines of pw points, STRIP lines at a time; half: only every second point and line. look: what format does it get? */
#define STRIP 32
static u16 strip[1024 * STRIP] __attribute__((aligned(32))), edge[1024];
static int convert(const TexWanted *w, const void *bake, int pw, int ph, int half, int from, int look, int t) {
	u16 *const out = strip; int f = w->format, bw = block[f].w, bh = block[f].h, kind = 0; u32 at = w->at, bytes = bw * bh * block[f].bits / 8; static u32 pc[256]; static u16 ps[256];
	int cols = (w->w + bw - 1) / bw, rows = (w->h + bh - 1) / bh, table = f == 0 || f == 1 || f == 2 || f == 8 || f == 9;
#define OWN(c) (bake ? tex_bake(bake, c) : (c))
	if (look) {                                     /* does it have alpha? */
	if (table) { int n = f == 0 || f == 8 ? 16 : 256; for (int i = 0; i < n; i++) { u32 c = colour(w, i); pc[i] = OWN(c); kind = alpha_of(pc[i], kind); } }
	else if (w->alpha) {
		u32 n = size_of(w); kind = 0;
		if (f == 6) { for (u32 a = at; a < at + n && kind < 2; a += 64) for (int i = 0; i < 32 && kind < 2; i += 4) { u32 v = WORD(a + i); kind = alpha_of(v, kind); kind = alpha_of(v << 16, kind); } }
		else if (f == 14) { for (u32 a = at; a < at + n && !kind; a += 8) { u32 v = WORD(a); if (v >> 16 <= (v & 0xFFFF)) kind = 1; } }
		else if (f == 5) { for (u32 a = at; a < at + n && kind < 2; a += 4) { u32 v = WORD(a); if ((v & 0x80008000) != 0x80008000) { if (!(v >> 31)) kind = alpha_of(c5a3(v >> 16), kind); if (!(v >> 15 & 1)) kind = alpha_of(c5a3(v & 0xFFFF), kind); } } }
		else if (f == 3 || f == 10) kind = 2;
		if (bake) kind = kind > 1 ? 2 : 2;
	}
	if (!w->alpha) kind = 0;
	t = kind == 2 ? T_4444 : kind == 1 ? T_1555 : T_565; if (table) for (int i = 0; i < 256; i++) ps[i] = shrink(pc[i], t);
	return t; }
	u32 mw = half ? w->w >> 1 : w->w, mh = half ? w->h >> 1 : w->h; static u16 tile[64]; u32 last = 0; u16 last_s = shrink(OWN(0), t);
#define ONE(c) ({ u32 c_ = (c); if (c_ != last) { last = c_; last_s = shrink(OWN(c_), t); } last_s; })
	int direct = !bake && ((f == 4 && t == T_565));
	const int lines = half ? bh >> 1 : bh, upto = (from + STRIP) / lines < rows ? (from + STRIP) / lines : rows; at += (u32)(from / lines) * cols * bytes;
	if (half && direct && !(mw & 1) && !(mh & 1) && at + (u32)(upto - from / lines) * cols * bytes <= RAM_SIZE) {        /* programs that paint their whole picture themselves do it with this one */
		for (int y = from / lines; y < upto; y++, at += cols * 32) {
			const u32 *v = &WORD(at); u32 *q = (u32 *)(out + (y * 2 - from) * pw), *const e = q + (mw >> 1); const int next = pw >> 1; const int two = y * 2 + 1 < (int)mh;
			for (; q < e; q++, v += 8) { __builtin_prefetch(v + 24); q[0] = v[0] >> 16 | (v[1] & 0xFFFF0000); if (two) q[next] = v[4] >> 16 | (v[5] & 0xFFFF0000); }
		}
	} else
	for (int y = from / lines; y < upto; y++) for (int x = 0; x < cols; x++, at += bytes) {
		u16 *d = tile;
		if (at + bytes > RAM_SIZE) return t;
		if (direct && !half && x * 4 + 4 <= (int)mw && y * 4 + 4 <= (int)mh) {        /* two points at once: only their order changes */
			const u32 *v = &WORD(at); u32 *q = (u32 *)(out + (y * 4 - from) * pw + x * 4); const int next = pw >> 1;
			for (int l = 0; l < 4; l++, v += 2, q += next) { const u32 a = v[0], b = v[1]; q[0] = a >> 16 | a << 16; q[1] = b >> 16 | b << 16; } continue;
		}
		switch (f) {
		case 0: case 8: for (int i = 0; i < 32; i += 4) { u32 v = WORD(at + i); for (int k = 28; k >= 0; k -= 4) *d++ = ps[v >> k & 15]; } break;
		case 1: case 2: case 9: for (int i = 0; i < 32; i += 4) { u32 v = WORD(at + i); d[0] = ps[v >> 24]; d[1] = ps[v >> 16 & 255]; d[2] = ps[v >> 8 & 255]; d[3] = ps[v & 255]; d += 4; } break;
		case 6: for (int i = 0; i < 32; i += 4) { u32 v = WORD(at + i), g = WORD(at + 32 + i); d[0] = ONE((v & 0xFFFF0000) | g >> 16); d[1] = ONE(v << 16 | (g & 0xFFFF)); d += 2; } break;
		case 14: for (int b = 0; b < 4; b++) {
			static u32 was; static u16 s[4]; u32 v = WORD(at + b * 8), i = WORD(at + b * 8 + 4); if (v != was || !(x | y | b)) { u32 c[4]; was = v; cmpr_colours(v, c); for (int k = 0; k < 4; k++) s[k] = shrink(OWN(c[k]), t); }
			u16 *q = tile + (b & 1) * 4 + (b >> 1) * 32; for (int l = 0; l < 4; l++, q += 8, i <<= 8) { q[0] = s[i >> 30]; q[1] = s[i >> 28 & 3]; q[2] = s[i >> 26 & 3]; q[3] = s[i >> 24 & 3]; }
		} break;
		default:
			if (direct) for (int i = 0; i < 32; i += 4) { u32 v = WORD(at + i); d[0] = v >> 16; d[1] = v; d += 2; }
			else if (f == 5 && !bake && t == T_1555) for (int i = 0; i < 32; i += 4) { u32 v = WORD(at + i); d[0] = v >> 31 ? v >> 16 : 0; d[1] = v & 0x8000 ? v : 0; d += 2; }
			else for (int i = 0; i < 32; i += 4) { u32 v = WORD(at + i); u32 a = colour(w, v >> 16), b = colour(w, v & 0xFFFF); d[0] = ONE(a); d[1] = ONE(b); d += 2; }
		}
		if (!half) { u32 px = x * bw, py = y * bh - from, n = mw - px < (u32)bw ? mw - px : (u32)bw; for (int l = 0; l < bh && py + from + l < mh; l++) { const u16 *s = tile + l * bw; u16 *q = out + (py + l) * pw + px; for (u32 i = 0; i < n; i++) q[i] = s[i]; } }
		else for (int l = 0; l < bh; l += 2) for (int i = 0; i < bw; i += 2) { u32 px = (x * bw + i) >> 1, py = (y * bh + l) >> 1; if (px < mw && py < mh) out[(py - from) * pw + px] = tile[l * bw + i]; }
	}
	/* the rest: once more the same if it repeats, else the edge */
	for (u32 y = from; y < mh && y < (u32)from + STRIP; y++) { u16 *q = out + (y - from) * pw; if (w->wrap_s && !(pw % mw)) for (int i = mw; i < pw; i++) q[i] = q[i - mw]; else for (int i = mw; i < pw; i++) q[i] = q[mw - 1]; if (y == mh - 1) memcpy(edge, q, pw * 2); }
	for (int y = (int)mh > from ? mh : from; y < ph && y < from + STRIP; y++) memcpy(out + (y - from) * pw, w->wrap_t && !(ph % mh) ? out + (y - mh) * pw : edge, pw * 2);      /* the first case is for very small ones */
	return t;
}
static int pow2(int n) { int p = 8; while (p < n) p <<= 1; return p; }
static int hash_of(const TexWanted *w, u32 bake) { u32 h = (w->at >> 5) * 0x9E3779B1u ^ bake ^ w->pal; return (h ^ h >> 11 ^ h >> 21) & 255; }
static void drop(int i) {
	Entry *e = &known[i]; if (e->tex >= 0) draw_free(e->tex); e->tex = -1; u16 *q = &head[hash_of(&e->w, e->bake)]; while (*q && *q != i) q = &known[*q].next; if (*q) *q = e->next; e->next = 0; e->w.w = 0;
}
static int oldest(int also) { int b = 0; for (int i = 1; i < count; i++) if (known[i].w.w && (also || known[i].used != frame) && (!b || known[i].used < known[b].used)) b = i; return b; }
int tex_less(void) { const int i = oldest(0); if (!i || frame - known[i].used < 4) return 0; drop(i); return 1; }        /* the program needs the memory: one that no picture of late has shown. 0: there is none */
static int tight;                                   /* a texture had to go that the picture before this one showed: there are more than fit, so large ones get half the size from now on */
static int make(Entry *e, const void *bake) {
	const TexWanted *w = &e->w; int half = (u32)w->w * w->h > 512 * 512 || w->w > 512 && w->h > 512 || tight && (u32)w->w * w->h >= 128 * 128 && !((w->w | w->h) & 3), mw = half ? w->w >> 1 : w->w, mh = half ? w->h >> 1 : w->h, pw = pow2(mw), ph = pow2(mh); if (!mw || !mh) return -1;
	if (pw > 1024) return -1; int f = convert(w, bake, pw, ph, half, 0, 1, 0), t; stats.textures++; stats.texels += pw * ph;
	while ((t = draw_texture(e->tex, pw, ph, f)) < 0) { e->tex = -1; int i = oldest(0); if (!i) break; if (!tight && frame - known[i].used < 3) tight = 1; drop(i); }
	if (t >= 0) for (int y = 0; y < ph; y += STRIP) { convert(w, bake, pw, ph, half, y, 0, f); draw_rows(t, y, ph < STRIP ? ph : STRIP, strip); }
	e->tex = t; e->su = (float)mw / pw; e->sv = (float)mh / ph; e->alpha = f == T_4444 ? 2 : f == T_1555; return t < 0 ? -1 : 0;
}
int tex_get(const TexWanted *w_, const void *bake, u32 key, TexGot *g) {
	TexWanted w = *w_; u32 n = size_of(&w), pn = pal_size(w.format); if (w.at >= RAM_SIZE || n > RAM_SIZE - w.at) return -1; if (!pn) w.pal = w.pal_format = 0;
	for (int i = 0; i < 8; i++) if (target[i].at == w.at && target[i].tex >= 0) {
		if (target[i].sign != sign_of(w.at, n < 4096 ? n : 4096)) { draw_free(target[i].tex); target[i].tex = -1; continue; }
		g->tex = target[i].tex; g->su = target[i].su; g->sv = target[i].sv; g->alpha = 0; return 0;
	}
	w.smooth = 0; int h = hash_of(&w, key), i = head[h]; while (i && (memcmp(&known[i].w, &w, sizeof w) || known[i].bake != key)) i = known[i].next;
	if (!i) {
		if (count < ENTRIES) i = count++; else { for (i = 1; i < count && known[i].w.w; i++) {} if (i == count) { i = oldest(1); drop(i); } }
		Entry *e = &known[i]; memset(e, 0, sizeof *e); e->w = w; e->bake = key; e->tex = -1; e->next = head[h]; head[h] = i; e->used = frame;
		e->sum = sum(w.at, n, 1, 1); if (pn && w.pal < RAM_SIZE - pn) e->sum = sum(w.pal, pn, e->sum, 1); e->sign = sign_of(w.at, n); e->gen = tex_gen++; if (make(e, bake)) { drop(i); return -1; }
	} else {
		Entry *e = &known[i]; int look = newer(w.at, n, e->gen) || (pn && w.pal < RAM_SIZE - pn && newer(w.pal, pn, e->gen));
		if (!look && e->used != frame) look = e->sign != sign_of(w.at, n);
		if (look) {
			/* what is new each time, a film or a picture the processor paints, is not worth the sum: only now and then, whether it still is */
			int new = e->moves > 4 && e->moves & 7; u32 s = e->sum; e->gen = tex_gen++;
			if (!new) { s = sum(w.at, n, 1, 1); if (pn && w.pal < RAM_SIZE - pn) s = sum(w.pal, pn, s, 1); new = s != e->sum || e->moves > 4; if (s == e->sum) e->moves = 0; }
			if (new) { if (s != e->sum || e->moves) e->moves = e->moves == 255 ? 8 : e->moves + 1; e->sum = s; e->sign = sign_of(w.at, n); if (e->used == frame && e->tex >= 0) { draw_free(e->tex); e->tex = -1; } if (make(e, bake)) { drop(i); return -1; } }
		}
		e->used = frame;
	}
	g->tex = known[i].tex; g->su = known[i].su; g->sv = known[i].sv; g->alpha = known[i].alpha; return 0;
}
void tex_target(u32 at, int w, int h, int tex, int tw, int th) {
	int b = 0; for (int i = 0; i < 8; i++) { if (target[i].at == at) { b = i; break; } if (target[i].when < target[b].when) b = i; }
	if (target[b].tex >= 0 && target[b].at) draw_free(target[b].tex); if (at >= RAM_SIZE) { draw_free(tex); return; }
	target[b].at = at; target[b].w = w; target[b].h = h; target[b].tex = tex; target[b].su = (float)w / tw; target[b].sv = (float)h / th; target[b].when = frame + 1; target[b].sign = sign_of(at, 4096 < RAM_SIZE - at ? 4096 : 4);
}
void tex_forget(void) { tight = 0; for (int i = 1; i < count; i++) if (known[i].w.w) drop(i); count = 1; for (int i = 0; i < 8; i++) { if (target[i].at && target[i].tex >= 0) draw_free(target[i].tex); target[i].at = 0; target[i].tex = -1; target[i].when = 0; } }
