/* Translates the programs of the Saturn's vector processor, the DSP in the SCU, into code of the SH-4.
 *
 * It has 256 words of program and four banks of 64 numbers. A run starts where a jump goes to and ends at the next jump that is
 * always taken. Flags are only worked out where somebody reads them, the product only when it is fetched. Transfers happen at once,
 * as in dsp_interpret(), which does all of this one instruction after the other and is still there for what is not known here.
 *
 * While a program runs: r3 r4 A, r5 r6 P (low, high), r7 RX, r8 RY, r9 to r12 the places in the banks times 4, r13 instructions
 * left, r14 D. r0 to r2 are free: r1 r2 is the result of the ALU if it does not go to A.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later, like Yabause. */
#include <stddef.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <arch/cache.h>
#include "yabause.h"
#include "scu.h"
#include "vdp1.h"
#include "memory.h"
#include "dspjit.h"

extern scudspregs_struct *ScuDsp;
void dsp_enter(void *state, void *code, void *banks), dsp_leave(void), dsp_go(void), dsp_dma(void);
void dsp_dma01(scudspregs_struct *, u32), dsp_dma02(scudspregs_struct *, u32), dsp_dma03(scudspregs_struct *, u32), dsp_dma04(scudspregs_struct *, u32);
void dsp_dma05(scudspregs_struct *, u32), dsp_dma06(scudspregs_struct *, u32), dsp_dma07(scudspregs_struct *, u32), dsp_dma08(scudspregs_struct *, u32);

/* dspjit_asm.S knows the order. z: 0 for Z; s: negative for S; c: not 0 for C */
static struct { u32 pc; void **table; u32 z, s, c, lop, top, ra0, wa0, ended; s32 al, ah, pl, ph, rx, ry; u32 ct[4]; s32 count; } D;
enum { PC, TABLE, Z, S, C, LOP, TOP, RA0, WA0, ENDED };
enum { FZ = 1, FS = 2, FC = 4 };

#define SLOTS 6                                 /* Shining Force III changes between 5 all the time */
#define SIZE (20 << 10)
#define OPEN 96
typedef struct { u32 sum; int used, bad; u8 wants[257], simple[256]; u16 *code, *o; void *table[256]; struct { u16 *at; int to; } open[OPEN]; int nopen; } Program;     /* open: jumps to what was not translated yet */
static Program *programs, *now;
static int debt, clock_;
int dsp_dirty = 1;

static u16 *o, *end; static int failed;
static struct { u16 *at; u32 v; } pool[80]; static int npool;
#define E(x) (*o++ = (u16)(x))
#define OP(op, n, m) E((op) | (n) << 8 | (m) << 4)
#define MOV(m, n) OP(0x6003, n, m)
#define MOVI(v, n) E(0xE000 | (n) << 8 | ((v) & 255))
#define GET(what, n) OP(0x5000 | (what), n, 14)
#define PUT(m, what) OP(0x1000 | (what), 14, m)
#define BT 0x8900
#define BF 0x8B00
static void number(u32 v, int n) {
	if ((s32)v >= -128 && (s32)v < 128) { MOVI(v, n); return; }
	pool[npool].at = o; pool[npool++].v = v; E(0xD000 | n << 8);
}
static int r0_bank = -1; static u16 *r0_seen;      /* r0 still holds the address of this bank, when nothing since then has written to it */
static void put_pool(int over) {
	if (!npool) return;
	r0_bank = -1;
	u16 *jump = o; if (over) { E(0xA000); E(9); }
	if ((u32)o & 2) E(9);
	u32 *start = (u32 *)o, *last = start;
	for (int i = 0; i < npool; i++) {
		u32 *p = start; while (p < last && *p != pool[i].v) p++;
		if (p == last) *last++ = pool[i].v;
		*pool[i].at |= ((u32)p - (((u32)pool[i].at + 4) & ~3)) >> 2;
	}
	o = (u16 *)last; npool = 0;
	if (over) *jump |= (o - jump - 2) & 0xFFF;
}
static void land(u16 *at) { r0_bank = -1; *at |= (o - at - 2) & 255; }

enum { OPS, NOTHING, LOAD, DMA, JUMP, LOOP, STOP };
static int kind(u32 in) {
	if (in >> 30 == 0) return OPS;
	if (in >> 30 == 1) return NOTHING;
	if (in >> 30 == 2) return (in >> 26 & 15) == 12 ? JUMP : LOAD;
	return in >> 28 == 12 ? DMA : in >> 28 == 13 ? JUMP : in >> 28 == 14 ? LOOP : STOP;
}
static int loads(u32 in) { return in >> 28 == 12 && (in & 0x1400) == 0x400; }      /* from the memory into the program itself */
static int condition(u32 in) {                /* 0: always, -1: never, 1 to 4, 8: which flags, 32: they have to be set */
	int c;
	if (in >> 30 == 2) { if (!(in >> 25 & 1)) return 0; c = in >> 19 & 0x3F; if (!c) return -1; }
	else { c = in >> 19 & 0x7F; if (!c) return 0; if (!(c & 0x40)) return -1; c &= 0x3F; }
	const int k = c & 0x1F; if (k != 1 && k != 2 && k != 3 && k != 4 && k != 8) return -1;
	return k == 8 ? c & 32 ? -1 : 0 : c;     /* T0: a transfer is always over */
}
static int reads(u32 in) { const int k = kind(in), c = k == LOAD || k == JUMP ? condition(in) : 0; return c > 0 ? c & 7 : 0; }
static int sets_flags(u32 in) { const int a = in >> 26; return in >> 30 == 0 && a && a != 7 && !(a > 11 && a < 15); }
static int sets_top(u32 in) { return kind(in) == OPS && in >> 12 & 1 && (in >> 8 & 15) == 11; }
/* What somebody still reads, for each instruction: the flags, and the upper halves of A and P. Only AD2 and a move of ALH look at
 * these, most programs work with 32 bits. before(): what is wanted in front of an instruction when out is wanted behind it */
enum { AH = 8, PH = 16, EVERYTHING = 31 };
static int wide(u32 in, int out) { return (out & (FZ | FS)) || (in >> 12 & 3) == 3 && (in & 15) == 10 || ((in >> 17 & 3) == 2 && out & AH); }      /* does AD2 need more than the lower halves? */
static int before(u32 in, int out) {
	const int k = kind(in); int need = reads(in);
	if (k == OPS) {
		const int a = in >> 26, x = in >> 23 & 3, y = in >> 17 & 3, bus = in >> 12 & 3;
		if (a == 6 && (wide(in, out) || out & FC)) need |= AH | PH;
		if (a != 6 && bus == 3 && (in & 15) == 10) need |= AH;
		if (sets_flags(in)) out &= ~7;
		if (y & 1 || (a == 6 && y == 2)) out &= ~AH;
		if (x & 2 || (bus & 1 && (in >> 8 & 15) == 5)) out &= ~PH;
	} else if (k == LOAD && (in >> 26 & 15) == 5 && !condition(in)) out &= ~PH;
	return out | need;
}
static void find_wanted(u8 *f) {
	u8 top[256]; int all = 0, more = 1;            /* where TOP may be */
	memset(top, 0, sizeof top); memset(f, 0, 257); top[ScuDsp->TOP] = 1;
	for (int i = 0; i < 256; i++) {
		const u32 in = ScuDsp->ProgramRam[i];
		if (sets_top(in)) { if (in >> 13 & 1) all = EVERYTHING; else top[in & 255] = 1; }
		if (kind(in) == JUMP && in >> 30 == 2) top[i + 1 & 255] = 1;
	}
	while (more) {
		int loop = all; more = 0;
		for (int i = 0; i < 256; i++) if (top[i]) loop |= f[i];
		f[256] = loop;
		for (int i = 255; i >= 0; i--) {
			const u32 in = ScuDsp->ProgramRam[i], next = ScuDsp->ProgramRam[i + 1 & 255]; const int k = kind(in);
			int w = f[i + 1 & 255];
			if (k == STOP || loads(in) || ((k == JUMP || k == LOOP) && (kind(next) >= JUMP || loads(next)))) w = EVERYTHING;
			/* the instruction behind a jump is one with the jump */
			else if (k == JUMP) { if (condition(in) >= 0) w |= before(next, f[in & 255]); w |= reads(in); }
			else if (k == LOOP) w |= before(next, in & 0x8000000 ? f[i] : loop);
			else w = before(in, w);
			if (w != f[i]) { f[i] = w; more = 1; }
		}
	}
}
/* Most programs say where in a bank they go on, with a number (MOV #$21,CT1). From there on the place is known while it is translated, at[n],
 * and a look at it is one mov.l @(disp,gbr): GBR points to the banks. r9 + n only gets it when somebody needs it: dirty, to_places() */
static struct { s8 at[4]; u8 dirty, zero; } K;      /* zero: A is 0, but r3 (1) and r4 (2) are still to be told */
static void forget(void) { for (int i = 0; i < 4; i++) K.at[i] = -1; K.dirty = K.zero = 0; }
static void real_zero(void) { if (K.zero) MOVI(0, 3); if (K.zero & 2) MOVI(0, 4); K.zero = 0; }
static void to_places(void) {
	real_zero();
	for (int n = 0; n < 4; n++) if (K.dirty >> n & 1) { MOVI(K.at[n] * 4, 9 + n); if (K.at[n] > 31) OP(0x600C, 9 + n, 9 + n); }
	K.dirty = 0;
}
static void step(int n) {                     /* add #4; extu.b: it goes round at 64 */
	if (K.at[n] >= 0) { K.at[n] = (K.at[n] + 1) & 63; K.dirty |= 1 << n; return; }
	OP(0x7004, 9 + n, 0); OP(0x600C, 9 + n, 9 + n);
}
static int leaves_r0(u32 i) {                 /* of what is written here, and in doubt not */
	const int n = i >> 8 & 15;
	switch (i >> 12) {
	case 1: return 1;
	case 0: return n || i == 8;
	case 4: return n && (i & 0xDF) != 0x0B;
	case 2: case 3: case 5: case 6: case 7: case 13: case 14: return n != 0;
	}
	return 0;
}
static void bank(int n) {
	if (r0_bank == n) { while (r0_seen < o && leaves_r0(*r0_seen)) r0_seen++; if (r0_seen == o) return; }
	number((u32)ScuDsp->MD[n], 0); r0_bank = n; r0_seen = o;
}
static void fetch(int n, int r) {
	if (K.at[n] >= 0) { E(0xC600 | n << 6 | K.at[n]); if (r) MOV(0, r); return; }
	bank(n); OP(0x000E, r, 9 + n);
}
static void sign(int from, int to) { MOV(from, 0); E(0x4000); OP(0x300A, to, to); }     /* shll r0; subc */
static void place(int n, int r) { K.at[n] = -1; K.dirty &= ~(1 << n); if (r) MOV(r, 0); E(0xC93F); E(0x4008); MOV(0, 9 + n); }
static int summed;                            /* A has the sum of AD2 already */
static int wanted;                            /* behind the instruction that is translated */
static int way(int d) { return d == 4 ? 7 : d == 5 ? 5 : d < 4 && K.at[d] < 0 ? 1 : 0; }      /* in which register to_bus() likes it best */
static void to_bus(int d, int r) {            /* writed1busdest() */
	switch (d) {
	case 0: case 1: case 2: case 3: if (K.at[d] >= 0) { if (r) MOV(r, 0); E(0xC200 | d << 6 | K.at[d]); } else { bank(d); OP(0x0006, 9 + d, r); } step(d); break;
	case 4: if (r != 7) MOV(r, 7); break;
	case 5: if (r != 5) MOV(r, 5); if (wanted & PH) sign(5, 6); break;
	case 6: PUT(r, RA0); break;
	case 7: PUT(r, WA0); break;
	case 10: OP(0x600D, 0, r); PUT(0, LOP); break;
	case 11: OP(0x600C, 0, r); PUT(0, TOP); break;
	case 12: case 13: case 14: case 15: place(d - 12, r); break;
	}
}
static void operation(u32 in, int want) {
	const int a = in >> 26, x = in >> 23 & 7, y = in >> 17 & 7, bus = in >> 12 & 3, from = bus == 3 ? in & 15 : 0;
	const int keep = (y & 3) == 2, l = keep ? 3 : 1, h = keep ? 4 : 2, high = keep || from == 10, low = high || from == 9;
	int inc = 0; wanted = want;
	if (a == 7 || (a > 11 && a < 15)) { if (low) failed = 1; want = 0; }      /* the result of an earlier one */
	else {
		const int more = wide(in, want);
		want = a ? want & 7 : 0;
		if ((x & 3) == 2) OP(0x300D, 7, 8);
		if (a == 6 && summed) ;
		else if (a == 6) {
			if (want & FC) { real_zero(); E(8); MOV(3, 0); OP(0x300E, 0, 5); OP(0x600D, 0, 4); OP(0x600D, 2, 6); OP(0x300E, 0, 2); E(0x4029); PUT(0, C); }
			if (K.zero && (low || want & (FZ | FS))) {      /* 0 and P */
				MOV(5, l); if (more) MOV(6, h);
				if (keep) K.zero = 0;
				if (want & (FZ | FS)) { MOV(h, 0); E(0x4028); if (want & FS) PUT(0, S); if (want & FZ) { OP(0x200B, 0, l); PUT(0, Z); } }
			} else if (low || want & (FZ | FS)) {
				if (!keep) { MOV(3, 1); if (more) MOV(4, 2); }
				if (!more) OP(0x300C, l, 5); else { E(8); OP(0x300E, l, 5); OP(0x300E, h, 6); }
				if (want & (FZ | FS)) { MOV(h, 0); E(0x4028); if (want & FS) PUT(0, S); if (want & FZ) { OP(0x200B, 0, l); PUT(0, Z); } }
			}
		} else if (K.zero && a == 3 && !(high && !keep)) {      /* 0 or P */
			if (low || want) {
				if (keep && K.zero & 2) MOVI(0, 4);
				if (keep) K.zero = 0;
				MOV(5, l); if (want & FC) { MOVI(0, 0); PUT(0, C); } if (want & FZ) PUT(l, Z); if (want & FS) PUT(l, S);
			}
		} else if (low || want) {
			real_zero(); if (high && !keep) MOV(4, h);          /* the upper 16 bits stay as they are */
			if (!keep) MOV(3, 1);
			switch (a) {
			case 1: OP(0x2009, l, 5); if (want & FC) MOVI(0, 0); break;
			case 2: OP(0x200B, l, 5); if (want & FC) MOVI(0, 0); break;
			case 3: OP(0x200A, l, 5); if (want & FC) MOVI(0, 0); break;
			case 4: if (want & FC) { E(8); OP(0x300E, l, 5); E(0x0029); } else OP(0x300C, l, 5); break;
			case 5: if (want & FC) { E(8); OP(0x300A, l, 5); E(0x0029); } else OP(0x3008, l, 5); break;
			case 8: OP(0x4021, l, 0); if (want & FC) E(0x0029); break;
			case 9: OP(0x4005, l, 0); if (want & FC) E(0x0029); break;
			case 10: OP(0x4000, l, 0); if (want & FC) E(0x0029); break;
			case 11: OP(0x4004, l, 0); if (want & FC) E(0x0029); break;
			case 15: MOV(l, 0); E(0x4029); E(0x4019); OP(0x4018, l, 0); OP(0x200B, l, 0); if (want & FC) E(0xC901); break;
			}
			if (want & FC) PUT(0, C);
			if (want & FZ) PUT(l, Z);
			if (want & FS) PUT(l, S);
		}
	}
	if (a == 7 || (a > 11 && a < 15)) if ((x & 3) == 2) OP(0x300D, 7, 8);
	const int s = in >> 20 & 7, t = in >> 14 & 7;
	if ((x & 3) == 2) { E(0x051A); if (wanted & PH) E(0x060A); }
	if (x & 4) { fetch(s & 3, 7); inc |= (s >> 2) << (s & 3); }
	if ((x & 3) == 3) { if (x & 4) MOV(7, 5); else fetch(s & 3, 5); if (wanted & PH) sign(5, 6); inc |= (s >> 2) << (s & 3); }
	if (y & 4) { fetch(t & 3, 8); inc |= (t >> 2) << (t & 3); }
	if ((y & 3) == 3) { K.zero = 0; if (y & 4) MOV(8, 3); else fetch(t & 3, 3); if (wanted & AH) sign(3, 4); inc |= (t >> 2) << (t & 3); }
	if ((y & 3) == 1) K.zero = wanted & AH ? 3 : 1;
	for (int n = 0; n < 4; n++) if (inc >> n & 1) step(n);
	if (bus == 1 && (in >> 8 & 15) > 11) { const int n = in >> 8 & 3; K.at[n] = in & 63; K.dirty |= 1 << n; }
	else if (bus == 1) { const int d = in >> 8 & 15, r = way(d); MOVI(in, r); to_bus(d, r); }
	if (bus == 3) {
		int r = 1;
		if (from < 8) fetch(from & 3, r = way(in >> 8 & 15));
		else if (from == 9) r = l;
		else if (from == 10) { if (keep) { real_zero(); r = way(in >> 8 & 15); MOV(3, r); } OP(0x200D, r, h); }
		else MOVI(0, 1);
		to_bus(in >> 8 & 15, r);
		if (from < 8 && from & 4) step(from & 3);
	}
}
static u16 *unless(int c) {                   /* a branch over what comes, for when the condition is not met */
	int t = 1;                                 /* T = 1: it is met */
	switch (c & 7) {
	case 1: GET(Z, 0); OP(0x2008, 0, 0); break;
	case 2: GET(S, 0); E(0x4000); break;
	case 4: GET(C, 0); OP(0x2008, 0, 0); t = 0; break;
	case 3: GET(Z, 0); OP(0x2008, 0, 0); E(0x0129); GET(S, 0); E(0x4000); E(0x0029); OP(0x200B, 0, 1); OP(0x2008, 0, 0); t = 0; break;
	}
	if (!(c & 32)) t = !t;
	u16 *at = o; E(t ? BF : BT); return at;
}
static void call_dma(u32 in) { number(in, 0); number((u32)dsp_dma, 1); E(0x410B); E(9); }
/* A transfer of a number that is known between a bank and high work RAM: Sonic R does thousands with a few longs each, and what the
 * call saves and loads took far longer than the copy. All that is not so simple still calls: the same as quick() below, see there */
static const u8 steps[2][8] = { { 0, 0, 1, 2, 4, 8, 16, 32 }, { 0, 1, 1, 2, 4, 8, 16, 32 } };      /* reads, writes */
static void transfer(u32 in) {
	const int m = in >> 10 & 31, out = m >> 2 & 1, k = in >> 8 & 3, n = in & 255, step_ = steps[out][in >> 15 & 7];
	to_places(); if (m & ~20 || !n || yabsys.use_scu_dma_timing) { forget(); call_dma(in); return; }
	K.at[k] = -1;
	const int what = out ? WA0 : RA0, ct = 9 + k;
	GET(what, 1); E(0x4108);                   /* shll2 r1: the address */
	MOV(1, 0); E(0x4029); E(0x4019); E(0x4001); E(0x8803); u16 *const no = o; E(BF);      /* >> 25 == 3? */
	number(0xFFFFF, 0); OP(0x2009, 1, 0);
	number(0x100000 - 4 - n * step_ * 4, 0); OP(0x3006, 1, 0); u16 *const far = o; E(BT);      /* cmp/hi */
	number((u32)HighWram, 0); OP(0x300C, 1, 0);
	if (!(m & 16) && step_) {
		const int by = n * step_; GET(what, 0);
		if (by < 128) E(0x7000 | by); else { number(by, 2); OP(0x300C, 0, 2); }
		PUT(0, what);
	}
	bank(k);
	const int loop = n > 4; if (loop) { E(0x2F36); number(n, 3); }      /* r3 is the counter */
	u16 *const start = o;
	for (int i = loop ? 1 : n; i; i--) {
		if (out) { OP(0x000E, 2, ct); OP(0x6009, 2, 2); E(0x2122); }      /* mov.l @(r0,ct),r2; swap.w; mov.l r2,@r1 */
		else { E(step_ == 1 ? 0x6216 : 0x6212); OP(0x6009, 2, 2); OP(0x0006, ct, 2); }
		if (out || step_ != 1) for (int by = step_ * 4; by; ) { const int b = by > 124 ? 124 : by; E(0x7100 | b); by -= b; }
		step(k);
	}
	if (loop) { E(0x4310); E(BF | ((start - o - 2) & 255)); E(0x63F6); }
	u16 *const over = o; E(0xA000); E(9);
	land(no); land(far); call_dma(in);
	*over |= (o - over - 2) & 0xFFF;
}
static void plain(u32 in, int want) {
	const int k = kind(in); wanted = want;
	if (k == OPS) operation(in, want);
	else if (k == DMA) transfer(in);
	else if (k == LOAD) {
		const int c = condition(in), d = in >> 26 & 15; if (c < 0) return;
		const u32 v = in >> 25 & 1 ? (s32)(in << 13) >> 13 : (s32)(in << 7) >> 7;
		if (c) { to_places(); if (d < 4) K.at[d] = -1; }
		u16 *over = c ? unless(c) : NULL;
		switch (d) {
		case 0: case 1: case 2: case 3: number(v, 1); to_bus(d, 1); break;
		case 4: number(v, 7); break;
		case 5: number(v, 5); MOVI(0, 6); break;
		case 6: case 7: number(v & 0x1FFFFFF, 0); PUT(0, d == 6 ? RA0 : WA0); break;
		case 10: number(v & 0xFFFF, 0); PUT(0, LOP); break;
		}
		if (over) land(over);
	}
}

/* ---- sums of products. Programs that multiply matrices are rows of them: numbers from two banks into RX and RY, their product into P,
 * P to A, and the middle 32 bits to a bank. Where the places in the banks are known when it is translated, nothing of that is done one by
 * one: what is in RX, RY, P and A is only noted, and a sum becomes mac.l @r+,@r+. The first instructions of such a run compare the places
 * with those it was made for; if they are others, it is made again without all this. r9 to r12 point into the banks meanwhile */
enum { REG, CELL, CONST, ZERO = 0 };
typedef struct { u8 k; u32 v; } Value;           /* CELL: where; CONST: the number */
typedef struct { Value a, b; } Product;
static struct { int on, places, turn; int ct[4], was[4]; u32 at[4]; int last[4]; Value x, y; int plazy; Product p; int areg, n; Product t[6]; } F;     /* places: r9 to r12 are those of the program */
static s32 same[4][32] __attribute__((aligned(32))); static int sames;
static int row_of(u32 v) {
	for (int i = 0; i < sames; i++) if ((u32)same[i][0] == v) return i;
	if (sames == 4) return -1;
	for (int k = 0; k < 32; k++) same[sames][k] = v;
	return sames++;
}
static u32 cell(int b) { return (u32)&ScuDsp->MD[b][F.ct[b]]; }
static void pointers(void) { if (F.places) { F.places = 0; for (int i = 0; i < 4; i++) F.at[i] = 0; } }
static int point(u32 a, int not) {            /* one of r9 to r12 that points to it */
	int best = -1, least = 65; pointers();
	for (int i = 0; i < 4; i++) if (i != not && F.at[i]) { const int d = abs((int)(a - F.at[i])); if (d < least) least = d, best = i; }
	if (best >= 0) { if (least) E(0x7900 + (best << 8) | (a - F.at[best] & 255)); }
	else {
		for (int i = 0; i < 4; i++) if (i != not && (best < 0 || !F.at[i] || (F.at[best] && F.last[i] < F.last[best]))) best = i;
		number(a, 9 + best);
	}
	F.at[best] = a; F.last[best] = ++F.turn; return best;
}
static int near(u32 a, int *by) {             /* without moving it, if one is not far */
	pointers();
	for (int i = 0; i < 4; i++) if (F.at[i] && a - F.at[i] <= 60) { *by = a - F.at[i] >> 2; F.last[i] = ++F.turn; return i; }
	*by = 0; return point(a, -1);
}
static void load(Value v, int r) { int by; if (v.k == CONST) number(v.v, r); else if (v.k == CELL) { const int i = near(v.v, &by); OP(0x5000 | by, r, 9 + i); } }
static void store(int r, u32 a) { int by; const int i = near(a, &by); OP(0x1000 | by, 9 + i, r); }
static u32 where(Value v) {
	if (v.k == CELL) return v.v;
	const u32 row = (u32)same[row_of(v.v)]; pointers();
	for (int i = 0; i < 4; i++) if (F.at[i] >= row && F.at[i] < row + 128) return F.at[i];
	return row;
}
static void sum(void) {                       /* A in MACH, MACL */
	if (F.areg) { E(0x431A); E(0x440A); } else E(0x0028);
	for (int i = 0; i < F.n; i++) {
		const int a = point(where(F.t[i].a), -1), b = point(where(F.t[i].b), a);
		OP(0x000F, 9 + b, 9 + a); F.at[a] += 4; F.at[b] += 4;
	}
}
static void real_a(void) {
	if (F.areg && !F.n) return;
	if (!F.n) { MOVI(0, 3); MOVI(0, 4); } else { sum(); E(0x031A); E(0x040A); }
	F.areg = 1; F.n = 0;
}
static void real_p(void) { if (F.plazy) { load(F.p.a, 0); load(F.p.b, 1); OP(0x300D, 1, 0); E(0x051A); E(0x060A); F.plazy = 0; } }
static void real_x(void) { load(F.x, 7); F.x.k = REG; }
static void real_y(void) { load(F.y, 8); F.y.k = REG; }
static void place_known(int i) { MOVI(F.ct[i] * 4, 9 + i); if (F.ct[i] > 31) OP(0x600C, 9 + i, 9 + i); F.was[i] = F.ct[i]; }
static void settle(void) {                    /* everything is where it is without all this */
	if (!F.on) { to_places(); return; }
	real_a(); real_p(); real_x(); real_y();
	for (int i = 0; i < 4; i++) if (!F.places || F.was[i] != F.ct[i]) place_known(i);
	F.places = 1;
}
static int in_range(Value v, u32 a, u32 n) { return v.k == CELL && v.v - a < n; }
static int noted(u32 a, u32 n) {              /* is one of these numbers still to be read? */
	if (in_range(F.x, a, n) || in_range(F.y, a, n) || (F.plazy && (in_range(F.p.a, a, n) || in_range(F.p.b, a, n)))) return 1;
	for (int i = 0; i < F.n; i++) if (in_range(F.t[i].a, a, n) || in_range(F.t[i].b, a, n)) return 1;
	return 0;
}
static int short_operation(u32 in, int want) {      /* 0: not one for this */
	const int a = in >> 26, x = in >> 23 & 7, y = in >> 17 & 7, s = in >> 20 & 7, t = in >> 14 & 7, bus = in >> 12 & 3, from = bus == 3 ? in & 15 : 0, to = in >> 8 & 15;
	if ((a && a != 6) || (a && want) || (x & 3) == 3 || (y & 3) == 3) return 0;
	if (bus && !(to < 5 || (bus == 1 && to > 11))) return 0;
	if (from == 9 || from > 10) return 0;
	/* an earlier P in registers goes to A in registers: only when the old A is not wanted any more */
	const int keeps = !(y & 3), adds = a == 6 && ((y & 3) == 2 || from == 10);
	if (adds && (keeps || (F.plazy && F.n == 6))) return 0;
	if (from == 10 && keeps && F.n) return 0;
	int inc = 0; if (x & 4) inc |= (s >> 2) << (s & 3); if (y & 4) inc |= (t >> 2) << (t & 3);
	if (bus && to < 4) {                         /* what is overwritten must not be waited for */
		const u32 w = (u32)&ScuDsp->MD[to][(F.ct[to] + (inc >> to & 1)) & 63];
		if (noted(w, 4) || ((x & 4) && cell(s & 3) == w) || ((y & 4) && cell(t & 3) == w)) return 0;
	}
	const int multiply = (x & 3) == 2, lazy = multiply && F.x.k != REG && F.y.k != REG && !(F.x.k == CONST && F.y.k == CONST)
		&& (F.x.k != CONST || row_of(F.x.v) >= 0) && (F.y.k != CONST || row_of(F.y.v) >= 0);
	if (adds) {
		if (F.plazy) F.t[F.n++] = F.p;
		else { real_a(); E(8); OP(0x300E, 3, 5); OP(0x300E, 4, 6); }
	}
	int result = 0;                              /* ALH in r1 */
	if (from == 10) {
		if (!F.n && F.areg) { MOV(3, 1); OP(0x200D, 1, 4); }
		else { sum(); if ((y & 3) == 2 || keeps) { E(0x031A); E(0x040A); MOV(3, 1); OP(0x200D, 1, 4); F.areg = 1; F.n = 0; } else { E(0x000A); E(0x011A); OP(0x200D, 1, 0); } }
		result = 1;
	}
	if (multiply) {
		if (lazy) { F.plazy = 1; F.p.a = F.x; F.p.b = F.y; }
		else { const int keep = result; if (keep) MOV(1, 2); real_x(); real_y(); OP(0x300D, 7, 8); E(0x051A); E(0x060A); F.plazy = 0; if (keep) MOV(2, 1); }
	}
	if (x & 4) { F.x.k = CELL; F.x.v = cell(s & 3); }
	if (y & 4) { F.y.k = CELL; F.y.v = cell(t & 3); }
	if ((y & 3) == 1) F.areg = F.n = 0;
	for (int n = 0; n < 4; n++) if (inc >> n & 1) F.ct[n] = (F.ct[n] + 1) & 63;
	if (bus == 1) {
		const int v = (s8)in;
		if (to == 4) { F.x.k = CONST; F.x.v = v; }
		else if (to > 11) F.ct[to - 12] = v & 63;
		else { MOVI(v, 1); store(1, cell(to)); F.ct[to] = (F.ct[to] + 1) & 63; }
	}
	if (bus == 3) {
		if (!result) {
			Value v = { CELL, cell(from & 3) };
			if (to == 4) F.x = v; else { load(v, 1); store(1, cell(to)); }
		} else if (to == 4) { MOV(1, 7); F.x.k = REG; }
		else store(1, cell(to));
		if (to < 4) F.ct[to] = (F.ct[to] + 1) & 63;
		if (from < 8 && from & 4) F.ct[from & 3] = (F.ct[from & 3] + 1) & 63;
	}
	return 1;
}
static int short_transfer(u32 in) {
	const int m = in >> 10 & 31, out = m >> 2 & 1, k = in >> 8 & 3, n = in & 255;
	if (m & ~20 || !n || n > 16 || F.ct[k] + n > 64 || steps[out][in >> 15 & 7] != 1 || yabsys.use_scu_dma_timing) return 0;
	const u32 from = cell(k); if (!out && noted(from, n * 4)) return 0;
	const int what = out ? WA0 : RA0;
	GET(what, 1); E(0x4108); MOV(1, 0); E(0x4029); E(0x4019); E(0x4001); E(0x8803); u16 *const no = o; E(BF);
	number(0xFFFFF, 0); OP(0x2009, 1, 0);
	number(0x100000 - 4 - n * 4, 0); OP(0x3006, 1, 0); u16 *const far = o; E(BT);
	number((u32)HighWram, 0); OP(0x300C, 1, 0);
	if (!(m & 16)) { GET(what, 0); E(0x7000 | n); PUT(0, what); }
	const int p = 9 + point(from, -1);
	for (int i = 0; i < n; i += 2) {              /* two at a time, a load takes a moment */
		const int two = i + 1 < n;
		if (out) { OP(0x5000 | i, 0, p); if (two) OP(0x5001 | i, 2, p); } else { OP(0x5000 | i, 0, 1); if (two) OP(0x5001 | i, 2, 1); }
		OP(0x6009, 0, 0); if (two) OP(0x6009, 2, 2);
		if (out) { OP(0x1000 | i, 1, 0); if (two) OP(0x1001 | i, 1, 2); } else { OP(0x1000 | i, p, 0); if (two) OP(0x1001 | i, p, 2); }
	}
	u16 *const over = o; E(0xA000); E(9);
	land(no); land(far);
	for (int i = 0; i < 4; i++) place_known(i);
	call_dma(in);
	*over |= (o - over - 2) & 0xFFF;
	F.places = 0; for (int i = 0; i < 4; i++) F.at[i] = 0;
	F.ct[k] = (F.ct[k] + n) & 63; return 1;
}
/* after an instruction that was translated alone: are the places still known? */
static void follow(u32 in) {
	const int k = kind(in);
	if (k == DMA) { if (in >> 10 & 31 & ~20) F.on = 0; else F.ct[in >> 8 & 3] = (F.ct[in >> 8 & 3] + in) & 63; return; }
	if (k == LOAD) { const int d = in >> 26 & 15; if (d < 4) { if (condition(in) > 0) F.on = 0; else if (!condition(in)) F.ct[d] = (F.ct[d] + 1) & 63; } return; }
	if (k != OPS) return;
	const int x = in >> 23 & 7, y = in >> 17 & 7, s = in >> 20 & 7, t = in >> 14 & 7, bus = in >> 12 & 3, to = in >> 8 & 15, from = in & 15; int inc = 0;
	if (x & 4 || (x & 3) == 3) inc |= (s >> 2) << (s & 3);
	if (y & 4 || (y & 3) == 3) inc |= (t >> 2) << (t & 3);
	for (int n = 0; n < 4; n++) if (inc >> n & 1) F.ct[n] = (F.ct[n] + 1) & 63;
	if (bus != 1 && bus != 3) return;
	if (to < 4) F.ct[to] = (F.ct[to] + 1) & 63;
	if (to > 11) { if (bus == 1) F.ct[to - 12] = in & 63; else F.on = 0; }
	if (bus == 3 && from < 8 && from & 4) F.ct[from & 3] = (F.ct[from & 3] + 1) & 63;
}
static void one(u32 in, int want) {
	if (F.on) {
		if (kind(in) == OPS && short_operation(in, want)) return;
		if (kind(in) == DMA && short_transfer(in)) return;
		if (kind(in) == NOTHING) return;
		settle();
	}
	plain(in, want); if (F.on) { to_places(); forget(); follow(in); memcpy(F.was, F.ct, sizeof F.was); }
}
static int worth_it(int pc) { int n = 0; for (int i = 0; i < 100; i++) { const u32 in = ScuDsp->ProgramRam[(pc + i) & 255]; if (kind(in) >= JUMP) break; if (in >> 26 == 6 && ++n == 6) return 1; } return 0; }
static void begin(int pc) {                   /* the places have to be those of now */
	u16 *no[4];
	F.on = !now->simple[pc] && worth_it(pc); if (!F.on) return;
	for (int i = 0; i < 4; i++) {
		F.ct[i] = F.was[i] = D.ct[i] >> 2 & 63; MOVI(F.ct[i] * 4, 0); if (F.ct[i] > 31) E(0x600C);
		OP(0x3000, 0, 9 + i); no[i] = o; E(BF);
	}
	u16 *const over = o; E(0xA000); E(9);
	for (int i = 0; i < 4; i++) land(no[i]);
	MOVI(pc, 0); PUT(0, PC); MOVI(4, 0); PUT(0, ENDED); number((u32)dsp_leave, 1); E(0x412B); E(9);
	*over |= (o - over - 2) & 0xFFF;
	F.places = 1; F.x.k = F.y.k = REG; F.plazy = F.n = 0; F.areg = 1;
}
/* A short sum of products whose places are not known before it runs: MUL with CLR A, then AD2 with MUL, each with the next two numbers. It
 * becomes mac.l, too, when no place goes round in its bank meanwhile; that is asked first, and otherwise it is done one by one.
 * Returns how many instructions these were */
typedef struct { s8 bank, known; u8 at; } Place;     /* at: the number in the bank, or how far behind the place it has now */
static u8 further[4]; static s8 most[4];
static Place take(int b) {
	Place p = { b, K.at[b] >= 0, K.at[b] >= 0 ? K.at[b] : further[b] };
	if (!p.known && further[b] > most[b]) most[b] = further[b];
	return p;
}
static void lead(Place p, int r, Place *was) {       /* r1 or r2 to there */
	int by = p.known == was->known && p.bank == was->bank ? p.at - was->at : 100;
	if (by == 100) {
		if (p.known) number((u32)&ScuDsp->MD[p.bank][p.at], r);
		else { number((u32)ScuDsp->MD[p.bank], r); OP(0x300C, r, 9 + p.bank); if (p.at) E(0x7000 | r << 8 | p.at * 4); }
	} else if (by) { if (by > 31 || by < -32) number((u32)(by * 4), 0), OP(0x300C, r, 0); else E(0x7000 | r << 8 | (by * 4 & 255)); }
	*was = p; was->at++;
}
static int chain(int pc, int n) {
	u32 in[12]; int m = 0;
	for (; m < 10; m++) {
		const u32 i = in[m] = ScuDsp->ProgramRam[(pc + m) & 255]; const int bus = i >> 12 & 3, d = i >> 8 & 15;
		if (kind(i) != OPS || i >> 26 != (m ? 6 : 0) || (i >> 23 & 7) != 6 || (i >> 17 & 7) != (m ? 6 : 5)) break;
		if (bus > 1 || (bus && d < 10)) break;
		if (m && now->wants[(pc + m + 1) & 255] & 7) break;
	}
	if (m < 3 || pc + m > 255) return 0;
	const u32 last = in[m] = ScuDsp->ProgramRam[pc + m]; const int want = now->wants[(pc + m + 1) & 255];
	/* and the last sum, when P is another one after it */
	const int end = kind(last) == OPS && last >> 26 == 6 && (last >> 17 & 3) == 2 && (last >> 23 & 3) == 3 && !(want & 7);
	if (npool && o - pool[0].at > 60) put_pool(1);
	const __typeof__(K) here = K; u16 *no[4]; int nno = 0; Place x[10], y[10];
	memset(further, 0, sizeof further); memset(most, 0, sizeof most);
	for (int i = 0; i < m; i++) {                /* where they all are */
		const int s = in[i] >> 20 & 7, t = in[i] >> 14 & 7, bus = in[i] >> 12 & 3, d = in[i] >> 8 & 15; int inc = (s >> 2) << (s & 3); inc |= (t >> 2) << (t & 3);
		x[i] = take(s & 3); y[i] = take(t & 3);
		for (int b = 0; b < 4; b++) if (inc >> b & 1) { if (K.at[b] >= 0) { K.at[b] = (K.at[b] + 1) & 63; K.dirty |= 1 << b; } else further[b]++; }
		if (bus == 1 && d > 11) { K.at[d - 12] = in[i] & 63; K.dirty |= 1 << (d - 12); }
	}
	for (int b = 0; b < 4; b++) if (most[b]) { MOVI(252 - 4 * most[b], 0); E(0x600C); OP(0x3002, 0, 9 + b); no[nno++] = o; E(BF); }      /* cmp/hs */
	Place xw = { -1, 0, 0 }, yw = xw;
	OP(0x300D, 7, 8);
	for (int i = 0; i < m - 2 + end; i++) { lead(x[i], 1, &xw); lead(y[i], 2, &yw); OP(0x000F, 2, 1); }
	if (end) { E(0x031A); E(0x040A); }
	else {
		lead(x[m - 2], 1, &xw); lead(y[m - 2], 2, &yw); E(0x031A); E(0x040A); E(0x6716); E(0x6826); OP(0x300D, 7, 8); E(0x051A); E(0x060A);
	}
	lead(x[m - 1], 1, &xw); lead(y[m - 1], 2, &yw); E(0x6712); E(0x6822);
	for (int b = 0; b < 4; b++) if (further[b] && K.at[b] < 0) { E(0x7900 + (b << 8) | further[b] * 4); OP(0x600C, 9 + b, 9 + b); }
	for (int i = 0; i < m; i++) if ((in[i] >> 12 & 3) == 1 && (in[i] >> 8 & 15) < 12) { MOVI(in[i], 0); wanted = 0; to_bus(in[i] >> 8 & 15, 0); }
	K.zero = 0; r0_bank = -1;
	if (end) { summed = 1; plain(last, want); summed = 0; }
	if (nno) {
		const __typeof__(K) then = K; u16 *const over = o; E(0xA000); E(9);
		for (int i = 0; i < nno; i++) land(no[i]);
		K = here;
		for (int i = 0; i < m + end; i++) plain(in[i], now->wants[(pc + i + 1) & 255]);
		*over |= (o - over - 2) & 0xFFF; r0_bank = -1;
		if (memcmp(&K, &then, sizeof K)) failed = 1;
	}
	return m + end;
}
static void leave_with(int pc, int n) { to_places(); if (n) E(0x7D00 | (-n & 255)); MOVI(pc, 0); PUT(0, PC); number((u32)dsp_leave, 1); E(0x412B); E(9); }
static void jump_to(u16 *at, const u16 *to) {      /* a bra for which two words were left, if it gets there */
	const int d = to - at - 2; if (d < -2048 || d > 2047) return;
	*at = 0xA000 | (d & 0xFFF); icache_sync_range((uintptr_t)at, 2);
}
static void go(int to, int n) {               /* to < 0: to where PC says */
	to_places(); E(0x7D00 | (-n & 255));
	if (to >= 0) {
		E(0x4D15); E(BF | 1); u16 *at = o; E(9); E(9);
		if (now->table[to] != dsp_leave) jump_to(at, now->table[to]);
		else if (now->nopen < OPEN) { now->open[now->nopen].at = at; now->open[now->nopen++].to = to; }
		MOVI(to, 0);
	} else GET(PC, 0);
	number((u32)dsp_go, 1); E(0x412B); E(9);
}
/* To where TOP says. Mostly that is where this piece began, top */
static void again(int top, int n) {
	to_places(); u16 *at = now->table[top]; const int d = at - (o + 9) - 2; u16 *no = NULL, *late = NULL;
	E(0x7D00 | (-n & 255)); GET(TOP, 0);
	if (at != dsp_leave && d >= -2048) {
		E(0xCA00 | top); OP(0x2008, 0, 0); no = o; E(BF); E(0x4D15);      /* xor #top,r0 */
		const int near = at - o - 2;
		if (near >= -128) E(BT | (near & 255));
		else { late = o; E(BF); const int far = at - o - 2; E(0xA000 | (far & 0xFFF)); E(9); }
		land(no); if (late) land(late);
		E(0xCA00 | top);
	}
	number((u32)dsp_go, 1); E(0x412B); E(9);
}
/* The same with the instruction behind the BTM, twice: where TOP comes from a bank everything could be wanted after it, but when it is
 * where this piece began, and that is nearly always, it is known what is */
static int again_twice(int top, u32 slot, int n) {
	u16 *const at = now->table[top]; const int k = kind(slot);
	if (at == dsp_leave || k == DMA || sets_top(slot) || (o + 120) - at > 2000) return 0;
	const __typeof__(K) here = K;
	GET(TOP, 0); E(0xCA00 | top); OP(0x2008, 0, 0); u16 *const no = o; E(BF);
	plain(slot, now->wants[top]); to_places(); E(0x7D00 | (-n & 255)); E(0x4D15);
	const int near = at - o - 2;
	if (near >= -128) E(BT | (near & 255)); else { E(BF | 1); const int far = at - o - 2; E(0xA000 | (far & 0xFFF)); E(9); }
	MOVI(top, 0); E(0x600C); PUT(0, PC); number((u32)dsp_leave, 1); E(0x412B); E(9);
	land(no); K = here;
	plain(slot, now->wants[256]); to_places(); E(0x7D00 | (-n & 255)); GET(TOP, 0); number((u32)dsp_go, 1); E(0x412B); E(9);
	return 1;
}
static void stop(u32 in, int pc, int n) { number(1 | (in >> 27 & 1) << 1 | pc << 8, 0); PUT(0, ENDED); leave_with(pc + 1, n); }
static void run(int pc) {
	int n = 0, known = -1; const int top = pc;       /* known: where TOP is, when it was set in here */ u16 *const start = o; F.on = 0; forget(); r0_bank = -1;
	for (int first = 1; ; first = 0, pc = (pc + 1) & 255) {
		if (o > end || failed) { failed = 1; return; }
		if (npool && (o - pool[0].at > 260 || npool > 40)) put_pool(1);
		if (!first && now->table[pc] != dsp_leave) { settle(); go(pc, n); break; }
		if (n > (F.on ? 120 : 100)) { settle(); go(pc, n); break; }
		if (first) {
			now->table[pc] = start; begin(pc);
			for (int i = now->nopen - 1; i >= 0; i--) if (now->open[i].to == pc) { jump_to(now->open[i].at, start); now->open[i] = now->open[--now->nopen]; }
		}
		const u32 in = ScuDsp->ProgramRam[pc]; const int k = kind(in);
		if (k == OPS && !F.on) { const int c = chain(pc, n); if (c) { for (int i = 0; i < c; i++) { const u32 in = ScuDsp->ProgramRam[pc + i]; if (sets_top(in)) known = in >> 13 & 1 ? -1 : in & 255; } n += c; pc += c - 1; continue; } }
		n++;
		if (k == STOP) { settle(); stop(in, pc, n); break; }
		if (loads(in)) { settle(); plain(in, now->wants[256]); leave_with((pc + 1) & 255, n); break; }
		if (k != JUMP && k != LOOP) { one(in, now->wants[(pc + 1) & 255]); if (sets_top(in)) known = in >> 13 & 1 ? -1 : in & 255; continue; }
		settle();
		int to = in & 255, c = 0; u16 *over = NULL; const int on = F.on; F.on = 0; const __typeof__(K) here = K;      /* what is known where it does not jump */
		if (k == LOOP) {
			to = in & 0x8000000 ? pc : known;
			GET(LOP, 0); OP(0x2008, 0, 0); over = o; E(BT); E(0x70FF); PUT(0, LOP);
			if (to < 0 && sets_top(ScuDsp->ProgramRam[(pc + 1) & 255])) { GET(TOP, 0); PUT(0, PC); }
		} else {
			if ((c = condition(in)) < 0) { F.on = on; continue; }
			if (in >> 30 == 3 && (in >> 19 & 0x7F) == 0x48 && to == pc) { F.on = on; continue; }      /* waits for a transfer to begin: they are over at once */
			if (c) over = unless(c);
			if (in >> 30 == 2) { MOVI(pc + 1, 0); E(0x600C); PUT(0, TOP); }
		}
		const u32 slot = ScuDsp->ProgramRam[(pc + 1) & 255]; const int s = kind(slot);
		if (s == JUMP && slot >> 30 == 3 && to >= 0) {          /* a jump behind the jump: one instruction of the first place, then the second one */
			const int second = condition(slot); const u32 one = ScuDsp->ProgramRam[to];
			if (second >= 0 && (kind(one) >= JUMP || loads(one))) { failed = 1; return; }
			if (second >= 0) {
				u16 *no = second ? unless(second) : NULL;
				plain(one, now->wants[slot & 255]); go(slot & 255, n + 2); if (no) land(no); K = here;
			}
			if (second) go(to, n + 1);
			if (!over) break;
			land(over); F.on = on; K = here; continue;
		}
		if (s == JUMP || s == LOOP || s == STOP || loads(slot)) { failed = 1; return; }
		if (to < 0 && again_twice(top, slot, n + 1)) { if (!over) break; land(over); F.on = on; K = here; continue; }
		plain(slot, now->wants[to < 0 ? 256 : to]); if (to < 0 && !sets_top(slot)) again(top, n + 1); else go(to, n + 1);
		if (!over) break;
		land(over); F.on = on; K = here;
	}
	put_pool(0);
}
/* Between a bank and high work RAM, which is nearly all there is in Sonic R, or the memory of the VDP1 (Shining Force III lets the DSP draw
 * into it): often a few numbers each time, so what is around the copy counts */
static int quick(u32 in, int m) {
	if (m & ~28 || yabsys.use_scu_dma_timing) return 0;
	const int out = m & 4, k = in >> 8 & 3, b = in & 3; const u32 a = (out ? D.wa0 : D.ra0) << 2;
	u32 n = in & 255, step = steps[out ? 1 : 0][in >> 15 & 7] * 4;
	if (m & 8) n = ScuDsp->MD[b][D.ct[b] >> 2];                /* a bank says how many */
	if (n > 256) return 0;
	const int vdp1 = (a & 0xDFF80000) == 0x05C00000; const u32 at = a & (vdp1 ? 0x7FFFF : 0xFFFFF);
	if (!vdp1 && a >> 25 != 3 || at + n * step > (vdp1 ? 0x80000 : 0x100000) - 4) return 0;
	if (m & 8 && in & 4) D.ct[b] = D.ct[b] + 4 & 252;
	u32 *const bank = ScuDsp->MD[k], c = D.ct[k] >> 2; u8 *p = (vdp1 ? Vdp1Ram : HighWram) + at;
	if (n && step == 4 && (c & 63) + n <= 64) {       /* in one piece: most are */
		u32 *b = bank + (c & 63), *q = (u32 *)p, i = n; if (vdp1 && !out) __builtin_prefetch(q + 8);
		if (!vdp1) {
			__builtin_prefetch(q + 8);
#define ALL(f) f(0) f(1) f(2) f(3) f(4) f(5) f(6) f(7)
#define PUT_(k) T2WriteLong((u8 *)(q + k), 0, b[k]);
#define GET_(k) b[k] = T2ReadLong((u8 *)(q + k), 0);
			if (out) for (; i >= 8; i -= 8, b += 8, q += 8) { __builtin_prefetch(q + 16); ALL(PUT_) } else for (; i >= 8; i -= 8, b += 8, q += 8) { __builtin_prefetch(q + 16); ALL(GET_) }
			for (; i; i--, b++, q++) if (out) PUT_(0) else GET_(0)
#undef ALL
#undef PUT_
#undef GET_
		} else if (out) do {                 /* 128 bytes have one mark */
			u32 some = 32 - ((u32)((u8 *)q - Vdp1Ram) >> 2 & 31), other = 0; if (some > i) some = i; i -= some;
			for (; some >= 8; some -= 8, b += 8, q += 8) {      /* what is written next is near: most go on */
				__builtin_prefetch(q + 8);
#define ONE(k) { const u32 v = __builtin_bswap32(b[k]); other |= q[k] ^ v; q[k] = v; }
				ONE(0) ONE(1) ONE(2) ONE(3) ONE(4) ONE(5) ONE(6) ONE(7)
#undef ONE
			}
			for (; some; some--) { const u32 v = __builtin_bswap32(*b++); other |= *q ^ v; *q++ = v; }
			if (other) VDP1_TOUCH((u8 *)(q - 1) - Vdp1Ram);
		} while (i);
		else {
			for (; i >= 8; i -= 8, b += 8, q += 8) {
				__builtin_prefetch(q + 16);
				b[0] = __builtin_bswap32(q[0]); b[1] = __builtin_bswap32(q[1]); b[2] = __builtin_bswap32(q[2]); b[3] = __builtin_bswap32(q[3]);
				b[4] = __builtin_bswap32(q[4]); b[5] = __builtin_bswap32(q[5]); b[6] = __builtin_bswap32(q[6]); b[7] = __builtin_bswap32(q[7]);
			}
			for (; i; i--) *b++ = __builtin_bswap32(*q++);
		}
		c += n;
	} else if (!vdp1) {
		if (out) for (u32 i = n; i; i--, p += step, c++) T2WriteLong(p, 0, bank[c & 63]);
		else for (u32 i = n; i; i--, p += step, c++) bank[c & 63] = T2ReadLong(p, 0);
	} else if (out) {
		for (u32 i = n; i; i--, p += step, c++) { const u32 v = __builtin_bswap32(bank[c & 63]); if (*(u32 *)p != v) { *(u32 *)p = v; VDP1_TOUCH(p - Vdp1Ram); } }
	} else for (u32 i = n; i; i--, p += step, c++) bank[c & 63] = __builtin_bswap32(*(u32 *)p);
	D.ct[k] = (c & 63) << 2;
	if (m & 16) ; else if (out) D.wa0 += n * step >> 2; else D.ra0 += n * step >> 2;
	ScuDsp->ProgControlPort.part.T0 = 0;
	return 1;
}
void dsp_c_dma(u32 in) {                      /* from dspjit_asm.S, everything is in D */
	scudspregs_struct *s = ScuDsp;
	if (quick(in, in >> 10 & 31)) return;
	for (int i = 0; i < 4; i++) s->CT[i] = D.ct[i] >> 2;
	s->RA0 = D.ra0; s->WA0 = D.wa0;
	const int m = in >> 10 & 31;
	if (m >> 1 == 0) dsp_dma01(s, in); else if (m == 4) dsp_dma02(s, in); else if (m >> 1 == 4) dsp_dma03(s, in); else if (m == 12) dsp_dma04(s, in);
	else if (m >> 1 == 8) dsp_dma05(s, in); else if (m == 20) dsp_dma06(s, in); else if (m >> 1 == 12) dsp_dma07(s, in); else if (m == 28) dsp_dma08(s, in);
	for (int i = 0; i < 4; i++) D.ct[i] = (s->CT[i] & 63) << 2;
	D.ra0 = s->RA0; D.wa0 = s->WA0;
}
static void clear(Program *p) { p->nopen = 0; p->o = p->code; for (int i = 0; i < 256; i++) p->table[i] = dsp_leave; }
static void choose(void) {                    /* the program has changed: is it one of the last ones? */
	u32 sum = 1; for (int i = 0; i < 256; i++) { sum = (sum ^ ScuDsp->ProgramRam[i]) * 0x01000193; sum ^= sum >> 15; }
	Program *old = programs; dsp_dirty = 0; clock_++;
	for (int i = 0; i < SLOTS; i++) {
		Program *p = programs + i;
		if (p->used && p->sum == sum) { now = p; p->used = clock_; return; }
		if (p->used < old->used) old = p;
	}
	now = old; now->sum = sum; now->used = clock_; now->bad = 0; memset(now->simple, 0, sizeof now->simple); clear(now); find_wanted(now->wants);
}
/* Goes on with the program for so many instructions. The result are those that are left for the interpreter */
int dsp_run(int count) {
	scudspregs_struct *s = ScuDsp;
	if (!programs) {
		if (!(programs = calloc(SLOTS, sizeof *programs))) return count;
		for (int i = 0; i < SLOTS; i++) if (!(programs[i].code = memalign(32, SIZE))) { free(programs); programs = NULL; return count; }
	}
	if (dsp_dirty) choose();
	if (now->bad || s->jmpaddr != -1) return count;
	D.table = now->table; D.pc = s->PC; D.count = count + debt; debt = 0;
	D.z = !s->ProgControlPort.part.Z; D.s = s->ProgControlPort.part.S ? 1u << 31 : 0; D.c = s->ProgControlPort.part.C;
	D.lop = s->LOP; D.top = s->TOP; D.ra0 = s->RA0; D.wa0 = s->WA0; D.rx = s->RX; D.ry = s->RY; D.ended = 0;
	D.al = (s32)s->AC.all; D.ah = (s32)(s->AC.all >> 32); D.pl = (s32)s->P.all; D.ph = (s32)(s->P.all >> 32);
	for (int i = 0; i < 4; i++) D.ct[i] = (s->CT[i] & 63) << 2;
	int again = 0;
	while (D.count > 0 && !D.ended) {
		D.pc &= 255;
		if (now->table[D.pc] == dsp_leave) {
			for (;;) {
				o = now->o; end = (u16 *)((u8 *)now->code + SIZE) - 800; failed = npool = 0;
				run(D.pc);
				if (!failed) break;
				clear(now); if (again++) { now->bad = 1; break; }      /* no room, or something that is not known */
			}
			if (now->bad) break;
#ifdef ALIGN
	extern void jit_slots(const char *, const u16 *, const u16 *); jit_slots("dsp", (u16 *)now->o, (u16 *)o);
#endif
			icache_sync_range((uintptr_t)now->o, (o - now->o) * 2); now->o = (u16 *)(((u32)o + 31) & ~31);
		}
		dsp_enter(&D, now->table[D.pc], ScuDsp->MD);
		if (D.ended == 4) { D.ended = 0; now->simple[D.pc & 255] = 1; clear(now); }      /* other places than when it was translated */
		if (dsp_dirty) { choose(); D.table = now->table; if (now->bad) break; }      /* it has loaded another one */
	}
	s->PC = D.pc; s->ProgControlPort.part.Z = !D.z; s->ProgControlPort.part.S = D.s >> 31; s->ProgControlPort.part.C = D.c != 0;
	s->LOP = D.lop; s->TOP = D.top; s->RA0 = D.ra0; s->WA0 = D.wa0; s->RX = D.rx; s->RY = D.ry;
	s->AC.all = (s64)D.ah << 32 | (u32)D.al; s->P.all = (s64)D.ph << 32 | (u32)D.pl; s->MUL.all = (s64)D.rx * D.ry;
	for (int i = 0; i < 4; i++) s->CT[i] = D.ct[i] >> 2;
	if (D.ended) {
		s->ProgControlPort.part.EX = 0; s->ProgControlPort.part.P = (D.ended >> 8) + 1;
		if (D.ended & 2) { s->ProgControlPort.part.E = 1; ScuSendDSPEnd(); }
	} else if (D.count <= 0) debt = D.count;
	else return D.count;
	return 0;
}
