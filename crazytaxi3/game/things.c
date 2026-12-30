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
typedef struct { uint16_t mesh, zero; float foot, side, top; } Model;
typedef struct { uint8_t model, lies, piece[6]; } Kind;
typedef struct { float p[3]; uint8_t kind, angle; uint16_t zero; } Thing;
typedef struct { int on, model, lies, still; float p[3], v[3], a, tilt, spin, way, age; } Flying;
typedef struct { float p[3], v[3], age, last, size; } Puff;
static const Model *model; static const Kind *kind; static Thing *thing; static int things_; static uint8_t *gone;
static Flying fly[FLYING]; static int next_; static Puff puff[PUFFS]; static int next_puff; static float due;
int knocked;

static float rnd(void) { return (rand() & 0x7fff) / 32768.f; }

void things_load(void) {
    uint32_t size, *h = load("THINGS.CTO", &size);
    model = (const Model *)(h + 4); kind = (const Kind *)(model + h[1]); thing = (Thing *)(kind + h[2]); things_ = h[3];
    if (memcmp(h, "CTO1", 4) || 16 + h[1] * sizeof(Model) + h[2] * sizeof(Kind) + h[3] * sizeof(Thing) != size) stop("not things:", "THINGS.CTO");
    if (!(gone = malloc(things_ + 1))) stop("not enough memory for", "things");
}

void things_start(void) {
    memset(gone, 0, things_ + 1); memset(fly, 0, sizeof fly); memset(puff, 0, sizeof puff); knocked = 0; due = 0;
    static int placed_;
    for (int i = 0; !placed_ && i < things_; i++) {     /* onto the ground */
        float y = ground(thing[i].p[0], thing[i].p[2], thing[i].p[1] + 9, NULL);
        if (y > thing[i].p[1] - 9) thing[i].p[1] = y;
    }
    placed_ = 1;
}

/* n of its models leave from p */
static void throw_(int m, int lies, const float *p, float a, float up) {
    Flying *f = &fly[next_]; next_ = (next_ + 1) % FLYING;
    float v = speed * (.75f + rnd() * .5f), way = yaw + slide + (rnd() - .5f) * .9f;
    *f = (Flying){ .on = 1, .model = m, .lies = lies, .p = { p[0], p[1] + model[m].foot + up, p[2] }, .v = { sinf(way) * v, 45 + rnd() * 30 + fabsf(speed) * .18f, cosf(way) * v },
                   .a = a, .way = way, .spin = (4 + rnd() * 8) * (speed < 0 ? -1 : 1) };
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
        if (k->piece[0] == 255) throw_(k->model, k->lies, t->p, t->angle * (float)M_PI / 128, 0);
        else for (int n = 0; n < 6 && k->piece[n] != 255; n++) {
            float p[3] = { t->p[0] + (rnd() - .5f) * m->side, t->p[1], t->p[2] + (rnd() - .5f) * m->side };
            throw_(k->piece[n], 0, p, t->angle * (float)M_PI / 128, n * 5);
        }
        speed *= .96f;
        sound_play(S_KNOCK, fminf(230, 80 + fabsf(speed) * .6f), 128);
    }
    for (int i = 0; i < FLYING; i++) {
        Flying *f = &fly[i]; const Model *m = &model[f->model];
        if (!f->on) continue;
        f->age += dt;
        if (f->still) { if (f->age > 25 || eye_to(f->p) > 1600) f->on = 0; continue; }
        f->v[1] -= 160 * dt; f->tilt += f->spin * dt; f->a += f->spin * .3f * dt;
        for (int k = 0; k < 3; k++) f->p[k] += f->v[k] * dt;
        float lift = fabsf(cosf(f->tilt)) * m->foot + fabsf(sinf(f->tilt)) * m->side, y = ground(f->p[0], f->p[2], f->p[1] + 12, NULL);
        if (y < -1e5f) { if (f->age > 4) f->on = 0; continue; }
        if (f->p[1] > y + lift) continue;
        f->p[1] = y + lift;
        if (f->v[1] < -30) { f->v[1] *= -.4f; f->spin *= .6f; }
        else {                                          /* rolls onto a side and stops */
            f->v[1] = 0; float to = rintf(f->tilt / (float)M_PI_2) * (float)M_PI_2;
            f->tilt += (to - f->tilt) * fminf(1, 10 * dt); f->spin *= 1 - fminf(1, 5 * dt);
        }
        float slow = 1 - fminf(1, 2.2f * dt); f->v[0] *= slow; f->v[2] *= slow;
        if (fabsf(f->v[0]) + fabsf(f->v[2]) + fabsf(f->v[1]) < 4 && fabsf(f->spin) < .3f) { f->still = 1; f->age = 0; }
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

static void show(const Model *m, int lies, const float *p, float a, float tilt, float way) {
    matrix_t o __attribute__((aligned(32)));
    placed(o, p, a);
    if (lies) { float x = o[2][0], z = o[2][2]; o[1][0] = x; o[1][1] = 0; o[1][2] = z; o[2][0] = o[2][2] = 0; o[2][1] = -1; }
    if (tilt != 0) {                                    /* over the axis across the way it flies */
        float s = sinf(tilt), c = cosf(tilt), fx = sinf(way), fz = cosf(way);
        for (int i = 0; i < 3; i++) {
            float along = o[i][0] * fx + o[i][2] * fz, up = o[i][1], a2 = along * c + up * s;
            o[i][1] = up * c - along * s; o[i][0] += (a2 - along) * fx; o[i][2] += (a2 - along) * fz;
        }
    }
    add_model(&things, m->mesh, o, 1.05f);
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
        show(m, k->lies, p, t->angle * (float)M_PI / 128, 0, 0);
        if (d < 450) shade_(p, t->p[1] + .4f, fminf(m->side, 8) * .8f);
    }
    for (int i = 0; i < FLYING; i++) if (fly[i].on) show(&model[fly[i].model], fly[i].lies, fly[i].p, fly[i].a, fly[i].tilt, fly[i].way);
    for (int i = 0; i < PUFFS; i++) if (puff[i].last > 0) {
        float left = 1 - puff[i].age / puff[i].last;
        add_smoke(puff[i].p, puff[i].size, (uint32_t)(left * 85) << 24 | 0xd8d8d4);
    }
}
