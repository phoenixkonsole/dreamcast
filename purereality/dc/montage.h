/* Movements a game starts by itself, bones by their names, and who falls down without life. As convert/montage.py packs them. Belongs to game.c. (c) 2026 Pascal Papara, GPL v3 */
typedef struct { float start, from, to, rate; uint8_t loops; const uint8_t *move, *told; } Segment;
typedef struct Montage { float length, in, out; const uint8_t *section, *told; uint8_t nsections, nsegments; Segment *segment; } Montage;
static Montage *montages; static int nmontages; static struct { const uint8_t *row; int n; } *named;
static const uint8_t *skiptold(const uint8_t *p) { return *p ? moveof(p, *p) : p + 1; }
static const uint8_t *readmontages(const uint8_t *p) {
    nmontages = g2(&p); int nf = scene->nfigures; montages = get((nmontages + 1) * sizeof *montages); named = get((nf + 1) * sizeof *named); if (!montages || !named) return p;
    for (int i = 0; i < nmontages; i++) {
        Montage *m = &montages[i]; m->length = gf(&p); m->in = gf(&p); m->out = gf(&p); m->nsections = *p++; m->section = p; p += 7 * m->nsections; m->nsegments = *p++; if (!(m->segment = get((m->nsegments + 1) * sizeof(Segment)))) return p;
        for (int k = 0; k < m->nsegments; k++) { Segment *s = &m->segment[k]; s->start = gf(&p); s->from = gf(&p); s->to = gf(&p); s->rate = gf(&p); s->loops = *p++; s->move = p; p += 2 * nf; s->told = p; p = skiptold(p); }
        m->told = p; p = skiptold(p);
    }
    for (int i = 0; i < nf; i++) { named[i].n = g2(&p); named[i].row = p; for (int k = 0; k < named[i].n; k++) p += p[4] ? 41 : 5; }
    return p;
}
/* a bone or a socket. socket: where it sits on the bone, nine numbers, or NULL */
static int bonenamed(int figure, int name, const float **socket) {
    *socket = NULL; if (figure < 0) return -1; const uint8_t *p = named[figure].row; int found = -1;
    for (int k = 0; k < named[figure].n; k++) { const uint8_t *q = p; int n = g2(&q), b = (int16_t)g2(&q); int more = *q++; if (n == name) { found = b; if (more) { float *s = get(36); if (s) memcpy(s, q, 36); *socket = s; } else *socket = NULL; } p = q + (more ? 36 : 0); }
    return found;
}
static int bonename(int figure, int bone) {
    const uint8_t *p = named[figure].row; for (int k = 0; k < named[figure].n; k++) { const uint8_t *q = p; int n = g2(&q), b = (int16_t)g2(&q); int more = *q++; if (b == bone && !more) return n; p = q + (more ? 36 : 0); } return 0;
}
/* where a socket is in the world */
static void socketat(Piece *u, int name, float (*o)[4]) {
    static Piece t; static struct { int figure, name, bone; const float *socket; } seen[32]; static int nseen; int k = 0; while (k < nseen && !(seen[k].figure == u->figure && seen[k].name == name)) k++;
    if (k == nseen) { if (nseen == 32) nseen = k = 0; seen[k].figure = u->figure; seen[k].name = name; seen[k].bone = bonenamed(u->figure, name, &seen[k].socket); nseen++; }
    if (seen[k].bone < 0) { where(u); memcpy(o, u->w, 48); return; } memset(&t, 0, sizeof t); t.up = u; t.o = u->o; t.a = u->a; t.bone = seen[k].bone; t.socket = seen[k].socket; t.size[0] = t.size[1] = t.size[2] = 1; t.stale = 1; t.figure = -1; where(&t); memcpy(o, t.w, 48);
}
static const Segment *segmentat(const Montage *m, float t) { const Segment *s = NULL; for (int i = 0; i < m->nsegments; i++) if (m->segment[i].start <= t + 1e-4f || !s) s = &m->segment[i]; return s; }
static float inmove(const Segment *s, float t) { float l = s->to - s->from, x = (t - s->start) * s->rate; if (l > 0) x = x >= l * s->loops ? l : fmodf(x, l); return s->from + (x < 0 ? 0 : x); }
static int montmix(const Piece *p, Mix *x, int n) {
    const Anim *m = p->play; const Segment *s = segmentat(m->mont, m->mtime); if (!s) return n; int move = (int16_t)(s->move[2 * p->figure] | s->move[2 * p->figure + 1] << 8); if (move < 0) return n; float w = m->mblend; if (n == 0) w = 1; if (n == 4) n = 3;
    float sum = 0; for (int i = 0; i < n; i++) sum += x[i].weight; for (int i = 0; i < n; i++) x[i].weight *= (1 - w) / fmaxf(sum, 1e-3f); x[n].move = move; x[n].time = inmove(s, m->mtime); x[n].weight = w; if (w > .999f) { x[0] = x[n]; return 1; } return n + 1;
}
static void montsays(Anim *m, int what, int name) { if (!m->proxy) return; Val v = zero(T_NAME); v.i = name; tell(m->proxy, what, &v, 1); }
static void montnotify(Anim *m, const uint8_t *told, float a, float b) {
    if (!*told) return; const uint8_t *q = told + 9; int n = *q++; Obj *who = m->o ? m->o : m->p->a->o; while (n--) { float t = gf(&q); int name = g2(&q), s = (int16_t)g2(&q); if (t > a && t <= b) { if (s >= 0 && game.sound) game.sound(s, 1); happen(who, name, NULL, 0); if (m->proxy) { const char *w = pr_name(name); int k = strncmp(w, "AnimNotify_", 11) ? name : name_id(w + 11); montsays(m, ID("OnNotifyBegin"), k < 0 ? name : k); } } }
}
static int sectionat(const Montage *m, float t) { int k = -1; for (int i = 0; i < m->nsections; i++) { const uint8_t *q = m->section + 7 * i + 2; if (gf(&q) <= t + 1e-4f) k = i; } return k; }
static float sectionstart(const Montage *m, int i) { const uint8_t *q = m->section + 7 * i + 2; return gf(&q); }
static void monttick(Piece *p, float dt) {
    Anim *m = p->play; const Montage *k = m->mont; float was = m->said ? m->mtime : -1, end = k->length; int part = sectionat(k, m->mtime), next = -1; m->said = 1;
    if (part >= 0) { next = (int8_t)k->section[7 * part + 6]; for (int i = 0; i < k->nsections; i++) { float s = sectionstart(k, i); if (s > m->mtime + 1e-4f && s < end) end = s; } }
    m->mtime += dt * m->mrate; const Segment *s = segmentat(k, m->mtime); if (s) montnotify(m, s->told, was < 0 ? -1 : inmove(s, was), inmove(s, fminf(m->mtime, end))); if (m->mont != k) return; montnotify(m, k->told, was, fminf(m->mtime, end)); if (m->mont != k) return;
    if (m->mtime >= end) { if (next >= 0) m->mtime = sectionstart(k, next) + (m->mtime - end); else { m->mtime = end; m->mout = 1; } } else if (next < 0 && end - m->mtime < k->out * m->mrate) m->mout = 1;
    if (m->mout && !m->told_) { m->told_ = 1; montsays(m, ID("OnBlendOut"), 0); if (m->mont != k) return; }
    m->mblend += m->mout ? -dt / fmaxf(k->out, .01f) : dt / fmaxf(k->in, .01f); if (m->mblend > 1) m->mblend = 1;
    if (m->mout && m->mblend <= 0) { m->mont = NULL; m->mblend = 0; Obj *who = m->o, *q = m->proxy; m->proxy = NULL; if (q) { Val v = zero(T_NAME); tell(q, ID("OnCompleted"), &v, 1); q->begun = 0; } if (who) { Val v[2] = { zero(T_NONE), yes(0) }; tell(who, ID("OnMontageEnded"), v, 2); } }
    for (int i = 0; i < p->a->nparts; i++) if (p->a->part[i]->up == p && p->a->part[i]->bone >= 0) touch(p->a->part[i]);
}
static float startmontage(Piece *p, const Obj *o, float rate, int section) {
    if (!p || !p->play || !o || o->kind != K_ASSET || !o->thing || ((typeof(things))o->thing)->what != 4) return 0; int i = ((typeof(things))o->thing)->i; if (i < 0 || i >= nmontages || !montages[i].nsegments) return 0; Anim *m = p->play; if (!m->mont) m->mblend = 0;
    if (m->mont && m->proxy) { Obj *q = m->proxy; montsays(m, ID("OnInterrupted"), 0); q->begun = 0; if (m->proxy == q) m->proxy = NULL; }
    m->told_ = 0; m->mont = &montages[i]; m->mtime = 0; m->mrate = rate > 0 ? rate : 1; m->mout = m->said = 0; if (section > 0) for (int k = 0; k < m->mont->nsections; k++) { const uint8_t *q = m->mont->section + 7 * k; if (g2(&q) == section) m->mtime = sectionstart(m->mont, k); } return m->mont->length / m->mrate;
}
/* a body nobody moves any more. Limbs fall one by one, if they are known; anything else tips over as a whole */
static void limp_(Piece *p, float dt) { if (p->rag) { ragtick(p, dt); return; } if (p->limp == 1 && (p->rag = ragbegin(p))) { p->limp = 2; ragtick(p, dt); return; } if (p->limp > 90) return; int d = (int)(dt * 220) + 1; if (p->limp + d > 91) d = 91 - p->limp; p->limp += d; p->turn[2] += d; tellplace(p); }
