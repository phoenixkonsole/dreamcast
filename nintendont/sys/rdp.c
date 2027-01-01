/* The drawing processor of the N64: its commands become polygons of the PowerVR.
 *
 * Every combination of colours is a sum of the texture times something and something else, as long as the texture
 * is only there once: exactly what the PowerVR does with the two colours of a corner. What is more complicated is
 * calculated into the texture itself.
 * The order in which things are drawn becomes depth, so solid, cut out and transparent polygons can go into the
 * three lists of the PowerVR.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "rdp.h"

struct Rdp rdp;
static u32 tmem[1024]; static u32 tmem_age = 1;
/* the last block that was loaded: it is only copied when somebody wants to see it in the TMEM. Most textures are known,
 * and that can be seen where they come from */
static struct Late { const u32 *s; u32 at, end; int dxt, on; u32 pitch, line, k, h; } late;    /* on: 1 a block, 2 a tile: h lines of k words, 3 a block with 32 bits a point: k words in each half */
/* blocks from before that one which it does not cover completely, the oldest first: something of them may still be needed. Without late there are none */
#define EARLY 6
static struct Late early[EARLY]; static int nearly;
static u32 early_end(void) { u32 e = late.end; for (int i = 0; i < nearly; i++) if (early[i].end > e) e = early[i].end; return e; }
/* Where the words at..end of the TMEM can be read without copying anything: NULL when that is not possible, tmem when none of the blocks has something of
 * them, or the words of the last block that has. what: its number for the key, 0 for tmem. The result counts from 0 like tmem */
static const u32 *from_where(u32 at, u32 end, u32 *what) {
	*what = 0; if (!late.on) return tmem; if (late.on != 1 || end > 1024) return NULL;
	const struct Late *q = &late; int i = nearly; while (q->end <= at || q->at >= end) { if (!i) return tmem; q = &early[--i]; }
	if (q->on != 1 || at < q->at || end > q->end) return NULL;
	*what = (q->dxt << 10 ^ (at - q->at)) * 0x01000193u + 0x7777; return q->s - q->at;
}
static void settle_(void);
static inline void settle(void) { if (late.on) settle_(); }
/* The palettes in the upper half of the TMEM, where each colour lies four times: here once, as in the memory they come from.
 * pal_known: which 16 colours are the same here as there; pal_turn: they changed; pal_sum: of 16 colours each, and of all */
static u32 pal[128], pal_known, pal_turn = 1; static struct { u32 turn, a, b; } pal_sum[17];
static void pal_lost(void) { pal_known = 0; pal_turn++; }
static void pal_add(int which, u32 *a, u32 *b) {
	__typeof__(&pal_sum[0]) q = &pal_sum[which];
	if (q->turn != pal_turn) { u32 x = 1, y = 0; const u32 *p = &tmem[512 + (which & 15) * 32]; for (int i = which == 16 ? 256 : 16; i; i--, p += 2) { x = (x ^ *p) * 0x01000193u; y = (y << 5 | y >> 27) + *p; } q->turn = pal_turn; q->a = x; q->b = y; }
	*a = (*a ^ q->a) * 0x01000193u; *b = (*b << 5 | *b >> 27) + q->b;
}
static u32 turn = 1; void rdp_settle(void) { settle(); turn++; }       /* turn: as long as it stays, the program does not run and its memory stays as it is */
#define TB(a) (((u8 *)tmem)[((a) & 4095) ^ 3])
#define TH(a) (*(u16 *)((u8 *)tmem + (((a) & 4094) ^ 2)))

/* ---- what is shown */
static struct {
	u32 addr;                           /* picture that is drawn */
	int size;                           /* bytes of a point */
	int things;                         /* drawn since it began */
	int complete;                       /* the end of the list was reached */
	int filled; u32 fill, span; int width;          /* memory was filled with this, too */
	int dark;
	int wide;                           /* points in a line of the memory */
} scene;
static u32 seen_origin; static int quiet;       /* pictures since the RDP drew last */
/* What was in the memory of a picture when the RDP was first seen to draw it. That does not get there here: as long as it is
 * the same, the program has drawn nothing by itself, it only takes its time for the next one */
static struct { u32 at, sum; } drawn[6]; static int ndrawn;
static float zlevel, zbase, near_iw, nearest; static int in_depth, epochs, far_since;
#define STEP 1.000008f
static struct { s16 x0, y0, x1, y1; } part[8]; static int parts, part_epochs; static float part_level, high;       /* fields of the picture whose depth was cleared by themselves: they do not touch, so all can begin at the same level */
/* Things with depth lie between zbase and zbase * DEEP, what follows on them above that. Twice in a picture, and the end must stay below 170000: from
 * there on Flycast takes all for equally near. So it begins low; DEEP is how much farther than the nearest point something may be:
 * with 16384 a house and a ship vanished behind the sky */
#define DEEP 65536.f
/* The nearest point there was is the measure for all others. One that was much too near, once, must not be it for ever: what is far away
 * would then lie behind the sky. Between two pictures it goes back when nothing came near it for 30 of them */
static void depth_measure(void) {
	if (near_iw > 1) { if (nearest * 4 > near_iw) far_since = 0; else if (++far_since == 30) { near_iw = nearest * 2 > 1 ? nearest * 2 : 1; far_since = 0; } else return; }
	nearest = 0;
}
/* A rectangle may have a fixed depth, in the numbers of the N64. These lie on a line over 1/w, and which one the triangles tell:
 * line_b * z + line_a = 1/w. line_age: the picture it is from, 0: not known */
static float line_a, line_b; static u32 line_age;
static void depth_line(const Point *a, const Point *b, u32 now) {
	float d = a->iw - b->iw, h = a->z - b->z; if (fabsf(d) < a->iw * .02f || d * h >= 0 || a->z <= 0 || b->z <= 0 || a->z >= 1 || b->z >= 1) return;
	line_b = d / h; line_a = a->iw - line_b * a->z; line_age = now;
}
static int had_depth, has_depth;                    /* is there something with depth in the last picture, in this one */
static int piled;                                   /* the fields of the pile are of this picture */
static void depth_reset(void) { piled = 0; had_depth = has_depth; has_depth = 0; zlevel = 1 / 430000.f; in_depth = 0; epochs = 0; zbase = 0; parts = 0; high = 0; }

/* ---- textures */
#define TEXTURES 1024
typedef struct { u64 key, exact; int tex; u16 w, h; u32 used; s16 next; u8 cut, blend; } Tex;
static Tex cache[TEXTURES]; static s16 bucket[256]; static u32 frame_no = 1; static int cached;
static u32 cache_turn;                              /* changes when places in the cache change */
static void bufs_clear(void);
static void cache_clear(void) { cache_turn++; for (int i = 0; i < cached; i++) draw_free(cache[i].tex); cached = 0; memset(bucket, -1, sizeof bucket); }
static void cache_rehash(void) { cache_turn++; memset(bucket, -1, sizeof bucket); for (int i = 0; i < cached; i++) { int b = cache[i].key & 255; cache[i].next = bucket[b]; bucket[b] = i; } }
static void cache_old(int most) {                  /* throws away what was not used for the longest time */
	u32 limit = frame_no - 1; int n = 0;
	u32 old = frame_no; for (int i = 0; i < cached; i++) if (cache[i].used < old) old = cache[i].used;
	if (old < limit) limit = old + (limit - old) / 2;
	for (int i = 0; i < cached; ) { if (cache[i].used <= limit && n < most) { draw_free(cache[i].tex); cache[i] = cache[--cached]; n++; } else i++; }
	cache_rehash();
}

static int ntluts; static void tluts_now(void); /* palettes that are still to be loaded */
void rdp_reset(void) { ntluts = 0; pal_lost();
	bufs_clear(); cache_clear(); memset(&rdp, 0, sizeof rdp); memset(&scene, 0, sizeof scene); depth_reset();
	rdp.width = 320; rdp.height = 240; rdp.sx1 = 320 * 4; rdp.sy1 = 240 * 4; rdp.dirty = 3; tmem_age++; late.on = nearly = 0; near_iw = 1; seen_origin = 0; quiet = 0; memset(drawn, 0, sizeof drawn); ndrawn = 0;
}

static u32 yuv(int y, int u, int v) {               /* photos and films */
	y = (y - 16) * 298 + 128; u -= 128; v -= 128; int r = (y + 409 * v) >> 8, g = (y - 100 * u - 208 * v) >> 8, b = (y + 516 * u) >> 8;
#define CUT(c) (c < 0 ? 0 : c > 255 ? 255 : c)
	return CUT(r) | CUT(g) << 8 | CUT(b) << 16 | 0xFF000000;
}
static void texel_row(const Tile *t, int y, int x0, int n, int tlut, u32 *out) {    /* colours as ABGR: r in the lowest byte */
	u32 at = t->tmem * 8 + y * t->line * 8, odd = y & 1 ? 4 : 0;
#define RGBA5551(v) ({ u32 v_ = (v), r_ = v_ >> 11, g_ = v_ >> 6 & 31, b_ = v_ >> 1 & 31; (r_ << 3 | r_ >> 2) | (g_ << 3 | g_ >> 2) << 8 | (b_ << 3 | b_ >> 2) << 16 | (v_ & 1 ? 0xFF000000 : 0); })
#define IA(i, a) ((i) * 0x010101u | (u32)(a) << 24)
	for (int k = 0; k < n; k++) {
		int x = x0 + k; u32 c;
		switch (t->siz) {
		case 0: {
			int v = TB((at + (x >> 1)) ^ odd); v = x & 1 ? v & 15 : v >> 4;
			if (t->fmt == 2 || tlut) { u32 p = TH(0x800 + (t->pal * 16 + v) * 8); c = tlut == 3 ? IA(p >> 8, p & 255) : RGBA5551(p); }
			else if (t->fmt == 3) { int i = v >> 1; i = i << 5 | i << 2 | i >> 1; c = IA(i, v & 1 ? 255 : 0); }
			else c = IA(v * 17, v * 17);
			break;
		}
		case 1: {
			int v = TB((at + x) ^ odd);
			if (t->fmt == 2 || tlut) { u32 p = TH(0x800 + v * 8); c = tlut == 3 ? IA(p >> 8, p & 255) : RGBA5551(p); }
			else if (t->fmt == 3) c = IA((v >> 4) * 17, (v & 15) * 17);
			else c = IA(v, v);
			break;
		}
		case 2: { u32 v = TH((at + x * 2) ^ odd); if (t->fmt == 1) { u32 p = (at + (x & ~1) * 2) ^ odd; c = yuv(v & 255, TH(p) >> 8, TH(p + 2) >> 8); break; } c = t->fmt == 3 ? IA(v >> 8, v & 255) : t->fmt == 4 ? IA(v >> 8, 255) : RGBA5551(v); break; }
		default: { u32 rg = TH(((at + x * 2) ^ odd) & 0x7FF), ba = TH((((at + x * 2) ^ odd) & 0x7FF) | 0x800); c = rg >> 8 | (rg & 255) << 8 | ba >> 8 << 16 | (ba & 255) << 24; }
		}
		out[k] = c;
	}
}

static u32 texel_of(const Tile *t, int v, int tlut) {  /* the same for one value of 4 or 8 bits */
	if (t->fmt == 2 || tlut) { u32 p = TH(0x800 + ((t->siz ? 0 : t->pal * 16) + v) * 8); return tlut == 3 ? IA(p >> 8, p & 255) : RGBA5551(p); }
	if (t->siz) return t->fmt == 3 ? IA((v >> 4) * 17, (v & 15) * 17) : IA(v, v);
	if (t->fmt == 3) { int i = v >> 1; i = i << 5 | i << 2 | i >> 1; return IA(i, v & 1 ? 255 : 0); }
	return IA(v * 17, v * 17);
}

/* a picture that lies in memory as a whole, for rdp_image: it does not go through the TMEM */
static struct { int on, stride, x, y; u32 at; } big;
static void big_row(const Tile *t, int y, int n, int tlut, u32 *out) {
	u32 at = big.at + (((y + big.y) * big.stride * 4 << t->siz) >> 3); int x0 = big.x;
	if (at + (((x0 + n) * 4 << t->siz) >> 3) + 4 > rdram_size) { memset(out, 0, n * 4); return; }
	for (int k = 0; k < n; k++) {
		int x = x0 + k; u32 c;
		switch (t->siz) {
		case 0: {
			int v = RAM8(at + (x >> 1)); v = x & 1 ? v & 15 : v >> 4;
			if (t->fmt == 2 || tlut) { u32 p = TH(0x800 + (t->pal * 16 + v) * 8); c = tlut == 3 ? IA(p >> 8, p & 255) : RGBA5551(p); }
			else if (t->fmt == 3) { int i = v >> 1; i = i << 5 | i << 2 | i >> 1; c = IA(i, v & 1 ? 255 : 0); } else c = IA(v * 17, v * 17);
			break;
		}
		case 1: { int v = RAM8(at + x); if (t->fmt == 2 || tlut) { u32 p = TH(0x800 + v * 8); c = tlut == 3 ? IA(p >> 8, p & 255) : RGBA5551(p); } else if (t->fmt == 3) c = IA((v >> 4) * 17, (v & 15) * 17); else c = IA(v, v); break; }
		case 2: { u32 v = RAM16(at + x * 2); if (t->fmt == 1) { c = yuv(v & 255, RAM8(at + (x & ~1) * 2), RAM8(at + (x & ~1) * 2 + 2)); break; } c = t->fmt == 3 ? IA(v >> 8, v & 255) : RGBA5551(v); break; }
		default: { u32 v = RAM32(at + x * 4); c = v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24; }
		}
		out[k] = c;
	}
}

/* ---- the colour combiner. Numbers are 0..1 */
enum { V_T, V_S, V_SA };                            /* what differs from point to point: texture, colour, its alpha */
typedef struct { float t, k; } Aff;                 /* t * texture + k */
static struct {
	Look look;
	float m[4][4], k[4][4];                         /* for r, g, b, a: constant part, times the colour, times its alpha, times both */
	u8 textured, shaded, foggy, solid, cross;       /* cross: colour and alpha of the corners are multiplied somewhere */
	u8 variant;                                     /* 1: the texture's alpha as colour, 2: calculated completely */
	u8 inverse;                                     /* bits: these colours of the texture are the other way round */
	const Tex *tex; float us, vs, uo, vo;           /* texels to 0..1 */
	int cut, nw, nh; int tile; int flat_one; int direct;             /* the colours of the corners as they are */
	int quick; float run[24];                       /* the same as m and k, one after the other as they are needed: for corners with colours that are not multiplied */
} st;

typedef struct { float t0[4], t1[4], shade[4], comb[4]; } In;
static float c_prim[4], c_env[4];
static struct { u8 a[4], c[4]; } cc[2];             /* sources: colour, alpha */
static void comb_decode(void) {
	u32 h = rdp.comb[0], l = rdp.comb[1];
	cc[0].c[0] = h >> 20 & 15; cc[0].c[2] = h >> 15 & 31; cc[0].a[0] = h >> 12 & 7; cc[0].a[2] = h >> 9 & 7; cc[1].c[0] = h >> 5 & 15; cc[1].c[2] = h & 31;
	cc[0].c[1] = l >> 28; cc[1].c[1] = l >> 24 & 15; cc[1].a[0] = l >> 21 & 7; cc[1].a[2] = l >> 18 & 7; cc[0].c[3] = l >> 15 & 7; cc[0].a[1] = l >> 12 & 7; cc[0].a[3] = l >> 9 & 7;
	cc[1].c[3] = l >> 6 & 7; cc[1].a[1] = l >> 3 & 7; cc[1].a[3] = l & 7;
}
/* where the sources of a cycle lie in In: resolved once, combine() is called for every colour of a texture */
static float consts[3][4] = { { 0, 0, 0, 0 }, { 1, 1, 1, 1 }, { .5f, .5f, .5f, .5f } }, lodf;
typedef struct { s16 at; u8 step; const float *p; } Src;     /* p, or a place in In; step 0: the same for all colours */
static Src src_c[2][4], src_a[2][4];
#define INAT(f) (s16)(offsetof(In, f) / 4)
static Src source_of(int slot, int v, int alpha, int swap) {
	Src s = { -1, 1, consts[0] }; int t0 = swap ? INAT(t1) : INAT(t0), t1 = swap ? INAT(t0) : INAT(t1);
	if (alpha) {
		s.step = 0;
		if (slot == 2) switch (v) { case 1: s.at = t0 + 3; break; case 2: s.at = t1 + 3; break; case 3: s.p = &c_prim[3]; break; case 4: s.at = INAT(shade) + 3; break; case 5: s.p = &c_env[3]; break; case 6: s.p = &lodf; break; }
		else switch (v) { case 0: s.at = INAT(comb) + 3; break; case 1: s.at = t0 + 3; break; case 2: s.at = t1 + 3; break; case 3: s.p = &c_prim[3]; break; case 4: s.at = INAT(shade) + 3; break; case 5: s.p = &c_env[3]; break; case 6: s.p = consts[1]; break; }
		return s;
	}
	switch (v) { case 0: s.at = INAT(comb); return s; case 1: s.at = t0; return s; case 2: s.at = t1; return s; case 3: s.p = c_prim; return s; case 4: s.at = INAT(shade); return s; case 5: s.p = c_env; return s; }
	switch (slot) {
	case 0: if (v == 6) s.p = consts[1]; else if (v == 7) s.p = consts[2]; break;
	case 2: s.step = 0; switch (v) { case 7: s.at = INAT(comb) + 3; break; case 8: s.at = t0 + 3; break; case 9: s.at = t1 + 3; break; case 10: s.p = &c_prim[3]; break; case 11: s.at = INAT(shade) + 3; break; case 12: s.p = &c_env[3]; break; case 14: s.p = &lodf; break; } break;
	case 3: if (v == 6) s.p = consts[1]; break;
	}
	return s;
}
static void combine_prepare(void) {
	lodf = rdp.lod / 255.f; int two = CYCLE == CYC_2;
	for (int n = !two; n < 2; n++) for (int i = 0; i < 4; i++) { src_c[n][i] = source_of(i, cc[n].c[i], 0, n == 1 && two); src_a[n][i] = source_of(i, cc[n].a[i], 1, n == 1 && two); }
}
/* which of the registers change what the combiner gives: the others may change as they like, the texture stays the same */
static void combine_reads(u32 *prim, u32 *env, u32 *lod) {
	static struct { u32 h, l, c, prim, env, lod; } was = { 0, 0, 9 };
	if (was.h == rdp.comb[0] && was.l == rdp.comb[1] && was.c == CYCLE) { *prim = was.prim; *env = was.env; *lod = was.lod; return; }
	*prim = *env = *lod = 0;
	for (int n = CYCLE == CYC_2 ? 0 : 1; n < 2; n++) {
		const u8 *c = cc[n].c, *a = cc[n].a; int factor = c[0] != c[1] && c[2] < 16, afactor = a[0] != a[1] && a[2] != 7;
		for (int i = factor ? 0 : 3; i < 4; i++) { if (c[i] == 3) *prim |= ~255u; if (c[i] == 5) *env |= ~255u; }
		if (factor) { if (c[2] == 10) *prim |= 255; if (c[2] == 12) *env |= 255; if (c[2] == 13 || c[2] == 14) *lod = ~0u; }
		for (int i = afactor ? 0 : 3; i < 4; i++) { if (a[i] == 3) *prim |= 255; if (a[i] == 5) *env |= 255; }
		if (afactor && (a[2] == 0 || a[2] == 6)) *lod = ~0u;
	}
	was.h = rdp.comb[0]; was.l = rdp.comb[1]; was.c = CYCLE; was.prim = *prim; was.env = *env; was.lod = *lod;
}
static void combine(In *q, float out[4]) {
	const float *in = (const float *)q; for (int c = 0; c < 4; c++) q->comb[c] = 0;
#define SRC(s) (s.at < 0 ? s.p : in + s.at)
	for (int n = CYCLE == CYC_2 ? 0 : 1; n < 2; n++) {
		const Src *s = src_c[n]; const float *a = SRC(s[0]), *b = SRC(s[1]), *m = SRC(s[2]), *d = SRC(s[3]); int st = s[2].step;
		float r = (a[0] - b[0]) * m[0] + d[0], g = (a[1] - b[1]) * m[st] + d[1], bl = (a[2] - b[2]) * m[2 * st] + d[2];
		s = src_a[n]; float al = (*SRC(s[0]) - *SRC(s[1])) * *SRC(s[2]) + *SRC(s[3]);
		q->comb[0] = r; q->comb[1] = g; q->comb[2] = bl; q->comb[3] = al;
	}
	for (int c = 0; c < 4; c++) out[c] = q->comb[c];
}
/* Two textures into one: mostly each colour is a + b * x + c * y + d * x * y of the same colour of both. Whole numbers do then;
 * other mixtures are found out by a few trials */
static struct { int a, b, c, d; } mix_f[4];
static float bright = 1;                            /* what stands for the colour of the corners; there is none in rectangles */
static int mix_find(void) {
	float at[2][2][4]; In q; for (int c = 0; c < 4; c++) q.shade[c] = bright;
	for (int x = 0; x < 2; x++) for (int y = 0; y < 2; y++) { for (int c = 0; c < 4; c++) q.t0[c] = x, q.t1[c] = y; combine(&q, at[x][y]); }
	static const float try[3][8] = { { .1f, .9f, .4f, .7f, .8f, .3f, .6f, .2f }, { .7f, .2f, .9f, 0, .5f, .1f, .3f, 1 }, { 1, .5f, 0, .3f, .2f, .9f, 1, .6f } };
	for (int k = 0; k < 3; k++) { float o[4]; memcpy(q.t0, try[k], 16); memcpy(q.t1, try[k] + 4, 16); combine(&q, o);
		for (int c = 0; c < 4; c++) { float x = q.t0[c], y = q.t1[c], a = at[0][0][c], b = at[1][0][c] - a, e = at[0][1][c] - a, d = at[1][1][c] - a - b - e; if (fabsf(a + b * x + e * y + d * x * y - o[c]) > .003f) return 0; } }
	for (int c = 0; c < 4; c++) { float a = at[0][0][c], b = at[1][0][c] - a, e = at[0][1][c] - a, d = at[1][1][c] - a - b - e; if (fabsf(a) + fabsf(b) + fabsf(e) + fabsf(d) > 30) return 0;
		mix_f[c].a = a * 255 * 65536 + 32768; mix_f[c].b = b * 65536; mix_f[c].c = e * 65536; mix_f[c].d = d * 65536; }
	return 1;
}
static void mix_row(u32 *p, const u32 *second, int cols, int w) {
	u32 last = 0, last2 = 0, res = 0; int have = 0;
	for (int i = 0, k = 0; i < w; i++) {
		u32 v = p[i], v2 = second[k]; if (++k == cols) k = 0;
		if (!have || v != last || v2 != last2) { have = 1; last = v; last2 = v2; res = 0;
			for (int c = 0; c < 4; c++) { int x = v >> c * 8 & 255, y = v2 >> c * 8 & 255, o = (mix_f[c].a + mix_f[c].b * x + mix_f[c].c * y + mix_f[c].d * (int)((x * y * 257u + 32768) >> 16)) >> 16; if (o & ~255) o = o < 0 ? 0 : 255; res |= (u32)o << c * 8; } }
		p[i] = res;
	}
}
static int first_used;                              /* the first of two textures is not only there, but also looked at */
static void uses(int *tex, int *texa_in_rgb, int *texrgb, int *shade, int *t1) {    /* which sources the current modes read */
	int from = CYCLE == CYC_2 ? 0 : 1, live = 1, lives = 0; *tex = *texa_in_rgb = *texrgb = *shade = *t1 = first_used = 0; (void)live; (void)lives;
	for (int n = from; n < 2; n++) {
		if (n == 0) {                               /* is the first half used at all? */
			int u = 0; for (int i = 0; i < 4; i++) { u |= cc[1].c[i] == 0; if (i != 2) u |= cc[1].a[i] == 0; } u |= cc[1].c[2] == 7; if (!u) continue;
		}
		int one = n == 1 && from == 0 ? 2 : 1, two = 3 - one;
		if (cc[n].c[0] == cc[n].c[1] ) { } else {
			int s = cc[n].c[2]; if (s == one || s == two) *texrgb = 1; if (s == 8 || s == 9) *texa_in_rgb = 1; if (s == 4 || s == 11) *shade = 1; if (s == two || s == 7 + two) *t1 = 1; if (s == one || s == 7 + one) first_used = 1;
			for (int i = 0; i < 2; i++) { int v = cc[n].c[i]; if (v == one || v == two) *texrgb = 1; if (v == 4) *shade = 1; if (v == two) *t1 = 1; if (v == one) first_used = 1; }
		}
		{ int v = cc[n].c[3]; if (v == one || v == two) *texrgb = 1; if (v == 4) *shade = 1; if (v == two) *t1 = 1; if (v == one) first_used = 1; }
		for (int i = 0; i < 4; i++) { if (i < 3 && (cc[n].a[0] == cc[n].a[1] || (cc[n].a[2] == 0))) continue; int v = cc[n].a[i]; if (v == one || v == two) *tex = 1; if (v == two) *t1 = 2; if (v == one) first_used = 1; if (v == 4) *shade = 1; }
	}
	*tex |= *texrgb | *texa_in_rgb;
}
static void rgba(u32 v, float *o) { for (int i = 0; i < 4; i++) o[i] = (v >> (24 - i * 8) & 255) * (1 / 255.f); }

/* ---- texture for the current state */
static int up2(int n) { int p = 8; while (p < n) p <<= 1; return p; }
static u32 hash_state, hash_base;                    /* hash_base: without what lies in the TMEM */
static const Tex *texture_(int n, int variant, int inverse, const Tile *second);
/* the same tile with the same memory gives the same texture, it need not be looked at again */
/* pictures that the program draws first and then uses as a texture: what the PowerVR drew never comes into the memory of the N64. So each is also drawn into a texture once somebody asked for it */
#define BUFS 8
static struct Buf { u32 addr, end, used, drawn, taken, sum, wanted; int width, bytes, asked, good, shown, tex; float xs, ys; } buf[BUFS]; static u32 buf_lo = ~0u, buf_hi, last_shown;
static struct { u32 at; int pitch, line, x; } from_; static Tex shot_tex;     /* where the last load came from */
static int recent = -1;                         /* one of the last pictures that were shown, in programs that copy pictures: instead of one that was left out */
static void bufs_clear(void) { if (recent >= 0) draw_free(recent); recent = -1; for (int i = 0; i < BUFS; i++) if (buf[i].tex > 0) draw_free(buf[i].tex - 1); memset(buf, 0, sizeof buf); buf_lo = ~0u; buf_hi = 0; }
static u32 buf_sum(const struct Buf *b) { u32 s = 1; for (u32 a = b->addr & ~3u; a + 4 <= b->end; a += (b->end - b->addr) / 24 & ~3u) s = s * 31 + RAM32(a); return s; }
static struct Buf *buf_at(u32 a) {
	if (a < buf_lo || a >= buf_hi) return NULL;
	for (int i = 0; i < BUFS; i++) if (a >= buf[i].addr && a < buf[i].end && frame_no - buf[i].used < 600) return &buf[i];
	return NULL;
}
static void buf_ask(u32 a) { struct Buf *b = buf_at(a); if (b && (b->good || ++b->asked < 400)) b->wanted = b->used = frame_no; }      /* many ask for something else that lies there by now */
static struct Buf *buf_drawn(u32 a, int width, int bytes, float xs, float ys, int height) {
	int k = 0; for (int i = 0; i < BUFS; i++) { if (buf[i].addr == a && buf[i].end) { k = i; goto found; } if (buf[i].used < buf[k].used) k = i; }
	if (buf[k].tex > 0) draw_free(buf[k].tex - 1); memset(&buf[k], 0, sizeof buf[k]);
found:;	struct Buf *b = &buf[k]; b->addr = a; b->width = width; b->bytes = bytes; b->end = a + (u32)width * bytes * height; if (b->end > rdram_size) b->end = rdram_size; b->xs = xs; b->ys = ys; b->drawn = b->used = frame_no;
	buf_lo = ~0u; buf_hi = 0; for (int i = 0; i < BUFS; i++) if (buf[i].end) { if (buf[i].addr < buf_lo) buf_lo = buf[i].addr; if (buf[i].end > buf_hi) buf_hi = buf[i].end; }
	return b;
}
/* does this tile hold a part of such a picture? where: its first point there */
static struct Buf *buf_tile(const Tile *t, float *x, float *y) {
	u32 a = big.on ? big.at + (u32)((big.y * big.stride + big.x) * 4 << t->siz >> 3) : from_.at; struct Buf *b = buf_at(a);
	if (!b || t->siz < 2 || (4 << t->siz) >> 3 != b->bytes || t->fmt) return NULL;
	int pitch = big.on ? big.stride * b->bytes : from_.pitch ? from_.pitch : t->line * 8, line = b->width * b->bytes; if (pitch != line) return NULL;
	if (b->taken == b->drawn && buf_sum(b) != b->sum) { b->end = b->addr; b->wanted = 0; return NULL; }      /* something else is there now */
	if (b->taken != b->drawn) {                          /* asked for only after it was shown */
		if (!b->shown || b->drawn != last_shown) return NULL;
		int i = draw_grab(b->tex - 1); if (i < 0) { if (recent < 0) return NULL; if (b->tex > 0) draw_free(b->tex - 1); i = recent; recent = -1; }
		b->tex = i + 1; b->taken = b->drawn; b->sum = buf_sum(b);
	}
	if (b->tex <= 0) return NULL;
	*x = (a - b->addr) % line / b->bytes; *y = (a - b->addr) / line; b->good = 1; return b;
}

static const Tex *texture(int n, int variant, int inverse, const Tile *second) {
	static struct { Tile t; u32 age, state, how, turn; const Tex *tex; } last[8]; static int turn;
	if (big.on || second) return texture_(n, variant, inverse, second);
	u32 how = variant << 8 | inverse | (rdp.hi & 0xC000);
	for (int i = 0; i < 8; i++) if (last[i].age == tmem_age && last[i].turn == cache_turn && last[i].state == hash_state && last[i].how == how && last[i].tex && !memcmp(&last[i].t, &rdp.tile[n], sizeof(Tile))) { ((Tex *)last[i].tex)->used = frame_no; return last[i].tex; }
	const Tex *x = texture_(n, variant, inverse, second); int i = turn++ & 7;
	last[i].t = rdp.tile[n]; last[i].age = tmem_age; last[i].state = hash_state; last[i].how = how; last[i].turn = cache_turn; last[i].tex = x; return x;
}
/* the common kinds, 16 bits or with a palette: straight into the format of the PowerVR, four points at once. Returns whether there are holes */
static u16 pal16[256];                              /* what each value of a point is there */
#define P16(v) ((u16)((v) >> 1 | (v) << 15))
static void indices(u32 v, int four, u16 *o) {      /* a word of the N64: the first point is at its top */
	const u16 *p = pal16; u32 *q = (u32 *)o;
	if (four) { q[0] = p[v >> 28] | (u32)p[v >> 24 & 15] << 16; q[1] = p[v >> 20 & 15] | (u32)p[v >> 16 & 15] << 16; v <<= 16; q[2] = p[v >> 28] | (u32)p[v >> 24 & 15] << 16; q[3] = p[v >> 20 & 15] | (u32)p[v >> 16 & 15] << 16; }
	else { q[0] = p[v >> 24] | (u32)p[v >> 16 & 255] << 16; q[1] = p[v >> 8 & 255] | (u32)p[v & 255] << 16; }
}
static int texture_16(const Tile *t, int w, int h, int cols, int pw, int ph, u16 *out) {
	u16 all = 0xFFFF;
	for (int y = 0; y < h; y++) {
		u16 *o = out + y * pw; int sy = y; if (t->maskt) { int m = 1 << t->maskt; sy = y & (m - 1); if (t->mt && y & m) sy = m - 1 - sy; }
		if (sy < y) { memcpy(o, out + sy * pw, pw * 2); continue; }
		int x = 0;
		if (big.on) {
			u32 at = big.at + (((sy + big.y) * big.stride * 4 << t->siz) >> 3); int x0 = big.x;
			if (at + (((x0 + cols) * 4 << t->siz) >> 3) + 4 > rdram_size) for (; x < cols; x++) o[x] = t->siz == 2 ? 0 : pal16[0];
			else if (t->siz == 2) { at += x0 * 2; if (!(at & 3)) { const u32 *s = &RAM32(at); for (; x + 1 < cols; x += 2) { u32 v = *s++; o[x] = P16(v >> 16 & 0xFFFF); o[x + 1] = P16(v & 0xFFFF); } } for (; x < cols; x++) { u32 v = RAM16(at + x * 2); o[x] = P16(v); } }
			else if (t->siz) { at += x0; if (!(at & 3)) { const u32 *s = &RAM32(at); for (; x + 3 < cols; x += 4) indices(*s++, 0, o + x); } for (; x < cols; x++) o[x] = pal16[RAM8(at + x)]; }
			else { if (!(x0 & 1) && !((at + (x0 >> 1)) & 3)) { const u32 *s = &RAM32(at + (x0 >> 1)); for (; x + 7 < cols; x += 8) indices(*s++, 1, o + x); } for (; x < cols; x++) { int v = RAM8(at + ((x0 + x) >> 1)); o[x] = pal16[(x0 + x) & 1 ? v & 15 : v >> 4]; } }
		} else {                                    /* there is always room for a whole word: lines have 8 points at least, and powers of two */
			u32 at = t->tmem * 2 + sy * t->line * 2; int odd = sy & 1;
			if (t->siz == 2) for (; x < cols; x += 2, at++) { u32 v = tmem[(at ^ odd) & 1023]; v = (v >> 1 & 0x7FFF7FFF) | (v & 0x00010001) << 15; *(u32 *)(o + x) = v >> 16 | v << 16; }
			else if (t->siz) for (; x < cols; x += 4, at++) indices(tmem[(at ^ odd) & 1023], 0, o + x);
			else for (; x < cols; x += 8, at++) indices(tmem[(at ^ odd) & 1023], 1, o + x);
		}
		for (x = 0; x < cols; x++) all &= o[x];
		for (x = cols; x < w; x++) { int sx = x & (cols - 1); if (t->ms && x & cols) sx = cols - 1 - sx; o[x] = o[sx]; }
		for (x = w; x < pw; x++) o[x] = o[w - 1];
	}
	for (int y = h; y < ph; y++) memcpy(out + y * pw, out + (h - 1) * pw, pw * 2);
	return !(all & 0x8000);
}
/* which values occur at all */
static void values(const Tile *t, int cols, int rows, u8 *used) {
	u8 byte[256] = { 0 }; int n = t->siz ? cols : cols >> 1;
	for (int y = 0; y < rows; y++) {
		if (big.on) {
			u32 at = big.at + (((y + big.y) * big.stride * 4 << t->siz) >> 3); if (at + (((big.x + cols) * 4 << t->siz) >> 3) + 4 > rdram_size) { used[0] = 1; continue; }
			if (t->siz) for (int x = 0; x < cols; x++) byte[RAM8(at + big.x + x)] = 1; else for (int x = big.x; x < big.x + cols; x++) { int v = RAM8(at + (x >> 1)); used[x & 1 ? v & 15 : v >> 4] = 1; }
		} else {
			u32 at = t->tmem * 8 + y * t->line * 8, odd = y & 1 ? 4 : 0; for (int x = 0; x < n; x++) byte[TB((at + x) ^ odd)] = 1;
			if (!t->siz && cols & 1) used[TB((at + n) ^ odd) >> 4] = 1;
		}
	}
	if (t->siz) memcpy(used, byte, 256); else for (int i = 0; i < 256; i++) if (byte[i]) used[i >> 4] = used[i & 15] = 1;
}
static int only_w, only_h, cut_w, cut_h;            /* a rectangle that shows a small part of a big tile */
static inline void sums(const u32 *p, u32 n, u32 *x, u32 *y) {
	u32 a = *x, b = *y;
	for (; n >= 8; n -= 8, p += 8) { a += p[0]; b += a; a += p[1]; b += a; a += p[2]; b += a; a += p[3]; b += a; a += p[4]; b += a; a += p[5]; b += a; a += p[6]; b += a; a += p[7]; b += a; }
	for (; n; n--) { a += *p++; b += a; } *x = a; *y = b + (a << 7 | a >> 25);
}
/* the same for textures that still lie in the memory of the program: many programs load the same one again and again in a picture */
static void sums_once(const u32 *p, u32 n, u32 *x, u32 *y) {
	static struct { const u32 *p; u32 n, turn, a, b; } known[128]; if (!rdp.by_list || n < 32) { sums(p, n, x, y); return; }
	u32 q = (u32)(size_t)p; __typeof__(&known[0]) k = &known[(q >> 3 ^ q >> 10 ^ n) & 127];
	if (k->p != p || k->n != n || k->turn != turn) {
		u32 a = 0, b = 0; k->p = p; k->n = n; k->turn = turn;
		for (; n >= 8; n -= 8, p += 8) { a += p[0]; b += a; a += p[1]; b += a; a += p[2]; b += a; a += p[3]; b += a; a += p[4]; b += a; a += p[5]; b += a; a += p[6]; b += a; a += p[7]; b += a; }
		for (; n; n--) { a += *p++; b += a; } k->a = a; k->b = b;
	}
	u32 a = *x + k->a; *y += k->n * *x + k->b + (a << 7 | a >> 25); *x = a;
}
static int half_u, half_v;                          /* the second texture is so much smaller, as a shift */
static int fine_u, fine_v;                          /* or it lies otherwise over the first: so many 256ths of its points for one of the first; 0: it does not */
/* A row of it for the points of the first, between its points where it has to be */
static u32 blend(u32 a, u32 b, u32 k) { u32 m = 0xFF00FF, j = 256 - k; return (((a & m) * j + (b & m) * k) >> 8 & m) | (((a >> 8 & m) * j + (b >> 8 & m) * k) & ~m); }
static int second_at(int x, int mask, int mirror, int n) {
	if (!mask) return x < 0 ? 0 : x >= n ? n - 1 : x; int m = 1 << mask; if (mirror && x & m) x = ~x; return x & (m - 1);
}
static void second_row(const Tile *t, int y, int cols, int tlut, u32 *out) {
	static u32 r[2][256]; int w = t->masks ? 1 << t->masks : ((t->sh - t->sl) >> 2) + 1, h = ((t->th - t->tl) >> 2) + 1; if (w > 256) w = 256;
	int v = (y * 2 + 1) * fine_v / 2 - 128; for (int k = 0; k < 2; k++) texel_row(t, second_at((v >> 8) + k, t->maskt, t->mt, h), 0, w, tlut, r[k]);
	for (int x = 0; x < cols; x++) {
		int u = (x * 2 + 1) * fine_u / 2 - 128, a = second_at(u >> 8, t->masks, t->ms, w), b = second_at((u >> 8) + 1, t->masks, t->ms, w);
		out[x] = blend(blend(r[0][a], r[0][b], u & 255), blend(r[1][a], r[1][b], u & 255), v & 255);
	}
}

static u32 grain; static int grained;               /* the first texture is only grain on the second one: its mean instead */
static u32 mean(const Tile *t, u32 sum) {
	static struct { u32 sum, mean; } known[16]; int k = (sum ^ sum >> 9) & 15; if (known[k].sum == sum && known[k].mean) return known[k].mean;
	static u32 row[1024]; u32 s[4] = { 0 }, n = 0; int w = t->masks ? 1 << t->masks : ((t->sh - t->sl) >> 2) + 1, h = t->maskt ? 1 << t->maskt : ((t->th - t->tl) >> 2) + 1; if (w > 256) w = 256; if (h > 256) h = 256; if (w < 1) w = 1;
	for (int y = 0; y < h; y += 1 + h / 17) { texel_row(t, y, 0, w, 0, row); for (int x = 0; x < w; x++, n++) for (int c = 0; c < 4; c++) s[c] += row[x] >> c * 8 & 255; }
	if (!n) return 0xFFFFFFFF; u32 m = 0; for (int c = 0; c < 4; c++) m |= s[c] / n << c * 8; known[k].sum = sum; return known[k].mean = m | 1;
}
/* the points of a tile alone, w times h: not what lies behind the end of its lines */
static void sum_points(const Tile *t, int w, int h, u32 *x, u32 *y) {
	u32 a = *x, b = *y; int bits = w * (t->siz == 3 ? 16 : 4 << t->siz), n = (bits + 31) >> 5; u32 end = bits & 31 ? ~0u << (32 - (bits & 31)) : ~0u;
	for (int k = 0; k < h; k++) {
		u32 at = t->tmem * 2 + k * t->line * 2, odd = k & 1;
		if (t->siz == 3) for (int i = 0; i < n; i++) { u32 m = i == n - 1 ? end : ~0u, q = (at + (i ^ odd)) & 511; a += tmem[q] & m; b += a; a += tmem[q | 512] & m; b += a; }
		else { for (int i = 0; i < n - 1; i++) { a += tmem[(at + (i ^ odd)) & 1023]; b += a; } a += tmem[(at + ((n - 1) ^ odd)) & 1023] & end; b += a; }
		b = b << 5 | b >> 27;
	}
	*x = a; *y = b;
}
/* Memory for a picture. There may be none for a big one: then not again for a while, as each try takes long and talks about it */
static void *room_for(u32 n) {
	static u32 no, since; if (no && n >= no) { if (frame_no - since < 300) return NULL; no = 0; }
	void *p = malloc(n); if (!p) no = n, since = frame_no; return p;
}
/* A picture made of wide stripes, and another one each time: two or three of them are more than the video memory holds, and what found no
 * place was black. For as long as that goes on wide textures have only half of their points in a line */
static u32 tight, wide_ones; static int tight_from;
static int half_wide(u16 *p, int w, int h, int format) {
	const u32 low = format == T_4444 ? 0x7777 : format == T_565 ? 0x7BEF : 0x3DEF, solid = format == T_1555 ? 0x8000 : 0; const u32 *from = (const u32 *)p; u32 *to = (u32 *)p;
#define HALF_OF(v) (__builtin_expect(((v) ^ (v) >> 16) & solid, 0) ? ((v) & solid ? (v) & 0xFFFF : (v) >> 16) : ((v) & (v) >> 16) + (((v) ^ (v) >> 16) >> 1 & low))
	for (int i = w * h >> 2; i; i--, from += 2) { if (!(i & 3)) __builtin_prefetch(from + 16); const u32 a = from[0], b = from[1]; *to++ = HALF_OF(a) | HALF_OF(b) << 16; }
	return w >> 1;
}
static const Tex *texture_(int n, int variant, int inverse, const Tile *second) {
	if (ntluts) tluts_now();
	const Tile *t = &rdp.tile[n]; int tlut = rdp.hi >> 14 & 3;
	int tw = ((t->sh - t->sl) >> 2) + 1, th = ((t->th - t->tl) >> 2) + 1, w, h;
	if (tw < 1) tw = 1; if (th < 1) th = 1;
	w = t->masks ? 1 << t->masks : tw; h = t->maskt ? 1 << t->maskt : th;
	/* clamped: only what is inside, or repeated until there */
	if (t->masks && t->cs && !(tw > w && !t->ms && tw > 256)) w = tw;
	if (t->maskt && t->ct && !(th > h && !t->mt && th > 256)) h = th;
	int bits = 4 << t->siz, most = t->line ? (4096 - t->tmem * 8 % 4096) / (t->line * 8) : 1024;
	if (w > 1024) w = 1024; if (h > 1024) h = 1024;
	cut_w = cut_h = 0; if (!big.on) { int k = only_w <= tw ? tw : up2(only_w); if (only_w && k < w) w = k, cut_w = 1; k = only_h <= th ? th : up2(only_h); if (only_h && k < h) h = k, cut_h = 1; }
	/* "repeated after 2048 points" means: not at all. There are only as many as fit into the memory */
	if (!big.on && t->line) {
		int k = (t->line * (t->siz == 3 ? 128 : 64)) >> (2 + t->siz);
		if (t->masks && !cut_w && w == (1 << t->masks > 1024 ? 1024 : 1 << t->masks) && w > k && w > 256 && tw <= k) w = k - tw < 16 >> t->siz ? tw : k, cut_w = 1;
		if (t->maskt && !cut_h && h == (1 << t->maskt > 1024 ? 1024 : 1 << t->maskt) && h > most && h > 256 && th <= most) h = th, cut_h = 1;
		/* repeated after far more than a line of the memory holds, and only a part of that line is shown: without this a picture of small pieces took ten megabytes */
		if (t->masks > 8 && w > k && only_w && only_w <= k && !cut_h) w = k, cut_w = 2;
		/* a tile that is bigger than the memory both ways has its size in the wrong unit: some programs do that, and only draw what is there */
		if (!t->masks && !t->maskt && !second && most > 0 && k > 0 && w > k && h > most) {
			const int wide = ((tw - 1) >> 3) + 1, high = ((th - 1) >> 3) + 1;      /* eight times too much: in the unit of the corners */
			if (!((tw - 1) & 7 || (th - 1) & 7) && wide <= k && high <= most) { if (only_w <= wide + 1 && only_h <= high + 1) w = wide, h = high, cut_w = cut_h = 2; }
			else if (!only_w && !only_h) w = k, h = most;
		}

	}
	if (!big.on && !t->line && !t->maskt && !second) h = 1;      /* all lines are the first one */
	int rows = t->maskt && h > 1 << t->maskt ? 1 << t->maskt : h; if (rows > most && most > 0) rows = most;
	int cols = t->masks && w > 1 << t->masks ? 1 << t->masks : w;
	/* the key: what is in the TMEM there, and how it is read */
	u32 a = 0x9E3779B9 ^ hash_state, b = t->fmt | t->siz << 3 | t->pal << 5 | w << 9 | h << 20, bytes = (cols * bits + 7) >> 3;
	b ^= (u32)(variant << 8 | inverse) * 0x01000193u; b = b * 31 + (t->ms << 1 | t->mt) + (t->masks << 2) + (t->maskt << 6) + (tlut << 10);
	if (variant != 2) a ^= hash_state;
	#define MIX(v) do { u32 v_ = (v); a = (a ^ v_) * 0x85EBCA6Bu; a ^= a >> 13; b = (b + v_) * 0xC2B2AE35u + (b >> 17); } while (0)
	if (big.on) {
		rows = h; cols = w; bytes = (cols * bits + 7) >> 3; b += 0x5000;
		static struct { u32 at, turn, bytes, a, b; int pitch, h; } known[16]; static int next; const u32 start = (big.at + ((big.y * big.stride * bits) >> 3) + (big.x * bits >> 3)) & ~3u; const int pitch = big.stride * bits >> 3; __typeof__(&known[0]) k = known;
		while (k < known + 16 && (k->at != start || k->turn != turn || k->bytes != bytes || k->pitch != pitch || k->h != h)) k++;
		if (k == known + 16 || big.on != 2) {
			if (k == known + 16) k = &known[next++ & 15];
			u32 x = 0, y = 0; for (int i = 0; i < h; i++) { u32 at = (big.at + (((i + big.y) * big.stride * bits) >> 3) + (big.x * bits >> 3)) & ~3u; if (at + bytes + 8 > rdram_size) break; sums(&RAM32(at), (bytes + 7) >> 2, &x, &y); }
			k->at = start; k->turn = turn; k->bytes = bytes; k->pitch = pitch; k->h = h; k->a = x; k->b = y;
		}
		MIX(k->a); MIX(k->b);
	}
	const u32 *from = tmem; u32 lines = 0;
	if (late.on && big.on != 2) {                   /* is everything still where it comes from? */
		u32 at = t->tmem * 2, end = at + (rows - 1) * t->line * 2 + ((bytes + 7) >> 3) * 2;
		if (late.on == 3) {
			u32 n = (((bytes >> 1) + 7) >> 3) * 2, line = t->line * 2;
			if (big.on || t->siz != 3 || second || at < late.at || at + (rows - 1) * line + n > late.at + late.k) settle_();
			else {
				const u32 *p = late.s + (at - late.at) * 2; lines = 1; b += (late.dxt << 10 ^ (at - late.at)) * 0x01000193u + 0x3333;
				if (n == line) sums_once(p, n * 2 * rows, &a, &b); else for (int y = rows; y; y--, p += line * 2) sums(p, n * 2, &a, &b);
			}
		} else if (late.on == 2) {
			u32 n = ((bytes + 7) >> 3) * 2;
			if (big.on || t->siz == 3 || second || at != late.at || t->line * 2u != late.line || (u32)rows > late.h || n > late.k || ((t->fmt == 2 || tlut) && early_end() > 512)) settle_();
			else { lines = 1; b += late.line * 0x01000193u + 0x9999; if (late.pitch == n) sums_once(late.s, n * rows, &a, &b); else { const u32 *p = late.s; for (int y = rows; y; y--, p += late.pitch) sums(p, n, &a, &b); } }
		} else {
			u32 what; if (big.on || t->siz == 3 || ((t->fmt == 2 || tlut) && early_end() > 512) || !(from = from_where(at, end, &what))) { settle_(); from = tmem; } else b += what;
		}
	}
	if (!big.on && !lines) for (int y = 0; y < rows; y++) {
		/* two sums, the second one of the first: this is most of the work for textures that are known */
		u32 at = (t->tmem * 2 + y * t->line * 2) & 1023, n = (((t->siz == 3 ? bytes >> 1 : bytes) + 7) >> 3) * 2; if (n == t->line * 2u && (t->siz != 3 || (at & 511) + n * rows <= 512)) { n *= rows; y = rows; }
		if (at + n <= 1024) { if (from == tmem) sums(from + at, n, &a, &b); else sums_once(from + at, n, &a, &b); } else { u32 k = 1024 - at; sums(&tmem[at], k, &a, &b); for (n -= k; n; n -= k) { k = n > 1024 ? 1024 : n; sums(tmem, k, &a, &b); } }
		if (t->siz == 3) { at = (at & 511) | 512; if (at + n > 1024) n = 1024 - at; sums(&tmem[at], n, &a, &b); }
	}
	b = (b ^ b >> 15) * 0x85EBCA6Bu; b ^= b >> 13 ^ a;
	if (t->fmt == 2 || tlut) { if (t->siz < 2) pal_add(t->siz ? 16 : t->pal & 15, &a, &b); a ^= a >> 15; }
	u64 key = (u64)b << 32 | a;
	for (int i = bucket[key & 255]; i >= 0; i = cache[i].next) if (cache[i].key == key) { cache[i].used = frame_no; return &cache[i]; }
	settle();
	/* Not known. But often only something changed that is not seen: what lies behind the end of the lines, or the way the data came here. Looked at exactly */
	u64 exact = 0;
	if (!big.on) {
		u32 x = hash_base * 0x9E3779B1u ^ (t->fmt | t->siz << 3 | tlut << 5 | (variant << 8 | inverse) << 8), y = w | h << 12; y = y * 31 + (t->ms << 1 | t->mt) + (t->masks << 2) + (t->maskt << 6); y *= 0x85EBCA6Bu;
		sum_points(t, cols, rows, &x, &y);
		if (second) sum_points(second, second->masks ? 1 << second->masks : ((second->sh - second->sl) >> 2) + 1, second->maskt ? 1 << second->maskt : ((second->th - second->tl) >> 2) + 1, &x, &y);
		if (t->fmt == 2 || tlut || (second && second->fmt == 2)) { pal_add(t->siz || second ? 16 : t->pal & 15, &x, &y); if (second) y += (t->pal << 4 | second->pal) * 0x01000193u; }
		x ^= x >> 15; y = (y ^ y >> 13) * 0xC2B2AE35u; exact = (u64)y << 32 | x; if (!exact) exact = 1;
		for (int i = 0; i < cached; i++) if (cache[i].exact == exact) {
			s16 *q = &bucket[cache[i].key & 255]; while (*q != i) q = &cache[*q].next; *q = cache[i].next;
			cache[i].key = key; cache[i].next = bucket[key & 255]; bucket[key & 255] = i; cache[i].used = frame_no; stats.again++; return &cache[i];
		}
	}

	int pw = up2(w), ph = up2(h);
	static u32 *pix; static u16 *out; if (!pix) { pix = malloc(1024 * 4 * 2); }
	out = room_for(pw * ph * 2 + 4); if (!out) return NULL;
	u32 *line = pix, alphas = 0, notone = 0; int format;
	if (t->siz < 2 && !second) {                    /* at most 256 colours: each is calculated once */
		int from = t->siz ? 0 : t->pal * 16, count = t->siz ? 256 : 16, easy = !variant && !inverse && (tlut == 2 || (t->fmt == 2 && tlut != 3));
		if (easy) { for (int i = 0; i < count; i++) { u16 v = TH(0x800 + (from + i) * 8); pal16[i] = P16(v); } format = T_1555; }
		else {
			u8 used[256] = { 0 }; u32 col[256]; values(t, cols, h < rows ? h : rows, used); In q; float o[4]; if (variant == 2) combine_prepare();
			for (int i = 0; i < count; i++) if (used[i]) {
				u32 c = texel_of(t, i, tlut);
				if (variant == 1) c = (c >> 24) * 0x01010101u;
				else if (variant == 2) {
					for (int k = 0; k < 4; k++) { q.t0[k] = ((grained ? grain : c) >> k * 8 & 255) / 255.f; q.t1[k] = (c >> k * 8 & 255) / 255.f; q.shade[k] = bright; }
					combine(&q, o); c = 0; for (int k = 0; k < 4; k++) { int v = o[k] * 255 + .5f; c |= (u32)(v < 0 ? 0 : v > 255 ? 255 : v) << k * 8; }
				}
				c ^= (inverse & 1 ? 255 : 0) | (inverse & 2 ? 0xFF00 : 0) | (inverse & 4 ? 0xFF0000 : 0) | (inverse & 8 ? 0xFF000000 : 0);
				u32 al = c >> 24; if (al != 255) { notone = 1; if (al > 8 && al < 247) alphas = 1; } col[i] = c;
			}
			format = alphas ? T_4444 : notone ? T_1555 : T_565;
			for (int i = 0; i < count; i++) { u32 v = used[i] ? col[i] : 0; pal16[i] = format == T_4444 ? v >> 28 << 12 | (v & 0xF0) << 4 | (v >> 8 & 0xF0) | (v >> 20 & 15) : format == T_1555 ? v >> 31 << 15 | (v & 0xF8) << 7 | (v >> 6 & 0x3E0) | (v >> 19 & 31) : (v & 0xF8) << 8 | (v >> 5 & 0x7E0) | (v >> 19 & 31); }
		}
		int holes = texture_16(t, w, h, cols, pw, ph, out); if (easy) notone = holes; goto made;
	}
	if (!variant && !inverse && t->siz == 2 && t->fmt == 0 && !tlut) { notone = texture_16(t, w, h, cols, pw, ph, out); format = T_1555; goto made; }
	u32 *all = room_for(w * 4 * h); if (!all) { free(out); return NULL; }
	for (int y = 0; y < h; y++) {
		int sy = y; if (t->maskt) { int m = 1 << t->maskt; sy = y & (m - 1); if (t->mt && y & m) sy = m - 1 - sy; }
		if (y != sy && sy < y) memcpy(all + y * w, all + sy * w, w * 4);
		else {
			if (big.on) big_row(t, sy, cols, tlut, line); else texel_row(t, sy, 0, cols, tlut, line);
			for (int x = cols; x < w; x++) { int m = cols, sx = x & (m - 1); if (t->ms && x & m) sx = m - 1 - sx; line[x] = line[sx]; }
			if (variant == 1) for (int x = 0; x < w; x++) line[x] = (line[x] >> 24) * 0x01010101u;
			else if (variant == 2) {
				static struct { u32 in, out; } known[256];      /* most textures have few colours */
				In q; float o[4]; if (!y) { combine_prepare(); for (int i = 0; i < 256; i++) known[i].in = i ? 0 : 1; } u32 last = line[0] + 1, res = 0; static u32 row2[1024];
				if (second && fine_u) second_row(second, sy, cols, tlut, row2);
				else if (second) {
					texel_row(second, sy >> half_v, 0, ((cols - 1) >> half_u) + 1, tlut, row2);
					if (half_u) for (int x = cols - 1; x > 0; x--) row2[x] = row2[x >> half_u];
				}
				static int whole; if (!y) whole = second && mix_find();
				if (whole) mix_row(line, row2, cols, w);
				else for (int x = 0; x < w; x++) {
					if (second) {                                   /* pairs come again, too, when the lowest bits do not count */
						static struct { u32 a, b, out, turn; } pair[1024]; static u32 turn; if (!x && !y) turn++;
						u32 l1 = line[x] & 0xF8F8F8F8, l2 = row2[x < cols ? x : x % cols] & 0xF8F8F8F8; __typeof__(&pair[0]) m = &pair[((l1 * 0x9E3779B1u) ^ (l2 * 0x85EBCA6Bu)) >> 22];
						if (m->a != l1 || m->b != l2 || m->turn != turn) {
							m->a = l1; m->b = l2; m->turn = turn; l1 |= l1 >> 5 & 0x07070707; l2 |= l2 >> 5 & 0x07070707;
							for (int c = 0; c < 4; c++) { q.t0[c] = (l1 >> c * 8 & 255) / 255.f; q.t1[c] = (l2 >> c * 8 & 255) / 255.f; q.shade[c] = bright; }
							combine(&q, o); res = 0; for (int c = 0; c < 4; c++) { int v = o[c] * 255 + .5f; res |= (u32)(v < 0 ? 0 : v > 255 ? 255 : v) << c * 8; } m->out = res;
						}
						line[x] = m->out; continue;
					}
					if (line[x] != last) {
						last = line[x]; __typeof__(&known[0]) m = &known[(last * 0x9E3779B1u) >> 24]; if (m->in == last) { line[x] = res = m->out; continue; }
						for (int c = 0; c < 4; c++) { q.t0[c] = ((grained ? grain : last) >> c * 8 & 255) / 255.f; q.t1[c] = (last >> c * 8 & 255) / 255.f; q.shade[c] = bright; }
						combine(&q, o); res = 0;
						for (int c = 0; c < 4; c++) { int v = o[c] * 255 + .5f; res |= (u32)(v < 0 ? 0 : v > 255 ? 255 : v) << c * 8; }
						m->in = last; m->out = res;
					}
					line[x] = res;
				}
			}
			if (inverse) { u32 m = (inverse & 1 ? 255 : 0) | (inverse & 2 ? 0xFF00 : 0) | (inverse & 4 ? 0xFF0000 : 0) | (inverse & 8 ? 0xFF000000 : 0); for (int x = 0; x < w; x++) line[x] ^= m; }
			if (!alphas) { u32 was = 0xFF; for (int x = 0; x < w; x++) { u32 al = line[x] >> 24; if (al != was) { was = al; if (al != 255) { notone = 1; if (al > 8 && al < 247) { alphas = 1; break; } } } } }
			memcpy(all + y * w, line, w * 4);
		}
	}
	format = alphas ? T_4444 : notone ? T_1555 : T_565;
	for (int y = 0; y < ph; y++) {
		u16 *o = out + y * pw; const u32 *s = all + (y < h ? y : h - 1) * w;
		if (y == ph - 1 && ph > h && !t->maskt) s = all + (h - 1) * w;
		if (y && s == all + (h - 1) * w && y >= h) { memcpy(o, o - pw, pw * 2); continue; }
		if (format == T_4444) for (int x = 0; x < w; x++) { u32 v = s[x]; o[x] = v >> 28 << 12 | (v & 0xF0) << 4 | (v >> 8 & 0xF0) | (v >> 20 & 15); }
		else if (format == T_1555) for (int x = 0; x < w; x++) { u32 v = s[x]; o[x] = v >> 31 << 15 | (v & 0xF8) << 7 | (v >> 6 & 0x3E0) | (v >> 19 & 31); }
		else for (int x = 0; x < w; x++) { u32 v = s[x]; o[x] = (v & 0xF8) << 8 | (v >> 5 & 0x7E0) | (v >> 19 & 31); }
		for (int x = w; x < pw; x++) o[x] = o[w - 1];
	}
	free(all);
made:
	if (cached == TEXTURES) cache_old(TEXTURES / 4);
	int kept = pw; if (tight > frame_no) { wide_ones += pw >= 512; if (pw >= tight_from) kept = half_wide(out, pw, ph, format); }
	int id = cached < TEXTURES ? draw_texture(-1, kept, ph, format, out) : -1;
	for (int k = 0; id < 0 && k < 6 && cached; k++) {
		if (cached < TEXTURES) {                    /* the memory is full, not the list */
			if (tight <= frame_no) tight_from = 512; else if (k && tight_from > 256) tight_from >>= 1;
			tight = frame_no + 120; if (kept == pw && pw >= tight_from) kept = half_wide(out, pw, ph, format);
		}
		cache_old(cached / 4 + 1); if (cached < TEXTURES) id = draw_texture(-1, kept, ph, format, out);
	}
	free(out); stats.tex++;
	if (id < 0) return NULL;
	Tex *c = &cache[cached]; c->key = key; c->exact = exact; c->tex = id; c->w = pw; c->h = ph; c->used = frame_no; c->cut = notone && !alphas; c->blend = alphas;
	c->next = bucket[key & 255]; bucket[key & 255] = cached++;
	return c;
}

/* ---- modes become a look */
static u32 stamp;
static u32 my_look;                                 /* draw_looks after the look of st was chosen */
/* what the combiner amounts to in the last modes */
typedef struct { u32 comb[2], prim, env, rest; } Mode;
static struct { Mode mode; float m[4][4], k[4][4]; u8 variant, inverse, tex, t1; } modes[32];
/* what the combiner does with the texture and the light; gives which textures it reads, and that of the second cycle << 8 */
static int prepare_mode(int tile, int textured, int shaded) {
	int tex = 0, texa = 0, texrgb = 0, shade = 0, t1 = 0, cyc = CYCLE;
	memset(&st, 0, sizeof st); st.tile = tile; st.look.tex = -1; bright = shaded != 0;
	rgba(rdp.prim, c_prim); rgba(rdp.env, c_env);
	if (cyc == CYC_COPY) { tex = texrgb = 1; for (int c = 0; c < 4; c++) st.m[c][0] = 1; }
	else {
		comb_decode();
		u32 p, e, ld; combine_reads(&p, &e, &ld);
		Mode mo = { { rdp.comb[0], rdp.comb[1] }, rdp.prim & p, rdp.env & e, (u32)(rdp.lod & ld) << 8 | cyc << 4 | !!textured << 1 | !!shaded | (rdp.lo & 0x4000) << 4 | (rdp.lo & 1) << 2 | 1u << 31 };
		int slot = (mo.comb[0] ^ mo.comb[0] >> 9 ^ mo.comb[1] ^ mo.comb[1] >> 13 ^ mo.prim ^ mo.prim >> 11 ^ mo.env ^ mo.env >> 8 ^ mo.rest) & 31;
		if (modes[slot].mode.comb[0] == mo.comb[0] && modes[slot].mode.comb[1] == mo.comb[1] && modes[slot].mode.prim == mo.prim && modes[slot].mode.env == mo.env && modes[slot].mode.rest == mo.rest) {
			memcpy(st.m, modes[slot].m, sizeof st.m); memcpy(st.k, modes[slot].k, sizeof st.k); st.variant = modes[slot].variant; st.inverse = modes[slot].inverse; tex = modes[slot].tex; t1 = modes[slot].t1; goto known;
		}
		combine_prepare(); uses(&tex, &texa, &texrgb, &shade, &t1); if (!shaded) shade = 0;
		if (!textured) tex = texa = texrgb = 0;
		In q; float o[4]; int both = (texa && texrgb) || (t1 == 2 && textured);      /* alpha from another texture */
		/* the sum for a texture of 0 and of 1, without colour, with it, with its alpha, with both */
		float at[2][4][4];
		for (int i = 0; i < 2; i++) for (int s = 0; s < 4; s++) {
			for (int c = 0; c < 4; c++) { q.t0[c] = q.t1[c] = i; q.shade[c] = shaded && (c < 3 ? s & 1 : s >> 1); }
			combine(&q, o); memcpy(at[i][s], o, sizeof o);
		}
		for (int c = 0; c < 4; c++) for (int s = 0; s < 4; s++) {
			float k = at[0][s][c], m = at[1][s][c] - k;
			if (s) k -= at[0][0][c], m -= at[1][0][c] - at[0][0][c];
			if (s == 3) { k -= st.k[c][1] + st.k[c][2]; m -= st.m[c][1] + st.m[c][2]; if (fabsf(k) < .003f) k = 0; if (fabsf(m) < .003f) m = 0; }
			st.k[c][s] = k; st.m[c][s] = m;
		}
		if (tex && !both) {                         /* is it really a straight line in the texture? */
			for (int c = 0; c < 4; c++) { q.t0[c] = q.t1[c] = .5f; q.shade[c] = 0; }
			combine(&q, o); for (int c = 0; c < 3; c++) if (fabsf(o[c] - (st.k[c][0] + .5f * st.m[c][0])) > .01f) both = 1;
			for (int c = 0; c < 4; c++) { q.t0[c] = q.t1[c] = .5f; q.shade[c] = bright; }
			combine(&q, o); for (int c = 0; c < 3; c++) if (fabsf(o[c] - .5f * (at[0][shaded ? 3 : 0][c] + at[1][shaded ? 3 : 0][c])) > .01f) both = 1;
		}
		if (!both && tex && st.k[3][0] + st.k[3][1] + st.k[3][2] != 0 && st.m[3][0] + st.m[3][1] + st.m[3][2] != 0 && (rdp.lo & 0x4000 || rdp.lo & 1)) both = 1;
		if (texa && !texrgb) st.variant = 1;
		if (both) {                                 /* calculated into the texture, the colour stays a factor if it was one */
			st.variant = 2; float dark = 0; for (int c = 0; c < 3; c++) dark += fabsf(at[0][0][c]) + fabsf(at[1][0][c]);
			memset(st.m, 0, sizeof st.m); memset(st.k, 0, sizeof st.k);
			for (int c = 0; c < 3; c++) if (shade && dark < .01f) st.m[c][1] = 1; else st.m[c][0] = 1;
			if (shade && fabsf(at[1][0][3]) < .01f && at[1][2][3] > .01f) st.m[3][2] = 1; else st.m[3][0] = 1;
		} else for (int c = 0; c < 3 && tex; c++) {  /* less light where the texture is bright: turn it round */
			float lo = st.m[c][0] + (st.m[c][1] < 0 ? st.m[c][1] : 0) + (st.m[c][2] < 0 ? st.m[c][2] : 0) + (st.m[c][3] < 0 ? st.m[c][3] : 0), hi = st.m[c][0] + (st.m[c][1] > 0 ? st.m[c][1] : 0) + (st.m[c][2] > 0 ? st.m[c][2] : 0) + (st.m[c][3] > 0 ? st.m[c][3] : 0);
			if (lo < -.004f && hi <= .004f) { st.inverse |= 1 << c; for (int s = 0; s < 4; s++) { st.k[c][s] += st.m[c][s]; st.m[c][s] = -st.m[c][s]; } }
		}
		if (!shaded) for (int c = 0; c < 4; c++) { st.k[c][1] = st.k[c][2] = st.k[c][3] = st.m[c][1] = st.m[c][2] = st.m[c][3] = 0; }
		if (t1 && !first_used) t1 |= 8;
		modes[slot].mode = mo; memcpy(modes[slot].m, st.m, sizeof st.m); memcpy(modes[slot].k, st.k, sizeof st.k); modes[slot].variant = st.variant; modes[slot].inverse = st.inverse; modes[slot].tex = tex; modes[slot].t1 = t1;
	known:;
	}
	return tex | t1 << 8;
}
static void prepare(int tile, int textured, int shaded, int rect) {
	/* mostly only the texture is another one than the last time: then all the rest is, too, but for what depends on its alpha */
	static struct { u32 key[10]; int mode; u8 variant, inverse, have; __typeof__(st) st[4]; } pre;
	const u32 key[10] = { rdp.hi, rdp.lo, rdp.comb[0], rdp.comb[1], rdp.prim, rdp.env, rdp.fog, rdp.lod, rdp.minlod, tile | !!textured << 8 | !!shaded << 9 | 1 << 10 }; u32 other = 0; for (int i = 0; i < 10; i++) other |= key[i] ^ pre.key[i];
	Look *l = &st.look; const int cyc = CYCLE, first = tile; int mode, kind = 0; stamp++; my_look = draw_looks - 1;
	if (!other) { mode = pre.mode; if (!(mode & 255)) { st = pre.st[0]; rdp.dirty = 0; return; } st.variant = pre.variant; st.inverse = pre.inverse; bright = shaded != 0; }
	else { mode = prepare_mode(tile, textured, shaded); memcpy(pre.key, key, sizeof key); pre.mode = mode; pre.variant = st.variant; pre.inverse = st.inverse; pre.have = 0; }
	const int tex = mode & 255; int t1 = mode >> 8;
	if (tex) {
		u32 hs = 0; if (st.variant == 2) { u32 p, e, l; combine_reads(&p, &e, &l); hs = rdp.comb[0] ^ rdp.comb[1] * 7 ^ (rdp.prim & p) * 13 ^ (rdp.env & e) * 17 ^ (rdp.lod & l) * 0x10001 ^ cyc << 28 ^ !shaded << 16; }
		hash_state = hash_base = hs;
		const Tile *t2 = NULL; int second = (tile + 1) & 7;
		if (t1 & 8 && cyc == CYC_2 && !(rdp.hi >> 16 & 1) && rdp.tile[second].line) tile = second;      /* only the second counts */
		else if (st.variant == 2 && t1 && cyc == CYC_2 && !(rdp.hi >> 16 & 1)) { const Tile *a = &rdp.tile[tile], *b = &rdp.tile[second]; int du = b->shs - a->shs, dv = b->sht - a->sht; half_u = half_v = fine_u = fine_v = 0;
			int fits_ = b->masks == a->masks && b->maskt == a->maskt && b->sh - b->sl == a->sh - a->sl;
			if (!fits_ && b->shs < 4 && b->sht < 4 && du >= 0 && dv >= 0 && du + dv && b->sl == 0 && b->tl == 0 && a->sl == 0 && a->tl == 0 && (a->masks ? a->masks - b->masks == du : !b->masks && b->sh >> 2 >= (a->sh >> 2) >> du) && (a->maskt ? a->maskt - b->maskt == dv : !b->maskt && b->th >> 2 >= (a->th >> 2) >> dv)) fits_ = 1, half_u = du, half_v = dv;
			/* any other size, as long as both begin at the same point: a small one with the colours over a grey one */
			if (!fits_ && b->siz < 3 && a->sl < 4 && a->tl < 4 && b->sl == a->sl && b->tl == a->tl && b->masks < 9 && b->maskt < 9) {
				du = (b->shs > 10 ? b->shs - 16 : b->shs) - (a->shs > 10 ? a->shs - 16 : a->shs); dv = (b->sht > 10 ? b->sht - 16 : b->sht) - (a->sht > 10 ? a->sht - 16 : a->sht);
				if (du >= -2 && dv >= -2 && du <= 5 && dv <= 5) fits_ = 1, fine_u = du < 0 ? 256 << -du : 256 >> du, fine_v = dv < 0 ? 256 << -dv : 256 >> dv;
			}
			if (b->line && fits_ && b->tmem != a->tmem) {
			t2 = b; u32 at = b->tmem * 2 & 1023, rows = b->maskt ? 1 << b->maskt : ((b->th - b->tl) >> 2) + 1, n = rows * b->line * 2, x = b->siz | b->fmt << 2 | b->line << 5 | b->pal << 14, y = b->ms | b->mt << 1 | half_u << 2 | half_v << 4 | fine_u << 8 | fine_v << 19; if (n > 1024 - at) n = 1024 - at;
			hash_base ^= (x * 0x85EBCA6Bu ^ y) * 0x9E3779B1u; u32 what; const u32 *from = b->fmt == 2 || b->siz == 3 ? NULL : from_where(at, at + n, &what); if (from && from != tmem) { y += what; sums_once(from + at, n, &x, &y); } else { if (!from) settle(); sums(&tmem[at], n, &x, &y); } if (b->fmt == 2) sums(&tmem[512], 512, &x, &y); hash_state ^= x * 0x3001 ^ y;
		} else if (a->fmt == 4 && b->fmt < 3 && b->line && b->tmem != a->tmem && !(t1 & 8)) {
			u32 at = a->tmem * 2 & 1023, rows = a->maskt ? 1 << a->maskt : ((a->th - a->tl) >> 2) + 1, n = rows * a->line * 2, x = a->siz | a->line << 5 | a->pal << 14, y = a->masks | a->maskt << 4; if (n > 1024 - at) n = 1024 - at;
			settle(); sums(&tmem[at], n, &x, &y); grain = mean(a, x ^ y * 5); grained = 1; hash_state ^= grain * 0x5005 + 1; hash_base ^= grain * 0x5005 + 1; tile = second;
		} }
		float bx, by; struct Buf *b = buf_hi ? buf_tile(&rdp.tile[tile], &bx, &by) : NULL;
		const Tex *const now = b ? &shot_tex : texture(tile, st.variant, st.inverse, t2); grained = 0;
		kind = b || !now ? -1 : (now->cut != 0) | (now->blend != 0) << 1;
		const int again = !other && kind >= 0 && pre.have >> kind & 1; if (again) st = pre.st[kind]; else if (!other) prepare_mode(first, textured, shaded);
		st.tex = now;
		if (st.tex) {
			const Tile *t = &rdp.tile[tile]; float half = (rdp.hi >> 12 & 3) && cyc != CYC_COPY ? .5f : 0;
			static const float shift[16] = { 1, 1 / 2.f, 1 / 4.f, 1 / 8.f, 1 / 16.f, 1 / 32.f, 1 / 64.f, 1 / 128.f, 1 / 256.f, 1 / 512.f, 1 / 1024.f, 32, 16, 8, 4, 2 };
			st.textured = 1; l->tex = st.tex->tex; l->smooth = half != 0;
			st.us = shift[t->shs] / st.tex->w; st.vs = shift[t->sht] / st.tex->h; st.uo = (half - t->sl * .25f) / st.tex->w; st.vo = (half - t->tl * .25f) / st.tex->h;
			l->clamp_u = !t->masks || t->cs; l->clamp_v = !t->maskt || t->ct; l->flip_u = t->ms && !l->clamp_u; l->flip_v = t->mt && !l->clamp_v;
			if (b) {
				float kx = b->xs * .5f / 512, ky = b->ys * .5f / 256; shot_tex.tex = l->tex = b->tex - 1; cut_w = cut_h = 1; t1 = 0;
				st.us = shift[t->shs] * kx; st.vs = shift[t->sht] * ky; st.uo = (bx + half - t->sl * .25f) * kx; st.vo = (by + half - t->tl * .25f) * ky;
				if (st.variant || st.inverse) { memset(st.m, 0, sizeof st.m); memset(st.k, 0, sizeof st.k); for (int c = 0; c < 3; c++) st.m[c][0] = 1; st.k[3][0] = 1; st.variant = st.inverse = 0; }
			}
			if (cut_w) l->clamp_u = 1, l->flip_u = 0; if (cut_h) l->clamp_v = 1, l->flip_v = 0; st.cut = cut_w | cut_h;
			if (again) { rdp.dirty = 0; return; }
		}
	}
	/* the blender */
	u32 lo = rdp.lo; int two = cyc == CYC_2, p = lo >> (two ? 28 : 30) & 3, a = lo >> (two ? 24 : 26) & 3, m = lo >> (two ? 20 : 22) & 3, b = lo >> (two ? 16 : 18) & 3;
	l->list = L_OPAQUE; l->src = B_ONE; l->dst = B_ZERO; l->texalpha = 0;
	float flat = st.k[3][0]; int varies = shaded && (st.k[3][2] != 0 || st.m[3][2] != 0), talpha = st.textured && (st.m[3][0] != 0 || st.m[3][2] != 0);
	if (cyc == CYC_COPY) { if (lo & 1 && st.tex && (st.tex->cut || st.tex->blend)) { l->list = L_CUT; l->texalpha = 1; } }
	else {
		if (lo & 0x4000 && p == 0 && m == 1 && b != 3) {
			if (b == 2) { l->list = L_BLEND; l->src = a == 3 ? B_ONE : B_ALPHA; l->dst = B_ONE; }
			else if (a == 0 || a == 2) { l->list = L_BLEND; l->src = B_ALPHA; l->dst = B_REST; }
			else if (a == 1) { l->list = L_BLEND; l->src = B_ALPHA; l->dst = B_REST; for (int s = 0; s < 3; s++) st.k[3][s] = st.m[3][s] = 0; st.k[3][0] = (rdp.fog & 255) / 255.f; talpha = varies = 0; flat = st.k[3][0]; }
			else if (a == 3 && b == 0) { l->list = L_BLEND; l->src = B_ZERO; l->dst = B_ONE; }
			if (l->list == L_BLEND && l->src == B_ALPHA && l->dst == B_REST && !varies && (!talpha || (!st.tex->cut && !st.tex->blend)) && flat + (talpha ? st.m[3][0] : 0) > .99f) { l->list = L_OPAQUE; l->src = B_ONE; l->dst = B_ZERO; }
			else if (l->list == L_BLEND && l->dst == B_REST && talpha && st.tex->cut && !st.tex->blend && !varies && st.m[3][0] > .99f && !l->smooth) { l->list = L_CUT; l->src = B_ONE; l->dst = B_ZERO; }
			l->texalpha = talpha;
		} else if (((lo & 0x1000) || (lo & 3) == 1) && talpha && (st.tex->cut || st.tex->blend)) { l->list = L_CUT; l->texalpha = 1; }
		/* with two cycles the first one's alpha is compared, whatever the second makes of it */
		if (two && (lo & 3) == 1 && l->list == L_OPAQUE && st.textured && !talpha && st.variant != 2 && (st.tex->cut || st.tex->blend) && (cc[0].a[3] == 1 || (cc[0].a[2] == 1 && cc[0].a[0] != cc[0].a[1]) || (cc[0].a[0] == 1 && cc[0].a[2]))) {
			l->list = L_CUT; l->texalpha = 1; for (int s = 0; s < 3; s++) st.m[3][s] = st.k[3][s] = 0; st.m[3][0] = 1;
		}
		if (two && (lo >> 30 & 3) == 3 && (lo >> 22 & 3) == 0) st.foggy = (lo >> 26 & 3) == 2 ? 1 : 2;      /* fog: by the alpha of the corners, or everywhere the same */
		else if (!two && (lo >> 30 & 3) == 3 && lo & 0x4000 && (lo >> 22 & 3) == 0) st.foggy = (lo >> 26 & 3) == 2 ? 1 : 2;
	}
	/* depth */
	int z = (lo & 0x30) && cyc < 2;
	(void)rect;
	l->depth = !z ? (l->list == L_OPAQUE ? F_ALWAYS : F_NEAR_OR_SAME) : !(lo & 16) ? F_ALWAYS : F_NEAR_OR_SAME;
	l->write = z ? !!(lo & 32) : l->list != L_BLEND;
	/* what the corners need */
	st.shaded = 0; st.solid = 1; st.cross = 0; for (int c = 0; c < 3; c++) if (st.k[c][3] != 0 || st.m[c][3] != 0) { st.cross = st.shaded = 1; st.solid = 0; if (st.k[c][3] != 0) l->offset = st.textured; }
	for (int c = 0; c < 4; c++) { if (st.k[c][1] != 0 || st.k[c][2] != 0 || st.m[c][1] != 0 || st.m[c][2] != 0) { st.shaded = 1; st.solid = 0; } if (c < 3 && (fabsf(st.k[c][0]) > .002f || st.k[c][1] != 0 || st.k[c][2] != 0)) l->offset = st.textured; }
	if (st.foggy) { st.solid = 0; if (st.textured) l->offset = 1; }
	const float (*v)[4] = st.textured ? st.m : st.k;
	st.direct = st.shaded && !st.foggy && !l->offset && v[0][1] == 1 && v[1][1] == 1 && v[2][1] == 1 && v[3][2] == 1 && v[3][0] == 0 && (!st.textured || (l->texalpha && st.k[3][0] == 0 && st.k[3][2] == 0));
	for (int c = 0; c < 3; c++) if (v[c][0] != 0 || v[c][2] != 0 || st.cross) st.direct = 0;
	st.quick = st.shaded && !st.cross;
	if (st.quick) {
		float *q = st.run; for (int c = 0; c < 4; c++) for (int s = 0; s < 3; s++) if (c < 3 || s != 1) *q++ = v[c][s];
		if (st.textured && !l->texalpha) { *q++ = st.k[3][0]; *q++ = st.k[3][2]; }
		if (st.textured && l->offset) for (int c = 0; c < 3; c++) for (int s = 0; s < 3; s++) *q++ = st.k[c][s];
	}
	if (kind >= 0) { pre.st[kind] = st; pre.have |= 1 << kind; }
	rdp.dirty = 0;
}

static inline u32 byte(float v) { int i = (int)(v * 255.f + .5f); return i < 0 ? 0 : i > 255 ? 255 : i; }
static u32 solid_argb, solid_oargb;
static inline u32 bytes(int a, int r, int g, int b) {
	if ((a | r | g | b) & ~255) { a = a < 0 ? 0 : a > 255 ? 255 : a; r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b; }
	return ((u32)a << 8 | r) << 16 | (g << 8 | b);
}
#define BYTE(v) ((int)((v) * 255.f + .5f))
static __attribute__((noinline)) void colours_quick(const Point *p, u32 *argb, u32 *oargb) {
	const float *q = st.run, *in = &p->r; const float r = *in++, g = *in++, b = *in++, a = *in++; float x, y, z, w, f = 0, h = 0;
	x = *q++; x += *q++ * r; x += *q++ * a; y = *q++; y += *q++ * g; y += *q++ * a; z = *q++; z += *q++ * b; z += *q++ * a; w = *q++; w += *q++ * a;
	if (st.textured && !st.look.texalpha) { float v = *q++; v += *q++ * a; w = v + w; }
	static float fog[4]; static u32 fog_is;
	if (st.foggy) {
		if (fog_is != rdp.fog) { fog_is = rdp.fog; fog[0] = fog_is >> 24; fog[1] = fog_is >> 16 & 255; fog[2] = fog_is >> 8 & 255; fog[3] = (fog_is & 255) / 255.f; }
		f = st.foggy == 1 ? *in : fog[3]; h = 1 - f; f = f / 255.f; x *= h; y *= h; z *= h;
		if (!st.textured) { x += fog[0] * f; y += fog[1] * f; z += fog[2] * f; }
	}
	*argb = bytes(BYTE(w), BYTE(x), BYTE(y), BYTE(z)); if (!st.textured || !st.look.offset) { *oargb = 0; return; }
	x = *q++; x += *q++ * r; x += *q++ * a; y = *q++; y += *q++ * g; y += *q++ * a; z = *q++; z += *q++ * b; z += *q++ * a;
	if (st.foggy) { x = x * h + fog[0] * f; y = y * h + fog[1] * f; z = z * h + fog[2] * f; }
	*oargb = bytes(0, BYTE(x), BYTE(y), BYTE(z));
}
static void colours_all(const Point *p, u32 *argb, u32 *oargb) {
	float c[4], o[4];
	if (st.shaded) {
		const float (*m)[4] = st.m, (*k)[4] = st.k; float a = p->a;
		c[0] = m[0][0] + m[0][1] * p->r + m[0][2] * a; c[1] = m[1][0] + m[1][1] * p->g + m[1][2] * a; c[2] = m[2][0] + m[2][1] * p->b + m[2][2] * a; c[3] = m[3][0] + m[3][2] * a;
		o[0] = k[0][0] + k[0][1] * p->r + k[0][2] * a; o[1] = k[1][0] + k[1][1] * p->g + k[1][2] * a; o[2] = k[2][0] + k[2][1] * p->b + k[2][2] * a; o[3] = k[3][0] + k[3][2] * a;
		if (st.cross) for (int i = 0; i < 3; i++) { float x = (i == 0 ? p->r : i == 1 ? p->g : p->b) * a; c[i] += m[i][3] * x; o[i] += k[i][3] * x; }
	} else for (int i = 0; i < 4; i++) { c[i] = st.m[i][0]; o[i] = st.k[i][0]; }
	if (!st.textured) { for (int i = 0; i < 4; i++) c[i] = o[i], o[i] = 0; }
	else if (!st.look.texalpha) c[3] = o[3] + c[3];
	if (st.foggy) {
		float f = st.foggy == 1 ? p->fog : (rdp.fog & 255) / 255.f, g = 1 - f;
		float r = (rdp.fog >> 24) * (f / 255.f), gr = (rdp.fog >> 16 & 255) * (f / 255.f), b = (rdp.fog >> 8 & 255) * (f / 255.f); c[0] *= g; c[1] *= g; c[2] *= g;
		if (st.textured) { o[0] = o[0] * g + r; o[1] = o[1] * g + gr; o[2] = o[2] * g + b; } else { c[0] += r; c[1] += gr; c[2] += b; }
	}
	*argb = byte(c[3]) << 24 | byte(c[0]) << 16 | byte(c[1]) << 8 | byte(c[2]);
	*oargb = st.look.offset ? byte(o[0]) << 16 | byte(o[1]) << 8 | byte(o[2]) : 0;
}

static inline void colours(const Point *p, u32 *argb, u32 *oargb) {
	if (st.direct) { *argb = byte(p->a) << 24 | byte(p->r) << 16 | byte(p->g) << 8 | byte(p->b); *oargb = 0; }
	else if (st.quick) colours_quick(p, argb, oargb); else colours_all(p, argb, oargb);
}

/* ---- depth: see the head of this file */
static int using_z(void) { return (rdp.lo & 0x30) && CYCLE < 2; }
static float order(void) {                          /* for things without depth: the next one is nearer */
	if (in_depth) { in_depth = 0; zlevel = zbase * DEEP * 2; if (zlevel < high) zlevel = high; }
	zlevel *= STEP;
	return zlevel;
}
static int stacked;                                 /* the depth of this triangle comes from the pile */
static float base_of_depth(void) {
	if (!in_depth) { has_depth = 1; in_depth = 1; if (epochs < 2) { zbase = zlevel * 2; epochs++; } }
	return zbase;
}
static void depth_cleared(int x0, int y0, int x1, int y1) {
	int alone = x1 - x0 < (rdp.width - 16) * 4 || y1 - y0 < rdp.height * 3; if (in_depth) order();
	for (int i = 0; i < parts; i++) if (x0 < part[i].x1 - 16 && x1 > part[i].x0 + 16 && y0 < part[i].y1 - 16 && y1 > part[i].y0 + 16) alone = 0;
	if (!alone || parts == 8) { parts = 0; return; }
	if (!parts) { part_level = zlevel; part_epochs = epochs; } else { if (zlevel > high) high = zlevel; zlevel = part_level; epochs = part_epochs; }
	part[parts].x0 = x0; part[parts].y0 = y0; part[parts].x1 = x1; part[parts++].y1 = y1;
}

/* ---- the picture */
static float xs, ys;
static int something(u32 from, u32 n, u32 line, u32 but) {  /* is there anything? 16 of 64 bytes in each other line, moving on: letters and numbers are larger */
	const u32 *p = &RAM32(from & ~3u); u32 y = 0;
	if (!(but & 0xFFFEFFFE)) {                      /* on black, as nearly always, it is enough to put all bits of a line together */
		for (; n >= 2 * line; n -= 2 * line, y++, p += line >> 1) {
			const u32 at = (y & 3) * 4, words = line >> 2; if (at + 4 > words) continue;
			const u32 *q = p + at; u32 all = 0; int k = ((words - at - 4) >> 4) + 1; do { all |= q[0]; all |= q[1]; all |= q[2]; all |= q[3]; q += 16; } while (--k);
			if ((all | but) != but) return 1;
		}
		return 0;
	}
	for (; n >= 2 * line; n -= 2 * line, y++, p += line >> 1) for (u32 x = (y & 3) * 4; x + 4 <= line >> 2; x += 16) { const u32 *q = p + x; if ((q[0] ^ but) | (q[1] ^ but) | (q[2] ^ but) | (q[3] ^ but)) return 1; }
	return 0;
}
static void show(void); static int tail(void); static u32 vi_shown;      /* vi_shown: the picture that rdp_vi gave out */
static int is_screen(void) { return rdp.cimg.siz >= 2 && rdp.cimg.width >= 200 && rdp.cimg.addr != rdp.zimg; }
int rdp_screen(const u32 *c) { return (c[0] >> 19 & 3) >= 2 && (c[0] & 1023) + 1 >= 200 && (c[1] & 0xFFFFFF) != rdp.zimg; }      /* does this command choose a picture that is shown? */
void rdp_target(void) {
	if (is_screen()) {
		u32 a = rdp.cimg.addr;
		if (a != scene.addr) {
			/* a few more things for the picture that is on the screen already, and then the next one: by themselves they would be a dark picture */
			if (scene.things && scene.things < 16 && scene.addr == vi_shown && tail()) scene.things = 0;
			if (scene.things) show();
			scene.addr = a; vi_shown = 0;
		}
		scene.size = rdp.cimg.siz == 3 ? 4 : 2; scene.wide = rdp.cimg.width;
	}
	xs = 640.f / rdp.width; ys = 480.f / rdp.height;
}
static int is_aside(u32 a) { int known = 0; for (int i = 0; i < BUFS; i++) { if (buf[i].addr == a && buf[i].shown) return 0; known += buf[i].shown; } return known > 1; }      /* not for the screen: often drawn only once */
static int skipping, decided, left_out; int rdp_skips;       /* never more than two pictures of the program one after another */ static void things_(void);
/* decided once for a picture, by the first one who asks */
static u32 again_at;                            /* what is drawn once more is not left out once more */
static u32 times, before; static int gap = 32;       /* pictures of the console in all, and from one of the program to its next */
/* A program with few pictures has done most of the work for one when it is drawn: fewer are left out, or none */
static int decide(void) {
	if (!decided) { u32 k = times - before; before = times; if (k > 0 && k < 20) gap = (gap * 3 + (int)k * 16 + 2) >> 2; decided = 1; skipping = !is_aside(rdp.cimg.addr) && draw_late() && frame_no - again_at > 2 && left_out < (gap > 56 ? 0 : gap > 44 ? 1 : 2); }
	return skipping;
}
/* Some draw the landscape once, and from then on only copy it to each new picture. If just this one is left out it is missing for
 * good: the program goes to the next picture and asks for the one before. Then gfx.c goes through the list again that drew it */
u32 rdp_list, rdp_again; static u32 drawn_by, drawn_sum;
/* some of the list, to tell whether the program already writes the next one in its place */
static u32 list_sum(u32 at) { u32 s = 1; at &= (rdram_size - 1) & ~7u; for (int i = 0; i < 64 && at + 8 <= rdram_size; i++, at += 136) s = (s << 5 | s >> 27) ^ RAM32(at) ^ RAM32(at + 4) * 31; return s; }
static void missed(u32 a) {
	if (!scene.things || rdp.cimg.addr == scene.addr || !is_screen()) return;
	const struct Buf *b = buf_at(a); if (!b || b->addr != scene.addr) return;
	if (!b->good) buf[b - buf].wanted = frame_no;
	if (!skipping) { rdp_target(); return; }        /* it is finished now, not only when something is drawn */
	if (drawn_by && list_sum(drawn_by) == drawn_sum) { if (frame_no - again_at >= 60) { again_at = frame_no; rdp_again = drawn_by; } return; }
	if (recent < 0) return;                         /* it is gone: one shortly before it is mostly nearly the same */
	struct Buf *to = &buf[b - buf]; if (to->tex > 0) draw_free(to->tex - 1); to->tex = recent + 1; recent = -1; to->taken = frame_no; to->sum = buf_sum(to); rdp_target();
}
void rdp_restart(void) { rdp_again = 0; scene.things = scene.complete = scene.filled = 0; skipping = rdp_skips = 0; decided = 1; rdp.dirty = 3; }
int rdp_late(void) { if (rdp.cimg.addr != scene.addr && is_screen()) rdp_target(); return decide(); }
void rdp_none(void) { if (is_screen()) { rdp_target(); if (rdp_late()) { things_(); rdp_skips = 1; } } }
static void things_(void) { decide(); if (!scene.things++) { drawn_by = rdp.by_list ? rdp_list : 0; if (drawn_by && skipping) drawn_sum = list_sum(drawn_by); } scene.complete = 0; quiet = 0; }

static u32 fill_colour(void) {                      /* ARGB */
	u32 f = rdp.fill; if (rdp.cimg.siz == 3) return 0xFF000000 | f >> 8;
	f >>= 16; u32 r = f >> 11, g = f >> 6 & 31, b = f >> 1 & 31; return 0xFF000000 | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
}
static void quad(float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1, int flip, u32 argb, u32 oargb) {
	Corner *c = draw_room(4); if (!c) return;
	for (int i = 0; i < 4; i++) {
		int r = i >> 1, b = !(i & 1);
		c[i].flags = i == 3 ? END : VERTEX; c[i].x = r ? x1 : x0; c[i].y = b ? y1 : y0; c[i].z = z;
		if (flip) { c[i].u = b ? u1 : u0; c[i].v = r ? v1 : v0; } else { c[i].u = r ? u1 : u0; c[i].v = b ? v1 : v0; }
		c[i].argb = argb; c[i].oargb = oargb;
	}
	draw_done(4); things_();
}
static void fill(u32 *p, u32 f, u32 n) {
	for (; n && (uintptr_t)p & 31; n--) *p++ = f;
	for (; n >= 8; n -= 8, p += 8) {
#ifdef DREAMCAST
		register u32 v asm("r0") = f; __asm__ volatile("movca.l %1, @%0" : : "r"(p), "z"(v) : "memory");     /* the cache need not read what is overwritten */
#else
		p[0] = f;
#endif
		p[1] = f; p[2] = f; p[3] = f; p[4] = f; p[5] = f; p[6] = f; p[7] = f;
	}
	for (; n; n--) *p++ = f;
}
static struct { u32 at, n, line, f; } full[4];      /* pictures that were filled in memory, too */
void rdp_rect(int x0, int y0, int x1, int y1) {
	stats.rects++;
	int whole = CYCLE >= 2; if (whole) { x1 = (x1 & ~3) + 4; y1 = (y1 & ~3) + 4; x0 &= ~3; y0 &= ~3; }
	if (x0 < rdp.sx0) x0 = rdp.sx0; if (y0 < rdp.sy0) y0 = rdp.sy0; if (x1 > rdp.sx1) x1 = rdp.sx1; if (y1 > rdp.sy1) y1 = rdp.sy1;
	if (x1 <= x0 || y1 <= y0) return;
	if (rdp.cimg.addr == rdp.zimg && rdp.cimg.width >= 200) { depth_cleared(x0, y0, x1, y1); return; }
	if (!is_screen()) return;
	rdp_target();
	rdp_late();
	int all = x1 - x0 >= (rdp.cimg.width - 16) * 4 && y1 - y0 >= (int)(rdp.height * .8f) * 4;
	if (CYCLE == CYC_FILL) {
		if (all) {
			/* the whole picture: nothing before it counts any more. It is also filled in memory, so what the program itself draws can be told apart */
			if (scene.things) { draw_show(0); depth_reset(); scene.things = 0; }
			u32 n = (u32)rdp.cimg.width * ((y1 + 3) >> 2) * (rdp.cimg.siz == 3 ? 4 : 2), f = rdp.fill;
			/* what is there already stays, as long as nothing was drawn into it: also when it was filled further down. Not with another colour: some show the memory as it is */
			const u32 line = (u32)rdp.cimg.width * (rdp.cimg.siz == 3 ? 4 : 2);
			static int turn; int k = 0; while (k < 4 && (full[k].at != rdp.cimg.addr || full[k].line != line)) k++;
			if (rdp.cimg.addr + n <= rdram_size) {
				if (k == 4) { k = turn++ & 3; full[k].at = rdp.cimg.addr; full[k].line = line; full[k].n = 0; }
				if (full[k].n < n || full[k].f != f || something(rdp.cimg.addr, n, line, f)) { fill(&RAM32(rdp.cimg.addr), f, n >> 2); if (full[k].f != f || full[k].n < n) full[k].n = n; full[k].f = f; }
			}
			scene.filled = 1; scene.fill = f; scene.width = rdp.cimg.width; scene.span = (u32)rdp.cimg.width * (rdp.cimg.siz == 3 ? 4 : 2) * (u32)rdp.height; if (scene.span > n) scene.span = n; if (scene.addr + scene.span > rdram_size) scene.span = 0;     /* below it was not filled */
		}
		if (skipping) { things_(); return; }
		Look l; memset(&l, 0, sizeof l); l.tex = -1; l.src = B_ONE; l.depth = F_ALWAYS; l.write = 1; draw_look(&l); rdp.dirty |= 1; st.tile = -1;
		quad(x0 * .25f * xs, y0 * .25f * ys, x1 * .25f * xs, y1 * .25f * ys, order(), 0, 0, 0, 0, 0, fill_colour(), 0);
		return;
	}
	if (skipping) { things_(); return; }
	prepare(0, 0, 0, 1); rdp.dirty = 1; st.look.depth = st.look.list == L_OPAQUE ? F_ALWAYS : F_NEAR_OR_SAME;
	u32 c, o; Point p = { 0 }; colours(&p, &c, &o); if (st.look.list != L_OPAQUE && !(c >> 24)) return;
	if (draw_looks != my_look) { draw_look(&st.look); my_look = draw_looks; }
	quad(x0 * .25f * xs, y0 * .25f * ys, x1 * .25f * xs, y1 * .25f * ys, order(), 0, 0, 0, 0, 0, c, o);
}
/* Pictures that are larger than the TMEM are drawn in strips, each one loaded by itself: often hundreds of them. When they do not
 * stay in the texture memory from one time to the next, they come from a few textures that hold the picture as it lies in the memory of the
 * program. (Not otherwise: to see whether a large one is still the same takes longer than for its strips) */
static struct Strips { u32 lo, hi, from, to, seen, since, off; int pitch, siz, right, wide, n, before, again; u32 made, drawn; } strips[16];     /* made, drawn: points since then; again: strips that were made although they had been there */
static void texrect(float fx0, float fy0, float fx1, float fy1, int tile, float ss, float tt, float ds, float dt, int flip);
static int in_strips(float fx0, float fy0, float fx1, float fy1, int tile, float s, float t, float ds, float dt) {
	static struct Strips *by_strip; static u32 tex_then; if (by_strip) { by_strip->again += stats.tex != tex_then; by_strip = NULL; }
	const Tile *tl = &rdp.tile[tile]; if (ntluts) tluts_now();
	if (late.on != 2 || CYCLE == CYC_2 || tl->siz == 3 || tl->shs || tl->sht || tl->tmem * 2u != late.at || tl->line * 2u != late.line || ((tl->fmt == 2 || rdp.hi & 0x8000) && early_end() > 512) || ds <= 0 || dt <= 0) return 0;
	const int bits = 4 << tl->siz, pitch = from_.pitch, cols = late.k * 32 / bits; int x = from_.x * 8 / bits; u32 row = from_.at - from_.x;
	float a = s - tl->sl * .25f, b = t - tl->tl * .25f, w = (fx1 - fx0) * ds, h = (fy1 - fy0) * dt;
	if (a < 0 || b < 0 || a + w - ds + 1 > cols + .01f || b + h - dt + 1 > late.h + .01f || (tl->masks && a + w > 1 << tl->masks) || (tl->maskt && b + h > 1 << tl->maskt)) return 0;
	struct Strips *q = NULL, *old = strips; const int need = (int)(a + w + .99f), full = pitch * 8 / bits;
	static struct Strips *last = strips;                /* mostly it is the same picture as for the strip before */
	if (last->pitch == pitch && last->siz == tl->siz && last->seen == frame_no && row >= last->lo && row <= last->hi && !((row - last->lo) % pitch)) q = last;
	else for (int i = 0, best = 3; i < 16; i++) {
		struct Strips *k = &strips[i]; if (k->seen < old->seen) old = k;
		if (k->pitch != pitch || k->siz != tl->siz || frame_no - k->seen >= 30 || row + 16 * pitch < k->lo || row > k->hi + 16 * pitch) continue;
		/* a picture that moves in from the side: then its lines begin in the middle */
		int m = (s32)(row - k->lo) % pitch; if (m < 0) m += pitch;
		const int fit = !m ? 0 : m * 8 / bits + x + need <= full ? 1 : k->right + ((pitch - m) * 8 / bits - x) <= full ? 2 : 3; if (fit < best) best = fit, q = k;
	}
	if (q) {
		int m = (s32)(row - q->lo) % pitch; if (m < 0) m += pitch;
		if (m && m * 8 / bits + x + need <= full) row -= m, x += m * 8 / bits;
		else if (m) {                                /* further to the left than ever: with some room for the next times */
			const int g = (pitch - m) * 8 / bits; int more = g - x; if (more > 0) { more = (more + 127) & ~127; if (more > full - q->right) more = full - q->right; const u32 n = more * bits / 8; q->lo -= n; q->hi -= n; q->from -= n; q->to -= n; q->right += more; q->wide += more; row -= n; } else more = 0;
			row += pitch - m; x += more - g;
		}
	}
	if (!q) { q = old; memset(q, 0, sizeof *q); q->lo = row; q->hi = row; q->pitch = pitch; q->siz = tl->siz; q->seen = q->since = frame_no; }
	last = q;
	if (q->seen != frame_no) { q->seen = frame_no; q->before = q->n; q->n = 0; q->from = q->lo; q->to = q->hi; q->wide = q->right; if (q->again < 8) q->again = 0; if (frame_no - q->since > 64) { q->since = frame_no; q->made = q->drawn = 0; } }
	q->n++; const u32 end = row + late.h * pitch; 
	/* when it grows from one time to the next it will go on doing so */
	const u32 room = q->before ? 32 * pitch : 0; if (row < q->lo) q->lo = row > room ? row - room : row; if (end > q->hi) q->hi = end + room + pitch < rdram_size ? end + room : end; if (x + need > q->right) q->right = x + need < full ? x + need : full;
	if (q->before < 12 || frame_no < q->off || row < q->from || end > q->to || x + need > q->wide || buf_at(row)) return 0;
	if (q->again < 8) { by_strip = q; tex_then = stats.tex; return 0; }
	a += x; b += (row - q->from) / pitch; const int rows = (q->to - q->from) / pitch, x0 = (int)a >> 9, x1 = (int)(a + w - .01f) >> 9, y0 = (int)b >> 8, y1 = (int)(b + h - .01f) >> 8;
	if ((x0 != x1 && ds != 1) || (y0 != y1 && dt != 1)) return 0;
	/* what prepare() found for the last parts of pictures: a strip often goes over two of them, in turns */
	static struct { u32 key[24]; __typeof__(st) st; u32 argb, oargb; } was[4]; static int next;
	const u32 mode = tl->fmt | tl->pal << 3; const Tile keep = *tl; Tile *to = &rdp.tile[tile];
	for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
		const int ox = i << 9, oy = j << 8, pw = q->wide - ox < 512 ? q->wide - ox : 512, ph = rows - oy < 256 ? rows - oy : 256;      /* more at once needs too much memory */
		float l = a, r_ = a + w, o = b, u = b + h; if (l < ox) l = ox; if (i < x1) r_ = ox + 512; if (o < oy) o = oy; if (j < y1) u = oy + 256;
		memset(to, 0, sizeof *to); to->fmt = keep.fmt; to->siz = keep.siz; to->pal = keep.pal; to->line = 1; to->sh = (pw - 1) * 4; to->th = (ph - 1) * 4; to->cs = to->ct = 1;
		big.on = 2; big.at = q->from; big.stride = pitch * 8 / bits; big.x = ox; big.y = oy;
		const u32 key[24] = { i | j << 16, q->from, q->to, q->wide, pitch, turn, pal_turn, cache_turn, mode, rdp.hi, rdp.lo, rdp.comb[0], rdp.comb[1], rdp.prim, rdp.env, rdp.blend, rdp.fog, rdp.lod | rdp.minlod << 8 | tile << 16, rdp.cimg.addr, rdp.zimg, frame_no, tl->siz };
		int k = 0; for (; k < 4; k++) { const u32 *p = was[k].key; u32 no = 0; for (int n = 0; n < 24 && !no; n += 4) no = (p[n] ^ key[n]) | (p[n + 1] ^ key[n + 1]) | (p[n + 2] ^ key[n + 2]) | (p[n + 3] ^ key[n + 3]); if (!no) break; } rdp.dirty |= 2;
		if (k < 4 && scene.addr == rdp.cimg.addr) { st = was[k].st; solid_argb = was[k].argb; solid_oargb = was[k].oargb; stamp++; my_look = draw_looks - 1; rdp.dirty = 0; }
		const u32 made = stats.tex;
		texrect(fx0 + (l - a) / ds, fy0 + (o - b) / dt, fx0 + (r_ - a) / ds, fy0 + (u - b) / dt, tile, l - ox, o - oy, ds, dt, 0);
		if (k == 4 && !rdp.dirty && st.tex) { k = next++ & 3; memcpy(was[k].key, key, sizeof key); was[k].key[7] = cache_turn; was[k].st = st; was[k].argb = solid_argb; was[k].oargb = solid_oargb; }
		big.on = 0; rdp.dirty |= 2; if (stats.tex != made) q->made += pw * ph;
	}
	if (!st.tex) q->off = frame_no + 600;
	*to = keep; q->drawn += (int)(w * h); if (q->made > 400000 && q->made > 2 * q->drawn) { q->off = frame_no + 600; q->made = q->drawn = 0; }       /* small parts of it change all the time */
	return 1;
}
static void texrect(float fx0, float fy0, float fx1, float fy1, int tile, float ss, float tt, float ds, float dt, int flip) {
	if (rdp_late()) { rdp_none(); return; }
	float cx0 = rdp.sx0 * .25f, cy0 = rdp.sy0 * .25f, cx1 = rdp.sx1 * .25f, cy1 = rdp.sy1 * .25f;
	if (!is_screen()) return;
	if (!big.on && !flip && in_strips(fx0, fy0, fx1, fy1, tile, ss, tt, ds, dt)) return;
	float s0 = ss, t0 = tt, s1, t1;
	if (flip) { s1 = ss + (fy1 - fy0) * ds; t1 = tt + (fx1 - fx0) * dt; } else { s1 = ss + (fx1 - fx0) * ds; t1 = tt + (fy1 - fy0) * dt; }
	/* only what the scissor leaves */
	float *hu0 = flip ? &t0 : &s0, *hu1 = flip ? &t1 : &s1, *ve0 = flip ? &s0 : &t0, *ve1 = flip ? &s1 : &t1, du = flip ? dt : ds, dv = flip ? ds : dt;
	if (fx0 < cx0) { *hu0 += (cx0 - fx0) * du; fx0 = cx0; } if (fx1 > cx1) { *hu1 -= (fx1 - cx1) * du; fx1 = cx1; }
	if (fy0 < cy0) { *ve0 += (cy0 - fy0) * dv; fy0 = cy0; } if (fy1 > cy1) { *ve1 -= (fy1 - cy1) * dv; fy1 = cy1; }
	if (fx1 <= fx0 || fy1 <= fy0) return;
	rdp_target();
	const Tile *tl = &rdp.tile[tile]; float a0 = (s0 < s1 ? s0 : s1) - tl->sl * .25f, a1 = (s0 < s1 ? s1 : s0) - tl->sl * .25f, b0 = (t0 < t1 ? t0 : t1) - tl->tl * .25f, b1 = (t0 < t1 ? t1 : t0) - tl->tl * .25f;
	float ax = a1 - (s0 < s1 ? fabsf(ds) : 0) + 1, bx = b1 - (t0 < t1 ? fabsf(dt) : 0) + 1; if (ax < a1) ax = a1; if (bx < b1) bx = b1;
	int nw = a0 >= 0 && a1 < 512 && !tl->shs ? (int)(ax + .99f) : 0, nh = b0 >= 0 && b1 < 512 && !tl->sht ? (int)(bx + .99f) : 0;
	if ((tl->shs || tl->sht) && tl->masks > 8 && tl->line && tl->maskt) {      /* the same for one whose texture is stretched */
#define STRETCH(n) ((n) > 10 ? (float)(1 << (16 - (n))) : 1.f / (1 << (n)))
		const float k = STRETCH(tl->shs), m = STRETCH(tl->sht), l = tl->sl * .25f, r = tl->tl * .25f, x = (s0 < s1 ? s1 - fabsf(ds) : s0) * k - l, y = (t0 < t1 ? t1 : t0) * m - r;
		if (s0 * k >= l && s1 * k >= l && t0 * m >= r && t1 * m >= r && x + 1 <= (tl->line * (tl->siz == 3 ? 128 : 64)) >> (2 + tl->siz) && y < 512) nw = (int)(x + .99f) + 1, nh = (int)(y + .99f) + 1;
	}
	if (rdp.dirty || st.tile != tile || !st.textured || st.shaded || st.flat_one != 2 || (st.cut && (!nw || !nh || nw > st.nw || nh > st.nh))) {
		only_w = nw; only_h = nh; prepare(tile, 1, 0, 1); only_w = only_h = 0; int q = ((tl->sh - tl->sl) >> 2) + 1; st.nw = !nw ? 0 : nw <= q ? q : up2(nw); q = ((tl->th - tl->tl) >> 2) + 1; st.nh = !nh ? 0 : nh <= q ? q : up2(nh); if (st.cut & 2) st.nw = nw, st.nh = nh; st.flat_one = 2;
		if (using_z() && !(rdp.lo & 4)) { }         /* rectangles take the depth of a register, or none */
		if (!(rdp.lo & 4 && using_z())) st.look.depth = st.look.list == L_OPAQUE ? F_ALWAYS : F_NEAR_OR_SAME;
		Point p = { 0 }; colours(&p, &solid_argb, &solid_oargb);
	}
	if (st.look.list == L_BLEND && !st.look.texalpha && !(solid_argb >> 24)) return;
	Look l = st.look;
	/* points stay points when nothing is stretched */
	if (l.smooth && fabsf(fabsf(du) - 1) < .001f && fabsf(fabsf(dv) - 1) < .001f && xs == 1) l.smooth = 0;
	/* smooth: the first and the last point of a line show what they show on the N64, nothing from beyond the edges */
	if (l.smooth) {
		float n = fx1 - fx0, p = n * xs, d; if (n > 1) { d = (n - 1) * du / (p - 1); *hu0 -= d * .5f; *hu1 = *hu0 + p * d; }
		n = fy1 - fy0; p = n * ys; if (n > 1) { d = (n - 1) * dv / (p - 1); *ve0 -= d * .5f; *ve1 = *ve0 + p * d; }
	}
	/* one line for all: exactly on the edge between two rounding would choose. The N64 counts in 1/32, so this never reaches the next */
	if (!l.smooth) { if (!du) { *hu0 += 1 / 64.f; *hu1 = *hu0; } if (!dv) { *ve0 += 1 / 64.f; *ve1 = *ve0; } }
	float z; if (rdp.lo & 4 && using_z()) {
		float v = (rdp.primz & 0x7FFF) / 32768.f, base = base_of_depth(), k = 1 - v;
		if (line_age && frame_no - line_age < 3) { k = (line_a + line_b * v) / near_iw; if (k < 0) k = 0; if (k > 1) k = 1; line_age = frame_no - 1; }       /* the next triangle tells it anew */
		z = base * DEEP * k + base;
	} else z = order();
	draw_look(&l); rdp.dirty |= 0;
	quad(fx0 * xs, fy0 * ys, fx1 * xs, fy1 * ys, z, s0 * st.us + st.uo, t0 * st.vs + st.vo, s1 * st.us + st.uo, t1 * st.vs + st.vo, flip, solid_argb, solid_oargb);
}

void rdp_texrect(int x0, int y0, int x1, int y1, int tile, int s, int t, int dsdx, int dtdy, int flip) {
	stats.rects++; if (rdp_skips) return;
	int cyc = CYCLE; float ds = dsdx / 1024.f;
	if (cyc >= 2) { x1 = (x1 & ~3) + 4; y1 = (y1 & ~3) + 4; ds *= .25f; if (cyc == CYC_FILL) return; }
	texrect(x0 * .25f, y0 * .25f, x1 * .25f, y1 * .25f, tile, s / 32.f, t / 32.f, ds, dtdy / 1024.f, flip);
}
/* a picture from memory: stride and size in texels, step: texels for one point of the screen */
void rdp_image(u32 at, u32 tlut, int stride, int x, int y, int w, int h, int fmt, int siz, float px, float py, float ds, float dt, int flip_x, int flip_y, int pal) {
	if (CYCLE == CYC_COPY) { w >>= 2; ds *= .25f; }  /* four points at once */
	if (w <= 0 || h <= 0 || ds <= 0 || dt <= 0) return;
	if (ntluts) tluts_now(); settle(); if (fmt == 2 && tlut) { for (int i = 0; i < (siz ? 256 : 16) && tlut + 2 <= rdram_size; i++, tlut += 2) { u16 v = RAM16(tlut); u32 o = 0x800 + i * 8; TH(o) = TH(o + 2) = TH(o + 4) = TH(o + 6) = v; } tmem_age++; pal_lost(); }
	u32 old = rdp.hi; if (fmt == 2 && !(rdp.hi & 0x8000)) rdp.hi |= 0x8000;
	for (int oy = 0; oy < h; oy += 512) for (int ox = 0; ox < w; ox += 512) {
		int pw = w - ox < 512 ? w - ox : 512, ph = h - oy < 512 ? h - oy : 512; Tile *t = &rdp.tile[0];
		memset(t, 0, sizeof *t); t->fmt = fmt; t->siz = siz; t->line = 1; t->pal = pal; t->sh = (pw - 1) * 4; t->th = (ph - 1) * 4; t->cs = t->ct = 1; rdp.dirty |= 2;
		big.on = 1; big.at = at; big.stride = stride; big.x = x + ox; big.y = y + oy;
		float x0 = px + (flip_x ? w - ox - pw : ox) / ds, y0 = py + (flip_y ? h - oy - ph : oy) / dt;
		texrect(x0, y0, x0 + pw / ds, y0 + ph / dt, 0, flip_x ? pw : 0, flip_y ? ph : 0, flip_x ? -ds : ds, flip_y ? -dt : dt, 0);
		big.on = 0; rdp.dirty |= 2;
	}
	rdp.hi = old;
}
/* a part of the TMEM, w times h texels: flat, with its corner at x, y */
void rdp_piece(int fmt, int siz, int pal, int line, int tmem, int clamp, float w, float h, float x, float y, float ds, float dt, int flip_x, int flip_y) {
	if (rdp_skips || w <= 0 || h <= 0 || ds <= 0 || dt <= 0) return;
	Tile *t = &rdp.tile[0]; memset(t, 0, sizeof *t); t->fmt = fmt; t->siz = siz; t->pal = pal; t->line = line; t->tmem = tmem; t->sh = (int)(w * 4) - 4; t->th = (int)(h * 4) - 4; t->cs = t->ct = clamp; rdp.dirty |= 2; stats.rects++;
	texrect(x, y, x + w / ds, y + h / dt, 0, flip_x ? w : 0, flip_y ? h : 0, flip_x ? -ds : ds, flip_y ? -dt : dt, 0);
}

static float zfit = 1;
void rdp_triangle(const Point *a, const Point *b, const Point *c, int tile, int textured, int shaded) {
	const Point *v[3] = { a, b, c }; stats.tris++;
	if (!is_screen()) return;
	if (rdp_late()) { rdp_none(); return; }
	if (rdp.dirty || st.tile != tile || st.flat_one != (4 | textured | shaded << 1)) { rdp_target(); prepare(tile, textured, shaded, 0); if (rdp.by_list == 1 && !(rdp.hi & 0x80000)) { st.us *= .5f; st.vs *= .5f; }       /* without perspective the program hands over half of them */
		st.flat_one = 4 | textured | shaded << 1; if (st.solid) { Point p = { 0 }; colours(&p, &solid_argb, &solid_oargb); } }
	else if (rdp.cimg.addr != scene.addr) rdp_target();
	int z = using_z(); float base, most = near_iw;
	if (z) base = base_of_depth() * DEEP; else base = stacked ? 0 : order();
	if (a->iw > most) most = a->iw; if (b->iw > most) most = b->iw; if (c->iw > most) most = c->iw;
	if (most > 1 && !stacked) { float m = a->iw > b->iw ? a->iw : b->iw; if (c->iw > m) m = c->iw; if (m > nearest) nearest = m; }
	if (z && line_age != frame_no) { if (a->iw > 0 && b->iw > 0 && c->iw > 0) { depth_line(a, b, frame_no); if (line_age != frame_no) depth_line(a, c, frame_no); } else line_age = 0; }
	if (!stacked) near_iw = most; float scale = stacked ? 1 : base / most; if (z && (rdp.lo >> 10 & 3) == 3) scale *= 1.0005f;
	if (draw_looks != my_look) { draw_look(&st.look); my_look = draw_looks; }
	Corner *o = draw_room(3); if (!o) return;
	const float us = st.us, vs = st.vs, uo = st.uo, vo = st.vo, xk = xs, yk = ys, far_ = zfit * most; const int solid = st.solid; const u32 now = stamp;
	for (int i = 0; i < 3; i++) {                   /* read and written in the order of the memory: the SH-4 has no address with an offset for floats */
		const Point *p = v[i]; const float *q = &p->x; float *w = (float *)o; u32 argb = solid_argb, oargb = solid_oargb;
		if (!solid) { if (p->stamp != now) { Point *k = (Point *)p; colours(p, &k->argb, &k->oargb); k->stamp = now; } argb = p->argb; oargb = p->oargb; }
		float x = *q++, y = *q++, iw = *q++, deep = *q++, tu = *q++, tv = *q++;
		o->flags = i == 2 ? END : VERTEX; w++; *w++ = x * xk; *w++ = y * yk;
		if (z) { if (iw <= 0) iw = (1.001f - deep) * far_; deep = scale * iw; } else deep = iw > 0 ? scale * iw : base;
		*w++ = deep; *w++ = tu * us + uo; *w++ = tv * vs + vo; o->argb = argb; o->oargb = oargb; o++; __builtin_prefetch(o);
	}
	draw_done(3); things_();
}

/* the same for many at once: everything that does not change between them stays in registers */
struct Same rdp_same;
/* -1: never, 0: not yet, 1: yes, 2: only without perspective */
int rdp_same_look(int tile, int textured, int shaded) {
	if (!is_screen()) return -1;
	if (rdp.dirty || st.tile != tile || st.flat_one != (4 | textured | shaded << 1) || rdp.cimg.addr != scene.addr || !decided || skipping || draw_looks != my_look) return 0;
	rdp_same.most = near_iw > 1 && nearest < near_iw ? nearest : near_iw; rdp_same.solid = st.solid; rdp_same.stamp = stamp; return using_z() && line_age != frame_no ? 2 : 1;
}
void rdp_same_colour(Point *p) { colours(p, &p->argb, &p->oargb); p->stamp = stamp; }
void rdp_same_draw(const Point **v, int n) {
	const int z = using_z(); float scale = 0; if (z) { scale = base_of_depth() * DEEP / near_iw; if ((rdp.lo >> 10 & 3) == 3) scale *= 1.0005f; if (line_age != frame_no) line_age = 0; }
	float *w = (float *)draw_room(n * 3); stats.tris += n; draw_done(n * 3); things_(); scene.things += n - 1;
	const float us = st.us, vs = st.vs, uo = st.uo, vo = st.vo, xk = xs, yk = ys, far_ = zfit * near_iw; const int solid = st.solid;
	if (!z) for (; n; n--) {                        /* each one nearer than the last */
		const float base = order(), by = base / near_iw;
		for (int i = 3; i; i--) {
			const float *q = &(*v++)->x; float x = *q++, y = *q++, iw = *q++, tu, tv; q++; tu = *q++; tv = *q++;
			__builtin_prefetch(w + 8);
			*(u32 *)w = i == 1 ? END : VERTEX; w++; *w++ = x * xk; *w++ = y * yk;
			*w++ = iw > 0 ? by * iw : base; *w++ = tu * us + uo; *w++ = tv * vs + vo;
			if (solid) { *(u32 *)w = solid_argb; w++; *(u32 *)w = solid_oargb; w++; } else { const u32 *c = (const u32 *)(q + 6); *(u32 *)w = *c++; w++; *(u32 *)w = *c; w++; }
		}
	}
	else for (; n; n--) for (int i = 3; i; i--) {
		const float *q = &(*v++)->x; float x = *q++, y = *q++, iw = *q++, deep = *q++, tu = *q++, tv = *q++;
		__builtin_prefetch(w + 8);
		*(u32 *)w = i == 1 ? END : VERTEX; w++; *w++ = x * xk; *w++ = y * yk;
		if (iw <= 0) iw = (1.001f - deep) * far_;
		*w++ = scale * iw; *w++ = tu * us + uo; *w++ = tv * vs + vo;
		if (solid) { *(u32 *)w = solid_argb; w++; *(u32 *)w = solid_oargb; w++; } else { const u32 *c = (const u32 *)(q + 6); *(u32 *)w = *c++; w++; *(u32 *)w = *c; w++; }
	}
}

/* ---- triangles as the drawing processor gets them: edges and slopes */
/* Without depth the last one counts, and there are programs whose 1/w begins anew with each triangle, so it does not say what is
 * nearer. Such a triangle lies before everything that is there already in the fields of the picture it touches. All before all would
 * need more room than there is: from its near end to its far one it can be 20 times as deep. Where the room gets short, or a triangle
 * is almost even, its texture lies flat: that is seen less than a wheel in front of the car. byx, byy: how 1/w grows */
#define FIELDS 32
#define PILE_END 100000.f
static int pile(Point *p, int n, float byx, float byy) {
	static float (*field)[FIELDS], ground, seen;      /* few programs need it */
	if (!field && !(field = malloc(sizeof *field * FIELDS))) return 0;
	if (!piled) { piled = 1; memset(field, 0, sizeof *field * FIELDS); seen = 0; } if (zlevel != seen) ground = zlevel;      /* something else was drawn, maybe everywhere */
	float x0 = p->x, x1 = x0, y0 = p->y, y1 = y0, least = p->iw, most = least, at = least, k = 0; const float ox = x0, oy = y0;
	for (int i = 1; i < n; i++) { const float x = p[i].x, y = p[i].y, w = p[i].iw; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; if (w < least) least = w; if (w > most) most = w; }
	const float end = had_depth | has_depth ? 1.f : PILE_END; int even = most < least * (zlevel < end * .001f ? 1.05f : 1.25f);
	const float fw = (float)rdp.width / FIELDS, fh = (float)rdp.height / FIELDS, aw = 1 / fw, ah = 1 / fh;
#define FIELD(v) ((v) < 0 ? 0 : (v) > FIELDS - 1 ? FIELDS - 1 : (int)(v))
	const int c = FIELD(y0 * ah), d = FIELD(y1 * ah); u8 from[FIELDS], to[FIELDS];
	if (c == d || x1 - x0 < fw * 2) { const int a = FIELD(x0 * aw), b = FIELD(x1 * aw); for (int y = c; y <= d; y++) { from[y] = a; to[y] = b; } }
	else {                                      /* which ones it touches in each line */
		float l[FIELDS], r[FIELDS]; for (int y = c; y <= d; y++) { l[y] = 1e9f; r[y] = -1e9f; }
		for (int i = 0; i < n; i++) {
			const Point *a = p + i, *b = p + (i + 1 < n ? i + 1 : 0); if (a->y > b->y) { const Point *t = a; a = b; b = t; }
			const int e = FIELD(b->y * ah); const float h = b->y - a->y, m = h > .01f ? (b->x - a->x) / h : 0; float u = a->x;
			for (int y = FIELD(a->y * ah); y <= e; y++) { const float v = y == e ? b->x : a->x + ((y + 1) * fh - a->y) * m, lo = u < v ? u : v, hi = u < v ? v : u; if (lo < l[y]) l[y] = lo; if (hi > r[y]) r[y] = hi; u = v; }
		}
		for (int y = c; y <= d; y++) { from[y] = FIELD(l[y] * aw); to[y] = FIELD(r[y] * aw); }
	}
	for (;; even = 1) {
		if (even) { least = most = at = 1; byx = byy = 0; k = 0; }
		const float gx = byx * fw, gy = byy * fh, out = (fabsf(gx) + fabsf(gy)) * .5f; at += (fw * .5f - ox) * byx + (fh * .5f - oy) * byy;
		for (int y = c; y <= d; y++) for (int x = from[y]; x <= to[y]; x++) { float w = at + x * gx + y * gy - out, f = field[y][x]; if (w < least) w = least; if (f < ground) f = ground; if (f > k * w) k = f / w; }
		k *= STEP; if (!even && k * most > end) continue;
		for (int y = c; y <= d; y++) for (int x = from[y]; x <= to[y]; x++) { float w = at + x * gx + y * gy + out; if (w > most) w = most; w *= k; if (w > field[y][x]) field[y][x] = w; }
		break;
	}
	if (k * most > zlevel) zlevel = k * most; seen = zlevel; for (int i = 0; i < n; i++) p[i].iw = even ? k : p[i].iw * k;
	return 1;
}
/* only what the scissor leaves: a corner more at most for each side */
static int cut_side(float *u, float *v, int n, float at, int below) {      /* u: along the axis it is cut on */
	float a[12], b[12]; int k = 0; memcpy(a, u, n * 4); memcpy(b, v, n * 4);
	for (int i = 0; i < n; i++) {
		const int j = i + 1 < n ? i + 1 : 0; const float p = below ? at - a[i] : a[i] - at, q = below ? at - a[j] : a[j] - at;
		if (p >= 0) { u[k] = a[i]; v[k++] = b[i]; } if ((p >= 0) != (q >= 0) && k < 12) { u[k] = at; v[k++] = b[i] + (b[j] - b[i]) * (p / (p - q)); } if (k > 11) break;
	}
	return k;
}
static void edges(const u32 *w, int op) {
	int shade = op & 4, tex = op & 2, zb = op & 1, left = w[0] >> 23 & 1, tile = w[0] >> 16 & 7; (void)left;
#define S14(x) ((s32)((x) << 18) >> 18)
	float yl = S14(w[0]) * .25f, ym = S14(w[1] >> 16) * .25f, yh = S14(w[1]) * .25f, top = floorf(yh);
#define FX(i) ((s32)w[i] * (1 / 65536.f))
	float xl = FX(2), dl = FX(3), xh = FX(4), dh = FX(5), xm = FX(6), dm = FX(7);
	const u32 *sc = w + 8, *tc = sc + (shade ? 16 : 0), *zc = tc + (tex ? 16 : 0);
	/* value at the start, by x, along the edge */
#define CO(p, i, lo) ((s32)(lo ? ((p)[(i)] << 16 | ((p)[(i) + 4] & 0xFFFF)) : (((p)[(i)] & 0xFFFF0000) | (p)[(i) + 4] >> 16)) * (1 / 65536.f))
	float base[8] = { 0 }, dx[8] = { 0 }, de[8] = { 0 }; int persp = rdp.hi >> 19 & 1;
	if (shade) for (int i = 0; i < 4; i++) { base[i] = CO(sc, i >> 1, i & 1); dx[i] = CO(sc, 2 + (i >> 1), i & 1); de[i] = CO(sc, 8 + (i >> 1), i & 1); }
	if (tex) for (int i = 0; i < 3; i++) { base[4 + i] = CO(tc, i >> 1, i & 1); dx[4 + i] = CO(tc, 2 + (i >> 1), i & 1); de[4 + i] = CO(tc, 8 + (i >> 1), i & 1); }
	if (zb) { base[7] = FX(zc - w + 0); dx[7] = FX(zc - w + 1); de[7] = FX(zc - w + 2); }
	float px[12], py[12]; int n = 0;
	float th = xh + (yh - top) * dh, tm = xm + (yh - top) * dm, mm = xm + (ym - top) * dm, bh = xh + (yl - top) * dh, bl = xl + (yl - ym) * dl;
	px[n] = th; py[n++] = yh;
	if (fabsf(tm - th) > 1.5f) { px[n] = tm; py[n++] = yh; }
	if (ym > yh && ym < yl) { px[n] = fabsf(mm - xl) < 1.5f ? xl : mm; py[n++] = ym; if (fabsf(mm - xl) >= 1.5f) { px[n] = xl; py[n++] = ym; } }
	else if (ym >= yl) { bl = mm; if (fabsf(bl - bh) <= 1.5f) bl = bh; } else if (fabsf(xl - th) > .01f && fabsf(tm - th) <= 1.5f) { px[n] = xl; py[n++] = ym; }
	if (fabsf(bl - bh) > 1.5f || (n == 1 && bl != bh)) { px[n] = bl; py[n++] = yl; }
	px[n] = bh; py[n++] = yl;
	if (n < 3) return;
	{ float l = px[0], r = l; for (int i = 1; i < n; i++) { if (px[i] < l) l = px[i]; if (px[i] > r) r = px[i]; } const float o[4] = { rdp.sx0 * .25f, rdp.sx1 * .25f, rdp.sy0 * .25f, rdp.sy1 * .25f };
	  if (l >= o[1] || r <= o[0] || yh >= o[3] || yl <= o[2]) { if (is_screen() && rdp_late()) rdp_none(); stats.tris++; return; }
	  if (l < o[0]) n = cut_side(px, py, n, o[0], 0); if (r > o[1]) n = cut_side(px, py, n, o[1], 1); if (yh < o[2]) n = cut_side(py, px, n, o[2], 0); if (yl > o[3]) n = cut_side(py, px, n, o[3], 1); if (n < 3) return; }
	Point pt[12];
	for (int i = 0; i < n; i++) {
		float y = py[i] - top, x = px[i] - (xh + y * dh), v[8]; for (int k = 0; k < 8; k++) v[k] = base[k] + de[k] * y + dx[k] * x;
		Point *p = &pt[i]; p->stamp = 0; p->x = px[i]; p->y = py[i]; p->r = v[0] / 255; p->g = v[1] / 255; p->b = v[2] / 255; p->a = p->fog = v[3] / 255; p->z = v[7] / 32768.f; if (p->z < 0) p->z = 0; if (p->z > 1) p->z = 1;
		if (tex && persp) { float W = v[6] < 1 ? 1 : v[6]; p->iw = W / 32768.f; p->s = v[4] / W * 1024.f; p->t = v[5] / W * 1024.f; } else { p->iw = 0; p->s = v[4] / 32.f; p->t = v[5] / 32.f; }
	}
	if (tex && persp && !using_z() && is_screen() && (rdp_target(), !in_depth)) stacked = pile(pt, n, dx[6] * (1 / 32768.f), (de[6] - dx[6] * dh) * (1 / 32768.f));
	for (int i = 2; i < n; i++) rdp_triangle(&pt[0], &pt[i - 1], &pt[i], tile, !!tex, !!shade);
	stacked = 0;
}

/* ---- loads into the texture memory */
static void settle_one(void);
static void settle_(void) {
	if (nearly) { const struct Late last = late; const int n = nearly; nearly = 0; for (int i = 0; i < n; i++) { late = early[i]; settle_one(); } late = last; }
	settle_one();
}
static void settle_one(void) {                      /* a line of the picture at once, every second one turned round */
	if (late.end > 512) pal_lost();
	if (late.on == 3) {                             /* red and green in the lower half, blue and alpha in the upper one */
		const u32 *s = late.s; u32 at = late.at, line = 0; late.on = 0;
		for (u32 i = late.k; i; i--, s += 2, at++, line += late.dxt) { u32 u = s[0], v = s[1], q = at ^ (line >> 11 & 1); tmem[q & 511] = (u & 0xFFFF0000) | v >> 16; tmem[(q & 511) | 512] = u << 16 | (v & 0xFFFF); }
		return;
	}
	if (late.on == 2) {
		const u32 *r = late.s; u32 at = late.at; late.on = 0;
		for (u32 y = 0; y < late.h; y++, r += late.pitch, at += late.line) {      /* in pairs, every second line turned round */
			const u32 *s = r; u32 *d = &tmem[at]; int k = late.k;
			if (!(y & 1)) { for (; k > 1; k -= 2, s += 2, d += 2) { u32 p = s[0], q = s[1]; d[0] = p; d[1] = q; } if (k) d[0] = s[0]; }
			else { for (; k > 1; k -= 2, s += 2, d += 2) { u32 p = s[0], q = s[1]; d[0] = q; d[1] = p; } if (k) d[1] = s[0]; }
		}
		return;
	}
	const u32 *s = late.s, *end = s + (late.end - late.at); u32 *d = &tmem[late.at]; int dxt = late.dxt; late.on = 0;
	if (!dxt) { for (; s + 8 <= end; s += 8, d += 8) { u32 p = s[0], q = s[1], v = s[2], w = s[3]; d[0] = p; d[1] = q; d[2] = v; d[3] = w; p = s[4]; q = s[5]; v = s[6]; w = s[7]; d[4] = p; d[5] = q; d[6] = v; d[7] = w; } for (; s < end; s += 2, d += 2) { d[0] = s[0]; d[1] = s[1]; } return; }
	dxt = -dxt;                   /* counts down, the bit below 0 says when a line ends */
	s32 left = 0x800; int turned = 0;
	while (s < end) {
		if (!turned) do { u32 p = s[0], q = s[1]; s += 2; d[0] = p; d[1] = q; d += 2; left += dxt; } while (left > 0 && s < end);
		else do { u32 p = s[0], q = s[1]; s += 2; d[0] = q; d[1] = p; d += 2; left += dxt; } while (left > 0 && s < end);
		while (left <= 0) { left += 0x800; turned ^= 1; }
	}
}
/* the next block is loaded over from..end: what it covers is not needed any more, the rest waits */
static void put_aside(u32 from, u32 end) {
	int k = 0; for (int i = 0; i < nearly; i++) if (early[i].at < from || early[i].end > end) { if (k != i) early[k] = early[i]; k++; } nearly = k;
	if (late.at >= from && late.end <= end) return;
	if (late.on == 3 || nearly == EARLY) { settle_(); return; }
	early[nearly++] = late;
}
/* from an address inside a word */
static void load_shifted(u32 at, u32 odd, u32 a, int n) {
	const u32 *s = &RAM32(a & ~3u); int l = (a & 3) * 8, r = 32 - l; u32 v = *s++;
	if (!(at & 1)) while (n > 1) {                  /* in pairs */
		at &= 1023; int k = (n < 1024 - (int)at ? n : 1024 - (int)at) >> 1; u32 *d = &tmem[at], *e = d + (odd & 1); d += !(odd & 1); n -= k * 2; at += k * 2;      /* e: the first one */
		if (l == 16) do { u32 p = s[0], q = s[1]; s += 2; *e = v << 16 | p >> 16; e += 2; *d = p << 16 | q >> 16; d += 2; v = q; } while (--k);
		else do { u32 p = s[0], q = s[1]; s += 2; *e = v << l | p >> r; e += 2; *d = p << l | q >> r; d += 2; v = q; } while (--k);
	}
	for (; n > 0; n--, at++) { u32 w = *s++; tmem[(at ^ odd) & 1023] = v << l | w >> r; v = w; }
}
static void load_block(int n, int sl, int tl, int sh, int dxt) {
	if (ntluts) tluts_now();
	Tile *t = &rdp.tile[n]; int siz = rdp.timg.siz, words = ((sh - sl + 1) * (4 << siz) + 63) >> 6; u32 a = rdp.timg.addr + ((tl * rdp.timg.width * 4 << siz) >> 3) + ((sl * 4 << siz) >> 3), at = t->tmem * 2, line = 0; from_.at = a; from_.pitch = 0;
	t->sl = sl; t->tl = tl; t->sh = sh; t->th = dxt; tmem_age++; rdp.dirty |= 2;
	if (words > 512) words = 512;
	if (a & 3) {                                    /* starts inside a word: byte by byte */
		settle(); if (at + words * 2 > 512) pal_lost();
		if (a + words * 8 + 4 <= rdram_size) {
			for (int i = 0; i < words; ) {          /* as many at once as belong to the same line */
				int k = 0; const u32 odd = line >> 11 & 1; do k++, line += dxt; while (i + k < words && (line >> 11 & 1) == odd);
				load_shifted(at + i * 2, odd, a + i * 8, k * 2); i += k;
			}
			return;
		}
		for (int i = 0; i < words * 8 && a + i < rdram_size; i++) { int odd = line >> 11 & 1; TB((at * 4 + i) ^ (odd ? 4 : 0)) = RAM8(a + i); if ((i & 7) == 7) line += dxt; }
		return;
	}
	if (a + words * 8 > rdram_size) return;
	const u32 *s = &RAM32(a);
	if (t->siz == 3 && at + words <= 512) {
		if (late.on && (nearly || !(late.on == 3 && late.at == at && late.k <= (u32)words))) settle_();
		late.s = s; late.at = at; late.end = 1024; late.k = words; late.dxt = dxt; late.on = 3; return;
	}
	if (t->siz == 3) { settle(); pal_lost(); for (int i = 0; i < words * 2; i++) { int odd = line >> 11 & 1; u32 v = s[i], x = (at * 4 + i * 2) ^ (odd ? 4 : 0); TH(x & 0x7FF) = v >> 16; TH((x & 0x7FF) | 0x800) = v; if (i & 1) line += dxt; } return; }
	if (at + words * 2 <= 1024) {
		if (late.on) put_aside(at, at + words * 2);
		late.s = s; late.at = at; late.end = at + words * 2; late.dxt = dxt; late.on = 1; return;
	}
	settle(); pal_lost();
	for (int i = 0; i < words; i++, line += dxt) { int o = line >> 11 & 1; tmem[(at + i * 2 + o) & 1023] = s[i * 2]; tmem[(at + i * 2 + 1 - o) & 1023] = s[i * 2 + 1]; }
}
static void load_tile(int n, int sl, int tl, int sh, int th) {
	if (ntluts) tluts_now();
	Tile *t = &rdp.tile[n]; int siz = rdp.timg.siz, w = ((sh - sl) >> 2) + 1, h = ((th - tl) >> 2) + 1; u32 pitch = rdp.timg.width * 4 << siz >> 3, a = rdp.timg.addr + (tl >> 2) * pitch + (((sl >> 2) * 4 << siz) >> 3), row = (w * 4 << siz) >> 3; from_.at = a; from_.pitch = pitch; from_.x = ((sl >> 2) * 4 << siz) >> 3;
	t->sl = sl; t->tl = tl; t->sh = sh; t->th = th; tmem_age++; rdp.dirty |= 2;
	{	/* as a block: only when the texture is new */
		u32 at = t->tmem * 2, line = t->line * 2, k = (row + 7) >> 3 << 1, end = at + (h - 1) * line + k;      /* always whole words of 64 bits */
		if (siz != 3 && h > 0 && w > 0 && !(a & 3) && !(pitch & 3) && k <= line && end <= 1024 && a + (h - 1) * pitch + row + 8 <= rdram_size) {
			if (late.on && k == line) put_aside(at, end);
			else if (late.on) {                         /* with gaps between its lines it covers only one of the same kind */
#define COVERS(q) ((q)->on == 2 && at == (q)->at && line == (q)->line && k >= (q)->k && end >= (q)->end && (u32)h >= (q)->h)
				int m = 0; for (int i = 0; i < nearly; i++) if (!COVERS(&early[i])) { if (m != i) early[m] = early[i]; m++; } nearly = m;
				if (!COVERS(&late)) { if (late.on == 3 || nearly == EARLY) settle_(); else early[nearly++] = late; }
			}
			late.s = &RAM32(a); late.at = at; late.end = end; late.pitch = pitch >> 2; late.line = line; late.k = k; late.h = h; late.on = 2; return;
		}
	}
	settle(); if (siz != 3) row = (row + 7) & ~7u;      /* always whole words: otherwise the rest is from the texture before, and known ones seem new */
	if (siz == 3 || t->tmem * 8 + (h > 0 ? h - 1 : 0) * t->line * 8 + row > 2048) pal_lost();
	for (int y = 0; y < h; y++, a += pitch) {
		u32 at = t->tmem * 8 + y * t->line * 8, odd = y & 1 ? 4 : 0;
		if (a + row > rdram_size) return;
		if (siz == 3 && !(a & 3) && !(w & 1)) {         /* red and green in the lower half, blue and alpha in the upper one */
			const u32 *s = &RAM32(a); u32 p = at >> 2, o = odd >> 2;
			for (int x = w >> 1; x; x--, s += 2, p++) { u32 u = s[0], v = s[1], q = (p ^ o) & 511; tmem[q] = (u & 0xFFFF0000) | v >> 16; tmem[q | 512] = u << 16 | (v & 0xFFFF); }
		} else if (siz == 3) for (int x = 0; x < w; x++) { u32 v = RAM32((a & ~3u) + x * 4), p = ((at + x * 2) ^ odd) & 0x7FF; TH(p) = v >> 16; TH(p | 0x800) = v; }
		else if (!(a & 3) && (at >> 2 & 1023) + (row + 7) / 8 * 2 <= 1024 && a + row + 8 <= rdram_size) {      /* in pairs, every second line turned round */
			const u32 *s = &RAM32(a); u32 *d = &tmem[at >> 2 & 1023]; int k = (row + 3) >> 2;
			if (!odd) { for (; k > 1; k -= 2, s += 2, d += 2) { u32 p = s[0], q = s[1]; d[0] = p; d[1] = q; } if (k) d[0] = s[0]; }
			else { for (; k > 1; k -= 2, s += 2, d += 2) { u32 p = s[0], q = s[1]; d[0] = q; d[1] = p; } if (k) d[1] = s[0]; }
		}
		else if (!(a & 3)) { const u32 *s = &RAM32(a); at >>= 2; odd >>= 2; for (u32 i = 0; i < (row + 3) >> 2; i++) tmem[((at + i) ^ odd) & 1023] = s[i]; }
		else if (a + row + 4 <= rdram_size) load_shifted(at >> 2, odd >> 2, a, row >> 2);
		else for (u32 i = 0; i < row; i++) TB((at + i) ^ odd) = RAM8(a + i);
	}
}
static int tlut_same(const u32 *d, u32 a, int k) { for (; k > 0; k--, a += 2, d += 2) { u32 v = RAM16(a); v |= v << 16; if (d[0] != v || d[1] != v) return 0; } return 1; }
static void tlut_now(u32 a, u32 at, int k) {
	if (late.on && (early_end() > at >> 2 || (at >> 2) + k * 2 > 1024)) settle_();
	if (at + k * 8 <= 4096 && a + k * 2 <= rdram_size) {
		u32 *d = &tmem[at >> 2]; int e = ((int)at - 2048) >> 3, plain = e >= 0 && k > 0 && !((a | e << 1 | k << 1) & 3) && !(at & 7);
		u32 groups = plain ? ((2u << ((e + k - 1) >> 4)) - 1) & ~((1u << (e >> 4)) - 1) : 0;
		if (plain && (pal_known & groups) == groups) {      /* the same colours again: the textures stay as they are */
			const u32 *p = &RAM32(a), *q = &pal[e >> 1]; int n = k >> 1;
			for (; n >= 4; n -= 4, p += 4, q += 4) if ((p[0] ^ q[0]) | (p[1] ^ q[1]) | (p[2] ^ q[2]) | (p[3] ^ q[3])) break;
			for (; n > 0 && *p == *q; n--, p++, q++) ;
			if (!n) return;
		} else if (tlut_same(d, a, k)) {
			if (plain && !((e | k) & 15)) { memcpy(&pal[e >> 1], &RAM32(a), k * 2); pal_known |= groups; }
			return;
		}
		tmem_age++; pal_turn++; rdp.dirty |= 2;
		if (plain) {
			if (!((e | k) & 15)) pal_known |= groups;       /* a part of 16: only good when the rest was */
			u32 *q = &pal[e >> 1]; for (const u32 *p = &RAM32(a); k > 1; k -= 2, d += 4) { u32 v = *p++, x = v >> 16, y = v << 16; *q++ = v; x |= x << 16; y |= y >> 16; d[0] = x; d[1] = x; d[2] = y; d[3] = y; }
			return;
		}
		if (at + k * 8 > 2048) pal_known = 0;
		if (!(a & 3)) for (const u32 *p = &RAM32(a); k > 1; k -= 2, a += 4, d += 4) { u32 v = *p++, x = v >> 16, y = v << 16; x |= x << 16; y |= y >> 16; d[0] = x; d[1] = x; d[2] = y; d[3] = y; }
		for (; k > 0; k--, a += 2, d += 2) { u32 v = RAM16(a); d[0] = d[1] = v << 16 | v; } return;
	}
	tmem_age++; rdp.dirty |= 2; pal_lost();
	for (int i = 0; i < k && a < rdram_size; i++, a += 2, at += 8) { u16 v = RAM16(a); TH(at) = TH(at + 2) = TH(at + 4) = TH(at + 6) = v; }
}
/* in a picture that is left out they are only noted, and done when something is drawn again */
static struct { u32 a, at; int k; } tluts[16];
static void tluts_now(void) { int n = ntluts; ntluts = 0; for (int i = 0; i < n; i++) tlut_now(tluts[i].a, tluts[i].at, tluts[i].k); }
static void load_tlut(int n, int sl, int tl, int sh) {     /* the line counts as well: from the 1024th colour on the column is too small */
	u32 a = rdp.timg.addr + ((tl >> 2) * rdp.timg.width + (sl >> 2)) * 2, at = rdp.tile[n].tmem * 8; int k = ((sh - sl) >> 2) + 1;
	if (rdp_skips) {
		int m = 0; for (int i = 0; i < ntluts; i++) if (tluts[i].at < at || tluts[i].at + tluts[i].k * 8 > at + k * 8) tluts[m++] = tluts[i];
		if ((ntluts = m) == 16) tluts_now();
		tluts[ntluts].a = a; tluts[ntluts].at = at; tluts[ntluts++].k = k; rdp.dirty |= 2; return;
	}
	if (ntluts) tluts_now();
	tlut_now(a, at, k);
}

void rdp_command(const u32 *w) {
	u32 a = w[0], b = w[1]; int n = b >> 24 & 7;
	switch (a >> 24 & 63) {
	case 0x29: scene.complete = 1; rdp_skips = 0; break;
	case 0x2D: rdp.sx0 = a >> 12 & 0xFFF; rdp.sy0 = a & 0xFFF; rdp.sx1 = b >> 12 & 0xFFF; rdp.sy1 = b & 0xFFF; rdp.tight = -1; break;
	case 0x2E: rdp.primz = b >> 16; break;
	case 0x2F: rdp.hi = a & 0xFFFFFF; rdp.lo = b; rdp.dirty |= 1; break;
	case 0x30: load_tlut(n, a >> 12 & 0xFFF, a & 0xFFF, b >> 12 & 0xFFF); break;
	case 0x32: { Tile *t = &rdp.tile[n]; t->sl = a >> 12 & 0xFFF; t->tl = a & 0xFFF; t->sh = b >> 12 & 0xFFF; t->th = b & 0xFFF; rdp.dirty |= 2; break; }
	case 0x33: if (rdp_skips) break; load_block(n, a >> 12 & 0xFFF, a & 0xFFF, b >> 12 & 0xFFF, b & 0xFFF); break;
	case 0x34: if (rdp_skips) break; load_tile(n, a >> 12 & 0xFFF, a & 0xFFF, b >> 12 & 0xFFF, b & 0xFFF); break;
	case 0x35: { Tile *t = &rdp.tile[n]; t->fmt = a >> 21 & 7; t->siz = a >> 19 & 3; t->line = (a >> 9 & 511) << ((a >> 19 & 31) == 6);      /* brightness and colour lie apart there, here not */
		 t->tmem = a & 511; t->pal = b >> 20 & 15; t->ct = b >> 19 & 1; t->mt = b >> 18 & 1; t->maskt = b >> 14 & 15; t->sht = b >> 10 & 15; t->cs = b >> 9 & 1; t->ms = b >> 8 & 1; t->masks = b >> 4 & 15; t->shs = b & 15; rdp.dirty |= 2; break; }
	case 0x36: rdp_rect(b >> 12 & 0xFFF, b & 0xFFF, a >> 12 & 0xFFF, a & 0xFFF); break;
	case 0x37: rdp.fill = b; break;
	case 0x38: rdp.fog = b; rdp.dirty |= 1; break;
	case 0x39: rdp.blend = b; rdp.dirty |= 1; break;
	case 0x3A: rdp.minlod = a >> 8 & 31; rdp.lod = a; rdp.prim = b; rdp.dirty |= 1; break;
	case 0x3B: rdp.env = b; rdp.dirty |= 1; break;
	case 0x3C: rdp.comb[0] = a & 0xFFFFFF; rdp.comb[1] = b; rdp.dirty |= 1; break;
	case 0x3D: rdp.timg.fmt = a >> 21 & 7; rdp.timg.siz = a >> 19 & 3; rdp.timg.width = (a & 1023) + 1; rdp.timg.addr = b & 0xFFFFFF; if (rdp.timg.addr >= buf_lo && rdp.timg.addr < buf_hi) { if (is_screen()) buf_ask(rdp.timg.addr); missed(rdp.timg.addr); } break;       /* a small picture in memory is not made from what the PowerVR drew */
	case 0x3E: rdp.zimg = b & 0xFFFFFF; rdp_skips = 0; break;
	case 0x3F: rdp.cimg.fmt = a >> 21 & 7; rdp.cimg.siz = a >> 19 & 3; rdp.cimg.width = (a & 1023) + 1; rdp.cimg.addr = b & 0xFFFFFF; rdp.dirty |= 1; rdp_skips = 0; break;
	}
}
/* a triangle as its three corners: place in quarters of a point, colour, texture, 1/w; see race_corners() in rspknown.c */
static void corners(const u32 *c) {
	const int tile = c[0] >> 16 & 7, tex = !(c[0] >> 23 & 1), persp = tex && rdp.hi >> 19 & 1; stats.tris++; if (!is_screen()) return; if (rdp_late()) { rdp_none(); return; } stats.tris--;
	s32 most = 1; for (int i = 0; i < 3; i++) if ((s32)c[5 + i * 4] > most) most = c[5 + i * 4]; const float down = 1 / (float)most;
	Point p[8]; float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
	for (int i = 0; i < 3; i++) {
		const u32 *v = c + 2 + i * 4; Point *q = &p[i]; q->stamp = 0; q->z = 0; q->x = ((s32)v[0] >> 16) * .25f; q->y = (s16)v[0] * .25f; const u32 k = v[1];
		q->r = ((k >> 24) + .5f) * (1 / 255.f); q->g = ((k >> 16 & 255) + .5f) * (1 / 255.f); q->b = ((k >> 8 & 255) + .5f) * (1 / 255.f); q->a = q->fog = ((k & 255) + .5f) * (1 / 255.f);
		q->s = ((s32)v[2] >> 16) * (1 / 32.f); q->t = (s16)v[2] * (1 / 32.f); q->iw = (s32)v[3] * down; if (q->iw < 1 / 32768.f) q->iw = 1 / 32768.f;
		if (q->x < x0) x0 = q->x; if (q->x > x1) x1 = q->x; if (q->y < y0) y0 = q->y; if (q->y > y1) y1 = q->y;
	}
	const float ax = p[1].x - p[0].x, ay = p[1].y - p[0].y, bx = p[2].x - p[0].x, by = p[2].y - p[0].y, d = ax * by - bx * ay; const float o[4] = { rdp.sx0 * .25f, rdp.sx1 * .25f, rdp.sy0 * .25f, rdp.sy1 * .25f };
	if (fabsf(d) < 1e-3f || x0 >= o[1] || x1 <= o[0] || y0 >= o[3] || y1 <= o[2]) { things_(); stats.tris++; return; }
	const float e = 1 / d; int n = 3;
#define SLOPES(name, f) const float name##0 = p[0].f, name##a = p[1].f - name##0, name##b = p[2].f - name##0, name##x = (name##a * by - name##b * ay) * e, name##y = (name##b * ax - name##a * bx) * e
	SLOPES(w, iw);
	if (x0 < o[0] || x1 > o[1] || y0 < o[2] || y1 > o[3]) {      /* what the scissor leaves */
		float px[12], py[12]; for (int i = 0; i < 3; i++) px[i] = p[i].x, py[i] = p[i].y, p[i].s *= p[i].iw, p[i].t *= p[i].iw; const float ox = px[0], oy = py[0];
		if (x0 < o[0]) n = cut_side(px, py, n, o[0], 0); if (x1 > o[1]) n = cut_side(px, py, n, o[1], 1); if (y0 < o[2]) n = cut_side(py, px, n, o[2], 0); if (y1 > o[3]) n = cut_side(py, px, n, o[3], 1); if (n < 3 || n > 8) { stats.tris++; return; }
		SLOPES(r, r); SLOPES(g, g); SLOPES(b_, b); SLOPES(a_, a); SLOPES(s, s); SLOPES(t, t);
		for (int i = 0; i < n; i++) {
			const float x = px[i] - ox, y = py[i] - oy; float w = w0 + x * wx + y * wy; if (w < 1 / 32768.f) w = 1 / 32768.f; Point *q = &p[i]; q->stamp = 0; q->z = 0; q->x = px[i]; q->y = py[i]; q->iw = w;
			q->r = r0 + x * rx + y * ry; q->g = g0 + x * gx + y * gy; q->b = b_0 + x * b_x + y * b_y; q->a = q->fog = a_0 + x * a_x + y * a_y; q->s = (s0 + x * sx + y * sy) / w; q->t = (t0 + x * tx + y * ty) / w;
		}
	}
	if (!persp) for (int i = 0; i < n; i++) p[i].s *= p[i].iw * .5f, p[i].t *= p[i].iw * .5f, p[i].iw = 0;      /* as these programs do it: the nearest corner has 1/w = 1/2 */
	else if (!using_z() && (rdp_target(), !in_depth)) stacked = pile(p, n, wx, wy);
	for (int i = 2; i < n; i++) rdp_triangle(&p[0], &p[i - 1], &p[i], tile, tex, 1);
	stacked = 0;
}
int rdp_run(const u32 *w, int n) {
	static const u8 length[64] = { [8] = 8, [9] = 12, [10] = 24, [11] = 28, [12] = 24, [13] = 28, [14] = 40, [15] = 44, [0x24] = 4, [0x25] = 4 };
	int at = 0, sync = 0;
	while (at + 1 < n) {
		const u32 *c = w + at; int op = c[0] >> 24 & 63, k = length[op] ? length[op] : 2; if (op == 1 && c[1] == RDP_CORNERS) k = 40;
		if (at + k > n) break;
		if (op >= 8 && op < 16) edges(c, op); else if (k == 40) corners(c);
		else if (op == 0x24 || op == 0x25) rdp_texrect(c[1] >> 12 & 0xFFF, c[1] & 0xFFF, c[0] >> 12 & 0xFFF, c[0] & 0xFFF, c[1] >> 24 & 7, (s16)(c[2] >> 16), (s16)c[2], (s16)(c[3] >> 16), (s16)c[3], op == 0x25);
		else { rdp_command(c); if (op == 0x29) sync = 1; }
		at += k;
	}
	settle(); return sync ? -at : at;
}

/* ---- the vertical blank: shows what was drawn, or what the program has put into memory itself */
static u32 look_at(u32 from, u32 n, u32 but, int *other) {  /* a number for the picture, and whether there is something else than this colour */
	u32 h = 0, o = 0; const u32 *p = &RAM32(from & ~3u);
	for (u32 i = 0; i + 8 <= n >> 2; i += 8, p += 8) {
		__builtin_prefetch(p + 16);
		o |= (p[0] ^ but) | (p[1] ^ but) | (p[2] ^ but) | (p[3] ^ but) | (p[4] ^ but) | (p[5] ^ but) | (p[6] ^ but) | (p[7] ^ but);
		u32 a = p[0] ^ (p[1] << 5 | p[1] >> 27), b = p[2] ^ (p[3] << 5 | p[3] >> 27), c = p[4] ^ (p[5] << 5 | p[5] >> 27), d = p[6] ^ (p[7] << 5 | p[7] >> 27);
		h = (h ^ a ^ (b << 10 | b >> 22)) * 0x01000193u; h = (h ^ c ^ (d << 10 | d >> 22)) * 0x01000193u;
	}
	*other = o != 0;
	return h;
}
static int by_program;                          /* it does, see below */
static int picture_tex = -1; static u32 picture_sum; static int picture_w, picture_h;
static void picture(u32 at, int siz, int w, int h, int stride, u32 but, int over) {     /* memory as a texture; over: only what is not this colour */
	static u16 *buf; static u32 room, failed; int pw = up2(w), ph = up2(h); if (pw > 1024 || ph > 512) return;
	if (room < (u32)pw * ph * 2) {                  /* only as much as it needs: there are games that leave less than a megabyte. A try that fails is slow */
		if (failed && frame_no - failed < 300) return;
		free(buf); room = pw * ph * 2; buf = malloc(room); if (!buf) { room = 0; failed = frame_no | 1; return; }
	}
	for (int y = 0; y < h; y++) {
		u16 *o = buf + y * pw;
		if (siz == 2) {
			const u32 *s = &RAM32((at + y * stride * 2) & ~3u); u16 none = but;
			for (int x = 0; x + 1 < w; x += 2) { u32 v = *s++; u16 a = v >> 16, b = v; o[x] = (over && a == none ? 0 : 0x8000) | a >> 1; o[x + 1] = (over && b == none ? 0 : 0x8000) | b >> 1; }
		} else { const u32 *s = &RAM32((at + y * stride * 4) & ~3u); for (int x = 0; x < w; x++) { u32 v = *s++; o[x] = (over && v == but ? 0 : 0x8000) | v >> 27 << 10 | (v >> 19 & 31) << 5 | (v >> 11 & 31); } }
		for (int x = w; x < pw && x < w + 2; x++) o[x] = o[w - 1];
	}
	if (picture_tex < 0) { cache_old(cached); }
	int id = draw_texture(picture_tex, pw, ph, T_1555, buf);
	if (id < 0) { cache_old(TEXTURES); id = draw_texture(-1, pw, ph, T_1555, buf); }
	picture_tex = id; picture_w = pw; picture_h = ph;
	if (id < 0) return;
}
static void picture_quad(int w, int h, int cut) {
	if (picture_tex < 0) return;
	Look l; memset(&l, 0, sizeof l); l.tex = picture_tex; l.list = cut ? L_CUT : L_OPAQUE; l.src = B_ONE; l.depth = cut ? F_NEAR_OR_SAME : F_ALWAYS; l.write = 1; l.texalpha = cut; l.plain = 1; l.clamp_u = l.clamp_v = 1; l.smooth = !cut;
	draw_look(&l); quad(0, 0, 640, 480, order(), 0, 0, (float)w / picture_w, (float)h / picture_h, 0, 0xFFFFFFFF, 0);
}
/* only a few points (stars, snow): each one by itself, without a texture for all of the picture */
#define DOTS 400
static int dots(u32 at, int siz, int w, int h, int stride, u32 but) {
	static struct { s16 x, y; u32 c; } dot[DOTS + 1]; int n = 0; const u32 half = siz == 2 ? but & 0xFFFF : 0;
#define DOT(X, C) { if (n == DOTS) return 0; dot[n].x = X; dot[n].y = y; dot[n++].c = C; }
	for (int y = 0; y < h; y++) {
		if (siz == 2) {
			const u32 *s = &RAM32((at + y * stride * 2) & ~3u);
			for (int x = 0; x + 1 < w; x += 2) {
				while (x + 16 < w && !((s[0] ^ but) | (s[1] ^ but) | (s[2] ^ but) | (s[3] ^ but) | (s[4] ^ but) | (s[5] ^ but) | (s[6] ^ but) | (s[7] ^ but))) { s += 8; x += 16; __builtin_prefetch(s + 8); }
				u32 v = *s++; if (v == but) continue; if (v >> 16 != half) DOT(x, v >> 16) if ((v & 0xFFFF) != half) DOT(x + 1, v & 0xFFFF)
			}
		} else { const u32 *s = &RAM32((at + y * stride * 4) & ~3u); for (int x = 0; x < w; x++) { u32 v = *s++; if (v != but) DOT(x, v) } }
	}
	Look l; memset(&l, 0, sizeof l); l.tex = -1; l.src = B_ONE; l.depth = F_NEAR_OR_SAME; l.write = 1; draw_look(&l);
	const float px = 640.f / w, py = 480.f / h, z = order();
	for (int i = 0; i < n; i++) {
		u32 c = dot[i].c, x = dot[i].x, y = dot[i].y; if (siz == 2) { u32 r = c >> 11 & 31, g = c >> 6 & 31, b = c >> 1 & 31; c = (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2); } else c >>= 8;
		quad(x * px, y * py, (x + 1) * px, (y + 1) * py, z, 0, 0, 0, 0, 0, 0xFF000000 | c, 0);
	}
	return 1;
}
static int shot(int old, const struct Buf *b) {     /* the scene as a texture; the other textures can be made again, this cannot */
	int t = draw_shot(old); if (t >= 0) return t;
	if (b && recent >= 0) { draw_free(recent); recent = -1; t = draw_shot(-1); }
	if (t < 0) for (int i = 0; i < BUFS; i++) if (&buf[i] != b && buf[i].tex > 0 && frame_no - buf[i].wanted > 120) { draw_free(buf[i].tex - 1); buf[i].tex = 0; buf[i].taken = 0; }
	for (int k = 0; t < 0 && k < 8 && cached; k++) { cache_old(cached / 4 + 1); t = draw_shot(-1); }
	return t;
}
/* the scene is finished. Where the picture was filled first, points in memory that differ were drawn by the program itself: they lie on top */
static int tail(void) {
	if (scene.filled || skipping || seen_origin < scene.addr || seen_origin >= scene.addr + 4096) return 0;
	draw_show(0); depth_reset(); scene.complete = 0; decided = rdp_skips = 0; rdp.dirty = 3; return 1;
}
static void show(void) {
	if (wide_ones > 32) tight = frame_no + 120; wide_ones = 0;
	if (scene.things) {
		if (scene.filled && scene.span && !skipping) {
			int other = something(scene.addr, scene.span, scene.width * (scene.size == 4 ? 4 : 2), scene.fill);
			if (other && !dots(scene.addr, scene.size == 4 ? 3 : 2, rdp.width, rdp.height, scene.width, scene.fill)) {
				u32 sum = look_at(scene.addr, scene.span, scene.fill, &other);
				int siz = scene.size == 4 ? 3 : 2, stride = scene.width;
				if (sum != picture_sum || picture_tex < 0) { picture(scene.addr, siz, rdp.width, rdp.height, stride, siz == 3 ? scene.fill : scene.fill & 0xFFFF, 1); picture_sum = sum; }
				picture_quad(rdp.width, rdp.height, 1);
			}
		}
		struct Buf *b = buf_drawn(scene.addr, scene.wide, scene.size, xs, ys, scene.wide >= 512 ? 480 : 240); int known = 0; for (int i = 0; i < BUFS; i++) known += buf[i].shown;
		int now = (b->wanted && frame_no - b->wanted < 40) || (!b->shown && known > 1), aside = now && !b->shown;      /* what never was on the screen while others were is for something else */
		if (now && !skipping) { int t = shot(b->tex - 1, b);
			b->tex = t + 1; b->taken = b->drawn; b->sum = buf_sum(b); }
		else if (!skipping) { static int n; int copies = 0; for (int i = 0; i < BUFS; i++) copies |= buf[i].good; if (copies && !(n++ & 7)) recent = shot(recent, NULL); }
		if (aside) { draw_show(0); skipping = decided = rdp_skips = 0; frame_no++; } else {
		last_shown = frame_no; draw_show(!skipping); left_out = skipping ? left_out + 1 : 0; skipping = decided = rdp_skips = 0; stats.shown++; frame_no++; by_program = 0; depth_measure(); }
	}
	scene.things = scene.complete = scene.filled = 0; depth_reset(); rdp.dirty = 3;
}
static int drawn_at(u32 at) { for (int i = 0; i < 6; i++) if (drawn[i].at == at + 1) return i; return -1; }
void rdp_vi(void) {
	times++;
	int type = vi.r[VI_CONTROL] & 3, stride = vi.r[VI_WIDTH] & 0xFFF; u32 origin = vi.r[VI_ORIGIN] & 0xFFFFFF;
	int hs = vi.r[VI_HSTART] >> 16 & 1023, he = vi.r[VI_HSTART] & 1023, vs = vi.r[VI_VSTART] >> 16 & 1023, ve = vi.r[VI_VSTART] & 1023;
	/* some switch the picture off for a moment because they are done sooner than they expected: dark is what stays dark */
	static int hs_, he_, dark; if (type >= 2 && he > hs) hs_ = hs, he_ = he, dark = 0; else if (type >= 2 && he_ && ++dark < 4) hs = hs_, he = he_;
	float w = (he - hs) * (vi.r[VI_XSCALE] & 0xFFF) / 1024.f, h = ((ve - vs) >> 1) * (vi.r[VI_YSCALE] & 0xFFF) / 1024.f;
	if (type < 2 || he <= hs || ve <= vs || stride < 64) {      /* dark */
		if (seen_origin && !scene.dark) { Look l; memset(&l, 0, sizeof l); l.tex = -1; l.src = B_ONE; draw_show(0); draw_look(&l); depth_reset(); decided = 1; skipping = 0; /* only once: never left out */ quad(0, 0, 640, 480, 1, 0, 0, 0, 0, 0, 0xFF000000, 0); scene.filled = 0; show(); scene.dark = 1; }
		return;
	}
	scene.dark = 0;
	if (stride >= 1024 && h < 300) { stride >>= 1; h *= 2; }     /* every second line in turn */
	if (w < 160) w = 160; if (h < 100) h = 100; if (w > 640) w = 640; if (h > 480) h = 480;
	if (w > stride && stride >= 256) w = stride;
	if (h > 230 && h < 250) h = 240; if (h > 460) h = 480; if (w > 310 && w < 330) w = 320; if (w > 620) w = 640;
	if (rdp.width != w || rdp.height != h) { rdp.width = w; rdp.height = h; }
	int bytes = type == 3 ? 4 : 2, line = stride * bytes; u32 start = origin >= (u32)line ? origin : 0;
	u32 span = (u32)line * (u32)h; if (span > rdram_size) return;
	if (start + span > rdram_size) start = rdram_size - span;
	int mine = scene.addr && start + 2 * line >= scene.addr && start < scene.addr + span / 2, fresh = origin != seen_origin;
	seen_origin = origin; quiet++;
	for (int i = 0; i < BUFS; i++) if (buf[i].end && start + 4 * line >= buf[i].addr && start < buf[i].addr + 4 * line) buf[i].shown = 1;
	if (scene.things) {
		if (mine && (scene.complete || fresh)) {
			if (ndrawn < 60 && drawn_at(start) < 0) { int o, i = ndrawn++ % 6; drawn[i].at = start + 1; drawn[i].sum = look_at(start, span, 0, &o); }
			show(); vi_shown = scene.addr;
		}
		return;
	}
	/* nothing was drawn for a while: does the program draw by itself? */
	if (stats.shown && quiet < 4 && !by_program) return;
	static int put_off; if (by_program && draw_late() && ++put_off < 6) return; put_off = 0;     /* late all the time: now and then all the same */
	int k = drawn_at(start); if (k >= 0 && !by_program && (quiet & 15) != 10) return;      /* this takes a while */
	u32 but = 0; if (!by_program) for (int i = 0; i < 4; i++) if (full[i].n && full[i].f & 0xFFFEFFFE && start + 4 * line >= full[i].at && start < full[i].at + 4 * line) but = full[i].f;
	int other; u32 sum = look_at(start, span, but, &other);
	if (but && !other) return;                       /* only what the RDP filled it with, for a fade perhaps: what was drawn on that never comes here */
	if (sum == picture_sum && by_program) return;
	if (k >= 0) { if (!by_program && sum == drawn[k].sum) return; drawn[k].sum = sum; }
	picture(start, bytes == 4 ? 3 : 2, w, h, stride, 0, 0); picture_sum = sum; by_program = 1;
	decided = 1; skipping = 0;                       /* the same picture does not come again */
	depth_reset(); xs = ys = 1; picture_quad(w, h, 0); scene.filled = 0; show(); quiet = 99; by_program = 1;
}
