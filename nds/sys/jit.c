/* Translates programs of both processors of the DS into code of the SH-4.
 *
 * Memory: the MMU puts the memory of the DS where the DS has it (for the ARM7 2^29 higher). An access is one instruction, nothing is checked. Devices and
 * video memory are not there: the access raises an exception, jit_fault() does it in C and turns the place into a call for the next time.
 *
 * A block follows the program over jumps that are not taken and over fixed ones. Its eight busiest registers are in r4-r11 throughout; a loop within a
 * block stays there. Flags are not worked out when they come about: what was compared is remembered, and a jump compares these two again. What nobody reads is left out.
 *
 * Programs become void when they say so (the cache for instructions of the ARM9), or when DMA or the firmware write where a program was. What is still the
 * same is used again after one look at it.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include "nds.h"
#include "jit.h"
#include "hle.h"
void jit_enter(Cpu *c, const void *code); extern u8 jit_leave[], jit_out[], jit_unlinked[], jit_jump[], jit_slow[], jit_clz[], jit_mrs[], jit_msr[], jit_msr_slow[], jit_carry[], jit_may[]; void jit_cpsr(Cpu *c, u32 v) { cpsr_set(c, v, 0xFF); }
void jit_flush_icache(void *at, u32 n); void *jit_code_space(u32 n); int map_page(u32 a);      /* by the platform */
_Static_assert(offsetof(Cpu, fn) == 64 && offsetof(Cpu, left) == 64 + C_LEFT && offsetof(Cpu, bias) == 64 + C_BIAS && offsetof(Cpu, fault) == 64 + C_TMP && offsetof(Cpu, nine) == 64 + C_NINE && offsetof(Cpu, copy_at) == 64 + C_COPY, "jit.h");
typedef struct { u32 key; const void *code; } Place;
Place jit_tables[2][1 << J_HASH] __attribute__((aligned(32))), jit_slows[(1 << J_SLOW) + 64] __attribute__((aligned(32)));
#ifndef CODE_SIZE
#define CODE_SIZE (1536 << 10)
#endif
#define THUNKS (48 << 10)
#define BLOCKS 9000
#define LINKS 20000
#define PARTS 40000
#define MOST 64
typedef struct { u32 key; u16 *code; u32 sum; u16 next, link, epoch; u8 nine, dead, parts; u32 *at; } Block;      /* at: pairs of place and bytes, for the sum; then where each is among has_code, in bytes */
static Block *blocks; static int nblocks; static u16 heads[4096]; static u32 **link_site; static u16 *link_next; static int nlinks;
static u16 *code_base, *code_end, *thunk_at, *o; static u32 *parts_at, *parts_base; static u16 epoch_; static int slows_n, island_far;
struct JitStats { u32 blocks, bytes, flushes, faults, interp, again, voids, kills; } jit_stats;
#define WHERE_SIZE (MAIN_SIZE + 0x8000 + 0x8000 + 0x10000)
#define NODES 14000
static u16 pages[(WHERE_SIZE >> 12) + 1]; static struct { u16 block, next; } *node; static int nnodes;      /* who is made from each 4 KB */
static u32 has_code[WHERE_SIZE >> 10];             /* main, itcm, wram, wram7: a bit for each 32 bytes */
static u16 slow_pc[64]; static u32 slow_key[256];        /* lists of registers that go to devices: left to C */
#define KEYHASH(k) (((k) >> 1 ^ (k) >> 13) & 4095)

/* ---- writing code */
static inline void E(u32 x) { *o++ = (u16)x; }
#define NM(op, n, m) E((op) | (n) << 8 | (m) << 4)
#define NOP 0x0009
#define MOV(m, n) NM(0x6003, n, m)
#define ADDI(i, n) E(0x7000 | (n) << 8 | ((i) & 255))
#define MOVI(i, n) E(0xE000 | (n) << 8 | ((i) & 255))
#define ADDR(m, n) NM(0x300C, n, m)
#define SUBR(m, n) NM(0x3008, n, m)
#define ADDC(m, n) NM(0x300E, n, m)
#define SUBC(m, n) NM(0x300A, n, m)
#define ADDV(m, n) NM(0x300F, n, m)
#define SUBV(m, n) NM(0x300B, n, m)
#define ANDR(m, n) NM(0x2009, n, m)
#define XORR(m, n) NM(0x200A, n, m)
#define ORR(m, n) NM(0x200B, n, m)
#define TSTR(m, n) NM(0x2008, n, m)
#define NOTR(m, n) NM(0x6007, n, m)
#define NEGR(m, n) NM(0x600B, n, m)
#define EXTUB(m, n) NM(0x600C, n, m)
#define EXTUW(m, n) NM(0x600D, n, m)
#define EXTSB(m, n) NM(0x600E, n, m)
#define EXTSW(m, n) NM(0x600F, n, m)
#define SWAPW(m, n) NM(0x6009, n, m)
#define SHLD(m, n) NM(0x400D, n, m)
#define SHAD(m, n) NM(0x400C, n, m)
#define SHLL(n) E(0x4000 | (n) << 8)
#define SHLR(n) E(0x4001 | (n) << 8)
#define SHAR(n) E(0x4021 | (n) << 8)
#define ROTCR(n) E(0x4025 | (n) << 8)
#define ROTL(n) E(0x4004 | (n) << 8)
#define MOVT(n) E(0x0029 | (n) << 8)
#define CMPEQ(m, n) NM(0x3000, n, m)
#define CMPHS(m, n) NM(0x3002, n, m)            /* n >= m */
#define CMPGE(m, n) NM(0x3003, n, m)
#define CMPHI(m, n) NM(0x3006, n, m)
#define CMPGT(m, n) NM(0x3007, n, m)
#define CMPPZ(n) E(0x4011 | (n) << 8)
#define CMPPL(n) E(0x4015 | (n) << 8)
#define CMPEQI(i) E(0x8800 | ((i) & 255))
#define LDG(g, n) E(0x5000 | (n) << 8 | 14 << 4 | (g))
#define STG(m, g) E(0x1000 | 14 << 8 | (m) << 4 | (g))
#define LDF(f, n) E(0x5000 | (n) << 8 | 13 << 4 | (f) >> 2)
#define STF(m, f) E(0x1000 | 13 << 8 | (m) << 4 | (f) >> 2)
#define JSRR(n) E(0x400B | (n) << 8)
#define JMPR(n) E(0x402B | (n) << 8)
#define BT_ 0x8900
#define BF_ 0x8B00
static struct { u16 *at; u32 v; } lits[64]; static int nlits;
static void lit_out(int over) {                     /* the numbers that were promised */
	if (!nlits) return; u16 *b = o; if (over) { E(0xA000); E(NOP); } if ((uintptr_t)o & 2) E(NOP); u16 *first = o; u32 *p = (u32 *)o; int n = 0;
	for (int i = 0; i < nlits; i++) { int k; for (k = 0; k < n && p[k] != lits[i].v; k++) ; if (k == n) p[n++] = lits[i].v; *lits[i].at |= (((uintptr_t)&p[k]) - (((uintptr_t)lits[i].at + 4) & ~3u)) >> 2; }
	o = first + n * 2; nlits = 0; if (over) *b |= (o - b - 2) & 0xFFF;
}
static void lit_room(void) { if (nlits && (o - lits[0].at > 300 || nlits > 40)) lit_out(1); }
static void imm(u32 v, int n) {
	if ((s32)v >= -128 && (s32)v < 128) { MOVI(v, n); return; } if (!(v & 0xFF) && (s32)v >= -32768 && (s32)v < 32768) { MOVI((s32)v >> 8, n); E(0x4018 | n << 8); return; } if (!(v & 0xFFFF) && (s32)v >> 16 >= -128 && (s32)v >> 16 < 128) { MOVI((s32)v >> 16, n); E(0x4028 | n << 8); return; }
	lits[nlits].at = o; lits[nlits++].v = v; E(0xD000 | n << 8);
}
static u16 *skip(int op) { u16 *p = o; E(op); return p; }
static void here(u16 *p) { *p |= (o - p - 2) & 255; }

/* ---- what an instruction reads and writes */
enum { FN = 1, FZ = 2, FC = 4, FV = 8, FALL = 15 };
enum { K_C, K_CEND, K_ALU, K_MUL, K_MULL, K_SMUL, K_CLZ, K_MEM, K_LDM, K_B, K_BX, K_NONE, K_MRS, K_MSR, K_OFF, K_ON, K_WAS, K_SWP };
typedef struct { u32 op, pc, to, rd, wr; u8 kind, fr, fw, cc, live, cost, link; u8 slow; const struct Piece *piece; } Op;      /* to: key of the place it jumps to */
static const u8 cc_reads[16] = { FZ, FZ, FC, FC, FN, FN, FV, FV, FC | FZ, FC | FZ, FN | FV, FN | FV, FN | FV | FZ, FN | FV | FZ, 0, 0 };
static int is_slow(u32 key) { for (int i = key >> 1 & 255, n = 0; n < 4; n++, i = (i + 1) & 255) if (slow_key[i] == (key | 1u << 31)) return 1; return 0; }
static void decode(Cpu *c, Op *p, u32 op, u32 pc, int thumb) {
	u32 b = 0; (void)b; const u32 rn = op >> 16 & 15, rd = op >> 12 & 15, rs = op >> 8 & 15, rm = op & 15; memset(p, 0, sizeof *p); p->op = op; p->pc = pc; p->cc = op >> 28; p->cost = arm_cost(op);
#define RD(r) (p->rd |= 1u << (r))
#define WR(r) (p->wr |= 1u << (r))
	const u32 pc8 = pc + (thumb ? 4 : 8);
	if (p->cc == 15) { s32 off = (s32)(op << 21) >> 20; p->cc = 14;
		switch (op >> 24) {
		case T_BCC: p->kind = K_B; p->cc = op >> 8 & 15; p->to = (pc8 + (s8)op * 2) | 1; p->fr = cc_reads[p->cc]; return; case T_B: p->kind = K_B; p->to = (pc8 + off) | 1; return;
		case T_BLX: { u32 to = pc + 4 + ((s32)(op << 9) >> 9) * 2; p->kind = K_B; p->link = 1; p->to = op & 0x800000 ? to & ~3u : to | 1; WR(14); return; }
		case 0xFA: case 0xFB: p->kind = K_B; p->link = 1; p->to = (pc8 + ((s32)(op << 8) >> 6) + (op >> 23 & 2)) | 1; WR(14); return; case T_BL1: p->kind = K_C; WR(14); return; case T_BL2: p->kind = K_CEND; return; }
		p->kind = K_NONE; return; }
	p->fr = cc_reads[p->cc];
	switch (op >> 25 & 7) {
	case 0: if ((op & 0x0FF000F0) == 0x01400090 && rd != 15 && rn != 15 && rm != 15 && !is_slow(pc | thumb)) { p->kind = K_SWP; RD(rn); RD(rm); WR(rd); return; }
		if ((op & 0x90) == 0x90) {
			if (!(op & 0x60)) { int k = op >> 20 & 31, s = op >> 20 & 1; if (k < 4) { p->kind = K_MUL; RD(rm); RD(rs); if (k & 2) RD(rd); WR(rn); if (s) p->fw = FN | FZ; return; } if (k >= 8 && k < 16) { p->kind = K_MULL; RD(rm); RD(rs); if (k & 2) { RD(rn); RD(rd); } WR(rn); WR(rd); if (s) p->fw = FN | FZ; return; } p->kind = K_C; WR(rd); return; }
			int load = op >> 20 & 1, k = op >> 5 & 3; if ((!load && k != 1) || rd == 15 || rn == 15 || is_slow(pc | thumb)) { p->kind = rd == 15 || rd == 14 ? K_CEND : K_C; p->wr = 1u << rn | 1u << rd | (rd < 15 ? 2u << rd : 0); return; }
			p->kind = K_MEM; RD(rn); if (!(op & 0x400000)) RD(rm); if (load) WR(rd); else RD(rd); if (!(op & 0x1000000) || op & 0x200000) { WR(rn); if (rd == rn && !load) p->kind = K_C; } return; }
		if ((op & 0x1900000) == 0x1000000) { int k = op >> 4 & 15, q = op >> 21 & 3; if (k == 1 && q == 1) { p->kind = K_BX; RD(rm); return; } if (k == 1 && q == 3) { p->kind = K_CLZ; RD(rm); WR(rd); return; } if (k == 3) { if (rm == 15) { p->kind = K_CEND; return; } p->kind = K_BX; p->link = 1; RD(rm); WR(14); return; }
			if ((k & 9) == 8 && (q == 3 || q == 0) && rd != 15 && rn != 15) { if (q == 0) { p->kind = K_C; WR(rn); return; } p->kind = K_SMUL; RD(rm); RD(rs); WR(rn); return; } if (!k && !(q & 1) && !(op & 0x400000)) { p->kind = p->cc == 14 && rd < 15 ? K_MRS : K_C; WR(rd); p->fr = FALL; return; } if ((op & 0xFFFFFF0) == 0x121F000 && p->cc == 14 && rm < 15) { p->kind = K_MSR; RD(rm); return; } if (!k) { p->kind = op & 0x400000 ? K_CEND : K_C; p->link = 1; p->fr = FALL; p->fw = 0; return; } p->kind = K_C; WR(rd); WR(rn); return; }
		if (op & 16 && (rn == 15 || rm == 15 || rs == 15 || (op >> 5 & 3) == 3)) { p->kind = rd == 15 ? K_CEND : K_C; WR(rd); p->fr = FALL; p->fw = op >> 20 & 1 ? 0 : 0; return; }
		/* fall through */
	case 1: {
		int k = op >> 21 & 15, s = op >> 20 & 1; if (op & 0x2000000 && (op & 0x1900000) == 0x1000000) { p->kind = op & 0x400000 || !(op >> 21 & 1) ? K_CEND : K_C; p->link = 1; p->fr = FALL; return; }
		if (rd == 15 && (k < 8 || k > 11)) { if (s) { p->kind = K_CEND; p->fr = FALL; return; } } 
		p->kind = K_ALU; if (k != 13 && k != 15) RD(rn); if (!(op & 0x2000000)) { RD(rm); if (op & 16) RD(rs); } if (k < 8 || k > 11) WR(rd); if (k >= 5 && k <= 7) p->fr |= FC; if (!(op & 0x2000010) && (op >> 5 & 3) == 3 && !(op >> 7 & 31)) p->fr |= FC;
		if (s) { int logic = k < 2 || k == 8 || k == 9 || k > 11, carry = op & 0x2000000 ? (op >> 8 & 15) != 0 : op & 16 ? 1 : (op >> 5 & 127) != 0; p->fw = logic ? FN | FZ | (carry ? FC : 0) : FALL; if (logic && carry && op & 16 && !(op & 0x2000000)) p->fr |= FC; } return; }
	case 2: case 3: if (op & 0x2000000 && op & 16) { p->kind = K_C; return; } { int load = op >> 20 & 1, wb = !(op & 0x1000000) || op & 0x200000; if ((rd == 15 && !load) || (rn == 15 && op & 0x2000000 && (!load || !(op >> 23 & 1) || rm == 15)) || (wb && rn == 15) || is_slow(pc | thumb)) { p->kind = rd == 15 && load ? K_CEND : K_C; WR(rd); WR(rn); p->fr |= FC; return; }
		p->kind = K_MEM; RD(rn); if (op & 0x2000000) { RD(rm); if ((op >> 5 & 127) == 3) p->fr |= FC; } if (load) WR(rd); else RD(rd); if (wb) { WR(rn); if (rd == rn && !load) p->kind = K_C; } return; }
	case 4: { u32 l = op & 0xFFFF; int load = op >> 20 & 1; if (!l || op & 0x400000 || rn == 15 || (!load && l & 0x8000) || (is_slow(pc | thumb) && (l & 0x8000 || __builtin_popcount(l) > 8)) || (!load && op & 0x200000 && l >> rn & 1)) { p->kind = op & 0x100000 && (l & 0x8000 || op & 0x400000) ? K_CEND : K_C; if (load) p->wr = l; WR(rn); p->fr |= op & 0x400000 ? FALL : 0; return; } p->kind = K_LDM; p->slow = is_slow(pc | thumb); RD(rn); if (load) p->wr |= l; else p->rd |= l; if (op & 0x200000) WR(rn); return; }
	case 5: p->kind = K_B; p->to = pc8 + ((s32)(op << 8) >> 6); if (op & 0x1000000) { p->link = 1; WR(14); } return;
	default: if ((op >> 24 & 15) == 14 && (op & 0x100010) == 16 && rn == 7 && rs == 15) { if (rm == 6 || rm == 10 || rm == 13 || rm == 14) { p->kind = K_NONE; p->cost = 1; return; } if (rm == 5 && (op >> 5 & 7) == 1) { p->kind = K_C; p->fr = FALL; return; } }      /* what only concerns the cache for data */
		p->kind = (op >> 25 & 7) == 7 && !(op & 0x1000000) && op & 0x100000 && rd != 15 ? K_C : K_CEND; if (p->kind == K_C) WR(rd); p->fr = FALL; return;
	}
}
static const u8 *code_at(Cpu *c, u32 pc, u32 want) { u32 room = want; const u8 *p = mem_at(c, pc, &room, 0); return p && room >= want ? p : NULL; }
/* the instruction at pc; its length, 0: there is none */
static int fetch(Cpu *c, u32 pc, int thumb, Op *p) {
	if (!thumb) { const u8 *q = code_at(c, pc, 4); if (!q) return 0; decode(c, p, R32(q), pc, 0); return 4; }
	const u8 *q = code_at(c, pc, 2); if (!q) return 0; u32 h = R16(q); if (h >> 11 == 30) { const u8 *q2 = code_at(c, pc + 2, 2); u32 l = q2 ? R16(q2) : 0; if (l >> 11 == 31 || (l >> 11 == 29 && !(l & 1))) { s32 off = ((s32)(h << 21) >> 10 | (l & 2047)); decode(c, p, (u32)T_BLX << 24 | (off & 0x7FFFFF) | (l >> 11 == 29 ? 0x800000 : 0), pc, 1); p->cost = 3; return 4; } }
	decode(c, p, thumb_to_arm(h), pc, 1); return 2;
}
static int flags_live(Cpu *c, u32 key, int want) {  /* which of these does somebody still read from here on? */
	u32 pc = key & ~1u; int t = key & 1, live = 0; Op p;
	for (int i = 0; i < 8 && want; i++) { int n = fetch(c, pc, t, &p); if (!n) break; live |= p.fr & want; want &= ~live; if (p.kind == K_CEND || p.kind == K_BX) break; if (p.kind == K_B) { if (p.link) return live; if (p.cc < 14) break; pc = p.to & ~1u; t = p.to & 1; continue; } if (p.cc == 14) want &= ~p.fw; pc += n; }
	return live | want;
}

/* ---- the block that is made */
/* Numbers that lie behind programs become part of the translation, but for those that a program writes itself: Nintendo's protection keeps its state there */
static u32 pool_key[64]; static int is_pool(u32 a) { a = (a & ~3u) | 1; for (int i = a >> 2 & 63, n = 0; n < 8; n++, i = (i + 1) & 63) if (pool_key[i] == a) return 1; return 0; }
static Cpu *cc_; static Op ops[MOST]; static int nops, thumb_, cyc; static s8 host[17]; static u32 dirty, valid, start_key; static u32 all_dirty, lit_lo, lit_hi;
static struct { u8 kind, a, b, imm; u32 v; } fl;     /* what the flags come from */
enum { F_MEM, F_CMP, F_TST, F_RES };                 /* their places in memory; a - b; a & b; the register a, C and V in memory */
static int get(int g, int t) { if (g == 15) { imm(0, t); return t; } if (host[g] >= 0) return host[g]; if (g == 16) LDF(C_TMP, t); else LDG(g, t); return t; }
static int dst(int g, int t) { return host[g] >= 0 ? host[g] : t; }
static void put(int g, int h) { if (host[g] >= 0) { if (host[g] != h) MOV(h, host[g]); dirty |= 1u << g; } else STG(h, g); }
static void spill(u32 m) { for (int g = 0; g < 15; g++) if (m >> g & 1 && host[g] >= 0) STG(host[g], g); }
static void reload(void) { for (int g = 0; g < 15; g++) if (host[g] >= 0) LDG(g, host[g]); dirty = 0; }
static int second(int t) { if (fl.imm) { imm(fl.v, t); return t; } return get(fl.b, t); }
static void overflow(int x, int y, int sub) {       /* V of x + y or x - y to memory; r2 and r3 are lost */
#ifdef __linux__
	/* addv and subv of qemu 8 are broken */
	MOV(x, 2); if (sub) { SUBR(y, 2); MOV(x, 3); XORR(y, 3); } else { ADDR(y, 2); MOV(x, 3); XORR(y, 3); NOTR(3, 3); } XORR(x, 2); ANDR(3, 2); ROTL(2); MOVI(1, 3); ANDR(3, 2); STF(2, C_FV);
#else
	MOV(x, 2); if (sub) SUBV(y, 2); else ADDV(y, 2); MOVT(2); STF(2, C_FV);
#endif
}
static void flags_out(int want) {                   /* to memory; r0 to r2 are lost */
	if (fl.kind == F_MEM || !want) return;
	if (fl.kind == F_RES) { if (want & (FN | FZ)) { int a = get(fl.a, 0); if (want & FN) STF(a, C_FN); if (want & FZ) STF(a, C_FZ); } return; }
	int a = get(fl.a, 0), b = second(1); if (fl.kind == F_TST) { if (want & (FN | FZ)) { MOV(a, 2); ANDR(b, 2); STF(2, C_FN); STF(2, C_FZ); } return; }
	if (want & FC) { CMPHS(b, a); MOVT(2); STF(2, C_FC); } if (want & (FN | FZ)) { MOV(a, 2); SUBR(b, 2); if (want & FN) STF(2, C_FN); if (want & FZ) STF(2, C_FZ); } if (want & FV) overflow(a, b, 1);
}
static int test(int cc) {                           /* leaves T; 1: the condition holds when T is set */
	int k = cc >> 1, no = cc & 1;
	if (fl.kind == F_CMP && k != 3) {
		int a = get(fl.a, 0); if (fl.imm && !fl.v) { if (k == 0) { TSTR(a, a); return !no; } if (k == 2) { CMPPZ(a); return no; } if (k == 5) { CMPPZ(a); return !no; } if (k == 6) { CMPPL(a); return !no; } if (k == 1) { E(0x0018); return !no; } if (k == 4) { TSTR(a, a); return no; } }
		if (k == 0 && fl.imm && (s32)fl.v >= -128 && (s32)fl.v < 128) { if (a) MOV(a, 0); CMPEQI(fl.v); return !no; } int b = second(1);
		switch (k) { case 0: CMPEQ(b, a); return !no; case 1: CMPHS(b, a); return !no; case 2: MOV(a, 2); SUBR(b, 2); CMPPZ(2); return no; case 4: CMPHI(b, a); return !no; case 5: CMPGE(b, a); return !no; default: CMPGT(b, a); return !no; } }
	if (fl.kind == F_TST && (k == 0 || k == 2)) { if (k == 0 && fl.imm && fl.v < 256) { int a = get(fl.a, 0); if (a) MOV(a, 0); E(0xC800 | fl.v); return !no; } int a = get(fl.a, 0), b = second(1); if (k == 0) { TSTR(b, a); return !no; } MOV(a, 2); ANDR(b, 2); CMPPZ(2); return no; }
	if (fl.kind == F_CMP || fl.kind == F_TST) { flags_out(FALL & (fl.kind == F_TST ? FN | FZ : FALL)); fl.kind = F_MEM; }
	int nr = fl.kind == F_RES ? 1 : 0;
	switch (k) {
	case 0: { int a = nr ? get(fl.a, 0) : (LDF(C_FZ, 0), 0); TSTR(a, a); return !no; } case 2: { int a = nr ? get(fl.a, 0) : (LDF(C_FN, 0), 0); CMPPZ(a); return no; }
	case 1: LDF(C_FC, 0); TSTR(0, 0); return no; case 3: LDF(C_FV, 0); TSTR(0, 0); return no;
	case 4: { int a = nr ? get(fl.a, 0) : (LDF(C_FZ, 0), 0); LDF(C_FC, 1); NEGR(1, 1); TSTR(a, 1); return no; }      /* C as a mask, and Z: 0 when it does not hold */
	default: { int a = nr ? get(fl.a, 0) : (LDF(C_FN, 0), 0); LDF(C_FV, 1); NEGR(1, 1); XORR(a, 1); if (k == 5) { CMPPZ(1); return !no; } CMPPZ(1); MOVT(1); NEGR(1, 1); a = nr ? get(fl.a, 0) : (LDF(C_FZ, 0), 0); TSTR(a, 1); return no; }
	}
}
static void change(u32 wr, int live) {              /* before registers change that the flags come from */
	if (fl.kind == F_MEM) return; u32 m = (fl.a < 16 ? 1u << fl.a : 0) | (!fl.imm && fl.kind != F_RES && fl.b < 16 ? 1u << fl.b : 0); if (!(m & wr)) return; flags_out(live & (fl.kind == F_CMP ? FALL : FN | FZ)); fl.kind = F_MEM;
}
static void shift_by(int type, int n, int h) {      /* in place; r3 is lost */
	if (type == 0) { if (n == 1) ADDR(h, h); else if (n == 2) E(0x4008 | h << 8); else if (n == 8) E(0x4018 | h << 8); else if (n == 16) E(0x4028 | h << 8); else if (n == 3) { E(0x4008 | h << 8); ADDR(h, h); } else if (n == 4) { E(0x4008 | h << 8); E(0x4008 | h << 8); } else if (n) { MOVI(n, 3); SHLD(3, h); } }
	else if (type == 1) { if (!n) MOVI(0, h); else if (n == 1) SHLR(h); else if (n == 2) E(0x4009 | h << 8); else if (n == 8) E(0x4019 | h << 8); else if (n == 16) E(0x4029 | h << 8); else if (n == 24) { E(0x4029 | h << 8); E(0x4019 | h << 8); } else { MOVI(-n, 3); SHLD(3, h); } }
	else { if (!n) n = 31; if (n == 1) SHAR(h); else { MOVI(-n, 3); SHAD(3, h); } }
}
/* the second operand of an instruction that calculates; may leave the carry of a shift in memory. Result: a register, or -1: the number *v */
static int operand(const Op *p, int t, u32 *v, int carry) {
	u32 op = p->op; if (op & 0x2000000) { int n = op >> 7 & 30; *v = n ? (op & 255) >> n | (op & 255) << (32 - n) : op & 255; if (carry && n) { MOVI(*v >> 31, 2); STF(2, C_FC); } return -1; }
	int rm = op & 15, type = op >> 5 & 3, n = op >> 7 & 31; if (rm == 15) { *v = p->pc + (thumb_ ? 4 : 8); if (!(op & 16)) { if (type == 0) *v <<= n; else { imm(*v, t); shift_by(type, n, t); return t; } } return -1; }
	int m = get(rm, t); if (op & 16) {
		int s = get(op >> 8 & 15, 2); EXTUB(s, 2); if (m != t) MOV(m, t); if (carry) { MOVI(type, 0); imm((u32)(uintptr_t)jit_carry, 3); JSRR(3); E(NOP); } if (type == 2) { MOVI(31, 3); CMPHI(3, 2); E(BF_); MOV(3, 2); NEGR(2, 3); SHAD(3, t); return t; } if (type == 0) SHLD(2, t); else { NEGR(2, 3); SHLD(3, t); } MOVI(32, 3); CMPHS(3, 2); E(BF_); MOVI(0, t); return t; }
	if (type == 0 && !n) return m;
	if (carry) { MOV(m, 2); if (type == 3 && !n) { } else if (type == 0) { if (n != 32) { MOVI(n - 32, 3); SHLD(3, 2); } } else { int k = n ? n - 1 : 31; if (k) { MOVI(-k, 3); SHLD(3, 2); } } MOVI(1, 3); ANDR(3, 2); if (type == 3 && !n) { LDF(C_FC, 3); STF(2, C_FC); if (m != t) MOV(m, t); SHLR(3); ROTCR(t); return t; } STF(2, C_FC); }
	if (type == 3) { if (!n) { LDF(C_FC, 3); if (m != t) MOV(m, t); SHLR(3); ROTCR(t); return t; } if (n == 16) { SWAPW(m, t); return t; } if (n == 31) { if (m != t) MOV(m, t); ROTL(t); return t; } MOV(m, 2); if (m != t) MOV(m, t); MOVI(-n, 3); SHLD(3, t); MOVI(32 - n, 3); SHLD(3, 2); ORR(2, t); return t; }
	if (m != t) MOV(m, t); shift_by(type, n, t); return t;
}
static void alu(const Op *p) {
	u32 op = p->op; int k = op >> 21 & 15, s = p->fw != 0, rn = op >> 16 & 15, rd = op >> 12 & 15, live = p->live & p->fw; u32 v = 0, av = 0; int aconst = 0;
	if (rn == 15 && k != 13 && k != 15) { av = p->pc + (thumb_ ? 4 : 8); if (thumb_ && op & 0x2000000) av &= ~3u; aconst = 1; }
	const int test_ = k >= 8 && k <= 11, logic = k < 2 || k == 8 || k == 9 || k > 11; int simple = !(op & 0x2000000) && !(op & 0xFF0) && (op & 15) != 15;
	if (test_) {
		if (!live) return;
		if (k == 10 && !aconst) { int b = operand(p, 1, &v, 0); if (simple) { fl.kind = F_CMP; fl.a = rn; fl.b = op & 15; fl.imm = 0; } else if (b < 0) { fl.kind = F_CMP; fl.a = rn; fl.imm = 1; fl.v = v; } else { STF(b, C_TMP); fl.kind = F_CMP; fl.a = rn; fl.b = 16; fl.imm = 0; } return; }
		if (k == 8 && !aconst) { int b = operand(p, 1, &v, live & FC); if (simple) { fl.kind = F_TST; fl.a = rn; fl.b = op & 15; fl.imm = 0; } else if (b < 0) { fl.kind = F_TST; fl.a = rn; fl.imm = 1; fl.v = v; } else { STF(b, C_TMP); fl.kind = F_TST; fl.a = rn; fl.b = 16; fl.imm = 0; } return; }
		int b = operand(p, 1, &v, logic ? live & FC : 0); if (b < 0) { imm(v, 1); b = 1; } int a = aconst ? (imm(av, 0), 0) : get(rn, 0);
		if (k == 9) { MOV(a, 2); XORR(b, 2); } else if (k == 11) { if (live & FC) { MOV(a, 2); E(0x0008); ADDC(b, 2); MOVT(3); STF(3, C_FC); } if (live & FV) overflow(a, b, 0); MOV(a, 2); ADDR(b, 2); } else { MOV(a, 2); if (k == 10) { if (live & FC) { CMPHS(b, a); MOVT(3); STF(3, C_FC); } if (live & FV) { overflow(a, b, 1); MOV(a, 2); } SUBR(b, 2); } else ANDR(b, 2); }
		if (live & FN) STF(2, C_FN); if (live & FZ) STF(2, C_FZ); fl.kind = F_MEM; return; }
	int b = operand(p, 1, &v, logic ? live & FC : 0), d = dst(rd, 0); if (rd == 15) d = 0;
	if (b < 0 && aconst) { imm(v, 1); b = 1; }
	/* the flags that are needed beyond the result */
	if (!logic && live & (FC | FV) && (k == 2 || k == 3 || k == 4)) {
		if (b < 0) { imm(v, 1); b = 1; } int a = aconst ? (imm(av, 0), 0) : get(rn, 0), x = k == 3 ? b : a, y = k == 3 ? a : b;
		if (live & FC) { if (k == 4) { MOV(x, 2); E(0x0008); ADDC(y, 2); } else CMPHS(y, x); MOVT(2); STF(2, C_FC); } if (live & FV) overflow(x, y, k != 4); }
	switch (k) {
	case 13: if (b < 0) imm(v, d); else if (b != d) MOV(b, d); break;
	case 15: if (b < 0) imm(~v, d); else NOTR(b, d); break;
	case 2: if (b < 0 && !aconst) { b = -1; v = -v; } else { int a = aconst ? (imm(av, 2), 2) : get(rn, 2); if (d == b && d != a) { NEGR(d, d); ADDR(a, d); } else if (d == b) MOVI(0, d); else { if (a != d) MOV(a, d); SUBR(b, d); } break; } /* fall through */
	case 4: if (b < 0) { int a = get(rn, d); if (a != d) MOV(a, d); if ((s32)v >= -128 && (s32)v < 128) { if (v) ADDI(v, d); } else if ((s32)v >= -256 && (s32)v < 255) { ADDI((s32)v / 2, d); ADDI((s32)v - (s32)v / 2, d); } else { imm(v, 1); ADDR(1, d); } } else { int a = aconst ? (imm(av, 2), 2) : get(rn, 2); if (d == b) ADDR(a, d); else { if (a != d) MOV(a, d); ADDR(b, d); } } break;
	case 3: { int a = aconst ? (imm(av, 2), 2) : get(rn, 2); if (b < 0) { if (!v) { NEGR(a, d); break; } if ((s32)v >= -128 && (s32)v < 128) { NEGR(a, d); ADDI(v, d); break; } imm(v, 1); b = 1; } if (d == a && d != b) { NEGR(d, d); ADDR(b, d); } else if (d == a) MOVI(0, d); else { if (b != d) MOV(b, d); SUBR(a, d); } break; }
	case 5: case 6: case 7: {
		if (b < 0) { imm(v, 1); b = 1; } int a = aconst ? (imm(av, 0), 0) : get(rn, 0), x = k == 7 ? b : a, y = k == 7 ? a : b; if (x != 2) MOV(x, 2); int vv = live & FV; if (vv) { MOV(x, 3); XORR(y, 3); E(0x2F06 | 3 << 4); }      /* on the stack: signs differ */
		LDF(C_FC, 3); if (k == 5) SHLR(3); else TSTR(3, 3); if (vv) { } if (k == 5) ADDC(y, 2); else SUBC(y, 2); if (live & FC) { MOVT(3); if (k != 5) { ADDI(-1, 3); NEGR(3, 3); } STF(3, C_FC); }
		if (vv) { E(0x60F6 | 3 << 8); MOV(x == 2 ? 2 : x, 1); (void)0; if (k == 5) NOTR(3, 3); XORR(2, 1); ANDR(3, 1); ROTL(1); MOVI(1, 3); ANDR(3, 1); STF(1, C_FV); } if (d != 2) MOV(2, d); break; }
	default: {                                      /* and, eor, orr, bic */
		if (b < 0 && !aconst) { u32 w = k == 14 ? ~v : v; int a = get(rn, 2); if (k != 1 && k != 12 && w == 0xFF) { EXTUB(a, d); break; } if (k != 1 && k != 12 && w == 0xFFFF) { EXTUW(a, d); break; } if (w < 256) { if (a) MOV(a, 0); E((k == 0 || k == 14 ? 0xC900 : k == 1 ? 0xCA00 : 0xCB00) | w); if (d) MOV(0, d); break; } imm(w, 1); if (a != d) MOV(a, d); if (k == 1) XORR(1, d); else if (k == 12) ORR(1, d); else ANDR(1, d); break; }
		if (b < 0) { imm(v, 1); b = 1; } if (k == 14) { NOTR(b, 1); b = 1; } int a = aconst ? (imm(av, 2), 2) : get(rn, 2); int q = d == b ? a : b; if (d != b && a != d) MOV(a, d); if (k == 1) XORR(q, d); else if (k == 12) ORR(q, d); else ANDR(q, d); }
	}
	if (rd == 15) return; put(rd, d);
	if (s) { if (live & (FN | FZ)) { fl.kind = F_RES; fl.a = rd; fl.imm = 0; } else fl.kind = F_MEM; }
}
int jit_askew;                                      /* an emulator that reads words at odd places without the exception of the real SH-4: then it is done here */
/* an access: op like mov.l, its place in r1 or a register itself; the instruction before it may be done behind it, see jit_fault */
static void memory(const Op *p) {
	u32 op = p->op; int rn = op >> 16 & 15, rd = op >> 12 & 15, half = (op >> 25 & 7) == 0, load = op >> 20 & 1, size, sign = 0, pre = op >> 24 & 1, up_ = op >> 23 & 1, wb = (!pre || op >> 21 & 1); const int nine = cc_->nine; s32 off = 0; int idx = -1;
	if (half) { int k = op >> 5 & 3; size = k == 2 ? 0 : 1; sign = k > 1; if (op & 0x400000) off = (op >> 4 & 0xF0) | (op & 15); else idx = op & 15; } else { size = op >> 22 & 1 ? 0 : 2; if (op & 0x2000000) idx = op & 15; else off = op & 0xFFF; }
	if (!up_) off = -off; const int ask = jit_askew && size == 2 && !(rn == 13 && idx < 0 && !(off & 3));
	if (rn == 15 && idx < 0) { u32 a = ((p->pc + (thumb_ ? 4 : 8)) & ~3u) + off, room = 4; const u8 *q = load ? mem_at(cc_, a, &room, 0) : NULL; int d = dst(rd, 0); if (rd == 15) d = 0;
		u32 lo = a & ~3u, hi = lo + 4; if (lit_hi) { if (lit_lo < lo) lo = lit_lo; if (lit_hi > hi) hi = lit_hi; } if (q && room == 4 && !(a & ((1 << size) - 1)) && hi - lo <= 1024 && !is_pool(a)) { lit_lo = lo; lit_hi = hi; u32 v = size == 2 ? R32(q) : size ? sign ? (u32)(s16)R16(q) : R16(q) : sign ? (u32)(s8)*q : *q; imm(v, d); if (rd != 15) put(rd, d); return; } imm(a, 1); E(NOP); goto access; }
	if (idx >= 0) {                                 /* the offset in r0 */
		int type = half ? 0 : op >> 5 & 3, n = half ? 0 : op >> 7 & 31, m = get(idx, 0); if (type || n) { if (type == 3) { u32 v; Op q = *p; q.op = (op & 0xFEF) | 0xE1A00000; m = operand(&q, 0, &v, 0); } else { if (m) MOV(m, 0); shift_by(type, n, 0); m = 0; } } if (!up_) { NEGR(m, 0); m = 0; }
		int b = rn == 15 ? 1 : get(rn, 1); if (rn == 15) imm(p->pc + 8, 1); if (wb) { if (m) MOV(m, 0); if (b != 1) MOV(b, 1); if (pre) { ADDR(0, b == 1 ? 1 : b); if (b != 1) MOV(b, 1); else STG(1, rn); } else { if (b == 1) { MOV(1, 2); ADDR(0, 2); STG(2, rn); } else ADDR(0, b); } if (host[rn] >= 0) dirty |= 1u << rn; }
		else if (nine && m == 0 && !ask) { E(NOP); int q = load ? dst(rd, 2) : get(rd, 2); if (rd == 15) q = 2; if (!load) { NM(0x0004 | size, b, q); return; } NM(0x000C | size, q, b); if (size < 2 && !sign) { if (size) EXTUW(q, q); else EXTUB(q, q); } if (rd == 15) MOV(2, 0); else put(rd, q); return; }
		else { if (b != 1) MOV(b, 1); ADDR(m, 1); } }
	else {
		int b = get(rn, 1); if (wb) { int w = b; if (pre) { if (off >= -128 && off < 128) ADDI(off, w); else { imm(off, 0); ADDR(0, w); } if (w == 1) STG(1, rn); else MOV(w, 1); } else { if (w != 1) MOV(w, 1); else { MOV(1, 2); w = 2; } if (off >= -128 && off < 128) ADDI(off, w); else { imm(off, 0); ADDR(0, w); } if (w == 2) STG(2, rn); } if (host[rn] >= 0) dirty |= 1u << rn; }
		else if (nine && !ask && size == 2 && off >= 0 && off <= 60 && !(off & 3)) { int q = load ? dst(rd, 2) : get(rd, 2); if (rd == 15) q = 2; E(NOP); if (load) { E(0x5000 | q << 8 | b << 4 | off >> 2); if (rd == 15) MOV(2, 0); else put(rd, q); } else E(0x1000 | b << 8 | q << 4 | off >> 2); return; }
		else if (off) { if (off >= -128 && off < 128) { if (b != 1) MOV(b, 1); ADDI(off, 1); } else { imm(off, 0); if (b != 1) MOV(b, 1); ADDR(0, 1); } if (nine && !ask) goto reg1; }
		else if (nine && !ask && b != 1) { int q = load ? dst(rd, 2) : get(rd, 2); if (rd == 15) q = 2; E(NOP); if (!load) { NM(0x2000 | size, b, q); return; } NM(0x6000 | size, q, b); if (size < 2 && !sign) { if (size) EXTUW(q, q); else EXTUB(q, q); } if (rd == 15) MOV(2, 0); else put(rd, q); return; }
		else if (b != 1) MOV(b, 1);
	}
	if (ask) {                                      /* the word around it, turned */
		int q = load ? dst(rd, 2) : get(rd, 2); if (rd == 15) q = 2; if (load) E(0x2F16); MOVI(-4, 0); ANDR(0, 1);
		if (!nine) { LDF(C_BIAS, 0); NM(load ? 0x000E : 0x0006, load ? q : 1, load ? 1 : q); } else NM(load ? 0x6002 : 0x2002, load ? q : 1, load ? 1 : q); if (!load) return;
		E(0x60F6); E(0xC803); u16 *even = skip(BT_); E(0xC903); E(0x4008); E(0x4000); E(0x600B); MOV(q, 1); E(0x400D | q << 8); ADDI(32, 0); E(0x410D); ORR(1, q); here(even); if (rd == 15) MOV(2, 0); else put(rd, q); return; }
	E(NOP);
	if (0) { reg1: if (!load && host[rd] < 0) { LDG(rd, 2); E(NOP); } else if ((o[-1] & 0xF000) != 0x7000 && (o[-1] & 0xF00F) != 0x300C) E(NOP); }
access:
	{ int q = load ? dst(rd, 2) : get(rd, 2); if (rd == 15) q = 2;
	if (!nine) { if (o[-1] == NOP) o--; LDF(C_BIAS, 0); if (load) NM(0x000C | size, q, 1); else { NM(0x0004 | size, 1, q); return; } } else if (!load) { if (host[rd] < 0 && o[-1] == (0x5000 | 2 << 8 | 14 << 4 | rd)) E(NOP); NM(0x2000 | size, 1, q); return; } else NM(0x6000 | size, q, 1);
	if (size < 2 && !sign) { if (size) EXTUW(q, q); else EXTUB(q, q); } if (rd == 15) MOV(2, 0); else put(rd, q); }
}
static void many(const Op *p) {                     /* lists of registers: r1 walks */
	u32 op = p->op, l = op & 0xFFFF; int rn = op >> 16 & 15, load = op >> 20 & 1, up_ = op >> 23 & 1, pre = op >> 24 & 1, wb = op >> 21 & 1, n = __builtin_popcount(l) * 4; const int nine = cc_->nine; int b = get(rn, 1);
	if (!load) {                                    /* in their order: these may be registers of DMA. r3 as the address says to jit_fault() that it is a list */
		int at = up_ ? (pre ? 4 : 0) : (pre ? -n : 4 - n), k = 0; MOV(b, 3); if (jit_askew && rn != 13) { MOVI(-4, 0); ANDR(0, 3); } if (wb) { int w = host[rn]; if (w >= 0) { ADDI(up_ ? n : -n, w); dirty |= 1u << rn; } else { ADDI(up_ ? n : -n, 1); STG(1, rn); } } if (at) ADDI(at, 3); if (!nine) { LDF(C_BIAS, 0); ADDR(0, 3); }
		for (int g = 0; g < 16; g++) if (l >> g & 1) { int h = get(g, 2); E(0x1000 | 3 << 8 | h << 4 | k++); } return; }
	if (b != 1) MOV(b, 1); int first = up_ ? (pre ? 4 : 0) : (pre ? -n : 4 - n); if (wb && (!(l >> rn & 1) || (nine && (l == 1u << rn || l >> (rn + 1))))) { int w = host[rn]; if (w >= 0) { ADDI(up_ ? n : -n, w); dirty |= 1u << rn; } else { MOV(1, 0); ADDI(up_ ? n : -n, 0); STG(0, rn); } }
	else wb = 0; int late = wb && l >> rn & 1; if (jit_askew && rn != 13) { MOVI(-4, 0); ANDR(0, 1); } if (first) ADDI(first, 1); if (!nine) { LDF(C_BIAS, 0); ADDR(0, 1); }
	for (int g = 0; g < 15; g++) if (l >> g & 1) { int h = late && g == rn ? 2 : dst(g, 2); NM(0x6006, h, 1); if (!(late && g == rn)) put(g, h); }
	if (l & 0x8000) NM(0x6006, 0, 1);
}
static void cycles(int n) { while (n > 127) { ADDI(-127, 12); n -= 127; } if (n) ADDI(-n, 12); }
static void leave_to(const void *where) { imm((u32)(uintptr_t)where, 1); JMPR(1); E(NOP); }
static void link_exit(u32 key, u32 m) {             /* joined with the other block when that is known */
	spill(m); if ((uintptr_t)o & 2) E(0xD102), E(0xC701), E(0x412B), E(NOP), E(NOP); else E(0xD101), E(0xC701), E(0x412B), E(NOP);
	*(u32 *)o = (u32)(uintptr_t)jit_unlinked; ((u32 *)o)[1] = key; o += 4;
}
/* A loop that writes may copy a program to where another was, and the ARM7 and the memory for code of the ARM9 have no cache that would have to be told. So such a loop tells it in the end */
static const Op *copies;
void jit_copied(Cpu *c, u32 from, u32 to) { if (c->nine && from >> 24 == 2) return; if (from > to) { u32 t = from; from = to; to = t; } if (to - from < MAIN_SIZE) code_written(c, from & ~3u, to - from + 32); }
static void copy_place(int t) { int rn = copies->op >> 16 & 15; int a = get(rn, t); if (a != t) MOV(a, t); u32 op = copies->op; if (copies->kind == K_MEM && ((op >> 25 & 7) == 3 || ((op >> 25 & 7) == 0 && !(op & 0x400000)))) { int i = get(op & 15, 0); ADDR(i, t); } }
static void copied(void) { if (!copies) return; copy_place(3); MOV(3, 6); LDF(C_COPY, 5); imm((u32)(uintptr_t)jit_copied, 0); JSRR(0); MOV(14, 4); }
static void in_c(const Op *p, int live, int end, int len) {
	flags_out(live); fl.kind = F_MEM; spill(dirty); cycles(cyc + p->cost); STF(12, C_LEFT); MOVI(thumb_, 0); STF(0, C_THUMB); imm(p->pc + len, 0); STG(0, 15); imm(p->op, 5); imm(p->pc, 6); imm((u32)(uintptr_t)(p->piece ? p->piece->does : arm_one), 0); JSRR(0); MOV(14, 4); jit_stats.interp++;
	if (end) { leave_to(jit_out); return; } LDF(C_LEFT, 12); cycles(-0); reload();
}
static void island(void) { if (!((uintptr_t)o & 2)) E(NOP); E(0xD301); E(0x432B); E(NOP); *(u32 *)o = (u32)(uintptr_t)jit_slow; o += 2; }
static u16 *last_island; static u16 *islands[1024]; static int nislands;

static u32 sum_of(const Block *b) { u32 s = b->parts; Cpu *c = b->nine ? &arm9 : &arm7; for (int i = 0; i < b->parts; i++) { u32 n = b->at[i * 2 + 1], room = n; const u8 *p = mem_at(c, b->at[i * 2], &room, 0); if (!p || room < n) return 0; for (u32 k = 0; k < n; k += 2) s = (s << 3 | s >> 29) + R16(p + k); } return s; }
static u32 where(const u8 *p) { return (u32)(p - main_ram) < MAIN_SIZE ? p - main_ram : (u32)(p - itcm) < 0x8000 ? MAIN_SIZE + (p - itcm) : (u32)(p - wram) < 0x8000 ? MAIN_SIZE + 0x8000 + (p - wram) : (u32)(p - wram7) < 0x10000 ? MAIN_SIZE + 0x10000 + (p - wram7) : ~0u; }
static void mark(u32 k, u32 n) { if (k != ~0u) for (u32 i = k >> 5; i <= (k + n - 1) >> 5; i++) has_code[i >> 5] |= 1u << (i & 31); }
static void changed(u32 k, u32 n);
static void no_places(void) { memset(jit_tables, 0xFF, sizeof jit_tables); for (int i = 0; i < 2; i++) jit_tables[i][(1 << J_HASH) - 1].key = 0; }      /* lost programs do jump to -1 */
static u32 link_free;                               /* places of joints that were taken apart */
static void unlink_all(void) { link_free = 0; for (int i = 1; i < nlinks; i++) *link_site[i] = (u32)(uintptr_t)jit_unlinked; nlinks = 1; for (int i = 1; i < nblocks; i++) blocks[i].link = 0; no_places(); }
static void flush(void) {
	nnodes = 1; memset(pages, 0, sizeof pages); nblocks = 1; nlinks = 1; link_free = 0; memset(heads, 0, sizeof heads); no_places(); memset(jit_slows, 0, sizeof jit_slows); memset(has_code, 0, sizeof has_code); o = code_base; thunk_at = (u16 *)((u8 *)code_end - THUNKS); parts_at = parts_base + PARTS; slows_n = 0; last_island = NULL; nislands = 0; jit_stats.flushes++; 
}
void icache_void(void) { if (!blocks) return; jit_stats.voids++; if (++epoch_ == 0) { flush(); return; } unlink_all(); cpu_end_slice(&arm9); }
static void apart(Block *b) {                       /* nobody gets there any more without asking find() */
	for (int l = b->link, n; l; l = n) { n = link_next[l]; *link_site[l] = (u32)(uintptr_t)jit_unlinked; link_next[l] = link_free; link_free = l; } b->link = 0; Place *t = &jit_tables[b->nine][b->key >> 1 & ((1 << J_HASH) - 1)]; if (t->key == b->key) t->key = ~0u;
}
/* something is or will be new there. Programs say so before they load code as well as after it: what was translated has to prove itself again when it is
   wanted, whatever is there now. A line that was told is no code until then */
void code_written(Cpu *c, u32 at, u32 n) {
	if (!blocks || !n) return; u32 room = n; const u8 *p = mem_at(c, at, &room, 0); u32 k, from = ~0u; if (!p) return;
	if ((k = where(p)) == ~0u) return;
	const u32 end = (k + n - 1) >> 5; if (end >= WHERE_SIZE >> 5) return;
	for (u32 i = k >> 5; i <= end; i++) {
		if (!has_code[i >> 5]) { i |= 31; continue; }
		if (has_code[i >> 5] >> (i & 31) & 1) { has_code[i >> 5] &= ~(1u << (i & 31)); if (from == ~0u) from = i; k = i; }
	}
	if (from != ~0u) changed(from << 5, (k - from + 1) << 5);
}
static void changed(u32 k, u32 n) {                 /* only these blocks have to prove that they are still right */
	jit_stats.voids++;
	for (u32 g = k >> 12; g <= (k + n - 1) >> 12; g++) for (u16 *l = &pages[g]; *l; ) {
		Block *b = &blocks[node[*l].block]; if (b->dead) { *l = node[*l].next; continue; } l = &node[*l].next; if (b->epoch != epoch_) continue;
		for (int w = 0; w < b->parts; w++) if (b->at[b->parts * 2 + w] - k < n || k - b->at[b->parts * 2 + w] < b->at[w * 2 + 1]) { b->epoch = epoch_ - 1; apart(b); break; } }
}
static void kill(Block *b) {                        /* it is wrong: nobody may come here any more */
	apart(b); b->dead = 1; jit_stats.kills++;
	*b->code = 0x0008; jit_flush_icache(b->code, 2);      /* its first comparison always sends out now */
}

static void pool(Cpu *c, u32 a) {
	a &= ~3u; if (is_pool(a)) return; int i = a >> 2 & 63, n = 0; while (n < 8 && pool_key[i]) n++, i = (i + 1) & 63; if (n == 8) i = a >> 2 & 63; pool_key[i] = a | 1;
	for (int q = 1; q < nblocks; q++) { Block *b = &blocks[q]; if (b->dead || b->nine != c->nine) continue; for (int w = 0; w < b->parts; w++) if (a - b->at[w * 2] < b->at[w * 2 + 1]) { kill(b); break; } }
}
static void pools(Cpu *c) {                         /* str rx,[pc,#n], or add ry,pc,#n and then str rx,[ry] */
	for (int i = 0; i < nops; i++) { u32 op = ops[i].op, rn = op >> 16 & 15, a = ops[i].pc + (thumb_ ? 4 : 8); if (op >> 28 == 15 || rn != 15) continue;
		if ((op & 0x0E100000) == 0x04000000) { pool(c, op & 0x800000 ? a + (op & 4095) : a - (op & 4095)); continue; }
		if ((op & 0x0FEF0000) != 0x028F0000 && (op & 0x0FEF0000) != 0x024F0000) continue; int n = op >> 7 & 30; u32 v = n ? (op & 255) >> n | (op & 255) << (32 - n) : op & 255, rd = op >> 12 & 15; if (thumb_) a &= ~3u; a = op & 0x800000 ? a + v : a - v;
		for (int k = i + 1; k < nops && k < i + 6; k++) { u32 q = ops[k].op; if ((q & 0x0E100000) == 0x04000000 && (q >> 16 & 15) == rd) pool(c, q & 0x800000 ? a + (q & 4095) : a - (q & 4095)); if (ops[k].wr >> rd & 1) break; } }
}
static Block *make(Cpu *c, u32 key) {
	u32 pc = key & ~1u; cc_ = c; thumb_ = key & 1; start_key = key; nops = 0; lit_hi = 0; int loops = 0, wrote = 0; static u8 lens[MOST]; u32 at[24]; int parts = 0; at[0] = pc; at[1] = 0;
	if (nblocks >= BLOCKS - 1 || nnodes > NODES - 40 || (u8 *)o > (u8 *)code_end - THUNKS - 16384 || slows_n > (1 << J_SLOW) * 2 / 3 || parts_at < parts_base + 100 || nislands > 1000) flush();
	for (;;) {
		Op *p = &ops[nops]; int n = fetch(c, pc, thumb_, p), words; if (!n) break;
		if (!thumb_ && (p->piece = hle_piece(c, pc, p->op))) { n = p->piece->n * 4; p->kind = p->piece->leaves ? K_CEND : K_C; p->wr = 0x7FFF; p->rd = 0; p->fr = p->piece->leaves ? FALL : 0; p->fw = 0; p->link = 0; p->cost = 0; const u32 *w = p->piece->w; for (int i = 0; i < p->piece->n; i++) p->cost += arm_cost(w[i]); }
		else if (p->kind == K_B && p->link && p->cc == 14 && !(p->to & 1) && parts < 16 && (words = 0, hle_call(c, p->to, &words))) { const int k = hle_call(c, p->to, &words); p->kind = k == H_OFF ? K_OFF : k == H_ON ? K_ON : K_WAS; p->link = 0; p->rd = k == H_WAS ? 1 : 0; p->wr = 1 | 1 << 14; p->cost = k == H_WAS ? 8 : 7; lens[nops++] = n; at[parts * 2 + 1] += n; pc += n; parts++; at[parts * 2] = p->to; at[parts * 2 + 1] = words * 4; parts++; at[parts * 2] = pc; at[parts * 2 + 1] = 0; if (nops >= MOST - 1) break; continue; }
		lens[nops++] = n; at[parts * 2 + 1] += n; pc += n;
		if ((p->kind == K_MEM || p->kind == K_LDM) && !(p->op >> 20 & 1)) wrote = 1;
		if (p->kind == K_C && p->link && p->cc == 14) break;      /* interrupts may be allowed again: what follows looks for them first */
		if (p->kind == K_CEND || p->kind == K_BX) { if (p->cc < 14 && p->kind == K_BX) { if (nops < MOST - 1) continue; } break; }
		if ((p->kind == K_ALU || p->kind == K_MEM || p->kind == K_LDM) && p->wr & 0x8000) { if (p->cc < 14 && nops < MOST - 1) continue; break; }
		if (p->kind == K_B) { if (p->to == key && !p->link) { loops = 1; if (p->cc == 14 || wrote) break; } if (p->cc == 14) { if (p->link || (p->to ^ key) & 1 || parts > 8 || p->to == key) break; int seen = 0; for (int i = 0; i < nops; i++) if (ops[i].pc == (p->to & ~1u)) seen = 1; if (seen) break; if (nops >= MOST - 1) break; p->kind = K_NONE; pc = p->to & ~1u; parts++; at[parts * 2] = pc; at[parts * 2 + 1] = 0; continue; } }
		if (nops >= MOST - 1) break;
	}
	if (!nops) return NULL; pools(c);
	/* flags: what is read behind each instruction */
	Op *last = &ops[nops - 1]; int ends = last->kind == K_CEND || (last->cc == 14 && (last->kind == K_B || last->kind == K_BX || last->wr & 0x8000)); int live = ends ? last->kind == K_B ? last->link ? 0 : last->to == key ? FALL : flags_live(c, last->to, FALL) : FALL : flags_live(c, pc | thumb_, FALL);
	const int end_live = live; int top = 0; for (int again = 1; again;) { live = ends && last->kind == K_B && !last->link && last->to == key ? top : end_live;
		for (int i = nops - 1; i >= 0; i--) { Op *p = &ops[i]; if (p->kind == K_B && p->cc < 14) live |= p->link ? 0 : p->to == key ? top : flags_live(c, p->to, FALL & ~live); else if (p->kind == K_BX || p->wr & 0x8000) live = FALL; p->live = live; if (p->cc == 14 && p->kind != K_C && p->kind != K_CEND) live &= ~p->fw; live |= p->fr; }
		again = loops && live & ~top; top |= live; }
	/* registers */
	int uses[16] = { 0 }; u32 read = 0, written = 0; for (int i = 0; i < nops; i++) { Op *p = &ops[i]; if (p->kind == K_C || p->kind == K_CEND) { written |= p->wr; continue; } for (int g = 0; g < 15; g++) { uses[g] += (p->rd >> g & 1) + (p->wr >> g & 1); } read |= p->rd & ~written; if (p->cc < 14) read |= p->wr & ~written; else written |= p->wr; if (p->cc < 14) written |= 0; }
	static const u8 pool[8] = { 8, 9, 10, 11, 4, 5, 6, 7 }; memset(host, -1, sizeof host); all_dirty = 0; int carried = 0;
	for (int i = 0; i < 8; i++) { int b = -1; for (int g = 0; g < 15; g++) if (host[g] < 0 && uses[g] > 1 && (b < 0 || uses[g] > uses[b])) b = g; if (b < 0) break; host[b] = pool[i]; }
	u32 wr_all = 0; for (int i = 0; i < nops; i++) wr_all |= ops[i].wr; if (loops) for (int g = 0; g < 15; g++) if (host[g] >= 0 && wr_all >> g & 1) { all_dirty |= 1u << g; read |= 1u << g; if (1) carried = 1; }
	copies = NULL; if (loops && wrote) for (int i = 0; i < nops; i++) { Op *p = &ops[i]; u32 by = 1u << (p->op >> 16 & 15); if ((p->kind != K_MEM && p->kind != K_LDM) || p->op >> 20 & 1) continue; if (p->kind == K_MEM && !(p->op & 0x400000) && (p->op >> 25 & 7) == 0) by |= 1u << (p->op & 15); if (p->kind == K_MEM && (p->op >> 25 & 7) == 3) by |= 1u << (p->op & 15); if (by & wr_all) { copies = p; break; } }
	/* a loop that only waits: it reads, and nothing it has changed matters the next time */
	int idle = loops && nops < 16; if (idle) { u32 w = 0; int fw = 0; for (int i = 0; i < nops && idle; i++) { Op *p = &ops[i]; if (p->kind == K_C || p->kind == K_CEND || p->kind == K_LDM || p->kind >= K_MSR || p->link || (p->kind == K_MEM && !(p->op >> 20 & 1)) || (p->kind == K_MEM && p->wr & 1u << (p->op >> 16 & 15) && (p->op >> 12 & 15) != (p->op >> 16 & 15))) idle = 0; if (p->rd & wr_all & ~w) idle = 0; if (p->fr & ~fw) idle = 0; if (p->cc == 14) { w |= p->wr; fw |= p->fw; } else if (p->wr) idle = 0; } } (void)carried;

	if (!last_island || (u8 *)o - (u8 *)last_island > 1400) { while ((uintptr_t)o & 2) E(NOP); last_island = o; islands[nislands++] = o; island(); }
	u16 *begin = o; nlits = 0; while ((uintptr_t)o & 3) E(NOP); fl.kind = F_MEM; cyc = 0; dirty = all_dirty;
	u16 *stub = o; imm(key, 0); leave_to(jit_leave); lit_out(0); while ((uintptr_t)o & 2) E(NOP);
	u16 *entry = o; CMPPL(12); E(BF_ | ((stub - o - 2) & 255)); for (int g = 0; g < 15; g++) if (host[g] >= 0 && read >> g & 1) LDG(g, host[g]); if (copies) { copy_place(3); STF(3, C_COPY); } u16 *loop = o; int done = 0;
	for (int i = 0; i < nops; i++) {
		Op *p = &ops[i]; lit_room(); if (o - last_island > 700 && i + 1 < nops) { lit_out(1); E(0xA000 | (((uintptr_t)o & 2) ? 5 : 6)); E(NOP); last_island = o; islands[nislands++] = o; u16 *e = o; island(); E(NOP); u16 *b = e - 2; *b = 0xA000 | (o - b - 2); }
		const int before = (p->live & ~p->fw) | p->fr;
		if (p->kind == K_NONE) { cyc += p->cost; continue; }
		if (p->kind == K_C || p->kind == K_CEND) { in_c(p, before | (p->cc < 14 || p->fr ? p->fr : 0) | (p->live & FALL), p->kind == K_CEND, lens[i]); cyc = 0; if (p->kind == K_CEND) done = 1; continue; }
		if (p->kind == K_B) {
			u16 *over = NULL; if (p->cc < 14) { int y = test(p->cc); over = skip(y ? BF_ : BT_); }
			/* out of here; the way straight on finds all as it was */
			__typeof__(fl) keep = fl; const u32 dk = dirty; if (p->link) { imm((p->pc + lens[i]) | thumb_, 0); put(14, 0); } int want = p->link ? 0 : p->to == key ? top : p->cc < 14 ? flags_live(c, p->to, FALL) : p->live; cycles(cyc + p->cost);
			if (p->to == key && !p->link) { if (!idle) flags_out(top); if (idle) MOVI(0, 12); CMPPL(12); u16 *q = skip(BF_); E(0xA000 | ((loop - o - 2) & 0xFFF)); E(NOP); here(q); spill(all_dirty); copied(); { if ((uintptr_t)o & 2) E(NOP); E(0xD002); E(0xD103); E(0x412B); E(NOP); E(NOP); E(NOP); *(u32 *)o = key; ((u32 *)o)[1] = (u32)(uintptr_t)jit_leave; o += 4; } }
			else { flags_out(want); if (copies) { spill(dirty); copied(); dirty = 0; } link_exit(p->to, dirty); }
			fl = keep; dirty = dk; if (over) { if (o - over - 2 > 127) { /* too far: jump over it with a long one */ int n = o - over - 1; memmove(over + 4, over + 1, n * 2); return NULL; } here(over); cyc += 0; } else done = 1;
			continue; }
		u16 *over = NULL; u32 dk = dirty; __typeof__(fl) keep = fl; (void)keep;
		if (p->cc < 14) { change(p->wr, p->live | p->fr); if (p->fw) { flags_out(before | p->live); if (fl.kind != F_MEM) { /* still good for the question itself */ } } else if (fl.kind != F_MEM && (p->fr & ~cc_reads[p->cc] || (p->kind == K_ALU && (p->op >> 21 & 15) >= 5 && (p->op >> 21 & 15) <= 7) || (p->op >> 5 & 127) == 3)) flags_out(p->fr & (fl.kind == F_CMP ? FALL : FN | FZ)); int y = test(p->cc); over = skip(y ? BF_ : BT_); if (p->fw) fl.kind = F_MEM; }
		else { change(p->wr, before); if (p->fw && fl.kind != F_MEM) { int stay = p->live & ~p->fw & (fl.kind == F_CMP ? FALL : FN | FZ); if (stay) { flags_out(stay); } if (fl.kind == F_RES || 1) { if (!(p->fr & ~0)) fl.kind = F_MEM; else { flags_out(p->fr & (fl.kind == F_CMP ? FALL : FN | FZ)); fl.kind = F_MEM; } } } else if (p->fr && fl.kind != F_MEM) { flags_out(p->fr & (fl.kind == F_CMP ? FALL : FN | FZ)); } }
		cyc += p->cost; int jumps = 0;
		switch (p->kind) {
		case K_ALU: alu(p); jumps = (p->wr >> 15 & 1) ? 1 : 0; break;
		case K_MEM: memory(p); jumps = (p->wr >> 15 & 1) ? 2 : 0; break;
		case K_LDM: if (p->slow) {                       /* it went to devices before: where to now? */
				const u32 was = dirty; spill(was); int b = get(p->op >> 16 & 15, 0); if (b) MOV(b, 0); E(0x4029); E(0x4019); SHLR(0); CMPEQI(1); u16 *out = skip(BF_); many(p); const u32 d = dirty; u16 *end = o; E(0xA000); E(NOP); here(out);
				STF(12, C_LEFT); MOVI(thumb_, 0); STF(0, C_THUMB); imm(p->pc + lens[i], 0); STG(0, 15); imm((p->op & 0x0FFFFFFF) | 14u << 28, 5); imm(p->pc, 6); imm((u32)(uintptr_t)arm_many, 0); JSRR(0); MOV(14, 4); LDF(C_LEFT, 12); reload(); *end |= (o - end - 2) & 0xFFF; dirty = d | was; break; }
			many(p); jumps = (p->wr >> 15 & 1) ? 2 : 0; break;
		case K_MUL: { int rn = p->op >> 16 & 15, a = get(p->op & 15, 0), b = get(p->op >> 8 & 15, 1); NM(0x0007, a, b); int d = dst(rn, 2); if (p->op & 0x200000) { int q = get(p->op >> 12 & 15, 1); E(0x001A); if (q != d) { MOV(0, d); ADDR(q, d); } else ADDR(0, d); } else E(0x001A | d << 8); put(rn, d); if (p->fw) { fl.kind = F_RES; fl.a = rn; fl.imm = 0; } break; }
		case K_MULL: { int hi = p->op >> 16 & 15, lo = p->op >> 12 & 15, a = get(p->op & 15, 0), b = get(p->op >> 8 & 15, 1); NM(p->op & 0x400000 ? 0x300D : 0x3005, a, b); E(0x001A | 2 << 8); E(0x000A | 3 << 8); if (p->op & 0x200000) { int q = get(lo, 0), r = get(hi, 1); E(0x0008); ADDC(q, 2); ADDC(r, 3); } put(lo, 2); put(hi, 3); if (p->live & p->fw) { STF(3, C_FN); ORR(3, 2); STF(2, C_FZ); fl.kind = F_MEM; } break; }
		case K_SMUL: { int a = get(p->op & 15, 0), b = get(p->op >> 8 & 15, 1); if (p->op & 0x20) { SWAPW(a, 0); a = 0; } if (p->op & 0x40) { SWAPW(b, 1); b = 1; } NM(0x200F, a, b); int rn = p->op >> 16 & 15, d = dst(rn, 2); E(0x001A | d << 8); put(rn, d); break; }
		case K_CLZ: { int a = get(p->op & 15, 1); if (a != 1) MOV(a, 1); imm((u32)(uintptr_t)jit_clz, 0); JSRR(0); E(NOP); put(p->op >> 12 & 15, 0); break; }
		case K_MRS: imm((u32)(uintptr_t)jit_mrs, 0); JSRR(0); E(NOP); put(p->op >> 12 & 15, 0); break;
		case K_MSR: {                                   /* mostly only interrupts on or off: done at once if none waits. Else the whole thing in C, and out of here */
			int a = get(p->op & 15, 0); if (a) MOV(a, 0); imm((u32)(uintptr_t)jit_msr, 1); JSRR(1); E(NOP); u16 *ok = skip(BT_); __typeof__(fl) k2 = fl;
			if (fl.kind != F_MEM) { E(0x2F06); flags_out(fl.kind == F_CMP ? FALL : FN | FZ); E(0x60F6); } spill(dirty); cycles(cyc); imm(p->pc + 4, 2); leave_to(jit_msr_slow); fl = k2; here(ok); break; }
		case K_OFF: case K_ON: case K_WAS: {            /* the function that is called, in its place */
			u16 *stay = NULL; LDF(C_IRQOFF, 1); MOVI(7, 3); SHLD(3, 1); if (p->kind == K_WAS) { int a = get(0, 0); if (a) MOV(a, 0); MOVI(-7, 3); E(0xC980); SHLD(3, 0); STF(0, C_IRQOFF); } else { MOVI(p->kind == K_OFF, 2); STF(2, C_IRQOFF); }
			put(0, 1); imm((p->pc + lens[i]) | thumb_, 2); put(14, 2); if (p->kind == K_OFF) break; if (p->kind == K_WAS) { TSTR(0, 0); stay = skip(BF_); }
			imm((u32)(uintptr_t)jit_may, 0); JSRR(0); E(NOP); u16 *none = skip(BT_); __typeof__(fl) k2 = fl;
			if (fl.kind != F_MEM) flags_out(fl.kind == F_CMP ? FALL : FN | FZ); spill(dirty); cycles(cyc); imm((p->pc + lens[i]) | thumb_, 0); leave_to(jit_leave); fl = k2; here(none); if (stay) here(stay); break; }
		case K_SWP: { const int a_ = p->op >> 16 & 15, nine = c->nine; int b = get(a_, 1); if (b != 1) MOV(b, 1); if (!nine) { LDF(C_BIAS, 0); ADDR(0, 1); } E(NOP); NM(0x6000, 2, 1); EXTUB(2, 2); E(0x2F26); b = get(a_, 1); if (b != 1) MOV(b, 1); if (!nine) { LDF(C_BIAS, 0); ADDR(0, 1); } int q = get(p->op & 15, 2); E(NOP); NM(0x2000, 1, q); E(0x60F6); put(p->op >> 12 & 15, 0); break; }
		case K_BX: { if ((p->op & 15) == 15) imm((p->pc + (thumb_ ? 4 : 8)) & ~3u, 0); else { int a = get(p->op & 15, 0); if (a) MOV(a, 0); } if (p->link) { imm((p->pc + lens[i]) | thumb_, 2); put(14, 2); } jumps = 3; break; }
		}
		if (jumps) { __typeof__(fl) k2 = fl; u32 d2 = dirty; /* where to: in r0 */
			if (jumps == 1 || (jumps == 2 && !c->nine)) { MOVI(thumb_ ? -2 : -4, 1); ANDR(1, 0); if (thumb_) E(0xCB01); } else { E(0xC801); u16 *q = skip(BF_); MOVI(-4, 1); ANDR(1, 0); here(q); } if (fl.kind != F_MEM) { E(0x2F06); flags_out(fl.kind == F_CMP ? FALL : FN | FZ); E(0x60F6); } spill(dirty); cycles(cyc); leave_to(jit_jump); fl = k2; dirty = d2; if (!over) done = 1; else dirty = dk; }
		if (over && p->fw) { flags_out(p->live & p->fw); fl.kind = F_MEM; }
		if (over) { if (o - over - 2 > 127) { lit_out(1); if (o - over - 2 > 127) return NULL; } here(over); }
	}
	if (!done) { flags_out(live = flags_live(c, pc | thumb_, FALL)); cycles(cyc); if (copies) { spill(dirty); copied(); dirty = 0; } link_exit(pc | thumb_, dirty); }
	lit_out(0);
	if (lit_hi) { parts++; at[parts * 2] = lit_lo; at[parts * 2 + 1] = lit_hi - lit_lo; }
	Block *b = &blocks[nblocks]; b->key = key; b->nine = c->nine; b->code = entry; b->dead = 0; b->link = 0; b->epoch = epoch_; b->parts = parts + 1; parts_at -= (parts + 1) * 3; b->at = parts_at; memcpy(parts_at, at, (parts + 1) * 8);
	for (int i = 0; i <= parts; i++) { u32 room = at[i * 2 + 1]; const u8 *p = mem_at(c, at[i * 2], &room, 0); b->at[(parts + 1) * 2 + i] = p ? where(p) : ~0u; if (p) mark(where(p), room); if (p && where(p) != ~0u) for (u32 g = where(p) >> 12; g <= (where(p) + room - 1) >> 12; g++) if (!pages[g] || node[pages[g]].block != nblocks) { node[nnodes].block = nblocks; node[nnodes].next = pages[g]; pages[g] = nnodes++; } } b->sum = sum_of(b); int h = KEYHASH(key); b->next = heads[h]; heads[h] = nblocks++; jit_flush_icache(begin, (u8 *)o - (u8 *)begin); jit_stats.blocks++; jit_stats.bytes = (u8 *)o - (u8 *)code_base; return b;
}
static Block *find(Cpu *c, u32 key) {
	u16 *to = &heads[KEYHASH(key)]; for (int i = *to; i; i = blocks[i].next) { Block *b = &blocks[i]; if (b->dead) { *to = b->next; continue; } to = &b->next; if (b->key != key || b->nine != c->nine || b->dead) continue; if (b->epoch == epoch_) return b; jit_stats.again++; if (sum_of(b) == b->sum) { b->epoch = epoch_; for (int w = 0; w < b->parts; w++) mark(b->at[b->parts * 2 + w], b->at[w * 2 + 1]); return b; } b->dead = 1; }
	return make(c, key);
}
const void *jit_find(Cpu *c, u32 key) {
	if (!(key & 1)) key &= ~3u; if (c->left <= 0) { c->r[15] = key & ~1u; c->thumb = key & 1; return NULL; } Block *b = find(c, key); if (!b) { c->r[15] = key & ~1u; c->thumb = key & 1; return NULL; } Place *t = &jit_tables[c->nine][key >> 1 & ((1 << J_HASH) - 1)]; t->key = key; t->code = b->code; return b->code;
}
const void *jit_link(Cpu *c, u32 *site) {
	u32 key = site[1]; int f = jit_stats.flushes; if (c->left <= 0) { c->r[15] = key & ~1u; c->thumb = key & 1; return NULL; } Block *b = find(c, key); if (!b) { c->r[15] = key & ~1u; c->thumb = key & 1; return NULL; }
	if (f != (int)jit_stats.flushes) return b->code;
	int l = link_free; if (l) link_free = link_next[l]; else { if (nlinks >= LINKS) unlink_all(); l = nlinks++; }
	*site = (u32)(uintptr_t)b->code; link_site[l] = site; link_next[l] = b->link; b->link = l; return b->code;
}
int jit_is_code(u32 pc) { return pc >= (u32)(uintptr_t)code_base && pc < (u32)(uintptr_t)code_end; }

/* ---- accesses to what is not plain memory */
#define TO7(a) ((a) - arm7.bias)
static u32 s_r8(u32 a, Cpu *c) { return (s8)mem_read(c, a - c->bias, 0); } static u32 s_r16(u32 a, Cpu *c) { return (s16)mem_read(c, (a - c->bias) & ~1u, 1); }
static u32 s_r32(u32 a, Cpu *c) { a -= c->bias; u32 v = mem_read(c, a & ~3u, 2); int n = (a & 3) * 8; return n ? v >> n | v << (32 - n) : v; }
static void s_w8(u32 a, Cpu *c, u32 v) { mem_write(c, a - c->bias, v & 255, 0); } static void s_w16(u32 a, Cpu *c, u32 v) { mem_write(c, (a - c->bias) & ~1u, v & 0xFFFF, 1); } static void s_w32(u32 a, Cpu *c, u32 v) { mem_write(c, (a - c->bias) & ~3u, v, 2); }
static const void *const s_fn[2][3] = { { s_w8, s_w16, s_w32 }, { s_r8, s_r16, s_r32 } };
static struct { u16 insn; u16 *code; } thunks[512]; static int nthunks, thunk_epoch = -1;
typedef struct { int load, size, n, m, kind, disp; } Acc;      /* kind: 0 @Rm, 1 @(r0,Rm), 2 @(disp,Rm), 3 @Rm+ or @-Rm. m: the address, n: the value */
static int access_of(u16 i, Acc *a) {
	int n = i >> 8 & 15, m = i >> 4 & 15, k = i & 15; a->size = k & 3; a->disp = 0;
	switch (i >> 12) { case 6: if ((k & 3) == 3 || k > 6) return 0; a->load = 1; a->n = n; a->m = m; a->kind = k < 3 ? 0 : 3; return 1; case 2: if ((k & 3) == 3 || k > 6) return 0; a->load = 0; a->n = m; a->m = n; a->kind = k < 3 ? 0 : 3; return 1;
	case 0: if ((k & 3) == 3) return 0; if (k >> 2 == 3) { a->load = 1; a->n = n; a->m = m; } else if (k >> 2 == 1) { a->load = 0; a->n = m; a->m = n; } else return 0; a->kind = 1; return 1;
	case 5: a->load = 1; a->n = n; a->m = m; a->kind = 2; a->size = 2; a->disp = k * 4; return 1; case 1: a->load = 0; a->n = m; a->m = n; a->kind = 2; a->size = 2; a->disp = k * 4; return 1; }
	return 0;
}
static u16 *thunk(u16 insn, const Acc *a) {
	if (thunk_epoch != (int)jit_stats.flushes) { nthunks = 0; thunk_epoch = jit_stats.flushes; } for (int i = 0; i < nthunks; i++) if (thunks[i].insn == insn) return thunks[i].code;
	if (nthunks == 512 || (u8 *)thunk_at > (u8 *)code_end - 128) return NULL; u16 *keep = o, *t; o = thunk_at; if ((uintptr_t)o & 2) E(NOP); t = o; nlits = 0;
	if (!a->load) MOV(a->n, 3); if (a->m != 1) MOV(a->m, 1); if (a->kind == 1) ADDR(0, 1); if (a->disp) ADDI(a->disp, 1);
	/* most often it is main memory all the same, or the one of the ARM7 */
	MOV(1, 0); E(0x4029); E(0x4019); E(0xC91E); CMPEQI(2); u16 *far = skip(BF_); if (a->load) NM(0x6000 | a->size, a->n, 1); else NM(0x2000 | a->size, 1, 3); E(0x000B); E(NOP); here(far);
	for (int r = 4; r < 8; r++) E(0x2F06 | r << 4); E(0x4F22); STF(12, C_LEFT); MOV(1, 4); if (!a->load) MOV(3, 6); imm((u32)(uintptr_t)s_fn[a->load][a->size], 0); JSRR(0); MOV(14, 5); E(0x4F26); for (int r = 7; r > 3; r--) E(0x60F6 | r << 8);
	if (a->load && a->n) MOV(0, a->n); E(0x000B); LDF(C_LEFT, 12); lit_out(0); thunks[nthunks].insn = insn; thunks[nthunks++].code = t; jit_flush_icache(t, (u8 *)o - (u8 *)t); thunk_at = o; o = keep; return t;
}
u32 jit_fault_pc;
/* x: T, macl, mach, pr, r0 to r15, where it goes on, r2 once more */
void jit_fault(u32 *x) {
	u32 pc = jit_fault_pc; u16 *p = (u16 *)(uintptr_t)pc, insn = *p; Acc a = { 0 }; x[20] = pc; Cpu *c = (Cpu *)(uintptr_t)x[18]; jit_stats.faults++;
	if (!access_of(insn, &a) || (c != &arm9 && c != &arm7)) { fatal("jit: %04x at %08x", insn, (unsigned)pc); } u32 *R = x + 4; u32 at = R[a.m] + (a.kind == 1 ? R[0] : 0) + a.disp; c->left = R[12]; x[20] = pc + 2; const u32 was = jit_stats.flushes;
	if (a.kind == 3 || (a.kind == 2 && a.m == 3)) {                              /* one of a list */
		if (a.load) { u32 v = mem_read(c, (at - c->bias) & ~3u, 2); R[a.m] += 4; R[a.n] = v; if (a.n == 2) x[21] = v; } else mem_write(c, (at - c->bias) & ~3u, R[a.n], 2);
		static u32 last; static int times; Block *b = NULL; if (last == pc) times++; else times = 0; last = pc; static u8 count[256]; if (++count[pc >> 1 & 255] < 12) { R[12] = c->left; return; } count[pc >> 1 & 255] = 0;
		for (int i = nblocks - 1; i > 0; i--) if (pc >= (u32)(uintptr_t)blocks[i].code && (!b || blocks[i].code > b->code)) b = &blocks[i];
		if (b && !b->dead) { Op q; u32 w = 0; for (int k = 0; k < b->parts; k++) { u32 g = b->at[k * 2], e = g + b->at[k * 2 + 1]; while (g < e) { int n = fetch(c, g, b->key & 1, &q); if (!n) break; if (is_slow(g | (b->key & 1))) w += (at - c->bias) >> 25 != 1;       /* known from another block; or it knows, and there is a hole in the memory */ else if (q.kind == K_LDM) { for (int i = ((g | (b->key & 1)) >> 1) & 255, z = 0; z < 4; z++, i = (i + 1) & 255) if (!slow_key[i] || z == 3) { slow_key[i] = (g | (b->key & 1)) | 1u << 31; break; } w++; } g += n; } } if (w) kill(b); }
		R[12] = c->left; return; }
	if (a.load) { u32 v = a.size == 2 ? s_r32(at, c) : a.size ? s_r16(at, c) : s_r8(at, c); R[a.n] = v; if (a.n == 2) x[21] = v; } else { u32 v = R[a.n]; if (a.size == 2) s_w32(at, c, v); else if (a.size) s_w16(at, c, v); else s_w8(at, c, v); }
	R[12] = c->left;
	/* from now on a call: what stood before it is done in its shadow */
	if ((u8 *)p >= (u8 *)code_end - THUNKS) return;      /* askew, in one of these calls */
	u16 *t = thunk(insn, &a); if (!t || was != jit_stats.flushes || slows_n > (1 << J_SLOW) * 3 / 4) return; u16 *is = NULL; int best = 1 << 20; for (int i = nislands - 1; i >= 0; i--) { int d = abs((int)(islands[i] - p)); if (d < best) { best = d; is = islands[i]; } } int d = is ? is - (p - 1) - 2 : 9999; if (d < -2040 || d > 2040) return;
	u32 from = pc + 2; int h = (from * 4 & ((1 << J_SLOW) - 1) << 3) >> 3; int k = 0; while (jit_slows[h].key && k < 60) h++, k++; if (k == 60 || h >= (1 << J_SLOW) + 63) return;
	jit_slows[h].code = t; jit_slows[h].key = from; slows_n++; u16 x0 = p[-1]; p[0] = x0; p[-1] = 0xB000 | (d & 0xFFF); jit_flush_icache(p - 1, 4);
}
int jit_start(void) {
	blocks = calloc(BLOCKS, sizeof *blocks); link_site = malloc(LINKS * 4); link_next = malloc(LINKS * 2); parts_base = malloc(PARTS * 4); node = malloc(NODES * sizeof *node); code_base = jit_code_space(CODE_SIZE); if (!blocks || !link_site || !link_next || !parts_base || !node || !code_base) return 0; code_end = code_base + CODE_SIZE / 2; flush(); jit_stats.flushes = 0; return 1;
}
void cpu_run(Cpu *c) {
	while (c->left > 0) { if (c->ie & c->iff && c->ime && !c->irq_off) { cpu_irq(c); hle_irq(c); if (c->left <= 0) return; } if (c->halted) return; const u32 key = c->r[15] | c->thumb; const Place *t = &jit_tables[c->nine][key >> 1 & ((1 << J_HASH) - 1)]; const void *q = t->key == key ? t->code : jit_find(c, key); if (q) jit_enter(c, q); else arm_step(c); }
}


#ifdef PROFILE
/* which pieces of the program take the time */
int printf(const char *, ...); static u16 *took; void jit_took(u32 pc) { if (!took) return; took[(pc - (u32)(uintptr_t)code_base) >> 5 & 0xFFFF]++; }
void jit_took_start(void) { static u16 t[0x10000]; took = t; }
void jit_took_end(u32 all) {
	static u32 n[BLOCKS]; for (int i = 0; i < 0x10000; i++) if (took[i]) { u8 *at = (u8 *)code_base + i * 32 + 16; int b = 0; for (int k = 0; k < nblocks; k++) if ((u8 *)blocks[k].code <= at && (!b || blocks[k].code > blocks[b].code)) b = k; n[b] += took[i]; }
	for (int r = 0; r < 20; r++) { int m = 0; for (int i = 0; i < nblocks; i++) if (n[i] > n[m]) m = i; if (!n[m]) break; printf("PROF block %08x %u %s\n", (unsigned)blocks[m].key, (unsigned)n[m], blocks[m].dead ? "dead" : ""); n[m] = 0; }
}
#endif
