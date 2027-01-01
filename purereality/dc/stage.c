/* Draws a scene of convert/scene.py: what is in sight, near or far version, with fog, people and letters above it.
   x forward, y right, z up, as in the Unreal Engine. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "view.h"
#define PI 3.14159265f
#define NEAR 8.f
#define STEPS 32
#define DIM 7                                           /* so many steps darker can the light of a level be that was calculated before */
#define BURN 6                                          /* how strong lamps are, in steps */
#define LAMPS 3
#define SQ ((pvr_vertex_t *)0xe0000000)
typedef struct { float x, y, z, w; int32_t c; } T;     /* x and y already on the screen if z >= NEAR */
uint32_t stage_busy; int stage_seen, stage_vertices; int stage_cost[4];     /* points of what is near, far, people, sky and letters */
static Scene *s; static const uint8_t *letters; static pvr_poly_hdr_t *hdr[2], h_sky, h_text, h_flat, h_shade; static T *t; static T *room; static uint32_t roomy; enum { ROOM = 24000 };     /* t: the points now in work, one of the places in room */
static float (*pos)[3], (*nrm)[3]; static uint32_t *lit; static pvr_poly_hdr_t h_glow, h_box, h_beam; static int16_t (*by)[LAMPS]; static float *under; static float dark, all_[3], sun_[3], warm[3]; static uint32_t fresh; static int dim; static const Box *box; static int nbox;
static float eye[3], ax[3], ay[3], az[3]; static float zoom = 520, slope[2] = { 612, 574 }; static T **kept; enum { PEOPLE = PEOPLE_MOST }; static int16_t *sight; static uint8_t *less; static int nsight; static float *away; enum { MOST = 45000 };       /* points in one picture; what is far falls away first */
static int nearer(const void *a, const void *b) { float d = away[*(const int16_t *)a] - away[*(const int16_t *)b]; return (d > 0) - (d < 0); }
static float reach_[4] = { 0, 1, 1, 1 }, noon[3]; static int hour_; static uint8_t *idle;      /* how much of the sun gets to a point: what it is at this hour and at the next, and how far it is between them. idle: materials that show nothing now */
static float FAR = 9000; static float sky_c[5][3]; static const float sky_day[5][3] = { { .50f, .57f, .62f }, { .68f, .77f, .84f }, { .46f, .62f, .80f }, { .20f, .36f, .66f }, { .11f, .23f, .52f } };

static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void norm(float *a) { float l = dot(a, a); if (l > 0) { l = 1 / sqrtf(l); for (int i = 0; i < 3; i++) a[i] *= l; } }
static void cross(float *o, const float *a, const float *b) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
void stage_look(const float *from, const float *at) { const float up[3] = { 0, 0, 1 }; for (int i = 0; i < 3; i++) { eye[i] = from[i]; az[i] = at[i] - from[i]; } norm(az); cross(ax, up, az); norm(ax); cross(ay, az, ax); }
void stage_wideness(float d) { zoom = 240 / (tanf(d * PI / 360) * 9 / 16); slope[0] = sqrtf(zoom * zoom + 322 * 322); slope[1] = sqrtf(zoom * zoom + 242 * 242); }
static uint32_t rgb(float r, float g, float b) { r = r < 0 ? 0 : r > 1 ? 1 : r; g = g < 0 ? 0 : g > 1 ? 1 : g; b = b < 0 ? 0 : b > 1 ? 1 : b; return (int)(r * 255) << 16 | (int)(g * 255) << 8 | (int)(b * 255); }
/* straight into the two store queues, one after the other */
static pvr_vertex_t *sq;
static inline void put(float x, float y, float z, float u, float v, uint32_t c, int last) { pvr_vertex_t *o = sq; sq = (pvr_vertex_t *)((uint32_t)o ^ 32); o->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; o->x = x; o->y = y; o->z = z; o->u = u; o->v = v; o->argb = c; o->oargb = 0; sq_flush(o); stage_vertices++; }
static inline void header(const pvr_poly_hdr_t *h) { const uint32_t *a = (const uint32_t *)h; uint32_t *b = (uint32_t *)sq; sq = (pvr_vertex_t *)((uint32_t)b ^ 32); for (int i = 0; i < 8; i++) b[i] = a[i]; sq_flush(b); }
/* a whole band, the points already done */
static void band(const T *t, const float (*uv)[2], const uint32_t *l, const uint16_t *w) {
    uint32_t o = (uint32_t)sq; int n = 0;
    for (uint32_t i = *w; i != 0xffff; n++) {
        const T *p = &t[i]; const float *q = uv[i]; pvr_vertex_t *v = (pvr_vertex_t *)o; uint32_t next = *++w; o ^= 32;
        v->flags = next == 0xffff ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; v->x = p->x; v->y = p->y; v->z = p->w; v->u = q[0]; v->v = q[1]; v->argb = l[p->c]; v->oargb = 0; sq_flush(v); i = next;
    }
    sq = (pvr_vertex_t *)o; stage_vertices += n;
}

static uint32_t between(uint32_t a, uint32_t b, float f) {
    if (a == b) return a;
    uint32_t c = 0; for (int i = 0; i < 32; i += 8) { int x = a >> i & 255, y = b >> i & 255; c |= (uint32_t)(x + (y - x) * f) << i; } return c;
}
static void clipped(const T *const *p, const float (*uv)[2], const uint16_t *i) {       /* a triangle that reaches behind the camera */
    float q[4][5]; uint32_t c[4]; int m = 0;
    for (int k = 0; k < 3; k++) {
        const T *a = p[k], *b = p[(k + 1) % 3]; const float *u = uv[i[k]], *v = uv[i[(k + 1) % 3]]; int in = a->z >= NEAR, on = b->z >= NEAR;
        float ax_ = in ? (a->x - 320) * a->z : a->x, ay_ = in ? (240 - a->y) * a->z : a->y, bx = on ? (b->x - 320) * b->z : b->x, by = on ? (240 - b->y) * b->z : b->y;
        if (in) { c[m] = a->c; q[m][0] = ax_; q[m][1] = ay_; q[m][2] = a->z; q[m][3] = u[0]; q[m++][4] = u[1]; }
        if (in != on) { float f = (NEAR - a->z) / (b->z - a->z); c[m] = between(a->c, b->c, f); q[m][0] = ax_ + (bx - ax_) * f; q[m][1] = ay_ + (by - ay_) * f; q[m][2] = NEAR; q[m][3] = u[0] + (v[0] - u[0]) * f; q[m++][4] = u[1] + (v[1] - u[1]) * f; }
    }
    static const int order[2][4] = { { 0, 1, 2, 0 }, { 0, 1, 3, 2 } }; for (int k = 0; k < m; k++) { int o = order[m == 4][k]; float *a = q[o], w = 1 / a[2]; put(320 + a[0] * w, 240 - a[1] * w, w, a[3], a[4], c[o], k == m - 1); }
}
/* what shines shows what is around it: the sky of this hour, a dark line where trees and houses would be, and the street. In steps from straight down to straight up */
static uint32_t around[65][3]; static float shine_out[3][3]; static float shine_at[3], shine_up[3], shine_sun[3];
static void surroundings(void) {
    for (int i = 0; i < 65; i++) for (int k = 0; k < 3; k++) {
        float u = (i - 32) / 32.f, c; if (u < 0) c = sky_c[1][k] * (.22f - .08f * u); else if (u < .22f) c = sky_c[1][k] * .30f; else if (u < .34f) c = sky_c[1][k] * (.30f + (u - .22f) / .12f * .75f); else { float f = (u - .34f) / .66f; c = sky_c[1][k] * 1.05f * (1 - f) + sky_c[3][k] * f; }
        around[i][k] = (uint32_t)(c * 255);
    }
}
static void shine(const float (*k)[4]) {                /* eye, sun and up as the model sees them */
    for (int j = 0; j < 3; j++) { float c[3] = { k[0][j], k[1][j], k[2][j] }, d[3] = { eye[0] - k[0][3], eye[1] - k[1][3], eye[2] - k[2][3] }, l = dot(c, c), i = l > 0 ? 1 / sqrtf(l) : 0; shine_at[j] = dot(c, d) * i * i; shine_up[j] = c[2] * i; shine_sun[j] = -dot(c, s->light) * i; for (int n = 0; n < 3; n++) shine_out[n][j] = c[n] * i; }
}
/* uv: with a texture the chip adds what is mirrored */
static void shining(const T *t, const Mesh *m, const float (*uv)[2], const uint32_t *l, const uint16_t *w) {
    for (uint32_t i = *w; i != 0xffff;) {
        const T *p = &t[i]; const int8_t *q = m->nrm[i]; uint32_t next = *++w; pvr_vertex_t *v = sq; sq = (pvr_vertex_t *)((uint32_t)v ^ 32);
        float n[3] = { q[0] * (1 / 127.f), q[1] * (1 / 127.f), q[2] * (1 / 127.f) }, e[3] = { shine_at[0] - m->pos[i][0], shine_at[1] - m->pos[i][1], shine_at[2] - m->pos[i][2] }, d = 1 / sqrtf(dot(e, e) + 1); e[0] *= d; e[1] *= d; e[2] *= d;
        float c = dot(e, n), r[3] = { 2 * c * n[0] - e[0], 2 * c * n[1] - e[1], 2 * c * n[2] - e[2] }, a = 1 - fabsf(c), f = a < 0 ? 0 : a * a, sun = dot(r, shine_sun); f = .15f + .75f * f * f; int u = 32 + (int)(dot(r, shine_up) * 32), g = (int)(f * 256); const uint32_t *o = around[u < 0 ? 0 : u > 64 ? 64 : u];
        uint32_t x = l[p->c], h = 0; if (sun > .9f && dark < .5f && p->c % STEPS > STEPS / 2) h = (uint32_t)((sun - .9f) * 1900);
        uint32_t y = uv ? 0 : x; uint32_t R = (y >> 16 & 255) + (o[0] * g >> 8) + h, G = (y >> 8 & 255) + (o[1] * g >> 8) + h, B = (y & 255) + (o[2] * g >> 8) + h; R = R > 255 ? 255 : R; G = G > 255 ? 255 : G; B = B > 255 ? 255 : B;
        v->flags = next == 0xffff ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; v->x = p->x; v->y = p->y; v->z = p->w; y = R << 16 | G << 8 | B; if (uv) { v->u = uv[i][0]; v->v = uv[i][1]; v->argb = x; v->oargb = y; } else { v->u = v->v = 0; v->argb = (x & 0xff000000) | y; v->oargb = 0; } sq_flush(v); i = next; stage_vertices++;
    }
}
/* From near a second pass lays a picture of the surroundings over what shines: the sky, a row of houses and trees, the street. It is made here, as seen from above
   in a round mirror: the middle is straight up, the edge looks down to the ground. The chip adds it, the more the flatter one looks at the surface */
enum { MIRROR = 128 }; static pvr_poly_hdr_t h_mirror[3]; static int mirror_now; static float mirror_tint[3]; static const float WIDE = 1.6f;
static float bumpy(int i) { uint32_t r = i * 2654435761u; r ^= r >> 15; r *= 2246822519u; return (r >> 16) / 65536.f; }
static const char *mirror_init(void) {
    uint16_t *b = memalign(32, MIRROR * MIRROR * 2); float (*big)[3] = malloc(2 * MIRROR * MIRROR * sizeof *big); pvr_ptr_t x = pvr_mem_malloc(MIRROR * MIRROR * 2); if (!b || !big || !x) return "out of memory";
    for (int j = 0; j < MIRROR; j++) for (int i = 0; i < MIRROR; i++) {
        float u = ((i + .5f) / MIRROR * 2 - 1) * WIDE, v = ((j + .5f) / MIRROR * 2 - 1) * WIDE, q = u * u + v * v, z = (1 - q) / (1 + q), a = (atan2f(v, u) / PI + 1) * 11, o[3]; int k = (int)a; float e = a - k;
        float top = .16f + .34f * bumpy(k % 22) * (bumpy(k % 22 + 40) > .2f), low = bumpy(k % 22 + 90); if (e < .06f || e > .94f) top *= .55f;
        if (z > top) { float f = (z - top) / (1 - top), c = .5f + .5f * sinf(u * 5 + 2 * sinf(v * 4)) * sinf(v * 6 + 1.5f * sinf(u * 3)); f = sqrtf(f); c = c * c * .35f; o[0] = .95f - .62f * f; o[1] = .98f - .46f * f; o[2] = 1 - .22f * f; for (int n = 0; n < 3; n++) o[n] += (1 - o[n]) * c; }
        else if (z > 0) { int dark_ = ((int)(e * 7) & 1) && ((int)(z * 34) & 1); float c = (.20f + .22f * low) * (dark_ ? .45f : 1); o[0] = c * 1.1f; o[1] = c; o[2] = c * .9f; }
        else { float c = .30f + .5f * z; if (c < .08f) c = .08f; o[0] = o[1] = c; o[2] = c * .97f; }
        memcpy(big[j * MIRROR + i], o, 12);
    }
    enum { SOFT = 1 }; float (*from)[3] = big, (*to)[3] = big + MIRROR * MIRROR;         /* large triangles bend a sharp line into teeth: a soft one looks like paint */
    for (int pass = 0; pass < 4; pass++) { int step = pass & 1 ? MIRROR : 1; for (int j = 0; j < MIRROR; j++) for (int i = 0; i < MIRROR; i++) for (int n = 0; n < 3; n++) {
        int at = pass & 1 ? j : i; float sum = 0; for (int d = -SOFT; d <= SOFT; d++) { int k = at + d < 0 ? 0 : at + d >= MIRROR ? MIRROR - 1 : at + d; sum += from[j * MIRROR + i + (k - at) * step][n]; } to[j * MIRROR + i][n] = sum / (2 * SOFT + 1); } float (*h)[3] = from; from = to; to = h; }
    for (int j = 0; j < MIRROR; j++) for (int i = 0; i < MIRROR; i++) { const float *o = from[j * MIRROR + i]; int at = 0; for (int n = 0; n < 7; n++) at |= (i >> n & 1) << (2 * n + 1) | (j >> n & 1) << 2 * n; b[at] = (int)(o[0] * 31) << 11 | (int)(o[1] * 63) << 5 | (int)(o[2] * 31);
    }
    pvr_txr_load(b, x, MIRROR * MIRROR * 2); free(b); free(big); pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED, MIRROR, MIRROR, x, PVR_FILTER_BILINEAR);
    c.blend.src = c.blend.dst = PVR_BLEND_ONE; c.txr.env = PVR_TXRENV_MODULATE; c.txr.uv_clamp = PVR_UVCLAMP_UV; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.comparison = PVR_DEPTHCMP_GEQUAL; c.depth.write = PVR_DEPTHWRITE_DISABLE;
    for (int k = 0; k < 3; k++) { c.gen.culling = k == 2 ? PVR_CULLING_NONE : k ? PVR_CULLING_CCW : PVR_CULLING_CW; pvr_poly_compile(&h_mirror[k], &c); } return NULL;
}
static void mirrors(const T *t, const Mesh *m, const uint16_t *w) {
    for (uint32_t i = *w; i != 0xffff;) {
        const T *p = &t[i]; const int8_t *q = m->nrm[i]; uint32_t next = *++w; pvr_vertex_t *v = sq; sq = (pvr_vertex_t *)((uint32_t)v ^ 32);
        float n[3] = { q[0] * (1 / 127.f), q[1] * (1 / 127.f), q[2] * (1 / 127.f) }, e[3] = { shine_at[0] - m->pos[i][0], shine_at[1] - m->pos[i][1], shine_at[2] - m->pos[i][2] }, d = 1 / sqrtf(dot(e, e) + 1); e[0] *= d; e[1] *= d; e[2] *= d;
        float c = dot(e, n), r[3] = { 2 * c * n[0] - e[0], 2 * c * n[1] - e[1], 2 * c * n[2] - e[2] }, a = 1 - fabsf(c), f = a < 0 ? 0 : a * a; f = (.20f + .75f * f * f) * 255;
        float x = dot(shine_out[0], r), y = dot(shine_out[1], r), z = 1 + dot(shine_out[2], r); if (z < .5f) { float l = .8660254f / sqrtf(x * x + y * y + 1e-6f); x *= l; y *= l; z = .5f; } z = .5f / (WIDE * z);
        v->flags = next == 0xffff ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; v->x = p->x; v->y = p->y; v->z = p->w; v->u = .5f + x * z; v->v = .5f + y * z; v->argb = 0xff000000 | (int)(f * mirror_tint[0]) << 16 | (int)(f * mirror_tint[1]) << 8 | (int)(f * mirror_tint[2]); v->oargb = 0; sq_flush(v); i = next; stage_vertices++;
    }
}
/* the points are in t, their brightness as a step in c. Bands end with ffff. at: where the model stands, if it may shine */
enum { LEAVES = 170 };          /* leaves and fences nearer than this would hide everything: they are left out, like twigs one pushes aside */
static void bands(const Mesh *m, const uint32_t *use, int list, int cut, int mirrored, const float (*at)[4]) {
    int ready = 0;
    for (uint32_t k = 0; k < m->nparts; k++) {
        int f = s->material[use[k]].flags; if (list == 2 && mirror_now && !cut && at && (f & (SHINY | ALPHA | ADD)) == SHINY) {
            if (!ready) { shine(at); ready = 1; } header(&h_mirror[f & BOTH ? 2 : mirrored]); for (const uint16_t *w = m->part[k].w, *end = w + m->part[k].n; w < end;) { mirrors(t, m, w); while (*w++ != 0xffff); } continue;
        }
        if (idle[use[k]] || (f & (ALPHA | ADD) ? 2 : f & MASKED ? 1 : 0) != list) continue;
        const uint32_t *l = lit + (use[k] * (dim + BURN) + dim) * STEPS; const uint16_t *w = m->part[k].w, *end = w + m->part[k].n; const float (*uv)[2] = m->uv; header(&hdr[mirrored][use[k]]);
        int glossy = at && f & SHINY && (!mirror_now || cut); if (glossy && !ready) { shine(at); ready = 1; }
        if (!cut) { while (w < end) { if (glossy) shining(t, m, s->material[use[k]].texture < 0 ? NULL : uv, l, w); else band(t, uv, l, w); while (*w++ != 0xffff); } continue; }
        while (w < end) {
            const uint16_t *e = w, *from = w; int whole = 1, gaps = at && f & MASKED; const float from_ = gaps ? LEAVES : NEAR; while (*e != 0xffff) whole &= t[*e++].z >= from_;
            if (whole && glossy) shining(t, m, s->material[use[k]].texture < 0 ? NULL : uv, l, w); else if (whole) band(t, uv, l, w);
            else for (; w + 2 < e; w++) { T q[3] = { t[w[0]], t[w[1]], t[w[2]] }; const T *p[3] = { q, q + 1, q + 2 }; const uint16_t *o = w; uint16_t back[3] = { w[1], w[0], w[2] }; if ((w - from) & 1) { T x = q[0]; q[0] = q[1]; q[1] = x; o = back; } int n = 0; for (int i = 0; i < 3; i++) { n += q[i].z >= from_; q[i].c = l[q[i].c]; } if (gaps && n < 3) continue; if (n == 3) for (int i = 0; i < 3; i++) put(q[i].x, q[i].y, q[i].w, uv[o[i]][0], uv[o[i]][1], q[i].c, i == 2); else if (n) clipped(p, uv, o); }
            w = e + 1;
        }
    }
}
/* m: from the model into the world; lamp: the light as the model sees it, for directions of length 127 */
static void points(const Mesh *m, const float (*k)[4], const float (*own)[3], const float (*dir)[3], const int16_t *near, const uint8_t *baked, const uint16_t *sun) {
    float d[3] = { k[0][3] - eye[0], k[1][3] - eye[1], k[2][3] - eye[2] }, lamp[3]; static matrix_t v __attribute__((aligned(8)));     /* columns one after the other */
    for (int j = 0; j < 3; j++) { float c[3] = { k[0][j], k[1][j], k[2][j] }, l = sqrtf(dot(c, c)); v[j][0] = dot(c, ax) * zoom; v[j][1] = dot(c, ay) * zoom; v[j][2] = dot(c, az); v[j][3] = 0; l = l > 0 ? 1 / l : 0; lamp[j] = (-dot(c, s->light) * .86f + c[2] * .14f) * l * (own ? STEPS / 2 - 1 : (STEPS / 2 - 1) / 127.f); }
    v[3][0] = dot(d, ax) * zoom; v[3][1] = dot(d, ay) * zoom; v[3][2] = dot(d, az); v[3][3] = 1; mat_load(&v);
    const float *p = own ? own[0] : m->pos[0]; T *o = t; int lamps = 0; float at[LAMPS][4];       /* the lamps as the model sees them */
    if (near && dark > .15f) for (int i = 0; i < LAMPS && near[i] >= 0; i++) { const Lamp *q = &s->lamp[near[i]]; float e[3] = { q->at[0] - k[0][3], q->at[1] - k[1][3], q->at[2] - k[2][3] }; for (int j = 0; j < 3; j++) { float c[3] = { k[0][j], k[1][j], k[2][j] }, l = dot(c, c); at[lamps][j] = l > 0 ? dot(c, e) / l : 0; if (!j) at[lamps][3] = l; } float reach = q->reach * .8f; reach = reach < 500 ? 500 : reach > 1400 ? 1400 : reach; at[lamps][3] /= reach * reach; lamps++; }
    for (uint32_t i = 0; i < m->n; i++, p += 3, o++) {
        float x = p[0], y = p[1], z = p[2], w = 1; mat_trans_nodiv(x, y, z, w); (void)w; __builtin_prefetch(p + 16);
        if (z >= NEAR) { float q = 1 / z; o->x = 320 + x * q; o->y = 240 - y * q; o->w = q; } else { o->x = x; o->y = y; } o->z = z;
        float b = own ? dir[i][0] * lamp[0] + dir[i][1] * lamp[1] + dir[i][2] * lamp[2] : m->nrm[i][0] * lamp[0] + m->nrm[i][1] * lamp[1] + m->nrm[i][2] * lamp[2]; if (sun && b > 0) b *= reach_[sun[i] >> hour_ & 3]; int c = (int)(b + STEPS / 2); o->c = c < 0 ? 0 : c >= STEPS ? STEPS - 1 : c;
        if (lamps) { float g = 0; for (int i = 0; i < lamps; i++) { float a = at[i][0] - p[0], e = at[i][1] - p[1], f = at[i][2] - p[2], d = 1 - (a * a + e * e + f * f) * at[i][3]; if (d > 0) g += d * d; } int q = (int)(g * dark * 7); o->c += STEPS * (q >= BURN ? BURN - 1 : q); }
    }
    if (baked) {                                        /* the light that was there before the game began: eight points with each number, and most are as usual */
        const uint32_t *b = (const uint32_t *)baked; T *e = t + m->n; for (o = t; o < e; o += 8) {
            uint32_t v = *b++; if (v == 0x77777777) continue; T *x = o, *y = o + 8 < e ? o + 8 : e;
            if (!lamps) for (; x < y; x++, v >>= 4) x->c += ((int)(v & 15) - DIM) * STEPS;
            else for (; x < y; x++, v >>= 4) { int up = (int)(v & 15) - DIM, q = x->c / STEPS, n = q && up > 0 ? q > up ? q : up : up + q; x->c += STEPS * (n - q); }
        }
    }
}
static int visible(const float *c, float r, float *far) {
    float d[3] = { c[0] - eye[0], c[1] - eye[1], c[2] - eye[2] }, z = dot(d, az); *far = z; if (z < NEAR - r || z - r > FAR) return 0;
    float x = fabsf(dot(d, ax)), y = fabsf(dot(d, ay)); return x * zoom - 322 * z < r * slope[0] && y * zoom - 242 * z < r * slope[1];     /* the edges of the picture are planes through the eye */
}
#include "hide.h"
#include "fine.h"
#ifdef TOWN
#include "town_draw.h"
#endif
static uint8_t behind[PEOPLE];
static void sky(void) {
#ifdef TOWN
    static const float el[5] = { -.3f, .0f, .12f, .5f, 1.5f };     /* the land does not reach as far as the horizon */
#else
    static const float el[5] = { -1.5f, .0f, .12f, .5f, 1.5f };
#endif
    header(&h_sky);
    for (int j = 0; j < 4; j++) for (int i = 0; i < 24; i++) { float o[4][3]; int ok = 1; for (int k = 0; k < 4; k++) { float a = (i + (k & 1)) * PI / 12, e = el[j + (k > 1)], d[3] = { 9500 * cosf(a) * cosf(e), 9500 * sinf(a) * cosf(e), 9500 * sinf(e) }; o[k][0] = dot(d, ax) * zoom; o[k][1] = dot(d, ay) * zoom; o[k][2] = dot(d, az); ok &= o[k][2] > 200; } if (ok) for (int k = 0; k < 4; k++) { float w = 1 / o[k][2]; const float *q = sky_c[j + (k > 1)]; put(320 + o[k][0] * w, 240 - o[k][1] * w, w * .01f, 0, 0, 0xff000000 | rgb(q[0], q[1], q[2]), k == 3); } }
}
static void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t c) { put(x0, y1, 10, u0, v1, c, 0); put(x0, y0, 10, u0, v0, c, 0); put(x1, y1, 10, u1, v1, c, 0); put(x1, y0, 10, u1, v0, c, 1); }
void stage_box(float x0, float y0, float x1, float y1, uint32_t c) { header(&h_flat); quad(x0, y0, x1, y1, 0, 0, 0, 0, c); }
static float slim = 1; void stage_slim(float k) { slim = k; }
int stage_wide(const char *q, int n) { int w = 0; while (n-- && *q) w += ((const uint16_t *)letters)[4 * (uint8_t)*q++ + 2]; return w; }
void stage_letters(float x, float y, float size, uint32_t c, const char *q, int n) {
    header(&h_text); float k = size / 26, e = k < 1 ? k : 1; uint32_t dark_ = (c >> 24) * 3 / 4 << 24;
    while (n-- && *q) { const uint16_t *l = (const uint16_t *)letters + 4 * (uint8_t)*q++; float u = l[0], v = l[1], w = l[2] + 3, a = w * k * slim; if (l[2]) { quad(x + e, y + e, x + e + a, y + e + size, u / 512, v / 256, (u + w) / 512, (v + 26) / 256, dark_); quad(x, y, x + a, y + size, u / 512, v / 256, (u + w) / 512, (v + 26) / 256, c); } x += l[2] * k * slim; }
}
void stage_text(float x, float y, uint32_t c, const char *q, int n) { stage_letters(x, y, 26, c, q, n); }
void stage_picture(float x0, float y0, float x1, float y1, uint32_t c, int material) {
    pvr_poly_hdr_t h = hdr[0][material]; uint32_t *w = (uint32_t *)&h; w[1] = (w[1] & 0x03ffffff) | 7u << 29 | 1 << 26; w[2] = (w[2] & ~(3u << 22)) | 2 << 22; header(&h); quad(x0, y0, x1, y1, 0, 0, 1, 1, c);
}
int stage_where(const float *p, float *o) { float d[3] = { p[0] - eye[0], p[1] - eye[1], p[2] - eye[2] }, z = dot(d, az); if (z < NEAR) return 0; o[2] = zoom / z; o[0] = 320 + dot(d, ax) * o[2]; o[1] = 240 - dot(d, ay) * o[2]; return 1; }
void stage_big(float x, float y, float size, uint32_t c, char q) { const uint16_t *l = (const uint16_t *)letters + 4 * (uint8_t)q; float w = l[2] * size / 26; header(&h_text); quad(x - w / 2, y - size / 2, x + w / 2, y + size / 2, l[0] / 512.f, l[1] / 256.f, (l[0] + l[2]) / 512.f, (l[1] + 26) / 256.f, c); }
void stage_disc(float x, float y, float r, uint32_t c) { header(&h_flat); for (int i = 0; i < 20; i++) { put(x, y, 10, 0, 0, c, 0); for (int k = 0; k < 2; k++) put(x + r * cosf((i + k) * PI / 10), y + r * sinf((i + k) * PI / 10), 10, 0, 0, c, k); } }
static void spot(const float *at, float r) {                /* a soft shadow below somebody */
    for (int i = 0; i < 10; i++) { float q[3][3]; int ok = 1; for (int k = 0; k < 3; k++) { float a = (i + (k == 2)) * PI / 5, d[3] = { at[0] + (k ? r * cosf(a) : 0) - eye[0], at[1] + (k ? r * sinf(a) : 0) - eye[1], at[2] + 2 - eye[2] }; q[k][0] = dot(d, ax) * zoom; q[k][1] = dot(d, ay) * zoom; q[k][2] = dot(d, az); ok &= q[k][2] > NEAR; } if (ok) for (int k = 0; k < 3; k++) { float w = 1 / q[k][2]; put(320 + q[k][0] * w, 240 - q[k][1] * w, w * 1.004f, 0, 0, k ? 0 : 0x70000000, k == 2); } }
}
static void closest(int16_t *o, const float *at, float r) {     /* the lamps that reach something */
    float d[LAMPS]; int n = 0; for (int i = 0; i < LAMPS; i++) o[i] = -1;
    for (uint32_t i = 0; i < s->nlamps; i++) { const float *l = s->lamp[i].at; float a = l[0] - at[0], b = l[1] - at[1], c = l[2] - at[2], e = sqrtf(a * a + b * b + c * c) - r; if (e > 1400 || e > s->lamp[i].reach) continue; int k = n < LAMPS ? n++ : LAMPS; while (k > 0 && d[k - 1] > e) { if (k < LAMPS) { d[k] = d[k - 1]; o[k] = o[k - 1]; } k--; } if (k < LAMPS) { d[k] = e; o[k] = i; } }
}
static int seen(const float *p, float *o) { float d[3] = { p[0] - eye[0], p[1] - eye[1], p[2] - eye[2] }, z = dot(d, az); if (z < NEAR) return 0; o[2] = 1 / z; o[0] = 320 + dot(d, ax) * zoom * o[2]; o[1] = 240 - dot(d, ay) * zoom * o[2]; return 1; }
static const Shade *shade_; static int nshade_; void stage_shades(const Shade *q, int n) { shade_ = q; nshade_ = n; }
static void shades(void) {                              /* soft shadows below cars: dark in the middle, nothing at the edge */
    if (nshade_) header(&h_shade); for (int i = 0; i < nshade_; i++) {
        const Shade *q = &shade_[i]; float z, c = cosf(q->turn), e = sinf(q->turn), o[8][3]; if (!visible(q->at, q->half[0] * 1.3f, &z) || z > 6000) continue; int ok = 1;
        for (int k = 0; k < 8; k++) { float f = k < 4 ? .86f : 1.22f, x = (k & 1 ? f : -f) * q->half[0], y = (k & 2 ? f : -f) * q->half[1], p[3] = { q->at[0] + c * x - e * y, q->at[1] + e * x + c * y, q->at[2] }; ok &= seen(p, o[k]); } if (!ok) continue;
        static const uint8_t band_[10] = { 0, 4, 1, 5, 3, 7, 2, 6, 0, 4 }; for (int k = 0; k < 10; k++) { const float *p = o[band_[k]]; put(p[0], p[1], p[2] * 1.003f, 0, 0, band_[k] < 4 ? 0xb0000000 : 0, k == 9); } static const uint8_t mid[4] = { 0, 1, 2, 3 }; for (int k = 0; k < 4; k++) { const float *p = o[mid[k]]; put(p[0], p[1], p[2] * 1.003f, 0, 0, 0xb0000000, k == 3); }
    }
}
static void stars(void) {
    if (dark < .4f) return; uint32_t r = 7; header(&h_sky); int c = (int)((dark - .4f) * 330); if (c > 190) c = 190;
    for (int i = 0; i < 90; i++) { r = r * 1664525 + 1013904223; float a = (r >> 8) * 3.7e-7f, h = .12f + (r >> 20) * .00032f, p[3] = { eye[0] + 9300 * cosf(a) * cosf(h), eye[1] + 9300 * sinf(a) * cosf(h), eye[2] + 9300 * sinf(h) }, o[3]; if (!seen(p, o) || o[0] < 0 || o[0] > 639 || o[1] < 0 || o[1] > 479) continue; int b = c - (r & 63); if (b < 30) continue; uint32_t q = 0xff000000 | b << 16 | b << 8 | (b + 30); float w = r & 256 ? 1.6f : 1; put(o[0], o[1] + w, o[2] * .0102f, 0, 0, q, 0); put(o[0], o[1], o[2] * .0102f, 0, 0, q, 0); put(o[0] + w, o[1] + w, o[2] * .0102f, 0, 0, q, 0); put(o[0] + w, o[1], o[2] * .0102f, 0, 0, q, 1); }
}
static void lamps(void) {                               /* the light on the ground and around the lamp itself */
    if (dark < .15f || !s->nlamps) return; header(&h_glow); int n = 0; float z;
    for (uint32_t i = 0; i < s->nlamps && n < 24; i++) {
        const Lamp *l = &s->lamp[i]; float r = l->reach * .6f, o[11][3]; r = r > 520 ? 520 : r < 200 ? 200 : r; if (!visible(l->at, r, &z) || z > 7000) continue; n++; float k = dark * (z > 5000 ? (7000 - z) / 2000 : 1); uint32_t mid = (uint32_t)(k * 105) << 24 | rgb(warm[0], warm[1], warm[2]), none = mid & 0xffffff;
        float d = l->at[2] - under[i]; if (d > 60 && d < 1500) { float c[3] = { l->at[0], l->at[1], under[i] + 3 }; int ok = seen(c, o[10]); for (int j = 0; j < 10 && ok; j++) { float p[3] = { c[0] + r * cosf(j * PI / 5), c[1] + r * sinf(j * PI / 5), c[2] }; ok = seen(p, o[j]); } if (ok) for (int j = 0; j < 10; j++) { const float *a = o[10], *b = o[j], *e = o[(j + 1) % 10]; put(a[0], a[1], a[2] * 1.003f, 0, 0, mid, 0); put(b[0], b[1], b[2] * 1.003f, 0, 0, none, 0); put(e[0], e[1], e[2] * 1.003f, 0, 0, none, 1); } }
        if (seen(l->at, o[10])) { float w = (30 + z * .012f) * zoom * o[10][2]; uint32_t c = (uint32_t)(k * 210) << 24 | (mid & 0xffffff); for (int j = 0; j < 8; j++) { put(o[10][0], o[10][1], o[10][2] * 1.02f, 0, 0, c, 0); for (int e = 0; e < 2; e++) put(o[10][0] + w * cosf((j + e) * PI / 4), o[10][1] + w * sinf((j + e) * PI / 4), o[10][2] * 1.02f, 0, 0, none, e); } }
    }
}
/* The picture times itself plus itself: what lies in the light gets up to four times as bright, and it costs next to nothing */
static const Beam *beam; static int nbeam; void stage_beams(const Beam *b, int n) { beam = b; nbeam = n; }
static void beams(void) {
    if (nbeam) header(&h_beam);
    for (int i = 0; i < nbeam; i++) {
        const Beam *b = &beam[i]; float k = b->strong * (.25f + .5f * dark), c[3], p[3], o[3], z; for (int j = 0; j < 3; j++) { c[j] = k * (b->colour >> (16 - 8 * j) & 255) / 255; p[j] = b->at[j] + b->to[j] * 600 - eye[j]; } if (k < .02f) continue;
        uint32_t in = 0xff000000 | rgb(c[0], c[1], c[2]), half = 0xff000000 | rgb(c[0] * .6f, c[1] * .6f, c[2] * .6f);
        if (!b->wide) { { put(0, 480, 20, 0, 0, in, 0); put(0, 0, 20, 0, 0, in, 0); put(640, 480, 20, 0, 0, in, 0); put(640, 0, 20, 0, 0, in, 1); } continue; }
        z = dot(p, az); if (z < 60) continue; o[0] = 320 + dot(p, ax) / z * zoom; o[1] = 240 - dot(p, ay) / z * zoom; float w = 600 * tanf((b->wide > 80 ? 80 : b->wide) * PI / 180) / z * zoom;
        for (int e = 0; e < 2; e++) for (int j = 0; j < 16; j++) {
            if (e && !j) in = 0xff000000 | rgb(c[0] * .5f, c[1] * .5f, c[2] * .5f), half = 0xff000000 | rgb(c[0] * .3f, c[1] * .3f, c[2] * .3f); float x[2][2] = { { cosf(j * PI / 8), sinf(j * PI / 8) }, { cosf((j + 1) * PI / 8), sinf((j + 1) * PI / 8) } }, r = w * .55f; put(o[0], o[1], 20, 0, 0, in, 0);
            for (int q = 0; q < 2; q++) put(o[0] + r * x[q][0], o[1] + r * x[q][1], 20, 0, 0, half, 0); for (int q = 0; q < 2; q++) put(o[0] + w * x[q][0], o[1] + w * x[q][1], 20, 0, 0, 0xff000000, q); }
    }
}
void stage_boxes(const Box *b, int n) { box = b; nbox = n; }
static const Glow *glow_; static int nglow; void stage_glows(const Glow *g, int n) { glow_ = g; nglow = n; }
static void glows(void) {
    if (!nglow || dark < .1f) return; header(&h_glow); float o[9][3];
    for (int i = 0; i < nglow; i++) {
        const Glow *g = &glow_[i]; uint32_t none = g->colour & 0xffffff, c = (uint32_t)(dark * 230) << 24 | none; if (!seen(g->at, o[8]) || o[8][0] < -60 || o[8][0] > 700) goto pool; float w = g->wide * zoom * o[8][2], z = o[8][2] * 1.03f; if (w < 1.3f) w = 1.3f;
        if (w < 3) { put(o[8][0] - w, o[8][1] + w, z, 0, 0, c, 0); put(o[8][0] - w, o[8][1] - w, z, 0, 0, c, 0); put(o[8][0] + w, o[8][1] + w, z, 0, 0, c, 0); put(o[8][0] + w, o[8][1] - w, z, 0, 0, c, 1); }
        else { if (w > 90) w = 90; for (int j = 0; j < 6; j++) { put(o[8][0], o[8][1], z, 0, 0, c, 0); for (int e = 0; e < 2; e++) put(o[8][0] + w * cosf((j + e) * PI / 3), o[8][1] + w * sinf((j + e) * PI / 3), z, 0, 0, none, e); } }
        pool: if (g->pool <= 0) continue; float m[3] = { g->at[0], g->at[1], g->ground + 4 }; int ok = seen(m, o[8]); for (int j = 0; j < 8 && ok; j++) { float p[3] = { m[0] + g->pool * cosf(j * PI / 4), m[1] + g->pool * sinf(j * PI / 4), m[2] }; ok = seen(p, o[j]); } if (!ok) continue; c = (uint32_t)(dark * 90) << 24 | none;
        for (int j = 0; j < 8; j++) { const float *a = o[8], *b = o[j], *e = o[(j + 1) & 7]; put(a[0], a[1], a[2] * 1.003f, 0, 0, c, 0); put(b[0], b[1], b[2] * 1.003f, 0, 0, none, 0); put(e[0], e[1], e[2] * 1.003f, 0, 0, none, 1); }
    }
}
static void boxes(void) {
    static const uint8_t side[6][4] = { { 0, 1, 2, 3 }, { 5, 4, 7, 6 }, { 4, 0, 6, 2 }, { 1, 5, 3, 7 }, { 2, 3, 6, 7 }, { 4, 5, 0, 1 } }; static const float to[6][3] = { { 0, -1, 0 }, { 0, 1, 0 }, { -1, 0, 0 }, { 1, 0, 0 }, { 0, 0, 1 }, { 0, 0, -1 } }; if (nbox) header(&h_box);
    for (int i = 0; i < nbox; i++) {
        const Box *b = &box[i]; float c = cosf(b->turn), e = sinf(b->turn), o[8][3]; int ok = 1, burn = 0; if (dark > .15f) { int16_t l[LAMPS]; closest(l, b->at, 0); if (l[0] >= 0) burn = 1; }
        for (int k = 0; k < 8; k++) { float x = k & 1 ? b->high[0] : b->low[0], y = k & 4 ? b->high[1] : b->low[1], p[3] = { b->at[0] + c * x - e * y, b->at[1] + e * x + c * y, b->at[2] + (k & 2 ? b->high[2] : b->low[2]) }; ok &= seen(p, o[k]); } if (!ok) continue;
        for (int k = 0; k < 6; k++) { float n[3] = { c * to[k][0] - e * to[k][1], e * to[k][0] + c * to[k][1], to[k][2] }, d = -dot(n, s->light) * .86f + n[2] * .14f, l = d > 0 ? d : 0, low = 1 + .28f * d, q[3]; for (int j = 0; j < 3; j++) q[j] = (b->colour >> (16 - 8 * j) & 255) / 255.f * (all_[j] * low + sun_[j] * l * s->light_colour[j] + burn * .35f * dark * warm[j]); uint32_t h = 0xff000000 | rgb(q[0], q[1], q[2]); for (int j = 0; j < 4; j++) { const float *v = o[side[k][j]]; put(v[0], v[1], v[2], 0, 0, h, j == 3); } }
    }
}
static const Spark *spark_; static int nspark_, nmark_; static const Mark *mark_; void stage_sparks(const Spark *q, int n, const Mark *m, int many) { spark_ = q; nspark_ = n; mark_ = m; nmark_ = many; }
static void sparks_(void) {
    int last = -1; for (int i = 0; i < nmark_; i++) {
        const Mark *m = &mark_[i]; float z, o[4][4][3]; int ok[4][4]; if (m->material < 0 || m->dark || !visible(m->mid, m->reach, &z) || z > 4000 || z * .004f > m->reach) continue; if (m->material != last) header(&hdr[0][last = m->material]);
        float d = -dot(m->n, s->light), l = d > 0 ? d : 0, low = 1 + .28f * d; const uint32_t c = (m->colour & 0xff000000) | rgb(all_[0] * low + sun_[0] * l * s->light_colour[0], all_[1] * low + sun_[1] * l * s->light_colour[1], all_[2] * low + sun_[2] * l * s->light_colour[2]);
        int n = z < m->reach * 2 + 60 ? 3 : 1; for (int y = 0; y <= n; y++) for (int x = 0; x <= n; x++) { float p[3], u = (float)x / n, v = (float)y / n; for (int k = 0; k < 3; k++) p[k] = (m->at[0][k] * (1 - u) + m->at[1][k] * u) * (1 - v) + (m->at[2][k] * (1 - u) + m->at[3][k] * u) * v; ok[y][x] = seen(p, o[y][x]); }
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) if (ok[y][x] && ok[y + 1][x] && ok[y][x + 1] && ok[y + 1][x + 1]) for (int k = 0; k < 4; k++) { const float *v = o[y + !(k & 1)][x + (k >> 1)]; put(v[0], v[1], v[2] * 1.002f, (float)(x + (k >> 1)) / n, (float)(y + !(k & 1)) / n, c, k == 3); }
    }
    for (int i = 0; i < nspark_; i++) {
        const Spark *q = &spark_[i]; float d[3] = { q->at[0] - eye[0], q->at[1] - eye[1], q->at[2] - eye[2] }, z = dot(d, az); if (z < 12) continue; float w = 1 / z, k = zoom * w, x = 320 + dot(d, ax) * k, y = 240 - dot(d, ay) * k, a = q->wide * k, b = q->high * k, far = fabsf(a) + fabsf(b); if (far < .7f || x + far < 0 || x - far > 640 || y + far < 0 || y - far > 480) continue;
        float up[2], c_, e; if (q->lies) { up[0] = dot(q->along, ax); up[1] = -dot(q->along, ay); e = up[0] * up[0] + up[1] * up[1]; if (e > 1e-6f) { e = 1 / sqrtf(e); up[0] *= e; up[1] *= e; } else { up[0] = 0; up[1] = -1; } } else { e = sinf(q->turn); c_ = cosf(q->turn); up[0] = e; up[1] = -c_; }
        if (q->material != last) header(&hdr[0][last = q->material]); uint32_t c = q->colour; if (z < 80) c = (c & 0xffffff) | (uint32_t)((c >> 24) * (z - 12) / 68) << 24;
        for (int j = 0; j < 4; j++) { float g = j & 2 ? a : -a, h = j & 1 ? b : -b; put(x - up[1] * g + up[0] * h, y + up[0] * g + up[1] * h, w * 1.001f, q->uv[j & 2 ? 2 : 0], q->uv[j & 1 ? 1 : 3], c, j == 3); }
    }
}
/* Grass and the like: near the eye two pictures that cross each other, further away one that faces it, and fewer and fewer of them. The last ones grow out of the ground instead of appearing */
static void meadows(float ease) {
    for (uint32_t i = 0; i < s->nmeadows; i++) {
        const Meadow *m = &s->meadow[i]; if (m->spare > 0) continue; float seen = m->seen * (.3f + .7f * ease), full = seen * .22f; int begun = 0; float way[32][3]; uint32_t c[4];
        float d = -s->light[2], l = d > 0 ? d : 0, low = 1 + .28f * d; for (int k = 0; k < 4; k++) { float g = .82f + .08f * k; c[k] = 0xff000000 | rgb(g * (all_[0] * low + sun_[0] * l * s->light_colour[0]), g * (all_[1] * low + sun_[1] * l * s->light_colour[1]), g * (all_[2] * low + sun_[2] * l * s->light_colour[2])); }
        for (int k = 0; k < 32; k++) { float a = k * (6.2831853f / 32), x = cosf(a) * m->wide * (1 / 255.f), y = sinf(a) * m->wide * (1 / 255.f); way[k][0] = ax[0] * x + ax[1] * y; way[k][1] = ay[0] * x + ay[1] * y; way[k][2] = az[0] * x + az[1] * y; }
        const float up[3] = { ax[2] * m->high * (1 / 255.f), ay[2] * m->high * (1 / 255.f), az[2] * m->high * (1 / 255.f) }; const float sink = m->high > 0 ? m->sink / m->high : 0;
        for (uint32_t j = 0; j < m->nsquares; j++) {
            const Square *q = &m->square[j]; float mid[3] = { m->x0 + (q->x + .5f) * m->cell, m->y0 + (q->y + .5f) * m->cell, q->low + q->range / 2 }, z, e = m->cell * .71f, h = q->range / 2 + m->high, near = 0;
            for (int k = 0; k < 2; k++) { float o = fabsf(mid[k] - eye[k]) - m->cell / 2; if (o > 0) near += o * o; } if (near > seen * seen || !visible(mid, sqrtf(e * e + h * h), &z)) continue; near = sqrtf(near);
            float k0 = near <= full ? 1 : 1 - (near - full) / (seen - full); int n = q->n * k0 * k0 + .99f; if (n > (int)q->n) n = q->n;     /* the rest of them is too far away for sure */
            const Tuft *t = &m->tuft[q->first]; const float bx = m->x0 + q->x * m->cell - eye[0], by_ = m->y0 + q->y * m->cell - eye[1], bz = q->low - eye[2], g = m->cell / 256, gz = q->range / 65535, one = 1.f / q->n;
            for (int k = 0; k < n; k++, t++) {
                if (stage_vertices > MOST) return; __builtin_prefetch(t + 8); float x = bx + (t->x + .5f) * g, y = by_ + (t->y + .5f) * g, v = bz + t->z * gz, f = az[0] * x + az[1] * y + az[2] * v; if (f < 24 || f > seen) continue;
                float r = ax[0] * x + ax[1] * y + ax[2] * v, w = ay[0] * x + ay[1] * y + ay[2] * v, a = f > full ? 1 - (f - full) / (seen - full) : 1; a = (a * a - k * one) * 6; if (a <= 0) continue; if (a > 1 || k * one < .02f) a = 1;     /* how far it has grown */
                if (fabsf(r) > f * 640 / zoom + m->wide) continue; if (!begun) { header(&hdr[0][m->material]); begun = 1; }
                float hi = t->high * a, ux = up[0] * hi, uy = up[1] * hi, uz = up[2] * hi, lo[3] = { r + ux * sink, w + uy * sink, f + uz * sink }; const uint32_t col = c[t->shade & 3];
                int cards = f < full * 1.2f ? 2 : 1; for (int p = 0; p < cards; p++) {
                    float sx, sy, sz; if (cards == 1) { sx = m->wide * t->wide * (1 / 255.f); sy = sz = 0; } else { const float *o = way[(t->turn + p * 8) & 31]; sx = o[0] * t->wide; sy = o[1] * t->wide; sz = o[2] * t->wide; }
                    if (lo[2] - fabsf(sz) < 16 || lo[2] + uz - fabsf(sz) < 16) continue;
                    for (int b = 0; b < 4; b++) { float e_ = b & 2 ? 1 : -1, px = lo[0] + sx * e_, py = lo[1] + sy * e_, pz = lo[2] + sz * e_; if (b & 1) { px += ux; py += uy; pz += uz; } float i_ = 1 / pz, zz = zoom * i_; put(320 + px * zz, 240 - py * zz, i_, b & 2 ? 1 : 0, b & 1 ? 0 : 1, col, b == 3); }
                }
            }
        }
    }
}
static float day_share(int turn);
static void refresh(int many) {                         /* the brightness of the materials, a few with every picture */
    for (; many > 0 && fresh; many--) {
        uint32_t i = --fresh; const Material *m = &s->material[i]; float col[3] = { (m->colour >> 16 & 255) / 255.f, (m->colour >> 8 & 255) / 255.f, (m->colour & 255) / 255.f }; uint32_t a = m->flags & (ALPHA | ADD) && m->texture < 0 ? 0x90000000 : 0xff000000; if (m->texture >= 0 && s->texture[m->texture].day) { a = (uint32_t)(day_share(s->texture[m->texture].day - 1) * 255) << 24; idle[i] = !(a >> 24); }
        for (int k = 0; k < STEPS; k++) { float d = (k - STEPS / 2) / (STEPS / 2.f), l = d > 0 ? d : 0, low = 1 + .28f * d; for (int b = -dim; b < BURN; b++) { float g = b > 0 ? b * (.62f / (BURN - 1)) : 0, e = b < 0 ? 1 + b * .1f : 1; lit[(i * (dim + BURN) + dim + b) * STEPS + k] = a | (m->flags & UNLIT ? rgb(col[0], col[1], col[2]) : rgb(col[0] * (e * (all_[0] * low + sun_[0] * l * s->light_colour[0]) + g * warm[0]), col[1] * (e * (all_[1] * low + sun_[1] * l * s->light_colour[1]) + g * warm[1]), col[2] * (e * (all_[2] * low + sun_[2] * l * s->light_colour[2]) + g * warm[2]))); } }
    }
}
void stage_draw(Person *p, int n, void (*over)(void)) {
    static const float still[3][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } }; float z; static float ease = 1; static uint64_t work; nsight = 0; ease *= work > 19000 ? .95f : work < 16500 ? 1.01f : 1; ease = ease > 1 ? 1 : ease < .1f ? .1f : ease;     /* heavy views: simple models sooner, so that 30 pictures stay */ stage_vertices = 0; memset(stage_cost, 0, sizeof stage_cost);
    for (uint32_t i = 0; i < s->nplaced; i++) { const Placed *q = &s->placed[i]; if (q->model || q->seen < 0) continue; if (visible(q->middle, q->reach, &z) && z - q->reach < q->seen * (.25f + .75f * ease)) { away[i] = z - q->reach; less[i] = away[i] > q->far * ease * 3 ? 2 : away[i] > q->far * ease; sight[nsight++] = i; } }
    qsort(sight, nsight, 2, nearer); veil_();
#ifdef TOWN
    town_sight(ease);
#endif
    if (veiled) { int k = 0; for (int i = 0; i < nsight; i++) { const Placed *q = &s->placed[sight[i]]; if (!hidden((const float (*)[3])bounds[q->mesh[0]], q->m)) sight[k++] = sight[i]; } nsight = k; } stage_seen = nsight;
    { int left = 4500 + 7500 * ease; for (int i = 0; i < nsight; i++) { const Placed *q = &s->placed[sight[i]]; if (less[sight[i]]) continue; int n = q->close ? q->close->mesh.n : s->mesh[q->mesh[0]].n, m = s->mesh[q->mesh[1]].n; if (n > 600 && m > 60 && m < n) { if (n > left) less[sight[i]] = 1; else left -= n; } } }      /* the finest models share what there is, the nearest first; what has none for afar keeps its own */
    refresh(s->nmaterials / 12 + 1); pvr_wait_ready(); work = timer_us_gettime64(); fine_step(p, n); pvr_scene_begin(); sq = SQ; roomy = 0;
    if (n > PEOPLE) n = PEOPLE; for (int j = 0; j < nsight + n; j++) kept[j] = NULL;
    for (int list = 0; list < 3; list++) {
        static const int kind[3] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY }; pvr_list_begin(kind[list]); if (!list) { sky(); stars(); }
        for (int j = 0; j < nsight; j++) {
            const Placed *q = &s->placed[sight[j]]; if (!(q->lists & 1 << list) || (stage_vertices > MOST && !kept[j])) continue;
            int f = less[sight[j]], had = stage_vertices; const Close *o = f ? NULL : q->close; const Mesh *m = o ? &o->mesh : &s->mesh[q->mesh[f]]; if (kept[j]) t = kept[j]; else { t = room + (roomy + m->n <= ROOM ? roomy : ROOM); points(m, q->m, NULL, NULL, by[sight[j]], o ? o->baked : q->baked[f], o ? o->sun : q->sun[f]); if (roomy + m->n <= ROOM) { kept[j] = t; roomy += m->n; } }
            mirror_now = away[sight[j]] < 700 && stage_vertices < 32000; bands(m, o ? o->use : q->use[f], list, away[sight[j]] < NEAR, q->mirrored, q->m); stage_cost[!!f] += stage_vertices - had;
        }
        int near = 0; for (int j = 0; j < n; j++) {
            const Person *q = &p[j]; if (q->figure < 0 || q->figure >= (int)s->nfigures) continue;
            float c[3] = { q->at[0], q->at[1], q->at[2] + 90 }; if (!visible(c, 130, &z) || z > 4500 || (!j && n > 1 && !q->nmix && z < 115)) continue;      /* oneself, close to the camera: one looks past */ if (!list) { static const float body[2][3] = { { -60, -60, -10 }, { 60, 60, 200 } }; float m[3][4] = { { 1, 0, 0, q->at[0] }, { 0, 1, 0, q->at[1] }, { 0, 0, 1, q->at[2] } }; behind[j] = z > 250 && hidden(body, (const float (*)[4])m); } if (behind[j]) continue;
            const Figure *f = &s->figure[q->figure]; int d = z > 420 + 180 * ease ? 2 : z > 150 + 90 * ease || (ease < .8f && n > 1 && !j) || near++ > (ease > .4f), use = 0, had = stage_vertices; const Skin *k = &f->skin[d]; for (uint32_t i = 0; i < k->mesh.nparts; i++) { int g = s->material[k->use[i]].flags; use |= (g & (ALPHA | ADD) ? 2 : g & MASKED ? 1 : 0) == list; }
            if (use) {
                T **g = &kept[nsight + j]; if (*g) t = *g; else { t = room + (roomy + k->mesh.n <= ROOM ? roomy : ROOM); if (q->nmix) figure_mix(f, d, q->mix, q->nmix, q->place, q->along, pos, nrm); else figure_pose(f, d, q->time, q->way, q->walk, q->posed ? &q->pose : NULL, q->at, q->turn, pos, nrm); int16_t l[LAMPS]; closest(l, q->at, 100); points(&k->mesh, still, (const float (*)[3])pos, (const float (*)[3])nrm, l, NULL, NULL); if (roomy + k->mesh.n <= ROOM) { *g = t; roomy += k->mesh.n; } }
                bands(&k->mesh, k->use, list, z < 150, 0, NULL); stage_cost[2] += stage_vertices - had;
            }
            if (list == 2 && !q->nmix) { header(&h_shade); spot(q->at, 38); }
        }
        
#ifdef TOWN
        if (!list) { int had = stage_vertices; town_draw(ease); stage_cost[3] += stage_vertices - had; }
#endif
        if (!list) boxes(); if (list == 1) meadows(ease); if (list == 2) {
#ifdef TOWN
            town_sea();
#endif
            shades(); lamps(); glows(); sparks_(); beams(); }
        if (list == 2 && over) over();
        pvr_list_finish();
    }
    pvr_scene_finish(); work = timer_us_gettime64() - work; stage_busy = work;
}
static float soft(float a, float b, float x) { x = (x - a) / (b - a); x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }
void stage_relight(void) { fresh = s->nmaterials; refresh(s->nmaterials); }
static void turn_sun(float h) {                         /* photo.py has the same, sun_at() */
    float t = h < 5.6f ? h + 24 : h; if (t > 18.4f) t = 18.4f - (t - 18.4f) * (12.8f / 11.2f);      /* at night the moon goes back to where the sun will rise */
    float flat = sqrtf(noon[0] * noon[0] + noon[1] * noon[1]), high = atan2f(-noon[2], flat) * sinf(PI * (t - 5) / 14), way = atan2f(noon[1], noon[0]) + (t - 12) * .24f; if (high < .07f) high = .07f;
    s->light[0] = cosf(way) * cosf(high); s->light[1] = sinf(way) * cosf(high); s->light[2] = -sinf(high);
    float x = (t - 6.5f) / 1.5f; x = x < 0 ? 0 : x > 8 ? 8 : x; hour_ = x > 7 ? 7 : (int)x; x -= hour_; reach_[0] = 0; reach_[1] = 1 - x; reach_[2] = x; reach_[3] = 1; fine_day();
}
void stage_hour(float h) {                              /* sun, sky and fog as they are at this time */
    static const float dusk[5][3] = { { .30f, .24f, .26f }, { .86f, .56f, .40f }, { .66f, .48f, .52f }, { .30f, .32f, .52f }, { .16f, .20f, .40f } }, night[5][3] = { { .08f, .10f, .16f }, { .15f, .18f, .30f }, { .11f, .14f, .27f }, { .07f, .09f, .20f }, { .04f, .06f, .14f } };
    if (s->moves) turn_sun(h);
    float day = soft(5.2f, 7.6f, h) * (1 - soft(18, 20.6f, h)), red = soft(4.9f, 6.2f, h) * (1 - soft(6.6f, 8.6f, h)) + soft(16.6f, 18.6f, h) * (1 - soft(19.2f, 20.8f, h));
    for (int j = 0; j < 5; j++) for (int k = 0; k < 3; k++) { float c = night[j][k] + (sky_day[j][k] * (FAR > 20000 ? .80f - .03f * k : 1) - night[j][k]) * day; sky_c[j][k] = c + (dusk[j][k] - c) * red * .8f; }
    const float sun[3] = { (.20f + .46f * day) * (1 + .15f * red), (.23f + .41f * day) * (1 - .10f * red), (.34f + .26f * day) * (1 - .32f * red) }, all[3] = { .30f + .20f * day, .34f + .18f * day, .46f + .09f * day };
    memcpy(all_, all, 12); memcpy(sun_, sun, 12); dark = 1 - soft(5.4f, 6.8f, h) * (1 - soft(18.4f, 19.8f, h)); if (!fresh || h == 12) fresh = s->nmaterials;
    surroundings(); for (int k = 0; k < 3; k++) { mirror_tint[k] = sky_c[1][k] / sky_day[1][k]; if (mirror_tint[k] > 1) mirror_tint[k] = 1; } pvr_fog_table_color(1, sky_c[1][0], sky_c[1][1], sky_c[1][2]);
#ifdef TOWN
    pvr_set_bg_color(sky_c[1][0] * .5f, sky_c[1][1] * .52f, sky_c[1][2] * .55f);      /* what shows through hair cracks far away */
#endif
    pvr_fog_table_linear(s->haze[0], s->haze[1]);
}
const uint8_t *(*stage_fetch)(const uint8_t *data, uint32_t bytes);
const char *stage_init(Scene *scene, const uint8_t *font) {
    s = scene; letters = font; FAR = s->haze[2]; memcpy(noon, s->light, 12); pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, (FAR > 20000 ? 1280 : 1536) * 1024, 0, 0, 0, 3, 0 }; pvr_init(&p); pvr_set_zclip(1e-7f);      /* houses stand far behind where the picture usually ends */
    printf("[stage] %u bytes of graphics memory\n", (unsigned)pvr_mem_available()); pvr_poly_cxt_t c;
    uint32_t n = 0; for (uint32_t i = 0; i < s->nmeshes; i++) if (s->mesh[i].n > n) n = s->mesh[i].n; for (uint32_t i = 0; i < s->nplaced; i++) if (s->placed[i].more && n < CLOSE) n = CLOSE; uint32_t f = 0; for (uint32_t i = 0; i < s->nfigures; i++) if (s->figure[i].skin[0].mesh.n > f) f = s->figure[i].skin[0].mesh.n; if (f > n) n = f;
    pvr_ptr_t *tex = calloc(s->ntextures + 1, sizeof *tex); for (int k = 0; k < 2; k++) hdr[k] = memalign(32, (s->nmaterials + 1) * sizeof **hdr); room = memalign(32, (n + 1 + ROOM) * sizeof *t); kept = malloc((s->nplaced + PEOPLE) * sizeof *kept); pos = malloc((f + 1) * 12); nrm = malloc((f + 1) * 12); dim = s->baked ? DIM : 0; lit = malloc((s->nmaterials + 1) * (dim + BURN) * STEPS * sizeof *lit); sight = malloc((s->nplaced + 1) * 2); less = malloc(s->nplaced + 1); idle = calloc(s->nmaterials + 1, 1); away = malloc((s->nplaced + 1) * 4); by = malloc((s->nplaced + 1) * sizeof *by); under = malloc((s->nlamps + 1) * 4);
    if (!tex || !hdr[0] || !hdr[1] || !room || !kept || !pos || !nrm || !lit || !sight || !less || !idle || !away || !by || !under) return "out of memory";
    for (uint32_t i = 0; i < s->ntextures; i++) { const Texture *x = &s->texture[i]; uint32_t b = (x->bytes + 31) & ~31; if (!(tex[i] = pvr_mem_malloc(b))) return "the textures do not fit"; pvr_txr_load(stage_fetch ? stage_fetch(x->data, b) : x->data, tex[i], b); }
    static const uint32_t form[3] = { PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB4444, PVR_TXRFMT_ARGB4444 }; PVR_SET(PVR_PT_ALPHA_REF, 0x80);
    for (uint32_t i = 0; i < s->nmaterials; i++) {
        const Material *m = &s->material[i]; int tr = m->flags & (ALPHA | ADD), list = tr ? PVR_LIST_TR_POLY : m->flags & MASKED ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY; 
        if (m->texture >= 0) { const Texture *x = &s->texture[m->texture]; pvr_poly_cxt_txr(&c, list, form[x->form] | PVR_TXRFMT_TWIDDLED | (x->squeezed ? PVR_TXRFMT_VQ_ENABLE : 0), x->size, x->size, tex[m->texture], PVR_FILTER_BILINEAR); c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.mipmap_bias = PVR_MIPBIAS_0_50; c.txr.env = tr || m->flags & MASKED ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; } else pvr_poly_cxt_col(&c, list);
        c.gen.fog_type = PVR_FOG_TABLE; if (m->flags & SHINY) c.gen.specular = PVR_SPECULAR_ENABLE; if (m->flags & ADD) c.blend.dst = PVR_BLEND_ONE;
        for (int k = 0; k < 2; k++) { c.gen.culling = m->flags & BOTH ? PVR_CULLING_NONE : k ? PVR_CULLING_CCW : PVR_CULLING_CW; pvr_poly_compile(&hdr[k][i], &c); }
    }
    pvr_poly_cxt_col(&c, PVR_LIST_OP_POLY); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; pvr_poly_compile(&h_sky, &c);
    pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.write = PVR_DEPTHWRITE_DISABLE; pvr_poly_compile(&h_shade, &c); c.depth.comparison = PVR_DEPTHCMP_ALWAYS; pvr_poly_compile(&h_flat, &c);
    pvr_ptr_t x = pvr_mem_malloc(512 * 256 * 2); if (!x) return "the letters do not fit"; pvr_txr_load(font + 2048, x, 512 * 256 * 2); pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED, 512, 256, x, PVR_FILTER_BILINEAR); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; pvr_poly_compile(&h_text, &c);
    pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.write = PVR_DEPTHWRITE_DISABLE; c.blend.dst = PVR_BLEND_ONE; pvr_poly_compile(&h_glow, &c); c.blend.src = PVR_BLEND_DESTCOLOR; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; pvr_poly_compile(&h_beam, &c);
    pvr_poly_cxt_col(&c, PVR_LIST_OP_POLY); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_TABLE; pvr_poly_compile(&h_box, &c);
    warm[0] = warm[1] = warm[2] = 0; for (uint32_t i = 0; i < s->nlamps; i++) { const Lamp *l = &s->lamp[i]; for (int k = 0; k < 3; k++) warm[k] += (l->colour >> (16 - 8 * k) & 255) / 255.f / s->nlamps;
        float g = -1e9f; for (int a = -2; a < 3; a++) for (int b = -2; b < 3; b++) { int h = scene_ground(s, l->at[0] + a * 60, l->at[1] + b * 60); if (h > LOW && h < l->at[2] && h > g) g = h; } under[i] = g; }
    warm[1] *= .84f; warm[2] *= .58f; if (!s->nlamps) { warm[0] = 1; warm[1] = .8f; warm[2] = .5f; } for (uint32_t i = 0; i < s->nplaced; i++) closest(by[i], s->placed[i].middle, s->placed[i].reach);
    { const char *e = mirror_init(); if (e) return e; } fine_open(tex); free(tex); walls_init(); stage_hour(12); refresh(1 << 30); return NULL;
}
