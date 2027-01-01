/* New York to look at from above, to walk and to drive in: newyork/town.py made it out of the city's own maps, convert/cast.py brings cars, people and trees.
   It begins with a flight over Manhattan that ends in the street. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "noise.h"
#include "town.h"
#include "view.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
#define PI 3.14159265f
#define DATA(n) extern const uint8_t n[]; __asm__(".section .rodata\n.align 5\n.global _" #n "\n_" #n ":\n.incbin \"" #n ".bin\"\n.previous\n")
DATA(font);
enum { MOVING = 22, PARKED = 14, CARS = MOVING + PARKED, CROWD = 18, SIGNALS = 10, LAMPS_ = 26, KINDS = 12, SHOWN = 9, WOOD = 44, POINTS = 72 };       /* so many are on the way; of the people only the nearest are drawn */
enum { FLIGHT, WALK, DRIVE, DRONE };

typedef struct { uint16_t first; int16_t paint; float half[2], high, wheel, hub[4][3]; } Kind;      /* first: body near, body far with wheels, left wheel, right wheel */
typedef struct { float p[POINTS][3], at[POINTS], stop, course; int n, light, side; uint32_t node, from; } Route;      /* where somebody goes: points and how far they are from the first; the line to stop at, and the crossing behind it */
typedef struct { int kind; uint32_t colour; Route r; float s, v, at[3], yaw, rolled, steer, tilt, lean, waits, wish; float m[5][3][4]; const uint32_t *use[3]; uint32_t own[4][16]; int auto_, there; uint32_t spot; } Car;      /* spot: where it is parked, or 0 */
typedef struct { Route r; float s, pause, fast; int there; } Walker;
typedef struct { const char *name; float x, y, turn; } Spot;
static const Spot spots[] = { { "Times Square", 100, 70 }, { "Empire State Building", 190, 1090 }, { "Central Park", 560, -1180 }, { "Brooklyn Bridge", -1010, 5560 }, { "Wall Street", -2090, 5660 }, { "Greenwich Village", -1290, 2950 }, { "Harlem", 3050, -5980 }, { "Yankee Stadium", 5030, -7750 }, { "Coney Island", 500, 20300 }, { "Flushing, Queens", 13050, -190 }, { "St. George, Staten Island", -7300, 12650 }, { "Freiheitsstatue", -4762, 7624, -2.44f } };
enum { SPOTS = sizeof spots / sizeof *spots };

static Scene s; static Kind kind[KINDS]; static int nkinds, ncolours, nwood; static uint32_t colours[16]; static struct { uint32_t first; float high; } wood[4];
static Car car[CARS]; static int ncars = CARS; static Person who[CROWD + 1], shown[SHOWN]; static Walker walker[CROWD + 1]; static Placed *spare; static int mode, mine = -1, bonnet, menu = -1, chosen;
static float eye_[3], look_[3], yaw, pitch, gaze, hour = 15.5f, clock_, fade = 1, hint, moved[2]; static const char *tell = ""; static Shade shade[CARS]; static char line[96]; static float trunk[WOOD][3][4];

static void fatal(const char *e) { printf("[pr] error: %s\n", e); vid_set_mode(DM_640x480, PM_RGB565); vid_clear(60, 0, 0); bfont_draw_str(vram_s + 640 * 200 + 40, 640, 1, e); for (;;) thd_sleep(100); }
#include "tail.h"
#include "motor.h"
static float within(float a) { return a - 2 * PI * floorf((a + PI) / (2 * PI)); }
static float clamp(float a, float lo, float hi) { return a < lo ? lo : a > hi ? hi : a; }
static float chance(void) { return rand() / (RAND_MAX + 1.f); }
static float far2(const float *a, const float *b) { float x = a[0] - b[0], y = a[1] - b[1]; return x * x + y * y; }
static uint8_t *load(const char *name, size_t *size) { file_t f = fs_open(name, O_RDONLY); if (f < 0) return NULL; *size = fs_total(f); uint8_t *b = memalign(32, *size + 32); if (!b || fs_read(f, b, *size) != (ssize_t)*size) fatal("a file on the disc is not readable"); fs_close(f); return b; }
static void cast(const uint8_t *f, size_t size) {
    const uint32_t *h = (const uint32_t *)f; if (size < 16 || memcmp(f, "PRT2", 4)) fatal("nobody to play on the disc"); nkinds = h[1]; ncolours = h[2]; nwood = h[3]; if (!nkinds || nkinds > KINDS || ncolours > 16 || nwood > 4) fatal("too many kinds of cars"); f += 16;
    memcpy(kind, f, nkinds * sizeof *kind); f += nkinds * sizeof *kind; memcpy(colours, f, 4 * ncolours); f += 4 * ncolours; memcpy(wood, f, 8 * nwood);
}

/* ---- ways through the streets */
static void along(const Route *r, float s_, float *o) { int i = 0; while (i + 2 < r->n && r->at[i + 1] < s_) i++; float l = r->at[i + 1] - r->at[i], k = l > 0 ? (s_ - r->at[i]) / l : 0; for (int j = 0; j < 3; j++) o[j] = r->p[i][j] + (r->p[i + 1][j] - r->p[i][j]) * k; }
static void onto(Route *r, float x, float y, float z) { if (r->n >= POINTS) return; int i = r->n; if (i) { float a = x - r->p[i - 1][0], b = y - r->p[i - 1][1], l = sqrtf(a * a + b * b); if (l < 5) return; r->at[i] = r->at[i - 1] + l; } else r->at[0] = 0; r->p[i][0] = x; r->p[i][1] = y; r->p[i][2] = z; r->n++; }
/* One street as the next piece of a way. back: from b to a. side: how far from its middle, to the right. Where streets meet, cars leave the crossing free and go around its corner */
static void street(Route *r, int sq, int k, int back, float side, int car_) {
    const Street *q; const int16_t (*w)[3]; float x0, y0; if (k >= town_streets(sq, &q, &w, &x0, &y0)) return; q += k; w += q->first; int n = q->n; float long_ = 0; if (n > 40) n = 40;
    for (int i = 0; i + 1 < n; i++) { float a = w[i + 1][0] - w[i][0], b = w[i + 1][1] - w[i][1]; long_ += 2 * sqrtf(a * a + b * b); }
    float cut[2] = { q->way & (back ? 32 : 16) ? 950 : 0, q->way & (back ? 16 : 32) ? 1250 : 0 }; if (!car_) cut[0] = cut[0] ? 700 : 0, cut[1] = cut[1] ? 700 : 0; if (cut[0] + cut[1] > long_ * .8f) { float e = long_ * .8f / (cut[0] + cut[1]); cut[0] *= e; cut[1] *= e; }
    float done = 0, last[2] = { 0, 0 }, a_[2] = { 0, 0 }; int had = r->n, first = 1; if (had > 1) { const float *u = r->p[had - 1], *v = r->p[had - 2]; float l = sqrtf(far2(u, v)) + .01f; last[0] = (u[0] - v[0]) / l; last[1] = (u[1] - v[1]) / l; a_[0] = u[0]; a_[1] = u[1]; }
    for (int i = 0; i + 1 < n; i++) {
        const int16_t *a = w[back ? n - 1 - i : i], *b = w[back ? n - 2 - i : i + 1]; float dx = 2 * (b[0] - a[0]), dy = 2 * (b[1] - a[1]), l = sqrtf(dx * dx + dy * dy); if (l < 1) continue; float from = clamp(cut[0] - done, 0, l), to = clamp(long_ - cut[1] - done, 0, l); done += l; if (to - from < 1 && !(first && i + 2 == n)) continue; dx /= l; dy /= l;
        for (int e = first ? 0 : 1; e < 2; e++) { float f = e ? to : from, x = x0 + 2 * a[0] + dx * f - dy * side, y = y0 + 2 * a[1] + dy * f + dx * side, z = 2 * (a[2] + (b[2] - a[2]) * f / l);
            if (!e && had > 1) { float gap = sqrtf((x - a_[0]) * (x - a_[0]) + (y - a_[1]) * (y - a_[1])) * .45f; if (gap > 60 && car_) for (int t = 1; t < 5; t++) { float g = t / 5.f, h = 1 - g, k0 = h * h * h, k1 = 3 * h * h * g, k2 = 3 * h * g * g, k3 = g * g * g; onto(r, k0 * a_[0] + k1 * (a_[0] + last[0] * gap) + k2 * (x - dx * gap) + k3 * x, k0 * a_[1] + k1 * (a_[1] + last[1] * gap) + k2 * (y - dy * gap) + k3 * y, r->p[had - 1][2] * h + z * g); } }
            onto(r, x, y, z); }
        first = 0; r->course = atan2f(dy, dx);
    }
    r->stop = r->at[r->n - 1]; r->node = back ? q->a : q->b; r->from = back ? q->b : q->a; r->light = (q->way & (back ? 16 : 32)) != 0;
}
static float lane_of(const Street *q, int lane) { int n = q->lanes < 1 ? 1 : q->lanes; if (q->way & 3) return (lane % n - (n - 1) * .5f) * 320; n = (n + 1) / 2; return q->lanes < 2 ? q->wide * .22f : (lane % n + .5f) * 320; }
static int follow(Route *r, int car_, int lane) {        /* goes on behind the next crossing, seldom back to where one came from */
    struct { short sq, k, back; float w; } o[16]; int n = 0; float all = 0; float x0, y0; const Street *q; const int16_t (*w)[3];
    for (int i = 0; i < town_squares() && n < 16; i++) { int m = town_streets(i, &q, &w, &x0, &y0); for (int k = 0; k < m && n < 16; k++) for (int b = 0; b < 2; b++) {
        if ((b ? q[k].b : q[k].a) != r->node || n >= 16 || (car_ && (q[k].way & 3) == (b ? 1 : 2)) || (q[k].way & 3) == 3 || q[k].way & 8 || (!car_ && q[k].way & 4)) continue; const int16_t (*v)[3] = w + q[k].first; int e = q[k].n; const int16_t *u = v[b ? e - 1 : 0], *t = v[b ? e - 2 : 1]; float turn = fabsf(within(atan2f(t[1] - u[1], t[0] - u[0]) - r->course));
        float g = (b ? q[k].a : q[k].b) == r->from || turn > 2.7f ? .001f : turn < .6f ? 3 : 1; o[n].sq = i; o[n].k = k; o[n].back = b; all += o[n++].w = g; } }
    if (!n) return 0; float c = chance() * all; int i = 0; while (i + 1 < n && (c -= o[i].w) > 0) i++; town_streets(o[i].sq, &q, &w, &x0, &y0); q += o[i].k; street(r, o[i].sq, o[i].k, o[i].back, car_ ? lane_of(q, lane) : r->side * (q->wide * .5f + 230), car_); return 1;
}
static float shorten(Route *r, float s_) { int k = 0; while (k + 2 < r->n && r->at[k + 1] < s_ - 900) k++; if (k < 8) return 0; float o = r->at[k]; memmove(r->p, r->p[k], (r->n - k) * 12); for (int i = k; i < r->n; i++) r->at[i - k] = r->at[i] - o; r->n -= k; r->stop -= o; return o; }
static int green(uint32_t node, float course) { float t = fmodf(clock_ + (node * 2654435761u >> 20) * .01f, 24); int across = fabsf(sinf(course - .506f)) > .7f; return across ? t < 9.5f : t > 12 && t < 21.5f; }       /* the streets of Manhattan are turned by 29 degrees */
static int anywhere(Route *r, float least, float most, int car_, int lane, float *s_) {      /* begins somewhere so far from the eye */
    const Street *q; const int16_t (*w)[3]; float x0, y0; for (int t = 0; t < 40; t++) {
        int i = rand() % town_squares(), n = town_streets(i, &q, &w, &x0, &y0); if (!n) continue; int k = rand() % n; q += k; if (q->way & 8 || (q->way & 3) == 3 || (!car_ && (q->way & 4 || q->wide > 2600))) continue; const int16_t *m = w[q->first + q->n / 2]; float p[2] = { x0 + 2 * m[0], y0 + 2 * m[1] }, d = far2(p, eye_); if (d < least * least || d > most * most) continue;
        int back = (q->way & 3) == 2 || (!(q->way & 3) && rand() & 1); if (!car_) back = rand() & 1; memset(r, 0, sizeof *r); r->side = rand() & 1 ? 1 : -1; street(r, i, k, back, car_ ? lane_of(q, lane) : r->side * (q->wide * .5f + 230), car_); if (r->n < 2) continue; *s_ = chance() * r->at[r->n - 1] * .8f; return 1;
    }
    return 0;
}

/* ---- cars */
static float ground(float x, float y, float z) { float g = town_ground(x, y, z + 130); return g < -1e8f ? z : g; }
static void stands(Car *c, float dt) {                   /* height and slope from the ground below the axles */
    const Kind *k = &kind[c->kind]; float a = cosf(c->yaw), b = sinf(c->yaw), f = ground(c->at[0] + a * k->hub[0][0], c->at[1] + b * k->hub[0][0], c->at[2]), r = ground(c->at[0] + a * k->hub[2][0], c->at[1] + b * k->hub[2][0], c->at[2]), q = clamp(dt * 9, 0, 1);
    c->at[2] += ((f + r) / 2 - c->at[2]) * q; c->tilt += ((f - r) / (k->hub[0][0] - k->hub[2][0]) - c->tilt) * q; c->rolled = within(c->rolled + c->v * dt / k->wheel);
}
static void show(Car *c, int i) {
    const Kind *k = &kind[c->kind]; float a = cosf(c->yaw), b = sinf(c->yaw), d = sqrtf(far2(c->at, eye_)), t = c->tilt, l = c->lean; Placed *p = &spare[i * 5]; int far = i != mine && d > 1300;
    float (*m)[4] = c->m[0]; const float fwd[3] = { a, b, t }, side[3] = { -b, a, l }, up[3] = { -a * t + b * l, -b * t - a * l, 1 }; for (int j = 0; j < 3; j++) { m[j][0] = fwd[j]; m[j][1] = side[j]; m[j][2] = up[j]; m[j][3] = c->at[j]; }
    for (int w = 0; w < 5; w++, p++) {
        const Placed *from = &s.placed[k->first + (w ? 2 + ((w - 1) & 1) : far)]; if (w && far) { p->seen = -1; continue; }
        float keep[3]; *p = *from; p->model = 0; p->of = 0; p->close = NULL; p->more = 0; p->m = (const float (*)[4])c->m[w]; p->seen = w ? 3200 : 30000;
        if (w) {
            float (*q)[4] = c->m[w]; float e = cosf(c->rolled), g = sinf(c->rolled), h = w < 3 ? c->steer : 0, hc = cosf(h), hs = sinf(h); const float *hub = k->hub[w - 1];
            const float r[3][3] = { { hc * e, -hs, hc * g }, { hs * e, hc, hs * g }, { -g, 0, e } };
            for (int j = 0; j < 3; j++) { for (int n = 0; n < 3; n++) q[j][n] = m[j][0] * r[0][n] + m[j][1] * r[1][n] + m[j][2] * r[2][n]; q[j][3] = m[j][0] * hub[0] + m[j][1] * hub[1] + m[j][2] * hub[2] + m[j][3]; }
        } else for (int v = 0; v < 3; v++) { if (far) { uint32_t n = from->nuse[v]; for (uint32_t u = 0; u < n && u < 16; u++) c->own[v][u] = (int)from->use[v][u] == k->paint ? c->colour : from->use[v][u]; } p->use[v] = c->own[v]; }
        const Mesh *me = &s.mesh[p->mesh[0]]; for (int j = 0; j < 3; j++) keep[j] = p->m[j][0] * me->middle[0] + p->m[j][1] * me->middle[1] + p->m[j][2] * me->middle[2] + p->m[j][3]; memcpy(p->middle, keep, 12); p->reach = me->reach;
    }
    if (!far) { const Placed *from = &s.placed[k->first]; for (int v = 0; v < 3; v++) for (uint32_t u = 0; u < from->nuse[v] && u < 16; u++) c->own[v][u] = (int)from->use[v][u] == k->paint ? c->colour : from->use[v][u]; }
    shade[i] = (Shade){ { c->at[0], c->at[1], c->at[2] + 2 }, c->yaw, k->half[0], k->half[1] };
}
static float ahead(const Car *c, int self, float most, float *speed) {    /* how far it is to what is in the way */
    const float mine_ = kind[c->kind].half[0], a = cosf(c->yaw), b = sinf(c->yaw); float best = most; *speed = 0;
    for (int k = 0; k < ncars; k++) {
        const Car *o = &car[k]; if (k == self || !o->there || fabsf(o->at[2] - c->at[2]) > 300) continue; float x = o->at[0] - c->at[0], y = o->at[1] - c->at[1], f = x * a + y * b, g = -x * b + y * a, same = cosf(o->yaw - c->yaw); if (f < 0 || f > 3000 || fabsf(g) > (same > .5f ? 130 : same < -.5f ? 110 : 190 + f * .05f) || (same < .5f && f > 1300)) continue;
        float d = f - mine_ - (fabsf(same) > .5f ? kind[o->kind].half[0] : kind[o->kind].half[1]); if (same < .5f && fabsf(same) < .5f && k > self && o->v > 50 && d > 100) continue; if (d < best) { best = d; *speed = same > .5f && o->v > 0 ? o->v : 0; }
    }
    for (int k = mode == DRIVE; k <= CROWD; k++) { const float *p = who[k].at; float x = p[0] - c->at[0], y = p[1] - c->at[1], f = x * a + y * b, g = -x * b + y * a; if (f > 0 && f < 1400 && fabsf(g) < 140 && fabsf(p[2] - c->at[2]) < 200 && f - mine_ - 60 < best) { best = f - mine_ - 60; *speed = 0; } }
    return best;
}
static void appear(Car *c, int i, float least, float most) {
    int k = c->kind; if (!anywhere(&c->r, least, most, 1, i, &c->s)) { c->there = 0; return; } c->there = 1; c->auto_ = 1; c->wish = 900 + chance() * 450; c->v = c->wish * .6f; c->steer = c->lean = c->tilt = c->waits = 0; along(&c->r, c->s, c->at); (void)k;
    for (int j = 0; j < ncars; j++) if (j != i && car[j].there && far2(car[j].at, c->at) < 750 * 750) { c->there = 0; return; } float q[3]; along(&c->r, c->s + 100, q); c->yaw = atan2f(q[1] - c->at[1], q[0] - c->at[0]); c->at[2] = ground(c->at[0], c->at[1], c->at[2] + 100);
}
static void drives(Car *c, int i, float dt) {
    Route *r = &c->r; float other, room = ahead(c, i, 3000, &other), end = r->stop - c->s - kind[c->kind].half[0], want = c->wish; c->waits = c->v < 15 ? c->waits + dt : 0; if (c->waits > 45 || far2(c->at, eye_) > 22000.f * 22000) { c->there = 0; return; }
    if (c->s > r->stop - 2500 && r->at[r->n - 1] <= r->stop + 1) { float keep = r->stop, course = r->course; uint32_t node = r->node; int light = r->light; if (!follow(r, 1, i)) { if (end < 300) { c->there = 0; return; } } else { c->use[0] = NULL; c->own[3][0] = node; c->own[3][1] = light; memcpy(&c->own[3][2], &course, 4); memcpy(&c->own[3][3], &keep, 4); } }
    float hold, course; memcpy(&hold, &c->own[3][3], 4); memcpy(&course, &c->own[3][2], 4); if (r->at[r->n - 1] > hold + 1 && hold > 0 && c->s < hold) { float e = hold - c->s - kind[c->kind].half[0]; if (c->own[3][1] && e > -80 && e < 2600 && !green(c->own[3][0], course) && e < room) { room = e > 0 ? e : 0; other = 0; } }
    float p[3], q[3]; along(r, c->s + 250 + c->v * .9f, p); along(r, c->s + 600 + c->v * .9f, q); float bend = fabsf(within(atan2f(q[1] - p[1], q[0] - p[0]) - c->yaw)); want *= bend > .25f ? clamp(1.15f - bend * .7f, .38f, 1) : 1;
    float keep = 200 + c->v * .9f + c->v * (c->v - other) / 1100, k = c->v / want, a = 320 * (1 - k * k * k - (keep > 0 ? keep * keep : 0) / ((room + 1) * (room + 1))); c->v = clamp(c->v + clamp(a, -1100, 320) * dt, 0, 2000); if (room < 90) c->v = 0;
    c->s += c->v * dt; float b = kind[c->kind].hub[0][0], f[3], g[3]; along(r, c->s + b, f); along(r, c->s > b ? c->s - b : 0, g); float to = atan2f(f[1] - g[1], f[0] - g[0]), turn = within(to - c->yaw); c->at[0] = (f[0] + g[0]) / 2; c->at[1] = (f[1] + g[1]) / 2; if (fabsf(f[2] - c->at[2]) > 200) c->at[2] = f[2]; c->yaw = to; c->steer += (clamp(c->v > 30 ? turn / dt * 2 * b / c->v : 0, -.6f, .6f) - c->steer) * clamp(dt * 6, 0, 1); stands(c, dt);
    if (r->n > 40 || c->s > 20000) { float o = shorten(r, c->s); c->s -= o; hold -= o; memcpy(&c->own[3][3], &hold, 4); }
}
static int fits(const Car *c, float x, float y, float a, int *who_) {       /* is there room for a car? */
    const Kind *k = &kind[c->kind]; *who_ = -1; for (int i = 0; i < 9; i++) { if (i == 4) continue; float u = k->half[0] * (i / 3 - 1) * .95f, v = k->half[1] * (i % 3 - 1) * .9f; if (town_solid(x + cosf(a) * u - sinf(a) * v, y + sinf(a) * u + cosf(a) * v, c->at[2] + 60)) return 0; }
    for (int i = 0; i < ncars; i++) { const Car *o = &car[i]; if (o == c || !o->there || far2(o->at, c->at) > 900 * 900 || fabsf(o->at[2] - c->at[2]) > 250) continue; for (int m = -1; m < 2; m++) for (int n = -1; n < 2; n++) { float p[2] = { x + cosf(a) * k->half[0] * .62f * m, y + sinf(a) * k->half[0] * .62f * m }, q[2] = { o->at[0] + cosf(o->yaw) * kind[o->kind].half[0] * .62f * n, o->at[1] + sinf(o->yaw) * kind[o->kind].half[0] * .62f * n }; if (far2(p, q) < 175 * 175) { *who_ = i; return 0; } } }
    return 1;
}
static void driven(Car *c, float gas, float brake, float turn, float dt) {
    const Kind *k = &kind[c->kind]; float base = k->hub[0][0] - k->hub[2][0], most = .58f / (1 + fabsf(c->v) * .0011f), before = c->v; c->steer += (turn * most - c->steer) * clamp(dt * 7, 0, 1);
    float a = gas * 760 * (1 - clamp(c->v / 4200, 0, 1)) - brake * (c->v > 20 ? 1500 : 420) - c->v * .12f - (c->v > 0 ? 1 : -1) * clamp(fabsf(c->v) * 2, 0, 45); c->v = clamp(c->v + a * dt, -650, 4200);
    float w = c->v * tanf(c->steer) / base, to = within(c->yaw + w * dt), x = c->at[0] + cosf(c->yaw) * c->v * dt, y = c->at[1] + sinf(c->yaw) * c->v * dt; int hit;
    if (fits(c, x, y, to, &hit)) { c->at[0] = x; c->at[1] = y; c->yaw = to; } else { if (hit >= 0) car[hit].v *= .3f; if (fabsf(c->v) > 250) noise_effect("Treffer"); c->v *= -.25f; if (fabsf(c->v) < 60) c->v = before > 0 ? -60 : 60; }
    c->lean += (clamp(w * c->v * -.00003f, -.05f, .05f) - c->lean) * clamp(dt * 5, 0, 1); stands(c, dt);
}
static void traffic(float dt) {
    static int fresh_ = 60; static float later; later -= dt; for (int i = 0; i < ncars; i++) {
        Car *c = &car[i]; if (i == mine) { show(c, i); continue; } if (i >= MOVING) { if (c->there && !c->spot && far2(c->at, eye_) > 12000.f * 12000) c->there = 0; } else if (!c->there) { if (fresh_ > 0) appear(c, i, 800, 13000); else if (later < 0) { appear(c, i, 9000, 19000); later = .1f; } } else if (c->auto_) drives(c, i, dt); else { stands(c, dt); if (far2(c->at, eye_) > 12000.f * 12000) c->there = 0; }
        if (c->there) show(c, i); else { for (int k = 0; k < 5; k++) spare[i * 5 + k].seen = -1; shade[i].half[0] = shade[i].half[1] = 0; }
    }
    if (fresh_ > 0 && town_waits() < 40) fresh_--;
}

/* Cars along the kerb: always the same one in the same place. Those nearest to the eye are there */
static void parks(void) {
    static int turn; if (turn++ % 10) return; static struct { float d, x, y, z, yaw; uint32_t id; } o[PARKED]; int n = 0; const Street *q; const int16_t (*w)[3]; float x0, y0, dx_ = look_[0] - eye_[0], dy_ = look_[1] - eye_[1], l_ = sqrtf(dx_ * dx_ + dy_ * dy_) + .01f; dx_ /= l_; dy_ /= l_; if (eye_[2] > 15000) return;
    for (int i = 0; i < town_squares(); i++) { int m = town_streets(i, &q, &w, &x0, &y0); if (!m || fabsf(x0 + 12800 - eye_[0]) > 22000 || fabsf(y0 + 12800 - eye_[1]) > 22000) continue;
        for (int k = 0; k < m; k++) {
            const Street *e = &q[k]; int lanes = e->lanes < 1 ? 1 : e->lanes; float off = e->wide * .5f - 125, inner = e->way & 3 ? (lanes - 1) * 160.f : lanes < 2 ? e->wide * .22f : ((lanes + 1) / 2 - .5f) * 320; if (e->way & 12 || e->speed > 30 || off < inner + 205) continue; const int16_t (*p)[3] = w + e->first;
            for (int j = 0; j + 1 < e->n; j++) {
                float ax = x0 + 2 * p[j][0], ay = y0 + 2 * p[j][1], dx = 2 * (p[j + 1][0] - p[j][0]), dy = 2 * (p[j + 1][1] - p[j][1]), l = sqrtf(dx * dx + dy * dy); if (l < 700) continue; dx /= l; dy /= l; float t = (eye_[0] - ax) * dx + (eye_[1] - ay) * dy, from = j || !(e->way & 16) ? 330 : 1500, to = l - (j + 2 < e->n || !(e->way & 32) ? 330 : 1500); int a = (int)ceilf((clamp(t - 8000, from, 1e9f) - from) / 640), b = (int)((clamp(t + 8000, -1e9f, to) - from) / 640);
                for (int c = a; c <= b; c++) for (int side = -1; side < 2; side += 2) {
                    uint32_t id = ((e->a * 31 + e->b) * 31 + j * 400 + c * 2 + (side > 0)) * 2654435761u; id = (id ^ id >> 15) * 0x2c1b3c6du; id = (id ^ id >> 12) | 1; if ((id >> 24) > 175) continue; float f = from + 640 * c + (id >> 9 & 63), x = ax + dx * f - dy * off * side, y = ay + dy * f + dx * off * side, u = x - eye_[0], v = y - eye_[1], g = u * dx_ + v * dy_, d = u * u + v * v; if (g < -500 || d > 9000.f * 9000) continue; d = g > .6f * sqrtf(d) ? d : d * 2.5f;
                    if (n == PARKED && d >= o[n - 1].d) continue; int h = n < PARKED ? n++ : n - 1; while (h > 0 && o[h - 1].d > d) { o[h] = o[h - 1]; h--; } o[h].d = d; o[h].x = x; o[h].y = y; o[h].z = 2 * (p[j][2] + (p[j + 1][2] - p[j][2]) * f / l); o[h].yaw = atan2f(dy, dx) + (side < 0 && !(e->way & 3) ? PI : 0); o[h].id = id;
                }
            }
        }
    }
    for (int i = MOVING; i < CARS; i++) { Car *c = &car[i]; if (i == mine || (!c->spot && c->there)) continue; int k = 0; while (k < n && o[k].id != c->spot) k++; if (k < n && c->there) o[k].id = 0; else { c->there = 0; c->spot = 0; } }
    for (int i = MOVING, k = 0; i < CARS; i++) { Car *c = &car[i]; if (c->there || i == mine) continue; while (k < n && !o[k].id) k++; if (k == n) break; int blocked = 0; for (int j = 0; j < CARS; j++) blocked |= car[j].there && fabsf(car[j].at[0] - o[k].x) < 400 && fabsf(car[j].at[1] - o[k].y) < 400; if (blocked) { k++; i--; continue; }
        c->spot = o[k].id; c->there = 1; c->auto_ = 0; c->v = c->steer = c->lean = c->tilt = 0; c->yaw = o[k].yaw; c->at[0] = o[k].x; c->at[1] = o[k].y; c->at[2] = ground(o[k].x, o[k].y, o[k].z + 50); c->kind = (c->spot >> 12) % nkinds; c->colour = colours[1 + (c->spot >> 17) % (ncolours - 1)]; k++; }
}
/* Traffic lights where three or more streets meet, on a mast at the right kerb of each that leads there */
static void signals(void) {
    static Box box[SIGNALS * 7 + LAMPS_ * 2]; static Glow glow[CARS * 4 + LAMPS_]; static struct { float d, x, y, z, yaw, arm; uint32_t node; } o[SIGNALS]; static int n, turn; if (!(turn++ % 15)) {
        const Street *q; const int16_t (*w)[3]; float x0, y0, dx_ = look_[0] - eye_[0], dy_ = look_[1] - eye_[1]; n = 0; if (eye_[2] < 12000) for (int i = 0; i < town_squares(); i++) { int m = town_streets(i, &q, &w, &x0, &y0); if (!m || fabsf(x0 + 12800 - eye_[0]) > 26000 || fabsf(y0 + 12800 - eye_[1]) > 26000) continue;
            for (int k = 0; k < m; k++) for (int b = 0; b < 2; b++) {
                const Street *e = &q[k]; if (!(e->way & (b ? 16 : 32)) || e->way & 12 || (e->way & 3) == (b ? 1 : 2) || (e->way & 3) == 3 || e->wide < 800) continue; const int16_t (*p)[3] = w + e->first, *u = p[b ? 0 : e->n - 1], *v = p[b ? 1 : e->n - 2]; float dx = u[0] - v[0], dy = u[1] - v[1], l = sqrtf(dx * dx + dy * dy); if (l < 1) continue; dx /= l; dy /= l;
                float half = e->wide * .5f + 60, x = x0 + 2 * u[0] - dx * 700 - dy * half, y = y0 + 2 * u[1] - dy * 700 + dx * half, a = x - eye_[0], c = y - eye_[1], d = a * a + c * c; if (d > 13000.f * 13000 || a * dx_ + c * dy_ < 0) continue; if (a * dx + c * dy < 0) d *= 2; if (n == SIGNALS && d >= o[n - 1].d) continue; int h = n < SIGNALS ? n++ : n - 1; while (h > 0 && o[h - 1].d > d) { o[h] = o[h - 1]; h--; }
                o[h].d = d; o[h].x = x; o[h].y = y; o[h].z = 2 * u[2]; o[h].yaw = atan2f(dy, dx); o[h].arm = clamp(half * .62f, 200, 620); o[h].node = b ? e->a : e->b; } } }
    Box *b = box; for (int i = 0; i < n; i++) {
        int go_ = green(o[i].node, o[i].yaw); float a = o[i].arm; const uint32_t grey = 0x50565a, yellow = 0xd09a10; for (int k = 0; k < 6; k++) { memset(b, 0, sizeof *b); b->at[0] = o[i].x; b->at[1] = o[i].y; b->at[2] = o[i].z; b->turn = o[i].yaw; b->colour = grey;
            static const float q[6][6] = { { -9, -9, 0, 9, 9, 620 }, { -6, -1, 585, 6, 0, 597 }, { -16, -22, 480, 16, 22, 592 }, { -20, -12, 0, -15, 12, 26 }, { -16, -40, 250, 16, -10, 350 }, { -20, -35, 0, -15, -15, 24 } }; memcpy(b->low, q[k], 24);
            if (k == 1) { b->low[1] = -a; b->high[1] = 0; } if (k == 2 || k == 3) { b->low[1] -= a; b->high[1] -= a; } if (k == 2 || k == 4) b->colour = yellow; if (k == 3) { b->low[2] = go_ ? 486 : 556; b->high[2] += b->low[2]; b->colour = go_ ? 0x40ffa0 : 0xff3018; } if (k == 5) { b->low[2] = go_ ? 256 : 318; b->high[2] += b->low[2]; b->colour = go_ ? 0xffffff : 0xff5010; } b++; }
    }
    /* street lamps, in turn on both sides; cars have their lights on at night */
    static struct { float d, x, y, z, yaw, arm; } p_[LAMPS_]; static int np, later; if (!(later++ % 15)) {
        const Street *q; const int16_t (*w)[3]; float x0, y0, dx_ = look_[0] - eye_[0], dy_ = look_[1] - eye_[1]; np = 0; if (eye_[2] < 14000) for (int i = 0; i < town_squares(); i++) { int m = town_streets(i, &q, &w, &x0, &y0); if (!m || fabsf(x0 + 12800 - eye_[0]) > 30000 || fabsf(y0 + 12800 - eye_[1]) > 30000) continue;
            for (int k = 0; k < m; k++) { const Street *e = &q[k]; if (e->way & 12 || e->wide < 700) continue; const int16_t (*p)[3] = w + e->first; float run = 1600; int n_ = 0;
                for (int j = 0; j + 1 < e->n; j++) { float dx = 2 * (p[j + 1][0] - p[j][0]), dy = 2 * (p[j + 1][1] - p[j][1]), l = sqrtf(dx * dx + dy * dy); if (l < 1) continue; dx /= l; dy /= l; for (; run < l; run += 2700) { float side = n_++ & 1 ? 1 : -1, off = side * (e->wide * .5f + 50), x = x0 + 2 * p[j][0] + dx * run - dy * off, y = y0 + 2 * p[j][1] + dy * run + dx * off, a = x - eye_[0], c = y - eye_[1], d = a * a + c * c; if (d > 22000.f * 22000 || a * dx_ + c * dy_ < 0) continue; if (np == LAMPS_ && d >= p_[np - 1].d) continue;
                    int h = np < LAMPS_ ? np++ : np - 1; while (h > 0 && p_[h - 1].d > d) { p_[h] = p_[h - 1]; h--; } p_[h].d = d; p_[h].x = x; p_[h].y = y; p_[h].z = 2 * (p[j][2] + (p[j + 1][2] - p[j][2]) * run / l); p_[h].yaw = atan2f(dy, dx) + (side < 0 ? PI : 0); p_[h].arm = 230; } run -= l; } } } }
    Glow *g = glow; for (int i = 0; i < np; i++) { float a = p_[i].yaw, x = p_[i].x + sinf(a) * p_[i].arm, y = p_[i].y - cosf(a) * p_[i].arm; *g++ = (Glow){ { x, y, p_[i].z + 850 }, 85, p_[i].d < 7000.f * 7000 ? 720 : 0, p_[i].z, 0xffc880 }; if (p_[i].d > 9000.f * 9000) continue;
        for (int k = 0; k < 2; k++) { memset(b, 0, sizeof *b); b->at[0] = p_[i].x; b->at[1] = p_[i].y; b->at[2] = p_[i].z; b->turn = a; b->colour = 0x3c4246; static const float q[2][6] = { { -7, -7, 0, 7, 7, 850 }, { -12, -250, 850, 12, 0, 864 } }; memcpy(b->low, q[k], 24); b++; } }
    if (hour > 18 || hour < 6.8f) for (int i = 0; i < MOVING; i++) { const Car *c = &car[i]; if (!c->there || far2(c->at, eye_) > 20000.f * 20000) continue; const Kind *k = &kind[c->kind]; float u = cosf(c->yaw), v = sinf(c->yaw), front = (eye_[0] - c->at[0]) * u + (eye_[1] - c->at[1]) * v > 0 ? 1 : -1; for (int e = -1; e < 2; e += 2) { float f = front * (k->half[0] + 4), h = e * k->half[1] * .68f; *g++ = (Glow){ { c->at[0] + u * f - v * h, c->at[1] + v * f + u * h, c->at[2] + 68 }, front > 0 ? 42 : 24, 0, 0, front > 0 ? 0xfff4d8 : 0xff2010 }; } }
    stage_glows(glow, g - glow); stage_boxes(box, b - box);
}

/* ---- people */
static int steps_on(const float *at, float x, float y) { static const float side[5][2] = { { 0, 0 }, { 28, 0 }, { -28, 0 }, { 0, 28 }, { 0, -28 } }; for (int i = 0; i < 5; i++) if (town_solid(x + side[i][0], y + side[i][1], at[2] + 60)) return 0; return 1; }
static int carat(float x, float y, float z) { for (int i = 0; i < ncars; i++) { const Car *c = &car[i]; if (!c->there || fabsf(c->at[2] - z) > 200) continue; float a = x - c->at[0], b = y - c->at[1], f = a * cosf(c->yaw) + b * sinf(c->yaw), g = -a * sinf(c->yaw) + b * cosf(c->yaw); if (fabsf(f) < kind[c->kind].half[0] + 25 && fabsf(g) < kind[c->kind].half[1] + 25) return i; } return -1; }
static void go(Person *p, float to, float speed, float dt) {
    float x = p->at[0] + cosf(to) * speed * dt, y = p->at[1] + sinf(to) * speed * dt; if (carat(x, y, p->at[2]) >= 0 && carat(p->at[0], p->at[1], p->at[2]) < 0) return; int stuck = !steps_on(p->at, p->at[0], p->at[1]);
    if (stuck || steps_on(p->at, x, y)) { p->at[0] = x; p->at[1] = y; } else if (steps_on(p->at, x, p->at[1])) p->at[0] = x; else if (steps_on(p->at, p->at[0], y)) p->at[1] = y; p->at[2] += (ground(p->at[0], p->at[1], p->at[2]) - p->at[2]) * clamp(dt * 12, 0, 1);
}
static void animate(Person *p, float to, float walks, float dt) { p->turn += within(to - p->turn) * clamp(dt * 7, 0, 1); p->walk += ((walks > 0) - p->walk) * clamp(dt * 7, 0, 1); p->time += dt; p->way += dt * (walks > 1 ? walks : 1); }
static void walks(int i, float dt) {
    Person *p = &who[i]; Walker *w = &walker[i]; static float age; age += dt; if (!w->there || far2(p->at, eye_) > 7500.f * 7500) { w->there = 0; if (!(rand() & 7) || age < 60) if (anywhere(&w->r, age < 60 ? 300 : 2500, 7000, 0, 0, &w->s)) { w->there = 1; w->fast = 115 + chance() * 45; w->pause = 0; along(&w->r, w->s, p->at); p->at[2] = ground(p->at[0], p->at[1], p->at[2] + 200); } return; }
    if (w->pause > 0) { w->pause -= dt; animate(p, p->turn, 0, dt); return; } if (w->s > w->r.stop - 300 && w->r.at[w->r.n - 1] <= w->r.stop + 1 && !follow(&w->r, 0, 0)) { w->there = 0; return; }
    float q[3], n[3]; along(&w->r, w->s + 90, q); along(&w->r, w->s, n); float to = atan2f(q[1] - p->at[1], q[0] - p->at[0]), f = w->fast; for (int k = 0; k <= CROWD; k++) if (k != i && far2(who[k].at, p->at) < 100 * 100) { float a = atan2f(who[k].at[1] - p->at[1], who[k].at[0] - p->at[0]); if (cosf(a - to) > .5f) to += .8f; }
    float x = p->at[0] + cosf(to) * f * dt, y = p->at[1] + sinf(to) * f * dt; int k = carat(x, y, p->at[2]); if (k >= 0 && carat(p->at[0], p->at[1], p->at[2]) < 0) { animate(p, p->turn, 0, dt); return; } p->at[0] = x; p->at[1] = y; if (far2(p->at, n) < 350 * 350) w->s += f * dt; p->at[2] += (ground(x, y, p->at[2]) - p->at[2]) * clamp(dt * 10, 0, 1); animate(p, to, f / 130, dt); if (rand() % 3000 == 0) w->pause = 2 + chance() * 5; if (w->r.n > 40) w->s -= shorten(&w->r, w->s);
}
static void forest(void) {                               /* the nearest street trees, looked up now and then */
    static int turn; if (turn++ % 12) return; static struct { float d; const int16_t *t; float x, y; } o[WOOD]; int n = 0; if (!nwood) return;
    for (int i = 0; i < town_squares(); i++) { const int16_t (*t)[4]; float x, y; int m = town_trees(i, &t, &x, &y); if (!m || fabsf(x + 12800 - eye_[0]) > 34000 || fabsf(y + 12800 - eye_[1]) > 34000) continue; for (int k = 0; k < m; k++) { float a = x + 2 * t[k][0] - eye_[0], b = y + 2 * t[k][1] - eye_[1], f = a * (look_[0] - eye_[0]) + b * (look_[1] - eye_[1]), d = a * a + b * b; if (d > 20000.f * 20000 || (f < 0 && d > 1500 * 1500)) continue; if (n == WOOD && d >= o[n - 1].d) continue; int j = n < WOOD ? n++ : n - 1; while (j > 0 && o[j - 1].d > d) { o[j] = o[j - 1]; j--; } o[j].d = d; o[j].t = t[k]; o[j].x = x; o[j].y = y; } }
    for (int i = 0; i < WOOD; i++) {
        Placed *p = &spare[CARS * 5 + i]; if (i >= n) { p->seen = -1; continue; } const int16_t *t = o[i].t; int w = (t[0] * 7 + t[1]) % nwood; if (w < 0) w = -w; const Placed *from = &s.placed[wood[w].first]; float high_ = clamp(380 + t[3] * 42, 450, 1700), k = high_ / wood[w].high, a = t[0] * .37f, (*m)[4] = trunk[i]; *p = *from; p->model = 0; p->of = 0; p->close = NULL; p->more = 0;
        m[0][0] = k * cosf(a); m[0][1] = -k * sinf(a); m[0][2] = 0; m[1][0] = k * sinf(a); m[1][1] = k * cosf(a); m[1][2] = 0; m[2][0] = m[2][1] = 0; m[2][2] = k; m[0][3] = o[i].x + 2 * t[0]; m[1][3] = o[i].y + 2 * t[1]; m[2][3] = 2 * t[2]; p->m = (const float (*)[4])m; p->seen = 24000; p->far = 1800;
        const Mesh *e = &s.mesh[p->mesh[0]]; for (int j = 0; j < 3; j++) p->middle[j] = m[j][0] * e->middle[0] + m[j][1] * e->middle[1] + m[j][2] * e->middle[2] + m[j][3]; p->reach = e->reach * k;
    }
}

/* ---- eyes */
static const float flight[][7] = {                       /* where the eye is and where it looks, in metres from Times Square, and how many seconds to the next place */
    { -4885, 7735, 62, -4812, 7577, 76, 6 }, { -4775, 7745, 84, -4800, 7560, 80, 6 }, { -4500, 7560, 130, -3300, 6000, 70, 6 }, { -3350, 6900, 190, -2150, 4900, 110, 6 }, { -2750, 5750, 290, -1700, 4300, 60, 6 }, { -1500, 5650, 210, -700, 5750, 50, 6 }, { -900, 4600, 210, -500, 2600, 40, 7 }, { -650, 3000, 240, 60, 1250, 130, 7 }, { -500, 1650, 260, 330, 850, 200, 7 }, { 640, 1560, 250, 560, 640, 150, 7 }, { 1260, 380, 200, 400, 0, 90, 7 }, { 950, -900, 170, 0, 200, 60, 7 }, { 330, -560, 60, 140, 100, 25, 5 } };
enum { STOPS = sizeof flight / sizeof *flight };
static void glides(float t, float *e, float *l, const float *last_e, const float *last_l) {
    int i = (int)t; float k = t - i, a = k * k * k, b = k * k, o[6]; float p[4][6]; for (int n = 0; n < 4; n++) { int j = i + n - 1; j = j < 0 ? 0 : j; for (int c = 0; c < 6; c++) p[n][c] = j < STOPS ? flight[j][c] * 100 : c < 3 ? last_e[c] : last_l[c - 3];
        float d[3], l = 0; for (int c = 0; c < 3; c++) { d[c] = p[n][c + 3] - p[n][c]; l += d[c] * d[c]; } l = 1 / sqrtf(l + 1); for (int c = 0; c < 3; c++) p[n][c + 3] = d[c] * l; }       /* which way it looks, not at what: that may be near or far */
    for (int c = 0; c < 6; c++) o[c] = .5f * (2 * p[1][c] + (p[2][c] - p[0][c]) * k + (2 * p[0][c] - 5 * p[1][c] + 4 * p[2][c] - p[3][c]) * b + (3 * p[1][c] - p[0][c] - 3 * p[2][c] + p[3][c]) * a);
    memcpy(e, o, 12); for (int c = 0; c < 3; c++) l[c] = o[c] + o[c + 3] * 1000;
}
static void behind(const float *at, float a, float back, float up, float over, float *e, float *l) {     /* behind somebody, but never in a wall */
    float r = 60; for (; r < back; r += 40) if (town_solid(at[0] - cosf(a) * (r + 30), at[1] - sinf(a) * (r + 30), at[2] + up * r / back + over * .6f)) break;
    r -= 20; e[0] = at[0] - cosf(a) * r; e[1] = at[1] - sinf(a) * r; e[2] = at[2] + over * .8f + up * r / back; float g = ground(e[0], e[1], at[2] + 100) + 40; if (e[2] < g) e[2] = g; l[0] = at[0] + cosf(a) * 200; l[1] = at[1] + sinf(a) * 200; l[2] = at[2] + over;
}
static void says(const char *t, float how_long) { tell = t; hint = how_long; }
static void on_feet(void) { mode = WALK; yaw = who[0].turn; says("A Einsteigen   B Rennen   Y Drohne   X Uhrzeit   START Orte", 8); }
static void board(int i) { Car *c = &car[i]; mine = i; c->spot = 0; c->auto_ = 0; mode = DRIVE; yaw = c->yaw; bonnet = 0; says("R Gas   L Bremse   Y Sicht   B Hupe   A Aussteigen", 7); noise_effect("Lade"); }
static void leave(void) { Car *c = &car[mine]; Person *p = &who[0]; float a = c->yaw; memcpy(p->at, c->at, 12); for (int k = 0; k < 4; k++) { float b = a + (k & 1 ? PI / 2 : -PI / 2), d = kind[c->kind].half[1] + 60 + (k > 1) * 60, x = c->at[0] + cosf(b) * d, y = c->at[1] + sinf(b) * d; if (steps_on(p->at, x, y)) { p->at[0] = x; p->at[1] = y; break; } } p->turn = a; c->v = 0; mine = -1; on_feet(); }
static int nearest(float most) { int b = -1; for (int i = 0; i < ncars; i++) { if (!car[i].there || fabsf(car[i].at[2] - who[0].at[2]) > 300) continue; float d = sqrtf(far2(car[i].at, who[0].at)) - kind[car[i].kind].half[0]; if (d < most) { most = d; b = i; } } return b; }
static void settle(float x, float y) {                   /* on the pavement next to this place */
    const Street *q; const int16_t (*w)[3]; float x0, y0, best = 9e8f, t[3] = { x, y, 0 }; Person *me = &who[0];
    for (int i = 0; i < town_squares(); i++) { int n = town_streets(i, &q, &w, &x0, &y0); for (int k = 0; k < n; k++) { if (q[k].way & 12) continue; const int16_t (*p)[3] = w + q[k].first; for (int j = 0; j + 1 < q[k].n; j++) for (int e = -1; e < 2; e += 2) { float dx = p[j + 1][0] - p[j][0], dy = p[j + 1][1] - p[j][1], l = sqrtf(dx * dx + dy * dy); if (l < 1) continue; float o = e * (q[k].wide * .5f + 200), a = x0 + p[j][0] + p[j + 1][0] - dy / l * o, b = y0 + p[j][1] + p[j + 1][1] + dx / l * o, d = (a - x) * (a - x) + (b - y) * (b - y); if (d < best && !town_solid(a, b, p[j][2] * 2 + 100)) { best = d; t[0] = a; t[1] = b; me->turn = atan2f(dy, dx); } } } }
    memcpy(me->at, t, 12); float g = town_ground(t[0], t[1], 1e6f); me->at[2] = g < -1e8f ? 0 : g;
}
static void waits_for(float x, float y, const char *name) {      /* until the squares around are there */
    fade = 1; for (int i = 0; i < 1500; i++) { town_near(x, y, 0, 0); if (i > 4 && town_waits() < 8) break; snprintf(line, sizeof line, "%s", name); thd_sleep(10); (void)name; } line[0] = 0;
}
static void travel(int i) { if (mine >= 0) { mine = -1; } for (int k = 0; k < ncars; k++) car[k].there = car[k].spot = 0; for (int k = 1; k <= CROWD; k++) walker[k].there = 0; float x = spots[i].x * 100, y = spots[i].y * 100; waits_for(x, y, spots[i].name); who[0].turn = spots[i].turn; settle(x, y); memcpy(eye_, who[0].at, 12); for (int k = 0; k < MOVING; k++) appear(&car[k], k, 1200, 12000); on_feet(); says(spots[i].name, 5); }

static float t_flight, ce[3], cl[3]; static int fresh = 1;       /* where the eye wants to go; fresh: it jumps there */
static void over(void) {
    if (fade > 0) stage_box(0, 0, 640, 480, (uint32_t)(clamp(fade, 0, 1) * 255) << 24);
    if (mode == FLIGHT && menu < 0) { float a = clamp(clock_ - 1, 0, 1) * clamp(9 - clock_, 0, 1); uint32_t c = (uint32_t)(a * 255) << 24; if (a > 0) { stage_letters(320 - 150, 336, 44, c | 0xffffff, "PUREREALITY", 11); const char *t = "New York. Ganz New York."; stage_text(320 - stage_wide(t, 99) / 2, 386, c | 0xf0e8d4, t, 99); } if (fmodf(clock_, 2) < 1.4f) stage_text(320 - stage_wide("START", 9) / 2, 438, 0xb0ffffff, "START", 9); }
    if (hint > 0 && menu < 0) { float w = stage_wide(tell, 95); uint32_t a = (uint32_t)(clamp(hint, 0, 1) * 200); stage_box(310 - w / 2, 436, 330 + w / 2, 468, a * 5 / 8 << 24); stage_text(320 - w / 2, 440, a << 24 | 0xffffff, tell, 95); }
    if (mode == DRIVE) { char t[16]; snprintf(t, sizeof t, "%d km/h", (int)(fabsf(car[mine].v) * .036f + .5f)); stage_text(604 - stage_wide(t, 15), 396, 0xffffffff, t, 15); }
    if (menu >= 0) { stage_box(150, 50, 490, 110 + 26 * (SPOTS + 1), 0xb0000000); stage_text(180, 62, 0xffffc860, "Wohin?", 9); for (int i = 0; i <= SPOTS; i++) { if (i == chosen) stage_box(166, 98 + 26 * i, 474, 124 + 26 * i, 0x60ffc860); stage_text(180, 98 + 26 * i, 0xffffffff, i < SPOTS ? spots[i].name : "Rundflug", 40); } }
}
static void hears(float dt, float gas) {                                               /* one hears the car one sits in, or the nearest one that passes */
    float near = 1e9f, v = 0; for (int i = 0; i < ncars; i++) { float q = far2(car[i].at, eye_) + (car[i].at[2] - eye_[2]) * (car[i].at[2] - eye_[2]); if (q < near) { near = q; v = fabsf(car[i].v); } } near = sqrtf(near); if (mine >= 0) { v = fabsf(car[mine].v); near = 0; }
    static float turns; int gear = (int)(v / 620); float rev = .62f + (v - gear * 620) / 620 * .75f + gear * .1f; turns += (rev - turns) * clamp(dt * 8, 0, 1); motor_runs(ENGINE, turns, mine >= 0 ? .32f + gas * .2f : .4f * clamp(1 - near / 1800, 0, 1)); motor_runs(ROAD, .7f + v * .0003f, mine >= 0 ? clamp(v / 2600, 0, .5f) : .1f + .25f * clamp(1 - near / 3000, 0, 1));
}
static void beams(void) {
    static Beam beam[1]; int n = 0; if (mode == DRIVE && (hour < 6.5f || hour > 18.5f)) { const Car *q = &car[mine]; float a = cosf(q->yaw), o = sinf(q->yaw); beam[n++] = (Beam){ { q->at[0] + a * 220, q->at[1] + o * 220, q->at[2] + 70 }, { a, o, -.06f }, 2600, 24, 1, 0xfff0d0 }; } stage_beams(beam, n);
}

static void flies(Person *me, float dt) {
    int i = (int)t_flight; t_flight += dt / (i < STOPS ? flight[i][6] : 4); behind(me->at, me->turn, 330, 110, 130, ce, cl); if (t_flight >= STOPS) on_feet(); else glides(t_flight, ce, cl, ce, cl); fresh = 1; animate(me, me->turn, 0, dt);
}
static void on_foot(Person *me, float x, float y, float gas, float brake, uint32_t b, uint32_t press, float dt) {
    yaw += (gas - brake) * 2.2f * dt; int runs = b & CONT_B ? 1 : 0; float l = sqrtf(x * x + y * y); if (l > .2f) { float to = yaw + atan2f(x, y); go(me, to, runs ? 520 : 165 * clamp(l, .4f, 1), dt); animate(me, to, runs ? 2.3f : 1, dt); yaw += x * dt * 1.1f; } else animate(me, me->turn, 0, dt);
    { float u = -481670 - me->at[0], v = 757730 - me->at[1], d = sqrtf(u * u + v * v), up = 0;     /* in front of the statue one looks up to her */
      if (d < 40000 && d > 1000) { float f = (u * cosf(yaw) + v * sinf(yaw)) / d; if (f > 0) up = 510 * tanf(.6f * atan2f(9400, d)) * f * f; } gaze += (up - gaze) * fminf(1, 3 * dt); }
    behind(me->at, yaw, 330, 110 - gaze * .25f, 130, ce, cl); cl[2] += gaze; if (press & CONT_A) { int k = nearest(200); if (k >= 0) board(k); } else if (press & CONT_Y) { mode = DRONE; pitch = -.15f; says("R hoeher   L tiefer   B schnell   Y Landen", 6); }
}
static void hovers(Person *me, float x, float y, float gas, float brake, uint32_t b, uint32_t press, float dt) {
    yaw += x * 1.4f * dt; float h = (b & CONT_B ? 9000 : 2600) * y; ce[0] = eye_[0] + cosf(yaw) * h * dt; ce[1] = eye_[1] + sinf(yaw) * h * dt; ce[2] = eye_[2] + (gas - brake) * 2500 * dt; float g = ground(ce[0], ce[1], 1e6f) + 250; ce[2] = clamp(ce[2], g, 70000); if (town_solid(ce[0], ce[1], ce[2] - 100)) ce[2] = eye_[2] + 4000 * dt; fresh = 1; pitch = -.10f - clamp(ce[2] / 70000, 0, 1) * .5f;
    cl[0] = ce[0] + cosf(yaw) * 400; cl[1] = ce[1] + sinf(yaw) * 400; cl[2] = ce[2] + tanf(pitch) * 400; animate(me, me->turn, 0, dt); if (press & CONT_Y) { settle(ce[0], ce[1]); on_feet(); fresh = 1; }
}
#ifdef PILOT
static float pilot;
#endif
static void at_the_wheel(Person *me, float x, float gas, float brake, uint32_t b, uint32_t press, float dt) {
    Car *q = &car[mine];
#ifdef PILOT
    (void)x; (void)gas; (void)brake; (void)b; if (pilot > 104 && pilot < 111) { driven(q, pilot < 108, pilot > 109, pilot > 106.5f && pilot < 107 ? .5f : 0, dt); if (press & CONT_B) motor_horn(.6f, 128); } else { q->auto_ = 1; q->wish = 1500; drives(q, mine, dt); q->there = 1; q->lean = 0; }
#else
    driven(q, gas + (b & CONT_DPAD_UP ? 1 : 0), brake, x, dt); if (press & CONT_B) motor_horn(.6f, 128);
#endif
    yaw = within(yaw + within(q->yaw - yaw) * clamp(dt * 3.2f, 0, 1)); if (press & CONT_Y) bonnet ^= 1; memcpy(me->at, q->at, 12);
    if (bonnet) { float a = cosf(q->yaw), n = sinf(q->yaw), f = kind[q->kind].half[0] * .25f; ce[0] = q->at[0] + a * f; ce[1] = q->at[1] + n * f; ce[2] = q->at[2] + kind[q->kind].high * .93f; for (int j = 0; j < 2; j++) cl[j] = ce[j] + (j ? n : a) * 400; cl[2] = ce[2] + q->tilt * 400 - 30; fresh = 1; } else behind(q->at, yaw, kind[q->kind].half[0] + 420, 190, 150, ce, cl);
    if (press & CONT_A && fabsf(q->v) < 400) leave();
}
static int keys(uint32_t press, float dt) {
    if (menu >= 0) { if (press & CONT_DPAD_UP) chosen = (chosen + SPOTS) % (SPOTS + 1); if (press & CONT_DPAD_DOWN) chosen = (chosen + 1) % (SPOTS + 1); if (press & (CONT_START | CONT_B)) menu = -1; if (press & CONT_A) { menu = -1; if (chosen < SPOTS) travel(chosen); else { mine = -1; mode = FLIGHT; t_flight = 0; clock_ = 0; waits_for(flight[0][0] * 100, flight[0][1] * 100, ""); } fresh = 1; } return 1; }
    if (press & CONT_START) { if (mode == FLIGHT) travel(0), fresh = 1; else { menu = 0; return 1; } }
    if (press & CONT_X) { hour = fmodf(floorf(hour / 3) * 3 + 3.5f, 24); } if (mode != FLIGHT) hour = fmodf(hour + dt / 60, 24); return 0;
}
static int near_people(const Person *me) {
    int n = 0; if (mode == WALK) shown[n++] = *me; float limit = 0; while (n < SHOWN) { int at = -1; float near = 4500.f * 4500; for (int i = 1; i <= CROWD; i++) { float q = far2(who[i].at, eye_); if (walker[i].there && q > limit && q < near) { near = q; at = i; } } if (at < 0) break; limit = near; shown[n++] = who[at]; } return n;
}

#ifdef PILOT                                            /* plays by itself and takes pictures (tests/shots.py) */
static struct { float at; const char *name; } const shots[] = { { 3, "title" }, { 10, "fly1" }, { 17, "fly2" }, { 23, "fly3" }, { 29, "fly4" }, { 36, "fly5" }, { 43, "fly6" }, { 50, "fly7" }, { 57, "fly8" }, { 64, "fly9" }, { 70, "fly10" }, { 80, "walk1" }, { 86, "walk2" }, { 92, "drive1" }, { 98, "drive2" }, { 104, "drive3" }, { 108, "manual" }, { 110.5f, "bonnet" }, { 116, "night1" }, { 122, "night2" }, { 129, "island" }, { 135, "bridge" } };
static int shot;
static void begins(void) { size_t n; char *t = (char *)load("/cd/PILOT.TXT", &n); if (!t) return; t[n] = 0; pilot = atof(t); free(t); while (shot < (int)(sizeof shots / sizeof *shots) && shots[shot].at < pilot) shot++; if (pilot > 72) { clock_ = 20; travel(0); } }     /* only from this second on */
static void plays(Person *me, float *y, uint32_t *b, float dt) {
    pilot += dt; *b = 0; if (mode == WALK) { *y = pilot < 87 || (pilot > 112 && pilot < 124); if (pilot > 88 && pilot < 111 && mine < 0) { int k = nearest(1e9f); if (k >= 0) { memcpy(me->at, car[k].at, 12); *b = CONT_A; } } }
    if (mode == DRIVE) { bonnet = pilot > 106; if (pilot > 112) { leave(); hour = 21.5f; } } if (pilot > 119 && pilot < 120) { mode = DRONE; eye_[2] = 26000; fresh = 1; }
    if (shot < (int)(sizeof shots / sizeof *shots) && pilot > shots[shot].at) { printf("[shot] %s\n", shots[shot++].name); printf("[pr] vertices %d (cars near %d, far %d, people %d, town %d), squares to come %d, read %d, heap %d, free graphics memory %u\n", stage_vertices, stage_cost[0], stage_cost[1], stage_cost[2], stage_cost[3], town_waits(), town_reads, (int)mallinfo().uordblks, (unsigned)pvr_mem_available()); } static int went; if (pilot > 124 && !went) { went = 1; hour = 15; travel(SPOTS - 1); fresh = 1; } if (pilot > 130 && went < 2) { went = 2; hour = 20.8f; mode = DRONE; waits_for(-140000, 530000, ""); eye_[0] = -140000; eye_[1] = 536000; eye_[2] = 7000; yaw = .75f; fresh = 1; } if (pilot > 136) { printf("[pr] done\n"); pilot = -1e9f; }
}
#endif
int main(void) {
    size_t size, more, big; stage_fetch = tail_fetch; scene_spare = CARS * 5 + WOOD; stage_keep = 2950 * 1024; uint8_t *file = scene_load("/cd/SCENE.PRS", &size), *way = load("/cd/CAST.PRT", &more), *index = load("/cd/CITY.IDX", &big); if (!file || !way || !index) fatal("the town is missing on the disc");
    const char *e = scene_open(&s, file, size); if (e) fatal(e); cast(way, more); for (uint32_t i = 0; i < s.nplaced; i++) s.placed[i].model = 1; s.light[0] = .52f; s.light[1] = -.50f; s.light[2] = -.69f;      /* an afternoon: the sun stands in the south west */
    spare = s.placed + s.nplaced; for (int i = 0; i < scene_spare; i++) { spare[i] = s.placed[kind[0].first]; spare[i].m = NULL; spare[i].seen = -1; } s.nplaced += scene_spare; if ((e = stage_init(&s, font))) fatal(e);
    if ((e = town_open(index, "/cd/CITY.DAT", "/cd/FACES.DAT"))) fatal(e); noise_init(); motor_init(); tail_done(); noise_music("TAG"); srand(11);
    for (int i = 0; i < ncars; i++) { car[i].kind = i % nkinds; car[i].colour = colours[i % 3 ? rand() % ncolours : 0]; } for (int i = 0; i <= CROWD; i++) who[i].figure = s.nfigures ? i % (int)s.nfigures : -1; Person *me = &who[0];
    for (int j = 0; j < 3; j++) eye_[j] = flight[0][j] * 100; me->at[0] = spots[0].x * 100; me->at[1] = spots[0].y * 100; waits_for(eye_[0], eye_[1], "");
#ifdef PILOT
    begins();
#endif
    printf("[city] %d kinds of cars, %u figures, heap %d, free graphics memory %u\n", nkinds, (unsigned)s.nfigures, (int)mallinfo().uordblks, (unsigned)pvr_mem_available());
    uint64_t last = timer_us_gettime64(), mark = last; uint32_t frames = 0, before = 0, work = 0, brain = 0; float shown_hour = -9, old[2] = { eye_[0], eye_[1] }; int landed = 0;
    for (;;) {
        uint64_t now = timer_us_gettime64(); float dt = clamp((now - last) / 1e6f, .001f, .1f), x = 0, y = 0, gas = 0, brake = 0; last = now; clock_ += dt; fade -= dt * .8f; hint -= dt; uint32_t b = 0, press = 0;
        maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? (cont_state_t *)maple_dev_status(d) : NULL;
        if (c) { b = c->buttons; if (abs(c->joyx) > 14) x = c->joyx / 120.f; if (abs(c->joyy) > 14) y = -c->joyy / 120.f; if (menu < 0) { if (b & CONT_DPAD_LEFT) x = -1; if (b & CONT_DPAD_RIGHT) x = 1; if (b & CONT_DPAD_UP) y = 1; if (b & CONT_DPAD_DOWN) y = -1; } gas = c->rtrig / 255.f; brake = c->ltrig / 255.f; if ((b & CONT_RESET_BUTTONS) == CONT_RESET_BUTTONS) arch_exit(); }
#ifdef PILOT
        plays(me, &y, &b, dt);
#endif
        press = b & ~before; before = b; if (keys(press, dt)) { press = 0; x = y = gas = brake = 0; b = 0; }
        if (!landed && mode == FLIGHT && town_ground(me->at[0], me->at[1], 1e6f) > -1e8f) { settle(spots[0].x * 100, spots[0].y * 100); landed = 1; }
        if (mode == FLIGHT) flies(me, dt); else if (mode == WALK) on_foot(me, x, y, gas, brake, b, press, dt); else if (mode == DRONE) hovers(me, x, y, gas, brake, b, press, dt); else at_the_wheel(me, x, gas, brake, b, press, dt);
        float k = fresh ? 1 : clamp(dt * 9, 0, 1); for (int j = 0; j < 3; j++) { eye_[j] += (ce[j] - eye_[j]) * k; look_[j] += (cl[j] - look_[j]) * k; } fresh = mode == FLIGHT;
        for (int j = 0; j < 2; j++) { moved[j] += (clamp((eye_[j] - old[j]) / dt, -20000, 20000) - moved[j]) * .05f; old[j] = eye_[j]; } town_near(eye_[0], eye_[1], moved[0], moved[1]);
        traffic(dt); for (int i = 1; i <= CROWD; i++) walks(i, dt); forest(); parks(); signals(); hears(dt, gas); beams(); int n = near_people(me);
        if (fabsf(hour - shown_hour) > .05f) { shown_hour = hour; stage_hour(hour); }
        stage_shades(shade, ncars); stage_look(eye_, look_); uint64_t t0 = timer_us_gettime64(); brain += t0 - now; stage_draw(shown, n, over); work += timer_us_gettime64() - t0; frames++;
        if (now - mark > 2000000) { printf("[pr] fps %.1f, drawing %u us, town %u us, vertices %d, mode %d, at %.0f %.0f %.0f; %d %d us, %d %d houses, %d %d us, ground %d, far %d\n", frames * 1e6 / (now - mark), (unsigned)(work / frames), (unsigned)(brain / frames), stage_vertices, mode, eye_[0] / 100, eye_[1] / 100, eye_[2] / 100, town_us[0], town_us[1], town_us[2], town_us[3], town_us[4], town_us[5], town_us[6], town_us[7]); frames = 0; work = brain = 0; mark = now; }
    }
}
