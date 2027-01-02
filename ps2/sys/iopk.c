/* The second processor of the PS2 for programs that games bring along: modules, mostly for sound and for reading along from the disc.
 * (c) 2027 Pascal Papara. GPL v3 or later.
 *
 * Its instructions are a part of those of the main processor. So the recompiler of that one translates them as well: a module is put to
 * 0x1C000000, where the memory of the second processor lies for the main one, and its threads are registers that are lent to the one
 * processor that is there. What modules import is native: an import is a SYSCALL with the number of the library and the function.
 * The modules of Sony for pads, memory cards and the sound processor are not run, iop.c is there for them: so the AICA plays. */
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include "iopk.h"
#define HZ 36864000u                        /* 8 cycles of the main processor are one here */
#define THREADS 64
#define OBJECTS 128
#define STUBS (IOP_AT + 0x100)
#define HEAP_FROM (IOP_AT + 0x4000)
#define HEAP_TO (IOP_AT + DATA_BUF - 0x1000)
#define IRQ_STACK (IOP_AT + 0x1F7FF0)
enum { X_RET = 0xFFFF, X_EXIT = 0xFFFE, X_STARTED = 0xFFFD, X_RPC = 0xFFFC, X_RPC_DONE = 0xFFFB };
enum { FREE_, DORMANT, READY, WAIT };
enum { W_NONE, W_SLEEP, W_DELAY, W_SEMA, W_EVENT, W_VBLANK, W_CD, W_TRANS, W_RPC, W_ASK };
typedef struct { u8 state, prio, first, wait, off, gone, suspended; u16 id; u32 seq, wakeups, func, stack, size, attr, option, gp, bits, mode, res; u64 when; u32 r[32], lo, hi, pc; } Thread;
static Thread th[THREADS]; static int me, in_irq, off, returned; static u32 seq; static int top = 1;                /* me: the thread in the registers; off: interrupts are */
int iop_mode;
static struct { u8 used, event; s32 count, first, most; u32 attr, option; } ob[OBJECTS];        /* semaphores and flags of events */
static struct Irq { u32 f, a, b, g; } irq[64]; static int nirq;
static struct { u64 when; u32 f, arg, g; } alarm_[32];
static struct { u8 used, on, source, scale; u32 compare, f, arg, g; u64 since, when; } timer[8];
static struct { u32 f, arg, g; u8 end; } vb[8]; static int vb_due;
static struct { u32 at, n; } mem[256]; static int nmem;         /* what is taken, in order */
static u32 exports[32]; static int nexports, modules;
static struct { u32 f, arg, g; } cmds[64], syscmds[32]; static u32 cmd_buf, sreg[32]; static int mail;
static struct { u32 w[16]; } pending[32]; static int npending;
static struct { u32 w[16], sd; u8 used; } run[THREADS];         /* the call a server works on, by thread */
static struct { u32 w[16]; int id, used, t; } starts[8];
static struct { int busy; u64 until; u32 f, g; int reason; } cd;
static struct { u64 until; int busy; u32 f, arg, g, back, back_g; } tr[2]; static struct { u32 from, size, mode; u64 since; u32 halves; int on; } blk[2];
static u32 servers[64]; static int nservers;
#define IM(a) ((void *)(mem_base + IOP_AT + ((a) & 0x1FFFFF)))
#define IW(a) (*(u32 *)IM((a) & ~3u))
#define A(n) cpu.lo[a0 + (n)]
static u32 stacked(int n) { return n < 4 ? A(n) : IW(cpu.lo[sp] + n * 4); }
static u32 from_ee(u32 a) { return a < 0x200000 ? a | IOP_AT : a; }

/* ---- memory */
u32 iop_alloc(int how, u32 n, u32 where) {          /* how 0: from below, 1: from above, 2: at a place */
	n = (n + 255) & ~255u; if (!n || nmem == 256) return 0; int k = -1; u32 at_ = 0, end = HEAP_FROM;
	for (int i = 0; i <= nmem; i++) {
		const u32 to = i < nmem ? mem[i].at : HEAP_TO; if (to >= end && to - end >= n) { if (how == 2) { if (where >= end && where + n <= to) { k = i; at_ = where; break; } } else { k = i; at_ = how ? to - n : end; if (!how) break; } }
		if (i < nmem) end = mem[i].at + mem[i].n;
	}
	if (k < 0) { if (talk) say("iop: no %u bytes", n); return 0; } memmove(mem + k + 1, mem + k, (nmem - k) * sizeof *mem); mem[k].at = at_; mem[k].n = n; nmem++; return at_;
}
int iop_free(u32 a) { a = from_ee(a); for (int i = 0; i < nmem; i++) if (mem[i].at == a) { memmove(mem + i, mem + i + 1, (--nmem - i) * sizeof *mem); return 0; } return -1; }
static u32 room(int all) { u32 end = HEAP_FROM, best = 0, sum = 0; for (int i = 0; i <= nmem; i++) { u32 n = (i < nmem ? mem[i].at : HEAP_TO) - end; if (n > best) best = n; sum += n; if (i < nmem) end = mem[i].at + mem[i].n; } return all ? sum : best; }

/* ---- threads */
static void save(void) { if (!me) return; Thread *t = &th[me]; memcpy(t->r, cpu.lo, 128); t->lo = cpu.mlo[0]; t->hi = cpu.mhi[0]; t->pc = cpu.pc; t->off = off; }
static void signs(void) { for (int i = 0; i < 32; i++) cpu.hi[i] = (u32)((s32)cpu.lo[i] >> 31); cpu.wide = 0; }
static void load(int k) { const Thread *t = &th[k]; memcpy(cpu.lo, t->r, 128); cpu.mlo[0] = t->lo; cpu.mlo[1] = (s32)t->lo >> 31; cpu.mhi[0] = t->hi; cpu.mhi[1] = (s32)t->hi >> 31; cpu.pc = t->pc; signs(); off = t->off; me = k; }
static int best(void) { int b = 0; for (int i = 1; i < top; i++) if (th[i].state == READY && !th[i].suspended && (!b || th[i].prio < th[b].prio || (th[i].prio == th[b].prio && (s32)(th[i].seq - th[b].seq) < 0))) b = i; return b; }
static void result(int t, s32 v) { if (t == me) set32(v0, v); else th[t].r[v0] = v; }
static void wake(int t, s32 v) { th[t].state = READY; th[t].wait = W_NONE; th[t].seq = ++seq; result(t, v); }
static void choose(void) {                          /* after a call: may another one run? */
	if (in_irq || (me && off && th[me].state == READY)) return; const int b = best();
	if (me && th[me].state == READY && !th[me].suspended && (!b || th[me].prio <= th[b].prio)) return;
	if (b == me) return; save(); if (b) load(b); else { me = 0; cpu.left = 0; }
}
static int block(int why, u32 id) { if (!me || in_irq) return 0; th[me].state = WAIT; th[me].wait = why; th[me].id = id; th[me].when = ~0ull; return 1; }
static int good(u32 t) { return t > 0 && t < THREADS && th[t].state != FREE_; }
static int thread_new(u32 f, u32 size, int prio, u32 attr, u32 option, u32 g) {
	int t = 1; while (t < THREADS && th[t].state != FREE_) t++; if (t == THREADS) return -400; if (t >= top) top = t + 1; memset(&th[t], 0, sizeof th[t]);
	if (size < 0x400) size = 0x400; size = (size + 255) & ~255u; if (!(th[t].stack = iop_alloc(1, size, 0))) return -400;
	th[t].state = DORMANT; th[t].size = size; th[t].func = f; th[t].prio = th[t].first = prio; th[t].attr = attr; th[t].option = option; th[t].gp = g; return t;
}
static void thread_start(int t) {
	Thread *h = &th[t]; memset(h->r, 0, sizeof h->r); h->pc = h->func; h->r[gp] = h->gp; h->r[sp] = h->stack + h->size - 0x40; h->r[ra] = STUBS + 8; h->prio = h->first; h->wakeups = 0; h->off = 0; h->wait = W_NONE; h->suspended = 0; h->state = READY; h->seq = ++seq;
}
static void thread_end(int t, int gone) { th[t].state = DORMANT; th[t].wait = W_NONE; if (gone) { iop_free(th[t].stack); th[t].state = FREE_; } }
static u64 cycles_of(u32 usec) { return (u64)usec * 294912 / 1000; }
static void status_of(int t, u32 p) { const Thread *h = &th[t]; u32 *q = &IW(p); memset(q, 0, 56); q[0] = h->attr; q[1] = h->option; q[2] = t == me ? 1 : h->state == READY ? 2 : h->state == WAIT ? 4 : 16; if (h->suspended) q[2] |= 8; q[3] = h->func; q[4] = h->stack; q[5] = h->size; q[6] = h->gp; q[7] = h->first; q[8] = h->prio; q[9] = h->wait == W_SEMA ? 3 : h->wait == W_EVENT ? 4 : h->wait == W_DELAY ? 2 : h->wait ? 1 : 0; q[10] = h->id; q[11] = h->wakeups; }

/* ---- semaphores, events */
static int object(int event, u32 attr, u32 option, s32 first, s32 most) { int i = 1; while (i < OBJECTS && ob[i].used) i++; if (i == OBJECTS) return -400; ob[i].used = 1; ob[i].event = event; ob[i].attr = attr; ob[i].option = option; ob[i].count = ob[i].first = first; ob[i].most = most; return i; }
static int is(u32 i, int event) { return i && i < OBJECTS && ob[i].used && ob[i].event == event; }
static int waiting(int why, u32 id) { int b = 0; for (int i = 1; i < top; i++) if (th[i].state == WAIT && th[i].wait == why && th[i].id == id && (!b || (s32)(th[i].seq - th[b].seq) < 0)) b = i; return b; }
static int object_end(u32 i, int event) { if (!is(i, event)) return event ? -409 : -408; int t; while ((t = waiting(event ? W_EVENT : W_SEMA, i))) wake(t, -425); ob[i].used = 0; return 0; }
static int sema_signal(u32 i) { if (!is(i, 0)) return -408; int t = waiting(W_SEMA, i); if (t) wake(t, 0); else if (ob[i].count < ob[i].most) ob[i].count++; else return -420; return 0; }
static int met(u32 have, u32 bits, u32 mode) { return mode & 1 ? have & bits : (have & bits) == bits; }
static int event_set(u32 i, u32 bits) {
	if (!is(i, 1)) return -409; ob[i].count |= bits;
	for (int t = 1; t < top; t++) if (th[t].state == WAIT && th[t].wait == W_EVENT && th[t].id == i && met(ob[i].count, th[t].bits, th[t].mode)) { if (th[t].res) IW(th[t].res) = ob[i].count; if (th[t].mode & 0x10) ob[i].count = 0; wake(t, 0); }
	return 0;
}

/* ---- interrupts: functions of modules that are called between the instructions of the threads */
static void raise_(u32 f, u32 a, u32 b, u32 g) { if (f && nirq < 64) irq[nirq++] = (struct Irq){ f, a, b, g }; }
void machine_slice(void);
static u32 handler(u32 f, u32 a, u32 b, u32 g) {
	save(); me = 0; in_irq = 1; returned = 0; memset(cpu.lo, 0, 128); cpu.lo[a0] = a; cpu.lo[a1] = b; cpu.lo[gp] = g; cpu.lo[sp] = IRQ_STACK - 64; cpu.lo[ra] = STUBS; cpu.pc = f; signs();
	u64 end = now() + EE_HZ; while (!returned && !machine_over) { machine_slice(); if (now() > end) { say("iop: the handler %08X does not come back (%08X)", f, cpu.pc); break; } } in_irq = returned = 0; return cpu.lo[v0];
}
static void times(void) {                           /* what has become due */
	const u64 t = now();
	for (int i = 1; i < top; i++) if (th[i].state == WAIT && th[i].when <= t) wake(i, 0);
	if (cd.busy && cd.until <= t) { cd.busy = 0; int w; while ((w = waiting(W_CD, 0))) wake(w, 0); raise_(cd.f, cd.reason, 0, cd.g); }
	for (int c = 0; c < 2; c++) {
		if (tr[c].busy && tr[c].until <= t) { tr[c].busy = 0; int w; while ((w = waiting(W_TRANS, c))) wake(w, 1); raise_(tr[c].f, c, tr[c].arg, tr[c].g); raise_(tr[c].back, 0, 0, tr[c].back_g); }
		if (blk[c].on) { const u32 n = (u32)((t - blk[c].since) * 48000 / EE_HZ * 4 / (blk[c].size / 2)); if (n != blk[c].halves) { const int once = !(blk[c].mode & 0x10); if (once && n < 2) { blk[c].halves = n; continue; } if (n - blk[c].halves > 2) blk[c].halves = n - 1; blk[c].halves++; if (once) blk[c].on = 0; raise_(tr[c].f, c, tr[c].arg, tr[c].g); raise_(tr[c].back, 0, 0, tr[c].back_g); } }
	}
}
static void timer_set(int i, u32 ticks) { static const u32 hz[5] = { HZ, HZ, 13500000, HZ, 15734 }; u64 n = (u64)(ticks ? ticks : 1) * (timer[i].scale ? timer[i].scale : 1) * EE_HZ / hz[timer[i].source & 4 ? 4 : timer[i].source & 3]; if (timer[i].when + EE_HZ / 20 < now()) timer[i].when = now(); timer[i].when += n; }
static void handlers(void) {
	times(); if (off && me) return; if (me && th[me].off) return;
	for (int i = 1; i < top; i++) if (th[i].state == READY && th[i].off) return;       /* one that was interrupted here does not want to be */
	while (nirq) { struct Irq q = irq[0]; memmove(irq, irq + 1, --nirq * sizeof *irq); handler(q.f, q.a, q.b, q.g); }
	if (vb_due) { vb_due = 0; for (int i = 0; i < 8; i++) if (vb[i].f && !handler(vb[i].f, vb[i].arg, 0, vb[i].g)) vb[i].f = 0; }
	for (int i = 0; i < 32; i++) if (alarm_[i].f && alarm_[i].when <= now()) { const u32 f = alarm_[i].f, arg = alarm_[i].arg, g = alarm_[i].g; const u64 w = alarm_[i].when; alarm_[i].f = 0; const u32 r = handler(f, arg, 0, g); if (r) { int k = 0; while (k < 32 && alarm_[k].f) k++; if (k < 32) { alarm_[k].f = f; alarm_[k].arg = arg; alarm_[k].g = g; alarm_[k].when = w + (u64)r * 8; if (alarm_[k].when < now()) alarm_[k].when = now() + 8 * 100; } } }
	for (int i = 1; i < 8; i++) if (timer[i].on && timer[i].f && timer[i].when <= now()) { const u32 r = handler(timer[i].f, timer[i].arg, 0, timer[i].g); if (!r) timer[i].on = 0; else if (timer[i].on) { timer[i].compare = r; timer_set(i, r); } }
}
int iop_busy(void) { return modules && (nirq || vb_due || best()); }
u64 iop_due(void) {
	u64 b = ~0ull; if (!modules) return b; if (iop_busy()) return now();
#define MIN(x) { const u64 v_ = x; if (v_ < b) b = v_; }
	for (int i = 1; i < top; i++) if (th[i].state == WAIT) MIN(th[i].when)
	for (int i = 0; i < 32; i++) if (alarm_[i].f) MIN(alarm_[i].when)
	for (int i = 1; i < 8; i++) if (timer[i].on && timer[i].f) MIN(timer[i].when)
	if (cd.busy) MIN(cd.until)
	for (int c = 0; c < 2; c++) { if (tr[c].busy) MIN(tr[c].until) if (blk[c].on) MIN(blk[c].since + (u64)(blk[c].halves + 1) * (blk[c].size / 8) * EE_HZ / 48000 + 9000) }
	return b;
}
/* a while of the second processor, in the place of the main one */
void iop_run(void) {
	if (!modules || (iop_due() > now())) return;
	static Cpu kept; memcpy(&kept, &cpu, sizeof cpu); iop_mode = 1; me = 0; const u64 end = now() + EE_HZ / 1000;
	do { handlers(); const int b = best(); if (!b) break; if (b != me) { save(); load(b); } machine_slice(); save(); me = 0; } while (now() < end && !machine_over);
	memcpy(&cpu, &kept, sizeof cpu); iop_mode = 0;
}

/* ---- text */
static int format(char *o, int n, const char *f, int k) {       /* k: the number of the argument after it */
	char *p = o, *e = o + n - 1, one[32], t[64];
	while (*f && p < e) {
		if (*f != '%') { *p++ = *f++; continue; } int m = 0; one[m++] = *f++; while (*f && strchr("-+ #0123456789.*", *f) && m < 24) { if (*f == '*') { m += snprintf(one + m, 28 - m, "%d", (int)stacked(k++)); f++; } else one[m++] = *f++; } while (*f == 'l' || *f == 'h') f++;
		const char c = *f; if (!c) break; f++; one[m++] = c; one[m] = 0; if (c == '%') { *p++ = '%'; continue; } const u32 v = stacked(k++);
		if (c == 's') { const char *s = v ? (const char *)IM(v) : "(null)"; p += snprintf(p, e - p, one, s); if (p > e) p = e; continue; }
		if (strchr("diuxXcop", c)) { if (c == 'p') strcpy(one, "%08x"); snprintf(t, sizeof t, one, v); for (char *s = t; *s && p < e; ) *p++ = *s++; }
	}
	*p = 0; return p - o;
}
static u8 kind_of(int c) { return c >= 'A' && c <= 'Z' ? 1 | (c <= 'F' ? 0x40 : 0) : c >= 'a' && c <= 'z' ? 2 | (c <= 'f' ? 0x40 : 0) : c >= '0' && c <= '9' ? 4 : c == ' ' ? 0x88 : c >= 9 && c <= 13 ? 8 : c < 32 || c == 127 ? 32 : 16; }

/* ---- what the libraries do. NULL: not known. The numbers are those of the tables of exports */
static const struct { const char *name; u64 has; } libs[] = {
#define F(n) (1ull << (n))
#define TO(a, b) ((~0ull >> (63 - (b))) & (~0ull << (a)))
	{ "thbase", TO(4, 47) }, { "thsemap", TO(4, 12) }, { "thevent", TO(4, 14) }, { "intrman", TO(4, 9) | F(17) | F(18) | F(23) }, { "sysmem", TO(4, 10) | F(14) }, { "loadcore", TO(4, 12) }, { "stdio", F(4) | F(5) | F(6) | F(7) },
	{ "sysclib", TO(6, 14) | TO(16, 17) | TO(19, 23) | TO(25, 30) | F(32) | F(34) | F(36) | F(38) }, { "sifman", TO(4, 8) | F(29) | F(32) }, { "sifcmd", TO(4, 18) | TO(19, 25) | F(32) }, { "ioman", TO(4, 8) | TO(20, 21) }, { "cdvdman", ~0ull }, { "libsd", TO(4, 33) },
	{ "vblank", TO(4, 9) }, { "timrman", F(4) | F(6) | TO(20, 24) }, { "modload", 0 }, { "heaplib", 0 } };
#define LIBS (int)(sizeof libs / sizeof *libs)
enum { L_THREAD, L_SEMA, L_EVENT, L_INTR, L_MEM, L_CORE, L_STDIO, L_C, L_SIF, L_CMD, L_IO, L_CD, L_SD, L_VBLANK, L_TIMER };

static u32 threads_call(int f) {
	const u32 a = A(0), b = A(1);
	switch (f) {
	case 4: { const u32 *p = &IW(a); return thread_new(p[2], p[3], p[4], p[0], p[1], cpu.lo[gp]); }
	case 5: if (!good(a) || th[a].state != DORMANT) return -415; thread_end(a, 1); return 0;
	case 6: case 7: if (!good(a) || th[a].state != DORMANT) return -414; thread_start(a); if (f == 6) th[a].r[a0] = b; else { const u32 n = b, s = A(2), to = (th[a].r[sp] - n - 64) & ~15u; memcpy(IM(to + 32), IM(s), n); th[a].r[a0] = n; th[a].r[a1] = to + 32; th[a].r[sp] = to; } return 0;
	case 8: case 9: if (me) { const int t = me; save(); thread_end(t, f == 9); me = 0; cpu.left = 0; } return 0;
	case 10: case 11: if (!good(a) || th[a].state == DORMANT) return -407; thread_end(a, 0); return 0;
	case 12: case 13: return 0;
	case 14: case 15: { const int t = a ? (int)a : me; if (!good(t)) return -407; th[t].prio = b ? b : th[me].prio; return 0; }
	case 16: case 17: { const int p = a || !me ? (int)a : th[me].prio; int t = me && th[me].prio == p ? me : 0; if (!t) for (int i = 1; i < top; i++) if (th[i].state == READY && th[i].prio == p && (!t || (s32)(th[i].seq - th[t].seq) < 0)) t = i; if (t) th[t].seq = ++seq; if (t == me && !in_irq) { set32(v0, 0); save(); me = 0; const int n = best(); if (n) load(n); return cpu.lo[v0]; } return 0; }
	case 18: case 19: if (!good(a) || th[a].state != WAIT) return -416; wake(a, -418); return 0;
	case 20: return in_irq ? (u32)-100 : (u32)me; case 21: return 0x400; case 46: return 0x400;
	case 22: case 23: { const int t = a ? (int)a : me; if (!good(t)) return -407; status_of(t, b); return 0; }
	case 24: if (!me) return -100; if (th[me].wakeups) { th[me].wakeups--; return 0; } block(W_SLEEP, 0); return 0;
	case 25: case 26: if (!good(a)) return -407; if (th[a].state == DORMANT) return -413; if (th[a].state == WAIT && (th[a].wait == W_SLEEP || th[a].wait == W_RPC)) wake(a, 0); else th[a].wakeups++; return 0;
	case 27: case 28: { const int t = a ? (int)a : me; if (!good(t)) return -407; u32 n = th[t].wakeups; th[t].wakeups = 0; return n; }
	case 29: case 30: if (!good(a)) return -407; th[a].suspended = 1; return 0; case 31: case 32: if (!good(a)) return -407; th[a].suspended = 0; return 0;
	case 33: if (block(W_DELAY, 0)) th[me].when = now() + cycles_of(a < 200 ? 200 : a);       /* threads that wait for 0 would keep everything for themselves */ return 0;
	case 34: { const u64 t = now() / 8; (&IW(a))[0] = (u32)t; (&IW(a))[1] = (u32)(t >> 32); return 0; }
	case 35: case 36: { int i = 0; while (i < 32 && alarm_[i].f) i++; if (i == 32) return -400; alarm_[i].f = b; alarm_[i].arg = A(2); alarm_[i].g = cpu.lo[gp]; alarm_[i].when = now() + ((u64)(&IW(a))[1] << 32 | (&IW(a))[0]) * 8; return 0; }
	case 37: case 38: for (int i = 0; i < 32; i++) if (alarm_[i].f == a && alarm_[i].arg == b) { alarm_[i].f = 0; return 0; } return -105;
	case 39: { const u64 t = (u64)a * (HZ / 1000) / 1000; (&IW(b))[0] = (u32)t; (&IW(b))[1] = (u32)(t >> 32); return 0; }
	case 40: { const u64 t = ((u64)(&IW(a))[1] << 32 | (&IW(a))[0]) * 1000 / (HZ / 1000); if (b) IW(b) = (u32)(t / 1000000); if (A(2)) IW(A(2)) = (u32)(t % 1000000); return 0; }
	case 42: return me ? th[me].prio : 0; case 43: return (u32)(now() / 8);
	}
	return 0;
}
static u32 objects_call(int lib, int f) {
	const u32 a = A(0), b = A(1);
	if (lib == L_SEMA) switch (f) {
		case 4: { const u32 *p = &IW(a); return object(0, p[0], p[1], p[2], p[3]); } case 5: return object_end(a, 0);
		case 6: case 7: return sema_signal(a);
		case 8: case 9: case 10: if (!is(a, 0)) return -408; if (ob[a].count > 0) { ob[a].count--; return 0; } if (f != 8) return -419; block(W_SEMA, a); return 0;
		default: { if (!is(a, 0)) return -408; u32 *q = &IW(b); q[0] = ob[a].attr; q[1] = ob[a].option; q[2] = ob[a].first; q[3] = ob[a].most; q[4] = ob[a].count; q[5] = 0; for (int i = 1; i < THREADS; i++) q[5] += th[i].state == WAIT && th[i].wait == W_SEMA && th[i].id == a; return 0; }
	}
	switch (f) {
	case 4: { const u32 *p = &IW(a); return object(1, p[0], p[1], p[2], 0); } case 5: return object_end(a, 1);
	case 6: case 7: return event_set(a, b); case 8: case 9: if (!is(a, 1)) return -409; ob[a].count &= b; return 0;
	case 10: case 11: case 12: if (!is(a, 1)) return -409; if (met(ob[a].count, b, A(2))) { if (A(3)) IW(A(3)) = ob[a].count; if (A(2) & 0x10) ob[a].count = 0; return 0; } if (f != 10) return -421; if (block(W_EVENT, a)) { th[me].bits = b; th[me].mode = A(2); th[me].res = A(3); } return 0;
	default: { if (!is(a, 1)) return -409; u32 *q = &IW(b); memset(q, 0, 24); q[0] = ob[a].attr; q[1] = ob[a].option; q[2] = ob[a].first; q[3] = ob[a].count; return 0; }
	}
}
static u32 c_call(int f) {
	const u32 a = A(0), b = A(1), c = A(2); char *s = IM(a), *t = IM(b), *r;
#define BACK(p) ((p) ? a + (u32)((p) - s) : 0)
	switch (f) {
	case 6: return a >= 'a' && a <= 'z' ? a - 32 : a; case 7: return a >= 'A' && a <= 'Z' ? a + 32 : a; case 8: return kind_of(a & 255); case 9: return 0;
	case 10: r = memchr(s, b & 255, c); return BACK(r); case 11: return memcmp(s, t, c); case 12: case 13: memmove(s, t, c); return a; case 14: memset(s, b, c); return a;
	case 16: memmove(t, s, c); return 0; case 17: memset(s, 0, b); return 0; case 19: return format(s, 1024, t, 2);
	case 20: strcat(s, t); return a; case 21: case 25: r = strchr(s, b); return BACK(r); case 22: return strcmp(s, t); case 23: strcpy(s, t); return a; case 26: case 32: r = strrchr(s, b); return BACK(r); case 27: return strlen(s);
	case 28: strncat(s, t, c); return a; case 29: return strncmp(s, t, c); case 30: strncpy(s, t, c); return a; case 34: r = strstr(s, t); return BACK(r);
	case 36: case 38: { char *e; u32 v = f == 36 ? (u32)strtol(s, &e, c) : (u32)strtoul(s, &e, c); if (b) IW(b) = BACK(e); return v; }
	}
	return 0;
}

/* ---- packets and calls between the processors */
static void rpc_wake(u32 qd) { const int t = IW(qd); if (good(t) && th[t].state == WAIT && (th[t].wait == W_RPC || th[t].wait == W_SLEEP)) wake(t, 0); else if (good(t)) th[t].wakeups++; }
static u32 sif_call(int f) {
	if (f == 7 || f == 32) {
		static u32 id; const u32 *e = &IW(A(0)); for (u32 i = 0; i < A(1) && i < 32; i++, e += 4) iop_to_ee(e[1], IM(e[0]), e[2]);
		if (f == 32 && A(2)) raise_(A(2), A(3), 0, cpu.lo[gp]); return ++id & 0xFFFF ? id & 0xFFFF : 1;
	}
	return f == 8 ? (u32)-1 : f == 29 ? 1 : 0;
}
static int server_of(u32 sid) { for (int i = 0; i < nservers; i++) if (IW(servers[i]) == sid) return i; return -1; }
static struct { u32 cd, g; } asks[8];
static u32 cmd_call(int f) {
	const u32 a = A(0), b = A(1);
	switch (f) {
	case 6: return a < 32 ? sreg[a] : 0; case 7: if (a < 32) sreg[a] = b; return 0;
	case 8: cmd_buf = a; return 0; case 9: return 0;
	case 10: case 11: { const u32 k = a & 0x7FFFFFFF; if (a >> 31 ? k >= 32 : k >= 64) { say("iop: packet %08X", a); return 0; } u32 *p = a >> 31 ? &syscmds[k].f : &cmds[k].f; p[0] = f == 10 ? b : 0; p[1] = A(2); p[2] = cpu.lo[gp]; return 0; }
	case 12: case 13: case 32: {
		const u32 n = A(2) < MAIL * 4 ? A(2) : MAIL * 4, size = stacked(5); if (size) iop_to_ee(stacked(4), IM(A(3)), size);
		u32 *w = iop_packet(a, (n + 3) / 4); memcpy(w + 3, &IW(b) + 3, n > 12 ? n - 12 : 0); w[0] = n | size << 8; w[1] = size ? stacked(4) : 0; w[2] = a; iop_soon(600); return 1; }
	case 17: { u32 *s = &IW(a); memset(s, 0, 68); s[0] = b; s[1] = A(2); s[2] = A(3); s[4] = stacked(4); s[5] = stacked(5); s[16] = stacked(6); if (server_of(b) >= 0) servers[server_of(b)] = a; else if (nservers < 64) servers[nservers++] = a; if (talk) say("iop: server %08X", b); return 0; }
	case 15: case 16: {                             /* modules ask servers of the main processor. 0 packet  12 mode  20 buffers  28 what runs then  36 server */
		u32 *c = &IW(a); int k = 0; while (k < 8 && asks[k].cd) k++; if (k == 8) return -1; const u32 mode = A(2); u32 *w = iop_packet(0x80000000 | (f == 15 ? 9 : 10), 16); w[4] = 1; w[5] = a; w[6] = 1; w[7] = a;
		if (f == 15) { memset(c, 0, 40); w[8] = b; } else { const u32 n = stacked(4); if (n) iop_to_ee(c[5], IM(A(3)), n); c[7] = stacked(7); c[8] = stacked(8); w[8] = b; w[9] = n; w[10] = stacked(5); w[11] = stacked(6); w[12] = 1; w[13] = c[9]; }
		asks[k].cd = a; asks[k].g = cpu.lo[gp]; iop_soon(600); if (!(mode & 1)) block(W_ASK, k); return 0; }
	case 18: for (int k = 0; k < 8; k++) if (asks[k].cd == a) return 1; return 0;
	case 19: { u32 *q = &IW(a); memset(q, 0, 24); q[0] = b; return 0; }
	case 20: for (int i = 0; i < npending; i++) if (IW(pending[i].w[13] + 64) == a) return pending[i].w[13]; return 0;
	case 22: cpu.lo[s0] = cpu.hi[s0] = 0; set32(s0, a); set32(sp, cpu.lo[sp] - 32); cpu.pc = STUBS + 24; return 0;
	case 23: { u8 *s = at(b); if (s) memcpy(IM(A(2)), s, A(3)); return 0; }
	case 24: for (int i = 0; i < nservers; i++) if (servers[i] == a) { servers[i] = servers[--nservers]; return a; } return 0;
	}
	return 0;
}
#ifdef TRACE
static void words_of(const char *what, u32 a, u32 n) { static int c; if (!getenv("RPCT") || c > 400) return; c++; fprintf(stderr, "RPC %s %u:", what, n); const u32 *p = &IW(a); int k = 0; for (u32 i = 0; i < n / 4 && k < 40; i++) if (p[i]) { fprintf(stderr, " %x=%x", i * 4, p[i]); k++; } fputc('\n', stderr); }
#else
#define words_of(a, b, c)
#endif
static void rpc_next(void) {                        /* in the loop of a server, the queue is in s0 */
	const u32 qd = cpu.lo[s0]; cpu.pc = STUBS + 24;
	for (int i = 0; i < npending; i++) if (IW(pending[i].w[13] + 64) == qd) {
		const u32 *w = pending[i].w, *s = &IW(w[13]); memcpy(run[me].w, w, 64); run[me].sd = w[13]; run[me].used = 1; npending--; memmove(pending + i, pending + i + 1, (npending - i) * sizeof *pending);
		words_of("ask", s[2], run[me].w[9]); set32(a0, run[me].w[8]); set32(a1, s[2]); set32(a2, run[me].w[9]); set32(ra, STUBS + 32); cpu.pc = s[1]; return;
	}
	if (th[me].wakeups) { th[me].wakeups = 0; } block(W_RPC, 0);
}
static void rpc_done(void) { const u32 *w = run[me].w, r = cpu.lo[v0]; if (r) words_of("answer", r, w[11]); if (r && w[10] && w[11]) iop_to_ee(w[10], IM(r), w[11]); run[me].used = 0; iop_answer(w, 0x8000000A, 0, 0, 0); iop_when_idle(); cpu.pc = STUBS + 24; }
int iopk_answered(const u32 *w) {
	for (int k = 0; k < 8; k++) if (asks[k].cd && asks[k].cd == w[7]) {
		u32 *c = &IW(w[7]); asks[k].cd = 0; if (w[8] == 0x80000009) { c[9] = w[9]; c[5] = w[10]; c[6] = w[11]; } else raise_(c[7], c[8], 0, asks[k].g);
		int t; while ((t = waiting(W_ASK, k))) wake(t, 0); cpu.left = 0; return 1;
	}
	return 0;
}
int iopk_any(void) { return modules; }
int iopk_bind(u32 sid, u32 *sd, u32 *buf, u32 *cbuf) { const int i = server_of(sid); if (i < 0) return 0; const u32 *s = &IW(servers[i]); *sd = servers[i]; *buf = s[2]; *cbuf = s[5]; return 1; }
int iopk_call(const u32 *w) { int i = 0; while (i < nservers && servers[i] != w[13]) i++; if (i == nservers || npending == 32) return 0; memcpy(pending[npending++].w, w, 64); rpc_wake(IW(w[13] + 64)); cpu.left = 0; return 1; }
int iopk_command(const u32 *w, u32 words) {
	const u32 c = w[2], k = c & 0x7FFFFFFF; if (c == 0x80000001 && w[4] < 32) { sreg[w[4]] = w[5]; return 1; } if (c >> 31 ? k >= 32 : k >= 64) return 0;
	u32 f, arg, g; if (c >> 31) { f = syscmds[k].f; arg = syscmds[k].arg; g = syscmds[k].g; } else { f = cmds[k].f; arg = cmds[k].arg; g = cmds[k].g; } if (!f) return 0;
	const u32 to = IOP_AT + IOP_TEXT + (mail++ & 31) * 128; if (words > 32) words = 32; memcpy(IM(to), w, words * 4); raise_(f, to, arg, g); cpu.left = 0; return 1;
}

/* ---- the drive and the sound processor */
static u32 cd_call(int f) {
	const u32 a = A(0), b = A(1);
	switch (f) {
	case 4: return 1; case 5: case 7: case 15: case 39: if (cd.busy) return 0; cd.busy = 1; cd.until = now() + EE_HZ / 1000; cd.reason = f == 5 ? 5 : f == 7 ? 4 : f == 15 ? 6 : 7; return 1;
	case 6: if (cd.busy) return 0; if (!fs_sector(a, b, IM(A(2)))) say("iop: no sectors %u, %u", a, b); cd.busy = 1; cd.until = now() + EE_HZ / 2000 + (u64)b * (EE_HZ / 2400); cd.reason = 1; return 1;
	case 8: return 0; case 10: { u32 o[9]; memset(o, 0, sizeof o); if (!find_on_disc(IM(b), o)) return 0; memcpy(IM(a), o, 32); return 1; }
	case 11: if (!cd.busy) return 0; if (a & 1) return 1; block(W_CD, 0); return 0;
	case 12: return 0x14; case 13: return cd.busy && !(a & 1) ? 2 : cd.busy ? 6 : 2; case 14: if (b) IW(b) = 0; return 1; case 28: return cd.busy ? 6 : 10;
	case 16: { u8 *p = IM(b); const u32 n = a + 150, m = n / 4500, s = n / 75 % 60, k = n % 75; p[0] = m / 10 * 16 + m % 10; p[1] = s / 10 * 16 + s % 10; p[2] = k / 10 * 16 + k % 10; p[3] = 0; return b; }
	case 17: { const u8 *p = IM(a); return ((p[0] >> 4) * 10 + (p[0] & 15)) * 4500 + ((p[1] >> 4) * 10 + (p[1] & 15)) * 75 + (p[2] >> 4) * 10 + (p[2] & 15) - 150; }
	case 24: { u8 *p = IM(a); memset(p, 0, 8); p[5] = 1; p[6] = 1; p[7] = 1; return 1; }
	case 37: { const u32 was = cd.f; cd.f = a; cd.g = cpu.lo[gp]; return was; }
	}
	if (talk && f != 75 && f != 51) say("iop: cdvdman %d", f); return 1;
}
static u32 sd_call(int f) {
	const u32 a = A(0), b = A(1), c = a & 1;
	switch (f) {
	case 4: return 0; case 5: case 7: case 9: iop_sd(f, a & 0xFFFF, b); return 0; case 6: case 8: case 10: return iop_sd(f, a & 0xFFFF, 0);
	case 11: case 12: case 23: case 24: case 25: return 0;
	case 13: { static const u16 half[12] = { 4096, 4340, 4598, 4871, 5161, 5468, 5793, 6137, 6502, 6889, 7298, 7732 }; const int n = (int)A(2) - (int)a; int o = n >= 0 ? n / 12 : -((11 - n) / 12), k = n - o * 12; u32 p = half[k]; return o >= 0 ? (p << o) & 0xFFFF : p >> -o; }
	case 30: tr[a & 1].busy = blk[a & 1].on = 0; return 0; case 28: case 29: case 31: case 32: case 33: return 0;
	case 14: return 60 << 8;
	case 15: case 16: { const u16 *p = IM(a); u32 *r = b ? &IW(b) : NULL; for (u32 i = 0; i < A(2); i++, p += 4) { u32 v = 0; const u32 e = p[1], x = *(const u32 *)(p + 2); switch (p[0]) { case 1: iop_sd(5, e, x & 0xFFFF); break; case 2: v = iop_sd(6, e, 0); break; case 3: iop_sd(7, e, x); break; case 4: v = iop_sd(8, e, 0); break; case 5: iop_sd(9, e, x); break; case 6: v = iop_sd(10, e, 0); break; } if (r) r[i] = v; } return A(2); }
	case 17: { const u32 n = stacked(4); if (talk) say("iop: to the sound memory: %05X, %u bytes%s", A(3), n, b & 1 ? ", back" : ""); if (b & 1) memcpy(IM(A(2)), spu_mem() + (A(3) & 0x1FFFF0), n); else iop_spu_send(A(2) & 0x1FFFFF, A(3), n); tr[c].busy = 1; tr[c].until = now() + (u64)n * 30 + 2000; return n; }
	case 18: { const u32 n = stacked(4) ? A(3) : A(3); if (talk) say("iop: ring %x from %08X, %u bytes", b, A(2), n); iop_ring(b, A(2), n, stacked(4)); if ((b & 3) == 2 || n < 1024) { blk[c].on = 0; return 0; } blk[c].on = 1; blk[c].from = A(2); blk[c].size = n & ~1023u; blk[c].mode = b; blk[c].since = now(); blk[c].halves = 0; return 0; }
	case 19: if (!tr[c].busy) return 1; if (!(b & 1)) return 0; block(W_TRANS, c); return 1;
	case 20: { if (!blk[c].on) return 0; const u32 k = (u32)((now() - blk[c].since) * 48000 / EE_HZ) * 4 % blk[c].size; return ((blk[c].from + (k & ~63u)) & 0xFEFFFFFF) | (k >= blk[c].size / 2) << 24; }
	case 21: { const u32 was = tr[c].back; tr[c].back = b; tr[c].back_g = cpu.lo[gp]; return was; }
	case 26: { const u32 was = tr[c].f; tr[c].f = b; tr[c].arg = A(2); tr[c].g = cpu.lo[gp]; return was; }
	}
	return 0;
}
static u32 timer_call(int f) {
	const u32 a = A(0), b = A(1), i = a & 7;
	switch (f) {
	case 4: for (int k = 1; k < 8; k++) if (!timer[k].used) { memset(&timer[k], 0, sizeof timer[k]); timer[k].used = 1; timer[k].source = a; timer[k].scale = A(2); return k; } return -150;
	case 6: timer[i].used = timer[i].on = 0; return 0;
	case 20: timer[i].compare = b; timer[i].f = A(2); timer[i].arg = A(3); timer[i].g = cpu.lo[gp]; return 0; case 21: return 0;
	case 22: timer[i].source = b; timer[i].scale = A(3); return 0;
	case 23: timer[i].on = 1; timer[i].since = timer[i].when = now(); timer_set(i, timer[i].compare); return 0; case 24: timer[i].on = 0; return 0;
	}
	return 0;
}
static u32 other_call(int lib, int f) {
	const u32 a = A(0), b = A(1);
	switch (lib) {
	case L_INTR: switch (f) {
		case 8: off = 1; return 0; case 9: off = 0; return 0; case 17: { const int was = off; if (a) IW(a) = was; off = 1; return was ? -102 : 0; } case 18: off = a; return 0; case 23: return in_irq; } return 0;
	case L_MEM: switch (f) { case 4: return iop_alloc(a & 3, b, A(2)); case 5: return iop_free(a); case 6: return 0x200000; case 7: return room(0); case 8: return room(1); case 14: break; default: return 0; } /* fall through */
	case L_STDIO: if (f == 4 || f == 14) { static char t[1024]; const int n = format(t, sizeof t, IM(a), 1); tty(t, n); return n; } return 0;
	case L_CORE: switch (f) {
		case 4: case 5: return 0; case 6: if (nexports < 32) exports[nexports++] = a; if (talk) say("iop: library %.8s", (char *)IM(a + 12)); return 0; case 7: for (int i = 0; i < nexports; i++) if (exports[i] == a) exports[i] = exports[--nexports]; return 0; } return 0;
	case L_IO: switch (f) { case 4: return iop_open(IM(a), b); case 5: return iop_close(a); case 6: return iop_read(a, IM(b), A(2)); case 7: return iop_write(a, IM(b), A(2)); case 8: return iop_seek(a, b, A(2)); } return 0;
	case L_VBLANK: switch (f) {
		case 4: case 6: case 7: block(W_VBLANK, 0); return 0; case 5: block(W_VBLANK, 1); return 0;
		case 8: for (int i = 0; i < 8; i++) if (!vb[i].f) { vb[i].end = a; vb[i].f = A(2); vb[i].arg = A(3); vb[i].g = cpu.lo[gp]; return 0; } return -400; case 9: for (int i = 0; i < 8; i++) if (vb[i].f == b) vb[i].f = 0; return 0; }
	}
	return 0;
}
/* a SYSCALL of a module */
static void started(void) {
	const s32 r = cpu.lo[v0]; for (int i = 0; i < 8; i++) if (starts[i].used && starts[i].t == me) { starts[i].used = 0; if (talk) say("iop: module %d has started: %d", starts[i].id, r); const u32 *w = starts[i].w; const u32 o[2] = { starts[i].id, r }; if (w[10]) iop_to_ee(w[10], o, 8); iop_answer(w, 0x8000000A, 0, 0, 0); iop_soon(1); }
	const int t = me; thread_end(t, 1); me = 0; cpu.left = 0;
}
void iop_syscall(void) {
	const u32 k = IW(cpu.pc - 4) >> 6 & 0xFFFFF; u32 r = 0; stats.sys++;
	switch (k) {
	case X_RET: returned = 1; cpu.left = 0; return;
	case X_EXIT: if (me) { thread_end(me, 0); me = 0; cpu.left = 0; } choose(); return;
	case X_STARTED: started(); choose(); return;
	case X_RPC: rpc_next(); choose(); return;
	case X_RPC_DONE: rpc_done(); choose(); return;
	}
	const int lib = k >> 8 & 255, f = k & 255, was = me; const u32 from = cpu.pc;
#ifdef TRACE
	if (getenv("IOPT")) fprintf(stderr, "iop %d%s: %s %d (%x %x %x %x) from %x\n", me, in_irq ? "i" : "", libs[lib].name, f, A(0), A(1), A(2), A(3), cpu.lo[ra] & 0x1FFFFF);
#endif
	cpu.pc = cpu.lo[ra];
	switch (lib) {
	case L_THREAD: r = threads_call(f); break; case L_SEMA: case L_EVENT: r = objects_call(lib, f); break; case L_C: r = c_call(f); break; case L_SIF: r = sif_call(f); break; case L_CMD: r = cmd_call(f); break;
	case L_CD: r = cd_call(f); break; case L_SD: r = sd_call(f); break; case L_TIMER: r = timer_call(f); break; default: r = other_call(lib, f);
	}
	(void)from; if (me == was && (me || in_irq)) { set32(v0, r); choose(); } else if (!me && !in_irq) { const int b = best(); if (b) load(b); }
}

/* ---- modules */
static int known(const char *name, int f) { for (int i = 0; i < LIBS; i++) if (!strcmp(libs[i].name, name)) return i == L_CD || (f < 64 && libs[i].has >> f & 1) ? i : -1; return -1; }
static u32 exported(const char *name, int f) { for (int i = nexports - 1; i >= 0; i--) if (!strncmp(IM(exports[i] + 12), name, 8)) { const u32 *p = &IW(exports[i] + 20); for (int k = 0; p[k]; k++) if (k == f) return p[k]; } return 0; }
static int native(const char *n) {                  /* iop.c has it */
	static const char *const ours[] = { "libsd", "padman", "sio2man", "mcman", "mcserv", "sdrdrv", "mtapman", "mtapserv", "usbd", "usbkbd", "usbmouse", "audsrv", "freesd", "isjpcm", "sjpcm", "ps2snd", "iomanx", "filexio", "poweroff", "ps2dev9", "secrman", "cdvdfsv", "cdvdman", "fileio", "dbcman", "ds1u_s1", "freepad", "freemtap", "sio2d", "libsd2" };
	for (unsigned i = 0; i < sizeof ours / sizeof *ours; i++) if (!strcasecmp(ours[i], n)) return 1; return 0;
}
typedef struct { u32 type, offset, vaddr, paddr, filesz, memsz, flags, align; } Part; typedef struct { u32 name, type, flags, addr, offset, size, link, info, align, each; } Section;
int iopk_load(const char *name, const u8 *d, u32 n, const char *args, u32 nargs, int id, const u32 *w) {
	char base[32]; const char *s = name; for (const char *q = name; *q; q++) if (*q == '/' || *q == '\\' || *q == ':') s = q + 1; int k = 0; while (k < 31 && s[k] && s[k] != '.') { base[k] = s[k]; k++; } base[k] = 0;
	if (n < 84 || memcmp(d, "\177ELF\1\1", 6) || *(u16 *)(d + 16) != 0xFF80 || native(base)) return 0;
	const Part *p = (const Part *)(d + *(u32 *)(d + 28)); const int np = *(u16 *)(d + 44); const Part *code = NULL; u32 g = 0; if ((u8 *)(p + np) > d + n) return 0;
	for (int i = 0; i < np; i++) { if (p[i].type == 1) code = &p[i]; if (p[i].type == 0x70000080) g = *(u32 *)(d + p[i].offset + 8); } if (!code || code->offset + code->filesz > n) return 0;
	/* is everything there that it wants? */
	const u32 *m = (const u32 *)(d + code->offset); const u32 words = code->filesz / 4;
	for (u32 i = 0; i < words; i++) {
		if (m[i] >> 26 == 15 && (m[i] & 0xFFFF) >= 0xBF80 && (m[i] & 0xFFFF) < 0xBFA0 && !(m[i] >> 21 & 31)) { if (talk) say("iop: %s wants the hardware itself", base); return 0; }
		if (m[i] == 0x41C00000 && i + 5 < words) { char l[9] = { 0 }; memcpy(l, m + i + 3, 8); if (native(l)) return 0; }
		if (m[i] == 0x41E00000 && i + 5 < words) { char l[9] = { 0 }; memcpy(l, m + i + 3, 8); for (u32 j = i + 5; j + 1 < words && m[j] == 0x03E00008; j += 2) if (known(l, m[j + 1] & 0xFFFF) < 0 && !exported(l, m[j + 1] & 0xFFFF)) { if (talk) say("iop: %s wants %s %d", base, l, m[j + 1] & 0xFFFF); return 0; } }
	}
	const u32 to = iop_alloc(0, code->memsz, 0); if (!to) return 0; if (!modules) { u32 *t = &IW(STUBS); const u32 x[5] = { X_RET, X_EXIT, X_STARTED, X_RPC, X_RPC_DONE }; for (int i = 0; i < 5; i++) { t[i * 2] = x[i] << 6 | 12; t[i * 2 + 1] = 0; } }
	u8 *mem_ = IM(to); memcpy(mem_, m, code->filesz); memset(mem_ + code->filesz, 0, code->memsz - code->filesz);
	const Section *se = (const Section *)(d + *(u32 *)(d + 32)); const int ns = *(u16 *)(d + 48); if ((u8 *)(se + ns) > d + n) return 0;
	for (int i = 0; i < ns; i++) if (se[i].type == 9 && se[i].offset + se[i].size <= n) {
		const u32 *r = (const u32 *)(d + se[i].offset); u32 hi[64]; int nh = 0;
		for (u32 j = 0; j < se[i].size / 8; j++, r += 2) {
			if (r[0] + 4 > code->memsz) continue; u32 *q = (u32 *)(mem_ + (r[0] & ~3u));
			switch (r[1] & 255) {
			case 0: break; case 2: *q += to; break; case 4: *q = (*q & 0xFC000000) | ((*q + (to >> 2)) & 0x3FFFFFF); break; case 5: if (nh < 64) hi[nh++] = r[0]; break;
			case 6: { const s32 low = (s16)*q; for (int h = 0; h < nh; h++) { u32 *v = (u32 *)(mem_ + hi[h]); const u32 a = (*v << 16) + low + to; *v = (*v & 0xFFFF0000) | ((a + 0x8000) >> 16); } if (j + 1 == se[i].size / 8 || (r[3] & 255) != 6) { } *q = (*q & 0xFFFF0000) | ((low + to) & 0xFFFF); nh = 0; } break;
			default: say("iop: relocation %d", r[1] & 255);
			}
		}
	}
	u32 *c = (u32 *)mem_; for (u32 i = 0; i + 5 < words; i++) if (c[i] == 0x41E00000) { char l[9] = { 0 }; memcpy(l, c + i + 3, 8); for (u32 j = i + 5; j + 1 < words && c[j] == 0x03E00008; j += 2) { const int f = c[j + 1] & 0xFFFF; const u32 e = exported(l, f); if (e) { c[j] = 0x08000000 | (e >> 2 & 0x3FFFFFF); c[j + 1] = 0; } else c[j] = (known(l, f) << 8 | f) << 6 | 12; } }
	/* it starts in a thread of its own */
	const int t = thread_new(to + *(u32 *)(d + 24), 0x2000, 8, 0, 0, to + g); if (t < 0) { iop_free(to); return 0; } modules++; cpu_forget(); thread_start(t); th[t].r[ra] = STUBS + 16;
	char *o = IM(th[t].stack); u32 argv[16], argc = 1, at_ = 0; if (nargs > 250) nargs = 250; strncpy(o, name, 255); argv[0] = th[t].stack; char *x = o + 256; memcpy(x, args, nargs); x[nargs] = 0;
	while (at_ < nargs && argc < 16) { argv[argc++] = th[t].stack + 256 + at_; at_ += strlen(x + at_) + 1; } memcpy(IM(th[t].stack + 512), argv, argc * 4); th[t].r[a0] = argc; th[t].r[a1] = th[t].stack + 512;
	for (int i = 0; i < 8; i++) if (!starts[i].used) { starts[i].used = 1; starts[i].id = id; starts[i].t = t; memcpy(starts[i].w, w, 64); break; }
	if (talk) say("iop: %s runs at %08X", base, to); cpu.left = 0; return 1;
}
void iopk_vblank(void) { if (!modules) return; vb_due = 1; int t; while ((t = waiting(W_VBLANK, 0))) wake(t, 0); while ((t = waiting(W_VBLANK, 1))) { th[t].wait = W_DELAY; th[t].when = now() + FRAME_CYCLES * 22 / 262; } }
void iopk_reset(void) {
	memset(asks, 0, sizeof asks); memset(th, 0, sizeof th); memset(ob, 0, sizeof ob); memset(alarm_, 0, sizeof alarm_); memset(timer, 0, sizeof timer); memset(vb, 0, sizeof vb); memset(cmds, 0, sizeof cmds); memset(syscmds, 0, sizeof syscmds); memset(sreg, 0, sizeof sreg); memset(starts, 0, sizeof starts); memset(&cd, 0, sizeof cd); memset(tr, 0, sizeof tr); memset(blk, 0, sizeof blk); memset(run, 0, sizeof run);
	me = in_irq = off = returned = nirq = vb_due = nmem = nexports = modules = npending = nservers = mail = 0; seq = 0; iop_mode = 0;
}
#ifdef TRACE
void iopk_stacks(void) { if (!modules) return; for (int i = 1; i < top; i++) if (th[i].state) fprintf(stderr, "iop thread %d state %d wait %d prio %d off %d: %08X ra %08X sp %08X v0 %X a0 %X a1 %X s0 %X\n", i, th[i].state, th[i].wait, th[i].prio, th[i].off, th[i].pc, th[i].r[ra], th[i].r[sp], th[i].r[v0], th[i].r[a0], th[i].r[a1], th[i].r[s0]); }
#endif
