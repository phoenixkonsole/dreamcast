/* Lists of sound commands, done natively: the program that Nintendo's own games of 1998 use, as in "1080".
 * Written after watching what rsp.c does with it; tests/host.c -a compares every task with it, bit by bit.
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
#if defined(__sh__) && !defined(PLAIN)
#define FAST 1                                      /* alist_asm.S; what it rounds may be off by one */
void al_unpack(const s16 *x, const s16 *table, s16 *o); void al_wet(const u32 *e), al_dry(const u32 *e); void al_mix(int n, int gain, const s16 *from, s16 *to);
u32 al_rate(const s16 *from, s16 *to, u32 pos, u32 step, int n, const s16 *curve);
void al_filter(const s16 *from, s16 *to, const s16 *factors, int n); void al_same(const s16 *from, s16 *to, const s16 *row, int n); void al_add(int n, const s16 *from, s16 *to);
static s16 table[16][52]; static u32 tables;
static void make_table(int k) { s16 *t = table[k]; const s16 *b = book[k]; for (int i = 0; i < 8; i++) { *t++ = b[i]; *t++ = b[15 - i]; for (int j = 0; j < i; j++) *t++ = b[16 - i + j]; *t++ = 2048; } tables |= 1u << k; }
#endif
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
#ifdef FAST
		h &= 15; if (!(tables >> h & 1)) make_table(h);
		r_[0] = o[-2]; r_[1] = o[-1]; al_unpack(r_, table[h], o); r_[8] = o[6]; r_[9] = o[7]; al_unpack(r_ + 8, table[h], o + 8); o += 16; continue;
#endif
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
u32 alist_loose[64], alist_n;                       /* for the comparison: only 10 of these 32 bytes mean something */
#endif
static const s16 *curve;                            /* 64 rows of 4, in the data of the program */
static s16 curve_[256];
static __attribute__((noinline)) void resample(int flags, u32 pitch, u32 at) {
	s16 st[16] = { 0 }; get(st, at, 32); if (flags & 1) memset(st, 0, 10);
	s16 *i = AT(a.in), *o = AT(a.out); u32 pos = (u16)st[4]; pitch <<= 1;
	if (flags & 2) { i -= 2; i[0] = st[0]; i[1] = st[2]; }
	else if (flags & 4) { i -= 8; for (int k = 0; k < 8; k++) i[k] = st[k >> 1]; }
	else { i -= 4; memcpy(i, st, 8); }
#ifdef FAST
	{ int n = (a.count + 15) >> 4 << 3; if (n > 0) { if (pitch == 0x10000) { al_same(i + (pos >> 16), o, curve + (pos >> 8 & 0xFC), n); pos += pitch * n; } else pos = al_rate(i, o, pos, pitch, n, curve); } }
#else
	for (int n = a.count; n > 0; n -= 16) for (int k = 0; k < 8; k++, pos += pitch) {
		const s16 *s = i + (pos >> 16), *c = curve + (pos >> 8 & 0xFC);
#define MULF(x, y) (((x) * (y) + 0x4000) >> 15)
		s32 p = MULF(s[0], c[0]) + MULF(s[1], c[1]), q = MULF(s[2], c[2]) + MULF(s[3], c[3]);
		if (__builtin_expect((s16)p != p, 0)) p = clamp(p); if (__builtin_expect((s16)q != q, 0)) q = clamp(q);
		*o++ = clamp(p + q);
	}
#endif
	memcpy(st, i + (pos >> 16), 8); st[4] = (s16)pos; put(st, at, 32);
#ifndef DREAMCAST
	alist_loose[alist_n++ & 63] = at & 0xFFFFF8;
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
#ifdef FAST
	al_filter(x + 1, d, a.coef, n);
#else
	for (int i = 0; i < n; i++) d[i] = clamp(dot8(x + i + 1, a.coef));
#endif
}
static __attribute__((noinline)) void envelope(u32 w0, u32 w1) {
	const s16 *i = AT(w0 >> 12 & 0xFF0); s16 *o[4]; for (int k = 0; k < 4; k++) o[k] = AT(k < 3 ? w1 >> (20 - k * 8) & 0xFF0 : w1 << 4 & 0xFF0);
	int x0 = w0 & 2 ? -1 : 0, x1 = w0 & 1 ? -1 : 0, x2 = w0 & 8 ? -4 : 0, x3 = w0 & 4 ? -2 : 0; if (w0 & 16) { s16 *t = o[2]; o[2] = o[3]; o[3] = t; }
	u16 *v = (u16 *)a.vol; const u16 s0 = a.step[0] * 2, s1 = a.step[1] * 2, s2 = a.step[2] * 2;
#define ADD(p, v) do { s32 t_ = *(p) + (v); *(p)++ = (s16)t_ == t_ ? t_ : clamp(t_); } while (0)
	int wet = v[4] | v[5] | s2 | x2 | x3;
#ifdef FAST
	if (!(w0 & 15)) {
		struct { u32 n; s16 *o[4]; u32 l, r, w; const s16 *i; } e = { 8, { o[0], o[1], o[2], o[3] }, 0, 0, 0, i };
		for (int n = w0 >> 8 & 255; n > 0; n -= 16) {
			for (int h = 0; h < 2; h++) { e.l = v[h]; e.r = v[2 + h]; e.w = v[4 + h]; if (e.w) al_wet((u32 *)&e); else if (e.l | e.r) al_dry((u32 *)&e); e.i += 8; for (int k = 0; k < 4; k++) e.o[k] += 8; }
			v[0] += s0; v[1] += s0; v[2] += s1; v[3] += s1; v[4] += s2; v[5] += s2;
		}
		return;
	}
#endif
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
#ifdef FAST
	if (gain == 0x7FFF) al_add(n, i, o); else if (gain) al_mix(n, gain == -32768 ? -32767 : gain, i, o); return;
#endif
	if (!gain) { for (; n--; o++) *o = (*o * 0x7FFF + 0x4000) >> 15; return; }
	while (n--) { s32 v = *o * 0x7FFF + 0x4000, w = *i++ * gain; if (__builtin_add_overflow(v, w, &v)) v = w < 0 ? -0x7FFFFFFF : 0x7FFFFFFF; v >>= 15; *o++ = (s16)v == v ? v : clamp(v); }
}

s16 *alist_memory(void) { return D; }
int alist_kind(u32 data) { return data + 0x2E0 < rdram_size && RAM32(data) == 1 && RAM32(data + 16) == 0x1F38122C; }
void alist_task(u32 list, u32 size, u32 data) {
	static u32 have; if (have != data || !curve) { for (int i = 0; i < 256; i++) curve_[i] = RAM16(data + 0xE0 + i * 2); curve = curve_; have = data; }
	list &= 0x7FFFF8; if (list + size > rdram_size) return;
	for (const u32 *w = &RAM32(list), *end = w + (size >> 2); w < end; w += 2) {
		u32 x = w[0], y = w[1], at = y & 0xFFFFFF, lo = x & 0xFFFF, hi = x >> 16 & 255, yh = y >> 16, yl = y & 0xFFFF; int n = x >> 12 & 0xFF0;
		switch (x >> 24 & 31) {
		case 1: adpcm(hi, at); break;
		case 2: for (int k = yl; k > 0; k -= 16, lo += 16) memset(AT(lo), 0, 16); break;
		case 4: { s16 *d = AT(yl); const s16 *s = AT(yh);
#ifdef FAST
			al_add(n < 64 ? 32 : (n + 63) / 64 * 32, s, d); break;
#endif
			do { for (int k = 0; k < 32; k++) ADD(d, *s++); } while ((n -= 64) > 0); break; }
		case 5: resample(hi, lo, at); break;
		case 6: hold(lo, yl); break;
		case 7: filter(hi, x, y); break;
		case 8: a.in = lo; a.out = yh; a.count = yl; break;
		case 9: { s16 t[64]; memcpy(t, AT(lo), 128); if (!hi) hi = 1; for (; hi--; yh += 128) memcpy(AT(yh), t, 128); break; }
		case 10: { s16 *d = AT(yh); const s16 *s = AT(lo); for (int k = yl; k > 0; k -= 16, d += 8, s += 8) { s16 t[8]; memcpy(t, s, 16); memcpy(d, t, 16); } break; }
		case 11: { static s16 t[256]; int k = lo > 512 ? 512 : lo; get(t, at, k); 
#ifdef FAST
			tables = 0;
#endif
			for (int r = 0; r < k >> 5; r++) for (int i = 0; i < 8; i++) { book[r][i] = t[r * 16 + i]; book[r][15 - i] = t[r * 16 + 8 + i]; } break; }
		case 12: mix(n, lo, AT(yh), AT(yl)); break;
		case 13: { s16 *d = AT(lo); const s16 *l = AT(yh), *r = AT(yl); do { for (int k = 0; k < 4; k++) { *d++ = *l++; *d++ = *r++; } } while ((n -= 8) > 0); break; }
		case 14: { s16 *d = AT(yh); s32 g = x >> 4 & 0xF000, h = x >> 20 & 15; for (int k = lo; ; ) { for (int i = 0; i < 16; i++, d++) *d = clamp(((*d * g) >> 16) + *d * h); if ((k -= 32) <= 0) break; } break; }
		case 15: a.loop = at; break;
		case 16: { do { s16 *d = AT(yh); const s16 *s = AT(lo); int k = yl; do { memmove(d, s, 32); d += 16; s += 16; yh += 32; lo += 32; } while ((k -= 32) > 0); } while (--hi > 0 && hi < 256); break; }
		case 17: { s16 *d = AT(yl); const s16 *s = AT(yh); int k = lo; do { for (int i = 0; i < 8; i++, s += 2) *d++ = *s; } while ((k -= 8) > 0); break; }
		case 18: a.vol[4] = x >> 8 & 0xFF00; a.vol[5] = a.vol[4] + x; a.step[2] = x; a.step[0] = yh; a.step[1] = yl; break;
		case 19: envelope(x, y); break;
		case 20: if (n) get(AT(lo & ~7), at, n); break;
		case 21: if (n) put(AT(lo & ~7), at, n); break;
		case 22: a.vol[0] = yh; a.vol[1] = yh + a.step[0]; a.vol[2] = yl; a.vol[3] = yl + a.step[1]; break;
		case 23: bytes(hi, at); break;
		}
	}
}
