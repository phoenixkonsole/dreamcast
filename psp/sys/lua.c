/* Programs in Lua 5.1: the interpreter in the program lies at the same addresses here, and so does all it works with. This is a second one
 * beside it. The program's interpreter comes by with each instruction; those that only need tables, numbers and functions in Lua are done
 * here, one after the other, until one comes that needs more (memory, text, functions in C, metatables, errors). That one the program does.
 * Nothing is changed before it is clear that an instruction can be done to its end.
 *
 * It is made for numbers that are float. How the data look follows lobject.h and lstate.h of Lua 5.1, Copyright (C) 1994-2012 Lua.org,
 * PUC-Rio, MIT license. (c) 2026 Pascal Papara. GPL v3 or later. */
#pragma GCC optimize("no-fast-math", "fp-contract=off")
#include <stddef.h>
#include "psp.h"
#include "native.h"

enum { NIL, BOOLEAN, LIGHT, NUMBER, STRING, TABLE, FUNCTION, USERDATA, THREAD };
typedef union { u32 w; float n; s32 i; u32 p; } Val;
typedef struct { Val v; u32 tt; } Tv;
typedef struct { Tv val; Val k; u32 ktt, next; } Node;
typedef struct { u32 next; u8 tt, marked, flags, lsize; u32 meta, array, node, lastfree, gclist; s32 sizearray; } Table_;
typedef struct { u32 next; u8 tt, marked, is_c, nups; u32 gclist, env, p, up[1]; } Closure;
typedef struct { u32 next, head, k, code, pad[14]; u8 nups, params, vararg, stack; } Proto;
typedef struct { u32 base, func, top, savedpc; s32 results, tails; } Ci;
typedef struct { u32 pad[2], top, base, g, ci, savedpc, stack_last, stack, end_ci, pad2[12], openup; } State_;
_Static_assert(offsetof(Table_, sizearray) == 28 && offsetof(Closure, up) == 20 && offsetof(Proto, nups) == 72 && offsetof(State_, openup) == 88 && sizeof(Node) == 20, "as the program has it");
#define P(t, a) ((t *)AT(a))
#define NOTHING_ 0x08870678u                        /* luaO_nilobject */
static const Tv none = { { 0 }, NIL };

static inline const Tv *text_in(const Table_ *t, u32 key) { const Node *n = P(Node, t->node) + (P(u32, key)[2] & ((1u << t->lsize) - 1)); for (;;) { if (n->k.p == key && n->ktt == STRING) return &n->val; if (!n->next) return &none; n = P(Node, n->next); } }
static inline const Tv *number_in(const Table_ *t, float f) {
	if (f > -1e9f && f < 1e9f) { s32 k = (s32)f; if ((float)k == f && (u32)(k - 1) < (u32)t->sizearray) return P(Tv, t->array) + k - 1; } if (!t->lsize) { const Node *n = P(Node, t->node); return n->ktt == NUMBER && n->k.n == f ? &n->val : &none; }
	Val v = { .n = f }; const Node *n = P(Node, t->node) + (f == 0 ? 0 : v.w % (((1u << t->lsize) - 1) | 1)); for (;;) { if (n->ktt == NUMBER && n->k.n == f) return &n->val; if (!n->next) return &none; n = P(Node, n->next); }
}
/* NULL: the program shall look itself */
static inline const Tv *find(const Table_ *t, const Tv *k) {
	if (k->tt == STRING) return text_in(t, k->v.p); if (k->tt == NUMBER) return number_in(t, k->v.n);
	if (k->tt == NIL || t->lsize > 3) return NULL; const Node *n = P(Node, t->node), *e = n + (1 << t->lsize); for (; n < e; n++) if (n->ktt == k->tt && n->k.w == k->v.w) return &n->val; return &none;
}
/* t[k], through tables that stand in for others */
static const Tv *get(const State_ *L, const Tv *t, const Tv *k) {
	for (int i = 0; i < 20; i++) {
		if (t->tt != TABLE) return NULL; const Table_ *h = P(Table_, t->v.p); const Tv *v = find(h, k); if (!v) return NULL; if (v->tt != NIL || !h->meta) return v;
		const Table_ *m = P(Table_, h->meta); if (m->flags & 1) return v; t = text_in(m, P(u32, L->g)[40]); if (t->tt == NIL) return v;
	}
	return NULL;
}
static int put(const Tv *t, const Tv *k, const Tv *v) {
	if (t->tt != TABLE) return 0; Table_ *h = P(Table_, t->v.p); Tv *o = (Tv *)find(h, k); if (!o || o == &none || (o->tt == NIL && h->meta)) return 0;
	if (v->tt >= STRING && h->marked & 4 && P(u8, v->v.p)[5] & 3) return 0;      /* the collector of garbage has to hear of this */
	*o = *v; h->flags = 0; return 1;
}
static inline int is_false(const Tv *v) { return v->tt == NIL || (v->tt == BOOLEAN && !v->v.w); }
static inline float floor_(float f) { if (!(f > -8388608.0f && f < 8388608.0f)) return f; s32 i = (s32)f; return (float)i > f ? (float)(i - 1) : (float)i; }

u32 lua_done, lua_back, lua_why[64];
/* at the place where the program takes the next instruction. r30: L, r22: where it is, r23: base, r18: closure, r19: constants, r2: hooks */
static void h_lua(void) {
	u32 *r = cpu.r; if (r[2] & 12) { r[16] = M32(r[22]); cpu.pc = 0x088231EC; return; }
	State_ *L = P(State_, r[30]); const u32 *pc = P(u32, r[22]); Tv *base = P(Tv, r[23]); Closure *cl = P(Closure, r[18]); const Tv *k = P(Tv, r[19]); int n = cpu.left / 10 + 1, first = n; u32 i;
#define RA (base + (i >> 6 & 255))
#define RB (base + (i >> 23))
#define RC (base + (i >> 14 & 511))
#define KX (k + (i >> 14))
#define RKB (i >> 31 ? k + (i >> 23 & 255) : base + (i >> 23))
#define RKC (i >> 22 & 1 ? k + (i >> 14 & 255) : base + (i >> 14 & 255))
#define SBX(i) ((s32)((i) >> 14) - 131071)
#define GO goto *what[(i = *pc) & 63]
#define NEXT { if (--n <= 0) { i = pc[1]; pc++; goto out; } pc++; GO; }
#define LOOK_BACK goto out
#define MATH(x) { const Tv *b = RKB, *c = RKC; if (b->tt != NUMBER || c->tt != NUMBER) LOOK_BACK; float p = b->v.n, q = c->v.n; Tv *a = RA; a->v.n = (x); a->tt = NUMBER; NEXT }
#define JUMP_IF(c) { if (c) pc += SBX(pc[1]); pc++; NEXT }
	static const void *const what[64] = { &&MOVE, &&LOADK, &&LOADBOOL, &&LOADNIL, &&GETUPVAL, &&GETGLOBAL, &&GETTABLE, &&SETGLOBAL, &&SETUPVAL, &&SETTABLE, &&out, &&SELF, &&ADD, &&SUB, &&MUL, &&DIV, &&MOD, &&out, &&UNM, &&NOT, &&LEN, &&out, &&JMP, &&EQ, &&LT, &&LE, &&TEST, &&TESTSET, &&CALL, &&out, &&RETURN, &&FORLOOP, &&FORPREP, [33 ... 63] = &&out };
	GO;
MOVE: *RA = *RB; NEXT
LOADK: *RA = *KX; NEXT
LOADBOOL: { Tv *a = RA; a->v.w = i >> 23; a->tt = BOOLEAN; if (i >> 14 & 511) pc++; NEXT }
LOADNIL: { Tv *a = RA, *b = RB; do (b--)->tt = NIL; while (b >= a); NEXT }
GETUPVAL: *RA = *P(Tv, P(u32, cl->up[i >> 23])[2]); NEXT
GETGLOBAL: { Tv t = { { cl->env }, TABLE }; const Tv *v = get(L, &t, KX); if (!v) LOOK_BACK; *RA = *v; NEXT }
GETTABLE: { const Tv *v = get(L, RB, RKC); if (!v) LOOK_BACK; *RA = *v; NEXT }
SETGLOBAL: { Tv t = { { cl->env }, TABLE }; if (!put(&t, KX, RA)) LOOK_BACK; NEXT }
SETUPVAL: { u32 u = cl->up[i >> 23]; const Tv *a = RA; if (a->tt >= STRING && P(u8, u)[5] & 4 && P(u8, a->v.p)[5] & 3) LOOK_BACK; *P(Tv, P(u32, u)[2]) = *a; NEXT }
SETTABLE: if (!put(RA, RKB, RKC)) LOOK_BACK; NEXT
SELF: { Tv t = *RB; const Tv *v = get(L, &t, RKC); if (!v) LOOK_BACK; Tv *a = RA; a[1] = t; a[0] = *v; NEXT }
ADD: MATH(p + q)
SUB: MATH(p - q)
MUL: MATH(p * q)
DIV: MATH(p / q)
MOD: MATH(p - floor_(p / q) * q)
UNM: { const Tv *b = RB; if (b->tt != NUMBER) LOOK_BACK; Tv *a = RA; a->v.w = b->v.w ^ 0x80000000; a->tt = NUMBER; NEXT }
NOT: { int f = is_false(RB); Tv *a = RA; a->v.w = f; a->tt = BOOLEAN; NEXT }
LEN: {
		const Tv *b = RB; float f; if (b->tt == STRING) f = (float)P(s32, b->v.p)[3]; else {
			if (b->tt != TABLE) LOOK_BACK; const Table_ *t = P(Table_, b->v.p); int j = t->sizearray; const Tv *a = P(Tv, t->array);
			if (j > 0 && a[j - 1].tt == NIL) { int l = 0; while (j - l > 1) { int m = (l + j) / 2; if (a[m - 1].tt == NIL) j = m; else l = m; } f = l; }
			else { const Tv *v = number_in(t, j + 1); if (v->tt != NIL) LOOK_BACK; f = j; }
		}
		Tv *a = RA; a->v.n = f; a->tt = NUMBER; NEXT }
JMP: pc += SBX(i); NEXT
EQ: {
		const Tv *b = RKB, *c = RKC; int e; if (b->tt != c->tt) e = 0; else if (b->tt == NIL) e = 1; else if (b->tt == NUMBER) e = b->v.n == c->v.n; else { e = b->v.w == c->v.w; if (!e && (b->tt == TABLE || b->tt == USERDATA) && P(u32, b->v.p)[2] && P(u32, c->v.p)[2]) LOOK_BACK; }
		JUMP_IF(e == (int)(i >> 6 & 255)) }
LT: { const Tv *b = RKB, *c = RKC; if (b->tt != NUMBER || c->tt != NUMBER) LOOK_BACK; JUMP_IF((b->v.n < c->v.n) == (int)(i >> 6 & 255)) }
LE: { const Tv *b = RKB, *c = RKC; if (b->tt != NUMBER || c->tt != NUMBER) LOOK_BACK; JUMP_IF((b->v.n <= c->v.n) == (int)(i >> 6 & 255)) }
TEST: JUMP_IF(is_false(RA) != (int)(i >> 14 & 511))
TESTSET: { const Tv *b = RB; int go = is_false(b) != (int)(i >> 14 & 511); if (go) *RA = *b; JUMP_IF(go) }
CALL: {
		Tv *f = RA; if (f->tt != FUNCTION) LOOK_BACK; Closure *c = P(Closure, f->v.p); if (c->is_c) LOOK_BACK; const Proto *p = P(Proto, c->p); Tv *top = i >> 23 ? f + (i >> 23) : P(Tv, L->top);
		if (p->vararg || (s32)(L->stack_last - (u32)(uintptr_t)top) <= p->stack * 8 || L->ci == L->end_ci) LOOK_BACK;
		Ci *ci = P(Ci, L->ci); ci->savedpc = (u32)(uintptr_t)(pc + 1); ci++; Tv *b = f + 1; if (top > b + p->params) top = b + p->params; Tv *e = b + p->stack;
		ci->func = (u32)(uintptr_t)f; ci->base = L->base = (u32)(uintptr_t)b; ci->top = (u32)(uintptr_t)e; ci->savedpc = 0; ci->tails = 0; ci->results = (s32)(i >> 14 & 511) - 1; for (; top < e; top++) top->tt = NIL;
		L->ci = (u32)(uintptr_t)ci; L->top = (u32)(uintptr_t)e; L->savedpc = p->code; M32(r[29] + 20)++; cl = c; k = P(Tv, p->k); base = b; pc = P(u32, p->code); if (--n <= 0) { i = *pc; goto out; } GO; }
RETURN: {
		Ci *ci = P(Ci, L->ci); if ((s32)M32(r[29] + 20) <= 1 || (L->openup && P(u32, L->openup)[2] >= (u32)(uintptr_t)base)) LOOK_BACK;
		Tv *from = RA, *e = i >> 23 ? from + (i >> 23) - 1 : P(Tv, L->top), *to = P(Tv, ci->func); int want = ci->results, w = want; ci--;
		for (; w && from < e; w--) *to++ = *from++; for (; w > 0; w--) (to++)->tt = NIL;
		L->ci = (u32)(uintptr_t)ci; L->base = ci->base; L->savedpc = ci->savedpc; L->top = want >= 0 ? ci->top : (u32)(uintptr_t)to; M32(r[29] + 20)--;
		base = P(Tv, ci->base); cl = P(Closure, M32(ci->func)); k = P(Tv, P(Proto, cl->p)->k); pc = P(u32, ci->savedpc); if (--n <= 0) { i = *pc; goto out; } GO; }
FORLOOP: { Tv *a = RA; float s = a[2].v.n, x = a[0].v.n + s, e = a[1].v.n; if (s > 0 ? x <= e : e <= x) { pc += SBX(i); a[0].v.n = x; a[0].tt = NUMBER; a[3].v.n = x; a[3].tt = NUMBER; } NEXT }
FORPREP: { Tv *a = RA; if (a[0].tt != NUMBER || a[1].tt != NUMBER || a[2].tt != NUMBER) LOOK_BACK; a[0].v.n -= a[2].v.n; pc += SBX(i); NEXT }
out:
#ifdef LUA_COUNT
	lua_done += first - n; lua_back++; if (n > 0) lua_why[i & 63]++;
#endif
	cpu.left -= (first - n) * 10; r[22] = (u32)(uintptr_t)pc; r[20] = r[22] + 4; r[23] = (u32)(uintptr_t)base; r[18] = (u32)(uintptr_t)cl; r[19] = (u32)(uintptr_t)k; r[16] = i; cpu.pc = 0x0882328C;
}
void lua_here(void) { M32(0x088231E8) = OP_SYSCALL(hle_own(h_lua)); }
