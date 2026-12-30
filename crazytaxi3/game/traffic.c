/* Cars on the lanes of the demo, and its plane. (c) 2026 Pascal Papara, GPL v3 */
#include <dc/fmath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#define CARS 14
#define FAR_ 2600.f
typedef struct { uint32_t first; uint16_t points, follow, to[4]; } Lane;
typedef struct { uint8_t bank; uint16_t mesh; float front, wide; uint8_t tinted; } Kind;
typedef struct { int on, lane, next, kind; uint32_t tint; float at, v, want, p[3], a, off[2], push[2], spin, hit, horn, close; } Car;
static const Kind kinds[] = { { 0, 167, 20, 8, 1 }, { 0, 245, 24, 9, 1 }, { 0, 275, 23, 9, 1 }, { 0, 305, 25, 9, 1 }, { 0, 335, 27, 10, 1 }, { 0, 365, 25, 10, 1 }, { 0, 112, 26, 10, 0 }, { 0, 141, 39, 12, 0 },
                              { 0, 193, 30, 11, 0 }, { 0, 219, 42, 10, 0 }, { 1, 58, 48, 18, 0 }, { 1, 39, 64, 18, 0 } };
static const uint32_t paint[] = { 0xffffff, 0xf0e0c0, 0x30303a, 0x30303a, 0x48a060, 0xd8b050, 0xc03028, 0x4060c0, 0xc8ccd4, 0x90b8c8 };
static Bank cars, large; static const Lane *lane; static const int16_t (*point)[3]; static int lanes; static Car car[CARS];

float near_shown; int near_count; static float near_last;

static float rnd(void) { return (rand() & 0x7fff) / 32768.f; }

void lanes_load(void) {
    uint32_t size, *h = load("LANES.CTL", &size);
    lanes = h[1]; lane = (const Lane *)(h + 3); point = (const int16_t (*)[3])(lane + lanes);
    if (memcmp(h, "CTL1", 4) || 12 + lanes * sizeof(Lane) + h[2] * 6 != size || !lanes) stop("not lanes:", "LANES.CTL");
}

void traffic_load(void) {
    bank_load(&cars, "BANK07.CTM", 0); bank_load(&large, "BANK72.CTM", 0);
}
void traffic_free(void) { bank_free(&cars); bank_free(&large); }

static void where(Car *c) {
    const Lane *l = &lane[c->lane];
    int i = (int)c->at; if (i > l->points - 2) i = l->points - 2;
    const int16_t *a = point[l->first + i], *b = a + 3;
    float f = c->at - i, p[3], x = b[0] - a[0], z = b[2] - a[2];
    for (int k = 0; k < 3; k++) p[k] = a[k] + (b[k] - a[k]) * f;
    float w = atan2f(x, z) - c->a; while (w > M_PI) w -= 2 * M_PI; while (w < -M_PI) w += 2 * M_PI;
    c->a += w * .15f;
    c->p[0] = p[0] + c->off[0]; c->p[1] = p[1]; c->p[2] = p[2] + c->off[1];
}

static float step_of(const Car *c) {                    /* how far it is to the next point */
    const Lane *l = &lane[c->lane];
    int i = (int)c->at; if (i > l->points - 2) i = l->points - 2;
    const int16_t *a = point[l->first + i], *b = a + 3;
    float x = b[0] - a[0], y = b[1] - a[1], z = b[2] - a[2];
    return fmaxf(sqrtf(x * x + y * y + z * z), 5);
}

static void enter(Car *c, int begin) {
    for (int n = 0; n < 24; n++) {
        int k = rand() % lanes; const Lane *l = &lane[k];
        int i = rand() % (l->points - 1);
        const int16_t *p = point[l->first + i];
        float x = p[0] - pos[0], z = p[2] - pos[2], d = sqrtf(x * x + z * z), ahead = (x * sinf(yaw) + z * cosf(yaw)) / fmaxf(d, 1);
        if (d > FAR_ - 100 || d < (begin ? 300 : ahead > .5f ? 1800 : 700) || abs(p[1] - (int)pos[1]) > 400) continue;
        int near = 0;
        for (int j = 0; j < CARS; j++) if (car[j].on) near |= hypotf(car[j].p[0] - p[0], car[j].p[2] - p[2]) < 220;
        if (near) continue;
        int kind = rand() % 16; if (kind > 11) kind = rand() % 6;
        *c = (Car){ .on = 1, .lane = k, .kind = kind, .at = i, .want = 110 + rnd() * 90, .tint = kinds[kind].tinted ? paint[rand() % 10] : 0xffffff };
        c->v = c->want; c->a = atan2f(p[3] - p[0], p[5] - p[2]); c->next = l->follow ? l->to[rand() % l->follow] : -1;
        where(c);
        return;
    }
}

void traffic_start(void) { memset(car, 0, sizeof car); for (int i = 0; i < CARS; i++) for (int k = 0; k < 40 && !car[i].on; k++) enter(&car[i], 1); }

/* against the taxi: both are rows of balls */
static void __attribute__((noinline)) meet(Car *c) {
    const float s = sinf(yaw), co = cosf(yaw), cs = sinf(c->a), cc = cosf(c->a), front = kinds[c->kind].front, wide = kinds[c->kind].wide;
    for (int e = -1; e < 2; e++) for (int f = -1; f < 2; f += 2) {
        float g = front - wide, u = pos[0] + s * 17 * f - c->p[0] - cs * g * e, w = pos[2] + co * 17 * f - c->p[2] - cc * g * e, l = sqrtf(u * u + w * w), most = 9 + wide;
        if (l >= most || l < .01f) continue;
        u /= l; w /= l;
        float fast = -(s * speed - cs * c->v) * u - (co * speed - cc * c->v) * w;       /* how fast they meet */
        float heavy = front > 35 ? .25f : 1;
        shove(u * (most - l), w * (most - l), fast > 0 ? fmaxf(.45f, 1 - fast * (heavy < 1 ? .003f : .0012f)) : 1);
        if (fast > 25 && c->hit <= .7f) {
            c->push[0] -= u * fast * .8f * heavy; c->push[1] -= w * fast * .8f * heavy; c->spin = (rnd() - .5f) * fast * .03f * heavy; c->hit = 1.2f;
            sound_at(fast > 180 ? S_CRASH : S_CRASH2, c->p, fminf(255, 90 + fast * .7f));
        }
    }
}

void traffic_step(float dt) {
    near_last -= dt;
    for (int i = 0; i < CARS; i++) {
        Car *c = &car[i];
        if (!c->on) { enter(c, 0); continue; }
        float x = pos[0] - c->p[0], z = pos[2] - c->p[2], d = sqrtf(x * x + z * z), cs = sinf(c->a), cc = cosf(c->a), front = kinds[c->kind].front, wide = kinds[c->kind].wide;
        if (d > FAR_ + 200) { c->on = 0; continue; }
        /* who is in the way? */
        float free_ = 400, along = x * cs + z * cc, side = x * cc - z * cs;
        if (along > 0 && fabsf(side) < wide + 14 && fabsf(pos[1] - c->p[1]) < 25) free_ = along - front - 32;
        if (free_ < 40 && c->horn <= 0) { sound_at(rand() & 1 ? S_HORN : S_HORN2, c->p, 150); c->horn = 4 + rnd() * 5; }
        c->horn -= dt; c->close = fmaxf(0, c->close - dt);
        if (c->hit > .5f) { c->close = 3; near_count = 0; }
        if (fabsf(speed) > 190 && c->close <= 0 && fabsf(along) < 20 && fabsf(side) < wide + 22 && fabsf(pos[1] - c->p[1]) < 20) {
            c->close = 4; near_count = near_last > 0 ? near_count + 1 : 1; near_last = 3; near_shown = 1.8f; printf("CT3 passed closely, %d in a row\n", near_count);
            if (ride.state == RIDES) ride.fare += .5f * near_count;
        }
        for (int j = 0; j < CARS; j++) if (j != i && car[j].on) {
            float u = car[j].p[0] - c->p[0], w = car[j].p[2] - c->p[2], a = u * cs + w * cc, b = u * cc - w * cs;
            if (a > 0 && fabsf(b) < wide + 8 && a - front - kinds[car[j].kind].front < free_ && fabsf(car[j].p[1] - c->p[1]) < 25) {
                if (cosf(car[j].a - c->a) < .3f && i < j) continue;                      /* crossing: one of them goes on */
                free_ = a - front - kinds[car[j].kind].front;
            }
        }
        float want = c->hit > 0 ? 0 : fminf(c->want, fmaxf(0, (free_ - 12) * 1.4f));
        c->v += fmaxf(-300 * dt, fminf(90 * dt, want - c->v));
        c->hit -= dt;
        c->at += c->v * dt / step_of(c);
        if (c->at >= lane[c->lane].points - 1) {
            if (c->next < 0) { c->on = 0; continue; }
            /* across to the next lane, bringing along what lies between */
            float old[2] = { c->p[0], c->p[2] };
            c->lane = c->next; c->at = 0; const Lane *l = &lane[c->lane];
            c->next = l->follow ? l->to[rand() % l->follow] : -1;
            c->off[0] = old[0] - point[l->first][0]; c->off[1] = old[1] - point[l->first][2];
            c->hit = 0;
        }
        for (int k = 0; k < 2; k++) {
            c->off[k] += c->push[k] * dt; c->push[k] *= 1 - fminf(1, 2 * dt);
            if (c->hit <= 0) { float most = (c->v * .75f + 5) * dt, l = hypotf(c->off[0], c->off[1]); if (l > .01f) c->off[k] -= c->off[k] / l * fminf(l, most); }
        }
        c->a += c->spin * dt; c->spin *= 1 - fminf(1, 2 * dt);
        where(c);
        if (d < front + 34 && fabsf(pos[1] - c->p[1]) < 18) meet(c);
    }
}

void traffic_show(void) {
    for (int i = 0; i < CARS; i++) {
        const Car *c = &car[i];
        if (!c->on) continue;
        const Kind *k = &kinds[c->kind];
        matrix_t m __attribute__((aligned(32)));
        placed(m, c->p, c->a);
        const Lane *l = &lane[c->lane];
        int j = (int)c->at; if (j > l->points - 2) j = l->points - 2;
        const int16_t *a = point[l->first + j];
        float up = (a[4] - a[1]) / step_of(c);                                           /* uphill */
        m[2][1] = up; m[1][0] = -up * m[2][0]; m[1][2] = -up * m[2][2];
        add_tinted(k->bank ? &large : &cars, k->mesh, m, 1.05f, c->tint);
        float q[4][3], s = m[2][0], co = m[2][2];
        for (int n = 0; n < 4; n++) {
            float x = (n & 1 ? -k->wide : k->wide) * 1.1f, z = n & 2 ? -k->front : k->front;
            q[n][0] = c->p[0] + co * x + s * z; q[n][1] = c->p[1] + .5f + up * z; q[n][2] = c->p[2] - s * x + co * z;
        }
        add_patch(q, 0xb0000000);
    }
}

/* comes from ahead, low over the road, and leaves over the taxi */
void plane_show(float t) {
    if (t < 0 || t > 6) return;
    float s = sinf(yaw), c = cosf(yaw), d = 1500 - t * 560, x = -70 + t * 60, p[3] = { pos[0] + s * d + c * x, pos[1] + 128 + t * 6, pos[2] + c * d - s * x };
    matrix_t m __attribute__((aligned(32)));
    placed(m, p, yaw + M_PI);
    mat_load(&m); mat_rotate_z(.25f * fsin(t * 1.4f)); mat_store(&m);
    add_model(&large, 0, m, 1.6f);
    mat_load(&m); mat_translate(0, 8, 0); mat_rotate_z(t * 40); mat_translate(0, -8, 0); mat_store(&m);
    add_model(&large, 1, m, 1.6f);
}

#ifdef TOUR
int traffic_beside(void) {
    for (int i = 0; i < CARS; i++) {
        const Car *c = &car[i];
        if (!c->on || c->hit > 0 || c->close > 0 || c->v < 60 || lane[c->lane].points - c->at < 8) continue;
        float s = sinf(c->a), k = cosf(c->a), w = kinds[c->kind].wide + 15, p[3] = { c->p[0] - s * 110 + k * w, c->p[1], c->p[2] - k * 110 - s * w }, y = ground(p[0], p[2], p[1] + 15, NULL);
        if (fabsf(y - c->p[1]) > 12) continue;
        memcpy(pos, p, sizeof pos); pos[1] = y; yaw = c->a; speed = 280; slide = 0;
        return 1;
    }
    return 0;
}
/* for the drive that shows everything: where to steer to along the lanes, moved aside when a car is in the way; again: finds the lane anew */
void lanes_ahead(float far, int again, float *to) {
    static int l_ = -1; static float at;
    if (again || l_ < 0) {
        float best = 1e9f;
        for (int l = 0; l < lanes; l++) for (int i = 0; i < lane[l].points - 1; i++) {
            const int16_t *a = point[lane[l].first + i];
            float d = hypotf(a[0] - pos[0], a[2] - pos[2]) + fabsf(a[1] - pos[1]) * 3;
            if (d < best && cosf(atan2f(a[3] - a[0], a[5] - a[2]) - yaw) > .7f) { best = d; l_ = l; at = i; }
        }
        if (l_ < 0) l_ = 0;
    }
    for (int n = 0; n < 60; n++) {
        const int16_t *a = point[lane[l_].first + (int)at];
        if (hypotf(a[0] - pos[0], a[2] - pos[2]) > far) break;
        if (++at >= lane[l_].points) {
            if (!lane[l_].follow) { at--; break; }
            int best = lane[l_].to[0]; float most = -9;                                  /* as straight on as can be */
            for (int k = 0; k < lane[l_].follow; k++) { const int16_t *b = point[lane[lane[l_].to[k]].first]; float c = cosf(atan2f(b[3] - b[0], b[5] - b[2]) - yaw); if (c > most) { most = c; best = lane[l_].to[k]; } }
            l_ = best; at = 0;
        }
    }
    const int16_t *a = point[lane[l_].first + (int)at];
    float s = sinf(yaw), c = cosf(yaw), aside = 0;
    for (int i = 0; i < CARS; i++) if (car[i].on) {
        float x = car[i].p[0] - pos[0], z = car[i].p[2] - pos[2], along = x * s + z * c, side = x * c - z * s, w = kinds[car[i].kind].wide + 15;
        if (along > -25 && along < 330 && fabsf(side) < w && fabsf(car[i].p[1] - pos[1]) < 30) aside = side > 0 ? side - w : side + w;
    }
    to[0] = a[0]; to[1] = a[1]; to[2] = a[2];
    if (aside != 0) { to[0] = pos[0] + s * far * .7f + c * aside; to[2] = pos[2] + c * far * .7f - s * aside; }
}
/* a place on a lane that leads to g: x, y, z, direction */
int lanes_toward(const float *g, float *out) {
    float best = 0;
    for (int l = 0; l < lanes; l++) for (int i = 0; i < lane[l].points - 1; i++) {
        const int16_t *a = point[lane[l].first + i];
        float x = g[0] - a[0], z = g[2] - a[2], d = hypotf(x, z), t = atan2f(a[3] - a[0], a[5] - a[2]), c = (sinf(t) * x + cosf(t) * z) / (d + 1);
        if (d > 450 && d < 800 && fabsf(g[1] - a[1]) < 25 && c > best) { best = c; out[0] = a[0]; out[1] = a[1]; out[2] = a[2]; out[3] = t; }
    }
    return best > .8f;
}
#endif
