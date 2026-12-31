/* Waiting is what a PlayStation program does for a good part of every picture: for the vertical blank, for the drive, for a
 * list of the GPU. The recompiled loop costs the SH-4 as much as real work. This looks at the loop that the program is in and
 * jumps to the next event of the machine if only an event can end it.
 *
 * Copyright (C) 2026 Pascal Papara, GPL v2 or later. */
#include <stdint.h>
#include <string.h>
#include "libpcsxcore/psxcommon.h"
#include "libpcsxcore/r3000a.h"
#include "libpcsxcore/psxmem.h"
#include "libpcsxcore/psxhw.h"
#include "emu.h"

#define STEPS 110
#define WORDS 14
#define SEEN 24

/* taint: what comes from a register that runs by itself, the lines of the screen or the state of the GPU. A program may read it while
 * it waits for something else, VSync(-1) of the library of Sony does; but nothing must be decided by it. */
struct run { uint32_t r[32], taint, words_taint; uint32_t at[WORDS], value[WORDS]; int words, steps, loads, branches, compares; uint32_t load[SEEN], branch[SEEN][2]; int64_t compare[SEEN]; };

static uint32_t *place(uint32_t a) {
	a &= 0x1FFFFFFF;
	if (a < 0x800000) return (uint32_t *)(psxRegs.ptrs.psxM + (a & 0x1FFFFC));
	if (a - 0x1F800000 < 0x400) return (uint32_t *)(psxRegs.ptrs.psxH + (a & 0x3FC));
	return NULL;
}
/* registers that only an event changes: interrupts, DMA */
static int still(uint32_t a) { a &= 0x1FFFFFFC; return a == 0x1F801070 || a == 0x1F801074 || (a >= 0x1F801080 && a < 0x1F8010F8); }
static int runs(uint32_t a) { a &= 0x1FFFFFFC; return a == 0x1F801110 || a == 0x1F801814; }
static uint32_t lines, state; static int asked;
static uint32_t running(uint32_t a) {           /* the same during the whole look */
	if (!asked) { asked = 1; lines = psxHwRead32(&psxRegs, 0x1F801110); state = psxHwRead32(&psxRegs, 0x1F801814); }
	return (a & 0xFFFC) == 0x1110 ? lines : state;
}
static int tainted;
static int load(struct run *s, uint32_t a, uint32_t *v) {
	const uint32_t w = a & 0x1FFFFFFC;
	for (int i = 0; i < s->words; i++) if (s->at[i] == w) { *v = s->value[i] >> (a & 3) * 8; tainted = s->words_taint >> i & 1; return 1; }
	if (runs(a)) { *v = running(a) >> (a & 3) * 8; tainted = 1; if (s->loads < SEEN) s->load[s->loads++] = w; return 1; }
	const uint32_t *p = place(a);
	if (!p) { if (!still(a)) return 0; p = (uint32_t *)(psxRegs.ptrs.psxH + (a & 0xFFFC)); }
	if (s->loads < SEEN) s->load[s->loads++] = w;
	*v = *p >> (a & 3) * 8;
	return 1;
}
static int store(struct run *s, uint32_t a, uint32_t v, uint32_t mask) {
	const uint32_t w = a & 0x1FFFFFFC, sh = (a & 3) * 8; int i;
	for (i = 0; i < s->words; i++) if (s->at[i] == w) break;
	if (i == s->words) { const uint32_t *p = place(a); if (!p || i == WORDS) return 0; s->at[i] = w; s->value[i] = *p; s->words++; }
	s->value[i] = (s->value[i] & ~(mask << sh)) | (v & mask) << sh;
	if (mask == ~0u) s->words_taint &= ~(1u << i);
	s->words_taint |= tainted << i;
	return 1;
}

static int less(struct run *s, int64_t distance) { if (s->compares < SEEN) s->compare[s->compares++] = distance; else s->steps = STEPS; return distance < 0; }

/* once around, from pc back to pc */
static int turn(struct run *s, const uint32_t start) {
	uint32_t pc = start, next = pc + 4, *r = s->r;
	s->steps = s->loads = s->branches = s->compares = 0;
	do {
		const uint32_t *p = place(pc); uint32_t c, v = 0, go = next + 4; int take = -1;
		if (!p) { if ((pc & 0x1FF80000) != 0x1FC00000) return 0; p = (uint32_t *)(psxRegs.ptrs.psxR + (pc & 0x7FFFC)); }
		c = *p;
		const uint32_t rs = r[c >> 21 & 31], rt = r[c >> 16 & 31]; const int32_t im = (int16_t)c; int to = c >> 16 & 31;
		const int ts = s->taint >> (c >> 21 & 31) & 1, tt = s->taint >> (c >> 16 & 31) & 1, op = c >> 26;
		tainted = op == 0 ? ts | tt : op == 15 ? 0 : ts;       /* of what this opcode gives */
		if (tainted && (op >= 32 || op == 1 || op == 6 || op == 7 || (op == 0 && (c & 62) == 8))) return 0;
		if ((op == 4 || op == 5) && (ts != tt || rs != rt) && (ts | tt)) return 0;      /* two readings in a row that are to be the same: they are */
		if (op >= 0x28) tainted = tt;
		switch (c >> 26) {
		case 0:
			to = c >> 11 & 31;
			switch (c & 63) {
			case 0: v = rt << (c >> 6 & 31); break;
			case 2: v = rt >> (c >> 6 & 31); break;
			case 3: v = (int32_t)rt >> (c >> 6 & 31); break;
			case 4: v = rt << (rs & 31); break;
			case 6: v = rt >> (rs & 31); break;
			case 7: v = (int32_t)rt >> (rs & 31); break;
			case 8: go = rs; to = 0; break;
			case 9: go = rs; v = next + 4; break;
			case 0x20: case 0x21: v = rs + rt; break;
			case 0x22: case 0x23: v = rs - rt; break;
			case 0x24: v = rs & rt; break;
			case 0x25: v = rs | rt; break;
			case 0x26: v = rs ^ rt; break;
			case 0x27: v = ~(rs | rt); break;
			case 0x2A: v = less(s, (int64_t)(int32_t)rs - (int32_t)rt); break;
			case 0x2B: v = less(s, (int64_t)rs - rt); break;
			default: return 0;
			}
			break;
		case 1: if (to > 1) return 0; take = ((int32_t)rs < 0) ^ to; to = 0; break;
		case 3: v = next + 4; to = 31; go = (next & 0xF0000000) | (c & 0x3FFFFFF) << 2; break;
		case 2: go = (next & 0xF0000000) | (c & 0x3FFFFFF) << 2; to = 0; break;
		case 4: case 5:
			if (s->branches < SEEN) { s->branch[s->branches][0] = rs; s->branch[s->branches++][1] = rt; }
			take = (rs == rt) ^ (c >> 26 & 1); to = 0; break;
		case 6: take = (int32_t)rs <= 0; to = 0; break;
		case 7: take = (int32_t)rs > 0; to = 0; break;
		case 8: case 9: v = rs + im; break;
		case 10: v = less(s, (int64_t)(int32_t)rs - im); break;
		case 11: v = less(s, (int64_t)rs - (uint32_t)im); break;
		case 12: v = rs & (uint16_t)c; break;
		case 13: v = rs | (uint16_t)c; break;
		case 14: v = rs ^ (uint16_t)c; break;
		case 15: v = c << 16; break;
		case 0x20: if (!load(s, rs + im, &v)) return 0; v = (int8_t)v; break;
		case 0x21: if (!load(s, rs + im, &v)) return 0; v = (int16_t)v; break;
		case 0x23: if (!load(s, rs + im, &v)) return 0; break;
		case 0x24: if (!load(s, rs + im, &v)) return 0; v = (uint8_t)v; break;
		case 0x25: if (!load(s, rs + im, &v)) return 0; v = (uint16_t)v; break;
		case 0x28: if (!store(s, rs + im, rt, 0xFF)) return 0; to = 0; break;
		case 0x29: if (!store(s, rs + im, rt, 0xFFFF)) return 0; to = 0; break;
		case 0x2B: if (!store(s, rs + im, rt, ~0u)) return 0; to = 0; break;
		default: return 0;
		}
		if (take >= 0 && take) go = next + im * 4;
		if (op == 3 || (op == 0 && (c & 63) == 9)) tainted = 0;
		if (to) { r[to] = v; s->taint = (s->taint & ~(1u << to)) | (uint32_t)tainted << to; }
		pc = next; next = go;
		if (++s->steps > STEPS) return 0;
	} while (pc != start || next != start + 4);
	return 1;
}

/* where it was in vain, and how often it is not tried again: longer each time, as a loop that has just come to its end is one to skip
 * the next time */
static struct { uint32_t pc; uint8_t rest, next; } no[64];
uint32_t idle_skipped;

/* the program is at *pc with these registers and until the next event are left cycles: how many of them it only waits */
uint32_t idle_loop(uint32_t *gpr, uint32_t pc, uint32_t left, uint32_t cycles_per_op) {
	static struct run base, a, b;
	const int n = (pc >> 2 ^ pc >> 8) & 63;
	if (left < 600) return 0;
	if (no[n].pc == pc && no[n].rest) { no[n].rest--; return 0; }
	/* one turn before the comparison: a register that the loop sets anew is not up to date, the recompiler knows that nobody reads it */
	memcpy(base.r, gpr, sizeof base.r); base.words = 0; base.taint = base.words_taint = 0; asked = 0;
	if (!turn(&base, pc)) goto vain;
	a = base;
	if (!turn(&a, pc) || a.words != base.words || a.taint != base.taint || a.words_taint != base.words_taint) goto vain;
	uint32_t times = left / (a.steps * cycles_per_op / 100); if (!times) return 0;
	const uint32_t whole = times;
	if (memcmp(a.r, base.r, sizeof a.r) || memcmp(a.value, base.value, a.words * 4)) {
		/* something is counted. The next turn must read the same places and count on by as much */
		b = a;
		if (!turn(&b, pc) || b.words != a.words || b.steps != a.steps || b.loads != a.loads || b.branches != a.branches || b.compares != a.compares || !a.loads) goto vain;
		if (memcmp(a.load, b.load, a.loads * 4)) goto vain;
		int up = 0;
#define COUNTS(x, y, z, t) { const int32_t d = (y) - (x), v = (z); if ((int32_t)((z) - (y)) != d) goto vain; \
		if (d) { if ((t) || d < -4 || d > 4) goto vain; if (d > 0) up = 1; \
			if (d < 0 ? v < 2048 : v < 0 || v > 0x7FF00000) goto vain; \
			if (d < 0 && times > (uint32_t)(v - 2000) / -d) times = (v - 2000) / -d; } }      /* a time limit is not reached this way */
		for (int i = 0; i < 32; i++) COUNTS(base.r[i], a.r[i], b.r[i], a.taint >> i & 1)
		for (int i = 0; i < a.words; i++) COUNTS(base.value[i], a.value[i], b.value[i], a.words_taint >> i & 1)
		/* the turn in which a counter passes its limit is left to the program */
		for (int i = 0; i < a.compares; i++) {
			const int64_t d = b.compare[i] - a.compare[i], v = b.compare[i];
			if (!d || (v < 0) == (d < 0)) continue;
			const uint32_t turns = (v < 0 ? -v : v) / (d < 0 ? -d : d); if (turns < 4) goto vain;
			if (times > turns - 3) times = turns - 3;
		}
		if (up && memcmp(a.branch, b.branch, a.branches * 8)) goto vain;      /* "until it is 1000" must not be jumped over */
	}
	for (int i = 0; i < 32; i++) gpr[i] = base.r[i] + (a.r[i] - base.r[i]) * times;
	for (int i = 0; i < a.words; i++) *place(a.at[i]) = base.value[i] + (a.value[i] - base.value[i]) * times;
	if (times < whole) left = times * (a.steps * cycles_per_op / 100);
	if (no[n].pc == pc) no[n].next = 0;
	idle_skipped += left; return left;
vain:
	if (no[n].pc != pc) { no[n].pc = pc; no[n].next = 0; }
	no[n].rest = no[n].next; no[n].next = no[n].next < 20 ? no[n].next * 2 + 1 : 40;
	return 0;
}
