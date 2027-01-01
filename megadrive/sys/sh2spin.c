/* Does an SH-2 only go round and round until somebody else changes something? One round is tried out without any effect: when every
 * register comes back as it was, all writes put in what is there already, and nothing was read that changes by itself, the next
 * rounds will be the same until one of the values that it read is another one. That may go over many blocks, calls and tables.
 * (c) 2026 Pascal Papara, GPL v2 or later */
#ifdef SH2_JIT
#define SH2_GHOST
#include <string.h>
#include "sh2.h"
#define CELLS 16
#define STEPS 120
static struct Spin { int n, level; struct { const u16 *at; u32 a; u16 was; } cell[CELLS]; } spins[2], *now; static int off;
static const u16 *place(Sh2 *s, u32 a) {
	uintptr_t d = s->map[a >> 16].rd; if (d) return (u16 *)(d + a);
	a &= 0xDFFFFFFF; if (a >= 0x4020 && a < 0x4030) return mars_comm + ((a & 15) >> 1); return NULL;
}
static u32 see(Sh2 *s, u32 a) {
	a &= ~1; const u16 *p = place(s, a);
	if (!p) {
		u32 i = a & 0xDFFFFFFF; if (i == 0x4000) p = &s->ctl;
		else if (!(i >= 0x4002 && i < 0x4012 || i >= 0x4030 && i < 0x403A || i >= 0x4100 && i < 0x410C || a >= 0xFFFFFF80 && a < 0xFFFFFFA0)) { off = 1; return 0; }
	}
	u32 v = p ? *p : sh2_r16(s, a) & 0xFFFF; if (a - s->pc < 1028) return v;      /* its constants */
	for (int i = 0; i < now->n; i++) if (now->cell[i].a == a) { if (now->cell[i].was != v) off = 1; return v; }
	if (now->n == CELLS) { off = 1; return 0; }
	now->cell[now->n].at = p; now->cell[now->n].a = a; now->cell[now->n++].was = v; return v;
}
static u32 ghost_r16(Sh2 *s, u32 a) { return see(s, a); }
static u32 ghost_r8(Sh2 *s, u32 a) { u32 v = see(s, a); return a & 1 ? v & 255 : v >> 8; }
static u32 ghost_r32(Sh2 *s, u32 a) { a &= ~3; u32 v = see(s, a) << 16; return v | see(s, a + 2); }
static void same(Sh2 *s, u32 a, u32 v, u32 mask) { const u16 *p = place(s, a & ~1); if (a == 0xFFFFFE92) return; if (!p || (a >> 24 & 31) == 4 || (*p ^ v) & mask) off = 1; }
static void ghost_w16(Sh2 *s, u32 a, u32 v) { same(s, a, v, 0xFFFF); }
static void ghost_w8(Sh2 *s, u32 a, u32 v) { same(s, a, a & 1 ? v : v << 8, a & 1 ? 0xFF : 0xFF00); }
static void ghost_w32(Sh2 *s, u32 a, u32 v) { a &= ~3; same(s, a, v >> 16, 0xFFFF); same(s, a + 2, v, 0xFFFF); }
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
	static Sh2 g; memcpy(&g, s, offsetof(Sh2, chip)); g.ctl = s->ctl; g.map = s->map; memcpy(g.dmac, s->dmac, sizeof g.dmac); g.dvsr = s->dvsr; g.left = 1 << 20; g.slice = g.left; g.asleep = 0;
	now = spins + id; now->n = 0; now->level = SH2_LEVEL(s); off = 0;
	for (int i = 0; i < STEPS && !off; i++) {
		ghost_step(&g); if (g.asleep) break; if ((int)SH2_LEVEL(&g) < now->level) now->level = SH2_LEVEL(&g);
		if (g.pc == s->pc && !memcmp(g.r, s->r, 19 * 4) && !((g.sr ^ s->sr) & ~0x300) && g.pr == s->pr && g.macl == s->macl && g.mach == s->mach && g.vbr == s->vbr) {
			if (off || s->level > now->level) return 0; tried[id][h].failed = 0; all[id].since = s->done; return 1;
		}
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
	struct Spin *p = spins + s->id; if (s->level > p->level) return 0;
	for (int i = 0; i < p->n; i++) if ((p->cell[i].at ? *p->cell[i].at : (u16)sh2_r16(s, p->cell[i].a)) != p->cell[i].was) return 0;
	return 1;
}
#else
#include "sh2.h"
int sh2_still(Sh2 *s) { return 0; }
#endif
