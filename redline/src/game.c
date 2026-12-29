/* Driving, rivals and the rules of the races. All constants are our own; the numbers of a car come from its file.
   (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <string.h>
#include "game.h"
Game g; Car cars[NCAR];
const TrackHead *trk; const NodeRec *node; int nnode; float tracklen;
#define MAXNODE 6000
float dirx[MAXNODE], dirz[MAXNODE], start_of[MAXNODE + 1], fast[MAXNODE];        /* fast: speed the bend allows at grip 1 */
#define G 9.81f

static int ticks; static uint32_t dice = 9001;
int chance(int n) { dice = dice * 1103515245 + 12345; return (dice >> 16) % n; }
int node_from(int seg, int way, float dist) {
    for (int k = 0; dist > 0 && k < nnode; k++) { int e = way > 0 ? seg : wrapn(seg - 1); dist -= start_of[e + 1] - start_of[e]; seg = wrapn(seg + way); }
    return seg;
}
float gap_to(const Car *a, const Car *b) { float d = (b->along - a->along) * g.dir; return d - tracklen * floorf(d / tracklen + 0.5f); }

int track_check(const void *file, uint32_t size) {
    const TrackHead *h = file;
    if (size < sizeof *h || memcmp(h->magic, "RLT3", 4) || h->size > size || h->nnode < 8 || h->nnode > MAXNODE || !h->nblock) return -1;
    if (h->nodes + h->nnode * sizeof(NodeRec) > size || h->nmover > 64 || h->blocks + (h->nblock + h->nmover) * sizeof(BlockRec) > size || h->texdata + h->texbytes > size) return -1;
    if (h->panel + h->npanel > h->ntex || h->clouds >= h->ntex || h->npanel > 16) return -1;
    const NodeRec *n = (const NodeRec *)((const char *)file + h->nodes);
    for (uint32_t i = 0; i < h->nnode; i++) if (n[i].block >= h->nblock || !(n[i].left + n[i].right > 1)) return -1;
    const MoverRec *m = (const MoverRec *)((const char *)file + h->movers);
    if (h->nmover && (h->movers & 3 || h->movers + h->nmover * sizeof *m > size)) return -1;
    for (uint32_t i = 0; i < h->nmover; i++) if (!m[i].nkey || m[i].nkey > 65536 || !(m[i].step > 0) || m[i].at & 3 || m[i].at > size || h->movers + m[i].at + m[i].nkey * 28 > size) return -1;
    return 0;
}

/* how fast every bend can be taken, with room to brake before it, in the direction of the race */
static void plan(void) {
    for (int i = 0; i < nnode; i++) {
        int a = wrapn(i - 3), b = wrapn(i + 3);
        float bend = fabsf(wrap(atan2f(dirx[b], dirz[b]) - atan2f(dirx[a], dirz[a]))), len = 0;
        for (int k = a; k != b; k = wrapn(k + 1)) len += start_of[k + 1] - start_of[k];
        fast[i] = fminf(120, sqrtf(12.5f / (bend / fmaxf(len, 1) + 1e-4f)));
    }
    for (int k = 2 * nnode, i = 0; k--; i = wrapn(i - g.dir)) {
        int next = wrapn(i + g.dir), s = g.dir > 0 ? i : next;
        fast[i] = fminf(fast[i], sqrtf(fast[next] * fast[next] + 2 * 8.5f * (start_of[s + 1] - start_of[s])));
    }
}
void track_use(const void *file) {
    trk = file; node = (const NodeRec *)((const char *)file + trk->nodes); nnode = trk->nnode;
    start_of[0] = 0;
    for (int i = 0; i < nnode; i++) {
        const float *p = node[i].p, *q = node[wrapn(i + 1)].p, *r = node[i].r;
        float l = hypotf(r[0], r[2]); if (l < 1e-4f) l = 1;
        dirx[i] = -r[2] / l; dirz[i] = r[0] / l;
        start_of[i + 1] = start_of[i] + sqrtf((q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]) + (q[2] - p[2]) * (q[2] - p[2]));
    }
    tracklen = start_of[nnode];
    if (!g.dir) g.dir = 1;
    plan();
}
void ahead_of(int seg, float *fx, float *fz) { *fx = dirx[seg]; *fz = dirz[seg]; }

static float across(const NodeRec *n, float lat, int *rough) {
    float u = clampf((lat + n->left) / (n->left + n->right), 0, 1); u = clampf((u - 0.01f) / 0.98f, 0, 1) * (PROFILE - 1);
    int i = (int)u; if (i > PROFILE - 2) i = PROFILE - 2;
    *rough = n->rough >> (int)(u + 0.5f) & 1; u -= i;
    return n->p[1] + (n->h[i] * (1 - u) + n->h[i + 1] * u) * 0.01f;
}
/* Finds the piece of road at or near *seg. limit: how far the walls are to the left and right of the middle line */
float ground_at(float x, float z, int *seg, float *lat, float *along, int *rough, float *limit) {
    int s = *seg; float d0 = 0, d1 = 0;
    for (int k = 0; k < 24; k++) {
        int e = wrapn(s + 1);
        d0 = (x - node[s].p[0]) * dirx[s] + (z - node[s].p[2]) * dirz[s];
        d1 = (x - node[e].p[0]) * dirx[e] + (z - node[e].p[2]) * dirz[e];
        if (d0 < 0 && k < 23) s = wrapn(s - 1); else if (d1 > 0) s = e; else break;
    }
    const NodeRec *a = &node[s], *b = &node[wrapn(s + 1)];
    float t = clampf(d0 / fmaxf(d0 - d1, 1e-3f), 0, 1), l[2];
    for (int k = 0; k < 2; k++) { const NodeRec *n = k ? b : a; int i = k ? wrapn(s + 1) : s; l[k] = (x - n->p[0]) * dirz[i] - (z - n->p[2]) * dirx[i]; }
    float w = l[0] + (l[1] - l[0]) * t; int r0, r1;
    float y = across(a, w, &r0) * (1 - t) + across(b, w, &r1) * t;
    *seg = s; *lat = w; *along = start_of[s] + (start_of[s + 1] - start_of[s]) * t; *rough = t < 0.5f ? r0 : r1;
    if (limit) { limit[0] = a->left + (b->left - a->left) * t; limit[1] = a->right + (b->right - a->right) * t; }
    return y;
}

static void place(Car *c) {                              /* after a change of the position */
    int r; float a; c->y = ground_at(c->x, c->z, &c->seg, &c->lat, &a, &r, NULL); c->along = a; c->rough = r; c->ground = 1; c->vy = 0;
}
void put_on_road(Car *c, int seg, float lat, int way) {
    const NodeRec *n = &node[seg];
    c->seg = seg; c->x = n->p[0] + dirz[seg] * lat; c->z = n->p[2] - dirx[seg] * lat; c->yaw = atan2f(dirx[seg] * way, dirz[seg] * way);
    c->vx = c->vz = c->vf = c->vl = c->turn = 0; place(c);
}

void lean(Car *c, float dt) {                            /* as the ground lies */
    int s = c->seg, r; float q, w, fx = sinf(c->yaw), fz = cosf(c->yaw);
    float f = ground_at(c->x + fx * 1.4f, c->z + fz * 1.4f, &s, &w, &q, &r, NULL), b = ground_at(c->x - fx * 1.4f, c->z - fz * 1.4f, &s, &w, &q, &r, NULL);
    float e = ground_at(c->x + fz * 0.8f, c->z - fx * 0.8f, &s, &w, &q, &r, NULL), l = ground_at(c->x - fz * 0.8f, c->z + fx * 0.8f, &s, &w, &q, &r, NULL), k = fminf(1, 14 * dt);
    c->pitch += (clampf((f - b) / 2.8f, -0.6f, 0.6f) - c->pitch) * k; c->roll += (clampf((e - l) / 1.6f, -0.5f, 0.5f) - c->roll) * k;
}
/* a car without a description */
static const Phys plain = {
    .up = { 0, 0.235f, 0.315f, 0.42f, 0.565f, 0.755f, 99 }, .revs = { 4.6f, 4.17f, 3.1f, 2.33f, 1.73f, 1.29f, 0.96f }, .pull = { 1.1f, 1, 0.745f, 0.56f, 0.415f, 0.31f, 0.23f },
    .torque = { .70f, .72f, .74f, .76f, .79f, .81f, .83f, .85f, .87f, .89f, .91f, .92f, .94f, .95f, .96f, .97f, .98f, .99f, 1, 1, 1, 1, 1, .99f, .98f, .97f, .96f, .95f, .92f, .88f, .84f, .80f },
    .top = 1, .accel = 0.99f, .drag = 0.19f, .idle = 0.15f, .shift = 0.16f, .brake = 11.5f, .front_brake = 0.6f, .front_grip = 0.5f, .transfer = 0.4f, .down = 0.0013f, .coast = 0.3f, .circle = 5,
    .gas_on = 6, .gas_off = 10, .brake_on = 12, .brake_off = 10, .steer_in = 4.5f, .steer_out = 8, .ngear = 6, .abs = 1
};
/* what the engine gives in this gear; x: speed as the description counts it */
static float engine(const Phys *p, int gear, float x) {
    float r = fmaxf(x * p->revs[gear], p->idle); if (r > 1.02f) return 0;
    r = fminf(r, 1) * (TORQUE - 1); int i = (int)r; if (i > TORQUE - 2) i = TORQUE - 2; r -= i;
    return p->pull[gear] * (p->torque[i] * (1 - r) + p->torque[i + 1] * r);
}
static float toward(float now, float want, float on, float off) { return now + clampf(want - now, -off, on); }
/* what is left of the grip of an axle for turning; share: of the weight on it now, own: at rest, used: m/s2 it drives or brakes */
static float axle(float limit, float share, float own, float used) {
    float u = fminf(0.88f * used / (limit * share), 0.92f); return limit * share / own * sqrtf(1 - u * u);
}
void drive(Car *c, float steer, float gas, float brake, int hand, float dt) {
    const Phys *p = c->s.p ? c->s.p : &plain;
    float fx = sinf(c->yaw), fz = cosf(c->yaw);
    float vf = c->vx * fx + c->vz * fz, vl = c->vx * fz - c->vz * fx, v = fabsf(vf);
    float wheel = fabsf(steer) > fabsf(c->steer) && steer * c->steer >= 0 ? p->steer_in : p->steer_out;
    c->steer += clampf(steer - c->steer, -wheel * dt, wheel * dt); c->hand = hand;
    gas = c->gas = toward(c->gas, gas, p->gas_on * dt, p->gas_off * dt); brake = c->brake = toward(c->brake, brake, p->brake_on * dt, p->brake_off * dt);
    float x = v * p->top / c->s.top, strong = c->s.accel / p->accel;
    if (c->ground) {
        float grip = c->s.grip * (c->rough ? 0.62f : 1) * (c->flat > 0 ? 0.72f : 1), limit = 13.5f * grip * (1 + p->down * v * v / G), a = 0, pull = 0, stop = 0;
        if (c->shift > 0) c->shift -= dt;
        else if (gas > 0 && vf > -1) pull = gas * strong * engine(p, c->gear, x);
        else if (gas > 0) pull = 14;                     /* from reverse: stops first */
        if (c->flat > 0) { c->flat -= dt; pull *= 0.6f; if (vf > 14) stop += 1.5f + (vf - 14) * 0.12f; }      /* on the rims */
        if (vf > 0.6f) {
            float b = brake * fminf(p->brake * c->s.grip, limit); if (!p->abs && brake > 0.95f) b *= 0.88f;      /* the wheels lock */
            stop += b;
            if (c->shift <= 0) stop += (1 - gas) * p->coast * strong * engine(p, c->gear, x) * fminf(1, v * 0.15f);
        } else if (brake > 0 && vf > -9) pull -= brake * 5;
        a = pull - stop;
        if (hand && v > 0.5f) a -= 5 * (vf > 0 ? 1 : -1);
        float air = strong * p->drag * x * x; if (c->rough) air *= 3.3f;
        a -= (air + 0.25f * (v > 0.3f) * fmaxf(1 - x / p->top, 0)) * (vf > 0 ? 1 : -1);
        c->ax += (a - c->ax) * fminf(1, 8 * dt);
        a -= G * c->pitch * 0.8f;                        /* uphill */
        vf += a * dt; if (stop > 0 && vf < 0) vf = 0;
        if (gas <= 0 && brake <= 0 && fabsf(vf) < 0.25f) vf = 0;
        /* turning: the wheels ask for a circle, each axle says how tight it may be. Weight goes back with the gas and ahead with the brake */
        float share = clampf(p->front_grip - p->transfer * 0.25f * c->ax / G, 0.25f, 0.75f), power = fabsf(pull);
        float front = axle(limit, share, p->front_grip, power * p->front_drive + stop * p->front_brake), rear = axle(limit, 1 - share, 1 - p->front_grip, power * (1 - p->front_drive) + stop * (1 - p->front_brake));
        float want = vf * c->steer / (p->circle * (1 + v * 0.035f)), most = fminf(front, rear * 1.12f) / fmaxf(v, 4);
        if (hand) most *= 1.35f;
        want = clampf(want, -most, most) * (1 - fminf(0.6f, fabsf(vl) * 0.05f));      /* sideways the front wheels already point the way */
        c->turn += (want - c->turn) * fminf(1, (hand ? 5 : 9) * dt);
        float hold = rear * (hand ? 0.45f : fabsf(vl) > 5 ? 0.85f : 1) * dt * 1.04f;
        vl -= clampf(vl, -hold, hold);
        c->skid = c->rough ? 0 : clampf((fabsf(vl) - 1.2f) * 0.25f + (brake > 0.9f && v > 8) * (p->abs ? 0.35f : 0.6f) + (gas > 0.9f && v < 7 && v > 0.5f) * 0.6f, 0, 1);
    } else c->skid = 0;
    c->vf = vf; c->vl = vl;
    c->vx = fx * vf + fz * vl; c->vz = fz * vf - fx * vl;    /* the car keeps its way when the nose turns; the tyres bring it round */
    c->yaw = wrap(c->yaw + c->turn * dt); fx = sinf(c->yaw); fz = cosf(c->yaw);
    c->x += c->vx * dt; c->z += c->vz * dt;
    float wall[2], al; int rough;
    float y = ground_at(c->x, c->z, &c->seg, &c->lat, &al, &rough, wall);
    float half = c->s.wid * 0.5f + 0.2f, over = 0;
    if (c->lat < half - wall[0]) over = half - wall[0] - c->lat; else if (c->lat > wall[1] - half) over = wall[1] - half - c->lat;
    if (over != 0 && wall[0] + wall[1] > 2 * half) {     /* the wall gives a little and takes speed */
        float rx = dirz[c->seg], rz = -dirx[c->seg], into = c->vx * rx + c->vz * rz;
        c->x += rx * over; c->z += rz * over; c->lat += over;
        if (into * over < 0) {
            c->vx -= rx * into * 1.25f; c->vz -= rz * into * 1.25f;
            float k = 1 - fminf(0.25f, fabsf(into) * 0.012f) - dt * 0.35f; c->vx *= k; c->vz *= k;
            if (fabsf(into) > 3) { c->bump = fmaxf(c->bump, fabsf(into)); c->turn *= 0.5f; }
            /* the nose turns along the wall */
            float fwd = fx * dirx[c->seg] + fz * dirz[c->seg] >= 0 ? 0 : PI;
            c->yaw += clampf(wrap(atan2f(dirx[c->seg], dirz[c->seg]) + fwd - c->yaw), -2 * dt, 2 * dt);
        }
        y = ground_at(c->x, c->z, &c->seg, &c->lat, &al, &rough, NULL);
    }
    float d = al - c->along; if (d > tracklen / 2) d -= tracklen; if (d < -tracklen / 2) d += tracklen;
    c->progress += d * g.dir; c->along = al; c->rough = rough;
    c->vy -= G * 1.4f * dt; float ny = c->y + c->vy * dt;
    if (ny <= y + 0.02f || (c->ground && ny < y + 0.12f && c->vy > -4)) {
        if (!c->ground && c->vy < -5) c->bump = fmaxf(c->bump, 3.5f);
        c->vy = clampf((y - c->y) / dt, -30, 30); c->y = y; c->ground = 1;
    } else { c->y = ny; c->ground = 0; }
    if (c->ground) { if ((ticks + (int)(c - cars)) & 1) lean(c, 2 * dt); } else c->pitch -= 0.25f * dt;
    c->spin += c->vf * dt / 0.33f; if (c->spin > 2 * PI) c->spin -= 2 * PI; if (c->spin < 0) c->spin += 2 * PI;
    if (c->gear < 1) c->gear = 1;
    if (c->gear > (int)p->ngear) c->gear = p->ngear;
    x = fabsf(c->vf) * p->top / c->s.top;
    if (x > p->up[c->gear] && c->gear < (int)p->ngear) { c->gear++; c->shift = p->shift; } else while (c->gear > 1 && x < p->up[c->gear - 1] * 0.8f) c->gear--;
    float w = c->vf < -0.5f ? x * p->revs[0] : x * p->revs[c->gear]; w = clampf(w, p->idle + (fabsf(c->vf) < 4 ? 0.5f * c->gas : 0), 1);
    c->rpm += (w - c->rpm) * fminf(1, 12 * dt);
}

/* drives along the road: WANT metres beside the middle, at most MAY fast; avoid: goes round whoever is in the way */
void pilot(const Car *c, int way, float want, float may, int avoid, float *steer_, float *gas_, float *brake_) {
    float v = fmaxf(c->vf, 0); int far = node_from(c->seg, way, 7 + v * 0.42f), blocked = 0;
    float room = fmaxf(fminf(fminf(node[far].left, node[far].right) - 1.8f, avoid ? 5.5f : 9), 0), nearest = 1e9f;
    for (int k = 0; k < NCAR && avoid; k++) {
        const Car *o = &cars[k]; if (o == c || !o->on) continue;
        float gap = gap_to(c, o) * way * g.dir, gl = o->lat - c->lat; if (gap <= 0 || gap > 120) continue;
        float speed = (o->vx * dirx[o->seg] + o->vz * dirz[o->seg]) * way, reach = o->role == R_CIVIL || o->cop == C_BLOCK ? 12 + (v - speed) * 1.25f : 8 + v * 0.45f, wide = o->cop == C_BLOCK ? 3.6f : 2.6f + (o->s.wid - 1.8f);
        if (gap > reach || gap > nearest || fabsf(gl) > wide || speed > v + 2) continue;
        nearest = gap; float left = o->lat - wide - 0.6f, right = o->lat + wide + 0.6f;
        if (left < -room) want = right; else if (right > room) want = left; else want = gl > 0 || (gl == 0 && k & 1) ? left : right;
        blocked = fabsf(gl) < 1.7f && gap < (v - speed) * 0.7f + 3;
    }
    if (avoid && c->role == R_RACER) for (int k = 0; k < NSPIKES; k++) {       /* who has seen the spikes goes round them */
        const Spikes *s = &spikes[k]; if (!s->on || !(s->sees >> (c - cars) & 1)) continue;
        float d = (s->along - c->along) * way; if (d < -tracklen / 2) d += tracklen; if (d > tracklen / 2) d -= tracklen;
        if (d > -2 && d < 25 + v * 1.7f && fabsf(want - s->lat) < s->half + 1.6f) want = s->lat + (s->lat > 0 ? -1 : 1) * (s->half + 1.7f);
    }
    if (avoid && c->role != R_CIVIL) for (int k = 0; k < NBARRELS; k++) {
        const Barrel *b = &barrels[k]; if ((b->on != B_FALLS && b->on != B_ROLLS) || !(b->sees >> (c - cars) & 1)) continue;
        float d = (b->along - c->along) * way; if (d < -tracklen / 2) d += tracklen; if (d > tracklen / 2) d -= tracklen;
        if (d > -2 && d < 20 + v * 1.7f && fabsf(want - b->lat) < 3) want = b->lat + (b->lat > 0 ? -3.2f : 3.2f);
    }
    want = clampf(want, -room, room);
    float tx = node[far].p[0] + dirz[far] * want, tz = node[far].p[2] - dirx[far] * want;
    float err = wrap(atan2f(tx - c->x, tz - c->z) - c->yaw), steer = clampf(err * (2.2f + v * 0.06f), -1, 1);
    float gas = v < may ? 1 : 0, brake = v > may + 2 ? clampf((v - may) * 0.18f, 0, 1) : 0;
    if (blocked && v > 12) { gas = 0; brake = fmaxf(brake, 0.6f); }
    if (fabsf(err) > 1.9f) { steer = err > 0 ? 1 : -1; gas = 0.6f; brake = 0; }
    if (c->hold > 0) { gas = 0; brake = c->vf > 0.5f; }
    *steer_ = steer; *gas_ = gas; *brake_ = brake;
}
void follow(Car *c, int way, float want, float may, int avoid, float dt) {
    float room = fmaxf(fminf(node[c->seg].left, node[c->seg].right) - 1.8f, 0);
    if (((ticks + (int)(c - cars)) & 3) == 0) pilot(c, way, want, may, avoid, &c->ps, &c->pg, &c->pb);      /* thirty decisions a second are enough */
    drive(c, c->ps, c->pg, c->pb, 0, dt);
    c->stuck = g.state != S_GRID && fabsf(c->vf) < 2 && c->hold <= 0 && may > 3 ? c->stuck + dt : 0;
    if (c->stuck > 2.5f || fabsf(c->lat) > node[c->seg].left + node[c->seg].right) { put_on_road(c, c->seg, clampf(c->line, -room, room), way); c->stuck = 0; }
}
static void think(Car *c, float dt) {
    float skill = c->skill + g.level;
    if (g.cops && !c->human) skill *= 0.86f;             /* or nobody would catch them */
    if (g.mode == M_PATROL) { float d = fabsf(gap_to(&cars[0], c)); c->warm = clampf(c->warm + (d < 90 ? dt : -dt * 0.4f), 0, 4); skill = c->done ? 0 : 0.56f + 0.05f * c->warm; }
    float may = fast[c->seg] * sqrtf(c->s.grip) * skill * (c->flat > 0 ? 0.8f : 1), want = c->line;
    const Car *me = g.party ? NULL : &cars[0]; for (int h = 0; h < g.party; h++) { const Car *q = &cars[g.who[h].car]; if (g.who[h].role == R_RACER && !q->done && !q->out && (!me || q->progress > me->progress)) me = q; }
    if (c->ai == 1 && g.mode != M_TRIAL && g.mode != M_PATROL && me && !me->done) {      /* a close race: who is far ahead takes it easier */
        float lead = c->progress - me->progress; may *= clampf(1 - lead * 0.0004f, 0.90f, 1.06f);
    }
    if (g.mode == M_PATROL && c->done) { may = fmaxf(0, c->vf - 5); want = 7; }                  /* pulls over */
    follow(c, g.dir, want, may, !(g.mode == M_PATROL && c->done), dt);
}
float par_time(const Spec *s) {
    const Phys *p = s->p ? s->p : &plain; float t = 0, v = s->top * 0.5f, k = p->top / s->top, strong = s->accel / p->accel;
    for (int round = 0; round < 2; round++) for (int n = 0, i = 0; n < nnode; n++, i = wrapn(i + g.dir)) {      /* the first round only for the speed at the line */
        int e = g.dir > 0 ? i : wrapn(i - 1); float d = start_of[e + 1] - start_of[e], x = v * k, best = 0;
        for (int gear = 1; gear <= (int)p->ngear; gear++) best = fmaxf(best, engine(p, gear, x));
        float u = v * v + 2 * d * strong * 0.95f * (best - p->drag * x * x); v = fminf(fminf(sqrtf(fmaxf(u, 25)), fast[i] * sqrtf(s->grip) * 0.95f), s->top); if (round) t += d / v;
    }
    return t;
}

static void collide(Car *a, Car *b) {
    float dx = b->x - a->x, dz = b->z - a->z; if (dx * dx + dz * dz > 36 || fabsf(a->y - b->y) > 1.6f) return;
    float fx = sinf(a->yaw), fz = cosf(a->yaw), l = dx * fz - dz * fx, f = dx * fx + dz * fz;
    float ol = (a->s.wid + b->s.wid) * 0.5f - fabsf(l), of = (a->s.len + b->s.len) * 0.5f - fabsf(f);
    if (ol <= 0 || of <= 0) return;
    float nx, nz, o; if (ol < of) { o = ol; float s = l > 0 ? 1 : -1; nx = fz * s; nz = -fx * s; } else { o = of; float s = f > 0 ? 1 : -1; nx = fx * s; nz = fz * s; }
    float ma = a->s.mass, mb = b->s.mass, wa = mb / (ma + mb), wb = 1 - wa;
    a->x -= nx * o * wa; a->z -= nz * o * wa; b->x += nx * o * wb; b->z += nz * o * wb;
    float rel = (b->vx - a->vx) * nx + (b->vz - a->vz) * nz; if (rel >= 0) return;
    float j = -rel * 1.3f; a->vx -= nx * j * wa; a->vz -= nz * j * wa; b->vx += nx * j * wb; b->vz += nz * j * wb;
    if (-rel > 2) { a->bump = fmaxf(a->bump, -rel); b->bump = fmaxf(b->bump, -rel); }
    world_hit(a, b, -rel);
}

static void rank(void);
int party_car(int h) { int n = 0; for (int k = 0; k < h; k++) n += g.who[k].role == g.who[h].role; return g.who[h].role == R_COP ? COP + n : n; }
int watched(int h) {
    int i = g.who[h].car; if (cars[i].on) return i;
    for (int k = 0; k < g.ncar; k++) if (cars[k].place == 1) return k;
    return i;
}
static void line_up(Car *c, float back, float lat) {
    int s = node_from(0, -g.dir, back); float room = fmaxf(0, fminf(node[s].left, node[s].right) - 1.5f); put_on_road(c, s, clampf(lat, -room, room), g.dir);
    c->gear = 1; c->on = 1; c->way = g.dir; c->health = 1; float al = c->along * g.dir; if (al > tracklen / 2) al -= tracklen; if (al < -tracklen / 2) al += tracklen; c->progress = al;
}
void game_start(const Spec *spec, const int *model, const int *skins, int n) {
    g.dir = g.reverse ? -1 : 1; plan();
    if (g.mode == M_TRIAL || g.mode == M_GETAWAY) n = 1;
    if (g.mode == M_PATROL && n > NOFFENDER + 1) n = NOFFENDER + 1;
    g.ncar = n; memset(cars, 0, sizeof cars);
    if (g.ghosttrack != g.track || g.ghostrev != g.reverse) { g.nghost = 0; g.ghosttime = 0; g.ghosttrack = g.track; g.ghostrev = g.reverse; }
    for (int i = 0; i < NCAR; i++) { cars[i].s = spec[i]; cars[i].model = model[i]; cars[i].skin = skins[i]; }
    for (int i = 0; i < n; i++) {
        Car *c = &cars[i]; int slot = n - 1 - i;         /* the player starts last... but one: the grid is short */
        if (i == 0) slot = n > 2 ? n - 1 : 0; else slot = i - 1;
        c->ai = i > 0; c->gear = 1; c->on = 1; c->way = g.dir; c->health = 1;
        float back = 8 + slot * 7.0f, lat = slot & 1 ? 2.6f : -2.6f; int s = 0;
        s = g.mode == M_PATROL && i ? node_from(0, g.dir, 140 + (i - 1) * (tracklen - 200) / NOFFENDER) : node_from(0, -g.dir, back);
        float room = fmaxf(0, fminf(node[s].left, node[s].right) - 1.5f); put_on_road(c, s, clampf(lat, -room, room), g.dir);
        float al = c->along * g.dir; if (al > tracklen / 2) al -= tracklen; if (al < -tracklen / 2) al += tracklen;
        c->progress = al; c->line = ((i * 5) % 7 - 3) * 0.9f; c->skill = 0.93f + 0.022f * ((i * 3) % 5);
    }
    g.cops = 0; if (!g.party) cars[0].human = 1;
    for (int h = 0; h < g.party; h++) {                  /* the players behind the rivals, the police behind all */
        Human *w = &g.who[h]; w->car = party_car(h); w->look = w->crash = w->arrests = 0; w->message = w->far = 0; Car *c = &cars[w->car]; c->human = h + 1; c->ai = 0; if (w->role == R_COP) line_up(c, 8 + n * 7 + 24 + g.cops * 7, g.cops & 1 ? 2.2f : -2.2f), g.cops++;
    }
    for (int i = 0; i < n && g.party; i++) line_up(&cars[i], 8 + (n - 1 - i) * 7, i & 1 ? 2.6f : -2.6f);
    for (int h = 0; h < g.party; h++) g.who[h].camyaw = cars[g.who[h].car].yaw;
    g.arrests = 0; g.quota = g.cops ? (int)fminf(2 + n * g.laps, 5 + 2 * g.laps) : 0;
    g.state = S_GRID; g.count = 3.99f; g.t = 0; g.nrec = 0; g.message = 0; g.newbest = 0; g.camyaw = cars[0].yaw; g.look = 0;
    dice += (uint32_t)(g.camyaw * 1000) + g.track * 77 + g.mode; world_start(); rank();
}

void say(const char *s, float t) { snprintf(g.text, sizeof g.text, "%s", s); g.message = t; for (int h = 0; h < g.party; h++) put_text(&g.who[h], s, t); }
void put_text(Human *h, const char *s, float t) { snprintf(h->text, sizeof h->text, "%s", s); h->message = t; }
void tell(const Car *c, const char *s, float t) { if (g.party) { if (c->human) put_text(&g.who[c->human - 1], s, t); } else if (c == &cars[0]) say(s, t); }

static void rank(void) {
    for (int i = 0; i < g.ncar; i++) {
        cars[i].place = 1;
        for (int k = 0; k < g.ncar; k++) if (k != i) {
            const Car *a = &cars[i], *b = &cars[k]; int before;
            if (a->out || b->out) before = a->out ? !b->out || b->out > a->out : 0;       /* out: number of the lap, later is better */
            else if (a->done || b->done) before = b->done && (!a->done || b->finish < a->finish);
            else before = b->progress > a->progress || (b->progress == a->progress && k < i);
            cars[i].place += before;
        }
    }
}
static void lap_done(Car *c, int i) {
    const int me = c->human; c->lap++;
    if (c->lap > 1 || g.mode == M_TRIAL) {
        if (c->lap > 1) { if (!c->best || c->laptime < c->best) c->best = c->laptime; }
        if (me && c->lap > 1) {
            if (g.mode == M_TRIAL && (!g.ghosttime || c->laptime < g.ghosttime)) { memcpy(g.ghost, g.rec, sizeof(Ghost) * g.nrec); g.nghost = g.nrec; g.ghosttime = c->laptime; g.newbest = 1; say("BEST LAP", 2.5f); }
            g.events |= E_LAP;
        }
    }
    c->laptime = 0; if (i == 0) g.nrec = 0;
    if (g.mode == M_KNOCKOUT && c->lap > 1) {            /* everybody has crossed the line but one: that one is out */
        int in = 0, behind = -1, late = 0;
        for (int k = 0; k < g.ncar; k++) if (!cars[k].out) { in++; if (cars[k].lap < c->lap) { late++; behind = k; } }
        if (late == 1 && in > 1) {
            cars[behind].out = c->lap; cars[behind].on = 0; g.events |= E_OUT;
            int last = cars[behind].human, alone = !g.party && last; for (int h = 0, n = 0; h < g.party; h++) { n += !cars[g.who[h].car].out; if (h == g.party - 1) alone = !n; }
            char b[40]; snprintf(b, sizeof b, !last ? "RIVAL %d IS OUT" : g.party ? "PLAYER %d IS OUT" : "YOU ARE OUT", last ? last : behind); say(b, 2.5f); tell(&cars[behind], "YOU ARE OUT", 60);
            if (in == 2 || alone) { for (int k = 0; k < g.ncar; k++) if (!cars[k].out) { cars[k].done = 1; cars[k].finish = g.t; } g.state = S_FINISH; g.count = 0; }
        }
    } else if ((g.mode == M_RACE || g.mode == M_GETAWAY) && c->lap > g.laps && !c->done) {
        c->done = 1; c->finish = g.t; rank();
        if (g.party) { char b[40]; snprintf(b, sizeof b, "PLACE %d", c->place); tell(c, b, 60); if (me) g.events |= E_LAP; }      /* the others drive on, see world.c */
        else if (i == 0) { g.state = S_FINISH; g.count = 0; g.events |= E_LAP; }
    } else if (me && (g.mode == M_RACE || g.mode == M_GETAWAY) && c->lap == g.laps && g.laps > 1) tell(c, "LAST LAP", 2);
}
int ghost_at(float t, float *x, float *y, float *z, float *yaw) {
    int i = (int)(t / GHOSTRATE); if (g.mode != M_TRIAL || i < 0 || i + 1 >= g.nghost) return 0;
    const Ghost *a = &g.ghost[i], *b = a + 1; float k = t / GHOSTRATE - i;
    *x = (a->x + (b->x - a->x) * k) / 8; *y = (a->y + (b->y - a->y) * k) / 8; *z = (a->z + (b->z - a->z) * k) / 8;
    *yaw = (a->yaw + wrap((b->yaw - a->yaw) * 2e-4f * PI) / (2e-4f * PI) * k) * 2e-4f * PI;
    return 1;
}
static void tick(const Input *in) {
    ticks++;
    if (g.state == S_GRID) {
        int before = (int)g.count; if (g.count > 3.98f) g.events |= E_THREE;
        g.count -= TICK;
        if ((int)g.count != before && g.count > 0) g.events |= (int)g.count ? E_BEEP : E_GO;
        if (g.count < 1) { g.state = S_DRIVE; say("GO", 1); }
        for (int i = 0; i < NCAR; i++) if (i < g.ncar || cars[i].human) cars[i].rpm += (0.15f + (cars[i].human ? 0.7f * in[cars[i].human - 1].gas : 0.4f) - cars[i].rpm) * 0.05f;
        return;
    }
    g.t += TICK;
    for (int i = 0; i < NCAR; i++) {
        Car *c = &cars[i]; if (c->out || (i >= g.ncar && !c->human)) continue;
        const Input *w = c->human ? &in[c->human - 1] : NULL; 
        c->before = c->progress; if (c->hold > 0) c->hold -= TICK;
        if (w && ((g.busted && !g.party) || c->hold > 0)) drive(c, w->steer * 0.3f, 0, c->vf > 0.3f, 0, TICK);
        else if (w && !c->done && !g.attract) drive(c, w->steer, w->gas, w->brake, w->hand, TICK); else think(c, TICK);
        c->laptime += TICK; if (i >= g.ncar) continue;   /* the police drives no laps */
        if (c->progress >= c->lap * tracklen && c->before < c->lap * tracklen) lap_done(c, i);
    }
    world_tick(TICK);
    for (int i = 0; i < NCAR; i++) if (cars[i].on) for (int k = i + 1; k < NCAR; k++) if (cars[k].on) collide(&cars[i], &cars[k]);
    if (g.mode == M_TRIAL && cars[0].lap && g.nrec < MAXGHOST && cars[0].laptime >= g.nrec * GHOSTRATE)
        g.rec[g.nrec++] = (Ghost){ (int16_t)(cars[0].x * 8), (int16_t)(cars[0].y * 8), (int16_t)(cars[0].z * 8), (int16_t)(cars[0].yaw / (2e-4f * PI)) };
    rank();
}
void game_drive(const Input *in, float dt) {
    if (g.mode == M_PATROL && g.state == S_DRIVE) { if (in->lay) order_spikes(&cars[0]); if (in->call) order_heli(&cars[0]); }
    for (int h = 0; h < g.party && g.state == S_DRIVE; h++) if (g.who[h].role == R_COP) { if (in[h].lay) order_spikes(&cars[g.who[h].car]); if (in[h].call) order_heli(&cars[g.who[h].car]); }
    static float rest; rest = fminf(rest + dt, 0.1f);
    while (rest >= TICK) { rest -= TICK; tick(in); }
    Car *p = &cars[0]; g.look = in->look; if (g.message > 0) g.message -= dt;
    for (int h = 0; h < g.party; h++) {
        Human *w = &g.who[h]; const Car *c = &cars[watched(h)]; w->look = in[h].look; if (w->message > 0) w->message -= dt;
        w->crash = c->bump > 6; if (w->crash) g.events |= E_CRASH; else if (c->bump > 2.5f) g.events |= E_THUD;
        w->camyaw = wrap(w->camyaw + wrap(c->yaw + c->vl * 0.012f - w->camyaw) * fminf(1, 7 * dt));
    }
    if (g.party) { } else if (p->bump > 6) g.events |= E_CRASH; else if (p->bump > 2.5f) g.events |= E_THUD;
    for (int i = 0; i < NCAR; i++) cars[i].bump = 0;
    if (g.state == S_FINISH) g.count += dt;
    g.camyaw = wrap(g.camyaw + wrap(p->yaw + p->vl * 0.012f - g.camyaw) * fminf(1, 7 * dt));
}
