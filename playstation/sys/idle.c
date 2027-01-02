/* Waiting is what a PlayStation program does for a good part of every picture: for the vertical blank, for the drive, for a
 * list of the GPU. The recompiled loop costs the SH-4 as much as real work. This looks at the loop that the program is in and
 * jumps to the next event of the machine if only an event can end it.
 *
 * Copyright (C) 2026 Pascal Papara, GPL v2 or later. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "libpcsxcore/psxcommon.h"
#include "libpcsxcore/r3000a.h"
#include "libpcsxcore/psxmem.h"
#include "libpcsxcore/psxhw.h"
#include "libpcsxcore/cdrom.h"
#include "playstation.h"

#define LOOK 150
#define EARNS 40
#define STEPS 900
#define WORDS 64
#define SEEN 120

/* taint: what comes from a register that runs by itself, the lines of the screen or the state of the GPU. A program may read it while
 * it waits for something else, VSync(-1) of the library of Sony does; but nothing must be decided by it. */
struct run {
	uint32_t r[34], taint; uint64_t words_taint; int words; uint32_t at[WORDS], value[WORDS]; uint8_t find[64];
	/* of one turn */
	uint32_t used, wrote, places; int hilo, steps, loads, branches, compares; uint32_t load[SEEN], branch[SEEN][2]; int64_t compare[SEEN];
};
#define COPY(to, from) memcpy(&to, &from, offsetof(struct run, used))

static uint32_t *place(uint32_t a) {
	a &= 0x1FFFFFFF;
	if (a < 0x800000) return (uint32_t *)(psxRegs.ptrs.psxM + (a & 0x1FFFFC));
	if (a - 0x1F800000 < 0x400) return (uint32_t *)(psxRegs.ptrs.psxH + (a & 0x3FC));
	return NULL;
}
/* how the memory is wired: here it is as good as any other word. The library of the disc drive sets it on every look */
static int wiring(uint32_t a) { return (a & 0x1FFFFFFF) - 0x1F801000 < 0x24; }
/* registers that only an event changes: interrupts, DMA, the state of the pads and of the disc drive (refresh() puts that in place) */
static int still(uint32_t a) {
	a &= 0x1FFFFFFF; if (a == 0x1F801800 || a == 0x1F801803 || a == 0x1F801044) return 1;
	a &= ~3u; return a == 0x1F801070 || a == 0x1F801074 || (a >= 0x1F801080 && a < 0x1F8010F8) || wiring(a);
}
static void refresh(void) { cdrRead0(); cdrRead3(); }
static int runs(uint32_t a) { a &= 0x1FFFFFFC; return a == 0x1F801110 || a == 0x1F801814; }
static uint32_t lines, state; static int asked;
static uint32_t running(uint32_t a) {           /* the same during the whole look */
	if (!asked) { asked = 1; lines = psxHwRead32(&psxRegs, 0x1F801110); state = psxHwRead32(&psxRegs, 0x1F801814); }
	return (a & 0xFFFC) == 0x1110 ? lines : state;
}
/* Where a word is that the loop may write to. The mask of the interrupts is one: many loops switch them off for a moment. It is
 * only looked at here and never written, because after a turn it has to be as before. */
#define IMASK 0x1F801074
#define DRIVE 0x1F801800        /* the same for the disc drive: which of its registers are meant */
static uint32_t let;            /* the interrupts that a turn lets through, if only for a moment. One that is due comes then: that is not waiting */
#define DUE (*(uint32_t *)(psxRegs.ptrs.psxH + 0x1070))
static uint32_t *cell(uint32_t a) {
	uint32_t *p = place(a); if (!p && (a & 0x1FFFFFFC) == IMASK) p = (uint32_t *)(psxRegs.ptrs.psxH + 0x1074);
	if (!p && ((a & 0x1FFFFFFF) == DRIVE || wiring(a))) p = (uint32_t *)(psxRegs.ptrs.psxH + (a & 0xFFFC));
	return p;
}
static int tainted;
/* The state of the picture chip runs only in its top bit, the line. Of the others, "ready" changes at a time that is known (see gpu_wait), the
 * rest by what the program does. exact: registers that hold the state as it was read */
#define READY (1u << 26)
static uint32_t exact; static int gpu_wait;
static int reach;       /* so many opcodes are followed at most */
/* the place of a word that the loop has written to, or -1. find[] is a guess where it is */
static int word(struct run *s, uint32_t w) {
	uint8_t *f = &s->find[w >> 2 & 63]; if (*f < s->words && s->at[*f] == w) return *f;
	if (*f == 255) return -1;
	for (int i = 0; i < s->words; i++) if (s->at[i] == w) return i;
	return -1;
}
static int load(struct run *s, uint32_t a, uint32_t *v) {
	s->places = s->places * 31 + a;
	const uint32_t w = a & 0x1FFFFFFC; if (w == DRIVE && !still(a)) return 0;
	const int i = word(s, w); if (i >= 0) { *v = s->value[i] >> (a & 3) * 8; tainted = s->words_taint >> i & 1; return 1; }
	if (runs(a)) { *v = running(a) >> (a & 3) * 8; tainted = 1; if (s->loads < SEEN) s->load[s->loads++] = w; return 1; }
	const uint32_t *p = place(a);
	if (!p) { if (!still(a)) return 0; p = (uint32_t *)(psxRegs.ptrs.psxH + (a & 0xFFFC)); }
	if (s->loads < SEEN) s->load[s->loads++] = w;
	*v = *p >> (a & 3) * 8;
	return 1;
}
static int store(struct run *s, uint32_t a, uint32_t v, uint32_t mask) {
	s->places = s->places * 31 + a;
	const uint32_t w = a & 0x1FFFFFFC, sh = (a & 3) * 8; int i = word(s, w);
	if (i < 0) { i = s->words; const uint32_t *p = cell(a); if (!p || i == WORDS) return 0; s->at[i] = w; s->value[i] = *p; s->words++; s->find[w >> 2 & 63] = i; }
	if (w == DRIVE) {
		if ((a & 0x1FFFFFFF) != DRIVE || mask != 0xFF || tainted) return 0;      /* the three beside it take commands */
		const int before = cdrRead0() & 3; cdrWrite0(v & 3); mask = ~0u; v = cdrRead0() | cdrRead3() << 24; cdrWrite0(before); refresh();
		s->hilo = 1;
	}
	s->value[i] = (s->value[i] & ~(mask << sh)) | (v & mask) << sh;
	if (w == IMASK) { if (tainted || (s->value[i] & DUE & 0x7FF)) return 0; let |= s->value[i] & 0x7FF; }
	if (mask == ~0u) s->words_taint &= ~(1ull << i);
	s->words_taint |= (uint64_t)tainted << i;
	return 1;
}

static int less(struct run *s, int64_t distance) { if (s->compares < SEEN) s->compare[s->compares++] = distance; else s->steps = STEPS; return distance < 0; }

static unsigned spent;            /* instructions looked at in this try */
/* once around, from pc back to pc. A loop may call a function from several places: then it is the same caller (ra) and stack (sp), too */
static int turn(struct run *s, const uint32_t start, const int first) {
	const uint32_t ra = s->r[31], sp = s->r[29];
	uint32_t pc = start, next = pc + 4, *r = s->r;
	s->steps = s->loads = s->branches = s->compares = 0; s->used = s->wrote = s->places = s->hilo = 0;
	do {
		const uint32_t *p = place(pc); uint32_t c, v = 0, go = next + 4; int take = -1;
		if (!p) { if ((pc & 0x1FF80000) != 0x1FC00000) return 0; p = (uint32_t *)(psxRegs.ptrs.psxR + (pc & 0x7FFFC)); }
		c = *p;
		const uint32_t rs = r[c >> 21 & 31], rt = r[c >> 16 & 31]; const int32_t im = (int16_t)c; int to = c >> 16 & 31;
		const int ts = s->taint >> (c >> 21 & 31) & 1, tt = s->taint >> (c >> 16 & 31) & 1, op = c >> 26;
		tainted = op == 0 ? ts | tt : op == 15 ? 0 : ts;       /* of what this opcode gives */
		const uint32_t was_exact = exact;
		if ((op == 12 && ts && was_exact >> (c >> 21 & 31) & 1) || (op == 0 && (c & 63) == 0x24 && ts != tt &&
			was_exact >> (ts ? c >> 21 & 31 : c >> 16 & 31) & 1 && !((ts ? rt : rs) >> 31))) { tainted = 0; gpu_wait = 1; }
		if (tainted && (op >= 32 || op == 1 || op == 6 || op == 7 || (op == 0 && (c & 62) == 8))) return 0;
		if ((op == 4 || op == 5) && (ts != tt || rs != rt) && (ts | tt)) return 0;      /* two readings in a row that are to be the same: they are */
		if (op >= 0x28) tainted = tt;
		if (op != 2 && op != 3) s->used |= 1u << (c >> 21 & 31) & ~s->wrote;
		if (op == 0 || op == 4 || op == 5 || op >= 0x28 || op == 0x22 || op == 0x26) s->used |= 1u << (c >> 16 & 31) & ~s->wrote;
		if (op == 0 && (c & 0x3C) == 0x10) s->hilo = 1;         /* HI and LO: not remembered */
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
			case 0x10: v = r[33]; break;
			case 0x12: v = r[32]; break;
			case 0x11: if (ts) return 0; r[33] = rs; to = 0; break;
			case 0x13: if (ts) return 0; r[32] = rs; to = 0; break;
			case 0x18: { if (ts | tt) return 0; const int64_t m = (int64_t)(int32_t)rs * (int32_t)rt; r[32] = m; r[33] = m >> 32; to = 0; break; }
			case 0x19: { if (ts | tt) return 0; const uint64_t m = (uint64_t)rs * rt; r[32] = m; r[33] = m >> 32; to = 0; break; }
			case 0x1A: if ((ts | tt) || !rt || rs == 0x80000000) return 0; r[32] = (int32_t)rs / (int32_t)rt; r[33] = (int32_t)rs % (int32_t)rt; to = 0; break;
			case 0x1B: if ((ts | tt) || !rt) return 0; r[32] = rs / rt; r[33] = rs % rt; to = 0; break;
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
		case 0x22: case 0x26: {         /* unaligned words, as memcpy() reads them */
			const uint32_t a = rs + im, sh = (a & 3) * 8; if (!load(s, a & ~3u, &v)) return 0;
			tainted |= tt;
			v = op == 0x22 ? v << (24 - sh) | (rt & 0x00FFFFFFu >> sh) : v >> sh | (sh ? rt & ~0u << (32 - sh) : 0); break; }
		case 0x2A: case 0x2E: {
			const uint32_t a = rs + im, sh = (a & 3) * 8, t = tainted; uint32_t old; if (!load(s, a & ~3u, &old)) return 0;
			tainted |= t;
			if (!store(s, a & ~3u, op == 0x2A ? rt >> (24 - sh) | (sh < 24 ? old & ~0u << (sh + 8) : 0) : rt << sh | (old & ~(~0u << sh)), ~0u)) return 0;
			to = 0; break; }
		case 0x24: if (!load(s, rs + im, &v)) return 0; v = (uint8_t)v; break;
		case 0x25: if (!load(s, rs + im, &v)) return 0; v = (uint16_t)v; break;
		case 0x28: if (!store(s, rs + im, rt, 0xFF)) return 0; to = 0; break;
		case 0x29: if (!store(s, rs + im, rt, 0xFFFF)) return 0; to = 0; break;
		case 0x2B: if (!store(s, rs + im, rt, ~0u)) return 0; to = 0; break;
		default: return 0;
		}
		if (take >= 0 && take) go = next + im * 4;
		if (op == 3 || (op == 0 && (c & 63) == 9)) tainted = 0;
		if (to) { exact = (exact & ~(1u << to)) | (uint32_t)(op == 0x23 && tainted && ((rs + im) & 0x1FFFFFFF) == 0x1F801814) << to; s->wrote |= 1u << to; r[to] = v; s->taint = (s->taint & ~(1u << to)) | (uint32_t)tainted << to; }
		pc = next; next = go;
		spent++; if (++s->steps > reach) return 0;
	} while (pc != start || next != start + 4 || (!first && (r[31] != ra || r[29] != sp)));
	return 1;
}

/* where it was in vain, and how often it is not tried again: longer each time, as a loop that has just come to its end is one to skip
 * the next time */
static struct { uint32_t pc; uint8_t rest, next; uint16_t steps; } no[256];
uint32_t idle_skipped;
#ifdef STATS
uint32_t idle_count[6]; /* asked, known, too short, resting, in vain, new */
#define COUNT(n) idle_count[n]++
#else
#define COUNT(n)
#endif

/* Something happens in the machine hundreds of times a picture, and hardly ever what the program waits for. So what the last loops
 * depend on is kept: as long as it is the same, the program still waits. */
#define KEPT 8
#define COUNTERS 8
static struct kept { uint32_t pc, r[34], used, wrote, state, let; int gpu_wait, steps, loads, counters; uint32_t turns; struct { uint32_t *at; int32_t by; int16_t reg, load; } counter[COUNTERS]; const uint32_t *from[SEEN + WORDS]; uint32_t value[SEEN + WORDS]; } kept[KEPT];
static int kept_next;
/* from: a turn earlier. turns: as many are left until a counter means something */
static void keep(const struct run *from, const struct run *s, const uint32_t *gpr, uint32_t pc, uint32_t turns) {
	if (s->loads >= SEEN || s->hilo) return;
	struct kept *k = NULL; for (int i = 0; i < KEPT; i++) if (kept[i].pc == pc) k = &kept[i];
	if (!k) k = &kept[kept_next++ % KEPT];
	k->pc = 0; k->steps = s->steps; k->wrote = s->wrote; k->used = s->used & ~s->taint; k->loads = k->counters = 0; k->turns = turns; k->gpu_wait = gpu_wait; k->let = let; k->state = state & 0x7FFFFFFF; memcpy(k->r, gpr, sizeof k->r);
	for (int i = 1; i < 32; i++) if (s->r[i] != from->r[i]) {
		if (k->counters == COUNTERS) return;
		k->counter[k->counters].at = NULL; k->counter[k->counters].reg = i; k->counter[k->counters++].by = s->r[i] - from->r[i];
	}
	for (int i = 0; i < s->loads; i++) {
		if (runs(s->load[i])) continue;
		const uint32_t *p = place(s->load[i]); if (!p) p = (const uint32_t *)(psxRegs.ptrs.psxH + (s->load[i] & 0xFFFC));
		k->from[k->loads] = p; k->value[k->loads++] = *p;
	}
	for (int i = 0; i < s->words; i++) if (!(s->words_taint >> i & 1)) {
		uint32_t *p = cell(s->at[i]);
		if (s->value[i] != from->value[i]) {
			if (k->counters == COUNTERS) return;
			k->counter[k->counters].at = p; k->counter[k->counters].load = k->loads; k->counter[k->counters++].by = s->value[i] - from->value[i];
		}
		k->from[k->loads] = p; k->value[k->loads++] = *p;
	}
	k->pc = pc;
}
static uint32_t still_waits(uint32_t *gpr, uint32_t pc, uint32_t left, uint32_t cycles_per_op) {
	for (struct kept *k = kept; k < kept + KEPT; k++) {
		if (k->pc != pc) continue;
		uint32_t m = k->used; for (int i = 0; m; m >>= 1, i++) if ((m & 1) && gpr[i] != k->r[i]) return 0;
		for (int i = 0; i < k->loads; i++) if (*k->from[i] != k->value[i]) return 0;
		if (k->let & DUE) return 0;
		if (k->gpu_wait) {
			const uint32_t now = psxHwRead32(&psxRegs, 0x1F801814), ready = psxRegs.gpuIdleAfter - psxRegs.cycle + 1;
			if ((now & 0x7FFFFFFF) != k->state) return 0;
			if (!(now & READY) && left > ready) left = ready;
		}
		const uint32_t times = left / (k->steps * cycles_per_op / 100); if (!times || times > k->turns) return 0;
		if (k->counters) {
			k->turns -= times;
			for (int i = 0; i < k->counters; i++) {
				const uint32_t by = k->counter[i].by * times;
				if (k->counter[i].at) *k->counter[i].at = k->value[k->counter[i].load] += by; else k->r[k->counter[i].reg] += by;
			}
		}
		m = k->wrote; for (int i = 0; m; m >>= 1, i++) if (m & 1) gpr[i] = k->r[i];
		return left;
	}
	return 0;
}

/* the program is at *pc with these registers and until the next event are left cycles: how many of them it only waits */
uint32_t idle_loop(uint32_t *gpr, uint32_t pc, uint32_t left, uint32_t cycles_per_op) {
	static struct run base, a, b;
	const int n = (pc >> 2 ^ pc >> 10) & 255;
	COUNT(0);
	if (left < 600) { COUNT(2); return 0; }
	/* a loop that is known to wait is not left alone, however often its end was looked at in vain */
	for (int i = 0; i < KEPT; i++) if (kept[i].pc == pc) {
		refresh();
		const uint32_t known = still_waits(gpr, pc, left, cycles_per_op);
		if (known) { COUNT(1); idle_skipped += known; if (no[n].pc == pc) no[n].rest = no[n].next = 0; return known; }
		break;
	}
	if (no[n].pc == pc && no[n].rest) { no[n].rest--; COUNT(3); return 0; }
	refresh();
	/* what is looked at in vain may not cost more than a few percent of the time */
	static int budget; budget += EARNS; if (budget > 20 * STEPS) budget = 20 * STEPS;
	/* Where a loop has waited before, the program is either still in it or has just left it. Then it is not followed far, or the budget
	 * would be gone for the next one that waits */
	const int again = no[n].pc == pc && no[n].steps && no[n].next < 8;
	reach = again && no[n].steps * 4 + 60 < STEPS ? no[n].steps * 4 + 60 : STEPS;
	if (budget < 0 && !again) { COUNT(3); return 0; }
	/* to look costs as much as some turns of the loop */
	if (no[n].pc == pc && left < no[n].steps * LOOK) { COUNT(2); return 0; }
	/* one turn before the comparison: a register that the loop sets anew is not up to date, the recompiler knows that nobody reads it */
	memcpy(base.r, gpr, sizeof base.r); base.words = 0; memset(base.find, 255, sizeof base.find); base.taint = base.words_taint = 0; asked = 0; spent = 0; exact = 0; gpu_wait = 0; let = 0;
	if (!turn(&base, pc, 1)) goto vain;
	COPY(a, base);
	for (int more = 2;; more--) {
		if (!turn(&a, pc, 0)) goto vain;
		if (a.words == base.words && a.taint == base.taint && a.words_taint == base.words_taint) break;
		if (!more) goto vain;
		COPY(base, a);
	}
	for (int i = 0; i < a.words; i++) if (a.at[i] == IMASK ? a.value[i] != *cell(IMASK) : a.at[i] == DRIVE && ((a.value[i] ^ *cell(DRIVE)) & 0xFF0000FF)) goto vain;
	if (gpu_wait && !(state & READY)) { const uint32_t ready = psxRegs.gpuIdleAfter - psxRegs.cycle + 1; if (left > ready) left = ready; }
	uint32_t times = left / (a.steps * cycles_per_op / 100); if (!times) return 0;
	const uint32_t whole = times; uint32_t turns_left = ~0u;
	int counts = 0;
	if (memcmp(a.r, base.r, sizeof a.r) || memcmp(a.value, base.value, a.words * 4)) {
		/* something is counted. The next turn must read the same places and count on by as much */
		counts = 1; COPY(b, a);
		if (!turn(&b, pc, 0) || b.words != a.words || b.steps != a.steps || b.loads != a.loads || b.branches != a.branches || b.compares != a.compares || !a.loads) goto vain;
		if (a.places != b.places || memcmp(a.load, b.load, a.loads * 4)) goto vain;
		int up = 0;
#define COUNTS(x, y, z, t) { const int32_t d = (y) - (x), v = (z); if ((int32_t)((z) - (y)) != d) goto vain; \
		if (d) { if ((t) || d < -4 || d > 4) goto vain; if (d > 0) up = 1; \
			if (d < 0 ? v < 2048 : v < 0 || v > 0x7FF00000) goto vain; \
			if (d < 0 && turns_left > (uint32_t)(v - 2000) / -d) turns_left = (v - 2000) / -d; \
			if (d > 0 && turns_left > (uint32_t)(0x7FF00000 - v) / d) turns_left = (0x7FF00000 - v) / d; } }      /* a time limit is not reached this way */
		for (int i = 0; i < 34; i++) COUNTS(base.r[i], a.r[i], b.r[i], i < 32 ? a.taint >> i & 1 : 0)
		for (int i = 0; i < a.words; i++) COUNTS(base.value[i], a.value[i], b.value[i], a.words_taint >> i & 1)
		/* the turn in which a counter passes its limit is left to the program */
		for (int i = 0; i < a.compares; i++) {
			const int64_t d = b.compare[i] - a.compare[i], v = b.compare[i];
			if (!d || (v < 0) == (d < 0)) continue;
			const uint32_t turns = (v < 0 ? -v : v) / (d < 0 ? -d : d); if (turns < 4) goto vain;
			if (turns_left > turns - 3) turns_left = turns - 3;
		}
		if (up && memcmp(a.branch, b.branch, a.branches * 8)) goto vain;      /* "until it is 1000" must not be jumped over */
		/* and so it must still be in the last turn: a program that unpacks counts, too, and for some turns it looks as if it waited */
		for (int i = 0; i < 34; i++) b.r[i] = a.r[i] + (a.r[i] - base.r[i]) * turns_left;
		for (int i = 0; i < a.words; i++) b.value[i] = a.value[i] + (a.value[i] - base.value[i]) * turns_left;
		static struct run far; COPY(far, b);
		if (!turn(&far, pc, 0) || far.words != a.words || far.steps != a.steps || far.places != a.places) goto vain;
		for (int i = 0; i < 34; i++) if (!(i < 32 && a.taint >> i & 1) && far.r[i] - b.r[i] != a.r[i] - base.r[i]) goto vain;
		for (int i = 0; i < a.words; i++) if (!(a.words_taint >> i & 1) && far.value[i] - b.value[i] != a.value[i] - base.value[i]) goto vain;
		if (times > turns_left) times = turns_left;
	}
	for (int i = 0; i < 34; i++) gpr[i] = base.r[i] + (a.r[i] - base.r[i]) * times;
	for (int i = 0; i < a.words; i++) if (a.at[i] != IMASK && a.at[i] != DRIVE) *cell(a.at[i]) = base.value[i] + (a.value[i] - base.value[i]) * times;
	keep(&base, &a, gpr, pc, counts && turns_left != ~0u ? turns_left - times : ~0u);
	if (times < whole) left = times * (a.steps * cycles_per_op / 100);
	if (no[n].pc != pc) { no[n].pc = pc; no[n].rest = 0; }
	no[n].next = 0; no[n].steps = a.steps;
	COUNT(5); idle_skipped += left; return left;
vain:
	COUNT(4);
	if (no[n].pc != pc) { no[n].pc = pc; no[n].next = 0; no[n].steps = 0; }
	if (!again) budget -= spent;
	/* the longer it took, the longer this place is left alone */
	const int most = spent < 100 ? 40 : spent < 400 ? 100 : 250;
	no[n].rest = no[n].next; no[n].next = no[n].next * 2 + 1 + spent / 100; if (no[n].next > most) no[n].next = most;
	return 0;
}
