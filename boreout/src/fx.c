/* What flies, burns, glows and lies on the road. All of it small and few: 300 pieces, 200 pieces of tyre trace. GPL v3 */
#include <string.h>
#include "fx.h"
#include "ui.h"
#define NBIT 300
#define NSKID 200
typedef struct { float p[3], v[3], left, life, size, grow, angle, spin, fall; uint32_t c; int pic; } Bit;
typedef struct { float a[3], b[3], c[3], d[3]; uint8_t dark; } Skid;
static Bit bits[NBIT]; static int nextbit; static Skid skids[NSKID]; static int nextskid, nskid; static struct { float l[3], r[3]; int on; } trail[NCAR]; static uint32_t dice = 5;
static float rnd(void) { dice = dice * 1103515245 + 12345; return (float)(dice >> 16 & 1023) / 511.5f - 1; }
void fx_clear(void) { memset(bits, 0, sizeof bits); memset(skids, 0, sizeof skids); memset(trail, 0, sizeof trail); nskid = 0; }
static Bit *bit(int pic, const float *p, const float *v, float wild, float life, float size, uint32_t c) {
    Bit *b = &bits[nextbit]; nextbit = (nextbit + 1) % NBIT; *b = (Bit){ .left = life * (1 + .35f * rnd()), .size = size * (1 + .3f * rnd()), .angle = rnd() * PI, .c = c, .pic = pic }; b->life = b->left; for (int k = 0; k < 3; k++) { b->p[k] = p[k] + rnd() * .12f; b->v[k] = v[k] + rnd() * wild; } return b;
}
static void sparks(const float *p, const float *v, int n) { while (n--) { Bit *b = bit(P_SPARK, p, v, 6, .6f, .085f, 0xffffe0a0); b->v[1] = fabsf(b->v[1]) * .7f + 1; b->fall = 10; } }
static void flame(const float *p, const float *v, float wild, float life, float size, float grow) { Bit *b = bit(P_FIRE, p, v, wild, life, size, 0xffffffff); b->grow = grow; b->spin = rnd() * 5; }
static void black(const float *p, const float *v, float size) { Bit *b = bit(P_BLACK, p, v, .5f, 1.9f, size, 0xd0ffffff); b->grow = 1.1f; b->spin = rnd() * .6f; }
static void burst(const float *p, const float *v, float hard) {
    Bit *b = bit(P_FLASH, p, v, 0, .16f, 1.1f, 0xc0ffffff); b->grow = 5; sparks(p, v, 22 + (int)(hard * 22));
    const float up[3] = { v[0] * .35f, 1.6f, v[2] * .35f }; for (int i = 0; i < 4 + (int)(hard * 5); i++) flame(p, up, 2.2f, .55f, .55f, 2.6f); for (int i = 0; i < 4; i++) black(p, up, .6f);
    for (int i = 0; i < 12 + (int)(hard * 16); i++) { b = bit(P_GLASS, p, v, 6, 1.5f, .07f, 0xffffffff); b->v[1] = fabsf(b->v[1]) + 2; b->fall = 10; b->spin = rnd() * 14; }
    for (int i = 0; i < 3 + (int)(hard * 4); i++) { b = bit(P_METAL, p, v, 5, 2.4f, .22f, 0xffffffff); b->v[1] = fabsf(b->v[1]) + 3; b->fall = 10; b->spin = rnd() * 9; }
    for (int i = 0; i < 4; i++) { b = bit(P_DUST, p, v, 2, .9f, .7f, 0xa0ffffff); b->grow = 1.6f; b->v[0] *= .3f; b->v[2] *= .3f; }
}
static void trace(int n, const Car *c, const float t[3][3], int on, int dark) {        /* both rear wheels */
    float now[2][3]; const float w = .13f; for (int s = 0; s < 2; s++) for (int k = 0; k < 3; k++) now[s][k] = (k == 0 ? c->x : k == 1 ? c->y + .025f : c->z) + t[0][k] * (s ? 1 : -1) * (c->n->half - .2f) + t[2][k] * c->n->tail * .62f;
    if (on && trail[n].on) { const float dx = now[0][0] - trail[n].l[0], dz = now[0][2] - trail[n].l[2], d = dx * dx + dz * dz; if (d < .5f) return; if (d < 25) for (int s = 0; s < 2; s++) { Skid *q = &skids[nextskid]; const float *o = s ? trail[n].r : trail[n].l, l = w / sqrtf(d), ex = dz * l, ez = -dx * l; nextskid = (nextskid + 1) % NSKID; if (nskid < NSKID) nskid++;
        const float e[4][3] = { { o[0] - ex, o[1], o[2] - ez }, { o[0] + ex, o[1], o[2] + ez }, { now[s][0] - ex, now[s][1], now[s][2] - ez }, { now[s][0] + ex, now[s][1], now[s][2] + ez } }; memcpy(q->a, e, sizeof e); q->dark = dark; } }
    trail[n].on = on; memcpy(trail[n].l, now[0], 12); memcpy(trail[n].r, now[1], 12);
}
static void pipe(const Car *c, const float t[3][3], int side, float *p) { const float x = side * c->n->half * .55f, z = c->n->tail - .05f; p[0] = c->x + t[0][0] * x + t[2][0] * z; p[1] = c->y + .34f + t[0][1] * x + t[2][1] * z; p[2] = c->z + t[0][2] * x + t[2][2] * z; }
static float blow_at[3], blow_go[3], traced;
void fx_crash(void) { memset(bits, 0, sizeof bits); burst(blow_at, blow_go, 1); }
void fx_tick(void) {
    const Car *me = &cars[0]; if (me->crash <= 0) traced = 0; const int again = me->crash > 0 && me->age <= traced; if (me->crash > 0 && !again) traced = me->age;      /* a crash shown once more leaves no second traces */
    static int beat; beat++; const float still[3] = { 0, 0, 0 };
    for (int i = 0; i < NBIT; i++) { Bit *b = &bits[i]; if (b->left <= 0) continue; b->left -= TICK; b->size = fmaxf(b->size + b->grow * TICK, .02f); b->angle += b->spin * TICK; b->v[1] -= b->fall * TICK; for (int k = 0; k < 3; k++) b->p[k] += b->v[k] * TICK; if (b->fall > 0) { const NodeRec *a = &node[cars[0].node]; if (b->p[1] < a->p[1] + .04f && b->p[1] > a->p[1] - 1 && b->v[1] < 0) { b->v[1] *= -.35f; b->v[0] *= .6f; b->v[2] *= .6f; b->spin *= .5f; } } }
    for (int n = 0; n < NCAR; n++) {
        const Car *c = &cars[n]; if (!c->n) continue; const float dx = c->x - eye[0], dz = c->z - eye[2]; if (dx * dx + dz * dz > 100 * 100) { trail[n].on = 0; continue; } float t[3][3]; car_axes(c, t); const float v = c->crash > 0 ? hypotf(c->vel[0], c->vel[2]) : fabsf(c->vf);
        const int hard = c->crash <= 0 && !c->air && (c->drift || (c->pedal < -.7f && v > 14) || fabsf(c->turn * c->vf) > 27), slide = c->crash > 0 && v > 3 && c->age < 4 && c->body[1][1] > .8f && fabsf(c->vel[1]) < 1.2f; if (again) trail[n].on = 0; else if (n < NRACER || slide) trace(n, c, t, (hard || slide), hard && !c->drift ? 110 : 150);
        const float rear[3] = { c->x + t[2][0] * c->n->tail * .7f, c->y + .25f, c->z + t[2][2] * c->n->tail * .7f }, go[3] = { sinf(c->yaw) * c->vf * .25f, .5f, cosf(c->yaw) * c->vf * .25f };
        if (hard && (beat & 1)) { float p[3]; const float s = (beat & 2 ? 1 : -1) * (c->n->half - .2f); for (int k = 0; k < 3; k++) p[k] = rear[k] + t[0][k] * s; Bit *b = bit(P_PUFF, p, go, .5f, .7f, .35f, c->drift ? 0x90e4e6ea : 0x60e0e2e6); b->grow = 1.9f; b->spin = rnd(); }
        if (slide && v > 5 && beat % 2 == 0) { const float p[3] = { c->x + t[0][0] * rnd(), c->y + .1f, c->z + t[2][2] * rnd() * 1.6f }, u[3] = { c->vel[0] * .7f, 1, c->vel[2] * .7f }; sparks(p, u, 4); }
        if (c->crash > 0 && c->age > .7f && c->age < 6 && beat % 7 == n % 7) { const float p[3] = { c->x + t[2][0] * c->n->nose * .7f, c->y + .8f + t[2][1] * c->n->nose, c->z + t[2][2] * c->n->nose * .7f }, u[3] = { .3f, 1.5f, .2f }; black(p, u, .4f); }
        if (c->crash > 0 && c->age > .25f && beat % 3 == n % 3 && (!n || n % 3 == 0)) { const float a = c->n->nose * .7f, p[3] = { c->x + t[2][0] * a + t[1][0] * .7f, c->y + t[2][1] * a + t[1][1] * .7f, c->z + t[2][2] * a + t[1][2] * .7f }, u[3] = { c->vel[0] * .8f, c->vel[1] * .8f + 1.8f, c->vel[2] * .8f }; flame(p, u, .5f, .5f, .36f, .1f); }      /* the engine burns */
        if (c->burning && c->crash <= 0) { const int first = !n && g.events & E_BOOST; const float u[3] = { t[2][0] * c->vf * .9f, .25f, t[2][2] * c->vf * .9f };                      /* boost: a flame out of each pipe */
            for (int k = -1; k <= 1; k += 2) for (int i = 0; i < (first ? 6 : 1); i++) { float p[3]; pipe(c, t, k, p); flame(p, u, first ? 2 : .5f, first ? .28f : .13f, first ? .3f : .19f, first ? .8f : -.5f); } }
    }
    const Car *c = &cars[0]; const float go[3] = { sinf(c->yaw) * c->vf * .7f, 0, cosf(c->yaw) * c->vf * .7f }; const float *p = g.spark;
    if (g.events & E_SCRAPE && fabsf(c->vf) > 6) sparks(p, go, 4); if (g.events & (E_HIT | E_BUMP)) sparks(p, go, 14); if (g.events & E_CRASH) { memcpy(blow_at, p, 12); memcpy(blow_go, go, 12); } if (g.events & (E_CRASH | E_PILE)) burst(p, g.events & E_CRASH ? go : still, g.events & E_CRASH ? 1 : .6f);
    if (g.events & E_WALL && c->crash > 0) { const float q[3] = { c->x, c->y + .4f, c->z }; sparks(q, still, 16); } if (g.events & E_BACK) for (int i = 0; i < NCAR; i++) trail[i].on = 0;
}
static uint32_t fade(uint32_t c, float f) { return (c & 0xffffff) | (uint32_t)((float)(c >> 24) * clampf(f, 0, 1)) << 24; }
static float away(const float *p) { const float x = p[0] - eye[0], z = p[2] - eye[2]; return sqrtf(x * x + z * z); }
static void hang(int pic, int i, float wide, float high, float up, float side, int flip, uint32_t c) {        /* a sign across the road, seen by who comes along it */
    const NodeRec *a = &node[i]; const float x = a->p[0] + a->d[1] * side, z = a->p[2] - a->d[0] * side, y = a->p[1] + up, rx = a->d[1] * wide / 2, rz = -a->d[0] * wide / 2; const float p[4][3] = { { x - rx, y + high, z - rz }, { x + rx, y + high, z + rz }, { x - rx, y, z - rz }, { x + rx, y, z + rz } };
    if (ui_head(pic, 0)) face(p[0], p[1], p[2], p[3], flip ? .998f : .002f, .002f, flip ? .002f : .998f, .998f, c, c, 1);
}
int fx_sign(void) {
    const Car *c = &cars[0]; const float v = fabsf(c->vf); if (v < 15) return 0; const int i = ahead(c->node, v * 1.5f + 15); const float a = bend(i, 70), b = bend(ahead(i, 60), 70); if (fabsf(a) < .6f) return 0; return fabsf(b) > .6f && a * b < 0 ? 12 : a < 0 ? 1 : 2;
}
void fx_draw(void) {
    const int grid = nskid; if (ui_head(P_SKID, 0)) for (int i = 0; i < grid; i++) { const Skid *s = &skids[i]; const float d = away(s->a); if (d < 90) { const uint32_t c = fade((uint32_t)s->dark << 24, 1.2f - d / 90); face(s->a, s->b, s->c, s->d, .06f, 0, .94f, 1, c, c, 1.004f); } }
    if (ui_head(P_SHADOW, 0)) for (int n = 0; n < NCAR; n++) {                              /* the ground below a car is dark */
        const Car *c = &cars[n]; if (!c->n) continue; const float at[3] = { c->x, 0, c->z }, d = away(at); if (d > 110 || (!n && view_kind == V_BUMPER && c->crash <= 0)) continue; float t[3][3], h = c->y, q[4][3], k = 1; car_axes(c, t);
        if (c->crash > 0 || c->air) { float e; if (ground(c->x, c->y + .5f, c->z, node[c->node].seg, &e, 0) && c->y - e < 8) h = e; k = 1 / (1 + (c->y - h) * .5f); } const float len = hypotf(t[2][0], t[2][2]), flat = c->crash > 0; const float s = sinf(c->yaw), e = cosf(c->yaw); (void)len;
        for (int i = 0; i < 4; i++) { const float u = (i & 1 ? 1 : -1) * (c->n->half + .22f), w = i & 2 ? c->n->tail - .2f : c->n->nose + .2f; q[i][0] = c->x + e * u + s * w; q[i][2] = c->z - s * u + e * w; q[i][1] = h + .035f + (flat ? 0 : t[2][1] * w + t[0][1] * u * .5f); }
        const uint32_t dark = fade(0xb0000000, k * (1.3f - d / 110)); face(q[0], q[1], q[2], q[3], .02f, .02f, .98f, .98f, dark, dark, 1.003f);
    }
    const float reach = render_reach() * .8f; const Car *me = &cars[0]; if (g.state < S_FINISH && me->crash <= 0) {
        const float run = -fmodf(g.t * 1.6f, 1); const float (*bar)[4][3] = (const void *)((const char *)track + track->bars); if (track->nbar && ui_head(P_ARROW, 0)) for (uint32_t k = 0; k < track->nbar; k++) {      /* closed, though nothing stands there: arrows run along the barrier */
            const float (*q)[3] = bar[k], mid[3] = { (q[0][0] + q[2][0]) / 2, 0, (q[0][2] + q[2][2]) / 2 }, d = away(mid); if (d > reach || d > 190) continue; const uint32_t c = fade(0xf0ffffff, fminf(1.5f - d / 130, d / 7)); face(q[0], q[2], q[1], q[3], run, .002f, run + 1, .998f, c, c, 1.002f); }
        for (int k = 0; k < NCHECK; k++) { const float at = lap_len * k / NCHECK; int i = 0; for (int s = nnode, lo = 0; s > 0; s >>= 1) while (lo + s < nnode && node[lo + s].dist <= at) i = lo += s; const float p[3] = { node[i].p[0], 0, node[i].p[2] }; if (away(p) < reach) hang(k ? P_CHECK : me->lap >= g.laps ? P_FINISH : P_START, i, 12, 6, 4.6f, (node[i].left + node[i].right) / 2, 0, 0xe0ffffff); }
        static const float uv[4][4] = { { 8, 5, 57, 45 }, { 64, 5, 127, 45 }, { 2, 50, 61, 90 }, { 65, 50, 125, 90 } }; if (cars[0].crash <= 0 && !replay_shown() && ui_head(P_POS, 0)) for (int n = 1; n < NRACER; n++) { const Car *c = &cars[n]; const float p[3] = { c->x, c->y + 2.7f, c->z }, d = away(p); if (!c->n || c->place < 1 || d > 120 || d < 4) continue; const float *u = uv[c->place - 1]; spot(p, .55f + d * .006f, 0, fade(0xffffffff, 1.6f - d / 90), 1, u[0] / 128, u[1] / 128, u[2] / 128, u[3] / 128); }
    }
    if (track->nglow && ui_head(P_CORONA, 0)) { const float (*p)[3] = (const void *)((const char *)track + track->glows); const float far_ = 420; for (uint32_t k = 0; k < track->nglow; k++) { const float d = away(p[k]); if (d < far_) spot(p[k], 3 + d * .01f, 0, fade(0xffffec90, 3 - 3 * d / far_), 1.01f, 0, 0, 1, 1); } }      /* street lamps at night */
    for (int n = 0; n < NCAR; n++) {                                                        /* lamps */
        const Car *c = &cars[n]; if (!c->n || c->crash > 0) continue; const float mid[3] = { c->x, 0, c->z }, d = away(mid); if (d > 230) continue; const float s = sinf(c->yaw), e = cosf(c->yaw), look_ = (eye[0] - c->x) * s + (eye[2] - c->z) * e; const int fore = look_ > 0; if (!fore && !c->brakes && !(c->burning)) continue; if (!n && fore) continue;
        const float *l = fore ? c->n->lamp_f : c->n->lamp_r; if (!ui_head(fore ? P_STAR : P_CORONA, 0)) break; for (int k = -1; k <= 1; k += 2) { const float u = l[0] * k, p[3] = { c->x + e * u + s * l[2], c->y + l[1], c->z - s * u + e * l[2] }; spot(p, fore ? .3f + d * .004f : .42f, 0, fore ? 0xffd8dce8 : c->brakes ? 0xffff3020 : 0xff903018, 1.01f, 0, 0, 1, 1); }
    }
    if (ui_head(P_CORONA, 0)) for (int n = 0; n < NRACER; n++) {                              /* the glow of the boost */
        const Car *c = &cars[n]; if (!c->n || !c->burning || c->crash > 0) continue; float t[3][3], p[3]; car_axes(c, t); for (int k = -1; k <= 1; k += 2) { pipe(c, t, k, p); spot(p, .75f + rnd() * .12f, 0, 0xff5070ff, 1.012f, 0, 0, 1, 1); spot(p, .34f + rnd() * .06f, 0, 0xffffb060, 1.013f, 0, 0, 1, 1); }
    }
    int was = -1; for (int pass = 0; pass < 8; pass++) { static const int order[8] = { P_DUST, P_PUFF, P_BLACK, P_FIRE, P_METAL, P_GLASS, P_FLASH, P_SPARK }; const int pic = order[pass]; for (int i = 0; i < NBIT; i++) { const Bit *b = &bits[i]; if (b->left <= 0 || b->pic != pic) continue; if (was != pic) { if (!ui_head(pic, 0)) break; was = pic; }
        const float f = b->left / b->life; if (pic == P_SPARK) { const float q[3] = { b->p[0] - b->v[0] * .035f, b->p[1] - b->v[1] * .035f, b->p[2] - b->v[2] * .035f }, w = b->size * .6f; const float a[3] = { b->p[0], b->p[1] + w, b->p[2] }, d[3] = { b->p[0], b->p[1] - w, b->p[2] }, m[3] = { q[0], q[1] + w * .4f, q[2] }, o[3] = { q[0], q[1] - w * .4f, q[2] }; face(a, d, m, o, 0, 0, 1, 1, fade(b->c, f * 2), fade(b->c, f), 1.01f); } else spot(b->p, b->size, b->angle, fade(b->c, pic == P_GLASS || pic == P_METAL ? f * 4 : f), 1.005f, .01f, .01f, .99f, .99f); } }
}
