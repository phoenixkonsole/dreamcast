/* The interpreter and its world. Follows vm/machine.py and vm/world.py, which are the model: tests/ compare both.
   (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pr.h"
#define PI 3.14159265358979f
#define STACK 2048              /* variables of all running functions */
#define DEEP 40
#ifndef NWAIT
#define NWAIT 64
#endif
#define LIMIT 200000
World pr;
typedef struct { Val *loc; Obj *self; const Func *f; const uint8_t *pc; } Frame;
typedef void (*Native)(Obj *me, Val **a, int n, Val *r);
static char **names; static Str **strs; static int nname, nstr, nnat, nfunc, none, sp, deep; static Func *funcs; static Native *nat; static char **natname; static int16_t *nat_of_name;
static Val stack[STACK]; static struct Shape { uint16_t name, n, *field; Val *start; } *shapes; static int nshape, nasset, nlevel; static Obj **assets, **level;      /* structures; objects that are no actors; those of a level */
static struct { double when, from; int no; Obj *o; int name, link, uuid; float every; } waits[NWAIT]; static int nwait, made;

static void fail(const char *f, ...) { if (pr.err[0]) return; va_list a; va_start(a, f); vsnprintf(pr.err, sizeof pr.err, f, a); va_end(a); }
static void *get(size_t n) { void *p = calloc(1, n ? n : 1); if (!p) { fail("out of memory (%u bytes)", (unsigned)n); return NULL; } pr.bytes += n; return p; }
const char *pr_name(int id) { return id >= 0 && id < nname ? names[id] : "?"; }

/* -------------------------------------------------------------- values */
#define HEAVY(k) ((k) == T_STR || (k) == T_ARR || (k) == T_STRUCT)       /* values that own something */
static inline void drop(Val *v);
static void drop_(Val *v) {
    if (v->t == T_STR && v->s && --v->s->ref == 0) free(v->s);
    if ((v->t == T_ARR || v->t == T_STRUCT) && v->a) { for (int i = 0; i < v->a->n; i++) drop(&v->a->v[i]); free(v->a->v); free(v->a); }
    v->t = T_NONE; v->a = NULL;
}
static inline void drop(Val *v) { if (HEAVY(v->t)) drop_(v); else { v->t = T_NONE; v->a = NULL; } }
static Arr *arr(Val *v) { if (v->t != T_ARR && v->t != T_STRUCT) return NULL; if (!v->a) v->a = calloc(1, sizeof(Arr)); if (!v->a) fail("out of memory"); return v->a; }
static Val *room(Arr *a) {                              /* one more at the end */
    if (a->n == a->room) { int r = a->room ? a->room * 2 : 4; Val *v = realloc(a->v, r * sizeof(Val)); if (!v) { fail("out of memory"); return NULL; } a->v = v; a->room = r; }
    memset(&a->v[a->n], 0, sizeof(Val)); return &a->v[a->n++];
}
static Val copy(const Val *v) {
    Val r = *v; if (!HEAVY(v->t)) return r; if (v->t == T_STR && v->s) v->s->ref++;
    if (v->t == T_ARR || v->t == T_STRUCT) { r.a = NULL; if (v->a && v->a->n) { Arr *a = arr(&r); for (int i = 0; a && i < v->a->n; i++) { Val x = copy(&v->a->v[i]), *to = room(a); if (to) *to = x; } } }
    return r;
}
static void assign_(Val *to, const Val *from);
static inline void assign(Val *to, const Val *from) { int k = from->t; if (k == to->t && k != T_NONE && !HEAVY(k)) *to = *from; else assign_(to, from); }
static void assign_(Val *to, const Val *from) {
    Val n;
    if (from->t == T_NONE) { memset(&n, 0, sizeof n); n.t = to->t; if (n.t == T_NAME) n.i = none; if (n.t == T_CLASS) n.t = T_OBJ; }        /* nothing came back: zero of its kind */
    else { n = copy(from); if (to->t == T_FLOAT && n.t == T_INT) { n.t = T_FLOAT; n.f = (float)n.i; } if (to->t == T_BOOL && n.t == T_INT) n.t = T_BOOL; }
    drop(to); *to = n;
}
static inline Val zero(int t) { Val v; v.t = 0; v.h = 0; v.v[0] = v.v[1] = v.v[2] = 0; if (t >= 32) { v.t = T_STRUCT; v.h = t - 32; return v; } v.t = t; if (t == T_NAME) v.i = none; return v; }
static Arr *parts(Val *v) {                             /* of a structure: made when somebody needs them */
    if (v->t != T_STRUCT) return NULL;
    if (!v->a) { const struct Shape *s = &shapes[v->h]; Arr *a = arr(v); for (int i = 0; a && i < s->n; i++) { Val x = copy(&s->start[i]), *to = room(a); if (to) *to = x; } }
    return v->a;
}
static Val *part(Val *v, int name) { if (v->t != T_STRUCT) return NULL; const struct Shape *s = &shapes[v->h]; for (int i = 0; i < s->n; i++) if (s->field[i] == name) { Arr *a = parts(v); return a && i < a->n ? &a->v[i] : NULL; } return NULL; }
static int same(const Val *a, const Val *b) {
    if (a->t != b->t) return 0;
    switch (a->t) {
    case T_FLOAT: return a->f == b->f;
    case T_STR: return !strcmp(a->s ? a->s->c : "", b->s ? b->s->c : "");
    case T_VEC: case T_ROT: return a->v[0] == b->v[0] && a->v[1] == b->v[1] && a->v[2] == b->v[2];
    case T_OBJ: return a->o == b->o;
    case T_DELEGATE: return a->o == b->o && a->h == b->h;
    case T_STRUCT: if (a->h != b->h) return 0; if (a->a == b->a) return 1; if (!parts((Val *)a) || !parts((Val *)b)) return 0;       /* fall through */
    case T_ARR: { int n = a->a ? a->a->n : 0; if (n != (b->a ? b->a->n : 0)) return 0; for (int i = 0; i < n; i++) if (!same(&a->a->v[i], &b->a->v[i])) return 0; return 1; }
    default: return a->i == b->i;
    }
}
static Val text(const char *s, int n) { Val v = zero(T_STR); v.s = malloc(sizeof(Str) + n + 1); if (!v.s) { fail("out of memory"); return v; } v.s->ref = 1; v.s->n = n; if (s) memcpy(v.s->c, s, n); v.s->c[n] = 0; return v; }
static const char *chars(const Val *v) { return v->t == T_STR && v->s ? v->s->c : v->t == T_NAME ? pr_name(v->i) : ""; }

/* ---------------------------------------------------------------- calls */
static int look(const uint16_t *t, int n, int key) { int a = 0, b = n; while (a < b) { int m = (a + b) / 2; if (t[m] < key) a = m + 1; else b = m; } return a < n && t[a] == key ? a : -1; }
/* what was looked up before is found at once */
static struct { uint16_t cls, name; int at; } slots_[1024], calls_[256];        /* name + 1, so that 0 is empty */
static int function_of(const Obj *o, int name) {
    if (name < 0) return -1;
    unsigned k = (name ^ o->cls * 37) & 255; if (calls_[k].name == (uint16_t)(name + 1) && calls_[k].cls == o->cls) return calls_[k].at;
    const Cls *c = &pr.cls[o->cls]; int i = look(c->fname, c->nfunc, name); i = i < 0 ? -1 : c->func[i]; if (name >= 0 && name < 65535) { calls_[k].cls = o->cls; calls_[k].name = name + 1; calls_[k].at = i; } return i;
}
static int slot_of(const Obj *o, int name) {
    if (name < 0) return -1;
    unsigned k = (name ^ o->cls * 37) & 1023; if (slots_[k].name == (uint16_t)(name + 1) && slots_[k].cls == o->cls) return slots_[k].at;
    const Cls *c = &pr.cls[o->cls]; int i = look(c->vname, c->nvar, name); i = i < 0 ? -1 : c->vsorted[i]; if (name >= 0 && name < 65535) { slots_[k].cls = o->cls; slots_[k].name = name + 1; slots_[k].at = i; } return i;
}
static struct { uint16_t cls, name; uint8_t yes; } kinds_[512];
static int is_a(const Obj *o, int name) {
    unsigned k = (name ^ o->cls * 37) & 511; if (kinds_[k].name == (uint16_t)(name + 1) && kinds_[k].cls == o->cls) return kinds_[k].yes;
    const Cls *c = &pr.cls[o->cls]; int yes = 0; for (int i = 0; i < c->nis && !yes; i++) yes = c->is[i] == name; if (name >= 0 && name < 65535) { kinds_[k].cls = o->cls; kinds_[k].name = name + 1; kinds_[k].yes = yes; } return yes;
}
#ifdef PR_GAME
static Native game_native(const char *name);
#endif
static inline uint16_t u16(Frame *f) { uint16_t v = f->pc[0] | f->pc[1] << 8; f->pc += 2; return v; }
static inline uint32_t u32_(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint32_t u32(Frame *f) { uint32_t v = u32_(f->pc); f->pc += 4; return v; }
static inline float f32(Frame *f) { uint32_t v = u32(f); float r; memcpy(&r, &v, 4); return r; }
static Val *place(Frame *f, Obj *me, Val *tmp);
static void run(const Func *f, Obj *me, Val **a, int n, Val *r);

static void native(int i, Obj *me, Val **a, int n, Val *r) {
    if (i >= 0 && nat[i]) { nat[i](me, a, n, r); return; }
    const char *s = i >= 0 ? natname[i] : "?";
    if (!strncmp(s, "Receive", 7) || !strncmp(s, "UserConstructionScript", 22) || !strncmp(s, "K2_On", 5)) return;      /* empty in the engine */
#ifdef PR_GAME
    static uint8_t told[2048]; if (i < 0 || (i < 2048 && told[i])) { pr.missing++; return; } if (i < 2048) told[i] = 1; printf("PR missing: %s (%s)\n", s, me ? me->name : "?"); pr.missing++;
#else
    if (!pr.missing++) printf("PR missing: %s\n", s);
#endif
}
static void call(Frame *f, Obj *me, int virt, Val *r) {
    int what = u16(f), n = *f->pc++; Val tmp[24], *a[24];
    for (int i = 0; i < n; i++) { if (*f->pc == 0) { tmp[i].t = 0; tmp[i].a = NULL; f->pc++; a[i] = &f->loc[u16(f)]; } else { tmp[i] = zero(0); a[i] = place(f, f->self, &tmp[i]); } }
    if (!pr.err[0]) {
        if (virt) { int k = me ? function_of(me, what) : -1; if (k >= 0) run(&funcs[k], me, a, n, r); else native(nat_of_name[what], me, a, n, r); }
        else if (what & 0x8000) native(what & 0x7fff, me, a, n, r); else run(&funcs[what], me, a, n, r);
    }
    for (int i = 0; i < n; i++) drop(&tmp[i]);
}
static int truth(Frame *f) { if (*f->pc == 0) { f->pc++; const Val *w = &f->loc[u16(f)]; return w->t == T_BOOL || w->t == T_INT ? w->i : 0; } Val t = zero(0), *v = place(f, f->self, &t); int r = v->t == T_BOOL || v->t == T_INT ? v->i : 0; drop(&t); return r; }

static inline Val *fast(Frame *f, Obj *me, Val *tmp) { if (*f->pc == 0) { f->pc++; return &f->loc[u16(f)]; } return place(f, me, tmp); }      /* what stands there most often */
/* Where an expression points to; what has no place of its own goes to tmp, which the caller drops */
static Val *place(Frame *f, Obj *me, Val *tmp) {
    int op = *f->pc++;
    switch (op) {
    case 0x00: return &f->loc[u16(f)];
    case 0x01: { int n = u16(f), s = me ? slot_of(me, n) : -1; if (s >= 0) return &me->var[s];
#ifdef PR_GAME
        pr.warnings++; return tmp;
#endif
        fail("%s has no variable %s", me ? me->name : "nothing", pr_name(n)); return tmp; }
    case 0x0b: return tmp;
    case 0x17: tmp->t = T_OBJ; tmp->o = me; return tmp;
    case 0x19: case 0x1a: {
        Val t = zero(0), *v = place(f, me, &t); Obj *o = v->t == T_OBJ ? v->o : NULL; int n = u16(f); drop(&t);
        if (!o || o->gone) { if (op == 0x19) pr.warnings++; f->pc += n; return tmp; }
        return place(f, o, tmp); }
    case 0x1b: call(f, me, 1, tmp); return tmp;
    case 0x1c: call(f, me, 0, tmp); return tmp;
    case 0x1d: tmp->t = T_INT; tmp->i = (int)u32(f); return tmp;
    case 0x1e: tmp->t = T_FLOAT; tmp->f = f32(f); return tmp;
    case 0x1f: tmp->t = T_STR; tmp->s = strs[u16(f)]; tmp->s->ref++; return tmp;
    case 0x20: tmp->t = T_CLASS; tmp->i = u16(f); return tmp;
    case 0x21: tmp->t = T_NAME; tmp->i = u16(f); return tmp;
    case 0x22: case 0x23: tmp->t = op == 0x22 ? T_ROT : T_VEC; for (int i = 0; i < 3; i++) tmp->v[i] = f32(f); return tmp;
    case 0x27: case 0x28: tmp->t = T_BOOL; tmp->i = op == 0x27; return tmp;
    case 0x2a: tmp->t = T_OBJ; tmp->o = NULL; return tmp;
    case 0x2e: { int n = u16(f); Val t = zero(0), *v = place(f, me, &t); tmp->t = T_OBJ; tmp->o = v->t == T_OBJ && v->o && is_a(v->o, n) ? v->o : NULL; drop(&t); return tmp; }
    case 0x2f: {
        Val t[4], *v[4]; memset(t, 0, sizeof t); for (int i = 0; i < 4; i++) v[i] = place(f, f->self, &t[i]);
        tmp->t = T_LATENT; tmp->h = v[2]->i; tmp->l.o = v[3]->o; tmp->l.link = v[0]->i; tmp->l.uuid = v[1]->i; return tmp; }
    case 0x38: { Val t = zero(0), *v = place(f, me, &t); int k = v->t == T_OBJ && v->o; drop(&t); tmp->t = T_BOOL; tmp->i = k; return tmp; }
    case 0x42: { int k = *f->pc++; Val t = zero(0), *v = place(f, me, &t); tmp->f = v->t == T_VEC || v->t == T_ROT ? v->v[k] : 0; tmp->t = T_FLOAT; return tmp; }
    case 0x43: {                                        /* a part of a structure */
        int k = u16(f); Val t = zero(0), *v = place(f, me, &t), *w = part(v, k); if (!w) { if (v->t != T_NONE) pr.warnings++; drop(&t); return tmp; }
        if (v == &t) { *tmp = copy(w); drop(&t); return tmp; } return w; }
    case 0x44: tmp->t = T_OBJ; tmp->o = assets[u16(f)]; return tmp;
    case 0x45: {
        int k = u16(f), n = *f->pc++; *tmp = zero(32 + k); Arr *a = parts(tmp); for (int i = 0; i < n && !pr.err[0]; i++) { Val t = zero(0), *v = place(f, f->self, &t); if (a && i < a->n) assign(&a->v[i], v); drop(&t); } return tmp; }
    case 0x4b: tmp->t = T_DELEGATE; tmp->h = u16(f); tmp->o = f->self; return tmp;
    case 0x65: { int n = u16(f); tmp->t = T_ARR; tmp->a = NULL; Arr *a = arr(tmp); while (n-- && a) { Val t = zero(0), *v = place(f, f->self, &t), c = copy(v), *to = room(a); if (to) *to = c; drop(&t); } return tmp; }
    case 0x69: {
        Val t = zero(0), *v = place(f, me, &t), *r = NULL; int n = u16(f); const uint8_t *hit = NULL;
        while (n--) { Val c = zero(0), *w = place(f, me, &c); int l = u16(f); if (!hit && same(v, w)) hit = f->pc; f->pc += l; drop(&c); }
        drop(&t); if (!hit) return place(f, me, tmp);
        r = place(f, me, &t); drop(&t);                 /* walks over what is not taken */
        const uint8_t *end = f->pc; f->pc = hit; r = place(f, me, tmp); f->pc = end; return r; }
    case 0x6b: {
        Val t = zero(0), *v = place(f, me, &t), t2 = zero(0), *i = place(f, me, &t2); int k = i->i; Val *r = tmp;
        if (v->t == T_ARR && v->a && k >= 0 && k < v->a->n) { if (v == &t) *tmp = copy(&v->a->v[k]); else r = &v->a->v[k]; } else pr.warnings++;
        drop(&t); drop(&t2); return r; }
    default: fail("%s: unknown instruction %02x", pr_name(f->f->name), op); return tmp;
    }
}

struct Graph { struct Graph *next; const Func *of; Val v[]; };
static Val *graph(Obj *o, const Func *f) {              /* event graphs keep their variables; every class of an object can have one */
    struct Graph *g = o->graph; while (g && g->of != f) g = g->next;
    if (!g && (g = get(sizeof *g + f->nvar * sizeof(Val)))) { g->of = f; g->next = o->graph; o->graph = g; for (int i = 0; i < f->nvar; i++) g->v[i] = zero(f->vars[2 * i]); }
    return g ? g->v : NULL;
}
static void run(const Func *f, Obj *me, Val **a, int n, Val *r) {
    Val *loc; int base = sp, flow[24], nflow = 0; if (n > f->nparam) n = f->nparam;
    if (deep >= DEEP) { fail("%s: calls too deep", pr_name(f->name)); return; }
    if (f->persistent) loc = graph(me, f);
    else { if (sp + f->nvar > STACK) { fail("%s: too many variables", pr_name(f->name)); return; } loc = stack + sp; sp += f->nvar; for (int i = 0; i < f->nvar; i++) loc[i] = zero(f->vars[2 * i]); }
    if (!loc) return;
    deep++; for (int i = 0; i < n; i++) assign(&loc[i], a[i]);
    Frame F = { loc, me, f, f->code };
    while (!pr.err[0]) {
        if (++pr.steps > LIMIT) { fail("%s: an endless loop?", pr_name(f->name)); break; }
        Val t = zero(0), *v; int op = *F.pc;
        switch (op) {
        case 0x04: F.pc++; v = place(&F, me, &t); if (v->t != T_NONE) *r = copy(v); drop(&t); goto end;
        case 0x53: goto end;
        case 0x06: F.pc = f->code + u32_(F.pc + 1); break;
        case 0x07: { uint32_t to = u32_(F.pc + 1); F.pc += 5; if (!truth(&F)) F.pc = f->code + to; break; }
        case 0x4e: { F.pc++; v = place(&F, me, &t); int k = 0, e = f->njump; while (k < e) { int c = (k + e) / 2; if ((int)u32_(f->jumps + 8 * c) < v->i) k = c + 1; else e = c; } if (k == f->njump || (int)u32_(f->jumps + 8 * k) != v->i) fail("%s: no place %d", pr_name(f->name), v->i); else F.pc = f->code + u32_(f->jumps + 8 * k + 4); break; }
        case 0x4c: if (nflow == 24) fail("%s: too many branches", pr_name(f->name)); else flow[nflow++] = u32_(F.pc + 1); F.pc += 5; break;
        case 0x4f: F.pc++; if (truth(&F)) break;        /* fall through */
        case 0x4d: if (!nflow) goto end; F.pc = f->code + flow[--nflow]; break;
        case 0x0f:
            F.pc++;
            if (*F.pc == 0x42) {                        /* a part of a vector */
                int k = F.pc[1]; F.pc += 2; Val *to = place(&F, me, &t), t2 = zero(0), *w = place(&F, me, &t2);
                if (to->t == T_VEC || to->t == T_ROT) to->v[k] = w->t == T_INT ? (float)w->i : w->t == T_FLOAT ? w->f : 0;
                drop(&t2);
            } else { Val *to, t2 = zero(0), *w; if (*F.pc == 0) { F.pc++; to = &loc[u16(&F)]; } else to = place(&F, me, &t); w = fast(&F, me, &t2); if (to != &t && to != w) assign(to, w); drop(&t2); }
            break;
        case 0x64: { F.pc++; const Func *g = &funcs[u16(&F)]; int k = u16(&F); Val *to = graph(me, g); v = place(&F, me, &t); if (to) assign(&to[k], v); break; }
        case 0x31: { F.pc++; Val *to = place(&F, me, &t), l = zero(T_ARR); int c = u16(&F); Arr *x = arr(&l); while (c-- && x) { Val e = zero(0), *w = place(&F, me, &e), y = copy(w), *z = room(x); if (z) *z = y; drop(&e); } drop(to); *to = l; break; }
        case 0x61: { F.pc++; int k = u16(&F); Val *to = place(&F, me, &t), t2 = zero(0), *w = place(&F, me, &t2), d = zero(T_DELEGATE); d.h = k; d.o = w->o; assign(to, &d); drop(&t2); break; }
        case 0x5d: F.pc++; v = place(&F, me, &t); drop(v); v->t = T_ARR; break;
        case 0x5c: case 0x62: {
            F.pc++; Val *to = place(&F, me, &t), t2 = zero(0), *w = place(&F, me, &t2); Arr *x = arr(to); int k = 0; if (!x) { pr.warnings++; break; }
            for (int i = 0; i < x->n; i++) if (!same(&x->v[i], w)) x->v[k++] = x->v[i];
            x->n = k; if (op == 0x5c) { Val *z = room(x); if (z) *z = copy(w); } drop(&t2); break; }
        case 0x63: {
            F.pc++; v = place(&F, me, &t); Val l = copy(v), tmp[24], *b[24]; int c = *F.pc++; memset(tmp, 0, sizeof tmp); for (int i = 0; i < c; i++) b[i] = place(&F, me, &tmp[i]);
            for (int i = 0; l.t == T_ARR && l.a && i < l.a->n; i++) { Val *d = &l.a->v[i], res = zero(0); if (!d->o || d->o->gone) continue; int k = function_of(d->o, d->h); if (k >= 0) run(&funcs[k], d->o, b, c, &res); drop(&res); }
            for (int i = 0; i < c; i++) drop(&tmp[i]);
            drop(&l); break; }
        default: place(&F, me, &t);
        }
        drop(&t);
    }
end:
    for (int i = 0; i < n; i++) if (f->vars[2 * i + 1]) assign(a[i], &loc[i]);
    if (r->t == T_NONE && f->result >= 0) *r = copy(&loc[f->result]);
    if (!f->persistent) { for (int i = 0; i < f->nvar; i++) drop(&loc[i]); sp = base; }
    deep--;
}
static int name_id(const char *s) { for (int i = 0; i < nname; i++) if (!strcasecmp(names[i], s)) return i; return -1; }
static int event(Obj *o, int name, Val *args, int n, Val *r) {
    int k = o->gone || name < 0 || pr.err[0] ? -1 : function_of(o, name); if (k < 0) return 0;
    Val *a[8], none_ = zero(0); for (int i = 0; i < n && i < 8; i++) a[i] = &args[i];
    pr.all += pr.steps; pr.steps = 0; run(&funcs[k], o, a, n, r ? r : &none_); drop(&none_); return 1;
}
int pr_call(Obj *me, const char *name, Val *args, int n, Val *r) { return event(me, name_id(name), args, n, r); }
Val *pr_var(Obj *o, const char *name) { int i = name_id(name), s = o && i >= 0 ? slot_of(o, i) : -1; return s < 0 ? NULL : &o->var[s]; }
Obj *pr_find(const char *name) { for (int i = 0; i < pr.nactor; i++) if (!strcmp(pr.actor[i]->name, name)) return pr.actor[i]; return NULL; }

/* ----------------------------------------------------------------- time */
static int later(double s, Obj *o, int name, int link, int uuid, float every) {
    if (nwait == NWAIT) { fail("too many timers"); return 0; }
    waits[nwait].when = pr.time + (s > 0 ? s : 0); waits[nwait].from = pr.time; waits[nwait].no = ++made; waits[nwait].o = o; waits[nwait].name = name; waits[nwait].link = link; waits[nwait].uuid = uuid; waits[nwait].every = every; nwait++; return made;
}
void pr_advance(double s) {
    double end = pr.time + s; int before = made;       /* no wait at all still means: not before the next step */
#ifdef PR_GAME
    struct { int name, link, n; } same_[32]; int nsame = 0;        /* when many of a kind wake up at once, the later ones in line do so in the next pictures; from then on they wake up apart */
#endif
    while (!pr.err[0]) {
        int b = -1; for (int i = 0; i < nwait; i++) if (waits[i].when <= end && (waits[i].no <= before || waits[i].when > waits[i].from) && (b < 0 || waits[i].when < waits[b].when || (waits[i].when == waits[b].when && waits[i].no < waits[b].no))) b = i;
        if (b < 0) break;
#ifdef PR_GAME
        if (waits[b].uuid && waits[b].when > waits[b].from) {
            int k = 0; while (k < nsame && !(same_[k].name == waits[b].name && same_[k].link == waits[b].link)) k++;
            if (k == nsame && k < 32) { same_[k].name = waits[b].name; same_[k].link = waits[b].link; same_[nsame++].n = 0; }
            if (k < nsame && same_[k].n++ >= 4) { waits[b].when = end + 1e-6; continue; }
        }
#endif
        typeof(waits[0]) w = waits[b]; waits[b] = waits[--nwait]; if (w.when > pr.time) pr.time = w.when;
        if (w.every > 0) later(w.every, w.o, w.name, w.link, w.uuid, w.every);
        if (w.uuid && w.link < 0) continue;     /* nothing follows */
        Val a = zero(T_INT); a.i = w.link; event(w.o, w.name, &a, w.uuid ? 1 : 0, NULL);
    }
    pr.time = end;
}

/* ---------------------------------------------------------------- world */
static float away(const Obj *a, const Obj *b) { float x = a->pos[0] - b->pos[0], y = a->pos[1] - b->pos[1], z = a->pos[2] - b->pos[2]; return sqrtf(x * x + y * y + z * z); }
static int blocked(const Obj *o, float x, float y) {    /* by the ground: nothing there, or a step too high */
    static const float side[5][2] = { { 0, 0 }, { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    for (int i = 0; i < 5 && pr.ground; i++) { int g = pr.ground(x + side[i][0] * o->radius, y + side[i][1] * o->radius); if (g <= PR_NOWHERE || fabsf(g - o->pos[2]) > 60) return 1; }
    return 0;
}
static void stand(Obj *o) { int g = pr.ground ? pr.ground(o->pos[0], o->pos[1]) : PR_NOWHERE; if (g > PR_NOWHERE && fabsf(g - o->pos[2]) <= 100) o->pos[2] = g; }
static void move(Obj *o, float dx, float dy) {          /* slides along walls, in parts so that nobody jumps through one */
    int parts = (int)ceilf(sqrtf(dx * dx + dy * dy) / 20); if (parts < 1) parts = 1;
    float d[2] = { dx / parts, dy / parts };
    while (parts--) for (int k = 0; k < 2; k++) {
        float x = o->pos[0] + (k ? 0 : d[0]), y = o->pos[1] + (k ? d[1] : 0), r = o->radius; int hit = 0;
        for (int i = 0; i < pr.nwall && !hit; i++) hit = pr.wall[i].x0 - r < x && x < pr.wall[i].x1 + r && pr.wall[i].y0 - r < y && y < pr.wall[i].y1 + r;
        if (!hit && !blocked(o, x, y)) { o->pos[0] = x; o->pos[1] = y; stand(o); }
    }
}
Obj *pr_new(int cls) {
    if (pr.nactor == MAXACTOR) { fail("too many actors"); return NULL; }
    Obj *o = get(sizeof(Obj)); if (!o) return NULL;
    o->cls = cls; o->name = names[pr.cls[cls].name]; o->radius = 40; o->speed = 600; o->var = get(pr.cls[cls].nvar * sizeof(Val)); if (!o->var) return NULL;
    for (int i = 0; i < pr.cls[cls].nvar; i++) o->var[i] = copy(&pr.cls[cls].start[i]);
    return pr.actor[pr.nactor++] = o;
}
static int n_tick, n_begin, n_build, n_over, n_off, n_gone; 
#ifndef PR_GAME
static uint32_t touching[MAXACTOR][MAXACTOR / 32];
#endif

static void begin(Obj *o) { if (!o->begun) { o->begun = 1; event(o, n_build, NULL, 0, NULL); event(o, n_begin, NULL, 0, NULL); } }
void pr_begin(void) { for (int i = 0; i < pr.nactor; i++) begin(pr.actor[i]); }
static void inputs(const char *kind, const char *name, Val *v) {       /* the editor puts a number behind the names of these events */
    if (pr.player < 0) return;
    Obj *o = pr.actor[pr.player]; const Cls *c = &pr.cls[o->cls]; char s[64]; int l = snprintf(s, sizeof s, "%s_%s_", kind, name);
    for (int i = 0; i < c->nfunc; i++) if (!strncmp(names[c->fname[i]], s, l)) event(o, c->fname[i], v, 1, NULL);
}
void pr_press(const char *action) { Val v = zero(T_OTHER); inputs("InpActEvt", action, &v); }
void pr_axis(const char *name, float value) { Val v = zero(T_FLOAT); v.f = value; inputs("InpAxisEvt", name, &v); }
#ifndef PR_GAME
void pr_step(float dt, float forward, float right) {
    pr.dt = dt; Val v = zero(T_FLOAT); v.f = forward; inputs("InpAxisEvt", "MoveForward", &v); v.f = right; inputs("InpAxisEvt", "MoveRight", &v);
    v.f = dt; for (int i = 0; i < pr.nactor; i++) event(pr.actor[i], n_tick, &v, 1, NULL);
    for (int i = 0; i < pr.nactor; i++) {
        Obj *o = pr.actor[i]; float x = o->push[0], y = o->push[1], l = sqrtf(x * x + y * y); o->push[0] = o->push[1] = 0; if (o->gone || l <= 1e-4f) continue;
        float k = o->speed * dt / (l > 1 ? l : 1); move(o, x * k, y * k); o->rot[1] = atan2f(y, x) * 180 / PI;
    }
    if (pr.ground) for (int i = 0; i < pr.nactor; i++) if (!pr.actor[i]->gone) stand(pr.actor[i]);
    pr_advance(dt);
    for (int i = 0; i < pr.nactor; i++) for (int j = 0; j < pr.nactor; j++) if (i != j) {
        Obj *a = pr.actor[i], *b = pr.actor[j]; int now = !a->gone && !b->gone && away(a, b) < a->radius + b->radius, was = touching[i][j / 32] >> (j % 32) & 1;
        if (now != was) { touching[i][j / 32] ^= 1u << (j % 32); Val o = zero(T_OBJ); o.o = b; if (!b->gone) event(a, now ? n_over : n_off, &o, 1, NULL); }
    }
}
#endif

/* ---------------------------------------------- what the engine has in C++ */
#define F(k) (a[k]->t == T_INT ? (float)a[k]->i : a[k]->f)
#define N(name, least) static void n_##name(Obj *me, Val **a, int n, Val *r) { (void)me; (void)a; if (n < least) { fail(#name ": arguments missing"); return; } (void)r;
#define INT(e) { int x_ = (e); r->t = T_INT; r->i = x_; }
#define BOOL(e) { int x_ = (e); r->t = T_BOOL; r->i = x_; }
#define FLT(e) { float x_ = (e); r->t = T_FLOAT; r->f = x_; }
#define VEC(x, y, z) { float x_ = (x), y_ = (y), z_ = (z); r->t = T_VEC; r->v[0] = x_; r->v[1] = y_; r->v[2] = z_; }
#define I2(name, e) N(name, 2) int x = a[0]->i, y = a[1]->i; INT(e) }
#define IB(name, e) N(name, 2) int x = a[0]->i, y = a[1]->i; BOOL(e) }
#define F1(name, e) N(name, 1) float x = F(0); FLT(e) }
#define F2(name, e) N(name, 2) float x = F(0), y = F(1); FLT(e) }
#define FB(name, e) N(name, 2) float x = F(0), y = F(1); BOOL(e) }
I2(Add_IntInt, (int)((unsigned)x + y)) I2(Subtract_IntInt, (int)((unsigned)x - y)) I2(Multiply_IntInt, (int)((unsigned)x * y)) I2(Divide_IntInt, y ? y == -1 ? (int)-(unsigned)x : x / y : 0) I2(Percent_IntInt, y && y != -1 ? x % y : 0)
I2(Min, x < y ? x : y) I2(Max, x > y ? x : y) IB(Less_IntInt, x < y) IB(Greater_IntInt, x > y) IB(LessEqual_IntInt, x <= y) IB(GreaterEqual_IntInt, x >= y) IB(EqualEqual_IntInt, x == y) IB(NotEqual_IntInt, x != y)
IB(BooleanAND, x && y) IB(BooleanOR, x || y) IB(BooleanXOR, !x != !y) IB(EqualEqual_NameName, x == y) IB(NotEqual_NameName, x != y)
F2(Add_FloatFloat, x + y) F2(Subtract_FloatFloat, x - y) F2(Multiply_FloatFloat, x * y) F2(Divide_FloatFloat, y != 0 ? x / y : 0) F2(FMin, x < y ? x : y) F2(FMax, x > y ? x : y) F2(Atan2, atan2f(x, y))
FB(Less_FloatFloat, x < y) FB(Greater_FloatFloat, x > y) FB(LessEqual_FloatFloat, x <= y) FB(GreaterEqual_FloatFloat, x >= y) FB(EqualEqual_FloatFloat, x == y) FB(NotEqual_FloatFloat, x != y)
F1(Abs, fabsf(x)) F1(Sin, sinf(x)) F1(Cos, cosf(x)) F1(Sqrt, x > 0 ? sqrtf(x) : 0) F1(Conv_IntToFloat, x) F1(Conv_BoolToFloat, x ? 1 : a[0]->i ? 1 : 0)
N(FFloor, 1) INT((int)floorf(F(0))) } N(FCeil, 1) INT((int)ceilf(F(0))) } N(FTrunc, 1) INT((int)F(0)) } N(Round, 1) INT((int)floorf(F(0) + .5f)) } N(Not_PreBool, 1) BOOL(!a[0]->i) } N(Conv_BoolToInt, 1) INT(!!a[0]->i) } N(Conv_IntToBool, 1) BOOL(!!a[0]->i) } N(Conv_ByteToInt, 1) INT(a[0]->i) }
N(Clamp, 3) int v = a[0]->i; INT(v < a[1]->i ? a[1]->i : v > a[2]->i ? a[2]->i : v) } N(FClamp, 3) float v = F(0); FLT(v < F(1) ? F(1) : v > F(2) ? F(2) : v) } N(Lerp, 3) FLT(F(0) + (F(1) - F(0)) * F(2)) } N(SelectFloat, 3) FLT(a[2]->i ? F(0) : F(1)) } N(SelectInt, 3) INT(a[2]->i ? a[0]->i : a[1]->i) }
static float ratio(Val **a) { float w = F(2) - F(1); return w != 0 ? (F(0) - F(1)) / w : 0; }
N(MapRangeUnclamped, 5) FLT(F(3) + (F(4) - F(3)) * ratio(a)) } N(MapRangeClamped, 5) float k = ratio(a); FLT(F(3) + (F(4) - F(3)) * (k < 0 ? 0 : k > 1 ? 1 : k)) }
N(EqualEqual_ObjectObject, 2) BOOL(a[0]->o == a[1]->o) } N(NotEqual_ObjectObject, 2) BOOL(a[0]->o != a[1]->o) } N(EqualEqual_StrStr, 2) BOOL(!strcmp(chars(a[0]), chars(a[1]))) } N(NotEqual_StrStr, 2) BOOL(strcmp(chars(a[0]), chars(a[1])) != 0) } N(IsValid, 1) BOOL(a[0]->t == T_OBJ && a[0]->o && !a[0]->o->gone) }
/* vectors */
#define V3(name, e) N(name, 2) float o[3]; for (int k = 0; k < 3; k++) { float x = a[0]->v[k], y = a[1]->v[k]; o[k] = e; } VEC(o[0], o[1], o[2]) }
V3(Add_VectorVector, x + y) V3(Subtract_VectorVector, x - y) V3(Multiply_VectorVector, x * y)
static float size(const float *v) { return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
N(Multiply_VectorFloat, 2) float k = F(1); VEC(a[0]->v[0] * k, a[0]->v[1] * k, a[0]->v[2] * k) } N(VSize, 1) FLT(size(a[0]->v)) } N(Dot_VectorVector, 2) FLT(a[0]->v[0] * a[1]->v[0] + a[0]->v[1] * a[1]->v[1] + a[0]->v[2] * a[1]->v[2]) }
N(Normal, 1) float l = size(a[0]->v), k = l > 1e-4f ? 1 / l : 0; VEC(a[0]->v[0] * k, a[0]->v[1] * k, a[0]->v[2] * k) } N(MakeVector, 3) VEC(F(0), F(1), F(2)) }
N(BreakVector, 4) for (int k = 0; k < 3; k++) { Val v = zero(T_FLOAT); v.f = a[0]->v[k]; assign(a[k + 1], &v); } } N(GetForwardVector, 1) float p = a[0]->v[0] * PI / 180, y = a[0]->v[1] * PI / 180; VEC(cosf(p) * cosf(y), cosf(p) * sinf(y), sinf(p)) }
N(FindLookAtRotation, 2) float x = a[1]->v[0] - a[0]->v[0], y = a[1]->v[1] - a[0]->v[1], z = a[1]->v[2] - a[0]->v[2]; VEC(atan2f(z, sqrtf(x * x + y * y)) * 180 / PI, atan2f(y, x) * 180 / PI, 0) r->t = T_ROT; }
/* text */
N(Concat_StrStr, 2) const char *x = chars(a[0]), *y = chars(a[1]); int l = strlen(x), m = strlen(y); Val v = text(NULL, l + m); if (v.s) { memcpy(v.s->c, x, l); memcpy(v.s->c + l, y, m); } *r = v; }
N(Conv_IntToString, 1) char s[16]; *r = text(s, sprintf(s, "%d", a[0]->i)); } N(Conv_BoolToString, 1) *r = a[0]->i ? text("true", 4) : text("false", 5); } N(Conv_NameToString, 1) *r = text(chars(a[0]), strlen(chars(a[0]))); } N(Conv_StringToText, 1) *r = copy(a[0]); }
N(Conv_FloatToString, 1) char s[64]; int l = snprintf(s, sizeof s, "%.6f", (double)F(0)); while (l > 1 && s[l - 1] == '0' && s[l - 2] != '.') l--; *r = text(s, l); }
N(PrintString, 2) if (pr.output) pr.output(me, chars(a[1])); } N(PlaySound2D, 2) if (pr.sound) pr.sound(chars(a[1])); }
/* chance: the same row of numbers as in vm/natives.py */
static uint32_t dice; static float chance(void) { dice = (dice * 1103515245u + 12345u) & 0x7fffffff; return (dice >> 8) / 8388608.f; }
N(RandomFloat, 0) FLT(chance()) } N(RandomIntegerInRange, 2) INT(a[0]->i + (int)(chance() * (a[1]->i - a[0]->i + 1))) } N(RandomFloatInRange, 2) FLT(F(0) + chance() * (F(1) - F(0))) } N(RandomBool, 0) BOOL(chance() < .5f) }
/* arrays */
#define A(name, least) N(name, least) Arr *l = arr(a[0]); if (!l) { pr.warnings++; return; }
static int index_of(Arr *l, const Val *v) { for (int i = 0; i < l->n; i++) if (same(&l->v[i], v)) return i; return -1; }
A(Array_Length, 1) INT(l->n) } A(Array_LastIndex, 1) INT(l->n - 1) } A(Array_IsValidIndex, 2) BOOL(a[1]->i >= 0 && a[1]->i < l->n) } A(Array_Find, 2) INT(index_of(l, a[1])) } A(Array_Contains, 2) BOOL(index_of(l, a[1]) >= 0) }
A(Array_Add, 2) Val c = copy(a[1]), *v = room(l); if (v) *v = c; INT(l->n - 1) } A(Array_AddUnique, 2) if (index_of(l, a[1]) >= 0) { INT(-1) return; } Val c = copy(a[1]), *v = room(l); if (v) *v = c; INT(l->n - 1) }
A(Array_Get, 3) int i = a[1]->i; Val z = zero(0); if (i >= 0 && i < l->n) assign(a[2], &l->v[i]); else { pr.warnings++; assign(a[2], &z); } }
A(Array_Set, 3) int i = a[1]->i; if (n > 3 && a[3]->i && i < 4096) while (l->n <= i) { Val *v = room(l); if (!v) return; *v = zero(a[2]->t); } if (i >= 0 && i < l->n) assign(&l->v[i], a[2]); }
static void out(Arr *l, int i) { if (i < 0 || i >= l->n) return; drop(&l->v[i]); memmove(&l->v[i], &l->v[i + 1], (--l->n - i) * sizeof(Val)); }
A(Array_Remove, 2) out(l, a[1]->i); } A(Array_RemoveItem, 2) int i, k = 0; Val c = copy(a[1]); while ((i = index_of(l, &c)) >= 0) { out(l, i); k = 1; } drop(&c); BOOL(k) } A(Array_Clear, 1) while (l->n) drop(&l->v[--l->n]); }
/* actors */
N(K2_GetActorLocation, 0) if (me) VEC(me->pos[0], me->pos[1], me->pos[2]) } N(K2_GetActorRotation, 0) if (me) { VEC(me->rot[0], me->rot[1], me->rot[2]) r->t = T_ROT; } }
N(K2_SetActorLocation, 2) if (!me) return; const float *v = a[0]->v; if (a[1]->i) { move(me, v[0] - me->pos[0], v[1] - me->pos[1]); me->pos[2] = v[2]; } else memcpy(me->pos, v, 12); BOOL(1) } N(K2_SetActorRotation, 1) if (me) memcpy(me->rot, a[0]->v, 12); BOOL(1) }
N(GetActorForwardVector, 0) if (me) VEC(cosf(me->rot[1] * PI / 180), sinf(me->rot[1] * PI / 180), 0) } N(GetDistanceTo, 1) FLT(me && a[0]->t == T_OBJ && a[0]->o ? away(me, a[0]->o) : 0) } N(AddMovementInput, 1) float k = n > 1 ? F(1) : 1; if (me) { me->push[0] += a[0]->v[0] * k; me->push[1] += a[0]->v[1] * k; } }
N(GetWorldDeltaSeconds, 0) FLT(pr.dt) } N(GetGameTimeInSeconds, 0) FLT((float)pr.time) } N(GetPlayerPawn, 2) r->t = T_OBJ; r->o = a[1]->i == 0 && pr.player >= 0 ? pr.actor[pr.player] : NULL; }
N(GetAllActorsOfClass, 3) Val v = zero(T_ARR); Arr *l = arr(&v); for (int i = 0; l && a[1]->t == T_CLASS && i < pr.nactor; i++) if (!pr.actor[i]->gone && is_a(pr.actor[i], pr.cls[a[1]->i].name)) { Val *o = room(l); if (o) { o->t = T_OBJ; o->o = pr.actor[i]; } } drop(a[2]); *a[2] = v; }
N(K2_DestroyActor, 0) if (me && !me->gone) { event(me, n_gone, NULL, 0, NULL); me->gone = 1; for (int i = nwait; i--;) if (waits[i].o == me) waits[i] = waits[--nwait]; } }
N(Delay, 3) if (a[2]->t != T_LATENT) return; Val *l = a[2]; for (int i = 0; i < nwait; i++) if (waits[i].uuid == l->l.uuid && waits[i].o == l->l.o) return; if (l->l.o) later(F(1), l->l.o, l->h, l->l.link, l->l.uuid ? l->l.uuid : -1, 0); }
static void timer(Obj *o, int name, float s, int loop) { for (int i = nwait; i--;) if (waits[i].o == o && waits[i].name == name && !waits[i].uuid) waits[i] = waits[--nwait]; if (s > 0 && o) later(s, o, name, 0, 0, loop ? s : 0); }
N(K2_SetTimer, 4) timer(a[0]->o, a[1]->i, F(2), a[3]->i); INT(a[1]->i + 1) } N(K2_SetTimerDelegate, 3) timer(a[0]->o, a[0]->h, F(1), a[2]->i); INT(a[0]->h + 1) } static int waiting(Obj *o, int handle) { for (int i = 0; i < nwait; i++) if (waits[i].o == o && waits[i].name == handle - 1 && !waits[i].uuid) return i; return -1; }      /* a handle: the name of the function and 1 */
N(K2_ClearTimerHandle, 2) if (a[1]->t == T_INT && a[1]->i > 0) { timer(a[0]->o, a[1]->i - 1, 0, 0); a[1]->i = 0; } } N(K2_GetTimerRemainingTimeHandle, 2) int k = waiting(a[0]->o, a[1]->i); FLT(k < 0 ? -1 : waits[k].when - pr.time) } N(K2_IsTimerActiveHandle, 2) BOOL(waiting(a[0]->o, a[1]->i) >= 0) }
N(K2_GetTimerElapsedTimeHandle, 2) int k = waiting(a[0]->o, a[1]->i); FLT(k < 0 ? -1 : waits[k].every > 0 ? waits[k].every - (waits[k].when - pr.time) : 0) }
N(RetriggerableDelay, 3) if (a[2]->t != T_LATENT) return; Val *l = a[2]; int id = l->l.uuid ? l->l.uuid : -1; for (int i = nwait; i--;) if (waits[i].uuid == id && waits[i].o == l->l.o) waits[i] = waits[--nwait]; if (l->l.o) later(F(1), l->l.o, l->h, l->l.link, id, 0); }
A(Array_Insert, 3) int k = a[2]->i, m = l->n; if (k < 0 || k > m) return; Val *z = room(l); if (z) { memmove(&l->v[k + 1], &l->v[k], (m - k) * sizeof(Val)); l->v[k] = copy(a[1]); } }
N(K2_ClearTimer, 2) timer(a[0]->o, a[1]->i, 0, 0); }
#define E(x) { #x, n_##x }
static const struct { const char *name; Native f; } known[] = { E(Add_IntInt), E(Subtract_IntInt), E(Multiply_IntInt), E(Divide_IntInt), E(Percent_IntInt), E(Min), E(Max), E(Less_IntInt), E(Greater_IntInt), E(LessEqual_IntInt), E(GreaterEqual_IntInt), E(EqualEqual_IntInt), E(NotEqual_IntInt),
    E(BooleanAND), E(BooleanOR), E(BooleanXOR), E(EqualEqual_NameName), E(NotEqual_NameName), E(Add_FloatFloat), E(Subtract_FloatFloat), E(Multiply_FloatFloat), E(Divide_FloatFloat), E(FMin), E(FMax), E(Atan2), E(Less_FloatFloat), E(Greater_FloatFloat), E(LessEqual_FloatFloat),
    E(GreaterEqual_FloatFloat), E(EqualEqual_FloatFloat), E(NotEqual_FloatFloat), E(Abs), E(Sin), E(Cos), E(Sqrt), E(Conv_IntToFloat), E(Conv_BoolToFloat), E(FFloor), E(FCeil), E(FTrunc), E(Round), E(Not_PreBool), E(Conv_BoolToInt), E(Conv_IntToBool), E(Conv_ByteToInt), E(Clamp), E(FClamp), E(Lerp),
    E(SelectFloat), E(SelectInt), E(MapRangeUnclamped), E(MapRangeClamped), E(EqualEqual_ObjectObject), E(NotEqual_ObjectObject), E(EqualEqual_StrStr), E(NotEqual_StrStr), E(IsValid), E(Add_VectorVector), E(Subtract_VectorVector), E(Multiply_VectorVector), E(Multiply_VectorFloat), E(VSize),
    E(Dot_VectorVector), E(Normal), E(MakeVector), E(BreakVector), E(GetForwardVector), E(FindLookAtRotation), E(Concat_StrStr), E(Conv_IntToString), E(Conv_BoolToString), E(Conv_NameToString), E(Conv_StringToText), E(Conv_FloatToString), E(PrintString), E(PlaySound2D), E(RandomFloat), E(RandomIntegerInRange), E(RandomFloatInRange), E(RandomBool), E(Array_Length), E(Array_LastIndex),
    E(Array_IsValidIndex), E(Array_Find), E(Array_Contains), E(Array_Add), E(Array_AddUnique), E(Array_Get), E(Array_Set), E(Array_Remove), E(Array_RemoveItem), E(Array_Clear), E(K2_GetActorLocation), E(K2_GetActorRotation), E(K2_SetActorLocation), E(K2_SetActorRotation), E(GetActorForwardVector),
    E(GetDistanceTo), E(AddMovementInput), E(GetWorldDeltaSeconds), E(GetGameTimeInSeconds), E(GetPlayerPawn), E(GetAllActorsOfClass), E(K2_DestroyActor), E(Delay), E(K2_SetTimer), E(K2_SetTimerDelegate), E(K2_ClearTimer), E(K2_ClearTimerHandle), E(K2_GetTimerRemainingTimeHandle), E(K2_GetTimerElapsedTimeHandle), E(K2_IsTimerActiveHandle), E(RetriggerableDelay), E(Array_Insert) };

/* ----------------------------------------------------------------- file */
static const uint8_t *at, *end_;
static uint32_t rd(int n) { if (end_ - at < n) { fail("the file ends too early"); return 0; } uint32_t v = 0; for (int i = 0; i < n; i++) v |= (uint32_t)at[i] << 8 * i; at += n; return v; }
static float rf(void) { uint32_t v = rd(4); float f; memcpy(&f, &v, 4); return f; }
static const uint8_t *skip(uint32_t n) { const uint8_t *p = at; if ((uint32_t)(end_ - at) < n) { fail("the file ends too early"); return at; } at += n; return p; }
static Str *letters(void) { int n = rd(2); const uint8_t *p = skip(n); if (pr.err[0]) n = 0; Str *s = get(sizeof(Str) + n + 1); if (s) { s->ref = 1; s->n = n; memcpy(s->c, p, n); } return s; }
static Val value(void) {
    Val v = zero(rd(1));
    switch (v.t) {
    case T_OBJ: { int i = (int)rd(4); v.o = i >= 0x4000 ? i - 0x4000 < nasset ? assets[i - 0x4000] : NULL : i < 0 ? NULL : level ? i < nlevel ? level[i] : NULL : i < pr.nactor ? pr.actor[i] : NULL; break; }
    case T_STRUCT: { v.h = rd(2); int n = rd(2); if (v.h >= nshape) { fail("damaged file"); break; } while (n-- > 0 && !pr.err[0]) { Val x = value(); Arr *a = arr(&v); Val *to = a ? room(a) : NULL; if (to) *to = x; } break; }
    case T_FLOAT: v.f = rf(); break;
    case T_STR: { uint32_t i = rd(4); if (i < (uint32_t)nstr) { v.s = strs[i]; v.s->ref++; } break; }
    case T_BOOL: case T_INT: case T_NAME: case T_CLASS: v.i = (int)rd(4); break;
    case T_VEC: case T_ROT: for (int i = 0; i < 3; i++) v.v[i] = rf(); break;
    case T_ARR: { int n = (int)rd(4); while (n-- > 0 && !pr.err[0]) { Val x = value(); Arr *a = arr(&v); Val *to = a ? room(a) : NULL; if (to) *to = x; } break; }
    }
    return v;
}
int pr_load(const uint8_t *file, uint32_t bytes) {
    void (*o)(Obj *, const char *) = pr.output; int (*g)(float, float) = pr.ground; void (*h)(const char *) = pr.sound; memset(&pr, 0, sizeof pr); pr.output = o; pr.ground = g; pr.sound = h; dice = 1; pr.player = -1; nwait = sp = deep = made = 0; memset(slots_, 0, sizeof slots_); memset(calls_, 0, sizeof calls_); memset(kinds_, 0, sizeof kinds_); at = file; end_ = file + bytes;
#ifndef PR_GAME
    memset(touching, 0, sizeof touching);
#endif
    if (rd(4) != 0x32425250) { fail("not a PureReality file"); return 0; }
    nname = rd(2); names = get(nname * sizeof *names); for (int i = 0; i < nname && !pr.err[0]; i++) { Str *s = letters(); names[i] = s ? s->c : ""; } none = rd(2);
    nstr = rd(2); strs = get(nstr * sizeof *strs); for (int i = 0; i < nstr && !pr.err[0]; i++) strs[i] = letters();
    nnat = rd(2); natname = get(nnat * sizeof *natname); nat = get(nnat * sizeof *nat); nat_of_name = get(nname * 2); if (pr.err[0]) return 0; memset(nat_of_name, 255, nname * 2);
    for (int i = 0; i < nnat && !pr.err[0]; i++) { Str *s = letters(); if (!s) return 0; natname[i] = s->c;
#ifdef PR_GAME
        nat[i] = game_native(s->c); if (!nat[i])
#endif
        for (unsigned k = 0; k < sizeof known / sizeof *known; k++) if (!strcmp(known[k].name, s->c)) nat[i] = known[k].f;
        int id = name_id(s->c); if (id >= 0) nat_of_name[id] = i;
    }
    nshape = rd(2); shapes = get(nshape * sizeof *shapes); level = NULL; nlevel = nasset = 0; if (pr.err[0]) return 0;
    const uint8_t *here = at;
    for (int pass = 0; pass < 2; pass++) {               /* structures may point to objects, which stand behind them */
        at = here;
        for (int i = 0; i < nshape; i++) { struct Shape *s = &shapes[i]; s->name = rd(2); s->n = rd(2); if (!pass) { s->field = get(2 * s->n); s->start = get(s->n * sizeof(Val)); } if (pr.err[0]) return 0; for (int k = 0; k < s->n; k++) { s->field[k] = rd(2); drop(&s->start[k]); s->start[k] = value(); } }
        int n = rd(2); if (pass) at += 4 * n; else assets = get(n * sizeof *assets);
        for (int i = 0; !pass && i < n && !pr.err[0]; i++) { int a = rd(2), c = rd(2); if (!(assets[i] = get(sizeof(Obj)))) return 0; if (a >= nstr) { fail("damaged file"); return 0; } assets[i]->name = strs[a]->c; assets[i]->cls = c; }
        nasset = n;
    }
    nfunc = rd(2); funcs = get(nfunc * sizeof *funcs);
    for (int i = 0; i < nfunc && !pr.err[0]; i++) { Func *f = &funcs[i]; f->name = rd(2); f->persistent = rd(1); f->nparam = rd(1); f->result = (int16_t)rd(2); f->nvar = rd(2); f->vars = skip(2 * f->nvar); f->njump = rd(2); f->jumps = skip(8 * f->njump); f->size = rd(4); f->code = skip(f->size); }
    pr.ncls = rd(2); pr.cls = get(pr.ncls * sizeof *pr.cls);
    for (int i = 0; i < pr.ncls && !pr.err[0]; i++) {
        Cls *c = &pr.cls[i]; c->name = rd(2); c->nis = rd(1); c->is = get(2 * c->nis); for (int k = 0; k < c->nis; k++) c->is[k] = rd(2);
        c->nvar = rd(2); c->vname = get(2 * c->nvar); c->vsorted = get(2 * c->nvar); c->start = get(c->nvar * sizeof(Val)); if (pr.err[0]) return 0;
        for (int k = 0; k < c->nvar; k++) { int id = rd(2), j = k; c->start[k] = value(); while (j && c->vname[j - 1] > id) { c->vname[j] = c->vname[j - 1]; c->vsorted[j] = c->vsorted[j - 1]; j--; } c->vname[j] = id; c->vsorted[j] = k; }
        c->nfunc = rd(2); c->fname = get(2 * c->nfunc); c->func = get(2 * c->nfunc); if (pr.err[0]) return 0;
        for (int k = 0; k < c->nfunc; k++) { c->fname[k] = rd(2); c->func[k] = rd(2); }
    }
    for (int i = 0; i < nasset && !pr.err[0]; i++) { const Cls *c = &pr.cls[assets[i]->cls < pr.ncls ? assets[i]->cls : 0]; if (!(assets[i]->var = get(c->nvar * sizeof(Val)))) return 0; for (int k = 0; k < c->nvar; k++) assets[i]->var[k] = copy(&c->start[k]); }
    int n = rd(2); const uint8_t *first = at;
    for (int pass = 0; pass < 2; pass++) {                 /* first all actors, then their values, which may be other actors */
        at = first;
        for (int i = 0; i < n && !pr.err[0]; i++) {
            int s = rd(2), c = rd(2); if (s >= nstr || c >= pr.ncls) { fail("damaged file"); return 0; }
            Obj *x = pass ? pr.actor[i] : pr_new(c); if (!x) return 0;
            x->name = strs[s]->c; for (int k = 0; k < 3; k++) x->pos[k] = rf();
            x->rot[1] = rf(); x->radius = rf(); x->speed = rf(); int m = rd(2); if (m != pr.cls[c].nvar) { fail("damaged file"); return 0; }
            while (m-- > 0) { Val v = value(); int k = pr.cls[c].nvar - 1 - m; if (pass) { drop(&x->var[k]); x->var[k] = v; } else drop(&v); }
        }
    }
    pr.player = (int16_t)rd(2); if (pr.player >= pr.nactor) pr.player = -1;
    pr.nwall = rd(2); pr.wall = get(pr.nwall * sizeof(Wall)); for (int i = 0; i < pr.nwall && !pr.err[0]; i++) { pr.wall[i].x0 = rf(); pr.wall[i].y0 = rf(); pr.wall[i].x1 = rf(); pr.wall[i].y1 = rf(); }
    pr.nhouse = rd(2); pr.house = get(pr.nhouse * sizeof(House));
    for (int i = 0; i < pr.nhouse && !pr.err[0]; i++) { House *h = &pr.house[i]; h->x0 = rf(); h->y0 = rf(); h->x1 = rf(); h->y1 = rf(); h->wall = rd(4); h->roof = rd(4); int s = rd(2); h->name = s < nstr ? strs[s]->c : ""; }
    n_tick = name_id("ReceiveTick"); n_begin = name_id("ReceiveBeginPlay"); n_build = name_id("UserConstructionScript"); n_over = name_id("ReceiveActorBeginOverlap"); n_off = name_id("ReceiveActorEndOverlap"); n_gone = name_id("ReceiveDestroyed");
    return !pr.err[0];
}
