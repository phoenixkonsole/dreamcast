/* Drawing with the PowerVR2. A track is a row of blocks with their own scale; the matrix unit turns whole numbers
   straight into places on the screen. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "render.h"
#include <dc/fmath.h>
#include "lang.h"

#define NEARZ 0.35f
#define APART static __attribute__((noinline))      /* all in one is too much for the registers of the SH4 */
#define MAXTEX 1000
int stat_quads, stat_corners; Model models[NCAR + 1]; const Catalog *catalog; float showyaw;
static uint8_t *file; static const BlockRec *blocks; static const VertRec *verts; static const BatchRec *batches; static const QuadRec *quads; static const TexRec *texs;
static pvr_ptr_t texmem; static pvr_poly_hdr_t *h_tex; static uint8_t *alpha_block;
static pvr_poly_hdr_t h_car[NCAR + 1], h_flat, h_beam, h_flat_tr, h_font, h_glow, h_glow_add, h_mark, h_panel[16], h_cloud;
Pic fxpic, spikepic, skypic[NSKY]; int mirror_mode;
static pvr_ptr_t fontmem, bigmem, glowmem; static uint8_t widths[2][192]; static pvr_poly_hdr_t h_big; static int has_big;
Pic carpic[NCARPIC], dialpic[NDIAL]; int highest, game_dials = 1; static const MoverRec *movers;
static matrix_t view __attribute__((aligned(32)));
static float F, cam[3], R[3], U[3], D[3], far_, uvf[256];
static float map0[2], maps;
/* The part of the screen that is drawn now, its middle, and how much smaller the picture is than a whole one. Several players: two one above
   the other, more in the corners; between them a strip, as the chip cuts only at every 32nd line */
static float X0 = 0, X1 = 640, Y0 = 0, Y1 = 480, CX = 320, CY = 240, FS = 1; static uint32_t cut; static int split, eye_no, mine, spent; static const Car *me = &cars[0];

typedef struct { float w, x, y, z, u, v; uint32_t c, s; } TV;  /* in front: x, y on the screen, z = 1 / w; else x and y still times w and z 0 */
static TV *cache; static uint32_t ncache;
/* Where the corners go. HELD: into the main memory, for one of the lists that come later; MIRROR: the small picture at the top.
   As constants of functions that are all inline each way has its own fast code. */
enum { PLAIN = 0, HELD = 1, MIRROR = 2 };
#define MX 320.0f
#define MY 32.0f                                         /* middle of the mirror; it is eight parts wide and two high, as the chip can cut only there */
#define MK 0.4f
#define MZ 4000.0f                                       /* so near that neither the road ahead nor the dashboard covers it */
#define INL static inline __attribute__((always_inline))
#ifdef RA_TOUR                                           /* bytes the chip writes for them; its room for one picture is fixed */
#define COUNTED(flags) (stat_corners += (flags) == PVR_CMD_VERTEX_EOL ? 40 : 28)
#else
#define COUNTED(flags) ((void)0)
#endif
typedef struct { pvr_vertex_t *at, *from; int most; } Held; static Held holes, shine; static Held *held = &holes;

/* ------------------------------------------------------------ output */
static inline void vert(uint32_t flags, float x, float y, float z, float u, float v, uint32_t c, uint32_t s) {
    pvr_vertex_t *o = pvr_dr_target(); COUNTED(flags);
    o->flags = flags; o->x = x; o->y = y; o->z = z; o->u = u; o->v = v; o->argb = c; o->oargb = s;
    pvr_dr_commit(o);
}
static void head(const pvr_poly_hdr_t *h) {
    if (!cut) { pvr_prim(h, sizeof *h); return; }
    uint32_t w[8] __attribute__((aligned(32))); memcpy(w, h, 32); w[0] |= cut; pvr_prim(w, 32);
}
INL pvr_vertex_t *hold(void) { return held->at < held->from + held->most ? held->at++ : held->from + held->most; }        /* the last place is for what is too much */
INL void header_to(const int m, const pvr_poly_hdr_t *h) {
    if (!m) { head(h); return; }
    uint32_t w[8] __attribute__((aligned(32))); memcpy(w, h, 32); w[0] |= cut;
    if (m & MIRROR) { w[0] |= 2 << 16; w[2] = (w[2] & ~(3u << 22)) | 2u << 22; }       /* only inside, and no haze: it goes by the depth */
    if (m & HELD) memcpy(hold(), w, 32); else pvr_prim(w, 32);
}
INL void put(const int m, uint32_t flags, const TV *t, float u, float v) {
    pvr_vertex_t *o = m & HELD ? hold() : pvr_dr_target(); COUNTED(flags);
    o->flags = flags; o->x = t->x; o->y = t->y; o->z = t->z; o->u = u; o->v = v; o->argb = t->c; o->oargb = t->s;
    if (!(m & HELD)) pvr_dr_commit(o);
}
static void mirror_cut(int hold_it) {                    /* from here on the chip knows where the mirror is */
    uint32_t w[8] __attribute__((aligned(32))) = { PVR_CMD_USERCLIP, 0, 0, 0, 6, 0, 13, 1 };
    if (hold_it) memcpy(hold(), w, 32); else pvr_prim(w, 32);
}
static void view_cut(int hold_it) {                      /* the same for the view of one player */
    uint32_t w[8] __attribute__((aligned(32))) = { PVR_CMD_USERCLIP, 0, 0, 0, (uint32_t)X0 / 32, (uint32_t)Y0 / 32, (uint32_t)X1 / 32 - 1, (uint32_t)Y1 / 32 - 1 };
    if (hold_it) memcpy(hold(), w, 32); else pvr_prim(w, 32);
}
static void give(Held *h) { if (h->at > h->from) pvr_prim(h->from, (h->at - h->from) * 32); h->at = h->from; }
static uint32_t mixc(uint32_t a, uint32_t b, float t) {
    uint32_t r = 0;
    for (int s = 0; s < 32; s += 8) r |= (uint32_t)((float)((a >> s) & 255) + ((float)((b >> s) & 255) - (float)((a >> s) & 255)) * t) << s;
    return r;
}
INL void project(const int m, float x, float y, float z, TV *t) {
    float w = 1; mat_trans_nodiv(x, y, z, w); (void)z; t->w = w;
    if (w < NEARZ) { t->x = x; t->y = y; t->z = 0; return; }
    float k = frsqrt(w * w);                             /* 1 / w, but a division would take ten times as long */
    if (m & MIRROR) { t->x = MX + (320 - x * k) * MK; t->y = MY + (y * k - 240) * MK; t->z = k * MZ; } else { t->x = x * k; t->y = y * k; t->z = k; }
}
APART void clipped(const int m, const TV *const *t, int n) {
    TV p[4], o[8]; int k = 0, l = 0, r = 0, a_ = 0, b_ = 0;
    for (int i = 0; i < n; i++) {
        p[i] = *t[i]; TV *a = &p[i];
        if (a->z != 0) { if (m & MIRROR) { a->x = 320 - (a->x - MX) / MK; a->y = (a->y - MY) / MK + 240; } a->x *= a->w; a->y *= a->w; }
        l += a->x < X0 * a->w; r += a->x > X1 * a->w; a_ += a->y < Y0 * a->w; b_ += a->y > Y1 * a->w;
    }
    if (l == n || r == n || a_ == n || b_ == n) return;
    for (int i = 0; i < n; i++) {
        const TV *a = &p[i], *b = &p[i + 1 < n ? i + 1 : 0];
        if (a->w >= NEARZ) o[k++] = *a;
        if ((a->w >= NEARZ) != (b->w >= NEARZ)) {
            float q = (NEARZ - a->w) / (b->w - a->w);
            o[k++] = (TV){ NEARZ, a->x + (b->x - a->x) * q, a->y + (b->y - a->y) * q, 0, a->u + (b->u - a->u) * q, a->v + (b->v - a->v) * q, mixc(a->c, b->c, q), mixc(a->s, b->s, q) };
        }
    }
    for (int i = 0; i < k; i++) {
        TV *a = &o[i]; float q = 1 / a->w; a->x *= q; a->y *= q; a->z = q;
        if (m & MIRROR) { a->x = MX + (320 - a->x) * MK; a->y = MY + (a->y - 240) * MK; a->z = q * MZ; }
    }
    for (int i = 2; i < k; i++) { put(m, PVR_CMD_VERTEX, &o[0], o[0].u, o[0].v); put(m, PVR_CMD_VERTEX, &o[i - 1], o[i - 1].u, o[i - 1].v); put(m, PVR_CMD_VERTEX_EOL, &o[i], o[i].u, o[i].v); }
}
INL int outside(const int m, const TV *a, const TV *b, const TV *c, const TV *d) {       /* all are in front */
    const float x0 = m & MIRROR ? MX - 128 : X0, x1 = m & MIRROR ? MX + 128 : X1, y0 = m & MIRROR ? 0 : Y0, y1 = m & MIRROR ? 64 : Y1;
    return (a->x < x0 && b->x < x0 && c->x < x0 && d->x < x0) || (a->x > x1 && b->x > x1 && c->x > x1 && d->x > x1) ||
           (a->y < y0 && b->y < y0 && c->y < y0 && d->y < y0) || (a->y > y1 && b->y > y1 && c->y > y1 && d->y > y1);
}
INL void quad(const int m, const TV *a, const TV *b, const TV *c, const TV *d) {        /* going round */
    if (a->z != 0 && b->z != 0 && c->z != 0 && d->z != 0) {
        if (outside(m, a, b, c, d)) return;
        stat_quads++; put(m, PVR_CMD_VERTEX, a, a->u, a->v); put(m, PVR_CMD_VERTEX, b, b->u, b->v); put(m, PVR_CMD_VERTEX, d, d->u, d->v); put(m, PVR_CMD_VERTEX_EOL, c, c->u, c->v);
    } else if (a->z != 0 || b->z != 0 || c->z != 0 || d->z != 0) { const TV *t[4] = { a, b, c, d }; stat_quads++; clipped(m, t, 4); }
}

/* ------------------------------------------------------------ light */
static uint32_t lut[8][3][64];                          /* colour of a corner by time of day; 0: unlit, 7: in the headlights */
static uint32_t c_zenith, c_horizon; static float sun[3], ambient[3], direct[3];
static int lit_time = -1, lit_night, lit_rain; static uint32_t car_light[8][64], car_gloss[32];
static float chan(uint32_t c, int s) { return (float)((c >> s) & 255) / 255; }
static uint32_t rgb(float r, float g_, float b) { return 0xff000000 | (uint32_t)(clampf(r, 0, 1) * 255) << 16 | (uint32_t)(clampf(g_, 0, 1) * 255) << 8 | (uint32_t)(clampf(b, 0, 1) * 255); }
static void daylight(int time, int rain) {
    static const float tint[NTIME][3] = { { 1, 1, 1 }, { 1.02f, .74f, .60f }, { .20f, .25f, .42f } };
    static const float amb[NTIME][3] = { { .50f, .53f, .60f }, { .42f, .34f, .42f }, { .14f, .17f, .28f } }, dir_[NTIME][3] = { { .62f, .60f, .52f }, { .78f, .46f, .24f }, { .16f, .20f, .30f } };
    static const float s[NTIME][3] = { { .45f, .78f, -.44f }, { .79f, .40f, .46f }, { -.4f, .8f, .45f } };
    static const float fogs[NTIME][2] = { { 140, 430 }, { 110, 400 }, { 50, 300 } };
    for (int l = 0; l < 8; l++) for (int k = 0; k < 3; k++) {
        float lamp = l / 7.0f, warm = k == 2 ? .82f : 1, t = rain ? (time == D_NIGHT ? tint[time][k] * .85f : tint[D_DAY][k] * (time == D_DUSK ? .50f : .68f) + tint[time][k] * .06f) : tint[time][k]; int n = k == 1 ? 64 : 32;
        for (int i = 0; i < n; i++) { float c = (float)i / (n - 1) * (t + (warm * 1.5f - t) * lamp); if (c > 1) c = 1; lut[l][k][i] = (uint32_t)(c * 255) << (16 - 8 * k) | (k ? 0 : 0xff000000); }
    }
    memcpy(ambient, amb[time], 12); memcpy(direct, dir_[time], 12); memcpy(sun, s[time], 12);
    uint32_t z = trk ? trk->zenith : 0xff3070c0, h = trk ? trk->horizon : 0xffc0d8f0;
    if (time == D_DUSK) { z = mixc(z, 0xff382858, .75f); h = mixc(h, 0xfff09050, .8f); }
    if (time == D_NIGHT) { z = 0xff03050f; h = mixc(0xff101a30, h, .06f); }
    float near = split > 2 ? .55f : split ? .72f : 1, from = fogs[time][0] * near, to = fogs[time][1] * near;
    if (rain) {                                          /* a grey lid on everything */
        uint32_t grey = time == D_NIGHT ? 0xff0c1018 : time == D_DUSK ? 0xff5c5860 : 0xff8c949c; z = mixc(z, mixc(grey, 0xff000000, .35f), .88f); h = mixc(h, grey, .85f); from *= .3f; to *= .78f;
        for (int k = 0; k < 3; k++) { float m = (direct[0] + direct[1] + direct[2]) / 3; ambient[k] = ambient[k] * .8f + .03f; direct[k] = m * .30f; }
    }
    c_zenith = z; c_horizon = h; far_ = to; lit_night = time == D_NIGHT; lit_rain = rain;
    for (int i = 0; i < 64; i++) for (int k = 0; k < 8; k++) { float n = i / 63.0f, up = .55f + (k + .5f) / 16; car_light[k][i] = rgb(ambient[0] * up + direct[0] * n, ambient[1] * up + direct[1] * n, ambient[2] * up + direct[2] * n); }
    for (int i = 0; i < 32; i++) { float g_ = powf(i / 31.0f, 1.5f) * .5f; car_gloss[i] = rgb(g_ * direct[0], g_ * direct[1], g_ * direct[2]) & 0xffffff; }
    pvr_set_bg_color(chan(h, 16), chan(h, 8), chan(h, 0));
    pvr_fog_table_color(1, chan(h, 16), chan(h, 8), chan(h, 0));
    pvr_fog_table_linear(from, far_ - 15);
    lit_time = time;
}

/* ----------------------------------------------------------- camera */
static void norm3(float *v) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + 1e-9f; v[0] /= l; v[1] /= l; v[2] /= l; }
static void look(const float *from, const float *to, float roll) {
    for (int k = 0; k < 3; k++) { cam[k] = from[k]; D[k] = to[k] - from[k]; }
    norm3(D); F *= FS; float up[3] = { roll * D[2], 1, -roll * D[0] };
    R[0] = up[1] * D[2] - up[2] * D[1]; R[1] = up[2] * D[0] - up[0] * D[2]; R[2] = up[0] * D[1] - up[1] * D[0]; norm3(R);
    U[0] = D[1] * R[2] - D[2] * R[1]; U[1] = D[2] * R[0] - D[0] * R[2]; U[2] = D[0] * R[1] - D[1] * R[0];
    float dc = 0, rc = 0, uc = 0;
    for (int k = 0; k < 3; k++) { dc += D[k] * cam[k]; rc += R[k] * cam[k]; uc += U[k] * cam[k]; }
    for (int k = 0; k < 3; k++) { view[k][0] = CX * D[k] + F * R[k]; view[k][1] = CY * D[k] - F * U[k]; view[k][2] = 0; view[k][3] = D[k]; }
    view[3][0] = -(CX * dc + F * rc); view[3][1] = -(CY * dc - F * uc); view[3][2] = 0; view[3][3] = -dc;
}
static float sunx, suny, sun_cover; static int sun_on;    /* the place of the sun on the screen and what is before it: 0 nothing .. 1 all */
static float shake; static const float *flight; static int flight_n; static float flight_t;
void render_flight(const float *points, int n, float t) { flight = points; flight_n = n > 1 ? n : 0; flight_t = t; }
static float gap_node(int a, int b) { float d = start_of[a] - start_of[b]; return d > tracklen / 2 ? d - tracklen : d < -tracklen / 2 ? d + tracklen : d; }
int in_cockpit(void) { return g.view == V_COCKPIT && !g.look && !g.attract; }
APART void eye_of(float dt) {
    const Car *c = me; float from[3], to[3], a = g.camyaw + (g.look ? PI : 0), v = fabsf(c->vf);
    static float jumps[NHUMAN]; float *jump = &jumps[eye_no]; *jump = fmaxf(0, *jump - dt); if (split ? g.who[eye_no].crash != 0 : (g.events & E_CRASH) != 0) *jump = 0.35f; shake = *jump * 0.25f * sinf(g.t * 90);
    F = 430 - v * 1.1f;
    if (flight_n && g.view == V_FLIGHT) {                /* right, up, ahead of the car: place and direction */
        float k = clampf(flight_t, 0, 1) * (flight_n - 1), q[6], sn = sinf(c->yaw), cs = cosf(c->yaw); int i = (int)k; if (i > flight_n - 2) i = flight_n - 2;
        k -= i; for (int j = 0; j < 6; j++) q[j] = flight[i * 6 + j] * (1 - k) + flight[i * 6 + 6 + j] * k;
        from[0] = c->x + q[0] * cs + q[2] * sn; from[1] = c->y + q[1]; from[2] = c->z - q[0] * sn + q[2] * cs; int s = c->seg, r; float l, al, w[2], y = c->y;
        if (hypotf(q[0], q[2]) > 12) for (int b = 0, way = q[2] < 0 ? -1 : 1; b < 60 && fabsf(gap_node(s, c->seg)) < fabsf(q[2]); b++) s = wrapn(s + way * g.dir);
        y = ground_at(from[0], from[2], &s, &l, &al, &r, w); if (from[1] < y + .45f) from[1] = y + .45f;
        to[0] = from[0] + q[3] * cs + q[5] * sn; to[1] = from[1] + q[4]; to[2] = from[2] - q[3] * sn + q[5] * cs; look(from, to, 0); return;
    }
    if (g.view == V_SHOW) {
        F = 520; a = showyaw; from[0] = c->x + sinf(a) * 6.4f; from[2] = c->z + cosf(a) * 6.4f; from[1] = c->y + 1.5f;
        float rx = cosf(a), rz = -sinf(a); to[0] = c->x + rx * 1.1f; to[1] = c->y + 0.15f; to[2] = c->z + rz * 1.1f;
    } else if ((g.view == V_BUMPER || g.view == V_COCKPIT) && !g.look) {
        a = c->yaw; float fx = sinf(a), fz = cosf(a), at = g.view == V_COCKPIT ? 0.1f : 0.9f, side = g.view == V_COCKPIT ? -0.34f : 0; F = 400 - v * 0.8f;
        from[0] = c->x + fx * at + fz * side; from[1] = c->y + 1.0f + c->pitch * at + shake; from[2] = c->z + fz * at - fx * side;
        to[0] = from[0] + fx * 10; to[1] = from[1] + c->pitch * 10 - (g.view == V_COCKPIT ? 0.9f : 0.35f); to[2] = from[2] + fz * 10;
        look(from, to, -c->roll * 0.7f); return;
    } else {
        float back = (g.view == V_FAR ? 8.2f : 5.6f) + v * 0.012f, up = g.view == V_FAR ? 2.9f : 1.9f, fx = sinf(a), fz = cosf(a), w[2], l, al; int s = c->seg, r;
        from[0] = c->x - fx * back; from[2] = c->z - fz * back; from[1] = c->y + up - clampf(c->pitch, -.3f, .3f) * (g.look ? -back : back) * 0.6f + shake;
        float y = ground_at(from[0], from[2], &s, &l, &al, &r, w);
        if (l < 0.5f - w[0]) { from[0] += (0.5f - w[0] - l) * cosf(atan2f(sinf(a), cosf(a))) * 0; }
        if (from[1] < y + 0.9f) from[1] = y + 0.9f;
        to[0] = c->x + fx * 7; to[2] = c->z + fz * 7; to[1] = c->y + 0.85f + clampf(c->pitch, -.3f, .3f) * (g.look ? -5 : 5);
    }
    look(from, to, 0);
}
APART void camera(float dt) {
    eye_of(dt); sun_on = 0; sun_cover = 0; if (lit_night || lit_rain || split) return;
    float w = sun[0] * D[0] + sun[1] * D[1] + sun[2] * D[2]; if (w < .3f) return;
    sunx = 320 + F * (sun[0] * R[0] + sun[1] * R[1] + sun[2] * R[2]) / w; suny = 240 - F * (sun[0] * U[0] + sun[1] * U[1] + sun[2] * U[2]) / w; sun_on = sunx > -30 && sunx < 670 && suny > -30 && suny < 510;
}
static float half_high = 240, half_wide = 320;           /* of the picture; less in the mirror */
static int seen(float x, float y, float z, float r) {
    float dx = x - cam[0], dy = y - cam[1], dz = z - cam[2], d = dx * D[0] + dy * D[1] + dz * D[2];
    if (d < -r || d > far_ + r) return 0;
    float s = fabsf(dx * R[0] + dy * R[1] + dz * R[2]), t = fabsf(dx * U[0] + dy * U[1] + dz * U[2]), kx = half_wide / F, ky = half_high / F, a = r * sqrtf(1 + kx * kx), b = r * sqrtf(1 + ky * ky); s -= d * kx; t -= d * ky;
    return s >= a || t >= b ? 0 : s < -a && t < -b && d - r > NEARZ ? 2 : 1;           /* 2: all of it */
}

/* ------------------------------------------------------------- track */
typedef struct { int b, all; float d; } Near;            /* all: no part of it is out of the picture */
static Near shown[1024]; static int nshown;
static struct { uint16_t low, high, end; } *corners;     /* of a block: those before low are for afar, those from high to end for close by */
static int nearer(const void *a, const void *b) { float d = ((const Near *)a)->d - ((const Near *)b)->d; return d < 0 ? -1 : d > 0; }
static matrix_t mover_m[64] __attribute__((aligned(32))); static float moving;
APART void find_movers(void) {                           /* things that go round for ever */
    for (uint32_t i = 0; i < trk->nmover; i++) {
        const MoverRec *m = &movers[i]; const BlockRec *b = &blocks[trk->nblock + i]; float at = fmodf(moving / m->step, m->nkey); uint32_t a = (uint32_t)at % m->nkey, z = (a + 1) % m->nkey; float k = at - floorf(at), q[4], p[3];
        const float *u = (const float *)((const char *)movers + m->at) + a * 7, *v = (const float *)((const char *)movers + m->at) + z * 7;
        for (int j = 0; j < 3; j++) p[j] = u[j] + (v[j] - u[j]) * k;
        int in; if (nshown >= 1024 || !(in = seen(p[0], p[1], p[2], b->r))) continue;
        float d = sqrtf((p[0] - cam[0]) * (p[0] - cam[0]) + (p[1] - cam[1]) * (p[1] - cam[1]) + (p[2] - cam[2]) * (p[2] - cam[2])) - b->r; if (d > far_) continue;
        float s = u[3] * v[3] + u[4] * v[4] + u[5] * v[5] + u[6] * v[6] < 0 ? -k : k, l = 0; for (int j = 0; j < 4; j++) { q[j] = u[3 + j] * (1 - k) + v[3 + j] * s; l += q[j] * q[j]; }
        l = 1 / (sqrtf(l) + 1e-9f); float x = q[0] * l, y = q[1] * l, w = q[3] * l, c = q[2] * l, e = b->scale; matrix_t *o = &mover_m[i]; memset(o, 0, sizeof *o);
        (*o)[0][0] = (1 - 2 * (y * y + c * c)) * e; (*o)[0][1] = 2 * (x * y + w * c) * e; (*o)[0][2] = 2 * (x * c - w * y) * e;
        (*o)[1][0] = 2 * (x * y - w * c) * e; (*o)[1][1] = (1 - 2 * (x * x + c * c)) * e; (*o)[1][2] = 2 * (y * c + w * x) * e;
        (*o)[2][0] = 2 * (x * c + w * y) * e; (*o)[2][1] = 2 * (y * c - w * x) * e; (*o)[2][2] = (1 - 2 * (x * x + y * y)) * e;
        for (int j = 0; j < 3; j++) (*o)[3][j] = p[j];
        (*o)[3][3] = 1; shown[nshown++] = (Near){ trk->nblock + i, in > 1, d };
    }
}
APART void find_blocks(void) {
    nshown = 0;
    for (uint32_t i = 0; i < trk->nblock; i++) {
        const BlockRec *b = &blocks[i]; int in = seen(b->x, b->y, b->z, b->r); if (!in) continue;
        float d = sqrtf((b->x - cam[0]) * (b->x - cam[0]) + (b->y - cam[1]) * (b->y - cam[1]) + (b->z - cam[2]) * (b->z - cam[2])) - b->r;
        if (d < far_ && nshown < 1024) shown[nshown++] = (Near){ i, in > 1, d };
    }
    if (trk->nmover) find_movers();
    qsort(shown, nshown, sizeof *shown, nearer);         /* near first: the hidden parts cost no picture */
}
static int over_sun(const TV *a, const TV *b, const TV *c) {
    float p = (b->x - a->x) * (suny - a->y) - (b->y - a->y) * (sunx - a->x), q = (c->x - b->x) * (suny - b->y) - (c->y - b->y) * (sunx - b->x), r = (a->x - c->x) * (suny - c->y) - (a->y - c->y) * (sunx - c->x);
    return (p >= 0 && q >= 0 && r >= 0) || (p <= 0 && q <= 0 && r <= 0);
}
APART void block_before_sun(const BlockRec *b, int high) {
    const BatchRec *q = batches + b->batch + (high ? 0 : b->nhigh);
    for (int n = high ? b->nhigh : b->nlow; n-- && sun_cover < 1; q++) {
        const QuadRec *r = quads + q->quad;
        for (int k = q->n; k--; r++) {
            const TV *a = cache + r->v[0], *e = cache + r->v[1], *c = cache + r->v[2], *d = cache + r->v[3];
            if (a->z != 0 && e->z != 0 && c->z != 0 && d->z != 0 && (over_sun(a, e, c) || over_sun(a, c, d))) { sun_cover = fminf(1, sun_cover + (texs[q->tex].alpha & 1 ? .6f : 1)); break; }
        }
    }
}
INL void batch(const int m, const int whole, const BatchRec *q) {
    header_to(m, &h_tex[q->tex]);
    const QuadRec *r = quads + q->quad;
    for (int k = q->n; k--; r++) {
        TV *a = cache + r->v[0], *e = cache + r->v[1], *c = cache + r->v[2], *d = cache + r->v[3];
        __builtin_prefetch(r + 2);
        if (whole || (a->z != 0 && e->z != 0 && c->z != 0 && d->z != 0)) {
            if (!whole && outside(m, a, e, c, d)) continue;
            stat_quads++; put(m, PVR_CMD_VERTEX, a, uvf[r->uv[0]], uvf[r->uv[1]]); put(m, PVR_CMD_VERTEX, e, uvf[r->uv[2]], uvf[r->uv[3]]);
            if (d != c) put(m, PVR_CMD_VERTEX, d, uvf[r->uv[6]], uvf[r->uv[7]]);
            put(m, PVR_CMD_VERTEX_EOL, c, uvf[r->uv[4]], uvf[r->uv[5]]);
        } else if (a->z != 0 || e->z != 0 || c->z != 0 || d->z != 0) {
            const TV *t[4] = { a, e, c, d }; a->u = uvf[r->uv[0]]; a->v = uvf[r->uv[1]]; e->u = uvf[r->uv[2]]; e->v = uvf[r->uv[3]]; c->u = uvf[r->uv[4]]; c->v = uvf[r->uv[5]];
            if (d != c) { d->u = uvf[r->uv[6]]; d->v = uvf[r->uv[7]]; }
            stat_quads++; clipped(m, t, d != c ? 4 : 3);
        }
    }
}
/* one way through all blocks: what has holes waits in the main memory for its list */
INL void blocks_to(const int m, const int lamp) {
    float lx = sinf(me->yaw), lz = cosf(me->yaw);
    for (int i = 0; i < nshown && (!split || stat_quads < spent); i++) {      /* near ones first: when it gets too much only the haze is empty */
        const BlockRec *b = &blocks[shown[i].b];
        static matrix_t m_ __attribute__((aligned(32)));
        memset(m_, 0, sizeof m_); m_[0][0] = m_[1][1] = m_[2][2] = b->scale; m_[3][0] = b->x; m_[3][1] = b->y; m_[3][2] = b->z; m_[3][3] = 1;
        int moves = shown[i].b >= (int)trk->nblock; mat_load(&view); mat_apply(moves ? &mover_m[shown[i].b - trk->nblock] : &m_);
        const int high = shown[i].d < (m & MIRROR ? 20 : split > 2 ? 30 : split ? 70 : 130), whole = shown[i].all, from = high ? corners[shown[i].b].high : 0; const int nv = (high ? corners[shown[i].b].end : corners[shown[i].b].low) - from;
        const VertRec *v = verts + b->vert + from; TV *t = cache + from;
        if (lamp && !moves && shown[i].d < (split > 2 ? 40 : 75)) for (int k = nv; k--; v++, t++) {         /* a cone of light before the car */
            project(m, v->x, v->y, v->z, t); uint32_t c = v->c; int l = 0;
            float dx = v->x * b->scale + b->x - me->x, dz = v->z * b->scale + b->z - me->z, f = dx * lx + dz * lz, s = fabsf(dx * lz - dz * lx), y = v->y * b->scale + b->y - me->y;
            if (f > -2 && f < 75) l = (int)(7.9f * clampf(1.4f - f / 55, 0, 1) * clampf(1.7f - s / (3 + f * 0.35f), 0, 1) * clampf(1.6f - y * 0.16f, 0.15f, 1));
            t->c = lut[l][0][c >> 11] | lut[l][1][c >> 5 & 63] | lut[l][2][c & 31]; t->s = 0;
        } else for (int k = nv; k--; v++, t++) {
            __builtin_prefetch(v + 8); project(m, v->x, v->y, v->z, t);
            uint32_t c = v->c; t->c = lut[0][0][c >> 11] | lut[0][1][c >> 5 & 63] | lut[0][2][c & 31]; t->s = 0;
        }
        const BatchRec *q = batches + b->batch + (high ? 0 : b->nhigh);
        for (int n = high ? b->nhigh : b->nlow; n--; q++) {
            if (texs[q->tex].alpha & 1) { if (whole) batch(m | HELD, 1, q); else batch(m | HELD, 0, q); }
            else if (whole) batch(m, 1, q); else batch(m, 0, q);
        }
        if (!(m & MIRROR) && sun_on && sun_cover < 1) {
            float x = b->x - cam[0], y = b->y - cam[1], z = b->z - cam[2], l = x * sun[0] + y * sun[1] + z * sun[2];
            if (!moves && l > -b->r && x * x + y * y + z * z - l * l < b->r * b->r) block_before_sun(b, high);
        }
    }
    mat_load(&view);
}
APART void draw_blocks(void) { held = &holes; if (lit_night) blocks_to(PLAIN, 1); else blocks_to(PLAIN, 0); }
APART void mirror_blocks(void) { held = &holes; blocks_to(MIRROR, 0); }

/* -------------------------------------------------------------- cars */
static struct { float u, v; uint32_t c; } *gloss; static float road_run;    /* what the corners of a car reflect; how far the surroundings went by */
APART void reflect(const CarVert *v, int n, const float *e, float power) {      /* e: the eye as the car sees it */
    float ex = e[0] * (1 / 127.0f), ey = e[1] * (1 / 127.0f), ez = e[2] * (1 / 127.0f); int most = (int)(255 * power); const uint32_t tint = lit_time == D_DUSK && !lit_rain ? 0xffa888 : 0xffffff;
    for (int i = 0; i < n; i++, v++) {
        __builtin_prefetch(v + 3); float f = v->n[0] * ex + v->n[1] * ey + v->n[2] * ez, up = 2 * f * v->n[1] * (1 / 127.0f) - e[1], k = f < 0 ? 0 : 1 - f;
        gloss[i].u = v->p[2] * (.20f / 4096) + v->p[0] * (.12f / 4096) + v->n[0] * (.16f / 127) + road_run; gloss[i].v = .5f - .44f * up;
        gloss[i].c = f < -.05f ? 0 : (uint32_t)(most * (.30f + .70f * k * k)) << 24 | tint;
    }
}
INL void rows(const int m, const TV *t, const uint16_t *i, int n, int whole) {
    if (whole) { stat_quads += n / 2; while (n--) { int k = *i++; const TV *a = &t[k & 0x7fff]; __builtin_prefetch(i + 8); put(m, k & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, a, a->u, a->v); } return; }
    const TV *a = NULL, *b = NULL; int have = 0;
    while (n--) {                                        /* at the edge each triangle by itself */
        int k = *i++; const TV *c = &t[k & 0x7fff];
        if (have >= 2) {
            if (a->z != 0 && b->z != 0 && c->z != 0) { if (!outside(m, a, b, c, c)) { stat_quads++; put(m, PVR_CMD_VERTEX, a, a->u, a->v); put(m, PVR_CMD_VERTEX, b, b->u, b->v); put(m, PVR_CMD_VERTEX_EOL, c, c->u, c->v); } }
            else if (a->z != 0 || b->z != 0 || c->z != 0) { const TV *p[3] = { a, b, c }; stat_quads++; clipped(m, p, 3); }
        }
        a = b; b = c; have = k & 0x8000 ? 0 : have + 1;
    }
}
INL void mesh_to(const int m, const CarHead *h, const MeshRec *r, const float *l, const float *e, float dim, int whole, float power) {      /* l, e: sun and eye as the car sees them */
    const CarVert *v = (const CarVert *)((const char *)h + r->at); const uint16_t *t = (const uint16_t *)((const char *)v + ((r->nv * sizeof *v + 3) & ~3)); int n = r->nv;
    if ((uint32_t)n > ncache) return;
    float hx = l[0] + e[0], hy = l[1] + e[1], hz = l[2] + e[2], hl = 31.99f * dim / (sqrtf(hx * hx + hy * hy + hz * hz) + 1e-6f) / 127, lk = 63 / 127.0f, lx = l[0] * lk, ly = l[1] * lk, lz = l[2] * lk; hx *= hl; hy *= hl; hz *= hl;
    TV *o = cache;
    for (int i = n; i--; v++, o++) {
        __builtin_prefetch(v + 3); project(m, v->p[0], v->p[1], v->p[2], o);
        float a = v->n[0], b = v->n[1], c = v->n[2]; int light = (int)(a * lx + b * ly + c * lz), shiny = (int)(a * hx + b * hy + c * hz);
        o->u = v->uv[0] * (1 / 4096.0f); o->v = v->uv[1] * (1 / 4096.0f); o->c = car_light[(v->n[1] + 128) >> 5][light < 0 ? 0 : light]; o->s = car_gloss[light <= 0 || shiny < 0 ? 0 : shiny];
    }
    rows(m, cache, t, r->ni, whole);
    if (m & MIRROR || power <= 0) return;
    v = (const CarVert *)((const char *)h + r->at); reflect(v, n, e, power); held = &shine;
    for (int i = 0, a; i < r->ni; i = a) {               /* the same rows once more, only those that show something */
        int some = 0, front = 1; for (a = i; a < r->ni; ) { int k = t[a++]; some |= gloss[k & 0x7fff].c != 0; front &= cache[k & 0x7fff].z != 0; if (k & 0x8000) break; }
        if (some && front) for (int j = i; j < a; j++) { int k = t[j] & 0x7fff; TV q = cache[k]; q.c = gloss[k].c; q.s = 0; q.z *= 1.0002f; put(HELD, t[j] & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &q, gloss[k].u, gloss[k].v); }
    }
}
APART void mesh(const CarHead *h, const MeshRec *r, const float *l, const float *e, float dim, int whole, float power) { mesh_to(PLAIN, h, r, l, e, dim, whole, power); }
APART void mirror_mesh(const CarHead *h, const MeshRec *r, const float *l, const float *e, float dim, int whole) { mesh_to(MIRROR, h, r, l, e, dim, whole, 0); }
static void axes(float yaw, float pitch, float roll, float *X, float *Y, float *Z) {      /* the car leans with the road */
    Z[0] = sinf(yaw); Z[1] = pitch; Z[2] = cosf(yaw); norm3(Z);
    X[0] = cosf(yaw); X[1] = roll; X[2] = -sinf(yaw); norm3(X);
    Y[0] = Z[1] * X[2] - Z[2] * X[1]; Y[1] = Z[2] * X[0] - Z[0] * X[2]; Y[2] = Z[0] * X[1] - Z[1] * X[0]; norm3(Y);
}
static void place_matrix(const float *X, const float *Y, const float *Z, const float *p, float s) {
    static matrix_t m __attribute__((aligned(32)));
    for (int k = 0; k < 3; k++) { m[0][k] = X[k] * s; m[1][k] = Y[k] * s; m[2][k] = Z[k] * s; m[3][k] = p[k]; m[k][3] = 0; }
    m[3][3] = 1; mat_load(&view); mat_apply(&m);
}
static int mirroring, env_on;
APART int before_eye(const float *p, float r) { return (p[0] - cam[0]) * D[0] + (p[1] - cam[1]) * D[1] + (p[2] - cam[2]) * D[2] - r > NEARZ; }
APART void wheels(const CarHead *h, const float *X, const float *Y, const float *Z, const float *p, const float *to, const float *l, const float *e, float d, float spin, float steer, int whole) {
    float beside = X[0] * to[0] + X[1] * to[1] + X[2] * to[2];
    const float turn[2][2] = { { cosf(steer * .45f), sinf(steer * .45f) }, { 1, 0 } }, cr = cosf(spin), sr = sinf(spin), edge = d > 30 ? 0 : -.12f;
    for (int w = 0; w < 4; w++) {
        const MeshRec *m = &h->mesh[2 + w]; if (!m->ni || (d > 9 && h->wheel[w][0] * beside < edge)) continue;      /* hidden by the body */
        float c[3], A[3], B[3], C[3], cs = turn[w >> 1][0], sn = turn[w >> 1][1];
        for (int k = 0; k < 3; k++) {
            c[k] = p[k] + X[k] * h->wheel[w][0] + Y[k] * h->wheel[w][1] + Z[k] * h->wheel[w][2];
            float ax = X[k] * cs - Z[k] * sn, az = Z[k] * cs + X[k] * sn;
            A[k] = ax; B[k] = Y[k] * cr + az * sr; C[k] = az * cr - Y[k] * sr;
        }
        place_matrix(A, B, C, c, 1 / 4096.0f); if (mirroring) mirror_mesh(h, m, l, e, .7f, whole); else mesh(h, m, l, e, .7f, whole, 0);
    }
}
APART void draw_car(int slot, float x, float y, float z, float yaw, float pitch, float roll, float spin, float steer) {
    const CarHead *h = models[slot].h; if (!h || !seen(x, y, z, 3)) return;
    float X[3], Y[3], Z[3], p[3] = { x, y, z }, l[3], e[3], to[3] = { cam[0] - x, cam[1] - y, cam[2] - z }, d = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    axes(yaw, pitch, roll, X, Y, Z); norm3(to); header_to(mirroring ? MIRROR : PLAIN, &h_car[slot]);
    for (int k = 0; k < 3; k++) p[k] += Y[k] * models[slot].lift;
#define TURNED(o, v) do { o[0] = X[0] * v[0] + X[1] * v[1] + X[2] * v[2]; o[1] = Y[0] * v[0] + Y[1] * v[1] + Y[2] * v[2]; o[2] = Z[0] * v[0] + Z[1] * v[1] + Z[2] * v[2]; } while (0)
    TURNED(l, sun); TURNED(e, to); place_matrix(X, Y, Z, p, 1 / 4096.0f);
    const int whole = before_eye(p, 3);                    /* the chip cuts at the edges; only what is behind the eye is our work */
    int far = (d > (mirroring ? 7 : split > 2 ? 7.5f : split ? 12 : 24)) && h->mesh[1].ni; const MeshRec *body = &h->mesh[far];
    if (mirroring) mirror_mesh(h, body, l, e, lit_rain ? .8f : 1, whole);
    else mesh(h, body, l, e, lit_rain ? .8f : 1, whole, env_on && !far ? clampf(1.6f - d / 20, 0, 1) * (lit_rain ? .62f : .50f) : 0);
    if (d < (mirroring ? 25 : split > 2 ? 15 : split ? 35 : 60)) if (!(far && split > 2 && h->mesh[2].nv > 60)) wheels(h, X, Y, Z, p, to, l, e, d, spin, steer, whole);      /* our own cars have them painted on the body for afar */
    mat_load(&view);
}

APART void draw_heli(void) {
    const CarHead *h = models[HELI].h; int in; if (!h || !heli.on || mirroring || !(in = seen(heli.x, heli.y, heli.z, 7))) return;
    float X[3], Y[3], Z[3], p[3] = { heli.x, heli.y, heli.z }, l[3], e[3], to[3] = { cam[0] - p[0], cam[1] - p[1], cam[2] - p[2] }, d = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    axes(heli.yaw, heli.pitch, -heli.roll, X, Y, Z); norm3(to); header_to(PLAIN, &h_car[HELI]); TURNED(l, sun); TURNED(e, to); place_matrix(X, Y, Z, p, 1 / 4096.0f);
    mesh(h, &h->mesh[0], l, e, lit_rain ? .8f : 1, in > 1, 0);
    for (int w = 0; w < 2; w++) {                        /* the big one lies, the small one stands */
        float c[3], A[3], B[3], C[3], s = w ? heli.spin * 2 : heli.spin, cs = cosf(s), sn = sinf(s); if (d > 120 && w) break;
        for (int k = 0; k < 3; k++) {
            c[k] = p[k] + X[k] * h->wheel[w][0] + Y[k] * h->wheel[w][1] + Z[k] * h->wheel[w][2];
            if (w) { A[k] = X[k]; B[k] = Y[k] * cs + Z[k] * sn; C[k] = Z[k] * cs - Y[k] * sn; } else { A[k] = X[k] * cs - Z[k] * sn; B[k] = Y[k]; C[k] = Z[k] * cs + X[k] * sn; }
        }
        place_matrix(A, B, C, c, 1 / 4096.0f); mesh(h, &h->mesh[2 + w], l, e, .7f, in > 1, 0);
    }
    mat_load(&view);
}

APART void draw_barrels(void) {
    const CarHead *h = models[HELI].h; int first = 1; if (!h || mirroring) return;
    for (int i = 0; i < NBARRELS; i++) {
        const Barrel *b = &barrels[i]; int in; if ((b->on != B_FALLS && b->on != B_ROLLS) || !(in = seen(b->x, b->y, b->z, 1))) continue;
        float X[3], Y[3], Z[3], p[3] = { b->x, b->y, b->z }, l[3], e[3], to[3] = { cam[0] - p[0], cam[1] - p[1], cam[2] - p[2] }; if (first) header_to(PLAIN, &h_car[HELI]); first = 0;
        axes(b->yaw, b->spin, b->on == B_FALLS ? b->age * 1.5f : 0, X, Y, Z); norm3(to); TURNED(l, sun); TURNED(e, to); place_matrix(X, Y, Z, p, 1 / 4096.0f); mesh(h, &h->mesh[4], l, e, 1, in > 1, 0);
    }
    if (!first) mat_load(&view);
}

/* ---------------------------------------------- sky, marks and smoke */
static float horizon(void) { return CY + F * D[1] / fmaxf(sqrtf(1 - D[1] * D[1]), 0.1f); }
APART void sky(void) {
    float h = horizon(), top = h - 330 * FS; head(&h_flat);
    float y[4] = { fminf(top, Y0), top, h - 60 * FS, h + 6 }; uint32_t c[4] = { c_zenith, c_zenith, mixc(c_horizon, c_zenith, .28f), c_horizon };
    for (int i = 0; i < 4; i++) { vert(PVR_CMD_VERTEX, X0, y[i], 0.00001f, 0, 0, c[i], 0); vert(i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, X1, y[i], 0.00001f, 0, 0, c[i], 0); }
    if (h < Y1) { for (int i = 0; i < 2; i++) { vert(PVR_CMD_VERTEX, X0, i ? Y1 : h + 5, 0.00001f, 0, 0, c_horizon, 0); vert(i ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, X1, i ? Y1 : h + 5, 0.00001f, 0, 0, c_horizon, 0); } }
    static float stars[90][3]; if (stars[0][1] == 0) for (int i = 0; i < 90; i++) { float a = i * 2.39996f, e = 0.08f + 0.9f * (float)(i * 37 % 90) / 90; stars[i][0] = sinf(a) * cosf(e); stars[i][1] = sinf(e); stars[i][2] = cosf(a) * cosf(e); }
    if (lit_night && !lit_rain) for (int i = 0; i < 90; i++) {
        const float *d = stars[i];
        float w = d[0] * D[0] + d[1] * D[1] + d[2] * D[2]; if (w < 0.2f) continue;
        float x = CX + F * (d[0] * R[0] + d[1] * R[1] + d[2] * R[2]) / w, q = CY - F * (d[0] * U[0] + d[1] * U[1] + d[2] * U[2]) / w, s = 0.8f + (i % 3) * 0.4f;
        uint32_t col = 0xff000000 | 0x202028 * (2 + i % 5); if (x < X0 + 2 || x > X1 - 2 || q < Y0 + 2 || q > Y1 - 2) continue;
        vert(PVR_CMD_VERTEX, x - s, q + s, .000012f, 0, 0, col, 0); vert(PVR_CMD_VERTEX, x, q - s, .000012f, 0, 0, col, 0); vert(PVR_CMD_VERTEX_EOL, x + s, q + s, .000012f, 0, 0, col, 0);
    }
}
/* the pictures of what is far away stand in a ring; near the ground they fade into the haze */
APART void panorama(void) {
    held = &holes; mat_load(&view);                      /* what is there is still that of the view before */
    static const float tint[NTIME][3] = { { 1, 1, 1 }, { 1, .70f, .60f }, { .26f, .29f, .42f } }, haze[NTIME] = { .62f, .66f, .5f }; const float r = 9000; int n = trk->npanel;
    TV t[4]; const float *w = tint[lit_time]; float k = haze[lit_time];
    for (int i = 0; i < n; i++) {
        for (int e = 0; e < 4; e++) {
            int right = e > 1, up = e == 1 || e == 2; float a = trk->angle + (i + right) * 2 * PI / n, m = up ? k * .12f : k, l = 1 - m;
            project(HELD, cam[0] + sinf(a) * r, cam[1] + (up ? trk->high : trk->low) * r, cam[2] + cosf(a) * r, &t[e]);
            t[e].u = right; t[e].v = !up; t[e].c = rgb(w[0] * l, w[1] * l, w[2] * l); t[e].s = rgb(chan(c_horizon, 16) * m, chan(c_horizon, 8) * m, chan(c_horizon, 0) * m) & 0xffffff;
        }
        if (t[0].z == 0 && t[2].z == 0) continue;
        if (t[0].z != 0 && t[2].z != 0 && outside(PLAIN, &t[0], &t[1], &t[2], &t[3])) continue;
        header_to(HELD, &h_panel[i]); quad(HELD, &t[0], &t[1], &t[2], &t[3]);
    }
}
APART void clouds(void) {
    static const float light[NTIME][3] = { { .85f, .87f, .9f }, { .85f, .5f, .4f }, { .10f, .12f, .18f } }, ring[4] = { 0, 14000, 30000, 62000 }, fade[4] = { 1, 1, .7f, 0 };
    static float drift; if (!eye_no) drift += 0.00004f; if (drift > 1) drift -= 1;
    const float *c = light[lit_time]; head(&h_cloud);
    for (int i = 0; i < 10; i++) for (int k = 0; k < 3; k++) {
        TV t[4];
        for (int e = 0; e < 4; e++) {
            int o = e == 1 || e == 2; float a = (i + (e > 1)) * 2 * PI / 10, r = ring[k + o], x = sinf(a) * r, z = cosf(a) * r, f = fade[k + o];
            project(PLAIN, cam[0] + x, cam[1] + 8000, cam[2] + z, &t[e]); t[e].u = x / 16000 + drift; t[e].v = z / 16000 + drift * .6f; t[e].c = rgb(c[0] * f, c[1] * f, c[2] * f); t[e].s = 0;
        }
        quad(PLAIN, &t[0], &t[1], &t[2], &t[3]);
    }
}
/* a picture that always faces us; u, v, k: its part of the sheet, and how much nearer it lies than it is; tall: longer downwards */
APART void sprite_of(float x, float y, float z, float r, uint32_t c, float u, float v, float k, float nearer, float tall) {
    TV t; if (mirroring) project(MIRROR, x, y, z, &t); else project(PLAIN, x, y, z, &t);
    if (t.w < 0.6f || t.w > far_) return;
    float s = r * F / t.w * (mirroring ? MK : 1), sx = t.x, sy = t.y, i = t.z * nearer, h = s * tall; if (sx < X0 - s || sx > X1 + s || sy < Y0 - h || sy > Y1 + h) return;
    vert(PVR_CMD_VERTEX, sx - s, sy + h, i, u, v + k, c, 0); vert(PVR_CMD_VERTEX, sx - s, sy - h, i, u, v, c, 0); vert(PVR_CMD_VERTEX, sx + s, sy + h, i, u + k, v + k, c, 0); vert(PVR_CMD_VERTEX_EOL, sx + s, sy - h, i, u + k, v, c, 0);
}
static void sprite(float x, float y, float z, float r, uint32_t c) { sprite_of(x, y, z, r, c, 0, 0, 1, 1, 1); }        /* a soft ball in the world */
#define NPUFF 64
#define NMARK 160
static struct { float x, y, z, r, t, vx, vz; uint32_t c; } puffs[NPUFF]; static int npuff;
static struct { float p[4][3]; float a; } marks[NMARK]; static int nmark; static float lastmark[NCAR][2][3]; static uint8_t marking[NCAR];
void render_reset(void) { memset(puffs, 0, sizeof puffs); memset(marks, 0, sizeof marks); memset(marking, 0, sizeof marking); }
static void tyres(float dt) {
    static float tick_; tick_ += dt; int now = tick_ > 0.05f; if (now) tick_ = 0;
    for (int i = 0; i < NPUFF; i++) if (puffs[i].t > 0) { puffs[i].t -= dt; puffs[i].r += dt * 1.6f; puffs[i].y += dt * 0.7f; puffs[i].x += puffs[i].vx * dt; puffs[i].z += puffs[i].vz * dt; }
    if (!now) return;
    for (int i = 0; i < NCAR; i++) {
        const Car *c = &cars[i]; float fx = sinf(c->yaw), fz = cosf(c->yaw); int skid = c->ground && c->skid > (lit_rain ? .6f : 0.25f) && c->on, dust = !lit_rain && c->ground && c->rough && fabsf(c->vf) > 9 && c->on;
        for (int s = 0; s < 2; s++) {
            float o = s ? 0.72f : -0.72f, x = c->x - fx * 1.35f + fz * o, z = c->z - fz * 1.35f - fx * o, y = c->y - c->pitch * 1.35f + c->roll * o + 0.03f, *l = lastmark[i][s];
            if (skid && marking[i]) {
                float w = 0.11f, *p = marks[nmark].p[0];
                float q[4][3] = { { l[0] - fz * w, l[1], l[2] + fx * w }, { l[0] + fz * w, l[1], l[2] - fx * w }, { x + fz * w, y, z - fx * w }, { x - fz * w, y, z + fx * w } };
                memcpy(p, q, sizeof q); marks[nmark].a = clampf(c->skid, 0, 1); nmark = (nmark + 1) % NMARK;
            }
            l[0] = x; l[1] = y; l[2] = z;
            int wet = lit_rain && c->ground && c->on && fabsf(c->vf) > 14; if (skid || dust || wet) { puffs[npuff].x = x; puffs[npuff].y = y + 0.2f; puffs[npuff].z = z; puffs[npuff].r = 0.35f; puffs[npuff].t = wet ? .42f : 0.7f; puffs[npuff].vx = c->vx * 0.25f; puffs[npuff].vz = c->vz * 0.25f; puffs[npuff].c = wet ? lit_night ? 0x404a5c : 0xb0b8c0 : dust ? 0x9c8462 : lit_night ? 0x606878 : 0xd8d8e0; npuff = (npuff + 1) % NPUFF; }
        }
        marking[i] = skid;
    }
}
APART void flat(const float p[4][3], uint32_t c, float lift) {
    TV t[4]; static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    for (int i = 0; i < 4; i++) { project(PLAIN, p[i][0], p[i][1], p[i][2], &t[i]); if (t[i].z != 0) t[i].z /= lift; else { t[i].x *= lift; t[i].y *= lift; } t[i].w *= lift; t[i].u = uv[i][0]; t[i].v = uv[i][1]; t[i].c = c; t[i].s = 0; }
    quad(PLAIN, &t[0], &t[1], &t[2], &t[3]);
}
static float glare;                                      /* how much of the sun is seen, slowly */
static int far_place(const float *d, float *x, float *y) {      /* of something endlessly far */
    float w = d[0] * D[0] + d[1] * D[1] + d[2] * D[2]; if (w < .3f) return 0;
    *x = CX + F * (d[0] * R[0] + d[1] * R[1] + d[2] * R[2]) / w; *y = CY - F * (d[0] * U[0] + d[1] * U[1] + d[2] * U[2]) / w; return 1;
}
static void on_screen(float x, float y, float s, float z, uint32_t c, float u, float v, float k) {
    vert(PVR_CMD_VERTEX, x - s, y + s, z, u, v + k, c, 0); vert(PVR_CMD_VERTEX, x - s, y - s, z, u, v, c, 0); vert(PVR_CMD_VERTEX, x + s, y + s, z, u + k, v + k, c, 0); vert(PVR_CMD_VERTEX_EOL, x + s, y - s, z, u + k, v, c, 0);
}
APART void sun_glow(void) {
    float x, y; if (lit_night || lit_rain || !far_place(sun, &x, &y)) return;
    head(&h_glow_add); on_screen(x, y, 190 * FS, .00007f, lit_time == D_DUSK ? 0x90ff8040 : 0x60fff0c0, 0, 0, 1); on_screen(x, y, 46 * FS, .00007f, 0xfffff0d0, 0, 0, 1);
}
APART void moon(void) {
    static const float at[3] = { -.49f, .42f, .76f }; float x, y; if (!lit_night || lit_rain || !far_place(at, &x, &y)) return;
    head(&h_glow_add); on_screen(x, y, 110 * FS, .00007f, 0x3890a8e0, 0, 0, 1);
    if (skypic[SKY_MOON].mem) { head(&skypic[SKY_MOON].h); on_screen(x, y, 25 * FS, .000072f, 0xffffffff, 0, 0, 1); }
}
/* does a mountain of the horizon stand before it: looks into the patterns of the picture as the chip does */
static int panel_before(const float *d) {
    if (!trk->npanel) return 0;
    float flat_ = sqrtf(d[0] * d[0] + d[2] * d[2]), up = d[1] / (flat_ + 1e-6f), a = atan2f(d[0], d[2]) - trk->angle; while (a < 0) a += 2 * PI;
    float t = a / (2 * PI) * trk->npanel, v = (trk->high - up) / (trk->high - trk->low); int n = (int)t; if (v < 0 || n >= trk->npanel) return 0;
    if (v > 1) return 1;
    const TexRec *q = &texs[trk->panel + n]; if (!(q->alpha & 1)) return 1;
    const uint8_t *book = file + trk->texdata + q->at; int side = q->side / 2, x = (int)((t - n) * q->side), y = (int)(v * (q->side - 1)), m = 0;
    for (int b = 0; b < 9; b++) m |= (y >> (b + 1) & 1) << 2 * b | (x >> (b + 1) & 1) << (2 * b + 1);
    int before = 1; for (int k = 1; k < side; k *= 2) before += k * k;             /* the small ones come first; the last texel has a block as well */
    int c = book[2048 + before + m]; return ((const uint16_t *)book)[c * 4 + (x & 1) * 2 + (y & 1)] >> 15;
}
/* light that wanders about in the lens, on the line from the sun through the middle */
APART void lens(float dt) {
    if (sun_on && sun_cover < 1 && panel_before(sun)) sun_cover = 1;
    float want = sun_on ? 1 - sun_cover : 0; glare += (want - glare) * fminf(1, dt * 11); if (glare < .02f || !sun_on || !fxpic.mem) return;
    static const struct { float at, size; uint32_t c; int ring; } spot[] = { { .42f, 26, 0x58ffd890, 0 }, { .72f, 44, 0x3080c0ff, 1 }, { 1.28f, 20, 0x5090ff90, 0 }, { 1.52f, 62, 0x34ffffff, 1 }, { 1.80f, 34, 0x48ff9060, 0 }, { 2.15f, 104, 0x2cffffff, 1 } };
    float dx = 320 - sunx, dy = 240 - suny, edge = clampf(1.25f - hypotf(dx, dy) / 520, 0, 1), k = glare * edge; int dusk = lit_time == D_DUSK;
    head(&fxpic.h); on_screen(sunx, suny, 120 * (.8f + .2f * glare), 4.0f, (uint32_t)(255 * glare) << 24 | (dusk ? 0xffd0a0 : 0xfff8e8), 0, 0, .5f);
    for (unsigned i = 0; i < sizeof spot / sizeof *spot; i++) if (spot[i].ring) on_screen(sunx + dx * spot[i].at, suny + dy * spot[i].at, spot[i].size, 4.0f, (uint32_t)((spot[i].c >> 24) * k) << 24 | (spot[i].c & 0xffffff), 0, .5f, .5f);
    head(&h_glow_add); for (unsigned i = 0; i < sizeof spot / sizeof *spot; i++) if (!spot[i].ring) on_screen(sunx + dx * spot[i].at, suny + dy * spot[i].at, spot[i].size, 4.0f, (uint32_t)((spot[i].c >> 24) * k) << 24 | (spot[i].c & 0xffffff), 0, 0, 1);
    on_screen(sunx, suny, 420, 4.0f, (uint32_t)(70 * k) << 24 | (dusk ? 0xff9858 : 0xfff0d0), 0, 0, 1);
}
APART void skid_marks(void) {
    head(&h_mark);
    for (int i = 0; i < NMARK; i++) if (marks[i].a > 0 && fabsf(marks[i].p[0][0] - cam[0]) + fabsf(marks[i].p[0][2] - cam[2]) < 110) flat((const float (*)[3])marks[i].p, (uint32_t)(marks[i].a * 150) << 24 | 0x101014, 0.998f);
}
APART void shadow(const Car *c) {
    float fx = sinf(c->yaw), fz = cosf(c->yaw), l = c->s.len * 0.62f, w = c->s.wid * 0.68f, q[4][3]; int s = c->seg, r; float a, b, gy = ground_at(c->x, c->z, &s, &a, &b, &r, NULL) + 0.04f;
    for (int k = 0; k < 4; k++) { float f = k == 0 || k == 3 ? -l : l, o = k < 2 ? -w : w; q[k][0] = c->x + fx * f + fz * o; q[k][2] = c->z + fz * f - fx * o; q[k][1] = gy + c->pitch * f + c->roll * o; }
    flat((const float (*)[3])q, lit_night || lit_rain ? 0xa0000000 : 0xff000000, 0.997f); if (!lit_night && !lit_rain && split < 3) flat((const float (*)[3])q, 0x80000000, 0.996f);
}
APART void smoke(void) { for (int i = 0; i < NPUFF; i++) if (puffs[i].t > 0) sprite(puffs[i].x, puffs[i].y, puffs[i].z, puffs[i].r, (uint32_t)(puffs[i].t * (lit_rain ? 90 : 130)) << 24 | puffs[i].c); }
/* first the soft light of all, then the stars, so that the chip changes its picture only once */
static struct { float x, y, z, r; uint32_t c; } star[48]; static int nstar;
APART void lamp(const Car *c, float side, int back, float size, float front) {
    float l = c->s.len * (back ? -0.51f : 0.51f), o = side * c->s.wid * 0.36f, fx = sinf(c->yaw), fz = cosf(c->yaw), x = c->x + fx * l + fz * o, y = c->y + 0.62f + c->pitch * l, z = c->z + fz * l - fx * o; uint32_t col = back ? (c->brake > 0.1f ? 0xffff2818 : 0x90ff2010) : 0xfffff0d0;
    sprite(x, y, z, size, col);
    if (lit_rain && !mirroring) sprite_of(x, y - 1.25f, z, size * .6f, (col & 0xffffff) | (back ? 0x60000000 : 0x78000000), 0, 0, 1, 1.03f, 2.6f);      /* on the wet road */
    if (!back && front > .75f && nstar < 48) { star[nstar].x = x + fx * .2f; star[nstar].y = y; star[nstar].z = z + fz * .2f; star[nstar].r = (front - .75f) * 4.4f; star[nstar++].c = 0xe0fff4e0; }
}
APART void beacon(const Car *c, int i) {                 /* red and blue on the roof, one after the other */
    static const uint32_t col[2] = { 0xffff2428, 0xff3060ff }; float h = models[i].h ? models[i].h->half[1] * 2 + 0.06f : 1.4f, fx = sinf(c->yaw), fz = cosf(c->yaw), t = g.t * 5 + i * 0.37f; int k = (int)t & 1; float on = 1 - (t - floorf(t)) * 0.6f, o = k ? 0.38f : -0.38f;
    sprite(c->x + fz * o - fx * 0.4f, c->y + h, c->z - fx * o - fz * 0.4f, (lit_night ? 1.9f : 1.1f) * on, col[k]); sprite(c->x + fz * o - fx * 0.4f, c->y + h, c->z - fx * o - fz * 0.4f, 0.3f * on, 0xffffffff);
}
APART void lamps(void) {
    header_to(mirroring ? MIRROR : PLAIN, &h_glow_add); nstar = 0;
    for (int i = 0; i < NCAR; i++) {
        const Car *c = &cars[i]; if (!c->on || (i == mine && (mirroring || ((g.view == V_BUMPER || g.view == V_COCKPIT) && !g.look))) || !seen(c->x, c->y, c->z, 4)) continue;
        float dx = cam[0] - c->x, dz = cam[2] - c->z, f = (dx * sinf(c->yaw) + dz * cosf(c->yaw)) / (hypotf(dx, dz) + 0.1f); int back = f < 0;
        if (c->siren > 0) beacon(c, i);
        if (!lit_night && !lit_rain && (!back || c->brake < 0.1f)) continue;
        float size = (back ? 0.38f : 0.55f) * fmaxf(fabsf(f), 0.3f); lamp(c, -1, back, size, f); lamp(c, 1, back, size, f);
    }
    if (nstar && fxpic.mem) { header_to(mirroring ? MIRROR : PLAIN, &fxpic.h); for (int i = 0; i < nstar; i++) sprite_of(star[i].x, star[i].y, star[i].z, star[i].r, star[i].c, .5f, 0, .5f, 1, 1); }
}
/* the spikes: once lying, once standing, and a red lamp at each end so that they are seen in time */
APART void draw_spikes(void) {
    static const float uv[4][2] = { { 0, 1 }, { 0, 0 }, { 1, 0 }, { 1, 1 } }; int any = 0;
    for (int i = 0; i < NSPIKES; i++) any |= spikes[i].on && seen(spikes[i].x, spikes[i].y, spikes[i].z, spikes[i].half + 1);
    if (!any) return;
    if (spikepic.mem) head(&spikepic.h); else head(&h_flat_tr);
    for (int i = 0; i < NSPIKES; i++) {
        const Spikes *s = &spikes[i]; float d = hypotf(s->x - cam[0], s->z - cam[2]); if (!s->on || d > 170) continue;
        const float rx = s->dz, rz = -s->dx, n = s->half / .19f; uint32_t c = lit_night ? d < 45 ? 0xffb0b0b4 : 0xff505058 : lit_time == D_DUSK || lit_rain ? 0xffb8aca8 : 0xffffffff;
        float away = (s->x - cam[0]) * s->dx + (s->z - cam[2]) * s->dz < 0 ? -1 : 1; int g_ = node_from(0, 1, s->along), r_; float l_, a_, ey[2];
        for (int k = 0; k < 2; k++) { float o = k ? s->half : -s->half; ey[k] = ground_at(s->x + rx * o, s->z + rz * o, &g_, &l_, &a_, &r_, NULL) + .03f + s->fall; }
        for (int up = 0; up < 2; up++) {
            TV t[4]; for (int k = 0; k < 4; k++) {
                int far = k == 1 || k == 2, right = k > 1; float o = right ? s->half : -s->half, f = up ? 0 : (far ? .24f : -.24f) * away; project(PLAIN, s->x + rx * o + s->dx * f, ey[right] + (up && far ? .34f : 0), s->z + rz * o + s->dz * f, &t[k]);
                if (t[k].z != 0) t[k].z *= up ? 1.003f : 1.002f;
                t[k].u = uv[k][0] * n; t[k].v = uv[k][1]; t[k].c = spikepic.mem ? c : 0xff303034; t[k].s = 0;
            }
            quad(PLAIN, &t[0], &t[1], &t[2], &t[3]);
        }
    }
    head(&h_glow_add); float on = fmodf(g.t, .5f) < .3f ? 1 : .35f;
    for (int i = 0; i < NSPIKES; i++) if (spikes[i].on) for (int k = -1; k < 2; k += 2) { const Spikes *s = &spikes[i]; float x = s->x + s->dz * s->half * k, z = s->z - s->dx * s->half * k; sprite(x, s->y + s->fall + .3f, z, .55f, (uint32_t)(230 * on) << 24 | 0xff3820); sprite(x, s->y + s->fall + .3f, z, .12f, 0xffffd0c0); }
}
/* the shadow under a barrel grows while it falls, with a red ring of light; then fire, sparks and smoke, all worked out from its age */
APART void barrel_light(void) {
    int any = 0; for (int i = 0; i < NBARRELS; i++) any |= barrels[i].on;
    if (!any) return;
    head(&h_glow);
    for (int i = 0; i < NBARRELS; i++) {
        const Barrel *b = &barrels[i];
        if (b->on == B_FALLS || b->on == B_ROLLS) { float up = b->y - b->floor, r = .8f + fminf(up, 15) * .06f, q[4][3]; for (int k = 0; k < 4; k++) { q[k][0] = b->x + (k == 0 || k == 3 ? -r : r); q[k][1] = b->floor + .05f; q[k][2] = b->z + (k < 2 ? -r : r); } flat((const float (*)[3])q, (uint32_t)(230 - fminf(up, 15) * 8) << 24, .996f); }
        else if (b->on == B_BURNS) for (int k = 0; k < 7; k++) {     /* the smoke comes a little later than the fire */
            float t = b->age - .12f - k * .05f, a = k * 2.4f + i; if (t <= 0) continue;
            float r = 1 + t * 2.4f, fade = 1 - t / 2.2f, o = .7f + t * 1.5f; if (fade > 0) sprite(b->x + sinf(a) * o, b->floor + .8f + t * (2 + k * .35f), b->z + cosf(a) * o, r, (uint32_t)(190 * fade * fminf(1, t * 6)) << 24 | (lit_night ? 0x141416 : 0x2c2a28));
        }
    }
    head(&h_glow_add);
    for (int i = 0; i < NBARRELS; i++) {
        const Barrel *b = &barrels[i]; if (!b->on) continue;
        if (b->on == B_FALLS) { float r = 1.6f + .5f * sinf(b->age * 18), q[4][3]; for (int k = 0; k < 4; k++) { q[k][0] = b->x + (k == 0 || k == 3 ? -r : r); q[k][1] = b->floor + .06f; q[k][2] = b->z + (k < 2 ? -r : r); } flat((const float (*)[3])q, 0xc0ff2010, .995f); }
        if (b->on != B_BURNS) { sprite(b->x, b->y + .5f, b->z, .5f, fmodf(b->age, .3f) < .18f ? 0xffff3018 : 0x40ff3018); continue; }
        float t = b->age, f = 1 - t / .85f; if (t < .16f) sprite(b->x, b->floor + 1, b->z, 6 - t * 14, (uint32_t)(255 * (1 - t / .16f)) << 24 | 0xfff4d8);
        if (f > 0) { for (int k = 0; k < 6; k++) { float a = k * 1.9f + i, o = .4f + t * 3.2f; sprite(b->x + sinf(a) * o, b->floor + .7f + t * (1.5f + k * .9f), b->z + cosf(a) * o, 1 + t * 2.4f, (uint32_t)(255 * f) << 24 | (k & 1 ? 0xff7818 : 0xffb040)); }
            float r = 7 + t * 5, q[4][3]; for (int k = 0; k < 4; k++) { q[k][0] = b->x + (k == 0 || k == 3 ? -r : r); q[k][1] = b->floor + .07f; q[k][2] = b->z + (k < 2 ? -r : r); } flat((const float (*)[3])q, (uint32_t)(200 * f) << 24 | 0xff9030, .996f); }
        if (t < 1.3f) for (int k = 0; k < 12; k++) { float a = k * 2.39996f, v = 4 + k % 4 * 2.2f, y = .5f + (6 + k % 3 * 2) * t - 7 * t * t; if (y > 0) sprite(b->x + sinf(a) * v * t, b->floor + y, b->z + cosf(a) * v * t, .16f, (uint32_t)(255 * (1 - t / 1.3f)) << 24 | 0xffc860); }
    }
}
/* the light of the helicopter: a cone in the air and a spot on the road; the disc of the rotor; red, green and white lamps */
APART void heli_light(void) {
    if (!heli.on || !models[HELI].h) return;
    float fx = sinf(heli.yaw), fz = cosf(heli.yaw), p[3] = { heli.x + fx * 1.3f, heli.y - .85f + heli.pitch * 1.3f, heli.z + fz * 1.3f }; int g_ = cars[heli.target].seg, r_; float l_, a_;
    if (heli.on == H_HERE) {
        const float r = 4.6f; uint32_t dark = lit_night ? 0x46 : lit_rain ? 0x34 : lit_time == D_DUSK ? 0x2c : 0x14; head(&h_beam); TV top, ring[2], mid[2];
        for (int i = 0; i <= 12; i++) {                  /* thinner towards the ground */
            float a = i * PI / 6, x = heli.lx + sinf(a) * r, z = heli.lz + cosf(a) * r, y = heli.ly + .1f, q = .35f; TV *o = &ring[i & 1], *m = &mid[i & 1];
            project(PLAIN, x, y, z, o); project(PLAIN, p[0] + (x - p[0]) * q, p[1] + (y - p[1]) * q, p[2] + (z - p[2]) * q, m); project(PLAIN, p[0], p[1], p[2], &top);
            o->c = 0x02f0f4ff; m->c = dark / 2 << 24 | 0xf0f4ff; top.c = dark << 24 | 0xf0f4ff; o->s = m->s = top.s = 0; o->u = o->v = m->u = m->v = top.u = top.v = 0;
            if (i) { quad(PLAIN, &top, &top, &mid[~i & 1], &mid[i & 1]); quad(PLAIN, &mid[i & 1], &mid[~i & 1], &ring[~i & 1], &ring[i & 1]); }
        }
        head(&h_glow_add); float q[4][3]; const float w = 6.6f;
        for (int k = 0; k < 4; k++) { q[k][0] = heli.lx + (k == 0 || k == 3 ? -w : w); q[k][2] = heli.lz + (k < 2 ? -w : w); q[k][1] = ground_at(q[k][0], q[k][2], &g_, &l_, &a_, &r_, NULL) + .06f; if (fabsf(q[k][1] - heli.ly) > 2.5f) q[k][1] = heli.ly + .06f; }
        uint32_t c = (lit_night ? 0x78u : lit_rain ? 0x90u : lit_time == D_DUSK ? 0x70u : 0x38u) << 24 | 0xf4f4ff; flat((const float (*)[3])q, c, .996f);
    } else head(&h_glow_add);
    float toward = ((cam[0] - p[0]) * (heli.lx - p[0]) + (cam[1] - p[1]) * (heli.ly - p[1]) + (cam[2] - p[2]) * (heli.lz - p[2])) / (hypotf(hypotf(cam[0] - p[0], cam[1] - p[1]), cam[2] - p[2]) * (hypotf(hypotf(heli.lx - p[0], heli.ly - p[1]), heli.lz - p[2])) + .1f);
    if (heli.on == H_HERE && toward > 0) sprite(p[0], p[1], p[2], .5f + toward * 1.5f, 0xffffffff);
    int blink = fmodf(heli.t, 1) < .12f; sprite(heli.x - fz * 1.1f, heli.y, heli.z + fx * 1.1f, .35f, 0xffff2020); sprite(heli.x + fz * 1.1f, heli.y, heli.z - fx * 1.1f, .35f, 0xff20ff50); if (blink) sprite(heli.x - fx * 6.4f, heli.y + 1.2f, heli.z - fz * 6.4f, 1.2f, 0xffffffff);
    sprite(heli.x, heli.y - 1.2f, heli.z, fmodf(heli.t, .8f) < .4f ? .9f : .2f, fmodf(heli.t, 1.6f) < .8f ? 0xffff3030 : 0xff4060ff);
    head(&h_flat_tr); float X[3], Y[3], Z[3]; axes(heli.yaw, heli.pitch, -heli.roll, X, Y, Z); TV m, b[2]; const CarHead *h = models[HELI].h; float o[3]; for (int k = 0; k < 3; k++) o[k] = (&heli.x)[k] + Y[k] * (h->wheel[0][1] + .08f) + Z[k] * h->wheel[0][2];
    project(PLAIN, o[0], o[1], o[2], &m); m.c = 0x20303438; m.s = 0; m.u = m.v = 0;
    for (int i = 0; i <= 14; i++) { float a = i * PI / 7, s = sinf(a) * 5, c = cosf(a) * 5; TV *e = &b[i & 1]; project(PLAIN, o[0] + X[0] * s + Z[0] * c, o[1] + X[1] * s + Z[1] * c, o[2] + X[2] * s + Z[2] * c, e); e->c = 0x38404448; e->s = 0; e->u = e->v = 0; if (i) quad(PLAIN, &m, &m, &b[~i & 1], &b[i & 1]); }
}
/* the rain falls in a box that goes with the camera; what leaves it comes in on the other side */
#define NDROP 230
#define NRING 40
APART void rain(float dt) {
    static float fall, was_[NHUMAN][3], go_[NHUMAN][3]; static uint32_t dice = 77; static struct { float x, y, z, t; } ring_[NHUMAN][NRING], *ring; float *was = was_[eye_no], *go = go_[eye_no]; ring = ring_[eye_no]; const int ndrop = split ? 80 : NDROP, nring = split ? 12 : NRING;
    const float wide = 26, high = 13; if (!eye_no) fall += dt * 17; if (fall > high * 64) fall -= high * 64;
    for (int k = 0; k < 3; k++) { float v = dt > 1e-4f ? (cam[k] - was[k]) / dt : 0; if (fabsf(v) > 130) v = 0; go[k] += (v - go[k]) * .3f; was[k] = cam[k]; }
    float e = 1 / 32.0f, sx = go[0] * e, sy = (17 + go[1]) * e, sz = go[2] * e; uint32_t c = lit_night ? 0x70a8b8d8 : 0x88e0e8f0;       /* as long as it moves while the shutter is open */
    head(&h_flat_tr);
    for (int i = 0; i < ndrop; i++) {
        float x = i * 7.317f, y = i * 3.913f - fall * (1 + (i & 3) * .07f), z = i * 11.731f;
        x -= cam[0]; y -= cam[1]; z -= cam[2]; x -= wide * floorf(x / wide + .5f); y -= high * floorf(y / high + .4f); z -= wide * floorf(z / wide + .5f);
        x += D[0] * 9 + cam[0]; y += cam[1]; z += D[2] * 9 + cam[2];
        TV a, b; project(PLAIN, x, y, z, &a); project(PLAIN, x + sx, y + sy, z + sz, &b); if (a.w < .9f || b.w < .5f || a.x < X0 - 20 || a.x > X1 + 20 || a.y < Y0 - 40 || b.y > Y1 + 10) continue;
        float w = fminf(a.z * 7, 2.0f), dx = b.y - a.y, dy = a.x - b.x, l = w / (sqrtf(dx * dx + dy * dy) + .1f); if (dx * dx + dy * dy > 200 * 200) continue;
        vert(PVR_CMD_VERTEX, a.x - dx * l, a.y - dy * l, a.z, 0, 0, c, 0); vert(PVR_CMD_VERTEX, a.x + dx * l, a.y + dy * l, a.z, 0, 0, c, 0); vert(PVR_CMD_VERTEX_EOL, b.x, b.y, b.z, 0, 0, (c & 0xffffff) | 0x10000000, 0);
    }
    if (!fxpic.mem) return;
    head(&fxpic.h);
    for (int i = 0; i < nring; i++) {                    /* rings on the road */
        ring[i].t += dt * 3.4f;
        if (ring[i].t >= 1 || hypotf(ring[i].x - cam[0], ring[i].z - cam[2]) > 45) {
            dice = dice * 1103515245 + 12345; float a = (dice >> 16 & 1023) / 1023.0f, b = (dice >> 6 & 1023) / 1023.0f; int s = me->seg, r_; float l, al;
            ring[i].x = cam[0] + D[0] * (3 + a * 26) + R[0] * (b - .5f) * (8 + a * 26); ring[i].z = cam[2] + D[2] * (3 + a * 26) + R[2] * (b - .5f) * (8 + a * 26); ring[i].y = ground_at(ring[i].x, ring[i].z, &s, &l, &al, &r_, NULL) + .02f; ring[i].t = b * .3f;
        }
        int k = (int)(ring[i].t * 4) & 3; const float w = .22f, x = ring[i].x, y = ring[i].y, z = ring[i].z; TV t[4]; static const float o[4][2] = { { -1, -1 }, { -1, 1 }, { 1, 1 }, { 1, -1 } };
        for (int j = 0; j < 4; j++) { project(PLAIN, x + o[j][0] * w, y, z + o[j][1] * w, &t[j]); t[j].z *= 1.002f; t[j].u = .5f + (k & 1) * .25f + (o[j][0] > 0) * .25f; t[j].v = .5f + (k >> 1) * .25f + (o[j][1] > 0) * .25f; t[j].c = 0xb0ffffff; t[j].s = 0; }
        if (t[0].z != 0 && t[1].z != 0 && t[2].z != 0 && t[3].z != 0) quad(PLAIN, &t[0], &t[1], &t[2], &t[3]);
    }
}
static const uint32_t who_colour[NHUMAN] = { 0xffff4030, 0xff4088ff, 0xff40d860, 0xffffc830 };
static int shine_to[NHUMAN];                             /* where the reflections of each view end */
static void name_balls(void) {                           /* over the cars of the other players */
    head(&h_glow); for (int h = 0; h < g.party; h++) { const Car *c = &cars[g.who[h].car]; if (c != me && c->on && seen(c->x, c->y, c->z, 4)) { sprite(c->x, c->y + 2.3f, c->z, .42f, who_colour[h]); sprite(c->x, c->y + 2.3f, c->z, .16f, 0xffffffff); } }
}
static void see_through(float dt) {
    mat_load(&view);
    if (trk->clouds && !lit_rain) clouds();
    sun_glow(); moon();
    skid_marks(); head(&h_glow);
    for (int i = 0; i < NCAR; i++) if (cars[i].on && models[i].h && seen(cars[i].x, cars[i].y, cars[i].z, 3)) shadow(&cars[i]);
    if (!split) give(&shine);
    else { int a = eye_no ? shine_to[eye_no - 1] : 0, n = shine_to[eye_no] - a; if (n > 0) pvr_prim(shine.from + a, n * 32); }
    head(&h_glow);
    draw_spikes(); head(&h_glow); smoke(); lamps(); barrel_light(); heli_light(); if (lit_rain) rain(dt);
    if (split) name_balls(); else lens(dt);
}
/* ------------------------------------------------------------ mirror */
typedef struct { float F, cam[3], R[3], U[3], D[3], far_, high; matrix_t view; } Eye; static Eye ahead __attribute__((aligned(32))), behind __attribute__((aligned(32))), eyes[NHUMAN] __attribute__((aligned(32)));
static void eye_keep(Eye *e) { e->F = F; memcpy(e->cam, cam, 12); memcpy(e->R, R, 12); memcpy(e->U, U, 12); memcpy(e->D, D, 12); e->far_ = far_; e->high = half_high; memcpy(e->view, view, sizeof view); }
static void eye_use(const Eye *e) { F = e->F; memcpy(cam, e->cam, 12); memcpy(R, e->R, 12); memcpy(U, e->U, 12); memcpy(D, e->D, 12); far_ = e->far_; half_high = e->high; memcpy(view, e->view, sizeof view); mat_load(&view); }
int mirror_on(void) { return !g.party && mirror_mode < 2 && !g.attract && !g.look && (g.state == S_GRID || g.state == S_DRIVE) && (g.view == V_COCKPIT || g.view == V_BUMPER || (mirror_mode == 1 && (g.view == V_CHASE || g.view == V_FAR))); }
static void show_cars(void);
APART void mirror(void) {
    const Car *c = &cars[0]; float fx = sinf(c->yaw), fz = cosf(c->yaw), from[3] = { c->x - fx * 1.2f, c->y + 1.25f, c->z - fz * 1.2f }, to[3] = { from[0] - fx * 10, from[1] - .15f - c->pitch * 10, from[2] - fz * 10 };
    eye_keep(&ahead); F = 390; far_ = 125; half_high = 80; look(from, to, c->roll * .7f); mirroring = 1; find_blocks();
    mirror_cut(0); held = &holes; mirror_cut(1); header_to(MIRROR, &h_flat);
    float h = MY + (horizon() - 240) * MK; TV t = { .s = 0, .z = 24 }; const float y[4] = { 0, h, h, 64 }; const uint32_t q[4] = { mixc(c_horizon, c_zenith, .5f), c_horizon, mixc(c_horizon, 0xff303830, .45f), mixc(c_horizon, 0xff303830, .6f) };
    for (int i = 0; i < 4; i++) { t.y = clampf(y[i], 0, 64); t.c = q[i]; t.x = MX - 128; put(PLAIN, PVR_CMD_VERTEX, &t, 0, 0); t.x = MX + 128; put(PLAIN, i & 1 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t, 0, 0); }
    mirror_blocks(); show_cars();
    mirroring = 0; eye_keep(&behind); eye_use(&ahead);
}
APART void mirror_lights(void) { eye_use(&behind); mirroring = 1; mirror_cut(0); lamps(); mirroring = 0; eye_use(&ahead); }

/* ----------------------------------------------------------- overlay */
static float zed; static const pvr_poly_hdr_t *now;
static void use(const pvr_poly_hdr_t *h) { if (now != h) { head(h); now = h; } zed += 0.01f; }
/* the letters of a game are for what is large; characters are UTF-8, up to U+00FF */
static int glyph(const char **s) { int c = (uint8_t)*(*s)++; if ((c == 0xc2 || c == 0xc3) && ((uint8_t)**s & 0xc0) == 0x80) c = (c & 3) << 6 | ((uint8_t)*(*s)++ & 63); return c >= 160 ? c - 64 : c == 183 ? 95 : c >= 32 && c < 127 ? c - 32 : 0; }
static int big_fits(float size, const char *s) { if (!has_big || size < .65f) return 0; while (*s) if (!widths[1][glyph(&s)]) return 0; return 1; }
static float width_of(int big, float size, const char *s) { float w = 0; while (*s) w += widths[big][glyph(&s)]; return w * size; }
static float squeeze(float size) { return size * .82f; }     /* they are wider */
float text_width(float size, const char *s) { s = word(s); return big_fits(size, s) ? width_of(1, squeeze(size), s) : width_of(0, size, s); }
static void letters(int big, float x, float y, float k, uint32_t c, const char *s) {
    while (*s) {
        int i = glyph(&s), w = widths[big][i]; float u = (i % 16) * 32 / 512.0f, v = (i / 16) * 40 / 512.0f, U1 = u + 31.5f / 512, V1 = v + 39.5f / 512;
        if (i) { vert(PVR_CMD_VERTEX, x, y + 39.5f * k, zed, u, V1, c, 0); vert(PVR_CMD_VERTEX, x, y, zed, u, v, c, 0); vert(PVR_CMD_VERTEX, x + 31.5f * k, y + 39.5f * k, zed, U1, V1, c, 0); vert(PVR_CMD_VERTEX_EOL, x + 31.5f * k, y, zed, U1, v, c, 0); }
        x += w * k;
    }
}
float text(float x, float y, float size, uint32_t c, const char *fmt, ...) {
    char b[96]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    const char *s = word(b); int big = big_fits(size, s); if (big) { y += 40 * (size - squeeze(size)) * .5f; size = squeeze(size); }
    use(big ? &h_big : &h_font); letters(big, x + 1.5f, y + 1.5f, size, (c >> 25) << 24, s); zed += 0.01f; letters(big, x, y, size, c, s);
    return x + width_of(big, size, s);
}
void picture(const Pic *p, float x0, float y0, float x1, float y1, uint32_t c) {
    if (!p->mem) return;
    use(&p->h); vert(PVR_CMD_VERTEX, x0, y1, zed, 0, 1, c, 0); vert(PVR_CMD_VERTEX, x0, y0, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX, x1, y1, zed, 1, 1, c, 0); vert(PVR_CMD_VERTEX_EOL, x1, y0, zed, 1, 0, c, 0);
}
void turned_picture(const Pic *p, float x, float y, float h, float angle, uint32_t c) {
    if (!p->mem) return;
    float a = cosf(angle) * h, b = sinf(angle) * h; use(&p->h);
    vert(PVR_CMD_VERTEX, x - a - b, y + a - b, zed, 0, 1, c, 0); vert(PVR_CMD_VERTEX, x - a + b, y - a - b, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX, x + a - b, y + a + b, zed, 1, 1, c, 0); vert(PVR_CMD_VERTEX_EOL, x + a + b, y - a + b, zed, 1, 0, c, 0);
}
void center(float x, float y, float size, uint32_t c, const char *s) { text(x - text_width(size, s) / 2, y, size, c, "%s", s); }
void box(float x0, float y0, float x1, float y1, uint32_t a, uint32_t b) {
    use(&h_flat_tr); vert(PVR_CMD_VERTEX, x0, y1, zed, 0, 0, b, 0); vert(PVR_CMD_VERTEX, x0, y0, zed, 0, 0, a, 0); vert(PVR_CMD_VERTEX, x1, y1, zed, 0, 0, b, 0); vert(PVR_CMD_VERTEX_EOL, x1, y0, zed, 0, 0, a, 0);
}
void line(float x0, float y0, float x1, float y1, float w, uint32_t c) {
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy) + 1e-3f, nx = -dy / l * w / 2, ny = dx / l * w / 2;
    use(&h_flat_tr); vert(PVR_CMD_VERTEX, x0 + nx, y0 + ny, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX, x0 - nx, y0 - ny, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX, x1 + nx, y1 + ny, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX_EOL, x1 - nx, y1 - ny, zed, 0, 0, c, 0);
}
void dot(float x, float y, float r, uint32_t c) {
    use(&h_flat_tr); static const float o[8][2] = { { -1, .4f }, { -1, -.4f }, { -.4f, 1 }, { -.4f, -1 }, { .4f, 1 }, { .4f, -1 }, { 1, .4f }, { 1, -.4f } };
    for (int i = 0; i < 8; i++) vert(i == 7 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, x + o[i][0] * r, y + o[i][1] * r, zed, 0, 0, c, 0);
}
void clock_text(char *b, float t) { int c = (int)(t * 100); sprintf(b, "%d:%02d.%02d", c / 6000, c / 100 % 60, c % 100); }
void minimap(const TrackEntry *t, float x, float y, float size, int with) {
    float k = size / 240;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < 64; i++) {
        const int8_t *a = t->map[i], *b = t->map[(i + 1) & 63];
        line(x + a[0] * k, y - a[1] * k, x + b[0] * k, y - b[1] * k, pass ? 2.5f : 6, pass ? 0xfff0f0f0 : 0x90101418);
    }
    if (!with) return;
#define ON_MAP(q) x + ((q)->x - map0[0]) * maps * size / 2, y - ((q)->z - map0[1]) * maps * size / 2
    for (int i = 0; i < NCAR && g.party; i++) if (cars[i].on && !cars[i].human && cars[i].role != R_CIVIL) dot(ON_MAP(&cars[i]), 3.5f, cars[i].role == R_COP ? 0xff3868ff : 0xffb0b8c0);
    for (int h = 0; h < g.party; h++) { const Car *c = &cars[g.who[h].car]; if (!c->on) continue; if (c->role == R_COP) dot(ON_MAP(c), 7.5f, fmodf(g.t, .5f) < .25f ? 0xffff3028 : 0xff3868ff); dot(ON_MAP(c), 5, who_colour[h]); }
    if (!g.party) {
    for (int i = g.ncar - 1; i >= 0; i--) if (cars[i].on && !(g.mode == M_PATROL && cars[i].done && i)) dot(x + (cars[i].x - map0[0]) * maps * size / 2, y - (cars[i].z - map0[1]) * maps * size / 2, i ? 4 : 5.5f, i ? 0xff58c8ff : 0xffff3020);
    for (int i = COP; i < NCAR; i++) if (cars[i].on && cars[i].cop != C_WRECK && g.mode != M_PATROL) dot(x + (cars[i].x - map0[0]) * maps * size / 2, y - (cars[i].z - map0[1]) * maps * size / 2, 4, cars[i].siren > 0 ? fmodf(g.t, .4f) < .2f ? 0xffff3028 : 0xff3868ff : 0xff3050a0);
    }
    for (int i = 0; i < NSPIKES; i++) if (spikes[i].on) dot(x + (spikes[i].x - map0[0]) * maps * size / 2, y - (spikes[i].z - map0[1]) * maps * size / 2, 3, 0xffffb830);
    for (int i = 0; i < NBARRELS; i++) if (barrels[i].on == B_FALLS || barrels[i].on == B_ROLLS) dot(x + (barrels[i].x - map0[0]) * maps * size / 2, y - (barrels[i].z - map0[1]) * maps * size / 2, 4, 0xffff3020);
    if (heli.on) { float hx = x + (heli.x - map0[0]) * maps * size / 2, hy = y - (heli.z - map0[1]) * maps * size / 2, a = heli.t * 9, s = sinf(a) * 6, c = cosf(a) * 6; line(hx - s, hy - c, hx + s, hy + c, 2, 0xffffffff); line(hx - c, hy + s, hx + c, hy - s, 2, 0xffffffff); }
    float gx, gy, gz, w; if (!g.party && ghost_at(cars[0].laptime, &gx, &gy, &gz, &w)) dot(x + (gx - map0[0]) * maps * size / 2, y - (gz - map0[1]) * maps * size / 2, 4, 0xc0ffffff);
}
APART void hud_police(void) {
    const Car *c = &cars[0]; char b[40]; const float d = mirror_on() ? 58 : 0;
    if (g.wanted) {
        int blink = fmodf(g.t, .5f) < .25f; box(220, 14 + d, 420, 52 + d, 0xa0101620, 0xa0101620); text(232, 20 + d, .5f, blink ? 0xffff5048 : 0xff5080ff, "POLICE");
        for (int i = 0; i < 5; i++) { float k = clampf(g.heat - i, 0, 1), x = 308 + i * 21; box(x, 24 + d, x + 17, 42 + d, 0x80303840, 0x80303840); if (k > 0) box(x, 24 + d, x + 17 * k, 42 + d, 0xffffb830, 0xffff4020); }
        if (g.lost > .2f) { box(220, 54 + d, 420, 60 + d, 0x80303840, 0x80303840); box(220, 54 + d, 220 + 40 * fminf(g.lost, 5), 60 + d, 0xff80e0a0, 0xff80e0a0); }
    }
    if (heli.on == H_HERE && g.mode != M_PATROL) { text(24, 114, .42f, heli.lit ? 0xffffffff : 0xff98a0b0, "HELICOPTER"); box(24, 134, 134, 140, 0xa0303840, 0xa0303840); box(24, 134, 24 + 110 * clampf(heli.left / 45, 0, 1), 140, 0xffc0d8ff, heli.lit ? 0xffffffff : 0xff6080b0); }
    if (c->flat > 0) { center(320, 432, .45f, 0xffff7040, "FLAT TYRES"); box(260, 456, 380, 462, 0xa0303840, 0xa0303840); box(260, 456, 260 + 120 * fminf(c->flat / 9, 1), 462, 0xffff7040, 0xffff4020); }
    if (g.bust > .02f) { center(320, 92 + d, .7f, 0xffff4030, "KEEP MOVING"); box(220, 124 + d, 420, 136 + d, 0xa0303840, 0xa0303840); box(220, 124 + d, 220 + 200 * g.bust, 136 + d, 0xffff3020, 0xffc01010); }
    if (c->hold > 0 && !g.busted) { sprintf(b, "HELD  %d", (int)c->hold + 1); center(320, 200, .9f, 0xffffb830, b); }
    if (c->tickets && g.mode != M_GETAWAY) text(24, 90, .45f, 0xffff8070, "TICKETS  %d/3", c->tickets);
}
APART void hud_patrol(void) {
    const Car *c = &cars[0], *o = NULL; char b[40]; const float d_ = mirror_on() ? 58 : 0; int t = (int)g.left;
    sprintf(b, "%d:%02d", t / 60, t % 60); center(320, 14 + d_, 1.2f, g.left < 15 && fmodf(g.left, .5f) < .25f ? 0xffff4030 : 0xffffffff, b); sprintf(b, "STOPPED %d/%d", g.stopped, g.ncar - 1); text(616 - text_width(.6f, b), 20, .6f, 0xffffffff, "%s", b);
    for (int i = 1; i < g.ncar; i++) if (!cars[i].done && (!o || fabsf(gap_to(c, &cars[i])) < fabsf(gap_to(c, o)))) o = &cars[i];
    text(24, 46, .45f, heli.strips ? 0xffffffff : 0xff707880, "SPIKES  %d", heli.strips); text(24, 68, .45f, heli.on ? 0xffffb830 : heli.calls ? 0xffffffff : 0xff707880, "HELICOPTER  %d", heli.calls);
    if (!o) return;
    float d = gap_to(c, o), a = wrap(atan2f(o->x - c->x, o->z - c->z) - c->yaw), s = sinf(a), k = cosf(a), x = 320, y = 84 + d_;
    line(x - s * 16, y + k * 16, x + s * 16, y - k * 16, 5, 0xffffb830); line(x + s * 16, y - k * 16, x + s * 4 + k * 10, y - k * 4 + s * 10, 5, 0xffffb830); line(x + s * 16, y - k * 16, x + s * 4 - k * 10, y - k * 4 - s * 10, 5, 0xffffb830);
    text(346, 72 + d_, .55f, 0xffffffff, "%d m", (int)fabsf(d)); if (fabsf(d) < 60) { box(270, 108 + d_, 370, 116 + d_, 0xa0303840, 0xa0303840); box(270, 108 + d_, 270 + 100 * clampf(o->health, 0, 1), 116 + d_, 0xffff4020, 0xffff4020); }
}
static void needle(float x, float y, float r, float turn) {   /* 0 is below, then clockwise */
    float a = PI + turn, s = sinf(a), k = cosf(a); line(x - s * r * .16f, y + k * r * .16f, x + s * r * .74f, y - k * r * .74f, 5, 0x80000000); line(x - s * r * .16f, y + k * r * .16f, x + s * r * .74f, y - k * r * .74f, 3, 0xffff5020); dot(x, y, r * .09f, 0xff282830);
}
APART int hud_dials(const Car *c, int kmh) {             /* those of a game */
    char b[32]; int far = c->s.top * 3.6f > 246, night = lit_time == D_NIGHT, own = carpic[P_REVS].mem != NULL; const Pic *s = &dialpic[(far ? P_400 : P_250) + night], *r = own ? &carpic[P_REVS + night] : &dialpic[P_7000 + night];
    if (!game_dials || !s->mem || !r->mem) return 0;
    float x = 570, y = 402, h = 64; box(x - h, y - h - 26, x + h, y - h, 0xb0101620, 0xb0101620); sprintf(b, "%d", kmh); text(x - 56, y - h - 25, .6f, 0xffffffff, "%s", b); text(x + 10, y - h - 20, .42f, 0xffc0c8d0, "km/h");
    picture(s, x - h, y - h, x + h, y + h, 0xffffffff); needle(x, y, h, kmh * (300 / (far ? 400.0f : 250.0f)) * PI / 180);
    x = 450; y = 414; h = 52; box(x - h, y - h - 26, x + h, y - h, 0xb0101620, 0xb0101620); text(x - 8, y - h - 26, .66f, 0xffffb830, "%c", c->vf < -0.5f ? 'R' : '0' + c->gear);
    picture(r, x - h, y - h, x + h, y + h, 0xffffffff); needle(x, y, h, clampf(c->rpm, 0, 1.05f) * (own ? highest : 7000) * .04f * PI / 180);
    return 1;
}
APART void cockpit(const Car *c) {
    uint32_t l = lit_time == D_NIGHT ? 0xff707890 : lit_time == D_DUSK ? 0xffe0b8a0 : 0xffffffff; float y = shake * 60;
    picture(&carpic[P_DASH], 0, y, 640, 480 + y, l); turned_picture(&carpic[P_WHEEL], 274, 432 + y, 151, c->steer * 1.9f, l);
}
/* drops on the windscreen, and in the cockpit two wipers that take them away */
APART void windscreen(int wipers) {
    static struct { float x, y, r, t; } drop[44]; static float last, turn; static uint32_t dice = 5; float dt = clampf(g.t - last, 0, .1f), was = turn; last = g.t; turn = 1.15f * sinf(g.t * 3.4f);
    static const float px[2] = { 150, 400 }, py = 372; float lo = fminf(was, turn) - .03f, hi = fmaxf(was, turn) + .03f, fast_ = fabsf(cars[0].vf) * .9f;
    use(&h_glow);
    for (int i = 0; i < 44; i++) {
        drop[i].t -= dt; int gone = drop[i].t <= 0 || drop[i].y < -10;
        if (wipers) for (int k = 0; k < 2; k++) { float a = atan2f(drop[i].x - px[k], py - drop[i].y), l = hypotf(drop[i].x - px[k], drop[i].y - py); if (l < 262 && l > 40 && a > lo && a < hi) gone = 1; }
        if (gone) { dice = dice * 1103515245 + 12345; drop[i].x = (dice >> 8 & 1023) * .625f; drop[i].y = (dice >> 18 & 1023) * (wipers ? .32f : .46f); drop[i].r = 4 + (dice >> 5 & 7) * .8f; drop[i].t = .5f + (dice >> 12 & 63) * .04f; }
        drop[i].x += (drop[i].x - 320) * fast_ * .004f * dt; drop[i].y -= fast_ * .5f * dt; float a = fminf(1, drop[i].t * 3), x = drop[i].x, y = drop[i].y, q = drop[i].r;
        on_screen(x, y - q * .2f, q * 1.4f, zed, (uint32_t)(150 * a) << 24 | 0x10181e, 0, 0, 1); on_screen(x + q * .1f, y + q * .35f, q * .75f, zed + .005f, (uint32_t)(125 * a) << 24 | (lit_night ? 0x606c88 : 0xc8d4dc), 0, 0, 1);
    }
    if (wipers) for (int k = 0; k < 2; k++) { float s = sinf(turn), c = cosf(turn), x = px[k], y = py; line(x, y, x + s * 150, y - c * 150, 5, 0xff14161a); line(x + s * 40, y - c * 40, x + s * 262, y - c * 262, 7, 0xe00c0e12); }
}
APART void hud_dial(const Car *c, int kmh) {
    char b[32]; float x = 548, y = 388; box(x - 76, y - 74, x + 78, y + 72, 0x00000000, 0x90000000);
    for (int i = 0; i < 24; i++) {
        float a = -2.2f + i * 4.4f / 23, on = c->rpm * 23 >= i, s = sinf(a), k = cosf(a);
        line(x + s * 54, y - k * 54, x + s * 68, y - k * 68, 6, on ? i > 19 ? 0xffff3020 : 0xffffb830 : 0x70404850);
    }
    sprintf(b, "%d", kmh); center(x, y - 26, 1.15f, 0xffffffff, b); center(x, y + 14, .42f, 0xffc0c8d0, "km/h");
    text(x - 9, y + 32, .8f, 0xffffb830, "%c", c->vf < -0.5f ? 'R' : '0' + c->gear);
}
void hud(void) {
    const Car *c = &cars[0]; char b[32]; int kmh = (int)(fabsf(c->vf) * 3.6f + 0.5f); if (g.view == V_FLIGHT) return;
    if (lit_rain && !g.look && (g.view == V_COCKPIT || g.view == V_BUMPER)) windscreen(in_cockpit() && carpic[P_DASH].mem);
    if (in_cockpit()) cockpit(c);
    if (mirror_on()) { line(190, 0, 190, 67, 4, 0xff181a20); line(450, 0, 450, 67, 4, 0xff181a20); line(188, 66, 452, 66, 4, 0xff181a20); }
    if (!hud_dials(c, kmh)) hud_dial(c, kmh);
    /* times */
    clock_text(b, g.t); text(24, 20, .62f, 0xffffffff, "%s", b);
    if (g.mode == M_TRIAL) { clock_text(b, c->lap ? c->laptime : 0); text(24, 44, .5f, 0xffc0c8d0, "LAP %d  %s", c->lap > 0 ? c->lap : 1, b); if (g.ghosttime > 0) { clock_text(b, g.ghosttime); text(24, 64, .5f, 0xff80e0a0, "BEST  %s", b); } }
    else if (g.mode == M_PATROL) hud_patrol();
    else if (g.mode == M_GETAWAY) { text(24, 44, .62f, 0xffc0c8d0, "LAP %d/%d", (int)clampf(c->lap, 1, g.laps), g.laps); sprintf(b, "%d", (int)g.score); text(612 - text_width(1.0f, b), 16, 1.0f, 0xffffffff, "%s", b); text(612 - text_width(.42f, "POINTS"), 52, .42f, 0xffc0c8d0, "POINTS"); }
    else {
        if (g.mode == M_RACE) text(24, 44, .62f, 0xffc0c8d0, "LAP %d/%d", (int)clampf(c->lap, 1, g.laps), g.laps); else { int in = 0; for (int i = 0; i < g.ncar; i++) in += !cars[i].out; text(24, 44, .62f, 0xffc0c8d0, "%d CARS LEFT", in); }
        if (c->best > 0) { clock_text(b, c->best); text(24, 68, .45f, 0xff80e0a0, "BEST  %s", b); }
        float e = text(498, 14, 1.5f, 0xffffffff, "%d", c->place); text(e + 2, 40, .7f, 0xffc0c8d0, "/%d", g.ncar);
    }
    hud_police();
    minimap(track_entry(g.track), 84, 386, 116, 1);
    float want = cosf(wrap(c->yaw - atan2f(D[0], D[2]))); (void)want;
    float fx, fz; ahead_of(c->seg, &fx, &fz); if (c->vf > 4 && (sinf(c->yaw) * fx + cosf(c->yaw) * fz) * g.dir < -0.3f) center(320, 120, .9f, 0xffff4030, "WRONG WAY");
    if (g.state == S_GRID && g.count >= 1) { sprintf(b, "%d", (int)g.count); center(320, 150, 2.6f, 0xffffb830, b); }
    if (g.message > 0) center(320, 160, 1.2f, (uint32_t)(clampf(g.message * 2, 0, 1) * 255) << 24 | 0xffffff, g.text);
}

/* ---------------------------------------------------- several players */
static void view_of(int v, float *r) { const int n = g.party; r[0] = n > 2 && v & 1 ? 320 : 0; r[2] = n > 2 ? r[0] + 320 : 640; r[1] = (n > 2 ? v > 1 : v) ? 256 : 0; r[3] = r[1] + 224; }
static struct { int view, look; float camyaw; } alone;   /* what belongs to the whole game while one of them looks */
static void sit_down(int v) {                            /* all that follows is for the eyes of player v */
    float r[4]; view_of(v, r); X0 = r[0]; Y0 = r[1]; X1 = r[2]; Y1 = r[3]; CX = (X0 + X1) / 2; CY = (Y0 + Y1) / 2; FS = split > 2 ? .52f : .66f; half_wide = (X1 - X0) / 2; half_high = (Y1 - Y0) / 2;
    const Human *h = &g.who[v]; mine = watched(v); me = &cars[mine]; eye_no = v; g.view = h->view; g.look = h->look; g.camyaw = h->camyaw;
}
static void stand_up(void) { X0 = Y0 = 0; X1 = 640; Y1 = 480; CX = 320; CY = 240; FS = 1; half_wide = 320; half_high = 240; me = &cars[0]; mine = eye_no = 0; cut = 0; g.view = alone.view; g.look = alone.look; g.camyaw = alone.camyaw; }
static void gauge(float x, float y, float w, float k, uint32_t a, uint32_t b) { box(x, y, x + w, y + 7, 0xb0303840, 0xb0303840); if (k > 0) box(x, y, x + w * fminf(k, 1), y + 7, a, b); }
static void hud_one(int v) {
    float r[4]; view_of(v, r); const Human *h = &g.who[v]; const Car *c = &cars[watched(v)], *own = &cars[h->car]; const int n = g.party, four = n == 4; const float x0 = r[0] + (r[0] > 0 ? four && v == 3 ? 54 : 12 : n == 2 && v ? 100 : 22), x1 = r[2] - (r[2] < 640 ? four ? 54 : 12 : 22),      /* round the map */
         y0 = r[1] + (r[1] > 0 ? 6 : 14), y1 = r[3] - (r[3] > 470 ? 14 : 6), cx = (r[0] + r[2]) / 2; char b[40];
    int kmh = (int)(fabsf(c->vf) * 3.6f + .5f), police = h->role == R_COP; box(x0, y0 + 3, x0 + 5, y0 + 23, who_colour[v], who_colour[v]);
    if (police) {
        text(x0 + 12, y0, .52f, 0xffffffff, "ARRESTS  %d", h->arrests); text(x0 + 12, y0 + 24, .4f, heli.strips ? 0xffffffff : 0xff707880, "SPIKES  %d", heli.strips); text(x0 + 12, y0 + 41, .4f, heli.on ? 0xffffb830 : heli.calls ? 0xffffffff : 0xff707880, "HELICOPTER  %d", heli.calls);
        const Car *o = NULL; for (int i = 0; i < g.ncar; i++) if (offender(i) && !cars[i].done && !cars[i].out && (!o || fabsf(gap_to(c, &cars[i])) < fabsf(gap_to(c, o)))) o = &cars[i];
        if (o) {
            float d = gap_to(c, o), a = wrap(atan2f(o->x - c->x, o->z - c->z) - c->yaw), s = sinf(a) * .8f, k = cosf(a) * .8f, x = x1 - 74, y = y0 + 16;
            line(x - s * 16, y + k * 16, x + s * 16, y - k * 16, 4, 0xffffb830); line(x + s * 16, y - k * 16, x + s * 4 + k * 10, y - k * 4 + s * 10, 4, 0xffffb830); line(x + s * 16, y - k * 16, x + s * 4 - k * 10, y - k * 4 - s * 10, 4, 0xffffb830);
            sprintf(b, "%d m", (int)fabsf(d)); text(x1 - text_width(.46f, b), y0 + 4, .46f, 0xffffffff, "%s", b); if (fabsf(d) < 80) gauge(x1 - 90, y0 + 34, 90, o->health, 0xffff4020, 0xffff4020);
        }
    } else {
        if (g.mode == M_KNOCKOUT) { int in = 0; for (int i = 0; i < g.ncar; i++) in += !cars[i].out; text(x0 + 12, y0, .52f, 0xffffffff, "%d CARS LEFT", in); } else text(x0 + 12, y0, .52f, 0xffffffff, "LAP %d/%d", (int)clampf(own->lap, 1, g.laps), g.laps);
        if (!own->out) { sprintf(b, "%d", own->place); float w = text_width(1.1f, b); char t[8]; sprintf(t, "/%d", g.ncar); float q = text_width(.5f, t); text(x1 - w - q - 2, y0 - 6, 1.1f, 0xffffffff, "%s", b); text(x1 - q, y0 + 14, .5f, 0xffc0c8d0, "%s", t); }
        if (g.cops && !own->done) { text(x0 + 12, y0 + 24, .4f, own->safe > 0 ? 0xff80e0a0 : 0xffc0c8d0, own->safe > 0 ? "SAFE FOR NOW" : "STAY FREE"); gauge(x0 + 12, y0 + 44, 90, own->safe > 0 ? own->safe / 13 : own->health, own->safe > 0 ? 0xff80e0a0 : own->health < .35f && fmodf(g.t, .4f) < .2f ? 0xffffffff : 0xffffb830, own->safe > 0 ? 0xff50a070 : 0xffff5020); }
        else if (own->tickets) text(x0 + 12, y0 + 24, .4f, 0xffff8070, "TICKETS  %d", own->tickets);
    }
    sprintf(b, "%d", kmh); text(x1 - 26 - text_width(.8f, b), y1 - 38, .8f, 0xffffffff, "%s", b); text(x1 - 18, y1 - 38, .8f, 0xffffb830, "%c", c->vf < -.5f ? 'R' : '0' + c->gear); gauge(x1 - 90, y1 - 7, 90, c->rpm, c->rpm > .85f ? 0xffff3020 : 0xffffb830, c->rpm > .85f ? 0xffff3020 : 0xffff7020);
    if (c->flat > 0) { center(cx, y1 - 26, .42f, 0xffff7040, "FLAT TYRES"); gauge(cx - 40, y1 - 7, 80, c->flat / 9, 0xffff7040, 0xffff4020); }
    if (own->hold > 0) { sprintf(b, "HELD  %d", (int)own->hold + 1); center(cx, r[1] + 100, .7f, 0xffffb830, b); }
    float fx, fz; ahead_of(c->seg, &fx, &fz); if (!police && c == own && c->vf > 4 && (sinf(c->yaw) * fx + cosf(c->yaw) * fz) * g.dir < -.3f) center(cx, r[1] + 102, .65f, 0xffff4030, "WRONG WAY");
    if (g.state == S_GRID && g.count >= 1) { sprintf(b, "%d", (int)g.count); center(cx, r[1] + 66, 1.6f, 0xffffb830, b); if (g.count > 1.2f) center(cx, r[1] + 134, .5f, who_colour[v], police ? "YOU ARE THE POLICE" : g.cops ? "GET THROUGH" : "FIRST OVER THE LINE"); }
    if (h->message > 0) { float k = .75f, w = text_width(k, h->text), room = r[2] - r[0] - 30; if (w > room) k *= room / w; center(cx, r[1] + 74, k, (uint32_t)(clampf(h->message * 2, 0, 1) * 255) << 24 | 0xffffff, h->text); }
}
void hud_party(void) {
    char b[40], t[24]; const int n = g.party; for (int v = 0; v < n; v++) hud_one(v);
    box(0, 224, 640, 256, 0xff101620, 0xff080a10); line(0, 224, 640, 224, 2, 0xff303840); line(0, 256, 640, 256, 2, 0xff303840); if (n > 2) line(320, 0, 320, 480, 4, 0xff101620);
    clock_text(t, g.t); text(n == 2 ? 100 : 24, 228, .55f, 0xffffffff, "%s", t);
    if (g.left > 0) { sprintf(b, "%d s LEFT", (int)g.left + 1); text(616 - text_width(.55f, b), 228, .55f, fmodf(g.left, .5f) < .25f ? 0xffff5040 : 0xffffffff, "%s", b); }
    else if (g.cops) { sprintf(b, "ARREST %d OF %d", g.arrests, g.quota); text(616 - text_width(.55f, b), 228, .55f, 0xffff9070, "%s", b); }
    if (n == 3) {                                        /* the corner that is free */
        box(322, 257, 640, 480, 0xff101620, 0xff182030); minimap(track_entry(g.track), 404, 368, 150, 1); int k = 0;
        for (int p = 1; p <= g.ncar; p++) for (int i = 0; i < g.ncar; i++) if (cars[i].place == p && k < 6) { int h = cars[i].human; float y = 272 + k++ * 28; text(494, y, .48f, h ? who_colour[h - 1] : 0xffc0c8d0, "%d", p); if (h) { sprintf(b, "PLAYER %d", h); text(520, y, .44f, who_colour[h - 1], "%s", b); } else text(520, y, .44f, 0xffc0c8d0, "RIVAL"); }
        for (int h = 0; h < n; h++) if (g.who[h].role == R_COP && k < 7) { float y = 272 + k++ * 28; sprintf(b, "PLAYER %d", h + 1); text(520, y, .44f, who_colour[h], "%s", b); text(494, y, .48f, fmodf(g.t, .5f) < .25f ? 0xffff3028 : 0xff3868ff, "P"); }
    } else { float x = n == 2 ? 50 : 320, s = n == 2 ? 74 : 84; if (n == 4) box(x - 48, 194, x + 48, 286, 0x90101620, 0x90101620); minimap(track_entry(g.track), x, 240, s, 1); }
}
uint32_t player_colour(int h) { return who_colour[h & 3]; }

/* ------------------------------------------------------------- frame */
#ifdef RA_TOUR
static uint64_t part[8], part_at; static int part_n;
static void did(int k) { uint64_t t = timer_us_gettime64(); if (k >= 0) part[k] += t - part_at; part_at = t; if (k == 5 && ++part_n == 240) { printf("RA parts: find %d sky+blocks %d cars %d mirror+holes %d glow %d hud %d us\n", (int)(part[0] / 240), (int)(part[1] / 240), (int)(part[2] / 240), (int)(part[3] / 240), (int)(part[4] / 240), (int)(part[5] / 240)); part_n = 0; memset(part, 0, sizeof part); } }
#else
#define did(k) ((void)0)
#endif
static void show_cars(void) {
    for (int i = 0; i < NCAR; i++) { const Car *c = &cars[i]; if (c->on && !(i == mine && (mirroring || ((g.view == V_BUMPER || g.view == V_COCKPIT) && !g.look)))) draw_car(i, c->x, c->y, c->z, c->yaw, c->pitch - clampf(c->gas * 0.012f - c->brake * 0.025f, -.03f, .03f) * (g.view != V_SHOW), c->roll + c->turn * c->vf * 0.0016f, c->spin, c->steer); }
    float x, y, z, w; if (!mirroring && g.mode == M_TRIAL && cars[0].lap && ghost_at(cars[0].laptime, &x, &y, &z, &w) && hypotf(x - cars[0].x, z - cars[0].z) > 4) draw_car(0, x, y, z, w, 0, 0, 0, 0);
    draw_heli(); draw_barrels();
}
void render_frame(void (*overlay)(void), float dt, int scene) {
    stat_quads = stat_corners = 0; scene = scene && trk; did(-1);
    static int lit_for; const int many = scene && g.party && !g.attract ? g.party : 0; split = many; if (lit_for != many) lit_time = -1; lit_for = many; if (many) { alone.view = g.view; alone.look = g.look; alone.camyaw = g.camyaw; }
    if (scene) { if (lit_time != g.time || lit_rain != g.rain) daylight(g.time, g.rain); road_run += cars[0].vf * dt * .035f; road_run -= floorf(road_run); moving += dt; if (moving > 86400) moving = 0;
        if (!many) { camera(dt); find_blocks(); } tyres(dt); }
    did(0);
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    if (many) {
        env_on = many < 3 && skypic[lit_rain * 2 + lit_night].mem != NULL; cut = 2 << 16;
        for (int v = 0; v < many; v++) {
            sit_down(v); camera(dt); find_blocks(); view_cut(0); held = &holes; view_cut(1); did(0); sky(); if (trk->npanel) panorama(); spent = stat_quads + (many > 2 ? 1000 : 2200); draw_blocks(); did(1);
            held = &shine; if (env_on) header_to(HELD, &skypic[lit_rain * 2 + lit_night].h);
            show_cars(); shine_to[v] = shine.at - shine.from; eye_keep(&eyes[v]); did(2);
        }
        stand_up();
    } else if (scene) {
        sky(); if (trk->npanel) panorama(); draw_blocks(); did(1); env_on = skypic[lit_rain * 2 + lit_night].mem != NULL;
        held = &shine; if (env_on) header_to(HELD, &skypic[lit_rain * 2 + lit_night].h);
        show_cars(); did(2); if (mirror_on()) mirror();
    } else { head(&h_flat); vert(PVR_CMD_VERTEX, 0, 480, .001f, 0, 0, 0xff080a10, 0); vert(PVR_CMD_VERTEX, 0, 0, .001f, 0, 0, 0xff182030, 0); vert(PVR_CMD_VERTEX, 640, 480, .001f, 0, 0, 0xff080a10, 0); vert(PVR_CMD_VERTEX_EOL, 640, 0, .001f, 0, 0, 0xff182030, 0); }
    pvr_list_finish();
    if (scene) { pvr_list_begin(PVR_LIST_PT_POLY); give(&holes); pvr_list_finish(); }
    did(3);
    pvr_list_begin(PVR_LIST_TR_POLY);
    if (many) { cut = 2 << 16; for (int v = 0; v < many; v++) { sit_down(v); eye_use(&eyes[v]); view_cut(0); see_through(dt); } shine.at = shine.from; stand_up(); }
    else if (scene) { see_through(dt); if (mirror_on()) mirror_lights(); }
    did(4);
    now = NULL; zed = 10; if (overlay) overlay();
    pvr_list_finish(); did(5);
    pvr_scene_finish();
}

/* ------------------------------------------------------------- start */
/* sorts the corners of each block: first those only for afar, then those of both shapes, then those only for close by */
static int sort_corners(void) {
    const uint32_t n = trk->nblock + trk->nmover; free(corners); corners = malloc(n * sizeof *corners); uint16_t *to = malloc(trk->biggest * 2 + 2); uint8_t *use = malloc(trk->biggest + 1); VertRec *old = malloc((trk->biggest + 1) * sizeof *old);
    const int ok = corners && to && use && old;
    for (uint32_t i = 0; ok && i < n; i++) {
        const BlockRec *b = &blocks[i]; const BatchRec *q = batches + b->batch; VertRec *v = (VertRec *)verts + b->vert; int at[4] = { 0 }, nb = b->nhigh + b->nlow; memset(use, 0, b->nvert); corners[i].low = b->nvert; corners[i].high = 0; corners[i].end = b->nvert; if (b->nvert > trk->biggest) continue;
        for (int k = 0; k < nb; k++) for (int j = 0; j < q[k].n; j++) for (int c = 0; c < 4; c++) use[quads[q[k].quad + j].v[c]] |= k < b->nhigh ? 2 : 1;
        static const uint8_t place[4] = { 3, 0, 2, 1 }; int from[4], sum = 0;      /* what nothing uses comes last */
        for (int k = 0; k < b->nvert; k++) at[place[use[k]]]++;
        for (int k = 0; k < 4; k++) { from[k] = sum; sum += at[k]; }
        corners[i].low = from[2]; corners[i].high = from[1]; corners[i].end = from[3]; memcpy(old, v, b->nvert * sizeof *v);
        for (int k = 0; k < b->nvert; k++) { to[k] = from[place[use[k]]]++; v[to[k]] = old[k]; }
        for (int k = 0; k < nb; k++) for (int j = 0; j < q[k].n; j++) for (int c = 0; c < 4; c++) { uint16_t *w = (uint16_t *)&quads[q[k].quad + j].v[c]; *w = to[*w]; }
    }
    free(to); free(use); free(old); return ok;
}
static void header(pvr_poly_hdr_t *h, int list, pvr_ptr_t tex, int fmt, int w, int hh, int mip, int fog, int add) {
    pvr_poly_cxt_t c;
    if (!tex) pvr_poly_cxt_col(&c, list);
    else { pvr_poly_cxt_txr(&c, list, fmt, w, hh, tex, PVR_FILTER_BILINEAR); c.txr.mipmap = mip; c.txr.env = list == PVR_LIST_OP_POLY ? PVR_TXRENV_MODULATE : PVR_TXRENV_MODULATEALPHA; }
    c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = fog ? PVR_FOG_TABLE : PVR_FOG_DISABLE;
    if (list == PVR_LIST_TR_POLY) c.depth.write = PVR_DEPTHWRITE_DISABLE;
    if (add) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; }
    pvr_poly_compile(h, &c);
}
int render_init(const uint8_t *ui) {
    pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1280 * 1024, 0, 0, 1, 3, 0 };
    if (pvr_init(&p) < 0) return -1;
    pvr_set_zclip(0.000001f);                            /* the sky is farther than usual */
    for (int i = 0; i < 256; i++) uvf[i] = i / 64.0f;
    holes.most = 9000; shine.most = 7000; holes.at = holes.from = memalign(32, (holes.most + 1) * 32); shine.at = shine.from = memalign(32, (shine.most + 1) * 32); if (!holes.from || !shine.from) return -1;
    fontmem = pvr_mem_malloc(512 * 512 * 2); glowmem = pvr_mem_malloc(32 * 32 * 2); if (!fontmem || !glowmem) return -1;
    memcpy(widths[0], ui + 128 + 4, 192); pvr_txr_load_ex(ui + 128 + 224, fontmem, 512, 512, PVR_TXRLOAD_16BPP);
    static uint16_t ball[32 * 32] __attribute__((aligned(32)));
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { float d = hypotf(x - 15.5f, y - 15.5f) / 15.5f, a = clampf(1 - d, 0, 1); ball[y * 32 + x] = (uint16_t)(a * a * (3 - 2 * a) * 15.4f) << 12 | 0xfff; }
    pvr_txr_load_ex(ball, glowmem, 32, 32, PVR_TXRLOAD_16BPP);
    int fmt = PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED;
    header(&h_flat, PVR_LIST_OP_POLY, NULL, 0, 0, 0, 0, 0, 0); header(&h_flat_tr, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, 0, 0); header(&h_mark, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, 1, 0);
    header(&h_beam, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, 0, 1); header(&h_font, PVR_LIST_TR_POLY, fontmem, fmt, 512, 512, 0, 0, 0); header(&h_glow, PVR_LIST_TR_POLY, glowmem, fmt, 32, 32, 0, 0, 0); header(&h_glow_add, PVR_LIST_TR_POLY, glowmem, fmt, 32, 32, 0, 0, 1);
    return 0;
}
void render_font(const uint8_t *f) {
    if (memcmp(f, "RLG1", 4) || !(bigmem = pvr_mem_malloc(512 * 512 * 2))) return;
    memcpy(widths[1], f + 4, 192); pvr_txr_load_ex(f + 224, bigmem, 512, 512, PVR_TXRLOAD_16BPP); has_big = 1;
    header(&h_big, PVR_LIST_TR_POLY, bigmem, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED, 512, 512, 0, 0, 0);
}
void pic_free(Pic *p) { if (p->mem) pvr_mem_free(p->mem); p->mem = NULL; }
int pic_load(Pic *p, const void *data, int side, int kind) {
    int how = kind & 3; uint32_t bytes = how == 2 ? side * side * 2 : 2048 + side * side / 4; if (p->mem && (p->side != side || p->kind != kind)) pic_free(p);
    if (!p->mem && !(p->mem = pvr_mem_malloc((bytes + 31) & ~31))) return -1;
    p->side = side; p->kind = kind; pvr_txr_load(data, p->mem, (bytes + 31) & ~31);
    int fmt = (how == 1 ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED | (how == 2 ? 0 : PVR_TXRFMT_VQ_ENABLE); header(&p->h, PVR_LIST_TR_POLY, p->mem, fmt, side, side, 0, 0, kind >> 2);
    if (kind & 4) { pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, fmt, side, side, p->mem, PVR_FILTER_BILINEAR); c.txr.env = PVR_TXRENV_MODULATEALPHA; c.txr.uv_clamp = PVR_UVCLAMP_V; c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.write = PVR_DEPTHWRITE_DISABLE; c.depth.comparison = PVR_DEPTHCMP_GEQUAL; c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; pvr_poly_compile(&p->h, &c); }
    return 0;
}
void render_drop_track(void) {
    if (texmem) pvr_mem_free(texmem);
    free(h_tex); free(alpha_block); texmem = NULL; h_tex = NULL; alpha_block = NULL; file = NULL; trk = NULL; lit_time = -1;
}
int render_track(uint8_t *f) {
    render_drop_track(); track_use(f); file = f; uint32_t n = trk->ntex;
    blocks = (void *)(f + trk->blocks); verts = (void *)(f + trk->verts); batches = (void *)(f + trk->batches); quads = (void *)(f + trk->quads); texs = (void *)(f + trk->textable);
    uint32_t need = trk->biggest > 9000 ? trk->biggest : 9000;
    if (need > ncache) { free(cache); cache = memalign(32, need * sizeof(TV)); free(gloss); gloss = malloc(need * sizeof *gloss); ncache = cache && gloss ? need : 0; }
    h_tex = memalign(32, n * sizeof *h_tex); alpha_block = calloc(trk->nblock + trk->nmover, 1); movers = (void *)(f + trk->movers); texmem = pvr_mem_malloc(trk->texbytes);
    if (!sort_corners() || !ncache || !h_tex || !alpha_block || !texmem || n > MAXTEX) { render_drop_track(); return -1; }
    pvr_txr_load(f + trk->texdata, texmem, trk->texbytes);
    for (uint32_t i = 0; i < n; i++) header(&h_tex[i], texs[i].alpha & 1 ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY, (pvr_ptr_t)((char *)texmem + texs[i].at), (texs[i].alpha & 1 ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE, texs[i].side, texs[i].side, PVR_MIPMAP_ENABLE, 1, 0);
    for (uint32_t i = 0; i < trk->nblock + trk->nmover; i++) for (int k = 0; k < blocks[i].nhigh + blocks[i].nlow; k++) alpha_block[i] |= texs[batches[blocks[i].batch + k].tex].alpha & 1;
    for (int i = 0; i < trk->npanel; i++) {
        const TexRec *t = &texs[trk->panel + i]; pvr_poly_cxt_t c;
        pvr_poly_cxt_txr(&c, PVR_LIST_PT_POLY, (t->alpha & 1 ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE, t->side, t->side, (pvr_ptr_t)((char *)texmem + t->at), PVR_FILTER_BILINEAR);
        c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = PVR_TXRENV_MODULATEALPHA; c.txr.uv_clamp = PVR_UVCLAMP_UV; c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.gen.specular = PVR_SPECULAR_ENABLE;
        pvr_poly_compile(&h_panel[i], &c);
    }
    if (trk->clouds) { const TexRec *t = &texs[trk->clouds]; header(&h_cloud, PVR_LIST_TR_POLY, (pvr_ptr_t)((char *)texmem + t->at), PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE, t->side, t->side, PVR_MIPMAP_ENABLE, 0, 1); }
    float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };                    /* as make.py does it */
    for (int i = 0; i < 64; i++) for (int k = 0; k < 2; k++) { float v = node[i * nnode / 64].p[k * 2]; lo[k] = fminf(lo[k], v); hi[k] = fmaxf(hi[k], v); }
    for (int k = 0; k < 2; k++) map0[k] = (lo[k] + hi[k]) / 2;
    maps = 1 / fmaxf(fmaxf(hi[0] - lo[0], hi[1] - lo[1]) / 2, 1) * (120 / 120.0f);
    render_reset();
    return 0;
}
int render_car(int slot, CarHead *h, int skin) {
    Model *m = &models[slot];
    if (m->tex) pvr_mem_free(m->tex);
    if (m->h != h) free(m->h);
    m->tex = NULL; m->h = h; if (!h) return -1;
    uint32_t each = (h->skinbytes + 31) & ~31, last = 0;
    for (int k = 0; k < 6; k++) { uint32_t e = h->mesh[k].at + ((h->mesh[k].nv * sizeof(CarVert) + 3) & ~3) + ((h->mesh[k].ni * 2 + 3) & ~3); if (h->mesh[k].ni && e > last) last = e; }
    last = (last + 31) & ~31; m->skin = skin % h->nskin;
    if (!(m->tex = pvr_mem_malloc(each))) { m->h = NULL; free(h); return -1; }
    pvr_txr_load((char *)h + last + each * m->skin, m->tex, each);
    pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE, h->side, h->side, m->tex, PVR_FILTER_BILINEAR);
    c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = PVR_TXRENV_MODULATE; c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_TABLE; c.gen.specular = PVR_SPECULAR_ENABLE;
    pvr_poly_compile(&h_car[slot], &c);
    /* the wheels stand on the road */
    float low = 1e9f; for (int w = 0; w < 4; w++) { const MeshRec *r = &h->mesh[2 + w]; const CarVert *v = (void *)((char *)h + r->at); for (int i = 0; i < r->nv && r->ni; i++) low = fminf(low, h->wheel[w][1] + v[i].p[1] / 4096.0f); }
    if (low > 1e8f) { const CarVert *v = (void *)((char *)h + h->mesh[0].at); for (int i = 0; i < h->mesh[0].nv; i++) low = fminf(low, v[i].p[1] / 4096.0f); }
    m->lift = -low;
    return 0;
}
