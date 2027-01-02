/* Translates programs of the GameCube into code of the SH-4.
 *
 * Memory: the MMU has the memory of the GameCube at a fixed distance from its own addresses (J_SHIFT), 0x80000000 as well as
 * 0xC0000000. Nothing is checked. Device registers are not mapped: they raise an exception, jit_fault() does the access in C, and the block
 * is translated again with a call in this place. What goes to the graphics chip is put into our buffer directly.
 *
 * A block follows the program over jumps that are not taken, over fixed ones and into small functions. The registers it uses most have
 * a place in r4-r11 for the whole block; loops stay in registers.
 *
 * The FPU of the SH-4 is fast with floats only, the one of the GameCube always has doubles. So each register is known to hold either a
 * float or a double (cpu.single), and the same for its second value (cpu.pair). A block is made for the kinds it has found when it was
 * translated, and checks that at its entrance. Floats live in fr4-fr15.
 *
 * Conditions: a comparison and the jump behind it become one; the field is only written when somebody reads it later.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>
#include "gc.h"
#include "gx.h"
#include "jit.h"
#include "native.h"
_Static_assert(offsetof(Cpu, f) == C_F && offsetof(Cpu, p1) == C_P1 && offsetof(Cpu, cr) == G_BASE && offsetof(Cpu, lr) == G_BASE + G_LR && offsetof(Cpu, single) == G_BASE + G_SINGLE && offsetof(Cpu, msr) == G_BASE + G_MSR && offsetof(Cpu, pc) == G_BASE + G_PC && offsetof(Cpu, left) == G_BASE + G_LEFT, "jit.h");
void jit_enter(const void *code); void jit_flush_icache(void *at, u32 n); void *jit_code_space(u32 n); void *jit_more_space(u32 *n); void jit_more_back(void *p, u32 n);
extern u8 jit_leave[], jit_unlinked[], jit_jump[], jit_back[], jit_interp[], jit_retag[], jit_step1[], jit_msr[], jit_get[], jit_put1[], jit_put2[], jit_put4[], jit_line[], jit_fifo4[], jit_fifo2[], jit_fifo1[], jit_fifo_row[], jit_divs[], jit_divu[], jit_clz[], jit_mfcr[], jit_time[], jit_sraw[], jit_fit1[], jit_try[];
typedef struct { u32 pc; const void *code; } Place;
static Place tables[2][1 << J_HASH] __attribute__((aligned(32))); Place *jit_table = tables[0];        /* without and with the FPU */
#ifndef CODE_SIZE
#define CODE_SIZE (1536 << 10)
#endif
#ifdef DREAMCAST
#define BLOCKS 6000
#define LINKS 15000
#else
#define BLOCKS 12000
#define LINKS 30000
#endif
#define TIME_COST 60                                /* instructions: a program that asks for the time mostly waits until it is over; so it is over sooner */
#define MOST 64                                     /* instructions in a block */
#define PARTS 8
typedef struct { u32 pc; u16 *code; u32 cs, vs, cp, vp; u16 body, size, link, next, n; u8 mode, parts, dead, loops; u16 back[3]; u16 head, miss[2]; u8 changed; } Block;      /* cs, vs: these registers hold floats or not; cp, vp: have a second value or not. body: from there without the check. back: where its loops look at the time. head: the first of those for the same place, where all go in; miss: the places in it that say where it goes if the kinds are not its own: to the next one. changed: so often registers had to be made fit */
typedef struct { u32 w : 21, n : 11; } Part;
typedef struct { u32 pc; u16 at; } __attribute__((packed)) Where;
typedef struct { u32 *site; u32 ks, ts, kp, tp; u16 next; } Link;
static Block *blocks; static int nblocks; static Link *links; static int nlinks; static u16 heads[4096];
static u16 *code_base, *code_end, *o, *more, *first_end; static u32 more_n; static int more_asked; static int all_void; static u8 line_has[RAM_SIZE >> 8]; static u16 slow_at[8192 + 8];     /* place >> 15 << 2 | what it is */
struct JitStats jit_stats; u32 jit_steps[2048];
#define HEAD(pc) (((pc) >> 2 ^ (pc) >> 14) & 4095)
static Part *part_of(const Block *b) { return (Part *)(((uintptr_t)(b->code + b->size) + 3) & ~(uintptr_t)3); }
static Where *where_of(const Block *b) { return (Where *)(part_of(b) + b->parts); }
#define BIT(r) (1u << (r))
#define BIT6(r) (1ull << (r))

/* ---- what an instruction reads and writes: registers 0-31, and these. fr, fw: registers of the FPU, the second values from 32 on */
enum { LR = 32, CTR, CA, XER, CRS = 40 };
#define CRB(f) (1ull << (CRS + (f)))
#define ALL_CR (0xFFull << CRS)
enum { K_PLAIN, K_JUMP, K_COND, K_RET, K_CTR, K_STEP, K_END, K_MSR, K_GQR };         /* STEP: interpreted, goes on behind; END: interpreted, ends the block */
enum { F_LOAD = 1, F_STORE = 2, F_FPU = 4, F_DOUBLE = 8, F_TEMP = 16, F_LINE = 32 };
typedef struct { u64 r, w, fr, fw; u8 kind, is; } Info;
#define D(op) ((op) >> 21 & 31)
#define A(op) ((op) >> 16 & 31)
#define B(op) ((op) >> 11 & 31)
#define C(op) ((op) >> 6 & 31)
#define IMM(op) ((s32)(s16)(op))
#define X10(op) ((op) >> 1 & 1023)
/* Registers for the system which only keep a value, and where they are from GBR on; -1: another one. Each change between two threads saves and loads them all */
static int kept_at(int n) { const int at = n == 26 || n == 27 ? (int)offsetof(Cpu, srr0) + (n - 26) * 4 : n >= 272 && n < 276 ? (int)offsetof(Cpu, sprg) + (n - 272) * 4 : n >= 912 && n < 920 ? (int)offsetof(Cpu, gqr) + (n - 912) * 4 : -1; return at < 0 ? -1 : at - G_BASE; }
static void about(u32 op, Info *i) {
	int c = op >> 26, d = D(op), a = A(op), b = B(op), x = X10(op); i->r = i->w = i->fr = i->fw = 0; i->kind = K_PLAIN; i->is = 0;
	const u64 ra = BIT6(a), rb = BIT6(b), rd = BIT6(d), a0 = a ? ra : 0;
	switch (c) {
	case 7: case 8: case 12: case 13: i->r = ra; i->w = rd; if (c == 8 || c >= 12) i->w |= BIT6(CA); if (c == 13) i->w |= CRB(0); return;
	case 14: case 15: i->r = a0; i->w = rd; return;
	case 10: case 11: i->r = ra; i->w = CRB(d >> 2); return;
	case 16: {
		i->kind = K_COND; if (!(d & 4)) { i->r |= BIT6(CTR); i->w |= BIT6(CTR); } if (!(d & 16)) i->r |= CRB(a >> 2); if (op & 1) i->w |= BIT6(LR);
		if ((d & 20) == 20) i->kind = K_JUMP; else if ((op & 1) || !(d & 20)) i->kind = K_END; return;
	}
	case 18: i->kind = K_JUMP; if (op & 1) i->w = BIT6(LR); return;
	case 19:
		if (x == 16 || x == 528) {
			i->kind = x == 16 ? K_RET : K_CTR; i->r = x == 16 ? BIT6(LR) : BIT6(CTR); if (op & 1) i->w = BIT6(LR); if (!(d & 16)) i->r |= CRB(a >> 2);
			if (!(d & 4) || ((op & 1) && (d & 16) == 0)) i->kind = K_END; return;
		}
		if (x == 50) { i->kind = K_END; return; } if (x == 150) return;
		if (x == 0) { i->r = CRB(a >> 2); i->w = CRB(d >> 2); return; }
		i->r = CRB(a >> 2) | CRB(b >> 2) | CRB(d >> 2); i->w = CRB(d >> 2); return;
	case 20: i->r = ra | rd; i->w = ra; if (op & 1) i->w |= CRB(0); return;
	case 21: i->r = rd; i->w = ra; if (op & 1) i->w |= CRB(0); return;
	case 23: i->r = rd | rb; i->w = ra; if (op & 1) i->w |= CRB(0); return;
	case 24: case 25: case 26: case 27: i->r = rd; i->w = ra; return;
	case 28: case 29: i->r = rd; i->w = ra | CRB(0); return;
	case 32: case 34: case 40: case 42: i->r = a0; i->w = rd; i->is = F_LOAD; return;
	case 33: case 35: case 41: case 43: i->r = ra; i->w = rd | ra; i->is = F_LOAD; return;
	case 36: case 38: case 44: i->r = a0 | rd; i->is = F_STORE; return;
	case 37: case 39: case 45: i->r = ra | rd; i->w = ra; i->is = F_STORE; return;
	case 46: i->r = a0; i->w = 0xFFFFFFFFull & ~(rd - 1); i->is = F_LOAD; return;
	case 47: i->r = a0 | (0xFFFFFFFFull & ~(rd - 1)); i->is = F_STORE; return;
	case 48: case 49: i->r = a0; i->fw = rd | rd << 32; i->is = F_LOAD | F_FPU; if (c & 1) i->w = ra; return;
	case 50: case 51: i->r = a0; i->fw = rd; i->is = F_LOAD | F_FPU | F_DOUBLE; if (c & 1) i->w = ra; return;
	case 52: case 53: i->r = a0; i->fr = rd; i->is = F_STORE | F_FPU; if (c & 1) i->w = ra; return;
	case 54: case 55: i->r = a0; i->fr = rd; i->is = F_STORE | F_FPU | F_DOUBLE; if (c & 1) i->w = ra; return;
	case 56: case 57: i->r = a0; i->fw = rd | rd << 32; i->is = F_LOAD | F_FPU; if (c & 1) i->w = ra; return;
	case 60: case 61: i->r = a0; i->fr = rd | (op >> 15 & 1 ? 0 : rd << 32); i->is = F_STORE | F_FPU; if (c & 1) i->w = ra; return;
	case 59: { int y = x & 31; const u64 rc = BIT6(C(op)); i->is = F_FPU; i->fw = rd | rd << 32; if (op & 1) { i->kind = K_END; return; }
		i->fr = y == 24 ? rb : y == 25 ? ra | rc : y < 24 ? ra | rb : ra | rb | rc; if (y != 18 && y != 20 && y != 21 && y != 24 && y != 25 && y < 28) i->kind = K_END; return; }
	case 63: {
		int y = x & 31; const u64 rc = BIT6(C(op)); i->is = F_FPU;
		if (op & 1) { i->kind = K_END; return; }
		if (y & 16) { i->is |= F_DOUBLE; i->fw = rd; i->fr = y == 25 ? ra | rc : y == 18 || y == 20 || y == 21 ? ra | rb : y == 22 || y == 26 ? rb : ra | rb | rc; if (y == 23) i->is &= ~F_DOUBLE; if (y == 22) i->kind = K_END; if (y == 26) i->is &= ~F_DOUBLE; return; }
		switch (x) {
		case 0: case 32: i->fr = ra | rb; i->w = CRB(d >> 2); return;
		case 12: i->fr = rb; i->fw = rd | rd << 32; return;
		case 14: case 15: i->fr = rb; i->fw = rd; i->is |= F_DOUBLE; return;
		case 40: case 72: case 136: case 264: i->fr = rb; i->fw = rd; return;
		case 38: case 70: case 134: case 64: i->kind = K_STEP; return;      /* only the control register, and a field */
		case 583: case 711: i->kind = K_END; return;
		}
		i->kind = K_END; return;
	}
	case 4: {
		int y = x & 31; const u64 rc = BIT6(C(op)), hi = 1ull << 32; i->is = F_FPU;
		if (x == 1014) { i->kind = K_STEP; i->r = ~0ull; i->is = 0; return; }
		if (op & 1) { i->kind = K_END; return; } i->fw = rd | rd << 32;
		if (y == 6 || y == 7) { i->r = a0 | rb; if (op >> 6 & 1) i->w = ra; if (y == 6) i->is |= F_LOAD; else { i->is |= F_STORE; i->fw = 0; i->fr = rd | (op >> 10 & 1 ? 0 : rd * hi); } return; }
		switch (y) {
		case 10: case 11: i->fr = ra | rb * hi | (y == 10 ? rc * hi : rc); return;
		case 12: i->fr = ra | ra * hi | rc; return; case 13: i->fr = ra | ra * hi | rc * hi; return;
		case 14: i->fr = ra | ra * hi | rb | rb * hi | rc; return; case 15: i->fr = ra | ra * hi | rb | rb * hi | rc * hi; return;
		case 18: case 20: case 21: i->fr = (ra | rb) * (1 + hi); return; case 24: case 26: i->fr = rb * (1 + hi); return; case 25: i->fr = (ra | rc) * (1 + hi); return;
		case 23: case 28: case 29: case 30: case 31: i->fr = (ra | rb | rc) * (1 + hi); return;
		}
		switch (x) {
		case 0: case 32: i->fr = ra | rb; i->fw = 0; i->w = CRB(d >> 2); return; case 64: case 96: i->fr = (ra | rb) * hi; i->fw = 0; i->w = CRB(d >> 2); return;
		case 40: case 72: case 136: case 264: i->fr = rb * (1 + hi); return;
		case 528: i->fr = ra | rb; return; case 560: i->fr = ra | rb * hi; return; case 592: i->fr = ra * hi | rb; return; case 624: i->fr = (ra | rb) * hi; return;
		}
		i->kind = K_END; return;
	}
	case 31: {
		if ((x & 511) == 266 || (x & 511) == 40 || (x & 511) == 104 || (x & 511) == 10 || (x & 511) == 8 || (x & 511) == 138 || (x & 511) == 136 || (x & 511) == 202 || (x & 511) == 200 || (x & 511) == 234 || (x & 511) == 232 || (x & 511) == 235 || (x & 511) == 491 || (x & 511) == 459 || x == 75 || x == 11) {
			int y = x & 511; i->r = ra | rb; if (y == 104 || y == 202 || y == 200 || y == 234 || y == 232) i->r = ra; i->w = rd; if (op & 1) i->w |= CRB(0);
			if (y == 138 || y == 136 || y == 202 || y == 200 || y == 234 || y == 232) i->r |= BIT6(CA); if (y == 10 || y == 8 || y == 138 || y == 136 || y == 202 || y == 200 || y == 234 || y == 232) i->w |= BIT6(CA);
			if (x & 512) { i->kind = K_STEP; i->r = ~0ull; i->w = 0; } return;
		}
		switch (x) {
		case 0: case 32: i->r = ra | rb; i->w = CRB(d >> 2); return;
		case 28: case 60: case 444: case 412: case 316: case 476: case 124: case 284: i->r = rd | rb; i->w = ra; break;
		case 954: case 922: case 26: i->r = rd; i->w = ra; break;
		case 24: case 536: i->r = rd | rb; i->w = ra; break; case 792: i->r = rd | rb; i->w = ra | BIT6(CA); break; case 824: i->r = rd; i->w = ra | BIT6(CA); break;
		case 83: i->w = rd; return;
		case 146: i->kind = K_MSR; i->r = ~0ull; return;
		case 339: { int n = a | b << 5; if (n == 8) { i->r = BIT6(LR); i->w = rd; } else if (n == 9) { i->r = BIT6(CTR); i->w = rd; } else if (kept_at(n) >= 0) { i->w = rd; i->is = F_LINE; } else { i->kind = K_STEP; i->r = ~0ull; } return; }
		case 467: { int n = a | b << 5; if (n == 8) { i->r = rd; i->w = BIT6(LR); } else if (n == 9) { i->r = rd; i->w = BIT6(CTR); } else if (n == 1) { i->r = rd; i->w = BIT6(CA); i->is = F_LINE; } else if (kept_at(n) >= 0) { i->r = rd; i->is = F_LINE; if (n >= 912) i->kind = K_GQR; } else { i->kind = n >= 912 && n < 920 ? K_END : K_STEP; i->r = ~0ull; } return; }
		case 23: case 87: case 279: case 343: case 534: case 790: i->r = a0 | rb; i->w = rd; i->is = F_LOAD; return;
		case 55: case 119: case 311: case 375: i->r = ra | rb; i->w = rd | ra; i->is = F_LOAD; return;
		case 151: case 215: case 407: case 662: case 918: i->r = a0 | rb | rd; i->is = F_STORE; return;
		case 183: case 247: case 439: i->r = ra | rb | rd; i->w = ra; i->is = F_STORE; return;
		case 535: case 567: i->r = a0 | rb; i->fw = rd | rd << 32; i->is = F_LOAD | F_FPU; if (x == 567) i->w = ra; return;
		case 599: case 631: i->r = a0 | rb; i->fw = rd; i->is = F_LOAD | F_FPU | F_DOUBLE; if (x == 631) i->w = ra; return;
		case 663: case 695: i->r = a0 | rb; i->fr = rd; i->is = F_STORE | F_FPU; if (x == 695) i->w = ra; return;
		case 727: case 759: i->r = a0 | rb; i->fr = rd; i->is = F_STORE | F_FPU | F_DOUBLE; if (x == 759) i->w = ra; return;
		case 983: i->r = a0 | rb; i->fr = rd; i->is = F_STORE | F_FPU | F_DOUBLE; return;
		case 246: case 278: case 758: case 598: case 854: case 306: case 566: case 370: return;
		case 54: case 86: case 470: case 982: case 1014: i->r = a0 | rb; i->is = F_LINE; return;
		case 4: i->kind = K_END; return;
		case 19: i->r = ALL_CR; i->w = rd; return;
		case 371: i->r = 0; i->w = rd; i->is = F_LINE; return;
		case 144: i->r = rd; for (int k = 0; k < 8; k++) if (op >> (12 + k) & 1) i->w |= CRB(7 - k); return;
		default: i->kind = K_STEP; i->r = ~0ull; return;
		}
		if (op & 1) i->w |= CRB(0); return;
	}
	}
	i->kind = K_END;
}
static int is_code(u32 pc) { return PHYS(pc) < RAM_SIZE - 4 && pc >> 31; }

/* What does nobody read any more, from there on? Looked for in the program itself, a little way ahead. The rules for functions say what
 * outlives a return; random programs do not know them. But GCC knows its own functions: what one of them leaves alone may be used after the
 * call, in spite of the rules, and those that only save registers leave nearly all alone. So a call reads everything, and what this block wrote
 * before a call that it goes along with (before, fbefore) is not dead at the end of that function */
#ifdef CHECK
#define RET_DEAD 0ull
#define RET_FDEAD 0ull
#else
#define RET_DEAD (CRB(0) | CRB(1) | CRB(5) | CRB(6) | CRB(7) | BIT6(CA) | BIT6(CTR) | 0x1FE1ull)
#define RET_FDEAD (0x3E013E01ull * 0 + 0x3E01ull + (0x3E01ull << 32))
#endif
typedef struct { u64 r, f; } Sets; static u64 before, fbefore;
static Sets look_from(u32 pc, int budget);
/* Exits of many blocks go to the same places: what was found there is kept until code changes */
static struct { u32 pc; u16 age, budget; Sets s; } lived[512]; static u16 live_age = 1;
static Sets live_from(u32 pc, int budget) {
	typeof(&lived[0]) l = &lived[(pc >> 2 ^ pc >> 11) & 511]; if (l->pc == pc && l->age == live_age && l->budget >= budget) return l->s;
	Sets s = look_from(pc, budget); l->pc = pc; l->age = live_age; l->budget = budget; l->s = s; return s;
}
static Sets look_from(u32 pc, int budget) {
	Sets live = { 0, 0 }, gone = { 0, 0 }; const u64 care = (1ull << 48) - 1;
	while (budget-- > 0) {
		if (!is_code(pc)) break; u32 op = RAM32(PHYS(pc)); Info i; about(op, &i);
		if (i.kind == K_END || i.kind == K_STEP || i.kind == K_MSR) break;
		live.r |= i.r & ~gone.r; live.f |= (i.fr | i.fr >> 32) & ~gone.f;      /* without a second half of its own it is the first */ gone.r |= i.w; gone.f |= i.fw;
		if (!(care & ~(live.r | gone.r)) && !~(live.f | gone.f)) return live;
		if (i.kind == K_RET) {
			if (!(D(op) & 16) || op & 1) break;
			live.r |= ~RET_DEAD & ~gone.r; live.f |= ~RET_FDEAD & ~gone.f; return live;
		}
		if (i.kind == K_CTR) break;
		if (i.kind == K_JUMP) { if (op & 1) { live.r |= ~gone.r; live.f |= ~gone.f; return live; } u32 t = op >> 26 == 18 ? (op & 2 ? 0 : pc) + ((s32)((op & 0x3FFFFFC) << 6) >> 6) : (op & 2 ? 0 : pc) + (s32)(s16)(op & 0xFFFC); if (t == pc) break; pc = t; continue; }
		if (i.kind == K_COND) { Sets s = live_from((op & 2 ? 0 : pc) + (s32)(s16)(op & 0xFFFC), budget >> 1); live.r |= s.r & ~gone.r; live.f |= s.f & ~gone.f; }
		pc += 4;
	}
	live.r |= ~gone.r; live.f |= ~gone.f; return live;
}

/* ---- what is known while a block is translated */
typedef struct {
	u64 in, dirty, fin, fdirty;                     /* the host register has the value; memory has not. Registers 32, 33: LR, CTR */
	u64 konst;                                      /* the value is known, and may not be anywhere yet */
	u32 ks, ts, kp, tp, ws, wp;                     /* known to hold a float or not; a second value or not; changed since the block began */
	u16 cycles; u32 val[34];
} State;
static State q; static s8 host[34], fhost[64];
static struct { u32 op, pc; Info i; u8 fused, crlive, calive; } ins[MOST + 4]; static int nins, now_at;
static Block *bk; static u32 start_pc, end_pc; static int has_loop, idle, double_on; static u16 *loop_at; static State loop_s;
static u64 written, fwritten, used_regs;
static jmp_buf too_long;
static Where wheres[400]; static int nwheres;
static int z0, z1; static s32 k0, k1;               /* r0 is register z0 + k0; r1 is the host address of register z1 + k1; -1: nothing */
static int t0(void) { z0 = -1; return 0; }
static int t1(void) { z1 = -1; return 1; }

#define E(x) (*o++ = (u16)(x))
#define MOV(m, n) E(0x6003 | (n) << 8 | (m) << 4)
#define MOVI(i, n) E(0xE000 | (n) << 8 | ((i) & 255))
#define ADD(m, n) E(0x300C | (n) << 8 | (m) << 4)
#define ADDI(i, n) E(0x7000 | (n) << 8 | ((i) & 255))
#define SUB(m, n) E(0x3008 | (n) << 8 | (m) << 4)
#define SUBC(m, n) E(0x300A | (n) << 8 | (m) << 4)
#define ADDC(m, n) E(0x300E | (n) << 8 | (m) << 4)
#define AND(m, n) E(0x2009 | (n) << 8 | (m) << 4)
#define OR(m, n) E(0x200B | (n) << 8 | (m) << 4)
#define XOR(m, n) E(0x200A | (n) << 8 | (m) << 4)
#define NOT(m, n) E(0x6007 | (n) << 8 | (m) << 4)
#define NEG(m, n) E(0x600B | (n) << 8 | (m) << 4)
#define TST(m, n) E(0x2008 | (n) << 8 | (m) << 4)
#define ANDI0(i) E(0xC900 | (i))
#define ORI0(i) E(0xCB00 | (i))
#define XORI0(i) E(0xCA00 | (i))
#define TSTI0(i) E(0xC800 | (i))
#define CMPEQI0(i) E(0x8800 | ((i) & 255))
#define CMPEQ(m, n) E(0x3000 | (n) << 8 | (m) << 4)
#define CMPGE(m, n) E(0x3003 | (n) << 8 | (m) << 4)     /* n >= m */
#define CMPGT(m, n) E(0x3007 | (n) << 8 | (m) << 4)     /* n > m */
#define CMPHS(m, n) E(0x3002 | (n) << 8 | (m) << 4)
#define CMPHI(m, n) E(0x3006 | (n) << 8 | (m) << 4)
#define MULL(m, n) E(0x0007 | (n) << 8 | (m) << 4)
#define CMPPL(n) E(0x4015 | (n) << 8)
#define CMPPZ(n) E(0x4011 | (n) << 8)
#define DT(n) E(0x4010 | (n) << 8)
#define MOVT(n) E(0x0029 | (n) << 8)
#define SHLL(n) E(0x4000 | (n) << 8)
#define SHLR(n) E(0x4001 | (n) << 8)
#define SHAD(m, n) E(0x400C | (n) << 8 | (m) << 4)
#define SHLD(m, n) E(0x400D | (n) << 8 | (m) << 4)
#define SWAPB(m, n) E(0x6008 | (n) << 8 | (m) << 4)
#define SWAPW(m, n) E(0x6009 | (n) << 8 | (m) << 4)
#define EXTSB(m, n) E(0x600E | (n) << 8 | (m) << 4)
#define EXTSW(m, n) E(0x600F | (n) << 8 | (m) << 4)
#define EXTUB(m, n) E(0x600C | (n) << 8 | (m) << 4)
#define EXTUW(m, n) E(0x600D | (n) << 8 | (m) << 4)
#define LDL(d, m, n) E(0x5000 | (n) << 8 | (m) << 4 | (d) >> 2)
#define STL(m, d, n) E(0x1000 | (n) << 8 | (m) << 4 | (d) >> 2)
#define GLD(d) E(0xC600 | (d) >> 2)                     /* r0 = long at GBR + d */
#define GST(d) E(0xC200 | (d) >> 2)
#define GLDB(d) E(0xC400 | (d))
#define GSTB(d) E(0xC000 | (d))
#define BT(d) E(0x8900 | ((d) & 255))                   /* over d + 1 instructions behind the next one */
#define BF(d) E(0x8B00 | ((d) & 255))
#define NOP() E(9)
#define FMOV(m, n) E(0xF00C | (n) << 8 | (m) << 4)
#define FOP(k, m, n) E(0xF000 | (n) << 8 | (m) << 4 | (k))       /* 0 add, 1 sub, 2 mul, 3 div, 4 cmp/eq, 5 cmp/gt (n > m), 14 mac: n += fr0 * m */
#define FNEG(n) E(0xF04D | (n) << 8)
#define FABS(n) E(0xF05D | (n) << 8)
#define FLDS(n) E(0xF01D | (n) << 8)                    /* to FPUL */
#define FSTS(n) E(0xF00D | (n) << 8)
#define FLOAT(n) E(0xF02D | (n) << 8)
#define FTRC(n) E(0xF03D | (n) << 8)
#ifdef __linux__                                    /* qemu does not know it */
#define FSRRA(n) (E(0xF06D | (n) << 8), FLDS(1), FLDI1(1), FOP(3, n, 1), FMOV(1, n), FSTS(1))
#else
#define FSRRA(n) E(0xF07D | (n) << 8)
#endif
#define FLDI0(n) E(0xF08D | (n) << 8)
#define FLDI1(n) E(0xF09D | (n) << 8)
#define FCNVSD(n) E(0xF0AD | (n) << 8)
#define FCNVDS(n) E(0xF0BD | (n) << 8)
#define LDSFPUL(n) E(0x405A | (n) << 8)
#define STSFPUL(n) E(0x005A | (n) << 8)
static inline int bits_in(u32 m) { int n = 0; for (; m; m &= m - 1) n++; return n; }

/* ---- constants and exits behind the code, in islands */
typedef struct { u16 *at; State s; u32 pc; u8 kind, ret; } Out;
enum { X_JUMP, X_TIME, X_RETAG, X_MSR, X_GQR, X_BACK };
static struct { u16 *at; u32 v; u32 **put; } lit[160]; static int nlit; static Out outs[24]; static int nouts;
static void lit_(u32 v, int n, u32 **put) { lit[nlit].at = o; lit[nlit].put = put; lit[nlit++].v = v; E(0xD000 | n << 8); }
static void constant(u32 v, int n) {
	if (n == 0) t0(); else if (n == 1) t1();
	s32 s = (s32)v; if (s >= -128 && s < 128) { MOVI(s, n); return; }
	if (!(s & 0xFF) && s >> 8 >= -128 && s >> 8 < 128) { MOVI(s >> 8, n); E(0x4018 | n << 8); return; }
	if (!(s & 0xFFFF) && s >> 16 >= -128 && s >> 16 < 128) { MOVI(s >> 16, n); E(0x4028 | n << 8); return; }
	lit_(v, n, NULL);
}
static void align4(void) { if ((uintptr_t)o & 2) NOP(); }
static void word(u32 v) { o[0] = (u16)v; o[1] = (u16)(v >> 16); o += 2; }
static void flush_lits(void) {
	align4(); static u32 *place[160];
	for (int i = 0; i < nlit; i++) {
		place[i] = NULL; if (!lit[i].put) for (int k = 0; k < i; k++) if (lit[k].v == lit[i].v && !lit[k].put) { place[i] = place[k]; break; }
		if (!place[i]) { place[i] = (u32 *)o; word(lit[i].v); } if (lit[i].put) *lit[i].put = place[i];
		u32 d = ((uintptr_t)place[i] - (((uintptr_t)lit[i].at + 4) & ~(uintptr_t)3)) >> 2; if (d > 255) longjmp(too_long, 1); *lit[i].at |= d;
	}
	nlit = 0;
}

/* ---- registers in memory */
static void ctx_load(int r, int n) { if (r < 16) LDL(r * 4, 14, n); else if (r < 32) LDL(r * 4 - 64, 13, n); else { t0(); GLD(r == LR ? G_LR : G_CTR); if (n) MOV(0, n); } }
static void ctx_store(int m, int r) { if (r < 16) STL(m, r * 4, 14); else if (r < 32) STL(m, r * 4 - 64, 13); else { t0(); if (m) MOV(m, 0); GST(r == LR ? G_LR : G_CTR); } }
static int use(int r, int tmp) {                    /* the host register with the value; tmp if it has no place */
	int h = host[r]; if (h >= 0) { if (q.in & BIT6(r)) return h; if (q.konst & BIT6(r)) constant(q.val[r], h); else ctx_load(r, h); q.in |= BIT6(r); return h; }
	if (tmp == 0) t0(); else if (tmp == 1) t1();
	if (q.konst & BIT6(r)) constant(q.val[r], tmp); else ctx_load(r, tmp); return tmp;
}
static int def(int r, int tmp) { if (host[r] >= 0) return host[r]; if (tmp == 0) t0(); else if (tmp == 1) t1(); return tmp; }
static void changed(int r) { if (z0 == r) z0 = -1; if (z1 == r) z1 = -1; }
static void done(int r, int h) { changed(r); q.konst &= ~BIT6(r); if (host[r] >= 0) { if (h != host[r]) MOV(h, host[r]); q.in |= BIT6(r); q.dirty |= BIT6(r); } else { ctx_store(h, r); q.dirty &= ~BIT6(r); } }
static void set_const(int r, u32 v) { changed(r); q.val[r] = v; q.konst |= BIT6(r); q.dirty |= BIT6(r); q.in &= ~BIT6(r); }
static int is_const(int r) { return q.konst >> r & 1; }
static void copy_to(int r, int tmp) { int h = use(r, tmp); if (h != tmp) { if (tmp == 0) t0(); else if (tmp == 1) t1(); MOV(h, tmp); } }

/* floats; v: register, or 32 + register for its second value */
static void fp_at(int v) { t0(); int a = v < 32 ? 64 + v * 8 : 320 + (v - 32) * 4; if (a < 128) MOVI(a, 0); else { MOVI(a >> 2, 0); E(0x4008); } }
static void fctx_load(int v, int n) { fp_at(v); E(0xF006 | n << 8 | 13 << 4); }
static void fctx_store(int m, int v) { fp_at(v); E(0xF007 | 13 << 8 | m << 4); }
static void mode(int dbl) { if (double_on == dbl) return; double_on = dbl; t1(); MOVI(dbl ? 12 : 4, 1); E(0x4128); E(0x416A); }

/* ---- leaving: everything goes to memory */
static void write_back(u64 set) {
	u64 m = q.dirty & set; for (int r = 0; r < 34; r++) if (m >> r & 1) { if (q.in >> r & 1) ctx_store(host[r], r); else if (q.konst >> r & 1) { constant(q.val[r], 2); ctx_store(2, r); } }
	q.dirty &= ~set;
}
static void fp_store(u64 set) {
	u64 m = q.fdirty & set; if (!m) return; int n = bits_in((u32)m) + bits_in((u32)(m >> 32)), last = -9999;
	if (n == 1) { for (int v = 0; v < 64; v++) if (m >> v & 1) fctx_store(fhost[v], v); q.fdirty &= ~set; return; }
	t1(); for (int v = 63; v >= 0; v--) if (m >> v & 1) {        /* backwards, with a register that goes along */
		int a = (v < 32 ? 64 + v * 8 : 320 + (v - 32) * 4) + 4, d = a - last;
		if (last < 0 || d < -128) { MOV(13, 1); int k = a; while (k > 127) { ADDI(127 & ~3, 1); k -= 124; } ADDI(k, 1); } else if (d) ADDI(d, 1);
		E(0xF00B | 1 << 8 | fhost[v] << 4); last = a - 4;
	}
	q.fdirty &= ~set;
}
static void bits_out(u32 w, u32 t, int at) {        /* the bits w of a word at GBR + at become those of t */
	if (!w) return; GLD(at); t0(); u32 on = w & t, off = w & ~t; if (off) { constant(~off, 2); AND(2, 0); } if (on) { constant(on, 2); OR(2, 0); } GST(at);
}
static void tags_out(void) { bits_out(q.ws, q.ts, G_SINGLE); bits_out(q.wp, q.tp, G_PAIR); q.ws = q.wp = 0; }
static void flush(void) { write_back(~0ull); fp_store(~0ull); tags_out(); }
static void go_to(void *f) { constant((u32)(uintptr_t)f, 2); E(0x422B); NOP(); }
static void cycles_off(int c) { while (c > 0) { int k = c > 120 ? 120 : c; ADDI(-k, 12); c -= k; } }
#define SITE_PAD 0xDEAD
static void jump_code(u32 pc, int cycles) {         /* a jump that can be joined */
	if (nlinks >= LINKS - 2) longjmp(too_long, 2);
	if (cycles > 120) { cycles_off(cycles - 120); cycles = 120; }
	if (cycles) { ADDI(-cycles, 12); E(0xD000 | 1); E(0x402B); NOP(); if ((uintptr_t)o & 2) E(SITE_PAD); } else { align4(); E(0xD000 | 1); E(0x402B); NOP(); NOP(); }
	u32 *site = (u32 *)o; o += 4; site[0] = (u32)(uintptr_t)o; site[1] = pc; Link *l = &links[nlinks]; l->site = site; l->ks = q.ks; l->ts = q.ts; l->kp = q.kp; l->tp = q.tp; l->next = 0;
	E(0xD000 | 2); E(0xD200 | 1); E(0x422B); E(9); word((u32)(uintptr_t)jit_unlinked); word((u32)(uintptr_t)site); word(nlinks++);
}
static u16 *site_code(u32 *site) { u16 *s = (u16 *)site; return s[-1] == SITE_PAD ? s - 5 : s - 4; }
static void site_near(u32 *site, const u16 *to) { u16 *c = site_code(site); int d = (int)(to - c) - 2; if (d < -2048 || d > 2047) return; c[1] = c[0] == 0xD001 ? 9 : c[0]; c[0] = 0xA000 | (d & 0xFFF); jit_flush_icache(c, 4); }
static void site_far(u32 *site) { u16 *c = site_code(site); if (c[0] >> 12 != 0xA) return; if (c[1] == 9) { c[0] = 0xD001; c[1] = 0x402B; } else { c[0] = c[1]; c[1] = 0xD001; } jit_flush_icache(c, 4); }
static void load_near(const u32 *from, int n) { u32 d = (u32)((uintptr_t)from - (((uintptr_t)o + 4) & ~(uintptr_t)3)) >> 2; E(0xD000 | n << 8 | d); }
static void jump_back_code(int cycles) {            /* to r0: most go where the last one went */
	if (cycles > 120) { cycles_off(cycles - 120); cycles = 120; }
	u16 slot = cycles ? 0x7C00 | (-cycles & 255) : 9; u32 *site = (u32 *)(((uintptr_t)(o + 10) + 2) & ~(uintptr_t)3);
	load_near(site + 1, 2); load_near(site + 0, 1); E(0x3200); E(0x8B01); E(0x412B); E(slot);
	load_near(site + 2, 2); load_near(site + 4, 1); E(0x422B); E(slot); align4();
	word(0); word(1); word((u32)(uintptr_t)jit_back); word(0); word((u32)(uintptr_t)site);
}
static void dead_gone(u32 pc) {                     /* what nobody reads behind this exit need not be written */
	if (!(q.dirty | q.fdirty)) return; Sets l = live_from(pc, 20); q.dirty &= l.r | before; q.fdirty &= l.f | fbefore;
}
static void back_out(int r) { if (r == LR) { q.dirty &= ~RET_DEAD | before; q.fdirty &= ~RET_FDEAD | fbefore; } flush(); GLD(r == LR ? G_LR : G_CTR); jump_back_code(q.cycles); }
static u32 *miss_[2]; static int misses;
static void finish(Out *x) {                        /* the code of an exit */
	q = x->s; z0 = z1 = -1; double_on = 0;
	if (x->kind == X_JUMP) { dead_gone(x->pc); flush(); jump_code(x->pc, q.cycles); return; }
	if (x->kind == X_TIME) { constant(x->pc, 0); go_to(jit_leave); return; }
	if (x->kind == X_RETAG) { constant(x->pc, 0); if (misses < 2) lit_((u32)(uintptr_t)jit_retag, 2, &miss_[misses++]); else constant((u32)(uintptr_t)jit_retag, 2); E(0x422B); NOP(); return; }
	if (x->kind == X_GQR) { flush(); cycles_off(q.cycles - 1); constant(x->pc, 0); go_to(jit_interp); return; }
	if (x->kind == X_MSR) { flush(); cycles_off(q.cycles); constant(x->pc, 0); go_to(jit_msr); return; }
	back_out(x->ret);
}
static void island(int over) {
	u16 *jump = NULL; if (!nouts && !nlit) return; State keep = q; int d = double_on, a = z0, b = z1; s32 ka = k0, kb = k1;
	if (over) { jump = o; E(0xA000); NOP(); } if (nlit > 60) flush_lits();
	u16 *tramp[24]; for (int i = 1; i < nouts; i++) { tramp[i] = o; E(0xA000); NOP(); }
	for (int i = 0; i < nouts; i++) {
		u16 *to = o; finish(&outs[i]); int k = (int)(to - outs[i].at) - 2; if (i) tramp[i][0] = 0xA000 | ((to - tramp[i] - 2) & 0xFFF);
		if (k > 127) { if (!i) longjmp(too_long, 1); k = (int)(tramp[i] - outs[i].at) - 2; if (k > 127) longjmp(too_long, 1); } outs[i].at[0] |= k;
	}
	nouts = 0; flush_lits(); if (over) { int k = (int)(o - jump) - 2; if (k > 2047) longjmp(too_long, 1); jump[0] |= k; }
	q = keep; double_on = d; z0 = a; z1 = b; k0 = ka; k1 = kb; if (o > code_end - 2048) longjmp(too_long, 2);
}
static void out_if(int t, u32 pc, int kind, int ret) { Out *x = &outs[nouts++]; x->at = o; x->s = q; x->pc = pc; x->kind = kind; x->ret = ret; E(t ? 0x8900 : 0x8B00); }

/* ---- kinds of values in the registers of the FPU */
static int is_s(int r) {                            /* does it hold a float? What was not known is as it was when the block began: then the block depends on it */
	if (!(q.ks >> r & 1)) { q.ks |= BIT(r); q.ts = (q.ts & ~BIT(r)) | (cpu.single & BIT(r)); bk->cs |= BIT(r); bk->vs |= cpu.single & BIT(r); } return q.ts >> r & 1;
}
static int is_p(int r) { if (!(q.kp >> r & 1)) { q.kp |= BIT(r); q.tp = (q.tp & ~BIT(r)) | (cpu.pair & BIT(r)); bk->cp |= BIT(r); bk->vp |= cpu.pair & BIT(r); } return q.tp >> r & 1; }
static void kind_s(int r, int s) { u32 b = BIT(r); if (q.ks & b && (q.ts >> r & 1) == (u32)s) return; q.ks |= b; q.ws |= b; q.ts = (q.ts & ~b) | (s ? b : 0); if (!s) { q.fin &= ~BIT6(r); q.fdirty &= ~BIT6(r); } }
static void kind_p(int r, int p) { u32 b = BIT(r); if (q.kp & b && (q.tp >> r & 1) == (u32)p) return; q.kp |= b; q.wp |= b; q.tp = (q.tp & ~b) | (p ? b : 0); if (!p) { q.fin &= ~BIT6(r + 32); q.fdirty &= ~BIT6(r + 32); } }
static int fuse(int v, int tmp) { int h = fhost[v]; if (h >= 0) { if (!(q.fin >> v & 1)) { fctx_load(v, h); q.fin |= BIT6(v); } return h; } fctx_load(v, tmp); return tmp; }
static void d_load(int r, int n) {                  /* to dr n, in the mode for doubles */
	if (is_s(r)) { int h = fuse(r, n); mode(1); FLDS(h); FCNVSD(n); return; }
	fp_at(r); E(0xF006 | (n + 1) << 8 | 13 << 4); ADDI(4, 0); E(0xF006 | n << 8 | 13 << 4);
}
static void d_done(int n, int r) { kind_s(r, 0); fp_at(r); E(0xF007 | 13 << 8 | (n + 1) << 4); ADDI(4, 0); E(0xF007 | 13 << 8 | n << 4); }
static int f0_of(int r, int tmp) { if (is_s(r)) return fuse(r, tmp); d_load(r, tmp & 2); mode(1); FCNVDS(tmp & 2); FSTS(tmp); return tmp; }        /* the first value as a float */
static int f1_of(int r, int tmp);
static int fdef(int v, int tmp) { return fhost[v] >= 0 ? fhost[v] : tmp; }
static void fdone(int v, int h) { if (fhost[v] >= 0) { if (h != fhost[v]) FMOV(h, fhost[v]); q.fin |= BIT6(v); q.fdirty |= BIT6(v); } else fctx_store(h, v); }
static void make_s(int r) { if (is_s(r)) return; d_load(r, 0); mode(1); FCNVDS(0); mode(0); int h = fdef(r, 0); FSTS(h); kind_s(r, 1); fdone(r, h); }      /* instructions for pairs take it as a float anyway */
static int f1_of(int r, int tmp) { if (is_p(r)) return fuse(r + 32, tmp); make_s(r); return fuse(r, tmp); }
static void s_done(int r, int h) { kind_s(r, 1); kind_p(r, 0); fdone(r, h); }        /* one float for both */
static void p_done(int r, int h0, int h1) {         /* two; h1 is not the place of the first */
	kind_s(r, 1); kind_p(r, 1); if (h1 == fhost[r] && h1 >= 0) { FMOV(h1, 3); h1 = 3; } fdone(r, h0); fdone(r + 32, h1);
}

/* ---- calls */
static void call(void *f) { mode(0); constant((u32)(uintptr_t)f, 2); E(0x420B); NOP(); t0(); t1(); }
static void no_compare(void), keep_compare(void);
static void step(u32 pc) {                          /* this one is interpreted */
	keep_compare(); flush(); mode(0); cycles_off(q.cycles - 1); q.cycles = 0; no_compare(); constant(pc, 0); call(jit_step1); q.in = q.konst = q.fin = 0; jit_stats.steps++;
}

/* ---- arithmetic */
static void shift_left(int h, int n) { while (n >= 16) { E(0x4028 | h << 8); n -= 16; } while (n >= 8) { E(0x4018 | h << 8); n -= 8; } while (n >= 2) { E(0x4008 | h << 8); n -= 2; } if (n) SHLL(h); }
static void shift_right(int h, int n) { while (n >= 16) { E(0x4029 | h << 8); n -= 16; } while (n >= 8) { E(0x4019 | h << 8); n -= 8; } while (n >= 2) { E(0x4009 | h << 8); n -= 2; } if (n) SHLR(h); }
static int shift_steps(int n) { return n / 16 + n % 16 / 8 + n % 8 / 2 + n % 2; }
static void shl(int h, int n) { if (shift_steps(n) > 2) { constant(n, 2); SHLD(2, h); } else shift_left(h, n); }     /* r2 is used; h is another one */
static void shr(int h, int n) { if (shift_steps(n) > 2) { constant(-n, 2); SHLD(2, h); } else shift_right(h, n); }
static u32 mask_of(int b, int e) { u32 m = (~0u >> b) ^ (e == 31 ? 0 : ~0u >> (e + 1)); return b <= e ? m : ~((~0u >> (e + 1)) ^ (~0u >> b)); }
static u32 rotl(u32 v, int n) { return n ? v << n | v >> (32 - n) : v; }
static void and_mask(int h, u32 m) {
	if (m == ~0u) return; if (m == 255) { EXTUB(h, h); return; } if (m == 0xFFFF) { EXTUW(h, h); return; } if (h == 0 && m < 256) { ANDI0(m); return; }
	constant(m, 2); AND(2, h);
}
static void rotate_mask(int s, int d, int n, u32 m) {       /* d = (s rotated) & m; d may be s. r2 is used */
	u32 up = n ? ~0u << n : ~0u, low = ~up;
	if (!(m & low)) { if (s != d) MOV(s, d); if (n) { shl(d, n); up = ~0u << n; } if ((m & up) != up) and_mask(d, m); return; }
	if (!(m & up)) { int k = 32 - n; if (k == 16 && m == 0xFFFF) { if (s != d) MOV(s, d); E(0x4029 | d << 8); return; } if (s != d) MOV(s, d); shr(d, k); if ((m & low) != low) and_mask(d, m); return; }
	if (n == 16) SWAPW(s, d);
	else { int a = t1(); MOV(s, a); if (s != d) MOV(s, d); shl(d, n); shr(a, 32 - n); OR(a, d); }
	and_mask(d, m);
}
static void add_imm(int s, int d, s32 k) { if (k >= -128 && k < 128) { if (s != d) MOV(s, d); if (k) ADDI(k, d); } else if (s != d) { constant(k, d); ADD(s, d); } else if (k >= -256 && k < 255) { ADDI(k / 2, d); ADDI(k - k / 2, d); } else { constant(k, 2); ADD(2, d); } }
static void carry_in(int inverted) { t0(); GLD(G_CA); if (inverted) XORI0(1); SHLR(0); }       /* T = carry */
static void carry_out(int inverted) { if (!ins[now_at].calive) return; t0(); MOVT(0); if (inverted) XORI0(1); GST(G_CA); }

/* ---- conditions. What the last comparison of a field compared: for the jump behind it */
static struct { u8 kind, field; s8 a, b; s32 k; int at, out; } cmp; enum { M_NONE, M_SIGNED, M_UNSIGNED, M_FLOAT, M_PAIR1 };      /* b -1: with k */
static void no_compare(void) { cmp.kind = M_NONE; }
static int compare(int bit) {                       /* T says something about this bit; 1: that it is set, 0: that it is not */
	if (cmp.kind >= M_FLOAT) {
		int a = cmp.a, b = cmp.b;
		if (cmp.kind == M_FLOAT && (!is_s(a) || !is_s(b))) { d_load(a, 0); d_load(b, 2); mode(1); if (bit == EQ) FOP(4, 2, 0); else if (bit == GT) FOP(5, 2, 0); else FOP(5, 0, 2); mode(0); return 1; }
		int x = cmp.kind == M_FLOAT ? fuse(a, 0) : f1_of(a, 0), y = cmp.kind == M_FLOAT ? fuse(b, 1) : f1_of(b, 1); mode(0); if (bit == EQ) FOP(4, y, x); else if (bit == GT) FOP(5, y, x); else FOP(5, x, y); return 1;
	}
	int h = use(cmp.a, 1); 
	if (cmp.b < 0) {
		s32 k = cmp.k; if (!k) { if (bit == EQ) { TST(h, h); return 1; } if (cmp.kind == M_SIGNED) { if (bit == GT) { CMPPL(h); return 1; } CMPPZ(h); return 0; } if (bit == GT) { TST(h, h); return 0; } }
		if (bit == EQ && k >= -128 && k < 128) { if (h) { t0(); MOV(h, 0); } CMPEQI0(k); return 1; }
		constant(k, 2);
		if (bit == EQ) { CMPEQ(2, h); return 1; } if (cmp.kind == M_SIGNED) { if (bit == GT) { CMPGT(2, h); return 1; } CMPGE(2, h); return 0; } if (bit == GT) { CMPHI(2, h); return 1; } CMPHS(2, h); return 0;
	}
	int b = use(cmp.b, 2); if (bit == EQ) { CMPEQ(b, h); return 1; } if (cmp.kind == M_SIGNED) { if (bit == GT) { CMPGT(b, h); return 1; } CMPGE(b, h); return 0; } if (bit == GT) { CMPHI(b, h); return 1; } CMPHS(b, h); return 0;
}
extern int jit_so; int jit_so;                      /* somebody asks for the summary of overflows: nearly no program does */
static void field_out(void) {                       /* the whole field goes to memory */
	int e = compare(EQ); (void)e; t0(); MOVI(EQ, 0); u16 *j1 = o; E(0x8900);
	int g = compare(GT); t0(); MOVI(GT, 0); u16 *j2 = o; E(g ? 0x8900 : 0x8B00); u16 *j3 = NULL;
	if (cmp.kind >= M_FLOAT) { compare(LT); t0(); MOVI(LT, 0); j3 = o; E(0x8900); MOVI(SO, 0); } else MOVI(LT, 0);
	j1[0] |= o - j1 - 2; j2[0] |= o - j2 - 2; if (j3) j3[0] |= o - j3 - 2;
	if (jit_so && cmp.kind < M_FLOAT) { MOV(0, 2); GLD(G_XER); SHLL(0); MOVT(0); OR(2, 0); }
	GSTB(G_CR + cmp.field); cmp.out = 1;
}
static void keep_compare(void) {                    /* the jump that wanted to use it directly cannot any more */
	if (!cmp.kind || cmp.out) return;
	for (int i = now_at + 1; i < nins; i++) { if (ins[i].fused && A(ins[i].op) >> 2 == cmp.field) { field_out(); return; } if (ins[i].i.w & CRB(cmp.field)) return; }
}
static void compared(int kind, int field, int a, int b, s32 k) {
	cmp.out = 0; cmp.kind = kind; cmp.field = field; cmp.a = a; cmp.b = b; cmp.k = k; cmp.at = now_at;
	if (ins[now_at].crlive) { if (kind == M_FLOAT) { is_s(a); is_s(b); } if (kind < M_FLOAT) { use(a, 1); if (b >= 0) use(b, 2); } field_out(); }
}
static void rc(int r) { if (ins[now_at].op & 1) compared(M_SIGNED, 0, r, -1, 0); }
static int test_bit(int i) {                        /* T for bit i of the condition register; as compare() */
	int f = i >> 2, b = 8 >> (i & 3); if (ins[now_at].fused && cmp.kind && cmp.field == f && b != SO) return compare(b);
	t0(); GLDB(G_CR + f); TSTI0(b); return 0;
}

/* ---- memory */
static void here(void) { if (nwheres >= 400) longjmp(too_long, 1); wheres[nwheres].pc = ins[now_at].pc; wheres[nwheres++].at = o - bk->code; }
/* An address that is not a multiple of the size raises an exception, too. Emulators of the SH-4 may not know that: there the program looks itself */
#ifdef __linux__
#define TEST_OP 0x2300                              /* mov.b r0,@r3: nothing is there */
int jit_looks = 1;
#else
#define TEST_OP 0xC342                              /* trapa: see main.c */
int jit_looks;
#endif
#define AT(size) do { if (jit_looks && (size) > 1) { TSTI0((size) - 1); BT(0); E(TEST_OP); } here(); } while (0)
#define AT1() do { if (jit_looks) { t0(); MOV(1, 0); } AT(4); } while (0)
static u16 *slow_slot(u32 pc) { u16 *s = &slow_at[pc >> 2 & 8191]; u32 t = (pc & 0x1FFFFFF) >> 15; int i = 0; while (i < 7 && s[i] && s[i] >> 2 != (int)t) i++; if (s[i] >> 2 != (int)t) s[i] = t << 2; return &s[i]; }
enum { AT_SLOW = 1, AT_FIFO = 2 };
static int slow_kind(u32 pc) { const u16 *s = &slow_at[pc >> 2 & 8191]; for (int i = 0; i < 8 && s[i]; i++) if (s[i] >> 2 == (int)((pc & 0x1FFFFFF) >> 15)) return s[i] & 3; return 0; }
static int base_const(int a, int b, s32 d, u32 *v) { if (a && !is_const(a)) return 0; if (b >= 0 && !is_const(b)) return 0; *v = (a ? q.val[a] : 0) + (b >= 0 ? q.val[b] : (u32)d); return 1; }
static void ea(int a, int b, s32 d) {               /* r0 = the address */
	u32 v; if (base_const(a, b, d, &v)) { constant(v, 0); return; }
	if (b >= 0) { if (!a) { copy_to(b, 0); return; } int x = use(a, 2), y = use(b, 1); t0(); MOV(x, 0); ADD(y, 0); return; }
	if (!a) { constant(d, 0); return; }
	if (z0 == a && d - k0 >= -128 && d - k0 < 128) { if (d != k0) ADDI(d - k0, 0); k0 = d; return; }
	int h = use(a, 2); t0(); add_imm(h, 0, d); z0 = a; k0 = d;
}
/* Words that lie near each other are read from one address in r1 */
static int near_base(int a, int b, s32 d, int writes) {
	if (b >= 0 || !a || d & 3 || (q.konst >> a & 1)) return 0; if (z1 == a && d - k1 >= 0 && d - k1 <= 60) return 1;
	s32 lo = d, hi = d; int n = 0;
	for (int i = now_at; i < nins && i < now_at + 9; i++) {
		u32 op = ins[i].op; int c = op >> 26; if (i > now_at && (c == 32 || c == 36) && A(op) == a) { s32 e = IMM(op), l = e < lo ? e : lo, h = e > hi ? e : hi; if (!(e & 3) && h - l <= 60) { lo = l; hi = h; n++; } }
		if (ins[i].i.w >> a & 1 || ins[i].i.kind != K_PLAIN) break; if (ins[i].i.is & (F_FPU | F_LINE)) break; if (c == 31 && !(ins[i].i.w & ALL_CR)) break;
	}
	if (!n) return 0; int h = use(a, 2); t1(); add_imm(h, 1, lo); ADD(3, 1); z1 = a; k1 = lo; return 1;
}
#define MEM_KIND(b, h, w) (size == 1 ? (b) : size == 2 ? (h) : (w))
static void load(int d, int a, int b, s32 disp, int size, int is_signed) {
	u32 v; int slow = slow_kind(ins[now_at].pc) & AT_SLOW; if (base_const(a, b, disp, &v) && !(PHYS(v) < RAM_SIZE && v >> 30 >= 2 && v >> 28 != 0xE)) slow = 1;
	if (slow) { ea(a, b, disp); z0 = -1; constant(size, 1); call(jit_get); if (size == 2 && is_signed) EXTSW(0, 0); done(d, 0); return; }
	if (size == 4 && near_base(a, b, disp, 0)) { int h = def(d, 2); AT1(); LDL(disp - k1, 1, h); done(d, h); return; }
	ea(a, b, disp); if (size != 4) { z0 = -1; XORI0(size == 1 ? 3 : 2); } int h = def(d, 2); AT(size); E(MEM_KIND(0x000C, 0x000D, 0x000E) | h << 8 | 3 << 4);
	if (size == 1) EXTUB(h, h); else if (size == 2 && !is_signed) EXTUW(h, h); done(d, h);
}
static void fifo_or_slow(int size) {                /* r1 to r0, which is probably the door of the graphics chip */
	constant(0xCC008000, 2); CMPEQ(2, 0); u16 *j = o; E(0x8900); call(size == 1 ? jit_put1 : size == 2 ? jit_put2 : jit_put4); u16 *k = o; E(0xA000); NOP();
	j[0] |= o - j - 2; MOV(1, 0); call(size == 1 ? jit_fifo1 : size == 2 ? jit_fifo2 : jit_fifo4); k[0] |= o - k - 2;
}
static void store_r1(int a, int b, s32 disp, int size, int kind, u32 v, int known) {        /* the slow ways: the value is in r1 */
	if (known && v == 0xCC008000) { t0(); MOV(1, 0); call(size == 1 ? jit_fifo1 : size == 2 ? jit_fifo2 : jit_fifo4); return; }
	ea(a, b, disp); z0 = -1; if (kind & AT_FIFO && !known) fifo_or_slow(size); else call(size == 1 ? jit_put1 : size == 2 ? jit_put2 : jit_put4);
}
static int slow_store(int a, int b, s32 disp, u32 *v, int *known) { int k = slow_kind(ins[now_at].pc); *known = base_const(a, b, disp, v); if (*known && !(PHYS(*v) < RAM_SIZE && *v >> 30 >= 2 && *v >> 28 != 0xE)) k |= AT_SLOW; return k; }
static void ea_keep1(int a, int b, s32 d) {         /* as ea(), but r1 has a value already */
	u32 v; if (b < 0 || base_const(a, b, d, &v) || !a) { ea(a, b, d); return; } int x = use(a, 2); t0(); MOV(x, 0); x = use(b, 2); ADD(x, 0);
}
static void store(int s, int a, int b, s32 disp, int size) {
	u32 v; int known, k = slow_store(a, b, disp, &v, &known);
	if (k) { if (b >= 0 && !known) { copy_to(s, 1); ea_keep1(a, b, disp); z0 = -1; if (k & AT_FIFO) fifo_or_slow(size); else call(size == 1 ? jit_put1 : size == 2 ? jit_put2 : jit_put4); } else { copy_to(s, 1); store_r1(a, b, disp, size, k, v, known); } return; }
	if (size == 4 && near_base(a, b, disp, 1)) { int h = use(s, 2); AT1(); STL(h, disp - k1, 1); return; }
	int h = host[s] >= 0 ? use(s, 1) : -1; if (h < 0) { if (b >= 0) { copy_to(s, 1); h = 1; ea_keep1(a, b, disp); } else { ea(a, b, disp); h = use(s, 2); } } else ea(a, b, disp);
	if (size != 4) { z0 = -1; XORI0(size == 1 ? 3 : 2); } AT(size); E(MEM_KIND(0x0004, 0x0005, 0x0006) | 3 << 8 | h << 4);
}
static void update(int a, int b, s32 disp) {        /* the address becomes the base */
	if (is_const(a) && (b < 0 || is_const(b))) { set_const(a, q.val[a] + (b < 0 ? (u32)disp : q.val[b])); return; }
	int h = use(a, 1), z = z1; if (h == 1) z = -1;
	if (b >= 0) { int y = use(b, 2); ADD(y, h); done(a, h); return; }
	if (disp >= -128 && disp < 128) ADDI(disp, h); else { constant(disp, 2); ADD(2, h); }
	int y = z0, x = k0; s32 k = k1; done(a, h); if (y == a && h != 0) { z0 = a; k0 = x - disp; } if (z == a) { z1 = a; k1 = k - disp; }
}
static void store_multi(int s, int a, s32 disp) {
	int h = use(a ? a : 0, 2); if (slow_kind(ins[now_at].pc) || !a) { step(ins[now_at].pc); return; } t1(); add_imm(h, 1, disp); ADD(3, 1);
	for (int r = s, k = 0; r < 32; r++, k += 4) { if (k > 60) { ADDI(64, 1); k = 0; } int x = use(r, 2); AT1(); STL(x, k, 1); }
}
static void load_multi(int d, int a, s32 disp) {
	if (slow_kind(ins[now_at].pc) || !a) { step(ins[now_at].pc); return; } int h = use(a, 2); t1(); add_imm(h, 1, disp); ADD(3, 1);
	for (int r = d, k = 0; r < 32; r++, k += 4) { if (k > 60) { ADDI(64, 1); k = 0; } int x = def(r, 2); AT1(); LDL(k, 1, x); done(r, x); } z1 = -1;
}
/* floats and doubles */
static void f_load(int d, int a, int b, s32 disp) {
	u32 v; int slow = slow_kind(ins[now_at].pc); if (base_const(a, b, disp, &v) && !(PHYS(v) < RAM_SIZE && v >> 30 >= 2)) slow = 1; mode(0);
	ea(a, b, disp); int h = fdef(d, 2); if (slow) { z0 = -1; constant(4, 1); call(jit_get); LDSFPUL(0); FSTS(h); } else { AT(4); E(0xF006 | h << 8 | 3 << 4); } s_done(d, h);
}
static void f_store(int s, int a, int b, s32 disp) {
	u32 v; int known, k = slow_store(a, b, disp, &v, &known), h = f0_of(s, 2); mode(0);
	if (k) { t1(); FLDS(h); STSFPUL(1); if (b >= 0 && !known) { ea_keep1(a, b, disp); z0 = -1; if (k & AT_FIFO) fifo_or_slow(4); else call(jit_put4); } else store_r1(a, b, disp, 4, k, v, known); return; }
	ea(a, b, disp); AT(4); E(0xF007 | 3 << 8 | h << 4);
}
static int later(int r) { for (int i = now_at + 1; i < nins; i++) { if ((ins[i].i.fr | ins[i].i.fw) >> r & 1) return 1; } return 0; }
static void dd_load(int d, int a, int b, s32 disp) {
	ea(a, b, disp); if (slow_kind(ins[now_at].pc)) { step(ins[now_at].pc); kind_s(d, 0); return; } t1(); z0 = -1; AT(4); E(0x000E | 1 << 8 | 3 << 4); ADDI(4, 0); AT(4); E(0x000E | 2 << 8 | 3 << 4);      /* r1: high, r2: low */
	if (d >= 14 && !later(d) && !has_loop) {        /* most likely a function puts back what it has saved: it may have been a float */
		int off = 64 + d * 8; kind_s(d, 0); q.ws &= ~BIT(d); q.ks &= ~BIT(d); q.fin &= ~BIT6(d); q.fdirty &= ~BIT6(d);
		MOVI(off >> 2, 0); E(0x4008); E(0x0026 | 13 << 8); ADDI(4, 0); E(0x0016 | 13 << 8);       /* as it is */
		MOV(1, 0); MOV(2, 1); call(jit_fit1); u16 *j = o; E(0x8B00); MOVI(off >> 2, 0); E(0x4008); E(0xF007 | 13 << 8); j[0] |= o - j - 2;
		MOVT(1); constant(d, 2); SHLD(2, 1); constant(~BIT(d), 2); GLD(G_SINGLE); AND(2, 0); OR(1, 0); GST(G_SINGLE); t0(); t1(); return;
	}
	kind_s(d, 0); fp_at(d); E(0x0026 | 13 << 8); ADDI(4, 0); E(0x0016 | 13 << 8);
}
static void dd_store(int s, int a, int b, s32 disp) {
	if (slow_kind(ins[now_at].pc)) { is_s(s); step(ins[now_at].pc); return; }
	if (is_s(s)) { d_load(s, 0); mode(0); ea(a, b, disp); z0 = -1; AT(4); E(0xF007 | 3 << 8); ADDI(4, 0); AT(4); E(0xF017 | 3 << 8); return; }
	ea(a, b, disp); z0 = -1; int off = 64 + s * 8; MOV(0, 2); ADD(3, 2); fp_at(s); (void)off; t1(); E(0x000E | 1 << 8 | 13 << 4); ADDI(4, 0); E(0x000E | 0 << 8 | 13 << 4); here(); STL(0, 0, 2); here(); STL(1, 4, 2);
}
/* pairs: the kind of number in memory is in a register that nearly never changes; the block is made for what it has now */
static float scale_of(int s) { s = s << 26 >> 26; float k = 1; for (; s > 0; s--) k *= .5f; for (; s < 0; s++) k *= 2; return k; }
static void pairs(int is_load, int d, int a, int b, s32 disp, int one, int g) {
	u32 v, c = cpu.gqr[g]; int k = slow_kind(ins[now_at].pc), known = base_const(a, b, disp, &v); if (known && !(PHYS(v) < RAM_SIZE && v >> 30 >= 2 && v >> 28 != 0xE)) k |= AT_SLOW; cpu_gqr_used |= 1u << g;
	int type = (is_load ? c >> 16 : c) & 7, sh = (is_load ? c >> 24 : c >> 8) & 63, size = type < 4 ? 4 : type & 1 ? 2 : 1; mode(0);
	if (is_load) {
		if (k) { step(ins[now_at].pc); kind_s(d, 1); kind_p(d, 1); return; }
		int n = one ? 1 : 2, h[2] = { fdef(d, 2), fdef(d + 32, 3) }; kind_s(d, 1); kind_p(d, 1);
		if (type < 4) { ea(a, b, disp); z0 = -1; AT(4); E(0xF006 | h[0] << 8 | 3 << 4); if (!one) { ADDI(4, 0); AT(4); E(0xF006 | h[1] << 8 | 3 << 4); } }
		else {
			ea(a, b, disp); z0 = -1; t1(); MOV(0, 1); if (sh) { float f = scale_of(sh); u32 w; memcpy(&w, &f, 4); constant(w, 2); LDSFPUL(2); FSTS(1); }
			for (int i = 0; i < n; i++) { if (i) { MOV(1, 0); ADDI(size, 0); } XORI0(size == 1 ? 3 : 2); AT(size); E((size == 1 ? 0x000C : 0x000D) | 2 << 8 | 3 << 4); if (type == 4) EXTUB(2, 2); if (type == 5) EXTUW(2, 2); LDSFPUL(2); FLOAT(h[i]); if (sh) FOP(2, 1, h[i]); }
		}
		if (one) FLDI1(h[1]); fdone(d, h[0]); fdone(d + 32, h[1]); return;
	}
	int fifo_ = k & AT_FIFO || (known && v == 0xCC008000);
	if (k && !(fifo_ && type < 4)) { is_s(d); is_p(d); step(ins[now_at].pc); return; }
	make_s(d); int h0 = f0_of(d, 2), h1 = one ? -1 : f1_of(d, 3); mode(0);
	if (k) { for (int i = 0; i < 2 - one; i++) { t1(); FLDS(i ? h1 : h0); STSFPUL(1); if (known) store_r1(a, b, disp, 4, k, v, 1); else { ea_keep1(a, b, disp); z0 = -1; if (i) ADDI(0, 0); fifo_or_slow(4); } } return; }
	ea(a, b, disp); z0 = -1;
	if (type < 4) { AT(4); E(0xF007 | 3 << 8 | h0 << 4); if (!one) { ADDI(4, 0); AT(4); E(0xF007 | 3 << 8 | h1 << 4); } return; }
	t1(); MOV(0, 1); if (sh) { float f = 1 / scale_of(sh); u32 w; memcpy(&w, &f, 4); constant(w, 2); LDSFPUL(2); FSTS(1); }
	static const s32 low[] = { 0, 0, -128, -32768 }, high[] = { 255, 65535, 127, 32767 };
	for (int i = 0; i < 2 - one; i++) {
		FMOV(i ? h1 : h0, 0); if (sh) FOP(2, 1, 0); FTRC(0); STSFPUL(0); constant(low[type - 4], 2); CMPGE(2, 0); BT(0); MOV(2, 0); constant(high[type - 4], 2); CMPGT(2, 0); BF(0); MOV(2, 0);
		MOV(0, 2); MOV(1, 0); if (i) ADDI(size, 0); XORI0(size == 1 ? 3 : 2); AT(size); E((size == 1 ? 0x0004 : 0x0005) | 3 << 8 | 2 << 4);
	}
}

/* ---- the FPU */
static void mac(int a, int c, int b, int d, int neg_b, int neg_all) {       /* d = a * c + b with signs; hosts; d may be one of them. fr0, fr1 are used */
	if (a) FMOV(a, 0); if (neg_all) FNEG(0); int nb = neg_b != neg_all;
	if (d == b && d != c) { if (nb) FNEG(d); FOP(14, c, d); return; }
	FMOV(b, 1); if (nb) FNEG(1); FOP(14, c, 1); if (d != 1) FMOV(1, d);
}
static int all_s(u64 m) { int s = 1; for (int r = 0; r < 32; r++) if (m >> r & 1) s &= is_s(r); return s; }
static void op59(u32 op, int d, int a, int b, int c) {
	int y = op >> 1 & 31;
	if (!all_s((u32)ins[now_at].i.fr)) {
		if (y == 24) { d_load(b, 2); mode(0); FLDI1(0); FLDS(0); mode(1); FCNVSD(0); FOP(3, 2, 0); }
		else if (y >= 25) { d_load(a, 0); d_load(c, 2); mode(1); FOP(2, 2, 0); if (y > 25) { d_load(b, 2); mode(1); if (y == 28 || y == 30) FOP(1, 2, 0); else FOP(0, 2, 0); if (y >= 30) FNEG(0); } }
		else { d_load(a, 0); d_load(b, 2); mode(1); FOP(y == 18 ? 3 : y == 20 ? 1 : 0, 2, 0); }
		FCNVDS(0); int h = fdef(d, 2); FSTS(h); mode(0); s_done(d, h); return;
	}
	mode(0); int h = fdef(d, 2), x, z;
	if (y == 24) { x = fuse(b, 1); FLDI1(0); FOP(3, x, 0); FMOV(0, h); s_done(d, h); return; }
	if (y == 25 || y == 21) { x = fuse(a, 2); z = fuse(y == 25 ? c : b, 3); int k = y == 25 ? 2 : 0; if (h == z) FOP(k, x, h); else { if (h != x) FMOV(x, h); FOP(k, z, h); } s_done(d, h); return; }
	if (y == 20 || y == 18) { x = fuse(a, 2); z = fuse(b, 3); int k = y == 20 ? 1 : 3; if (h == z && h != x) { FMOV(x, 0); FOP(k, z, 0); FMOV(0, h); } else { if (h != x) FMOV(x, h); FOP(k, z, h); } s_done(d, h); return; }
	x = fuse(a, 0); z = fuse(c, 3); int w = fuse(b, 1); mac(x, z, w, h, y == 28 || y == 30, y >= 30); s_done(d, h);
}
static void op63(u32 op, int d, int a, int b, int c) {
	int y = op >> 1 & 31;
	if (y & 16) {
		if (y == 23) {
			if (!is_s(a) || !is_s(b) || !is_s(c)) { if (is_s(b) != is_s(c)) { step(ins[now_at].pc); q.ks &= ~BIT(d); return; } int s = is_s(b); step(ins[now_at].pc); kind_s(d, s); return; }
			int p = q.kp >> d & 1, x = fuse(a, 2), s = fuse(b, 3), t = fuse(c, 1), h = fdef(d, 2); (void)p; mode(0); FLDI0(0); FOP(4, x, 0); BT(0); FOP(5, 0, x); FMOV(t, 0); BT(0); FMOV(s, 0); FMOV(0, h); kind_s(d, 1); fdone(d, h); return;
		}
		if (y == 26) { int x = f0_of(b, 2); mode(0); FMOV(x, 0); FSRRA(0); int h = fdef(d, 0); if (h) FMOV(0, h); kind_s(d, 1); fdone(d, h); return; }
		if (y >= 25) { d_load(a, 0); d_load(c, 2); mode(1); FOP(2, 2, 0); if (y > 25) { d_load(b, 2); mode(1); if (y == 28 || y == 30) FOP(1, 2, 0); else FOP(0, 2, 0); if (y >= 30) FNEG(0); } }
		else { d_load(a, 0); d_load(b, 2); mode(1); FOP(y == 18 ? 3 : y == 20 ? 1 : 0, 2, 0); }
		d_done(0, d); return;
	}
	switch (X10(op)) {
	case 0: case 32: compared(M_FLOAT, d >> 2, a, b, 0); return;
	case 12: if (is_s(b)) { int x = fuse(b, 2); s_done(d, x); } else { d_load(b, 0); mode(1); FCNVDS(0); int h = fdef(d, 2); FSTS(h); mode(0); s_done(d, h); } return;
	case 14: case 15: {
		if (X10(op) == 14) {                        /* to the nearest */
			step(ins[now_at].pc); kind_s(d, 0); return;
		}
		if (is_s(b)) { int x = fuse(b, 2); mode(0); FTRC(x); } else { d_load(b, 0); mode(1); FTRC(0); mode(0); } t1(); STSFPUL(1);
		kind_s(d, 0); fp_at(d); E(0x0016 | 13 << 8); constant(0xFFF80000, 2); ADDI(4, 0); E(0x0026 | 13 << 8); return;
	}
	case 40: case 72: case 136: case 264: {
		int k = X10(op);
		if (is_s(b)) { int x = fuse(b, 2), h = fdef(d, 2); mode(0); if (x != h) FMOV(x, h); if (k == 40) FNEG(h); else if (k != 72) { FABS(h); if (k == 136) FNEG(h); } kind_s(d, 1); fdone(d, h); return; }
		fp_at(b); t1(); E(0x000E | 1 << 8 | 13 << 4); ADDI(4, 0); E(0x000E | 2 << 8 | 13 << 4);        /* r1: low, r2: high */
		if (k != 72) { t0(); if (k == 40) { SHLL(2); MOVT(0); XORI0(1); SHLR(0); E(0x4225); } else { SHLL(2); if (k == 136) E(0x0018); else E(0x0008); E(0x4225); } }        /* rotcr */
		kind_s(d, 0); fp_at(d); E(0x0016 | 13 << 8); ADDI(4, 0); E(0x0026 | 13 << 8); return;
	}
	}
	step(ins[now_at].pc);
}
static void op4(u32 op, int d, int a, int b, int c) {
	int y = op >> 1 & 31, x = X10(op), h0 = fdef(d, 2), h1 = fdef(d + 32, 3);
	for (int r = 0; r < 32; r++) if (((u32)ins[now_at].i.fr | (u32)(ins[now_at].i.fr >> 32)) >> r & 1) make_s(r);
	if (x == 0 || x == 32 || x == 64 || x == 96) { if (x < 64) compared(M_FLOAT, d >> 2, a, b, 0); else { is_p(a); is_p(b); compared(M_PAIR1, d >> 2, a, b, 0); } return; }
	/* results are made in fr0 - fr3 where a later step still needs the old value */
	switch (x) {
	case 40: case 72: case 136: case 264: { int p = is_p(b), u = f0_of(b, 2), w = p ? f1_of(b, 3) : -1; mode(0); if (u != h0) FMOV(u, h0); if (p && w != h1) FMOV(w, h1); for (int i = 0; i < 1 + p; i++) { int h = i ? h1 : h0; if (x == 40) FNEG(h); else if (x != 72) { FABS(h); if (x == 136) FNEG(h); } } if (p) { kind_s(d, 1); kind_p(d, 1); fdone(d, h0); fdone(d + 32, h1); } else s_done(d, h0); return; }
	case 528: case 560: case 592: case 624: { int u = x < 592 ? f0_of(a, 0) : f1_of(a, 0), w = x == 528 || x == 592 ? f0_of(b, 1) : f1_of(b, 1); mode(0); if (u) FMOV(u, 0); if (w != 1) FMOV(w, 1); kind_s(d, 1); kind_p(d, 1); fdone(d, 0); fdone(d + 32, 1); return; }
	}
	switch (y) {
	case 10: case 11: { int u = f0_of(a, 0), w = f1_of(b, 1); mode(0); FMOV(u, 2); FOP(0, w, 2); int k = y == 10 ? f1_of(c, 3) : f0_of(c, 3); mode(0); if (k != 3) FMOV(k, 3); kind_s(d, 1); kind_p(d, 1); if (y == 10) { fdone(d, 2); fdone(d + 32, 3); } else { fdone(d, 3); fdone(d + 32, 2); } return; }
	case 12: case 13: { int k = y == 12 ? f0_of(c, 1) : f1_of(c, 1), u = f0_of(a, 2), w; mode(0); if (k != 1) FMOV(k, 1); if (u != 2) FMOV(u, 2); int p = is_p(a); if (p) { w = f1_of(a, 3); if (w != 3) FMOV(w, 3); FOP(2, 1, 3); } FOP(2, 1, 2); if (p) { kind_s(d, 1); kind_p(d, 1); fdone(d, 2); fdone(d + 32, 3); } else s_done(d, 2); return; }
	case 18: case 20: case 21: case 25: {
		int z = y == 25 ? c : b, k = y == 18 ? 3 : y == 20 ? 1 : y == 21 ? 0 : 2, p = is_p(a) | is_p(z), u = f0_of(a, 2), w = f0_of(z, 1); mode(0); FMOV(u, 0); FOP(k, w, 0);
		if (p) { u = f1_of(a, 2); w = f1_of(z, 1); mode(0); if (u != 2) FMOV(u, 2); FOP(k, w, 2); kind_s(d, 1); kind_p(d, 1); fdone(d + 32, 2); FMOV(0, 2); fdone(d, 2); } else { if (fhost[d] < 0) { FMOV(0, 2); s_done(d, 2); } else s_done(d, 0); } return;
	}
	case 14: case 15: case 28: case 29: case 30: case 31: {
		int nb = y == 28 || y == 30, all = y >= 30;
		for (int i = 0; i < 2; i++) {               /* the second one first, as the first one may be needed for it */
			int s = !i; if (s && !is_p(a) && !is_p(b) && (y < 16 || !is_p(c))) continue;
			int u = s ? f1_of(a, 0) : f0_of(a, 0), k = y == 14 ? f0_of(c, 2) : y == 15 ? f1_of(c, 2) : s ? f1_of(c, 2) : f0_of(c, 2); if (!is_s(c) || !is_s(a) || !is_s(b)) { mode(0); }
			/* fr0 must not be touched by loading */
			int w = s ? f1_of(b, 1) : f0_of(b, 1); mode(0); mac(u, k, w, 1, nb, all);
			if (s) FMOV(1, 3); else { int p = is_p(a) | is_p(b) | (y >= 16 && is_p(c)); if (p) { kind_s(d, 1); kind_p(d, 1); fdone(d, 1); fdone(d + 32, 3); } else { kind_s(d, 1); kind_p(d, 0); fdone(d, 1); } }
		}
		return;
	}
	case 24: { int u = f0_of(b, 1), p = is_p(b); mode(0); FLDI1(0); FOP(3, u, 0); FMOV(0, 2); if (p) { u = f1_of(b, 1); mode(0); FLDI1(0); FOP(3, u, 0); FMOV(0, 3); kind_s(d, 1); kind_p(d, 1); fdone(d, 2); fdone(d + 32, 3); } else s_done(d, 2); return; }
	case 26: { int u = f0_of(b, 1), p = is_p(b); mode(0); FMOV(u, 2); FSRRA(2); if (p) { u = f1_of(b, 1); FMOV(u, 3); FSRRA(3); kind_s(d, 1); kind_p(d, 1); fdone(d, 2); fdone(d + 32, 3); } else s_done(d, 2); return; }
	case 23: {
		for (int s = 1; s >= 0; s--) { int u = s ? f1_of(a, 1) : f0_of(a, 1); mode(0); int w = s ? f1_of(b, 2) : f0_of(b, 2), k; if (w != 2) FMOV(w, 2); FLDI0(0); FOP(4, u, 0); BT(0); FOP(5, 0, u); k = s ? f1_of(c, 0) : f0_of(c, 0); if (k != 0) FMOV(k, 0); BT(0); FMOV(2, 0); if (s) FMOV(0, 3); else FMOV(0, 2); }
		kind_s(d, 1); kind_p(d, 1); fdone(d, 2); fdone(d + 32, 3); return;
	}
	}
	step(ins[now_at].pc);
}

/* ---- one instruction */
static void logic(int k, int s, int b, int d) {     /* 28 and, 60 andc, 444 or, 412 orc, 316 xor, 476 nand, 124 nor, 284 eqv */
	if (k == 444 && s == b) { if (is_const(s)) { u32 v = q.val[s]; set_const(d, v); } else if (s != d) { int h = use(s, 2); done(d, h); } else if (host[d] < 0 && 0) {} return; }
	if (is_const(s) && is_const(b)) { u32 x = q.val[s], y = q.val[b]; set_const(d, k == 28 ? x & y : k == 60 ? x & ~y : k == 444 ? x | y : k == 412 ? x | ~y : k == 316 ? x ^ y : k == 476 ? ~(x & y) : k == 124 ? ~(x | y) : ~(x ^ y)); return; }
	if (k == 124 && s == b) { int x = use(s, 2), h = def(d, 2); NOT(x, h); done(d, h); return; }
	int x = use(s, 1), y = use(b, 2), h = def(d, 2);
	if (k == 60 || k == 412) { NOT(y, t0()); if (k == 60) AND(x, 0); else OR(x, 0); done(d, 0); return; }
	int o_ = k == 28 || k == 476 ? 0 : k == 444 || k == 124 ? 1 : 2; if (h == y) { int t = x; x = y; y = t; } if (h != x) MOV(x, h);
	if (o_ == 0) AND(y, h); else if (o_ == 1) OR(y, h); else XOR(y, h); if (k == 476 || k == 124 || k == 284) NOT(h, h); done(d, h);
}
static void op31(u32 op, int d, int a, int b) {
	int x = X10(op), h, y, z;
	switch (x) {
	case 266: if (is_const(a) && is_const(b)) { set_const(d, q.val[a] + q.val[b]); rc(d); return; } if (is_const(b) && !is_const(a)) { int t = a; a = b; b = t; }
		if (is_const(a) && (s32)q.val[a] >= -128 && (s32)q.val[a] < 128) { y = use(b, 2); h = def(d, 2); add_imm(y, h, q.val[a]); done(d, h); rc(d); return; }
		y = use(a, 1); z = use(b, 2); h = def(d, 2); if (h == y) ADD(z, h); else { if (h != z) MOV(z, h); ADD(y, h); } done(d, h); rc(d); return;
	case 40: y = use(a, 1); z = use(b, 2); h = def(d, 2); if (h == y && h != z) { MOV(z, t0()); SUB(y, 0); done(d, 0); } else { if (h != z) MOV(z, h); SUB(y, h); done(d, h); } rc(d); return;
	case 10: y = use(a, 1); z = use(b, 2); MOV(z, t0()); E(8); ADDC(y, 0); done(d, 0); MOVT(0); z0 = -1; if (ins[now_at].calive) GST(G_CA); rc(d); return;
	case 138: carry_in(0); y = use(a, 1); z = use(b, 2); MOV(z, t0()); ADDC(y, 0); done(d, 0); z0 = -1; carry_out(0); rc(d); return;
	case 202: case 234: carry_in(0); y = use(a, 1); constant(x == 234 ? ~0u : 0, 2); ADDC(y, 2); done(d, 2); carry_out(0); rc(d); return;
	case 8: y = use(a, 1); z = use(b, 2); MOV(z, t0()); E(8); SUBC(y, 0); done(d, 0); z0 = -1; carry_out(1); rc(d); return;
	case 136: carry_in(1); y = use(a, 1); z = use(b, 2); MOV(z, t0()); SUBC(y, 0); done(d, 0); z0 = -1; carry_out(1); rc(d); return;
	case 200: case 232: carry_in(1); y = use(a, 1); constant(x == 232 ? ~0u : 0, 2); SUBC(y, 2); done(d, 2); carry_out(1); rc(d); return;
	case 104: y = use(a, 1); h = def(d, 2); NEG(y, h); done(d, h); rc(d); return;
	case 235: y = use(a, 1); z = use(b, 2); h = def(d, 2); MULL(y, z); E(0x001A | h << 8); done(d, h); rc(d); return;
	case 75: case 11: y = use(a, 1); z = use(b, 2); h = def(d, 2); E((x == 75 ? 0x300D : 0x3005) | z << 8 | y << 4); E(0x000A | h << 8); done(d, h); rc(d); return;
	case 491: case 459: copy_to(b, 2); copy_to(a, 0); t1(); MOV(2, 1); call(x == 491 ? jit_divs : jit_divu); done(d, 0); rc(d); return;
	case 0: compared(M_SIGNED, d >> 2, a, is_const(b) ? -1 : b, q.val[b]); return;
	case 32: compared(M_UNSIGNED, d >> 2, a, is_const(b) ? -1 : b, q.val[b]); return;
	case 28: case 60: case 444: case 412: case 316: case 476: case 124: case 284: logic(x, d, b, a); rc(a); return;
	case 954: y = use(d, 2); h = def(a, 2); EXTSB(y, h); done(a, h); rc(a); return;
	case 922: y = use(d, 2); h = def(a, 2); EXTSW(y, h); done(a, h); rc(a); return;
	case 26: copy_to(d, 0); call(jit_clz); done(a, 0); rc(a); return;
	case 19: call(jit_mfcr); done(d, 0); return;
	case 371: cycles_off(q.cycles + TIME_COST); q.cycles = 0; constant((a | b << 5) == 269, 0); call(jit_time); z0 = z1 = -1; done(d, 0); return;
	case 144: {
		int n = 0; for (int i = 0; i < 8; i++) n += op >> (19 - i) & 1; y = use(d, n > 1 ? 1 : 0); if (n > 1 && y != 1) { MOV(y, t1()); y = 1; }
		for (int i = 7, at = 0; i >= 0; i--) if (op >> (19 - i) & 1) { int k = 28 - i * 4 - at; if (n > 1) { if (k) { shr(1, k); at += k; } MOV(1, t0()); } else { if (y) MOV(y, t0()); z0 = -1; if (k) shr(0, k); } ANDI0(15); GSTB(G_CR + i); z0 = -1; }
		if (n > 1) z1 = -1; if (cmp.kind && op >> (19 - cmp.field) & 1) no_compare(); return;
	}
	case 24: case 536:
		copy_to(b, 0); ANDI0(63); y = use(d, 2); t1(); MOV(y, 1); if (x == 24) { MOV(0, 2); SHLD(2, 1); } else { NEG(0, 2); SHLD(2, 1); } TSTI0(32); BT(0); MOVI(0, 1); done(a, 1); rc(a); return;
	case 792:
		if (ins[now_at].calive) { copy_to(b, 1); copy_to(d, 0); call(jit_sraw); done(a, 0); rc(a); return; }
		copy_to(b, 0); ANDI0(63); y = use(d, 2); t1(); MOV(y, 1); TSTI0(32); NEG(0, 2); BT(0); MOVI(-31, 2); SHAD(2, 1); done(a, 1); rc(a); return;       /* a distance of 0 goes to the left by 0 */
	case 824: {
		int n = b; y = use(d, 1);
		if (ins[now_at].calive) { if (!n) { MOVI(0, t0()); GST(G_CA); } else { if (y != 1) { MOV(y, t1()); } t0(); MOVI(0, 0); CMPPZ(1); u16 *j = o; E(0x8900); constant((1u << n) - 1, 2); TST(2, 1); BT(0); MOVI(1, 0); j[0] |= o - j - 2; GST(G_CA); y = 1; } }
		h = def(a, 1); if (h != y) MOV(y, h); if (n == 1) E(0x4021 | h << 8); else if (n) { constant(-n, 2); SHAD(2, h); } done(a, h); rc(a); return;
	}
	case 83: t0(); GLD(G_MSR); done(d, 0); return;
	case 339: if (kept_at(a | b << 5) >= 0) { t0(); GLD(kept_at(a | b << 5)); done(d, 0); return; } y = use((a | b << 5) == 8 ? LR : CTR, 0); done(d, y); return;
	case 467:
		if ((a | b << 5) == 1) { keep_compare(); y = use(d, 1); t0(); constant(0xC000007F, 2); MOV(y, 0); AND(2, 0); GST(G_XER); if (ins[now_at].calive) { constant(-29, 2); MOV(y, 0); SHLD(2, 0); E(0xC901); GST(G_CA); } return; }
		if (kept_at(a | b << 5) >= 0) { y = use(d, 0); if (y) { t0(); MOV(y, 0); } GST(kept_at(a | b << 5)); return; }
		if (is_const(d)) { set_const((a | b << 5) == 8 ? LR : CTR, q.val[d]); return; } y = use(d, 2); done((a | b << 5) == 8 ? LR : CTR, y); return;
	case 23: load(d, a, b, 0, 4, 0); return; case 87: load(d, a, b, 0, 1, 0); return; case 279: load(d, a, b, 0, 2, 0); return; case 343: load(d, a, b, 0, 2, 1); return;
	case 55: case 119: case 311: case 375: if (d == b) { step(ins[now_at].pc); return; }        /* the index is gone when the base needs it */
		if (x == 55) load(d, a, b, 0, 4, 0); else if (x == 119) load(d, a, b, 0, 1, 0); else load(d, a, b, 0, 2, x == 375); update(a, b, 0); return;
	case 151: store(d, a, b, 0, 4); return; case 215: store(d, a, b, 0, 1); return; case 407: store(d, a, b, 0, 2); return;
	case 183: store(d, a, b, 0, 4); update(a, b, 0); return; case 247: store(d, a, b, 0, 1); update(a, b, 0); return; case 439: store(d, a, b, 0, 2); update(a, b, 0); return;
	case 534: load(d, a, b, 0, 4, 0); y = use(d, 2); h = def(d, 2); SWAPB(y, h); SWAPW(h, h); SWAPB(h, h); done(d, h); return;
	case 790: load(d, a, b, 0, 2, 0); y = use(d, 2); h = def(d, 2); SWAPB(y, h); done(d, h); return;
	case 662: case 918: step(ins[now_at].pc); return;
	case 535: f_load(d, a, b, 0); return; case 567: f_load(d, a, b, 0); update(a, b, 0); return; case 663: f_store(d, a, b, 0); return; case 695: f_store(d, a, b, 0); update(a, b, 0); return;
	case 599: dd_load(d, a, b, 0); return; case 631: dd_load(d, a, b, 0); update(a, b, 0); return; case 727: dd_store(d, a, b, 0); return; case 759: dd_store(d, a, b, 0); update(a, b, 0); return;
	case 983: if (is_s(d) || slow_kind(ins[now_at].pc)) { step(ins[now_at].pc); return; } ea(a, b, 0); z0 = -1; MOV(0, 2); ADD(3, 2); fp_at(d); E(0x000E | 13 << 4); here(); STL(0, 0, 2); return;
	case 54: case 86: case 470: case 982: case 1014: ea(a, b, 0); z0 = -1; constant(x == 982 ? 2 : x == 1014 ? 1 : 0, 1); call(jit_line); return;
	case 246: case 278: case 758: case 598: case 854: case 306: case 566: case 370: return;
	}
	step(ins[now_at].pc);
}
static void cr_logic(u32 op, int d, int a, int b) {
	int x = X10(op), s = 8 >> (d & 3); t0();
	if (x == 0) { GLDB(G_CR + (a >> 2)); GSTB(G_CR + (d >> 2)); return; } if (x == 150) return;
	if (a == b && (x == 193 || x == 289 || x == 129 || x == 417)) { GLDB(G_CR + (d >> 2)); if (x == 289 || x == 417) ORI0(s); else ANDI0(15 & ~s); GSTB(G_CR + (d >> 2)); return; }
	t1(); GLDB(G_CR + (a >> 2)); TSTI0(8 >> (a & 3)); MOVT(1); GLDB(G_CR + (b >> 2)); TSTI0(8 >> (b & 3)); MOVT(2);       /* r1, r2: 1 if the bit is not set */
	switch (x) {                                    /* r1 = the opposite of the result */
	case 449: AND(2, 1); break; case 33: AND(2, 1); MOVI(1, 2); XOR(2, 1); break; case 257: OR(2, 1); break; case 225: OR(2, 1); MOVI(1, 2); XOR(2, 1); break;
	case 193: XOR(2, 1); MOVI(1, 2); XOR(2, 1); break; case 289: XOR(2, 1); break;
	case 129: MOVI(1, 0); XOR(0, 2); OR(2, 1); break; case 417: MOVI(1, 0); XOR(0, 2); AND(2, 1); break;       /* a and not b; a or not b */
	}
	GLDB(G_CR + (d >> 2)); ORI0(s); TST(1, 1); BT(0); XORI0(s); GSTB(G_CR + (d >> 2));
}
static void plain(u32 op) {
	int c = op >> 26, d = D(op), a = A(op), b = B(op), h, y; s32 k = IMM(op);
	switch (c) {
	case 7: if (is_const(a)) { set_const(d, q.val[a] * (u32)k); return; } y = use(a, 1); h = def(d, 2); if (k > 0 && !(k & (k - 1))) { int n = 0; while (1 << n < k) n++; if (h == 2) { MOV(y, t0()); shl(0, n); done(d, 0); } else { if (h != y) MOV(y, h); shl(h, n); done(d, h); } return; } constant(k, 2); MULL(2, y); E(0x001A | h << 8); done(d, h); return;
	case 8: y = use(a, 1); constant(k, 2); E(8); SUBC(y, 2); done(d, 2); carry_out(1); return;
	case 12: case 13: y = use(a, 1); if (ins[now_at].calive) { constant(k, 2); E(8); ADDC(y, 2); done(d, 2); carry_out(0); } else { h = def(d, 1); add_imm(y, h, k); done(d, h); } if (c == 13) compared(M_SIGNED, 0, d, -1, 0); return;
	case 14: case 15: if (c == 15) k = (s32)((u32)k << 16); if (!a) { set_const(d, k); return; } if (is_const(a)) { set_const(d, q.val[a] + k); return; }
		y = use(a, 1); h = def(d, 1); if (a == d && z1 == a && h > 1) { s32 kk = k1; add_imm(y, h, k); done(d, h); z1 = a; k1 = kk - k; } else { add_imm(y, h, k); done(d, h); } return;
	case 10: compared(M_UNSIGNED, d >> 2, a, -1, (u16)op); return; case 11: compared(M_SIGNED, d >> 2, a, -1, k); return;
	case 19: cr_logic(op, d, a, b); return;
	case 20: {
		u32 m = mask_of(C(op), op >> 1 & 31); if (m == ~0u) { y = use(d, 1); h = def(a, 0); rotate_mask(y, h, b, m); done(a, h); rc(a); return; }
		y = use(d, 2); t0(); rotate_mask(y, 0, b, m); int x = use(a, 1); if (x != 1) { h = x; } else h = 1; t1(); constant(~m, 2); AND(2, h); OR(0, h); done(a, h); rc(a); return;
	}
	case 21: { u32 m = mask_of(C(op), op >> 1 & 31); if (is_const(d)) { set_const(a, rotl(q.val[d], b) & m); rc(a); return; } y = use(d, 0); h = def(a, 0); if (h == y && (host[d] != host[a])) h = 0; if (m < 255 && h != 0 && a != d && 0) h = t0(); if (y == 0 || h == 0) t0(); rotate_mask(y, h, b, m); done(a, h); rc(a); return; }
	case 23: { u32 m = mask_of(C(op), op >> 1 & 31); copy_to(b, 1); MOVI(31, 2); AND(2, 1); y = use(d, 2); t0(); MOV(y, 0); SHLD(1, 0); ADDI(-32, 1); if (y != 2) MOV(y, 2); SHLD(1, 2); OR(2, 0); and_mask(0, m); done(a, 0); rc(a); return; }
	case 24: case 25: case 26: case 27: case 28: case 29: {
		u32 v = c & 1 ? op << 16 : (u16)op; int w = c < 26 ? 1 : c < 28 ? 2 : 0; if (is_const(d)) { u32 x = q.val[d]; set_const(a, w == 1 ? x | v : w == 2 ? x ^ v : x & v); if (!w) compared(M_SIGNED, 0, a, -1, 0); return; }
		if (w && !v) { if (a != d) { y = use(d, 2); done(a, y); } return; }
		if (!w && (v == 255 || v == 0xFFFF)) { y = use(d, 2); h = def(a, 2); if (v == 255) EXTUB(y, h); else EXTUW(y, h); done(a, h); compared(M_SIGNED, 0, a, -1, 0); return; }
		if (v < 256) { copy_to(d, 0); z0 = -1; if (w == 1) ORI0(v); else if (w == 2) XORI0(v); else ANDI0(v); done(a, 0); } else { y = use(d, 1); h = def(a, 1); if (h != y) MOV(y, h); constant(v, 2); if (w == 1) OR(2, h); else if (w == 2) XOR(2, h); else AND(2, h); done(a, h); }
		if (!w) compared(M_SIGNED, 0, a, -1, 0); return;
	}
	case 31: op31(op, d, a, b); return;
	case 32: load(d, a, -1, k, 4, 0); return; case 34: load(d, a, -1, k, 1, 0); return; case 40: load(d, a, -1, k, 2, 0); return; case 42: load(d, a, -1, k, 2, 1); return;
	case 33: load(d, a, -1, k, 4, 0); update(a, -1, k); return; case 35: load(d, a, -1, k, 1, 0); update(a, -1, k); return; case 41: load(d, a, -1, k, 2, 0); update(a, -1, k); return; case 43: load(d, a, -1, k, 2, 1); update(a, -1, k); return;
	case 36: store(d, a, -1, k, 4); return; case 38: store(d, a, -1, k, 1); return; case 44: store(d, a, -1, k, 2); return;
	case 37: store(d, a, -1, k, 4); update(a, -1, k); return; case 39: store(d, a, -1, k, 1); update(a, -1, k); return; case 45: store(d, a, -1, k, 2); update(a, -1, k); return;
	case 46: load_multi(d, a, k); return; case 47: store_multi(d, a, k); return;
	case 48: f_load(d, a, -1, k); return; case 49: f_load(d, a, -1, k); update(a, -1, k); return; case 52: f_store(d, a, -1, k); return; case 53: f_store(d, a, -1, k); update(a, -1, k); return;
	case 50: dd_load(d, a, -1, k); return; case 51: dd_load(d, a, -1, k); update(a, -1, k); return; case 54: dd_store(d, a, -1, k); return; case 55: dd_store(d, a, -1, k); update(a, -1, k); return;
	case 56: case 57: case 60: case 61: k = (s32)(op << 20) >> 20; pairs(c < 60, d, a, -1, k, op >> 15 & 1, op >> 12 & 7); if (c & 1) update(a, -1, k); return;
	case 59: op59(op, d, a, b, C(op)); return; case 63: op63(op, d, a, b, C(op)); return;
	case 4: { int z = op >> 1 & 31; if (z == 6 || z == 7) { pairs(z == 6, d, a, b, 0, op >> 10 & 1, op >> 7 & 7); if (op >> 6 & 1) update(a, b, 0); return; } op4(op, d, a, b, C(op)); return; }
	}
	step(ins[now_at].pc);
}

/* ---- a block */
static inline void count(u8 *n, u64 m) {             /* one more for each bit */
	for (int k = 0; k < 2; k++, n += 32) for (u32 w = (u32)(m >> (k ? 32 : 0)), r = 0; w; w >>= 1, r++) { if (!(w & 255)) { w >>= 8; r += 8; if (!w) break; } n[r] += w & 1; }
}
static void find_places(void) {                     /* which registers get a place */
	static u8 n[64], f[64]; memset(n, 0, sizeof n); memset(f, 0, sizeof f); used_regs = 0; u64 fpu = 0; written = fwritten = 0;
	for (int i = 0; i < nins; i++) {
		const Info *x = &ins[i].i; written |= x->w; fwritten |= x->fw; if (x->kind >= K_STEP || ins[i].op >> 26 == 46 || ins[i].op >> 26 == 47) continue;
		count(n, x->r); count(n, x->w); if (!(x->is & F_DOUBLE)) { if (x->fr) count(f, x->fr); if (x->fw) count(f, x->fw); }
	}
	memset(host, -1, sizeof host); memset(fhost, -1, sizeof fhost);
	for (int h = 4; h < 12; h++) { int b = -1, most = has_loop ? 0 : 1; for (int r = 0; r < 34; r++) if (host[r] < 0 && n[r] > most) { most = n[r]; b = r; } if (b < 0) break; host[b] = h; used_regs |= BIT6(b); }
	for (int h = 4; h < 16; h++) { int b = -1, most = has_loop ? 0 : 1; for (int r = 0; r < 64; r++) if (fhost[r] < 0 && f[r] > most) { most = f[r]; b = r; } if (b < 0) break; fhost[b] = h; fpu |= BIT6(b); }
}
static u32 target_of(u32 op, u32 pc) { return (op & 2 ? 0 : pc) + (op >> 26 == 18 ? (s32)((op & 0x3FFFFFC) << 6) >> 6 : (s32)(s16)(op & 0xFFFC)); }
enum { END_JUMP, END_RET, END_CTR, END_INTERP };
static int crowded;                                 /* the program is so large that not all of it has room: no piece of it twice, then */
#ifndef DENSE
#define DENSE 4
#endif
static int begins(u32 pc, int fpu) { for (int i = heads[HEAD(pc)]; i; i = blocks[i].next) if (blocks[i].pc == pc && blocks[i].mode == fpu) return 1; return 0; }
static int scan(u32 pc, int most, int fpu) {        /* follows the program; how it ends */
	nins = 0; has_loop = 0; u32 lr = 0; int parts = 1; start_pc = pc;
	while (nins < most) {
		if (nins && ins[nins - 1].pc + 4 != pc && is_code(pc) && native_at(PHYS(pc)) >= 0) { end_pc = pc; return END_JUMP; }
		if (!is_code(pc) || (crowded && nins >= DENSE && pc != start_pc && begins(pc, fpu))) { end_pc = pc; return END_JUMP; }
		if (nins && pc == start_pc) { has_loop = 1; end_pc = pc; return END_JUMP; }
		if (nins && ins[nins - 1].pc + 4 != pc) { for (int i = 0; i < nins; i++) if (ins[i].pc == pc) { end_pc = pc; return END_JUMP; } if (++parts > PARTS) { end_pc = pc; return END_JUMP; } }
		u32 op = RAM32(PHYS(pc)); typeof(&ins[0]) x = &ins[nins++]; x->op = op; x->pc = pc; x->fused = 0; about(op, &x->i);
		if (!fpu && x->i.is & F_FPU) x->i.kind = K_END;
		if (op == 0x48000000) { end_pc = pc; x->i.kind = K_END; return END_INTERP; }
		switch (x->i.kind) {
		case K_JUMP: if (op & 1) lr = pc + 4; pc = target_of(op, pc); continue;
		case K_COND: if (target_of(op, pc) == start_pc) has_loop = 1; break;
		case K_RET: if (D(op) & 16) { if (op & 1 || !lr) return END_RET; pc = lr; lr = 0; continue; } break;
		case K_CTR: if (D(op) & 16) return END_CTR; break;
		case K_END: return END_INTERP;
		default: if (x->i.w >> LR & 1) lr = 0;
		}
		pc += 4;
	}
	end_pc = pc; return END_JUMP;
}
static int compares(int i, int *a, int *b) {        /* does this one leave something to compare behind? Which registers? a, b: -1: none */
	u32 op = ins[i].op; int c = op >> 26, x = X10(op); *b = -1;
	if (c == 10 || c == 11) { *a = A(op); return 1; } if (c == 31 && (x == 0 || x == 32)) { *a = A(op); *b = B(op); return 1; }
	if (c == 63 || c == 4) { *a = -1; return ins[i].i.w & ALL_CR ? 2 : 0; } if (c == 19) return 0;
	*a = c == 13 || (c == 31 && ((x & 511) == 266 || (x & 511) == 40 || (x & 511) == 104 || (x & 31) == 10 || (x & 31) == 8 || (x & 31) == 11)) ? D(op) : A(op); return 1;
}
static void look_back(int end) {                    /* from the end: which conditions and carries are read later, and which comparisons can wait for their jump */
	const u64 all = ~0ull; u64 l = end == END_RET ? (ins[nins - 1].op & 1 ? all : ~RET_DEAD) : end == END_JUMP ? live_from(end_pc, 24).r : all; l |= before;
	for (int i = nins - 1; i >= 0; i--) {
		const Info *x = &ins[i].i; u64 r = x->r; ins[i].crlive = (x->w & l & ALL_CR) != 0; ins[i].calive = (x->w & l) >> CA & 1;
		if (x->kind == K_STEP || x->kind == K_END || x->kind >= K_MSR) { l = all; continue; }
		l &= ~x->w;
		if (x->kind == K_COND || ((x->kind == K_RET || x->kind == K_CTR) && !(D(ins[i].op) & 16))) {
			u32 op = ins[i].op; if (x->kind == K_COND) l |= live_from(target_of(op, ins[i].pc), 16).r; else l |= x->kind == K_RET ? ~RET_DEAD : all; l |= before;
			if (!(D(op) & 16) && (A(op) & 3) != 3) {
				u64 w = 0, fw = 0; int f = A(op) >> 2;
				for (int k = i - 1; k >= 0; k--) {
					const Info *y = &ins[k].i; if (y->kind >= K_STEP) break;
					if (y->w & ALL_CR) { int a, b, c; if (y->w & CRB(f) && (c = compares(k, &a, &b)) && (c == 2 ? !(fw & (y->fr | y->fr >> 32)) : !(w >> a & 1) && !(b >= 0 && w >> b & 1))) { ins[i].fused = 1; r &= ~CRB(f); } break; }
					w |= y->w; fw |= y->fw;
				}
			}
		}
		l |= r;
	}
}
static int is_idle(int n) {                         /* goes round and round until an interrupt changes something */
	u64 w = 0, fw = 0, r = 0, fr = 0;
	for (int i = 0; i < n; i++) { const Info *x = &ins[i].i; if (x->kind > K_COND || x->is & (F_STORE | F_LINE) || (x->is & F_LOAD && slow_kind(ins[i].pc)) || ins[i].op & 1 && x->kind != K_PLAIN) return 0; r |= x->r & ~w; fr |= x->fr & ~fw; w |= x->w; fw |= x->fw; }
	return !(r & w) && !(fr & fw);
}
static void back_edge(void) {                       /* to the beginning of the loop; and if the time is up, out of it */
	State keep = q; int d = double_on; mode(0);
	Sets l = live_from(start_pc, 24); q.fdirty &= l.f | fbefore; q.dirty &= l.r | used_regs | before; int ok = 1;
	u32 n = q.ws, t = ~(q.ts ^ cpu.single) & n; if (n & ~t & bk->cs) ok = 0; u32 pn = q.wp, pt = ~(q.tp ^ cpu.pair) & pn; if (pn & ~pt & bk->cp) ok = 0;
	if (ok && !idle && bk->loops < 3) {
		bk->cs |= t; bk->vs = (bk->vs & ~t) | (q.ts & t); bk->cp |= pt; bk->vp = (bk->vp & ~pt) | (q.tp & pt); bits_out(n & ~t, q.ts, G_SINGLE); bits_out(pn & ~pt, q.tp, G_PAIR); q.ws = q.wp = 0;
		write_back(~loop_s.in); fp_store(~loop_s.fin); q.konst &= loop_s.in;
		for (int r = 0; r < 34; r++) if (loop_s.in >> r & 1) use(r, 1); for (int v = 0; v < 64; v++) if (loop_s.fin >> v & 1) fuse(v, 1);
		q.dirty |= loop_s.dirty; q.fdirty |= loop_s.fdirty;
		cycles_off(q.cycles); q.cycles = 0; if (bk->loops < 3) bk->back[bk->loops++] = o - bk->code; CMPPL(12); int k = (int)(loop_at - o) - 2; if (k >= -128) E(0x8900 | (k & 255)); else { BF(1); k--; if (k < -2048) longjmp(too_long, 1); E(0xA000 | (k & 0xFFF)); NOP(); }
	} else if (idle) { MOVI(0, 12); q.cycles = 0; }
	flush(); jump_code(start_pc, q.cycles); q = keep; double_on = d; z0 = z1 = -1;
}
static int long_way;
static void cond_exit(int t, u32 to) {              /* goes there if T is t */
	if (to == start_pc && has_loop) {
		if (long_way) { E(t ? 0x8901 : 0x8B01); u16 *j = o; E(0xA000); NOP(); back_edge(); int k = o - j - 2; if (k > 2047) longjmp(too_long, 1); j[0] |= k; return; }
		u16 *j = o; E(t ? 0x8B00 : 0x8900); back_edge(); int k = o - j - 2; if (k > 127) longjmp(too_long, 3); j[0] |= k; return;
	}
	out_if(t, to, X_JUMP, 0);
}
static void new_state(u32 v) {                      /* mtmsr. Mostly it only allows or forbids interrupts */
	int d = D(ins[now_at].op), h; (void)v; mode(0); copy_to(d, 1); t0(); GLD(G_MSR); MOV(0, 2); XOR(1, 2); MOV(1, 0); GST(G_MSR); constant(0x42030, 0); z0 = -1; TST(0, 2); (void)h;
	out_if(0, ins[now_at].pc + 4, X_MSR, 0); MOV(1, 0); SWAPB(0, 0); TSTI0(0x80); BT(2); GLD(G_WAIT); TST(0, 0); out_if(0, ins[now_at].pc + 4, X_MSR, 0);
}
#ifdef BLOCK_LIST
#include <stdio.h>
#endif
#ifdef __linux__
#include <stdio.h>
static u32 only_show;
#endif
/* What goes to the graphics chip comes in rows of numbers. They are put together in memory first and handed over all at once. Instructions
 * in between may be anything that stays in the block and writes no memory */
typedef struct { u32 bytes; u8 n, size[31]; } Row;
u32 jit_row[20]; static Row row_kind[128]; static int row_kinds, row_end, row_to, row_r1; static u8 row_off[MOST + 4]; static const Row *row;
extern int cp_linked; void jit_row_slow(u32 a, const Row *r) {            /* the door of something else, or it is nearly full */
	if (a == 0xCC008000 && cp_linked && fifo_n + r->bytes >= FIFO_SIZE - 64) gx_run();
	for (u32 i = 0, at = 0; i < r->n; at += r->size[i++]) mem_write(a, r->size[i] == 4 ? jit_row[at >> 2] : r->size[i] == 2 ? ((u16 *)jit_row)[at >> 1 ^ 1] : ((u8 *)jit_row)[at ^ 3], r->size[i]);
}
static int row_size(int i) { switch (ins[i].op >> 26) { case 36: case 52: return 4; case 38: return 1; case 44: return 2; } return 0; }
static void row_look(int i) {                       /* does one begin here? */
	if (!row_size(i)) return; int a = A(ins[i].op), last = i, n = 0, off = 0; s32 disp = (s16)ins[i].op; u32 v; if (!a) return;
	if (is_const(a) ? q.val[a] + disp != 0xCC008000 : !(slow_kind(ins[i].pc) & AT_FIFO)) return; static Row w; memset(&w, 0, sizeof w); (void)v;
	for (int k = i; k < nins; k++) {
		const Info *x = &ins[k].i; int size = row_size(k); if (x->kind != K_PLAIN) break; if (!(x->is & F_STORE)) { if (x->w >> a & 1) break; continue; }
		if (!size || A(ins[k].op) != a || (s16)ins[k].op != disp || off & (size - 1) || off + size > 64 || n == 31) break;
		row_off[k] = off; w.size[n++] = size; off += size; last = k;
	}
	if (n < 2) return; w.n = n; w.bytes = off; int k = 0; while (k < row_kinds && memcmp(&row_kind[k], &w, sizeof w)) k++; if (k == 128) return; if (k == row_kinds) row_kind[row_kinds++] = w;
	row = &row_kind[k]; row_end = last; row_to = i; row_r1 = -2;
}
static void row_store(int i) {
	u32 op = ins[i].op; int d = D(op), size = row_size(i), off = row_off[i]; const u16 *was = o; int h = op >> 26 == 52 ? f0_of(d, 2) : use(d, 2); if (op >> 26 == 52) mode(0);
	if (row_r1 != i - 1 || (o != was && (op >> 26 == 52 || h != 2))) { t1(); constant((u32)(uintptr_t)jit_row, 1); } row_r1 = i;
	if (op >> 26 == 52) { t0(); MOVI(off, 0); E(0xF007 | 1 << 8 | h << 4); } else if (size == 4) STL(h, off, 1); else { t0(); MOVI(off ^ (size == 2 ? 2 : 3), 0); E((size == 2 ? 0x0005 : 0x0004) | 1 << 8 | h << 4); }
	if (i != row_end) return;
	ea(A(op), -1, (s16)op); z0 = -1; t1(); constant((u32)(uintptr_t)row, 1); call(jit_fifo_row); row_end = -1;
}
static int room_for(int i) { const Info *x = &ins[i].i; int c = ins[i].op >> 26; return x->kind == K_STEP || (c == 31 && X10(ins[i].op) == 144) ? 110 : c == 46 || c == 47 ? 14 + 3 * (32 - D(ins[i].op)) : c == 56 || c == 60 || c == 57 || c == 61 || c == 4 ? 90 : x->kind == K_COND && target_of(ins[i].op, ins[i].pc) == start_pc ? 120 : x->is & F_FPU ? 60 : 44; }
static int translate_(u32 pc, int most, int loops) {
	int fpu = cpu.msr >> 13 & 1, end = scan(pc, most, fpu); long_way = !loops; if (!nins) return 0;
	before = fbefore = 0; { u64 w = 0, fw = 0; for (int i = 0; i < nins; i++) { if (ins[i].i.kind == K_JUMP && ins[i].op & 1) before = w, fbefore = fw; w |= ins[i].i.w; fw |= ins[i].i.fw; } }
	find_places(); look_back(end); memset(&q, 0, sizeof q); q.cycles = 0; nlit = nouts = nwheres = 0; z0 = z1 = -1; double_on = 0; cmp.kind = M_NONE; idle = 0;
	while ((uintptr_t)o & 31) NOP(); int i = nblocks; if (i >= BLOCKS - 1 || o > code_end - 8192) longjmp(too_long, 2);
	bk = &blocks[i]; memset(bk, 0, sizeof *bk); bk->pc = pc; bk->code = o; bk->mode = fpu; int f = 0; for (int k = 0; k < nins; k++) if (ins[k].i.is & F_FPU && ins[k].i.kind != K_END) f = 1;
	static u32 *check[4]; if (f) {
		GLD(G_SINGLE); lit_(0, 1, &check[0]); XOR(1, 0); lit_(0, 2, &check[1]); TST(2, 0); out_if(0, pc, X_RETAG, 0); GLD(G_PAIR); lit_(0, 1, &check[2]); XOR(1, 0); lit_(0, 2, &check[3]); TST(2, 0); out_if(0, pc, X_RETAG, 0);
	}
	bk->body = o - bk->code; CMPPL(12); out_if(0, pc, X_TIME, 0);
	int nat = native_at(PHYS(pc)); if (nat >= 0 && !has_loop) { constant((u32)(uintptr_t)natives[nat].run, 1); call(jit_try); E(0x2008); out_if(0, pc, X_BACK, LR); jit_stats.natives++; }        /* if it did nothing the original follows */
	if (has_loop) {
		int n = 0; while (n < nins && !(ins[n].i.kind == K_COND && target_of(ins[n].op, ins[n].pc) == pc)) n++; idle = is_idle(n < nins ? n + 1 : n);
		for (int r = 0; r < 34; r++) if (host[r] >= 0) use(r, 1);
		u64 fr = 0; for (int k = 0; k < nins; k++) fr |= ins[k].i.fr; for (int v = 0; v < 64; v++) if (fhost[v] >= 0 && fr >> v & 1 && (v < 32 ? is_s(v) : is_p(v - 32))) fuse(v, 1);
		q.dirty = q.in & written; q.fdirty = q.fin & fwritten; loop_s = q; loop_at = o;
	}
	row_end = -1; misses = 0;
	for (now_at = 0; now_at < nins; now_at++) {
		u32 op = ins[now_at].op, at = ins[now_at].pc; const Info *x = &ins[now_at].i; q.cycles++;
		if (nouts && o - outs[0].at > 124 - room_for(now_at) - nouts * 2) island(1); else if (nlit && o - lit[0].at > 380) island(1); else if (nouts > 20 || nlit > 120) island(1);
		if (!(x->is & F_FPU)) mode(0);
		if (row_end < 0) row_look(now_at); if (row_end >= 0 && x->is & F_STORE) { row_store(now_at); continue; }
		switch (x->kind) {
		case K_PLAIN: plain(op); break;
		case K_STEP: step(at); break;
		case K_JUMP: if (op & 1) set_const(LR, at + 4); break;
		case K_COND: {
			int o_ = D(op); if (o_ & 16) { int h = use(CTR, 1); DT(h); done(CTR, h); cond_exit(o_ >> 1 & 1, target_of(op, at)); }
			else { int p = test_bit(A(op)); cond_exit(p == (o_ >> 3 & 1), target_of(op, at)); } break;
		}
		case K_RET: case K_CTR: if (!(D(op) & 16)) { int p = test_bit(A(op)); out_if(p == (D(op) >> 3 & 1), at, X_BACK, x->kind == K_RET ? LR : CTR); } break;
		case K_MSR: new_state(0); break;
		case K_GQR: { mode(0); const int h = use(D(op), 1); t0(); GLD(kept_at((op >> 16 & 31) | (op >> 6 & 0x3E0))); CMPEQ(h, 0); out_if(0, at, X_GQR, 0); break; }        /* translations depend on them, but nearly always it is the same again */
		case K_END: break;
		}
	}
	mode(0); u32 last = ins[nins - 1].op, at = ins[nins - 1].pc;
	switch (end) {
	case END_JUMP: if (end_pc == start_pc && has_loop) back_edge(); else { dead_gone(end_pc); flush(); jump_code(end_pc, q.cycles); } break;
	case END_RET: case END_CTR: if (last & 1) { if (end == END_RET) { copy_to(LR, 1); E(0x2F16); } set_const(LR, at + 4); flush(); if (end == END_RET) E(0x60F6); else GLD(G_CTR); jump_back_code(q.cycles); } else back_out(end == END_RET ? LR : CTR); break;
	case END_INTERP: flush(); if (last == 0x48000000) { MOVI(0, 12); constant(at, 0); go_to(jit_leave); } else { cycles_off(q.cycles - 1); constant(at, 0); go_to(jit_interp); } break;
	}
	island(0); if (f) { *check[0] = bk->vs; *check[1] = bk->cs; *check[2] = bk->vp; *check[3] = bk->cp; if (!bk->cs && !bk->cp) { /* nothing to check */ } }
	for (int k = 0; k < misses; k++) bk->miss[k] = (u16)((u16 *)miss_[k] - bk->code);
	/* what is known about it lies behind it */
	bk->size = o - bk->code; bk->parts = 0; Part *p = part_of(bk); for (int k = 0; k < nins; k++) { u32 w = PHYS(ins[k].pc) >> 2; if (k && ins[k].pc == ins[k - 1].pc + 4) p[bk->parts - 1].n++; else p[bk->parts++] = (Part){ w, 1 }; line_has[w >> 6] = 1; }
	bk->n = nwheres; Where *w = where_of(bk); memcpy(w, wheres, nwheres * sizeof *w); o = (u16 *)(((uintptr_t)(w + nwheres) + 3) & ~(uintptr_t)3);
	jit_flush_icache(bk->code, (u32)((u8 *)o - (u8 *)bk->code)); bk->next = heads[HEAD(pc)]; heads[HEAD(pc)] = i; nblocks++; jit_stats.blocks++;
#ifdef __linux__
	if (only_show == pc) { fprintf(stderr, "block %08x at %p,", pc, bk->code); for (int k = 0; k < bk->size; k++) fprintf(stderr, " %04x", bk->code[k]); fprintf(stderr, "\n"); }
#endif
#ifdef BLOCK_LIST                                   /* what comes for the first time, in its order: where do two machines part? */
	{ u32 h = 0; for (int k = 0; k < 32; k++) h = h * 31 + cpu.r[k]; printf("B %08lx %08lx r3 %08lx r4 %08lx r31 %08lx r28 %08lx lr %08lx\n", (unsigned long)pc, (unsigned long)h, (unsigned long)cpu.r[3], (unsigned long)cpu.r[4], (unsigned long)cpu.r[31], (unsigned long)cpu.r[28], (unsigned long)cpu.lr); }
#endif
	return i;
}
static void empty(void) { for (int t = 0; t < 2; t++) for (int i = 0; i < 1 << J_HASH; i++) tables[t][i].pc = 1; }
static u32 *learned[4096]; static int nlearned;
static u8 seen[8192];
static void flush_all(void) { code_end = code_base + CODE_SIZE / 2; first_end = NULL; memset(seen, 0, sizeof seen); o = code_base; nblocks = 1; nlinks = 1; nlearned = 0; memset(heads, 0, sizeof heads); memset(line_has, 0, sizeof line_has); empty(); all_void = 0; jit_stats.flushes++; cpu_gqr_used = 0; }
#ifdef __linux__                                    /* to find the block that is wrong: JMOST: its size, JLO and JHI: only these are translated, JSHOW: print it */
static u32 look_for(const char *n, u32 d) { const char *v = getenv(n); return v ? strtoul(v, NULL, 16) : d; }
static u32 only_lo, only_hi, only_most;
#else
#define only_most MOST
#endif
/* It is full. Programs that leave memory alone lend it: then there is a second place for code, and only when that is full too all begins anew */
static int more_to_go(void) {
	if (first_end || nblocks >= BLOCKS - 64 || nlinks >= LINKS - 256) return 0; if (!more && !more_asked) { more_asked = 1; more = jit_more_space(&more_n); } if (!more) return 0;
	first_end = o; o = more; code_end = more + more_n / 2; return 1;
}
int jit_give_back(void) { if (!more) return 0; flush_all(); jit_more_back(more, more_n); more = NULL; return 1; }        /* not while code runs */
static int translate(u32 pc) {
	static int most, loops; static u16 *from; static int links_; if (all_void) flush_all(); most = only_most; loops = 1;
	for (;;) {
		from = o; links_ = nlinks; int e = setjmp(too_long); if (!e) return translate_(pc, most, loops);
		o = from; nlinks = links_; if (e == 2) { crowded = 1; if (!more_to_go()) flush_all(); } else if (e == 3) { loops = 0; } else { most = most * 2 / 3; if (most < 2) most = 1; }
	}
}
static void unlink_to(Block *b) { for (int l = b->link; l; l = links[l].next) { u32 *s = links[l].site; s[0] = (u32)(uintptr_t)(s + 2); site_far(s); } b->link = 0; }
static void miss_to(Block *b, const void *f) { for (int k = 0; k < 2; k++) if (b->miss[k]) *(u32 *)(b->code + b->miss[k]) = (u32)(uintptr_t)f; }
static const u16 *door(const Block *b) { return b->head ? blocks[b->head].code : b->code; }
static void unchain(u32 pc, int mode) { for (int k = heads[HEAD(pc)]; k; k = blocks[k].next) if (blocks[k].pc == pc && blocks[k].mode == mode) { miss_to(&blocks[k], jit_retag); blocks[k].head = 0; } }
static void chain(int new) {                        /* it goes behind those that are there */
	const Block *b = &blocks[new]; int last = 0; for (int k = heads[HEAD(b->pc)]; k; k = blocks[k].next) if (k != new && blocks[k].pc == b->pc && blocks[k].mode == b->mode) { last = k; break; }
	if (last) { blocks[new].head = blocks[last].head ? blocks[last].head : last; miss_to(&blocks[last], b->code); }        /* the newest comes first in the list */
}
static void void_(int i) {
	Block *b = &blocks[i]; if (b->dead) return; unchain(b->pc, b->mode); b->dead = 1; unlink_to(b); for (int k = 0; k < b->loops; k++) { b->code[b->back[k]] = 8; jit_flush_icache(b->code + b->back[k], 2); }      /* clrt: a loop that runs leaves it */
	 u16 *h = &heads[HEAD(b->pc)]; while (*h && *h != i) h = &blocks[*h].next; if (*h) *h = b->next;
	for (int t = 0; t < 2; t++) { Place *p = &tables[t][b->pc >> 2 & ((1 << J_HASH) - 1)]; if (p->pc == b->pc) p->pc = 1; } for (int k = 0; k < nlearned; k++) learned[k][1] = 1; nlearned = 0;
}
void cpu_forget(u32 a, u32 n) {
	if (!++live_age) memset(lived, 0, sizeof lived), live_age = 1;
	if (!blocks || nblocks < 2 || !n) return; if (a >= RAM_SIZE) return; u32 z = a + n - 1; if (z >= RAM_SIZE) z = RAM_SIZE - 1; if (n >= RAM_SIZE) { all_void = 1; empty(); for (int i = 1; i < nblocks; i++) unlink_to(&blocks[i]); for (int k = 0; k < nlearned; k++) learned[k][1] = 1; nlearned = 0; memset(heads, 0, sizeof heads); return; }
	u32 l = a >> 8; while (l <= z >> 8 && !line_has[l]) l++; if (l > z >> 8) return;
	for (int i = 1; i < nblocks; i++) if (!blocks[i].dead) { const Part *p = part_of(&blocks[i]); for (int k = 0; k < blocks[i].parts; k++) if (p[k].w * 4u <= z && (p[k].w + p[k].n) * 4u > a) { void_(i); break; } }
}

/* ---- which block now? */
static int fits(const Block *b) { return !((cpu.single ^ b->vs) & b->cs) && !((cpu.pair ^ b->vp) & b->cp); }
static int as_float(int r, float *f) { if (cpu.single >> r & 1) { *f = cpu.f[r].s; return 1; } float g = (float)cpu.f[r].d; double d = g; if (memcmp(&d, &cpu.f[r].d, 8)) return 0; *f = g; return 1; }
static int change(const Block *b) {                 /* the registers become of the kinds the block expects, if nothing is lost */
	u32 m = (cpu.single ^ b->vs) & b->cs, p = (cpu.pair ^ b->vp) & b->cp; float f = 0;
	u32 any = m | p; for (int r = 0; r < 32 && any >> r; r++) { if (!(any >> r & 1)) continue; if (m >> r & 1 && b->vs >> r & 1 && !as_float(r, &f)) return 0; if (p >> r & 1 && !(b->vp >> r & 1)) { float g = (float)fget(r); if (memcmp(&g, &cpu.p1[r], 4)) return 0; } }
	for (int r = 0; r < 32 && any >> r; r++) {
		if (p >> r & 1) { if (b->vp >> r & 1) cpu.p1[r] = (float)fget(r); cpu.pair ^= BIT(r); }
		if (m >> r & 1) { if (b->vs >> r & 1) { as_float(r, &f); cpu.f[r].s = f; } else { double d = cpu.f[r].s; cpu.f[r].d = d; } cpu.single ^= BIT(r); }
	}
	jit_stats.retags++; return 1;
}
/* To translate a block costs as much as to interpret it a hundred times, and most of a program runs once or twice: only what
   comes more often is translated. A counter for each place, two places may share one */
#ifndef COLD
#define COLD 50
#endif
u32 jit_time_c(int high) {                          /* between two events only the instructions count: no 64 bits */
	static u64 at = ~0ull, off, base; static u32 rest; if (now != at || cpu.tb_off != off) { at = now; off = cpu.tb_off; const u64 t = by12(now); rest = (u32)now - (u32)t * 12; base = t + off; }
	const u32 low = (u32)base + (rest + (u32)(slice - cpu.left) * (u32)cpu_cost) / 12; return high ? (u32)(base >> 32) + (low < (u32)base) : low;
}
void jit_one(void); int jit_cold = COLD;
#define SEEN(pc) seen[((pc) >> 2 ^ (pc) >> 15) & 8191]
static int is_cold(u32 pc) { if (SEEN(pc) >= jit_cold) return 0; int fpu = cpu.msr >> 13 & 1; for (int i = heads[HEAD(pc)]; i; i = blocks[i].next) if (blocks[i].pc == pc && blocks[i].mode == fpu) return 0; return 1; }
static void run_cold(void) { u32 k; SEEN(cpu.pc & ~3u)++; do { k = RAM32(PHYS(cpu.pc)) >> 26; jit_one(); } while (cpu.left > 0 && (k < 16 || k > 19)); }        /* up to the next jump */
static Block *block_at(u32 pc) {
	int fpu = cpu.msr >> 13 & 1; if (all_void) flush_all(); int n = 0, often = 0;
	for (int i = heads[HEAD(pc)]; i; i = blocks[i].next) if (blocks[i].pc == pc && blocks[i].mode == fpu && fits(&blocks[i])) return &blocks[i];
	for (int i = heads[HEAD(pc)]; i; i = blocks[i].next) if (blocks[i].pc == pc && blocks[i].mode == fpu) { n++; if (blocks[i].changed < 40) { if (change(&blocks[i])) { blocks[i].changed++; return &blocks[i]; } } else if (blocks[i].changed == 40) often = i; }
	if (often && n >= 4) for (int i = heads[HEAD(pc)]; i; i = blocks[i].next) if (blocks[i].pc == pc && blocks[i].mode == fpu && change(&blocks[i])) return &blocks[i];
	if (n) jit_stats.variants++; int i = translate(pc); if (i && n) chain(i); return i ? &blocks[i] : NULL;
}
void jit_state(void);
const void *jit_find(void) {
	u32 pc; again: pc = cpu.pc & ~3u; if (!(cpu.msr & MSR_DR) || !is_code(pc)) return NULL;
#ifdef __linux__
	if (!only_hi) { only_lo = look_for("JLO", 0x80000000); only_hi = look_for("JHI", 0xFFFFFFFF); only_most = look_for("JMOST", MOST); only_show = look_for("JSHOW", 1); } if (pc < only_lo || pc >= only_hi) return NULL;
#elif defined ONLY_LO                               /* the same for the Dreamcast: EXTRA="-DONLY_LO=0x80000000 -DONLY_HI=0x80010000" */
	if (pc < ONLY_LO || pc >= ONLY_HI) return NULL;
#endif
	if (!all_void && is_cold(pc)) { if (cpu.left <= 0) return NULL; run_cold(); if (cpu.left <= 0) return NULL; goto again; }
	Block *b = block_at(pc); if (!b) return NULL; Place *p = &jit_table[pc >> 2 & ((1 << J_HASH) - 1)]; p->code = (u16 *)door(b); p->pc = pc; return b->code + b->body;
}
const void *jit_fit(void) { return jit_find(); }
const void *jit_link(u32 *site) {
	u32 pc = site[1]; cpu.pc = pc; if (is_cold(pc)) return jit_find(); u16 *was = code_base; int l = site[6]; u32 f = jit_stats.flushes; (void)was; const void *c = jit_find(); if (!c || jit_stats.flushes != f || all_void) return c;
	Block *b = block_at(pc); const Link *k = &links[l]; int known = !(b->cs & ~k->ks) && !((b->vs ^ k->ts) & b->cs) && !(b->cp & ~k->kp) && !((b->vp ^ k->tp) & b->cp);
	const u16 *to = known ? b->code + b->body : door(b); site[0] = (u32)(uintptr_t)to; Block *at = known || !b->head ? b : &blocks[b->head]; links[l].next = at->link; at->link = l; site_near(site, to); return c;
}
void jit_learn(u32 *site, u32 pc) {
	u32 f = jit_stats.flushes; cpu.pc = pc; if (is_cold(pc)) return; if (++site[3] > 60 || nlearned >= 4096) { site[2] = (u32)(uintptr_t)jit_jump; return; }        /* it goes here and there: the table is better, without us */ if (!jit_find() || jit_stats.flushes != f || all_void) return; Block *b = block_at(pc);
	if (site[1] == 1) learned[nlearned++] = site; site[0] = (u32)(uintptr_t)door(b); site[1] = pc;
}
void jit_one(void) { u32 op = RAM32(PHYS(cpu.pc)); cpu_step(op); cpu.pc = cpu.npc; cpu.left--; if (cpu.msr & 0x40000) cpu.msr &= ~0x40000u; jit_table = tables[cpu.msr >> 13 & 1]; }
void jit_state(void) { u32 v = cpu.msr; cpu.msr = v & ~0x40000u; if (v & MSR_EE && cpu.wait) cpu_soon(); else if (v & 0x40000) gc_idle(); jit_table = tables[cpu.msr >> 13 & 1]; }
void jit_line_c(u32 a, int what) { u32 op = what == 0 ? 54 : what == 1 ? 1014 : 982; u32 p = PHYS(a) & ~31u; if (op == 54) gx_flushed(p, 32); else if (op == 982) cpu_forget(p, 32); else if (a >> 28 == 0xE) { for (int i = 0; i < 32; i += 4) mem_write((a & ~31u) + i, 0, 4); } else mem_fill(p, 32); }

/* ---- an access to something that is not memory. f: everything that was in registers, in the order of jit_asm.S */
typedef struct { float fr[16]; u32 fpscr, fpul, macl, mach, pr, t, r12, r11, r10, r9, r8, r7, r6, r5, r4, r3, r1, r0, go, r2; } Frame;
u32 jit_fault_pc;
void jit_fault(Frame *f) {
	u32 at = jit_fault_pc; u16 i = *(u16 *)(uintptr_t)at;
#ifdef __linux__
	if (i == TEST_OP) { at += 2; i = *(u16 *)(uintptr_t)at; }
#endif
	 int n = i >> 8 & 15, m = i >> 4 & 15, size = 0, st = 0, fl = 0; u32 a = 0, v = 0; jit_stats.faults++;
	u32 *r[16] = { &f->r0, &f->r1, &f->r2, &f->r3, &f->r4, &f->r5, &f->r6, &f->r7, &f->r8, &f->r9, &f->r10, &f->r11, &f->r12 };
	switch (i >> 12) {
	case 0: a = f->r0 + *r[i & 8 ? m : n]; st = !(i & 8); size = 1 << (i & 3); break;
	case 1: a = *r[n] + (i & 15) * 4; st = 1; size = 4; break; case 5: a = *r[m] + (i & 15) * 4; size = 4; break;
	case 15: fl = 1; size = 4; if ((i & 15) == 6) a = f->r0 + *r[m]; else { a = f->r0 + *r[n]; st = 1; } break;
	}
	f->go = at + 2; u32 g = a - ((u32)J_SHIFT << 24); if (size == 1) g ^= 3; else if (size == 2) g ^= 2;
	if (st) { if (fl) memcpy(&v, &f->fr[m], 4); else v = *r[m]; mem_write(g, v, size); }
	else { v = mem_read(g, size); if (size == 1) v = (s8)v; else if (size == 2) v = (s16)v; if (fl) memcpy(&f->fr[n], &v, 4); else *r[n] = v; }
	f->r12 = cpu.left;
	/* whose instruction was it? It is made again, with a call */
	const u16 *c = (const u16 *)(uintptr_t)at; int lo = 1, hi = nblocks - 1; while (lo < hi) { int k = (lo + hi + 1) / 2; if (blocks[k].code <= c) lo = k; else hi = k - 1; }
	Block *b = &blocks[lo]; if (lo >= nblocks || c >= b->code + b->size) return; const Where *w = where_of(b); int k = 0; while (k < b->n && b->code + w[k].at != c) k++; if (k == b->n) return;
	*slow_slot(w[k].pc) |= st && PHYS(g) >> 12 == 0x0C008 ? AT_FIFO : AT_SLOW; void_(lo);
}
int jit_in_code(u32 pc) { const u16 *p = (const u16 *)(uintptr_t)pc; return first_end ? (p >= code_base && p < first_end) || (p >= more && p < o) : p >= code_base && p < o; }

void cpu_run(void) {
	jit_table = tables[cpu.msr >> 13 & 1];
	while (cpu.left > 0) {
		if (!(cpu.msr & MSR_DR) || !is_code(cpu.pc)) { if (PHYS(cpu.pc) >= RAM_SIZE) { static int once; if (!once++) gc_text("lost\n", 5); cpu.left = 0; return; } jit_one(); continue; }
		const void *c = jit_find(); if (cpu.left <= 0) break; if (!c) { jit_one(); continue; } jit_enter(c);
	}
}
#ifdef PROFILE
u8 *jit_base;
#endif
int jit_start(void) {
	blocks = malloc(BLOCKS * sizeof *blocks); links = malloc(LINKS * sizeof *links); if (!code_base) code_base = jit_code_space(CODE_SIZE); if (!blocks || !links || !code_base) return -1;
	crowded = more_asked = 0; flush_all();
#ifdef PROFILE
	jit_base = (u8 *)code_base;
#endif
	return 0;
}
#ifdef PROFILE
#include <stdio.h>
extern u8 *jit_base; void jit_who(const u16 *hits, int least) {          /* where the time goes, by block. hits: for each 16 bytes of code */
	for (int i = 1; i < nblocks; i++) { Block *b = &blocks[i]; int n = 0; for (u32 k = (u32)((u8 *)b->code - jit_base) >> 4; k < (u32)((u8 *)(b->code + b->size) - jit_base + 15) >> 4; k++) n += hits[k]; if (n > least) printf("PROJ %d %08lx (%d instructions, %d bytes)%s\n", n, (unsigned long)b->pc, part_of(b)->n, (int)b->size * 2, b->dead ? " dead" : ""); }
}
#endif
#ifdef CHECK
#include <stdio.h>
void jit_show(u32 pc) { for (int i = 1; i < nblocks; i++) if (!blocks[i].dead) { Block *b = &blocks[i]; printf("block %08x at %p, mode %d, floats %08x %08x\n", b->pc, b->code, b->mode, b->cs, b->vs); for (int k = 0; k < b->size; k++) printf("%04x%s", b->code[k], k % 16 == 15 ? "\n" : " "); printf("\n"); } (void)pc; }
#endif
