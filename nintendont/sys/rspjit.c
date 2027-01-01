/* Translates programs of the signal processor into code of the SH-4.
 *
 * Its instruction memory is small and is loaded anew all the time, so everything that is translated belongs to a whole
 * picture of these 4 KB (Image), found again by its sum. A block ends at the first jump; from block to block it goes
 * through the table of the image, so nothing needs to be joined or separated.
 *
 * Vector instructions: the eight lanes one after the other, without loops. Multiplications that add up are done
 * together, lane by lane, with the accumulator in registers. Results, accumulator and flags that nobody reads before
 * they are written again are not stored (live). What is rare goes to the functions of rsp.c.
 *
 * r14 = rsp, r13 = rsp + 64, r12 = DMEM, r11 = 0xFFF, r10 = ctl, r9 = where a jump goes on; r6, r7 = &v[8], &v[24];
 * r4, r5, r8 have scalar registers (memory has them, too); vectors use r1-r5, r8, r9.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stdlib.h>
#include "rsp.h"
#ifdef RSP_JIT
void jit_flush_icache(void *at, u32 n);
#define CODE (512 << 10)
#define IMAGES 12
#define MOST 60
typedef struct { u32 sum[2], used; u16 *at[1024]; } Image;
static Image *images, *cur; static u16 *base, *end, *o, *leave_, *miss_; static u32 clock_, flushes;
static int (*enter)(void *code);
static struct { u16 **table; s32 left; void *leave; void *fn[13]; } ctl;    /* in reach of r10 */
enum { L_TIME, L_MISS, L_STOP, L_ONE, L_NEW };      /* why the code was left */
int rsp_new = 1, rsp_jit_off;                       /* the instruction memory has changed */
struct { u32 blocks, bytes, images; } rsp_jit_stats;

#define E(x) do { u16 x_ = (u16)(x); *o++ = x_; } while (0)
#define MOV(m, n) E(0x6003 | (n) << 8 | (m) << 4)
#define MOVI(i, n) E(0xE000 | (n) << 8 | ((i) & 255))
#define ADD(m, n) E(0x300C | (n) << 8 | (m) << 4)
#define ADDI(i, n) E(0x7000 | (n) << 8 | ((i) & 255))
#define SUB(m, n) E(0x3008 | (n) << 8 | (m) << 4)
#define AND(m, n) E(0x2009 | (n) << 8 | (m) << 4)
#define OR(m, n) E(0x200B | (n) << 8 | (m) << 4)
#define XOR(m, n) E(0x200A | (n) << 8 | (m) << 4)
#define NOT(m, n) E(0x6007 | (n) << 8 | (m) << 4)
#define NEG(m, n) E(0x600B | (n) << 8 | (m) << 4)
#define TST(m, n) E(0x2008 | (n) << 8 | (m) << 4)
#define TSTI0(i) E(0xC800 | (i))
#define ANDI0(i) E(0xC900 | (i))
#define ORI0(i) E(0xCB00 | (i))
#define XORI0(i) E(0xCA00 | (i))
#define CMPEQ(m, n) E(0x3000 | (n) << 8 | (m) << 4)
#define CMPGT(m, n) E(0x3007 | (n) << 8 | (m) << 4)     /* n > m */
#define CMPGE(m, n) E(0x3003 | (n) << 8 | (m) << 4)
#define CMPHI(m, n) E(0x3006 | (n) << 8 | (m) << 4)
#define CMPPL(n) E(0x4015 | (n) << 8)
#define CMPPZ(n) E(0x4011 | (n) << 8)
#define MOVT(n) E(0x0029 | (n) << 8)
#define SHLL(n) E(0x4000 | (n) << 8)
#define SHLR(n) E(0x4001 | (n) << 8)
#define SHLL2(n) E(0x4008 | (n) << 8)
#define SHLL8(n) E(0x4018 | (n) << 8)
#define SHLL16(n) E(0x4028 | (n) << 8)
#define SHLR16(n) E(0x4029 | (n) << 8)
#define SHAD(m, n) E(0x400C | (n) << 8 | (m) << 4)
#define SHLD(m, n) E(0x400D | (n) << 8 | (m) << 4)
#define EXTSW(m, n) E(0x600F | (n) << 8 | (m) << 4)
#define EXTUB(m, n) E(0x600C | (n) << 8 | (m) << 4)
#define EXTUW(m, n) E(0x600D | (n) << 8 | (m) << 4)
#define SWAPW(m, n) E(0x6009 | (n) << 8 | (m) << 4)
#define LDL(d, m, n) E(0x5000 | (n) << 8 | (m) << 4 | (d) >> 2)
#define STL(m, d, n) E(0x1000 | (n) << 8 | (m) << 4 | (d) >> 2)
#define LDX(m, n, size) E(0x000C | (n) << 8 | (m) << 4 | (size))    /* @(r0,m): 0 byte, 1 half, 2 word, with sign */
#define STX(m, n, size) E(0x0004 | (n) << 8 | (m) << 4 | (size))    /* m to @(r0,n) */
#define JSR(n) E(0x400B | (n) << 8)
#define JMP(n) E(0x402B | (n) << 8)
#define NOP() E(9)
#define BT(at) E(0x8900 | (((at) - o - 2) & 255))
#define BF(at) E(0x8B00 | (((at) - o - 2) & 255))
/* a short way forward: SKIP(T or F) ... HERE */
#define SKIP_T(n) u16 *n = o; E(0x8900)
#define SKIP_F(n) u16 *n = o; E(0x8B00)
#define HERE(n) (*n |= (o - n - 2) & 255)

static void small(int v, int n) {                   /* a constant; may use r0. Leaves T alone */
	if (v >= -128 && v < 128) { MOVI(v, n); return; }
	if (v == (s16)v) { MOVI(v >> 8, 0); SHLL8(0); if (v & 255) ORI0(v & 255); if (n) MOV(0, n); return; }
	MOVI(v >> 24, 0); SHLL8(0); ORI0(v >> 16 & 255); SHLL8(0); if (v & 0xFF00) ORI0(v >> 8 & 255); SHLL8(0); if (v & 255) ORI0(v & 255); if (n) MOV(0, n);
}

/* ---- scalar registers */
static s8 slot[3]; static const u8 slot_reg[3] = { 4, 5, 8 }; static int next_slot, bases;
static void ctx_ld(int r, int n) { if (r < 16) LDL(r * 4, 14, n); else LDL((r - 16) * 4, 13, n); }
static void ctx_st(int m, int r) { if (r < 16) STL(m, r * 4, 14); else STL(m, (r - 16) * 4, 13); }
static void forget(void) { slot[0] = slot[1] = slot[2] = -1; }
static int place(int not1, int not2) { do next_slot = (next_slot + 1) % 3; while (slot_reg[next_slot] == not1 || slot_reg[next_slot] == not2); return next_slot; }
static int get(int r, int tmp, int other) {         /* the host register that has it; other: this one is still needed */
	if (!r) { MOVI(0, tmp); return tmp; }
	for (int i = 0; i < 3; i++) if (slot[i] == r) return slot_reg[i];
	int s = place(other, -1); slot[s] = r; ctx_ld(r, slot_reg[s]); return slot_reg[s];
}
static int def(int r, int a, int b) { for (int i = 0; i < 3; i++) if (slot[i] == r) slot[i] = -1; int s = place(a, b); slot[s] = r; return slot_reg[s]; }
static void put(int m, int r) { int d = def(r, -1, -1); MOV(m, d); ctx_st(d, r); }

/* ---- ways out, and calls */
static void leave(int why) { MOVI(why, 1); LDL(8, 10, 2); JMP(2); NOP(); }      /* r0: where it goes on */
static void go_r0(void) { LDL(0, 10, 1); LDX(1, 1, 2); JMP(1); NOP(); }
static void call(void *f, u32 op) {
	int k = 0; while (k < 13 && ctl.fn[k] && ctl.fn[k] != f) k++;
	small(op, 4); if (k < 13) { ctl.fn[k] = f; LDL(12 + k * 4, 10, 1); } else { small((s32)(size_t)f, 1); } JSR(1); NOP();
	slot[0] = slot[1] = -1; bases = 0;
}
/* the slow way for something that was done fast otherwise: behind the block */
static struct { u16 *from, *back; void *f; u32 op; s8 slot[3]; u8 bases; } slow[64]; static int nslow;
static void unless_t(void *f, u32 op) { SKIP_T(a); slow[nslow].from = o; E(0); NOP(); HERE(a); slow[nslow].f = f; slow[nslow].op = op; slow[nslow].back = NULL; nslow++; }   /* if T is not set */
static void slow_back(void) { slow[nslow - 1].back = o; memcpy(slow[nslow - 1].slot, slot, 3); slow[nslow - 1].bases = bases; }
static void bases_now(int which) { if (which & 1 && !(bases & 1)) { MOVI(1, 6); SHLL8(6); ADD(14, 6); } if (which & 2 && !(bases & 2)) { MOVI(2, 7); SHLL8(7); ADD(14, 7); } bases |= which; }
static int limit = 1200, too_far;
static void slows(void) {
	for (int i = 0; i < nslow; i++) {
		if (o - slow[i].from > 2000) too_far = 1;
		*slow[i].from = 0xA000 | ((o - slow[i].from - 2) & 0xFFF); int was = slow[i].bases; call(slow[i].f, slow[i].op); bases_now(was);
		for (int k = 0; k < 3; k++) if (slow[i].slot[k] > 0) ctx_ld(slow[i].slot[k], slot_reg[k]);
		if (o - slow[i].back > 2000) too_far = 1; E(0xA000 | ((slow[i].back - o - 2) & 0xFFF)); NOP();
	}
	nslow = 0;
}

/* ---- functions in C */
#define DB(a) (dmem[((a) & 4095) ^ 3])
static void c_memory(u32 op) {                      /* scalar loads and stores at odd places */
	u32 *r = rsp.r, at = r[op >> 21 & 31] + (s16)op, v = 0; int rt = op >> 16 & 31, k = op >> 26, n = (k & 3) + 1;
	if (k < 40) { for (int i = 0; i < n; i++) v = v << 8 | DB(at + i); if (k == 33) v = (s16)v; if (rt) r[rt] = v; } else for (int i = 0; i < n; i++) DB(at + i) = r[rt] >> (n - 1 - i) * 8;
}
static int c_mfc0(u32 op) { u32 v = rsp_mfc0(op >> 11 & 15); if (op >> 16 & 31) rsp.r[op >> 16 & 31] = v; return rsp.polls > 100 ? L_STOP : 0; }
static int c_mtc0(u32 op) { rsp_mtc0(op >> 11 & 15, rsp.r[op >> 16 & 31]); return sp.status & SPS_HALT ? L_STOP : rsp_new ? L_NEW : 0; }
static int c_break(u32 op) { (void)op; sp.status |= SPS_HALT | SPS_BROKE; if (sp.status & SPS_INTR) mi_raise(MI_SP); return L_STOP; }

/* ---- what an instruction reads and writes: vectors in the lower 32 bits */
typedef u64 Set;
#define AL (1ull << 32)
#define AH (1ull << 33)
#define CO (1ull << 34)
#define NE (1ull << 35)
#define CL (1ull << 36)
#define CH (1ull << 37)
#define CE (1ull << 38)
#define ALL (AL | AH | CO | NE | CL | CH | CE | 0xFFFFFFFFu)
#define VR(n) (1ull << (n))
#define IS_VEC(op) ((op) >> 25 == 0x25)
#define FN(op) ((op) & 63)
#define EL(op) ((op) >> 21 & 15)
#define T_(op) ((op) >> 16 & 31)
#define S_(op) ((op) >> 11 & 31)
#define D_(op) ((op) >> 6 & 31)
static Set reads(u32 op) {
	if (op >> 26 == 50) { int k = op >> 11 & 31; return k == 4 && !(op >> 7 & 15) ? VR(T_(op)) : k > 10 ? ALL : VR(T_(op)); }
	if (op >> 26 == 58) return (op >> 11 & 31) > 10 ? ALL : VR(T_(op));
	if (op >> 26 == 18 && !IS_VEC(op)) { int k = op >> 21 & 31; return k == 2 || k == 6 ? CO | NE | CL | CH | CE : VR(op >> 11 & 31); }
	if (op >> 26 == 16 || (op >> 26 == 0 && FN(op) == 13)) return ALL;
	if (!IS_VEC(op)) return 0;
	Set v = VR(S_(op)) | VR(T_(op)); int f = FN(op);
	if (f < 2 || (f > 3 && f < 8)) return v;
	if (f < 16) return f == 3 ? v : v | AL | AH;
	switch (f) {
	case 16: case 17: return v | CO; case 19: case 20: case 21: case 38: case 37: return v; case 29: return AL | AH;
	case 32: case 35: return v | CO | NE; case 33: case 34: return v | NE; case 36: return v | CO | NE | CL | CH | CE; case 39: return v | CL;
	case 55: case 63: return 0;
	}
	if (f >= 48) return VR(T_(op)) | VR(D_(op));      /* one lane is written */
	return v;
}
static Set kills(u32 op) {
	if (!IS_VEC(op)) return 0;
	int f = FN(op); Set d = VR(D_(op));
	if (f < 16) return (f < 8 && f != 2) ? d | AL | AH : d;
	switch (f) { case 16: case 17: case 20: case 21: case 39: return d | AL | CO | NE; case 29: return d; case 32: case 33: case 34: case 35: return d | AL | CO | NE | CL | CH; case 36: return d | AL | CO | NE | CE; case 37: case 38: return d | AL | CO | NE | CL | CH | CE; case 55: case 63: return 0; }
	return f >= 48 ? (f < 55 ? AL : f == 55 ? 0 : d | AL) : d | AL;
}
static int is_jump(u32 op) { int k = op >> 26; return (k >= 1 && k <= 7) || (k == 0 && (FN(op) == 8 || FN(op) == 9)); }
static u32 word_at(u32 pc) { return spmem[1024 + (pc >> 2 & 1023)]; }
static Set live_at(u32 pc, int depth) {             /* what may be read from here on */
	Set live = 0, open = ALL;
	for (int n = 0; n < 24 && open; n++, pc += 4) {
		u32 op = word_at(pc); int k = op >> 26;
		if (is_jump(op)) {
			u32 d = word_at(pc + 4); live |= reads(d) & open; open &= ~kills(d); if (k == 0 || !depth || is_jump(d)) break;
			if (k == 2 || k == 3) { pc = (op << 2 & 0xFFC) - 4; continue; }
			return live | (open & (live_at(pc + 4 + (s16)op * 4, depth - 1) | live_at(pc + 8, depth - 1)));
		}
		live |= reads(op) & open; open &= ~kills(op);
	}
	return live | open;
}

/* ---- vectors */
static const u8 lane_of[16][8] = {
	{ 0, 1, 2, 3, 4, 5, 6, 7 }, { 0, 1, 2, 3, 4, 5, 6, 7 }, { 0, 0, 2, 2, 4, 4, 6, 6 }, { 1, 1, 3, 3, 5, 5, 7, 7 },
	{ 0, 0, 0, 0, 4, 4, 4, 4 }, { 1, 1, 1, 1, 5, 5, 5, 5 }, { 2, 2, 2, 2, 6, 6, 6, 6 }, { 3, 3, 3, 3, 7, 7, 7, 7 },
};
static Set zero;                                    /* flags that are known to be 0 in all lanes */
#define VOFF(v, i) ((((v) & 15) - 8) * 16 + (i) * 2)
#define VBASE(v) ((v) < 16 ? 6 : 7)
#define NEED(v) (1 << ((v) >> 4))
static void vld(int v, int i, int n) { MOVI(VOFF(v, i), 0); LDX(VBASE(v), n, 1); }
static void vst(int m, int v, int i) { MOVI(VOFF(v, i), 0); STX(m, VBASE(v), 1); }
#define A_BASE 9                                    /* &rsp.al, and from there: */
#define A_AH 16
#define A_CO 48
#define A_NE 56
#define A_CL 64
#define A_CH 72
#define A_CE 80
static void acc_base(void) { MOVI(5, A_BASE); SHLL8(A_BASE); SHLR(A_BASE); ADD(14, A_BASE); }      /* 640 */
static void st_al(int m, int i) { if (m) MOV(m, 0); E(0x8100 | A_BASE << 4 | i); }
static void st_flag(int m, int which, int i) { MOVI(which + i, 0); STX(m, A_BASE, 0); }
static void clear_flags(Set which) {                /* all lanes; which are not already */
	which &= ~zero; if (!which) return; MOVI(0, 1);
	for (int k = 0; k < 5; k++) if (which & CO << k) for (int i = 0; i < 8; i += 4) { MOVI(A_CO + k * 8 + i, 0); STX(1, A_BASE, 2); }
	zero |= which;
}
static void clamped(int from, int to) {             /* to 16 bits with sign. from != to */
	EXTSW(from, to); CMPEQ(from, to); SKIP_T(a); MOVI(-1, to); SHLR16(to); SHLR(to); CMPPZ(from); SKIP_T(b); NOT(to, to); HERE(b); HERE(a);
}
/* a multiplication: 0 F, 4 L, 5 M, 6 N, 7 H; + 8: added */
static int is_mul(u32 op) { return IS_VEC(op) && (0xF0F1 >> FN(op) & 1) && FN(op) < 16 ? 1 : IS_VEC(op) && FN(op) == 8; }
typedef struct { u8 v, lane, sign, must, reg; } Const;
static int same_const(const Const *c, int n, int v, int l, int s) { for (int i = 0; i < n; i++) if (c[i].v == v && c[i].lane == l && c[i].sign == s) return i; return -1; }
/* can these be done together? */
static int fits(const u32 *op, int n, const Set *live, Const *c, int *nc, int *acc) {
	Set written = 0, dead = 0; int k = 0; *acc = (FN(op[0]) & 8) || (live[n - 1] & (AL | AH));
	for (int i = 0; i < n; i++) {
		int t = T_(op[i]), e = EL(op[i]), s = S_(op[i]); if ((written) & (VR(s) | VR(t))) return 0; (void)dead;
		if (live[i] & VR(D_(op[i])) || i == n - 1) written |= VR(D_(op[i])); else { int over = 0; for (int j = i + 1; j < n; j++) over |= D_(op[j]) == D_(op[i]); if (!over) written |= 0; }
	}
	for (int i = 0; i < n; i++) {
		int t = T_(op[i]), e = EL(op[i]); if (e < 2) continue;
		if (e < 8) { if (written & VR(t) && e != 3 && e != 7) return 0; continue; }
		int s = (FN(op[i]) & 7) != 5; if (same_const(c, k, t, e & 7, s) < 0 && k < 12) c[k++] = (Const){ t, e & 7, s, (written >> t & 1), 0 };
	}
	int regs = *acc ? 1 : 2, given = 0;
	for (int p = 1; p >= 0; p--) for (int i = 0; i < k; i++) if (c[i].must == p) { if (given < regs) c[i].reg = given++ ? 9 : 8; else if (p) return 0; }
	*nc = k; return 1;
}
static void muls(const u32 *op, int n, const Set *live) {
	Const c[16]; int nc, acc, need = 0; if (!fits(op, n, live, c, &nc, &acc)) abort();
	for (int i = 0; i < n; i++) need |= NEED(S_(op[i])) | NEED(T_(op[i])) | NEED(D_(op[i]));
	bases_now(need); if (acc) acc_base();
	for (int i = 0; i < nc; i++) if (c[i].reg) { vld(c[i].v, c[i].lane, c[i].reg); if (!c[i].sign) EXTUW(c[i].reg, c[i].reg); }
	int keep_l = (live[n - 1] & AL) != 0, keep_h = (live[n - 1] & AH) != 0;
	for (int i = 0; i < 8; i++) {
		int zl = 0, zh = 0, over = 0;               /* r4, r5: accumulator; known to be 0; the lower part has more than 16 bits */
		if (FN(op[0]) & 8) { E(0x8500 | A_BASE << 4 | i); EXTUW(0, 4); LDL(A_AH + i * 4, A_BASE, 5); }
		for (int j = 0; j < n; j++) {
			int f = FN(op[j]) & 7, add = FN(op[j]) & 8, e = EL(op[j]), t = T_(op[j]), b = 2, want = (live[j] & VR(D_(op[j]))) != 0, sg = f != 5;
			/* is the lower part of any use? */
			int low_use = keep_l || add; for (int k = j; k < n; k++) if ((k > j && (FN(op[k]) & 7) != 7) || (live[k] & VR(D_(op[k])) && ((FN(op[k]) & 7) == 4 || (FN(op[k]) & 7) == 6))) low_use = 1;
			int high_use = keep_h || add; for (int k = j; k < n; k++) if (k > j || (live[k] & VR(D_(op[k])) && f != 4 && f != 6)) high_use = 1;
			vld(S_(op[j]), i, 1); if (f == 6) EXTUW(1, 1);
			if (e >= 8) { int k = same_const(c, nc, t, e & 7, sg); if (k >= 0 && c[k].reg) b = c[k].reg; else { vld(t, e & 7, 2); if (!sg) EXTUW(2, 2); } }
			else if (t == S_(op[j]) && lane_of[e][i] == i && f != 5 && f != 6) b = 1; else { vld(t, lane_of[e][i], 2); if (!sg) EXTUW(2, 2); }
			if (f == 5 || f == 6) E(0x0007 | 1 << 8 | b << 4); else E((f == 4 ? 0x200E : 0x200F) | 1 << 8 | b << 4);
			if (!add) {
				switch (f) {
				case 0: E(0x001A | 3 << 8); MOVI(64, 5); SHLL8(5); ADD(3, 5); MOVI(-15, 1); if (low_use) { MOV(5, 4); SHLL(4); EXTUW(4, 4); } SHAD(1, 5); zl = !low_use; break;
				case 4: E(0x001A | 4 << 8); SHLR16(4); if (high_use) MOVI(0, 5); zh = 1; break;
				case 5: case 6: if (low_use) { if (high_use) { E(0x001A | 3 << 8); EXTUW(3, 4); SWAPW(3, 5); EXTSW(5, 5); } else { E(0x001A | 4 << 8); } } else { E(0x001A | 3 << 8); SWAPW(3, 5); EXTSW(5, 5); zl = 1; } break;
				case 7: E(0x001A | 5 << 8); if (low_use) MOVI(0, 4); zl = 1; break;
				}
				if (!high_use) zh = 1; over = 0;
			} else switch (f) {
				case 0: E(0x001A | 3 << 8); MOVI(-15, 1); MOV(3, 2); SHAD(1, 2); ADD(2, 5); SHLL(3); EXTUW(3, 3); ADD(3, 4); over = 1; zl = zh = 0; break;
				case 4: E(0x001A | 3 << 8); SHLR16(3); if (zl) MOV(3, 4); else { ADD(3, 4); over = 1; } zl = 0; break;
				case 5: case 6: E(0x001A | 3 << 8); EXTUW(3, 1); SWAPW(3, 3); EXTSW(3, 3); if (zl) MOV(1, 4); else { ADD(1, 4); over = 1; } if (zh) MOV(3, 5); else ADD(3, 5); zl = zh = 0; break;
				case 7: E(0x001A | 3 << 8); if (zh) MOV(3, 5); else ADD(3, 5); zh = 0; break;
			}
			if ((want || j == n - 1) && over) { MOV(4, 1); SHLR16(1); ADD(1, 5); EXTUW(4, 4); over = 0; zh = 0; }
			if (!want) continue;
			int d = D_(op[j]);
			if (f == 4 || f == 6) {
				if (!add) { vst(4, d, i); continue; }
				EXTSW(5, 1); CMPEQ(5, 1); MOV(4, 1); SKIP_T(a); CMPPZ(5); MOVT(1); NEG(1, 1); HERE(a); vst(1, d, i);
			} else if (f == 5 && !add) vst(5, d, i); else { clamped(5, 1); vst(1, d, i); }
		}
		if (keep_l) st_al(4, i); if (keep_h) STL(5, A_AH + i * 4, A_BASE);
	}
	forget();
}
/* the others. 0: not done here */
static int other(u32 op, Set live) {
	int f = FN(op), s = S_(op), t = T_(op), d = D_(op), e = EL(op), want = (live & VR(d)) != 0, keep = (live & AL) != 0; if (rsp_jit_off & 2) return 0;
	if (f == 55 || f == 63) return 1;
	int logic = f >= 40 && f <= 45; if (!(f == 16 || f == 17 || f == 20 || f == 21 || f == 29 || f == 51 || (f >= 32 && f <= 35) || f == 39 || logic)) return 0;
	if (e >= 2 && e < 8 && t == d && e != 3 && e != 7 && f != 29 && f != 51) return 0;
	if (f == 29 && !(e >= 8 && e <= 10)) return 0;
	bases_now(NEED(s) | NEED(t) | NEED(d)); int b = 2; Set fl = live & (CO | NE | CL | CH);
	if (f == 51) {                                  /* one lane; the lower part of the accumulator gets the other operand */
		int from = lane_of[e & 7][s & 7]; if (e >= 8) from = e & 7; vld(t, from, 1);
		if (keep) { acc_base(); for (int i = 0; i < 8; i++) { vld(t, e >= 8 ? e & 7 : lane_of[e][i], 2); st_al(2, i); } } vst(1, d, s & 7); forget(); return 1;
	}
	int base = keep || f == 29 || f == 39 || f <= 21 || !logic; if (base) acc_base();
	if (f == 29) { for (int i = 0; i < 8 && want; i++) { if (e == 10) { E(0x8500 | A_BASE << 4 | i); MOV(0, 1); } else { LDL(A_AH + i * 4, A_BASE, 1); if (e == 8) SHLR16(1); } vst(1, d, i); } forget(); return 1; }
	if (logic) {
		int words = e < 2 || e >= 8; if (e >= 8) { vld(t, e & 7, 8); EXTUW(8, 2); SHLL16(8); OR(2, 8); b = 8; }
		if (s == t && e < 2 && (f == 44 || f == 45)) { MOVI(f == 44 ? 0 : -1, 1); for (int i = 0; i < 8; i += 2) { if (want) { MOVI(VOFF(d, i), 0); STX(1, VBASE(d), 2); } if (keep) STL(1, i * 2, A_BASE); } forget(); return 1; }
		for (int i = 0; i < 8; i += 1 + words) {
			MOVI(VOFF(s, i), 0); LDX(VBASE(s), 1, 1 + words); if (b == 2) { MOVI(VOFF(t, words ? i : lane_of[e][i]), 0); LDX(VBASE(t), 2, 1 + words); }
			if (f < 42) AND(b, 1); else if (f < 44) OR(b, 1); else XOR(b, 1); if (f & 1) NOT(1, 1);
			if (want) { MOVI(VOFF(d, i), 0); STX(1, VBASE(d), 1 + words); } if (keep) { if (words) STL(1, i * 2, A_BASE); else st_al(1, i); }
		}
		forget(); return 1;
	}
	int checked = 0; if (f >= 32 && f <= 35 && (f == 33 || f == 34 ? NE : CO | NE) & ~zero) {        /* are the flags of an earlier one 0? */
		MOVI(0, 1); for (int k = f == 33 || f == 34 ? 8 : 0; k < 16; k += 4) { LDL(A_CO + k, A_BASE, 2); OR(2, 1); }
		TST(1, 1); unless_t((void *)rsp_vector[f], op); zero |= f == 33 || f == 34 ? NE : CO | NE; checked = 1;
	}
	int carry = f <= 17 && !(zero & CO);
	if (e >= 8) { vld(t, e & 7, 8); b = 8; if (f == 20 || f == 21) EXTUW(8, 8); }
	for (int i = 0; i < 8; i++) {
		vld(s, i, 1); if (b == 2) vld(t, lane_of[e][i], 2);
		switch (f) {
		case 16: case 17: if (carry) { MOVI(A_CO + i, 0); LDX(A_BASE, 3, 0); } if (f == 16) ADD(b, 1); else SUB(b, 1); if (carry) { if (f == 16) ADD(3, 1); else SUB(3, 1); } if (keep) st_al(1, i); if (want) { clamped(1, 2); vst(2, d, i); } continue;
		case 20: case 21:
			EXTUW(1, 1); if (b == 2) EXTUW(2, 2);
			if (f == 20) { ADD(b, 1); if (fl & CO) { MOV(1, 3); SHLR16(3); st_flag(3, A_CO, i); } }
			else { SUB(b, 1); if (fl & CO) { MOV(1, 3); SHLL(3); MOVT(3); st_flag(3, A_CO, i); } if (fl & NE) { TST(1, 1); MOVT(3); MOV(3, 0); XORI0(1); MOV(0, 3); st_flag(3, A_NE, i); } }
			break;
		case 32: CMPGT(1, b); break; case 33: CMPEQ(1, b); break; case 34: CMPEQ(1, b); break; case 35: CMPGE(b, 1); break;
		case 39: MOVI(A_CL + i, 0); LDX(A_BASE, 3, 0); TST(3, 3); { SKIP_F(x); MOV(b, 1); HERE(x); } break;
		}
		if (f >= 32 && f <= 35) { if (f == 34) { MOVT(3); if (fl & CL) { MOV(3, 0); XORI0(1); MOV(0, 3); st_flag(3, A_CL, i); } SKIP_F(x); MOV(b, 1); HERE(x); } else { if (fl & CL) { MOVT(3); st_flag(3, A_CL, i); } SKIP_T(x); MOV(b, 1); HERE(x); } }
		if (keep) st_al(1, i); if (want) vst(1, d, i);
	}
		/* flags that are 0 now in any case */
	if (f == 20) { zero &= ~CO; clear_flags(fl & NE); if (!(fl & NE)) zero &= ~NE; }
	else if (f == 21) zero &= ~(CO | NE);
	else if (f >= 32 && f <= 35) { zero &= ~(CL | CH); clear_flags(live & (CO | NE | CH)); forget(); if (checked) slow_back(); }
	else clear_flags(live & (CO | NE));
	forget(); return 1;
}
static void vector(u32 op, Set live) {
	if (other(op, live)) return;
	call((void *)rsp_vector[FN(op)], op); Set k = kills(op) & (CO | NE | CL | CH | CE); zero &= ~k; if (FN(op) == 36 || FN(op) == 38) { zero |= CO | NE | CE; if (FN(op) == 36) zero &= ~(CL | CH); } if (FN(op) == 16 || FN(op) == 17) zero |= CO | NE;
	forget();
}

/* ---- loads and stores */
static void address(int rs, int imm) {              /* to r0, within the memory */
	if (!rs) { small(imm & 0xFFF, 0); return; }
	int a = get(rs, 1, -1); if (imm >= -128 && imm < 128) { MOV(a, 0); if (imm) ADDI(imm, 0); } else { small(imm, 0); ADD(a, 0); } AND(11, 0);
}
static void memory(u32 op) {
	int k = op >> 26, rs = op >> 21 & 31, rt = op >> 16 & 31, imm = (s16)op, size = k & 3, fast = !rs && !(imm & size);
	if (k < 40 && !rt) return;
	int v = k >= 40 ? get(rt, 2, rs ? get(rs, 1, -1) : -1) : 0; address(rs, imm); int checked = size && !fast; if (checked) { TSTI0(size); unless_t((void *)c_memory, op); }
	if (size != 3) XORI0(size == 1 ? 2 : 3); int w = size == 3 ? 2 : size;
	if (k >= 40) STX(v, 12, w); else { int d = def(rt, -1, -1); LDX(12, d, w); if (k == 36) EXTUB(d, d); if (k == 37) EXTUW(d, d); ctx_st(d, rt); }
	if (checked) slow_back();
}
static void vptr(int v, int n) { int off = 128 + v * 16; MOVI(off >> 4, n); SHLL2(n); SHLL2(n); ADD(14, n); }
static void vmemory(u32 op) {
	int k = op >> 11 & 31, e = op >> 7 & 15, st = op >> 26 == 58, t = T_(op), imm = (s32)(op << 25) >> 25; void *f = st ? (void *)rsp_store : (void *)rsp_load;
	static const u8 sc[12] = { 0, 1, 2, 3, 4, 4, 3, 3, 4, 4, 4, 4 };
	int can = !(rsp_jit_off & 4) && (k == 0 || (k == 1 && !(e & 1)) || (k == 2 && !(e & 3)) || (k == 3 && !(e & 7)) || (k == 4 && !e) || ((k == 6 || k == 7) && !e));
	if (!can) { call(f, op); return; }
	address(op >> 21 & 31, imm * (1 << sc[k])); if (k) { TSTI0(k == 6 || k == 7 ? 7 : (1 << k) - 1); unless_t(f, op); }
	if (k == 0) { XORI0(3); if (!st) LDX(12, 2, 0); else MOV(0, 2); vptr(t, 1); MOVI(e ^ 1, 0); if (!st) STX(2, 1, 0); else { LDX(1, 3, 0); MOV(2, 0); STX(3, 12, 0); } return; }
	if (k == 1) { XORI0(2); if (!st) LDX(12, 2, 1); else MOV(0, 2); vptr(t, 1); if (!st) { MOVI(e, 0); STX(2, 1, 1); } else { E(0x8500 | 1 << 4 | e >> 1); MOV(0, 3); MOV(2, 0); STX(3, 12, 1); } slow_back(); return; }
	ADD(12, 0); vptr(t, 1);
	if (k < 5) for (int i = 0; i < 4 << (k - 2); i += 4) { if (!st) { E(0x6006 | 2 << 8); SWAPW(2, 2); STL(2, e + i, 1); } else { LDL(e + i, 1, 2); SWAPW(2, 2); STL(2, i, 0); } }
	else {                                          /* eight bytes, in the upper 8 or the 7 bits below the sign */
		MOV(0, 2);
		for (int i = 0; i < 8; i++) {
			if (!st) { MOVI(i ^ 3, 0); LDX(2, 0, 0); EXTUB(0, 0); SHLL8(0); if (k == 7) SHLR(0); E(0x8100 | 1 << 4 | i); }
			else { E(0x8500 | 1 << 4 | i); if (k == 7) SHLL(0); E(0x4019); MOV(0, 3); MOVI(i ^ 3, 0); STX(3, 2, 0); }
		}
	}
	slow_back();
}
/* mfc2, mtc2; 0: not here */
static int vmove(u32 op) {
	int rt = op >> 16 & 31, e = op >> 7 & 15, v = S_(op), k = op >> 21 & 31; if (e & 1) return 0;
	if (k == 0) { if (!rt) return 1; vptr(v, 1); E(0x8500 | 1 << 4 | e >> 1); put(0, rt); return 1; }
	if (k == 4) { int r = get(rt, 2, -1); vptr(v, 1); MOV(r, 0); E(0x8100 | 1 << 4 | e >> 1); return 1; }
	return 0;
}

/* ---- scalar instructions */
static int scalar(u32 op) {                         /* 0: none that is known */
	int k = op >> 26, rs = op >> 21 & 31, rt = op >> 16 & 31, rd = op >> 11 & 31, sa = op >> 6 & 31, imm = (s16)op, a, b, d;
	if (k == 0) {
		int f = FN(op); if (f != 0 && f != 2 && f != 3 && f != 4 && f != 6 && f != 7 && (f < 32 || (f > 39 && f != 42 && f != 43))) return 0;
		if (!rd) return 1;
		if (f <= 3) {
			a = get(rt, 1, -1); MOV(a, 1); if (sa) { if (f == 0 && sa == 2) SHLL2(1); else if (f == 0 && sa == 16) SHLL16(1); else if (f == 2 && sa == 16) SHLR16(1); else { MOVI(f ? -sa : sa, 0); if (f == 3) SHAD(0, 1); else SHLD(0, 1); } }
			put(1, rd); return 1;
		}
		a = get(rs, 1, -1); b = get(rt, 2, a);
		if (f <= 7) { MOV(a, 0); ANDI0(31); if (f != 4) NEG(0, 0); if (b != 1) MOV(b, 1); if (f != 4) { TST(0, 0); { SKIP_T(x); if (f == 7) SHAD(0, 1); else SHLD(0, 1); HERE(x); } } else SHLD(0, 1); put(1, rd); return 1; }
		switch (f) {
		case 42: CMPGT(a, b); MOVT(1); break; case 43: CMPHI(a, b); MOVT(1); break;
		default: if (a != 1) MOV(a, 1); switch (f) { case 32: case 33: ADD(b, 1); break; case 34: case 35: SUB(b, 1); break; case 36: AND(b, 1); break; case 37: OR(b, 1); break; case 38: XOR(b, 1); break; case 39: OR(b, 1); NOT(1, 1); break; }
		}
		put(1, rd); return 1;
	}
	if (k < 8 || k > 15) return 0;
	if (!rt) return 1;
	if (k == 15) { small((s32)(op << 16), 1); put(1, rt); return 1; }
	if (k < 10 && !rs) { small(imm, 1); put(1, rt); return 1; }
	a = get(rs, 1, -1);
	if (k < 10) { if (imm >= -128 && imm < 128) { if (a != 1) MOV(a, 1); if (imm) ADDI(imm, 1); } else { small(imm, 0); if (a != 1) MOV(a, 1); ADD(0, 1); } }
	else if (k < 12) { small(imm, 2); if (k == 10) CMPGT(a, 2); else CMPHI(a, 2); MOVT(1); }
	else if (!(imm & 0xFF00)) { MOV(a, 0); if (k == 12) ANDI0(imm & 255); else if (k == 13) ORI0(imm & 255); else XORI0(imm & 255); MOV(0, 1); }
	else { small((u16)imm, 2); if (a != 1) MOV(a, 1); if (k == 12) AND(2, 1); else if (k == 13) OR(2, 1); else XOR(2, 1); }
	put(1, rt); (void)d; return 1;
}
static void stops(void *f, u32 op, int always, u32 next, int in_r9) {       /* a function that may end it all */
	call(f, op); u16 *a = NULL; if (!always) { TST(0, 0); a = o; E(0x8900); } MOV(0, 3); if (in_r9) MOV(9, 0); else small(next, 0); MOV(3, 1); LDL(8, 10, 2); JMP(2); NOP(); if (a) HERE(a);
}
static void one(u32 op, u32 pc, Set live, int in_r9) {
	int k = op >> 26;
	if (k == 0 && FN(op) == 13) stops((void *)c_break, op, 1, (pc + 4) & 0xFFC, in_r9);
	else if (k == 16) { int rs = op >> 21 & 31, r = S_(op) & 15; if (rs != 0 && rs != 4) return; for (int i = 0; i < 3; i++) if (rs == 0 && slot[i] == T_(op)) slot[i] = -1; stops(rs ? (void *)c_mtc0 : (void *)c_mfc0, op, 0, (pc + 4) & 0xFFC, in_r9); (void)r; }
	else if (k == 18) {
		if (IS_VEC(op)) { if (is_mul(op) && !(rsp_jit_off & 8)) { u32 x = op; Const c[16]; int n, acc; if (fits(&x, 1, &live, c, &n, &acc) && (!in_r9)) { muls(&x, 1, &live); return; } } if (in_r9) { E(0x2006 | 15 << 8 | 9 << 4); vector(op, live); E(0x6006 | 9 << 8 | 15 << 4); } else vector(op, live); }
		else if (!vmove(op)) { call((void *)rsp_move, op); forget(); zero = 0; }
	}
	else if (k == 50 || k == 58) vmemory(op);
	else if (k == 32 || k == 33 || k == 35 || k == 36 || k == 37 || k == 39 || k == 40 || k == 41 || k == 43) memory(op);
	else scalar(op);
}

static void *translate(u32 at) {
	if (o > end - 24000) { o = base; for (int i = 0; i < IMAGES; i++) images[i].used = 0; flushes++; extern int rsp_new; rsp_new = 1; return NULL; }
	static u32 op[MOST + 2]; static Set live[MOST + 2]; int n = 0, jump = -1; u32 pc = at;
	while (n < MOST && pc < 0x1000) { op[n] = word_at(pc); if (is_jump(op[n])) { jump = n; op[n + 1] = word_at(pc + 4); break; } n++; pc += 4; if (op[n - 1] >> 26 == 0 && FN(op[n - 1]) == 13) break; if (pc < 0x1000 && (word_at(pc) == 0xc8612001 || word_at(pc) == 0x4ba22a60)) break; }      /* that is where one of rspknown.c begins, and the program walks into it */
	if (jump >= 0 && (is_jump(op[jump + 1]) || pc + 4 >= 0x1000)) { if (jump) { n = jump; jump = -1; } else n = -1; }
	/* what is still wanted after each one */
	Set l; u32 target = 0;
	if (n < 0) l = ALL;
	else if (jump >= 0) {
		int k = op[jump] >> 26; target = k == 2 || k == 3 ? op[jump] << 2 & 0xFFC : (pc + 4 + (s16)op[jump] * 4) & 0xFFC;
		l = k == 0 ? ALL : k < 4 && k != 1 ? live_at(target, 2) : live_at(target, 2) | live_at((pc + 8) & 0xFFC, 2);
		live[jump + 1] = l; l = reads(op[jump + 1]) | (l & ~kills(op[jump + 1])); live[jump] = l;
	} else l = live_at(pc, 2);
	for (int i = n - 1; i >= 0; i--) { live[i] = l; l = reads(op[i]) | (l & ~kills(op[i])); }

	u16 *start = o; forget(); bases = 0; zero = 0; nslow = 0;
	if (n < 0) { small(at, 0); leave(L_ONE); }
	else {
		int all = n + (jump >= 0 ? 2 : 0);
		LDL(4, 10, 0); ADDI(-all, 0); CMPPZ(0); STL(0, 4, 10); { SKIP_T(x); small(at, 0); leave(L_TIME); HERE(x); }
		{ int (*f)(void) = rsp_known(at); if (f) { call((void *)f, 0); forget(); zero = 0; TST(0, 0); u16 *x = o; E(0x8900); MOV(0, 9); AND(11, 9); MOVI(3, 0); NOT(0, 0); AND(0, 9); MOV(9, 0); go_r0(); HERE(x); } }
		pc = at; int stop = n;
		for (int i = 0; i < n;) {
			if (nslow > 50 || o - start > limit) { stop = i; break; }
			int m = 0; if (is_mul(op[i]) && !(rsp_jit_off & 8)) { Const c[16]; int nc, acc; while (m < 8 && i + m < n && is_mul(op[i + m]) && (!m || FN(op[i + m]) & 8) && fits(op + i, m + 1, live + i, c, &nc, &acc)) m++; }
			if (m > 1) { muls(op + i, m, live + i); i += m; } else { one(op[i], at + i * 4, live[i], 0); i++; }
		}
		if (stop < n) { start[1] = 0x7000 | (-stop & 255); small(at + stop * 4, 0); go_r0(); }        /* shorter than was thought */
		else if (jump < 0) { if (!(n && op[n - 1] >> 26 == 0 && FN(op[n - 1]) == 13)) { small((at + n * 4) & 0xFFC, 0); go_r0(); } }
		else {
			u32 j = op[jump]; int k = j >> 26, rs = j >> 21 & 31, rt = j >> 16 & 31; u32 at_ = at + jump * 4, after = (at_ + 8) & 0xFFC;
			if (k == 0) { int a = get(rs, 1, -1); MOV(a, 9); AND(11, 9); MOVI(3, 0); NOT(0, 0); AND(0, 9); if (FN(j) == 9 && S_(j)) { small(after, 1); put(1, S_(j)); } }
			else if (k == 2 || k == 3) { small(target, 9); if (k == 3) { small(after, 1); put(1, 31); } }
			else {
				int a = get(rs, 1, -1), when = 1;
				if (k == 1) { CMPPZ(a); when = rt & 1; } else if (k == 6 || k == 7) { CMPPL(a); when = k == 7; } else { int b = get(rt, 2, a); CMPEQ(a, b); when = k == 4; }
				small(after, 9); u16 *x = o; E(when ? 0x8B00 : 0x8900); small(target, 9); HERE(x);
				if (k == 1 && rt & 16) { small(after, 1); put(1, 31); }
			}
			one(op[jump + 1], at_ + 4, live[jump + 1], 1); MOV(9, 0); go_r0();
		}
		too_far = 0; slows(); if (too_far) { int was = limit; limit /= 2; o = start; void *r = translate(at); limit = was; return r; }
	}
	jit_flush_icache(start, (o - start) * 2); rsp_jit_stats.blocks++; rsp_jit_stats.bytes += (o - start) * 2; cur->at[at >> 2] = start; return start;
}
static void image(void) {                           /* which one is it? */
	u32 a = 1, b = 0; for (int i = 1024; i < 2048; i++) { a = (a << 5 | a >> 27) + spmem[i]; b = (b ^ spmem[i]) * 0x01000193u; } rsp_new = 0; clock_++;
	int old = 0; for (int i = 0; i < IMAGES; i++) { if (images[i].used && images[i].sum[0] == a && images[i].sum[1] == b) { cur = &images[i]; cur->used = clock_; return; } if (images[i].used < images[old].used) old = i; }
	cur = &images[old]; cur->used = clock_; cur->sum[0] = a; cur->sum[1] = b; for (int i = 0; i < 1024; i++) cur->at[i] = miss_; rsp_jit_stats.images++;
}
static int prepare(void) {
	static int no; if (no) return 0; extern void *jit_code_space(u32 n); base = jit_code_space(CODE); images = calloc(IMAGES, sizeof *images); if (!base || !images) { no = 1; return 0; }
	end = base + CODE / 2; o = base;
	enter = (int (*)(void *))o; for (int i = 8; i < 15; i++) E(0x2006 | 15 << 8 | i << 4); E(0x4F22);       /* mov.l r,@-r15; sts.l pr */
	u32 k[3] = { (u32)(size_t)&rsp, (u32)(size_t)spmem, (u32)(size_t)&ctl }; static const u8 to[3] = { 14, 12, 10 }; for (int i = 0; i < 3; i++) small(k[i], to[i]);
	MOV(14, 13); ADDI(64, 13); small(0xFFF, 11); JMP(4); NOP();
	leave_ = o; MOV(1, 2); small((s32)(size_t)&rsp.pc, 3); E(0); o--;      /* (small uses r0: put it aside) */
	o = leave_; MOV(0, 3); small((s32)(size_t)&rsp.pc, 2); STL(3, 0, 2); MOV(1, 0); E(0x4F26); for (int i = 14; i > 8; i--) E(0x6006 | i << 8 | 15 << 4); E(0x000B); E(0x6006 | 8 << 8 | 15 << 4);
	miss_ = o; leave(L_MISS); base = o; ctl.leave = leave_; jit_flush_icache(enter, (o - (u16 *)(size_t)enter) * 2); return 1;
}
#ifdef PROFILE
u32 rsp_jit_from(void) { return (u32)(size_t)base & 0x1FFFFFFF; }
int rsp_jit_block(u32 a) {                          /* the block at this place: its address in the program, or -1 */
	int r = -1; u16 *best = NULL; if (cur) for (int i = 0; i < 1024; i++) { u16 *p = cur->at[i]; if (p != miss_ && ((u32)(size_t)p & 0x1FFFFFFF) <= a && p > best) best = p, r = i * 4; } return r;
}
#endif
int rsp_go(int many) {
	if (rsp_jit_off & 1 || (!cur && !prepare())) return rsp_interpret(many);
	ctl.left = many; int more = 1;
	while (ctl.left > 0) {
		if (rsp.npc != ((rsp.pc + 4) & 0xFFC)) { ctl.left--; if (!rsp_interpret(1)) { more = 0; break; } continue; }
		if (rsp_new || !cur) image(); ctl.table = cur->at; void *code = cur->at[rsp.pc >> 2]; if (code == miss_ && !(code = translate(rsp.pc))) continue;
		int before = ctl.left, why = enter(code); rsp.npc = (rsp.pc + 4) & 0xFFC; stats.rsp_ops += before - ctl.left;
		if (why == L_TIME) break; if (why == L_STOP) { if (sp.status & SPS_HALT) sp.pc = rsp.pc; more = 0; break; }
		if (why == L_ONE) { ctl.left--; if (!rsp_interpret(1)) { more = 0; break; } }
	}
	return more;
}
#endif
