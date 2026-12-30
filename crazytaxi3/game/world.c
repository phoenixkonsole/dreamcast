/* Ground, walls and the taxi. y is up, ten units are about one metre. (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "car.h"
#define CELL 256.f
#define NX 160
#define NZ 122
#define X0 (-23000.f)
#define Z0 (-15200.f)
typedef struct { float n[3], p[4][3]; uint8_t surface, used; uint16_t zero; } Face;
static Face *face; static int faces; static uint32_t *cellat; static uint16_t *cellof; static int16_t (*flat)[4];                      /* what is below each: least and most x and z */

/* ------------------------------------------------------------------ ground and walls */
static int cell(float v, float from, int most) {
    int i = (int)floorf((v - from) / CELL);
    return i < 0 ? 0 : i >= most ? most - 1 : i;
}

void world_load(void) {
    uint32_t size, *h = load("WORLD.CTC", &size);
    faces = h[1];
    face = (Face *)(h + 2);
    if (memcmp(h, "CTC1", 4) || 8 + faces * sizeof(Face) != size || faces > 65535) stop("not a world:", "WORLD.CTC");
    cellat = calloc(NX * NZ + 1, 4); flat = malloc(faces * sizeof *flat);
    if (!cellat || !flat) stop("not enough memory for", "the grid");
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < faces; i++) {
            float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };
            for (int k = 0; k < 4; k++) for (int a = 0; a < 2; a++) {
                float v = face[i].p[k][a * 2];
                if (v < lo[a]) lo[a] = v;
                if (v > hi[a]) hi[a] = v;
            }
            for (int a = 0; a < 2; a++) { flat[i][a * 2] = (int16_t)floorf(lo[a]) - 1; flat[i][a * 2 + 1] = (int16_t)ceilf(hi[a]) + 1; }
            for (int z = cell(lo[1] - 20, Z0, NZ); z <= cell(hi[1] + 20, Z0, NZ); z++)
                for (int x = cell(lo[0] - 20, X0, NX); x <= cell(hi[0] + 20, X0, NX); x++) {
                    if (pass) cellof[--cellat[z * NX + x]] = i;
                    else cellat[z * NX + x]++;
                }
        }
        if (!pass) {
            for (int i = 1; i <= NX * NZ; i++) cellat[i] += cellat[i - 1];
            if (!(cellof = malloc(cellat[NX * NZ] * 2))) stop("not enough memory for", "the grid");
        }
    }
    printf("CT3 world: %d surfaces, %lu in the grid\n", faces, (unsigned long)cellat[NX * NZ]);
}

/* is the place inside, seen along the axis the surface faces most? */
static int inside(const Face *f, const float *p) {
    float n[3] = { fabsf(f->n[0]), fabsf(f->n[1]), fabsf(f->n[2]) };
    int a = n[1] >= n[0] && n[1] >= n[2] ? 0 : n[0] >= n[2] ? 1 : 0, b = n[1] >= n[0] && n[1] >= n[2] ? 2 : n[0] >= n[2] ? 2 : 1;
    int more = 0, less = 0;
    for (int i = 0, k = f->used - 1; i < f->used; k = i++) {
        float s = (f->p[i][a] - f->p[k][a]) * (p[b] - f->p[k][b]) - (f->p[i][b] - f->p[k][b]) * (p[a] - f->p[k][a]);
        if (s > .01f) more = 1;
        if (s < -.01f) less = 1;
    }
    return !(more && less);
}

/* the highest ground not above top; -1e6: none */
float ground(float x, float z, float top, float *n) {
    float best = -1e6f, p[3] = { x, 0, z }; const int ix = (int)x, iz = (int)z;
    int c = cell(z, Z0, NZ) * NX + cell(x, X0, NX);
    for (uint32_t i = cellat[c]; i < cellat[c + 1]; i++) {
        const int16_t *q = flat[cellof[i]];
        if (ix < q[0] || ix > q[1] || iz < q[2] || iz > q[3]) continue;
        const Face *f = &face[cellof[i]];
        if (f->n[1] < .4f || !inside(f, p)) continue;
        float y = f->p[0][1] - ((x - f->p[0][0]) * f->n[0] + (z - f->p[0][2]) * f->n[2]) / f->n[1];
        if (y <= top && y > best) { best = y; if (n) memcpy(n, f->n, 12); }
    }
    return best;
}

/* moves a ball out of walls; gives how many */
static int walls(float *p, float r) {
    int hits = 0, c = cell(p[2], Z0, NZ) * NX + cell(p[0], X0, NX);
    const int ix = (int)p[0], iz = (int)p[2], far = (int)r + 1;
    for (uint32_t i = cellat[c]; i < cellat[c + 1]; i++) {
        const int16_t *q = flat[cellof[i]];
        if (ix + far < q[0] || ix - far > q[1] || iz + far < q[2] || iz - far > q[3]) continue;
        const Face *f = &face[cellof[i]];
        if (fabsf(f->n[1]) >= .4f || !inside(f, p)) continue;
        float d = (p[0] - f->p[0][0]) * f->n[0] + (p[1] - f->p[0][1]) * f->n[1] + (p[2] - f->p[0][2]) * f->n[2];
        if (d > r || d < -r * .5f) continue;
        p[0] += f->n[0] * (r - d); p[2] += f->n[2] * (r - d);
        hits++;
    }
    return hits;
}

/* is there road all around? */
/* moves a towards b until no wall is between them */
void before_walls(float *a, const float *b) {
    float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] }, l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    for (float t = 14; t < l + 4; t += 6) {
        float p[3] = { b[0] + d[0] * t / l, b[1] + d[1] * t / l, b[2] + d[2] * t / l };
        if (!walls(p, 4)) continue;
        for (int i = 0; i < 3; i++) a[i] = b[i] + d[i] * fmaxf(12, t - 5) / l;
        return;
    }
}

static int walls_free(const float *p) {
    for (int i = 0; i < 4; i++) if (fabsf(ground(p[0] + (i & 1 ? 40 : -40), p[2] + (i & 2 ? 40 : -40), p[1] + 12, NULL) - p[1]) > 10) return 0;
    return 1;
}

/* ------------------------------------------------------------------ the car */
float pos[3], yaw, speed, turn, slide, hop_; int bumps, dashing, drifting, flying;
static Car car; static float fall, floor_[3] = { 0, 1, 0 };             /* fall: units a step, as everything in car.c */

void world_start(const float *at) {
    memcpy(pos, at, sizeof pos);
    yaw = atan2f(at[3], at[5]); memset(&car, 0, sizeof car);
    speed = fall = turn = slide = 0; dashing = drifting = flying = 0;
    pos[1] = ground(pos[0], pos[2], pos[1] + 30, floor_);
    if (pos[1] < -1e5f) stop("no ground at", "the start");
}

/* what the demo calls crazy dash, drift and hop */
void dash(void) { car_dash(&car); }
void drift(float side) { car_drift(&car, side); }
void shift(void) { car_shift(&car); }
void hop(void) { if (!flying) { fall = HOP_UP; pos[1] += .5f; flying = 1; } }
void shove(float x, float z, float slower) {
    float b[3] = { pos[0] + x, pos[1] + 11, pos[2] + z };
    walls(b, 9);
    pos[0] = b[0]; pos[2] = b[2]; speed *= slower; if (slower < .97f) car.dash = 0;
}

void drive(float dt, float steer, float gas, float brake, int back) {
    Pedals in = { steer, gas, brake, back };
    static float bumped; bumped = fmaxf(0, bumped - dt);
    static float safe[4], since;
    int steps = (int)ceilf(dt * 60 - .02f); if (steps < 1) steps = 1;
    float h = dt * 60 / steps;                           /* the demo counts in steps of 1/60 s; a slow picture takes more of them */
    car.v = speed / 60; car.slide = slide;              /* others may have changed them */
    for (int i = 0; i < steps; i++) {
        car.air = flying;
        yaw -= car_step(&car, &in, h);
        float s = sinf(yaw), c = cosf(yaw), sw = sinf(yaw + car.slide), cw = cosf(yaw + car.slide), far = car.v * h;
        pos[0] += sw * far; pos[2] += cw * far;
        for (int k = -1; k < 2; k += 2) {               /* one ball in front, one behind */
            float b[3] = { pos[0] + s * 14 * k, pos[1] + 11, pos[2] + c * 14 * k }, x = b[0], z = b[2];
            if (!walls(b, 9)) continue;
            x = b[0] - x; z = b[2] - z; pos[0] += x; pos[2] += z;
            float l = sqrtf(x * x + z * z), into = l > .001f ? -(x * sw + z * cw) / l * (car.v < 0 ? -1 : 1) : 0;
            if (into <= 0) continue;                     /* it leaves already */
            float was = fabsf(car.v) * 60 * into;
            if (!bumped && was > 25) { sound_play(was > 170 ? S_CRASH : S_CRASH2, fminf(230, 60 + was * .5f), 128); bumps++; }
            if (was > 25) bumped = .5f;
            car.v *= 1 - into * into;                   /* only what goes along the wall is left: straight into it, it stands at once */
            if (into > .5f) car.dash = car.kick = 0;
            else if (k > 0 && car.v > 0) yaw += (x * c - z * s > 0 ? 1 : -1) * into * .2f * h;      /* a light touch turns it along the wall */
        }
        float n[3], y = ground(pos[0], pos[2], pos[1] + 12, n);
        fall -= GRAVITY * h; pos[1] += fall * h;
        if (y < -1e5f) {                                /* nothing below: down into the water, then back to the road */
            flying = 1;
            if (pos[1] < safe[1] - 70) { sound_play(S_SPLASH, 255, 128); memcpy(pos, safe, sizeof pos); yaw = safe[3]; memset(&car, 0, sizeof car); fall = 0; pos[1] += 4; break; }
            continue;
        }
        if (!flying && (since += h / 60) > .5f && walls_free(pos)) { memcpy(safe, pos, sizeof pos); safe[3] = yaw; since = 0; }
        if (pos[1] > y + 3) flying = 1;
        if (pos[1] <= y) {
            if (flying && fall < -1) { sound_play(S_THUD, 200, 128); hop_ = .3f; }
            flying = 0; pos[1] = y; fall = 0;
            for (int k = 0; k < 3; k++) floor_[k] += (n[k] - floor_[k]) * fminf(1, h / 6);
        }
    }
    speed = car.v * 60; slide = car.slide; turn = car.turn;
    dashing = car.dash > 0; drifting = car.drift > 0 || car.donut;
}

void stand(matrix_t m) {                         /* z of the model is ahead, y along the ground's normal */
    float f[3] = { sinf(yaw), 0, cosf(yaw) }, u[3], l = 0, d = 0;
    for (int i = 0; i < 3; i++) l += floor_[i] * floor_[i];
    for (int i = 0; i < 3; i++) { u[i] = floor_[i] / sqrtf(l); d += u[i] * f[i]; }
    for (int i = 0; i < 3; i++) f[i] -= u[i] * d;
    l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int i = 0; i < 3; i++) f[i] /= l;
    memset(m, 0, sizeof(matrix_t));
    m[0][0] = u[1] * f[2] - u[2] * f[1]; m[0][1] = u[2] * f[0] - u[0] * f[2]; m[0][2] = u[0] * f[1] - u[1] * f[0];
    for (int i = 0; i < 3; i++) { m[1][i] = u[i]; m[2][i] = f[i]; m[3][i] = pos[i]; }
    m[3][3] = 1;
}

