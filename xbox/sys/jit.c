/* The recompiler: the instructions of the Pentium III become instructions of the SH-4, block by block. What is rare or difficult is left to the
 * interpreter, one instruction at a time. All eight registers of the program stay in registers here. Flags are only calculated when somebody
 * looks at them: mostly a comparison and its jump become one comparison here; otherwise both numbers are kept, and flags_sync makes flags of
 * them if needed. Memory: one AND, and the MMU does the rest (x.h). (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdlib.h>
#include <stddef.h>
#include "jit.h"
struct Jit_stats jit_stats; int jit_all_flags;
struct { u32 at; void *code; } jit_table[TABLE] __attribute__((aligned(32)));
extern char jit_return[], jit_samples[], jit_own[], jit_own_end[], jit_movs4[], jit_movs1[], jit_stos4[], jit_stos1[], jit_div[], jit_idiv[], jit_link_asm[], jit_jump[], jit_leave[], jit_step[], jit_cond[], jit_carry[], jit_hle_asm[], jit_load[], jit_store[], jit_call0[], jit_x87_asm[], jit_end[], jit_load2[], jit_store2[]; void jit_enter(void);

/* ---- where code lies */
#define BLOCKS 12288
static u16 *space, *space_end, *p; static u32 *block_at; static u16 **block_code; static int blocks; static s8 *block_top; static u8 churn[1024]; static u32 generation; static int want_flush, backwards;     /* backwards: the program uses STD */
static u32 (*all)[2];                               /* every block: at, number + 1; open addressing */
#define ALL 32768
int jit_keep_empty; int jit_all_odd; static u8 odd[4096];                                /* addresses that were no multiple of 4 happened in these blocks */
#define ODDBIT(a) ((a) * 2654435761u >> 17)
int jit_is_code(u32 pc) { return (pc >= (u32)space && pc < (u32)p) || (pc >= (u32)jit_load && pc < (u32)jit_end) || (pc >= (u32)jit_own && pc < (u32)jit_own_end); }
static u8 coded[(REACH >> 14) + 2];               /* pages with code that was translated */
static void flush(void) { p = space; blocks = 0; memset(jit_table, 0xFF, sizeof jit_table); memset(all, 0, ALL * 8); memset(coded, 0, sizeof coded); generation++; jit_stats.flushes++; }
int jit_start(u32 n) {
	if (!space) { space = jit_code_space(n); block_at = malloc(BLOCKS * 4); block_code = malloc(BLOCKS * 4); block_top = malloc(BLOCKS); all = malloc(ALL * 8); if (!space || !block_at || !block_code || !all) return 0; space_end = space + n / 2; }
	flush(); return 1;
}
void jit_forget(u32 from, u32 n) { u32 a = (from & MASK) >> 14, e = n > REACH ? REACH >> 14 : ((from & MASK) + n) >> 14; int some = 0; for (; a <= e && a <= REACH >> 14; a++) some |= coded[a]; if (!some) return; for (int i = 0; i < blocks; i++) if (block_at[i] + 64 - from < n + 64) { want_flush = 1; return; } }

/* ---- instructions of the SH-4 */
static const u8 G[8] = { 8, 9, 10, 11, 12, 13, 4, 5 };      /* where the registers of the program are */
#define O(x) (*p++ = (x))
#define NM(op, n, m) O((op) | (n) << 8 | (m) << 4)
#define MOV(m, n) do { if ((m) != (n)) NM(0x6003, n, m); } while (0)
#define ADDI(i, n) O(0x7000 | (n) << 8 | ((i) & 255))
static struct { u16 *at; u32 v; } lits[256]; static int lit_n;
static void lit(u32 v, int n) { lits[lit_n].at = p; lits[lit_n++].v = v; O(0xD000 | n << 8); }
static void imm(u32 v, int n) {
	s32 s = v; if (s >= -128 && s < 128) { O(0xE000 | n << 8 | (v & 255)); return; }
	if (!(v & 255) && s >= -32768 && s < 32768) { O(0xE000 | n << 8 | (v >> 8 & 255)); O(0x4018 | n << 8); return; }
	lit(v, n);
}
static void call(void *f) { lit((u32)f, 1); O(0x410B); O(0x0009); }
static void pool(void) {
	static u32 v[256]; int n = 0; if (!lit_n) return; if ((u32)p & 2) O(0x0009); u32 *base = (u32 *)p;
	for (int i = 0; i < lit_n; i++) { int k = 0; while (k < n && v[k] != lits[i].v) k++; if (k == n) v[n++] = lits[i].v; u32 pc = ((u32)lits[i].at & ~3u) + 4, d = ((u32)(base + k) - pc) >> 2; if (d > 255) die("literal too far"); *lits[i].at |= d; }
	for (int k = 0; k < n; k++) { base[k] = v[k]; } p = (u16 *)(base + n); lit_n = 0;
}

/* ---- what is known within a block */
typedef struct { Ins i; u32 at; int how; } Op;      /* how: 0 no flags, 1 makes all, 2 anything */
#define MOST 48
static Op op_[MOST]; static int ops; static u32 need[MOST + 1];     /* flags that are looked at later */
static s8 fuse[MOST]; static u8 keep[MOST], use_t[MOST], slow[MOST]; /* the condition that goes into T, if also kept in memory, if it comes from T, if the interpreter does it */
static int now_k, t_inverted, careful; static s8 near_[2]; static int near_last; static u8 plain;      /* r7 and r3: a register of the program with the mask applied */
static void forget_near(void) { near_[0] = near_[1] = -1; }
static void wrote(int g) { if (near_[0] == g) near_[0] = -1; if (near_[1] == g) near_[1] = -1; if (g != ESP) plain &= ~(1 << g); }
static int base(int g) {
	static const u8 c[2] = { 7, 3 }; if (plain >> g & 1) return G[g];
	for (int k = 0; k < 2; k++) if (near_[k] == g) { near_last = k; return c[k]; }
	int k = !near_last; near_last = k; near_[k] = g; MOV(G[g], c[k]); NM(0x2009, c[k], 6); return c[k];
}
/* an address: register r, and d; or r and R0 */
typedef struct { u8 r, r0; s32 d; } Ad;
static Ad address(const Ins *i) {
	Ad a = { 0, 0, 0 }; u32 d = i->disp; s32 s = d; int fs = i->seg == 4;
	if (i->base == 8 && i->index == 8) { imm((fs ? cpu.fs + d : d) & MASK, 0); return a; }
	if (i->index == 8 && !fs && s > -65536 && s < 65536) { a.r = base(i->base); a.d = s; return a; }
	if (i->index == 8 && !fs) { imm(d & MASK, 0); NM(0x300C, 0, G[i->base]); NM(0x2009, 0, 6); return a; }
	if (i->index < 8) { MOV(G[i->index], 0); if (i->scale == 1) O(0x4000); else if (i->scale == 2) O(0x4008); else if (i->scale == 3) { O(0x4008); O(0x4000); } if (i->base < 8) NM(0x300C, 0, G[i->base]); } else MOV(G[i->base], 0);
	if (fs) d += cpu.fs; s = d;
	if (s >= 0 && s < 64 && !(s & 3)) a.d = s; else if (s >= -128 && s < 128) ADDI(s, 0); else { lit(d, 2); NM(0x300C, 0, 2); }
	NM(0x2009, 0, 6); return a;
}
#define T_IN_ADDRESS(i) ((i)->m && (i)->mod != 3 && (i)->index < 8 && ((i)->scale & 1))     /* SHLL changes T */
static void whole(Ad *a) { if (a->r == 0) { if (a->d) ADDI(a->d, 0); } else { if (a->d >= -128 && a->d < 128) { MOV(a->r, 0); if (a->d) ADDI(a->d, 0); } else { imm(a->d, 0); NM(0x300C, 0, a->r); } } a->r = 0; a->d = 0; a->r0 = 0; }
static void reach(Ad *a, int n) { if (a->r0) return; if (n == 4 ? a->d >= 0 && a->d < 64 && !(a->d & 3) : !a->d) return; if (a->r == 0) { ADDI(a->d, 0); a->d = 0; return; } imm(a->d, 0); a->r0 = 1; }
static void load(Ad *a, int n, int to) {
	int z = n == 4 ? 2 : n == 2 ? 1 : 0;
	if (n == 4 && careful && a->r != G[ESP]) { whole(a); call(jit_load); MOV(0, to); return; }
	if (n == 2 && careful && a->r != G[ESP]) { whole(a); call(jit_load2); MOV(0, to); return; }
	reach(a, n); if (a->r0) { NM(0x000C + z, to, a->r); } else if (n == 4 && a->d) O(0x5000 | to << 8 | a->r << 4 | a->d >> 2); else NM(0x6000 + z, to, a->r);
}
static void store(Ad *a, int n, int from) {
	int z = n == 4 ? 2 : n == 2 ? 1 : 0;
	if (n == 4 && careful && a->r != G[ESP]) { whole(a); MOV(from, 1); lit((u32)jit_store, 2); O(0x420B); O(0x0009); return; }
	if (n == 2 && careful && a->r != G[ESP]) { whole(a); MOV(from, 1); lit((u32)jit_store2, 2); O(0x420B); O(0x0009); return; }
	reach(a, n); if (a->r0) NM(0x0004 + z, a->r, from); else if (n == 4 && a->d) O(0x1000 | a->r << 8 | from << 4 | a->d >> 2); else NM(0x2000 + z, a->r, from);
}
static void low(int g, int n, int to, int sign) { if (n == 4) { MOV(G[g], to); return; } if (n == 2) { NM(sign ? 0x600F : 0x600D, to, G[g]); return; } if (g & 4) { NM(0x6008, to, G[g & 3]); NM(sign ? 0x600E : 0x600C, to, to); } else NM(sign ? 0x600E : 0x600C, to, G[g]); }
static void put(int g, int n, int from) {           /* R0 is lost for the small ones */
	if (n == 4) { MOV(from, G[g]); wrote(g); return; }
	int r = G[n == 1 ? g & 3 : g]; wrote(n == 1 ? g & 3 : g);
	if (n == 2) { NM(0x600D, 0, from); O(0x4029 | r << 8); O(0x4028 | r << 8); NM(0x200B, r, 0); return; }
	NM(0x600C, 0, from); if (g & 4) NM(0x6008, r, r); O(0x4019 | r << 8); O(0x4018 | r << 8); NM(0x200B, r, 0); if (g & 4) NM(0x6008, r, r);
}
static void get(const Ins *i, int n, int to, int sign) { if (i->mod == 3) low(i->rm, n, to, sign); else { Ad a = address(i); load(&a, n, to); if (n < 4 && !sign) NM(n == 2 ? 0x600D : 0x600C, to, to); } }

/* ---- which flags an instruction looks at and which it makes */
enum { ALLF = CF | PF | AF | ZF | SF | OF };
enum { P_NO, P_ADD, P_SUB, P_LOGIC, P_INC, P_DEC, P_SHL, P_SHR, P_SAR, P_NEG, P_ADC, P_SBB, P_BT, P_COMI, P_SLOW };
static const u16 of_cond[8] = { OF, CF, ZF, CF | ZF, SF, PF, SF | OF, SF | OF | ZF };
static int cc_of(const Ins *i) { if (i->map) return (i->op >= 0x80 && i->op < 0xA0) || (i->op >= 0x40 && i->op < 0x50) ? i->op & 15 : -1; return i->op >= 0x70 && i->op < 0x80 ? i->op & 15 : -1; }
static int producer(const Ins *i, u32 *reads, u32 *makes) {
	int o = i->op, c = cc_of(i); *reads = *makes = 0; if (c >= 0) { *reads = of_cond[c >> 1]; return P_NO; }
	if (i->map) switch (o) {
		case 0xA3: case 0xBA: *makes = CF; return (i->op == 0xA3 || (i->reg & 3) == 0) && i->mod == 3 && !i->o16 ? P_BT : P_SLOW; case 0xAB: case 0xB3: case 0xBB: *makes = CF; return P_SLOW;
		case 0xA4: case 0xAC: if (i->imm & 31) *makes = ALLF; else *reads = ALLF; return P_SLOW; case 0xA5: case 0xAD: *reads = ALLF; return P_SLOW;
		case 0xAF: case 0xB0: case 0xB1: case 0xC0: case 0xC1: *makes = ALLF; return P_SLOW; case 0x2E: case 0x2F: *makes = ALLF; return P_COMI;
		case 0xBC: case 0xBD: *makes = ZF; *reads = ALLF & ~ZF; return P_SLOW; case 0xC7: *makes = ZF; return P_SLOW; default: return P_NO; }
	if (o < 0x40 && (o & 7) < 6) { int k = o >> 3; *makes = ALLF; if (k == 2 || k == 3) *reads = CF; return k == 0 ? P_ADD : k == 2 ? P_ADC : k == 3 ? P_SBB : k == 5 || k == 7 ? P_SUB : P_LOGIC; }
	if (o >= 0x80 && o < 0x84) { int k = i->reg; *makes = ALLF; if (k == 2 || k == 3) *reads = CF; return k == 0 ? P_ADD : k == 2 ? P_ADC : k == 3 ? P_SBB : k == 5 || k == 7 ? P_SUB : P_LOGIC; }
	if (o >= 0x40 && o < 0x50) { *makes = ALLF & ~CF; return o < 0x48 ? P_INC : P_DEC; } if ((o == 0xFE || o == 0xFF) && i->reg < 2) { *makes = ALLF & ~CF; return i->reg ? P_DEC : P_INC; }
	if (o == 0x84 || o == 0x85 || o == 0xA8 || o == 0xA9) { *makes = ALLF; return P_LOGIC; }
	if (o == 0xC0 || o == 0xC1 || o == 0xD0 || o == 0xD1) { int c = (o < 0xD0 ? i->imm : 1) & 31; if (!c) return P_NO; if (i->reg < 4) { *makes = CF | OF; if (i->reg > 1) *reads = CF; return P_SLOW; } *makes = ALLF; return i->reg == 5 ? P_SHR : i->reg == 7 ? P_SAR : P_SHL; }
	if (o == 0xD2 || o == 0xD3) { *reads = i->reg == 2 || i->reg == 3 ? CF : 0; return P_SLOW; }
	if (o == 0xF6 || o == 0xF7) { switch (i->reg) { case 0: case 1: *makes = ALLF; return P_LOGIC; case 2: return P_NO; case 3: *makes = ALLF; return P_NEG; case 4: case 5: *makes = ALLF; return P_SLOW; default: return P_NO; } }
	switch (o) { case 0x69: case 0x6B: *makes = ALLF; return P_SLOW; case 0x9C: *reads = ALLF; return P_NO; case 0x9D: case 0xCF: *makes = ALLF; return P_SLOW; case 0x9E: *makes = ALLF & ~OF; return P_SLOW; case 0x9F: *reads = ALLF; return P_NO;
	case 0xA6: case 0xA7: case 0xAE: case 0xAF: if (!i->rep) *makes = ALLF; return P_SLOW; case 0xF8: case 0xF9: *makes = CF; return P_SLOW; case 0xF5: *makes = CF; *reads = CF; return P_SLOW; case 0xE0: case 0xE1: *reads = ZF; return P_NO; case 0xD4: case 0xD5: case 0x27: case 0x2F: *makes = ALLF; *reads = ALLF; return P_SLOW;
	case 0xDB: case 0xDF: if (i->mod == 3 && (i->reg == 5 || i->reg == 6)) { *makes = ALLF; return P_SLOW; } if (o == 0xDB && i->mod == 3 && i->reg < 4) *reads = ALLF; return P_NO; case 0xDA: if (i->mod == 3) *reads = ALLF; return P_NO; }
	return P_NO;
}
static int size_of(const Ins *i) { int o = i->op; if (!i->map) { if (o < 0x40 || (o >= 0x80 && o < 0x8C) || o == 0xC0 || o == 0xC1 || (o >= 0xD0 && o < 0xD4) || o == 0xC6 || o == 0xC7 || o == 0xF6 || o == 0xF7 || o == 0xFE || o == 0xFF || (o >= 0xA0 && o < 0xB0)) if (!(o & 1)) return 1; if (o >= 0xB0 && o < 0xB8) return 1; } return i->o16 ? 2 : 4; }
static int can_fuse(int k, int c, const Ins *i) {   /* c: the condition / 2 */
	int n = size_of(i);
	switch (k) { case P_SUB: return c != 0 && c != 5; case P_ADD: return (c == 1 && n == 4) || c == 2 || c == 4; case P_LOGIC: return c != 0 && (c != 5 || (!i->map && ((i->op & 0xFE) == 0x84 || (i->op & 0xFE) == 0xA8 || (i->op & 0xFE) == 0xF6))); case P_COMI: return c == 1 || c == 3; case P_INC: return c == 2 || c == 4; case P_DEC: return c == 2 || c == 4 || c == 6 || c == 7;
	case P_SHL: case P_SHR: case P_SAR: return c == 2 || c == 4; case P_NEG: return c == 1 || c == 2 || c == 4; case P_ADC: case P_SBB: return n == 4 && (c == 1 || c == 2 || c == 4); case P_BT: return c == 1; }
	return 0;
}
static int fp_quiet(const Ins *i); static u8 quiet[MOST];      /* x87 that leaves T alone */
static int t_safe(const Ins *i, int served) {                   /* leaves T alone */
	int o = i->op; if (T_IN_ADDRESS(i) || careful) return 0; if (cc_of(i) >= 0) return served;
	if (i->map && i->rep != 0xF2 && !i->o16 && (o == 0x10 || o == 0x11 || o == 0x12 || o == 0x16 || o == 0x28 || o == 0x29 || o == 0x2B || (o >= 0x51 && o < 0x5A) || o == 0x5C || o == 0x5E || o == 0x14 || o == 0x15 || o == 0xC6)) return 1;      /* SSE without comparisons */
	if (i->map) return o == 0xB6 || o == 0xB7 || o == 0xBE || o == 0xBF;
	return (o >= 0x88 && o <= 0x8B) || (o == 0x8D && !i->o16) || (o >= 0xB0 && o < 0xC0) || o == 0xC6 || o == 0xC7 || (o >= 0xA0 && o < 0xA4) || (o >= 0x50 && o < 0x60 && !i->o16) || ((o == 0x68 || o == 0x6A) && !i->o16) || (o == 0xFF && i->reg == 6 && !i->o16) || o == 0x90;
}
static int ends(const Ins *i) {                     /* the block is over behind it */
	int o = i->op; if (i->map) return (o >= 0x80 && o < 0x90) || o == 0x0B || o == 0xFF;
	return (o >= 0x70 && o < 0x80) || o == 0xC2 || o == 0xC3 || o == 0xE8 || o == 0xE9 || o == 0xEB || (o >= 0xE0 && o < 0xE4) || (o == 0xFF && (i->reg == 2 || i->reg == 4)) || o == 0xCC || o == 0xCD || o == 0xCF || o == 0xF4;
}
/* Flags that go out of a function. Compilers never do that, but the library of Microsoft does, in pow() and its like: compare, return, and whoever called it jumps. It would be slow to keep
 * the flags at every return. So when a call is translated, we look whether what comes behind it reads flags that nobody has made there. If so, all the returns of that function
 * are marked, and keep them */
static u8 mark[2048]; static int mark_all;
static inline int is_ret(const Ins *i) { return !i->map && (i->op == 0xC3 || i->op == 0xC2); }
static inline int marked(u32 at) { at = (at & MASK) * 2654435761u >> 18; return mark_all || mark[at >> 3] >> (at & 7) & 1; }
static int reads_first(u32 at) {
	u32 open = ALLF; for (int k = 0; k < 12 && (at & MASK) < REACH - 16; k++) {
		Ins i; u32 r, m; x86_decode(at, &i); if (is_ret(&i)) return marked(at); producer(&i, &r, &m); if (r & open) return 1; open &= ~m; int o = i.op; if (!open) return 0;
		if (!i.map && (o == 0xE9 || o == 0xEB)) { at = i.next + i.imm; continue; } if (ends(&i)) return 0; at = i.next;
	}
	return 0;
}
static void mark_returns(u32 at) {
	static u32 todo[256]; int n = 1, done = 0, some = 0; todo[0] = at;
	while (done < n) {
		at = todo[done++]; for (int k = 0; k < 400 && (at & MASK) < REACH - 16; k++) {
			Ins i; x86_decode(at, &i); u32 to = 0; if (is_ret(&i)) { if (!marked(at)) { u32 h = (at & MASK) * 2654435761u >> 18; mark[h >> 3] |= 1 << (h & 7); some = 1; } break; }
			if (cc_of(&i) >= 0 && ends(&i)) to = i.next + i.imm; else if (!i.map && (i.op == 0xE9 || i.op == 0xEB)) { to = i.next + i.imm; k = 400; } else if (ends(&i) && !(!i.map && (i.op == 0xE8 || (i.op == 0xFF && i.reg == 2) || (i.op >= 0xE0 && i.op < 0xE4)))) break;
			if (to) { int q = 0; while (q < n && todo[q] != to) q++; if (q == n && n < 256) todo[n++] = to; } at = i.next;
		}
	}
	if (some) want_flush = 1;                       /* what was translated before did not know it */
}
static u32 wanted(u32 at, int depth) {              /* flags that the program looks at from there on */
	u32 open = ALLF, w = 0; if (jit_all_flags) return ALLF;
	for (int k = 0; k < 24 && open; k++) {
		if ((at & MASK) >= REACH) return w; Ins i; u32 r, m; x86_decode(at, &i); producer(&i, &r, &m); w |= r & open; int o = i.op; if (is_ret(&i) && marked(at)) return w | open;
		if (!i.map && (o == 0xE8 || o == 0xC3 || o == 0xC2 || (o == 0xFF && (i.reg == 2 || i.reg == 4)))) return w;      /* none go through a call, but see mark_returns() */
		open &= ~m; if (!i.map && (o == 0xE9 || o == 0xEB)) { at = i.next + i.imm; continue; }
		if (cc_of(&i) >= 0 && ends(&i)) { if (depth) return w | (open & (wanted(i.next, depth - 1) | wanted(i.next + i.imm, depth - 1))); return w | open; }
		at = i.next;
	}
	return w | open;
}

/* ---- the way out of a block */
static void exit_to(u32 to) { if ((u32)p & 2) O(0x0009); O(0xD001); O(0x51EF); O(0x410B); O(0x0009); *(u32 *)p = to; p += 2; }      /* see jit_link */
static void look_first(u32 to) { O(0x50EE); NM(0x2008, 0, 0); O(0x8904 | 0); u16 *b = p - 1; lit(to, 0); lit((u32)jit_leave, 1); O(0x412B); O(0x0009); *b = 0x8900 | ((p - b - 2) & 255); }
static void go(u32 to, u32 from) { if (to <= from) look_first(to); exit_to(to); }
static void jump_r0(void) { lit((u32)jit_jump, 1); O(0x412B); O(0x0009); }
/* Most functions return to where they returned to the last time. So behind each return is that address, and the code for it. Nobody looks for interrupts here: a loop always has another way
 * back. s: what r0 is compared with */
static void back_to_caller(void) {
	if ((u32)p & 2) O(0x0009); O(0xD104); O(0x3100); O(0x8B02); O(0xD104); O(0x412B); O(0x0009); O(0xD103); O(0x410B); O(0x0009); O(0x0009); *(u32 *)p = ~0u; p += 2; *(u32 *)p = 0; p += 2; *(u32 *)p = (u32)jit_return; p += 2;
}
void *jit_returned(u32 at, u32 *s) { u32 g = generation; extern void *jit_find(u32); void *c = jit_find(at); if (g == generation) { s[0] = at; s[1] = (u32)c; } return c; }
void *jit_link(u32 *l) {
	u32 g = generation, to = *l; extern void *jit_find(u32); u16 *c = jit_find(to), *q = (u16 *)l - 4; if (g != generation) return c;
	int d = c - (q + 2); if (d >= -2048 && d < 2048) { q[0] = 0xA000 | (d & 0xFFF); q[1] = 9; } else { *l = (u32)c; q[2] = 9; q[1] = 0x402B; }
	jit_flush_icache(q, 12); return c;
}
#ifdef PROFILE
u32 jit_x87[1024];
#endif
void jit_one(Op *o) { jit_stats.steps++; jit_stats.by_op[o->i.op | o->i.map << 8]++;
#ifdef PROFILE
	if (!o->i.map && o->i.op >= 0xD8 && o->i.op < 0xE0) jit_x87[(o->i.op & 7) << 7 | (o->i.mod == 3) << 6 | o->i.reg << 3 | (o->i.mod == 3 ? o->i.rm : 0)]++;
#endif
	 if (o->how == 2) x86_do(&o->i); else x86_do_light(&o->i, o->how); }
/* The heap of Microsoft's library is in every program, and looks for a place in the list of its free blocks: cmp size,[at-8]; jbe out; mov at,[at]; cmp at,head; jne again.
 * The list leads through the whole memory. So it is followed here, with mem_peek, and what is packed stays packed. The last round is left to the interpreter, for the flags */
u32 mem_peek(u32 a);
static int is_walk(u32 at) {
	if ((at & MASK) > REACH - 16) return 0; if (G8(at) != 0x66 || G8(at + 1) != 0x3B || G8(at + 3) != 0xF8 || G8(at + 4) != 0x76 || G8(at + 5) != 6 || G8(at + 6) != 0x8B || G8(at + 8) != 0x3B || G8(at + 10) != 0x75 || G8(at + 11) != 0xF4) return 0;
	int a = G8(at + 2), b = G8(at + 7), c = G8(at + 9), r = a & 7; return a >> 6 == 1 && r != ESP && r != EBP && b == (r << 3 | r) && c >> 6 == 3 && ((c & 7) == r) != ((c >> 3 & 7) == r);
}
static void walk(u32 at) {
	int a = G8(at + 2), c = G8(at + 9), r = a & 7; u32 size = cpu.r[a >> 3 & 7] & 0xFFFF, head = cpu.r[(c & 7) == r ? c >> 3 & 7 : c & 7], p = cpu.r[r];
	for (int n = 0; n < 50000 && !(p & 3) && (p & MASK) >= 8 && (p & MASK) < REACH; n++) { if (size <= (mem_peek(p - 8) & 0xFFFF)) break; u32 q = mem_peek(p); if (q == head) break; p = q; }
	cpu.r[r] = p; cpu.eip = at; do x86_step(); while (cpu.eip - at < 12 && cpu.eip != at && !x86_bad);
}
void jit_hle(u32 at) { if (IS_HLE(at)) hle(at); else walk(at); }
static Op *kept; static int kept_n, kept_room;      /* instructions for the interpreter; they live as long as the code */
static void fp_rest(void);
static void *instead;                                /* something in jit_asm.S that can do most cases of this instruction itself, and goes on to jit_step with the others */
static void interpret(int k) {
	void *to = instead ? instead : jit_step; instead = NULL; fp_rest();
	if (kept_n == kept_room) { want_flush = 1; kept_n = 0; } Op *o = &kept[kept_n++]; *o = op_[k]; { u32 r, m; int q = producer(&o->i, &r, &m); o->how = r ? 2 : m == ALLF ? 1 : m || q == P_SLOW ? 2 : 0; }
	const Ins *i = &o->i; int direct = !i->map && i->mod == 3 && ((i->op == 0xD9 && ((i->reg == 7 && i->rm > 1) || (i->reg == 6 && (i->rm == 1 || i->rm == 3)))) || ((i->op == 0xDB || i->op == 0xDF) && (i->reg == 5 || i->reg == 6)));      /* sine and the like, and comparisons that set flags */
	if (direct) { if (i->op != 0xD9) { O(0xE000); O(0x1000 | 14 << 8 | C_FL >> 2); } lit((u32)i, 0); call(jit_x87_asm); } else { lit((u32)o, 0); call(to); } forget_near(); for (int g = 0; g < 8; g++) if (g != ESP) plain &= ~(1 << g);
}

/* ---- conditions. Into T goes the condition c * 2, or its opposite: then t_inverted is set */
static void t_result(int c, int r) { if (c == 2) { NM(0x2008, r, r); t_inverted = 0; } else { O(0x4011 | r << 8); t_inverted = 1; } }        /* zero, or below zero */
static void t_compare(int c, int a, int b) {        /* of a - b */
	switch (c) { case 1: NM(0x3006, b, a); t_inverted = 0; break; case 2: NM(0x3000, a, b); t_inverted = 0; break; case 3: NM(0x3006, a, b); t_inverted = 1; break; case 6: NM(0x3003, a, b); t_inverted = 1; break; default: NM(0x3007, a, b); t_inverted = 1; }
}
/* The parity (5) is that of the lowest byte: its two halves one on the other, and a table of 16 bits. r0 and r2 are lost */
static void t_logic(int c, int r) { switch (c) { case 5: NM(0x600C, 2, r); MOV(2, 0); O(0x4009); O(0x4009); NM(0x200A, 0, 2); O(0xC90F); NM(0x600B, 0, 0); imm(0x6996, 2); NM(0x400D, 2, 0); O(0xE001); NM(0x2008, 2, 0); t_inverted = 0; break; case 1: O(0x0008); t_inverted = 0; break; case 2: case 3: NM(0x2008, r, r); t_inverted = 0; break; case 7: O(0x4015 | r << 8); t_inverted = 1; break; default: O(0x4011 | r << 8); t_inverted = 1; } }
static void t_straight(void) { if (t_inverted) { O(0x0229); NM(0x2008, 2, 2); t_inverted = 0; } }
/* Something lies between the comparison and its jump that needs T. But in the same block it is known who made the flags, and its numbers are kept: compared once more here, and not by
 * jit_cond, which would have to find out first. r1 and r2 are lost */
static int recompare(int kind, int n, int c);
static int anew(int k, int c) {
	u32 want = c == 1 ? CF : c == 2 ? ZF : c == 3 ? CF | ZF : c == 4 ? SF : c == 6 ? SF | OF : c == 7 ? SF | OF | ZF : 0, r_, m; if (!want) return 0;
	int q = k - 1, kind = P_NO, n; for (; q >= 0; q--) { kind = producer(&op_[q].i, &r_, &m); if (m || kind == P_SLOW) break; }
	if (q < 0) {                                /* the block before made them. Most likely they are always of the kind they are of now: that is looked at, and then it is the same */
		static const u8 of[16] = { [FL_ADD] = P_ADD, [FL_SUB] = P_SUB, [FL_LOGIC] = P_LOGIC, [FL_INC] = P_INC, [FL_DEC] = P_DEC }; kind = of[cpu.fl & 15]; n = cpu.fl >> 4; if (!kind || jit_all_flags) return 0;
		u16 *was = p, *other, *j; fp_rest(); u16 *at = p; O(0x5000 | 14 << 4 | C_FL >> 2); O(0x8800 | cpu.fl); other = p; O(0x8B00); if (!recompare(kind, n, c)) { p = at; (void)was; return 0; }
		j = p; O(0xA000); O(0x0009); *other |= (p - other - 2) & 255; imm(c * 2 + t_inverted, 0); call(jit_cond); *j |= p - j - 2; return 1;
	}
	if (kind == P_SLOW || !keep[q] || slow[q] || (m & want) != want) return 0;
	return recompare(kind, size_of(&op_[q].i), c);
}
static int recompare(int kind, int n, int c) {
	if (c == 2 || c == 4) { if (kind != P_SUB && kind != P_ADD && kind != P_LOGIC && kind != P_INC && kind != P_DEC && kind != P_NEG) return 0; O(0x5100 | 14 << 4 | 12); if (n < 4) NM(n == 2 ? 0x600F : 0x600E, 1, 1); t_result(c, 1); return 1; }
	if (kind == P_LOGIC) { O(0x5100 | 14 << 4 | 12); if (n < 4) NM(n == 2 ? 0x600F : 0x600E, 1, 1); t_logic(c, 1); return 1; }
	if (kind != P_SUB && !(kind == P_ADD && c == 1)) return 0;
	int x = (c < 4 ? 0x600C : 0x600E) + (n == 2); O(0x5100 | 14 << 4 | 10); O(0x5200 | 14 << 4 | (kind == P_SUB ? 11 : 12)); if (n < 4) { NM(x, 1, 1); NM(x, 2, 2); }
	if (kind == P_SUB) t_compare(c, 1, 2); else t_compare(1, 2, 1); return 1;
}
static int holds(int k, int c) { if (use_t[k]) return t_inverted ^ (c & 1); if (anew(k, c >> 1)) return t_inverted ^ (c & 1); fp_rest(); imm(c, 0); call(jit_cond); return 0; }       /* 0: the condition holds when T is set */
/* the address once more, after a careful access has used it up */
#define AGAIN() do { if (careful && n > 1 && a.r != G[ESP]) a = address(i); } while (0)
static void carry(int k) { if (use_t[k] || anew(k, 1)) t_straight(); else { fp_rest(); imm(2, 0); call(jit_cond); } }

/* ---- calculations */
static int alu(int k) {                             /* all with two numbers: op dst, src */
	const Ins *i = &op_[k].i; int o = i->op, n = size_of(i), f = fuse[k], K, dst = -1, mem_dst = 0, test = 0, is_imm = 0; u32 v = 0; int src = -1; Ad a = { 0 }; u32 rd_, mk; int kind = producer(i, &rd_, &mk);
	if (o == 0x84 || o == 0x85) { K = 4; test = 1; if (i->mod == 3) dst = i->rm; else mem_dst = 1; src = i->reg; }
	else if (o == 0xA8 || o == 0xA9) { K = 4; test = 1; dst = EAX; is_imm = 1; v = i->imm; } else if (o == 0xF6 || o == 0xF7) { K = 4; test = 1; if (i->mod == 3) dst = i->rm; else mem_dst = 1; is_imm = 1; v = i->imm; }
	else if (o >= 0x80) { K = i->reg; if (i->mod == 3) dst = i->rm; else mem_dst = 1; is_imm = 1; v = i->imm; }
	else { K = o >> 3; switch (o & 7) { case 0: case 1: if (i->mod == 3) dst = i->rm; else mem_dst = 1; src = i->reg; break; case 2: case 3: dst = i->reg; src = i->mod == 3 ? i->rm : -1; break; default: dst = EAX; is_imm = 1; v = i->imm; } }
	if (K == 7) test = 1; int keep_ = keep[k];
	/* a short way for the register that becomes 0 */
	if (!test && n == 4 && src == dst && dst >= 0 && !mem_dst && (K == 6 || K == 5) && !keep_ && f < 0) { O(0xE000 | G[dst] << 8); wrote(dst); return 1; }
	int sign = !(f == 1 || f == 3), A, B, R;    /* where the numbers are */
	if (K == 2 || K == 3) carry(k);             /* only with registers, see plan; what follows leaves T alone */
	if (n == 4) {
		if (is_imm) { B = 2; } else if (src >= 0) B = G[src]; else { a = address(i); load(&a, 4, 2); B = 2; }
		if (mem_dst) { a = address(i); load(&a, 4, 1); A = R = 1; } else A = R = G[dst];
	} else {
		if (mem_dst) { a = address(i); load(&a, n, 1); if (!sign) NM(n == 2 ? 0x600D : 0x600C, 1, 1); }
		if (is_imm) { B = 2; v = n == 1 ? (sign ? (u32)(s8)v : v & 255) : sign ? (u32)(s16)v : v & 0xFFFF; } else if (src >= 0) { low(src, n, 2, sign); B = 2; } else { a = address(i); load(&a, n, 2); if (!sign) NM(n == 2 ? 0x600D : 0x600C, 2, 2); B = 2; }
		if (!mem_dst) low(dst, n, 1, sign); A = R = 1;
	}
	int b_ready = !is_imm;
#define NEED_B() do { if (!b_ready) { imm(v, 2); b_ready = 1; } } while (0)
	s32 sv = v;
	if (kind == P_SUB) {
		if (f >= 0 && f != 4) { if (is_imm && !v && f == 2) { NM(0x2008, A, A); t_inverted = 0; } else if (is_imm && !v && f == 6) { O(0x4011 | A << 8); t_inverted = 1; } else if (is_imm && !v && f == 7) { O(0x4015 | A << 8); t_inverted = 1; } else { NEED_B(); t_compare(f, A, B); } }
		if (K == 7 && !keep_ && f != 4) return 1;
		if (keep_) { NEED_B(); O(0x1E00 | A << 4 | 10); O(0x1E00 | B << 4 | 11); }
		if (K == 7) { if (A != 1) MOV(A, 1); R = 1; }
		if (!b_ready && sv > -128 && sv <= 128) ADDI(-sv, R); else { NEED_B(); NM(0x3008, R, B); }
		if (f == 4) { if (n < 4) NM(n == 2 ? 0x600F : 0x600E, R, R); t_result(4, R); }
	} else if (kind == P_ADD) {
		if (keep_) { NEED_B(); O(0x1E00 | A << 4 | 10); O(0x1E00 | B << 4 | 11); }
		if (f == 1) { NEED_B(); O(0x0008); NM(0x300E, R, B); t_inverted = 0; } else if (!b_ready && sv >= -128 && sv < 128) ADDI(sv, R); else { NEED_B(); NM(0x300C, R, B); }
		if (f == 2 || f == 4) { if (n < 4) NM(n == 2 ? 0x600F : 0x600E, R, R); t_result(f, R); }
	} else if (kind == P_ADC || kind == P_SBB) {
		NEED_B();
		NM(kind == P_ADC ? 0x300E : 0x300A, R, B); t_inverted = 0; if (f == 2 || f == 4) t_result(f, R);
	} else {
		if (test) {
			if (f < 0 && !keep_) return 1;
			if (!is_imm && B == A && !keep_) { t_logic(f, A); return 1; }
			if ((f == 2 || f == 3) && !keep_) { NEED_B(); NM(0x2008, A, B); t_inverted = 0; return 1; }
			if (A != 1) MOV(A, 1); R = 1;
		}
		if (K == 4 && is_imm && n == 4 && (v == 0xFF || v == 0xFFFF)) NM(v == 0xFF ? 0x600C : 0x600D, R, R); else if (K == 4 && is_imm && n == 4 && v == 0xFFFFFF00) { O(0x4019 | R << 8); O(0x4018 | R << 8); } else if (K == 4 && is_imm && n == 4 && v == 0xFFFF0000) { O(0x4029 | R << 8); O(0x4028 | R << 8); } else { NEED_B(); NM(K == 4 ? 0x2009 : K == 1 ? 0x200B : 0x200A, R, B); }
		if (f >= 0) { if (n < 4) NM(n == 2 ? 0x600F : 0x600E, R, R); t_logic(f, R); } if (keep_ && test) { O(0x1E00 | R << 4 | 12); imm(FL_LOGIC | n << 4, 0); O(0x1E09); }
	}
	if (!test) { if (mem_dst) { AGAIN(); store(&a, n, R); } else put(dst, n, R); }
	if (keep_ && !(kind == P_LOGIC && test)) { if (mem_dst || n < 4 || K == 7) O(0x1E00 | (mem_dst || n < 4 || K == 7 ? 1 : R) << 4 | 12); else O(0x1E00 | R << 4 | 12); imm((kind == P_SUB ? FL_SUB : kind == P_ADD ? FL_ADD : FL_LOGIC) | n << 4, 0); O(0x1E09); }
	return 1;
}
static int count(int k) {                           /* INC, DEC, NEG, NOT */
	const Ins *i = &op_[k].i; int n = size_of(i), f = fuse[k], o = i->op, g = o < 0x50 ? o & 7 : i->mod == 3 ? i->rm : -1, kind = o < 0x50 ? (o < 0x48 ? P_INC : P_DEC) : o >= 0xFE ? (i->reg ? P_DEC : P_INC) : i->reg == 3 ? P_NEG : P_NO, R, old = keep[k] && (kind == P_INC || kind == P_DEC) && need[k + 1] & CF; Ad a = { 0 };
	if (old) { fp_rest(); call(jit_carry); O(0x1E1B); }      /* the carry of before goes into fb */
	if (g >= 0 && n == 4) R = G[g]; else if (g >= 0) { low(g, n, 1, 1); R = 1; } else { a = address(i); load(&a, n, 1); R = 1; }
	if (keep[k]) { if (kind == P_NEG) { O(0xE200); O(0x1E2A); O(0x1E00 | R << 4 | 11); } else O(0x1E00 | R << 4 | 10); }
	if (kind == P_DEC && (f == 6 || f == 7)) { if (f == 6) { O(0x4015 | R << 8); } else { O(0xE201); NM(0x3007, R, 2); } t_inverted = 1; }
	if (kind == P_NEG && f == 1) { O(0x0008); NM(0x600A, R, R); t_inverted = 0; } else if (kind == P_NEG) NM(0x600B, R, R); else if (kind == P_NO) NM(0x6007, R, R); else ADDI(kind == P_INC ? 1 : -1, R);
	if (f == 2 || f == 4) { if (n < 4) NM(n == 2 ? 0x600F : 0x600E, R, R); t_result(f, R); }
	if (g >= 0) put(g, n, R); else { AGAIN(); store(&a, n, R); }
	if (keep[k]) { O(0x1E00 | R << 4 | 12); if (kind != P_NEG && !old) { O(0xE000); O(0x1E0B); } imm((kind == P_NEG ? FL_SUB : kind == P_INC ? FL_INC : FL_DEC) | n << 4, 0); O(0x1E09); }
	return 1;
}
static void shift_by(int kind, int c, int r) {
	int s = kind == P_SHL ? 0 : kind == P_SHR ? 1 : 2;
	if (c == 1 && s < 2) { if (s == 0) NM(0x300C, r, r); else { O(0xE2FF); NM(0x400D, r, 2); } return; }        /* T stays */
	if (s < 2) { static const u16 q[2][3] = { { 0x4008, 0x4018, 0x4028 }, { 0x4009, 0x4019, 0x4029 } }; int w = c == 2 ? 0 : c == 8 ? 1 : c == 16 ? 2 : -1; if (w >= 0) { O(q[s][w] | r << 8); return; } if (c == 24) { O(q[s][2] | r << 8); O(q[s][1] | r << 8); return; } }
	O(0xE200 | ((s ? -c : c) & 255)); NM(s == 2 ? 0x400C : 0x400D, r, 2);
}
static int shifts(int k) {
	const Ins *i = &op_[k].i; int n = size_of(i), f = fuse[k], o = i->op, g = i->mod == 3 ? i->rm : -1, kind = i->reg == 5 ? P_SHR : i->reg == 7 ? P_SAR : P_SHL, by_cl = o >= 0xD2, c = (o < 0xD0 ? i->imm : 1) & 31, R; Ad a = { 0 };
	if (i->reg < 4) { if (by_cl || n != 4 || i->reg > 1 || g < 0 || need[k + 1] & (CF | OF)) return 0; R = G[g]; if (i->reg == 1) c = 32 - c; if (c == 32 || !c) return 1; if (c == 16) { NM(0x6009, R, R); wrote(g); return 1; } MOV(R, 1); shift_by(P_SHL, c, R); shift_by(P_SHR, 32 - c, 1); NM(0x200B, R, 1); wrote(g); return 1; }
	if (by_cl && need[k + 1]) return 0;
	if (g >= 0 && n == 4) R = G[g]; else if (g >= 0) { low(g, n, 1, kind == P_SAR); R = 1; } else { a = address(i); load(&a, n, 1); if (n < 4 && kind != P_SAR) NM(n == 2 ? 0x600D : 0x600C, 1, 1); R = 1; }
	if (by_cl) {
		if (R == G[ECX] ) { MOV(R, 1); R = 1; } O(0xE21F); NM(0x2009, 2, G[ECX]); if (kind != P_SHL) NM(0x600B, 2, 2); NM(kind == P_SAR ? 0x400C : 0x400D, R, 2); if (g >= 0 && n == 4) { MOV(R, G[g]); wrote(g); return 1; }
	} else {
		if (!c) return 1; if (keep[k]) O(0x1E00 | R << 4 | 10);
		shift_by(kind, c, R); if (f >= 0) { if (n < 4) NM(n == 2 ? 0x600F : 0x600E, R, R); t_result(f, R); }
	}
	if (g >= 0) put(g, n, R); else { AGAIN(); store(&a, n, R); }
	if (keep[k]) { O(0x1E00 | R << 4 | 12); imm(c, 0); O(0x1E0B); imm((kind == P_SHL ? FL_SHL : kind == P_SHR ? FL_SHR : FL_SAR) | n << 4, 0); O(0x1E09); }
	return 1;
}
static void push(int r) { NM(0x2006, 12, r); }

#include "jit_fpu.h"
#include "jit_simd.h"
/* one instruction; 0: the interpreter has to do it */
static int one(int k) {
	const Ins *i = &op_[k].i; int o = i->op, n = size_of(i), g = i->reg; Ad a; u32 next = i->next, to = next + i->imm;
	if (i->map) switch (o) {
	case 0x80 ... 0x8F: { int h = holds(k, o & 15); u16 *b = p; O(h ? 0x8900 : 0x8B00); O(0x0009); if (to <= next) look_first(to); exit_to(to); *b |= (p - b - 2) & 255; exit_to(next); return 1; }
	case 0x90 ... 0x9F: { int h = holds(k, o & 15); O(0x0129); if (h) { O(0xE201); NM(0x200A, 1, 2); } if (i->mod == 3) put(i->rm, 1, 1); else { a = address(i); store(&a, 1, 1); } return 1; }
	case 0x40 ... 0x4F: { if (n != 4) return 0; int r = 1; if (i->mod == 3) r = G[i->rm]; else if (!use_t[k]) return 0; else { a = address(i); load(&a, 4, 1); } int h = holds(k, o & 15); O(h ? 0x8900 : 0x8B00); MOV(r, G[g]); if (r == G[g]) O(0x0009); wrote(g); return 1; }
	case 0xB6: case 0xB7: case 0xBE: case 0xBF: { int s = o & 1 ? 2 : 1, d = n == 4 ? G[g] : 1; get(i, s, d, o >= 0xBE); if (n == 4) wrote(g); else put(g, n, 1); return 1; }
	case 0xAF: if (n != 4 || need[k + 1]) return 0; { int r = 1; if (i->mod == 3) r = G[i->rm]; else get(i, 4, 1, 0); NM(0x0007, G[g], r); O(0x001A | G[g] << 8); wrote(g); return 1; }
	case 0xC8 ... 0xCF: g = o & 7; NM(0x6008, G[g], G[g]); NM(0x6009, G[g], G[g]); NM(0x6008, G[g], G[g]); wrote(g); return 1;
	case 0xA3: case 0xBA: if (i->mod != 3 || n != 4 || (o == 0xBA && (i->reg & 3))) return 0; if (o == 0xBA) { imm(1u << (i->imm & 31), 2); NM(0x2008, G[i->rm], 2); } else { O(0xE21F); NM(0x2009, 2, G[g]); O(0xE101); NM(0x400D, 1, 2); NM(0x2008, G[i->rm], 1); } t_inverted = 1; return 1;
	case 0xA4: case 0xAC: { int c = i->imm & 31; if (n != 4 || need[k + 1] || i->mod != 3) return 0; if (!c) return 1; int r = G[i->rm]; MOV(G[g], 1); shift_by(o == 0xA4 ? P_SHL : P_SHR, c, r); shift_by(o == 0xA4 ? P_SHR : P_SHL, 32 - c, 1); NM(0x200B, r, 1); wrote(i->rm); return 1; }
	case 0x0D: case 0x18 ... 0x1F: return 1;
	default: return simd(i); }
	if ((o < 0x40 && (o & 7) < 6) || (o >= 0x80 && o < 0x86) || o == 0xA8 || o == 0xA9 || ((o == 0xF6 || o == 0xF7) && i->reg < 2)) return alu(k);
	if ((o >= 0x40 && o < 0x50) || ((o == 0xFE || o == 0xFF) && i->reg < 2) || ((o == 0xF6 || o == 0xF7) && (i->reg == 2 || i->reg == 3))) return count(k);
	if (o == 0xC0 || o == 0xC1 || (o >= 0xD0 && o < 0xD4)) return shifts(k);
	switch (o) {
	case 0x50 ... 0x57: if (n != 4) return 0; if ((o & 7) == ESP) { MOV(12, 1); push(1); } else push(G[o & 7]); return 1;
	case 0x58 ... 0x5F: if (n != 4) return 0; if ((o & 7) == ESP) NM(0x6002, 12, 12); else { NM(0x6006, G[o & 7], 12); wrote(o & 7); } return 1;
	case 0x68: case 0x6A: if (n != 4) return 0; imm(i->imm, 1); push(1); return 1;
	case 0x69: case 0x6B: if (n != 4 || need[k + 1]) return 0; { int r = 1; if (i->mod == 3) r = G[i->rm]; else get(i, 4, 1, 0); imm(i->imm, 2); NM(0x0007, r, 2); O(0x001A | G[g] << 8); wrote(g); return 1; }
	case 0x70 ... 0x7F: { int h = holds(k, o & 15); u16 *b = p; O(h ? 0x8900 : 0x8B00); O(0x0009); if (to <= next) look_first(to); exit_to(to); *b |= (p - b - 2) & 255; exit_to(next); return 1; }
	case 0x86: case 0x87: if (i->mod == 3) { if (n == 4) { MOV(G[g], 1); MOV(G[i->rm], G[g]); MOV(1, G[i->rm]); wrote(g); wrote(i->rm); } else { low(g, n, 1, 1); low(i->rm, n, 2, 1); put(g, n, 2); put(i->rm, n, 1); } return 1; } if (careful) return 0; a = address(i); load(&a, n, 1); if (n == 4) { store(&a, 4, G[g]); MOV(1, G[g]); wrote(g); } else { low(g, n, 2, 1); store(&a, n, 2); put(g, n, 1); } return 1;
	case 0x88: case 0x89: if (i->mod == 3) { if (n == 4) { int pl = plain >> g & 1; MOV(G[g], G[i->rm]); wrote(i->rm); if (pl) plain |= 1 << i->rm; } else { low(g, n, 1, 1); put(i->rm, n, 1); } return 1; } { int r = G[g]; if (n == 1 && g & 4) { NM(0x6008, 1, G[g & 3]); r = 1; } else if (n == 1) r = G[g]; a = address(i); store(&a, n, r); return 1; }
	case 0x8A: case 0x8B: if (i->mod == 3) { if (n == 4) { int pl = plain >> i->rm & 1; MOV(G[i->rm], G[g]); wrote(g); if (pl) plain |= 1 << g; } else { low(i->rm, n, 1, 1); put(g, n, 1); } return 1; } a = address(i); if (n == 4) { load(&a, 4, G[g]); wrote(g); } else { load(&a, n, 1); put(g, n, 1); } return 1;
	case 0x8D: if (n != 4) return 0; { int b = i->base, x = i->index, d = G[g]; u32 v = i->disp; s32 s = v; int pl = x == 8 && b < 8 && plain >> b & 1 && s > -65536 && s < 65536;
		if (x == 8) { if (b == 8) imm(v, d); else if (s >= -128 && s < 128) { MOV(G[b], d); if (v) ADDI(v, d); } else if (d != G[b]) { imm(v, d); NM(0x300C, d, G[b]); } else { imm(v, 1); NM(0x300C, d, 1); } }
		else { MOV(G[x], 1); if (i->scale == 1) NM(0x300C, 1, 1); else if (i->scale >= 2) { O(0x4108); if (i->scale == 3) NM(0x300C, 1, 1); } if (b < 8) NM(0x300C, 1, G[b]); if (v) { if (s >= -128 && s < 128) ADDI(v, 1); else { lit(v, 2); NM(0x300C, 1, 2); } } MOV(1, d); }
		wrote(g); if (pl) plain |= 1 << g; return 1; }
	case 0x8F: if (n != 4 || i->mod == 3) return 0; if (i->base == ESP || careful) return 0; NM(0x6006, 1, 12); a = address(i); store(&a, 4, 1); return 1;
	case 0x90: return 1;
	case 0x91 ... 0x97: if (n != 4) return 0; g = o & 7; MOV(8, 1); MOV(G[g], 8); MOV(1, G[g]); wrote(g); wrote(EAX); return 1;
	case 0x9F: {                                    /* after a comparison of numbers with a point the flags lie in memory as they are */
		int q = k - 1; for (; q >= 0; q--) { u32 r_, m_; int K = producer(&op_[q].i, &r_, &m_); if (K == P_COMI) break; if (m_) return 0; } if (q < 0 || !keep[q]) return 0;
		LD(1, 52, 14); imm(0xD5, 0); NM(0x2009, 1, 0); O(0xE002); NM(0x200B, 1, 0); put(4, 1, 1); return 1; }
	case 0x98: if (n == 4) { NM(0x600F, 8, 8); wrote(EAX); } else { NM(0x600E, 1, 8); put(EAX, 2, 1); } return 1;
	case 0x99: if (n != 4) return 0; MOV(8, 10); O(0xE2E1); NM(0x400C, 10, 2); wrote(EDX); return 1;
	case 0x9B: return 1;
	case 0xA0: case 0xA1: a = address(i); if (n == 4) { load(&a, 4, 8); wrote(EAX); } else { load(&a, n, 1); put(EAX, n, 1); } return 1;
	case 0xA2: case 0xA3: a = address(i); store(&a, n, 8); return 1;
	case 0xA4: case 0xA5: case 0xAA: case 0xAB: case 0xAC: case 0xAD: if (i->rep && i->seg != 4 && n != 2 && o < 0xAC) instead = o < 0xA8 ? n == 4 ? jit_movs4 : jit_movs1 : n == 4 ? jit_stos4 : jit_stos1; if (i->rep || i->seg == 4) return 0; {
		u16 *back = NULL; if (backwards) { fp_rest(); CPU_GET(C_FLAGS, 1); O(0xE204); O(0x4218); NM(0x2008, 1, 2); back = p; O(0x8B00); }      /* there is an STD somewhere in this program */
		int from = o < 0xA8 || o >= 0xAC, st = o < 0xAC, r = 1; if (from) { Ad s = { base(ESI), 0, 0 }; if (o >= 0xAC && n == 4) r = 8; load(&s, n, r); } else r = 8; if (st) { Ad d = { base(EDI), 0, 0 }; store(&d, n, r); } else if (n == 4) wrote(EAX); else put(EAX, n, 1);
		if (from) { ADDI(n, 4); wrote(ESI); } if (st) { ADDI(n, 5); wrote(EDI); } if (back) { u16 *j = p; O(0xA000); O(0x0009); *back |= (p - back - 2) & 255; interpret(k); *j |= p - j - 2; } return 1; }
	case 0xB0 ... 0xB7: imm((s8)i->imm, 1); put(o & 7, 1, 1); return 1;
	case 0xB8 ... 0xBF: if (n == 4) { imm(i->imm, G[o & 7]); wrote(o & 7); } else { imm((s16)i->imm, 1); put(o & 7, 2, 1); } return 1;
	case 0xC2: case 0xC3: NM(0x6006, 0, 12); if (o == 0xC2 && i->imm) { if (i->imm < 128) ADDI(i->imm, 12); else { imm(i->imm, 2); NM(0x300C, 12, 2); } } if (k && !op_[k - 1].i.map && ((op_[k - 1].i.op >= 0x50 && op_[k - 1].i.op < 0x58) || op_[k - 1].i.op == 0x68)) jump_r0(); else back_to_caller(); return 1;
	case 0xC6: case 0xC7: if (i->mod == 3) { imm(n == 4 ? i->imm : n == 2 ? (u32)(s16)i->imm : (u32)(s8)i->imm, n == 4 ? G[i->rm] : 1); if (n == 4) wrote(i->rm); else put(i->rm, n, 1); } else { a = address(i); imm(n == 4 ? i->imm : n == 2 ? (u32)(s16)i->imm : (u32)(s8)i->imm, 1); store(&a, n, 1); } return 1;
	case 0xC9: MOV(13, 12); NM(0x6006, 13, 12); wrote(EBP); return 1;
	case 0xE2: ADDI(-1, 9); wrote(ECX); NM(0x2008, 9, 9); { u16 *b = p; O(0x8900); O(0x0009); if (to <= next) look_first(to); exit_to(to); *b |= (p - b - 2) & 255; exit_to(next); return 1; }
	case 0xE3: NM(0x2008, 9, 9); { u16 *b = p; O(0x8B00); O(0x0009); if (to <= next) look_first(to); exit_to(to); *b |= (p - b - 2) & 255; exit_to(next); return 1; }
	case 0xE8: lit(next, 0); push(0); go(to, op_[k].at); return 1;
	case 0xE9: case 0xEB: go(to, op_[k].at); return 1;
	case 0xFC: if (!backwards) return 1; return 0;
	case 0xFD: if (!backwards) { backwards = 1; want_flush = 1; } return 0;
	case 0xF7: if (n == 4 && i->reg > 5) { fp_rest(); if (i->mod == 3) MOV(G[i->rm], 2); else get(i, 4, 2, 0); instead = i->reg == 6 ? jit_div : jit_idiv; interpret(k); return 1; }
		if (n != 4 || i->reg < 4 || i->reg > 5 || need[k + 1]) return 0; { int r = 1; if (i->mod == 3) r = G[i->rm]; else get(i, 4, 1, 0); NM(i->reg == 4 ? 0x3005 : 0x300D, 8, r); O(0x081A); O(0x0A0A); wrote(EAX); wrote(EDX); return 1; }
	case 0xFF: if (n != 4) return 0; switch (i->reg) {
		case 6: if (i->mod == 3) { MOV(G[i->rm], 1); push(1); } else { get(i, 4, 1, 0); push(1); } return 1;
		case 2: case 4: if (i->mod == 3) MOV(G[i->rm], 0); else get(i, 4, 0, 0); if (i->reg == 2) { lit(next, 1); push(1); } jump_r0(); return 1; }
		return 0;
	}
	return 0;
}

#include "native.h"
/* ---- a block */
static int is_cmov(const Ins *i) { return i->map && i->op >= 0x40 && i->op < 0x50; }
/* changes what is in memory there, and not only looks at it */
static int changes(const Ins *i) { int o = i->op; if (!i->m || i->mod == 3) return 0; if (i->map) return 1; if (o < 0x40) return !(o & 2) && o >> 3 != 7; if (o >= 0x80 && o < 0x84) return i->reg != 7; if (o == 0x84 || o == 0x85) return 0; if (o == 0xF6 || o == 0xF7) return i->reg > 1; return 1; }
static void plan(void) {                            /* from the end: who needs which flags */
	need[ops] = 0; { const Ins *l = &op_[ops - 1].i; int o = l->op; if (cc_of(l) >= 0 && ends(l)) need[ops] = wanted(l->next, 1) | wanted(l->next + l->imm, 1); else if (!l->map && (o == 0xE9 || o == 0xEB)) need[ops] = wanted(l->next + l->imm, 2); else if (!l->map && o >= 0xE0 && o < 0xE4) need[ops] = ALLF; else if (!ends(l)) need[ops] = wanted(l->next, 2);
		else if (is_ret(l)) need[ops] = marked(op_[ops - 1].at) ? ALLF : 0; else if (!l->map && o == 0xE8) { if (reads_first(l->next)) mark_returns(l->next + l->imm); if (reads_first(l->next + l->imm)) need[ops] = ALLF; }
		else if (!l->map && o == 0xFF && l->reg == 2 && !mark_all && reads_first(l->next)) mark_all = want_flush = 1;
		if (jit_all_flags) need[ops] = ALLF; }
	memset(use_t, 0, sizeof use_t); static u32 rd_[MOST]; { int seen = 0, all = !fp.no; for (int k = 0; k < ops; k++) { const Ins *i = &op_[k].i; int x = !i->map && i->op >= 0xD8 && i->op < 0xE0, q = x && fp_quiet(i); quiet[k] = q && seen && all; if (x) { seen = 1; if (!q) all = 0; } } }
	for (int k = ops - 1; k >= 0; k--) {
		const Ins *i = &op_[k].i; u32 r, m; int kind = producer(i, &r, &m); fuse[k] = -1; keep[k] = 0; slow[k] = (kind == P_ADC || kind == P_SBB) && ((size_of(i) != 4 && need[k + 1] & m) || (i->m && i->mod != 3)); u32 live = need[k + 1] & m;
		if (kind != P_NO && live && kind != P_SLOW && !slow[k]) {
			int j = k + 1, c = -1, last = k; u32 left = live, open = m;     /* left: what the consumers so far do not cover */
			for (; j < ops && open; j++) {
				u32 r2, m2; int k2 = producer(&op_[j].i, &r2, &m2), cc = cc_of(&op_[j].i), want = cc >= 0 ? cc >> 1 : (k2 == P_ADC || k2 == P_SBB) && !slow[j] ? 1 : -1; if (!(r2 & open)) goto next;
				if (want < 0 || slow[j] || (c >= 0 && want != c) || (r2 & ~open) || (is_cmov(&op_[j].i) && (size_of(&op_[j].i) != 4 || (op_[j].i.mod != 3 && (careful || T_IN_ADDRESS(&op_[j].i))))) || !can_fuse(kind, want, i)) break;
				c = want; last = j; 
			next:	open &= ~m2; if (!open) { j++; break; } if (!t_safe(&op_[j].i, last == j) && !(quiet[j] && !careful && !T_IN_ADDRESS(&op_[j].i))) { j++; break; }
			}
			/* is anything left that looks at the flags of k behind the last one that is served by T? */
			{ u32 op2 = m; left = 0; for (int q = k + 1; q < ops && op2; q++) { u32 r2, m2; producer(&op_[q].i, &r2, &m2); if (slow[q]) r2 |= rd_[q]; if (r2 & op2 && (q > last || c < 0)) left |= r2 & op2; op2 &= ~m2; } left |= op2 & need[ops]; }
			int mem_rmw = careful && changes(i);
			if (mem_rmw) c = -1;
			if (c >= 0) { fuse[k] = c; for (int q = k + 1; q <= last; q++) { u32 r2, m2; int k2 = producer(&op_[q].i, &r2, &m2); if (r2 & m && (cc_of(&op_[q].i) >= 0 || k2 == P_ADC || k2 == P_SBB)) use_t[q] = 1; } } 
			if (left || c < 0) keep[k] = 1;
			if (keep[k] && (kind == P_ADC || kind == P_SBB || kind == P_BT)) slow[k] = 1;
			if (keep[k] && (kind == P_INC || kind == P_DEC) && need[k + 1] & CF) r |= CF;
			if (keep[k] && careful && changes(i)) { slow[k] = 1; if (kind == P_INC || kind == P_DEC) r |= need[k + 1] & CF; }
			if (slow[k]) { if (fuse[k] >= 0) for (int q = k + 1; q <= last; q++) use_t[q] = 0; fuse[k] = -1; keep[k] = 0; }
		} else if (kind == P_SLOW && live) slow[k] = 1;
		rd_[k] = r; need[k] = (need[k + 1] & ~m) | r;
	}
}
static void *compile(u32 at) {
	int first_top = -1;
	if (space_end - p < 4096 || blocks == BLOCKS || want_flush) { flush(); want_flush = 0; kept_n = 0; }
	if (!kept) kept = malloc((kept_room = 6000) * sizeof(Op));
	while ((u32)p & 3) O(0x0009); u16 *start = p; lit_n = 0; forget_near(); plain = 1 << ESP; careful = jit_all_odd || (odd[ODDBIT(at) >> 3] >> (ODDBIT(at) & 7) & 1); near_last = 0;
	if (IS_HLE(at) || (!jit_all_flags && is_walk(at))) { lit(at, 0); lit((u32)jit_hle_asm, 1); O(0x412B); O(0x0009); pool(); goto done; }
	ops = 0; u32 e = at; while (ops < MOST) { Op *o = &op_[ops++]; o->at = e; if ((e & MASK) >= REACH) { ops--; break; } x86_decode(e, &o->i); e = o->i.next; if (ends(&o->i)) break; }
	if (!ops) { Op *o = &op_[ops++]; memset(o, 0, sizeof *o); o->at = at; o->i.op = 0xCC; o->i.next = at + 1; }
	if (!careful) native(at);
	memset(&fp, 0, sizeof fp); fp.guess = cpu.top; fp.no = churn[at % 1021] > 15; plan(); int k = 0, closed = 0;
	for (; k < ops; k++) {
		now_k = k; const Ins *in = &op_[k].i; int x87 = !in->map && in->op >= 0xD8 && in->op < 0xE0; if (ends(in) || is_simd(in)) fp_rest();
		if (x87) {
			if (first_top < 0) first_top = cpu.top;
			if (fp.no || slow[k] || !fp_native(k)) { int d = fp_delta(in), t = fp.on ? fp.t : fp.guess; interpret(k); if (!in->map && in->op == 0xDF && in->mod != 3 && in->reg == 5) fp.whole = 1; if (d == 99) { fp.no = 1; fp.on = 0; } else fp.guess = fp.t = fp.tmem = (t + d) & 7; } goto long_;
		}
		u16 *was = p; int l = lit_n; s8 n0 = near_[0], n1 = near_[1]; u8 pl = plain; int ok = slow[k] ? 0 : one(k); if (ok < 0) die("jit: %02x at %08x", op_[k].i.op, op_[k].at);
		if (!ok) { if (use_t[k] || fuse[k] >= 0) die("jit: lost flags, %02x at %08x", op_[k].i.op, op_[k].at); p = was; lit_n = l; near_[0] = n0; near_[1] = n1; plain = pl; interpret(k); if (ends(&op_[k].i)) { O(0x50E8); jump_r0(); } }
		if (ends(&op_[k].i)) { closed = 1; break; }
	long_:	if (p - start > 220 && k + 1 < ops) { int t = 0; for (int q = k + 1; q < ops; q++) if (use_t[q]) { u32 r, m; t = 1; break; (void)r; (void)m; } u32 w = need[k + 1]; if (!t && !w) { k++; break; } if (p - start > 300) { /* flags would be lost: end in front of whoever makes them */ ops = k + 1; p = start; lit_n = 0; if (!careful) native(at); forget_near(); plain = 1 << ESP; memset(&fp, 0, sizeof fp); fp.guess = cpu.top; fp.no = churn[at % 1021] > 15; plan(); k = -1; } }
	}
	if (!closed) { fp_rest(); } if (!closed) exit_to(k < ops ? op_[k].at : op_[ops - 1].i.next);
	pool(); if ((u32)p & 2) O(0x0009); { u16 *q = p; p += 6; u16 *e = p; p = q; exit_to(at); p = e; }     /* for jit_fault: a way to a better block */
done:
	if (p > space_end) die("no space for code");
	{ u32 h = at * 2654435761u >> 17; while (all[h][1] && all[h][0] != at) h = (h + 1) % ALL; all[h][0] = at; all[h][1] = blocks + 1; }
	if ((at & MASK) < REACH) coded[(at & MASK) >> 14] = coded[((at & MASK) >> 14) + 1] = 1;
	block_top[blocks] = first_top; block_at[blocks] = at; block_code[blocks++] = start; jit_stats.blocks++; jit_stats.bytes += (p - start) * 2; jit_flush_icache(start, (p - start) * 2); return start;
}
void *jit_find(u32 at) {
	jit_stats.found++; void *c = NULL; if (want_flush) { flush(); want_flush = 0; kept_n = 0; }
	for (u32 h = at * 2654435761u >> 17; all[h][1]; h = (h + 1) % ALL) if (all[h][0] == at) { c = block_code[all[h][1] - 1]; break; }
	if (!c) c = compile(at); if (want_flush) c = compile(at);
	u32 t = at & (TABLE - 1); jit_table[t].at = at; jit_table[t].code = c; return c;
}
void jit_go(void) { static void (*const enter)(void) = jit_enter; cpu.hold = (u32)jit_link_asm; if (want_flush) { flush(); want_flush = 0; kept_n = 0; } enter(); }

/* a block is no good any more: its beginning leads to the next one that will be made for this address */
static void kill_block(int b) {
	u32 at = block_at[b]; u16 *s = block_code[b], *e = (b + 1 < blocks ? block_code[b + 1] : p) - 6; s[0] = 0xA000 | ((e - s - 2) & 0xFFF); s[1] = 9; jit_flush_icache(s, 4);
	for (u32 h = at * 2654435761u >> 17; all[h][1]; h = (h + 1) % ALL) if (all[h][0] == at && all[h][1] == (u32)b + 1) { all[h][0] = ~at; break; }
	u32 t = at & (TABLE - 1); if (jit_table[t].at == at) jit_table[t].at = ~0u;
}
/* the stack of the x87 is not as deep as it was when the block was made */
void *jit_top(u32 at) {
	for (u32 h = at * 2654435761u >> 17; all[h][1]; h = (h + 1) % ALL) if (all[h][0] == at) { int b = all[h][1] - 1; if (block_top[b] == (s8)cpu.top) break; if (churn[at % 1021] < 255) churn[at % 1021]++; kill_block(b); break; }
	return jit_find(at);
}
u32 jit_where(u32 pc) { if (pc < (u32)space || pc >= (u32)p || !blocks) return 0; int lo = 0, hi = blocks - 1; while (lo < hi) { int k = (lo + hi + 1) / 2; if ((u32)block_code[k] <= pc) lo = k; else hi = k - 1; } return block_at[lo]; }
/* ---- accesses that failed */
int jit_fault(u32 pc, u32 *r, u32 *fr, u32 address, int write) {
	(void)address; (void)write; u16 c = *(u16 *)pc; int n = c >> 8 & 15, m = c >> 4 & 15, size = 0, st = 0, fp = 0; u32 a = 0; jit_stats.faults++;
	switch (c >> 12) {
	case 0: size = 1 << (c & 3); if ((c & 15) >= 12) a = r[0] + r[m]; else if ((c & 15) >= 4 && (c & 15) < 7) { st = 1; a = r[0] + r[n]; } else return 0; break;
	case 1: size = 4; st = 1; a = r[n] + (c & 15) * 4; break; case 5: size = 4; a = r[m] + (c & 15) * 4; break;
	case 2: size = 1 << (c & 3); st = 1; a = r[n]; if (c & 4) { a -= size; } break;
	case 6: size = 1 << (c & 3); a = r[m]; break;
	case 15: fp = 1; size = 4; switch (c & 15) { case 6: a = r[0] + r[m]; break; case 7: st = 1; a = r[0] + r[n]; break; case 8: case 9: a = r[m]; break; case 10: st = 1; a = r[n]; break; case 11: st = 1; a = r[n] - 4; break; default: return 0; } break;
	default: return 0; }
	if (a >= MASK + 1) a &= MASK; u32 v = fp ? fr[m] : r[m]; int io = a >= 0x05000000;
	if (io) { u32 b = a | 0xF8000000; if (st) io_write(b, v, size); else v = io_read(b, size); }
	else if (a + size > REACH) { v = ~0u; }
	else { u8 *q = (u8 *)a; if (st) for (int i = 0; i < size; i++) q[i] = v >> i * 8; else { v = 0; for (int i = 0; i < size; i++) v |= (u32)q[i] << i * 8; } }
	if (st) { if (((c >> 12) == 2 && c & 4) || (fp && (c & 15) == 11)) r[n] = a; }
	else if (fp) { fr[n] = v; if ((c & 15) == 9) r[m] += 4; } else { if ((c >> 12) == 6 && (c & 15) >= 4) r[m] += size; r[n] = size == 1 ? (u32)(s8)v : size == 2 ? (u32)(s16)v : v; }
	if ((io ? size > 1 : a & (size - 1)) && pc >= (u32)space && pc < (u32)p) {                  /* the block is made anew, for such addresses */
		jit_stats.odd++; int lo = 0, hi = blocks - 1; while (lo < hi) { int k = (lo + hi + 1) / 2; if ((u32)block_code[k] <= pc) lo = k; else hi = k - 1; }
		u32 at = block_at[lo]; if (odd[ODDBIT(at) >> 3] >> (ODDBIT(at) & 7) & 1 && io) return 1; odd[ODDBIT(at) >> 3] |= 1 << (ODDBIT(at) & 7); if ((u16 *)pc >= block_code[lo] + 2) kill_block(lo);
	}
	return 1;
}
