/* Loops in programs of the signal processor that take most of the time of these programs, done natively.
 *
 * The program itself is not replaced: when it comes to such a loop all rounds but the last are done here, exactly, and
 * the last one goes the usual way. So everything the loop leaves behind is right without being known here.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "rsp.h"
int rsp_known_off;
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
	static s16 out[64 * 8] __attribute__((aligned(8)));
	for (int i = 0; i < 8; i++) {
		pos[i] = lane(pos[i], step, (u32)limit << 16, (u32)back << 16, n, out + (i ^ 1), curve);
	}
	for (int k = 0; k < 4; k++) {
		if (!on[k]) continue;
		const s16 *o = out; u32 to = r[where[k]] & 0xFF0;
		for (int left = n; left; ) {                /* it goes on at the beginning of the memory */
			int m = (0x1000 - to) >> 4; if (m > left) m = left; left -= m; s16 *d = (s16 *)((u8 *)spmem + to); to = 0;
			const s32 a = add[k], w = vol[k][1];
			if (!(on[k] & 2)) mix_flat(d, o, m * 2, w >> 16);
			else if (straight[k]) { mix_slope(d, o, m * 2, vol[k][1] + (a >> 4) + (a >> 5), a >> 1); for (int i = 0; i < 8; i++) vol[k][i] += a * m; }
			else for (int q = m; q; q--, o += 8, d += 8) for (int i = 0; i < 8; i++) { const s32 x = vol[k][i]; d[i] = fit(d[i] + ((o[i] * (x >> 16) + 0x4000) >> 15)); vol[k][i] = x + a; }
			if (!(on[k] & 2) || straight[k]) o += m * 8;
		}
	}
	for (int k = 0; k < 4; k++) { r[where[k]] += n * 16; for (int i = 0; i < 8; i++) { v[high[k]].s[i] = vol[k][i ^ 1] >> 16; v[low[k]].s[i] = other && !k ? rest[i] : vol[k][i ^ 1]; } }
	for (int i = 0; i < 8; i++) { u32 p = pos[i]; v[1].s[i] = p >> 16; v[2].s[i] = p; r[9 + i] = (p >> 16) * 2 & 0xFFFF; r[17 + i] = (((p & 0xFFFF) >> 10) * 8 + first) & 0xFFFF; }
}
static void voice_a(void) { voice(0); }
static void voice_b(void) { voice(1); }
/* ADPCM: 32 samples a round. The first two are stored as they are, the others as 4 bits each */
static void unpack(const u32 books) {
	u32 *const r = rsp.r; const int n = (s32)r[15] - 1; u32 from = r[10], start = r[11], to = r[12]; if (n < 1 || n > 64 || to & 15 || start & 1 || r[14] > 1) return;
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
		to += 64; from += 16; if (!(r[14] ^= 1)) { from += 8; start += 32; } start += 4;
	}
	r[10] = from; r[11] = start; r[12] = to; r[15] -= n;
}
static void unpack_a(void) { unpack(0xEE0); }
static void unpack_b(void) { unpack(0x220); }

static const struct { u32 first; int words; u32 sum; void (*fn)(void); } known[] = {
	{ 0x4b271094, 89, 0x1835c7f7, voice_a }, { 0x4a05296c, 146, 0xc565cba0, unpack_a },
	{ 0x4b271094, 89, 0x4e340609, voice_b }, { 0x4a05296c, 146, 0x6601c20c, unpack_b },
};
/* is there one at this place? */
void (*rsp_known(u32 pc))(void) {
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
