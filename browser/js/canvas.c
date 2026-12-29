/* See canvas.h. (c) 2026 Pascal Papara, GPL v2 (as NetSurf) */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "canvas.h"

#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define PART 256                /* pixels at a time */

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
/* a * b / 255 */
static inline unsigned mul8(unsigned a, unsigned b) { unsigned t = a * b + 128; return (t + (t >> 8)) >> 8; }

/******************************************************************************
 * Inner loops
 ******************************************************************************/

#ifdef __sh__
/* movca.l takes a line of the cache without reading it from memory first */
__asm__(".text\n   .align 5\n   .global _cv_fill32, cv_fill32\n"
	"_cv_fill32:\ncv_fill32:\n"
	"   mov #16,r0\n   cmp/ge r0,r6\n   bf 4f\n"
	"1: mov r4,r0\n   tst #31,r0\n   bt 2f\n"               /* to the start of a line */
	"   mov.l r5,@r4\n   add #4,r4\n   bra 1b\n   dt r6\n"
	"2: mov r6,r7\n   shlr2 r7\n   shlr r7\n"
	"   mov #7,r1\n   and r1,r6\n   mov r5,r0\n"
	"   tst r7,r7\n   bt 4f\n"
	"3: movca.l r0,@r4\n   dt r7\n   mov.l r0,@(4,r4)\n   mov.l r0,@(8,r4)\n"
	"   mov.l r0,@(12,r4)\n   mov.l r0,@(16,r4)\n   mov.l r0,@(20,r4)\n   mov.l r0,@(24,r4)\n"
	"   mov.l r0,@(28,r4)\n   bf/s 3b\n   add #32,r4\n"
	"4: tst r6,r6\n   bt 6f\n"
	"5: mov.l r5,@r4\n   dt r6\n   bf/s 5b\n   add #4,r4\n"
	"6: rts\n   nop\n");

/*
 * d = (d * (256 - a) + colour * a) / 256, red with blue and green alone.
 * The products of one pixel wait for the ones of the next, so the four clocks
 * of mul.l are used.  r2: mask, r3: 256 - a, r8, r9: colour * a
 */
__asm__(".text\n   .align 5\n   .global _cv_blend_loop, cv_blend_loop\n"
	"_cv_blend_loop:\ncv_blend_loop:\n"             /* (d, rb, g, n, k) */
	"   mov.l @r15,r3\n   mov.l r8,@-r15\n   mov.l r9,@-r15\n   mov.l r10,@-r15\n   sts.l macl,@-r15\n"
	"   mov.l 9f,r2\n   mov.l 8f,r10\n"
	"   .align 2\n"
	"1: mov.l @r4,r0\n   mov r0,r1\n   and r2,r0\n"          /* red and blue */
	"   mul.l r3,r0\n   shlr8 r1\n   extu.b r1,r1\n"
	"   mov r2,r9\n   not r9,r9\n"
	"   sts macl,r8\n   mul.l r3,r1\n   add r5,r8\n   shlr8 r8\n   and r2,r8\n"
	"   sts macl,r1\n   dt r7\n   add r6,r1\n   and r9,r1\n   extu.w r1,r1\n"
	"   or r1,r8\n   or r10,r8\n   mov.l r8,@r4\n   bf/s 1b\n   add #4,r4\n"
	"   lds.l @r15+,macl\n   mov.l @r15+,r10\n   mov.l @r15+,r9\n   rts\n   mov.l @r15+,r8\n"
	"   .align 2\n8: .long 0xff000000\n9: .long 0x00ff00ff\n");
void cv_blend_loop(uint32_t *d, uint32_t rb, uint32_t g, int n, uint32_t k);

void cv_blend32(uint32_t *d, uint32_t colour, int n, int a)
{
	const unsigned k = a + (a >> 7);
	if (n > 0)
		cv_blend_loop(d, (colour & 0xff00ff) * k, (colour >> 8 & 255) * k, n, 256 - k);
}
#define PREF(p) __asm__ volatile("pref @%0" : : "r"(p))

/* D[i] = S[at >> 16] | set, AT goes on by STEP; all of it >= 0 and in the row */
__asm__(".text\n   .align 5\n   .global _cv_scale32, cv_scale32\n"
	"_cv_scale32:\ncv_scale32:\n"                   /* (d, s, at, step, n, set) */
	"   mov.l @r15,r2\n   mov.l @(4,r15),r3\n   cmp/pl r2\n   bf 2f\n   mov r6,r0\n"
	"1: shlr16 r0\n   add r7,r6\n   shll2 r0\n   dt r2\n   mov.l @(r0,r5),r1\n   mov r6,r0\n"
	"   or r3,r1\n   mov.l r1,@r4\n   bf/s 1b\n   add #4,r4\n"
	"2: rts\n   nop\n");

/* D[i] = S[i] with A = 255 */
void cv_opaque32(uint32_t *d, const uint32_t *s, int n)
{
	const uint32_t o = 0xff000000;

	for (; n > 0 && ((uintptr_t)d & 31) != 0; n--)
		*d++ = *s++ | o;
	for (; n >= 8; n -= 8, d += 8, s += 8) {
		register uint32_t first __asm__("r0") = s[0] | o;
		PREF(s + 16);
		__asm__ volatile("movca.l %1,@%0" : : "r"(d), "z"(first) : "memory");
		d[1] = s[1] | o;
		d[2] = s[2] | o;
		d[3] = s[3] | o;
		d[4] = s[4] | o;
		d[5] = s[5] | o;
		d[6] = s[6] | o;
		d[7] = s[7] | o;
	}
	for (; n > 0; n--)
		*d++ = *s++ | o;
}
#else
void cv_fill32(uint32_t *d, uint32_t v, int n)
{
	while (n-- > 0)
		*d++ = v;
}

void cv_blend32(uint32_t *d, uint32_t colour, int n, int a)
{
	const unsigned k = a + (a >> 7), j = 256 - k;
	const uint32_t rb = (colour & 0xff00ff) * k, g = (colour >> 8 & 255) * k;

	for (; n > 0; n--, d++)
		*d = ((((*d & 0xff00ff) * j + rb) >> 8) & 0xff00ff) | (((*d >> 8 & 255) * j + g) & 0xff00) | 0xff000000;
}
#define PREF(p) (void)(p)

void cv_scale32(uint32_t *d, const uint32_t *s, int at, int step, int n, uint32_t set)
{
	for (; n > 0; n--, at += step)
		*d++ = s[at >> 16] | set;
}

void cv_opaque32(uint32_t *d, const uint32_t *s, int n)
{
	while (n-- > 0)
		*d++ = *s++ | 0xff000000;
}
#endif

/* is AT >> 16 in A - B for all N steps? */
static inline bool within(int at, int step, int n, int a, int b)
{
	const int end = at + step * (n - 1);
	return at >= a << 16 && end >= a << 16 && at >> 16 < b && end >> 16 < b;
}

/* S with A over an opaque pixel */
static inline uint32_t lerp(uint32_t d, uint32_t s, unsigned a)
{
	const unsigned k = a + (a >> 7), j = 256 - k;
	return ((((d & 0xff00ff) * j + (s & 0xff00ff) * k) >> 8) & 0xff00ff) |
		(((d >> 8 & 255) * j + (s >> 8 & 255) * k) & 0xff00) | 0xff000000;
}

/* S with A over any pixel */
static uint32_t over(uint32_t d, uint32_t s, unsigned a)
{
	const unsigned da = d >> 24;
	unsigned o, k, r;
	int c;

	if (likely(da == 255))
		return lerp(d, s, a);
	if (da == 0)
		return (s & 0xffffff) | a << 24;
	o = a + mul8(da, 255 - a);
	k = o != 0 ? (a * 65536u + o / 2) / o : 0;      /* the share of S */
	r = o << 24;
	for (c = 0; c < 24; c += 8) {
		const int x = d >> c & 255, y = s >> c & 255;
		r |= (uint32_t)(x + (((y - x) * (int)k + 32768) >> 16)) << c;
	}
	return r;
}

static int blend_channel(enum cv_op op, int b, int s)
{
	switch (op) {
	case CV_MULTIPLY: return mul8(b, s);
	case CV_SCREEN: return b + s - mul8(b, s);
	case CV_OVERLAY: return b < 128 ? mul8(2 * b, s) : 255 - mul8(2 * (255 - b), 255 - s);
	case CV_HARD: return s < 128 ? mul8(2 * s, b) : 255 - mul8(2 * (255 - s), 255 - b);
	case CV_DARKEN: return b < s ? b : s;
	case CV_LIGHTEN: return b > s ? b : s;
	case CV_DODGE: return b == 0 ? 0 : s == 255 ? 255 : imin(255, b * 255 / (255 - s));
	case CV_BURN: return b == 255 ? 255 : s == 0 ? 0 : 255 - imin(255, (255 - b) * 255 / s);
	case CV_DIFFERENCE: return b > s ? b - s : s - b;
	case CV_EXCLUSION: return b + s - 2 * mul8(b, s);
	case CV_SOFT: {
		const float x = b * (1 / 255.f), y = s * (1 / 255.f);
		const float g = x <= .25f ? ((16 * x - 12) * x + 4) * x : sqrtf(x);
		return (int)((y <= .5f ? x - (1 - 2 * y) * x * (1 - x) : x + (2 * y - 1) * (g - x)) * 255 + .5f);
	}
	default: return s;
	}
}

/* all the rare ways; COV: how much of the result, 0 - 255 */
static uint32_t compose(enum cv_op op, uint32_t d, uint32_t s, unsigned sa, unsigned cov)
{
	const unsigned da = d >> 24;
	unsigned fa, fb, oa, x, r;
	int c;

	if (op >= CV_MULTIPLY) {
		uint32_t m = 0;
		sa = mul8(sa, cov);
		if (sa == 0)
			return d;
		for (c = 0; c < 24; c += 8) {
			const int cs = s >> c & 255, b = blend_channel(op, d >> c & 255, cs);
			m |= (uint32_t)(cs + (int)((b - cs) * (int)da) / 255) << c;
		}
		return over(d, m, sa);
	}
	switch (op) {
	case CV_IN: fa = da; fb = 0; break;
	case CV_OUT: fa = 255 - da; fb = 0; break;
	case CV_ATOP: fa = da; fb = 255 - sa; break;
	case CV_DEST_OVER: fa = 255 - da; fb = 255; break;
	case CV_DEST_IN: fa = 0; fb = sa; break;
	case CV_DEST_OUT: fa = 0; fb = 255 - sa; break;
	case CV_DEST_ATOP: fa = 255 - da; fb = sa; break;
	case CV_LIGHTER: fa = 255; fb = 255; break;
	case CV_COPY: fa = 255; fb = 0; break;
	case CV_XOR: fa = 255 - da; fb = 255 - sa; break;
	default: fa = 255; fb = 255 - sa; break;
	}
	fa = mul8(sa, fa);
	fb = mul8(da, fb);
	if (cov != 255) {
		fa = mul8(fa, cov);
		fb = mul8(fb, cov) + mul8(da, 255 - cov);
	}
	x = fa + fb;
	oa = x > 255 ? 255 : x;
	if (oa == 0)
		return 0;
	r = oa << 24;
	for (c = 0; c < 24; c += 8) {
		const unsigned v = ((s >> c & 255) * fa + (d >> c & 255) * fb + oa / 2) / oa;
		r |= (v > 255 ? 255 : v) << c;
	}
	return r;
}

/******************************************************************************
 * Paints
 ******************************************************************************/

static inline int wrap(int v, int n)
{
	v %= n;
	return v < 0 ? v + n : v;
}

/* the colours of N pixels from X, Y on */
static void fetch(const struct cv_paint *p, int x, int y, int n, uint32_t *out)
{
	float u = p->m[0] * (x + .5f) + p->m[2] * (y + .5f) + p->m[4];
	float v = p->m[1] * (x + .5f) + p->m[3] * (y + .5f) + p->m[5];
	const float du = p->m[0], dv = p->m[1];
	int i;

	switch (p->kind) {
	case CV_COLOUR:
		cv_fill32(out, p->colour, n);
		break;
	case CV_LINEAR:         /* u goes from 0 to 255 */
		for (i = 0; i < n; i++, u += du)
			out[i] = p->ramp[u <= 0 ? 0 : u >= 255 ? 255 : (int)(u + .5f)];
		break;
	case CV_RADIAL:         /* |P - t c| = r0 + t dr, the larger t */
		for (i = 0; i < n; i++, u += du, v += dv) {
			const float b = u * p->cx + v * p->cy + p->r0 * p->dr, c = u * u + v * v - p->r0 * p->r0;
			float t;
			out[i] = 0;
			if (p->a == 0) {
				if (b == 0)
					continue;
				t = c / (2 * b);
			} else {
				float q = b * b - p->a * c, w;
				if (q < 0)
					continue;
				q = sqrtf(q);
				t = (b + q) / p->a;
				w = (b - q) / p->a;
				if (w > t) {
					const float z = t; t = w; w = z;
				}
				if (p->r0 + t * p->dr < 0)
					t = w;
			}
			if (p->r0 + t * p->dr < 0)
				continue;
			t *= 255;
			out[i] = p->ramp[t <= 0 ? 0 : t >= 255 ? 255 : (int)(t + .5f)];
		}
		break;
	case CV_IMAGE: {
		const struct cv_image *im = &p->image;
		const int w = p->x1 - p->x0, h = p->y1 - p->y0;
		if (fabsf(u) < 30000 && fabsf(v) < 30000 && fabsf(u + n * du) < 30000 && fabsf(v + n * dv) < 30000) {
			int fu = (int)floorf(u * 65536), fv = (int)floorf(v * 65536);
			const int gu = (int)(du * 65536), gv = (int)(dv * 65536);
			if (!p->repeat_x && !p->repeat_y && gv == 0) {
				/* a line of the picture, larger or smaller */
				const int row = imin(imax(fv >> 16, p->y0), p->y1 - 1);
				const uint32_t *s = im->px + row * im->stride;
				if (within(fu, gu, n, p->x0, p->x1)) {
					if (gu == 65536 && im->opaque)
						cv_opaque32(out, s + (fu >> 16), n);
					else
						cv_scale32(out, s, fu, gu, n, im->opaque ? 0xff000000 : 0);
					break;
				}
				for (i = 0; i < n; i++, fu += gu)
					out[i] = s[imin(imax(fu >> 16, p->x0), p->x1 - 1)];
			} else if (within(fu, gu, n, p->x0, p->x1) && within(fv, gv, n, p->y0, p->y1)) {
				/* turned, without its edges */
				const int stride = im->stride;
				const uint32_t *s = im->px;
				for (i = 0; i < n; i++, fu += gu, fv += gv)
					out[i] = s[(fv >> 16) * stride + (fu >> 16)];
			} else {
				for (i = 0; i < n; i++, fu += gu, fv += gv) {
					int a = fu >> 16, b = fv >> 16;
					if (p->repeat_x)
						a = p->x0 + ((unsigned)(a - p->x0) < (unsigned)w ? a - p->x0 : wrap(a - p->x0, w));
					else
						a = imin(imax(a, p->x0), p->x1 - 1);
					if (p->repeat_y)
						b = p->y0 + ((unsigned)(b - p->y0) < (unsigned)h ? b - p->y0 : wrap(b - p->y0, h));
					else
						b = imin(imax(b, p->y0), p->y1 - 1);
					out[i] = im->px[b * im->stride + a];
				}
			}
		} else {
			memset(out, 0, n * 4);
			break;
		}
		if (im->opaque)
			for (i = 0; i < n; i++)
				out[i] |= 0xff000000;
		break;
	}
	}
}

/******************************************************************************
 * Rows: all drawing comes here
 ******************************************************************************/

static inline void touched(struct cv *c, int x0, int y0, int x1, int y1)
{
	if (x0 < c->dx0) c->dx0 = x0;
	if (y0 < c->dy0) c->dy0 = y0;
	if (x1 > c->dx1) c->dx1 = x1;
	if (y1 > c->dy1) c->dy1 = y1;
}

/* pictures without anything special */
static void copy_over(uint32_t *d, const uint32_t *s, int n)
{
	for (; n > 0; n--, d++) {
		const uint32_t v = *s++;
		if (((uintptr_t)s & 31) == 0) {
			PREF(s + 8);
			PREF(d + 8);
		}
		const unsigned a = v >> 24;
		if (a == 255)
			*d = v;
		else if (a != 0)
			*d = over(*d, v, a);
	}
}

/* N pixels from X on; COV: for each one, or NULL and ALL for all of them */
static void row(struct cv *c, int y, int x, int n, const uint8_t *cov, int all, const struct cv_paint *paint)
{
	uint32_t part[PART];
	uint8_t masked[PART];

	if (x < c->x0) {
		if (cov != NULL)
			cov += c->x0 - x;
		n -= c->x0 - x;
		x = c->x0;
	}
	if (x + n > c->x1)
		n = c->x1 - x;
	while (n > 0) {
		const int m = n < PART ? n : PART;
		uint32_t *d = c->px + y * c->stride + x;
		const uint8_t *q = cov;
		int i, k = c->alpha;

		if (c->mask != NULL) {
			const uint8_t *w = c->mask + y * c->w + x;
			if (q != NULL)
				for (i = 0; i < m; i++)
					masked[i] = mul8(q[i], w[i]);
			else
				for (i = 0; i < m; i++)
					masked[i] = mul8(all, w[i]);
			q = masked;
		}
		if (paint->kind == CV_COLOUR && c->op == CV_OVER) {
			const uint32_t s = paint->colour;
			const unsigned sa = mul8(s >> 24, k);
			if (q == NULL) {
				const unsigned a = mul8(sa, all);
				if (a == 255) {
					cv_fill32(d, s, m);
				} else if (a != 0) {
					/* stretches of opaque pixels */
					for (i = 0; i < m;) {
						int j = i;
						while (j < m && d[j] >= 0xff000000)
							j++;
						if (j > i)
							cv_blend32(d + i, s, j - i, a);
						for (i = j; i < m && d[i] < 0xff000000; i++)
							d[i] = over(d[i], s, a);
					}
				}
			} else {
				for (i = 0; i < m; i++)
					if (q[i] != 0) {
						const unsigned a = sa == 255 ? q[i] : mul8(sa, q[i]);
						d[i] = a == 255 ? s : over(d[i], s, a);
					}
			}
		} else {
			const uint32_t *s = part;
			if (paint->kind == CV_IMAGE && !paint->image.opaque && paint->m[0] == 1 && paint->m[1] == 0 &&
			    paint->m[3] == 1 && !paint->repeat_x && !paint->repeat_y) {
				const int u = (int)floorf(x + paint->m[4] + .5f), v = (int)floorf(y + paint->m[5] + .5f);
				if (u >= paint->x0 && u + m <= paint->x1 && v >= paint->y0 && v < paint->y1)
					s = paint->image.px + v * paint->image.stride + u;
			}
			if (paint->kind == CV_IMAGE && paint->image.opaque && c->op == CV_OVER && q == NULL && k == 255 && all == 255 &&
			    paint->image.px != c->px) {
				fetch(paint, x, y, m, d);       /* straight there */
				x += m;
				n -= m;
				if (cov != NULL)
					cov += m;
				continue;
			}
			if (s >= c->px && s < c->px + c->h * c->stride) {       /* from itself */
				memcpy(part, s, m * 4);
				s = part;
			} else if (s == part)
				fetch(paint, x, y, m, part);
			if (c->op == CV_OVER) {
				if (q == NULL && k == 255 && all == 255) {
					copy_over(d, s, m);
				} else {
					for (i = 0; i < m; i++) {
						const unsigned a = mul8(mul8(s[i] >> 24, k), q != NULL ? q[i] : all);
						if (a == 255)
							d[i] = s[i];
						else if (a != 0)
							d[i] = over(d[i], s[i], a);
					}
				}
			} else {
				for (i = 0; i < m; i++)
					d[i] = compose(c->op, d[i], s[i], mul8(s[i] >> 24, k), q != NULL ? q[i] : all);
			}
		}
		x += m;
		n -= m;
		if (cov != NULL)
			cov += m;
	}
}

/* these change also what is outside of the area: there the source is empty */
static inline bool wide(enum cv_op op)
{
	return op == CV_COPY || op == CV_IN || op == CV_OUT || op == CV_DEST_IN || op == CV_DEST_ATOP;
}

static void outside(struct cv *c, int y, int x0, int x1)
{
	static const struct cv_paint nothing = { .kind = CV_COLOUR };
	if (x1 > x0)
		row(c, y, x0, x1 - x0, NULL, 255, &nothing);
}

void cv_rect(struct cv *c, int x0, int y0, int x1, int y1, const struct cv_paint *paint)
{
	int y;

	if (wide(c->op)) {
		for (y = c->y0; y < c->y1; y++) {
			const bool in = y >= y0 && y < y1 && x1 > x0;
			outside(c, y, c->x0, in ? imin(x0, c->x1) : c->x1);
			if (in)
				outside(c, y, imax(x1, c->x0), c->x1);
		}
		touched(c, c->x0, c->y0, c->x1, c->y1);
	}
	x0 = imax(x0, c->x0);
	y0 = imax(y0, c->y0);
	x1 = imin(x1, c->x1);
	y1 = imin(y1, c->y1);
	if (x0 >= x1 || y0 >= y1)
		return;
	for (y = y0; y < y1; y++)
		row(c, y, x0, x1 - x0, NULL, 255, paint);
	touched(c, x0, y0, x1, y1);
}

void cv_clear(struct cv *c, int x0, int y0, int x1, int y1)
{
	int x, y;

	x0 = imax(x0, c->x0);
	y0 = imax(y0, c->y0);
	x1 = imin(x1, c->x1);
	y1 = imin(y1, c->y1);
	if (x0 >= x1 || y0 >= y1)
		return;
	for (y = y0; y < y1; y++) {
		uint32_t *d = c->px + y * c->stride;
		if (c->mask == NULL) {
			cv_fill32(d + x0, 0, x1 - x0);
		} else {
			const uint8_t *m = c->mask + y * c->w;
			for (x = x0; x < x1; x++)
				if (m[x] != 0)
					d[x] = (d[x] & 0xffffff) | (uint32_t)mul8(d[x] >> 24, 255 - m[x]) << 24;
		}
	}
	touched(c, x0, y0, x1, y1);
}

void cv_cover(struct cv *c, int x, int y, int w, int h, const uint8_t *cov, int stride, const struct cv_paint *paint)
{
	int i;

	if (wide(c->op))
		for (i = c->y0; i < c->y1; i++) {
			const bool in = i >= y && i < y + h;
			outside(c, i, c->x0, in ? imin(x, c->x1) : c->x1);
			if (in)
				outside(c, i, imax(x + w, c->x0), c->x1);
		}
	for (i = imax(0, c->y0 - y); i < h && y + i < c->y1; i++)
		row(c, y + i, x, w, cov + i * stride, 255, paint);
	touched(c, imax(x, c->x0), imax(y, c->y0), imin(x + w, c->x1), imin(y + h, c->y1));
}

/******************************************************************************
 * Lines
 ******************************************************************************/

void cv_path_clear(struct cv_path *p)
{
	p->n = p->lines = 0;
	p->failed = false;
}

void cv_path_free(struct cv_path *p)
{
	free(p->p);
	free(p->starts);
	free(p->closed);
	memset(p, 0, sizeof(*p));
}

static bool room(struct cv_path *p, int n)
{
	if (p->n + n > p->room) {
		const int r = imax(64, imax(p->n + n, p->room * 2));
		float *q = r > 200000 ? NULL : realloc(p->p, r * 2 * sizeof(*q));
		if (q == NULL) {
			p->failed = true;
			return false;
		}
		p->p = q;
		p->room = r;
	}
	return true;
}

void cv_move(struct cv_path *p, float x, float y)
{
	if (!isfinite(x) || !isfinite(y) || !room(p, 1))
		return;
	if (p->lines > 0 && p->starts[p->lines - 1] == p->n - 1 && !p->closed[p->lines - 1])
		p->n--, p->lines--;     /* the last one was only a point */
	if (p->lines == p->lines_room) {
		const int r = imax(16, p->lines * 2);
		int *s = realloc(p->starts, r * sizeof(*s));
		bool *b;
		if (s != NULL)
			p->starts = s;
		b = realloc(p->closed, r * sizeof(*b));
		if (b != NULL)
			p->closed = b;
		if (s == NULL || b == NULL) {
			p->failed = true;
			return;
		}
		p->lines_room = r;
	}
	p->starts[p->lines] = p->n;
	p->closed[p->lines++] = false;
	p->p[p->n * 2] = x;
	p->p[p->n++ * 2 + 1] = y;
}

void cv_line(struct cv_path *p, float x, float y)
{
	if (!isfinite(x) || !isfinite(y))
		return;
	if (p->lines == 0) {
		cv_move(p, x, y);
		return;
	}
	if (p->closed[p->lines - 1]) {  /* goes on where that one began */
		const float *s = p->p + p->starts[p->lines - 1] * 2;
		cv_move(p, s[0], s[1]);
	}
	if (!room(p, 1) || p->lines == 0)
		return;
	p->p[p->n * 2] = x;
	p->p[p->n++ * 2 + 1] = y;
}

void cv_close(struct cv_path *p)
{
	if (p->lines > 0)
		p->closed[p->lines - 1] = true;
}

bool cv_path_add(struct cv_path *to, const struct cv_path *from, const float m[6])
{
	int i, k;

	for (i = 0; i < from->lines; i++) {
		const int end = i + 1 < from->lines ? from->starts[i + 1] : from->n;
		for (k = from->starts[i]; k < end; k++) {
			const float x = from->p[k * 2], y = from->p[k * 2 + 1];
			(k == from->starts[i] ? cv_move : cv_line)(to, x * m[0] + y * m[2] + m[4], x * m[1] + y * m[3] + m[5]);
		}
		if (from->closed[i])
			cv_close(to);
	}
	return !to->failed;
}

bool cv_invert(const float m[6], float r[6])
{
	const float d = m[0] * m[3] - m[1] * m[2];
	float k;

	if (!(fabsf(d) > 1e-12f) || !isfinite(d))
		return false;
	k = 1 / d;
	r[0] = m[3] * k;
	r[1] = -m[1] * k;
	r[2] = -m[2] * k;
	r[3] = m[0] * k;
	r[4] = (m[2] * m[5] - m[3] * m[4]) * k;
	r[5] = (m[1] * m[4] - m[0] * m[5]) * k;
	return true;
}

/******************************************************************************
 * Areas: four lines in each row, along them exact
 ******************************************************************************/

#define SUB 4
#define UNIT (256 / SUB)

struct edge {
	float x, step;
	int first, last;        /* lines */
	int dir;
};

static int edge_order(const void *a, const void *b)
{
	return ((const struct edge *)a)->first - ((const struct edge *)b)->first;
}

/* calls FLUSH with parts of rows; COV NULL: all ALL */
typedef void row_fn(void *pw, int y, int x, int n, const uint8_t *cov, int all);

/* D: what changes at each place, from LEFT on */
static void cover_row(int16_t *d, int left, int from, int to, row_fn *fn, void *pw, int y)
{
	uint8_t cov[PART];
	int acc = 0, n = 0, x = from;

	while (x < to) {
		int v, e;
		if (d[x] != 0) {
			acc += d[x];
			d[x] = 0;
		}
		v = acc >= 255 ? 255 : acc < 0 ? 0 : acc;
		for (e = x + 1; e < to && d[e] == 0; e++)
			;
		if (e - x >= 6) {
			if (n > 0) {
				fn(pw, y, left + x - n, n, cov, 0);
				n = 0;
			}
			if (v != 0)
				fn(pw, y, left + x, e - x, NULL, v);
			x = e;
			continue;
		}
		for (; x < e; x++) {
			cov[n++] = v;
			if (n == PART) {
				fn(pw, y, left + x + 1 - n, n, cov, 0);
				n = 0;
			}
		}
	}
	if (n > 0)
		fn(pw, y, left + x - n, n, cov, 0);
}

static void scan(const struct cv_path *p, bool evenodd, int cx0, int cy0, int cx1, int cy1, row_fn *fn, void *pw)
{
	struct edge *edges, **active;
	int16_t *diff;
	int i, k, n = 0, used = 0, na = 0, line, last_line = 0, lo, hi;
	const int top = cy0 * SUB, bottom = cy1 * SUB, width = cx1 - cx0;

	if (p->n < 2 || width <= 0)
		return;
	edges = malloc((p->n + 1) * sizeof(*edges));
	active = malloc((p->n + 1) * sizeof(*active));
	diff = calloc(width + 3, sizeof(*diff));
	if (edges == NULL || active == NULL || diff == NULL)
		goto end;
	for (i = 0; i < p->lines; i++) {
		const int from = p->starts[i], end = i + 1 < p->lines ? p->starts[i + 1] : p->n;
		for (k = from; k < end; k++) {
			const float *a = p->p + k * 2, *b = p->p + (k + 1 < end ? k + 1 : from) * 2;
			struct edge *e = &edges[n];
			float y0 = a[1] * SUB, y1 = b[1] * SUB, x0 = a[0], x1 = b[0];
			e->dir = 1;
			if (y0 > y1) {
				float t = y0; y0 = y1; y1 = t;
				t = x0; x0 = x1; x1 = t;
				e->dir = -1;
			}
			if (!(y1 > top) || !(y0 < bottom))
				continue;
			/* a line is met where its middle is */
			e->first = y0 <= top ? top : (int)ceilf(y0 - .5f);
			e->last = y1 >= bottom ? bottom : (int)ceilf(y1 - .5f);
			if (e->first >= e->last)
				continue;
			e->step = (x1 - x0) / (y1 - y0);
			e->x = (x0 + (e->first + .5f - y0) * e->step - cx0) * 256;
			e->step *= 256;
			if (e->last > last_line)
				last_line = e->last;
			n++;
		}
	}
	if (n == 0)
		goto end;
	qsort(edges, n, sizeof(*edges), edge_order);
	lo = width;
	hi = 0;
	for (line = edges[0].first; line < last_line; line++) {
		int wind = 0, start = 0;
		for (i = k = 0; i < na; i++)
			if (active[i]->last > line)
				active[k++] = active[i];
		na = k;
		while (used < n && edges[used].first <= line)
			active[na++] = &edges[used++];
		for (i = 1; i < na; i++) {      /* nearly in order already */
			struct edge *e = active[i];
			for (k = i; k > 0 && active[k - 1]->x > e->x; k--)
				active[k] = active[k - 1];
			active[k] = e;
		}
		for (i = 0; i < na; i++) {
			struct edge *e = active[i];
			const bool was = evenodd ? wind & 1 : wind != 0;
			bool is;
			int x = e->x <= 0 ? 0 : e->x >= width * 256.f ? width * 256 : (int)e->x;
			e->x += e->step;
			wind += e->dir;
			is = evenodd ? wind & 1 : wind != 0;
			if (is && !was) {
				start = x;
			} else if (was && !is && x > start) {
				const int a = start >> 8, b = x >> 8, f = (start & 255) / SUB, g = (x & 255) / SUB;
				diff[a] += UNIT - f;
				diff[a + 1] += f;
				diff[b] -= UNIT - g;
				diff[b + 1] -= g;
				if (a < lo)
					lo = a;
				if (b + 2 > hi)
					hi = b + 2;
			}
		}
		if ((line & (SUB - 1)) == SUB - 1 || line + 1 == last_line) {
			if (hi > lo) {
				cover_row(diff, cx0, lo, imin(hi, width), fn, pw, line / SUB);
				diff[width] = diff[width + 1] = 0;
			}
			lo = width;
			hi = 0;
			if (na == 0 && used < n && edges[used].first > line + 1)
				line = edges[used].first - 1;
		}
	}
end:
	free(edges);
	free(active);
	free(diff);
}

struct filling {
	struct cv *c;
	const struct cv_paint *paint;
	int y, x;               /* wide operations: done up to here */
};

static void fill_row(void *pw, int y, int x, int n, const uint8_t *cov, int all)
{
	struct filling *f = pw;
	row(f->c, y, x, n, cov, all, f->paint);
}

static void fill_row_wide(void *pw, int y, int x, int n, const uint8_t *cov, int all)
{
	struct filling *f = pw;
	while (f->y < y) {
		outside(f->c, f->y++, f->x, f->c->x1);
		f->x = f->c->x0;
	}
	outside(f->c, y, f->x, x);
	row(f->c, y, x, n, cov, all, f->paint);
	f->x = x + n;
}

static bool bounds(const struct cv_path *p, float b[4])
{
	int i;

	if (p->n == 0)
		return false;
	b[0] = b[2] = p->p[0];
	b[1] = b[3] = p->p[1];
	for (i = 1; i < p->n; i++) {
		const float x = p->p[i * 2], y = p->p[i * 2 + 1];
		if (x < b[0]) b[0] = x;
		if (x > b[2]) b[2] = x;
		if (y < b[1]) b[1] = y;
		if (y > b[3]) b[3] = y;
	}
	return true;
}

/* the part of the clip that P can touch */
static bool part_of(const struct cv *c, const struct cv_path *p, int r[4])
{
	float b[4];

	if (!bounds(p, b))
		return false;
	r[0] = b[0] <= c->x0 ? c->x0 : b[0] >= c->x1 ? c->x1 : (int)floorf(b[0]);
	r[1] = b[1] <= c->y0 ? c->y0 : b[1] >= c->y1 ? c->y1 : (int)floorf(b[1]);
	r[2] = b[2] >= c->x1 ? c->x1 : b[2] <= c->x0 ? c->x0 : (int)ceilf(b[2]);
	r[3] = b[3] >= c->y1 ? c->y1 : b[3] <= c->y0 ? c->y0 : (int)ceilf(b[3]);
	return r[0] < r[2] && r[1] < r[3];
}

void cv_fill(struct cv *c, const struct cv_path *p, bool evenodd, const struct cv_paint *paint)
{
	struct filling f = { c, paint, c->y0, c->x0 };
	int r[4];
	const bool any = part_of(c, p, r);

	if (any)
		scan(p, evenodd, r[0], r[1], r[2], r[3], wide(c->op) ? fill_row_wide : fill_row, &f);
	if (wide(c->op)) {
		for (; f.y < c->y1; f.y++, f.x = c->x0)
			outside(c, f.y, f.x, c->x1);
		touched(c, c->x0, c->y0, c->x1, c->y1);
	} else if (any)
		touched(c, r[0], r[1], r[2], r[3]);
}

struct clipping {
	struct cv *c;
	uint8_t *to;
};

static void clip_row(void *pw, int y, int x, int n, const uint8_t *cov, int all)
{
	struct clipping *f = pw;
	uint8_t *d = f->to + y * f->c->w + x;
	const uint8_t *m = f->c->mask != NULL ? f->c->mask + y * f->c->w + x : NULL;
	int i;

	for (i = 0; i < n; i++) {
		const unsigned v = cov != NULL ? cov[i] : all;
		d[i] = m != NULL ? mul8(v, m[i]) : v;
	}
}

void cv_clip(struct cv *c, const struct cv_path *p, bool evenodd, uint8_t *mask)
{
	struct clipping f = { c, mask };
	int r[4];

	memset(mask, 0, c->w * c->h);
	if (part_of(c, p, r)) {
		scan(p, evenodd, r[0], r[1], r[2], r[3], clip_row, &f);
		c->x0 = r[0], c->y0 = r[1], c->x1 = r[2], c->y1 = r[3];
	} else {
		c->x1 = c->x0;
		c->y1 = c->y0;
	}
	c->mask = mask;
}

bool cv_inside(const struct cv_path *p, bool evenodd, float x, float y)
{
	int i, k, wind = 0;

	for (i = 0; i < p->lines; i++) {
		const int from = p->starts[i], end = i + 1 < p->lines ? p->starts[i + 1] : p->n;
		for (k = from; k < end; k++) {
			const float *a = p->p + k * 2, *b = p->p + (k + 1 < end ? k + 1 : from) * 2;
			if ((a[1] <= y) != (b[1] <= y) &&
			    a[0] + (y - a[1]) * (b[0] - a[0]) / (b[1] - a[1]) > x)
				wind += a[1] <= y ? 1 : -1;
		}
	}
	return evenodd ? wind & 1 : wind != 0;
}

/******************************************************************************
 * Outlines: a piece for each line, each corner and each end, all turning the
 * same way, so that together they are one area
 ******************************************************************************/

struct outline {
	struct cv_path *out;
	const float *m;
	const struct cv_pen *pen;
	float r, round;         /* half of the width, angle of a step */
};

static void piece(struct outline *o, const float *p, int n)
{
	const float *m = o->m;
	float q[2 * 40], area = 0;
	int i;

	for (i = 0; i < n; i++) {
		q[i * 2] = p[i * 2] * m[0] + p[i * 2 + 1] * m[2] + m[4];
		q[i * 2 + 1] = p[i * 2] * m[1] + p[i * 2 + 1] * m[3] + m[5];
	}
	for (i = 0; i < n; i++) {
		const int k = i + 1 < n ? i + 1 : 0;
		area += q[i * 2] * q[k * 2 + 1] - q[k * 2] * q[i * 2 + 1];
	}
	for (i = 0; i < n; i++) {
		const int k = area < 0 ? n - 1 - i : i;
		(i == 0 ? cv_move : cv_line)(o->out, q[k * 2], q[k * 2 + 1]);
	}
	cv_close(o->out);
}

static void dot(struct outline *o, float x, float y)
{
	float p[2 * 40];
	int i, n = (int)(2 * (float)M_PI / o->round) + 1;

	n = n < 6 ? 6 : n > 40 ? 40 : n;
	for (i = 0; i < n; i++) {
		const float a = i * (2 * (float)M_PI / n);
		p[i * 2] = x + cosf(a) * o->r;
		p[i * 2 + 1] = y + sinf(a) * o->r;
	}
	piece(o, p, n);
}

/* U, V: directions before and after */
static void corner(struct outline *o, float x, float y, float ux, float uy, float vx, float vy)
{
	const float cross = ux * vy - uy * vx, dot_ = ux * vx + uy * vy, r = cross > 0 ? o->r : -o->r;
	float p[8] = { x, y, x + uy * r, y - ux * r };

	if (fabsf(cross) < 1e-4f && dot_ > 0)
		return;
	if (o->pen->join == CV_JOIN_ROUND) {
		if (o->r > .4f)
			dot(o, x, y);
		return;
	}
	if (o->pen->join == CV_JOIN_MITER && dot_ > -.9999f) {
		/* 1 / sin(half of the angle)^2 = 2 / (1 + dot) */
		const float k = 2 / (1 + dot_);
		if (k <= o->pen->miter * o->pen->miter) {
			p[4] = x + (uy + vy) * r * k * .5f;
			p[5] = y - (ux + vx) * r * k * .5f;
			p[6] = x + vy * r;
			p[7] = y - vx * r;
			piece(o, p, 4);
			return;
		}
	}
	p[4] = x + vy * r;
	p[5] = y - vx * r;
	piece(o, p, 3);
}

/* a line of N points; its corners and ends */
static void outline(struct outline *o, const float *p, int n, bool closed)
{
	float first[2] = { 0 }, u[2] = { 0 };
	int i, k = 0;
	const float r = o->r;

	for (i = 0; i + 1 < n + closed; i++) {
		const float *a = p + i * 2, *b = p + (i + 1 < n ? i + 1 : 0) * 2;
		float dx = b[0] - a[0], dy = b[1] - a[1], l = dx * dx + dy * dy, x0 = a[0], y0 = a[1], x1 = b[0], y1 = b[1];
		if (!(l > 1e-10f))
			continue;
		l = 1 / sqrtf(l);
		dx *= l;
		dy *= l;
		if (k == 0)
			first[0] = dx, first[1] = dy;
		else
			corner(o, x0, y0, u[0], u[1], dx, dy);
		if (!closed && o->pen->cap == CV_SQUARE) {
			if (k == 0)
				x0 -= dx * r, y0 -= dy * r;
			if (i + 2 == n)
				x1 += dx * r, y1 += dy * r;
		}
		{
			const float q[8] = { x0 + dy * r, y0 - dx * r, x1 + dy * r, y1 - dx * r,
					     x1 - dy * r, y1 + dx * r, x0 - dy * r, y0 + dx * r };
			piece(o, q, 4);
		}
		u[0] = dx;
		u[1] = dy;
		k++;
	}
	if (k == 0) {           /* only a point */
		if (o->pen->cap == CV_ROUND)
			dot(o, p[0], p[1]);
		else if (o->pen->cap == CV_SQUARE) {
			const float q[8] = { p[0] - r, p[1] - r, p[0] + r, p[1] - r, p[0] + r, p[1] + r, p[0] - r, p[1] + r };
			piece(o, q, 4);
		}
		return;
	}
	if (closed)
		corner(o, p[0], p[1], u[0], u[1], first[0], first[1]);
	else if (o->pen->cap == CV_ROUND) {
		dot(o, p[0], p[1]);
		dot(o, p[n * 2 - 2], p[n * 2 - 1]);
	}
}

void cv_stroke(const struct cv_path *p, const struct cv_pen *pen, const float m[6], struct cv_path *out)
{
	struct outline o = { out, m, pen, pen->width / 2, 1 };
	const float scale = sqrtf(fabsf(m[0] * m[3] - m[1] * m[2]));
	float pixels = o.r * scale, total = 0;
	int i, k;

	if (pixels > .01f && pixels < .5f && scale > 0) {
		/* thinner than a pixel: not less than half of one, so that it can be seen */
		if (pixels < .25f)
			o.r = .25f / scale, pixels = .25f;
	}
	if (pixels > 0)
		o.round = 2 * acosf(imax(0, (int)(1000 - 150 / pixels)) / 1000.f);
	if (!(o.round > .15f))
		o.round = .15f;
	for (k = 0; k < pen->dashes; k++)
		total += pen->dash[k];
	for (i = 0; i < p->lines; i++) {
		const int from = p->starts[i], end = i + 1 < p->lines ? p->starts[i + 1] : p->n;
		const float *q = p->p + from * 2;
		const int n = end - from;
		if (!(total > 0) || !isfinite(total)) {
			if (n > 1 || p->closed[i])
				outline(&o, q, n, p->closed[i] && n > 1);
			continue;
		}
		{       /* dashes: each is a line of its own */
			struct cv_path part = { 0 };
			float left, at = fmodf(pen->dash_at, total * (pen->dashes & 1 ? 2 : 1));
			int d = 0, pieces = 0;
			bool on = true;
			if (at < 0)
				at += total * (pen->dashes & 1 ? 2 : 1);
			while (at >= pen->dash[d]) {
				at -= pen->dash[d];
				d = d + 1 < pen->dashes ? d + 1 : 0;
				on = !on;
			}
			left = pen->dash[d] - at;
			if (on)
				cv_move(&part, q[0], q[1]);
			for (k = 0; k + 1 < n + p->closed[i] && pieces < 4000; k++) {
				const float *a = q + k * 2, *b = q + (k + 1 < n ? k + 1 : 0) * 2;
				const float dx = b[0] - a[0], dy = b[1] - a[1], l = sqrtf(dx * dx + dy * dy);
				float done = 0;
				while (l - done > left && pieces < 4000) {
					done += left;
					if (on) {
						cv_line(&part, a[0] + dx * done / l, a[1] + dy * done / l);
						outline(&o, part.p, part.n, false);
						pieces++;
						cv_path_clear(&part);
					} else
						cv_move(&part, a[0] + dx * done / l, a[1] + dy * done / l);
					on = !on;
					d = d + 1 < pen->dashes ? d + 1 : 0;
					left = pen->dash[d];
				}
				left -= l - done;
				if (on)
					cv_line(&part, b[0], b[1]);
			}
			if (on && part.n > 1)
				outline(&o, part.p, part.n, false);
			cv_path_free(&part);
		}
	}
}

/******************************************************************************
 * Pictures and gradients
 ******************************************************************************/

void cv_draw(struct cv *c, const struct cv_image *im, float sx, float sy, float sw, float sh, const float m[6])
{
	/* from the picture to the canvas */
	const float a[6] = { m[0] / sw, m[1] / sw, m[2] / sh, m[3] / sh,
		m[4] - (m[0] * sx / sw + m[2] * sy / sh), m[5] - (m[1] * sx / sw + m[3] * sy / sh) };
	struct cv_paint p = { .kind = CV_IMAGE, .image = *im };

	p.x0 = imax(0, (int)floorf(sx + .001f));
	p.y0 = imax(0, (int)floorf(sy + .001f));
	p.x1 = imin(im->w, (int)ceilf(sx + sw - .001f));
	p.y1 = imin(im->h, (int)ceilf(sy + sh - .001f));
	if (p.x0 >= p.x1 || p.y0 >= p.y1 || !cv_invert(a, p.m))
		return;
	if (m[1] == 0 && m[2] == 0) {
		float x0 = m[4], x1 = m[4] + m[0], y0 = m[5], y1 = m[5] + m[3];
		if (x0 > x1) { const float t = x0; x0 = x1; x1 = t; }
		if (y0 > y1) { const float t = y0; y0 = y1; y1 = t; }
		if (x0 < c->x0 - 1) x0 = c->x0 - 1;
		if (y0 < c->y0 - 1) y0 = c->y0 - 1;
		if (x1 > c->x1 + 1) x1 = c->x1 + 1;
		if (y1 > c->y1 + 1) y1 = c->y1 + 1;
		if (m[0] == sw && m[3] == sh) {         /* as large as it is: to whole pixels */
			p.m[0] = p.m[3] = 1;
			p.m[4] = -floorf(a[4] + .5f);
			p.m[5] = -floorf(a[5] + .5f);
		}
		cv_rect(c, (int)floorf(x0 + .5f), (int)floorf(y0 + .5f), (int)floorf(x1 + .5f), (int)floorf(y1 + .5f), &p);
		return;
	}
	{
		float q[8] = { m[4], m[5], m[4] + m[0], m[5] + m[1], m[4] + m[0] + m[2], m[5] + m[1] + m[3], m[4] + m[2], m[5] + m[3] };
		int start = 0;
		bool closed = true;
		const struct cv_path path = { q, 4, 4, &start, &closed, 1, 1, false };
		cv_fill(c, &path, false, &p);
	}
}

void cv_ramp(uint32_t ramp[256], const float *at, const uint32_t *colour, int n)
{
	int i, k = 0, c;

	for (i = 0; i < 256; i++) {
		const float t = i * (1 / 255.f);
		if (n == 0) {
			ramp[i] = 0;
			continue;
		}
		while (k < n && at[k] <= t)
			k++;
		if (k == 0 || k == n) {
			ramp[i] = colour[k == 0 ? 0 : n - 1];
		} else {
			const float f = (t - at[k - 1]) / (at[k] - at[k - 1]);
			uint32_t r = 0;
			for (c = 0; c < 32; c += 8) {
				const int a = colour[k - 1] >> c & 255, b = colour[k] >> c & 255;
				r |= (uint32_t)(int)(a + (b - a) * f + .5f) << c;
			}
			ramp[i] = r;
		}
	}
}
