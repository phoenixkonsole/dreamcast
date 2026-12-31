/* Who thinks for itself: behaviour trees of convert/minds.py, what somebody sees, how somebody goes to a place. Belongs to game.c. (c) 2026 Pascal Papara, GPL v3 */
enum { M_SELECTOR, M_SEQUENCE, M_PARALLEL, M_TASK, M_MOVE, M_WAIT, M_SUBTREE, M_OTHER, M_SOUND, M_TURN, M_SERVICE = 20, M_BLACK, M_COOL, M_LOOP, M_CONDITION, M_FLIP, M_LIMIT };
#include "ways.h"
enum { WORKS, WELL, BADLY };
typedef struct Mind Mind;
typedef struct { const uint8_t *vars; int16_t up, extra, cls; uint16_t key; uint8_t kind, op, stop, inverse; float a, b; } Thought;          /* a node of a tree */
typedef struct { Obj *o; float t; int16_t at, count; uint8_t on, end; double again; Mind *sub; } Doing;             /* the same for one who thinks */
struct Mind { Obj *who; const Thought *t; Doing *d; int n; uint8_t busy; Mind *next; };
typedef struct { Obj *pawn, *target, *proxy; float to[3], near, time, stuck, was[3], round, goal[3], age, way[TURNS][3]; uint8_t how, nway, at, state; } Walk;     /* state: 0 looks for a way, 1 has one, 2 one that ends before, 3 there is none */
static Obj *quester; static int asker;
static struct { const Thought *t; int n; } *trees; static int ntrees; static Mind *minds; static Walk walks[64]; static int nwalks;
static const uint8_t *readtrees(const uint8_t *p) {
    ntrees = g2(&p); trees = get((ntrees + 1) * sizeof *trees); if (!trees) return p;
    for (int i = 0; i < ntrees; i++) { int n = g2(&p); Thought *t = get((n + 1) * sizeof *t); if (!t) return p; trees[i].t = t; trees[i].n = n;
        for (int k = 0; k < n; k++, t++) { t->kind = *p++; t->up = (int16_t)g2(&p); t->extra = (int16_t)g2(&p); t->key = g2(&p); t->op = *p++; t->stop = *p++; t->inverse = *p++; t->a = gf(&p); t->b = gf(&p); t->cls = (int16_t)g2(&p); t->vars = p; const uint8_t *h = here; here = p; setvars(NULL); p = here; here = h; } }
    return p;
}
/* what somebody with a mind remembers */
static struct { Obj *of; int name; Val v; } notes_[512]; static int nnotes;
static Val *noted(Obj *o, int name) { for (int i = 0; i < nnotes; i++) if (notes_[i].of == o && notes_[i].name == name) return &notes_[i].v; return NULL; }
static void note(Obj *o, int name, Val v) { Val *q = noted(o, name); if (q) { give(q, v); return; } if (!o || nnotes == 512) { drop(&v); return; } notes_[nnotes].of = o; notes_[nnotes].name = name; notes_[nnotes++].v = v; }
static int held_(Obj *o, int name) { Val *v = noted(o, name); return v && v->t != T_NONE && !(v->t == T_OBJ && (!v->o || v->o->gone)); }
static Obj *mind(Obj *o) { if (!o) return NULL; if (o->kind == K_THOUGHT) return ((Mind *)o->thing)->who; if (is_a(o, ID("Pawn")) && geto(o, ID("Controller"))) o = geto(o, ID("Controller")); return o; }     /* the controller stands for its blackboard */
static Obj *pawnof(Obj *who) { return who ? geto(who, ID("Pawn")) : NULL; }

/* going somewhere: from corner to corner of the way that ways.h finds, and around what stands in it */
static void feetof(Actor *a, float *o) { place_(a->root, o); if (a->root->shape == S_PILL) o[2] -= a->root->dims[1] * a->root->size[2]; }
static void lookaround(void) {                          /* while loading: the ways between where the game begins and everybody who walks */
    float p[3], q[3]; int until = effort + 2000000; Actor *me = ACTOR(player); if (!me || !me->root) return; int asks_ = ntrees; for (int i = 0; i < nnat && !asks_; i++) asks_ = strstr(natname[i], "MoveTo") != NULL || strstr(natname[i], "FindPath") != NULL; if (!asks_) return; feetof(me, p);
    for (int i = 0; i < pr.nactor && effort < until; i++) { Actor *a = ACTOR(pr.actor[i]); if (!a || a == me || !a->walk || !a->root || a->flies) continue; feetof(a, q); likethat(a); if (seek(p, q)) seekon(1 << 30, until - effort); quest.on = 0; }
}
static void questions(void) {                           /* one after the other, a little with every picture */
    if (quester) {
        int i = 0; while (i < nwalks && walks[i].pawn != quester) i++; if (i == nwalks) { quest.on = 0; quester = NULL; } else {
        int k = seekon(1 << 30, 1600); if (!k) return; Walk *w = &walks[i]; w->nway = route(w->way, TURNS, w->how > 0); w->at = 0; w->state = k; w->age = 0; quester = NULL; return; }
    }
    for (int j = 0; j < nwalks; j++) { int i = (asker + j) % nwalks; Walk *w = &walks[i]; Actor *a = ACTOR(w->pawn), *b = w->target ? ACTOR(w->target) : NULL; if (w->state || !a) continue; float p[3], q[3]; feetof(a, p); if (b) feetof(b, q); else memcpy(q, w->to, 12); memcpy(w->goal, q, 12); likethat(a); asker = i + 1; if (seek(p, q)) quester = w->pawn; else { w->state = 3; w->age = 0; } return; }
}
static void arrived(int i, int result) {
    Walk w = walks[i]; walks[i] = walks[--nwalks]; Obj *who = w.pawn && !w.pawn->gone ? geto(w.pawn, ID("Controller")) : NULL; Val v[2] = { whole(0), whole(result) };
    if (w.proxy) { Val x = whole(result); tell(w.proxy, result ? ID("OnFail") : ID("OnSuccess"), &x, 1); w.proxy->begun = 0; } if (who) { happen(who, ID("OnMoveCompleted"), v, 2); Val x[2] = { v[0], whole(result) }; tell(who, ID("ReceiveMoveCompleted"), x, 2); }
}
static float radius_(Obj *o) { Actor *a = ACTOR(o); return a && a->root && a->root->shape == S_PILL ? a->root->dims[0] * a->root->size[0] : 0; }
static void walkto(Obj *pawn, const float *to, Obj *target, float near, Obj *proxy) {
    for (int i = nwalks; i--;) if (walks[i].pawn == pawn) arrived(i, 3); if (nwalks == 64 || !ACTOR(pawn)) return; Walk *w = &walks[nwalks++]; memset(w, 0, sizeof *w); w->pawn = pawn; w->target = target; w->proxy = proxy; w->near = near < 0 ? 0 : near; if (to) memcpy(w->to, to, 12); place_(ACTOR(pawn)->root, w->was);
}
static int going(Obj *pawn) { for (int i = 0; i < nwalks; i++) if (walks[i].pawn == pawn) return 1; return 0; }
static void walksteps(float dt) {
    questions();
    for (int i = nwalks; i--;) {
        if (i >= nwalks) continue; Walk *w = &walks[i]; Actor *a = ACTOR(w->pawn), *b = w->target ? ACTOR(w->target) : NULL; if (!a || (w->target && !b)) { arrived(i, 5); continue; }
        float p[3], q[3]; place_(a->root, p); if (b) place_(b->root, q); else memcpy(q, w->to, 12); float d[3] = { q[0] - p[0], q[1] - p[1], 0 }, l = sqrtf(d[0] * d[0] + d[1] * d[1]), near = w->near + radius_(w->pawn) + (b ? radius_(w->target) : 0);
        if (l <= near && (!b || fabsf(q[2] - p[2]) < 250)) { arrived(i, 0); continue; } w->time += dt; w->age += dt;
        if (w->state && w->age > .8f) { float e[3]; if (b) feetof(b, e); else memcpy(e, w->goal, 12); for (int k = 0; k < 3; k++) e[k] -= w->goal[k]; if (dot3(e, e) > 150 * 150 || (w->state == 3 && w->age > 3)) w->state = 0; }      /* who is followed has moved on */
        while (w->at < w->nway) { float *c = w->way[w->at], x = c[0] - p[0], y = c[1] - p[1]; if (x * x + y * y > (w->at + 1 < w->nway || w->state == 2 ? 30 * 30 : 45 * 45)) { d[0] = x; d[1] = y; l = sqrtf(x * x + y * y); break; } w->at++; }
        if (!w->state && !w->nway && w->time < .6f) continue; if (w->nway == TURNS && w->at == w->nway) { w->state = w->nway = 0; continue; } if (w->state == 2 && w->at == w->nway) { arrived(i, 0); continue; } w->stuck += dt; if (w->stuck > .5f) { float e[2] = { p[0] - w->was[0], p[1] - w->was[1] }; int slow_ = e[0] * e[0] + e[1] * e[1] < 30 * 30; memcpy(w->was, p, 12); w->stuck = 0; if (slow_) { w->how++; if (w->how % 2) w->state = 0; w->round = (w->how & 1 ? 1 : -1) * (.8f + .25f * (w->how / 2)); } else w->round *= .6f; }
        if (w->how > 24 || w->time > 60 || l < 1) { arrived(i, 1); continue; } float s, c; both(w->round * 180 / PI, &s, &c); a->push[0] += (d[0] * c - d[1] * s) / l; a->push[1] += (d[0] * s + d[1] * c) / l; a->rest = 0;
        Obj *who = geto(w->pawn, ID("Controller")); if (who && who != boss) { float t[3] = { 0, atan2f(d[1], d[0]) * 180 / PI, 0 }; set(who, ID("ControlRotation"), rot(t)); }
    }
}
/* what is seen: only the player is looked for */
static void look_(void) {
    if (!player || player->gone || frame_ % 8) return; float q[3]; place_(ACTOR(player)->root, q);
    for (int i = 0; i < pr.nactor; i++) {
        Obj *o = pr.actor[i]; Actor *a = ACTOR(o); if (!a || !a->ready || o == boss || o == player) continue;
        for (int j = 0; j < a->nparts && !o->gone; j++) {
            Piece *p = a->part[j]; if (p->scene || p->dims[0] <= 0 || p->o->gone) continue; int feels = is_a(p->o, ID("PawnSensingComponent")); if (!feels && !is_a(p->o, ID("AIPerceptionComponent"))) continue; Obj *body = is_a(o, ID("Controller")) ? pawnof(o) : o; Actor *b = ACTOR(body); if (!b) continue;
            float e[3], m[3][4], one[3] = { 1, 1, 1 }; place_(b->root, e); e[2] += getf(body, ID("BaseEyeHeight"), 64); float d[3] = { q[0] - e[0], q[1] - e[1], q[2] - e[2] }, l = sqrtf(dot3(d, d)); int was = p->calm; turned(b->root->turn, m, one); float ahead = (m[0][0] * d[0] + m[1][0] * d[1]) / fmaxf(sqrtf(d[0] * d[0] + d[1] * d[1]), 1), s, c; both(p->dims[2] > 180 ? 180 : p->dims[2], &s, &c);
            int sees = l < p->dims[was ? 1 : 0] && ahead >= c; if (sees) { Hit h; ray(e, q, 3, 1, b, &h); sees = !h.hit || (h.part && h.part->a->o == player); }
            if (feels) { if (sees) { Val v = obj(player); tell(p->o, ID("OnSeePawn"), &v, 1); } continue; }
            if (sees == was) continue; p->calm = sees; Val v[2] = { obj(player), make(ID("AIStimulus")) }; put(&v[1], ID("bSuccessfullySensed"), yes(sees)); put(&v[1], ID("StimulusLocation"), vec(q)); put(&v[1], ID("ReceiverLocation"), vec(e)); Val list = zero(T_ARR), *z; Arr *x = arr(&list); if (x && (z = room(x))) *z = v[0];
            tell(p->o, ID("OnPerceptionUpdated"), &list, 1); tell(p->o, ID("OnTargetPerceptionUpdated"), v, 2); drop(&v[1]); drop(&list);
        }
    }
}

/* the trees. Every step begins at the top; who is at work stays at work until it ends or a condition says no */
static int asks(Mind *m, int i, int name, int plain, Val *more, int n, Val *r) {  /* the function with the controller and the pawn, or the older one with the owner */
    Obj *o = m->d[i].o; if (!o) return 0; Val v[3] = { obj(m->who), obj(pawnof(m->who)) }, w[2] = { obj(m->who) }; if (n) { v[2] = *more; w[1] = *more; } int f = event(o, name, v, 2 + n, r); if (!f && plain >= 0) f = event(o, plain, w, 1 + n, r); if (pr.err[0]) { printf("PR in %s: %s\n", o->name, pr.err); pr.err[0] = 0; pr.warnings++; } return f;
}
static int allowed(Mind *m, int i, int inside) {                 /* what the conditions of a node say */
    for (int k = i + 1; k < m->n && m->t[k].up >= i; k++) {
        const Thought *t = &m->t[k]; Doing *d = &m->d[k]; if (t->up != i) continue; int yes_ = 1;
        if (t->kind == M_BLACK) { Val *v = noted(m->who, t->key); if (v && (v->t == T_INT || v->t == T_FLOAT)) { float x = v->t == T_INT ? v->i : v->f, y = t->a; yes_ = t->op == 0 ? x == y : t->op == 1 ? x != y : t->op == 2 ? x < y : t->op == 3 ? x <= y : t->op == 4 ? x > y : x >= y; } else { int k_ = held_(m->who, t->key); if (v && v->t == T_BOOL) k_ = v->i; yes_ = t->op == 1 ? !k_ : k_; } }
        else if (t->kind == M_COOL) { if (!inside) yes_ = pr.time >= d->again; } else if (t->kind == M_LIMIT) { if (inside) yes_ = d->t < t->a; }
        else if (t->kind == M_CONDITION) { Val r = zero(T_NONE); if (asks(m, k, ID("PerformConditionCheckAI"), ID("PerformConditionCheck"), NULL, 0, &r)) yes_ = r.i; drop(&r); } else continue;
        if (t->inverse) yes_ = !yes_; if (!yes_) return 0;
    }
    return 1;
}
static void halt(Mind *m, int i, int cut) {                    /* it is over, by itself or cut off */
    Doing *d = &m->d[i]; if (!d->on) return; d->on = 0; Obj *pawn = pawnof(m->who); const Thought *t = &m->t[i];
    for (int k = i + 1; k < m->n && m->t[k].up >= i; k++) { if (m->t[k].up != i) continue; if (m->t[k].kind < M_SERVICE) halt(m, k, cut); else { if (m->t[k].kind == M_COOL) m->d[k].again = pr.time + m->t[k].a; if (m->t[k].kind == M_SERVICE && m->d[k].on) { m->d[k].on = 0; asks(m, k, ID("ReceiveDeactivationAI"), ID("ReceiveDeactivation"), NULL, 0, NULL); } } }
    if (!cut) return; if (t->kind == M_MOVE) { for (int k = nwalks; k--;) if (walks[k].pawn == pawn) arrived(k, 3); } else if (t->kind == M_TASK) { asks(m, i, ID("ReceiveAbortAI"), ID("ReceiveAbort"), NULL, 0, NULL); if (d->o) for (int k = nwait; k--;) if (waits[k].o == d->o) waits[k] = waits[--nwait]; } else if (t->kind == M_SUBTREE && d->sub) halt(d->sub, 0, 1);
}
static Mind *think(Obj *who, int tree) {
    if (tree < 0 || tree >= ntrees || !trees[tree].n) return NULL; Mind *m = get(sizeof *m); if (!m) return NULL; m->who = who; m->t = trees[tree].t; m->n = trees[tree].n; if (!(m->d = get(m->n * sizeof *m->d))) return NULL;
    for (int i = 0; i < m->n; i++) if (m->t[i].cls >= 0) { Obj *o = m->d[i].o = thing(m->t[i].cls, pr.cls[m->t[i].cls].name, K_THOUGHT, m); if (!o) return NULL; const uint8_t *h = here; here = m->t[i].vars; setvars(o); here = h; }
    return m;
}
static int work(Mind *m, int i, float dt) {
    const Thought *t = &m->t[i]; Doing *d = &m->d[i]; Obj *pawn = pawnof(m->who); int fresh = !d->on; if (fresh) { d->on = 1; d->at = -1; d->end = 0; d->t = 0; } else d->t += dt; int r = WORKS;
    for (int k = i + 1; k < m->n && m->t[k].up >= i; k++) { if (m->t[k].up != i || m->t[k].kind < M_SERVICE) continue; Doing *e = &m->d[k]; e->t = fresh ? 0 : e->t + dt; if (fresh && m->t[k].kind == M_LOOP) e->count = 0;
        if (m->t[k].kind == M_SERVICE) { if (fresh) { e->on = 1; e->again = 0; asks(m, k, ID("ReceiveActivationAI"), ID("ReceiveActivation"), NULL, 0, NULL); } if (pr.time >= e->again) { Val v = num(m->t[k].a); e->again = pr.time + m->t[k].a + (chance() * 2 - 1) * m->t[k].b; asks(m, k, ID("ReceiveTickAI"), ID("ReceiveTick"), &v, 1, NULL); } } }
    if (t->kind <= M_PARALLEL) {
        int good = t->kind == M_SELECTOR ? WELL : BADLY; r = good == WELL ? BADLY : WELL;     /* if nobody ends it before */
        for (int k = i + 1; k < m->n && m->t[k].up >= i; k++) {
            if (m->t[k].up != i || m->t[k].kind >= M_SERVICE) continue; int now_ = d->at == k; if (k < d->at) { int back = 0; for (int q = k + 1; q < m->n && m->t[q].up >= k; q++) back |= m->t[q].up == k && m->t[q].kind >= M_SERVICE && m->t[q].stop & 2; if (!back || t->kind != M_SELECTOR || !allowed(m, k, 0)) continue; halt(m, d->at, 1); }
            if (!allowed(m, k, now_)) { if (!now_) { if (t->kind != M_SELECTOR) { r = BADLY; break; } continue; } int own = 0; for (int q = k + 1; q < m->n && m->t[q].up >= k; q++) own |= m->t[q].up == k && (m->t[q].stop & 1 || m->t[q].kind == M_LIMIT); if (own) { halt(m, k, 1); d->at = k; if (t->kind != M_SELECTOR) { r = BADLY; break; } continue; } }
            int x; for (int again = 0;; again++) { d->at = k; x = work(m, k, again ? 0 : dt); if (x == WORKS) break; halt(m, k, 0); int more = 0; for (int q = k + 1; q < m->n && m->t[q].up >= k; q++) if (m->t[q].up == k) { if (m->t[q].kind == M_LOOP && x == WELL && (m->t[q].a < 0 || ++m->d[q].count < m->t[q].a)) more = 1; if (m->t[q].kind == M_FLIP) x = WELL; } if (!more) break; if (again) { x = WORKS; break; } }
            if (t->kind == M_PARALLEL) { r = x; continue; } if (x == WORKS || x == good) { r = x; break; }
        }
    } else if (t->kind == M_TASK) {
        if (fresh) { if (!asks(m, i, ID("ReceiveExecuteAI"), ID("ReceiveExecute"), NULL, 0, NULL)) d->end = BADLY; } else if (!d->end) { Val v = num(dt); asks(m, i, ID("ReceiveTickAI"), ID("ReceiveTick"), &v, 1, NULL); } r = d->end;
    } else if (t->kind == M_WAIT) { if (fresh) d->again = pr.time + t->a + (chance() * 2 - 1) * t->b; r = pr.time >= d->again ? WELL : WORKS; }
    else if (t->kind == M_MOVE) {
        if (fresh) { Val *v = noted(m->who, t->key); if (!v || !pawn || (v->t != T_VEC && !(v->t == T_OBJ && ACTOR(v->o)))) return BADLY; walkto(pawn, v->t == T_VEC ? v->v : NULL, v->t == T_OBJ ? v->o : NULL, t->a, NULL); } else if (!going(pawn)) { float p[3], q[3]; Val *v = noted(m->who, t->key); r = BADLY; if (v && ACTOR(pawn)) { place_(ACTOR(pawn)->root, p); if (v->t == T_OBJ && ACTOR(v->o)) place_(ACTOR(v->o)->root, q); else memcpy(q, v->v, 12); float x = q[0] - p[0], y = q[1] - p[1], w = t->a + 150; if (x * x + y * y < w * w) r = WELL; } }
    } else if (t->kind == M_SUBTREE) { if (!d->sub) d->sub = think(m->who, t->extra); r = d->sub ? work(d->sub, 0, dt) : BADLY; if (r && d->sub) halt(d->sub, 0, 0); }
    else if (t->kind == M_SOUND) { if (game.sound && t->extra >= 0) game.sound(t->extra, 1); r = WELL; }
    else if (t->kind == M_TURN) { Val *v = noted(m->who, t->key); Actor *a = ACTOR(pawn); if (!v || !a) return BADLY; float p[3], q[3]; place_(a->root, p); if (v->t == T_OBJ && ACTOR(v->o)) place_(ACTOR(v->o)->root, q); else memcpy(q, v->v, 12); float to[3] = { 0, atan2f(q[1] - p[1], q[0] - p[0]) * 180 / PI, 0 }; a->root->turn[1] = toward(a->root->turn[1], to[1], 360 * dt); set(m->who, ID("ControlRotation"), rot(to)); tellplace(a->root); r = fabsf(level_(a->root->turn[1] - to[1])) <= t->a ? WELL : WORKS; }
    else r = WELL;
    return r;
}
static void thinking(float dt) {
    look_(); for (Mind *m = minds; m; m = m->next) { if (!m->who || m->who->gone || !m->busy) continue; Obj *p = pawnof(m->who); if (!p) continue; if (work(m, 0, dt)) halt(m, 0, 0); }
    walksteps(dt); if (!(frame_ & 255)) for (int i = nnotes; i--;) if (notes_[i].of->gone) { drop(&notes_[i].v); notes_[i] = notes_[--nnotes]; }
}
/* what the games ask for */
#define NOTE(k) G(SetValueAs##k, 2) note(mind(me), a[0]->i, copy(a[1])); } G(GetValueAs##k, 1) Val *v = noted(mind(me), a[0]->i); if (v) *r = copy(v); } \
    G(SetBlackboardValueAs##k, 3) Val *q = part(a[1], ID("SelectedKeyName")); if (q) note(mind(a[0]->o), q->i, copy(a[2])); } G(GetBlackboardValueAs##k, 2) Val *q = part(a[1], ID("SelectedKeyName")), *v = q ? noted(mind(a[0]->o), q->i) : NULL; if (v) *r = copy(v); }
NOTE(Vector) NOTE(Object) NOTE(Bool) NOTE(Float) NOTE(Int) NOTE(Enum) NOTE(Name) NOTE(Rotator) NOTE(String) NOTE(Class)
G(GetBlackboardValueAsActor, 2) Val *q = part(a[1], ID("SelectedKeyName")), *v = q ? noted(mind(a[0]->o), q->i) : NULL; OBJ(v && v->t == T_OBJ && v->o && !v->o->gone ? v->o : NULL) }
G(ClearBlackboardValue, 2) Val *q = part(a[1], ID("SelectedKeyName")); if (q) note(mind(a[0]->o), q->i, zero(T_NONE)); } G(ClearValue, 1) note(mind(me), a[0]->i, zero(T_NONE)); } G(IsVectorValueSet, 1) BOOL(held_(mind(me), a[0]->i)) }
G(GetBlackboard, 0) OBJ(mind(n ? a[0]->o : me)) } G(UseBlackboard, 1) if (n > 1) give(a[1], obj(me)); Obj *p = pawnof(me); if (p && !noted(me, ID("SelfActor"))) note(me, ID("SelfActor"), obj(p)); BOOL(1) }
G(RunBehaviorTree, 1) for (Mind *m = minds; m; m = m->next) if (m->who == me) m->busy = 0; const Obj *o = a[0]->t == T_OBJ ? a[0]->o : NULL; int k = o && o->thing && o->kind == K_ASSET && ((typeof(*things) *)o->thing)->what == 3 ? ((typeof(*things) *)o->thing)->i : -1; Obj *p = pawnof(me); if (p && !noted(me, ID("SelfActor"))) note(me, ID("SelfActor"), obj(p)); Mind *m = me ? think(me, k) : NULL; if (m) { m->busy = 1; m->next = minds; minds = m; } BOOL(m != NULL) }
G(FinishExecute, 1) if (!me || me->kind != K_THOUGHT) return; Mind *m = me->thing; for (int i = 0; i < m->n; i++) if (m->d[i].o == me && m->d[i].on) m->d[i].end = a[0]->i ? WELL : BADLY; } G(FinishAbort, 0) }
G(StopLogic, 0) Obj *o = mind(me); for (Mind *m = minds; m; m = m->next) if (m->who == o && m->busy) { halt(m, 0, 1); m->busy = 0; } } G(RestartLogic, 0) Obj *o = mind(me); for (Mind *m = minds; m; m = m->next) if (m->who == o) { m->busy = 1; break; } }
G(CreateMoveToProxyObject, 4) static Obj *pool[64]; static int npool; Obj *o = NULL, *p = a[1]->o; OBJ(NULL) if (!ACTOR(p)) return; for (int i = nwalks; i--;) if (walks[i].pawn == p) arrived(i, 3); for (int i = 0; i < npool; i++) if (!pool[i]->begun) o = pool[i]; if (!o) { o = thing(class_(ID("AIAsyncTaskBlueprintProxy")), ID("AIAsyncTaskBlueprintProxy"), K_ASSET, NULL); if (!o) return; if (npool < 64) pool[npool++] = o; }
    o->begun = 1; Val none_ = zero(T_ARR); none_.a = NULL; Val *l = var(o, ID("OnSuccess")); if (l) assign(l, &none_); if ((l = var(o, ID("OnFail")))) assign(l, &none_); walkto(p, a[2]->v, a[3]->t == T_OBJ && a[3]->o && !a[3]->o->gone ? a[3]->o : NULL, n > 4 ? F(4) : 5, o); OBJ(o) }
G(MoveToActor, 1) Obj *p = pawnof(me); r->t = T_INT; r->i = 0; if (p && a[0]->o) { walkto(p, NULL, a[0]->o, n > 1 ? F(1) : -1, NULL); r->i = 2; } } G(MoveToLocation, 1) Obj *p = pawnof(me); r->t = T_INT; r->i = 0; if (p) { walkto(p, a[0]->v, NULL, n > 1 ? F(1) : -1, NULL); r->i = 2; } }
G(SimpleMoveToActor, 2) Obj *p = pawnof(a[0]->o); if (p && a[1]->o) walkto(p, NULL, a[1]->o, 0, NULL); } G(SimpleMoveToLocation, 2) Obj *p = pawnof(a[0]->o); if (p) walkto(p, a[1]->v, NULL, 0, NULL); } G(StopMovement, 0) Obj *p = pawnof(me); for (int i = nwalks; i--;) if (walks[i].pawn == p) arrived(i, 3); }
static void seen_by(Obj *me, Val *to) { Piece *p = PART(me); Val list = zero(T_ARR), *z; Arr *x = arr(&list); if (p && p->calm && x && (z = room(x))) *z = obj(player); give(to, list); }
G(GetCurrentlyPerceivedActors, 2) seen_by(me, a[1]); } G(GetPerceivedActors, 2) seen_by(me, a[1]); } G(GetKnownPerceivedActors, 2) seen_by(me, a[1]); } G(GetPerceivedHostileActors, 1) seen_by(me, a[0]); }
/* a place nearby that one can walk to */
static int spot_(const float *from, float far, float *o) {
    for (int i = 0; i < 6; i++) {
        float s, c, l = sqrtf(chance()) * far; both(chance() * 360, &s, &c); float p[3] = { from[0], from[1], from[2] - 60 }, q[3] = { from[0] + c * l, from[1] + s * l, from[2] - 60 }; if (quester) quest.on = 0; if (quester) { for (int k = 0; k < nwalks; k++) if (walks[k].pawn == quester) walks[k].state = 0; quester = NULL; }
        if (!seek(p, q)) continue; int k = seekon(700, 12000); quest.on = 0; if (!k) k = 2; if (k == 1 || (i > 2 && quest.best != quest.from)) { spotpos(quest.best, o); return 1; }
    }
    memcpy(o, from, 12); return 0;
}
G(GetRandomReachablePointInRadius, 4) float o[3]; int k = spot_(a[1]->v, F(3), o); give(a[2], vec(o)); BOOL(k) } G(K2_GetRandomReachablePointInRadius, 4) float o[3]; int k = spot_(a[1]->v, F(3), o); give(a[2], vec(o)); BOOL(k) } G(K2_GetRandomPointInNavigableRadius, 4) float o[3]; int k = spot_(a[1]->v, F(3), o); give(a[2], vec(o)); BOOL(k) } G(GetRandomPointInNavigableRadius, 3) float o[3]; spot_(a[1]->v, F(2), o); VEC3(o) }
