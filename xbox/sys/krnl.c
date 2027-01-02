/* The kernel of the Xbox, written anew in C, in the way of Wine: a program calls its functions by their numbers, and they are carried out here
 * without any code of Microsoft. Threads, what they wait for, memory, files, interrupts. Objects lie in the memory of the program, as some are
 * its own variables. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdlib.h>
#include <stdarg.h>
#include <strings.h>
#include "krnl.h"
static const struct { u8 args, regs; const char *name; } fn[] = {
#include "krnl_names.h"
};
#define FUNCTIONS (int)(sizeof fn / sizeof *fn)
enum { H_RETURN = 400, H_END, H_APC };              /* more places to jump to: end of an interrupt, of a thread */
enum { OK = 0, TIMEOUT = 0x102, PENDING = 0x103, BAD = 0xC0000001, NOT_DONE = 0xC0000002, BAD_HANDLE = 0xC0000008, BAD_PARAM = 0xC000000D, END_OF_FILE = 0xC0000011, NO_MEMORY = 0xC0000017, NO_MORE = 0x80000006, TAKEN = 0xC0000035, NO_FILE = 0xC0000034, NO_PATH = 0xC000003A, NOT_OWNER = 0xC0000046, NO_SECTION = 0xC0000018, IS_DIR = 0xC00000BA, DENIED = 0xC0000022 };
char krnl_next[520], krnl_title[44]; struct Screen screen; u32 programs_end;
u32 krnl_calls_all;
static int stop;                                    /* 1: another program, 2: the end */

/* ---- memory: which pages are taken. Programs get them from below, what the chips use comes from above, as on the Xbox */
#define PAGES (REACH >> 12)                          /* 64 MB, and 15 MB of addresses for what is only reserved at first */
#define HIGH 0x3F00u                                /* from here on there is room for 16 MB in one piece, which is what the heap reserves. Lower, it would stand in the way of big pieces */
#define ALL_OF_IT 0x3FE0u                           /* as much as a program can really fill */
static u16 run[PAGES]; static u8 state[PAGES];      /* run: pages of the piece that starts here; state: 0 free, 1 taken, 2 reserved */
enum { FREE, TAKEN_, RESERVED };
static u32 taken;
static u16 lent[PAGES];                             /* this page belonged to the reservation that starts there, see borrow() */
static u32 pages_get(u32 n, u32 from, u32 to, u32 align, int down, int st) {       /* page numbers */
	if (!n || to > PAGES) return 0; if (align < 1) align = 1;
	if (down) { for (u32 p = to >= n ? (to - n) / align * align : 0; p >= from && p; ) { u32 k = 0; while (k < n && !state[p + k]) k++; if (k == n) goto found_d; if (p < align) break; p -= align; continue; found_d: memset(state + p, st, n); run[p] = n; if (st == TAKEN_) taken += n; return p; } return 0; }
	for (u32 p = (from + align - 1) / align * align; p + n <= to; ) { u32 k = 0; while (k < n && !state[p + k] && !(st == RESERVED && lent[p + k])) k++; if (k == n) { memset(state + p, st, n); run[p] = n; if (st == TAKEN_) taken += n; return p; } p = (p + k + align) / align * align; }
	return 0;
}
/* The Xbox has 2 GB of addresses, and we have 79 MB. The heap reserves up to 16 MB at a time, and fills little of it. When a big piece fits nowhere else, it gets the end of such
 * a reservation. If the heap wants to go on there, it is told that there is no memory, and makes itself a new reservation, as it does for every such answer */
static u32 borrow(u32 n) {
	for (u32 e = PAGES; e > 16 + n; ) {
		if (state[e - 1] == TAKEN_) { e--; continue; }
		u32 a = e; while (a > 16 && state[a - 1] != TAKEN_) a--; u32 p = (e - n) & ~15u;
		if (e - a >= n && p >= a) {
			u32 b = p; while (b > 16 && state[b] == RESERVED && !run[b]) b--;             /* the reservation that p is in */
			for (u32 i = p; i < p + n; i++) if (state[i] == RESERVED && run[i]) { e = i; goto next; }     /* never the beginning of one */
			if (state[p] == RESERVED) { u32 end = b + run[b]; for (u32 i = p; i < end; i++) { lent[i] = b; if (i >= p + n) state[i] = 0; } run[b] = p - b; }
			memset(state + p, TAKEN_, n); run[p] = n; taken += n; return p;
		}
		e = a;
	next:;
	}
	return 0;
}
static void pages_put(u32 p) { if (p >= PAGES) return; u32 n = run[p]; if (!n) return; for (u32 i = 0; i < n; i++) if (state[p + i] == TAKEN_) taken--; memset(state + p, 0, n); run[p] = 0; for (u32 i = p + n; i < PAGES && i < p + 0x2000; i++) if (lent[i] == p) lent[i] = 0; mem_free(p << 12, n << 12); cpu_forget(p << 12, n << 12); }
static u32 top_page;
static u32 contiguous(u32 n, u32 low, u32 high, u32 align) {
	n = (n + 4095) >> 12; if (high > 0x03FFFFFF) high = 0x03FFFFFF; high = (high + 1) >> 12; if (high > top_page) high = top_page;
	u32 p = pages_get(n, low >> 12 ? low >> 12 : 16, high, (align + 4095) >> 12, 1, TAKEN_); if (!p) { say("no memory for %u pages\n", n); return 0; }
	mem_zero(p << 12, n << 12); return 0x80000000 | p << 12;
}
/* small pieces: a list of free ones, each with its length in front */
static u32 pool_first;
u32 pool_alloc(u32 n) {
	n = (n + 8 + 15) & ~15u;
	if (n > 65536) { u32 p = pages_get((n + 4095) >> 12, 16, top_page, 1, 0, TAKEN_); if (!p) return 0; mem_zero(p << 12, n); G32(p << 12) = 0; G32((p << 12) + 4) = n; return (p << 12) + 8; }
	for (int tries = 0; tries < 2; tries++) {
		for (u32 at = pool_first, last = 0; at; last = at, at = G32(at)) {
			u32 have = G32(at + 4); if (have < n) continue;
			if (have - n >= 32) { G32(at + 4) = have - n; at += have - n; G32(at + 4) = n; } else if (last) G32(last) = G32(at); else pool_first = G32(at);
			G32(at) = 0; memset(GP(at + 8), 0, G32(at + 4) - 8); return at + 8;
		}
		u32 p = pages_get(16, 16, top_page, 1, 0, TAKEN_); if (!p) return 0;
		G32(p << 12) = pool_first; G32((p << 12) + 4) = 65536 - 16; pool_first = p << 12; pool_first = p << 12;
	}
	return 0;
}
void pool_free(u32 a) {
	if (!a) return; a -= 8; u32 n = G32(a + 4);
	if (n > 65536) { pages_put(a >> 12); return; }
	u32 last = 0, at = pool_first; while (at && at < a) { last = at; at = G32(at); }
	G32(a) = at; if (at && a + n == at) { G32(a + 4) = n + G32(at + 4); G32(a) = G32(at); }
	if (last && last + G32(last + 4) == a) { G32(last + 4) += G32(a + 4); G32(last) = G32(a); } else if (last) G32(last) = a; else pool_first = a;
}

/* ---- objects with handles. The body of each is in the memory of the program */
enum { T_NONE, T_EVENT, T_MUTANT, T_SEMAPHORE, T_TIMER, T_THREAD, T_FILE, T_DIR, T_LINK };
#define OBJECTS 1024
static struct Object { u8 type; u16 refs, handles; u32 body; char *name; File file; u64 pos; int listed; char *path, *mask; } obj[OBJECTS];
static int obj_new(int type, u32 size) { for (int i = 1; i < OBJECTS; i++) if (!obj[i].type) { memset(&obj[i], 0, sizeof obj[i]); obj[i].body = pool_alloc(size); if (!obj[i].body) return 0; obj[i].type = type; obj[i].refs = obj[i].handles = 1; return i; } return 0; }
static int obj_of(u32 body) { for (int i = 1; i < OBJECTS; i++) if (obj[i].type && obj[i].body == body) return i; return 0; }
static u32 threads_object(void);
static int by_handle(u32 h, int type) { int i; if (h == 0xFFFFFFFE) i = obj_of(threads_object()); else i = h >> 2; if (h != 0xFFFFFFFE && (h & 3 || i >= OBJECTS)) return 0; return i > 0 && obj[i].type && (!type || obj[i].type == type) ? i : 0; }
static void unref(int i) {
	if (!obj[i].refs || --obj[i].refs) return;
	if (obj[i].type == T_FILE && obj[i].file.dirty) xfs_delete(&obj[i].file);
	free(obj[i].name); free(obj[i].path); free(obj[i].mask); pool_free(obj[i].body); memset(&obj[i], 0, sizeof obj[i]);
}

/* ---- threads */
enum { READY, WAITS, SUSPENDED, GONE };
#define THREADS 64
#define MOST 64
typedef struct { u8 used, state, suspended, all, crit; s8 prio; u8 n; u8 alertable; u32 body, stack, stack_pages; u32 on[MOST]; u64 until; u64 ran; u32 apc[8][4]; u8 apcs; Cpu c; } Thread;
static Thread *thread; static int now_;             /* the one that runs */
#define CUR (&thread[now_])
static u32 threads_object(void) { return CUR->body; }
#define KPCR 0x1000u
static u32 irql; static int deep;                   /* deep: inside of an interrupt or a deferred call */
static struct { Cpu c; u32 irql; } saved[8];
static u32 dpcs[64]; static int dpc_n; static u32 timers[64]; static u64 timer_at[64]; static int timer_n;
static u32 interrupt[32];                           /* KINTERRUPT by its line */
static u32 data_at, image_name, launch_page;        /* variables of the kernel that programs read */
static u64 time_base = 0x01C9A7C5A3D6E000ull;       /* 2009, in units of 100 ns; the platform knows better */
u64 krnl_time(void) { return time_base + now_us() * 10; } void krnl_set_time(u64 t) { time_base = t - now_us() * 10; }
u64 rdtsc_(void) { return now_us() * 733 + now_us() / 3; }

static u32 time_end(u32 p, u64 *until) {            /* a time of NT: below 0 from now, above that the date. 0: forever */
	*until = ~0ull; if (!p) return 0;
	s64 t = (s64)(G32(p) | (u64)G32(p + 4) << 32); if (t <= 0) *until = now_us() + (u64)(-t + 9) / 10; else { u64 n = krnl_time(); *until = now_us() + ((u64)t > n ? ((u64)t - n) / 10 : 0); } return 1;
}
static int signaled(const Thread *t, u32 o) {
	if (t->crit) return (s32)G32(o + 16) < 0;
	int k = G8(o); s32 s = G32(o + 4);
	if (k == 2) return s > 0 || G32(o + 24) == t->body;
	return s > 0 || k == 4 + 100;
}
static void consume(Thread *t, u32 o) {
	if (t->crit) { G32(o + 16) = 0; G32(o + 20) = 1; G32(o + 24) = t->body; return; }
	switch (G8(o)) { case 1: case 9: G32(o + 4) = 0; break; case 5: G32(o + 4)--; break; case 2: G32(o + 4)--; G32(o + 24) = t->body; break; }
}
static void go_on(Thread *t, u32 v) { t->state = READY; t->n = 0; t->crit = 0; t->alertable = 0; if (t == CUR) cpu.r[EAX] = v; else t->c.r[EAX] = v; }
static int try(Thread *t) {                         /* 1: it has what it waits for */
	int have = 0, first = -1;
	for (int i = 0; i < t->n; i++) if (signaled(t, t->on[i])) { have++; if (first < 0) first = i; }
	if (!have || (t->all && have < t->n)) return 0;
	if (t->all) { for (int i = 0; i < t->n; i++) consume(t, t->on[i]); first = 0; } else consume(t, t->on[first]);
	int crit = t->crit; go_on(t, crit ? 0 : first); return 1;
}
static void wait_check(void) {
	u64 n = now_us();
	for (int i = 0; i < THREADS; i++) { Thread *t = &thread[i]; if (!t->used || t->state != WAITS) continue;
		if (t->alertable && t->apcs) { go_on(t, 0xC0); continue; }
		if (t->n && try(t)) continue;
		if (n >= t->until) go_on(t, t->n ? TIMEOUT : 0); }
}
static u32 wait_for(int n, const u32 *o, int all, u32 timeout, int alertable) {
	Thread *t = CUR; t->n = n; t->all = all; t->alertable = alertable; for (int i = 0; i < n; i++) t->on[i] = o[i];
	u32 a = cpu.r[EAX]; t->state = WAITS; if (n && try(t)) { u32 v = cpu.r[EAX]; cpu.r[EAX] = a; return v; }
	time_end(timeout, &t->until); cpu.look = 1;
	if (timeout && t->until <= now_us()) { t->state = READY; t->n = 0; return n ? TIMEOUT : 0; }
	return n ? TIMEOUT : 0;
}
static void kpcr(void) { Thread *t = CUR; G32(KPCR) = 0xFFFFFFFF; G32(KPCR + 4) = G32(t->body + 28); G32(KPCR + 8) = G32(t->body + 32); G32(KPCR + 0x28) = t->body; }
static u32 seh[THREADS];
static void switch_to(int i) {
	if (i == now_) return; seh[now_] = G32(KPCR); CUR->c = cpu; now_ = i; cpu = CUR->c; cpu.look = 1; kpcr(); G32(KPCR) = seh[i];
}
static int thread_new(u32 body, u32 stack, u32 tls, u32 start, u32 arg, u32 sys) {
	int i = 0; while (i < THREADS && thread[i].used) i++; if (i == THREADS) return -1;
	Thread *t = &thread[i]; memset(t, 0, sizeof *t); if (stack < 65536) stack = 65536; if (stack > 262144) stack = 262144; u32 n = (stack + tls + 4095) >> 12, p = pages_get(n, 16, top_page, 1, 0, TAKEN_); if (!p) return -1;
	mem_zero(p << 12, n << 12);
	u32 top = (p + n) << 12, sp = top - ((tls + 3) & ~3u) - 32; t->used = 1; t->body = body; t->stack = p; t->stack_pages = n; t->prio = 8;
	G8(body) = 6; G32(body + 8) = G32(body + 12) = body + 8; G32(body + 16) = G32(body + 20) = body + 16; G32(body + 28) = top; G32(body + 32) = p << 12; G32(body + 40) = tls ? top - ((tls + 3) & ~3u) : 0; G8(body + 50) = 8; G8(body + 112) = 8; G32(body + 288) = PENDING; G32(body + 300) = 1000 + i * 4;
	sp &= ~15u; if (sys) { G32(sp -= 4) = arg; G32(sp -= 4) = start; } else G32(sp -= 4) = arg; G32(sp -= 4) = HLE(H_END);
	t->c.r[ESP] = sp; t->c.eip = sys ? sys : start; t->c.flags = IF | 2; t->c.mxcsr = 0x1F80; t->c.fcw = 0x27F; t->c.fs = KPCR; seh[i] = 0xFFFFFFFF; t->state = READY;
	return i;
}
static void thread_end(u32 code) {
	Thread *t = CUR; G8(t->body + 119) = 1; G32(t->body + 288) = code; G32(t->body + 4) = 1; t->state = GONE; cpu.look = 1;
	int i = obj_of(t->body); if (i) unref(i);
	LOG("thread %d ends: %x\n", now_, code);
}
static Thread *thread_of(u32 body) { for (int i = 0; i < THREADS; i++) if (thread[i].used && thread[i].body == body) return &thread[i]; return NULL; }

/* ---- interrupts: a function of the program is called in between */
static void call_in(u32 f, int n, const u32 *a, u32 level) {
	saved[deep].c = cpu; saved[deep++].irql = irql; irql = level; G8(KPCR + 0x24) = level;
	u32 sp = (cpu.r[ESP] - 256) & ~15u; while (n--) G32(sp -= 4) = a[n]; G32(sp -= 4) = HLE(H_RETURN); cpu.r[ESP] = sp; cpu.eip = f; cpu.fl = 0; cpu.flags = IF | 2;
}
static int dpc_add(u32 d, u32 a, u32 b) { if (G8(d + 2)) return 0; if (dpc_n == 64) return 0; G8(d + 2) = 1; G32(d + 20) = a; G32(d + 24) = b; dpcs[dpc_n++] = d; cpu.look = 1; return 1; }
static int timer_off(u32 t) { for (int i = 0; i < timer_n; i++) if (timers[i] == t) { timer_n--; timers[i] = timers[timer_n]; timer_at[i] = timer_at[timer_n]; G8(t + 3) = 0; return 1; } return 0; }
static int timer_on(u32 t, s64 due, u32 period, u32 dpc) {
	int was = timer_off(t); G32(t + 4) = 0; G32(t + 32) = dpc; G32(t + 36) = period; if (timer_n == 64) return was;
	u64 n = krnl_time(); timers[timer_n] = t; timer_at[timer_n++] = now_us() + (due <= 0 ? (u64)-due / 10 : (u64)due > n ? ((u64)due - n) / 10 : 0); G8(t + 3) = 1; cpu.look = 1; return was;
}
#define DATA_TICK (data_at + 0x40)
static u64 last_tick;
void krnl_tick(void) { u64 t = now_us() / 1000, n = krnl_time(); G32(DATA_TICK) = t; G32(data_at + 0x28) = n >> 32; G32(data_at + 0x20) = n; G32(data_at + 0x24) = n >> 32; u64 i = now_us() * 10; G32(data_at + 0x38) = i >> 32; G32(data_at + 0x30) = i; G32(data_at + 0x34) = i >> 32; }
u32 krnl_tick_at(void) { return DATA_TICK; }
static u64 slice;
static void look(void) {                            /* what has happened, and who runs now */
	u64 n = now_us(); hw_poll();
	if (n / 1000 != last_tick) { last_tick = n / 1000; krnl_tick(); }
	for (int i = 0; i < timer_n; i++) if (n >= timer_at[i]) {
		u32 t = timers[i], p = G32(t + 36), d = G32(t + 32); G32(t + 4) = 1; if (d) dpc_add(d, 0, 0);
		if (p) { timer_at[i] += (u64)p * 1000; if (timer_at[i] < n) timer_at[i] = n + 1; } else { timer_off(t); i--; }
	}
	if (cpu.flags & IF || CUR->state != READY) {
		u32 lines = hw_irqs();
		for (int i = 0; i < 32 && lines; i++) if (lines >> i & 1 && interrupt[i] && deep < 7) {
			u32 o = interrupt[i], lv = G32(o + 12); if (lv <= irql && irql) continue;
			u32 a[2] = { o, G32(o + 4) }; call_in(G32(o), 2, a, lv ? lv : 5); cpu.look = 1; return;
		}
	}
	if (irql < 2 && !deep && dpc_n) { u32 d = dpcs[0]; memmove(dpcs, dpcs + 1, --dpc_n * 4); G8(d + 2) = 0; u32 a[4] = { d, G32(d + 16), G32(d + 20), G32(d + 24) }; call_in(G32(d + 12), 4, a, 2); cpu.look = dpc_n || hw_irqs(); return; }
	if (deep) return;
	wait_check();
	if (irql < 2) {
		int best = -1, cur = now_; u32 why = 0; (void)why;
		for (int k = 0; k < THREADS; k++) { int i = (cur + k) % THREADS; Thread *t = &thread[i]; if (!t->used || t->state != READY || t->suspended) continue; if (best < 0 || t->prio > thread[best].prio) best = i; }
		if (best == cur && n - slice > 10000) { for (int k = 1; k < THREADS; k++) { int i = (cur + k) % THREADS; Thread *t = &thread[i]; if (t->used && t->state == READY && !t->suspended && t->prio == CUR->prio) { best = i; break; } } slice = n; }
		if (best >= 0 && best != cur) { slice = n; switch_to(best); }
	}
	for (int i = 0; i < THREADS; i++) if (thread[i].used && thread[i].state == GONE && i != now_) { pages_put(thread[i].stack); thread[i].used = 0; }
	Thread *t = CUR; if (t->used && t->state == READY && t->apcs) { u32 *q = t->apc[0]; u32 a[3] = { q[1], q[2], q[3] }, f = q[0]; t->apcs--; memmove(t->apc, t->apc + 1, sizeof t->apc[0] * t->apcs); call_in(f, 3, a, irql); saved[deep - 1].irql = irql; }
}
static u64 next_event(void) {
	u64 n = ~0ull; for (int i = 0; i < timer_n; i++) if (timer_at[i] < n) n = timer_at[i];
	for (int i = 0; i < THREADS; i++) if (thread[i].used && thread[i].state == WAITS && thread[i].until < n) n = thread[i].until;
	return n;
}
int krnl_run(void) {
	stop = 0;
	while (!stop) {
#ifdef HOST
		extern int host_stop; if (host_stop) return 0;
#endif
		cpu.look = 0; look(); if (stop) break;
		if (deep || (CUR->used && CUR->state == READY && !CUR->suspended)) cpu_go();
		else {
			int some = timer_n; for (int i = 0; i < THREADS; i++) some |= thread[i].used && thread[i].state != GONE; if (!some) return 0;
			u64 e = next_event(), n = now_us(); idle_us(e <= n ? 1 : e - n > 1000 ? 1000 : (u32)(e - n)); cpu_idle();
		}
		if (x86_bad) {
#if defined(DREAMCAST) && defined(STATS)
			void mem_check(void); mem_check();
#endif
			u32 e = cpu.eip; u8 *b = GP(e); say("cannot go on at %08x: %02x %02x %02x %02x %02x %02x %02x, thread %d, esp %08x\n", e, b[0], b[1], b[2], b[3], b[4], b[5], b[6], now_, cpu.r[ESP]); return -1; }
	}
	return stop == 1;
}

/* ---- names and paths */
static char link_from[64][48], link_to[64][260];
static void text(u32 s, char *to, int room) { u32 n = s ? G16(s) : 0, p = s ? G32(s + 4) : 0; if (n > (u32)room - 1) n = room - 1; if (n) memcpy(to, GP(p), n); to[n] = 0; }
static void text_make(u32 s, u32 p) { u32 n = 0; if (p) while (G8(p + n)) n++; G16(s) = n; G16(s + 2) = p ? n + 1 : 0; G32(s + 4) = p; }
static void resolve(char *p, int room) {            /* follows links, \??\D: for example */
	char t[520];
	for (int k = 0; k < 8; k++) {
		if (strncmp(p, "\\", 1) && p[0] && p[1] == ':') { snprintf(t, sizeof t, "\\??\\%s", p); snprintf(p, room, "%s", t); }
		int best = -1, bl = 0; for (int i = 0; i < 64; i++) { int l = strlen(link_from[i]); if (l > bl && !strncasecmp(p, link_from[i], l) && (!p[l] || p[l] == '\\')) { best = i; bl = l; } }
		if (best < 0) return;
		int l = strlen(link_to[best]); snprintf(t, sizeof t, "%s%s%s", link_to[best], p[bl] && l && link_to[best][l - 1] != '\\' ? "" : "", p[bl] == '\\' && l && link_to[best][l - 1] == '\\' ? p + bl + 1 : p + bl); snprintf(p, room, "%s", t);
	}
}
static void path_of(u32 attr, char *p, int room) {
	char n[520]; u32 root = G32(attr); text(G32(attr + 4), n, sizeof n); *p = 0;
	if (root == 0xFFFFFFFD) snprintf(p, room, "\\??\\%s", n); else if (root && by_handle(root, 0)) { const char *b = obj[by_handle(root, 0)].path; snprintf(p, room, "%s%s%s", b ? b : "", b && *n && b[strlen(b) - 1] != '\\' ? "\\" : "", n); } else snprintf(p, room, "%s", n);
	resolve(p, room);
}
static void io(u32 s, u32 st, u32 n) { if (s) { G32(s) = st; G32(s + 4) = n; } }
static u32 link_make(u32 from, u32 to) {
	char a[260], b[260]; text(from, a, sizeof a); text(to, b, sizeof b); for (int i = 0; i < 64; i++) if (!strcasecmp(link_from[i], a)) return TAKEN;
	for (int i = 0; i < 64; i++) if (!*link_from[i]) { snprintf(link_from[i], 48, "%.47s", a); snprintf(link_to[i], 260, "%s", b); LOG("link %s -> %s\n", a, b); return OK; } return NO_MEMORY;
}
static u32 file_open(u32 h, u32 attr, u32 iosb, u32 how, u32 opt) {
	char p[520]; path_of(attr, p, sizeof p); File f; int k = xfs_find(p, &f); u32 info = 1;
	LOG("file %s: %d, how %d\n", p, k, how);
	if (!k && (how == 0 || how == 2 || how == 3 || how == 5)) { if (xfs_make(p, &f, opt & 1)) { io(iosb, NO_PATH, 0); return NO_PATH; } k = f.kind; info = 2; }
	else if (!k) { io(iosb, NO_FILE, 0); return NO_FILE; }
	else if (how == 2) { io(iosb, TAKEN, 0); return TAKEN; }
	else if (how == 0 || how == 4 || how == 5) { if (k == AT_FILE) xfs_resize(&f, 0); info = 3; }
	if (k == AT_DIR && opt & 0x40) { io(iosb, IS_DIR, 0); return IS_DIR; }
	if (k == AT_FILE && opt & 1) { io(iosb, 0xC0000103, 0); return 0xC0000103; }
	int i = obj_new(T_FILE, 64); if (!i) return NO_MEMORY; obj[i].file = f; obj[i].path = strdup(p); G8(obj[i].body) = 0; G32(obj[i].body + 4) = 1; if (opt & 0x1000) obj[i].file.dirty = 1;
	W32(h, i << 2); io(iosb, OK, info); return OK;
}
static u32 file_info(const File *f, u64 pos, int class, u32 b, u32 n, u32 *len) {
	u32 attr = f->kind == AT_DIR ? 0x10 : f->disc ? 1 : 0x80, size = f->kind == AT_DIR ? 0 : f->size; memset(GP(b), 0, n); u64 t = time_base;
#define TIMES(at) for (int i_ = 0; i_ < 4; i_++) { G32((at) + i_ * 8) = t; G32((at) + i_ * 8 + 4) = t >> 32; }
	switch (class) {
	case 4: TIMES(b); G32(b + 32) = attr; *len = 40; return OK;
	case 5: G32(b) = (size + 2047) & ~2047u; G32(b + 8) = size; G32(b + 16) = 1; G8(b + 21) = f->kind == AT_DIR; *len = 24; return OK;
	case 6: G32(b) = f->start + f->node; *len = 8; return OK; case 14: G32(b) = pos; G32(b + 4) = pos >> 32; *len = 8; return OK;
	case 34: TIMES(b); G32(b + 32) = (size + 2047) & ~2047u; G32(b + 40) = size; G32(b + 48) = attr; *len = 56; return OK;
	case 16: case 17: *len = 4; return OK;
	}
	say("file information %d?\n", class); return BAD_PARAM;
}

/* ---- the program */
static struct { u32 base, size, entry, sections, count; } xbe;
static int section(u32 s, int on) {                 /* one that is not needed at the start comes when it is asked for */
	u32 va = G32(s + 4), vs = G32(s + 8), raw = G32(s + 12), rs = G32(s + 16);
	if (on) {
		if (G32(s + 24)++) return 0; File f; if (!xfs_find((char *)GP(G32(image_name + 4)), &f)) return -1;
		if (rs > vs) rs = vs; mem_zero(va, vs); if (rs && (!f.disc || raw + rs > f.size || mem_rom(va, rs, ((u64)f.start << 11) + raw, !(G32(s) & 1))) && xfs_read(&f, raw, va, rs) != (int)rs) return -1; cpu_forget(va, vs); return 0;
	}
	if (G32(s + 24) && !--G32(s + 24)) cpu_forget(va, vs); return 0;
}
static u32 data_export(int n) {
	switch (n) { case 16: case 22: case 30: case 31: case 64: case 70: case 71: case 240: case 249: case 259: return data_at + 0x400 + n; case 40: return data_at + 0x60; case 41: case 42: return data_at + 0x68;
	case 88: return data_at + 0x50; case 89: return data_at + 0x54; case 102: return data_at + 0x700; case 120: return data_at + 0x30; case 154: return data_at + 0x20; case 156: return DATA_TICK; case 157: return data_at + 0x44; case 162: return data_at + 0x80; case 164: return data_at + 0x48; case 245: return data_at + 0x600;
	case 322: return data_at + 0xB0; case 324: return data_at + 0xB8; case 326: return image_name; case 356: return data_at + 0xA0; }
	return data_at + 0x800;                         /* keys of the console: there are none */
}
int krnl_start(const char *path) {
	static u32 launch[1024]; int again = launch_page != 0; if (again) memcpy(launch, GP(launch_page), 4096);
	free(thread); thread = calloc(THREADS, sizeof *thread); if (!thread) return -1; now_ = 0;
	for (int i = 1; i < OBJECTS; i++) if (obj[i].type) { free(obj[i].name); free(obj[i].path); free(obj[i].mask); } memset(obj, 0, sizeof obj);
	memset(link_from, 0, sizeof link_from); memset(run, 0, sizeof run); memset(state, 0, sizeof state); memset(lent, 0, sizeof lent); memset(interrupt, 0, sizeof interrupt); taken = 0; irql = deep = dpc_n = timer_n = 0; pool_first = 0; x86_bad = 0; memset(seh, 255, sizeof seh);
	mem_free(0, REACH); cpu_forget(0, ~0u); top_page = HIGH; memset(&screen, 0, sizeof screen); hw_reset();
	memset(state, TAKEN_, 16); taken = 16; data_at = 0x2000; image_name = data_at + 0x900; mem_zero(0, 0x10000);
	G32(KPCR + 0x18) = KPCR; G32(KPCR + 0x1C) = KPCR; G32(KPCR + 0x20) = KPCR + 0x28; G32(data_at + 0x44) = 10000; G32(data_at + 0x60) = 3; G8(data_at + 0x54) = 1;
	G8(data_at + 0xB4) = 0xA1; G8(data_at + 0xB5) = 0xB1; static const u16 version[4] = { 1, 0, 5838, 1 }; memcpy(GP(data_at + 0xB8), version, 8);
	snprintf((char *)GP(data_at + 0x910), 600, "%s", path); text_make(image_name, data_at + 0x910); launch_page = 0;
	File f; if (xfs_find(path, &f) != AT_FILE) { say("no program %s\n", path); return -1; }
	static u8 head[4096] __attribute__((aligned(32))); mem_zero(0x10000, 4096); if (xfs_read(&f, 0, 0x10000, 4096) < 0x178 || memcmp(GP(0x10000), "XBEH", 4)) { say("%s is no program\n", path); return -1; }
	memcpy(head, GP(0x10000), 4096); u32 *h = (u32 *)(head + 0x100);
	u32 base = h[1], hs = h[2], image = h[3]; if (base != 0x10000 || image > 0x3000000 || hs > 0x100000) { say("unusual program: base %x, %x bytes\n", base, image); return -1; }
	u32 pages = (image + 4095) >> 12; memset(state + 16, TAKEN_, pages); run[16] = pages; taken += pages; programs_end = base + image;
	mem_zero(base + 4096, hs > 4096 ? hs - 4096 : 0); if (xfs_read(&f, 0, base, hs) != (int)hs) return -1;
	xbe.base = base; xbe.size = image; xbe.count = G32(base + 0x11C); xbe.sections = G32(base + 0x120);
	if (again) { launch_page = contiguous(4096, 0, ~0u, 4096); memcpy(GP(launch_page), launch, 4096); G32(data_at + 0x48) = launch_page; }
	u32 entry = G32(base + 0x128) ^ 0xA8FC57AB, thunk = G32(base + 0x158) ^ 0x5B6D40B6; if (entry - base >= image) { entry = G32(base + 0x128) ^ 0x94859D4B; thunk = G32(base + 0x158) ^ 0xEFB1F152; }
	if (entry - base >= image || thunk - base >= image) { say("no entry\n"); return -1; }
	for (u32 i = 0; i < xbe.count; i++) {
		u32 s = xbe.sections + i * 56, fl = G32(s), va = G32(s + 4), raw = G32(s + 12), vs = G32(s + 8), rs = G32(s + 16);
		G32(s + 24) = 0; LOG("section %.8s %08x %x/%x flags %x\n", (char *)GP(G32(s + 20)), va, rs, vs, fl);
		if (!(fl & 2)) continue; (void)raw; (void)vs; (void)rs;
		if (section(s, 1)) return -1;
	}
	{ u32 c = G32(base + 0x118); int k = 0; for (; k < 40; k++) { u32 x = G16(c + 12 + k * 2); if (!x) break; krnl_title[k] = x < 127 ? x : '?'; } krnl_title[k] = 0; }
	for (u32 t = thunk, v; (v = G32(t)); t += 4) { int n = v & 0x7FFFFFFF; if (n >= FUNCTIONS) continue; G32(t) = fn[n].args == 255 ? data_export(n) : HLE(n); mem_dirty(t); }
	u32 stack = G32(base + 0x130); int o = obj_new(T_THREAD, 320); int i = thread_new(obj[o].body, stack, 0, entry, 0, 0); if (i < 0) return -1;
	now_ = i; cpu = CUR->c; kpcr(); krnl_tick(); LOG("%s: entry %08x, %u KB\n", krnl_title, entry, image >> 10); return 0;
}

/* ---- SHA-1, which programs use for the names and the seals of what they save */
typedef struct { u32 h[5]; u64 n; u8 b[64]; } Sha;
static void sha_block(u32 *h, const u8 *p) {
	u32 w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4]; for (int i = 0; i < 16; i++) w[i] = p[i * 4] << 24 | p[i * 4 + 1] << 16 | p[i * 4 + 2] << 8 | p[i * 4 + 3];
	for (int i = 16; i < 80; i++) { u32 x = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]; w[i] = x << 1 | x >> 31; }
	for (int i = 0; i < 80; i++) { u32 f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999 : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1 : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC : (b ^ c ^ d) + 0xCA62C1D6, t = (a << 5 | a >> 27) + f + e + w[i]; e = d; d = c; c = b << 30 | b >> 2; b = a; a = t; }
	h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}
static void sha_init(Sha *s) { static const u32 i[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 }; memcpy(s->h, i, 20); s->n = 0; }
static void sha_add(Sha *s, const u8 *p, u32 n) { while (n--) { s->b[s->n++ & 63] = *p++; if (!(s->n & 63)) sha_block(s->h, s->b); } }
static void sha_end(Sha *s, u8 *o) { u64 n = s->n * 8; u8 x = 0x80; sha_add(s, &x, 1); x = 0; while ((s->n & 63) != 56) sha_add(s, &x, 1); for (int i = 7; i >= 0; i--) { x = n >> i * 8; sha_add(s, &x, 1); } for (int i = 0; i < 20; i++) o[i] = s->h[i >> 2] >> (24 - (i & 3) * 8); }

/* ---- text with numbers in it, for the messages of programs */
static int format(char *o, u32 room, u32 f, u32 a) {
	u32 n = 0;
#define OUT(c) do { if (n + 1 < room) o[n] = (c); n++; } while (0)
	for (u8 c; (c = G8(f++)); ) {
		if (c != '%') { OUT(c); continue; }
		char s[16], t[80]; int k = 0, l = 0; s[k++] = '%';
		while ((c = G8(f)) && strchr("-+ #0123456789.*lhIw", c)) { f++; if (c == 'l') { l++; continue; } if (c == 'h' || c == 'w') continue; if (c == 'I') { if (G8(f) == '6') { l = 2; f += 2; } continue; } if (c == '*') { k += snprintf(s + k, 8, "%d", (int)G32(a)); a += 4; continue; } if (k < 12) s[k++] = c; }
		if (!c) break; f++;
		if (c == 's' || c == 'Z') { u32 p = G32(a); a += 4; char q[200]; int i = 0; if (c == 'Z') text(p, q, sizeof q); else { if (p) while (i < 199 && G8(p + i)) { q[i] = G8(p + i); i++; } q[i] = 0; } s[k++] = 's'; s[k] = 0; char w[260]; snprintf(w, sizeof w, s, q); for (char *x = w; *x; x++) OUT(*x); continue; }
		if (strchr("fgeEG", c)) { union { u32 u[2]; double d; } d = { { G32(a), G32(a + 4) } }; a += 8; s[k++] = c; s[k] = 0; snprintf(t, sizeof t, s, d.d); }
		else if (strchr("diuxXcp", c)) { if (c == 'p') c = 'x'; if (l > 1) { s[k++] = 'l'; s[k++] = 'l'; s[k++] = c; s[k] = 0; snprintf(t, sizeof t, s, (long long)(G32(a) | (u64)G32(a + 4) << 32)); a += 8; } else { s[k++] = c; s[k] = 0; snprintf(t, sizeof t, s, (int)G32(a)); a += 4; } }
		else { t[0] = c; t[1] = 0; }
		for (char *x = t; *x; x++) OUT(*x);
	}
	if (room) o[n < room ? n : room - 1] = 0; return n;
}

/* ---- dates */
static void date(s64 t, s16 *f) {                   /* year, month, day, hour, minute, second, ms, weekday */
	s64 ms = t / 10000, d = ms / 86400000; u32 r = ms % 86400000; f[7] = (d + 1) % 7; f[3] = r / 3600000; f[4] = r / 60000 % 60; f[5] = r / 1000 % 60; f[6] = r % 1000;
	s64 z = d + 584694 - 306 + 60 - 60; z = d + 584388; s64 era = z / 146097; u32 doe = z - era * 146097, y = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * y + y / 4 - y / 100), m = (5 * doy + 2) / 153;
	f[2] = doy - (153 * m + 2) / 5 + 1; f[1] = m < 10 ? m + 3 : m - 9; f[0] = y + era * 400 + (f[1] <= 2);
}
static s64 undate(const s16 *f) { int y = f[0] - (f[1] <= 2); s64 era = y / 400; u32 yoe = y - era * 400, doy = (153 * (f[1] + (f[1] > 2 ? -3 : 9)) + 2) / 5 + f[2] - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy; s64 d = era * 146097 + doe - 584388; return (((d * 24 + f[3]) * 60 + f[4]) * 60 + f[5]) * 10000000ll + f[6] * 10000ll; }

/* ---- the functions. a: what was given to them */
static u32 mutant_release(u32 o) { Thread *t = CUR; if (G32(o + 24) != t->body) return NOT_OWNER; if ((s32)++G32(o + 4) > 0) G32(o + 24) = 0; cpu.look = 1; return OK; }
static void list_init(u32 l) { G32(l) = G32(l + 4) = l; }
static void head(u32 o, int type, u32 words, u32 state) { G32(o) = type | words << 16; G32(o + 4) = state; list_init(o + 8); }
static int named(u32 attr, int type) {              /* an object that is there already */
	if (!attr || !G32(attr + 4)) return 0; char n[200]; text(G32(attr + 4), n, sizeof n); if (!*n) return 0;
	for (int i = 1; i < OBJECTS; i++) if (obj[i].type == type && obj[i].name && !strcasecmp(obj[i].name, n)) { obj[i].refs++; obj[i].handles++; return i; } return 0;
}
static void name_it(int i, u32 attr) { char n[200]; if (attr && G32(attr + 4)) { text(G32(attr + 4), n, sizeof n); if (*n) obj[i].name = strdup(n); } }
static u32 setting(u32 i, u32 type, u32 to, u32 n, u32 len) {
	u32 v = 0; if (i == 7) v = 1 + (krnl_time() == 0); else if (i == 8) v = 0; else if (i == 9) v = 1; else if (i == 0x103) v = 0x00400100; else if (i == 0x104) v = 1; else if (i == 0x12) v = 0;
	if (to && n) memset(GP(to), 0, n); if (to && n >= 4) G32(to) = v; if (type) G32(type) = n == 4 ? 4 : 3; if (len) G32(len) = n; return OK;
}
static u8 low(u8 c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int compare(u32 a, u32 b, int fold) { u32 n = G16(a), m = G16(b), p = G32(a + 4), q = G32(b + 4); for (u32 i = 0; i < n && i < m; i++) { u8 x = G8(p + i), y = G8(q + i); if (fold) x = low(x), y = low(y); if (x != y) return x - y; } return n - m; }
static int compare_wide(u32 a, u32 b, int fold) { u32 n = G16(a), m = G16(b), p = G32(a + 4), q = G32(b + 4); for (u32 i = 0; i < n && i < m; i += 2) { u32 x = G16(p + i), y = G16(q + i); if (fold && x < 128) x = low(x); if (fold && y < 128) y = low(y); if (x != y) return x - y; } return n - m; }
static u32 dos_error(u32 s) { switch (s) { case 0: return 0; case TIMEOUT: return 1460; case BAD_HANDLE: return 6; case BAD_PARAM: return 87; case NO_FILE: return 2; case NO_PATH: return 3; case TAKEN: return 183; case NO_MEMORY: return 8; case END_OF_FILE: return 38; case NO_MORE: return 18; case NOT_OWNER: return 288; case DENIED: return 5; case PENDING: return 997; } return 317; }
static u32 level(u32 l) { u32 was = irql; irql = l & 31; G8(KPCR + 0x24) = irql; if (irql < was) cpu.look = 1; return was; }

static void call(int n, const u32 *a) {
	u32 v = 0; u32 *eax = &cpu.r[EAX], *edx = &cpu.r[EDX]; (void)edx; int i;
#define BY(h, t) if (!(i = by_handle(h, t))) { v = BAD_HANDLE; break; }
	switch (n) {
	/* picture */
	case 1: v = screen.address; break; case 4: screen.address = a[0]; break;
	case 2: if (a[3]) G32(a[3]) = a[1] == 6 ? 0x00400101 : 0; break;
	case 3: screen.mode = a[2]; screen.format = a[3]; screen.pitch = a[4]; screen.address = a[5]; screen.w = 640; screen.h = 480; LOG("mode %x format %x pitch %u at %08x\n", a[2], a[3], a[4], a[5]); nv_write(0xFD600800, a[5] & 0x03FFFFFF); break;
	/* messages */
	case 8: { char t[512]; format(t, sizeof t, a[0], cpu.r[ESP] + 8); say("%s", t); break; }
	case 5: case 6: say("the program stopped itself\n"); break;
	case 7: case 11: break;
	case 361: v = format(GP(a[0]), a[1], a[2], cpu.r[ESP] + 16); break; case 362: v = format(GP(a[0]), ~0u, a[1], cpu.r[ESP] + 12); break;
	case 363: v = format(GP(a[0]), a[1], a[2], a[3]); break; case 364: v = format(GP(a[0]), ~0u, a[1], a[2]); break;
	case 9: if (a[0]) G32(a[0]) = 0x60; if (a[1]) G32(a[1]) = 0; break;
	/* memory */
	case 14: case 15: v = pool_alloc(a[0]); break; case 17: pool_free(a[0]); break; case 23: v = G32(a[0] - 4) - 8; break;
	case 165: v = contiguous(a[0], 0, ~0u, 4096); break; case 166: v = contiguous(a[0], a[1], a[2], a[3]); break;
	case 167: { u32 p = pages_get((a[0] + 4095) >> 12, 16, top_page, 1, 0, TAKEN_); if (p) mem_zero(p << 12, a[0]); v = p << 12; break; }
	case 168: if (a[0] != ~0u) { } if (a[1]) G32(a[1]) = 0x10000; v = 0x83FF0000; break;
	case 169: { u32 k = (a[0] + 4095) >> 12, p = pages_get(k, 16, top_page, 1, 0, TAKEN_); if (p) { mem_zero(p << 12, k << 12); v = (p + k) << 12; } break; }
	case 170: pages_put(a[1] >> 12); break; case 171: pages_put((a[0] & MASK) >> 12); break; case 172: v = run[(a[0] & MASK) >> 12]; pages_put((a[0] & MASK) >> 12); break;
	case 173: v = a[0] & 0x03FFFFFF; break; case 174: v = (a[0] & MASK) >> 12 < PAGES && state[(a[0] & MASK) >> 12] == TAKEN_; break; case 175: case 176: case 178: case 182: break;
	case 177: v = a[0] >= 0xFD000000 ? a[0] : 0x80000000 | a[0]; break; case 183: break; case 179: v = 4; break; case 180: v = (u32)run[(a[0] & MASK) >> 12] << 12; break;
	case 181: if (a[0]) { u32 s = a[0]; G32(s + 4) = 0x4000; G32(s + 8) = 0x4000 - taken; G32(s + 12) = taken << 12; G32(s + 16) = taken << 12; G32(s + 20) = 0; G32(s + 24) = 16; G32(s + 28) = 16; G32(s + 32) = xbe.size >> 12; } break;
	case 184: {                                     /* NtAllocateVirtualMemory: address, zero bits, size, type, protection */
		u32 at = G32(a[0]), size = G32(a[2]), p = at >> 12, k = ((at & 4095) + size + 4095) >> 12; if (!size) { v = BAD_PARAM; break; } int commit = a[3] & 0x1000;
		if (at && !(a[3] & 0x2000)) { u32 x = 0; while (x < k && p + x < PAGES && !lent[p + x]) x++; if (x < k) { LOG("%x bytes at %x are lent\n", size, at); v = NO_MEMORY; break; } }
		if (at && p < PAGES && p + k <= PAGES && state[p]) { u32 more = 0; for (u32 x = 0; x < k; x++) more += commit && state[p + x] == RESERVED; if (taken + more > ALL_OF_IT) { LOG("no %x bytes more at %x\n", size, at); v = NO_MEMORY; break; }
			for (u32 x = 0; x < k; x++) if (commit && state[p + x] == RESERVED) { state[p + x] = TAKEN_; taken++; mem_zero((p + x) << 12, 4096); } }
		else { u32 want = k; k = (k + 15) & ~15u; u32 g = at ? 0 : commit || k < 0x400 ? pages_get(k, 16, top_page, 16, 0, commit ? TAKEN_ : RESERVED) : pages_get(k, HIGH, PAGES, 16, 0, RESERVED); if (!g && !at) g = pages_get(k, 16, PAGES, 16, 0, commit ? TAKEN_ : RESERVED); if (!g && !at && commit && taken + k <= ALL_OF_IT) g = borrow(k);
			if (at && p + k <= PAGES) { g = pages_get(k, p & ~15u, (p & ~15u) + k, 16, 0, commit ? TAKEN_ : RESERVED); } if (!g) { LOG("no %x bytes at %x\n", size, at); v = NO_MEMORY; break; } if (commit) mem_zero(g << 12, k << 12); p = g; if (commit) k = want; }
		G32(a[0]) = p << 12; G32(a[2]) = k << 12; break; }
	case 199: { u32 at = G32(a[0]), size = G32(a[1]), p = at >> 12; if (p >= PAGES) { v = BAD_PARAM; break; } if (a[2] & 0x8000) { u32 k = (u32)run[p] << 12; pages_put(p); G32(a[1]) = k; } else { u32 k = (size + 4095) >> 12; if (!size) k = run[p]; for (u32 x = 0; x < k; x++) if (state[p + x] == TAKEN_) { state[p + x] = RESERVED; taken--; } mem_free(p << 12, k << 12); } break; }
	case 204: if (a[3]) G32(a[3]) = a[2]; break;
	case 217: { u32 p = (a[0] & MASK) >> 12, b = a[1], s = p < PAGES ? state[p] : 0, k = 0; while (p + k < PAGES && state[p + k] == s) k++; u32 from = p; while (from && s && !run[from]) from--; G32(b) = p << 12; G32(b + 4) = s ? from << 12 : 0; G32(b + 8) = s ? 4 : 0; G32(b + 12) = k << 12; G32(b + 16) = s == TAKEN_ ? 0x1000 : s ? 0x2000 : 0x10000; G32(b + 20) = s == TAKEN_ ? 4 : 1; G32(b + 24) = s ? 0x20000 : 0; break; }
	/* settings, reset */
	case 24: v = setting(a[0], a[1], a[2], a[3], a[4]); break; case 29: case 25: break;
	case 45: if (a[3]) G32(a[3]) = a[0] == 0x20 && a[1] == 4 ? 1 : a[0] == 0x20 && a[1] == 1 ? 'P' : 0; break; case 50: break;
	case 46: if (!a[5] && a[3]) { memset(GP(a[3]), 0, a[4]); if (a[2] == 0x6C && a[4] >= 4) G32(a[3]) = 0x00000801 ; } break;
	case 47: case 365: case 366: break; case 358: v = 0; break; case 360: break; case 359: break;
	case 49: { if (verbose) for (u32 b = cpu.r[EBP], k = 0; k < 12 && b > 0x10000 && b < RAM_SIZE - 8; b = G32(b), k++) say("called from %08x (%x, %x, %x)\n", G32(b + 4), G32(b + 8), G32(b + 12), G32(b + 16)); LOG("return to the firmware: %d\n", a[0]); launch_page = G32(data_at + 0x48); stop = 2;
		if (launch_page) { char p[520], *s; snprintf(p, sizeof p, "%s", (char *)GP(launch_page + 8)); while ((s = strchr(p, ';'))) *s = '\\'; resolve(p, sizeof p); if (*p) { snprintf(krnl_next, sizeof krnl_next, "%s", p); stop = 1; } } cpu.look = 1; break; }
	case 95: case 96: say("the program gave up: %x\n", a[0]); stop = 2; cpu.look = 1; break;
	/* atomic ones: nobody is in between */
	case 19: { u64 x = G32(a[0]) | (u64)G32(a[0] + 4) << 32; u64 y = x + (a[1] | (u64)a[2] << 32); G32(a[0]) = y; G32(a[0] + 4) = y >> 32; *eax = x; *edx = x >> 32; return; }
	case 21: { u32 d = cpu.r[ECX], e = cpu.r[EDX]; u32 l = G32(d), h = G32(d + 4); if (l == G32(a[0]) && h == G32(a[0] + 4)) { G32(d) = G32(e); G32(d + 4) = G32(e + 4); } *eax = l; *edx = h; return; }
	case 51: v = G32(cpu.r[ECX]); if (v == a[0]) G32(cpu.r[ECX]) = cpu.r[EDX]; break; case 52: v = --G32(cpu.r[ECX]); break; case 53: v = ++G32(cpu.r[ECX]); break;
	case 54: v = G32(cpu.r[ECX]); G32(cpu.r[ECX]) = cpu.r[EDX]; break; case 55: v = G32(cpu.r[ECX]); G32(cpu.r[ECX]) = v + cpu.r[EDX]; break;
	case 56: v = G32(cpu.r[ECX]); G32(cpu.r[ECX]) = 0; G32(cpu.r[ECX] + 4) = 0; break; case 57: v = G32(cpu.r[ECX]); if (v) { G32(cpu.r[ECX]) = G32(v); G16(cpu.r[ECX] + 4)--; } break; case 58: v = G32(cpu.r[ECX]); G32(cpu.r[EDX]) = v; G32(cpu.r[ECX]) = cpu.r[EDX]; G16(cpu.r[ECX] + 4)++; break;
	case 32: { u32 l = cpu.r[ECX], e = cpu.r[EDX], f = G32(l); G32(e) = f; G32(e + 4) = l; G32(f + 4) = e; G32(l) = e; v = f == l ? 0 : f; break; }
	case 33: { u32 l = cpu.r[ECX], e = cpu.r[EDX], f = G32(l + 4); G32(e) = l; G32(e + 4) = f; G32(f) = e; G32(l + 4) = e; v = f == l ? 0 : f; break; }
	case 34: { u32 l = cpu.r[ECX], e = G32(l); if (e == l) break; G32(l) = G32(e); G32(G32(e) + 4) = l; v = e; break; }
	/* locks for readers and writers: one thread after the other */
	case 18: memset(GP(a[0]), 0, 64); G32(a[0]) = ~0u; break; case 12: case 13: case 28: break;
	case 35: v = 16; break; case 36: case 37: break;
	/* interrupts */
	case 44: if (a[1]) G8(a[1]) = 26 - a[0]; v = a[0] + 0x30; break;
	case 109: { u32 o = a[0]; G32(o) = a[1]; G32(o + 4) = a[2]; G32(o + 8) = a[3] - 0x30; G32(o + 12) = a[4]; G8(o + 16) = 0; break; }
	case 98: { u32 l = G32(a[0] + 8) & 31; v = !interrupt[l]; interrupt[l] = a[0]; G8(a[0] + 16) = 1; cpu.look = 1; break; } case 100: v = interrupt[G32(a[0] + 8) & 31] == a[0]; interrupt[G32(a[0] + 8) & 31] = 0; G8(a[0] + 16) = 0; break;
	case 39: case 43: case 38: case 48: break;
	case 103: v = irql; break; case 129: v = level(2); break; case 130: v = level(28); break; case 160: v = level(cpu.r[ECX]); break; case 161: level(cpu.r[ECX]); break; case 163: break;
	case 101: case 122: break; case 121: v = deep != 0; break;
	case 107: { u32 d = a[0]; G16(d) = 0x13; G8(d + 2) = 0; G32(d + 12) = a[1]; G32(d + 16) = a[2]; break; } case 119: v = dpc_add(a[0], a[1], a[2]); break;
	case 137: v = G8(a[0] + 2); G8(a[0] + 2) = 0; for (i = 0; i < dpc_n; i++) if (dpcs[i] == a[0]) { memmove(dpcs + i, dpcs + i + 1, (--dpc_n - i) * 4); break; } break;
	case 153: { u32 x[1] = { a[2] }; u32 ret = cpu.eip; (void)ret; /* KeSynchronizeExecution: call it, nothing can come in between */ cpu.r[ESP] -= 4; G32(cpu.r[ESP]) = x[0]; cpu.r[ESP] -= 4; G32(cpu.r[ESP]) = cpu.eip; cpu.eip = a[1]; return; }
	case 139: case 142: break; case 151: break;
	/* time */
	case 125: { u64 t = now_us() * 10; *eax = t; *edx = t >> 32; return; } case 126: { u64 t = rdtsc_(); *eax = t; *edx = t >> 32; return; } case 127: *eax = 733333333; *edx = 0; return;
	case 128: { u64 t = krnl_time(); G32(a[0]) = t; G32(a[0] + 4) = t >> 32; break; }
	case 304: { s64 t = undate(GP(a[0])); G32(a[1]) = t; G32(a[1] + 4) = (u64)t >> 32; v = 1; break; } case 305: date(G32(a[0]) | (u64)G32(a[0] + 4) << 32, GP(a[1])); break;
	case 228: krnl_set_time(G32(a[0]) | (u64)G32(a[0] + 4) << 32); break;
	/* what is waited for */
	case 108: head(a[0], a[1] & 1, 4, a[2] & 255); break; case 110: head(a[0], 2, 8, a[1] & 255 ? 0 : 1); G32(a[0] + 24) = a[1] & 255 ? CUR->body : 0; G8(a[0] + 28) = 0; break;
	case 112: head(a[0], 5, 5, a[1]); G32(a[0] + 16) = a[2]; break; case 113: head(a[0], 8 + (a[1] & 1), 10, 0); G32(a[0] + 32) = 0; break;
	case 111: head(a[0], 4, 10, 0); list_init(a[0] + 16); break; case 106: G8(a[0] + 3) = 0; list_init(a[0] + 4); break;
	case 138: v = G32(a[0] + 4); G32(a[0] + 4) = 0; break; case 145: case 146: v = n == 145 ? G32(a[0] + 4) : 0; G32(a[0] + 4) = 1; cpu.look = 1; break;
	case 123: v = G32(a[0] + 4); G32(a[0] + 4) = 1; wait_check(); G32(a[0] + 4) = 0; break;
	case 131: if (!(v = mutant_release(a[0]))) v = 0; break; case 132: v = G32(a[0] + 4); G32(a[0] + 4) = v + a[2]; cpu.look = 1; break;
	case 149: v = timer_on(a[0], (s64)(a[1] | (u64)a[2] << 32), 0, a[3]); break; case 150: v = timer_on(a[0], (s64)(a[1] | (u64)a[2] << 32), a[3], a[4]); break; case 97: v = timer_off(a[0]); break;
	case 99: v = wait_for(0, NULL, 0, a[2], a[1] & 255); break; case 238: cpu.look = 1; slice = 0; break;
	case 159: v = wait_for(1, a, 0, a[4], a[3] & 255); break; case 158: { u32 o[MOST]; for (i = 0; i < (int)a[0] && i < MOST; i++) o[i] = G32(a[1] + i * 4); v = wait_for(i, o, !a[2], a[6], a[5] & 255); break; }
	case 233: BY(a[0], 0); { u32 o = obj[i].body; v = wait_for(1, &o, 0, a[2], a[1] & 255); } break; case 234: BY(a[0], 0); { u32 o = obj[i].body; v = wait_for(1, &o, 0, a[3], a[2] & 255); } break;
	case 235: { u32 o[MOST]; int k; for (k = 0; k < (int)a[0] && k < MOST; k++) { i = by_handle(G32(a[1] + k * 4), 0); if (!i) break; o[k] = obj[i].body; } if (k < (int)a[0]) { v = BAD_HANDLE; break; } v = wait_for(k, o, !a[2], a[5], a[4] & 255); break; }
	case 230: BY(a[0], 0); G32(obj[i].body + 4) = 1; cpu.look = 1; BY(a[1], 0); { u32 o = obj[i].body; v = wait_for(1, &o, 0, a[4], a[3] & 255); } break;
	case 189: if ((i = named(a[1], T_EVENT))) v = 0x40000000; else { i = obj_new(T_EVENT, 16); if (!i) { v = NO_MEMORY; break; } head(obj[i].body, a[2] & 1, 4, a[3] & 255); name_it(i, a[1]); } G32(a[0]) = i << 2; break;
	case 192: if ((i = named(a[1], T_MUTANT))) v = 0x40000000; else { i = obj_new(T_MUTANT, 32); if (!i) { v = NO_MEMORY; break; } head(obj[i].body, 2, 8, a[2] & 255 ? 0 : 1); G32(obj[i].body + 24) = a[2] & 255 ? CUR->body : 0; name_it(i, a[1]); } G32(a[0]) = i << 2; break;
	case 193: if ((i = named(a[1], T_SEMAPHORE))) v = 0x40000000; else { i = obj_new(T_SEMAPHORE, 20); if (!i) { v = NO_MEMORY; break; } head(obj[i].body, 5, 5, a[2]); G32(obj[i].body + 16) = a[3]; name_it(i, a[1]); } G32(a[0]) = i << 2; break;
	case 194: i = obj_new(T_TIMER, 48); if (!i) { v = NO_MEMORY; break; } head(obj[i].body, 8 + (a[2] & 1), 10, 0); G32(a[0]) = i << 2; break;
	case 186: BY(a[0], T_EVENT); G32(obj[i].body + 4) = 0; break; case 205: BY(a[0], T_EVENT); if (a[1]) G32(a[1]) = G32(obj[i].body + 4); G32(obj[i].body + 4) = 1; wait_check(); G32(obj[i].body + 4) = 0; break;
	case 225: BY(a[0], T_EVENT); if (a[1]) G32(a[1]) = G32(obj[i].body + 4); G32(obj[i].body + 4) = 1; cpu.look = 1; break;
	case 221: BY(a[0], T_MUTANT); if (a[1]) G32(a[1]) = G32(obj[i].body + 4); v = mutant_release(obj[i].body); break;
	case 222: BY(a[0], T_SEMAPHORE); { u32 o = obj[i].body, was = G32(o + 4); if (was + a[1] > G32(o + 16)) { v = 0xC0000047; break; } if (a[2]) G32(a[2]) = was; G32(o + 4) = was + a[1]; cpu.look = 1; } break;
	case 229: BY(a[0], T_TIMER); { u32 was = timer_on(obj[i].body, (s64)(G32(a[1]) | (u64)G32(a[1] + 4) << 32), a[6], 0); if (a[7]) G8(a[7]) = was; } break; case 185: BY(a[0], T_TIMER); { u32 was = timer_off(obj[i].body); if (a[1]) G8(a[1]) = was; } break;
	case 209: BY(a[0], T_EVENT); G32(a[1]) = G8(obj[i].body); G32(a[1] + 4) = G32(obj[i].body + 4); break; case 213: BY(a[0], T_MUTANT); G32(a[1]) = G32(obj[i].body + 4); G8(a[1] + 4) = G32(obj[i].body + 24) == CUR->body; G8(a[1] + 5) = 0; break; case 214: BY(a[0], T_SEMAPHORE); G32(a[1]) = G32(obj[i].body + 4); G32(a[1] + 4) = G32(obj[i].body + 16); break;
	case 187: if (!(i = by_handle(a[0], 0))) { v = BAD_HANDLE; break; } if (obj[i].handles) obj[i].handles--; unref(i); break;
	case 197: BY(a[0], 0); obj[i].refs++; obj[i].handles++; G32(a[1]) = i << 2; break;
	case 246: BY(a[0], 0); obj[i].refs++; G32(a[2]) = obj[i].body; break; case 243: case 247: v = NO_FILE; break; case 250: if ((i = obj_of(cpu.r[ECX]))) unref(i); break; case 251: if ((i = obj_of(cpu.r[ECX]))) obj[i].refs++; break; case 248: if ((i = obj_of(a[0]))) obj[i].refs++; break;
	case 244: if (!(i = obj_of(a[0]))) { v = BAD_PARAM; break; } obj[i].refs++; obj[i].handles++; G32(a[2]) = i << 2; break;
	/* critical sections */
	case 291: head(a[0], 1, 4, 0); G32(a[0] + 16) = ~0u; G32(a[0] + 20) = G32(a[0] + 24) = 0; break; case 292: break;
	case 277: case 278: { u32 c = a[0], t = CUR->body; if ((s32)G32(c + 16) < 0) { G32(c + 16) = 0; G32(c + 20) = 1; G32(c + 24) = t; } else if (G32(c + 24) == t) { G32(c + 16)++; G32(c + 20)++; } else { CUR->crit = 1; wait_for(1, a, 0, 0, 0); } break; }
	case 294: case 295: { u32 c = a[0]; if (!--G32(c + 20)) { G32(c + 24) = 0; G32(c + 16) = ~0u; for (i = 0; i < THREADS; i++) if (thread[i].used && thread[i].state == WAITS && thread[i].crit && thread[i].on[0] == c) { cpu.look = 1; break; } } else G32(c + 16)--; break; }
	case 306: { u32 c = a[0], t = CUR->body; if ((s32)G32(c + 16) < 0) { G32(c + 16) = 0; G32(c + 20) = 1; G32(c + 24) = t; v = 1; } else if (G32(c + 24) == t) { G32(c + 16)++; G32(c + 20)++; v = 1; } break; }
	/* threads */
	case 104: v = CUR->body; break;
	case 255: case 254: {
		static const u32 none = 0; const u32 x254[10] = { a[0], 0, 0, 0, a[1], a[2], a[3], 0, 0, none }; const u32 *x = n == 255 ? a : x254;
		i = obj_new(T_THREAD, 320 + x[1]); if (!i) { v = NO_MEMORY; break; } u32 st = x[2] ? x[2] : G32(xbe.base + 0x130); int t = thread_new(obj[i].body, st, x[3], x[5], x[6], x[9]); if (t < 0) { unref(i); v = NO_MEMORY; break; }
		obj[i].refs++; thread[t].suspended = (x[7] & 255) != 0; G32(x[0]) = i << 2; if (x[4]) G32(x[4]) = G32(obj[i].body + 300); LOG("thread %d at %08x, system %08x, stack %x, tls %x\n", t, x[5], x[9], x[2], x[3]); cpu.look = 1; break; }
	case 258: thread_end(a[0]); break; case 257: break; case 256: v = PENDING; break;
	case 143: { Thread *t = thread_of(a[0]); v = t ? t->prio - 8 : 0; if (t) { int p = 8 + (s32)a[1]; t->prio = p < 1 ? 1 : p > 31 ? 31 : p; G8(a[0] + 112) = G8(a[0] + 50) = t->prio; cpu.look = 1; } break; }
	case 124: { Thread *t = thread_of(a[0]); v = t ? t->prio - 8 : 0; break; } case 148: { Thread *t = thread_of(a[0]); v = t ? t->prio : 0; if (t) t->prio = a[1]; cpu.look = 1; break; } case 144: case 94: case 147: break;
	case 224: BY(a[0], T_THREAD); { Thread *t = thread_of(obj[i].body); if (a[1]) G32(a[1]) = t ? t->suspended : 0; if (t && t->suspended) t->suspended--; cpu.look = 1; } break;
	case 231: BY(a[0], T_THREAD); { Thread *t = thread_of(obj[i].body); if (a[1]) G32(a[1]) = t ? t->suspended : 0; if (t) t->suspended++; cpu.look = 1; } break;
	case 140: { Thread *t = thread_of(a[0]); v = t ? t->suspended : 0; if (t && t->suspended) t->suspended--; cpu.look = 1; break; } case 152: { Thread *t = thread_of(a[0]); v = t ? t->suspended : 0; if (t) t->suspended++; cpu.look = 1; break; }
	case 206: BY(a[0], T_THREAD); { Thread *t = thread_of(obj[i].body); if (t && t->apcs < 8) { memcpy(t->apc[t->apcs++], a + 1, 16); cpu.look = 1; } } break;
	case 105: { u32 o = a[0]; G16(o) = 0x12; G8(o + 2) = a[5]; G8(o + 3) = 0; G32(o + 4) = a[1]; G32(o + 16) = a[2]; G32(o + 20) = a[3]; G32(o + 24) = a[4]; G32(o + 28) = a[6]; break; }
	case 118: { Thread *t = thread_of(G32(a[0] + 4)); if (t && t->apcs < 8 && G32(a[0] + 24)) { u32 x[4] = { G32(a[0] + 24), G32(a[0] + 28), a[1], a[2] }; memcpy(t->apc[t->apcs++], x, 16); cpu.look = 1; v = 1; } break; }
	/* files */
	case 67: v = link_make(a[0], a[1]); break; case 69: { char p[260]; text(a[0], p, sizeof p); v = NO_FILE; for (i = 0; i < 64; i++) if (*p && !strcasecmp(p, link_from[i])) { link_from[i][0] = 0; v = OK; } break; }
	case 190: v = file_open(a[0], a[2], a[3], a[7], a[8]); break; case 66: v = file_open(a[0], a[2], a[3], a[7], a[8]); break; case 202: v = file_open(a[0], a[2], a[3], 1, a[5]); break;
	case 219: case 236: BY(a[0], T_FILE); {
		u64 at = a[7] && G32(a[7] + 4) != 0xFFFFFFFF ? G32(a[7]) | (u64)G32(a[7] + 4) << 32 : obj[i].pos; int k = n == 219 ? xfs_read(&obj[i].file, at, a[5], a[6]) : xfs_write(&obj[i].file, at, a[5], a[6]);
		if (k < 0) v = n == 219 ? 0xC0000013 : 0xC000007F; else if (!k && a[6] && n == 219) v = END_OF_FILE; if (k > 0) obj[i].pos = at + k; io(a[4], v, k > 0 ? k : 0); if (n == 219 && k > 0) cpu_forget(a[5], k);
		if (a[1]) { int e = by_handle(a[1], 0); if (e) { G32(obj[e].body + 4) = 1; cpu.look = 1; } } if (a[2] && CUR->apcs < 8) { u32 x[4] = { a[2], a[3], a[4], 0 }; memcpy(CUR->apc[CUR->apcs++], x, 16); cpu.look = 1; } break; }
	case 220: case 237: BY(a[0], T_FILE); { u64 at = a[7] ? G32(a[7]) | (u64)G32(a[7] + 4) << 32 : obj[i].pos; u32 left = a[6], done = 0; for (u32 s = a[5]; left; s += 4) { u32 k = left < 4096 ? left : 4096; int r = n == 220 ? xfs_read(&obj[i].file, at, G32(s), k) : xfs_write(&obj[i].file, at, G32(s), k); if (r <= 0) break; done += r; at += r; left -= k; } v = done ? OK : END_OF_FILE; io(a[4], v, done); obj[i].pos = at; if (a[1]) { int e = by_handle(a[1], 0); if (e) G32(obj[e].body + 4) = 1; cpu.look = 1; } break; }
	case 211: BY(a[0], T_FILE); { u32 l = 0; v = file_info(&obj[i].file, obj[i].pos, a[4], a[2], a[3], &l); io(a[1], v, l); } break;
	case 210: { char p[520]; path_of(a[0], p, sizeof p); File f; u32 l; if (!xfs_find(p, &f)) { v = NO_FILE; break; } v = file_info(&f, 0, 34, a[1], 56, &l); break; }
	case 226: BY(a[0], T_FILE); io(a[1], OK, 0); switch (a[4]) { case 14: obj[i].pos = G32(a[2]) | (u64)G32(a[2] + 4) << 32; break; case 20: xfs_resize(&obj[i].file, G32(a[2])); break; case 13: obj[i].file.dirty = G8(a[2]); break; } break;
	case 218: BY(a[0], T_FILE); { int d = obj[i].file.disc; memset(GP(a[2]), 0, a[3]); switch (a[4]) { case 1: G32(a[2] + 8) = 0x12345678; break; case 3: G32(a[2]) = d ? 0x1000 : 0x10000; G32(a[2] + 8) = d ? 0 : 0x8000; G32(a[2] + 16) = d ? 1 : 32; G32(a[2] + 20) = d ? 2048 : 512; break; case 4: G32(a[2]) = d ? 2 : 7; break; case 5: G32(a[2]) = 3; G32(a[2] + 4) = 255; break; } io(a[1], OK, a[3]); } break;
	case 75: case 76: if (!(i = obj_of(a[0]))) { v = BAD_HANDLE; break; } if (n == 75) { u32 l = 0; v = file_info(&obj[i].file, obj[i].pos, a[1], a[3], a[2], &l); if (a[4]) G32(a[4]) = l; } break;
	case 207: BY(a[0], T_FILE); {
		struct Object *o = &obj[i]; char m[260]; if (a[8]) { text(a[8], m, sizeof m); if (*m) { free(o->mask); o->mask = strdup(m); } } if (a[9] & 255) o->listed = 0; static Entry e;
		for (;;) { if (!xfs_entry(&o->file, o->listed++, &e)) { v = o->listed == 1 ? NO_FILE : NO_MORE; o->listed--; break; }
			const char *q = o->mask; if (q && strcmp(q, "*") && strcmp(q, "*.*")) { const char *x = e.name, *star = NULL, *back = NULL; while (*x) { if (*q == '*') { star = ++q; back = x; } else if (*q == '?' || low(*q) == low(*x)) { q++; x++; } else if (star) { q = star; x = ++back; } else break; } while (*q == '*') q++; if (*x || *q) continue; }
			u32 b = a[5], l = strlen(e.name); u64 t = time_base; memset(GP(b), 0, 64); TIMES(b + 8); G32(b + 40) = e.size; G32(b + 48) = (e.size + 2047) & ~2047u; G32(b + 56) = e.dir ? 0x10 : o->file.disc ? 1 : 0x80; G32(b + 60) = l; memcpy(GP(b + 64), e.name, l); io(a[4], OK, 64 + l); break; }
		if (v) io(a[4], v, 0); break; }
	case 195: { char p[520]; path_of(a[0], p, sizeof p); File f; if (!xfs_find(p, &f)) { v = NO_FILE; break; } xfs_delete(&f); break; }
	case 198: io(a[1], OK, 0); break; case 196: case 200: io(a[4], OK, 0); if (n == 196 && a[8]) { memset(GP(a[8]), 0, a[9]);
		if (a[5] == 0x70000 && a[9] >= 24) { G32(a[8]) = 1; G32(a[8] + 8) = 12; G32(a[8] + 12) = 1; G32(a[8] + 16) = 1536000; G32(a[8] + 20) = 512; }      /* geometry */
		if (a[5] == 0x74004 && a[9] >= 28) { G32(a[8] + 8) = 750u << 20; G32(a[8] + 20) = 1; G8(a[8] + 26) = 1; } } break;                                  /* partition */
	case 90: case 91: break;
	case 203: { char p[520]; u32 r = G32(a[1]); text(G32(a[1] + 4), p, sizeof p); char q[540]; snprintf(q, sizeof q, "%s%s", r == 0xFFFFFFFD ? "\\??\\" : "", p); v = NO_FILE; for (int k = 0; k < 64; k++) if (*link_from[k] && !strcasecmp(link_from[k], q)) { i = obj_new(T_LINK, 16); obj[i].listed = k; G32(a[0]) = i << 2; v = OK; } break; }
	case 215: BY(a[0], T_LINK); { const char *t = link_to[obj[i].listed]; u32 l = strlen(t), s = a[1]; if (a[2]) G32(a[2]) = l; if (l > G16(s + 2)) { v = 0xC0000023; break; } memcpy(GP(G32(s + 4)), t, l); G16(s) = l; } break;
	case 201: i = obj_new(T_DIR, 16); G32(a[0]) = i << 2; break; case 188: i = obj_new(T_DIR, 16); G32(a[0]) = i << 2; break;
	case 208: BY(a[0], T_DIR); { int k = (a[3] & 255) ? 0 : (int)G32(a[4]); while (k < 64 && !*link_from[k]) k++; if (k >= 64) { v = 0x8000001A; break; } const char *nme = link_from[k]; if (!strncmp(nme, "\\??\\", 4)) nme += 4; u32 l = strlen(nme), b = a[1]; G16(b) = l; G16(b + 2) = l + 1; G32(b + 4) = b + 12; G32(b + 8) = 6; memcpy(GP(b + 12), nme, l + 1); G32(a[4]) = k + 1; if (a[5]) G32(a[5]) = 12 + l; } break;
	/* text */
	case 289: text_make(a[0], a[1]); break; case 290: { u32 l = 0; if (a[1]) while (G16(a[1] + l)) l += 2; G16(a[0]) = l; G16(a[0] + 2) = l + 2; G32(a[0] + 4) = a[1]; break; }
	case 271: v = compare_wide(a[0], a[1], a[2] & 255); break; case 280: v = !compare_wide(a[0], a[1], a[2] & 255); break; case 270: v = compare(a[0], a[1], a[2] & 255); break; case 279: v = !compare(a[0], a[1], a[2] & 255); break; case 272: case 273: { u32 l = a[1] ? G16(a[1]) : 0; if (l > G16(a[0] + 2)) l = G16(a[0] + 2); memcpy(GP(G32(a[0] + 4)), a[1] ? GP(G32(a[1] + 4)) : "", l); G16(a[0]) = l; break; }
	case 261: case 262: { u32 d = a[0], s = a[1], k = G16(d), l = G16(s); if (k + l > G16(d + 2)) { v = 0xC0000023; break; } memcpy(GP(G32(d + 4) + k), GP(G32(s + 4)), l); G16(d) = k + l; break; }
	case 263: { u32 d = a[0], k = G16(d), l = 0; while (a[1] && G16(a[1] + l)) l += 2; if (k + l > G16(d + 2)) { v = 0xC0000023; break; } memcpy(GP(G32(d + 4) + k), GP(a[1]), l); G16(d) = k + l; break; }
	case 274: { u32 l = 0; while (G16(a[1] + l)) l += 2; u32 q = pool_alloc(l + 2); if (!q) break; memcpy(GP(q), GP(a[1]), l + 2); G16(a[0]) = l; G16(a[0] + 2) = l + 2; G32(a[0] + 4) = q; v = 1; break; }
	case 276: case 314: { u32 l = G16(a[1]), d = a[0]; if (a[2] & 255) { G16(d + 2) = l; G32(d + 4) = pool_alloc(l); } G16(d) = l; for (u32 k = 0; k < l; k += 2) { u32 c = G16(G32(a[1] + 4) + k); if (n == 314 ? c >= 'a' && c <= 'z' : c >= 'A' && c <= 'Z') c ^= 32; G16(G32(d + 4) + k) = c; } break; }
	case 309: { u32 q = G32(a[0] + 4), e = q + G16(a[0]), b = a[1]; int neg = 0; while (q < e && G16(q) <= 32) q += 2; if (q < e && (G16(q) == '-' || G16(q) == '+')) { neg = G16(q) == '-'; q += 2; } if (!b) { b = 10; if (q + 2 < e && G16(q) == '0') { u32 c = G16(q + 2) | 32; b = c == 'x' ? 16 : c == 'o' ? 8 : c == 'b' ? 2 : 10; if (b != 10) q += 4; } } u32 x = 0; for (; q < e; q += 2) { u32 c = G16(q) | 32, d = c >= 'a' ? c - 'a' + 10 : G16(q) - '0'; if (d >= b) break; x = x * b + d; } G32(a[2]) = neg ? -x : x; break; }
	case 293: { char t[40]; int l = a[1] == 16 ? snprintf(t, 40, "%x", a[0]) : snprintf(t, 40, "%u", a[0]); if (l * 2 > G16(a[2] + 2)) { v = 0xC0000023; break; } for (i = 0; i <= l && i * 2 < G16(a[2] + 2); i++) G16(G32(a[2] + 4) + i * 2) = t[i]; G16(a[2]) = l * 2; break; }
	case 308: case 260: { u32 d = a[0], s = a[1]; int up = n == 308; u32 l = up ? G16(s) / 2 : G16(s) * 2; if (a[2] & 255) { G16(d + 2) = l + 2; G32(d + 4) = pool_alloc(l + 2); } for (u32 k = 0; k < (up ? l : l / 2); k++) if (up) G8(G32(d + 4) + k) = G16(G32(s + 4) + k * 2); else G16(G32(d + 4) + k * 2) = G8(G32(s + 4) + k); G16(d) = l; if (up) G8(G32(d + 4) + l) = 0; else G16(G32(d + 4) + l) = 0; break; }
	case 286: case 287: if (G32(a[0] + 4)) pool_free(G32(a[0] + 4)); memset(GP(a[0]), 0, 8); break;
	case 316: v = a[0] & 255; if (v >= 'a' && v <= 'z') v -= 32; break; case 296: v = a[0] & 255; if (v >= 'A' && v <= 'Z') v += 32; break; case 313: case 275: v = a[0] & 0xFFFF; if (n == 313 ? v >= 'a' && v <= 'z' : v >= 'A' && v <= 'Z') v ^= 32; break;
	case 317: for (u32 k = 0; k < G16(a[1]); k++) { u8 c = G8(G32(a[1] + 4) + k); G8(G32(a[0] + 4) + k) = c >= 'a' && c <= 'z' ? c - 32 : c; } G16(a[0]) = G16(a[1]); break;
	case 299: case 310: for (u32 k = 0, m = 0; m < a[n == 299 ? 4 : 4] && k < a[1]; k++, m++) { if (n == 299) G16(a[0] + k * 2) = G8(a[3] + m); else G8(a[0] + k) = G16(a[3] + m * 2); if (a[2]) G32(a[2]) = n == 299 ? k * 2 + 2 : k + 1; } break;
	case 300: if (a[0]) G32(a[0]) = a[2] * 2; break; case 311: if (a[0]) G32(a[0]) = a[2] / 2; break;
	case 268: { u32 k = 0; while (k < a[2] && G8(a[0] + k) == G8(a[1] + k)) k++; v = k; break; } case 269: { u32 k = 0; while (k < a[1] && G32(a[0] + k) == a[2]) k += 4; v = k; break; }
	case 284: for (u32 k = 0; k + 3 < a[1]; k += 4) G32(a[0] + k) = a[2]; break; case 285: memset(GP(a[0]), a[2], a[1]); break; case 298: memmove(GP(a[0]), GP(a[1]), a[2]); break; case 320: memset(GP(a[0]), 0, a[1]); break;
	case 301: v = dos_error(a[0]); break; case 302: case 303: case 26: case 27: say("the program reports an exception: %x\n", n == 303 || n == 27 ? a[0] : G32(a[0])); if (n == 302 || n == 26) { stop = 2; cpu.look = 1; } break;
	case 307: v = __builtin_bswap32(cpu.r[ECX]); break; case 318: v = __builtin_bswap16(cpu.r[ECX]); break; case 264: case 265: break;
	case 281: { u64 y = (a[0] | (u64)a[1] << 32) * (s64)(s32)a[2]; *eax = y; *edx = y >> 32; return; }
	case 283: { s64 x = (s64)(a[0] | (u64)a[1] << 32); u64 y = x < 0 ? -(u64)x : (u64)x, m = a[2] | (u64)a[3] << 32, yl = (u32)y, yh = y >> 32, ml = (u32)m, mh = m >> 32, c = yl * mh + (yl * ml >> 32), d = yh * ml + (u32)c; y = (yh * mh + (c >> 32) + (d >> 32)) >> (a[4] & 63); if (x < 0) y = -y; *eax = y; *edx = y >> 32; return; }
	case 282: { u64 x = a[0] | (u64)a[1] << 32; u32 d = a[2]; if (!d) break; u64 q = x / d; if (a[3]) G32(a[3]) = x % d; *eax = q; *edx = q >> 32; return; }
	/* the program itself */
	case 327: v = section(a[0], 1) ? BAD : OK; break; case 328: section(a[0], 0); break;
	/* seals */
	case 335: sha_init(GP(a[0])); break; case 336: sha_add(GP(a[0]), GP(a[1]), a[2]); break; case 337: sha_end(GP(a[0]), GP(a[1])); break;
	case 340: { u8 k[64] = { 0 }, x[64]; Sha s; u8 d[20]; memcpy(k, GP(a[0]), a[1] < 64 ? a[1] : 64); for (i = 0; i < 64; i++) x[i] = k[i] ^ 0x36; sha_init(&s); sha_add(&s, x, 64); if (a[2]) sha_add(&s, GP(a[2]), a[3]); if (a[4]) sha_add(&s, GP(a[4]), a[5]); sha_end(&s, d); for (i = 0; i < 64; i++) x[i] = k[i] ^ 0x5C; sha_init(&s); sha_add(&s, x, 64); sha_add(&s, d, 20); sha_end(&s, GP(a[6])); break; }
	case 338: { u8 *s = GP(a[0]), *k = GP(a[2]), j = 0; for (i = 0; i < 256; i++) s[i] = i; for (i = 0; i < 256; i++) { j += s[i] + k[i % a[1]]; u8 t = s[i]; s[i] = s[j]; s[j] = t; } s[256] = s[257] = 0; break; }
	case 339: { u8 *s = GP(a[0]), *d = GP(a[2]), x = s[256], y = s[257]; for (u32 k = 0; k < a[1]; k++) { x++; y += s[x]; u8 t = s[x]; s[x] = s[y]; s[y] = t; d[k] ^= s[(u8)(s[x] + s[y])]; } s[256] = x; s[257] = y; break; }
	case 252: v = 0; break; case 253: v = 0; break;
	default: { static u8 told[400]; if (!told[n]) { told[n] = 1; say("kernel function %d, %s, is missing\n", n, fn[n].name); } }
	}
	*eax = v;
}
u32 krnl_calls[FUNCTIONS];
void hle(u32 at) {
	int n = (at & 0xFFFF) >> 4; flags_sync();
	if (n == H_RETURN) { cpu = saved[--deep].c; irql = saved[deep].irql; G8(KPCR + 0x24) = irql; cpu.look = 1; return; }
	if (n == H_END) { thread_end(cpu.r[EAX]); return; }
	if (n >= FUNCTIONS || fn[n].args == 255) { say("a jump to %08x\n", at); x86_bad = 1; cpu.look = 1; return; }
	u32 sp = cpu.r[ESP], ret = G32(sp), a[10]; int k = fn[n].args / 4; for (int i = 0; i < 10 && i < (k ? k : 4); i++) a[i] = G32(sp + 4 + i * 4);
	if (verbose > 1) say("[%d] %s(%x, %x, %x, %x) from %08x\n", now_, fn[n].name, a[0], a[1], a[2], a[3], ret);
	krnl_calls[n]++; krnl_calls_all++; cpu.eip = ret; if (n == 8 || n == 361 || n == 362) { call(n, a); cpu.r[ESP] = sp + 4; return; }
	cpu.r[ESP] = sp + 4 + k * 4; call(n, a);
}
