/* The main processor of the N64, a VR4300: exceptions, time, waiting (the instructions: interp.c).
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "n64.h"

Cpu cpu;
int pace;
u64 ev_at[EVENTS];
struct Stats stats;
static void nothing(u32 a, u32 b) { (void)a; (void)b; }
void (*cpu_forget)(u32, u32) = nothing;
extern void ev_do(int ev);

/* ---- time */
static u64 count_base; static u32 count_value;      /* Count was count_value at count_base */
static u32 count_now(void) { return count_value + (u32)((now() - count_base) >> 1); }
static void compare_plan(void) {
	u32 d = cpu.cop0[C0_COMPARE] - count_now();
	ev_at[EV_COMPARE] = now() + ((u64)(d ? d : 0xFFFFFFFFu) << 1);
}
static void plan(void) {
	u64 t = now(), first = t + 4000000;
	for (int i = 0; i < EVENTS; i++) if (ev_at[i] < first) first = ev_at[i];
	if (first < t) first = t;
	cpu.left = pace ? (s32)(((u32)(first - t) * 4 + pace + 3) / (u32)(pace + 4)) : (s32)(first - t); cpu.due = t + paced(cpu.left);
}
void cpu_pace(int p) { u64 t = now(); pace = p; cpu.due = t; cpu.left = 0; plan(); }
void ev_in(int ev, u32 cycles) { ev_at[ev] = now() + cycles; plan(); }
void ev_off(int ev) { ev_at[ev] = ~0ull; }
void cpu_soon(void) { u64 t = now(); cpu.due = t; cpu.left = 0; }
void cpu_events(void) {
	u64 t = now();
	for (int i = 0; i < EVENTS; i++) if (ev_at[i] <= t) {
		ev_at[i] = ~0ull;
		if (i == EV_COMPARE) { cpu.cop0[C0_CAUSE] |= 0x8000; ev_at[i] = t + (0xFFFFFFFFull << 1); } else ev_do(i);
	}
	plan();
	cpu_check();
}

/* ---- exceptions */
void cpu_exception(int code, u32 pc, int delay, u32 vector) {
	u32 *c = cpu.cop0;
	if (!(c[C0_STATUS] & ST_EXL)) {
		c[C0_EPC] = delay ? pc - 4 : pc;
		c[C0_CAUSE] = (c[C0_CAUSE] & 0x3FFFFF00) | (delay ? 0x80000000u : 0);
	} else vector = 0x180;
	c[C0_CAUSE] = (c[C0_CAUSE] & ~0x3000007Cu) | code << 2;
	c[C0_STATUS] |= ST_EXL;
	cpu.pc = 0x80000000 + vector; cpu.npc = cpu.pc + 4;
}
void cpu_check(void) {
	u32 s = cpu.cop0[C0_STATUS];
	if ((s & 7) == ST_IE && (s & cpu.cop0[C0_CAUSE] & 0xFF00) && cpu.npc == cpu.pc + 4) cpu_exception(0, cpu.pc, 0, 0x180);
}

u32 cpu_mfc0(int r) {
	switch (r) {
	case C0_COUNT: { mem_poll(1, 0, 100); return count_now(); }
	case C0_RANDOM: { u32 w = cpu.cop0[C0_WIRED] & 31; return w + (u32)(now() >> 1) % (32 - w); }
	default: return cpu.cop0[r];
	}
}
void cpu_mtc0(int r, u32 v) {
	u32 *c = cpu.cop0;
	switch (r) {
	case C0_COUNT: if (cpu.pc >> 12 == 0xA4000) v += 23500000;       /* the starter in the cartridge takes half a second on a real one, and there is a game that relies on it */
		count_value = v; count_base = now(); compare_plan(); plan(); break;
	case C0_COMPARE: c[r] = v; c[C0_CAUSE] &= ~0x8000u; compare_plan(); plan(); break;
	case C0_STATUS:
		c[r] = v & 0xFFF7FFFF; if ((v & 7) == 1 && v & c[C0_CAUSE] & 0xFF00) cpu_soon(); break;
	case C0_CAUSE: c[r] = (c[r] & ~0x300u) | (v & 0x300); cpu_soon(); break;
	case C0_RANDOM: case C0_BADV: case C0_PRID: break;
	case C0_WIRED: c[r] = v & 63; break;
	case C0_CONTEXT: c[r] = (c[r] & 0x7FFFF0) | (v & 0xFF800000); break;
	case C0_CONFIG: c[r] = (c[r] & ~0xF00800Fu) | (v & 0xF00800F); break;
	default: c[r] = v;
	}
}

/* the same distance as before: when the time is stretched by quarters, it can be off by one */
#define SAME_GAP(g, was) ((g) - (was) + (pace & 3 ? 1 : 0) <= (pace & 3 ? 2u : 0u))

/* A thread for idle times that counts its rounds, with interrupts off for each: jal, a0 = 1, load, + 1, store, jal, a0 = v0, and back.
 * The rounds until the next event are counted at once */
static int counts_idle(u32 ra, u64 t, u32 gap) {
	const u32 *p = &RAM32((ra - 36) & 0x7FFFFF); u32 b = p[9], to = b >> 26 == 2 ? (ra & 0xF0000000) | b << 6 >> 4 : b >> 16 == 0x1000 ? ra + 4 + ((s32)(s16)b << 2) : 0;
	if (to != ra - 36 || p[10] || p[0] >> 26 != 3 || p[7] != p[0] || p[1] != 0x24040001 || (p[8] != 0x00402021 && p[8] != 0x00402025) || p[4] >> 26 != 9 || (p[4] & 0xFFFF) != 1) return 0;
	u32 at = (p[2] << 16) + (s16)p[3]; if (p[2] >> 26 != 15 || p[5] >> 26 != 15 || p[3] >> 26 != 35 || p[6] >> 26 != 43 || at != (p[5] << 16) + (s16)p[6] || (at & 0xC0000003) != 0x80000000 || (at & 0x1FFFFFFF) >= rdram_size) return 0;
	if (cpu.left > 0 && cpu.due > t) { RAM32(at & 0x7FFFFF) += (u32)(cpu.due - t) / gap; cpu.left = 0; }
	return 1;
}
/* The same for a loop that takes a lock, looks at something and gives the lock back: interrupts are allowed at the same place,
 * with the same registers and the same stack after the same time, 20 times. Who counts has the number in one of them */
static int same_again(u32 ra, u32 sp) {            /* 1: it may be one */
	static struct { u32 ra, sp, gap, sum; int count, vain, rest; u64 at; } w[8], *e; e = &w[(ra >> 2 ^ ra >> 5 ^ sp >> 3) & 7];
	if (e->rest && e->ra == ra) {                   /* not for others that share the place, and not for a thread that only counts */
		if (RAM32((ra - 32) & 0x7FFFFF) != 0x24040001) { e->rest--; return 0; }
	}
	u64 t = now(); u32 g = t - e->at < 30000 ? (u32)(t - e->at) : 0; e->at = t;
	if (e->ra != ra || e->sp != sp || !g || !SAME_GAP(g, e->gap)) { if (e->ra != ra) e->vain = e->rest = 0; e->ra = ra; e->sp = sp; e->gap = g; e->count = 0; return 0; }
	if (e->count < 3 && counts_idle(ra, t, g)) return 1;
	u32 sum = 0; const u32 *s = &RAM32(sp & 0x7FFFFF); for (int i = 1; i < 32; i++) if (i != 26 && i != 27) sum = (sum << 5 | sum >> 27) * 5 + cpu.lo[i]; for (int i = 0; i < 16; i++) sum = (sum << 5 | sum >> 27) * 5 + s[i];
	if (sum != e->sum) { e->sum = sum; e->count = 0; if (++e->vain > 100) { e->vain = 90; e->rest = 3000; } } else if (++e->count > 20 && cpu.left > 0) cpu.left = 0;
	return 1;
}
/* Programs that wait without the operating system knowing it: they ask for a message, get -1 and ask again. The function that
 * allows interrupts returns to "j end; v0 = -1" then. When the same questions come at the same distance again and again
 * nothing will change before the next event, and the time goes on to it. */
static int no_message(u32 ra) {                     /* 1: it may be waiting */
	const u32 sp = cpu.lo[29]; if ((ra & 0xE0000003) != 0x80000000 || (ra & 0x1FFFFFFF) + 8 > rdram_size || (sp & 0xE0000003) != 0x80000000 || (sp & 0x1FFFFFFF) + 64 > rdram_size) return 0;
	u32 j = RAM32(ra & 0x7FFFFF); if (RAM32((ra + 4) & 0x7FFFFF) != 0x2402FFFF || ((j >> 16) != 0x1000 && (j >> 26) != 2)) return same_again(ra, sp);
	static struct { u32 who; u64 at; } asked[8]; static u32 n, gap; static int period, count; u64 t = now(); u32 who = ra; const u32 *s = &RAM32(sp & 0x7FFFFF); for (int i = 0; i < 16; i++) who = (who ^ s[i]) * 0x9E3779B1u, who ^= who >> 15;
	int p = 1; while (p < 8 && asked[(n - p) & 7].who != who) p++;
	u32 g = p < 8 && t - asked[(n - p) & 7].at < 30000 ? (u32)(t - asked[(n - p) & 7].at) : 0; asked[n++ & 7] = (__typeof__(asked[0])){ who, t };
	const int like = g && p == period && SAME_GAP(g, gap); if (like) count++; else count = 0;
	period = p; gap = g; if (count > 5 + p && cpu.left > 0) cpu.left = 0;
	return like;
}
/* A program that works comes here often, too: after 24 times in vain from one place the next ones from there are not looked at,
 * up to 100, and for half a millisecond at most: otherwise too much of a real wait is lost */
void cpu_no_message(void) {
	static struct { u32 ra; int vain; u32 since; } w[8]; const u32 ra = cpu.lo[31]; __typeof__(&w[0]) e = &w[(ra >> 2 ^ ra >> 5) & 7];
	if (e->ra == ra && e->vain < 0) { e->vain++; return; }
	if (e->ra != ra || !e->vain) { e->ra = ra; e->vain = 0; e->since = (u32)now(); }
	if (no_message(ra)) e->vain = 0; else if (++e->vain > 24) { u32 n = 24 * 46875 / ((u32)now() - e->since | 1); e->vain = n > 100 ? -100 : -(int)n; }
}
void cpu_reset(void) {
	memset(&cpu, 0, sizeof cpu);
	cpu.cop0[C0_STATUS] = 0x34000000; cpu.cop0[C0_PRID] = 0xB22; cpu.cop0[C0_CONFIG] = 0x7006E463; cpu.cop0[C0_RANDOM] = 31;
	cpu.wide = 1;
	for (int i = 0; i < EVENTS; i++) ev_at[i] = ~0ull;
	count_base = 0; count_value = 0;
	plan();
}

/* the instruction cache: programs say here that code has changed */
void cpu_cache(int op, u32 at) {
	/* by index: could be any code. A loop does that for the whole cache: once is enough */
	static u64 last; static u32 line; if (op == 0) { u32 l = at & 0x3FE0; if (l <= line || now() - last > 10000 || !last) { last = now() | 1; cpu_forget(1, 0); } line = l; }
	else if (op == 16 || op == 20) { u32 p = mem_phys(at, 0) & ~31u; if (!mem_fault()) cpu_forget(p, p + 32); }
}

/* Back from an exception. The thread for idle times of many games gives way to itself, again and again: when the same
 * place comes with the same registers after the same time, nothing happens until the next event */
u32 cpu_eret(void) {
	u32 *c = cpu.cop0, pc; if (c[C0_STATUS] & ST_ERL) { c[C0_STATUS] &= ~ST_ERL; pc = c[C0_ERROREPC]; } else { c[C0_STATUS] &= ~ST_EXL; pc = c[C0_EPC]; }
	cpu.llbit = 0; if ((c[C0_STATUS] & 7) == 1 && c[C0_STATUS] & c[C0_CAUSE] & 0xFF00) { cpu_soon(); return pc; }
	static u32 last_pc, last_sum, gap; static u64 last; static int same; u64 t = now(); u32 g = (u32)(t - last), sum = c[C0_STATUS]; last = t;
	if (pc == last_pc && SAME_GAP(g, gap) && g < 2000) {
		const u32 *r = cpu.lo; for (int i = 0; i < 32; i += 4) sum = (sum << 5 | sum >> 27) + (r[i] ^ r[i + 1] << 3 ^ r[i + 2] << 7 ^ r[i + 3] << 11);
		if (sum == last_sum) { if (++same > 6 && cpu.left > 0) { cpu.left = 0; last = now(); } } else same = 0;
		last_sum = sum;
	} else same = 0;
	last_pc = pc; gap = g; return pc;
}
