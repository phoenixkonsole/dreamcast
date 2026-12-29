/* The game itself: driving, traffic, rivals, crashes, events, camera. */
#include "game.h"
#include <stdio.h>
#include <string.h>

Game g;
Car cars[NCAR];
Part parts[NPART];
View views[NPLAYER];
Input pads[NPLAYER];
/* name, crossing, direction (0 north, 1 east, 2 south, 3 west), kind, time (0 day, 1 night, 2 dusk), rivals 1..3, circuit, laps, blocks, seed */
const Event events[NEVENT] = {
    { "Beige Mile",         5, 5, 0, G_SPRINT, 2, 1, 0, 0, 0, 14, 11 }, { "Rush Hour",          3, 1, 1, G_SPRINT, 1, 2, 0, 0, 0, 18, 22 },
    { "Paper Trail",        9, 6, 3, G_SPRINT, 1, 2, 0, 0, 0, 20, 33 }, { "Long Way Round",     1, 5, 2, G_SPRINT, 0, 3, 0, 0, 0, 26, 47 },
    { "Water Cooler",       4, 2, 1, G_SPRINT, 1, 1, 3, 2, 2, 0, 0 },   { "Canal Loop",         3, 5, 1, G_SPRINT, 1, 2, 3, 1, 3, 0, 0 },
    { "Industrial Action",  8, 3, 1, G_SPRINT, 1, 2, 2, 2, 3, 0, 0 },   { "Old Town Shuffle",   1, 1, 1, G_SPRINT, 2, 1, 2, 3, 2, 0, 0 },
    { "Ring of Boredom",    0, 0, 1, G_SPRINT, 1, 3, 10, 10, 1, 0, 0 },
    { "Slippery When Beige", 6, 3, 1, G_DRIFT, 1, 1, 2, 2, 3, 0, 0 },   { "Sideways Meeting",   4, 6, 1, G_DRIFT, 1, 2, 2, 2, 3, 0, 0 },
    { "Dockside Slide",     7, 0, 1, G_DRIFT, 2, 2, 2, 2, 3, 0, 0 },    { "Mount Mild Drift",   2, 9, 0, G_DRIFT, 1, 3, 0, 0, 0, 0, 0 },
    { "Coast Quarter",      0, 1, 1, G_DRAG, 1, 1, 0, 0, 0, 8, 0 },     { "Canal Street Drag",  1, 6, 1, G_DRAG, 1, 2, 0, 0, 0, 8, 0 },
    { "East Side Drag",    10, 1, 0, G_DRAG, 1, 3, 0, 0, 0, 8, 0 },     { "Lunch Break Drag",  10, 4, 3, G_DRAG, 0, 2, 0, 0, 0, 8, 0 },
    { "Hostile Takeover",   2, 3, 1, G_HUNT, 1, 1, 0, 0, 0, 0, 0 },     { "Staff Reduction",    7, 2, 0, G_HUNT, 1, 2, 0, 0, 0, 0, 0 },
    { "Final Notice",       6, 7, 3, G_HUNT, 2, 3, 0, 0, 0, 0, 0 },
    { "Deadline",           8, 6, 2, G_TIME, 0, 2, 0, 0, 0, 20, 5 },    { "Clocking Off",       5, 1, 3, G_TIME, 2, 1, 0, 0, 0, 16, 8 },
    { "Uphill Paperwork",   0, 7, 1, G_HILL, 0, 2, 0, 0, 0, 0, 0 },     { "Night Shift Summit", 0, 9, 1, G_HILL, 1, 3, 0, 0, 0, 0, 0 },
    { "Leap of Faith",      5, 3, 3, G_STUNT, 1, 1, 0, 0, 0, 18, 7 },   { "Loophole",           2, 6, 0, G_STUNT, 1, 2, 0, 0, 0, 20, 3 },
    { "Head Over Wheels",   7, 4, 3, G_STUNT, 2, 2, 4, -3, 2, 0, 0 },   { "Health and Safety",  4, 0, 1, G_STUNT, 1, 3, 0, 0, 0, 26, 9 },
};

const char *const texts[NTEXT][NLANG] = {
#define X(id, e, d, f) { e, d, f },
    TEXTS(X)
#undef X
};

static const float mass[NMODEL] = { 1.0f, 1.25f, 1.0f, 0.85f, 1.7f, 4.0f, 1.2f, 4.5f, 7.0f };
const float half[NMODEL] = { 1.2f, 1.2f, 1.2f, 1.2f, 1.2f, 2.6f, 1.2f, 2.9f, 3.9f };      /* of the outer circles */
const uint32_t neons[NNEON] = { 0, 0xff20e8ff, 0xffff30c0, 0xff40ff60, 0xffa040ff, 0xffff8020, 0xffff3030, 0xff4060ff };
static const uint8_t rivalneon[NRIVAL] = { 6, 1, 5, 4, 3 };
const uint32_t paints[NPAINT] = { 0xffd86a28, 0xffd8c4a0, 0xffb89c78, 0xffc82848, 0xff2868c8, 0xff38a060, 0xffe8c020, 0xff8848d0, 0xfff0f0f0, 0xff343040 };
const uint32_t stripes[NSTRIPE] = { 0, 0xfff8f8f8, 0xff282430, 0xffe83838, 0xff40c8c8 };
static const uint32_t paint[8] = { 0xffd8dce0, 0xff28303c, 0xff8c2420, 0xff2c4c80, 0xffc8a040, 0xff3c6448, 0xff909498, 0xffe8e0d0 };
static const uint32_t rivalpaint[NRIVAL] = { 0xffe03028, 0xff30b8a8, 0xffe8c020, 0xff8848d0, 0xfff0f0f0 };
static const int DX[4] = { 0, 1, 0, -1 }, DZ[4] = { 1, 0, -1, 0 };
#define STARS ((int)g.heat)
#define ME (&cars[g.who])
#define ISP(c) ((c) - cars < g.nh)              /* somebody holds a controller for it */
void use_view(int k) { if (k == g.who) return; views[g.who] = g.view; g.view = views[k]; g.who = k; }
static float hdist(float x, float z) {          /* to the nearest player */
    float d = hypotf(x - cars[0].x, z - cars[0].z);
    for (int k = 1; k < g.nh; k++) d = fminf(d, hypotf(x - cars[k].x, z - cars[k].z));
    return d;
}
static float race_pos(const Car *c) { return c->finish ? 1e6f - c->finish : c->cp >= g.ncp ? 0 : c->cp * 4000.0f - hypotf(c->x - g.cpx[c->cp], c->z - g.cpz[c->cp]); }
static const Car *leader(void) { const Car *b = &cars[0]; for (int k = 1; k < g.nh; k++) if (race_pos(&cars[k]) > race_pos(b)) b = &cars[k]; return b; }
float night(void) {
    float t = g.tod;
    return t < DUSK ? 0 : t < NIGHT ? (t - DUSK) / (NIGHT - DUSK) : t < DAWN ? 1 : (1 - t) / (1 - DAWN);
}

static uint32_t seed = 12345;
uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
float frnd(void) { return (rnd() >> 8) * (1.0f / 16777216.0f); }

static void say(const char *m, const char *s) {
    snprintf(g.msg, sizeof g.msg, "%s", m); g.msgt = 2.2f;
    snprintf(g.sub, sizeof g.sub, "%s", s); g.subt = 2.2f;
}

static void noise(uint32_t e, float x, float z) {        /* an event that is heard from where it is */
    g.events |= e; g.placed |= e;
    if (g.nnoise < NNOISE) g.noise[g.nnoise++] = (Noise){ e, x, z };
}

Ped peds[NPED];
static Prop propsave[NPROP];
static short moving[NPROP]; static int nmoving;

/* ------------------------------------------------------------- effects */
void part(int kind, float x, float y, float z, float vx, float vy, float vz, float life, float size, uint32_t col) {
    static int next;
    parts[next] = (Part){ x, y, z, vx, vy, vz, life, life, size, col, (uint8_t)kind };
    next = (next + 1) % NPART;
}
static void burst(float x, float y, float z, float vx, float vz, int n) {
    for (int i = 0; i < n; i++) {
        float a = frnd() * 2 * PI, s = 2 + frnd() * 9;
        part(i % 3 ? P_SPARK : P_SHARD, x, y + 0.3f, z, vx * 0.5f + s * sinf(a), 2 + frnd() * 7, vz * 0.5f + s * cosf(a),
             0.4f + frnd() * 0.8f, i % 3 ? 0.12f : 0.22f, i % 3 ? 0xffffc060 : 0xff606468);
    }
}
static void parts_step(void) {
    for (int i = 0; i < NPART; i++) {
        Part *p = &parts[i];
        if (!p->kind) continue;
        if ((p->life -= DT) <= 0) { p->kind = P_NONE; continue; }
        p->x += p->vx * DT; p->y += p->vy * DT; p->z += p->vz * DT;
        if (p->kind == P_SPARK || p->kind == P_SHARD) {
            p->vy -= 14 * DT;
            float h = groundy(p->x, p->z, p->y + 1);
            if (p->y < h) { p->y = h; p->vy *= -0.4f; p->vx *= 0.7f; p->vz *= 0.7f; }
        } else if (p->kind == P_SMOKE) p->size += 1.6f * DT;
    }
}

/* ------------------------------------------------------------- streets */
int green(int alongx) {
    if (g.mode == G_DRAG) return alongx == g.dragx;     /* nobody crosses */
    float t = fmodf(g.t, 14);
    return alongx ? t < 6 : t >= 7 && t < 13;
}

static void next_edge(Car *c) {                 /* a <- b, b <- a neighbour, no U-turn */
    int px = c->ax, pz = c->az, d = rnd() & 3;
    c->ax = c->bx; c->az = c->bz;
    for (int k = 0; k < 4; k++, d = (d + 1) & 3) {
        int nx = c->ax + DX[d], nz = c->az + DZ[d];
        if (street(c->ax, c->az, nx, nz) && !(nx == px && nz == pz)) { c->bx = nx; c->bz = nz; return; }
    }
}
static void make_route(int n, int i, int j, int d);
#define HEADING ((int)floorf(cars[0].yaw / (PI / 2) + 0.5f) & 3)
static void next_on_route(Car *c) {
    if (g.mode == G_FREE && c->path + 1 >= g.nroute) { make_route(38, c->bx, c->bz, HEADING); c->path = 0; }   /* the title drives on for ever */
    int n = c->path + 1 < g.nroute ? c->path + 1 : g.nroute - 1;
    if (!street(c->bx, c->bz, g.rx[n], g.rz[n])) { next_edge(c); return; }          /* off the route after a crash */
    c->ax = c->bx; c->az = c->bz;
    c->path = c->path + 1 < g.nroute ? c->path + 1 : g.nroute - 1;
    c->bx = g.rx[c->path]; c->bz = g.rz[c->path];
    if (c->bx == c->ax && c->bz == c->az) next_edge(c);         /* past the finish */
}
static void place_on_edge(Car *c, float s) {
    float dx = c->bx - c->ax, dz = c->bz - c->az;
    c->yaw = atan2f(dx, dz);
    c->x = c->ax * CELL + dx * s + dz * c->lane; c->z = c->az * CELL + dz * s - dx * c->lane;
    c->y = groundy(c->x, c->z, street_y(c->x, c->z) + 1); c->ground = 1;
    c->vx = c->vy = c->vz = c->yawrate = c->pitch = c->roll = c->drift = c->damage = c->wreck = c->rammed = c->stuck = 0;
    c->spin[0] = c->spin[1] = c->spin[2] = 0; c->loop = 0;
}
static void set_speed(Car *c, float v) { c->vf = v; c->vl = 0; c->vx = sinf(c->yaw) * v; c->vz = cosf(c->yaw) * v; }

/* finds the nearest street, in the direction the car looks; returns how far along it is */
static float nearest_street(Car *c) {
    float best = 1e9f, s = 0;
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) for (int d = 0; d < 2; d++) {
        int bi = i + !d, bj = j + d;
        if (!street(i, j, bi, bj)) continue;
        float along = d ? c->z - j * CELL : c->x - i * CELL, t = clampf(along, 0, CELL);
        float r = d ? hypotf(c->x - i * CELL, along - t) : hypotf(c->z - j * CELL, along - t);
        if (r >= best) continue;
        best = r;
        if ((d ? cosf(c->yaw) : sinf(c->yaw)) >= 0) { c->ax = i; c->az = j; c->bx = bi; c->bz = bj; s = t; }
        else { c->ax = bi; c->az = bj; c->bx = i; c->bz = j; s = CELL - t; }
    }
    if (c->az != c->bz && (c->az < c->bz ? c->az : c->bz) == CANAL && s > 52 && s < 108) s = 40;     /* not on the bridge */
    return s;
}
static void reset_car(Car *c, float speed) {
    float s = nearest_street(c);
    c->lane = 5; c->gear = 1; c->rpm = 0;
    place_on_edge(c, clampf(s, 20, 130));
    set_speed(c, speed);
    c->safe = 2.0f;
    /* nobody may stand where the car comes back */
    for (Car *o = cars + FIRSTT; o < cars + NCAR; o++)
        if (o != c && o->kind == K_TRAFFIC && hypotf(o->x - c->x, o->z - c->z) < 30) o->stuck = 99;
}

/* on the mountain road */
static void place_on_path(Car *c, int k) {
    k = k < 2 ? 2 : k > NPATH - 4 ? NPATH - 4 : k;
    c->yaw = atan2f(mpath[k + 1][0] - mpath[k][0], mpath[k + 1][2] - mpath[k][2]);
    c->x = MX0 + mpath[k][0] + cosf(c->yaw) * c->lane; c->z = MZ0 + mpath[k][2] - sinf(c->yaw) * c->lane;
    c->y = ground(c->x, c->z); c->ground = 1; c->path = k; c->safe = 2;
    c->vx = c->vy = c->vz = c->yawrate = c->pitch = c->roll = c->drift = c->damage = c->wreck = c->rammed = c->stuck = 0;
    c->spin[0] = c->spin[1] = c->spin[2] = 0;
}
static void follow_path(Car *c) {               /* c->path: the point the car has reached */
    for (int k = c->path; k < NPATH && k < c->path + 6; k++) {
        float a = MX0 + mpath[k][0] - c->x, b = MZ0 + mpath[k][2] - c->z;
        if (a * a + b * b < 64) c->path = k;
    }
}
static void drive_hill(Car *c) {
    follow_path(c);
    int k = c->path + 2 + (int)(fmaxf(c->vf, 0) * 0.13f); if (k > NPATH - 1) k = NPATH - 1;
    int m = c->path + 9 < NPATH - 2 ? c->path + 9 : NPATH - 2, n = c->path < NPATH - 2 ? c->path : NPATH - 2;
    float bend = fabsf(wrap(atan2f(mpath[m + 1][0] - mpath[m][0], mpath[m + 1][2] - mpath[m][2]) - atan2f(mpath[n + 1][0] - mpath[n][0], mpath[n + 1][2] - mpath[n][2])));
    float a = mpath[k][0] - mpath[k - 1][0], b = mpath[k][2] - mpath[k - 1][2], l = hypotf(a, b) + 1e-4f, o = c->lane * 0.6f;
    float e = wrap(atan2f(MX0 + mpath[k][0] + b / l * o - c->x, MZ0 + mpath[k][2] - a / l * o - c->z) - c->yaw);
    float want = clampf(27 - bend * 13, 11, 27) * (c->kind == K_RIVAL ? 0.95f + 0.04f * (c - cars) : 1) * (g.ev >= 0 && c->kind == K_RIVAL ? 0.88f + 0.05f * events[g.ev].level : 1);
    if (c->path >= NPATH - 3) want = 0;
    c->steer = clampf(e * 2.8f, -1, 1); c->gas = clampf((want - c->vf) * 0.4f, 0, 1); c->brake = clampf((c->vf - want - 1) * 0.2f, 0, 1);
    c->hand = 0; c->boostkey = 0;
    c->stuck = c->vf < 2 && want > 0 && g.count <= 0 ? c->stuck + DT : 0;
}
static void recover(Car *c) {
    if (g.mode == G_HILL || (g.mode == G_DRIFT && !g.nroute)) { place_on_path(c, c->path); return; }
    if (g.autopilot && g.nroute && !c->finish) { place_on_edge(c, 40); set_speed(c, 25); c->safe = 2; }
    else {
        if (g.ncp && c->cp < g.ncp && !c->finish) c->yaw = atan2f(g.cpx[c->cp] - c->x, g.cpz[c->cp] - c->z);      /* looks where the race goes on */
        reset_car(c, 18);
    }
}

static void spawn_traffic(Car *c, float near, float far) {
    const Car *p = &cars[g.nh > 1 ? rnd() % g.nh : 0]; int fire = 0;
    for (Car *o = cars + FIRSTT; o < cars + NCAR; o++) fire |= o != c && o->kind && o->model == M_FIRE;
    for (int tries = 0; tries < 30; tries++) {
        int d = rnd() & 3, i = rnd() % (GRID + 1), j = rnd() % (GRID + 1);
        if (!street(i, j, i + DX[d], j + DZ[d])) continue;
        Car n = { .kind = K_TRAFFIC };
        n.ax = i; n.az = j; n.bx = i + DX[d]; n.bz = j + DZ[d];
        n.lane = (rnd() & 1) ? 3.6f : 9.5f;
        n.model = (uint8_t[]){ M_HATCH, M_HATCH, M_COUPE, M_VAN, M_MUSCLE, M_TRUCK, M_HATCH, M_HATCH, M_VAN, M_TRUCK, M_TANKER, M_FIRE }[rnd() % 12];
        if (n.model == M_FIRE && fire) n.model = M_HATCH;
        n.color = paint[rnd() & 7];
        n.cruise = 11 + frnd() * 5;
        if (n.model == M_FIRE) { n.color = 0xffe02818; n.stripe = 0xfff8f8f8; n.cruise = 24; }
        if (n.model == M_TANKER) { n.color = (uint32_t[]){ 0xffe8e8f0, 0xff2868c8, 0xfff0a020 }[rnd() % 3]; n.lane = 4.2f; n.cruise = 12; }
        place_on_edge(&n, 25 + frnd() * 105);
        float r = hypotf(n.x - p->x, n.z - p->z);
        if (r > far || hdist(n.x, n.z) < near) continue;
        int ok = 1;
        for (Car *o = cars; o < cars + NCAR; o++) if (o != c && o->kind && hypotf(o->x - n.x, o->z - n.z) < 14 + half[n.model] + half[o->model]) ok = 0;
        if (!ok) continue;
        set_speed(&n, n.cruise);
        *c = n;
        return;
    }
    c->kind = K_NONE;                           /* next frame again */
}

/* Steers along the lane. fast: 0 traffic, 1 rival. Returns nothing, fills the inputs. */
static void drive_ai(Car *c, int fast) {
    float dx = c->bx - c->ax, dz = c->bz - c->az;
    float rx = c->x - c->ax * CELL, rz = c->z - c->az * CELL, s = rx * dx + rz * dz;
    int nx = c->bx, nz = c->bz;
    if (fast && c->path + 1 < g.nroute) { nx = g.rx[c->path + 1]; nz = g.rz[c->path + 1]; }
    if (fast && !street(c->bx, c->bz, nx, nz)) nx = nz = -9;     /* unknown: slow down as for a turn */
    int turn = fast && !(nx - c->bx == (int)dx && nz - c->bz == (int)dz);
    if (s > CELL - (fast ? (turn ? 24 : 10) : 12)) {
        if (fast) next_on_route(c); else next_edge(c);
        dx = c->bx - c->ax; dz = c->bz - c->az;
        rx = c->x - c->ax * CELL; rz = c->z - c->az * CELL; s = rx * dx + rz * dz;
        turn = 0;
    }
    float off = rx * dz - rz * dx;              /* to the right of the axis */
    float v = fmaxf(c->vf, 0), ahead = fast ? 12 + v * 0.42f : 7 + v * 0.35f, lane = c->lane;
    float want = fast ? 78 : c->cruise; int urgent = c->model == M_FIRE;
    /* look ahead: rivals drive around others, traffic waits */
    for (Car *o = cars; o < cars + NCAR; o++) {
        if (o == c || !o->kind) continue;
        float ox = o->x - c->x, oz = o->z - c->z, f = ox * dx + oz * dz, side = ox * dz - oz * dx;
        if (f < 1 || f > (fast ? 15 + v * 0.8f : 9 + v * 0.7f + half[o->model] + half[c->model])) continue;
        if (fast || (urgent && f > 9)) {
            if (o->kind == K_TRAFFIC && fabsf(side + off - lane) < 3.2f) lane = side + off + (side + off > 0 ? -4.6f : 4.6f);
        } else if (fabsf(side) < 2.4f) want = fminf(want, fmaxf(0, (f - 4.6f - half[o->model] - half[c->model]) * 0.8f));
    }
    if (!fast) for (int i = 0; i < NPED; i++) if (peds[i].state == PD_CROSS) {       /* lets people cross */
        float ox = peds[i].x - c->x, oz = peds[i].z - c->z, f = ox * dx + oz * dz, side = ox * dz - oz * dx;
        if (f > 1 && f < 9 + v * 0.8f && fabsf(side) < 3) want = fminf(want, fmaxf(0, (f - 6) * 0.8f));
    }
    lane = clampf(lane, -11, 11);
    if (fast) {
        /* brake for the turn so that the car makes it with about 27 m/s */
        if (turn) want = fminf(want, sqrtf(27 * 27 + 2 * 20 * fmaxf(0, CELL - 30 - s)));
        if (fabsf(c->yaw - 0) >= 0) {
            float e = fabsf(wrap(atan2f(dx, dz) - c->yaw));
            if (e > 0.35f) want = fminf(want, 29);
        }
        const Car *l = leader(); float gap = g.nh > 1 ? hdist(c->x, c->z) : hypotf(c->x - cars[0].x, c->z - cars[0].z);
        if (c->kind == K_RIVAL && g.ev >= 0 && g.mode != G_HUNT) want *= 0.9f + 0.045f * events[g.ev].level;
        for (int k = 0; k < nstunt; k++) {                          /* over the ramp and into the loop */
            const Stunt *q = &stunts[k]; float b = (q->x - c->x) * dx + (q->z - c->z) * dz, a = (q->x - c->x) * dz - (q->z - c->z) * dx;
            if (q->dx == dx && q->dz == dz && fabsf(a + off) < 2 && b > -4 && b < 95) lane = q->kind == ST_LOOP ? LOOPIN : 3.5f + 2 * ((c - cars) % 3);
        }
        if (c->kind == K_RIVAL && (g.mode == G_SPRINT || g.mode == G_STUNT))
            want *= c->cp < l->cp ? 1.08f : c->cp > l->cp ? clampf(1 - gap * 0.0006f, 0.72f, 1) : 0.97f;
        if (g.mode == G_HUNT && c->kind == K_RIVAL) want = fminf(want, gap > 140 ? 26 : 50);
    } else {
        if (s > CELL - 34 && s < CELL - 17 && !urgent && !green(dx != 0)) want = fminf(want, fmaxf(0, (CELL - 19 - s) * 0.7f));
        float e = fabsf(wrap(atan2f(dx, dz) - c->yaw));
        if (e > 0.3f) want = fminf(want, 8);
    }
    float ts = s + ahead, tx = c->ax * CELL + dx * ts + dz * lane, tz = c->az * CELL + dz * ts - dx * lane;
    float e = wrap(atan2f(tx - c->x, tz - c->z) - c->yaw);
    c->steer = clampf(e * (fast ? 2.6f : 3), -1, 1);
    c->gas = want > c->vf ? clampf((want - c->vf) * 0.5f, 0, 1) : 0;
    c->brake = want < c->vf - 1 ? clampf((c->vf - want) * 0.25f, 0, 1) : 0;
    c->hand = 0;
    c->boostkey = fast && !turn && fabsf(e) < 0.1f && c->boost >= 100 && v > 30;
    if (fast && c->boosting && !turn && fabsf(e) < 0.2f) c->boostkey = 1;
    /* traffic waits for the drawbridge, rivals jump */
    if (!fast && dz != 0 && ISDRAW(c->ax) && (c->az < c->bz ? c->az : c->bz) == CANAL && s < 62 && s > 34 && bridge_angle(c->ax) > 0) { c->gas = 0; c->brake = 1; if (c->vf < 0.5f) c->brake = 0; }
    /* hopeless: wedged somewhere */
    if (fast || want > 3) c->stuck = v < 2.5f ? c->stuck + DT : fmaxf(0, c->stuck - DT);
}

/* ------------------------------------------- the Public Order Office */
static void suspicion(float h) {
    if (g.mode != G_FREE || g.state != S_PLAY || g.autopilot) return;
    int old = STARS;
    g.heat = fminf(5.99f, g.heat + h); g.calm = 0;
    if (STARS > old) { say(old ? L(MORESTARS) : L(WANTED), LN(CHARGE0, rnd() % 5)); g.events |= E_BEEP; }
}
/* the drag race: a straight line, one of four lanes, six gears */
static const float draglane[4] = { -9, -3.6f, 3.6f, 9 };
static void drive_drag(Car *c, const Input *in, int go) {
    int auto_ = !in || g.autopilot, k = (int)(c->lane < -6 ? 0 : c->lane < 0 ? 1 : c->lane < 6 ? 2 : 3); static float old[NPLAYER];
    float dx = g.rx[1] - g.rx[0], dz = g.rz[1] - g.rz[0], s, yaw;
    yaw = atan2f(dx, dz); s = (c->x - g.rx[0] * CELL) * dz - (c->z - g.rz[0] * CELL) * dx;
    if (auto_) {                                /* who is in the way? */
        float free[4]; for (int i = 0; i < 4; i++) free[i] = 400;
        for (Car *o = cars; o < cars + NCAR; o++) {
            if (o == c || !o->kind) continue;
            float f = (o->x - c->x) * dx + (o->z - c->z) * dz, r = (o->x - g.rx[0] * CELL) * dz - (o->z - g.rz[0] * CELL) * dx, closing = c->vf - (o->vx * dx + o->vz * dz);
            if (f < -7 || f > 130 || (o->kind != K_TRAFFIC && fabsf(f) > 9)) continue;
            for (int i = 0; i < 4; i++) if (fabsf(r - draglane[i]) < 3) free[i] = fminf(free[i], f < 7 ? 0 : f / fmaxf(closing, 1) * 40);
        }
        if (free[k] < 90) { int b = k; for (int i = k - 1; i <= k + 1; i += 2) if (i >= 0 && i < 4 && free[i] > free[b] + 20) b = i; k = b; }
        c->gas = 1;
        if (go && c->gear < 6 && c->rpm > SHIFT0 + 0.012f * ((c - cars) * 3 % 5) - (g.ev >= 0 ? 0.03f * (3 - events[g.ev].level) : 0)) c->hand = 2;
    } else {
        float *o = &old[c - cars]; int d = (in->steer > 0.5f && *o <= 0.5f) - (in->steer < -0.5f && *o >= -0.5f); *o = in->steer;
        k = k + d < 0 ? 0 : k + d > 3 ? 3 : k + d; c->gas = in->gas; c->brake = in->brake;
        if (in->shift) c->hand = 2;
        c->boostkey = in->back;                 /* X */
    }
    c->lane = draglane[k];
    float e = wrap(yaw + clampf((c->lane - s) * 0.055f, -0.16f, 0.16f) - c->yaw);
    c->steer = clampf(e * 3.2f, -1, 1);
    if (auto_) { c->brake = 0; c->boostkey = c->gear >= 4 && c->boost >= 100; if (c->boosting) c->boostkey = 1; }
}
static void gearbox(Car *c, int go) {           /* returns nothing, sets revs and gear; hand == 2: change up */
    int up = c->hand == 2; c->hand = 0; if (!c->gear) c->gear = 1;
    c->kick = fmaxf(0, c->kick - DT);
    if (!go) { c->rpm += ((c->gas > 0.1f ? 0.55f + 0.5f * c->gas : 0.15f) - c->rpm) * 2.2f * DT; return; }
    float r = c->vf / gears[c->gear]; c->rpm += (r - c->rpm) * 14 * DT;
    if (c->rpm > 0.985f && c->gas > 0.5f && !c->blown && c->gear < 6) { c->heat += DT; } else c->heat = fmaxf(0, c->heat - 0.25f * DT);
    if (c->heat > 2.6f && !c->blown) { c->blown = 1; c->boosting = 0; if (ISP(c)) { say(L(BLOWN), L(BLOWNSUB)); g.events |= E_POP | E_LOSE; } }
    if (c->blown && (rnd() & 1)) part(P_SMOKE, c->x + sinf(c->yaw) * 1.6f, c->y + 0.9f, c->z + cosf(c->yaw) * 1.6f, 0, 2, 0, 0.9f, 0.5f, 0xff484450);
    if (!up || c->gear >= 6 || c->blown) return;
    int good = c->rpm >= SHIFT0 && c->rpm <= SHIFT1, fair = c->rpm > SHIFT0 - 0.12f;
    int late = c->rpm > SHIFT1; c->gear++; c->rpm = c->vf / gears[c->gear]; if (good) c->kick = 0.7f;
    if (ISP(c)) { g.events |= E_SHIFT; if (good) { c->boost = fminf(100, c->boost + 22); g.score += 200; g.events |= E_PICK; } if (!g.autopilot) { say(good ? L(PERFECT) : fair ? L(GOODSHIFT) : late ? L(LATE) : L(EARLY), ""); g.msgt = 0.8f; } }
    else c->boost = fminf(100, c->boost + (good ? 22 : 8));
}
static void toward(const Car *c, const Car *p, int *nx, int *nz) {  /* the crossing after b that leads to the player */
    float best = 1e9f, x = p->x + p->vx, z = p->z + p->vz;
    *nx = c->ax; *nz = c->az;
    for (int d = 0; d < 4; d++) {
        int a = c->bx + DX[d], b = c->bz + DZ[d];
        if (!street(c->bx, c->bz, a, b)) continue;
        float r = hypotf(a * CELL - x, b * CELL - z) + (a == c->ax && b == c->az ? 200 : 0);
        if (r < best) { best = r; *nx = a; *nz = b; }
    }
}
static void drive_police(Car *c) {
    const Car *p = &cars[0];
    float dx = p->x - c->x, dz = p->z - c->z, dist = hypotf(dx, dz), want, tx, tz;
    int slowly = 0;
    if (dist < 55 && fabsf(p->y - c->y) < 6) {
        float lead = clampf(dist / 60, 0, 0.8f);
        tx = p->x + p->vx * lead; tz = p->z + p->vz * lead; want = fmaxf(p->vf, 0) + 8 + STARS * 2 + (dist > 25 ? 6 : 0);
        if (p->wreck > 0 || p->safe > 0) want = clampf(dist - 12, 0, 20);
        if (dist < 12) want = fmaxf(p->vf, 0) + 3 + STARS;                         /* a push, not a push start */
        c->path = 1;
    } else {
        if (c->path) { nearest_street(c); c->lane = 3.6f; c->path = 0; }
        float ex = c->bx - c->ax, ez = c->bz - c->az, rx = c->x - c->ax * CELL, rz = c->z - c->az * CELL, s = rx * ex + rz * ez; int nx, nz;
        toward(c, p, &nx, &nz);
        int turn = nx - c->bx != (int)ex || nz - c->bz != (int)ez;
        if (s > CELL - (turn ? 22 : 10)) { c->ax = c->bx; c->az = c->bz; c->bx = nx; c->bz = nz; ex = c->bx - c->ax; ez = c->bz - c->az; rx = c->x - c->ax * CELL; rz = c->z - c->az * CELL; s = rx * ex + rz * ez; turn = 0; }
        float ts = s + 12 + fmaxf(c->vf, 0) * 0.4f;
        tx = c->ax * CELL + ex * ts + ez * c->lane; tz = c->az * CELL + ez * ts - ex * c->lane;
        want = 58 + STARS * 4;
        if (turn) want = fminf(want, sqrtf(26 * 26 + 2 * 20 * fmaxf(0, CELL - 28 - s)));
    }
    if (fabsf(p->vf) < 9) want = fminf(want, sqrtf(36 * fmaxf(0, dist - 7.5f)));      /* pulls up next to a car that stands */
    float e = wrap(atan2f(tx - c->x, tz - c->z) - c->yaw);
    if (fabsf(e) > 0.6f) { want = fminf(want, 14); slowly = 1; }
    c->steer = clampf(e * 2.6f, -1, 1);
    c->gas = want > c->vf ? clampf((want - c->vf) * 0.4f, 0, 1) : 0; c->brake = want < c->vf - 2 ? clampf((c->vf - want) * 0.2f, 0, 1) : 0;
    c->hand = slowly && c->vf > 22; c->boostkey = 0;
    c->stuck = c->vf < 2 && want > 5 ? c->stuck + DT : 0;
}
static void police(void) {
    Car *p = &cars[0];
    int n = g.mode != G_FREE ? 0 : STARS ? (STARS + 1 < NPOLICE ? STARS + 1 : NPOLICE) : 1;
    float near = 1e9f;
    for (int i = 0; i < NPOLICE; i++) {
        Car *c = &cars[FIRSTP + i];
        float d = c->kind ? hypotf(c->x - p->x, c->z - p->z) : 1e9f;
        if (i >= n) { if (c->kind && d > 90) c->kind = K_NONE; }
        else if (!c->kind || d > 420 || (c->stuck > 3 && d > 20)) {
            spawn_traffic(c, STARS ? 110 : 150, 300);
            if (c->kind) { c->kind = K_POLICE; c->model = M_OFFICE; c->color = 0xfff0e8d8; c->stripe = 0; c->lane = 3.6f; c->path = 0; d = hypotf(c->x - p->x, c->z - p->z); }
        }
        if (c->kind && c->wreck <= 0 && d < near) near = d;
    }
    if (g.state != S_PLAY || g.mode != G_FREE) return;
    if (!STARS) { g.heat = fmaxf(0, g.heat - 0.012f * DT); g.bust = 0; return; }
    g.calm = near > 95 ? g.calm + DT : 0;
    if (g.calm > 5) {
        g.heat -= 0.22f * DT;
        if (!STARS) { g.heat = 0; say(L(ESCAPED), L(ESCAPEDSUB)); g.score += 1000; g.events |= E_CHECK; }
    }
    g.bust = near < 10 && fabsf(p->vf) < 4 && p->wreck <= 0 && p->safe <= 0 ? g.bust + DT : fmaxf(0, g.bust - DT);
    if (g.bust > 2.2f) {
        int fine = 500 * STARS; g.score = g.score > fine ? g.score - fine : 0;
        char t[64]; snprintf(t, sizeof t, L(FINE), fine);
        say(L(BUSTED), t); g.msgt = g.subt = 3.5f; g.events |= E_LOSE; g.heat = g.bust = 0; p->boost = 0;
        for (int i = 0; i < NPOLICE; i++) cars[FIRSTP + i].kind = K_NONE;
    }
}

/* ------------------------------------------------------------- crashes */
static void wreck(Car *c, float power) {
    if (c->wreck > 0 || c->safe > 0) return;
    c->wreck = c->kind == K_PLAYER ? 2.0f : c->kind == K_TRAFFIC ? 5.0f : 3.0f;
    if (c->kind == K_POLICE && c->rammed > 0) { suspicion(0.8f); g.score += 500; cars[0].boost = fminf(100, cars[0].boost + 25); }
    c->damage = clampf(0.45f + power * 0.012f, 0.45f, 1);
    c->vy += 2.5f + clampf(power * 0.11f, 0, 5);
    c->ground = 0; c->boosting = 0;
    c->spin[0] = (frnd() - 0.4f) * power * 0.22f; c->spin[1] = (frnd() - 0.5f) * power * 0.18f; c->spin[2] = (frnd() - 0.5f) * power * 0.26f;
    burst(c->x, c->y + 0.5f, c->z, c->vx, c->vz, 26);
    float d = hdist(c->x, c->z); int who = g.who;
    c->lost++; c->chain = c->grace = 0; c->mult = 1; c->loop = 0;
    if (c->kind == K_PLAYER) {
        use_view(c - cars);
        if (g.nh < 2) g.slow = 0.22f;
        g.shake = 1; g.orbit = 0; g.focust = 0;
        c->boost *= 0.6f;
        if (g.state == S_PLAY) { say(LN(JOKE0, rnd() % 10), L(WRECKED)); g.subt = g.msgt = 2.6f; }
        noise(E_CRASH, c->x, c->z);
    } else if (d < 120) noise(E_WRECK, c->x, c->z);
    if ((c->kind == K_RIVAL || c->kind == K_PLAYER) && c->rammed > 0 && c->by < g.nh && c->by != c - cars && g.state == S_PLAY && (g.nh < 2 || g.count <= 0.6f)) {
        Car *w = &cars[c->by]; use_view(c->by); w->hunted++;
        g.hunted++; g.score += 1000; if (g.mode == G_HUNT && g.nh < 2) g.limit += 8;
        g.focus = c - cars; g.focust = 1.25f;
        w->boost = fminf(100, w->boost + 35);
        char t[40];
        if (g.mode == G_HUNT) snprintf(t, sizeof t, L(OF), w->hunted, g.goal); else snprintf(t, sizeof t, "+1000");
        say(L(TAKEN), t);
        if (w->wreck <= 0 && g.nh < 2) g.slow = 0.35f;
    }
    use_view(who);
}

static void shake(const Car *c, float v) { View *w = c - cars == g.who ? &g.view : &views[c - cars]; w->shake = fmaxf(w->shake, v); }
/* hits a fixed surface with normal n */
static void hit_wall(Car *c, float nx, float nz, float depth) {
    c->x += nx * depth; c->z += nz * depth;
    float vn = c->vx * nx + c->vz * nz;
    if (vn >= 0) return;
    float limit = c->kind == K_PLAYER ? 19 : c->rammed > 0 ? 6 : c->kind == K_TRAFFIC ? 12 : 30;
    float k = c->wreck > 0 ? 1.45f : 1.15f;
    c->vx -= nx * vn * k; c->vz -= nz * vn * k;
    if (c->wreck > 0) { c->spin[1] *= -0.7f; return; }
    if (-vn > limit) { wreck(c, -vn); return; }
    c->vx *= 0.992f; c->vz *= 0.992f;
    /* turn along the wall */
    float tx = -nz, tz = nx;
    if (tx * c->vx + tz * c->vz < 0) { tx = -tx; tz = -tz; }
    if (c->vf > 3) c->yaw += wrap(atan2f(tx, tz) - c->yaw) * 0.12f;
    if (-vn > 2 || hypotf(c->vx, c->vz) > 15) {
        if (c->kind != K_TRAFFIC && (rnd() & 1)) part(P_SPARK, c->x - nx * 1.2f, c->y + 0.5f, c->z - nz * 1.2f,
            c->vx * 0.6f + nx * 3, 2 + frnd() * 2, c->vz * 0.6f + nz * 3, 0.5f, 0.1f, 0xffffc060);
    }
    if (c->kind == K_PLAYER && -vn > 5) { noise(E_HIT, c->x, c->z); shake(c, -vn * 0.03f); c->chain = 0; c->mult = 1; }
}

static int z_in(float z, float a, float b) { return z > a && z < b; }
static void world_hits(Car *c) {
    const float R = 1.15f;
    for (int e = -1; e <= 1; e += 2) {
        float ox = sinf(c->yaw) * 1.25f * e, oz = cosf(c->yaw) * 1.25f * e, px = c->x + ox, pz = c->z + oz;
        if (z_in(c->z, TUN0 - 40, TUN1 + 44) && fabsf(px - TUNX) > HROAD - 1.2f && fabsf(c->x - TUNX) < HROAD + 1 && c->y < MFLOOR + TUNH - 0.5f &&
            mountain(TUNX + (px > TUNX ? 15 : -15), pz) > c->y + 0.9f) hit_wall(c, px > TUNX ? -1 : 1, 0, fabsf(px - TUNX) - HROAD + 1.2f);
        px = c->x + ox; pz = c->z + oz;
        if (z_in(c->z, CANAL0, CANAL1) && c->y > 3.5f) {        /* railings */
            float d = px - floorf(px / CELL + 0.5f) * CELL;
            if (fabsf(d) > HROAD - 1.1f && fabsf(d) < HROAD + 1) hit_wall(c, d > 0 ? -1 : 1, 0, fabsf(d) - HROAD + 1.1f);
        }
        px = c->x + ox; pz = c->z + oz;
        float south = c->x < BEACHX ? BEACHZ : -EDGE;
        if (pz < -EDGE - 1 && px > BEACHX - R && c->x < BEACHX + 4) hit_wall(c, -1, 0, px - BEACHX + R);
        if (px < -EDGE + R) hit_wall(c, 1, 0, -EDGE + R - px);
        if (px > WORLD + EDGE - R) hit_wall(c, -1, 0, px - WORLD - EDGE + R);
        if (pz < south + R) hit_wall(c, 0, 1, south + R - pz);
        if (pz > WORLD + EDGE - R) hit_wall(c, 0, -1, pz - WORLD - EDGE + R);
        int i = (int)floorf(c->x / CELL), j = (int)floorf(c->z / CELL);
        if (i < 0 || j < 0 || i >= GRID || j >= GRID) continue;
        Cell *k = &city[i][j];
        if (k->district == D_GARAGE) {                          /* parapets of the upper floors */
            float gx = c->x + ox - GX(i), gz = c->z + oz - GZ(j), h = c->y - MFLOOR;
            if (h > 2 && h < GLEV * GH + 1 && gx > -0.6f && gz > -0.6f && gx < GLEN + 0.6f && gz < GWID + 0.6f) {
                if (gx < R) hit_wall(c, 1, 0, R - gx);
                if (gx > GLEN - R) hit_wall(c, -1, 0, gx - GLEN + R);
                if (gz < R && !(h > GLEV * GH - 0.5f && gx > 38 && gx < 58)) hit_wall(c, 0, 1, R - gz);
                if (gz > GWID - R) hit_wall(c, 0, -1, gz - GWID + R);
            }
        }
        for (int b = 0; b < k->nbox; b++) {
            const Box *q = &k->box[b];
            px = c->x + ox; pz = c->z + oz;
            float nx = px - clampf(px, q->x0, q->x1), nz = pz - clampf(pz, q->z0, q->z1), d = nx * nx + nz * nz;
            if (d >= R * R || c->y > q->y1 || (q->air && c->y + 1.6f < q->y0)) continue;
            if (d > 1e-6f) { d = sqrtf(d); hit_wall(c, nx / d, nz / d, R - d); }
            else {                              /* the centre is inside: leave by the nearest side */
                float l = px - q->x0, r = q->x1 - px, f = pz - q->z0, h = q->z1 - pz, m = fminf(fminf(l, r), fminf(f, h));
                if (m == l) hit_wall(c, -1, 0, l + R); else if (m == r) hit_wall(c, 1, 0, r + R);
                else if (m == f) hit_wall(c, 0, -1, f + R); else hit_wall(c, 0, 1, h + R);
            }
        }
        for (int t = 0; t < k->ntree; t++) {
            float nx = c->x + ox - k->tree[t].x, nz = c->z + oz - k->tree[t].z, d = hypotf(nx, nz);
            if (d < R + 0.35f && d > 0.01f && fabsf(c->y - k->tree[t].y) < 4) hit_wall(c, nx / d, nz / d, R + 0.35f - d);
        }
        if (e > 0) for (int l = 0; l < 8; l++) {
            Lamp *m = &k->lamp[l];
            if (m->broken || fabsf(m->x - c->x) > 2 || fabsf(m->z - c->z) > 2 || hypotf(c->vx, c->vz) < 5) continue;
            m->broken = 1; c->vx *= 0.97f; c->vz *= 0.97f;
            burst(m->x, m->y + 1, m->z, c->vx, c->vz, 8);
            if (c->kind == K_PLAYER) { g.events |= E_HIT; g.score += 20; suspicion(0.06f); }
        }
    }
}

static void car_pair(Car *a, Car *b) {
    float dx = b->x - a->x, dz = b->z - a->z;
    float la = half[a->model], lb = half[b->model], reach = la + lb + 2.1f;
    if (dx * dx + dz * dz > reach * reach || fabsf(a->y - b->y) > 1.8f || a->loop || b->loop) return;
    float sa = sinf(a->yaw), ca = cosf(a->yaw), sb = sinf(b->yaw), cb = cosf(b->yaw);
    float best = 0, nx = 0, nz = 0;
    for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) {
        float ex = dx + sb * lb * j - sa * la * i, ez = dz + cb * lb * j - ca * la * i, d = hypotf(ex, ez), p = 2.05f - d;
        if (p > best && d > 0.01f) { best = p; nx = ex / d; nz = ez / d; }
    }
    if (best <= 0) return;
    float ma = mass[a->model], mb = mass[b->model], wa = mb / (ma + mb), wb = 1 - wa;
    float ax = a->x, az = a->z, bx = b->x, bz = b->z;
    a->x -= nx * best * wa; a->z -= nz * best * wa; b->x += nx * best * wb; b->z += nz * best * wb;
    if (groundy(a->x, a->z, a->y) - a->y > 0.9f) { a->x = ax; a->z = az; }          /* not into the side of a ramp */
    if (groundy(b->x, b->z, b->y) - b->y > 0.9f) { b->x = bx; b->z = bz; }
    float vn = (b->vx - a->vx) * nx + (b->vz - a->vz) * nz;
    if (vn >= 0) return;
    float J = -vn * 1.35f, closing = -vn;
    a->vx -= nx * J * wa; a->vz -= nz * J * wa; b->vx += nx * J * wb; b->vz += nz * J * wb;
    if (closing > 3) burst((a->x + b->x) / 2, a->y + 0.4f, (a->z + b->z) / 2, a->vx, a->vz, closing > 9 ? 8 : 3);
    if (a->kind == K_PLAYER) {
        if (closing > 2.5f) { noise(E_HIT, b->x, b->z); shake(a, clampf(closing * 0.03f, 0, 0.7f)); }
        if (b->kind == K_PLAYER) {                                  /* two players: who drives into the other one? */
            float fa = a->vx * nx + a->vz * nz, fb = -(b->vx * nx + b->vz * nz); Car *w = fa > fb ? a : b, *v = w == a ? b : a;
            if (closing > 2.5f) { shake(b, clampf(closing * 0.03f, 0, 0.7f)); v->rammed = 1.6f; v->by = w - cars; w->boost = fminf(100, w->boost + 4); v->yawrate += (w == a ? 1 : -1) * (nx * (w == a ? cb : ca) - nz * (w == a ? sb : sa)) * closing * 0.1f; }
            if (closing > (w->boosting ? 11 : 15)) wreck(v, closing);
        } else if ((b->kind == K_RIVAL || (b->kind == K_POLICE && fabsf(a->vf) > 8)) && b->wreck <= 0) {      /* who stands does not ram */
            if (b->kind == K_POLICE && !STARS && closing > 2.5f) suspicion(1);
            if (closing > 2.5f) { b->rammed = 1.6f; b->by = a - cars; b->yawrate += (nx * cb - nz * sb) * closing * 0.12f; a->boost = fminf(100, a->boost + 4); }
            /* a good hit is enough on its own */
            if (closing > (a->boosting ? 9 : 13)) wreck(b, closing);
        } else if (b->kind == K_TRAFFIC && b->wreck <= 0) {
            float same = sa * sb + ca * cb;
            if (closing > 27 && half[b->model] > 2) wreck(a, closing);
            else if (closing > (same > 0.3f ? 40 : 30)) wreck(a, closing);
            else if (closing > 6) { g.score += 100; a->boost = fminf(100, a->boost + 6); }
            if (closing > 6) { wreck(b, closing); suspicion(0.4f); }
        }
        return;
    }
    int ra = a->kind != K_TRAFFIC, rb = b->kind != K_TRAFFIC;
    if (ra && rb) return;
    if (closing > 7) { if (!rb) wreck(b, closing); if (!ra) wreck(a, closing); }
    if ((ra ^ rb) && closing > 34) wreck(ra ? a : b, closing);
}

/* ------------------------------------------------- things on the street */
static void hit_props(Car *c) {
    float speed = hypotf(c->vx, c->vz), s = sinf(c->yaw), k = cosf(c->yaw);
    if (speed < 1.5f) return;
    int i0 = pcell(c->x - 4), i1 = pcell(c->x + 4), j0 = pcell(c->z - 4), j1 = pcell(c->z + 4);
    for (int i = i0; i <= i1; i++) for (int j = j0; j <= j1; j++) for (Prop *o = props + propcell[i * GRID + j]; o < props + propcell[i * GRID + j + 1]; o++) {
        float dx = o->x - c->x, dz = o->z - c->z;
        if (o->hit || dx > 4 || dx < -4 || dz > 4 || dz < -4 || fabsf(o->y - c->y) > 1.5f) continue;
        float f = dx * s + dz * k, r = dx * k - dz * s; int parked = o->kind == O_PARKED;
        if (fabsf(f) > (parked ? 4.0f : 2.5f) || fabsf(r) > (parked ? 1.9f : 1.25f)) continue;
        if (f * c->vf < 0 && !parked) continue;
        o->hit = 1; o->t = o->a = o->b = 0; moving[nmoving++] = o - props;
        if (parked) {
            float fast = speed;
            o->vx = c->vx * 0.55f; o->vz = c->vz * 0.55f; o->vy = 1 + speed * 0.06f; o->tilt = (frnd() - 0.5f) * 2; o->roll = (r > 0 ? -1 : 1) * speed * 0.05f;
            burst(o->x, o->y + 0.5f, o->z, c->vx, c->vz, 14);
            c->vx *= 0.62f; c->vz *= 0.62f;
            if (c->kind == K_PLAYER) { noise(E_HIT | E_WRECK, o->x, o->z); shake(c, 0.6f); g.score += 100; suspicion(0.4f); }
            if (fast > (c->kind == K_PLAYER ? 62 : 45)) { wreck(c, fast * 0.6f); return; }
            continue;
        }
        o->vx = c->vx * (0.8f + frnd() * 0.5f) + (frnd() - 0.5f) * 5; o->vz = c->vz * (0.8f + frnd() * 0.5f) + (frnd() - 0.5f) * 5; o->vy = 3 + speed * 0.09f + frnd() * 3;
        o->tilt = (frnd() - 0.3f) * 14; o->roll = (frnd() - 0.5f) * 14;
        c->vx *= 0.99f; c->vz *= 0.99f;
        if (c->kind == K_PLAYER) { g.events |= E_HIT; g.score += 10; shake(c, 0.12f); suspicion(o->kind == O_CONE ? 0.02f : 0.05f); }
    }
}
static void props_step(void) {
    for (int m = 0; m < nmoving; m++) {
        Prop *o = &props[moving[m]];
        if (o->hit == 1) {
            o->t += DT; o->vy -= 17 * DT;
            o->x += o->vx * DT; o->y += o->vy * DT; o->z += o->vz * DT;
            o->a += o->tilt * DT; o->b += o->roll * DT;
            float h = groundy(o->x, o->z, o->y + 1);
            if (o->y < h) { o->y = h; o->vy = o->vy < -3 ? -o->vy * 0.35f : 0; o->vx *= 0.8f; o->vz *= 0.8f; o->tilt *= 0.8f; o->roll *= 0.8f;
                float q = o->kind == O_PARKED ? PI : PI / 2;                  /* comes to rest on a side */
                o->a += (roundf(o->a / q) * q - o->a) * 6 * DT; o->b += (roundf(o->b / PI) * PI - o->b) * 6 * DT; }
            if (o->t > 4) o->hit = 2;
        }
        /* put back when nobody is looking */
        if (o->hit == 2 && hdist(o->x, o->z) > 300) { *o = propsave[o - props]; moving[m--] = moving[--nmoving]; }
    }
}

/* -------------------------------------------------------------- people */
static int lively(int i, int j) {
    if (i < 0 || j < 0 || i >= GRID || j >= GRID) return 0;
    int d = city[i][j].district;
    return d != D_CANAL && d != D_AIRPORT && d != D_MOUNTAIN && d != D_FOREST;
}
static void ped_place(Ped *p) {
    static const float yaw[4] = { PI / 2, 0, -PI / 2, PI };
    float x = p->ci * CELL, z = p->cj * CELL, s = p->s, d = p->d;
    switch (p->side) {
    case 0: x += s; z += d; break;
    case 1: x += CELL - d; z += s; break;
    case 2: x += CELL - s; z += CELL - d; break;
    default: x += d; z += CELL - s;
    }
    p->x = x; p->z = z;
    float want = p->state == PD_CROSS ? yaw[p->side] + PI / 2 : yaw[p->side] + (p->dir > 0 ? 0 : PI);
    p->yaw = wrap(p->yaw + wrap(want - p->yaw) * 0.15f);
    p->y = groundy(x, z, street_y(x, z) + 1);
}
static void ped_spawn(Ped *p, float near) {
    static const uint8_t mix[12] = { N_CLERK, N_CLERK, N_WALKER, N_WALKER, N_WOMAN, N_WOMAN, N_WOMAN, N_JOGGER, N_SKATER, N_SKATER, N_GRANNY, N_GRANNY };
    static const uint32_t cloth[8] = { 0xffe85038, 0xff38a0a8, 0xfff0c840, 0xff7868c8, 0xffe890b0, 0xff58b060, 0xfff0e8d8, 0xff4878c0 }, dull[4] = { 0xffa8a098, 0xff8890a0, 0xffb8a888, 0xff706c80 };
    const Car *c = &cars[g.nh > 1 ? rnd() % g.nh : 0];
    for (int k = 0; k < 6; k++) {
        int i = (int)floorf(c->x / CELL) + (int)(rnd() % 3) - 1, j = (int)floorf(c->z / CELL) + (int)(rnd() % 3) - 1;
        if (!lively(i, j)) continue;
        memset(p, 0, sizeof *p);
        p->kind = mix[rnd() % 12]; p->ci = i; p->cj = j; p->side = rnd() & 3; p->dir = rnd() & 1 ? 1 : -1; p->state = PD_WALK;
        p->d = p->d0 = p->kind == N_SKATER ? 9.6f : 16.6f + frnd() * 0.8f;
        p->s = p->d + frnd() * (CELL - 2 * p->d);
        p->speed = p->kind == N_SKATER ? 7 + frnd() * 2 : p->kind == N_JOGGER ? 3.4f : p->kind == N_GRANNY ? 0.8f : 1.3f + frnd() * 0.5f;
        p->color = p->kind == N_CLERK ? dull[rnd() & 3] : cloth[rnd() & 7]; p->color2 = cloth[rnd() & 7]; p->phase = frnd() * 6; p->hop = 2 + frnd() * 6;
        ped_place(p); p->yaw = 0; for (int n = 0; n < 30; n++) ped_place(p);
        float d = hypotf(p->x - c->x, p->z - c->z), f = (p->x - g.cam[0]) * sinf(g.camyaw) + (p->z - g.cam[2]) * cosf(g.camyaw);
        if (g.nh > 1) { if (d < 140 && hdist(p->x, p->z) > 70) return; }
        else if (d < 165 && d > (f < 0 ? near * 0.5f : near)) return;
        p->state = PD_OFF;
    }
}
static void ped_hit(Ped *p, Car *c) {
    int zombie = p->state == PD_ZOMBIE;
    p->state = PD_HIT; p->t = 0; p->vx = c->vx * 0.95f + (frnd() - 0.5f) * 4; p->vz = c->vz * 0.95f + (frnd() - 0.5f) * 4;
    p->vy = 5 + hypotf(c->vx, c->vz) * 0.09f; p->sa = (frnd() - 0.5f) * 16; p->sb = 6 + frnd() * 6;
    for (int i = 0; i < 9; i++) part(P_SPARK, p->x, p->y + 1, p->z, c->vx * 0.8f + (frnd() - 0.5f) * 9, 3 + frnd() * 6, c->vz * 0.8f + (frnd() - 0.5f) * 9, 0.6f + frnd() * 0.5f, 0.16f, 0xfffff080);
    if (g.state != S_PLAY || g.autopilot) return;
    if (zombie) {                               /* nobody files a complaint */
        weird.count++; g.score += 100; g.events |= E_PED; g.shake = fmaxf(g.shake, 0.15f); c->boost = fminf(100, c->boost + 5);
        if (weird.count % 6 == 3) say(LN(WZ0, weird.count / 6 % 3), "");
        return;
    }
    int who = g.who; use_view(c - cars);
    g.events |= E_PED; g.shake = fmaxf(g.shake, 0.2f); g.nped++;
    int free = g.mode == G_FREE, fresh = free && g.heat < 2;
    if (free) { g.heat = fminf(5.99f, g.heat < 2 ? 2 : g.heat + 0.5f); g.calm = 0; }       /* two stars at once */
    if (g.nped & 1) { g.toast = 1.8f; g.events |= E_TOASTY; if (fresh) say(L(WANTED), L(PEDSUB)); }
    else { static int last; last = (last + 1 + rnd() % 4) % 5; if (g.nped == 2) last = 0; say(LN(PED0, last), fresh ? L(PEDSUB) : ""); g.msgt = g.subt = 2.8f; }
    use_view(who);
}
static int blocked(float x, float y, float z);
#include "weird.h"
static void people(void) {
    Car *c = &cars[0]; float cs = sinf(c->yaw), ck = cosf(c->yaw), v2 = c->vx * c->vx + c->vz * c->vz, v = sqrtf(v2); int crossing = 0;
    static float said; said -= DT; g.toast = fmaxf(0, g.toast - DT);
    for (int i = 0; i < NPED; i++) crossing += peds[i].state == PD_CROSS;
    for (Ped *p = peds; p < peds + NPED; p++) {
        if (p->state == PD_OFF) {
            int z = weird.kind == W_ZOMBIE; if (!z && p >= peds + NFOLK) continue;
            if ((rnd() & (z ? 7 : 15)) == 0) { if (z && p >= peds + NFOLK / 2) shamble_in(p); else ped_spawn(p, z ? 45 : 80); }
            continue;
        }
        float dx = p->x - c->x, dz = p->z - c->z, dist2 = dx * dx + dz * dz;
        if (g.nh > 1) {                             /* the nearest player counts */
            c = &cars[0]; dist2 = 1e12f;
            for (int k = 0; k < g.nh; k++) { float a = p->x - cars[k].x, b = p->z - cars[k].z; if (a * a + b * b < dist2) { dist2 = a * a + b * b; dx = a; dz = b; c = &cars[k]; } }
            cs = sinf(c->yaw); ck = cosf(c->yaw); v2 = c->vx * c->vx + c->vz * c->vz; v = sqrtf(v2);
        }
        if (dist2 > 190 * 190) { p->state = PD_OFF; continue; }
        p->t += DT;
        if (p->state == PD_HIT) {
            p->vy -= 17 * DT; p->x += p->vx * DT; p->y += p->vy * DT; p->z += p->vz * DT; p->a += p->sa * DT; p->b += p->sb * DT;
            float h = groundy(p->x, p->z, p->y + 1);
            if (p->y < h) { p->y = h; p->vy = p->vy < -4 ? p->vy * -0.4f : 0; p->vx *= 0.75f; p->vz *= 0.75f; p->sa *= 0.8f; p->sb *= 0.8f; }
            if (p->t > 1.7f) {                      /* puff: off to the next life */
                for (int i = 0; i < 6; i++) part(P_SMOKE, p->x, p->y + 0.6f, p->z, (frnd() - 0.5f) * 4, 1 + frnd() * 2, (frnd() - 0.5f) * 4, 0.7f, 0.5f, 0xffffffff);
                p->state = PD_GHOST; p->t = p->a = p->b = 0;
            }
            continue;
        }
        if (p->state == PD_GHOST) { p->y += 2.4f * DT; p->yaw += 1.5f * DT; if (p->t > 4) p->state = PD_OFF; continue; }
        if (p->state >= PD_BEAM) {
            weird_ped(p, c, dist2);
            float f = dx * cs + dz * ck, r = dx * ck - dz * cs;
            if (p->state == PD_ZOMBIE && c->wreck <= 0 && v > 3 && fabsf(f) < 2.7f && fabsf(r) < 1.35f && fabsf(p->y - c->y) < 1.7f && f * c->vf > -2) ped_hit(p, c);
            continue;
        }
        if (p->state == PD_FLY) {
            p->vy = fmaxf(4.2f, p->vy - 7 * DT); p->y += p->vy * DT; p->x += (1.5f + sinf(p->t * 1.3f)) * DT; p->z += 1.2f * DT;
            p->a = 0.12f * sinf(p->t * 2.1f); p->b = 0.16f * sinf(p->t * 1.7f);
            if (p->t > 14) p->state = PD_OFF;
            continue;
        }
        /* does the car come this way? closest approach within the next second or so */
        float when = v > 2.5f ? (dx * c->vx + dz * c->vz) / v2 : -1, off = v > 2.5f ? fabsf(dx * c->vz - dz * c->vx) / v : 99;
        int danger = c->wreck <= 0 && fabsf(p->y - c->y) < 5 && ((when > 0 && when < 1.3f && off < 5) || (v > 1.5f && dist2 < 49));
        if (p->kind == N_GRANNY) {
            if (danger) {                           /* nobody runs over a granny */
                p->state = PD_FLY; p->t = 0; p->vy = 9.5f;
                if (g.state == S_PLAY && !g.autopilot && dist2 < 80 * 80) { g.events |= E_POP; if (said <= 0 && g.msgt <= 0) { say(L(GRANNY), L(GRANNYSUB)); said = 9; } }
                continue;
            }
        } else {
            if (danger) p->fear = 1.6f;
            float f = dx * cs + dz * ck, r = dx * ck - dz * cs;
            if (c->wreck <= 0 && v > 3 && fabsf(f) < 2.7f && fabsf(r) < 1.35f && fabsf(p->y - c->y) < 1.7f && f * c->vf > -2) { ped_hit(p, c); continue; }
        }
        p->fear = fmaxf(0, p->fear - DT);
        float go = p->speed * (p->fear > 0 && p->kind != N_SKATER ? 2.6f : 1);
        p->phase += go * DT * (p->kind == N_SKATER ? 0.5f : p->kind == N_JOGGER || p->fear > 0 ? 2.4f : 3.6f);
        if (p->state == PD_CROSS) {
            p->d -= go * 1.3f * DT;
            if (p->d < -p->d0) {                    /* over there it is the opposite side of the next block */
                static const int8_t X[4] = { 0, 1, 0, -1 }, Z[4] = { -1, 0, 1, 0 };
                p->ci += X[p->side]; p->cj += Z[p->side]; p->side ^= 2; p->s = CELL - p->s; p->dir = -p->dir; p->d = p->d0; p->state = PD_WALK;
            }
        } else {
            p->s += p->dir * go * DT;
            if (p->s > CELL - p->d) { p->side = (p->side + 1) & 3; p->s = p->d; } else if (p->s < p->d) { p->side = (p->side + 3) & 3; p->s = CELL - p->d; }
            if (p->kind != N_SKATER && p->kind != N_JOGGER && crossing < 5 && p->s > 32 && p->s < 128 && (rnd() & 1023) == 0 &&
                lively(p->ci + (p->side == 1) - (p->side == 3), p->cj + (p->side == 2) - (p->side == 0))) { p->state = PD_CROSS; crossing++; }
        }
        ped_place(p);
        if (p->kind == N_SKATER) {                  /* swings around parked cars and jumps now and then, with a full turn */
            p->hop -= DT; p->d = p->d0 + 0.8f * sinf(p->t * 1.4f);
            if (p->hop < 0) { float q = -p->hop / 0.8f; p->y += 5.2f * q * (1 - q); p->a = 0; p->b = q; if (q >= 1) { p->hop = 3 + frnd() * 6; p->b = 0; } }
        }
    }
}

/* ------------------------------------------------------------- driving */
static void wreck_step(Car *c) {
    c->wreck -= DT;
    c->vy -= 17 * DT;
    c->x += c->vx * DT; c->y += c->vy * DT; c->z += c->vz * DT;
    c->pitch += c->spin[0] * DT; c->yaw += c->spin[1] * DT; c->roll += c->spin[2] * DT;
    float h = groundy(c->x, c->z, c->y) + 0.45f * fabsf(sinf(c->roll)) + 0.5f * fabsf(sinf(c->pitch));
    if (c->y < h) {
        c->y = h;
        if (c->vy < -4) { burst(c->x, c->y, c->z, c->vx, c->vz, 5); c->vy *= -0.35f; } else c->vy = 0;
        float k = 1 - 1.3f * DT;
        c->vx *= k; c->vz *= k;
        for (int i = 0; i < 3; i++) c->spin[i] *= 1 - 2.2f * DT;
        /* come to rest on the wheels or on the roof */
        c->roll -= sinf(2 * c->roll) * 2.5f * DT; c->pitch -= sinf(2 * c->pitch) * 2.5f * DT;
    }
    if ((rnd() & 7) == 0) part(P_SMOKE, c->x, c->y + 0.8f, c->z, c->vx * 0.2f, 2, c->vz * 0.2f, 0.9f, 0.45f, 0xff58546c);
    world_hits(c);
    if (c->wreck > 0) return;
    if (c->kind == K_PLAYER) { recover(c); if (g.nh < 2) g.slow = 1; }
    else if (c->kind == K_RIVAL) {
        if (g.mode == G_HUNT) {                 /* the next one enters somewhere ahead */
            const Car *p = &cars[g.nh > 1 ? rnd() % g.nh : 0]; int d = (int)(rnd() & 3), i = (int)clampf(p->x / CELL + 0.5f + 2 * DX[d], 0, GRID), j = (int)clampf(p->z / CELL + 0.5f + 2 * DZ[d], 0, GRID);
            c->ax = c->bx = i; c->az = c->bz = j; next_edge(c); place_on_edge(c, 30); set_speed(c, 25); c->safe = 1.5f;
        } else if (g.mode == G_HILL) place_on_path(c, c->path);
        else {                                  /* back on its route */
            place_on_edge(c, 40); set_speed(c, 25); c->safe = 2;
        }
    } else if (c->kind == K_POLICE) c->kind = K_NONE;
    else c->stuck = 99;
}

/* round and round: the way is fixed, the speed is not */
static void loop_step(Car *c) {
    const Stunt *q = &stunts[c->loop - 1];
    if (c->boosting) c->boost = fmaxf(0, c->boost - 15 * DT);
    c->vf += ((c->boosting ? 14 : 8) * c->gas - 12 * sinf(c->la)) * DT;
    c->la += fmaxf(c->vf, 0) / LOOPR * DT;
    float s = LOOPR * sinf(c->la), r = LOOPIN + (LOOPOUT - LOOPIN) * c->la / (2 * PI);
    c->x = q->x + q->dx * s + q->dz * r; c->z = q->z + q->dz * s - q->dx * r; c->y = q->y + LOOPR * (1 - cosf(c->la));
    c->yaw = atan2f(q->dx, q->dz); c->pitch = c->la > PI ? c->la - 2 * PI : c->la; c->roll = c->vl = c->yawrate = c->drift = 0;
    c->vx = q->dx * c->vf * cosf(c->la); c->vz = q->dz * c->vf * cosf(c->la); c->vy = c->vf * sinf(c->la);
    c->wheel = wrap(c->wheel + c->vf * DT / 0.34f);
    if (c->vf < 7 && c->la > 1.2f && c->la < 5) {   /* too slow for the ceiling */
        c->loop = 0; c->safe = 0; c->ground = 0;
        if (ISP(c)) { use_view(c - cars); wreck(c, 12); if (g.state == S_PLAY) { say(L(TOOSLOW), L(TOOSLOWSUB)); g.msgt = g.subt = 2.4f; } use_view(0); } else wreck(c, 12);
        return;
    }
    if (c->la < 2 * PI) return;
    c->loop = 0; c->pitch = 0; c->y = q->y; c->vy = 0; c->ground = 1; c->vx = q->dx * c->vf; c->vz = q->dz * c->vf;
    c->boost = fminf(100, c->boost + 30);
    if (ISP(c) && g.state == S_PLAY) { use_view(c - cars); say(L(LOOPING), "+Boost"); g.score += 1000; g.events |= E_CHECK; use_view(0); }
}
static void drive_step(Car *c) {
    if (c->loop) { loop_step(c); return; }
    float s = sinf(c->yaw), k = cosf(c->yaw);
    c->vf = c->vx * s + c->vz * k; c->vl = c->vx * k - c->vz * s;
    if (c->safe > 0) c->safe -= DT;
    if (c->rammed > 0) c->rammed -= DT;
    float vmax = c->kind == K_TRAFFIC ? (c->model == M_FIRE ? 31 : 24) : c->kind == K_POLICE ? 84 : 73, acc = c->kind == K_TRAFFIC ? 7 : 19;
    int start = c->boostkey && !c->boosting && c->boost >= 100;       /* only a full bar burns */
    if (start) { c->boosting = 1; if (c->kind == K_PLAYER) { noise(E_BOOST, c->x, c->z); shake(c, 0.55f); } }
    if (!c->boostkey || c->boost <= 0 || c->kind == K_TRAFFIC) c->boosting = 0;
    if (c->boosting) { c->boost = fmaxf(0, c->boost - 15 * DT); vmax = 94; acc = 32; c->gas = 1; }
    if (c->gear && g.mode == G_DRAG && c->kind != K_TRAFFIC) {      /* short gears pull, long ones run */
        static const float pull[7] = { 0, 19, 16, 13, 10.5f, 8.5f, 7 }; float r = clampf(c->rpm, 0, 1.2f);
        acc = pull[c->gear] * (r > 0.99f ? 0 : r < 0.35f ? 0.45f + r : 0.75f + 0.45f * r) + (c->kick > 0 ? 6 : 0) + (c->boosting ? 9 : 0);
        if (c->blown) acc = 0; else if (c->boosting && r > 0.99f) c->boosting = 0;
        vmax = 200;
    }
    if (c->ground) {
        float slope = groundy(c->x + s, c->z + k, c->y) - groundy(c->x - s, c->z - k, c->y);      /* over 2 m */
        float a = c->gas * acc * (1 - clampf(c->vf / vmax, 0, 1.3f) * clampf(c->vf / vmax, 0, 1.3f));
        if (c->brake > 0) a -= c->vf > 0.5f ? 34 * c->brake : 9 * c->brake * (1 + clampf(c->vf / 12, -1, 0));
        if (c->hand) a -= clampf(c->vf, -9, 9);
        a -= c->vf * 0.045f + clampf(c->vf, -1, 1) * 0.6f + slope * 2.5f;
        c->vf += a * DT;
        /* drifting: started with the handbrake or by braking into a turn, held by steering */
        int slide = fabsf(c->steer) > 0.3f && c->vf > 14 && (c->hand || (c->brake > 0.2f && c->gas > 0.2f));
        float to = slide ? 1 : (c->drift > 0.3f && fabsf(c->steer) > 0.25f && c->gas > 0.2f && c->vf > 14) ? 0.85f : 0;
        c->drift += (to - c->drift) * (to > c->drift ? 6 : 2.4f) * DT;
        float grip = 9.5f - 7.0f * c->drift, gx = grip * DT, lost = c->vl * gx * (1 - gx * (0.5f - gx / 6));    /* 1 - exp(-gx) */
        float most = c->vf * c->vf + c->vl * c->vl;
        c->vl -= lost;
        if (c->vf > 0) {                                                            /* turning costs little speed, but is no engine */
            float v = c->vf + fabsf(lost) * 0.55f;
            if (v > vmax) v = fmaxf(fmaxf(vmax, c->vf), fminf(v, sqrtf(fmaxf(0, most - c->vl * c->vl))));
            c->vf = v;
        }
        float v = fabsf(c->vf), turn = c->kind == K_TRAFFIC ? fminf(v / 5.5f, 1.6f) : fminf(v / 6.5f, 36 / fmaxf(v, 1));
        float want = c->steer * turn * (1 + 0.75f * c->drift) * (c->vf < -0.5f ? -1 : 1);
        c->yawrate += (want - c->yawrate) * (1 - expf(-9 * DT));
    } else {
        c->yawrate *= 1 - 0.6f * DT;
        c->air += DT;
    }
    c->yaw = wrap(c->yaw + c->yawrate * DT);
    c->vx = s * c->vf + k * c->vl; c->vz = k * c->vf - s * c->vl;
    c->wheel = wrap(c->wheel + c->vf * DT / 0.34f);
    /* ordinary traffic far away only keeps to its lane */
    int far = c->kind == K_TRAFFIC && c->ground && c->rammed <= 0 && fabsf(c->yawrate) < 0.2f && (g.nh > 1 ? hdist(c->x, c->z) > 130 : fabsf(c->x - cars[0].x) + fabsf(c->z - cars[0].z) > 130);
    float ox = c->x, oz = c->z, before = groundy(ox, oz, c->y);
    c->x += c->vx * DT; c->z += c->vz * DT;
    if (!far) world_hits(c);
    if (c->kind != K_TRAFFIC && c->wreck <= 0) hit_props(c);
    if (c->wreck > 0) return;
    if (nstunt && c->ground && c->vf > 12) for (int k = 0; k < nstunt; k++) {           /* into a loop? */
        const Stunt *q = &stunts[k]; if (q->kind != ST_LOOP) continue;
        float a = c->x - q->x, b = c->z - q->z, l = a * q->dx + b * q->dz, r = a * q->dz - b * q->dx, m = (c->vx * q->dx + c->vz * q->dz) * DT;
        if (l >= 0 && l < m && fabsf(r - LOOPIN) < 3.4f) { c->loop = k + 1; c->la = 0.02f; c->air = 0; if (ISP(c)) g.events |= E_WHOOSH; return; }
    }
    float h = groundy(c->x, c->z, c->y);
    if (c->y < 0.3f && h < -1) {                /* the canal */
        for (int i = 0; i < 14; i++) part(P_SHARD, c->x, 1, c->z, (frnd() - 0.5f) * 12, 5 + frnd() * 8, (frnd() - 0.5f) * 12, 1, 0.4f, 0xffa0e8ff);
        c->safe = 0; wreck(c, 6); c->vx *= 0.2f; c->vz *= 0.2f; c->vy = 0;
        if (c->kind == K_PLAYER) { noise(E_SPLASH, c->x, c->z); if (g.state == S_PLAY) { use_view(c - cars); say(L(WET), L(WETSUB)); g.msgt = g.subt = 2.6f; use_view(0); } }
        return;
    }
    if (h - c->y > 0.9f) {                      /* the side of a ramp */
        c->x = ox; c->z = oz; c->vx *= -0.3f; c->vz *= -0.3f; h = before;
        if (c->kind == K_PLAYER) g.events |= E_HIT;
        if (h - c->y > 0.9f) c->y = h;          /* another car pushed it into the ramp: up it goes */
    }
    c->vy -= 17 * DT;
    c->y += c->vy * DT;
    if (c->y <= h || (c->ground && c->y - h < 0.05f)) {
        if (!c->ground) {
            if (c->kind == K_PLAYER && c->air > 0.45f) {
                use_view(c - cars);
                g.events |= E_LAND; g.shake = fmaxf(g.shake, 0.3f);
                if (g.state == S_PLAY && c->air > 0.8f) {
                    char t[40]; snprintf(t, sizeof t, L(SECONDS), (double)c->air);
                    say(L(JUMP), t); g.score += (int)(c->air * 300); c->boost = fminf(100, c->boost + c->air * 15);
                }
                use_view(0);
            }
            c->air = 0;
        }
        c->y = h; c->ground = 1;
        c->vy = clampf((h - before) / DT, -25, 9);
        if (far) { c->pitch = atanf((h - before) / fmaxf(fabsf(c->vf) * DT, 0.02f)); return; }
        float f = groundy(c->x + s * 1.4f, c->z + k * 1.4f, c->y), r = groundy(c->x - s * 1.4f, c->z - k * 1.4f, c->y);
        if (fabsf(f - c->y) > 1.5f) f = c->y;
        if (fabsf(r - c->y) > 1.5f) r = c->y;
        c->pitch += (atan2f(f - r, 2.8f) - c->pitch) * 0.3f;
        c->roll += (clampf(-c->yawrate * c->vf * 0.0022f, -0.12f, 0.12f) - c->roll) * 0.15f;
    } else {
        c->ground = 0;
        c->pitch += (-0.05f - c->pitch) * 0.7f * DT;
    }
    if (c->kind != K_TRAFFIC && c->ground && c->drift > 0.45f && fabsf(c->vl) > 3 && (rnd() & 1))
        part(P_SMOKE, c->x - s * 1.4f, c->y + 0.2f, c->z - k * 1.4f, c->vx * 0.15f, 0.8f, c->vz * 0.15f, 0.7f, 0.5f, 0xffb0a8a0);
}

/* ------------------------------------------------------------- events */
static void gate(int i, int j) { g.cpx[g.ncp] = i * CELL; g.cpz[g.ncp] = j * CELL; g.cppath[g.ncp++] = g.nroute - 1; }
static void make_route(int n, int i, int j, int d) {
    int run = 0;
    g.nroute = g.ncp = 0;
    g.rx[g.nroute] = i; g.rz[g.nroute++] = j;
    int len = 2 + rnd() % 2;
    for (int guard = 0; g.nroute < n && guard < 1000; guard++) {
        int seen = 0, ni = i + DX[d], nj = j + DZ[d];
        for (int k = 1; k < g.nroute; k++) if (g.rx[k - 1] == ni && g.rz[k - 1] == nj && guard < 500) seen = 1;
        if (run >= len && i == 1 && j == 8) len++;              /* no turns in the tunnel */
        if (run >= len || !street(i, j, ni, nj) || seen) {
            if (run && g.ncp < NROUTE - 1 && !(g.ncp && g.cpx[g.ncp - 1] == i * CELL && g.cpz[g.ncp - 1] == j * CELL)) gate(i, j);
            d = (d + (run ? ((rnd() & 1) ? 1 : 3) : 1)) & 3; run = 0; len = 1 + rnd() % 3;
            continue;
        }
        i = ni; j = nj; run++;
        g.rx[g.nroute] = i; g.rz[g.nroute++] = j;
    }
    if (!g.ncp || g.cpx[g.ncp - 1] != i * CELL || g.cpz[g.ncp - 1] != j * CELL) gate(i, j);
}

/* a circuit: w blocks ahead, h to the left, back again */
static void make_circuit(int i, int j, int d, int w, int h, int laps) {
    int side = h < 0 ? 1 : 3, n[2] = { w, h < 0 ? -h : h };
    g.nroute = g.ncp = 0; g.rx[g.nroute] = i; g.rz[g.nroute++] = j;
    for (int e = 0; e < laps * 4; e++, d = (d + side) & 3) {
        for (int k = 0; k < n[e & 1] && g.nroute < NROUTE; k++) { i += DX[d]; j += DZ[d]; g.rx[g.nroute] = i; g.rz[g.nroute++] = j; }
        gate(i, j);
    }
}
static void hill_route(void) {
    g.nroute = g.ncp = 0;
    for (int k = 45; k < NPATH; k += 29) { int m = k + 29 < NPATH ? k : NPATH - 5; g.cpx[g.ncp] = MX0 + mpath[m][0]; g.cpz[g.ncp] = MZ0 + mpath[m][2]; g.cppath[g.ncp++] = m; if (m != k) break; }
}
void event_route(int e) {
    const Event *v = &events[e]; uint32_t keep = seed;
    seed = 7919u * v->seed + 104729u; rnd(); rnd();
    if (v->mode == G_HILL || (v->mode == G_DRIFT && !v->w)) hill_route();
    else if (v->mode == G_HUNT) { g.nroute = 2; g.ncp = 0; g.rx[0] = v->i; g.rz[0] = v->j; g.rx[1] = v->i + DX[v->dir]; g.rz[1] = v->j + DZ[v->dir]; }
    else if (v->mode == G_DRAG) { g.nroute = g.ncp = 0; for (int k = 0; k <= v->len; k++) { g.rx[g.nroute] = v->i + k * DX[v->dir]; g.rz[g.nroute++] = v->j + k * DZ[v->dir]; } gate(g.rx[v->len], g.rz[v->len]); }
    else if (v->w) make_circuit(v->i, v->j, v->dir, v->w, v->h, v->laps);
    else make_route(v->len, v->i, v->j, v->dir);
    seed = keep;
}
/* ramps and loops on the straight parts of the route */
static void build_stunts(void) {
    nstunt = 0;
    for (int k = 1, last = 0, n = 0; k + 1 < g.nroute && nstunt < NSTUNT; k++) {
        int dx = g.rx[k + 1] - g.rx[k], dz = g.rz[k + 1] - g.rz[k], j = g.rz[k] < g.rz[k + 1] ? g.rz[k] : g.rz[k + 1], loop = n % 2, had = 0;
        if (k - last < 2 || (dz && (j == CANAL || (g.rx[k] == 1 && j >= 7)))) continue;                 /* bridges and the tunnel */
        if (loop && (g.rx[k] - g.rx[k - 1] != dx || g.rz[k] - g.rz[k - 1] != dz)) { if (k - last < 5) continue; loop = 0; }      /* only with a run-up */
        for (int m = 0; m < nstunt; m++) had |= fabsf(stunts[m].x - (g.rx[k] + 0.5f * dx) * CELL) + fabsf(stunts[m].z - (g.rz[k] + 0.5f * dz) * CELL) < 60;
        if (had) { last = k; continue; }                                                                    /* next lap */
        float s = loop ? 74 : 46, x = g.rx[k] * CELL + dx * s, z = g.rz[k] * CELL + dz * s;
        stunts[nstunt] = (Stunt){ x, z, 0, dx, dz, loop ? ST_LOOP : ST_KICK }; stunts[nstunt].y = street_y(x, z); nstunt++; last = k; n++;
    }
    /* what is parked in the way goes home */
    for (int m = 0; m < nstunt; m++) for (int k = 0; k < nprop; k++) if (!props[k].hit && hypotf(props[k].x - stunts[m].x, props[k].z - stunts[m].z) < 24) { props[k].hit = 2; props[k].y = -60; moving[nmoving++] = k; }
}
static void begin(int mode) {                   /* the route is there: everybody to the start */
    Car *p = &cars[0];
    g.mode = mode; g.state = S_PLAY; g.clock = 0; g.limit = 0; g.hunted = 0; g.goal = 8; g.place = 1; g.won = g.won3 = 0; g.slow = 1; g.over = 0; nstunt = 0; g.guide = 0;
    int hill = mode == G_HILL || (mode == G_DRIFT && !g.nroute), field = mode == G_TIME || mode == G_DRIFT ? 0 : mode == G_DRAG ? 3 : NRIVAL;
    if (mode == G_FREE) { g.count = 0; g.nroute = g.ncp = 0; for (int i = 1; i <= NRIVAL; i++) cars[i].kind = K_NONE; }
    else {
        g.count = 3.6f; g.dragx = g.nroute > 1 && g.rx[1] != g.rx[0];
        if (mode == G_STUNT) build_stunts();
        for (int i = 0; i <= NRIVAL; i++) {
            Car *c = &cars[i]; int human = i < g.nh;
            if (!human && i > field) { c->kind = K_NONE; continue; }
            float boost = human ? fmaxf(40, c->boost) : 60; int model = c->model; uint32_t col = c->color, stripe = c->stripe, neon = c->neon;
            memset(c, 0, sizeof *c); c->mult = 1; c->gear = 1; c->by = 255; c->place = i + 1;
            c->kind = human ? K_PLAYER : K_RIVAL; c->model = human ? model : (i - 1) % 4; c->color = human ? col : rivalpaint[i - 1]; c->stripe = human ? stripe : 0xfff8f8f8;
            c->neon = human ? neon : neons[rivalneon[i - 1]]; c->boost = mode == G_DRAG ? 40 : boost;
            if (hill) { c->lane = i & 1 ? 2.6f : -2.6f; place_on_path(c, 18 - 3 * i > 2 ? 18 - 3 * i : 2); c->safe = 0; continue; }
            c->ax = g.rx[0]; c->az = g.rz[0]; c->bx = g.rx[1]; c->bz = g.rz[1]; c->path = 1;
            c->lane = i & 1 ? 8.5f : 3.5f;
            if (mode == G_DRAG) { c->lane = draglane[(int[]){ 2, 1, 3, 0 }[i]]; place_on_edge(c, 40); }
            else place_on_edge(c, mode == G_HUNT && g.nh < 2 ? (i ? 45 + 9 * (i / 2) : 18) : 48 - 9 * (i / 2));
        }
        for (int i = FIRSTP; i < NCAR; i++) {
            if (hdist(cars[i].x, cars[i].z) < 90) cars[i].kind = K_NONE;
            for (int k = 0; k < nstunt; k++) if (hypotf(cars[i].x - stunts[k].x, cars[i].z - stunts[k].z) < 30) cars[i].kind = K_NONE;
        }
        if (mode == G_HUNT) g.limit = g.nh > 1 ? 120 : 75;
        if (mode == G_TIME) g.limit = 18;
        if (mode == G_SPRINT || mode == G_STUNT) g.limit = 30;
        if (mode == G_HILL) g.limit = 26;
        if (mode == G_DRIFT) g.limit = 75;
        if (mode == G_DRAG) g.limit = 60;
    }
    p->finish = 0; g.heat = g.calm = g.bust = 0; { int last = weird.last; memset(&weird, 0, sizeof weird); weird.last = last; weird.wait = FIRSTWAIT; }
    for (int i = 0; i < NPED; i++) if (peds[i].state >= PD_BEAM) peds[i].state = PD_OFF;
    for (int i = 0; i < NPOLICE; i++) cars[FIRSTP + i].kind = K_NONE;
    for (int k = 0; k < g.nh; k++) {
        use_view(k); cars[k].cp = 0;
        say(g.ev >= 0 ? events[g.ev].name : LN(FREE, mode), mode == G_DRAG && g.pedals ? L(H_DRAG2) : LN(H_FREE, mode)); g.subt = g.msgt = 3.5f; g.focust = g.shake = 0; g.camyaw = cars[k].yaw; if (g.fov < 0.5f) g.fov = 1.1f;
    }
    use_view(0);
    if (mode == G_FREE) p->path = 0;
}
void game_start(int mode) {
    const Car *p = &cars[0];
    g.ev = -1;
    if (mode != G_FREE) {
        int si = 5, sj = 5; float sd = 1e9f;
        for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) {           /* the nearest real crossing */
            if ((i == 1 && j == 8) || (i == 3 && j == 9) || ((i == 8 || i == 9) && j == 9)) continue;
            float d = hypotf(p->x - i * CELL, p->z - j * CELL); if (d < sd) { sd = d; si = i; sj = j; }
        }
        if (mode == G_HILL) hill_route();
        else if (mode == G_DRAG) { event_route(13); }
        else make_route(mode == G_TIME ? 20 : 26, si, sj, HEADING);
    }
    begin(mode);
}
void event_start(int e) {
    g.ev = e; g.tod = (float[]){ 0.12f, 0.52f, DUSK + 0.02f }[events[e].night];
    event_route(e); begin(events[e].mode);
}

/* --------------------------------------------------------- the end of a race */
const int driftgoal[3] = { 4000, 9000, 16000 };
static void bank(Car *c) {                      /* the points of a drift are safe */
    if (c->chain >= 100) { c->pts += c->chain; if (c - cars == g.who) { char t[24]; snprintf(t, sizeof t, "+%d", (int)c->chain); if (g.msgt <= 0.6f) say(t, ""); g.msgt = fminf(g.msgt, 1.1f); } g.events |= E_PICK; }
    c->chain = 0;
}
static void finish(int medal) {                 /* 0: lost, 1 bronze, 2 silver, 3 gold */
    Car *p = &cars[0]; float mark = g.mode == G_DRIFT ? p->pts : g.mode == G_HUNT ? p->hunted : g.clock;
    g.won3 = medal; g.won = medal > (g.mode == G_SPRINT || g.mode == G_HILL || g.mode == G_STUNT || g.mode == G_DRAG ? 2 : 0);
    g.state = S_RESULT; g.events |= medal ? E_WIN : E_LOSE; g.slow = 1; g.menu = 0; g.dirty = 1; g.from = 0;
    for (int k = 0; k < g.nh; k++) { Car *c = &cars[k]; if (!c->finish) c->finish = 9999; if (c->wreck <= 0 && !c->loop && g.mode != G_HILL && g.nroute) { nearest_street(c); c->lane = 5; c->path = g.nroute; } }
    if (g.nh > 1) return;
    g.score += medal * 2000;
    if (g.ev < 0 || !medal) return;
    int more = g.mode == G_DRIFT || g.mode == G_HUNT;
    if (medal > g.medal[g.ev]) g.medal[g.ev] = medal;
    if (g.best[g.ev] == 0 || (more ? mark > g.best[g.ev] : mark < g.best[g.ev])) g.best[g.ev] = mark;
}
static void rules(void) {
    Car *p = &cars[0];
    if (g.mode == G_FREE) {
        g.near_event = 0;
        for (int i = 0; i < NEVENT; i++)
            if (hypotf(p->x - events[i].i * CELL, p->z - events[i].j * CELL) < 16) { g.near_event = i + 1; if (g.guide == i + 1) g.guide = 0; }
        return;
    }
    g.clock += DT;
    int race = (g.mode == G_TIME && g.nh > 1) || g.mode == G_SPRINT || g.mode == G_HILL || g.mode == G_STUNT || g.mode == G_DRAG, path = g.mode == G_HILL || (g.mode == G_DRIFT && !g.nroute);
    for (int i = 0; i <= NRIVAL; i++) {
        Car *c = &cars[i]; int human = i < g.nh;
        if (!c->kind || g.mode == G_HUNT || c->cp >= g.ncp || c->finish) continue;
        if (hypotf(c->x - g.cpx[c->cp], c->z - g.cpz[c->cp]) < (path ? 11 : 26) ||
            ((!human || g.autopilot) && g.mode != G_DRAG && c->path > g.cppath[c->cp])) {
            c->cp++;
            if (c->cp == g.ncp && g.mode != G_DRIFT) { c->finish = g.clock; if (g.mode == G_DRAG || human) { nearest_street(c); c->path = g.nroute; } }
            if (human) {
                use_view(i);
                g.events |= E_CHECK; g.score += 200; c->boost = fminf(100, c->boost + 8);
                if (g.mode == G_DRIFT) { c->mult = c->mult < 8 ? c->mult + 1 : 8; if (c->cp == g.ncp) { bank(c); c->finish = g.clock; } }
                else if (c->cp < g.ncp && g.nh < 2) {
                    float d = (fabsf(g.cpx[c->cp] - g.cpx[c->cp - 1]) + fabsf(g.cpz[c->cp] - g.cpz[c->cp - 1])) / CELL;
                    g.limit += g.mode == G_HILL ? 8 : g.mode == G_TIME ? 1 + d * 2.7f : 2.5f + d * 3.9f; say(L(GATE), L(PLUSTIME));
                } else if (c->cp == g.ncp) say(L(FINISHED), "");
                use_view(0);
            }
        }
    }
    float pos[NRIVAL + 1];                      /* who leads? */
    for (int i = 0; i <= NRIVAL; i++) { const Car *c = &cars[i]; pos[i] = !c->kind ? -1e9f : g.mode == G_DRIFT ? c->pts + c->chain : g.mode == G_HUNT ? c->hunted : race_pos(c); }
    for (int i = 0; i <= NRIVAL; i++) { cars[i].place = 1; for (int k = 0; k <= NRIVAL; k++) if (k != i && (pos[k] > pos[i] || (pos[k] == pos[i] && k < i))) cars[i].place++; }
    g.place = p->place; int medal = g.place < 4 ? 4 - g.place : 0;
    if (g.nh > 1) {                             /* until the last one has arrived, but not for ever */
        int in = 0; for (int k = 0; k < g.nh; k++) in += cars[k].finish > 0 || cars[k].blown;
        if (in) g.over += DT;
        if (!race || g.mode == G_DRAG) { g.limit -= DT; if (g.limit <= 0) { g.limit = 0; for (int k = 0; k < g.nh; k++) { use_view(k); if (g.mode == G_DRIFT && !cars[k].finish) bank(&cars[k]); } use_view(0); finish(1); return; } }
        else g.limit = fmaxf(0, 30 - g.over);
        if (in == g.nh || g.over > 30) finish(1);
        return;
    }
    g.limit -= DT;
    int out = g.limit <= 0; if (out) g.limit = 0;
    switch (g.mode) {
    case G_DRAG: if (p->finish || out) finish(p->finish ? medal : 0); else if (p->blown && p->vf < 4) finish(0); break;
    case G_TIME: if (p->finish) finish(g.limit > 14 ? 3 : g.limit > 7 ? 2 : 1); else if (out) finish(0); break;
    case G_HUNT: { int n = p->hunted; if (n >= g.goal || out || p->lost >= 4) finish(n >= g.goal ? 3 : n >= 5 ? 2 : n >= 3 ? 1 : 0); break; }
    case G_DRIFT: if (p->finish || out) { bank(p); finish(p->pts >= driftgoal[2] ? 3 : p->pts >= driftgoal[1] ? 2 : p->pts >= driftgoal[0] ? 1 : 0); } break;
    default: if (p->finish) finish(medal); else if (out) finish(0);
    }
}

static int area_at(float x, float z) {
    int i = (int)floorf(x / CELL), j = (int)floorf(z / CELL);
    if (z < -18 && x < BEACHX) return 1;
    if (i < 0 || j < 0 || i >= GRID || j >= GRID) return 0;
    switch (city[i][j].district) {
    case D_HARBOUR: return 2; case D_CANAL: return 3; case D_GARAGE: return x > GX(i) && x < GX(i) + GLEN && z > GZ(j) && z < GZ(j) + GWID ? 4 : 0;
    case D_INDUSTRY: return 5; case D_FOREST: return 6; case D_AIRPORT: return 7; case D_MOUNTAIN: return fabsf(x - TUNX) < HROAD && cars[0].y < MFLOOR + 4 ? 9 : 8; }
    return 0;
}
static void sights(void) {
    static float since; static int last;
    int a = area_at(cars[0].x, cars[0].z);
    since += DT;
    if (a != last) { last = a; since = 0; }
    if (a && a != g.area && since > 0.5f && g.msgt <= 0 && cars[0].wreck <= 0) { g.area = a; say(LN(AREA1, (a - 1) * 2), LN(AREA1, (a - 1) * 2 + 1)); }
}

static void visit(void) {                       /* into a workshop */
    Car *p = &cars[0]; int in = 0;
    for (int i = 0; i < NSHOP; i++) if (fabsf(p->x - shops[i][0]) < 5.5f && p->z > shops[i][2] - 5 && p->z < shops[i][2] + 7 && fabsf(p->y - shops[i][1]) < 3) in = i + 1;
    if (!in) { g.shop = 0; return; }
    if (g.shop || p->wreck > 0) return;
    g.shop = in; g.state = S_PAINT; g.events |= E_CHECK; g.orbit = 0;
    p->x = shops[in - 1][0]; p->z = shops[in - 1][2]; p->yaw = PI; p->y = groundy(p->x, p->z, p->y); p->steer = p->brake = p->gas = 0; p->boosting = 0;
    p->vx = p->vy = p->vz = p->vf = p->vl = p->yawrate = p->drift = p->roll = 0;
}

static void bonuses(void) {                     /* for the player g.who */
    Car *p = ME;
    float v = p->vf;
    if (!g.who) g.oncoming = 0;
    if (p->wreck > 0) return;
    int slide = p->drift > 0.42f && fabsf(p->vl) > 3 && p->ground;
    if (slide && p->drift > 0.5f && fabsf(p->vl) > 4) { p->boost += 9 * DT; g.score += 1; }
    if (g.mode == G_DRIFT && g.count <= 0.6f) {
        if (slide && v > 6) { p->chain += (fabsf(p->vl) * 6 + v * 2.5f) * p->mult * DT; p->grace = 0.9f; }
        else if (p->grace > 0 && (p->grace -= DT) <= 0) bank(p);
    }
    if (v > 25 && p->ground && g.mode != G_DRAG) {      /* on the wrong side of the street */
        float ox = p->x - floorf(p->x / CELL + 0.5f) * CELL, oz = p->z - floorf(p->z / CELL + 0.5f) * CELL, s = sinf(p->yaw), c = cosf(p->yaw);
        if ((fabsf(c) > 0.9f && fabsf(ox) < 13 && fabsf(oz) > 16 && ox * c < -1.5f) ||
            (fabsf(s) > 0.9f && fabsf(oz) < 13 && fabsf(ox) > 16 && oz * s > 1.5f)) { if (!g.who) g.oncoming = 1; p->boost += 6 * DT; }
    }
    for (Car *o = cars + FIRSTT; o < cars + NCAR; o++) {
        if (o->kind != K_TRAFFIC || o->wreck > 0) continue;
        if (o->nearmiss > 0) { if (!g.who) o->nearmiss -= DT; continue; }
        if (v > 28 && fabsf(o->x - p->x) < 6 && hypotf(o->x - p->x, o->z - p->z) < 3 + half[o->model]) {
            o->nearmiss = 3; p->boost += 7; g.score += 50; g.events |= E_WHOOSH;
            if (g.msgt <= 0.4f) say(L(CLOSE), "+Boost");
        }
    }
    if (g.nh < 2) for (int i = 0; i < NCRATE; i++) {
        Crate *c = &crates[i];
        if (c->taken || fabsf(c->x - p->x) > 2.6f || fabsf(c->z - p->z) > 2.6f || fabsf(c->y - p->y) > 3) continue;
        c->taken = 1; g.dirty = 1; g.ncrate++; g.score += 500; p->boost += 30; g.events |= E_PICK;
        burst(c->x, c->y, c->z, p->vx, p->vz, 12);
        char t[40]; snprintf(t, sizeof t, L(OF), g.ncrate, NCRATE); say(L(CRATE), t);
    }
    p->boost = clampf(p->boost, 0, 100);
}

/* ------------------------------------------------------------- one step */
static void step(const Input *in) {
    static int tick; tick++;
    Car *p = &cars[0];
    g.t += DT; g.tod += DT / DAYLEN; if (g.tod >= 1) g.tod -= 1;
    int go = g.count <= 0.6f;
    if (g.count > 0) {
        int a = (int)(g.count - 0.6f + 1), b;
        g.count -= DT; b = (int)(g.count - 0.6f + 1);
        if (g.count <= 0.6f && !go) {
            g.events |= E_GO; go = 1;
            for (int k = 0; k < g.nh; k++) {
                Car *c = &cars[k]; int good = g.mode == G_DRAG && c->rpm > 0.72f && c->rpm < 0.92f; use_view(k); say(good ? L(LAUNCH) : L(GO), "");
                if (good) { c->kick = 1.2f; c->boost += 20; } else if (g.mode == G_DRAG && c->rpm >= 0.92f) set_speed(c, 0);
            }
            use_view(0);
        }
        else if (a != b && g.count > 0.6f) g.events |= E_BEEP;
    }
    for (int k = 0; k < g.nh; k++) {
        Car *c = &cars[k]; const Input *q = k ? &pads[k] : in;
        int ai = g.autopilot || g.state == S_RESULT || c->finish, hill = g.mode == G_HILL || (g.mode == G_DRIFT && !g.nroute);
        if (c->loop) { if (!ai) { c->gas = q->gas; c->boostkey = q->boost; } continue; }
        if (hill) follow_path(c);
        if (g.mode == G_DRAG && !c->finish && g.state == S_PLAY) { drive_drag(c, q, go); use_view(k); gearbox(c, go); use_view(0); }
        else if (hill && ai) drive_hill(c);
        else if (ai && g.mode == G_HUNT && g.state == S_PLAY) { if (c->wreck <= 0) drive_ai(c, 0); c->gas = c->vf < 45; c->brake = 0; }
        else if (ai) { if (c->wreck <= 0) drive_ai(c, 1); }
        else { c->steer = q->steer * (float[]){ 1, 0.75f, 1.3f }[g.sens]; c->gas = q->gas; c->brake = q->brake; c->hand = q->hand; c->boostkey = q->boost; }
        if (!go) { if (g.mode != G_DRAG) c->gas = 0; c->brake = 0; c->boostkey = 0; c->hand = 0; if (g.mode == G_DRAG) { set_speed(c, 0); c->gas *= 0.001f; } }
        if (c->stuck > 4 && ai) recover(c);
    }
    police();
    int few = g.mode == G_STUNT || g.mode == G_DRAG ? 12 : g.nh > 2 ? 20 : NTRAFFIC;
    for (int i = g.nh; i < NCAR; i++) {
        Car *c = &cars[i];
        if (i >= FIRSTT) {
            float d = hdist(c->x, c->z);
            if (i >= FIRSTT + few) { if (c->kind && d > 150) c->kind = K_NONE; if (!c->kind) continue; }
            if (!c->kind || d > 360 || (c->stuck > 12 && d > 25)) { spawn_traffic(c, 120, 330); if (!c->kind) continue; }
        }
        if (!c->kind || c->wreck > 0) continue;
        if (c->kind == K_POLICE && STARS && !g.autopilot) { drive_police(c); continue; }
        if (c->loop) continue;
        if (c->kind == K_RIVAL && g.mode == G_DRAG && !c->finish) { drive_drag(c, NULL, go); gearbox(c, go); if (!go) { c->boostkey = 0; c->gas = 0; set_speed(c, 0); } continue; }
        if (c->kind == K_RIVAL && g.mode == G_HILL) { drive_hill(c); if (c->stuck > 3) place_on_path(c, c->path); if (!go) c->gas = c->brake = 0; continue; }
        if (c->kind == K_TRAFFIC && ((i + tick) & 1)) continue;                 /* they think 30 times a second */
        drive_ai(c, c->kind == K_RIVAL);
        if (c->kind == K_RIVAL) {
            c->boost = fminf(100, c->boost + 5 * DT);
            if (c->stuck > 3) { place_on_edge(c, 40); set_speed(c, 20); c->safe = 1; }
        }
        if (!go && c->kind == K_RIVAL) { c->gas = c->brake = 0; c->boostkey = 0; }
    }
    for (int i = 0; i < NCAR; i++) if (cars[i].kind) { if (cars[i].wreck > 0) wreck_step(&cars[i]); else drive_step(&cars[i]); }
    /* who is close to whom: positions packed together, the full structures do not fit into the cache */
    float px[NCAR], pz[NCAR];
    for (int i = 0; i < NCAR; i++) { px[i] = cars[i].kind ? cars[i].x : 1e6f + i * 100; pz[i] = cars[i].z; }
    for (int i = 0; i < NCAR; i++) for (int j = i + 1; j < NCAR; j++) if (fabsf(px[i] - px[j]) < 12 && fabsf(pz[i] - pz[j]) < 12) car_pair(&cars[i], &cars[j]);
    for (p = cars; p < cars + g.nh; p++) if (p->boosting && (rnd() & 3) == 0) for (int k = -1; k <= 1; k += 2) {     /* the flames are drawn in render.c, these are sparks */
        float s = sinf(p->yaw), c = cosf(p->yaw);
        part(P_SPARK, p->x - s * 2.4f + c * 0.45f * k, p->y + 0.42f, p->z - c * 2.2f - s * 0.45f * k,
             p->vx - s * 9 + (frnd() - 0.5f) * 4, 1 + frnd() * 2, p->vz - c * 9 + (frnd() - 0.5f) * 4, 0.3f, 0.07f, 0xff80d0ff);
    }
    p = &cars[0];
    parts_step();
    props_step();
    people();
    weird_step();
    if (rnd() % 8 == 0) {                       /* smoke over the industry */
        const float *q = chimneys[rnd() & 7];
        if (q[1] > 0 && hypotf(q[0] - p->x, q[2] - p->z) < 330) part(P_SMOKE, q[0], q[1], q[2], 2.5f, 3, 1, 3.2f, 1.6f, 0xffd8d0dc);
    }
    float pl[3]; plane_pos(pl);
    for (p = cars; p < cars + g.nh; p++) if (p->wreck <= 0 && fabsf(p->y - pl[1]) < 3.5f && ((fabsf(p->x - pl[0]) < 15 && fabsf(p->z - pl[2]) < 3) || (fabsf(p->x - pl[0]) < 3 && fabsf(p->z - pl[2]) < 14))) {
        p->vx -= 40; wreck(p, 45);
        if (p->wreck > 0 && g.state == S_PLAY) { use_view(p - cars); say(L(PLANE), L(PLANESUB)); g.msgt = g.subt = 2.6f; use_view(0); }
    }
    if (g.state != S_PLAY) return;
    if (g.mode == G_FREE) { sights(); visit(); }
    for (int k = 0; k < g.nh; k++) { use_view(k); if (!cars[k].finish) bonuses(); }
    use_view(0);
    if (go) rules();
}

/* -------------------------------------------------------------- camera */
static int blocked(float x, float y, float z) {
    int i = (int)floorf(x / CELL), j = (int)floorf(z / CELL);
    if (i < 0 || j < 0 || i >= GRID || j >= GRID) return 0;
    const Cell *c = &city[i][j];
    for (int b = 0; b < c->nbox; b++) {
        const Box *q = &c->box[b];
        if (x > q->x0 - 0.7f && x < q->x1 + 0.7f && z > q->z0 - 0.7f && z < q->z1 + 0.7f && y < q->y1 + 0.5f && (!q->air || y > q->y0 - 0.5f)) return 1;
    }
    return 0;
}
static void camera(float dt) {                  /* of the player g.who */
    const Car *p = ME;
    float fov = 1.12f, dist = 6.4f, up = 2.25f, yaw, bank = 0; int watch = g.focust > 0 && p->wreck <= 0 && !p->loop && g.state == S_PLAY && g.nh < 2;
    if (g.state == S_PAINT) { g.orbit += dt * 0.5f; yaw = 0.75f * sinf(g.orbit); dist = 5.8f; up = 1.7f; g.camyaw = PI; }
    else if (p->wreck > 0) { g.orbit += dt * 0.5f; dist = 9; up = 3.4f; yaw = g.camyaw + g.orbit; }
    else {
        float speed = hypotf(p->vx, p->vz), dir = speed > 6 && p->vf > 0 ? atan2f(p->vx, p->vz) : p->yaw;
        float aim = p->yaw + wrap(dir - p->yaw) * 0.6f;
        g.camyaw = wrap(g.camyaw + wrap(aim - g.camyaw) * (1 - expf(-7 * dt)));
        fov += clampf(p->vf / 94, 0, 1) * 0.22f + (p->boosting ? 0.16f : 0);
        dist -= clampf(p->vf / 94, 0, 1) * 0.8f;
        yaw = g.camyaw + (g.lookback ? PI : 0);
        if (g.state == S_TITLE || g.state == S_LOBBY) { yaw = g.camyaw + 0.75f * sinf(g.t * 0.17f); dist = 7.5f; }
        if (g.count > 1.1f && g.mode != G_FREE) {       /* once around the car before the start */
            float k = clampf((g.count - 1.1f) / 2.3f, 0, 1); k = k * k * (3 - 2 * k); yaw += 2.6f * k; up -= 1.2f * k; dist -= 0.9f * k;
        }
    }
    if (g.nh == 2) { fov += 0.12f; dist *= 1.4f; up *= 0.86f; }     /* the windows are wide and low */
    if (p->loop) fov = 1.5f;
    g.fov += (fov - g.fov) * (1 - expf(-5 * dt));
    if (p->loop && g.state != S_TITLE) {        /* from outside, or everybody gets sick */
        const Stunt *q = &stunts[p->loop - 1]; float r = -11, l = -13;
        float x = q->x + q->dx * l + q->dz * r, z = q->z + q->dz * l - q->dx * r;
        g.cam[0] = x; g.cam[2] = z; g.cam[1] = groundy(x, z, q->y + 4) + 2.2f;
        g.look[0] = q->x + (p->x - q->x) * 0.5f; g.look[1] = q->y + 5 + (p->y - q->y) * 0.45f; g.look[2] = q->z + (p->z - q->z) * 0.5f;
        g.camyaw = p->yaw; return;
    }
    if (watch) {                                /* the other one flies: look */
        const Car *o = &cars[g.focus];
        if (o->wreck > 0 && hypotf(o->x - p->x, o->z - p->z) < 45) { yaw = g.camyaw + wrap(atan2f(o->x - p->x, o->z - p->z) - g.camyaw) * 0.75f; dist = 7.5f; up = 2.6f; bank = 0.6f; }
    }
    float s = sinf(yaw), c = cosf(yaw), tx = p->x, ty = p->y + 1.15f, tz = p->z, d = 1.5f;
    for (; d < dist; d += 0.5f) if (blocked(tx - s * (d + 0.5f), ty + 1, tz - c * (d + 0.5f))) break;
    if (d > dist) d = dist;
    float cx = tx - s * d, cz = tz - c * d, cy = p->y + up, h = groundy(cx, cz, p->y + 1.2f) + (g.count > 1.1f ? 0.7f : 1.1f);
    if (cy < h) cy = h;
    if (fabsf(cx - TUNX) < HROAD && cz > TUN0 - 1 && cz < TUN1 + 1 && p->y < MFLOOR + 4) cy = fminf(cy, MFLOOR + TUNH - 0.8f);
    g.shake = fmaxf(0, g.shake - dt * 1.6f);
    float q = g.shake * 0.35f + (p->boosting ? 0.018f : 0);
    g.cam[0] = cx + (frnd() - 0.5f) * q; g.cam[1] = cy + (frnd() - 0.5f) * q; g.cam[2] = cz + (frnd() - 0.5f) * q;
    g.look[0] = tx + s * 5; g.look[1] = ty + (g.state == S_PAINT ? -2.6f : 0.25f + bank); g.look[2] = tz + c * 5;
}

/* ---------------------------------------------------------- the frame */
const char *const songs[NSONG] = { "Dullsville Drift", "Forty Cups of Coffee", "Beige Alert", "Lunch Break Extended", "Overtime", "Uphill Paperwork", "Ordnungsamt", "Mamie Airlines", "Grey Paint Dries", "Back by Monday", "Sideways Promotion", "Quarter Mile Report", "Loophole", "Any Other Business" };
const char *const stations[NSONG] = { "DULL FM 88.1", "RADIO DECAF 90.4", "BEIGE ONE 92.2", "CANTEEN FM 94.7", "9 TO 5 FM 95.9", "MILD MOUNTAIN 97.3", "RADIO AMT 99.9", "GRANNY GOLD 101.4", "LIFT FM 104.0", "WEEKEND 107.7", "SLIDE FM 93.3", "REDLINE 89.7", "LOOP FM 98.6", "NIGHT DESK 106.6" };
int song_wanted(void) {
    static const uint8_t fits[NMODE] = { MU_FREE, MU_SPRINT, MU_HUNT, MU_TIME, MU_HILL, MU_DRIFT, MU_DRAG, MU_STUNT };
    static int coast; const Car *p = &cars[0];
    if (g.state == S_INTRO) return intro.scene < IN_WRECK ? MU_SHOP : MU_TITLE;
    if (g.state == S_TITLE || g.state == S_LOBBY) return MU_TITLE;
    if ((g.state == S_MAP && g.from != S_PLAY) || (g.state == S_KEYS && g.keysfrom == S_TITLE)) return MU_TITLE;
    if (g.radio) return g.radio > NSONG ? -1 : g.radio - 1;
    if (g.state == S_RESULT) return MU_RESULT;
    if (g.state == S_PAINT) return MU_SHOP;
    if (g.mode != G_FREE) return fits[g.mode];
    if (weird.kind) return MU_WEIRD;
    if (STARS) return MU_CHASE;
    /* the beach and the airport; a little further out before it changes back */
    float m = coast ? 40 : 0;
    coast = (p->z < -HROAD + m && p->x < BEACHX) || (p->x > 7 * CELL - m && p->z > 8 * CELL + HROAD - m);
    return coast ? MU_COAST : MU_FREE;
}

static void solo(void) {                        /* one player again, with the car that was borrowed */
    use_view(0); g.nh = 1; g.over = 0;
    for (int i = 1; i <= NRIVAL; i++) cars[i].kind = K_NONE;
}
void game_title(void) {
    Car *p = &cars[0];
    if (g.nh > 1) { p->model = g.car[0]; p->color = paints[g.paint]; p->stripe = stripes[g.stripe]; p->neon = neons[g.neon]; }
    solo(); nstunt = 0; g.ev = -1; p->finish = 0; weird.kind = W_NONE;
    for (int i = 0; i < NPED; i++) if (peds[i].state >= PD_BEAM) peds[i].state = PD_OFF;
    g.state = S_TITLE; g.mode = G_FREE; g.menu = 0; g.autopilot = 1; g.count = 0; g.slow = 1; g.nroute = g.ncp = 0;
    if (p->wreck > 0) p->wreck = 0;
    reset_car(p, 20);
    make_route(38, p->bx, p->bz, HEADING); p->path = 0;
}

void game_init(void) {
    city_init();
    memcpy(propsave, props, sizeof props); nmoving = 0;
    memset(peds, 0, sizeof peds); memset(cars, 0, sizeof cars); memset(parts, 0, sizeof parts); memset(&g, 0, sizeof g);
    Car *p = &cars[0];
    p->kind = K_PLAYER; p->model = M_COUPE; p->color = paints[0]; p->boost = 40; g.nh = 1; g.neon = 1; p->neon = neons[1]; g.tod = 0.40f; g.ev = -1; memset(views, 0, sizeof views); nstunt = 0;
    p->x = 5 * CELL + 5; p->z = 3 * CELL + 40;
    g.fov = 1.1f;
    game_title();
    g.camyaw = p->yaw;
    for (int i = FIRSTT; i < NCAR; i++) spawn_traffic(&cars[i], 40, 400);
    for (int i = 0; i < NPED; i++) if (i < NFOLK) ped_spawn(&peds[i], 25); else peds[i].state = PD_OFF;
}

/* --------------------------------------------------------- saved game */
#define MAGIC 0x32444c44
#define MAGIC1 0x31444c44                       /* before the map of races */
typedef struct { uint32_t magic, sum; int32_t lang, model, paint, stripe, score; float best[5]; uint8_t crate[NCRATE]; } Save1;
static uint32_t checksum(const void *s, int n) {
    const uint8_t *b = (const uint8_t *)s + 8, *e = (const uint8_t *)s + n; uint32_t h = 0x811c9dc5;
    while (b < e) h = (h ^ *b++) * 0x01000193;
    return h;
}
void game_save(Save *s) {
    memset(s, 0, sizeof *s);
    s->magic = MAGIC; s->lang = g.lang | g.radio << 8 | (g.seen != 0) << 16 | (g.radio != 0) << 17 | g.sens << 18 | g.pedals << 20; s->model = g.nh > 1 ? g.car[0] : cars[0].model; s->paint = g.paint; s->stripe = g.stripe; s->neon = g.neon; s->score = g.score;
    memcpy(s->best, g.best, sizeof s->best); memcpy(s->medal, g.medal, sizeof s->medal);
    for (int i = 0; i < NCRATE; i++) s->crate[i] = crates[i].taken;
    s->sum = checksum(s, sizeof *s);
}
int game_load(const Save *in) {
    Save n; const Save *s = in;
    if (in->magic == MAGIC1) {
        Save1 o; memcpy(&o, in, sizeof o); if (o.sum != checksum(&o, sizeof o)) return 0;
        memset(&n, 0, sizeof n); n.lang = o.lang; n.model = o.model; n.paint = o.paint; n.stripe = o.stripe; n.score = o.score; n.neon = 1; memcpy(n.crate, o.crate, sizeof n.crate); s = &n;
    } else if (s->magic != MAGIC || s->sum != checksum(s, sizeof *s)) return 0;
    int lang = s->lang & 255, radio = s->lang >> 8 & 255;       /* games saved before the radio have zeros there */
    if (radio == 11 && !(s->lang >> 17 & 1)) radio = NSONG + 1;    /* there were ten stations, then: off */
    int sens = s->lang >> 18 & 3; if (s->lang < 0 || sens > 2 || lang >= NLANG || radio > NSONG + 1 || s->model < 0 || s->model > 3 || s->paint < 0 || s->paint >= NPAINT || s->stripe < 0 || s->stripe >= NSTRIPE || s->neon < 0 || s->neon >= NNEON) return 0;
    g.lang = lang; g.radio = radio; g.seen = s->lang >> 16 & 1; g.sens = sens; g.pedals = s->lang >> 20 & 1; g.paint = s->paint; g.stripe = s->stripe; g.neon = s->neon; g.score = s->score; memcpy(g.best, s->best, sizeof g.best);
    for (int i = 0; i < MAXEVENT; i++) g.medal[i] = s->medal[i] < 4 ? s->medal[i] : 0;
    cars[0].model = s->model; cars[0].color = paints[g.paint]; cars[0].stripe = stripes[g.stripe]; cars[0].neon = neons[g.neon];
    for (int i = g.ncrate = 0; i < NCRATE; i++) g.ncrate += crates[i].taken = s->crate[i] != 0;
    g.dirty = 0;
    return 1;
}

/* ------------------------------------------------------------- the menus */
static struct { int nroute, ncp; __typeof__(g.rx) rx; __typeof__(g.rz) rz; __typeof__(g.cpx) cpx; __typeof__(g.cpz) cpz; } kept;    /* the race that waits */
static void map_open(int from) {                /* g.menu: the race under the cursor */
    static int last;
    if (from == S_PAUSE) {
        kept.nroute = g.nroute; kept.ncp = g.ncp;
        memcpy(kept.rx, g.rx, sizeof g.rx); memcpy(kept.rz, g.rz, sizeof g.rz); memcpy(kept.cpx, g.cpx, sizeof g.cpx); memcpy(kept.cpz, g.cpz, sizeof g.cpz);
    }
    if (from == S_PLAY && g.nh < 2) {           /* the nearest one first */
        float best = 1e9f;
        for (int e = 0; e < NEVENT; e++) { float d = hypotf(events[e].i * CELL - cars[0].x, events[e].j * CELL - cars[0].z); if (d < best) { best = d; last = e; } }
    } else if (g.ev >= 0) last = g.ev;
    g.state = S_MAP; g.from = from; g.menu = last; g.events |= E_MENU; event_route(last);
}
static void map_step(const Input *in) {
    int dx = in->right - in->left, dz = in->up - in->down;
    if (dx || dz) {
        const Event *a = &events[g.menu]; int to = -1; float best = 1e9f;
        for (int e = 0; e < NEVENT; e++) {
            float x = events[e].i - a->i, z = events[e].j - a->j, f = dx ? x * dx : z * dz, r = dx ? fabsf(z) : fabsf(x);
            if (e != g.menu && f > 0.5f && f + 2.2f * r < best) { best = f + 2.2f * r; to = e; }
        }
        if (to < 0) for (int e = 0; e < NEVENT; e++) {   /* over the edge: in again on the other side */
            float x = events[e].i - a->i, z = events[e].j - a->j, f = dx ? x * dx : z * dz, r = dx ? fabsf(z) : fabsf(x);
            if (e != g.menu && f + 2.2f * r < best) { best = f + 2.2f * r; to = e; }
        }
        if (to >= 0) { g.menu = to; event_route(to); g.events |= E_MENU; }
    }
    if (in->a || in->start) { int e = g.menu; g.autopilot = 0; g.menu = 0; g.events |= E_GO; event_start(e); }
    else if (in->b) {
        g.events |= E_MENU;
        if (g.from == S_PAUSE) {                /* back to the race */
            g.nroute = kept.nroute; g.ncp = kept.ncp; g.state = S_PAUSE; g.menu = 1;
            memcpy(g.rx, kept.rx, sizeof g.rx); memcpy(g.rz, kept.rz, sizeof g.rz); memcpy(g.cpx, kept.cpx, sizeof g.cpx); memcpy(g.cpz, kept.cpz, sizeof g.cpz); return;
        }
        g.nroute = g.ncp = 0;
        if (g.nh > 1) { g.state = S_LOBBY; g.menu = 0; return; }
        if (g.from == S_PLAY) { g.state = S_PLAY; g.menu = 0; } else if (g.from == S_TITLE) game_title(); else { g.menu = 0; game_start(G_FREE); }
    } else if (in->x && g.nh < 2) {             /* somebody orders trouble */
        int busy = weird.kind; g.menu = 0; g.nroute = g.ncp = 0; if (g.from != S_PLAY) { g.autopilot = 0; g.tod = 0.40f; game_start(G_FREE); }
        g.state = S_PLAY; if (!busy) weird_start(weird.last % (NWEIRD - 1) + 1);
    } else if (in->y && g.nh < 2) {             /* drive there */
        int e = g.menu; g.events |= E_PICK; g.menu = 0; g.nroute = g.ncp = 0;
        if (g.from != S_PLAY) { g.autopilot = 0; game_start(G_FREE); }
        g.state = S_PLAY; g.guide = e + 1; say(events[e].name, L(FOLLOW));
    }
}
static const uint8_t coats[NPLAYER] = { 0, 4, 5, 3 }, glow[NPLAYER] = { 5, 1, 3, 2 };      /* colours the players start with */
static void lobby_step(const Input *in) {
    for (int k = 0; k < NPLAYER; k++) {
        const Input *q = k ? &pads[k] : in; int d = q->right - q->left, c = q->up - q->down;
        if (k && !g.join[k]) { if (q->a || q->start) { g.join[k] = 1; g.events |= E_PICK; } continue; }
        if (d) { g.pad[k] = (g.pad[k] + d + 4) & 3; g.events |= E_MENU; }
        if (c) { g.coat[k] = (g.coat[k] + c + NPAINT) % NPAINT; g.events |= E_MENU; }
        if (k && q->b) { g.join[k] = 0; g.events |= E_MENU; }
    }
    if (in->b) { g.events |= E_MENU; game_title(); return; }
    if (!in->start && !in->a) return;
    int n = 0; for (int k = 0; k < NPLAYER; k++) if (!k || g.join[k]) g.sock[n++] = k;
    if (n < 2) { say(L(NEEDTWO), ""); return; }
    if (g.nh < 2) g.car[0] = cars[0].model;
    for (int k = 0; k < n; k++) { Car *c = &cars[k]; int q = g.sock[k]; c->model = g.pad[q]; c->color = paints[g.coat[q]]; c->stripe = stripes[1]; c->neon = neons[glow[q]]; c->boost = 60; }
    g.nh = n; g.autopilot = 0; map_open(S_LOBBY);
}
static void lobby_open(void) {
    g.state = S_LOBBY; g.menu = 0; g.join[0] = 1;
    if (!g.car[1]) { g.car[1] = 1; for (int k = 0; k < NPLAYER; k++) { g.pad[k] = k; g.coat[k] = coats[k]; } }
}

/* what the buttons do, and how */
static void keys_open(int from) { g.state = S_KEYS; g.keysfrom = from; g.menu = 0; }
static void keys_step(const Input *in) {
    int d = in->right - in->left; if (in->a && g.menu < 2) d = 1;
    if (in->up || in->down) { g.menu = (g.menu + (in->up ? 2 : 1)) % 3; g.events |= E_MENU; }
    else if (in->b || in->start || (in->a && g.menu == 2)) { g.events |= E_MENU; g.state = g.keysfrom; g.menu = g.keysfrom == S_TITLE ? 5 : 2; }
    else if (d && g.menu < 2) { if (g.menu) g.sens = (g.sens + d + 3) % 3; else g.pedals ^= 1; g.events |= E_MENU; g.dirty = 1; }
}
static Input anybody(const Input *in) {         /* everybody who plays may use the menus */
    Input m = *in;
    for (int k = 1; k < g.nh; k++) { const Input *q = &pads[k]; m.a |= q->a; m.b |= q->b; m.x |= q->x; m.y |= q->y; m.start |= q->start; m.up |= q->up; m.down |= q->down; m.left |= q->left; m.right |= q->right; }
    return m;
}

void game_frame(const Input *in, float dt) {
    static float acc, since; static int was = -1;
    since = g.state == was ? since + dt : 0; was = g.state;
    if (g.nh > 1 && g.state != S_LOBBY) for (int k = 1; k < g.nh; k++) if (g.sock[k] > k) pads[k] = pads[g.sock[k]];
    Input all = anybody(in); const Input *me = in;
    if (g.state == S_PAUSE || g.state == S_MAP || g.state == S_RESULT || g.state == S_KEYS) in = &all;
    g.events = g.placed = 0; g.nnoise = 0; use_view(0);
    g.lookback = in->back;
    g.t += 0;
    for (int k = 0; k < g.nh; k++) { View *v = k ? &views[k] : &g.view; v->msgt = fmaxf(0, v->msgt - dt); v->subt = fmaxf(0, v->subt - dt); v->focust = fmaxf(0, v->focust - dt); if (k) v->lookback = pads[k].back; }
    if (g.radiot > 0) g.radiot -= dt;
    if (g.state == S_INTRO) { intro_frame(in, dt); return; }
    if (in->radio && g.state == S_PLAY && g.mode != G_DRAG) { g.radio = (g.radio + in->radio + NSONG + 2) % (NSONG + 2); g.radiot = 3; g.events |= E_TUNE; g.dirty = 1; }
    static int heard = -2; int song = song_wanted();
    if (song != heard) { heard = song; if (g.state == S_PLAY) g.radiot = 3; }
    switch (g.state) {
    case S_TITLE:
        if (in->up || in->down) { g.menu = (g.menu + (in->up ? 6 : 1)) % 7; g.events |= E_MENU; }
        if (!in->a && !in->start) break;
        g.events |= E_MENU;
        switch (g.menu) {
        case 0:
            g.autopilot = 0; g.events |= E_GO; g.tod = 0.30f;               /* the lights go on soon */
            if (cars[0].wreck > 0) { cars[0].wreck = 0; reset_car(&cars[0], 10); }
            game_start(G_FREE); break;
        case 1: map_open(S_TITLE); return;
        case 2: lobby_open(); break;
        case 3: intro_start(IN_PICK, 1); return;                            /* another car */
        case 4: intro_start(IN_HALL, 0); return;
        case 5: keys_open(S_TITLE); return;
        case 6: g.lang = (g.lang + 1) % NLANG; g.dirty = 1; break;
        }
        break;
    case S_LOBBY:
        lobby_step(in);
        if (g.state == S_MAP) return;
        break;
    case S_MAP: map_step(in); return;
    case S_KEYS: keys_step(in); return;
    case S_PLAY: {
        int stop = in->start; for (int k = 1; k < g.nh; k++) stop |= pads[k].start;
        if (stop) { g.state = S_PAUSE; g.menu = 0; g.events |= E_MENU; }
        else if (in->y && g.mode == G_FREE && cars[0].wreck <= 0) { if (g.near_event) event_start(g.near_event - 1); else { map_open(S_PLAY); return; } }
        break; }
    case S_PAUSE:
        if (in->up || in->down) { g.menu = (g.menu + (in->up ? 3 : 1)) % 4; g.events |= E_MENU; }
        if (in->start || in->b) { g.state = S_PLAY; g.menu = 0; }
        else if (in->a) { if (g.menu == 3) game_title(); else if (g.menu == 2) keys_open(S_PAUSE); else if (g.menu == 1) { map_open(g.mode == G_FREE ? S_PLAY : S_PAUSE); return; } else g.state = S_PLAY; }
        if (g.state == S_PAUSE || g.state == S_KEYS) return;
        break;
    case S_PAINT: {
        Car *p = &cars[0];
        if (in->up || in->down) { g.menu = (g.menu + (in->up ? 2 : 1)) % 3; g.events |= E_MENU; }
        int d = in->right - in->left;
        if (d) { int *v = (int *[]){ &g.paint, &g.stripe, &g.neon }[g.menu], n = (int[]){ NPAINT, NSTRIPE, NNEON }[g.menu]; *v = (*v + d + n) % n; p->neon = neons[g.neon]; p->color = paints[g.paint]; p->stripe = stripes[g.stripe]; g.events |= E_MENU; }
        if (in->a || in->b || in->start) {
            g.state = S_PLAY; g.menu = 0; g.dirty = 1; g.events |= E_PICK;
            say(L(PAINTED), STARS ? L(PAINTEDHOT) : L(PAINTEDSUB)); g.heat = g.calm = g.bust = 0; p->boost = 100; p->safe = 1;
            for (int i = 0; i < NPOLICE; i++) cars[FIRSTP + i].kind = K_NONE;
        }
        camera(dt);
        return; }
    case S_RESULT:
        if (in->up || in->down) { g.menu = (g.menu + (in->up ? 2 : 1)) % 3; g.events |= E_MENU; }
        if (since > 0.6f && (in->a || in->start || in->b)) {         /* the thumbs are still racing at first */
            if (in->b) g.menu = 2;
            if (g.menu == 1) { map_open(S_RESULT); return; }
            if (g.menu == 2) { if (g.nh > 1) game_title(); else game_start(G_FREE); }
            else if (g.ev >= 0) event_start(g.ev); else game_start(g.mode);
        }
        break;
    }
    if (dt > 0.1f) dt = 0.1f;
    /* slow motion fades out */
    if (cars[0].wreck <= 0 && g.slow < 1) g.slow = fminf(1, g.slow + dt * 0.9f);
    if (cars[0].wreck > 0 && g.slow < 1) g.slow = fminf(1, g.slow + dt * 0.25f);
    acc += dt * g.slow;
    while (acc >= DT * 0.999f) { step(me); acc -= DT; }
    if (acc < 0) acc = 0;
    for (int k = 0; k < g.nh; k++) { use_view(k); camera(dt); }
    use_view(0);
}
