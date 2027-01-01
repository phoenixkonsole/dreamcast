/* Loops in programs of the signal processor that take most of the time of these programs, done natively.
 *
 * The program itself is not replaced: when it comes to such a loop all rounds but the last are done here, exactly, and
 * the last one goes the usual way. So everything the loop leaves behind is right without being known here. Some are done
 * up to the return: these give the place where it goes on, DONE(register), the others 0.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "rsp.h"
#include "rdp.h"
#define DONE(register_) return (rsp.r[register_] & 0xFFC) | 0x1000
int rsp_known_off, rsp_exact;                       /* for tests; exact: voices are added up as slowly and exactly as the program does it */
#define S16(a) (*(s16 *)((u8 *)spmem + (((a) & 0xFFE) ^ 2)))
#define U8(a) (((u8 *)spmem)[((a) & 0xFFF) ^ 3])
static inline s32 clamp(s32 x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }

/* Sums of products of 16 bit numbers, from memory to memory: the SH-4 has a command for that. (Not under
 * qemu: older versions of it take 32 bits for this command, and stop at addresses that are right.) */
#ifdef _arch_dreamcast
#define M1 "mac.w @%1+,@%2+\n\t"
#define SUM(start, p, q, macs, n) ({ s32 r_; const s16 *p_ = (p), *q_ = (q); __asm__("lds %5,macl\n\t" macs "sts macl,%0" : "=r"(r_), "=r"(p_), "=r"(q_) : "1"(p_), "2"(q_), "r"(start), "m"(*(const s16 (*)[n])p_), "m"(*(const s16 (*)[n])q_) : "mach", "macl"); r_; })
#else
#define M1
#define SUM(start, p, q, macs, n) ({ u32 r_ = (start); const s16 *p_ = (p), *q_ = (q); for (int i_ = 0; i_ < (n); i_++) r_ += (u32)(p_[i_] * q_[i_]); (s32)r_; })
#endif
static inline s32 fit(s32 x) { return x == (s16)x ? x : x < 0 ? -32768 : 32767; }

/* The curve, once more for samples that begin in the upper half of a word: two are left out then */
static s16 curve_odd[64][6] __attribute__((aligned(8)));
static int curve_ok(const u32 *from) {
	static u32 seen[128]; static int good; int i = 0; while (i < 128 && seen[i] == from[i]) i++;
	if (i == 128) return good;
	memcpy(seen, from, sizeof seen); good = 1; const s16 *c = (const s16 *)seen;
	for (int k = 0; k < 64; k++, c += 4) {
		s16 *o = curve_odd[k]; o[0] = c[1]; o[1] = o[4] = 0; o[2] = c[3]; o[3] = c[0]; o[5] = c[2];
		int all = 0; for (int q = 0; q < 4; q++) all += c[q] < 0 ? -c[q] : c[q]; if (all > 60000) good = 0;
	}
	return good;
}
static __attribute__((noinline)) s32 around(u32 p, const s16 *q) {      /* it goes on at the beginning of the memory */
	const u32 a = p >> 15 & 0xFFE; return 0x4000 + S16(a) * q[1] + S16(a + 2) * q[0] + S16(a + 4) * q[3] + S16(a + 6) * q[2];
}
static __attribute__((noinline)) u32 lane(u32 p, const u32 step, const u32 limit, const u32 back, int n, s16 *o, const s16 *curve) {
	const u8 *const from = (const u8 *)spmem; const u32 mask = 0xFFC;
	do {
		const u32 at = p >> 15 & mask, c = p >> 10 & 63; s32 x;
		if (at > 0xFF4) x = around(p, curve + c * 4);
		else if (p & 0x10000) x = SUM(0x4000, (const s16 *)(from + at), curve_odd[c], M1 M1 M1 M1 M1 M1, 6);
		else x = SUM(0x4000, (const s16 *)(from + at), curve + c * 4, M1 M1 M1 M1, 4);
		x >>= 15; p += step; *o = fit(x); o += 8; if (p >= limit) p += back;
	} while (--n);
	return p;
}
/* adds with a volume that stays, or that goes up or down so little that it can stay for four samples */
static __attribute__((noinline)) void mix_flat(s16 *d, const s16 *o, int n, const int w) {      /* n: in fours */
#define ONE(i) x = d[i] + ((o[i] * w + 0x4000) >> 15); d[i] = fit(x);
	do { s32 x; ONE(0) ONE(1) ONE(2) ONE(3) d += 4; o += 4; } while (--n);
}
static __attribute__((noinline)) void mix_slope(s16 *d, const s16 *o, int n, s32 at, const s32 add) {
	do { const int w = at >> 16; s32 x; ONE(0) ONE(1) ONE(2) ONE(3) d += 4; o += 4; at += add; } while (--n);
}
/* n rounds of eight samples: the voice, and then it is added to those of the four sums that have a volume (on: 1, 2: it changes) */
static s16 *voice_do(const int n, const s16 *const curve, u32 *const pos, const u32 step, const s32 limit, const s32 back, const u32 *const to, s32 (*const vol)[8], const s32 *const add, const int *const on, const int *const straight) {
	static s16 out[64 * 8] __attribute__((aligned(8)));
	for (int i = 0; i < 8; i++) {
		pos[i] = lane(pos[i], step, (u32)limit << 16, (u32)back << 16, n, out + (i ^ 1), curve);
	}
	for (int k = 0; k < 4; k++) {
		if (!on[k]) continue;
		const s16 *o = out; u32 at = to[k] & 0xFF0;
		for (int left = n; left; ) {                /* it goes on at the beginning of the memory */
			int m = (0x1000 - at) >> 4; if (m > left) m = left; left -= m; s16 *d = (s16 *)((u8 *)spmem + at); at = 0;
			const s32 a = add[k], w = vol[k][1];
			if (!(on[k] & 2)) mix_flat(d, o, m * 2, w >> 16);
			else if (straight[k]) { mix_slope(d, o, m * 2, vol[k][1] + (a >> 4) + (a >> 5), a >> 1); for (int i = 0; i < 8; i++) vol[k][i] += a * m; }
			else for (int q = m; q; q--, o += 8, d += 8) for (int i = 0; i < 8; i++) { const s32 x = vol[k][i]; d[i] = fit(d[i] + ((o[i] * (x >> 16) + 0x4000) >> 15)); vol[k][i] = x + a; }
			if (!(on[k] & 2) || straight[k]) o += m * 8;
		}
	}
	return out;
}
/* A voice: eight samples a round, each from four with the curve for its place between them, then added to four sums with
 * volumes that go up or down. In one version (other) the lower half of the first volume does not carry into the upper one. */
static inline void voice(const int other) {
	u32 *const r = rsp.r; Vec *const v = rsp.v; const int n = ((s32)(r[29] - r[26]) >> 4) - 1;
	if (n < 1 || n > 64 || (r[29] | r[26] | r[25] | r[27] | r[28]) & 15) return;
	for (int i = 0; i < 8; i++) if (v[28].s[i] != 1 || v[1].s[i] < 0 || v[1].s[i] > 0x6000) return;
	for (int i = 0; i < 16; i++) if (v[8 + (i >> 2)].s[i & 3] != ((i >> 2) == (i & 3)) || v[8 + (i >> 2)].s[4 + (i & 3)] != ((i >> 2) == (i & 3))) return;
	const s32 limit = v[31].s[1], back = v[31].s[2] - limit, first = v[31].s[0]; if (v[31].s[3] != 2 || v[31].s[4] != 8 || v[31].s[5] != 64 || first < 0 || first & 7 || first + 512 > 4096 || limit <= 0) return;
	const u32 step = (u32)v[7].u[0] << 16 | v[7].u[1]; if (step >> 16 > 0x100) return;
	/* the four sums: where, volumes, how these change */
	static const u8 where[4] = { 28, 27, 25, 26 }, high[4] = { 18, 16, 13, 12 }, low[4] = { 19, 17, 15, 14 }, by[4] = { 3, 2, 1, 0 };
	static s32 vol[4][8]; s32 add[4]; int on[4], straight[4]; s16 rest[8];
	for (int k = 0; k < 4; k++) {
		const int apart = other && !k;
		add[k] = (s32)((u32)v[20].u[by[k]] << 16 | (apart ? 0 : v[21].u[by[k]])); on[k] = add[k] != 0;
		for (int i = 0; i < 8; i++) {
			s32 x = vol[k][i ^ 1] = (s32)((u32)v[high[k]].u[i] << 16 | (apart ? 0 : v[low[k]].u[i])); s64 z = x + (s64)add[k] * n;
			if (z != (s32)z || x >> 16 == -32768 || z >> 16 == -32768) return;      /* it would stop at the end of the numbers */
			if (apart) rest[i] = clamp(v[19].s[i] + v[21].s[3] * n);
			on[k] |= x >> 16 != 0; if (x >> 16 != vol[k][1] >> 16) on[k] |= 2;
		}
		if (add[k]) on[k] |= 2;
		straight[k] = add[k] < 64 << 16 && add[k] > -(64 << 16); for (int i = 1; i < 8; i++) { s32 e = vol[k][i ^ 1] - vol[k][1] - (add[k] >> 3) * i; if (e >= 65536 || e <= -65536) straight[k] = 0; }
	}
	const s16 *const curve = (const s16 *)((u8 *)spmem + first);
	u32 pos[8]; for (int i = 0; i < 8; i++) { u32 p = pos[i] = (u32)v[1].u[i] << 16 | v[2].u[i]; if (r[9 + i] != ((p >> 16) * 2 & 0xFFFF) || r[17 + i] != ((p & 0xFFFF) >> 10) * 8 + first) return; }
	if (!curve_ok((const u32 *)curve)) return;
	u32 to[4]; for (int k = 0; k < 4; k++) to[k] = r[where[k]];
	voice_do(n, curve, pos, step, limit, back, to, vol, add, on, straight);
	for (int k = 0; k < 4; k++) { r[where[k]] += n * 16; for (int i = 0; i < 8; i++) { v[high[k]].s[i] = vol[k][i ^ 1] >> 16; v[low[k]].s[i] = other && !k ? rest[i] : vol[k][i ^ 1]; } }
	for (int i = 0; i < 8; i++) { u32 p = pos[i]; v[1].s[i] = p >> 16; v[2].s[i] = p; r[9 + i] = (p >> 16) * 2 & 0xFFFF; r[17 + i] = (((p & 0xFFFF) >> 10) * 8 + first) & 0xFFFF; }
}
static int voice_a(void) { voice(0); return 0; }
static int voice_b(void) { voice(1); return 0; }
/* ADPCM: 32 samples a round. The first two are stored as they are, the others as 4 bits each */
typedef struct { u32 from, start, to, second; } Pack;
static void unpack_do(const u32 books, const int n, Pack *const at) {
	u32 from = at->from, start = at->start, to = at->to;
	for (int round = n; round > 0; round--) {
		const u32 head = U8(from), book = ((head & 0xF0) << 1) + books; const int down = head & 15;
		static s16 a[8], b[10] __attribute__((aligned(8))); for (int i = 0; i < 8; i++) { a[i] = S16(book + i * 2); b[7 - i] = S16(book + 16 + i * 2); } b[8] = 2048;
		s32 x = 0, y = 0;
		for (int g = 0; g < 4; g++) {
			static s16 e_[10] __attribute__((aligned(8))); s16 *const e = e_ + 1; for (int i = 0; i < 4; i++) { const s32 t = U8(from + g * 4 + i); e[i * 2] = (s16)(t << 8 & 0xF000) >> down; e[i * 2 + 1] = (s16)(t << 12) >> down; }
			s16 *d = (s16 *)((u8 *)spmem + ((to + g * 16) & 0xFF0)); s32 p, q;
#define NEXT(i, macs) q = fit(SUM(a[i] * x, w, b + 7 - (i), macs, (i) + 2) >> 11);
			if (!g) {
				x = S16(start); y = S16(start + 2); d[1] = x; d[0] = y; const s16 *w = e + 1; e[1] = y;
				NEXT(0, M1 M1) d[3] = q; NEXT(1, M1 M1 M1) d[2] = q; NEXT(2, M1 M1 M1 M1) d[5] = q; NEXT(3, M1 M1 M1 M1 M1) d[4] = q; NEXT(4, M1 M1 M1 M1 M1 M1) d[7] = p = q; NEXT(5, M1 M1 M1 M1 M1 M1 M1) d[6] = q;
			} else {
				const s16 *w = e_; e_[0] = y;
				NEXT(0, M1 M1) d[1] = q; NEXT(1, M1 M1 M1) d[0] = q; NEXT(2, M1 M1 M1 M1) d[3] = q; NEXT(3, M1 M1 M1 M1 M1) d[2] = q; NEXT(4, M1 M1 M1 M1 M1 M1) d[5] = q; NEXT(5, M1 M1 M1 M1 M1 M1 M1) d[4] = q;
				NEXT(6, M1 M1 M1 M1 M1 M1 M1 M1) d[7] = p = q; NEXT(7, M1 M1 M1 M1 M1 M1 M1 M1 M1) d[6] = q;
			}
			x = p; y = q;
		}
		to += 64; from += 16; if (!(at->second ^= 1)) { from += 8; start += 32; } start += 4;
	}
	at->from = from; at->start = start; at->to = to;
}
static void unpack(const u32 books) {
	u32 *const r = rsp.r; const int n = (s32)r[15] - 1; Pack at = { r[10], r[11], r[12], r[14] }; if (n < 1 || n > 64 || at.to & 15 || at.start & 1 || at.second > 1) return;
	unpack_do(books, n, &at); r[10] = at.from; r[11] = at.start; r[12] = at.to; r[14] = at.second; r[15] -= n;
}
static int unpack_a(void) { unpack(0xEE0); return 0; }
static int unpack_b(void) { unpack(0x220); return 0; }

/* ---- A program for races that does everything: points, triangles, and the sound, too */
#define HALF(a) (((u16 *)spmem)[((a) & 0xFFE) >> 1 ^ 1])
#define WORD(a) spmem[((a) & 0xFFC) >> 2]
/* its sound comes in pieces of 9 bytes for 16 samples. Of each round: what the four bits give by themselves, times the scale, and then what the two samples before add */
static int race_unpack(void) {
	u32 *const r = rsp.r; int n = (s32)r[28] / 9; if (n < 1 || n > 64 || (s32)r[28] % 9) return 0;
	u32 from = r[6], to = r[7]; s32 x = (s16)HALF(0), y = (s16)HALF(2); r[28] -= n * 9;
	s16 back[16] __attribute__((aligned(8))); const u32 *book = 0; back[7] = 2048;
	do {
		const int c = U8(from); const u32 at = (0x630 + (c & 15) * 32) & 0xFFF; const s32 scale = (s16)(1 << (c >> 4)); from++;
		const u32 *const b = &spmem[at >> 2]; if (b != book) { book = b; for (int i = 0; i < 7; i++) back[6 - i] = HALF(at + 16 + i * 2); }
		for (int half = 0; half < 2; half++, from += 4, to += 16) {
			s16 e[8] __attribute__((aligned(8))); for (int i = 0; i < 4; i++) { const int v = (s8)U8(from + i); e[i * 2] = v >> 4; e[i * 2 + 1] = (s8)(v << 4) >> 4; }
			s32 p = 0, q = 0; const s16 *w = back + 7;
#define STEP_(i, macs) { const s32 t = SUM(0, e, w, macs, i + 1); w--; const s64 m = (s64)t * scale; s32 v = (s32)m; if (__builtin_expect(v != m, 0)) v = (m < 0 ? (s32)0x80000000 : 0x7FFF0000) | (v & 0xFFFF); \
	const u32 k = book[i >> 1], l = book[(i >> 1) + 4]; const s32 s = (s32)((u32)(x * (i & 1 ? (s16)k : (s32)k >> 16)) + (u32)(y * (i & 1 ? (s16)l : (s32)l >> 16))); \
	s32 o = ((s >> 1) + (v >> 1) + (s & v & 1)) >> 10; o = fit(o); HALF(to + i * 2) = o; p = q; q = o; }
			STEP_(0, M1) STEP_(1, M1 M1) STEP_(2, M1 M1 M1) STEP_(3, M1 M1 M1 M1) STEP_(4, M1 M1 M1 M1 M1) STEP_(5, M1 M1 M1 M1 M1 M1) STEP_(6, M1 M1 M1 M1 M1 M1 M1) STEP_(7, M1 M1 M1 M1 M1 M1 M1 M1)
			x = p; y = q;
		}
	} while (--n);
	HALF(0) = x; HALF(2) = y; r[6] = from; r[7] = to; DONE(26);
}
/* a voice in its pitch and with its two volumes into the sum: four samples in a round, each for left and right */
static int race_mix(void) {
	u32 *const r = rsp.r; Vec *const v = rsp.v; int n = (s32)r[6] > 0 ? ((s32)r[6] + 3) / 4 : 1; u32 to = r[11]; if (n > 512 || to & 15) return 0;
	r[6] -= n * 4; r[11] += n * 16; const u32 left = v[11].u[0], right = v[11].u[1]; u32 at[4], by[4];
	for (int k = 0; k < 4; k++) { at[k] = (u32)v[8].u[k * 2] << 16 | v[7].u[k * 2]; by[k] = (u32)v[6].u[k * 2] << 16 | v[5].u[k * 2]; }
	do {
		u32 last = 0; for (int k = 0; k < 4; k++, to += 4) {
			const u32 p = at[k], a = 0x30 + (p >> 15 & 0xFFFE); const s32 s = (s16)HALF(a), d = clamp((s16)HALF(a + 2) - s), x = clamp(s + (d * (s32)(p & 0xFFFF) >> 16));
			u32 *const o = &WORD(to); const s32 l = ((s32)*o >> 16) + (x * (s32)left >> 16), m = (s16)*o + (x * (s32)right >> 16); *o = (u32)fit(l) << 16 | (fit(m) & 0xFFFF); last = p;
		}
		for (int k = 0; k < 4; k++) at[k] = by[k] + last;
	} while (--n);
	DONE(26);
}

/* points, always two of them: times the matrix, which sides of the picture they lie behind, 1/w, and where on the screen they are */
static int race_points(void) {
	u32 *const r = rsp.r; const u32 matrix = r[28]; int pairs = (r[27] >> 25) + 1; u32 from = r[27] >> 12, to = r[27]; if ((from & 1) || (to & 3) || (matrix & 7)) return 0;
	s32 m[4][4], scale[2], move[2]; for (int k = 0; k < 4; k++) for (int c = 0; c < 4; c++) m[k][c] = (s32)((u32)HALF(matrix + k * 8 + c * 2) << 16 | HALF(matrix + 32 + k * 8 + c * 2));
	const u32 flat = rsp.v[13].u[1] = HALF(18), twice = (u16)clamp((s16)flat * 2), thick = HALF(6); const s32 fog = (s16)HALF(14); rsp.v[13].u[0] = HALF(16);
	for (int c = 0; c < 2; c++) { scale[c] = (s16)HALF(c * 2) * (s32)twice; move[c] = (s16)HALF(8 + c * 2); }
	/* what comes out may lie over what is still to be read: the next two are read when it is known where on the screen these are, but before that is stored */
	s16 at[6]; for (int c = 0; c < 6; c++) at[c] = HALF(from + c * 2);
	u32 place[2], bits[2];
	for (int left = pairs * 2; left; left--, to += 16) {
		const int k = left & 1; const s32 x = at[k * 3], y = at[k * 3 + 1], z = at[k * 3 + 2]; s32 p[4];
		for (int c = 0; c < 4; c++) { const s64 a = (s64)m[0][c] * x + (s64)m[1][c] * y + (s64)m[2][c] * z + m[3][c]; const s32 q = (s32)a; p[c] = __builtin_expect(q == a, 1) ? q : a < 0 ? (s32)0x80000000 : 0x7FFFFFFF; }
		const s32 w = p[3], n = rsp_reciprocal((s32)((s64)w * flat >> 16)), up = n < 0 ? 0x7FFF : n >> 16; const u32 down = n & 0xFFFF; u32 cut = 0, xy = 0;
		for (int c = 0; c < 3; c++) { const s32 q = p[c]; if ((q ^ w) < 0) cut |= (q + w <= 0) << c | (w < 0) << (c + 4); else cut |= (w < 0) << c | (q >= w) << (c + 4); }
		for (int c = 0; c < 2; c++) {
			const s64 a = ((s64)p[c] * down >> 16) + (s64)(s32)(p[c] & 0xFFFF) * up; const s32 h = (s32)(a >> 16); const u32 l = h == (s16)h ? (u32)a & 0xFFFF : h < 0 ? 0 : 0xFFFF; const s32 g = clamp(h + (p[c] >> 16) * up);
			const s64 b = ((s64)scale[c] * l >> 16) + (s64)scale[c] * g; xy = xy << 16 | (clamp((s32)(b >> 16) + move[c]) & 0xFFFF);
		}
		WORD(to + 4) = n; WORD(to + 8) = (u32)(p[0] >> 16) << 16 | (u32)p[1] >> 16; WORD(to + 12) = (u32)(p[2] >> 16) << 16 | (u32)w >> 16;
		place[k] = xy; bits[k] = cut << 8 | U8(0x7B0 + clamp(fog + ((w >> 16) * (s32)thick >> 16)));
		if (!k) continue;
		from += 12; for (int c = 0; c < 6; c++) at[c] = HALF(from + c * 2);
		WORD(to - 16) = place[0]; WORD(to) = place[1]; HALF(to - 4) = bits[0]; HALF(to + 12) = bits[1];
	}
	DONE(26);
}
/* two matrices become one */
static int race_matrix(void) {
	const u32 a = rsp.r[27] >> 16, b = rsp.r[28], to = rsp.r[27]; if ((a | b) & 7 || (b | to) & 15) return 0;
	for (int row = 0; row < 4; row += 2) {
		u16 hi[8], lo[8];
		for (int k = 0; k < 8; k++) {
			const u32 q = b + (row + (k >> 2)) * 8; s64 sum = 0; s32 last = 0;
			for (int j = 0; j < 4; j++) {
				const u32 p = a + j * 8 + (k & 3) * 2; const s32 ah = (s16)HALF(p), bh = (s16)HALF(q + j * 2); const u32 al = HALF(p + 32), bl = HALF(q + 32 + j * 2);
				last = ah * bh; sum += (s64)(al * bl >> 16) + (s64)ah * (s32)bl + (s64)bh * (s32)al; if (j < 3) sum += (s64)last << 16;
			}
			const s32 h = (s32)(sum >> 16); lo[k] = h == (s16)h ? (u16)sum : h < 0 ? 0 : 0xFFFF; hi[k] = clamp(h + last);
		}
		for (int k = 0; k < 8; k++) HALF(to + row * 8 + k * 2 + 32) = lo[k], HALF(to + row * 8 + k * 2) = hi[k];
	}
	DONE(26);
}

/* A triangle: the program works out edges and slopes for the drawing processor, 160 bytes of them, and drawing here needs the corners
 * again. So they go there as they are, in the same place and as long, with a number no program uses. This one is done as a whole */
static int race_corners(u32 from) {
	const u32 to = 0xC20 + rsp.r[23]; if (((from | to) & 7) || to + 0xA0 > 0x1000 || from + 48 > 0x1000) return 0;
	const u32 *a = &spmem[from >> 2]; u32 *b = &spmem[to >> 2]; b[0] = 0x01000000 | HALF(0xC1E); b[1] = RDP_CORNERS; b += 2; for (int i = 0; i < 12; i++) b[i] = a[i];
	rsp.r[23] += 0xA0; DONE(31);
}
static int race_first(void) { return race_corners(rsp.r[3] + 32); }
static int race_second(void) { return race_corners(rsp.r[3] + 16); }

/* ---- A program that draws a list of triangles sorted by depth. An object of the list lies at r16: the next one, up to three modes, the
 * corners. Modes that are not the last ones are fetched on the way, and it goes on where it was: that is why there are several
 * places to begin at. Here, too, the corners go to the drawing instead of edges */
static void sorted_put(const u32 *const v, const int plain) {         /* place, colour (and s and t, 1/w) of each */
	u32 *b = &spmem[(rsp.r[23] & 0xFF8) >> 2]; b[0] = 0x01000000 | plain << 23; b[1] = RDP_CORNERS; b += 2;
	for (int i = 0; i < 3; i++, b += 4) { b[0] = v[i * 4]; b[1] = v[i * 4 + 1]; b[2] = v[i * 4 + 2]; b[3] = v[i * 4 + 3]; }
}
/* the drawing is on its way: now the next object is fetched */
static void sorted_next(void) {
	u32 *const r = rsp.r; r[19] = r[29] & r[15]; r[21] = r[29] & 7; r[18] = U8(0x22C + r[21]); r[20] = r[16]; r[14] = r[19] ? 0x1428 : 0x13E4;
	if (r[19]) { r[17] = 0; rsp_mtc0(0, r[20]); rsp_mtc0(1, r[19]); rsp_mtc0(2, r[18]); }
}
static inline void vec_load(int n, u32 at) { for (int i = 0; i < 8; i++) rsp.v[n].u[i] = HALF(at + i * 2); }
static u32 vec_word(int n, int k) { return (u32)rsp.v[n].u[k * 2] << 16 | rsp.v[n].u[k * 2 + 1]; }
/* until there is something else to do. The places: before each of the modes (0, 1, 2; the plain ones have only one: 4) and behind them (3, 5) */
static int sorted(int stage) {
	u32 *const r = rsp.r; const u32 o = r[16]; u32 first = 8;
	for (;;) {
		switch (stage) {
		case 0: r[24] = WORD(o + 4); r[3] = WORD(0x1D0); r[4] = WORD(0x1D4); WORD(0x1D0) = r[24]; r[13] = 0x6D0; if (r[24] != r[3]) return 0x12A4;      /* fall through */
		case 1: r[24] = WORD(o + 8); r[29] = WORD(o); WORD(0x1D4) = r[24]; r[13] = 0x6FC; if (r[24] != r[4]) return 0x12A4;      /* fall through */
		case 2: r[24] = WORD(o + 12); r[3] = r[24] ? WORD(0x1D8) : 0; WORD(0x1D8) = r[24]; r[13] = 0x7E0; if (r[24] != r[3]) return 0x12A4;      /* fall through */
		case 3: { u32 v[12]; for (int i = 0; i < 12; i++) v[i] = vec_word(2 + (i >> 2), i & 3); sorted_put(v, 0); break; }
		case 4: r[11] = WORD(0x1D0); if (r[5]) return 0x1ECC; WORD(0x1D0) = r[24]; r[29] = WORD(o); r[13] = 0x4FC; if (r[24] != r[11]) return 0x12A4;      /* fall through */
		case 5: { u32 v[12]; for (int i = 0; i < 3; i++) { const u32 at = o + (i ? 8 + i * 8 : first); v[i * 4] = WORD(at); v[i * 4 + 1] = WORD(at + 4); v[i * 4 + 2] = 0; v[i * 4 + 3] = 1; } sorted_put(v, 1); }
		}
		sorted_next(); r[21] <<= 1; r[23] += 0xA0; r[13] = rsp_mfc0(4); r[31] = r[14]; r[14] = rsp_mfc0(6);
		if ((s32)r[1] <= 0) {                      /* the second triangle of this object */
			WORD(o) = r[2]; r[1] = 1;
			if (stage > 3) first = 0x20, r[29] = r[2], stage = 5; else vec_load(2, o + 0x40), stage = 0;
			continue;
		}
		if (r[23] > 0xE70 || r[31] != 0x1428 || r[13] & 0x80) return 0x1DE0;
		const u32 kind = HALF(0x232 + r[21]); r[1] = (s32)(s16)kind; first = 8; vec_load(2, o + 0x10); vec_load(3, o + 0x20);
		if (kind == 0x1688 || kind == 0x9680) { if (kind != 0x1688) r[2] = WORD(o), WORD(o) = 0; r[12] = 0; vec_load(4, o + 0x30); stage = 0; }
		else if (kind == 0x14A0 || kind == 0x9498) { if (kind != 0x14A0) r[2] = WORD(o), WORD(o) = 0; r[24] = WORD(o + 4); r[5] = 0; stage = 4; }
		else return 0x1000 | kind;
	}
}
static int sorted_a(void) { return sorted(0); }
static int sorted_b(void) { return sorted(1); }
static int sorted_c(void) { return sorted(2); }
static int sorted_d(void) { return sorted(3); }
static int plain_a(void) { return sorted(4); }
static int plain_b(void) { return sorted(5); }
/* its modes: most of the commands are only copied, some with an address */
static int sorted_modes(void) {
	u32 *const r = rsp.r; u32 to = r[23], from = r[22];
	for (;;) {
		to += 8; const u32 a = r[11] = WORD(from + 0xC80); u32 b = r[12] = WORD(from + 0xC84); if (!from) { r[20] = (s32)a >> 24; r[23] = to; r[22] = from; return 0x1308; }
		const u32 go = r[20] = HALF(0x2E2 + ((s32)a >> 24) * 2); WORD(to) = a; from += 8;
		if (go == 0x1388) b = (b & 0xFFFFFF) + WORD(0xF8 + (b >> 22 & 0x3C)); else if (go != 0x12DC) { WORD(to + 4) = b; r[23] = to; r[22] = from; return 0x1000 | go; }
		WORD(to + 4) = b;
	}
}

static const struct { u32 first; int words; u32 sum; int (*fn)(void); } known[] = {
	{ 0x4b271094, 89, 0x1835c7f7, voice_a }, { 0x4a05296c, 146, 0xc565cba0, unpack_a },
	{ 0x4b271094, 89, 0x4e340609, voice_b }, { 0x4a05296c, 146, 0x6601c20c, unpack_b },
	{ 0x90c90000, 139, 0xf0a11e84, race_unpack }, { 0x48074000, 32, 0x90867ef3, race_mix }, { 0xc8190807, 82, 0x91f5b56e, race_points }, { 0x001b0c02, 24, 0x7acacad0, race_matrix },
	{ 0x22e20c20, 178, 0x1ce5a70e, race_first }, { 0xc8612001, 181, 0x7c88183e, race_second },
	{ 0x4be317d5, 185, 0xc54d666b, sorted_a },
	{ 0x4be43fd5, 172, 0x2971fcb6, sorted_b },
	{ 0x4be647f2, 161, 0xdeaf1fbd, sorted_c },
	{ 0x4b00f58e, 104, 0x80739104, sorted_d },
	{ 0x4ba22a60, 108, 0xaf72fb7a, plain_a },
	{ 0x4a065ba7, 97, 0x20f4c059, plain_b },
	{ 0x22f70008, 66, 0xe65b3666, sorted_modes },
};
/* is there one at this place? */
int (*rsp_known(u32 pc))(void) {
	const u32 *m = spmem + 1024 + (pc >> 2);
	for (int k = 0; k < (int)(sizeof known / sizeof *known); k++) {
		if (m[0] != known[k].first || (pc >> 2) + known[k].words > 1024 || rsp_known_off) continue;
		u32 sum = 0; for (int i = 0; i < known[k].words; i++) sum = (sum << 5 | sum >> 27) * 3 + m[i];
		if (sum == known[k].sum) return known[k].fn;
#ifdef RSP_SUMS
		say("RSP loop %d at %03x: sum %08x", k, (unsigned)pc, (unsigned)sum);
#endif
	}
	return 0;
}

/* ---- One of these programs from beginning to end: as good as every instruction of it was for a loop above or stood between
 * two of them. A task has some parts of 192 samples, each with voices in a row. The memory is used as the program does it:
 * 0x20 the curve (the first edition has all of this 0xF0 earlier, and the books behind it), 0x220 the books of a voice, 0x340 the part, 0x350 the voice, 0x3F0 left, 0x570 right, 0x6F0 the second
 * samples of a voice and what else is needed for a moment, up to 0xAF0 its samples, 0xCB0 what stays from task to task: four
 * volumes, 0xCC0 the third sum, 0xE40 the end of the echo; 0xE50 the fourth sum */
#define BYTE(a) U8(a)
#define SAMPLES(a) ((s16 *)((u8 *)spmem + (a)))
static void take(u32 to, u32 from, u32 n) { sp.mem = to & 0xFF8; sp.dram = from & 0xFFFFF8; sp_dma(0, n - 1); }
static void give(u32 from, u32 to, u32 n) { sp.mem = from & 0xFF8; sp.dram = to & 0xFFFFF8; sp_dma(1, n - 1); }
/* a number that goes up from sample to sample, as it is for the k-th: the upper half stops at the end, the lower one does not */
static s32 later(s32 x, s32 by, int k) {
	const s64 p = (s64)by * k; const u32 l = (u32)(p & 0xFFFF) + (x & 0xFFFF); return (s32)((u32)clamp(clamp((s32)(p >> 16)) + (x >> 16) + (int)(l >> 16)) << 16 | (l & 0xFFFF));
}
static inline s32 part_of(s32 a, s32 b) { return clamp((a * b + 0x4000) >> 15); }
static void samples_of(u32 list, u32 to) {          /* in two pieces: the voice goes on at the beginning */
	const u32 n = HALF(list + 8), m = HALF(list + 10); take(to, WORD(list), n ? n : 0x1000); if (m) take(to + n, WORD(list + 4), m);
}
static void unpack_all(int skip, int n, u32 from, u32 to) { Pack at = { from + (skip ? 24 : 8), from + (skip ? 4 : 0), to, skip != 0 }; unpack_do(0x220, n, &at); }
static int good_curve, early;                           /* early: the first edition of the program */
static void one_voice(const u32 out) {              /* out: where the last volumes go */
	const u32 v = 0x350; s32 vol[4][8], add[4]; int on[4], straight[4], any = 0;
	for (int k = 0; k < 4; k++) {                   /* the last one is counted in the upper half only, by a slip that the first edition does not have */
		const s32 x = (s32)WORD(v + k * 4), by = (s32)WORD(v + 16 + k * 4); const u32 mask = k == 3 && !early ? 0xFFFF0000 : ~0u; add[k] = (s32)(((u32)by << 3) & mask); on[k] = add[k] != 0;
		for (int i = 0; i < 8; i++) { const s32 y = vol[k][i ^ 1] = (s32)((u32)later(x, by, i) & mask); on[k] |= y >> 16 != 0; if (y >> 16 != vol[k][1] >> 16) on[k] |= 2; }
		if (add[k]) on[k] |= 2;
		straight[k] = add[k] < 64 << 16 && add[k] > -(64 << 16); for (int i = 1; i < 8; i++) { const s32 e = vol[k][i ^ 1] - vol[k][1] - (add[k] >> 3) * i; if (e >= 65536 || e <= -65536) straight[k] = 0; }
		any |= on[k];
	}
	if (!any) { if (out + 8 <= rdram_size) RAM32(out) = RAM32(out + 4) = 0; return; }      /* nobody hears it */
	const int n = BYTE(v + 0x3C), m = BYTE(v + 0x3D); int skip = BYTE(v + 0x3E); u32 at;
	if (n) {
		take(0x220, WORD(v + 0x40), 256); at = (0xAF0 - (n << 6)) & 0xFFFF; samples_of(v + 0x24, 0xAF0); unpack_all(skip >> 5, n, 0xAF0, at);
		if (m) { samples_of(v + 0x30, 0xAF0); unpack_all(BYTE(v + 0x3F) >> 5, m, 0xAF0, 0x6F0); }
		skip &= 31;
	} else { at = (0xAF0 - (((HALF(v + 0x40) + skip + 3) & ~3) << 1)) & 0xFFFF; samples_of(v + 0x24, at); if (HALF(v + 0x42)) samples_of(v + 0x30, 0x6F0); }
	const u32 pitch = (u32)HALF(v + 0x22) << 4, step = pitch << 3, base = at >> 1, place = (u32)(HALF(v + 0x4E) + skip + base) << 16 | HALF(v + 0x20);
	const s32 limit = (s16)(HALF(v + 0x48) + base); const u32 r = HALF(v + 0x4A); const s32 again = (s16)(r & 0x8000 ? (r & 0x7FFF) + 0x378 : r + base);
	u32 pos[8], high = 0; for (int i = 0; i < 8; i++) { s32 p = later((s32)place, (s32)pitch, i); if (p >> 16 >= limit) p = (s32)((u32)clamp(clamp((p >> 16) - limit) + again) << 16 | (p & 0xFFFF)); pos[i] = (u32)p; high |= pos[i]; }
	int plain = limit > 0 && again >= 0 && limit <= 0x6000 && again <= 0x6000 && !(high & 0x80000000) && step >> 16 <= 0x100 && good_curve;
	for (int i = 0; i < 8; i++) if (pos[i] >> 16 > 0x6000) plain = 0;
	for (int k = 0; k < 4 && plain; k++) for (int i = 0; i < 8; i++) { const s64 z = vol[k][i] + (s64)add[k] * 24; if (z != (s32)z) plain = 0; }
	if (rsp_exact) plain = 0;
	s32 last; s16 end[4];
	for (int k = 0; k < 4; k++) end[k] = (s16)((u32)(vol[k][6] + (s64)add[k] * 23) >> 16);
	if (plain) {
		static const u32 to[4] = { 0x3F0, 0x570, 0xCC0, 0xE50 }; const s16 *o = voice_do(24, SAMPLES(0x20), pos, step, limit, again - limit, to, vol, add, on, straight); last = o[23 * 8 + 6];
	} else {                                        /* at the end of the numbers: as it is written there */
		static const u32 to[4] = { 0x3F0, 0x570, 0xCC0, 0xE50 }; last = 0;
		for (int n = 0; n < 24; n++) for (int i = 0; i < 8; i++) {
			const u32 p = pos[i], a = p >> 15 & 0xFFFE; const s16 *c = SAMPLES(0x20 + (p >> 10 & 63) * 8); last = clamp(clamp(part_of(S16(a), c[1]) + part_of(S16(a + 2), c[0])) + clamp(part_of(S16(a + 4), c[3]) + part_of(S16(a + 6), c[2])));
			for (int k = 0; k < 4; k++) { s16 *d = SAMPLES(to[k] + n * 16) + (i ^ 1); s32 *x = &vol[k][i ^ 1]; end[k] = *x >> 16; *d = clamp(*d + ((last * (*x >> 16) + 0x4000) >> 15)); *x = k == 3 && !early ? *x + add[k] : later(*x, add[k], 1); }
			s32 q = later((s32)p, (s32)step, 1); if (q >> 16 >= limit) q = (s32)((u32)clamp(clamp((q >> 16) - limit) + again) << 16 | (q & 0xFFFF)); pos[i] = (u32)q;
		}
	}
	if (out + 8 <= rdram_size) { RAM32(out) = (u32)part_of(last, end[0]) << 16 | (part_of(last, end[1]) & 0xFFFF); RAM32(out + 4) = (u32)part_of(last, end[2]) << 16 | (part_of(last, end[3]) & 0xFFFF); }
}
/* the echo: some earlier places of a ring in the memory added up; the fourth sum and a filter of this are written there again */
static void echo(u32 at) {
	take(0x6F0, at, 72); const u32 ring = WORD(0x6F0); const s32 size = (s32)WORD(0x6F4), here = HALF(0x342) * 192; int taps = HALF(0x6F8), any = 0; static s16 sum_[4 + 192] __attribute__((aligned(8))); s16 *const sum = sum_ + 4;
	memset(sum_, 0, sizeof sum_);
	for (int t = 0; t < (taps ? taps : 0x10000) && t < 64; t++) {
		s32 from = here - (s32)WORD(0x6FC + t * 4); if (from < 0) from += size; const s32 over = from + 192 - size; u32 n = 384; const s32 gain = (s16)HALF(0x71C + t * 2);
		if (over > 0) { const u32 first = (u32)(size - from) << 1; take(0x8C0 + first, ring, (u32)over << 1); n = first; }
		take(0x8C0, ring + ((u32)from << 1), n ? n : 0x1000); if (!gain) continue;
		const s16 *s = SAMPLES(0x8C0); for (int i = 0; i < 192; i++) { const s32 x = s[i]; if (x) sum[i] = fit(sum[i] + ((x * gain + 0x4000) >> 15)), any = 1; }
	}
	s32 c[4]; int filter = 0; const s32 gain = (s16)HALF(0x6FA); for (int i = 0; i < 4; i++) { c[i] = part_of((s16)HALF(0x730 + i * 2), gain); if (c[i]) filter = 1; }
	for (int i = 0; i < 4; i++) { sum[(i - 4) ^ 1] = S16(0xE40 + i * 2); if (sum[(i - 4) ^ 1]) filter |= 2; } for (int i = 0; i < 4; i++) S16(0xE40 + i * 2) = sum[(188 + i) ^ 1];
	s16 *const e = SAMPLES(0xE50);
	if (filter & 1 && (any || filter & 2)) for (int i = 0; i < 192; i++) e[i ^ 1] = fit(e[i ^ 1] + clamp(clamp(part_of(sum[(i - 3) ^ 1], c[0]) + part_of(sum[(i - 2) ^ 1], c[1])) + clamp(part_of(sum[(i - 1) ^ 1], c[2]) + part_of(sum[i ^ 1], c[3]))));
	give(0xE50, ring + (u32)(here << 1), 384);
	if (any) { s16 *l = SAMPLES(0x3F0), *r = SAMPLES(0x570); for (int i = 0; i < 192; i++) { const s32 x = sum[i]; l[i] = fit(l[i] + x); r[i] = fit(r[i] + x); } }
}
static s32 whole(int k) { const s32 x = (s32)((u32)HALF(0xCB0 + k * 2) << 16 | HALF(0xCB8 + k * 2)); return clamp(x); }
static void flat(u32 at, s32 x) { const u32 w = (u32)x << 16 | (x & 0xFFFF); u32 *d = &WORD(at); for (int i = 96; i; i--) *d++ = w; }
int rsp_music(u32 list, int parts, u32 text, u32 data) {       /* 0: it is another program */
	static u32 seen, good; if (rsp_known_off || text + 3956 > rdram_size || data + 0x228 > rdram_size || RAM32(text) != 0x40065800) return 0;
	const int first = RAM32(text + 0x588) == 0x4b271094 ? 973 : RAM32(text + 0x590) == 0x4b271094 ? 975 : 0;      /* how long the first edition is: there are two */ if (!first && RAM32(text + 0x3EC) != 0x4b271094) return 0;
	if (seen != text || !good) { u32 sum = 0; for (int i = 0; i < (first ? first : 989); i++) sum = (sum << 5 | sum >> 27) * 3 + RAM32(text + i * 4); seen = text; good = sum == (first == 975 ? 0x66106c2eu : first ? 0x92dc81a9u : 0x364cc3c9u); }
	if (!good || RAM32(data + 16) != 1 || RAM32(data + 20) != 0x20003 || RAM32(data + 24) != 0x40005 || RAM32(data + 28) != 0x60007) return 0;
	early = first != 0; take(0x20, data + (first ? 0x28 : 0x20), 0x200); good_curve = curve_ok((const u32 *)SAMPLES(0x20)); u32 part = list; take(0x340, part, 16); take(0xCB0, WORD(0x348) + 256, 0x198);
	for (;;) {
		/* the four volumes: 32 numbers for each may be added, and they go down all the time */
		take(0x6F0, WORD(0x348), 256); const u32 which = WORD(0x344);
		for (int k = 0; k < 4; k++) {
			s32 x = (s32)((u32)HALF(0xCB0 + k * 2) << 16 | HALF(0xCB8 + k * 2)); for (int i = 0; i < 32; i++) if (which >> i & 1) x += (s16)HALF(0x6F0 + i * 8 + k * 2);
			x = (s32)((s64)x * 0xF850 >> 16); HALF(0xCB0 + k * 2) = (u32)x >> 16; HALF(0xCB8 + k * 2) = x;
		}
		flat(0xE50, whole(3));
		{ const s32 v = whole(2); s16 *c = SAMPLES(0xCC0), *l = SAMPLES(0x3F0), *r = SAMPLES(0x570); const u32 *w = (const u32 *)c; u32 all = 0; for (int i = 0; i < 96; i++) all |= w[i];
		  if (all) for (int i = 0; i < 192; i++) { const s32 x = c[i]; l[i] = fit(v + x); r[i] = fit(-v - x); c[i] = 0; } else flat(0x3F0, v), flat(0x570, fit(-v)); }
		u32 voice = part + 16; take(0x350, voice, 80);
		if (HALF(0x350 + 0x2C)) for (int n = 0; n < 256; n++) { one_voice(((WORD(0x348) & 0xFFFFF8) + n * 8) & 0xFFFFFF); if (WORD(0x350 + 0x44)) break; voice += 80; take(0x350, voice, 80); }
		const u32 to = WORD(0x350 + 0x44); if (WORD(0x34C)) echo(WORD(0x34C));
		{ const s32 a = whole(0), b = whole(1); const u32 *l = &WORD(0x3F0), *r = &WORD(0x570); u32 *o = &WORD(0x6F0);
		  if (!(a | b)) for (int i = 96; i; i--) { const u32 x = *l++, y = *r++; *o++ = (x & 0xFFFF0000) | y >> 16; *o++ = x << 16 | (y & 0xFFFF); }
		  else for (int i = 96; i; i--) { const s32 x = (s32)*l++, y = (s32)*r++; *o++ = (u32)fit((x >> 16) + a) << 16 | (fit((y >> 16) + b) & 0xFFFF); *o++ = (u32)fit((s16)x + a) << 16 | (fit((s16)y + b) & 0xFFFF); } }
		give(0x6F0, to, 0x300); part += 0xA10; if (--parts == 0) break;
		take(0x340, part, 16);
	}
	give(0xCB0, WORD(0x348) + 256, 0x198); return 1;
}
