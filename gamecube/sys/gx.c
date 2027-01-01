/* The graphics chip: reads the commands of the program and makes polygons for the PowerVR out of them.
 *
 * Corners are read attribute by attribute: all positions of a strip, then all colours, and so on; so nothing is decided for a single
 * corner. Transformation, viewport and projection are one matrix, which the SH-4 multiplies in hardware.
 *
 * The colour formulas of the chip have up to 16 steps; the PowerVR can do texture * colour + second colour. Instead of looking for known
 * settings the formula is calculated for all extremes of its inputs. If it is linear in each of them, both colours of a corner follow from
 * that and the result is exact. Otherwise the texture is converted with the formula. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <math.h>
#include <string.h>
#include "gx.h"
u32 fifo[FIFO_SIZE / 4 + 16] __attribute__((aligned(32))); u32 fifo_state[2], gx_picture, gx_xfb[4];
static u32 bp[256], cp[256], xr[0x60]; static float xf[0x680]; static u32 bp_mask = 0xFFFFFF;
static u32 tev_reg[4][2], tev_k[4][2]; static u32 tlut_at[1024];
#define XFU(i) (((u32 *)xf)[i])
static float fl(u32 v) { float f; memcpy(&f, &v, 4); return f; }
static int dirty = 1;                               /* settings have changed since the last polygons */
enum { D_LOOK = 1, D_MATRIX = 2, D_CORNER = 4 };
static float show_sx = 1, show_sy = 1, show_x, show_y; static u32 clear_argb = 0xFF000000; static int clear_next = 1;

/* ---- bytes of a stream in memory */
typedef struct { const u8 *m; u32 a; } At;
static inline u32 g8(const u8 *m, u32 a) { return m[a ^ 3]; }
static inline u32 g16(const u8 *m, u32 a) { return a & 1 ? g8(m, a) << 8 | g8(m, a + 1) : *(const u16 *)(m + (a ^ 2)); }
static inline u32 g32(const u8 *m, u32 a) { if (!(a & 3)) return *(const u32 *)(m + a); int s = (a & 3) * 8; const u32 *w = (const u32 *)(m + (a & ~3u)); return w[0] << s | w[1] >> (32 - s); }

/* ---- the layout of a corner */
enum { A_PM, A_TM0, A_POS = 9, A_NRM, A_C0, A_C1, A_T0, ATTRS = A_T0 + 8 };
typedef struct { u8 how, off, size, count, format; s8 shift; } Attr;       /* how: 0 none, 1 in the stream, 2, 3 index with 8, 16 bits */
static struct { Attr a[ATTRS]; int size, n3; u32 lo, hi, va, vb, vc; } lay[8];
static const u8 fsize[8] = { 1, 1, 2, 2, 4, 4, 4, 4 }, csize[8] = { 2, 3, 4, 2, 3, 4, 4, 4 };
static void layout(int v) {
	u32 lo = cp[0x50], hi = cp[0x60], a = cp[0x70 + v], b = cp[0x80 + v], c = cp[0x90 + v]; typeof(&lay[0]) l = &lay[v];
	if (l->size && l->lo == lo && l->hi == hi && l->va == a && l->vb == b && l->vc == c) return;
	l->lo = lo; l->hi = hi; l->va = a; l->vb = b; l->vc = c; memset(l->a, 0, sizeof l->a); int off = 0;
	for (int i = 0; i < 9; i++) if (lo >> i & 1) { l->a[i] = (Attr){ 1, off, 1 }; off++; }
#define PUT(k, h, n, f, s, sz) do { int h_ = h; if (h_) { l->a[k] = (Attr){ h_, off, (sz), n, f, s }; off += h_ == 1 ? (sz) : h_ - 1; } } while (0)
	{ int n = a & 1 ? 3 : 2, f = a >> 1 & 7; PUT(A_POS, lo >> 9 & 3, n, f, a >> 4 & 31, n * fsize[f]); }
	{ int n = a >> 9 & 1 ? 9 : 3, f = a >> 10 & 7, h = lo >> 11 & 3; l->n3 = 0; if (h > 1 && n == 9 && a >> 31) { PUT(A_NRM, h, 3, f, 0, 3 * fsize[f]); off += (h - 1) * 2; } else PUT(A_NRM, h, n, f, 0, n * fsize[f]); }
	for (int i = 0; i < 2; i++) { int f = a >> (14 + i * 4) & 7; PUT(A_C0 + i, lo >> (13 + i * 2) & 3, 0, f, 0, csize[f]); }
	static const struct { u8 w, cnt, sw, s; } t[8] = { { 0, 21, 0, 25 }, { 1, 0, 1, 4 }, { 1, 9, 1, 13 }, { 1, 18, 1, 22 }, { 1, 27, 2, 0 }, { 2, 5, 2, 9 }, { 2, 14, 2, 18 }, { 2, 23, 2, 27 } };
	const u32 w[3] = { a, b, c };
	for (int i = 0; i < 8; i++) { int n = w[t[i].w] >> t[i].cnt & 1 ? 2 : 1, f = w[t[i].w] >> (t[i].cnt + 1) & 7; PUT(A_T0 + i, hi >> (i * 2) & 3, n, f, w[t[i].sw] >> t[i].s & 31, n * fsize[f]); }
	l->size = off ? off : -1;
}

/* ---- corners: read into columns */
#define MOST 252                                    /* can be divided by 2, 3 and 4 */
static float pos[MOST + 4][4], nrm[MOST + 4][4], tc[2][MOST + 4][2], eye[MOST + 4][4]; static u32 col[2][MOST + 4]; static u8 pmi[MOST + 4];
typedef struct { float x, y, z, w; } Clip; static Clip clip[MOST + 4];
static inline const u8 *where(const Attr *t, const u8 *m, u32 a, u32 base, u32 stride, u32 *at) {
	if (t->how == 1) { *at = a; return m; }
	u32 i = t->how == 2 ? g8(m, a) : g16(m, a); *at = PHYS(base + i * stride); if (*at >= RAM_SIZE - 64) *at = 0; return ram;
}
static void numbers(const Attr *t, int k, const u8 *m, u32 a, int size, int n, float *to, int step, int want) {
	u32 base = cp[0xA0 + k], stride = cp[0xB0 + k] & 255; int c = t->count > want ? want : t->count; float s = 1.f / (1u << t->shift); a += t->off;
	if (k == 1) s = t->format == 1 ? 1 / 64.f : 1 / 16384.f;
	for (; n; n--, a += size, to += step) {
		u32 p; const u8 *q = where(t, m, a, base, stride, &p);
		switch (t->format) {
		case 0: for (int i = 0; i < c; i++) to[i] = (float)(int)g8(q, p + i) * s; break;
		case 1: for (int i = 0; i < c; i++) to[i] = (float)(s8)g8(q, p + i) * s; break;
		case 2: for (int i = 0; i < c; i++) to[i] = (float)(int)g16(q, p + i * 2) * s; break;
		case 3: for (int i = 0; i < c; i++) to[i] = (float)(s16)g16(q, p + i * 2) * s; break;
		default:
			if (!(p & 3)) { const float *f = (const float *)(q + p); to[0] = f[0]; if (c > 1) to[1] = f[1]; if (c > 2) to[2] = f[2]; }
			else for (int i = 0; i < c; i++) to[i] = fl(g32(q, p + i * 4));
		}
		for (int i = c; i < want; i++) to[i] = 0;
	}
}
static void colours(const Attr *t, int k, const u8 *m, u32 a, int size, int n, u32 *to) {      /* ARGB */
	u32 base = cp[0xA0 + k], stride = cp[0xB0 + k] & 255; a += t->off;
	for (; n; n--, a += size) {
		u32 p, v; const u8 *q = where(t, m, a, base, stride, &p);
		switch (t->format) {
		case 0: v = g16(q, p); *to++ = 0xFF000000 | (v >> 11) * 0x21 >> 2 << 16 | (v >> 5 & 63) * 0x41 >> 4 << 8 | (v & 31) * 0x21 >> 2; break;
		case 1: case 2: v = g32(q, p); *to++ = v >> 8 | 0xFF000000; break;
		case 3: v = g16(q, p); *to++ = (v & 15) * 0x11000000 | (v >> 12) * 0x110000 | (v >> 8 & 15) * 0x1100 | (v >> 4 & 15) * 0x11; break;
		case 4: v = g8(q, p) << 16 | g8(q, p + 1) << 8 | g8(q, p + 2); *to++ = (v & 63) * 0x41 >> 4 << 24 | (v >> 18) * 0x41 >> 4 << 16 | (v >> 12 & 63) * 0x41 >> 4 << 8 | (v >> 6 & 63) * 0x41 >> 4; break;
		default: v = g32(q, p); *to++ = v << 24 | v >> 8;
		}
	}
}

/* ---- matrices: m is four columns, so that result = x * m[0] + y * m[1] + z * m[2] + m[3] */
typedef struct { float c[4][4]; } Mat __attribute__((aligned(8)));
#if defined __SH4__ && !defined __linux__
static inline void mat_use(const Mat *m) {
	const Mat *p = m; __asm__ volatile("fschg\n\tfmov @%0+,xd0\n\tfmov @%0+,xd2\n\tfmov @%0+,xd4\n\tfmov @%0+,xd6\n\tfmov @%0+,xd8\n\tfmov @%0+,xd10\n\tfmov @%0+,xd12\n\tfmov @%0+,xd14\n\tfschg" : "+r"(p) : : "memory");
}
static inline void mat_do(float x, float y, float z, float w, float *to) {
	register float a __asm__("fr0") = x, b __asm__("fr1") = y, c __asm__("fr2") = z, d __asm__("fr3") = w;
	__asm__("ftrv xmtrx,fv0" : "+f"(a), "+f"(b), "+f"(c), "+f"(d)); to[0] = a; to[1] = b; to[2] = c; to[3] = d;
}
static inline float over(float v) { return 1 / v; }
static inline float root(float v) { __asm__("fsrra %0" : "+f"(v)); return v; }         /* 1 / sqrt */
#else
static Mat used; static void mat_use(const Mat *m) { used = *m; }
static void mat_do(float x, float y, float z, float w, float *to) { for (int i = 0; i < 4; i++) to[i] = x * used.c[0][i] + y * used.c[1][i] + z * used.c[2][i] + w * used.c[3][i]; }
static float over(float v) { return 1 / v; } static float root(float v) { return 1 / sqrtf(v); }
#endif
static Mat full;                                    /* from the program's coordinates to the screen, for the current matrix */
static Mat proj; static int ortho; static float near_a = -1, near_b = -1;       /* depth of the last perspective: -a - b / w */
static void projection(void) {                      /* with the viewport: x and y come out times w, in points; z is the distance from the near plane */
	float *p = &xf[0]; (void)p; float P[6]; for (int i = 0; i < 6; i++) P[i] = fl(xr[0x20 + i]); ortho = xr[0x26] & 1;
	float sx = fl(xr[0x1A]), sy = fl(xr[0x1B]), ox = fl(xr[0x1D]) - 342 - show_x - (float)((int)(bp[0x59] & 0x3FF) * 2 - 342), oy = fl(xr[0x1E]) - 342 - show_y - (float)((int)(bp[0x59] >> 10 & 0x3FF) * 2 - 342);
	sx *= show_sx; ox *= show_sx; sy *= show_sy; oy *= show_sy; memset(&proj, 0, sizeof proj);
	if (ortho) {
		proj.c[0][0] = P[0] * sx; proj.c[3][0] = P[1] * sx + ox; proj.c[1][1] = P[2] * sy; proj.c[3][1] = P[3] * sy + oy; proj.c[2][2] = P[4]; proj.c[3][2] = P[5] + 1; proj.c[3][3] = 1;
	} else {
		proj.c[0][0] = P[0] * sx; proj.c[2][0] = P[1] * sx - ox; proj.c[1][1] = P[2] * sy; proj.c[2][1] = P[3] * sy - oy; proj.c[2][2] = P[4] - 1; proj.c[3][2] = P[5]; proj.c[2][3] = -1;
		near_a = P[4]; near_b = P[5];
	}
}
static void matrix(int row, Mat *m) {               /* three rows of four in the chip */
	const float *r = xf + (row & 63) * 4;
	for (int c = 0; c < 4; c++) { float x = r[c], y = r[4 + c], z = r[8 + c], w = c == 3; for (int i = 0; i < 4; i++) m->c[c][i] = x * proj.c[0][i] + y * proj.c[1][i] + z * proj.c[2][i] + w * proj.c[3][i]; }
}
static void transform(int n, int many) {
	int now = -1; if (!many) mat_use(&full);
	for (int i = 0; i < n; i++) {
		if (many && pmi[i] != now) { static Mat m; now = pmi[i]; matrix(now, &m); mat_use(&m); }
		mat_do(pos[i][0], pos[i][1], pos[i][2], 1, &clip[i].x);
	}
}
static void to_eye(int n, int many) {
	for (int i = 0; i < n; i++) { const float *r = xf + ((many ? pmi[i] : cp[0x30] & 63) & 63) * 4, *p = pos[i]; for (int k = 0; k < 3; k++, r += 4) eye[i][k] = r[0] * p[0] + r[1] * p[1] + r[2] * p[2] + r[3]; }
}
static void normals(int n, int many) {
	for (int i = 0; i < n; i++) {
		const float *r = xf + 0x400 + ((many ? pmi[i] : cp[0x30] & 63) & 31) * 3; float x = nrm[i][0], y = nrm[i][1], z = nrm[i][2];
		float a = r[0] * x + r[1] * y + r[2] * z, b = r[3] * x + r[4] * y + r[5] * z, c = r[6] * x + r[7] * y + r[8] * z, l = a * a + b * b + c * c;
		if (l > 0) { l = root(l); a *= l; b *= l; c *= l; } nrm[i][0] = a; nrm[i][1] = b; nrm[i][2] = c;
	}
}

/* ---- light */
static u32 rgba_argb(u32 v) { return v >> 8 | v << 24; }
static void light_sum(int n, u32 ctl, float (*sum)[4], int alpha) {       /* adds what the lights give */
	u32 set = (ctl >> 2 & 15) | (ctl >> 11 & 15) << 4; int diff = ctl >> 7 & 3, attn = ctl >> 9 & 1, spot = ctl >> 10 & 1;
	for (int l = 0; l < 8; l++) if (set >> l & 1) {
		const float *L = xf + 0x600 + l * 16; u32 c = XFU(0x603 + l * 16); float r = c >> 24, g = c >> 16 & 255, b = c >> 8 & 255, al = c & 255;
		for (int i = 0; i < n; i++) {
			float dx = L[10] - eye[i][0], dy = L[11] - eye[i][1], dz = L[12] - eye[i][2], d2 = dx * dx + dy * dy + dz * dz, k = 1;
			if (attn && !spot) {
				float nl = nrm[i][0] * L[10] + nrm[i][1] * L[11] + nrm[i][2] * L[12], h = nl > 0 ? nrm[i][0] * L[13] + nrm[i][1] * L[14] + nrm[i][2] * L[15] : 0; if (h < 0) h = 0;
				float a = L[4] + L[5] * h + L[6] * h * h, d = L[7] + L[8] * h + L[9] * h * h; k = d != 0 ? a * over(d) : 0; if (k < 0) k = 0; if (diff) k *= 1;
				if (diff) { float q = nl * root(L[10] * L[10] + L[11] * L[11] + L[12] * L[12] + 1e-20f); if (diff == 2 && q < 0) q = 0; k *= q; }
			} else {
				float q = root(d2 + 1e-20f); dx *= q; dy *= q; dz *= q;
				if (attn) { float cs = dx * L[13] + dy * L[14] + dz * L[15], dist = d2 * q, a, d = L[7] + L[8] * dist + L[9] * d2; if (cs < 0) cs = 0; a = L[4] + L[5] * cs + L[6] * cs * cs; if (a < 0) a = 0; k = d != 0 ? a * over(d) : 0; }
				if (diff) { float q2 = nrm[i][0] * dx + nrm[i][1] * dy + nrm[i][2] * dz; if (diff == 2 && q2 < 0) q2 = 0; k *= q2; }
			}
			if (alpha) sum[i][3] += al * k; else { sum[i][0] += r * k; sum[i][1] += g * k; sum[i][2] += b * k; }
		}
	}
}
static inline u32 byte(float v) { int i = (int)v; return i < 0 ? 0 : i > 255 ? 255 : i; }
static float sums[MOST + 4][4];
static void channel(int c, int n, u32 *v) {         /* v: the colours of the corners; comes back with what the channel makes of them */
	u32 cc = xr[0x0E + c], ca = xr[0x10 + c], mat = rgba_argb(xr[0x0C + c]), amb = rgba_argb(xr[0x0A + c]);
	if (!(cc & 2) && !(ca & 2)) {
		u32 keep = (cc & 1 ? 0xFFFFFF : 0) | (ca & 1 ? 0xFF000000 : 0); if (keep == ~0u) return;
		for (int i = 0; i < n; i++) v[i] = (v[i] & keep) | (mat & ~keep); return;
	}
	for (int i = 0; i < n; i++) { u32 a = cc & 64 ? v[i] : amb; sums[i][0] = a >> 16 & 255; sums[i][1] = a >> 8 & 255; sums[i][2] = a & 255; sums[i][3] = (ca & 64 ? v[i] : amb) >> 24; }
	if (cc & 2) light_sum(n, cc, sums, 0); if (ca & 2) light_sum(n, ca, sums, 1);
	for (int i = 0; i < n; i++) {
		u32 m = cc & 1 ? v[i] : mat, a = (ca & 1 ? v[i] : mat) >> 24; float *s = sums[i];
#define TIMES(x, y) (byte(x) * ((y) + ((y) >> 7)) >> 8)
		u32 r = m >> 16 & 255, g = m >> 8 & 255, b = m & 255; if (cc & 2) r = TIMES(s[0], r), g = TIMES(s[1], g), b = TIMES(s[2], b); if (ca & 2) a = TIMES(s[3], a);
		v[i] = a << 24 | r << 16 | g << 8 | b;
	}
}

/* ---- places in textures */
static int identity(const float *r) { return r[0] == 1 && r[1] == 0 && r[2] == 0 && r[3] == 0 && r[4] == 0 && r[5] == 1 && r[6] == 0 && r[7] == 0; }
static void places(int g, int k, int n, const Attr *t, const u8 *m, u32 a, int size) {       /* generator g into column k */
	u32 how = xr[0x40 + g]; int row = how >> 7 & 31, kind = how >> 4 & 7, three = how >> 1 & 1;
	float (*to)[2] = tc[k]; int mi = (g < 4 ? cp[0x30] >> (6 + g * 6) : cp[0x40] >> ((g - 4) * 6)) & 63; const float *r = xf + mi * 4;
	if (kind >= 2) { u32 *c = col[kind - 2]; for (int i = 0; i < n; i++) { to[i][0] = (c[i] >> 16 & 255) / 255.f; to[i][1] = (c[i] >> 8 & 255) / 255.f; } return; }
	if (kind == 1) { memset(to, 0, n * sizeof *to); return; }
	static float in[MOST + 4][4]; int from = row >= 5 ? A_T0 + row - 5 : 0;
	if (row >= 5) {
		if (from >= ATTRS || !t[from].how) { memset(to, 0, n * sizeof *to); return; }
		if (identity(r) && !three && !(xr[0x12] & 1)) { numbers(&t[from], from - A_POS, m, a, size, n, &to[0][0], 2, 2); return; }
		numbers(&t[from], from - A_POS, m, a, size, n, &in[0][0], 4, 2); for (int i = 0; i < n; i++) in[i][2] = 1;
	} else { const float (*s)[4] = (const float (*)[4])(row == 1 ? nrm : pos); memcpy(in, s, n * sizeof *in); if (row == 1) for (int i = 0; i < n; i++) (void)0; }
	u32 post = xr[0x50 + g]; const float *p = xf + 0x500 + (post & 63) * 4; int dual = xr[0x12] & 1;
	for (int i = 0; i < n; i++) {
		const float *s = in[i]; float u = r[0] * s[0] + r[1] * s[1] + r[2] * s[2] + r[3], v = r[4] * s[0] + r[5] * s[1] + r[6] * s[2] + r[7], q = three ? r[8] * s[0] + r[9] * s[1] + r[10] * s[2] + r[11] : 1;
		if (dual) {
			if (post >> 8 & 1) { float l = root(u * u + v * v + q * q + 1e-20f); u *= l; v *= l; q *= l; }
			float a = p[0] * u + p[1] * v + p[2] * q + p[3], b = p[4] * u + p[5] * v + p[6] * q + p[7], c = p[8] * u + p[9] * v + p[10] * q + p[11]; u = a; v = b; q = three ? c : 1;
		}
		if (q != 1 && q != 0) { q = over(q); u *= q; v *= q; }
		to[i][0] = u; to[i][1] = v;
	}
}

/* ---- the colour formula. Values are 0 to 255 */
typedef struct { s16 v[4]; } C4;                    /* red, green, blue, alpha */
typedef struct { u32 env[16][2], order[8], ksel[8], reg[4][2], k[4][2], stages; } Formula;
static Formula form;
static C4 two(u32 lo, u32 hi) { C4 c; c.v[0] = (s16)(lo << 5) >> 5; c.v[3] = (s16)(lo >> 12 << 5) >> 5; c.v[2] = (s16)(hi << 5) >> 5; c.v[1] = (s16)(hi >> 12 << 5) >> 5; return c; }
static C4 swapped(const Formula *f, int t, C4 c) { u32 a = f->ksel[t * 2], b = f->ksel[t * 2 + 1]; C4 r = { { c.v[a & 3], c.v[a >> 2 & 3], c.v[b & 3], c.v[b >> 2 & 3] } }; return r; }
static int konst(const Formula *f, int sel, int ch) {        /* ch 3: alpha */
	static const u8 part[8] = { 255, 223, 191, 159, 128, 96, 64, 32 }; if (sel < 8) return part[sel]; if (sel < 12) return 0;
	if (sel < 16) { C4 c = two(f->k[sel - 12][0], f->k[sel - 12][1]); return c.v[ch] & 255; }
	C4 c = two(f->k[sel & 3][0], f->k[sel & 3][1]); return c.v[(sel - 16) >> 2] & 255;
}
static int combine(u32 e, int a, int b, int c, int d) {
	int bias = e >> 16 & 3, op = e >> 18 & 1, scale = e >> 20 & 3; a &= 255; b &= 255; c &= 255; c += c >> 7;
	int l = (a * (256 - c) + b * c + 128) >> 8, r = op ? d - l : d + l; r += bias == 1 ? 128 : bias == 2 ? -128 : 0; r = scale == 1 ? r * 2 : scale == 2 ? r * 4 : scale == 3 ? r >> 1 : r;
	return e >> 19 & 1 ? (r < 0 ? 0 : r > 255 ? 255 : r) : r < -1024 ? -1024 : r > 1023 ? 1023 : r;
}
static C4 evaluate(const Formula *f, const C4 *tex, const C4 *ras) {      /* tex: for each step */
	C4 reg[4]; for (int i = 0; i < 4; i++) reg[i] = two(f->reg[i][0], f->reg[i][1]); int last_c = 0, last_a = 0;
	for (u32 s = 0; s <= f->stages; s++) {
		u32 ce = f->env[s][0], ae = f->env[s][1], o = f->order[s >> 1] >> (s & 1 ? 12 : 0), ks = f->ksel[s >> 1] >> (s & 1 ? 14 : 4); int chan = o >> 7 & 7;
		C4 zero = { { 0 } }, t = swapped(f, ae >> 2 & 3, o >> 6 & 1 ? tex[s] : (C4){ { 255, 255, 255, 255 } }), r = swapped(f, ae & 3, chan < 2 ? ras[chan] : zero);
		int in[4][4];
		for (int k = 0; k < 4; k++) {
			int sel = ce >> (12 - k * 4) & 15, as = ae >> (13 - k * 3) & 7;
			for (int c = 0; c < 3; c++) in[k][c] = sel < 8 ? (sel & 1 ? reg[sel >> 1].v[3] : reg[sel >> 1].v[c]) : sel == 8 ? t.v[c] : sel == 9 ? t.v[3] : sel == 10 ? r.v[c] : sel == 11 ? r.v[3] : sel == 12 ? 255 : sel == 13 ? 128 : sel == 14 ? konst(f, ks & 31, c) : 0;
			in[k][3] = as < 4 ? reg[as].v[3] : as == 4 ? t.v[3] : as == 5 ? r.v[3] : as == 6 ? konst(f, ks >> 5 & 31, 3) : 0;
		}
		C4 out;
		if ((ce >> 16 & 3) == 3) {                  /* a comparison */
			int m = ce >> 20 & 3, eq = ce >> 18 & 1, a = in[0][0], b = in[1][0]; if (m) a |= in[0][1] << 8, b |= in[1][1] << 8; if (m == 2) a |= in[0][2] << 16, b |= in[1][2] << 16;
			for (int c = 0; c < 3; c++) { if (m == 3) a = in[0][c], b = in[1][c]; int v = in[3][c] + ((eq ? a == b : a > b) ? in[2][c] : 0); out.v[c] = v < 0 ? 0 : v > 255 ? 255 : v; }
		} else for (int c = 0; c < 3; c++) out.v[c] = combine(ce, in[0][c], in[1][c], in[2][c], in[3][c]);
		if ((ae >> 16 & 3) == 3) {
			int m = ae >> 20 & 3, eq = ae >> 18 & 1, a = m == 3 ? in[0][3] : in[0][0], b = m == 3 ? in[1][3] : in[1][0]; if (m == 1 || m == 2) a |= in[0][1] << 8, b |= in[1][1] << 8; if (m == 2) a |= in[0][2] << 16, b |= in[1][2] << 16;
			int v = in[3][3] + ((eq ? a == b : a > b) ? in[2][3] : 0); out.v[3] = v < 0 ? 0 : v > 255 ? 255 : v;
		} else out.v[3] = combine(ae, in[0][3], in[1][3], in[2][3], in[3][3]);
		last_c = ce >> 22 & 3; last_a = ae >> 22 & 3; for (int c = 0; c < 3; c++) reg[last_c].v[c] = out.v[c]; reg[last_a].v[3] = out.v[3];
	}
	C4 r = reg[last_c]; r.v[3] = reg[last_a].v[3]; for (int c = 0; c < 4; c++) r.v[c] &= 255; return r;
}

/* ---- what the PowerVR has to do for it */
typedef struct { float one, r, a, ra; } Line;       /* a value of a corner: one + r * its colour + a * its alpha + ra * both; colours 0 to 1 */
typedef struct {
	int used;                                       /* textures: 0, 1, 2 */
	u8 map[2], gen[2], chan, bake, shade, texalpha, plain;       /* bake: the texture is converted: 1 with the whole formula, 2 white and black change places, 3 twice as bright */
	Line v[4], o[3]; u8 second;                     /* second texture: 1 multiplied, 2 added, 3 laid over with its alpha */
	Line v2[4];
} Plan;
static Plan plan; static u32 form_key; static C4 bake_ras[2]; static int bake_step_map;
static C4 run(const Plan *p, const C4 t[2], C4 r) {
	C4 tex[16], ras[2] = { r, r }; for (u32 s = 0; s <= form.stages; s++) { u32 o = form.order[s >> 1] >> (s & 1 ? 12 : 0); int m = o & 7, g = o >> 3 & 7; tex[s] = p->used > 1 && m == p->map[1] && g == p->gen[1] ? t[1] : t[0]; }
	return evaluate(&form, tex, ras);
}
static C4 grey(int v, int a) { C4 c = { { v, v, v, a } }; return c; }
static int uses_tex(u32 ce, u32 ae) { for (int k = 0; k < 16; k += 4) { int s = ce >> k & 15; if (s == 8 || s == 9) return 1; } for (int k = 4; k < 16; k += 3) if ((ae >> k & 7) == 4) return 1; return 0; }
static void line_of(Line *l, const float f[2][2]) { l->one = f[0][0]; l->r = f[1][0] - f[0][0]; l->a = f[0][1] - f[0][0]; l->ra = f[1][1] - f[1][0] - f[0][1] + f[0][0]; }
static float at_line(const Line *l, float r, float a) { return l->one + l->r * r + l->a * a + l->ra * r * a; }
static int alpha_counts;
#define PLANS 48                                    /* so many are remembered */
static void make_plan(void) {
	Plan p = { 0 }; int seen_chan = 0;
	for (u32 s = 0; s <= form.stages; s++) {
		u32 o = form.order[s >> 1] >> (s & 1 ? 12 : 0); int c = o >> 7 & 7; if (c < 2 && !seen_chan) { p.chan = c; seen_chan = 1; }
		if (!(o >> 6 & 1) || !uses_tex(form.env[s][0], form.env[s][1])) continue;
		int m = o & 7, g = o >> 3 & 7, k = 0; while (k < p.used && (p.map[k] != m || p.gen[k] != g)) k++;
		if (k == p.used && k < 2) { p.map[k] = m; p.gen[k] = g; p.used++; }
	}
	float f[2][2][2][2][4];                         /* colour, alpha of the texture, colour and alpha of the corner */
	C4 t[2]; int t2 = 255;
	if (p.used == 2) {                              /* what does the second one do? */
		t[0] = grey(200, 255); t[1] = grey(0, 255); C4 a = run(&p, t, grey(200, 255)); t[1] = grey(255, 255); C4 b = run(&p, t, grey(200, 255)); t[0] = grey(0, 255); C4 c = run(&p, t, grey(200, 255)); t[1] = grey(0, 255); C4 d = run(&p, t, grey(200, 255));
		t[1] = grey(255, 0); t[0] = grey(200, 255); C4 e = run(&p, t, grey(200, 255)); t[1] = grey(0, 0); C4 h = run(&p, t, grey(200, 255));
		if (e.v[0] == h.v[0] && a.v[0] == 0 && b.v[0] > 200) p.second = 3, t2 = 0;
		else if (a.v[0] + a.v[1] + a.v[2] < 6) p.second = 1;
		else if (b.v[0] - a.v[0] > 4 && (c.v[0] - d.v[0]) >= (b.v[0] - a.v[0])) p.second = 2, t2 = 0;
		else p.used = 1, t2 = 255;
		if (p.second == 2) { float q[2][2]; for (int ch = 0; ch < 4; ch++) { for (int r = 0; r < 2; r++) for (int a = 0; a < 2; a++) { t[0] = grey(0, 0); t[1] = grey(255, 255); C4 x = run(&p, t, grey(r * 255, a * 255)); t[1] = grey(0, 0); C4 y = run(&p, t, grey(r * 255, a * 255)); q[r][a] = ch == 3 ? 1 : (x.v[ch] - y.v[ch]) / 255.f; } line_of(&p.v2[ch], q); } }
		else for (int ch = 0; ch < 4; ch++) p.v2[ch] = (Line){ 1, 0, 0, 0 };
	}
	t[1] = grey(t2, p.second == 3 || p.second == 2 ? 0 : 255);
	for (int T = 0; T < 2; T++) for (int Ta = 0; Ta < 2; Ta++) for (int r = 0; r < 2; r++) for (int a = 0; a < 2; a++) {
		t[0] = grey(T * 255, Ta * 255); C4 x = run(&p, t, grey(r * 255, a * 255)); for (int c = 0; c < 4; c++) f[T][Ta][r][a][c] = x.v[c] / 255.f;
	}
#define NEAR(x, y) (fabsf((x) - (y)) < .012f)
	p.shade = S_MODULATE; p.plain = 1; float q[2][2];
	if (!p.used) { for (int c = 0; c < 4; c++) { for (int r = 0; r < 2; r++) for (int a = 0; a < 2; a++) q[r][a] = f[0][0][r][a][c]; line_of(&p.v[c], q); } plan = p; return; }
	int by_alpha = 0, neg = 0, big = 0; float most = 0;
	for (int c = 0; c < 3; c++) for (int i = 0; i < 8; i++) { int T = i & 1, r = i >> 1 & 1, a = i >> 2; if (!NEAR(f[T][0][r][a][c], f[T][1][r][a][c])) by_alpha = 1; float d = f[1][1][r][a][c] - f[0][1][r][a][c]; if (d < -.02f) neg = 1; if (d > most) most = d; }
	t[0] = grey(128, 128); C4 mid = run(&p, t, grey(128, 128)); int odd = 0;
	if (by_alpha) {
		int decal = 1; for (int c = 0; c < 3; c++) for (int i = 0; i < 4; i++) { int r = i & 1, a = i >> 1; if (!NEAR(f[0][0][r][a][c], f[1][0][r][a][c]) || !NEAR(f[0][1][r][a][c], 0) || !NEAR(f[1][1][r][a][c], 1)) decal = 0; }
		int ta = 0; for (int i = 0; i < 8; i++) if (!NEAR(f[i & 1][0][i >> 1 & 1][i >> 2][3], f[i & 1][1][i >> 1 & 1][i >> 2][3])) ta = 1;
		if (decal && !(ta && alpha_counts)) { p.shade = S_DECAL; p.texalpha = 1; for (int c = 0; c < 4; c++) { for (int r = 0; r < 2; r++) for (int a = 0; a < 2; a++) q[r][a] = f[0][0][r][a][c]; line_of(&p.v[c], q); } plan = p; return; }
		odd = 1;
	} else {
		for (int c = 0; c < 3; c++) {
			float e = 0; for (int i = 0; i < 8; i++) e += f[i & 1][1][i >> 1 & 1][i >> 2][c]; if (fabsf(e / 8 - mid.v[c] / 255.f) > .06f) odd = 2;
			for (int r = 0; r < 2; r++) for (int a = 0; a < 2; a++) q[r][a] = f[0][1][r][a][c]; line_of(&p.o[c], q); for (int r = 0; r < 2; r++) for (int a = 0; a < 2; a++) if (q[r][a] > .004f) p.plain = 0;
			for (int r = 0; r < 2; r++) for (int a = 0; a < 2; a++) q[r][a] = f[1][1][r][a][c] - f[0][1][r][a][c]; line_of(&p.v[c], q);
		}
		if (odd == 2) {                             /* twice as bright, cut off at white? */
			int k = 1; for (int c = 0; c < 3; c++) if (!NEAR(f[0][1][1][1][c], 0)) k = 0; t[0] = grey(64, 255); C4 x = run(&p, t, grey(255, 255)); if (k && x.v[0] > 120 && x.v[0] < 136 && x.v[1] > 120) big = 1, odd = 0;
		}
		if (neg && !odd) { p.bake = 2; for (int c = 0; c < 3; c++) { Line *v = &p.v[c], *o = &p.o[c]; o->one += v->one; o->r += v->r; o->a += v->a; o->ra += v->ra; v->one = -v->one; v->r = -v->r; v->a = -v->a; v->ra = -v->ra; } p.plain = 0; }
		if (big) p.bake = 3;
	}
	if (alpha_counts && !odd) {
		int ta = 0, zero = 1, col = 0; for (int i = 0; i < 4; i++) { int r = i & 1, a = i >> 1; if (!NEAR(f[0][0][r][a][3], f[0][1][r][a][3])) ta = 1; if (!NEAR(f[0][0][r][a][3], 0)) zero = 0; if (!NEAR(f[0][1][r][a][3], f[1][1][r][a][3]) || !NEAR(f[0][0][r][a][3], f[1][0][r][a][3])) col = 1; }
		if (col || (ta && !zero)) odd = 3;
		for (int r = 0; r < 2; r++) for (int a = 0; a < 2; a++) q[r][a] = f[0][1][r][a][3]; line_of(&p.v[3], q); p.texalpha = ta; p.shade = ta ? S_BOTH : S_MODULATE;
	} else p.v[3] = (Line){ 1, 0, 0, 0 };
	if (odd) {                                      /* the texture takes it all in, with the colour of the corners as it is now */
		p.bake = 1; p.plain = 1; p.shade = S_BOTH; p.texalpha = alpha_counts; for (int c = 0; c < 4; c++) p.v[c] = (Line){ 1, 0, 0, 0 };
		/* often the colour of the corners only multiplies the result: then it need not be known */
		int times = 1, times_a = 1; for (int i = 0; i < 4; i++) for (int c = 0; c < 4; c++) { if (!NEAR(f[i & 1][i >> 1][0][1][c], 0)) { if (c < 3) times = 0; } if (c == 3 && !NEAR(f[i & 1][i >> 1][1][0][c], 0)) times_a = 0; }
		if (times) for (int c = 0; c < 3; c++) p.v[c] = (Line){ 0, 1, 0, 0 }; if (times_a) p.v[3] = (Line){ 0, 0, 1, 0 };
	}
	plan = p;
}
static u32 bake_all(const void *how, u32 c) {
	(void)how; C4 t[2] = { { { c >> 16 & 255, c >> 8 & 255, c & 255, c >> 24 } }, grey(255, 255) }, o = run(&plan, t, bake_ras[0]); return (u32)o.v[3] << 24 | o.v[0] << 16 | o.v[1] << 8 | o.v[2];
}
static u32 bake_negative(const void *how, u32 c) { (void)how; return c ^ 0xFFFFFF; }
static u32 bake_bright(const void *how, u32 c) { (void)how; u32 r = c & 0x7F7F7F, o = c & 0x808080; return (c & 0xFF000000) | r << 1 | (o >> 7) * 255; }
u32 (*tex_bake)(const void *, u32);
static u32 mix(u32 h, u32 v) { h = (h ^ v) * 0x9E3779B1u; return h ^ h >> 15; }

/* ---- settings become a look */
static Look look, look2; static int visible, want_light; static float su, sv, su2, sv2; static int cut_at;
static int pad_list;
static void wanted(int map, TexWanted *w) {
	int b = map < 4 ? 0x80 + map : 0xA0 + map - 4; u32 m = bp[b], i = bp[b + 8], l = bp[b + 24];
	w->at = bp[b + 20] << 5; w->w = (i & 0x3FF) + 1; w->h = (i >> 10 & 0x3FF) + 1; w->format = i >> 20 & 15; w->wrap_s = m & 3; w->wrap_t = m >> 2 & 3; w->smooth = m >> 4 & 1;
	w->pal = tlut_at[l & 0x3FF]; w->pal_format = l >> 10 & 3;
}
static int passes(u32 a) {
	u32 r = bp[0xF3]; int x[2]; for (int i = 0; i < 2; i++) { u32 ref = r >> (i * 8) & 255; int c = r >> (16 + i * 3) & 7; x[i] = (c & 1 && a < ref) || (c & 2 && a == ref) || (c & 4 && a > ref); }
	switch (r >> 22 & 3) { case 0: return x[0] & x[1]; case 1: return x[0] | x[1]; case 2: return x[0] ^ x[1]; default: return x[0] == x[1]; }
}
static void settings(u32 first) {
	u32 gm = bp[0], zm = bp[0x40], cm = bp[0x41]; static const u8 depth[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };
	visible = (cm >> 3 & 1) || (zm & 1 && zm >> 4 & 1); int blend = cm & 1 && !((cm >> 8 & 7) == 1 && (cm >> 5 & 7) == 0) && !(cm >> 11 & 1);
	if (cm >> 11 & 1) blend = 1; if (cm >> 1 & 1 && !(cm & 1)) { int op = cm >> 12 & 15; if (op == 5) visible = 0; }
	int cull = gm >> 14 & 3; if (cull == 3) visible = 0;
	int lo = 0; while (lo < 256 && !passes(lo)) lo++; if (lo == 256) visible = 0; int cut = lo > 0;
	if (!visible) return;
	int src = cm >> 8 & 7, dst = cm >> 5 & 7; if (cm >> 11 & 1) { src = 0; dst = 3; } 
	alpha_counts = cut || (blend && (src == 4 || src == 5 || dst == 4 || dst == 5));
	Formula f; memset(&f, 0, sizeof f); f.stages = gm >> 10 & 15; for (u32 s = 0; s <= f.stages; s++) { f.env[s][0] = bp[0xC0 + s * 2]; f.env[s][1] = bp[0xC1 + s * 2]; if (s & 1 || s == f.stages) f.order[s >> 1] = bp[0x28 + (s >> 1)]; }
	for (int i = 0; i < 8; i++) f.ksel[i] = bp[0xF6 + i]; memcpy(f.reg, tev_reg, sizeof f.reg); memcpy(f.k, tev_k, sizeof f.k);
	static int had_alpha = -1;
	if (had_alpha != alpha_counts || memcmp(&f, &form, sizeof f)) {
		/* the last ones are remembered: programs go back and forth between a few */
		static struct { Formula f; Plan p; int alpha; u32 key; } known[PLANS]; static int turn; int i = 0; u32 k = 0; for (u32 n = 0; n < sizeof f / 4; n++) k = mix(k, ((u32 *)&f)[n]); k = mix(k, alpha_counts);
		form = f; form_key = k; had_alpha = alpha_counts;
		while (i < PLANS && !(known[i].key == k && known[i].alpha == alpha_counts && !memcmp(&known[i].f, &f, sizeof f))) i++;
		if (i < PLANS) plan = known[i].p; else { make_plan(); stats.plans++; i = turn++ % PLANS; known[i].f = f; known[i].p = plan; known[i].alpha = alpha_counts; known[i].key = k; }
	}
	memset(&look, 0, sizeof look); look.tex = -1; look.depth = zm & 1 ? depth[zm >> 1 & 7] : 7; look.write = zm & 1 && zm >> 4 & 1; look.cull = cull == 0 ? 0 : cull == 1 ? 2 : 3;
	if (!(cm >> 3 & 1)) { blend = 1; src = 0; dst = 1; }      /* only the depth */
	if (blend && (bp[0x43] & 7) != 1) { if (src > 5) src = src == 6; if (dst > 5) dst = dst == 6; if (src == 1 && dst == 0) blend = 0; }        /* no alpha in the picture: it counts as 1 */
	look.list = blend ? L_BLEND : cut ? L_CUT : L_OPAQUE; look.src = blend ? src : 1; look.dst = blend ? dst : 0;
	if (!blend && look.depth == 7 && draw_count(L_BLEND)) { look.list = L_BLEND; if (cut) { look.src = 4; look.dst = 5; } }      /* lies on top of what is mixed */
	else if (cut && !blend && look.depth == 7) { look.list = L_BLEND; look.src = 4; look.dst = 5; }
	if (cut) draw_threshold(cut_at = lo);
	u32 tl = bp[0x20], br = bp[0x21]; int x0 = (int)(tl >> 12 & 0x7FF) - 342, y0 = (int)(tl & 0x7FF) - 342, x1 = (int)(br >> 12 & 0x7FF) - 341, y1 = (int)(br & 0x7FF) - 341;
	float fx0 = (x0 - show_x) * show_sx, fy0 = (y0 - show_y) * show_sy, fx1 = (x1 - show_x) * show_sx, fy1 = (y1 - show_y) * show_sy;
	if (fx0 > 0 || fy0 > 0 || fx1 < 639 || fy1 < 479) {
		if (fx1 <= 0 || fy1 <= 0 || fx0 >= 640 || fy0 >= 480 || fx1 <= fx0 || fy1 <= fy0) { visible = 0; return; }
		look.tile[0] = fx0 < 0 ? 0 : (int)fx0 / 32; look.tile[1] = fy0 < 0 ? 0 : (int)fy0 / 32; look.tile[2] = fx1 > 640 ? 20 : (int)(fx1 + 31) / 32; look.tile[3] = fy1 > 480 ? 15 : (int)(fy1 + 31) / 32;
	}
	look2 = look; look2.tex = -1;
	for (int k = 0; k < plan.used; k++) {
		TexWanted w; TexGot g; wanted(plan.map[k], &w); w.alpha = k ? plan.second == 3 : plan.texalpha; int bake = k ? 0 : plan.bake; u32 key = 0; const void *how = NULL; Look *l = k ? &look2 : &look;
		if (bake == 1) { bake_ras[0] = bake_ras[1] = (C4){ { first >> 16 & 255, first >> 8 & 255, first & 255, first >> 24 } }; if (plan.v[0].r) bake_ras[0].v[0] = bake_ras[0].v[1] = bake_ras[0].v[2] = 255; if (plan.v[3].a) bake_ras[0].v[3] = 255; tex_bake = bake_all; how = &plan; key = form_key; for (int i = 0; i < 4; i++) key = mix(key, bake_ras[0].v[i]); }
		else if (bake) { tex_bake = bake == 2 ? bake_negative : bake_bright; how = &plan; key = bake; }
		if (tex_get(&w, how, key, &g) < 0) { if (!k) { look.tex = -1; } else look2.tex = -1; continue; }
		l->tex = g.tex; l->clamp_u = w.wrap_s == 0; l->clamp_v = w.wrap_t == 0; l->flip_u = w.wrap_s == 2; l->flip_v = w.wrap_t == 2; l->smooth = w.smooth;
		int ss = (bp[0x30 + plan.gen[k] * 2] & 0xFFFF) + 1, ts = (bp[0x31 + plan.gen[k] * 2] & 0xFFFF) + 1; if (ss != w.w) g.su *= (float)ss / w.w; if (ts != w.h) g.sv *= (float)ts / w.h;      /* the program can give places in texels */
		if (k) { su2 = g.su; sv2 = g.sv; } else { su = g.su; sv = g.sv; }
	}
	look.shade = plan.shade; look.texalpha = plan.texalpha; look.offset = !plan.plain;
	if (look.list == L_OPAQUE && look.shade == S_BOTH) look.texalpha = 0;
	if (plan.used == 2) {
		look2.list = L_BLEND; look2.depth = look.depth == 7 ? 7 : 2; look2.write = 0; look2.shade = S_BOTH; look2.texalpha = plan.second == 3; look2.offset = 0;
		if (plan.second == 1) look2.src = 2, look2.dst = 0; else if (plan.second == 2) look2.src = look2.dst = 1; else look2.src = 4, look2.dst = 5;
		if (look.list == L_BLEND && plan.second != 1) look2.tex = -1;
	}
}

/* ---- strips */
static u32 c_argb[MOST + 4], c_off[MOST + 4], c2[MOST + 4];
typedef struct { Corner c; float w, near; } Full;
static inline void screen(Corner *c, int i) {
	const Clip *p = &clip[i]; float z;
	if (ortho) { c->x = p->x; c->y = p->y; z = p->z; z = (1 - z) ; /* depth 0 near .. 1 far is turned into what 1/w would be there */
		float d = near_b != 0 && near_a != -1 ? (-(1 - z) + 1 + near_a) / -near_b : 0; (void)d; c->z = .00001f + (z > 0 ? z : 0) * .999f; }
	else { z = over(p->w); c->x = p->x * z; c->y = p->y * z; c->z = z; }
}
static void corner(Corner *c, int i, int k, const float *s) { screen(c, i); c->u = tc[k][i][0] * s[0]; c->v = tc[k][i][1] * s[1]; c->argb = k ? c2[i] : c_argb[i]; c->oargb = k ? 0 : c_off[i]; }
static u32 blend4(u32 a, u32 b, float t) { u32 r = 0; for (int s = 0; s < 32; s += 8) { int x = a >> s & 255, y = b >> s & 255; r |= (u32)(x + (int)((y - x) * t)) << s; } return r; }
static void clipped(const int v[3], int k, const float *s) {        /* a triangle that reaches behind the near plane */
	Full out[4]; int n = 0;
	for (int e = 0; e < 3; e++) {
		int a = v[e], b = v[(e + 1) % 3]; float da = clip[a].z, db = clip[b].z;
		if (da >= 0) { corner(&out[n].c, a, k, s); n++; }
		if ((da >= 0) != (db >= 0)) {
			float t = da / (da - db); Clip m = { clip[a].x + (clip[b].x - clip[a].x) * t, clip[a].y + (clip[b].y - clip[a].y) * t, 0, clip[a].w + (clip[b].w - clip[a].w) * t }; if (m.w < 1e-6f) m.w = 1e-6f;
			Corner *c = &out[n++].c; float z = over(m.w); c->x = m.x * z; c->y = m.y * z; c->z = z; c->u = (tc[k][a][0] + (tc[k][b][0] - tc[k][a][0]) * t) * s[0]; c->v = (tc[k][a][1] + (tc[k][b][1] - tc[k][a][1]) * t) * s[1];
			c->argb = blend4(k ? c2[a] : c_argb[a], k ? c2[b] : c_argb[b], t); c->oargb = k ? 0 : blend4(c_off[a], c_off[b], t);
		}
	}
	if (n < 3) return; static const u8 order[2][4] = { { 0, 1, 2 }, { 0, 1, 3, 2 } }; Corner *c = draw_room(n); for (int i = 0; i < n; i++) { c[i] = out[order[n == 4][i]].c; c[i].flags = i == n - 1 ? END : VERTEX; } draw_done(n);
}
static inline int outside(int i) { return clip[i].z < 0; }
static void tri(int a, int b, int c, int k, const float *s) {
	int o = outside(a) + outside(b) + outside(c); if (o == 3) return; if (o) { int v[3] = { a, b, c }; clipped(v, k, s); return; }
	Corner *p = draw_room(3); corner(p, a, k, s); corner(p + 1, b, k, s); corner(p + 2, c, k, s); p[0].flags = p[1].flags = VERTEX; p[2].flags = END; draw_done(3);
}
static void line(int a, int b, float w, int k, const float *s) {
	if (outside(a) || outside(b)) return; Corner x, y; corner(&x, a, k, s); corner(&y, b, k, s); float dx = y.x - x.x, dy = y.y - x.y, l = dx * dx + dy * dy; if (l < 1e-6f) return; l = root(l) * w * .5f;
	float nx = -dy * l, ny = dx * l; Corner *p = draw_room(4); p[0] = p[1] = x; p[2] = p[3] = y; p[0].x += nx; p[0].y += ny; p[1].x -= nx; p[1].y -= ny; p[2].x += nx; p[2].y += ny; p[3].x -= nx; p[3].y -= ny;
	p[0].flags = p[1].flags = p[2].flags = VERTEX; p[3].flags = END; draw_done(4);
}
static void shapes(int kind, int n, int k, const float *s, int odd) {
	int any = 0; if (!ortho) for (int i = 0; i < n; i++) any |= clip[i].z < 0;
	switch (kind) {
	case 0: case 1:
		for (int i = 0; i + 3 < n; i += 4) {
			if (any && (outside(i) || outside(i + 1) || outside(i + 2) || outside(i + 3))) { tri(i, i + 1, i + 2, k, s); tri(i, i + 2, i + 3, k, s); continue; }
			Corner *p = draw_room(4); corner(p, i, k, s); corner(p + 1, i + 1, k, s); corner(p + 2, i + 3, k, s); corner(p + 3, i + 2, k, s); p[0].flags = p[1].flags = p[2].flags = VERTEX; p[3].flags = END; draw_done(4);
		}
		stats.tris += n / 2; break;
	case 2: for (int i = 0; i + 2 < n; i += 3) tri(i, i + 1, i + 2, k, s); stats.tris += n / 3; break;
	case 3:
		if (any || odd) { for (int i = 0; i + 2 < n; i++) if ((i ^ odd) & 1) tri(i + 1, i, i + 2, k, s); else tri(i, i + 1, i + 2, k, s); }
		else if (n > 2) { Corner *p = draw_room(n); for (int i = 0; i < n; i++) { corner(p + i, i, k, s); p[i].flags = VERTEX; } p[n - 1].flags = END; draw_done(n); }
		stats.tris += n - 2; break;
	case 4: for (int i = 1; i + 1 < n; i++) tri(0, i, i + 1, k, s); stats.tris += n - 2; break;
	case 5: case 6: { float w = (bp[0x22] & 255) / 6.f * show_sx; if (w < 1) w = 1; for (int i = 0; i + 1 < n; i += kind == 5 ? 2 : 1) line(i, i + 1, w, k, s); break; }
	case 7: {
		float w = (bp[0x22] >> 8 & 255) / 6.f; if (w < 1) w = 1;
		for (int i = 0; i < n; i++) if (!outside(i)) { Corner c, *p; corner(&c, i, k, s); p = draw_room(4); for (int j = 0; j < 4; j++) { p[j] = c; p[j].x += (j & 1 ? w : -w) * .5f * show_sx; p[j].y += (j & 2 ? w : -w) * .5f * show_sy; p[j].flags = j == 3 ? END : VERTEX; } draw_done(4); }
		break;
	}
	}
}
static void clear_ground(void) {
	clear_next = 0; if (!(clear_argb & 0xFFFFFF)) return;
	Look l = { .tex = -1, .list = L_OPAQUE, .depth = 7, .write = 1, .src = 1, .shade = S_MODULATE }; draw_look(&l); Corner *p = draw_room(4);
	for (int i = 0; i < 4; i++) p[i] = (Corner){ i == 3 ? END : VERTEX, i & 1 ? 640 : 0, i & 2 ? 480 : 0, 1e-7f, 0, 0, clear_argb | 0xFF000000, 0 }; draw_done(4);
}
static inline u32 b255(float v) { int i = (int)(v * 255.f + .5f); return i < 0 ? 0 : i > 255 ? 255 : i; }
static int flat(const Line *l) { return l->r == 0 && l->a == 0 && l->ra == 0; }
static int only(const Line *l, int alpha) { return fabsf(l->one) < .01f && fabsf(l->ra) < .01f && fabsf((alpha ? l->a : l->r) - 1) < .01f && fabsf(alpha ? l->r : l->a) < .01f; }
static void tint(const Line *l, int ch, const u32 *in, u32 *out, int n) {
	int s4 = flat(l) && flat(l + 1) && flat(l + 2) && (ch < 4 || flat(l + 3));
	if (ch == 4 && only(l, 0) && only(l + 1, 0) && only(l + 2, 0)) {
		if (only(l + 3, 1)) { memcpy(out, in, n * 4); return; } if (flat(l + 3)) { u32 a = b255(l[3].one) << 24; for (int i = 0; i < n; i++) out[i] = (in[i] & 0xFFFFFF) | a; return; }
	}
	if (s4) { u32 c = b255(l[0].one) << 16 | b255(l[1].one) << 8 | b255(l[2].one) | (ch == 4 ? b255(l[3].one) << 24 : 0); for (int i = 0; i < n; i++) out[i] = c; return; }
	for (int i = 0; i < n; i++) {
		if (i && in[i] == in[i - 1]) { out[i] = out[i - 1]; continue; }
		const float k = 1 / 255.f; float a = (in[i] >> 24) * k, r = (in[i] >> 16 & 255) * k, g = (in[i] >> 8 & 255) * k, b = (in[i] & 255) * k;
		out[i] = b255(at_line(l, r, a)) << 16 | b255(at_line(l + 1, g, a)) << 8 | b255(at_line(l + 2, b, a)) | (ch == 4 ? b255(at_line(l + 3, 1, a)) << 24 : 0);
	}
}
static void piece(int kind, const Attr *t, int size, const u8 *m, u32 a, int n, int odd) {
	int many = t[A_PM].how != 0; if (many) for (int i = 0; i < n; i++) pmi[i] = g8(m, a + i * size) & 63;
	numbers(&t[A_POS], 0, m, a, size, n, &pos[0][0], 4, 3);
	int nc = xr[9] & 3; u32 need = plan.chan; if (need >= 2) need = 0;
	for (int c = 0; c < 2; c++) {
		if (c != (int)need && !(nc > 1 && c)) continue;
		if (t[A_C0 + c].how) colours(&t[A_C0 + c], 2 + c, m, a, size, n, col[c]); else if (c == 1 && t[A_C0].how && 0) {} else for (int i = 0; i < n; i++) col[c][i] = 0xFFFFFFFF;
	}
	int lit = nc && ((xr[0x0E] | xr[0x10]) & 2 || (nc > 1 && (xr[0x0F] | xr[0x11]) & 2)), gen_n = 0;
	for (int k = 0; k < plan.used; k++) if ((xr[0x40 + plan.gen[k]] >> 7 & 31) == 1) gen_n = 1;
	if ((lit || gen_n) && t[A_NRM].how) numbers(&t[A_NRM], 1, m, a, size, n, &nrm[0][0], 4, 3);
	for (int k = 0; k < plan.used; k++) places(plan.gen[k], k, n, t, m, a, size);
	if (lit) { to_eye(n, many); normals(n, many); }
	for (int c = 0; c < nc && c < 2; c++) if (c == (int)need) channel(c, n, col[c]);
	transform(n, many);
	const float s1[2] = { su, sv }, s2[2] = { su2, sv2 };
	tint(plan.v, 4, col[need], c_argb, n); if (!plan.plain) tint(plan.o, 3, col[need], c_off, n);
	draw_look(&look); shapes(kind, n, 0, s1, odd);
	if (plan.used == 2 && look2.tex >= 0) { tint(plan.v2, 4, col[need], c2, n); draw_look(&look2); shapes(kind, n, 1, s2, odd); }
	stats.batches++;
}
static void prepare(const u8 *m, u32 a, int v) {
	if (dirty & D_MATRIX) { projection(); matrix(cp[0x30] & 63, &full); }
	u32 first = 0xFFFFFFFF; const Attr *t = lay[v].a;
	if (dirty & D_LOOK || plan.bake == 1) { int c = plan.chan & 1; if (t[A_C0 + c].how) colours(&t[A_C0 + c], 2 + c, m, a, lay[v].size, 1, &first); if (!(xr[0x0E + c] & 2)) channel(c, 1, &first); settings(first); }
	dirty = 0; if (clear_next) { clear_ground(); draw_look(&look); }
}
static void draw(int kind, int v, int n, const u8 *m, u32 a) {
	const Attr *t = lay[v].a; int size = lay[v].size; if (size < 1 || !t[A_POS].how || n < 1) return;
	prepare(m, a, v); if (!visible) return;
	if (n <= MOST) { piece(kind, t, size, m, a, n, 0); return; }
	if (kind == 4) {                                /* a fan: its first corner belongs to each part */
		static u32 copy[MOST * 40]; if (size > 150) return;
		for (int i = 1; i + 1 < n; i += MOST - 2) { int k = n - i; if (k > MOST - 1) k = MOST - 1; u8 *d = (u8 *)copy; for (int b = 0; b < size; b++) d[b ^ 3] = g8(m, a + b); for (int b = 0; b < k * size; b++) d[(size + b) ^ 3] = g8(m, a + i * size + b); piece(4, t, size, d, 0, k + 1, 0); }
		return;
	}
	int lap = kind == 3 ? 2 : kind == 6 ? 1 : 0;
	for (int i = 0; i < n - lap; i += MOST - lap) { int k = n - i; if (k > MOST) k = MOST; piece(kind, t, size, m, a + i * size, k, 0); }
}

/* ---- pictures leave the chip */
static void copy(u32 v) {
	u32 tl = bp[0x49], wh = bp[0x4A]; int x = tl & 0x3FF, y = tl >> 10 & 0x3FF, w = (wh & 0x3FF) + 1, h = (wh >> 10 & 0x3FF) + 1; u32 to = bp[0x4B] << 5;
	if (clear_next) clear_ground();
	if (v >> 14 & 1) {                              /* for the screen */
		gx_xfb[gx_picture++ & 3] = to; gx_frame();
		if (v >> 11 & 1) { draw_show(1); } else draw_show(2);
		if (x != (int)show_x || y != (int)show_y || show_sx != 640.f / w || show_sy != 480.f / h) { show_x = x; show_y = y; show_sx = 640.f / w; show_sy = 480.f / h; dirty |= D_MATRIX | D_LOOK; }
	} else {
		if (v >> 9 & 1) w >>= 1, h >>= 1; float k = v >> 9 & 1 ? .5f : 1; int t = draw_shot(-1, w, h, k / show_sx, k / show_sy); if (t >= 0) { int tw, th; draw_shot_size(t, &tw, &th); tex_target(to, w, h, t, tw, th); }
		if (v >> 11 & 1 && w * h > 300 * 200) draw_drop(); else if (v >> 11 & 1) draw_drop();
		dirty |= D_LOOK;
	}
	if (v >> 11 & 1) { clear_argb = (bp[0x4F] & 255) << 16 | (bp[0x50] & 0xFFFF) | 0xFF000000; clear_next = 1; }
}

/* ---- registers */
static void bp_write(u32 w) {
	int r = w >> 24; u32 v = (bp[r] & ~bp_mask) | (w & bp_mask); if (r != 0xFE) bp_mask = 0xFFFFFF;
	switch (r) {
	case 0xFE: bp_mask = w & 0xFFFFFF; return;
	case 0x45: if (v & 2) pe_finish(); return;
	case 0x47: pe_token(v & 0xFFFF, 0); return; case 0x48: pe_token(v & 0xFFFF, 1); return;
	case 0x52: bp[r] = v; copy(v); return;
	case 0x65: tlut_at[v & 0x3FF] = bp[0x64] << 5; bp[r] = v; dirty |= D_LOOK; return;
	case 0x66: case 0x0F: return;
	case 0xE0 ... 0xE7: { u32 (*t)[2] = v >> 23 & 1 ? tev_k : tev_reg; if (t[(r - 0xE0) >> 1][r & 1] != (v & 0x7FFFFF)) { t[(r - 0xE0) >> 1][r & 1] = v & 0x7FFFFF; dirty |= D_LOOK; } return; }
	}
	if (bp[r] == v) return; bp[r] = v;
	if (r == 0x59) dirty |= D_MATRIX; if (r >= 0x30 && r < 0x40) return; dirty |= D_LOOK;
}
static void cp_write(int r, u32 v) { if (cp[r] == v) return; cp[r] = v; if (r == 0x30 || r == 0x40) dirty |= D_MATRIX; }
static void xf_write(u32 at, u32 v) {
	if (at < 0x680) { XFU(at) = v; if (at < 0x100) dirty |= D_MATRIX; return; }
	if (at >= 0x1000 && at < 0x1060) {
		at -= 0x1000; if (xr[at] == v) return; xr[at] = v; if (at >= 0x1A && at < 0x27) dirty |= D_MATRIX; else if (at == 0x18) cp_write(0x30, v); else if (at == 0x19) cp_write(0x40, v); else dirty |= D_LOOK;
	}
}

/* returns what could not be used yet; top: this is the program's stream, which may go on later */
static u32 work(const u8 *m, u32 a, u32 end, int top) {
	while (a < end) {
		u32 c = g8(m, a), left = end - a - 1;
		switch (c & 0xF8) {
		case 0x00: case 0x48: a++; continue;
		case 0x08: if (left < 5) return a; cp_write(g8(m, a + 1), g32(m, a + 2)); a += 6; continue;
		case 0x10: { if (left < 4) return a; u32 h = g32(m, a + 1), n = (h >> 16 & 15) + 1; if (left < 4 + n * 4) return a; for (u32 i = 0; i < n; i++) xf_write((h & 0xFFFF) + i, g32(m, a + 5 + i * 4)); a += 5 + n * 4; continue; }
		case 0x20: case 0x28: case 0x30: case 0x38: {
			if (left < 4) return a; u32 h = g32(m, a + 1), k = 12 + ((c - 0x20) >> 3), n = (h >> 12 & 15) + 1, p = PHYS(cp[0xA0 + k] + (h >> 16) * (cp[0xB0 + k] & 255));
			if (p + 64 <= RAM_SIZE) for (u32 i = 0; i < n; i++) xf_write((h & 0xFFF) + i, g32(ram, p + i * 4)); a += 5; continue;
		}
		case 0x40: { if (left < 8) return a; u32 p = PHYS(g32(m, a + 1)) & ~31u, n = g32(m, a + 5) & ~31u; if (top && p < RAM_SIZE && n <= RAM_SIZE - p) gx_list(p, n); a += 9; continue; }
		case 0x60: if (left < 4) return a; bp_write(g32(m, a + 1)); a += 5; continue;
		}
		if (c & 0x80) {
			if (left < 2) return a; int v = c & 7, n = g16(m, a + 1); layout(v); u32 k = lay[v].size > 0 ? (u32)n * lay[v].size : 0;
			if (left < 2 + k) {
				/* more than there is room for: a part of it now, and what is left becomes a command of its own */
				static const u8 over_[8] = { 0, 0, 0, 2, 0, 0, 1, 0 }; int kind = c >> 3 & 7, size = lay[v].size, t = (int)(left - 2) / (size ? size : 1) / 12 * 12;
				if (m != (const u8 *)fifo || 3 + k < FIFO_SIZE - 256 || t < 24 || end < FIFO_SIZE / 2 || kind == 4) return a;
				draw(kind, v, t, m, a + 3); int go = t - over_[kind]; if (kind == 3) go = t - 2; a += go * size; n -= go; u8 *f = (u8 *)fifo; f[a ^ 3] = c; f[(a + 1) ^ 3] = n >> 8; f[(a + 2) ^ 3] = n; return a;
			}
			draw(c >> 3 & 7, v, n, m, a + 3); a += 3 + k; continue;
		}
		a++;                                        /* nothing we know */
	}
	return a;
}
void gx_list(u32 at, u32 n) { work(ram, at, at + n, 1); }
void gx_run(void) {
	static int inside; if (inside || !fifo_n) return; inside = 1; stats.fifo += fifo_n;
	u32 n = fifo_n, a = work((const u8 *)fifo, 0, n, 1);
	if (a >= n) fifo_n = 0;
	else if (a) {                                   /* the rest goes to the front; words stay words */
		u32 k = a & 3, w = (n - (a & ~3u) + 3) >> 2; memmove(fifo, (u8 *)fifo + (a & ~3u), w * 4); for (u32 i = 0; i < k; i++) ((u8 *)fifo)[i ^ 3] = 0; fifo_n = n - (a & ~3u);      /* zeros are commands that do nothing */
	}
	if (fifo_n >= FIFO_SIZE - 64) fifo_n = 0;       /* never understood */
	inside = 0;
}
void gx_flushed(u32 a, u32 n) { if (a < RAM_SIZE) tex_flushed(a, n); }
void gx_forget(void) { tex_forget(); dirty = 15; }
void gx_frame(void) { tex_frame(); dirty |= D_LOOK; }
void gx_reset(void) {
	memset(bp, 0, sizeof bp); memset(cp, 0, sizeof cp); memset(xr, 0, sizeof xr); memset(xf, 0, sizeof xf); memset(lay, 0, sizeof lay); fifo_n = 0; dirty = 15; clear_next = 1; clear_argb = 0xFF000000; show_sx = show_sy = 1; show_x = show_y = 0; tex_forget();
}
