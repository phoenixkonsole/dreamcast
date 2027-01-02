/* Translates programs of the PSP into code of the SH-4.
 *
 * Memory of the PSP lies at its own addresses (see psp.h), so an access is one instruction and nothing is checked.
 *
 * A block follows the program over jumps that are not taken and over fixed ones. The registers it uses most have a place in r4-r11 (fr4-fr15)
 * for the whole block; a loop to its beginning stays in registers, and so does a jump over a few instructions (see join()). Values that are known (lui, ori, addiu) are calculated here. Ways out of
 * a block stand behind it. They jump to where a word says: joining two blocks changes this word and no code.
 *
 * The program says when it has changed code; when a block is not what it was, or the space is full, all of them are thrown away.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include <math.h>
#ifdef __linux__
#include <stdint.h>
#include <stdio.h>
static void dump(uint16_t *a, uint16_t *z, uint32_t pc); extern const char *jit_dump;
#endif
#include "psp.h"
#include "jit.h"
#include "native.h"
void jit_enter(const void *code);
extern u8 jit_out[], jit_unlinked[], jit_jump[], jit_call[], jit_syscall[], jit_divu[], jit_divs[], jit_step[], jit_word_from[], jit_word_to[], jit_lwl[], jit_lwr[], jit_swl[], jit_swr[];
_Static_assert(offsetof(Cpu, r) + 4 == C_LOW && offsetof(Cpu, lo) == C_LO && offsetof(Cpu, hi) == C_HI && offsetof(Cpu, pc) == C_PC && offsetof(Cpu, fcc) == C_FCC && offsetof(Cpu, left) == C_LEFT && offsetof(Cpu, hold) == C_HOLD && offsetof(Cpu, vs) == C_VS && offsetof(Cpu, vcc) == C_VCC && offsetof(Cpu, v) == C_V, "jit.h");

struct { u32 pc; const void *code; } jit_table[1 << J_HASH] __attribute__((aligned(32)));
#ifndef CODE_SIZE
#define CODE_SIZE (1024 << 10)
#endif
#define BLOCKS 9000
#define MOST 64
#define PARTS 8
typedef struct { u32 pc, sum; u16 *code; u32 part[PARTS]; u16 next; u8 parts; } Block;      /* part: where it is / 4, and above 26 bits how many instructions */
#define PART_AT(p) (((p) & 0x3FFFFFF) << 2)
#define PART_N(p) ((p) >> 26)
static Block *blocks; static int nblocks; static u16 heads[4096]; static u16 *code_base, *code_end, *o;
struct { u32 blocks, bytes, flushes, opcalls; } jit_stats;
#define HEAD(pc) (((pc) >> 2 ^ (pc) >> 14) & 4095)
static u32 generation;

/* ---- what is known while a block is translated */
typedef struct { u32 in, dirty, konst, fin, fdirty, r3k; s16 t_reg; u8 r3, fcc, mac, pfx; u32 vs, vt, vd; u32 val[32]; } State;     /* fcc: 1: only T has it. mac: 1: only MACL/MACH have lo/hi, 2: memory too. pfx: 1: prefixes are known, 2: and not in memory */
static State q, head; static s8 host[32], fhost[32]; static u32 allocated, fallocated, ever, fever; static int loop, failed;
static struct Ins { u32 pc, op, to; u8 kind, join, slot, meets; } ins[MOST + 2]; static int nins; static u32 end_pc; static int end_kind;
enum { K_PLAIN, K_COND, K_LOOP, K_FOLLOW, K_GUARD, K_JUMP, K_REG, K_SYS, K_STEP, K_NATIVE };
typedef struct { State s, after; u16 *from, *at; u32 delay, to, pc; int has_delay, n, sense, far, back, join; } Way;      /* join: it goes to this instruction of the block, which has its code there: at; after: and this state */
static Way ways[MOST]; static int nways; static u8 far_way[MOST], skip_far, no_joins;

#define E(x) (*o++ = (u16)(x))
#define NM(c, n, m) E((c) | (n) << 8 | (m) << 4)
#define MOV(m, n) NM(0x6003, n, m)
#define MOVI(i, n) E(0xE000 | (n) << 8 | ((i) & 255))
#define ADD(m, n) NM(0x300C, n, m)
#define ADDI(i, n) E(0x7000 | (n) << 8 | ((i) & 255))
#define SUB(m, n) NM(0x3008, n, m)
#define ADDC(m, n) NM(0x300E, n, m)
#define SUBC(m, n) NM(0x300A, n, m)
#define AND(m, n) NM(0x2009, n, m)
#define OR(m, n) NM(0x200B, n, m)
#define XOR(m, n) NM(0x200A, n, m)
#define NOT(m, n) NM(0x6007, n, m)
#define NEG(m, n) NM(0x600B, n, m)
#define TST(m, n) NM(0x2008, n, m)
#define ANDI0(i) E(0xC900 | (i))
#define ORI0(i) E(0xCB00 | (i))
#define XORI0(i) E(0xCA00 | (i))
#define EXTUB(m, n) NM(0x600C, n, m)
#define EXTUW(m, n) NM(0x600D, n, m)
#define EXTSB(m, n) NM(0x600E, n, m)
#define EXTSW(m, n) NM(0x600F, n, m)
#define SWAPB(m, n) NM(0x6008, n, m)
#define SWAPW(m, n) NM(0x6009, n, m)
#define SHLL(n) E(0x4000 | (n) << 8)
#define SHLR(n) E(0x4001 | (n) << 8)
#define SHAR(n) E(0x4021 | (n) << 8)
#define SHLL2(n) E(0x4008 | (n) << 8)
#define SHLR2(n) E(0x4009 | (n) << 8)
#define SHLL8(n) E(0x4018 | (n) << 8)
#define SHLR8(n) E(0x4019 | (n) << 8)
#define SHLL16(n) E(0x4028 | (n) << 8)
#define SHLR16(n) E(0x4029 | (n) << 8)
#define ROTR(n) E(0x4005 | (n) << 8)
#define ROTL(n) E(0x4004 | (n) << 8)
#define SHLD(m, n) NM(0x400D, n, m)
#define SHAD(m, n) NM(0x400C, n, m)
#define CMPEQ(m, n) NM(0x3000, n, m)
#define CMPHS(m, n) NM(0x3002, n, m)
#define CMPGE(m, n) NM(0x3003, n, m)
#define CMPHI(m, n) NM(0x3006, n, m)
#define CMPGT(m, n) NM(0x3007, n, m)
#define CMPPZ(n) E(0x4011 | (n) << 8)
#define CMPPL(n) E(0x4015 | (n) << 8)
#define MOVT(n) E(0x0029 | (n) << 8)
#define CLRT() E(0x0008)
#define BT(d) E(0x8900 | ((d) & 255))
#define BF(d) E(0x8B00 | ((d) & 255))
#define NOP() E(9)
#define JMP(n) E(0x402B | (n) << 8)
#define JSR(n) E(0x400B | (n) << 8)
#define DMULS(m, n) NM(0x300D, n, m)
#define DMULU(m, n) NM(0x3005, n, m)
#define STSL(n) E(0x001A | (n) << 8)
#define STSH(n) E(0x000A | (n) << 8)
#define LDSL(n) E(0x401A | (n) << 8)
#define LDSH(n) E(0x400A | (n) << 8)
#define LDSF(n) E(0x405A | (n) << 8)
#define STSF(n) E(0x005A | (n) << 8)
#define LD(d, m, n) NM(0x5000 | (d) >> 2, n, m)
#define ST(m, d, n) NM(0x1000 | (d) >> 2, n, m)
#define LDX(m, n) NM(0x000E, n, m)
#define STX(m, n) NM(0x0006, n, m)
#define FLDX(m, n) NM(0xF006, n, m)
#define FSTX(m, n) NM(0xF007, n, m)
#define FLD(m, n) NM(0xF008, n, m)
#define FLDP(m, n) NM(0xF009, n, m)
#define FST(m, n) NM(0xF00A, n, m)
#define FMOV(m, n) NM(0xF00C, n, m)
#define FADD(m, n) NM(0xF000, n, m)
#define FSUB(m, n) NM(0xF001, n, m)
#define FMUL(m, n) NM(0xF002, n, m)
#define FDIV(m, n) NM(0xF003, n, m)
#define FCMPEQ(m, n) NM(0xF004, n, m)
#define FCMPGT(m, n) NM(0xF005, n, m)
#define FMAC(m, n) NM(0xF00E, n, m)
#define FNEG(n) E(0xF04D | (n) << 8)
#define FABS(n) E(0xF05D | (n) << 8)
#define FSQRT(n) E(0xF06D | (n) << 8)
#define FLDI0(n) E(0xF08D | (n) << 8)
#define FLDI1(n) E(0xF09D | (n) << 8)
#define FLOAT(n) E(0xF02D | (n) << 8)
#define FTRC(m) E(0xF03D | (m) << 8)
#define FLDS(m) E(0xF01D | (m) << 8)
#define FSTS(n) E(0xF00D | (n) << 8)

/* numbers that do not fit into an instruction stand behind the next jump */
static struct { u16 *at; u32 v; } lits[160]; static int nlits;
static void lits_out(void) {
	if (!nlits) return; if ((uintptr_t)o & 2) NOP(); u32 *p = (u32 *)o; int n = 0;
	for (int i = 0; i < nlits; i++) { int k = 0; while (k < n && p[k] != lits[i].v) k++; if (k == n) p[n++] = lits[i].v; int d = ((uintptr_t)&p[k] - (((uintptr_t)lits[i].at + 4) & ~3)) >> 2; if (d > 255) failed = 2; *lits[i].at |= d & 255; }
	o = (u16 *)(p + n); nlits = 0;
}
static void lits_soon(void) { if (nlits && (o - lits[0].at > 330 || nlits > 120)) { u16 *b = o; E(0xA000); NOP(); lits_out(); *b |= (o - b - 2) & 0xFFF; } }
static void lit(u32 v, int n) { if (nlits == 160) { failed = 2; return; } lits[nlits].at = o; lits[nlits++].v = v; E(0xD000 | n << 8); }
static void number(u32 v, int n) { if ((s32)v >= -128 && (s32)v <= 127) MOVI(v, n); else lit(v, n); }

/* ---- registers of the program */
static void home_ld(int r, int n) { if (r < 17) LD((r - 1) * 4, 14, n); else LD((r - 17) * 4, 13, n); }
static void home_st(int m, int r) { if (r < 17) ST(m, (r - 1) * 4, 14); else ST(m, (r - 17) * 4, 13); }
static int src(int r, int tmp) {                    /* the value in a register of the SH-4; tmp when it has no place of its own */
	u32 b = 1u << r; int h = host[r]; if (r == 0) { MOVI(0, tmp); return tmp; }
	if (h < 0) { if (q.konst & b) number(q.val[r], tmp); else home_ld(r, tmp); return tmp; }
	if (!(q.in & b)) { if (q.konst & b) number(q.val[r], h); else home_ld(r, h); q.in |= b; } return h;
}
static int dst(int r) { q.konst &= ~(1u << r); if (q.t_reg == r) q.t_reg = -1; return host[r] < 0 ? 1 : host[r]; }
static void done(int r, int d) { u32 b = 1u << r; if (host[r] < 0) { home_st(d, r); q.dirty &= ~b; } else { q.in |= b; q.dirty |= b; ever |= b; } }
static void known(int r, u32 v) { if (!r) return; u32 b = 1u << r; if (q.konst & b && q.val[r] == v) return; q.konst |= b; q.val[r] = v; q.in &= ~b; q.dirty |= b; ever |= b; if (q.t_reg == r) q.t_reg = -1; }
#define ISK(r) (q.konst >> (r) & 1)
static void f_ld(int f, int n) { int d = f * 4 - C_LOW; if (d < -128) { MOVI(-128, 0); ADDI(d + 128, 0); } else MOVI(d, 0); FLDX(14, n); }
static void f_st(int m, int f) { int d = f * 4 - C_LOW; if (d < -128) { MOVI(-128, 0); ADDI(d + 128, 0); } else MOVI(d, 0); FSTX(m, 14); }
static int fsrc(int f, int tmp) { int h = fhost[f]; if (h < 0) { f_ld(f, tmp); return tmp; } if (!(q.fin >> f & 1)) { f_ld(f, h); q.fin |= 1u << f; } return h; }
static int fdst(int f) { return fhost[f] < 0 ? 0 : fhost[f]; }
static void fdone(int f, int d) { if (fhost[f] < 0) f_st(d, f); else { q.fin |= 1u << f; q.fdirty |= 1u << f; fever |= 1u << f; } }
static void other_ld(int at, int n) { MOVI(at - C_HIGH, 0); LDX(13, n); }
static void other_st(int m, int at) { MOVI(at - C_HIGH, 0); STX(m, 13); }
static void t_gone(void) { q.t_reg = -1; if (q.fcc) { MOVT(1); other_st(1, C_FCC); q.fcc = 0; } }
static void mac_home(void) { if (q.mac == 1) { STSL(1); ST(1, C_LO - C_HIGH, 13); STSH(1); other_st(1, C_HI); q.mac = 2; } }
static void pfx_home(void) { if (q.pfx == 2) { lit((u32)(uintptr_t)&cpu.vs, 2); number(q.vs, 1); ST(1, 0, 2); number(q.vt, 1); ST(1, 4, 2); number(q.vd, 1); ST(1, 8, 2); q.pfx = 1; } }
static void home_all(u32 which, u32 fwhich) {       /* memory has the true values */
	u32 m = q.dirty & which; while (m) { int r = __builtin_ctz(m); m &= m - 1; if (q.in >> r & 1) home_st(host[r], r); else { number(q.val[r], 1); home_st(1, r); } q.dirty &= ~(1u << r); }
	m = q.fdirty & fwhich; while (m) { int f = __builtin_ctz(m); m &= m - 1; f_st(fhost[f], f); q.fdirty &= ~(1u << f); }
}
static void home_everything(void) { if (q.fcc) t_gone(); mac_home(); pfx_home(); home_all(~0u, ~0u); }

static u32 op_sum(u32 pc, int n) { u32 h = n; for (int i = 0; i < n; i++) h = (h << 7 | h >> 25) * 5 + M32(pc + i * 4); return h; }
static int fcc_dead(u32 pc) { for (int i = 0; i < 10; i++, pc += 4) { if (!good(pc)) return 0; u32 op = M32(pc), h = op >> 26; if (h == 17 && (op >> 21 & 31) == 16 && (op & 63) >= 48) return 1; if (h == 3 || (h == 0 && (op & 63) == 8)) return 1; if (h == 2 || (h >= 4 && h < 8) || h == 1 || (h == 0 && (op & 63) == 9) || (h >= 20 && h < 24) || ((h == 17 || h == 18) && (op >> 21 & 31) == 8)) return 0; } return 0; }

/* nobody looks at lo and hi any more: new ones come first, or a call or a return, behind which they are anything */
int jit_strict;                                     /* for the test: the same even where no compiler would look */
static int mac_dead(u32 pc) { for (int i = 0; i < 16; i++, pc += 4) { if (!good(pc)) return 0; u32 op = M32(pc), h = op >> 26, k = op & 63; if (h == 0 && k >= 24 && k < 28) return 1; if (h == 0 && ((k >= 16 && k < 20) || k == 28 || k == 29 || k == 46 || k == 47)) return 0; if (h == 3 || op == 0x03E00008) { if (jit_strict) return 0; op = M32(pc + 4); return !(op >> 26 == 0 && (op & 63) >= 16 && (op & 63) < 48 && ((op & 63) < 32 || (op & 63) > 45)); } if (h == 2 || h == 1 || (h >= 4 && h < 8) || (h == 0 && (k == 8 || k == 9 || k == 12)) || (h >= 20 && h < 24) || ((h == 17 || h == 18) && (op >> 21 & 31) == 8) || h == 28) return 0; } return 0; }
static int writes(u32 op);
/* registers that get a new value at this place before anybody has looked at the old one */
static u32 dead_at(u32 pc, u32 *fdead) {
	u32 live = 1, dead = 0, fl = 0, fd_ = 0; int slot = 0;
	for (int i = 0; i < 24; i++, pc += 4) {
		if (!good(pc)) break; u32 op = M32(pc), h = op >> 26, s = op >> 21 & 31, t = op >> 16 & 31, d = op >> 11 & 31, a = op >> 6 & 31, k = op & 63, u = 1u << s | 1u << t, fu = 0, fw = 0; int w = 0, jump = 0;
		if (h == 0) { if (k == 12 || k == 13) break; if (k == 8 || k == 9) { jump = 1; w = k == 9 ? d : 0; } else w = writes(op); if (k == 10 || k == 11) u |= 1u << d; }
		else if (h >= 8 && h < 16) { u = 1u << s; w = t; }
		else if (h == 32 || h == 33 || h == 35 || h == 36 || h == 37) { u = 1u << s; w = t; }
		else if (h == 40 || h == 41 || h == 43 || h == 34 || h == 38 || h == 42 || h == 46 || h == 47) ;
		else if (h == 49) { u = 1u << s; fw = 1u << t; } else if (h == 57) { u = 1u << s; fu = 1u << t; }
		else if (h == 17 && s == 0) { u = 0; w = t; fu = 1u << d; } else if (h == 17 && s == 4) fw = 1u << d; else if (h == 17 && (s == 16 || s == 20)) { u = 0; fu = 1u << d | (s == 16 ? 1u << t : 0); fw = k < 48 ? 1u << a : 0; }
		else if (h == 31 && (k == 0 || k == 4)) { u = 1u << s | (k == 4 ? 1u << t : 0); w = t; } else if (h == 31 && k == 32) w = d;
		else if (h == 2) { u = 0; jump = 1; } else if (h == 3) { u = 0; w = 31; jump = 1; } else if (h == 1 || h == 4 || h == 5 || h == 6 || h == 7 || (h == 17 && s == 8)) { if (h == 17) u = 0; else if (h == 1) { if (t & 16) break; u = 1u << s; } jump = 1; if (h == 17 ? t & 2 : h == 1 ? t & 2 : 0) jump = 2; } else if (h >= 20 && h < 24) jump = 2;
		else break;
		live |= u & ~dead; fl |= fu & ~fd_; dead |= w > 0 && w < 32 ? 1u << w & ~live : 0; fd_ |= fw & ~fl; if (slot || jump == 2) break; slot = jump;
	}
	*fdead = fd_; return dead;
}

/* ---- ways out */
static void count(int n) { while (n > 127) { ADDI(-127, 12); n -= 127; } if (n) ADDI(-n, 12); }
static void leave_to(u32 pc, int n, int back) {
	if (q.fcc && fcc_dead(pc)) q.fcc = 0; if (q.mac == 1 && mac_dead(pc)) q.mac = 0; u32 f, d_ = dead_at(pc, &f); q.dirty &= ~d_; q.fdirty &= ~f; home_everything(); count(n); u16 *a = o; E(0xC700); E(0x6102); if (back) { CMPPL(12); BT(0); LD(8, 0, 1); } JMP(1); NOP(); lits_out(); if ((uintptr_t)o & 2) NOP();
	int d = ((uintptr_t)o - (((uintptr_t)a + 4) & ~3)) >> 2; if (d > 255) failed = 2; *a |= d & 255; u32 *p = (u32 *)o; p[0] = (u32)(uintptr_t)jit_unlinked; p[1] = pc; p[2] = (u32)(uintptr_t)jit_out; o += back ? 6 : 4;
}
static void jump_to(const void *f) { lit((u32)(uintptr_t)f, 1); JMP(1); NOP(); lits_out(); }
static void call(const void *f) {
#ifdef __linux__
	lit((u32)(uintptr_t)f, 2); lit((u32)(uintptr_t)jit_call, 0); JSR(0); NOP();
#else
	lit((u32)(uintptr_t)f, 2); JSR(2); NOP();
#endif
}
static void one_half(u32 op, const void *f, int write);
static void op_in_c(u32 op) { home_everything(); q.mac = 0; number(op, 4); call(cpu_op); q.in = q.fin = q.konst = 0; q.t_reg = -1; q.r3 = 0; jit_stats.opcalls++; }
/* a call of a function this machine has itself, see native.c: what it gets goes to memory, and what comes out is there */
extern u8 jit_add[], jit_sub[], jit_mul[], jit_div[], jit_cmp[], jit_cmpg[], jit_extend[], jit_trunc[], jit_fromint[], jit_toint[], jit_touint[];
static void native(int what) {
	if (what == N_VERTEX) { home_everything(); q.mac = 0; call(native_vertex); q.in = q.fin = q.konst = 0; q.t_reg = -1; q.r3 = 0; TST(0, 0); return; }
	if (what >= N_COPY) { home_everything(); q.mac = 0; call(what == N_COPY ? native_copy : what == N_FILL ? native_fill : native_matrix); q.in = q.fin = q.konst = 0; q.t_reg = -1; q.r3 = 0; return; }
	static const void *const f[N_LAST] = { NULL, jit_add, jit_sub, jit_mul, jit_div, jit_cmp, jit_cmpg, jit_extend, jit_trunc, jit_fromint, jit_toint, jit_touint };
	static const u8 takes[N_LAST] = { 0, 15, 15, 15, 15, 15, 15, 0, 3, 1, 3, 3 }, gives[N_LAST] = { 0, 3, 3, 3, 3, 1, 1, 3, 0, 3, 1, 1 };
	t_gone(); home_all((u32)takes[what] << 4, what == N_EXTEND ? 1u << 12 : 0); lit((u32)(uintptr_t)f[what], 1); JSR(1); NOP(); q.r3 = 0;
	u32 b = (u32)gives[what] << 2; q.in &= ~b; q.dirty &= ~b; q.konst &= ~b; if (what == N_TRUNC) { q.fin &= ~1u; q.fdirty &= ~1u; }
}
/* to where a loop begins: its registers have to be as they were there */
static void mac_load(void) { LD(C_LO - C_HIGH, 13, 1); LDSL(1); other_ld(C_HI, 1); LDSH(1); q.mac = 1; }
static void to_head(void) {
	t_gone(); if (!head.mac) { mac_home(); q.mac = 0; } else if (!q.mac) mac_load(); pfx_home(); home_all(~head.dirty, ~head.fdirty);
	for (int r = 1; r < 32; r++) if (head.in >> r & 1) { if (!(q.in >> r & 1)) src(r, 1); } for (int f = 0; f < 32; f++) if (head.fin >> f & 1 && !(q.fin >> f & 1)) fsrc(f, 0);
}

/* ---- instructions */
#define rs (op >> 21 & 31)
#define rt (op >> 16 & 31)
#define rd (op >> 11 & 31)
#define sa (op >> 6 & 31)
#define fs rd
#define ft rt
#define fd sa
#define imm ((s16)op)
static void shift_left(int n, int d) { switch (n) { case 0: return; case 1: SHLL(d); return; case 2: SHLL2(d); return; case 3: SHLL2(d); SHLL(d); return; case 4: SHLL2(d); SHLL2(d); return; case 8: SHLL8(d); return; case 10: SHLL8(d); SHLL2(d); return; case 16: SHLL16(d); return; case 18: SHLL16(d); SHLL2(d); return; case 24: SHLL16(d); SHLL8(d); return; } MOVI(n, 0); SHLD(0, d); }
static void shift_right(int n, int d) { switch (n) { case 0: return; case 1: SHLR(d); return; case 2: SHLR2(d); return; case 3: SHLR2(d); SHLR(d); return; case 4: SHLR2(d); SHLR2(d); return; case 8: SHLR8(d); return; case 10: SHLR8(d); SHLR2(d); return; case 16: SHLR16(d); return; case 18: SHLR16(d); SHLR2(d); return; case 24: SHLR16(d); SHLR8(d); return; } MOVI(-n, 0); SHLD(0, d); }
/* may T keep what it has? */
static int keeps_t(u32 op) {
	switch (op >> 26) {
	case 0: switch (op & 63) { case 0: return (sa != 1 && sa != 3) || !op; case 33: case 32: case 35: case 34: case 36: case 37: case 38: case 39: case 16: case 18: case 24: case 25: return 1; } return 0;
	case 8: case 9: case 12: case 13: case 14: case 15: case 32: case 33: case 35: case 36: case 37: case 40: case 41: case 43: case 49: case 57: case 47: return 1;
	case 17: return rs == 0 || rs == 4 || rs == 20 || (rs == 16 && ((op & 63) < 8 || (op & 63) == 13 || (op & 63) >= 48));
	}
	return 0;
}
static int base_of(int r, s32 k, int *off) {        /* a register that points near; what is still to be added */
	if (!r || ISK(r)) {
		u32 a = (r ? q.val[r] : 0) + k; if (q.r3 && a - q.r3k <= 60) { *off = a - q.r3k; return 3; }
		if (q.r3 && a - q.r3k + 128 < 256) { ADDI(a - q.r3k, 3); } else number(a, 3); q.r3 = 1; q.r3k = a; *off = 0; return 3;
	}
	*off = k; return src(r, 1);
}
static void load(u32 op, int size, int sign) {      /* size 0 1 2 */
	int off, b = base_of(rs, imm, &off); if (!rt) return; int d = dst(rt);
	if (size == 2) { if (!off) NM(0x6002, d, b); else if (off > 0 && off <= 60 && !(off & 3)) LD(off, b, d); else { number(off, 0); LDX(b, d); } }
	else { if (!off) NM(0x6000 | size, d, b); else { number(off, 0); NM(0x000C | size, d, b); } if (!sign) { if (size) EXTUW(d, d); else EXTUB(d, d); } }
	done(rt, d);
}
static void store(u32 op, int size) {
	int off, b = base_of(rs, imm, &off), v = rt && !ISK(rt) && host[rt] < 0 ? (home_ld(rt, 2), 2) : src(rt, 2);
	if (!off) NM(0x2000 | size, b, v); else if (size == 2 && off > 0 && off <= 60 && !(off & 3)) ST(v, off, b); else { number(off, 0); NM(0x0004 | size, b, v); }
}
static void two(u32 op, int k) {                    /* rd = rs k rt */
	if (!rd) return; int s = rs, t = rt; u32 a = s ? q.val[s] : 0, b = t ? q.val[t] : 0;
	if ((!s || ISK(s)) && (!t || ISK(t))) { known(rd, k == 33 ? a + b : k == 35 ? a - b : k == 36 ? a & b : k == 37 ? a | b : k == 38 ? a ^ b : ~(a | b)); return; }
	if (k == 33 && (!s || (ISK(s) && a + 128 < 256))) { int x = s; s = t; t = x; b = a; } if (k == 35 && ISK(t) && t && b + 127 < 256) { k = 33; b = -b; }
	if ((k == 33 || k == 35 || k == 37 || k == 38) && !t) { if (rd == s) return; int S = src(s, 1), d = dst(rd); if (d != S) MOV(S, d); done(rd, d); return; }
	if ((k == 37 || k == 38) && !s) { if (rd == t) return; int S = src(t, 1), d = dst(rd); if (d != S) MOV(S, d); done(rd, d); return; }
	if (k == 33 && (q.konst >> t & 1) && b + 128 < 256) { int S = src(s, 1), d = dst(rd); if (d != S) MOV(S, d); ADDI(b, d); done(rd, d); return; }
	if (k == 39 && (!t || !s)) { int S = src(t ? t : s, 1), d = dst(rd); NOT(S, d); done(rd, d); return; } if (k == 35 && !s) { int S = src(t, 1), d = dst(rd); NEG(S, d); done(rd, d); return; }
	int S = src(s, 1), T = src(t, 2), d = dst(rd), e = d; if (k == 35 && d == T && S != T) e = 0;
	if (e == T && e != S) { int x = S; S = T; T = x; } if (e != S) MOV(S, e);
	switch (k) { case 33: ADD(T, e); break; case 35: SUB(T, e); break; case 36: AND(T, e); break; case 37: OR(T, e); break; case 38: XOR(T, e); break; case 39: OR(T, e); NOT(e, e); break; }
	if (e != d) MOV(e, d); done(rd, d);
}
static void logic(u32 op, int k, u32 b) {           /* rt = rs k number: 12 and, 13 or, 14 xor */
	if (!rt) return; if (!rs || ISK(rs)) { u32 a = rs ? q.val[rs] : 0; known(rt, k == 12 ? a & b : k == 13 ? a | b : a ^ b); return; } if (k == 12 && !b) { known(rt, 0); return; }
	int S = src(rs, 1), d = dst(rt); if (k == 12 && b == 255) EXTUB(S, d); else if (k == 12 && b == 0xFFFF) EXTUW(S, d); else if (k != 12 && !b) { if (d != S) MOV(S, d); }
	else if (b < 256) { MOV(S, 0); if (k == 12) ANDI0(b); else if (k == 13) ORI0(b); else XORI0(b); MOV(0, d); } else { if (d != S) MOV(S, d); number(b, 0); if (k == 12) AND(0, d); else if (k == 13) OR(0, d); else XOR(0, d); } done(rt, d);
}
static void less(int r, int s, int t, u32 k, int with_k, int sign) {        /* r = s < t (or k) */
	if (!r) return; if ((!s || ISK(s)) && (with_k || !t || ISK(t))) { u32 a = s ? q.val[s] : 0, b = with_k ? k : t ? q.val[t] : 0; known(r, sign ? (s32)a < (s32)b : a < b); return; }
	if (with_k && k == 0 && sign) { int S = src(s, 1), d = dst(r); if (d != S) MOV(S, d); SHLL(d); MOVT(d); done(r, d); q.t_reg = r; return; }
	if (with_k && k == 1 && !sign) { int S = src(s, 1); TST(S, S); } else if (!with_k && !s && !sign) { int T = src(t, 2); TST(T, T); MOVT(0); XORI0(1); int d = dst(r); MOV(0, d); done(r, d); return; }
	else { int S = src(s, 1), T; if (with_k) { number(k, 2); T = 2; } else T = src(t, 2); if (sign) CMPGT(S, T); else CMPHI(S, T); }
	int d = dst(r); MOVT(d); done(r, d); q.t_reg = r;
}
static void fpu(u32 op) {
	int S, T, d;
	switch (rs) {
	case 0: if (!rt) return; S = fsrc(fs, 0); FLDS(S); d = dst(rt); STSF(d); done(rt, d); return;
	case 4: S = src(rt, 1); LDSF(S); d = fdst(fs); FSTS(d); fdone(fs, d); return;
	case 2: case 6: op_in_c(op); return;
	case 20: if ((op & 63) != 32) return; S = fsrc(fs, 0); FLDS(S); d = fdst(fd); FLOAT(d); fdone(fd, d); return;
	case 16: break;
	default: op_in_c(op); return;
	}
	switch (op & 63) {
	case 0: case 2: S = fsrc(fs, 0); T = fsrc(ft, 1); d = fdst(fd); if (d == T && d != S) { int x = S; S = T; T = x; } if (d != S) FMOV(S, d); if (op & 63) FMUL(T, d); else FADD(T, d); fdone(fd, d); return;
	case 1: case 3: { S = fsrc(fs, 0); T = fsrc(ft, 1); d = fdst(fd); int e = d == T && S != T ? 2 : d; if (e != S) FMOV(S, e); if ((op & 63) == 1) FSUB(T, e); else FDIV(T, e); if (e != d) FMOV(e, d); fdone(fd, d); return; }
	case 4: case 5: case 6: case 7: S = fsrc(fs, 0); d = fdst(fd); if (d != S) FMOV(S, d); if ((op & 63) == 4) FSQRT(d); else if ((op & 63) == 5) FABS(d); else if ((op & 63) == 7) FNEG(d); fdone(fd, d); return;
	case 13: S = fsrc(fs, 0); FTRC(S); d = fdst(fd); FSTS(d); fdone(fd, d); return;
	case 12: case 14: case 15: case 36: op_in_c(op); return;
	}
	if ((op & 63) < 48) { op_in_c(op); return; }
	q.t_reg = -1; q.fcc = 0;
	switch (op & 7) {                               /* un: as if it was not; numbers that are none are rare */
	case 0: case 1: CLRT(); if (op & 1) { S = fsrc(fs, 0); T = fsrc(ft, 1); q.fcc = 0; op_in_c(op); return; } break;
	case 2: case 3: S = fsrc(fs, 0); T = fsrc(ft, 1); FCMPEQ(S, T); break;
	case 4: case 5: S = fsrc(fs, 0); T = fsrc(ft, 1); FCMPGT(S, T); break;
	case 6: case 7: S = fsrc(fs, 0); T = fsrc(ft, 1); FCMPGT(S, T); BT(0); FCMPEQ(S, T); break;
	}
	q.fcc = 1;
}
/* ---- VFPU */
#include "jit_vfpu.h"

static void plain(u32 op) {
	if (!op) return; if (!keeps_t(op)) t_gone(); int d, S, T;
	switch (op >> 26) {
	case 0:
		switch (op & 63) {
		case 0: case 2: case 3: {
			if (!rd) return; int k = op & 63, n = sa; if (k == 2 && op & 1 << 21) { S = src(rt, 1); d = dst(rd); if (d != S) MOV(S, d); if (n == 16) SWAPW(d, d); else if (n <= 4) while (n--) ROTR(d); else if (n >= 28) for (; n < 32; n++) ROTL(d); else { MOV(d, 2); shift_right(n, d); shift_left(32 - n, 2); OR(2, d); } done(rd, d); return; }
			if (!rt || ISK(rt)) { u32 v = rt ? q.val[rt] : 0; known(rd, k == 0 ? v << n : k == 2 ? v >> n : (u32)((s32)v >> n)); return; }
			S = src(rt, 1); d = dst(rd); if (k == 3 && n == 16) { SWAPW(S, d); EXTSW(d, d); } else if (k == 2 && n == 16) { if (d != S) MOV(S, d); SHLR16(d); } else if (k == 3 && n == 24) { if (d != S) MOV(S, d); SHLR16(d); SHLR8(d); EXTSB(d, d); } else { if (d != S) MOV(S, d); if (k == 0) shift_left(n, d); else if (k == 2) shift_right(n, d); else if (n && n <= 2) while (n--) SHAR(d); else if (n) { MOVI(-n, 0); SHAD(0, d); } } done(rd, d); return; }
		case 4: case 6: case 7: {
			if (!rd) return; if (op & 64 && (op & 63) == 6) { op_in_c(op); return; } T = src(rs, 2); S = src(rt, 1); MOV(T, 0); ANDI0(31); if ((op & 63) != 4) NEG(0, 0); d = dst(rd); if (d != S) MOV(S, d); if ((op & 63) == 7) SHAD(0, d); else SHLD(0, d); done(rd, d); return; }
		case 10: case 11: if (!rd || rd == rs) return; T = src(rt, 2); S = src(rs, 1); { int D = src(rd, 0); TST(T, T); if ((op & 63) == 10) BF(0); else BT(0); MOV(S, D); dst(rd); done(rd, D); } return;
		case 16: if (!rd) return; d = dst(rd); if (q.mac) STSH(d); else other_ld(C_HI, d); done(rd, d); return; case 18: if (!rd) return; d = dst(rd); if (q.mac) STSL(d); else LD(C_LO - C_HIGH, 13, d); done(rd, d); return;
		case 17: mac_home(); q.mac = 0; S = src(rs, 1); other_st(S, C_HI); return; case 19: mac_home(); q.mac = 0; S = src(rs, 1); ST(S, C_LO - C_HIGH, 13); return;
		case 24: case 25: S = src(rs, 1); T = src(rt, 2); if (op & 1) DMULU(S, T); else DMULS(S, T); q.mac = 1; return;
		case 26: case 27: S = src(rs, 1); if (S != 1) MOV(S, 1); T = src(rt, 2); if (T != 2) MOV(T, 2); lit((u32)(uintptr_t)(op & 1 ? jit_divu : jit_divs), 0); JSR(0); NOP(); q.r3 = 0; q.mac = 1; return;
		case 28: case 29: case 46: case 47: {
			mac_home(); S = src(rs, 1); T = src(rt, 2); if (op & 1) DMULU(S, T); else DMULS(S, T); int minus = (op & 63) > 40; STSL(1); LD(C_LO - C_HIGH, 13, 2); CLRT(); if (minus) SUBC(1, 2); else ADDC(1, 2); LDSL(2); STSH(1); other_ld(C_HI, 2); if (minus) SUBC(1, 2); else ADDC(1, 2); LDSH(2); q.mac = 1; return; }
		case 32: case 33: two(op, 33); return; case 34: case 35: two(op, 35); return; case 36: case 37: case 38: case 39: two(op, op & 63); return;
		case 42: less(rd, rs, rt, 0, 0, 1); return; case 43: less(rd, rs, rt, 0, 0, 0); return;
		case 44: case 45: if (!rd) return; S = src(rs, 1); T = src(rt, 2); if ((op & 63) == 44) CMPGT(S, T); else CMPGT(T, S); d = dst(rd); if (d == T) { BT(0); MOV(S, d); } else { if (d != S) { MOV(S, d); } BF(0); MOV(T, d); } done(rd, d); return;
		case 13: case 15: return;
		}
		op_in_c(op); return;
	case 8: case 9: { if (!rt) return; u32 k = imm; if (!rs || ISK(rs)) { known(rt, (rs ? q.val[rs] : 0) + k); return; } S = src(rs, 1); d = dst(rt); if ((s32)k >= -128 && (s32)k <= 127) { if (d != S) MOV(S, d); if (k) ADDI(k, d); } else if (d == S) { number(k, 0); ADD(0, d); } else { number(k, d == S ? 0 : d); ADD(S, d); } done(rt, d); return; }
	case 10: less(rt, rs, 0, imm, 1, 1); return; case 11: less(rt, rs, 0, imm, 1, 0); return;
	case 12: case 13: case 14: logic(op, op >> 26, (u16)op); return; case 15: known(rt, op << 16); return;
	case 17: fpu(op); return;
	case 28: case 16: op_in_c(op); return;
	case 31:
		switch (op & 63) {
		case 0: {
			if (!rt) return; int n = rd + 1; u32 mask = n >= 32 ? ~0u : (1u << n) - 1; if (!rs || ISK(rs)) { known(rt, (rs ? q.val[rs] : 0) >> sa & mask); return; }
			S = src(rs, 1); d = dst(rt); if (sa == 0 && n == 8) EXTUB(S, d); else if (sa == 0 && n == 16) EXTUW(S, d); else if (sa == 8 && n == 8) { SWAPB(S, d); EXTUB(d, d); }
			else { if (d != S) MOV(S, d); shift_right(sa, d); if (sa + n < 32) { if (n == 8) EXTUB(d, d); else if (n == 16) EXTUW(d, d); else if (n < 8) { MOVI(mask, 0); AND(0, d); } else { number(mask, 0); AND(0, d); } } } done(rt, d); return; }
		case 4: {
			if (!rt) return; int n = (int)rd - (int)sa + 1; if (n < 1) return; u32 mask = n >= 32 ? ~0u : (1u << n) - 1; if (rs) { S = src(rs, 1); MOV(S, 2); } else MOVI(0, 2);
			if (sa + n < 32) { if (n == 8) EXTUB(2, 2); else if (n == 16) EXTUW(2, 2); else { number(mask, 0); AND(0, 2); } } shift_left(sa, 2); int D = src(rt, 1); number(~(mask << sa), 0); AND(0, D); OR(2, D); dst(rt); done(rt, D); return; }
		case 32:
			if (!rd) return; switch (sa) { case 16: S = src(rt, 1); d = dst(rd); EXTSB(S, d); break; case 24: S = src(rt, 1); d = dst(rd); EXTSW(S, d); break; case 2: S = src(rt, 1); d = dst(rd); SWAPB(S, d); SWAPW(d, d); SWAPB(d, d); SWAPW(d, d); break; case 3: S = src(rt, 1); d = dst(rd); SWAPB(S, d); SWAPW(d, d); SWAPB(d, d); break; default: op_in_c(op); return; }
			done(rd, d); return;
		}
		op_in_c(op); return;
	case 32: load(op, 0, 1); return; case 33: load(op, 1, 1); return; case 35: load(op, 2, 1); return; case 36: load(op, 0, 0); return; case 37: load(op, 1, 0); return;
	case 34: one_half(op, jit_lwl, 0); return; case 38: one_half(op, jit_lwr, 0); return; case 42: one_half(op, jit_swl, 1); return; case 46: one_half(op, jit_swr, 1); return;
	case 40: store(op, 0); return; case 41: store(op, 1); return; case 43: store(op, 2); return; case 47: return;
	case 49: { int off, b = base_of(rs, imm, &off); d = fhost[ft] < 0 ? 0 : fhost[ft]; if (!off) FLD(b, d); else { number(off, 0); FLDX(b, d); } fdone(ft, d); return; }
	case 57: { int off; S = fsrc(ft, 0); int b = base_of(rs, imm, &off); if (!off) FST(S, b); else { number(off, 0); FSTX(S, b); } return; }
	case 18: case 24: case 25: case 27: case 50: case 52: case 53: case 54: case 55: case 58: case 60: case 61: case 62: case 63: vfpu(op); return;
	}
	op_in_c(op);
}

/* lwl and lwr, or swl and swr: a word that lies anywhere */
static int in_halves(u32 op, u32 next) {
	int h = op >> 26, k = next >> 26, b = rs, t = rt; if (!((h == 34 && k == 38) || (h == 38 && k == 34) || (h == 42 && k == 46) || (h == 46 && k == 42)) || ((op ^ next) >> 16 & 1023) || !t) return 0;
	int left = h == 34 || h == 42 ? (s16)op : (s16)next, right = h == 34 || h == 42 ? (s16)next : (s16)op; if (left != right + 3 || (h < 40 && b == t)) return 0;
	t_gone(); if (h > 40) { int T = src(t, 2); if (T != 2) MOV(T, 2); } int S = src(b, 1); if (right + 128u < 256) { MOV(S, 0); if (right) ADDI(right, 0); } else { number(right, 0); ADD(S, 0); }
	lit((u32)(uintptr_t)(h < 40 ? jit_word_from : jit_word_to), 1); JSR(1); NOP(); if (h < 40) { q.r3 = 0; int d = dst(t); MOV(0, d); done(t, d); } return 1;
}

/* and when something else stands between them */
static void one_half(u32 op, const void *f, int write) {
	int b = rs, t = rt, k = (s16)op; t_gone(); if (t) { int T = src(t, 2); if (T != 2) MOV(T, 2); } else MOVI(0, 2); if (!b) number(k, 0); else { int S = src(b, 1); if (k + 128u < 256) { MOV(S, 0); if (k) ADDI(k, 0); } else { number(k, 0); ADD(S, 0); } }
	lit((u32)(uintptr_t)f, 1); JSR(1); NOP(); q.r3 = 0; if (!write && t) { int d = dst(t); MOV(0, d); done(t, d); }
}

/* ---- jumps. 1: it is taken when T is set; 0: when it is not; 2: always; 3: never */
static int condition(u32 op) {
	int h = op >> 26;
	if (h == 17) { int k = rt & 1; if (!q.fcc) { other_ld(C_FCC, 1); q.t_reg = -1; TST(1, 1); return !k; } return k; }
	if (h == 18) { t_gone(); pfx_home(); lit((u32)(uintptr_t)&cpu.vcc, 1); E(0x6012); E(0xC800 | 1 << (op >> 18 & 7)); return !(op >> 16 & 1); }
	if (h == 4 || h == 5 || h == 20 || h == 21) {
		int eq = !(h & 1), s = rs, t = rt; if (s == t) return eq ? 2 : 3; if ((!s || ISK(s)) && (!t || ISK(t))) return ((s ? q.val[s] : 0) == (t ? q.val[t] : 0)) == eq ? 2 : 3; if (!s) { s = t; t = 0; }
		if (!t && q.t_reg == s) return !eq; t_gone(); if (!t) { int S = src(s, 1); TST(S, S); return eq; } int S = src(s, 1), T = src(t, 2); CMPEQ(S, T); return eq;
	}
	t_gone(); int k = h == 1 ? rt & 1 : h & 1 ? 2 : 3;      /* 0 <, 1 >=, 2 >, 3 <= */ if (!rs || ISK(rs)) { s32 v = rs ? q.val[rs] : 0; return (k == 0 ? v < 0 : k == 1 ? v >= 0 : k == 2 ? v > 0 : v <= 0) ? 2 : 3; }
	int S = src(rs, 1); if (k < 2) { CMPPZ(S); return k; } CMPPL(S); return k == 2;
}
static int writes(u32 op) {                         /* register the instruction changes, 0: none, 32: who knows */
	int h = op >> 26; if (!op) return 0; if (h == 0) { int f = op & 63; return f == 24 || f == 25 || f == 26 || f == 27 || f == 17 || f == 19 || f == 28 || f == 29 || f == 46 || f == 47 ? 0 : rd; } if (h >= 8 && h < 16) return rt; if (h == 17) return rs == 0 || rs == 2 ? rt : rs == 16 && (op & 63) >= 48 ? 32 : 0; if (h == 31) return (op & 63) == 32 ? rd : rt; if (h >= 32 && h < 39) return rt; if (h == 40 || h == 41 || h == 43 || h == 42 || h == 46 || h == 49 || h == 57 || h == 47) return 0; return 32;
}
static void way_out(int sense, u32 delay, int has_delay, u32 to, u32 pc, int n) {      /* if T is sense (2: always): to there. Written later */
	if (nways == MOST) { failed = 2; return; } Way *w = &ways[nways]; w->s = q; w->delay = delay; w->has_delay = has_delay; w->to = to; w->pc = pc; w->n = n; w->sense = sense; w->far = far_way[nways]; w->back = to <= pc; w->join = 0; w->at = NULL; nways++;
	if (sense == 2) { w->far = 1; w->from = o; E(0xA000); NOP(); } else if (w->far) { if (sense) BF(1); else BT(1); w->from = o; E(0xA000); NOP(); } else { w->from = o; E(sense ? 0x8900 : 0x8B00); }
}
/* ---- a jump forward that stays in the block. Where both ways meet, all registers have to lie in the same places */
static void become(const State *m) {                /* from q to this state */
	if (!m->fcc) t_gone(); q.t_reg = -1; if (q.mac == 1 && m->mac != 1) mac_home(); q.mac = m->mac; if (q.pfx == 2 && m->pfx != 2) pfx_home(); q.pfx = m->pfx;
	home_all(~m->dirty, ~m->fdirty); u32 b = m->in & ~q.in; while (b) { int r = __builtin_ctz(b); b &= b - 1; src(r, 1); } b = m->fin & ~q.fin; while (b) { int f = __builtin_ctz(b); b &= b - 1; fsrc(f, 0); }
}
static void meet(State *m, const State *s) {        /* m: what is true for it and for s */
	u32 k = m->konst & s->konst, x = k; while (x) { int r = __builtin_ctz(x); x &= x - 1; if (m->val[r] != s->val[r]) k &= ~(1u << r); }
	u32 in = m->in & s->in; for (int r = 1; r < 32; r++) { u32 b = 1u << r; if (host[r] >= 0 && !(k & b) && !(in & b) && ((m->in | m->konst | s->in) & b)) in |= b; }
	m->dirty = (m->dirty | s->dirty) & (in | k); m->in = in; m->konst = k; m->fin |= s->fin; m->fdirty |= s->fdirty;
	m->mac = m->mac == s->mac ? m->mac : m->mac && s->mac ? 2 : 0; if (m->pfx != s->pfx || (m->pfx && (m->vs != s->vs || m->vt != s->vt || m->vd != s->vd))) m->pfx = 0; if (m->r3 != s->r3 || m->r3k != s->r3k) m->r3 = 0;
}
static void join(int i, u32 pc) {
	int dead = fcc_dead(pc); if (dead) q.fcc = 0; State m = q; m.fcc = 0; m.t_reg = -1; for (int k = 0; k < nways; k++) if (ways[k].join == i) meet(&m, &ways[k].after);
	become(&m); m.fcc = 0; u16 *here = o; int l = nlits;
	for (int k = 0; k < nways; k++) {
		Way *w = &ways[k]; if (w->join != i) continue; int d = here - w->from - 2; q = w->s; if (w->has_delay) plain(w->delay); if (dead) q.fcc = 0; become(&m); int none = o == here; o = here; nlits = l;
		if (none && (w->far ? d <= 2040 : d <= 127)) { *w->from |= d & (w->far ? 0xFFF : 255); w->join = -1; } else { if (dead) w->s.fcc = 0; w->at = here; w->after = m; }
	}
	q = m;
}
static void ways_write(void) {
	for (int i = 0; i < nways; i++) {
		Way *w = &ways[i]; if (w->join < 0) continue; lits_soon(); int d = o - w->from - 2; if (w->far) { if (d > 2040) failed = 2; *w->from |= d & 0xFFF; } else { if (d > 127) { far_way[i] = 1; if (!failed) failed = 1; } *w->from |= d & 255; }
		q = w->s; if (w->has_delay) plain(w->delay); if (w->join) { become(&w->after); d = w->at - o - 2; if (d < -2040) failed = 2; E(0xA000 | (d & 0xFFF)); NOP(); continue; } leave_to(w->to, w->n, w->back);
	}
}

/* ---- which instructions belong to a block */
static int is_branch(u32 op) { int h = op >> 26; return (h == 1 && (op >> 16 & 31) < 20) || (h >= 4 && h < 8) || (h >= 20 && h < 24) || ((h == 17 || h == 18) && rs == 8); }
static int is_jump(u32 op) { int h = op >> 26; return h == 2 || h == 3 || (h == 0 && ((op & 63) == 8 || (op & 63) == 9)) || is_branch(op); }
static int is_sys(u32 op) { return op >> 26 == 0 && (op & 63) == 12; }
static u32 near_of(u32 op, u32 pc) { return pc + 4 + (u32)imm * 4; }
/* a small function without calls and without loops: it becomes a part of those who call it */
static int leaf(u32 at, int most) { for (int i = 0; i < most; i++, at += 4) { if (!good(at)) return 0; u32 op = M32(at); if (op == 0x03E00008) { u32 d = M32(at + 4); return !is_jump(d) && !is_sys(d) ? i + 2 : 0; } int h = op >> 26; if (is_sys(op) || h == 2 || h == 3 || (h == 0 && ((op & 63) == 8 || (op & 63) == 9)) || (h == 1 && rt & 16) || (is_branch(op) && near_of(op, at) <= at)) return 0; if (!is_branch(op) && writes(op) == 31) return 0; } return 0; }
static void collect(u32 start, int most, Block *b) {
	static struct { u32 pc; int n; } part[PARTS]; int parts = 1; u32 back = 0;
	u32 pc = start; nins = 0; loop = 0; part[0].pc = pc; part[0].n = 0; end_kind = K_JUMP;
#define TAKE(k, t) (ins[nins].pc = pc, ins[nins].op = M32(pc), ins[nins].kind = (k), ins[nins].to = (t), nins++, part[parts - 1].n++, pc += 4)
#define GO_ON(k, t) { u32 t_ = (t); TAKE(k, t_); TAKE(K_PLAIN, 0); pc = t_; part[parts].pc = pc; part[parts++].n = 0; continue; }
	while (nins < most && part[parts - 1].n < 60) {
		if (!good(pc)) { end_kind = K_STEP; break; } u32 op = M32(pc);
		if (is_sys(op)) { TAKE(K_SYS, pc + 4); end_kind = K_SYS; goto ready; }
		if (!is_jump(op)) { TAKE(K_PLAIN, 0); continue; }
		u32 delay = M32(pc + 4); int h = op >> 26; if (is_jump(delay) || (is_sys(delay) && !(h == 0))) { end_kind = K_STEP; break; } if (nins + 2 > most) break;
		if (op == 0x03E00008 && back && parts < PARTS) { u32 t = back; back = 0; GO_ON(K_FOLLOW, t); }
		if (h == 0) { TAKE(K_REG, 0); TAKE(K_PLAIN, 0); end_kind = K_REG; goto ready; }
		u32 to = h == 2 || h == 3 ? ((pc + 4) & 0xF0000000) | (op & 0x3FFFFFF) << 2 : near_of(op, pc);
		if (h == 3 || h == 2 || ((h == 4 || h == 20) && rs == rt)) {
			int inside = 0; for (int i = 0; i < nins; i++) inside |= ins[i].pc == to; if (to == start && h != 3) { TAKE(K_LOOP, to); TAKE(K_PLAIN, 0); loop = 1; end_kind = K_LOOP; goto ready; }
			if (h != 3 && !inside && to != pc && to != pc + 4 && parts < PARTS && nins < most / 2 && good(to)) GO_ON(K_FOLLOW, to);
			if (h == 3 && native_at(to) && nins < most - 4) { TAKE(K_NATIVE, to); TAKE(K_PLAIN, 0); continue; }
			if (h == 3 && parts < PARTS - 2 && nins < most * 3 / 4) { int n = leaf(to, 48); if (n && nins + n + 6 < most) { back = pc + 8; GO_ON(K_FOLLOW, to); } }
			TAKE(K_JUMP, to); TAKE(K_PLAIN, 0); end_kind = K_JUMP; end_pc = to; goto ready;
		}
		if (h == 1 && rt & 16) { end_kind = K_STEP; break; }   /* bltzal: nobody uses it */
		if (to == pc + 12 && !(M32(pc + 8) & 0xFC00003F ^ 13) && parts < PARTS) GO_ON(K_GUARD, to);       /* only a division by zero does not jump here */
		if (to == start) { TAKE(K_LOOP, to); loop = 1; } else TAKE(K_COND, to);
		TAKE(K_PLAIN, 0);
	}
	end_pc = pc;
ready:
	b->parts = parts; for (int i = 0; i < parts; i++) b->part[i] = (part[i].pc & 0x0FFFFFFF) >> 2 | (u32)part[i].n << 26;
}
static void use_of(u32 op, int *u, int *f, int n) {        /* only to choose those with a place */
	int h = op >> 26; if (!op) return; if (h == 0) { u[rs] += n; u[rt] += n; u[rd] += n; } else if (h == 17) { if (rs == 0 || rs == 4) { u[rt] += n; f[fs] += n; } else if (rs == 16) { f[fs] += n; f[ft] += n; f[fd] += n; } else if (rs == 20) { f[fs] += n; f[fd] += n; } } else if (h == 49 || h == 57) { u[rs] += n; f[ft] += n; } else if (h == 50 || h == 54 || h == 58 || h == 62 || h == 53 || h == 61) u[rs] += n; else if (h == 18 && rs != 8) u[rt] += n; else if (h == 31) { u[rs] += n; u[rt] += n; u[rd] += (op & 63) == 32 ? n : 0; } else if (h < 48 && h != 2 && h != 3 && h != 18) { u[rs] += n; if (h != 1) u[rt] += n; }
}
static void choose(void) {
	int u[32] = { 0 }, f[32] = { 0 }; int end = -1; for (int i = 0; i < nins; i++) if (ins[i].kind == K_LOOP) end = i + 1; for (int i = 0; i < nins; i++) use_of(ins[i].op, u, f, i <= end ? 8 : 1); memset(host, -1, sizeof host); memset(fhost, -1, sizeof fhost); allocated = fallocated = 0; u[0] = 0;
	int places_ = 12; for (int i = 0; i < nins; i++) { int h = ins[i].op >> 26; if (h == 24 || h == 25 || h == 27 || h == 52 || h == 60) places_ = 4; }
	static const s8 order[8] = { 8, 9, 10, 11, 7, 6, 5, 4 };
	for (int k = 0; k < 8; k++) { int b = 0; for (int r = 1; r < 32; r++) if (u[r] > u[b]) b = r; if (u[b] < 2) break; u[b] = 0; host[b] = order[k]; allocated |= 1u << b; }
	for (int k = 0; k < places_; k++) { int b = -1, m = 0; for (int r = 0; r < 32; r++) if (f[r] > m) m = f[b = r]; if (b < 0) break; f[b] = 0; fhost[b] = 15 - k; fallocated |= 1u << b; }
}
static int ends_early;
static void find_joins(void) {
	for (int i = 0; i < nins; i++) { ins[i].join = ins[i].meets = 0; ins[i].slot = i && !ins[i - 1].slot && ins[i - 1].kind != K_PLAIN && ins[i - 1].kind != K_SYS; }
	if (!no_joins) for (int i = 0; i < nins; i++) if (ins[i].kind == K_COND && ins[i].to > ins[i].pc + 4) for (int k = i + 2; k < nins; k++) if (ins[k].pc == ins[i].to) { if (!ins[k].slot) { ins[k].join = 1; ins[i].meets = k; } break; }
}
static void write_block(u32 start) {
	nlits = nways = 0; failed = 0; ends_early = 0; memset(&q, 0, sizeof q); q.t_reg = -1; q.pfx = good(start - 4) && (M32(start - 4) >> 26) != 55; q.vs = q.vt = 0xE4; u16 *again = NULL;
	if (loop) { for (int r = 1; r < 32; r++) if (allocated >> r & 1) src(r, 1); for (int f = 0; f < 32; f++) if (fallocated >> f & 1) fsrc(f, 0); q.dirty = ever & allocated; q.fdirty = fever & fallocated;
		/* a loop that multiplies: lo and hi stay where they are from one round to the next */
		for (int i = 0; i < nins; i++) if (ins[i].op >> 26 == 0 && (ins[i].op & 63) >= 24 && (ins[i].op & 63) < 28) { if (mac_dead(start)) q.mac = 1; else mac_load(); break; }
		head = q; if ((uintptr_t)o & 2) NOP(); again = o; }
	for (int i = 0; i < nins && !ends_early; i++) {
		u32 op = ins[i].op, pc = ins[i].pc, delay = ins[i + 1].op; int n = i + 2; lits_soon(); if (ins[i].join) join(i, pc);
		switch (ins[i].kind) {
		case K_PLAIN:
			if (i + 1 < nins && ins[i + 1].kind == K_PLAIN && ins[i + 1].pc == pc + 4 && !ins[i + 1].join && (in_halves(op, delay) || v_pair(op, delay))) { i++; break; }
			plain(op); break;
		case K_SYS: home_everything(); number(pc + 4, 1); other_st(1, C_PC); count(i + 1); lit(op >> 6 & 0xFFFFF, 4); jump_to(jit_syscall); return;
		case K_FOLLOW: i++; if (op >> 26 == 3) known(31, pc + 8); plain(delay); break;
		case K_GUARD: {
			i++; int h = op >> 26, likely_ = h >= 20, w = writes(delay); if (!likely_ && delay && w != 32 && !(w && (w == rs || w == rt)) && !(q.t_reg > 0 && (q.t_reg == rs || q.t_reg == rt))) { plain(delay); delay = 0; }
			int c = condition(op); if (c == 3) { if (!likely_) plain(delay); leave_to(pc + 8, n, 0); ends_early = 1; break; } if (c < 2) way_out(!c, likely_ ? 0 : delay, 1, pc + 8, pc, n); plain(delay); break; }
		case K_NATIVE: i++; known(31, pc + 8); plain(delay); { int w = native_at(ins[i - 1].to); native(w); if (w == N_VERTEX) way_out(1, 0, 0, ins[i - 1].to, pc, n); } break;
		case K_JUMP: i++; if (op >> 26 == 3) known(31, pc + 8); plain(delay); leave_to(ins[i - 1].to, n, ins[i - 1].to <= pc); return;
		case K_REG: {
			i++; int to = rs, r = (op & 63) == 9 ? rd : 0, held = 0; if (is_sys(delay)) { int S = src(to, 1); other_st(S, C_PC); if (r) known(r, pc + 8); home_everything(); count(n); lit(delay >> 6 & 0xFFFFF, 4); jump_to(jit_syscall); return; }
			int w = writes(delay); if (w == to || w == 32 || r == to) { int S = src(to, 1); other_st(S, C_HOLD); held = 1; } if (r) known(r, pc + 8); plain(delay); q.fcc = 0; home_everything(); count(n); if (held) other_ld(C_HOLD, 0); else { int S = src(to, 0); if (S) MOV(S, 0); } jump_to(jit_jump); return; }
		case K_LOOP: {
			i++; int h = op >> 26, always = h == 2 || ((h == 4 || h == 20) && rs == rt), likely_ = h >= 20 || ((h == 1 || h == 17 || h == 18) && rt & 2), c = always ? 2 : condition(op); u16 *skip = NULL;
			State was = q; if (c == 3) { if (!likely_) plain(delay); break; } if (c < 2) { if (skip_far) { if (c) BT(1); else BF(1); skip = o; E(0); NOP(); } else { skip = o; E(0); } }
			if (c < 2 || always) was = q; plain(delay); to_head(); count(n); CMPPL(12); int d; { State keep = q; q = head; d = again - o - 2; if (d >= -128) { BT(d); way_out(2, 0, 0, start, pc, 0); } else { way_out(0, 0, 0, start, pc, 0); d = again - o - 2; if (d < -2040) failed = 2; E(0xA000 | (d & 0xFFF)); NOP(); } q = keep; } lits_out();
			if (c == 2) { ends_early = 1; break; } d = o - skip - 2; if (skip_far) *skip = 0xA000 | (d & 0xFFF); else { if (d > 127) { skip_far = 1; if (!failed) failed = 1; } *skip = (c ? 0x8B00 : 0x8900) | (d & 255); } q = was; if (!likely_) plain(delay); break; }
		case K_COND: {
			i++; int h = op >> 26, likely_ = h >= 20 || ((h == 1 || h == 17 || h == 18) && rt & 2), w = writes(delay), after = 0;
			if (!likely_ && delay && w != 32 && !(h < 17 && w && (w == rs || w == rt)) && !(h == 17 && q.fcc) && !(h < 8 && q.t_reg > 0 && (q.t_reg == rs || q.t_reg == rt)) && h != 18) { plain(delay); delay = 0; }
			int c = condition(op); (void)after;
			int k = ins[i - 1].meets; u32 to = ins[i - 1].to;
			if (c == 2) { plain(delay); leave_to(to, n, to <= pc); ends_early = 1; break; } if (c == 3) { if (!likely_) plain(delay); break; }
			way_out(c, delay, 1, to, pc, n);
			if (k && !failed) { Way *w = &ways[nways - 1]; u16 *was = o; int l = nlits; State keep = q; plain(delay); w->after = q; w->join = k; q = keep; o = was; nlits = l; }
			if (!likely_) plain(delay); break; }
		}
	}
	if (ends_early) { for (int i = 0; i < nways; i++) if (ways[i].join > 0 && !ways[i].at) { no_joins = 1; if (failed != 2) failed = 1; find_joins(); return; } return; }
	if (end_kind == K_STEP) { home_everything(); count(nins); number(end_pc, 0); jump_to(jit_step); } else leave_to(end_pc, nins, 0);
}
void jit_flush_icache(void *at, u32 n);             /* by the platform */
static void flush_all(void) { nblocks = 1; memset(heads, 0, sizeof heads); memset(jit_table, 0, sizeof jit_table); o = code_base; generation++; jit_stats.flushes++; }
static const void *translate(u32 pc) {
	if (nblocks == BLOCKS || o + 8192 > code_end) flush_all(); Block *b = &blocks[nblocks]; int most = MOST; u16 *at = (u16 *)(((uintptr_t)o + 7) & ~(uintptr_t)7); ever = fever = skip_far = no_joins = 0; memset(far_way, 0, sizeof far_way);
	collect(pc, most, b); find_joins(); choose();
	for (int turn = 0; ; turn++) {
		u32 e = ever, f = fever; o = at; write_block(pc); lits_out(); ways_write(); lits_out();
		if (failed == 2) { most /= 2; if (most < 2) fatal("a block cannot be translated: %08x", pc); collect(pc, most, b); find_joins(); choose(); ever = fever = skip_far = 0; memset(far_way, 0, sizeof far_way); continue; }
		if (failed || (loop && ((ever & allocated) != (e & allocated) || (fever & fallocated) != (f & fallocated)))) { if (turn > 60) fatal("a block does not become ready: %08x", pc); continue; } break;
	}
	if (end_kind == K_STEP && end_pc == pc) b->part[0] = (b->part[0] & 0x3FFFFFF) | 1 << 26;
	b->pc = pc; b->code = at; b->sum = 0; for (int i = 0; i < b->parts; i++) b->sum += op_sum(PART_AT(b->part[i]), PART_N(b->part[i])); b->next = heads[HEAD(pc)]; heads[HEAD(pc)] = nblocks++; jit_flush_icache(at, (o - at) * 2);
#ifdef __linux__
	if (jit_dump) dump(at, o, pc);
#endif
	jit_stats.blocks++; jit_stats.bytes += (o - at) * 2; return at;
}
const void *jit_find(u32 pc) {
	u32 k = pc >> 2 & ((1 << J_HASH) - 1); pc &= 0x3FFFFFFF; if (jit_table[k].pc == pc && jit_table[k].code) return jit_table[k].code; if (!good(pc) || pc & 3) fatal("The program jumps to %08x (ra %08x)", pc, cpu.r[31]);
	const void *c = NULL; for (int i = heads[HEAD(pc)]; i; i = blocks[i].next) if (blocks[i].pc == pc) { c = blocks[i].code; break; } if (!c) c = translate(pc); jit_table[k].pc = pc; jit_table[k].code = c; return c;
}
const void *jit_link(u32 *way) { u32 g = generation; const void *c = jit_find(way[1]); if (g == generation) way[0] = (u32)(uintptr_t)c; return c; }
void jit_one(void) { s32 l = cpu.left; cpu.left = 1; cpu_interpret(); cpu.left = l - 1; }
static void forget(u32 from, u32 to) { for (int i = 1; i < nblocks; i++) { Block *b = &blocks[i]; int near = 0; u32 s = 0; for (int k = 0; k < b->parts; k++) { near |= PART_AT(b->part[k]) < to && PART_AT(b->part[k]) + PART_N(b->part[k]) * 4 > from; } if (!near) continue; for (int k = 0; k < b->parts; k++) s += op_sum(PART_AT(b->part[k]), PART_N(b->part[k])); if (s != b->sum) { flush_all(); return; } } }
static void go(void) { if (cpu.left > 0) jit_enter(jit_find(cpu.pc)); }
#ifdef __linux__
#include <sys/mman.h>
#include <stdint.h>
#include <stdio.h>
const char *jit_dump; static void dump(u16 *a, u16 *z, u32 pc) { FILE *f = fopen(jit_dump, "wb"); fwrite(a, 2, z - a, f); fclose(f); fprintf(stderr, "block %08x at %p: %d bytes\n", pc, (void *)a, (int)(z - a) * 2); }
void jit_flush_icache(void *at, u32 n) { __builtin___clear_cache((char *)at, (char *)at + n); }
void jit_report(void) { printf("PSP %u blocks, %u KB, thrown away %u times, %u calls for instructions\n", jit_stats.blocks, jit_stats.bytes >> 10, jit_stats.flushes, jit_stats.opcalls); }
int jit_start(void) { code_base = mmap(NULL, CODE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (code_base == MAP_FAILED) return 0;
#else
int jit_start(void) { if (!code_base) code_base = memalign(32, CODE_SIZE); if (!code_base) return 0;
#endif
	if (!blocks) blocks = malloc(BLOCKS * sizeof *blocks); if (!blocks) return 0; code_end = code_base + CODE_SIZE / 2; flush_all(); jit_stats.flushes = 0; cpu_go = go; cpu_forget = forget; return 1;
}
/* for main.c: is this place translated code, and which program does it come from? */
int jit_is_code(u32 pc) { return ((pc & 0x1FFFFFFF) - ((u32)(uintptr_t)code_base & 0x1FFFFFFF)) < CODE_SIZE; }
u32 jit_block_at(u32 pc) { u32 best = 0, d = ~0u; for (int i = 1; i < nblocks; i++) { u32 k = (pc & 0x1FFFFFFF) - ((u32)(uintptr_t)blocks[i].code & 0x1FFFFFFF); if (k < d) { d = k; best = blocks[i].pc; } } return best; }
