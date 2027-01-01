/* Translates the programs of the 68000 into code of the SH-4. It comes from the Saturn emulator (saturn/sys/m68kjit.c).
 *
 * A block starts where a jump goes to and follows the program over calls and jumps to known places. Flags are only
 * worked out where somebody reads them. The rare instructions are left to the interpreter C68k, which also takes the
 * interrupts; the counted cycles are the same as there. Registers are always up to date in its structure.
 * m68k_code marks each translated word of RAM: when one of them is written, everything is translated again. Words that
 * keep changing are left to the interpreter. Loops that only wait for something give the rest of their time away.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later, like Yabause. */
#include <stddef.h>
#include <string.h>
#include "c68k/c68k.h"
#include "neo.h"
#include "m68kjit.h"

static u8 *map[16];                             /* where each MB of the 68000 is, less its address */
enum { FC = 1, FV = 2, FZ = 4, FN = 8, FX = 16, ALL = 31 };
enum { INTERP, MOVE, MOVEA, LEA, PEA, ALU, ALUA, TST, NOTX, EXT, SWAP, BIT, SHIFT, SCC, DBRA, BCC, BSR, JMP, JSR, RTS, NOPX, MOVEM, MUL, EXG, LINK, UNLK };
enum { ADD, SUB, CMP, AND, OR, EOR };
/* m: the mode, 7: a known address x, 10: known address and index, 11: the number x */
typedef struct { u8 m, r, xr, xl; s32 x; } Ea;
typedef struct { u8 kind, op, size, len, cyc, cc, rd, wr; Ea s, d; u32 to; s32 by; } Op;

static u16 soft[32]; static u8 soft_n[32]; static int softs;      /* words that change: address / 16, how often; how many of them count */
static int is_soft(u32 a) { if (softs) for (int i = 0; i < 32; i++) if (soft_n[i] > 6 && soft[i] == a >> 4) return 1; return 0; }
static int valid(u32 a) { return a < 0x1FFF00 || (a >> 20 == 2 && neo.prog && a < 0x2FFF00) || a >> 16 == 0xC0; }
static u16 word(u32 a) { a &= 0xFFFFFE; u8 *p = map[a >> 20]; return p ? *(u16 *)(p + a) : 0x4AFC; }
static u32 dword(u32 a) { return word(a) << 16 | word(a + 2); }

static const u8 ea_cyc[2][12] = { { 0, 0, 4, 4, 6, 8, 10, 8, 12, 8, 10, 4 }, { 0, 0, 8, 8, 10, 12, 14, 12, 16, 12, 14, 8 } };
static const u8 cc_rd[16] = { 0, 0, FC | FZ, FC | FZ, FC, FC, FZ, FZ, FV, FV, FN, FN, FN | FV, FN | FV, FN | FV | FZ, FN | FV | FZ };
/* what modes an instruction takes, one bit each: 0..6, then absolute w, l, from PC, with index, number */
#define M_ALL 0xFFF
#define M_DATA (M_ALL & ~2)
#define M_ALTER 0x1FF
#define M_DALTER (M_ALTER & ~2)
#define M_JUMP 0x7E4
static int from_pc;                              /* an address has been worked out from that of the instruction */
static int cyc_i;                                /* row of the mode in ea_cyc */
static int ea(Ea *e, int mode, int reg, int size, u32 *p, int allowed) {
	int k = mode < 7 ? mode : 7 + reg;
	if (k > 11 || !(allowed >> k & 1) || (k == 1 && !size)) return 0;
	cyc_i = k; e->m = k; e->r = reg + 8 * (k > 0); e->x = 0;
	switch (k) {
	case 0: e->r = reg; break;
	case 5: e->x = (s16)word(*p); *p += 2; break;
	case 10: from_pc = 1;      /* fall through */
	case 6: {
		u16 w = word(*p); e->x = (s8)w; e->xr = w >> 12; e->xl = w >> 11 & 1;
		if (k == 10) e->x += *p;
		*p += 2; break; }
	case 7: e->x = (s16)word(*p); *p += 2; break;
	case 8: e->m = 7; e->x = dword(*p); *p += 4; break;
	case 9: from_pc = 1; e->m = 7; e->x = *p + (s16)word(*p); *p += 2; break;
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
		if (f->d.m == 7 && (f->d.x >> 20 & 15) == 12) FAIL;     /* a call of bios.c, changes registers */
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
		if ((op & 0xFFF8) == 0x4E50) { f->kind = LINK; f->cyc = 16; f->rd = f->wr = 0; f->d.r = reg + 8; f->s.x = (s16)word(p); p += 2; break; }
		if ((op & 0xFFF8) == 0x4E58) { f->kind = UNLK; f->cyc = 12; f->rd = f->wr = 0; f->d.r = reg + 8; break; }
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
		if (sz == 3 || mode & 4 || type == 2) FAIL;
		int n = r9 ? r9 : 8;
		if (n == 8 && !sz) FAIL;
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
		if (mode < 2 && !(g == 11 && mode == 0)) FAIL;
		f->s.m = 0; f->s.r = r9;
		if (!ea(&f->d, mode, reg, sz, &p, M_DALTER)) FAIL;
		f->cyc = !mode ? sz == 2 ? 8 : 4 : (sz == 2 ? 12 : 8) + EC(sz); break; }
	default: FAIL;
	}
	f->len = p - pc;
}

#ifndef DECODE_ONLY
#include <kos.h>
#include <stdlib.h>
#define CODE_SIZE (512 << 10)
#define BLOCKS 9000
#define MOST 28
u8 m68k_code[RAM_SIZE / 16]; u8 m68_page[RAM_SIZE / 256];     /* the second: writes to these 256 bytes have to be looked at */
u8 *m68_prog;
struct { u32 pc; void *code; } m68_hash[1 << H68] __attribute__((aligned(32)));
struct M68kJitStats m68k_stats;
int m68k_exact;
int m68_enter(int cycles, void *code, c68k_struc *cpu, u8 *ram);
extern u8 m68_leave[], m68_link[], m68_jump[], m68_rb[], m68_rw[], m68_rl[], m68_fl[], m68_wb[], m68_ww[], m68_wl[];
u32 m68_pc, m68_why, *m68_record; int m68_stop;    /* what the code tells when it is left */

typedef struct { u32 pc; u16 *code; u16 next; } Block;
static Block *blocks; static int nblocks;
static u16 look[1 << H68];
static u16 *base, *limit, *o;
static int flush_wanted, inside, biased, bad;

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

static struct { u16 *at; u32 val; } pool[160]; static int npool;
typedef struct { u8 kind, reg, size; u16 *from, *from2, *back; u32 to; int cycles; } Stub;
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
static void slow_read(int size, int t) {        /* also for addresses that are known not to be RAM */
	E(0x2F16); literal((u32)(size == 0 ? m68_rb : size == 1 ? m68_rw : m68_rl), 1); JSRR(1); E(NOP);
}
static void load(int size, int t) {
	Stub *s = stubs + nstubs++;
	if (nstubs > 90) { bad = 1; nstubs = 0; return; }
	s->kind = S_READ; s->reg = t; s->size = size;
	TSTR(11, 0); s->from = o; E(BF); s->from2 = NULL;
	if (size) { E(0xC801); s->from2 = o; E(BF); }
	if (!size) { E(0xCA01); E(0x000C | t << 8 | 12 << 4); }
	else { E(0x000D | t << 8 | 12 << 4); if (size == 2) { ADDI(2, 0); E(0x000D | 12 << 4); E(0x4028 | t << 8); EXTU(1, 0, 0); ORR(0, t); } }
	s->back = o;
}
static void load_at(int size, u32 a, int t) {   /* a known address */
	a &= 0xFFFFFF;
	if (a < 0x1FFFFC && !(size && a & 1)) {
		if (size == 2 && !(a & 2)) { literal((u32)neo.ram + a, 0); E(0x6002 | t << 8); E(0x6009 | t << 8 | t << 4); return; }
		literal((u32)neo.ram + (size ? a : a ^ 1), 0);
		if (!size) E(0x6000 | t << 8);
		else { E((size == 2 ? 0x6005 : 0x6001) | t << 8); if (size == 2) { E(0x6001); E(0x4028 | t << 8); EXTU(1, 0, 0); ORR(0, t); } }
		return;
	}
	literal(a, 0); slow_read(size, t); MOV(0, t);
}
static void store(int size) { literal((u32)(size == 0 ? m68_wb : size == 1 ? m68_ww : m68_wl), 2); JSRR(2); E(NOP); }   /* r1 */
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
static u32 *last_link;
static void put_link(u32 target) {
	u16 *at = o; u32 rec = ((u32)(o + 3) + 3) & ~3;
	E(0xD100 | (rec - (((u32)at + 4) & ~3)) >> 2); E(0x410B); E(NOP);
	if ((u32)o & 2) E(NOP);
	last_link = (u32 *)o; *(u32 *)o = (u32)m68_link; ((u32 *)o)[1] = target; o += 4;
}
static void leave(u32 pc, int why) { literal(pc, 0); MOVI(why, 1); literal((u32)m68_leave, 2); E(0x422B); E(NOP); }
static u32 start_pc; static int waits;            /* waits: the block does nothing but wait when it jumps to its start */
static void leave_to(u32 target, int cycles) {
	if (waits && target == start_pc) { literal(cycles, 1); SUBR(1, 13); E(0x4D15); E(BT | (-4 & 255)); } else     /* all rounds at once */
	 add_num(-cycles, 13, 1);
	if (target >> 20 == 2 && start_pc >> 20 != 2) { literal(target, 0); literal((u32)m68_jump, 1); E(0x412B); E(NOP); return; }     /* what is there can change */
	put_link(target);
}
static void put_stubs(void) {
	for (int i = 0; i < nstubs; i++) {
		Stub *s = stubs + i;
		patch(s->from, o);
		switch (s->kind) {
		case S_READ: if (s->from2) patch(s->from2, o); slow_read(s->size, s->reg); BRA(s->back); MOV(0, s->reg); break;
		case S_EXIT: leave_to(s->to, s->cycles); break;
		}
	}
	nstubs = 0;
}

/* ---- the instructions */
static Op ops[MOST + 1]; static u32 at_pc[MOST + 1]; static u8 live[MOST + 1], after[MOST + 1]; static int nops;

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
static void push(u32 pc) {
	int h = get(15); ADDI(-4, h); STG(h, 15); MOV(h, 0); literal(pc, 1); store(2);
}
/* Short jumps reach 127 words: in a long block what belongs at its end is put in between, in time for the next instruction */
static void put_early(const Op *next) {
	if (!nstubs && !npool) return;
	const u16 *first = nstubs ? stubs[0].from : o; int far = nstubs ? o - first : 0; if (npool && (o - pool[0].at) / 2 > far) far = (o - pool[0].at) / 2;
	if (far < (next->kind == MOVEM ? 20 : 70)) return;
	u16 *jump = o; E(NOP); E(NOP); put_stubs(); put_pool(); if (bad) return;
	*jump = 0xA000 | ((o - jump - 2) & 0xFFF);
}
static u32 body(void) {                         /* returns bits: the block is closed */
	int cyc = 0;
	for (int i = 0; i < nops; i++) {
		Op *f = ops + i; int h, v, L = live[i], S = L, t;
		u32 next = at_pc[i] + f->len;
		if (f->kind != BCC && f->kind != SCC) {
			fact = -1;
			if (i + 1 < nops && (ops[i + 1].kind == BCC || ops[i + 1].kind == SCC)) S = after[i + 1];    /* which gets N and Z from the register */
			if (f->kind == BIT && i + 1 < nops && ops[i + 1].cc >> 1 != 3) S = L;
		}
		if (i) put_early(f);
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
				if (address(&f->d, f->size)) literal(f->d.x, 0);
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
			else { if (address(&f->d, f->size)) literal(f->d.x, 0); t = find(); MOV(0, t); load(f->size, 1); v = 1; }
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
		case LINK:
			if (f->d.r == 15) { MOV(get(15), 1); ADDI(-4, 1); } else MOV(get(f->d.r), 1);
			h = get(15); ADDI(-4, h); MOV(h, 0); store(2); if (f->d.r != 15) { v = def(f->d.r); MOV(h, v); STG(v, f->d.r); }
			add_num(f->s.x, h, 2); STG(h, 15); break;
		case UNLK:
			v = get(f->d.r); MOV(v, 0); if (f->d.r != 15) { h = def(15); MOV(v, h); ADDI(4, h); STG(h, 15); }
			load(2, v); STG(v, f->d.r); break;
		case MOVEM: movem(f); break;
		case SCC:
			if (f->cc < 2) MOVI(f->cc - 1, 3);
			else { t = condition(f->cc); E(0x0329); if (!t) { MOV(3, 0); E(0xCA01); MOV(0, 3); } NM(0x600B, 3, 3); }       /* 0 or -1 */
			ADDR(3, 13); ADDR(3, 13);              /* two cycles more */
			put_low(f->d.r, 3, 0); fact = -1; break;
		case BCC:
			if (f->cc == 0) {
				if (i + 1 < nops) break;          /* goes on there */
				leave_to(f->to, cyc); return 1;
			}
			t = condition(f->cc);
			{ Stub *s = stubs + nstubs++; s->kind = S_EXIT; s->from = o; s->to = f->to; s->cycles = cyc - f->cyc + 10; E(t ? BT : BF); }
			break;
		case DBRA: {
			h = get(f->d.r); EXTU(1, h, 1); MOV(1, 3); ADDI(-1, 3); TSTR(1, 1); put_low(f->d.r, 3, 1);
			Stub *s = stubs + nstubs++; s->kind = S_EXIT; s->from = o; s->to = f->to; s->cycles = cyc - 4; E(BF);
			break; }
		case BSR: push(next); if (i + 1 < nops) break; leave_to(f->to, cyc); return 1;
		case JSR: case JMP:
			if (f->s.m == 7) {
				if (f->kind == JSR) push(next);
				if (i + 1 < nops) break;
				leave_to(f->to, cyc); return 1;
			}
			address(&f->s, 2);
			if (f->kind == JSR) { t = find(); MOV(0, t); push(next); MOV(t, 0); }
			goto jump;
		case RTS: h = get(15); MOV(h, 0); ADDI(4, h); STG(h, 15); load(2, 3); MOV(3, 0);
		jump: add_num(-cyc, 13, 1); literal((u32)m68_jump, 1); E(0x412B); E(NOP); return 1;
		}
	}
	leave_to(at_pc[nops], cyc);
	return 1;
}

/* Most of the time for translating goes here, and the same places are asked for again and again: the answers are kept, those that depend
 * on a ROM until everything is thrown away, all others only for one block */
static struct { u32 key; u16 turn; u8 flags; } lives[1024]; static u16 turn; static int changes;      /* changes: something else than ROM has been looked at */
static int look_live(u32 pc, int depth);
static int live_at(u32 pc, int depth) {
	if (m68k_exact) return ALL;
	u32 key = pc | depth, h = (pc >> 1 ^ pc >> 11 ^ depth << 9) & 1023;
	if (lives[h].key == key && (!lives[h].turn || lives[h].turn == turn)) { if (lives[h].turn) changes = 1; return lives[h].flags; }
	int before = changes; changes = 0; int l = look_live(pc, depth);
	lives[h].key = key; lives[h].turn = changes ? turn : 0; lives[h].flags = l; changes |= before; return l;
}
static int look_live(u32 pc, int depth) {
	int want = ALL, in = 0; Op f;
	for (int n = 0; n < 8 && valid(pc); n++) {
		if (neo.cd || pc >= RAM_AT - 16) changes = 1;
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
/* Does this block only look at something again and again? What it changes must not depend on the time before. */
static int only_waits(u32 pc) {
	u32 reads = 0, writes = 0; int back = 0;
	for (int i = 0; i < nops; i++) {
		Op *f = ops + i; const Ea *e[2] = { &f->s, &f->d }; u32 rd = 0;
		switch (f->kind) {
		case BCC: if (f->to == pc) back = 1; continue;
		case NOPX: continue;
		case MOVE: if (f->d.m && !(f->d.m == 7 && (f->d.x & 0xFFFFFF) == 0x300001)) return 0; if (!f->d.m && f->size < 2) rd |= 0; break;
		case BIT: if (f->op) return 0; rd |= f->d.m == 0 ? 1u << f->d.r : 0; break;
		case ALU: if (f->d.m && f->op != CMP) return 0; if (!f->d.m) rd |= 1u << f->d.r; break;
		case TST: case MOVEA: case LEA: break;
		case EXT: case SWAP: case SHIFT: rd |= 1u << f->d.r; break;
		default: return 0;
		}
		for (int k = 0; k < 2; k++) {
			if (k == 0 && (f->kind == EXT || f->kind == SWAP)) continue;
			int m = e[k]->m; if (m == 3 || m == 4) return 0;
			if (m == 2 || m == 5 || m == 6) rd |= 1u << e[k]->r; if (m == 6 || m == 10) rd |= 1u << e[k]->xr;
			if (k == 0 && m < 2) rd |= 1u << e[k]->r;
		}
		reads |= rd & ~writes;
		if ((f->kind == MOVE || f->kind == EXT || f->kind == SWAP || f->kind == SHIFT || (f->kind == ALU && f->op != CMP)) && !f->d.m) writes |= 1u << f->d.r;
		if (f->kind == MOVEA || f->kind == LEA) writes |= 1u << f->d.r;
	}
	return back && !(reads & writes);
}

static u32 bank_of(u32 pc) { return pc >> 20 == 2 ? neo.bank << 4 : 0; }      /* the bank belongs to the address */
/* Some programs write out a loop thousands of times and would be translated again for every picture: they get more memory, if there is some */
static u32 code_size = CODE_SIZE, full_at, told_us; static int full;      /* told_us: the time translating has taken in this picture */
void m68k_room(int big) {                          /* more of it or as much as in the beginning; what has been translated is thrown away soon after */
	const u32 size = big ? 6 * CODE_SIZE : CODE_SIZE; if (size == code_size) return;
	u16 *p = memalign(32, size); if (!p) return;
	free(base); base = p; code_size = size; limit = base + size / 2;
}
static void more_room(void) {
	if (neo.frame > full_at + 60) full = 0; full_at = neo.frame;
	if (++full < 3 || code_size > CODE_SIZE) return;
	full = 0; m68k_room(1);
}
static void mark(u32 pc, int len) {
	if (pc >= RAM_SIZE || (!neo.cd && pc < RAM_AT)) return;
	for (u32 a = pc; a < pc + len; a += 2) { m68k_code[a >> 4] |= 1 << (a >> 1 & 7); m68_page[a >> 8] = 1; }
}
/* Loops that are written out have the same instructions again and again. A block without jumps whose words have been translated before is copied,
 * only its own address and the one behind it are put in: that takes a tenth of the time */
typedef struct { u32 pc, bank; u32 *code, *link; u16 words, len; u8 out, ends, nops; } Same;      /* len: bytes of the 68000; ends: with a return */
static Same same[128][4]; static u8 same_at[128];
static inline Same *same_row(u32 pc) { return same[((word(pc) * 31 + word(pc + 2)) * 31 + word(pc + 4)) * 0x9E3779B1u >> 25]; }
static Block *add_block(u32 pc, u16 *code) {
	Block *k = blocks + nblocks; k->pc = pc | bank_of(pc); k->code = code;
	int s = pc >> 1 & ((1 << H68) - 1); k->next = look[s]; look[s] = nblocks++; m68k_stats.blocks++; return k;
}
static Block *copy_same(u32 pc) {
	Same *row = same_row(pc), *best = NULL;
	for (int i = 0; i < 4; i++) {
		Same *q = row + i; if (!q->words || q->bank != bank_of(pc) || (best && q->len <= best->len) || (q->pc ^ pc) >> 20 || (q->pc + q->len) >> 20 != (pc + q->len) >> 20 || !valid(pc + q->len)) continue;
		u32 k = 0; while (k < q->len && word(pc + k) == word(q->pc + k)) k += 2; if (k < q->len) continue;
		int s = 0; if (softs) for (k = 0; k < q->len + 24u; k += 8) s |= is_soft(pc + k); if (!s) best = q;
	}
	if (!best || (!best->ends && live_at(pc + best->len, 1) != best->out)) return NULL;
	if ((u32)o & 2) E(NOP);
	u32 *to = (u32 *)o; for (int i = 0; i < best->words; i++) to[i] = best->code[i]; o = (u16 *)(to + best->words);
	to[2] = pc; if (!best->ends) { u32 *l = to + (best->link - best->code); l[0] = (u32)m68_link; l[1] = pc + best->len; }
	mark(pc, best->len); icache_sync_range((uintptr_t)to, best->words * 4); m68k_stats.guest += best->nops; m68k_stats.host += best->words * 2; m68k_stats.copied++;
	return add_block(pc, (u16 *)(to + 4));
}
static void keep_same(u32 pc, u32 *code, u32 end, int out) {
	int ends = ops[nops - 1].kind == RTS;
	for (int i = 0; i < nops; i++) { int k = ops[i].kind; if (k == INTERP || k == BCC || k == BSR || k == DBRA || k == JMP || k == JSR || (k == RTS && i < nops - 1)) return; }
	Same *row = same_row(pc); int r = row - same[0]; r /= 4; Same *q = row + (same_at[r]++ & 3);
	q->pc = pc; q->bank = bank_of(pc); q->code = code; q->link = last_link; q->words = (u32 *)o - code; q->len = end - pc; q->out = out; q->ends = ends; q->nops = nops;
}
static Block *translate(u32 pc) {
	int most = MOST; if (!++turn) { memset(lives, 0xFF, sizeof lives); turn = 1; }
again:
	if (nblocks >= BLOCKS || limit - o < 4096) { more_room(); m68k_flush(); }
	{ Block *k = m68k_exact ? NULL : copy_same(pc); if (k) return k; }
	u32 p = pc; nops = from_pc = 0;
	int out = ALL, closed = 0; start_pc = pc;
	while (nops < most) {
		Op *f = ops + nops; decode(p, f); at_pc[nops++] = p; p += f->len;
		if (f->kind == INTERP || f->kind == RTS) { closed = 1; break; }
		u32 to = 0;
		if (f->kind == BCC && !f->cc || f->kind == BSR) to = f->to;
		else if (f->kind == JMP || f->kind == JSR) { if (f->s.m != 7) { closed = 1; break; } to = f->to; }
		else { if (f->kind == DBRA && f->to < p && f->to >= pc) { out = live_at(p, 1); break; } continue; }
		int known = !valid(to) || (to >> 20 == 2 && pc >> 20 != 2) || (f->kind != BSR && f->kind != JSR && f->by < -20) || nops == most;
		for (int i = 0; i < nops; i++) if (at_pc[i] == to) known = 1;
		if (known) { out = valid(to) ? live_at(to, 1) : ALL; closed = 1; break; }
		p = to;
	}
	if (nops == most && !closed) out = live_at(p, 1);
	at_pc[nops] = p; const int at_end = out, straight = !from_pc;
	for (int i = nops; i--; ) {
		Op *f = ops + i;
		if (f->kind == BCC && f->cc) out |= live_at(f->to, 1);
		if (f->kind == DBRA) out |= live_at(f->to, 1);
		after[i] = out; live[i] = out & (f->kind == BCC || f->kind == SCC ? ALL : f->wr);
		out = (out & ~f->wr) | f->rd;
	}
	/* the way out when time is up is in front of the block */
	u16 *start = o;
	if ((u32)o & 2) E(NOP);
	E(0xD001); E(0xD202); E(0x422B); E(0xE100 | L68_TIME); *(u32 *)o = pc; o += 2; *(u32 *)o = (u32)m68_leave; o += 2;
	u16 *code = o;
	E(0x4D15); E(BF | (-11 & 255));
	waits = only_waits(pc); m68k_stats.waits += waits; npool = nstubs = bad = 0; memset(holds, -1, sizeof holds); memset(used, 0, sizeof used); now = 0; fact = -1;
	body(); put_stubs(); put_pool();
	if ((u32)o & 2) E(NOP);
	if (bad) { o = start; if (nops > 1) { most = nops / 2; goto again; } return NULL; }
	for (int i = 0; i < nops; i++) mark(at_pc[i], ops[i].len);
#ifdef ALIGN
	extern void jit_slots(const char *, const u16 *, const u16 *); jit_slots("68000", (u16 *)start, (u16 *)o);
#endif
	icache_sync_range((uintptr_t)start, (o - start) * 2);
	if (straight && !m68k_exact) keep_same(pc, (u32 *)(code - 8), p, at_end);
	m68k_stats.guest += nops; m68k_stats.host += o - code;
	return add_block(pc, code);
}
static u16 banked[64]; static int nbanked;       /* places in m68_hash that are only good for this bank */
void m68k_map(void) {                            /* another part of the program is at 0x200000 */
	map[0] = map[1] = neo.ram; map[2] = neo.prog ? neo.prog + neo.bank - 0x200000 : neo.ram; map[12] = (u8 *)((u32)bios_rom - 0xC00000); m68_prog = map[2];
	while (nbanked) m68_hash[banked[--nbanked]].pc = 1;
	if (inside) m68_stop = 1;
}
void m68k_flush_soon(void) { flush_wanted = 1; if (inside) m68_stop = 1; }
void m68k_flush(void) {
	flush_wanted = 0; nblocks = 0; memset(same, 0, sizeof same); o = base; m68k_stats.flushes++;
	memset(lives, 0xFF, sizeof lives); turn = 1; memset(look, 0xFF, sizeof look); memset(m68k_code, 0, sizeof m68k_code); memset(m68_page, 0, sizeof m68_page);
	if (!neo.cd) memset(m68_page, 1, RAM_AT / 256);     /* a ROM: mem.c ignores it */
	m68k_map();
	for (int i = 0; i < 1 << H68; i++) m68_hash[i].pc = 1;
}
void m68k_code_written(u32 a) {
	flush_wanted = 1;
	if (!inside) return;
	m68_stop = 1; int free = 0;
	for (int i = 0; i < 32; i++) { if (soft_n[i] && soft[i] == a >> 4) { if (soft_n[i] < 255 && ++soft_n[i] == 7) softs++; return; } if (soft_n[i] < soft_n[free]) free = i; }
	if (soft_n[free] > 6) softs--; soft[free] = a >> 4; soft_n[free] = 1;
}

/* ---- memory for the code, called by m68kjit_asm.S; returns what has to be taken from the cycles to stop soon */
static int stop(void) { if (!m68_stop) return 0; m68_stop = 0; biased += L68_BIAS; return L68_BIAS; }
s32 m68_c_rb(u32 a) { return (s8)rd8(a); }
s32 m68_c_rw(u32 a) { return (s16)rd16(a); }
u32 m68_c_rl(u32 a) { return rd16(a) << 16 | rd16(a + 2); }
void vram_write(u32 v);
static inline void ww(u32 a, u32 v) { if ((a & 0xFFFFFF) == 0x3C0002) vram_write(v); else wr16(a, v); }
int m68_c_wb(u32 a, u32 v) { wr8(a, v); return stop(); }
int m68_c_ww(u32 a, u32 v) { ww(a, v); return stop(); }
int m68_c_wl(u32 a, u32 v) { ww(a, v >> 16); ww(a + 2, v); return stop(); }

/* ---- */
static Block *block_at(u32 pc) {
	int s = pc >> 1 & ((1 << H68) - 1), n = look[s];
	const u32 name = pc | bank_of(pc);
	while (n != 0xFFFF && blocks[n].pc != name) n = blocks[n].next;
	Block *k; if (n != 0xFFFF) k = blocks + n; else { u64 t = timer_us_gettime64(); k = translate(pc); told_us += timer_us_gettime64() - t; }
	if (k) { s = pc >> 1 & ((1 << H68) - 1); m68_hash[s].pc = pc; m68_hash[s].code = k->code; if (pc >> 20 == 2) { if (nbanked < 64) banked[nbanked++] = s; else m68_hash[s].pc = 1; } }
	return k;
}
int m68k_init(void) {                               /* 0: no memory */
	if (blocks) return 1; blocks = malloc(BLOCKS * sizeof *blocks); base = memalign(32, CODE_SIZE); limit = base + CODE_SIZE / 2;
	if (!blocks || !base) { free(blocks); free(base); blocks = NULL; return 0; }
	m68k_flush(); return 1;
}
/* Another scene brings hundreds of new blocks at once, most of them run a single time, and some programs write out a loop thousands of times.
 * Otherwise the picture and the sound would stand still: after the first blocks of a picture one is only translated when it comes again
 * and only for some milliseconds, or when it comes so often within the picture that the interpreter would take longer. What has been
 * translated before everything was thrown away is known to come again. When very many wait that come in every picture, one long picture
 * for all of them is better than many: as long as they wait the machine is too slow. */
#define AT_ONCE 16
#define MANY 120
#define TIME_LEFT 6000
static int wanted(u32 pc) {
	static u32 frame; static int done, waiting, all; static u16 seen[4096], again[8192], ever[8192]; static u16 round;
	const u32 name = pc | bank_of(pc); for (int n = look[pc >> 1 & ((1 << H68) - 1)]; n != 0xFFFF; n = blocks[n].next) if (blocks[n].pc == name) return 1;
	if (m68k_exact) return 1;
	if (frame != neo.frame) { frame = neo.frame; all = waiting > MANY || (all && done > MANY / 2); done = told_us = waiting = 0; round++; }
	u16 *e = ever + ((pc >> 1) & 8191), high = (pc >> 14) + 1; const u32 at = (pc >> 1 ^ pc >> 14) & 8191; const u16 mine = (pc >> 1) * 0x9E37 >> 3 | 1;
	const int known = *e == high || again[at] == mine;
	if (done < AT_ONCE || (known && (all || told_us < TIME_LEFT))) { done++; *e = high; return 1; }
	waiting += known; again[at] = mine; u16 *s = seen + (at & 4095), now_ = (u16)(mine << 5 ^ round << 5) & ~31;
	if ((*s & ~31) != now_) { *s = now_; return 0; }
	if ((*s & 31) < (told_us < TIME_LEFT ? 3 : 20)) { ++*s; return 0; }
	done++; *e = high; return 1;
}
u32 m68k_code_from(void) { return (u32)base; }
int m68k_run(int cycles) {
	int left = cycles; u32 *link = NULL;
	if (!blocks && !m68k_init()) return C68k_Exec(&C68K, cycles);
	if (C68K.Status) return C68k_Exec(&C68K, cycles);
	if (flush_wanted) m68k_flush();
	u32 pc = C68K.PC - C68K.BasePC;
	while (left > 0) {
		Block *k = NULL;
		int flushes = m68k_stats.flushes;
		if (C68K.IRQLine != 7 && C68K.IRQLine <= (s32)C68K.flag_I && valid(pc) && !(pc & 1)) {
			if (wanted(pc)) k = block_at(pc);
			else {                                 /* up to the next jump, or as far as a block would go */
				u32 was; int n = MOST; link = NULL;
				do {
					was = pc; C68k_Set_PC(&C68K, pc); inside = 1; left -= C68k_Exec(&C68K, 1); inside = 0; m68_stop = 0; m68k_stats.interpreted++; pc = C68K.PC - C68K.BasePC;
				} while (--n && !C68K.Status && !flush_wanted && pc > was && pc <= was + 10 && C68K.IRQLine <= (s32)C68K.flag_I);
				if (C68K.Status) { left = 0; break; }
				if (flush_wanted) m68k_flush();
				continue;
			}
		}
		if (!k) {
		one:
			C68k_Set_PC(&C68K, pc); inside = 1; left -= C68k_Exec(&C68K, 1); inside = 0; m68_stop = 0; m68k_stats.interpreted++;
#ifdef COUNT_OPS
			{ extern u16 op_count[]; op_count[word(pc) >> 3]++; }
#endif
			pc = C68K.PC - C68K.BasePC; link = NULL;
			if (C68K.Status) { left = 0; break; }
			if (flush_wanted) m68k_flush();
			continue;
		}
		if (link && flushes == m68k_stats.flushes) *link = (u32)k->code;
		link = NULL;
		inside = 1; m68k_stats.enters++;
		left = m68_enter(left, k->code, &C68K, neo.ram) + biased; biased = 0; inside = 0;
		pc = m68_pc; m68k_stats.why[m68_why]++;
		if (flush_wanted) m68k_flush(); else if (m68_why == L68_LINK) link = m68_record;
		if (m68_why == L68_INTERP) goto one;
	}
	C68k_Set_PC(&C68K, pc);
	return cycles - left;
}
#endif
