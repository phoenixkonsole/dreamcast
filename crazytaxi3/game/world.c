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
typedef struct { float n[2], p[2], length, top, bottom; } Wall;           /* it runs from p to (-n z, n x) */
typedef struct { float p[2], r, top, bottom; } Post;
static Face *face; static int faces, walls_, posts; static const Wall *wall; static const Post *post;
static uint32_t *cellat, *wallat; static uint16_t *cellof, *wallof; static int16_t (*flat)[4];                      /* what is below each: least and most x and z; wallof: walls, then posts */

/* ------------------------------------------------------------------ ground and walls */
static int cell(float v, float from, int most) {
    int i = (int)floorf((v - from) / CELL);
    return i < 0 ? 0 : i >= most ? most - 1 : i;
}

/* lists for each cell what lies in it */
static void grid(int16_t (*box)[4], int n, int more, uint32_t **at_, uint16_t **of_) {
    uint32_t *at = calloc(NX * NZ + 1, 4); uint16_t *of = NULL;
    if (!at) stop("not enough memory for", "the grid");
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < n; i++)
            for (int z = cell(box[i][2] - more, Z0, NZ); z <= cell(box[i][3] + more, Z0, NZ); z++)
                for (int x = cell(box[i][0] - more, X0, NX); x <= cell(box[i][1] + more, X0, NX); x++) {
                    if (pass) of[--at[z * NX + x]] = i;
                    else at[z * NX + x]++;
                }
        if (pass) break;
        for (int i = 1; i <= NX * NZ; i++) at[i] += at[i - 1];
        if (!(of = malloc(at[NX * NZ] * 2 + 2))) stop("not enough memory for", "the grid");
    }
    *at_ = at; *of_ = of;
}

void world_load(void) {
    uint32_t size, *h = load("WORLD.CTC", &size);
    faces = h[1]; walls_ = h[2]; posts = h[3];
    face = (Face *)(h + 4); wall = (const Wall *)(face + faces); post = (const Post *)(wall + walls_);
    if (memcmp(h, "CTC2", 4) || 16 + faces * sizeof(Face) + walls_ * sizeof(Wall) + posts * sizeof(Post) != size || faces > 65535 || walls_ + posts > 65535) stop("not a world:", "WORLD.CTC");
    int16_t (*box)[4] = malloc((walls_ + posts) * sizeof *box);
    if (!(flat = malloc(faces * sizeof *flat)) || !box) stop("not enough memory for", "the grid");
    for (int i = 0; i < faces; i++) for (int a = 0; a < 2; a++) {
        float lo = 1e9f, hi = -1e9f;
        for (int k = 0; k < 4; k++) { float v = face[i].p[k][a * 2]; lo = fminf(lo, v); hi = fmaxf(hi, v); }
        flat[i][a * 2] = (int16_t)floorf(lo) - 1; flat[i][a * 2 + 1] = (int16_t)ceilf(hi) + 1;
    }
    grid(flat, faces, 0, &cellat, &cellof);
    for (int i = 0; i < walls_ + posts; i++) for (int a = 0; a < 2; a++) {
        float u, v;
        if (i < walls_) { const Wall *w = &wall[i]; u = w->p[a]; v = u + (a ? w->n[0] : -w->n[1]) * w->length; }
        else { const Post *q = &post[i - walls_]; u = q->p[a] - q->r; v = q->p[a] + q->r; }
        box[i][a * 2] = (int16_t)floorf(fminf(u, v)); box[i][a * 2 + 1] = (int16_t)ceilf(fmaxf(u, v));
    }
    grid(box, walls_ + posts, 24, &wallat, &wallof);
    free(box);
    printf("CT3 world: %d floors, %d walls, %d posts, %lu + %lu in the grid\n", faces, walls_, posts, (unsigned long)cellat[NX * NZ], (unsigned long)wallat[NX * NZ]);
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

/* what a ball at p touches deepest: normal and how deep; 0: nothing, 1: a wall, 2: a post */
static int touch(const float *p, float r, float *n, float *deep) {
    int what = 0, c = cell(p[2], Z0, NZ) * NX + cell(p[0], X0, NX);
    *deep = 0;
    for (uint32_t i = wallat[c]; i < wallat[c + 1]; i++) {
        int k = wallof[i];
        if (k < walls_) {
            const Wall *w = &wall[k];
            float x = p[0] - w->p[0], z = p[2] - w->p[1], d = x * w->n[0] + z * w->n[1];
            if (d > r - *deep || d < -r || w->top < p[1] - 9 || w->bottom > p[1] + 9) continue;
            float t = z * w->n[0] - x * w->n[1];
            if (t < 0 || t > w->length) {               /* past its end: round the corner */
                if (t > w->length) { x += w->n[1] * w->length; z -= w->n[0] * w->length; }
                float l = sqrtf(x * x + z * z);
                if (d < 0 || l > r - *deep || l < .01f) continue;
                *deep = r - l; n[0] = x / l; n[1] = z / l;
            } else { *deep = r - d; n[0] = w->n[0]; n[1] = w->n[1]; }
            what = 1;
        } else {
            const Post *q = &post[k - walls_];
            float x = p[0] - q->p[0], z = p[2] - q->p[1], l = x * x + z * z, far = r + q->r - *deep;
            if (l > far * far || l < .01f || q->top < p[1] - 9 || q->bottom > p[1] + 9) continue;
            l = sqrtf(l); *deep = r + q->r - l; n[0] = x / l; n[1] = z / l; what = 2;
        }
    }
    return what;
}

/* moves a ball out of walls; gives how many */
static int walls(float *p, float r) {
    float n[2], deep; int hits = 0;
    while (hits < 3 && touch(p, r, n, &deep)) { p[0] += n[0] * deep; p[2] += n[1] * deep; hits++; }
    return hits;
}

/* a ball that comes to a wall goes back as fast as it came */
void rebound(float *p, float r, float *v) {
    float n[2], deep;
    if (!touch(p, r, n, &deep)) return;
    p[0] += n[0] * deep; p[2] += n[1] * deep;
    float in = v[0] * n[0] + v[2] * n[1];
    if (in < 0) { v[0] -= 2 * in * n[0]; v[2] -= 2 * in * n[1]; }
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

/* against walls, measured with rows of tries in the demo: sine of the angle from which on it stops the car, and how far it turns for each unit of way */
#define STEEP(v) fminf(.85f, fmaxf(.46f, .36f + .05f * (v)))
#define TURNS .0067f

/* what the demo calls crazy dash, drift and hop */
void dash(void) { car_dash(&car); }
void drift(float side) { car_drift(&car, side); }
void shift(void) { car_shift(&car); }
void hop(void) { if (!flying) { fall = HOP_UP; pos[1] += .5f; flying = 1; } }
void shove(float x, float z, float lost) {
    float b[3] = { pos[0] + x, pos[1] + 11, pos[2] + z };
    walls(b, 9);
    pos[0] = b[0]; pos[2] = b[2]; speed -= lost * (speed < 0 ? -1 : 1);
    if (lost > 6) car.spare += lost * (.75f / 60);      /* most of it comes back within a quarter of a second or so */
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
            float b[3] = { pos[0] + s * 14 * k, pos[1] + 11, pos[2] + c * 14 * k }, n[2], deep;
            const int what = touch(b, 9.4f, n, &deep);
            if (!what) continue;
            const float x = b[0], z = b[2];
            walls(b, 9.4f); pos[0] += b[0] - x; pos[2] += b[2] - z;      /* out of all it touches */
            const float vx = sw * car.v, vz = cw * car.v, fast = fabsf(car.v), into = -(vx * n[0] + vz * n[1]);
            if (into <= 0 || fast < .01f) continue;      /* it leaves already */
            const float steep = into / fast, was = into * 60;
            if (!bumped && was > 25) { sound_play(was > 170 ? S_WALL : S_TOUCH, EFFECT, 128); bumps++; }
            if (was > 25) bumped = .5f;
            float tx = vx + n[0] * into, tz = vz + n[1] * into;      /* what goes along it */
            const float away = (n[0] * c - n[1] * s > 0 ? 1 : -1) * k * TURNS * fast * h;
            if (what == 1 && steep < STEEP(fast)) {      /* it slides: 72 parts of 100 of the way, little slower, and turns away from the wall */
                const float bounce = fast < 3 ? into * .5f : 0;
                pos[0] += (n[0] * bounce - tx * .28f) * h; pos[2] += (n[1] * bounce - tz * .28f) * h;
                car.v *= 1 - (fast < 3 ? .028f : .018f) * h; car.rub = 8;
                yaw += fminf(1, asinf(steep) / fmaxf(.001f, fabsf(away))) * away;
                continue;
            }
            const float keep = 1 - .22f * steep * steep, look = fabsf(s * tx + c * tz) / fmaxf(.01f, sqrtf(tx * tx + tz * tz));
            pos[0] += n[0] * into * .25f; pos[2] += n[1] * into * .25f;                  /* it is thrown back a little */
            car.v = (car.v < 0 ? -1 : 1) * sqrtf(tx * tx + tz * tz) * keep * (look + .35f * (1 - look));
            car.slide *= .5f; car.dash = car.kick = 0;
            if (steep > .9f && fast > 2.5f && car.spare < .1f) { car.v = -.22f * into * (vx * s + vz * c < 0 ? -1 : 1); car.spare = .7f * into; }      /* head on it bounces and tries again */
            if (what == 1 && steep < .95f) yaw += away;
        }
        float n[3], y = ground(pos[0], pos[2], pos[1] + 12, n);
        fall -= GRAVITY * h; pos[1] += fall * h;
        if (y < -1e5f) {                                /* nothing below: down into the water, then back to the road */
            flying = 1;
            if (pos[1] < safe[1] - 70) { sound_play(S_SPLASH, EFFECT, 128); sound_later(S_SPLASH2, .2f); memcpy(pos, safe, sizeof pos); yaw = safe[3]; memset(&car, 0, sizeof car); fall = 0; pos[1] += 4; break; }
            continue;
        }
        if (!flying && (since += h / 60) > .5f && walls_free(pos)) { memcpy(safe, pos, sizeof pos); safe[3] = yaw; since = 0; }
        if (pos[1] > y + 3) flying = 1;
        if (pos[1] <= y) {
            if (flying && fall < -1) { sound_play(S_THUD, EFFECT, 128); hop_ = .3f; }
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

