#ifdef M68K_JIT
/* Translates the programs of the two 68000 into code of the SH-4. From the recompiler of the Saturn emulator
 * (saturn/sys/m68kjit.c), here with a map of the memory and a cache of code for each processor.
 *
 * A block starts where a jump goes to and follows the program over calls and jumps to known places. Flags are only
 * worked out where somebody reads them. The rare instructions are left to the interpreter C68K, which also takes the
 * interrupts; the counted cycles are the same as there. Registers are always up to date in its structure.
 * m68k_code marks each translated word outside of the cartridge: when one of them is written, everything is translated
 * again. Words that keep changing are left to the interpreter. A loop that only waits for a change in memory gives away
 * the rest of its time.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <stddef.h>
#include <string.h>
#include "m68k.h"
#include "m68kjit.h"

static c68k_struc *cpu;                          /* the one that is translated for */
enum { FC = 1, FV = 2, FZ = 4, FN = 8, FX = 16, ALL = 31 };
enum { INTERP, MOVE, MOVEA, LEA, PEA, ALU, ALUA, TST, NOTX, EXT, SWAP, BIT, SHIFT, SCC, DBRA, BCC, BSR, JMP, JSR, RTS, NOPX, MOVEM, MUL, EXG, SMALL, LINK, UNLK };
enum { ADD, SUB, CMP, AND, OR, EOR };
/* m: the mode, 7: a known address x, 10: known address and index, 11: the number x */
typedef struct { u8 m, r, xr, xl; s32 x; } Ea;
typedef struct { u8 kind, op, size, len, cyc, cc, rd, wr; Ea s, d; u32 to; s32 by; } Op;

/* words that change: place in md_memory / 16, how often, when last. The time counts the lines of the picture */
static u16 soft[32]; static u8 soft_n[32]; static u32 soft_at[32]; u32 m68k_time;
static int is_soft(u32 a) {
	u32 at = cpu->map[a >> 16 & 255].rd + (a & 0xFFFF) - md_memory; if (at >= MEMORY) return 0;
	for (int i = 0; i < 32; i++) if (soft_n[i] > 6 && soft[i] == at >> 4) return 1; return 0;
}
static u16 word(u32 a) { u8 *p = cpu->map[a >> 16 & 255].rd; return p ? *(u16 *)(p + (a & 0xFFFE)) : 0x4AFC; }
static int known_page(u32 a) { return cpu->map[a >> 16 & 255].rd != NULL; }
static u32 dword(u32 a) { return word(a) << 16 | word(a + 2); }

static const u8 ea_cyc[2][12] = { { 0, 0, 4, 4, 6, 8, 10, 8, 12, 8, 10, 4 }, { 0, 0, 8, 8, 10, 12, 14, 12, 16, 12, 14, 8 } };
static const u8 cc_rd[16] = { 0, 0, FC | FZ, FC | FZ, FC, FC, FZ, FZ, FV, FV, FN, FN, FN | FV, FN | FV, FN | FV | FZ, FN | FV | FZ };
/* what modes an instruction takes, one bit each: 0..6, then absolute w, l, from PC, with index, number */
#define M_ALL 0xFFF
#define M_DATA (M_ALL & ~2)
#define M_ALTER 0x1FF
#define M_DALTER (M_ALTER & ~2)
#define M_JUMP 0x7E4
static int cyc_i;                                /* row of the mode in ea_cyc */
static int ea(Ea *e, int mode, int reg, int size, u32 *p, int allowed) {
	int k = mode < 7 ? mode : 7 + reg;
	if (k > 11 || !(allowed >> k & 1) || (k == 1 && !size)) return 0;
	cyc_i = k; e->m = k; e->r = reg + 8 * (k > 0); e->x = 0;
	switch (k) {
	case 0: e->r = reg; break;
	case 5: e->x = (s16)word(*p); *p += 2; break;
	case 10: case 6: {
		u16 w = word(*p); e->x = (s8)w; e->xr = w >> 12; e->xl = w >> 11 & 1;
		if (k == 10) e->x += *p;
		*p += 2; break; }
	case 7: e->x = (s16)word(*p); *p += 2; break;
	case 8: e->m = 7; e->x = dword(*p); *p += 4; break;
	case 9: e->m = 7; e->x = *p + (s16)word(*p); *p += 2; break;
	case 11: if (size == 2) { e->x = dword(*p); *p += 4; } else { e->x = size ? (s16)word(*p) : (s8)word(*p); *p += 2; } break;
	}
	return 1;
}
static void decode(u32 pc, Op *f) {
	u16 op = word(pc); u32 p = pc + 2;
	int mode = op >> 3 & 7, reg = op & 7, r9 = op >> 9 & 7, sz = op >> 6 & 3, opm = op >> 6 & 7;
	memset(f, 0, sizeof *f);
	f->rd = f->wr = ALL; f->len = 2; f->by = 0;
#define EC(s) ea_cyc[(s) == 2][cyc_i]
#define FAIL do { f->kind = INTERP; f->rd = ALL; f->wr = 0; return; } while (0)
	if (is_soft(pc) || is_soft(pc + 8)) FAIL;
	f->size = sz;
	switch (op >> 12) {
	case 0:
		if (op & 0x100 || r9 == 4) {
			f->kind = BIT; f->op = sz; f->rd = 0; f->wr = FZ;
			if (op & 0x100) { if (mode == 1) FAIL; f->s.m = 0; f->s.r = r9; }
			else { f->s.m = 11; f->s.x = word(p) & 255; p += 2; }
			if (!ea(&f->d, mode, reg, 0, &p, sz ? M_DALTER : op & 0x100 ? M_DATA & ~0x800 : 0x7FD)) FAIL;
			f->size = mode ? 0 : 2;
			int c = (op & 0x100 ? 0 : 4) + EC(0);
			if (mode) f->cyc = c + (sz ? 8 : 4); else f->cyc = c + (sz == 2 ? 10 : sz ? 8 : 6);
			break;
		}
		if (sz == 3 || r9 == 7) FAIL;
		{ static const u8 k[] = { OR, AND, SUB, ADD, 0, EOR, CMP }; f->op = k[r9]; }
		f->kind = ALU; f->s.m = 11;
		if (mode == 7 && reg == 4) FAIL;
		if (sz == 2) { f->s.x = dword(p); p += 4; } else { f->s.x = sz ? (s16)word(p) : (s8)word(p); p += 2; }
		if (!ea(&f->d, mode, reg, sz, &p, M_DALTER)) FAIL;
		if (r9 == 6) f->cyc = !mode ? sz == 2 ? 14 : 8 : (sz == 2 ? 12 : 8) + EC(sz);
		else f->cyc = !mode ? sz == 2 ? 16 : 8 : (sz == 2 ? 20 : 12) + EC(sz);
		f->rd = 0; f->wr = r9 == 2 || r9 == 3 ? ALL : ALL & ~FX;
		break;
	case 1: case 2: case 3: {
		int dm = op >> 6 & 7; f->size = sz = op >> 12 == 1 ? 0 : op >> 12 == 2 ? 2 : 1;
		if (!ea(&f->s, mode, reg, sz, &p, M_ALL)) FAIL;
		f->cyc = 4 + EC(sz); f->rd = 0; f->wr = ALL & ~FX; f->kind = MOVE;
		if (dm == 1) { if (!sz) FAIL; f->kind = MOVEA; f->d.r = r9 + 8; f->d.m = 1; f->wr = 0; break; }
		if (!ea(&f->d, dm, r9, sz, &p, M_DALTER)) FAIL;
		f->cyc += EC(sz) - (dm == 4 ? 2 : 0);
		break; }
	case 4:
		if ((op & 0x1C0) == 0x1C0) {
			if (!ea(&f->s, mode, reg, 2, &p, M_JUMP)) FAIL;
			static const u8 c[12] = { 0, 0, 4, 0, 0, 8, 12, 8, 12, 8, 12 };
			f->kind = LEA; f->d.r = r9 + 8; f->rd = f->wr = 0; f->cyc = c[cyc_i]; break;
		}
		if (op == 0x4E71) { f->kind = NOPX; f->cyc = 4; f->rd = f->wr = 0; break; }
		if (op == 0x4E75) { f->kind = RTS; f->cyc = 16; f->rd = f->wr = 0; break; }
		if ((op & 0xFFF8) == 0x4E50) { f->kind = LINK; f->rd = f->wr = 0; f->d.r = reg + 8; f->s.x = (s16)word(p); p += 2; f->cyc = 16; if (reg == 7) FAIL; break; }
		if ((op & 0xFFF8) == 0x4E58) { f->kind = UNLK; f->rd = f->wr = 0; f->d.r = reg + 8; f->cyc = 12; if (reg == 7) FAIL; break; }
		if ((op & 0xFFF8) == 0x40C0) { f->kind = SMALL; f->to = op; f->rd = ALL; f->wr = 0; f->cyc = 6; break; }
		switch (op >> 6 & 63) {
		case 010: case 011: case 012:            /* clr: a move of 0 */
			f->kind = MOVE; f->s.m = 11; f->rd = 0; f->wr = ALL & ~FX;
			if (!ea(&f->d, mode, reg, sz, &p, M_DALTER)) FAIL;
			f->cyc = !mode ? sz == 2 ? 6 : 4 : (sz == 2 ? 12 : 8) + EC(sz); break;
		case 020: case 021: case 022: case 030: case 031: case 032:
			f->kind = (op & 0x200) ? NOTX : ALU; f->op = 7; f->rd = 0; f->wr = op & 0x200 ? ALL & ~FX : ALL;     /* 7: neg */
			if (!ea(&f->d, mode, reg, sz, &p, M_DALTER)) FAIL;
			f->cyc = !mode ? sz == 2 ? 6 : 4 : (sz == 2 ? 12 : 8) + EC(sz); break;
		case 050: case 051: case 052:
			f->kind = TST; f->rd = 0; f->wr = ALL & ~FX;
			if (!ea(&f->s, mode, reg, sz, &p, M_DALTER)) FAIL;
			f->cyc = 4 + EC(sz); break;
		case 041:
			f->rd = 0;
			if (!mode) { f->kind = SWAP; f->wr = ALL & ~FX; f->d.r = reg; f->cyc = 4; f->size = 2; break; }
			if (!ea(&f->s, mode, reg, 2, &p, M_JUMP)) FAIL;
			{ static const u8 c[12] = { 0, 0, 12, 0, 0, 16, 20, 16, 20, 16, 20 }; f->cyc = c[cyc_i]; }
			f->kind = PEA; f->wr = 0; break;
		case 042: case 043:
			if (!mode) { f->kind = EXT; f->rd = 0; f->wr = ALL & ~FX; f->d.r = reg; f->size = sz - 1; f->cyc = 4; break; }
			/* fall through */
		case 062: case 063: {
			int load = op >> 10 & 1; u16 list = word(p); p += 2;
			f->kind = MOVEM; f->op = load; f->size = sz - 1; f->rd = f->wr = 0; f->to = list;
			if (!ea(&f->s, mode, reg, 2, &p, load ? 0x7EC : 0x1F4)) FAIL;
			static const u8 c[12] = { 0, 0, 0, 0, 0, 4, 6, 4, 8, 4, 6 };
			f->cyc = (load ? 12 : 8) + c[cyc_i] + (mode == 3 || mode == 4 ? 0 : ea_cyc[sz == 3][cyc_i]);
			for (; list; list &= list - 1) f->cyc += sz == 2 ? 4 : 8;
			break; }
		case 072: case 073: {
			if (!ea(&f->s, mode, reg, 2, &p, M_JUMP)) FAIL;
			static const u8 c[12] = { 0, 0, 4, 0, 0, 6, 10, 6, 8, 6, 10 };
			f->kind = op & 0x40 ? JMP : JSR; f->rd = f->wr = 0; f->cyc = c[cyc_i] + (op & 0x40 ? 4 : 12);
			if (f->s.m == 7) { f->to = f->s.x; f->by = f->kind == JMP ? (s32)(f->to - p) : 0; }
			break; }
		default: FAIL;
		}
		break;
	case 5:
		if (sz == 3) {
			f->cc = op >> 8 & 15; f->rd = cc_rd[f->cc]; f->wr = 0; f->d.r = reg;
			if (mode == 0) { f->kind = SCC; f->cyc = 4; break; }          /* and 2 if it is so */
			if (mode != 1 || f->cc != 1) FAIL;
			f->kind = DBRA; f->to = p + (s16)word(p); p += 2; f->cyc = 14; break;     /* 10 if it jumps */
		}
		f->s.m = 11; f->s.x = r9 ? r9 : 8; f->op = op & 0x100 ? SUB : ADD; f->rd = 0;
		if (mode == 1) { if (!sz) FAIL; f->kind = ALUA; f->d.m = 1; f->d.r = reg + 8; f->size = 2; f->wr = 0; f->cyc = 8; break; }
		f->kind = ALU;
		if (!ea(&f->d, mode, reg, sz, &p, M_DALTER)) FAIL;
		f->cyc = (!mode ? sz == 2 ? 8 : 4 : sz == 2 ? 12 : 8) + EC(sz); break;
	case 6:
		f->cc = op >> 8 & 15; f->wr = 0; f->rd = f->cc == 1 ? 0 : cc_rd[f->cc];
		f->kind = f->cc == 1 ? BSR : BCC;
		if (op & 255) { f->by = (s8)op; f->to = p + f->by; f->cyc = 8; }
		else { f->by = (s16)word(p); f->to = p + f->by; p += 2; f->cyc = 12; }        /* 10 if it jumps */
		if (f->cc == 0) f->cyc = 10;
		if (f->cc == 1) f->cyc = 18;
		if (f->to & 1) FAIL;
		break;
	case 7:
		if (op & 0x100) FAIL;
		f->kind = MOVE; f->size = 2; f->s.m = 11; f->s.x = (s8)op; f->d.r = r9; f->rd = 0; f->wr = ALL & ~FX; f->cyc = 4; break;
	case 14: {
		int type = mode & 3;
		if (sz == 3) FAIL;
		if (mode & 4 || type == 2) { f->kind = SMALL; f->to = op; f->rd = ALL; f->wr = 0; f->cyc = (sz == 2 ? 8 : 6) + (mode & 4 ? 0 : 2 * (r9 ? r9 : 8)); break; }
		int n = r9 ? r9 : 8;
		if (n == 8 && !sz) { f->kind = SMALL; f->to = op; f->rd = ALL; f->wr = 0; f->cyc = 22; break; }
		f->kind = SHIFT; f->op = type | (op >> 6 & 4); f->s.m = 11; f->s.x = n; f->d.r = reg; f->rd = 0;
		f->wr = type == 3 ? ALL & ~FX : ALL; f->cyc = (sz == 2 ? 8 : 6) + 2 * n; break; }
	case 8: case 9: case 11: case 12: case 13: {
		int g = op >> 12;
		if (opm == 3 || opm == 7) {
			if (g == 8) FAIL;
			f->size = sz = opm == 3 ? 1 : 2; f->rd = 0;
			if (g == 12) {
				f->size = 1; f->op = opm == 7; f->kind = MUL; f->wr = ALL & ~FX; f->d.r = r9;
				if (!ea(&f->s, mode, reg, 1, &p, M_DATA)) FAIL;
				f->cyc = 50 + EC(1); break;
			}
			if (!ea(&f->s, mode, reg, sz, &p, M_ALL)) FAIL;
			f->kind = ALUA; f->d.m = 1; f->d.r = r9 + 8; f->op = g == 9 ? SUB : g == 11 ? CMP : ADD;
			f->wr = g == 11 ? ALL & ~FX : 0; f->cyc = (sz == 2 || g == 11 ? 6 : 8) + EC(sz) + (g != 11 && sz == 2 && f->s.m > 1 && f->s.m < 11 ? 2 : 0); break;
		}
		static const u8 k[] = { [8] = OR, [9] = SUB, [11] = CMP, [12] = AND, [13] = ADD };
		f->kind = ALU; f->op = k[g]; f->rd = 0; f->wr = g == 9 || g == 13 ? ALL : ALL & ~FX;
		if (opm < 3) {
			if (!ea(&f->s, mode, reg, sz, &p, g == 8 || g == 12 ? M_DATA : M_ALL)) FAIL;
			f->d.m = 0; f->d.r = r9; f->cyc = (sz == 2 ? 6 : 4) + EC(sz) + (sz == 2 && f->s.m > 1 && f->s.m < 11 ? 2 : 0); break;
		}
		if (g == 11) f->op = EOR;
		if (g == 12 && ((op & 0x1F8) == 0x140 || (op & 0x1F8) == 0x148 || (op & 0x1F8) == 0x188)) {
			f->kind = EXG; f->wr = 0; f->s.r = r9 + ((op & 0x1F8) == 0x148 ? 8 : 0); f->d.r = reg + (mode ? 8 : 0); f->cyc = 6; break;
		}
		if (!mode && (g == 9 || g == 13)) { f->kind = SMALL; f->to = op; f->rd = ALL; f->wr = 0; f->cyc = sz == 2 ? 8 : 4; break; }
		if (mode < 2 && !(g == 11 && mode == 0)) FAIL;
		f->s.m = 0; f->s.r = r9;
		if (!ea(&f->d, mode, reg, sz, &p, M_DALTER)) FAIL;
		f->cyc = !mode ? sz == 2 ? 8 : 4 : (sz == 2 ? 12 : 8) + EC(sz); break; }
	default: FAIL;
	}
	f->len = p - pc;
}

#ifndef DECODE_ONLY
#include <stdlib.h>
#ifdef __linux__
#include <sys/mman.h>
#define icache_sync_range(a, n) __builtin___clear_cache((char *)(a), (char *)(a) + (n))
#else
#include <kos.h>
#endif
#define MOST 28
struct M68kJitStats m68k_stats[2];
int m68k_exact, m68k_nap = 1;
u8 m68k_pages[MEMORY >> 16];
int m68_enter(int cycles, void *code, c68k_struc *cpu, void *hash);
extern u8 m68_leave[], m68_link[], m68_jump[], m68_rb[], m68_rw[], m68_rl[], m68_fl[], m68_wb[], m68_ww[], m68_wl[];
u32 m68_pc, m68_why, *m68_record;                /* what the code tells when it is left */

_Static_assert(offsetof(c68k_struc, flag_C) == 64 && offsetof(c68k_struc, map) == 64 + L68_MAP && offsetof(c68k_struc, CycleIO) == 64 + L68_IO, "see m68kjit.h");
typedef struct { u32 pc; u16 *code; u16 next; } Block;
static struct Jit {
	Block *blocks; int nblocks, most, size;
	u16 look[1 << H68];
	struct { u32 pc; void *code; } hash[1 << H68] __attribute__((aligned(32)));
	u16 *base, *limit, *o;
	int flush_wanted, native;                    /* native: translated code is running, not the interpreter */
	u8 has[256];                                 /* pages with translated programs */
} jits[2] = { { .most = 8000, .size = 1024 << 10 }, { .most = 4000, .size = 512 << 10 } }, *j;
static u16 *o; static int bad, waits;            /* waits: a bit for each jump back to the start that only waits */
#define JIT(c) (jits + ((c) != &cpu_main))
#define STATS (m68k_stats[j - jits])

/* ---- writing code */
#define E(x) (*o++ = (u16)(x))
#define NM(op, n, m) E((op) | (n) << 8 | (m) << 4)
#define NOP 0x0009
#define MOV(m, n) NM(0x6003, n, m)
#define ADDI(i, n) E(0x7000 | (n) << 8 | ((i) & 255))
#define MOVI(i, n) E(0xE000 | (n) << 8 | ((i) & 255))
#define ADDR(m, n) NM(0x300C, n, m)
#define SUBR(m, n) NM(0x3008, n, m)
#define ANDR(m, n) NM(0x2009, n, m)
#define XORR(m, n) NM(0x200A, n, m)
#define ORR(m, n) NM(0x200B, n, m)
#define TSTR(m, n) NM(0x2008, n, m)
#define SHLDR(m, n) NM(0x400D, n, m)
#define SHADR(m, n) NM(0x400C, n, m)
#define EXTU(s, m, n) NM(0x600C | (s), n, m)
#define EXTS(s, m, n) NM(0x600E | (s), n, m)
#define LDG(g, n) E(0x5000 | (n) << 8 | 14 << 4 | (g))
#define STG(m, g) E(0x1000 | 14 << 8 | (m) << 4 | (g))
#define LDF(f, n) E(0x5000 | (n) << 8 | 10 << 4 | (f))
#define STF(m, f) E(0x1000 | 10 << 8 | (m) << 4 | (f))
#define JSRR(n) E(0x400B | (n) << 8)
#define BT 0x8900
#define BF 0x8B00
#define BRA(to) do { u16 *at_ = o; *o++ = 0xA000 | (((to) - at_ - 2) & 0xFFF); } while (0)
enum { C_, V_, Z_, N_, X_ };
static Op ops[MOST + 1]; static u32 at_pc[MOST + 1];

static struct { u16 *at; u32 val; } pool[160]; static int npool;
typedef struct { u8 kind, reg, size; u16 *from, *from2, *back; u32 to; int cycles, idle; } Stub;
enum { S_READ, S_EXIT };
static Stub stubs[96]; static int nstubs;

static void literal(u32 v, int r) {
	if ((s32)v >= -128 && (s32)v < 128) { MOVI(v, r); return; }
	if (npool == 160) { bad = 1; return; }
	pool[npool].at = o; pool[npool++].val = v; E(0xD000 | r << 8);
}
static void put_pool(void) {
	if (!npool) return;
	if ((u32)o & 2) E(NOP);
	u32 *start = (u32 *)o, *e = start;
	for (int i = 0; i < npool; i++) {
		u32 *p = start; while (p < e && *p != pool[i].val) p++;
		if (p == e) *e++ = pool[i].val;
		u32 d = ((u32)p - (((u32)pool[i].at + 4) & ~3)) >> 2;
		if (d > 255) bad = 1; else *pool[i].at |= d;
	}
	o = (u16 *)e; npool = 0;
}
static void patch(u16 *at, u16 *to) { if (to - at - 2 > 127) bad = 1; else *at = (*at & 0xFF00) | ((to - at - 2) & 255); }
static void add_num(int v, int r, int t) {    /* t: may be used for a big number */
	if (!v) return;
	if (v >= -256 && v < 254) { while (v) { int p = v > 127 ? 127 : v < -128 ? -128 : v; ADDI(p, r); v -= p; } return; }
	literal(v, t); ADDR(t, r);
}
static void shift_left(int r, int n, int t) { /* logical, negative: to the right */
	switch (n) {
	case 0: return;
	case 1: E(0x4000 | r << 8); return;   case -1: E(0x4001 | r << 8); return;
	case 2: E(0x4008 | r << 8); return;   case -2: E(0x4009 | r << 8); return;
	case 8: E(0x4018 | r << 8); return;   case -8: E(0x4019 | r << 8); return;
	case 16: E(0x4028 | r << 8); return;  case -16: E(0x4029 | r << 8); return;
	case 24: E(0x4028 | r << 8); E(0x4018 | r << 8); return;
	case -24: E(0x4029 | r << 8); E(0x4019 | r << 8); return;
	}
	MOVI(n, t); SHLDR(t, r);
}

/* ---- registers r4..r9 */
static s8 holds[10]; static u32 used[10]; static u32 now;   /* used: when; an instruction does not lose its own */
static u8 locked[10];
static int find(void) {
	int best = -1;
	for (int r = 4; r < 10; r++) if (!locked[r] && (best < 0 || used[r] < used[best])) best = r;
	if (best < 0) { bad = 1; best = 4; }
	used[best] = ++now; locked[best] = 1; holds[best] = -1;
	return best;
}
static int at_hand(int g) { for (int r = 4; r < 10; r++) if (holds[r] == g) { used[r] = ++now; locked[r] = 1; return r; } return -1; }
static int def(int g) { int r = at_hand(g); if (r < 0) { r = find(); holds[r] = g; } return r; }
static int get(int g) { int r = at_hand(g); if (r < 0) { r = find(); holds[r] = g; LDG(g, r); } return r; }
static void forget(int g) { for (int r = 4; r < 10; r++) if (holds[r] == g) holds[r] = -1; }
/* the low part of a register of data; T survives, r0 does not */
static void put_low(int g, int v, int size) {
	int h = get(g);
	if (size == 2) { MOV(v, h); }
	else if (size) { E(0x6009 | h << 8 | h << 4); E(0x6009 | v << 4); NM(0x200D, 0, h); MOV(0, h); }
	else { EXTU(0, v, 0); E(0x4019 | h << 8); E(0x4018 | h << 8); ORR(0, h); }
	STG(h, g);
}

/* ---- memory. The address is in r0. */
static int to_chips;                             /* the write goes to a known address that is no memory */
static int cyc;                                  /* cycles of this block until behind the instruction, not yet taken from r13 */
static void early(int on) { int n = cyc > 120 ? 120 : cyc; if (n) ADDI(on ? -n : n, 13); }
static void slow_read(int size, int t) {        /* also for addresses that are known not to be memory */
	E(0x2F16); literal((u32)(size == 0 ? m68_rb : size == 1 ? m68_rw : m68_rl), 1); JSRR(1); E(NOP);
}
static void load(int size, int t) {
	Stub *s = stubs + nstubs++;
	if (nstubs > 90) { bad = 1; nstubs = 0; return; }
	s->kind = S_READ; s->reg = t; s->size = size; s->cycles = cyc; s->from2 = NULL;
	if (size) { E(0xC801); s->from2 = o; E(BF); }
	MOV(0, 2); E(0x4229); EXTU(0, 2, 2); E(0x4208); E(0x4200); ADDR(11, 2); E(0x6222); TSTR(2, 2); s->from = o; E(BT);
	EXTU(1, 0, 0);
	if (!size) { E(0xCA01); E(0x000C | t << 8 | 2 << 4); }
	else if (size == 1) E(0x000D | t << 8 | 2 << 4);
	else { ADDR(2, 0); E(0x6005 | t << 8); E(0x6001); E(0x4028 | t << 8); EXTU(1, 0, 0); ORR(0, t); }
	s->back = o;
}
/* what never moves: the cartridge, unless it changes its banks, and the work RAM */
static u8 *fixed(u32 a) {
	u8 *p = cpu->map[a >> 16 & 255].rd; if (!p) return NULL;
	u32 at = p - md_memory; if (at >= 0x90000 && at < MEMORY) return NULL;
	if (cpu == &cpu_main && at >= 0x10000 && at < MEMORY) return NULL;
	return m68k_moving && at >= MEMORY ? NULL : p + (a & 0xFFFF);
}
static void load_at(int size, u32 a, int t) {   /* a known address */
	a &= 0xFFFFFF; u8 *p = fixed(a);
	if (p && !(size && a & 1) && (a & 0xFFFF) < 0xFFFD) {
		if (size == 2 && !(a & 2)) { literal((u32)p, 0); E(0x6002 | t << 8); E(0x6009 | t << 8 | t << 4); return; }
		literal(size ? (u32)p : (u32)p ^ 1, 0);
		if (!size) E(0x6000 | t << 8);
		else { E((size == 2 ? 0x6005 : 0x6001) | t << 8); if (size == 2) { E(0x6001); E(0x4028 | t << 8); EXTU(1, 0, 0); ORR(0, t); } }
		return;
	}
	literal(a, 0); if (cpu->map[a >> 16].rd) { load(size, t); return; }
	early(1); slow_read(size, t); early(0); MOV(0, t);
}
static void store_(int size) { literal((u32)(size == 0 ? m68_wb : size == 1 ? m68_ww : m68_wl), 2); JSRR(2); E(NOP); }   /* r1 */
static void store(int size) { if (to_chips) early(1); store_(size); if (to_chips) early(0); to_chips = 0; }
static void put_address(u32 a) { literal(a, 0); to_chips = !cpu->map[a >> 16 & 255].wr; }
static int step_of(const Ea *e, int size) { return size == 2 ? 4 : size == 1 || e->r == 15 ? 2 : 1; }
/* leaves the address in r0, or returns 1: it is e->x. Uses r2 for index and big distances. */
static int address(const Ea *e, int size) {
	int h;
	switch (e->m) {
	case 2: MOV(get(e->r), 0); return 0;
	case 3: h = get(e->r); MOV(h, 0); ADDI(step_of(e, size), h); STG(h, e->r); return 0;
	case 4: h = get(e->r); ADDI(-step_of(e, size), h); STG(h, e->r); MOV(h, 0); return 0;
	case 5: h = get(e->r); MOV(h, 0); add_num(e->x, 0, 2); return 0;
	case 6: case 10:
		h = get(e->xr); if (e->xl) MOV(h, 0); else EXTS(1, h, 0);
		if (e->m == 6) { ADDR(get(e->r), 0); if (e->x) ADDI(e->x, 0); } else { literal(e->x, 2); ADDR(2, 0); }
		return 0;
	}
	return 1;
}
/* the value of an operand with its sign; the register it is in: t or that of the 68000 */
static int value(const Ea *e, int size, int t) {
	int h;
	switch (e->m) {
	case 12: return t;                       /* is there already */
	case 0: case 1: h = get(e->r); if (size == 2) return h; EXTS(size, h, t); return t;
	case 11: literal(size == 2 ? e->x : size ? (s16)e->x : (s8)e->x, t); return t;
	}
	if (address(e, size)) load_at(size, e->x, t); else load(size, t);
	return t;
}

/* ---- flags. The result, with its sign, stays in a register for the jump behind the instruction. */
static int fact, fact_size, fact_z;            /* fact_z: only tells whether it was 0 */
static void result_flags(int v, int size, int S) {
	if (S & FZ) STF(v, Z_);
	if (S & FN) { if (size) { MOV(v, 0); shift_left(0, size == 1 ? -8 : -24, 2); STF(0, N_); } else STF(v, N_); }
	fact = v; fact_size = size; fact_z = 0;
}
static void no_cv(int S) { if (S & (FC | FV)) { MOVI(0, 0); if (S & FC) STF(0, C_); if (S & FV) STF(0, V_); } }
static int zero_test(void) { int r = fact; if (r < 0) LDF(Z_, r = 1); return r; }
static void sign_bit(void) {                    /* N in bit 7 of r0 */
	if (fact < 0 || fact_z) LDF(N_, 0); else { MOV(fact, 0); if (fact_size) shift_left(0, fact_size == 1 ? -8 : -24, 2); }
}
/* T = whether cc or its opposite is true; returns 1 for cc */
static int condition(int cc) {
	int z;
	switch (cc >> 1) {
	case 1: z = zero_test(); LDF(C_, 0); TSTR(z, z); E(0x4019); E(0x0229); E(0xC901); ORR(2, 0); E(0x2008); break;
	case 2: LDF(C_, 0); E(0x4019); E(0xC801); break;
	case 3: z = zero_test(); TSTR(z, z); return cc & 1;
	case 4: LDF(V_, 0); E(0xC880); break;
	case 5: if (fact >= 0 && !fact_z) { E(0x4011 | fact << 8); break; } LDF(N_, 0); E(0xC880); break;
	case 6: sign_bit(); LDF(V_, 2); XORR(2, 0); E(0xC880); break;
	case 7: z = zero_test(); if (z == 1) { MOV(1, 3); z = 3; } sign_bit(); LDF(V_, 2); XORR(2, 0); E(0xC980); TSTR(z, z); E(0x0229); ORR(2, 0); E(0x2008); break;
	}
	return !(cc & 1);
}

/* ---- leaving a block */
static void put_link(u32 target) {
	u16 *at = o; u32 rec = ((u32)(o + 3) + 3) & ~3;
	E(0xD100 | (rec - (((u32)at + 4) & ~3)) >> 2); E(0x410B); E(NOP);
	if ((u32)o & 2) E(NOP);
	*(u32 *)o = (u32)m68_link; ((u32 *)o)[1] = target; o += 4;
}
static void leave(u32 pc, int why) { literal(pc, 0); MOVI(why, 1); literal((u32)m68_leave, 2); E(0x422B); E(NOP); }
static void leave_to(u32 target, int cycles, int idle) {
	if (idle) MOVI(0, 13); else add_num(-cycles, 13, 1);
	put_link(target);
}
static void put_stubs(void) {
	for (int i = 0; i < nstubs; i++) {
		Stub *s = stubs + i;
		patch(s->from, o);
		switch (s->kind) {
		case S_READ: if (s->from2) patch(s->from2, o); cyc = s->cycles; early(1); slow_read(s->size, s->reg); early(0); if (s->back - o - 2 < -2047) bad = 1; BRA(s->back); MOV(0, s->reg); break;
		case S_EXIT: leave_to(s->to, s->cycles, s->idle); break;
		}
	}
	nstubs = 0;
}

/* ---- the instructions */
static u8 live[MOST + 1], after[MOST + 1]; static int nops;

static void alu(Op *f, int L, int S) {
	int neg = f->op == 7, op = neg ? SUB : f->op, size = f->size, arith = op <= CMP, zx = arith && size < 2 && L & (FC | FX);
	int s, d, t = -1;
	if (neg) f->s = f->d;
	if (neg && f->d.m) { int k = address(&f->d, size); if (k) literal(f->d.x, 0); t = find(); MOV(0, t); load(size, 1); s = 1; }
	else s = value(&f->s, size, 1);
	if (zx) { EXTU(size, s, 1); s = 1; }
	if (neg) { MOVI(0, 2); d = 2; }
	else if (f->d.m == 0) {
		int h = get(f->d.r);
		if (size == 2 && !L && op != CMP) {          /* nobody asks for flags */
			static const u16 code[] = { 0x300C, 0x3008, 0, 0x2009, 0x200B, 0x200A };
			NM(code[op], h, s); STG(h, f->d.r); fact = -1; return;
		}
		if (size == 2) d = h; else if (zx) { EXTU(size, h, 2); d = 2; } else { EXTS(size, h, 2); d = 2; }
	} else {
		if (address(&f->d, size)) { if (op == CMP) { load_at(size, f->d.x, 2); goto have; } literal(f->d.x, 0); }
		if (op != CMP) { t = find(); MOV(0, t); }
		load(size, 2);
	have:
		if (zx) EXTU(size, 2, 2);
		d = 2;
	}
	MOV(d, 3);
	if (arith) {
		if (size == 2 && L & (FC | FX)) {
			E(0x0008); NM(op == ADD ? 0x300E : 0x300A, 3, s); E(0x0029); E(0x4018);
			if (L & FC) STF(0, C_); if (L & FX && op != CMP) STF(0, X_);
		} else {
			if (op == ADD) ADDR(s, 3); else SUBR(s, 3);
			if (L & (FC | FX)) {
				int r = 3; if (size) { MOV(3, 0); E(0x4019); r = 0; }
				if (L & FC) STF(r, C_); if (L & FX && op != CMP) STF(r, X_);
			}
		}
		if (L & FV) {                          /* add: (s ^ r) & (d ^ r), else (s ^ d) & (r ^ d) */
			MOV(s, 0); XORR(op == ADD ? 3 : d, 0);
			if (d != 2) MOV(d, 2);
			XORR(3, 2); ANDR(2, 0); if (size) shift_left(0, size == 1 ? -8 : -24, 2);
			STF(0, V_);
		}
		if (size < 2) EXTS(size, 3, 3);
	} else {
		NM(op == AND ? 0x2009 : op == OR ? 0x200B : 0x200A, 3, s);
		no_cv(L);
	}
	result_flags(3, size, S);
	if (op == CMP) return;
	if (f->d.m == 0) put_low(f->d.r, 3, size); else { MOV(3, 1); MOV(t, 0); store(size); }
}
static void bit(Op *f, int S) {
	int size = f->size, v, m = 3, t = -1;
	if (f->d.m == 0) { v = get(f->d.r); }
	else {
		if (address(&f->d, 0)) { if (!f->op) { load_at(0, f->d.x, 1); goto have; } literal(f->d.x, 0); }
		if (f->op) { t = find(); MOV(0, t); }
		load(0, 1);
	have: v = 1;
	}
	int lim = size == 2 ? 31 : 7;
	if (f->s.m == 11) {
		u32 b = 1u << (f->s.x & lim);
		if (!f->op && b < 256 && v != 1) { MOV(v, 0); E(0xC900 | b); MOV(0, 3); goto done; }
		if (b == 128) { MOVI(1, 3); shift_left(3, 7, 2); } else if (b < 128) MOVI(b, 3); else literal(b, 3);
	} else { MOV(get(f->s.r), 0); E(0xC900 | lim); MOVI(1, 3); SHLDR(0, 3); }
	if (f->op) {
		if (v != 1) MOV(v, 1);
		MOV(3, 2);
		switch (f->op) {
		case 1: XORR(3, 1); XORR(1, 2); ANDR(2, 3); break;     /* the bit was the other one before */
		case 2: MOV(1, 0); ORR(3, 1); XORR(3, 1); ANDR(0, 3); break;
		case 3: MOV(1, 0); ORR(3, 1); ANDR(0, 3); break;
		}
	} else ANDR(v, 3);
done:
	if (S & FZ) STF(3, Z_);
	fact = 3; fact_z = 1;
	if (f->op) { if (t < 0) put_low(f->d.r, 1, 2); else { MOV(t, 0); store(0); } }
}
static void shift(Op *f, int L, int S) {
	int size = f->size, bits = 8 << size, n = f->s.x, left = f->op & 4, type = f->op & 3, h = get(f->d.r);
	int sext = type == 0;
	if (size == 2) MOV(h, 1); else if (sext) EXTS(size, h, 1); else EXTU(size, h, 1);
	if (L & (FC | FX)) {
		MOV(1, 0); shift_left(0, left ? 8 - bits + n : 9 - n, 2);
		if (L & FC) STF(0, C_); if (L & FX && type != 3) STF(0, X_);
	}
	MOV(1, 3);
	if (type == 3) { shift_left(3, left ? n : -n, 2); MOV(1, 0); shift_left(0, left ? n - bits : bits - n, 2); ORR(0, 3); }
	else if (left) shift_left(3, n, 2);
	else if (sext) { if (n == 1) E(0x4021 | 3 << 8); else { MOVI(-n, 2); SHADR(2, 3); } }
	else shift_left(3, -n, 2);
	if (size < 2) EXTS(size, 3, 3);
	if (L & FV) {
		if (type == 0 && left) {               /* has the sign changed on the way? */
			MOV(3, 0); MOVI(-n, 2); SHADR(2, 0); NM(0x3000, 0, 1); E(0x0029); E(0xCA01); shift_left(0, 7, 2);
		} else MOVI(0, 0);
		STF(0, V_);
	}
	result_flags(3, size, S);
	put_low(f->d.r, 3, size);
}
static void movem(Op *f) {
	int step = f->size == 2 ? 4 : 2, t;
	if (address(&(Ea){ f->s.m == 3 || f->s.m == 4 ? 2 : f->s.m, f->s.r, f->s.xr, f->s.xl, f->s.x }, 2)) literal(f->s.x, 0);
	t = find(); MOV(0, t);
	for (int i = 0; i < 16; i++) if (f->to >> i & 1) {
		int g = f->s.m == 4 ? 15 - i : i;
		if (f->s.m == 4) ADDI(-step, t);
		MOV(t, 0);
		if (f->op) { literal((u32)m68_fl, 2); JSRR(2); MOVI(f->size, 1); STG(0, g); forget(g); }
		else { LDG(g, 1); store(f->size); }
		if (f->s.m != 4) ADDI(step, t);
	}
	if (f->s.m == 3 || f->s.m == 4) { int h = def(f->s.r); MOV(t, h); STG(h, f->s.r); }
}
/* what is not worth to be translated: a function does it. Returns the cycles that depend on the numbers */
static s32 small_(c68k_struc *c, u32 op) {
	u32 *d = &c->D[op & 7], sz = op >> 6 & 3, bits = 8 << sz, mask = sz == 2 ? ~0u : (1u << bits) - 1, x = *d & mask, r, top = 1u << (bits - 1); s32 more = 0;
	if (op >> 12 == 4) { *(u16 *)d = m68k_sr(c); return 0; }
	if (op >> 12 != 14) {                         /* addx, subx */
		u32 y = c->D[op >> 9 & 7] & mask, k = c->flag_X >> 8 & 1, out; d = &c->D[op >> 9 & 7];
		if (op >> 12 == 13) { r = (x + y + k) & mask; out = ((x & y) | (~r & (x | y))) & top; c->flag_V = ((x ^ r) & (y ^ r)) & top ? 0x80 : 0; }
		else { r = (y - x - k) & mask; out = ((x & r) | (~y & (x | r))) & top; c->flag_V = ((x ^ y) & (y ^ r)) & top ? 0x80 : 0; }
		c->flag_X = c->flag_C = out ? 0x100 : 0; c->flag_N = r & top ? 0x80 : 0; c->flag_notZ |= r;
		*d = (*d & ~mask) | r; return 0;
	}
	int n = op >> 9 & 7, left = op & 0x100, type = op >> 3 & 3; if (op & 0x20) { n = c->D[n] & 63; more = n * 2; } else if (!n) n = 8;
	r = x; c->flag_V = 0; u32 out = 0;
	if (type == 2) {                              /* through X */
		u32 k = c->flag_X >> 8 & 1; for (int i = n % (bits + 1); i; i--) { if (left) { out = r >> (bits - 1) & 1; r = (r << 1 | k) & mask; } else { out = r & 1; r = r >> 1 | k << (bits - 1); } k = out; }
		c->flag_C = c->flag_X = k << 8;
	} else if (!n) c->flag_C = 0;
	else if (type == 3) {
		int k = n & (bits - 1); if (k) r = (left ? r << k | r >> (bits - k) : r >> k | r << (bits - k)) & mask;
		c->flag_C = (left ? r & 1 : r >> (bits - 1) & 1) << 8;
	} else {
		if (left) {
			if (n < (int)bits) { out = x >> (bits - n) & 1; r = x << n & mask; } else { r = 0; out = n == (int)bits ? x & 1 : 0; }
			if (!type) { if (n < (int)bits) { u32 m = mask & ~((top >> n) - 1) ; m = (u32)((s32)(top << (32 - bits)) >> n) >> (32 - bits) & mask; c->flag_V = (x & m) && (x & m) != m ? 0x80 : 0; } else c->flag_V = x ? 0x80 : 0; }
		} else if (type) { if (n < (int)bits) { out = x >> (n - 1) & 1; r = x >> n; } else { r = 0; out = n == (int)bits ? x >> (bits - 1) & 1 : 0; } }
		else { s32 v = (s32)(x << (32 - bits)) >> (32 - bits); int k = n > 31 ? 31 : n; out = n > 31 ? v >> 31 & 1 : v >> (n - 1) & 1; r = v >> k & mask; }
		c->flag_C = c->flag_X = out << 8;
	}
	c->flag_N = r & top ? 0x80 : 0; c->flag_notZ = r; *d = (*d & ~mask) | r; return more;
}
#ifdef __linux__
#define SMALL_ENTRY
#endif
static void small(Op *f) {
	literal((u32)small_, 1); MOV(14, 4); literal(f->to, 5); E(0x410B); E(NOP); if (f->to >> 12 == 14 && f->to & 0x20) SUBR(0, 13);
	memset(holds, -1, sizeof holds);
}
static void push(u32 pc) {
	int h = get(15); ADDI(-4, h); STG(h, 15); MOV(h, 0); literal(pc, 1); store(2);
}
static u32 body(void) {                         /* returns bits: the block is closed */
	cyc = 0;
	for (int i = 0; i < nops; i++) {
		Op *f = ops + i; int h, v, L = live[i], S = L, t;
		u32 next = at_pc[i] + f->len;
		if (f->kind != BCC && f->kind != SCC) {
			fact = -1;
			if (i + 1 < nops && (ops[i + 1].kind == BCC || ops[i + 1].kind == SCC)) S = after[i + 1];    /* which gets N and Z from the register */
			if (f->kind == BIT && i + 1 < nops && ops[i + 1].cc >> 1 != 3) S = L;
		}
		memset(locked, 0, sizeof locked);
		cyc += f->cyc;
		switch (f->kind) {
		case INTERP: add_num(-cyc, 13, 1); leave(at_pc[i], L68_INTERP); return 1;
		case MOVE:
			v = value(&f->s, f->size, 1);
			no_cv(L);
			if (f->d.m == 0) {
				result_flags(v, f->size, S);
				if (f->size == 2) { h = def(f->d.r); MOV(v, h); STG(h, f->d.r); } else put_low(f->d.r, v, f->size);
			} else {
				if (v != 1) MOV(v, 1);
				result_flags(1, f->size, S);
				if (address(&f->d, f->size)) put_address(f->d.x);
				store(f->size);
			}
			break;
		case MOVEA:
			v = value(&f->s, f->size, 1);
			h = def(f->d.r); MOV(v, h); STG(h, f->d.r); break;
		case LEA:
			if (address(&f->s, 2)) { h = def(f->d.r); literal(f->s.x, h); }
			else { h = def(f->d.r); MOV(0, h); }
			STG(h, f->d.r); break;
		case PEA:
			if (address(&f->s, 2)) literal(f->s.x, 1); else MOV(0, 1);
			h = get(15); ADDI(-4, h); STG(h, 15); MOV(h, 0); store(2); break;
		case ALU: alu(f, L, S); break;
		case ALUA:
			if (f->op != CMP && f->s.m == 11 && f->s.x >= -128 && f->s.x < 128) {
				h = get(f->d.r); ADDI(f->op == SUB ? -f->s.x : f->s.x, h); STG(h, f->d.r); break;
			}
			v = value(&f->s, f->size, 1);
			if (f->op == CMP) { Op c = *f; c.size = 2; c.s.m = 12; c.d.m = 0; if (v != 1) MOV(v, 1); alu(&c, L, S); break; }
			h = get(f->d.r); if (f->op == ADD) ADDR(v, h); else SUBR(v, h);
			STG(h, f->d.r); break;
		case TST: v = value(&f->s, f->size, 1); no_cv(L); result_flags(v, f->size, S); break;
		case NOTX:
			if (f->d.m == 0) { t = -1; v = value(&f->d, f->size, 1); }
			else { if (address(&f->d, f->size)) put_address(f->d.x); t = find(); MOV(0, t); load(f->size, 1); v = 1; }
			NM(0x6007, 1, v); no_cv(L); result_flags(1, f->size, S);
			if (t < 0) put_low(f->d.r, 1, f->size); else { MOV(t, 0); store(f->size); }
			break;
		case EXT: h = get(f->d.r); EXTS(f->size - 1, h, 3); no_cv(L); result_flags(3, f->size, S); put_low(f->d.r, 3, f->size); break;
		case SWAP: h = get(f->d.r); E(0x6009 | h << 8 | h << 4); STG(h, f->d.r); no_cv(L); result_flags(h, 2, S); break;
		case BIT: bit(f, S); break;
		case SHIFT: shift(f, L, S); break;
		case MUL:
			v = value(&f->s, 1, 1); h = get(f->d.r);
			E((f->op ? 0x200F : 0x200E) | v << 8 | h << 4); E(0x031A);
			no_cv(L); result_flags(3, 2, S); put_low(f->d.r, 3, 2); break;
		case EXG: h = get(f->s.r); v = get(f->d.r); if (h == v) break; MOV(h, 0); MOV(v, h); MOV(0, v); STG(h, f->s.r); STG(v, f->d.r); break;
		case NOPX: break;
		case SMALL: small(f); break;
		case LINK: h = get(15); ADDI(-4, h); MOV(h, 0); MOV(get(f->d.r), 1); STG(h, 15); store(2); h = get(15); v = def(f->d.r); MOV(h, v); STG(v, f->d.r); add_num(f->s.x, h, 0); STG(h, 15); break;
		case UNLK: v = get(f->d.r); MOV(v, 0); h = def(15); MOV(v, h); ADDI(4, h); STG(h, 15); load(2, 3); v = def(f->d.r); MOV(3, v); STG(v, f->d.r); break;
		case MOVEM: movem(f); break;
		case SCC:
			if (f->cc < 2) MOVI(f->cc - 1, 3);
			else { t = condition(f->cc); E(0x0329); if (!t) { MOV(3, 0); E(0xCA01); MOV(0, 3); } NM(0x600B, 3, 3); }       /* 0 or -1 */
			ADDR(3, 13); ADDR(3, 13);              /* two cycles more */
			put_low(f->d.r, 3, 0); fact = -1; break;
		case BCC:
			if (f->cc == 0) {
				if (i + 1 < nops) break;          /* goes on there */
				leave_to(f->to, cyc, i < 8 && waits >> i & 1); return 1;
			}
			t = condition(f->cc);
			{ Stub *s = stubs + nstubs++; s->kind = S_EXIT; s->from = o; s->to = f->to; s->cycles = cyc - f->cyc + 10; s->idle = i < 8 && waits >> i & 1; E(t ? BT : BF); }
			break;
		case DBRA: {
			h = get(f->d.r); EXTU(1, h, 1); MOV(1, 3); ADDI(-1, 3); TSTR(1, 1); put_low(f->d.r, 3, 1);
			Stub *s = stubs + nstubs++; s->kind = S_EXIT; s->from = o; s->to = f->to; s->cycles = cyc - 4; s->idle = 0; E(BF);
			break; }
		case BSR: push(next); if (i + 1 < nops) break; leave_to(f->to, cyc, 0); return 1;
		case JSR: case JMP:
			if (f->s.m == 7) {
				if (f->kind == JSR) push(next);
				if (i + 1 < nops) break;
				leave_to(f->to, cyc, 0); return 1;
			}
			address(&f->s, 2);
			if (f->kind == JSR) { t = find(); MOV(0, t); push(next); MOV(t, 0); }
			goto jump;
		case RTS: h = get(15); MOV(h, 0); ADDI(4, h); STG(h, 15); load(2, 3); MOV(3, 0);
		jump: add_num(-cyc, 13, 1); literal((u32)m68_jump, 1); E(0x412B); E(NOP); return 1;
		}
	}
	leave_to(at_pc[nops], cyc, 0);
	return 1;
}

static int live_at(u32 pc, int depth) {
	int want = ALL, in = 0; Op f;
	if (m68k_exact) return ALL;
	for (int n = 0; n < 8 && known_page(pc); n++) {
		decode(pc, &f);
		in |= f.rd & want; want &= ~f.wr;
		if (!want || f.kind == INTERP) return in;
		pc += f.len;
		if (f.kind == BCC && f.cc) { if (!depth) return in | want; in |= live_at(f.to, depth - 1) & want; }
		else if (f.kind == BCC || f.kind == BSR || ((f.kind == JMP || f.kind == JSR) && f.s.m == 7)) pc = f.to;
		else if (f.kind == JMP || f.kind == JSR || f.kind == RTS) return in | want;
	}
	return in | want;
}
static void mark(u32 pc, int len) {
	for (u32 a = pc; a < pc + len; a += 2) {
		int page = a >> 16 & 255; u32 at = cpu->map[page].rd + (a & 0xFFFF) - md_memory; j->has[page] = 1;
		if (at >= MEMORY) continue;
		m68k_code[at >> 4] |= 1 << (at >> 1 & 7);
		if (m68k_pages[at >> 16]) continue;
		m68k_pages[at >> 16] = 1; u8 *p = md_memory + (at & ~0xFFFF);
		for (int i = 0; i < 256; i++) { if (cpu_main.map[i].wr == p) cpu_main.map[i].wr++; if (cpu_sub.map[i].wr == p) cpu_sub.map[i].wr++; }
	}
}
/* does the block only look at memory and go round? */
static int memory_now(const Ea *e) { u32 a; if (e->m < 2 || e->m == 11) return 1; if (e->m == 7) a = e->x; else if (e->m == 2 || e->m == 5) a = cpu->A[e->r - 8] + (e->m == 5 ? e->x : 0); else return 0; return known_page(a); }
static int only_waits(void) {
	int back = 0; if (!m68k_nap) return 0;          /* a bit for each jump back that comes before anything else is done */
	for (int i = 0; i < nops && i < 8; i++) {
		Op *f = ops + i;
		switch (f->kind) {
		case TST: if (!memory_now(&f->s)) return back; break;
		case BIT: if (f->op || !memory_now(&f->d)) return back; break;
		case ALU: if ((f->op != CMP && !(f->op == AND && f->d.m == 0 && f->s.m == 11 && i)) || !memory_now(&f->s) || !memory_now(&f->d)) return back; break;
		case ALUA: if (f->op != CMP || !memory_now(&f->s)) return back; break;
		case MOVE:
			if (f->d.m == 7 && (f->d.x & 0xFFFFFC) == 0xC00004 && f->size == 1 && f->s.m == 11 && (f->s.x & 0xC000) == 0x8000) break;      /* the same into a register of the picture each time round: After Burner */
			if (f->d.m || !memory_now(&f->s) || f->s.m == 0) return back; break;
		case BCC: if (f->to == at_pc[0]) back |= 1 << i; if (!f->cc) return back; break;
		case NOPX: break;
		default: return back;
		}
	}
	return back;
}

/* a program that puts something into an instruction that is just ahead, e.g. the address of a jump: the block ends before it */
static int writes_to(u32 p, int len) {
	for (int i = 0; i < nops; i++) if (ops[i].d.m == 7 && (ops[i].d.x & 0xFFFFFF) < p + len && (ops[i].d.x & 0xFFFFFF) + 4 > p) return 1;
	return 0;
}
static Block *translate(u32 pc) {
	int most = MOST;
again:
	if (j->nblocks >= j->most || j->limit - o < 4096) { m68k_flush(cpu); o = j->o; }
	u32 p = pc; nops = 0;
	int out = ALL, closed = 0;
	while (nops < most) {
		Op *f = ops + nops; decode(p, f);
		if (writes_to(p, f->len)) break;
		at_pc[nops++] = p; p += f->len;
		if (f->kind == INTERP || f->kind == RTS) { closed = 1; break; }
		u32 to = 0;
		if (f->kind == BCC && !f->cc || f->kind == BSR) to = f->to;
		else if (f->kind == JMP || f->kind == JSR) { if (f->s.m != 7) { closed = 1; break; } to = f->to; }
		else { if (f->kind == DBRA && f->to < p && f->to >= pc) { out = live_at(p, 1); break; } continue; }
		int known = !known_page(to) || (f->kind != BSR && f->kind != JSR && f->by < -20) || nops == most;
		for (int i = 0; i < nops; i++) if (at_pc[i] == to) known = 1;
		if (known) { out = known_page(to) ? live_at(to, 1) : ALL; closed = 1; break; }
		p = to;
	}
	if (!closed && (nops == most || writes_to(p, 2))) out = live_at(p, 1);
	at_pc[nops] = p;
	for (int i = nops; i--; ) {
		Op *f = ops + i;
		if (f->kind == BCC && f->cc) out |= live_at(f->to, 1);
		if (f->kind == DBRA) out |= live_at(f->to, 1);
		after[i] = out; live[i] = out & (f->kind == BCC || f->kind == SCC ? ALL : f->wr);
		out = (out & ~f->wr) | f->rd;
	}
	/* the way out when time is up is in front of the block */
	u16 *start = o;
	waits = only_waits();
	if ((u32)o & 2) E(NOP);
	E(0xD001); E(0xD202); E(0x422B); E(0xE100 | L68_TIME); *(u32 *)o = pc; o += 2; *(u32 *)o = (u32)m68_leave; o += 2;
	u16 *code = o;
	E(0x4D15); E(BF | (-11 & 255));
	npool = nstubs = bad = 0; memset(holds, -1, sizeof holds); memset(used, 0, sizeof used); now = 0; fact = -1;
	body(); put_stubs(); put_pool();
	if ((u32)o & 2) E(NOP);
	if (bad) { o = start; if (nops > 1) { most = nops / 2; goto again; } return NULL; }
	for (int i = 0; i < nops; i++) mark(at_pc[i], ops[i].len);
#ifdef ALIGN
	extern void jit_slots(const char *, const u16 *, const u16 *); jit_slots("68000", (u16 *)start, (u16 *)o);
#endif
	icache_sync_range((uintptr_t)start, (o - start) * 2);
	Block *k = j->blocks + j->nblocks; k->pc = pc; k->code = code;
	int s = pc >> 1 & ((1 << H68) - 1); k->next = j->look[s]; j->look[s] = j->nblocks++;
	STATS.blocks++; STATS.guest += nops; STATS.host += o - code;
	return k;
}
void m68k_flush(c68k_struc *c) {
	struct Jit *k = JIT(c); if (!k->base) return;
	k->flush_wanted = 0; k->nblocks = 0; k->o = k->base; m68k_stats[k - jits].flushes++;
	memset(k->look, 0xFF, sizeof k->look); memset(k->has, 0, sizeof k->has);
	for (int i = 0; i < 1 << H68; i++) k->hash[i].pc = 1;
}
#ifdef __linux__                                 /* for the test */
u16 *m68k_cache(c68k_struc *c) { return JIT(c)->base; }
void jits_reset(void) { jits[0].native = jits[1].native = 0; }
#endif
/* the marks belong to both processors: they go when neither has code left */
static void flush_all(void) {
	m68k_flush(&cpu_main); m68k_flush(&cpu_sub); memset(m68k_code, 0, MEMORY / 16); memset(m68k_pages, 0, sizeof m68k_pages);
	for (int i = 0; i < 256; i++) { cpu_main.map[i].wr = (u8 *)((u32)cpu_main.map[i].wr & ~1); cpu_sub.map[i].wr = (u8 *)((u32)cpu_sub.map[i].wr & ~1); }
}
/* With the marks of old programs left behind, each write to what has long been something else would throw everything away again */
static void flush_now(c68k_struc *c) {
	struct Jit *other = jits + (JIT(c) == jits); if (!other->native && (other->flush_wanted || !other->nblocks)) flush_all(); else m68k_flush(c);
}
/* lets the code stop at its next jump. Returns whether it is running */
int m68k_stop(c68k_struc *c) {
	if (!JIT(c)->native) return 0;
	c->CycleIO -= L68_BIAS; c->CycleSup += L68_BIAS; return 1;
}
static void flush_soon(void) { for (int i = 0; i < 2; i++) { c68k_struc *c = i ? &cpu_sub : &cpu_main; jits[i].flush_wanted = 1; if (c->Status & C68K_RUNNING) m68k_stop(c); } }
void m68k_code_written(u32 at) {
	flush_soon(); int free = 0;
	for (int i = 0; i < 32; i++) { if (soft_n[i] && soft[i] == at >> 4) {
		u32 ago = m68k_time - soft_at[i]; soft_at[i] = m68k_time;       /* a program that is loaded over an old one, byte by byte, counts once */
		if (ago > 262 * 120) soft_n[i] = 1; else if (ago > 1 && soft_n[i] < 255) soft_n[i]++;
		return; } if (soft_n[i] < soft_n[free]) free = i; }
	soft[free] = at >> 4; soft_n[free] = 1; soft_at[free] = m68k_time;
}
void m68k_touch(void *host, u32 n) {
	u32 at = (u8 *)host - md_memory; if (at >= MEMORY) return;
	for (u32 e = at + n > MEMORY ? MEMORY : at + n; at < e; at += 16) if (m68k_code[at >> 4]) { flush_soon(); return; }
}
void m68k_moved(c68k_struc *c, int page) { if (JIT(c)->has[page]) { JIT(c)->flush_wanted = 1; if (c->Status & C68K_RUNNING) m68k_stop(c); } }
int m68k_moving;

/* ---- memory for the code, called by m68kjit_asm.S */
#define RD(a) c->map[(a) >> 16 & 255].rd
#define WR(a) (u8 *)((u32)c->map[(a) >> 16 & 255].wr & ~1)
s32 m68_c_rb(u32 a, c68k_struc *c) { u8 *p = RD(a); return p ? (s8)p[(a & 0xFFFF) ^ 1] : (s8)c->Read_Byte(a & 0xFFFFFF); }
s32 m68_c_rw(u32 a, c68k_struc *c) { u8 *p = RD(a); return p ? *(s16 *)(p + (a & 0xFFFE)) : (s16)c->Read_Word(a & 0xFFFFFE); }
u32 m68_c_rl(u32 a, c68k_struc *c) { u32 h = m68_c_rw(a, c); return h << 16 | (u16)m68_c_rw(a + 2, c); }
void m68_c_wb(u32 a, u32 v, c68k_struc *c) {
	u8 *p = WR(a); if (!p) { c->Write_Byte(a & 0xFFFFFF, v & 255); return; }
	if (!(v & 255) && (a >> 18 & 63) == 0x21) return; p += (a & 0xFFFF) ^ 1; if (*p == (u8)v) return; *p = v; m68k_check(p);
}
struct M68kStream m68k_stream; unsigned m68k_port = ~0u; int (*m68k_port_to)(unsigned v);
void m68_c_ww(u32 a, u32 v, c68k_struc *c) {
	if ((a & 0xFFFFFF) == m68k_port && m68k_port_to(v & 0xFFFF)) return;
	u8 *p = WR(a); if (!p) { c->Write_Word(a & 0xFFFFFE, v & 0xFFFF); return; }
	p += a & 0xFFFE; if (*(u16 *)p == (u16)v) return; *(u16 *)p = v; m68k_check(p);
}
void m68_c_wl(u32 a, u32 v, c68k_struc *c) { m68_c_ww(a, v >> 16, c); m68_c_ww(a + 2, v, c); }

/* ---- */
static Block *block_at(u32 pc) {
	int s = pc >> 1 & ((1 << H68) - 1), n = j->look[s];
	while (n != 0xFFFF && j->blocks[n].pc != pc) n = j->blocks[n].next;
	Block *k;
	if (n != 0xFFFF) k = j->blocks + n; else { o = j->o; k = translate(pc); j->o = o; }
	if (k) { j->hash[s].pc = pc; j->hash[s].code = k->code; }
	return k;
}
static int start(struct Jit *k) {
	k->blocks = malloc(k->most * sizeof *k->blocks);
#ifdef __linux__
	k->base = mmap(NULL, k->size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#else
	k->base = memalign(32, k->size);
#endif
	if (!k->blocks || !k->base) { free(k->blocks); k->blocks = NULL; k->base = NULL; return -1; }
	k->limit = k->base + k->size / 2; return 0;
}
int m68k_run(c68k_struc *c, int cycles) {
	struct Jit *me = JIT(c); int left = cycles; u32 *link = NULL;
	if (cycles <= 0) return 0;
	if (!me->blocks) { if (start(me)) return m68k_interpret(c, cycles); m68k_flush(c); }
	if (c->Status & (C68K_HALTED | C68K_WAITING)) { if (!(c->IRQLine == 7 || c->IRQLine > (s32)c->flag_I)) return cycles; c->Status = 0; }
	c->Status |= C68K_RUNNING;
	if (me->flush_wanted) flush_now(c);
	u32 pc = (u32)(c->PC - c->BasePC) & 0xFFFFFF; struct M68kJitStats *st = m68k_stats + (me - jits);
	while (left > 0) {
		Block *k = NULL; int flushes = st->flushes;
		if (c->IRQLine != 7 && c->IRQLine <= (s32)c->flag_I && c->map[pc >> 16].rd && !(pc & 1)) { j = me; cpu = c; k = block_at(pc); }
		if (!k) {
		one: j = me; cpu = c;
			if (!(pc & 1) && word(pc) == 0x4E73 && c->flag_S && !(c->IRQLine > (s32)c->flag_I)) {      /* rte: the way out of every interrupt */
				c->before = cycles - left; u32 sr = m68k_read16(c, c->A[7]), to = m68k_read16(c, c->A[7] + 2) << 16; to |= m68k_read16(c, c->A[7] + 4); c->A[7] += 6; c->before = 0;
				c->flag_C = sr << 8; c->flag_V = sr << 6; c->flag_notZ = ~sr & 4; c->flag_N = sr << 4; c->flag_X = sr << 4; c->flag_I = sr >> 8 & 7; c->flag_S = sr & 0x2000;
				if (!c->flag_S) { u32 t = c->A[7]; c->A[7] = c->USP; c->USP = t; }
				left -= 20; pc = to & 0xFFFFFF; link = NULL; continue;
			}
			if (c->hle && !(pc & 1) && !(c->IRQLine > (s32)c->flag_I)) {      /* a call of the firmware, without the long way */
				u32 op = word(pc); m68k_set_pc(c, pc + 2); c->before = cycles - left; int done = op >> 12 == 10 && c->hle(pc, op); c->before = 0;
				if (done) { left -= HLE_CYCLES(op); st->interpreted++; pc = (u32)(c->PC - c->BasePC) & 0xFFFFFF; link = NULL; if (me->flush_wanted) flush_now(c); continue; }
			}
			m68k_set_pc(c, pc); c->before = cycles - left; left -= m68k_interpret(c, 1); st->interpreted++; c->before = 0;
			pc = (u32)(c->PC - c->BasePC) & 0xFFFFFF; link = NULL;
			if (c->Status & (C68K_HALTED | C68K_WAITING)) { left = 0; break; }
			c->Status |= C68K_RUNNING;
			if (me->flush_wanted) flush_now(c);
			continue;
		}
		if (link && flushes == st->flushes) *link = (u32)k->code;
		link = NULL;
		int same = st->flushes; st->enters++; c->CycleToDo = cycles; c->CycleSup = 0; c->CycleIO = left; me->native = 1;
		left = m68_enter(left, k->code, c, me->hash) + c->CycleSup; c->CycleSup = 0; me->native = 0;
		pc = m68_pc & 0xFFFFFF; int why = m68_why; st->why[why]++;
		if (me->flush_wanted) flush_now(c); else if (why == L68_LINK && same == st->flushes) link = m68_record;      /* the other processor may have run in between, and with it all code gone */
		if (why == L68_INTERP) goto one;
	}
	m68k_set_pc(c, pc); c->Status &= ~C68K_RUNNING;
	return cycles - left;
}
#endif
/* for the profile: 1 or 2 in the programs made for the first or second processor */
int m68k_is_code(u32 pc) { for (int i = 0; i < 2; i++) if (jits[i].base && pc - (u32)jits[i].base < jits[i].size) return i + 1; return 0; }
#endif
