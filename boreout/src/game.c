/* Our own driving model, fed with the numbers of a car's file. GPL v3 */
#include <string.h>
#include "game.h"
#define APART static __attribute__((noinline))
Game g; Car cars[NCAR]; const TrackHead *track; const NodeRec *node; int nnode; float lap_len;
static const SegRec *segs; static const float *points; static const FaceRec *faces; static const uint16_t *first, *lists; static uint32_t dice = 77;
static float chance(void) { dice = dice * 1103515245 + 12345; return (float)(dice >> 16 & 1023) / 1023; }

/* a damaged file must not take the console down: everything that is followed later is looked at once here */
int track_use(const void *file, uint32_t size) {
    const TrackHead *h = file; const char *f = file;
    if (size < sizeof *h || memcmp(h->magic, "BDT2", 4) || h->size > size || h->nnode < 8 || !h->nseg) return -1;
    const uint32_t *o = &h->segs; for (int i = 0; i < 12; i++) if (o[i] > h->size || o[i] & 31 || (i && o[i] < o[i - 1])) return -1;
#define ROOM(a, b, type) ((h->b - h->a) / sizeof(type))
    if (h->nseg > ROOM(segs, nodes, SegRec) || h->nnode > ROOM(nodes, chunks, NodeRec) || h->nchunk > ROOM(chunks, batches, ChunkRec) || h->ntex > ROOM(textable, texdata, TexRec) || h->texbytes > h->size - h->texdata) return -1;
    const uint32_t nb = ROOM(batches, index, BatchRec), ni = ROOM(index, verts, uint16_t), nv = ROOM(verts, points, VertRec), np = ROOM(points, faces, float[3]), nf = ROOM(faces, first, FaceRec), n1 = ROOM(first, lists, uint16_t), nl = ROOM(lists, textable, uint16_t);
    const ChunkRec *c = (const void *)(f + h->chunks); const BatchRec *b = (const void *)(f + h->batches); const uint16_t *ix = (const void *)(f + h->index); const TexRec *t = (const void *)(f + h->textable);
    for (uint32_t i = 0; i < h->ntex; i++) if (t[i].at >= h->texbytes || t[i].kind > 1) return -1;
    for (uint32_t i = 0; i < h->nchunk; i++, c++) {
        if (c->nvert > CORNERS || c->vert > nv || c->nvert > nv - c->vert || c->batch > nb || c->nbatch > nb - c->batch) return -1;
        for (int k = 0; k < c->nbatch; k++) { const BatchRec *q = &b[c->batch + k]; if (q->tex >= h->ntex || t[q->tex].kind != c->kind || q->index > ni || q->n > ni - q->index || !q->n || !(ix[q->index + q->n - 1] & 0x8000)) return -1; for (int j = 0; j < q->n; j++) if ((ix[q->index + j] & 0x7fff) >= c->nvert) return -1; }
    }
    segs = (const void *)(f + h->segs); node = (const void *)(f + h->nodes); points = (const void *)(f + h->points); faces = (const void *)(f + h->faces); first = (const void *)(f + h->first); lists = (const void *)(f + h->lists);
    for (uint32_t i = 0; i < h->nseg; i++) {
        const SegRec *s = &segs[i]; const uint32_t cells = (uint32_t)s->nx * s->nz; if (s->point > np || s->npoint > np - s->point || s->face > nf || s->nface > nf - s->face || s->first > n1 || cells >= n1 - s->first || s->list > nl) return -1;
        const uint16_t *l = first + s->first; for (uint32_t k = 0; k < cells; k++) if (l[k] > l[k + 1]) return -1; if (l[cells] > nl - s->list) return -1;
        for (int k = 0; k < l[cells]; k++) if (lists[s->list + k] >= s->nface) return -1;
        for (uint32_t k = 0; k < s->nface; k++) for (int j = 0; j < 3; j++) if (faces[s->face + k].p[j] >= s->npoint) return -1;
    }
    for (uint32_t i = 0; i < np * 3; i++) if (!(fabsf(points[i]) < 1e5f)) return -1;
    for (uint32_t i = 0; i < h->nseg; i++) if (!(fabsf(segs[i].lo[0]) < 1e5f && fabsf(segs[i].lo[1]) < 1e5f)) return -1;
    for (uint32_t i = 0; i < h->nnode; i++) { const NodeRec *q = &node[i]; for (int k = 0; k < 3; k++) if (!(fabsf(q->p[k]) < 1e5f)) return -1; if (!(fabsf(q->d[0]) < 1.1f && fabsf(q->d[1]) < 1.1f && fabsf(q->left) < 500 && fabsf(q->right) < 500 && q->dist < 1e5f && (i ? q->dist >= q[-1].dist : q->dist >= 0))) return -1; }
    track = h; nnode = h->nnode; for (int i = 0; i < nnode; i++) if (node[i].seg >= h->nseg) return -1;
    const NodeRec *a = &node[nnode - 1]; lap_len = a->dist + hypotf(node[0].p[0] - a->p[0], node[0].p[2] - a->p[2]);
    return lap_len > 100 ? 0 : -1;
}
static int floor_in(const SegRec *s, float x, float y, float z, float *h, float *nrm) {
    int cx = (int)floorf((x - s->lo[0]) / CELL), cz = (int)floorf((z - s->lo[1]) / CELL), hit = 0; if (cx < 0 || cz < 0 || cx >= s->nx || cz >= s->nz) return 0;
    const uint16_t *l = first + s->first + cz * s->nx + cx; const float *p = points + 3 * s->point;
    for (int i = l[0]; i < l[1]; i++) {
        const FaceRec *t = &faces[s->face + lists[s->list + i]]; const float *a = p + 3 * t->p[0], *b = p + 3 * t->p[1], *c = p + 3 * t->p[2];
        float d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]); if (fabsf(d) < 1e-4f) continue;
        float u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d, v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d;
        if (u < -1e-3f || v < -1e-3f || u + v > 1.001f) continue;
        float e = u * a[1] + v * b[1] + (1 - u - v) * c[1]; if (e > y + 1.2f || (hit && e <= *h)) continue;
        float n[3] = { (b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]), (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]), (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) };
        float q = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-9f; if (n[1] < 0) q = -q;
        if (n[1] / q < .5f) continue;                    /* a wall */
        *h = e; hit = 1; if (nrm) for (int k = 0; k < 3; k++) nrm[k] = n[k] / q;
    }
    return hit;
}
int ground(float x, float y, float z, int seg, float *h, float *nrm) {
    int n = track->nseg, any = 0; float e, m[3];
    for (int k = -1; k <= 1; k++) if (floor_in(&segs[(seg + k + n) % n], x, y, z, &e, m) && (!any || e > *h)) { any = 1; *h = e; if (nrm) memcpy(nrm, m, 12); }
    return any;
}
/* nearest piece of the line; side: metres to the right of it */
static void locate(Car *c, float *side, float *along) {
    int best = c->node; float far = 1e9f;
    for (int k = -4; k <= 6; k++) { int i = (c->node + k + nnode) % nnode; const NodeRec *a = &node[i], *b = &node[(i + 1) % nnode]; float dx = b->p[0] - a->p[0], dz = b->p[2] - a->p[2], l = dx * dx + dz * dz + 1e-6f, t = clampf(((c->x - a->p[0]) * dx + (c->z - a->p[2]) * dz) / l, 0, 1), ex = a->p[0] + dx * t - c->x, ez = a->p[2] + dz * t - c->z, d = ex * ex + ez * ez; if (d < far) { far = d; best = i; *along = t; } }
    c->node = best; const NodeRec *a = &node[best]; *side = (c->x - a->p[0]) * a->d[1] - (c->z - a->p[2]) * a->d[0];
}
static float len_of(int i) { return i + 1 < nnode ? node[i + 1].dist - node[i].dist : lap_len - node[i].dist; }
static void place(Car *c, int i, float side) {
    const NodeRec *a = &node[(i % nnode + nnode) % nnode]; c->node = a - node; c->x = a->p[0] + a->d[1] * side; c->z = a->p[2] - a->d[0] * side; c->y = a->p[1];
    c->yaw = atan2f(a->d[0], a->d[1]) + (c->way < 0 ? PI : 0); float h; if (ground(c->x, a->p[1] + 1, c->z, a->seg, &h, 0) && fabsf(h - a->p[1]) < 5) c->y = h;
}
static float middle(int i, float part) { return node[i].left + (node[i].right - node[i].left) * part; }
void race_start(const CarNum *const *num, int racers, int civils, int laps) {
    memset(cars, 0, sizeof cars); g = (Game){ .laps = laps, .count = 3 };
    for (int i = 0; i < NCAR; i++) {
        Car *c = &cars[i]; c->way = 1; c->n = i < racers || i >= NRACER ? num[i] : 0; if (!c->n || i >= NRACER + civils) { c->n = 0; continue; }
        c->gear = 1; c->civil = i >= NRACER; c->lap = 0;
        if (c->civil) { c->way = i & 1 ? 1 : -1; c->cruise = 14 + 4 * chance(); c->lane = c->way > 0 ? .68f : .32f; int k = nnode * (i - NRACER + 1) / (civils + 1); place(c, k, middle(k, c->lane)); }
        else { c->lane = .35f + .1f * i; int k = nnode - 2 - i; place(c, k, middle(k, i & 1 ? .4f : .6f)); c->progress = node[k].dist - lap_len; }
    }
}
void autopilot(const Car *c, Input *in) {
    float v = fabsf(c->vf), ahead = 9 + v * .55f; int i = c->node; float left = ahead; while (left > 0) { left -= len_of(i) + .01f; i = (i + 1) % nnode; }
    float lane = middle(i, c->lane); 
    for (int k = NRACER; k < NCAR; k++) { const Car *o = &cars[k]; if (!o->n) continue; int gap = (o->node - c->node + nnode) % nnode; if (gap < 7) { float s = (o->x - node[o->node].p[0]) * node[o->node].d[1] - (o->z - node[o->node].p[2]) * node[o->node].d[0]; if (fabsf(s - lane) < 2.6f) lane = s > (node[i].left + node[i].right) / 2 ? s - 3.4f : s + 3.4f; } }
    lane = clampf(lane, node[i].left + 1.6f, node[i].right - 1.6f); const NodeRec *a = &node[i]; float e = wrap(atan2f(a->p[0] + a->d[1] * lane - c->x, a->p[2] - a->d[0] * lane - c->z) - c->yaw);
    in->steer = clampf(e * 3.2f, -1, 1); int j = i; float bend = 0; for (int k = 0; k < 5; k++) { const NodeRec *p = &node[j], *q = &node[j = (j + 1) % nnode]; bend = fmaxf(bend, fabsf(p->d[0] * q->d[1] - p->d[1] * q->d[0]) / (len_of(p - node) + 1)); }
    float safe = sqrtf(15 / (bend + 1e-4f)); in->gas = v < safe; in->brake = v > safe * 1.15f; in->boost = c->boost > .5f && safe > 60;
}
static void crash(Car *c, uint32_t *ev) { if (c->crash > 0) return; c->crash = 2; c->burning = 0; *ev |= E_CRASH; }
APART void drive(Car *c, const Input *in, uint32_t *ev) {
    const CarNum *n = c->n; const float dt = TICK; c->pedal = in->brake > .1f ? -in->brake : in->gas;
    if (c->crash > 0) { c->crash -= dt; c->vf *= .96f; c->vl *= .94f; c->yaw += c->turn * dt; c->turn *= .97f; if (c->crash <= 0) { c->crash = 0; c->vl = c->turn = c->vy = 0; place(c, c->node, middle(c->node, .5f)); c->vf = 12; } }
    else {
        float v = fabsf(c->vf), top = n->boost_top / 2.237f, q = clampf((v - 14) / 9, 0, 1), most = (n->steer_slow + (n->steer_fast - n->steer_slow) * q) * PI / 180 * 1.25f;
        c->steer += (in->steer * most - c->steer) * clampf(n->response * 1.2f, .05f, 1); c->rpm = clampf(v / .3f * n->gear[c->gear] * n->final * 9.55f, 1000, n->red);
        if (c->rpm > n->up && c->gear < 5 && n->gear[c->gear + 1] > 0) c->gear++; else if (c->rpm < n->down && c->gear > 1) c->gear--;
        c->burning = in->boost && c->boost > 0 && in->gas > .1f; if (c->burning) { if (c->boost >= .99f) *ev |= E_BOOST; c->boost = fmaxf(0, c->boost - dt / 6); }
        float cap = top * (c->burning ? 1 : .84f), pull = n->torque * n->gear[c->gear] * n->final / .3f / n->mass * .42f * (c->burning ? 1.5f : 1);
        c->vf += (in->gas * pull * clampf((cap - c->vf) / (cap * .3f), -.3f, 1) - in->brake * (c->vf > 0 ? 11 * n->brake : 4) - n->drag * .05f * c->vf * .3f) * dt; c->vf = fmaxf(c->vf, -8);
        float want = c->vf * tanf(c->steer) / (n->front - n->rear), grip = 17 / (v + 1), hold = in->brake > .3f && v > 22 ? 1.5f : 1; want = clampf(want, -grip * hold, grip * hold);
        c->turn += (want - c->turn) * .2f; c->yaw = wrap(c->yaw + c->turn * dt); c->vl += (-c->turn * c->vf * (hold > 1 ? .5f : .12f) - c->vl * (hold > 1 ? 2.2f : 7)) * dt;
        if (fabsf(c->vl) > 3) c->boost = fminf(1, c->boost + dt * .1f);
    }
    float fx = sinf(c->yaw), fz = cosf(c->yaw), side, along, h, nr[3] = { 0, 1, 0 }; int was = c->node; c->x += (fx * c->vf + fz * c->vl) * dt; c->z += (fz * c->vf - fx * c->vl) * dt; locate(c, &side, &along);
    const NodeRec *a = &node[c->node], *b = &node[(c->node + 1) % nnode]; float l = a->left + (b->left - a->left) * along + 1, r = a->right + (b->right - a->right) * along - 1, over = side < l ? l - side : side > r ? r - side : 0;
    if (over != 0 && r > l) {                            /* the edge of the road: slide along it, or crash when it is hit square */
        c->x += a->d[1] * over; c->z -= a->d[0] * over; float in_ = fabsf((fx * a->d[1] - fz * a->d[0]) * c->vf); if (in_ > 15) crash(c, ev); else { *ev |= E_SCRAPE; float e = wrap(atan2f(a->d[0], a->d[1]) - c->yaw); if (fabsf(e) > PI / 2) e = wrap(e + PI); c->yaw = wrap(c->yaw + e * .15f); c->vf *= .985f; c->vl *= .5f; } }
    c->vy -= 9.81f * dt; c->y += c->vy * dt; const float road = a->p[1] + (b->p[1] - a->p[1]) * along;
    if (!ground(c->x, fmaxf(c->y, road - 1), c->z, a->seg, &h, nr) || fabsf(h - road) > 5) { h = road; nr[0] = nr[2] = 0; nr[1] = 1; }      /* no floor, or that of the land below a bridge */
    c->air = c->y > h + .15f; if (c->y <= h + .15f) { c->y = h; c->vy = fminf(0, c->vy); if (c->vy < -2) c->vy = 0; float up = clampf(-(nr[0] * fx + nr[2] * fz) / nr[1], -.35f, .35f), ro = clampf(-(nr[0] * fz - nr[2] * fx) / nr[1], -.35f, .35f); c->pitch += (up - c->pitch) * .3f; c->roll += (ro - c->roll) * .3f; c->vy = clampf(up * c->vf, -12, 5); }
    int step = c->node - was; if (step < -nnode / 2) c->lap++; else if (step > nnode / 2) c->lap--;
    c->progress = (float)(c->lap - 1) * lap_len + a->dist + along * len_of(c->node);
}
APART void civil(Car *c) {
    if (c->crash > 0) { c->crash -= TICK; c->vf *= .95f; if (c->crash > 0) return; c->crash = 0; int k = (cars[0].node + nnode / 3) % nnode; place(c, k, middle(k, c->lane)); }
    c->vf += (c->cruise - c->vf) * .02f; float side, along; int i = c->node; float go = c->vf * TICK * c->way; const NodeRec *a = &node[i]; c->x += a->d[0] * go; c->z += a->d[1] * go; locate(c, &side, &along);
    a = &node[c->node]; float e = middle(c->node, c->lane) - side; c->x += a->d[1] * e * .06f; c->z -= a->d[0] * e * .06f; c->yaw = wrap(c->yaw + wrap(atan2f(a->d[0], a->d[1]) + (c->way < 0 ? PI : 0) - c->yaw) * .1f);
    float h; const float road = a->p[1] + (node[(c->node + 1) % nnode].p[1] - a->p[1]) * along; c->y = ground(c->x, road + .5f, c->z, a->seg, &h, 0) && fabsf(h - road) < 5 ? h : road;
}
APART void meet(uint32_t *ev) {
    for (int i = 0; i < NRACER; i++) for (int j = i + 1; j < NCAR; j++) {
        Car *a = &cars[i], *b = &cars[j]; if (!a->n || !b->n || a->crash > 0 || b->crash > 0) continue; float dx = b->x - a->x, dz = b->z - a->z, d = dx * dx + dz * dz; uint32_t *e = i ? &(uint32_t){ 0 } : ev;
        if (fabsf(b->y - a->y) > 2.5f || d > 36) { a->near &= ~(1u << j); continue; }
        float fx = sinf(a->yaw), fz = cosf(a->yaw), f = dx * fx + dz * fz, s = dx * fz - dz * fx, rel = a->vf - b->vf * cosf(a->yaw - b->yaw);
        if (fabsf(f) < 3.9f && fabsf(s) < 1.75f) { float push = (1.75f - fabsf(s)) * (s > 0 ? -.5f : .5f); a->x += fz * push; a->z -= fx * push; if (fabsf(rel) > (b->civil ? 14 : 24) && fabsf(f) > 2) { crash(a, e); a->turn = s > 0 ? -3 : 3; b->crash = 2.5f; } else if (f > 0) { if (fabsf(rel) > 2) *e |= E_HIT; a->vf -= rel * .5f; b->vf += rel * .3f; } }
        else if (b->civil && fabsf(s) < 3.4f && fabsf(f) < 3 && a->vf > 22 && !(a->near >> j & 1)) { a->near |= 1u << j; a->boost = fminf(1, a->boost + (b->way < 0 ? .3f : .2f)); *e |= E_NEAR; }
    }
}
void race_tick(const Input *player) {
    uint32_t ev = 0, none; Input in; g.events = 0;
    if (g.state == S_GRID) { g.count -= TICK; if (g.count <= 0) { g.state = S_DRIVE; g.events = E_GO; } for (int i = NRACER; i < NCAR; i++) if (cars[i].n) civil(&cars[i]); return; }
    g.t += TICK;
    for (int i = 0; i < NCAR; i++) {
        Car *c = &cars[i]; if (!c->n) continue; if (c->civil) { civil(c); continue; }
        memset(&in, 0, sizeof in); if (!i && player && !c->done) in = *player; else autopilot(c, &in);
        if (i) { float gap = c->progress - cars[0].progress; in.gas *= clampf(1 - gap * .0012f, .72f, 1); }
        int lap = c->lap; none = 0; drive(c, &in, i ? &none : &ev); c->laptime += TICK;
        if (c->lap > lap && c->lap > c->done) { if (lap >= 1) { if (!c->best || c->laptime < c->best) c->best = c->laptime; if (!i) ev |= E_LAP; } c->laptime = 0; if (c->lap > g.laps && !c->finish) { c->finish = g.t; c->done = 1000; if (!i) { ev |= E_FINISH; g.state = S_FINISH; } } }
    }
    meet(&ev); for (int i = 0; i < NRACER; i++) { cars[i].place = 1; for (int j = 0; j < NRACER; j++) if (i != j && cars[j].n && (cars[j].finish ? !cars[i].finish || cars[j].finish < cars[i].finish : !cars[i].finish && cars[j].progress > cars[i].progress)) cars[i].place++; }
    g.events = ev;
}
