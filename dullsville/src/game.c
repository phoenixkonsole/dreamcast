/* The game itself: driving, traffic, rivals, crashes, events, camera. */
#include "game.h"
#include <stdio.h>
#include <string.h>

Game g;
Car cars[NCAR];
Part parts[NPART];
const int event_at[6][3] = { { 5, 5, G_SPRINT }, { 2, 3, G_HUNT }, { 8, 6, G_TIME }, { 3, 8, G_SPRINT }, { 7, 2, G_HUNT }, { 5, 1, G_TIME } };

const char *const texts[NTEXT][NLANG] = {
#define X(id, e, d, f) { e, d, f },
    TEXTS(X)
#undef X
};

static const float mass[NMODEL] = { 1.0f, 1.25f, 1.0f, 0.85f, 1.7f, 4.0f };
static const uint32_t paint[8] = { 0xffd8dce0, 0xff28303c, 0xff8c2420, 0xff2c4c80, 0xffc8a040, 0xff3c6448, 0xff909498, 0xffe8e0d0 };
static const uint32_t rivalpaint[NRIVAL] = { 0xffe03028, 0xff30b8a8, 0xffe8c020, 0xff8848d0, 0xfff0f0f0 };
static const int DX[4] = { 0, 1, 0, -1 }, DZ[4] = { 1, 0, -1, 0 };

static uint32_t seed = 12345;
uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
float frnd(void) { return (rnd() >> 8) * (1.0f / 16777216.0f); }

static void say(const char *m, const char *s) {
    snprintf(g.msg, sizeof g.msg, "%s", m); g.msgt = 2.2f;
    snprintf(g.sub, sizeof g.sub, "%s", s); g.subt = 2.2f;
}

/* ------------------------------------------------------------- effects */
static void part(int kind, float x, float y, float z, float vx, float vy, float vz, float life, float size, uint32_t col) {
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
static void make_route(int n, int i, int j);
static void next_on_route(Car *c) {
    if (g.mode == G_FREE && c->path + 1 >= g.nroute) { make_route(38, c->bx, c->bz); c->path = 0; }   /* the title drives on for ever */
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
    c->spin[0] = c->spin[1] = c->spin[2] = 0;
}
static void set_speed(Car *c, float v) { c->vf = v; c->vl = 0; c->vx = sinf(c->yaw) * v; c->vz = cosf(c->yaw) * v; }

/* back onto the nearest street, looking roughly the way the car looked */
static void reset_car(Car *c, float speed) {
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
    c->lane = 5;
    place_on_edge(c, clampf(s, 20, 130));
    set_speed(c, speed);
    c->safe = 2.0f;
    /* nobody may stand where the car comes back */
    for (Car *o = cars + 1 + NRIVAL; o < cars + NCAR; o++)
        if (o != c && o->kind == K_TRAFFIC && hypotf(o->x - c->x, o->z - c->z) < 30) o->stuck = 99;
}

static void recover(Car *c) {
    if (g.autopilot && g.nroute) { place_on_edge(c, 40); set_speed(c, 25); c->safe = 2; }
    else reset_car(c, 18);
}

static void spawn_traffic(Car *c, float near, float far) {
    const Car *p = &cars[0];
    for (int tries = 0; tries < 30; tries++) {
        int d = rnd() & 3, i = rnd() % (GRID + 1), j = rnd() % (GRID + 1);
        if (!street(i, j, i + DX[d], j + DZ[d])) continue;
        Car n = { .kind = K_TRAFFIC };
        n.ax = i; n.az = j; n.bx = i + DX[d]; n.bz = j + DZ[d];
        n.lane = (rnd() & 1) ? 3.6f : 9.5f;
        n.model = (uint8_t[]){ M_HATCH, M_HATCH, M_COUPE, M_VAN, M_MUSCLE, M_TRUCK }[rnd() % 6];
        n.color = paint[rnd() & 7];
        n.cruise = 11 + frnd() * 5;
        place_on_edge(&n, 25 + frnd() * 105);
        float r = hypotf(n.x - p->x, n.z - p->z);
        if (r < near || r > far) continue;
        int ok = 1;
        for (Car *o = cars; o < cars + NCAR; o++) if (o != c && o->kind && hypotf(o->x - n.x, o->z - n.z) < 14) ok = 0;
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
    float want = fast ? 78 : c->cruise;
    /* look ahead: rivals drive around others, traffic waits */
    for (Car *o = cars; o < cars + NCAR; o++) {
        if (o == c || !o->kind) continue;
        float ox = o->x - c->x, oz = o->z - c->z, f = ox * dx + oz * dz, side = ox * dz - oz * dx;
        if (f < 1 || f > (fast ? 15 + v * 0.8f : 9 + v * 0.7f)) continue;
        if (fast) {
            if (o->kind == K_TRAFFIC && fabsf(side + off - lane) < 3.2f) lane = side + off + (side + off > 0 ? -4.6f : 4.6f);
        } else if (fabsf(side) < 2.4f) want = fminf(want, fmaxf(0, (f - 7) * 0.8f));
    }
    lane = clampf(lane, -11, 11);
    if (fast) {
        /* brake for the turn so that the car makes it with about 27 m/s */
        if (turn) want = fminf(want, sqrtf(27 * 27 + 2 * 20 * fmaxf(0, CELL - 30 - s)));
        if (fabsf(c->yaw - 0) >= 0) {
            float e = fabsf(wrap(atan2f(dx, dz) - c->yaw));
            if (e > 0.35f) want = fminf(want, 29);
        }
        float gap = hypotf(c->x - cars[0].x, c->z - cars[0].z);
        if (c->kind == K_RIVAL && g.mode == G_SPRINT)
            want *= c->cp < cars[0].cp ? 1.08f : c->cp > cars[0].cp ? clampf(1 - gap * 0.0006f, 0.72f, 1) : 0.97f;
        if (g.mode == G_HUNT && c->kind == K_RIVAL) want = fminf(want, gap > 140 ? 26 : 50);
    } else {
        if (s > CELL - 34 && s < CELL - 17 && !green(dx != 0)) want = fminf(want, fmaxf(0, (CELL - 19 - s) * 0.7f));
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

/* ------------------------------------------------------------- crashes */
static void wreck(Car *c, float power) {
    if (c->wreck > 0 || c->safe > 0) return;
    c->wreck = c->kind == K_PLAYER ? 2.0f : c->kind == K_RIVAL ? 3.0f : 5.0f;
    c->damage = clampf(0.45f + power * 0.012f, 0.45f, 1);
    c->vy += 2.5f + clampf(power * 0.11f, 0, 5);
    c->ground = 0; c->boosting = 0;
    c->spin[0] = (frnd() - 0.4f) * power * 0.22f; c->spin[1] = (frnd() - 0.5f) * power * 0.18f; c->spin[2] = (frnd() - 0.5f) * power * 0.26f;
    burst(c->x, c->y + 0.5f, c->z, c->vx, c->vz, 26);
    float d = hypotf(c->x - cars[0].x, c->z - cars[0].z);
    if (c->kind == K_PLAYER) {
        g.events |= E_CRASH; g.slow = 0.3f; g.shake = 1; g.orbit = 0;
        c->boost *= 0.6f;
        if (g.state == S_PLAY) { say(LN(JOKE0, rnd() % 10), L(WRECKED)); g.subt = g.msgt = 2.6f; }
    } else if (d < 120) g.events |= E_WRECK;
    if (c->kind == K_RIVAL && c->rammed > 0 && g.state == S_PLAY) {
        g.hunted++; g.score += 1000;
        cars[0].boost = fminf(100, cars[0].boost + 35);
        char t[40];
        if (g.mode == G_HUNT) snprintf(t, sizeof t, L(OF), g.hunted, g.goal); else snprintf(t, sizeof t, "+1000");
        say(L(TAKEN), t);
        if (cars[0].wreck <= 0) g.slow = 0.45f;
    }
}

/* hits a fixed surface with normal n */
static void hit_wall(Car *c, float nx, float nz, float depth) {
    c->x += nx * depth; c->z += nz * depth;
    float vn = c->vx * nx + c->vz * nz;
    if (vn >= 0) return;
    float limit = c->kind == K_PLAYER ? 19 : c->rammed > 0 ? 6 : c->kind == K_RIVAL ? 30 : 12;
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
    if (c->kind == K_PLAYER && -vn > 5) { g.events |= E_HIT; g.shake = fmaxf(g.shake, -vn * 0.03f); }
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
            if (c->kind == K_PLAYER) { g.events |= E_HIT; g.score += 20; }
        }
    }
}

static void car_pair(Car *a, Car *b) {
    float dx = b->x - a->x, dz = b->z - a->z;
    if (dx * dx + dz * dz > 30 || fabsf(a->y - b->y) > 1.8f) return;
    float sa = sinf(a->yaw), ca = cosf(a->yaw), sb = sinf(b->yaw), cb = cosf(b->yaw);
    float la = a->model == M_TRUCK ? 2.6f : 1.2f, lb = b->model == M_TRUCK ? 2.6f : 1.2f, best = 0, nx = 0, nz = 0;
    for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) {
        float ex = dx + sb * lb * j - sa * la * i, ez = dz + cb * lb * j - ca * la * i, d = hypotf(ex, ez), p = 2.05f - d;
        if (p > best && d > 0.01f) { best = p; nx = ex / d; nz = ez / d; }
    }
    if (best <= 0) return;
    float ma = mass[a->model], mb = mass[b->model], wa = mb / (ma + mb), wb = 1 - wa;
    a->x -= nx * best * wa; a->z -= nz * best * wa; b->x += nx * best * wb; b->z += nz * best * wb;
    float vn = (b->vx - a->vx) * nx + (b->vz - a->vz) * nz;
    if (vn >= 0) return;
    float J = -vn * 1.35f, closing = -vn;
    a->vx -= nx * J * wa; a->vz -= nz * J * wa; b->vx += nx * J * wb; b->vz += nz * J * wb;
    if (closing > 3) burst((a->x + b->x) / 2, a->y + 0.4f, (a->z + b->z) / 2, a->vx, a->vz, closing > 9 ? 8 : 3);
    if (a->kind == K_PLAYER) {
        if (closing > 2.5f) { g.events |= E_HIT; g.shake = fmaxf(g.shake, clampf(closing * 0.03f, 0, 0.7f)); }
        if (b->kind == K_RIVAL && b->wreck <= 0) {
            if (closing > 2.5f) { b->rammed = 1.6f; b->yawrate += (nx * cb - nz * sb) * closing * 0.12f; a->boost = fminf(100, a->boost + 4); }
            /* a good hit is enough on its own */
            if (closing > (a->boosting ? 9 : 13)) wreck(b, closing);
        } else if (b->kind == K_TRAFFIC && b->wreck <= 0) {
            float same = sa * sb + ca * cb;
            if (closing > 27 && b->model == M_TRUCK) wreck(a, closing);
            else if (closing > (same > 0.3f ? 40 : 30)) wreck(a, closing);
            else if (closing > 6) { g.score += 100; a->boost = fminf(100, a->boost + 6); }
            if (closing > 6) wreck(b, closing);
        }
        return;
    }
    int ra = a->kind == K_RIVAL, rb = b->kind == K_RIVAL;
    if (ra && rb) return;
    if (closing > 7) { if (!rb) wreck(b, closing); if (!ra) wreck(a, closing); }
    if ((ra ^ rb) && closing > 34) wreck(ra ? a : b, closing);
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
    if (c->kind == K_PLAYER) { recover(c); g.slow = 1; }
    else if (c->kind == K_RIVAL) {
        if (g.mode == G_HUNT) {                 /* the next one enters somewhere ahead */
            int d = (int)(rnd() & 3), i = (int)clampf(cars[0].x / CELL + 0.5f + 2 * DX[d], 0, GRID), j = (int)clampf(cars[0].z / CELL + 0.5f + 2 * DZ[d], 0, GRID);
            c->ax = c->bx = i; c->az = c->bz = j; next_edge(c); place_on_edge(c, 30); set_speed(c, 25); c->safe = 1.5f;
        } else {                                /* back on its route */
            place_on_edge(c, 40); set_speed(c, 25); c->safe = 2;
        }
    } else c->stuck = 99;
}

static void drive_step(Car *c) {
    float s = sinf(c->yaw), k = cosf(c->yaw);
    c->vf = c->vx * s + c->vz * k; c->vl = c->vx * k - c->vz * s;
    if (c->safe > 0) c->safe -= DT;
    if (c->rammed > 0) c->rammed -= DT;
    float vmax = c->kind == K_TRAFFIC ? 24 : 73, acc = c->kind == K_TRAFFIC ? 7 : 19;
    int start = c->boostkey && !c->boosting && c->boost >= 100;       /* only a full bar burns */
    if (start) { c->boosting = 1; if (c->kind == K_PLAYER) g.events |= E_BOOST; }
    if (!c->boostkey || c->boost <= 0 || c->kind == K_TRAFFIC) c->boosting = 0;
    if (c->boosting) { c->boost = fmaxf(0, c->boost - 15 * DT); vmax = 94; acc = 32; c->gas = 1; }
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
        float grip = 9.5f - 7.0f * c->drift, lost = c->vl * (1 - expf(-grip * DT));
        c->vl -= lost;
        c->vf += fabsf(lost) * (c->vf > 0 ? 0.55f : 0);                             /* turning costs little speed */
        float v = fabsf(c->vf), turn = c->kind == K_TRAFFIC ? fminf(v / 5.5f, 1.6f) : fminf(v / 6.5f, 36 / fmaxf(v, 1));
        float want = c->steer * turn * (1 + 0.75f * c->drift) * (c->vf < -0.5f ? -1 : 1);
        c->yawrate += (want - c->yawrate) * (1 - expf(-9 * DT));
    } else {
        c->yawrate *= 1 - 0.6f * DT;
        c->air += DT;
    }
    c->yaw = wrap(c->yaw + c->yawrate * DT);
    c->vx = s * c->vf + k * c->vl; c->vz = k * c->vf - s * c->vl;
    c->wheel = fmodf(c->wheel + c->vf * DT / 0.34f, 2 * PI);
    float ox = c->x, oz = c->z, before = groundy(ox, oz, c->y);
    c->x += c->vx * DT; c->z += c->vz * DT;
    world_hits(c);
    if (c->wreck > 0) return;
    float h = groundy(c->x, c->z, c->y);
    if (c->y < 0.3f && h < -1) {                /* the canal */
        for (int i = 0; i < 14; i++) part(P_SHARD, c->x, 1, c->z, (frnd() - 0.5f) * 12, 5 + frnd() * 8, (frnd() - 0.5f) * 12, 1, 0.4f, 0xffa0e8ff);
        c->safe = 0; wreck(c, 6); c->vx *= 0.2f; c->vz *= 0.2f; c->vy = 0;
        if (c->kind == K_PLAYER) { g.events |= E_SPLASH; if (g.state == S_PLAY) { say(L(WET), L(WETSUB)); g.msgt = g.subt = 2.6f; } }
        return;
    }
    if (h - c->y > 0.9f) {                      /* the side of a ramp */
        c->x = ox; c->z = oz; c->vx *= -0.3f; c->vz *= -0.3f; h = before;
        if (c->kind == K_PLAYER) g.events |= E_HIT;
    }
    c->vy -= 17 * DT;
    c->y += c->vy * DT;
    if (c->y <= h || (c->ground && c->y - h < 0.05f)) {
        if (!c->ground) {
            if (c->kind == K_PLAYER && c->air > 0.45f) {
                g.events |= E_LAND; g.shake = fmaxf(g.shake, 0.3f);
                if (g.state == S_PLAY && c->air > 0.8f) {
                    char t[40]; snprintf(t, sizeof t, L(SECONDS), (double)c->air);
                    say(L(JUMP), t); g.score += (int)(c->air * 300); c->boost = fminf(100, c->boost + c->air * 15);
                }
            }
            c->air = 0;
        }
        c->y = h; c->ground = 1;
        c->vy = clampf((h - before) / DT, -25, 9);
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
static void gate(int i, int j) { g.cpx[g.ncp] = i; g.cpz[g.ncp] = j; g.cppath[g.ncp++] = g.nroute - 1; }
static void make_route(int n, int i, int j) {
    int run = 0;
    int d = (int)floorf(cars[0].yaw / (PI / 2) + 0.5f) & 3;     /* not backwards */
    g.nroute = g.ncp = 0;
    g.rx[g.nroute] = i; g.rz[g.nroute++] = j;
    int len = 2 + rnd() % 2;
    for (int guard = 0; g.nroute < n && guard < 1000; guard++) {
        int seen = 0, ni = i + DX[d], nj = j + DZ[d];
        for (int k = 1; k < g.nroute; k++) if (g.rx[k - 1] == ni && g.rz[k - 1] == nj && guard < 500) seen = 1;
        if (run >= len && i == 1 && j == 8) len++;              /* no turns in the tunnel */
        if (run >= len || !street(i, j, ni, nj) || seen) {
            if (run && g.ncp < NROUTE - 1 && !(g.ncp && g.cpx[g.ncp - 1] == i && g.cpz[g.ncp - 1] == j)) gate(i, j);
            d = (d + (run ? ((rnd() & 1) ? 1 : 3) : 1)) & 3; run = 0; len = 1 + rnd() % 3;
            continue;
        }
        i = ni; j = nj; run++;
        g.rx[g.nroute] = i; g.rz[g.nroute++] = j;
    }
    if (!g.ncp || g.cpx[g.ncp - 1] != i || g.cpz[g.ncp - 1] != j) gate(i, j);
}

void game_start(int mode) {
    Car *p = &cars[0];
    g.mode = mode; g.state = S_PLAY; g.clock = 0; g.limit = 0; g.hunted = 0; g.goal = 5; g.place = 1; g.won = 0; g.slow = 1;
    if (mode == G_FREE) { g.count = 0; g.nroute = g.ncp = 0; for (int i = 1; i <= NRIVAL; i++) cars[i].kind = K_NONE; }
    else {
        int si = 5, sj = 5; float sd = 1e9f;
        for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) {           /* the nearest real crossing */
            if ((i == 1 && j == 8) || (i == 3 && j == 9) || ((i == 8 || i == 9) && j == 9)) continue;
            float d = hypotf(p->x - i * CELL, p->z - j * CELL); if (d < sd) { sd = d; si = i; sj = j; }
        }
        make_route(mode == G_TIME ? 20 : 26, si, sj);
        g.count = 3.6f;
        for (int i = 0; i <= NRIVAL; i++) {
            Car *c = &cars[i];
            if (i && mode == G_TIME) { c->kind = K_NONE; continue; }
            float boost = i ? 60 : fmaxf(40, c->boost); int model = c->model; uint32_t col = c->color;
            memset(c, 0, sizeof *c);
            c->kind = i ? K_RIVAL : K_PLAYER; c->model = i ? (i - 1) % 4 : model; c->color = i ? rivalpaint[i - 1] : col; c->boost = boost;
            c->ax = g.rx[0]; c->az = g.rz[0]; c->bx = g.rx[1]; c->bz = g.rz[1]; c->path = 1;
            int slot = i ? i : 0;
            c->lane = slot & 1 ? 8.5f : 3.5f;
            place_on_edge(c, mode == G_HUNT ? (i ? 45 + 9 * (slot / 2) : 18) : 48 - 9 * (slot / 2));
        }
        for (int i = 1 + NRIVAL; i < NCAR; i++) if (hypotf(cars[i].x - p->x, cars[i].z - p->z) < 90) cars[i].kind = K_NONE;
        if (mode == G_HUNT) g.limit = 120;
        if (mode == G_TIME) g.limit = 18;
        if (mode == G_SPRINT) g.limit = 30;
    }
    p->cp = 0; p->finish = 0;
    say(LN(FREE, mode), LN(H_FREE, mode)); g.subt = g.msgt = 3.5f;
    g.camyaw = p->yaw;
    if (mode == G_FREE) p->path = 0;
}

static void finish(int won) {
    g.won = won; g.state = S_RESULT; g.events |= won ? E_WIN : E_LOSE; g.slow = 1; g.menu = 0;
    if (won) {
        g.score += 5000;
        if (g.best[g.mode] == 0 || g.clock < g.best[g.mode]) g.best[g.mode] = g.clock;
    }
}

static void rules(void) {
    Car *p = &cars[0];
    if (g.mode == G_FREE) {
        g.near_event = 0;
        for (int i = 0; i < 6; i++)
            if (hypotf(p->x - event_at[i][0] * CELL, p->z - event_at[i][1] * CELL) < 16) g.near_event = event_at[i][2];
        return;
    }
    g.clock += DT;
    for (int i = 0; i <= NRIVAL; i++) {
        Car *c = &cars[i];
        if (!c->kind || g.mode == G_HUNT || c->cp >= g.ncp) continue;
        if (hypotf(c->x - g.cpx[c->cp] * CELL, c->z - g.cpz[c->cp] * CELL) < 26 ||
            ((i || g.autopilot) && c->path > g.cppath[c->cp])) {
            c->cp++;
            if (c->cp == g.ncp) c->finish = g.clock;
            if (!i) {
                g.events |= E_CHECK; g.score += 200; c->boost = fminf(100, c->boost + 8);
                if (g.mode != G_HUNT && c->cp < g.ncp) {
                    float d = fabsf((float)(g.cpx[c->cp] - g.cpx[c->cp - 1])) + fabsf((float)(g.cpz[c->cp] - g.cpz[c->cp - 1]));
                    g.limit += g.mode == G_TIME ? 1 + d * 2.7f : 2.5f + d * 3.9f; say(L(GATE), L(PLUSTIME));
                }
            }
        }
    }
    if (g.mode == G_SPRINT) {
        float dp = p->cp < g.ncp ? hypotf(p->x - g.cpx[p->cp] * CELL, p->z - g.cpz[p->cp] * CELL) : 0;
        g.place = 1;
        for (int i = 1; i <= NRIVAL; i++) {
            Car *c = &cars[i];
            float d = c->cp < g.ncp ? hypotf(c->x - g.cpx[c->cp] * CELL, c->z - g.cpz[c->cp] * CELL) : 0;
            if (c->finish ? !p->finish || c->finish < p->finish : c->cp > p->cp || (c->cp == p->cp && d < dp)) g.place++;
        }
        g.limit -= DT;
        if (p->finish) finish(g.place == 1);
        else if (g.limit <= 0) { g.limit = 0; finish(0); }
    } else {
        g.limit -= DT;
        if (g.mode == G_TIME && p->finish) finish(1);
        else if (g.mode == G_HUNT && g.hunted >= g.goal) finish(1);
        else if (g.limit <= 0) { g.limit = 0; finish(0); }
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

static void bonuses(void) {
    Car *p = &cars[0];
    float v = p->vf;
    g.oncoming = 0;
    if (p->wreck > 0) return;
    if (p->drift > 0.5f && fabsf(p->vl) > 4 && p->ground) { p->boost += 9 * DT; g.score += 1; }
    if (v > 25 && p->ground) {                  /* on the wrong side of the street */
        float ox = p->x - floorf(p->x / CELL + 0.5f) * CELL, oz = p->z - floorf(p->z / CELL + 0.5f) * CELL, s = sinf(p->yaw), c = cosf(p->yaw);
        if ((fabsf(c) > 0.9f && fabsf(ox) < 13 && fabsf(oz) > 16 && ox * c < -1.5f) ||
            (fabsf(s) > 0.9f && fabsf(oz) < 13 && fabsf(ox) > 16 && oz * s > 1.5f)) { g.oncoming = 1; p->boost += 6 * DT; }
    }
    for (Car *o = cars + 1 + NRIVAL; o < cars + NCAR; o++) {
        if (o->kind != K_TRAFFIC || o->wreck > 0) continue;
        if (o->nearmiss > 0) { o->nearmiss -= DT; continue; }
        if (v > 28 && hypotf(o->x - p->x, o->z - p->z) < 4.2f) {
            o->nearmiss = 3; p->boost += 7; g.score += 50; g.events |= E_WHOOSH;
            if (g.msgt <= 0.4f) say(L(CLOSE), "+Boost");
        }
    }
    for (int i = 0; i < NCRATE; i++) {
        Crate *c = &crates[i];
        if (c->taken || fabsf(c->x - p->x) > 2.6f || fabsf(c->z - p->z) > 2.6f || fabsf(c->y - p->y) > 3) continue;
        c->taken = 1; g.ncrate++; g.score += 500; p->boost += 30; g.events |= E_PICK;
        burst(c->x, c->y, c->z, p->vx, p->vz, 12);
        char t[40]; snprintf(t, sizeof t, L(OF), g.ncrate, NCRATE); say(L(CRATE), t);
    }
    p->boost = clampf(p->boost, 0, 100);
}

/* ------------------------------------------------------------- one step */
static void step(const Input *in) {
    Car *p = &cars[0];
    g.t += DT;
    int go = g.count <= 0.6f;
    if (g.count > 0) {
        int a = (int)(g.count - 0.6f + 1), b;
        g.count -= DT; b = (int)(g.count - 0.6f + 1);
        if (g.count <= 0.6f && !go) { g.events |= E_GO; say(L(GO), ""); go = 1; }
        else if (a != b && g.count > 0.6f) g.events |= E_BEEP;
    }
    if (g.autopilot || g.state == S_RESULT) drive_ai(p, 1);
    else {
        p->steer = in->steer; p->gas = in->gas; p->brake = in->brake; p->hand = in->hand; p->boostkey = in->boost;
    }
    if (!go) { p->gas = 0; p->brake = 0; p->boostkey = 0; p->hand = 0; }
    if (p->stuck > 4 && (g.autopilot || g.state == S_RESULT)) recover(p);
    for (int i = 1; i < NCAR; i++) {
        Car *c = &cars[i];
        if (i > NRIVAL) {
            float d = hypotf(c->x - p->x, c->z - p->z);
            if (!c->kind || d > 360 || (c->stuck > 12 && d > 25)) { spawn_traffic(c, 150, 340); if (!c->kind) continue; }
        }
        if (!c->kind || c->wreck > 0) continue;
        drive_ai(c, c->kind == K_RIVAL);
        if (c->kind == K_RIVAL) {
            c->boost = fminf(100, c->boost + 5 * DT);
            if (c->stuck > 3) { place_on_edge(c, 40); set_speed(c, 20); c->safe = 1; }
        }
        if (!go && c->kind == K_RIVAL) { c->gas = c->brake = 0; c->boostkey = 0; }
    }
    for (int i = 0; i < NCAR; i++) if (cars[i].kind) { if (cars[i].wreck > 0) wreck_step(&cars[i]); else drive_step(&cars[i]); }
    for (int i = 0; i < NCAR; i++) if (cars[i].kind) for (int j = i + 1; j < NCAR; j++) if (cars[j].kind) car_pair(&cars[i], &cars[j]);
    if (p->boosting) for (int k = -1; k <= 1; k += 2) {
        float s = sinf(p->yaw), c = cosf(p->yaw);
        part(P_FLAME, p->x - s * 2.2f + c * 0.45f * k, p->y + 0.42f, p->z - c * 2.2f - s * 0.45f * k,
             p->vx - s * 6, 0.2f, p->vz - c * 6, 0.1f, 0.34f, 0xff60a0ff);
    }
    parts_step();
    if (rnd() % 8 == 0) {                       /* smoke over the industry */
        const float *q = chimneys[rnd() & 7];
        if (q[1] > 0 && hypotf(q[0] - p->x, q[2] - p->z) < 330) part(P_SMOKE, q[0], q[1], q[2], 2.5f, 3, 1, 3.2f, 1.6f, 0xffd8d0dc);
    }
    float pl[3]; plane_pos(pl);
    if (p->wreck <= 0 && fabsf(p->y - pl[1]) < 3.5f && ((fabsf(p->x - pl[0]) < 15 && fabsf(p->z - pl[2]) < 3) || (fabsf(p->x - pl[0]) < 3 && fabsf(p->z - pl[2]) < 14))) {
        p->vx -= 40; wreck(p, 45);
        if (p->wreck > 0 && g.state == S_PLAY) { say(L(PLANE), L(PLANESUB)); g.msgt = g.subt = 2.6f; }
    }
    if (g.state != S_PLAY) return;
    if (g.mode == G_FREE) sights();
    bonuses();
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
static void camera(float dt) {
    const Car *p = &cars[0];
    float fov = 1.12f, dist = 6.4f, up = 2.25f, yaw;
    if (p->wreck > 0) { g.orbit += dt * 0.5f; dist = 9; up = 3.4f; yaw = g.camyaw + g.orbit; }
    else {
        float speed = hypotf(p->vx, p->vz), dir = speed > 6 && p->vf > 0 ? atan2f(p->vx, p->vz) : p->yaw;
        float aim = p->yaw + wrap(dir - p->yaw) * 0.6f;
        g.camyaw = wrap(g.camyaw + wrap(aim - g.camyaw) * (1 - expf(-7 * dt)));
        fov += clampf(p->vf / 94, 0, 1) * 0.22f + (p->boosting ? 0.16f : 0);
        dist -= clampf(p->vf / 94, 0, 1) * 0.8f;
        yaw = g.camyaw + (g.lookback ? PI : 0);
        if (g.state == S_TITLE) { yaw = g.camyaw + 0.75f * sinf(g.t * 0.17f); dist = 7.5f; }
    }
    g.fov += (fov - g.fov) * (1 - expf(-5 * dt));
    float s = sinf(yaw), c = cosf(yaw), tx = p->x, ty = p->y + 1.15f, tz = p->z, d = 1.5f;
    for (; d < dist; d += 0.5f) if (blocked(tx - s * (d + 0.5f), ty + 1, tz - c * (d + 0.5f))) break;
    if (d > dist) d = dist;
    float cx = tx - s * d, cz = tz - c * d, cy = p->y + up, h = groundy(cx, cz, p->y + 1.2f) + 1.1f;
    if (cy < h) cy = h;
    if (fabsf(cx - TUNX) < HROAD && cz > TUN0 - 1 && cz < TUN1 + 1 && p->y < MFLOOR + 4) cy = fminf(cy, MFLOOR + TUNH - 0.8f);
    g.shake = fmaxf(0, g.shake - dt * 1.6f);
    float q = g.shake * 0.35f + (p->boosting ? 0.018f : 0);
    g.cam[0] = cx + (frnd() - 0.5f) * q; g.cam[1] = cy + (frnd() - 0.5f) * q; g.cam[2] = cz + (frnd() - 0.5f) * q;
    g.look[0] = tx + s * 5; g.look[1] = ty + 0.25f; g.look[2] = tz + c * 5;
}

/* ---------------------------------------------------------- the frame */
static void title(void) {
    Car *p = &cars[0];
    g.state = S_TITLE; g.mode = G_FREE; g.menu = 0; g.autopilot = 1; g.count = 0; g.slow = 1; g.nroute = g.ncp = 0;
    for (int i = 1; i <= NRIVAL; i++) cars[i].kind = K_NONE;
    if (p->wreck > 0) p->wreck = 0;
    reset_car(p, 20);
    make_route(38, p->bx, p->bz); p->path = 0;
}

void game_init(void) {
    city_init();
    memset(cars, 0, sizeof cars); memset(parts, 0, sizeof parts); memset(&g, 0, sizeof g);
    Car *p = &cars[0];
    p->kind = K_PLAYER; p->model = M_COUPE; p->color = 0xffd86a28; p->boost = 40;
    p->x = 5 * CELL + 5; p->z = 3 * CELL + 40;
    g.fov = 1.1f;
    title();
    g.camyaw = p->yaw;
    for (int i = 1 + NRIVAL; i < NCAR; i++) spawn_traffic(&cars[i], 40, 400);
}

void game_frame(const Input *in, float dt) {
    static float acc;
    g.events = 0;
    g.lookback = in->back;
    g.t += 0;
    if (g.msgt > 0) g.msgt -= dt;
    if (g.subt > 0) g.subt -= dt;
    static const uint32_t cols[4] = { 0xffd86a28, 0xff2868c8, 0xff38a060, 0xffc82848 };
    switch (g.state) {
    case S_TITLE:
        if (in->up || in->down) { g.menu = (g.menu + (in->up ? 5 : 1)) % 6; g.events |= E_MENU; }
        if (g.menu == 4 && (in->a || in->start)) {      /* another car */
            Car *p = &cars[0]; int m = (p->model + 1) % 4;
            p->model = m; p->color = cols[m]; g.events |= E_MENU;
        } else if (g.menu == 5 && (in->a || in->start)) {
            g.lang = (g.lang + 1) % NLANG; g.events |= E_MENU;
        } else if (in->a || in->start) {
            static const int m[4] = { G_FREE, G_SPRINT, G_HUNT, G_TIME };
            g.autopilot = 0; g.events |= E_GO;
            if (cars[0].wreck > 0) { cars[0].wreck = 0; reset_car(&cars[0], 10); }
            game_start(m[g.menu]);
        }
        break;
    case S_PLAY:
        if (in->start) { g.state = S_PAUSE; g.menu = 0; g.events |= E_MENU; }
        else if (in->y && g.mode == G_FREE && g.near_event && cars[0].wreck <= 0) game_start(g.near_event);
        break;
    case S_PAUSE:
        if (in->up || in->down) { g.menu ^= 1; g.events |= E_MENU; }
        if (in->start || in->b) g.state = S_PLAY;
        else if (in->a) { if (g.menu) title(); else g.state = S_PLAY; }
        if (g.state == S_PAUSE) return;
        break;
    case S_RESULT:
        if (in->up || in->down) { g.menu ^= 1; g.events |= E_MENU; }
        if (in->a || in->start) { if (g.menu) game_start(G_FREE); else game_start(g.mode); }
        break;
    }
    if (dt > 0.1f) dt = 0.1f;
    /* slow motion fades out */
    if (cars[0].wreck <= 0 && g.slow < 1) g.slow = fminf(1, g.slow + dt * 0.9f);
    if (cars[0].wreck > 0 && g.slow < 1) g.slow = fminf(1, g.slow + dt * 0.25f);
    acc += dt * g.slow;
    while (acc >= DT * 0.999f) { step(in); acc -= DT; }
    if (acc < 0) acc = 0;
    camera(dt);
}
