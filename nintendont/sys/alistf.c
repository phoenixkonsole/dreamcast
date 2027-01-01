/* The lists of sound commands of alist.c once more, in floating point: made for the vector instructions of the SH-4 (alistf_asm.S).
 * Differs from the exact one by a few units of 32768. Up to four voices wait until they can be mixed at once.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "n64.h"
typedef u32 __attribute__((may_alias)) u32a;
#define BLOCKS 0x120
static s16 D[BLOCKS * 8] __attribute__((aligned(32))); static float F[BLOCKS * 8] __attribute__((aligned(32)));     /* the DMEM, both ways */
static u32 is_f[BLOCKS / 32 + 1];                   /* which one counts, a bit for 8 samples: 1 is F */
#define IS_F(b) (is_f[(b) >> 5] >> ((b) & 31) & 1)
static struct { u32 in, out, count, loop; u16 vol[6], step[3]; int taps; float coef[8]; } a;
static float fir[3][16] __attribute__((aligned(32)));
static const u32 *book[16]; static float two[16][16] __attribute__((aligned(32))); static u32 twos;     /* where they lie in memory: the rows of the books, and the predictors they were made from */
static float nibble[13][16], curve[256]; static u32 curve_of;

/* ---- loops: in assembly for the SH-4 */
float af_decode(const u8 *in, float *o, const float *two, const float *nibble);         /* 16 samples from 8 bytes at in ^ 3; two: see find_two(). How loud they are */
void af_rate(const float *from, float *to, u32 pos, u32 step, int n, const float *curve);
void af_four(const float *m, const float *from, float *to, int n), af_four_more(const float *m, const float *from, float *to, int n);     /* n groups of 4 */
void af_mix4(int n, float *const o[4], const float *const s[4], const float m[4][4]);     /* m[voice][bus] */
void af_add(int n, const float *gain, const float *from, float *to);                    /* n in 8 */
void af_float(const u32 *from, float *to, int n); void af_int(const float *from, u32 *to, int n);       /* n in 2; halves swapped as in memory */
#if !defined(__sh__) || defined(PLAIN)
float af_decode(const u8 *in, float *o, const float *t, const float *nib) {
	float loud = 0, x1 = o[-1], x2 = o[-2]; for (int i = 0; i < 8; i++, in++) { int v = *(const u8 *)((size_t)in ^ 3); for (int k = 0; k < 2; k++) { float x = nib[k ? v & 15 : v >> 4] + t[8] * x1 + t[12] * x2; x2 = x1; *o++ = x1 = x; if (!k) loud += x * x * x * x; } } return loud;
}
void af_rate(const float *i, float *o, u32 pos, u32 step, int n, const float *c) { for (; n--; pos += step) { const float *s = i + (pos >> 16), *r = c + (pos >> 10 & 63) * 4; *o++ = s[0] * r[0] + s[1] * r[1] + s[2] * r[2] + s[3] * r[3]; } }
void af_four_more(const float *m, const float *i, float *o, int n) { for (; n--; i += 4, o += 4) for (int k = 0; k < 4; k++) o[k] += m[k] * i[0] + m[4 + k] * i[1] + m[8 + k] * i[2] + m[12 + k] * i[3]; }
void af_four(const float *m, const float *i, float *o, int n) { for (; n--; i += 4, o += 4) for (int k = 0; k < 4; k++) o[k] = m[k] * i[0] + m[4 + k] * i[1] + m[8 + k] * i[2] + m[12 + k] * i[3]; }
void af_mix4(int n, float *const o[4], const float *const s[4], const float m[4][4]) { for (int i = 0; i < n; i++) for (int b = 0; b < 4; b++) for (int v = 0; v < 4; v++) o[b][i] += s[v][i] * m[v][b]; }
void af_add(int n, const float *g, const float *i, float *o) { while (n--) *o++ += *g * *i++; }
void af_float(const u32 *s, float *d, int n) { for (; n > 0; n -= 2) { u32 v = *s++; *d++ = (s16)(v >> 16); *d++ = (s16)v; } }
void af_int(const float *s, u32 *d, int n) { for (; n > 0; n -= 2) { u32 r = 0; for (int k = 0; k < 2; k++) { float v = *s++; v = v > 32767 ? 32767 : v < -32768 ? -32768 : v; r = r << 16 | (u16)(s16)(int)v; } *d++ = r; } }
#endif
static void add(int n, float g, const float *s, float *d) { if (!(((size_t)s | (size_t)d) & 7)) af_add(n, &g, s, d); else while (n--) *d++ += g * *s++; }

/* ---- voices that wait */
#ifdef __sh__
void af_copy(void *to, const void *from, u32 blocks);
static void fast(void *to, const void *from, u32 n) {
	if (!(((size_t)to | (size_t)from) & 7) && n >= 32) { af_copy(to, from, n >> 5); to = (u8 *)to + (n & ~31u); from = (const u8 *)from + (n & ~31u); n &= 31; if (!n) return; }
	memcpy(to, from, n);
}
#else
#define fast memcpy
#endif
static const float nothing[256] __attribute__((aligned(32)));
static void zero(float *to, u32 n) { for (; n > 256; n -= 256, to += 256) fast(to, nothing, 1024); fast(to, nothing, n * 4); }
int sound_half;                                     /* the console is too slow: voices are done with every second sample */
static int halves;                                  /* in this task */
static struct { int n, count, half; u32 bus[4], lo, hi; struct { float s[256] __attribute__((aligned(32))); float m[4], d[3]; int moves; u16 vol[6], step[3]; u8 sign, fixed; } v[5]; } wait;      /* fixed: m is what it is */
/* The rows of a voice for the next 8 samples, turn by turn: the first 8 and the second 8 have their own volumes. */
static inline float level(u16 v) { return (int)v * (1 / 65536.f); }
static void gains(int k, int second, float *m) {
	u16 *v = wait.v[k].vol + second; const u16 *d = wait.v[k].step; const int f = wait.v[k].sign; u32 a = v[0], b = v[2], c = v[4];
	float l = level(a), r = level(b), w = level(c), x, y; v[0] = a + d[0]; v[2] = b + d[1]; v[4] = c + d[2];
	if (f & 2) l = -l; if (f & 1) r = -r; x = l * w; y = r * w; if (f & 8) x = -x; if (f & 4) y = -y; m[0] = l; m[1] = r;
	if (f & 16) { m[2] = y; m[3] = x; } else { m[2] = x; m[3] = y; }         /* so that voices with either order can be mixed together */
}
/* the row for the next 16, which are 8 when every second sample is done: what lies between the two volumes; and on to those after them */
static void gains_half(int k, float *m) {
	u16 *v = wait.v[k].vol; const u16 *d = wait.v[k].step; int f = wait.v[k].sign;
	float l = (int)(v[0] + v[1]) * (1 / 131072.f), r = (int)(v[2] + v[3]) * (1 / 131072.f), w = (int)(v[4] + v[5]) * (1 / 131072.f), x, y;
	v[0] += d[0]; v[1] += d[0]; v[2] += d[1]; v[3] += d[1]; v[4] += d[2]; v[5] += d[2];
	if (f & 2) l = -l; if (f & 1) r = -r; m[0] = l; m[1] = r; x = l * w; y = r * w; if (f & 8) x = -x; if (f & 4) y = -y;
	if (f & 16) { m[2] = y; m[3] = x; } else { m[2] = x; m[3] = y; }
}
/* what voices with every second sample come to, until somebody wants to see it */
static struct { int on, n; u32 bus[4], lo, hi; float s[4][256] __attribute__((aligned(32))), last[4]; } sum;
static __attribute__((noinline)) void widen_sum(void) {      /* and what lies in between */
	sum.on = 0;
	for (int b = 0; b < 4; b++) {
		float *o = F + (sum.bus[b] >> 1), *s = sum.s[b], was = sum.last[b]; int same = 0; for (int k = 0; k < b; k++) same |= sum.bus[k] == sum.bus[b];
		for (int n = sum.n >> 2; n; n--, o += 4, s += 2) { float x = s[0], y = s[1], p = o[0] + (was + x) * .5f, q = o[1] + x, r = o[2] + (x + y) * .5f, t = o[3] + y; o[0] = p; o[1] = q; o[2] = r; o[3] = t; was = y; } (void)same;
		sum.last[b] = was;
	}
}
static __attribute__((noinline)) void flush(void) {
	int k = wait.n, n = wait.count, moves = 0; if (!k) return; wait.n = 0;
	float m[4][4] __attribute__((aligned(32))), *o[4]; const float *s[4];
	if (wait.half) {
		int same = 1; for (int b = 0; b < 4; b++) same &= sum.bus[b] == wait.bus[b];
		if (sum.on && (!same || sum.n != n)) widen_sum();
		if (!sum.on) { sum.on = 1; sum.n = n; memcpy(sum.bus, wait.bus, 16); sum.lo = wait.lo; sum.hi = wait.hi; for (int b = 0; b < 4; b++) zero(sum.s[b], n >> 1); }
		for (int b = 0; b < 4; b++) o[b] = sum.s[b]; n >>= 1;
	} else for (int b = 0; b < 4; b++) o[b] = F + (wait.bus[b] >> 1);
	if (wait.half) {
		for (int i = 0; i < 4; i++) { if (i < k) { s[i] = wait.v[i].s; gains_half(i, m[i]); moves |= wait.v[i].moves; } else { s[i] = nothing; memset(m[i], 0, 16); } }
		if (!moves) { af_mix4(n, o, s, (const float (*)[4])m); return; }
		for (;;) {
			af_mix4(8, o, s, (const float (*)[4])m); if ((n -= 8) <= 0) return;
			o[0] += 8; o[1] += 8; o[2] += 8; o[3] += 8; for (int i = 0; i < k; i++) { s[i] += 8; if (wait.v[i].moves) gains_half(i, m[i]); }
		}
	}
	for (int i = 0; i < 4; i++) { if (i < k) { s[i] = wait.v[i].s; if (wait.v[i].fixed) memcpy(m[i], wait.v[i].m, 16); else gains(i, 0, m[i]); moves |= wait.v[i].moves; } else { s[i] = nothing; memset(m[i], 0, 16); } }
	if (!moves) { af_mix4(n, o, s, (const float (*)[4])m); return; }
	for (int second = 1; ; second ^= 1) {
		af_mix4(8, o, s, (const float (*)[4])m); if ((n -= 8) <= 0) return;
		for (int i = 0; i < 4; i++) o[i] += 8; for (int i = 0; i < k; i++) { s[i] += 8; if (wait.v[i].moves) gains(i, second, m[i]); }
	}
}

/* ---- parts of the memory, in the way that is needed. at: bytes, n: samples */
#define TOUCH(at, n) do { if (wait.n && (at) < wait.hi && (at) + (n) * 2 > wait.lo) flush(); if (sum.on && (at) < sum.hi && (at) + (n) * 2 > sum.lo) widen_sum(); } while (0)
static inline u32 from_b(int b) { return ~0u << (b & 31); }
static inline u32 to_e(int e) { return ~0u >> (-e & 31); }       /* those before e, in the word of the last one */
static inline void mark(int b, int e, int f) {
	if (b >= e) return; u32 *p = is_f + (b >> 5), *q = is_f + ((e - 1) >> 5), m = from_b(b);
	if (f) { while (p < q) { *p++ |= m; m = ~0u; } *p |= m & to_e(e); } else { while (p < q) { *p++ &= ~m; m = ~0u; } *p &= ~(m & to_e(e)); }
}
static inline int all_are(int b, int e, u32 other) {      /* other: 0 for F, ~0 for D */
	if (b >= e) return 1; const u32 *p = is_f + (b >> 5), *q = is_f + ((e - 1) >> 5); u32 m = from_b(b);
	while (p < q) { if ((*p++ ^ other) & m ^ m) return 0; m = ~0u; } m &= to_e(e); return !((*p ^ other) & m ^ m);
}
static void turn_f(int b) { af_float((u32 *)(D + b * 8), F + b * 8, 8); mark(b, b + 1, 1); }
static void turn_i(int b) { af_int(F + b * 8, (u32 *)(D + b * 8), 8); mark(b, b + 1, 0); }
/* all from b to before e: those that are not are turned in one go. Mostly they are */
static __attribute__((noinline)) void turn_all(int b, int e, int f) {
	while (b < e) {
		if ((int)IS_F(b) == f) { b++; continue; } int k = b; do k++; while (k < e && (int)IS_F(k) != f);
		if (f) af_float((u32 *)(D + b * 8), F + b * 8, (k - b) * 8); else af_int(F + b * 8, (u32 *)(D + b * 8), (k - b) * 8); mark(b, k, f); b = k;
	}
}
static inline void all_f(int b, int e) { if (!all_are(b, e, 0)) turn_all(b, e, 1); }
static inline void all_i(int b, int e) { if (!all_are(b, e, ~0u)) turn_all(b, e, 0); }
#define FIRST ((int)(at >> 4))
#define LAST ((int)((at + n * 2 + 15) >> 4))
static float *fr(u32 at, int n) { at &= 0xFFE; TOUCH(at, n); all_f(FIRST, LAST); return F + (at >> 1); }
static float *fw(u32 at, int n) {
	at &= 0xFFE; TOUCH(at, n); int b = FIRST, e = LAST; if (at & 15 && !IS_F(b)) turn_f(b); if ((at + n * 2) & 15 && !IS_F(e - 1)) turn_f(e - 1);
	mark(b, e, 1); return F + (at >> 1);
}
static s16 *ir(u32 at, int n) { at &= 0xFFE; TOUCH(at, n); all_i(FIRST, LAST); return D + (at >> 1); }
static s16 *iw(u32 at, int n) {
	at &= 0xFFE; TOUCH(at, n); int b = FIRST, e = LAST; if (at & 15 && IS_F(b)) turn_i(b); if ((at + n * 2) & 15 && IS_F(e - 1)) turn_i(e - 1);
	mark(b, e, 0); return D + (at >> 1);
}
/* D has the order of the memory in words, too: sample i is at i ^ 1, byte i at i ^ 3 */
#define S(p, i) ((p)[(i) ^ 1])

static int fits(u32 at, u32 n) { return at + n <= rdram_size; }
/* 16 samples of a voice are kept from one task to the next */
/* What a voice leaves for its next task is only read by the next task. It stays here the way it is; its place in memory gets a
 * mark, so that something else that was written there is seen. Must the room be given to another one it is written out */
enum { K_DECODE = 1, K_RATE, K_VOLUME, K_RATEN };
typedef struct { u32 at, mark, kind, x[5]; float f[16]; } Kept; static Kept kept[256] __attribute__((aligned(32)));
#define KEPT(at) (&kept[((at) >> 4 ^ (at) >> 12) & 255])
static __attribute__((noinline)) void kept_out(Kept *k) {
	u32 at = k->at; k->at = 0; if (!at || RAM32(at) != k->mark) return; u32 *m = &RAM32(at);
	if (k->kind == K_RATEN) { af_int(k->f, m, 4); m[2] = k->x[0] | (m[2] & 0xFFFF); return; }
	if (k->kind != K_VOLUME) { af_int(k->f, m, 16); if (k->kind == K_RATE) m[2] = k->x[0]; return; }
	for (int c = 0; c < 2; c++) for (int i = 0; i < 8; i += 2) { const float *v = k->f + c * 8 + i; int p = (int)(v[0] * 16), q = (int)(v[1] * 16); m[c * 8 + i / 2] = (u32)(p >> 4) << 16 | (u16)(q >> 4); m[c * 8 + 4 + i / 2] = (u32)(p & 15) << 28 | (q & 15) << 12; }
	for (int i = 0; i < 4; i++) m[16 + i] = k->x[i];
}
void alistf_out(void) { for (int i = 0; i < 256; i++) kept_out(&kept[i]); }        /* for comparisons */
static Kept *kept_get(u32 at, u32 kind) { Kept *k = KEPT(at); if (k->at != at) return NULL; if (k->kind == kind && RAM32(at) == k->mark) return k; kept_out(k); return NULL; }
static Kept *kept_put(u32 at, u32 kind) { static u32 n; Kept *k = KEPT(at); if (k->at && k->at != at) kept_out(k); k->at = at; k->kind = kind; RAM32(at) = k->mark = (n += 0x9E3779B1u) ^ at; return k; }
static inline void sixteen(const float *s, float *d) { for (int i = 0; i < 4; i++, s += 4, d += 4) { float a = s[0], b = s[1], c = s[2], e = s[3]; d[0] = a; d[1] = b; d[2] = c; d[3] = e; } }
static void keep_get(float *o, u32 at) { at &= 0xFFFFF8; if (!fits(at, 32)) { memset(o, 0, 64); return; } const Kept *k = kept_get(at, K_DECODE); if (k) sixteen(k->f, o); else af_float(&RAM32(at), o, 16); }
static void keep_put(const float *o, u32 at) {
	at &= 0xFFFFF8; if (!fits(at, 32)) return; Kept *k = kept_put(at, K_DECODE); sixteen(o, k->f);
	for (int i = 14; i < 16; i++) if (k->f[i] > 32767) k->f[i] = 32767; else if (k->f[i] < -32768) k->f[i] = -32768;      /* a voice that is too loud must not grow for ever */
}
static void begin(int flags, u32 at, float *o) { if (flags & 1) memset(o, 0, 64); else keep_get(o, flags & 2 ? a.loop : at); }

/* The rows of a book are the answers of a predictor with two factors to its past and to a single step. It is found again from the
 * eight numbers of the second row, as each of them has been rounded */
static void books(u32 at, int bytes) { at &= 0xFFFFF8; twos = 0; if (!fits(at, bytes)) return; const u32 *w = &RAM32(at); for (int k = 0; k < 16 && bytes > 0; k++, w += 8, bytes -= 32) book[k] = w; }
/* The next two samples a and b of a voice from two steps and the last two samples, as columns of a matrix: a, b, b, a. The factors
 * themselves are [8] and [12] */
static void predictor(float *m, float p, float q) { float pq = p * q, r = p * p + q; m[0] = m[3] = 1; m[1] = m[2] = p; m[4] = m[7] = 0; m[5] = m[6] = 1; m[8] = m[11] = p; m[9] = m[10] = r; m[12] = m[15] = q; m[13] = m[14] = pq; }
static void find_two(int k) {
	static const u32 none[8]; const u32 *w = book[k] ? book[k] : none; s16 b[16]; static struct { u32 b[8]; float two[2]; } seen[128]; __typeof__(&seen[0]) c = &seen[((w[0] ^ w[4] << 7 ^ w[4] >> 25) * 0x9E3779B1u + w[2] * 0x85EBCA6Bu) >> 25]; twos |= 1u << k;
#define SAME (!((c->b[0] ^ w[0]) | (c->b[1] ^ w[1]) | (c->b[2] ^ w[2]) | (c->b[3] ^ w[3])) && !((c->b[4] ^ w[4]) | (c->b[5] ^ w[5]) | (c->b[6] ^ w[6]) | (c->b[7] ^ w[7])))
	int same = SAME; if (!same) { static u32 turns; c = &seen[(c - seen) ^ 1]; same = SAME; if (!same && turns++ & 1) c = &seen[(c - seen) ^ 1]; }      /* two places for each */
	if (same) { predictor(two[k], c->two[0], c->two[1]); return; }
	for (int i = 0; i < 16; i++) b[i] = w[i >> 1] >> (i & 1 ? 0 : 16);
	double h[9], xx = 0, xy = 0, yy = 0, xz = 0, yz = 0; h[0] = 2048; for (int i = 0; i < 8; i++) h[i + 1] = b[8 + i];
	double p = h[1], q = b[0];
	for (int i = 2; i < 9; i++) { double x = h[i - 1], y = h[i - 2], z = h[i]; xx += x * x; xy += x * y; yy += y * y; xz += x * z; yz += y * z; }
	double d = xx * yy - xy * xy; if (d > 1e-3 * xx * yy) { double u = (xz * yy - yz * xy) / d, v = (yz * xx - xz * xy) / d; if (u * 2048 - p < 1 && p - u * 2048 < 1 && v * 2048 - q < 1 && q - v * 2048 < 1) { p = u * 2048; q = v * 2048; } }
	memcpy(c->b, w, 32); c->two[0] = p / 2048; c->two[1] = q / 2048; predictor(two[k], c->two[0], c->two[1]);
}
/* The program works on 8 samples at once and then cuts what is too loud: left as it is, it would go on in those that follow */
static int cut(float *o) { int cuts = 0; for (int i = 0; i < 8; i++) if (o[i] > 32767) { o[i] = 32767; cuts++; } else if (o[i] < -32768) { o[i] = -32768; cuts++; } return cuts; }
static __attribute__((noinline)) void too_loud(const u8 *d, float *o, const float *t, const float *nib) {
	if (!cut(o) && !cut(o + 8)) return; float x1 = o[7], x2 = o[6];
	for (int i = 0; i < 8; i++) { int v = *(const u8 *)((size_t)(d + 4 + (i >> 1)) ^ 3); float x = nib[i & 1 ? v & 15 : v >> 4] + t[8] * x1 + t[12] * x2; x2 = x1; o[8 + i] = x1 = x; } cut(o + 8);
}
static __attribute__((noinline)) void adpcm(int flags, u32 at) {
	int n = a.count, blocks = (n + 31) >> 5, small = flags & 4; if (n <= 0) blocks = 0; u32 in = a.in & 0xFFF;
	ir(in, (small ? 5 : 9) * blocks / 2 + 1); const u8 *d = (const u8 *)D; float *o = fw(a.out, 16 + blocks * 16); begin(flags, at, o); o += 16;
	for (; blocks--; o += 16) {
		int h = d[in ^ 3], sh = (small ? 14 : 12) - (h >> 4); if (sh < 0) sh = 0; in++; h &= 15; if (!(twos >> h & 1)) find_two(h);
		if (small) { float x1 = o[-1], x2 = o[-2]; for (int i = 0; i < 16; i++) { int v = (s16)(d[(in + (i >> 2)) ^ 3] << (8 + (i & 3) * 2) & 0xC000) >> sh; float x = v + two[h][8] * x1 + two[h][12] * x2; x2 = x1; o[i] = x1 = x; if ((i & 7) == 7 && cut(o + i - 7)) { x1 = o[i]; x2 = o[i - 1]; } } in += 4; }
		else { if (af_decode(d + in, o, two[h], nibble[sh]) > 32767.f * 32767 * 32767 * 32767) too_loud(d + in, o, two[h], nibble[sh]); in += 8; }
	}
	keep_put(o - 16, at);
}
static int half_rate;                               /* every second one */
static int few;                                     /* only the last 8 samples are needed: nobody hears this voice */
static __attribute__((noinline)) void resample(int flags, u32 pitch, u32 at, float *o) {      /* o: to there and not to the DMEM */
	u32 k = at & 0xFFFFF8; float st[8] = { 0 }; u32 pos = 0, len; int n = (a.count + 15) >> 4 << 3; if (n < 0) n = 0; if (!fits(k, 32)) return;
	if (!(flags & 1)) { af_float(&RAM32(k), st, 8); pos = RAM32(k + 8) >> 16; } else pos = RAM32(k + 8) >> 16;
	if (flags & 1) pos = 0;
	pitch <<= 1; int back = flags & 2 ? 2 : flags & 4 ? 8 : 4; len = (pos + pitch * n) >> 16; float *i = fr(a.in - back * 2, len + 8);
	if (flags & 2) { i[0] = st[0]; i[1] = st[2]; } else if (flags & 4) { for (int j = 0; j < 8; j++) i[j] = st[j >> 1]; } else memcpy(i, st, 16);
	if (!o) o = fw(a.out, n); int left = few ? n - 8 : 0; if (half_rate) af_rate(i, o, pos + pitch, pitch * 2, n >> 1, curve); else af_rate(i, o + left, pos + pitch * left, pitch, n - left, curve); pos += pitch * n;
	float e[8]; memcpy(e, i + (pos >> 16), 16); e[4] = e[5] = e[6] = e[7] = 0; af_int(e, &RAM32(k), 4 + 4); RAM32(k + 8) = pos << 16;
#ifndef DREAMCAST
	{ extern u32 alist_loose[256], alist_n; alist_loose[alist_n++ & 255] = k; }
#endif
}
static float x_[4 + 8 + 0x800 + 8] __attribute__((aligned(32))), *const x = x_ + 3;
static void filter_x(float *d, int n) { x[8 + n] = x[9 + n] = x[10 + n] = x[11 + n] = 0; af_four(fir[0], x + 1, d, n >> 2); af_four_more(fir[1], x + 5, d, n >> 2); af_four_more(fir[2], x + 9, d, n >> 2); }
static float fir2[2][16] __attribute__((aligned(32)));    /* the same for every second sample: five of them */
static __attribute__((noinline)) void filter(int flags, u32 w0, u32 at) {
	at &= 0xFFFFF8; if (!fits(at, 16)) return;
	if (flags > 1) { a.taps = w0 & 0xFFFF; static u32 now[4]; const u32 *c = &RAM32(at); if (!((now[0] ^ c[0]) | (now[1] ^ c[1]) | (now[2] ^ c[2]) | (now[3] ^ c[3]))) return; for (int i = 0; i < 4; i++) now[i] = c[i];
		for (int i = 0; i < 8; i++) a.coef[7 - i] = (s16)RAM16(at + i * 2) * (1 / 32768.f);
		for (int q = 0; q < 3; q++) for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { int k = q * 4 + i - j; fir[q][i * 4 + j] = k >= 0 && k < 8 ? a.coef[k] : 0; }
		float h[5] = { 0 }; for (int l = 0; l < 8; l++) { float v = a.coef[7 - l]; if (l & 1) { h[4 - (l >> 1)] += v * .5f; h[3 - (l >> 1)] += v * .5f; } else h[4 - (l >> 1)] += v; }
		for (int q = 0; q < 2; q++) for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { int k = q * 4 + i - j; fir2[q][i * 4 + j] = k >= 0 && k < 5 ? h[k] : 0; } return; }
	int n = (a.taps + 15) >> 4 << 3; if (n < 8) n = 8; if (n > 0x7F8) n = 0x7F8;
	float *d = fr(w0, n); if (flags) memset(x, 0, 32); else af_float(&RAM32(at), x, 8);
	fast(x + 8, d, n * 4); af_int(x + n, &RAM32(at), 8); if ((size_t)d & 7) { for (int i = 0; i < n; i++) { float v = 0; for (int k = 0; k < 8; k++) v += x[i + 1 + k] * a.coef[k]; d[i] = v; } return; }
	filter_x(d, n);
}
static u32 bus_base;                                /* where the addresses of these begin */
static __attribute__((noinline)) void envelope(u32 w0, u32 w1, int ready) {     /* ready: the samples are where they are to wait */
	int n = ((w0 >> 8 & 255) + 15) >> 4 << 4; u32 bus[4], lo = ~0u, hi = 0; if (!n) return;
	for (int k = 0; k < 4; k++) { bus[k] = ((k < 3 ? w1 >> (20 - k * 8) : w1 << 4) + bus_base) & 0xFF0; if (bus[k] < lo) lo = bus[k]; if (bus[k] + n * 2 > hi) hi = bus[k] + n * 2; }
	const float *i = ready ? NULL : fr((w0 >> 12 & 0xFF0) + bus_base, n);
	int half = ready == 2; if (wait.n && (wait.count != n || wait.half != half || memcmp(bus, wait.bus, 16))) { if (ready) memcpy(wait.v[4].s, wait.v[wait.n].s, n * 4); flush(); if (ready) memcpy(wait.v[0].s, wait.v[4].s, n * 4); }
	if (!wait.n) { for (int k = 0; k < 4; k++) all_f(bus[k] >> 4, (bus[k] + n * 2 + 15) >> 4); memcpy(wait.bus, bus, 16); wait.count = n; wait.half = half; wait.lo = lo; wait.hi = hi; }
	int q = wait.n++; const u16 *s = a.step; wait.v[q].fixed = 0; if (i) fast(wait.v[q].s, i, n * 4); memcpy(wait.v[q].vol, a.vol, 12); for (int k = 0; k < 3; k++) wait.v[q].step[k] = s[k] * 2;
	wait.v[q].sign = w0 & 31; wait.v[q].moves = s[0] || s[1] || s[2] || a.vol[0] != a.vol[1] || a.vol[2] != a.vol[3] || a.vol[4] != a.vol[5];
	for (int k = 0; k < 6; k++) a.vol[k] += s[k >> 1] * 2 * (n >> 4);
	if (wait.n == 4) flush();
}
static void louder(const u32 *w, float *s, int n) { if (!w) return; float g = (int)(w[0] >> 4 & 0xF000) * (1 / 65536.f) + (w[0] >> 20 & 15); if (g != 1) while (n--) *s++ *= g; }
/* What most voices are: resampled, perhaps made louder and filtered, and mixed. Done without taking the samples to the
 * DMEM in between, if nobody else reads them there. Returns the last command that was done */
static int kind_; u32 alist_as_1(int kind, u32 x);
static const u32 *voice(const u32 *w, const u32 *end) {
	const u32 *p = w + 2, *gain = NULL, *load = NULL, *run = NULL, *vol = NULL, *step = NULL; u32 b = a.out & 0xFFE; int n = (a.count + 15) >> 4 << 3; if (n < 16 || n > 248 || b & 15) return NULL;
#define CODE(p) ((p)[0] >> 24 & 31)
	if (p < end && CODE(p) == 14 && (p[1] >> 16 & 0xFFE) == b && (((int)(p[0] & 0xFFFF) + 31) >> 5 << 4) >= ((n + 15) & ~15)) { gain = p; p += 2; }
	if (p + 2 < end && CODE(p) == 7 && (p[0] >> 16 & 255) > 1 && CODE(p + 2) == 7 && (p[2] >> 16 & 255) < 2 && (p[2] & 0xFFE) == b) { load = p; run = p + 2; p += 4; if ((((load[0] & 0xFFFF) + 15) >> 4 << 3) != n || !fits(load[1] & 0xFFFFF8, 16) || !fits(run[1] & 0xFFFFF8, 16)) return NULL; }
	if (gain && !run) return NULL;
	if (run && p < end && CODE(p) == 10 && !(n & 7)) {      /* it goes on another way: at least this much at once */
		resample(w[0] >> 16 & 255, w[0] & 0xFFFF, w[1] & 0xFFFFFF, x + 8); louder(gain, x + 8, n);
		filter(2, load[0], load[1]); u32 at = run[1] & 0xFFFFF8; if (run[0] >> 16 & 255) memset(x, 0, 32); else af_float(&RAM32(at), x, 8);
		af_int(x + n, &RAM32(at), 8); filter_x(fw(b, n), n); return p - 2;
	}
	if (p < end && CODE(p) == 18) { step = p; p += 2; } if (p < end && CODE(p) == 22) { vol = p; p += 2; }
	if (p >= end || CODE(p) != 19 || (p[0] >> 12 & 0xFF0) != b || (((p[0] >> 8 & 255) + 15) >> 4 << 4) != ((n + 15) & ~15)) return NULL;
	const u32 *last = p, turned = kind_ == 1 ? p[0] : alist_as_1(kind_, p[0]); u32 out = 0, e = b + n * 2 + 32; int room = 40;
	for (p += 2; ; p += 2) {                        /* the next voice writes over them: does somebody read them before? */
		if (p >= end) break; if (!room--) return NULL; u32 x = p[0], y = p[1], from; int k;
#define READS(at, bytes) (from = (at) & 0xFFE, k = (bytes), from < e && from + k > b)
		switch (CODE(p)) {
		case 1: case 2: case 11: case 15: case 18: case 20: case 22: continue;
		case 8: out = y >> 16 & 0xFFE; if (READS(x - 32, 0x160)) return NULL; continue;
		case 5: if (out != b) return NULL; break;
		case 21: if (READS(x, (x >> 12 & 0xFF0) + 16)) return NULL; continue;
		case 12: if (READS(y >> 16, (x >> 12 & 0xFF0) + 32) || READS(y, (x >> 12 & 0xFF0) + 32)) return NULL; continue;
		case 7: if ((x >> 16 & 255) < 2 && READS(x, 0x180)) return NULL; continue;
		case 10: if (READS(x, (y & 0xFFFF) + 16)) return NULL; from = y >> 16 & 0xFFE; if (from > b && from < e && from + (y & 0xFFF0) >= e) e = from; continue;
		default: return NULL;
		}
		break;
	}
	if (step) { u32 x = step[0]; a.vol[4] = x >> 8 & 0xFF00; a.vol[5] = a.vol[4] + x; a.step[2] = x; a.step[0] = step[1] >> 16; a.step[1] = step[1]; }
	if (vol) { a.vol[0] = vol[1] >> 16; a.vol[1] = a.vol[0] + a.step[0]; a.vol[2] = vol[1]; a.vol[3] = a.vol[2] + a.step[1]; }
	if (kind_ == 8 && !a.vol[5]) a.vol[4] = a.step[2] = 0;
	few = !a.step[0] && !a.step[1] && (a.vol[0] | a.vol[2]) < 64;       /* 60 dB below the loudest: only what is needed for the next time */
	if (halves && !few) {
		int h = n >> 1; float *s = wait.v[wait.n].s, *to = run ? x + 9 : s; half_rate = 1; resample(w[0] >> 16 & 255, w[0] & 0xFFFF, w[1] & 0xFFFFFF, to); half_rate = 0;
		if (run) {
			louder(gain, to, h); filter(2, load[0], load[1]); u32 at = run[1] & 0xFFFFF8; float st[8];
			if (run[0] >> 16 & 255) memset(st, 0, 32); else af_float(&RAM32(at), st, 8);
			for (int i = 0; i < 4; i++) x[5 + i] = st[i * 2 + 1];
			for (int i = 0; i < 4; i++) { float v = to[h - 4 + i]; st[i * 2 + 1] = v; st[i * 2] = (v + to[h - 5 + i]) * .5f; }
			af_int(st, &RAM32(at), 8); for (int i = h; i < h + 4; i++) to[i] = 0;
			af_four(fir2[0], x + 5, s, (h + 3) >> 2); af_four_more(fir2[1], x + 9, s, (h + 3) >> 2);
		}
		for (int i = h; i & 7; i++) s[i] = 0;
		envelope(turned, last[1], 2); return last;
	}
	float *s = wait.v[wait.n].s, *to = run ? x + 8 : s; resample(w[0] >> 16 & 255, w[0] & 0xFFFF, w[1] & 0xFFFFFF, to);
	if (run) {
		louder(gain, few ? to + n - 8 : to, few ? 8 : n);
		filter(2, load[0], load[1]); u32 at = run[1] & 0xFFFFF8; if (few) ; else if (run[0] >> 16 & 255) memset(x, 0, 32); else af_float(&RAM32(at), x, 8);
		af_int(x + n, &RAM32(at), 8); if (!few) filter_x(s, n);
	}
	if (few) { few = 0; int k = ((last[0] >> 8 & 255) + 15) >> 4; a.vol[4] += a.step[2] * 2 * k; a.vol[5] += a.step[2] * 2 * k; return last; }
	for (int i = n; i & 15; i++) s[i] = 0;
	envelope(turned, last[1], 1); return last;
}
static void copy(u32 to, u32 from, int bytes) {     /* in steps of 16, forwards, whatever kind it is */
	if (bytes <= 0) return; int n = (bytes + 15) >> 4 << 3; from &= 0xFFE; to &= 0xFFE;
	if (IS_F(from >> 4)) { const float *s = fr(from, n); float *d = fw(to, n); s = F + (from >> 1); if (d + n <= s || d >= s + n) fast(d, s, n * 4); else if (d < s) memmove(d, s, n * 4); else for (int i = 0; i < n; i += 8) { float t[8]; memcpy(t, s + i, 32); memcpy(d + i, t, 32); } }
	else {
		ir(from, n); iw(to, n); if (!((from | to) & 3) && (to < from || to >= from + n * 2)) { if (to + n * 2 <= from || to >= from + n * 2) fast(D + (to >> 1), D + (from >> 1), n * 2); else memmove(D + (to >> 1), D + (from >> 1), n * 2); return; }
		for (int i = 0; i < n; i += 8) { s16 t[8]; for (int k = 0; k < 8; k++) t[k] = S(D, (from >> 1) + i + k); for (int k = 0; k < 8; k++) S(D, (to >> 1) + i + k) = t[k]; }
	}
}
/* ---- the program of the development tools: see alist.c */
int alist_kind(u32 data);
#define BASE1 0x5C0
/* Many voices are silent: a command clears what they are made from. Then only what they keep for the next time goes on. */
static u32 hush = ~0u;                              /* silence was put there for the voice that is mixed next */
static int silent1(u32 pitch, u32 at) {
	u32 k = at & 0xFFFFF8; int n = ((s16)a.count + 15) >> 4 << 3; if (n < 8 || a.in & 15 || a.out & 15 || pitch > 0x8000 || !fits(k, 32)) return 0;
	Kept *p = kept_get(k, K_RATE); if (!p) return 0; for (int i = 0; i < 4; i++) if (p->f[i]) return 0;
	u32 pos = (p->x[0] >> 16) + (pitch << 1) * n, o = ((pos >> 16) * 2) & 15; zero(fw(a.out, n), n); p = kept_put(k, K_RATE);
	for (int i = 0; i < 16; i++) p->f[i] = 0; p->x[0] = pos << 16 | (o ? 16 - o : 0); hush = a.out;
#ifndef DREAMCAST
	{ extern u32 alist_loose[256], alist_n; alist_loose[alist_n++ & 255] = k; }
#endif
	return 1;
}
static void resample1(int flags, u32 pitch, u32 at) {
	u32 k = at & 0xFFFFF8; float st[16] __attribute__((aligned(32))); int n = ((s16)a.count + 15) >> 4 << 3; if (n < 8) n = 8; if (!fits(k, 32)) return;
	u32 from = a.in, pos = 0, over = 0;
	if (flags & 1) memset(st, 0, 64); else { const Kept *p = kept_get(k, K_RATE); u32 x; if (p) { sixteen(p->f, st); x = p->x[0]; } else { af_float(&RAM32(k), st, 16); x = RAM32(k + 8); } pos = x >> 16; over = x & 0xFFFF; }
	if (flags & 2) { float *p = fw(from - 16, 8); for (int i = 0; i < 8; i++) p[i] = st[8 + i]; from -= over; }
	from -= 8; pitch <<= 1; u32 len = (pos + pitch * n) >> 16; if (len > 0x500) return;
	float *i = fr(from, len + 16); memcpy(i, st, 16); af_rate(i, fw(a.out, n), pos, pitch, n, curve); pos += pitch * n;
	Kept *p = kept_put(k, K_RATE); float *e = p->f; const float *s = i + (pos >> 16); memcpy(e, s, 16); u32 end = from + (pos >> 16) * 2 + 8, o = (end - a.in) & 15; s += 4 - (int)(o >> 1); if (s < F) s = F; memcpy(e + 8, s, 32);
	e[4] = e[5] = e[6] = e[7] = 0; p->x[0] = pos << 16 | (o ? 16 - o : 0);
#ifndef DREAMCAST
	{ extern u32 alist_loose[256], alist_n; alist_loose[alist_n++ & 255] = k; }
#endif
}
static struct { u16 dry, wet_l, wet_r, vol[2], to[2], gain[2]; u32 rate[2]; } e1;
static inline float factor(u32 r) { return (s32)r * (1 / 65536.f); }
/* Eight samples at once as long as none of the eight volumes reaches the target: only the one that is nearest to it is looked at, for the
 * others stay behind it. What is left over is done one by one. OP: how they grow */
#define STEADY(OP) { \
	float x0 = v[0], x1 = v[1], x2 = v[2], x3 = v[3], x4 = v[4], x5 = v[5], x6 = v[6], x7 = v[7], m = x0; \
	for (int j = 1; j < 8; j++) if (up ? v[j] > m : v[j] < m) m = v[j]; \
	for (; n > 0; n -= 8, i += 8, o += 8) { \
		float q = m OP f; if (up ? q > t : q < t) break; m = q; __builtin_prefetch(i + 8); \
		x0 = x0 OP f; x1 = x1 OP f; o[0] = x0 * i[0]; o[1] = x1 * i[1]; x2 = x2 OP f; x3 = x3 OP f; o[2] = x2 * i[2]; o[3] = x3 * i[3]; \
		x4 = x4 OP f; x5 = x5 OP f; o[4] = x4 * i[4]; o[5] = x5 * i[5]; x6 = x6 OP f; x7 = x7 OP f; o[6] = x6 * i[6]; o[7] = x7 * i[7]; \
	} \
	v[0] = x0; v[1] = x1; v[2] = x2; v[3] = x3; v[4] = x4; v[5] = x5; v[6] = x6; v[7] = x7; }
static int none_below(const float *v) { for (int j = 0; j < 8; j++) if (!(v[j] >= 0)) return 0; return 1; }
/* n samples with a volume that grows by a factor for every 8, up to the target or down to it */
static __attribute__((noinline)) void ramp(const float *i, float *o, float *v, float f, float t, int up, int first, int n) {
	int steady = f >= 0 && none_below(v);
	for (; n > 0; n -= 8, i += 8, o += 8) {
		if (!first && steady) { steady = 0; STEADY(*) if (n <= 0) return; }
		int past = 0;
		for (int j = 0; j < 8; j++) { float x = v[j]; if (!first) x *= f; if (up ? x > t || x < 0 : x < t) { x = t; past++; } v[j] = x; o[j] = x * i[j]; }
		first = 0; if (past == 8) { for (i += 8, o += 8, n -= 8; n > 0; n -= 4, i += 4, o += 4) { float a = i[0], b = i[1], c = i[2], d = i[3]; a *= t; b *= t; c *= t; d *= t; o[0] = a; o[1] = b; o[2] = c; o[3] = d; } return; }
	}
}
/* n samples with a volume that grows by f for every 8, up to t or down to it */
static __attribute__((noinline)) void ramp_even(const float *i, float *o, float *v, float f, float t, int up, int first, int n) {
	int steady = 1;
	for (; n > 0; n -= 8, i += 8, o += 8, first = 0) {
		if (!first && steady) { steady = 0; STEADY(+) if (n <= 0) return; }
		int past = 0;
		for (int j = 0; j < 8; j++) { float x = v[j]; if (!first) x += f; if (up ? x > t : x < t) { x = t; past++; } v[j] = x; o[j] = x * i[j]; }
		if (past == 8) { for (i += 8, o += 8, n -= 8; n > 0; n -= 4, i += 4, o += 4) { float a = i[0], b = i[1], c = i[2], d = i[3]; a *= t; b *= t; c *= t; d *= t; o[0] = a; o[1] = b; o[2] = c; o[3] = d; } return; }
	}
}
/* the volumes alone, for n samples that nobody hears */
static void ramp_on(float *v, float f, float t, int up, int first, int n, int even) {
	n >>= 3; if (first) { n--; for (int j = 0; j < 8; j++) if (up ? v[j] > t || (!even && v[j] < 0) : v[j] < t) v[j] = t; }
	if (even || (f >= 0 && none_below(v))) {        /* as long as none gets there */
		float m = v[0], g = even ? 0 : 1; for (int j = 1; j < 8; j++) if (up ? v[j] > m : v[j] < m) m = v[j];
		for (; n > 0; n--) { float q = even ? m + f : m * f; if (up ? q > t : q < t) break; m = q; if (even) g += f; else g *= f; }
		for (int j = 0; j < 8; j++) if (even) v[j] += g; else v[j] *= g;
	}
	for (; n > 0; n--) { int past = 0; for (int j = 0; j < 8; j++) { float x = even ? v[j] + f : v[j] * f; if (up ? x > t || (!even && x < 0) : x < t) { x = t; past++; } v[j] = x; } if (past == 8) return; }
}
static void envelope1(int flags, u32 at, int even) {      /* even: the volumes grow by a sum and not by a factor; 2: a rate below 1 counts as going down */
	at &= 0xFFFFF8; if (!fits(at, 80)) return;
	float v[2][8] __attribute__((aligned(32))); u32 rate[2]; s16 to[2], gain[2]; int first = flags & 1, n = (s16)a.count; u32 *m = &RAM32(at); int there = 0;       /* both volumes are at their targets */
	if (first) for (int c = 0; c < 2; c++) {
		rate[c] = e1.rate[c]; to[c] = e1.to[c]; gain[c] = e1.gain[c]; float x = (s16)e1.vol[c], d = x * factor(rate[c]); if (even) d = x + factor(rate[c]); d = d > 32767 ? 32767 : d < -32768 ? -32768 : d; d -= x; d = d > 32767 ? 32767 : d < -32768 ? -32768 : d;
		for (int i = 0; i < 8; i++) { v[c][i] = x + d * (i + 1) * .125f; }
	} else {
		const Kept *p = kept_get(at, K_VOLUME); if (p) { sixteen(p->f, v[0]); m = (u32 *)p->x - 16; there = p->x[4]; }
		else for (int c = 0; c < 2; c++) { af_float(m + c * 8, v[c], 8); if (!(v[c][0] == v[c][7])) for (int i = 0; i < 8; i++) v[c][i] += (u16)RAM16(at + c * 32 + 16 + i * 2) * (1 / 65536.f); }
		to[0] = m[16] >> 16; rate[0] = m[16] << 16 | m[17] >> 16; to[1] = m[17]; rate[1] = m[18]; gain[0] = m[19] >> 16; gain[1] = m[19];
	}
	/* at its target it stays there, and most are */
	const float t0 = to[0], t1 = to[1], f0 = factor(rate[0]), f1 = factor(rate[1]); const int up0 = (s16)(rate[0] >> 16) >= (even != 1), up1 = (s16)(rate[1] >> 16) >= (even != 1), buses = flags & 8 ? 4 : 2;
	int still = 1; if (there) ; else if (!first) for (int c = 0; c < 2; c++) { float t = c ? t1 : t0, f = c ? f1 : f0; if (t < 0 && !even) still = 0; for (int i = 0; i < 8; i++) { float x = even ? v[c][i] + f : v[c][i] * f; if ((c ? up1 : up0) ? x < t : x > t) { still = 0; break; } } } else still = 0;
	u32 bus[4] = { a.out & 0xFF0, e1.dry & 0xFF0, e1.wet_l & 0xFF0, e1.wet_r & 0xFF0 }; n = n < 16 ? 16 : (n + 15) & ~15; if (first && n < 32) n = 32; n >>= 1;
	const float d = (s16)gain[0] * (1 / 32768.f), w = (s16)gain[1] * (1 / 32768.f), k = 1 / 32768.f;
	const int silent = hush == a.in; hush = ~0u;
	if (silent) { if (!still) { ramp_on(v[0], f0, t0, up0, first, n, even); ramp_on(v[1], f1, t1, up1, first, n, even); } }
	else if (still && n <= 256 && !(n & 7)) {
		if (buses == 2 || !gain[1]) bus[2] = bus[3] = 0x1000;       /* nobody listens to these */
		if ((!t0 && !t1) || (!gain[0] && (buses == 2 || !gain[1]))) goto keep;
		const float *i = fr(a.in, n); u32 lo = ~0u, hi = 0; for (int b = 0; b < 4; b++) { if (bus[b] >= 0x1000) continue; if (bus[b] < lo) lo = bus[b]; if (bus[b] + n * 2 > hi) hi = bus[b] + n * 2; }
		if (wait.n && (wait.count != n || wait.half || memcmp(bus, wait.bus, 16))) flush();
		if (!wait.n) { for (int b = 0; b < 4; b++) all_f(bus[b] >> 4, (bus[b] + n * 2 + 15) >> 4); memcpy(wait.bus, bus, 16); wait.count = n; wait.half = 0; wait.lo = lo; wait.hi = hi; }
		int q = wait.n++; fast(wait.v[q].s, i, n * 4); float *g = wait.v[q].m; g[0] = t0 * d * k; g[1] = t1 * d * k; g[2] = t0 * w * k; g[3] = t1 * w * k; wait.v[q].moves = 0; wait.v[q].fixed = 1; if (wait.n == 4) flush();
	} else {
		/* left and right with their own volume for every sample: two voices, one for each side */
		const float *i = fr(a.in, n); u32 lo = ~0u, hi = 0; if (n > 256) return;
		if (buses == 2) bus[2] = bus[3] = 0x1000;
		for (int b = 0; b < 4; b++) { if (bus[b] >= 0x1000) continue; if (bus[b] < lo) lo = bus[b]; if (bus[b] + n * 2 > hi) hi = bus[b] + n * 2; }
		if (wait.n && (wait.n > 2 || wait.count != n || wait.half || memcmp(bus, wait.bus, 16))) flush();
		if (!wait.n) { for (int b = 0; b < 4; b++) all_f(bus[b] >> 4, (bus[b] + n * 2 + 15) >> 4); memcpy(wait.bus, bus, 16); wait.count = n; wait.half = 0; wait.lo = lo; wait.hi = hi; }
		int q = wait.n; wait.n += 2; __typeof__(&ramp) grow = even ? ramp_even : ramp; grow(i, wait.v[q].s, v[0], f0, t0, up0, first, n); grow(i, wait.v[q + 1].s, v[1], f1, t1, up1, first, n);
		for (int c = 0; c < 2; c++, q++) { float *g = wait.v[q].m; g[c] = d * k; g[c + 2] = w * k; g[!c] = g[!c + 2] = 0; wait.v[q].moves = 0; wait.v[q].fixed = 1; }
		if (wait.n == 4) flush();
	}
keep:
	if (!there) {
		Kept *p = kept_put(at, K_VOLUME); if (still) for (int i = 0; i < 8; i++) { v[0][i] = t0; v[1][i] = t1; } sixteen(v[0], p->f); p->x[4] = still;
		p->x[0] = (u32)(u16)to[0] << 16 | rate[0] >> 16; p->x[1] = rate[0] << 16 | (u16)to[1]; p->x[2] = rate[1]; p->x[3] = (u32)(u16)gain[0] << 16 | (u16)gain[1];
	}
#ifndef DREAMCAST
	{ extern u32 alist_loose[256], alist_n; alist_loose[alist_n++ & 255] = at + 8; alist_loose[alist_n++ & 255] = at + 40; }      /* what comes after the point */
#endif
}
static void pole1(int flags, u32 gain, u32 at) {
	int n = (s16)a.count; at &= 0xFFFFF8; if (n <= 0 || !fits(at, 8)) return; n = (n + 15) >> 4 << 3; const float *i = fr(a.in, n); float *o = fw(a.out, n);
	float y1 = 0, y2 = 0, g = (s16)gain * (1 / 16384.f); if (!(flags & 1)) { u32 v = RAM32(at + 4); y2 = (s16)(v >> 16); y1 = (s16)v; }
	/* the book has what comes of a step after 1, 2, .. samples, as for the voices: it is y = g x + p y1 + q y2 */
	if (!(twos & 1)) find_two(0); const float p = two[0][8] * (2048 / 16384.f), q = two[0][12] * (2048 / 16384.f);
	for (; n > 0; n -= 2) {                         /* q y2 is the first to be known; too loud is rare */
		float u = q * y2, v = p * y1, x = *i++ * g; y2 = q * y1; x += u; x += v; if (__builtin_fabsf(x) > 32767) x = x > 0 ? 32767 : -32768; *o++ = x;
		v = p * x; y1 = *i++ * g; y1 += y2; y1 += v; if (__builtin_fabsf(y1) > 32767) y1 = y1 > 0 ? 32767 : -32768; *o++ = y1; y2 = x;
	}
	{ float t[4]; memcpy(t, o - 4, 16); af_int(t, &RAM32(at), 4); }
}
/* n bytes from the memory. Those of a voice are taken by the command 1, all others are samples and wanted as such */
static __attribute__((noinline)) void load(u32 to, u32 at, int n, const u32 *w, const u32 *end) {
	if (!n) return; n = (n + 7) >> 3 << 2; at &= 0xFFFFF8; to &= 0xFF8; if (!fits(at, n * 2)) return;
	if (!((to >> 1 | n) & 7)) {
		while (w < end && (w[0] >> 24 == 8 || w[0] >> 24 == 11 || w[0] >> 24 == 9)) w += 2;
		if (w < end && (w[0] >> 24 & 31) != 1 && (w[0] >> 24 & 31) != 23) { af_float(&RAM32(at), fw(to, n), n); return; }
	}
	iw(to, n); fast(D + (to >> 1), &RAM32(at), n * 2);
}
static void task1(const u32 *w, const u32 *end, int even) {
	static u32 seg[16]; memset(seg, 0, sizeof seg); const u32 *const first = w;
	for (; w < end; w += 2) {
		if (w[0] >> 19 == 8 << 5) { a.in = (w[0] + BASE1) & 0xFFFF; a.out = ((w[1] >> 16) + BASE1) & 0xFFFF; a.count = (s16)w[1]; continue; }      /* nearly half of them */
		u32 x = w[0], y = w[1], at = (seg[y >> 24 & 15] + (y & 0xFFFFFF)) & 0xFFFFFF, lo = (x + BASE1) & 0xFFFF, hi = x >> 16 & 255, yh = ((y >> 16) + BASE1) & 0xFFFF, yl = (y + BASE1) & 0xFFFF; int k;
		switch (x >> 24 & 15) {
		case 1: adpcm(hi & 3, at); break;
		case 2: if ((k = y & 0xFFFF)) { k = (k + 15) >> 4 << 3; if ((lo & 0xFF8) + k * 2 <= BLOCKS * 16) zero(fw(lo & ~7, k), k); } break;
		case 3: envelope1(hi, at, even); break;
		case 4: load(a.in, at, (u16)a.count, w + 2, end); break;
		case 5:
			hush = ~0u;
			if (!(hi & 3) && w > first + 2 && w[-4] >> 24 == 2 && w[-2] >> 24 == 8 && !(w[-2] & 0x80000) && (((w[-4] + BASE1) ^ a.in) & 0xFFFF) == 0 && (int)(w[-3] & 0xFFFF) >= (s16)a.count) {
				const u32 *p = w + 2; u32 in = ~0u; for (; p < end && (p[0] >> 24 == 8 || p[0] >> 24 == 9); p += 2) if (p[0] >> 24 == 8 && !(p[0] & 0x80000)) in = (p[0] + BASE1) & 0xFFFF;
				if (p < end && p[0] >> 24 == 3 && in == a.out && silent1(x & 0xFFFF, at)) break;
			}
			resample1(hi, x & 0xFFFF, at); break;
		case 6: if (a.count) { k = ((u16)a.count + 7) >> 3 << 2; u32 f = a.out & 0xFF8; at &= 0xFFFFF8; if (!fits(at, k * 2)) break;
			if (IS_F(f >> 4) && !(k & 7)) af_int(fr(f, k), &RAM32(at), k); else fast(&RAM32(at), ir(f, k), k * 2); } break;
		case 7: seg[y >> 24 & 15] = y & 0xFFFFFF; break;
		case 8: if (hi & 8) { e1.dry = lo; e1.wet_l = yh; e1.wet_r = yl; } else { a.in = lo; a.out = yh; a.count = (s16)y; } break;
		case 9: if (hi & 8) { e1.gain[0] = x; e1.gain[1] = y; } else if (hi & 4) e1.vol[!(hi & 2)] = x; else { int c = !(hi & 2); e1.to[c] = x; e1.rate[c] = y; } break;
		case 10: copy(yh, lo, y & 0xFFFF); break;
		case 11: k = (x & 0xFFFF) > 256 ? 256 : x & 0xFFFF; books(at, k); break;
		case 12: if (a.count > 0) { k = ((int)a.count + 31) >> 5 << 4; int g = (s16)x; if (g) { fr(yh, k); float *d = fr(yl, k); add(k, g * (1 / 32768.f), F + ((yh & 0xFFE) >> 1), d); } } break;
		case 13: if (a.count > 0) { k = ((int)a.count + 15) >> 4 << 3; ir(yh, k); ir(yl, k); iw(a.out, k * 2); if ((a.out | yh | yl) & 3) break; u32a *d = (u32a *)(D + ((a.out & 0xFFE) >> 1)); const u32a *l = (u32a *)(D + ((yh & 0xFFE) >> 1)), *r = (u32a *)(D + ((yl & 0xFFE) >> 1));
			for (k >>= 1; k--; d += 2) { u32 p = *l++, q = *r++; d[0] = (p & 0xFFFF0000) | q >> 16; d[1] = p << 16 | (q & 0xFFFF); } } break;
		case 14: pole1(hi, x & 0xFFFF, at); break;
		case 15: a.loop = at; break;
		}
	}
	flush();
}
static void store(u32 from, u32 at, int n) { if (!n) return; n = (n + 7) >> 3 << 2; from &= 0xFF8; at &= 0xFFFFF8; if (!fits(at, n * 2)) return; if (IS_F(from >> 4) && !(n & 7)) af_int(fr(from, n), &RAM32(at), n); else fast(&RAM32(at), ir(from, n), n * 2); }
static void leave(u32 to, u32 l, u32 r, int n) {    /* one of the left, one of the right */
	ir(l, n); ir(r, n); iw(to, n * 2); u32a *d = (u32a *)(D + (to >> 1)); const u32a *p = (u32a *)(D + (l >> 1)), *q = (u32a *)(D + (r >> 1));
	for (n >>= 1; n--; d += 2) { u32 a = *p++, b = *q++; d[0] = (a & 0xFFFF0000) | b >> 16; d[1] = a << 16 | (b & 0xFFFF); }
}
/* the newer one of the development tools: see alist.c */
enum { BASEN = 0x4F0, N_IN2 = 0x660, N_DRY_L = 0x9D0, N_DRY_R = 0xB40, N_WET_L = 0xCB0, N_WET_R = 0xE20, N_BYTES = 0x170 };
static void resamplen(int first, u32 pitch, u32 from, u32 to, u32 at) {
	at &= 0xFFFFF8; if (!fits(at, 16)) return; const int n = N_BYTES / 2; float st[4] = { 0 }; u32 pos = 0; pitch <<= 1; from -= 8;
	if (!first) { const Kept *p = kept_get(at, K_RATEN); if (p) { memcpy(st, p->f, 16); pos = p->x[0] >> 16; } else { af_float(&RAM32(at), st, 4); pos = RAM32(at + 8) >> 16; } }
	u32 len = (pos + pitch * n) >> 16; if (len > 0x500) return; float *i = fr(from, len + 16); memcpy(i, st, 16); af_rate(i, fw(to, n), pos, pitch, n, curve); pos += pitch * n;
	Kept *p = kept_put(at, K_RATEN); memcpy(p->f, i + (pos >> 16), 16); p->x[0] = pos << 16;
#ifndef DREAMCAST
	{ extern u32 alist_loose[256], alist_n; alist_loose[alist_n++ & 255] = at; }
#endif
}
static void taskn(const u32 *w, const u32 *end) {
	e1.dry = N_DRY_R; e1.wet_l = N_WET_L; e1.wet_r = N_WET_R; for (int i = 0; i < 2; i++) e1.to[i] = e1.vol[i] = e1.gain[i] = e1.rate[i] = 0;
	for (; w < end; w += 2) {
		u32 x = w[0], y = w[1], at = y & 0xFFFFFF, lo = (x & 0xFFFF) + BASEN; int k, n = x >> 12 & 0xFFF;
		switch (x >> 24 & 127) {
		case 1: a.in = (y >> 12 & 15) + BASEN; a.out = (y & 0xFFF) + BASEN; a.count = y >> 16 & 0xFFF; adpcm(y >> 28 & 3, x & 0xFFFFFF); break;
		case 2: k = ((y & 0xFFFF) + 15) >> 4 << 3; if (!k) k = 8; if ((lo & 0xFF8) + k * 2 <= BLOCKS * 16) zero(fw(lo & ~7, k), k); break;
		case 3: a.in = BASEN; a.out = N_DRY_L; a.count = N_BYTES; e1.vol[1] = x; envelope1((x >> 16 & 1) | 8, at, 1); break;
		case 4: load((x & 0xFFF) + BASEN, at, n, w + 2, end); break;
		case 5: resamplen(y >> 30, y >> 14 & 0xFFFF, (y >> 2 & 0xFFF) + BASEN, y & 3 ? N_IN2 : BASEN, x & 0xFFFFFF); break;
		case 6: store((x & 0xFFF) + BASEN, at, n); break;
		case 9: { int f = x >> 16, c = f >> 2 & 1; if ((f & 6) == 6) { e1.vol[0] = x; e1.gain[0] = y >> 16; e1.gain[1] = y; } else { e1.to[c] = x; e1.rate[c] = y; } break; }
		case 10: copy((y >> 16) + BASEN, lo, y & 0xFFFF ? y & 0xFFFF : 16); break;
		case 11: k = (x & 0xFFFF) > 256 ? 256 : x & 0xFFFF; books(at, k); break;
		case 12: { int g = (s16)x; if (!g) break; float *d; const float *s = fr((y >> 16) + BASEN, N_BYTES / 2); d = fr((y & 0xFFFF) + BASEN, N_BYTES / 2); add(N_BYTES / 2, g * (1 / 32768.f), s, d); break; }
		case 13: leave(BASEN, N_DRY_L, N_DRY_R, N_BYTES / 2); break;
		case 14: e1.rate[1] = (e1.rate[1] & 0xFFFF0000) | (y & 0xFFFF); break;
		case 15: a.loop = at; break;
		}
	}
	flush();
}
/* Nintendo's own of 1996: see alist.c */
#define BASEM 0x450
static void taskm(const u32 *w, const u32 *end) {
	static u32 seg[16]; static u16 vol[3], by[2]; bus_base = BASEM;
	for (; w < end; w += 2) {
		u32 x = w[0], y = w[1], at = (seg[y >> 24 & 15] + (y & 0xFFFFFF)) & 0xFFFFFF, lo = (x + BASEM) & 0xFFFF, hi = x >> 16 & 255, yh = ((y >> 16) + BASEM) & 0xFFFF, yl = (y + BASEM) & 0xFFFF; int k, n = x >> 12 & 0xFF0;
		switch (x >> 24 & 127) {
		case 1: adpcm(hi & 3, at); break;
		case 2: if ((k = y & 0xFFFF)) { k = (k + 15) >> 4 << 3; if ((lo & 0xFFE) + k * 2 <= BLOCKS * 16) zero(fw(lo, k), k); } break;
		case 5: resample1(hi, x & 0xFFFF, at); break;
		case 7: seg[y >> 24 & 15] = y & 0xFFFFFF; break;
		case 8: if (!(hi & 8)) { a.in = lo; a.out = yh; a.count = (s16)y; } break;
		case 10: copy(yh, lo, y & 0xFFFF); break;
		case 11: k = (x & 0xFFFF) > 256 ? 256 : x & 0xFFFF; books(at, k); break;
		case 12: { int g = (s16)x; k = n < 32 ? 16 : (n + 31) >> 5 << 4; if (g) { fr(yh, k); float *d = fr(yl, k); add(k, g * (1 / 32768.f), F + ((yh & 0xFFE) >> 1), d); } break; }
		case 13: if ((int)a.count > 0 && !((a.out | yh | yl) & 3)) leave(a.out & 0xFFE, yh & 0xFFE, yl & 0xFFE, ((int)a.count + 15) >> 4 << 3); break;
		case 14: pole1(hi, x & 0xFFFF, at); break;
		case 15: a.loop = at; break;
		case 16: k = ((y & 0xFFFF) + 31) >> 5 << 5; if (!k) k = 32; do { copy(yh, lo, k); yh += k; lo += k; } while (--hi > 0 && hi < 256); break;
		case 17: { k = (int)((x & 0xFFFF) + 7) >> 3 << 3; if (k < 8) k = 8; static float t[0x400]; if (k > 0x400) break; const float *s = fr(yh, k * 2); for (int i = 0; i < k; i++) t[i] = s[i * 2]; memcpy(fw(yl, k), t, k * 4); break; }
		case 18: vol[2] = x >> 8 & 0xFF00; by[0] = y >> 16; by[1] = y; break;
		case 19: for (int c = 0; c < 2; c++) { a.vol[c * 2] = vol[c]; a.vol[c * 2 + 1] = vol[c] + by[c]; a.vol[4 + c] = vol[2]; a.step[c] = by[c]; vol[c] += by[c] * (((x >> 8 & 255) + 7) >> 3); } a.step[2] = 0; envelope(x & ~0x1Cu, y, 0); break;
		case 20: load(lo, at, n, w + 2, end); break;
		case 21: store(lo, at, n); break;
		case 22: vol[0] = y >> 16; vol[1] = y; break;
		}
	}
	flush(); bus_base = 0;
}
void alistf_task(u32 list, u32 size, u32 data) {
	const int kind = alist_kind(data), one = kind == 2 || kind == 4 || kind == 5; const u32 curve_at = data + (kind == 3 ? 0xB0 : kind == 6 || kind == 9 ? 0x100 : kind == 4 ? 0xD0 : one ? 0xC0 : 0xE0);
	if (curve_of != data) { for (int i = 0; i < 256; i++) curve[i] = (s16)RAM16(curve_at + i * 2) * (1 / 32768.f); for (int k = 0; k < 13; k++) for (int i = 0; i < 16; i++) nibble[k][i] = ((i ^ 8) - 8) * (4096 >> k); curve_of = data; }
	list &= 0x7FFFF8; if (list + size > rdram_size) return; halves = sound_half;
	if (one) { task1(&RAM32(list), &RAM32(list + size), kind >= 4 ? 2 : 0); return; }
	if (kind == 6) { taskm(&RAM32(list), &RAM32(list + size)); return; }
	if (kind == 3) { taskn(&RAM32(list), &RAM32(list + size)); return; }
	kind_ = kind;
	for (const u32 *w = &RAM32(list), *end = w + (size >> 2); w < end; w += 2) {
		u32 x = kind == 1 ? w[0] : alist_as_1(kind, w[0]), y = w[1], at = y & 0xFFFFFF, lo = x & 0xFFFF, hi = x >> 16 & 255, yh = y >> 16, yl = y & 0xFFFF; int n = x >> 12 & 0xFF0;
		switch (x >> 24 & 31) {
		case 1: adpcm(hi, at); break;
		case 2: if (yl) { int k = (yl + 15) >> 4 << 3; zero(fw(lo, k), k); } break;
		case 4: { int k = n < 64 ? 32 : (n + 63) / 64 * 32; const float *s = fr(yh, k); add(k, 1, s, fr(yl, k)); break; }
		case 5: { const u32 *next = voice(w, end); if (next) w = next; else resample(hi, lo, at, NULL); break; }
		case 6: { u32 pos = a.in << 16 | yl; int k = ((int)a.count + 7) >> 3 << 2; if (k <= 0) break; u32 step = lo << 2; ir(a.in, ((k * (u64)step) >> 17) + 4); iw(a.out, k); for (int i = 0; i < k; i++, pos += step) S(D, ((a.out & 0xFFE) >> 1) + i) = S(D, (pos >> 17) & 0x7FF); break; }
		case 7: filter(hi, x, y); break;
		case 8: a.in = lo; a.out = yh; a.count = (s16)yl; break;
		case 9: { if (!hi) hi = 1; float t[64]; fast(t, fr(lo, 64), 256); for (; hi--; yh += 128) fast(fw(yh, 64), t, 256); break; }
		case 10: copy(yh, lo, yl); break;
		case 11: books(at, lo > 512 ? 512 : lo); break;
		case 12: { int k = (n + 31) >> 5 << 4, g = (s16)lo; if (k < 16) k = 16; if (!g) break; const float *s = fr(yh, k); add(k, g == 0x7FFF ? 1 : g * (1 / 32768.f), s, fr(yl, k)); break; }
		case 13: { int k = n < 8 ? 4 : (n + 7) >> 3 << 2; ir(yh, k); ir(yl, k); iw(lo, k * 2); s16 *d = D + ((lo & 0xFFE) >> 1); const s16 *l = D + ((yh & 0xFFE) >> 1), *r = D + ((yl & 0xFFE) >> 1); if ((lo | yh | yl) & 3) break; for (int i = 0; i < k; i++) ((u32 *)d)[i] = (u32)(u16)S(l, i) << 16 | (u16)S(r, i); break; }
		case 14: { int k = (int)lo < 32 ? 16 : ((int)lo + 31) >> 5 << 4; float g = (int)(x >> 4 & 0xF000) * (1 / 65536.f) + (x >> 20 & 15) - 1, *d = fr(yh, k); add(k, g, d, d); break; }
		case 15: a.loop = at; break;
		case 16: { int k = (yl + 31) >> 5 << 5; if (!k) k = 32; do { copy(yh, lo, k); yh += k; lo += k; } while (--hi > 0 && hi < 256); break; }
		case 17: { int k = ((int)lo + 7) >> 3 << 3; if (k < 8) k = 8; static float t[0x800]; if (k > 0x400) break; const float *s = fr(yh, k * 2); for (int i = 0; i < k; i++) t[i] = s[i * 2]; memcpy(fw(yl, k), t, k * 4); break; }
		case 18: a.vol[4] = x >> 8 & 0xFF00; a.vol[5] = a.vol[4] + x; a.step[2] = x; a.step[0] = yh; a.step[1] = yl; break;
		case 19: if (kind == 8 && !a.vol[5]) a.vol[4] = a.step[2] = 0; envelope(x, y, 0); break;
		case 20: if (n) { int k = (n + 7) >> 3 << 2; at &= 0xFFFFF8; if (fits(at, k * 2)) { iw(lo & ~7u, k); fast(D + ((lo & 0xFF8) >> 1), &RAM32(at), k * 2); } } break;
		case 21: if (n) { int k = (n + 7) >> 3 << 2; u32 f = lo & 0xFF8; at &= 0xFFFFF8; if (!fits(at, k * 2)) break;
			if (IS_F(f >> 4) && !(k & 7)) { af_int(fr(f, k), &RAM32(at), k); } else fast(&RAM32(at), ir(f, k), k * 2); } break;
		case 22: a.vol[0] = yh; a.vol[1] = yh + a.step[0]; a.vol[2] = yl; a.vol[3] = yl + a.step[1]; break;
		case 23: { int k = (n = a.count) > 0 ? (n + 31) >> 5 << 4 : 0; ir(a.in, k / 2 + 1); const u8 *d = (const u8 *)D; float *o = fw(a.out, 16 + k); begin(hi, at, o); for (int i = 0; i < k; i++) o[16 + i] = (s16)(d[((a.in & 0xFFF) + i) ^ 3] << 8); keep_put(o + k, at); break; }
		case 27: pole1(hi, lo, at); break;
		case 28: if ((int)a.count > 0 && !((a.out | yh | yl) & 3)) leave(a.out & 0xFFE, yh & 0xFFE, yl & 0xFFE, ((int)a.count + 15) >> 4 << 3); break;
		case 29: { int k = (int)lo < 64 ? 32 : ((int)lo + 63) >> 6 << 5; const s16 *t = ir(yl + hi, 32); s16 c[32]; for (int i = 0; i < 32; i++) c[i] = S(t, i); float *d = fr(yh, k); for (int i = 0; i < k; i++) { float v = d[i] * c[i & 31]; d[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; } break; }
		}
	}
	flush();
}
