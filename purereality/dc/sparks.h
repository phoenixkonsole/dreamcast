/* Particles, and pictures that lie on walls and floors. The tables come from convert/sparks.py. Belongs to game.c. (c) 2026 Pascal Papara, GPL v3 */
enum { WORLD_ = 1, ALONG_ = 2, WIDE_ = 4, ANY_ = 8, FLIES = 260, SOURCES = 40, KINDS_ = 8 };
typedef struct {
    int32_t material, flags, cols, rows, nburst, loops; float duration, delay, rate, burst[4][3];
    float life[2], size[2][2], turn[2], spin[2], vel[2][3], out[2], push[2][3], colour[2][4], from[2][3], ball, drag, grow[8][2], fade[8][4], sheet[8];
} Emitter;
typedef struct { uint8_t n; const uint8_t *e; } Effect;
typedef struct { Piece *p; int effect; float age, due[KINDS_], at[3]; uint8_t on, alone, burst[KINDS_], again; } Source;      /* alone: made by a function of the engine, goes away by itself */
typedef struct { const Emitter *e; Source *of; float at[3], vel[3], push[3], size[2], life, age, turn, spin, colour[4], big; uint8_t first; } Fly;
static Effect *effects; static int neffects; static Emitter *emitters_; static Source sources[SOURCES]; static Fly flies_[FLIES]; static int nflies; static Obj *home_;
static uint32_t dice_ = 12345; static float throw_(float a, float b) { dice_ = dice_ * 1664525 + 1013904223; return a + (b - a) * ((dice_ >> 8) * (1 / 16777216.f)); }
static const uint8_t *readeffects(const uint8_t *k) {
    neffects = g2(&k); effects = get((neffects + 1) * sizeof *effects); if (!effects) return k; const uint8_t *q = k; int all_ = 0; for (int i = 0; i < neffects; i++) { int n = *q++; q += n * sizeof(Emitter); all_ += n; } emitters_ = get((all_ + 1) * sizeof(Emitter)); if (!emitters_) return q;
    all_ = 0; for (int i = 0; i < neffects; i++) { effects[i].n = *k++; effects[i].e = (const uint8_t *)&emitters_[all_]; memcpy(&emitters_[all_], k, effects[i].n * sizeof(Emitter)); k += effects[i].n * sizeof(Emitter); all_ += effects[i].n; } return k;
}
static int effectof(const Val *v) { typeof(things) t = v && v->t == T_OBJ && v->o && v->o->kind == K_ASSET ? v->o->thing : NULL; return t && t->what == 6 && t->i >= 0 && t->i < neffects ? t->i : -1; }
static void quench(Piece *p) { for (int i = 0; i < SOURCES; i++) if (sources[i].p == p) { for (int k = 0; k < nflies; k++) if (flies_[k].of == &sources[i]) { if (flies_[k].e->flags & WORLD_) flies_[k].of = NULL; else flies_[k--] = flies_[--nflies]; } memset(&sources[i], 0, sizeof sources[i]); } }
static Source *sourceof(Piece *p) { for (int i = 0; i < SOURCES; i++) if (sources[i].p == p) return &sources[i]; return NULL; }
static Source *kindle(Piece *p, int effect) {            /* begins to burn, or begins again */
    if (effect < 0 || !effects[effect].n) return NULL; Source *s = sourceof(p); if (!s) for (int i = 0; i < SOURCES && !s; i++) if (!sources[i].p) s = &sources[i]; if (!s) return NULL;
    s->p = p; s->effect = effect; s->age = 0; s->on = 1; memset(s->due, 0, sizeof s->due); memset(s->burst, 0, sizeof s->burst); return s;
}
static void fly(Source *s, const Emitter *e, float big) {
    Fly *f; if (nflies == FLIES) { f = &flies_[(dice_ >> 9) % FLIES]; } else f = &flies_[nflies++];
    memset(f, 0, sizeof *f); f->e = e; f->of = s; f->life = fmaxf(throw_(e->life[0], e->life[1]), .02f); f->turn = throw_(e->turn[0], e->turn[1]); f->spin = throw_(e->spin[0], e->spin[1]); f->big = 1; if (e->flags & ANY_) f->first = (int)throw_(0, e->cols * e->rows);
    float k = throw_(0, 1), o[3], l; f->size[0] = fabsf(e->size[0][0] + (e->size[1][0] - e->size[0][0]) * k); f->size[1] = e->flags & WIDE_ ? fabsf(e->size[0][1] + (e->size[1][1] - e->size[0][1]) * k) : f->size[0]; k = throw_(0, 1); for (int i = 0; i < 4; i++) f->colour[i] = e->colour[0][i] + (e->colour[1][i] - e->colour[0][i]) * k;
    for (int i = 0; i < 3; i++) { o[i] = throw_(-1, 1); f->vel[i] = throw_(e->vel[0][i], e->vel[1][i]); f->push[i] = throw_(e->push[0][i], e->push[1][i]); } l = 1 / fmaxf(sqrtf(dot3(o, o)), .01f); k = e->ball * throw_(.3f, 1); float r = throw_(e->out[0], e->out[1]);
    for (int i = 0; i < 3; i++) { o[i] *= l; f->at[i] = throw_(e->from[0][i], e->from[1][i]) + o[i] * k; f->vel[i] += o[i] * r; }
    if (e->flags & WORLD_) { const float (*m)[4] = (const float (*)[4])s->p->w; float v[3]; memcpy(v, f->vel, 12); through(f->at, m, f->at); for (int i = 0; i < 3; i++) f->vel[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2]; f->big = big; for (int i = 0; i < 3; i++) f->push[i] *= big; }
}
static void burn(float dt) {
    for (int i = 0; i < SOURCES; i++) {
        Source *s = &sources[i]; if (!s->p) continue; if (s->p->o->gone) { quench(s->p); continue; } const Effect *x = &effects[s->effect]; const Emitter *e = (const Emitter *)x->e; int busy = 0; where(s->p); const float (*m)[4] = (const float (*)[4])s->p->w;
        float d[3] = { m[0][3] - game.eye[0], m[1][3] - game.eye[1], m[2][3] - game.eye[2] }, away = dot3(d, d), big = sqrtf((m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0])), was = s->age; s->age += dt; int seen = away < 4000.f * 4000 && !s->p->dark && !s->p->a->dark; float less = away > 1500.f * 1500 ? .5f : 1;
        for (int j = 0; j < x->n && s->on; j++, e++) {
            float t = s->age - e->delay, long_ = fmaxf(e->duration, .01f), before_ = was - e->delay; if (t < 0) { busy = 1; continue; } if (e->loops && t > long_ * e->loops) continue; busy = 1; int turn = (int)(t / long_); t -= turn * long_; before_ -= turn * long_; if (!seen) continue;
            s->due[j] += e->rate * less * dt; if (s->due[j] > 12) s->due[j] = 12; for (; s->due[j] >= 1; s->due[j]--) fly(s, e, big);
            for (int b = 0; b < e->nburst && b < 4; b++) if (e->burst[b][0] <= t && (e->burst[b][0] > before_ || (before_ <= 0 && e->burst[b][0] <= 0 && (!turn || before_ < 0 || was == 0) && (before_ < 0 || was == 0)))) { int n = (int)(throw_(e->burst[b][1], e->burst[b][2] + .99f) * less + .5f); if (n > 40) n = 40; while (n-- > 0) fly(s, e, big); }
        }
        if (!busy || !s->on) { int left = 0; for (int k = 0; k < nflies && !left; k++) left = flies_[k].of == s; if (!left && s->alone) { Piece *p = s->p; unpart(p); quench(p); } else if (!busy) s->on = 0; }
    }
    for (int i = 0; i < nflies; i++) {
        Fly *f = &flies_[i]; f->age += dt; if (f->age >= f->life) { flies_[i--] = flies_[--nflies]; continue; } float slow_ = f->e->drag > 0 ? fmaxf(0, 1 - f->e->drag * dt) : 1;
        for (int k = 0; k < 3; k++) { f->vel[k] = (f->vel[k] + f->push[k] * dt) * slow_; f->at[k] += f->vel[k] * dt; } f->turn += f->spin * dt;
    }
}
static const Spark *sparks_shown(int *n) {
    static Spark all_[FLIES]; int m = 0; for (int i = 0; i < nflies; i++) {
        const Fly *f = &flies_[i]; const Emitter *e = f->e; Spark *q = &all_[m]; float x = f->age / f->life * 7, k; int j = (int)x; if (j > 6) j = 6; k = x - j; float big = f->big; memcpy(q->at, f->at, 12); memcpy(q->along, f->vel, 12);
        if (!(e->flags & WORLD_)) { if (!f->of || !f->of->p || f->of->p->dark) continue; const float (*w)[4] = (const float (*)[4])f->of->p->w; through(q->at, w, q->at); for (int a = 0; a < 3; a++) q->along[a] = w[a][0] * f->vel[0] + w[a][1] * f->vel[1] + w[a][2] * f->vel[2]; big = sqrtf(w[0][0] * w[0][0] + w[1][0] * w[1][0] + w[2][0] * w[2][0]); }
        q->lies = (e->flags & ALONG_) != 0; q->turn = f->turn * (PI / 180); q->wide = f->size[0] * big * (e->grow[j][0] + (e->grow[j + 1][0] - e->grow[j][0]) * k) / 2; q->high = f->size[1] * big * (e->grow[j][1] + (e->grow[j + 1][1] - e->grow[j][1]) * k) / 2; if (fabsf(q->wide) < .05f || fabsf(q->high) < .05f) continue;
        uint32_t c = 0; for (int a = 0; a < 4; a++) { float v = f->colour[a] * (e->fade[j][a] + (e->fade[j + 1][a] - e->fade[j][a]) * k); v = v <= 0 ? 0 : v >= 1 ? 1 : a < 3 ? sqrtf(v) : v; c |= (uint32_t)(v * 255) << (a == 3 ? 24 : 16 - 8 * a); } if (c >> 24 < 4) continue; q->colour = c; q->material = e->material;
        int p = e->flags & ANY_ ? f->first : (int)(e->sheet[j] + (e->sheet[j + 1] - e->sheet[j]) * k), all = e->cols * e->rows; p = p < 0 ? 0 : p >= all ? all - 1 : p; float u = 1.f / e->cols, v = 1.f / e->rows; q->uv[0] = p % e->cols * u; q->uv[1] = p / e->cols * v; q->uv[2] = q->uv[0] + u; q->uv[3] = q->uv[1] + v; m++;
    } *n = m; return all_;
}
/* ---- what lies on something */
enum { MARKS = 96 };
static Mark marks_[MARKS]; static Piece *markof[MARKS]; static float markend[MARKS]; static int nmarks, oldest;
static int markmaterial(const Val *v) { typeof(things) t = v && v->t == T_OBJ && v->o && v->o->kind == K_ASSET ? v->o->thing : NULL; return t && t->what == 7 ? t->i : -1; }
static int lay_(int material, const float (*m)[4], const float *half, float lasts, Piece *of) {    /* m: its x axis goes into the surface */
    if (material < 0) return -1; float a[3][3], l[3]; for (int j = 0; j < 3; j++) { for (int i = 0; i < 3; i++) a[j][i] = m[i][j]; l[j] = sqrtf(dot3(a[j], a[j])); for (int i = 0; i < 3; i++) a[j][i] /= fmaxf(l[j], 1e-6f); }
    float deep_ = fmaxf(half[0] * l[0], 12), at[3] = { m[0][3], m[1][3], m[2][3] }, p[3], q[3]; Hit h, g; memset(&h, 0, sizeof h); fixed_ = 1;
    for (int turn = 0; turn < 2 && !h.hit; turn++) { float s = turn ? -1 : 1; for (int k = 0; k < 3; k++) { p[k] = at[k] - a[0][k] * deep_ * s; q[k] = at[k] + a[0][k] * deep_ * s; } ray(p, q, 2, 1, NULL, &h); }
    fixed_ = 0; if (!h.hit) return -1; float n[3]; memcpy(n, h.n, 12);
    int i = -1; for (int k = 0; k < nmarks && i < 0; k++) if (marks_[k].material < 0) i = k; if (i < 0) { if (nmarks < MARKS) i = nmarks++; else { i = oldest; oldest = (oldest + 1) % MARKS; } } Mark *w = &marks_[i];
    float mid[3]; for (int k = 0; k < 3; k++) mid[k] = h.at[k] + n[k] * .6f; float side[2][3]; for (int j = 0; j < 2; j++) { float d = dot3(a[j + 1], n); for (int k = 0; k < 3; k++) side[j][k] = (a[j + 1][k] - n[k] * d) * half[j + 1] * l[j + 1]; }
    fixed_ = 1; for (int c = 0; c < 4; c++) {           /* nothing hangs over an edge */
        float far = 1; for (int tries = 0; tries < 3; tries++, far *= .6f) { for (int k = 0; k < 3; k++) w->at[c][k] = mid[k] + (side[0][k] * (c & 1 ? 1 : -1) + side[1][k] * (c & 2 ? -1 : 1)) * far; for (int k = 0; k < 3; k++) { p[k] = w->at[c][k] + n[k] * 4; q[k] = w->at[c][k] - n[k] * 5; } ray(p, q, 2, 1, NULL, &g); if (g.hit) break; }
    } fixed_ = 0;
    w->material = material; w->colour = 0xffffffff; w->reach = sqrtf(dot3(side[0], side[0]) + dot3(side[1], side[1])); memcpy(w->mid, mid, 12); memcpy(w->n, n, 12); markof[i] = of; markend[i] = lasts > 0 ? (float)pr.time + lasts : 0; return i;
}
/* components that are such a picture: laid again when they moved or look different */
static struct { Piece *p; float w[3][4]; int mark, material; } decals[MARKS];
static void unmark(Piece *p) { for (int i = 0; i < MARKS; i++) if (decals[i].p == p) decals[i].p = NULL; for (int i = 0; i < nmarks; i++) if (markof[i] == p) { marks_[i].material = -1; markof[i] = NULL; } }
static void remark(Piece *p) { int m = markmaterial(var(p->o, ID("DecalMaterial"))), k = -1; for (int i = 0; i < MARKS; i++) { if (decals[i].p == p) { k = i; break; } if (!decals[i].p && k < 0) k = i; } if (k < 0) return; if (decals[k].p != p) { memset(&decals[k], 0, sizeof decals[k]); decals[k].p = p; decals[k].mark = -1; decals[k].material = -1; } if (m >= 0 && m != decals[k].material) { decals[k].material = m; decals[k].w[0][0] = 1e30f; } }
static void relay(void) {
    static int turn; for (int n = 0; n < MARKS; n++) {   /* one with every step is enough */
        int i = (turn + n) % MARKS; Piece *p = decals[i].p; if (!p || p->o->gone) continue; where(p); if (!memcmp(p->w, decals[i].w, 48)) continue; memcpy(decals[i].w, p->w, 48); for (int k = 0; k < nmarks; k++) if (markof[k] == p) { marks_[k].material = -1; markof[k] = NULL; }
        float half[3] = { 128, 256, 256 }; Val *v = var(p->o, ID("DecalSize")); if (v && v->t == T_VEC) memcpy(half, v->v, 12); lay_(decals[i].material, (const float (*)[4])p->w, half, 0, p); turn = i + 1; return;
    }
}
static void fademarks(void) { relay(); for (int i = 0; i < nmarks; i++) { if (marks_[i].material < 0) continue; if ((markof[i] && markof[i]->o->gone) || (markend[i] && pr.time > markend[i])) { marks_[i].material = -1; markof[i] = NULL; continue; } if (markof[i]) marks_[i].dark = markof[i]->dark || markof[i]->a->dark; if (markend[i] && markend[i] - pr.time < 1) marks_[i].colour = (uint32_t)((markend[i] - pr.time) * 255) << 24 | 0xffffff; } }
/* what a component of a level or a class begins with */
static void carried(Piece *p);
static void lights_up(Piece *p) {
    if (is_a(p->o, ID("SpotLightComponent")) && is_a(p->a->o, ID("Pawn"))) { carried(p); return; }
    if (is_a(p->o, ID("ParticleSystemComponent"))) { if (geti(p->o, ID("bAutoActivate"), 1)) kindle(p, effectof(var(p->o, ID("Template")))); }
    else if (is_a(p->o, ID("DecalComponent"))) remark(p);
    else if (is_a(p->o, ID("AudioComponent")) && geti(p->o, ID("bAutoActivate"), 1)) sing(p, 0, 1);
}
/* a part that belongs to nobody: for effects the functions of the engine make. Those that are over are used again */
static Piece *loose(int cls) {
    static Piece *old[SOURCES]; Actor *a = home_ ? ACTOR(home_) : NULL; if (!a) { home_ = spawn(class_(ID("Actor")), NULL, NULL, NULL); a = home_ ? ACTOR(home_) : NULL; if (!a) return NULL; }
    Piece *p = NULL; int free_ = -1; for (int i = 0; i < SOURCES && !p; i++) { if (!old[i]) { if (free_ < 0) free_ = i; } else if (old[i]->o->gone && !sourceof(old[i]) && !old[i]->queued) p = old[i]; }
    Obj *o; if (p) { o = p->o; Val *v = o->var; hang(p, NULL); int q = p->queued; float (*b)[4] = p->back; memset(p, 0, sizeof *p); p->queued = q; p->back = b; for (int i = 0; i < pr.cls[o->cls].nvar; i++) assign(&v[i], &pr.cls[o->cls].start[i]); o->gone = 0; }
    else { if (free_ < 0 || !(p = get(sizeof *p)) || !(o = thing(cls, pr.cls[cls].name, K_PART, p))) return NULL; old[free_] = p; }
    p->a = a; p->o = o; p->model = p->figure = p->bone = p->anim = p->person = -1; p->size[0] = p->size[1] = p->size[2] = 1; p->scene = p->stale = 1; p->shape = S_NONE; return p;
}
static Piece *effect_(const Val *what, Piece *on, int name, const float *at, const float *turn, const float *size, int how) {
    int e = effectof(what); if (e < 0) return NULL; Piece *p = loose(class_(ID("ParticleSystemComponent"))); if (!p) return NULL; if (at) memcpy(p->at, at, 12); if (turn) memcpy(p->turn, turn, 12); if (size) memcpy(p->size, size, 12); Val v = copy(what); set(p->o, ID("Template"), v);
    if (on) { if (how == 1) fasten(p, on, name, 1); else { float a[3], t[3], s[3]; memcpy(a, p->at, 12); memcpy(t, p->turn, 12); memcpy(s, p->size, 12); fasten(p, on, name, 0); memcpy(p->at, a, 12); memcpy(p->turn, t, 12); memcpy(p->size, s, 12); } }
    touch(p); Source *s = kindle(p, e); if (!s) { p->o->gone = 1; hang(p, NULL); return NULL; } s->alone = 1; return p;
}
G(SpawnEmitterAtLocation, 3) const float *z = n > 4 && a[4]->t == T_VEC ? a[4]->v : NULL; Piece *p = effect_(a[1], NULL, 0, a[2]->v, n > 3 ? a[3]->v : NULL, z, 0); OBJ(p ? p->o : NULL) }
G(SpawnEmitterAttached, 2) Piece *on = PART(a[1]->o); const float *z = n > 5 && a[5]->t == T_VEC ? a[5]->v : NULL; int how = n > 5 + !!z ? a[5 + !!z]->i : 0; Piece *p = on ? effect_(a[0], on, n > 2 ? a[2]->i : 0, n > 3 ? a[3]->v : NULL, n > 4 ? a[4]->v : NULL, z, how) : NULL; OBJ(p ? p->o : NULL) }
G(SpawnDecalAtLocation, 5) float m[3][4], one_[3] = { 1, 1, 1 }; turned(a[4]->v, m, one_); for (int i = 0; i < 3; i++) m[i][3] = a[3]->v[i]; lay_(markmaterial(a[1]), (const float (*)[4])m, a[2]->v, n > 5 ? a[5]->f : 0, NULL); OBJ(NULL) }
G(SpawnDecalAttached, 6) Piece *on = PART(a[2]->o); float m[3][4], w[3][4], one_[3] = { 1, 1, 1 }; turned(a[5]->v, m, one_); for (int i = 0; i < 3; i++) m[i][3] = a[4]->v[i]; if (on && !(n > 6 && a[6]->i == 1)) { where(on); times(w, (const float (*)[4])on->w, (const float (*)[4])m); memcpy(m, w, sizeof m); } lay_(markmaterial(a[0]), (const float (*)[4])m, a[1]->v, n > 7 ? a[7]->f : 0, NULL); OBJ(NULL) }
static void burns(Obj *me, int on) { Piece *p = PART(me); if (!p || !is_a(me, ID("ParticleSystemComponent"))) return; Source *s = sourceof(p); if (on) { if (!s || !s->on) kindle(p, effectof(var(me, ID("Template")))); } else if (s) s->on = 0; }
G(SetActive, 1) burns(me, a[0]->i); } G(Activate, 0) burns(me, 1); } G(ActivateSystem, 0) burns(me, 1); } G(Deactivate, 0) burns(me, 0); } G(DeactivateSystem, 0) burns(me, 0); }
G(SetTemplate, 1) set(me, ID("Template"), copy(a[0])); Piece *p = PART(me); if (p) { quench(p); kindle(p, effectof(a[0])); } }
G(SetDecalMaterial, 1) set(me, ID("DecalMaterial"), copy(a[0])); Piece *p = PART(me); if (p) remark(p); }
