/* Driving, rivals and the rules of the races. All constants are our own; the numbers of a car come from its file.
   (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <string.h>
#include "game.h"
Game g; Car cars[NCAR];
const TrackHead *trk; const NodeRec *node; int nnode; float tracklen;
#define MAXNODE 6000
static float dirx[MAXNODE], dirz[MAXNODE], start_of[MAXNODE + 1], fast[MAXNODE];        /* fast: speed the bend allows at grip 1 */
#define G 9.81f

static inline int wrapn(int i) { return i < 0 ? i + nnode : i >= nnode ? i - nnode : i; }

int track_check(const void *file, uint32_t size) {
    const TrackHead *h = file;
    if (size < sizeof *h || memcmp(h->magic, "RLT1", 4) || h->size > size || h->nnode < 8 || h->nnode > MAXNODE || !h->nblock) return -1;
    if (h->nodes + h->nnode * sizeof(NodeRec) > size || h->blocks + h->nblock * sizeof(BlockRec) > size || h->texdata + h->texbytes > size) return -1;
    const NodeRec *n = (const NodeRec *)((const char *)file + h->nodes);
    for (uint32_t i = 0; i < h->nnode; i++) if (n[i].block >= h->nblock || !(n[i].left + n[i].right > 1)) return -1;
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
static void put_on_road(Car *c, int seg, float lat) {
    const NodeRec *n = &node[seg];
    c->seg = seg; c->x = n->p[0] + dirz[seg] * lat; c->z = n->p[2] - dirx[seg] * lat; c->yaw = atan2f(dirx[seg] * g.dir, dirz[seg] * g.dir);
    c->vx = c->vz = c->vf = c->vl = c->turn = 0; place(c);
}

void drive(Car *c, float steer, float gas, float brake, int hand, float dt) {
    float fx = sinf(c->yaw), fz = cosf(c->yaw);
    float vf = c->vx * fx + c->vz * fz, vl = c->vx * fz - c->vz * fx, v = fabsf(vf);
    c->steer += clampf(steer - c->steer, -5 * dt, 5 * dt); c->gas = gas; c->brake = brake; c->hand = hand;
    if (c->ground) {
        float grip = c->s.grip * (c->rough ? 0.62f : 1), top = c->s.top * (c->rough ? 0.55f : 1);
        /* the engine: strong from standstill, then limited by its power, and the air sets the end */
        float power = c->s.accel * fminf(1, 0.34f * c->s.top / fmaxf(v, 1)), drag = c->s.accel * 0.34f * v * v / (top * top);
        float a = 0;
        if (c->shift > 0) { c->shift -= dt; gas *= 0.25f; }
        if (gas > 0 && vf > -1) a += gas * power; else if (gas > 0) a += 14;
        if (brake > 0) a += vf > 0.6f ? -brake * 15 * fminf(grip, 1.1f) : vf > -9 ? -brake * 5 : 0;
        if (hand && v > 0.5f) a -= 5 * (vf > 0 ? 1 : -1);
        a -= (drag + 0.35f * (v > 0.3f)) * (vf > 0 ? 1 : -1);
        a -= G * c->pitch * 0.8f;                        /* uphill */
        vf += a * dt;
        if (gas <= 0 && brake <= 0 && fabsf(vf) < 0.25f) vf = 0;
        /* turning: the wheels ask for a circle, the grip says how tight it may be */
        float limit = 13.5f * grip * (1 + 0.0000025f * v * v * v), angle = c->steer * (0.55f / (1 + v * 0.045f));
        float want = vf * tanf(angle) / 2.6f, most = limit / fmaxf(v, 4);
        if (hand) want *= 1.7f; else want = clampf(want, -most, most);
        c->turn += (want - c->turn) * fminf(1, (hand ? 5 : 9) * dt);
        float hold = limit * (hand ? 0.35f : fabsf(vl) > 5 ? 0.7f : 1) * dt * 1.25f;
        vl -= clampf(vl, -hold, hold);
        c->skid = c->rough ? 0 : clampf((fabsf(vl) - 1.2f) * 0.25f + (brake > 0.9f && v > 8) * 0.5f + (gas > 0.9f && v < 7 && v > 0.5f) * 0.6f, 0, 1);
    } else c->skid = 0;
    c->yaw = wrap(c->yaw + c->turn * dt); fx = sinf(c->yaw); fz = cosf(c->yaw);
    c->vf = vf; c->vl = vl;
    c->vx = fx * vf + fz * vl; c->vz = fz * vf - fx * vl;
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
    if (c->ground) {                                     /* lean with the ground */
        int s = c->seg, r; float q, w; fx = sinf(c->yaw); fz = cosf(c->yaw);
        float f = ground_at(c->x + fx * 1.4f, c->z + fz * 1.4f, &s, &w, &q, &r, NULL), b = ground_at(c->x - fx * 1.4f, c->z - fz * 1.4f, &s, &w, &q, &r, NULL);
        float e = ground_at(c->x + fz * 0.8f, c->z - fx * 0.8f, &s, &w, &q, &r, NULL), l = ground_at(c->x - fz * 0.8f, c->z + fx * 0.8f, &s, &w, &q, &r, NULL), k = fminf(1, 14 * dt);
        c->pitch += (clampf((f - b) / 2.8f, -0.6f, 0.6f) - c->pitch) * k; c->roll += (clampf((e - l) / 1.6f, -0.5f, 0.5f) - c->roll) * k;
    } else c->pitch -= 0.25f * dt;
    c->spin += c->vf * dt / 0.33f; if (c->spin > 2 * PI) c->spin -= 2 * PI; if (c->spin < 0) c->spin += 2 * PI;
    /* six gears for the ear and the dial */
    static const float up[7] = { 0, 0.20f, 0.36f, 0.53f, 0.70f, 0.86f, 1.1f };
    float k = fabsf(c->vf) / c->s.top; if (c->gear < 1) c->gear = 1;
    if (k > up[c->gear] && c->gear < 6) { c->gear++; c->shift = 0.16f; } else if (c->gear > 1 && k < up[c->gear - 1] * 0.88f) c->gear--;
    float w = clampf(k / up[c->gear], 0, 1); if (k < 0.02f) w = 0.15f + 0.6f * gas;
    c->rpm += (0.15f + 0.85f * w - c->rpm) * fminf(1, 12 * dt);
}

static void think(Car *c, float dt) {
    float v = fmaxf(c->vf, 0), reach = 7 + v * 0.42f, s = c->along; int i = c->seg, far;
    for (float d = 0; d < reach; ) { int e = g.dir > 0 ? i : wrapn(i - 1); d += start_of[e + 1] - start_of[e]; i = wrapn(i + g.dir); }
    far = i; (void)s;
    /* keep to an own line, but go round whoever is in the way */
    float want = c->line, room = fminf(node[far].left, node[far].right);
    for (int k = 0; k < g.ncar; k++) {
        const Car *o = &cars[k]; if (o == c || o->out) continue;
        float gap = o->progress - c->progress, gl = o->lat - c->lat;
        gap -= tracklen * floorf(gap / tracklen + 0.5f);
        if (gap > 0 && gap < 8 + v * 0.45f && fabsf(gl) < 2.6f && o->vf < c->vf + 2) want = o->lat + (gl > 0 || (gl == 0 && k & 1) ? -3.2f : 3.2f);
    }
    room = fminf(room - 1.8f, 5.5f); if (room < 0) room = 0;
    want = clampf(want, -room, room);
    float tx = node[far].p[0] + dirz[far] * want, tz = node[far].p[2] - dirx[far] * want;
    float err = wrap(atan2f(tx - c->x, tz - c->z) - c->yaw), steer = clampf(err * (2.2f + v * 0.06f), -1, 1);
    float may = fast[c->seg] * sqrtf(c->s.grip) * c->skill;
    if (c->ai == 1 && g.mode != M_TRIAL && !cars[0].done) {      /* a close race: who is far ahead takes it easier */
        float lead = c->progress - cars[0].progress; may *= clampf(1 - lead * 0.0004f, 0.90f, 1.06f);
    }
    float gas = v < may ? 1 : 0, brake = v > may + 2 ? clampf((v - may) * 0.18f, 0, 1) : 0;
    if (fabsf(err) > 1.9f) { steer = err > 0 ? 1 : -1; gas = 0.6f; brake = 0; }
    drive(c, steer, gas, brake, 0, dt);
    c->stuck = g.state != S_GRID && fabsf(c->vf) < 2 ? c->stuck + dt : 0;
    if (c->stuck > 2.5f || fabsf(c->lat) > node[c->seg].left + node[c->seg].right) { put_on_road(c, c->seg, clampf(c->line, -room, room)); c->stuck = 0; }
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
}

static void rank(void);
void game_start(const Spec *spec, const int *model, const int *skins, int n) {
    g.dir = g.reverse ? -1 : 1; plan();
    if (g.mode == M_TRIAL) n = 1;
    g.ncar = n; memset(cars, 0, sizeof cars);
    if (g.ghosttrack != g.track || g.ghostrev != g.reverse) { g.nghost = 0; g.ghosttime = 0; g.ghosttrack = g.track; g.ghostrev = g.reverse; }
    for (int i = 0; i < n; i++) {
        Car *c = &cars[i]; int slot = n - 1 - i;         /* the player starts last... but one: the grid is short */
        if (i == 0) slot = n > 2 ? n - 1 : 0; else slot = i - 1;
        c->s = spec[i]; c->model = model[i]; c->skin = skins[i]; c->ai = i > 0; c->gear = 1;
        float back = 8 + slot * 7.0f, lat = slot & 1 ? 2.6f : -2.6f; int s = 0;
        for (float d = 0; d < back; ) { int e = g.dir > 0 ? wrapn(s - 1) : s; d += start_of[e + 1] - start_of[e]; s = wrapn(s - g.dir); }
        float room = fmaxf(0, fminf(node[s].left, node[s].right) - 1.5f); put_on_road(c, s, clampf(lat, -room, room));
        float al = c->along * g.dir; if (al > tracklen / 2) al -= tracklen; if (al < -tracklen / 2) al += tracklen;
        c->progress = al; c->line = ((i * 5) % 7 - 3) * 0.9f; c->skill = 0.93f + 0.022f * ((i * 3) % 5);
    }
    g.state = S_GRID; g.count = 3.99f; g.t = 0; g.nrec = 0; g.message = 0; g.newbest = 0; g.camyaw = cars[0].yaw; g.look = 0; rank();
}

static void say(const char *s, float t) { snprintf(g.text, sizeof g.text, "%s", s); g.message = t; }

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
    c->lap++;
    if (c->lap > 1 || g.mode == M_TRIAL) {
        if (c->lap > 1) { if (!c->best || c->laptime < c->best) c->best = c->laptime; }
        if (i == 0 && c->lap > 1) {
            if (g.mode == M_TRIAL && (!g.ghosttime || c->laptime < g.ghosttime)) { memcpy(g.ghost, g.rec, sizeof(Ghost) * g.nrec); g.nghost = g.nrec; g.ghosttime = c->laptime; g.newbest = 1; say("BEST LAP", 2.5f); }
            g.events |= E_LAP;
        }
    }
    c->laptime = 0; if (i == 0) g.nrec = 0;
    if (g.mode == M_KNOCKOUT && c->lap > 1) {            /* everybody has crossed the line but one: that one is out */
        int in = 0, behind = -1, late = 0;
        for (int k = 0; k < g.ncar; k++) if (!cars[k].out) { in++; if (cars[k].lap < c->lap) { late++; behind = k; } }
        if (late == 1 && in > 1) {
            cars[behind].out = c->lap; g.events |= E_OUT;
            char b[40]; snprintf(b, sizeof b, behind ? "RIVAL %d IS OUT" : "YOU ARE OUT", behind); say(b, 2.5f);
            if (in == 2 || behind == 0) { for (int k = 0; k < g.ncar; k++) if (!cars[k].out) { cars[k].done = 1; cars[k].finish = g.t; } g.state = S_FINISH; g.count = 0; }
        }
    } else if (g.mode == M_RACE && c->lap > g.laps && !c->done) {
        c->done = 1; c->finish = g.t; rank();
        if (i == 0) { g.state = S_FINISH; g.count = 0; g.events |= E_LAP; }
    } else if (i == 0 && g.mode == M_RACE && c->lap == g.laps && g.laps > 1) say("LAST LAP", 2);
}
int ghost_at(float t, float *x, float *y, float *z, float *yaw) {
    int i = (int)(t / GHOSTRATE); if (g.mode != M_TRIAL || i < 0 || i + 1 >= g.nghost) return 0;
    const Ghost *a = &g.ghost[i], *b = a + 1; float k = t / GHOSTRATE - i;
    *x = (a->x + (b->x - a->x) * k) / 8; *y = (a->y + (b->y - a->y) * k) / 8; *z = (a->z + (b->z - a->z) * k) / 8;
    *yaw = (a->yaw + wrap((b->yaw - a->yaw) * 2e-4f * PI) / (2e-4f * PI) * k) * 2e-4f * PI;
    return 1;
}
static void tick(const Input *in) {
    if (g.state == S_GRID) {
        int before = (int)g.count; g.count -= TICK;
        if ((int)g.count != before && g.count > 0) g.events |= (int)g.count ? E_BEEP : E_GO;
        if (g.count < 1) { g.state = S_DRIVE; say("GO", 1); }
        for (int i = 0; i < g.ncar; i++) cars[i].rpm += (0.15f + (i ? 0.4f : 0.7f * in->gas) - cars[i].rpm) * 0.05f;
        return;
    }
    g.t += TICK;
    for (int i = 0; i < g.ncar; i++) {
        Car *c = &cars[i]; if (c->out) continue;
        c->before = c->progress;
        if (i == 0 && !c->done && !g.attract) drive(c, in->steer, in->gas, in->brake, in->hand, TICK); else think(c, TICK);
        c->laptime += TICK;
        if (c->progress >= c->lap * tracklen && c->before < c->lap * tracklen) lap_done(c, i);
    }
    for (int i = 0; i < g.ncar; i++) for (int k = i + 1; k < g.ncar; k++) if (!cars[i].out && !cars[k].out) collide(&cars[i], &cars[k]);
    if (g.mode == M_TRIAL && cars[0].lap && g.nrec < MAXGHOST && cars[0].laptime >= g.nrec * GHOSTRATE)
        g.rec[g.nrec++] = (Ghost){ (int16_t)(cars[0].x * 8), (int16_t)(cars[0].y * 8), (int16_t)(cars[0].z * 8), (int16_t)(cars[0].yaw / (2e-4f * PI)) };
    rank();
}
void game_drive(const Input *in, float dt) {
    static float rest; rest = fminf(rest + dt, 0.1f);
    while (rest >= TICK) { rest -= TICK; tick(in); }
    Car *p = &cars[0]; g.look = in->look; if (g.message > 0) g.message -= dt;
    if (p->bump > 3) g.events |= E_CRASH;
    for (int i = 0; i < g.ncar; i++) cars[i].bump = 0;
    if (g.state == S_FINISH) g.count += dt;
    g.camyaw = wrap(g.camyaw + wrap(p->yaw + p->vl * 0.012f - g.camyaw) * fminf(1, 7 * dt));
}
