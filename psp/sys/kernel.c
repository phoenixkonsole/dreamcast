/* The kernel of the PSP, written anew: threads, everything they wait for, memory, callbacks.
 * (c) 2026 Pascal Papara. GPL v3 or later.
 *
 * All threads of the program run in one thread of ours. A switch copies the registers away and others in; the recompiler does not notice.
 * Time is the real one: a program of the PSP asks clocks and waits for pictures, it does not count its instructions. */
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "psp.h"

#define E_ERROR 0x80020001
#define E_ILLEGAL_ARG 0x800200D2
#define E_ILLEGAL_ADDR 0x800200D3
#define E_NOMEM 0x80020190
#define E_ILLEGAL_PRIO 0x80020193
#define E_UNK_THREAD 0x80020198
#define E_UNK_SEMA 0x80020199
#define E_UNK_EVENT 0x8002019A
#define E_UNK_MBX 0x8002019B
#define E_UNK_VPL 0x8002019C
#define E_UNK_FPL 0x8002019D
#define E_UNK_PIPE 0x8002019E
#define E_UNK_ALARM 0x8002019F
#define E_UNK_CB 0x800201A1
#define E_DORMANT 0x800201A2
#define E_NOT_DORMANT 0x800201A4
#define E_NOT_WAIT 0x800201A6
#define E_TIMEOUT 0x800201A8
#define E_CANCEL 0x800201A9
#define E_RELEASE 0x800201AA
#define E_SEMA_ZERO 0x800201AD
#define E_SEMA_OVF 0x800201AE
#define E_EVF_COND 0x800201AF
#define E_NO_MSG 0x800201B2
#define E_PIPE_FULL 0x800201B3
#define E_PIPE_EMPTY 0x800201B4
#define E_DELETED 0x800201B5
#define E_ILLEGAL_COUNT 0x800201BD
#define E_UNK_VTIMER 0x800201BE
#define E_UNK_MUTEX 0x800201C3
#define E_MUTEX_LOCKED 0x800201C4
#define E_MUTEX_UNLOCKED 0x800201C5
#define E_MUTEX_RECURSIVE 0x800201C8

#define STUBS RAM_BASE
#define INT_STACK (RAM_BASE + 0x3F00)
#define SLICE 20000                                 /* instructions between two looks at the clock */

enum { T_FREE, T_THREAD, T_SEMA, T_EVENT, T_MBX, T_PIPE, T_MUTEX, T_LWMUTEX, T_FPL, T_VPL, T_CALLBACK, T_ALARM, T_VTIMER, T_BLOCK, T_TLS };
typedef struct Thread {
	Cpu ctx; u32 uid, entry, attr, stack, stack_size, gp; int prio, init_prio, status, wakeup, exit_status, started;
	int w, w_cb, w_result; u32 w_obj, w_a, w_b, w_c, w_out, w_out2, w_time, woke; u64 w_until; u32 order;
	int cb_pending; struct Thread *next;
} Thread;
enum { S_RUN = 1, S_READY = 2, S_WAIT = 4, S_SUSPEND = 8, S_DORMANT = 16, S_DEAD = 32 };
typedef struct Obj {
	u8 type, gone; char name[32]; u32 uid, attr;
	s32 a, b, c; u32 addr, size, func, arg; u64 when; Thread *t; u32 *list; int n;
} Obj;
#define OBJECTS 1024
static Obj *obj[OBJECTS]; static u32 obj_count; static Thread *threads, *cur; static int need, returned; static u32 order;
int exit_game, in_guest; u32 vcount; u64 vblank_us; char start_next[256]; struct Stats stats; static u32 main_uid, exit_cb;
static int dispatch_off;

static int timers;                                  /* alarms and the like: only then somebody has to look for them */
static Obj *obj_new(int type, const char *name, u32 attr) {
	timers += type == T_ALARM || type == T_VTIMER;
	for (int k = 0; k < OBJECTS; k++) {
		int i = (obj_count + k) % OBJECTS; if (obj[i]) continue;
		Obj *o = calloc(1, sizeof *o); if (!o) return NULL;
		obj_count++; obj[i] = o; o->uid = ((obj_count & 0x7FFF) + 1) << 12 | i; o->type = type; snprintf(o->name, 32, "%s", name ? name : ""); o->attr = attr; return o;
	}
	return NULL;
}
static Obj *obj_get(u32 uid, int type) { Obj *o = obj[uid & (OBJECTS - 1)]; return o && o->uid == uid && o->type == type ? o : NULL; }
static void obj_free(Obj *o) { timers -= o->type == T_ALARM || o->type == T_VTIMER; obj[o->uid & (OBJECTS - 1)] = NULL; free(o->list); free(o); }

/* ---- memory: blocks in the order of their addresses */
typedef struct Block { u32 at, size, uid; struct Block *next; char name[16]; } Block; static Block *blocks;
#define ALIGN(x, a) (((x) + (a) - 1) & ~((a) - 1))
static u32 mem_take(const char *name, int type, u32 size, u32 at, u32 align) {
	size = ALIGN(size ? size : 1, 256); if (size > RAM_SIZE) return 0; if (align < 256) align = 256;
	u32 from = USER_BASE, best = 0; Block **p = &blocks, **put = NULL;
	for (;; p = &(*p)->next) {
		u32 end = *p ? (*p)->at : RAM_END;
		u32 a = type == 2 ? at & ~255u : type == 1 ? (end - size) & ~(align - 1) : ALIGN(from, align);
		if (a >= from && end >= size && a <= end - size && a + size <= end && end > from) { best = a; put = p; if (type != 1) break; }
		if (!*p) break; from = (*p)->at + (*p)->size;
	}
	if (!put) return 0;
	Block *b = calloc(1, sizeof *b); b->at = best; b->size = size; snprintf(b->name, 16, "%s", name); b->next = *put; *put = b; return best;
}
static void mem_give(u32 at) { for (Block **p = &blocks; *p; p = &(*p)->next) if ((*p)->at == at) { Block *b = *p; *p = b->next; free(b); return; } }
u32 mem_largest(void) { u32 from = USER_BASE, m = 0; for (Block *b = blocks; ; b = b->next) { u32 end = b ? b->at : RAM_END; if (end > from && end - from > m) m = end - from; if (!b) break; from = b->at + b->size; } return m; }
u32 mem_total(void) { u32 n = RAM_END - USER_BASE; for (Block *b = blocks; b; b = b->next) n -= b->size; return n; }
u32 mem_alloc(const char *name, int type, u32 size, u32 at, u32 *uid) {
	u32 align = 256; if (type == 3 || type == 4) { align = at; type -= 3; }
	u32 a = mem_take(name, type, size, at, align); if (!a) return 0;
	Obj *o = obj_new(T_BLOCK, name, 0); if (!o) { mem_give(a); return 0; } o->addr = a; o->size = size; if (uid) *uid = o->uid; return a;
}
void mem_free_all(u32 uid) { Obj *o = obj_get(uid, T_BLOCK); if (o) { mem_give(o->addr); obj_free(o); } }

/* ---- threads */
void kernel_soon(void) { need = 1; }
static void ready(Thread *t, u32 result) { if (t->w_time && t->w != W_DELAY) { u64 n = now_us(); M32(t->w_time) = t->w_until > n ? t->w_until - n : 0; } t->w = W_NONE; t->w_until = 0; t->w_time = 0; t->ctx.r[2] = result; t->status = t->status & S_SUSPEND ? S_SUSPEND : S_READY; t->order = ++order; need = 1; }
static void save(void) { if (cur) memcpy(&cur->ctx, &cpu, cur->attr & 0x4000 ? sizeof cpu : CPU_SMALL); }
static void schedule(void) {
	need = 0; if (dispatch_off && cur && cur->status == S_RUN) return;
	Thread *best = NULL; for (Thread *t = threads; t; t = t->next) if ((t->status == S_READY || t->status == S_RUN) && (!best || t->prio < best->prio || (t->prio == best->prio && (t->status == S_RUN || (best->status != S_RUN && (s32)(t->order - best->order) < 0))))) best = t;
	if (best == cur && cur) { cur->status = S_RUN; return; }
	s32 left = cpu.left; save(); if (cur && cur->status == S_RUN) { cur->status = S_READY; cur->order = ++order; }
	cur = best; if (!cur) { cpu.left = 0; return; }
	memcpy(&cpu, &cur->ctx, cur->attr & 0x4000 ? sizeof cpu : CPU_SMALL); cpu.left = left; cur->status = S_RUN;
}
u32 guest_call(u32 at, u32 a0, u32 a1, u32 a2, u32 a3) {
	static Cpu kept[4]; if (!at || in_guest >= 4) return 0;
	kept[in_guest] = cpu; int was = returned; u32 sp = in_guest || !cur || cur->status != S_RUN ? (in_guest ? cpu.r[29] - 512 : INT_STACK) : cpu.r[29] - 512;
	in_guest++; returned = 0; cpu.r[4] = a0; cpu.r[5] = a1; cpu.r[6] = a2; cpu.r[7] = a3; cpu.r[28] = module.gp; cpu.r[29] = sp & ~15u; cpu.r[31] = STUBS; cpu.pc = at;
	while (!returned && !exit_game) { cpu.left = SLICE; cpu_go(); }
	u32 r = cpu.r[2]; in_guest--; returned = was; cpu = kept[in_guest]; return r;
}
static void callbacks_run(Thread *t) {              /* with the registers of this thread as they are */
	t->cb_pending = 0;
	for (int i = 0; i < OBJECTS; i++) { Obj *o = obj[i]; if (!o || o->type != T_CALLBACK || o->t != t || !o->a) continue; int n = o->a; o->a = 0; u32 uid = o->uid; if (guest_call(o->func, n, o->b, o->arg, 0) && (o = obj_get(uid, T_CALLBACK))) obj_free(o); }
}
static void callbacks_waiting(void) {               /* those of threads that wait and allow it */
	for (Thread *t = threads; t; t = t->next) if (t->cb_pending && t->status == S_WAIT && t->w_cb) { Cpu k = cpu; u32 was = t->status; Thread *c = cur; cur = t; t->status = S_RUN; cpu = t->ctx; callbacks_run(t); cpu = k; cur = c; if (t->status == S_RUN) t->status = was; }
}
int callback_notify(u32 uid, u32 arg) { Obj *o = obj_get(uid, T_CALLBACK); if (!o) return 0; o->a++; o->b = arg; o->t->cb_pending = 1; need = 1; return 1; }

static Thread *thread_of(u32 uid) { if (!uid) return cur; Obj *o = obj_get(uid, T_THREAD); return o ? o->t : NULL; }
static u32 thread_create(const char *name, u32 entry, int prio, u32 stack, u32 attr, u32 gp) {
	stack = ALIGN(stack < 512 ? 512 : stack, 256); u32 at = mem_take("stack", 1, stack, 0, 256); if (!at) return 0;
	Obj *o = obj_new(T_THREAD, name, attr); Thread *t = memalign(32, sizeof *t); memset(t, 0, sizeof *t); o->t = t; t->uid = o->uid; t->entry = entry; t->attr = attr; t->prio = t->init_prio = prio; t->stack = at; t->stack_size = stack; t->status = S_DORMANT; t->gp = gp; t->exit_status = E_DORMANT;
	Thread **p = &threads; while (*p) p = &(*p)->next; *p = t; return o->uid;
}
static void thread_start(Thread *t, u32 n, u32 args) {
	u32 sp = t->stack + t->stack_size; Cpu *c = &t->ctx; memset(c, 0, sizeof *c); c->vs = c->vt = 0xE4; c->vcc = 0x3F;
	sp -= 256; memset(AT(sp), 0, 256); c->r[26] = sp; M32(sp + 0xC0) = t->uid; M32(sp + 0xC8) = t->stack; M32(sp + 0xF8) = M32(sp + 0xFC) = ~0u;
	if (n && args) { sp = (sp - n) & ~15u; memcpy(AT(sp), AT(args), n); c->r[4] = n; c->r[5] = sp; }
	c->r[29] = sp - 64; c->r[28] = t->gp; c->r[30] = c->r[29]; c->r[31] = STUBS + 8; c->pc = t->entry; c->fcr31 = 0x0E00;
	for (int i = 0; i < 128; i++) c->v[i] = 0;
	t->prio = t->init_prio; t->wakeup = 0; t->cb_pending = 0; t->w = 0; t->status = S_READY; t->order = ++order; t->started = 1; need = 1;
}
static void thread_ended(Thread *t, int status, int del) {
	t->exit_status = status; t->status = S_DORMANT; t->w = 0; need = 1;
	for (Thread *w = threads; w; w = w->next) if (w->status & S_WAIT && w->w == W_END && w->w_obj == t->uid) ready(w, status);
	if (t->uid == main_uid && del < 2) { }
	if (!del) return;
	for (int i = 0; i < OBJECTS; i++) if (obj[i] && obj[i]->type == T_CALLBACK && obj[i]->t == t) obj_free(obj[i]);
	mem_give(t->stack); for (Thread **p = &threads; *p; p = &(*p)->next) if (*p == t) { *p = t->next; break; }
	if (cur == t) { cur = NULL; cpu.left = 0; } Obj *o = obj_get(t->uid, T_THREAD); if (o) obj_free(o); free(t);
}
int thread_count(void) { int n = 0; for (Thread *t = threads; t; t = t->next) n += t->status != S_DORMANT; return n; }

/* ---- waiting. attempt(): is there now what this thread waits for? If so it gets it */
static int fpl_take(Obj *o) { for (int i = 0; i < o->a; i++) if (!o->list[i]) { o->list[i] = 1; return i; } return -1; }
static u32 vpl_take(Obj *o, u32 size) {             /* list: pairs of address and size */
	size = ALIGN(size, 8) + 8; u32 from = o->addr + 32;
	for (int i = 0; i <= o->n; i++) { u32 end = i < o->n ? o->list[i * 2] : o->addr + o->size; if (end >= from && end - from >= size) { u32 *l = realloc(o->list, (o->n + 1) * 8); memmove(l + i * 2 + 2, l + i * 2, (o->n - i) * 8); l[i * 2] = from; l[i * 2 + 1] = size; o->list = l; o->n++; return from + 8; } if (i < o->n) from = o->list[i * 2] + o->list[i * 2 + 1]; }
	return 0;
}
static u32 vpl_free_size(Obj *o) { u32 n = o->size - 32; for (int i = 0; i < o->n; i++) n -= o->list[i * 2 + 1]; return n; }
static void pipe_move(Obj *o, u32 at, u32 n, int in) { for (u32 i = 0; i < n; i++) { u32 p = o->addr + (o->b + (in ? o->c : 0)) % o->a; if (in) { M8(p) = M8(at + i); o->c++; } else { M8(at + i) = M8(p); o->b = (o->b + 1) % o->a; o->c--; } } }
static void wake(Obj *o);
static int attempt(Thread *t) {
	static const u8 types[] = { [W_SEMA] = T_SEMA, [W_EVENT] = T_EVENT, [W_MBX] = T_MBX, [W_PIPE_IN] = T_PIPE, [W_PIPE_OUT] = T_PIPE, [W_MUTEX] = T_MUTEX, [W_LWMUTEX] = T_LWMUTEX, [W_FPL] = T_FPL, [W_VPL] = T_VPL };
	Obj *o = t->w < (int)sizeof types && types[t->w] ? obj_get(t->w_obj, types[t->w]) : NULL;
	switch (t->w) {
	case W_SEMA: if (o->a < (s32)t->w_a) return 0; o->a -= t->w_a; return 1;
	case W_EVENT: {
		u32 m = (u32)o->a & t->w_a; if (t->w_b & 1 ? !m : m != t->w_a) return 0;
		if (t->w_out) M32(t->w_out) = o->a; if (t->w_b & 0x20) o->a &= ~t->w_a; else if (t->w_b & 0x10) o->a = 0; return 1; }
	case W_MBX: if (!o->a) return 0; { u32 m = o->addr, last = m; if (o->a == 1) o->addr = 0; else { for (int i = 1; i < o->a; i++) last = M32(last); o->addr = M32(m); M32(last) = o->addr; } o->a--; M32(t->w_out) = m; return 1; }
	case W_PIPE_IN: {                                /* send: w_a address, w_b size, w_c mode (1: as much as fits), w_out result; w_out2 done so far */
		u32 room = o->a - o->c, n = t->w_b - t->w_out2;
		if (!o->a) { for (Thread *r = threads; r; r = r->next) if (r->status & S_WAIT && r->w == W_PIPE_OUT && r->w_obj == o->uid && n) { u32 k = r->w_b - r->w_out2; if (k > n) k = n; memcpy(AT(r->w_a + r->w_out2), AT(t->w_a + t->w_out2), k); r->w_out2 += k; t->w_out2 += k; n -= k; if (r->w_out2 == r->w_b || r->w_c & 1) { if (r->w_out) M32(r->w_out) = r->w_out2; ready(r, 0); } } if (n && !(t->w_c & 1 && t->w_out2)) return 0; if (t->w_out) M32(t->w_out) = t->w_out2; return 1; }
		if (t->w_c & 1 ? !room : room < n && t->w_b <= (u32)o->a) return 0; if (n > room) n = room;
		pipe_move(o, t->w_a + t->w_out2, n, 1); t->w_out2 += n; if (t->w_out2 < t->w_b && !(t->w_c & 1)) return 0; if (t->w_out) M32(t->w_out) = t->w_out2; return 1; }
	case W_PIPE_OUT: {
		u32 n = t->w_b - t->w_out2; if (!o->a) return 0; if ((u32)o->c < n && !(t->w_c & 1 && o->c) && n <= (u32)o->a) return 0; if (n > (u32)o->c) n = o->c;
		pipe_move(o, t->w_a + t->w_out2, n, 0); t->w_out2 += n; if (t->w_out2 < t->w_b && !(t->w_c & 1)) return 0; if (t->w_out) M32(t->w_out) = t->w_out2; return 1; }
	case W_MUTEX: if (o->a && o->b != (s32)t->uid) return 0; o->a += t->w_a; o->b = t->uid; return 1;
	case W_LWMUTEX: { u32 *w = AT(o->addr); if (w[0] && w[1] != t->uid) return 0; w[0] += t->w_a; w[1] = t->uid; return 1; }
	case W_FPL: { int i = fpl_take(o); if (i < 0) return 0; M32(t->w_out) = o->addr + i * o->size; return 1; }
	case W_VPL: { u32 a = vpl_take(o, t->w_a); if (!a) return 0; M32(t->w_out) = a; return 1; }
	}
	return 0;
}
static int waiters(u32 uid) { int n = 0; for (Thread *t = threads; t; t = t->next) n += (t->status & S_WAIT) && t->w_obj == uid && t->w != W_END; return n; }
static void wake(Obj *o) {
	for (u32 uid = o->uid, done = 0;;) {             /* in the order they came, or by priority */
		Thread *best = NULL; for (Thread *t = threads; t; t = t->next) if (t->status & S_WAIT && t->w_obj == uid && t->w != W_END && t->w != W_SLEEP && (s32)(t->order - done) > 0 && (!best || (s32)(t->order - best->order) < 0)) best = t;
		if (o->attr & 0x100) for (Thread *t = threads; t; t = t->next) if (t->status & S_WAIT && t->w_obj == uid && t->w != W_END && t->w != W_SLEEP && (s32)(t->order - done) > 0 && t->prio < best->prio) best = t;
		if (!best) return; if (attempt(best)) { ready(best, 0); done = 0; continue; } if (o->attr & 0x100) return; done = best->order;
	}
}
static void wake_all(u32 uid, u32 result) { for (Thread *t = threads; t; t = t->next) if (t->status & S_WAIT && t->w_obj == uid && t->w != W_END) ready(t, result); }
static void block(int w, u32 o, u64 until, int cb) { Thread *t = cur; if (!t || in_guest) return; t->w = w; t->w_obj = o; t->w_until = until; t->w_cb = cb; t->status = S_WAIT; t->order = ++order; need = 1; if (cb && t->cb_pending) { } }
static void wait_for(int w, Obj *o, u32 a, u32 b, u32 c, u32 out, u32 time, int cb) {
	Thread *t = cur; if (cb && t->cb_pending && !in_guest) callbacks_run(t);
	t->w = w; t->w_obj = o->uid; t->w_a = a; t->w_b = b; t->w_c = c; t->w_out = out; t->w_out2 = 0; cpu.r[2] = 0;
	if (attempt(t)) { t->w = 0; if (w == W_PIPE_IN || w == W_PIPE_OUT) wake(o); return; }
	t->w_time = time; block(w, o->uid, time ? now_us() + M32(time) : 0, cb); if (w == W_PIPE_IN || w == W_PIPE_OUT) wake(o);
}
u32 wait_until(u64 us, int cb) { cpu.r[2] = 0; if (cb && cur && cur->cb_pending && !in_guest) callbacks_run(cur); block(W_DELAY, 0, us, cb); return 0; }
/* A picture that took a little longer than it should has missed the change it waits for. When that was just now it goes on at once: waiting for the
 * next one would cost a third of the pictures, or half of them. The change it was woken by counts only once */
#define A_BIT_LATE 8000
void wait_vblank(int n, int cb) {
	cpu.r[2] = 0; if (in_guest || !cur) return; if (cb && cur->cb_pending) callbacks_run(cur);
#ifdef DREAMCAST
	if (n == 1 && cur->woke && vcount != cur->woke && now_us() - vblank_us < A_BIT_LATE) { cur->woke = vcount; return; } cur->woke = vcount + n;
#endif
	cur->w_a = vcount + n; block(W_VBLANK, 0, 0, cb);
}
void wait_ge(int list) { cpu.r[2] = 0; block(W_GE, list, 0, 0); }
void ge_done(int list) { for (Thread *t = threads; t; t = t->next) if (t->status & S_WAIT && t->w == W_GE && (t->w_obj == (u32)list || list == -1)) ready(t, 0); }

/* ---- time */
static struct { u32 func, arg; int on; } vbl[16];
static u64 next_time(void) {
	u64 n = ~0ull; for (Thread *t = threads; t; t = t->next) if (t->status & S_WAIT && t->w_until && t->w_until < n) n = t->w_until;
	for (int i = 0; i < OBJECTS; i++) if (obj[i] && (obj[i]->type == T_ALARM || (obj[i]->type == T_VTIMER && obj[i]->func)) && obj[i]->when && obj[i]->when < n) n = obj[i]->when;
	return n;
}
static u64 vt_time(Obj *o) { return o->a ? now_us() - ((u64)o->arg << 32 | o->addr) : (u64)o->b << 32 | (u32)o->c; }      /* arg:addr: when it would have been 0 */
static void events(void) {
	u64 n = now_us();
	for (Thread *t = threads; t; t = t->next) if (t->status & S_WAIT && t->w_until && t->w_until <= n) { int k = t->w; ready(t, k == W_DELAY || k == W_AUDIO ? t->ctx.r[2] : E_TIMEOUT); }
	static u64 looked; if (!timers || n - looked < 200) return; looked = n;
	for (int i = 0; i < OBJECTS; i++) {
		Obj *o = obj[i]; if (!o || !o->when || o->when > n || !o->func) continue;
		if (o->type == T_ALARM) { u32 uid = o->uid; o->when = 0; u32 r = guest_call(o->func, o->arg, 0, 0, 0); if ((o = obj_get(uid, T_ALARM))) { if (r) o->when = n + r; else obj_free(o); } }
		else if (o->type == T_VTIMER) { u32 uid = o->uid, p = INT_STACK + 16; u64 v = vt_time(o); o->when = 0; M32(p) = v; M32(p + 4) = v >> 32; M32(p + 8) = v; M32(p + 12) = v >> 32; u32 r = guest_call(o->func, uid, p, p + 8, o->size); if ((o = obj_get(uid, T_VTIMER)) && r) o->when = n + r; }
	}
}
void kernel_vblank(void) {
	vcount++; vblank_us = now_us();
	for (Thread *t = threads; t; t = t->next) if (t->status & S_WAIT && t->w == W_VBLANK && (s32)(vcount - t->w_a) >= 0) ready(t, 0);
	for (int i = 0; i < 16; i++) if (vbl[i].on && vbl[i].func) guest_call(vbl[i].func, i, vbl[i].arg, 0, 0);
	need = 1;
}
int kernel_run(void) {
	if (exit_game) return 0;
	events(); callbacks_waiting(); if (need || !cur) schedule();
	if (exit_game) return 0;
	if (!cur) { int any = 0; for (Thread *t = threads; t; t = t->next) any |= t->status != S_DORMANT; if (!any) return 0; plat_idle(next_time()); return 1; }
	cpu.left = SLICE; cpu_go(); stats.slices++;
	return !exit_game;
}
void kernel_reset(void) {
	for (int i = 0; i < OBJECTS; i++) if (obj[i]) { if (obj[i]->type == T_THREAD) free(obj[i]->t); obj_free(obj[i]); }
	while (blocks) { Block *b = blocks; blocks = b->next; free(b); }
	threads = cur = NULL; need = 0; exit_game = in_guest = 0; dispatch_off = 0; memset(vbl, 0, sizeof vbl); exit_cb = 0; cpu_reset();
	M32(STUBS) = OP_SYSCALL(SYS_RETURN); M32(STUBS + 4) = 0; M32(STUBS + 8) = OP_SYSCALL(SYS_THREAD_EXIT); M32(STUBS + 12) = 0; cpu_forget(STUBS, STUBS + 16);
}
void kernel_start(u32 entry, u32 gp, u32 args, const char *arg) {
	main_uid = thread_create("main", entry, 32, 256 << 10, 0x80004000, gp); Thread *t = thread_of(main_uid); u32 a = STUBS + 0x100; memcpy(AT(a), arg, args); thread_start(t, args, a);
}
void sys_special(u32 n) { if (n == SYS_RETURN) { returned = 1; cpu.left = 0; } else if (cur) { Thread *t = cur; save(); thread_ended(t, cpu.r[2], t->attr & 0x00800000 ? 1 : 0); } }
void hle_after(void) { if (need && !in_guest) schedule(); }

/* ---- calls: threads */
static u32 back(u32 ptr) { return ptr ? M32(ptr) : 0; }
static void h_sceKernelCreateThread(void) { u32 u = thread_create(str(A0), A1 & 0x3FFFFFFF, A2, A3, A4, cpu.r[28]); if (u && (A4 & 0x00100000) == 0) { Thread *t = thread_of(u); memset(AT(t->stack), 0xFF, t->stack_size); } RET(u ? u : E_NOMEM); }
static void h_sceKernelStartThread(void) { Thread *t = thread_of(A0); if (!t || !A0) RET(E_UNK_THREAD); if (t->status != S_DORMANT) RET(E_NOT_DORMANT); thread_start(t, A1, A2); RET(0); }
static void h_sceKernelDeleteThread(void) { Thread *t = thread_of(A0); if (!t) RET(E_UNK_THREAD); if (t->status != S_DORMANT) RET(E_NOT_DORMANT); thread_ended(t, t->exit_status, 1); RET(0); }
static void h_sceKernelTerminateThread(void) { Thread *t = thread_of(A0); if (!t || t == cur) RET(E_UNK_THREAD); if (t->status == S_DORMANT) RET(E_DORMANT); thread_ended(t, E_RELEASE, 0); RET(0); }
static void h_sceKernelTerminateDeleteThread(void) { Thread *t = thread_of(A0); if (!t || t == cur) RET(E_UNK_THREAD); thread_ended(t, E_RELEASE, 1); RET(0); }
static void h_sceKernelExitThread(void) { if (!cur || in_guest) return; u32 s = A0; save(); thread_ended(cur, s, 0); }
static void h_sceKernelExitDeleteThread(void) { if (!cur || in_guest) return; u32 s = A0; save(); thread_ended(cur, s, 1); }
static void h_sceKernelGetThreadId(void) { RET(cur ? cur->uid : 0); }
static void h_sceKernelGetThreadCurrentPriority(void) { RET(cur->prio); }
static void h_sceKernelGetThreadExitStatus(void) { Thread *t = thread_of(A0); RET(!t ? E_UNK_THREAD : t->status != S_DORMANT ? E_NOT_DORMANT : (u32)t->exit_status); }
static void h_sceKernelCheckThreadStack(void) { RET(cpu.r[29] - cur->stack); }
static void h_sceKernelGetThreadStackFreeSize(void) { Thread *t = thread_of(A0); if (!t) RET(E_UNK_THREAD); u32 n = 16; while (n < t->stack_size && M32(t->stack + n) == ~0u) n += 4; RET(n & ~3u); }
static void h_sceKernelChangeThreadPriority(void) { Thread *t = thread_of(A0); if (!t) RET(E_UNK_THREAD); t->prio = A1 ? A1 : (u32)cur->prio; need = 1; RET(0); }
static void h_sceKernelChangeCurrentThreadAttr(void) { cur->attr = (cur->attr & ~A0) | A1; RET(0); }
static void h_sceKernelRotateThreadReadyQueue(void) { u32 p = A0 ? A0 : (u32)cur->prio; cpu.r[2] = 0; if ((u32)cur->prio == p && !in_guest) { save(); cur->status = S_READY; cur->order = ++order; } need = 1; }
static void h_sceKernelSuspendThread(void) { Thread *t = thread_of(A0); if (!t || t == cur) RET(E_UNK_THREAD); if (t->status == S_READY) t->status = S_SUSPEND; else t->status |= S_SUSPEND; RET(0); }
static void h_sceKernelResumeThread(void) { Thread *t = thread_of(A0); if (!t) RET(E_UNK_THREAD); t->status &= ~S_SUSPEND; if (!t->status) { t->status = S_READY; t->order = ++order; } need = 1; RET(0); }
static void sleep_(int cb) { cpu.r[2] = 0; if (cb && cur->cb_pending && !in_guest) callbacks_run(cur); if (cur->wakeup > 0) { cur->wakeup--; return; } block(W_SLEEP, 0, 0, cb); }
static void h_sceKernelSleepThread(void) { sleep_(0); }
static void h_sceKernelSleepThreadCB(void) { sleep_(1); }
static void h_sceKernelWakeupThread(void) { Thread *t = thread_of(A0); if (!t || !A0) RET(E_UNK_THREAD); cpu.r[2] = 0; if (t->status & S_WAIT && t->w == W_SLEEP) ready(t, 0); else t->wakeup++; }
static void h_sceKernelCancelWakeupThread(void) { Thread *t = thread_of(A0); if (!t) RET(E_UNK_THREAD); int n = t->wakeup; t->wakeup = 0; RET(n); }
static void h_sceKernelReleaseWaitThread(void) { Thread *t = thread_of(A0); if (!t) RET(E_UNK_THREAD); if (!(t->status & S_WAIT)) RET(E_NOT_WAIT); cpu.r[2] = 0; ready(t, E_RELEASE); }
static void end_wait(int cb) { Thread *t = thread_of(A0); if (!t || !A0) RET(E_UNK_THREAD); if (cb && cur->cb_pending) callbacks_run(cur); if (t->status == S_DORMANT) RET(t->exit_status); cpu.r[2] = 0; cur->w_time = A1; block(W_END, t->uid, A1 ? now_us() + M32(A1) : 0, cb); }
static void h_sceKernelWaitThreadEnd(void) { end_wait(0); }
static void h_sceKernelWaitThreadEndCB(void) { end_wait(1); }
static void h_sceKernelDelayThread(void) { wait_until(now_us() + (A0 < 100 ? 100 : A0), 0); }
static void h_sceKernelDelayThreadCB(void) { wait_until(now_us() + (A0 < 100 ? 100 : A0), 1); }
static void h_sceKernelDelaySysClockThread(void) { wait_until(now_us() + M32(A0), 0); }
static void h_sceKernelDelaySysClockThreadCB(void) { wait_until(now_us() + M32(A0), 1); }
static void h_sceKernelSuspendDispatchThread(void) { int w = !dispatch_off; dispatch_off = 1; RET(w); }
static void h_sceKernelResumeDispatchThread(void) { dispatch_off = !A0; need = 1; RET(0); }
static void h_sceKernelReferThreadStatus(void) {
	Thread *t = thread_of(A0); if (!t) RET(E_UNK_THREAD); u32 *p = AT(A1), n = p[0]; u32 b[26] = { n }; Obj *o = obj_get(t->uid, T_THREAD); memcpy(b + 1, o->name, 32);
	static const u8 kinds[] = { 0, 1, 2, 9, 3, 4, 5, 8, 8, 13, 15, 7, 6, 2, 2, 2 };
	b[9] = t->attr; b[10] = t->status; b[11] = t->entry; b[12] = t->stack; b[13] = t->stack_size; b[14] = t->gp; b[15] = t->init_prio; b[16] = t->prio; b[17] = kinds[t->w]; b[18] = t->w_obj; b[19] = t->wakeup; b[20] = t->exit_status; b[21] = now_us();
	memcpy(p + 1, b + 1, (n < sizeof b ? n : sizeof b) - 4); RET(0);
}
static void h_sceKernelReferThreadRunStatus(void) { Thread *t = thread_of(A0); if (!t) RET(E_UNK_THREAD); u32 *p = AT(A1); p[1] = t->status; p[2] = t->prio; p[3] = 0; p[4] = 0; p[5] = t->wakeup; p[6] = now_us(); p[7] = 0; RET(0); }
static void h_sceKernelReferSystemStatus(void) { u32 *p = AT(A0); p[1] = 0; p[2] = p[3] = 0; RET(0); }
static void h_sceKernelGetThreadmanIdList(void) {
	static const u8 kind[] = { 0, T_THREAD, T_SEMA, T_EVENT, T_MBX, T_VPL, T_FPL, T_PIPE, T_CALLBACK, 0, T_ALARM, T_VTIMER, T_MUTEX }; u32 n = 0;
	for (int i = 0; i < OBJECTS; i++) if (obj[i] && A0 < sizeof kind && obj[i]->type == kind[A0]) { if (n < A2 && A1) M32(A1 + n * 4) = obj[i]->uid; n++; } if (A3) M32(A3) = n; RET(n < A2 ? n : A2);
}
static void h_sceKernelGetThreadmanIdType(void) { static const u8 k[] = { [T_THREAD] = 1, [T_SEMA] = 2, [T_EVENT] = 3, [T_MBX] = 4, [T_VPL] = 5, [T_FPL] = 6, [T_PIPE] = 7, [T_CALLBACK] = 8, [T_ALARM] = 10, [T_VTIMER] = 11, [T_MUTEX] = 12, [T_TLS] = 0 }; Obj *o = obj[A0 & (OBJECTS - 1)]; RET(o && o->uid == A0 ? k[o->type] : E_ILLEGAL_ARG); }

/* semaphores */
static void h_sceKernelCreateSema(void) { Obj *o = obj_new(T_SEMA, str(A0), A1); if (!o) RET(E_NOMEM); o->a = o->b = A2; o->c = A3; RET(o->uid); }
#define GET(k, err) Obj *o = obj_get(A0, k); if (!o) RET(err)
static void h_sceKernelDeleteSema(void) { GET(T_SEMA, E_UNK_SEMA); cpu.r[2] = 0; wake_all(o->uid, E_DELETED); obj_free(o); }
static void h_sceKernelSignalSema(void) { GET(T_SEMA, E_UNK_SEMA); if (o->a + (s32)A1 - waiters(o->uid) > o->c) RET(E_SEMA_OVF); o->a += A1; cpu.r[2] = 0; wake(o); }
static void h_sceKernelWaitSema(void) { GET(T_SEMA, E_UNK_SEMA); if ((s32)A1 <= 0 || (s32)A1 > o->c) RET(E_ILLEGAL_COUNT); wait_for(W_SEMA, o, A1, 0, 0, 0, A2, 0); }
static void h_sceKernelWaitSemaCB(void) { GET(T_SEMA, E_UNK_SEMA); if ((s32)A1 <= 0 || (s32)A1 > o->c) RET(E_ILLEGAL_COUNT); wait_for(W_SEMA, o, A1, 0, 0, 0, A2, 1); }
static void h_sceKernelPollSema(void) { GET(T_SEMA, E_UNK_SEMA); if ((s32)A1 <= 0) RET(E_ILLEGAL_COUNT); if (o->a < (s32)A1) RET(E_SEMA_ZERO); o->a -= A1; RET(0); }
static void h_sceKernelCancelSema(void) { GET(T_SEMA, E_UNK_SEMA); if (A2) M32(A2) = waiters(o->uid); o->a = (s32)A1 < 0 ? o->b : (s32)A1; cpu.r[2] = 0; wake_all(o->uid, E_CANCEL); }
static void info(u32 at, Obj *o, const u32 *v, int n) { u32 *p = AT(at); u32 size = p[0]; if (size >= 36) memcpy(p + 1, o->name, 32); if (size >= 40) p[9] = o->attr; for (int i = 0; i < n; i++) if (size >= 44u + i * 4) p[10 + i] = v[i]; }
static void h_sceKernelReferSemaStatus(void) { GET(T_SEMA, E_UNK_SEMA); u32 v[] = { o->b, o->a, o->c, waiters(o->uid) }; info(A1, o, v, 4); RET(0); }
/* event flags */
static void h_sceKernelCreateEventFlag(void) { Obj *o = obj_new(T_EVENT, str(A0), A1); if (!o) RET(E_NOMEM); o->a = o->b = A2; RET(o->uid); }
static void h_sceKernelDeleteEventFlag(void) { GET(T_EVENT, E_UNK_EVENT); cpu.r[2] = 0; wake_all(o->uid, E_DELETED); obj_free(o); }
static void h_sceKernelSetEventFlag(void) { GET(T_EVENT, E_UNK_EVENT); o->a |= A1; cpu.r[2] = 0; wake(o); }
static void h_sceKernelClearEventFlag(void) { GET(T_EVENT, E_UNK_EVENT); o->a &= A1; RET(0); }
static void h_sceKernelWaitEventFlag(void) { GET(T_EVENT, E_UNK_EVENT); wait_for(W_EVENT, o, A1, A2, 0, A3, A4, 0); }
static void h_sceKernelWaitEventFlagCB(void) { GET(T_EVENT, E_UNK_EVENT); wait_for(W_EVENT, o, A1, A2, 0, A3, A4, 1); }
static void h_sceKernelPollEventFlag(void) { GET(T_EVENT, E_UNK_EVENT); u32 m = o->a & A1; if (A3) M32(A3) = o->a; if (A2 & 1 ? !m : m != A1) RET(E_EVF_COND); if (A2 & 0x20) o->a &= ~A1; else if (A2 & 0x10) o->a = 0; RET(0); }
static void h_sceKernelCancelEventFlag(void) { GET(T_EVENT, E_UNK_EVENT); if (A2) M32(A2) = waiters(o->uid); o->a = A1; cpu.r[2] = 0; wake_all(o->uid, E_CANCEL); }
static void h_sceKernelReferEventFlagStatus(void) { GET(T_EVENT, E_UNK_EVENT); u32 v[] = { o->b, o->a, waiters(o->uid) }; info(A1, o, v, 3); RET(0); }
/* message boxes: the messages are a ring in the memory of the program */
static void h_sceKernelCreateMbx(void) { Obj *o = obj_new(T_MBX, str(A0), A1); RET(o ? o->uid : E_NOMEM); }
static void h_sceKernelDeleteMbx(void) { GET(T_MBX, E_UNK_MBX); cpu.r[2] = 0; wake_all(o->uid, E_DELETED); obj_free(o); }
static void h_sceKernelSendMbx(void) {
	GET(T_MBX, E_UNK_MBX); u32 m = A1; cpu.r[2] = 0;
	if (!o->a) { o->addr = m; M32(m) = m; }
	else { u32 last = o->addr; for (int i = 1; i < o->a; i++) last = M32(last); u32 before = last, p = o->addr; if (o->attr & 0x400) for (int i = 0; i < o->a; i++, before = p, p = M32(p)) if (M8(m + 4) < M8(p + 4)) break; if (p == o->addr && before == last && o->attr & 0x400 && M8(m + 4) < M8(p + 4)) { M32(m) = o->addr; M32(last) = m; o->addr = m; } else { if (!(o->attr & 0x400)) before = last; M32(m) = M32(before); M32(before) = m; } }
	o->a++; wake(o);
}
static void h_sceKernelReceiveMbx(void) { GET(T_MBX, E_UNK_MBX); wait_for(W_MBX, o, 0, 0, 0, A1, A2, 0); }
static void h_sceKernelReceiveMbxCB(void) { GET(T_MBX, E_UNK_MBX); wait_for(W_MBX, o, 0, 0, 0, A1, A2, 1); }
static void h_sceKernelPollMbx(void) { GET(T_MBX, E_UNK_MBX); if (!o->a) RET(E_NO_MSG); wait_for(W_MBX, o, 0, 0, 0, A1, 0, 0); }
static void h_sceKernelCancelReceiveMbx(void) { GET(T_MBX, E_UNK_MBX); if (A1) M32(A1) = waiters(o->uid); cpu.r[2] = 0; wake_all(o->uid, E_CANCEL); }
static void h_sceKernelReferMbxStatus(void) { GET(T_MBX, E_UNK_MBX); u32 v[] = { waiters(o->uid), o->a, o->addr }; info(A1, o, v, 3); RET(0); }
/* message pipes */
static void h_sceKernelCreateMsgPipe(void) { Obj *o = obj_new(T_PIPE, str(A0), A2); if (!o) RET(E_NOMEM); if (A3 && !(o->addr = mem_take("pipe", A2 & 0x4000, A3, 0, 256))) { obj_free(o); RET(E_NOMEM); } o->a = A3; RET(o->uid); }
static void h_sceKernelDeleteMsgPipe(void) { GET(T_PIPE, E_UNK_PIPE); cpu.r[2] = 0; wake_all(o->uid, E_DELETED); if (o->addr) mem_give(o->addr); obj_free(o); }
static void pipe_call(int w, int cb) { GET(T_PIPE, E_UNK_PIPE); wait_for(w, o, A1, A2, A3, A4, A5, cb); }
static void h_sceKernelSendMsgPipe(void) { pipe_call(W_PIPE_IN, 0); }
static void h_sceKernelSendMsgPipeCB(void) { pipe_call(W_PIPE_IN, 1); }
static void h_sceKernelReceiveMsgPipe(void) { pipe_call(W_PIPE_OUT, 0); }
static void h_sceKernelReceiveMsgPipeCB(void) { pipe_call(W_PIPE_OUT, 1); }
static void h_sceKernelTrySendMsgPipe(void) { GET(T_PIPE, E_UNK_PIPE); if (A3 & 1 ? o->c == o->a : (u32)(o->a - o->c) < A2) RET(E_PIPE_FULL); wait_for(W_PIPE_IN, o, A1, A2, A3, A4, 0, 0); }
static void h_sceKernelTryReceiveMsgPipe(void) { GET(T_PIPE, E_UNK_PIPE); if (A3 & 1 ? !o->c : (u32)o->c < A2) RET(E_PIPE_EMPTY); wait_for(W_PIPE_OUT, o, A1, A2, A3, A4, 0, 0); }
static void h_sceKernelCancelMsgPipe(void) { GET(T_PIPE, E_UNK_PIPE); o->b = o->c = 0; cpu.r[2] = 0; wake_all(o->uid, E_CANCEL); }
static void h_sceKernelReferMsgPipeStatus(void) { GET(T_PIPE, E_UNK_PIPE); u32 v[] = { o->a, o->a - o->c, 0, 0 }; info(A1, o, v, 4); RET(0); }
/* mutexes */
static void h_sceKernelCreateMutex(void) { Obj *o = obj_new(T_MUTEX, str(A0), A1); if (!o) RET(E_NOMEM); o->a = A2; o->b = A2 ? cur->uid : 0; RET(o->uid); }
static void h_sceKernelDeleteMutex(void) { GET(T_MUTEX, E_UNK_MUTEX); cpu.r[2] = 0; wake_all(o->uid, E_DELETED); obj_free(o); }
static void take_mutex(int cb) { GET(T_MUTEX, E_UNK_MUTEX); if (o->a && o->b == (s32)cur->uid && !(o->attr & 0x200)) RET(E_MUTEX_RECURSIVE); wait_for(W_MUTEX, o, A1, 0, 0, 0, A2, cb); }
static void h_sceKernelLockMutex(void) { take_mutex(0); }
static void h_sceKernelLockMutexCB(void) { take_mutex(1); }
static void h_sceKernelTryLockMutex(void) { GET(T_MUTEX, E_UNK_MUTEX); if (o->a && (o->b != (s32)cur->uid || !(o->attr & 0x200))) RET(E_MUTEX_LOCKED); o->a += A1; o->b = cur->uid; RET(0); }
static void h_sceKernelUnlockMutex(void) { GET(T_MUTEX, E_UNK_MUTEX); if (!o->a || o->b != (s32)cur->uid) RET(E_MUTEX_UNLOCKED); o->a -= A1; cpu.r[2] = 0; if (o->a <= 0) { o->a = 0; o->b = 0; wake(o); } }
static void h_sceKernelReferMutexStatus(void) { GET(T_MUTEX, E_UNK_MUTEX); u32 v[] = { 0, o->a, o->b, waiters(o->uid) }; info(A1, o, v, 4); RET(0); }
static void h_sceKernelCreateLwMutex(void) { Obj *o = obj_new(T_LWMUTEX, str(A1), A2); if (!o) RET(E_NOMEM); o->addr = A0; u32 *w = AT(A0); memset(w, 0, 32); w[0] = A3; w[1] = A3 ? cur->uid : 0; w[2] = A2; w[4] = o->uid; RET(0); }
#define LW u32 *w = AT(A0); Obj *o = obj_get(w[4], T_LWMUTEX); if (!o) RET(0x800201CA)
static void h_sceKernelDeleteLwMutex(void) { LW; cpu.r[2] = 0; wake_all(o->uid, E_DELETED); w[4] = ~0u; obj_free(o); }
static void lw_lock(int cb) { LW; if (w[0] && w[1] == cur->uid && !(w[2] & 0x200)) RET(0x800201CF); wait_for(W_LWMUTEX, o, A1, 0, 0, 0, A2, cb); }
static void h_sceKernelLockLwMutex(void) { lw_lock(0); }
static void h_sceKernelLockLwMutexCB(void) { lw_lock(1); }
static void h_sceKernelTryLockLwMutex(void) { LW; if (w[0] && (w[1] != cur->uid || !(w[2] & 0x200))) RET(0x800201C4); w[0] += A1; w[1] = cur->uid; RET(0); }
static void h_sceKernelUnlockLwMutex(void) { LW; if (!w[0] || w[1] != cur->uid) RET(0x800201CC); w[0] -= A1; cpu.r[2] = 0; if (!w[0]) { w[1] = 0; wake(o); } }
/* pools */
static void h_sceKernelCreateFpl(void) { Obj *o = obj_new(T_FPL, str(A0), A2); if (!o) RET(E_NOMEM); u32 al = A5 ? back(A5 + 4) : 4, s = ALIGN(A3, al < 4 ? 4 : al); o->addr = mem_take("fpl", A2 & 0x4000 ? 1 : 0, s * A4, 0, 256); if (!o->addr) { obj_free(o); RET(E_NOMEM); } o->size = s; o->a = A4; o->list = calloc(A4, 4); RET(o->uid); }
static void h_sceKernelDeleteFpl(void) { GET(T_FPL, E_UNK_FPL); cpu.r[2] = 0; wake_all(o->uid, E_DELETED); mem_give(o->addr); obj_free(o); }
static void h_sceKernelAllocateFpl(void) { GET(T_FPL, E_UNK_FPL); wait_for(W_FPL, o, 0, 0, 0, A1, A2, 0); }
static void h_sceKernelAllocateFplCB(void) { GET(T_FPL, E_UNK_FPL); wait_for(W_FPL, o, 0, 0, 0, A1, A2, 1); }
static void h_sceKernelTryAllocateFpl(void) { GET(T_FPL, E_UNK_FPL); int i = fpl_take(o); if (i < 0) RET(E_NOMEM); M32(A1) = o->addr + i * o->size; RET(0); }
static void h_sceKernelFreeFpl(void) { GET(T_FPL, E_UNK_FPL); u32 i = (A1 - o->addr) / o->size; if (A1 < o->addr || i >= (u32)o->a || !o->list[i]) RET(0x800201B6); o->list[i] = 0; cpu.r[2] = 0; wake(o); }
static void h_sceKernelCancelFpl(void) { GET(T_FPL, E_UNK_FPL); cpu.r[2] = 0; wake_all(o->uid, E_CANCEL); }
static void h_sceKernelReferFplStatus(void) { GET(T_FPL, E_UNK_FPL); int n = 0; for (int i = 0; i < o->a; i++) n += !o->list[i]; u32 v[] = { o->size, o->a, n, waiters(o->uid) }; info(A1, o, v, 4); RET(0); }
static void h_sceKernelCreateVpl(void) { Obj *o = obj_new(T_VPL, str(A0), A2); if (!o) RET(E_NOMEM); o->size = ALIGN(A3, 8); o->addr = mem_take("vpl", A2 & 0x4000 ? 1 : 0, o->size, 0, 256); if (!o->addr) { obj_free(o); RET(E_NOMEM); } RET(o->uid); }
static void h_sceKernelDeleteVpl(void) { GET(T_VPL, E_UNK_VPL); cpu.r[2] = 0; wake_all(o->uid, E_DELETED); mem_give(o->addr); obj_free(o); }
static void h_sceKernelAllocateVpl(void) { GET(T_VPL, E_UNK_VPL); wait_for(W_VPL, o, A1, 0, 0, A2, A3, 0); }
static void h_sceKernelAllocateVplCB(void) { GET(T_VPL, E_UNK_VPL); wait_for(W_VPL, o, A1, 0, 0, A2, A3, 1); }
static void h_sceKernelTryAllocateVpl(void) { GET(T_VPL, E_UNK_VPL); u32 a = vpl_take(o, A1); if (!a) RET(E_NOMEM); M32(A2) = a; RET(0); }
static void h_sceKernelFreeVpl(void) { GET(T_VPL, E_UNK_VPL); for (int i = 0; i < o->n; i++) if (o->list[i * 2] + 8 == A1) { o->n--; memmove(o->list + i * 2, o->list + i * 2 + 2, (o->n - i) * 8); cpu.r[2] = 0; wake(o); return; } RET(0x800201B6); }
static void h_sceKernelCancelVpl(void) { GET(T_VPL, E_UNK_VPL); cpu.r[2] = 0; wake_all(o->uid, E_CANCEL); }
static void h_sceKernelReferVplStatus(void) { GET(T_VPL, E_UNK_VPL); u32 v[] = { o->size - 32, vpl_free_size(o), waiters(o->uid) }; info(A1, o, v, 3); RET(0); }
/* callbacks */
static void h_sceKernelCreateCallback(void) { Obj *o = obj_new(T_CALLBACK, str(A0), 0); if (!o) RET(E_NOMEM); o->func = A1 & 0x3FFFFFFF; o->arg = A2; o->t = cur; RET(o->uid); }
static void h_sceKernelDeleteCallback(void) { GET(T_CALLBACK, E_UNK_CB); obj_free(o); RET(0); }
static void h_sceKernelNotifyCallback(void) { RET(callback_notify(A0, A1) ? 0 : E_UNK_CB); }
static void h_sceKernelCancelCallback(void) { GET(T_CALLBACK, E_UNK_CB); o->a = 0; RET(0); }
static void h_sceKernelGetCallbackCount(void) { GET(T_CALLBACK, E_UNK_CB); RET(o->a); }
static void h_sceKernelCheckCallback(void) { int p = cur->cb_pending; if (p && !in_guest) callbacks_run(cur); RET(p != 0); }
static void h_sceKernelReferCallbackStatus(void) { GET(T_CALLBACK, E_UNK_CB); u32 *p = AT(A1); memcpy(p + 1, o->name, 32); p[9] = o->t->uid; p[10] = o->func; p[11] = o->arg; p[12] = o->a; p[13] = o->b; RET(0); }
static void h_sceKernelRegisterExitCallback(void) { exit_cb = A0; RET(0); }
int ask_exit(void) { return exit_cb && callback_notify(exit_cb, 0); }
/* alarms and timers */
static void h_sceKernelSetAlarm(void) { Obj *o = obj_new(T_ALARM, "alarm", 0); if (!o) RET(E_NOMEM); o->when = now_us() + A0; o->func = A1 & 0x3FFFFFFF; o->arg = A2; RET(o->uid); }
static void h_sceKernelSetSysClockAlarm(void) { Obj *o = obj_new(T_ALARM, "alarm", 0); if (!o) RET(E_NOMEM); o->when = now_us() + M32(A0); o->func = A1 & 0x3FFFFFFF; o->arg = A2; RET(o->uid); }
static void h_sceKernelCancelAlarm(void) { GET(T_ALARM, E_UNK_ALARM); obj_free(o); RET(0); }
static void h_sceKernelCreateVTimer(void) { Obj *o = obj_new(T_VTIMER, str(A0), 0); RET(o ? o->uid : E_NOMEM); }
static void h_sceKernelDeleteVTimer(void) { GET(T_VTIMER, E_UNK_VTIMER); obj_free(o); RET(0); }
static void vt_set(Obj *o, u64 t) { if (o->a) { u64 b = now_us() - t; o->arg = b >> 32; o->addr = b; } else { o->b = t >> 32; o->c = t; } }
static void h_sceKernelStartVTimer(void) { GET(T_VTIMER, E_UNK_VTIMER); if (o->a) RET(1); u64 t = vt_time(o); o->a = 1; vt_set(o, t); RET(0); }
static void h_sceKernelStopVTimer(void) { GET(T_VTIMER, E_UNK_VTIMER); if (!o->a) RET(0); u64 t = vt_time(o); o->a = 0; vt_set(o, t); RET(1); }
static void h_sceKernelGetVTimerTime(void) { GET(T_VTIMER, E_UNK_VTIMER); u64 t = vt_time(o); M32(A1) = t; M32(A1 + 4) = t >> 32; RET(0); }
static void h_sceKernelGetVTimerTimeWide(void) { GET(T_VTIMER, E_UNK_VTIMER); RET64(vt_time(o)); }
static void h_sceKernelGetVTimerBase(void) { GET(T_VTIMER, E_UNK_VTIMER); M32(A1) = o->addr; M32(A1 + 4) = o->arg; RET(0); }
static void h_sceKernelSetVTimerTime(void) { GET(T_VTIMER, E_UNK_VTIMER); vt_set(o, M32(A1) | (u64)M32(A1 + 4) << 32); RET(0); }
static void h_sceKernelSetVTimerHandler(void) { GET(T_VTIMER, E_UNK_VTIMER); u64 t = A1 ? M32(A1) | (u64)M32(A1 + 4) << 32 : 0, v = vt_time(o); o->func = A2; o->size = A3; o->when = A2 ? now_us() + (t > v ? t - v : 1) : 0; RET(0); }
static void h_sceKernelSetVTimerHandlerWide(void) { GET(T_VTIMER, E_UNK_VTIMER); u64 t = A2 | (u64)A3 << 32, v = vt_time(o); o->func = A4; o->size = A5; o->when = A4 ? now_us() + (t > v ? t - v : 1) : 0; RET(0); }
static void h_sceKernelCancelVTimerHandler(void) { GET(T_VTIMER, E_UNK_VTIMER); o->func = 0; o->when = 0; RET(0); }
static void h_sceKernelGetSystemTime(void) { u64 t = now_us(); M32(A0) = t; M32(A0 + 4) = t >> 32; RET(0); }
static void h_sceKernelGetSystemTimeWide(void) { RET64(now_us()); }
static void h_sceKernelGetSystemTimeLow(void) { RET((u32)now_us()); }
static void h_sceKernelUSec2SysClock(void) { M32(A1) = A0; M32(A1 + 4) = 0; RET(0); }
static void h_sceKernelUSec2SysClockWide(void) { RET64(A0); }
static void h_sceKernelSysClock2USec(void) { u64 t = M32(A0) | (u64)M32(A0 + 4) << 32; if (A1) M32(A1) = t / 1000000; if (A2) M32(A2) = t % 1000000; RET(0); }
static void h_sceKernelSysClock2USecWide(void) { u64 t = A0 | (u64)A1 << 32; if (A2) M32(A2) = t / 1000000; if (A3) M32(A3) = t % 1000000; RET(0); }
/* interrupts: only the one of the picture */
static void h_sceKernelRegisterSubIntrHandler(void) { if (A0 != 30 || A1 > 15) RET(0); vbl[A1].func = A2; vbl[A1].arg = A3; vbl[A1].on = 0; RET(0); }
static void h_sceKernelReleaseSubIntrHandler(void) { if (A0 == 30 && A1 < 16) memset(&vbl[A1], 0, sizeof *vbl); RET(0); }
static void h_sceKernelEnableSubIntr(void) { if (A0 == 30 && A1 < 16) vbl[A1].on = 1; RET(0); }
static void h_sceKernelDisableSubIntr(void) { if (A0 == 30 && A1 < 16) vbl[A1].on = 0; RET(0); }
static int intr = 1;
static void h_sceKernelCpuSuspendIntr(void) { int w = intr; intr = 0; RET(w); }
static void h_sceKernelCpuResumeIntr(void) { intr = A0; RET(0); }
static void h_sceKernelCpuResumeIntrWithSync(void) { intr = A0; RET(0); }
static void h_sceKernelIsCpuIntrSuspended(void) { RET(!A0); }
static void h_sceKernelIsCpuIntrEnable(void) { RET(intr); }
static void h_sceKernelIsIntrContext(void) { RET(in_guest > 0 && (!cur || cur->status != S_RUN)); }
/* memory */
static void h_sceKernelAllocPartitionMemory(void) { u32 uid = 0; u32 at = mem_alloc(str(A1), A2, A3, A4, &uid); RET(at ? uid : 0x800200D9); }
static void h_sceKernelFreePartitionMemory(void) { mem_free_all(A0); RET(0); }
static void h_sceKernelGetBlockHeadAddr(void) { Obj *o = obj_get(A0, T_BLOCK); RET(o ? o->addr : 0x800200CB); }
static void h_sceKernelMaxFreeMemSize(void) { RET(mem_largest()); }
static void h_sceKernelTotalFreeMemSize(void) { RET(mem_total()); }
static void h_sceKernelPartitionMaxFreeMemSize(void) { RET(mem_largest()); }
static void h_sceKernelPartitionTotalFreeMemSize(void) { RET(mem_total()); }
static void h_sceKernelExitGame(void) { exit_game = 1; cpu.left = 0; RET(0); }
static void h_sceKernelLoadExec(void) { snprintf(start_next, sizeof start_next, "%s", str(A0)); exit_game = 2; cpu.left = 0; RET(0); }
/* thread-local storage */
static void h_sceKernelCreateTlspl(void) { Obj *o = obj_new(T_TLS, str(A0), A2); if (!o) RET(E_NOMEM); o->size = ALIGN(A3, 16); o->a = A4; o->addr = mem_take("tls", A2 & 0x4000 ? 1 : 0, o->size * A4, 0, 256); if (!o->addr) { obj_free(o); RET(E_NOMEM); } memset(AT(o->addr), 0, o->size * A4); o->list = calloc(A4, 4); RET(o->uid); }
static void h_sceKernelDeleteTlspl(void) { GET(T_TLS, E_UNK_FPL); mem_give(o->addr); obj_free(o); RET(0); }
static void h_sceKernelGetTlsAddr(void) { Obj *o = obj_get(A0, T_TLS); if (!o || !cur) RET(0); for (int i = 0; i < o->a; i++) if (o->list[i] == cur->uid) RET(o->addr + i * o->size); for (int i = 0; i < o->a; i++) if (!o->list[i] || !obj_get(o->list[i], T_THREAD)) { o->list[i] = cur->uid; memset(AT(o->addr + i * o->size), 0, o->size); RET(o->addr + i * o->size); } RET(0); }
static void h_sceKernelFreeTlspl(void) { GET(T_TLS, E_UNK_FPL); for (int i = 0; i < o->a; i++) if (o->list[i] == cur->uid) o->list[i] = 0; RET(0); }

const Call kernel_calls[] = {
	CALL(sceKernelCreateThread), CALL(sceKernelStartThread), CALL(sceKernelDeleteThread), CALL(sceKernelTerminateThread), CALL(sceKernelTerminateDeleteThread), CALL(sceKernelExitThread), CALL(sceKernelExitDeleteThread), CALL(sceKernelGetThreadId),
	CALL(sceKernelGetThreadCurrentPriority), CALL(sceKernelGetThreadExitStatus), CALL(sceKernelCheckThreadStack), CALL(sceKernelGetThreadStackFreeSize), CALL(sceKernelChangeThreadPriority), CALL(sceKernelChangeCurrentThreadAttr), CALL(sceKernelRotateThreadReadyQueue),
	CALL(sceKernelSuspendThread), CALL(sceKernelResumeThread), CALL(sceKernelSleepThread), CALL(sceKernelSleepThreadCB), CALL(sceKernelWakeupThread), CALL(sceKernelCancelWakeupThread), CALL(sceKernelReleaseWaitThread), CALL(sceKernelWaitThreadEnd), CALL(sceKernelWaitThreadEndCB),
	CALL(sceKernelDelayThread), CALL(sceKernelDelayThreadCB), CALL(sceKernelDelaySysClockThread), CALL(sceKernelDelaySysClockThreadCB), CALL(sceKernelSuspendDispatchThread), CALL(sceKernelResumeDispatchThread), CALL(sceKernelReferThreadStatus), CALL(sceKernelReferThreadRunStatus), CALL(sceKernelReferSystemStatus), CALL(sceKernelGetThreadmanIdList), CALL(sceKernelGetThreadmanIdType),
	CALL(sceKernelCreateSema), CALL(sceKernelDeleteSema), CALL(sceKernelSignalSema), CALL(sceKernelWaitSema), CALL(sceKernelWaitSemaCB), CALL(sceKernelPollSema), CALL(sceKernelCancelSema), CALL(sceKernelReferSemaStatus),
	CALL(sceKernelCreateEventFlag), CALL(sceKernelDeleteEventFlag), CALL(sceKernelSetEventFlag), CALL(sceKernelClearEventFlag), CALL(sceKernelWaitEventFlag), CALL(sceKernelWaitEventFlagCB), CALL(sceKernelPollEventFlag), CALL(sceKernelCancelEventFlag), CALL(sceKernelReferEventFlagStatus),
	CALL(sceKernelCreateMbx), CALL(sceKernelDeleteMbx), CALL(sceKernelSendMbx), CALL(sceKernelReceiveMbx), CALL(sceKernelReceiveMbxCB), CALL(sceKernelPollMbx), CALL(sceKernelCancelReceiveMbx), CALL(sceKernelReferMbxStatus),
	CALL(sceKernelCreateMsgPipe), CALL(sceKernelDeleteMsgPipe), CALL(sceKernelSendMsgPipe), CALL(sceKernelSendMsgPipeCB), CALL(sceKernelTrySendMsgPipe), CALL(sceKernelReceiveMsgPipe), CALL(sceKernelReceiveMsgPipeCB), CALL(sceKernelTryReceiveMsgPipe), CALL(sceKernelCancelMsgPipe), CALL(sceKernelReferMsgPipeStatus),
	CALL(sceKernelCreateMutex), CALL(sceKernelDeleteMutex), CALL(sceKernelLockMutex), CALL(sceKernelLockMutexCB), CALL(sceKernelTryLockMutex), CALL(sceKernelUnlockMutex), CALL(sceKernelReferMutexStatus),
	CALL(sceKernelCreateLwMutex), CALL(sceKernelDeleteLwMutex), CALL(sceKernelLockLwMutex), CALL(sceKernelLockLwMutexCB), CALL(sceKernelTryLockLwMutex), CALL(sceKernelUnlockLwMutex),
	CALL(sceKernelCreateFpl), CALL(sceKernelDeleteFpl), CALL(sceKernelAllocateFpl), CALL(sceKernelAllocateFplCB), CALL(sceKernelTryAllocateFpl), CALL(sceKernelFreeFpl), CALL(sceKernelCancelFpl), CALL(sceKernelReferFplStatus),
	CALL(sceKernelCreateVpl), CALL(sceKernelDeleteVpl), CALL(sceKernelAllocateVpl), CALL(sceKernelAllocateVplCB), CALL(sceKernelTryAllocateVpl), CALL(sceKernelFreeVpl), CALL(sceKernelCancelVpl), CALL(sceKernelReferVplStatus),
	CALL(sceKernelCreateCallback), CALL(sceKernelDeleteCallback), CALL(sceKernelNotifyCallback), CALL(sceKernelCancelCallback), CALL(sceKernelGetCallbackCount), CALL(sceKernelCheckCallback), CALL(sceKernelReferCallbackStatus), CALL(sceKernelRegisterExitCallback),
	CALL(sceKernelSetAlarm), CALL(sceKernelSetSysClockAlarm), CALL(sceKernelCancelAlarm), CALL(sceKernelCreateVTimer), CALL(sceKernelDeleteVTimer), CALL(sceKernelStartVTimer), CALL(sceKernelStopVTimer), CALL(sceKernelGetVTimerTime), CALL(sceKernelGetVTimerTimeWide), CALL(sceKernelGetVTimerBase), CALL(sceKernelSetVTimerTime), CALL(sceKernelSetVTimerHandler), CALL(sceKernelSetVTimerHandlerWide), CALL(sceKernelCancelVTimerHandler),
	CALL(sceKernelGetSystemTime), CALL(sceKernelGetSystemTimeWide), CALL(sceKernelGetSystemTimeLow), CALL(sceKernelUSec2SysClock), CALL(sceKernelUSec2SysClockWide), CALL(sceKernelSysClock2USec), CALL(sceKernelSysClock2USecWide),
	CALL(sceKernelRegisterSubIntrHandler), CALL(sceKernelReleaseSubIntrHandler), CALL(sceKernelEnableSubIntr), CALL(sceKernelDisableSubIntr), CALL(sceKernelCpuSuspendIntr), CALL(sceKernelCpuResumeIntr), CALL(sceKernelCpuResumeIntrWithSync), CALL(sceKernelIsCpuIntrSuspended), CALL(sceKernelIsCpuIntrEnable), CALL(sceKernelIsIntrContext),
	CALL(sceKernelAllocPartitionMemory), CALL(sceKernelFreePartitionMemory), CALL(sceKernelGetBlockHeadAddr), CALL(sceKernelMaxFreeMemSize), CALL(sceKernelTotalFreeMemSize), CALL(sceKernelPartitionMaxFreeMemSize), CALL(sceKernelPartitionTotalFreeMemSize), CALL(sceKernelExitGame), CALL(sceKernelLoadExec),
	CALL(sceKernelCreateTlspl), CALL(sceKernelDeleteTlspl), CALL(sceKernelGetTlsAddr), CALL(sceKernelFreeTlspl), { NULL }
};
