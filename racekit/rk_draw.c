/* Drawing with the PowerVR2. The matrix unit turns the whole numbers of the files straight into places on the screen.
   (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dc/fmath.h>
#include "rk_draw.h"

#define NEARZ 0.3f
#define APART static __attribute__((noinline))            /* all in one is too much for the registers of the SH4 */
#define INL static inline __attribute__((always_inline))
const TrackHead *trk; const CarHead *model[NSLOT]; rkWorld world; int stat_tris; float detail = 1;         /* above 1 everything counts as that much further away, so that a frame takes less time */
 float cam[3], camF[3], camU[3]; Shown shown[NSLOT]; int nshown; uint32_t rk_dust[256]; __typeof__(gate) gate;
static float camR[3], F = 320, far_ = 800; static matrix_t view __attribute__((aligned(32)));
static const BlockRec *blocks; static const BatchRec *batches; static const VertRec *verts; static const uint16_t *indices; static const TexRec *texs; static const LayerRec *layers; static const TreeRec *trees; static const TreeKind *kinds; static const uint32_t *treestart; static const FluidRec *fluids; static const uint16_t *ground;
static pvr_ptr_t texmem, fontmem, softmem; static pvr_poly_hdr_t *h_tex, *h_glass, *h_layer, h_sky, h_flat, h_flat_tr, h_add, h_mark, h_font, h_soft, h_water, h_gate; static Pic mappic; static uint8_t widths[192];
static struct { pvr_ptr_t mem; pvr_poly_hdr_t h[P_CARPICS], g[P_CARPICS]; } paint[NSLOT];
#define NCACHE 8192
typedef struct { float w, x, y, z, u, v; uint32_t c, s; } TV;    /* in front: x, y on the screen, z = 1 / w; else x and y still times w and z 0 */
static TV cache[NCACHE] __attribute__((aligned(32)));
enum { PLAIN = 0, HELD = 1, PUSHED = 2 };                 /* where corners go: held ones wait in the main memory for their list; pushed: a little deeper, so what lies on it is seen */
#define PUSH .965f
typedef struct { pvr_vertex_t *at, *from; int most; } Held; static Held holes, clear, *held = &holes;
float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

/* ------------------------------------------------------------ output */
INL void vert(uint32_t flags, float x, float y, float z, float u, float v, uint32_t c) {
    pvr_vertex_t *o = pvr_dr_target(); o->flags = flags; o->x = x; o->y = y; o->z = z; o->u = u; o->v = v; o->argb = c; o->oargb = 0; pvr_dr_commit(o);
}
INL pvr_vertex_t *hold(void) { return held->at < held->from + held->most ? held->at++ : held->from + held->most; }        /* the last place is for what is too much */
INL void head(const int m, const pvr_poly_hdr_t *h) { if (m & HELD) memcpy(hold(), h, 32); else pvr_prim(h, 32); }
INL void put(const int m, uint32_t flags, const TV *t) {
    pvr_vertex_t *o = m & HELD ? hold() : pvr_dr_target();
    o->flags = flags; o->x = t->x; o->y = t->y; o->z = m & PUSHED ? t->z * PUSH : t->z; o->u = t->u; o->v = t->v; o->argb = t->c; o->oargb = t->s;
    if (!(m & HELD)) pvr_dr_commit(o);
}
static void give(Held *h) { if (h->at > h->from) pvr_prim(h->from, (h->at - h->from) * 32); h->at = h->from; }
static uint32_t mixc(uint32_t a, uint32_t b, float t) {
    uint32_t r = 0; for (int s = 0; s < 32; s += 8) r |= (uint32_t)((float)((a >> s) & 255) + ((float)((b >> s) & 255) - (float)((a >> s) & 255)) * t) << s; return r;
}
INL void project(float x, float y, float z, TV *t) {
    float w = 1; mat_trans_nodiv(x, y, z, w); (void)z; t->w = w;
    if (w < NEARZ) { t->x = x; t->y = y; t->z = 0; return; }
    float k = frsqrt(w * w); t->x = x * k; t->y = y * k; t->z = k;       /* 1 / w, but a division would take ten times as long */
}
APART void clipped(const int m, const TV *const *t) {
    TV p[3], o[6]; int k = 0;
    for (int i = 0; i < 3; i++) { p[i] = *t[i]; if (p[i].z != 0) { p[i].x *= p[i].w; p[i].y *= p[i].w; } }
    for (int i = 0; i < 3; i++) {
        const TV *a = &p[i], *b = &p[i < 2 ? i + 1 : 0]; if (a->w >= NEARZ) o[k++] = *a;
        if ((a->w >= NEARZ) != (b->w >= NEARZ)) { float q = (NEARZ - a->w) / (b->w - a->w); o[k++] = (TV){ NEARZ, a->x + (b->x - a->x) * q, a->y + (b->y - a->y) * q, 0, a->u + (b->u - a->u) * q, a->v + (b->v - a->v) * q, mixc(a->c, b->c, q), mixc(a->s, b->s, q) }; }
    }
    if (k < 3) return;
    for (int i = 0; i < k; i++) { float q = 1 / o[i].w; o[i].x *= q; o[i].y *= q; o[i].z = q; }
    put(m, PVR_CMD_VERTEX, &o[0]); put(m, PVR_CMD_VERTEX, &o[1]); put(m, k == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &o[k == 3 ? 2 : 3]); if (k > 3) put(m, PVR_CMD_VERTEX_EOL, &o[2]);
}
INL int outside(const TV *a, const TV *b, const TV *c) {
    return (a->x < 0 && b->x < 0 && c->x < 0) || (a->x > 640 && b->x > 640 && c->x > 640) || (a->y < 0 && b->y < 0 && c->y < 0) || (a->y > 480 && b->y > 480 && c->y > 480);
}
INL void tri(const int m, const TV *a, const TV *b, const TV *c) {
    if (a->z != 0 && b->z != 0 && c->z != 0) { if (outside(a, b, c)) return; put(m, PVR_CMD_VERTEX, a); put(m, PVR_CMD_VERTEX, b); put(m, PVR_CMD_VERTEX_EOL, c); }
    else if (a->z != 0 || b->z != 0 || c->z != 0) { const TV *t[3] = { a, b, c }; clipped(m, t); }
    stat_tris++;
}
INL void rows(const int m, const TV *t, const uint16_t *i, int n, int whole) {
    if (whole) { stat_tris += n; while (n--) { int k = *i++; const TV *a = &t[k & 0x7fff]; __builtin_prefetch(i + 8); put(m, k & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, a); } return; }
    const TV *a = NULL, *b = NULL; int have = 0;
    while (n--) { int k = *i++; const TV *c = &t[k & 0x7fff]; if (have >= 2) tri(m, a, b, c); a = b; b = c; have = k & 0x8000 ? 0 : have + 1; }
}
APART void rows_plain(const TV *t, const uint16_t *i, int n) { rows(PLAIN, t, i, n, 1); }
APART void rows_edge(const TV *t, const uint16_t *i, int n) { rows(PLAIN, t, i, n, 0); }
APART void rows_held(const TV *t, const uint16_t *i, int n) { rows(HELD, t, i, n, 1); }
APART void rows_held_edge(const TV *t, const uint16_t *i, int n) { rows(HELD, t, i, n, 0); }
INL void quad(const int m, const TV *a, const TV *b, const TV *c, const TV *d) { tri(m, a, b, c); tri(m, b, c, d); }     /* as a row */

/* ----------------------------------------------------------- camera */
static float norm3(float *v) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + 1e-9f, k = 1 / l; v[0] *= k; v[1] *= k; v[2] *= k; return l; }
static void cross3(float *o, const float *a, const float *b) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void draw_look(const float *from, const float *to, const float *up, float zoom) {
    for (int k = 0; k < 3; k++) { cam[k] = from[k]; camF[k] = to[k] - from[k]; }
    norm3(camF); F = 320 * zoom; cross3(camR, camF, up); norm3(camR); cross3(camU, camR, camF);
    float dc = dot3(camF, cam), rc = dot3(camR, cam), uc = dot3(camU, cam);
    for (int k = 0; k < 3; k++) { view[k][0] = 320 * camF[k] + F * camR[k]; view[k][1] = 240 * camF[k] - F * camU[k]; view[k][2] = 0; view[k][3] = camF[k]; }
    view[3][0] = -(320 * dc + F * rc); view[3][1] = -(240 * dc - F * uc); view[3][2] = 0; view[3][3] = -dc;
}
static int seen(float x, float y, float z, float r) {     /* 2: nothing of it is behind the eye */
    float dx = x - cam[0], dy = y - cam[1], dz = z - cam[2], d = dx * camF[0] + dy * camF[1] + dz * camF[2]; if (d < -r || d > far_ + r) return 0;
    static float kx, ky, ax, ay, was; if (was != F) { was = F; kx = 320 / F; ky = 240 / F; ax = sqrtf(1 + kx * kx); ay = sqrtf(1 + ky * ky); }
    if (fabsf(dx * camR[0] + dy * camR[1] + dz * camR[2]) - d * kx > r * ax || fabsf(dx * camU[0] + dy * camU[1] + dz * camU[2]) - d * ky > r * ay) return 0;
    return d - r > NEARZ ? 2 : 1;
}
static void place(const float *X, const float *Y, const float *Z, const float *p, float s) {
    static matrix_t m __attribute__((aligned(32))); for (int k = 0; k < 3; k++) { m[0][k] = X[k] * s; m[1][k] = Y[k] * s; m[2][k] = Z[k] * s; m[3][k] = p[k]; m[k][3] = 0; }
    m[3][3] = 1; mat_load(&view); mat_apply(&m);
}

/* ------------------------------------------------------------ light */
static uint32_t r5[32], g6[64], b5[32], car_light[8][64], car_gloss[32], tree_light;
static float chan(uint32_t c, int s) { return (float)((c >> s) & 255) / 255; }
static uint32_t rgb(float r, float g, float b) { return 0xff000000 | (uint32_t)(clampf(r, 0, 1) * 255) << 16 | (uint32_t)(clampf(g, 0, 1) * 255) << 8 | (uint32_t)(clampf(b, 0, 1) * 255); }
static void daylight(void) {
    float a[3], d[3]; for (int k = 0; k < 3; k++) { a[k] = chan(trk->ambient, 16 - 8 * k); d[k] = chan(trk->direct, 16 - 8 * k); }
    for (int i = 0; i < 64; i++) for (int k = 0; k < 8; k++) { float n = i / 63.0f, up = .6f + (k + .5f) / 20; car_light[k][i] = rgb(a[0] * up + d[0] * n + .06f, a[1] * up + d[1] * n + .06f, a[2] * up + d[2] * n + .06f); }
    for (int i = 0; i < 32; i++) { float g = powf(i / 31.0f, 1.6f) * .55f; car_gloss[i] = rgb(g * d[0], g * d[1], g * d[2]) & 0xffffff; }
    tree_light = rgb(a[0] + d[0] * .72f, a[1] + d[1] * .72f, a[2] + d[2] * .72f); far_ = trk->fog1;
    pvr_set_bg_color(chan(trk->fog, 16), chan(trk->fog, 8), chan(trk->fog, 0)); pvr_fog_table_color(1, chan(trk->fog, 16), chan(trk->fog, 8), chan(trk->fog, 0)); pvr_fog_table_linear(trk->fog0, trk->fog1 - 10);
}

/* ------------------------------------------------------------- ground */
#define CH 16                                             /* squares along the side of a part */
static struct { float low, high; uint16_t uses; } *chunk; static int nchunk;
static int chunks_make(void) {
    nchunk = (world.hn - 1) / CH; free(chunk); chunk = calloc(nchunk * nchunk, sizeof *chunk); if (!chunk) return 0;
    for (int y = 0; y < nchunk; y++) for (int x = 0; x < nchunk; x++) {
        int lo = 40000, hi = -40000; __typeof__(chunk) c = &chunk[y * nchunk + x];
        for (int j = 0; j <= CH; j++) for (int i = 0; i <= CH; i++) {
            int at = (y * CH + j) * world.hn + x * CH + i, h = world.hgt[at]; if (h < lo) lo = h;
            if (h > hi) hi = h;
            if (i < CH && j < CH) { int s = world.hsurf[at]; c->uses |= 1 << (s & RK_KIND ? (s >> 2) & 7 : s & 7); }
        }
        c->low = world.hz + lo * world.hscale; c->high = world.hz + hi * world.hscale;
    }
    return 1;
}
INL void ground_part(const int cx, const int cy, const int step, const int whole) {
    const int n = CH / step, side = n + 1; const float cell = world.hcell, x0 = world.hx + cx * CH * cell, y0 = world.hy + cy * CH * cell; TV *t = cache; const __typeof__(chunk) c = &chunk[cy * nchunk + cx]; int first = cy * CH * world.hn + cx * CH;
    for (int j = 0; j < side; j++) {
        const int16_t *h = world.hgt + first + j * step * world.hn; const uint16_t *g = ground + first + j * step * world.hn; float y = y0 + j * step * cell;
        for (int i = 0; i < side; i++, h += step, g += step, t++) { project(x0 + i * step * cell, y, world.hz + *h * world.hscale, t); uint32_t q = *g; t->c = r5[q >> 11] | g6[q >> 5 & 63] | b5[q & 31]; t->s = 0; }
    }
    int rim = 0; for (int l = 0, most = trk->n[K_LAYER]; l < most; l++) {
        if (!(c->uses & 1 << l)) continue;
        const float per = layers[l].per * cell * step, u0 = fmodf(x0 * layers[l].per, 1), v0 = fmodf(y0 * layers[l].per, 1); head(PLAIN, &h_layer[l]);
        for (int j = 0; j < side; j++) for (int i = 0; i < side; i++) { TV *q = &cache[j * side + i]; q->u = u0 + i * per; q->v = v0 + j * per; }
        const int single = c->uses == 1 << l;
        for (int j = 0; j < n; j++) {
            const uint8_t *s = world.hsurf + first + j * step * world.hn; const TV *a = &cache[j * side], *b = a + side; int open = 0;
            for (int i = 0; i < n; i++, a++, b++) {
                int k = s[i * step]; k = k & RK_KIND ? (k >> 2) & 7 : k & 7;
                if (single || k == l) {
                    if (whole) { if (!open) { put(PUSHED, PVR_CMD_VERTEX, b); put(PUSHED, PVR_CMD_VERTEX, a); } int k2 = i + 1 < n ? s[(i + 1) * step] : -1; if (k2 >= 0) k2 = k2 & RK_KIND ? (k2 >> 2) & 7 : k2 & 7; open = k2 >= 0 && (single || k2 == l); put(PUSHED, PVR_CMD_VERTEX, b + 1); put(PUSHED, open ? PVR_CMD_VERTEX : PVR_CMD_VERTEX_EOL, a + 1); stat_tris += 2; }
                    else quad(PUSHED, b, a, b + 1, a + 1);
                }
            }
        }
        if (step > 1 && whole && !rim) {                  /* a rim down, or one sees through between parts of different sizes */
            float down = cell * step * .7f; TV low[CH + 1]; rim = 1;
            for (int e = 0; e < 4; e++) {
                int from = e == 1 ? n * side : e == 3 ? n : 0, way = e < 2 ? 1 : side; const float ex = x0 + (e == 3) * CH * cell, ey = y0 + (e == 1) * CH * cell; int gx = e == 3 ? CH : 0, gy = e == 1 ? CH : 0;
                if ((e == 0 ? cam[1] > y0 : e == 1 ? cam[1] < ey : e == 2 ? cam[0] > x0 : cam[0] < ex)) continue;
                for (int i = 0; i < side; i++) { int px = e < 2 ? i * step : gx, py = e < 2 ? gy : i * step; const TV *a = &cache[from + i * way]; project(x0 + px * cell, y0 + py * cell, world.hz + world.hgt[first + py * world.hn + px] * world.hscale - down, &low[i]); low[i].c = a->c; low[i].s = 0; low[i].u = a->u; low[i].v = a->v; }
                if (low[0].z == 0 || low[n].z == 0) continue;
                for (int i = 0; i < side; i++) { put(PUSHED, PVR_CMD_VERTEX, &cache[from + i * way]); put(PUSHED, i == n ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &low[i]); }
                stat_tris += 2 * n;
            }
        }
    }
}
APART void ground_1(int x, int y) { ground_part(x, y, 1, 1); }
APART void ground_1e(int x, int y) { ground_part(x, y, 1, 0); }
APART void ground_2(int x, int y) { ground_part(x, y, 2, 1); }
APART void ground_far(int x, int y, int step) { ground_part(x, y, step, 1); }
APART void draw_ground(void) {
    mat_load(&view); const float side = CH * world.hcell, half = side / 2;
    for (int y = 0; y < nchunk; y++) for (int x = 0; x < nchunk; x++) {
        const __typeof__(chunk) c = &chunk[y * nchunk + x]; float mx = world.hx + x * side + half, my = world.hy + y * side + half, mz = (c->low + c->high) / 2, h = (c->high - c->low) / 2, r = sqrtf(2 * half * half + h * h); int in = seen(mx, my, mz, r); if (!in) continue;
        float dx = fmaxf(fabsf(cam[0] - mx) - half, 0), dy = fmaxf(fabsf(cam[1] - my) - half, 0), dz = fmaxf(fabsf(cam[2] - mz) - h, 0), d = sqrtf(dx * dx + dy * dy + dz * dz) / (F / 320); if (d > far_) continue; d *= detail;
        if (in == 1) ground_1e(x, y); else if (d < 34) ground_1(x, y); else if (d < 95) ground_2(x, y); else ground_far(x, y, d < 230 ? 4 : d < 520 ? 8 : 16);
    }
}

/* ------------------------------------------------------------- blocks */
typedef struct { int b, all; float d; } Near; static Near see[1200]; static int nsee;
static int nearer(const void *a, const void *b) { float d = ((const Near *)a)->d - ((const Near *)b)->d; return d < 0 ? -1 : d > 0; }
APART void find_blocks(void) {
    nsee = 0; const float zoom = 320 / F * detail;
    for (int i = 0, n = trk->n[K_BLOCK]; i < n; i++) {
        const BlockRec *b = &blocks[i]; __builtin_prefetch(b + 2); float dx = b->x - cam[0], dy = b->y - cam[1], d = sqrtf(dx * dx + dy * dy) * zoom; if (d < b->near || d >= b->far || d > (far_ + b->r) * detail) continue;
        int in = seen(b->x, b->y, b->z, b->r); if (in && nsee < 1200) see[nsee++] = (Near){ i, in > 1, d };
    }
    qsort(see, nsee, sizeof *see, nearer);
}
APART void draw_blocks(void) {
    static matrix_t m_ __attribute__((aligned(32)));
    for (int i = 0; i < nsee; i++) {
        const BlockRec *b = &blocks[see[i].b]; if (b->nvert > NCACHE) continue;
        memset(m_, 0, sizeof m_); m_[0][0] = m_[1][1] = m_[2][2] = b->scale; m_[3][0] = b->x; m_[3][1] = b->y; m_[3][2] = b->z; m_[3][3] = 1; mat_load(&view); mat_apply(&m_);
        const VertRec *v = verts + b->vert; TV *t = cache;
        for (int k = b->nvert; k--; v++, t++) { __builtin_prefetch(v + 5); project(v->p[0], v->p[1], v->p[2], t); uint32_t c = v->c; t->c = r5[c >> 11] | g6[c >> 5 & 63] | b5[c & 31]; t->s = 0; t->u = v->uv[0] * (1 / 1024.0f); t->v = v->uv[1] * (1 / 1024.0f); }
        const BatchRec *q = batches + b->batch;
        for (int n = b->nbatch; n--; q++) {
            const uint16_t *x = indices + q->index;
            if (q->kind == B_SOLID) { head(PLAIN, &h_tex[q->tex]); if (see[i].all) rows_plain(cache, x, q->n); else rows_edge(cache, x, q->n); continue; }
            if (q->kind == B_HOLES) { held = &holes; head(HELD, &h_tex[q->tex]); }
            else {
                held = &clear; head(HELD, &h_glass[q->tex]);
                for (uint32_t k = 0; k < q->n; k++) { TV *a = &cache[x[k] & 0x7fff]; uint32_t al = q->alpha; if (q->kind == B_FADE) { float e = a->u - floorf(a->u); e = a->u > .99f ? 0 : fminf(e, 1 - e) * 8.4f; al = (uint32_t)(clampf(e, 0, 1) * 255); } a->c = (a->c & 0xffffff) | al << 24; }
            }
            if (see[i].all) rows_held(cache, x, q->n); else rows_held_edge(cache, x, q->n);
        }
    }
    mat_load(&view);
}

/* ------------------------------------------------------------- plants: pictures that turn to the eye */
static float gust;
APART void draw_trees(void) {
    if (!trk->n[K_TREE]) return;
    float rx = camR[0], ry = camR[1], l = 1 / (sqrtf(rx * rx + ry * ry) + 1e-6f), cell = trk->treecell; rx *= l; ry *= l; held = &holes; int now = -1;
    for (uint32_t j = 0; j < trk->treeny; j++) for (uint32_t i = 0; i < trk->treenx; i++) {
        uint32_t a = treestart[j * trk->treenx + i], e = treestart[j * trk->treenx + i + 1]; if (a == e) continue;
        const float mx = trk->treex + (i + .5f) * cell, my = trk->treey + (j + .5f) * cell; if (!seen(mx, my, trees[a].z, cell * .71f + 40)) continue;
        for (const TreeRec *t = trees + a, *z = trees + e; t < z; t++) {
            __builtin_prefetch(t + 2); const TreeKind *k = &kinds[t->kind]; float dx = t->x - cam[0], dy = t->y - cam[1], dz = t->z - cam[2], d = dx * camF[0] + dy * camF[1] + dz * camF[2], s = t->size * (1 / 256.0f), w = k->w * .5f * s; if (d * detail > k->far * s || d < .5f || d > far_) continue;
            float side = dx * camR[0] + dy * camR[1] + dz * camR[2]; if (fabsf(side) - w > d * 320 / F + 1) continue;
            TV q[4]; uint32_t c = tree_light; float bend = gust * s * .15f * sinf(t->x + gust), lo = t->z + k->low * s, hi = t->z + k->high * s;
            project(t->x - rx * w, t->y - ry * w, lo, &q[0]); project(t->x - rx * w + bend, t->y - ry * w, hi, &q[1]); project(t->x + rx * w, t->y + ry * w, lo, &q[2]); project(t->x + rx * w + bend, t->y + ry * w, hi, &q[3]);
            if (q[0].z == 0 || q[1].z == 0 || q[2].z == 0 || q[3].z == 0) continue;
            float u = ((int)(t->x * 7) & 1), fade = d > k->far * s * .8f ? 1 : 0; (void)fade;
            for (int n = 0; n < 4; n++) { q[n].u = n > 1 ? 1 - u : u; q[n].v = !(n & 1); q[n].c = c; q[n].s = 0; }
            if (now != t->kind) head(HELD, &h_tex[k->tex]);
            now = t->kind; put(HELD, PVR_CMD_VERTEX, &q[0]); put(HELD, PVR_CMD_VERTEX, &q[1]); put(HELD, PVR_CMD_VERTEX, &q[2]); put(HELD, PVR_CMD_VERTEX_EOL, &q[3]); stat_tris += 2;
        }
    }
}

/* ---------------------------------------------------------------- sky */
APART void draw_sky(void) {
    static const float up[10] = { -.35f, -.04f, .10f, .32f, .62f, .90f, 1.15f, 1.34f, 1.48f, 1.5608f }; const int n = 20; static TV r[2][21]; if (trk->sky == 0xffff) return;
    for (int k = 0; k < 10; k++) {
        float c = cosf(up[k]) * 5000, z = sinf(up[k]) * 5000, v = clampf(1 - up[k] / (PI / 2), .004f, .994f);
        for (int i = 0; i <= n; i++) { TV *t = &r[k & 1][i]; float a = i * 2 * PI / n; project(cam[0] + cosf(a) * c, cam[1] + sinf(a) * c, cam[2] + z, t); t->z = t->z != 0 ? .00012f : 0; t->u = (a + trk->skyyaw) / (2 * PI); t->v = v; t->c = 0xffffffff; t->s = 0; if (k < 2) { float f = k ? .55f : 1; uint32_t q = trk->fog; t->c = 0xff000000 | 0x010101 * (uint32_t)(255 * (1 - f)); t->s = rgb(chan(q, 16) * f, chan(q, 8) * f, chan(q, 0) * f) & 0xffffff; } }
        if (!k) { head(PLAIN, &h_sky); continue; }
        const TV *a = r[(k & 1) ^ 1], *b = r[k & 1];
        for (int i = 0; i < n; i++) {
            const TV *q[4] = { &a[i], &b[i], &a[i + 1], &b[i + 1] }; int in = (q[0]->z != 0) + (q[1]->z != 0) + (q[2]->z != 0) + (q[3]->z != 0);
            if (in == 4) { if (outside(q[0], q[1], q[2]) && outside(q[1], q[2], q[3])) continue; for (int e = 0; e < 4; e++) put(PLAIN, e < 3 ? PVR_CMD_VERTEX : PVR_CMD_VERTEX_EOL, q[e]); }
            else if (in) {                                /* what the eye plane cuts is still far: its depth has to stay */
                for (int e = 0; e < 2; e++) { TV o[3], p[5]; int m = 0; for (int j = 0; j < 3; j++) { o[j] = *q[e + j]; if (o[j].z != 0) { o[j].x *= o[j].w; o[j].y *= o[j].w; } }
                    for (int j = 0; j < 3; j++) { const TV *f = &o[j], *g = &o[j < 2 ? j + 1 : 0]; if (f->w >= 5) p[m++] = *f; if ((f->w >= 5) != (g->w >= 5)) { float k_ = (5 - f->w) / (g->w - f->w); p[m++] = (TV){ 5, f->x + (g->x - f->x) * k_, f->y + (g->y - f->y) * k_, 0, f->u + (g->u - f->u) * k_, f->v + (g->v - f->v) * k_, f->c, f->s }; } }
                    if (m < 3) continue;
                    for (int j = 0; j < m; j++) { p[j].x /= p[j].w; p[j].y /= p[j].w; p[j].z = .00012f; }
                    put(PLAIN, PVR_CMD_VERTEX, &p[0]); put(PLAIN, PVR_CMD_VERTEX, &p[1]); put(PLAIN, m == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &p[m == 3 ? 2 : 3]); if (m > 3) put(PLAIN, PVR_CMD_VERTEX_EOL, &p[2]); }
            }
        }
    }
}

/* -------------------------------------------------------------- cars */
static float axis_light[3], axis_eye[3];
APART void car_mesh(const CarHead *h, const MeshRec *r, const pvr_poly_hdr_t *hd, int whole, uint32_t alpha, float dim) {
    const CarVert *v = (const CarVert *)((const char *)h + r->at); const uint16_t *x = (const uint16_t *)(v + r->nv); if (!r->ni || r->nv > NCACHE) return;
    const float *l = axis_light, *e = axis_eye; float hx = l[0] + e[0], hy = l[1] + e[1], hz = l[2] + e[2], hl = 31.99f / (sqrtf(hx * hx + hy * hy + hz * hz) + 1e-6f) / 127, lk = 63 / 127.0f * dim, lx = l[0] * lk, ly = l[1] * lk, lz = l[2] * lk; hx *= hl; hy *= hl; hz *= hl;
    TV *o = cache;
    for (int i = r->nv; i--; v++, o++) {
        __builtin_prefetch(v + 4); project(v->p[0], v->p[1], v->p[2], o); float a = v->n[0], b = v->n[1], c = v->n[2]; int light = (int)(a * lx + b * ly + c * lz), shiny = (int)(a * hx + b * hy + c * hz);
        o->u = v->uv[0] * (1 / 1024.0f); o->v = v->uv[1] * (1 / 1024.0f); o->c = (car_light[(v->n[2] + 128) >> 5][light < 0 ? 0 : light] & 0xffffff) | alpha; o->s = v->n[3] < 30 || light <= 0 || shiny < 0 ? 0 : car_gloss[v->n[3] < 100 ? shiny >> 1 : shiny];
    }
    const int over = alpha != 0xff000000; if (over) held = &clear;
    head(over ? HELD : PLAIN, hd); if (over) { if (whole) rows_held(cache, x, r->ni); else rows_held_edge(cache, x, r->ni); } else if (whole) rows_plain(cache, x, r->ni); else rows_edge(cache, x, r->ni);
}
static void turned(float *o, const float (*m)[3], const float *v) { for (int k = 0; k < 3; k++) o[k] = dot3(m[k], v); }
APART void draw_car(const Shown *s) {
    const CarHead *h = model[s->slot]; const CarState *c = s->car; int in; if (!h || !paint[s->slot].mem || !(in = seen(c->pos[0], c->pos[1], c->pos[2], h->r + 1))) return;
    float to[3] = { cam[0] - c->pos[0], cam[1] - c->pos[1], cam[2] - c->pos[2] }, d = norm3(to) * 320 / F; int far = d > 22 ? M_KINDS : 0; const uint32_t alpha = s->ghost > 0 ? (uint32_t)(255 * (1 - s->ghost)) << 24 : 0xff000000; const pvr_poly_hdr_t *ph = s->ghost > 0 ? paint[s->slot].g : paint[s->slot].h;
    turned(axis_light, c->m, trk ? trk->sun : (const float[3]){ .4f, .3f, .85f }); turned(axis_eye, c->m, to); place(c->m[0], c->m[1], c->m[2], c->pos, 1 / 4096.0f);
    for (int k = M_BODY; k <= M_INSIDE; k++) car_mesh(h, &h->mesh[far + k], &ph[h->mesh[far + k].pic], in > 1, alpha, k ? .8f : 1);
    if (d < 120) car_mesh(h, &h->mesh[far + M_GLASS], &paint[s->slot].g[P_GLASS], in > 1, s->ghost > 0 ? alpha >> 1 & 0xff000000 : c->round ? 0x50000000 : 0x90000000, 1);
    if (d < 150) for (int w = 0; w < c->nwheel && w < 8; w++) {
        const __typeof__(c->wheel[0]) *q = &c->wheel[w]; float X[3], Y[3], Z[3], m[3][3], flip = w & 1 ? -1 : 1, cs = cosf(q->steer), sn = sinf(q->steer), cr = cosf(q->spin), sr = sinf(q->spin);
        for (int k = 0; k < 3; k++) { float f = c->m[0][k] * cs + c->m[1][k] * sn, l = c->m[1][k] * cs - c->m[0][k] * sn; X[k] = f * cr - c->m[2][k] * sr; Z[k] = c->m[2][k] * cr + f * sr; Y[k] = l; }
        for (int k = 0; k < 3; k++) { X[k] *= flip; Y[k] *= flip; m[0][k] = X[k]; m[1][k] = Y[k]; m[2][k] = Z[k]; }
        turned(axis_light, m, trk ? trk->sun : (const float[3]){ .4f, .3f, .85f }); turned(axis_eye, m, to); place(X, Y, Z, q->pos, 1 / 4096.0f); int mm = far + (w < (c->nwheel == 2 ? 1 : 2) ? M_FRONT : M_REAR); car_mesh(h, &h->mesh[mm], &ph[h->mesh[mm].pic], in > 1, alpha, .8f);
    }
    mat_load(&view);
}

/* --------------------------------------------- shadows, marks, dust */
#define NPUFF 110
#define NMARK 220
static struct { float p[3], v[3], r, grow, t, life; uint32_t c; } puffs[NPUFF]; static int npuff;
static struct { float p[4][3]; uint8_t a, surf; } marks[NMARK]; static int nmark; static float lastmark[NSLOT][8][2][3]; static uint8_t marking[NSLOT][8];
void draw_effects_reset(void) { memset(puffs, 0, sizeof puffs); memset(marks, 0, sizeof marks); memset(marking, 0, sizeof marking); }
static float chance(void) { static uint32_t s = 7; s = s * 1103515245 + 12345; return (float)(s >> 16 & 0x7fff) / 32768; }
static void puff(const float *p, const float *v, float r, float grow, float life, uint32_t c) {
    __typeof__(puffs[0]) *q = &puffs[npuff++ % NPUFF]; for (int k = 0; k < 3; k++) { q->p[k] = p[k]; q->v[k] = v[k] + (chance() - .5f) * 1.2f; } q->r = r; q->grow = grow; q->t = q->life = life; q->c = c;
}
void draw_effects(const CarState *c, int slot, float dt) {
    static float wait[NSLOT]; wait[slot] -= dt; int now = wait[slot] <= 0; if (now) wait[slot] = .045f;
    for (int w = 0; w < c->nwheel && w < 8; w++) {
        const __typeof__(c->wheel[0]) *q = &c->wheel[w]; const float *n = c->m[2]; float slip = q->on ? q->slip : 0, p[2][3]; uint32_t dust = q->on ? rk_dust[q->surf] : 0;
        if (now && dust && (slip > .5f || c->speed > 9)) {
            float much = clampf(slip * .5f + c->speed * .012f, 0, 1), v[3] = { c->vel[0] * .18f, c->vel[1] * .18f, .7f + much }; uint32_t al = (uint32_t)((dust >> 24) * much);
            if (al > 8 && chance() < .35f + much) puff(q->down, v, .25f + .3f * chance(), 1.6f + 1.2f * much, .7f + .5f * chance(), al << 24 | (dust & 0xffffff));
        }
        for (int k = 0; k < 3; k++) { p[0][k] = q->down[k] + c->m[1][k] * .11f + n[k] * .03f; p[1][k] = q->down[k] - c->m[1][k] * .11f + n[k] * .03f; }
        if (slip > .7f) {
            float *l = lastmark[slot][w][0], dx = p[0][0] - l[0], dy = p[0][1] - l[1], dz = p[0][2] - l[2], d = dx * dx + dy * dy + dz * dz;
            if (!marking[slot][w]) { memcpy(l, p, 24); marking[slot][w] = 1; }
            else if (d > .36f) { if (d < 25) { __typeof__(marks[0]) *m = &marks[nmark++ % NMARK]; memcpy(m->p, l, 24); memcpy(m->p[2], p, 24); m->a = (uint8_t)clampf(slip * 60, 25, 90); m->surf = q->surf; } memcpy(l, p, 24); }
        } else marking[slot][w] = 0;
    }
    if (c->boosting > 0 && now) for (int k = 0; k < 2; k++) { float p[3], v[3]; for (int i = 0; i < 3; i++) { p[i] = c->pos[i] - c->m[0][i] * 2.1f + c->m[1][i] * (k ? .4f : -.4f); v[i] = c->vel[i] * .8f - c->m[0][i] * 6; } puff(p, v, .22f, .5f, .22f, 0x01000000 | 0xff50a0ff); }
}
#define NLOOSE 256
static struct { float o[3], v[3]; uint8_t on; } flying[NLOOSE];
int draw_loose(float dt) {
    const LooseRec *l = trk ? (const LooseRec *)((const uint8_t *)trk + trk->at[K_MORE]) : NULL; int n = trk ? trk->n[K_MORE] : 0, hit = 0; if (n > NLOOSE) n = NLOOSE;
    for (int i = 0; i < n; i++, l++) {
        __typeof__(flying[0]) *f = &flying[i]; float move[3] = { 0, 0, 0 };
        if (dt < 0) { for (int k = 0; k < 3; k++) { move[k] = -f->o[k]; f->o[k] = f->v[k] = 0; } f->on = 0; }
        else {
            for (int c = 0; c < nshown; c++) {
                if (shown[c].ghost > 0) continue;
                const CarState *q = shown[c].car; float d[3] = { l->x + f->o[0] - q->pos[0], l->y + f->o[1] - q->pos[1], l->z + f->o[2] - q->pos[2] }, a = dot3(d, q->m[0]), b = dot3(d, q->m[1]); if (d[0] * d[0] + d[1] * d[1] > 100 || fabsf(d[2]) > 1.6f + l->h / 2 || fabsf(a) > 2.1f + l->r || fabsf(b) > .95f + l->r || q->speed < 1) continue;
                float side = b > 0 ? 1 : -1; for (int k = 0; k < 3; k++) f->v[k] = q->vel[k] * 1.15f + q->m[1][k] * side * (1 + q->speed * .12f); f->v[2] += 1.5f + q->speed * .16f; if (!f->on && !c) hit = 1 + (int)q->speed;
                f->on = 1;
            }
            if (!f->on) continue;
            f->v[2] -= 9.8f * dt; for (int k = 0; k < 3; k++) move[k] = f->v[k] * dt; float z = rk_ground(&world, l->x + f->o[0] + move[0], l->y + f->o[1] + move[1], NULL, NULL) + l->h / 2 - (l->z + f->o[2]);
            if (z > move[2] && z > -1e5f) { move[2] = z > .5f && l->z + f->o[2] + z > l->z + 60 ? 0 : z; f->v[2] *= -.35f; f->v[0] *= .7f; f->v[1] *= .7f; if (fabsf(f->v[0]) + fabsf(f->v[1]) + fabsf(f->v[2]) < .6f) f->on = 0; }
            for (int k = 0; k < 3; k++) f->o[k] += move[k];
        }
        if (move[0] != 0 || move[1] != 0 || move[2] != 0) for (uint32_t k = 0; k < l->n; k++) { BlockRec *b = (BlockRec *)&blocks[l->block + k]; b->x += move[0]; b->y += move[1]; b->z += move[2]; }
    }
    return hit;
}
static void flat_quad(const pvr_poly_hdr_t *h, const float p[4][3], uint32_t c, const float (*uv)[2]) {
    TV t[4]; for (int k = 0; k < 4; k++) { project(p[k][0], p[k][1], p[k][2], &t[k]); t[k].c = c; t[k].s = 0; t[k].u = uv ? uv[k][0] : 0; t[k].v = uv ? uv[k][1] : 0; }
    static const pvr_poly_hdr_t *last; (void)last; if (h) head(PLAIN, h); quad(PLAIN, &t[0], &t[1], &t[2], &t[3]);
}
APART void shadow(const CarState *c, const CarHead *h) {
    float down[3] = { -c->m[2][0], -c->m[2][1], -c->m[2][2] }, o[3] = { c->pos[0], c->pos[1], c->pos[2] }; rkHit hit; if (down[2] > -.1f && !c->wheel[0].on) { down[0] = down[1] = 0; down[2] = -1; }
    if (!world.hgt || !seen(o[0], o[1], o[2], 4) || !rk_ray(&world, o, down, 8, &hit)) return;
    float X[3], Y[3], p[4][3], high = hit.d, a = clampf(1.15f - high * .16f, 0, .8f), lx = h->r * (c->round ? .8f : 1.02f), ly = c->round ? lx : h->r * .52f + .1f; float k0 = dot3(c->m[0], hit.n); for (int k = 0; k < 3; k++) X[k] = c->m[0][k] - hit.n[k] * k0; norm3(X); cross3(Y, hit.n, X);
    for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) p[i][k] = hit.p[k] + hit.n[k] * .06f + X[k] * (i & 1 ? lx : -lx) + Y[k] * (i & 2 ? ly : -ly);
    static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } }; flat_quad(&h_soft, p, (uint32_t)(a * 255) << 24, uv);
}
static void sprite(const float *p, float r, uint32_t c) {
    TV t; project(p[0], p[1], p[2], &t); if (t.z == 0 || t.w < .7f || t.w > far_) return;
    float s = r * F * t.z; if (t.x < -s || t.x > 640 + s || t.y < -s || t.y > 480 + s) return;
    vert(PVR_CMD_VERTEX, t.x - s, t.y + s, t.z, 0, 1, c); vert(PVR_CMD_VERTEX, t.x - s, t.y - s, t.z, 0, 0, c); vert(PVR_CMD_VERTEX, t.x + s, t.y + s, t.z, 1, 1, c); vert(PVR_CMD_VERTEX_EOL, t.x + s, t.y - s, t.z, 1, 0, c);
}
static float seconds;
APART void draw_water(void) {
    for (int i = 0, n = trk->n[K_FLUID]; i < n; i++) {
        const FluidRec *f = &fluids[i]; float r = sqrtf(f->wx * f->wx + f->wy * f->wy) / 2; if (!seen(f->x, f->y, f->z, r)) continue;
        int nx = (int)clampf(f->wx / 24, 1, 24), ny = (int)clampf(f->wy / 24, 1, 24); float cs = cosf(f->yaw), sn = sinf(f->yaw); static TV t[2][25]; head(PLAIN, &h_water); const float sx = trk->sun[0], sy = trk->sun[1], sz = trk->sun[2];
        for (int j = 0; j <= ny; j++) {
            for (int k = 0; k <= nx; k++) {
                float u = ((float)k / nx - .5f) * f->wx, v = ((float)j / ny - .5f) * f->wy, x = f->x + u * cs - v * sn, y = f->y + u * sn + v * cs, dx = x - cam[0], dy = y - cam[1], dz = f->z - cam[2], l = 1 / (sqrtf(dx * dx + dy * dy + dz * dz) + .01f); TV *q = &t[j & 1][k]; project(x, y, f->z, q); q->z *= .985f;
                float flat = 1 - clampf(-dz * l, 0, 1), sky = flat * flat * .62f, wave = .5f + .5f * sinf(x * .21f + seconds * 1.3f) * sinf(y * .17f - seconds), glint = clampf((dx * sx + dy * sy - dz * sz) * l, 0, 1); glint *= glint; glint *= glint; glint = glint * glint * .5f;
                uint32_t c = mixc(f->colour | 0xff000000, trk->fog | 0xff000000, sky); float a = (f->colour >> 24) + 90 * sky; q->c = (c & 0xffffff) | (uint32_t)clampf(a, 0, 245) << 24; uint32_t e = (uint32_t)((glint + .05f * wave) * 200); q->s = e * 0x010101; q->u = x * .06f + seconds * .03f; q->v = y * .06f; }
            if (j) for (int k = 0; k < nx; k++) quad(PLAIN, &t[(j & 1) ^ 1][k], &t[j & 1][k], &t[(j & 1) ^ 1][k + 1], &t[j & 1][k + 1]);
        }
    }
}
APART void draw_gate(void) {                               /* a ring of light around the next place to pass */
    if (!gate.on || !seen(gate.pos[0], gate.pos[1], gate.pos[2], gate.r + 12)) return;
    head(PLAIN, &h_gate); TV a = {0}, b = {0}; float glow = .5f + .2f * sinf(seconds * 5);
    for (int i = 0; i <= 16; i++) {
        float an = i * 2 * PI / 16, x = gate.pos[0] + cosf(an) * gate.r, y = gate.pos[1] + sinf(an) * gate.r; TV c, d; project(x, y, gate.pos[2] - 2.5f, &c); project(x, y, gate.pos[2] + 4, &d); c.c = (uint32_t)(glow * 150) << 24 | 0x40c0ff; d.c = 0x0040c0ff; c.s = d.s = 0; c.u = c.v = d.u = d.v = 0;
        if (i) quad(PLAIN, &a, &b, &c, &d);
        a = c; b = d;
    }
}
APART void see_through(float dt) {
    head(PLAIN, &h_mark); for (int i = 0; i < NMARK; i++) if (marks[i].a) { const float *p = marks[i].p[0]; float dx = p[0] - cam[0], dy = p[1] - cam[1]; if (dx * dx + dy * dy < 90 * 90 && seen(p[0], p[1], p[2], 3)) flat_quad(NULL, marks[i].p, (uint32_t)marks[i].a << 24 | (rk_dust[marks[i].surf] >> 2 & 0x3f3f3f), NULL); }
    for (int i = 0; i < nshown; i++) if (model[shown[i].slot] && shown[i].ghost <= 0) shadow(shown[i].car, model[shown[i].slot]);
    draw_water(); give(&clear); draw_gate(); mat_load(&view);
    head(PLAIN, &h_soft);
    for (int i = 0; i < NPUFF; i++) {
        __typeof__(puffs[0]) *q = &puffs[i]; if (q->t <= 0) continue;
        q->t -= dt; q->r += q->grow * dt; float k = 1 - 1.5f * dt; for (int j = 0; j < 3; j++) { q->p[j] += q->v[j] * dt; q->v[j] *= k; } if (q->t <= 0) continue;
        sprite(q->p, q->r, (uint32_t)((q->c >> 24) * (q->t / q->life)) << 24 | (q->c & 0xffffff));
    }
}

/* ----------------------------------------------------------- overlay */
static float zed; static const pvr_poly_hdr_t *now;
static void use(const pvr_poly_hdr_t *h) { if (now != h) { pvr_prim(h, 32); now = h; } zed += .01f; }
static int glyph(const char **s) { int c = (uint8_t)*(*s)++; if ((c == 0xc2 || c == 0xc3) && ((uint8_t)**s & 0xc0) == 0x80) c = (c & 3) << 6 | ((uint8_t)*(*s)++ & 63); return c >= 160 ? c - 64 : c >= 32 && c < 127 ? c - 32 : 0; }
float text_width(float size, const char *s) { float w = 0; while (*s) w += widths[glyph(&s)]; return w * size; }
static void letters(float x, float y, float k, uint32_t c, const char *s) {
    while (*s) {
        int i = glyph(&s), w = widths[i]; float u = (i % 16) * 32 / 512.0f, v = (i / 16) * 40 / 512.0f, U = u + 31.5f / 512, V = v + 39.5f / 512;
        if (i) { vert(PVR_CMD_VERTEX, x, y + 39.5f * k, zed, u, V, c); vert(PVR_CMD_VERTEX, x, y, zed, u, v, c); vert(PVR_CMD_VERTEX, x + 31.5f * k, y + 39.5f * k, zed, U, V, c); vert(PVR_CMD_VERTEX_EOL, x + 31.5f * k, y, zed, U, v, c); }
        x += w * k;
    }
}
float text(float x, float y, float size, uint32_t c, const char *fmt, ...) {
    char b[160]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    use(&h_font); letters(x + 1.5f, y + 1.5f, size, (c >> 25) << 24, b); zed += .01f; letters(x, y, size, c, b); return x + text_width(size, b);
}
void center(float x, float y, float size, uint32_t c, const char *s) { text(x - text_width(size, s) / 2, y, size, c, "%s", s); }
void box(float x0, float y0, float x1, float y1, uint32_t a, uint32_t b) { use(&h_flat_tr); vert(PVR_CMD_VERTEX, x0, y1, zed, 0, 0, b); vert(PVR_CMD_VERTEX, x0, y0, zed, 0, 0, a); vert(PVR_CMD_VERTEX, x1, y1, zed, 0, 0, b); vert(PVR_CMD_VERTEX_EOL, x1, y0, zed, 0, 0, a); }
void line(float x0, float y0, float x1, float y1, float w, uint32_t c) {
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy) + 1e-3f, nx = -dy / l * w / 2, ny = dx / l * w / 2;
    use(&h_flat_tr); vert(PVR_CMD_VERTEX, x0 + nx, y0 + ny, zed, 0, 0, c); vert(PVR_CMD_VERTEX, x0 - nx, y0 - ny, zed, 0, 0, c); vert(PVR_CMD_VERTEX, x1 + nx, y1 + ny, zed, 0, 0, c); vert(PVR_CMD_VERTEX_EOL, x1 - nx, y1 - ny, zed, 0, 0, c);
}
void dot(float x, float y, float r, uint32_t c) { static const float o[8][2] = { { -1, .4f }, { -1, -.4f }, { -.4f, 1 }, { -.4f, -1 }, { .4f, 1 }, { .4f, -1 }, { 1, .4f }, { 1, -.4f } }; use(&h_flat_tr); for (int i = 0; i < 8; i++) vert(i < 7 ? PVR_CMD_VERTEX : PVR_CMD_VERTEX_EOL, x + o[i][0] * r, y + o[i][1] * r, zed, 0, 0, c); }
void picture(const Pic *p, float x0, float y0, float x1, float y1, uint32_t c) { if (!p || !p->mem) return; use(&p->h); vert(PVR_CMD_VERTEX, x0, y1, zed, 0, 1, c); vert(PVR_CMD_VERTEX, x0, y0, zed, 0, 0, c); vert(PVR_CMD_VERTEX, x1, y1, zed, 1, 1, c); vert(PVR_CMD_VERTEX_EOL, x1, y0, zed, 1, 0, c); }

/* ------------------------------------------------------------- frame */
void draw_frame(void (*overlay)(void), float dt, int scene) {
    stat_tris = 0; scene = scene && trk; seconds += dt; if (seconds > 6283.18f) seconds = 0; gust = sinf(seconds * 1.7f) + .5f * sinf(seconds * 4.1f); holes.at = holes.from; clear.at = clear.from;
    if (scene) find_blocks();
    pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY);
    if (scene) { mat_load(&view); draw_sky(); draw_ground(); draw_blocks(); draw_trees(); }
    else { pvr_prim(&h_flat, 32); vert(PVR_CMD_VERTEX, 0, 480, .001f, 0, 0, 0xff080a10); vert(PVR_CMD_VERTEX, 0, 0, .001f, 0, 0, 0xff202c40); vert(PVR_CMD_VERTEX, 640, 480, .001f, 0, 0, 0xff080a10); vert(PVR_CMD_VERTEX_EOL, 640, 0, .001f, 0, 0, 0xff202c40); mat_load(&view); }
    for (int i = 0; i < nshown; i++) draw_car(&shown[i]);
    pvr_list_finish();
    if (holes.at > holes.from) { pvr_list_begin(PVR_LIST_PT_POLY); give(&holes); pvr_list_finish(); }
    pvr_list_begin(PVR_LIST_TR_POLY); mat_load(&view); if (scene) see_through(dt); else give(&clear);
    now = NULL; zed = 10; if (overlay) overlay();
    pvr_list_finish(); pvr_scene_finish();
}

/* ------------------------------------------------------------- start */
enum { FOG = 1, ADD = 2, CLAMP = 4, SPEC = 8, WRITE = 16 };
static void header(pvr_poly_hdr_t *h, int list, pvr_ptr_t tex, int fmt, int w, int high, int mip, int how) {
    pvr_poly_cxt_t c; if (!tex) pvr_poly_cxt_col(&c, list); else { pvr_poly_cxt_txr(&c, list, fmt, w, high, tex, PVR_FILTER_BILINEAR); c.txr.mipmap = mip; c.txr.env = list == PVR_LIST_OP_POLY ? PVR_TXRENV_MODULATE : PVR_TXRENV_MODULATEALPHA; if (how & CLAMP) c.txr.uv_clamp = PVR_UVCLAMP_V; }
    c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = how & FOG ? PVR_FOG_TABLE : PVR_FOG_DISABLE; if (how & SPEC) c.gen.specular = PVR_SPECULAR_ENABLE;
    if (list == PVR_LIST_TR_POLY && !(how & WRITE)) c.depth.write = PVR_DEPTHWRITE_DISABLE;
    if (how & ADD) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; }
    pvr_poly_compile(h, &c);
}
static int format(int flags) { return (flags & 1 ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE; }
int draw_init(const uint8_t *font) {
    pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1280 * 1024, 0, 0, 1, 3, 0 }; if (pvr_init(&p) < 0) return -1;
    pvr_set_zclip(0.000001f); for (int i = 0; i < 64; i++) { g6[i] = (uint32_t)(i * 255 / 63) << 8; if (i < 32) { r5[i] = 0xff000000 | (uint32_t)(i * 255 / 31) << 16; b5[i] = i * 255 / 31; } }
    holes.most = 9000; clear.most = 12000; holes.from = memalign(32, (holes.most + 1) * 32); clear.from = memalign(32, (clear.most + 1) * 32); fontmem = pvr_mem_malloc(512 * 512 * 2); softmem = pvr_mem_malloc(32 * 32 * 2); if (!holes.from || !clear.from || !fontmem || !softmem) return -1;
    memcpy(widths, font + 4, 192); pvr_txr_load_ex(font + 224, fontmem, 512, 512, PVR_TXRLOAD_16BPP); static uint16_t ball[32 * 32] __attribute__((aligned(32)));
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { float d = hypotf(x - 15.5f, y - 15.5f) / 15.5f, a = clampf(1.15f - d, 0, 1); a = clampf(a, 0, 1); ball[y * 32 + x] = (uint16_t)(a * a * (3 - 2 * a) * 15.4f) << 12 | 0xfff; }
    pvr_txr_load_ex(ball, softmem, 32, 32, PVR_TXRLOAD_16BPP); const int fmt = PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED;
    header(&h_flat, PVR_LIST_OP_POLY, NULL, 0, 0, 0, 0, 0); header(&h_flat_tr, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, 0); header(&h_mark, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, FOG); header(&h_add, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, ADD); header(&h_gate, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, ADD); header(&h_water, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, FOG | SPEC);
    header(&h_font, PVR_LIST_TR_POLY, fontmem, fmt, 512, 512, 0, 0); header(&h_soft, PVR_LIST_TR_POLY, softmem, fmt, 32, 32, 0, FOG); return 0;
}
void pic_free(Pic *p) { if (p->mem) pvr_mem_free(p->mem); p->mem = NULL; }
int pic_load(Pic *p, const void *data, int w, int h, int flags) {
    pic_free(p); uint32_t bytes = (2048 + w * h / 4 + 31) & ~31; if (!(p->mem = pvr_mem_malloc(bytes))) return -1;
    pvr_txr_load(data, p->mem, bytes); p->w = w; p->high = h; header(&p->h, PVR_LIST_TR_POLY, p->mem, format(flags), w, h, 0, 0); return 0;
}
const Pic *draw_map(void) { return &mappic; }
void draw_drop_track(void) { if (texmem) { pvr_wait_render_done(); pvr_mem_free(texmem); } free(h_tex); free(h_glass); free(h_layer); free(chunk); texmem = NULL; h_tex = h_glass = h_layer = NULL; chunk = NULL; trk = NULL; mappic.mem = NULL; memset(&world, 0, sizeof world); draw_effects_reset(); }
int draw_track(uint8_t *f, const uint8_t *pictures) {
    draw_drop_track(); const TrackHead *h = (const TrackHead *)f; if (memcmp(h->magic, "RKT1", 4) || memcmp(pictures, "RKX1", 4)) return -1;
    texs = (void *)(f + h->at[K_TEX]); blocks = (void *)(f + h->at[K_BLOCK]); batches = (void *)(f + h->at[K_BATCH]); verts = (void *)(f + h->at[K_VERT]); indices = (void *)(f + h->at[K_INDEX]); ground = (void *)(f + h->at[K_GROUND]); layers = (void *)(f + h->at[K_LAYER]); trees = (void *)(f + h->at[K_TREE]); kinds = (void *)(f + h->at[K_TREEKIND]); treestart = (void *)(f + h->at[K_TREEGRID]); fluids = (void *)(f + h->at[K_FLUID]);
    if (rk_world_use(&world, f + h->at[K_HGT], f + h->at[K_TRI], f + h->at[K_POST])) return -2;
    const int n = h->n[K_TEX]; h_tex = memalign(32, n * sizeof *h_tex); h_glass = memalign(32, n * sizeof *h_glass); h_layer = memalign(32, 8 * sizeof *h_layer); texmem = pvr_mem_malloc(h->texbytes); trk = h; if (!h_tex || !h_glass || !h_layer || !texmem || !chunks_make()) { draw_drop_track(); return -3; }
    pvr_txr_load(pictures + 32, texmem, h->texbytes);
    for (int i = 0; i < n; i++) {
        const TexRec *t = &texs[i]; pvr_ptr_t at = (char *)texmem + t->at; int fmt = format(t->flags), mip = t->flags & 2 ? PVR_MIPMAP_DISABLE : PVR_MIPMAP_ENABLE; header(&h_tex[i], t->flags & 1 ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY, at, fmt, t->w, t->h, mip, FOG); header(&h_glass[i], PVR_LIST_TR_POLY, at, fmt, t->w, t->h, mip, FOG);
        if (i == h->sky) header(&h_sky, PVR_LIST_OP_POLY, at, fmt, t->w, t->h, 0, CLAMP | SPEC);
        if (i == h->map) { mappic.mem = at; mappic.w = t->w; mappic.high = t->h; header(&mappic.h, PVR_LIST_TR_POLY, at, fmt, t->w, t->h, 0, 0); }
    }
    for (int i = 0; i < (int)h->n[K_LAYER] && i < 8; i++) h_layer[i] = h_tex[layers[i].tex];
    memset(flying, 0, sizeof flying); daylight(); return 0;
}
int draw_model(int slot, const uint8_t *f, int skin) {
    __typeof__(paint[0]) *p = &paint[slot]; if (p->mem) { pvr_wait_render_done(); pvr_mem_free(p->mem); p->mem = NULL; } model[slot] = NULL; const CarHead *h = (const CarHead *)f; if (!h || memcmp(h->magic, "RKC1", 4)) return -1;
    uint32_t all = 0; for (int k = 0; k < P_CARPICS; k++) all += h->pic[k].bytes; if (!(p->mem = pvr_mem_malloc(all))) return -2;
    all = 0; for (int k = 0; k < P_CARPICS; k++) {
        const PicRec *r = &h->pic[k]; if (!r->bytes) continue;
        pvr_ptr_t at = (char *)p->mem + all; pvr_txr_load(f + r->at + (k == P_BODY ? h->skinstep * (skin % h->nskin) : 0), at, r->bytes); all += r->bytes; header(&p->h[k], PVR_LIST_OP_POLY, at, format(r->flags), r->w, r->h, PVR_MIPMAP_ENABLE, FOG | SPEC); header(&p->g[k], PVR_LIST_TR_POLY, at, format(r->flags), r->w, r->h, PVR_MIPMAP_ENABLE, FOG | SPEC);
    }
    model[slot] = h; if (!trk) { static TrackHead plain = { .ambient = 0xff707880, .direct = 0xffc0b8b0, .fog = 0xff203040, .fog0 = 5000, .fog1 = 9000 }; trk = &plain; daylight(); trk = NULL; }
    return 0;
}
