/* Translates programs of the PS2 into code of the SH-4.
 *
 * Memory: the MMU puts the memory of the PS2 at its own addresses. An access costs what it costs, nothing is checked. Device
 * registers are not mapped: they raise an exception, jit_fault() does the access in C, and the block is translated again with a
 * call in this place.
 *
 * Registers of the PS2 have 128 bits. The upper 64 are in memory (cpu.up). Of the lower ones most programs use 32: in narrow mode
 * bits 32 to 63 are known to be copies of the sign and are not kept. Instructions with 64 bits work; when a block leaves a register
 * behind that really has 64, the machine goes over to wide mode, where other translations keep these halves, until they are no
 * longer needed.
 *
 * A block follows the program over jumps that are not taken and over fixed ones. The registers it uses most have a place in r4-r11
 * and fr4-fr15 for the whole block; loops within a block stay in registers.
 *
 * Code is only void when the program says so (FlushCache). (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>
#include "ps2.h"
#include "jit.h"
void jit_enter(const void *code);
extern u8 jit_leave[], jit_in_c[], jit_again[], jit_unlinked[], jit_jump[], jit_call[], jit_back[], jit_widen_at[];
void jit_flush_icache(void *at, u32 n); void *jit_code_space(u32 n);       /* by the platform */
#define OFF(f) ((int)offsetof(Cpu, f) - 128)
_Static_assert(OFF(hi) == C_HI && OFF(mlo) == C_MLO && OFF(mhi) == C_MHI && OFF(pc) == C_PC && OFF(left) == C_LEFT && OFF(acc) == C_ACC && OFF(cc) == C_CC && OFF(hold) == C_HOLD && OFF(up) == C_UP, "jit.h");

typedef struct { u32 pc; const void *code; } Place;
static Place tables[2][1 << J_HASH] __attribute__((aligned(32))); Place *jit_table = tables[0]; u32 jit_gbr;
#ifndef CODE_SIZE
#define CODE_SIZE (1536 << 10)
#endif
#define BLOCKS 8192
#define MOST 64                                     /* instructions in a block */
#define PARTS 8                                     /* pieces of the program in it */
typedef struct { u32 pc; u16 *code; u32 sum; u16 next; u8 mode, parts; u16 way, born; struct { u32 at : 25, n : 7; } part[PARTS]; } Block;
static Block *blocks; static int nblocks; static u16 heads[2048]; static u16 *code_base, *code_end, *o; static int full;
#define PLACE(pc) (((pc) >= IOP_AT ? (pc) - IOP_AT + RAM_SIZE * 2 : (pc)) >> 2)     /* in 25 bits, with the memory of the second processor behind the other */
#define PLACED(p) ((p) >= RAM_SIZE / 2 ? ((p) << 2) - RAM_SIZE * 2 + IOP_AT : (p) << 2)
#define HEAD(pc, m) (((pc) >> 2 ^ (pc) >> 13 ^ (m) << 10) & 2047)
static u8 slow_at[65536];                           /* by address of the instruction: this access was none to memory */
static u16 slow_count;                              /* a block that was born at another count may be older than what is known of its accesses */
#define SLOW(pc) slow_at[(pc) >> 5 & 65535]
struct { u32 blocks, bytes, flushes, faults, wide, interp, again, native; } jit_stats; int jit_plain;      /* jit_plain: without native.c */
static jmp_buf too_long;

/* ---- what is known while a block is translated */
typedef struct {
	u32 in, dirty;                                  /* registers of the PS2: their host register has the value; memory does not */
	u32 konst;                                      /* the value is known, and may not be anywhere yet */
	u32 wide;                                       /* bits 32 to 63 are in memory and may differ from the sign */
	u32 fin, fdirty; u8 acc;                        /* fr3 has the accumulator: 1; memory has not: 2 */
	u8 mac;                                         /* MACL and MACH have LO and HI, and memory has not */
	u8 signs;                                       /* LO and HI in memory have 32 bits each */
	s16 cycles; u32 val[32];
} State;
static State q; static s8 host[32], fhost[32]; static int wide_mode; static u32 loop_pc; static u16 *loop_at;
static int t_reg, t_cc;                             /* T has the value of this register (-1); of the condition of the FPU: 1, 2: the opposite */
static int base_reg; static s32 base_k;             /* r3 is the value of register + base_k; 0: just this address; -1 */
typedef struct { u32 op, pc; u8 k, flags; u32 r, w, fr, fw; } Ins; static Ins ins[MOST + 4]; static int nins; static u32 fall_pc; static int fall_kind;
enum { K_PLAIN, K_IF, K_JUMP, K_REG, K_END }; enum { I_ALL = 1, I_MEM = 2, I_LOHI = 4, I_LOW = 8, I_TIME = 16 };     /* I_ALL: looks at 64 bits; I_LOW: gives 32 */
#define BIT(r) (1u << (r))
#define E(x) (*o++ = (u16)(x))
#define T_() (t_reg = -1, t_cc = 0)
#include "sh4.h"

/* ---- constants and exits behind the code, in islands */
typedef struct { u16 *at; State s; u32 pc; u8 kind; int slot; } Out; enum { X_JUMP, X_TIME, X_ENTRY }; static u16 *way_out;
static Out outs[24]; static int nouts; static struct { u16 *at; u32 v; } lit[128]; static int nlit;
#define EACH(i, m) for (u32 t_ = (m), i = 0; t_; t_ >>= 1, i++) if (t_ & 1)
static void align4(void) { if ((uintptr_t)o & 2) NOP(); }
static void word(u32 v) { o[0] = (u16)v; o[1] = (u16)(v >> 16); o += 2; }
static void constant(u32 v, int n) {
	if ((s32)v >= -128 && (s32)v < 128) { MOVI(v, n); return; }
	lit[nlit].at = o; lit[nlit++].v = v; E(0xD000 | n << 8);
}
static void flush_lits(void) {
	u32 *place[128]; align4();
	for (int i = 0; i < nlit; i++) {
		int k = 0; while (k < i && lit[k].v != lit[i].v) k++; if (k < i) place[i] = place[k]; else { place[i] = (u32 *)o; word(lit[i].v); }
		const u32 d = ((uintptr_t)place[i] - (((uintptr_t)lit[i].at + 4) & ~3u)) >> 2; if (d > 255) longjmp(too_long, 2); *lit[i].at |= d;
	}
	nlit = 0;
}

/* ---- registers */
static void lo_load(int r, int n) { if (r < 16) LDL(r * 4, 14, n); else LDL(r * 4 - 64, 13, n); }
static void lo_store(int m, int r) { if (r < 16) STL(m, r * 4, 14); else STL(m, r * 4 - 64, 13); }
static void changed(int r) { if (t_reg == r) t_reg = -1; if (base_reg == r) base_reg = -1; }
static int use(int r, int tmp) {                    /* the host register with bits 0 to 31; tmp if it has no place */
	int h = host[r];
	if (h >= 0) { if (!(q.in & BIT(r))) { if (q.konst & BIT(r)) constant(q.val[r], h); else lo_load(r, h); q.in |= BIT(r); } return h; }
	if (!r) { MOVI(0, tmp); return tmp; }
	if (q.konst & BIT(r)) constant(q.val[r], tmp); else lo_load(r, tmp);
	return tmp;
}
static void use_in(int r, int n) { if (host[r] >= 0 && q.in & BIT(r)) { if (host[r] != n) MOV(host[r], n); } else if (!r) MOVI(0, n); else if (q.konst & BIT(r)) constant(q.val[r], n); else lo_load(r, n); }
static int def(int r, int tmp) { return host[r] >= 0 ? host[r] : tmp; }
static void done(int r, int h) {                    /* h has the new value of r, 32 bits with a sign */
	changed(r); q.konst &= ~BIT(r); q.wide &= ~BIT(r);
	if (host[r] >= 0) { if (h != host[r]) MOV(h, host[r]); q.in |= BIT(r); q.dirty |= BIT(r); } else lo_store(h, r);
}
static void set_const(int r, u32 v) { if (!r) return; changed(r); q.val[r] = v; q.konst |= BIT(r); q.dirty |= BIT(r); q.in &= ~BIT(r); q.wide &= ~BIT(r); }
static int is_const(int r) { return !r || q.konst & ~q.wide & BIT(r); }
static u32 value(int r) { return r ? q.val[r] : 0; }
static int narrow(int r) { return !(q.wide & BIT(r)); }
static void hi_to(int r, int n) {                   /* bits 32 to 63 to r0, r1 or r2; uses r0 and T */
	if (!r) { MOVI(0, n); return; }
	if (!narrow(r)) { GLD(C_HI + r * 4); if (n) MOV(0, n); return; }
	if (q.konst & BIT(r)) { MOVI((s32)q.val[r] < 0 ? -1 : 0, n); return; }
	use_in(r, n); SHLL(n); SUBC(n, n);
}
static void hi_done(int r) { GST(C_HI + r * 4); q.wide |= BIT(r); }       /* from r0, after done() */
static void hi_sign(u32 m) { EACH(r, m & ~1u) if (narrow(r)) { hi_to(r, 0); GST(C_HI + r * 4); } }       /* the sign to memory, which does not change what is known */
static void write_back(u32 set) {
	EACH(r, q.dirty & set & ~1u) { if (q.in & BIT(r)) lo_store(host[r], r); else if (q.konst & BIT(r)) { constant(q.val[r], 2); lo_store(2, r); } }
	q.dirty &= ~set;
}
static void mac_store(void) {
	if (!q.mac) return;
	STS_MACL(0); GST(C_MLO); SHLL(0); SUBC(0, 0); GST(C_MLO + 4); STS_MACH(0); GST(C_MHI); SHLL(0); SUBC(0, 0); GST(C_MHI + 4); q.mac = 0; q.signs = 1;
}
static void f_load(int r, int n) { MOVI(C_F + r * 4, 0); E(0xF006 | n << 8 | 14 << 4); }
static void f_store(int m, int r) { MOVI(C_F + r * 4, 0); E(0xF007 | 14 << 8 | m << 4); }
static int fuse(int r, int tmp) { int h = fhost[r]; if (h < 0) { f_load(r, tmp); return tmp; } if (!(q.fin & BIT(r))) { f_load(r, h); q.fin |= BIT(r); } return h; }
static int fdef(int r, int tmp) { return fhost[r] >= 0 ? fhost[r] : tmp; }
static void fdone(int r, int h) { if (fhost[r] >= 0) { if (h != fhost[r]) FMOV(h, fhost[r]); q.fin |= BIT(r); q.fdirty |= BIT(r); } else f_store(h, r); }
static void f_back(u32 set) { EACH(r, q.fdirty & set) f_store(fhost[r], r); q.fdirty &= ~set; }
static void acc_in(void) { if (!q.acc) { GLD(C_ACC); LDS_FPUL(0); FSTS(3); q.acc = 1; } }
static void acc_back(void) { if (q.acc & 2) { FLDS(3); STS_FPUL(0); GST(C_ACC); q.acc = 1; } }
static void cycles_off(void) { int c = q.cycles; while (c > 0) { int k = c > 120 ? 120 : c; ADDI(-k, 12); c -= k; } q.cycles = 0; }

/* a function in C. What is in registers that it may change goes to memory before */
static u32 low_regs, low_fregs;
static void before_call(void) { write_back(low_regs); f_back(low_fregs); acc_back(); mac_store(); }
static void after_call(void) { q.in &= ~low_regs; q.fin &= ~low_fregs; q.acc = 0; base_reg = -1; T_(); }
static void call_c(void *f) { constant((u32)(uintptr_t)f, 2); constant((u32)(uintptr_t)jit_call, 0); E(0x400B); NOP(); }
static void by_c(const Ins *i, void *f) {
	u32 w = i->w & ~1u;
	before_call(); write_back(i->r); f_back(i->fr); if (i->flags & I_ALL) hi_sign(i->r); if (i->flags & I_TIME) cycles_off();
	constant(i->op, 4); call_c(f); after_call();
	EACH(r, w) changed(r);
	q.in &= ~w; q.dirty &= ~w; q.konst &= ~w; if (i->flags & I_LOW) q.wide &= ~w; else q.wide |= w;
	q.fin &= ~i->fw; q.fdirty &= ~i->fw; if (i->flags & I_LOHI) q.signs = i->op >> 26 == 0 && (i->op & 62) == 26;
}

/* ---- leaving: everything goes to memory. dead: registers whose upper halves nobody looks at any more */
#define DEAD_CALL 0x0300C00Cu                       /* v0 v1 t6 t7 t8 t9: a function does not expect anything there */
#define DEAD_RETURN 0x0300FFF2u                     /* at, a0-a3, t0-t9 */
static void jump_code(u32 pc) {                     /* a jump that can be joined */
	int c = q.cycles; if (c > 120) { cycles_off(); c = 0; }
	if ((uintptr_t)o & 2) NOP();
	E(0xD001); E(0x402B); E(c ? 0x7C00 | (-c & 255) : 9); NOP(); q.cycles = 0;       /* mov.l site,r0; jmp @r0 */
	u32 *site = (u32 *)o; o += 4; site[0] = (u32)(uintptr_t)o; site[1] = pc;
	E(0xD002); E(0xD201); E(0x422B); NOP(); word((u32)(uintptr_t)jit_unlinked); word((u32)(uintptr_t)site);      /* not joined: r0 = site */
}
/* pc -1: the address is in C_PC, which nobody else uses within a block */
int jit_exact;                                      /* for random programs: they do not care about the rules of compilers */
static u32 odd;                                     /* but these are used otherwise: see expects() */
static void settle(u32 pc, u32 dead) {
	if (jit_exact) dead = 0; dead &= ~odd;
	write_back(~0u); f_back(~0u); acc_back(); mac_store(); base_reg = -1;
	if (wide_mode) { hi_sign(~q.wide); return; }
	const u32 m = q.wide & ~dead & ~1u; if (!m) return;
	int first = 1; MOVI(0, 1);
	EACH(r, m) {                                    /* bits 32 to 63 and the sign bit make 0 */
		int h = host[r] >= 0 && q.in & BIT(r) ? host[r] : 2; if (h == 2) lo_load(r, 2);
		CMPGT(h, 1); GLD(C_HI + r * 4); ADDC(1, 0); if (first) MOV(0, 3); else OR(0, 3); first = 0;
	}
	TST(3, 3); u16 *b = o; E(0x8900); int c = q.cycles; cycles_off(); q.cycles = c;
	constant(~q.wide & ~1u, 4); if (pc == ~0u) GLD(C_PC); else constant(pc, 0); constant((u32)(uintptr_t)jit_widen_at, 1); E(0x412B); NOP();
	*b |= (o - b) - 2;
}
static void leave(u32 pc, u32 dead) { settle(pc, dead); jump_code(pc); }
/* a jump to r0, for returns and the like. The place behind the code remembers where the last one went: where the translated code is,
 * for which address, what to do if it is another one, and how often that has happened */
static void near(const u32 *from, int n) { const u32 d = (u32)((uintptr_t)from - (((uintptr_t)o + 4) & ~(uintptr_t)3)) >> 2; E(0xD000 | n << 8 | d); }
static void jump_back_code(void) {
	u32 *site = (u32 *)(((uintptr_t)(o + 10) + 2) & ~(uintptr_t)3);
	near(site + 1, 2); near(site, 1); E(0x3200); E(0x8B01); E(0x412B); NOP(); near(site + 2, 2); near(site + 4, 1); E(0x422B); NOP(); align4(); T_();
	word(0); word(1); word((u32)(uintptr_t)jit_back); word(0); word((u32)(uintptr_t)site);
}
static void out(int want, u32 pc, int kind, int slot) {
	if (nouts == 24) longjmp(too_long, 1); Out *x = &outs[nouts++]; x->at = o; x->s = q; x->pc = pc; x->kind = kind; x->slot = slot; E(want ? 0x8900 : 0x8B00);
}
static void translate(int i);
static void island(void) {
	State keep = q; int t = t_reg, c = t_cc, b = base_reg; s32 k = base_k;
	for (int i = 0; i < nouts; i++) {
		Out *x = &outs[i]; int d = (int)(o - x->at) - 2; if (d > 127) longjmp(too_long, 1); *x->at |= d; q = x->s; T_(); base_reg = -1;
		if (x->slot >= 0) { translate(x->slot); q.cycles++; }
		if (x->kind == X_JUMP) leave(x->pc, 0);
		else if (x->kind == X_TIME) { settle(x->pc, 0); cycles_off(); constant(x->pc, 0); constant((u32)(uintptr_t)jit_leave, 1); E(0x412B); NOP(); }
		else { align4(); E(0xD001); E(0xD102); E(0x412B); NOP(); word(x->pc); way_out = o; word((u32)(uintptr_t)jit_leave); }      /* forward() may put another block here */
		align4(); if (nlit > 60) flush_lits();
	}
	nouts = 0; if (nlit) flush_lits(); q = keep; t_reg = t; t_cc = c; base_reg = b; base_k = k;
}
static int out_size(void) { int n = 0; for (int i = 0; i < nouts; i++) n += 24 + __builtin_popcount(outs[i].s.dirty) * 2 + __builtin_popcount(outs[i].s.fdirty) * 2 + (outs[i].s.mac ? 10 : 0) + (outs[i].slot >= 0 ? 30 : 0) + (wide_mode ? __builtin_popcount(~outs[i].s.wide) * 4 : __builtin_popcount(outs[i].s.wide) * 7 + 12); return n; }
/* there must be room for n more half words before constants and exits are too far away */
static void room(int n) {
	int far = nlit ? (int)(o - lit[0].at) + nlit * 2 + n + out_size() > 480 || nlit > 90 : 0;
	if (nouts) { int s = 0, all = nouts; nouts--; s = out_size(); nouts = all; if ((int)(o - outs[0].at) + n + s > 110) far = 1; }
	if (!far) return;
	u16 *b = o; E(0xA000); NOP(); align4(); island(); *b |= (int)(o - b) - 2;
}

/* ---- what an instruction reads and writes */
#define RS (op >> 21 & 31)
#define RT (op >> 16 & 31)
#define RD (op >> 11 & 31)
#define SA (op >> 6 & 31)
#define IMM ((s32)(s16)op)
static void look(Ins *i) {
	u32 op = i->op; int c = op >> 26, f = op & 63; i->k = K_PLAIN; i->flags = 0; i->r = i->w = i->fr = i->fw = 0;
	switch (c) {
	case 0:
		i->r = BIT(RS) | BIT(RT); i->w = BIT(RD);
		if (f == 8 || f == 9) { i->k = K_REG; i->r = BIT(RS); i->w = f == 9 ? BIT(RD) : 0; }
		else if (f == 12) i->k = K_END;
		else if (f == 13) i->r = i->w = 0;
		else if (f < 4) { i->r = BIT(RT); i->flags = I_LOW; }
		else if (f == 10 || f == 11) { i->r |= BIT(RD); i->flags = I_ALL; }
		else if (f == 15 || (f >= 48 && f < 55)) i->r = i->w = 0;
		else if (f == 16 || f == 18) i->r = 0;
		else if (f == 17 || f == 19) { i->w = 0; i->r = BIT(RS); i->flags = I_ALL | I_LOHI; }
		else if (f == 24 || f == 25) i->flags = I_LOW | I_LOHI;
		else if (f == 26 || f == 27) { i->w = 0; i->flags = I_LOHI; }
		else if (f == 40) i->r = 0, i->flags = I_LOW; else if (f == 41) { i->w = 0; i->r = BIT(RS); }
		else if (f == 20 || f == 22 || f == 23 || (f >= 36 && f < 48) || f >= 56) i->flags = I_ALL | (f == 42 || f == 43 ? I_LOW : 0);
		else i->flags = I_LOW;
		break;
	case 1: i->r = BIT(RS); if (RT == 24 || RT == 25) break; if (RT < 20 && !(RT & 12)) { i->k = K_IF; if (RT & 16) i->w = BIT(31); } else i->k = K_END; break;
	case 2: i->k = K_JUMP; break; case 3: i->k = K_JUMP; i->w = BIT(31); break;
	case 4: case 5: case 20: case 21: i->k = K_IF; i->r = BIT(RS) | BIT(RT); break;
	case 6: case 7: case 22: case 23: i->k = K_IF; i->r = BIT(RS); break;
	case 8 ... 14: i->r = BIT(RS); i->w = BIT(RT); i->flags = c < 12 ? I_LOW : 0; if (c != 8 && c != 9) i->flags |= I_ALL; break;
	case 15: i->w = BIT(RT); i->flags = I_LOW; break;
	case 16: if (RS == 0) { i->w = BIT(RT); i->flags = I_LOW | I_TIME; } else if (RS == 4) { i->r = BIT(RT); } else i->k = RS == 16 && (f == 56 || f == 57) ? K_PLAIN : K_END; break;
	case 17:
		if (RS == 8) { i->k = K_IF; break; }
		if (RS == 0 || RS == 2) { i->w = BIT(RT); i->flags = I_LOW; if (!RS) i->fr = BIT(RD); break; }
		if (RS == 4 || RS == 6) { i->r = BIT(RT); if (RS == 4) i->fw = BIT(RD); break; }
		i->fr = BIT(RD); if (RS == 20) { i->fw = BIT(SA); break; }
		if (!((f >= 5 && f < 8) || f == 36)) i->fr |= BIT(RT);
		if (!(f >= 24 && f < 28) && f != 30 && f != 31 && f < 48) i->fw = BIT(SA);
		break;
	case 18: if (RS == 8) { i->k = K_END; break; } if (RS == 1 || RS == 2) { i->w = BIT(RT); i->flags = RS == 2 ? I_LOW : 0; } else if (RS == 5 || RS == 6) { i->r = BIT(RT); i->flags = I_ALL; } break;
	case 24: case 25: i->r = BIT(RS); i->w = BIT(RT); i->flags = I_ALL; break;
	case 26: case 27: i->r = BIT(RS) | BIT(RT); i->w = BIT(RT); i->flags = I_ALL | I_MEM; break;
	case 28:
		i->r = BIT(RS) | BIT(RT); i->w = BIT(RD); i->flags = I_ALL | I_LOHI;
		if (f == 8 || f == 40) i->flags = I_ALL; else if (f == 4) { i->r = BIT(RS); i->flags = I_ALL; } else if (f >= 52) { i->r = BIT(RT); i->flags = I_ALL; }
		else if (f == 16 || f == 18 || f == 48) { i->r = 0; i->flags = 0; } else if (f == 17 || f == 19 || f == 49) { i->r = BIT(RS); i->w = 0; } else if (f == 26 || f == 27) { i->w = 0; i->flags = I_LOHI; }
		else if (f < 2 || f == 24 || f == 25 || f == 32 || f == 33) i->flags = I_LOHI | I_LOW;
		if (f == 9) { if (SA == 8 || SA == 9) { i->r = 0; i->flags = 0; } else if (SA == 13 || SA == 29) i->w = 0; else if (SA == 14 || SA == 18 || SA == 19 || SA == 26 || SA == 27 || SA == 30 || SA == 31 || SA == 2 || SA == 3 || SA == 10) i->flags = I_ALL; }
		if (f == 41) { if (SA == 8 || SA == 9 || SA == 13) i->w = 0; else if (SA != 0 && SA != 12) i->flags = I_ALL; }
		break;
	case 34: case 38: i->r = BIT(RS) | BIT(RT); i->w = BIT(RT); i->flags = I_MEM | I_ALL | (c == 34 ? I_LOW : 0); break;
	case 30: case 32: case 33: case 35: case 36: case 37: case 39: case 55: i->r = BIT(RS); i->w = BIT(RT); i->flags = I_MEM | (c == 30 || c == 39 || c == 55 ? 0 : I_LOW); break;
	case 31: case 44: case 45: case 63: i->r = BIT(RS) | BIT(RT); i->flags = I_MEM | I_ALL; break;
	case 40: case 41: case 42: case 43: case 46: i->r = BIT(RS) | BIT(RT); i->flags = I_MEM; break;
	case 47: case 51: break;
	case 49: i->r = BIT(RS); i->fw = BIT(RT); i->flags = I_MEM; break; case 57: i->r = BIT(RS); i->fr = BIT(RT); i->flags = I_MEM; break;
	case 54: case 62: i->r = BIT(RS); i->flags = I_MEM; break;
	default: i->k = K_END;
	}
}
static const u32 *code_of(u32 pc) { return pc & 3 || pc < 0x1000 || (pc >= RAM_SIZE * 2 && pc - IOP_AT >= 0x200000) ? NULL : (const u32 *)at(pc); }

/* code that no compiler has made hands things over in registers that nobody should look at, and back in them */
static void expects(u32 pc) {
	u32 set = 0; const u32 may = DEAD_CALL & 0x0300C000;
	for (int k = 0; k < 20; k++, pc += 4) {
		Ins i; const u8 *p = at(pc); if (!p) return; i.op = *(const u32 *)p; look(&i); const int c = i.op >> 26;
		if (c != 31 && c != 63 && c != 43) odd |= i.r & ~set & may; set |= i.w; if (i.k == K_END || i.k == K_REG || i.k == K_JUMP) return;
	}
}
/* ---- memory */
static u32 watch_pc; static const u16 *watch;       /* jit_fault() looks for the instruction at this place */
static int soon_again(int i, int rs) { for (int n = i + 1; n < i + 3 && n < nins; n++) if (ins[n].flags & I_MEM && (ins[n].op >> 21 & 31) == (u32)rs) return 1; return 0; }
/* The second processor's programs also use addresses from 0x80000000 on, which are the same memory without the cache. Here those are the
 * hardware of the Dreamcast, and nothing fails when they are read: so the top bits have to go. The stack is never there */
static int far_too(int i, int rs) { return ins[i].pc - IOP_AT < 0x200000 && rs && rs != 29 && !is_const(rs); }
/* the address for 'span' bytes from rs + k on: a register, and what has to be added (0 to 60) */
static int address(int i, int rs, s32 k, int span, int any, int *d) {
	const int bare = far_too(i, rs); if (is_const(rs)) { k += value(rs); rs = 0; if ((u32)k >> 30 == 2) k &= 0x1FFFFFFF; }
	u32 more = (u32)(k - base_k); if (base_reg == rs && more <= (any ? 64u - span : 0) && !(more & 3)) { *d = more; return 3; }
	if (rs) {
		int h = host[rs]; if (h >= 0) { use(rs, h); if (!bare && k >= 0 && k <= (any ? 64 - span : 0) && !(any && k & 3)) { *d = k; return h; } }
		if (h < 0) { lo_load(rs, 3); if (!bare && k >= 0 && k <= (any ? 64 - span : 0) && !(any && k & 3)) { base_reg = rs; base_k = 0; *d = k; return 3; } h = 3; }
		if (k >= -128 && k < 128) { if (h != 3) MOV(h, 3); ADDI(k, 3); } else if (h == 3) { constant(k, 0); ADD(0, 3); } else { constant(k, 3); ADD(h, 3); }
		if (bare) { constant(0x1FFFFFFF, 0); AND(0, 3); }
	} else constant(k, 3);
	base_reg = rs; base_k = k; *d = 0; return 3;
}
static void access(int i, int size, int store, int fp, int n) {        /* one value. n: the host register */
	u32 op = ins[i].op; int rs = RS, d; s32 k = IMM, ready = is_const(rs) ? base_reg == 0 && (u32)(k + value(rs) - base_k) <= 60 : base_reg == rs && (u32)(k - base_k) <= 60;
	const int sz = size == 4 ? 2 : size == 2 ? 1 : 0;
	if (!is_const(rs) && !far_too(i, rs) && host[rs] >= 0 && k >= -128 && k < 128 && k && !ready && (size < 4 || fp || k < 0 || k > 60) && !(size == 4 && !fp && soon_again(i, rs))) {
		int h = use(rs, 3); MOVI(k, 0);               /* with r0 */
		if (fp) E(store ? 0xF007 | h << 8 | n << 4 : 0xF006 | n << 8 | h << 4); else E(store ? 0x0004 | sz | h << 8 | n << 4 : 0x000C | sz | n << 8 | h << 4);
		return;
	}
	int h = address(i, rs, k, 4, size == 4, &d);
	if (fp) { if (d) { MOVI(d, 0); E(store ? 0xF007 | h << 8 | n << 4 : 0xF006 | n << 8 | h << 4); } else E(store ? 0xF00A | h << 8 | n << 4 : 0xF008 | n << 8 | h << 4); }
	else if (size == 4) { if (store) STL(n, d, h); else LDL(d, h, n); } else E(store ? 0x2000 | sz | h << 8 | n << 4 : 0x6000 | sz | n << 8 | h << 4);
}
/* Two instructions that bring or take a value from anywhere: LWL and LWR, LDL and LDR, SWL and SWR, SDL and SDR. 0: it is no such pair */
static int anywhere(int i) {
	const u32 op = ins[i].op, two = i + 1 < nins && !((ins[i].flags | ins[i + 1].flags) & 64) ? ins[i + 1].op : 0, pc = ins[i].pc; const int c = op >> 26, c2 = two >> 26, rs = RS, rt = RT;
	const int wide = c == 26 || c == 27 || c == 44 || c == 45, store = c >= 42, span = wide ? 8 : 4, left = c == 34 || c == 26 || c == 42 || c == 44;
	static const u8 mate[47] = { [34] = 38, [38] = 34, [26] = 27, [27] = 26, [42] = 46, [46] = 42, [44] = 45, [45] = 44 };
	if (!c2 || c2 != mate[c] || (two ^ op) & 0x03FF0000 || (!store && rs == rt) || ins[i + 1].pc != pc + 4 || SLOW(pc + 4) >> ((pc + 4) >> 2 & 7) & 1) return 0;
	const s32 a = left ? (s32)(s16)two : IMM, b = left ? IMM : (s32)(s16)two; if (b - a != span - 1) return 0;
	int d, h = 2; ins[i + 1].flags |= 128; if (!store && !rt) return 1;
	if (store) { if (wide) hi_to(rt, 1); h = use(rt, 2); }
	const int p = address(i, rs, a, span, 0, &d); if (p != 3) MOV(p, 3); base_reg = -1; MOV(3, 0); T_(); E(0xC803); u16 *odd_ = o; E(0x8B00);      /* tst #3,r0; bf */
	if (store) {
		STL(h, 0, 3); if (wide) STL(1, 4, 3); u16 *over = o; E(0xA000); NOP(); *odd_ |= (o - odd_) - 2;
		for (int w = 0; w <= wide; w++) { MOV(w ? 1 : h, 0); for (int k = 0; k < 4; k++) { E(0x8000 | 3 << 4 | (w * 4 + k)); if (k < 3) E(0x4019); } }
		*over |= (o - over) - 2; return 1;
	}
	LDL(0, 3, 1); if (wide) LDL(4, 3, 2); u16 *over = o; E(0xA000); NOP(); *odd_ |= (o - odd_) - 2;
	E(0xC903); SUB(0, 3); E(0x4008); ADD(0, 0); NEG(0, 0); LDL(0, 3, 1); SHLD(0, 1); LDL(4, 3, 2); ADDI(32, 0); SHLD(0, 2); OR(2, 1);      /* and #3,r0: words from even places, shifted together */
	if (wide) { LDL(4, 3, 2); ADDI(-32, 0); SHLD(0, 2); LDL(8, 3, 3); ADDI(32, 0); SHLD(0, 3); OR(3, 2); }
	*over |= (o - over) - 2; done(rt, 1); if (wide) { MOV(2, 0); hi_done(rt); } return 1;
}
static int inline_memory(int i) {
	u32 op = ins[i].op, pc = ins[i].pc; int c = op >> 26, rs = RS, rt = RT, d;
	if (SLOW(pc) >> (pc >> 2 & 7) & 1) return 0;
	if (is_const(rs)) { u32 a = value(rs) + IMM; if (!at(a) || a < 0x10000) return 0; }
	switch (c) {
	case 32: case 33: case 35: case 36: case 37: {
		int size = c == 35 ? 4 : c & 1 ? 2 : 1, h = def(rt, 2); if (!rt) return 1;
		access(i, size, 0, 0, h); if (c == 36) EXTUB(h, h); if (c == 37) EXTUW(h, h); done(rt, h); return 1; }
	case 40: case 41: case 43: { int h = use(rt, 2); access(i, c == 43 ? 4 : c == 41 ? 2 : 1, 1, 0, h); return 1; }
	case 49: { int h = fdef(rt, 0); if (h == 0) { access(i, 4, 0, 1, 1); f_store(1, rt); } else { access(i, 4, 0, 1, h); q.fin |= BIT(rt); q.fdirty |= BIT(rt); } return 1; }
	case 57: { int h = fuse(rt, 1); access(i, 4, 1, 1, h); return 1; }
	case 55: case 39: {
		int b; if (!rt) return 1; b = address(i, rs, IMM, c == 55 ? 8 : 4, 1, &d); if (c == 55) LDL(d + 4, b, 1); int h = def(rt, 2); LDL(d, b, h); done(rt, h); if (c == 55) MOV(1, 0); else MOVI(0, 0); hi_done(rt); return 1; }
	case 63: { int b = address(i, rs, IMM, 8, 1, &d), h = use(rt, 2); STL(h, d, b); hi_to(rt, 0); STL(0, d + 4, b); return 1; }
	case 30: case 31: case 54: case 62: {
		int b; if ((rs == 29 || is_const(rs)) && !((is_const(rs) ? value(rs) + IMM : (u32)IMM) & 15)) b = address(i, rs, IMM, 16, 1, &d);       /* the stack lies even */
		else { b = address(i, rs, IMM, 64, 1, &d); MOVI(-16, 0); if (b != 3) { MOV(b, 3); } AND(0, 3); b = 3; d = 0; base_reg = -1; }
		if (c == 30) { if (!rt) return 1; for (int k = 0; k < 2; k++) { LDL(d + 8 + k * 4, b, 0); GST(C_UP + rt * 8 + k * 4); } LDL(d + 4, b, 1); int h = def(rt, 2); LDL(d, b, h); done(rt, h); MOV(1, 0); hi_done(rt); return 1; }
		if (c == 31) { int h = use(rt, 2); STL(h, d, b); hi_to(rt, 0); STL(0, d + 4, b); for (int k = 0; k < 2; k++) { if (rt) GLD(C_UP + rt * 8 + k * 4); else MOVI(0, 0); STL(0, d + 8 + k * 4, b); } return 1; }
		if (c == 54 && !rt) return 1; constant((u32)(uintptr_t)vu[0].vf[rt], 1);
		for (int k = 0; k < 4; k++) if (c == 54) { LDL(d + k * 4, b, 0); STL(0, k * 4, 1); } else { LDL(k * 4, 1, 0); STL(0, d + k * 4, b); }
		return 1; }
	case 26: case 27: case 34: case 38: case 42: case 44: case 45: case 46: return anywhere(i);
	}
	return 0;
}

/* ---- the instructions */
static void shift(int from, int rd, int n, int kind) {      /* kind: 0 left, 2 right, 3 right with the sign */
	int h = def(rd, 2); if (from != h) MOV(from, h);
	if (!n) return;
	if (kind == 0 && n == 1) { ADD(h, h); return; }
	if (kind == 0 && (n == 2 || n == 8 || n == 16)) { E((n == 2 ? 0x4008 : n == 8 ? 0x4018 : 0x4028) | h << 8); return; }
	if (kind == 2 && (n == 2 || n == 8 || n == 16)) { E((n == 2 ? 0x4009 : n == 8 ? 0x4019 : 0x4029) | h << 8); return; }
	if (kind == 2 && n == 1) { SHLR(h); return; } if (kind == 3 && n == 1) { SHAR(h); return; }
	MOVI(kind ? -n : n, 0); if (kind == 3) SHAD(0, h); else SHLD(0, h);
}
static void logic(int f, int m, int n) { if (f == 36) AND(m, n); else if (f == 38) XOR(m, n); else OR(m, n); if (f == 39) NOT(n, n); }
static void copy64(int rs, int rd) { if (rd == rs) return; if (is_const(rs)) { set_const(rd, value(rs)); return; } int w = !narrow(rs), h = use(rs, 2); done(rd, h); if (w) { GLD(C_HI + rs * 4); hi_done(rd); } }
/* rs < rt (or rt = -1: < imm) with 64 bits: a subtraction of which only the borrow counts. With a sign the top bits are turned around before */
static void less64(int rs, int rt, s32 imm, int sign, int rd) {
	hi_to(rs, 0); if (sign) { MOVI(1, 1); T_(); E(0x4105); XOR(1, 0); } GST(C_HOLD);
	if (rt < 0) constant((u32)(imm >> 31) ^ (sign ? 0x80000000u : 0), 2); else { hi_to(rt, 2); if (sign) XOR(1, 2); }
	use_in(rs, 1); int t = 0; if (rt < 0) constant(imm, 0); else t = use(rt, 0);
	CLRT(); SUBC(t, 1); GLD(C_HOLD); SUBC(2, 0); int d = def(rd, 2); MOVT(d); done(rd, d); t_reg = rd;
}
static int special(int i) {
	u32 op = ins[i].op; int f = op & 63, rs = RS, rt = RT, rd = RD, sa = SA;
	switch (f) {
	case 0: case 2: case 3:
		if (!rd) return 1;
		if (is_const(rt)) { u32 v = value(rt); set_const(rd, f == 0 ? v << sa : f == 2 ? v >> sa : (u32)((s32)v >> sa)); return 1; }
		{ int h = use(rt, 2); shift(h, rd, sa, f); done(rd, def(rd, 2)); return 1; }
	case 4: case 6: case 7: {
		if (!rd) return 1; if (is_const(rs)) { int h = use(rt, 2); shift(h, rd, value(rs) & 31, f - 4); done(rd, def(rd, 2)); return 1; }
		use_in(rs, 0); MOVI(31, 1); AND(1, 0); if (f != 4) NEG(0, 0);
		use_in(rt, 2); if (f == 7) SHAD(0, 2); else SHLD(0, 2); done(rd, 2); return 1; }       /* a shift by -0 is one by 0 */
	case 10: case 11: {
		if (!rd || rs == rd) return 1;
		if (!narrow(rs) || !narrow(rt) || !narrow(rd)) {        /* the upper half goes the same way, in memory */
			const int d = host[rd], w = !narrow(rs) || !narrow(rd); if (d < 0) return 0; use(rd, d); if (host[rs] >= 0) use(rs, 1);
			if (w) { if (narrow(rd)) { hi_to(rd, 0); GST(C_HI + rd * 4); } hi_to(rs, 0); GST(C_HOLD); }
			if (narrow(rt)) { int t = use(rt, 1); TST(t, t); } else { GLD(C_HI + rt * 4); int t = use(rt, 1); OR(t, 0); TST(0, 0); }
			if (host[rs] < 0) { use_in(rs, 1); } u16 *over = o; E(f == 10 ? 0x8B00 : 0x8900); MOV(host[rs] >= 0 ? host[rs] : 1, d); if (w) { GLD(C_HOLD); GST(C_HI + rd * 4); } *over |= (o - over - 2) & 255;
			changed(rd); q.konst &= ~BIT(rd); q.in |= BIT(rd); q.dirty |= BIT(rd); if (w) q.wide |= BIT(rd); return 1;
		}
		int t = use(rt, 1), d = host[rd]; if (d >= 0) use(rd, d); else write_back(BIT(rd)); TST(t, t); int s = use(rs, 1); E(f == 10 ? 0x8B00 : 0x8900); changed(rd); q.konst &= ~BIT(rd);      /* over the next one */
		if (d >= 0) { MOV(s, d); q.dirty |= BIT(rd); } else lo_store(s, rd); return 1; }
	case 15: case 48 ... 54: return 1;
	case 16: case 18:
		if (!rd) return 1;
		if (q.mac) { int h = def(rd, 2); if (f == 18) STS_MACL(h); else STS_MACH(h); done(rd, h); return 1; }
		{ int k = f == 18 ? C_MLO : C_MHI; GLD(k); done(rd, 0); if (!q.signs) { GLD(k + 4); hi_done(rd); } return 1; }
	case 24: case 25: { int a = use(rs, 1), b = use(rt, 2); E((f == 24 ? 0x300D : 0x3005) | a << 8 | b << 4); q.mac = 1; if (rd) { int h = def(rd, 2); STS_MACL(h); done(rd, h); } return 1; }
	case 32: case 33: case 34: case 35: {
		if (!rd) return 1; int sub = f & 2;
		if (is_const(rs) && is_const(rt)) { set_const(rd, sub ? value(rs) - value(rt) : value(rs) + value(rt)); return 1; }
		if (!rt) { int h = use(rs, 2); done(rd, h); return 1; } if (!rs) { int h = use(rt, 2), d = def(rd, 2); if (sub) NEG(h, d); else d = h; done(rd, d); return 1; }
		int a = use(rs, 1), b = use(rt, 2), d = def(rd, 2);
		if (d == a) { if (sub) SUB(b, d); else ADD(b, d); } else if (d == b) { if (sub) { MOV(b, 0); MOV(a, d); SUB(0, d); } else ADD(a, d); } else { MOV(a, d); if (sub) SUB(b, d); else ADD(b, d); }
		done(rd, d); return 1; }
	case 36 ... 39: {
		if (!rd) return 1;
		if (is_const(rs) && is_const(rt)) { u32 a = value(rs), b = value(rt); set_const(rd, f == 36 ? a & b : f == 37 ? a | b : f == 38 ? a ^ b : ~(a | b)); return 1; }
		if ((f == 37 || f == 38) && (!rs || !rt)) { copy64(rs | rt, rd); return 1; }
		int w = !narrow(rs) || !narrow(rt); if (w) { hi_to(rs, 1); hi_to(rt, 2); logic(f, 2, 1); MOV(1, 0); GST(C_HOLD); }
		int a = use(rs, 1), b = use(rt, 2), d = def(rd, 2);
		if (d == a) logic(f, b, d); else if (d == b) logic(f, a, d); else { MOV(a, d); logic(f, b, d); }
		done(rd, d); if (w) { GLD(C_HOLD); hi_done(rd); } return 1; }
	case 42: case 43: {
		if (!rd) return 1; if (!narrow(rs) || !narrow(rt)) { less64(rs, rt, 0, f == 42, rd); return 1; }
		int a = use(rs, 1), b = use(rt, 2), d = def(rd, 2); if (f == 42) CMPGT(a, b); else CMPHI(a, b); MOVT(d); done(rd, d); t_reg = rd; return 1; }
	case 44 ... 47: {
		if (!rd) return 1; if (f < 46 && !rs) { copy64(rt, rd); return 1; } if (!rt) { copy64(rs, rd); return 1; }
		hi_to(rs, 0); GST(C_HOLD); hi_to(rt, 0); GST(C_HOLD + 4); use_in(rs, 1); use_in(rt, 2); CLRT(); if (f < 46) ADDC(2, 1); else SUBC(2, 1);
		GLD(C_HOLD + 4); MOV(0, 2); GLD(C_HOLD); if (f < 46) ADDC(2, 0); else SUBC(2, 0); done(rd, 1); hi_done(rd); return 1; }
	case 56: case 58: case 59: case 60: case 62: case 63: {
		if (!rd) return 1;
		if (f == 60) {
			u32 n = i + 1 < nins ? ins[i + 1].op : 0;           /* dsll32 a, b, 0; dsra32 c, a, n: the sign again. Both are done here, the second one once more */
			if (!(ins[i].flags & 64) && (n & 0xFFE0003E) == 0x0000003E && (n >> 16 & 31) == (u32)rd && (n >> 11 & 31) == (u32)rd && !sa) { int r = (n & 1) || (n >> 6 & 31); if (r) { int h = use(rt, 2); shift(h, rd, n >> 6 & 31, (n & 1) ? 3 : 2); done(rd, def(rd, 2)); ins[i + 1].flags |= 128; return 1; } }
			int h = use(rt, 2); if (sa) { shift(h, 0, sa, 0); h = 2; } MOV(h, 0); set_const(rd, 0); hi_done(rd); return 1;
		}
		if (f == 63) { if (narrow(rt)) { int h = use(rt, 2); shift(h, rd, 31, 3); } else { GLD(C_HI + rt * 4); int h = def(rd, 2); MOV(0, h); if (sa) { MOVI(-sa, 0); SHAD(0, h); } } done(rd, def(rd, 2)); return 1; }
		if (f == 62) { hi_to(rt, 2); if (sa) { MOVI(-sa, 0); SHLD(0, 2); } done(rd, 2); if (!sa) { MOVI(0, 0); hi_done(rd); } return 1; }
		if (f == 56) {
			hi_to(rt, 1); if (sa) { MOVI(sa, 0); SHLD(0, 1); use_in(rt, 2); MOVI(sa - 32, 0); SHLD(0, 2); OR(2, 1); } else return copy64(rt, rd), 1;
			int h = use(rt, 2); MOV(1, 0); GST(C_HOLD); shift(h, rd, sa, 0); done(rd, def(rd, 2)); GLD(C_HOLD); hi_done(rd); return 1; }
		if (!sa) { copy64(rt, rd); return 1; }
		hi_to(rt, 1); use_in(rt, 2); MOVI(-sa, 0); SHLD(0, 2); MOV(1, 0); GST(C_HOLD); MOVI(32 - sa, 0); SHLD(0, 1); OR(1, 2);
		GLD(C_HOLD); MOV(0, 1); MOVI(-sa, 0); if (f == 59) SHAD(0, 1); else SHLD(0, 1); done(rd, 2); MOV(1, 0); hi_done(rd); return 1; }
	}
	return 0;
}
static int multimedia(int i) {                      /* those with 128 bits that only move words */
	u32 op = ins[i].op; int f = op & 63, rs = RS, rt = RT, rd = RD, sa = SA;
	if (f == 24 || f == 25) {                         /* mult1. LO1 and HI1 only when the next one does not come before anybody could look */
		int seen = 1; if (!(ins[i].flags & 64)) for (int n = i + 1; n < nins && ins[n].k == K_PLAIN && !(ins[n].flags & 64); n++) if (ins[n].op >> 26 == 28) { const int g = ins[n].op & 63; if (g == 24 || g == 25) seen = 0; if (!(g == 40 || g == 8 || g >= 52)) break; }
		mac_store(); const int a = use(rs, 1), b = use(rt, 2); E((f == 24 ? 0x300D : 0x3005) | a << 8 | b << 4); if (rd) { const int h = def(rd, 2); STS_MACL(h); done(rd, h); }
		if (seen) { STS_MACL(0); GST(C_MLO + 8); SHLL(0); SUBC(0, 0); GST(C_MLO + 12); STS_MACH(0); GST(C_MHI + 8); SHLL(0); SUBC(0, 0); GST(C_MHI + 12); } return 1;
	}
	if (!rd) return 0;
	if (f == 41 && sa == 18 && (!rs || !rt)) {         /* por: a copy */
		int r = rs | rt; for (int k = 0; k < 2; k++) { if (r) GLD(C_UP + r * 8 + k * 4); else if (!k) MOVI(0, 0); GST(C_UP + rd * 8 + k * 4); } copy64(r, rd); return 1;
	}
	if (f == 9 && sa == 14) { hi_to(rs, 0); GST(C_HOLD); use_in(rs, 1); copy64(rt, rd); MOV(1, 0); GST(C_UP + rd * 8); GLD(C_HOLD); GST(C_UP + rd * 8 + 4); return 1; }     /* pcpyld */
	if (f == 41 && sa == 14 && rs) {                  /* pcpyud */
		GLD(C_UP + rs * 8); done(rd, 0); GLD(C_UP + rs * 8 + 4); hi_done(rd);
		if (rt != rd) for (int k = 0; k < 2; k++) { if (rt) GLD(C_UP + rt * 8 + k * 4); else MOVI(0, 0); GST(C_UP + rd * 8 + k * 4); }
		return 1;
	}
	return 0;
}
static void compare(int i, int c) {                 /* T for c.eq, c.lt and c.le */
	u32 op = ins[i].op; int a = fuse(RD, 1), b = fuse(RT, 2), inv = 0;
	if (c == 50) FCMPEQ(b, a); else if (c == 52) FCMPGT(a, b); else { FCMPGT(b, a); inv = 1; }
	MOVT(0); if (inv) E(0xCA01); GST(C_CC); t_cc = 1 + inv;
}
static int fpu(int i) {
	u32 op = ins[i].op; int f = op & 63, fs = RD, ft = RT, fd = SA, rt = RT;
	switch (RS) {
	case 0: if (!rt) return 1; { int h = fuse(fs, 1); FLDS(h); int d = def(rt, 2); STS_FPUL(d); done(rt, d); return 1; }
	case 4: { int h = use(rt, 2); LDS_FPUL(h); int d = fdef(fs, 1); FSTS(d); fdone(fs, d); return 1; }
	case 20: if (f != 32) return 0; { int h = fuse(fs, 1); FLDS(h); int d = fdef(fd, 1); FLOAT(d); fdone(fd, d); return 1; }
	case 16: break; default: return 0;
	}
	int d = fdef(fd, 1);
	switch (f) {
	case 0: case 2: { int a = fuse(fs, 1), b = fuse(ft, 2); if (d == b && d != a) { int t = a; a = b; b = t; } if (d != a) FMOV(a, d); if (f) FMUL(b, d); else FADD(b, d); fdone(fd, d); return 1; }
	case 1: { int a = fuse(fs, 1), b = fuse(ft, 2); if (d == b && d != a) { FNEG(d); FADD(a, d); } else { if (d != a) FMOV(a, d); FSUB(b, d); } fdone(fd, d); return 1; }
	case 3: {
		int a = fuse(fs, 1), b = fuse(ft, 2); FLDI0(0); FCMPEQ(0, b); FMOV(a, 0); FDIV(b, 0); E(0x8B00); u16 *j = o - 1;        /* nothing divided by 0 is infinite here */
		FLDS(a); STS_FPUL(0); FLDS(b); STS_FPUL(1); XOR(0, 1); constant(0xFEFFFFFF, 0); SHLL(1); ROTCR(0); LDS_FPUL(0); FSTS(0); *j |= (o - j) - 2; fdone(fd, 0); return 1; }
	case 4: { int b = fuse(ft, 2); FMOV(b, 0); FABS_(0); FSQRT(0); fdone(fd, 0); return 1; }
	case 5: case 7: { int a = fuse(fs, 1); if (d != a) FMOV(a, d); if (f == 5) FABS_(d); else FNEG(d); fdone(fd, d); return 1; }
	case 6: { int a = fuse(fs, 1); fdone(fd, a); return 1; }
	case 24: case 25: case 26: { int a = fuse(fs, 1), b = fuse(ft, 2); FMOV(a, 3); if (f == 24) FADD(b, 3); else if (f == 25) FSUB(b, 3); else FMUL(b, 3); q.acc = 3; return 1; }
	case 28: case 29: case 30: case 31: {
		int a = fuse(fs, 1), b = fuse(ft, 2); acc_in(); FMOV(a, 0); if (f & 1) FNEG(0);
		if (f >= 30) { FMAC(b, 3); q.acc = 3; return 1; }
		FMOV(3, 1); FMAC(b, 1); fdone(fd, 1); return 1; }
	case 36: { int a = fuse(fs, 1); FTRC(a); FSTS(d); fdone(fd, d); return 1; }
	case 40: case 41: { int a = fuse(fs, 1), b = fuse(ft, 2); FMOV(a, 0); if (f == 40) FCMPGT(b, a); else FCMPGT(a, b); E(0x8900); FMOV(b, 0); fdone(fd, 0); return 1; }
	case 48: MOVI(0, 0); GST(C_CC); t_cc = 0; return 1;
	case 50: case 52: case 54: compare(i, f); return 1;
	}
	return 0;
}
/* ---- instructions of VU0 between those of the processor. Everything of it is in memory. MAC and status are only made once a program has
 * shown that it reads them. Returns 0 for what is left to C */
static int flags_read;
static int vector(const Ins *n) {
	const u32 op = n->op; const int f = op & 63, k = f >= 0x3C ? (int)((op & 3) | (op >> 4 & 0x7C)) : -1, fs = op >> 11 & 31, ft = op >> 16 & 31; int fd = op >> 6 & 31, how = -1, bc = -1, lanes = (op >> 24 & 1) | (op >> 22 & 2) | (op >> 20 & 4) | (op >> 18 & 8);
	float *V = vu[0].vf[0], *acc = vu[0].acc, *d, *one = NULL; enum { ADD_, SUB_, MADD_, MSUB_, MAX_, MINI_, MUL_, ITOF_, FTOI_, ABS_, MOVE_ };
	const int c = op >> 21 & 31;
	if (!(op >> 25 & 1)) {                          /* moves */
		const int id = fs;
		if (c == 2 && (id == 16 || id == 17) && !flags_read) { flags_read = 1; full = 1; }
		if (c == 6 && id && id < 16) return 0;      /* may wake VU0 */
		if ((c == 2 || c == 6) && id && (id < 16 || id == 22) && ft) {
			if (c == 2) { int h = def(ft, 2); constant(id == 22 ? (u32)(uintptr_t)&vu[0].q : (u32)(uintptr_t)&vu[0].vi[id], 1); LDL(0, 1, h); done(ft, h); }
			else { int h = use(ft, 2); if (id < 16) { EXTUW(h, 2); h = 2; } constant(id == 22 ? (u32)(uintptr_t)&vu[0].q : (u32)(uintptr_t)&vu[0].vi[id], 1); STL(h, 0, 1); } return 1;
		}
		if (c == 1 && ft) { constant((u32)(uintptr_t)&V[id * 4], 1); for (int i = 0; i < 2; i++) { LDL(8 + i * 4, 1, 0); GST(C_UP + ft * 8 + i * 4); } LDL(4, 1, 0); int h = def(ft, 2); LDL(0, 1, h); MOV(0, 1); done(ft, h); MOV(1, 0); hi_done(ft); return 1; }
		if (c == 5 && id && ft) { int h = use(ft, 2); constant((u32)(uintptr_t)&V[id * 4], 1); STL(h, 0, 1); hi_to(ft, 0); STL(0, 4, 1); for (int i = 0; i < 2; i++) { GLD(C_UP + ft * 8 + i * 4); STL(0, 8 + i * 4, 1); } return 1; }
		return 0;
	}
	static const u8 four[7] = { ADD_, SUB_, MADD_, MSUB_, MAX_, MINI_, MUL_ }; d = &V[fd * 4];
	if (f < 0x1C) { how = four[f >> 2]; bc = f & 3; }
	else if (f < 0x30) {
		static const s8 h[20] = { MUL_, MAX_, MUL_, MINI_, ADD_, MADD_, ADD_, MADD_, SUB_, MSUB_, SUB_, MSUB_, ADD_, MADD_, MUL_, MAX_, SUB_, MSUB_, -1, MINI_ }; how = h[f - 0x1C]; if (how < 0) return 0;
		if (f < 0x28) one = f == 0x1C || (f >= 0x20 && !(f & 2)) ? &vu[0].q : &vu[0].i;
	} else if (k >= 0) {
		d = acc; fd = 32;
		if (k < 16) { how = four[k >> 2]; bc = k & 3; } else if (k < 0x18) { how = k < 0x14 ? ITOF_ : FTOI_; d = &V[ft * 4]; fd = ft; } else if (k < 0x1C) { how = MUL_; bc = k & 3; }
		else switch (k) {
			case 0x1C: how = MUL_; one = &vu[0].q; break; case 0x1E: how = MUL_; one = &vu[0].i; break; case 0x1D: how = ABS_; d = &V[ft * 4]; fd = ft; break;
			case 0x20 ... 0x27: { static const u8 h[4] = { ADD_, MADD_, SUB_, MSUB_ }; how = h[(k >> 1 & 2) | (k & 1)]; one = k & 2 ? &vu[0].i : &vu[0].q; break; }
			case 0x28: how = ADD_; break; case 0x29: how = MADD_; break; case 0x2A: how = MUL_; break; case 0x2C: how = SUB_; break; case 0x2D: how = MSUB_; break;
			case 0x2F: case 0x3B: return 1; case 0x30: how = MOVE_; d = &V[ft * 4]; fd = ft; break; default: return 0;
		}
	} else return 0;
	if (flags_read && (how < MAX_ || how == MUL_)) return 0; if (!fd || !lanes) return 1;
	const int lo = __builtin_ctz(lanes), hi = 31 - __builtin_clz(lanes), both = how == MADD_ || how == MSUB_, pair = bc < 0 && !one && how < ITOF_;
	static const u8 bits[4] = { 0, 4, 12, 15 }; const int b = bits[k & 3];
	if (bc >= 0) one = &V[ft * 4 + bc]; if (one) { constant((u32)(uintptr_t)one, 1); E(0xF008 | 1 << 4); if (how == MSUB_) FNEG(0); }
	else if ((how == ITOF_ || how == FTOI_) && b) { constant((how == ITOF_ ? 127 - b : 127 + b) << 23, 0); LDS_FPUL(0); FSTS(0); }
	const float *from = &V[fs * 4 + lo]; constant((u32)(uintptr_t)from, 1); if (both) constant((u32)(uintptr_t)&acc[lo], 2); else if (pair) constant((u32)(uintptr_t)&V[ft * 4 + lo], 2);
	if (both && pair) constant((u32)(uintptr_t)&V[ft * 4 + lo], 3), base_reg = -1;
	const int mine = both && d == acc; if (!mine) constant((u32)((uintptr_t)(d + lo) - (uintptr_t)from) - 4, 0);
	for (int i = lo; i <= hi; i++) {
		if (!(lanes >> i & 1)) { ADDI(4, 1); if (both || pair) ADDI(4, 2); if (both && pair) ADDI(4, 3); continue; }
		E(0xF009 | 1 << 8 | 1 << 4); int v = 1;
		if (both) { if (pair) { E(0xF009 | 0 << 8 | 3 << 4); if (how == MSUB_) FNEG(0); } E((mine ? 0xF008 : 0xF009) | 2 << 8 | 2 << 4); FMAC(1, 2); v = 2; }
		else { const int y = pair ? 2 : 0; if (pair) E(0xF009 | 2 << 8 | 2 << 4);
			switch (how) { case ADD_: FADD(y, 1); break; case SUB_: FSUB(y, 1); break; case MUL_: FMUL(y, 1); break; case ABS_: FABS_(1); break; case MAX_: FCMPGT(1, y); E(0x8B00); FMOV(y, 1); break; case MINI_: FCMPGT(y, 1); E(0x8B00); FMOV(y, 1); break;
			case ITOF_: FLDS(1); FLOAT(1); if (b) FMUL(0, 1); break; case FTOI_: if (b) FMUL(0, 1); FTRC(1); FSTS(1); break; } }
		if (mine) { E(0xF00A | 2 << 8 | 2 << 4); if (i < hi) ADDI(4, 2); } else E(0xF007 | 1 << 8 | v << 4);
	}
	if (how == MAX_ || how == MINI_) T_(); return 1;
}
static void translate(int i) {
	const Ins *n = &ins[i]; u32 op = n->op; int c = op >> 26, rs = RS, rt = RT; if (n->flags & 128) return;
	if (watch && o <= watch) watch_pc = n->pc;
	if (n->flags & I_MEM) {
		if (inline_memory(i)) return;
		Ins s = *n; s.flags |= I_TIME; by_c(&s, ee_op); return;
	}
	switch (c) {
	case 0: if (special(i)) return; break;
	case 8: case 9: {
		if (!rt) return; if (is_const(rs)) { set_const(rt, value(rs) + IMM); return; }
		if (!IMM) { int h = use(rs, 2); done(rt, h); return; }
		int h = use(rs, 2), d = def(rt, 2); if (IMM >= -128 && IMM < 128) { if (h != d) MOV(h, d); ADDI(IMM, d); } else if (h != d) { constant(IMM, d); ADD(h, d); } else { constant(IMM, 0); ADD(0, d); } done(rt, d); return; }
	case 10: case 11: {
		if (!rt) return; if (!narrow(rs)) { less64(rs, -1, IMM, c == 10, rt); return; } int h = use(rs, 2), d = def(rt, 2);
		if (c == 10 && !IMM) { if (d != h) MOV(h, d); SHLL(d); MOVT(d); done(rt, d); t_reg = rt; return; }
		constant(IMM, 1); if (c == 10) CMPGT(h, 1); else CMPHI(h, 1); MOVT(d); done(rt, d); t_reg = rt; return; }
	case 12: {
		if (!rt) return; u32 v = op & 65535; if (is_const(rs)) { set_const(rt, value(rs) & v); return; } if (!v) { set_const(rt, 0); return; }
		int h = use(rs, 2), d = def(rt, 2); if (v == 255) EXTUB(h, d); else if (v == 65535) EXTUW(h, d); else if (h == d) { constant(v, 0); AND(0, d); } else { constant(v, d); AND(h, d); } done(rt, d); return; }
	case 13: case 14: {
		if (!rt) return; u32 v = op & 65535; if (is_const(rs)) { set_const(rt, c == 13 ? value(rs) | v : value(rs) ^ v); return; } if (!v) { copy64(rs, rt); return; }
		int w = !narrow(rs), h = use(rs, 2), d = def(rt, 2); if (h == d) { constant(v, 0); if (c == 13) OR(0, d); else XOR(0, d); } else { constant(v, d); if (c == 13) OR(h, d); else XOR(h, d); }
		done(rt, d); if (w) { GLD(C_HI + rs * 4); hi_done(rt); } return; }
	case 15: set_const(rt, op << 16); return;
	case 16: {
		if (rs == 0) { const int r = RD; if (r == C0_COUNT || r == 25) break; if (rt) { constant((u32)(uintptr_t)&cpu.cop0[r], 1); const int h = def(rt, 2); LDL(0, 1, h); done(rt, h); } return; }
		if (rs == 16 && (op & 62) == 56) { constant((u32)(uintptr_t)&cpu.cop0[C0_STATUS], 1); LDL(0, 1, 0); constant(op & 1 ? ~0x10000u : 0x10000u, 2); if (op & 1) AND(2, 0); else OR(2, 0); STL(0, 0, 1); return; }
		break; }
	case 17: if (fpu(i)) return; break;
	case 18: if (vector(n)) return; break;
	case 24: case 25: {
		if (!rt) return; if (!rs) { set_const(rt, IMM); return; } if (!IMM) { copy64(rs, rt); return; }
		hi_to(rs, 0); GST(C_HOLD); use_in(rs, 1); constant(IMM, 2); CLRT(); ADDC(2, 1); MOVI(IMM < 0 ? -1 : 0, 2); GLD(C_HOLD); ADDC(2, 0); done(rt, 1); hi_done(rt); return; }
	case 28: if (multimedia(i)) return; break;
	case 47: case 51: return;
	}
	by_c(n, c == 18 && !(n->r | n->w) ? cop2_op : ee_quick(n->op));
}

/* ---- conditions: T for "the jump is taken": 1 if T, 0 if not T, 2 never, 3 always */
static int condition(int i) {
	u32 op = ins[i].op; int c = op >> 26 & ~16, rs = RS, rt = RT;
	if (op >> 26 == 17) { int want = op >> 16 & 1; if (t_cc) return t_cc == 1 ? want : !want; GLD(C_CC); TST(0, 0); return !want; }
	if (c == 1) {
		int ge = rt & 1; if (is_const(rs)) return ((s32)value(rs) >= 0) == ge ? 3 : 2;
		if (narrow(rs)) { int h = use(rs, 2); CMPPZ(h); } else { GLD(C_HI + rs * 4); CMPPZ(0); } return ge; }
	if (c == 4 || c == 5) {
		const int eq = c == 4; if (rs == rt) return eq ? 3 : 2;
		if (is_const(rs) && is_const(rt)) return (value(rs) == value(rt)) == eq ? 3 : 2;
		if (is_const(rs)) { int t = rs; rs = rt; rt = t; }
		if (is_const(rt) && !value(rt)) {
			if (t_reg == rs) return !eq;
			if (narrow(rs)) { int h = use(rs, 2); TST(h, h); return eq; }
			GLD(C_HI + rs * 4); int h = use(rs, 2); OR(h, 0); TST(0, 0); return eq;
		}
		if (narrow(rs) && narrow(rt)) { int a = use(rs, 1), b = use(rt, 2); CMPEQ(a, b); return eq; }
		hi_to(rs, 1); hi_to(rt, 2); XOR(2, 1); MOV(1, 0); int b; GST(C_HOLD); use_in(rs, 1); b = use(rt, 2); XOR(b, 1); GLD(C_HOLD); OR(1, 0); TST(0, 0); return eq;
	}
	const int gt = c == 7; if (is_const(rs)) return ((s32)value(rs) > 0) == gt ? 3 : 2;
	if (narrow(rs)) { int h = use(rs, 2); CMPPL(h); return gt; }
	GLD(C_HI + rs * 4); MOV(0, 1); int h = use(rs, 2); OR(h, 0); TST(0, 0); MOVT(0); SHLL(1); MOVT(1); OR(1, 0); TST(0, 0); return gt;
}

/* ---- a block */
void jit_step(u32), jit_syscall(u32);
static u32 target(const Ins *i) { u32 op = i->op; return i->k == K_JUMP ? ((i->pc + 4) & 0xF0000000) | op << 6 >> 4 : i->pc + 4 + ((u32)IMM << 2); }
static void scan(u32 pc, int most) {
	u32 seen[PARTS]; int parts = 1; seen[0] = pc; nins = 0; loop_pc = 0; fall_kind = 0; const u32 start = pc;
	for (;;) {
		const u32 *p = code_of(pc); if (!p || nins >= most) { fall_pc = pc; if (!p) fall_kind = 1; return; }
		Ins *n = &ins[nins]; n->op = *p; n->pc = pc; look(n);
		if (n->k == K_END) { fall_pc = pc; fall_kind = (n->op & 0xFC00003F) == 12 ? 2 : 1; return; }
		if (n->k == K_PLAIN) { nins++; pc += 4; continue; }
		const u32 *s = code_of(pc + 4); Ins *d = n + 1; if (!s) { fall_pc = pc; fall_kind = 1; return; }
		d->op = *s; d->pc = pc + 4; look(d); if (d->k != K_PLAIN) { fall_pc = pc; fall_kind = 1; return; }
		d->flags |= 64; nins += 2; u32 to = target(n); if (n->k != K_REG && to == start) loop_pc = start;
		if (n->k == K_REG) { fall_pc = 1; return; }
		if (n->k == K_IF) { u32 op = n->op; int always = (op >> 26 == 4 && RS == RT); if (!always) { pc += 8; continue; } }
		if (to == start || (n->op >> 26) == 3 || parts == PARTS - 1) { fall_pc = 1; return; }
		for (int k = 0; k < parts; k++) if (seen[k] == to) { fall_pc = 1; return; }
		for (int k = 0; k < nins; k++) if (ins[k].pc == to) { fall_pc = 1; return; }
		seen[parts++] = to; pc = to;
	}
}
static void allocate(void) {
	int w[32] = { 0 }, fw[32] = { 0 }; static const u8 order[8] = { 8, 9, 10, 11, 4, 5, 6, 7 }, forder[12] = { 12, 13, 14, 15, 4, 5, 6, 7, 8, 9, 10, 11 };
	for (int i = 0; i < nins; i++) { EACH(r, ins[i].r) w[r]++; EACH(r, ins[i].w) w[r]++; EACH(r, ins[i].fr) fw[r]++; EACH(r, ins[i].fw) fw[r]++; }
	memset(host, -1, sizeof host); memset(fhost, -1, sizeof fhost); w[0] = 0; low_regs = low_fregs = 0;
	for (int n = 0; n < 8; n++) { int b = 0; for (int r = 1; r < 32; r++) if (w[r] > w[b]) b = r; if (w[b] < 2) break; w[b] = 0; host[b] = order[n]; if (order[n] < 8) low_regs |= BIT(b); }
	for (int n = 0; n < 12; n++) { int b = 0; for (int r = 1; r < 32; r++) if (fw[r] > fw[b]) b = r; if (fw[b] < 2) break; fw[b] = 0; fhost[b] = forder[n]; if (forder[n] < 12) low_fregs |= BIT(b); }
}
static State first;
static void loop_back(void) {                       /* from the end of a loop to its start, with everything where it was there */
	q.wide &= ~1u; for (int r = 1; r < 32; r++) if (host[r] >= 0) use(r, 0); q.konst = 0;
	for (int r = 0; r < 32; r++) if (fhost[r] >= 0) fuse(r, 0);
	acc_back(); mac_store(); room(20); cycles_off(); State end = q; q = first; q.dirty |= end.dirty; q.fdirty |= end.fdirty; q.cycles = 0; CMPPL(12); out(0, loop_pc, X_TIME, -1);
	int d = (int)(loop_at - o) - 2; if (d < -2048) longjmp(too_long, 1); E(0xA000 | (d & 0xFFF)); NOP();
}
static void const_out(void) { EACH(r, q.konst & q.dirty & ~1u) if (host[r] < 0) { constant(q.val[r], 2); lo_store(2, r); q.dirty &= ~BIT(r); } }        /* what has no place must be in memory in a loop */
static u16 *build(u32 pc, int most) {
	scan(pc, most); allocate(); memset(&q, 0, sizeof q); nlit = nouts = 0; base_reg = -1; T_(); int known = loop_pc && !jit_plain ? native_loop(pc) : 0; if (!known && !jit_plain) known = native_unpack(pc); if (wide_mode) { q.wide = ~1u; loop_pc = 0; }
	while ((uintptr_t)o & 31) NOP();
	u16 *begin = o; CMPPL(12); out(0, pc, X_ENTRY, -1);
	if (known) { constant(known, 4); call_c(native_run); jit_stats.native++; }        /* everything is in memory here */
	if (loop_pc) {
		u32 w = 0, fw = 0; for (int i = 0; i < nins; i++) w |= ins[i].w, fw |= ins[i].fw;
		for (int r = 1; r < 32; r++) if (host[r] >= 0) use(r, 0); for (int r = 0; r < 32; r++) if (fhost[r] >= 0) fuse(r, 0);
		EACH(r, w & ~1u) if (host[r] >= 0) q.dirty |= BIT(r); EACH(r, fw) if (fhost[r] >= 0) q.fdirty |= BIT(r);
		loop_at = o; first = q; base_reg = -1;
	}
	int ended = 0;
	for (int i = 0; i < nins && !ended; i++) {
		const Ins *n = &ins[i]; const u32 op = n->op; const int c = op >> 26; room(n->k ? 90 : 60); if (o + 1500 > code_end) { full = 1; return NULL; }
		if (n->k == K_PLAIN) { translate(i); q.cycles++; continue; }
		const u32 back = n->pc + 8, to = target(n); Ins *s = &ins[i + 1];
		if (n->k == K_REG) {
			const int rs = RS, own = !(s->w & BIT(rs)) && !(n->w & BIT(rs)); q.cycles += 2;
			if (!own) { use_in(rs, 0); GST(C_PC); } if (n->w & ~1u) set_const(RD, back);
			translate(i + 1); room(90); const int is = is_const(rs) && own; u32 v = value(rs);
			if (is) leave(v, n->w ? DEAD_CALL : 0);
			else { if (own) { use_in(rs, 0); GST(C_PC); } settle(~0u, rs == 31 ? DEAD_RETURN : n->w ? DEAD_CALL : 0); cycles_off(); GLD(C_PC); jump_back_code(); }
			ended = 1; break;
		}
		if (n->k == K_JUMP) {
			q.cycles += 2; if (c == 3) set_const(31, back); translate(i + 1); i++; if (i + 1 < nins || fall_pc != 1) continue;
			room(110); if (to == loop_pc && loop_pc && !(q.wide & ~1u)) { const_out(); loop_back(); } else { if (c == 3 && q.wide & ~1u) expects(to); leave(to, c == 3 ? DEAD_CALL : 0); } ended = 1; break;
		}
		/* a condition. What lies behind the jump is done before it, where that makes no difference */
		const int maybe = (c >= 20 && c < 24) || ((c == 1 || c == 17) && op >> 17 & 1), link = c == 1 && op >> 20 & 1; const int free_ = !maybe && !(s->w & n->r & ~1u) && !(c == 17 && s->op >> 26 == 17 && (s->op >> 21 & 31) >= 6); int want;
		q.cycles += maybe ? 1 : 2;
		if (link) { want = condition(i); if (want < 2) { MOVT(0); GST(C_PC); } set_const(31, back); if (want < 2) { if (!maybe) translate(i + 1); GLD(C_PC); TST(0, 0); want = !want; } else if (!maybe) translate(i + 1); }
		else if (maybe) want = condition(i);
		else if (free_) { translate(i + 1); room(40); want = condition(i); }
		else { want = condition(i); if (want < 2) { MOVT(0); GST(C_PC); translate(i + 1); room(40); GLD(C_PC); TST(0, 0); want = !want; } else translate(i + 1); }
		i++;
		if (want == 2) continue;
		if (want == 3) { if (maybe) { translate(i); q.cycles++; } if (i + 1 < nins && ins[i + 1].pc == to) continue; room(110); if (to == loop_pc && loop_pc && !(q.wide & ~1u)) { const_out(); loop_back(); } else leave(to, 0); ended = 1; break; }
		if (to == loop_pc && loop_pc && !(q.wide & ~1u)) {
			State keep = q; int t = t_reg, tc = t_cc, b = base_reg, was = nlit, wo = nouts; (void)was; (void)wo; u16 *j = o; E(want ? 0x8B00 : 0x8900);
			if (maybe) { translate(i); q.cycles++; } if (q.wide & ~1u) leave(to, 0); else { const_out(); loop_back(); }
			if (o - j - 2 > 127) longjmp(too_long, 1); *j |= o - j - 2; q = keep; t_reg = t; t_cc = tc; base_reg = b; continue;
		}
		out(want, to, X_JUMP, maybe ? i : -1);
	}
	if (!ended) {
		room(110);
		if (!fall_kind) leave(fall_pc, 0);
		else {
			const int sys = fall_kind == 2; settle(fall_pc, 0); if (sys) q.cycles++; cycles_off();
			constant(sys ? fall_pc + 4 : fall_pc, 0); constant((u32)(uintptr_t)(sys ? jit_syscall : jit_step), 2); constant((u32)(uintptr_t)jit_in_c, 1); E(0x412B); NOP();
		}
	}
	align4(); island(); return begin;
}

static void flush_all(void) { nblocks = 1; memset(heads, 0, sizeof heads); for (int m = 0; m < 2; m++) for (int i = 0; i < 1 << J_HASH; i++) tables[m][i].pc = 1; o = code_base; full = 0; jit_stats.flushes++; }
static u32 sum_of(const Block *b) { u32 v = 0; for (int p = 0; p < b->parts; p++) { const u32 *s = (const u32 *)at(PLACED(b->part[p].at)); for (int n = b->part[p].n; n; n--) v = (v << 1 | v >> 31) + *s++; } return v; }
/* a block from pc on; NULL: no more space */
static Block *make(u32 pc) {
	static int most; static u16 *from; most = MOST; from = o; if (nblocks == BLOCKS) { full = 1; return NULL; }
	while (setjmp(too_long)) { o = from; jit_stats.again++; most = most * 2 / 3; if (most < 4) fatal("no translation of %08X", pc); }
	watch_pc = 0; u16 *c = build(pc, most); if (!c) { o = from; return NULL; }
	Block *b = &blocks[nblocks]; b->pc = pc; b->code = c; b->mode = wide_mode; b->way = way_out - c; b->parts = 0;
	for (int i = 0, n; i < nins; i += n) { for (n = 1; i + n < nins && ins[i + n].pc == ins[i].pc + n * 4; n++) ; b->part[b->parts].at = PLACE(ins[i].pc); b->part[b->parts++].n = n; }
	if (!nins) { b->part[0].at = PLACE(pc); b->part[0].n = 1; b->parts = 1; }
	return b;
}
static void keep(Block *b) {
	b->born = slow_count; b->sum = sum_of(b); const int h = HEAD(b->pc, b->mode); b->next = heads[h]; heads[h] = nblocks++; jit_flush_icache(b->code, (o - b->code) * 2); jit_stats.blocks++; jit_stats.bytes = (o - code_base) * 2;
}
static Block *get(u32 pc) {
	const int m = cpu.wide != 0; for (int i = heads[HEAD(pc, m)]; i; i = blocks[i].next) if (blocks[i].pc == pc && blocks[i].mode == m) return &blocks[i];
	if (!code_of(pc)) return NULL;
	wide_mode = m; Block *b = make(pc); if (!b) { flush_all(); b = make(pc); if (!b) return NULL; }
	keep(b); return b;
}
static void narrower(void) { if (!cpu.wide) return; for (int i = 1; i < 32; i++) if (cpu.hi[i] != (u32)((s32)cpu.lo[i] >> 31)) return; cpu.wide = 0; }
static void fill(u32 m) { EACH(i, m & ~1u) cpu.hi[i] = (u32)((s32)cpu.lo[i] >> 31); }
void jit_widen(u32 m) { fill(m); cpu.wide = 1; jit_stats.wide++; }
void jit_syscall(u32 x) { (void)x; kernel_syscall(); }
void jit_step(u32 x) {
	(void)x; const int was = cpu.wide; if (!was) fill(~0u); s32 left = cpu.left; cpu.left = 1; ee_run(); cpu.left = left - 1; jit_stats.interp++;
	if (!was) { cpu.wide = 1; narrower(); }
}
const void *jit_find(void) {
	if (full) flush_all();
	if (cpu.left <= 0) return NULL;
	narrower(); jit_table = tables[cpu.wide != 0]; Block *b = get(cpu.pc); if (!b) return NULL;
	Place *t = &jit_table[cpu.pc >> 2 & ((1 << J_HASH) - 1)]; t->pc = cpu.pc; t->code = b->code; return b->code;
}
const void *jit_link(u32 *site) {
	if (full || cpu.left <= 0) return jit_find();
	const int was = cpu.wide != 0; narrower(); jit_table = tables[cpu.wide != 0]; const u32 f = jit_stats.flushes; Block *b = get(cpu.pc); if (!b) return NULL;
	if (was == b->mode && f == jit_stats.flushes) site[0] = (u32)(uintptr_t)b->code;
	return b->code;
}
void jit_learn(u32 *site, u32 to) {
	const Place *t = &jit_table[to >> 2 & ((1 << J_HASH) - 1)]; if (t->pc != to) return;
	if (++site[3] > 4) { site[2] = (u32)(uintptr_t)jit_jump; } site[0] = (u32)(uintptr_t)t->code; site[1] = to;
}
static void forget(void) { for (int i = 1; i < nblocks && !full; i++) if (sum_of(&blocks[i]) != blocks[i].sum) full = 1; if (full) cpu.left = 0; }
static void go(void) { while (cpu.left > 0) { const void *c = jit_find(); if (c) jit_enter(c); else if (cpu.left > 0) jit_step(0); } }

/* ---- an access that found no memory. What lies on the stack, see jit_asm.S */
typedef struct { float fr[16]; u32 fpul, macl, mach, pr, t, r12, r11, r10, r9, r8, r7, r6, r5, r4, r3, r1, r0, target, r2; } Frame;
u32 jit_fault_pc, jit_fault_t;                      /* set by the handler of the exception */
int jit_is_code(u32 pc) { return pc >= (u32)(uintptr_t)code_base && pc < (u32)(uintptr_t)code_end; }
/* for the profile: the block that has this code, as the address in the program */
u32 jit_where(u32 pc) { int lo = 1, hi = nblocks - 1; while (lo < hi) { int m = (lo + hi + 1) / 2; if ((u32)(uintptr_t)blocks[m].code <= pc) lo = m; else hi = m - 1; } return blocks[lo].pc | (blocks[lo].mode != 0); }
static void slow_from_now(u32 pc) {                 /* the block anew, with a call for this access */
	int lo = 1, hi = nblocks - 1; while (lo < hi) { int m = (lo + hi + 1) / 2; if ((u32)(uintptr_t)blocks[m].code <= pc) lo = m; else hi = m - 1; }
	Block *b = &blocks[lo]; if (hi < 1 || full) return;
	u16 *from = o; while ((uintptr_t)from & 31) from++;
	wide_mode = b->mode; Block *n; if (b->born != slow_count) { n = make(b->pc); if (!n) return; goto new; }
	watch = from + ((u16 *)(uintptr_t)pc - b->code); u16 *was = o; n = make(b->pc); u32 at_ = watch_pc; watch = NULL; o = was; if (!n) return;
	if (SLOW(at_) >> (at_ >> 2 & 7) & 1) return;
	SLOW(at_) |= 1 << (at_ >> 2 & 7); slow_count++; n = make(b->pc); if (!n) return;
new:
	keep(n);
	b->code[0] = 0xA000 | ((b->way - 8) & 0xFFF); b->code[1] = 9; *(u32 *)(b->code + b->way) = (u32)(uintptr_t)n->code; jit_flush_icache(b->code, 4);
	Place *t = &tables[b->mode][b->pc >> 2 & ((1 << J_HASH) - 1)]; if (t->pc == b->pc) t->code = n->code;
}
void jit_fault(Frame *f) {
	static const u8 where[13] = { 16, 15, 18, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5 };
	u32 pc = jit_fault_pc; u16 i = *(u16 *)(uintptr_t)pc; int n = i >> 8 & 15, m = i >> 4 & 15, size = 2, st = 0, fl = 0; u32 a, *const g = &f->fpul;
#ifdef __linux__
	f->t = jit_fault_t;
#endif
	f->target = pc + 2; jit_stats.faults++;
#define R(x) ((x) == 13 ? (u32)(uintptr_t)&cpu.lo[16] : (x) == 14 ? (u32)(uintptr_t)cpu.lo : g[where[x]])
	switch (i >> 12) {
	case 0: size = i & 3; st = (i & 15) < 8; a = R(0) + R(st ? n : m); break;
	case 1: st = 1; a = R(n) + (i & 15) * 4; break; case 5: a = R(m) + (i & 15) * 4; break;
	case 2: size = i & 3; st = 1; a = R(n); break; case 6: size = i & 3; a = R(m); break;
	case 8: st = 1; size = i >> 8 & 15; n = m; a = R(n) + ((i & 15) << size); m = 0; break;
	case 15: fl = 1; st = (i & 15) == 7 || (i & 15) == 10; a = R(st ? n : m) + ((i & 15) < 8 ? R(0) : 0); break;
	default: fatal("access %04x at %08x", i, (unsigned)pc);
	}
	cpu.left = (s32)f->r12; const u32 odd = a & ((1 << size) - 1); u8 *p = a < 0x10000 ? NULL : at(a); 
#ifdef FAULTS
	{ static int k; if (k++ < FAULTS) say("access %04x at %08x: %s %08x size %d", i, (unsigned)pc, st ? "write" : "read", (unsigned)a, size); }
#endif
	if (a < 0x10000 || (!p && odd)) { if (!st) { if (fl) ((u32 *)f->fr)[n] = 0; else g[where[n]] = 0; } return; }      /* nothing is there */
	if (st) {
		u32 v = fl ? ((u32 *)f->fr)[m] : R(m);
		if (!p) io_write(a, v); else for (int k = 0; k < 1 << size; k++) p[k] = v >> k * 8;
	} else {
		u32 v = 0; if (!p) v = io_read(a & ~3u) >> ((a & 3) * 8); else for (int k = 0; k < 1 << size; k++) v |= (u32)p[k] << k * 8;
		if (size == 0) v = (s8)v; else if (size == 1) v = (s16)v;
		if (fl) ((u32 *)f->fr)[n] = v; else g[where[n]] = v;
	}
	slow_from_now(pc); cpu.left = 0; f->r12 = 0;       /* it may be in a loop of its own: out of it */
}
int jit_start(void) {
	blocks = malloc(BLOCKS * sizeof *blocks); if (!code_base) code_base = jit_code_space(CODE_SIZE); if (!blocks || !code_base) return 0;
	code_end = code_base + CODE_SIZE / 2; flush_all(); cpu_forget = forget; cpu_go = go; return 1;
}
u16 *jit_dump(int *n) { *n = (int)(o - code_base); return code_base; }
