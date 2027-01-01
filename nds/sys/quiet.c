/* An interrupt at the end of a line that changes nothing. Some programs have a thread that is woken by each, finds that it was not meant and sleeps again.
 * One is followed step by step from rest to rest. Every word it touches is kept as it was before; if all is the same again at the end, the next one may be
 * left out as long as it would go the same way. For that it is also followed where values go: one that is only carried from place to place, as registers of
 * a thread are, may be another the next time. The number of the line may only be compared with constants: then it holds from one line to another.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "nds.h"
u32 *quiet_at(Cpu *c, u32 a); u32 quiet_io(Cpu *c, u32 a); extern u8 io9[];
#define WORDS 250
#define SETS 8
enum { CONST = 0, LINE_ = 0xFFF, PSR = 0xFFE };                  /* where a value comes from; else 1 + the word it was in before */
static struct Set { Cpu c; int n, io, lo, hi; struct Word { u32 *p, v; } w[WORDS]; u16 is[WORDS]; struct { u32 a, v; } d[24]; } sets[SETS], *q;
static u16 hash[512], of[16], now_in[WORDS]; static u8 need[WORDS], put[WORDS]; static int moves, asked, off, next_, last, trust, streak, credit, fails, rest; int c_ran;
void quiet_reset(void) { memset(sets, 0, sizeof sets); for (int i = 0; i < SETS; i++) sets[i].hi = -1; next_ = last = trust = streak = credit = fails = rest = 0; }

/* Flags nobody asks for any more are something else in translated programs. So those of the one who was interrupted count as unknown: N and Z 1, C 2, V 4.
   PSR is a word with such flags in its upper four bits */
static int dark, darks[16];
static void from(int o) { if (o == LINE_) q->lo = q->hi = line; else if (o == PSR) watch_bad = 1; else if (o) need[o - 1] |= 1; }      /* what comes from there decides something */
static void ask(int k) { static const u8 by[16] = { 1, 1, 2, 2, 1, 1, 4, 4, 3, 3, 5, 5, 5, 5 }; if (dark & by[k]) watch_bad = 1; }
static void use(int r) { from(of[r]); }
static int word(u32 *p) {
	u32 h = (u32)((uintptr_t)p >> 2) * 2654435761u >> 23; while (hash[h]) { if (q->w[hash[h] - 1].p == p) return hash[h] - 1; h = (h + 1) & 511; }
	if (q->n == WORDS) { watch_bad = 1; return 0; } const int i = q->n++; q->w[i].p = p; q->w[i].v = *p; now_in[i] = i + 1; need[i] = put[i] = 0; hash[h] = i + 1; return i;
}
/* mem.c tells about every access */
void quiet_touch(Cpu *c, u32 a, int write, u32 v, int size) {
	const u32 b = a & ~3u; u32 *p; if (b >> 24 == 4) {
		const u32 o = b & 0xFFFFFF; if (o == 0x214 && write) { if (v & ~(1u << I_HBLANK)) watch_bad = 1; return; } if (o == 0x208 || (!write && (o == 0x210 || o == 0x214))) return;
		if (o == 4 && (a & 2 || size == 2) && !write) { if (size != 1) q->lo = q->hi = line; else if (a & 2) asked = 1; if (a & 2) return; }
		if (!((o >= 0x290 && o < 0x2A0) || o == 0x2B8 || o == 0x2BC)) {
			if (!(o == 0x280 || o == 0x2B0) && (write || !(o < 0x60 || (o >= 0xB0 && o < 0xE0) || o == 0x130 || o == 0x304 || (o >= 0x2A0 && o < 0x2B8) || (o >= 0x1000 && o < 0x1060)))) { watch_bad = 1; return; }
			for (int i = 0; i < q->io; i++) if (q->d[i].a == b) return; if (q->io == 24) { watch_bad = 1; return; } q->d[q->io].v = quiet_io(c, b); q->d[q->io++].a = b; return; }
		p = (u32 *)(io9 + o);
	} else { if (b >= 0xFFFF0000 && !write) return; if (!(p = quiet_at(c, b))) { watch_bad = 1; return; } }
	const int i = word(p); if (write) put[i] = 1; if (!moves) { from(now_in[i]); if (write) now_in[i] = CONST; }
}
/* before a step: what it does with values. Which words a load or store of whole words moves is settled after it */
static struct { u32 a; u8 r, load; } mv[16]; static int nmv;
static void flags(Cpu *c, u32 op) {
	const int k = op >> 21 & 15; if (k >= 5 && k <= 7 && dark & 2) watch_bad = 1; if (!(op >> 20 & 1)) return;
	if ((op >> 12 & 15) == 15 && (k < 8 || k > 11)) dark = darks[c->mode & 15]; else dark &= (k >= 2 && k <= 7) || k == 10 || k == 11 ? 0 : ~1;
}
static void plan(Cpu *c, u32 op) {
	const int rn = op >> 16 & 15, rd = op >> 12 & 15, rs = op >> 8 & 15, rm = op & 15; nmv = moves = 0;
	if (op >> 28 == 15) { if (op >> 24 == T_BCC) ask(op >> 8 & 15); else if (op >> 24 > T_B) dark = 7; of[14] = CONST; return; } ask(op >> 28); if (!cpu_cond(c, op >> 28)) return;
	switch (op >> 25 & 7) {
	case 0: if ((op & 0x0FFF0FF0) == 0x01A00000 && rm != 15 && rd < 13) { of[rd] = of[rm]; return; }
		if ((op & 0x0FF00FF0) == 0x01800000 && of[rn] == PSR && of[rm] != PSR && rd < 13) { use(rm); of[rd] = PSR; return; }
		if ((op & 0x90) == 0x90) { use(rn); use(rd); use(rs); use(rm); of[rn] = of[rd] = CONST; if (rd < 15) of[rd + 1] = CONST; if (op >> 20 & 1 && !(op & 0x60)) dark &= ~1; return; }      /* ldrd too */
		if ((op & 0x0FBF0FFF) == 0x010F0000) { of[rd] = (op >> 22 & 1 ? darks[c->mode & 15] : dark) ? PSR : CONST; return; }
		if ((op & 0x0FB0FFF0) == 0x0120F000) { int o = of[rm], d = 0; if (o == PSR) d = 7; else if (o == LINE_) from(o); else if (o) { need[o - 1] |= 2; d = 7; } if (op >> 19 & 1) { if (op >> 22 & 1) darks[c->mode & 15] = d; else dark = d; } return; }
		if ((op & 0x0FFFFFD0) == 0x012FFF10) dark = 7;     /* from function to function flags are nobody's, for the recompiler too */
		if ((op & 0x01900000) == 0x01000000) { use(rm); if (!(op & 0xF0) && op >> 21 & 1) return; of[rd] = CONST; if ((op & 0xF0) == 0x30) of[14] = CONST; if (op & 0x80) { use(rn); use(rs); use(rd); of[rn] = CONST; } return; }
		if ((op >> 21 & 13) != 13) use(rn); use(rm); if (op & 16) use(rs); if ((op & 0xFF0) == 0x60 && dark & 2) watch_bad = 1; flags(c, op); if ((op >> 23 & 3) != 2) of[rd] = CONST; return;
	case 1: if (of[rn] == LINE_) {
			if ((op & 0x0FF00000) == 0x03500000 && !rs) { dark = 0; const int k = (op & 255) + off; if (line < k) { if (q->hi > k - 1) q->hi = k - 1; } else if (line == k) q->lo = q->hi = k; else if (q->lo < k + 1) q->lo = k + 1; return; }
			if ((op & 0x0FF00FFF) == 0x020000FF && rd < 13) { if (line < 256) { if (q->hi > 255) q->hi = 255; } else { if (q->lo < 256) q->lo = 256; off = 256; } of[rd] = LINE_; return; } }
		{ const int k = op >> 21 & 15; const u32 v = op & 255, im = rs ? v >> rs * 2 | v << (32 - rs * 2) : v;
		if (of[rn] == PSR && rd < 13 && ((k == 0 && im < 0x10000000) || (k == 8 && im < 0x10000000 && op >> 20 & 1) || (!(op >> 20 & 1) && (k == 12 || k == 14)))) { flags(c, op); if (k != 8) of[rd] = k ? PSR : CONST; return; } }
		if ((op >> 21 & 13) != 13) use(rn); flags(c, op); if ((op >> 23 & 3) != 2) of[rd] = CONST; return;
	case 2: case 3: {
		const int w = !(op & 0x1000000) || op & 0x200000, load = op >> 20 & 1; u32 a = c->r[rn], n = op & 0xFFF; use(rn); if (op & 0x2000000) use(rm); if (w) of[rn] = CONST;
		if (op & 0x2400000 || rn == 15) { if (load) of[rd] = CONST; else use(rd); return; } if (op & 0x1000000) a += op & 0x800000 ? n : -n; if (a & 3) { if (load) of[rd] = CONST; else use(rd); return; }
		moves = 1; mv[nmv].a = a; mv[nmv].r = rd; mv[nmv++].load = load; return; }
	case 4: {
		const u32 l = op & 0xFFFF; int n = 0; for (u32 k = l; k; k &= k - 1) n++; u32 a = c->r[rn]; const int up = op >> 23 & 1, pre = op >> 24 & 1, load = op >> 20 & 1; use(rn); if (op & 0x200000) of[rn] = CONST; if (op >> 15 & 1 && op & 0x400000 && load) dark = darks[c->mode & 15]; else if (op >> 15 & 1 && load) dark = 7; if (a & 3 || !l) { watch_bad = 1; return; }
		if (!up) a -= n * 4; if (pre == up) a += 4; moves = 1; for (int i = 0; i < 16; i++) if (l >> i & 1) { mv[nmv].a = a; mv[nmv].r = i; mv[nmv++].load = load; a += 4; } return; }
	case 5: if (op & 0x1000000) of[14] = CONST, dark = 7; return;
	case 7: if (op & 0x1000000) { for (int i = 0; i < 4; i++) use(i), of[i] = CONST; use(12); return; } if (op >> 20 & 1) of[rd] = CONST; else use(rd); return;
	default: watch_bad = 1; }
}
static void settle(Cpu *c) {
	for (int i = 0; i < nmv; i++) { const u32 a = mv[i].a; const int r = mv[i].r; u32 *p = NULL;
		if (a >> 24 == 4) { const u32 o = a & 0xFFFFFF; if ((o >= 0x290 && o < 0x2A0) || o == 0x2B8 || o == 0x2BC) p = (u32 *)(io9 + o); } else if (a < 0xFFFF0000) p = quiet_at(c, a);
		if (!p) { if (mv[i].load) of[r] = CONST; else use(r); continue; } const int k = word(p);
		if (!mv[i].load) now_in[k] = r > 12 ? CONST : of[r]; else if (r > 12) { from(now_in[k]); of[r] = CONST; } else of[r] = now_in[k]; }
	nmv = moves = 0;
}
static int same_cpu(const Cpu *a, const Cpu *b) {
	for (int i = 0; i < 6; i++) if ((a->spsr[i] ^ b->spsr[i]) << 4) return 0;
	return !memcmp(a->r, b->r, 64) && a->thumb == b->thumb && a->mode == b->mode && a->irq_off == b->irq_off && a->ime == b->ime && a->ie == b->ie && a->control == b->control && a->dtcm_reg == b->dtcm_reg && a->itcm_reg == b->itcm_reg && !memcmp(a->r13, b->r13, sizeof a->r13 + sizeof a->r14) && !memcmp(a->fiq, b->fiq, sizeof a->fiq);
}
/* is[i]: this word has to be what it was (1), but for flags (2), anything (0), or the same as word is[i] - 3 */
static int still(Cpu *c, const struct Set *s) {
	for (int i = 0; i < s->n; i++) { const u32 k = s->is[i]; if (k && (*s->w[i].p ^ (k < 3 ? s->w[i].v : *s->w[k - 3].p)) << (k == 2 ? 4 : 0)) return 0; }
	for (int i = 0; i < s->io; i++) if (quiet_io(c, s->d[i].a) != s->d[i].v) return 0; return same_cpu(c, &s->c);
}
static inline int rests(const Cpu *c) { return c->halted == 1 && !c->waiting && !(c->ie & c->iff); }
static int prove(Cpu *c) {                          /* does it, in any case */
	int n = 0; q->n = q->io = 0; q->lo = 0; q->hi = LINES - 1; off = 0; memset(hash, 0, sizeof hash); memset(of, 0, sizeof of); q->c = *c; watch_bad = 0; c->iff |= 1u << I_HBLANK; cpu_irq(c); dark = darks[2] = 7; watching = 2;
	for (; n < 1500 && !watch_bad && !rests(c); n++) {
		watching = 0; const u32 op = c->thumb ? thumb_to_arm(rd16(c, c->r[15])) : rd32(c, c->r[15]); plan(c, op); asked = 0; watching = 2; arm_step(c);
		if (nmv) settle(c); if (asked) { if ((op & 0x0E1000F0) == 0x001000B0 && op >> 28 != 15 && (op >> 12 & 15) < 13) of[op >> 12 & 15] = LINE_; else from(LINE_); }
	}
	watching = 0; moves = 0; stats.steps += n; if (watch_bad || n == 1500) { q->hi = -1; return 0; }
	for (int i = 0; i < 13; i++) use(i);
	for (int i = 0; i < q->n; i++) { if ((*q->w[i].p ^ q->w[i].v) << (now_in[i] == PSR ? 4 : 0)) { q->hi = -1; return 0; } if (now_in[i] == LINE_) from(LINE_), now_in[i] = CONST; if (put[i] && now_in[i] == CONST) need[i] |= 1; if (now_in[i] == PSR) need[i] |= 2, now_in[i] = CONST; }
	for (int i = 0; i < q->io; i++) if (quiet_io(c, q->d[i].a) != q->d[i].v) { q->hi = -1; return 0; } if (!same_cpu(c, &q->c)) { q->hi = -1; return 0; }
	for (int more = 1; more; ) { more = 0; for (int i = 0; i < q->n; i++) { const int j = now_in[i] - 1; if (j >= 0 && j != i && need[i] != need[j]) need[i] = need[j] = need[i] | need[j], more = 1; } }
	for (int i = 0; i < q->n; i++) q->is[i] = need[i] ? need[i] & 1 ? 1 : 2 : now_in[i] && now_in[i] != i + 1 ? now_in[i] + 2 : 0; return 1;
}
int irq_quiet(Cpu *c) {                             /* 1: it is done with, by leaving it out or step by step */
	if (!rests(c) || !c->ime || c->irq_off || !(c->ie >> I_HBLANK & 1)) return 0; if (c_ran) trust = c_ran = 0; int covered = 0;
	for (int k = 0; k < SETS; k++) { struct Set *s = &sets[(last + k) % SETS]; if (line < s->lo || line > s->hi) continue; covered = 1;
		/* if it has not run since, only the other processor can have changed something */
		if ((!k && trust > 0) || still(c, s)) { trust = k || trust <= 0 ? 16 : trust - 1; last = s - sets; streak = fails = 0; if (credit < 600) credit++; return 1; } }
	trust = 0; if (rest) { rest--; return 0; } (void)covered; if (++streak < 4) return 0;       /* it cleans up behind itself: after one that is done the words may be right again */
	if (credit < -400) { credit = -200; rest = 20 * LINES; return 0; } credit -= 16; streak = 0; q = &sets[next_]; if (prove(c)) { last = next_; next_ = (next_ + 1) % SETS; fails = 0; } else if (streak = 3, ++fails > 3) { rest = fails < 12 ? 4 << fails : 30 * LINES; }
	return 1;
}
