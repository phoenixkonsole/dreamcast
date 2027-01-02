/* The kernel of the PS2: threads, semaphores, handlers of interrupts, alarms. Programs ask for it with SYSCALL.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ps2.h"
#define THREADS 256
#define SEMAS 256
#define HANDLERS 128
enum { T_RUN = 1, T_READY = 2, T_WAIT = 4, T_SUSPEND = 8, T_DORMANT = 16 };
enum { W_NONE, W_SLEEP, W_SEMA };
typedef struct { u8 state, prio, first_prio, wait; u16 sema; s16 next; u32 wakeups, func, stack, stack_size, gp, attr, option; Cpu *c; } Thread;    /* next: behind this one in the queue it waits in */
static Thread th[THREADS]; static int current; static s16 ready[128][2];           /* first and last that could run, by priority; 0: none */
static struct { int count, most, first; u32 attr, option; s16 q[2]; u8 used; u16 waiting; } sema[SEMAS];
static struct { u32 f, arg, gp; s16 next; u8 used, off; } hand[HANDLERS]; static s16 intc_list[16], dmac_list[16];
static struct { u64 when; u32 f, arg, gp, time; } alarms[64]; static int top_alarm;      /* behind the last one in use */
static struct { u64 when; void (*f)(u32); u32 x; } later[32]; static int nlater;
#define TABLE_AT 0x80075000u                        /* the list of the system calls, as programs see it */
static int in_handler, returned; u32 vsync_flag[2]; static u32 user_call[256], gs_imr = 0xFF00, heap_end;

/* ---- queues of threads */
static u32 some[4];                                 /* priorities at which one could run: bits that best() takes away when there is none */
static void q_mark(s16 *q) { const u32 p = (u32)(q - ready[0]) / 2; if (p < 128) some[p >> 5] |= 1u << (p & 31); }
static void q_add(s16 *q, int t) { q_mark(q); th[t].next = 0; if (q[1]) th[q[1]].next = t; else q[0] = t; q[1] = t; }
static void q_first(s16 *q, int t) { q_mark(q); th[t].next = q[0]; q[0] = t; if (!q[1]) q[1] = t; }
static void q_out(s16 *q, int t) { s16 p = 0; for (s16 i = q[0]; i; p = i, i = th[i].next) if (i == t) { if (p) th[p].next = th[i].next; else q[0] = th[i].next; if (q[1] == t) q[1] = p; return; } }
static int best(void) { for (int k = 0; k < 4; k++) while (some[k]) { const int b = __builtin_ctz(some[k]); if (ready[k * 32 + b][0]) return k * 32 + b; some[k] &= ~(1u << b); } return 128; }

static int switched;
static void away(void) { if (current) { Cpu *c = th[current].c; memcpy(c, &cpu, sizeof cpu); } }
/* lets the most important thread run. The one that runs is not in a queue */
static void dispatch(void) {
	if (in_handler) return;
	int p = best();
	if (current && th[current].state == T_RUN && th[current].prio <= p) return;
	if (p == 128) { if (current && th[current].state != T_RUN) { away(); current = 0; } cpu.left = 0; return; }
	if (current) { away(); if (th[current].state == T_RUN) { th[current].state = T_READY; q_first(ready[th[current].prio], current); } }
	int t = ready[p][0]; q_out(ready[p], t); th[t].state = T_RUN; s32 left = cpu.left; current = t; memcpy(&cpu, th[t].c, sizeof cpu); cpu.left = left; switched = 1;
}
int kernel_idle(void) { return !current; }
static void result(int t, s32 v) { Cpu *c = t == current ? &cpu : th[t].c; c->lo[v0] = v; c->hi[v0] = v >> 31; }
static void wake(int t) {                           /* it no longer waits */
	th[t].wait = W_NONE;
	if (th[t].state & T_SUSPEND) { th[t].state = T_SUSPEND; return; }
	th[t].state = T_READY; q_add(ready[th[t].prio], t);
}
static void stop(int t) { if (th[t].state == T_READY) q_out(ready[th[t].prio], t); if (th[t].wait == W_SEMA) { q_out(sema[th[t].sema].q, t); sema[th[t].sema].waiting--; } th[t].wait = W_NONE; }

static int thread_new(u32 p) {
	int t = 1; while (t < THREADS && th[t].c) t++;
	if (t == THREADS) return -1;
	Thread *h = &th[t]; memset(h, 0, sizeof *h); if (!(h->c = calloc(1, sizeof(Cpu) + 32))) return -1;
	h->func = M32(p + 4); h->stack = M32(p + 8); h->stack_size = M32(p + 12); h->gp = M32(p + 16); h->prio = h->first_prio = M32(p + 20) & 127; h->attr = M32(p + 28); h->option = M32(p + 32); h->state = T_DORMANT; return t;
}
static int thread_start(int t, u32 arg) {
	Thread *h = &th[t]; if (h->state != T_DORMANT) return -1;
	memset(h->c, 0, sizeof(Cpu)); memcpy(h->c->cop0, cpu.cop0, sizeof cpu.cop0); h->c->cop0[C0_STATUS] |= 0x10001; h->c->fcr31 = 0x01000001;
	h->c->pc = h->func; h->c->lo[a0] = arg; h->c->hi[a0] = (s32)arg >> 31; h->c->lo[gp] = h->gp; h->c->lo[sp] = h->c->lo[fp] = ((h->stack + h->stack_size) & ~15u) - 0x2A0; h->c->lo[ra] = STUB + 0x20;
	h->wakeups = 0; h->prio = h->first_prio; h->state = T_READY; q_add(ready[h->prio], t); return t;
}
static void thread_end(int t, int gone) {
	stop(t); th[t].state = T_DORMANT; if (gone) { free(th[t].c); th[t].c = NULL; }
	if (t == current) { if (!gone) away(); current = 0; }
}
static int good(int t) { return t > 0 && t < THREADS && th[t].c; }

/* ---- handlers */
static int hand_add(s16 *list, u32 f, s32 before, u32 arg) {
	int h = 1; while (h < HANDLERS && hand[h].used) h++;
	if (h == HANDLERS) return -1;
	hand[h].used = 1; hand[h].off = 0; hand[h].f = f; hand[h].arg = arg; hand[h].gp = cpu.lo[gp]; hand[h].next = 0;
	s16 *p = list; if (before != 0 || !*list) while (*p && (before == -1 || *p != before)) p = &hand[*p].next;      /* 0: the first one, -1: the last */
	hand[h].next = *p; *p = h; return h;
}
static int hand_out(s16 *list, int h) { for (s16 *p = list; *p; p = &hand[*p].next) if (*p == h) { *p = hand[h].next; hand[h].used = 0; int n = 0; for (int i = *list; i; i = hand[i].next) n++; return n; } return -1; }
void machine_slice(void);
u32 guest_call(u32 f, u32 a, u32 b, u32 c, u32 g) {
	static Cpu kept[3]; if (in_handler == 3) return 0;
	memcpy(&kept[in_handler], &cpu, sizeof cpu); int mine = in_handler++; s32 left = cpu.left;
	set32(a0, a); set32(a1, b); set32(a2, c); set32(gp, g); set32(ra, STUB); set32(sp, STUB + 0xFFC0 - mine * 0x4000); cpu.pc = f; returned = 0;
	while (!returned && !machine_over) machine_slice();
	returned = 0; u32 r = cpu.lo[v0]; memcpy(&cpu, &kept[mine], sizeof cpu); cpu.left = left; in_handler--; return r;
}
static void call_list(s16 first, int n) { for (s16 h = first; h;) { s16 next = hand[h].next; if (!hand[h].off && hand[h].f && (s32)guest_call(hand[h].f, n, hand[h].arg, 0, hand[h].gp) == -1) break; h = next; } }
/* A program that waits in a loop for a bit of INTC_STAT sees it even when there is a handler that takes the interrupt: the processor waits for the
 * answer of the register nearly all the time, and the interrupt comes after it */
u32 intc_late; int intc_polls;
void kernel_interrupts(void) {
	if (in_handler || (cpu.cop0[C0_STATUS] & 0x10001) != 0x10001) { if (current || in_handler) return; }
	u32 p; int any = 0;
	for (int guard = 0; guard < 8 && (p = intc_stat & intc_mask); guard++) { int n = __builtin_ctz(p); intc_stat &= ~(1u << n); if (intc_polls > 2) intc_late |= 1u << n; intc_polls = 0; call_list(intc_list[n], n); any = 1; }
	for (int guard = 0; guard < 32 && (p = dmac_stat & dmac_stat >> 16 & 0x3FF); guard++) { int n = __builtin_ctz(p); dmac_stat &= ~(1u << n); call_list(dmac_list[n], n); any = 1; }
	if (any || !current) dispatch();
}

/* ---- alarms, and what was put off */
static int alarm_new(u32 lines, u32 f, u32 arg) {
	for (int i = 0; i < 64; i++) if (!alarms[i].f) { if (i >= top_alarm) top_alarm = i + 1; alarms[i].f = f; alarms[i].arg = arg; alarms[i].gp = cpu.lo[gp]; alarms[i].time = lines; alarms[i].when = now() + (u64)(lines & 0xFFFF) * (FRAME_CYCLES / 262); cpu.left = 0; return i; }
	return -1;
}
u64 kernel_alarm(void) { u64 b = ~0ull; while (top_alarm && !alarms[top_alarm - 1].f) top_alarm--; for (int i = 0; i < top_alarm; i++) if (alarms[i].f && alarms[i].when < b) b = alarms[i].when; for (int i = 0; i < nlater; i++) if (later[i].when < b) b = later[i].when; return b; }
void kernel_alarms(void) {
	u64 t = now();
	for (int i = 0; i < nlater; i++) if (later[i].when <= t) { void (*f)(u32) = later[i].f; u32 x = later[i].x; for (int k = i + 1; k < nlater; k++) later[k - 1] = later[k]; nlater--; f(x); i = -1; }
	if (in_handler) return;
	for (int i = 0; i < top_alarm; i++) if (alarms[i].f && alarms[i].when <= t) { u32 f = alarms[i].f; alarms[i].f = 0; guest_call(f, i, alarms[i].time, alarms[i].arg, alarms[i].gp); dispatch(); }
}
void kernel_after(u32 cycles, void (*f)(u32), u32 x) { if (nlater == 32) { f(x); return; } later[nlater].when = now() + cycles; later[nlater].f = f; later[nlater++].x = x; cpu.left = 0; }

/* ---- the calls */
static void thread_status(int t, u32 p) {
	if (!p) return; const Thread *h = &th[t];
	u32 *q = &M32(p); q[0] = h->state | (h->wait && h->state == T_SUSPEND ? T_WAIT : 0); q[1] = h->func; q[2] = h->stack; q[3] = h->stack_size; q[4] = h->gp; q[5] = h->first_prio; q[6] = h->prio; q[7] = h->attr; q[8] = h->option; q[9] = h->wait; q[10] = h->sema; q[11] = h->wakeups;
}
static int sema_signal(int s) {
	if (s < 0 || s >= SEMAS || !sema[s].used) return -1;
	int t = sema[s].q[0];
	if (t) { q_out(sema[s].q, t); sema[s].waiting--; result(t, s); wake(t); } else if (sema[s].count < 0x7FFFFFFF) sema[s].count++;
	return s;
}
static int sema_delete(int s) { if (s < 0 || s >= SEMAS || !sema[s].used) return -1; int t; while ((t = sema[s].q[0])) { q_out(sema[s].q, t); result(t, -1); wake(t); } sema[s].used = 0; return s; }
static int sema_wait(int s, int poll) {
	if (s < 0 || s >= SEMAS || !sema[s].used) return -1;
	if (sema[s].count > 0) { sema[s].count--; return s; }
	if (poll || !current) return -1;
	th[current].state = T_WAIT; th[current].wait = W_SEMA; th[current].sema = s; q_add(sema[s].q, current); sema[s].waiting++; return s;
}
static void exec(u32 entry, u32 g, int argc, u32 argv) {
	u32 a[16]; static char text[512]; char *o = text; u32 p[16]; if (argc > 16) argc = 16;
	for (int i = 0; i < argc; i++) { const char *s = (const char *)at(M32(argv + i * 4)); a[i] = o - text; while (s && *s && o < text + 500) *o++ = *s++; *o++ = 0; }
	in_handler = 0; kernel_reset(); for (int i = 0; i < argc; i++) { p[i] = STUB + 0x200 + a[i]; } memcpy(at(STUB + 0x200), text, sizeof text);
	kernel_start(entry, g, NULL, argc, p);
}
/* the program wants another one in its place: machine_frame() begins anew with it */
static char next_text[512]; static int next_argc; static u32 next_argv[16];
int kernel_next(void) {
	u32 e, g, p[16]; char name[256]; path_of(next_text, name); if (elf_load(name, &e, &g)) { say("%s was not found", next_text); return -1; }
	for (int i = 0; i < next_argc; i++) p[i] = STUB + 0x200 + next_argv[i]; memcpy(at(STUB + 0x200), next_text, sizeof next_text); kernel_start(e, g, NULL, next_argc, p); return 0;
}
void kernel_syscall(void) {
	if (iop_mode) { iop_syscall(); return; }
	const s32 nr = (s32)cpu.lo[v1]; const int n = nr < 0 ? -nr : nr; const u32 a = cpu.lo[a0], b = cpu.lo[a1], c = cpu.lo[a2], d = cpu.lo[a3]; s32 r = 0; const int me = current; stats.sys++; switched = 0;
#ifdef TRACE
	if (nr != -0x7A && !getenv("QUIET"))
	say("call %d %x %x %x %x, thread %d from %08X", nr, a, b, c, d, current, cpu.lo[ra]);
#endif
	switch (n) {
	case 0x1F0: returned = 1; cpu.left = 0; return;
	case 1: break;
	case 2: gs_priv_write(0x12000020, (a & 1) | (c & 1) << 1); break;      /* SetGsCrt */
	case 4: say("the program has ended: %d", (s32)a); machine_over = 1; cpu.left = 0; return;
	case 6: {                                       /* LoadExecPS2 */
		const char *q = (const char *)at(a); int o = snprintf(next_text, 300, "%s", q ? q : "") + 1; if (o > 300) o = 300; next_argc = 1; next_argv[0] = 0;
		for (int i = 0; i < (int)b && next_argc < 16; i++) { q = (const char *)at(M32(c + i * 4)); next_argv[next_argc++] = o; while (q && *q && o < 510) next_text[o++] = *q++; next_text[o] = 0; if (o < 511) o++; }
		machine_over = 2; cpu.left = 0; return; }
	case 7: exec(a, b, c, d); cpu_forget(); return;
	case 0x10: if (a < 16) r = hand_add(&intc_list[a], b, c, d); else r = -1; break;
	case 0x11: r = a < 16 ? hand_out(&intc_list[a], b) : -1; break;
	case 0x12: if (a < 16) r = hand_add(&dmac_list[a], b, c, d); else r = -1; break;
	case 0x13: r = a < 16 ? hand_out(&dmac_list[a], b) : -1; break;
	case 0x14: case 0x1A: r = !(intc_mask & 1u << a); intc_mask |= 1u << a; cpu.left = 0; break;
	case 0x15: case 0x1B: r = !!(intc_mask & 1u << a); intc_mask &= ~(1u << a); break;
	case 0x16: case 0x1C: r = !(dmac_stat & 0x10000u << a); dmac_stat |= 0x10000u << a; cpu.left = 0; break;
	case 0x17: case 0x1D: r = !!(dmac_stat & 0x10000u << a); dmac_stat &= ~(0x10000u << a); break;
	case 0x18: case 0x1E: case 0xFC: case 0xFD: r = alarm_new(a & 0xFFFF, b, c); break;
	case 0x19: case 0x1F: case 0xFE: case 0xFF: if (a < 64 && alarms[a].f) { alarms[a].f = 0; r = 1; } else r = -1; break;
	case 0x20: r = thread_new(a); break;
	case 0x21: if (good(a) && (int)a != current && th[a].state == T_DORMANT) { thread_end(a, 1); r = a; } else r = -1; break;
	case 0x22: r = good(a) ? thread_start(a, b) : -1; break;
	case 0x23: if (current) thread_end(current, 0); dispatch(); return;
	case 0x24: if (current) thread_end(current, 1); dispatch(); return;
	case 0x25: case 0x26: if (good(a) && (int)a != current && th[a].state != T_DORMANT) { thread_end(a, 0); r = a; } else r = -1; break;
	case 0x29: case 0x2A: if (!a) a == 0 ? (void)0 : (void)0; { int t = a ? (int)a : current; if (!good(t) || th[t].state == T_DORMANT) { r = -1; break; } r = th[t].prio; if (th[t].state == T_READY) { q_out(ready[th[t].prio], t); th[t].prio = b & 127; q_add(ready[th[t].prio], t); } else th[t].prio = b & 127; } break;
	case 0x2B: case 0x2C: { int p = a & 127; if (current && th[current].prio == p && th[current].state == T_RUN) { if (ready[p][0] && !in_handler) { set32(v0, a); th[current].state = T_READY; q_add(ready[p], current); away(); current = 0; } } else if (ready[p][0]) { int t = ready[p][0]; q_out(ready[p], t); q_add(ready[p], t); } r = a; } break;
	case 0x2D: case 0x2E: if (good(a) && th[a].wait) { stop(a); result(a, -1); wake(a); r = a; } else r = -1; break;
	case 0x2F: r = current; break;
	case 0x30: case 0x31: { int t = a ? (int)a : current; if (!good(t)) { r = -1; break; } thread_status(t, b); r = th[t].state; } break;
	case 0x32: r = current; if (th[current].wakeups) th[current].wakeups--; else if (current) { th[current].state = T_WAIT; th[current].wait = W_SLEEP; } break;
	case 0x33: case 0x34: if (!good(a) || th[a].state == T_DORMANT) r = -1; else { if (th[a].wait == W_SLEEP) wake(a); else th[a].wakeups++; r = a; } break;
	case 0x35: case 0x36: { int t = a ? (int)a : current; if (good(t)) { r = th[t].wakeups; th[t].wakeups = 0; } else r = -1; } break;
	case 0x37: case 0x38: if (good(a) && !(th[a].state & (T_SUSPEND | T_DORMANT))) { if (th[a].state == T_READY) q_out(ready[th[a].prio], a); th[a].state = T_SUSPEND; r = a; } else r = -1; break;
	case 0x39: case 0x3A: if (good(a) && th[a].state & T_SUSPEND) { if (th[a].wait) th[a].state = T_WAIT; else { th[a].state = T_READY; q_add(ready[th[a].prio], a); } r = a; } else r = -1; break;
	case 0x3C: {                                    /* SetupThread(gp, stack, size, args, root) */
		u32 top = (s32)b == -1 ? RAM_SIZE : (b + c) & ~15u; th[current].stack = top - c; th[current].stack_size = c; th[current].gp = a;
		u32 *k = &M32(d), *o = &M32(STUB + 0x400); k[0] = o[0]; u32 text = d + 4 + 64; for (u32 i = 0; i < 16; i++) k[1 + i] = i < o[0] ? o[1 + i] - o[17] + text : 0; if (o[17]) memcpy(at(text), at(o[17]), 256);
		r = (top - 0x2A0 - 0x20) & ~15u; } break;
	case 0x3D: heap_end = (s32)b == -1 ? th[current].stack : a + b; r = heap_end; break;
	case 0x3E: r = heap_end; break;
	case 0x40: { int s = 1; while (s < SEMAS && sema[s].used) s++; if (s == SEMAS) { r = -1; break; } memset(&sema[s], 0, sizeof sema[s]); sema[s].used = 1; sema[s].most = M32(a + 4); sema[s].count = sema[s].first = M32(a + 8); sema[s].attr = M32(a + 16); sema[s].option = M32(a + 20); r = s; } break;
	case 0x41: case 0x49: r = sema_delete(a); break;
	case 0x42: case 0x43: r = sema_signal(a); break;
	case 0x44: r = sema_wait(a, 0); break;
	case 0x45: case 0x46: r = sema_wait(a, 1); break;
	case 0x47: case 0x48: if (a < SEMAS && sema[a].used) { u32 *q = &M32(b); q[0] = sema[a].count; q[1] = sema[a].most; q[2] = sema[a].first; q[3] = sema[a].waiting; q[4] = sema[a].attr; q[5] = sema[a].option; r = a; } else r = -1; break;
	case 0x4B: M32(a) = 1 << 4 | 2 << 13 | 1 << 16; break;
	case 0x6F: { u8 *p = at(a); for (u32 i = 0; i < b; i++) p[i] = 0; } break;
	case 0x5A:                                      /* Copy. Libraries change the list of the system calls with it. What else is meant for the kernel has no use here */
		if (b - TABLE_AT < 1024 && a < 0x80000000) { u32 *p = (u32 *)at(a); if (p && c == 4) *p = user_call[(b - TABLE_AT) / 4]; } else if (a - TABLE_AT < 1024) { const u32 *p = (const u32 *)at(b); if (p && b < 0x80000000 && c == 4) user_call[(a - TABLE_AT) / 4] = *p; }
		else if (a < 0x80000000 && b < 0x80000000) { u8 *p = at(a), *q = at(b); if (p && q) memmove(p, q, c); } break;
	case 0x83: r = 0; for (u32 i = 0; i < 256; i++) if (user_call[i] == c && c && TABLE_AT + i * 4 >= a && TABLE_AT + i * 4 < b) { r = TABLE_AT + i * 4; break; } break;      /* where is this in the kernel: they look for that list, with a function that they have put into it */
	case 0x5B: r = TABLE_AT + a * 4; break;
	case 0x5C: case 0x5D: case 0x5E: case 0x5F: { s16 *l = n < 0x5E ? intc_list : dmac_list; (void)l; if (b < HANDLERS) hand[b].off = n & 1; r = 1; } break;
	case 0x63: case 0x67: r = a == C0_COUNT ? (s32)now() : (s32)cpu.cop0[a & 31]; break;
	case 0x64: case 0x68: if (a == 2 || a == 1) cpu_forget(); break;
	case 0x70: r = gs_imr; break;
	case 0x71: r = gs_imr; gs_imr = a; gs_priv_write(0x12001010, a); break;
	case 0x73: vsync_flag[0] = a; vsync_flag[1] = b; break;
	case 0x74: if (a < 256) user_call[a] = b; break;
	case 0x76: r = -1; break;                       /* this transfer is complete */
	case 0x77: r = iop_dma(a, b); break;
	case 0x6B: case 0x78: iop_reg_set(-1, 0); break;
	case 0x79: iop_reg_set(a, b); break;
	case 0x7A: r = iop_reg(a); break;
	case 0x7B: machine_over = 1; cpu.left = 0; return;
	case 0x7C: if (a == 1) r = -1; else if (a == 0x10) { const char *s = (const char *)at(M32(b)); if (s) tty(s, strlen(s)); r = 0; } else r = 1; break;
	case 0x7E: r = 0; break;
	case 0x7F: r = RAM_SIZE; break;
	case 0x54 ... 0x59: case 0x27: case 0x28: case 0x4A: case 0x60: case 0x61: case 0x62: case 0x66: case 0x69: case 0x6A: case 0x6E: case 0x80: case 0x82: case 0x85: case 0x86: break;
	default:
		if (n < 256 && user_call[n] && user_call[n] < 0x80000000) { r = guest_call(user_call[n], a, b, c, cpu.lo[gp]); break; }
		if (talk) say("kernel: call %d (%x %x %x) from %08X", nr, a, b, c, cpu.lo[ra]);
	}
	if (me == current && me) set32(v0, r); else if (in_handler || !me) set32(v0, r);
	if (!in_handler) dispatch();
}
void kernel_reset(void) {
	for (int i = 0; i < THREADS; i++) free(th[i].c);
	memset(th, 0, sizeof th); memset(ready, 0, sizeof ready); memset(sema, 0, sizeof sema); memset(hand, 0, sizeof hand); memset(intc_list, 0, sizeof intc_list); memset(dmac_list, 0, sizeof dmac_list); memset(alarms, 0, sizeof alarms); memset(user_call, 0, sizeof user_call);
	nlater = 0; current = 0; in_handler = 0; returned = 0; intc_mask = 0; dmac_stat = 0; vsync_flag[0] = vsync_flag[1] = 0; dmac_stat |= 0;
}
void kernel_start(u32 pc, u32 g, const char *name, int argc, const u32 *argv) {
	u32 *s = &M32(STUB); s[0] = 0x240301F0; s[1] = 0xC; s[2] = s[3] = 0; s[8] = 0x24030023; s[9] = 0xC; s[10] = s[11] = 0;      /* li v1, call; syscall */
	u32 *o = &M32(STUB + 0x400); memset(o, 0, 72);
	if (name) { strncpy((char *)at(STUB + 0x200), name, 250); o[0] = 1; o[1] = o[17] = STUB + 0x200; } else if (argc) { o[0] = argc; o[17] = argv[0]; for (int i = 0; i < argc; i++) o[1 + i] = argv[i]; }
	u32 p[9] = { 0, pc, RAM_SIZE - 0x10000, 0x10000, g, 0, 0, 0, 0 }; memcpy(at(STUB + 0x500), p, sizeof p);
	s32 left = cpu.left; memset(cpu.lo, 0, sizeof cpu.lo); memset(cpu.hi, 0, sizeof cpu.hi); int t = thread_new(STUB + 0x500); thread_start(t, 0); dispatch(); cpu.left = left > 0 ? 1 : 0; cpu.wide = 0;
}

/* ---- programs */
typedef struct { u32 type, offset, vaddr, paddr, filesz, memsz, flags, align; } Part;
static int elf_head(const u8 *h, u32 *entry, int *n, u32 *parts) { if (memcmp(h, "\177ELF\1\1", 6) || *(u16 *)(h + 18) != 8) return -1; *entry = *(u32 *)(h + 24); *parts = *(u32 *)(h + 28); *n = *(u16 *)(h + 44); return 0; }
int elf_load(const char *name, u32 *entry, u32 *g) {
	u8 h[64]; int f = fs_open(name, FS_READ), n; u32 at_; Part p; if (f < 0) return -1;
	if (fs_read(f, h, 52) != 52 || elf_head(h, entry, &n, &at_)) { fs_close(f); return -1; }
	*g = 0;
	for (int i = 0; i < n; i++) {
		fs_seek(f, at_ + i * 32, 0); if (fs_read(f, &p, 32) != 32) break;
		if (p.type != 1 || !p.filesz || p.vaddr >= 0x80000000) continue;
		u8 *to = at(p.vaddr); if (!to) continue;
		fs_seek(f, p.offset, 0); fs_read(f, to, p.filesz);
	}
	fs_close(f); return 0;
}
int elf_load_mem(const u8 *s, u32 n, u32 *entry, u32 *g) { (void)s; (void)n; (void)entry; (void)g; return -1; }
#ifdef TRACE
/* who called whom: words on the stacks that lie behind a JAL or JALR */
void kernel_stacks(void) {
	for (int i = 0; i < THREADS; i++) if (th[i].state) {
		const Cpu *c = i == current ? &cpu : th[i].c; if (!c) continue; fprintf(stderr, "thread %d state %d wait %d sema %d prio %d: %08X ra %08X", i, th[i].state, th[i].wait, th[i].sema, th[i].prio, c->pc, c->lo[ra]); int n = 0;
		for (u32 a = c->lo[sp] & ~3u; a < RAM_SIZE - 8 && n < 24 && a < (c->lo[sp] & ~3u) + 0x3000; a += 4) { const u32 v = *(u32 *)at(a); if (v & 3 || v < 0x100008 || v >= RAM_SIZE) continue; const u32 o = *(u32 *)at(v - 8); if (o >> 26 == 3 || (o >> 26 == 0 && (o & 63) == 9)) { fprintf(stderr, " %06X", v); n++; } }
		fputc('\n', stderr);
	}
}
#endif
