/* Runs the Blueprints of a whole level: actors with their parts, how they move and collide, figures, cameras, buttons.
   One unit with the interpreter, which it gives more functions of the engine. (c) 2026 Pascal Papara, GPL v3 */
#define PR_GAME
#define NWAIT 512
#include "game.h"
#include "pr.c"
#include "live.h"
enum { K_ASSET, K_ACTOR, K_PART, K_LINE, K_ANIM, K_WIDGET, K_CLIP, K_LEAF, K_THOUGHT };
enum { S_NONE, S_BOX, S_BALL, S_PILL, S_SOLID };
typedef struct Piece Piece; typedef struct Actor Actor; typedef struct Line Line; typedef struct Anim Anim;
typedef struct { float t; Piece *part; float at[3], n[3]; int hit, bone; } Hit;       /* bone: its name when a figure was hit, or 0 */
typedef struct Rag Rag;
typedef struct { uint16_t nv, nt, nfar; const uint8_t *v, *t; float low[3], high[3]; float (*box)[6]; int nbox; } Solid;     /* box: around each 8 triangles, then around each 64 */
struct Piece {
    Obj *o; Actor *a; Piece *up, *kid, *next; int16_t bone, model, figure, anim; uint8_t limp, scene, shape, on, type, sim, stale, moved, dark, calm, tells; uint32_t block, notice;
    float dims[3], at[3], turn[3], size[3], w[3][4], mid[3], was[3], r, late, vel[3], spin[3]; const float *socket; Anim *play; int person; Piece **with; uint16_t nwith, roomwith; Obj *board; float (*back)[4]; uint8_t backed;       /* back: from the world into it */
    Rag *rag; uint8_t queued, lot, bare; int16_t first; float heart[3], reach;         /* with: what it touches now */
};
struct Line { Obj *o; Actor *a; const uint8_t *data; float at, rate, length; uint8_t on, back, loop; uint16_t name; };
struct Anim { Obj *o; Piece *p; int state, last; float time, before, fade, fading; const uint8_t *data, *told; float lasttime; const struct Montage *mont; float mtime, mrate, mblend; uint8_t mout, said, told_; Obj *proxy; };     /* proxy: who wants to hear how a montage goes on */
struct Actor {
    Obj *o; Piece *root, **part; int nparts; Line **line; int nlines; Piece *walk; float vel[3], push[3], air, gaze[3]; uint8_t mode, jump, jumps, listens, deaf, spawned, launched, ready; float launch[3]; Piece *floor; float dies, mid[3], r; uint8_t wide, rest, dark; float owed, glide[2]; uint8_t flies, listed, alive; Actor *beside, **link, *more;       /* owed: time it has not lived yet, because it is far away */
};
Game game;
static Scene *scene; static Solid *solids; static int nsolids; static const uint8_t **kinds, **singles; static struct { const uint8_t *lines, *keys, *axes, *ears, *anim, *pane, *spares; } *ways; static int nsingles; static struct { uint8_t what; int16_t i; } *things;
static struct { int n; const float *m; const int16_t *h; float back[3][4], low[2], high[2]; int off; } *lands; static int nlands;
typedef struct { uint32_t type, block, notice; } Matter; static Matter *matters; static const uint8_t *tris; static int ntris;
static struct { float x, y, cell; int nx, ny; uint32_t *from; uint16_t *what; } grid;
static Piece **parts_; static int nparts, roomparts; static Piece *people[PEOPLE_MOST]; static int npeople_;
static uint8_t channels[2][24];       /* channels for rays and those of things, as the functions of the engine count them */
static Obj *player, *boss, *hud, *world_, *script_; static float gaze[3]; static uint32_t before; static int modes[4]; static float start_[4], kill_; static Obj *view; static float mixing, mixtime, slow = 1; static float eye0[3], turn0[3], fov0;
static Placed *spare; static int nspare, here_;     /* here_: so many things the file has */
#define LIVED (effort + (int)(pr.all + pr.steps) * 3 / 2)
static uint32_t frame_; static int effort;     /* effort: what rays cost so far, about in millionths of a second on the console */
static void startanim(Piece *p);
#define ID(s) ({ static int i_ = -2; if (i_ == -2) i_ = name_id(s); i_; })
#define ACTOR(x) ((x) && (x)->kind == K_ACTOR && !(x)->gone ? (Actor *)(x)->thing : NULL)
#define PART(x) ((x) && (x)->kind == K_PART && !(x)->gone ? (Piece *)(x)->thing : NULL)

/* ------------------------------------------------------------- numbers */
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross3(float *o, const float *a, const float *b) { float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0]; o[0] = x; o[1] = y; o[2] = z; }
#ifdef __DREAMCAST__
#include <dc/fmath.h>
static void both(float a, float *s, float *c) { fsincos(a, s, c); }
#else
static void both(float a, float *s, float *c) { *s = sinf(a * PI / 180); *c = cosf(a * PI / 180); }
#endif
static void turned(const float *r, float (*m)[4], const float *s) {     /* pitch, yaw, roll in degrees, and size, as a matrix */
    float cp, sp, cy, sy, cr, sr; both(r[0], &sp, &cp); both(r[1], &sy, &cy); both(r[2], &sr, &cr);
    m[0][0] = cp * cy * s[0]; m[1][0] = cp * sy * s[0]; m[2][0] = sp * s[0]; m[0][1] = (sr * sp * cy - cr * sy) * s[1]; m[1][1] = (sr * sp * sy + cr * cy) * s[1]; m[2][1] = -sr * cp * s[1];
    m[0][2] = -(cr * sp * cy + sr * sy) * s[2]; m[1][2] = (cy * sr - cr * sp * sy) * s[2]; m[2][2] = cr * cp * s[2];
}
static void times(float (*o)[4], const float (*a)[4], const float (*b)[4]) { for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) o[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + (j == 3 ? a[i][3] : 0); }
static void through(float *o, const float (*m)[4], const float *v) { float x = v[0], y = v[1], z = v[2]; for (int i = 0; i < 3; i++) o[i] = m[i][0] * x + m[i][1] * y + m[i][2] * z + m[i][3]; }
static void apart(const float (*m)[4], float *at, float *turn, float *size) {      /* the other way round */
    float c[3][3], l[3]; for (int j = 0; j < 3; j++) { for (int i = 0; i < 3; i++) c[j][i] = m[i][j]; l[j] = sqrtf(dot3(c[j], c[j])); if (l[j] > 1e-8f) for (int i = 0; i < 3; i++) c[j][i] /= l[j]; }
    float x[3]; cross3(x, c[0], c[1]); if (dot3(x, c[2]) < 0) { l[0] = -l[0]; for (int i = 0; i < 3; i++) c[0][i] = -c[0][i]; }
    if (at) for (int i = 0; i < 3; i++) at[i] = m[i][3];
    if (size) memcpy(size, l, 12);
    if (turn) { float f = sqrtf(c[0][0] * c[0][0] + c[0][1] * c[0][1]), y = f > 1e-6f ? atan2f(c[0][1], c[0][0]) : 0, s[3] = { f > 1e-6f ? -c[0][1] / f : 0, f > 1e-6f ? c[0][0] / f : 1, 0 }; turn[0] = atan2f(c[0][2], sqrtf(c[0][0] * c[0][0] + c[0][1] * c[0][1])) * 180 / PI; turn[1] = y * 180 / PI; turn[2] = atan2f(dot3(c[2], s), dot3(c[1], s)) * 180 / PI; }
}
static void inverse(float (*o)[4], const float (*m)[4]) {
    float a[3] = { m[0][0], m[1][0], m[2][0] }, b[3] = { m[0][1], m[1][1], m[2][1] }, c[3] = { m[0][2], m[1][2], m[2][2] }; cross3(o[0], b, c); cross3(o[1], c, a); cross3(o[2], a, b); float d = dot3(a, o[0]); d = fabsf(d) > 1e-12f ? 1 / d : 0;
    for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) o[i][j] *= d; o[i][3] = -(o[i][0] * m[0][3] + o[i][1] * m[1][3] + o[i][2] * m[2][3]); }
}
static float level_(float a) { a = fmodf(a, 360); return a > 180 ? a - 360 : a < -180 ? a + 360 : a; }
static float toward(float a, float b, float most) { float d = level_(b - a); return a + (d > most ? most : d < -most ? -most : d); }

/* -------------------------------------------------------------- values */
static Val num(float f) { Val v = zero(T_FLOAT); v.f = f; return v; }
static Val whole(int i) { Val v = zero(T_INT); v.i = i; return v; }
static Val yes(int i) { Val v = zero(T_BOOL); v.i = i; return v; }
static Val obj(Obj *o) { Val v = zero(T_OBJ); v.o = o; return v; }
static Val vec(const float *f) { Val v = zero(T_VEC); memcpy(v.v, f, 12); return v; }
static Val rot(const float *f) { Val v = zero(T_ROT); memcpy(v.v, f, 12); return v; }
static Val make(int name) { for (int i = 0; i < nshape; i++) if (shapes[i].name == name) return zero(32 + i); return zero(T_OTHER); }
static void put(Val *s, int name, Val v) { Val *p = part(s, name); if (p) assign(p, &v); drop(&v); }
static float field(Val *s, int name, float d) { Val *p = part(s, name); return p ? p->t == T_INT ? (float)p->i : p->f : d; }
static Val *var(Obj *o, int name) { int i = o && name >= 0 && o->var ? slot_of(o, name) : -1; return i < 0 ? NULL : &o->var[i]; }
static float getf(Obj *o, int name, float d) { Val *v = var(o, name); return v && v->t == T_FLOAT ? v->f : v && v->t == T_INT ? (float)v->i : d; }
static int geti(Obj *o, int name, int d) { Val *v = var(o, name); return v && (v->t == T_INT || v->t == T_BOOL) ? v->i : d; }
static Obj *geto(Obj *o, int name) { Val *v = var(o, name); return v && v->t == T_OBJ && v->o && !v->o->gone ? v->o : NULL; }
static void set(Obj *o, int name, Val v) { Val *p = var(o, name); if (p) assign(p, &v); drop(&v); }
static void happen(Obj *o, int name, Val *a, int n) { event(o, name, a, n, NULL); if (pr.err[0]) { printf("PR in %s.%s: %s\n", o->name, pr_name(name), pr.err); pr.err[0] = 0; pr.warnings++; } }
static void tell(Obj *o, int name, Val *args, int n) {      /* everybody on this list */
    Val *v = var(o, name); if (!v || v->t != T_ARR || !v->a || !v->a->n) return;
    Val l = copy(v); for (int i = 0; i < l.a->n; i++) { Val *d = &l.a->v[i]; if (d->t == T_DELEGATE && d->o && !d->o->gone) happen(d->o, d->h, args, n); } drop(&l);
}
static uint16_t g2(const uint8_t **p) { uint16_t v = (*p)[0] | (*p)[1] << 8; *p += 2; return v; }
static uint32_t g4(const uint8_t **p) { uint32_t v = u32_(*p); *p += 4; return v; }
static float gf(const uint8_t **p) { uint32_t v = g4(p); float f; memcpy(&f, &v, 4); return f; }

/* -------------------------------------------------- where the parts are */
static int animmix(Piece *p, Mix *x); static const float (*ragalong(const Rag *g))[3];
static void arm(Piece *p, float (*m)[4]);
static void where(Piece *p);
static void holder(Piece *p, float (*b)[4]) {           /* what it hangs on: a part, or a bone of it */
    Piece *u = p->up; where(u); memcpy(b, u->w, 48);
    if (u->figure >= 0 && p->bone >= 0) { Mix x[4]; int n = animmix(u, x); float q[3][4]; if (u->rag) figure_held(&scene->figure[u->figure], x, n, p->bone, (const float (*)[4])u->w, ragalong(u->rag), b); else { figure_bone(&scene->figure[u->figure], x, n, p->bone, q); times(b, (const float (*)[4])u->w, (const float (*)[4])q); } if (p->socket) { float s[3][4], o[3][4]; turned(p->socket + 3, s, p->socket + 6); for (int i = 0; i < 3; i++) s[i][3] = p->socket[i]; times(o, (const float (*)[4])b, (const float (*)[4])s); memcpy(b, o, 48); } }
    else if (is_a(u->o, ID("SpringArmComponent"))) arm(u, b);
}
static void where(Piece *p) {
    if (!p->stale) return;
    float m[3][4]; turned(p->turn, m, p->size); for (int i = 0; i < 3; i++) m[i][3] = p->at[i];
    p->stale = 0; p->backed = 0; Piece *u = p->up;
    if (u) {
        float b[3][4]; holder(p, b);
        times(p->w, (const float (*)[4])b, (const float (*)[4])m);
    } else memcpy(p->w, m, sizeof m);
    /* a ball around it */
    float l[3]; for (int j = 0; j < 3; j++) l[j] = sqrtf(p->w[0][j] * p->w[0][j] + p->w[1][j] * p->w[1][j] + p->w[2][j] * p->w[2][j]);
    float big = fmaxf(l[0], fmaxf(l[1], l[2])), c[3] = { 0, 0, 0 }; p->r = 0;
    if (p->shape == S_BOX) p->r = sqrtf(p->dims[0] * p->dims[0] * l[0] * l[0] + p->dims[1] * p->dims[1] * l[1] * l[1] + p->dims[2] * p->dims[2] * l[2] * l[2]);
    else if (p->shape == S_BALL) p->r = p->dims[0] * fminf(l[0], fminf(l[1], l[2]));
    else if (p->shape == S_PILL) p->r = p->dims[1] * l[2];
    else if (p->shape == S_SOLID) { const Solid *s = &solids[(int)p->dims[0]]; float d = 0; for (int i = 0; i < 3; i++) { c[i] = (s->low[i] + s->high[i]) / 2; float e = s->high[i] - c[i]; d += e * e; } p->r = sqrtf(d) * big; }
    through(p->mid, (const float (*)[4])p->w, c);
}
static const float (*back_(Piece *p))[4] {
    static float spare_[3][4]; if (!p->back && !(p->back = malloc(sizeof spare_))) { inverse(spare_, (const float (*)[4])p->w); return (const float (*)[4])spare_; }
    if (!p->backed) { inverse(p->back, (const float (*)[4])p->w); p->backed = 1; } return (const float (*)[4])p->back;
}
static void hang(Piece *p, Piece *up) {                    /* on another part, or on nothing */
    if (p->up) { Piece **q = &p->up->kid; while (*q && *q != p) q = &(*q)->next; if (*q) *q = p->next; } p->up = up; p->next = NULL; if (up) { p->next = up->kid; up->kid = p; }
}
static Piece **moved_; static int nmoved, roommoved;
static void queue(Piece *p) { p->moved = 1; if (p->queued) return; if (nmoved == roommoved) { Piece **q = realloc(moved_, (roommoved = roommoved * 2 + 256) * sizeof *q); if (!q) { roommoved = nmoved; return; } moved_ = q; } p->queued = 1; moved_[nmoved++] = p; }
static Actor *wides;                                    /* those whose ball is no longer right */
static void touch(Piece *p) { if (!p->scene) return; p->stale = 1; queue(p); p->calm = 0; if (!p->a->wide) { p->a->wide = 1; if (!p->a->listed) { p->a->listed = 1; p->a->more = wides; wides = p->a; } } p->a->rest = 0; for (Piece *q = p->kid; q; q = q->next) touch(q); }
/* a ball around everything hard of an actor. 0: there is nothing */
static int around(Actor *a) {
    if (!a->wide) return a->r > 0; a->wide = 0; float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }; int n = 0;
    for (int i = 0; i < a->nparts; i++) { Piece *p = a->part[i]; if (!p->shape || p->o->gone) continue; where(p); n++; for (int k = 0; k < 3; k++) { lo[k] = fminf(lo[k], p->mid[k] - p->r); hi[k] = fmaxf(hi[k], p->mid[k] + p->r); } }
    a->r = 0; if (n) { float d = 0; for (int k = 0; k < 3; k++) { a->mid[k] = (lo[k] + hi[k]) / 2; d += (hi[k] - lo[k]) * (hi[k] - lo[k]); } a->r = sqrtf(d) / 2 + .01f; } return n;
}
/* who is where: a net over the world that repeats itself, and those too big for it */
static int fixed_;                                      /* only what stays where it is counts now */
static int moves_(const Actor *a) { return a->walk || a->nlines || (a->root && a->root->sim); }
enum { NET = 64, MESH = 800 }; static Actor *net[NET * NET], *huge;
static int knot(float x) { return (int)floorf(x * (1.f / MESH)); }
static void settle(void) {
    while (wides) {
        Actor *a = wides; wides = a->more; a->listed = 0; if (a->link) { *a->link = a->beside; if (a->beside) a->beside->link = a->link; a->link = NULL; a->beside = NULL; }
        if (a->o->gone || !around(a)) continue; Actor **q = a->r > MESH / 2 ? &huge : &net[(knot(a->mid[1]) & (NET - 1)) * NET + (knot(a->mid[0]) & (NET - 1))]; a->beside = *q; if (*q) (*q)->link = &a->beside; a->link = q; *q = a;
    }
}
/* all whose ball may reach into the box from lo to hi, at most pr.nactor. way: only near the straight line from there */
static int whoin(const float *lo, const float *hi, const Actor *not, const float *from, const float *way, Actor **to) {
    settle(); int n = 0, i0 = knot(lo[0] - MESH / 2), i1 = knot(hi[0] + MESH / 2), j0 = knot(lo[1] - MESH / 2), j1 = knot(hi[1] + MESH / 2);
#define TAKE(a) if (a != not && !a->o->gone && a->mid[0] - a->r <= hi[0] && a->mid[0] + a->r >= lo[0] && a->mid[1] - a->r <= hi[1] && a->mid[1] + a->r >= lo[1] && a->mid[2] - a->r <= hi[2] && a->mid[2] + a->r >= lo[2] && n < pr.nactor && !(fixed_ && moves_(a))) to[n++] = a;
    if (i1 - i0 >= NET || j1 - j0 >= NET) { for (int i = 0; i < pr.nactor; i++) { Actor *a = ACTOR(pr.actor[i]); if (a && a->link) TAKE(a) } return n; }
    for (Actor *a = huge; a; a = a->beside) TAKE(a)
    float l = way ? sqrtf(way[0] * way[0] + way[1] * way[1]) * MESH * 1.25f : 0;
    for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) {
        Actor *a = net[(j & (NET - 1)) * NET + (i & (NET - 1))]; if (!a) continue; if (way && fabsf(((i + .5f) * MESH - from[0]) * way[1] - ((j + .5f) * MESH - from[1]) * way[0]) > l + 1) continue;
        for (; a; a = a->beside) TAKE(a)
    }
    return n;
}
static void tellplace(Piece *p) { set(p->o, ID("RelativeLocation"), vec(p->at)); set(p->o, ID("RelativeRotation"), rot(p->turn)); set(p->o, ID("RelativeScale3D"), vec(p->size)); touch(p); if (p->a && p->a->root == p) { where(p); memcpy(p->a->o->pos, p->at, 12); memcpy(p->a->o->rot, p->turn, 12); } }
static void setworld(Piece *p, const float (*m)[4]) {        /* so that it lies there, whatever it hangs on */
    if (p->up) { float b[3][4], q[3][4], l[3][4]; holder(p, b); inverse(q, (const float (*)[4])b); times(l, (const float (*)[4])q, m); apart((const float (*)[4])l, p->at, p->turn, p->size); } else apart(m, p->at, p->turn, p->size);
    tellplace(p);
}
static void worldpart(Piece *p, const float *at, const float *turn, const float *size) {
    where(p); float a[3], t[3], s[3], m[3][4]; apart((const float (*)[4])p->w, a, t, s); if (at) memcpy(a, at, 12); if (turn) memcpy(t, turn, 12); if (size) memcpy(s, size, 12);
    if (!p->up) { if (at) memcpy(p->at, at, 12); if (turn) memcpy(p->turn, turn, 12); if (size) memcpy(p->size, size, 12); tellplace(p); return; }
    if (at && !turn && !size) { float b[3][4], q[3][4]; holder(p, b); inverse(q, (const float (*)[4])b); through(p->at, (const float (*)[4])q, at); tellplace(p); return; }
    turned(t, m, s); for (int i = 0; i < 3; i++) m[i][3] = a[i]; setworld(p, (const float (*)[4])m);
}
static void place_(Piece *p, float *at) { where(p); for (int i = 0; i < 3; i++) at[i] = p->w[i][3]; }

/* --------------------------------------------------------- what is hard */
static const uint8_t faces[12][3] = { { 0, 1, 3 }, { 0, 3, 2 }, { 4, 6, 7 }, { 4, 7, 5 }, { 0, 4, 5 }, { 0, 5, 1 }, { 2, 3, 7 }, { 2, 7, 6 }, { 0, 2, 6 }, { 0, 6, 4 }, { 1, 5, 7 }, { 1, 7, 3 } };
static int sides(const Piece *p) { return p->shape == S_BOX ? 12 : p->shape == S_SOLID ? solids[(int)p->dims[0]].nt : 0; }
static void plain(const Piece *p, int i, float (*v)[3]) {   /* one side, as the shape itself sees it */
    if (p->shape == S_BOX) for (int k = 0; k < 3; k++) { int c = faces[i][k]; v[k][0] = c & 4 ? p->dims[0] : -p->dims[0]; v[k][1] = c & 2 ? p->dims[1] : -p->dims[1]; v[k][2] = c & 1 ? p->dims[2] : -p->dims[2]; }
    else { const Solid *s = &solids[(int)p->dims[0]]; const uint8_t *t = s->t + 6 * i; for (int k = 0; k < 3; k++) memcpy(v[k], s->v + 12 * (t[2 * k] | t[2 * k + 1] << 8), 12); }
}
/* the next side at or after i that may lie between low and high, or along o + t d for t up to most. -1: none left */
static int inbox(const float *b, const float *low, const float *high) { return b[0] <= high[0] && b[3] >= low[0] && b[1] <= high[1] && b[4] >= low[1] && b[2] <= high[2] && b[5] >= low[2]; }
static int onway(const float *b, const float *o, const float *by, float most) {     /* by: 1 / d */
    float t0 = 0, t1 = most; for (int k = 0; k < 3; k++) { float x = (b[k] - .1f - o[k]) * by[k], y = (b[k + 3] + .1f - o[k]) * by[k]; if (x > y) { float z = x; x = y; y = z; } if (x > t0) t0 = x; if (y < t1) t1 = y; } return t0 <= t1;
}
static int nextside(const Piece *p, int i, const float *low, const float *high, const float *o, const float *by, float most) {
    if (p->shape != S_SOLID) return i < sides(p) ? i : -1; const Solid *s = &solids[(int)p->dims[0]]; if (!s->box) return i < s->nt ? i : -1;
    while (i < s->nt) { if (i & 7) return i; const float *b; if (!(i & 63)) { b = s->box[s->nbox + (i >> 6)]; if (!(o ? onway(b, o, by, most) : inbox(b, low, high))) { i += 64; continue; } } b = s->box[i >> 3]; if (o ? onway(b, o, by, most) : inbox(b, low, high)) return i; i += 8; }
    return -1;
}
static void side(const Piece *p, int i, float (*v)[3]) {
    if (p->shape == S_BOX) for (int k = 0; k < 3; k++) { int c = faces[i][k]; float q[3] = { c & 4 ? p->dims[0] : -p->dims[0], c & 2 ? p->dims[1] : -p->dims[1], c & 1 ? p->dims[2] : -p->dims[2] }; through(v[k], (const float (*)[4])p->w, q); }
    else { const Solid *s = &solids[(int)p->dims[0]]; const uint8_t *t = s->t + 6 * i; for (int k = 0; k < 3; k++) { float q[3]; memcpy(q, s->v + 12 * (t[2 * k] | t[2 * k + 1] << 8), 12); through(v[k], (const float (*)[4])p->w, q); } }
}
static void tri(int i, float (*v)[3]) { memcpy(v, tris + 40 * i, 36); }
static int kind_of_tri(int i) { return u32_(tris + 40 * i + 36); }
static int cut(const float *o, const float *d, float (*v)[3], float *t, float *n) {        /* where the way o + t d meets a triangle, from both sides */
    float a[3], b[3], p[3], s[3], q[3]; for (int i = 0; i < 3; i++) { a[i] = v[1][i] - v[0][i]; b[i] = v[2][i] - v[0][i]; s[i] = o[i] - v[0][i]; } cross3(p, d, b); float e = dot3(a, p); if (fabsf(e) < 1e-9f) return 0;
    e = 1 / e; float u = dot3(s, p) * e; if (u < -1e-4f || u > 1.0001f) return 0; cross3(q, s, a); float w = dot3(d, q) * e; if (w < -1e-4f || u + w > 1.0001f) return 0; float r = dot3(b, q) * e; if (r < 0 || r >= *t) return 0;
    *t = r; cross3(n, a, b); float l = sqrtf(dot3(n, n)); if (dot3(n, d) > 0) l = -l; for (int i = 0; i < 3; i++) n[i] /= l ? l : 1; return 1;
}
static float height(int k, float x, float y, float *n) {      /* of a landscape, or very low */
    if (lands[k].off || x < lands[k].low[0] || y < lands[k].low[1] || x > lands[k].high[0] || y > lands[k].high[1]) return -1e30f;
    const float (*m)[4] = (const float (*)[4])lands[k].back; float u = m[0][0] * x + m[0][1] * y + m[0][3], v = m[1][0] * x + m[1][1] * y + m[1][3]; int w = lands[k].n, i = (int)floorf(u), j = (int)floorf(v); if (i == w - 1 && u - i < 1e-3f) i--; if (j == w - 1 && v - j < 1e-3f) j--; if (i < 0 || j < 0 || i >= w - 1 || j >= w - 1) return -1e30f; u -= i; v -= j;
    const int16_t *h = lands[k].h + j * w + i; float a = h[0], b = h[1], c = h[w], d = h[w + 1], dx = u + v < 1 ? b - a : d - c, dy = u + v < 1 ? c - a : d - b, z = (u + v < 1 ? a + dx * u + dy * v : d - dx * (1 - u) - dy * (1 - v)) / 128; const float *g = lands[k].m;
    if (n) { float q[3] = { -dx / 128 * g[10] / g[0], -dy / 128 * g[10] / g[5], 1 }, l = 1 / sqrtf(dot3(q, q)); for (int i = 0; i < 3; i++) n[i] = q[i] * l; } return z * g[10] + g[11];
}
static int may(const Piece *p, uint32_t type, uint32_t block) { return p->on & 1 && p->block >> type & 1 && block >> p->type & 1; }
static int close_(const float *m, float r, const float *a, const float *d, float l) { float e[3] = { m[0] - a[0], m[1] - a[1], m[2] - a[2] }, k = l > 0 ? dot3(e, d) / l : 0; if (k < -r || k > l + r) return 0; k = k < 0 ? 0 : k > l ? l : k; return dot3(e, e) - (l > 0 ? 2 * k * dot3(e, d) / l : 0) + k * k <= r * r; }
static int16_t (*edge)[6]; static float edges[4];             /* the box around every triangle, coarsely: x, y, z, then the other corner */
static void rough(const float *lo, const float *hi, int16_t *o) { for (int k = 0; k < 6; k++) { float v = ((k < 3 ? lo[k] : hi[k - 3]) - edges[k % 3]) * edges[3]; v = k < 3 ? floorf(v) : ceilf(v); o[k] = v < -32000 ? -32000 : v > 32000 ? 32000 : v; } }
static int beside(int i, const int16_t *q) { const int16_t *e = edge[i]; return e[2] > q[5] || e[5] < q[2] || e[0] > q[3] || e[3] < q[0] || e[1] > q[4] || e[4] < q[1]; }
static int bonename(int figure, int bone);
/* figures are hit at their bones: each is a stick as thick as a part of the whole figure */
static void rayfigure(Piece *p, const float *a, const float *d, Hit *h) {
    enum { KEPT = 40, MOST = 128 }; static struct { const Piece *p; uint32_t frame; float from[3], mid[3], r, far; float at[MOST][3]; } kept[KEPT]; static int turn_;       /* the last ones asked for, for this moment */
    const Figure *f = &scene->figure[p->figure]; int nb = f->nbones < MOST ? f->nbones : MOST; if (nb < 2) return; where(p); int c = 0; while (c < KEPT && !(kept[c].p == p && kept[c].frame == frame_ && kept[c].from[0] == p->w[0][3] && kept[c].from[1] == p->w[1][3] && kept[c].from[2] == p->w[2][3])) c++;
    if (c == KEPT) {
        effort += 350; c = turn_; turn_ = (turn_ + 1) % KEPT; kept[c].p = p; kept[c].frame = frame_; for (int k = 0; k < 3; k++) kept[c].from[k] = p->w[k][3];
        Mix x[4]; int n = animmix(p, x); figure_bones(f, x, n, MOST, kept[c].at); float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }, far = 0;
        for (int i = 0; i < nb; i++) { float v[3]; memcpy(v, kept[c].at[i], 12); through(kept[c].at[i], (const float (*)[4])p->w, v); for (int k = 0; k < 3; k++) { lo[k] = fminf(lo[k], kept[c].at[i][k]); hi[k] = fmaxf(hi[k], kept[c].at[i][k]); } }
        for (int k = 0; k < 3; k++) { kept[c].mid[k] = (lo[k] + hi[k]) / 2; far += (hi[k] - lo[k]) * (hi[k] - lo[k]); } kept[c].r = .07f * fmaxf(hi[0] - lo[0], fmaxf(hi[1] - lo[1], hi[2] - lo[2])); kept[c].far = sqrtf(far) / 2 + kept[c].r; for (int k = 0; k < 3; k++) p->heart[k] = kept[c].mid[k] - p->w[k][3]; p->reach = kept[c].far * 1.4f + 40;
    }
    float (*at)[3] = kept[c].at, r = kept[c].r, A = dot3(d, d); if (A <= 0 || !close_(kept[c].mid, kept[c].far, a, d, sqrtf(A))) return;
    for (int i = 1; i < nb; i++) {
        int u = f->parent[i]; if (u < 1 || u >= nb) continue; float e[3], s[3]; for (int k = 0; k < 3; k++) { e[k] = at[i][k] - at[u][k]; s[k] = a[k] - at[u][k]; }        /* not from the root: it lies on the ground */
        float E = dot3(e, e), B = dot3(d, e), C = dot3(d, s), F = dot3(e, s), D = A * E - B * B, t = D > 1e-3f ? (B * F - C * E) / D : 0; t = t < 0 ? 0 : t > 1 ? 1 : t; float g = E > 1e-3f ? (B * t + F) / E : 0; g = g < 0 ? 0 : g > 1 ? 1 : g; t = (B * g - C) / A; t = t < 0 ? 0 : t > 1 ? 1 : t;
        float m[3], w[3]; for (int k = 0; k < 3; k++) { m[k] = at[u][k] + e[k] * g; w[k] = a[k] + d[k] * t - m[k]; } float q = dot3(w, w); if (q > r * r) continue;
        t -= sqrtf((r * r - q) / A); if (t < 0) t = 0; if (t >= h->t) continue; h->t = t; h->hit = 1; h->part = p; h->bone = bonename(p->figure, u); for (int k = 0; k < 3; k++) w[k] = a[k] + d[k] * t - m[k]; q = sqrtf(dot3(w, w)); for (int k = 0; k < 3; k++) h->n[k] = q > 1e-3f ? w[k] / q : k == 2;
    }
}
/* the first thing on the way from a to b that stops something of this type. type 32 and more: a trace on channel type - 32 */
static uint32_t mark, *marks;
static void rayto(const float *a, const float *b, int type, uint32_t block, const Actor *not, Hit *h, float most) { effort += 120;     /* most: only up to this part of the way */
    float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, v[3][3], n[3]; h->t = most; h->hit = 0; h->n[0] = h->n[1] = h->n[2] = 0; h->bone = 0; h->part = NULL; type &= 31;
    if (grid.from) {                                    /* from square to square, until something is in the way */
        float lo[3], hi[3]; for (int k = 0; k < 3; k++) { lo[k] = fminf(a[k], b[k]) - .1f; hi[k] = fmaxf(a[k], b[k]) + .1f; } int16_t box[6]; rough(lo, hi, box); mark++;
        float x = (a[0] - grid.x) / grid.cell, y = (a[1] - grid.y) / grid.cell, dx = d[0] / grid.cell, dy = d[1] / grid.cell, t0 = 0, t1 = most;
        for (int k = 0; k < 2; k++) { float o = k ? y : x, e = k ? dy : dx, w = k ? grid.ny : grid.nx; if (fabsf(e) < 1e-6f) { if (o < 0 || o >= w) t1 = -1; continue; } float p = -o / e, q = (w - o) / e; if (p > q) { float z = p; p = q; q = z; } if (p > t0) t0 = p; if (q < t1) t1 = q; }
        if (t0 <= t1) {
            int i = (int)floorf(x + dx * t0), j = (int)floorf(y + dy * t0), si = dx > 0 ? 1 : -1, sj = dy > 0 ? 1 : -1; i = i < 0 ? 0 : i >= grid.nx ? grid.nx - 1 : i; j = j < 0 ? 0 : j >= grid.ny ? grid.ny - 1 : j;
            float ex = fabsf(dx) < 1e-6f ? 1e9f : 1 / fabsf(dx), ey = fabsf(dy) < 1e-6f ? 1e9f : 1 / fabsf(dy), tx = ex > 1e8f ? 1e9f : ((dx > 0 ? i + 1 : i) - x) / dx, ty = ey > 1e8f ? 1e9f : ((dy > 0 ? j + 1 : j) - y) / dy;
            for (;;) {
                for (uint32_t k = grid.from[j * grid.nx + i], e = grid.from[j * grid.nx + i + 1]; k < e; k++) { int c = grid.what[k]; if (beside(c, box) || marks[c] == mark) continue; marks[c] = mark; int m = kind_of_tri(c); if (!(matters[m].block >> type & 1 && block >> matters[m].type & 1)) continue; tri(c, v); if (cut(a, d, v, &h->t, n)) { h->hit = 1; memcpy(h->n, n, 12); } }
                float t = fminf(tx, ty); if (t > t1 || t > h->t) break; if (tx < ty) { i += si; tx += ex; if (i < 0 || i >= grid.nx) break; } else { j += sj; ty += ey; if (j < 0 || j >= grid.ny) break; }
            }
        }
    }
    float flat = sqrtf(d[0] * d[0] + d[1] * d[1]); if (block & 1) for (int k = 0; k < nlands; k++) {
        if (flat < 1) { float z = height(k, a[0], a[1], n); if (z > -1e29f && ((a[2] >= z && b[2] <= z) || (a[2] <= z && b[2] >= z)) && d[2] != 0) { float t = (z - a[2]) / d[2]; if (t < h->t) { h->t = t; h->hit = 1; memcpy(h->n, n, 12); } } continue; }
        int steps = (int)(flat / 60) + 1; float was = 0; for (int i = 0; i <= steps; i++) { float t = (float)i / steps; if (t > h->t) break; float z = height(k, a[0] + d[0] * t, a[1] + d[1] * t, n), e = z > -1e29f ? a[2] + d[2] * t - z : 1; if (i && was > 0 && e <= 0) { h->t = t - e / (e - was) / steps; if (h->t < 0) h->t = 0; h->hit = 1; memcpy(h->n, n, 12); break; } was = e; }
    }
    float l = sqrtf(dot3(d, d)); Piece *last[16]; int nlast = 0; float lo_[3], hi_[3], b_[3]; for (int k = 0; k < 3; k++) { b_[k] = a[k] + d[k] * h->t; lo_[k] = fminf(a[k], b_[k]); hi_[k] = fmaxf(a[k], b_[k]); } Actor *who_[pr.nactor + 1]; int nwho = whoin(lo_, hi_, not, a, d, who_); effort += nwho * 10; for (int w = 0; w < nwho; w++) {
      Actor *q_ = who_[w]; if (!close_(q_->mid, q_->r, a, d, l)) continue;
      for (int i = 0; i < q_->nparts; i++) {
        Piece *p = q_->part[i]; if (p->o->gone || !may(p, type, block)) continue; if (!p->shape) { if (p->figure >= 0 && nlast < 16 && !fixed_) last[nlast++] = p; continue; } int before_ = h->hit; float t_ = h->t;
        where(p); float e[3] = { p->mid[0] - a[0], p->mid[1] - a[1], p->mid[2] - a[2] }, k = l > 0 ? dot3(e, d) / l : 0, off = dot3(e, e); if (k < -p->r || k > l + p->r) continue; float c = k < 0 ? 0 : k > l ? l : k, q = off - 2 * c * k + c * c; if (q > p->r * p->r) continue;
        if (p->shape == S_BALL || p->shape == S_PILL) {      /* a pill counts as a ball at the height in question */
            float r = p->shape == S_BALL ? p->r : p->dims[0] * (p->r / fmaxf(p->dims[1], 1e-3f)), m[3] = { p->mid[0], p->mid[1], p->mid[2] }; if (p->shape == S_PILL) { float z = a[2] + d[2] * (l > 0 ? c / l : 0), h_ = p->r - r; m[2] = z > m[2] + h_ ? m[2] + h_ : z < m[2] - h_ ? m[2] - h_ : z; }
            float s[3] = { a[0] - m[0], a[1] - m[1], a[2] - m[2] }, A = dot3(d, d), B = dot3(s, d), C = dot3(s, s) - r * r, D = B * B - A * C; if (D < 0 || A <= 0) continue; float t = (-B - sqrtf(D)) / A; if (t < 0) t = C < 0 ? 0 : 2; if (t < h->t) { h->t = t; h->hit = 1; h->part = p; for (int j = 0; j < 3; j++) h->n[j] = (a[j] + d[j] * t - m[j]) / r; }
        } else {                                        /* the way as the shape sees it */
            float o[3], e_[3], w_[3]; int best = -1; float by_[3]; const float (*q)[4] = back_(p); through(o, (const float (*)[4])q, a); through(w_, (const float (*)[4])q, b); for (int j = 0; j < 3; j++) { e_[j] = w_[j] - o[j]; by_[j] = fabsf(e_[j]) > 1e-9f ? 1 / e_[j] : 1e9f; }
            if (p->shape == S_BOX) { v[0][0] = -p->dims[0]; v[0][1] = -p->dims[1]; v[0][2] = -p->dims[2]; v[1][0] = p->dims[0]; v[1][1] = p->dims[1]; v[1][2] = p->dims[2]; } else { const Solid *z = &solids[(int)p->dims[0]]; memcpy(v[0], z->low, 12); memcpy(v[1], z->high, 12); } if (!onway(v[0], o, by_, h->t)) continue;
            for (int j = -1; (j = nextside(p, j + 1, NULL, NULL, o, by_, h->t)) >= 0;) { plain(p, j, v); if (cut(o, e_, v, &h->t, n)) best = j; }
            if (best >= 0) { float t = 2; side(p, best, v); cut(a, d, v, &t, n); if (t < 2) memcpy(h->n, n, 12); h->hit = 1; h->part = p; }
        }
        if (h->t < t_ || h->hit != before_) h->bone = 0;
      }
    }
    for (int i = 0; i < nlast; i++) { float e[3] = { d[0] * h->t, d[1] * h->t, d[2] * h->t }; Piece *p = last[i]; if (p->reach > 0) { where(p); float m[3]; for (int k = 0; k < 3; k++) m[k] = p->w[k][3] + p->heart[k]; if (!close_(m, p->reach, a, e, l * h->t)) continue; } if (close_(p->a->mid, p->a->r, a, e, l * h->t)) rayfigure(p, a, d, h); }       /* the dear ones last, when it is known how far the way goes */
    for (int i = 0; i < 3; i++) h->at[i] = a[i] + d[i] * h->t;
}
static void ray(const float *a, const float *b, int type, uint32_t block, const Actor *not, Hit *h) { rayto(a, b, type, block, not, h, 1); }
/* do two shapes touch? by looking for the origin in their difference */
static void far_(const Piece *p, const float *d, float *o) {
    const float (*w)[4] = p->w; float l[3] = { w[0][0] * d[0] + w[1][0] * d[1] + w[2][0] * d[2], w[0][1] * d[0] + w[1][1] * d[1] + w[2][1] * d[2], w[0][2] * d[0] + w[1][2] * d[1] + w[2][2] * d[2] }, q[3] = { 0, 0, 0 }, n = sqrtf(dot3(d, d)), r = 0; if (n < 1e-9f) n = 1;
    if (p->shape == S_BOX) for (int i = 0; i < 3; i++) q[i] = l[i] < 0 ? -p->dims[i] : p->dims[i];
    else if (p->shape == S_BALL) r = p->r;
    else if (p->shape == S_PILL) { float k = p->r / fmaxf(p->dims[1], 1e-3f); r = p->dims[0] * k; q[2] = (l[2] < 0 ? -1 : 1) * (p->dims[1] - p->dims[0]); }
    else { const Solid *s = &solids[(int)p->dims[0]]; float best = -1e30f; for (int i = 0; i < s->nfar; i++) { float v[3]; memcpy(v, s->v + 12 * i, 12); float e = dot3(v, l); if (e > best) { best = e; memcpy(q, v, 12); } } }
    through(o, w, q); if (r) for (int i = 0; i < 3; i++) o[i] += d[i] / n * r;
}
static int touches(const Piece *a, const Piece *b) {
    float s[4][3], d[3] = { b->mid[0] - a->mid[0], b->mid[1] - a->mid[1], b->mid[2] - a->mid[2] }; int n = 0; if (dot3(d, d) > (a->r + b->r) * (a->r + b->r)) return 0; if (a->shape == S_BALL && b->shape == S_BALL) return 1; if (dot3(d, d) < 1e-6f) return 1;
    for (int k = 0; k < 24; k++) {
        float p[3], q[3], m[3] = { -d[0], -d[1], -d[2] }; far_(a, d, p); far_(b, m, q); for (int i = 0; i < 3; i++) p[i] -= q[i]; if (dot3(p, d) < 0) return 0; memmove(s[1], s[0], sizeof s[0] * 3); memcpy(s[0], p, 12); if (n < 4) n++;
        float o[3] = { -p[0], -p[1], -p[2] }, ab[3], ac[3], ad[3], x[3], y[3]; for (int i = 0; i < 3; i++) { ab[i] = s[1][i] - p[i]; ac[i] = s[2][i] - p[i]; ad[i] = s[3][i] - p[i]; }
again:  if (n == 1) { memcpy(d, o, 12); }
        else if (n == 2) { if (dot3(ab, o) > 0) { cross3(x, ab, o); cross3(d, x, ab); if (dot3(d, d) < 1e-8f) return 1; } else { n = 1; memcpy(d, o, 12); } }
        else if (n == 3) {
            cross3(x, ab, ac); cross3(y, x, ac); if (dot3(y, o) > 0) { if (dot3(ac, o) > 0) { memcpy(s[1], s[2], 12); n = 2; cross3(y, ac, o); cross3(d, y, ac); } else { n = 2; goto again; } }
            else { cross3(y, ab, x); if (dot3(y, o) > 0) { n = 2; goto again; } if (dot3(x, o) > 0) memcpy(d, x, 12); else { float t[3]; memcpy(t, s[1], 12); memcpy(s[1], s[2], 12); memcpy(s[2], t, 12); for (int i = 0; i < 3; i++) d[i] = -x[i]; } }
        } else {
            cross3(x, ab, ac); if (dot3(x, o) > 0) { n = 3; memcpy(d, x, 12); continue; } cross3(x, ac, ad); if (dot3(x, o) > 0) { memcpy(s[1], s[2], 12); memcpy(s[2], s[3], 12); n = 3; memcpy(d, x, 12); continue; }
            cross3(x, ad, ab); if (dot3(x, o) > 0) { memcpy(s[2], s[1], 12); memcpy(s[1], s[3], 12); n = 3; memcpy(d, x, 12); continue; } return 1;
        }
        if (dot3(d, d) < 1e-10f) return 1;
    }
    return 1;
}
static Val hitval(const Hit *h, const float *a, const float *b, Piece *other) {
    Val v = make(ID("HitResult")); Piece *p = h ? h->part : other; if (v.t != T_STRUCT) return v;
    put(&v, ID("bBlockingHit"), yes(h ? h->hit : 0)); if (p) { put(&v, ID("Actor"), obj(p->a ? p->a->o : NULL)); put(&v, ID("Component"), obj(p->o)); } else if (h && h->hit) put(&v, ID("Actor"), obj(world_));
    if (h && h->bone) { Val s = zero(T_NAME); s.i = h->bone; put(&v, ID("BoneName"), s); }
    if (h) { put(&v, ID("Time"), num(h->t)); put(&v, ID("Location"), vec(h->at)); put(&v, ID("ImpactPoint"), vec(h->at)); put(&v, ID("Normal"), vec(h->n)); put(&v, ID("ImpactNormal"), vec(h->n)); if (a && b) { float d[3] = { h->at[0] - a[0], h->at[1] - a[1], h->at[2] - a[2] }; put(&v, ID("Distance"), num(sqrtf(dot3(d, d)))); put(&v, ID("TraceStart"), vec(a)); put(&v, ID("TraceEnd"), vec(b)); } }
    return v;
}

/* ---------------------------------------------- what touches whom now */
static int noticed(const Piece *a, const Piece *b) {
    if (!(a->on & 1) || !(b->on & 1) || a->a == b->a || !a->shape || !b->shape) return 0; int x = a->block >> b->type & 1 ? 2 : a->notice >> b->type & 1, y = b->block >> a->type & 1 ? 2 : b->notice >> a->type & 1; if ((x < y ? x : y) != 1) return 0;
    return a->tells && b->tells;
}
static int others(const Piece *a, const Actor *b) { for (int i = 0; i < a->a->nparts; i++) { const Piece *p = a->a->part[i]; for (int k = 0; k < p->nwith; k++) if (p->with[k]->a == b) return 1; } return 0; }
static int join(Piece *a, Piece *b) { if (a->nwith == a->roomwith) { Piece **q = realloc(a->with, (a->roomwith = a->roomwith * 2 + 4) * sizeof *q); if (!q) { a->roomwith = a->nwith; return 0; } a->with = q; } a->with[a->nwith++] = b; return 1; }
static void leave(Piece *a, Piece *b) { for (int i = 0; i < a->nwith; i++) if (a->with[i] == b) { a->with[i] = a->with[--a->nwith]; return; } }
static void met(Piece *a, Piece *b, int begins, int first) {
    const Val *l = var(a->o, begins ? ID("OnComponentBeginOverlap") : ID("OnComponentEndOverlap")); int heard = l && l->t == T_ARR && l->a && l->a->n; if (!heard && !first) return;
    Val v[6] = { obj(a->o), obj(b->a->o), obj(b->o), whole(0), yes(0), begins && heard ? make(ID("HitResult")) : zero(T_NONE) }; Actor *x = a->a, *y = b->a; if (a->o->gone || x->o->gone) { drop(&v[5]); return; }
    tell(a->o, begins ? ID("OnComponentBeginOverlap") : ID("OnComponentEndOverlap"), v, begins ? 6 : 4); drop(&v[5]);
    if (first && !x->o->gone) { Val w[2] = { obj(x->o), obj(y->o) }; happen(x->o, begins ? ID("ReceiveActorBeginOverlap") : ID("ReceiveActorEndOverlap"), w + 1, 1); if (!x->o->gone) tell(x->o, begins ? ID("OnActorBeginOverlap") : ID("OnActorEndOverlap"), w, 2); }
}
static void unmeet(Piece *a, Piece *b) { leave(a, b); leave(b, a); int last = !others(a, b->a); met(a, b, 0, last); met(b, a, 0, last); }
static void alone(Piece *a) { while (a->nwith) unmeet(a, a->with[a->nwith - 1]); }
static void parted(Piece *a) { where(a); for (int k = a->nwith; k--;) { if (k >= a->nwith) continue; Piece *b = a->with[k]; where(b); if (!noticed(a, b) || !touches(a, b)) unmeet(a, b); } }
static int waits_(const Piece *a) { float x = a->w[0][3] - game.eye[0], y = a->w[1][3] - game.eye[1]; return x * x + y * y > 2000 * 2000 && (frame_ + a->lot) % 3; }      /* far away every third picture is enough */
static void meetings(void) {
    int n = nmoved, left = 0; for (int i = 0; i < n; i++) { Piece *a = moved_[i]; if (a->moved == 1 && a->nwith && !a->sim && !a->o->gone && !waits_(a)) parted(a); }
    for (int i = 0; i < n; i++) {
        Piece *a = moved_[i]; if (!a->moved || a->o->gone) { a->queued = 0; moved_[i] = NULL; continue; } if (!a->a->ready || waits_(a)) continue; if (!(a->on & 1) || !a->shape || a->o->gone) { a->moved = 0; continue; } where(a);
        float g[3] = { a->mid[0] - a->was[0], a->mid[1] - a->was[1], a->mid[2] - a->was[2] }; if ((a->sim || dot3(g, g) < 4) && ((frame_ + a->lot) & (a->sim ? 15 : 7))) { a->moved = 2; continue; } if (a->nwith && (a->sim || a->moved == 2)) parted(a); a->moved = 0; memcpy(a->was, a->mid, 12);      /* what only turns a little can wait */
        float lo_[3], hi_[3]; for (int k = 0; k < 3; k++) { lo_[k] = a->mid[k] - a->r; hi_[k] = a->mid[k] + a->r; } Actor *who_[pr.nactor + 1]; int nwho = whoin(lo_, hi_, a->a, NULL, NULL, who_);
        for (int w = 0; w < nwho; w++) {
          Actor *q_ = who_[w]; if (q_->o->gone || !q_->ready) continue; float e[3] = { q_->mid[0] - a->mid[0], q_->mid[1] - a->mid[1], q_->mid[2] - a->mid[2] }; if (dot3(e, e) > (q_->r + a->r) * (q_->r + a->r)) continue;
          for (int j = 0; j < q_->nparts; j++) {
            Piece *b = q_->part[j]; if (!(b->on & 1) || !b->shape || b->o->gone) continue; where(b); float d[3] = { b->mid[0] - a->mid[0], b->mid[1] - a->mid[1], b->mid[2] - a->mid[2] }, r = a->r + b->r; if (dot3(d, d) > r * r || !noticed(a, b)) continue;
            int known = 0; for (int k = 0; k < a->nwith && !known; k++) known = a->with[k] == b;
            if (known || !touches(a, b)) continue;
            int first = !others(a, b->a); if (!join(a, b)) return; if (!join(b, a)) { leave(a, b); return; } met(a, b, 1, first); if (!b->o->gone && !b->a->o->gone) met(b, a, 1, first); if (a->o->gone || a->a->o->gone) break;
          }
          if (a->o->gone || a->a->o->gone) break;
        }
    }
    for (int i = 0; i < nmoved; i++) { Piece *a = moved_[i]; if (!a) continue; if (a->moved && !a->o->gone) moved_[left++] = a; else a->queued = 0; } nmoved = left;
}

/* -------------------------------------------------------- making things */
static const uint8_t *here;                               /* where the file is read */
static Obj *thing(int cls, int name, int kind, void *t) { Obj *o = get(sizeof(Obj)); if (!o) return NULL; const Cls *c = &pr.cls[cls]; o->cls = cls; o->name = pr_name(name); o->kind = kind; o->thing = t; if (!(o->var = get(c->nvar * sizeof(Val)))) return NULL; for (int i = 0; i < c->nvar; i++) o->var[i] = copy(&c->start[i]); return o; }
static void setvars(Obj *o) { int n = g2(&here); while (n-- > 0 && !pr.err[0]) { int k = g2(&here); at = here; Val v = value(); here = at; if (o) set(o, k, v); else drop(&v); } }
static int class_(int name) { for (int i = 0; i < pr.ncls; i++) if (pr.cls[i].name == name) return i; return 0; }
static void track(Piece *p) { for (int i = 0; i < nparts; i++) if (!parts_[i]) { parts_[i] = p; return; } if (nparts == roomparts) { Piece **q = realloc(parts_, (roomparts = roomparts * 2 + 256) * sizeof *q); if (!q) { fail("out of memory"); return; } parts_ = q; } parts_[nparts++] = p; }
/* one component from the file. o: its object if it exists already; a NULL: only looks where the next begins */
static Piece *readpart(Actor *a, Obj *o, int *up) {
    int cls = g2(&here), name = g2(&here); *up = (int16_t)g2(&here); int n = g2(&here); const uint8_t *vars = here; here += 2 * n; Piece *p = a ? get(sizeof *p) : NULL; if (!p) { here += 36 + 12 + 12 + 8 + 36; setvars(NULL); return NULL; }
    p->a = a; p->o = o ? o : thing(cls, name, K_PART, p); if (!p->o) return NULL; p->o->thing = p; p->o->kind = K_PART; p->person = p->first = -1; for (int i = 0; i < n; i++) { int k = g2(&vars); set(a->o, k, obj(p->o)); }
    memcpy(p->at, here, 12); memcpy(p->turn, here + 12, 12); memcpy(p->size, here + 24, 12); here += 36; p->shape = *here++; p->on = *here++; p->type = *here++; p->sim = *here++; p->block = g4(&here); p->notice = g4(&here); memcpy(p->dims, here, 12); here += 12;
    p->model = g2(&here); p->figure = g2(&here); p->bone = g2(&here); p->anim = g2(&here); static const float none_[9] = { 0, 0, 0, 0, 0, 0, 1, 1, 1 }; if (memcmp(here, none_, 36)) { float *s = get(36); if (s) memcpy(s, here, 36); p->socket = s; } here += 36;
    p->scene = is_a(p->o, ID("SceneComponent")); p->stale = 1; static uint8_t lots; p->lot = lots++; queue(p); setvars(p->o); return p;
}
static void figureof(Piece *p) {                              /* somebody to be seen, with movements */
    if (p->figure < 0) return;
    Anim *m = p->play = get(sizeof *m); if (!m) return; m->p = p; m->last = -1;
    if (p->anim >= 0) { m->o = thing(p->anim, pr.cls[p->anim].name, K_ANIM, m); }
    startanim(p); for (int i = 0; i < PEOPLE_MOST; i++) if (!people[i]) { people[i] = p; p->person = i; if (i >= npeople_) npeople_ = i + 1; break; }
}
static const uint8_t *skipparts(const uint8_t *k) { const uint8_t *h = here; here = k; int n = g2(&here), u; while (n--) readpart(NULL, NULL, &u); k = here; here = h; return k; }
static const uint8_t *skipkeys(const uint8_t *p) { int n = g2(&p); return p + 17 * n; }
static const uint8_t *skipline(const uint8_t *p) { p += 2 + 4 + 1 + 6; int n = g2(&p); while (n--) { p += 3; int c = *p++; while (c--) p = skipkeys(p); } return p; }
static Actor *readparts(Obj *o, int cls, const uint8_t *from, Obj **have, int root) {
    Actor *a = get(sizeof *a); if (!a) return NULL; a->o = o; o->kind = K_ACTOR; o->thing = a; const uint8_t *was = here; here = from; int n = g2(&here), *up = get((n + 1) * sizeof *up); a->part = get((n + 1) * sizeof *a->part); if (!up || !a->part) return NULL;
    a->nparts = n; for (int i = 0; i < n && !pr.err[0]; i++) if (!(a->part[i] = readpart(a, have ? have[i] : NULL, &up[i]))) return NULL;
    const uint8_t *end = here; here = was; if (from != kinds[cls]) here = end;
    for (int i = 0; i < n; i++) { Piece *p = a->part[i]; if (up[i] >= 0 && up[i] < n && p->scene) hang(p, a->part[up[i]]); if (is_a(p->o, ID("MovementComponent"))) { if (!a->walk) { a->walk = p; a->flies = !is_a(p->o, ID("CharacterMovementComponent")); } set(p->o, ID("UpdatedComponent"), obj(a->part[0]->o)); } }
    if (root >= 0 && root < n) a->root = a->part[root]; else for (int i = 0; i < n && !a->root; i++) if (a->part[i]->scene && !a->part[i]->up) a->root = a->part[i];
    if (!a->root) { Piece *p = get(sizeof *p); Piece **q = get((n + 1) * sizeof *q); if (!p || !q) return NULL; memcpy(q, a->part, n * sizeof *q); q[n] = p; a->part = q; a->nparts = n + 1; p->a = a; p->o = thing(class_(ID("SceneComponent")), ID("SceneComponent"), K_PART, p); p->model = p->figure = p->bone = p->anim = p->person = -1; p->size[0] = p->size[1] = p->size[2] = 1; p->scene = p->stale = 1; p->shape = S_NONE; a->root = p; for (int i = 0; i < n; i++) if (a->part[i]->scene && !a->part[i]->up) hang(a->part[i], p); }
    set(o, ID("RootComponent"), obj(a->root->o)); a->mode = 1;
    /* timelines and listeners of the class */
    const uint8_t *k = ways[cls].lines; int m = g2(&k); a->line = get((m + 1) * sizeof *a->line); a->nlines = m; if (!a->line) return NULL;
    for (int i = 0; i < m; i++) { Line *l = a->line[i] = get(sizeof *l); if (!l) return NULL; l->a = a; l->data = k; const uint8_t *q = k; l->name = g2(&q); l->length = gf(&q); l->loop = *q & 1; l->on = *q >> 1 & 1; l->rate = 1; l->o = thing(class_(ID("TimelineComponent")), l->name, K_LINE, l); set(o, l->name, obj(l->o)); k = skipline(k); }
    free(up); return a;
}
static void listeners(Actor *a) {
    const uint8_t *k = ways[a->o->cls].ears; int m = g2(&k);
    while (m--) { int c = g2(&k), l = g2(&k), f = g2(&k); Obj *q = geto(a->o, c); Val *v = var(q, l); if (!v) continue; Arr *x = arr(v); Val d = zero(T_DELEGATE), *z; d.o = a->o; d.h = f; int known = 0; for (int i = 0; x && i < x->n; i++) known |= same(&x->v[i], &d); if (x && !known && (z = room(x))) *z = d; }
}
static const uint8_t *readclothes(const uint8_t *k);
static void lights_up(Piece *p); static void quench(Piece *p); static void unmark(Piece *p); static const uint8_t *readeffects(const uint8_t *k); static void burn(float dt); static void fademarks(void); static const Spark *sparks_shown(int *n);
static void light_(Piece *p) { p->dark = p->bare || geti(p->o, ID("bHiddenInGame"), 0) || !geti(p->o, ID("bVisible"), 1) || (player && geti(p->o, p->a->o == player ? ID("bOwnerNoSee") : ID("bOnlyOwnerSee"), 0)); }        /* whether it is to be seen: asked when it changes */
static void show_(Piece *p) { track(p); p->tells = geti(p->o, ID("bGenerateOverlapEvents"), 1); light_(p); if (p->figure >= 0) figureof(p); lights_up(p); }
static Obj *spawn(int cls, const float *at, const float *turn, const float *size);
static void born(Obj *o);
/* a part that stands for a whole actor: that one hangs on it */
static void childof(Piece *p, int now) {
    if (!is_a(p->o, ID("ChildActorComponent"))) return; Val *c = var(p->o, ID("ChildActorClass")); if (!c || c->t != T_CLASS || c->i < 0 || c->i >= pr.ncls || geto(p->o, ID("ChildActor"))) return;
    Obj *o = spawn(c->i, NULL, NULL, NULL); if (!o) return; Actor *a = ACTOR(o); if (a && a->root) { hang(a->root, p); tellplace(a->root); } set(p->o, ID("ChildActor"), obj(o)); if (now) born(o);
}
static Obj *spawn(int cls, const float *at, const float *turn, const float *size) {
    if (pr.nactor == MAXACTOR) { int k = 0; for (int i = 0; i < pr.nactor; i++) if (!pr.actor[i]->gone) pr.actor[k++] = pr.actor[i]; pr.nactor = k; if (k == MAXACTOR) { printf("PR too many actors\n"); return NULL; } }
    Obj *o = thing(cls, pr.cls[cls].name, K_ACTOR, NULL); if (!o) return NULL; pr.actor[pr.nactor++] = o; Actor *a = readparts(o, cls, kinds[cls], NULL, -1); if (!a) return NULL; a->spawned = 1;
    if (a->root) { if (at) memcpy(a->root->at, at, 12); if (turn) memcpy(a->root->turn, turn, 12); if (size) for (int i = 0; i < 3; i++) a->root->size[i] = is_a(a->root->o, ID("DecalComponent")) ? size[i] : a->root->size[i] * size[i]; }
    for (int i = 0; i < a->nparts; i++) show_(a->part[i]); if (a->root) tellplace(a->root); a->dark = geti(o, ID("bHidden"), 0); for (int i = 0; i < a->nparts; i++) childof(a->part[i], 0); return o;
}
static void possess(Obj *who, Obj *pawn) { set(who, ID("Pawn"), obj(pawn)); if (!pawn) return; set(pawn, ID("Controller"), obj(who)); Actor *a = ACTOR(pawn); if (a && a->root && who != boss) { float t[3]; where(a->root); apart((const float (*)[4])a->root->w, NULL, t, NULL); set(who, ID("ControlRotation"), rot(t)); } }
static void board(Piece *p);
static void born(Obj *o) {
    Actor *a = ACTOR(o); if (!a || a->ready) return; if (a->spawned) happen(o, n_build, NULL, 0); if (o->gone) return; a->ready = 1; if (a->walk) set(a->walk->o, ID("MovementMode"), whole(1)); listeners(a); for (int i = 0; i < a->nparts; i++) if (is_a(a->part[i]->o, ID("WidgetComponent"))) board(a->part[i]);
    Val *c = var(o, ID("AIControllerClass")); if (o != player && c && !geto(o, ID("Controller")) && is_a(o, ID("Pawn"))) { int k = c->t == T_CLASS ? c->i : class_(ID("PlayerController")); Obj *b = spawn(k, NULL, NULL, NULL); if (b) { possess(b, o); born(b); } }
    for (int i = 0; i < a->nparts; i++) if (a->part[i]->play && a->part[i]->play->o) { happen(a->part[i]->play->o, ID("BlueprintInitializeAnimation"), NULL, 0); happen(a->part[i]->play->o, ID("BlueprintBeginPlay"), NULL, 0); }
    for (int i = 0; i < a->nparts && !o->gone; i++) { Obj *b = is_a(a->part[i]->o, ID("ChildActorComponent")) ? geto(a->part[i]->o, ID("ChildActor")) : NULL; if (b && !b->gone) born(b); }
    float life = getf(o, ID("InitialLifeSpan"), 0); a->dies = life > 0 ? (float)pr.time + life : 0; o->begun = 1; happen(o, n_begin, NULL, 0);
}
static void destroy(Obj *o);
static void unpart(Piece *p) {
    if (!p || p->o->gone) return; alone(p); if (p->o->gone) return; p->o->gone = 1; p->on = 0; quench(p); unmark(p); if (p->person >= 0) { people[p->person] = NULL; p->person = -1; }
    for (int i = 0; i < nparts; i++) if (parts_[i] == p) parts_[i] = NULL; for (Piece *q = p->kid, *z; q; q = z) { z = q->next; if (q->a != p->a) { where(q); float w[3][4]; memcpy(w, q->w, sizeof w); hang(q, NULL); setworld(q, (const float (*)[4])w); } }
    Obj *c = is_a(p->o, ID("ChildActorComponent")) ? geto(p->o, ID("ChildActor")) : NULL; if (c && !c->gone) destroy(c);
}
static void forget(Obj *o) { for (int i = nwait; i--;) if (waits[i].o == o) waits[i] = waits[--nwait]; }
static void destroy(Obj *o) {
    Actor *a = ACTOR(o); if (!a) return; if (a->ready) { Val v = whole(0); happen(o, ID("ReceiveEndPlay"), &v, 1); happen(o, n_gone, NULL, 0); Val w = obj(o); tell(o, ID("OnDestroyed"), &w, 1); }
    if (o->gone) return;
    for (int i = 0; i < a->nparts; i++) alone(a->part[i]);
    o->gone = 1; if (!a->listed) { a->listed = 1; a->more = wides; wides = a; } forget(o); for (int i = 0; i < a->nparts; i++) unpart(a->part[i]);
}

/* ------------------------------------------------------------ timelines */
static float curve(const uint8_t *p, float t) {
    int n = g2(&p); if (!n) return 0; const uint8_t *a = p, *q; float ta, va, tb, vb; int i = 0; for (; i < n; i++) { q = p + 17 * i + 1; if (gf(&q) > t) break; a = p + 17 * i; } q = a + 1; ta = gf(&q); va = gf(&q); gf(&q); float leave = gf(&q); if (i == 0 || i == n) return va;
    q = p + 17 * i + 1; tb = gf(&q); vb = gf(&q); float arrive = gf(&q), d = tb - ta, x = d > 0 ? (t - ta) / d : 0; if (*a == 1) return va; if (*a == 0) return va + (vb - va) * x;
    float c = va + leave * d / 3, e = vb - arrive * d / 3, y = 1 - x; return va * y * y * y + 3 * c * y * y * x + 3 * e * y * x * x + vb * x * x * x;
}
static void linetick(Line *l, float dt) {
    if (!l->on || l->o->gone || l->a->o->gone) return; Obj *o = l->a->o; float from = l->at, d = dt * l->rate * (l->back ? -1 : 1); int over = 0; l->at += d;
    if (!l->back && l->at >= l->length) { if (l->loop && l->length > 0) l->at = fmodf(l->at, l->length); else { l->at = l->length; over = 1; } } else if (l->back && l->at <= 0) { if (l->loop && l->length > 0) l->at = l->length + fmodf(l->at, l->length); else { l->at = 0; over = 1; } }
    const uint8_t *p = l->data + 7; int update = g2(&p), finish = g2(&p); set(o, g2(&p), whole(l->back)); int n = g2(&p);
    if (over) l->on = 0;
    while (n--) {
        int kind = *p++, name = g2(&p), c = *p++; float v[4] = { 0, 0, 0, 0 };
        for (int i = 0; i < c; i++) {
            if (kind != 2 && i < 4) v[i] = curve(p, l->at);
            else if (kind == 2) { const uint8_t *q = p; int m = g2(&q); while (m--) { q++; float t = gf(&q); q += 12; if (l->at < from && !l->back ? t >= from || t < l->at : l->back ? t <= from && t > l->at : t >= from && (t < l->at || (over && t <= l->at))) happen(o, name, NULL, 0); } }
            p = skipkeys(p);
        }
        if (kind == 0) set(o, name, num(v[0])); else if (kind == 1) set(o, name, vec(v)); else if (kind == 3) { Val x = make(ID("LinearColor")); put(&x, ID("R"), num(v[0])); put(&x, ID("G"), num(v[1])); put(&x, ID("B"), num(v[2])); put(&x, ID("A"), num(v[3])); set(o, name, x); }
    }
    happen(o, update, NULL, 0); if (over && !o->gone) happen(o, finish, NULL, 0);
}

/* ----------------------------------------------------- figures in motion */
static const uint8_t *anim_of(int cls) { return ways[cls].anim; }
static const uint8_t *skipasks(const uint8_t *p) { p += 2; int n = *p++; return p + 5 * n; }
static const uint8_t *skipplayer(const uint8_t *p) { p += 8; int n = *p++; p += 9 * n; return skipasks(p); }
static const uint8_t *stateof(const uint8_t *p, int i) { p += 2; while (i--) { p = skipplayer(p); int n = *p++; while (n--) p = skipasks(p + 8); } return p; }
static const uint8_t *toldof(const uint8_t *p) { return stateof(p, *p); }
static const uint8_t *moveof(const uint8_t *told, int i) { told++; while (i--) { told += 8; int n = *told++; told += 8 * n; } return told; }
static void ask(Obj *o, const uint8_t *p, int node) {       /* what a node wants to know before it is used */
    int f = g2(&p), n = *p++; if (function_of(o, f) >= 0) happen(o, f, NULL, 0);
    while (n--) { int a = g2(&p), b = g2(&p), no = *p++; Val *v = var(o, a), *w = var(o, node), *to = w ? part(w, b) : NULL; if (v && to) { Val c = copy(v); if (no) { c.t = T_BOOL; c.i = !v->i; } assign(to, &c); drop(&c); } }
}
static void startanim(Piece *p) {      /* fade and fading of a figure with a single movement: how fast, whether again and again */
    Anim *m = p->play; if (m->o && (m->data = anim_of(p->anim))) { m->told = toldof(m->data); m->state = m->data[1]; }
    else { const uint8_t *k = p->figure < nsingles ? singles[p->figure] : NULL; if (k && *k++) { m->fade = gf(&k); m->fading = *k++; m->told = k; } }
}
typedef struct { int n; int move[3]; float weight[3], rate; int loop, node; float length; } Now;
static void now(Anim *m, int state, Now *w) {
    memset(w, 0, sizeof *w); w->rate = 1; Obj *o = m->o; if (!m->data || state < 0) return; const uint8_t *p = stateof(m->data, state); int kind = *p++; w->loop = *p++; w->rate = gf(&p); w->node = g2(&p); int n = *p++; const uint8_t *r = p; if (!kind || !n) return;
    Val *v = var(o, w->node); w->rate = v ? field(v, ID("PlayRate"), w->rate) : w->rate; float x = v && kind == 2 ? field(v, ID("X"), 0) : 0; int k = 0; float at_ = 0, next = 0; for (; k < n; k++) { const uint8_t *q = r + 9 * k + 1; next = gf(&q); if (next > x) break; at_ = next; }
#define ROW(i, j, g) { const uint8_t *q = r + 9 * (i); w->move[j] = *q++; q += 4; float s_ = gf(&q); w->weight[j] = g; w->rate *= (j) ? 1 : s_; }
    if (kind == 1 || k == 0) { ROW(0, 0, 1) w->n = 1; } else if (k == n) { ROW(n - 1, 0, 1) w->n = 1; } else { float g = next > at_ ? (x - at_) / (next - at_) : 0; ROW(k - 1, 0, 1 - g) ROW(k, 1, g) w->n = 2; }
    for (int i = 0; i < w->n; i++) { const uint8_t *q = moveof(m->told, w->move[i]); float l = gf(&q), s = gf(&q); w->length += w->weight[i] * l / (s > 0 ? s : 1); }
}
static int montmix(const Piece *p, Mix *x, int n);
static int animmix_(Piece *p, Mix *x);
static int animmix(Piece *p, Mix *x) { int n = animmix_(p, x); return p->play && p->play->mont ? montmix(p, x, n) : n; }
static int animmix_(Piece *p, Mix *x) {       /* the movements that count at the moment */
    Anim *m = p->play; if (!m) return 0; if (!m->data) { x[0].move = 0; x[0].weight = 1; x[0].time = m->told && *m->told ? m->time * gf(&(const uint8_t *){ m->told + 1 }) : 0; return 1; } Now a; now(m, m->state, &a); int n = 0; float g = m->fade > 0 && m->last >= 0 ? 1 - m->fading / m->fade : 1;
    for (int i = 0; i < a.n; i++) { const uint8_t *q = moveof(m->told, a.move[i]); x[n].move = a.move[i]; x[n].time = m->time * gf(&q); x[n++].weight = a.weight[i] * g; }
    if (g < 1) { now(m, m->last, &a); for (int i = 0; i < a.n && n < 4; i++) { const uint8_t *q = moveof(m->told, a.move[i]); x[n].move = a.move[i]; x[n].time = m->lasttime * gf(&q); x[n++].weight = a.weight[i] * (1 - g); } }
    return n;
}
static void notify(Anim *m, int move, float a, float b, int wrapped) {
    const uint8_t *q = moveof(m->told, move); float l = gf(&q); gf(&q); int n = *q++; Obj *who = m->o ? m->o : m->p->a->o; while (n--) { float t = l > 0 ? gf(&q) / l : 0; int name = g2(&q), s = (int16_t)g2(&q); if (t > 1) t = 1; if (wrapped ? t > a || t <= b : t > a && t <= b) { if (s >= 0 && game.sound) game.sound(s, 1); happen(who, name, NULL, 0); } }
}
static float left(Anim *m, const Now *w) { return w->length > 0 ? (1 - m->time) * w->length / fmaxf(w->rate, 1e-3f) : 0; }
#include "rag.h"
static const float (*ragalong(const Rag *g))[3] { return (const float (*)[3])g->along; }
#include "montage.h"
static void animtick(Piece *p, float dt) {      /* time: how much of the movement is over, 0 to 1 */
    Anim *m = p->play; Obj *o = m->o; if (p->limp) { limp_(p, dt); return; } if (geti(p->o, ID("bPauseAnims"), 0)) return; if (m->mont) monttick(p, dt); dt *= getf(p->o, ID("GlobalAnimRateScale"), 1);
    if (!m->data) { if (m->told && *m->told) { const uint8_t *q = m->told; q++; float l = gf(&q), s = gf(&q), was = m->time; if (l > 0) { m->time += dt * s * m->fade / l; int w = m->time > 1; m->time = m->fading ? m->time - floorf(m->time) : fminf(m->time, 1); if (was < 1) notify(m, 0, was, m->time, w && m->fading); } } return; }
    Val v = num(dt); happen(o, ID("BlueprintUpdateAnimation"), &v, 1); if (o->gone) return; Now w;
    for (int turns = 0; turns < 3; turns++) {
        const uint8_t *s = skipplayer(stateof(m->data, m->state)); int n = *s++, to = -1; float fade = 0; now(m, m->state, &w);
        while (n--) { int next = *s++; float f = gf(&s); int node = g2(&s), self = *s++; ask(o, s, node); Val *t = var(o, node), *b = t ? part(t, ID("bCanEnterTransition")) : NULL; if (to < 0 && ((b && b->i) || (self && !w.loop && left(m, &w) <= f))) { to = next; fade = f; } s = skipasks(s); }
        if (to < 0) break;
        m->last = m->state; m->lasttime = m->time; m->fade = m->fading = fade; m->state = to; m->time = 0;
    }
    ask(o, stateof(m->data, m->state) + 9 + 9 * stateof(m->data, m->state)[8], g2(&(const uint8_t *){ stateof(m->data, m->state) + 6 })); now(m, m->state, &w);
    if (m->fading > 0) { m->fading -= dt; if (m->fading <= 0) { m->fade = 0; m->last = -1; } }
    if (w.n && w.length > 0) { float was = m->time; m->time += dt * w.rate / w.length; int over = m->time >= 1; m->time = w.loop ? m->time - floorf(m->time) : fminf(m->time, 1); if (was < 1 || w.loop) notify(m, w.move[w.n > 1 && w.weight[1] > w.weight[0]], was ? was : -1, m->time, over && w.loop); Val *t = var(o, w.node), *k = t ? part(t, ID("InternalTimeAccumulator")) : NULL; if (k) { k->t = T_FLOAT; k->f = m->time * w.length; } }
    for (int i = 0; i < p->a->nparts; i++) if (p->a->part[i]->up == p && p->a->part[i]->bone >= 0) touch(p->a->part[i]);
}

/* ------------------------------------------------------------- walking */
static int solidtype(const Actor *a) { return a->root ? a->root->type : 2; }
static void nearest(const float *p, float (*v)[3], float *o) {       /* the point of a triangle that is nearest to p */
    float ab[3], ac[3], ap[3]; for (int i = 0; i < 3; i++) { ab[i] = v[1][i] - v[0][i]; ac[i] = v[2][i] - v[0][i]; ap[i] = p[i] - v[0][i]; } float d1 = dot3(ab, ap), d2 = dot3(ac, ap), u = 0, w = 0;
    if (d1 > 0 || d2 > 0) {
        float bp[3], cp[3]; for (int i = 0; i < 3; i++) { bp[i] = p[i] - v[1][i]; cp[i] = p[i] - v[2][i]; } float d3 = dot3(ab, bp), d4 = dot3(ac, bp), d5 = dot3(ab, cp), d6 = dot3(ac, cp), vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
        if (d3 >= 0 && d4 <= d3) u = 1; else if (vc <= 0 && d1 >= 0 && d3 <= 0) u = d1 / (d1 - d3); else if (d6 >= 0 && d5 <= d6) w = 1; else if (vb <= 0 && d2 >= 0 && d6 <= 0) w = d2 / (d2 - d6);
        else if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); u = 1 - w; } else { float k = va + vb + vc; if (fabsf(k) > 1e-9f) { u = vb / k; w = vc / k; } }
    }
    for (int i = 0; i < 3; i++) o[i] = v[0][i] + ab[i] * u + ac[i] * w;
}
/* pushes a pill (from low to high along z, radius r) out of a triangle. n: where to */
static int press(float *at, float low, float high, float r, float (*v)[3], float *n, float *by) {
    float z0 = fminf(v[0][2], fminf(v[1][2], v[2][2])), z1 = fmaxf(v[0][2], fmaxf(v[1][2], v[2][2])); if (z0 > at[2] + high + r || z1 < at[2] + low - r) return 0;
    float p[3] = { at[0], at[1], 0 }, q[3], best = r * r, m[3] = { 0, 0, 0 }; int hit = 0;       /* a few points along the pill are enough */
    float mid = (z0 + z1) / 2; mid = mid < at[2] + low ? at[2] + low : mid > at[2] + high ? at[2] + high : mid; float z[4] = { at[2] + low, at[2] + high, mid, 0 };
    for (int k = 0; k < 4; k++) { if (k == 3) { z[3] = m[2]; if (!hit) { p[2] = mid; nearest(p, v, q); z[3] = q[2]; } z[3] = z[3] < at[2] + low ? at[2] + low : z[3] > at[2] + high ? at[2] + high : z[3]; } p[2] = z[k]; nearest(p, v, q); float d[3] = { p[0] - q[0], p[1] - q[1], p[2] - q[2] }, l = dot3(d, d); if (l < best) { best = l; memcpy(m, q, 12); memcpy(n, d, 12); hit = 1; } }
    if (!hit) return 0; float l = sqrtf(best); if (l < 1e-3f) { float a[3], b[3]; for (int i = 0; i < 3; i++) { a[i] = v[1][i] - v[0][i]; b[i] = v[2][i] - v[0][i]; } cross3(n, a, b); l = sqrtf(dot3(n, n)); if (l < 1e-6f) return 0; for (int i = 0; i < 3; i++) n[i] /= l; *by = r; return 1; }
    for (int i = 0; i < 3; i++) n[i] /= l; *by = r - l; return 1;
}
typedef struct { int n; float way[8][3]; Piece *with[8]; } Bumps;
static void bump(Bumps *b, const float *n, Piece *p) { if (b->n < 8) { memcpy(b->way[b->n], n, 12); b->with[b->n++] = p; } }
static void squeeze(Actor *a, float *at, float low, float high, float r, int flat, Bumps *b) { effort += 250;      /* out of everything hard. flat: only sideways, what one can walk on does not count */
    int type = solidtype(a); uint32_t block = a->root->block; float v[3][3], n[3], by;
#define OUT(part) if (press(at, low, high, r, v, n, &by)) { if (flat) { if (n[2] > .7f || n[2] < -.9f) continue; float l = sqrtf(n[0] * n[0] + n[1] * n[1]); if (l < .1f) continue; n[0] /= l; n[1] /= l; n[2] = 0; } for (int i_ = 0; i_ < 3; i_++) at[i_] += n[i_] * (by + .02f); bump(b, n, part); }
    float lo[3] = { at[0] - r - 5, at[1] - r - 5, at[2] + low - r - 5 }, hi[3] = { at[0] + r + 5, at[1] + r + 5, at[2] + high + r + 5 }; int16_t box[6]; rough(lo, hi, box);
    if (grid.from) {
        int i0 = (at[0] - r - grid.x) / grid.cell, i1 = (at[0] + r - grid.x) / grid.cell, j0 = (at[1] - r - grid.y) / grid.cell, j1 = (at[1] + r - grid.y) / grid.cell; mark++;
        for (int j = j0 < 0 ? 0 : j0; j <= j1 && j < grid.ny; j++) for (int i = i0 < 0 ? 0 : i0; i <= i1 && i < grid.nx; i++) for (uint32_t k = grid.from[j * grid.nx + i]; k < grid.from[j * grid.nx + i + 1]; k++) { int c = grid.what[k]; if (marks[c] == mark) continue; marks[c] = mark; if (beside(c, box)) continue; int m = kind_of_tri(c); if (!(matters[m].block >> type & 1 && block >> matters[m].type & 1)) continue; tri(c, v); OUT(NULL) }
    }
    Actor *who_[pr.nactor + 1]; int nwho = whoin(lo, hi, a, NULL, NULL, who_); for (int w = 0; w < nwho; w++) {
      Actor *q_ = who_[w];
      for (int i = 0; i < q_->nparts; i++) {
        Piece *p = q_->part[i]; if (!p->shape || p->o->gone || !may(p, type, block)) continue; where(p); float d[3] = { p->mid[0] - at[0], p->mid[1] - at[1], p->mid[2] - at[2] }, h = high + r; if (d[0] * d[0] + d[1] * d[1] > (p->r + r) * (p->r + r) || fabsf(d[2]) > p->r + h) continue;
        if (p->shape == S_BALL || p->shape == S_PILL) { float r2 = p->shape == S_BALL ? p->r : p->dims[0] * p->r / fmaxf(p->dims[1], 1e-3f), h2 = p->r - r2, z = d[2] > high + h2 ? d[2] - high - h2 : d[2] < low - h2 ? d[2] - low + h2 : 0, l = sqrtf(d[0] * d[0] + d[1] * d[1] + z * z); if (l >= r + r2) continue; if (l < .01f) { d[0] = -1; d[1] = 0; z = 0; l = 1; } n[0] = -d[0] / l; n[1] = -d[1] / l; n[2] = -z / l; by = r + r2 - l; if (flat) { float k = sqrtf(n[0] * n[0] + n[1] * n[1]); if (k < .2f) continue; n[0] /= k; n[1] /= k; n[2] = 0; } for (int k = 0; k < 3; k++) at[k] += n[k] * by; bump(b, n, p); }
        else {
            float mid[3], e[3], c[3], l_[3], h_[3]; if (p->shape == S_SOLID) { const float (*q)[4] = back_(p); for (int k = 0; k < 3; k++) { c[k] = (lo[k] + hi[k]) / 2; e[k] = (hi[k] - lo[k]) / 2 + 5; } through(mid, (const float (*)[4])q, c); for (int k = 0; k < 3; k++) { float x = fabsf(q[k][0]) * e[0] + fabsf(q[k][1]) * e[1] + fabsf(q[k][2]) * e[2]; l_[k] = mid[k] - x; h_[k] = mid[k] + x; } }
            for (int j = -1; (j = nextside(p, j + 1, l_, h_, NULL, NULL, 0)) >= 0;) { side(p, j, v); OUT(p) }
        }
      }
    }
}
static int ground_at(Actor *a, const float *at, float r, float up, float down, Hit *best) {       /* the floor below the feet at at. r: how far around it still carries */
    static const float ring[9][2] = { { 0, 0 }, { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { .7f, .7f }, { -.7f, .7f }, { .7f, -.7f }, { -.7f, -.7f } }; best->hit = 0; float z = -1e30f;
    for (int i = 0; i < 9; i++) { float p[3] = { at[0] + ring[i][0] * r, at[1] + ring[i][1] * r, at[2] + up }, q[3] = { p[0], p[1], at[2] - down }; Hit h; ray(p, q, solidtype(a), a->root->block, a, &h); if (h.hit && h.n[2] > .69f && h.at[2] - (i ? r * .15f : 0) > z) { z = h.at[2] - (i ? r * .15f : 0); *best = h; } if (!i && best->hit) break; }
    return best->hit;
}
static void bumped(Actor *a, Bumps *b) {
    for (int i = 0; i < b->n; i++) { int again = 0; for (int j = 0; j < i; j++) again |= b->with[j] == b->with[i]; if (again || a->o->gone) continue; Piece *p = b->with[i]; Hit h; memset(&h, 0, sizeof h); h.hit = 1; h.part = p; memcpy(h.n, b->way[i], 12); place_(a->root, h.at);
        Val v = hitval(&h, NULL, NULL, NULL); Obj *who = p && p->a ? p->a->o : world_; float none_[3] = { 0, 0, 0 }; Val w[8] = { obj(a->root->o), obj(who), obj(p ? p->o : NULL), yes(1), vec(h.at), vec(h.n), vec(none_), v }; Obj *me = a->o; happen(me, ID("ReceiveHit"), w, 8);
        if (!me->gone) { Val c[5] = { obj(a->root->o), obj(who), obj(p ? p->o : NULL), vec(none_), v }; tell(a->root->o, ID("OnComponentHit"), c, 5); } if (p && !p->o->gone && p->a) { Val c[5] = { obj(p->o), obj(me), obj(a->root->o), vec(none_), v }; tell(p->o, ID("OnComponentHit"), c, 5); Val e[8] = { obj(p->o), obj(me), obj(a->root->o), yes(0), vec(h.at), vec(h.n), vec(none_), v }; if (!p->a->o->gone) happen(p->a->o, ID("ReceiveHit"), e, 8); } drop(&v); }
}
static void setmode(Actor *a, int m) { if (a->mode == m) return; Val v[4] = { whole(a->mode), whole(m), whole(0), whole(0) }; a->mode = m; if (a->walk) set(a->walk->o, ID("MovementMode"), whole(m)); if (m == 1) { a->jumps = 0; a->air = 0; } happen(a->o, ID("K2_OnMovementModeChanged"), v, 4); }
static void walktick(Actor *a, float dt) {
    Obj *o = a->o, *m = a->walk->o; Piece *root = a->root; if (!root || o->gone) return; float r = root->shape == S_PILL ? root->dims[0] : 40, half = root->shape == S_PILL ? root->dims[1] : 80, *v = a->vel, in[3]; memcpy(in, a->push, 12); memset(a->push, 0, 12); Obj *boss_ = geto(o, ID("Controller")); if (!boss_) return;
    a->mode = geti(m, ID("MovementMode"), a->mode); int mode = a->mode, falls = mode == 3, flies = mode == 5 || mode == 4; if (!mode) return;
    Val *q = var(m, ID("Velocity")); if (q && q->t == T_VEC) memcpy(v, q->v, 12);
    if (!flies) in[2] = 0; float l = sqrtf(dot3(in, in)); if (l > 1) { for (int i = 0; i < 3; i++) in[i] /= l; l = 1; }
    float top = flies ? getf(m, ID("MaxFlySpeed"), 600) : getf(m, ID("MaxWalkSpeed"), 600), pull = getf(m, ID("MaxAcceleration"), 2048), rub = falls ? getf(m, ID("FallingLateralFriction"), 0) : flies ? .3f : getf(m, ID("GroundFriction"), 8), stop = falls ? getf(m, ID("BrakingDecelerationFalling"), 0) : flies ? getf(m, ID("BrakingDecelerationFlying"), 0) : getf(m, ID("BrakingDecelerationWalking"), 2048);
    if (a->jump) { a->jump = 0; int most = geti(o, ID("JumpMaxCount"), 1); if (mode == 1 || (falls && a->jumps && a->jumps < most)) { v[2] = getf(m, ID("JumpZVelocity"), 420); a->jumps++; setmode(a, 3); a->floor = NULL; falls = 1; happen(o, ID("OnJumped"), NULL, 0); } }
    if (a->launched) { if (a->launched & 2) { v[0] = a->launch[0]; v[1] = a->launch[1]; } else { v[0] += a->launch[0]; v[1] += a->launch[1]; } v[2] = a->launched & 4 ? a->launch[2] : v[2] + a->launch[2]; a->launched = 0; setmode(a, 3); a->floor = NULL; falls = 1; }
    if (a->rest && l < .001f && mode == 1 && !falls && dot3(v, v) < 1e-6f) return;
    float speed = sqrtf(v[0] * v[0] + v[1] * v[1] + (flies ? v[2] * v[2] : 0)); int dims = flies ? 3 : 2;
    if (l > .001f) { float control = falls ? getf(m, ID("AirControl"), .05f) : 1, k = fminf(dt * rub, 1); for (int i = 0; i < dims; i++) { if (!falls) v[i] -= (v[i] - in[i] / l * speed) * k; v[i] += in[i] * pull * control * dt; } float s = sqrtf(v[0] * v[0] + v[1] * v[1] + (flies ? v[2] * v[2] : 0)), most = fmaxf(top * l, falls ? fminf(speed, s) : 0); if (!falls && speed > most) most = fmaxf(most, speed - (stop + rub * speed) * dt); if (s > most && s > 0) for (int i = 0; i < dims; i++) v[i] *= most / s; }
    else if (speed > 0) { float k = speed - (rub * getf(m, ID("BrakingFrictionFactor"), 2) * speed + stop) * dt; if (k < 5 && !falls) k = 0; if (k < 0) k = 0; for (int i = 0; i < dims; i++) v[i] *= k / speed; }
    if (falls) { v[2] -= 980 * getf(m, ID("GravityScale"), 1) * dt; if (v[2] < -4000) v[2] = -4000; a->air += dt; } else if (mode == 1) v[2] = 0;
    float at_[3]; memcpy(at_, root->at, 12); Bumps b; b.n = 0; Hit h; float up = getf(m, ID("MaxStepHeight"), 45), way = sqrtf(dot3(v, v)) * dt; int steps = (int)(way / (r * .6f)) + 1, landed = 0; if (steps > 12) steps = 12;
    if (a->floor && !a->floor->o->gone) { float w[3], now_[3]; Piece *p = a->floor; now_[0] = p->w[0][3]; now_[1] = p->w[1][3]; now_[2] = p->w[2][3]; where(p); for (int i = 0; i < 3; i++) { w[i] = p->w[i][3]; float d = w[i] - a->gaze[i]; if (fabsf(d) < 200) at_[i] += d; } (void)now_; }
    for (int s = 0; s < steps; s++) {
        for (int i = 0; i < 3; i++) at_[i] += v[i] * dt / steps;
        if (mode == 1 && !falls) { squeeze(a, at_, up - half + r, half - r, r, 1, &b); float feet[3] = { at_[0], at_[1], at_[2] - half }; if (ground_at(a, feet, r * .7f, up + 2, up, &h)) { at_[2] = h.at[2] + half + .5f; a->floor = h.part; } else { a->floor = NULL; setmode(a, 3); falls = 1; } }
        else {
            int first = b.n; squeeze(a, at_, r - half, half - r, r, 0, &b); for (int i = first; i < b.n; i++) { float *n = b.way[i], k = dot3(v, n); if (n[2] > .69f && v[2] <= 0 && !flies) { landed = 1; a->floor = b.with[i]; } else if (k < 0) for (int j = 0; j < 3; j++) v[j] -= n[j] * k; }
            if (!flies && v[2] <= 0) { float feet[3] = { at_[0], at_[1], at_[2] - half }; if (ground_at(a, feet, landed ? r * .7f : 0, r + 10, 1, &h)) { at_[2] = h.at[2] + half + .5f; landed = 1; a->floor = h.part; } }
            if (landed) break;
        }
    }
    if (landed) { v[2] = 0; setmode(a, 1); }
    if (b.n && mode == 1) for (int i = 0; i < b.n; i++) { float k = dot3(v, b.way[i]); if (k < 0) for (int j = 0; j < 3; j++) v[j] -= b.way[i][j] * k; }
    float turn[3]; memcpy(turn, root->turn, 12); Val *t = var(m, ID("RotationRate")); float *c = NULL; Val *cr = var(boss_, ID("ControlRotation")); if (boss_ == boss) c = gaze; else if (cr && cr->t == T_ROT) c = cr->v;
    if (geti(m, ID("bOrientRotationToMovement"), 0)) { if (l > .001f && t) turn[1] = toward(turn[1], atan2f(in[1], in[0]) * 180 / PI, t->v[1] < 0 ? 360 : t->v[1] * dt); } else if (c && geti(m, ID("bUseControllerDesiredRotation"), 0) && t) turn[1] = toward(turn[1], c[1], t->v[1] * dt);
    if (c && geti(o, ID("bUseControllerRotationYaw"), 0)) turn[1] = c[1];
    if (memcmp(root->at, at_, 12) || memcmp(root->turn, turn, 12)) { memcpy(root->at, at_, 12); memcpy(root->turn, turn, 12); tellplace(root); }
    if (a->floor) { where(a->floor); for (int i = 0; i < 3; i++) a->gaze[i] = a->floor->w[i][3]; }
    set(m, ID("Velocity"), vec(v)); game.moving += speed > 10;
    if (mode == 1 && l < .001f && dot3(v, v) < 1e-6f && a->mode == 1 && (!a->floor || !a->floor->a->walk)) a->rest = !a->floor;
    if (landed) { Val w = hitval(&h, NULL, NULL, NULL); happen(o, ID("OnLanded"), &w, 1); drop(&w); } if (b.n && !o->gone) bumped(a, &b);
}
static void flytick(Actor *a, Piece *m, float dt) {      /* what was thrown, what turns by itself */
    Piece *root = a->root; if (!root) return;
    if (is_a(m->o, ID("RotatingMovementComponent"))) { Val *r = var(m->o, ID("RotationRate")); if (r) { for (int i = 0; i < 3; i++) root->turn[i] = level_(root->turn[i] + r->v[i] * dt); tellplace(root); } return; }
    if (!is_a(m->o, ID("ProjectileMovementComponent"))) return; Val *v = var(m->o, ID("Velocity")); if (!v || v->t != T_VEC) return; if (dot3(v->v, v->v) < .01f) return;
    if (!a->mode || a->mode == 1) { float s = getf(m->o, ID("InitialSpeed"), 0), l = sqrtf(dot3(v->v, v->v)), d[3], w[3][4]; a->mode = 5; where(root); memcpy(w, root->w, sizeof w); for (int i = 0; i < 3; i++) w[i][3] = 0; float one[3] = { 1, 1, 1 }; turned(root->turn, w, one); for (int i = 0; i < 3; i++) w[i][3] = 0; through(d, (const float (*)[4])w, v->v); for (int i = 0; i < 3; i++) v->v[i] = s > 0 ? d[i] / l * s : d[i]; }
    v->v[2] -= 980 * getf(m->o, ID("ProjectileGravityScale"), 1) * dt; float a_[3], b_[3]; place_(root, a_); for (int i = 0; i < 3; i++) b_[i] = a_[i] + v->v[i] * dt; Hit h; ray(a_, b_, root->type, root->block, a, &h);
    if (h.hit) { for (int i = 0; i < 3; i++) b_[i] = h.at[i] + h.n[i] * .5f; if (geti(m->o, ID("bShouldBounce"), 0)) { float k = dot3(v->v, h.n) * (1 + getf(m->o, ID("Bounciness"), .6f)); for (int i = 0; i < 3; i++) v->v[i] -= h.n[i] * k; } else memset(v->v, 0, 12); }
    float t[3]; memcpy(t, root->turn, 12); if (geti(m->o, ID("bRotationFollowsVelocity"), 0) && dot3(v->v, v->v) > 1) { t[1] = atan2f(v->v[1], v->v[0]) * 180 / PI; t[0] = atan2f(v->v[2], sqrtf(v->v[0] * v->v[0] + v->v[1] * v->v[1])) * 180 / PI; } worldpart(root, b_, t, NULL);
    if (h.hit) { Bumps b; b.n = 0; bump(&b, h.n, h.part); bumped(a, &b); }
}
static void falltick(Piece *p, float dt) {        /* a loose piece: falls, bounces, comes to rest */
    static int count, all; static uint32_t when; if (when != frame_) { when = frame_; all = count; count = 0; } if (!p->sim || p->calm > 20 || p->o->gone) return;
    p->late += dt; if (++count % (1 + all / 24) != (int)(frame_ % (1 + all / 24))) return; dt = p->late; p->late = 0; if (dt > .1f) dt = .1f;       /* many: they take turns */
    if (p->up) { where(p); float w[3][4]; memcpy(w, p->w, sizeof w); hang(p, NULL); setworld(p, (const float (*)[4])w); }
    p->vel[2] -= 980 * dt; float t[3], a_[3], b_[3]; where(p); memcpy(a_, p->mid, 12); for (int i = 0; i < 3; i++) b_[i] = a_[i] + p->vel[i] * dt; b_[2] -= p->r * .4f; Hit h; ray(a_, b_, p->type, p->block, p->a, &h); b_[2] += p->r * .4f; int calm = p->calm;
    if (h.hit) { float k = dot3(p->vel, h.n); if (k < 0) for (int i = 0; i < 3; i++) p->vel[i] = (p->vel[i] - h.n[i] * k * 1.35f) * .7f; for (int i = 0; i < 3; i++) p->spin[i] *= .7f; if (h.n[2] > .5f) b_[2] = fmaxf(h.at[2] + p->r * .4f, b_[2]); else memcpy(b_, a_, 12); calm = dot3(p->vel, p->vel) < 900 ? calm + 1 : 0; } else calm = 0;
    float at_[3] = { p->w[0][3] + b_[0] - a_[0], p->w[1][3] + b_[1] - a_[1], p->w[2][3] + b_[2] - a_[2] }; for (int i = 0; i < 3; i++) t[i] = level_(p->turn[i] + p->spin[i] * dt); worldpart(p, at_, t, NULL); p->calm = calm;
}

/* ------------------------------------------------------------- looking */
static void arm(Piece *p, float (*m)[4]) {            /* the end of a camera's arm, as the camera sees it. m: at first the arm itself */
    Obj *o = p->o; float turn[3], at_[3], one[3] = { 1, 1, 1 }, s[3]; apart((const float (*)[4])p->w, at_, turn, s); if (geti(o, ID("bUsePawnControlRotation"), 0) && p->a->o == player) memcpy(turn, gaze, 12);
    turned(turn, m, one); Val *v = var(o, ID("TargetOffset")), *w = var(o, ID("SocketOffset")); float l = getf(o, ID("TargetArmLength"), 300), b[3], q[3] = { -l, 0, 0 }; for (int i = 0; i < 3; i++) { m[i][3] = at_[i] + (v ? v->v[i] : 0); q[i] += w ? w->v[i] : 0; } float from[3] = { m[0][3], m[1][3], m[2][3] }; through(b, (const float (*)[4])m, q);
    if (geti(o, ID("bDoCollisionTest"), 1) && l > 1) { Hit h; ray(from, b, 4, 0xffffffff, p->a, &h); if (h.hit) { float k = h.t * l - getf(o, ID("ProbeSize"), 12); k = k < 0 ? 0 : k / l; for (int i = 0; i < 3; i++) b[i] = from[i] + (b[i] - from[i]) * k; } }
    for (int i = 0; i < 3; i++) m[i][3] = b[i];
}
static void freshen(Piece *p) { if (p->up) freshen(p->up); p->stale = 1; }
static void seenby(Obj *who, float *at_, float *turn, float *fov) {
    Actor *a = ACTOR(who); *fov = 90; if (!a) return; Piece *c = NULL; for (int i = 0; i < a->nparts && !c; i++) if (is_a(a->part[i]->o, ID("CameraComponent")) && !a->part[i]->sim) c = a->part[i];
    if (!c) { if (a->root) { place_(a->root, at_); at_[2] += getf(who, ID("BaseEyeHeight"), 0); } if (who == player) memcpy(turn, gaze, 12); else memcpy(turn, who->rot, 12); return; }
    freshen(c); where(c); apart((const float (*)[4])c->w, at_, turn, NULL); *fov = getf(c->o, ID("FieldOfView"), 90); if (geti(c->o, ID("bUsePawnControlRotation"), 0) && who == player) { if (fabsf(level_(turn[0] - gaze[0])) + fabsf(level_(turn[1] - gaze[1])) + fabsf(level_(turn[2] - gaze[2])) > .02f) { float x[3], y[3]; memcpy(x, c->at, 12); memcpy(y, c->size, 12); worldpart(c, NULL, gaze, NULL); memcpy(c->at, x, 12); memcpy(c->size, y, 12); tellplace(c); } memcpy(turn, gaze, 12); }      /* what hangs on it turns too */
}
static void camera(float dt) {
    float a[3] = { 0, 0, 0 }, t[3] = { 0, 0, 0 }, f = 90; seenby(view && !view->gone ? view : player, a, t, &f); if (mixing > 0) { mixing -= dt; float k = mixing > 0 ? mixing / mixtime : 0; for (int i = 0; i < 3; i++) { a[i] += (eye0[i] - a[i]) * k; t[i] = t[i] + level_(turn0[i] - t[i]) * k; } f += (fov0 - f) * k; }
    float m[3][4], one[3] = { 1, 1, 1 }; turned(t, m, one); for (int i = 0; i < 3; i++) { game.eye[i] = a[i]; game.at[i] = a[i] + m[i][0] * 100; game.up[i] = m[i][2]; } game.fov = f; memcpy(turn0 + 0, mixing > 0 ? turn0 : t, 12); if (mixing <= 0) { memcpy(eye0, a, 12); fov0 = f; }
}

/* ------------------------------------------------------------- buttons */
static const Pad *pad_;
static void listen(Obj *o, const Pad *p, uint32_t down, uint32_t up, int paused) {
    Actor *a = ACTOR(o); if (!a) return; const uint8_t *k = ways[o->cls].keys; int m = g2(&k); Val none_ = zero(T_NONE);
    while (m--) { int b = g2(&k), when = *k++, always = *k++, f = g2(&k); if ((!paused || always) && (when == 0 ? down & b : when == 1 ? up & b : 0) && !o->gone) happen(o, f, &none_, 1); }
    m = g2(&k); while (m--) { int f = g2(&k); k += 2; int c = *k++; float v = 0; while (c--) { int s = *k++; float by = gf(&k), x = s < 16 ? p->buttons >> s & 1 : p->axis[s - 16]; if (fabsf(x * by) > fabsf(v)) v = x * by; } if (!paused && !o->gone) { Val w = num(v); happen(o, f, &w, 1); } }
}
#include "natives.h"

#ifdef PROF
#include <arch/timer.h>
uint32_t prof[10]; static uint64_t prof_;
#define MARK(i) { uint64_t t_ = timer_us_gettime64(); prof[i] += t_ - prof_; prof_ = t_; }
#else
#define MARK(i)
#endif
/* ---------------------------------------------------------------- all */
/* START held down gives five other buttons a second meaning, if the game needs that: START itself then counts when it is let go */
static int layered;
static const Pad *layers(const Pad *pad) {
    static const uint8_t with[5] = { B_X, B_Y, B_B, B_A, B_R }; static Pad p; static uint8_t used, tap; static uint32_t last, second; p = *pad; if (!layered || game.paused || uionly) { used = 1; last = pad->buttons; second = 0; return pad; }
    uint32_t b = pad->buttons, held = b & 1 << B_START; p.buttons = b & ~(1 << B_START); if (held && !(last & 1 << B_START)) used = 0;
    for (int i = 0; i < 5; i++) { uint32_t m = 1 << with[i]; if (!(b & m)) second &= ~m; else if (held && !(last & m)) { second |= m; used = 1; } if (second & m) p.buttons = (p.buttons & ~m) | 1 << (11 + i); }
    if (tap) { tap--; p.buttons |= 1 << B_START; } if (!held && last & 1 << B_START && !used) { tap = 1; p.buttons |= 1 << B_START; } last = b; return &p;
}
void game_step(float dt, const Pad *pad) {
    streams(); pad = layers(pad); MARK(9) frame_++; pad_ = pad; game.moving = 0; dt *= slow; pr.dt = dt; uint32_t down = pad->buttons & ~before, up = before & ~pad->buttons; before = pad->buttons; int paused = game.paused; Obj *who[3] = { boss, script_, player };
    for (int i = 0; i < 3; i++) if (who[i] && !who[i]->gone && !(uionly && i != 1) && !(ACTOR(who[i]) && ACTOR(who[i])->deaf)) listen(who[i], pad, down, up, paused);
    for (int i = 0; i < pr.nactor; i++) { Obj *o = pr.actor[i]; Actor *a = ACTOR(o); if (a && a->listens && o != boss && o != player && o != script_) listen(o, pad, down, up, paused); }
    widgets(dt, pad, down); if (game.paused) { camera(0); goto pictures; }
    if (boss) { gaze[0] = level_(gaze[0]); if (gaze[0] > 89.9f) gaze[0] = 89.9f; if (gaze[0] < -89.9f) gaze[0] = -89.9f; gaze[1] = level_(gaze[1]); set(boss, ID("ControlRotation"), rot(gaze)); }
    MARK(0) thinking(dt); int n = pr.nactor; Val v = num(dt); enum { BUDGET = 6000 }; static int from; int started = LIVED, next = -1; if (from >= n) from = 0;
    for (int i_ = 0; i_ < n; i_++) {                   /* those far away take turns: as many as there is time for, the others go on with the next picture */
        int i = (from + i_) % n; if (i >= pr.nactor) continue; Obj *o = pr.actor[i]; Actor *a = ACTOR(o); if (!a || !a->ready) continue; float all_ = dt, play = dt;
        if (a->root && o != player && !a->root->sim && !a->flies) {        /* what is far away lives in bigger steps, and only glides on in between */
            const float (*w)[4] = (const float (*)[4])a->root->w; float x = w[0][3] - game.eye[0], y = w[1][3] - game.eye[1], q = x * x + y * y; int every = !a->walk && q < 1200 * 1200 ? 1 : q < 700 * 700 ? 1 : q < 1200 * 1200 ? 2 : q < 2600 * 2600 ? 4 : 6, near = q < 1800 * 1800;
            int busy = every > 1 && a->owed < .3f && a->alive && LIVED - started > BUDGET; if (busy && next < 0) next = i;
            a->owed += dt; if (busy || (every > 1 && (frame_ + i) % every && a->owed < .25f)) { if (a->walk && a->mode == 1 && !a->rest && dot3(a->vel, a->vel) > 1) { for (int k = 0; k < 2; k++) { a->root->at[k] += a->vel[k] * dt; a->glide[k] += a->vel[k] * dt; } tellplace(a->root); } for (int j = 0; near && j < a->nparts; j++) if (a->part[j]->play && !a->part[j]->o->gone) animtick(a->part[j], dt); continue; }
            if (a->glide[0] != 0 || a->glide[1] != 0) { for (int k = 0; k < 2; k++) { a->root->at[k] -= a->glide[k]; a->glide[k] = 0; } tellplace(a->root); }
            all_ = a->owed; a->owed = 0; if (!near) play = all_;
        }
        int before_ = LIVED;        v = num(all_);
        MARK(1) happen(o, n_tick, &v, 1); MARK(2) if (o->gone) continue;
        for (int j = 0; j < a->nparts && !o->gone; j++) { Piece *p = a->part[j]; if (!p->scene && !p->o->gone && is_a(p->o, ID("MovementComponent"))) { if (is_a(p->o, ID("CharacterMovementComponent"))) { if (p == a->walk) walktick(a, all_); } else flytick(a, p, all_); } }
        MARK(3)
        for (int j = 0; j < a->nparts && !o->gone; j++) { if (a->part[j]->play && !a->part[j]->o->gone) animtick(a->part[j], play); if (a->part[j]->sim && a->part[j]->shape) falltick(a->part[j], all_); }
        MARK(4)
        for (int j = 0; j < a->nlines && !o->gone; j++) linetick(a->line[j], all_);
        a->alive = LIVED - before_ > 20;
        if (!o->gone && ((a->dies && pr.time > a->dies) || (a->root && a->root->w[2][3] < kill_))) { if (o != player) destroy(o); }
    }
    from = next < 0 ? 0 : next; MARK(1) pr_advance(dt); MARK(5) if (pr.err[0]) { printf("PR %s\n", pr.err); pr.err[0] = 0; sp = deep = 0; } meetings(); MARK(6) camera(dt); burn(dt); fademarks();
    if (!(frame_ & 63)) { int k = 0; for (int i = 0; i < pr.nactor; i++) if (!pr.actor[i]->gone) pr.actor[k++] = pr.actor[i]; pr.nactor = k; }
pictures:
    singing(dt); torchlight(); game.nactors = pr.nactor; game.spark = sparks_shown(&game.nsparks); game.mark = marks_; game.nmarks = nmarks;
    int shown = 0;
    static Person crowd[PEOPLE_MOST]; static int before_; game.person = crowd; game.npeople = 0;
    for (int i = 0; i < nparts; i++) {
        Piece *p = parts_[i]; if (!p || (p->model < 0 && p->person < 0)) continue; if (p->dark || p->a->dark) continue; where(p);
        if (p->model >= 0) for (int k = p->model, more = 1; more; k++) {      /* one after the other, if it is in pieces */
            const Placed *o = &scene->placed[k]; more = k + 1 < here_ && o[1].seen == -2; const Mesh *q = &scene->mesh[o->mesh[0]]; float big = 0; for (int j = 0; j < 3; j++) { float l = p->w[0][j] * p->w[0][j] + p->w[1][j] * p->w[1][j] + p->w[2][j] * p->w[2][j]; if (l > big) big = l; } if (big < 1e-6f) continue; float mid[3], reach = q->reach * sqrtf(big), z = 0; through(mid, (const float (*)[4])p->w, q->middle); for (int j = 0; j < 3; j++) z += (mid[j] - game.eye[j]) * (game.at[j] - game.eye[j]) * .01f; float side_ = 0; for (int j = 0; j < 3; j++) { float e = mid[j] - game.eye[j]; side_ += e * e; } side_ = side_ - z * z; float w_ = fmaxf(z, 0) * 1.4f + reach * 1.8f; if (z < -reach || z - reach > 9000 || side_ > w_ * w_) continue;        /* behind the eye, too far away, or beside the picture */ if (shown == nspare) { static int told; if (!told++) printf("PR more things than can be shown\n"); continue; } Placed *d = &spare[shown++]; *d = *o; d->model = 0; d->of = k + 1; d->seen = scene->placed[p->model].seen; d->m = (const float (*)[4])p->w; memcpy(d->middle, mid, 12); d->reach = reach; }
        else if (game.npeople < PEOPLE_MOST) { Person *q = &crowd[game.npeople++]; memset(q, 0, sizeof *q); q->figure = p->figure; q->place = (const float (*)[4])p->w; for (int j = 0; j < 3; j++) q->at[j] = p->w[j][3]; q->nmix = animmix(p, q->mix); q->along = p->rag ? ragalong(p->rag) : NULL; if (p->rag) for (int j = 0; j < 3; j++) q->at[j] = p->rag->mid[j] - (j == 2 ? 60 : 0); }
    }
    for (int i = shown; i < before_; i++) spare[i].seen = -1;
    before_ = shown; MARK(7)
}
void game_call(const char *who, const char *what) { int id = name_id(what); for (int i = 0; i < pr.nactor && id >= 0; i++) if (!strncmp(pr.actor[i]->name, who, strlen(who))) { happen(pr.actor[i], id, NULL, 0); return; } printf("nobody to call: %s %s\n", who, what); }
void game_put(const float *p) { Actor *a = ACTOR(player); if (a) { worldpart(a->root, p, NULL, NULL); a->floor = NULL; } }
static void sortgrid(void) {                             /* which triangles lie in which square */
    marks = get(ntris * 4 + 4); if (!ntris || !marks) return; float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }, v[3][3]; for (int i = 0; i < ntris; i++) { tri(i, v); for (int k = 0; k < 3; k++) for (int j = 0; j < 3; j++) { lo[j] = fminf(lo[j], v[k][j]); hi[j] = fmaxf(hi[j], v[k][j]); } }
    float w = fmaxf(hi[0] - lo[0], hi[1] - lo[1]); grid.cell = fmaxf(200, w / 160); grid.x = lo[0] - 1; grid.y = lo[1] - 1; grid.nx = (hi[0] - lo[0]) / grid.cell + 2; grid.ny = (hi[1] - lo[1]) / grid.cell + 2; uint32_t *n = get((grid.nx * grid.ny + 2) * 4); if (!n) return;
    if (!(edge = get(ntris * sizeof *edge))) return; float far = fmaxf(w, hi[2] - lo[2]); for (int k = 0; k < 3; k++) edges[k] = (lo[k] + hi[k]) / 2; edges[3] = 60000 / fmaxf(far, 1);
    for (int i = 0; i < ntris; i++) { tri(i, v); float a[3], b[3]; for (int k = 0; k < 3; k++) { a[k] = fminf(v[0][k], fminf(v[1][k], v[2][k])); b[k] = fmaxf(v[0][k], fmaxf(v[1][k], v[2][k])); } rough(a, b, edge[i]); }
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < ntris; i++) { tri(i, v); int b[4]; for (int j = 0; j < 2; j++) { float a = j ? grid.y : grid.x; b[2 * j] = (fminf(v[0][j], fminf(v[1][j], v[2][j])) - a) / grid.cell; b[2 * j + 1] = (fmaxf(v[0][j], fmaxf(v[1][j], v[2][j])) - a) / grid.cell; } for (int y = b[2]; y <= b[3]; y++) for (int x = b[0]; x <= b[1]; x++) { uint32_t *c = &n[y * grid.nx + x + 1]; if (pass) grid.what[(*c)++] = i; else ++*c; } }
        if (!pass) { uint32_t sum = 0; for (int i = 0; i <= grid.nx * grid.ny + 1; i++) { uint32_t c = n[i]; n[i] = sum; sum += c; if (i) n[i] = sum - c; } grid.what = get(sum * 2 + 2); if (!grid.what) return; }
    }
    grid.from = n;
}
const char *game_open(const uint8_t *file, uint32_t size, Scene *s) {
    scene = s; if (!pr_load(file, size)) return pr.err; here = file + ((at - file + 3) & ~3); end_ = file + size; if (memcmp(here, "GAME", 4)) return "no game in this file"; here += 4; for (int i = 0; i < 4; i++) modes[i] = (int16_t)g2(&here); for (int i = 0; i < 4; i++) start_[i] = gf(&here); kill_ = gf(&here); uint32_t first = g4(&here); memcpy(channels, here, 48); here += 48;
    nsolids = g2(&here); solids = get((nsolids + 1) * sizeof *solids); if (!solids) return pr.err;
    for (int i = 0; i < nsolids; i++) { Solid *q = &solids[i]; q->nv = g2(&here); q->nt = g2(&here); q->nfar = g2(&here); q->v = here; here += 12 * q->nv; q->t = here; here += 6 * q->nt; for (int k = 0; k < 3; k++) { q->low[k] = 1e30f; q->high[k] = -1e30f; } for (int j = 0; j < q->nv; j++) { float v[3]; memcpy(v, q->v + 12 * j, 12); for (int k = 0; k < 3; k++) { q->low[k] = fminf(q->low[k], v[k]); q->high[k] = fmaxf(q->high[k], v[k]); } }
        int a = (q->nt + 7) / 8, b = (q->nt + 63) / 64; if (q->nt <= 16 || !(q->box = get((a + b) * sizeof *q->box))) { q->box = NULL; continue; } q->nbox = a; for (int j = 0; j < a + b; j++) for (int k = 0; k < 3; k++) { q->box[j][k] = 1e30f; q->box[j][k + 3] = -1e30f; }
        for (int j = 0; j < q->nt; j++) for (int c = 0; c < 3; c++) { const uint8_t *t = q->t + 6 * j + 2 * c; float v[3]; memcpy(v, q->v + 12 * (t[0] | t[1] << 8), 12); for (int e = 0; e < 2; e++) { float *x = q->box[e ? a + (j >> 6) : j >> 3]; for (int k = 0; k < 3; k++) { x[k] = fminf(x[k], v[k]); x[k + 3] = fmaxf(x[k + 3], v[k]); } } }
    }
    nlands = g2(&here); lands = get((nlands + 1) * sizeof *lands); if (!lands) return pr.err;
    for (int i = 0; i < nlands; i++) { int n = lands[i].n = g2(&here); float *m = get(48); int16_t *h = get(n * n * 2); if (!m || !h) return pr.err; memcpy(m, here, 48); here += 48; memcpy(h, here, n * n * 2); here += n * n * 2; lands[i].m = m; lands[i].h = h; inverse(lands[i].back, (const float (*)[4])m); float a[3] = { 0, 0, 0 }, b[3] = { n - 1, n - 1, 0 }; through(a, (const float (*)[4])m, a); through(b, (const float (*)[4])m, b); for (int k = 0; k < 2; k++) { lands[i].low[k] = fminf(a[k], b[k]) - .1f; lands[i].high[k] = fmaxf(a[k], b[k]) + .1f; } }
    int n = g2(&here); matters = get((n + 1) * sizeof *matters); if (!matters) return pr.err; for (int i = 0; i < n; i++) { matters[i].type = g4(&here); matters[i].block = g4(&here); matters[i].notice = g4(&here); }
    ntris = g4(&here); here = file + ((here - file + 3) & ~3); tris = here; here += 40 * ntris; if (ntris > 65535) { printf("PR %d hard triangles, 65535 are used\n", ntris); ntris = 65535; } sortgrid();
    n = g2(&here); things = get((n + 1) * sizeof *things); if (!things) return pr.err; for (int i = 0; i < n; i++) { things[i].what = *here++; things[i].i = g2(&here); if (i < nasset) assets[i]->thing = &things[i]; }
    kinds = get(pr.ncls * sizeof *kinds); ways = get(pr.ncls * sizeof *ways); if (!kinds || !ways) return pr.err; const uint8_t *k = here;
    for (int i = 0; i < pr.ncls; i++) { kinds[i] = k; k = skipparts(k); ways[i].lines = k; int m = g2(&k); while (m--) k = skipline(k); ways[i].keys = k; m = g2(&k); while (m--) { const uint8_t *q = k; if (g2(&q) >> 11) layered = 1; k += 6; } m = g2(&k); while (m--) { k += 4; int c = *k++; k += 5 * c; } ways[i].ears = k; m = g2(&k); k += 6 * m; if (*k++) { ways[i].anim = k; k = toldof(k); k = moveof(k, *k); } ways[i].pane = *k || k[1] ? k : NULL; k = skippanes(k); ways[i].spares = k; m = g2(&k); while (m--) { k += 2; const uint8_t *h = here; int u; here = k; readpart(NULL, NULL, &u); k = here; here = h; } }
    nsingles = g2(&k); singles = get((nsingles + 1) * sizeof *singles); if (!singles) return pr.err; for (int i = 0; i < nsingles; i++) { int f = (int16_t)g2(&k); if (f >= 0 && f < nsingles) singles[f] = k; if (*k++) { k += 5; k = moveof(k, *k); } }
    k = readtrees(k); k = readmontages(k); k = readeffects(k); k = readclothes(k); here = k; int no = g2(&here), na = g2(&here), script = (int16_t)g2(&here); nlevel = no; level = get((no + 1) * sizeof *level); if (!level || pr.err[0]) return pr.err; k = here;
    here_ = scene->nplaced; for (int i = first; i < here_; i++) scene->placed[i].model = 1; spare = scene->placed + scene->nplaced; nspare = scene_spare; for (int i = 0; i < nspare; i++) { spare[i] = scene->placed[first < scene->nplaced ? first : 0]; spare[i].m = NULL; spare[i].seen = -1; } scene->nplaced += nspare;
    world_ = thing(class_(ID("Actor")), ID("Actor"), K_ASSET, NULL);
    for (int pass = 0; pass < 2; pass++) {
        int c = 0; here = k;
        for (int i = 0; i < na && !pr.err[0]; i++) {
            int name = g2(&here), cls = g2(&here), root = (int16_t)g2(&here), u; if (cls >= pr.ncls || name >= nstr) return "damaged file";
            if (!pass) { Obj *o = level[c++] = thing(cls, 0, K_ACTOR, NULL); if (!o || pr.nactor >= MAXACTOR) return "too many actors"; o->name = strs[name]->c; pr.actor[pr.nactor++] = o; int m = g2(&here); while (m--) { const uint8_t *p = here; int q = g2(&p), w = g2(&p); level[c++] = thing(q, w, K_PART, NULL); readpart(NULL, NULL, &u); } setvars(NULL); if (i == script) script_ = o; }
            else { Obj *o = level[c++]; const uint8_t *from = here; int m = from[0] | from[1] << 8; if (!readparts(o, cls, from, &level[c], root)) return pr.err; c += m; setvars(o); }
        }
    }
    here = readtunes(here); { const char *e = readshares(); if (e) return e; }
    for (int i = 0; i < pr.nactor; i++) { Actor *a = ACTOR(pr.actor[i]); for (int j = 0; a && j < a->nparts; j++) show_(a->part[j]); if (a && a->root) tellplace(a->root); if (a) a->dark = geti(a->o, ID("bHidden"), 0); }
    n = pr.nactor; for (int i = 0; i < n; i++) { Actor *a = ACTOR(pr.actor[i]); for (int j = 0; a && j < a->nparts; j++) childof(a->part[j], 0); }
    if (modes[0] >= 0) spawn(modes[0], NULL, NULL, NULL);
    boss = spawn(modes[2] >= 0 ? modes[2] : class_(ID("PlayerController")), NULL, NULL, NULL); float t[3] = { 0, start_[3], 0 }; memcpy(gaze, t, 12);
    for (int i = 0; i < pr.nactor && !player; i++) if (geti(pr.actor[i], ID("AutoPossessPlayer"), 0) == 1 && is_a(pr.actor[i], ID("Pawn"))) { player = pr.actor[i]; Actor *a = ACTOR(player); if (a && a->root) { float r[3]; where(a->root); apart((const float (*)[4])a->root->w, NULL, r, NULL); t[1] = r[1]; memcpy(gaze, t, 12); } }    /* it waits in the level */
    if (modes[1] >= 0 && !player) player = spawn(modes[1], start_, t, NULL);
    { if (player) { possess(boss, player); Actor *a = ACTOR(player); for (int i = 0; i < a->nparts; i++) light_(a->part[i]); } } view = player; for (int i = 0; i < pr.nactor; i++) if (pr.actor[i] == player) pr.player = i;
    if (modes[3] >= 0) hud = spawn(modes[3], NULL, NULL, NULL);
    n = pr.nactor; if (player) born(player); if (boss) born(boss); for (int i = 0; i < n; i++) if (pr.actor[i] != script_) born(pr.actor[i]);
    if (script_) born(script_);                                /* the level itself last: it finds everybody ready */
    Pad none_; memset(&none_, 0, sizeof none_); game_step(1 / 60.f, &none_); lookaround(); return pr.err[0] ? pr.err : NULL;
}
