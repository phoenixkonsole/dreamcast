/* Driving, rivals, traffic and the rules of the races. The numbers of a car come from its file, all other constants are our own.
   (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <string.h>
#include "game.h"
#define MAXNODE 3000
#define G 9.81f
Game g; Car cars[NCAR]; const TownHead *town; const NodeRec *node; int nnode; float tracklen;
float dirx[MAXNODE], dirz[MAXNODE], start_of[MAXNODE + 1], fast[MAXNODE];
static int ticks; static uint32_t dice = 9001;
static int chance(int n) { dice = dice * 1103515245 + 12345; return (dice >> 16) % n; }

/* -------------------------------------------------------------- road */
static int shape_of(const ThingRec *t) { for (int k = 0; k < 3; k++) if (t->shape[k] != NOSHAPE) return t->shape[k]; return NOSHAPE; }
int town_check(const void *file, uint32_t size) {
    const TownHead *h = file; const char *f = file;
    if (size < sizeof *h || memcmp(h->magic, "SNT1", 4) || h->size > size || h->nnode < 8 || h->nnode > MAXNODE || !h->ncell || !h->percell || h->ncell & 1 || h->ncell / 2 * h->percell < h->nnode) return -1;
#define FITS(at, n, each) ((at) <= size && (n) <= (size - (at)) / (each) && !((at) & 3))
    if (!FITS(h->nodes, h->nnode, sizeof(NodeRec)) || !FITS(h->things, h->nthing, sizeof(ThingRec)) || !FITS(h->cells, h->ncell, sizeof(CellRec)) || !FITS(h->shapes, h->nshape, sizeof(ShapeRec)) ||
        !FITS(h->lamps, h->nlamp, sizeof(LampRec)) || !FITS(h->textable, h->ntex, sizeof(TexRec)) || !FITS(h->texdata, h->texbytes, 1) || h->nthing > 16384 || (h->sky != 0xffffffff && h->sky >= h->nshape)) return -1;
    const ThingRec *t = (const void *)(f + h->things); const CellRec *c = (const void *)(f + h->cells); const uint16_t *l = (const void *)(f + h->lists); const ShapeRec *s = (const void *)(f + h->shapes); const BatchRec *b = (const void *)(f + h->batches);
    for (uint32_t i = 0; i < h->nthing; i++) if (t[i].flags & 1 && (t[i].flags >> 4 < 1 || t[i].flags >> 4 > NPROP || shape_of(&t[i]) == NOSHAPE)) return -1;
    const uint32_t nl = (h->shapes - h->lists) / 2, nb = (h->index - h->batches) / sizeof *b, ni = (h->verts - h->index) / 2, nv = (h->lamps - h->verts) / sizeof(VertRec);
    if (((h->lists | h->batches | h->index | h->verts) & 3) || h->shapes < h->lists || h->index < h->batches || h->verts < h->index || h->lamps < h->verts || h->lamps > size) return -1;
    for (uint32_t i = 0; i < h->nthing; i++) for (int k = 0; k < 3; k++) if (t[i].shape[k] != NOSHAPE && t[i].shape[k] >= h->nshape) return -1;
    for (uint32_t i = 0; i < h->ncell; i++) { if (c[i].first > nl || c[i].n > nl - c[i].first) return -1; for (uint32_t k = 0; k < c[i].n; k++) { uint32_t w = l[c[i].first + k]; if ((w & 0x3fff) >= h->nthing || w >> 14 > 2 || t[w & 0x3fff].shape[w >> 14] == NOSHAPE) return -1; } }
    for (uint32_t i = 0; i < h->nshape; i++) if (s[i].vert > nv || s[i].nvert > nv - s[i].vert || s[i].nvert > h->biggest || s[i].batch > nb || s[i].nbatch > nb - s[i].batch || s[i].nplain > s[i].nbatch) return -1;
    for (uint32_t i = 0; i < h->nshape; i++) for (int k = 0; k < s[i].nbatch; k++) if (b[s[i].batch + k].tex >= h->ntex || b[s[i].batch + k].index > ni || b[s[i].batch + k].n > ni - b[s[i].batch + k].index) return -1;
    return 0;
}
static void props_of(void);
static void plan(void) {                                 /* how fast every bend can be taken with grip 1 */
    for (int i = 0; i < nnode; i++) {
        int a = wrapn(i - 2), b = wrapn(i + 2); float bend = fabsf(wrap(atan2f(dirx[b], dirz[b]) - atan2f(dirx[a], dirz[a]))), len = 0;
        for (int k = a; k != b; k = wrapn(k + 1)) len += start_of[k + 1] - start_of[k];
        float room = node[i].left + node[i].right; fast[i] = fminf(110, sqrtf(13.0f / (bend / fmaxf(len, 1) + 1e-4f)) * (1 + clampf(room - 9, 0, 12) * .014f));
    }
    for (int k = 2 * nnode, i = g.dir > 0 || town->closed ? nnode - 1 : 0; k--; i = wrapn(i - g.dir)) {
        int next = wrapn(i + g.dir), s = g.dir > 0 ? i : next; fast[i] = fminf(fast[i], sqrtf(fast[next] * fast[next] + 2 * 9 * (start_of[s + 1] - start_of[s])));
    }
}
void town_use(const void *file) {
    town = file; node = (const NodeRec *)((const char *)file + town->nodes); nnode = town->nnode; start_of[0] = 0;
    for (int i = 0; i < nnode; i++) {
        const float *p = node[i].p, *q = node[wrapn(i + 1)].p, *r = node[i].r; float l = hypotf(r[0], r[2]); if (l < 1e-4f) l = 1;
        dirx[i] = -r[2] / l; dirz[i] = r[0] / l; start_of[i + 1] = start_of[i] + sqrtf((q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]) + (q[2] - p[2]) * (q[2] - p[2]));
    }
    tracklen = start_of[nnode]; if (!g.dir) g.dir = 1;
    plan(); props_of();
}
int node_from(int seg, int way, float dist) {
    for (int k = 0; dist > 0 && k < nnode; k++) { int e = way > 0 ? seg : wrapn(seg - 1); dist -= start_of[e + 1] - start_of[e]; seg = wrapn(seg + way); }
    return seg;
}
float gap_to(const Car *a, const Car *b) { float d = (b->along - a->along) * g.dir; return town->closed ? d - tracklen * floorf(d / tracklen + .5f) : d; }
static float across(const NodeRec *n, float lat) {
    float u = clampf((lat + n->left) / (n->left + n->right), 0, 1) * (PROFILE - 1); int i = (int)u; if (i > PROFILE - 2) i = PROFILE - 2;
    u -= i; return n->p[1] + (n->h[i] * (1 - u) + n->h[i + 1] * u) * .01f;
}
/* limit: how far the walls are to the left and right of the middle line */
float ground_at(float x, float z, int *seg, float *lat, float *along, float *limit) {
    int s = *seg; float d0 = 0, d1 = 0; const int last = town->closed ? nnode : nnode - 2; if (s > last) s = last;
    for (int k = 0; k < 24; k++) {
        int e = wrapn(s + 1); d0 = (x - node[s].p[0]) * dirx[s] + (z - node[s].p[2]) * dirz[s]; d1 = (x - node[e].p[0]) * dirx[e] + (z - node[e].p[2]) * dirz[e];
        if (d0 < 0 && k < 23 && (town->closed || s > 0)) s = wrapn(s - 1); else if (d1 > 0 && (town->closed || s < last)) s = e; else break;
    }
    const int e = wrapn(s + 1); const NodeRec *a = &node[s], *b = &node[e]; float t = clampf(d0 / fmaxf(d0 - d1, 1e-3f), 0, 1), l0 = (x - a->p[0]) * dirz[s] - (z - a->p[2]) * dirx[s], l1 = (x - b->p[0]) * dirz[e] - (z - b->p[2]) * dirx[e], w = l0 + (l1 - l0) * t;
    *seg = s; *lat = w; *along = start_of[s] + (start_of[s + 1] - start_of[s]) * t;
    if (limit) { limit[0] = a->left + (b->left - a->left) * t; limit[1] = a->right + (b->right - a->right) * t; }
    return across(a, w) * (1 - t) + across(b, w) * t;
}
void put_on_road(Car *c, int seg, float lat, int way) {
    float a; c->seg = seg; c->x = node[seg].p[0] + dirz[seg] * lat; c->z = node[seg].p[2] - dirx[seg] * lat; c->yaw = atan2f(dirx[seg] * way, dirz[seg] * way);
    c->vx = c->vy = c->vz = c->vf = c->vl = c->turn = 0; c->y = ground_at(c->x, c->z, &c->seg, &c->lat, &a, NULL); c->along = a; c->ground = 1; if (c->gear < 1) c->gear = 1;
}
static void lean(Car *c, float dt) {
    int s = c->seg; float q, w, fx = sinf(c->yaw), fz = cosf(c->yaw), f = ground_at(c->x + fx * 1.3f, c->z + fz * 1.3f, &s, &w, &q, NULL), b = ground_at(c->x - fx * 1.3f, c->z - fz * 1.3f, &s, &w, &q, NULL);
    float e = ground_at(c->x + fz * .8f, c->z - fx * .8f, &s, &w, &q, NULL), l = ground_at(c->x - fz * .8f, c->z + fx * .8f, &s, &w, &q, NULL), k = fminf(1, 14 * dt);
    c->pitch += (clampf((f - b) / 2.6f, -.6f, .6f) - c->pitch) * k; c->roll += (clampf((e - l) / 1.6f, -.5f, .5f) - c->roll) * k;
}

/* --------------------------------------------------------------- car */
Spec spec_of(const CarNum *n, const Build *b) {
    static const Build none; if (!b) b = &none;
    Spec s = { .n = n }; const float gears[4] = { 1, 1.035f, 1.07f, 1.11f };
    s.mass = n->mass * (1 - .04f * b->up[U_WEIGHT]); s.final = n->final * gears[b->up[U_GEARS]]; s.len = n->len; s.wid = n->wid;
    for (int i = 0; i < 9; i++) { s.torque[i] = n->torque[i] * (1 + .10f * b->up[U_TURBO] * (.35f + i / 9.0f)); if (b->up[U_ENGINE]) s.torque[i] += n->more[b->up[U_ENGINE] - 1][i] * 1.4f; }
    s.grip = 1 + .055f * b->up[U_TYRES]; s.brake = 11 + 1.3f * b->up[U_BRAKES]; s.drag = 3.4e-4f * 1.5f / s.mass; s.nitro = b->up[U_NITRO];
    float best = 0; for (int i = 1; i < 9; i++) best = fmaxf(best, s.torque[i]);
    s.accel = best * 1000 * n->gear[0] * s.final * .85f / (n->wheel[2][3] * s.mass * 1000);
    s.top = 20; for (float v = 20; v < 110; v += .5f) {       /* the fastest at which the engine still wins */
        float a = 0; for (int k = 0; k < (int)n->ngear; k++) { float r = v / n->wheel[2][3] * n->gear[k] * s.final * 9.549f; if (r < n->most) a = fmaxf(a, torque_at(&s, r) * n->gear[k] * s.final * .85f / (n->wheel[2][3] * s.mass)); }
        if (a > s.drag * v * v + .12f) s.top = v;
    }
    return s;
}
float torque_at(const Spec *s, float rpm) {              /* the nine places lie evenly between idle and the most */
    const CarNum *n = s->n; if (rpm > n->most * 1.01f) return 0;
    float u = clampf((rpm - n->idle) / (n->most - n->idle), 0, 1) * 8; int i = (int)u; if (i > 7) i = 7;
    u -= i; return s->torque[i] * (1 - u) + s->torque[i + 1] * u;
}
static float toward(float now, float want, float on, float off) { return now + clampf(want - now, -off, on); }
static void shift(Car *c, int by) {
    const int n = (int)c->s.n->ngear, to = c->gear + by; if (to < 1 || to > n || c->shift > 0) return;
    if (by > 0) {                                        /* the best moment is just before the end of the scale */
        float r = c->rpm / c->s.n->red; if (c->human && c->manual) { c->missed = r > .93f && r < 1.04f ? 1 : r < .75f ? -1 : 0; if (c->missed == 1) { c->launch = .45f; g.events |= E_PERFECT; if (g.mode == M_DRAG) say(c->human - 1, "PERFECT SHIFT", .9f); } }
    }
    c->gear = to; c->shift = c->missed == 1 && by > 0 ? .10f : .20f; if (c->human) g.events |= E_SHIFT;
}
static float axle(float limit, float share, float own, float used) { float u = fminf(.88f * used / (limit * share), .92f); return limit * share / own * sqrtf(1 - u * u); }
static void hit_wall(Car *c, float into) { c->bump = fmaxf(c->bump, fabsf(into)); c->clean = 0; if (fabsf(into) > 4) c->drift = c->drifttime = 0; }
static void drive(Car *c, const Input *in, float dt) {
    const CarNum *n = c->s.n; const float wr = n->wheel[2][3]; float fx = sinf(c->yaw), fz = cosf(c->yaw), vf = c->vx * fx + c->vz * fz, vl = c->vx * fz - c->vz * fx, v = fabsf(vf);
    float rate = fabsf(in->steer) > fabsf(c->steer) && in->steer * c->steer >= 0 ? 4.6f : 9; c->steer += clampf(in->steer - c->steer, -rate * dt, rate * dt);
    float gas = c->gas = toward(c->gas, in->gas, 7 * dt, 11 * dt), brake = c->brake = toward(c->brake, in->brake, 12 * dt, 12 * dt); c->hand = in->hand; const int drifting = g.mode == M_DRIFT && !c->civil;
    /* gears */
    if (c->shift > 0) c->shift -= dt;
    if (c->launch > 0) c->launch -= dt;
    float ratio = vf < -.5f ? n->reverse : n->gear[c->gear - 1], turning = v / wr * ratio * c->s.final * 9.549f;
    if (c->manual) { if (in->up_shift) shift(c, 1); if (in->down_shift && v / wr * n->gear[c->gear > 1 ? c->gear - 2 : 0] * c->s.final * 9.549f < n->most) shift(c, -1); }
    else if (c->shift <= 0 && vf > 0) { if (turning > n->red * (gas > .7f ? .985f : .80f) && c->gear < (int)n->ngear && !c->hand) shift(c, 1); else if (c->gear > 1 && v / wr * n->gear[c->gear - 2] * c->s.final * 9.549f < n->red * (gas > .7f ? .80f : .5f)) { c->gear--; } }
    /* nitrous */
    int burn = in->nitro && c->tank > 0 && gas > .3f && vf > 3 && c->s.nitro > 0; if (burn && c->burn <= 0 && c->human) g.events |= E_NITRO;
    c->burn = burn ? 1 : fmaxf(0, c->burn - 3 * dt); if (burn) c->tank = fmaxf(0, c->tank - dt / (2.5f + c->s.nitro * 1.1f));
    if (c->ground) {
        float limit = 14.0f * c->s.grip * (1 + .0011f * v * v / G), slip = fmaxf(turning, n->idle + gas * (n->red * .55f - n->idle) * clampf(1 - v / 9, 0, 1)), pull = 0, stop = 0;
        if (c->shift <= 0 && gas > 0 && vf > -1) pull = gas * torque_at(&c->s, slip) * ratio * c->s.final * .85f / (wr * c->s.mass) * (c->launch > 0 ? 1.18f : 1); else if (gas > 0 && vf <= -1) pull = 13;
        if (burn) pull += 4.2f + c->s.nitro * .9f;
        if (c->heat > 0) { c->heat -= dt; pull *= .35f; }      /* the engine was driven too far */
        float spin = pull * n->rear - limit * .56f; if (spin > 0) pull -= spin * .55f;
        if (vf > .6f) { stop = brake * fminf(c->s.brake * c->s.grip, limit); if (c->shift <= 0) stop += (1 - gas) * (.35f + turning / n->most * 1.6f); } else if (brake > 0 && vf > -9) pull -= brake * 5;
        float a = pull - stop; if (in->hand && v > .5f) a -= (drifting ? 2.2f : 4.5f) * (vf > 0 ? 1 : -1);
        a -= (c->s.drag * v * v * (1 - .35f * c->draft) + .12f * (v > .3f)) * (vf > 0 ? 1 : -1); c->ax += (a - c->ax) * fminf(1, 8 * dt); a -= G * c->pitch * .75f;
        vf += a * dt; if (stop > 0 && vf < 0) vf = 0;
        if (gas <= 0 && brake <= 0 && fabsf(vf) < .25f) vf = 0;
        /* each axle says how tight the bend may be; weight goes back with the gas and ahead with the brake */
        float share = clampf(.53f - .1f * c->ax / G, .3f, .72f), front = axle(limit, share, .53f, fabsf(pull) * (1 - n->rear) + stop * .6f), rear = axle(limit, 1 - share, .47f, fabsf(pull) * n->rear + stop * .4f);
        float loose = drifting ? .56f : 1, side = fabsf(vl), want = vf * c->steer / (4.6f * (1 + v * .032f)), most = fminf(front, rear * (drifting ? 1.9f : 1.14f)) / fmaxf(v, 4); if (in->hand) most *= 1.5f;
        want = clampf(want, -most, most); if (!drifting) want *= 1 - fminf(.6f, side * .05f); else if (side > 2) { want -= clampf(vl, -9, 9) * .035f * (1 - gas * .5f); want += c->turn * .10f; }
        c->turn += (want - c->turn) * fminf(1, (in->hand || drifting ? 5 : 9) * dt);
        float hold = rear * (in->hand ? .42f : side > 4 ? .82f : 1) * loose * dt * 1.04f; vl -= clampf(vl, -hold, hold);
        if (drifting && side > 3 && gas > .3f) vf += side * .12f * gas * dt * 9;      /* a slide keeps its speed */
        c->skid = clampf((side - 1.4f) * .22f + (brake > .9f && v > 10) * .3f + (spin > .5f && v < 14 ? .75f : 0), 0, 1);
    } else c->skid = 0;
    c->vf = vf; c->vl = vl; c->slip = v > 4 ? atan2f(vl, fabsf(vf)) : 0; c->vx = fx * vf + fz * vl; c->vz = fz * vf - fx * vl; c->yaw = wrap(c->yaw + c->turn * dt); fx = sinf(c->yaw); fz = cosf(c->yaw); c->x += c->vx * dt; c->z += c->vz * dt;
    float wall[2], al, y = ground_at(c->x, c->z, &c->seg, &c->lat, &al, wall), half = c->s.wid * .5f + .15f + fabsf(sinf(c->slip)) * .8f, over = 0;
    if (c->lat < half - wall[0]) over = half - wall[0] - c->lat; else if (c->lat > wall[1] - half) over = wall[1] - half - c->lat;
    c->scrape = fmaxf(0, c->scrape - dt * 4);
    if (over != 0 && wall[0] + wall[1] > 2 * half) {
        float rx = dirz[c->seg], rz = -dirx[c->seg], into = c->vx * rx + c->vz * rz; c->x += rx * over; c->z += rz * over; c->lat += over;
        if (into * over < 0) {
            c->vx -= rx * into * 1.22f; c->vz -= rz * into * 1.22f; float k = 1 - fminf(.22f, fabsf(into) * .011f) - dt * .3f; c->vx *= k; c->vz *= k; c->scrape = v > 6 ? 1 : c->scrape; if (fabsf(into) > 2.5f) { hit_wall(c, into); c->turn *= .5f; }
            float fwd = fx * dirx[c->seg] + fz * dirz[c->seg] >= 0 ? 0 : PI; c->yaw += clampf(wrap(atan2f(dirx[c->seg], dirz[c->seg]) + fwd - c->yaw), -2 * dt, 2 * dt);
        }
        y = ground_at(c->x, c->z, &c->seg, &c->lat, &al, NULL);
    }
    float d = al - c->along; if (town->closed) { if (d > tracklen / 2) d -= tracklen; if (d < -tracklen / 2) d += tracklen; }
    c->progress += d * g.dir; c->along = al;
    c->vy -= G * 1.35f * dt; float ny = c->y + c->vy * dt;
    if (ny <= y + .02f || (c->ground && ny < y + .10f && c->vy > -4)) {
        if (!c->ground && c->vy < -4.5f) c->bump = fmaxf(c->bump, 3);
        c->vy = clampf((y - c->y) / dt, -30, 30); c->y = y; c->ground = 1;
    } else { c->y = ny; c->ground = 0; }
    if (c->ground) { if ((ticks + (int)(c - cars)) & 1) lean(c, 2 * dt); } else c->pitch -= .18f * dt;
    c->spin += c->vf * dt / wr; if (c->spin > 2 * PI) c->spin -= 2 * PI; if (c->spin < 0) c->spin += 2 * PI;
    float r = c->shift > 0 ? n->idle + (c->rpm - n->idle) * .9f : fmaxf(turning, n->idle + gas * (n->red * .55f - n->idle) * clampf(1 - v / 9, 0, 1)); r = clampf(r, n->idle, n->most); c->rpm += (r - c->rpm) * fminf(1, 14 * dt);
    if (c->manual && c->human && c->gear < (int)n->ngear && c->rpm > n->most * .985f && gas > .5f && c->heat <= 0) { c->warm += dt; if (c->warm > (g.mode == M_DRAG ? 1.6f : 4)) { c->heat = 2.2f; c->warm = 0; g.events |= E_BLOWN; say(c->human - 1, "OVER REV", 1.5f); } } else c->warm = fmaxf(0, c->warm - dt);
}

/* ------------------------------------------------------------ rivals */
static void pilot(const Car *c, int way, float want, float may, Input *in) {
    float v = fmaxf(c->vf, 0), room, nearest = 1e9f; int far = node_from(c->seg, way, 6 + v * .40f), blocked = 0; room = fmaxf(fminf(fminf(node[far].left, node[far].right) - 1.7f, 9), 0);
    for (int k = 0; k < NCAR; k++) {
        const Car *o = &cars[k]; if (o == c || !o->on) continue;
        float gap = gap_to(c, o) * way * g.dir, gl = o->lat - c->lat; if (gap <= 0 || gap > 110) continue;
        float speed = (o->vx * dirx[o->seg] + o->vz * dirz[o->seg]) * way, reach = o->civil ? 14 + (v - speed) * 1.3f : 8 + v * .45f, wide = 2.6f + (o->s.wid - 1.8f);
        if (gap > reach || gap > nearest || fabsf(gl) > wide || speed > v + 2) continue;
        nearest = gap; float left = o->lat - wide - .6f, right = o->lat + wide + .6f;
        if (left < -room) want = right; else if (right > room) want = left; else want = gl > 0 || (gl == 0 && k & 1) ? left : right;
        blocked = fabsf(gl) < 1.7f && gap < (v - speed) * .7f + 3;
    }
    want = clampf(want, -room, room); float tx = node[far].p[0] + dirz[far] * want, tz = node[far].p[2] - dirx[far] * want, err = wrap(atan2f(tx - c->x, tz - c->z) - c->yaw);
    memset(in, 0, sizeof *in); in->steer = clampf(err * (2.3f + v * .06f), -1, 1); in->gas = v < may ? 1 : 0; in->brake = v > may + 2 ? clampf((v - may) * .18f, 0, 1) : 0;
    if (blocked && v > 12) { in->gas = 0; in->brake = fmaxf(in->brake, .6f); }
    if (fabsf(err) > 1.9f) { in->steer = err > 0 ? 1 : -1; in->gas = .6f; in->brake = 0; }
    in->nitro = !c->civil && c->tank > 0 && v < may - 14 && fabsf(err) < .06f && c->progress > 120 && ((int)(g.t * .23f + (c - cars) * .37f) & 1);
}
void autopilot(const Car *c, Input *in) { pilot(c, g.dir, c->line, fast[c->seg] * sqrtf(c->s.grip) * .97f, in); }
static void follow(Car *c, int way, float want, float may, float dt) {
    Input in; if (((ticks + (int)(c - cars)) & 3) == 0) { pilot(c, way, want, may, &in); c->ps = in.steer; c->pg = in.gas; c->pb = in.brake; c->pn = in.nitro; } else { memset(&in, 0, sizeof in); in.steer = c->ps; in.gas = c->pg; in.brake = c->pb; in.nitro = c->pn; }
    drive(c, &in, dt); float room = fmaxf(fminf(node[c->seg].left, node[c->seg].right) - 1.7f, 0);
    c->stuck = g.state == S_DRIVE && fabsf(c->vf) < 2 && may > 3 ? c->stuck + dt : 0; if (c->stuck > 2.5f || fabsf(c->lat) > node[c->seg].left + node[c->seg].right) { put_on_road(c, c->seg, clampf(c->line, -room, room), way); c->stuck = 0; }
}
static void think(Car *c, float dt) {
    float may = fast[c->seg] * sqrtf(c->s.grip) * (c->skill + g.level * .05f), lead = -1e9f; const Car *me = NULL;
    for (int k = 0; k < g.ncar; k++) if (cars[k].human && !cars[k].done && !cars[k].out && cars[k].progress > lead) { me = &cars[k]; lead = me->progress; }
    if (me && !c->human && !c->done && g.mode != M_TRIAL) may *= clampf(1 - (c->progress - me->progress) * .00045f, .88f, 1.07f);      /* a close race */
    if (c->done) may = fmaxf(town->closed ? 22 : 0, c->vf - 4);
    float want = c->line; if (g.mode != M_DRAG && !c->done) { int a = node_from(c->seg, g.dir, 30), b = node_from(c->seg, g.dir, 55); float bend = wrap(atan2f(dirx[b], dirz[b]) - atan2f(dirx[a], dirz[a])) * g.dir; want += clampf(bend * 7, -2.5f, 2.5f) * (g.dir > 0 ? 1 : -1); }
    follow(c, g.dir, want, may, dt);
}
/* what is left of a lap when it is driven well */
float par_time(const Spec *s) {
    float t = 0, v = 0; const CarNum *n = s->n; const float wr = n->wheel[2][3]; const float all = town->closed ? tracklen : g.distance > 0 ? g.distance : tracklen - 160; float gone = 0;
    for (int i = town->closed ? 0 : node_from(0, 1, 40); gone < all; i = wrapn(i + g.dir)) {
        int e = g.dir > 0 ? i : wrapn(i - 1); float d = start_of[e + 1] - start_of[e], a = 0; if (d <= 0) break;
        for (int k = 0; k < (int)n->ngear; k++) { float r = fmaxf(v / wr * n->gear[k] * s->final * 9.549f, n->idle * 2.5f); if (r < n->most) a = fmaxf(a, torque_at(s, r) * n->gear[k] * s->final * .85f / (wr * s->mass)); }
        v = fminf(sqrtf(fmaxf(v * v + 2 * d * (fminf(a, 9) * .92f - s->drag * v * v), 16)), fast[i] * sqrtf(s->grip) * .96f); t += d / v; gone += d;
    }
    return t;
}

/* ----------------------------------------------------------- traffic */
static int far_from_all(int seg, float least) {
    for (int k = 0; k < g.ncar; k++) if (cars[k].on) { float d = fabsf(start_of[seg] - cars[k].along); if (town->closed && d > tracklen / 2) d = tracklen - d; if (d < least) return 0; }
    for (int k = NRACER; k < NCAR; k++) if (cars[k].on) { float d = fabsf(start_of[seg] - cars[k].along); if (town->closed && d > tracklen / 2) d = tracklen - d; if (d < 45) return 0; }
    return 1;
}
static void civil_enter(Car *c) {                        /* somewhere ahead of a player, out of sight */
    const Car *p = &cars[g.party > 1 ? chance(g.party) : 0]; int s = node_from(p->seg, g.dir, 230 + chance(260)); if (node[s].left + node[s].right < 9 || !far_from_all(s, 190)) return;
    float drivewidth = fminf(node[s].left, node[s].right), lane = drivewidth > 6 ? 4.6f : 2.4f; int against = chance(100) < 45 && drivewidth > 4; Spec sp = c->s; int civil = c->civil; memset(c, 0, sizeof *c); c->s = sp; c->civil = civil; c->on = 1; c->way = against ? -g.dir : g.dir;
    c->lane = lane; c->cruise = 11 + chance(6); c->line = lane * c->way; put_on_road(c, s, c->line, (int)c->way); c->vf = c->cruise; c->vx = sinf(c->yaw) * c->vf; c->vz = cosf(c->yaw) * c->vf; c->gear = 2; c->clean = 1;
}
static void traffic(float dt) {
    for (int i = NRACER; i < NCAR; i++) {
        Car *c = &cars[i]; if (!c->civil) continue;
        if (!c->on) { if (g.traffic && g.state != S_GRID && chance(60) == 0) civil_enter(c); continue; }
        float gap = -1e9f; for (int k = 0; k < g.ncar; k++) if (cars[k].on && cars[k].human) gap = fmaxf(gap, -fabsf(gap_to(&cars[k], c)) + (gap_to(&cars[k], c) > 0 ? 260 : 0));
        if (gap < -90 && g.ncar && !g.attract) { c->on = 0; continue; }
        float may = fminf(c->cruise, fast[c->seg] * .8f), room = fminf(node[c->seg].left, node[c->seg].right) - 1.6f; if (c->bump > 5) c->stuck = -3; c->line = fminf(c->lane, fmaxf(room, .5f)) * c->way; follow(c, (int)c->way, c->line, c->stuck < 0 ? 2 : may, dt);
    }
}

/* ----------------------------------------------------- points of style */
static const Car *seen_by(int h) { for (int i = 0; i < g.ncar; i++) if (cars[i].human == h + 1) return &cars[i]; return NULL; }
void say(int h, const char *s, float t) { g.said++; for (int i = 0; i < NHUMAN; i++) if (h < 0 || h == i) { snprintf(g.text[i], sizeof g.text[i], "%s", s); g.message[i] = t; } }
static void award(Car *c, const char *what, int points) {
    int h = c->human - 1; if (h < 0 || g.attract || c->done) return;
    c->chain = c->combo > 0 ? fminf(c->chain + 1, 5) : 1; c->combo = 4; points = (int)(points * (.75f + .25f * c->chain)); c->style += points; c->tank = fminf(1, c->tank + points * .00022f); g.points[h] = points; g.award[h] = 1.8f; g.events |= E_STYLE; snprintf(g.what[h], sizeof g.what[h], "%s", what);
}
static void styles(Car *c, float dt) {
    if (c->combo > 0) c->combo -= dt;
    float s = fabsf(c->slip); const float v = hypotf(c->vx, c->vz);
    if (c->ground && s > .20f && s < 1.7f && v > 9) { c->drift += s * v * dt * (g.mode == M_DRIFT ? 22 : 9) * (1 + fminf(c->drifttime, 5) * .2f); c->drifttime += dt; c->lastdrift = 0; }
    else if (c->drifttime > 0) {
        c->lastdrift += dt; if (c->lastdrift > (g.mode == M_DRIFT ? .55f : .3f)) { if (c->drifttime > (g.mode == M_DRIFT ? .45f : .8f)) award(c, c->drifttime > 3 ? "ENDLESS SLIDE" : c->drifttime > 1.6f ? "BIG SLIDE" : "SLIDE", (int)c->drift); c->drift = c->drifttime = 0; }
    }
    if (!c->ground) c->air += dt; else { if (c->air > .45f && g.mode != M_DRIFT) award(c, c->air > .9f ? "BIG AIR" : "AIR", (int)(c->air * 420)); c->air = 0; }
    if (g.mode == M_DRIFT) return;
    c->near += dt; c->draft = 0;
    for (int k = 0; k < NCAR; k++) {
        const Car *o = &cars[k]; if (o == c || !o->on) continue;
        float d = gap_to(c, o), l = fabsf(o->lat - c->lat);
        if (o->civil && fabsf(d) < 3.2f && l < 3.1f && l > 1.5f && v > 24 && c->near > 1.2f && c->bump < 1) { c->near = 0; award(c, o->way * g.dir < 0 ? "CLOSE CALL, HEAD ON" : "CLOSE CALL", o->way * g.dir < 0 ? 260 : 150); }
        if (!o->civil && d > 4 && d < 26 && l < 1.6f && v > 30) { c->draft = 1; c->lane += dt; if (c->lane > 2.2f) { c->lane = 0; award(c, "SLIPSTREAM", 120); } }
    }
    c->clean += v > 15 ? v * dt : 0; if (c->clean > tracklen * .5f && town->closed) { c->clean = 0; award(c, "CLEAN DRIVE", 300); }
}

/* -------------------------------------------------------------- race */
static void collide(Car *a, Car *b) {
    float dx = b->x - a->x, dz = b->z - a->z; if (dx * dx + dz * dz > 100 || fabsf(a->y - b->y) > 1.8f) return;
    float fx = sinf(a->yaw), fz = cosf(a->yaw), l = dx * fz - dz * fx, f = dx * fx + dz * fz, ol = (a->s.wid + b->s.wid) * .5f - fabsf(l), of = (a->s.len + b->s.len) * .5f - fabsf(f); if (ol <= 0 || of <= 0) return;
    float nx, nz, o; if (ol < of) { o = ol; float s = l > 0 ? 1 : -1; nx = fz * s; nz = -fx * s; } else { o = of; float s = f > 0 ? 1 : -1; nx = fx * s; nz = fz * s; }
    float wa = b->s.mass / (a->s.mass + b->s.mass), wb = 1 - wa; a->x -= nx * o * wa; a->z -= nz * o * wa; b->x += nx * o * wb; b->z += nz * o * wb;
    float rel = (b->vx - a->vx) * nx + (b->vz - a->vz) * nz; if (rel >= 0) return;
    float j = -rel * 1.25f; a->vx -= nx * j * wa; a->vz -= nz * j * wa; b->vx += nx * j * wb; b->vz += nz * j * wb; if (-rel > 2) { hit_wall(a, rel); hit_wall(b, rel); }
}
/* signs, barriers and bins: they fly when a car hits them, and lie where they fall until the next race */
Prop props[NPROP]; int nprop; static uint16_t by_node[MAXNODE + 1], sorted[NPROP];
static void props_of(void) {
    const char *f = (const char *)town; const ThingRec *t = (const void *)(f + town->things); const ShapeRec *s = (const void *)(f + town->shapes); const VertRec *v = (const void *)(f + town->verts); nprop = 0; memset(props, 0, sizeof props);
    for (uint32_t i = 0; i < town->nthing; i++) {
        if (!(t[i].flags & 1)) continue;
        const int k = (t[i].flags >> 4) - 1; Prop *p = &props[k]; if (k >= nprop) nprop = k + 1; const ShapeRec *q = &s[shape_of(&t[i])]; float d, best = 1e30f; p->thing = i; memcpy(p->at, t[i].at, sizeof p->at);
        for (int n = 0; n < nnode; n++) { d = (node[n].p[0] - p->at[0]) * (node[n].p[0] - p->at[0]) + (node[n].p[2] - p->at[2]) * (node[n].p[2] - p->at[2]); if (d < best) { best = d; p->seg = n; } }
        for (int n = 0; n < q->nvert; n++) for (int a = 0; a < 3; a++) { const int16_t *c = v[q->vert + n].p; float w = fabsf(t[i].turn[a] * c[0] + t[i].turn[3 + a] * c[1] + t[i].turn[6 + a] * c[2]) * q->scale; if (w > p->half[a]) p->half[a] = w; }
    }
    int n = 0; for (int i = 0; i < nnode; i++) { by_node[i] = n; for (int k = 0; k < nprop; k++) if (props[k].half[1] > 0 && props[k].seg == i) sorted[n++] = k; } by_node[nnode] = n;
}
static void props_up(void) { for (int k = 0; k < nprop; k++) { Prop *p = &props[k]; p->hit = p->still = 0; p->x = p->at[0]; p->y = p->at[1]; p->z = p->at[2]; p->vx = p->vy = p->vz = p->tilt = p->tiltv = p->yaw = p->yawv = 0; } }
static void knock(Car *c) {
    const float fx = sinf(c->yaw), fz = cosf(c->yaw), v = hypotf(c->vx, c->vz); if (v < 1) return;
    for (int o = -1; o < 2; o++) {
        const int s = c->seg + o; if (s < 0 || s >= nnode) continue;
        for (int n = by_node[s]; n < by_node[s + 1]; n++) {
            Prop *p = &props[sorted[n]]; if (p->hit && !p->still) continue;
            const float dx = p->x - c->x, dz = p->z - c->z, r = p->hit ? .1f : clampf(fminf(p->half[0], p->half[2]), .1f, .6f); if (fabsf(dx) + fabsf(dz) > 6 || fabsf(p->y - p->half[1] - c->y) > 1.6f) continue;
            const float a = dx * fx + dz * fz, b = dx * fz - dz * fx; if (fabsf(a) > c->s.len * .5f + r || fabsf(b) > c->s.wid * .5f + r || p->hit) continue;      /* what lies already is driven over */
            const float heavy = clampf(p->half[0] * p->half[1] * p->half[2] * 8, .05f, 2), take = clampf(1.15f - heavy * .25f, .5f, 1.1f), d = v + .01f; p->hit = 1; p->still = 0; p->dx = c->vx / d; p->dz = c->vz / d;
            p->vx = c->vx * take + fz * b * 2.2f; p->vz = c->vz * take - fx * b * 2.2f; p->vy = fminf(1.6f + v * .13f, 7); p->tiltv = clampf(3 + v * .22f, 3, 11); p->yawv = clampf(b * 4, -5, 5);
            const float slow = 1 - clampf(heavy * .035f, .003f, .06f); c->vx *= slow; c->vz *= slow; c->clean = 0; if (c->human) g.events |= E_KNOCK;
        }
    }
}
static void props_fly(float dt) {
    for (int k = 0; k < nprop; k++) {
        Prop *p = &props[k]; if (!p->hit || p->still) continue;
        p->vy -= G * dt; p->x += p->vx * dt; p->y += p->vy * dt; p->z += p->vz * dt; p->tilt += p->tiltv * dt; p->yaw += p->yawv * dt;
        int s = p->seg; float lat, along, lim[2]; const float y = ground_at(p->x, p->z, &s, &lat, &along, lim), up = fabsf(cosf(p->tilt)), side = fabsf(sinf(p->tilt)), wide = fminf(p->half[0], p->half[2]) + .02f, low = y + p->half[1] * up + wide * side;       /* as high as the middle has to be */
        if (lat < -lim[0] - 1 || lat > lim[1] + 1) { const float o = lat < 0 ? 1 : -1, rx = dirz[s] * o, rz = -dirx[s] * o, in = p->vx * rx + p->vz * rz; if (in < 0) { p->vx -= rx * in * 1.4f; p->vz -= rz * in * 1.4f; } }
        if (p->y < low) {
            p->y = low; const float hard = -p->vy; p->vy = hard > 1.5f ? hard * .32f : 0; const float k_ = hard > 1.5f ? .72f : 1 - 3.5f * dt; p->vx *= k_; p->vz *= k_; p->yawv *= k_;
            if (hard > 1.5f) p->tiltv *= .7f; else { const float want = (floorf(p->tilt / PI) + .5f) * PI, d = want - p->tilt; p->tiltv = clampf(d * 9, -6, 6); if (fabsf(d) < .03f && p->vx * p->vx + p->vz * p->vz < .04f) { p->tilt = want; p->still = 1; } }
        }
    }
}
static float goal(void) { return town->closed ? tracklen : g.distance; }
static void rank(void) {
    for (int i = 0; i < g.ncar; i++) {
        cars[i].place = 1;
        for (int k = 0; k < g.ncar; k++) if (k != i) {
            const Car *a = &cars[i], *b = &cars[k]; int before;
            if (g.mode == M_DRIFT) before = b->style > a->style || (b->style == a->style && k < i);
            else if (a->out || b->out) before = a->out ? !b->out || b->out > a->out : 0;
            else if (a->done || b->done) before = b->done && (!a->done || b->finish < a->finish);
            else before = b->progress > a->progress || (b->progress == a->progress && k < i);
            cars[i].place += before;
        }
        g.order[cars[i].place - 1] = i;
    }
}
static int all_done(void) { for (int i = 0; i < g.ncar; i++) if (cars[i].human && !cars[i].done && !cars[i].out) return 0; return 1; }
static void finish(Car *c) { c->done = 1; c->finish = g.t; rank(); if (c->human) { char b[40]; snprintf(b, sizeof b, "PLACE %d", c->place); say(c->human - 1, g.mode == M_TRIAL || g.mode == M_DRIFT ? "FINISH" : b, 60); g.events |= E_LAP; } if (all_done()) { g.state = S_FINISH; g.count = 0; } }
static void lap_done(Car *c) {
    c->lap++; if (c->lap > 1) { if (!c->best || c->laptime < c->best) { c->best = c->laptime; if (c->human && c->lap > 2) say(c->human - 1, "BEST LAP", 2); } if (c->human) g.events |= E_LAP; }
    if (c->lap > 1) c->laptime = 0;
    if (g.mode == M_KNOCKOUT && c->lap > 1) {
        int in = 0, behind = -1, late = 0; for (int k = 0; k < g.ncar; k++) if (!cars[k].out) { in++; if (cars[k].lap < c->lap) { late++; behind = k; } }
        if (late == 1 && in > 1) {
            Car *o = &cars[behind]; o->out = c->lap; g.events |= E_OUT; if (o->human) say(o->human - 1, "YOU ARE OUT", 60); else { o->on = 0; char b[40]; snprintf(b, sizeof b, "%d CARS LEFT", in - 1); say(-1, b, 2); }
            if (in == 2) for (int k = 0; k < g.ncar; k++) if (!cars[k].out) finish(&cars[k]);
            if (all_done()) { g.state = S_FINISH; g.count = 0; }
        }
        return;
    }
    if (g.mode == M_DRIFT) return;
    if (c->lap > g.laps && !c->done) finish(c); else if (c->human && c->lap == g.laps && g.laps > 1) say(c->human - 1, "LAST LAP", 2);
}
void game_start(const Build *build, const CarNum *const *num, int n, const CarNum *const *civil, int ncivil) {
    g.dir = g.reverse && town->closed ? -1 : 1; if (!town->closed) { g.distance = fminf(g.mode == M_DRAG && g.laps < 2 ? 1000 : tracklen - 160, tracklen - 160); if (g.mode == M_CIRCUIT || g.mode == M_KNOCKOUT) g.mode = M_DRAG; }
    plan(); if (g.mode == M_TRIAL || g.mode == M_DRIFT) n = g.party > 1 ? g.party : 1;
    if (n > NRACER) n = NRACER;
    props_up(); g.ncar = n; memset(cars, 0, sizeof cars); const float line = town->closed ? 0 : 42; int from = town->closed ? 0 : node_from(0, 1, line);
    for (int i = 0; i < n; i++) {
        Car *c = &cars[i]; int slot = i < g.party ? n - g.party + i : i - g.party; c->b = build[i]; c->s = spec_of(num[i], &build[i]); c->on = 1; c->way = g.dir; c->gear = 1; c->human = i < g.party && !g.attract ? i + 1 : 0; c->manual = c->human && build[i].manual; c->tank = c->s.nitro > 0; c->clean = 0; c->rpm = c->s.n->idle;
        float back = 5 + slot * 6.5f, lat = slot & 1 ? 2.4f : -2.4f; if (g.mode == M_DRAG) { back = 4; lat = (slot - (n - 1) * .5f) * fminf(3.4f, (node[from].left + node[from].right - 3) / n); }
        int s = town->closed ? node_from(0, -g.dir, back) : node_from(0, 1, line - back); float room = fmaxf(0, fminf(node[s].left, node[s].right) - 1.3f); put_on_road(c, s, clampf(lat, -room, room), g.dir);
        float al = (c->along - (town->closed ? 0 : line)) * g.dir; if (town->closed) { if (al > tracklen / 2) al -= tracklen; if (al < -tracklen / 2) al += tracklen; }
        c->progress = al; c->line = g.mode == M_DRAG ? c->lat : ((i * 5) % 7 - 3) * .8f; c->skill = .90f + .022f * ((i * 3) % 4);
    }
    for (int i = 0; i < NCIVIL && ncivil; i++) { Car *c = &cars[NRACER + i]; const CarNum *q = civil[i % ncivil]; c->civil = 1 + i % ncivil; c->s = spec_of(q, NULL); c->s.torque[0] *= 1; }
    g.state = S_GRID; g.count = 3.99f; g.t = 0; g.limit = g.mode == M_DRIFT ? 90 : 0; for (int h = 0; h < NHUMAN; h++) { g.message[h] = g.award[h] = 0; g.camyaw[h] = cars[h < n ? h : 0].yaw; } dice += (uint32_t)(cars[0].x * 7) + g.mode; rank();
}
static void tick(const Input *in) {
    ticks++;
    if (g.state == S_GRID) {
        int before = (int)g.count; g.count -= TICK; if ((int)g.count != before && g.count > 0) g.events |= (int)g.count ? E_BEEP : E_GO;
        for (int i = 0; i < g.ncar; i++) { Car *c = &cars[i]; float w = c->s.n->idle + (c->human ? in[c->human - 1].gas : .55f) * (c->s.n->most - c->s.n->idle); c->rpm += (w - c->rpm) * (w > c->rpm ? .025f : .015f); c->gas = c->human ? in[c->human - 1].gas : .5f; c->skid = 0; }
        if (g.count < 1) {
            g.state = S_DRIVE; say(-1, "GO", 1);
            for (int i = 0; i < g.ncar; i++) { Car *c = &cars[i]; float r = c->rpm / c->s.n->red; if (c->human && r > .72f && r < .95f) { c->launch = 1.3f; say(c->human - 1, "PERFECT START", 1.4f); g.events |= E_PERFECT; } else if (c->human && r > 1.05f) c->shift = .5f; }
        }
        return;
    }
    g.t += TICK;
    for (int i = 0; i < g.ncar; i++) {
        Car *c = &cars[i]; if (!c->on) continue;
        c->before = c->progress; if (c->human && !c->done && !c->out && !g.attract) { drive(c, &in[c->human - 1], TICK); styles(c, TICK); } else if (c->out) { Input stop = { .brake = 1 }; if (c->vf < 1) stop.brake = 0; drive(c, &stop, TICK); } else think(c, TICK);
        c->laptime += TICK; float w = goal(); if (town->closed) { if (c->progress >= c->lap * w && c->before < c->lap * w) lap_done(c); } else if (!c->done && c->progress >= w) finish(c);
    }
    traffic(TICK); for (int i = 0; i < NCAR; i++) if (cars[i].on) knock(&cars[i]);
    props_fly(TICK);
    for (int i = 0; i < NCAR; i++) if (cars[i].on) for (int k = i + 1; k < NCAR; k++) if (cars[k].on) collide(&cars[i], &cars[k]);
    if (g.mode == M_DRIFT && g.state == S_DRIVE && g.t >= g.limit) for (int i = 0; i < g.ncar; i++) if (!cars[i].done) { if (cars[i].drifttime > .45f) award(&cars[i], "LAST SLIDE", (int)cars[i].drift); finish(&cars[i]); }
    rank();
}
void game_drive(const Input *in, float dt) {
    static float rest; rest = fminf(rest + dt, .1f); Input now[NHUMAN]; memcpy(now, in, sizeof now);
    while (rest >= TICK) { rest -= TICK; tick(now); for (int h = 0; h < NHUMAN; h++) now[h].up_shift = now[h].down_shift = 0; }
    for (int h = 0; h < NHUMAN; h++) {
        const Car *c = seen_by(h); if (!c) c = &cars[0];
        if (g.message[h] > 0) g.message[h] -= dt;
        if (g.award[h] > 0) g.award[h] -= dt;
        if (h < g.party && c->bump > 6) g.events |= E_CRASH; else if (h < g.party && c->bump > 2.5f) g.events |= E_THUD;
        float lagged = clampf(c->slip * .45f, -.5f, .5f); g.camyaw[h] = wrap(g.camyaw[h] + wrap(c->yaw + lagged - g.camyaw[h]) * fminf(1, 7 * dt));
    }
    for (int i = 0; i < NCAR; i++) cars[i].bump = 0;
    if (g.state == S_FINISH) g.count += dt;
}
