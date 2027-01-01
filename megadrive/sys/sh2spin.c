/* Does an SH-2 only go round and round until somebody else changes something? One round is tried out without any effect: when every
 * register comes back as it was, all writes put in what is there already, and nothing was read that changes by itself, the next
 * rounds will be the same until one of the values that it read is another one. That may go over many blocks, calls and tables.
 * (c) 2026 Pascal Papara, GPL v2 or later */
#ifdef SH2_JIT
#define SH2_GHOST
#include <string.h>
#include "sh2.h"
int sh2_soft(const void *host, int n);
#define CELLS 16
#define STEPS 120
/* mask: the bits of the word that matter. by: who reads its two bytes, 1: more than one.
 * tick: a register that DT counts down each round and that nobody else uses, the loop gives up at 0. -1: none
 * count: a number that goes up by one each round and that nobody in the loop looks at: programs show that way that they are alive */
static struct Spin {
	int n, level; struct { const u16 *at; u32 a, by[2]; u16 was, mask; } cell[CELLS];
	struct { u32 a, load; int size, by, round, rest; } count; int tick; u32 pc, regs[20], mach, macl;
} spins[2], *now;
static int off, live; static u32 ends;     /* live: registers with something in them that must not be used. ends: where the one instruction is that may */
static const u16 *place(Sh2 *s, u32 a) {
	uintptr_t d = s->map[a >> 16].rd; if (d) return (u16 *)(d + a);
	a &= 0xDFFFFFFF; if (a >= 0x4020 && a < 0x4030) return mars_comm + ((a & 15) >> 1); return NULL;
}
static u32 word(Sh2 *s, u32 a) { uintptr_t d = s->map[a >> 16].rd; return d ? *(u16 *)(d + a) : 9; }
static u32 see(Sh2 *s, u32 a, u32 mask) {
	a &= ~1; const u16 *p = place(s, a);
	if (!p) {
		u32 i = a & 0xDFFFFFFF; if (i == 0x4000) p = &s->ctl;
		else if (!(i >= 0x4002 && i < 0x4012 || i >= 0x4030 && i < 0x403A || i >= 0x4100 && i < 0x410C || a >= 0xFFFFFF40 && a < 0xFFFFFFA0 || a == 0xFFFFFE04 && mask == 0xFF00))      /* FE04: the serial line, the other one fills it. FF40: for debuggers, some keep variables there */
			 { off = 1; return 0; }
		/* the beam: only the bits that are asked for, the others change with every line */
		u32 op = word(s, s->pc), next = word(s, s->pc + 2);
		if (i == 0x410A && mask != 0xFFFF && ((op & 0xFF00) == 0x8400 || (op & 0xFF0F) == 0x6000) && (next >> 8 == 0xC8 || next >> 8 == 0xC9)) { mask &= (next & 255) * 0x101; if (next >> 8 == 0xC8) { live |= 1; ends = s->pc + 2; } if (mask == 2) { off = 1; return 0; } }
		/* CMP/PZ right after it: the sign alone, the end of the picture */
		if (i == 0x410A && ((op & 0xFE00) == 0x8400 || (op & 0xF00E) == 0x6000)) { int n = op >> 12 == 8 ? 0 : op >> 8 & 15; if (next == (0x4011 | n << 8)) { mask &= 0x8080; live |= 1 << n; ends = s->pc + 2; } }
		if (i == 0x410A && mask & 0x6000) { off = 1; return 0; }      /* changes within each line, and nobody looks that often */
		if (i == 0x410A) mask &= ~2;             /* that is over before anybody could look again */
	}
	u32 v = p ? *p : sh2_r16(s, a) & 0xFFFF; if (!p && (a & 0xDFFFFFFF) == 0x410A) v &= ~2; if (a - s->pc < 1028 && !sh2_soft(p, 2)) return v;      /* its constants */
	if (now->count.size && (a ^ now->count.a) < 4 && (now->count.size == 4 || !((a ^ now->count.a) & 2)) && (now->count.size != 1 || mask & (now->count.a & 1 ? 0xFF : 0xFF00)) && s->pc != now->count.load) off = 1;
	int i = 0; while (i < now->n && now->cell[i].a != a) i++;
	if (i == CELLS) { off = 1; return 0; }
	if (i == now->n) { now->n++; now->cell[i].at = p; now->cell[i].a = a; now->cell[i].was = v; now->cell[i].mask = now->cell[i].by[0] = now->cell[i].by[1] = 0; }
	else if ((now->cell[i].was ^ v) & mask) off = 1;
	now->cell[i].mask |= mask;
	for (int k = 0; k < 2; k++) if (mask & (k ? 0xFF : 0xFF00)) now->cell[i].by[k] = now->cell[i].by[k] && now->cell[i].by[k] != s->pc ? 1 : s->pc;
	return v;
}
static u32 ghost_r16(Sh2 *s, u32 a) { return see(s, a, 0xFFFF); }
static u32 ghost_r8(Sh2 *s, u32 a) { u32 v = see(s, a, a & 1 ? 0xFF : 0xFF00); return a & 1 ? v & 255 : v >> 8; }
static u32 ghost_r32(Sh2 *s, u32 a) { a &= ~3; u32 v = see(s, a, 0xFFFF) << 16; return v | see(s, a + 2, 0xFFFF); }
/* read, add a number, written back, by three instructions in a row? Then these bytes are not looked at any more */
static int counts(Sh2 *s, u32 a, int size) {
	u32 pc = s->pc, w = word(s, pc), add = word(s, pc - 2), r = word(s, pc - 4), n = w >> 4 & 15, m = w >> 8 & 15, k = size == 1 ? 0 : size == 2 ? 1 : 2;
	if (now->count.size || n == m || (w & 0xF00F) != (0x2000 | k) || add >> 8 != (0x70 | n) || r != (0x6000 | n << 8 | m << 4 | k) || a & (size - 1)) return 0;
	for (int i = 0; i < size; i += 2) {
		int c = 0; while (c < now->n && now->cell[c].a != (a & ~1) + i) c++;
		if (c == now->n) return 0;
		for (int b = 0; b < 2; b++) if (size > 1 || b == (a & 1)) { if (now->cell[c].by[b] != pc - 4) return 0; now->cell[c].mask &= b ? 0xFF00 : 0xFF; }
	}
	now->count.a = a; now->count.load = pc - 4; now->count.size = size; now->count.by = (s8)add; live |= 1 << n; return 1;
}
static void same(Sh2 *s, u32 a, u32 v, u32 mask) { const u16 *p = place(s, a & ~1); if (a == 0xFFFFFE92) return; if (!p || (a >> 24 & 31) == 4 || (*p ^ v) & mask) off = 1; }
static int may(Sh2 *s, u32 a) { return place(s, a & ~1) && (a >> 24 & 31) != 4; }
static void ghost_w16(Sh2 *s, u32 a, u32 v) { if (may(s, a) && counts(s, a, 2)) return; same(s, a, v, 0xFFFF); }
static void ghost_w8(Sh2 *s, u32 a, u32 v) { if (may(s, a) && counts(s, a, 1)) return; same(s, a, a & 1 ? v : v << 8, a & 1 ? 0xFF : 0xFF00); }
static void ghost_w32(Sh2 *s, u32 a, u32 v) { if (may(s, a) && counts(s, a, 4)) return; a &= ~3; same(s, a, v >> 16, 0xFFFF); same(s, a + 2, v, 0xFFFF); }
/* what an instruction does with registers that must not be used: USED if it reads one, else what is left of them */
#define USED -1
static int after(u32 op, int l) {
	int N = 1 << (op >> 8 & 15), M = 1 << (op >> 4 & 15), rd = 0, wr = 0, f = op & 15;
	switch (op >> 12) {
	case 0:
		switch (f) {
		case 2: wr = N; break; case 3: rd = N; break; case 4: case 5: case 6: rd = N | M | 1; break; case 7: case 15: rd = N | M; break;
		case 12: case 13: case 14: rd = M | 1; wr = N; break; case 10: wr = N; break; case 9: if (M == 4) wr = N; break;
		} break;
	case 1: case 2: case 3: rd = N | M; break; case 4: rd = f == 15 ? N | M : N; break;
	case 5: rd = M; wr = N; break; case 6: rd = M; wr = N; if (f > 3 && f < 7) wr = N; break; case 7: rd = N; break;
	case 8: f = op >> 8 & 15; if (f < 2) rd = M | 1; else if (f == 4 || f == 5) { rd = M; wr = 1; } else if (f == 8) rd = 1; break;
	case 9: case 13: case 14: wr = N; break; case 10: case 11: break;
	case 12: f = op >> 8 & 15; if (f >= 4 && f < 8) wr = 1; else rd = 1; break;
	default: rd = 0xFFFF;
	}
	return rd & l ? USED : l & ~wr;
}
/* DT Rn, BF back to it or to some NOPs in front of it: only takes time, and its counter is of no interest but for that. The register, or -1 */
static int delay_round;                          /* what one round takes */
static int delay(Sh2 *s, u32 pc) {
	u32 op = word(s, pc), b = word(s, pc + 2); int d = (s8)b + 3, n = 2; if ((op & 0xF0FF) != 0x4010 || d > 0 || d < -6) return -1;      /* d: from DT to where it goes */
	if (b >> 8 == 0x8F) { if (word(s, pc + 4) != 9) return -1; n++; } else if (b >> 8 != 0x8B) return -1;
	for (int i = d; i < 0; i++, n++) if (word(s, pc + i * 2) != 9) return -1;
	delay_round = n; return op >> 8 & 15;
}
#define sh2_step ghost_step
static u32 ghost_fetch(Sh2 *s, u32 a) { uintptr_t d = s->map[a >> 16].rd; if (!d) { off = 1; return 9; } return *(u16 *)(d + a); }
#include "sh2.c"
#undef sh2_step
/* what did not work is not tried again so soon: most of the time there is real work */
static struct { u32 pc; u16 failed, rest; } tried[2][256]; static struct { int gap, rest; u32 since; } all[2];
int sh2_spins(Sh2 *s) {
	u32 h = s->pc >> 1 & 255; int id = s->id; if (s->pc & 1 || s->level > (int)SH2_LEVEL(s)) return 0;
	if (all[id].rest > 0) { all[id].rest--; return 0; }
	if (tried[id][h].pc != s->pc) { tried[id][h].pc = s->pc; tried[id][h].failed = tried[id][h].rest = 0; }
	if (tried[id][h].rest) { tried[id][h].rest--; return 0; }
	struct Spin *p = spins + id; p->pc = 0; static Sh2 g; memcpy(&g, s, offsetof(Sh2, chip)); g.ctl = s->ctl; g.map = s->map; memcpy(g.dmac, s->dmac, sizeof g.dmac); g.dvsr = s->dvsr; g.left = 1 << 20; g.slice = g.left; g.asleep = 0;
	u32 first = s->pc; while (word(s, first) == 9 && first - s->pc < 12) first += 2;
	int slow = delay(s, first), d, round = 0, tick = -1; u32 then[19], tick_at = 0; const u32 *like = s->r;
	now = spins + id; now->n = now->count.size = now->count.rest = 0; now->level = SH2_LEVEL(s); off = live = 0; now->tick = -1;
	for (int i = 0; i < (now->count.size ? 2 * STEPS : STEPS) && !off; i++) {
		if (live) {                               /* a jump takes the one behind it along */
			u32 op = word(s, g.pc), k = op >> 12, f = op & 0xF0FF; if (g.pc != ends) live = after(op, live);
			if (live > 0 && (k == 10 || k == 11 || (op & 0xFD00) == 0x8D00 || f == 0x402B || f == 0x400B || f == 0x0023 || f == 0x0003 || op == 0x000B || op == 0x002B)) live = after(word(s, g.pc + 2), live);
			if (live == USED) break;
		}
		{                                         /* the second round shows whether somebody else looks at what is counted down */
			u32 op = word(s, g.pc), k = op >> 12, f = op & 0xF0FF;
			if (!round) { if (f == 0x4010 && delay(s, g.pc) < 0) { tick = op >> 8 & 15; tick_at = g.pc; } }
			else if (tick >= 0 && g.pc != tick_at) {
				int l = after(op, 1 << tick); if (l > 0 && (k == 10 || k == 11 || (op & 0xFD00) == 0x8D00 || f == 0x402B || f == 0x400B || f == 0x0023 || f == 0x0003 || op == 0x000B || op == 0x002B)) l = after(word(s, g.pc + 2), l);
				if (l != 1 << tick) tick = -1;
			}
		}
		if ((d = delay(&g, g.pc)) >= 0 && g.r[d] > 1) { g.left -= (g.r[d] - 1) * delay_round; g.r[d] = 1; }
		ghost_step(&g); if (g.asleep) break; if ((int)SH2_LEVEL(&g) < now->level) now->level = SH2_LEVEL(&g);
		if (slow >= 0 && g.pc == s->pc) g.r[slow] = s->r[slow];
		if (g.pc == s->pc && round && tick >= 0 && g.r[tick] == then[tick] - 1 && g.r[tick] > 16) { now->tick = tick; g.r[tick]++; }
		if (g.pc == s->pc && !memcmp(g.r, like, 19 * 4) && !((g.sr ^ s->sr) & ~0x300) && g.pr == s->pr && g.macl == s->macl && g.mach == s->mach && g.vbr == s->vbr) {
			if (live) live = after(word(s, g.pc), live);
			if (off || live || s->level > now->level) return 0; if (round) memcpy(s->r, then, sizeof then);
			now->count.round = (1 << 20) - g.left; if (now->count.round < 1) now->count.round = 1;
			now->pc = s->pc; memcpy(now->regs, s->r, sizeof now->regs); now->mach = s->mach; now->macl = s->macl;
			tried[id][h].failed = 0; all[id].since = s->done; return 1;
		}
		/* the first round was different, if only because T is not kept where nobody wants it. It had no effect but on the registers: they count from now on */
		if (g.pc == s->pc && !round && !off && !live && !now->count.size) { round = 1; memcpy(then, g.r, sizeof then); like = then; }
	}
	all[id].rest = all[id].gap; if (all[id].gap < 20) all[id].gap += all[id].gap / 2 + 1;
	if (tried[id][h].failed < 8) tried[id][h].failed++; tried[id][h].rest = 1 << tried[id][h].failed; return 0;
}
/* it goes on. Was the rest worth the trial? */
void sh2_spun(Sh2 *s) {
	int id = s->id; if (s->done - all[id].since > 6000) { all[id].gap = 0; return; }
	all[id].rest = all[id].gap; if (all[id].gap < 60) all[id].gap += all[id].gap / 2 + 1;
}
int sh2_still(Sh2 *s) {                          /* still the same? */
	struct Spin *p = spins + s->id; if (s->level > p->level || p->tick >= 0 && s->r[p->tick] < 3) return 0;
	for (int i = 0; i < p->n; i++) if (((p->cell[i].at ? *p->cell[i].at : (u16)sh2_r16(s, p->cell[i].a)) ^ p->cell[i].was) & p->cell[i].mask) return 0;
	return 1;
}
/* time goes by in there: the count does, too */
void sh2_rests(Sh2 *s, int cycles) {
	struct Spin *p = spins + s->id; if (!p->count.size && p->tick < 0) return;
	p->count.rest += cycles; int n = p->count.rest / p->count.round; if (!n) return; p->count.rest -= n * p->count.round;
	if (p->tick >= 0) { u32 *c = s->r + p->tick; *c = *c > n + 2u ? *c - n : 2; p->regs[p->tick] = *c; }
	if (!p->count.size) return; n *= p->count.by;
	u16 *at = (u16 *)place(s, p->count.a & ~1); if (!at) return;
	if (p->count.size == 1) { u8 *b = (u8 *)at + !(p->count.a & 1); *b += n; } else if (p->count.size == 2) *at += n;
	else { u32 v = (at[0] << 16 | at[1]) + n; at[0] = v >> 16; at[1] = v; }
}
/* an interrupt is over: is everything as it was when it came? Then the rest goes on */
int sh2_again(Sh2 *s) {
	struct Spin *p = spins + s->id;
	return s->pc == p->pc && p->pc && !memcmp(s->r, p->regs, 19 * 4) && !((s->sr ^ p->regs[19]) & ~0x300) && s->mach == p->mach && s->macl == p->macl && sh2_still(s);
}
void sh2_restless(void) { spins[0].pc = spins[1].pc = 0; }
#else
#include "sh2.h"
int sh2_still(Sh2 *s) { return 0; }
void sh2_rests(Sh2 *s, int cycles) { }
void sh2_restless(void) { }
#endif
