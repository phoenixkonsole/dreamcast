/* Drawing with the PowerVR2. A track is a row of blocks with their own scale; the matrix unit turns whole numbers
   straight into places on the screen. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "render.h"
#include "lang.h"

#define NEARZ 0.35f
#define APART static __attribute__((noinline))      /* all in one is too much for the registers of the SH4 */
#define MAXTEX 1000
int stat_quads; Model models[NCAR]; const Catalog *catalog; float showyaw;
static uint8_t *file; static const BlockRec *blocks; static const VertRec *verts; static const BatchRec *batches; static const QuadRec *quads; static const TexRec *texs;
static pvr_ptr_t texmem; static pvr_poly_hdr_t *h_tex; static uint8_t *alpha_block;
static pvr_poly_hdr_t h_car[NCAR], h_flat, h_flat_tr, h_font, h_glow, h_glow_add, h_mark, h_panel[16], h_cloud;
static pvr_ptr_t fontmem, bigmem, glowmem; static uint8_t widths[2][192]; static pvr_poly_hdr_t h_big; static int has_big;
Pic carpic[NCARPIC], dialpic[NDIAL]; int highest, game_dials = 1; static const MoverRec *movers;
static matrix_t view __attribute__((aligned(32)));
static float F, cam[3], R[3], U[3], D[3], far_, uvf[256];
static float map0[2], maps;

typedef struct { float x, y, w, u, v; uint32_t c, s; } TV;     /* x and y still times w */
static TV *cache; static uint32_t ncache;

/* ------------------------------------------------------------ output */
static inline void vert(uint32_t flags, float x, float y, float z, float u, float v, uint32_t c, uint32_t s) {
    pvr_vertex_t *o = pvr_dr_target();
    o->flags = flags; o->x = x; o->y = y; o->z = z; o->u = u; o->v = v; o->argb = c; o->oargb = s;
    pvr_dr_commit(o);
}
static void head(const pvr_poly_hdr_t *h) { pvr_prim(h, sizeof *h); }
static uint32_t mixc(uint32_t a, uint32_t b, float t) {
    uint32_t r = 0;
    for (int s = 0; s < 32; s += 8) r |= (uint32_t)((float)((a >> s) & 255) + ((float)((b >> s) & 255) - (float)((a >> s) & 255)) * t) << s;
    return r;
}
static inline void out(uint32_t f, const TV *t) { float z = 1.0f / t->w; vert(f, t->x * z, t->y * z, z, t->u, t->v, t->c, t->s); }
APART void clipped(const TV *const *t, int n) {
    TV o[8]; int m = 0;
    for (int i = 0; i < n; i++) {
        const TV *a = t[i], *b = t[i + 1 < n ? i + 1 : 0];
        if (a->w >= NEARZ) o[m++] = *a;
        if ((a->w >= NEARZ) != (b->w >= NEARZ)) {
            float k = (NEARZ - a->w) / (b->w - a->w);
            o[m++] = (TV){ a->x + (b->x - a->x) * k, a->y + (b->y - a->y) * k, NEARZ, a->u + (b->u - a->u) * k, a->v + (b->v - a->v) * k, mixc(a->c, b->c, k), mixc(a->s, b->s, k) };
        }
    }
    for (int i = 2; i < m; i++) { out(PVR_CMD_VERTEX, &o[0]); out(PVR_CMD_VERTEX, &o[i - 1]); out(PVR_CMD_VERTEX_EOL, &o[i]); }
}
static inline int outside(const TV *a, const TV *b, const TV *c, const TV *d) {
    return (a->x < 0 && b->x < 0 && c->x < 0 && d->x < 0) || (a->x > 640 * a->w && b->x > 640 * b->w && c->x > 640 * c->w && d->x > 640 * d->w) ||
           (a->y < 0 && b->y < 0 && c->y < 0 && d->y < 0) || (a->y > 480 * a->w && b->y > 480 * b->w && c->y > 480 * c->w && d->y > 480 * d->w);
}
static inline void quad(const TV *a, const TV *b, const TV *c, const TV *d) {        /* going round */
    int in = (a->w >= NEARZ) + (b->w >= NEARZ) + (c->w >= NEARZ) + (d->w >= NEARZ);
    if (!in || outside(a, b, c, d)) return;
    stat_quads++;
    if (in < 4) { const TV *t[4] = { a, b, c, d }; clipped(t, 4); return; }
    out(PVR_CMD_VERTEX, a); out(PVR_CMD_VERTEX, b); out(PVR_CMD_VERTEX, d); out(PVR_CMD_VERTEX_EOL, c);
}
static inline void project(float x, float y, float z, TV *t) { float w = 1; mat_trans_nodiv(x, y, z, w); (void)z; t->x = x; t->y = y; t->w = w; }

/* ------------------------------------------------------------ light */
static uint32_t lut[8][3][64];                          /* colour of a corner by time of day; 0: unlit, 7: in the headlights */
static uint32_t c_zenith, c_horizon; static float sun[3], ambient[3], direct[3];
static int lit_time = -1, lit_night;
static float chan(uint32_t c, int s) { return (float)((c >> s) & 255) / 255; }
static uint32_t rgb(float r, float g_, float b) { return 0xff000000 | (uint32_t)(clampf(r, 0, 1) * 255) << 16 | (uint32_t)(clampf(g_, 0, 1) * 255) << 8 | (uint32_t)(clampf(b, 0, 1) * 255); }
static void daylight(int time) {
    static const float tint[NTIME][3] = { { 1, 1, 1 }, { 1.02f, .74f, .60f }, { .20f, .25f, .42f } };
    static const float amb[NTIME][3] = { { .50f, .53f, .60f }, { .42f, .34f, .42f }, { .14f, .17f, .28f } }, dir_[NTIME][3] = { { .62f, .60f, .52f }, { .78f, .46f, .24f }, { .16f, .20f, .30f } };
    static const float s[NTIME][3] = { { .45f, .78f, -.44f }, { .86f, .22f, .46f }, { -.4f, .8f, .45f } };
    static const float fogs[NTIME][2] = { { 140, 430 }, { 110, 400 }, { 50, 300 } };
    for (int l = 0; l < 8; l++) for (int k = 0; k < 3; k++) {
        float lamp = l / 7.0f, warm = k == 2 ? .82f : 1, t = tint[time][k]; int n = k == 1 ? 64 : 32;
        for (int i = 0; i < n; i++) { float c = (float)i / (n - 1) * (t + (warm * 1.5f - t) * lamp); if (c > 1) c = 1; lut[l][k][i] = (uint32_t)(c * 255) << (16 - 8 * k) | (k ? 0 : 0xff000000); }
    }
    memcpy(ambient, amb[time], 12); memcpy(direct, dir_[time], 12); memcpy(sun, s[time], 12);
    uint32_t z = trk ? trk->zenith : 0xff3070c0, h = trk ? trk->horizon : 0xffc0d8f0;
    if (time == D_DUSK) { z = mixc(z, 0xff382858, .75f); h = mixc(h, 0xfff09050, .8f); }
    if (time == D_NIGHT) { z = 0xff03050f; h = mixc(0xff101a30, h, .06f); }
    c_zenith = z; c_horizon = h; far_ = fogs[time][1]; lit_night = time == D_NIGHT;
    pvr_set_bg_color(chan(h, 16), chan(h, 8), chan(h, 0));
    pvr_fog_table_color(1, chan(h, 16), chan(h, 8), chan(h, 0));
    pvr_fog_table_linear(fogs[time][0], far_ - 15);
    lit_time = time;
}

/* ----------------------------------------------------------- camera */
static void norm3(float *v) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + 1e-9f; v[0] /= l; v[1] /= l; v[2] /= l; }
static void look(const float *from, const float *to, float roll) {
    for (int k = 0; k < 3; k++) { cam[k] = from[k]; D[k] = to[k] - from[k]; }
    norm3(D); float up[3] = { roll * D[2], 1, -roll * D[0] };
    R[0] = up[1] * D[2] - up[2] * D[1]; R[1] = up[2] * D[0] - up[0] * D[2]; R[2] = up[0] * D[1] - up[1] * D[0]; norm3(R);
    U[0] = D[1] * R[2] - D[2] * R[1]; U[1] = D[2] * R[0] - D[0] * R[2]; U[2] = D[0] * R[1] - D[1] * R[0];
    float dc = 0, rc = 0, uc = 0;
    for (int k = 0; k < 3; k++) { dc += D[k] * cam[k]; rc += R[k] * cam[k]; uc += U[k] * cam[k]; }
    for (int k = 0; k < 3; k++) { view[k][0] = 320 * D[k] + F * R[k]; view[k][1] = 240 * D[k] - F * U[k]; view[k][2] = 0; view[k][3] = D[k]; }
    view[3][0] = -(320 * dc + F * rc); view[3][1] = -(240 * dc - F * uc); view[3][2] = 0; view[3][3] = -dc;
}
static float shake; static const float *flight; static int flight_n; static float flight_t;
void render_flight(const float *points, int n, float t) { flight = points; flight_n = n > 1 ? n : 0; flight_t = t; }
static float gap_node(int a, int b) { float d = start_of[a] - start_of[b]; return d > tracklen / 2 ? d - tracklen : d < -tracklen / 2 ? d + tracklen : d; }
int in_cockpit(void) { return g.view == V_COCKPIT && !g.look && !g.attract; }
APART void camera(float dt) {
    const Car *c = &cars[0]; float from[3], to[3], a = g.camyaw + (g.look ? PI : 0), v = fabsf(c->vf);
    static float jump; jump = fmaxf(0, jump - dt); if (g.events & E_CRASH) jump = 0.35f; shake = jump * 0.25f * sinf(g.t * 90);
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
static int seen(float x, float y, float z, float r) {
    float dx = x - cam[0], dy = y - cam[1], dz = z - cam[2], d = dx * D[0] + dy * D[1] + dz * D[2];
    if (d < -r || d > far_ + r) return 0;
    float s = fabsf(dx * R[0] + dy * R[1] + dz * R[2]), kx = 320 / F, ky = 240 / F, t = fabsf(dx * U[0] + dy * U[1] + dz * U[2]);
    return s - d * kx < r * sqrtf(1 + kx * kx) && t - d * ky < r * sqrtf(1 + ky * ky);
}

/* ------------------------------------------------------------- track */
typedef struct { int b; float d; } Near;
static Near shown[1024]; static int nshown;
static int nearer(const void *a, const void *b) { float d = ((const Near *)a)->d - ((const Near *)b)->d; return d < 0 ? -1 : d > 0; }
static matrix_t mover_m[64] __attribute__((aligned(32))); static float moving;
APART void find_movers(void) {                           /* things that go round for ever */
    for (uint32_t i = 0; i < trk->nmover; i++) {
        const MoverRec *m = &movers[i]; const BlockRec *b = &blocks[trk->nblock + i]; float at = fmodf(moving / m->step, m->nkey); uint32_t a = (uint32_t)at % m->nkey, z = (a + 1) % m->nkey; float k = at - floorf(at), q[4], p[3];
        const float *u = (const float *)((const char *)movers + m->at) + a * 7, *v = (const float *)((const char *)movers + m->at) + z * 7;
        for (int j = 0; j < 3; j++) p[j] = u[j] + (v[j] - u[j]) * k;
        if (nshown >= 1024 || !seen(p[0], p[1], p[2], b->r)) continue;
        float d = sqrtf((p[0] - cam[0]) * (p[0] - cam[0]) + (p[1] - cam[1]) * (p[1] - cam[1]) + (p[2] - cam[2]) * (p[2] - cam[2])) - b->r; if (d > far_) continue;
        float s = u[3] * v[3] + u[4] * v[4] + u[5] * v[5] + u[6] * v[6] < 0 ? -k : k, l = 0; for (int j = 0; j < 4; j++) { q[j] = u[3 + j] * (1 - k) + v[3 + j] * s; l += q[j] * q[j]; }
        l = 1 / (sqrtf(l) + 1e-9f); float x = q[0] * l, y = q[1] * l, w = q[3] * l, c = q[2] * l, e = b->scale; matrix_t *o = &mover_m[i]; memset(o, 0, sizeof *o);
        (*o)[0][0] = (1 - 2 * (y * y + c * c)) * e; (*o)[0][1] = 2 * (x * y + w * c) * e; (*o)[0][2] = 2 * (x * c - w * y) * e;
        (*o)[1][0] = 2 * (x * y - w * c) * e; (*o)[1][1] = (1 - 2 * (x * x + c * c)) * e; (*o)[1][2] = 2 * (y * c + w * x) * e;
        (*o)[2][0] = 2 * (x * c + w * y) * e; (*o)[2][1] = 2 * (y * c - w * x) * e; (*o)[2][2] = (1 - 2 * (x * x + y * y)) * e;
        for (int j = 0; j < 3; j++) (*o)[3][j] = p[j];
        (*o)[3][3] = 1; shown[nshown++] = (Near){ trk->nblock + i, d };
    }
}
APART void find_blocks(void) {
    nshown = 0;
    for (uint32_t i = 0; i < trk->nblock; i++) {
        const BlockRec *b = &blocks[i]; if (!seen(b->x, b->y, b->z, b->r)) continue;
        float d = sqrtf((b->x - cam[0]) * (b->x - cam[0]) + (b->y - cam[1]) * (b->y - cam[1]) + (b->z - cam[2]) * (b->z - cam[2])) - b->r;
        if (d < far_) shown[nshown++] = (Near){ i, d };
    }
    if (trk->nmover) find_movers();
    qsort(shown, nshown, sizeof *shown, nearer);         /* near first: the hidden parts cost no picture */
}
APART void draw_blocks(int alpha) {
    const Car *me = &cars[0]; float lx = sinf(me->yaw), lz = cosf(me->yaw); int lamp = lit_night;
    for (int i = 0; i < nshown; i++) {
        const BlockRec *b = &blocks[shown[i].b]; if (alpha && !alpha_block[shown[i].b]) continue;
        static matrix_t m __attribute__((aligned(32)));
        memset(m, 0, sizeof m); m[0][0] = m[1][1] = m[2][2] = b->scale; m[3][0] = b->x; m[3][1] = b->y; m[3][2] = b->z; m[3][3] = 1;
        int moves = shown[i].b >= (int)trk->nblock; mat_load(&view); mat_apply(moves ? &mover_m[shown[i].b - trk->nblock] : &m);
        const VertRec *v = verts + b->vert; TV *t = cache; int lit = lamp && !moves && shown[i].d < 75;
        for (int k = 0; k < b->nvert; k++, v++, t++) {
            __builtin_prefetch(v + 8); project(v->x, v->y, v->z, t);
            int l = 0; uint32_t c = v->c;
            if (lit) {                                   /* a cone of light before the car */
                float dx = v->x * b->scale + b->x - me->x, dz = v->z * b->scale + b->z - me->z, f = dx * lx + dz * lz, s = fabsf(dx * lz - dz * lx), y = v->y * b->scale + b->y - me->y;
                if (f > -2 && f < 75) l = (int)(7.9f * clampf(1.4f - f / 55, 0, 1) * clampf(1.7f - s / (3 + f * 0.35f), 0, 1) * clampf(1.6f - y * 0.16f, 0.15f, 1));
            }
            t->c = lut[l][0][c >> 11] | lut[l][1][c >> 5 & 63] | lut[l][2][c & 31]; t->s = 0;
        }
        int high = shown[i].d < 130; const BatchRec *q = batches + b->batch + (high ? 0 : b->nhigh);
        for (int n = high ? b->nhigh : b->nlow; n--; q++) {
            if ((texs[q->tex].alpha & 1) != alpha) continue;
            head(&h_tex[q->tex]);
            const QuadRec *r = quads + q->quad;
            for (int k = q->n; k--; r++) {
                TV *a = cache + r->v[0], *e = cache + r->v[1], *c = cache + r->v[2], *d = cache + r->v[3];
                __builtin_prefetch(r + 2);
                a->u = uvf[r->uv[0]]; a->v = uvf[r->uv[1]]; e->u = uvf[r->uv[2]]; e->v = uvf[r->uv[3]]; c->u = uvf[r->uv[4]]; c->v = uvf[r->uv[5]];
                if (d != c) { d->u = uvf[r->uv[6]]; d->v = uvf[r->uv[7]]; quad(a, e, c, d); }
                else {
                    int in = (a->w >= NEARZ) + (e->w >= NEARZ) + (c->w >= NEARZ); if (!in || outside(a, e, c, c)) continue;
                    stat_quads++;
                    if (in < 3) { const TV *p[3] = { a, e, c }; clipped(p, 3); } else { out(PVR_CMD_VERTEX, a); out(PVR_CMD_VERTEX, e); out(PVR_CMD_VERTEX_EOL, c); }
                }
            }
        }
    }
    mat_load(&view);
}

/* -------------------------------------------------------------- cars */
APART void mesh(const CarHead *h, const MeshRec *m, const float *l, const float *e, float dim) {      /* l, e: sun and eye as the car sees them */
    const CarVert *v = (const CarVert *)((const char *)h + m->at); const uint16_t *t = (const uint16_t *)((const char *)v + ((m->nv * sizeof *v + 3) & ~3));
    if (m->nv > ncache) return;
    float hx = l[0] + e[0], hy = l[1] + e[1], hz = l[2] + e[2], hl = 1 / (sqrtf(hx * hx + hy * hy + hz * hz) + 1e-6f) / 127; hx *= hl; hy *= hl; hz *= hl;
    TV *o = cache;
    for (int i = m->nv; i--; v++, o++) {
        __builtin_prefetch(v + 3); project(v->p[0], v->p[1], v->p[2], o);
        float n = (v->n[0] * l[0] + v->n[1] * l[1] + v->n[2] * l[2]) * (1 / 127.0f), up = 0.8f + v->n[1] * (0.25f / 127); if (n < 0) n = 0;
        float s = v->n[0] * hx + v->n[1] * hy + v->n[2] * hz; s = s > 0 ? s * s : 0; s *= s; s *= s; s *= s * 0.5f * dim;
        o->u = v->uv[0] * (1 / 4096.0f); o->v = v->uv[1] * (1 / 4096.0f);
        o->c = rgb(ambient[0] * up + direct[0] * n, ambient[1] * up + direct[1] * n, ambient[2] * up + direct[2] * n);
        uint32_t k = (uint32_t)(s * direct[0] * 255), q = (uint32_t)(s * direct[2] * 255); o->s = k << 16 | k << 8 | q;
    }
    for (int i = m->nt; i--; t += 3) {
        const TV *a = cache + t[0], *b = cache + t[1], *c = cache + t[2]; int in = (a->w >= NEARZ) + (b->w >= NEARZ) + (c->w >= NEARZ);
        if (!in || outside(a, b, c, c)) continue;
        stat_quads++;
        if (in < 3) { const TV *p[3] = { a, b, c }; clipped(p, 3); } else { out(PVR_CMD_VERTEX, a); out(PVR_CMD_VERTEX, b); out(PVR_CMD_VERTEX_EOL, c); }
    }
}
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
APART void draw_car(int slot, float x, float y, float z, float yaw, float pitch, float roll, float spin, float steer) {
    const CarHead *h = models[slot].h; if (!h || !seen(x, y, z, 3)) return;
    float X[3], Y[3], Z[3], p[3] = { x, y, z }, l[3], e[3], d = hypotf(x - cam[0], z - cam[2]), to[3] = { cam[0] - x, cam[1] - y, cam[2] - z };
    axes(yaw, pitch, roll, X, Y, Z); norm3(to); head(&h_car[slot]);
    for (int k = 0; k < 3; k++) p[k] += Y[k] * models[slot].lift;
#define TURNED(o, v) do { o[0] = X[0] * v[0] + X[1] * v[1] + X[2] * v[2]; o[1] = Y[0] * v[0] + Y[1] * v[1] + Y[2] * v[2]; o[2] = Z[0] * v[0] + Z[1] * v[1] + Z[2] * v[2]; } while (0)
    TURNED(l, sun); TURNED(e, to);
    place_matrix(X, Y, Z, p, 1 / 4096.0f);
    mesh(h, &h->mesh[d > 35 && h->mesh[1].nt ? 1 : 0], l, e, 1);
    float beside = X[0] * to[0] + X[1] * to[1] + X[2] * to[2];
    if (d < 70) for (int w = 0; w < 4; w++) {
        const MeshRec *m = &h->mesh[2 + w]; if (!m->nt || (d > 9 && h->wheel[w][0] * beside < (d > 30 ? 0 : -.12f))) continue;      /* hidden by the body */
        float c[3], A[3], B[3], C[3], s = w < 2 ? steer * 0.45f : 0, cs = cosf(s), sn = sinf(s), cr = cosf(spin), sr = sinf(spin);
        for (int k = 0; k < 3; k++) {
            c[k] = p[k] + X[k] * h->wheel[w][0] + Y[k] * h->wheel[w][1] + Z[k] * h->wheel[w][2];
            float ax = X[k] * cs - Z[k] * sn, az = Z[k] * cs + X[k] * sn;
            A[k] = ax; B[k] = Y[k] * cr + az * sr; C[k] = az * cr - Y[k] * sr;
        }
        place_matrix(A, B, C, c, 1 / 4096.0f); TURNED(l, sun); mesh(h, m, l, e, 0.2f);
    }
    mat_load(&view);
}

/* ---------------------------------------------- sky, marks and smoke */
static float horizon(void) { return 240 + F * D[1] / fmaxf(sqrtf(1 - D[1] * D[1]), 0.1f); }
APART void sky(void) {
    float h = horizon(), top = h - 330; head(&h_flat);
    float y[4] = { fminf(top, 0), top, h - 60, h + 6 }; uint32_t c[4] = { c_zenith, c_zenith, mixc(c_horizon, c_zenith, .28f), c_horizon };
    for (int i = 0; i < 4; i++) { vert(PVR_CMD_VERTEX, 0, y[i], 0.00001f, 0, 0, c[i], 0); vert(i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, 640, y[i], 0.00001f, 0, 0, c[i], 0); }
    if (h < 480) { for (int i = 0; i < 2; i++) { vert(PVR_CMD_VERTEX, 0, i ? 480 : h + 5, 0.00001f, 0, 0, c_horizon, 0); vert(i ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, 640, i ? 480 : h + 5, 0.00001f, 0, 0, c_horizon, 0); } }
    if (lit_night) for (int i = 0; i < 90; i++) {        /* stars */
        float a = i * 2.39996f, e = 0.08f + 0.9f * (float)(i * 37 % 90) / 90, d[3] = { sinf(a) * cosf(e), sinf(e), cosf(a) * cosf(e) };
        float w = d[0] * D[0] + d[1] * D[1] + d[2] * D[2]; if (w < 0.2f) continue;
        float x = 320 + F * (d[0] * R[0] + d[1] * R[1] + d[2] * R[2]) / w, q = 240 - F * (d[0] * U[0] + d[1] * U[1] + d[2] * U[2]) / w, s = 0.8f + (i % 3) * 0.4f;
        uint32_t col = 0xff000000 | 0x202028 * (2 + i % 5); if (x < 2 || x > 638 || q < 2 || q > 478) continue;
        vert(PVR_CMD_VERTEX, x - s, q + s, .000012f, 0, 0, col, 0); vert(PVR_CMD_VERTEX, x, q - s, .000012f, 0, 0, col, 0); vert(PVR_CMD_VERTEX_EOL, x + s, q + s, .000012f, 0, 0, col, 0);
    }
}
/* the pictures of what is far away stand in a ring; near the ground they fade into the haze */
APART void panorama(void) {
    static const float tint[NTIME][3] = { { 1, 1, 1 }, { 1, .70f, .60f }, { .26f, .29f, .42f } }, haze[NTIME] = { .62f, .66f, .5f }; const float r = 9000; int n = trk->npanel;
    TV t[4]; const float *w = tint[lit_time]; float k = haze[lit_time];
    for (int i = 0; i < n; i++) {
        for (int e = 0; e < 4; e++) {
            int right = e > 1, up = e == 1 || e == 2; float a = trk->angle + (i + right) * 2 * PI / n, m = up ? k * .12f : k, l = 1 - m;
            project(cam[0] + sinf(a) * r, cam[1] + (up ? trk->high : trk->low) * r, cam[2] + cosf(a) * r, &t[e]);
            t[e].u = right; t[e].v = !up; t[e].c = rgb(w[0] * l, w[1] * l, w[2] * l); t[e].s = rgb(chan(c_horizon, 16) * m, chan(c_horizon, 8) * m, chan(c_horizon, 0) * m) & 0xffffff;
        }
        if ((t[0].w < NEARZ && t[2].w < NEARZ) || outside(&t[0], &t[1], &t[2], &t[3])) continue;
        head(&h_panel[i]); quad(&t[0], &t[1], &t[2], &t[3]);
    }
}
APART void clouds(void) {
    static const float light[NTIME][3] = { { .85f, .87f, .9f }, { .85f, .5f, .4f }, { .10f, .12f, .18f } }, ring[4] = { 0, 14000, 30000, 62000 }, fade[4] = { 1, 1, .7f, 0 };
    static float drift; drift += 0.00004f; if (drift > 1) drift -= 1;
    const float *c = light[lit_time]; head(&h_cloud);
    for (int i = 0; i < 10; i++) for (int k = 0; k < 3; k++) {
        TV t[4];
        for (int e = 0; e < 4; e++) {
            int o = e == 1 || e == 2; float a = (i + (e > 1)) * 2 * PI / 10, r = ring[k + o], x = sinf(a) * r, z = cosf(a) * r, f = fade[k + o];
            project(cam[0] + x, cam[1] + 8000, cam[2] + z, &t[e]); t[e].u = x / 16000 + drift; t[e].v = z / 16000 + drift * .6f; t[e].c = rgb(c[0] * f, c[1] * f, c[2] * f); t[e].s = 0;
        }
        quad(&t[0], &t[1], &t[2], &t[3]);
    }
}
APART void sprite(float x, float y, float z, float r, uint32_t c) {        /* a soft ball in the world */
    TV t; project(x, y, z, &t); if (t.w < 0.6f || t.w > far_) return;
    float i = 1 / t.w, sx = t.x * i, sy = t.y * i, s = r * F * i; if (sx < -s || sx > 640 + s || sy < -s || sy > 480 + s) return;
    vert(PVR_CMD_VERTEX, sx - s, sy + s, i, 0, 1, c, 0); vert(PVR_CMD_VERTEX, sx - s, sy - s, i, 0, 0, c, 0); vert(PVR_CMD_VERTEX, sx + s, sy + s, i, 1, 1, c, 0); vert(PVR_CMD_VERTEX_EOL, sx + s, sy - s, i, 1, 0, c, 0);
}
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
        const Car *c = &cars[i]; float fx = sinf(c->yaw), fz = cosf(c->yaw); int skid = c->ground && c->skid > 0.25f && c->on, dust = c->ground && c->rough && fabsf(c->vf) > 9 && c->on;
        for (int s = 0; s < 2; s++) {
            float o = s ? 0.72f : -0.72f, x = c->x - fx * 1.35f + fz * o, z = c->z - fz * 1.35f - fx * o, y = c->y - c->pitch * 1.35f + c->roll * o + 0.03f, *l = lastmark[i][s];
            if (skid && marking[i]) {
                float w = 0.11f, *p = marks[nmark].p[0];
                float q[4][3] = { { l[0] - fz * w, l[1], l[2] + fx * w }, { l[0] + fz * w, l[1], l[2] - fx * w }, { x + fz * w, y, z - fx * w }, { x - fz * w, y, z + fx * w } };
                memcpy(p, q, sizeof q); marks[nmark].a = clampf(c->skid, 0, 1); nmark = (nmark + 1) % NMARK;
            }
            l[0] = x; l[1] = y; l[2] = z;
            if (skid || dust) { puffs[npuff].x = x; puffs[npuff].y = y + 0.2f; puffs[npuff].z = z; puffs[npuff].r = 0.35f; puffs[npuff].t = 0.7f; puffs[npuff].vx = c->vx * 0.25f; puffs[npuff].vz = c->vz * 0.25f; puffs[npuff].c = dust ? 0x9c8462 : lit_night ? 0x606878 : 0xd8d8e0; npuff = (npuff + 1) % NPUFF; }
        }
        marking[i] = skid;
    }
}
APART void flat(const float p[4][3], uint32_t c, float lift) {
    TV t[4]; static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    for (int i = 0; i < 4; i++) { project(p[i][0], p[i][1], p[i][2], &t[i]); t[i].x *= lift; t[i].y *= lift; t[i].w *= lift; t[i].u = uv[i][0]; t[i].v = uv[i][1]; t[i].c = c; t[i].s = 0; }
    quad(&t[0], &t[1], &t[2], &t[3]);
}
APART void sun_glow(void) {
    if (!lit_night) {
        float w = sun[0] * D[0] + sun[1] * D[1] + sun[2] * D[2];
        if (w > 0.3f) {
            float x = 320 + F * (sun[0] * R[0] + sun[1] * R[1] + sun[2] * R[2]) / w, y = 240 - F * (sun[0] * U[0] + sun[1] * U[1] + sun[2] * U[2]) / w;
            head(&h_glow_add);
            for (int k = 0; k < 2; k++) { float s = k ? 46 : 190; uint32_t c = k ? 0xfffff0d0 : lit_time == D_DUSK ? 0x90ff8040 : 0x60fff0c0;
                vert(PVR_CMD_VERTEX, x - s, y + s, .00007f, 0, 1, c, 0); vert(PVR_CMD_VERTEX, x - s, y - s, .00007f, 0, 0, c, 0); vert(PVR_CMD_VERTEX, x + s, y + s, .00007f, 1, 1, c, 0); vert(PVR_CMD_VERTEX_EOL, x + s, y - s, .00007f, 1, 0, c, 0); }
        }
    }
}
APART void skid_marks(void) {
    head(&h_mark);
    for (int i = 0; i < NMARK; i++) if (marks[i].a > 0 && fabsf(marks[i].p[0][0] - cam[0]) + fabsf(marks[i].p[0][2] - cam[2]) < 110) flat((const float (*)[3])marks[i].p, (uint32_t)(marks[i].a * 150) << 24 | 0x101014, 0.998f);
}
APART void shadow(const Car *c) {
    float fx = sinf(c->yaw), fz = cosf(c->yaw), l = c->s.len * 0.62f, w = c->s.wid * 0.68f, q[4][3]; int s = c->seg, r; float a, b, gy = ground_at(c->x, c->z, &s, &a, &b, &r, NULL) + 0.04f;
    for (int k = 0; k < 4; k++) { float f = k == 0 || k == 3 ? -l : l, o = k < 2 ? -w : w; q[k][0] = c->x + fx * f + fz * o; q[k][2] = c->z + fz * f - fx * o; q[k][1] = gy + c->pitch * f + c->roll * o; }
    flat((const float (*)[3])q, lit_night ? 0xa0000000 : 0xff000000, 0.997f); if (!lit_night) flat((const float (*)[3])q, 0x80000000, 0.996f);
}
APART void smoke(void) { for (int i = 0; i < NPUFF; i++) if (puffs[i].t > 0) sprite(puffs[i].x, puffs[i].y, puffs[i].z, puffs[i].r, (uint32_t)(puffs[i].t * 130) << 24 | puffs[i].c); }
APART void lamp(const Car *c, float side, int back, float size) {
    float l = c->s.len * (back ? -0.51f : 0.51f), o = side * c->s.wid * 0.36f, fx = sinf(c->yaw), fz = cosf(c->yaw);
    sprite(c->x + fx * l + fz * o, c->y + 0.62f + c->pitch * l, c->z + fz * l - fx * o, size, back ? (c->brake > 0.1f ? 0xffff2818 : 0x90ff2010) : 0xfffff0d0);
}
APART void beacon(const Car *c, int i) {                 /* red and blue on the roof, one after the other */
    static const uint32_t col[2] = { 0xffff2428, 0xff3060ff }; float h = models[i].h ? models[i].h->half[1] * 2 + 0.06f : 1.4f, fx = sinf(c->yaw), fz = cosf(c->yaw), t = g.t * 5 + i * 0.37f; int k = (int)t & 1; float on = 1 - (t - floorf(t)) * 0.6f, o = k ? 0.38f : -0.38f;
    sprite(c->x + fz * o - fx * 0.4f, c->y + h, c->z - fx * o - fz * 0.4f, (lit_night ? 1.9f : 1.1f) * on, col[k]); sprite(c->x + fz * o - fx * 0.4f, c->y + h, c->z - fx * o - fz * 0.4f, 0.3f * on, 0xffffffff);
}
APART void lamps(void) {
    head(&h_glow_add);
    for (int i = 0; i < NCAR; i++) {
        const Car *c = &cars[i]; if (!c->on || (i == 0 && (g.view == V_BUMPER || g.view == V_COCKPIT) && !g.look) || !seen(c->x, c->y, c->z, 4)) continue;
        float dx = cam[0] - c->x, dz = cam[2] - c->z, f = (dx * sinf(c->yaw) + dz * cosf(c->yaw)) / (hypotf(dx, dz) + 0.1f); int back = f < 0;
        if (c->siren > 0) beacon(c, i);
        if (!lit_night && (!back || c->brake < 0.1f)) continue;
        float size = (back ? 0.42f : 0.9f) * fmaxf(fabsf(f), 0.3f); lamp(c, -1, back, size); lamp(c, 1, back, size);
    }
}
static void see_through(void) {
    mat_load(&view);
    if (trk->clouds) clouds();
    if (!lit_night) sun_glow();
    skid_marks(); head(&h_glow);
    for (int i = 0; i < NCAR; i++) if (cars[i].on && models[i].h && seen(cars[i].x, cars[i].y, cars[i].z, 3)) shadow(&cars[i]);
    smoke(); lamps();
}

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
    for (int i = g.ncar - 1; i >= 0; i--) if (cars[i].on && !(g.mode == M_PATROL && cars[i].done && i)) dot(x + (cars[i].x - map0[0]) * maps * size / 2, y - (cars[i].z - map0[1]) * maps * size / 2, i ? 4 : 5.5f, i ? 0xff58c8ff : 0xffff3020);
    for (int i = COP; i < NCAR; i++) if (cars[i].on && cars[i].cop != C_WRECK && g.mode != M_PATROL) dot(x + (cars[i].x - map0[0]) * maps * size / 2, y - (cars[i].z - map0[1]) * maps * size / 2, 4, cars[i].siren > 0 ? fmodf(g.t, .4f) < .2f ? 0xffff3028 : 0xff3868ff : 0xff3050a0);
    float gx, gy, gz, w; if (ghost_at(cars[0].laptime, &gx, &gy, &gz, &w)) dot(x + (gx - map0[0]) * maps * size / 2, y - (gz - map0[1]) * maps * size / 2, 4, 0xc0ffffff);
}
APART void hud_police(void) {
    const Car *c = &cars[0]; char b[40];
    if (g.wanted) {
        int blink = fmodf(g.t, .5f) < .25f; box(220, 14, 420, 52, 0xa0101620, 0xa0101620); text(232, 20, .5f, blink ? 0xffff5048 : 0xff5080ff, "POLICE");
        for (int i = 0; i < 5; i++) { float k = clampf(g.heat - i, 0, 1), x = 308 + i * 21; box(x, 24, x + 17, 42, 0x80303840, 0x80303840); if (k > 0) box(x, 24, x + 17 * k, 42, 0xffffb830, 0xffff4020); }
        if (g.lost > .2f) { box(220, 54, 420, 60, 0x80303840, 0x80303840); box(220, 54, 220 + 40 * fminf(g.lost, 5), 60, 0xff80e0a0, 0xff80e0a0); }
    }
    if (g.bust > .02f) { center(320, 92, .7f, 0xffff4030, "KEEP MOVING"); box(220, 124, 420, 136, 0xa0303840, 0xa0303840); box(220, 124, 220 + 200 * g.bust, 136, 0xffff3020, 0xffc01010); }
    if (c->hold > 0 && !g.busted) { sprintf(b, "HELD  %d", (int)c->hold + 1); center(320, 200, .9f, 0xffffb830, b); }
    if (c->tickets && g.mode != M_GETAWAY) text(24, 90, .45f, 0xffff8070, "TICKETS  %d/3", c->tickets);
}
APART void hud_patrol(void) {
    const Car *c = &cars[0], *o = NULL; char b[40]; int t = (int)g.left;
    sprintf(b, "%d:%02d", t / 60, t % 60); center(320, 14, 1.2f, g.left < 15 && fmodf(g.left, .5f) < .25f ? 0xffff4030 : 0xffffffff, b); text(480, 20, .7f, 0xffffffff, "STOPPED %d/%d", g.stopped, g.ncar - 1);
    for (int i = 1; i < g.ncar; i++) if (!cars[i].done && (!o || fabsf(gap_to(c, &cars[i])) < fabsf(gap_to(c, o)))) o = &cars[i];
    if (!o) return;
    float d = gap_to(c, o), a = wrap(atan2f(o->x - c->x, o->z - c->z) - c->yaw), s = sinf(a), k = cosf(a), x = 320, y = 84;
    line(x - s * 16, y + k * 16, x + s * 16, y - k * 16, 5, 0xffffb830); line(x + s * 16, y - k * 16, x + s * 4 + k * 10, y - k * 4 + s * 10, 5, 0xffffb830); line(x + s * 16, y - k * 16, x + s * 4 - k * 10, y - k * 4 - s * 10, 5, 0xffffb830);
    text(346, 72, .55f, 0xffffffff, "%d m", (int)fabsf(d)); if (fabsf(d) < 60) { box(270, 108, 370, 116, 0xa0303840, 0xa0303840); box(270, 108, 270 + 100 * clampf(o->health, 0, 1), 116, 0xffff4020, 0xffff4020); }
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
    if (in_cockpit()) cockpit(c);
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

/* ------------------------------------------------------------- frame */
#ifdef RA_TOUR
static uint64_t part[8], part_at; static int part_n;
static void did(int k) { uint64_t t = timer_us_gettime64(); if (k >= 0) part[k] += t - part_at; part_at = t; if (k == 5 && ++part_n == 240) { printf("RA parts: find %d sky+blocks %d cars %d holes %d glow %d hud %d us\n", (int)(part[0] / 240), (int)(part[1] / 240), (int)(part[2] / 240), (int)(part[3] / 240), (int)(part[4] / 240), (int)(part[5] / 240)); part_n = 0; memset(part, 0, sizeof part); } }
#else
#define did(k) ((void)0)
#endif
void render_frame(void (*overlay)(void), float dt, int scene) {
    stat_quads = 0; scene = scene && trk; did(-1);
    if (scene) { if (lit_time != g.time) daylight(g.time); moving += dt; if (moving > 86400) moving = 0;
        camera(dt); find_blocks(); tyres(dt); }
    did(0);
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    if (scene) {
        sky(); draw_blocks(0); did(1);
        for (int i = 0; i < NCAR; i++) { const Car *c = &cars[i]; if (c->on && !(i == 0 && (g.view == V_BUMPER || g.view == V_COCKPIT) && !g.look)) draw_car(i, c->x, c->y, c->z, c->yaw, c->pitch - clampf(c->gas * 0.012f - c->brake * 0.025f, -.03f, .03f) * (g.view != V_SHOW), c->roll + c->turn * c->vf * 0.0016f, c->spin, c->steer); }
        float x, y, z, w; if (g.mode == M_TRIAL && cars[0].lap && ghost_at(cars[0].laptime, &x, &y, &z, &w) && hypotf(x - cars[0].x, z - cars[0].z) > 4) draw_car(0, x, y, z, w, 0, 0, 0, 0);
    } else { head(&h_flat); vert(PVR_CMD_VERTEX, 0, 480, .001f, 0, 0, 0xff080a10, 0); vert(PVR_CMD_VERTEX, 0, 0, .001f, 0, 0, 0xff182030, 0); vert(PVR_CMD_VERTEX, 640, 480, .001f, 0, 0, 0xff080a10, 0); vert(PVR_CMD_VERTEX_EOL, 640, 0, .001f, 0, 0, 0xff182030, 0); }
    pvr_list_finish(); did(2);
    if (scene) { pvr_list_begin(PVR_LIST_PT_POLY); mat_load(&view); if (trk->npanel) panorama(); draw_blocks(1); pvr_list_finish(); }
    did(3);
    pvr_list_begin(PVR_LIST_TR_POLY);
    if (scene) see_through();
    did(4);
    now = NULL; zed = 10; if (overlay) overlay();
    pvr_list_finish(); did(5);
    pvr_scene_finish();
}

/* ------------------------------------------------------------- start */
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
    pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1024 * 1024, 0, 0, 1, 3, 0 };
    if (pvr_init(&p) < 0) return -1;
    pvr_set_zclip(0.000001f);                            /* the sky is farther than usual */
    for (int i = 0; i < 256; i++) uvf[i] = i / 64.0f;
    fontmem = pvr_mem_malloc(512 * 512 * 2); glowmem = pvr_mem_malloc(32 * 32 * 2); if (!fontmem || !glowmem) return -1;
    memcpy(widths[0], ui + 128 + 4, 192); pvr_txr_load_ex(ui + 128 + 224, fontmem, 512, 512, PVR_TXRLOAD_16BPP);
    static uint16_t ball[32 * 32] __attribute__((aligned(32)));
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { float d = hypotf(x - 15.5f, y - 15.5f) / 15.5f, a = clampf(1 - d, 0, 1); ball[y * 32 + x] = (uint16_t)(a * a * (3 - 2 * a) * 15.4f) << 12 | 0xfff; }
    pvr_txr_load_ex(ball, glowmem, 32, 32, PVR_TXRLOAD_16BPP);
    int fmt = PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED;
    header(&h_flat, PVR_LIST_OP_POLY, NULL, 0, 0, 0, 0, 0, 0); header(&h_flat_tr, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, 0, 0); header(&h_mark, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, 1, 0);
    header(&h_font, PVR_LIST_TR_POLY, fontmem, fmt, 512, 512, 0, 0, 0); header(&h_glow, PVR_LIST_TR_POLY, glowmem, fmt, 32, 32, 0, 0, 0); header(&h_glow_add, PVR_LIST_TR_POLY, glowmem, fmt, 32, 32, 0, 0, 1);
    return 0;
}
void render_font(const uint8_t *f) {
    if (memcmp(f, "RLG1", 4) || !(bigmem = pvr_mem_malloc(512 * 512 * 2))) return;
    memcpy(widths[1], f + 4, 192); pvr_txr_load_ex(f + 224, bigmem, 512, 512, PVR_TXRLOAD_16BPP); has_big = 1;
    header(&h_big, PVR_LIST_TR_POLY, bigmem, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED, 512, 512, 0, 0, 0);
}
void pic_free(Pic *p) { if (p->mem) pvr_mem_free(p->mem); p->mem = NULL; }
int pic_load(Pic *p, const void *data, int side, int kind) {
    uint32_t bytes = kind == 2 ? side * side * 2 : 2048 + side * side / 4; if (p->mem && (p->side != side || p->kind != kind)) pic_free(p);
    if (!p->mem && !(p->mem = pvr_mem_malloc((bytes + 31) & ~31))) return -1;
    p->side = side; p->kind = kind; pvr_txr_load(data, p->mem, (bytes + 31) & ~31);
    header(&p->h, PVR_LIST_TR_POLY, p->mem, (kind == 1 ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED | (kind == 2 ? 0 : PVR_TXRFMT_VQ_ENABLE), side, side, 0, 0, 0);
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
    if (need > ncache) { free(cache); cache = memalign(32, need * sizeof(TV)); ncache = cache ? need : 0; }
    h_tex = memalign(32, n * sizeof *h_tex); alpha_block = calloc(trk->nblock + trk->nmover, 1); movers = (void *)(f + trk->movers); texmem = pvr_mem_malloc(trk->texbytes);
    if (!cache || !h_tex || !alpha_block || !texmem || n > MAXTEX) { render_drop_track(); return -1; }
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
    for (int k = 0; k < 6; k++) { uint32_t e = h->mesh[k].at + ((h->mesh[k].nv * sizeof(CarVert) + 3) & ~3) + ((h->mesh[k].nt * 6 + 3) & ~3); if (h->mesh[k].nt && e > last) last = e; }
    last = (last + 31) & ~31; m->skin = skin % h->nskin;
    if (!(m->tex = pvr_mem_malloc(each))) { m->h = NULL; free(h); return -1; }
    pvr_txr_load((char *)h + last + each * m->skin, m->tex, each);
    pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE, h->side, h->side, m->tex, PVR_FILTER_BILINEAR);
    c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = PVR_TXRENV_MODULATE; c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_TABLE; c.gen.specular = PVR_SPECULAR_ENABLE;
    pvr_poly_compile(&h_car[slot], &c);
    /* the wheels stand on the road */
    float low = 1e9f; for (int w = 0; w < 4; w++) { const MeshRec *r = &h->mesh[2 + w]; const CarVert *v = (void *)((char *)h + r->at); for (int i = 0; i < r->nv && r->nt; i++) low = fminf(low, h->wheel[w][1] + v[i].p[1] / 4096.0f); }
    if (low > 1e8f) { const CarVert *v = (void *)((char *)h + h->mesh[0].at); for (int i = 0; i < h->mesh[0].nv; i++) low = fminf(low, v[i].p[1] / 4096.0f); }
    m->lift = -low;
    return 0;
}
