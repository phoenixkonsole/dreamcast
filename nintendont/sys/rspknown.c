/* Loops in programs of the signal processor that take most of the time of these programs, done natively.
 *
 * The program itself is not replaced: when it comes to such a loop all rounds but the last are done here, exactly, and
 * the last one goes the usual way. So everything the loop leaves behind is right without being known here.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "rsp.h"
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
static void voice_a(void) { voice(0); }
static void voice_b(void) { voice(1); }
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

/* ---- One of these programs from beginning to end: as good as every instruction of it was for a loop above or stood between
 * two of them. A task has some parts of 192 samples, each with voices in a row. The memory is used as the program does it:
 * 0x20 the curve (the first edition has all of this 0xF0 earlier, and the books behind it), 0x220 the books of a voice, 0x340 the part, 0x350 the voice, 0x3F0 left, 0x570 right, 0x6F0 the second
 * samples of a voice and what else is needed for a moment, up to 0xAF0 its samples, 0xCB0 what stays from task to task: four
 * volumes, 0xCC0 the third sum, 0xE40 the end of the echo; 0xE50 the fourth sum */
#define HALF(a) (((u16 *)spmem)[((a) & 0xFFE) >> 1 ^ 1])
#define BYTE(a) U8(a)
#define WORD(a) spmem[((a) & 0xFFC) >> 2]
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
