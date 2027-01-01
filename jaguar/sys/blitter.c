/* The blitter. blit_any does everything a pixel at a time, after the "fast" blitter of Virtual Jaguar; what programs do all day has
 * paths of its own in front of it. GPL v3 or later. */
#include "jag.h"
#include <stdlib.h>

u32 blreg[0x28]; u32 blit_cost; struct BlitStats blit_stats;
enum { A1BASE, A1FLAGS, A1CLIP, A1PIXEL, A1STEP, A1FSTEP, A1FPIXEL, A1INC, A1FINC, A2BASE, A2FLAGS, A2MASK, A2PIXEL, A2STEP, CMD, COUNT,
	SRCD, DSTD = 0x12, DSTZ = 0x14, SRCZ = 0x16, SRCZF = 0x18, PATD = 0x1A, IINC = 0x1C, ZINC = 0x1D };
enum { SRCEN = 1, SRCENZ = 2, SRCENX = 4, DSTEN = 8, DSTENZ = 0x10, DSTWRZ = 0x20, CLIP = 0x40, UPDA1F = 0x100, UPDA1 = 0x200, UPDA2 = 0x400, DSTA2 = 0x800, GOURD = 0x1000, GOURZ = 0x2000,
	TOPBEN = 0x4000, TOPNEN = 0x8000, PATDSEL = 0x10000, ADDDSEL = 0x20000, ZLESS = 0x40000, ZEQUAL = 0x80000, ZMORE = 0x100000, CMPDST = 0x2000000, BCOMP = 0x4000000, DCOMP = 0x8000000,
	BKGWR = 0x10000000, SRCSHADE = 0x40000000 };
#define LFU(c) ((c) >> 21 & 15)

typedef struct {
	u32 base; int bpp, pitch, zoff, width, phrase;    /* bpp: as log2 */
	s32 x, y, dx, dy, sx, sy;                         /* 16.16: where, for the next pixel, for the next line */
	u32 mx, my;
} Side;

static u32 offset(const Side *s, int per) {                   /* of the pixel in pixels, for sizes of 8 bits and more: per - 1 in a phrase */
	u32 x = (u32)s->x >> 16, y = (u32)s->y >> 16;
	return (y * s->width + (x & ~per)) * s->pitch + (x & per);
}
static u32 pix_read(const Side *s) {
	switch (s->bpp) {
	case 3: return bus_r8(s->base + offset(s, 7), BLIT);
	case 4: return bus_r16(s->base + offset(s, 3) * 2, BLIT);
	case 5: return bus_r32(s->base + offset(s, 1) * 4, BLIT);
	default: {
		int k = 3 - s->bpp; u32 x = (u32)s->x >> 16, y = (u32)s->y >> 16, b = x >> k;
		u32 a = s->base + ((y * s->width >> k) + (b & ~7u)) * s->pitch + (b & 7);
		return bus_r8(a, BLIT) >> ((~x & ((1 << k) - 1)) << s->bpp) & ((1 << (1 << s->bpp)) - 1); }
	}
}
static void pix_write(const Side *s, u32 v) {
	switch (s->bpp) {
	case 3: bus_w8(s->base + offset(s, 7), v, BLIT); break;
	case 4: bus_w16(s->base + offset(s, 3) * 2, v, BLIT); break;
	case 5: bus_w32(s->base + offset(s, 1) * 4, v, BLIT); break;
	default: {
		int k = 3 - s->bpp; u32 x = (u32)s->x >> 16, y = (u32)s->y >> 16, b = x >> k;
		u32 a = s->base + ((y * s->width >> k) + (b & ~7u)) * s->pitch + (b & 7), sh = (~x & ((1 << k) - 1)) << s->bpp, m = (1 << (1 << s->bpp)) - 1;
		bus_w8(a, (bus_r8(a, BLIT) & ~(m << sh)) | (v & m) << sh, BLIT); }
	}
}
static u32 z_at(const Side *s) { return s->bpp == 5 ? s->base + (offset(s, 1) + s->zoff * 2) * 4 : s->base + (offset(s, 3) + s->zoff * 4) * 2; }
static u32 z_read(const Side *s) { return s->bpp == 5 ? bus_r32(z_at(s), BLIT) : bus_r16(z_at(s), BLIT); }
static void z_write(const Side *s, u32 v) { if (s->bpp == 5) bus_w32(z_at(s), v, BLIT); else bus_w16(z_at(s), v, BLIT); }
/* a pixel out of a register of 64 bits */
static u32 reg_pix(int r, const Side *s) {
	u32 x = (u32)s->x >> 16; int b = s->bpp;
	if (!s->phrase) return b >= 5 ? blreg[r + 1] : blreg[r + 1] & ((1u << (1 << b)) - 1);
	x &= (64 >> b) - 1;
	u32 v = blreg[r + (x >> (5 - b))];
	return b >= 5 ? v : v >> (((32 >> b) - 1 - (x & ((32 >> b) - 1))) << b) & ((1u << (1 << b)) - 1);
}
static inline int clamp(int v, int top) { return v < 0 ? 0 : v > top ? top : v; }
/* source and destination added: 16 bits, intensity and both parts of the colour each for itself */
static inline u32 sum16(u32 c, u32 sv, u32 dv) {
	u32 w = (sv & 0xFF) + (dv & 0xFF);
	if (!(c & TOPBEN)) w = clamp((s8)sv + (int)(dv & 0xFF), 255);
	w |= (sv & 0xF00) + (dv & 0xF00); if (!(c & TOPNEN) && w > 0xFFF) w &= 0xFFF;
	return w | ((sv & 0xF000) + (dv & 0xF000));
}
static inline u32 sum(u32 c, u32 sv, u32 dv, int wide) { return wide ? sum16(c, sv >> 16, dv >> 16) << 16 | (sum16(c, sv & 0xFFFF, dv & 0xFFFF) & 0xFFFF) : sum16(c, sv, dv); }

static struct { s32 i[4], c[4], ia, ca; u32 z[4]; s32 za; } sh;
static u32 z_add(u32 z, s32 by) { u32 r = z + by; return by >= 0 && r < z ? 0xFFFFFFFF : by < 0 && r > z ? 0 : r; }
static void shade_next(u32 c, int v) {
	if (c & GOURZ) sh.z[v] = z_add(sh.z[v], sh.za);
	if (c & (GOURD | SRCSHADE)) { sh.i[v] = clamp(sh.i[v] + sh.ia, 0xFFFFFF); sh.c[v] = clamp(sh.c[v] + sh.ca, 255); }
}
static void shade_set(void) {
	for (int k = 0; k < 4; k++) {
		int w = k < 2, s = k & 1 ? 16 : 0;
		u32 p = blreg[PATD + w] >> s, q = blreg[SRCD + w] >> s;
		sh.c[k] = p >> 8 & 255; sh.i[k] = (p & 255) << 16 | (q & 0xFFFF);
		sh.z[k] = (blreg[SRCZ + w] >> s) << 16 | (blreg[SRCZF + w] >> s & 0xFFFF);
	}
	sh.ia = (s32)(blreg[IINC] << 8) >> 8; sh.ca = (s8)(blreg[IINC] >> 24); sh.za = blreg[ZINC];
}

#ifdef SLOW
static u32 *slow_now;
void blit_slow(int x, void *p) { struct { u32 c, f, n, px; } *w = p; for (int i = 0; i < 4096; i++) if (w[i].px > 1) fprintf(stderr, "SLOW %08X %04X %u %u\n", w[i].c, w[i].f, w[i].n, w[i].px); }
#endif
static void blit_any(u32 c, Side *a1, Side *a2, int n, int lines) {
#ifdef SLOW
	*slow_now += n * lines;
#endif
	Side *s = c & DSTA2 ? a1 : a2, *d = c & DSTA2 ? a2 : a1;
	int bits = 1 << s->bpp, lane = 0; s32 phrase = 0;
	int clipx = blreg[A1CLIP] & 0x7FFF, clipy = blreg[A1CLIP] >> 16 & 0x7FFF, shaded = c & (GOURD | SRCSHADE | GOURZ);
	while (lines--) {
		u32 s1 = a1->x, s2 = a2->x, bit = c & BCOMP && c & SRCENX && n < bits ? bits - n : 0;
		for (int left = n; left--; ) {
			u32 sv, sz = 0, dv, dz, w = 0; int no = 0;
			if (d->phrase && shaded) { lane = 3 - ((d->x >> 16) & 3); phrase = d->x >> 18; }
			if (c & (SRCEN | SRCENX)) { sv = pix_read(s); if (c & SRCENZ) sz = z_read(s); else if (c & (PATDSEL | TOPBEN | TOPNEN | DSTWRZ)) sz = reg_pix(SRCZ, d); }
			else { sv = reg_pix(SRCD, c & BCOMP ? s : d); if (c & (PATDSEL | TOPBEN | TOPNEN | DSTWRZ)) sz = reg_pix(SRCZ, d); }
			dv = c & DSTEN ? pix_read(d) : reg_pix(DSTD, d);
			dz = c & DSTENZ ? z_read(d) : reg_pix(DSTZ, d);
			if (c & GOURZ) sz = sh.z[lane] >> 16;
			if ((c & ZLESS && sz < dz) || (c & ZEQUAL && sz == dz) || (c & ZMORE && sz > dz)) no = 1;
			if (c & (DCOMP | BCOMP)) {
				if (c & BCOMP) { sv = sv >> (~bit & (bits - 1)) & 1; bit++; }
				if (!(c & CMPDST)) { if (c & BCOMP ? !sv : sv == reg_pix(PATD, c & SRCEN ? s : d)) no = 1; }
				else if (dv == reg_pix(PATD, d)) no = 1;
			}
			if (c & CLIP && ((u32)(a1->x >> 16) >= (u32)clipx || (u32)(a1->y >> 16) >= (u32)clipy)) no = 1;
			if (!no) {
				if (c & PATDSEL) w = reg_pix(PATD, d);
				else if (c & ADDDSEL) w = sum(c, sv, dv, d->bpp == 5);
				else { int f = LFU(c); if (f & 1) w |= ~sv & ~dv; if (f & 2) w |= ~sv & dv; if (f & 4) w |= sv & ~dv; if (f & 8) w |= sv & dv; }
				if (c & GOURD) w = sh.c[lane] << 8 | sh.i[lane] >> 16;
				if (c & SRCSHADE) w = (sv & 0xFF00) | clamp((sv & 255) + (sh.ia >> 16), 255);
			} else { w = dv; sz = dz; }
			if (c & BKGWR || !no) { pix_write(d, w); if (c & DSTWRZ) z_write(d, sz); }
			if (!(c & BCOMP)) { a1->x += a1->dx; a1->y += a1->dy; a2->x = (a2->x + a2->dx) & a2->mx; a2->y = (a2->y + a2->dy) & a2->my; }
			else {
				a1->y += a1->dy; a2->y = (a2->y + a2->dy) & a2->my;
				if (d == a1) { a1->x += a1->dx; if (!(bit % bits)) a2->x = (a2->x + a2->dx) & a2->mx; }
				else { a2->x = (a2->x + a2->dx) & a2->mx; if (!(bit % bits)) a1->x += a1->dx; }
			}
			if (shaded) {
				if (!d->phrase) shade_next(c, lane);
				else if (!left || d->x >> 18 != phrase) for (int v = 0; v < 4; v++) shade_next(c, v);
			}
		}
		/* a phrase at a time ends at the next phrase, with both sides in step */
		if (a1->phrase) { s32 m = ((64 >> a1->bpp) - 1) << 16; if (a2->phrase && d == a2) a1->x += s2 & m; a1->x = (a1->x + m) & ~m; }
		if (a2->phrase) { s32 m = ((64 >> a2->bpp) - 1) << 16; if (a1->phrase && d == a1) a2->x += s1 & m; a2->x = (a2->x + m) & ~m; }
		a1->x += a1->sx; a1->y += a1->sy; a2->x += a2->sx; a2->y += a2->sy;
	}
}

/* ---- the usual jobs. Lines that lie in one piece of memory */
static u8 *room(u32 a, u32 bytes, int write) {
	a &= 0xFFFFFF;
	if (a + bytes <= RAM_SIZE) return jag_ram + a;
	if (!write && a >= 0x800000 && a - 0x800000 + bytes <= jag_rom_size) return jag_rom + a - 0x800000;
	const u32 g = a - ((a & 0xFF8000) == 0xF08000 ? 0xF0B000 : 0xF03000);
	if (g + bytes <= 0x1000 && g < 0x1000) return gpu.ram + g;
	if (a >= 0xF1B000 && a + bytes <= 0xF1D000) return dsp.ram + a - 0xF1B000;
	return NULL;
}
static void wrote(u32 a, u32 bytes) {
	a &= 0xFFFFFF; if (a < RAM_SIZE) { cpu_code_changed(a, bytes); return; }
	if (a >= 0xF10000) risc_code_changed(&dsp, a - 0xF1B000, bytes); else risc_code_changed(&gpu, (a & 0x7FFF) - 0x3000, bytes);
}
/* how many units lie behind the start of a side in one piece of memory; *p: where */
static u32 piece(const Side *s, int b, int write, u8 **p) {
	const u32 a = s->base & 0xFFFFFF; u32 end = 0;
	if (a < RAM_SIZE) end = RAM_SIZE; else if (a < 0x800000) { *p = NULL; return write ? (0x800000 - a) >> b : 0; }
	else if (!write && a - 0x800000 < jag_rom_size) end = 0x800000 + jag_rom_size;
	else if (a >= 0xF03000 && a < 0xF04000) end = 0xF04000; else if (a >= 0xF0B000 && a < 0xF0C000) end = 0xF0C000; else if (a >= 0xF1B000 && a < 0xF1D000) end = 0xF1D000;
	*p = end ? room(a, 8, write) : NULL; return *p ? (end - a) >> b : 0;
}
/* x and y of a side for a line of n pixels, one after the other: the address of the first, 0 when the line has gaps or leaves its memory */
static u8 *straight(const Side *s, int n, int write, u32 *at) {
	int b = s->bpp - 3; u32 x = (u32)s->x >> 16, per = (8 >> b) - 1;
	if (s->dx != 0x10000 || s->dy || x + n > 0x10000 || (s->pitch != 1 && (x & per) + n > per + 1)) return NULL;
	*at = s->base + (offset(s, per) << b);
	return room(*at, n << b, write);
}
static void after(Side *a1, Side *a2, int n, int d1) {        /* what blit_any does at the end of a line */
	u32 s1 = a1->x, s2 = a2->x;
	a1->x += a1->dx * n; a1->y += a1->dy * n; a2->x = (a2->x + a2->dx * n) & a2->mx; a2->y = (a2->y + a2->dy * n) & a2->my;
	if (a1->phrase) { s32 m = ((64 >> a1->bpp) - 1) << 16; if (a2->phrase && !d1) a1->x += s2 & m; a1->x = (a1->x + m) & ~m; }
	if (a2->phrase) { s32 m = ((64 >> a2->bpp) - 1) << 16; if (a1->phrase && d1) a2->x += s1 & m; a2->x = (a2->x + m) & ~m; }
	a1->x += a1->sx; a1->y += a1->sy; a2->x += a2->sx; a2->y += a2->sy;
}
#define BYTE(p, a) (p)[(a) ^ 1]
static void fill_line(u8 *p, u32 a, int b, const Side *d, int n) {      /* p + a - a0: see straight; a is only needed for its low bit */
	Side q = *d;
	if (b == 1) {
		u16 *o = (u16 *)p;
		if (!d->phrase || (blreg[PATD] == blreg[PATD + 1] && blreg[PATD] >> 16 == (blreg[PATD] & 0xFFFF))) {
			u32 v = blreg[PATD + 1] & 0xFFFF; v |= v << 16;
			if (n && (uintptr_t)o & 2) { *o++ = v; n--; }
			a32 *l = (a32 *)o; for (; n >= 8; n -= 8, l += 4) l[0] = l[1] = l[2] = l[3] = v;
			for (; n >= 2; n -= 2) *l++ = v;
			if (n) *(u16 *)l = v;
		} else for (; n--; q.x += 0x10000) *o++ = reg_pix(PATD, &q);
	} else if (b == 2) {
		for (a32 *l = (a32 *)p; n--; q.x += 0x10000) *l++ = swap16(reg_pix(PATD, &q));
	} else {
		u8 *base = p - (a & 1); a &= 1;
		if (!d->phrase || (blreg[PATD] == blreg[PATD + 1] && blreg[PATD] == (blreg[PATD] & 255) * 0x01010101u)) {
			int v = blreg[PATD + 1] & 255;
			if (n && a) { BYTE(base, a) = v; a++; n--; }
			memset(base + a, v, n & ~1); a += n & ~1; if (n & 1) BYTE(base, a) = v;
		} else for (; n--; q.x += 0x10000, a++) BYTE(base, a) = reg_pix(PATD, &q);
	}
}
static void copy_line(u8 *to, u32 ta, const u8 *from, u32 fa, int b, int n) {
	if (b == 1) {
		u16 *o = (u16 *)to; const u16 *i = (const u16 *)from;
		if (o > i && o < i + n) { while (n--) *o++ = *i++; return; }     /* repeats itself, as the pixels would */
		if (n && (uintptr_t)o & 2) { *o++ = *i++; n--; }
		if (!((uintptr_t)i & 2)) { a32 *x = (a32 *)o; const a32 *y = (const a32 *)i; for (; n >= 8; n -= 8, x += 4, y += 4) { u32 p = y[0], q = y[1], r = y[2], s = y[3]; x[0] = p; x[1] = q; x[2] = r; x[3] = s; } o = (u16 *)x; i = (const u16 *)y; }
		else { a32 *x = (a32 *)o; for (; n >= 2; n -= 2, i += 2) *x++ = i[0] | i[1] << 16; o = (u16 *)x; }
		while (n--) *o++ = *i++;
	} else if (b == 2) { a32 *o = (a32 *)to; const a32 *i = (const a32 *)from; while (n--) *o++ = *i++; }
	else {
		to -= ta & 1; from -= fa & 1; ta &= 1; fa &= 1;
		if (ta == fa && (to + n < from || from + n < to)) {
			if (n && ta) { to[0] = from[0]; ta = fa = 2; n--; }
			memcpy(to + ta, from + fa, n & ~1); ta += n & ~1; fa += n & ~1; if (n & 1) BYTE(to, ta) = BYTE(from, fa);
		} else while (n--) { BYTE(to, ta) = BYTE(from, fa); ta++; fa++; }
	}
}
/* A line filled out of a register, 64 bits at a time, any size of pixel, with depth between them or without. 0: not here */
static int fill_phrases(const Side *d, int n, u32 v0, u32 v1, int depth) {
	const int bits = 1 << d->bpp, ps = 6 - d->bpp, per = (1 << ps) - 1, k = 3 - d->bpp; u32 x = (u32)d->x >> 16, y = (u32)d->y >> 16;
	if (d->dx != 0x10000 || d->dy || x + n > 0x10000 || !n) return 0;
	const u32 row = k >= 0 ? y * d->width >> k : y * d->width << -k, step = 8 * d->pitch;        /* in bytes */
	u32 at = (row + (x >> ps) * 8) * d->pitch, count = ((x & per) + n + per) >> ps; at += d->base;
	if (at & 3) return 0;
	u8 *m = room(at, (count - 1) * step + 8 + (depth ? d->zoff * 8 : 0), 1); if (!m) return 0;
	int from = (x & per) * bits, left = n; const u32 z0 = blreg[SRCZ], z1 = blreg[SRCZ + 1]; const int zo = d->zoff * 2;
	v0 = swap16(v0); v1 = swap16(v1); const u32 zz0 = swap16(depth & 2 ? z0 : z1 << 16 | (z1 & 0xFFFF)), zz1 = swap16(depth & 2 ? z1 : z1 << 16 | (z1 & 0xFFFF));
	for (u8 *p = m; left > 0; p += step) {
		a32 *q = (a32 *)p; int to = from + left * bits; if (to > 64) to = 64; left -= (to - from) >> d->bpp;
		if (from == 0 && to == 64) {
			if (!depth && step == 8) { do { q[0] = v0; q[1] = v1; q += 2; left -= per + 1; } while (left >= 0); left += per + 1; p = (u8 *)q - 8; if (left == per + 1) left = 0; from = 0; continue; }
			q[0] = v0; q[1] = v1; if (depth) { q[zo] = zz0; q[zo + 1] = zz1; }
		} else {
			u32 a = from < 32 ? 0xFFFFFFFF >> from : 0, b = from < 32 ? 0xFFFFFFFF : 0xFFFFFFFF >> (from - 32);
			if (to < 32) a &= ~(0xFFFFFFFF >> to), b = 0; else if (to < 64) b &= ~(to == 32 ? 0xFFFFFFFF : 0xFFFFFFFF >> (to - 32));
			a = swap16(a); b = swap16(b);
			q[0] = (q[0] & ~a) | (v0 & a); q[1] = (q[1] & ~b) | (v1 & b);
			if (depth) { q[zo] = (q[zo] & ~a) | (zz0 & a); q[zo + 1] = (q[zo + 1] & ~b) | (zz1 & b); }
		}
		from = 0;
	}
	wrote(at, (count - 1) * step + 8 + (depth ? d->zoff * 8 : 0));
	return 1;
}
/* A line pixel by pixel as in blit_any, for 8, 16 and 32 bits, with the memory looked up once. The compiler makes a version for each usual command. */
#define AT(X, O, W, P) ((O) + ((((u32)(X) >> 16) & ~per) * (P)) + (((u32)(X) >> 16) & per))
#define GET(p, i) (b == 0 ? BYTE(p, i) : b == 1 ? ((const u16 *)(p))[i] : swap16(((const a32 *)(p))[i]))
#define SET(p, i, v) do { if (b == 0) BYTE(p, i) = (v); else if (b == 1) ((u16 *)(p))[i] = (v); else ((a32 *)(p))[i] = swap16(v); } while (0)
static inline __attribute__((always_inline)) void row(const u32 c, const int b, const int d1, Side *a1, Side *a2, int n) {
	Side *s = d1 ? a2 : a1, *d = d1 ? a1 : a2; const u32 per = (8 >> b) - 1; u8 *to, *from = NULL; const int reads = !!(c & SRCEN), shaded = c & (GOURD | SRCSHADE | GOURZ);
	const u32 dl = piece(d, b, 1, &to), sl = reads ? piece(s, b, 0, &from) : 0; const int needs = c & (DSTEN | BKGWR), adds = c & ADDDSEL;
	s32 dx = d->x, dy = d->y, sx = s->x, sy = s->y; const s32 ddx = d->dx, ddy = d->dy, sdx = s->dx, sdy = s->dy; const u32 dmx = d->mx, dmy = d->my, smx = s->mx, smy = s->my; const int zo = d->zoff * 4;
	u32 dro = ((u32)dy >> 16) * d->width * d->pitch, sro = ((u32)sy >> 16) * s->width * s->pitch, lo = ~0u, hi = 0; const u32 dp = d->pitch, sp = s->pitch;
	const int clipx = blreg[A1CLIP] & 0x7FFF, clipy = blreg[A1CLIP] >> 16 & 0x7FFF, dph = d->phrase, sph = s->phrase, full = b == 2 ? -1 : (1 << (8 << b)) - 1; Side q;
	u32 pat = blreg[PATD + 1] & full, srcd = blreg[SRCD + 1] & full, dstd = blreg[DSTD + 1] & full, zr = blreg[SRCZ + 1] & full; const u32 key = pat; const int keyed = c & DCOMP;
	for (int left = n; left--; ) {
		const s32 cx = d1 ? dx : sx, cy = d1 ? dy : sy; int no = c & CLIP && ((u32)(cx >> 16) >= (u32)clipx || (u32)(cy >> 16) >= (u32)clipy); const int lane = dph ? 3 - (dx >> 16 & 3) : 0;
		if (!no || c & BKGWR) {
			const u32 di = AT(dx, dro, 0, dp); u32 sv = 0, dv = 0, w, dz = 0, sz = 0; const int in = di < dl;
			if (reads) { const u32 si = AT(sx, sro, 0, sp); if (LIKELY(si < sl)) sv = GET(from, si); else { q = *s; q.x = sx; q.y = sy; sv = pix_read(&q); } }
			if (needs) { if (LIKELY(in && to)) dv = GET(to, di); else { q = *d; q.x = dx; q.y = dy; dv = pix_read(&q); } }
			if (adds) { if (dph && !(reads && needs)) { q = *d; q.x = dx; if (!reads) srcd = reg_pix(SRCD, &q); if (!needs) dstd = reg_pix(DSTD, &q); } if (!reads) sv = srcd; if (!needs) dv = dstd; }
			if (c & (DSTWRZ | ZLESS | ZEQUAL | ZMORE)) {
				if (c & GOURZ) sz = sh.z[lane] >> 16; else if (dph) { q = *d; q.x = dx; sz = reg_pix(SRCZ, &q); } else sz = zr;
				if (c & DSTENZ) { if (LIKELY(in && di + zo < dl && to)) dz = GET(to, di + zo); else { q = *d; q.x = dx; q.y = dy; dz = z_read(&q); } } else { q = *d; q.x = dx; dz = reg_pix(DSTZ, &q); }
				if ((c & ZLESS && sz < dz) || (c & ZEQUAL && sz == dz) || (c & ZMORE && sz > dz)) no = 1;
			}
			if (keyed) { u32 k = key; if (sph) { q = *s; q.x = sx; k = reg_pix(PATD, &q); } if (sv == k) no = 1; }
			if (!no || c & BKGWR) {
				if (no) { w = dv; sz = dz; }
				else if (c & GOURD) w = sh.c[lane] << 8 | sh.i[lane] >> 16;
				else if (c & SRCSHADE) w = (sv & 0xFF00) | clamp((sv & 255) + (sh.ia >> 16), 255);
				else if (c & PATDSEL) { if (dph) { q = *d; q.x = dx; pat = reg_pix(PATD, &q); } w = pat; }
				else if (adds) w = sum(c, sv, dv, b == 2);
				else if (LFU(c) == 12) w = sv;
				else { int f = LFU(c); w = 0; if (f & 1) w |= ~sv & ~dv; if (f & 2) w |= ~sv & dv; if (f & 4) w |= sv & ~dv; if (f & 8) w |= sv & dv; }
				if (LIKELY(in)) { if (to) { SET(to, di, w); if (ddy) { if (di < lo) lo = di; if (di > hi) hi = di; } else { if (lo == ~0u) lo = di; hi = di; } } } else { q = *d; q.x = dx; q.y = dy; pix_write(&q, w); }
				if (c & DSTWRZ) { if (LIKELY(in && di + zo < dl && to)) SET(to, di + zo, sz); else { q = *d; q.x = dx; q.y = dy; z_write(&q, sz); } }
			}
		}
		const s32 was = dx;
		dx = (dx + ddx) & dmx; if (ddy) { dy = (dy + ddy) & dmy; dro = ((u32)dy >> 16) * d->width * dp; } else if (dmy != 0xFFFFFFFF) { dy &= dmy; dro = ((u32)dy >> 16) * d->width * dp; }
		if (reads || c & CLIP) { sx = (sx + sdx) & smx; if (sdy || smy != 0xFFFFFFFF) { sy = (sy + sdy) & smy; sro = ((u32)sy >> 16) * s->width * sp; } }
		if (shaded) {
			if (!dph) shade_next(c, 0);
			else if (!left || dx >> 18 != was >> 18) for (int v = 0; v < 4; v++) shade_next(c, v);
		}
	}
	if (lo != ~0u) { if (lo > hi) { u32 t = lo; lo = hi; hi = t; } wrote(d->base + (lo << b), (hi - lo + 1 + (c & DSTWRZ ? zo : 0)) << b); }
}
static int blit_rows(u32 c, Side *a1, Side *a2, int n, int lines) {
	const int d1 = !(c & DSTA2); Side *d = d1 ? a1 : a2, *s = d1 ? a2 : a1; const int b = d->bpp - 3; u32 k = c;
	if (c & DCOMP && !(c & SRCEN)) return 0;
	if (c & ADDDSEL && (c & PATDSEL || b < 1)) return 0;
	if (c & (BCOMP | SRCENZ | SRCENX) || b < 0 || !n) { if (b >= 0 || !n) return 0; }
	if (!(k & SRCEN) && !(k & (PATDSEL | GOURD | ADDDSEL)) && LFU(k) != 0 && LFU(k) != 15) return 0;
	if (k & GOURZ && !(k & (DSTWRZ | ZLESS | ZEQUAL | ZMORE))) k &= ~GOURZ;                                /* nobody looks at it */
	if (!(k & (ZLESS | ZEQUAL | ZMORE | BKGWR))) k &= ~DSTENZ;
	if ((k & (PATDSEL | GOURD) || LFU(k) == 0 || LFU(k) == 15) && !(k & (DCOMP | SRCSHADE | ADDDSEL))) k &= ~SRCEN;
	if (!(k & (BCOMP | DCOMP | CLIP | SRCSHADE | GOURD | GOURZ | ZLESS | ZEQUAL | ZMORE | BKGWR | ADDDSEL)) && (k & PATDSEL || LFU(k) == 0 || LFU(k) == 15) && !(k & DSTWRZ && b != 1) && (d->mx & d->my) == 0xFFFFFFFF) {
		u32 v0 = 0, v1 = 0; const int bits = 1 << d->bpp;
		if (k & PATDSEL) { v0 = blreg[PATD]; v1 = blreg[PATD + 1]; if (!d->phrase) { if (bits < 32) { v1 &= (1u << bits) - 1; for (int i = bits; i < 32; i *= 2) v1 |= v1 << i; } v0 = v1; } } else if (LFU(k)) v0 = v1 = 0xFFFFFFFF;
		if (n > 3 || b < 0) while (lines && fill_phrases(d, n, v0, v1, k & DSTWRZ ? d->phrase ? 3 : 1 : 0)) { after(a1, a2, n, d1); lines--; }
		if (!lines) return 1;
	}
	if (b < 0 || (k & SRCEN && s->bpp != d->bpp) || (b != 1 && k & (GOURD | SRCSHADE | DSTWRZ | ZLESS | ZEQUAL | ZMORE | DSTENZ)) || (k & DCOMP && k & CMPDST)) { blit_any(c, a1, a2, n, lines); return 1; }
	k &= ~(UPDA1F | UPDA1 | UPDA2 | DSTA2 | (k & ADDDSEL ? 15 << 21 : TOPBEN | TOPNEN) | 0x20000000);
	if (k & (PATDSEL | GOURD)) k &= ~(15 << 21 | (k & (BKGWR) ? 0 : DSTEN)); else if (LFU(k) == 12 && !(k & (BKGWR | ADDDSEL))) k &= ~DSTEN; if (k & GOURD) k &= ~PATDSEL;
	if (!(k & (PATDSEL | GOURD | SRCSHADE | ADDDSEL)) && LFU(k) != 0 && LFU(k) != 12 && LFU(k) != 15) k |= DSTEN;      /* not on the bus, but the register would be asked for */
	if (k & DSTEN && !(c & DSTEN) && !(k & BKGWR)) return 0;
	if (k & BKGWR && !(c & DSTEN)) return 0;
	for (; lines; lines--) {
#define ONE(K, B) case K: if (d1) row(K, B, 1, a1, a2, n); else row(K, B, 0, a1, a2, n); break
		if (b == 1) switch (k) {
			ONE(PATDSEL, 1); ONE(12 << 21 | SRCEN, 1); ONE(12 << 21 | SRCEN | CLIP, 1); ONE(12 << 21 | SRCEN | DCOMP, 1); ONE(GOURD, 1); ONE(12 << 21 | SRCEN | SRCSHADE, 1);
			ONE(BKGWR | ZMORE | GOURD | GOURZ | DSTEN | DSTENZ | DSTWRZ, 1); ONE(PATDSEL | ZLESS | DSTENZ | DSTWRZ, 1);
			default: row(k, 1, d1, a1, a2, n);
		} else if (!b) switch (k) { ONE(PATDSEL, 0); ONE(12 << 21 | SRCEN, 0); default: row(k, 0, d1, a1, a2, n); }
		else switch (k) { ONE(12 << 21 | SRCEN, 2); default: row(k, 2, d1, a1, a2, n); }
		after(a1, a2, n, d1);
	}
	return 1;
}
static int blit_rest(u32 c, Side *a1, Side *a2, int n, int lines) { if (!blit_rows(c, a1, a2, n, lines)) blit_any(c, a1, a2, n, lines); return 1; }
/* A line of a textured face, to the right or down: 16 bits, with light and with a colour that is left out */
static inline __attribute__((always_inline)) void texels(const int light, const int keyed, const int flat, u16 *o, int xd, int step, int dp, const u16 *f, const Side *s, int n, u32 key, int add) {
	s32 x = s->x, y = s->y; const s32 dx = s->dx, dy = s->dy; const u32 wd = s->width, sp = s->pitch;
	for (; n--; x += dx, y += dy) {
		const u32 xi = (u32)x >> 16, yi = (u32)y >> 16; u32 v = flat ? f[yi * wd + xi] : f[(yi * wd + (xi & ~3)) * sp + (xi & 3)];
		u16 *const to = flat ? o : o + (step ? 0 : (xd & ~3) * dp + (xd & 3)); if (flat) o += step; else if (step) o += step; else xd++;
		if (keyed && v == key) continue;
		if (light) { int i = (int)(v & 255) + add; if (i & ~255) i = i < 0 ? 0 : 255; v = (v & 0xFF00) | i; }
		*to = v;
	}
}
static int textured(u32 c, Side *a1, Side *a2, int n, int lines) {
	const int d1 = !(c & DSTA2); Side *d = d1 ? a1 : a2, *s = d1 ? a2 : a1; const int down = !d->dx;
	if (d->phrase || s->phrase || s->bpp != 4 || (a2->mx & a2->my) != 0xFFFFFFFF || (down ? d->dy != 0x10000 && d->dy != -0x10000 : d->dx != 0x10000 || d->dy)) return 0;
	u8 *to; const u32 room_d = piece(d, 1, 1, &to); if (!to) return 0;
	const u32 key = blreg[PATD + 1] & 0xFFFF; const int add = sh.ia >> 16, light = !!(c & SRCSHADE), keyed = !!(c & DCOMP);
	for (; lines; lines--) {
		const u32 x = (u32)d->x >> 16, y = (u32)d->y >> 16, yl = down ? d->dy < 0 ? y - (n - 1) : y + n - 1 : y, xl = down ? x : x + n - 1, dp = d->pitch;
		const u32 xe = s->x + s->dx * (n - 1), ye = s->y + s->dy * (n - 1), y0 = (u32)s->y >> 16, y1 = ye >> 16, x0 = (u32)s->x >> 16, x1 = xe >> 16, xm = x0 > x1 ? x0 : x1, ym = y0 > y1 ? y0 : y1;
		const u32 first = y * d->width * dp, last = yl * d->width * dp, i0 = first + (x & ~3) * dp + (x & 3), i1 = last + (xl & ~3) * dp + (xl & 3);
		const u8 *from = (x | xl | y | yl | x0 | x1 | y0 | y1) < 0x8000 && i0 < room_d && i1 < room_d ? room(s->base, ((ym * s->width + xm + 8) * s->pitch + 8) * 2, 0) : NULL;
		if (!from) return blit_rest(c, a1, a2, n, lines);
		const u16 *f = (const u16 *)from; const int step = down ? d->dy < 0 ? -(int)(d->width * dp) : (int)(d->width * dp) : dp == 1;
		if (s->pitch == 1 && (down || dp == 1)) {
			u16 *o = (u16 *)to + i0;
			if (light) { if (keyed) texels(1, 1, 1, o, 0, step, 1, f, s, n, key, add); else texels(1, 0, 1, o, 0, step, 1, f, s, n, key, add); }
			else if (keyed) texels(0, 1, 1, o, 0, step, 1, f, s, n, key, add); else texels(0, 0, 1, o, 0, step, 1, f, s, n, key, add);
		} else if (!light && !keyed && !down && s->pitch == 1 && s->dx == 0x10000 && !s->dy) {          /* a picture between the phrases of another */
			const u16 *q = f + y0 * s->width + x0; u32 i = x, k = n;
			while (k) { u32 m = 4 - (i & 3); if (m > k) m = k; k -= m; u16 *o = (u16 *)to + first + (i & ~3) * dp + (i & 3); i += m; if (m == 4 && !((uintptr_t)q & 2)) { ((a32 *)o)[0] = ((const a32 *)q)[0]; ((a32 *)o)[1] = ((const a32 *)q)[1]; q += 4; } else while (m--) *o++ = *q++; }
		} else texels(light, keyed, 0, (u16 *)to + (down ? i0 : first), x, down ? step : 0, dp, f, s, n, key, add);
		const u32 lo = i0 < i1 ? i0 : i1, hi = i0 < i1 ? i1 : i0; wrote(d->base + lo * 2, (hi - lo + 1) * 2);
		after(a1, a2, n, d1);
	}
	return 1;
}
/* a shaded line straight up or down */
static int column(u32 c, Side *a1, Side *a2, int n, int lines) {
	const int d1 = !(c & DSTA2); Side *d = d1 ? a1 : a2; if (d->phrase || (d->dy != 0x10000 && d->dy != -0x10000) || (d->mx & d->my) != 0xFFFFFFFF) return 0;
	u8 *to; const u32 all = piece(d, 1, 1, &to); if (!to) return 0;
	for (; lines; lines--) {
		const int up = d->dy < 0; const u32 x = (u32)d->x >> 16, y = (u32)d->y >> 16, y1 = up ? y - (n - 1) : y + n - 1, row = d->width * d->pitch, in = (x & ~3) * d->pitch + (x & 3), i0 = y * row + in, i1 = y1 * row + in;
		if ((y | y1) >= 0x8000 || i0 >= all || i1 >= all) return blit_rest(c, a1, a2, n, lines);
		u16 *o = (u16 *)to + i0; const int step = up ? -(int)row : (int)row; s32 i = sh.i[0], k = sh.c[0]; const s32 ia = sh.ia, ca = sh.ca;
		for (int m = n; m--; o += step) { *o = k << 8 | i >> 16; i += ia; if (i & 0xFF000000) i = i < 0 ? 0 : 0xFFFFFF; if (ca) k = clamp(k + ca, 255); }
		sh.i[0] = i; sh.c[0] = k; const u32 lo = up ? i1 : i0, hi = up ? i0 : i1; wrote(d->base + lo * 2, (hi - lo + 1) * 2);
		after(a1, a2, n, d1);
	}
	return 1;
}
static int blit_quick(u32 c, Side *a1, Side *a2, int n, int lines) {
	int d1 = !(c & DSTA2); Side *d = d1 ? a1 : a2, *s = d1 ? a2 : a1; int b = d->bpp - 3;
	if (b < 0 || b > 2 || !n) return 0;
	if (b == 1 && c & GOURD && !d->dx && !(c & (BCOMP | DCOMP | CLIP | SRCSHADE | SRCENZ | SRCENX | SRCEN | ADDDSEL | BKGWR | DSTWRZ | ZLESS | ZEQUAL | ZMORE | GOURZ)) && column(c, a1, a2, n, lines)) return 1;
	if (b == 1 && c & SRCEN && LFU(c) == 12 && (c & SRCSHADE || d->dx != 0x10000 || d->pitch != 1) && !(c & (BCOMP | CLIP | GOURD | PATDSEL | DSTWRZ | SRCENZ | SRCENX | ZLESS | ZEQUAL | ZMORE | ADDDSEL | BKGWR | CMPDST)) && textured(c, a1, a2, n, lines)) return 1;
	u32 k = c & ~(UPDA1F | UPDA1 | UPDA2 | DSTA2 | BKGWR | TOPBEN | TOPNEN);
	int lf = LFU(c), fill = 0, copy = 0, keyed = 0;
	k &= ~(15 << 21);
	if (k & (BCOMP | CLIP | SRCSHADE | GOURD | GOURZ | DSTENZ | DSTWRZ | SRCENZ | SRCENX | ZLESS | ZEQUAL | ZMORE | ADDDSEL)) goto special;
	if (c & DCOMP && (c & (BKGWR | CMPDST | PATDSEL) || !(c & SRCEN) || lf != 12)) return 0;
	if (k & PATDSEL && !(k & DCOMP)) fill = 1;
	else if (lf == 12 && k & SRCEN && s->bpp == d->bpp) { copy = 1; keyed = !!(k & DCOMP); }
	else return 0;
	if (d->dx != 0x10000 || d->dy || (d == a2 && (a2->mx & a2->my) != 0xFFFFFFFF)) return 0;
	if (keyed && b == 2) return 0;
	if (copy && (s->dx != 0x10000 || s->dy || (s == a2 && (a2->mx & a2->my) != 0xFFFFFFFF))) {
		/* scaled or turned picture: the source moves by fractions, 16 or 8 bits a pixel */
		if (b == 2 || s->phrase || (s == a2 && (a2->mx & a2->my) != 0xFFFFFFFF)) return 0;
		while (lines) {
			u32 da; u8 *to = straight(d, n, 1, &da);
			if (!to) return blit_rest(c, a1, a2, n, lines);
			u32 key = keyed ? reg_pix(PATD, s) : 0; s32 x = s->x, y = s->y, dx = s->dx, dy = s->dy; int per = (8 >> b) - 1, wd = s->width, pt = s->pitch;
			/* both ends of the line decide where the whole line is read */
			u32 xe = x + dx * (n - 1), ye = y + dy * (n - 1), y0 = (u32)y >> 16, y1 = ye >> 16, x0 = (u32)x >> 16, x1 = xe >> 16;
			u32 lo = (y0 < y1 ? y0 : y1), hi = (y0 < y1 ? y1 : y0), xm = x0 > x1 ? x0 : x1;
			const u8 *from = lo < 0x8000 && hi < 0x8000 && xm < 0x8000 ? room(s->base, ((hi * wd + xm + 8) * pt + 8) << b, 0) : NULL;
			if (!from) return blit_rest(c, a1, a2, n, lines);
			if (keyed && s->phrase) return 0;
			if (b == 1) {
				u16 *o = (u16 *)to; const u16 *f = (const u16 *)from;
				if (pt == 1 && !keyed) { if (!dy) { f += (u32)(y >> 16) * wd; for (int i = 0; i < n; i++, x += dx) o[i] = f[x >> 16]; } else for (int i = 0; i < n; i++, x += dx, y += dy) o[i] = f[(y >> 16) * wd + (x >> 16)]; }
				else for (int i = 0; i < n; i++, x += dx, y += dy) { u32 xi = x >> 16, v = f[((y >> 16) * wd + (xi & ~per)) * pt + (xi & per)]; if (!keyed || v != key) o[i] = v; }
			} else { to -= da & 1; da &= 1;
				for (int i = 0; i < n; i++, x += dx, y += dy) { u32 xi = x >> 16, v = BYTE(from, ((y >> 16) * wd + (xi & ~per)) * pt + (xi & per)); if (!keyed || v != key) BYTE(to, da + i) = v; } }
			wrote(da, n << b);
			after(a1, a2, n, d1); lines--;
		}
		return 1;
	}
	while (lines) {
		u32 da, sa = 0; u8 *to = straight(d, n, 1, &da), *from = copy ? straight(s, n, 0, &sa) : to;
		if (!to || !from) return blit_rest(c, a1, a2, n, lines);
		if (fill) fill_line(to, da, b, d, n);
		else if (!keyed) copy_line(to, da, from, sa, b, n);
		else {
			Side q = *s; int fixed = !s->phrase || (!blreg[PATD] && !blreg[PATD + 1]); u32 key = reg_pix(PATD, s);
			if (b == 1) { u16 *o = (u16 *)to; const u16 *f = (const u16 *)from; for (int i = 0; i < n; i++, q.x += 0x10000) { u32 v = f[i]; if (!fixed) key = reg_pix(PATD, &q); if (v != key) o[i] = v; } }
			else { u8 *t = to - (da & 1), *f = from - (sa & 1); u32 x = da & 1, y = sa & 1; for (int i = n; i--; x++, y++, q.x += 0x10000) { u32 v = BYTE(f, y); if (!fixed) key = reg_pix(PATD, &q); if (v != key) BYTE(t, x) = v; } }
		}
		wrote(da, n << b);
		after(a1, a2, n, d1); lines--;
	}
	return 1;
special:
	/* shaded faces, with or without depth: 16 bits a pixel, a line from left to right */
	if (b == 1 && c & GOURD && !(c & (BCOMP | DCOMP | CLIP | SRCSHADE | SRCENZ | SRCENX | SRCEN | ADDDSEL | BKGWR)) && d->dx == 0x10000 && !d->dy && d == a1) {
		while (lines) {
			u32 da; u8 *to = straight(d, n, 1, &da); int zo = d->zoff * 8, useZ = c & (DSTENZ | DSTWRZ);
			if (useZ && (!(c & GOURZ) || d->pitch == 1 || !(c & DSTENZ))) to = NULL;         /* depth lies between the phrases, straight refuses more than one */
			if (!to) return blit_rest(c, a1, a2, n, lines);
			(void)zo;
			u16 *o = (u16 *)to;
			if (!d->phrase) {
				s32 i = sh.i[0], cc = sh.c[0], ia = sh.ia, ca = sh.ca;
				for (int k = n; k--; ) { *o++ = cc << 8 | i >> 16; i += ia; if ((u32)i > 0xFFFFFF) i = i < 0 ? 0 : 0xFFFFFF; if (ca) cc = clamp(cc + ca, 255); }
				sh.i[0] = i; sh.c[0] = cc;
			} else {
				int x = d->x >> 16 & 3, k = n;
				for (; x && k; ) { k--; int l = 3 - x; *o++ = sh.c[l] << 8 | sh.i[l] >> 16; if (++x == 4 || !k) { x = 0; for (int v = 0; v < 4; v++) shade_next(GOURD, v); } }
				if (k >= 4 && !sh.ca && !(sh.c[0] & ~255)) {       /* whole phrases with the same colour */
					s32 i0 = sh.i[0], i1 = sh.i[1], i2 = sh.i[2], i3 = sh.i[3]; const s32 ia = sh.ia; const u32 hi = sh.c[2] << 24 | sh.c[3] << 8, lo = sh.c[0] << 24 | sh.c[1] << 8;
					a32 *q = (a32 *)o;                       /* a phrase begins at an even address */
					if (!ia) { const u32 v = hi | (i2 & 0xFF0000) | i3 >> 16, w = lo | (i0 & 0xFF0000) | i1 >> 16; for (; k >= 4; k -= 4, q += 2) { q[0] = v; q[1] = w; } }
					else for (; k >= 4; k -= 4, q += 2) {
						q[0] = hi | (i2 & 0xFF0000) | i3 >> 16; q[1] = lo | (i0 & 0xFF0000) | i1 >> 16;
						i0 += ia; i1 += ia; i2 += ia; i3 += ia;
						if ((i0 | i1 | i2 | i3) & 0xFF000000) { i0 = clamp(i0, 0xFFFFFF); i1 = clamp(i1, 0xFFFFFF); i2 = clamp(i2, 0xFFFFFF); i3 = clamp(i3, 0xFFFFFF); }
					}
					sh.i[0] = i0; sh.i[1] = i1; sh.i[2] = i2; sh.i[3] = i3; o = (u16 *)q;
				}
				for (; k--; ) { int l = 3 - x; *o++ = sh.c[l] << 8 | sh.i[l] >> 16; if (++x == 4 || !k) { x = 0; for (int v = 0; v < 4; v++) shade_next(GOURD, v); } }
			}
			if (c & GOURZ) for (int k = d->phrase ? ((d->x >> 16 & 3) + n + 3) >> 2 : n; k--; ) for (int v = 0; v < (d->phrase ? 4 : 1); v++) sh.z[v] = z_add(sh.z[v], sh.za);
			wrote(da, n * 2);
			after(a1, a2, n, d1); lines--;
		}
		return 1;
	}
	return 0;
}

/* ---- lines to the right, in any picture: also between the phrases of another one, cut off at the clipping rectangle, with a source at any angle */
/* m pixels from x on that are left of the clipping rectangle of A1, *skip: how many before them are not. x may be negative */
static int cut(s32 x, s32 y, int n, int *skip) {
	const int cx = blreg[A1CLIP] & 0x7FFF, cy = blreg[A1CLIP] >> 16 & 0x7FFF; x >>= 16; y >>= 16; *skip = 0;
	if (y < 0 || y >= cy) return 0;
	if (x < 0) { if (-x >= n) return 0; *skip = -x; n += x; x = 0; }
	return x >= cx ? 0 : x + n > cx ? cx - x : n;
}
#define IN(x, row, p) ((row) + ((x) & ~per) * (p) + ((x) & per))
static inline __attribute__((always_inline)) void span(const int b, const int light, const int keyed, const int clip, const int flat, u8 *to, u32 x, int dp, const u8 *from, const Side *s, s32 sx, s32 sy, int n, u32 key, int add) {
	const u32 per = (8 >> b) - 1, wd = s->width, sp = s->pitch, cx = blreg[A1CLIP] & 0x7FFF, cy = blreg[A1CLIP] >> 16 & 0x7FFF; const s32 dx = s->dx, dy = s->dy;
	for (; n--; x++, sx += dx, sy += dy) {
		const u32 xi = (u32)sx >> 16, yi = (u32)sy >> 16; if (clip && (xi >= cx || yi >= cy)) continue;
		const u32 si = flat ? yi * wd + xi : (yi * wd + (xi & ~per)) * sp + (xi & per), di = flat ? x : IN(x, 0, dp); u32 v = b ? ((const u16 *)from)[si] : BYTE(from, si);
		if (keyed && v == key) continue;
		if (light) { int i = (int)(v & 255) + add; if (i & ~255) i = i < 0 ? 0 : 255; v = (v & 0xFF00) | i; }
		if (b) ((u16 *)to)[di] = v; else BYTE(to, di) = v;
	}
}
static int spans(u32 c, Side *a1, Side *a2, int n, int lines) {
	const int d1 = !(c & DSTA2); Side *d = d1 ? a1 : a2, *s = d1 ? a2 : a1; const int b = d->bpp - 3; const u32 per = (8 >> b) - 1;
	if (b < 0 || s->bpp != d->bpp || d->dx != 0x10000 || d->dy || (a2->mx & a2->my) != 0xFFFFFFFF) return 0;
	const int keyed = !!(c & DCOMP), light = !!(c & SRCSHADE), plain = s->dx == 0x10000 && !s->dy, add = sh.ia >> 16; u32 key = reg_pix(PATD, s);
	if ((light && b != 1) || ((keyed || !plain) && b == 2)) return 0;
	if (keyed && s->phrase) { const u32 v = blreg[PATD]; if (v != blreg[PATD + 1] || v != (v << 16 | v >> 16) || (!b && v != (v << 8 | v >> 24))) return 0; key = v & (b ? 0xFFFF : 0xFF); }
	u8 *to, *from; const u32 rd = piece(d, b, 1, &to), rs = piece(s, b, 0, &from); if (!to || !from) return 0;
	const int cx = blreg[A1CLIP] & 0x7FFF, cy = blreg[A1CLIP] >> 16 & 0x7FFF;
	for (; lines; lines--) {
		u32 x = (u32)d->x >> 16; const u32 y = (u32)d->y >> 16, dp = d->pitch, sp = s->pitch; s32 sx = s->x, sy = s->y; int m = n, skip = 0, clip = 0;
		if (c & CLIP) { if (d1) m = cut(d->x, d->y, n, &skip); else if (plain) m = cut(sx, sy, n, &skip); else clip = cx && cy; if (!d1 && !plain && !clip) m = 0; }
		if (m > 0) {
			x += skip; sx += s->dx * skip; sy += s->dy * skip; if (x + m > 0x8000 || y >= 0x8000) return blit_rest(c, a1, a2, n, lines);
			const u32 row = y * d->width * dp, i0 = IN(x, row, dp), i1 = IN(x + m - 1, row, dp); u32 xm = cx, ym = cy;
			if (!clip) { const u32 x0 = (u32)sx >> 16, y0 = (u32)sy >> 16, x1 = (u32)(sx + s->dx * (m - 1)) >> 16, y1 = (u32)(sy + s->dy * (m - 1)) >> 16; if ((x0 | x1 | y0 | y1) & 0x8000) return blit_rest(c, a1, a2, n, lines); xm = x0 > x1 ? x0 : x1; ym = y0 > y1 ? y0 : y1; }
			if (i1 >= rd || IN(xm, ym * s->width * sp, sp) >= rs) return blit_rest(c, a1, a2, n, lines);
			if (plain && !light && !keyed) {
				u32 xs = (u32)sx >> 16; const u32 rows = ((u32)sy >> 16) * s->width * sp; u8 *const t = to + (row << b); const u8 *const f = from + (rows << b);
				if (dp == 1 && sp == 1) copy_line(t + (x << b), x, f + (xs << b), xs, b, m);
				else for (int k = m; k; ) {
					u32 l = per + 1 - (x & per), i = IN(x, 0, dp), j = IN(xs, 0, sp); const u32 q = per + 1 - (xs & per); if (q < l) l = q; if (l > k) l = k; k -= l; x += l; xs += l;
					if (l == per + 1) { ((a32 *)(t + (i << b)))[0] = ((const a32 *)(f + (j << b)))[0]; ((a32 *)(t + (i << b)))[1] = ((const a32 *)(f + (j << b)))[1]; }
					else if (b == 1) for (; l--; i++, j++) ((u16 *)t)[i] = ((const u16 *)f)[j]; else if (b) for (; l--; i++, j++) ((a32 *)t)[i] = ((const a32 *)f)[j]; else for (; l--; i++, j++) BYTE(t, i) = BYTE(f, j);
				}
			} else {
				u8 *const t = to + (row << b);
#define SPAN(B, L, K) do { if (clip) { if (flat) span(B, L, K, 1, 1, t, x, dp, from, s, sx, sy, m, key, add); else span(B, L, K, 1, 0, t, x, dp, from, s, sx, sy, m, key, add); } \
	else if (flat) span(B, L, K, 0, 1, t, x, dp, from, s, sx, sy, m, key, add); else span(B, L, K, 0, 0, t, x, dp, from, s, sx, sy, m, key, add); } while (0)
				const int flat = dp == 1 && sp == 1;
				if (!b) { if (keyed) SPAN(0, 0, 1); else SPAN(0, 0, 0); } else if (light) { if (keyed) SPAN(1, 1, 1); else SPAN(1, 1, 0); } else if (keyed) SPAN(1, 0, 1); else SPAN(1, 0, 0);
			}
			wrote(d->base + (i0 << b), (i1 - i0 + 1) << b);
		}
		after(a1, a2, n, d1);
	}
	return 1;
}
/* the same with a target at any angle, pixel by pixel; backwards, too */
static inline __attribute__((always_inline)) void turn(const int b, const int light, const int keyed, const int clip, const int d1, u8 *to, const Side *d, const u8 *from, const Side *s, int n, u32 key, int add) {
	const u32 per = (8 >> b) - 1, wd = s->width, sp = s->pitch, wt = d->width, dp = d->pitch, cx = blreg[A1CLIP] & 0x7FFF, cy = blreg[A1CLIP] >> 16 & 0x7FFF; const s32 dx = s->dx, dy = s->dy, ex = d->dx, ey = d->dy; s32 sx = s->x, sy = s->y, tx = d->x, ty = d->y;
	for (; n--; tx += ex, ty += ey, sx += dx, sy += dy) {
		const u32 xi = (u32)sx >> 16, yi = (u32)sy >> 16, xt = (u32)tx >> 16, yt = (u32)ty >> 16; if (clip && ((d1 ? xt : xi) >= cx || (d1 ? yt : yi) >= cy)) continue;
		const u32 si = (yi * wd + (xi & ~per)) * sp + (xi & per), di = (yt * wt + (xt & ~per)) * dp + (xt & per); u32 v = b ? ((const u16 *)from)[si] : BYTE(from, si);
		if (keyed && v == key) continue;
		if (light) { int i = (int)(v & 255) + add; if (i & ~255) i = i < 0 ? 0 : 255; v = (v & 0xFF00) | i; }
		if (b) ((u16 *)to)[di] = v; else BYTE(to, di) = v;
	}
}
static int turned(u32 c, Side *a1, Side *a2, int n, int lines) {
	const int d1 = !(c & DSTA2); Side *d = d1 ? a1 : a2, *s = d1 ? a2 : a1; const int b = d->bpp - 3; const u32 per = (8 >> b) - 1;
	if (b < 0 || b > 1 || s->bpp != d->bpp || (a2->mx & a2->my) != 0xFFFFFFFF || (!b && c & SRCSHADE)) return 0;
	const int keyed = !!(c & DCOMP), light = !!(c & SRCSHADE), clip = !!(c & CLIP), add = sh.ia >> 16; u32 key = reg_pix(PATD, s);
	if (keyed && s->phrase) { const u32 v = blreg[PATD]; if (v != blreg[PATD + 1] || v != (v << 16 | v >> 16) || (!b && v != (v << 8 | v >> 24))) return 0; key = v & (b ? 0xFFFF : 0xFF); }
	u8 *to, *from; const u32 rd = piece(d, b, 1, &to), rs = piece(s, b, 0, &from); if (!to || !from) return 0;
	const int cx = blreg[A1CLIP] & 0x7FFF, cy = blreg[A1CLIP] >> 16 & 0x7FFF;
	for (; lines; lines--) {
		int none = 0; u32 m[2], l[2] = { 0, 0 };         /* how far source and target may reach */
		for (int k = 0; k < 2; k++) {
			const Side *q = k ? d : s; const int within = clip && k == d1; u32 x0 = (u32)q->x >> 16, y0 = (u32)q->y >> 16, x1 = (u32)(q->x + q->dx * (n - 1)) >> 16, y1 = (u32)(q->y + q->dy * (n - 1)) >> 16;
			if (!within && (x0 | x1 | y0 | y1) & 0x8000) return blit_rest(c, a1, a2, n, lines);
			if (within) {                        /* only what lies inside */
				s32 xa = (s16)x0, xb = (s16)x1, ya = (s16)y0, yb = (s16)y1, t; if (xa > xb) t = xa, xa = xb, xb = t; if (ya > yb) t = ya, ya = yb, yb = t;
				if (xa < 0) xa = 0; if (ya < 0) ya = 0; if (xb >= cx) xb = cx - 1; if (yb >= cy) yb = cy - 1; if (xa > xb || ya > yb) { none = 1; continue; }
				x0 = xa; x1 = xb; y0 = ya; y1 = yb;
			}
			m[k] = ((y0 > y1 ? y0 : y1) * q->width + ((x0 > x1 ? x0 : x1) | per)) * q->pitch + per; l[k] = ((y0 < y1 ? y0 : y1) * q->width + ((x0 < x1 ? x0 : x1) & ~per)) * q->pitch;
		}
		if (none) { after(a1, a2, n, d1); continue; }
		if (m[0] >= rs || m[1] >= rd) return blit_rest(c, a1, a2, n, lines);
#define TURN(B, L, K) turn(B, L, K, clip, d1, to, d, from, s, n, key, add)
		if (!b) { if (keyed) TURN(0, 0, 1); else TURN(0, 0, 0); } else if (light) { if (keyed) TURN(1, 1, 1); else TURN(1, 1, 0); } else if (keyed) TURN(1, 0, 1); else TURN(1, 0, 0);
		wrote(d->base + (l[1] << b), (m[1] - l[1] + 1) << b);
		after(a1, a2, n, d1);
	}
	return 1;
}
/* shaded, with or without depth, between the phrases of another picture or cut off */
static int shades(u32 c, Side *a1, Side *a2, int n, int lines) {
	const int d1 = !(c & DSTA2); Side *d = d1 ? a1 : a2; const u32 per = 3; const int tests = c & (ZLESS | ZEQUAL | ZMORE), zo = d->zoff * 4;
	if (d->dx != 0x10000 || d->dy || (d->mx & d->my) != 0xFFFFFFFF || (c & CLIP && !d1) || ((tests || c & DSTWRZ) && !(c & GOURZ)) || (tests && !(c & DSTENZ))) return 0;
	u8 *to; const u32 rd = piece(d, 1, 1, &to); if (!to) return 0;
	const int zs = c & GOURZ, ph = d->phrase;
	for (; lines; lines--) {
		u32 x = (u32)d->x >> 16; const u32 y = (u32)d->y >> 16, dp = d->pitch, row = y * d->width * dp; int skip = 0, m = n;
		if (x + n > 0x8000 || y >= 0x8000) { if (!(c & CLIP)) return blit_rest(c, a1, a2, n, lines); }
		if (c & CLIP) m = cut(d->x, d->y, n, &skip);
		const u32 i0 = IN(x + skip, row, dp), i1 = IN(x + skip + m - 1, row, dp) + (zs ? zo : 0); if (m > 0 && i1 >= rd) return blit_rest(c, a1, a2, n, lines);
		u16 *const o = (u16 *)to + row; const s32 ia = sh.ia, ca = sh.ca, za = sh.za;
		for (int k = -skip, left = n; left--; k++, x++) {
			const int l = ph ? 3 - (x & 3) : 0;
			if ((u32)k < (u32)(m > 0 ? m : 0)) {
				const u32 i = IN(x, 0, dp); int ok = 1; const u32 z = sh.z[l] >> 16;
				if (tests) { const u32 was = o[i + zo]; ok = !((c & ZLESS && z < was) || (c & ZEQUAL && z == was) || (c & ZMORE && z > was)); }
				if (ok) { o[i] = sh.c[l] << 8 | sh.i[l] >> 16; if (c & DSTWRZ) o[i + zo] = z; }
			}
			if (ph && (x & 3) != 3 && left) continue;
			for (int v = ph ? 3 : 0; v >= 0; v--) {
				const s32 i = sh.i[v] + ia; sh.i[v] = i & 0xFF000000 ? i < 0 ? 0 : 0xFFFFFF : i; if (ca) sh.c[v] = clamp(sh.c[v] + ca, 255);
				if (zs) sh.z[v] = z_add(sh.z[v], za);
			}
		}
		if (m > 0) wrote(d->base + i0 * 2, (i1 - i0 + 1) * 2);
		after(a1, a2, n, d1);
	}
	return 1;
}
/* brighter or darker: the same number added to the intensity of each pixel, also two at a time as 32 bits */
static int brighter(u32 c, Side *a1, Side *a2, int n, int lines) {
	const int d1 = !(c & DSTA2); Side *d = d1 ? a1 : a2; const int wide = d->bpp == 5; const u32 v = blreg[SRCD], per = 3;
	if ((d->bpp != 4 && !wide) || d->dx != 0x10000 || d->dy || (d->mx & d->my) != 0xFFFFFFFF || v & 0xFF00FF00 || v != blreg[SRCD + 1] || (v & 0xFFFF) != v >> 16 || !(c & DSTEN)) return 0;
	u8 *to; const u32 rd = piece(d, 1, 1, &to); if (!to) return 0;
	const int add = (s8)v;
	for (; lines; lines--) {
		u32 x = ((u32)d->x >> 16) << wide; const u32 y = (u32)d->y >> 16, dp = d->pitch, row = (y * d->width << wide) * dp; int m = n << wide; if ((x >> wide) + n > 0x10000 || y >= 0x8000) return blit_rest(c, a1, a2, n, lines);
		const u32 i0 = IN(x, row, dp), i1 = IN(x + m - 1, row, dp); if (i1 >= rd) return blit_rest(c, a1, a2, n, lines);
		if (add) {
			u16 *o = (u16 *)to + i0; const int gap = (dp - 1) * 4;
			while (m--) { const u32 w = *o; if (w & 255 || add > 0) { int i = (int)(w & 255) + add; if (i & ~255) i = i < 0 ? 0 : 255; *o = (w & 0xFF00) | i; } o++; if (!(++x & 3)) o += gap; }
			wrote(d->base + i0 * 2, (i1 - i0 + 1) * 2);
		}
		after(a1, a2, n, d1);
	}
	return 1;
}
/* all ways but the long one. 0: none of them */
static int quickly(u32 c, Side *a1, Side *a2, int n, int lines) {
	if (c & SRCEN && !(c & BCOMP)) c &= ~SRCENX;                          /* one more phrase from the source: nothing changes for us */
	if (!(c & (SRCEN | SRCENX | SRCENZ | PATDSEL | ADDDSEL | GOURD | SRCSHADE | BCOMP | DCOMP)) && LFU(c) == 12) {      /* filled with the source register: as with the pattern */
		u32 *const r = blreg, p0 = r[PATD], p1 = r[PATD + 1]; r[PATD] = r[SRCD]; r[PATD + 1] = r[SRCD + 1]; c = (c & ~(15 << 21)) | PATDSEL;
		const int done = blit_quick(c, a1, a2, n, lines) || blit_rows(c, a1, a2, n, lines); r[PATD] = p0; r[PATD + 1] = p1; return done;
	}
	const u32 depth = DSTWRZ | ZLESS | ZEQUAL | ZMORE;
	if (!(c & depth)) c &= ~(GOURZ | DSTENZ);                             /* nobody looks at it */
	if (c & BKGWR && c & DSTEN && (!(c & DSTWRZ) || c & DSTENZ)) c &= ~BKGWR;      /* what was there, written again */
	if (!n) return 0;
	if (c & ADDDSEL && !(c & (depth | SRCEN | SRCENX | SRCENZ | PATDSEL | GOURD | SRCSHADE | BCOMP | DCOMP | CLIP | TOPBEN | TOPNEN)) && brighter(c, a1, a2, n, lines)) return 1;
	if (c & GOURD && (c & DSTA2 ? a2 : a1)->bpp == 4 && !(c & (BCOMP | DCOMP | SRCSHADE | SRCENX | SRCENZ | BKGWR)) && (c & (CLIP | depth) || (c & DSTA2 ? a2 : a1)->pitch > 1) && shades(c, a1, a2, n, lines)) return 1;
	if (c & SRCEN && LFU(c) == 12 && !(c & (depth | SRCENZ | PATDSEL | GOURD | ADDDSEL | BCOMP | BKGWR | CMPDST))) {
		const int usual = !(c & (CLIP | SRCSHADE)) && !(a1->phrase && a1->pitch > 1) && !(a2->phrase && a2->pitch > 1);      /* blit_quick has it */
		if ((!usual && spans(c, a1, a2, n, lines)) || blit_quick(c, a1, a2, n, lines) || turned(c, a1, a2, n, lines)) return 1;
	}
	return blit_quick(c, a1, a2, n, lines) || blit_rows(c, a1, a2, n, lines);
}
static u32 cost(u32 c, u32 f, u32 n, u32 lines) {               /* in cycles of 26.6 MHz: what each pixel or phrase moves */
	u32 ops = 1 + !!(c & SRCEN) + !!(c & SRCENZ) + !!(c & DSTEN) + !!(c & DSTENZ) + !!(c & DSTWRZ), units = n;
	if (!(f >> 16 & 3)) { u32 b = f >> 3 & 7; if (b > 5) b = 5; units = ((n << b) + 63) >> 6; }
	u64 t = (u64)units * lines * ops * (ops > 1 ? 4 : 2) + 20;
	return t > 400000 ? 400000 : t;
}
static void side(Side *s, u32 base, u32 f) {
	static const u8 pitch[4] = { 1, 2, 4, 3 };
	s->base = base & 0xFFFFF8; s->bpp = f >> 3 & 7; if (s->bpp > 5) s->bpp = 5; s->pitch = pitch[f & 3]; s->zoff = f >> 6 & 7;
	s->width = ((4 | (f >> 9 & 3)) << (f >> 11 & 15)) >> 2; s->phrase = !(f >> 16 & 3);
	s->dx = (f >> 16 & 3) < 2 ? 0x10000 : 0; if (f & 0x80000) s->dx = -s->dx;
}
/* Lines of polygons and single points: a short line filled out of the register. Everything as below, without the long way there. 0: not here */
#ifdef BLIT_CHECK
static u32 small_at; static int blit_look;
#endif
static int small(u32 c, int n, u32 f1, u32 f2) {
	u32 *r = blreg; const int b = (f1 >> 3 & 7) - 3, phrase = !(f1 & 0x10000); const u32 x = r[A1PIXEL] & 0xFFFF, v1 = r[PATD + 1];
	if ((u32)b > 1 || f1 & 0x1E0003 || f2 & 0x8000 || x + n > 0xFFFF || (c & GOURD && (phrase || n > 1 || !b))) return 0;
	u32 v = b ? v1 & 0xFFFF : v1 & 0xFF; if (b) v |= v << 16; else v *= 0x01010101u;
	if (phrase && (r[PATD] != v || v1 != v)) return 0;
	const u32 width = ((4 | (f1 >> 9 & 3)) << (f1 >> 11 & 15)) >> 2, at = (r[A1BASE] & 0xFFFFF8) + (((r[A1PIXEL] >> 16) * width + x) << b), m1 = (8 >> b) - 1;
	if (at >= RAM_SIZE - 64) return 0;
#ifdef BLIT_CHECK
	small_at = at; if (blit_look) return 1;
#endif
	u32 x1 = x + n, x2 = (r[A2PIXEL] & 0xFFFF) + ((f2 >> 16 & 3) < 2 ? f2 & 0x80000 ? -n : n : 0);
	if (phrase) x1 = (x1 + m1) & ~m1;
	if (!(f2 & 0x30000)) { u32 k = f2 >> 3 & 7; if (k > 5) k = 5; const u32 m = (64 >> k) - 1; if (phrase) x2 += x & m; x2 = (x2 + m) & ~m; }
	r[A1PIXEL] = (r[A1PIXEL] & 0xFFFF0000) | (x1 & 0xFFFF); r[A2PIXEL] = (r[A2PIXEL] & 0xFFFF0000) | (x2 & 0xFFFF);
	blit_cost = (phrase ? ((n << b + 3) + 63) >> 6 : n) * 2 + 20; blit_stats.blits++; blit_stats.pixels += n;
	const int bytes = n << b; u8 *p = jag_ram + at;
	if (b) { u16 *o = (u16 *)p; if ((uintptr_t)o & 2) { *o++ = v; n--; } a32 *l = (a32 *)o; for (; n >= 2; n -= 2) *l++ = v; if (n) *(u16 *)l = v; }
	else { if (at & 1) { p[-1] = v; p++; n--; } for (; n >= 2; n -= 2, p += 2) *(u16 *)p = v; if (n) p[1] = v; }
	cpu_code_changed(at, bytes); return 1;
}
#ifdef BLIT_CHECK
#include <stdlib.h>
static int small_check(u32 c, int n, u32 f1, u32 f2) {
	static u32 was[0x28], is[0x28]; static u8 ram[256], got[256]; memcpy(was, blreg, sizeof was); blit_look = 1; if (!small(c, n, f1, f2)) { blit_look = 0; return 0; } blit_look = 0;
	{ const u32 a = small_at < 64 ? 0 : small_at - 64; memcpy(ram, jag_ram + a, 256); }
	if (!small(c, n, f1, f2)) return 0; void blit_(u32, int);
	const u32 a = small_at < 64 ? 0 : small_at - 64; const u32 cost = blit_cost; memcpy(is, blreg, sizeof is); memcpy(got, jag_ram + a, 256); memcpy(blreg, was, sizeof was); memcpy(jag_ram + a, ram, 256); blit_(c, 1);
	static int said, all; all++; if ((cost != blit_cost || memcmp(is, blreg, sizeof is) || memcmp(got, jag_ram + a, 256)) && said++ < 20) fprintf(stderr, "BLIT small differs: cmd %08X n %d f1 %08X f2 %08X cost %u %u px %X %X %X\n", c, n, f1, f2, cost, blit_cost, was[A1PIXEL], is[A1PIXEL], blreg[A1PIXEL]);
	return 1;
}
#define small small_check
#endif
void blit(u32 c) {
	if ((c & ~GOURD) == PATDSEL && blreg[COUNT] - 0x10001 < 32 && small(c, blreg[COUNT] & 0xFFFF, blreg[A1FLAGS], blreg[A2FLAGS])) return;
	void blit_(u32, int); blit_(c, 0);
}
void blit_(u32 c, int plain) {
	Side a1, a2; const u32 *r = blreg; u32 f1 = r[A1FLAGS], f2 = r[A2FLAGS];
	int n = r[COUNT] & 0xFFFF, lines = r[COUNT] >> 16;
	if (!n) n = 1;                          /* a program draws its lines this way, pixel by pixel, and needs no more */
	side(&a1, r[A1BASE], f1); side(&a2, r[A2BASE], f2);
	a1.x = r[A1PIXEL] << 16 | (r[A1FPIXEL] & 0xFFFF); a1.y = (r[A1PIXEL] & 0xFFFF0000) | r[A1FPIXEL] >> 16;
	a2.x = r[A2PIXEL] << 16; a2.y = r[A2PIXEL] & 0xFFFF0000;
	a1.mx = a1.my = a2.mx = a2.my = 0xFFFFFFFF;
	if (f2 & 0x8000) { a2.mx = r[A2MASK] << 16 | 0xFFFF; a2.my = r[A2MASK] | 0xFFFF; }
	a1.dy = a2.dy = f1 & 0x40000 ? 0x10000 : 0;                 /* the chip takes the bit of A1 for both */
	if (f1 & 0x100000) a1.dy = -a1.dy;
	if (f2 & 0x100000) a2.dy = -a2.dy;
	if ((f1 >> 16 & 3) == 3) { a1.dx = r[A1INC] << 16 | (r[A1FINC] & 0xFFFF); a1.dy = (r[A1INC] & 0xFFFF0000) | r[A1FINC] >> 16; if (f1 & 0x80000) a1.dx = -a1.dx; }
	a1.sx = a1.sy = a2.sx = a2.sy = 0;
	if (c & UPDA1F) { a1.sx = r[A1FSTEP] & 0xFFFF; a1.sy = r[A1FSTEP] >> 16; }
	if (c & UPDA1) { a1.sx |= r[A1STEP] << 16; a1.sy |= r[A1STEP] & 0xFFFF0000; }
	if (c & UPDA2) { a2.sx = r[A2STEP] << 16; a2.sy = r[A2STEP] & 0xFFFF0000; }
#ifdef TRAP
	if (getenv("BL")) fprintf(stderr, "blit %08X n %d x %d f1 %08X f2 %08X a1 %06X a2 %06X px %08X %08X st %08X %08X inc %08X %08X i %08X z %08X clip %08X pat %08X%08X src %08X%08X\n", c, n, lines, f1, f2, a1.base, a2.base, r[A1PIXEL], r[A2PIXEL], r[A1STEP], r[A2STEP], r[A1INC], r[A1FINC], r[IINC], r[ZINC], r[A1CLIP], r[PATD], r[PATD+1], r[SRCD], r[SRCD+1]);
#endif
	if (c & (GOURD | GOURZ | SRCSHADE)) shade_set();
	blit_cost = cost(c, c & DSTA2 ? f2 : f1, n, lines);
	blit_stats.blits++; blit_stats.pixels += n * lines;
	if ((u32)n * lines > 0x200000) lines = 0x200000 / (n ? n : 1);
#ifdef BLIT_CHECK
	extern void blit_check(u32, Side *, Side *, int, int); blit_check(c, &a1, &a2, n, lines);
#else
#ifdef SLOW                      /* on the PC: what is left to blit_any, by command and shape */
	{
		static struct { u32 c, f, n, px; } w[4096]; static int on; extern void blit_slow(int, void *); Side p = a1, q = a2; const u32 kind = (a1.bpp | a2.bpp << 4 | a1.phrase << 8 | a2.phrase << 9 | (a1.dx == 0x10000 && !a1.dy) << 10 | (a2.dx == 0x10000 && !a2.dy) << 11 | !!(f2 & 0x8000) << 12 | (a1.pitch > 1) << 13 | (a2.pitch > 1) << 14 | (blreg[A1CLIP] ? 1 : 0) << 15);
		if (!on) { on = 1; on_exit(blit_slow, w); }
		u32 h = ((c ^ kind * 40503) * 2654435761u) >> 20; while (w[h].px && (w[h].c != c || w[h].f != kind)) h = (h + 1) & 4095; w[h].c = c; w[h].f = kind; w[h].n++; slow_now = &w[h].px; if (!w[h].px) w[h].px = 1;
	}
#endif
	if (!quickly(c, &a1, &a2, n, lines)) { blit_stats.slow += n * lines; blit_any(c, &a1, &a2, n, lines); }
#endif
	blreg[A1PIXEL] = (a1.y & 0xFFFF0000) | (u32)a1.x >> 16; blreg[A1FPIXEL] = (u32)a1.y << 16 | (a1.x & 0xFFFF);
	blreg[A2PIXEL] = (a2.y & 0xFFFF0000) | (u32)a2.x >> 16;
}
#ifdef BLIT_CHECK                /* on the PC: both ways must leave the same memory and the same registers */
#include <stdlib.h>
void blit_check(u32 c, Side *a1, Side *a2, int n, int lines) {
	/* of each kind the first ones, then now and then one: a look costs a millisecond */
	static u16 seen[0x10000]; const u32 h = ((c ^ (blreg[A1FLAGS] & 0x1F8FFF) * 2654435761u ^ (blreg[A2FLAGS] & 0x1F8FFF) * 0x9E3779B1u) * 2654435761u) >> 16; if (seen[h] < 0xFFFF) seen[h]++;
	static u32 all; if (seen[h] > 40 && ++all % 997) { if (!quickly(c, a1, a2, n, lines)) blit_any(c, a1, a2, n, lines); return; }
	static u8 before[RAM_SIZE], quick[RAM_SIZE], g0[0x1000], g1[0x1000], d0[0x2000], d1[0x2000]; memcpy(g0, gpu.ram, 0x1000); memcpy(d0, dsp.ram, 0x2000); Side p = *a1, q = *a2; __typeof__(sh) s = sh, t;
	memcpy(before, jag_ram, RAM_SIZE);
	if (!quickly(c, &p, &q, n, lines)) { blit_any(c, a1, a2, n, lines); return; }
	memcpy(quick, jag_ram, RAM_SIZE); memcpy(jag_ram, before, RAM_SIZE); memcpy(g1, gpu.ram, 0x1000); memcpy(gpu.ram, g0, 0x1000); memcpy(d1, dsp.ram, 0x2000); memcpy(dsp.ram, d0, 0x2000); t = sh; sh = s;
	blit_any(c, a1, a2, n, lines);
	if (memcmp(quick, jag_ram, RAM_SIZE) || memcmp(g1, gpu.ram, 0x1000) || memcmp(d1, dsp.ram, 0x2000) || p.x != a1->x || p.y != a1->y || q.x != a2->x || q.y != a2->y) {
		static int said; if (said++ < 20) fprintf(stderr, "BLIT differs: cmd %08X n %d lines %d f1 %08X f2 %08X a1 %06X a2 %06X x %d %d\n", c, n, lines, blreg[A1FLAGS], blreg[A2FLAGS], a1->base, a2->base, p.x == a1->x, q.x == a2->x);
	}
}
#endif
void blit_state(int load) { state_io(blreg, sizeof blreg); KEEP(blit_cost); KEEP(sh); }
