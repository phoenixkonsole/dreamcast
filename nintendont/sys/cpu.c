/* The main processor of the N64, a VR4300: interpreter, exceptions, time.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <math.h>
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
static void same_again(u32 ra, u32 sp) {
	static struct { u32 ra, sp, gap, sum; int count, vain, rest; u64 at; } w[8], *e; e = &w[(ra >> 2 ^ ra >> 5 ^ sp >> 3) & 7];
	if (e->rest && e->ra == ra) {                   /* not for others that share the place, and not for a thread that only counts */
		if (RAM32((ra - 32) & 0x7FFFFF) != 0x24040001) { e->rest--; return; }
	}
	u64 t = now(); u32 g = t - e->at < 30000 ? (u32)(t - e->at) : 0; e->at = t;
	if (e->ra != ra || e->sp != sp || !g || !SAME_GAP(g, e->gap)) { if (e->ra != ra) e->vain = e->rest = 0; e->ra = ra; e->sp = sp; e->gap = g; e->count = 0; return; }
	if (e->count < 3 && counts_idle(ra, t, g)) return;
	u32 sum = 0; const u32 *s = &RAM32(sp & 0x7FFFFF); for (int i = 1; i < 32; i++) if (i != 26 && i != 27) sum = (sum << 5 | sum >> 27) * 5 + cpu.lo[i]; for (int i = 0; i < 16; i++) sum = (sum << 5 | sum >> 27) * 5 + s[i];
	if (sum != e->sum) { e->sum = sum; e->count = 0; if (++e->vain > 100) { e->vain = 90; e->rest = 3000; } } else if (++e->count > 20 && cpu.left > 0) cpu.left = 0;
}
/* Programs that wait without the operating system knowing it: they ask for a message, get -1 and ask again. The function that
 * allows interrupts returns to "j end; v0 = -1" then. When the same questions come at the same distance again and again
 * nothing will change before the next event, and the time goes on to it. */
void cpu_no_message(void) {
	const u32 ra = cpu.lo[31], sp = cpu.lo[29]; if ((ra & 0xE0000003) != 0x80000000 || (ra & 0x1FFFFFFF) + 8 > rdram_size || (sp & 0xE0000003) != 0x80000000 || (sp & 0x1FFFFFFF) + 64 > rdram_size) return;
	u32 j = RAM32(ra & 0x7FFFFF); if (RAM32((ra + 4) & 0x7FFFFF) != 0x2402FFFF || ((j >> 16) != 0x1000 && (j >> 26) != 2)) { same_again(ra, sp); return; }
	static struct { u32 who; u64 at; } asked[8]; static u32 n, gap; static int period, count; u64 t = now(); u32 who = ra; const u32 *s = &RAM32(sp & 0x7FFFFF); for (int i = 0; i < 16; i++) who = (who ^ s[i]) * 0x9E3779B1u, who ^= who >> 15;
	int p = 1; while (p < 8 && asked[(n - p) & 7].who != who) p++;
	u32 g = p < 8 && t - asked[(n - p) & 7].at < 30000 ? (u32)(t - asked[(n - p) & 7].at) : 0; asked[n++ & 7] = (__typeof__(asked[0])){ who, t };
	if (g && p == period && SAME_GAP(g, gap)) count++; else count = 0;
	period = p; gap = g; if (count > 5 + p && cpu.left > 0) cpu.left = 0;
}
void cpu_reset(void) {
	memset(&cpu, 0, sizeof cpu);
	cpu.cop0[C0_STATUS] = 0x34000000; cpu.cop0[C0_PRID] = 0xB22; cpu.cop0[C0_CONFIG] = 0x7006E463; cpu.cop0[C0_RANDOM] = 31;
	cpu.wide = 1;
	for (int i = 0; i < EVENTS; i++) ev_at[i] = ~0ull;
	count_base = 0; count_value = 0;
	plan();
}

/* ---- the interpreter */
#define LO(r) cpu.lo[r]
#define HI(r) cpu.hi[r]
static inline s64 r64(int r) { return (s64)((u64)HI(r) << 32 | LO(r)); }
static inline void w64(int r, u64 v) { if (r) { LO(r) = (u32)v; HI(r) = (u32)(v >> 32); } }
static inline void w32(int r, u32 v) { if (r) { LO(r) = v; HI(r) = (u32)((s32)v >> 31); } }
static inline void lohi(s64 lo, s64 hi) { cpu.mlo = (u32)lo; cpu.mlo_hi = (u32)((u64)lo >> 32); cpu.mhi = (u32)hi; cpu.mhi_hi = (u32)((u64)hi >> 32); }

static inline int fr(void) { return cpu.cop0[C0_STATUS] >> 26 & 1; }
static inline u32 *fw(int n) { return fr() ? &FPR(cpu, n).w[0] : &FPR(cpu, n & 30).w[n & 1]; }
static inline float *fs(int n) { return (float *)fw(n); }
u32 cpu_float(int n) { return *fw(n); }                 /* the bits of a register of the FPU */
static inline double *fd(int n) { return &FPR(cpu, (fr() ? n : n & 30)).f; }
static inline u64 *fl(int n) { return &FPR(cpu, (fr() ? n : n & 30)).d; }

static s32 to_w_near(float a, int mode) {            /* the usual sizes, without doubles */
	s32 i = (s32)a; float d = a - (float)i;
	switch (mode) { case 0: if (d > .5f || (d == .5f && i & 1)) i++; else if (d < -.5f || (d == -.5f && i & 1)) i--; break; case 2: if (d > 0) i++; break; case 3: if (d < 0) i--; break; }
	return i;
}
static double rounded(double v) {
	switch (cpu.fcr31 & 3) { case 0: { double f = floor(v), d = v - f; return d > .5 || (d == .5 && fmod(f, 2) != 0) ? f + 1 : f; } case 1: return trunc(v); case 2: return ceil(v); default: return floor(v); }
}
static s32 to_w(double v) { return v >= 2147483648.0 || v != v ? 0x7FFFFFFF : v < -2147483648.0 ? (s32)0x80000000 : (s32)v; }
static s64 to_l(double v) { return v >= 9223372036854775808.0 || v != v ? 0x7FFFFFFFFFFFFFFFll : v < -9223372036854775808.0 ? (s64)0x8000000000000000ull : (s64)v; }
static int compare(double a, double b, int c) {
	int un = a != a || b != b;
	return ((c & 1) && un) || ((c & 2) && !un && a == b) || ((c & 4) && !un && a < b);
}
/* everything of the FPU except branches, loads and stores; also for the recompiler */
void cpu_fpu(u32 op) {
	int ft = op >> 16 & 31, f = op >> 11 & 31, d = op >> 6 & 31, fn = op & 63;
	switch (op >> 21 & 31) {
	case 0: w32(ft, *fw(f)); return;
	case 1: w64(ft, *fl(f)); return;
	case 2: w32(ft, f == 31 ? (cpu.fcr31 & ~0x800000u) | (cpu.fcc ? 0x800000 : 0) : f == 0 ? 0xB00 : 0); return;
	case 4: *fw(f) = LO(ft); return;
	case 5: *fl(f) = r64(ft); return;
	case 6: if (f == 31) { cpu.fcr31 = LO(ft) & 0x103FFFF; cpu.fcc = LO(ft) >> 23 & 1; } return;
	case 16: {
		float a = *fs(f), b = *fs(ft);
		if (fn >= 12 && a < 8388608.f && a > -8388608.f) {
			if (fn < 16) { *fw(d) = to_w_near(a, fn - 12); return; }
			if (fn == 36) { *fw(d) = to_w_near(a, cpu.fcr31 & 3); return; }
		}
		if (fn >= 48) { cpu.fcc = compare(a, b, fn); return; }
		switch (fn) {
		case 0: *fs(d) = a + b; return; case 1: *fs(d) = a - b; return; case 2: *fs(d) = a * b; return; case 3: *fs(d) = a / b; return;
		case 4: *fs(d) = sqrtf(a); return; case 5: *fw(d) = *fw(f) & 0x7FFFFFFF; return; case 6: *fw(d) = *fw(f); return; case 7: *fw(d) = *fw(f) ^ 0x80000000; return;
		case 8: *fl(d) = to_l(rint(a)); return; case 9: *fl(d) = to_l(trunc(a)); return; case 10: *fl(d) = to_l(ceil(a)); return; case 11: *fl(d) = to_l(floor(a)); return;
		case 12: { u32 k = cpu.fcr31; cpu.fcr31 &= ~3u; *fw(d) = to_w(rounded(a)); cpu.fcr31 = k; return; }
		case 13: *fw(d) = to_w(trunc(a)); return; case 14: *fw(d) = to_w(ceil(a)); return; case 15: *fw(d) = to_w(floor(a)); return;
		case 33: *fd(d) = a; return; case 36: *fw(d) = to_w(rounded(a)); return; case 37: *fl(d) = to_l(rounded(a)); return;
		}
		return;
	}
	case 17: {
		double a = *fd(f), b = *fd(ft);
		if (fn >= 48) { cpu.fcc = compare(a, b, fn); return; }
		switch (fn) {
		case 0: *fd(d) = a + b; return; case 1: *fd(d) = a - b; return; case 2: *fd(d) = a * b; return; case 3: *fd(d) = a / b; return;
		case 4: *fd(d) = sqrt(a); return; case 5: *fl(d) = *fl(f) & 0x7FFFFFFFFFFFFFFFull; return; case 6: *fl(d) = *fl(f); return; case 7: *fl(d) = *fl(f) ^ 0x8000000000000000ull; return;
		case 8: *fl(d) = to_l(rint(a)); return; case 9: *fl(d) = to_l(trunc(a)); return; case 10: *fl(d) = to_l(ceil(a)); return; case 11: *fl(d) = to_l(floor(a)); return;
		case 12: { u32 k = cpu.fcr31; cpu.fcr31 &= ~3u; *fw(d) = to_w(rounded(a)); cpu.fcr31 = k; return; }
		case 13: *fw(d) = to_w(trunc(a)); return; case 14: *fw(d) = to_w(ceil(a)); return; case 15: *fw(d) = to_w(floor(a)); return;
		case 32: *fs(d) = (float)a; return; case 36: *fw(d) = to_w(rounded(a)); return; case 37: *fl(d) = to_l(rounded(a)); return;
		}
		return;
	}
	case 20: if (fn == 32) *fs(d) = (float)(s32)*fw(f); else if (fn == 33) *fd(d) = (s32)*fw(f); return;
	case 21: if (fn == 32) *fs(d) = (float)(s64)*fl(f); else if (fn == 33) *fd(d) = (double)(s64)*fl(f); return;
	}
}

static void mult64(u64 a, u64 b, u64 *lo, u64 *hi) {
	u64 al = (u32)a, ah = a >> 32, bl = (u32)b, bh = b >> 32, p = al * bl, q = ah * bl + (p >> 32), r = al * bh + (u32)q;
	*lo = r << 32 | (u32)p; *hi = ah * bh + (q >> 32) + (r >> 32);
}

/* the instruction cache: programs say here that code has changed */
void cpu_cache(int op, u32 at) {
	/* by index: could be any code. A loop does that for the whole cache: once is enough */
	static u64 last; static u32 line; if (op == 0) { u32 l = at & 0x3FE0; if (l <= line || now() - last > 10000 || !last) { last = now() | 1; cpu_forget(1, 0); } line = l; }
	else if (op == 16 || op == 20) { u32 p = mem_phys(at, 0) & ~31u; if (!mem_fault()) cpu_forget(p, p + 32); }
}

#define EXC(code) do { cpu_exception(code, pc, delay, 0x180); goto next; } while (0)
#define BRANCH(cond, likely_) do { if (cond) { cpu.npc = pc + 4 + ((s32)(s16)op << 2); if (idle(op, pc)) cpu.left = 0; } else if (likely_) { cpu.pc = pc + 8; cpu.npc = pc + 12; } } while (0)
#define FAULT if (unlikely(mem_fault())) { cpu_exception(fault_code, pc, delay, fault_vector); goto next; }
extern int fault_code; extern u32 fault_vector;

/* a jump to itself with nothing to do: it waits for an interrupt */
static int idle(u32 op, u32 pc) { return (s16)op == -1 && mem_fetch(pc + 4) == 0; }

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
void cpu_interpret(int many) {
	while ((many-- > 0 && cpu.left > 0) || cpu.npc != cpu.pc + 4) {     /* never stops before a delay slot */
		u32 pc = cpu.pc; int delay = cpu.npc != pc + 4; u32 op = mem_fetch(pc);
		if (unlikely(mem_fault())) { cpu_exception(fault_code, pc, delay, fault_vector); cpu.left -= cpi; continue; }
		int rs = op >> 21 & 31, rt = op >> 16 & 31, rd = op >> 11 & 31, sa = op >> 6 & 31;
		s32 imm = (s16)op; u32 at = LO(rs) + imm;
		cpu.pc = cpu.npc; cpu.npc += 4;         /* a branch changes npc: behind it is the delay slot */
		cpu.left -= cpi; stats.instr++;
		switch (op >> 26) {
		case 0:
			switch (op & 63) {
			case 0: w32(rd, LO(rt) << sa); break;
			case 2: w32(rd, LO(rt) >> sa); break;
			case 3: w32(rd, (u32)(r64(rt) >> sa)); break;
			case 4: w32(rd, LO(rt) << (LO(rs) & 31)); break;
			case 6: w32(rd, LO(rt) >> (LO(rs) & 31)); break;
			case 7: w32(rd, (u32)(r64(rt) >> (LO(rs) & 31))); break;
			case 8: cpu.npc = LO(rs); break;
			case 9: { u32 t = LO(rs); w32(rd, pc + 8); cpu.npc = t; break; }
			case 12: EXC(8);
			case 13: EXC(9);
			case 15: break;
			case 16: w64(rd, (u64)cpu.mhi_hi << 32 | cpu.mhi); break;
			case 17: cpu.mhi = LO(rs); cpu.mhi_hi = HI(rs); break;
			case 18: w64(rd, (u64)cpu.mlo_hi << 32 | cpu.mlo); break;
			case 19: cpu.mlo = LO(rs); cpu.mlo_hi = HI(rs); break;
			case 20: w64(rd, (u64)r64(rt) << (LO(rs) & 63)); break;
			case 22: w64(rd, (u64)r64(rt) >> (LO(rs) & 63)); break;
			case 23: w64(rd, r64(rt) >> (LO(rs) & 63)); break;
			case 24: { s64 p = (s64)(s32)LO(rs) * (s32)LO(rt); lohi((s32)p, (s32)(p >> 32)); break; }
			case 25: { u64 p = (u64)LO(rs) * LO(rt); lohi((s32)p, (s32)(p >> 32)); break; }
			case 26: { s32 a = LO(rs), b = LO(rt); if (!b) lohi(a < 0 ? 1 : -1, a); else if (b == -1) lohi((s32)(0u - (u32)a), 0); else lohi(a / b, a % b); break; }
			case 27: { u32 a = LO(rs), b = LO(rt); if (!b) lohi(-1, (s32)a); else lohi((s32)(a / b), (s32)(a % b)); break; }
			case 28: { u64 l, h; s64 a = r64(rs), b = r64(rt); mult64(a, b, &l, &h); if (a < 0) h -= b; if (b < 0) h -= a; lohi(l, h); break; }
			case 29: { u64 l, h; mult64(r64(rs), r64(rt), &l, &h); lohi(l, h); break; }
			case 30: { s64 a = r64(rs), b = r64(rt); if (!b) lohi(a < 0 ? 1 : -1, a); else if (b == -1) lohi((s64)(0ull - (u64)a), 0); else lohi(a / b, a % b); break; }
			case 31: { u64 a = r64(rs), b = r64(rt); if (!b) lohi(-1, a); else lohi(a / b, a % b); break; }
			case 32: { s32 r; if (__builtin_add_overflow((s32)LO(rs), (s32)LO(rt), &r)) EXC(12); w32(rd, r); break; }
			case 33: w32(rd, LO(rs) + LO(rt)); break;
			case 34: { s32 r; if (__builtin_sub_overflow((s32)LO(rs), (s32)LO(rt), &r)) EXC(12); w32(rd, r); break; }
			case 35: w32(rd, LO(rs) - LO(rt)); break;
			case 36: w64(rd, r64(rs) & r64(rt)); break;
			case 37: w64(rd, r64(rs) | r64(rt)); break;
			case 38: w64(rd, r64(rs) ^ r64(rt)); break;
			case 39: w64(rd, ~(r64(rs) | r64(rt))); break;
			case 42: w32(rd, r64(rs) < r64(rt)); break;
			case 43: w32(rd, (u64)r64(rs) < (u64)r64(rt)); break;
			case 44: { s64 r; if (__builtin_add_overflow(r64(rs), r64(rt), &r)) EXC(12); w64(rd, r); break; }
			case 45: w64(rd, (u64)r64(rs) + r64(rt)); break;
			case 46: { s64 r; if (__builtin_sub_overflow(r64(rs), r64(rt), &r)) EXC(12); w64(rd, r); break; }
			case 47: w64(rd, (u64)r64(rs) - r64(rt)); break;
			case 48: if (r64(rs) >= r64(rt)) EXC(13); break;
			case 49: if ((u64)r64(rs) >= (u64)r64(rt)) EXC(13); break;
			case 50: if (r64(rs) < r64(rt)) EXC(13); break;
			case 51: if ((u64)r64(rs) < (u64)r64(rt)) EXC(13); break;
			case 52: if (r64(rs) == r64(rt)) EXC(13); break;
			case 54: if (r64(rs) != r64(rt)) EXC(13); break;
			case 56: w64(rd, (u64)r64(rt) << sa); break;
			case 58: w64(rd, (u64)r64(rt) >> sa); break;
			case 59: w64(rd, r64(rt) >> sa); break;
			case 60: w64(rd, (u64)r64(rt) << (sa + 32)); break;
			case 62: w64(rd, (u64)r64(rt) >> (sa + 32)); break;
			case 63: w64(rd, r64(rt) >> (sa + 32)); break;
			default: EXC(10);
			}
			break;
		case 1: {
			s64 v = r64(rs);
			if (rt & 16) w32(31, pc + 8);
			switch (rt & 15) {
			case 0: BRANCH(v < 0, 0); break; case 1: BRANCH(v >= 0, 0); break; case 2: BRANCH(v < 0, 1); break; case 3: BRANCH(v >= 0, 1); break;
			case 8: if (v >= imm) EXC(13); break; case 9: if ((u64)v >= (u64)(s64)imm) EXC(13); break;
			case 10: if (v < imm) EXC(13); break; case 11: if ((u64)v < (u64)(s64)imm) EXC(13); break;
			case 12: if (v == imm) EXC(13); break; case 14: if (v != imm) EXC(13); break;
			default: EXC(10);
			}
			break;
		}
		case 3: w32(31, pc + 8); /* fall through */
		case 2: cpu.npc = ((pc + 4) & 0xF0000000) | (op << 6 >> 4); if (cpu.npc == pc && mem_fetch(pc + 4) == 0) cpu.left = 0; break;
		case 4: BRANCH(r64(rs) == r64(rt), 0); break;
		case 5: BRANCH(r64(rs) != r64(rt), 0); break;
		case 6: BRANCH(r64(rs) <= 0, 0); break;
		case 7: BRANCH(r64(rs) > 0, 0); break;
		case 20: BRANCH(r64(rs) == r64(rt), 1); break;
		case 21: BRANCH(r64(rs) != r64(rt), 1); break;
		case 22: BRANCH(r64(rs) <= 0, 1); break;
		case 23: BRANCH(r64(rs) > 0, 1); break;
		case 8: { s32 r; if (__builtin_add_overflow((s32)LO(rs), imm, &r)) EXC(12); w32(rt, r); break; }
		case 9: w32(rt, at); break;
		case 10: w32(rt, r64(rs) < imm); break;
		case 11: w32(rt, (u64)r64(rs) < (u64)(s64)imm); break;
		case 12: w64(rt, r64(rs) & (u16)op); break;
		case 13: w64(rt, r64(rs) | (u16)op); break;
		case 14: w64(rt, r64(rs) ^ (u16)op); break;
		case 15: w32(rt, op << 16); break;
		case 24: { s64 r; if (__builtin_add_overflow(r64(rs), (s64)imm, &r)) EXC(12); w64(rt, r); break; }
		case 25: w64(rt, r64(rs) + imm); break;
		case 16:
			if (op & 1 << 25) switch (op & 63) {
				case 1: tlb_read(); break; case 2: tlb_write(cpu.cop0[C0_INDEX] & 31); break; case 6: tlb_write(cpu_mfc0(C0_RANDOM)); break; case 8: tlb_probe(); break;
				case 24:
					cpu.pc = cpu_eret(); cpu.npc = cpu.pc + 4; break;
			} else switch (rs) { case 0: w32(rt, cpu_mfc0(rd)); break; case 1: w64(rt, (s64)(s32)cpu_mfc0(rd)); break; case 4: case 5: cpu_mtc0(rd, LO(rt)); if (rd == C0_STATUS && LO(rt) & 1) cpu_no_message(); break; }
			break;
		case 17:
			if (!(cpu.cop0[C0_STATUS] & ST_CU1)) { cpu_exception(11, pc, delay, 0x180); cpu.cop0[C0_CAUSE] |= 1 << 28; goto next; }
			if (rs == 8) BRANCH((cpu.fcc != 0) == (rt & 1), rt & 2); else cpu_fpu(op);
			break;
		case 26: case 27: {                 /* ldl, ldr */
			u32 h, l; u64 m; h = mem_read(at & ~7, 2); FAULT l = mem_read((at & ~7) + 4, 2); FAULT
			m = (u64)h << 32 | l; int s = (at & 7) * 8;
			if (op >> 26 == 26) w64(rt, m << s | (s ? r64(rt) & ((1ull << s) - 1) : 0));
			else { s = 56 - s; w64(rt, m >> s | (s ? r64(rt) & ~(~0ull >> s) : 0)); }
			break;
		}
		case 32: { u32 v = mem_read(at, 0); FAULT w32(rt, (s8)v); break; }
		case 33: { if (at & 1) goto unaligned; u32 v = mem_read(at, 1); FAULT w32(rt, (s16)v); break; }
		case 34: { u32 v = mem_read(at & ~3, 2); FAULT int s = (at & 3) * 8; w32(rt, v << s | (s ? LO(rt) & ((1u << s) - 1) : 0)); break; }
		case 48: cpu.llbit = 1; /* fall through */
		case 35: { if (at & 3) goto unaligned; u32 v = mem_read(at, 2); FAULT w32(rt, v); break; }
		case 36: { u32 v = mem_read(at, 0); FAULT w32(rt, (u8)v); break; }
		case 37: { if (at & 1) goto unaligned; u32 v = mem_read(at, 1); FAULT w32(rt, (u16)v); break; }
		case 38: { u32 v = mem_read(at & ~3, 2); FAULT int s = 24 - (at & 3) * 8; w32(rt, v >> s | (s ? LO(rt) & ~(~0u >> s) : 0)); break; }
		case 39: { if (at & 3) goto unaligned; u32 v = mem_read(at, 2); FAULT w64(rt, v); break; }
		case 40: mem_write(at, LO(rt), 0); FAULT break;
		case 41: if (at & 1) goto unaligned; mem_write(at, LO(rt), 1); FAULT break;
		case 42: { int s = (at & 3) * 8; u32 v = s ? mem_read(at & ~3, 2) : 0; FAULT mem_write(at & ~3, LO(rt) >> s | (s ? v & ~(~0u >> s) : 0), 2); FAULT break; }
		case 43: if (at & 3) goto unaligned; mem_write(at, LO(rt), 2); FAULT break;
		case 44: case 45: {                 /* sdl, sdr */
			u32 a = at & ~7; u64 m = (u64)mem_read(a, 2) << 32; FAULT m |= mem_read(a + 4, 2); FAULT int s = (at & 7) * 8; u64 v = r64(rt);
			if (op >> 26 == 44) m = v >> s | (s ? m & ~(~0ull >> s) : 0); else { s = 56 - s; m = v << s | (s ? m & ((1ull << s) - 1) : 0); }
			mem_write(a, m >> 32, 2); FAULT mem_write(a + 4, (u32)m, 2); break;
		}
		case 46: { int s = 24 - (at & 3) * 8; u32 v = s ? mem_read(at & ~3, 2) : 0; FAULT mem_write(at & ~3, LO(rt) << s | (s ? v & ((1u << s) - 1) : 0), 2); FAULT break; }
		case 47: cpu_cache(rt, at); break;
		case 49: if (!(cpu.cop0[C0_STATUS] & ST_CU1)) { cpu_exception(11, pc, delay, 0x180); cpu.cop0[C0_CAUSE] |= 1 << 28; goto next; }
			{ if (at & 3) goto unaligned; u32 v = mem_read(at, 2); FAULT *fw(rt) = v; } break;
		case 57: if (!(cpu.cop0[C0_STATUS] & ST_CU1)) { cpu_exception(11, pc, delay, 0x180); cpu.cop0[C0_CAUSE] |= 1 << 28; goto next; }
			if (at & 3) goto unaligned; mem_write(at, *fw(rt), 2); FAULT break;
		case 53: if (!(cpu.cop0[C0_STATUS] & ST_CU1)) { cpu_exception(11, pc, delay, 0x180); cpu.cop0[C0_CAUSE] |= 1 << 28; goto next; }
			{ if (at & 7) goto unaligned; u32 h = mem_read(at, 2); FAULT u32 l = mem_read(at + 4, 2); FAULT *fl(rt) = (u64)h << 32 | l; } break;
		case 61: if (!(cpu.cop0[C0_STATUS] & ST_CU1)) { cpu_exception(11, pc, delay, 0x180); cpu.cop0[C0_CAUSE] |= 1 << 28; goto next; }
			{ if (at & 7) goto unaligned; u64 v = *fl(rt); mem_write(at, v >> 32, 2); FAULT mem_write(at + 4, (u32)v, 2); FAULT } break;
		case 52: cpu.llbit = 1; /* fall through */
		case 55: { if (at & 7) goto unaligned; u32 h = mem_read(at, 2); FAULT u32 l = mem_read(at + 4, 2); FAULT w64(rt, (u64)h << 32 | l); break; }
		case 56: if (cpu.llbit) { mem_write(at, LO(rt), 2); FAULT } w32(rt, cpu.llbit); break;
		case 60: if (cpu.llbit) { mem_write(at, HI(rt), 2); FAULT mem_write(at + 4, LO(rt), 2); } w32(rt, cpu.llbit); break;
		case 63: if (at & 7) goto unaligned; mem_write(at, HI(rt), 2); FAULT mem_write(at + 4, LO(rt), 2); FAULT break;
		case 18: break;
		default: EXC(10);
		unaligned: cpu.cop0[C0_BADV] = at; cpu_exception(op >> 26 >= 40 && op >> 26 != 48 && op >> 26 != 49 && op >> 26 != 52 && op >> 26 != 53 && op >> 26 != 55 ? 5 : 4, pc, delay, 0x180);
		}
	next:;
	}
}
