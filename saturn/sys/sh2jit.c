/* Translates programs of the Saturn's two SH-2 into code of the Dreamcast's SH-4.
 *
 * The SH-4 knows every instruction of the SH-2, so most of them stay what they are, with other registers. The work
 * is in the memory: addresses of the Saturn mean nothing here, and it stores numbers the other way round. High work
 * RAM is kept as 16-bit words in the order of the Dreamcast, so a word is one access and a long one more swap.w.
 *
 * A block starts where a jump goes to and ends with a jump that is always taken. Inside,
 *   - constants from the program are constants, and a jump to one goes there directly,
 *   - the range of a base register is checked once for all accesses near it (r9 then holds its host address),
 *   - additions to pointers wait until the end, T is only kept where somebody reads it,
 *   - what is unlikely (other memory, jumps that leave the loop) is behind the code that is run.
 * Loops that only wait give the rest of their time away. Code that is changed is translated again: every write to
 * work RAM looks whether its 256 bytes hold translated code, except pushes on the stack.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later, like Yabause, whose interpreter does the rare instructions. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <kos.h>
#include "sh2core.h"
#include "sh2int.h"
#include "memory.h"
#include "yabause.h"
#include "bios.h"
#include "cs2.h"
#include "scu.h"
#include "scsp.h"
#include "sh2jit.h"
#include "vdp1.h"
#include "vdp2.h"
#include "saturn.h"

extern opcodefunc opcodes[0x10000]; extern u16 *const scsp_chosen;
extern fetchfunc fetchlist[0x100];

int jit_enter(void *regs, int cycles, void *code, u8 *ram);
extern u8 jit_video[], jit_leave_time[], jit_leave_interp[], jit_leave_deopt[], jit_jump[], jit_link[];
extern u8 jit_rb[], jit_rw[], jit_rl[], jit_wb[], jit_ww[], jit_wl[], jit_wb_near[], jit_ww_near[], jit_wl_near[], jit_ptr[], jit_stc[], jit_ldc[], jit_rounds[], jit_count[], jit_div_r[], jit_div_w[], jit_div_go[], jit_frt_r[];
const int jit_pending_at = offsetof(SH2_struct, NumberOfInterrupts) - J_REGS;
const int jit_levels_at = offsetof(SH2_struct, interrupts) + offsetof(interrupt_struct, level) - sizeof(interrupt_struct) - J_REGS;      /* the highest is the last one */
_Static_assert(sizeof(interrupt_struct) == 2, "see jit_ldc");
struct { u32 pc; void *code; } jit_hash[1 << J_HASH] __attribute__((aligned(32)));
JitStats jit_stats;
struct { u8 *host, *marks; } jit_pages[4096] __attribute__((aligned(32)));

#define CODE_SIZE (2 << 20)
#define BLOCKS 12000
#define NODES 40000
#define LOOK 8192
#define MOST 96                                   /* instructions in a block */
#define PARTS 5                     /* pieces of the program in a block */
typedef struct Exit { void *literal; u32 target; struct Exit *next; } Exit;
typedef struct {
	u32 pc;
	struct { u32 lo, hi; } part[2 * PARTS]; int parts;     /* first the pieces, then their constants */
	u16 *code;
	Exit *in;
	u16 next, flags;
	u32 sum;                                  /* of the program it was made from */
} Block;
enum { DEAD = 1, ASIDE = 2, GUARDED = 4 };          /* from bit 3 on: its number in guards[] */
static u8 *arena;                   /* both contexts and the marks of high work RAM, see sh2jit.h */
#define MARK(slave) (arena + (slave) * 0x20000 + J_REGS + J_FLAGS)
#define low_mark (MARK(0) + 2 * J_FINE)            /* the same for low work RAM */
#define FINE(g) (MARK(0) + J_FINE)[((g) & 4095) + ((g) >> 12) * 2 * J_FINE]
u16 *code_base; static u16 *code_end, *o;
static Block *blocks; static int nblocks;
static struct { u16 block, next; } *nodes; static int nnodes, free_node;
/* Some programs write other instructions into their loops for every object (Burning Rangers), and soon the same ones again. Others
 * load the same program again for each scene, or start anew. What was translated is kept: it is void now but true
 * again when the program is what it was. By address, the last one first */
static u16 aside[1024], under[BLOCKS]; static int changing;      /* changing: there are words that are written again and again */
/* What is written again and again gets blocks that look themselves, when they are entered, whether these words are as they were when
 * the block was made. Such a write voids nothing then. If they are not, the block goes on in the next variant for the same
 * place, and at the end of this chain the program here looks for one, or makes it */
#define GUARDS 6
static struct { u32 at[GUARDS], is[GUARDS]; u8 half[GUARDS]; int n, front; void **other; } guards[256]; static int nguards;
/* All jumps to such a place go to `code` here, and from there to the variant that was right the last time: a program changes itself
 * for an object and then calls that for each of its points. If it is not right now, all are asked from the first one on.
 * r9 tells a variant who asks: the first one's address, or 0 when it is the turn of all */
static struct { void *front, *first; u32 pc; u16 *code; } fronts[256]; static int nfronts;
#define ENTRY(k) ((k)->flags & GUARDED ? fronts[guards[(k)->flags >> 3].front].code : (k)->code)
static struct { u32 at; int n; } rewritten[256];       /* words (their addresses / 4) and how often a write to them has voided something */
#define REWRITTEN(a) (rewritten + (((a) >> 2 ^ (a) >> 10) & 255))
static int is_rewritten(u32 a) { return REWRITTEN(a)->at == a >> 2 && REWRITTEN(a)->n >= 3 && REWRITTEN(a)->n < 1000; }
/* Constants that are written again and again (Grandia puts the parameters of its drawing loops there) are no part of the translation:
 * the block reads them from the memory. Their addresses, until the next flush: */
#define LIVES 1024
static u32 live_at[LIVES]; static int lives;
static u32 plain(u32 a) { a &= 0x07FFFFFC; return (a & 0x07F00000) == 0x00200000 ? a : 0x06000000 | (a & 0xFFFFF); }       /* all mirrors are one */
static int is_live(u32 a) {
	if (!lives) return 0;
	a = plain(a);
	for (int i = (a >> 2 ^ a >> 12) & (LIVES - 1); live_at[i]; i = (i + 1) & (LIVES - 1)) if (live_at[i] == a) return 1;
	return 0;
}
static u16 look[LOOK], granule[8192];
static u8 io_site[4096];            /* here a base register was no RAM once */
static int s_known, s_on;           /* the block has made sure that S is what it was when it was translated, for mac */
static int flush_wanted, bury_wanted;

#define WATCH 16                    /* what a processor that sleeps waits for, see consider() */
typedef struct { u32 pc, sp, pr; int still, cost, slept, counts, round, left; u8 reg[2]; s32 by[2]; u32 regs[16], sr, gbr, mach, macl; int n; struct { u32 at, val; const void *ram; u8 size; } w[WATCH];  u32 score, rest; s32 score_by; u32 tell, told; s8 often, step; } Nap;
static Nap nap[2], trial;

/* ---- which registers live where */
enum { PR = 16, GBR, G_T, G_COND, TMP, MACH = 30, MACL };
#define SLOT(g) ((g) - 7)
static const s8 host_of[32] = { 2, 3, 4, 5, 6, 7, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };

/* ---- what an instruction does */
typedef struct {
	u32 rd, wr;                       /* registers read and written; bits 16, 17: PR, GBR */
	u8 tr, tw;                        /* reads, writes T */
	u8 kind, cycles;
	/* memory */
	s8 base, val; u8 size, store, index; s8 post; u16 disp;
} Info;
enum { ALU, MEM, LITERAL, BRANCH, COND, INTERP, RMW, MACS, SETSR, LOCK };

static void info(u16 op, Info *f) {
	const int n = op >> 8 & 15, m = op >> 4 & 15, d = op & 15, i = op & 255;
	memset(f, 0, sizeof *f);
	f->cycles = 1; f->base = f->val = -1;
	const u32 N = 1u << n, M = 1u << m;
#define R(x) f->rd = (x)
#define W(x) f->wr = (x)
#define LD(b, v, s, dd) (f->kind = MEM, f->base = (b), f->val = (v), f->size = (s), f->disp = (dd))
#define ST(b, v, s, dd) (LD(b, v, s, dd), f->store = 1)
	switch (op >> 12) {
	case 0:
		switch (d) {
		case 2: if (m == 1) { R(1 << GBR); W(N); } else if (m == 0) { f->tr = 1; W(N); } else f->kind = INTERP; break;
		case 3: if (m == 0 || m == 2) { f->kind = BRANCH; R(N); if (!m) W(1 << PR); f->cycles = 2; } else f->kind = INTERP; break;
		case 4: case 5: case 6: ST(n, m, d - 4, 0); f->index = 1; R(N | M | 1); break;
		case 7: R(N | M); f->cycles = 2; break;
		case 8: if (op == 0x0008 || op == 0x0018) f->tw = 1; else if (op != 0x0028) f->kind = INTERP; break;
		case 9: if (op == 0x0019) f->tw = 1; else if (m == 2) { f->tr = 1; W(N); } else if (op != 9) f->kind = INTERP; break;
		case 10: if (m < 2) W(N); else if (m == 2) { R(1 << PR); W(N); } else f->kind = INTERP; break;
		case 11: if (op == 0x000B) { f->kind = BRANCH; R(1 << PR); f->cycles = 2; } else f->kind = INTERP; break;
		case 12: case 13: case 14: LD(m, n, d - 12, 0); f->index = 1; R(M | 1); W(N); break;
		case 15: f->kind = MACS; R(N | M); W(N | M); f->cycles = 3; f->size = 2; break;
		default: f->kind = INTERP;
		}
		break;
	case 1: ST(n, m, 2, d * 4); R(N | M); break;
	case 2:
		switch (d) {
		case 0: case 1: case 2: ST(n, m, d, 0); R(N | M); break;
		case 4: case 5: case 6: ST(n, m, d - 4, 0); f->post = -(1 << (d - 4)); R(N | M); W(N); break;
		case 7: case 8: case 12: R(N | M); f->tw = 1; break;
		case 9: case 10: case 11: case 13: R(N | M); W(N); break;
		case 14: case 15: R(N | M); break;
		default: f->kind = INTERP;
		}
		break;
	case 3:
		R(N | M);
		switch (d) {
		case 0: case 2: case 3: case 6: case 7: f->tw = 1; break;
		case 4: f->tr = f->tw = 1; W(N); break;
		case 5: case 13: f->cycles = 2; break;
		case 8: case 12: W(N); break;
		case 10: case 14: f->tr = 1; /* fall through */
		case 11: case 15: f->tw = 1; W(N); break;
		default: f->kind = INTERP;
		}
		break;
	case 4:
		switch (i) {
		case 0x0E: f->kind = SETSR; R(N); f->tw = 1; break;
		case 0x00: case 0x20: case 0x01: case 0x21: case 0x04: case 0x05: case 0x10: R(N); W(N); f->tw = 1; break;
		case 0x24: case 0x25: R(N); W(N); f->tw = f->tr = 1; break;
		case 0x11: case 0x15: R(N); f->tw = 1; break;
		case 0x08: case 0x18: case 0x28: case 0x09: case 0x19: case 0x29: R(N); W(N); break;
		case 0x02: case 0x12: ST(n, i == 2 ? MACH : MACL, 2, 0); f->post = -4; R(N); W(N); break;
		case 0x22: ST(n, PR, 2, 0); f->post = -4; R(N | 1 << PR); W(N); break;
		case 0x13: ST(n, GBR, 2, 0); f->post = -4; R(N | 1 << GBR); W(N); f->cycles = 2; break;
		case 0x06: case 0x16: LD(n, i == 6 ? MACH : MACL, 2, 0); f->post = 4; R(N); W(N); break;
		case 0x26: LD(n, PR, 2, 0); f->post = 4; R(N); W(N | 1 << PR); break;
		case 0x17: LD(n, GBR, 2, 0); f->post = 4; R(N); W(N | 1 << GBR); f->cycles = 3; break;
		case 0x0A: case 0x1A: R(N); break;
		case 0x2A: R(N); W(1 << PR); break;
		case 0x1B: f->kind = LOCK; R(N); f->tw = 1; f->cycles = 4; break;
		case 0x1E: R(N); W(1 << GBR); break;
		case 0x0B: f->kind = BRANCH; R(N); W(1 << PR); f->cycles = 2; break;
		case 0x2B: f->kind = BRANCH; R(N); f->cycles = 2; break;
		default:
			if (d == 15) { f->kind = MACS; R(N | M); W(N | M); f->cycles = 3; f->size = 1; }
			else f->kind = INTERP;
		}
		break;
	case 5: LD(m, n, 2, d * 4); R(M); W(N); break;
	case 6:
		R(M); W(N);
		if (d < 3) LD(m, n, d, 0);
		else if (d >= 4 && d < 7) { LD(m, n, d - 4, 0); f->post = 1 << (d - 4); W(N | M); }
		else if (d == 10) f->tr = f->tw = 1;
		break;
	case 7: R(N); W(N); break;
	case 8:
		switch (n) {
		case 0: case 1: ST(m, 0, n, d << n); R(M | 1); break;
		case 4: case 5: LD(m, 0, n - 4, d << (n - 4)); R(M); W(1); break;
		case 8: R(1); f->tw = 1; break;
		case 9: case 11: case 13: case 15: f->kind = COND; f->tr = 1; break;
		default: f->kind = INTERP;
		}
		break;
	case 9: case 13: f->kind = LITERAL; W(N); break;
	case 10: f->kind = BRANCH; f->cycles = 2; break;
	case 11: f->kind = BRANCH; W(1 << PR); f->cycles = 2; break;
	case 12:
		switch (n) {
		case 0: case 1: case 2: ST(GBR, 0, n, i << n); R(1 | 1 << GBR); break;
		case 4: case 5: case 6: LD(GBR, 0, n - 4, i << (n - 4)); R(1 << GBR); W(1); break;
		case 7: W(1); break;
		case 8: R(1); f->tw = 1; break;
		case 9: case 10: case 11: R(1); W(1); break;
		case 12: f->tw = 1; /* fall through */
		case 13: case 14: case 15: f->kind = RMW; R(1 | 1 << GBR); f->cycles = 3; break;
		default: f->kind = INTERP;
		}
		break;
	case 14: W(N); break;
	default: f->kind = INTERP;
	}
#undef R
#undef W
#undef LD
#undef ST
}

/* ---- memory of the Saturn at the time of the translation */
static u8 *host_page(u32 a) {               /* of its megabyte, NULL: no RAM */
	switch (a >> 20 & ~0x200u) {
	case 0x002: return LowWram;
	case 0x060 ... 0x07F: return HighWram;
	}
	return NULL;
}
/* nearly all programs are in high work RAM */
static inline u16 peek(u32 a) { if ((a & 0xDE000000) == 0x06000000) return *(u16 *)(HighWram + (a & 0xFFFFE)); u8 *p = host_page(a); return p ? *(u16 *)(p + (a & 0xFFFFE)) : 0xFFFF; }
static u32 peek_long(u32 a) { return peek(a) << 16 | peek(a + 2); }
static int granule_of(u32 a) { return (a & 0x07F00000) == 0x00200000 ? 4096 + (a >> 8 & 4095) : (int)(a >> 8 & 4095); }

static int t_live_at(u32 pc) {
	Info f;
	for (int n = 0; n < 16; n++, pc += 2) {
		u16 op = peek(pc);
		info(op, &f);
		if (f.tr) return 1;
		if (f.tw && f.kind != INTERP) return 0;
		if (op >> 12 == 10) { info(peek(pc + 2), &f); if (f.tr) return 1; if (f.tw) return 0; pc += ((s16)(op << 4) >> 3) + 2; continue; }
		if (f.kind == BRANCH || f.kind == INTERP) return 1;
	}
	return 1;
}

/* ---- writing code */
#define E(x) (*o++ = (u16)(x))
#define NOP 0x0009
#define MOV(m, n)     E(0x6003 | (n) << 8 | (m) << 4)
#define MOVI(i, n)    E(0xE000 | (n) << 8 | ((i) & 255))
#define ADDI(i, n)    E(0x7000 | (n) << 8 | ((i) & 255))
#define ADD(m, n)     E(0x300C | (n) << 8 | (m) << 4)
#define SWAPW(m, n)   E(0x6009 | (n) << 8 | (m) << 4)
/* mov.l @(slot,r14),rn and back. What the instruction before has stored is still in its register, unless somebody jumps to here */
static u16 *stored; static u8 stored_reg, stored_slot;
static void lds(int slot, int n) {
	if (o != stored || slot != stored_slot) E(0x5000 | n << 8 | 14 << 4 | slot);
	else if (n != stored_reg) MOV(stored_reg, n);
}
static void sts(int m, int slot) { E(0x1000 | 14 << 8 | m << 4 | slot); stored = o; stored_reg = m; stored_slot = slot; }
#define LDS(slot, n)  lds(slot, n)
#define STS(m, slot)  sts(m, slot)
#define PUSH(m)       E(0x2006 | 15 << 8 | (m) << 4)
#define BF 0x8B00
#define BT 0x8900

static struct { u16 *at; u32 val; } pool[64]; static int npool;
typedef struct {
	u8 kind, reg, size, val, write; s8 fix;
	u8 save_t;                             /* 1, 2: T was 0, 1 */
	u8 near;                               /* to work RAM where code is not far */
	u8 pushed;                             /* a value that nobody will fetch is on the stack */
	u16 *branch, *back, *direct;
	u32 pc, value; int cycles;
	s8 add[18] __attribute__((aligned(4)));
} Stub;
enum { S_LOAD, S_STORE, S_PTR, S_SIDE, S_TIME, S_INTERP, S_FULL, S_NOVIDEO };
static Stub stubs[24]; static int nstubs, stub_bytes;

/* the state while a block is made */
static u32 op_pc;                          /* where to go on after leaving in the middle of an instruction */
static s8 add[32] __attribute__((aligned(4))), add0[32] __attribute__((aligned(4)));               /* what still has to be added to a register; before this instruction */
static int cyc, cyc0;
static int ptr_reg, ptr_add, ptr_parity;   /* r9 = host address of ptr_reg's stored value + ptr_add.
                                              Parity of that value; 2: for writing, too; 4: parity unknown */
/* The same for a second base register. This address waits in the place of PC, which nobody needs inside a block. */
static struct { int reg, add, parity; } two;
#define SLOT_TWO 14
#define IS_TWO 29                            /* r0_is: the second address is in r0 */
static int through_two;                      /* near_base has found it there */
static int r0_is;                          /* this register's value is in r0, too */
static int t_native, t_mem, t_after;       /* where T is; whether anybody needs it after this instruction */
static struct { u8 k; u32 v; } known[32];  /* 1: probably, 2: for sure */
static Block *cur; static int cur_part;
static Info ops[MOST + 2]; static int nops; static u32 start_pc, op_at[MOST + 2];   /* where each instruction is */
static u8 goes_on[MOST + 2];               /* a jump the block follows: what comes next is its target */

static void literal(u32 v, int reg) {
	if ((s32)v >= -128 && (s32)v < 128) { MOVI(v, reg); return; }
	pool[npool].at = o; pool[npool++].val = v;
	E(0xD000 | reg << 8);
}
static void put_pool(void) {
	if (!npool) return;
	if ((u32)o & 2) E(NOP);
	u32 *start = (u32 *)o, *end = start;
	for (int i = 0; i < npool; i++) {
		u32 *p = start;
		while (p < end && *p != pool[i].val) p++;
		if (p == end) *end++ = pool[i].val;
		*pool[i].at |= ((u32)p - (((u32)pool[i].at + 4) & ~3)) >> 2;
	}
	o = (u16 *)end; npool = 0;
}
extern u32 jit_harm[2048];
static int on_stack;                         /* mac: the first value is on the stack */
static int bad;                              /* a branch does not reach its target: once more with fewer instructions */
static void branch_to(u16 *at, u16 *to) { stored = NULL; if (to - at - 2 > 127) bad = 1; *at = (*at & 0xFF00) | ((to - at - 2) & 255); }
static void bra(u16 *to) { u16 *at = o; *o++ = (0xA000 | ((to - at - 2) & 0xFFF)); }

static Stub *stub(int kind, int bytes) {
	Stub *s = stubs + nstubs++;
	stub_bytes += bytes;
	memset(s, 0, offsetof(Stub, add));       /* who needs add[] copies it */
	s->kind = kind; s->branch = o; s->pushed = on_stack;
	return s;
}
static void add_to(int reg, int v) {       /* reg: of the host */
	while (v) { int p = v > 127 ? 127 : v < -128 ? -128 : v; ADDI(p, reg); v -= p; }
}
static void settle_from(const s8 *a) {     /* the waiting additions; leaves add[] alone */
	for (int g = 0; g < 18; g++) { if (!(g & 3)) while (g < 16 && !*(const u32 *)(a + g)) g += 4; if (!a[g]) continue;
		if (host_of[g] >= 0) ADDI(a[g], host_of[g]);
		else { LDS(SLOT(g), 0); ADDI(a[g], 0); STS(0, SLOT(g)); }
	}
}
/* A jump out of the block. It starts as a call of jit_link, which writes the target into the record behind it. */
static void put_link(u32 target, u16 slot) {
	u16 *at = o;
	u32 rec = ((u32)(o + 3) + 3) & ~3;
	E(0xD000 | (rec - (((u32)at + 4) & ~3)) >> 2);
	E(0x400B); E(slot);
	if ((u32)o & 2) E(NOP);
	Exit *e = (Exit *)o;
	e->literal = jit_link; e->target = target; e->next = NULL;
	o = (u16 *)(e + 1);
}
/* To the address in r0. Behind the jump stands which line of jit_hash it was the last time; the line itself says whether that is right */
static void put_jump(void) {
	u16 *at = o++, *miss[2];
	E(0x6196); E(0x3100); miss[0] = o; E(BF); E(0x4D15); miss[1] = o; E(BF); E(0x6192); E(0x412B); E(NOP);
	for (int k = 0; k < 2; k++) branch_to(miss[k], o);
	literal((u32)jit_jump, 1); E(0x410B); E(NOP);
	if ((u32)o & 2) E(NOP);
	*at = 0xD900 | ((u32)o - (((u32)at + 4) & ~3)) >> 2;
	*(u32 *)o = (u32)jit_hash; o += 2;
}
static void leave_to(u32 pc, void *how) { literal(pc, 0); literal((u32)how, 1); E(0x412B); E(NOP); }
static void put_exit(u32 target, u32 from, int cycles) {
	if (target > from) {                     /* the cycles go behind the jump */
		if (cycles > 128) { add_to(13, 128 - cycles); cycles = 128; }
		put_link(target, cycles < 0 ? 0xED00 : cycles ? 0x7D00 | (-cycles & 255) : NOP); return;
	}
	if (cycles < 0) MOVI(0, 13); else add_to(13, -cycles);
	{                    /* only jumps back look at the clock */
		E(0x4D15);
		Stub *s = stub(S_TIME, 12); s->pc = target; E(BF);
	}
	put_link(target, NOP);
}
static void put_stubs(void) {
	for (int i = 0; i < nstubs; i++) {       /* S_SIDE can add one */
		Stub *s = stubs + i;
		branch_to(s->branch, o);
		switch (s->kind) {
		case S_LOAD: {
			static u8 *const f[3] = { jit_rb, jit_rw, jit_rl };
			if (s->value) { literal(s->value, 1); ADD(1, 0); }
			literal((u32)f[s->size], 1); E(0x410B); E(NOP);
			bra(s->back);
			if (s->reg) MOV(0, s->reg); else E(NOP);
			break;
		}
		case S_STORE: {
			static u8 *const f[6] = { jit_wb, jit_ww, jit_wl, jit_wb_near, jit_ww_near, jit_wl_near };
			int r = host_of[s->val];
			if (s->pc) {                         /* fixed(): is it known to hit no code? Then as if there were none */
				literal((u32)&jit_harm[s->pc & 2047], 0); E(0x6002); literal(0x06000000 | (s->pc & 0xFFFFF) | 1u << s->size << 28, 1); E(0x3010);
				u16 *no = o; E(BF); bra(s->direct); E(NOP); branch_to(no, o);
			}
			if (r < 0) LDS(SLOT(s->val), r = 1);
			PUSH(r);
			if (s->value) { literal(s->value, 1); ADD(1, 0); }
			if (s->pc) literal(s->pc & 0xFFFFF, 0);  /* see fixed() */
			literal((u32)f[s->size + s->near * 3], 1); E(0x410B); E(NOP);
			bra(s->back); E(NOP);
			break;
		}
		case S_PTR:
			if (s->reg) PUSH(9);
			if (s->value) { literal(s->value, 1); ADD(1, 0); }
			literal((u32)jit_ptr, 1); E(0x410B); MOVI(s->write, 1);
			if (s->reg) { MOV(9, 0); E(0x69F6); }
			E(BF | 1); bra(s->back); E(NOP);
			if (s->pushed) ADDI(4, 15);
			settle_from(s->add); add_to(13, -s->cycles);
			literal((u32)cur, 9); leave_to(s->pc, jit_leave_deopt);
			break;
		case S_SIDE:
			settle_from(s->add);
			if (s->save_t) { MOVI(s->save_t - 1, 0); STS(0, SLOT(G_T)); }
			put_exit(s->pc, s->value, s->cycles);
			break;
		case S_FULL:                            /* r1 = mach, too large or too small */
			E(0x4111); E(0x0029); E(0x610B); E(0x411A);            /* cmp/pz r1; movt r0; neg r0,r1; lds r1,macl */
			MOVI(-128, 0); E(0x4018); E(0x201A); E(0x400A);        /* 0xFFFF8000, or 0x7FFF; lds r0,mach */
			bra(s->back); E(NOP);
			break;
		case S_TIME: leave_to(s->pc, jit_leave_time); break;
		case S_NOVIDEO: settle_from(s->add); add_to(13, -s->cycles); literal((u32)cur, 9); leave_to(s->pc, jit_leave_deopt); break;
		case S_INTERP: settle_from(s->add); add_to(13, -s->cycles); leave_to(s->pc, jit_leave_interp); break;
		}
	}
	nstubs = 0; stub_bytes = 0;
	put_pool();
}
/* before every instruction: bf reaches 256 bytes, so what waits is written in time */
static void room(int in_slot, int i) {
	if (in_slot) return;
	int far = 0;
	if (nstubs) far = (o - stubs[0].branch) * 2 + stub_bytes;
	if (npool) { int p = (o - pool[0].at) * 2 + stub_bytes + npool * 4; if (p > 760 || npool > 40) far = 999; }
	if (far < (ops[i].kind == MACS ? 20 : 130) && nstubs < 14) return;
	u16 *over = o; E(0xA000); E(NOP);
	put_stubs();
	*over |= (o - over - 2) & 0xFFF; stored = NULL;
}

/* ---- registers */
static void settle(int g) {
	int v = add[g];
	if (!v) return;
	add[g] = add0[g] = 0; known[g].v += v;
	if (ptr_reg == g) { ptr_add -= v; ptr_parity ^= v & 1; }
	if (two.reg == g) { two.add -= v; two.parity ^= v & 1; }
	if (host_of[g] >= 0) { ADDI(v, host_of[g]); if (r0_is == g) r0_is = -1; return; }
	if (r0_is != g) LDS(SLOT(g), 0);
	ADDI(v, 0); STS(0, SLOT(g)); r0_is = g;
}
static void settle_all(void) { for (int g = 0; g < 18; g++) settle(g); }
static int src(int g, int scratch) {
	settle(g);
	if (host_of[g] >= 0) return host_of[g];
	if (r0_is == g) return 0;
	LDS(SLOT(g), scratch);
	if (!scratch) r0_is = g;
	return scratch;
}
static void changed(int g) {               /* register g has a new value */
	add[g] = 0; known[g].k = 0;
	if (ptr_reg == g) ptr_reg = -1;
	if (two.reg == g) two.reg = -1;
	if (r0_is == g) r0_is = -1;
}
static int dst(int g) { return host_of[g] >= 0 ? host_of[g] : 1; }
static void done(int g) { changed(g); if (host_of[g] < 0) STS(1, SLOT(g)); }
static void use_r0(void) { r0_is = -1; }

static void save_t(void) { E(0x0029); r0_is = -1; STS(0, SLOT(G_T)); t_mem = 1; }
static void lose_t(void) { if (t_native && !t_mem && t_after) save_t(); t_native = 0; }
static void need_t(void) { if (!t_native) { LDS(SLOT(G_T), 0); r0_is = -1; E(0x4015); t_native = 1; } }
static void new_t(void) { t_native = 1; t_mem = 0; }

/* ---- memory */
static int region(int g, int off, int index) { /* where a base register points: 1 high work RAM, 2 other RAM, 3 something else, 4 the cache as memory */
	if (io_site[op_pc >> 1 & 4095]) return 3;
	if (!known[g].k || (index && !known[0].k)) return 1;
	u32 a = known[g].v + add[g] + off + (index ? known[0].v + add[0] : 0);
	if (a >> 20 == 0x060) return 1;
	return host_page(a) && a < 0x40000000 ? 2 : a >> 12 == 0xC0000 && !index ? 4 : 3;
}
static u32 region_base(int g, int off, int index) { return (known[g].v + add[g] + off + (index ? known[0].v + add[0] : 0)) & 0xFFF00000; }

static void address(int g, int off, int index) {     /* into r0 */
	if (index) {
		int a = host_of[0], b;
		settle(0); settle(g);
		b = host_of[g];
		if (b < 0) { if (r0_is != g) LDS(SLOT(g), 0); } else MOV(b, 0);
		ADD(a, 0);
	} else {
		off += add[g];
		if (host_of[g] >= 0) MOV(host_of[g], 0);
		else if (r0_is != g) LDS(SLOT(g), 0);
	}
	use_r0();
	if (off < -256 || off > 254) { literal(off, 1); ADD(1, 0); } else add_to(0, off);
}
/* a branch over what comes next, and where it goes */
static void lands(u16 *at) { stored = NULL; int d = o - at - 2; if (*at == 0xA000) *at |= d & 0xFFF; else branch_to(at, o); }
static void call(void *f) { literal((u32)f, 1); E(0x410B); E(NOP); }
/* checks the range of r0. where: as region(). Afterwards r0 is an offset, *base the register to add */
static u32 range(int where, u32 rb, int *base, int writes) {
	u32 fix = 0;
	if (where == 1) { if (writes) MOV(0, 1); ADD(10, 0); *base = 12; }
	else { literal(-rb, 1); ADD(1, 0); fix = rb - 0x06000000; *base = 1; }
	E(0x20B8);                               /* tst r11,r0 */
	return fix;
}
static void marks(int where, u32 rb) {       /* T = 1 when no code is near the offset in r0. Changes r1 and for other memory r9 */
	if (where == 1) { E(0x4119); ADD(14, 1); }  /* r1 is still the address: r14 + (0x06000000 >> 8) + ... */
	else { MOV(0, 1); E(0x4119); literal((u32)((rb & 0x07F00000) == 0x00200000 ? low_mark : MARK(0)), 9); ptr_reg = -1; ADD(9, 1); }
	E(0x6110); E(0x2118);
}

/* Which accesses near this one use the same base register before it changes? */
static int run(int i, int g, int *lo, int *hi, int *store, int *parity) {
	int off = add[g], count = 0, sure = 1;
	if (i < nops && ops[i].kind == MEM && ops[i].base == g && ops[i].post < 0) off -= ops[i].post;   /* has been done already */
	*lo = 999; *hi = -999; *store = 0; *parity = -1;
	for (; i < nops; i++) {
		const Info *f = ops + i;
		if (f->kind == INTERP) break;
		if (f->kind == COND) sure = 0;
		if (f->kind == MEM && f->base == g && !f->index) {
			int at = off + f->disp + (f->post < 0 ? f->post : 0);
			int l = at < *lo ? at : *lo, h = at > *hi ? at : *hi;
			if (h - l > 120) break;
			*lo = l; *hi = h; count++;
			if (f->store) *store = 1;
			if (f->size && sure && *parity < 0) *parity = at & 1;
			off += f->post;
			if (!f->store && f->val == g) break;
			continue;
		}
		if (f->kind == MACS && f->wr >> g & 1) {
			const u16 op = peek(op_at[i]); const int both = (op >> 8 & 15) == (op >> 4 & 15), l = off < *lo ? off : *lo, h = off + (both << f->size) > *hi ? off + (both << f->size) : *hi;
			if (h - l > 120) break;
			*lo = l; *hi = h; count += 1 + both; off += (1 + both) << f->size;
			continue;
		}
		if (f->wr >> g & 1) {
			u16 op = peek(op_at[i]);
			if (op >> 12 != 7) break;
			off += (s8)op;
			if (off > 110 || off < -110) break;
		}
	}
	return count;
}
static int worth(int i, int g, int from) { int lo, hi, st, parity; return run(i, g, &lo, &hi, &st, &parity) && lo >= from && lo <= from + 124; }
/* r9 is taken: this one gets the second place */
static int second(int i, int g, int off, int count, int lo, int st, int parity) {
	if (two.reg >= 0 && two.reg != g) { int a, b, c, d; if (run(i, two.reg, &a, &b, &c, &d) > count && a >= two.add && a <= two.add + 124) return -1; }
	const int back = add[g], checked = st && g != 15; add[g] = 0; lose_t();
	address(g, lo, 0);
	add[g] = back;
	if (checked) MOV(0, 1);
	ADD(10, 0); E(0x20B8);
	Stub *s = stub(S_PTR, 56), *t = NULL;
	s->reg = 1; s->pc = op_pc; s->write = checked; s->cycles = cyc0;
	memcpy(s->add, add0, sizeof add0);
	E(BF);
	if (checked) { marks(1, 0); t = stub(S_PTR, 56); u16 *b = t->branch; *t = *s; t->branch = b; E(BF); }
	ADD(12, 0);
	s->back = o; if (t) t->back = o;
	STS(0, SLOT_TWO);
	two.reg = g; two.add = lo; two.parity = (parity >= 0 ? parity : 4) | (checked ? 2 : 0); r0_is = IS_TWO; through_two = 1;
	jit_stats.pointers++;
	return add[g] + off - lo;
}
/* the second address and d in r0 */
static void to_two(int d) { if (r0_is != IS_TWO) LDS(SLOT_TWO, 0); r0_is = d ? -1 : IS_TWO; if (d) ADDI(d, 0); }
static int byte_two(int d) { return (((two.parity & 1) + two.add + d) ^ 1) - two.add - (two.parity & 1); }
/* An address that is part of the program: no doubt which memory it is. The programs often have their variables right behind a function, where
 * no base register may point to for writing. 0: it is none */
static u32 fixed(const Info *f, int off, int store) {
	if (f->index || known[f->base].k != 2) return 0;
	const u32 a = known[f->base].v + add[f->base] + off;
	return a & ((1 << f->size) - 1) || a >= 0x40000000 || !host_page(a) || (store && (a >> 20 & ~0x200u) != 0x060) ? 0 : a;
}
/* r9 is about to be taken: its address may be needed again */
static void keep_base(int i, int g) {
	if (ptr_reg < 0 || ptr_reg == g || ptr_parity & 8 || !worth(i, ptr_reg, ptr_add) || (two.reg >= 0 && worth(i, two.reg, two.add))) return;
	STS(9, SLOT_TWO); two.reg = ptr_reg; two.add = ptr_add; two.parity = ptr_parity; if (r0_is == IS_TWO) r0_is = -1;
}
/* Films write their dots to the memory of the VDP2 in groups of eight or more long words, all with the same base register. One question
 * at the start of each 32 bytes, where they are, and then the words go there directly. Whether they change something is noted on the
 * stack as r9, jit_video and jit_leave tell video.c. Returns how many bytes from r9, -1: not here. ptr_parity 8: r9 is such an address */
static int video_base(int i, const Info *f, int off) {
	const int g = f->base, d = add[g] + off - ptr_add;
	if (ptr_reg == g && ptr_parity & 8 && d >= 0 && d <= 28 && !(d & 3)) return d;
	if (io_site[op_pc >> 1 & 4095] || !known[g].k || on_stack || ((known[g].v + add[g] + off) & 0xDFF80003) != 0x05E00000) return -1;
	int at = add[g], lo = 999, hi = -999, count = 0;
	if (f->post < 0) at -= f->post;            /* has been done already */
	for (int k = i; k < nops; k++) {
		const Info *e = ops + k;
		if (e->kind == INTERP) break;
		if (e->kind == MEM && e->base == g && !e->index) {
			const int a = at + e->disp + (e->post < 0 ? e->post : 0), l = a < lo ? a : lo, h = a > hi ? a : hi;
			if (!e->store || e->size != 2 || h - l > 28) break;
			lo = l; hi = h; count++; at += e->post;
			continue;
		}
		if (e->wr >> g & 1) {
			const u16 op = peek(op_at[k]);
			if (op >> 12 != 7) break;
			at += (s8)op;
			if (at > 110 || at < -110) break;
		}
	}
	if (count < 3) return -1;
	keep_base(i, g);
	const int back = add[g]; add[g] = 0; lose_t();
	address(g, lo, 0);
	add[g] = back;
	call(jit_video);
	Stub *s = stub(S_NOVIDEO, 40); s->pc = op_pc; s->cycles = cyc0; memcpy(s->add, add0, sizeof s->add); E(BF);
	ptr_reg = g; ptr_add = lo; ptr_parity = 8; jit_stats.pointers++;
	return add[g] + off - lo;
}
/* Is the access possible through r9? Makes r9 when it is worth it. Returns the offset from r9, -1: no */
static int near_base(int i, const Info *f, int off, int store) {
	int g = f->base, lo, hi, st, parity;
	int d = add[g] + off - ptr_add; through_two = 0;
	if (two.reg == g && ptr_reg != g) {
		const int e = add[g] + off - two.add;
		if (e >= 0 && e <= 124 && (!store || g == 15 || two.parity & 2)) { through_two = 1; return e; }
	}
	if (ptr_reg == g && !(ptr_parity & 8) && d >= 0 && d <= 124 && (!store || g == 15 || ptr_parity & 2)) return d;
	if (region(g, off, 0) == 3) return -1;
	int count = run(i, g, &lo, &hi, &st, &parity);
	if (count < 4 && fixed(f, off, store)) return -1;
	int where = region(g, off, 0); u32 rb = region_base(g, off, 0);
	if (where == 4) { if (!count || lo > add[g] + off || hi < add[g] + off) lo = hi = add[g] + off; } else if (count < 2) return -1;
	else if (ptr_reg >= 0 && ptr_reg != g) { int a, b, c, d; if (run(i, ptr_reg, &a, &b, &c, &d) > count && a >= ptr_add && a <= ptr_add + 124) return where == 1 ? second(i, g, off, count, lo, st, parity) : -1; }      /* the other one needs it more */
	keep_base(i, g);
	int back = add[g]; add[g] = 0; lose_t();
	address(g, lo, 0);
	add[g] = back;
	int base; u32 fix = 0;
	if (where == 4) {                          /* each processor has its own: from r14 on */
		literal(0x40000000, 9); ADD(9, 0); literal(0xFFFFF000, 9); E(0x2098);
		Stub *s = stub(S_PTR, 50);
		s->pc = op_pc; s->write = 1; s->cycles = cyc0; s->value = 0xC0000000 - 0x06000000;
		memcpy(s->add, add0, sizeof add0);
		E(BF); literal(J_CACHE, 9); ADD(14, 9); ADD(0, 9);
		s->back = o;
		ptr_reg = g; ptr_add = lo; ptr_parity = (parity >= 0 ? parity : 4) | 2;
		jit_stats.pointers++;
		return add[g] + off - ptr_add;
	}
	const int checked = st && g != 15;
	if (where == 1) { if (checked) MOV(0, 1); ADD(10, 0); base = 12; } else { literal(-rb, 9); ADD(9, 0); fix = rb - 0x06000000; base = 9; }
	E(0x20B8);
	Stub *s = stub(S_PTR, 50);
	s->pc = op_pc; s->write = st && g != 15; s->cycles = cyc0; s->value = fix;
	memcpy(s->add, add0, sizeof add0);
	E(BF);
	if (st && g != 15) {
		marks(where, rb);
		Stub *t = stub(S_PTR, 50); u16 *b = t->branch; *t = *s; t->branch = b; E(BF);
		if (where != 1) literal((u32)host_page(rb), 9);
	} else if (where != 1) literal((u32)host_page(rb), 9);
	if (base == 12) { MOV(0, 9); ADD(12, 9); } else ADD(0, 9);
	s->back = o;
	if (st && g != 15) stubs[nstubs - 1].back = o;
	ptr_reg = g; ptr_add = lo;
	ptr_parity = (parity >= 0 ? parity : 4) | (st && g != 15 ? 2 : 0);
	jit_stats.pointers++;
	return add[g] + off - ptr_add;
}
static u32 target_of(const Info *f, int off) { return !known[f->base].k || (f->index && !known[0].k) ? 0 : known[f->base].v + add[f->base] + off + (f->index ? known[0].v + add[0] : 0); }
static int divider(const Info *f, int off) { return target_of(f, off) - 0xFFFFFF00 < 0x40; }
/* ... and that is certain, no guess: which of its registers, or -1 */
static int divider_at(const Info *f, int off) { return f->size == 2 && divider(f, off) && known[f->base].k == 2 && (!f->index || known[0].k == 2) ? target_of(f, off) & 0x1C : -1; }
/* memory past the cache has to be waited for */
static void waiting(const Info *f, int off) {
	if (!known[f->base].k || (f->index && !known[0].k)) return;
	u32 a = known[f->base].v + add[f->base] + off + (f->index ? known[0].v + add[0] : 0);
	if (a >> 29 == 1) cyc += f->store ? (a >> 20 == 0x25B ? 8 : 2) : host_page(a) ? 5 : 12;
}
static void load(int i, const Info *f, int off, int rd) {   /* rd: register of the host, 1 or a Saturn one */
	const int g = f->base, size = f->size;
	waiting(f, off);
	int d = f->index ? -1 : near_base(i, f, off, 0);
	if (d >= 0 && through_two) {
		if (size == 2) {
			if (d <= 60 && !(d & 3)) { to_two(0); E(0x5000 | rd << 8 | d >> 2); } else { to_two(d); E(0x6002 | rd << 8); }
			SWAPW(rd, rd);
		} else if (size == 1) { to_two(d); E(0x6001 | rd << 8); }
		else if (!(two.parity & 4)) { to_two(byte_two(d)); E(0x6000 | rd << 8); }
		else { to_two(d); use_r0(); E(0xCA01); E(0x6000 | rd << 8); }
		return;
	}
	if (d >= 0) {
		if (size != 2 || d > 60 || d & 3) use_r0();
		if (size == 2) {
			if (d <= 60 && !(d & 3)) E(0x5000 | rd << 8 | 9 << 4 | d >> 2);
			else { MOVI(d, 0); E(0x000E | rd << 8 | 9 << 4); }
			SWAPW(rd, rd);
		} else if (size == 1) {
			if (!d) E(0x6001 | rd << 8 | 9 << 4);
			else { MOVI(d, 0); E(0x000D | rd << 8 | 9 << 4); }
		} else if (!(ptr_parity & 4)) {
			d = (((ptr_parity & 1) + ptr_add + d) ^ 1) - ptr_add - (ptr_parity & 1);
			if (d < 0) { MOV(9, 0); ADDI(d, 0); E(0x6000 | rd << 8); }
			else { MOVI(d, 0); E(0x000C | rd << 8 | 9 << 4); }
		} else { MOVI(d, 0); ADD(9, 0); E(0xCA01); E(0x6000 | rd << 8); }
		return;
	}
	const u32 at = fixed(f, off, 0);
	if (at) { literal((u32)host_page(at) + ((at & 0xFFFFF) ^ !size), 1); E(0x6000 | size | rd << 8 | 1 << 4); if (size == 2) SWAPW(rd, rd); return; }
	if ((d = divider_at(f, off)) >= 0) { literal(J_DVSR, 1); ADD(14, 1); E(0x5000 | rd << 8 | 1 << 4 | (d == 4 ? 0x14 : d) >> 2); return; }
	/* Which interrupts came. While the 20 for the end of the DSP's program is there nobody waits, and the register is only looked at:
	 * Sonic R does for each of its quads. Without it the call finds out about waiting, see waits_for_dsp() */
	u16 *there = NULL;
	if (size == 2 && !f->index && known[g].k == 2 && (target_of(f, off) & 0x1FFFFFFF) == 0x05FE00A4) {
		lose_t(); use_r0(); literal((u32)&ScuRegs->IST, 1); E(0x6112); MOV(1, 0); E(0xC820); there = o; E(BF);      /* mov.l @r1,r1; tst #32,r0 */
	}
	int where = region(g, off, f->index), base; u32 rb = region_base(g, off, f->index);
	lose_t();
	address(g, off, f->index);
	if (where >= 3) {
		u16 *no = NULL, *end = NULL;
		if (size == 2 && divider(f, off)) {             /* most likely its divider: when that is so, no call */
			d = target_of(f, off) & 0x1C;
			literal(target_of(f, off), 1); E(0x3010); no = o; E(BF);
			literal(J_DVSR, 1); ADD(14, 1); E(0x5000 | rd << 8 | 1 << 4 | (d == 4 ? 0x14 : d) >> 2);
			end = o; E(0xA000); E(NOP); lands(no);
		}
		ADD(10, 0); call(size == 2 ? jit_rl : size ? jit_rw : (target_of(f, off) & ~1u) == 0xFFFFFE10 ? jit_frt_r : jit_rb); if (there) { MOV(0, 1); lands(there); if (rd != 1) MOV(1, rd); } else MOV(0, rd);
		if (end) lands(end);
		return;
	}
	u32 fix = range(where, rb, &base, 0);
	Stub *s = stub(S_LOAD, 14); s->reg = rd; s->size = size; s->value = fix; E(BF);
	if (base == 1) literal((u32)host_page(rb), 1);
	if (!size) E(0xCA01);
	E(0x000C | size | rd << 8 | base << 4);
	if (size == 2) SWAPW(rd, rd);
	s->back = o;
}
/* A signal to the other processor. It gets its turn at once, so the block ends there: what the next lines read may be its answer
 * (DonPachi asks for it right after a small function with the signal in the slot of its RTS, which had become part of the block) */
static int signalled;
static void store(int i, const Info *f, int off, int val) { /* val: register of the Saturn or TMP */
	const int g = f->base, size = f->size;
	settle(val); waiting(f, off);
	int d = f->index || size != 2 ? -1 : video_base(i, f, off), r = host_of[val];
	if (d >= 0) {
		lose_t(); if (r < 0) LDS(SLOT(val), r = 1);
		E(0x6108 | r << 4); SWAPW(1, 1); E(0x6118);
		use_r0(); E(0x5090 | d >> 2); E(0x1910 | d >> 2); E(0x3100);      /* mov.l @(d,r9),r0; mov.l r1,@(d,r9); cmp/eq r0,r1 */
		E(BT); E(0x1F90);                         /* bt over: mov.l r9,@(0,r15) */
		return;
	}
	d = f->index ? -1 : near_base(i, f, off, 1);
	if (d >= 0 && through_two) {
		if (r < 0) LDS(SLOT(val), r = 1);
		if (size == 2) {
			SWAPW(r, 1);
			if (d <= 60 && !(d & 3)) { to_two(0); E(0x1000 | 1 << 4 | d >> 2); } else { to_two(d); E(0x2002 | 1 << 4); }
		} else if (size == 1) { to_two(d); E(0x2001 | r << 4); }
		else if (!(two.parity & 4)) { to_two(byte_two(d)); E(0x2000 | r << 4); }
		else { to_two(d); use_r0(); E(0xCA01); E(0x2000 | r << 4); }
		return;
	}
	if (d >= 0) {
		if (r < 0) LDS(SLOT(val), r = 1);
		if (size != 2 || d > 60 || d & 3) use_r0();
		if (size == 2) {
			SWAPW(r, 1);
			if (d <= 60 && !(d & 3)) E(0x1000 | 9 << 8 | 1 << 4 | d >> 2);
			else { MOVI(d, 0); E(0x0006 | 9 << 8 | 1 << 4); }
		} else if (size == 1) {
			if (!d) E(0x2001 | 9 << 8 | r << 4);
			else { MOVI(d, 0); E(0x0005 | 9 << 8 | r << 4); }
		} else if (!(ptr_parity & 4)) {
			d = (((ptr_parity & 1) + ptr_add + d) ^ 1) - ptr_add - (ptr_parity & 1);
			if (d < 0) { MOV(9, 0); ADDI(d, 0); E(0x2000 | r << 4); }
			else { MOVI(d, 0); E(0x0004 | 9 << 8 | r << 4); }
		} else { MOVI(d, 0); ADD(9, 0); E(0xCA01); E(0x2000 | r << 4); }
		return;
	}
	const u32 at = fixed(f, off, 1);
	if (at) {                                 /* is there code in these 32 bytes? */
		lose_t(); use_r0();
		literal((u32)&FINE(at >> 8 & 4095), 1); E(0x6010); E(0xC800 | 1 << (at >> 5 & 7));      /* mov.b @r1,r0; tst #,r0 */
		Stub *s = stub(S_STORE, 48); s->val = val; s->size = size; s->near = 1; s->pc = at; E(BF); s->direct = o;
		if (r < 0) LDS(SLOT(val), r = 1);
		if (size == 2) { SWAPW(r, 1); r = 1; }
		literal((u32)host_page(at) + ((at & 0xFFFFF) ^ !size), 0); E(0x2000 | size | r << 4);
		s->back = o; return;
	}
	if ((d = divider_at(f, off)) >= 0 && (d & 12) < 8) {
		if (d & 4) lose_t();
		use_r0(); if (r < 0) LDS(SLOT(val), r = 0);
		if (d & 4) { PUSH(r); MOVI(d, 0); call(jit_div_go); }
		else { literal(J_DVSR, 1); ADD(14, 1); E(0x1000 | 1 << 8 | r << 4 | d >> 2); }
		return;
	}
	int where = region(g, off, f->index), base; u32 rb = region_base(g, off, f->index);
	lose_t();
	address(g, off, f->index);
	if (where >= 3) {
		if (size == 1 && !f->index && known[g].k && ((known[g].v + add[g] + off) & 0x1F000000) == 0x01000000) signalled = 1;
		if (size == 1 && !f->index && known[g].k == 2 && ((known[g].v + add[g] + off) & 0x1FFFFFFF) == 0x05B00408) {      /* chooses the voice to look at: see scsp.c */
			if (r < 0) LDS(SLOT(val), r = 0);
			literal((u32)scsp_chosen, 1); E(0x2001 | 1 << 8 | r << 4); return;
		}
		u16 *no = NULL, *end = NULL; d = target_of(f, off) & 0x1C;
		if (size == 2 && divider(f, off) && (d & 12) < 8) {
			int v = r;
			literal(target_of(f, off), 1); E(0x3010); no = o; E(BF);
			if (v < 0) LDS(SLOT(val), v = 0);
			if (d & 4) { PUSH(v); MOVI(d, 0); call(jit_div_go); }
			else { literal(J_DVSR, 1); ADD(14, 1); E(0x1000 | 1 << 8 | v << 4 | d >> 2); }
			end = o; E(0xA000); E(NOP); lands(no);
		}
		if (r < 0) LDS(SLOT(val), r = 1);
		PUSH(r); ADD(10, 0); call(size == 2 ? jit_wl : size ? jit_ww : jit_wb);
		if (end) lands(end);
		return;
	}
	u32 fix = range(where, rb, &base, g != 15);
	Stub *s = stub(S_STORE, 18), *t = NULL; s->val = val; s->size = size; s->value = fix; E(BF);
	if (g != 15) { marks(where, rb); t = stub(S_STORE, 18); u16 *b = t->branch; *t = *s; t->branch = b; t->near = where == 1; E(BF); }
	if (base == 1) { literal((u32)host_page(rb), 9); ptr_reg = -1; base = 9; }
	if (!size) E(0xCA01);
	if (r < 0) LDS(SLOT(val), r = 1);
	if (size == 2) { SWAPW(r, 1); r = 1; }
	E(0x0004 | size | base << 8 | r << 4);
	s->back = o; if (t) t->back = o;
}

/* ---- one instruction that is no jump */
static void one(int i, u32 pc) {
	const Info *f = ops + i;
	const u16 op = peek(pc);
	const int n = op >> 8 & 15, m = op >> 4 & 15, d = op & 15;
	int a, b;
	switch (f->kind) {
	case LITERAL: {
		u32 at = op >> 12 == 9 ? pc + 4 + (op & 255) * 2 : (pc & ~3) + 4 + (op & 255) * 4;
		u32 v = op >> 12 == 9 ? (u32)(s32)(s16)peek(at) : peek_long(at);
		if (is_live(at)) {
			const int h = dst(n); literal((u32)host_page(at) + (at & 0xFFFFE), h);
			if (op >> 12 == 9) E(0x6001 | h << 8 | h << 4); else { E(0x6002 | h << 8 | h << 4); E(0x6009 | h << 8 | h << 4); }     /* mov.w; mov.l, swap.w */
			done(n); known[n].k = 1; known[n].v = v;
			return;
		}
		__typeof__(cur->part[0]) *lit = cur->part + cur->parts + cur_part;
		if (at < lit->lo) lit->lo = at; if (at + 4 > lit->hi) lit->hi = at + 4;
		literal(v, dst(n)); done(n);
		known[n].k = 2; known[n].v = v;
		return;
	}
	case MEM: {
		int off = f->disp, val = f->val;
		if (f->store) {
			if (val == MACH || val == MACL) { E(val == MACH ? 0x010A : 0x011A); STS(1, SLOT(TMP)); val = TMP; }
			else if (val == f->base && f->post) { a = src(val, 1); STS(a, SLOT(TMP)); val = TMP; }
			if (f->post) {
				if (add[f->base] < -100) settle(f->base);
				add[f->base] += f->post;
				if (r0_is == f->base) r0_is = -1;
			}
			store(i, f, off, val);
			return;
		}
		int rd = val >= MACH || host_of[val] < 0 ? 1 : host_of[val];
		load(i, f, off, rd);
		if (f->post && f->base != val) {
			if (add[f->base] > 100) settle(f->base);
			add[f->base] += f->post;
			if (r0_is == f->base) r0_is = -1;
		}
		if (val == MACH) E(0x410A); else if (val == MACL) E(0x411A); else done(val);
		return;
	}
	case RMW: {
		Info g = { .base = GBR, .index = 1 };
		load(i, &g, 0, 1);
		int imm = op & 255;
		MOV(1, 0); use_r0();
		if (n == 12) { E(0xC800 | imm); new_t(); return; }
		E((n == 13 ? 0xC900 : n == 14 ? 0xCA00 : 0xCB00) | imm); STS(0, SLOT(TMP));
		store(i, &g, 0, TMP);
		return;
	}
	case MACS: {                              /* with S = 0 both are the same after the values have been fetched */
		Info g = { .base = n, .size = f->size, .kind = MEM };
		const int full = s_on && f->size == 2;   /* S = 1: the sum has 48 bits and stops at their ends */
		if (!s_known || (s_on && !full)) {       /* mac.w with S = 1 is for the interpreter */
			lose_t(); LDS(15, 0); use_r0(); E(0xC802);
			Stub *s = stub(S_INTERP, 44); s->pc = op_pc; s->cycles = cyc0; memcpy(s->add, add0, sizeof add0); E(full ? BT : BF);
			s_known = !s_on || full;
		}
		if (add[n] > 100) settle(n);
		if (add[m] > 100) settle(m);
		for (int k = 0; k < 2; k++) {
			g.base = k ? m : n; on_stack = k;
			load(i, &g, 0, 1); PUSH(1);
			add[g.base] += 1 << f->size; if (r0_is == g.base) r0_is = -1;
		}
		on_stack = 0;
		if (full) {
			lose_t(); use_r0();
			E(0x010A); E(0x611F); E(0x410A);      /* mach = exts.w mach */
			E(0x0FFF);
			E(0x010A); E(0x601F); E(0x3010);
			Stub *s = stub(S_FULL, 20); E(BF); s->back = o;
		} else E(0x0FFF);
		return;
	}
	case LOCK: {                              /* tas.b: a lock that is free. One that is not is for the interpreter, which waits there */
		Info g = { .base = n };
		lose_t(); load(i, &g, 0, 1);
		E(0x2118);                             /* tst r1,r1 */
		Stub *s = stub(S_INTERP, 44); s->pc = op_pc; s->cycles = cyc0; memcpy(s->add, add0, sizeof add0); E(BF);
		MOVI(-128, 0); use_r0(); STS(0, SLOT(TMP));
		store(i, &g, 0, TMP);
		E(0x0018); new_t();
		return;
	}
	case SETSR: {                             /* interrupts are waiting and may come now, or S changes: the interpreter */
		settle_all(); a = src(n, 0); if (a) MOV(a, 0);
		use_r0(); ptr_reg = -1; call(jit_ldc);
		Stub *s = stub(S_INTERP, 20); memset(s->add, 0, sizeof s->add); s->pc = pc; s->cycles = cyc; E(BT);
		new_t(); s_known = 0;
		return;
	}
	}
	if (f->tr) need_t();
	switch (op >> 12) {
	case 0:
		if (op == 9) return;
		if (d == 7) { settle(m); settle(n); a = src(m, 0); b = src(n, 1); E(0x0007 | b << 8 | a << 4); return; }
		if (op >> 4 == n << 4 && d == 2) {       /* stc sr: all but T comes from there */
			use_r0(); ptr_reg = -1; call(jit_stc); E(0x0129); E(0x201B);
			a = dst(n); MOV(0, a); done(n); return;
		}
		if (d == 2) { LDS(SLOT(GBR), dst(n)); a = known[GBR].k; done(n); if (a) known[n] = known[GBR]; return; }
		if (op == 0x0008 || op == 0x0018 || op == 0x0019) { E(op); new_t(); return; }
		if (op == 0x0028) { E(op); return; }
		if (d == 9) { E(0x0029 | dst(n) << 8); done(n); return; }
		if (m == 2) { LDS(SLOT(PR), dst(n)); done(n); return; }
		E(0x000A | dst(n) << 8 | m << 4); done(n);
		return;
	case 2: case 3:
		settle(m); settle(n);
		a = src(m, 0); b = src(n, 1);
		if (f->wr) {
			u32 v = known[n].v + known[m].v; int k = d == 12 && op >> 12 == 3 && known[n].k && known[m].k;
			if (b == 0) { MOV(0, 1); b = 1; if (m == n) a = 1; }     /* the copy in r0 stays what it was */
			/* xtrct Rn,Rn does the same as swap.w, and Flycast gets it wrong */
			E((op >> 12 == 2 && d == 13 && m == n ? 0x6009 : op & 0xF00F) | b << 8 | a << 4); done(n);
			if (k) { known[n].k = 1; known[n].v = v; }
		} else E((op & 0xF00F) | b << 8 | a << 4);
		if (f->tw) new_t();
		return;
	case 4: {
		const int c = op & 255;
		b = src(n, 1);
		if (c == 0x0A || c == 0x1A) { E(0x400A | b << 8 | (c & 0x10)); return; }
		if (c == 0x2A) { STS(b, SLOT(PR)); return; }
		if (c == 0x1E) { STS(b, SLOT(GBR)); a = known[n].k; changed(GBR); if (a) known[GBR] = known[n]; return; }
		if (f->wr) {
			int k = known[n].k; u32 v = known[n].v;
			if (b == 0) { MOV(0, 1); b = 1; }
			E((op & 0xF0FF) | b << 8); done(n);
			switch (c) { case 0x08: v <<= 2; break; case 0x18: v <<= 8; break; case 0x28: v <<= 16; break; case 0: case 0x20: v <<= 1; break; default: k = 0; }
			if (k) { known[n].k = k; known[n].v = v; }
		} else E((op & 0xF0FF) | b << 8);
		if (f->tw) new_t();
		return;
	}
	case 6: {
		a = src(m, 0);
		int k = known[m].k; u32 v = known[m].v;
		if (d == 3 && host_of[n] < 0) { changed(n); STS(a, SLOT(n)); }
		else { E((op & 0xF00F) | dst(n) << 8 | a << 4); done(n); }
		if (d == 3 && k) { known[n].k = k; known[n].v = v; }
		if (d == 10) new_t();
		return;
	}
	case 7: {
		int v = (s8)op;
		if (add[n] + v > 120 || add[n] + v < -120) settle(n);
		if (add[n] + v > 120 || add[n] + v < -120) { a = src(n, 1); if (!a) { MOV(0, 1); a = 1; } ADDI(v, a); int k = known[n].k; u32 kv = known[n].v; done(n); if (k) { known[n].k = k; known[n].v = kv + v; } return; }
		add[n] += v;
		if (r0_is == n) r0_is = -1;
		return;
	}
	case 8:                                   /* cmp/eq #imm,R0 */
		a = src(0, 0); if (a) MOV(a, 0); r0_is = 0; E(op); new_t();
		return;
	case 12:
		if (n == 7) { u32 v = (pc & ~3) + 4 + (op & 255) * 4; literal(v, dst(0)); done(0); known[0].k = 2; known[0].v = v; return; }
		a = src(0, 0); if (a && r0_is != 0) MOV(a, 0);
		r0_is = 0; E(op);
		if (n == 8) { new_t(); return; }
		changed(0); MOV(0, host_of[0]); r0_is = 0;
		return;
	case 14: MOVI(op, dst(n)); done(n); known[n].k = 2; known[n].v = (s32)(s8)op; return;
	}
}

/* ---- a block */
static struct { u8 reg; s8 by; } counter[2]; static int counters;   /* registers that only count the rounds of the loop */
static struct { u32 at; s8 by; u8 size; } tally;   /* and a counter in memory: load, add, store */
static int waits(int last) {                 /* does the loop from the start to this jump only wait for something? */
	u32 written = 0, later = 0, once = 0, more = 0, count = 0;
	counters = 0; tally.size = 0;
	for (int i = 0; i <= last; i++) if (goes_on[i]) return 0;
	int skip = -1; u32 used = 0;
	for (int i = 0; i + 3 <= last; i++) {     /* mov.l =address,Ra; mov @Ra,Rb; add #n,Rb; mov Rb,@Ra */
		const Info *f = ops + i; const u16 a = peek(op_at[i + 2]);
		if (f->kind != LITERAL || f[1].kind != MEM || f[1].store || f[1].post || f[1].index || f[1].disp || a >> 12 != 7 || f[3].kind != MEM || !f[3].store || f[3].post || f[3].index || f[3].disp) continue;
		const int ra = f[1].base, rb = f[1].val; const u16 op = peek(op_at[i]);
		if (ra == rb || f->wr != 1u << ra || (a >> 8 & 15) != rb || f[3].base != ra || f[3].val != rb || f[3].size != f[1].size || op >> 12 != 13) continue;
		if (is_live((op_at[i] & ~3) + 4 + (op & 255) * 4)) continue;
		tally.at = peek_long((op_at[i] & ~3) + 4 + (op & 255) * 4); tally.by = a; tally.size = 1 << f[1].size;
		if (host_page(tally.at) && tally.at < 0x40000000) { skip = i; used = 1u << ra | 1u << rb; } else tally.size = 0;
		break;
	}
	for (int i = 0; i <= last; i++) {
		if (skip >= 0 && i >= skip && i < skip + 4) continue;
		const int n = peek(op_at[i]) >> 8 & 15, adds = peek(op_at[i]) >> 12 == 7;
		if (adds && !((once | more) >> n & 1)) once |= 1 << n; else more |= ops[i].rd | ops[i].wr;
	}
	count = once & ~more;
	for (int i = 0; i <= last; i++) later |= ops[i].wr;
	later &= ~count;
	if (count & used) return 0;
	for (int i = 0; i <= last; i++) {
		if (skip >= 0 && i >= skip && i < skip + 4) { written |= ops[i].wr; continue; }
		const Info *f = ops + i;
		if (f->kind == INTERP || f->kind >= MACS || f->store || f->post || (f->kind == RMW && !f->tw)) return 0;
		if (f->kind == BRANCH && i != last && i != last - 1) return 0;
		if (f->rd & later & ~written) return 0;
		if (i == 0 && f->tr) return 0;
		written |= f->wr;
		if (f->wr & count && f->kind == ALU) {
			if (counters == 2) return 0;
			const u16 op = peek(op_at[i]);
			int by = (s8)op, size = by < 0 ? -by : by;
			if (!size || size & (size - 1) || size > 4) return 0;
			counter[counters].reg = op >> 8 & 15; counter[counters++].by = by;
		}
	}
	return !(written & 1 << PR);
}
static void put_idle_exit(u32 target, u32 at, int cycles) {      /* the counters get what they would have got until the time is up */
	if (counters || tally.size) {
		add_to(13, -cycles); literal(65536 / cycles, 0); call(jit_rounds); use_r0();
		if (tally.size) { literal((u8)tally.by << 8 | tally.size, 9); ptr_reg = -1; PUSH(0); literal(tally.at, 0); call(jit_count); E(0x60F6); }
		for (int i = 0; i < counters; i++) {
			const int g = counter[i].reg, by = counter[i].by, size = by < 0 ? -by : by;
			if (size == 2) E(0x4000); else if (size == 4) E(0x4008);
			int h = host_of[g]; if (h < 0) LDS(SLOT(g), h = 1);
			E((by < 0 ? 0x3008 : 0x300C) | h << 8);
			if (h == 1) STS(1, SLOT(g));
			if (size == 2) E(0x4001); else if (size == 4) E(0x4009);
		}
	}
	put_exit(target, at, -1);
}
/* dt Rn; bf to it: nothing but the count changes, so all its rounds are let pass at once, as many as there is time for, and it ends where it
 * would have. The second processor of Fighting Vipers waits with it between two looks for work */
static void put_count_down(u32 target, u32 at, int cycles, int g) {
	const int h = host_of[g] < 0 ? 1 : host_of[g]; u16 *no, *less;
	add_to(13, -cycles); E(0x4D15); no = o; E(BF); use_r0();
	E(0x60D3); E(0x70FF); E(0x4009);         /* whole rounds of 4 cycles before the one in which the time is up */
	if (h == 1) LDS(SLOT(g), 1);
	E(0x7000 | h << 8 | 0xFF);
	E(0x3006 | h << 4); less = o; E(BF); E(0x6003 | h << 4); branch_to(less, o);
	E(0x3008 | h << 8); E(0x7000 | h << 8 | 1);
	if (h == 1) STS(1, SLOT(g));
	E(0x4008); E(0x3D08); branch_to(no, o);
	put_exit(target, at, 0);
}
/* The same for a jump back to anywhere, through functions that are called on the way: from the target on, is there
 * nothing but waiting until this jump comes again? Where a function pointer in memory points to is taken from now. */
static int spins(u32 start, u32 jump) {
	static Info f; u32 v[18], pc = start, back[4], written = 0, rd_first = 0; int depth = 0, stack = 0, delay = -1; u32 k = 0, to = 0;
	if (jump - start > 200) return 0;
	v[GBR] = known[GBR].v; if (known[GBR].k) k |= 1 << GBR;
	for (int n = 0; n < 80; n++) {
		if (!host_page(pc)) return 0;
		const u16 op = peek(pc); const int rn = op >> 8 & 15, rm = op >> 4 & 15;
		if (pc == jump && !depth) {
			if (op >> 12 == 10 || (op >> 12 == 8 && op & 0x0400)) { info(peek(pc + 2), &f); if (f.kind != ALU) return 0; rd_first |= f.rd & ~written; written |= f.wr; }
			return !stack && !(rd_first & written & ~(1 << 15));
		}
		info(op, &f);
		if (f.kind == INTERP || f.kind >= MACS || (f.kind == RMW && !f.tw)) return 0;
		if (f.kind == MEM && (f.store || f.post)) {
			if (f.base != 15) return 0;
			stack += f.post;
			/* only what is pushed now may change: a variable on the stack can be what the loop counts with */
			if (f.store && (f.index || stack + f.disp >= 0)) return 0;
		} else if (f.wr >> 15 & 1) { if (op >> 12 != 7) return 0; stack += (s8)op; }
		rd_first |= f.rd & ~written; written |= f.wr;
		if (f.kind == COND) {
			u32 t = pc + 4 + (s8)op * 2;
			if (depth || op & 0x0400 || (t >= start && t <= jump)) return 0;
		} else if (f.kind == BRANCH) {
			if (delay >= 0) return 0;
			delay = 1;
			if (op >> 12 == 10) to = pc + 4 + ((s16)(op << 4) >> 3);
			else if (op >> 12 == 11) { to = pc + 4 + ((s16)(op << 4) >> 3); if (depth == 4) return 0; back[depth++] = pc + 4; }
			else if (op == 0x000B) { if (!depth) return 0; to = back[--depth]; }
			else if ((op & 0xF0FF) == 0x400B) { if (!(k >> rn & 1) || depth == 4) return 0; to = v[rn]; back[depth++] = pc + 4; }
			else return 0;
			pc += 2; continue;
		}
		/* what is in the registers, as far as it is easy */
		u32 kn = 0, val = 0;
		if (f.kind == LITERAL) { u32 at = op >> 12 == 9 ? pc + 4 + (op & 255) * 2 : (pc & ~3) + 4 + (op & 255) * 4; if (is_live(at)) return 0; val = op >> 12 == 9 ? (u32)(s32)(s16)peek(at) : peek_long(at); kn = 1; }
		else if (f.kind == MEM && !f.store && !f.index && f.size == 2 && k >> f.base & 1 && f.base < 18 && host_page(v[f.base] + f.disp)) { val = peek_long(v[f.base] + f.disp); kn = 1; }
		else if (op >> 12 == 6 && (op & 15) == 3 && k >> rm & 1) { val = v[rm]; kn = 1; }
		else if (op >> 12 == 14) { val = (s32)(s8)op; kn = 1; }
		k &= ~(f.wr & 0x3FFFF);
		if (kn) for (int g = 0; g < 18; g++) if (f.wr >> g & 1 && g != f.base) { v[g] = val; k |= 1 << g; }
		if (delay == 1) { pc = to; delay = -1; } else pc += 2;
	}
	return 0;
}
static void slot(int i, u32 pc) { one(i, pc); cyc += ops[i].cycles; }

u32 jit_harm[2048];                         /* writes near code that hit none, with their size: true until there is more code */
static u8 harm_used;                        /* is one in there? */
/* For every 32 bytes of high work RAM: is there code in the 128 bytes from any address in them on? What jit_ptr asks */
u8 jit_near[0x8000] __attribute__((aligned(32)));
static void mark_line(u32 q) {
	const int g = granule_of(q), bit = 1 << (q >> 5 & 7);
	if (FINE(g) & bit) return;
	FINE(g) |= bit; if (g >= 4096) return;
	MARK(1)[g + J_FINE] = FINE(g);
	const int n = q >> 5 & 0x7FFF; for (int i = n < 4 ? 0 : n - 4; i <= n; i++) jit_near[i] = 1;
}
static void near_again(int g) {              /* the marks of these 256 bytes are gone */
	const u32 bits = (g ? FINE(g - 1) : 0) | (g < 4095 ? FINE(g + 1) << 16 : 0);
	for (int i = g ? 4 : 8; i < 16; i++) jit_near[g * 8 - 8 + i] = (bits >> i & 31) != 0;
}
/* marks a range and the 256 bytes before and after. code: 0 for a range with constants of the program from lo to hi. Its variables can lie between them, so only lines with constants count, see hits() */
static void mark(u32 a, u32 b, int code, u32 lo, u32 hi) {
	if (harm_used) { memset(jit_harm, 0, sizeof jit_harm); harm_used = 0; }
	if (code) for (u32 q = a & ~31u; q < b; q += 32) mark_line(q);
	else for (u32 p = lo; p < hi; p += 2) {
		const u16 op = peek(p);
		if (op >> 12 == 9) mark_line(p + 4 + (op & 255) * 2);
		else if (op >> 12 == 13) mark_line((p & ~3) + 4 + (op & 255) * 4);
	}
	for (u32 q = (a & ~255u) - 256; q < b + 256; q += 256) {
		int g = granule_of(q);
		if (g >= 4096) low_mark[g - 4096] = 1; else MARK(0)[g] = MARK(1)[g] = 1;
	}
}
static struct CopySite *copies_off[8]; static int ncopies_off;      /* see jit_c_copy() */
static u32 looks[128][2], looks_dsp[16][2];   /* see only_picture() and waits_for_dsp() */
void jit_flush(void) {
	flush_wanted = bury_wanted = 0; nap[0].pc = nap[1].pc = 0;
	o = code_base; nblocks = nnodes = free_node = nguards = nfronts = 0; memset(aside, 0, sizeof aside);
	memset(jit_hash, 0xFF, sizeof jit_hash); memset(look, 0, sizeof look); memset(granule, 0, sizeof granule);
	memset(jit_near, 0, sizeof jit_near); memset(MARK(0), 0, 4 * J_FINE); memset(MARK(1), 0, 2 * J_FINE);
	memset(live_at, 0, sizeof live_at); lives = 0;
	jit_stats.flushes++; memset(looks, 0, sizeof looks); memset(looks_dsp, 0, sizeof looks_dsp); ncopies_off = 0;
}
static void ask_again(Block *k) {             /* the jumps to it */
	for (Exit *e = k->in; e; e = e->next) {
		u16 *at = (u16 *)((u32)e - 6);
		e->literal = jit_link;
		if ((at[0] & 0xF000) != 0xA000 && (at[0] & 0xFF00) != 0xD000) at--;      /* there was a nop before the record; what stands before the jump can be anything */
		at[0] = 0xD000 | ((u32)e - (((u32)at + 4) & ~3)) >> 2; at[1] = 0x400B;
		icache_sync_range((uintptr_t)at, 4);
	}
	k->in = NULL;
}
static void put_aside(Block *k) { u16 *top = &aside[k->pc >> 1 & 1023]; k->flags |= ASIDE; under[k - blocks] = *top; *top = k - blocks; }
static void kill_block(Block *k) {
	if (k->flags & DEAD) return;
	k->flags |= DEAD;
	const int h = k->pc << 2 >> 3 & ((1 << J_HASH) - 1);
	if (jit_hash[h].pc == k->pc) jit_hash[h].pc = ~0u;
	ask_again(k);
	jit_stats.killed++;
	if (k->flags & GUARDED) for (int i = 1; i <= nblocks; i++) if (blocks[i].flags & GUARDED && *guards[blocks[i].flags >> 3].other == k->code) *guards[blocks[i].flags >> 3].other = *guards[k->flags >> 3].other;
	if (k->flags & GUARDED) {
		__typeof__(fronts[0]) *f = &fronts[guards[k->flags >> 3].front];
		if (f->first == k->code) f->first = *guards[k->flags >> 3].other;
		if (f->front == k->code) f->front = f->first;
	}
}
/* A processor starts anew, mostly for another program. All is put aside, and nothing marks a place as one with a program any more:
 * else what unpacks the next one over the last one would be told of it with each byte */
static void copies_on(void);
static void bury(void) {
	bury_wanted = 0; nap[0].pc = nap[1].pc = 0; copies_on();
	for (Block *k = blocks + 1; k <= blocks + nblocks; k++) if (!(k->flags & DEAD)) { ask_again(k); k->flags |= DEAD; if (!(k->flags & GUARDED)) put_aside(k); }
	nnodes = free_node = nguards = nfronts = 0;
	memset(jit_hash, 0xFF, sizeof jit_hash); memset(look, 0, sizeof look); memset(granule, 0, sizeof granule);
	memset(jit_near, 0, sizeof jit_near); memset(MARK(0), 0, 4 * J_FINE); memset(MARK(1), 0, 2 * J_FINE);
	memset(looks, 0, sizeof looks); memset(looks_dsp, 0, sizeof looks_dsp);
}
static int guarded(const Block *k, u32 a, u32 b) {     /* does it look at all of this itself? */
	if (!(k->flags & GUARDED)) return 0;
	for (int i = 0; i < guards[k->flags >> 3].n; i++) if (a >= guards[k->flags >> 3].at[i] && b <= guards[k->flags >> 3].at[i] + 4) return 1;
	return 0;
}
static int hits(const Block *k, u32 a, u32 b) {
	for (int i = 0; i < k->parts; i++) if (a < k->part[i].hi && b > k->part[i].lo) return 1;
	/* Between the constants of a piece can be variables, the Cinepak library counts in one. So which ones does it read? */
	for (int i = 0; i < k->parts; i++) if (a < k->part[k->parts + i].hi && b > k->part[k->parts + i].lo)
		for (u32 p = k->part[i].lo; p < k->part[i].hi; p += 2) {
			const u16 op = peek(p); u32 at;
			if (op >> 12 == 9) { at = p + 4 + (op & 255) * 2; if (a < at + 2 && b > at && !is_live(at)) return 1; }
			else if (op >> 12 == 13) { at = (p & ~3) + 4 + (op & 255) * 4; if (a < at + 4 && b > at && !is_live(at)) return 1; }
		}
	return 0;
}
static void make_live(u32 a) {                 /* whoever has it built in is void */
	if (is_live(a) || !is_rewritten(a = plain(a)) || lives > LIVES * 3 / 4) return;
	for (int n = granule[granule_of(a)]; n; n = nodes[n].next) { Block *k = blocks + nodes[n].block; if (!(k->flags & DEAD) && hits(k, a, a + 4)) kill_block(k); }
	int i = (a >> 2 ^ a >> 12) & (LIVES - 1); while (live_at[i]) i = (i + 1) & (LIVES - 1);
	live_at[i] = a; lives++;
}
/* The memory from a on has been written: what was translated from it is void. */
static void written(u32 a, u32 size) {
	const u32 key = (a & 0x07FFFFFF) | size << 28; u32 *seen = size <= 4 ? jit_harm + (a & 2047) : NULL;
	if (seen && *seen == key) return;
	u32 page = a & 0x07F00000, b;
	if (page != 0x00200000 && (page < 0x06000000)) return;
	a &= 0x07FFFFFF; if (page != 0x00200000) a = 0x06000000 | (a & 0xFFFFF);
	b = a + size;
	for (u32 q = a & ~255u; q < b; q += 256) {
		int g = granule_of(q), left = 0;
		u16 *link = &granule[g];
		while (*link) {
			Block *k = blocks + nodes[*link].block;
			if (!(k->flags & DEAD) && hits(k, a, b) && !guarded(k, a, b)) {
				if (size <= 4 && REWRITTEN(a)->at != a >> 2) { REWRITTEN(a)->at = a >> 2; REWRITTEN(a)->n = 0; }
				if (size <= 4 && ++REWRITTEN(a)->n == 3) changing = 1;
				kill_block(k);
				if (!(k->flags & GUARDED)) put_aside(k);
			}
			if (k->flags & DEAD) { const int n = *link; *link = nodes[n].next; nodes[n].next = free_node; free_node = n; }
			else { link = &nodes[*link].next; left++; }
		}
		if (!left && FINE(g)) { FINE(g) = 0; if (g < 4096) { MARK(1)[g + J_FINE] = 0; near_again(g); } }
		if (!left && !(g & 4095 ? granule[g - 1] : 0) && !((g + 1) & 4095 ? granule[g + 1] : 0)) {
			if (g >= 4096) low_mark[g - 4096] = 0; else MARK(0)[g] = MARK(1)[g] = 0;
		}
	}
	if (seen) { *seen = key; harm_used = 1; }
}

/* Is there a small function without calls and loops at pc? Its number of instructions, 0: no */
static int small(u32 pc) {
	static Info f;
	if (!host_page(pc) || pc & 1) return 0;
	for (int n = 0; n < 40; n++, pc += 2) {
		const u16 op = peek(pc); info(op, &f);
		if (op == 0x000B) { info(peek(pc + 2), &f); return f.wr >> PR & 1 || f.kind == INTERP ? 0 : n + 2; }
		if (f.kind == INTERP || f.kind == BRANCH || f.wr >> PR & 1 || (f.kind == COND && (s8)op < 0)) return 0;
	}
	return 0;
}
/* where the call at p goes to, when that is a constant of the block */
static u32 callee(u16 op, u32 p) {
	if (op >> 12 == 11) return p + 4 + ((s16)(op << 4) >> 3);
	if ((op & 0xF0FF) != 0x400B) return 0;
	const int n = op >> 8 & 15;
	for (int i = nops - 1; i >= 0; i--) if (ops[i].wr >> n & 1) {
		const u16 q = peek(op_at[i]);
		const u32 at = (op_at[i] & ~3) + 4 + (q & 255) * 4;
		return ops[i].kind == LITERAL && q >> 12 == 13 && !is_live(at) ? peek_long(at) : 0;
	}
	return 0;
}
static u32 halves(u32 a, int half) { return half == 3 ? peek_long(a) : peek(a + (half == 2 ? 2 : 0)); }
static int as_made(const Block *k) {         /* are the words it looks at what they were? The rest is, or it would be void */
	const __typeof__(guards[0]) *g = &guards[k->flags >> 3];
	for (int i = 0; i < g->n; i++) if (halves(g->at[i], g->half[i]) != g->is[i]) return 0;
	return 1;
}
static u32 sum_of(const Block *k) {
	u32 s = 1;
	for (int i = 0; i < k->parts; i++) for (u32 p = k->part[i].lo; p < k->part[i].hi; p += 2) {
		const u16 op = peek(p); s = (s ^ op) * 0x01000193; s ^= s >> 15;
		const u32 at = op >> 12 == 9 ? p + 4 + (op & 255) * 2 : (p & ~3) + 4 + (op & 255) * 4;
		if ((op >> 12 != 9 && op >> 12 != 13) || is_live(at)) continue;
		s = (s ^ (op >> 12 == 9 ? peek(at) : peek_long(at))) * 0x01000193;
	}
	return s;
}
static void enter(Block *k) {                 /* from now on it is found, and void when its program is written to */
	const int me = k - blocks;
	for (int n = 0; n < 2 * k->parts; n++) {
		const u32 a = k->part[n].lo, b = k->part[n].hi; if (a >= b) continue;
		for (u32 q = a & ~255u; q < b; q += 256) {
			const int g = granule_of(q); int at = granule[g];
			while (at && nodes[at].block != me) at = nodes[at].next;
			if (at) continue;
			if (free_node) { at = free_node; free_node = nodes[at].next; } else at = ++nnodes;
			nodes[at].block = me; nodes[at].next = granule[g]; granule[g] = at;
		}
		if (n < k->parts) mark(a, b, 1, 0, 0); else mark(a, b, 0, k->part[n - k->parts].lo, k->part[n - k->parts].hi);
	}
	const int h = k->pc >> 1 & (LOOK - 1);
	k->next = look[h]; look[h] = me;
}
/* The words of the block that change all the time; 0: none, or too many. half: which halves of each it reads (1, 2) -
   the other one can be a variable next to it, and must not count. */
static int words_of(const Block *k, u32 *at, u8 *half) {
	int n = 0; if (!changing) return 0;
#define WORD(a, h) do { const u32 a_ = a, w_ = plain(a_); if (is_rewritten(w_) && !is_live(w_)) { int j_ = 0; while (j_ < n && at[j_] != w_) j_++; if (j_ == GUARDS) return 0; if (j_ == n) { half[n] = 0; at[n++] = w_; } half[j_] |= h; } } while (0)
#define HALF(a) WORD(a, (a_ & 2 ? 2 : 1))
	for (int i = 0; i < k->parts; i++) for (u32 p = k->part[i].lo; p < k->part[i].hi; p += 2) {
		const u16 op = peek(p); HALF(p);
		if (op >> 12 == 9) HALF(p + 4 + (op & 255) * 2); else if (op >> 12 == 13) WORD((p & ~3) + 4 + (op & 255) * 4, 3);
	}
	return n;
}
/* the next variant for the same place, from the block found first on */
static int variants(u32 pc, Block **last) {
	int n = 0; *last = NULL;
	for (int at = look[pc >> 1 & (LOOK - 1)]; at; at = blocks[at].next) { Block *b = blocks + at; if (b->pc == pc && b->flags & GUARDED && !(b->flags & DEAD)) { n++; if (*guards[b->flags >> 3].other == jit_leave_time) *last = b; } }
	return n;
}
static void put_guards(Block *k) {
	u32 at[GUARDS]; u8 half[GUARDS]; const int n = words_of(k, at, half); u16 *miss[GUARDS]; Block *last;
	int front = 0; while (front < nfronts && fronts[front].pc != k->pc) front++;
	if (!n || nguards == 255 || front == 255) return;
	if (variants(k->pc, &last) >= 12) {        /* always something new: then it is not worth it */
		for (int i = 0; i < n; i++) REWRITTEN(at[i])->n = 1000;
		for (int i = 1; i < nblocks; i++) if (blocks[i].pc == k->pc && blocks[i].flags & GUARDED) kill_block(blocks + i);
		return;
	}
	const int me = ++nguards;
	k->flags = GUARDED | me << 3; guards[me].n = n; guards[me].front = front;
	if (front == nfronts) { memset(&fronts[front], 0, sizeof fronts[0]); fronts[nfronts++].pc = k->pc; }
	for (int i = 0; i < n; i++) {
		const u32 *p = (u32 *)(host_page(at[i]) + (at[i] & 0xFFFFC)); guards[me].at[i] = at[i]; guards[me].half[i] = half[i]; guards[me].is[i] = halves(at[i], half[i]);
		if (half[i] == 3) { literal((u32)p, 0); E(0x6002); literal(*p, 1); }                         /* mov.l @r0,r0 */
		else { const s16 *q = (s16 *)p + (half[i] == 2); literal((u32)q, 0); E(0x6001); literal((u32)(s32)*q, 1); }     /* mov.w */
		E(0x3010);                             /* cmp/eq r1,r0 */
		miss[i] = o; E(i + 1 < n ? BF : BT);
	}
	u16 *over = miss[n - 1];
	for (int i = 0; i + 1 < n; i++) branch_to(miss[i], o);
	E(0x2998); u16 *all = o; E(BT); E(0x492B); MOVI(0, 9); branch_to(all, o);      /* tst r9,r9; jmp @r9 */
	literal(k->pc, 0); if (!((u32)o & 2)) E(NOP);
	E(0xD101); E(0x412B); E(NOP);              /* mov.l at the end,r1; jmp @r1 */
	if ((u32)o & 2) E(NOP);
	guards[me].other = (void **)o; *guards[me].other = jit_leave_time; o += 2;
	branch_to(over, o);
	E(0x2998); u16 *known_one = o; E(BF); literal((u32)&fronts[front].front, 0); literal((u32)k->code, 1); E(0x2012); branch_to(known_one, o);
}
static void put_front(Block *k) {            /* behind the first variant: the way to all of them */
	__typeof__(fronts[0]) *f = &fronts[guards[k->flags >> 3].front];
	if (f->code) return;
	while ((u32)o & 31) E(NOP);
	f->code = o; literal((u32)f, 1); literal(f->pc, 0); E(0x5911); E(0x6112); E(0x412B); E(NOP);      /* mov.l @(4,r1),r9; mov.l @r1,r1; jmp @r1 */
	put_pool();
}
static inline int marked(u32 a) { int g = granule_of(a); return g >= 4096 ? low_mark[g - 4096] : MARK(0)[g]; }
static inline int is_code(u32 a) { return FINE(granule_of(a)) >> (a >> 5 & 7) & 1; }
/* ---- loops that copy: mov @Rs+,Rt; mov Rt,@Rd; dt Rc; bf/s; add #n,Rd and the like, also with the same value for all, upwards or downwards,
 * with a counter or a last address, as the libraries have them, also two to four at a time. When one is entered, all but the last round are done at once, as far as the
 * time goes and where it is memory; the last one leaves the registers as they have to be */
typedef struct CopySite {
	u16 *at, skip, go; s8 from, to, count, val; u8 size, cycles, fails, down;
	s8 step_from, step_to; u8 port;       /* registers that say how far it goes in a round, or -1; the source stays where it is */
	s8 frame; u8 f_to, f_from, f_end;      /* where it goes, from where and how often stand in memory, at so many bytes from this register; -1: they do not */
	u8 until, sign, units, whole; s8 fixed, late, off, from_off, to_off, step;     /* until: dt; the counter is at a fixed one (late: beyond it); it is below zero (late) or at it (whole: exactly, so it has to get there) */
	s8 reg[8], add[8];                    /* what the others get in each round */
	u8 stride, latch, want;               /* goes on by more than it writes; the register that says where the counter of lines is taken, + 1, and the one with the line that is waited for */
} CopySite;
enum { DOWN_TO_0, UP_TO, BELOW, DOWN_TO };
extern void jit_copy(void);
static int units_one(int loads, int stores, int size) { return loads == 1 && stores == 1 && size == 4; }
static void copy_site(CopySite was, int count, int fixed, int until);
/* for (i = 0; i < n; i++) to[i] = from[i]; as it is without any optimising, with all but i on the stack: so the library of SEGA for the sound fills its memory */
static int copy_of_stack(u32 pc) {
	u16 w[10]; if (nops < 10 || ops[9].kind != COND || op_at[0] != pc || op_at[9] != pc + 18) return 0;
	for (int i = 0; i < 10; i++) w[i] = peek(pc + i * 2);
	const int base = w[0] >> 4 & 15, d = w[0] >> 8 & 15, i = w[1] >> 4 & 15, a = w[2] >> 8 & 15, v = w[4] >> 8 & 15, n = w[7] >> 8 & 15, size = w[4] & 3; int cost = 3;
	if (w[9] != 0x8BF5 || w[0] >> 12 != 5 || w[2] >> 12 != 5 || (w[2] >> 4 & 15) != base || w[1] != (0x300C | d << 8 | i << 4) || w[3] != (0x300C | a << 8 | i << 4) || w[4] != (0x6000 | v << 8 | a << 4 | size) || size
	    || w[5] != (0x2000 | d << 8 | v << 4 | size) || w[6] != (0x7001 | i << 8) || (w[8] != (0x3002 | i << 8 | n << 4) && w[8] != (0x3003 | i << 8 | n << 4))) return 0;
	int at; if (w[7] == (0x6002 | n << 8 | base << 4)) at = 0; else if (w[7] >> 12 == 5 && (w[7] >> 4 & 15) == base) at = (w[7] & 15) * 4; else return 0;
	if (base == i || base == d || base == a || base == v || base == n || i == d || i == a || i == v || i == n || d == a || d == v) return 0;
	for (int k = 0; k < 9; k++) cost += ops[k].cycles;
	CopySite was = { 0, 0, 0, a, d, i, v, 1, cost, 0, 0, -1, -1, 0, base, (w[0] & 15) * 4, (w[2] & 15) * 4, at, UP_TO, w[8] & 1, 1, 0, -1, 0, 0, 0, 0, 1 }; was.reg[0] = i; was.add[0] = 1;
	copy_site(was, -1, -1, 0); return 1;
}
/* dt Rc; bt out; mov.w @Rl,Rv; mov.w @Rf,Rv; extu.w Rv,Rv; cmp/eq Rw,Rv; bf/s; mov #1,R0: the library of homebrew waits for a line so, 100000 times in a picture */
static int wait_for_line(u32 pc) {
	u16 w[8]; if (nops < 8 || op_at[0] != pc || op_at[7] != pc + 14 || ops[6].kind != COND) return 0;
	for (int i = 0; i < 8; i++) w[i] = peek(pc + i * 2);
	const int c = w[0] >> 8 & 15, v = w[2] >> 8 & 15, l = w[2] >> 4 & 15, f = w[3] >> 4 & 15, want = w[5] >> 4 & 15; int cost = 3;
	if ((w[0] & 0xF0FF) != 0x4010 || w[1] >> 8 != 0x89 || w[2] != (0x6001 | v << 8 | l << 4) || w[3] != (0x6001 | v << 8 | f << 4) || w[4] != (0x600D | v << 8 | v << 4) || w[5] != (0x3000 | v << 8 | want << 4) || w[6] != 0x8FF8 || w[7] >> 8 != 0xE0) return 0;
	if (c == v || c == l || c == f || c == want || v == l || v == f || v == want || !c || !v || !l || !f || !want) return 0;
	for (int k = 0; k < 8; k++) if (k != 1 && k != 6) cost += ops[k].cycles;
	CopySite was = { 0, 0, 0, f, -1, c, v, 2, cost, 0, 0, -1, -1, 0, -1, 0, 0, 0, DOWN_TO_0, 1, 1, 0, -1, 0, 0, 0, 0, 1 }; was.reg[0] = c; was.add[0] = -1; was.latch = l + 1; was.want = want;
	copy_site(was, c, -1, DOWN_TO_0); return 1;
}
static void copy_loop(u32 pc) {
	if (copy_of_stack(pc) || wait_for_line(pc)) return;
	int end = 0, from = -1, to = -1, count = -1, val = -1, fixed = -1, size = 0, stores = 0, cost = 0, until = 0, late = 0, sign = 1, off = 0, loads = 0, whole = 0; s8 more[16] = { 0 }, copy_of[16], copy_off[16], froms[4], tos[4]; u32 other = 0; int reused = 0, stride = 0, cmp_n = 0, cmp_m = 0, off_n = 0, off_m = 0, strict = 0, by_from = -1, by_to = -1, still = 0;
	while (end < nops && end < 8 && ops[end].kind != COND) end++;
	if (end < 1 || end == nops || end == 8) return;
	const u16 jump = peek(op_at[end]), slotted = jump & 0x0400, met = !(jump & 0x0200);      /* met: it goes on with T set */
	if ((jump & 0xF900) != 0x8900 || op_at[end] + 4 + (s8)jump * 2 != pc || op_at[0] != pc) return;
	for (int i = 0; i <= end + !!slotted; i++) {
		cost += ops[i].cycles; if (i == end) { cost = cost - ops[i].cycles + (slotted ? 2 : 3); continue; }
		const u16 op = peek(op_at[i]); const int n = op >> 8 & 15, m = op >> 4 & 15, f = op & 0xF00F;
		if (op == NOP) continue;
		if (op_at[i] != pc + i * 2) return;
		if ((f & ~4) == 0x6000 || (f & ~4) == 0x6001 || (f & ~4) == 0x6002) {
			if (loads != stores || loads == 4 || (val >= 0 && (from != m || val != n || size != 1 << (f & 3)))) return;
			from = m; val = n; size = 1 << (f & 3); froms[loads++] = more[m]; if (f & 4) more[m] += size;
		} else if ((f & ~4) == 0x2000 || (f & ~4) == 0x2001 || (f & ~4) == 0x2002) {
			if (stores == 4 || (loads && loads != stores + 1) || (val >= 0 && (val != m || size != 1 << (f & 3))) || (stores && to != n)) return;
			to = n; val = m; size = 1 << (f & 3); if (f & 4) more[n] -= size;
			tos[stores++] = more[n];
		} else if (op >> 12 == 7) { const int sum = more[n] + (s8)op; if (sum != (s8)sum) return; more[n] = sum; }
		else if (f == 0x300C && n != m) {          /* add Rm,Rn: the library of SEGA has one loop for memory and for the port of the drive */
			if (n == to && stores == 1 && by_to < 0) by_to = m; else if (n == from && loads == 1 && by_from < 0) by_from = m; else return;
			if (more[n]) return; more[n] = size;
		}
		else if (f == 0x6003) { if (other >> n & 1) return; reused |= loads && loads == stores && n == val; other |= 1 << n; copy_of[n] = m; copy_off[n] = more[m]; }      /* the last round does it */
		else if (count >= 0 || i > end) return;
		else if ((op & 0xF0FF) == 0x4010 && !met) { count = n; until = DOWN_TO_0; if (more[n]) return; more[n] = -1; }
		else if (((op & 0xF0FF) == 0x4011 || (op & 0xF0FF) == 0x4015) && met) { count = n; until = BELOW; late = !(op & 4); off = more[n]; }
		else if (((f == 0x2008 && n == m) || op == 0x88FF) && !met) {      /* tst Rn,Rn, also of a copy; cmp/eq #-1,r0 */
			const int g = f == 0x2008 ? n : 0; whole = 1; until = BELOW; late = f != 0x2008;
			if (other >> g & 1) { count = copy_of[g]; off = copy_off[g]; } else { count = g; off = more[g]; }
		} else if (f == 0x3002 || f == 0x3003 || f == 0x3006 || f == 0x3007) {      /* Rn >= Rm, Rn > Rm */
			count = met ? m : n; fixed = met ? n : m; until = UP_TO; late = !!(f & 4) ^ met; sign = f & 1; off = more[count]; cmp_n = n; cmp_m = m; off_n = more[n]; off_m = more[m]; strict = !!(f & 4);
		} else return;
	}
	if (until == UP_TO && more[count] <= 0 && more[fixed] < 0) {      /* the other way round: down to a fixed one */
		const int other_one = count; count = fixed; fixed = other_one; until = DOWN_TO; off = count == cmp_n ? off_n : off_m; late = met ? !strict : strict;
	}
	if (from >= 0 && !more[from] && units_one(loads, stores, size) && to >= 0 && more[to] == 4) { still = 1; more[from] = 4; }      /* from a port */
	if (by_from >= 0 || by_to >= 0) for (int k = 0; k < 2; k++) { const int g = k ? by_to : by_from; if (g >= 0 && (loads != 1 || more[g] || other >> g & 1 || g == val || g == to || g == from || g == count)) return; }
	/* nothing is written: a program that lets time go by and reads the same place for it (the library of SEGA for the sound: 32 times address 0, and that
	 * until the 68000 has answered) */
	if (!stores && loads == 1 && count >= 0 && !more[from] && from != val && count != val && count != from && !more[val] && !(other >> val & 1) && !(other >> from & 1) && !(other >> count & 1)
	    && by_from < 0 && by_to < 0 && until != UP_TO && until != DOWN_TO && more[count] < 0) goto wait;
	if (end + !!slotted < 2) return;
	const int units = stores, way = units && more[to] < 0 ? -size : size; stride = units == 1 && from < 0 && more[to] > size && !(more[to] & (size - 1)) ? more[to] : 0;
	if (!units || count < 0 || (loads && loads != stores) || (more[to] != way * units && !stride) || (from >= 0 && more[from] != more[to]) || to == from || to == val || from == val || count == val || more[val]) return;
	if (until == DOWN_TO_0 ? more[count] != -1 || count == to || count == from : until == UP_TO ? more[count] <= 0 || more[fixed] || fixed == count || (from >= 0 && fixed == val) : until == DOWN_TO ? more[count] >= 0 || more[fixed] || fixed == count || (from >= 0 && fixed == val) : more[count] >= 0) return;
	if (other & (1 << to | 1 << count | (reused ? 0 : 1 << val) | (from < 0 ? 0 : 1 << from) | (fixed < 0 ? 0 : 1 << fixed))) return;
	for (int i = 1; i < units; i++) if (tos[i] != tos[0] + i * way || (loads && froms[i] != froms[0] + i * way)) return;
	if (0) { wait: if (until == DOWN_TO_0 && more[count] != -1) return; }
	CopySite was = { 0, 0, 0, from, to, count, val, size, cost, 0, to >= 0 && more[to] < 0, by_from, by_to, still, -1, 0, 0, 0, until, sign, stores, whole, fixed, late, off, loads ? froms[0] : 0, to < 0 ? 0 : tos[0], more[count] < 0 ? -more[count] : more[count] }; int nadds = 0;
	for (int g = 0; g < 16; g++) if (more[g]) { if (other >> g & 1 || nadds == 8) return; was.reg[nadds] = g; was.add[nadds++] = more[g]; }
	was.stride = stride; copy_site(was, count, fixed, until);
}
static void copy_site(CopySite was, int count, int fixed, int until) {
	u16 *const at = o, *over = NULL; int h;
	if (count >= 0) {
	if (until == UP_TO) { h = src(fixed, 1); if (h != 1) MOV(h, 1); h = src(count, 0); E(0x3108 | h << 4); h = 1; }
	else if (until == DOWN_TO) { h = src(count, 1); if (h != 1) MOV(h, 1); h = src(fixed, 0); E(0x3108 | h << 4); h = 1; }
	else h = src(count, 1);
	MOVI(was.step > 20 ? 120 : 6 * was.step, 0); E(0x3002 | h << 8); over = o; E(BF);
	}
	literal((u32)at, 0); const int told = npool - 1; call(jit_copy);
	u16 *past = o; E(0xA000); E(NOP); if ((size_t)o & 2) E(NOP);      /* what it has to know stands in the program */
	CopySite *s = (CopySite *)o; was.at = at; *s = was; o += sizeof *s / 2; pool[told].val = (u32)s;
	*past |= o - past - 2; r0_is = -1; stored = NULL;
	if (over) branch_to(over, o); s->skip = 0xA000 | ((o - at - 2) & 0xFFF);
}
/* How many rounds there are before the last one */
static u32 rounds_left(const CopySite *s, u32 v, u32 fixed) {
	if (s->until == DOWN_TO_0) return v - 1;
	v += s->off; s32 x;
	if (s->until == DOWN_TO) {
		const u32 f = fixed - s->late;
		if (s->sign ? (s32)v <= (s32)f : v <= f || (s->late && !fixed)) return 0;
		return (v - f + s->step - 1) / s->step;
	}
	if (s->until == UP_TO) {
		if (s->sign ? (s32)v >= (s32)(fixed + s->late) : v >= fixed + s->late) return 0;
		x = v - fixed - s->late;
	} else { if ((s32)v < 0 || (s->whole && (v + s->late) % s->step)) return 0; x = -(s32)v - s->late; }
	return x >= 0 ? 0 : ((u32)-x + s->step - 1) / s->step;
}
static u8 *video_ram(u32 a, u32 bytes) {
	const u32 v = a & 0x1FFFFFFF; if (a >= 0x40000000) return NULL;
	if (v - 0x05C00000 < 0x80000) return (v & 0x7FFFF) + bytes <= 0x80000 ? Vdp1Ram + (v & 0x7FFFF) : NULL;
	if (v - 0x05E00000 < 0x80000) return (v & 0x7FFFF) + bytes <= 0x80000 ? Vdp2Ram + (v & 0x7FFFF) : NULL;
	return NULL;                              /* the colours stand there in another order, and are few */
}
u32 jit_c_wb(SH2_struct *sh, u32 a, u32 v);
/* The port of the CD block: what is left of the sector that is being read, as Cs2ReadLong() would give it. NULL: nothing */
static const u8 *cd_sector(u32 *longs) {
	if (Cs2Area->datatranstype < 0 || Cs2Area->datanumsecttrans >= Cs2Area->datasectstotrans) return NULL;
	const block_struct *b = Cs2Area->datatranspartition->block[Cs2Area->datatranssectpos + Cs2Area->datanumsecttrans];
	if (!b || b->size <= (s32)Cs2Area->datatransoffset) return NULL;
	*longs = (b->size - Cs2Area->datatransoffset) >> 2;
	return b->data + Cs2Area->datatransoffset;
}
static void cd_taken(u32 bytes) {
	const block_struct *b = Cs2Area->datatranspartition->block[Cs2Area->datatranssectpos + Cs2Area->datanumsecttrans];
	Cs2Area->cdwnum += bytes; Cs2Area->datatransoffset += bytes;
	if ((s32)Cs2Area->datatransoffset >= b->size) { Cs2Area->datatransoffset = 0; Cs2Area->datanumsecttrans++; }
}
int jit_c_copy(SH2_struct *sh, CopySite *s, u32 *saved, int left) {
#define REG(g) (*((g) > 6 ? sh->regs.R + (g) : saved + ((g) == 6 ? 0 : 10 - (g))))
	const int size = s->size; u32 count, on_stack[3] = { 0 };
	if (s->frame >= 0) {
		const u32 b = REG(s->frame); const u8 *m = b < 0x40000000 && !(b & 3) && (b & 0xFFFFF) < 0xFFFC0 ? host_page(b) : NULL; if (!m) goto no;
		for (int k = 0; k < 3; k++) { const u32 x = *(const u32 *)(m + (b & 0xFFFFF) + (k == 0 ? s->f_to : k == 1 ? s->f_from : s->f_end)); on_stack[k] = x << 16 | x >> 16; }
		const u32 i = REG(s->count), e = on_stack[2], t = on_stack[0] + i;
		if (s->sign ? (s32)i >= (s32)e : i >= e) return 0;
		count = e - i - 1;
		if (host_page(t) == m && ((t - b + 0x40 + count) & 0xFFFFF) < 0x80 + count) goto no;      /* it writes over what it goes by */
	} else count = rounds_left(s, REG(s->count), s->fixed < 0 ? 0 : REG(s->fixed));
	u32 n = left > 0 ? left / s->cycles : 0; if (n > count) n = count;
	if (n < 4) return 0;
	if (s->latch) {                           /* the line is the same one until the time is up. The last round but one sets R0, the last one may not */
		if ((REG(s->latch - 1) & 0xDFFFFFFF) != 0x05F80002 || (REG(s->from) & 0xDFFFFFFF) != 0x05F8000A) goto no;
		MappedMemoryReadWordNocache(sh, 0x25F80002); if ((MappedMemoryReadWordNocache(sh, 0x25F8000A) & 0xFFFF) == REG(s->want)) return 0;
		if (n == count) n--;
		s->fails = 0; REG(s->count) -= n; jit_stats.copied += n; return n * s->cycles;
	}
	if (s->stride) {                          /* every 16 bytes one long: the cache is to forget them, and here it knows nothing */
		const u32 d = REG(s->to) + s->to_off; if (d >> 29 != 2 || (d + n * s->stride) >> 29 != 2 || d & (size - 1)) goto no;
		s->fails = 0; for (int i = 0; i < 8 && s->add[i]; i++) REG(s->reg[i]) += n * s->add[i];
		jit_stats.copied += n; return n * s->cycles;
	}
	if (s->to < 0) {                          /* the last round reads it */
		const u32 a = REG(s->from) + s->from_off;
		if (a >= 0x40000000 || (a & (size - 1)) || ((a & 0x1FFFFFFF) >= 0x80000 && !host_page(a))) goto no;
		s->fails = 0; for (int i = 0; i < 8 && s->add[i]; i++) REG(s->reg[i]) += n * s->add[i];
		jit_stats.copied += n; return n * s->cycles;
	}
	u32 d = REG(s->to) + s->to_off, a = s->from < 0 ? 0 : REG(s->from) + s->from_off;
	if (s->frame >= 0) d = on_stack[0] + REG(s->count), a = on_stack[1] + REG(s->count);
	int port = s->port; const u8 *cd = NULL;
	if (s->step_to >= 0 && REG(s->step_to) != (u32)size) goto no;
	if (s->step_from >= 0) { const u32 by = REG(s->step_from); if (!by) port = 1; else if (by != (u32)size) goto no; }
	if (port) {
		u32 left; if (size != 4 || a >= 0x40000000 || (a & 0x1FFFFFFF) != 0x05818000 || !(cd = cd_sector(&left))) goto no;
		if (n > left) n = left;
		if (n < 4) return 0;
	}
	if (s->down) {                            /* d and a: the lowest ones */
		if (size == 1 && !(d & 1)) goto no;
		n &= ~1;                          /* pairs, for the memory of the VDPs */
		d -= (n * s->units - 1) * size; if (s->from >= 0) a -= (n * s->units - 1) * size;
	}
	const u32 bytes = n * size * s->units, di = d & 0xFFFFF, ai = a & 0xFFFFF; int sound = 0;
	u8 *p = d < 0x40000000 ? host_page(d) : NULL; const u8 *q = s->from < 0 || port ? (u8 *)1 : a < 0x40000000 ? host_page(a) : NULL;
	if (((d | a) & (size - 1)) || di + bytes > 0x100000 || ai + bytes > 0x100000) goto no;
	if (!q && a < 0x40000000 && (a & 0x1FFFFFFF) < 0x80000 && ai + bytes <= 0x80000) q = BiosRom;
	const u8 *seen = q ? NULL : video_ram(a, bytes);
	if (!p) {                                 /* the memory of the VDPs */
		const u32 odd = d & 1; u8 *to = video_ram(d, bytes);
		if (!to && (d & 0x1FFFFFFF) - 0x05A00000 < 0x80000 && d < 0x40000000 && di + bytes <= 0x80000 && (q || seen)) { p = SoundRam; sound = 1; goto ram; }
		if (!to || (odd && s->units > 1)) goto no;
		if (s->from >= 0 && !port && (!q || (d ^ a) & 1)) {      /* out of them into them, or an odd one to an even one. What has just been written may be read again: packed data */
			static u32 some[260]; u8 *const t = (u8 *)some + 4 - odd; u32 b = bytes;
			if (s->down || (s->units > 1 && size == 1) || (!q && !seen)) goto no;
			if (b > 1024) { n = 1024 / (size * s->units); b = n * size * s->units; }
			const u32 far = q || to == seen ? b : to - seen; u32 i = 0;
			if (q) for (; i < b; i++) t[i] = q[(ai + i) ^ 1]; else { for (; i < b && i < far; i++) t[i] = seen[i]; for (; i < b; i++) t[i] = t[i - far]; }
			if (odd) jit_c_wb(sh, d, t[0]);
			b = (b - odd) & ~1; n = (odd + b) / (size * s->units);
			if (b) VideoCopies((d & 0x1FFFFFFF) + odd, b, to + odd, t + odd, 0);
			goto done;
		}
		if (odd) jit_c_wb(sh, d, s->from < 0 ? REG(s->val) : q[ai ^ 1]);      /* the first one alone, then two at a time */
		n = odd + ((n - odd) & ~1); const u32 v = (d & 0x1FFFFFFF) + odd, b = (n - odd) * size * s->units; to += odd;
		if (port) {
			static u16 some[2352 / 2] __attribute__((aligned(32))); for (u32 i = 0; i < b >> 1; i++) some[i] = __builtin_bswap16(((const u16 *)cd)[i]);
			VideoCopies(v, b, to, (u8 *)some, 1);
		} else if (s->from >= 0) VideoCopies(v, b, to, q + ai + odd, 1);
		else {
			static u32 same[32]; const u32 x = REG(s->val), w = size == 1 ? (x & 255) * 0x01010101 : __builtin_bswap32(size == 2 ? x << 16 | (x & 0xFFFF) : x);
			for (int i = 0; i < 32; i++) same[i] = w;
			for (u32 i = 0; i < b; i += 128) VideoCopies(v + i, b - i < 128 ? b - i : 128, to + i, (u8 *)same, 0);
		}
		goto done;
	}
ram:	if (!q && !seen) goto no;
	if (!sound) for (u32 g = d & ~255; g < d + bytes; g += 256) if (marked(g)) for (u32 l = g; l < g + 256; l += 32) if (l + 32 > d && l < d + bytes && is_code(l)) goto no;
	if (port) { u16 *t = (u16 *)(p + di); const u16 *f = (const u16 *)cd; for (u32 i = bytes >> 2; i; i--, t += 2, f += 2) { const u32 x = __builtin_bswap16(f[0]), y = __builtin_bswap16(f[1]); *(u32 *)t = y << 16 | x; } goto done; }
	if (s->from < 0) {
		const u32 v = REG(s->val);
		if (size == 1) { u32 i = 0; if (di & 1) p[(di + i++) ^ 1] = v; const u16 two = (v & 255) * 0x101; for (; i + 1 < bytes; i += 2) *(u16 *)(p + di + i) = two; if (i < bytes) p[(di + i) ^ 1] = v; }
		else if (size == 2) for (u32 i = 0; i < bytes; i += 2) *(u16 *)(p + di + i) = v;
		else { const u32 w = v >> 16 | v << 16; for (u32 i = 0; i < bytes; i += 4) *(u32 *)(p + di + i) = w; }
		goto done;
	}
	if (seen) {                               /* out of them; there the bytes stand as in a Saturn */
		if ((d ^ a) & 1) { for (u32 i = 0; i < bytes; i++) p[(di + i) ^ 1] = seen[i]; goto done; }
		u32 i = 0; if (di & 1) p[di ^ 1] = seen[0], i = 1;
		for (; i + 1 < bytes; i += 2) *(u16 *)(p + di + i) = __builtin_bswap16(*(const u16 *)(seen + i));
		if (i < bytes) p[(di + i) ^ 1] = seen[i];
		goto done;
	}
	if (p == q && (di - ai < bytes || (s->down && ai - di < bytes))) goto no;   /* what was just written is read again */
	if ((di ^ ai) & 1) { for (u32 i = 0; i < bytes; i++) p[(di + i) ^ 1] = q[(ai + i) ^ 1]; }
	else {
		u32 i = 0; if (di & 1) p[di ^ 1] = q[ai ^ 1], i = 1;
		const u32 pairs = (bytes - i) & ~1;
		if (!((di ^ ai) & 2) && (p != q || di > ai || ai - di >= 64)) memcpy(p + di + i, q + ai + i, pairs);
		else for (u16 *t = (u16 *)(p + di + i), *const e = t + (pairs >> 1), *f = (u16 *)(q + ai + i); t < e; ) *t++ = *f++;
		i += pairs; if (i < bytes) p[(di + i) ^ 1] = q[(ai + i) ^ 1];
	}
done:
	if (sound) M68KWriteNotify(di, bytes);
	if (port) cd_taken(n * 4);
	s->fails = 0; jit_stats.copied += n; for (int i = 0; i < 8 && s->add[i]; i++) if (!port || s->reg[i] != s->from) REG(s->reg[i]) += n * s->add[i];
	return n * s->cycles;
no:	/* round by round, then; it is tried again after the next interrupt */
	if (++s->fails > 3) { s->fails = 0; s->go = *s->at; *s->at = s->skip;      /* as it is now: when it was written the place of its constant was not known */ icache_sync_range((uintptr_t)s->at, 2); if (ncopies_off < 8) copies_off[ncopies_off++] = s; }
	return 0;
#undef REG
}
static Block *translate_most(SH2_struct *sh, u32 pc, int most) {
	if (nblocks >= BLOCKS - 1 || nnodes > NODES - 100 || code_end - o < 4096) flush_wanted = 1;
	if (flush_wanted) jit_flush();
	u32 p = pc;
	int slots[MOST + 2], live = 1;
	memset(slots, 0, sizeof slots); memset(goes_on, 0, sizeof goes_on);
	u32 back = 0, piece = pc; int parts = 0; struct { u32 lo, hi; } part[2 * PARTS] = { };
#define NEXT(to) (part[parts].lo = piece, part[parts++].hi = p, p = piece = (to))
	/* read it. A loaded value costs a cycle when it is used at once; the memory another one when the next instructions
	 * are fetched at the same time, which is so for every second place */
	u32 own = 0, own_lo = ~0u, own_hi = 0;     /* what mova has put into R0; what the block writes through that */
	for (nops = 0; nops < most; ) {
		Info *f = ops + nops;
		if (!host_page(p)) break;
		u16 op = peek(p); const u32 here = p; int size;
		info(op, f); op_at[nops] = p;
		/* Some functions write their parameters over their own constants (the TrueMotion films). The block has to end before it reads
		 * one: constants are part of the translation, and what is written makes only the next one new. */
		if (f->kind == LITERAL) make_live(op >> 12 == 9 ? p + 4 + (op & 255) * 2 : (p & ~3) + 4 + (op & 255) * 4);
		if (f->kind == LITERAL && own_hi) {
			const int size = op >> 12 == 9 ? 2 : 4; const u32 at = size == 2 ? p + 4 + (op & 255) * 2 : (p & ~3) + 4 + (op & 255) * 4;
			if (nops && at < own_hi && at + size > own_lo && !is_live(at)) break;
		}
		if (f->kind == MEM && f->store && own && !f->base && !f->index) { const u32 at = own + f->disp; if (at < own_lo) own_lo = at; if (at + (1 << f->size) > own_hi) own_hi = at + (1 << f->size); }
		if (op >> 8 == 0xC7) own = (p & ~3) + 4 + (op & 255) * 4; else if (f->wr & 1) own = 0;
		int has_slot = f->kind == BRANCH || (f->kind == COND && op & 0x0400);
		if (has_slot) {
			info(peek(p + 2), f + 1);
			if (f[1].kind == LITERAL || f[1].kind == BRANCH || f[1].kind == COND || f[1].kind == INTERP || f[1].kind == SETSR
			    || (peek(p + 2) & 0xFF00) == 0xC700) f->kind = INTERP, has_slot = 0;
		}
		if (nops && ops[nops - 1].kind == MEM && !ops[nops - 1].store && ops[nops - 1].val >= 0 && f->rd >> ops[nops - 1].val & 1) f->cycles++;
		if (f->kind == MEM && p & 2) f->cycles++;
		nops++; p += 2;
		if (f->kind == INTERP) break;
		if (has_slot) { if (ops[nops].kind == MEM && p & 2) ops[nops].cycles++; op_at[nops] = p; slots[nops++] = 1; p += 2; }
		if (f->kind == BRANCH) {                 /* on into a small function, back out of it, along a jump */
			const int i = f - ops; u32 to;
			if (parts >= PARTS - 1) break;
			if (op == 0x000B && back) { goes_on[i] = 1; NEXT(back); back = 0; continue; }
			if (back) break;
			if ((to = callee(op, here)) && parts < PARTS - 2 && (size = small(to)) && nops + size < most - 8 && !(f[1].wr >> PR & 1)) { goes_on[i] = 1; back = here + 4; NEXT(to); continue; }
			if (op >> 12 == 10 && (to = here + 4 + ((s16)(op << 4) >> 3)) > here && nops < most / 2 && host_page(to)) { goes_on[i] = 1; NEXT(to); continue; }
			break;
		}
	}
	if (!nops) return NULL;
	NEXT(p);
	/* where is T needed? */
	u8 after[MOST + 2];
	const Info *last = ops + nops - 1 - slots[nops - 1];
	if (last->kind == BRANCH) {
		const u32 at = op_at[last - ops]; u16 op = peek(at);
		live = op >> 12 == 10 || op >> 12 == 11 ? t_live_at(at + 4 + ((s16)(op << 4) >> 3)) : 1;
	} else live = last->kind == INTERP ? 1 : t_live_at(p);
	for (int i = nops - 1; i >= 0; i--) {
		const int c = slots[i] ? i - 1 : i;
		if (ops[c].kind == COND && (slots[i] || !(peek(op_at[i]) & 0x0400))) {
			u32 t = op_at[c] + 4 + (s8)peek(op_at[c]) * 2;
			live |= t_live_at(t);
		}
		after[i] = live;
		if (ops[i].tr || ops[i].kind == INTERP) live = 1; else if (ops[i].tw) live = 0;
	}
	/* write it */
	if ((u32)o & 31) o = (u16 *)(((u32)o + 31) & ~31);
	Block *k = cur = blocks + ++nblocks;
	memset(k, 0, sizeof *k);
	k->pc = start_pc = pc; k->parts = parts; memcpy(k->part, part, sizeof k->part); k->code = o; cur_part = 0;
	for (int i = 0; i < parts; i++) k->part[parts + i].lo = ~0u;
	memset(add, 0, sizeof add);
	cyc = 0; ptr_reg = two.reg = r0_is = -1; t_native = 0; t_mem = 1;
	for (int g = 0; g < 16; g++) { known[g].k = 1; known[g].v = sh->regs.R[g]; }
	known[GBR].k = 1; known[GBR].v = sh->regs.GBR; known[PR].k = 0;
	nstubs = npool = stub_bytes = s_known = 0; s_on = sh->regs.SR.part.S;
	stored = NULL; put_guards(k); copy_loop(pc);
	int i = 0, ended = 0; signalled = 0;
	for (; i < nops; i++) {
		const u32 at = op_at[i];
		const Info *f = ops + i;
		const u16 op = peek(at);
		room(0, i);
		op_pc = at; memcpy(add0, add, sizeof add); cyc0 = cyc; t_after = after[i];
		if (f->kind == INTERP) {
			if (t_native && !t_mem) save_t();
			settle_all(); add_to(13, -cyc); leave_to(at, jit_leave_interp);
			ended = 1; break;
		}
		if (f->kind == COND) {
			const u32 target = at + 4 + (s8)op * 2;
			const int when = !(op & 0x0200), has_slot = slots[i + 1] && op & 0x0400;
			need_t();
			int taken, separate = 0;
			if (has_slot) {
				const Info *s = f + 1;
				t_after = after[i + 1];
				cyc += 1;
				if (s->tw) {                       /* T of the jump is another one than T afterwards */
					E(0x0029); use_r0(); STS(0, SLOT(G_COND)); separate = 1;
					if ((s->tr || s->kind == LOCK) && !t_mem) save_t();
				} else if (s->kind == MEM || s->kind == RMW || s->kind >= MACS) { if (!t_mem) save_t(); }
				slot(i + 1, at + 2);
				if (separate) {
					if (t_native && !t_mem) save_t();
					LDS(SLOT(G_COND), 0); use_r0(); E(0x4015);
				} else need_t();
				taken = cyc + 1; i++;
			} else { taken = cyc + 3; cyc += 1; }
			const int save = !separate && !t_mem && t_live_at(target);
			const int alone = target == pc && waits(i), idle = target <= at && (alone || (!(counters = tally.size = 0) && spins(target, at)));
			if (idle) jit_stats.idle++;
			if (target <= at) {                    /* a loop: straight on is the way back */
				u16 *over = o; E(when ? BF : BT);
				settle_from(add);
				if (save) { MOVI(when, 0); STS(0, SLOT(G_T)); }
				if (idle) put_idle_exit(target, at, taken);
				else if (!when && !has_slot && target == at - 2 && (peek(target) & 0xF0FF) == 0x4010) put_count_down(target, at, taken, peek(target) >> 8 & 15);
				else put_exit(target, at, taken);
				/* the check of the clock waits in the list, its branch is before 'over' */
				branch_to(over, o);
				if (r0_is >= 0) r0_is = -1;
			} else {
				Stub *s = stub(S_SIDE, 44); s->pc = target; s->value = at; s->cycles = taken; s->save_t = save ? 1 + when : 0;
				memcpy(s->add, add, sizeof add);
				E(when ? BT : BF);
			}
			if (separate) t_native = 0;
			continue;
		}
		if (f->kind == BRANCH) {
			const int n = op >> 8 & 15, top = op >> 12;
			if (goes_on[i]) {
				t_after = after[i + 1];
				if (f->wr >> PR & 1) { literal(at + 4, 0); use_r0(); STS(0, SLOT(PR)); changed(PR); }
				cyc += f->cycles; slot(i + 1, at + 2); i++; cur_part++;
				if (signalled) {
					const u32 to = i + 1 < nops ? op_at[i + 1] : p;
					if (t_native && !t_mem) save_t();
					settle_all(); put_exit(to, to, cyc); ended = 1; break;
				}
				continue;
			}
			u32 target = 0; int direct = 0, reg = -1;
			t_after = after[i + 1];
			if (top == 10 || top == 11) { target = at + 4 + ((s16)(op << 4) >> 3); direct = 1; }
			else if (op == 0x000B) reg = PR;
			else {
				settle(n); reg = n;
				const int relative = top == 0;
				if (known[n].k == 2) { target = known[n].v + (relative ? at + 4 : 0); direct = 1; }
				else if (relative) {
					int h = src(n, 0);
					literal(at + 4, 1); ADD(h, 1); STS(1, SLOT(TMP)); reg = TMP;
				}
			}
			if (!direct && reg != TMP && ops[i + 1].wr >> reg & 1) { int h = src(reg, 1); STS(h, SLOT(TMP)); reg = TMP; }
			if (f->wr >> PR & 1) { literal(at + 4, 0); use_r0(); STS(0, SLOT(PR)); }
			cyc += f->cycles;
			slot(i + 1, at + 2);
			if (t_native && !t_mem && after[i + 1]) save_t();
			settle_all();
			if (direct && target == pc && waits(i + 1)) put_idle_exit(target, at, cyc);
			else if (direct) put_exit(target, signalled ? target : at, target <= at && top == 10 && spins(target, at) ? -1 : cyc);
			else {
				add_to(13, -cyc);
				int h = host_of[reg];
				if (h >= 0) MOV(h, 0); else LDS(SLOT(reg), 0);
				put_jump();
			}
			ended = 1; break;
		}
		one(i, at);
		cyc += f->cycles;
		if (signalled) {
			if (t_native && !t_mem) save_t();
			settle_all(); put_exit(at + 2, at + 2, cyc); ended = 1; break;
		}
	}
	if (!ended) {
		if (t_native && !t_mem && t_live_at(p)) save_t();
		settle_all(); put_exit(p, p - 1, cyc);
	}
	put_stubs();
	if (bad) { bad = 0; o = k->code; if (k->flags & GUARDED) nguards--; k->flags = 0; nblocks--; jit_stats.again++; return translate_most(sh, pc, most / 2); }
	if (k->flags & GUARDED) put_front(k);
	if (o > code_end) { dbglog(DBG_ERROR, "jit: no room\n"); arch_exit(); }
#ifdef ALIGN
	extern void jit_slots(const char *, const u16 *, const u16 *); jit_slots("sh2", (u16 *)k->code, (u16 *)o);
#endif
	icache_sync_range((uintptr_t)k->code, (o - k->code) * 2);
	/* where it came from */
	for (int n = 0; n < 2 * k->parts; n++) {
		u32 a = k->part[n].lo, b = k->part[n].hi;
		if (a >= b) { k->part[n].lo = k->part[n].hi = 0; continue; }
		b -= a; a &= 0x07FFFFFF; if ((a & 0x07F00000) != 0x00200000) a = 0x06000000 | (a & 0xFFFFF);      /* all mirrors are one */
		k->part[n].lo = a; k->part[n].hi = a + b;
	}
	if (k->flags & GUARDED) { Block *last; variants(pc, &last); if (last) *guards[last->flags >> 3].other = k->code; else fronts[guards[k->flags >> 3].front].first = k->code; }
	k->sum = sum_of(k); enter(k);
	jit_stats.blocks++; jit_stats.guest += nops; jit_stats.host += o - k->code;
	return k;
}

static Block *translate(SH2_struct *sh, u32 pc) {
	if (bury_wanted && !flush_wanted) bury();
	int tries = 8;
	if (!flush_wanted && nnodes <= NODES - 100) for (u16 *link = &aside[pc >> 1 & 1023]; *link && tries; link = &under[*link]) {
		Block *k = blocks + *link; if (k->pc != pc) continue;
		u32 at[GUARDS]; u8 half[GUARDS]; tries--; if (k->sum != sum_of(k) || words_of(k, at, half)) continue;
		*link = under[*link]; k->flags = 0; enter(k); jit_stats.revived++;
		return k;
	}
	return translate_most(sh, pc, MOST);
}
static Block *block_at(SH2_struct *sh, u32 pc) {
	u16 *link = &look[pc >> 1 & (LOOK - 1)];
	Block *k;
	while (*link) {
		k = blocks + *link;
		if (k->flags & DEAD) { *link = k->next; continue; }
		if (k->pc == pc && (!(k->flags & GUARDED) || as_made(k))) goto found;
		link = &k->next;
	}
	if (!(k = translate(sh, pc))) return NULL;
found:;
	int h = pc >> 1 & ((1 << J_HASH) - 1);
	if (k->flags & GUARDED) fronts[guards[k->flags >> 3].front].front = k->code;
	jit_hash[h].pc = pc; jit_hash[h].code = ENTRY(k);
	return k;
}
u32 jit_guest(u32 at) {                       /* for profiles: the program of the block at this address */
	int b = 0; for (int i = 1; i < nblocks; i++) if ((u32)blocks[i].code <= at && blocks[i].code >= blocks[b].code) b = i;
	return b && (u32)blocks[b].code + 4096 > at ? blocks[b].pc : 0;
}
static void link_exit(Exit *e, Block *k) {
	u16 *at = (u16 *)((u32)e - 6), *to = ENTRY(k);
	if (at[0] >> 8 != 0xD0) at--;                /* there was a nop before the record */
	e->literal = to; e->next = k->in; k->in = e;
	int d = to - at - 2;
	if (d >= -2048 && d < 2048) { at[0] = 0xA000 | (d & 0xFFF); at[1] = at[2]; }     /* what stands behind the jump comes along */
	else at[1] = 0x402B;
	icache_sync_range((uintptr_t)at, 4);
}

/* ---- memory for translated code: everything but the common case */
#ifdef STATS_WHERE
u32 jit_where[1024][2];                       /* what goes the slow way: address / 4 and kind, number */
#ifndef WHERE_MASK
#define WHERE_MASK ~0xFFFFu
#endif
static void where(u32 a, int w) { u32 k = (a & WHERE_MASK) | w; int h = (k * 2654435761u) >> 22; for (int i = 0; i < 8; i++, h = (h + 1) & 1023) if (jit_where[h][0] == k || !jit_where[h][1]) { jit_where[h][0] = k; jit_where[h][1]++; return; } }
#define WHERE(w) where(a, w);
#else
#define WHERE(w)
#endif
u32 jit_wait;                                  /* what a read costs beyond the instruction: sh2jit_asm.S takes it off */
#define SLOW(T, what) ({ const u32 t_ = sh->cycles; const T v_ = what; jit_wait = sh->cycles - t_; sh->cycles = t_; v_; })
s32 jit_c_rb(SH2_struct *sh, u32 a) { WHERE(0) u8 *p = a < 0x40000000 ? host_page(a) : NULL; return p ? (s8)p[(a & 0xFFFFF) ^ 1] : SLOW(s8, MappedMemoryReadByteNocache(sh, a)); }
static int block_with(u32 from) { int b = 0; for (int step = 1 << 15; step; step >>= 1) if (b + step <= nblocks && (u32)blocks[b + step].code <= from) b += step; return b; }      /* they lie one behind the other */
/* A program that reads the state of the screen makes lines two steps long, in case it waits for the end of a line. Most
 * only want to know about the end of the picture: then the code masks other bits. from: where the block goes on */
static int only_picture(u32 from) {
	u32 *h = looks[from * 0x9E3779B1u >> 25];
	if (h[0] == from) return h[1];
	int yes = 0, no = 0; const int b = block_with(from);
	if (b) for (int k = 0; k < blocks[b].parts; k++) for (u32 a = blocks[b].part[k].lo, last = 0; a < blocks[b].part[k].hi; a += 2) {
		const u16 op = peek(a), next = peek(a + 2);
		if ((op & 0xF00F) == 0x6001 || op >> 8 == 0x85 || (op & 0xF00F) == 0x000D) { last = a; continue; }
		if (!last || a > last + 10) continue;
		if (op >> 8 == 0xC8 || op >> 8 == 0xC9 || (op >> 12 == 14 && ((next & 0xF00F) == 0x2008 || (next & 0xF00F) == 0x2009) && ((next >> 4 & 15) == (op >> 8 & 15) || (next >> 8 & 15) == (op >> 8 & 15)))) { if (op & 4) no = 1; else yes = 1; last = 0; }
	}
	h[0] = from; return h[1] = yes && !no;
}
extern int vdp2_watched;
#define SCREEN(a, read) do { if (((a) & 0x1FFFFFFC) == 0x05F80004) { int w = vdp2_watched; u32 v = read; if (only_picture(*from)) vdp2_watched = w; return v; } } while (0)
s32 jit_c_rw(SH2_struct *sh, u32 a, const u32 *from) { WHERE(0) SCREEN(a, (s32)(s16)MappedMemoryReadWordNocache(sh, a)); u8 *p = a < 0x40000000 ? host_page(a) : NULL; return p ? *(s16 *)(p + (a & 0xFFFFE)) : SLOW(s16, MappedMemoryReadWordNocache(sh, a)); }
u32 jit_c_rl(SH2_struct *sh, u32 a) { WHERE(0) u8 *p = a < 0x40000000 ? host_page(a) : NULL; return p ? T2ReadLong(p, a & 0xFFFFC) : SLOW(u32, MappedMemoryReadLongNocache(sh, a)); }
/* Waits for the DSP of the SCU: a loop that reads which interrupts came, and goes round as long as the 20 for the end of its program is not
 * there. That can only come when these cycles are over, so they are over now: Sonic R went round 56000 times in a second */
static int waits_for_dsp(u32 from) {
	u32 *h = looks_dsp[from * 0x9E3779B1u >> 28];
	if (h[0] == from) return h[1];
	const int b = block_with(from); int loops = 0;
	if (b) for (int k = 0; k < blocks[b].parts; k++) for (u32 a = blocks[b].part[k].lo, to = 0; a < blocks[b].part[k].hi; a += 2) {
		const u16 op = peek(a), jump = op & 0xFF00;
		if (jump != 0x8900 && jump != 0x8D00) continue;      /* on when T: the bit is 0 */
		to = a + 4 + (s8)op * 2; if (to > a || to + 16 < a) continue;
		int reads = 0, mask = 0, tests = 0, fine = 1;
		for (u32 i = to >= 8 ? to - 8 : to; i <= a + (jump == 0x8D00 ? 2 : 0); i += 2) {
			const u16 is = peek(i), f = is & 0xF00F; if (is == op && i == a) continue;
			if (is >> 12 == 14 ? (is & 255) == 0x20 : (is & 0xFEFF) == 0xC820) mask = 1;      /* mov #32,Rn; tst or and #32,R0 */
			if (f == 0x6002) reads++;
			if (i < to) continue;
			if (f == 0x2008 || is >> 8 == 0xC8) tests = i < a;
			else if (is != 9 && f != 0x6002 && f != 0x6003 && f != 0x2009 && is >> 12 != 14 && is >> 12 != 13 && is >> 8 != 0xC9) fine = 0;
		}
		if (fine && mask && tests && reads) loops++;
	}
	h[0] = from; return h[1] = loops == 1;
}
extern scudspregs_struct *ScuDsp;
u32 jit_l_rl(SH2_struct *sh, u32 a, const u32 *from, int left) {
	if ((a & 0x1FFFFFFF) == 0x05FE00A4 && !(ScuRegs->IST & 0x20) && ScuDsp->ProgControlPort.part.EX && left > 0 && waits_for_dsp(*from)) { jit_wait = left; return ScuRegs->IST; }
	return jit_c_rl(sh, a);
}
u32 jit_c_wb(SH2_struct *sh, u32 a, u32 v) { WHERE(1)
	u8 *p = a < 0x40000000 ? host_page(a) : NULL;
	if (!p) { u32 t = sh->cycles; MappedMemoryWriteByteNocache(sh, a, v); t = sh->cycles - t; sh->cycles -= t; return t; }
	p += (a & 0xFFFFF) ^ 1; if (*p == (u8)v) return 0;      /* programs that change themselves often write what is there */
	*p = v; if (is_code(a)) written(a, 1);
	return 0;
}
u32 jit_c_ww(SH2_struct *sh, u32 a, u32 v) { WHERE(1)
	u8 *p = a < 0x40000000 ? host_page(a) : NULL;
	if (!p) { u32 t = sh->cycles; MappedMemoryWriteWordNocache(sh, a, v); t = sh->cycles - t; sh->cycles -= t; return t; }
	p += a & 0xFFFFE; if (*(u16 *)p == (u16)v) return 0;
	*(u16 *)p = v; if (is_code(a)) written(a, 2);
	return 0;
}
u32 jit_c_wl(SH2_struct *sh, u32 a, u32 v) { WHERE(1)
	u8 *p = a < 0x40000000 ? host_page(a) : NULL;
	if (!p) { u32 t = sh->cycles; MappedMemoryWriteLongNocache(sh, a, v); t = sh->cycles - t; sh->cycles -= t; return t; }
	if (T2ReadLong(p, a & 0xFFFFC) == v) return 0;
	T2WriteLong(p, a & 0xFFFFC, v); if (is_code(a)) written(a, 4);
	return 0;
}
void jit_c_count(u32 a, u32 rounds, u32 how) { /* a counter in memory gets what the loop would have added */
	u8 *p = host_page(a); const u32 v = (s8)(how >> 8) * rounds, i = a & 0xFFFFF; const int size = how & 255;
	if (size == 1) p[i ^ 1] += v; else if (size == 2) *(u16 *)(p + (i & ~1)) += v; else T2WriteLong(p, i & ~3, T2ReadLong(p, i & ~3) + v);
	if (is_code(a)) written(a, size);
}
u8 *jit_c_ptr(u32 a, int write) {
	u8 *p = a < 0x40000000 ? host_page(a) : NULL;
	if (!p) return NULL;
	if (write && marked(a)) for (u32 q = a; q < a + 128 + 31; q += 32) if (is_code(q < a + 127 ? q : a + 127)) return NULL;      /* as far as the base register is used, see run() */
	return p + (a & 0xFFFFF);
}

/* ---- the interface of a processor core */
SH2_struct *sh2_context(int slave) {
	if (!arena) arena = calloc(1, 0x82020);
	return (SH2_struct *)(arena + slave * 0x20000);
}
static int init(enum SHMODELTYPE model, SH2_struct *m, SH2_struct *s) {
	SH2InterpreterInit(model, m, s);
	_Static_assert(offsetof(Cs2, reg.HIRQ) == CD_HIRQ && offsetof(Cs2, reg.CR1) == CD_CR1 && offsetof(Cs2, reg.CR3) == CD_CR1 + 4 && offsetof(Cs2, isonesectorstored) == CD_FLAGS
		&& offsetof(Cs2, isdiskchanged) == CD_FLAGS + 4 && offsetof(Cs2, isbufferfull) == CD_FLAGS + 8, "sh2jit.h");
	_Static_assert(sizeof(SH2_struct) < 0x20000 && offsetof(sh2regs_struct, SR) == J_REGS + J_SR && offsetof(SH2_struct, jit) == J_REGS + J_REASON && offsetof(SH2_struct, onchip.DVSR) == J_REGS + J_DVSR && offsetof(SH2_struct, onchip.TIER) == J_REGS + J_TIER && offsetof(SH2_struct, DataArray) == J_REGS + J_CACHE, "sh2jit.h");
	code_base = memalign(32, CODE_SIZE); code_end = code_base + CODE_SIZE / 2;
	blocks = malloc(sizeof *blocks * BLOCKS); nodes = malloc(sizeof *nodes * NODES);
	if (!code_base || !blocks || !nodes) return -1;
	for (u32 k = 0; k < 0x400; k++) {
		u8 *p = host_page(k << 20); jit_pages[k].host = p; jit_pages[k].marks = !p ? NULL : (k & ~0x200) == 2 ? low_mark : MARK(0);
	}
	jit_flush();
	return 0;
}
/* The function of the program the BIOS would call for this interrupt. 0: there is none, many leave the one at the end of every line on
 * all the same. 1: this is not for the BIOS. A library most of them have takes all itself and looks into a table of its own */
static u32 function_for(const SH2_struct *c, u32 vector) {
	static const u16 front[13] = { 0x021E, 0x2228, 0x8907, 0x4F12, 0x4F02, 0x4F22, 0x420B, 9, 0x4F26, 0x4F06, 0x4F16, 0x000B, 9 };
	const u32 v = c->regs.VBR + (vector << 2);
	if (vector - 0x40 >= 14 || v >> 20 != 0x060 || T2ReadLong(HighWram, v & 0xFFFFC) != 0x400 + (vector - 0x40) * 4) return 1;
	const u32 h = T2ReadLong(HighWram, 0x900 + (vector << 2)), at = h & 0xFFFFF;
	if (h == 0x06000610) return T2ReadLong(HighWram, 0x610) == 0x000B0009 ? 0 : h;
	if (h >> 20 != 0x060 || h & 1 || at - 0x1000 > 0xFE000) return h;
	/* mov #vector,R0; bra front; shll2 R0 */
	static u32 known, known_table, known_from;    /* the last one. Another program may lie there by now, with a table somewhere else */
	if (known == h && T2ReadWord(HighWram, at) == (0xE000 | vector) && T2ReadLong(HighWram, known_from) == (0x06000000 | known_table)) return T2ReadLong(HighWram, known_table + (vector << 2));
	if (T2ReadWord(HighWram, at) != (0xE000 | vector) || T2ReadWord(HighWram, at + 2) >> 12 != 10 || T2ReadWord(HighWram, at + 4) != 0x4008) return h;
	const u32 f = at + 6 + ((s32)(s16)(T2ReadWord(HighWram, at + 2) << 4) >> 3);
	if (f & 1 || f - 0x1000 > 0xFD000 || T2ReadWord(HighWram, f) >> 8 != 0xD1) return h;
	for (int k = 0; k < 13; k++) if (T2ReadWord(HighWram, f + 2 + k * 2) != front[k]) return h;
	const u32 from = ((f + 4) & ~3u) + (T2ReadWord(HighWram, f) & 255) * 4, table = T2ReadLong(HighWram, from);
	if (table >> 20 != 0x060 || table & 3 || (table & 0xFFFFF) > 0xFF000) return h;
	known = h; known_table = table & 0xFFFFF; known_from = from; return T2ReadLong(HighWram, known_table + (vector << 2));
}
static int for_nobody(const SH2_struct *c, u32 vector) { return !function_for(c, vector); }
/* A library of Sega has a function for the end of every line that counts down, and does something only when that is over (the films and
 * menus of the Flash Sega Saturn discs, Sonic Jam). Where is the counter? 0: this is another function */
static u32 line_counter(const SH2_struct *c) {
	/* two editions of it. 00: what differs, that is where the address of the counter lies. Then the end, and where that is */
	static const struct { u8 words, literal, end; u16 head[10], tail[4]; } kind[2] = {
		{ 10, 3, 0x48, { 0x2F86, 0x2F96, 0x4F22, 0xD900, 0x6192, 0x6013, 0x70FF, 0x88FF, 0x8F1A, 0x2902 }, { 0x4F26, 0x69F6, 0x000B, 0x68F6 } },
		{ 9, 2, 0x40, { 0x2FE6, 0x4F22, 0xDE00, 0x63E2, 0x73FF, 0x2E32, 0x7301, 0x2338, 0x8B16 }, { 0x4F26, 0x000B, 0x6EF6, 0x6EF6 } } };
	static u32 known, counter, known_from;        /* the last one that was looked at */
	const u32 h = function_for(c, 0x42);
	if (h >> 20 != 0x060 || h & 1 || (h & 0xFFFFF) > 0xFF800) return 0;
	const u32 at = h & 0xFFFFF; const int k = T2ReadWord(HighWram, at) == 0x2FE6;
	if (known == h && T2ReadWord(HighWram, at) == kind[k].head[0] && T2ReadWord(HighWram, at + 10) == kind[k].head[5] && T2ReadLong(HighWram, known_from) == counter) return counter;
	for (int i = 0; i < kind[k].words; i++) if ((T2ReadWord(HighWram, at + i * 2) & (i == kind[k].literal ? 0xFF00 : 0xFFFF)) != kind[k].head[i]) return 0;
	for (int i = 0; i < 4 - k; i++) if (T2ReadWord(HighWram, at + kind[k].end + i * 2) != kind[k].tail[i]) return 0;
	const u32 word = at + kind[k].literal * 2, from = ((word + 4) & ~3u) + (T2ReadWord(HighWram, word) & 255) * 4, a = T2ReadLong(HighWram, from);
	if (a >> 20 != 0x060 || a & 3) return 0;
	known = h; known_from = from; return counter = a;
}
/* The interrupt at the end of a line is on. In how many of the next ones does it only count, or nothing at all? */
int jit_quiet_lines(void) {
	if (for_nobody(MSH2, 0x42)) return 1000;
	const u32 at = line_counter(MSH2), n = at ? T2ReadLong(HighWram, at & 0xFFFFF) : 0;
	return n > 1000 ? 1000 : n;
}
/* Some lines went by in one go: the last one sends its interrupt, these would have been taken too */
void jit_lines_gone(int n) {
	const u32 at = MSH2->regs.SR.part.I ? 0 : line_counter(MSH2); if (!at) return;
	const u32 left = T2ReadLong(HighWram, at & 0xFFFFF); if (left > (u32)n) { jit_c_wl(MSH2, at, left - n); MSH2->cycles += 80 * n; }
}
static void copies_on(void) { while (ncopies_off) { CopySite *s = copies_off[--ncopies_off]; *s->at = s->go; icache_sync_range((uintptr_t)s->at, 2); } }
static void interrupts(SH2_struct *c) {
	interrupt_struct *i;
	for (;;) {
		if (!c->NumberOfInterrupts) return;
		i = c->interrupts + c->NumberOfInterrupts - 1;
		if (i->level <= c->regs.SR.part.I) return;
		if (!for_nobody(c, i->vector)) {
			const u32 at = i->vector == 0x42 && c == MSH2 ? line_counter(c) : 0, n = at ? T2ReadLong(HighWram, at & 0xFFFFF) : 0;
			if (!n) break;
			jit_c_wl(c, at, n - 1); c->cycles += 20;
		}
		c->NumberOfInterrupts--; c->isIdle = c->isSleeping = 0; c->cycles += 60;
	}
	nap[c == SSH2].still = 0; if (ncopies_off) copies_on();
	c->regs.R[15] -= 4; jit_c_wl(c, c->regs.R[15], c->regs.SR.all);
	c->regs.R[15] -= 4; jit_c_wl(c, c->regs.R[15], c->regs.PC);
	c->regs.SR.part.I = i->level;
	c->regs.PC = jit_c_rl(c, c->regs.VBR + (i->vector << 2));
	c->NumberOfInterrupts--; c->isIdle = c->isSleeping = 0;
	if (c->regs.PC - 0x400 < 0x38 && yabsys.emulatebios && BiosHandleFunc(c)) interrupts(c);      /* straight on: some take one in every line */
}
#ifdef STATS
u32 jit_often[65536];                         /* what the interpreter had to do */
#endif
static void step(SH2_struct *c) {
	c->instruction = fetchlist[c->regs.PC >> 20 & 0xFF](c, c->regs.PC);
	opcodes[c->instruction](c);
	jit_stats.interpreted++;
#ifdef STATS
	jit_often[c->instruction]++;
#endif
}
/* ---- waiting in general
 * When the time is up in the middle of a loop, the interpreter plays the program on without touching anything. If all
 * registers come back to where they were, the program only waits for one of the values it has read. The processor then
 * sleeps until one of them is another one or an interrupt comes, whatever functions the loop calls. */
#define AHEAD 20000
static SH2_struct *awake, *dream;             /* the real one, and the one that plays */
static struct { u32 at, val; } pushed[48]; static int pushes, spoiled;
static u32 real(u32 a, int size) { return size == 1 ? (u8)MappedMemoryReadByteNocache(awake, a) : size == 2 ? (u16)MappedMemoryReadWordNocache(awake, a) : MappedMemoryReadLongNocache(awake, a); }
static int harmless(u32 a) {                  /* registers that may be looked at any number of times */
	if ((a & ~1u) == 0xFFFFFE10) return 1;
	a &= 0x1FFFFFFF;
	return (a & ~1u) == 0x05890008 || (a & ~1u) == 0x05F80004 || (a & ~1u) == 0x05D00010 || (a & ~3u) == 0x05FE007C || a == 0x00100063;
}
/* The JO ENGINE and others start a division only to let time pass. The dream has a unit of its own for that, which has to
 * end with what the real one holds. */
#define DIVISION(a) (((a) & ~0x1Fu) == 0xFFFFFF00 && ((a) & 0x1F) != 8 && ((a) & 0x1F) != 12)
#define DIVIDES(c) (&(c)->onchip.DVSR)
static int divides;
/* A lock that is taken for each look and given back: bytes that were written and hold at the end what they held. Only a free
 * one, 0, may be slept over, the other processor waits for it */
static struct { u32 at; u8 val, was, changed; } lent[4]; static int lents;
/* And one that counts its rounds in the memory, to see how much time is left over (Die Hard Arcade): it gets what it would have counted */
static struct { u32 at, val, start; s32 by, first; int far, begun; } score;
/* Or it knocks at the other processor every few rounds, and divides in between to keep off the bus (the JO ENGINE waits for the second one like
 * that): its count is only looked at by and #15. Then the rounds from one knock to the next are played, and that is how long it sleeps at once */
static int knocks;
static u32 watched(u32 a, int size) {
	if ((dream->instruction & 0xB000) == 0x9000 && a - (dream->regs.PC & ~3u) < 1028) return real(a, size);      /* a constant of the program */
	if (DIVISION(a) && size == 4) { if (!divides) { divides = 1; memcpy(DIVIDES(dream), DIVIDES(awake), 32); } return OnchipReadLong(dream, a & 0x1FF); }
	const u8 *p = a < 0x40000000 ? host_page(a) : NULL;
	for (int i = pushes - 1; i >= 0; i--) if (pushed[i].at == (a & ~3u)) { if (size != 4) spoiled = 1; return pushed[i].val; }
	if (!p && !harmless(a)) { spoiled = 1; return 0; }
	for (int i = 0; i < lents; i++) if ((lent[i].at ^ a) << 3 < 32) { if (size != 1) spoiled = 1; else if (lent[i].at == a) return lent[i].val; }
	for (int i = 0; i < trial.n; i++) if (trial.w[i].at == a && trial.w[i].size == size) return trial.w[i].val;
	if (score.at && (score.at ^ a) << 3 < 32) { if (size != 4) spoiled = 1; return score.val; }
	if (trial.n == WATCH) { spoiled = 1; return 0; }
	const u32 t = awake->cycles; u32 v = real(a, size), o = a & 0xFFFFF; int n = trial.n++;
	dream->cycles += awake->cycles - t; awake->cycles = t;
	trial.w[n].at = a; trial.w[n].size = size; trial.w[n].val = v; trial.w[n].ram = p ? p + (size == 1 ? o ^ 1 : o) : NULL;
	return v;
}
static u8 FASTCALL d_rb(SH2_struct *s, u32 a) { return watched(a, 1); }
static u16 FASTCALL d_rw(SH2_struct *s, u32 a) { return watched(a, 2); }
static u32 FASTCALL d_rl(SH2_struct *s, u32 a) { return watched(a, 4); }
static void FASTCALL d_w(SH2_struct *s, u32 a, u32 v) { spoiled = 1; }
static void FASTCALL d_wb(SH2_struct *s, u32 a, u8 v) {
	if (a >= 0x40000000 || !host_page(a)) { spoiled = 1; return; }
	int i = 0; while (i < lents && lent[i].at != a) i++;
	if (i == 4) { spoiled = 1; return; }
	if (i == lents) { lent[i].was = watched(a, 1); lent[i].at = a; lent[i].changed = 0; lents++; }
	lent[i].val = v; lent[i].changed |= v != lent[i].was;
}
static int given_back(void) {
	for (int i = 0; i < lents; i++) if (lent[i].val != lent[i].was || (lent[i].changed && lent[i].was)) return 0;
	return 1;
}
static void FASTCALL d_ww(SH2_struct *s, u32 a, u16 v) { if ((a & 0xDF000000) == 0x01000000) { knocks++; trial.tell = a; trial.told = v; return; } if (a & 1 || a >= 0x40000000 || !host_page(a) || watched(a, 2) != v) spoiled = 1; }
/* On the stack it does no harm: what lies below is not used any more. If the program was caught inside of a function, the round goes
 * through its callers, too, and at the end the stack above has to be as it was: stack_same() */
static void FASTCALL d_wl(SH2_struct *s, u32 a, u32 v) {
	const u32 sp = awake->regs.R[15];
	if (DIVISION(a) && ((a & 0x1F) == 0 || ((a & 0x1F) == 4))) {
		if (!divides) { divides = 1; memcpy(DIVIDES(dream), DIVIDES(awake), 32); }
		if ((a & 4) && !dream->onchip.DVSR) spoiled = 1; else OnchipWriteLong(dream, a & 0x1FF, v);
		return;
	}
	if (a >= sp + 256 || a < sp - 256 || a & 3) {
		if (score.at == a) { score.val = v; return; }
		if (!(a & 3) && a < 0x40000000 && host_page(a) && watched(a, 4) == v) return;      /* it is there already, and if not any more this wakes up */
		int n = 0; while (n < trial.n && trial.w[n].at != a) n++;
		if (score.at || a & 3 || n == trial.n || trial.w[n].size != 4 || !trial.w[n].ram) { spoiled = 1; return; }
		score.at = a; score.start = trial.w[n].val; score.val = v; trial.w[n] = trial.w[--trial.n]; return;
	}
	for (int i = 0; i < pushes; i++) if (pushed[i].at == a) { pushed[i].val = v; return; }
	if (pushes == 48) { spoiled = 1; return; }
	pushed[pushes].at = a; pushed[pushes++].val = v;
}
static int stack_same(void) {
	for (int i = 0; i < pushes; i++) if (pushed[i].at >= awake->regs.R[15] && real(pushed[i].at, 4) != pushed[i].val) return 0;
	return 1;
}
/* how often it was in vain to look at the loop there, or not worth it because it woke up at once */
static u8 *failure(const SH2_struct *c, u32 pc) {      /* each place counts for itself: one that works must not keep a loop awake */
	static struct { u16 is; u8 n, seen; } failed[2048];      /* many come by once only: with few places they push out those that count (Gekitotsu Koshien) */
	const u32 key = (pc | c == SSH2) * 0x9E3779B1u; const u16 is = key >> 5; u32 h = key >> 21;
	if (failed[h].is != is) { if (failed[h ^ 1].is == is) h ^= 1; else { if (failed[h].n + failed[h].seen > failed[h ^ 1].n + failed[h ^ 1].seen) h ^= 1; failed[h].is = is; failed[h].n = failed[h].seen = 0; } }
	return &failed[h].n;
}
/* A loop that waits may count down between two looks (Fighting Vipers: dt r0; bf to it, 64 times), and the time is nearly always over in
 * there, where no two rounds are alike. The rest of the count is let pass at once, with all its cycles; behind it they are alike */
static inline int count_down(SH2_struct *c) {
	const u32 pc = c->regs.PC; const u16 op = peek(pc);
	if ((op & 0xF0FF) != 0x4010 || peek(pc + 2) != 0x8BFD) return 0;
	u32 *const n = &c->regs.R[op >> 8 & 15];
	if (*n - 1 >= 256) return 0;
	c->cycles += *n * 4 - 2; *n = 0; c->regs.SR.part.T = 1; c->regs.PC = pc + 4;
	return 1;
}
static __attribute__((noinline)) void look_closer(SH2_struct *c, u8 *f) {
	if (count_down(c)) { static u32 turn; f = failure(c, c->regs.PC); if (*f >= 3 && ++turn & 63) return; }      /* behind it is another place, with its own failures */
	if (!dream) {
		if (!(dream = calloc(1, sizeof *dream))) return;
		dream->MappedMemoryReadByte = (void *)d_rb; dream->MappedMemoryReadWord = (void *)d_rw; dream->MappedMemoryReadLong = (void *)d_rl;
		dream->MappedMemoryWriteByte = (void *)d_wb; dream->MappedMemoryWriteWord = (void *)d_ww; dream->MappedMemoryWriteLong = (void *)d_wl;
	}
	awake = c; dream->regs = c->regs; dream->isslave = c->isslave; dream->cycles = 0;
	trial.n = lents = pushes = spoiled = divides = trial.counts = trial.slept = 0; trial.pc = c->regs.PC; trial.sp = c->regs.R[15]; trial.pr = c->regs.PR;
	/* It sleeps when a round ends exactly as it began. The first may still differ: T is not kept where nobody asks for it,
	 * and to wake up in that round is as good as in any other. */
	static struct { sh2regs_struct regs; u32 div[8]; } was; int rounds = 0; u32 from = 0;
	int steps = 0; was.regs = c->regs; memcpy(was.div, DIVIDES(c), 32); score.at = 0; score.far = score.begun = 0; trial.score = 0; trial.rest = 0; u32 began = 0; knocks = 0; trial.often = 0; int who = -1, often = 0, turn = 0;
	for (int n = 0; n < 500 && !spoiled; n++) { steps = n;
		const u32 pc = dream->regs.PC; if (!host_page(pc)) break;
		const u16 op = peek(pc);
		if (op != 0x001B) {
			if (trial.counts) {                /* only what tells more from less may look at the count: nothing that waits for one value */
				static Info f; info(op, &f); u32 mine = 1u << trial.reg[0]; if (trial.counts > 1) mine |= 1u << trial.reg[1];
				const int slot = f.kind == BRANCH || (f.kind == COND && op & 0x0400);      /* what stands behind a jump is done with it */
				for (int k = 0; k <= slot; k++) {
					const u16 is = k ? peek(pc + 2) : op; const int kind = is & 0xF00F, one = is & 0xF0FF;
					if (k) info(is, &f);
					if (f.rd & mine && is >> 12 != 7 && kind != 0x3002 && kind != 0x3003 && kind != 0x3006 && kind != 0x3007 && one != 0x4011 && one != 0x4015) spoiled = 1;
				}
				if (spoiled) break;
			}
			if ((op & 0xFF0F) == 0x6003) {                         /* mov Rn,r0; and #15,r0 */
				const u16 next = peek(pc + 2); const int m = next & 255;
				if (next >> 8 == 0xC9 && m && m < 16 && !(m & (m + 1))) { if (who < 0) who = op >> 4 & 15, often = m + 1; else if (who != (op >> 4 & 15) || often != m + 1) break; }
			}
			if (trial.often) {
				static Info f; info(op, &f);
				if (f.rd >> who & 1 && op != (0x6003 | who << 4) && op >> 12 != 7) break;
			}
			if ((op & 0xF0FF) != 0x4010 || trial.counts || !count_down(dream)) { dream->instruction = op; opcodes[op](dream); }
			if (dream->regs.PC != trial.pc) continue;
			if (spoiled) break;
			if (dream->regs.R[15] != trial.sp || dream->regs.PR != trial.pr) break;
			if (who >= 0 && !trial.often && rounds == 1 && !(pushes || lents || score.at)) {
				const s32 by = dream->regs.R[who] - was.regs.R[who];
				if (by != 1 && by != -1) break;
				trial.often = often; trial.step = by * often; knocks = 0; turn = 0; from = dream->cycles; was.regs = dream->regs; memcpy(was.div, divides ? DIVIDES(dream) : DIVIDES(c), 32);
			}
			if (trial.often) {
				if (turn++ < often) continue;
				was.regs.R[who] += trial.step; trial.reg[0] = who; trial.round = dream->cycles - from;
				if (knocks > 1 || trial.round < 1 || pushes || lents || score.at || trial.n == 0) break;
				if (!knocks) trial.tell = 0;
			}
			if (memcmp(dream->regs.R, was.regs.R, sizeof was.regs.R) || dream->regs.SR.all != was.regs.SR.all || dream->regs.GBR != was.regs.GBR
			    || dream->regs.MACH != was.regs.MACH || dream->regs.MACL != was.regs.MACL || (divides && memcmp(DIVIDES(dream), was.div, 32))) {
				if (!rounds++) { was.regs = dream->regs; memcpy(was.div, divides ? DIVIDES(dream) : DIVIDES(c), 32); from = began = dream->cycles; score.begun = !!score.at; score.first = score.val - score.start; score.start = score.val; continue; }
				/* It counts the rounds, for the case that nothing comes. Then the count is what differs, and a round with a
				 * count far ahead has to end the same way: so do all between */
				if (rounds > 2 || trial.often || score.at || trial.counts || pushes || lents || divides || dream->regs.SR.all != was.regs.SR.all || dream->regs.GBR != was.regs.GBR
				    || dream->regs.MACH != was.regs.MACH || dream->regs.MACL != was.regs.MACL) break;
				for (int i = 0; i < 16; i++) if (dream->regs.R[i] != was.regs.R[i]) {
					if (trial.counts == 2) { trial.counts = 3; break; }
					trial.reg[trial.counts] = i; trial.by[trial.counts++] = dream->regs.R[i] - was.regs.R[i];
				}
				trial.round = dream->cycles - from;
				if (trial.counts > 2 || trial.round < 1) break;
				for (int i = 0; i < trial.counts; i++) { if (trial.by[i] > 4 || trial.by[i] < -4) spoiled = 1; dream->regs.R[trial.reg[i]] += trial.by[i] * AHEAD; }
				was.regs = dream->regs;
				for (int i = 0; i < trial.counts; i++) was.regs.R[trial.reg[i]] += trial.by[i];
				trial.left = AHEAD; continue;
			}
			if (trial.counts && (rounds != 2 || score.at)) break;
			if (score.at) {                    /* once more with a count far ahead: nobody else may look at it */
				const s32 by = score.val - score.start; const u32 took = dream->cycles - began;
				if (score.far && by != score.by) break;
				if (!score.far) {
					/* What is written once is no count but news for the other processor, and it has to get there (the films of
					 * Flash Sega Saturn stood still: the second one slept before it had said that it was done) */
					if (!by || (score.begun && score.first != by)) break;
					if (by > 4 || by < -4 || pushes || lents || divides) break;
					score.far = 1; score.by = by; score.val += by * AHEAD; score.start = score.val; began = dream->cycles; was.regs = dream->regs; continue;
				}
				if ((s32)took < 1) break;
				trial.score = score.at; trial.score_by = by; trial.round = took;
			}
		} else if (pc != trial.pc) break;
		if (spoiled || !stack_same() || !given_back() || (knocks && !trial.often)) break;
		memcpy(trial.regs, c->regs.R, sizeof trial.regs); trial.still = 0; trial.sr = c->regs.SR.all; trial.gbr = c->regs.GBR; trial.mach = c->regs.MACH; trial.macl = c->regs.MACL;
		trial.cost = n; nap[c == SSH2] = trial; jit_stats.naps++;
		return;
	}
	steps = *f + 1 + steps / 32; *f = steps < 255 ? steps : 255;      /* what took long is not tried again soon */
}
static inline void consider(SH2_struct *c) {        /* 20000 times a second, and nearly always there is nothing to do */
	static u32 turn; u8 *f = failure(c, c->regs.PC);
	if (!f[1]) { f[1] = 1; return; }           /* a loop comes by again, most other places do not */
	if (*f >= 3) { const u32 t = ++turn; if (t & 7 || (t & (*f > 8 ? 255 : 63) && (peek(c->regs.PC) & 0xF0FF) != 0x401B)) return; }
	look_closer(c, f);
}
static int asleep(SH2_struct *c, u32 cycles) {
	Nap *k = nap + (c == SSH2);
	if (!k->pc) return 0;
	/* An interrupt came: when the program is back where it slept, and as it was, it sleeps on */
	if (!k->counts && !k->still) {
		if (k->pc != c->regs.PC || k->sr != c->regs.SR.all || k->gbr != c->regs.GBR || k->mach != c->regs.MACH || k->macl != c->regs.MACL) return 0;
		for (int i = 0; i < 16; i++) if (k->regs[i] != c->regs.R[i]) return 0;
		k->still = 1;                             /* until the processor does something */
	}
	if (k->pc == c->regs.PC && k->sp == c->regs.R[15] && k->pr == c->regs.PR) {
		int i = 0;
		for (; i < k->n; i++) {
			const void *p = k->w[i].ram; const int size = k->w[i].size;
			if (!p) awake = c;
			if ((p ? size == 1 ? *(u8 *)p : size == 2 ? *(u16 *)p : T2ReadLong((u8 *)p, 0) : real(k->w[i].at, size)) != k->w[i].val) break;
		}
		if (i == k->n && k->often) {          /* to the next knock, and then it is the turn of the other one, as it would be */
			s32 left = cycles - c->cycles; k->slept++;
			while (left > 0) {
				const s32 need = k->round - k->rest;
				if (left < need) { k->rest += left; break; }
				left -= need; c->cycles += need; k->rest = 0; c->regs.R[k->reg[0]] += k->step; k->regs[k->reg[0]] += k->step;
				if (k->tell) { jit_c_ww(c, k->tell, k->told); break; }
			}
			return 1;
		} else if (i == k->n && k->counts) {
			const int rounds = (s32)(cycles - c->cycles) / k->round;
			if (rounds > 0 && k->left > rounds) { k->left -= rounds; for (int r = 0; r < k->counts; r++) c->regs.R[k->reg[r]] += k->by[r] * rounds; k->slept++; return 1; }
			if (rounds <= 0) return 1;
		} else if (i == k->n) {
			if (k->score && (s32)(cycles - c->cycles) > 0) { k->rest += cycles - c->cycles; const u32 n = k->rest / k->round; k->rest -= n * k->round; if (n) jit_c_wl(c, k->score, jit_c_rl(c, k->score) + n * k->score_by); }
			k->slept++; return 1;
		}
	}
	{ u8 *f = failure(c, k->pc); const int quick = k->cost <= 24; if (k->slept > (quick ? 1 : 6)) *f = 0; else if (*f < 199 && (k->slept < (quick ? 1 : 3) || k->cost > 80)) ++*f; }      /* a short round is quickly looked at: that pays for a short sleep, too */
	k->pc = 0;
	return 0;
}
FASTCALL void jit_exec(SH2_struct *c, u32 cycles) {
	Exit *link = NULL; Nap *const mine = nap + (c == SSH2); int first = 1;
	if (c->NumberOfInterrupts) interrupts(c);
	if (mine->pc && asleep(c, cycles)) { sleeps: if ((s32)c->cycles < (s32)cycles) c->cycles = cycles; return; }
	c->jit[0] = -1; mine->still = 0;
	while ((s32)c->cycles < (s32)cycles) {
		const u32 pc = c->regs.PC;
		const int h = pc >> 1 & ((1 << J_HASH) - 1); void *code;
		/* As a jump to an address known only now does it. Only to begin with: a guarded block that fits in none of its
		 * variants comes back to the same address, for block_at to make another */
		if (first && jit_hash[h].pc == pc) { first = 0; code = jit_hash[h].code; goto known_code; }
		first = 0;
		if (!host_page(pc)) { if (pc != 0x480 || !yabsys.emulatebios || !BiosHandleFunc(c)) step(c); interrupts(c); link = NULL; if (nap[c == SSH2].pc == c->regs.PC && asleep(c, cycles)) goto sleeps; continue; }
		const int flushes = jit_stats.flushes;
		Block *k = block_at(c, pc);
		if (!k) { step(c); continue; }
		if (link && flushes == jit_stats.flushes) link_exit(link, k);
		link = NULL; code = ENTRY(k);
	known_code:
		c->regs.jT = c->regs.SR.part.T;
		c->cycles = cycles - jit_enter((u8 *)&c->regs + J_REGS, cycles - c->cycles, code, HighWram);
		c->regs.SR.part.T = c->regs.jT;
		switch (c->jit[0]) {
		case LEAVE_INTERP: {
			u32 s = c->regs.SR.all;
			if ((peek(c->regs.PC) & 0xF0FF) == 0x401B && !nap[c == SSH2].pc) {      /* a lock: it may wait until the other processor has done something */
				consider(c); if (nap[c == SSH2].pc && asleep(c, cycles)) goto sleeps;
			}
			step(c);
			if ((s ^ c->regs.SR.all) & 0xF2) {
				interrupts(c);
			}
			if (nap[c == SSH2].pc == c->regs.PC && asleep(c, cycles)) goto sleeps;
			break;
		}
		case LEAVE_DEOPT: io_site[c->regs.PC >> 1 & 4095] = 1; kill_block((Block *)c->jit[1]); jit_stats.deopts++; break;
		case LEAVE_LINK: link = (Exit *)c->jit[1]; break;
		}
	}
	if (c->jit[0] == LEAVE_TIME) consider(c);
}
static void notify(u32 a, u32 size) { if (size) written(a, size); }
static void video_pages(void) {                /* writes to video memory stay in assembly too: see VIDEO there */
	jit_line[0] = 0x7FFFFFE0; jit_line[2] = 0;
	static u16 none[128]; static struct { u8 *memory; u16 *now, *last, *times; int bits; u16 *pages; } video[2];
	video[0] = (__typeof__(*video)){ Vdp1Ram, &video_now, &vdp1_last, vdp1_time, -7, none };
	video[1] = (__typeof__(*video)){ Vdp2Ram, &video_now, &vdp2_last, vdp2_time, -5, vdp2_page };
	if (Vdp1Ram && Vdp2Ram) for (int k = 0; k < 0x400; k += 0x200) { jit_pages[k | 0x5C].marks = (u8 *)&video[0]; jit_pages[k | 0x5E].marks = (u8 *)&video[1]; }
}
static void reset(SH2_struct *c) { video_pages(); nap[0].pc = nap[1].pc = 0; SH2InterpreterReset(c); if (blocks) { memset(io_site, 0, sizeof io_site); if (nblocks) bury_wanted = 1; else flush_wanted = 1; } }

SH2Interface_struct SH2Jit = {
	2, "SH-4", init, SH2InterpreterDeInit, reset, jit_exec,
	SH2InterpreterGetRegisters, SH2InterpreterGetGPR, SH2InterpreterGetSR, SH2InterpreterGetGBR, SH2InterpreterGetVBR,
	SH2InterpreterGetMACH, SH2InterpreterGetMACL, SH2InterpreterGetPR, SH2InterpreterGetPC,
	SH2InterpreterSetRegisters, SH2InterpreterSetGPR, SH2InterpreterSetSR, SH2InterpreterSetGBR, SH2InterpreterSetVBR,
	SH2InterpreterSetMACH, SH2InterpreterSetMACL, SH2InterpreterSetPR, SH2InterpreterSetPC,
	SH2InterpreterSendInterrupt, SH2InterpreterGetInterrupts, SH2InterpreterSetInterrupts, notify
};
