/* What stands in the streets and flies off when hit, and the smoke of the tyres. (c) 2026 Pascal Papara, GPL v3 */
#include <dc/fmath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#define SIGHT 1500.f
#define FLYING 40
#define PUFFS 72
typedef struct { uint16_t mesh, corners; float foot, side, top, turns; int16_t corner[13][3], zero; } Model;
typedef struct { uint8_t model, lies, hit, down, piece[10]; uint16_t zero; } Kind;
typedef struct { float p[3]; uint8_t kind, angle; uint16_t zero; } Thing;
typedef struct { int on, model, still, down; float p[3], v[3], to[3], up[3], w[3], age, calm; } Flying;       /* to, up: where its z and y point; v, w: a step of 1/60 s, as the demo counts */
typedef struct { float p[3], v[3], age, last, size; } Puff;
static const Model *model; static const Kind *kind; static Thing *thing; static int things_; static uint8_t *gone;
static Flying fly[FLYING]; static int next_; static Puff puff[PUFFS]; static int next_puff; static float due, still_;                /* still_: until something that falls may be heard again */
int knocked;

static float rnd(void) { return (rand() & 0x7fff) / 32768.f; }

void things_load(void) {
    uint32_t size, *h = load("THINGS.CTO", &size);
    model = (const Model *)(h + 4); kind = (const Kind *)(model + h[1]); thing = (Thing *)(kind + h[2]); things_ = h[3];
    if (memcmp(h, "CTO3", 4) || 16 + h[1] * sizeof(Model) + h[2] * sizeof(Kind) + h[3] * sizeof(Thing) != size) stop("not things:", "THINGS.CTO");
    if (!(gone = malloc(things_ + 1))) stop("not enough memory for", "things");
}

void things_start(void) {
    memset(gone, 0, things_ + 1); memset(fly, 0, sizeof fly); memset(puff, 0, sizeof puff); knocked = 0; due = still_ = 0;
    static int placed_;
    for (int i = 0; !placed_ && i < things_; i++) {     /* onto the ground */
        float y = ground(thing[i].p[0], thing[i].p[2], thing[i].p[1] + 9, NULL);
        if (y > thing[i].p[1] - 9) thing[i].p[1] = y;
    }
    placed_ = 1;
}

/* m becomes a body of its own at p; the taxi pushes it when it comes to it */
static Flying *loose(int m, int down, int lies, const float *p, float a) {
    Flying *f = &fly[next_]; next_ = (next_ + 1) % FLYING;
    *f = (Flying){ .on = 1, .model = m, .down = down, .p = { p[0], p[1], p[2] }, .to = { sinf(a), 0, cosf(a) }, .up = { 0, 1, 0 } };
    if (lies) { memcpy(f->up, f->to, 12); f->to[0] = f->to[2] = 0; f->to[1] = -1; }
    return f;
}

static void across(const float *a, const float *b, float *o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* a push of j (as a change of speed) along n at r from its middle */
static void push(Flying *f, float turns, const float *r, const float *n, float j) {
    float t[3]; across(r, n, t);
    for (int k = 0; k < 3; k++) { f->v[k] += j * n[k]; f->w[k] += turns * j * t[k]; }
}
static float speed_at(const Flying *f, const float *r, const float *n) { float t[3]; across(f->w, r, t); return dot(f->v, n) + dot(t, n); }
static float gives(float turns, const float *r, const float *n) { float t[3]; across(r, n, t); return 1 + turns * dot(t, t); }

/* one step: laws, bodies and numbers as measured at the running demo */
static void body_step(Flying *f, float h) {
    const Model *m = &model[f->model];
    f->v[1] -= h / 6;
    for (int k = 0; k < 3; k++) { f->v[k] *= 1 - .02f * h; f->w[k] *= 1 - .04f * h; f->p[k] += f->v[k] * h; }
    float d[3];
    across(f->w, f->to, d); for (int k = 0; k < 3; k++) f->to[k] += d[k] * h;
    across(f->w, f->up, d); for (int k = 0; k < 3; k++) f->up[k] += d[k] * h;
    float l = 1 / sqrtf(fmaxf(dot(f->to, f->to), 1e-6f)); for (int k = 0; k < 3; k++) f->to[k] *= l;
    l = dot(f->to, f->up); for (int k = 0; k < 3; k++) f->up[k] -= f->to[k] * l;
    l = 1 / sqrtf(fmaxf(dot(f->up, f->up), 1e-6f)); for (int k = 0; k < 3; k++) f->up[k] *= l;
    rebound(f->p, 5, f->v);
    /* the taxi: 1.75 times as fast as they meet, light or heavy */
    const float s = sinf(yaw), c = cosf(yaw), x = f->p[0] - pos[0], z = f->p[2] - pos[2], wide = fminf(m->side, 9) * .8f;
    const float along = x * s + z * c, side = x * c - z * s, in = 23 + wide - fabsf(along), out = 9 + wide - fabsf(side);
    if (in > 0 && out > 0 && f->p[1] - m->foot < pos[1] + 15 && f->p[1] + m->top > pos[1]) {
        float n[3] = { 0, 0, 0 }, way = speed / 60, deep;
        if (in < out + 8) { deep = in; n[0] = along > 0 ? s : -s; n[2] = along > 0 ? c : -c; } else { deep = out; n[0] = side > 0 ? c : -c; n[2] = side > 0 ? -s : s; }
        float meets = (sinf(yaw + slide) * n[0] + cosf(yaw + slide) * n[2]) * way - dot(f->v, n), r[3] = { 0, fmaxf(-.6f * m->foot, fminf(.6f * m->top, pos[1] + 7.5f - f->p[1])), 0 };
        for (int k = 0; k < 3; k++) f->p[k] += n[k] * deep;
        if (meets > 0) { push(f, m->turns, r, n, 1.75f * meets); f->calm = 0; f->still = 0; }
    }
    /* its corners on the ground */
    float y = ground(f->p[0], f->p[2], f->p[1] + 12, NULL), low = 0, hard = 0, sideways[3], up[3] = { 0, 1, 0 };
    if (y < -1e5f) { if (f->age > 4) f->on = 0; return; }
    if (f->p[1] - y > 30) return;
    across(f->up, f->to, sideways);
    for (int i = 0; i < m->corners; i++) {
        float r[3];
        for (int k = 0; k < 3; k++) r[k] = (sideways[k] * m->corner[i][0] + f->up[k] * m->corner[i][1] + f->to[k] * m->corner[i][2]) * .1f;
        float deep = y - f->p[1] - r[1], v = speed_at(f, r, up);
        if (deep <= 0) continue;
        if (deep > low) low = deep;
        if (v >= 0) continue;
        hard = fmaxf(hard, -v);
        float j = -v * (v < -.4f ? 1.3f : 1) / gives(m->turns, r, up);
        push(f, m->turns, r, up, j);
        float q[3]; across(f->w, r, q); q[0] += f->v[0]; q[1] = 0; q[2] += f->v[2];
        float fast = sqrtf(dot(q, q)); if (fast < 1e-4f) continue;
        for (int k = 0; k < 3; k++) q[k] /= fast;
        push(f, m->turns, r, q, -fminf(.6f * j, fast / gives(m->turns, r, q)));
    }
    f->p[1] += low;
    if (hard > 1 && f->age > .25f && still_ <= 0) { sound_at(S_KNOCK + f->down, f->p, EFFECT); still_ = .4f; }
    f->calm = low > 0 && dot(f->v, f->v) < .06f && dot(f->w, f->w) < .0006f ? f->calm + h : 0;
    if (f->calm > 20) { f->still = 1; f->age = 0; }
}

static void smoke(const float *p, float x, float z, float size, float last) {
    Puff *q = &puff[next_puff]; next_puff = (next_puff + 1) % PUFFS;
    float s = sinf(yaw), c = cosf(yaw);
    *q = (Puff){ .p = { p[0] + c * x + s * z, p[1] + 1.5f, p[2] - s * x + c * z }, .v = { (rnd() - .5f) * 18 + sinf(yaw + slide) * speed * .25f, 5 + rnd() * 7, (rnd() - .5f) * 18 + cosf(yaw + slide) * speed * .25f }, .last = last, .size = size };
}

void things_step(float dt, float gas, float brake) {
    const float s = sinf(yaw), c = cosf(yaw);
    for (int i = 0; i < things_; i++) {
        Thing *t = &thing[i];
        const Kind *k = &kind[t->kind]; const Model *m = &model[k->model];
        float x = t->p[0] - pos[0], z = t->p[2] - pos[2];
        if (gone[i]) { if (x * x + z * z > 2600.f * 2600) gone[i] = 0; continue; }                 /* tidied up when nobody looks */
        if (fabsf(x) > 60 || fabsf(z) > 60 || pos[1] > t->p[1] + m->foot + m->top || pos[1] < t->p[1] - 25) continue;
        float along = x * s + z * c, side = x * c - z * s, wide = fminf(m->side, 9);
        if (fabsf(along) > 23 + wide * .8f || fabsf(side) > 9 + wide * .8f || fabsf(speed) < 8) continue;
        gone[i] = 1; knocked++;
        const float a = t->angle * (float)M_PI / 128, at[3] = { t->p[0], t->p[1] + m->foot, t->p[2] };
        if (k->piece[0] == 255) loose(k->model, k->down, k->lies, at, a);
        else for (int n = 0, many = k->piece[1] == k->piece[0]; n < 10 && k->piece[n] != 255; n++) {
            const Model *q = &model[k->piece[n]];       /* eight or four or six of the same: beside and above each other; else each in the middle or on its foot */
            float p[3] = { at[0], fmaxf(at[1], t->p[1] + q->foot), at[2] };
            if (many) { p[0] += (n & 1 ? 5 : -5); p[2] += (n & 2 ? 5 : -5); p[1] = t->p[1] + q->foot + (n & 4 ? 10 : 0); }
            else if (q->foot < m->foot * .6f && n == 0) p[1] = t->p[1] + q->foot;
            loose(k->piece[n], k->down, 0, p, a);
        }
        speed -= fminf(fabsf(speed), 27) * (speed < 0 ? -1 : 1);                      /* .45 units a step, however fast */
        sound_play(S_KNOCK + k->hit, EFFECT, 128);
    }
    still_ -= dt;
    int steps = (int)ceilf(dt * 60 - .02f); if (steps < 1) steps = 1;
    const float h = dt * 60 / steps;
    for (int i = 0; i < FLYING; i++) {
        Flying *f = &fly[i];
        if (!f->on) continue;
        f->age += dt;
        if (f->still) {                                 /* lies there until the taxi comes again */
            if (f->age > 25 || eye_to(f->p) > 1600) f->on = 0;
            if (fabsf(f->p[0] - pos[0]) > 40 || fabsf(f->p[2] - pos[2]) > 40 || fabsf(speed) < 8) continue;
        }
        if (f->age > 12 && !f->still) { f->still = 1; f->age = 0; }
        for (int k = 0; k < steps && f->on; k++) body_step(f, h);
    }
    /* the rear tyres: when they spin, skid or are held; in the demo at every start and stop */
    int hot = !flying && ((gas > .5f && fabsf(speed) < 110) || (brake > .5f && fabsf(speed) > 25) || dashing || (drifting && fabsf(speed) > 60));
    due = hot ? due + dt : 0;
    while (due > .045f) { due -= .045f; for (int k = -1; k < 2; k += 2) smoke(pos, 9 * k, -17, 4.5f, .6f + rnd() * .5f); }
    for (int i = 0; i < PUFFS; i++) if (puff[i].last > 0) {
        Puff *q = &puff[i];
        q->age += dt; if (q->age > q->last) { q->last = 0; continue; }
        for (int k = 0; k < 3; k++) q->p[k] += q->v[k] * dt;
        q->size += 9 * dt;
    }
}

static void show(const Model *m, int lies, const float *p, float a) {
    matrix_t o __attribute__((aligned(32)));
    placed(o, p, a);
    if (lies) { float x = o[2][0], z = o[2][2]; o[1][0] = x; o[1][1] = 0; o[1][2] = z; o[2][0] = o[2][2] = 0; o[2][1] = -1; }
    add_model(&things, m->mesh, o, 1.05f);
}

static void show_loose(const Flying *f) {
    matrix_t o __attribute__((aligned(32)));
    placed(o, f->p, 0);
    for (int k = 0; k < 3; k++) { o[1][k] = f->up[k]; o[2][k] = f->to[k]; }
    across(f->up, f->to, o[0]);
    add_model(&things, model[f->model].mesh, o, 1.05f);
}

static void shade_(const float *p, float y, float r) {
    float q[4][3] = { { p[0] - r, y, p[2] - r }, { p[0] + r, y, p[2] - r }, { p[0] - r, y, p[2] + r }, { p[0] + r, y, p[2] + r } };
    add_patch(q, 0x70000000);
}

void things_show(void) {
    for (int i = 0; i < things_; i++) {
        const Thing *t = &thing[i];
        if (gone[i] || fabsf(t->p[0] - pos[0]) > SIGHT || fabsf(t->p[2] - pos[2]) > SIGHT) continue;
        const Kind *k = &kind[t->kind]; const Model *m = &model[k->model];
        float p[3] = { t->p[0], t->p[1] + m->foot, t->p[2] }, d = eye_to(p);
        if (d > SIGHT) continue;
        show(m, k->lies, p, t->angle * (float)M_PI / 128);
        if (d < 450) shade_(p, t->p[1] + .4f, fminf(m->side, 8) * .8f);
    }
    for (int i = 0; i < FLYING; i++) if (fly[i].on) show_loose(&fly[i]);
    for (int i = 0; i < PUFFS; i++) if (puff[i].last > 0) {
        float left = 1 - puff[i].age / puff[i].last;
        add_smoke(puff[i].p, puff[i].size, (uint32_t)(left * 85) << 24 | 0xd8d8d4);
    }
}
