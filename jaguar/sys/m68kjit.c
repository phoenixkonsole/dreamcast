/* Translates the programs of the 68000 into code of the SH-4. After saturn/sys/m68kjit.c, with the memory of the Jaguar.
 *
 * A block starts where a jump goes to and follows the program over calls and jumps to known places. Flags are only
 * worked out where somebody reads them. The rare instructions are left to the interpreter C68k, which also takes the
 * interrupts; the counted cycles are the same as there. Registers are always up to date in its structure.
 * cpu_code tells which 256 bytes of the memory hold translated words, m68k_code marks each of them: when one is written,
 * everything is translated again. Words that keep changing are left to the interpreter.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later, like Yabause. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "../../engine/yabause/c68k/c68k.h"
#include "m68kjit.h"

extern u8 *jag_ram, *jag_rom; extern u32 jag_rom_size; extern u8 cpu_code[];
extern int cpu_waited, cpu_waits(u32 pc, s32 by);
u32 bus_r8(u32 a, int who); u32 bus_r16(u32 a, int who); void bus_w8(u32 a, u32 v, int who); void bus_w16(u32 a, u32 v, int who);
#define RAM_SIZE 0x200000
enum { FC = 1, FV = 2, FZ = 4, FN = 8, FX = 16, ALL = 31 };
enum { INTERP, MOVE, MOVEA, LEA, PEA, ALU, ALUA, TST, NOTX, EXT, SWAP, BIT, SHIFT, SCC, DBRA, BCC, BSR, JMP, JSR, RTS, NOPX, MOVEM, MUL, EXG, ADDX, SHIFTR, LINK, UNLK };
enum { ADD, SUB, CMP, AND, OR, EOR };
/* m: the mode, 7: a known address x, 10: known address and index, 11: the number x */
typedef struct { u8 m, r, xr, xl; s32 x; } Ea;
typedef struct { u8 kind, op, size, len, cyc, cc, rd, wr; Ea s, d; u32 to; s32 by; } Op;

static u32 soft[32]; static u8 soft_n[32];      /* words that change: address / 16, how often */
static int is_soft(u32 a) { for (int i = 0; i < 32; i++) if (soft_n[i] > 6 && soft[i] == a >> 4) return 1; return 0; }
/* code may stand in the memory and in the module */
static int known_place(u32 a) { return !(a & 1) && (a < RAM_SIZE - 256 || a - 0x800000 + 256 < jag_rom_size && a >= 0x800000); }
static u16 word(u32 a) { return a < RAM_SIZE ? *(u16 *)(jag_ram + (a & 0x1FFFFE)) : a - 0x800000 < jag_rom_size ? *(u16 *)(jag_rom + (a - 0x800000 & ~1u)) : 0x4AFC; }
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
		if ((op & 0xFFF0) == 0x4E50 && reg != 7) { f->kind = op & 8 ? UNLK : LINK; f->rd = f->wr = 0; f->d.r = reg + 8; f->cyc = op & 8 ? 12 : 16; if (!(op & 8)) { f->s.x = (s16)word(p); p += 2; } break; }
		if (op == 0x4E71) { f->kind = NOPX; f->cyc = 4; f->rd = f->wr = 0; break; }
		if (op == 0x4E75) { f->kind = RTS; f->cyc = 16; f->rd = f->wr = 0; break; }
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
		int n = r9 ? r9 : 8;
		if (mode & 4 || type == 2) {             /* how far is in a register, or through X: a function does it */
			f->kind = SHIFTR; f->op = type | (op >> 6 & 4) | (mode & 4 ? 8 : 0); f->s.r = r9; f->s.x = n; f->d.r = reg; f->rd = FX; f->wr = type == 3 ? ALL & ~FX : ALL;
			f->cyc = (sz == 2 ? 8 : 6) + (mode & 4 ? 0 : 2 * n); break;
		}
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
		if (mode == 0 && (g == 9 || g == 13) && sz) { f->kind = ADDX; f->s.r = reg; f->d.r = r9; f->rd = FX | FZ; f->wr = ALL; f->cyc = sz == 2 ? 8 : 4; break; }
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
#include <malloc.h>
#ifdef DREAMCAST
#include <kos.h>
#else
#include <sys/mman.h>
#define icache_sync_range(a, n) __builtin___clear_cache((char *)(a), (char *)(a) + (n))
#endif
#define CODE_SIZE (320 << 10)
#define BLOCKS 5000
#define MOST 28
u8 cpu_code[RAM_SIZE >> 8] __attribute__((aligned(4))), m68k_code[RAM_SIZE / 16];
struct { u32 pc; void *code; } m68_hash[1 << H68] __attribute__((aligned(32)));
struct M68kJitStats m68k_stats;
int m68k_exact;
int m68_enter(int cycles, void *code, c68k_struc *cpu, u8 *ram);
extern u8 m68_leave[], m68_link[], m68_jump[], m68_rb[], m68_rw[], m68_rl[], m68_fl[], m68_wb[], m68_ww[], m68_wl[], m68_fn[];
u32 m68_pc, m68_why, *m68_record; int m68k_state; static int lost, stopped, now_left;      /* state 1: in our code, 2: in the interpreter */
_Static_assert(offsetof(c68k_struc, CycleIO) == 116, "see m68kjit_asm.S");     /* what the code tells when it is left */

typedef struct { u32 pc; u16 *code; u16 next; } Block;
static Block *blocks; static int nblocks;
static u16 look[1 << H68];
static u16 *base, *limit, *o;
static int flush_wanted, bad;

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
typedef struct { u8 kind, reg, size; u16 *from, *from2, *back; u32 to; int cycles; s32 by; } Stub;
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
	a &= 0xFFFFFF; const u32 host = a < RAM_SIZE - 4 ? (u32)jag_ram + a : a - 0x800000 < jag_rom_size - 4 && jag_rom_size > 4 && a >= 0x800000 ? (u32)jag_rom + a - 0x800000 : 0;
	if (host && !(size && a & 1)) {
		if (size == 2 && !(a & 2)) { literal(host, 0); E(0x6002 | t << 8); E(0x6009 | t << 8 | t << 4); return; }
		literal(size ? host : host ^ 1, 0);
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
static void put_link(u32 target) {
	u16 *at = o; u32 rec = ((u32)(o + 3) + 3) & ~3;
	E(0xD100 | (rec - (((u32)at + 4) & ~3)) >> 2); E(0x410B); E(NOP);
	if ((u32)o & 2) E(NOP);
	*(u32 *)o = (u32)m68_link; ((u32 *)o)[1] = target; o += 4;
}
static void leave(u32 pc, int why) { literal(pc, 0); MOVI(why, 1); literal((u32)m68_leave, 2); E(0x422B); E(NOP); }
static void leave_to(u32 target, int cycles, s32 by) {
	add_num(-cycles, 13, 1);
	if (by < 0 && by >= -24 && cpu_waits(target, by)) leave(target, L68_WAIT); else put_link(target);
}
static void put_stubs(void) {
	for (int i = 0; i < nstubs; i++) {
		Stub *s = stubs + i;
		patch(s->from, o);
		switch (s->kind) {
		case S_READ: if (s->from2) patch(s->from2, o); slow_read(s->size, s->reg); BRA(s->back); MOV(0, s->reg); break;
		case S_EXIT: leave_to(s->to, s->cycles, s->by); break;
		}
	}
	nstubs = 0;
}

/* ---- the instructions */
void m68k_interrupt(void) { if (m68k_state == 1) { lost += C68K.CycleIO; C68K.CycleIO = 0; } }   /* our code stops at the next block */
void m68k_stop(void) { m68k_interrupt(); stopped = 1; }                 /* and the slice is over */
int m68k_left(void) { return m68k_state == 1 ? C68K.CycleIO + lost : m68k_state ? now_left : 0; }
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
/* adds or subtracts with X; Z only goes away */
static void addx(Op *f, int L) {
	const int size = f->size, sub = f->op == SUB; int s = get(f->s.r), h = get(f->d.r);
	if (size == 2) {
		LDF(X_, 0); E(0x4019); E(0x4001);           /* T = X */
		MOV(h, 3); NM(sub ? 0x300A : 0x300E, 3, s); E(0x0029); E(0x4018);
		if (L & FC) STF(0, C_); if (L & FX) STF(0, X_);
		if (L & FV) { MOV(s, 0); XORR(sub ? h : 3, 0); MOV(h, 2); XORR(3, 2); ANDR(2, 0); shift_left(0, -24, 2); STF(0, V_); }
	} else {
		EXTU(1, s, 1); EXTU(1, h, 3); LDF(X_, 0); E(0x4019); E(0xC901);
		if (sub) { SUBR(1, 3); SUBR(0, 3); } else { ADDR(1, 3); ADDR(0, 3); }
		if (L & (FC | FX)) { MOV(3, 0); E(0x4019); if (L & FC) STF(0, C_); if (L & FX) STF(0, X_); }
		if (L & FV) { MOV(1, 0); XORR(sub ? h : 3, 0); MOV(h, 2); XORR(3, 2); ANDR(2, 0); E(0x4019); STF(0, V_); }
		EXTS(1, 3, 3);
	}
	if (L & FZ) { LDF(Z_, 0); ORR(3, 0); STF(0, Z_); }
	if (L & FN) { MOV(3, 0); shift_left(0, size == 2 ? -24 : -8, 2); STF(0, N_); }
	put_low(f->d.r, 3, size); fact = -1;
}
u32 m68_c_shift(u32 v, u32 how) {                /* how: the count, size << 8, kind << 16 */
	u32 n = how & 63; const int bits = 8 << (how >> 8 & 3), left = how >> 18 & 1, type = how >> 16 & 3; const u32 all = bits == 32 ? ~0u : (1u << bits) - 1;
	v &= all; u32 r = v, c = 0; const s32 sx = (s32)(v << (32 - bits)) >> (32 - bits);
	C68K.flag_V = 0;
	if (type == 2) {
		u32 x = C68K.flag_X >> 8 & 1;
		for (n %= bits + 1; n; n--) if (left) { u32 t = r >> (bits - 1); r = (r << 1 | x) & all; x = t; } else { u32 t = r & 1; r = r >> 1 | x << (bits - 1); x = t; }
		C68K.flag_X = c = x << 8;
	} else if (n) {
		if (type == 3) { n &= bits - 1; if (n) r = (left ? v << n | v >> (bits - n) : v >> n | v << (bits - n)) & all; c = left ? r & 1 : r >> (bits - 1); }
		else if (left) {
			c = n <= bits ? v >> (bits - n) & 1 : 0; r = n < 32 ? v << n & all : 0;
			if (!type) { if (n < bits) { s32 t = sx >> (bits - 1 - n); C68K.flag_V = t && t != -1 ? 128 : 0; } else C68K.flag_V = v ? 128 : 0; }
		} else if (type) { c = n <= bits ? v >> (n - 1) & 1 : 0; r = n < 32 ? v >> n : 0; }
		else { c = sx >> (n > 32 ? 31 : n - 1) & 1; r = (sx >> (n > 31 ? 31 : n)) & all; }
		c <<= 8; if (type != 3) C68K.flag_X = c;
	}
	C68K.flag_C = c; C68K.flag_notZ = r; C68K.flag_N = r >> (bits - 8);
	return r;
}
static void shift_reg(Op *f) {
	const int size = f->size; const u32 how = size << 8 | (f->op & 7) << 16;
	if (f->op & 8) {
		int n = get(f->s.r); MOVI(63, 1); ANDR(n, 1); SUBR(1, 13); SUBR(1, 13);          /* two cycles each */
		literal(how, 2); ORR(2, 1);
	} else literal(how | f->s.x, 1);
	MOV(get(f->d.r), 0); literal((u32)m68_fn, 2); literal((u32)m68_c_shift, 3); JSRR(2); E(NOP);
	MOV(0, 3); put_low(f->d.r, 3, size); fact = -1;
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
		case ADDX: addx(f, L); break;
		case SHIFTR: shift_reg(f); break;
		case LINK: { int sp = get(15); h = get(f->d.r); ADDI(-4, sp); MOV(h, 1); STG(sp, 15); MOV(sp, h); STG(h, f->d.r); MOV(sp, 0); add_num(f->s.x, sp, 2); STG(sp, 15); store(2); break; }
		case UNLK: h = get(f->d.r); v = def(15); MOV(h, 0); MOV(h, v); ADDI(4, v); STG(v, 15); load(2, 1); MOV(1, h); STG(h, f->d.r); break;
		case MUL:
			v = value(&f->s, 1, 1); h = get(f->d.r);
			E((f->op ? 0x200F : 0x200E) | v << 8 | h << 4); E(0x031A);
			no_cv(L); result_flags(3, 2, S); put_low(f->d.r, 3, 2); break;
		case EXG: h = get(f->s.r); v = get(f->d.r); if (h == v) break; MOV(h, 0); MOV(v, h); MOV(0, v); STG(h, f->s.r); STG(v, f->d.r); break;
		case NOPX: break;
		case MOVEM: movem(f); break;
		case SCC:
			if (f->cc < 2) MOVI(f->cc - 1, 3);
			else { t = condition(f->cc); E(0x0329); if (!t) { MOV(3, 0); E(0xCA01); MOV(0, 3); } NM(0x600B, 3, 3); }       /* 0 or -1 */
			ADDR(3, 13); ADDR(3, 13);              /* two cycles more */
			put_low(f->d.r, 3, 0); fact = -1; break;
		case BCC:
			if (f->cc == 0) {
				if (i + 1 < nops) break;          /* goes on there */
				leave_to(f->to, cyc, f->by); return 1;
			}
			t = condition(f->cc);
			{ Stub *s = stubs + nstubs++; s->kind = S_EXIT; s->from = o; s->to = f->to; s->cycles = cyc - f->cyc + 10; s->by = f->by; E(t ? BT : BF); }
			break;
		case DBRA: {
			h = get(f->d.r); EXTU(1, h, 1); MOV(1, 3); ADDI(-1, 3); TSTR(1, 1); put_low(f->d.r, 3, 1);
			Stub *s = stubs + nstubs++; s->kind = S_EXIT; s->from = o; s->to = f->to; s->cycles = cyc - 4; s->by = 0; E(BF);
			break; }
		case BSR: push(next); if (i + 1 < nops) break; leave_to(f->to, cyc, 0); return 1;
		case JSR: case JMP:
			if (f->s.m == 7) {
				if (f->kind == JSR) push(next);
				if (i + 1 < nops) break;
				leave_to(f->to, cyc, f->by); return 1;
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
	for (int n = 0; n < 8 && known_place(pc); n++) {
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
static void mark(u32 pc, int len) { if (pc < RAM_SIZE) for (u32 a = pc; a < pc + len; a += 2) m68k_code[a >> 4] |= 1 << (a >> 1 & 7), cpu_code[a >> 8] |= 1; }

static Block *translate(u32 pc) {
	int most = MOST;
again:
	if (nblocks >= BLOCKS || limit - o < 4096) { m68k_flush(); }
	u32 p = pc; nops = 0;
	int out = ALL, closed = 0;
	while (nops < most) {
		Op *f = ops + nops; decode(p, f); at_pc[nops++] = p; p += f->len;
		if (f->kind == INTERP || f->kind == RTS) { closed = 1; break; }
		u32 to = 0;
		if (f->kind == BCC && !f->cc || f->kind == BSR) to = f->to;
		else if (f->kind == JMP || f->kind == JSR) { if (f->s.m != 7) { closed = 1; break; } to = f->to; }
		else { if (f->kind == DBRA && f->to < p && f->to >= pc) { out = live_at(p, 1); break; } continue; }
		int known = !known_place(to) || (f->kind != BSR && f->kind != JSR && f->by < 0) || nops == most;
		for (int i = 0; i < nops; i++) if (at_pc[i] == to) known = 1;
		if (known) { out = known_place(to) ? live_at(to, 1) : ALL; closed = 1; break; }
		p = to;
	}
	if (nops == most && !closed) out = live_at(p, 1);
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
	if ((u32)o & 2) E(NOP);
	E(0xD001); E(0xD202); E(0x422B); E(0xE100 | L68_TIME); *(u32 *)o = pc; o += 2; *(u32 *)o = (u32)m68_leave; o += 2;
	u16 *code = o;
	E(0x4D15); E(BF | (-11 & 255));
	npool = nstubs = bad = 0; memset(holds, -1, sizeof holds); memset(used, 0, sizeof used); now = 0; fact = -1;
	body(); put_stubs(); put_pool();
	if ((u32)o & 2) E(NOP);
	if (bad) { o = start; if (nops > 1) { most = nops / 2; goto again; } return NULL; }
	for (int i = 0; i < nops; i++) mark(at_pc[i], ops[i].len);
	icache_sync_range((uintptr_t)start, (o - start) * 2);
	Block *k = blocks + nblocks; k->pc = pc; k->code = code;
	int s = pc >> 1 & ((1 << H68) - 1); k->next = look[s]; look[s] = nblocks++;
	m68k_stats.blocks++; m68k_stats.guest += nops; m68k_stats.host += o - code;
	return k;
}
void m68k_flush(void) {
	flush_wanted = 0; nblocks = 0; o = base; m68k_stats.flushes++;
	memset(look, 0xFF, sizeof look);
	for (int i = 0; i < RAM_SIZE >> 8; i++) if (cpu_code[i] & 1) { cpu_code[i] &= ~1; memset(m68k_code + i * 16, 0, 16); }
	for (int i = 0; i < 1 << H68; i++) m68_hash[i].pc = 1;
}
void m68k_reset(void) { memset(soft_n, 0, sizeof soft_n); flush_wanted = 1; }        /* another program */
static void code_written(u32 a) {
	flush_wanted = 1;
	if (!m68k_state) return;
	m68k_interrupt(); int free = 0;
	for (int i = 0; i < 32; i++) { if (soft_n[i] && soft[i] == a >> 4) { if (soft_n[i] < 255) soft_n[i]++; return; } if (soft_n[i] < soft_n[free]) free = i; }
	soft[free] = a >> 4; soft_n[free] = 1;
}
/* somebody has written n bytes at a */
void risc_far_changed(u32 a, u32 e); void op_list_changed(void);
typedef u32 __attribute__((may_alias)) a32_;
void cpu_code_changed(u32 a, u32 n) {
	if (!n || a >= RAM_SIZE) return;
	u32 e = a + n - 1; if (e >= RAM_SIZE) e = RAM_SIZE - 1;
	for (u32 p = a >> 8; p <= e >> 8; p++) {
		if (!cpu_code[p]) { while (p < e >> 8 && !(p + 1 & 3) && e >> 8 > p + 4 && !*(const a32_ *)(cpu_code + p + 1)) p += 4; continue; }
		u32 w = p << 8 < a ? a & ~1u : p << 8, z = (p << 8) + 255 > e ? e : (p << 8) + 255;
		if (cpu_code[p] & 4) op_list_changed();
		if (cpu_code[p] & 2) risc_far_changed(w, z);          /* the GPU has code there */
		for (; w <= z; w += 2) if (m68k_code[w >> 4] >> (w >> 1 & 7) & 1) { code_written(w); return; }
	}
}

/* ---- memory for the code, called by m68kjit_asm.S. The cycles left are in C68K.CycleIO meanwhile. */
#define RAM(a) (!((a) & 0xFFE00000))
s32 m68_c_rb(u32 a) { return RAM(a) ? (s8)jag_ram[a ^ 1] : (s8)bus_r8(a, 0); }
s32 m68_c_rw(u32 a) { return RAM(a) ? *(s16 *)(jag_ram + (a & 0x1FFFFE)) : (s16)bus_r16(a, 0); }
u32 m68_c_rl(u32 a) { u32 h = m68_c_rw(a); return h << 16 | (u16)m68_c_rw(a + 2); }
void m68_c_wb(u32 a, u32 v) {
	if (!RAM(a)) { bus_w8(a, v & 255, 0); return; }
	u8 *p = jag_ram + (a ^ 1);
	if (*p != (u8)v) { *p = v; cpu_code_changed(a, 1); }
}
void m68_c_ww(u32 a, u32 v) {
	if (!RAM(a)) { bus_w16(a, v & 0xFFFF, 0); return; }
	a &= ~1u; u16 *p = (u16 *)(jag_ram + a);
	if (*p != (u16)v) { *p = v; cpu_code_changed(a, 2); }
}
void m68_c_wl(u32 a, u32 v) { m68_c_ww(a, v >> 16); m68_c_ww(a + 2, v); }

/* ---- */
static Block *block_at(u32 pc) {
	int s = pc >> 1 & ((1 << H68) - 1), n = look[s];
	while (n != 0xFFFF && blocks[n].pc != pc) n = blocks[n].next;
	Block *k = n != 0xFFFF ? blocks + n : translate(pc);
	if (k) { s = pc >> 1 & ((1 << H68) - 1); m68_hash[s].pc = pc; m68_hash[s].code = k->code; }
	return k;
}
#ifdef OPS                       /* which instructions are left to the interpreter */
#include <stdio.h>
u32 ops_seen[65536];
static __attribute__((destructor)) void tell(void) { for (int k = 0; k < 12; k++) { int m = 0; for (int i = 0; i < 65536; i++) if (ops_seen[i] > ops_seen[m]) m = i; if (ops_seen[m]) printf("  %04X %u\n", m, (unsigned)ops_seen[m]); ops_seen[m] = 0; } }
#endif
/* programs that let the GPU do everything leave the 68000 in empty memory: an instruction of the lines A and F whose exception returns to it at once */
static int leads_nowhere(u32 pc) {
	const u32 line = word(pc) >> 12; if (line != 10 && line != 15) return 0;
	const u32 to = dword(line == 10 ? 0x28 : 0x2C) & 0xFFFFFF; return known_place(to) && word(to) == 0x4E73;
}
int m68k_run(int cycles) {
	int left = cycles; u32 *link = NULL;
	if (!blocks) {
		blocks = malloc(BLOCKS * sizeof *blocks);
#ifdef DREAMCAST
		base = memalign(32, CODE_SIZE);
#else
		base = mmap(NULL, CODE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
		limit = base + CODE_SIZE / 2;
		m68k_flush();
	}
	if (flush_wanted) m68k_flush();
	u32 pc = (C68K.PC - C68K.BasePC) & 0xFFFFFF; stopped = lost = 0;
	while (left > 0 && !stopped) {
		Block *k = NULL;
		if (C68K.Status & (C68K_HALTED | C68K_WAITING) && !(C68K.IRQLine > (s32)C68K.flag_I)) { left = 0; break; }
		int flushes = m68k_stats.flushes;
		if (C68K.IRQLine != 7 && C68K.IRQLine <= (s32)C68K.flag_I && known_place(pc)) k = block_at(pc);
		if (!k) {
		one:
#ifdef OPS
			{ extern u32 ops_seen[65536]; ops_seen[word(pc)]++; }
#endif
			if (C68K.IRQLine <= (s32)C68K.flag_I && leads_nowhere(pc)) { cpu_waited = left; left = 0; break; }
			C68k_Set_PC(&C68K, pc); m68k_state = 2; now_left = left; { s32 n = C68k_Exec(&C68K, 1); left -= n > 0 ? n : 1; } m68k_state = 0; m68k_stats.interpreted++;
			pc = (C68K.PC - C68K.BasePC) & 0xFFFFFF; link = NULL;
			if (cpu_waited) { cpu_waited = left > 0 ? left : 1; left = 0; }
			if (flush_wanted) m68k_flush();
			continue;
		}
		if (link && flushes == m68k_stats.flushes) *link = (u32)k->code;
		link = NULL;
		m68k_state = 1; m68k_stats.enters++;
		left = m68_enter(left, k->code, &C68K, jag_ram) + lost; lost = 0; m68k_state = 0;
		pc = m68_pc & 0xFFFFFF; m68k_stats.why[m68_why]++;
		if (flush_wanted) m68k_flush(); else if (m68_why == L68_LINK) link = m68_record;
		if (m68_why == L68_WAIT) { if (left > 0) { cpu_waited = left; left = 0; } break; }
		if (m68_why == L68_INTERP) goto one;
	}
	C68k_Set_PC(&C68K, pc);
	return cycles - left;
}
#endif
