/* The recompiler for GPU and DSP: SH-4 code from blocks of their programs. See rjit.h for the registers. What an instruction does exactly is
 * in risc.c, tests/jit.c compares the two. (c) 2026 Pascal Papara. GPL v3 or later.
 *
 * A block begins where a jump leads and ends with a jump that is always taken. All registers are in memory after each instruction, so it
 * can be left behind any of them. Z, N and C are only written if somebody may still look at them. Jumps go through a table with an entry
 * for each word of the memory: when a program is overwritten its entries are emptied, and code that was seen before is only compared. */
#include "rjit.h"
#include <stdlib.h>
#ifdef __linux__
#include <sys/mman.h>
#else
#include <arch/cache.h>
#include <malloc.h>
#endif
void rj_enter(Risc *p, void *code); void risc_execute(Risc *p, u32 op);
extern u8 rj_miss[], rj_leave[], rj_out[], rj_out2[], rj_wait[], rj_go[];
#define PAIR(n) extern u8 rj_##n##_g[], rj_##n##_d[]; static u8 *const h_##n[2] = { rj_##n##_g, rj_##n##_d };
PAIR(ld32) PAIR(ld16) PAIR(ld8) PAIR(ldp) PAIR(st32) PAIR(st16) PAIR(st8) PAIR(stp) PAIR(do)
u8 gpu_ram[4096 + 256] __attribute__((aligned(4096))), dsp_ram[8192 + 256] __attribute__((aligned(8192)));
u8 rj_words_g[1024], rj_words_d[2048]; static u8 words_far[2048], *const words[3] = { rj_words_g, rj_words_d, words_far };     /* blocks over each long */
/* Longs that code stores to without asking whether there is code: plain. Should code appear in one after all, everything is translated anew and that long is asked for from then on. */
static u8 plain[3][2048], asked[3][2048]; static int clash;
struct { u32 base; u32 *map; u32 mask; } rj_now; s32 *rj_idle; u32 rj_ret; struct RjStats rj_stats;

/* loops that wait, found by risc_circles: where they begin. A block there asks again each time, and less often when it was wrong */
static u8 circle[2][4096]; int rj_probe[2]; static int probe_by[2], find_in[2], find_by[2], wrong[2], waits_n[2]; static Wait waits[2][16]; static u32 run_no, pair[2]; extern u8 rj_ask[], rj_divide[];

#define CODE (640 << 10)
#define BLOCKS 3000
#define SOURCE 60000                     /* half words of the programs, to compare */
#define SITES 16000
#define LONGEST 56                       /* instructions */
typedef struct { u16 from, words, pc; u32 source; u16 *code; s16 next; u8 dsp, bank, live; } Block;
static Block *block; static int blocks; static u16 *source; static u32 source_n;
/* behind each call that stores: where it goes on. Behind a jump it is that place << 2 | 1, or | 3 when it stands in p->pc already */
static struct { u16 *at; u32 pc; } *site; static int sites;
static u32 *map; static s16 *first;      /* [dsp][bank][word] */
#define MAP(dsp, bank) (map + (dsp) * 8192 + !!(bank) * 4096)
#define FIRST(dsp, bank) (first + (dsp) * 8192 + !!(bank) * 4096)
static s16 *living[3]; static int livings[3];
static u16 *code, *o, *top; static int changed[2];

/* ---- SH-4 */
static inline void E(u32 x) { *o++ = x; }
#define MN(op, m, n) E((op) | (n) << 8 | (m) << 4)
#define MOV(m, n) MN(0x6003, m, n)
#define MOVI(i, n) E(0xE000 | (n) << 8 | ((i) & 255))
#define ADD(m, n) MN(0x300C, m, n)
#define ADDC(m, n) MN(0x300E, m, n)
#define ADDI(i, n) E(0x7000 | (n) << 8 | ((i) & 255))
#define SUB(m, n) MN(0x3008, m, n)
#define SUBC(m, n) MN(0x300A, m, n)
#define AND(m, n) MN(0x2009, m, n)
#define OR(m, n) MN(0x200B, m, n)
#define XOR(m, n) MN(0x200A, m, n)
#define NOT(m, n) MN(0x6007, m, n)
#define NEG(m, n) MN(0x600B, m, n)
#define TST(m, n) MN(0x2008, m, n)
#define TSTI0(i) E(0xC800 | (i))
#define XORI0(i) E(0xCA00 | (i))
#define ANDI0(i) E(0xC900 | (i))
#define CMPEQ(m, n) MN(0x3000, m, n)
#define CMPHI(m, n) MN(0x3006, m, n)     /* n > m */
#define CMPPL(n) E(0x4015 | (n) << 8)
#define CMPPZ(n) E(0x4011 | (n) << 8)
#define MOVT(n) E(0x0029 | (n) << 8)
#define SHLL(n) E(0x4000 | (n) << 8)
#define SHLR(n) E(0x4001 | (n) << 8)
#define SHAD(m, n) MN(0x400C, m, n)
#define SHLD(m, n) MN(0x400D, m, n)
#define EXTSW(m, n) MN(0x600F, m, n)
#define EXTUB(m, n) MN(0x600C, m, n)
#define EXTUW(m, n) MN(0x600D, m, n)
#define SWAPW(m, n) MN(0x6009, m, n)
#define MULUW(m, n) MN(0x200E, m, n)
#define MULSW(m, n) MN(0x200F, m, n)
#define STSMACL(n) E(0x001A | (n) << 8)
#define LDL(d, m, n) E(0x5000 | (n) << 8 | (m) << 4 | (d) >> 2)
#define STL(m, d, n) E(0x1000 | (n) << 8 | (m) << 4 | (d) >> 2)
#define JSR(n) E(0x400B | (n) << 8)
#define JMP(n) E(0x402B | (n) << 8)
#define NOP() E(9)
#define CLRT() E(8)
#define SKIP_T(n) u16 *n = o; E(0x8900)  /* to HERE when T */
#define SKIP_F(n) u16 *n = o; E(0x8B00)
#define HERE(n) (*n |= (o - n - 2) & 255)

static struct { u16 *at; u32 v; } lit[160]; static int lits; static u16 *lit_first;
static void constant(u32 v, int n) {
	if ((s32)v >= -128 && (s32)v < 128) { MOVI(v, n); return; }
	if (!lits) lit_first = o;
	lit[lits].at = o; lit[lits++].v = v; E(0xD000 | n << 8);
}
static void pool(int over) {
	if (!lits) return;
	u16 *b = o; if (over) { E(0xA000); NOP(); }
	if ((uintptr_t)o & 2) NOP();
	u32 *w = (u32 *)o; int n = 0;
	for (int i = 0; i < lits; i++) { int k = 0; while (k < n && w[k] != lit[i].v) k++; if (k == n) w[n++] = lit[i].v; *lit[i].at |= ((u8 *)(w + k) - (u8 *)(((uintptr_t)lit[i].at + 4) & ~3ul)) >> 2; }
	o = (u16 *)(w + n); lits = 0; if (over) *b |= (o - b - 2) & 0xFFF;
}

/* ---- what lies where */
static const u8 pool_reg[4] = { 4, 5, 6, 12 };
static s16 guest[4]; static u8 age[4]; static int clock_;             /* which register each one holds, -1 none */
static int zh, nh;                       /* the host register with the value of Z and of N, -1: only in memory */
static int zd, nd, ct;                   /* not in memory yet; C is in T */
static u32 known, value[32];             /* registers whose value is certain */
/* What registers point to is seen when a block is translated, and it is likely to stay so. A guard in the code looks whether it does; if not
 * the interpreter takes the instruction, and the block is made anew without the guess. HOST + g: such a register as an address of ours. */
#define HOST 64
static u32 likely, seems[32]; static u8 unsure[3][4096]; int rj_failed; extern u8 rj_deopt[];
static int in_slot; static struct { u16 *at; u32 pc; s8 z, n; u8 spent; } stub[LONGEST + 4]; static int stubs;
static Risc *cpu; static int D; static u32 at, end;                 /* the instruction, and the one behind it: offsets into the memory */
static int spent;                        /* cycles not taken from r11 yet */
/* Where the code is: 0 and 1 the memory of GPU and DSP, 2 a piece of 8 KB of the main memory or the module for one of the two. Another piece throws out the one before. */
static struct { u32 base, mask; u8 *ram; int s; } C, far; static Risc *far_of;
static u32 word(u32 a) { return mem16(C.ram, a & C.mask & ~1u); }
static void ld_reg(int g, int n) { if (g < 16) LDL(g * 4, 13, n); else LDL((g - 16) * 4, 14, n); }
static void st_reg(int m, int g) { if (g < 16) STL(m, g * 4, 13); else STL(m, (g - 16) * 4, 14); }

/* which flags an instruction writes and reads: 1 Z, 2 N, 4 C */
static int writes(u32 op) {
	static const u8 w[64] = { 7,7,7,0, 7,7,7,0, 7,3,3,3,3,1,3,3, 3,3,3,0,0,0,7,7, 7,7,7,7,7,7,7,7, 3,3,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,3,3, 3,0,0,0,0,0,3,0 };
	int k = op >> 10; if (cpu->dsp) { if (k == 32 || k == 63) return 7; if (k == 42 || k == 48) return 3; if (k == 62) return 0; }
	return w[k];
}
static int reads(u32 op) { int k = op >> 10; if (k == 1 || k == 5) return 4; if (k == 52 || k == 53) return (op & 3 ? 1 : 0) | (op & 12 ? op & 16 ? 2 : 4 : 0); return 0; }
/* a load through register g: does it read the register with the flags? Some unpackers take the carry from there */
static int asks_flags(int g) { const u32 w = cpu->dsp ? 0xF1A100 : 0xF02100; return (cpu->r[cpu->bank + g] & 0xFFFFFC) == w || likely >> g & 1 && (seems[g] & 0xFFFFFC) == w; }
/* may anybody look at these flags from a on? */
static int live(u32 a, int f, int deep) {
	for (int i = 0; i < 14; i++) {
		if (a > C.mask) return 1;
		u32 op = word(a), k = op >> 10; if (reads(op) & f || k == 41 && asks_flags(op >> 5 & 31)) return 1;
		a += k == 38 ? 6 : 2;
		if (k == 52) return 1;
		if (k == 53) {
			if (reads(word(a)) & f || word(a) >> 10 == 41 && asks_flags(word(a) >> 5 & 31)) return 1; f &= ~writes(word(a)); if (!f) return 0;
			if ((op & 31) == 0) { a = a + ((s32)(op << 22) >> 27) * 2; if (++deep > 3) return 1; continue; }
			if (deep >= 3 || live(a + ((s32)(op << 22) >> 27) * 2, f, deep + 1)) return 1;
			continue;
		}
		f &= ~writes(op); if (!f) return 0;
	}
	return 1;
}
/* the flags have to be in memory from here on, where the program goes on at a */
static void flags_out(u32 a) {
	if (zd && live(a, 1, 0)) STL(zh, RJ_FZ, 8), zd = 0;
	if (nd && live(a, 2, 0)) STL(nh, RJ_FN, 8), nd = 0;
}
static void touch(int h) {               /* host register h gets another value */
	if (zh == h) { if (live(end, 1, 0)) { if (nh == 7 && zh != 7) { if (nd) STL(7, RJ_FN, 8); nh = -1; nd = 0; } MOV(h, 7); if (nh == h) nh = 7; zh = 7; } else { zh = -1; zd = 0; } }
	if (nh == h) { if (live(end, 2, 0)) { if (zh == 7) { if (zd) STL(7, RJ_FZ, 8); zh = -1; zd = 0; } MOV(h, 7); nh = 7; } else { nh = -1; nd = 0; } }
}
static int locked;                       /* bits: in use by this instruction */
static int have(int g) { for (int i = 0; i < 4; i++) if (guest[i] == g) return i; return -1; }
static int room(void) {
	int b = -1; for (int i = 0; i < 4; i++) if (!(locked >> i & 1) && (b < 0 || (guest[i] < 0 && guest[b] >= 0) || (guest[i] < 0) == (guest[b] < 0) && age[i] < age[b])) b = i;
	touch(pool_reg[b]); guest[b] = -1; return b;
}
static void lock(int i) { locked |= 1 << i; age[i] = ++clock_; if (clock_ == 255) { clock_ = 0; memset(age, 0, 4); } }
static int use(int g) {                  /* the host register that has g */
	int i = have(g);
	if (i < 0) { i = room(); if (known >> g & 1 && (s32)value[g] >= -128 && (s32)value[g] < 128) MOVI(value[g], pool_reg[i]); else ld_reg(g, pool_reg[i]); guest[i] = g; }
	lock(i); return pool_reg[i];
}
static void moved(int g) { int i = have(HOST + g); if (i >= 0) guest[i] = -1; }
static int def(int g) {                  /* one that will get g */
	moved(g);
	int i = have(g); if (i < 0) { i = room(); guest[i] = g; } else touch(pool_reg[i]);
	lock(i); return pool_reg[i];
}
static int change(int g) { moved(g); int h = use(g); touch(h); return h; }
static void store(int g) { st_reg(pool_reg[have(g)], g); }
static void result(int g, int f) {       /* g is done and sets Z and N */
	int h = pool_reg[have(g)]; st_reg(h, g);
	if (f & 1) zh = h, zd = 1; if (f & 2) nh = h, nd = 1;
}
/* before an instruction that writes flags: nobody wants the old ones any more */
static void flags_end(int f) { if (f & 1) zh = -1, zd = 0; if (f & 2) nh = -1, nd = 0; if (f & 4) ct = 0; }
static void carry(int invert) { if (!live(end, 4, 0)) return; MOVT(0); if (invert) XORI0(1); STL(0, RJ_FC, 8); ct = !invert; }
static void time_out(void) { while (spent) { int n = spent > 127 ? 127 : spent; ADDI(-n, 11); spent -= n; } }
static void go(u8 *to) { constant((u32)(uintptr_t)to, 3); JSR(3); }

/* leaves the block for offset a */
static u16 *start; static u32 start_at;
static void leave_for(u32 a, int wait) {
	time_out();
	if (a > C.mask) { constant((C.base + a) & 0xFFFFFF, 0); STL(0, RJ_PC, 8); constant((u32)(uintptr_t)rj_out, 3); JMP(3); NOP(); return; }
	constant((u32)(uintptr_t)(rj_now.map + (a >> 1)), 0);
	if (wait) { constant((u32)(uintptr_t)rj_wait, 3); JMP(3); NOP(); return; }
	CMPPL(11); SKIP_F(f);
	if (a == start_at && o - start < 2000) { E(0xA000 | ((start - o - 2) & 0xFFF)); NOP(); }
	else { E(0x6002 | 3 << 8 | 0 << 4); JMP(3); NOP(); }
	HERE(f); constant((u32)(uintptr_t)rj_leave, 3); JMP(3); NOP();
}
static void mark(u32 pc) { site[sites].at = o; site[sites++].pc = pc; }

/* ---- one instruction. behind: where it goes on, if it is a jump's, else 0. 0: done */
static void shift(int h, int by) {       /* to the left, or by < 0 to the right */
	int l = by > 0, n = l ? by : -by; static const u16 left[17] = { 0, 0x4000, 0x4008, 0, 0, 0, 0, 0, 0x4018, 0, 0, 0, 0, 0, 0, 0, 0x4028 }, right[17] = { 0, 0x4001, 0x4009, 0, 0, 0, 0, 0, 0x4019, 0, 0, 0, 0, 0, 0, 0, 0x4029 };
	if (!n) return;
	if (n < 17 && left[n]) E((l ? left[n] : right[n]) | h << 8);
	else if (n == 4 || n == 3) { E((l ? 0x4008 : 0x4009) | h << 8); E((n == 4 ? l ? 0x4008 : 0x4009 : l ? 0x4000 : 0x4001) | h << 8); }
	else { MOVI(by, 0); SHLD(0, h); }
}
static u32 host(u32 a) { return (u32)(uintptr_t)(cpu->ram + (((a & 0xFFFFFF) - cpu->base) & ~3u)); }
static int local(u32 a) { return (a & 0xFFFFFF) - cpu->base <= cpu->mask; }
/* r0 = the address of a load or store: register g and an offset, or two registers. 1: it is known, in *a */
static int address(int g, int g2, u32 off, u32 *a) {
	if (known >> g & 1 && (g2 < 0 || known >> g2 & 1)) { *a = value[g] + (g2 < 0 ? off : value[g2]); return 1; }
	if (g2 >= 0) { int x = use(g), y = use(g2); MOV(x, 0); ADD(y, 0); return 0; }
	int x = use(g); MOV(x, 0); if (off) { if (off < 128) ADDI(off, 0); else { constant(off, 1); ADD(1, 0); } }
	return 0;
}
static void flags_all(void) { if (zd) STL(zh, RJ_FZ, 8), zd = 0; if (nd) STL(nh, RJ_FN, 8), nd = 0; }
static void guard(void) {                /* T: as expected */
	E(0x8901); stub[stubs].at = o; E(0xA000); NOP();
	stub[stubs].pc = at; stub[stubs].spent = spent - 1; stub[stubs].z = zd && live(at, 1, 0) ? zh : -1; stub[stubs++].n = nd && live(at, 2, 0) ? nh : -1;
}
static void stubs_out(void) {
	for (int i = 0; i < stubs; i++) {
		if (lits && (o - lit_first > 250 || lits > 100)) pool(1);
		*stub[i].at |= (o - stub[i].at - 2) & 0xFFF;
		if (stub[i].z >= 0) STL(stub[i].z, RJ_FZ, 8); if (stub[i].n >= 0) STL(stub[i].n, RJ_FN, 8); if (stub[i].spent) ADDI(-stub[i].spent, 11);
		constant(C.base + stub[i].pc, 0); constant((u32)(uintptr_t)rj_deopt, 3); JMP(3); STL(0, RJ_PC, 8);
	}
	stubs = 0;
}
#define LDXL(m, n) E(0x000E | (n) << 8 | (m) << 4)       /* @(r0,m) */
/* 1: done with a guess where it leads to */
static int guess(int d, int g, int g2, u32 off, int size) {
	if (in_slot || size > 4 || unsure[C.s][at >> 1] || !(likely >> g & 1) || g2 >= 0 && !(likely >> g2 & 1)) return 0;
	const u32 a = seems[g] + (g2 >= 0 ? seems[g2] : off), b = g2 >= 0 ? a : seems[g]; const int main = a < RAM_SIZE - 256 && b < RAM_SIZE - 256, own = local(a) && local(b); int h;
	if (!main && !own) return 0;
	if (size == 4 ? (a | b) & 3 : own) return 0;
	if (size < 4) {
		if (off || size == 2 && a & 1) return 0;
		int x = use(g); if (g2 >= 0) return 0;
		constant(size == 1 ? 0xFFE00000 : 0xFFE00001, 1); TST(1, x); guard(); spent += COST_LOAD; MOV(x, 0); if (size == 1) XORI0(1);
		h = def(d); E((size == 1 ? 0x000C : 0x000D) | h << 8 | 10 << 4); if (size == 1) EXTUB(h, h); else EXTUW(h, h); store(d); return 1;
	}
	if (g2 >= 0) {
		int x = use(g), y = use(g2); MOV(x, 0); ADD(y, 0);
		if (main) { TST(9, 0); guard(); spent += COST_LOAD; h = def(d); LDXL(10, h); }
		else { constant(cpu->base, 1); SUB(1, 0); constant(~cpu->mask | 3, 1); TST(1, 0); guard(); constant((u32)(uintptr_t)cpu->ram, 1); h = def(d); LDXL(1, h); }
	} else {
		int i = have(HOST + g), hp;
		if (i >= 0) { hp = pool_reg[i]; lock(i); }
		else {
			int x = use(g); i = room(); lock(i); hp = pool_reg[i];
			if (main) { TST(9, x); guard(); MOV(x, hp); ADD(10, hp); }
			else { MOV(x, hp); constant(cpu->base, 1); SUB(1, hp); constant(~cpu->mask | 3, 1); TST(1, hp); guard(); constant((u32)(uintptr_t)cpu->ram, 1); ADD(1, hp); }
			guest[i] = HOST + g;
		}
		if (main) spent += COST_LOAD;
		if (off > 60) { MOV(hp, 0); ADDI(off > 127 ? 127 : off, 0); if (off > 127) ADDI(off - 127, 0); hp = 0; off = 0; }
		h = def(d); LDL(off, hp, h);
	}
	SWAPW(h, h); store(d); return 1;
}
static void load(int d, int g, int g2, u32 off, int size) {
	u32 a; if (!(known >> g & 1 && (g2 < 0 || known >> g2 & 1)) && guess(d, g, g2, off, size)) return;
	int k = address(g, g2, off, &a);
	if (k && local(a) && size < 8) { int h = def(d); constant(host(a), 0); E(0x6002 | h << 8); SWAPW(h, h); store(d); return; }
	if (k && (a & 0xFFFFFF) < RAM_SIZE && size == 4) { int h = def(d); constant((u32)(uintptr_t)(jag_ram + (a & 0x1FFFFC)), 0); E(0x6002 | h << 8); SWAPW(h, h); store(d); spent += COST_LOAD; return; }
	if (k) { constant(a, 0); if (a & 0x800000) flags_all(); }
	time_out(); go(size == 4 ? h_ld32[D] : size == 2 ? h_ld16[D] : size == 1 ? h_ld8[D] : h_ldp[D]); NOP();
	int h = def(d); MOV(0, h); store(d);
}
static void save(int d, int g, int g2, u32 off, int size, u32 behind) {
	u32 a; int v = use(d), k = address(g, g2, off, &a);
	if (k) constant(a, 0);
	if (k && size == 4) {
		const u32 w = a & 0xFFFFFC;
		if (local(w)) { const u32 i = (w - cpu->base) >> 2; if (!words[D][i] && !asked[D][i]) { plain[D][i] = 1; SWAPW(v, 1); constant(host(a), 0); E(0x2002 | 1 << 4); return; } }
		else if (D && (w == 0xF1A148 || w == 0xF1A14C)) { constant((u32)(uintptr_t)&jer[(w & 0xFFFF) / 2 + 1], 0); E(0x2001 | v << 4); spent += COST_STORE; return; }
	}
	time_out(); flags_out(end);
	if (size < 4) { constant((u32)(uintptr_t)(size == 2 ? h_st16[D] : h_st8[D]), 3); JSR(3); if (size == 2) EXTUW(v, 1); else EXTUB(v, 1); }
	else { go(size == 8 ? h_stp[D] : h_st32[D]); MOV(v, 1); }
	mark(behind ? behind : C.base + end);
}
static void by_c(u32 op, u32 behind) {   /* the interpreter does it */
	int w = writes(op);
	time_out(); flags_end(w); flags_out(end); constant(op, 0); go(h_do[D]); NOP();
	ct = 0; moved(op & 31); int i = have(op & 31); if (i >= 0) { touch(pool_reg[i]); guest[i] = -1; }
}
static void instruction(u32 op, u32 behind) {
	int k = op >> 10, s = op >> 5 & 31, d = op & 31, w = writes(op), q = s ? s : 32; u32 kn = known; const int needs_c = w & 4 && live(end, 4, 0);
	locked = 0; known &= ~(1u << d);
	const int dk = kn >> d & 1, sk = kn >> s & 1; const u32 dv = value[d], sv = value[s];
	int a, b;
	if (k != 1 && k != 5) ct = 0;
	switch (k) {
	case 0: known |= 0; a = use(s); flags_end(7); b = change(d); if (needs_c) { CLRT(); if (a == b) { MOV(a, 0); a = 0; } ADDC(a, b); } else ADD(a, b); result(d, 3); if (needs_c) carry(0); break;
	case 1: a = use(s); flags_end(3); b = change(d); if (!ct) { LDL(RJ_FC, 8, 0); CMPPL(0); } ct = 0; if (a == b) { MOV(a, 0); a = 0; } ADDC(a, b); result(d, 3); carry(0); break;
	case 2: flags_end(7); b = change(d); if (needs_c) { MOVI(q, 0); CLRT(); ADDC(0, b); } else ADDI(q, b); result(d, 3); if (needs_c) carry(0); if (dk) known |= 1u << d, value[d] = dv + q; break;
	case 3: b = change(d); ADDI(q, b); store(d); if (dk) known |= 1u << d, value[d] = dv + q; break;
	case 4: a = use(s); flags_end(7); b = change(d); if (needs_c) { CMPHI(b, a); } if (a == b) { if (needs_c) { MOVT(0); STL(0, RJ_FC, 8); } MOVI(0, b); } else { SUB(a, b); if (needs_c) carry(0); } result(d, 3); break;
	case 5: a = use(s); flags_end(3); b = change(d); if (!ct) { LDL(RJ_FC, 8, 0); CMPPL(0); } ct = 0; if (a == b) { MOV(a, 0); a = 0; } SUBC(a, b); result(d, 3); carry(0); break;
	case 6: flags_end(7); b = change(d); if (needs_c) { MOVI(q, 0); CMPHI(b, 0); } ADDI(-q, b); result(d, 3); if (needs_c) carry(0); if (dk) known |= 1u << d, value[d] = dv - q; break;
	case 7: b = change(d); ADDI(-q, b); store(d); if (dk) known |= 1u << d, value[d] = dv - q; break;
	case 8: flags_end(7); b = change(d); if (needs_c) TST(b, b); NEG(b, b); if (needs_c) carry(1); result(d, 3); break;
	case 9: a = use(s); flags_end(3); b = change(d); AND(a, b); result(d, 3); break;
	case 10: a = use(s); flags_end(3); b = change(d); OR(a, b); result(d, 3); break;
	case 11: a = use(s); flags_end(3); b = change(d); XOR(a, b); result(d, 3); break;
	case 12: flags_end(3); b = change(d); NOT(b, b); result(d, 3); break;
	case 13: b = use(d); if (nh == 7) { if (nd && live(end, 2, 0)) STL(7, RJ_FN, 8); nh = -1; nd = 0; } flags_end(1);
		constant(1u << s, 7); AND(b, 7); zh = 7; zd = 1; known = kn; break;
	case 14: flags_end(3); b = change(d); if (s < 7) { MOVI(1 << s, 0); } else constant(1u << s, 0); OR(0, b); result(d, 3); break;
	case 15: flags_end(3); b = change(d); constant(~(1u << s), 0); AND(0, b); result(d, 3); break;
	case 16: case 17: a = use(s); b = use(d); flags_end(3); touch(b); if (k == 16) MULUW(a, b); else MULSW(a, b); STSMACL(b); result(d, 3); break;
	case 18: a = use(s); b = use(d); if (nh == 7 || zh == 7) flags_end(3); flags_end(3); MULSW(a, b); STSMACL(7); STL(7, RJ_ACC, 8); if (D) { MOV(7, 0); SHLL(0); SUBC(0, 0); STL(0, RJ_ACC + 4, 8); }
		zh = nh = 7; zd = nd = 1; known = kn; break;
	case 19: b = def(d); LDL(RJ_ACC, 8, b); store(d); break;
	case 20: a = use(s); b = use(d); MULSW(a, b); LDL(RJ_ACC, 8, 0); STSMACL(1);
		if (!D) { ADD(1, 0); STL(0, RJ_ACC, 8); } else { MOV(1, 2); LDL(RJ_ACC + 4, 8, 3); SHLL(2); SUBC(2, 2); CLRT(); ADDC(1, 0); ADDC(2, 3); STL(0, RJ_ACC, 8); STL(3, RJ_ACC + 4, 8); }
		known = kn; break;
	case 22: flags_end(7); b = change(d); if (needs_c) { MOV(b, 0); SHLL(0); MOVT(0); STL(0, RJ_FC, 8); } CMPPZ(b); { SKIP_T(f); NEG(b, b); HERE(f); } result(d, 3); break;
	case 23: case 26: if (needs_c) { by_c(op, behind); break; }
		a = use(s); flags_end(7); b = change(d); { int c = a; if (a == b) { MOV(a, 2); c = 2; }
		MOV(c, 0); ADDI(31, 0); MOVI(63, 1); CMPHI(1, 0); SKIP_T(f); NEG(c, 0); if (k == 23) SHLD(0, b); else {
			/* to the left without sign, to the right with it: SHAD does both */ SHAD(0, b); }
		E(0xA000); u16 *over = o - 1; NOP(); HERE(f);
		if (k == 23) MOVI(0, b); else { CMPPZ(c); SKIP_T(g); MOVI(0, b); HERE(g); /* far to the right: only the sign is left */ CMPPZ(c); SKIP_F(h); MOVI(-31, 0); SHAD(0, b); HERE(h); }
		*over |= (o - over - 2) & 0xFFF; } result(d, 3); break;
	case 24: flags_end(7); b = change(d); if (needs_c) { MOV(b, 0); SHLL(0); MOVT(0); STL(0, RJ_FC, 8); } if (!s) MOVI(0, b); else shift(b, 32 - s); result(d, 3); if (dk) known |= 1u << d, value[d] = s ? dv << (32 - s) : 0; break;
	case 25: flags_end(7); b = change(d); if (needs_c) { MOV(b, 0); SHLR(0); MOVT(0); STL(0, RJ_FC, 8); } if (!s) MOVI(0, b); else shift(b, -s); result(d, 3); if (dk) known |= 1u << d, value[d] = s ? dv >> s : 0; break;
	case 27: flags_end(7); b = change(d); if (needs_c) { MOV(b, 0); SHLR(0); MOVT(0); STL(0, RJ_FC, 8); } if (s == 1) E(0x4021 | b << 8); else { MOVI(-(s ? s : 31), 0); SHAD(0, b); } result(d, 3); break;
	case 28: a = use(s); flags_end(7); b = change(d); if (needs_c) { MOV(b, 0); SHLL(0); MOVT(0); STL(0, RJ_FC, 8); }
		MOV(a, 0); ANDI0(31); NEG(0, 1); MOV(b, 2); SHLD(1, 2); NEG(0, 0); ADDI(32, 0); ANDI0(31); SHLD(0, b); OR(2, b); result(d, 3); break;
	case 29: flags_end(7); b = change(d); if (needs_c) { MOV(b, 0); SHLL(0); MOVT(0); STL(0, RJ_FC, 8); }
		if (s == 16) SWAPW(b, b); else if (s == 1) E(0x4005 | b << 8); else if (s == 31) E(0x4004 | b << 8); else if (s) { MOV(b, 2); MOVI(-s, 0); SHLD(0, 2); ADDI(32, 0); SHLD(0, b); OR(2, b); } result(d, 3); break;
	case 30: a = use(s); b = use(d); flags_end(7); if (needs_c) { CMPHI(b, a); } MOV(b, 7); SUB(a, 7); if (needs_c) carry(0); zh = nh = 7; zd = nd = 1; known = kn; break;
	case 31: b = use(d); flags_end(7); { s32 i = (s32)(s << 27) >> 27; if (needs_c) { MOVI(i, 0); CMPHI(b, 0); } MOV(b, 7); ADDI(-i, 7); if (needs_c) carry(0); } zh = nh = 7; zd = nd = 1; known = kn; break;
	case 32: flags_end(w); b = change(d);
		if (D) { if (needs_c) { MOVI(q, 0); CMPHI(b, 0); MOVT(0); STL(0, RJ_FC, 8); } MOV(b, 1); ADDI(-q, 1); LDL(RJ_MOD, 8, 0); AND(0, b); NOT(0, 0); AND(0, 1); OR(1, b); }
		else { EXTUB(b, 0); CMPEQ(b, 0); SKIP_T(f); CMPPZ(b); MOVT(b); NEG(b, b); EXTUB(b, b); HERE(f); }
		result(d, 3); break;
	case 33: flags_end(3); b = change(d);
		if (D) { EXTSW(b, 0); CMPEQ(b, 0); SKIP_T(f); CMPPZ(b); constant(32767, b); SKIP_T(g); NOT(b, b); HERE(g); HERE(f); }
		else { EXTUW(b, 0); CMPEQ(b, 0); SKIP_T(f); CMPPZ(b); MOVT(b); NEG(b, b); EXTUW(b, b); HERE(f); }
		result(d, 3); break;
	case 34: if (s == d) { known = kn; break; } a = use(s); b = def(d); MOV(a, b); store(d); if (sk) known |= 1u << d, value[d] = sv; break;
	case 35: b = def(d); MOVI(s, b); store(d); known |= 1u << d; value[d] = s; break;
	case 36: a = use(s); constant((u32)(uintptr_t)&cpu->r[(cpu->bank ^ 32) + d], 0); E(0x2002 | a << 4); known = kn; break;
	case 37: b = def(d); constant((u32)(uintptr_t)&cpu->r[(cpu->bank ^ 32) + s], 0); E(0x6002 | b << 8); store(d); break;
	case 38: { u32 v = word(at + 2) | word(at + 4) << 16; b = def(d); constant(v, b); store(d); known |= 1u << d; value[d] = v; break; }
	case 39: known = kn; load(d, s, -1, 0, 1); known &= ~(1u << d); break;
	case 40: known = kn; load(d, s, -1, 0, 2); known &= ~(1u << d); break;
	case 41: known = kn; if (asks_flags(s)) flags_all(); load(d, s, -1, 0, 4); known &= ~(1u << d); break;
	case 42: if (D) { by_c(op, behind); break; } known = kn; load(d, s, -1, 0, 8); known &= ~(1u << d); break;
	case 43: known = kn; load(d, 14, -1, q * 4, 4); known &= ~(1u << d); break;
	case 44: known = kn; load(d, 15, -1, q * 4, 4); known &= ~(1u << d); break;
	case 45: known = kn; save(d, s, -1, 0, 1, behind); break;
	case 46: known = kn; save(d, s, -1, 0, 2, behind); break;
	case 47: known = kn; save(d, s, -1, 0, 4, behind); break;
	case 48: if (D) { by_c(op, behind); break; } known = kn; save(d, s, -1, 0, 8, behind); break;
	case 49: known = kn; save(d, 14, -1, q * 4, 4, behind); break;
	case 50: known = kn; save(d, 15, -1, q * 4, 4, behind); break;
	case 51: b = def(d); constant(C.base + at, b); store(d); known |= 1u << d; value[d] = C.base + at; break;
	case 58: known = kn; load(d, 14, s, 0, 4); known &= ~(1u << d); break;
	case 59: known = kn; load(d, 15, s, 0, 4); known &= ~(1u << d); break;
	case 60: known = kn; save(d, 14, s, 0, 4, behind); break;
	case 61: known = kn; save(d, 15, s, 0, 4, behind); break;
	case 21: a = use(s); b = change(d); MOV(a, 1); go(rj_divide); MOV(b, 0); MOV(0, b); ADDI(-8, 11); store(d); break;
	case 54: case 55: case 56: by_c(op, behind); break;
	case 62: if (!D) by_c(op, behind); else known = kn; break;
	case 63: if (D) { flags_end(7); b = change(d); MOVI(q, 1); if (needs_c) { CLRT(); ADDC(b, 1); MOVT(0); STL(0, RJ_FC, 8); } else ADD(b, 1); LDL(RJ_MOD, 8, 0); AND(0, b); NOT(0, 0); AND(0, 1); OR(1, b); result(d, 3); break; }
		b = change(d);
		if (!s) { MOV(b, 2); shift(2, -10); constant(0xF000, 1); AND(1, 2); MOV(b, 3); shift(3, -5); constant(0xF00, 1); AND(1, 3); OR(3, 2); }
		else { constant(0xF000, 2); AND(b, 2); shift(2, 10); constant(0xF00, 1); AND(b, 1); shift(1, 5); OR(1, 2); }
		EXTUB(b, b); OR(2, b);
		store(d); break;
	default: known = kn; break;
	}
}
/* ---- a block */
/* the values that the registers seem to have, after an instruction */
static void imagine(u32 op) {
	int k = op >> 10, s = op >> 5 & 31, d = op & 31, q = s ? s : 32; u32 v; const u32 ok = likely >> d & 1, both = ok && likely >> s & 1;
	switch (k) {
	case 0: v = seems[d] + seems[s]; if (!both) goto no; break;
	case 2: case 3: v = seems[d] + q; if (!ok) goto no; break;
	case 4: v = seems[d] - seems[s]; if (!both) goto no; break;
	case 6: case 7: v = seems[d] - q; if (!ok) goto no; break;
	case 34: v = seems[s]; if (!(likely >> s & 1)) goto no; break;
	case 35: v = s; break;
	case 38: v = word(at + 2) | word(at + 4) << 16; break;
	case 51: v = C.base + at; break;
	case 13: case 18: case 20: case 30: case 31: case 36: case 45: case 46: case 47: case 49: case 50: case 57: case 60: case 61: return;
	case 48: if (!D) return; goto no;
	default: no: likely &= ~(1u << d); return;
	}
	likely |= 1u << d; seems[d] = v;
}
static void forget_all(void) { memset(guest, -1, sizeof guest); zh = nh = -1; zd = nd = ct = 0; known = 0; stubs = 0; in_slot = 0; likely = ~0u; memcpy(seems, cpu->r + cpu->bank, 128); }
static void flush_code(void) {
	rj_stats.flushes++; o = code; blocks = sites = 0; source_n = 0; memset(first, -1, 6 * 4096 * 2); memset(words_far, 0, sizeof words_far); livings[2] = 0; memset(words[0], 0, 1024); memset(words[1], 0, 2048); livings[0] = livings[1] = 0; memset(plain, 0, sizeof plain); clash = 0;
	for (int i = 0; i < 6 * 4096; i++) map[i] = (u32)(uintptr_t)rj_miss;
}
static void count(Block *b, int by) { for (int i = b->from >> 2; i <= (b->from + b->words * 2 - 1) >> 2; i++) words[b->dsp][i] += by; }
static void alive(Block *b) {
	for (int i = b->from >> 2; i <= (b->from + b->words * 2 - 1) >> 2; i++) if (plain[b->dsp][i]) asked[b->dsp][i] = clash = 1;
	if (b->dsp == 2 && C.base < RAM_SIZE) for (u32 i = (C.base + b->from) >> 8; i <= (C.base + b->from + b->words * 2 - 1) >> 8; i++) cpu_code[i] |= 2;
	b->live = 1; count(b, 1); living[b->dsp][livings[b->dsp]++] = b - block; }
/* n words of a program: the same still? */
static int same(const u16 *a, const u16 *b, u32 n) {
	if (((uintptr_t)a ^ (uintptr_t)b) & 2) { for (; n; n--) if (*a++ != *b++) return 0; return 1; }
	if ((uintptr_t)a & 2) { if (*a++ != *b++) return 0; n--; }
	const a32 *x = (const a32 *)a, *y = (const a32 *)b;
	for (; n >= 8; n -= 8, x += 4, y += 4) if ((x[0] ^ y[0]) | (x[1] ^ y[1]) | (x[2] ^ y[2]) | (x[3] ^ y[3])) return 0;
	for (; n >= 2; n -= 2) if (*x++ != *y++) return 0;
	return !n || *(const u16 *)x == *(const u16 *)y;
}
static u16 *translate_(Risc *p, u32 a) {
	cpu = p; D = p->dsp;
	s16 *f = FIRST(C.s, p->bank) + (a >> 1);
	for (int i = *f, before = -1; i >= 0; before = i, i = block[i].next) { Block *b = &block[i]; if (b->words && same((const u16 *)(C.ram + b->from), source + b->source, b->words)) {
		if (before >= 0) { block[before].next = b->next; b->next = *f; *f = i; }      /* most likely the next time, too */
		if (!b->live && livings[C.s] < BLOCKS) { alive(b); rj_stats.revived++; } if (b->live) { rj_now.map[a >> 1] = (u32)(uintptr_t)b->code; return b->code; } } }
	if (o > top - 8192 || blocks == BLOCKS || source_n > SOURCE - 200 || sites > SITES - 200) flush_code();
	if ((uintptr_t)o & 2) o++; while ((uintptr_t)o & 31) o++;
	start = o; start_at = at = a; spent = 0; lits = 0; forget_all(); u32 from = a; int n = 0, done = 0;
	if (C.s < 2 && circle[C.s][a >> 1]) {
		MOVI(127, 0); E(0x3007 | 11 << 8 | 0 << 4); E(0x8901); E(0xA000); u16 *little = o - 1; NOP();      /* not much left: not worth asking */
		constant((u32)(uintptr_t)&rj_probe[C.s], 0); LDL(0, 0, 1); ADDI(-1, 1); CMPPZ(1); SKIP_F(f); STL(1, 0, 0); E(0xA000); u16 *over = o - 1; NOP(); HERE(f);
		constant(C.base + a, 0); STL(0, RJ_PC, 8); constant((u32)(uintptr_t)rj_ask, 3); JMP(3); NOP(); *over |= (o - over - 2) & 0xFFF; *little |= (o - little - 2) & 0xFFF; }
	while (!done) {
		u32 op = word(at), k = op >> 10; end = at + (k == 38 ? 6 : 2);
		if (end > C.mask - 4 || n >= LONGEST) { flags_out(at); leave_for(at, 0); break; }
		if (lits && (o - lit_first > 250 || lits > 100)) pool(1);
		n++; spent++; if (k == 38) spent += 2;
		if (k == 47 && likely >> (op >> 5 & 31) & 1 && (seems[op >> 5 & 31] & 0xFFFFFF) == (p->dsp ? 0xF1A114 : 0xF02114)) n = LONGEST;      /* it stops itself here, and behind may be data */
		if (k != 52 && k != 53) { instruction(op, 0); imagine(op); at = end; continue; }
		/* a jump. The instruction behind it belongs to it if it is taken, and to what follows if not */
		int cc = op & 31, s = op >> 5 & 31; u16 *no[4]; int nos = 0; const u32 slot = word(end); const int sk = slot >> 10;
		if ((cc & 3) == 3 || (cc & 12) == 12) { at = end; continue; }       /* never */
		locked = 0;
		if (cc & 12 && !(cc & 16)) {
			if (ct) { no[nos++] = o; E(cc & 4 ? 0x8900 : 0x8B00); }
			else { LDL(RJ_FC, 8, 0); TST(0, 0); no[nos++] = o; E(cc & 4 ? 0x8B00 : 0x8900); }
		}
		ct = 0;
		if (cc & 12 && cc & 16) { int h = nh; if (h < 0) { LDL(RJ_FN, 8, 0); h = 0; } CMPPZ(h); no[nos++] = o; E(cc & 4 ? 0x8B00 : 0x8900); }
		if (cc & 3) { int h = zh; if (h < 0) { LDL(RJ_FZ, 8, 0); h = 0; } TST(h, h); no[nos++] = o; E(cc & 1 ? 0x8900 : 0x8B00); }
		/* taken */
		s16 g[4]; memcpy(g, guest, sizeof g); const int z = zh, nn = nh, zdd = zd, ndd = nd, sp = spent; const u32 kn = known; u32 kv = value[slot & 31];
		u32 to = 0; const u32 here = at, next = end; int dynamic = 0, wait = 0;
		if (k == 53) to = (next + ((s32)(op << 22) >> 27) * 2) & 0xFFFFFF;
		else if (known >> s & 1) to = ((value[s] & 0xFFFFFE) - C.base) & 0xFFFFFF;
		else { int h = use(s); constant(0xFFFFFE, 0); AND(h, 0); STL(0, RJ_PC, 8); dynamic = 1; }
		if (!dynamic && to <= here && risc_waits(p, C.base + to, C.base + here)) { wait = 1; if (to < from) from = to; }
		spent += sk == 38 ? 4 : 2; at = next; end = next + (sk == 38 ? 6 : 2);
		/* flags have to live on where it goes to */
		const u32 behind = end; end = dynamic || to > C.mask ? C.mask + 1 : to;
		in_slot = 1; if (sk != 52 && sk != 53) instruction(slot, dynamic ? 3 : ((C.base + to) & 0xFFFFFF) << 2 | 1);
		end = behind; in_slot = 0;
		if (dynamic) { flags_all();
			if (!nos && here == a && slot >> 10 == 57 && ((p->r[p->bank + s] & 0xFFFFFE) - C.base) == a) {      /* jumps to itself, until an interrupt comes */
				const int left = spent; LDL(RJ_PC, 8, 1); constant(C.base + a, 0); CMPEQ(0, 1); SKIP_F(f); leave_for(a, 1); HERE(f); spent = left; }
			time_out(); constant((u32)(uintptr_t)rj_go, 3); JMP(3); NOP(); }
		else { flags_out(to); leave_for(to, wait); }
		if (!nos) { at = end; done = 1; break; }
		for (int i = 0; i < nos; i++) HERE(no[i]);
		memcpy(guest, g, sizeof g); zh = z; nh = nn; zd = zdd; nd = ndd; spent = sp; known = kn; value[slot & 31] = kv; ct = 0;
		at = next;
	}
	stubs_out(); pool(0);
	Block *b = &block[blocks]; b->pc = a; b->from = from; b->words = (at + 1 - from + 1) >> 1; b->dsp = C.s; b->bank = !!p->bank; b->code = start; if (((from >> 1) ^ source_n) & 1) source_n++; b->source = source_n; b->next = *f; *f = blocks++;
	memcpy(source + source_n, C.ram + from, b->words * 2); source_n += b->words; alive(b);
	rj_stats.blocks++; rj_stats.bytes += (o - start) * 2;
	if (o > top - 256) { printf("JAG recompiler: a block too long\n"); abort(); }
#ifdef __linux__
	__builtin___clear_cache((char *)start, (char *)o);
#else
	icache_sync_range((uintptr_t)start & ~31u, (o - start) * 2 + 32);
#endif
	return (u16 *)(uintptr_t)(rj_now.map[a >> 1] = (u32)(uintptr_t)start);
}
static u16 *translate(Risc *p, u32 a) { u16 *c; while (c = translate_(p, a), clash) flush_code(); return c; }
static void bury(Block *b) { b->live = 0; count(b, -1); u32 *m = MAP(b->dsp, b->bank) + (b->pc >> 1); if (*m == (u32)(uintptr_t)b->code) *m = (u32)(uintptr_t)rj_miss; }
void risc_code_changed(Risc *p, u32 a, u32 n) {
	p->idle = 0; if (!map) return;
	const int d = p->dsp; u8 *w = words[d]; u32 i = a >> 2, e = (a + n - 1) >> 2; if (e > p->mask >> 2) e = p->mask >> 2;
	while (i <= e && !w[i]) i++; if (i > e) return;
	changed[d] = 1; rj_stats.kills++;
	for (int k = 0; k < livings[d]; k++) {
		Block *b = &block[living[d][k]]; if (b->from >= a + n || b->from + b->words * 2 <= (a & ~3u)) continue;
		bury(b); living[d][k--] = living[d][--livings[d]];
	}
}
/* the main memory was written, where such code is */
void risc_far_changed(u32 a, u32 e) {
	if (!map || !far_of || e < far.base || a > far.base + far.mask) return;
	a = a < far.base ? 0 : a - far.base; e -= far.base; if (e > far.mask) e = far.mask;
	u32 i = a >> 2; while (i <= e >> 2 && !words_far[i]) i++; if (i > e >> 2) return;
	rj_stats.kills++; far_of->idle = 0;
	for (int k = 0; k < livings[2]; k++) { Block *b = &block[living[2][k]]; if (b->from > e || b->from + b->words * 2 <= (a & ~3u)) continue; bury(b); living[2][k--] = living[2][--livings[2]]; }
}
/* Small programs let the GPU run on when they are done, through addresses where nothing is: FFFF everywhere, which soon changes nothing any more. On to the end of that. */
static void empty(Risc *p) {
	const u32 pc = p->pc & 0xFFFFFF, rom = 0x800000 + jag_rom_size, end = pc >= RAM_SIZE && pc < 0x800000 ? 0x800000 : pc >= rom && pc < 0xDFFF00 ? 0xDFFF00 : 0;
	if (!end || pc & 1 || end - pc < 64) return;
	for (int i = 0; i < 4; i++) risc_step(p);
	int n = (end - p->pc) / 2; if (n > p->left) n = p->left; if (n > 0) { p->pc += n * 2; p->left -= n; }
}
static int go_far(Risc *p) {
	const u32 pc = p->pc & 0xFFFFFF, w = pc & ~0x1FFFu; if (pc & 1) return 0; p->pc = pc;
	if (far_of != p || w != far.base) {
		u32 m = 0x1FFF; u8 *ram;
		if (pc < RAM_SIZE) ram = jag_ram + w; else if (w >= 0x800000 && pc - 0x800000 < jag_rom_size) { ram = jag_rom + (w - 0x800000); if (jag_rom_size - (w - 0x800000) <= m) m = jag_rom_size - (w - 0x800000) - 1; } else return 0;
		for (int k = 0; k < livings[2]; k++) { Block *b = &block[living[2][k]]; b->live = 0; b->words = 0; }
		livings[2] = 0; memset(words_far, 0, sizeof words_far); memset(unsure[2], 0, sizeof unsure[2]); memset(FIRST(2, 0), -1, 2 * 4096 * 2); u32 *t = MAP(2, 0); for (int i = 0; i < 2 * 4096; i++) t[i] = (u32)(uintptr_t)rj_miss;
		far_of = p; far.base = w; far.mask = m; far.ram = ram; far.s = 2; rj_stats.moves++;
	}
	C = far; return pc - w <= C.mask - 12;
}
void risc_jit_reset(void) { far_of = NULL; memset(circle, 0, sizeof circle); memset(find_by, 0, sizeof find_by); memset(probe_by, 0, sizeof probe_by); memset(waits_n, 0, sizeof waits_n); memset(wrong, 0, sizeof wrong); rj_probe[0] = rj_probe[1] = 0; if (map) flush_code(); memset(unsure, 0, sizeof unsure); memset(asked, 0, sizeof asked); }
/* it stands at the beginning of a loop that has waited before */
static void ask(Risc *p) {
	const int d = p->dsp; Wait *w = &waits[d][circle[d][(p->pc - p->base) >> 1] & 15];
	if (risc_still(p, w, run_no)) { rj_probe[d] = probe_by[d] = wrong[d] = 0; rj_stats.circles++; return; }
	if (pair[d] != run_no) { pair[d] = run_no; rj_probe[d] = 1; return; }      /* the next time round tells */
	if (!(++wrong[d] & 31)) { Wait t; if (risc_circles(p, &t) == 2) *w = t; }          /* it may wait with other registers now */
	probe_by[d] = probe_by[d] < 2 ? 2 : probe_by[d] < 64 ? probe_by[d] * 2 : 64; rj_probe[d] = probe_by[d];
}
/* the slice is over: is it a loop that waits, where it is? Now and then a look */
static void find(Risc *p) {
	const int d = p->dsp, left = p->left; if (++find_in[d] < find_by[d]) return;
	find_in[d] = 0; if (!find_by[d]) find_by[d] = 16; p->left = 2000; int found = 0;
	for (int i = 0; i < 100 && RUNS(p) && p->left > 0 && !p->retire; i++) {
		const u32 was = p->pc; risc_step(p); const u32 a = p->pc - p->base;
		if (p->pc >= was || a >= p->mask - 12) continue;
		Wait t; if (circle[d][a >> 1] || p->retire || waits_n[d] == 16 || risc_circles(p, &t) != 2 || t.pc - p->base != a) break;
		waits[d][waits_n[d]] = t; circle[d][a >> 1] = 0x10 | waits_n[d]++; found = 1;
		for (int i = 0; i < blocks; i++) {
			Block *b = &block[i]; if (b->dsp != d || b->pc != a) continue;
			if (b->live) { bury(b); for (int k = 0; k < livings[d]; k++) if (living[d][k] == i) { living[d][k] = living[d][--livings[d]]; break; } }
			b->words = 0;
		}
		break;
	}
	find_by[d] = found ? 16 : find_by[d] < 2048 ? find_by[d] * 2 : 2048;
	p->left = p->idle && p->left <= 0 ? left : left - (2000 - p->left); p->spare = 0;
}
static int prepare(void) {
	map = malloc(6 * 4096 * 4); first = malloc(6 * 4096 * 2); living[2] = malloc(BLOCKS * 2); block = malloc(BLOCKS * sizeof *block); source = malloc(SOURCE * 2); site = malloc(SITES * sizeof *site); living[0] = malloc(BLOCKS * 2); living[1] = malloc(BLOCKS * 2);
#ifdef __linux__
	code = mmap(NULL, CODE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#else
	code = memalign(32, CODE);
#endif
	if (!map || !first || !block || !source || !site || !living[0] || !living[1] || !living[2] || !code) { printf("JAG no memory for the recompiler\n"); abort(); }
	top = code + CODE / 2; flush_code(); return 0;
}

/* ---- called by translated code */
#ifdef OPS                       /* on the PC: how often which way to memory */
static struct { u32 a, n; } way[2][4096]; static void ways(void) { for (int k = 0; k < 2; k++) for (int n = 0; n < 8; n++) { int m = 0; for (int i = 1; i < 4096; i++) if (way[k][i].n > way[k][m].n) m = i; fprintf(stderr, "%s %07X %u\n", k ? "load" : "store", way[k][m].a, way[k][m].n); way[k][m].n = 0; } }
static void seen_way(int k, Risc *p, u32 a, int size) { static int on; if (!on) { on = 1; atexit(ways); } a = (a & 0xFFFFFC) | size << 24; if (local(a)) a &= 0xFFFF000; u32 h = (a >> 2 ^ a >> 13) & 4095; way[k][h].a = a; way[k][h].n++; }
#endif
u32 rj_c_load(Risc *p, u32 a, int size) {
	if (size == 4 && (a & 0xFFFFFC) == (p->dsp ? 0xF1A114 : 0xF02114)) { p->left -= COST_LOAD; return p->ctrl | 0x2000; }
	if (size == 4 && !p->dsp) {          /* what is asked most often */
		const u32 b = a & 0xFFFFFC; if (b == 0xF00004 || b == 0xF02238) { const u32 v = b == 0xF00004 ? tom_beam() : tom_blitter(); p->left -= COST_LOAD; return v; }
	}
	const u32 m = (a & 0xFFFFFF) - 0x800000;
	if (m < jag_rom_size && size < 8) { p->left -= COST_LOAD; return size == 4 ? mem32(jag_rom, m & ~3u) : size == 2 ? mem16(jag_rom, m & ~1u) : jag_rom[m ^ 1]; }
#ifdef OPS
	seen_way(1, p, a, size);
#endif
	int who = p->dsp ? DSP : GPU; u32 v; cpu = p;
	if (size == 8) { p->hidata = bus_r32(a & ~7u, who); v = bus_r32((a & ~7u) + 4, who); }
	else if (local(a)) return mem32(p->ram, ((a & 0xFFFFFF) - p->base) & ~3u);
	else if (size == 4 && who == DSP && (a & 0xFFFFFC) == 0xF1003C) v = jerry_clock();
	else v = size == 4 ? bus_r32(a & ~3u, who) : size == 2 ? bus_r16(a, who) : bus_r8(a, who);
	if (!local(a)) p->left -= COST_LOAD;
	return v;
}
u32 rj_c_store(Risc *p, u32 a, u32 v, int size) {
#ifdef OPS
	cpu = p; seen_way(0, p, a, size);
#endif
	int who = p->dsp ? DSP : GPU; const u32 ret = rj_ret; cpu = p; changed[p->dsp] = 0;
	if (size == 4 && (a & 0xFFFFFC) == (p->dsp ? 0xF1A100 : 0xF02100)) risc_flags(p, v, 1);
	else if (size == 8) { bus_w32(a & ~7u, p->hidata, who); bus_w32((a & ~7u) + 4, v, who); }
	else if (size == 4 || local(a)) bus_w32(a & ~3u, v, who);
	else if (size == 2) bus_w16(a, v, who); else bus_w8(a, v, who);
	if (!local(a)) p->left -= COST_STORE;
	if (!p->retire && !p->recheck && RUNS(p) && p->left > -0x80000 && !changed[p->dsp]) return ret;
	int l = 0, h = sites - 1; while (l < h) { int m = (l + h) >> 1; if ((u32)(uintptr_t)site[m].at < ret) l = m + 1; else h = m; }
	const u32 pc = site[l].pc;
	if (pc & 1) { if (!(pc & 2)) p->pc = pc >> 2; if (p->retire || p->recheck) risc_retire(p); }
	else { p->pc = pc; if (p->retire && !--p->retire) risc_retire(p); }
	return (u32)(uintptr_t)rj_out2;
}
void rj_c_do(Risc *p, u32 op) { risc_execute(p, op); }
u32 rj_c_divide(Risc *p, u32 n, u32 by) { return risc_divide(n, by, p->divc & 1, &p->remain); }

void risc_run(Risc *p, int cycles) {
	p->spare = 0;
	if (!RUNS(p)) { p->left = 0; p->spare = cycles; return; }
	p->left += cycles; if (p->left <= 0) return;
	p->idle = 0; run_no++;
	if (!map) prepare();
	for (int n = 0; n < 8 && p->left > 0 && RUNS(p); n++) {
		risc_irqs(p);
		while (p->left > 0 && RUNS(p)) {
			if (p->retire) { risc_step(p); continue; }
			u32 a = p->pc - p->base;
			if (LIKELY(a <= p->mask - 12)) { C.base = p->base; C.mask = p->mask; C.ram = p->ram; C.s = p->dsp; } else if (go_far(p)) a = p->pc - C.base; else { /* the longest instruction has to fit */
				rj_stats.stepped++; risc_step(p); if (!p->dsp && !p->retire) empty(p); continue; }
			cpu = p; rj_now.base = C.base; rj_now.mask = C.mask - 12; rj_now.map = MAP(C.s, p->bank); rj_idle = (s32 *)&p->idle;
			u16 *c = (u16 *)(uintptr_t)rj_now.map[a >> 1]; if ((u8 *)c == rj_miss) c = translate(p, a & ~1u);
			rj_stats.enters++; rj_enter(p, c);
			if (rj_failed == 2) { rj_failed = 0; ask(p); }
			else if (rj_failed) {             /* a guess was wrong */
				rj_failed = 0; rj_stats.gone++; a = p->pc - C.base; unsure[C.s][a >> 1] = 1; const int d = C.s;
				for (int k = 0; k < livings[d]; k++) { Block *b = &block[living[d][k]]; if (b->from <= a && b->from + b->words * 2 > a) { bury(b); b->words = 0; living[d][k--] = living[d][--livings[d]]; } }
				risc_step(p);
			}
		}
		if (p->left < -0x80000) p->left += 0x100000;
	}
	if (p->left > 0) { p->spare = p->left; p->left = 0; } else if (!p->idle && RUNS(p)) find(p);
}
void risc_stats(void) {
	printf("JAG code: %lu blocks, %lu KB, %lu flushes, %lu revived, %lu kills, %lu stepped, %lu wrong, %lu entered, %lu moves, %lu waits\n", (unsigned long)rj_stats.blocks, (unsigned long)rj_stats.bytes >> 10, (unsigned long)rj_stats.flushes, (unsigned long)rj_stats.revived, (unsigned long)rj_stats.kills, (unsigned long)rj_stats.stepped, (unsigned long)rj_stats.gone, (unsigned long)rj_stats.enters, (unsigned long)rj_stats.moves, (unsigned long)rj_stats.circles);
	rj_stats.revived = rj_stats.kills = rj_stats.gone = rj_stats.stepped = rj_stats.enters = rj_stats.moves = rj_stats.circles = 0;
}
