/* Lists of sound commands, done natively: the program that Nintendo's own games of 1998 use, as in "1080".
 * Written after watching what rsp.c does with it; tests/host.c -a compares every task with it, bit by bit.
 * On the Dreamcast alistf.c does the same faster; this one is what it is measured against.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "n64.h"
static s16 D[0x900] __attribute__((aligned(32)));    /* the DMEM, in halves */
#define AT(a) (D + (((a) & 0xFFE) >> 1))
static struct { u32 in, out, count, loop; s16 vol[6]; u16 step[3]; int taps; s16 coef[8]; } a;
static s16 book[16][16];                            /* the second half of each row the other way round */
static inline s16 clamp(s32 v) { return (s16)v == v ? v : v < 0 ? -32768 : 32767; }

static void get(s16 *d, u32 from, u32 n) {
	from &= 0xFFFFF8; n = (n + 7) & ~7u; if (from + n > rdram_size) return; const u32 *s = &RAM32(from);
	for (u32 i = 0; i < n >> 2; i++, d += 2) { u32 v = s[i]; *(u32 *)d = v >> 16 | v << 16; }
}
static void put(const s16 *d, u32 to, u32 n) {
	to &= 0xFFFFF8; n = (n + 7) & ~7u; if (to + n > rdram_size) return; u32 *s = &RAM32(to);
	for (u32 i = 0; i < n >> 2; i++, d += 2) { u32 v = *(const u32 *)d; s[i] = v >> 16 | v << 16; }
}
static inline s32 dot(const s16 *p, const s16 *q, int n, s32 start) { while (n--) start += *p++ * *q++; return start; }
static inline s32 dot8(const s16 *p, const s16 *q) { s64 r = 0; for (int i = 0; i < 8; i++) r += p[i] * q[i]; r = (r + 0x4000) >> 15; return r > 40000 ? 40000 : r < -40000 ? -40000 : (s32)r; }

/* 16 samples from 9 bytes, or from 5 */
static const s16 *begin(int flags, u32 at, s16 *o) { if (flags & 1) memset(o, 0, 32); else get(o, flags & 2 ? a.loop : at, 32); return o; }
static __attribute__((noinline)) void adpcm(int flags, u32 at) {
	s16 *o = AT(a.out); u32 in = a.in; int n = a.count, small = flags & 4; begin(flags, at, o); s32 l1 = o[14], l2 = o[15]; o += 16;
#define BYTE(i) (((const u8 *)D)[((i) & 0xFFF) ^ 1])
	for (; n > 0; n -= 32) {
		int h = BYTE(in), sh = (small ? 14 : 12) - (h >> 4); const s16 *b = book[h & 15]; s16 r_[2 + 16], *r = r_ + 2; in++; if (sh < 0) sh = 0;
		if (small) for (int i = 0; i < 16; i += 4, in++) { int v = BYTE(in); r[i] = (s16)((v & 0xC0) << 8) >> sh; r[i + 1] = (s16)((v & 0x30) << 10) >> sh; r[i + 2] = (s16)((v & 0x0C) << 12) >> sh; r[i + 3] = (s16)((v & 3) << 14) >> sh; }
		else for (int i = 0; i < 16; i += 2, in++) { int v = BYTE(in); r[i] = (s16)((v & 0xF0) << 8) >> sh; r[i + 1] = (s16)((v & 0x0F) << 12) >> sh; }
		for (int k = 0; k < 16; k += 8, o += 8) {
			const s16 *q = r + k;
			o[0] = clamp((b[0] * l1 + b[15] * l2 + (q[0] << 11)) >> 11);
			for (int i = 1; i < 8; i++) o[i] = clamp(dot(q, b + 16 - i, i, b[i] * l1 + b[15 - i] * l2 + (q[i] << 11)) >> 11);
			l1 = o[6]; l2 = o[7];
		}
	}
	put(o - 16, at, 32);
}
static __attribute__((noinline)) void bytes(int flags, u32 at) {              /* samples with 8 bits */
	s16 *o = AT(a.out); u32 in = a.in; begin(flags, at, o); o += 16;
	for (int n = a.count; n > 0; n -= 32) for (int i = 0; i < 16; i++) *o++ = (s16)(BYTE(in++) << 8);
	put(o - 16, at, 32);
}
#ifndef DREAMCAST
u32 alist_loose[256], alist_n;                       /* for the comparison: only 10 of these 32 bytes mean something */
#endif
static const s16 *curve;                            /* 64 rows of 4, in the data of the program */
static s16 curve_[256];
static __attribute__((noinline)) void resample(int flags, u32 pitch, u32 at) {
	s16 st[16] = { 0 }; get(st, at, 32); if (flags & 1) memset(st, 0, 10);
	s16 *i = AT(a.in), *o = AT(a.out); u32 pos = (u16)st[4]; pitch <<= 1;
	if (flags & 2) { i -= 2; i[0] = st[0]; i[1] = st[2]; }
	else if (flags & 4) { i -= 8; for (int k = 0; k < 8; k++) i[k] = st[k >> 1]; }
	else { i -= 4; memcpy(i, st, 8); }
	for (int n = a.count; n > 0; n -= 16) for (int k = 0; k < 8; k++, pos += pitch) {
		const s16 *s = i + (pos >> 16), *c = curve + (pos >> 8 & 0xFC);
#define MULF(x, y) (((x) * (y) + 0x4000) >> 15)
		s32 p = MULF(s[0], c[0]) + MULF(s[1], c[1]), q = MULF(s[2], c[2]) + MULF(s[3], c[3]);
		if (__builtin_expect((s16)p != p, 0)) p = clamp(p); if (__builtin_expect((s16)q != q, 0)) q = clamp(q);
		*o++ = clamp(p + q);
	}
	memcpy(st, i + (pos >> 16), 8); st[4] = (s16)pos; put(st, at, 32);
#ifndef DREAMCAST
	alist_loose[alist_n++ & 255] = at & 0xFFFFF8;
#endif
}
static __attribute__((noinline)) void hold(u32 pitch, u32 frac) {             /* no curve at all */
	u32 pos = a.in << 16 | (frac & 0xFFFF); s16 *o = AT(a.out); pitch = (pitch & 0xFFFF) << 2;
	for (int n = a.count; n > 0; n -= 8) for (int k = 0; k < 4; k++, pos += pitch) *o++ = *AT(pos >> 16);
}
static __attribute__((noinline)) void filter(int flags, u32 w0, u32 at) {
	if (flags > 1) { a.taps = w0 & 0xFFFF; s16 c[8]; get(c, at, 16); for (int i = 0; i < 8; i++) a.coef[7 - i] = c[i]; return; }
	static s16 x[8 + 0x800]; s16 *d = AT(w0); int n = (a.taps + 15) >> 4 << 3; if (n < 8) n = 8; if (n > 0x7F8) n = 0x7F8;
	if (flags) memset(x, 0, 16); else get(x, at, 16);
	memcpy(x + 8, d, n * 2); put(x + n, at, 16);
	for (int i = 0; i < n; i++) d[i] = clamp(dot8(x + i + 1, a.coef));
}
static __attribute__((noinline)) void envelope(u32 w0, u32 w1) {
	const s16 *i = AT(w0 >> 12 & 0xFF0); s16 *o[4]; for (int k = 0; k < 4; k++) o[k] = AT(k < 3 ? w1 >> (20 - k * 8) & 0xFF0 : w1 << 4 & 0xFF0);
	int x0 = w0 & 2 ? -1 : 0, x1 = w0 & 1 ? -1 : 0, x2 = w0 & 8 ? -4 : 0, x3 = w0 & 4 ? -2 : 0; if (w0 & 16) { s16 *t = o[2]; o[2] = o[3]; o[3] = t; }
	u16 *v = (u16 *)a.vol; const u16 s0 = a.step[0] * 2, s1 = a.step[1] * 2, s2 = a.step[2] * 2;
#define ADD(p, v) do { s32 t_ = *(p) + (v); *(p)++ = (s16)t_ == t_ ? t_ : clamp(t_); } while (0)
	int wet = v[4] | v[5] | s2 | x2 | x3;
	for (int n = w0 >> 8 & 255; n > 0; n -= 16) {
		for (int h = 0; h < 2; h++) {
			const u32 l = v[h], r = v[2 + h], w = v[4 + h];
			if (wet) for (int k = 0; k < 8; k++) {
				s32 s = *i++, p = ((s32)(s * l) >> 16) ^ x0, q = ((s32)(s * r) >> 16) ^ x1; ADD(o[0], p); ADD(o[1], q);
				p = ((s32)(p * w) >> 16) ^ x2; q = ((s32)(q * w) >> 16) ^ x3; ADD(o[2], p); ADD(o[3], q);
			} else { for (int k = 0; k < 8; k++) { s32 s = *i++, p = ((s32)(s * l) >> 16) ^ x0, q = ((s32)(s * r) >> 16) ^ x1; ADD(o[0], p); ADD(o[1], q); } o[2] += 8; o[3] += 8; }
		}
		v[0] += s0; v[1] += s0; v[2] += s1; v[3] += s1; v[4] += s2; v[5] += s2; wet = v[4] | v[5] | s2 | x2 | x3;
	}
}
static __attribute__((noinline)) void mix(int n, int gain, const s16 *i, s16 *o) {
	n = (n + 31) >> 5 << 4; if (n < 16) n = 16; gain = (s16)gain;
	if (!gain) { for (; n--; o++) *o = (*o * 0x7FFF + 0x4000) >> 15; return; }
	while (n--) { s32 v = *o * 0x7FFF + 0x4000, w = *i++ * gain; if (__builtin_add_overflow(v, w, &v)) v = w < 0 ? -0x7FFFFFFF : 0x7FFFFFFF; v >>= 15; *o++ = (s16)v == v ? v : clamp(v); }
}

#ifdef __sh__
#define alist_task alist_exactly                    /* there it is alistf.c */
#endif
s16 *alist_memory(void) { return D; }
int alist_kind(u32 data) {                          /* 1, 7, 8, 9: Nintendo's own, 2: the one of the development tools, which most others use, 3: the newer one of the tools, 4: like 2, but volumes grow evenly, 5: the same with the tables of 2, 6: Nintendo's own of 1996 */
	if (data + 0x2E0 >= rdram_size || data & 3) return 0;
	{ u32 o = RAM32(data) - 0x10EC139C; if ((!o || o == 0x40004) && RAM32(data + 4) == 0x119C1A64 + o && RAM32(data + 8) == 0x11C817EC + o && RAM32(data + 24) == 0x1C8412D4 + o) return 3; }
	if (RAM32(data) != 1) return 0;
	if (RAM32(data + 16) == 0x11181470 && RAM32(data + 40) == 0x1DC8138C) return 5; if (RAM32(data + 16) == 0x11181350 && RAM32(data + 20) == 0x11DC1118 && RAM32(data + 32) == 0x12301118) return 6;
	static const u32 first[8] = { 0x11181470, 0x11DC1B38, 0x1214187C, 0x125412D0, 0x12EC1328, 0x140C1294, 0x1E24138C, 0x170C144C };
	if (RAM32(data + 16) == 0x1F08122C && RAM32(data + 20) == 0x11481EB8) return 7; if (RAM32(data + 16) == 0x1CD01250 && RAM32(data + 20) == 0x116C10A8) return 8; if (RAM32(data + 16) == 0x110412CC && RAM32(data + 20) == 0x11C81104) return 9;
	if (RAM32(data + 16) == 0x1F38122C) return 1; if (RAM32(data + 16) == 0x111814A4 && RAM32(data + 40) == 0x1E3C1390) return 4; for (int i = 0; i < 8; i++) if (RAM32(data + 16 + i * 4) != first[i]) return 0; return 2;
}
/* The older ones of number 1 (7, 8, 9: of 1998, 1998 and 1997) have the same commands with a few exceptions. This makes the first word
 * of a command what it would be there; 27 to 29 are what only the oldest has: a filter with the book, left and right, and a window */
u32 alist_as_1(int kind, u32 x) {
	const u32 c = x >> 24 & 31, by = x & 0xFFFFFF;
	if (c == 19) return (x & ~31u) | (kind == 8 ? 0 : x & 3) | (x & 4) << 2;       /* only the direct ones can be turned round, in one of them not even those */
	if (kind == 7) return x; if (c == 1) return x & ~0x40000u; if (c == 26) return by | 9 << 24;
	if (kind == 9) { if (c == 14) return by | 27 << 24; if (c == 13) return by | 28u << 24; if (c == 25) return by | 29u << 24; if (c == 24) return by | 14 << 24; }
	return x;
}

/* ---- the program of the development tools. Its memory begins at 0x5C0, an address has a segment, and volumes grow by a factor:
 * eight of them for eight samples, each multiplied by the rate until it is at its target */
#define BASE1 0x5C0
static s16 scratch[48];                             /* what is kept in memory of voices passes through here; some of it stays from the one before */
static void resample1(int flags, u32 pitch, u32 at) {
	u32 from = a.in; const u32 in = a.in; s16 *w = scratch;
	if (flags & 1) { w[4] = 0; memset(w, 0, 8); } else get(w, at, 32);
	if (flags & 2) { for (int k = 0; k < 8; k++) *AT(from - 16 + k * 2) = w[8 + k]; from -= w[5]; }
	from -= 8; for (int k = 0; k < 4; k++) *AT(from + k * 2) = w[k];
	const s16 *i = AT(from); s16 *o = AT(a.out); u32 pos = (u16)w[4]; pitch <<= 1;
	for (int n = (s16)a.count; ; ) {
		for (int k = 0; k < 8; k++, pos += pitch) {
			const s16 *s = i + (pos >> 16), *c = curve + (pos >> 8 & 0xFC);
			*o++ = clamp(clamp(MULF(s[0], c[0]) + MULF(s[1], c[1])) + clamp(MULF(s[2], c[2]) + MULF(s[3], c[3])));
		}
		if ((n -= 16) <= 0) break;
	}
	u32 end = from + (pos >> 16) * 2; w[4] = pos; memcpy(w, AT(end), 8);
	end += 8; int over = (end - in) & 15; end -= over; w[5] = over ? 16 - over : 0; memcpy(w + 8, AT(end), 16); put(w, at, 32);
}
static void grow(s32 *v, u32 rate) {                /* by a factor of 16.16 */
	for (int i = 0; i < 8; i++) {
		s64 t = (s64)(((u32)(u16)v[i] * (rate & 0xFFFF)) >> 16) + (s64)(v[i] >> 16) * (rate & 0xFFFF) + (s64)(u16)v[i] * (s16)(rate >> 16) + (s64)(v[i] >> 16) * (s16)(rate >> 16) * 65536;
		s64 h = t >> 16; v[i] = h > 32767 ? 0x7FFFFFFF : h < -32768 ? (s32)0x80000000 : (s32)t;
	}
}
static void limit(s32 *v, u32 rate, s16 to) { for (int i = 0; i < 8; i++) { s16 h = v[i] >> 16; if ((s16)(rate >> 16) > 0 ? (u16)h >= (u16)to : h < to) v[i] = (s32)to * 65536 + (u16)v[i]; } }
static u16 regs1[16];                               /* in, out, count, volumes left and right, dry right, wet left and right, target and rate left (or the loop), target and rate right, dry, wet */
static int even1;                                   /* program 4 */
static void grow_even(s32 *v, u32 rate) { for (int i = 0; i < 8; i++) { s64 t = (s64)v[i] + (s32)rate; s32 h = clamp((s32)(t >> 16)); v[i] = h * 65536 + (u16)t; } }
static void envelope1(int flags, u32 at) {
	s32 v[2][8]; u16 q[8]; s16 *w = scratch; int first = flags & 1, n = (s16)a.count;
	if (first) memcpy(q, regs1 + 8, 16);
	else { get(w, at, 80); for (int i = 0; i < 8; i++) { v[0][i] = w[i] * 65536 + (u16)w[8 + i]; v[1][i] = w[16 + i] * 65536 + (u16)w[24 + i]; q[i] = w[32 + i]; } }
	const u32 rate[2] = { (u32)q[1] << 16 | q[2], (u32)q[4] << 16 | q[5] }; const s16 to[2] = { q[0], q[3] };
	if (first) for (int c = 0; c < 2; c++) {
		static const u16 part[8] = { 0x2000, 0x4000, 0x6000, 0x8000, 0xA000, 0xC000, 0xE000, 0xFFFF }; s16 vol = regs1[3 + c];
		s64 p = (s64)vol * (rate[c] & 0xFFFF) + (s64)vol * (s16)(rate[c] >> 16) * 65536; s32 h = clamp(p >> 16 > 40000 ? 40000 : p >> 16 < -40000 ? -40000 : (s32)(p >> 16)); u16 l = p; h = clamp(h - vol);
		if (even1) l = rate[c], h = (s16)(rate[c] >> 16);
		for (int i = 0; i < 8; i++) { s64 t = (((u32)part[i] * l) >> 16) + (s64)part[i] * h + (s64)vol * 65536; v[c][i] = t > 0x7FFFFFFF ? 0x7FFFFFFF : t < -0x7FFFFFFFLL - 1 ? (s32)0x80000000 : (s32)t; }
	}
	const s16 *i = AT(a.in); s16 *o[4] = { AT(a.out), AT(regs1[5]), AT(regs1[6]), AT(regs1[7]) }; int buses = flags & 8 ? 4 : 2;
	for (;; first = 0) {
		if (!first) { if (even1) grow_even(v[0], rate[0]), grow_even(v[1], rate[1]); else grow(v[0], rate[0]), grow(v[1], rate[1]); }
		limit(v[0], rate[0], to[0]); limit(v[1], rate[1], to[1]);
		for (int b = 0; b < buses; b++) for (int k = 0; k < 8; k++) {
			s32 g = clamp(((v[b & 1][k] >> 16) * (s16)q[6 + (b >> 1)] * 2 + 0x8000) >> 16);
			*o[b] = clamp((s32)(((s64)*o[b] * 0x7FFF * 2 + 0x8000 + (s64)i[k] * g * 2) >> 16)); o[b]++;
		}
		i += 8; n -= 16; if (n <= 0 && !first) break;
	}
	for (int k = 0; k < 8; k++) { w[k] = v[0][k] >> 16; w[8 + k] = v[0][k]; w[16 + k] = v[1][k] >> 16; w[24 + k] = v[1][k]; w[32 + k] = q[k]; }
	put(w, at, 80);
}
static void pole1(int flags, u32 gain, u32 at, u32 books) {
	s16 *w = scratch, *c = AT(books), *i = AT(a.in), *o = AT(a.out), t[8]; int n = (s16)a.count; if (!n) return;
	if (flags & 1) w[0] = w[1] = 0; else get(w, at, 8);
	for (int k = 0; k < 8; k++) { t[k] = c[8 + k]; c[8 + k] = (c[8 + k] * (s32)(u16)(gain << 2)) >> 16; }
	s32 l1 = w[2], l2 = w[3];
	do {
		s16 r[8]; for (int k = 0; k < 8; k++) { s64 v = (s64)c[k] * l1 + (s64)t[k] * l2 + (s64)i[k] * (s16)gain; for (int j = 0; j < k; j++) v += (s64)c[8 + k - 1 - j] * i[j]; v >>= 14; r[k] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
		memcpy(o, r, 16); l1 = r[6]; l2 = r[7]; i += 8; o += 8;
	} while ((n -= 16) > 0);
	memcpy(w, o - 4, 8); put(w, at, 8);
}
static void task1(const u32 *w, const u32 *end) {
	u32 seg[16] = { 0 }; s16 t[128];
	for (; w < end; w += 2) {
		u32 x = w[0], y = w[1], at = (seg[y >> 24 & 15] + (y & 0xFFFFFF)) & 0xFFFFFF, lo = (x + BASE1) & 0xFFFF, hi = x >> 16 & 255, yh = ((y >> 16) + BASE1) & 0xFFFF, yl = (y + BASE1) & 0xFFFF; int k;
		a.in = regs1[0]; a.out = regs1[1]; a.count = regs1[2]; a.loop = (u32)regs1[8] << 16 | regs1[9];
		switch (x >> 24 & 15) {
		case 1: adpcm(hi & 3, at); break;
		case 2: if ((k = y & 0xFFFF)) do { memset(AT(lo & ~7), 0, 16); lo += 16; } while ((k -= 16) > 0); break;
		case 3: envelope1(hi, at); break;
		case 4: if (a.count) get(AT(a.in & ~7), at, a.count); break;
		case 5: resample1(hi, x & 0xFFFF, at); break;
		case 6: if (a.count) put(AT(a.out & ~7), at, a.count); break;
		case 7: seg[y >> 24 & 15] = y & 0xFFFFFF; break;
		case 8: if (hi & 8) { regs1[5] = lo; regs1[6] = yh; regs1[7] = yl; } else { regs1[0] = lo; regs1[1] = yh; regs1[2] = y; } break;
		case 9: if (hi & 8) { regs1[14] = x; regs1[15] = y; } else if (hi & 4) regs1[hi & 2 ? 3 : 4] = x; else { u16 *r = regs1 + (hi & 2 ? 8 : 11); r[0] = x; r[1] = y >> 16; r[2] = y; } break;
		case 10: if ((k = y & 0xFFFF)) do { memcpy(t, AT(lo), 16); memcpy(AT(yh), t, 16); lo += 16; yh += 16; } while ((k -= 16) > 0); break;
		case 11: k = (x & 0xFFFF) > 256 ? 256 : x & 0xFFFF; get(AT(0x4C0), at, k); { const s16 *b = AT(0x4C0); for (int r = 0; r < 8; r++) for (int i = 0; i < 8; i++) { book[r][i] = b[r * 16 + i]; book[r][15 - i] = b[r * 16 + 8 + i]; } } break;
		case 12: if (a.count) { s16 *o = AT(yl); const s16 *i = AT(yh); for (int n = (a.count + 31) >> 5 << 4; n--; o++) *o = clamp((s32)(((s64)*o * 0x7FFF * 2 + 0x8000 + (s64)*i++ * (s16)x * 2) >> 16)); } break;
		case 13: if (a.count) { s16 *d = AT(a.out); const s16 *l = AT(yh), *r = AT(yl); for (int n = (a.count + 15) >> 4 << 3; n--; ) { *d++ = *l++; *d++ = *r++; } } break;
		case 14: pole1(hi, x & 0xFFFF, at, 0x4C0); break;
		case 15: regs1[8] = at >> 16; regs1[9] = at; break;
		}
	}
}
/* ---- Nintendo's own of 1996: most of it is the one of the development tools with its memory at 0x450, but voices are mixed as in
 * the one of 1998. Volumes change every 8 samples, the one of the echo stays */
#define BASEM 0x450
static u16 volm[3], stepm[2];
static void envelopem(u32 w0, u32 w1) {
	const s16 *i = AT((w0 >> 12 & 0xFF0) + BASEM); s16 *o[4]; for (int k = 0; k < 4; k++) o[k] = AT((k < 3 ? w1 >> (20 - k * 8) & 0xFF0 : w1 << 4 & 0xFF0) + BASEM);
	const int x0 = w0 & 2 ? -1 : 0, x1 = w0 & 1 ? -1 : 0; int n = w0 >> 8 & 255;
	do {
		for (int k = 0; k < 8; k++) {
			s32 s = *i++, p = ((s32)(s * (u32)volm[0]) >> 16) ^ x0, q = ((s32)(s * (u32)volm[1]) >> 16) ^ x1; ADD(o[0], p); ADD(o[1], q);
			p = (s32)(p * (u32)volm[2]) >> 16; q = (s32)(q * (u32)volm[2]) >> 16; ADD(o[2], p); ADD(o[3], q);
		}
		volm[0] += stepm[0]; volm[1] += stepm[1];
	} while ((n -= 8) > 0);
}
static void taskm(const u32 *w, const u32 *end) {
	static u32 seg[16];
	for (; w < end; w += 2) {
		u32 x = w[0], y = w[1], at = (seg[y >> 24 & 15] + (y & 0xFFFFFF)) & 0xFFFFFF, lo = (x + BASEM) & 0xFFFF, hi = x >> 16 & 255, yh = ((y >> 16) + BASEM) & 0xFFFF, yl = (y + BASEM) & 0xFFFF; int k, n = x >> 12 & 0xFF0;
		switch (x >> 24 & 127) {
		case 1: adpcm(hi & 3, at); break;
		case 2: if ((k = y & 0xFFFF)) do { memset(AT(lo), 0, 16); lo += 16; } while ((k -= 16) > 0); break;
		case 5: resample1(hi, x & 0xFFFF, at); break;
		case 7: seg[y >> 24 & 15] = y & 0xFFFFFF; break;
		case 8: if (!(hi & 8)) { a.in = lo; a.out = yh; a.count = y & 0xFFFF; } break;
		case 10: if ((k = y & 0xFFFF)) do { s16 t[8]; memcpy(t, AT(lo), 16); memcpy(AT(yh), t, 16); lo += 16; yh += 16; } while ((k -= 16) > 0); break;
		case 11: k = (x & 0xFFFF) > 256 ? 256 : x & 0xFFFF; get(AT(0x3D0), at, k); { const s16 *b = AT(0x3D0); for (int r = 0; r < 8; r++) for (int i = 0; i < 8; i++) { book[r][i] = b[r * 16 + i]; book[r][15 - i] = b[r * 16 + 8 + i]; } } break;
		case 12: { s16 *o = AT(yl); const s16 *i = AT(yh); for (k = n < 32 ? 16 : (n + 31) >> 5 << 4; k--; o++) *o = clamp((s32)(((s64)*o * 0x7FFF * 2 + 0x8000 + (s64)*i++ * (s16)x * 2) >> 16)); break; }
		case 13: if (a.count) { s16 *d = AT(a.out); const s16 *l = AT(yh), *r = AT(yl); for (k = (a.count + 15) >> 4 << 3; k--; ) { *d++ = *l++; *d++ = *r++; } } break;
		case 14: pole1(hi, x & 0xFFFF, at, 0x3D0); break;
		case 15: a.loop = at; break;
		case 16: do { s16 *d = AT(yh); const s16 *s = AT(lo); k = y & 0xFFFF; do { memmove(d, s, 32); d += 16; s += 16; yh += 32; lo += 32; } while ((k -= 32) > 0); } while (--hi > 0 && hi < 256); break;
		case 17: { s16 *d = AT(yl); const s16 *s = AT(yh); k = x & 0xFFFF; do { for (int i = 0; i < 8; i++, s += 2) *d++ = *s; } while ((k -= 8) > 0); break; }
		case 18: volm[2] = x >> 8 & 0xFF00; stepm[0] = y >> 16; stepm[1] = y; break;
		case 19: envelopem(x, y); break;
		case 20: if (n) get(AT(lo & ~7), at, n); break;
		case 21: if (n) put(AT(lo & ~7), at, n); break;
		case 22: volm[0] = y >> 16; volm[1] = y; break;
		}
	}
}
/* ---- the newer program of the development tools: every buffer has its place and 184 samples, and volumes grow evenly */
enum { BASEN = 0x4F0, N_IN2 = 0x660, N_DRY_L = 0x9D0, N_DRY_R = 0xB40, N_WET_L = 0xCB0, N_WET_R = 0xE20, N_BYTES = 0x170 };
static u16 regsn[9];                                /* target and rate left, target and rate right, dry, wet, volume left */
static void resamplen(int first, u32 pitch, u32 from, u32 to, u32 at) {
	s16 *w = scratch, *o = AT(to), *i = AT(from - 8); if (first) memset(w, 0, 10); else get(w, at, 16); memcpy(i, w, 8); u32 pos = (u16)w[4]; pitch <<= 1;
	for (int n = N_BYTES / 2; n--; pos += pitch) { const s16 *s = i + (pos >> 16), *c = curve + (pos >> 8 & 0xFC); *o++ = clamp(clamp(MULF(s[0], c[0]) + MULF(s[1], c[1])) + clamp(MULF(s[2], c[2]) + MULF(s[3], c[3]))); }
	memcpy(w, i + (pos >> 16), 8); w[4] = pos; put(w, at, 16);
}
static void envelopen(int first, s16 right, u32 at) {
	s32 v[2][8]; u16 q[8]; s16 *w = scratch; if (first) memcpy(q, regsn, 16); else { get(w, at, 80); for (int i = 0; i < 8; i++) { v[0][i] = w[i] * 65536 + (u16)w[8 + i]; v[1][i] = w[16 + i] * 65536 + (u16)w[24 + i]; q[i] = w[32 + i]; } }
	const s16 *i = AT(BASEN); s16 *o[4] = { AT(N_DRY_L), AT(N_DRY_R), AT(N_WET_L), AT(N_WET_R) };
	for (int n = 0; n < N_BYTES; n += 16, i += 8) {
		for (int c = 0; c < 2; c++) {
			const s16 to = q[c * 3], rh = q[c * 3 + 1]; const u16 rl = q[c * 3 + 2];
			for (int k = 0; k < 8; k++) {
				static const u16 part[8] = { 0x2000, 0x4000, 0x6000, 0x8000, 0xA000, 0xC000, 0xE000, 0xFFFF }; s32 h; u16 l;
				if (first && !n) { s64 t = (((u32)part[k] * rl) >> 16) + (s64)part[k] * rh + (s64)(c ? right : (s16)regsn[8]) * 65536; h = t > 0x7FFFFFFF ? 0x7FFFFFFF : t < -0x7FFFFFFFLL - 1 ? (s32)0x80000000 : (s32)t; l = h; h >>= 16; }
				else { u32 t = (u16)v[c][k] + rl; l = t; h = clamp((v[c][k] >> 16) + rh + (int)(t >> 16)); }
				if (rh < 0 ? h < to : h > to) h = to; v[c][k] = h * 65536 + l;
			}
		}
		for (int b = 0; b < 4; b++) for (int k = 0; k < 8; k++) {
			s32 g = clamp(((v[b & 1][k] >> 16) * (s16)q[6 + (b >> 1)] * 2 + 0x8000) >> 16);
			*o[b] = clamp((s32)(((s64)*o[b] * 0x7FFF * 2 + 0x8000 + (s64)i[k] * g * 2) >> 16)); o[b]++;
		}
	}
	for (int k = 0; k < 8; k++) { w[k] = v[0][k] >> 16; w[8 + k] = v[0][k]; w[16 + k] = v[1][k] >> 16; w[24 + k] = v[1][k]; w[32 + k] = q[k]; }
	put(w, at, 80);
}
static void taskn(const u32 *w, const u32 *end) {
	memset(regsn, 0, sizeof regsn);
	for (; w < end; w += 2) {
		u32 x = w[0], y = w[1], at = y & 0xFFFFFF, lo = (x & 0xFFFF) + BASEN; int k, n = x >> 12 & 0xFFF; s16 t[8];
		switch (x >> 24 & 127) {
		case 1: a.in = (y >> 12 & 15) + BASEN; a.out = (y & 0xFFF) + BASEN; a.count = y >> 16 & 0xFFF; adpcm(y >> 28 & 3, x & 0xFFFFFF); break;
		case 2: k = y & 0xFFFF; do { memset(AT(lo & ~7), 0, 16); lo += 16; } while ((k -= 16) > 0); break;
		case 3: envelopen(x >> 16 & 1, x, at); break;
		case 4: if (n) get(AT(((x & 0xFFF) + BASEN) & ~7), at, n); break;
		case 5: resamplen(y >> 30, y >> 14 & 0xFFFF, (y >> 2 & 0xFFF) + BASEN, y & 3 ? N_IN2 : BASEN, x & 0xFFFFFF); break;
		case 6: if (n) put(AT(((x & 0xFFF) + BASEN) & ~7), at, n); break;
		case 9: { int f = x >> 16; if ((f & 6) == 6) { regsn[8] = x; regsn[6] = y >> 16; regsn[7] = y; } else { u16 *r = regsn + (f & 4 ? 3 : 0); r[0] = x; r[1] = y >> 16; r[2] = y; } break; }
		case 10: { u32 to = (y >> 16) + BASEN; k = y & 0xFFFF; do { memcpy(t, AT(lo), 16); memcpy(AT(to), t, 16); lo += 16; to += 16; } while ((k -= 16) > 0); break; }
		case 11: k = (x & 0xFFFF) > 256 ? 256 : x & 0xFFFF; get(AT(0x3F0), at, k); { const s16 *b = AT(0x3F0); for (int r = 0; r < 8; r++) for (int i = 0; i < 8; i++) { book[r][i] = b[r * 16 + i]; book[r][15 - i] = b[r * 16 + 8 + i]; } } break;
		case 12: { s16 *o = AT((y & 0xFFFF) + BASEN); const s16 *i = AT((y >> 16) + BASEN); for (k = N_BYTES / 2; k--; o++) *o = clamp((s32)(((s64)*o * 0x7FFF * 2 + 0x8000 + (s64)*i++ * (s16)x * 2) >> 16)); break; }
		case 13: { s16 *d = AT(BASEN); const s16 *l = AT(N_DRY_L), *r = AT(N_DRY_R); for (k = N_BYTES / 2; k--; ) { *d++ = *l++; *d++ = *r++; } break; }
		case 14: regsn[5] = y; break;               /* its table leads there, into the middle of number 9 */
		case 15: a.loop = at; break;
		}
	}
}
void alist_task(u32 list, u32 size, u32 data) {
	static u32 have; int kind = alist_kind(data), one = kind == 2 || kind == 4 || kind == 5; even1 = kind == 4 || kind == 5;
	if (have != data || !curve) { for (int i = 0; i < 256; i++) curve_[i] = RAM16(data + (kind == 3 ? 0xB0 : kind == 6 || kind == 9 ? 0x100 : kind == 4 ? 0xD0 : one ? 0xC0 : 0xE0) + i * 2); curve = curve_; have = data; }
	list &= 0x7FFFF8; if (list + size > rdram_size) return;
	if (kind == 3) { for (int i = BASEN; i < 0x800; i += 2) D[i / 2] = data + i < rdram_size ? RAM16(data + i) : 0; taskn(&RAM32(list), &RAM32(list + size)); return; }
	if (kind == 6) { taskm(&RAM32(list), &RAM32(list + size)); return; }
	if (one) { for (int i = 0; i < 288; i++) D[BASE1 / 2 + i] = data + BASE1 + i * 2 < rdram_size ? RAM16(data + BASE1 + i * 2) : 0; memset(regs1, 0, sizeof regs1); task1(&RAM32(list), &RAM32(list + size)); return; }
	static const u16 left_[8] = { 0, 1, 2, 0xFFFF, 0x20, 0x800, 0x7FFF, 0x4000 }; static u16 left[8];
	for (const u32 *w = &RAM32(list), *end = w + (size >> 2); w < end; w += 2) {
		u32 x = kind == 1 ? w[0] : alist_as_1(kind, w[0]), y = w[1], at = y & 0xFFFFFF, lo = x & 0xFFFF, hi = x >> 16 & 255, yh = y >> 16, yl = y & 0xFFFF; int n = x >> 12 & 0xFF0;
		switch (x >> 24 & 31) {                 /* the register, twice itself, leaves carries for the first sum of number 4 */
		case 1: case 12: case 27: memcpy(left, left_, 16); if ((x >> 24 & 31) == 27) left[5] = lo; break; case 5: case 7: memset(left, 0, 16); break;
		}
		switch (x >> 24 & 31) {
		case 1: adpcm(hi, at); break;
		case 2: for (int k = yl; k > 0; k -= 16, lo += 16) memset(AT(lo), 0, 16); break;
		case 4: { s16 *d = AT(yl); const s16 *s = AT(yh); for (int k = 0; k < 8; k++) { ADD(d, *s++ + (left[k] >> 15)); left[k] *= 2; }
			for (int k = 8; k < 32; k++) ADD(d, *s++); n -= 64; if (n > 0) do { for (int k = 0; k < 32; k++) ADD(d, *s++); } while ((n -= 64) > 0); break; }
		case 5: resample(hi, lo, at); break;
		case 6: hold(lo, yl); break;
		case 7: filter(hi, x, y); break;
		case 8: a.in = lo; a.out = yh; a.count = yl; break;
		case 9: { s16 t[64]; memcpy(t, AT(lo), 128); if (!hi) hi = 1; for (; hi--; yh += 128) memcpy(AT(yh), t, 128); break; }
		case 10: { s16 *d = AT(yh); const s16 *s = AT(lo); for (int k = yl; k > 0; k -= 16, d += 8, s += 8) { s16 t[8]; memcpy(t, s, 16); memcpy(d, t, 16); } break; }
		case 11: { static s16 t[256]; int k = lo > 512 ? 512 : lo; get(t, at, k); if (kind == 9) get(AT(0x3C0), at, k);
			for (int r = 0; r < k >> 5; r++) for (int i = 0; i < 8; i++) { book[r][i] = t[r * 16 + i]; book[r][15 - i] = t[r * 16 + 8 + i]; } break; }
		case 12: mix(n, lo, AT(yh), AT(yl)); break;
		case 13: { s16 *d = AT(lo); const s16 *l = AT(yh), *r = AT(yl); do { for (int k = 0; k < 4; k++) { *d++ = *l++; *d++ = *r++; } } while ((n -= 8) > 0); break; }
		case 14: { s16 *d = AT(yh); s32 g = x >> 4 & 0xF000, h = x >> 20 & 15; for (int k = lo; ; ) { for (int i = 0; i < 16; i++, d++) *d = clamp(((*d * g) >> 16) + *d * h); if ((k -= 32) <= 0) break; } break; }
		case 15: a.loop = at; break;
		case 16: { do { s16 *d = AT(yh); const s16 *s = AT(lo); int k = yl; do { memmove(d, s, 32); d += 16; s += 16; yh += 32; lo += 32; } while ((k -= 32) > 0); } while (--hi > 0 && hi < 256); break; }
		case 17: { s16 *d = AT(yl); const s16 *s = AT(yh); int k = lo; do { for (int i = 0; i < 8; i++, s += 2) *d++ = *s; } while ((k -= 8) > 0); break; }
		case 18: a.vol[4] = x >> 8 & 0xFF00; a.vol[5] = a.vol[4] + x; a.step[2] = x; a.step[0] = yh; a.step[1] = yl; break;
		case 19: if (kind == 8 && !(u16)a.vol[5]) { s16 s = a.step[2]; a.vol[4] = a.step[2] = 0; envelope(x, y); a.step[2] = s; } else envelope(x, y); break;      /* it looks once whether there is an echo */
		case 20: if (n) get(AT(lo & ~7), at, n); break;
		case 21: if (n) put(AT(lo & ~7), at, n); break;
		case 22: a.vol[0] = yh; a.vol[1] = yh + a.step[0]; a.vol[2] = yl; a.vol[3] = yl + a.step[1]; break;
		case 23: bytes(hi, at); break;
		case 27: pole1(hi, lo, at, 0x3C0); break;
		case 28: { s16 *d = AT(a.out); const s16 *l = AT(yh), *r = AT(yl); for (int k = a.count; k > 0; k -= 16) for (int i = 0; i < 8; i++) { *d++ = *l++; *d++ = *r++; } break; }
		case 29: { s16 *d = AT(yh); const s16 *s = AT(yl + hi); int k = lo; do for (int i = 0; i < 32; i++, d++) *d = clamp(*d * s[i]); while ((k -= 64) > 0); break; }
		}
	}
}
