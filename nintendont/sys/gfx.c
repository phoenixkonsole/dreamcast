/* The display lists of Fast3D, F3DEX and F3DEX2, done natively: what the program of the signal processor would have
 * calculated goes straight to the drawing processor's functions in rdp.c. Unknown programs run on rsp.c.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <math.h>
#include "rdp.h"
#ifdef _arch_dreamcast
#include <dc/matrix.h>
#endif

enum { K_NONE, K_F3D, K_EX, K_EX2, K_LAND };                /* families of programs */
/* modes in the numbers of F3DEX2, which the others are brought to */
enum { G_Z = 1, G_SHADE = 4, G_FRONT = 0x200, G_BACK = 0x400, G_FOG = 0x10000, G_LIGHT = 0x20000, G_TEXGEN = 0x40000, G_LINEAR = 0x80000, G_SMOOTH = 0x200000 };
typedef struct { float x, y, z, w; Point p; u32 rgba; u32 out; } Vert;        /* out: bits of the sides where it lies outside */
enum { OUT_L = 1, OUT_R = 2, OUT_T = 4, OUT_B = 8, OUT_NEAR = 16, OUT_FAR = 32, OUT_WIDE = 64, OUT_EDGE = 128, OUT_NONE = 255 };       /* EDGE: only a part of the picture is open, and the corner may lie outside of it; NONE: there is no such corner */
typedef float Mat[4][4] __attribute__((aligned(32)));
static struct {
	int own, own_first, own_mat, own_at;            /* own: a program that has whole matrices, small corners and lists of triangles; how many corners it began with, which of its matrices, and whether corners are relative to the first */
	u32 seg[16]; int kind, no_near, first, rej, foggy, five, narrow, sprites; u32 status[4], half0; float om[6], obx, oby; int orm;       /* first: the oldest version; rej: one that throws triangles away instead of clipping them; foggy: one that always has fog; five: one that counts corners in fives */
	Mat model[32], proj, both; int depth, fresh, flat;       /* fresh: both is right; flat: w is always the same */
	float sx, sy, sz, tx, ty, tz;                   /* viewport, in points; depth 0..1 */
	u32 mode; int tex_on, tex_tile; float ts, tt;
	int lights, lit; struct Light { float r, g, b, x, y, z; } light[9]; float dir[9][3], look[2][3], look_m[2][3];
	float fm, fo;
	Vert v[128]; u32 half1, half2, sprite; float spr_x, spr_y; int spr_fx, spr_fy;
} g;
#define PHYS(a) ((g.seg[(a) >> 24 & 15] + ((a) & 0xFFFFFF)) & 0x7FFFFF)

static void ident(Mat m) { memset(m, 0, sizeof(Mat)); m[0][0] = m[1][1] = m[2][2] = m[3][3] = 1; }
void gfx_reset(void) { memset(&g, 0, sizeof g); ident(g.proj); ident(g.model[0]); g.sx = 160; g.sy = 120; g.sz = .5f; g.tx = 160; g.ty = 120; g.tz = .5f; g.look[0][0] = 1; g.look[1][1] = 1; g.ts = g.tt = 1 / 32.f; for (int i = 80; i < 128; i++) g.v[i].out = OUT_NONE; }
static void mat_read(Mat m, u32 a) {
	if (a + 64 > rdram_size) { ident(m); return; }
	const u32 *h = &RAM32(a & ~3u), *l = h + 8; float *o = m[0];
	for (int i = 0; i < 8; i++, o += 2) { o[0] = (s32)((h[i] & 0xFFFF0000) | l[i] >> 16) * (1 / 65536.f); o[1] = (s32)(h[i] << 16 | (l[i] & 0xFFFF)) * (1 / 65536.f); }
}
static void mat_mul(Mat o, Mat a, Mat b) {          /* a first, then b */
	Mat r;
	for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++) r[i][k] = a[i][0] * b[0][k] + a[i][1] * b[1][k] + a[i][2] * b[2][k] + a[i][3] * b[3][k];
	memcpy(o, r, sizeof r);
}
static void matrix(u32 a, int proj, int load, int push) {
	Mat m; mat_read(m, a);
	if (proj) { if (load) memcpy(g.proj, m, sizeof m); else mat_mul(g.proj, m, g.proj); }
	else {
		if (push && g.depth < 31) { memcpy(g.model[g.depth + 1], g.model[g.depth], sizeof m); g.depth++; }
		if (load) memcpy(g.model[g.depth], m, sizeof m); else mat_mul(g.model[g.depth], m, g.model[g.depth]);
	}
	g.fresh = g.lit = 0;
}
static void viewport(u32 a) {
	if (a + 16 > rdram_size) return;
	u32 s = RAM32(a), sz = RAM32(a + 4), t = RAM32(a + 8), tz = RAM32(a + 12);
	g.sx = (s16)(s >> 16) * .25f; g.sy = (s16)s * .25f; g.sz = (s16)(sz >> 16) / 1024.f; g.tx = (s16)(t >> 16) * .25f; g.ty = (s16)t * .25f; g.tz = (s16)(tz >> 16) / 1024.f; rdp.tight = -1;
}
static void light_read(int n, u32 a) {
	if (n < 0 || n > 8 || a + 12 > rdram_size) return;
	u32 c = RAM32(a), d = RAM32(a + 8); g.lit = 0;
	g.light[n].r = (c >> 24) / 255.f; g.light[n].g = (c >> 16 & 255) / 255.f; g.light[n].b = (c >> 8 & 255) / 255.f;
	g.light[n].x = (s8)(d >> 24); g.light[n].y = (s8)(d >> 16); g.light[n].z = (s8)(d >> 8);
}
static void look_read(int n, u32 a) { if (a + 12 > rdram_size) return; u32 d = RAM32(a + 8); g.look[n][0] = (s8)(d >> 24); g.look[n][1] = (s8)(d >> 16); g.look[n][2] = (s8)(d >> 8); if (!(d >> 8)) g.look[n][n] = 1; g.lit = 0; }
static void into_model(const float *v, float *o) {  /* a direction, turned back into the space of the model */
	Mat *m = &g.model[g.depth]; float l = 0;
	for (int i = 0; i < 3; i++) { o[i] = (*m)[i][0] * v[0] + (*m)[i][1] * v[1] + (*m)[i][2] * v[2]; l += o[i] * o[i]; }
	if (l > 0) { l = 1 / (sqrtf(l) * 127.f); o[0] *= l; o[1] *= l; o[2] *= l; }
}
static void light_up(void) {
	for (int i = 0; i < g.lights; i++) into_model(&g.light[i].x, g.dir[i]);
	into_model(g.look[0], g.look_m[0]); into_model(g.look[1], g.look_m[1]); g.lit = 1;
}

/* ---- corners */
static inline u8 outside(float x, float y, float z, float w) {
	u8 o = 0; if (x < -w) o = OUT_L; else if (x > w) o = OUT_R; if (y < -w) o |= OUT_B; else if (y > w) o |= OUT_T;
	if (z < -w || w < .001f) o |= OUT_NEAR; else if (z > w) o |= OUT_FAR;
	if (o || w < 0) { float far = w * 8; if (x < -far || x > far || y < -far || y > far) o |= OUT_WIDE; }
	return o;
}
static inline void place(Vert *v) {                 /* on the screen; only for what lies before the eye */
	float iw = 1 / v->w; v->p.x = g.tx + v->x * iw * g.sx; v->p.y = g.ty - v->y * iw * g.sy; v->p.z = g.tz + v->z * iw * g.sz; v->p.iw = g.flat ? 0 : iw;
}
static float open_[4];                              /* the part of the picture that triangles may touch: left, right, top, bottom */
static inline u32 edge(const Vert *v, u32 out) { const float *o = open_; const float x = v->p.x, y = v->p.y; return out & 15 || x < o[0] || x > o[1] || y < o[2] || y > o[3] ? OUT_EDGE : 0; }
static void open_up(void) {
	float w = rdp.cimg.width, h = rdp.height, *o = open_; int t = 0;
	o[0] = rdp.sx0 * .25f; o[1] = rdp.sx1 * .25f; o[2] = rdp.sy0 * .25f; o[3] = rdp.sy1 * .25f;
	if (g.narrow) {                                 /* cut at the edge of the window */
		float x = fabsf(g.sx), y = fabsf(g.sy); if (g.tx - x > o[0]) o[0] = g.tx - x; if (g.tx + x < o[1]) o[1] = g.tx + x; if (g.ty - y > o[2]) o[2] = g.ty - y; if (g.ty + y < o[3]) o[3] = g.ty + y;
	}
	if (o[0] > 12) t |= 64; if (o[1] < w - 12) t |= 128; if (o[2] > 12) t |= 256; if (o[3] < h - 12) t |= 512;       /* a small border may be painted over */
	rdp.tight = t; for (int i = 0; i < 80; i++) { g.v[i].out &= ~OUT_EDGE; if (t) g.v[i].out |= edge(&g.v[i], g.v[i].out); }
}
/* One step after the other for all corners, as each needs only few values: all of them have room in the registers. Read and written in the order of
 * the memory: the SH-4 has no address with an offset for floats */
#define ROW(k) (x * (*m)[0][k] + y * (*m)[1][k] + z * (*m)[2][k] + (*m)[3][k])
#define NEXT(o, n) o = (__typeof__(o))((char *)(o) + (n))
static __attribute__((noinline)) void turned(const u32 *s, int n, Vert *v) {
	const Mat *m = &g.both; float *o = &v->x;
#ifdef _arch_dreamcast
	mat_load((const matrix_t *)&g.both); (void)m;
#endif
	for (; n; n--, s += 4) {
		const u32 a = s[0]; float x = (s16)(a >> 16), y = (s16)a, z = (s16)(s[1] >> 16), w = 1; __builtin_prefetch(s + 8);
#ifdef _arch_dreamcast
		mat_trans_nodiv(x, y, z, w); *o++ = x; *o++ = y; *o++ = z; *o++ = w;
#else
		*o++ = ROW(0); *o++ = ROW(1); *o++ = ROW(2); *o++ = ROW(3); (void)w;
#endif
		NEXT(o, sizeof(Vert) - 16);
	}
}
static __attribute__((noinline)) void placed(int n, Vert *v) {      /* where they are on the screen, and on which sides they lie outside */
	const float tx = g.tx, sx = g.sx, ty = g.ty, sy = g.sy, tz = g.tz, sz = g.sz, near_ = .001f; float *o = &v->x; u32 *to = &v->out;
	for (int i = n; i; i--) {
		float x = *o++, y = *o++, z = *o++, w = *o++; u32 out = 0;
		if (__builtin_expect(fabsf(x) > w || fabsf(y) > w || fabsf(z) > w || w < near_, 0)) out = outside(x, y, z, w);
		*to = out; NEXT(to, sizeof(Vert)); if (w >= near_) { w = 1 / w; x *= w; x *= sx; x += tx; *o++ = x; y *= w; y *= sy; y = ty - y; *o++ = y; *o++ = w; z *= w; z *= sz; z += tz; *o++ = z; } else o += 4;
		NEXT(o, sizeof(Vert) - 32);
	}
	if (g.flat) for (int i = 0; i < n; i++) if (v[i].w >= .001f) v[i].p.iw = 0;
	if (g.no_near) for (int i = 0; i < n; i++) if (v[i].out && v[i].w >= .001f) v[i].out &= ~OUT_NEAR;
	if (rdp.tight) for (int i = 0; i < n; i++) v[i].out |= edge(&v[i], v[i].out);
}
static __attribute__((noinline)) void coloured(const u32 *s, int n, Vert *v) {
	const float ts = g.ts, tt = g.tt, part = 1 / 255.f; float *o = &v->p.s;
	for (; n; n--, s += 4) {
		const u32 st = s[2], c = s[3]; *o++ = (s16)(st >> 16) * ts; *o++ = (s16)st * tt; *o++ = (int)(c >> 24) * part; *o++ = (int)(c >> 16 & 255) * part; *o++ = (int)(c >> 8 & 255) * part;
		const float a = (int)(c & 255) * part; *o++ = a; *o++ = a; u32 *q = (u32 *)o; q[0] = 0; q[3] = c; NEXT(o, sizeof(Vert) - 28);
	}
}
static __attribute__((noinline)) void lighted(const u32 *s, int n, Vert *v) {
	const int lights = g.lights; float from[8 * 6 + 3], *f = from; const float ts = g.ts, tt = g.tt; float *o = &v->p.s;
	const struct Light *l = &g.light[lights]; *f++ = l->r; *f++ = l->g; *f++ = l->b;
	for (int i = 0; i < lights; i++) { l = &g.light[i]; const float *d = g.dir[i]; *f++ = d[0]; *f++ = d[1]; *f++ = d[2]; *f++ = l->r; *f++ = l->g; *f++ = l->b; }
	for (; n; n--, s += 4) {
		const u32 st = s[2], c = s[3]; const float nx = (s8)(c >> 24), ny = (s8)(c >> 16), nz = (s8)(c >> 8); const float *l = from; float r = *l++, gr = *l++, b = *l++;
		*o++ = (s16)(st >> 16) * ts; *o++ = (s16)st * tt;
		for (int i = lights; i > 0; i--) { float d = nx * *l++; d += ny * *l++; d += nz * *l++; if (d > 0) { r += d * *l++; gr += d * *l++; b += d * *l++; } else l += 3; }
		*o++ = r > 1 ? 1 : r; *o++ = gr > 1 ? 1 : gr; *o++ = b > 1 ? 1 : b;
		const float a = (int)(c & 255) * (1 / 255.f); *o++ = a; *o++ = a; u32 *q = (u32 *)o; q[0] = 0; q[3] = c; NEXT(o, sizeof(Vert) - 28);
	}
}
static void mirrored(int n, Vert *v) {              /* the place in the texture by the direction */
	for (; n--; v++) {
		const u32 c = v->rgba; const float nx = (s8)(c >> 24), ny = (s8)(c >> 16), nz = (s8)(c >> 8);
		float u = nx * g.look_m[0][0] + ny * g.look_m[0][1] + nz * g.look_m[0][2], w = nx * g.look_m[1][0] + ny * g.look_m[1][1] + nz * g.look_m[1][2];
		if (g.mode & G_LINEAR) { u = u < -1 ? -1 : u > 1 ? 1 : u; w = w < -1 ? -1 : w > 1 ? 1 : w; u = 1 - acosf(u) * .63661977f; w = 1 - acosf(w) * .63661977f; }
		v->p.s = (u + 1) * 16384.f * g.ts; v->p.t = (w + 1) * 16384.f * g.tt;
	}
}
static void fogged(int n, Vert *v) {
	const float fm = g.fm, fo = g.fo;
	for (; n--; v++) { float f = v->w > .001f ? v->z / v->w * fm + fo : 0; v->p.a = v->p.fog = f < 0 ? 0 : f > 1 ? 1 : f; }
}
static void corners(u32 a, int n, int to) {
	if (to < 0 || n <= 0 || to + n > 80 || a + n * 16 > rdram_size || rdp_late()) return;
	if (!g.fresh) { mat_mul(g.both, g.model[g.depth], g.proj); g.fresh = 1; g.flat = g.both[0][3] == 0 && g.both[1][3] == 0 && g.both[2][3] == 0; }
	if (rdp.tight < 0) open_up(); const u32 *s = &RAM32(a & ~3u); Vert *v = &g.v[to]; turned(s, n, v); placed(n, v);
	if (g.mode & G_LIGHT) { if (!g.lit) light_up(); lighted(s, n, v); if (g.mode & G_TEXGEN) mirrored(n, v); } else coloured(s, n, v);
	if (g.mode & G_FOG || g.foggy) fogged(n, v);
}
/* the program with matrices of its own: 10 bytes for a corner, no lights, and the place in the texture comes with the triangles */
static void own_corners(u32 at, int how) {
	int n = (how >> 3) + 1, to = how & 1 ? g.own_first : 0; at = (at & ~7u) + (how & 6); if (!(how & 1)) g.own_first = n;
	if (to + n > 80 || at + n * 10 > rdram_size || rdp_late()) return;
	const Mat *m = &g.model[g.own_mat]; const float part = 1 / 255.f; const int fog = g.mode & G_FOG; Vert *v = &g.v[to]; float bx = 0, by = 0, bz = 0, bw = 0;
	if (g.own_at) { const Vert *f = &g.v[0]; bx = f->x; by = f->y; bz = f->z; bw = f->w; }
	g.flat = !g.own_at && (*m)[0][3] == 0 && (*m)[1][3] == 0 && (*m)[2][3] == 0;
#ifdef _arch_dreamcast
	mat_load((const matrix_t *)m);
#endif
	for (; n--; v++, at += 10) {
		float x = (s16)RAM16(at), y = (s16)RAM16(at + 2), z = (s16)RAM16(at + 4), alpha; u32 c = RAM16(at + 6) << 16 | RAM16(at + 8);
#ifdef _arch_dreamcast
		{ float w = 1; mat_trans_nodiv(x, y, z, w); v->x = x + bx; v->y = y + by; v->z = z + bz; v->w = w + bw; }
#else
		v->x = ROW(0) + bx; v->y = ROW(1) + by; v->z = ROW(2) + bz; v->w = ROW(3) + bw;
#endif
		v->rgba = c; v->p.r = (int)(c >> 24) * part; v->p.g = (int)(c >> 16 & 255) * part; v->p.b = (int)(c >> 8 & 255) * part;
		v->out = outside(v->x, v->y, v->z, v->w); if (v->w >= .001f) place(v);
		if (fog) { float f = v->w > .001f ? v->z / v->w * g.fm + g.fo : 0; alpha = f < 0 ? 0 : f > 1 ? 1 : f; } else alpha = (int)(c & 255) * part;
		v->p.a = v->p.fog = alpha; v->p.stamp = 0;
	}
}
static void cut(const Vert *a, const Vert *b, float t, Vert *o) {
	const float *p = &a->p.x, *q = &b->p.x; float *r = &o->p.x; for (int i = 0; i < POINT_FLOATS; i++) r[i] = p[i] + (q[i] - p[i]) * t;
	o->p.stamp = 0;
	o->x = a->x + (b->x - a->x) * t; o->y = a->y + (b->y - a->y) * t; o->z = a->z + (b->z - a->z) * t; o->w = a->w + (b->w - a->w) * t;
}
static float side(const Vert *v, int n) {           /* inside is positive */
	switch (n) { case 0: return g.no_near ? v->w - .01f : v->z + v->w; case 1: return v->w - .01f; case 2: return v->x + v->w * 6; case 3: return v->w * 6 - v->x; case 4: return v->y + v->w * 6; case 5: return v->w * 6 - v->y;
		case 6: return g.sx * v->x + (g.tx - open_[0]) * v->w; case 7: return (open_[1] - g.tx) * v->w - g.sx * v->x;
		case 8: return (g.ty - open_[2]) * v->w - g.sy * v->y; default: return (open_[3] - g.ty) * v->w + g.sy * v->y; }
}
static int front_side(const Vert *a, const Vert *b, const Vert *c) {      /* 1: is not to be seen */
	if (!(g.mode & (G_FRONT | G_BACK))) return 0;
	float k = (b->p.x - a->p.x) * (c->p.y - a->p.y) - (c->p.x - a->p.x) * (b->p.y - a->p.y); if (g.sx < 0) k = -k; if (g.sy < 0 && g.kind != K_LAND) k = -k;
	return (g.mode & G_BACK && k >= 0) || (g.mode & G_FRONT && k <= 0 && !(g.rej && g.mode & G_BACK));       /* not every program knows "both" */
}
static void triangle_(int ia, int ib, int ic, int flat);
static inline void triangle(int a, int b, int c, int flat) { if (!rdp_skips) triangle_(a, b, c, flat); }
static void triangle_(int ia, int ib, int ic, int flat) {
	if ((ia | ib | ic) >= 80 || ia >= 80 || ib >= 80 || ic >= 80) return;
	const Vert *a = &g.v[ia], *b = &g.v[ib], *c = &g.v[ic]; if (rdp_late()) { rdp_none(); return; }
	if (a->out & b->out & c->out & 63) return;
	int shaded = !!(g.mode & G_SHADE), all = a->out | b->out | c->out; Vert t[3];
	if (shaded && !(g.mode & G_SMOOTH)) {
		const Vert *f = flat == 1 ? b : flat == 2 ? c : a; t[0] = *a; t[1] = *b; t[2] = *c; a = t; b = t + 1; c = t + 2;
		for (int i = 0; i < 3; i++) { t[i].p.r = f->p.r; t[i].p.g = f->p.g; t[i].p.b = f->p.b; t[i].p.stamp = 0; if (!(g.mode & G_FOG || g.foggy)) t[i].p.a = t[i].p.fog = f->p.a; }
	}
	int need = all & (OUT_NEAR | OUT_WIDE) ? 63 : 0;
	if (rdp.tight < 0) open_up();
	if (rdp.tight) {                                /* only a part of the picture is open, one player's for example */
		if (need) need |= rdp.tight;
		else {
			float l = open_[0], r = open_[1], u = open_[2], d = open_[3]; int at_[3]; const Vert *q[3] = { a, b, c };
			for (int i = 0; i < 3; i++) at_[i] = (q[i]->p.x < l) << 6 | (q[i]->p.x > r) << 7 | (q[i]->p.y < u) << 8 | (q[i]->p.y > d) << 9;
			if (at_[0] & at_[1] & at_[2] & rdp.tight) return;
			need = (at_[0] | at_[1] | at_[2]) & rdp.tight;
		}
	}
	if (!need) {
		if (front_side(a, b, c)) return;
		rdp_triangle(&a->p, &b->p, &c->p, g.tex_tile, g.tex_on, shaded); return;
	}
	Vert poly[2][16]; int n = 3, at = 0; poly[0][0] = *a; poly[0][1] = *b; poly[0][2] = *c;
	for (int s = 0; need >> s && n; s++) {
		if (!(need >> s & 1)) continue;
		Vert *p = poly[at], *o = poly[at ^ 1]; int k = 0;
		for (int i = 0; i < n; i++) {
			const Vert *u = &p[i], *w = &p[i + 1 < n ? i + 1 : 0]; float du = side(u, s), dw = side(w, s);
			if (du >= 0) o[k++] = *u; if ((du >= 0) != (dw >= 0) && k < 16) cut(u, w, du / (du - dw), &o[k++]); if (k >= 15) break;
		}
		n = k; at ^= 1;
	}
	if (n < 3) return;
	Vert *p = poly[at]; for (int i = 0; i < n; i++) place(&p[i]);
	if (front_side(&p[0], &p[1], &p[2])) return;
	for (int i = 2; i < n; i++) rdp_triangle(&p[0].p, &p[i - 1].p, &p[i].p, g.tex_tile, g.tex_on, shaded);
}

/* n words with a triangle each, step words apart. Most look the same: only the first one that is seen takes the long way */
static void triangles(const u32 *w, int n, int step) {
	if (rdp_late()) { rdp_none(); return; }
	const Point *v[RUN * 3], **o = v; const int shaded = !!(g.mode & G_SHADE), cull = g.mode & (G_FRONT | G_BACK); if (rdp.tight < 0) open_up();
	int same = shaded && !(g.mode & G_SMOOTH) ? -1 : rdp_same_look(g.tex_tile, g.tex_on, shaded);
	float turn = (g.sx < 0) != (g.sy < 0) ? -1 : 1; if (!(cull & G_BACK)) turn = -turn; const int none = cull == (G_FRONT | G_BACK) && !g.rej;
	for (; n; n--, w += step) {
		const u32 k = *w; int hard;
#define AT(k) ((Vert *)((char *)g.v + ((k) & 0xFE) * (sizeof(Vert) / 2)))
		Vert *a = AT(k >> 16), *b = AT(k >> 8), *c = AT(k); const u32 p = a->out, q = b->out, r = c->out;
		if (p & q & r & 63) continue;
		if (!(hard = (p | q | r) & (OUT_NEAR | OUT_WIDE))) {
			const float *f = &a->p.x; const float ax = *f++, ay = *f++, ai = *f; f = &b->p.x; float bx = *f++, by = *f++; const float bi = *f; f = &c->p.x; float cx = *f++, cy = *f++; const float ci = *f;
			bx -= ax; by -= ay; cx -= ax; cy -= ay;
			if (cull && ((bx * cy - cx * by) * turn >= 0 || none)) continue;
			if (same > 0 && !((p | q | r) & OUT_EDGE)) {
				const float most = rdp_same.most;
				if (!(ai > most || bi > most || ci > most || (same == 2 && (ai > 0 || bi > 0 || ci > 0)))) {
					if (!rdp_same.solid) { const u32 now = rdp_same.stamp; if (a->p.stamp != now) rdp_same_colour(&a->p); if (b->p.stamp != now) rdp_same_colour(&b->p); if (c->p.stamp != now) rdp_same_colour(&c->p); }
					*o++ = &a->p; *o++ = &b->p; *o++ = &c->p; if (o == v + RUN * 3) { rdp_same_draw(v, RUN); o = v; }
					continue;
				}
			}
		}
		if (o > v) { rdp_same_draw(v, (o - v) / 3); o = v; }
		triangle_(k >> 17 & 127, k >> 9 & 127, k >> 1 & 127, 0);
		if (same >= 0) same = rdp_same_look(g.tex_tile, g.tex_on, shaded);
	}
	if (o > v) rdp_same_draw(v, (o - v) / 3);
}
static void own_triangles(u32 at, int how) {
	int n = (how >> 4) + 1; g.tex_on = how & 1; if (rdp_skips || at + n * 16 > rdram_size) return; const u32 *t = &RAM32(at & ~3u);
	for (; n--; t += 4) {
		int k[3] = { t[0] >> 16 & 255, t[0] >> 8 & 255, t[0] & 255 }; if (k[0] >= 80 || k[1] >= 80 || k[2] >= 80) continue;
		if (t[0] & 0x40000000) g.mode &= ~G_BACK; else g.mode |= G_BACK;
		for (int i = 0; i < 3; i++) { Point *p = &g.v[k[i]].p; float s = (s16)(t[i + 1] >> 16) * (1 / 32.f), u = (s16)t[i + 1] * (1 / 32.f); if (p->s != s || p->t != u) { p->s = s; p->t = u; p->stamp = 0; } }
		triangle(k[0], k[1], k[2], 0);
	}
}

/* ---- the words that programs change */
static void moveword(int index, u32 off, u32 v) {
	if (g.own && index == 2) { g.own_at = v != 0; return; }
	if (g.own && index == 10) { g.own_mat = v >> 6 & 3; return; }
	switch (index) {
	case 0: {                                       /* a part of the matrix */
		if (!g.fresh) { mat_mul(g.both, g.model[g.depth], g.proj); g.fresh = 1; }
		float *m = g.both[0]; int i = off >> 1 & 30;
		for (int k = 0; k < 2; k++) { s32 x = (s32)floorf(m[(i & 15) + k] * 65536.f); u16 h = k ? v : v >> 16; x = i < 16 ? (s32)((u32)h << 16 | (x & 0xFFFF)) : (s32)((x & 0xFFFF0000) | h); m[(i & 15) + k] = x / 65536.f; }
		g.flat = g.both[0][3] == 0 && g.both[1][3] == 0 && g.both[2][3] == 0; break;
	}
	case 2: g.lights = g.kind == K_EX2 ? v / 24 : ((v - 0x80000000u) >> 5) - 1; if (g.lights < 0 || g.lights > 7) g.lights = g.lights < 0 ? 0 : 7; g.lit = 0; break;
	case 4: if (off == 4 && g.narrow != (v == 1)) { g.narrow = v == 1; rdp.tight = -1; } break;
	case 6: g.seg[off >> 2 & 15] = v & 0xFFFFFF; break;
	case 8: if (g.sprites) { g.status[off >> 2 & 3] = v; break; } if (off) break;                         /* one program has more there */
		g.fm = (s16)(v >> 16) / 255.f; g.fo = (s16)v / 255.f; break;
	case 10: { int n = g.kind == K_EX2 ? off / 24 : off / 32; if (n < 9 && !(off & 4)) { g.light[n].r = (v >> 24) / 255.f; g.light[n].g = (v >> 16 & 255) / 255.f; g.light[n].b = (v >> 8 & 255) / 255.f; } break; }
	}
}
static void modify(int n, int where, u32 v) {
	if (n < 0 || n >= 80) return; Vert *p = &g.v[n];
	switch (where) {
	case 0x10: p->p.r = (v >> 24) / 255.f; p->p.g = (v >> 16 & 255) / 255.f; p->p.b = (v >> 8 & 255) / 255.f; p->p.a = p->p.fog = (v & 255) / 255.f; p->p.stamp = 0; break;
	case 0x14: p->p.s = (s16)(v >> 16) / 32.f; p->p.t = (s16)v / 32.f; break;
	case 0x18: p->p.x = (s16)(v >> 16) * .25f; p->p.y = (s16)v * .25f; p->out &= ~(15 | OUT_EDGE); if (rdp.tight) p->out |= edge(p, p->out); break;
	case 0x1C: p->p.z = (v >> 16) / 1024.f; break;
	}
}
/* in a picture that is left out nothing is to be seen, and the corners are not known */
static int culled(int from, int to) { u8 o = 63; if (from < 0 || to >= 80) return 0; if (rdp_late()) return 1; for (; from <= to; from++) o &= g.v[from].out; return o != 0; }
static void texture(u32 a, u32 b, int on) { g.tex_on = on; g.tex_tile = a >> 8 & 7; g.ts = (b >> 16) * (1 / 65536.f / 32.f); g.tt = (b & 0xFFFF) * (1 / 65536.f / 32.f); }
static u32 old_mode(u32 v) { return (v & 0xF0005) | (v & 0x200 ? G_SMOOTH : 0) | (v & 0x1000 ? G_FRONT : 0) | (v & 0x2000 ? G_BACK : 0); }
static void other(int high, int shift, int len, u32 v) { u32 m = (len > 31 ? ~0u : (1u << len) - 1) << shift, *w = high ? &rdp.hi : &rdp.lo, n = (*w & ~m) | (v & m); if (high) n &= 0xFFFFFF; if (*w != n) { *w = n; rdp.dirty |= 1; } }

/* pictures without corners. The older program has the place on the screen in the structure, the later in commands */
static void sprite(u32 at, int whole, float x, float y) {
	if (at + 32 > rdram_size) return; const u32 *s = &RAM32(at & ~3u);
	float ds = g.spr_x, dt = g.spr_y; int fx = g.spr_fx, fy = g.spr_fy, os = (s16)(s[4] >> 16), ot = (s16)s[4];
	if (whole) { ds = (s[4] >> 16) / 1024.f; dt = (s[4] & 0xFFFF) / 1024.f; fx = s[5] >> 24; fy = s[5] >> 16 & 255; os = (s16)s[5]; ot = (s16)(s[6] >> 16); x = (s16)s[6] * .25f; y = (s16)(s[7] >> 16) * .25f; }
	rdp_image(PHYS(s[0]), s[1] ? PHYS(s[1]) : 0, s[2] >> 16, os, ot, s[2] & 0xFFFF, s[3] >> 16, s[3] >> 8 & 7, s[3] & 3, x, y, ds, dt, fx, fy, 0);
}
/* ---- the program for sprites (S2DEX). Its numbers: positions in quarters, texels in 32nds, scales in 1024ths */
#define HI(x) ((x) >> 16)
#define LO(x) ((x) & 0xFFFF)
static void obj_load(u32 at) {                      /* into the TMEM, if it is not there yet */
	if (at + 24 > rdram_size || rdp_skips) return; const u32 *t = &RAM32(at & ~3u); u32 *st = &g.status[LO(t[3]) >> 2 & 3];
	if ((*st & t[5]) == t[4]) return; *st = (*st & ~t[5]) | (t[4] & t[5]);
	u32 c[2], tmem = HI(t[2]), n = LO(t[2]), k = HI(t[3]);
#define DO(x, y) (c[0] = (x), c[1] = (y), rdp_command(c))
	switch (t[0] & 0xFF) {
	case 0x30: DO(0xFD100000, PHYS(t[1])); DO(0xF5000000 | (tmem & 511), 7 << 24); DO(0xF0000000, 7 << 24 | (n & 0x3FF) << 14); break;
	case 0x33: DO(0xFD100000, PHYS(t[1])); DO(0xF5100000 | (tmem & 511), 7 << 24); DO(0xF3000000, 7 << 24 | (((n + 1) * 4 - 1) & 0xFFF) << 12 | (k & 0xFFF)); break;
	case 0x34: DO(0xFD100000 | (n & 0x3FF), PHYS(t[1])); DO(0xF5100000 | (((n + 1) >> 2) & 511) << 9 | (tmem & 511), 7 << 24); DO(0xF4000000, 7 << 24 | (n << 2 & 0xFFF) << 12 | (k & 0xFFC)); break;
	}
}
static void obj_draw(u32 at, int how) {             /* how: 0 as it is, 1 moved and scaled, 2 the whole matrix */
	if (at + 24 > rdram_size || rdp_skips) return; const u32 *o = &RAM32(at & ~3u);
	float x = (s16)HI(o[0]) * .25f, y = (s16)HI(o[2]) * .25f, sx = LO(o[0]) / 1024.f, sy = LO(o[2]) / 1024.f, w = HI(o[1]) / 32.f, h = HI(o[3]) / 32.f; const float *m = g.om;
	int fmt = o[5] >> 24, siz = o[5] >> 16 & 3, pal = o[5] >> 8 & 15, flags = o[5] & 255, line = HI(o[4]), tmem = LO(o[4]), fx = flags & 1, fy = flags >> 4 & 1;
	if (sx <= 0 || sy <= 0) return;
	if (how == 1) { x = x / g.obx + m[4]; y = y / g.oby + m[5]; sx *= g.obx; sy *= g.oby; }
	else if (how == 2) {
		if (m[1] == 0 && m[2] == 0 && m[0] > 0 && m[3] > 0) { x = x * m[0] + m[4]; y = y * m[3] + m[5]; sx /= m[0]; sy /= m[3]; }
		else {
			Point p[4]; memset(p, 0, sizeof p); float r = x + w / sx, d = y + h / sy; rdp_piece(fmt, siz, pal, line, tmem, 1, w, h, -1000, -1000, 1, 1, 0, 0);       /* only for the tile */
			for (int i = 0; i < 4; i++) { float u = i & 1 ? r : x, v = i & 2 ? d : y; p[i].x = m[0] * u + m[1] * v + m[4]; p[i].y = m[2] * u + m[3] * v + m[5]; p[i].s = !(i & 1) == !fx ? 0 : w; p[i].t = !(i & 2) == !fy ? 0 : h; p[i].a = p[i].r = p[i].g = p[i].b = 1; }
			rdp.by_list = 0; rdp.dirty |= 1; rdp_triangle(&p[0], &p[1], &p[2], 0, 1, 0); rdp_triangle(&p[1], &p[3], &p[2], 0, 1, 0); rdp.by_list = 1; rdp.dirty |= 1; return;
		}
	}
	rdp_piece(fmt, siz, pal, line, tmem, !(g.orm & 1), w, h, x, y, sx, sy, fx, fy);
}
static void background(u32 at, int scaled) {        /* straight from memory, going round at its edges */
	if (at + 40 > rdram_size || rdp_skips) return; const u32 *b = &RAM32(at & ~3u);
	int ix = HI(b[0]) >> 5, iy = HI(b[2]) >> 5, iw = LO(b[0]) >> 2, ih = LO(b[2]) >> 2, fmt = LO(b[5]) >> 8, siz = LO(b[5]) & 3, pal = HI(b[6]) & 15, flip = LO(b[6]) & 1;
	float x = (s16)HI(b[1]) * .25f, y = (s16)HI(b[3]) * .25f, w = LO(b[1]) * .25f, h = LO(b[3]) * .25f, ds = scaled ? HI(b[7]) / 1024.f : 1, dt = scaled ? LO(b[7]) / 1024.f : 1; u32 image = PHYS(b[4]);
	if (iw <= 0 || ih <= 0 || ds <= 0 || dt <= 0) return; ix %= iw; iy %= ih;
	int tw = (int)(w * ds + .5f), th = (int)(h * dt + .5f), four = (rdp.hi >> 20 & 3) == 2 ? 4 : 1; if (tw > iw) tw = iw; if (th > ih) th = ih;
	for (int v = 0; v < th; ) {
		int sy = (iy + v) % ih, n = ih - sy < th - v ? ih - sy : th - v;
		for (int u = 0; u < tw; ) {
			int sx = (ix + u) % iw, k = iw - sx < tw - u ? iw - sx : tw - u;
			rdp_image(image, 0, iw & -(16 >> siz), sx, sy, k * four, n, fmt, siz, x + (flip ? tw - u - k : u) / ds, y + v / dt, ds * four, dt, flip, 0, pal); u += k;
		}
		v += n;
	}
}
static void obj_matrix(u32 at, int part) {
	if (at + (part ? 8 : 24) > rdram_size) return; const u32 *m = &RAM32(at & ~3u);
	if (!part) { for (int i = 0; i < 4; i++) g.om[i] = (s32)m[i] / 65536.f; m += 4; }
	g.om[4] = (s16)HI(m[0]) * .25f; g.om[5] = (s16)LO(m[0]) * .25f; g.obx = HI(m[1]) / 1024.f; g.oby = LO(m[1]) / 1024.f; if (g.obx <= 0) g.obx = 1; if (g.oby <= 0) g.oby = 1;
}
/* 1: it was one of its own commands, 2: and the list goes on at *to */
static int sprites(int two, u32 a, u32 b, u32 *to) {
	static const u8 one[16][2] = { { 1, 9 }, { 2, 10 }, { 3, 1 }, { 4, 2 }, { 5, 0xDC }, { 0xB0, 4 }, { 0xB1, 11 }, { 0xB2, 0xDA }, { 0xC1, 5 }, { 0xC2, 6 }, { 0xC3, 7 }, { 0xC4, 8 } };
	int op = a >> 24; u32 at = PHYS(b); if (!two) { int i = 0; while (i < 12 && one[i][0] != op) i++; if (i == 12) return 0; op = one[i][1]; }
	switch (op) {
	case 1: obj_draw(at, 0); return 1;
	case 2: obj_draw(at, 2); return 1;
	case 0xDA: obj_draw(at, 1); return 1;
	case 4: { u32 *st = &g.status[g.half0 >> 18 & 3]; if ((*st & b) == g.half1) return 1; *st = (*st & ~b) | (g.half1 & b); *to = PHYS((a & 0xFFFF) << 16 | (g.half0 & 0xFFFF)); return 2; }
	case 5: obj_load(at); return 1;
	case 6: obj_load(at); obj_draw(at + 24, 2); return 1;
	case 7: obj_load(at); obj_draw(at + 24, 0); return 1;
	case 8: obj_load(at); obj_draw(at + 24, 1); return 1;
	case 9: background(at, 1); return 1;
	case 10: background(at, 0); return 1;
	case 11: g.orm = b; return 1;
	case 0xDC: obj_matrix(at, LO(a) == 2); return 1;
	}
	return 0;
}


/* ---- one maker's program for landscapes. Lists are chains of blocks with 256 bytes of commands, which begin with the address of
 * the next one; many commands are followed by data. Corners have 8 bytes and only a place: colours come from a table and
 * places in the texture from the triangle. And there is a command for a tile of ground. */
static struct { u32 table[64]; float s, t; } land;
enum { BLOCK_END = 0x108 };
/* colour and texture for a corner. With fog its alpha is that of the corner */
static inline void dress(Vert *v, u32 c) {
	if (g.mode & G_FOG) c = (c & ~255u) | (v->rgba & 255);
	if (v->rgba == c) return;
	const float part = 1 / 255.f; v->rgba = c; v->p.r = (int)(c >> 24) * part; v->p.g = (int)(c >> 16 & 255) * part; v->p.b = (int)(c >> 8 & 255) * part; v->p.stamp = 0;
	if (!(g.mode & G_FOG)) v->p.a = v->p.fog = (int)(c & 255) * part;
}
static inline void at_texel(Vert *v, float s, float t) { v->p.s = s; v->p.t = t; }
static void land_corners(const s16 (*from)[3], int n) {      /* only the place; the colour is black until it gets one */
	const Mat *m = &g.both; Vert *v = g.v; const int fog = g.mode & G_FOG;
#ifdef _arch_dreamcast
	mat_load((const matrix_t *)&g.both); (void)m;
#endif
	for (; n--; v++, from++) {
		float x = (*from)[0], y = (*from)[1], z = (*from)[2], a = 0;
#ifdef _arch_dreamcast
		{ float w = 1; mat_trans_nodiv(x, y, z, w); v->x = x; v->y = y; v->z = z; v->w = w; }
#else
		v->x = ROW(0); v->y = ROW(1); v->z = ROW(2); v->w = ROW(3);
#endif
		v->out = outside(v->x, v->y, v->z, v->w); if (v->w >= .001f) place(v);
		if (fog) { float f = v->w > .001f ? v->z / v->w * g.fm + g.fo : 0; a = f < 0 ? 0 : f > 1 ? 1 : f; }
		v->rgba = (int)(a * 255.f); v->p.r = v->p.g = v->p.b = 0; v->p.a = v->p.fog = a; v->p.stamp = 0;
	}
}
static void land_triangles(const u32 *w, u32 a, u32 b, int four) {      /* w: which colours, then places in the texture */
	int k[4] = { (b >> 16 & 255) / 5, (b >> 8 & 255) / 5, (b & 255) / 5, (b >> 24) / 5 }; if (rdp_late()) { rdp_none(); return; }
	for (int i = 0; i < 3 + four; i++) {
		if (k[i] >= 80) return;
		Vert *v = &g.v[k[i]]; dress(v, land.table[w[0] >> (i == 3 ? 26 : 18 - i * 8) & 63]);
		if (a & 2) { u32 st = w[2 + i]; at_texel(v, (s16)(st >> 16) * land.s, (s16)st * land.t); }
	}
	triangle(k[0], k[1], k[2], 0); if (four) triangle(k[0], k[2], k[3], 0);
}
/* a flat rectangle on the ground with four heights */
static void land_flat(const u32 *w, u32 a, u32 b) {
	const int x = (s16)(w[6] >> 16), y = (s16)w[6] * 16, z = (s16)(w[7] >> 16), step = w[7] & 0xFFFF; const float uv = (s16)w[5] / 32.f;
	const s16 p[4][3] = { { x, y + (s32)(b >> 16), z }, { x + step, y + (s32)(b & 0xFFFF), z }, { x, y + (s32)(w[0] >> 16), z + step }, { x + step, y + (s32)(w[0] & 0xFFFF), z + step } };
	land_corners(p, 4); static const u8 from[4] = { 1, 2, 3, 4 };
	for (int i = 0; i < 4; i++) { dress(&g.v[i], w[from[i]]); at_texel(&g.v[i], i & 1 ? uv : 0, i & 2 ? 0 : uv); }
	int first = (g.v[1].p.z < g.v[2].p.z) ^ (a >> 8 & 1);
	if (first) triangle(0, 1, 3, 0); triangle(0, 3, 2, 0); if (!first) triangle(0, 1, 3, 0);
}
/* A tile of ground: heights and colours in memory, both sides with n points, and only each 2nd, 4th for one that is far away.
 * What lies between the points of the coarser one moves there slowly, and the edges fit to those of the neighbours */
static struct Spot { int h; s16 c[4]; } spot[5 * 5];
static inline void mix(struct Spot *o, const struct Spot *p, const struct Spot *q, int part, int own) {      /* part, own: of 65536; q has part, p the rest */
#define MIX(f) { int m = p->f + (((q->f - p->f) * part) >> 16); o->f = m + (((o->f - m) * own) >> 16); }
	MIX(h) for (int i = 0; i < 4; i++) MIX(c[i])
}
static void land_edge(int at, int step, int n, int other, int blend) {      /* other: the neighbour is coarser or finer */
	struct Spot *s = &spot[at];
	if (other) {
		for (int i = 1; i < n - 1; i += 2) mix(&s[i * step], &s[(i - 1) * step], &s[(i + 1) * step], 32768, 0);
		if (blend) for (int i = 1; i < n - 1; i++) if (i & 3 && (i | 3) < n) mix(&s[i * step], &s[(i & ~3) * step], &s[((i & ~3) + 4) * step], (i & 3) << 14, 65536 - blend);
	} else if (blend) for (int i = 1; i < n - 1; i += 2) mix(&s[i * step], &s[(i - 1) * step], &s[(i + 1) * step], 32768, 65536 - blend);
}
static void land_tile(const u32 *w, u32 a, u32 b) {
	const int all = a >> 16 & 255, far_ = a & 255, n = ((all - 1) >> far_) + 1; if (n < 2 || n > 5 || far_ > 4) return;
	const u32 high = w[0] & 0x7FFFFF, tint = w[1] & 0x7FFFFF; int coarse = a >> 12 & 15, row = ((all - 1) >> coarse) + 1; coarse -= far_;
	if (high + all * all > rdram_size || tint + row * row * 4 > rdram_size) return;
	const int mask = coarse > 0 ? (1 << coarse) - 1 : 0;
	for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
		struct Spot *s = &spot[j * n + i]; s->h = (s8)RAM8(high + (((j * all) + i) << far_)) << 4;
		int x = coarse >= 0 ? i >> coarse : i << -coarse, y = coarse >= 0 ? j >> coarse : j << -coarse; u32 at = tint + (y * row + x) * 4, c = RAM32(at & ~3u), d = c;
		if (i & mask || j & mask) { u32 to = at + (i & mask ? 4 : 0) + (j & mask ? row * 4 : 0); d = to + 4 <= rdram_size ? RAM32(to & ~3u) : c; }
		for (int k = 0; k < 4; k++) s->c[k] = ((c >> (24 - k * 8) & 255) + (d >> (24 - k * 8) & 255)) >> 1;
	}
	if (n > 2) {
		land_edge(0, 1, n, (b >> 8 & 255) != far_, w[4] & 0xFFFF);
		land_edge((n - 1) * n, 1, n, (b & 255) != far_, w[5] >> 16);
		land_edge(0, n, n, (b >> 24) != far_, w[3] & 0xFFFF);
		land_edge(n - 1, n, n, (b >> 16 & 255) != far_, w[4] >> 16);
		const int blend = w[3] >> 16;
		if (blend) for (int j = 1; j < n - 1; j++) for (int i = 1; i < n - 1; i++) { int d = (i & 1) + (j & 1 ? n : 0); struct Spot *s = &spot[j * n + i]; if (d) mix(s, s - d, s + d, 32768, 65536 - blend); }
	}
	const int x = (s16)(w[6] >> 16), y = (s16)w[6] * 16, z = (s16)(w[7] >> 16), step = w[7] & 0xFFFF; const float uv = (s16)w[5] / 32.f; s16 p[25][3]; int k = 0;
	for (int i = 0; i < n; i++) for (int j = 0; j < n; j++, k++) { p[k][0] = x + i * step; p[k][1] = y + spot[j * n + i].h; p[k][2] = z + j * step; }
	land_corners((const s16 (*)[3])p, k); k = 0; u8 out = 63; for (int i = 0; i < n * n; i++) out &= g.v[i].out; if (out) return;
	for (int i = 0; i < n; i++) for (int j = 0; j < n; j++, k++) { const s16 *c = spot[j * n + i].c; dress(&g.v[k], (u32)c[0] << 24 | c[1] << 16 | c[2] << 8 | c[3]); at_texel(&g.v[k], i * uv, (n - 1 - j) * uv); }
	/* from the back to the front */
	struct { float z; u8 a, b, c; } t[32 + 8], *e = t;
#define TRI(p_, q_, r_) { e->a = p_; e->b = q_; e->c = r_; e->z = g.v[e->a].p.z + g.v[e->b].p.z + g.v[e->c].p.z; if (a & 0x100) e->z = -e->z; e++; }
	for (int i = 0; i < n - 1; i++) for (int j = 0; j < n - 1; j++) { int o = i * n + j; TRI(o, o + n, o + n + 1) TRI(o, o + n + 1, o + 1) }
	const int l = n - 1;                            /* what could stay open where the points of the neighbour are others */
	for (int i = 0; i + 2 <= l; i += 2) {
		if ((b >> 8 & 255) != far_) TRI(i * n, (i + 2) * n, (i + 1) * n)
		if ((b & 255) != far_) TRI(i * n + l, (i + 1) * n + l, (i + 2) * n + l)
		if (b >> 24 != far_) TRI(i, i + 1, i + 2)
		if ((b >> 16 & 255) != far_) TRI(l * n + i, l * n + i + 2, l * n + i + 1)
	}
	u8 order[40]; int c = e - t;
	for (int i = 0; i < c; i++) { int q = i; for (; q && t[order[q - 1]].z < t[i].z; q--) order[q] = order[q - 1]; order[q] = i; }
	for (int i = 0; i < c; i++) triangle(t[order[i]].a, t[order[i]].b, t[order[i]].c, 0);
}
/* a picture that always faces the eye, at the place of a corner: w: colour of the fog, size, size in the texture */
static void land_picture(const u32 *w, u32 a, u32 b) {
	int k = (a >> 8 & 255) / 5; if (k >= 80 || rdp_late()) return; const Vert *v = &g.v[k]; if (v->out & (15 | OUT_NEAR) || v->w < .001f) return;
	float wide = (s16)(w[1] >> 16), high = (s16)w[1]; if (a & 1) { float t = wide; wide = high; high = t; }
	const float iw = 1 / v->w, ex = fabsf(wide * iw * g.sx * .5f * g.proj[0][0]), ey = fabsf(high * iw * g.sy * .5f * g.proj[1][1]);
	int x0 = (v->p.x - ex) * 4, y0 = (v->p.y - ey) * 4, x1 = (v->p.x + ex) * 4, y1 = (v->p.y + ey) * 4; if (x1 <= x0 || y1 <= y0 || x1 <= 0 || y1 <= 0) return;
	float tw = (s16)(w[2] >> 16), th = (s16)w[2], ds = tw * 16.f / (a & 1 ? ey : ex), dt = th * 16.f / (a & 1 ? ex : ey), s = a & 2 ? tw : 0, t = a & 4 ? th : 0; if (a & 2) ds = -ds; if (a & 4) dt = -dt;
	if (x0 < 0) { *(a & 1 ? &t : &s) -= x0 * (a & 1 ? dt : ds) * (1 / 128.f); x0 = 0; } if (y0 < 0) { *(a & 1 ? &s : &t) -= y0 * (a & 1 ? ds : dt) * (1 / 128.f); y0 = 0; }
	if (x1 > 4095) x1 = 4095; if (y1 > 4095) y1 = 4095; if (x1 <= x0 || y1 <= y0) return;
	u32 c[2] = { 0xEE000000, (u32)(int)(v->p.z * 32768.f) << 16 }; rdp_command(c); c[0] = 0xFA000000; c[1] = b; rdp_command(c);
	if (g.mode & G_FOG) { c[0] = 0xF8000000; c[1] = (w[0] & ~255u) | (v->rgba & 255); rdp_command(c); }
	rdp_texrect(x0, y0, x1, y1, g.tex_tile, (int)s - 16, (int)t - 16, (int)ds, (int)dt, a & 1);
}
static void land_mode(int high, u32 keep, u32 set) { u32 *w = high ? &rdp.hi : &rdp.lo, n = (*w & keep) | set; if (*w != n) { *w = n; rdp.dirty |= high ? 3 : 1; } }
static void land_list(u32 list) {
	const u32 *stack[24][2], *block = &RAM32(list & 0x7FFFF8), *w = block + 2, *end; int sp_ = 0, budget = 6000;      /* blocks */
	if ((list & 0x7FFFF8) + BLOCK_END + 48 > rdram_size) return; end = block + BLOCK_END / 4;
	/* Lists that only drew to one picture on the screen, the last eight times, as in gfx_list below: when it is left out, the rest of the list is, too */
	static struct Known { u32 at; u8 good, synced, tail; } known[16]; struct Known *const me = &known[(list >> 3 ^ list >> 9 ^ list >> 14) & 15]; if (me->at != list) me->at = list, me->good = 0;
	u32 screens = 0, synced = 0, images = 0, tail = 0, off = 0, last = 0;
#define BLOCK(at) { if (rdp_skips && me->good == 8 && images >= me->tail) goto left; const u32 to_ = (at) & 0x7FFFF8; if (to_ + BLOCK_END + 48 > rdram_size || !--budget) return; block = &RAM32(to_); w = block + 2; end = block + BLOCK_END / 4; }
	rdp.tight = -1; g.kind = K_LAND; rdp_list = 0; g.depth = 0; g.fresh = 1; g.tex_on = 0; g.mode = 0; g.no_near = g.five = g.narrow = 0; g.rej = 1; land_mode(1, 0, 0xEF000000); land_mode(0, 0, 0);
	for (;;) {                                      /* a block ends where it is said, so its end is only looked at there */
		const u32 a = w[0], b = w[1], op = a >> 24, to = b & 0x7FFFF8; w += 2;
		switch (op) {
		case 0x01: if (a & 0x10000) mat_read(g.proj, to); else { mat_read(g.model[0], to); mat_mul(g.both, g.model[0], g.proj); g.flat = g.both[0][3] == 0 && g.both[1][3] == 0 && g.both[2][3] == 0; } break;
		case 0x02: { u32 n = ((a & 0xFFFF) + 8) >> 3 << 3; if (n > sizeof land.table) n = sizeof land.table; if (to + n <= rdram_size) memcpy(land.table, &RAM32(to), n); break; }
		case 0x03: if ((a >> 16 & 255) == 0x80) { viewport((u32)((const u8 *)w - (const u8 *)rdram)); g.sy = -g.sy; } else { land.s = ((s16)(w[0] >> 16) + (w[2] >> 16) * (1 / 65536.f)) * (1 / 32.f); land.t = ((s16)w[0] + (w[2] & 0xFFFF) * (1 / 65536.f)) * (1 / 32.f); } w += 4; break;
		case 0x04: {
			int n = a >> 10 & 63; if (n > 64 || to + n * 8 > rdram_size || rdp_late()) break; s16 p[64][3]; const u32 *s = &RAM32(to);
			for (int i = 0; i < n; i++, s += 2) { p[i][0] = s[0] >> 16; p[i][1] = s[0]; p[i][2] = s[1] >> 16; }
			land_corners((const s16 (*)[3])p, n); break;
		}
		case 0x05: w += 8; if (rdp_late()) { rdp_none(); break; } if (a & 0x200) land_flat(w - 8, a, b); else land_tile(w - 8, a, b); break;
		case 0x06: if (sp_ >= 24) return; stack[sp_][0] = block; stack[sp_++][1] = w; BLOCK(to) continue;
		case 0x07: BLOCK(to) continue;
		case 0xB3: case 0xBE: land_mode(op == 0xBE, w[0], b); w += 2; break;
		case 0xB4: case 0xBF: land_triangles(w, a, b, op == 0xB4); w += a & 2 ? 6 : 2; break;
		case 0xB5: w = end; break;
		case 0xB6: g.mode &= ~old_mode(b); break;
		case 0xB7: g.mode |= old_mode(b); break;
		case 0xB8: if (!sp_) { if (screens == 1 && !off && tail < 255 && me->tail == tail && me->synced == synced) me->good += me->good < 8; else me->good = 0; me->synced = synced; me->tail = tail < 255 ? tail : 255; return; } block = stack[--sp_][0]; w = stack[sp_][1]; end = block + BLOCK_END / 4; continue;
		case 0xB9: case 0xBA: other(op == 0xBA, a >> 8 & 255, a & 255, b); break;
		case 0xBB: g.tex_on = a & 1; g.tex_tile = a >> 8 & 7; break;
		case 0xBC: if ((a & 255) == 8) g.fm = (s32)b * (1 / 65536.f); else if ((a & 255) == 10) g.fo = (s32)b * (1 / 65536.f); break;
		case 0xBD: land_picture(w, a, b); w += 4; break;
		case 0xE4: case 0xE5: rdp_texrect(b >> 12 & 0xFFF, b & 0xFFF, a >> 12 & 0xFFF, a & 0xFFF, b >> 24 & 7, (s16)(w[0] >> 16), (s16)w[0], (s16)(w[1] >> 16), (s16)w[1], op == 0xE5); w += 2; break;
		case 0x00: case 0xE6: case 0xE7: case 0xE8: break;
		case 0xE9: rdp_command(w - 2); ev_in(EV_DP, 4000); synced = 1; break;
		case 0xFD: case 0xFE: case 0xFF: { u32 c[2] = { a, b & 0x7FFFFF }; if (op == 0xFF) { images++; if (rdp_screen(c)) { if (!screens || c[1] != last) screens++; last = c[1]; if (off) tail = images; off = 0; } else if (c[1] != rdp.zimg) off = 1; } rdp_command(c); break; }
		default: if (op >= 0xC0) rdp_command(w - 2);
		}
		if (w >= end) { if (w > end) return; BLOCK(block[0]) }
	}
left:
	if (me->synced && !synced) { u32 sync[2] = { 0xE9000000, 0 }; rdp_command(sync); ev_in(EV_DP, 4000); }
}

int gfx_kind(u32 ucode, u32 data, u32 size) {       /* what the program says about itself */
	(void)ucode; (void)size; char s[80]; int k = K_NONE; g.no_near = g.first = g.rej = g.foggy = g.sprites = g.own = 0;
	if (data + 256 < rdram_size) { const u32 *d = &RAM32(data & ~3u); if (d[24] == 0x0FFAF006 && d[25] == 0x7FFF0000 && d[0x36] == 0x150414F0 && d[0x37] == 0x14D415B4) return K_LAND; }
	for (u32 i = 0; i < 2048 && data + i + 80 < rdram_size; i++) if (RAM8(data + i) == 'R' && RAM8(data + i + 1) == 'S' && RAM8(data + i + 2) == 'P') {
		int n = 0; for (; n < 79; n++) { char c = RAM8(data + i + n); if (c < 32) break; s[n] = c; } s[n] = 0;
		if (!strncmp(s, "RSP SW Version", 14)) k = K_F3D;
		else if (strstr(s, "F3D")) k = strstr(s, " 2.") || strstr(s, "F3DZEX") ? K_EX2 : K_EX;
		else if (strstr(s, "S2DEX")) { k = strstr(s, " 2.") ? K_EX2 : K_EX; g.sprites = 1; memset(g.status, 0, sizeof g.status); g.om[0] = g.om[3] = g.obx = g.oby = 1; g.om[1] = g.om[2] = g.om[4] = g.om[5] = 0; g.orm = 0; }
		if (strstr(s, ".NoN")) g.no_near = 1;
		g.rej = strstr(s, ".Rej") != NULL; g.foggy = strstr(s, "F3DFLX") != NULL;
		return k;
	}
	/* early ones do not say their name, but the constants at the beginning are the same */
	if (data + 56 < rdram_size) { const u32 *d = &RAM32(data & ~3u); if (!d[0] && ((d[1] >> 24) == 0x0F || d[1] == 0x0EE71080) && d[10] == 0x0FFAF006 && d[11] == 0x7FFF0000 && d[12] == 1 && d[13] == 0x0002FFFF) { g.first = d[1] == 0x0F5F1080; g.own = d[1] == 0x0EE71080; return K_F3D; } }
	return k;
}
/* Some programs start a list before it is finished: it ends with a jump to itself until the processor has written the rest */
static struct { int on, sp, kind; u32 screens, synced, images, tail, off; u32 list, pc, stack[24], ends[25]; } hold;
static void gfx_list(u32 list, u32 ucode, int kind);
static void modes_new(void) { if ((rdp.hi & 0xFFFFFF) != 0x080CFF || rdp.lo) { rdp.hi = 0xEF080CFF; rdp.lo = 0; rdp.dirty |= 3; } }       /* what every program begins with */
static int gfx_task_(u32 list, int kind) { rdp.by_list = kind == K_LAND ? 2 : 1; if (kind == K_LAND) land_list(list); else gfx_list(list, 0, kind); rdp.by_list = 0; rdp_settle(); return !hold.on; }
int gfx_task(u32 list, u32 ucode, int kind) { (void)ucode; hold.on = 0; return gfx_task_(list, kind); }
int gfx_held(void) { return hold.on; }
int gfx_goes_on(void) {
	u32 a = RAM32(hold.pc), to = PHYS(RAM32(hold.pc + 4)); if (a >> 24 == (hold.kind == K_EX2 ? 0xDE : 0x06) && to == hold.pc) return 0;
	hold.on = 2; return gfx_task_(hold.list, hold.kind);
}
static void gfx_list(u32 list, u32 ucode, int kind) {
	(void)ucode; u32 stack[24], ends[25], pc = list & 0x7FFFFF; ends[0] = ~0u;      /* ends: some lists have a length instead of an end */ int sp_ = 0, budget = 400000; const int first = kind; g.kind = kind; rdp_list = list;
	const int goes_on = hold.on; if (hold.on) { memcpy(stack, hold.stack, sizeof stack); memcpy(ends, hold.ends, sizeof ends); pc = hold.pc; sp_ = hold.sp; hold.on = 0; }
	else { g.five = g.narrow = 0; rdp.tight = -1; g.depth = 0; g.fresh = g.lit = 0; g.tex_on = 0; g.mode = 0; g.sprite = 0; g.own_mat = g.own_at = 0; modes_new(); }
	/* lists that only drew to one picture on the screen, the last eight times: by their address. Some programs need two for a picture, and only the second says that it is ready.
	 * Others draw small pictures into the memory first (tail: the choice of a picture that ends this): then what comes behind it */
	static struct { u32 at; u8 good, synced, waits, deep, tail; } known[16]; __typeof__(&known[0]) me = &known[(list >> 3 ^ list >> 9 ^ list >> 14) & 15]; if (me->at != list) { me->at = list; me->good = me->waits = me->deep = 0; }
	u32 screens = 0, synced = 0, images = 0, tail = 0, off = 0; if (goes_on) { screens = hold.screens; synced = hold.synced; images = hold.images; tail = hold.tail; off = hold.off; }
#define WAIT if (PHYS(b) == pc - 8 && a & 0x10000) { me->waits = 1; me->deep |= sp_ != 0; hold.on = 1; hold.screens = screens; hold.synced = synced; hold.images = images; hold.tail = tail; hold.off = off; hold.sp = sp_; hold.kind = kind; hold.list = list; hold.pc = pc - 8; memcpy(hold.stack, stack, sizeof stack); memcpy(hold.ends, ends, sizeof ends); return; }
#define END_LIST do { if (screens == 1 && !off && tail < 255 && me->tail == tail && me->synced == synced && !me->deep) me->good += me->good < 8; else me->good = 0; me->synced = synced; me->tail = tail < 255 ? tail : 255; return; } while (0)
	/* triangles come many in a row: the next one is taken at once */
#define RUN_OF(OP, FROM, ONE) do { const u32 *from_ = w, end_ = ends[sp_]; while (pc != end_ && pc + 8 <= rdram_size && w[2] >> 24 == (OP)) w += 2, pc += 8; int n_ = ((w - from_) >> 1) + 1; if (!rdp_skips) triangles(from_ + (FROM), (ONE) ? n_ : n_ * 2, (ONE) ? 2 : 1); } while (0)
#define NEXT_IS(OP) (!g.sprites && pc != end_ && pc + 8 <= rdram_size && (a = w[2]) >> 24 == (OP) && (w += 2, b = w[1], pc += 8, 1))
	/* what the program has nothing to do with is taken in a row, too: many of these come before any triangle. 1: for the drawing processor, 2: modes, 3: nothing to do */
	static const u8 plain[3][256] = { { 0 }, { [0xE6] = 3, 3, 3, [0xF0] = 1, [0xF2] = 1, 1, 1, 1, [0xF8] = 1, 1, 1, 1, 1 }, { [0xE2] = 2, 2, [0xE6] = 3, 3, 3, [0xF0] = 1, [0xF2] = 1, 1, 1, 1, [0xF8] = 1, 1, 1, 1, 1 } }; const u8 *what;
#define WHAT (what = plain[g.sprites || g.own ? 0 : kind == K_EX2 ? 2 : 1])
	WHAT;
	while (budget-- > 0) {
		if (rdp_skips && me->good == 8 && images >= me->tail) {           /* it is left out: the rest of the list, too */
			if (me->waits && !g.own) {              /* but not before the program has written its end */
				if (sp_) { pc = stack[0]; sp_ = 0; }
				for (; budget > 0; budget--) {
					if (pc + 8 > rdram_size) return;
					const u32 a = RAM32(pc), b = RAM32(pc + 4), op = a >> 24; pc += 8;
					if (op == (kind == K_EX2 ? 0xDFu : 0xB8u)) break;
					if (op == (kind == K_EX2 ? 0xDEu : 0x06u) && a & 0x10000) { WAIT pc = PHYS(b); }
				}
			}
			if (me->synced && !synced) { u32 sync[2] = { 0xE9000000, 0 }; rdp_command(sync); ev_in(EV_DP, 4000); }
			return;
		}
#ifdef HIST
		static int most; if (400000 - budget > most) { most = 400000 - budget; if (!(most % 20000)) say("long list: %d at %08x, first %08x", most, pc, list); }
#endif
		if (pc == ends[sp_]) goto end;
		if (pc + 8 > rdram_size) return;
		const u32 *w = &RAM32(pc & ~3u); u32 a = w[0], b, op = a >> 24; pc += 8;
		if (what[op]) {
			for (const u32 end = ends[sp_], size = rdram_size; ; ) {
				const int k = what[op]; if (k == 1) rdp_command(w); else if (k == 2) { const int n = (a & 255) + 1; other(op & 1, 32 - (a >> 8 & 255) - n, n, w[1]); }
				if (pc == end || pc + 8 > size) break; w += 2; a = w[0]; op = a >> 24; if (!what[op]) break; pc += 8;
			}
			continue;
		}
		b = w[1];
		if (g.sprites) {
			if (op == 0xE4 && pc + 8 <= rdram_size && w[2] >> 24 == (kind == K_EX2 ? 0x04 : 0xB0)) { g.half0 = a; g.half1 = b; continue; }
			u32 to; int r = sprites(kind == K_EX2, a, b, &to); if (r == 2) { if (sp_ < 24 && !(a & 0x10000)) stack[sp_++] = pc; pc = to; ends[sp_] = ~0u; } if (r) continue;
		}
		if (op >= 0xE4 && !(kind == K_EX2 && op == 0xF1)) {
			switch (op) {
			case 0xE4: case 0xE5: {
				u32 c, d; if (pc + 16 > rdram_size) return;
				u32 next = w[2] >> 24; if ((next == 0xB3 && w[4] >> 24 != 0xB2) || next == 0xF1) c = g.half1, d = w[3], pc += 8;      /* the first half stays as it was the last time. The oldest call the two B3 and B2 */
				else c = g.half1 = w[3], d = w[5], pc += 16;
				rdp_texrect(b >> 12 & 0xFFF, b & 0xFFF, a >> 12 & 0xFFF, a & 0xFFF, b >> 24 & 7, (s16)(c >> 16), (s16)c, (s16)(d >> 16), (s16)d, op == 0xE5);
				break;
			}
			case 0xE6: case 0xE7: case 0xE8: break;
			case 0xE9: rdp_command(w); ev_in(EV_DP, 4000); synced = 1; break;
			case 0xFD: case 0xFE: case 0xFF: { u32 c[2] = { a, PHYS(b) }; if (op == 0xFF) { static u32 last; images++; if (rdp_screen(c)) { if (!screens || c[1] != last) screens++; last = c[1]; if (off) tail = images; off = 0; } else if (c[1] != rdp.zimg) off = 1; } rdp_command(c); if (rdp_again && !me->waits) { u32 by = rdp_again; rdp_restart(); if (by != list) gfx_list(by, 0, first); gfx_list(list, 0, first); return; } break; }
			default: rdp_command(w);
			}
			continue;
		}
		if (g.own) switch (op) {
		case 0x01: g.own_mat = a >> 22 & 3; mat_read(g.model[g.own_mat], PHYS(b)); continue;
		case 0x04: own_corners(PHYS(b), a >> 16 & 255); continue;
		case 0x05: own_triangles(PHYS(b), a >> 16 & 255); continue;
		case 0x07: if (sp_ < 24) { stack[sp_++] = pc; pc = PHYS(b); ends[sp_] = pc + (a >> 16 & 255) * 8; } continue;
		case 0xBB: texture(a, b, a & 1); continue;
		case 0xBD: case 0xBE: case 0xBF: continue;
		}
		if (kind == K_EX2) switch (op) {
		case 0x01: { int n = a >> 12 & 255; corners(PHYS(b), n, (int)(a >> 1 & 127) - n); break; }
		case 0x02: modify((a & 0xFFFF) >> 1, a >> 16 & 255, b); break;
		case 0x03: if (culled((a & 0xFFFF) >> 1, (b & 0xFFFF) >> 1)) goto end; break;
		case 0x04: { int n = (a & 0xFFF) >> 1; if (n < 80 && (g.v[n].w <= 0 || g.v[n].p.z * 1023.f <= (float)(b >> 16) + 1)) pc = PHYS(g.half1); break; }
		case 0x05: RUN_OF(0x05, 0, 1); break;
		case 0x06: case 0x07: RUN_OF(op, 0, 0); break;
		case 0xD7: texture(a, b, (a & 0xFE) != 0); break;
		case 0xD8: g.depth -= b >> 6; if (g.depth < 0) g.depth = 0; g.fresh = g.lit = 0; break;
		case 0xD9: g.mode = (g.mode & a & 0xFFFFFF) | b; break;
		case 0xDA: { int p = (a & 255) ^ 1; matrix(PHYS(b), p & 4, p & 2, p & 1); break; }
		case 0xDB: moveword(a >> 16 & 255, a & 0xFFFF, b); break;
		case 0xDC: {
			int i = a & 255, off = a >> 5 & 0x7F8;
			if (i == 8) viewport(PHYS(b)); else if (i == 10) { if (off < 48) look_read(off / 24, PHYS(b)); else light_read(off / 24 - 2, PHYS(b)); }
			else if (i == 14) { mat_read(g.both, PHYS(b)); g.fresh = 1; g.flat = g.both[0][3] == 0 && g.both[1][3] == 0 && g.both[2][3] == 0; }
			break;
		}
		case 0xDD: { int k = gfx_kind(PHYS(b), PHYS(g.half1), 0); if (k) g.kind = kind = k; WHAT; g.fm = g.fo = 0; modes_new(); break; }
		case 0xD5: if (sp_ < 24) { stack[sp_++] = pc; pc = PHYS(b); ends[sp_] = pc + (a & 0xFFFF) * 8; } break;        /* so many commands from there */
		case 0xDE: WAIT; if (!(a & 0x10000) && sp_ < 24) stack[sp_++] = pc; pc = PHYS(b); ends[sp_] = ~0u; break;
		case 0xDF: goto end;
		case 0xE1: g.half1 = b; break;
		case 0xE2: case 0xE3: { int n = (a & 255) + 1; other(op == 0xE3, 32 - (a >> 8 & 255) - n, n, b); break; }
		case 0xF1: g.half2 = b; break;
		}
		else switch (op) {
		case 0x01: { int p = a >> 16 & 255; matrix(PHYS(b), p & 1, p & 2, p & 4); break; }
		case 0x03: {
			int i = a >> 16 & 255; u32 at = PHYS(b);
			if (i == 0x80) viewport(at); else if (i == 0x82) look_read(1, at); else if (i == 0x84) look_read(0, at);
			else if (i >= 0x86 && i <= 0x94) light_read((i - 0x86) / 2, at);
			else if (i == 0x9E) { mat_read(g.both, at); g.fresh = 1; g.flat = g.both[0][3] == 0 && g.both[1][3] == 0 && g.both[2][3] == 0; }       /* the whole matrix comes in four pieces, this is the first */
			break;
		}
		case 0x04: if ((g.five = kind == K_F3D && (a & 15) == 15)) corners(PHYS(b), a >> 9 & 127, (a >> 16 & 255) / 5); else if (kind == K_F3D) corners(PHYS(b), (a >> 20 & 15) + 1, a >> 16 & 15); else corners(PHYS(b), a >> 10 & 63, a >> 17 & 127); break;
		case 0x06: WAIT; if (!(a & 0x10000) && sp_ < 24) stack[sp_++] = pc; pc = PHYS(b); ends[sp_] = ~0u; break;
		case 0x09: g.sprite = PHYS(b); if ((a & 0xFFFF) >= 32) { sprite(g.sprite, 1, 0, 0); g.sprite = 0; } break;
		case 0xAF: { int k = gfx_kind(PHYS(b), PHYS(g.half1), 0); if (k) g.kind = kind = k; WHAT; g.fm = g.fo = 0; modes_new(); break; }
		case 0xB0: { int n = (a & 0xFFF) >> 1; if (n < 80 && (g.v[n].w <= 0 || g.v[n].p.z * 1023.f <= (float)(b >> 16) + 1)) pc = PHYS(g.half1); break; }
		case 0xB1: if (kind == K_EX) RUN_OF(0xB1, 0, 0);
			else if (g.five) { triangle((a >> 16 & 255) / 5, (a >> 8 & 255) / 5, (a & 255) / 5, 0); triangle((b >> 16 & 255) / 5, (b >> 8 & 255) / 5, (b & 255) / 5, 0); }
			else for (u32 v = b, c = a & 0xFFFF; v; v >>= 8, c >>= 4) if (v & 255) triangle(v & 15, v >> 4 & 15, c & 15, 0);       /* one maker's: four triangles */
			break;
		case 0xB2: if (kind == K_EX) modify((a & 0xFFFF) >> 1, a >> 16 & 255, b); else g.half2 = b; break;
		case 0xB3: g.half2 = b; break;
		case 0xB4: g.half1 = b; break;
		case 0xB5: if (kind == K_EX) { int p = b >> 25 & 127, q = b >> 17 & 127, r = b >> 9 & 127, s = b >> 1 & 127; triangle(p, q, r, 0); triangle(p, r, s, 0); }
			else if (g.five) { int p = (b >> 24) / 5, q = (b >> 16 & 255) / 5, r = (b >> 8 & 255) / 5, s = (b & 255) / 5; triangle(p, q, r, 0); triangle(p, r, s, 0); } break;
		case 0xB6: g.mode &= ~old_mode(b); break;
		case 0xB7: g.mode |= old_mode(b); break;
		case 0xB8: goto end;
		case 0xB9: case 0xBA: other(op == 0xBA, a >> 8 & 255, a & 255, b); break;
		case 0xBB: texture(a, b, (a & 255) != 0); break;
		case 0xBC: {
			int i = a & 255; u32 off = a >> 8 & 0xFFFF; if (g.first) { i = (off & 255) + 2; off = a & 255; }
			if (i == 12) modify(off / 40, off % 40, b); else moveword(i, off, b);
			break;
		}
		case 0xBD: if (g.sprite) { sprite(g.sprite, 0, (s16)(b >> 16) * .25f, (s16)b * .25f); g.sprite = 0; break; } if (g.depth) g.depth--; g.fresh = g.lit = 0; break;
		case 0xBE: if (g.sprite) { g.spr_x = (b >> 16) / 1024.f; g.spr_y = (b & 0xFFFF) / 1024.f; g.spr_fx = a >> 8 & 255; g.spr_fy = a & 255; break; } { int from, to; if (kind == K_F3D) { from = (a & 0xFFFFFF) / 40; to = b / 40 - 1; } else { from = (a & 0xFFFF) >> 1; to = (b & 0xFFFF) >> 1; } if (culled(from, to)) goto end; break; }
		case 0xBF: if (g.five) triangle((b >> 16 & 255) / 5, (b >> 8 & 255) / 5, (b & 255) / 5, b >> 24 & 3); else {
			if (kind != K_F3D) RUN_OF(0xBF, 1, 1); else { const u32 end_ = ends[sp_]; do triangle((b >> 16 & 255) / 10, (b >> 8 & 255) / 10, (b & 255) / 10, b >> 24 & 3); while (NEXT_IS(0xBF)); } }
			break;
		}
		continue;
	end:
		if (!sp_) END_LIST;
		pc = stack[--sp_];
	}
}
