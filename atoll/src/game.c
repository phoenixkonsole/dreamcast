/* Atoll Nord: walking, shooting, machines. Runs on a PC as well, see tests/sim.c. (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include <string.h>
#include "game.h"
Game g; Island land; Mob mobs[NMOB]; Mast masts[NMAST]; Bolt bolts[NBOLT]; Puff puffs[NPUFF]; Prop props[NPROP]; int nprop;
Tool tools[NTOOL] = { { "Nailer", 8, 12, 130, .006f, 1.3f, 0, 30, 1, 1, -1 } }; int ntool = 1;
static int hard; static uint32_t seed = 1;
static float rnd(void) { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) * (1 / 16777216.0f); }
static float wrap(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }

/* -------------------------------------------------------------- land */
int island_use(const void *file, uint32_t size) {
    const IslandHead *h = file; if (size < sizeof *h || memcmp(h->magic, "ATL1", 4)) return -1;
    if (h->n < 32 || h->n > 1024 || h->n & (h->n - 1) || h->nmast < 1 || h->nmast > NMAST || h->nmob > NMOB || !(h->cell >= 1 && h->cell <= 64)) return -1;
    if (size < sizeof *h + h->nmast * 8 + h->nmob * sizeof(PlaceRec) + (h->n + 1) * (h->n + 1) * 2) return -1;
    land.h = *h; land.h.name[23] = 0; land.masts = (const float *)(h + 1); land.mobs = (const PlaceRec *)(land.masts + 2 * h->nmast); land.height = (const uint16_t *)(land.mobs + h->nmob);
    land.row = (int)h->n + 1; land.inv = 1 / h->cell; land.size = (float)h->n * h->cell; return 0;
}
float ground(float x, float z) {                         /* the same two triangles for each square as in the picture */
    const float m = (float)land.h.n - .001f; x = clampf(x * land.inv, 0, m); z = clampf(z * land.inv, 0, m); const int i = (int)x, j = (int)z; const float u = x - (float)i, v = z - (float)j;
    const uint16_t *p = land.height + j * land.row + i; const float a = p[0], b = p[1], c = p[land.row], d = p[land.row + 1];
    return (u + v < 1 ? a + (b - a) * u + (c - a) * v : d + (c - d) * (1 - u) + (b - d) * (1 - v)) * land.h.scale + land.h.low;
}
float slope(float x, float z) { const float e = land.h.cell * .5f, a = ground(x + e, z) - ground(x - e, z), b = ground(x, z + e) - ground(x, z - e); return sqrtf(a * a + b * b) / (2 * e); }
int clear_line(float x, float y, float z, float X, float Y, float Z) {
    const float dx = X - x, dy = Y - y, dz = Z - z, l = sqrtf(dx * dx + dz * dz); int n = (int)(l * land.inv * 1.5f) + 1; if (n > 60) n = 60;
    for (int i = 1; i < n; i++) { const float k = (float)i / (float)n; if (ground(x + dx * k, z + dz * k) > y + dy * k) return 0; }
    return 1;
}
int plant_at(int ix, int iz, Plant *p) {
    uint32_t h = (uint32_t)ix * 73856093u ^ (uint32_t)iz * 19349663u; h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
    /* thickets and clearings, 60 m wide */
    uint32_t w = (uint32_t)(ix >> 3) * 83492791u ^ (uint32_t)(iz >> 3) * 29983u; w ^= w >> 11; w *= 2654435761u; w ^= w >> 15; const uint32_t many = 40 + (w & 127); if ((h & 255) > many) return P_NONE;
    p->x = ((float)ix + .15f + (float)(h >> 8 & 63) * .011f) * PATCH; p->z = ((float)iz + .15f + (float)(h >> 14 & 63) * .011f) * PATCH;
    if (p->x < 20 || p->z < 20 || p->x > land.size - 20 || p->z > land.size - 20) return P_NONE;
    p->y = ground(p->x, p->z); if (p->y < 1.2f) return P_NONE;
    const float s = slope(p->x, p->z); const int k = (int)(h >> 20 & 15); p->size = .75f + (float)(h >> 24 & 63) * .009f; p->yaw = (float)(h >> 26) * .1f;
    if (p->y > 420) p->kind = k < 5 ? P_ROCK : P_NONE; else if (s > .8f) p->kind = k < 4 ? P_ROCK : P_NONE; else if (p->y < 2.2f) p->kind = k < 5 ? P_PALM : k < 7 ? P_ROCK : P_NONE; else p->kind = k < 8 ? P_PALM : k < 14 ? P_BUSH : P_ROCK;
    return p->kind;
}

/* ------------------------------------------------- tools and scenery */
int tools_use(const void *file, uint32_t size) {
    const uint32_t *h = file; if (size < 8 || memcmp(h, "TOL1", 4) || h[1] < 1 || h[1] > NTOOL || size < 8 + h[1] * sizeof(Tool)) return -1;
    Tool t[NTOOL]; memcpy(t, h + 2, h[1] * sizeof(Tool)); for (uint32_t i = 0; i < h[1]; i++) { t[i].name[19] = 0; if (!(t[i].rate > 0 && t[i].rate <= 50 && t[i].damage >= 0 && t[i].speed >= 5 && t[i].speed <= 2000 && t[i].reload > 0 && t[i].reload <= 10 && t[i].spread >= 0 && t[i].spread < 1 && t[i].fall >= 0 && t[i].fall <= 30) || t[i].clip < 1 || t[i].clip > 999 || t[i].shots < 1 || t[i].shots > 12) return -1; }
    memcpy(tools, t, sizeof t); ntool = (int)h[1]; return 0;
}
void props_place(const float *radius, int n) {           /* round every mast, on ground that is flat enough and out of the way */
    nprop = 0; seed = 4711; for (int m = 0; n > 0 && m < (int)land.h.nmast; m++) for (int k = 0, put = 0; k < 60 && put < 5 && nprop < NPROP; k++) {
        const int w = (nprop + m) % n; const float r = radius[w], a = rnd() * 2 * PI, d = 7 + r + rnd() * 16, x = land.masts[2 * m] + sinf(a) * d, z = land.masts[2 * m + 1] + cosf(a) * d; 
        if (x < 20 || z < 20 || x > land.size - 20 || z > land.size - 20 || ground(x, z) < .8f || slope(x, z) > .35f) continue;
        int free_ = 1; for (int i = 0; i < nprop; i++) { const float dx = x - props[i].x, dz = z - props[i].z, s = r + props[i].r + 1.6f; if (dx * dx + dz * dz < s * s) free_ = 0; }
        for (int i = 0; i < (int)land.h.nmast; i++) { const float dx = x - land.masts[2 * i], dz = z - land.masts[2 * i + 1]; if (dx * dx + dz * dz < (r + 5) * (r + 5)) free_ = 0; }
        if (!free_) continue;
        props[nprop++] = (Prop){ x, fminf(ground(x, z), fminf(ground(x + r * .6f, z), ground(x, z + r * .6f))), z, rnd() * 6, r, w }; put++;
    }
}

/* ----------------------------------------------------------- effects */
static void puff(float x, float y, float z, float size, float len, uint32_t colour) {
    int k = 0; for (int i = 1; i < NPUFF; i++) if (puffs[i].len - puffs[i].t < puffs[k].len - puffs[k].t) k = i;
    puffs[k] = (Puff){ x, y, z, 0, len, size, colour };
}
static void bolt(float x, float y, float z, const float *d, float speed, float fall, float harm, int mine) {
    for (int i = 0; i < NBOLT; i++) if (!bolts[i].live) { bolts[i] = (Bolt){ x, y, z, d[0] * speed, d[1] * speed, d[2] * speed, mine ? 1.2f : 3, fall, harm, 1, (uint8_t)mine }; return; }
}

/* ------------------------------------------------------------- start */
void game_start(int level) {
    memset(&g, 0, sizeof g); memset(bolts, 0, sizeof bolts); memset(puffs, 0, sizeof puffs); memset(mobs, 0, sizeof mobs); memset(masts, 0, sizeof masts); hard = level; seed = 12345;
    g.x = land.h.sx; g.z = land.h.sz; g.y = ground(g.x, g.z); g.eye = 1.7f; g.hp = g.breath = 100; for (int i = 0; i < ntool; i++) g.clip[i] = (int)tools[i].clip; g.pulses = 2; g.ground = 1;
    for (int i = 0; i < (int)land.h.nmast; i++) { Mast *m = &masts[i]; m->x = land.masts[2 * i]; m->z = land.masts[2 * i + 1]; m->y = ground(m->x, m->z); }
    g.yaw = atan2f(masts[0].x - g.x, -(masts[0].z - g.z));
    for (int i = 0; i < (int)land.h.nmob; i++) {
        const PlaceRec *p = &land.mobs[i]; Mob *m = &mobs[i]; m->kind = p->kind == KITE ? KITE : CRAB; m->mast = (uint8_t)(p->mast < land.h.nmast ? p->mast : 0); m->x = m->hx = m->tx = p->x; m->z = m->hz = m->tz = p->z; m->hp = m->kind == CRAB ? 60 : 30; m->yaw = rnd() * 6; m->y = ground(m->x, m->z) + (m->kind == KITE ? 11 : 0); m->t = rnd() * 4;
    }
    for (int i = (int)land.h.nmob; i < NMOB; i++) mobs[i].state = M_DEAD, mobs[i].t = 99;
}

/* ---------------------------------------------------------- machines */
static void wake(Mob *m) { if (m->state != M_IDLE) return; m->state = M_FIGHT; m->cool = 1 + rnd(); m->t = 0; g.events |= E_ALERT; }
static void wake_all(int mast) { for (int i = 0; i < NMOB; i++) if (mobs[i].mast == mast) wake(&mobs[i]); }
void wake_machines(int mast) { for (int i = 0; i < NMOB; i++) if (mast < 0 || mobs[i].mast == mast) { wake(&mobs[i]); if (mobs[i].state == M_FIGHT) mobs[i].t = 0; } }
static void harm(Mob *m, float by) {
    m->hp -= by; m->flash = .12f; g.events |= E_HIT; if (m->state == M_IDLE) wake_all(m->mast);
    if (m->hp > 0) return;
    m->state = M_DEAD; m->t = 0; g.kills++; g.events |= E_BOOM; const float y = m->y + (m->kind == CRAB ? .8f : 0); puff(m->x, y, m->z, 3.2f, .7f, 0xffffb040); puff(m->x, y + .8f, m->z, 4.5f, 1.6f, 0x90504a46);
}
static void step_to(Mob *m, float x, float z, float speed, float dt) {
    float dx = x - m->x, dz = z - m->z; const float l = sqrtf(dx * dx + dz * dz); if (l < .5f) return;
    dx *= speed * dt / l; dz *= speed * dt / l;
    if (m->kind == CRAB) {                               /* not into the sea, not up a wall; along it, if that works */
        const float a = land.h.cell * .6f, ux = dx / (speed * dt), uz = dz / (speed * dt), y = ground(m->x, m->z);
#define OK(X, Z) (ground(m->x + (X) * a, m->z + (Z) * a) > -.4f && ground(m->x + (X) * a, m->z + (Z) * a) - y < a)
        if (!OK(ux, uz)) { if (OK(-uz, ux)) { const float s = dx; dx = -dz; dz = s; } else if (OK(uz, -ux)) { const float s = dx; dx = dz; dz = -s; } else return; }
        m->walk += speed * dt * 2.6f;
#undef OK
    }
    m->x = clampf(m->x + dx, 5, land.size - 5); m->z = clampf(m->z + dz, 5, land.size - 5);
}
static void machine(Mob *m, float dt) {
    m->t += dt; if (m->flash > 0) m->flash -= dt;
    if (m->state == M_DEAD) { if (m->kind == KITE && m->t < 90) { const float y = ground(m->x, m->z) + .3f; if (m->y > y) { m->y -= m->t * 12 * dt; if (m->y <= y) { m->y = y; puff(m->x, y, m->z, 2.5f, .5f, 0xffff9030); } } } return; }
    const float dx = g.x - m->x, dz = g.z - m->z, d = sqrtf(dx * dx + dz * dz); if (d > 260 && m->state == M_IDLE) return;       /* too far away to matter */
    const float y = ground(m->x, m->z), eye = m->kind == CRAB ? y + 1.2f : m->y;
    if (m->stun > 0) { m->stun -= dt; m->charge = 0; if (m->kind == KITE) m->y += (y + 1.2f - m->y) * fminf(1, dt * 2); else m->y = y; return; }
    m->sees = d < 120 && clear_line(m->x, eye, m->z, g.x, g.y + g.eye, g.z); const float to = atan2f(dx, -dz);
    if (m->state == M_IDLE) {
        const float sight = (g.low ? 24 : 48) + (float)hard * 8; if (m->sees && ((d < sight && fabsf(wrap(to - m->yaw)) < 1.1f) || d < (g.low ? 5 : 12))) { wake_all(m->mast); return; }
        if (m->t > 5) { m->t = 0; m->tx = m->hx + (rnd() - .5f) * 24; m->tz = m->hz + (rnd() - .5f) * 24; }
        const float ax = m->tx - m->x, az = m->tz - m->z; if (ax * ax + az * az > 1) { m->yaw += clampf(wrap(atan2f(ax, -az) - m->yaw), -2 * dt, 2 * dt); step_to(m, m->tx, m->tz, m->kind == CRAB ? 1.6f : 3, dt); }
    } else {
        m->yaw = wrap(m->yaw + clampf(wrap(to - m->yaw), -3.5f * dt, 3.5f * dt));
        if (!m->sees && m->t > 14) { m->state = M_IDLE; m->t = 0; m->tx = m->hx; m->tz = m->hz; m->charge = 0; return; }     /* lost you */
        if (m->sees) m->t = 0;
        const float side = sinf(g.t * .7f + m->hx) > 0 ? 1 : -1, sx = -dz / (d + .1f) * side, sz = dx / (d + .1f) * side;
        if (m->kind == CRAB) { if (d > 26 || !m->sees) step_to(m, g.x, g.z, 4.2f, dt); else if (d < 9) step_to(m, m->x - dx, m->z - dz, 3, dt); else step_to(m, m->x + sx * 5, m->z + sz * 5, 2.4f, dt); }
        else { if (d > 30) step_to(m, g.x, g.z, 9, dt); else step_to(m, m->x + sx * 9 - dx * .1f, m->z + sz * 9 - dz * .1f, 6, dt); }
        m->cool -= dt; if (m->charge > 0) {              /* the lamp glows before the shot, that is the time to get away */
            m->charge -= dt; if (m->charge <= 0) {
                const float sy = m->kind == CRAB ? y + 1.35f : m->y - .3f, speed = 34 + (float)hard * 6, lead = d / speed * .55f, spread = .045f - (float)hard * .012f;
                float v[3] = { g.x + g.vx * lead - m->x, g.y + g.eye * .7f - sy, g.z + g.vz * lead - m->z }; const float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + .01f; for (int k = 0; k < 3; k++) v[k] = v[k] / l + (rnd() - .5f) * 2 * spread;
                bolt(m->x + v[0] * 1.2f, sy, m->z + v[2] * 1.2f, v, speed, 0, 11, 0); g.events |= E_BOLT; m->cool = (m->kind == CRAB ? 1.9f : 1.3f) - (float)hard * .3f + rnd() * .8f;
            }
        } else if (m->cool <= 0 && m->sees && d < 75) m->charge = .45f;
    }
    if (m->kind == CRAB) m->y = y; else { const float base = fmaxf(y, 0), want = base + 10 + 2 * sinf(g.t * 1.3f + m->hz); m->y += (want - m->y) * fminf(1, dt * 1.5f); if (m->y < base + 3) m->y = base + 3; }
}
static void hurt(float by, float fromx, float fromz) {
    if (g.state != G_PLAY) return;
    g.hp -= by * (.7f + .3f * (float)hard); g.hurt = 1; g.hurtdir = wrap(atan2f(fromx, -fromz) - g.yaw); g.wait = 0; g.events |= E_HURT; if (g.hp <= 0) { g.hp = 0; g.state = G_LOST; g.over = 0; }
}
static void fly(Bolt *b, float dt) {
    b->t -= dt; if (b->t <= 0) { b->live = 0; return; }
    const float ox = b->x, oy = b->y, oz = b->z, dx = b->vx * dt, dy = b->vy * dt, dz = b->vz * dt; b->x += dx; b->y += dy; b->z += dz; b->vy -= b->fall * dt; const float l2 = dx * dx + dy * dy + dz * dz + 1e-6f;
#define NEAREST(X, Y, Z, out) do { const float k_ = clampf((((X) - ox) * dx + ((Y) - oy) * dy + ((Z) - oz) * dz) / l2, 0, 1), a_ = ox + dx * k_ - (X), b_ = oy + dy * k_ - (Y), c_ = oz + dz * k_ - (Z); out = a_ * a_ + b_ * b_ + c_ * c_; } while (0)
    float d; if (b->mine) {
        for (int i = 0; i < NMOB; i++) { Mob *m = &mobs[i]; if (m->state == M_DEAD) continue; const float y = m->y + (m->kind == CRAB ? .9f : 0); NEAREST(m->x, y, m->z, d); if (d < (m->kind == CRAB ? 1.15f : 1.3f)) { harm(m, m->stun > 0 ? b->harm * 2 : b->harm); puff(m->x, y, m->z, .8f, .15f, 0xffffe0a0); b->live = 0; return; } }
    } else { NEAREST(g.x, g.y + g.eye * .55f, g.z, d); if (d < .55f) { hurt(b->harm, -b->vx, -b->vz); b->live = 0; return; } }
    const float h = fmaxf(ground(b->x, b->z), 0); if (b->y < h) { puff(b->x, h + .1f, b->z, b->mine ? .5f : .9f, .25f, h > 0 ? 0xc0d8c090 : 0xc0e0f0ff); b->live = 0; }
#undef NEAREST
}

/* ------------------------------------------------------------ player */
static void walk(const Pad *p, float dt) {
    g.yaw = wrap(g.yaw + p->turn); g.pitch = clampf(g.pitch + p->look, -1.35f, 1.35f); if (p->crouch) g.low ^= 1;
    const float h0 = ground(g.x, g.z); const int swim = h0 < -1.1f; if (swim) g.low = 0;
    float mx = p->movex, mz = p->movez; const float l = sqrtf(mx * mx + mz * mz); if (l > 1) { mx /= l; mz /= l; }
    if (g.breath <= 0) g.tired = 1; else if (g.breath > 25) g.tired = 0;
    const int run = p->run && mz > .3f && !g.tired && !swim; if (run && l > .1f) { g.breath -= 16 * dt; g.low = 0; } else g.breath = fminf(100, g.breath + 14 * dt);
    const float speed = swim ? 2.6f : g.low ? 2.4f : run ? 8.2f : 5, s = sinf(g.yaw), c = cosf(g.yaw), wx = (c * mx + s * mz) * speed, wz = (s * mx - c * mz) * speed, k = fminf(1, dt * (g.ground ? 10 : 2)); g.vx += (wx - g.vx) * k; g.vz += (wz - g.vz) * k;
    const float dx = g.vx * dt, dz = g.vz * dt, far = sqrtf(dx * dx + dz * dz); float nx = g.x + dx, nz = g.z + dz;
    if (far > 1e-5f && !swim) {                          /* the ground ahead decides, not only the next centimetre */
        const float a = .5f, ux = dx / far * a, uz = dz / far * a;
#define UP(X, Z) (ground(g.x + (X), g.z + (Z)) - fmaxf(h0, g.y - .3f))
        if (UP(ux, uz) > a * .95f) { if (UP(ux, 0) <= fabsf(ux) * .95f) nz = g.z; else if (UP(0, uz) <= fabsf(uz) * .95f) nx = g.x; else { nx = g.x; nz = g.z; } }
#undef UP
    }
    for (int j = -1; j < 2; j++) for (int i = -1; i < 2; i++) {        /* trunks and rocks */
        Plant q; const int kind = plant_at((int)floorf(nx / PATCH) + i, (int)floorf(nz / PATCH) + j, &q); if (kind != P_PALM && kind != P_ROCK) continue;
        const float r = kind == P_PALM ? .5f : 1.1f * q.size + .3f, ax = nx - q.x, az = nz - q.z, d2 = ax * ax + az * az; if (d2 < r * r && d2 > 1e-6f && g.y < q.y + (kind == P_PALM ? 5 : 1.1f)) { const float f = r / sqrtf(d2); nx = q.x + ax * f; nz = q.z + az * f; }
    }
    for (int i = 0; i < (int)land.h.nmast; i++) { const float ax = nx - masts[i].x, az = nz - masts[i].z, d2 = ax * ax + az * az; if (d2 < 1.44f && d2 > 1e-6f) { const float f = 1.2f / sqrtf(d2); nx = masts[i].x + ax * f; nz = masts[i].z + az * f; } }
    for (int i = 0; i < nprop; i++) { const float r = props[i].r * .8f + .3f, ax = nx - props[i].x, az = nz - props[i].z, d2 = ax * ax + az * az; if (d2 < r * r && d2 > 1e-6f) { const float f = r / sqrtf(d2); nx = props[i].x + ax * f; nz = props[i].z + az * f; } }
    const float ox = g.x, oz = g.z; g.x = clampf(nx, 8, land.size - 8); g.z = clampf(nz, 8, land.size - 8); const float h = fmaxf(ground(g.x, g.z), -1.1f);
    if (g.ground && p->jump && !swim) { g.vy = 5.2f; g.ground = 0; g.low = 0; }
    if (g.ground) { if (g.y - h > .6f) { g.ground = 0; g.vy = 0; } else g.y = h; }
    if (!g.ground) { g.vy -= 13 * dt; g.y += g.vy * dt; if (g.y <= h) { if (g.vy < -13 && !swim) hurt((-g.vy - 13) * 7, 0, 1); g.y = h; g.vy = 0; g.ground = 1; g.events |= E_STEP; } }
    const float went = sqrtf((g.x - ox) * (g.x - ox) + (g.z - oz) * (g.z - oz)), was = g.bob; if (g.ground) g.bob += went * 1.55f;
    if (!swim && (int)(was / PI) != (int)(g.bob / PI)) g.events |= E_STEP;
    g.eye += ((g.low ? .95f : 1.7f) - g.eye) * fminf(1, dt * 9);
}
static void shoot(const Pad *p, float dt) {
    const Tool *t = &tools[g.tool]; int *clip = &g.clip[g.tool]; g.cool = fmaxf(-dt, g.cool - dt); g.kick *= fmaxf(0, 1 - dt * 11); const int fire = p->fire && (t->automatic || !g.held); if (!p->fire) g.held = 0;
    if (p->next && ntool > 1) { g.tool = (g.tool + 1) % ntool; g.load = 0; g.cool = .35f; g.held = 1; g.events |= E_TOOL; return; }
    if (g.load > 0) { g.load -= dt; if (g.load <= 0) *clip = (int)t->clip; } else if ((p->load && *clip < (int)t->clip) || (*clip == 0 && p->fire)) { g.load = t->reload; g.events |= E_LOAD; }
    if (fire && g.load <= 0 && g.cool <= 0 && *clip > 0) {
        const float cp = cosf(g.pitch), f[3] = { sinf(g.yaw) * cp, sinf(g.pitch), -cosf(g.yaw) * cp }, ex = g.x, ey = g.y + g.eye, ez = g.z; float best = .9965f, d[3] = { f[0], f[1], f[2] };
        for (int i = 0; i < NMOB; i++) {                 /* a little help: a thumb is no mouse */
            const Mob *m = &mobs[i]; if (m->state == M_DEAD) continue; const float x = m->x - ex, y = m->y + (m->kind == CRAB ? .9f : 0) - ey, z = m->z - ez, l = sqrtf(x * x + y * y + z * z); if (l > 90 || l < .1f) continue;
            const float k = (x * f[0] + y * f[1] + z * f[2]) / l; if (k > best) { best = k; d[0] = x / l; d[1] = y / l; d[2] = z / l; }
        }
        const float wide = t->spread * (g.low ? .5f : 1) + (t->automatic ? g.kick * .006f : 0); for (uint32_t n = 0; n < t->shots; n++) { float e[3]; for (int k = 0; k < 3; k++) e[k] = d[k] + (rnd() - .5f) * 2 * wide; bolt(ex + d[0] * .6f, ey - .12f + d[1] * .6f, ez + d[2] * .6f, e, t->speed, t->fall, t->damage, 1); }
        --*clip; g.cool += 1 / t->rate; g.held = 1; g.kick = fminf(g.kick + (t->automatic ? .5f : 1.6f), 2); g.events |= E_SHOT;
        for (int i = 0; i < NMOB; i++) if (mobs[i].state == M_IDLE) { const float x = mobs[i].x - g.x, z = mobs[i].z - g.z; if (x * x + z * z < 45 * 45) wake_all(mobs[i].mast); }
    }
    if (g.pulse_t > 0) g.pulse_t -= dt;
    if (p->pulse) { if (g.pulses > 0 && g.pulse_t <= 0) { g.pulses--; g.pulse_t = .8f; g.events |= E_PULSE; for (int i = 0; i < NMOB; i++) { Mob *m = &mobs[i]; const float x = m->x - g.x, z = m->z - g.z; if (m->state != M_DEAD && x * x + z * z < 24 * 24) { wake_all(m->mast); m->stun = 5; m->charge = 0; } } } else g.events |= E_EMPTY; }
}
void game_frame(const Pad *p, float dt) {
    static const Pad none; g.events = 0; g.t += dt; if (g.state != G_PLAY) { g.over += dt; p = &none; if (g.state == G_LOST) g.eye += (.35f - g.eye) * fminf(1, dt * 3); }
    if (g.state != G_LOST) { walk(p, dt); shoot(p, dt); }
    for (int i = 0; i < NMOB; i++) machine(&mobs[i], dt);
    for (int i = 0; i < NBOLT; i++) if (bolts[i].live) fly(&bolts[i], dt);
    for (int i = 0; i < NPUFF; i++) if (puffs[i].t < puffs[i].len) puffs[i].t += dt;
    g.hurt = fmaxf(0, g.hurt - dt * 1.6f); g.wait += dt; if (g.state == G_PLAY && g.wait > 6) g.hp = fminf(100, g.hp + 9 * dt);
    if (g.state == G_PLAY) for (int i = 0; i < (int)land.h.nmast; i++) {
        Mast *m = &masts[i]; if (m->free) continue; const float x = m->x - g.x, z = m->z - g.z, y = m->y - g.y;
        if (x * x + z * z < 3.2f * 3.2f && y * y < 9) { if (m->done == 0) wake_all(i); m->done += dt / 6; } else m->done = fmaxf(0, m->done - dt * .15f);
        if (m->done >= 1) { m->free = 1; m->done = 1; g.freed++; g.pulses++; g.hp = 100; g.events |= E_DONE; for (int k = 0; k < NMOB; k++) if (mobs[k].mast == i && mobs[k].state != M_DEAD) harm(&mobs[k], 999); if (g.freed == (int)land.h.nmast) { g.state = G_WON; g.over = 0; } }
    }
}
