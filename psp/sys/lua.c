/* Programs in Lua 5.1: the interpreter in the program lies at the same addresses here, and so does all it works with. This is a second one
 * beside it. The program's interpreter comes by with each instruction; those that only need tables, numbers and functions in Lua are done
 * here, one after the other, until one comes that needs more (memory, text, functions in C, metatables, errors). That one the program does.
 * Nothing is changed before it is clear that an instruction can be done to its end.
 *
 * It is made for numbers that are float. How the data look follows lobject.h and lstate.h of Lua 5.1, Copyright (C) 1994-2012 Lua.org,
 * PUC-Rio, MIT license. (c) 2026 Pascal Papara. GPL v3 or later. */
#pragma GCC optimize("no-fast-math", "fp-contract=off")
#include <stddef.h>
#include <math.h>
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
		if (t->tt == USERDATA || t->tt == STRING) { u32 a = t->tt == STRING ? P(u32, L->g)[35] : P(u32, t->v.p)[2]; if (!a) return NULL; t = text_in(P(Table_, a), P(u32, L->g)[40]); if (t->tt == NIL) return NULL; continue; }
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

static inline float ceil_(float f) { if (!(f > -8388608.0f && f < 8388608.0f)) return f; s32 i = (s32)f; return (float)i < f ? (float)(i + 1) : (float)i; }
/* what comes behind this key; 0: nothing, -1: the program shall look */
static int next_(const Table_ *t, const Tv *k, Tv *to) {
	int at = 0, size = t->sizearray, nodes = 1 << t->lsize; const Node *first = P(Node, t->node);
	if (k->tt == NUMBER && k->v.n >= 1 && k->v.n <= (float)size && (float)(s32)k->v.n == k->v.n) at = (s32)k->v.n;
	else if (k->tt != NIL) {
		const Node *n; if (k->tt == STRING) n = first + (P(u32, k->v.p)[2] & (nodes - 1)); else if (k->tt == NUMBER) n = first + (k->v.n == 0 ? 0 : k->v.w % ((u32)(nodes - 1) | 1)); else if (t->lsize <= 3) { for (n = first; n < first + nodes; n++) if (n->ktt == k->tt && n->k.w == k->v.w) break; if (n == first + nodes) return -1; } else return -1;
		while (n->ktt != k->tt || n->k.w != k->v.w) { if (!n->next) return -1; n = P(Node, n->next); } at = size + (int)(n - first) + 1;
	}
	for (const Tv *a = P(Tv, t->array); at < size; at++) if (a[at].tt != NIL) { to[1] = a[at]; to[0].v.n = (float)(at + 1); to[0].tt = NUMBER; return 1; }
	for (at -= size; at < nodes; at++) if (first[at].val.tt != NIL) { to[1] = first[at].val; to[0].v = first[at].k; to[0].tt = first[at].ktt; return 1; }
	return 0;
}
#define F_NEXT 0x08809384u
#define F_IPAIRS_NEXT 0x08809434u
#define COLOUR(n) (*P(float, 0x08870000 + (n)))
/* functions of the program in C that are short and wanted often. f: where the function is and the results go, its arguments behind it. The
 * number of results, or -1: the program shall do it */
static int known(const Closure *c, Tv *f, int args) {
	Tv *a = f + 1; float x, y; if (args < 1) return -1;
	if (c->p == 0x088093E0) { if (a->tt != TABLE) return -1; Tv t = *a; f[0] = *(const Tv *)&c->up[0]; f[1] = t; f[2].v.n = 0; f[2].tt = NUMBER; return 3; }
	if (a->tt != NUMBER) return -1; x = a->v.n;
	switch (c->p) {
	case 0x08816534: for (int i = 1; i < args; i++) if (a[i].tt != NUMBER) return -1; for (int i = 1; i < args; i++) { y = a[i].v.n; if (!(y <= x)) x = y; } break;
	case 0x088164A0: for (int i = 1; i < args; i++) if (a[i].tt != NUMBER) return -1; for (int i = 1; i < args; i++) { y = a[i].v.n; if (y < x) x = y; } break;
	case 0x088165C8: x = floor_(x); break;
	case 0x08816A80: x = ceil_(x); break;
	case 0x08816338: x = x < 0 ? -x : x; break;
	case 0x08816408: x = sinf(x); break;
	case 0x08816A10: x = cosf(x); break;
	case 0x08826124: {                          /* setColor */
		if (args < 3 || a[1].tt != NUMBER || a[2].tt != NUMBER || (args > 3 && a[3].tt != NUMBER && a[3].tt != NIL)) return -1; float q[4] = { x, a[1].v.n, a[2].v.n, args > 3 && a[3].tt == NUMBER ? a[3].v.n : 1 }; u32 v = 0;
		for (int i = 0; i < 4; i++) { float z = q[i] * 255 + .5f; v |= (z >= 255 ? 255u : z > 0 ? (u32)(s32)z : 0) << i * 8; } COLOUR(13612) = q[0]; COLOUR(13608) = q[1]; COLOUR(13604) = q[2]; COLOUR(13600) = q[3]; M32(0x08870000 + 13596) = v; return 0; }
	default: return -1;
	}
	f->v.n = x; f->tt = NUMBER; return 1;
}
#define C_DONE 0x08810338u                          /* in luaD_precall, behind the call of a function in C */
#define CALL_DONE 0x08823754u                       /* in luaV_execute, behind luaD_precall */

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
	static const void *const what[64] = { &&MOVE, &&LOADK, &&LOADBOOL, &&LOADNIL, &&GETUPVAL, &&GETGLOBAL, &&GETTABLE, &&SETGLOBAL, &&SETUPVAL, &&SETTABLE, &&out, &&SELF, &&ADD, &&SUB, &&MUL, &&DIV, &&MOD, &&POW, &&UNM, &&NOT, &&LEN, &&out, &&JMP, &&EQ, &&LT, &&LE, &&TEST, &&TESTSET, &&CALL, &&TAILCALL, &&RETURN, &&FORLOOP, &&FORPREP, &&TFORLOOP, [34 ... 63] = &&out };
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
POW: MATH(q == 2 ? p * p : powf(p, q))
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
		Tv *f = RA; if (f->tt != FUNCTION) LOOK_BACK; Closure *c = P(Closure, f->v.p); Tv *top = i >> 23 ? f + (i >> 23) : P(Tv, L->top);
		if (c->is_c) {
			int want = (int)(i >> 14 & 511) - 1, m = known(c, f, (int)(top - f) - 1); if (m >= 0) { if (want < 0) L->top = (u32)(uintptr_t)(f + m); else { for (; m < want; m++) f[m].tt = NIL; L->top = P(Ci, L->ci)->top; } NEXT }
			if ((s32)(L->stack_last - (u32)(uintptr_t)top) <= 168 || L->ci == L->end_ci || P(u8, r[30])[56] & 3) LOOK_BACK;
			Ci *ci = P(Ci, L->ci); u32 after = (u32)(uintptr_t)(pc + 1), sp = r[29] - 56; L->savedpc = ci->savedpc = after; ci++; L->ci = (u32)(uintptr_t)ci; L->top = (u32)(uintptr_t)top; ci->func = (u32)(uintptr_t)f; ci->base = L->base = ci->func + 8; ci->top = L->top + 160; ci->results = want;
			r[29] = sp; M32(sp + 28) = want; M32(sp + 32) = r[17]; M32(sp + 36) = (u32)(uintptr_t)cl; M32(sp + 40) = (u32)(uintptr_t)k; M32(sp + 44) = after; M32(sp + 48) = ci->func; M32(sp + 52) = CALL_DONE;
			r[16] = r[4] = r[30]; r[31] = C_DONE; cpu.left -= (first - n) * 10 + 20; cpu.pc = c->p; return;
		}
		const Proto *p = P(Proto, c->p);
		if (p->vararg || (s32)(L->stack_last - (u32)(uintptr_t)top) <= p->stack * 8 || L->ci == L->end_ci) LOOK_BACK;
		Ci *ci = P(Ci, L->ci); ci->savedpc = (u32)(uintptr_t)(pc + 1); ci++; Tv *b = f + 1; if (top > b + p->params) top = b + p->params; Tv *e = b + p->stack;
		ci->func = (u32)(uintptr_t)f; ci->base = L->base = (u32)(uintptr_t)b; ci->top = (u32)(uintptr_t)e; ci->savedpc = 0; ci->tails = 0; ci->results = (s32)(i >> 14 & 511) - 1; for (; top < e; top++) top->tt = NIL;
		L->ci = (u32)(uintptr_t)ci; L->top = (u32)(uintptr_t)e; L->savedpc = p->code; M32(r[29] + 20)++; cl = c; k = P(Tv, p->k); base = b; pc = P(u32, p->code); if (--n <= 0) { i = *pc; goto out; } GO; }
TAILCALL: {
		Tv *f = RA; if (f->tt != FUNCTION) LOOK_BACK; Closure *c = P(Closure, f->v.p); Tv *top = i >> 23 ? f + (i >> 23) : P(Tv, L->top); if (c->is_c) { int m = known(c, f, (int)(top - f) - 1); if (m < 0) LOOK_BACK; L->top = (u32)(uintptr_t)(f + m); NEXT }
		const Proto *p = P(Proto, c->p); if (p->vararg || (s32)(L->stack_last - (u32)(uintptr_t)top) <= p->stack * 8 || L->ci == L->end_ci || (L->openup && P(u32, L->openup)[2] >= (u32)(uintptr_t)base)) LOOK_BACK;
		Ci *ci = P(Ci, L->ci); Tv *to = P(Tv, ci->func), *b = to + 1; while (f < top) *to++ = *f++; if (to > b + p->params) to = b + p->params; Tv *e = b + p->stack; for (; to < e; to++) to->tt = NIL;
		ci->base = L->base = (u32)(uintptr_t)b; ci->top = L->top = (u32)(uintptr_t)e; ci->savedpc = L->savedpc = p->code; ci->tails++; cl = c; k = P(Tv, p->k); base = b; pc = P(u32, p->code); if (--n <= 0) { i = *pc; goto out; } GO; }
TFORLOOP: {
		Tv *a = RA, *b = a + 3; if (a->tt != FUNCTION || a[1].tt != TABLE) LOOK_BACK; const Closure *c = P(Closure, a->v.p); if (!c->is_c) LOOK_BACK; const Table_ *t = P(Table_, a[1].v.p); int want = i >> 14 & 511, m; Tv o[2];
		if (c->p == F_NEXT) { m = next_(t, a + 2, o); if (m < 0) LOOK_BACK; } else if (c->p == F_IPAIRS_NEXT && a[2].tt == NUMBER) { float x = (float)((s32)a[2].v.n + 1); const Tv *v = number_in(t, x); o[0].v.n = x; o[0].tt = NUMBER; o[1] = *v; m = v->tt != NIL; } else LOOK_BACK;
		for (int j = m ? 2 : 0; j < want; j++) b[j].tt = NIL; if (m) { a[2] = b[0] = o[0]; if (want > 1) b[1] = o[1]; } L->top = P(Ci, L->ci)->top; JUMP_IF(m) }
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
/* a function in C has come to its end: luaD_poscall, and on with what stands behind the call */
static void h_c_done(void) {
	u32 *r = cpu.r; int m = (s32)r[2]; State_ *L = P(State_, r[16]); if (m < 0 || P(u8, r[16])[56] & 2) { r[3] = r[2]; return; }
	Ci *ci = P(Ci, L->ci); const Tv *from = P(Tv, L->top) - m, *e = P(Tv, L->top); Tv *to = P(Tv, ci->func); int want = ci->results; for (; want && from < e; want--) *to++ = *from++; for (; want > 0; want--) (to++)->tt = NIL;
	ci--; L->ci = (u32)(uintptr_t)ci; L->base = ci->base; L->savedpc = ci->savedpc; L->top = (u32)(uintptr_t)to;
	u32 sp = r[29], self = r[16]; r[16] = M32(sp + 28); r[17] = M32(sp + 32); r[18] = M32(sp + 36); r[19] = M32(sp + 40); r[20] = M32(sp + 44); r[21] = M32(sp + 48); r[31] = M32(sp + 52); r[29] = sp + 56; r[2] = 1; if (r[31] != CALL_DONE) { cpu.pc = r[31]; return; }
	if (r[16] != ~0u) L->top = ci->top; r[23] = L->base; r[22] = r[20]; r[2] = P(u8, self)[56]; h_lua();
}
void lua_here(void) { M32(C_DONE) = OP_SYSCALL(hle_own(h_c_done)); M32(0x088231E8) = OP_SYSCALL(hle_own(h_lua)); }
