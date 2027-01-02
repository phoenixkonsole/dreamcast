/* Loops that many programs have in common, because they come from the libraries of the PS2, as finished code for the SH-4.
 *
 * The recompiler looks up each loop here when it translates it. A loop is known by its length and a sum of its instructions, so what runs
 * here is what the program would have done itself. All rounds but the last one are done here. That one the program does, and with it all
 * registers have what they should. What a round leaves for the next one is kept in the registers, too.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <stddef.h>
#include "ps2.h"
typedef struct Loop { u32 first, n, sum; int (*f)(const struct Loop *); u8 how, step, to, from_sa; } Loop;      /* from_sa 1: cpu.sa has where the line begins; 2: t4 has the 1 that is in t8 elsewhere */
#define MOST 256                                    /* rounds at once: somebody may wait for the time */
#define ALL(r, v) (cpu.lo[r] == (v) && cpu.hi[r] == (v) && cpu.up[r][0] == (v) && cpu.up[r][1] == (v))
static inline u32 *even16(u32 a) { return (u32 *)at(a & ~15u); }
static int there(u32 a, s32 step, int n, u32 size) {        /* all of it is memory */
	const u32 b = a + (u32)(step * n), lo = a < b ? a : b, hi = (a < b ? b : a) + size; return lo >= 0x10000 && hi > lo && hi - lo < 0x100000 && at(lo) && at(hi) && at(hi) - at(lo) == (ptrdiff_t)(hi - lo);
}
static inline u32 lanes(u32 lo, u32 hi) { return (lo & 0xFFFF) | hi << 16; }

/* ---- films: the differences of a macroblock, added to what was there before, as bytes */
static inline u32 clip_(s32 v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static inline u32 clip2(u32 x) { return likely(!(x & 0xFF00FF00)) ? x : clip_((s16)x) | clip_((s32)x >> 16) << 16; }
static inline u32 bytes4(u32 a, u32 b) { a |= a >> 8; b |= b >> 8; return (a & 0xFFFF) | b << 16; }
static inline u32 add2(u32 a, u32 b) { return ((a & 0x7FFF7FFF) + (b & 0x7FFF7FFF)) ^ ((a ^ b) & 0x80008000); }
static int f_clip(const Loop *l) {
	const int add = l->how; s32 n = (s32)cpu.lo[t4] - 1; if (n > MOST) n = MOST; if (n <= 0 || !ALL(t3, 0x00FF00FF)) return 0;
	if (!there(cpu.lo[a1], 32, n, 32) || !there(cpu.lo[a0], 16, n, 16) || (add && !there(cpu.lo[a2], 32, n, 32))) return 0;
	const u32 *s = even16(cpu.lo[a1]), *t = add ? even16(cpu.lo[a2]) : NULL; u32 *o = even16(cpu.lo[a0]);
	for (int i = 0; i < n; i++, s += 8, o += 4) {
		u32 w[8];
		if (add) { for (int k = 0; k < 8; k++) w[k] = clip2(add2(s[k], t[k])); t += 8; } else for (int k = 0; k < 8; k++) w[k] = clip2(s[k]);
		for (int k = 0; k < 4; k++) o[k] = bytes4(w[k * 2], w[k * 2 + 1]);
	}
	set32(t4, cpu.lo[t4] - n); set32(a0, cpu.lo[a0] + n * 16); set32(a1, cpu.lo[a1] + n * 32); if (add) set32(a2, cpu.lo[a2] + n * 32); return n;
}

/* ---- films: what has moved. Bytes of the old picture, which may lie between its points, become 16 bits each. The line begins at any byte and goes on
 * in the macroblock beside it */
enum { WIDE = 1, V = 2, H = 4, ADD = 8, AHEAD = 16, HALF = 32, DOUBLE = 64 };      /* AHEAD: goes to the next line before it reads; HALF: only the second address does */
static inline u32 mean(u32 a, u32 b) { return (a | b) - ((a ^ b) >> 1 & 0x7F7F7F7F); }      /* of four bytes, rounded up */
static inline u32 low2(u32 b) { return (b & 255) | (b & 0xFF00) << 8; }
static inline u32 high2(u32 b) { return (b >> 16 & 255) | b >> 24 << 16; }
static inline u32 mean_with(u32 v, u32 was) {       /* of 16 bits, rounded up unless the sum is below zero */
	if (likely(!(was & 0xFF00FF00))) return (v + was + 0x00010001) >> 1 & 0x00FF00FF;
	u32 r = 0; for (int i = 0; i < 32; i += 16) { const s32 x = (s16)((v >> i) + (was >> i)); r |= ((u32)(x + (x > 0)) >> 1 & 0x7FFF) << i; } return r;
}
static int f_move(const Loop *l) {
	const int how = l->how, words = how & WIDE ? 4 : 2; s32 n = (s32)cpu.lo[a3] - 1; if (n > MOST) n = MOST; if (n <= 0) return 0;
	const s32 step = cpu.lo[l->step], far = how & DOUBLE ? step * 2 : (s32)cpu.lo[l->to]; const u32 sa = l->from_sa == 1 ? cpu.sa & 15 : cpu.lo[t5] & 15;
	if (step & 15 || far & 15 || (how & H && (cpu.lo[l->from_sa == 2 ? t4 : t8] & 15) != 1) || (how & (V | H) && !ALL(t9, (how & (V | H)) == (V | H) ? 0x00020002u : 0x00010001u))) return 0;
	u32 p = cpu.lo[a1], q = cpu.lo[a2], o = cpu.lo[t6], was[8];
	if (!(how & WIDE) && (p | q) & 7) return 0;
	if (how & AHEAD) { q += step; if (!(how & HALF)) p += step; }
	if (!there(p, step, n, 16) || !there(q, step, n, 16) || !there(o, far, n, 32)) return 0;
	const int rows = how & V;
	if (rows) {                                     /* the line before, from the registers */
		const int r = how & WIDE ? t0 : t7; for (int k = 0; k < words / 2; k++) { was[k * 4] = cpu.lo[r + k]; was[k * 4 + 1] = cpu.hi[r + k]; was[k * 4 + 2] = cpu.up[r + k][0]; was[k * 4 + 3] = cpu.up[r + k][1]; }
		for (int k = 0; k < words * 2; k++) if (was[k] & (how & H ? 0xFE00FE00 : 0xFF00FF00)) return 0;
	}
	const u32 mask = how & WIDE ? 15 : 7, mid = (sa & 3) * 8; const int at_ = sa >> 2;
	const u8 *P = at(p & ~mask), *Q = at(q & ~mask); u8 *O = at(o & ~15u);
	for (int i = 0; i < n; i++, P += step, Q += step, O += far) {
		u32 w[14], b[5]; const u32 *s = (const u32 *)P, *t = (const u32 *)Q; u32 *d = (u32 *)O;
		if (words == 4) { w[0] = w[8] = s[0]; w[1] = w[9] = s[1]; w[2] = w[10] = s[2]; w[3] = w[11] = s[3]; w[4] = w[12] = t[0]; w[5] = t[1]; w[6] = t[2]; w[7] = t[3]; }
		else { w[0] = w[4] = s[0]; w[1] = w[5] = s[1]; w[2] = w[6] = t[0]; w[3] = w[7] = t[1]; }
		const u32 *x = w + at_; const int more = how & H ? words + 1 : words;
		if (mid) for (int k = 0; k < more; k++) b[k] = x[k] >> mid | x[k + 1] << (32 - mid); else for (int k = 0; k < more; k++) b[k] = x[k];
		for (int k = 0; k < words; k++) {
			u32 v = b[k], lo, hi;
			if (rows) {
				if (how & H) { const u32 y = v >> 8 | b[k + 1] << 24, l0 = low2(v) + low2(y), h0 = high2(v) + high2(y); lo = (l0 + was[k * 2] + 0x00020002) >> 2 & 0x00FF00FF; hi = (h0 + was[k * 2 + 1] + 0x00020002) >> 2 & 0x00FF00FF; was[k * 2] = l0; was[k * 2 + 1] = h0; }
				else { const u32 l0 = low2(v), h0 = high2(v); lo = (l0 + was[k * 2] + 0x00010001) >> 1 & 0x00FF00FF; hi = (h0 + was[k * 2 + 1] + 0x00010001) >> 1 & 0x00FF00FF; was[k * 2] = l0; was[k * 2 + 1] = h0; }
			} else { if (how & H) v = mean(v, v >> 8 | b[k + 1] << 24); lo = low2(v); hi = high2(v); }
			if (how & ADD) { lo = mean_with(lo, d[k * 2]); hi = mean_with(hi, d[k * 2 + 1]); }
			d[k * 2] = lo; d[k * 2 + 1] = hi;
		}
	}
	if (rows) { const int r = how & WIDE ? t0 : t7; for (int k = 0; k < words / 2; k++) { cpu.lo[r + k] = was[k * 4]; cpu.hi[r + k] = was[k * 4 + 1]; cpu.up[r + k][0] = was[k * 4 + 2]; cpu.up[r + k][1] = was[k * 4 + 3]; } }
	set32(a3, cpu.lo[a3] - n); set32(a1, cpu.lo[a1] + step * n); set32(a2, cpu.lo[a2] + step * n); set32(t6, cpu.lo[t6] + far * n); return n;
}

/* ---- sound: 32 bits become 16, in the mixer of Electronic Arts */
static int f_sound(const Loop *l) {
	(void)l; s32 n = ((s32)cpu.lo[a0] - 1) >> 4; if (n > MOST) n = MOST; if (n <= 0 || !ALL(t0, 0xFFFF8000u) || !ALL(t1, 0x7FFFu) || !there(cpu.lo[a1], 64, n, 64) || !there(cpu.lo[a2], 32, n, 32)) return 0;
	const s32 *s = (const s32 *)even16(cpu.lo[a1]); u32 *o = even16(cpu.lo[a2]);
	for (int i = 0; i < n; i++, s += 16, o += 8) {
		u32 w[8]; for (int k = 0; k < 8; k++) { s32 a = s[k * 2] >> 7, b = s[k * 2 + 1] >> 7; if (unlikely(a != (s16)a)) a = a < 0 ? -32768 : 32767; if (unlikely(b != (s16)b)) b = b < 0 ? -32768 : 32767; w[k] = lanes(a, b); }
		for (int k = 0; k < 8; k++) o[k] = w[k];
	}
	set32(a0, cpu.lo[a0] - n * 16); set32(a1, cpu.lo[a1] + n * 64); set32(a2, cpu.lo[a2] + n * 32); return n;
}

/* ---- what was packed for the disc: bits, the lowest first, say whether a byte follows or a piece of what is there already. A game of Namco has it
 * twice, in front and for the time that is left, so the registers differ. Until the last of it all is done here */
typedef struct Pack { u32 sum; u8 out, left, param, bits, count, words, in, base, from; } Pack;
#define PACK 30                                     /* instructions of the loop, and of the function that gets the bits */
#define BITS 20
static u64 bits_; static u32 count_, words_; static const u32 *in_;
static inline u32 some(u32 n) {
	if (likely(n <= count_)) { const u32 v = (u32)bits_ & ((1u << n) - 1); bits_ >>= n; count_ -= n; return v; }
	const u32 more = n - count_, v = (u32)bits_ << more; bits_ = in_[0] | (u64)in_[1] << 32; in_ += 2; words_--; count_ = 64 - more; const u32 w = (u32)bits_ & ((1u << more) - 1); bits_ >>= more; return v | w;
}
static void unpack(const Pack *p) {
	u32 out = cpu.lo[p->out]; s32 left = cpu.lo[p->left]; const u32 first = out, base = cpu.lo[p->base], near = cpu.lo[p->param] & 255, more = cpu.lo[p->param] >> 8; words_ = cpu.lo[p->words]; count_ = cpu.lo[p->count];
	const u32 in = cpu.lo[p->in]; if (!cpu.wide || left <= 0 || left > (s32)RAM_SIZE || words_ < 4 || words_ > RAM_SIZE / 8 || count_ > 64 || !near || !more || near > 20 || more > 20 || in & 7 || base < 0x10000 || out < base || out + left > RAM_SIZE || in < 0x10000 || in + words_ * 8 > RAM_SIZE) return;
	bits_ = cpu.lo[p->bits] | (u64)cpu.hi[p->bits] << 32; in_ = (const u32 *)at(in); u8 *o = at(out); const u32 *from = in_;
	u32 last = 0, last_out = 0;
	while (words_ >= 4 && cpu.left > 0) {
		const u64 b = bits_; const u32 c = count_, w = words_; const u32 *const i = in_;
		if (some(1)) { if (left < 2) { bits_ = b; count_ = c; words_ = w; in_ = i; break; } *o++ = some(8); left--; cpu.left -= 24; continue; }
		const u32 back = some(near) + 1; s32 n = some(more) + 2; if (n >= left || back > out + (u32)(o - (u8 *)at(out)) - base) { bits_ = b; count_ = c; words_ = w; in_ = i; break; }
		left -= n; cpu.left -= 32 + n; const u8 *q = o - back; do *o++ = *q++; while (--n); last = back; last_out = o - (u8 *)at(first);
	}
	out += o - (u8 *)at(out); if (out == first) return; if (last) { set32(t7, last); set32(p->from, first + last_out - last); } set32(p->out, out); set32(p->left, left); set32(p->count, count_); set32(p->words, words_); set32(p->in, in + (u32)((const u8 *)in_ - (const u8 *)from)); cpu.lo[p->bits] = (u32)bits_; cpu.hi[p->bits] = bits_ >> 32;
}
static const Pack packs[] = { { 0x8BBE4314, t3, t5, t4, t8, t9, a1, a2, t2, a0 }, { 0x66A7C824, s4, s3, t0, s7, s6, s1, s5, t2, t4 } };
#define PACKS 100                                   /* their numbers begin behind this */
int native_unpack(u32 pc) {
	const u32 *p = (const u32 *)at(pc), *g; if (!p || *p >> 26 != 3 || !at(pc + PACK * 4) || p[2] != 0x10400007 || !(g = (const u32 *)at((*p & 0x3FFFFFF) << 2))) return 0; u32 h = 2166136261u;
	for (int k = 0; k < PACK + BITS; k++) { u32 x = k < PACK ? p[k] : g[k - PACK]; if (k < PACK && x >> 26 == 3) { if (x != *p) return 0; x = 3u << 26; } h = (h ^ x) * 16777619u; h ^= h >> 15; }
	for (u32 i = 0; i < sizeof packs / sizeof *packs; i++) if (packs[i].sum == h) return PACKS + 1 + i; return 0;
}

static const Loop loops[] = {
	{ 0x78A80000, 17, 0xC072CC83, f_clip, 1 }, { 0x78A80000, 12, 0x3687BB47, f_clip, 0 },
	{ 0x78A80000, 12, 0xBD094D4A, f_move, WIDE, t4, t3, 1 }, { 0xDCA80000, 11, 0xA9D1CC49, f_move, 0, t4, t3, 1 },
	{ 0x00B82821, 20, 0xDD4AA98B, f_move, WIDE | V | AHEAD, t8, t4, 1 }, { 0x00AC2821, 15, 0x470545BA, f_move, V | AHEAD, t4, t8, 1 },
	{ 0x78AA0000, 24, 0x3100F8E4, f_move, WIDE | H, t1, t0, 0 }, { 0xDCA80000, 18, 0x8C10DD67, f_move, H, v1, v0, 0 },
	{ 0x00AC2821, 29, 0xB51621CB, f_move, WIDE | H | V | AHEAD | DOUBLE, t4, 0, 0 }, { 0x00CC3021, 21, 0x2C7EAF5A, f_move, H | V | AHEAD | HALF | DOUBLE, t4, 0, 0 },
	{ 0x78AA0000, 24, 0x755ECC15, f_move, ADD | WIDE, t1, t0, 1 }, { 0xDCA80000, 17, 0xAE474603, f_move, ADD, v1, v0, 1 },
	{ 0x00AC2821, 32, 0xD3C99B84, f_move, ADD | WIDE | V | AHEAD, t4, t8, 1 }, { 0x00AC2821, 21, 0x240390FA, f_move, ADD | V | AHEAD, t4, t8, 1 },
	{ 0x78AA0000, 36, 0x355E6A42, f_move, ADD | WIDE | H, t1, t0, 0 }, { 0xDCA80000, 24, 0xEFC80256, f_move, ADD | H, v1, v0, 0 },
	{ 0x00B82821, 41, 0x579773A5, f_move, ADD | WIDE | H | V | AHEAD | DOUBLE, t8, 0, 2 }, { 0x00CC3021, 27, 0xDB07A17C, f_move, ADD | H | V | AHEAD | HALF | DOUBLE, t4, 0, 0 },
	{ 0x78AA0000, 25, 0xEBFEB1BF, f_sound, 0 },
};
#define LOOPS (int)(sizeof loops / sizeof *loops)
/* the loop that begins at pc: its number, from 1 on. 0: nobody knows it */
int native_loop(u32 pc) {
	const u32 *p = (const u32 *)at(pc); if (!p) return 0;
	for (int i = 0; i < LOOPS; i++) if (loops[i].first == *p) { u32 h = 2166136261u; if (!at(pc + loops[i].n * 4)) continue; for (u32 k = 0; k < loops[i].n; k++) { h = (h ^ p[k]) * 16777619u; h ^= h >> 15; } if (h == loops[i].sum) return i + 1; }
	return 0;
}
int native_length(int i) { return loops[i - 1].n; }
void native_run(u32 i) { if (i > PACKS) { unpack(&packs[i - PACKS - 1]); return; } const Loop *l = &loops[i - 1]; cpu.left -= l->f(l) * (s32)l->n; }
