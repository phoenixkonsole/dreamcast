/* Drawing with the PowerVR2. The city is a list of things for every place on the road; the matrix unit turns whole numbers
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
#define APART static __attribute__((noinline))
#define INL static inline __attribute__((always_inline))
int stat_tris, stat_corners; Model models[NCAR], rims[NRACER]; const Catalog *catalog; float showyaw, showfar = 6.2f;
static const ThingRec *things; static const CellRec *cells; static const uint16_t *lists; static const ShapeRec *shapes; static const BatchRec *batches; static const uint16_t *indices; static const VertRec *verts; static const LampRec *lights_; static const TexRec *texs;
static pvr_ptr_t texmem, fontmem, glowmem, envmem; static pvr_poly_hdr_t *h_tex, h_flat, h_flat_tr, h_font, h_glow, h_add, h_mark, h_beam, h_env, h_cover, h_skid, h_shine, h_smear, h_ghost, h_bloom; static pvr_ptr_t fxmem[2], smem; static int fx_ok; static uint8_t widths[192];
static matrix_t view __attribute__((aligned(32))); static float F, cam[3], R[3], U[3], D[3], far_ = 330;
static float X0 = 0, X1 = 640, Y0 = 0, Y1 = 480, CX = 320, CY = 240, FS = 1; static uint32_t cut; static int eye_no, split; static const Car *me = &cars[0]; static int garage;
typedef struct { float w, x, y, z, u, v; uint32_t c, s; } TV; static TV *cache; static uint32_t ncache;
typedef struct { pvr_vertex_t *at, *from; int most; } Held; static Held holes, through;

/* ------------------------------------------------------------ output */
static inline void vert(uint32_t flags, float x, float y, float z, float u, float v, uint32_t c) {
    pvr_vertex_t *o = pvr_dr_target(); stat_corners++; o->flags = flags; o->x = x; o->y = y; o->z = z; o->u = u; o->v = v; o->argb = c; o->oargb = 0; pvr_dr_commit(o);
}
static uint32_t softer; static float smear;               /* how much coarser the chip takes the pictures, in quarters, 4: as they are; how fast it looks */
static void head(const pvr_poly_hdr_t *h) { uint32_t w[8] __attribute__((aligned(32))); memcpy(w, h, 32); w[0] |= cut; if (softer) w[2] = (w[2] & ~(15u << 8)) | softer << 8; pvr_prim(w, 32); }
INL pvr_vertex_t *hold(Held *h) { return h->at < h->from + h->most ? h->at++ : h->from + h->most; }
static void head_to(Held *to, const pvr_poly_hdr_t *h) { if (!to) { head(h); return; } uint32_t w[8]; memcpy(w, h, 32); w[0] |= cut; if (softer) w[2] = (w[2] & ~(15u << 8)) | softer << 8; memcpy(hold(to), w, 32); }
INL void put(Held *to, uint32_t flags, const TV *t) {
    pvr_vertex_t *o = to ? hold(to) : pvr_dr_target(); stat_corners++; o->flags = flags; o->x = t->x; o->y = t->y; o->z = t->z; o->u = t->u; o->v = t->v; o->argb = t->c; o->oargb = t->s; if (!to) pvr_dr_commit(o);
}
static void view_cut(Held *to) { uint32_t w[8] __attribute__((aligned(32))) = { PVR_CMD_USERCLIP, 0, 0, 0, (uint32_t)X0 / 32, (uint32_t)Y0 / 32, (uint32_t)X1 / 32 - 1, (uint32_t)Y1 / 32 - 1 }; if (to) memcpy(hold(to), w, 32); else pvr_prim(w, 32); }
static void give(Held *h) { if (h->at > h->from) pvr_prim(h->from, (h->at - h->from) * 32); h->at = h->from; }
static uint32_t mixc(uint32_t a, uint32_t b, float t) { uint32_t r = 0; for (int s = 0; s < 32; s += 8) r |= (uint32_t)((float)((a >> s) & 255) + ((float)((b >> s) & 255) - (float)((a >> s) & 255)) * t) << s; return r; }
uint32_t shade_of(uint32_t c, float k) { return (c & 0xff000000) | mixc(0, c & 0xffffff, clampf(k, 0, 1)); }
static uint32_t faded(uint32_t c, float k) { return (uint32_t)((c >> 24) * clampf(k, 0, 1)) << 24 | (c & 0xffffff); }
INL void project(float x, float y, float z, TV *t) {
    float w = 1; mat_trans_nodiv(x, y, z, w); (void)z; t->w = w; if (w < NEARZ) { t->x = x; t->y = y; t->z = 0; return; }
    float k = frsqrt(w * w); t->x = x * k; t->y = y * k; t->z = k;       /* 1 / w; a division would take ten times as long */
}
APART void clipped(Held *to, const TV *const *t, int n) {
    TV p[4], o[8]; int k = 0, l = 0, r = 0, a_ = 0, b_ = 0;
    for (int i = 0; i < n; i++) { p[i] = *t[i]; TV *a = &p[i]; if (a->z != 0) { a->x *= a->w; a->y *= a->w; } l += a->x < X0 * a->w; r += a->x > X1 * a->w; a_ += a->y < Y0 * a->w; b_ += a->y > Y1 * a->w; }
    if (l == n || r == n || a_ == n || b_ == n) return;
    for (int i = 0; i < n; i++) {
        const TV *a = &p[i], *b = &p[i + 1 < n ? i + 1 : 0]; if (a->w >= NEARZ) o[k++] = *a;
        if ((a->w >= NEARZ) != (b->w >= NEARZ)) { float q = (NEARZ - a->w) / (b->w - a->w); o[k++] = (TV){ NEARZ, a->x + (b->x - a->x) * q, a->y + (b->y - a->y) * q, 0, a->u + (b->u - a->u) * q, a->v + (b->v - a->v) * q, mixc(a->c, b->c, q), mixc(a->s, b->s, q) }; }
    }
    for (int i = 0; i < k; i++) { TV *a = &o[i]; float q = 1 / a->w; a->x *= q; a->y *= q; a->z = q; }
    for (int i = 2; i < k; i++) { put(to, PVR_CMD_VERTEX, &o[0]); put(to, PVR_CMD_VERTEX, &o[i - 1]); put(to, PVR_CMD_VERTEX_EOL, &o[i]); }
}
INL int outside(const TV *a, const TV *b, const TV *c) { return (a->x < X0 && b->x < X0 && c->x < X0) || (a->x > X1 && b->x > X1 && c->x > X1) || (a->y < Y0 && b->y < Y0 && c->y < Y0) || (a->y > Y1 && b->y > Y1 && c->y > Y1); }
static void quad(const TV *a, const TV *b, const TV *c, const TV *d) {
    if (a->z != 0 && b->z != 0 && c->z != 0 && d->z != 0) { if (outside(a, b, c) && outside(b, c, d)) return; stat_tris += 2; put(NULL, PVR_CMD_VERTEX, a); put(NULL, PVR_CMD_VERTEX, b); put(NULL, PVR_CMD_VERTEX, d); put(NULL, PVR_CMD_VERTEX_EOL, c); }
    else if (a->z != 0 || b->z != 0 || c->z != 0 || d->z != 0) { const TV *t[4] = { a, b, c, d }; stat_tris += 2; clipped(NULL, t, 4); }
}
/* rows of triangles; whole: nothing of them is behind the eye. The chip itself cuts at the edges of the screen */
INL void rows(Held *const to, const TV *t, const uint16_t *i, int n, const int whole) {
    if (whole) { stat_tris += n / 2; while (n--) { int k = *i++; __builtin_prefetch(i + 8); put(to, k & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t[k & 0x7fff]); } return; }
    const TV *a = NULL, *b = NULL; int have = 0;
    while (n--) {
        int k = *i++; const TV *c = &t[k & 0x7fff];
        if (have >= 2) {
            if (a->z != 0 && b->z != 0 && c->z != 0) { if (!outside(a, b, c)) { stat_tris++; put(to, PVR_CMD_VERTEX, a); put(to, PVR_CMD_VERTEX, b); put(to, PVR_CMD_VERTEX_EOL, c); } }
            else if (a->z != 0 || b->z != 0 || c->z != 0) { const TV *p[3] = { a, b, c }; stat_tris++; clipped(to, p, 3); }
        }
        a = b; b = c; have = k & 0x8000 ? 0 : have + 1;
    }
}

/* ----------------------------------------------------------- camera */
static void norm3(float *v) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + 1e-9f; v[0] /= l; v[1] /= l; v[2] /= l; }
static void look(const float *from, const float *to, float roll) {
    for (int k = 0; k < 3; k++) { cam[k] = from[k]; D[k] = to[k] - from[k]; }
    norm3(D); F *= FS; float up[3] = { roll * D[2], 1, -roll * D[0] };
    R[0] = up[1] * D[2] - up[2] * D[1]; R[1] = up[2] * D[0] - up[0] * D[2]; R[2] = up[0] * D[1] - up[1] * D[0]; norm3(R);
    U[0] = D[1] * R[2] - D[2] * R[1]; U[1] = D[2] * R[0] - D[0] * R[2]; U[2] = D[0] * R[1] - D[1] * R[0]; float dc = 0, rc = 0, uc = 0;
    for (int k = 0; k < 3; k++) { dc += D[k] * cam[k]; rc += R[k] * cam[k]; uc += U[k] * cam[k]; }
    for (int k = 0; k < 3; k++) { view[k][0] = CX * D[k] + F * R[k]; view[k][1] = CY * D[k] - F * U[k]; view[k][2] = 0; view[k][3] = D[k]; }
    view[3][0] = -(CX * dc + F * rc); view[3][1] = -(CY * dc - F * uc); view[3][2] = 0; view[3][3] = -dc;
}
static float rush[NHUMAN], jolt[NHUMAN];                 /* how much the nitrous pulls at the picture; what a crash does to it */
APART void camera(float dt) {
    const Car *c = me; float from[3], to[3], v = fabsf(c->vf), *q = &rush[eye_no], *j = &jolt[eye_no]; const int back_look = g.look >> eye_no & 1; float a = g.camyaw[eye_no] + (back_look ? PI : 0);
    *q += ((c->burn > .5f ? 1 : 0) - *q) * fminf(1, 5 * dt); *j = fmaxf(0, *j - dt * 2.5f); if (g.events & E_CRASH) *j = 1;
    float shake = *j * *j * .22f * sinf(g.t * 80) + (v > 40 ? (v - 40) * .0004f * sinf(g.t * 63) : 0); F = 440 - v * 1.5f - *q * 70;
    if (garage || g.view == V_SHOW) {
        F = 560; a = showyaw; from[0] = c->x + sinf(a) * showfar; from[2] = c->z + cosf(a) * showfar; from[1] = c->y + 1.35f + (showfar - 6) * .2f; to[0] = c->x + cosf(a) * (garage ? .95f : 0); to[1] = c->y + .55f; to[2] = c->z - sinf(a) * (garage ? .95f : 0); look(from, to, 0); return;
    }
    if (g.view == V_BUMPER && !back_look) {
        a = c->yaw; float fx = sinf(a), fz = cosf(a); from[0] = c->x + fx * 1.2f; from[1] = c->y + .85f + c->pitch * 1.2f + shake; from[2] = c->z + fz * 1.2f; to[0] = from[0] + fx * 10; to[1] = from[1] + c->pitch * 10 - .3f; to[2] = from[2] + fz * 10; look(from, to, -c->roll * .7f); return;
    }
    float back = (g.view == V_FAR ? 7.6f : 5.2f) + v * .010f + *q * .9f, up = g.view == V_FAR ? 2.5f : 1.65f, fx = sinf(a), fz = cosf(a), w[2], l, al; int s = c->seg;
    from[0] = c->x - fx * back; from[2] = c->z - fz * back; from[1] = c->y + up - clampf(c->pitch, -.3f, .3f) * (back_look ? -back : back) * .65f + shake; float y = ground_at(from[0], from[2], &s, &l, &al, w); if (from[1] < y + .7f) from[1] = y + .7f;
    if (l < .4f - w[0]) { float o = .4f - w[0] - l; from[0] += dirz[s] * o; from[2] -= dirx[s] * o; } else if (l > w[1] - .4f) { float o = w[1] - .4f - l; from[0] += dirz[s] * o; from[2] -= dirx[s] * o; }
    to[0] = c->x + fx * 7; to[2] = c->z + fz * 7; to[1] = c->y + .75f + clampf(c->pitch, -.3f, .3f) * (back_look ? -5 : 5); look(from, to, clampf(-c->turn * v * .0009f, -.06f, .06f));
}
static int seen(const float *p, float r) {               /* 2: nothing of it is behind the eye */
    float dx = p[0] - cam[0], dy = p[1] - cam[1], dz = p[2] - cam[2], d = dx * D[0] + dy * D[1] + dz * D[2]; if (d < -r || d > far_ + r) return 0;
    float kx = (X1 - X0) * .5f / F, ky = (Y1 - Y0) * .5f / F, s = fabsf(dx * R[0] + dy * R[1] + dz * R[2]) - d * kx, t = fabsf(dx * U[0] + dy * U[1] + dz * U[2]) - d * ky;
    if (s * s >= r * r * (1 + kx * kx) && s > 0) return 0;
    if (t * t >= r * r * (1 + ky * ky) && t > 0) return 0;
    return d - r > NEARZ ? 2 : 1;
}

/* -------------------------------------------------------------- city */
static float beam[4][5]; static int nbeam;               /* where headlights shine: place and direction */
APART void shape_corners(const ShapeRec *s, const float *turn, const float *at, int lit) {
    const VertRec *v = verts + s->vert; TV *t = cache; int n = s->nvert; const float q = 1 / 1024.0f;
    if (!lit) { while (n--) { __builtin_prefetch(v + 4); project(v->p[0], v->p[1], v->p[2], t); t->u = v->uv[0] * q; t->v = v->uv[1] * q; t->c = v->c; t->s = 0; v++; t++; } return; }
    /* a cone of light before the car: its place and direction as the shape sees them */
    const float *b = beam[nbeam > 1 ? eye_no : 0], k_ = s->scale, dx = at[0] - b[0], dy = at[1] - b[1], dz = at[2] - b[2], f0 = dx * b[3] + dz * b[4], o0 = dx * b[4] - dz * b[3]; float F_[3], O_[3], H_[3];
    for (int i = 0; i < 3; i++) { F_[i] = (turn[3 * i] * b[3] + turn[3 * i + 2] * b[4]) * k_; O_[i] = (turn[3 * i] * b[4] - turn[3 * i + 2] * b[3]) * k_; H_[i] = turn[3 * i + 1] * k_; }
    const float fx = F_[0], fy = F_[1], fz = F_[2], ox = O_[0], oy = O_[1], oz = O_[2], hx = H_[0], hy = H_[1], hz = H_[2];
    for (; n--; v++, t++) {
        float x = v->p[0], y = v->p[1], z = v->p[2]; __builtin_prefetch(v + 4); project(x, y, z, t); t->u = v->uv[0] * q; t->v = v->uv[1] * q; t->s = 0; const uint32_t c = v->c; t->c = c;
        float f = f0 + x * fx + y * fy + z * fz; if (f < -1 || f > 42) continue;
        float o = 1.6f - fabsf(o0 + x * ox + y * oy + z * oz) * frsqrt((2.4f + f * .34f) * (2.4f + f * .34f)); if (o <= 0) continue;
        float h = 1.5f - (dy + x * hx + y * hy + z * hz) * .2f, k = 1.25f - f * .0298f; if (o < 1) k *= o; if (h < 1) k *= h < .1f ? .1f : h;
        if (k > 1) k = 1;
        const float m = 1 + 1.3f * k, a = 62 * k; int r = (int)((float)(int)(c >> 16 & 255) * m + a), g_ = (int)((float)(int)(c >> 8 & 255) * m + a * .96f), e = (int)((float)(int)(c & 255) * m + a * .82f); t->c = (c & 0xff000000) | (r > 255 ? 255 : r) << 16 | (g_ > 255 ? 255 : g_) << 8 | (e > 255 ? 255 : e);
    }
}
/* the wet road once more: what is above it, blurred, the more the flatter one looks at it */
static float detail = 1; static int wet_now;
#define WETFAR 58
APART void wet_road(const ThingRec *t, const ShapeRec *s, const BatchRec *b) {
    static struct { float u, v; uint32_t c; } w[1024]; static uint8_t made[1024]; if (s->nvert > 1024) return;
    const VertRec *v = verts + s->vert; const float *m = t->turn, k_ = s->scale, dx = t->at[0] - cam[0], dy = t->at[1] - cam[1], dz = t->at[2] - cam[2], most = texs[b->tex].wet * .62f, a0 = (dx * R[0] + dz * R[2]) * .9f, w0 = (t->at[0] + t->at[2]) * .006f; float A[3], H[3], W[3], L[3];
    for (int i = 0; i < 3; i++) { A[i] = (m[3 * i] * R[0] + m[3 * i + 2] * R[2]) * k_ * .9f; H[i] = m[3 * i + 1] * k_; W[i] = (m[3 * i] + m[3 * i + 2]) * k_ * .006f; L[i] = m[3 * i] * dx + m[3 * i + 1] * dy + m[3 * i + 2] * dz; }        /* the way from the eye, too */
    memset(made, 0, s->nvert); head_to(&through, &h_env); const uint16_t *r = indices + b->index, *end = r + b->n;
    while (r < end) {
        const uint16_t *e = r; int any = 0, all = 1, j;
        do {
            j = *e & 0x7fff; if (!made[j]) {
                const VertRec *p = v + j; float x = p->p[0], y = p->p[1], z = p->p[2], X = x * k_ + L[0], Y = y * k_ + L[1], Z = z * k_ + L[2], d2 = X * X + Y * Y + Z * Z + .01f; made[j] = 1; w[j].c = 0xff000000; w[j].u = w[j].v = 0;
                if (d2 < WETFAR * WETFAR) { float q = frsqrt(d2), up = -(dy + x * H[0] + y * H[1] + z * H[2]) * q, f = 1 - up, d = d2 * q; w[j].u = (a0 + x * A[0] + y * A[1] + z * A[2]) * q + x * W[0] + y * W[1] + z * W[2] + w0; w[j].v = .56f - up * 1.1f; if (up > 0) { float g_ = most * f * f * (d > 26 ? 1.81f - d * .0312f : 1) * (d < 30 ? d * .025f + .25f : 1); if (g_ > 5) { made[j] = 2; w[j].c |= (uint32_t)g_ * 0x010101; } } }
            }
            any |= made[j] == 2; all &= cache[j].z != 0;
        } while (!(*e++ & 0x8000) && e < end);
        if (any && all) for (; r < e; r++) { j = *r & 0x7fff; const TV *c = &cache[j]; pvr_vertex_t *o = hold(&through); o->flags = *r & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; o->x = c->x; o->y = c->y; o->z = c->z * 1.0008f; o->u = w[j].u; o->v = w[j].v; o->argb = w[j].c; o->oargb = 0; }
        else if (any) { TV c[3]; const TV *q[3] = { c, c + 1, c + 2 }; for (; r + 2 < e; r++) { for (int i = 0; i < 3; i++) { j = r[i] & 0x7fff; c[i] = cache[j]; c[i].u = w[j].u; c[i].v = w[j].v; c[i].c = w[j].c; if (c[i].z != 0) c[i].z *= 1.0008f; } if (c[0].z != 0 || c[1].z != 0 || c[2].z != 0) clipped(&through, q, 3); } }
        r = e;
    }
}
APART void thing(const ThingRec *t, const ShapeRec *s, int whole, int lit) {
    static matrix_t m __attribute__((aligned(32))); const float k = s->scale;
    for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) m[i][j] = t->turn[i * 3 + j] * k; m[i][3] = 0; m[3][i] = t->at[i]; }
    m[3][3] = 1; mat_load(&view); mat_apply(&m); shape_corners(s, t->turn, t->at, lit); const BatchRec *b = batches + s->batch;
    for (int n = s->nbatch; n--; b++) {
        Held *to = texs[b->tex].kind == T_PLAIN ? NULL : texs[b->tex].kind == T_HOLES ? &holes : &through; head_to(to, &h_tex[b->tex]);
        if (!to) { if (whole) rows(NULL, cache, indices + b->index, b->n, 1); else rows(NULL, cache, indices + b->index, b->n, 0); if (wet_now && texs[b->tex].wet > 40) wet_road(t, s, b); } else if (whole) rows(to, cache, indices + b->index, b->n, 1); else rows(to, cache, indices + b->index, b->n, 0);
    }
}
APART const ThingRec *fallen(const ThingRec *t, ThingRec *o) {      /* a sign that a car has hit: turned round the line across its way, then round itself */
    const Prop *p = &props[(t->flags >> 4) - 1]; *o = *t; o->at[0] = p->x; o->at[1] = p->y; o->at[2] = p->z;
    const float s = sinf(p->tilt), c = cosf(p->tilt), sy = sinf(p->yaw), cy = cosf(p->yaw), ax = p->dz, az = -p->dx;
    for (int i = 0; i < 3; i++) { float *v = o->turn + 3 * i, d = (v[0] * ax + v[2] * az) * (1 - c), x = v[0] * c + az * -v[1] * s + ax * d, y = v[1] * c + (az * v[0] - ax * v[2]) * s, z = v[2] * c + ax * v[1] * s + az * d; v[0] = x * cy + z * sy; v[1] = y; v[2] = z * cy - x * sy; }
    return o;
}
APART void city(void) {
#ifdef SKYONLY
    return;
#endif
    int s = me->seg; float l, a; ground_at(cam[0], cam[2], &s, &l, &a, NULL); const CellRec *c = &cells[s / town->percell + (split ? town->ncell / 2 : 0)]; const uint16_t *e = lists + c->first; const int wrong = g.dir > 0 ? 8 : 4, most = (int)(c->n * detail);        /* two players have lists of their own, the second half */
    for (int n = 0; n < most; n++, e++) {
        const ThingRec *t = &things[*e & 0x3fff]; __builtin_prefetch(&things[e[1] & 0x3fff]); if (t->flags & wrong) continue;
        ThingRec lying; if (t->flags & 1 && props[(t->flags >> 4) - 1].hit) t = fallen(t, &lying);
        int in = seen(t->at, t->r); if (!in) continue;
        float dx = t->at[0] - me->x, dz = t->at[2] - me->z; const int lit = nbeam && dx * dx + dz * dz < (t->r + 40) * (t->r + 40) && dx * beam[eye_no][3] + dz * beam[eye_no][4] > -t->r; wet_now = !split && dx * dx + dz * dz < (t->r + WETFAR - 10) * (t->r + WETFAR - 10);
        if (smear > .03f) { const float d = sqrtf(dx * dx + dz * dz) + 1, side = fabsf(dx * R[0] + dz * R[2]) / d; softer = 4 + (uint32_t)(smear * clampf(t->r > 25 ? .5f : .25f + side * 1.3f, 0, 1) * clampf(70 / d, 0, 1) * 7.9f); }      /* what rushes past at the side smears */
        thing(t, &shapes[t->shape[*e >> 14]], in > 1, lit);
    }
    softer = 0; mat_load(&view);
}
APART void sky(void) {
    if (town && town->sky != 0xffffffff && !garage) {
        const ShapeRec *s = &shapes[town->sky]; static matrix_t m __attribute__((aligned(32))); memset(m, 0, sizeof m); m[0][0] = m[1][1] = m[2][2] = s->scale * .22f; for (int k = 0; k < 3; k++) m[3][k] = cam[k]; m[3][1] -= 60; m[3][3] = 1;
        static const float none[9]; mat_load(&view); mat_apply(&m); shape_corners(s, none, cam, 0); const BatchRec *b = batches + s->batch; for (int n = s->nbatch; n--; b++) { pvr_poly_hdr_t h = h_tex[b->tex]; h.cmd &= ~(7u << 24); h.mode2 = (h.mode2 & ~(3u << 22 | 63u << 26)) | 2u << 22 | 1u << 29; head(&h); rows(NULL, cache, indices + b->index, b->n, 0); } mat_load(&view); return;
    }
    head(&h_flat); const uint32_t a = garage ? 0xff020306 : 0xff03050f, b = garage ? 0xff10141c : 0xff1c1a2c; vert(PVR_CMD_VERTEX, X0, Y1, .00001f, 0, 0, b); vert(PVR_CMD_VERTEX, X0, Y0, .00001f, 0, 0, a); vert(PVR_CMD_VERTEX, X1, Y1, .00001f, 0, 0, b); vert(PVR_CMD_VERTEX_EOL, X1, Y0, .00001f, 0, 0, a);
}

/* -------------------------------------------------------------- cars */
#define NTEX 96
static struct { uint32_t key; pvr_ptr_t mem; pvr_poly_hdr_t h; int used, kind; } pool[NTEX]; static pvr_poly_hdr_t h_skin[NCAR]; static float road_run;
static void axes(float yaw, float pitch, float roll, float *X, float *Y, float *Z) {
    Z[0] = sinf(yaw); Z[1] = pitch; Z[2] = cosf(yaw); norm3(Z); X[0] = cosf(yaw); X[1] = roll; X[2] = -sinf(yaw); norm3(X); Y[0] = Z[1] * X[2] - Z[2] * X[1]; Y[1] = Z[2] * X[0] - Z[0] * X[2]; Y[2] = Z[0] * X[1] - Z[1] * X[0]; norm3(Y);
}
static void place_matrix(const float *X, const float *Y, const float *Z, const float *p, float s) {
    static matrix_t m __attribute__((aligned(32))); for (int k = 0; k < 3; k++) { m[0][k] = X[k] * s; m[1][k] = Y[k] * s; m[2][k] = Z[k] * s; m[3][k] = p[k]; m[k][3] = 0; } m[3][3] = 1; mat_load(&view); mat_apply(&m);
}
typedef struct { float sun[3], eye[3], half[3], bright, power; } Light;      /* as the car sees them */
static uint32_t ramp[64], gloss[32];
APART void light_ramps(float k) { for (int i = 0; i < 64; i++) { float n = i / 63.0f, a = (.20f + .95f * n) * k; ramp[i] = 0xff000000 | (uint32_t)(clampf(a, 0, 1) * 255) << 16 | (uint32_t)(clampf(a * .96f, 0, 1) * 255) << 8 | (uint32_t)(clampf(a * .93f + .02f, 0, 1) * 255); } for (int i = 0; i < 32; i++) { int a = (int)(powf(i / 31.0f, 2.2f) * 150 * k); if (a > 255) a = 255; gloss[i] = a << 16 | (a * 7 / 8) << 8 | a * 6 / 8; } }
APART void piece(const Model *m, const Piece *p, const Light *l, int slot, int whole) {
    const CarVert *v = m->vert + p->vert; TV *o = cache; if (p->nvert > ncache) return;
    const float q = 1 / 2048.0f, lx = l->sun[0] / 127, ly = l->sun[1] / 127, lz = l->sun[2] / 127, hx = l->half[0] * 31 / 127, hy = l->half[1] * 31 / 127, hz = l->half[2] * 31 / 127;
    for (int n = p->nvert; n--; v++, o++) {
        __builtin_prefetch(v + 3); project(v->p[0], v->p[1], v->p[2], o); float a = v->n[0], b = v->n[1], c = v->n[2], d = a * lx + b * ly + c * lz, h = a * hx + b * hy + c * hz; if (d < 0) d *= -.25f;
        int i = (int)((.22f + .78f * d) * v->shade * (63 / 255.0f)); o->u = v->uv[0] * q; o->v = v->uv[1] * q; o->c = ramp[i & 63]; o->s = gloss[h > 0 ? (int)h & 31 : 0];
    }
    const BatchRec *b = m->batch + p->first;
    for (int n = p->n; n--; b++) {
        const int skin = b->tex == PAINT; Held *to = !skin && pool[m->tex[b->tex]].kind == T_HOLES ? &holes : NULL; head_to(to, skin ? &h_skin[slot] : &pool[m->tex[b->tex]].h);
        if (!to) { if (whole) rows(NULL, cache, m->index + b->index, b->n, 1); else rows(NULL, cache, m->index + b->index, b->n, 0); } else rows(to, cache, m->index + b->index, b->n, whole);
        if (!skin || l->power <= 0 || !whole) continue;
        if (p->nvert > 2048) return;
        static float uv[2048][2]; static uint32_t add[2048]; v = m->vert + p->vert; const float ex = l->eye[0] / 127, ey = l->eye[1] / 127, ez = l->eye[2] / 127, w0 = 255 * l->power;
        for (int k = 0; k < p->nvert; k++, v++) {        /* what the paint mirrors: the lit windows and signs that go by */
            float f = v->n[0] * ex + v->n[1] * ey + v->n[2] * ez; if (f < -.02f) { add[k] = 0; continue; }
            float w = 1 - f; uv[k][0] = v->p[2] * (.16f / 4096) + v->p[0] * (.10f / 4096) + v->n[0] * (.20f / 127) + road_run; uv[k][1] = .5f + .46f * l->eye[1] - f * v->n[1] * (.92f / 127); add[k] = 0xff000000 | (uint32_t)(w0 * (.22f + .78f * w * w)) * 0x010101;
        }
        head_to(&through, &h_env); const uint16_t *r = m->index + b->index, *end = r + b->n;
        while (r < end) {
            const uint16_t *e = r; uint32_t any = 0; do any |= add[*e & 0x7fff]; while (!(*e++ & 0x8000) && e < end);
            if (any) for (; r < e; r++) { int j = *r & 0x7fff; const TV *c = &cache[j]; pvr_vertex_t *o = hold(&through); o->flags = *r & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; o->x = c->x; o->y = c->y; o->z = c->z * 1.0003f; o->u = uv[j][0]; o->v = uv[j][1]; o->argb = add[j] ? add[j] : 0xff000000; o->oargb = 0; }
            r = e;
        }
    }
}
static float street(const float *p) {                    /* how bright it is here */
    if (garage || !town) return 1;
    float best = 0; for (uint32_t i = 0; i < town->nlamp; i++) { const LampRec *l = &lights_[i]; if (l->r != 0) continue; float dx = l->x - p[0], dz = l->z - p[2], d = dx * dx + dz * dz; if (d < 900) best = fmaxf(best, 1 - d / 900); }
    return .58f + .55f * best;
}
APART void draw_car(int i, const Car *c) {
    const Model *m = &models[i]; if (!m->ok) return;
    const CarNum *n = c->s.n; float p[3] = { c->x, c->y, c->z }, mid[3] = { c->x, c->y + .6f, c->z }; if (!seen(mid, n->len * .55f)) return;
    float X[3], Y[3], Z[3], to[3] = { cam[0] - mid[0], cam[1] - mid[1], cam[2] - mid[2] }, d = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]); static float bright[NCAR]; static const float sun[3] = { .32f, .86f, -.38f };
    axes(c->yaw, c->pitch - clampf(c->ax * .0035f, -.04f, .04f), c->roll + clampf(c->turn * c->vf * .0024f, -.06f, .06f), X, Y, Z); norm3(to); bright[i] += (street(p) - bright[i]) * (garage ? 1 : .12f); light_ramps(bright[i]); Light l = { .bright = bright[i] };
#define TURNED(o, v) do { o[0] = X[0] * v[0] + X[1] * v[1] + X[2] * v[2]; o[1] = Y[0] * v[0] + Y[1] * v[1] + Y[2] * v[2]; o[2] = Z[0] * v[0] + Z[1] * v[1] + Z[2] * v[2]; } while (0)
    TURNED(l.sun, sun); TURNED(l.eye, to); for (int k = 0; k < 3; k++) l.half[k] = l.sun[k] + l.eye[k];
    norm3(l.half); int lod = garage ? 0 : c->human && d < (split ? 9 : 14) ? 1 : d < 6 ? 1 : 2; if (c->civil) lod = d < 9 ? 1 : 2; if (lod >= m->lods) lod = m->lods - 1;
    l.power = c->civil ? 0 : garage ? .85f : lod < 2 && !split ? clampf(1.5f - d / 14, 0, 1) * .75f : 0;
    float lift = n->wheel[2][3] - n->wheel[2][1]; if (!c->civil && !garage) lift -= .02f; for (int k = 0; k < 3; k++) p[k] += Y[k] * lift;
    float w = (p[0] - cam[0]) * D[0] + (p[1] - cam[1]) * D[1] + (p[2] - cam[2]) * D[2]; const int whole = w - n->len * .6f > NEARZ;
    place_matrix(X, Y, Z, p, 1 / 4096.0f); const float along = l.eye[2]; if (!garage && !c->civil && d > (split ? 24 : 38) && m->lods > 3) lod = 3;
    for (int k = 0; k < m->npiece[lod]; k++) { const int q = m->piece[lod][k].part; if (!garage && ((along < -.45f && (q == PART_FRONT || q == PART_HEAD)) || (along > .45f && (q == PART_REAR || q == PART_TAIL)))) continue; piece(m, &m->piece[lod][k], &l, i, whole); }
    const Model *r = c->civil ? m : &rims[i]; if (d < (split ? 40 : 70) && r->ok) for (int k = 0; k < 4; k++) {
        const float *q = n->wheel[k]; float side = q[0] < 0 ? -1 : 1, in = side * (q[0] < 0 ? to[0] * X[0] + to[1] * X[1] + to[2] * X[2] : to[0] * X[0] + to[1] * X[1] + to[2] * X[2]); if (!garage && d > 8 && in < -.15f) continue; if (lod == 3 && k & 1) continue;
        float o[3], A[3], B[3], C[3], cs = k < 2 ? cosf(c->steer * .42f) : 1, sn = k < 2 ? sinf(c->steer * .42f) : 0, cr = cosf(c->spin), sr = sinf(c->spin), s = q[3] / r->wr, wide = q[4] / (r->wx[1] - r->wx[0]), out_ = side * (q[4] * .5f - r->wx[1] * wide);
        for (int j = 0; j < 3; j++) { float ax = X[j] * cs - Z[j] * sn, az = Z[j] * cs + X[j] * sn; o[j] = p[j] + X[j] * q[0] + ax * out_ + Y[j] * q[1] + Z[j] * q[2]; A[j] = ax * side * wide; B[j] = (Y[j] * cr + az * sr) * s; C[j] = (az * cr - Y[j] * sr) * s; }
        int lw = garage ? 0 : lod >= 2 || d > 9 || (k < 2 && d > 4) ? 2 : 1; if (lw >= r->lods) lw = r->lods - 1;
        const Piece *pw = c->civil ? &m->piece[lw][m->npiece[lw]] : &r->piece[lw][0]; if (!pw->n) continue;
        Light z = l; z.power = 0; place_matrix(A, B, C, o, 1 / 4096.0f); piece(r, pw, &z, i, whole);
    }
    mat_load(&view);
}

/* ------------------------------------------------- marks, light, smoke */
#define NPUFF 96
#define NLEAF 48
/* the places on the two sheets, as in tools/sdata/fx.py */
typedef struct { float u, v, w, h; int nx, ny; } Pic;
enum { P_SMOKE, P_TYRE, P_LEAF, P_LEAF2, P_DUST, P_SKID, P_FIRE, P_SPARK, P_BURST, P_GLOW, P_STAR, P_RING, P_SHAFT, P_SHAFT2, P_CONE, P_DROP, P_DOT };
#define COVER(x, y, w, h, nx, ny) { x / 256.0f, y / 256.0f, w / 256.0f / nx, h / 256.0f / ny, nx, ny }
#define SHINE(x, y, w, h, nx, ny) { x / 512.0f, y / 512.0f, w / 512.0f / nx, h / 512.0f / ny, nx, ny }
static const Pic pics[] = { COVER(0, 0, 128, 128, 4, 4), COVER(128, 0, 128, 128, 4, 4), COVER(0, 128, 128, 64, 4, 2), COVER(0, 192, 128, 64, 4, 2), COVER(128, 128, 128, 64, 4, 2), COVER(128, 192, 64, 32, 1, 1),
    SHINE(0, 0, 256, 128, 4, 2), SHINE(256, 0, 256, 128, 4, 2), SHINE(0, 128, 128, 128, 2, 2), SHINE(128, 128, 128, 128, 1, 1), SHINE(256, 128, 128, 128, 1, 1), SHINE(384, 128, 128, 128, 1, 1), SHINE(0, 256, 64, 256, 1, 1), SHINE(64, 256, 64, 256, 1, 1), SHINE(128, 256, 128, 128, 1, 1), SHINE(256, 256, 128, 64, 4, 2), SHINE(384, 256, 128, 128, 1, 1) };
static struct { float x, y, z, vx, vy, vz, a, va; int kind, on; } leaves[NLEAF]; static struct { float x, y, z, r, turn; uint32_t c; int pic; } shines[96]; static int nshine; static struct { float x, y, z, low; uint32_t c; } shafts[14]; static int nshaft; static float bang[NCAR], waited[NCAR]; static uint8_t flew[NCAR];
#define NMARK 160
static struct { float x, y, z, r, t, vx, vy, vz; float a; uint32_t c; int spark; } puffs[NPUFF];      /* spark: 0 smoke, 1 a spark, 2 dust */
 static int npuff;
static struct { float p[4][3], a; } marks[NMARK]; static int nmark; static float lastmark[NCAR][2][3]; static uint8_t marking[NCAR];
void render_reset(void) { memset(puffs, 0, sizeof puffs); memset(marks, 0, sizeof marks); memset(marking, 0, sizeof marking); memset(leaves, 0, sizeof leaves); memset(bang, 0, sizeof bang); memset(waited, 0, sizeof waited); memset(flew, 0, sizeof flew); memset(rush, 0, sizeof rush); memset(jolt, 0, sizeof jolt); }
static void puff(float x, float y, float z, float vx, float vy, float vz, float r, uint32_t c, int spark) { typeof(*puffs) *p = &puffs[npuff++ % NPUFF]; p->x = x; p->y = y; p->z = z; p->vx = vx; p->vy = vy; p->vz = vz; p->r = r; p->t = 1; p->c = c; p->spark = spark; p->a = (npuff * 37 & 255) * .0245f; }
APART void leaves_fly(float dt) {                          /* where trees stand: some lie, some fall, all of them flee from a car */
    const Car *c = &cars[0]; const float v = hypotf(c->vx, c->vz); static int turn; turn++;
    for (int i = 0; i < NLEAF; i++) {
        typeof(*leaves) *l = &leaves[i]; const float dx = l->x - c->x, dz = l->z - c->z, d2 = dx * dx + dz * dz;
        if (!l->on || d2 > 60 * 60 || (dx * c->vx + dz * c->vz < 0 && d2 > 14 * 14)) {
            l->on = 0; if ((i + turn) & 3) continue;
            const int s = node_from(c->seg, c->vf < 0 ? -g.dir : g.dir, 12 + (rand() % 460) * .1f); if (rand() % 8 >= node[s].leaves) continue;
            const float lat = (rand() % 1000 * .001f) * (node[s].left + node[s].right + 4) - node[s].left - 2; l->x = node[s].p[0] + dirz[s] * lat; l->z = node[s].p[2] - dirx[s] * lat; l->y = node[s].p[1] + (rand() & 1 ? .05f : (rand() % 600) * .01f); l->vx = l->vy = l->vz = 0; l->a = rand() % 628 * .01f; l->va = (rand() % 200 - 100) * .02f; l->kind = rand() % 16; l->on = 1; continue;
        }
        if (v > 6) for (int k = 0; k < g.ncar; k++) { const Car *o = &cars[k]; const float ex = l->x - o->x, ez = l->z - o->z, e2 = ex * ex + ez * ez; if (e2 < 9 && l->y < o->y + 1.6f) { const float w = hypotf(o->vx, o->vz) * dt * 2.2f; l->vx += o->vx * dt * 2 + ex * w * .5f; l->vz += o->vz * dt * 2 + ez * w * .5f; l->vy += w * 1.5f; l->va += w * (i & 1 ? 1 : -1); } }
        int s = c->seg; float a, b; const float y = ground_at(l->x, l->z, &s, &a, &b, NULL) + .06f, k = 1 - fminf(1, 1.6f * dt); l->vx *= k; l->vz *= k; l->vy = l->vy * k - 1.5f * dt; l->va *= k;
        l->x += (l->vx + sinf(g.t * 1.7f + i) * .35f * (l->y > y + .05f)) * dt; l->z += (l->vz + cosf(g.t * 1.3f + i * 2) * .35f * (l->y > y + .05f)) * dt; l->y += l->vy * dt; if (l->y <= y) { l->y = y; if (l->vy < 0) l->vy = 0; l->va = 0; } else l->a += (l->va + 1.2f) * dt;
    }
}
APART void tyres(float dt) {
    static float wait; leaves_fly(dt); wait += dt; const int now = wait > .035f; if (now) wait = 0;
    for (int i = 0; i < NPUFF; i++) if (puffs[i].t > 0) { typeof(*puffs) *p = &puffs[i]; p->x += p->vx * dt; p->y += p->vy * dt; p->z += p->vz * dt; if (p->spark) { p->vy -= 9 * dt; p->t -= dt * 2.6f; } else { p->r += dt * 1.9f; p->t -= dt * 1.1f; } }
    if (!now) return;
    for (int i = 0; i < NCAR; i++) {
        const Car *c = &cars[i]; const float fx = sinf(c->yaw), fz = cosf(c->yaw); if (!c->on) { marking[i] = 0; continue; }
        if (c->scrape > .5f) { float s = c->lat < 0 ? -1 : 1; for (int k = 0; k < 2; k++) puff(c->x + dirz[c->seg] * s * c->s.wid * .5f, c->y + .4f, c->z - dirx[c->seg] * s * c->s.wid * .5f, c->vx * .6f + (rand() % 100 - 50) * .04f, 1 + (rand() % 100) * .03f, c->vz * .6f + (rand() % 100 - 50) * .04f, .05f, 0xffd080, 1); }
        bang[i] = fmaxf(0, bang[i] - .034f * 7); if (c->shift > waited[i] + .01f && c->rpm > c->s.n->red * .7f && c->b.up[U_ENGINE] + c->b.up[U_TURBO] > 0) bang[i] = 1;      /* the exhaust bangs when it shifts */
        waited[i] = c->shift; if (!c->ground) flew[i] = flew[i] < 200 ? flew[i] + 1 : 200; else { if (flew[i] > 8) for (int k = 0; k < 6; k++) puff(c->x + (rand() % 100 - 50) * .02f, c->y + .2f, c->z + (rand() % 100 - 50) * .02f, c->vx * .3f + (rand() % 100 - 50) * .03f, .4f, c->vz * .3f + (rand() % 100 - 50) * .03f, .5f, 0xb0a890, 2); flew[i] = 0; }
        if (c->skid < .25f || !c->ground) { marking[i] = 0; continue; }
        const float *w = c->s.n->wheel[2];
        for (int k = 0; k < 2; k++) {
            float o = k ? fabsf(w[0]) : -fabsf(w[0]), p[3] = { c->x + fx * w[2] + fz * o, c->y + .02f, c->z + fz * w[2] - fx * o };
            if (marking[i]) { typeof(*marks) *m = &marks[nmark++ % NMARK]; const float *q = lastmark[i][k]; float h = w[4] * .5f; for (int j = 0; j < 3; j++) { float s = j == 0 ? fz * h : j == 2 ? -fx * h : 0; m->p[0][j] = q[j] - s; m->p[1][j] = q[j] + s; m->p[2][j] = p[j] + s; m->p[3][j] = p[j] - s; } m->a = c->skid; }
            memcpy(lastmark[i][k], p, 12); if (c->skid > .4f && ((npuff + k) & 1)) puff(p[0], p[1] + .15f, p[2], c->vx * .15f, .5f, c->vz * .15f, .35f, 0xb0b4c0, 0);
        }
        marking[i] = 1;
    }
}
static void sprite_at(const TV *t, float s, float tall, float z, uint32_t c) {
    float h = s * tall, x = t->x, y = t->y; if (x < X0 - s || x > X1 + s || y < Y0 - h || y > Y1 + h) return;
    vert(PVR_CMD_VERTEX, x - s, y + h, z, 0, 1, c); vert(PVR_CMD_VERTEX, x - s, y - h, z, 0, 0, c); vert(PVR_CMD_VERTEX, x + s, y + h, z, 1, 1, c); vert(PVR_CMD_VERTEX_EOL, x + s, y - h, z, 1, 0, c);
}
static void sprite(float x, float y, float z, float r, uint32_t c, float nearer) { TV t; project(x, y, z, &t); if (t.w < .6f || t.w > far_) return; sprite_at(&t, r * F / t.w, 1, t.z * nearer, c); }
/* the same light once more on the wet road, long and soft: it lies where the line from the eye to the light below the road meets the road */
static void streak(float x, float y, float z, float r, uint32_t c, float floor_) {
    float h = y - floor_, e = cam[1] - floor_; if (h < .05f || e < .2f) return;
    TV t; project(x, floor_ - h, z, &t); if (t.w < 1 || t.w > far_) return;
    float s = r * F / t.w, k = e / (e + h), tall = clampf(1.8f + h * .36f, 1.8f, 6.5f); sprite_at(&t, s, tall, t.z / k * 1.004f, c);
}
/* one of the pictures on a sheet, turned */
static void pic_at(const TV *t, int which, int frame, float r, float turn, uint32_t c, float nearer) {
    const Pic *q = &pics[which]; const float s = r * F / t->w * 1.414f, x = t->x, y = t->y, z = t->z * nearer; if (x < X0 - s || x > X1 + s || y < Y0 - s || y > Y1 + s) return;
    const float u = q->u + frame % q->nx * q->w, v = q->v + frame / q->nx % q->ny * q->h, a = sinf(turn + .7854f) * s, b = cosf(turn + .7854f) * s;
    vert(PVR_CMD_VERTEX, x - b, y + a, z, u, v + q->h, c); vert(PVR_CMD_VERTEX, x - a, y - b, z, u, v, c); vert(PVR_CMD_VERTEX, x + a, y + b, z, u + q->w, v + q->h, c); vert(PVR_CMD_VERTEX_EOL, x + b, y - a, z, u + q->w, v, c);
}
static void picture(float x, float y, float z, int which, int frame, float r, float turn, uint32_t c, float nearer) { TV t; project(x, y, z, &t); if (t.w < .6f || t.w > far_) return; pic_at(&t, which, frame, r, turn, c, nearer); }
/* stretched from one place to another: v runs along */
static void ribbon(const float *a, const float *b, int which, int frame, float ra, float rb, uint32_t ca, uint32_t cb, float nearer) {
    TV s, t; project(a[0], a[1], a[2], &s); project(b[0], b[1], b[2], &t); if (s.w < .6f || t.w < .6f || s.w > far_) return;
    const Pic *q = &pics[which]; float dx = t.x - s.x, dy = t.y - s.y, l = sqrtf(dx * dx + dy * dy); if (l < 1) return; dx /= l; dy /= l; const float u = q->u + frame % q->nx * q->w, v = q->v + frame / q->nx % q->ny * q->h; ra *= F / s.w; rb *= F / t.w;
    if (fmaxf(s.x, t.x) < X0 - ra - rb || fminf(s.x, t.x) > X1 + ra + rb || fmaxf(s.y, t.y) < Y0 || fminf(s.y, t.y) > Y1) return;
    vert(PVR_CMD_VERTEX, s.x - dy * ra, s.y + dx * ra, s.z * nearer, u, v + q->h, ca); vert(PVR_CMD_VERTEX, t.x - dy * rb, t.y + dx * rb, t.z * nearer, u, v, cb); vert(PVR_CMD_VERTEX, s.x + dy * ra, s.y - dx * ra, s.z * nearer, u + q->w, v + q->h, ca); vert(PVR_CMD_VERTEX_EOL, t.x + dy * rb, t.y - dx * rb, t.z * nearer, u + q->w, v, cb);
}
static void shine(float x, float y, float z, int pic, float r, float turn, uint32_t c) { if (nshine < 96) { typeof(*shines) *s = &shines[nshine++]; s->x = x; s->y = y; s->z = z; s->pic = pic; s->r = r; s->turn = turn; s->c = c; } }
/* a light at speed: drawn out away from the middle of the picture */
static void trail(const typeof(*shines) *l) {
    TV t; project(l->x, l->y, l->z, &t); if (t.w < 1 || t.w > 90) return; float dx = t.x - CX, dy = t.y - CY; const float d = sqrtf(dx * dx + dy * dy), r = l->r * F / t.w * .55f, far = d * .30f * smear; if (d < 40 || t.x < X0 - 60 || t.x > X1 + 60 || t.y < Y0 - 60 || t.y > Y1 + 60) return; dx /= d; dy /= d;
    const Pic *q = &pics[P_GLOW]; const float ax = t.x - dx * r, ay = t.y - dy * r, bx = t.x + dx * (r + far), by = t.y + dy * (r + far), z = t.z * 1.02f; const uint32_t c = faded(l->c, clampf(smear * 1.4f, 0, 1));
    vert(PVR_CMD_VERTEX, ax - dy * r, ay + dx * r, z, q->u, q->v, c); vert(PVR_CMD_VERTEX, bx - dy * r, by + dx * r, z, q->u, q->v + q->h, c); vert(PVR_CMD_VERTEX, ax + dy * r, ay - dx * r, z, q->u + q->w, q->v, c); vert(PVR_CMD_VERTEX_EOL, bx + dy * r, by - dx * r, z, q->u + q->w, q->v + q->h, c);
}
static float flat_uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
static void flat_as(const Pic *q, int across) { for (int i = 0; i < 4; i++) { float a = i == 1 || i == 2, b = i > 1; if (across) { float o = a; a = b; b = o; } flat_uv[i][0] = q ? q->u + a * q->w : a; flat_uv[i][1] = q ? q->v + b * q->h : b; } }
APART void flat(const float p[4][3], uint32_t c, float lift) {
    TV t[4]; const float (*uv)[2] = (const float (*)[2])flat_uv;
    for (int i = 0; i < 4; i++) { project(p[i][0], p[i][1], p[i][2], &t[i]); if (t[i].z != 0) t[i].z /= lift; else { t[i].x *= lift; t[i].y *= lift; } t[i].w *= lift; t[i].u = uv[i][0]; t[i].v = uv[i][1]; t[i].c = c; t[i].s = 0; }
    quad(&t[0], &t[1], &t[2], &t[3]);
}
static void under(const Car *c, float ahead, float beside, uint32_t col, float lift) {
    float fx = sinf(c->yaw), fz = cosf(c->yaw), l = c->s.len * ahead, w = c->s.wid * beside, q[4][3]; for (int k = 0; k < 4; k++) { float f = k == 0 || k == 3 ? -l : l, o = k < 2 ? -w : w; q[k][0] = c->x + fx * f + fz * o; q[k][2] = c->z + fz * f - fx * o; q[k][1] = c->y + .03f + c->pitch * f + c->roll * o; } flat((const float (*)[3])q, col, lift);
}
static const uint32_t neons[] = { 0, 0xff2090ff, 0xffff2048, 0xff20ff60, 0xffb030ff, 0xffff9020, 0xff20e8e0, 0xffff50c0, 0xfff0f0ff };
static int see_car(int i) { return cars[i].on && models[i].ok && !(i == me - cars && g.view == V_BUMPER && !(g.look >> eye_no & 1) && !garage); }
APART void lamp_pair(int i, const Car *c, int back, float size, uint32_t col, float floor_) {
    float X[3], Y[3], Z[3]; axes(c->yaw, c->pitch, c->roll, X, Y, Z); const float *q = models[i].lights[back]; float lift = c->s.n->wheel[2][3] - c->s.n->wheel[2][1];
    for (int s = -1; s < 2; s += 2) { float x = c->x + X[0] * q[0] * s + Y[0] * (q[1] + lift) + Z[0] * q[2], y = c->y + X[1] * q[0] * s + Y[1] * (q[1] + lift) + Z[1] * q[2], z = c->z + X[2] * q[0] * s + Y[2] * (q[1] + lift) + Z[2] * q[2]; sprite(x, y, z, size, col, 1.03f); const float near = clampf((fabsf(x - cam[0]) + fabsf(z - cam[2])) / 30, .3f, 1); if (fx_ok && !back) { const float k = size > .55f ? (size - .55f) * 2.2f : 0; if (!garage) shine(x, y, z, P_GLOW, (.5f + size * .9f) * near, 0, faded(col, .55f)); if (k > 0) shine(x, y, z, P_STAR, (.6f + k * 1.6f) * near, 0, faded(col, k)); if (k > .8f && c == me + 1) shine(x, y, z, P_RING, 1.3f, 0, faded(0xffffffff, .10f)); } if (fx_ok && back && !garage) shine(x, y, z, P_GLOW, (.55f + size * 1.1f) * near, 0, faded(col, c == me ? .45f : .8f)); if (!garage) streak(x, y, z, size * .6f, faded(col, c == me ? .22f : .5f), floor_); }
}
typedef struct { float a[3], b[3]; int frame; uint32_t c; float k; } Flame; static Flame flames[12]; static int nflame;
APART void lamps(void) {
    head(&h_add); int shown = 0; const int most = split ? 40 : 90;
    if (town && !garage) for (uint32_t i = 0; i < town->nlamp && shown < most; i++) {
        const LampRec *l = &lights_[i]; float dx = l->x - cam[0], dz = l->z - cam[2], d = dx * D[0] + dz * D[2]; if (d < 1 || d > 210 || fabsf(dx * R[0] + dz * R[2]) > d * .95f + 6) continue;
        int s = me->seg; float a, b, y; if (l->r == 0) sprite(l->x, l->y, l->z, 1.5f, faded(l->c, .85f), 1.01f);
        shown++; if (fx_ok && l->r == 0 && d < 120) { const float n = clampf((120 - d) / 60, 0, 1); shine(l->x, l->y, l->z, P_GLOW, 2.3f, 0, faded(l->c, .75f * n)); if (!split && nshaft < 14 && d > 5 && l->y - me->y < 14) { typeof(*shafts) *q = &shafts[nshaft++]; q->x = l->x; q->y = l->y; q->z = l->z; q->low = 0; q->c = faded(l->c, .34f * n * clampf((d - 5) / 10, 0, 1)); } }
        int far = node_from(me->seg, g.look >> eye_no & 1 ? -g.dir : g.dir, d * .9f); s = far; y = ground_at(l->x, l->z, &s, &a, &b, NULL); if (fabsf(a) > 32 || l->y - y > 24 || l->y < y) { if (nshaft && shafts[nshaft - 1].low == 0) nshaft--; continue; }
        if (nshaft && shafts[nshaft - 1].low == 0) shafts[nshaft - 1].low = y;
        streak(l->x, l->y, l->z, l->r == 0 ? .8f : l->r, faded(l->c, clampf(1.2f - d / 190, 0, 1) * clampf(d / 26, .25f, 1) * (l->r == 0 ? .32f : .30f)), y);
    }
    for (int i = 0; i < NCAR; i++) {
        const Car *c = &cars[i]; float p[3] = { c->x, c->y + .6f, c->z }; if (!see_car(i) || !seen(p, 5)) continue;
        float dx = cam[0] - c->x, dz = cam[2] - c->z, f = (dx * sinf(c->yaw) + dz * cosf(c->yaw)) / (hypotf(dx, dz) + .1f);
        if (f > -.2f) lamp_pair(i, c, 0, garage ? .22f + clampf(f, 0, 1) * .25f : .25f + clampf(f, 0, 1) * .75f, 0xe0f4f8ff, c->y); else lamp_pair(i, c, 1, c->brake > .1f ? .62f : .34f, c->brake > .1f ? 0xffff2818 : 0xa0ff2010, c->y);
        if (fx_ok && (c->burn > 0 || bang[i] > 0)) {      /* fire from the pipe: blue with nitrous, yellow when it bangs */
            const float fx = sinf(c->yaw), fz = cosf(c->yaw), l = c->s.len * .5f, k = fmaxf(c->burn, bang[i] * .8f); const int fr = (int)(g.t * 30) + i * 3; const uint32_t col = c->burn > 0 ? 0xff78a8ff : 0xffffd8a0;
            for (int s = -1; s < 2; s += 2) if (s > 0 || c->burn > 0) { const float o = s * .45f, a[3] = { c->x - fx * l + fz * o, c->y + .32f, c->z - fz * l - fx * o }, b[3] = { a[0] - fx * (1.5f * k), a[1] + .05f, a[2] - fz * (1.5f * k) }; flames[nflame % 12] = (Flame){ { a[0], a[1], a[2] }, { b[0], b[1], b[2] }, fr + s, col, k }; nflame++; }
        } else if (c->burn > 0) { float fx = sinf(c->yaw), fz = cosf(c->yaw), l = c->s.len * .5f; for (int k = 0; k < 4; k++) { float o = l + k * .22f; sprite(c->x - fx * o + fz * .45f, c->y + .32f, c->z - fz * o - fx * .45f, (.34f - k * .06f) * c->burn, k ? 0xc03060ff : 0xffb0d0ff, 1.02f); } }
    }
    if (fx_ok) {
        head(&h_shine); for (int i = 0; i < nshaft; i++) if (shafts[i].low != 0) { const float a[3] = { shafts[i].x, shafts[i].y + .1f, shafts[i].z }, b[3] = { shafts[i].x, shafts[i].low, shafts[i].z }; ribbon(a, b, i & 1 ? P_SHAFT : P_SHAFT2, 0, .35f, 2.6f, shafts[i].c, faded(shafts[i].c, .5f), 1); }
        if (smear > .03f && !garage) for (int i = 0; i < nshine; i++) if (shines[i].pic == P_GLOW) trail(&shines[i]);
        for (int i = 0; i < nshine; i++) picture(shines[i].x, shines[i].y, shines[i].z, shines[i].pic, 0, shines[i].r, shines[i].turn, shines[i].c, 1.02f);
        for (int i = 0; i < nflame && i < 12; i++) { const Flame *f = &flames[i]; ribbon(f->a, f->b, P_FIRE, f->frame & 7, .22f * f->k, .30f * f->k, f->c, faded(f->c, .8f), 1.01f); picture(f->a[0], f->a[1], f->a[2], P_BURST, f->frame & 3, .36f * f->k, f->frame * .7f, f->c, 1.02f); picture(f->a[0], f->a[1], f->a[2], P_GLOW, 0, .9f * f->k, 0, faded(f->c, .7f), 1.02f); }
        for (int i = 0; i < NPUFF; i++) if (puffs[i].t > 0 && puffs[i].spark == 1) { const typeof(*puffs) *p = &puffs[i]; const float b[3] = { p->x - p->vx * .035f, p->y - p->vy * .035f, p->z - p->vz * .035f }; ribbon(&p->x, b, P_DROP, 1, .05f, .02f, 0xffffe0a0, 0xffffa040, 1.01f); if (i % 3 == 0) picture(p->x, p->y, p->z, P_SPARK, (int)((1 - p->t) * 7.9f), .55f, p->a, 0xffffffff, 1.01f); }
        nshine = nshaft = nflame = 0; return;
    }
    for (int i = 0; i < NPUFF; i++) if (puffs[i].t > 0 && puffs[i].spark == 1) sprite(puffs[i].x, puffs[i].y, puffs[i].z, .07f, 0xffffd080, 1.01f);
}
APART void beneath(void) {                               /* shadow, then the light of the tubes under the car */
    head(&h_glow); for (int i = 0; i < NCAR; i++) { float p[3] = { cars[i].x, cars[i].y, cars[i].z }; if (see_car(i) && seen(p, 5)) { under(&cars[i], .66f, .78f, 0xff000000, .997f); under(&cars[i], .60f, .66f, 0xc0000000, .9965f); } }
    head(&h_add); for (int i = 0; i < NCAR; i++) { const Car *c = &cars[i]; float p[3] = { c->x, c->y, c->z }; if (!see_car(i) || c->civil || !c->b.neon || !seen(p, 6)) continue; uint32_t col = neons[c->b.neon % 9]; float k = .82f + .18f * sinf(g.t * 5 + i); under(c, .98f, 1.45f, faded(col, .75f * k), .995f); under(c, .72f, 1.0f, faded(col, .8f * k), .994f); }
}
APART void cones(void) {                                   /* what the headlights throw on the road */
    head(&h_shine); flat_as(&pics[P_CONE], 0); const Pic *q = &pics[P_CONE];
    for (int i = 0; i < g.ncar; i++) {
        const Car *c = &cars[i]; float p[3] = { c->x, c->y, c->z }; if (!c->on || (c != me && split) || (c != me && fabsf(c->x - cam[0]) + fabsf(c->z - cam[2]) > 60) || !seen(p, 16)) continue;
        const float fx = sinf(c->yaw), fz = cosf(c->yaw); float r[4][2][3];
        for (int k = 0; k < 4; k++) for (int s = 0; s < 2; s++) { const float f = c->s.len * .5f - 3.4f + k * 5.2f, o = (s ? 1 : -1) * 5.2f; int seg = c->seg; float a, b; r[k][s][0] = c->x + fx * f + fz * o; r[k][s][2] = c->z + fz * f - fx * o; r[k][s][1] = ground_at(r[k][s][0], r[k][s][2], &seg, &a, &b, NULL) + .04f; }
        for (int k = 0; k < 3; k++) { float a[4][3]; memcpy(a[0], r[k][0], 12); memcpy(a[1], r[k][1], 12); memcpy(a[2], r[k + 1][1], 12); memcpy(a[3], r[k + 1][0], 12); for (int j = 0; j < 4; j++) flat_uv[j][1] = q->v + q->h * (k + (j > 1)) / 3; flat((const float (*)[3])a, c == me ? 0x70fff4e0 : 0x58fff4e0, .996f); }
    }
    flat_as(NULL, 0);
}
APART void see_through(float dt) {
    (void)dt; mat_load(&view); head(fx_ok ? &h_skid : &h_mark); if (fx_ok) flat_as(&pics[P_SKID], 1); for (int i = 0; i < NMARK; i++) if (marks[i].a > 0 && fabsf(marks[i].p[0][0] - cam[0]) + fabsf(marks[i].p[0][2] - cam[2]) < 100) flat((const float (*)[3])marks[i].p, fx_ok ? (uint32_t)(clampf(marks[i].a * 1.7f, 0, 1) * 255) << 24 | 0x909090 : (uint32_t)(marks[i].a * 140) << 24 | 0x08080c, .998f);
    flat_as(NULL, 0);
    beneath(); if (fx_ok && !garage) cones();
}
APART void see_light(void) {
    mat_load(&view); lamps(); if (fx_ok && !garage) {
        head(&h_cover); for (int i = 0; i < NPUFF; i++) if (puffs[i].t > 0 && puffs[i].spark != 1) { const typeof(*puffs) *p = &puffs[i]; const float s = 1 - p->t; if (p->spark) picture(p->x, p->y, p->z, P_DUST, (int)(s * 7.9f), p->r * 1.5f, p->a, (uint32_t)(p->t * 170) << 24 | p->c, 1); else picture(p->x, p->y, p->z, i & 1 ? P_TYRE : P_SMOKE, (int)(s * 15.9f), p->r * 1.25f, p->a + s * (i & 2 ? 1.2f : -1.2f), (uint32_t)(fminf(1, p->t * 1.5f) * 185) << 24 | p->c, 1); }
        for (int i = 0; i < NLEAF; i += split ? 2 : 1) if (leaves[i].on) picture(leaves[i].x, leaves[i].y, leaves[i].z, leaves[i].kind & 8 ? P_LEAF : P_LEAF2, (leaves[i].kind + (leaves[i].vy > .1f || leaves[i].vy < -.1f ? (int)(g.t * 14) : 0)) & 7, .24f, leaves[i].a, 0xffb0a8a0, 1);
    } else { head(&h_glow); for (int i = 0; i < NPUFF; i++) if (puffs[i].t > 0 && !puffs[i].spark) sprite(puffs[i].x, puffs[i].y, puffs[i].z, puffs[i].r, (uint32_t)(puffs[i].t * 70) << 24 | puffs[i].c, 1); }
    float k = rush[eye_no]; if (k > .05f && !garage) {    /* lines that rush past */
        head(&h_beam); for (int i = 0; i < 26; i++) { float a = i * 2.39996f, t = fmodf(g.t * (2.2f + (i % 5) * .4f) + i * .37f, 1), r0 = (170 + t * 260) * FS, r1 = r0 + (30 + 90 * t) * FS, w = 1.2f + t * 2, x = cosf(a), y = sinf(a) * .8f; uint32_t c = (uint32_t)(k * 90 * t) << 24 | 0xa0c8ff; vert(PVR_CMD_VERTEX, CX + x * r0, CY + y * r0, 5, 0, 0, c & 0xffffff); vert(PVR_CMD_VERTEX, CX + x * r1 - y * w, CY + y * r1 + x * w, 5, 0, 0, c); vert(PVR_CMD_VERTEX_EOL, CX + x * r1 + y * w, CY + y * r1 - x * w, 5, 0, 0, c); }
    }
}
/* a hall of our own: a round floor, light tubes and their mirror image */
APART void hall(void) {
    mat_load(&view); head(&h_flat); const Car *c = &cars[0]; const float y = c->y; for (int ring = 0; ring < 3; ring++) for (int i = 0; i < 24; i++) {
        TV t[4]; static const float rad[4] = { 0, 3.4f, 9, 26 }, dim[4] = { 1, .8f, .32f, 0 }; for (int k = 0; k < 4; k++) { int o = k == 1 || k == 2; float a = (i + (k > 1)) * PI / 12, r = rad[ring + o]; project(c->x + sinf(a) * r, y, c->z + cosf(a) * r, &t[k]); t[k].c = 0xff000000 | mixc(0x020306, 0x262b38, dim[ring + o]); t[k].s = 0; t[k].u = t[k].v = 0; } quad(&t[0], &t[1], &t[2], &t[3]);
    }
    for (int i = 0; i < 10; i++) for (int m = 0; m < 2; m++) {
        float a = i * PI / 5, x = c->x + sinf(a) * 11, z = c->z + cosf(a) * 11, dx = cosf(a) * .13f, dz = -sinf(a) * .13f; TV t[4]; uint32_t col = i & 1 ? 0xffff9a30 : 0xff30c8ff; if (m) col = shade_of(col, .28f);
        for (int k = 0; k < 4; k++) { float s = k > 1 ? 1 : -1, h = k == 1 || k == 2 ? 4.2f : .25f; project(x + dx * s, m ? y - h : y + h, z + dz * s, &t[k]); if (m && t[k].z != 0) t[k].z *= 1 + h * .11f; t[k].c = m && (k == 1 || k == 2) ? 0xff04060a : col; t[k].s = 0; t[k].u = t[k].v = 0; } quad(&t[0], &t[1], &t[2], &t[3]);
    }
}

/* ----------------------------------------------------------- overlay */
static float zed; static const pvr_poly_hdr_t *now;
static void use(const pvr_poly_hdr_t *h) { if (now != h) { head(h); now = h; } zed += .01f; }
static int glyph(const char **s) { int c = (uint8_t)*(*s)++; if ((c == 0xc2 || c == 0xc3) && ((uint8_t)**s & 0xc0) == 0x80) c = (c & 3) << 6 | ((uint8_t)*(*s)++ & 63); return c >= 160 ? c - 64 : c == 183 ? 95 : c >= 32 && c < 127 ? c - 32 : 0; }
static float width_of(float size, const char *s) { float w = 0; while (*s) w += widths[glyph(&s)]; return w * size; }
float text_width(float size, const char *s) { return width_of(size, word(s)); }
static void letters(float x, float y, float k, uint32_t c, const char *s) {
    while (*s) {
        int i = glyph(&s), w = widths[i]; float u = (i % 16) * 32 / 512.0f, v = (i / 16) * 40 / 512.0f, a = u + 31.5f / 512, b = v + 39.5f / 512, l = 6 * k;       /* they lean ahead */
        if (i) { vert(PVR_CMD_VERTEX, x, y + 39.5f * k, zed, u, b, c); vert(PVR_CMD_VERTEX, x + l, y, zed, u, v, c); vert(PVR_CMD_VERTEX, x + 31.5f * k, y + 39.5f * k, zed, a, b, c); vert(PVR_CMD_VERTEX_EOL, x + 31.5f * k + l, y, zed, a, v, c); }
        x += w * k;
    }
}
float text(float x, float y, float size, uint32_t c, const char *fmt, ...) {
    char b[128]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); const char *s = word(b); use(&h_font); letters(x + 1.5f, y + 1.5f, size, (c >> 25) << 24, s); zed += .01f; letters(x, y, size, c, s); return x + width_of(size, s);
}
void center(float x, float y, float size, uint32_t c, const char *s) { text(x - text_width(size, s) / 2, y, size, c, "%s", s); }
void box(float x0, float y0, float x1, float y1, uint32_t a, uint32_t b) { use(&h_flat_tr); vert(PVR_CMD_VERTEX, x0, y1, zed, 0, 0, b); vert(PVR_CMD_VERTEX, x0, y0, zed, 0, 0, a); vert(PVR_CMD_VERTEX, x1, y1, zed, 0, 0, b); vert(PVR_CMD_VERTEX_EOL, x1, y0, zed, 0, 0, a); }
void slab(float x0, float y0, float x1, float y1, float l, uint32_t a, uint32_t b) { use(&h_flat_tr); vert(PVR_CMD_VERTEX, x0, y1, zed, 0, 0, a); vert(PVR_CMD_VERTEX, x0 + l, y0, zed, 0, 0, a); vert(PVR_CMD_VERTEX, x1, y1, zed, 0, 0, b); vert(PVR_CMD_VERTEX_EOL, x1 + l, y0, zed, 0, 0, b); }
void line(float x0, float y0, float x1, float y1, float w, uint32_t c) { float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy) + 1e-3f, nx = -dy / l * w / 2, ny = dx / l * w / 2; use(&h_flat_tr); vert(PVR_CMD_VERTEX, x0 + nx, y0 + ny, zed, 0, 0, c); vert(PVR_CMD_VERTEX, x0 - nx, y0 - ny, zed, 0, 0, c); vert(PVR_CMD_VERTEX, x1 + nx, y1 + ny, zed, 0, 0, c); vert(PVR_CMD_VERTEX_EOL, x1 - nx, y1 - ny, zed, 0, 0, c); }
void dot(float x, float y, float r, uint32_t c) { static const float o[8][2] = { { -1, .4f }, { -1, -.4f }, { -.4f, 1 }, { -.4f, -1 }, { .4f, 1 }, { .4f, -1 }, { 1, .4f }, { 1, -.4f } }; use(&h_flat_tr); for (int i = 0; i < 8; i++) vert(i == 7 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, x + o[i][0] * r, y + o[i][1] * r, zed, 0, 0, c); }
static void arc(float x, float y, float r0, float r1, float a, float b, uint32_t c0, uint32_t c1) { int n = 2 + (int)(fabsf(b - a) * 6); use(&h_flat_tr); for (int i = 0; i <= n; i++) { float t = a + (b - a) * i / n, s = sinf(t), k = -cosf(t); uint32_t c = mixc(c0, c1, (float)i / n); vert(PVR_CMD_VERTEX, x + s * r0, y + k * r0, zed, 0, 0, c); vert(i == n ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, x + s * r1, y + k * r1, zed, 0, 0, c); } }
void clock_text(char *b, float t) { int c = (int)(t * 100); sprintf(b, "%d:%02d.%02d", c / 6000, c / 100 % 60, c % 100); }
static float map0[2], maps;
void minimap(const TownEntry *t, float x, float y, float size, int with) {
    float k = size / 240; const int n = t->closed ? 96 : 95;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) { const int8_t *a = t->map[i], *b = t->map[(i + 1) % 96]; line(x + a[0] * k, y - a[1] * k, x + b[0] * k, y - b[1] * k, pass ? 2.4f : 6, pass ? 0xffffb040 : 0x90080a10); }
    if (with) for (int i = NCAR - 1; i >= 0; i--) if (cars[i].on && !cars[i].civil) dot(x + (cars[i].x - map0[0]) * maps * 120 * k, y - (cars[i].z - map0[1]) * maps * 120 * k, cars[i].human ? 5 : 3.6f, cars[i].human == 1 ? 0xffffffff : cars[i].human ? 0xff40e0ff : 0xffff4040);
}
static void hud_one(int h) {
    const Car *c = &cars[h]; const float k = split ? .74f : 1, x1 = X1 - 20, y1 = Y1 - (split ? 8 : 16), y0 = Y0 + (split ? 6 : 14); char b[48]; const CarNum *n = c->s.n; const uint32_t amber = 0xffffa028, ice = 0xff50d8ff, white = 0xffffffff;
    /* rev counter: half a ring, the speed inside */
    const float x = x1 - 84 * k, y = y1 - 78 * k, a0 = -2.3f, a1 = 1.2f; float r = c->rpm / n->most, red = n->red / n->most; dot(x, y, 80 * k, 0x70060810);
    arc(x, y, 66 * k, 78 * k, a0, a0 + (a1 - a0) * red, 0x60303848, 0x60303848); arc(x, y, 66 * k, 78 * k, a0 + (a1 - a0) * red, a1, 0xa0a01818, 0xa0ff2020); arc(x, y, 66 * k, 78 * k, a0, a0 + (a1 - a0) * clampf(r, .01f, 1), 0xff803808, r > red ? 0xffff3020 : amber);
    for (int i = 0; i <= (int)(n->most / 1000); i++) { float a = a0 + (a1 - a0) * i * 1000 / n->most, s = sinf(a), q = -cosf(a); line(x + s * 60 * k, y + q * 60 * k, x + s * 65 * k, y + q * 65 * k, 2, 0xffc0c8d8); if (!split) { sprintf(b, "%d", i); center(x + s * 50, y + q * 50 - 7, .32f, 0xffa0a8b8, b); } }
    sprintf(b, "%d", (int)(fabsf(c->vf) * 3.6f + .5f)); text(x + 22 * k - text_width(.95f * k, b), y - 6 * k, .95f * k, white, "%s", b); text(x + 28 * k, y + 12 * k, .36f * k, 0xffa0a8b8, "KM/H");
    float up = r > .93f * red && c->gear < (int)n->ngear && c->manual ? fmodf(g.t, .16f) < .08f : 0; text(x + 36 * k, y - 28 * k, .9f * k, up ? 0xff40ff60 : amber, "%c", c->vf < -.5f ? 'R' : '0' + c->gear);
    if (c->s.nitro > 0) { arc(x, y, 82 * k, 89 * k, a0, a1, 0x60182838, 0x60182838); if (c->tank > .01f) arc(x, y, 82 * k, 89 * k, a0, a0 + (a1 - a0) * c->tank, c->burn > .5f ? white : 0xff1868c0, c->burn > .5f ? white : ice); }
    /* place, laps, time */
    if (g.mode == M_DRIFT) { float left = fmaxf(0, g.limit - g.t); clock_text(b, left); text(24, y0, .6f * k, left < 10 && fmodf(left, .5f) < .25f ? 0xffff4030 : white, "%s", b); }
    else if (g.mode == M_DRAG) { float w = clampf(c->progress / g.distance, 0, 1); slab(170, y0 + 8, 470, y0 + 14, 3, 0x90202838, 0x90202838); slab(170, y0 + 8, 170 + 300 * w, y0 + 14, 3, 0xff803808, amber); for (int i = 0; i < g.ncar; i++) dot(172 + 300 * clampf(cars[i].progress / g.distance, 0, 1), y0 + 11, cars[i].human ? 6 : 4, cars[i].human ? white : 0xffff4040); clock_text(b, g.t); text(24, y0, .6f * k, white, "%s", b); }
    else {
        if (g.mode == M_KNOCKOUT) { int in = 0; for (int i = 0; i < g.ncar; i++) in += !cars[i].out; text(24, y0, .55f * k, white, "%d CARS LEFT", in); } else text(24, y0, .55f * k, white, "LAP %d/%d", (int)clampf(c->lap, 1, g.laps), g.laps);
        clock_text(b, c->laptime); text(24, y0 + 24 * k, .46f * k, 0xffc0c8d8, "%s", b); if (c->best > 0) { clock_text(b, c->best); text(24, y0 + 43 * k, .40f * k, amber, "%s", b); }
    }
    if (g.ncar > 1) { sprintf(b, "%d", c->place); float w = text_width(1.3f * k, b); text(x1 - w - 30 * k, y0 - 8, 1.3f * k, c->place == 1 ? amber : white, "%s", b); text(x1 - 26 * k, y0 + 18 * k, .5f * k, 0xffa0a8b8, "/%d", g.ncar); }
    /* style */
    if (g.mode != M_DRAG && !g.attract) {
        sprintf(b, "%d", (int)c->style); text(split ? 24 : 24, y1 - (split ? 26 : 200) * 1, .52f * k, ice, "%s", b); text(24 + text_width(.52f * k, b) + 6, y1 - (split ? 22 : 195), .34f * k, 0xffa0a8b8, "STYLE"); const float my = Y0 + (Y1 - Y0) * .24f;
        if (c->drift > 20) { sprintf(b, "%d", (int)c->drift); center(CX, my, .8f * k, ice, b); center(CX, my + 32 * k, .36f * k, 0xffd0d8e8, "SLIDE"); } else if (g.award[h] > 0) { float t = clampf(g.award[h] * 2, 0, 1); center(CX, my, .52f * k, faded(white, t), g.what[h]); sprintf(b, "+%d", g.points[h]); center(CX, my + 24 * k, .62f * k, faded(ice, t), b); if (c->chain > 1) { sprintf(b, "x%d", (int)c->chain); text(CX + 60 * k, my + 26 * k, .5f * k, faded(amber, t), "%s", b); } }
    }
    float fx = dirx[c->seg] * g.dir, fz = dirz[c->seg] * g.dir; if (c->vf > 5 && !c->done && sinf(c->yaw) * fx + cosf(c->yaw) * fz < -.35f) center(CX, Y0 + (Y1 - Y0) * .36f, .7f * k, 0xffff4030, "WRONG WAY");
    if (g.state == S_GRID && g.count >= 1) { float t = g.count - floorf(g.count); sprintf(b, "%d", (int)g.count); center(CX, Y0 + (Y1 - Y0) * .22f - t * 8, (1.7f + t * .5f) * k, amber, b); center(CX, Y0 + (Y1 - Y0) * .22f + 74 * k, .40f * k, 0xffd0d8e8, "Hold the revs just below the red"); }
    if (g.message[h] > 0) center(CX, Y0 + (Y1 - Y0) * .33f, .85f * k, faded(white, g.message[h] * 2), g.text[h]);
}
static void view_of(int v) { X0 = 0; X1 = 640; Y0 = split && v ? 256 : 0; Y1 = split && !v ? 224 : 480; CX = 320; CY = (Y0 + Y1) / 2; FS = split ? .62f : 1; eye_no = v; me = &cars[v]; cut = split ? 2 << 16 : 0; }
void hud(void) {
    if (split) { cut = 0; box(0, 224, 640, 256, 0xff0c1018, 0xff06080c); line(0, 224, 640, 224, 2, 0xffffa028); line(0, 256, 640, 256, 2, 0xffffa028); char b[24]; clock_text(b, g.t); center(320, 231, .5f, 0xffffffff, b); }
    for (int h = 0; h < g.party; h++) { int s = split; view_of(h); cut = 0; split = s; hud_one(h); }
    X0 = Y0 = 0; X1 = 640; Y1 = 480; CX = 320; CY = 240; FS = 1; me = &cars[0]; eye_no = 0; if (g.mode != M_DRAG) minimap(town_entry(g.town), split ? 560 : 84, split ? 240 : 400, split ? 60 : 118, 1);
}

/* ------------------------------------------------------------- frame */
typedef struct { matrix_t view; float F, cam[3], R[3], U[3], D[3]; } Eye; static Eye eyes[NHUMAN] __attribute__((aligned(32))); static int through_to[NHUMAN];
#ifdef SN_TOUR
static uint64_t part[8], part_at; static int part_n;
static void did(int k) { uint64_t t = timer_us_gettime64(); if (k >= 0) part[k] += t - part_at; part_at = t; if (k == 5 && ++part_n == 240) { printf("SN parts: eye %d city %d cars %d holes %d glow %d hud %d us, triangles %d corners %d\n", (int)(part[0] / 240), (int)(part[1] / 240), (int)(part[2] / 240), (int)(part[3] / 240), (int)(part[4] / 240), (int)(part[5] / 240), stat_tris, stat_corners); part_n = 0; memset(part, 0, sizeof part); } }
#else
#define did(k) ((void)0)
#endif
void render_time(uint32_t us) { detail = clampf(detail + (us > 15800 ? -.02f : us < 14600 ? .006f : 0), split ? .8f : .6f, 1); }
/* a picture of the picture: at speed the world is drawn into the memory first, then onto the screen with larger copies of itself over it, so that its rim smears and what is bright glows */
void render_smear(int on) { if (smem && !on) { pvr_wait_ready(); pvr_wait_render_done(); pvr_mem_free(smem); smem = NULL; } if (!smem && on) { if (pvr_mem_available() > 640 * 480 * 2 + 16384) smem = pvr_mem_malloc(640 * 480 * 2); printf("SN smear: %s, texture memory free %d KB\n", smem ? "on" : "no room", (int)pvr_mem_available() / 1024);
    if (smem) { pvr_poly_cxt_t c; pvr_txr_set_stride(640); for (int i = 0; i < 3; i++) { pvr_poly_cxt_txr(&c, i ? PVR_LIST_TR_POLY : PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED | PVR_TXRFMT_X32_STRIDE, 1024, 512, smem, PVR_FILTER_BILINEAR); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.txr.env = i ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_REPLACE; c.depth.write = i ? PVR_DEPTHWRITE_DISABLE : PVR_DEPTHWRITE_ENABLE; if (i == 2) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; } pvr_poly_compile(i == 0 ? &h_smear : i == 1 ? &h_ghost : &h_bloom, &c); } } } }
static void copy_of(float larger, float z, uint32_t c) {  /* the middle, where the car is, stays clear */
    static const float xs[6] = { 0, 110, 240, 400, 530, 640 }, ys[5] = { 0, 110, 200, 330, 480 }; const float k = 1 / larger;
    for (int y = 0; y < 4; y++) for (int x = 0; x < 6; x++) for (int i = 1; i >= 0; i--) { const float px = xs[x], py = ys[y + i], dx = (px - 320) / 320, dy = (py - 235) / 240, a = larger > 1 ? clampf((dx * dx + dy * dy) * 1.5f - .12f, 0, 1) : 1; vert(x == 5 && !i ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, px, py, z, (320 + (px - 320) * k) / 1024, (235 + (py - 235) * k) / 512, faded(c, a)); }
}
void render_frame(void (*overlay)(void), float dt, int scene) {
    stat_tris = stat_corners = 0; garage = scene == 2; if (scene == 1 && !town) scene = 0;
    split = scene == 1 && g.party > 1 && !g.attract; const int many = split ? g.party : 1; did(-1);
    if (scene) { road_run += cars[0].vf * dt * .045f; road_run -= floorf(road_run); if (scene == 1) tyres(dt); nbeam = 0; if (scene == 1) for (int i = 0; i < g.party + (g.attract ? 1 : 0) && nbeam < 2; i++) { const Car *c = &cars[i]; float *b = beam[nbeam++]; b[0] = c->x; b[1] = c->y; b[2] = c->z; b[3] = sinf(c->yaw); b[4] = cosf(c->yaw); } }
    const Car *mine = &cars[0]; const float fast_ = scene == 1 && !split && !g.attract && g.blur ? clampf((mine->vf - 36) / 34, 0, .55f) + mine->burn * .6f : 0; smear += (fminf(fast_, 1) - smear) * fminf(1, dt * 4); if (fast_ == 0 && smear < .03f) smear = 0;
    const int twice = smear > .03f && g.blur > 1 && smem && scene == 1 && !split;
    if (twice) pvr_scene_begin_rtt(smem, 640, 480, 640); else pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY); if (!scene) { cut = 0; head(&h_flat); vert(PVR_CMD_VERTEX, 0, 480, .001f, 0, 0, 0xff020306); vert(PVR_CMD_VERTEX, 0, 0, .001f, 0, 0, 0xff10141c); vert(PVR_CMD_VERTEX, 640, 480, .001f, 0, 0, 0xff020306); vert(PVR_CMD_VERTEX_EOL, 640, 0, .001f, 0, 0, 0xff201408); }
    else for (int v = 0; v < many; v++) {
        view_of(v); camera(dt); Eye *e = &eyes[v]; memcpy(e->view, view, sizeof view); e->F = F; memcpy(e->cam, cam, 12); memcpy(e->R, R, 12); memcpy(e->U, U, 12); memcpy(e->D, D, 12); if (split) { view_cut(NULL); view_cut(&holes); view_cut(&through); }
        mat_load(&view); did(0); sky(); if (garage) hall(); else city(); did(1);
        for (int i = 0; i < NCAR; i++) if (see_car(i)) draw_car(i, &cars[i]);
        through_to[v] = through.at - through.from; did(2);
    }
    pvr_list_finish(); if (scene) { pvr_list_begin(PVR_LIST_PT_POLY); give(&holes); pvr_list_finish(); } did(3); pvr_list_begin(PVR_LIST_TR_POLY);
    if (scene) for (int v = 0, from = 0; v < many; v++) {
        view_of(v); const Eye *e = &eyes[v]; memcpy(view, e->view, sizeof view); F = e->F; memcpy(cam, e->cam, 12); memcpy(R, e->R, 12); memcpy(U, e->U, 12); memcpy(D, e->D, 12); if (split) view_cut(NULL);
        see_through(dt); if (through_to[v] > from) pvr_prim(through.from + from, (through_to[v] - from) * 32); from = through_to[v]; see_light();
    }
    through.at = through.from; cut = 0; X0 = Y0 = 0; X1 = 640; Y1 = 480; CX = 320; CY = 240; FS = 1; me = &cars[0]; eye_no = 0; did(4); now = NULL; zed = 10;
    if (twice) {
        pvr_list_finish(); pvr_scene_finish(); pvr_wait_ready();
        pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY); head(&h_smear); copy_of(1, .01f, 0xffffffff); pvr_list_finish(); pvr_list_begin(PVR_LIST_TR_POLY);
        head(&h_ghost); copy_of(1 + .035f * smear, .02f, (uint32_t)(150 * smear) << 24 | 0xffffff); copy_of(1 + .08f * smear, .03f, (uint32_t)(125 * smear) << 24 | 0xffffff); head(&h_bloom); copy_of(1 + .05f * smear, .04f, (uint32_t)(60 * smear) << 24 | 0xffffff);
    }
    if (overlay) overlay();
    pvr_list_finish(); did(5); pvr_scene_finish();
}

/* ------------------------------------------------------------- start */
static void header(pvr_poly_hdr_t *h, int list, pvr_ptr_t tex, int fmt, int side, int mip, int fog, int add, int gloss_) {
    pvr_poly_cxt_t c; if (!tex) pvr_poly_cxt_col(&c, list); else { pvr_poly_cxt_txr(&c, list, fmt, side, side, tex, PVR_FILTER_BILINEAR); c.txr.mipmap = mip; c.txr.env = list == PVR_LIST_OP_POLY ? PVR_TXRENV_MODULATE : PVR_TXRENV_MODULATEALPHA; }
    c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = fog ? PVR_FOG_TABLE : PVR_FOG_DISABLE; if (gloss_) c.gen.specular = PVR_SPECULAR_ENABLE;
    if (list == PVR_LIST_TR_POLY) c.depth.write = PVR_DEPTHWRITE_DISABLE;
    if (add) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; }
    pvr_poly_compile(h, &c);
}
int render_init(const uint8_t *ui) {
    pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1024 * 1024, 0, 0, 1, 3, 0 }; if (pvr_init(&p) < 0) return -1;
    pvr_set_zclip(0.000001f); holes.most = 9000; through.most = 9000; holes.at = holes.from = memalign(32, (holes.most + 1) * 32); through.at = through.from = memalign(32, (through.most + 1) * 32);
    ncache = 5000; cache = memalign(32, ncache * sizeof(TV)); fontmem = pvr_mem_malloc(512 * 256); glowmem = pvr_mem_malloc(32 * 32 * 2); envmem = pvr_mem_malloc(64 * 64 * 2); if (!holes.from || !through.from || !cache || !fontmem || !glowmem || !envmem) return -1;
    memcpy(widths, ui + 128 + 4, 192); const uint16_t *big = (const uint16_t *)(ui + 128 + 224); uint8_t *small = memalign(32, 512 * 256); if (!small) return -1;
    for (int i = 0; i < 512 * 512; i += 2) small[i / 2] = big[i] >> 12 | big[i + 1] >> 12 << 4;       /* only how much of a letter there is */
    pvr_txr_load_ex(small, fontmem, 512, 512, PVR_TXRLOAD_4BPP); free(small); pvr_set_pal_format(PVR_PAL_ARGB4444); for (int i = 0; i < 16; i++) pvr_set_pal_entry(i, i << 12 | 0xfff);
    static uint16_t b[64 * 64] __attribute__((aligned(32))); for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { float d = hypotf(x - 15.5f, y - 15.5f) / 15.5f, a = clampf(1 - d, 0, 1); b[y * 32 + x] = (uint16_t)(a * a * (3 - 2 * a) * 15.4f) << 12 | 0xfff; }
    pvr_txr_load_ex(b, glowmem, 32, 32, PVR_TXRLOAD_16BPP);
    uint32_t r = 77; for (int x = 0; x < 64; x += 4) { r = r * 1103515245 + 12345; int kind = r >> 16 & 7, high = 18 + (r >> 20 & 15); for (int i = 0; i < 4; i++) for (int y = 0; y < 64; y++) { float s = 0, k = 0; if (y > high && y < 34) { s = ((x * 7 + i + y * 3 + kind) & 3) == 0 ? .6f : .07f; k = 1; } if (kind < 3 && y > 24 && y < 29) { s = 1; k = 2 + kind; } if (y >= 34) s = .05f; if (y < high) s = .02f; b[y * 64 + x + i] = (int)(31 * s * (k == 3 ? .3f : 1)) << 11 | (int)(63 * s * (k == 2 ? .35f : .8f)) << 5 | (int)(31 * s * (k == 1 ? .5f : k == 4 ? .2f : 1)); } }
    pvr_txr_load_ex(b, envmem, 64, 64, PVR_TXRLOAD_16BPP); const int f4 = PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED;
    header(&h_flat, PVR_LIST_OP_POLY, NULL, 0, 0, 0, 0, 0, 0); header(&h_flat_tr, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, 0, 0); header(&h_mark, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 1, 0, 0); header(&h_beam, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, 1, 0);
    header(&h_font, PVR_LIST_TR_POLY, fontmem, PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_4BPP_PAL(0) | PVR_TXRFMT_TWIDDLED, 512, 0, 0, 0, 0); header(&h_glow, PVR_LIST_TR_POLY, glowmem, f4, 32, 0, 0, 0, 0); header(&h_add, PVR_LIST_TR_POLY, glowmem, f4, 32, 0, 0, 1, 0); header(&h_env, PVR_LIST_TR_POLY, envmem, PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED, 64, 0, 0, 1, 0);
    pvr_set_bg_color(.03f, .035f, .07f); pvr_fog_table_color(1, .05f, .05f, .085f); pvr_fog_table_linear(90, 420); return 0;
}
static int format_of(int kind); static int list_of(int kind);
int render_fx(const uint8_t *f, uint32_t size) {
    const uint32_t *w = (const uint32_t *)f; if (!f || size < 64 || memcmp(f, "SNF1", 4) || w[1] != 2) return -1;
    static const uint16_t sides[2] = { 256, 512 }; static const uint8_t kinds[2] = { T_THROUGH, T_LIGHT };
    for (int i = 0; i < 2; i++) { const uint32_t *r = w + 2 + 4 * i; if (r[0] != kinds[i] || r[1] != sides[i] || r[2] & 31 || r[2] > size || r[3] > size - r[2]) return -1; if (!(fxmem[i] = pvr_mem_malloc(r[3]))) return -1; pvr_txr_load(f + r[2], fxmem[i], r[3]); }
    header(&h_cover, PVR_LIST_TR_POLY, fxmem[0], format_of(T_THROUGH), 256, PVR_MIPMAP_ENABLE, 0, 0, 0); header(&h_skid, PVR_LIST_TR_POLY, fxmem[0], format_of(T_THROUGH), 256, PVR_MIPMAP_ENABLE, 1, 0, 0); header(&h_shine, PVR_LIST_TR_POLY, fxmem[1], format_of(T_LIGHT), 512, PVR_MIPMAP_ENABLE, 0, 1, 0); fx_ok = 1; return 0;
}
static int format_of(int kind) { return (kind == T_HOLES ? PVR_TXRFMT_ARGB1555 : kind == T_THROUGH ? PVR_TXRFMT_ARGB4444 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE; }
static int list_of(int kind) { return kind == T_PLAIN ? PVR_LIST_OP_POLY : kind == T_HOLES ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY; }
static uint32_t texroom;                                 /* the pictures of the greatest city: one place for all of them */
int render_room(uint32_t bytes) { if (texmem) pvr_mem_free(texmem); texroom = bytes; return (texmem = pvr_mem_malloc(bytes)) ? 0 : -1; }
void render_drop_town(void) { free(h_tex); h_tex = NULL; town = NULL; }
int render_town(uint8_t *f, int (*more)(void *to, uint32_t n)) {
    render_drop_town(); town_use(f); things = (void *)(f + town->things); cells = (void *)(f + town->cells); lists = (void *)(f + town->lists); shapes = (void *)(f + town->shapes); batches = (void *)(f + town->batches); indices = (void *)(f + town->index); verts = (void *)(f + town->verts); lights_ = (void *)(f + town->lamps); texs = (void *)(f + town->textable);
    h_tex = memalign(32, town->ntex * sizeof *h_tex); if (!h_tex || !texmem || town->texbytes > texroom || town->biggest > ncache) { printf("SN no room for the city\n"); render_drop_town(); return -1; }
    static uint8_t some[65536] __attribute__((aligned(32))); for (uint32_t at = 0; at < town->texbytes; ) { uint32_t n = town->texbytes - at < sizeof some ? town->texbytes - at : sizeof some; if (more(some, n)) { render_drop_town(); return -1; } pvr_txr_load(some, (char *)texmem + at, n); at += n; }
    for (uint32_t i = 0; i < town->ntex; i++) header(&h_tex[i], list_of(texs[i].kind), (pvr_ptr_t)((char *)texmem + texs[i].at), format_of(texs[i].kind), texs[i].side, PVR_MIPMAP_ENABLE, texs[i].kind != T_LIGHT, texs[i].kind == T_LIGHT, 0);
    float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f }; for (int i = 0; i < 96; i++) for (int k = 0; k < 2; k++) { float v = node[i * nnode / 96].p[k * 2]; lo[k] = fminf(lo[k], v); hi[k] = fmaxf(hi[k], v); }        /* as make.py does it */
    for (int k = 0; k < 2; k++) map0[k] = (lo[k] + hi[k]) / 2;
    maps = 1 / fmaxf(fmaxf(hi[0] - lo[0], hi[1] - lo[1]) / 2, 1); render_reset(); return 0;
}
static uint32_t vq_bytes(int side) { uint32_t n = 2048 + 1; for (int s = side; s > 1; s /= 2) n += (s / 2) * (s / 2); return (n + 31) & ~31; }
static int picture_of(const uint8_t *f, const CarTex *t, const uint8_t *data) {
    int at = -1; for (int i = 0; i < NTEX; i++) { if (pool[i].used && pool[i].key == t->key) { pool[i].used++; return i; } if (!pool[i].used && at < 0) at = i; }
    (void)f; if (at < 0) return 0;
    uint32_t n = vq_bytes(t->side); if (!(pool[at].mem = pvr_mem_malloc(n))) { printf("SN no room for a picture of a car\n"); return 0; }
    pvr_txr_load(data + t->at, pool[at].mem, n); pool[at].key = t->key; pool[at].used = 1; pool[at].kind = t->kind; header(&pool[at].h, list_of(t->kind), pool[at].mem, format_of(t->kind), t->side, PVR_MIPMAP_ENABLE, 1, 0, 1); return at;
}
static void drop(Model *m) { for (int i = 0; i < m->ntex; i++) if (m->tex[i] >= 0 && pool[m->tex[i]].used && !--pool[m->tex[i]].used) { pvr_mem_free(pool[m->tex[i]].mem); pool[m->tex[i]].mem = NULL; } if (m->skin) pvr_mem_free(m->skin); free(m->batch); free(m->index); free(m->vert); free(m->tex); free(m->book); memset(m, 0, sizeof *m); }
void render_drop_cars(void) { for (int i = 0; i < NCAR; i++) drop(&models[i]); for (int i = 0; i < NRACER; i++) drop(&rims[i]); }
static int check_car(const uint8_t *f, uint32_t size) {
    const CarHead *h = (const void *)f; if (size < sizeof *h || memcmp(h->magic, "SNC1", 4) || h->size > size || h->nmesh > 600 || h->ntex > 80 || h->skin + h->nskin > h->ntex) return -1;
    if (h->meshes > size || h->nmesh * sizeof(MeshRec) > size - h->meshes || h->batches > size || h->nbatch * sizeof(BatchRec) > size - h->batches || h->index > size || h->nindex * 2 > size - h->index || h->textable > size || h->ntex * sizeof(CarTex) > size - h->textable || h->verts > h->textable || h->texdata > size || h->num + sizeof(CarNum) > size + 260) return -1;
    const MeshRec *m = (const void *)(f + h->meshes); const BatchRec *b = (const void *)(f + h->batches); const CarTex *t = (const void *)(f + h->textable); const uint32_t nv = (h->textable - h->verts) / sizeof(CarVert);
    for (uint32_t i = 0; i < h->nmesh; i++) if (m[i].vert > nv || m[i].nvert > nv - m[i].vert || m[i].batch > h->nbatch || m[i].nbatch > h->nbatch - m[i].batch) return -1;
    for (uint32_t i = 0; i < h->nbatch; i++) if ((b[i].tex != PAINT && b[i].tex >= h->ntex) || b[i].index > h->nindex || b[i].n > h->nindex - b[i].index) return -1;
    for (uint32_t i = 0; i < h->ntex; i++) if (t[i].side < 8 || t[i].side > 512 || t[i].side & (t[i].side - 1) || t[i].kind > 3 || t[i].at > size - h->texdata || vq_bytes(t[i].side) > size - h->texdata - t[i].at) return -1;
    return 0;
}
static const MeshRec *find_mesh(const CarHead *h, int part, int kit, int lod) { const MeshRec *m = (const void *)((const char *)h + h->meshes), *best = NULL; for (uint32_t i = 0; i < h->nmesh; i++, m++) if (m->part == part && m->kit == kit && (!best || abs(m->lod - lod) < abs(best->lod - lod))) best = m; return best; }
static int gather(Model *m, const uint8_t *f, const MeshRec *const (*pick)[13], const int *np, int lods) {
    const CarHead *h = (const void *)f; const BatchRec *b = (const void *)(f + h->batches); const uint16_t *x = (const void *)(f + h->index); const CarVert *v = (const void *)(f + h->verts); const CarTex *t = (const void *)(f + h->textable); int nb = 0, ni = 0, nv = 0, at = 0, ix = 0, vx = 0;
    for (int l = 0; l < lods; l++) for (int k = 0; k < np[l]; k++) { const MeshRec *q = pick[l][k]; nb += q->nbatch; nv += q->nvert; for (int i = 0; i < q->nbatch; i++) ni += b[q->batch + i].n; }
    m->batch = malloc(nb * sizeof *b); m->index = malloc(ni * 2); m->vert = malloc(nv * sizeof *v); m->tex = malloc(h->ntex * sizeof(int)); if (!m->batch || !m->index || !m->vert || !m->tex) { drop(m); return -1; }
    m->ntex = h->ntex; for (uint32_t i = 0; i < h->ntex; i++) m->tex[i] = -1;
    for (int l = 0; l < lods; l++) { m->npiece[l] = np[l]; for (int k = 0; k < np[l]; k++) {
        const MeshRec *q = pick[l][k]; m->piece[l][k] = (Piece){ at, q->nbatch, q->nvert, q->part, vx }; memcpy(m->vert + vx, v + q->vert, q->nvert * sizeof *v); vx += q->nvert;
        for (int i = 0; i < q->nbatch; i++) { BatchRec w = b[q->batch + i]; memcpy(m->index + ix, x + w.index, w.n * 2); w.index = ix; ix += w.n; m->batch[at++] = w; if (w.tex != PAINT && m->tex[w.tex] < 0) m->tex[w.tex] = picture_of(f, &t[w.tex], f + h->texdata); }
    } }
    m->lods = lods; return 0;
}
static void measure(Model *m, const Piece *p) {          /* how large the wheel is that this piece shows */
    float r = .01f, lo = 0, hi = 0; const CarVert *v = m->vert + p->vert; for (int i = 0; i < p->nvert; i++, v++) { r = fmaxf(r, fabsf((float)v->p[1])); lo = fminf(lo, v->p[0]); hi = fmaxf(hi, v->p[0]); }
    m->wr = r / 4096; m->wx[0] = lo / 4096; m->wx[1] = fmaxf(hi, lo + 40) / 4096;
}
static uint16_t mixed(uint16_t w, const float a[3], const float s[3]) { float p = (w >> 11) / 31.0f, q = (w >> 5 & 63) / 63.0f, d = (w & 31) / 31.0f; int c[3]; for (int k = 0; k < 3; k++) c[k] = (int)(clampf(p * a[k] + q * s[k] + d, 0, 1) * (k == 1 ? 63 : 31) + .5f); return c[0] << 11 | c[1] << 5 | c[2]; }
static int skin_from(Model *m, int slot, const uint8_t *f, int which, const Build *b) {
    const CarHead *h = (const void *)f; const CarTex *t = (const CarTex *)(f + h->textable) + h->skin + (h->nskin ? which % h->nskin : 0); const uint8_t *data = f + h->texdata + t->at; uint32_t n = vq_bytes(t->side);
    if (!m->skin && !(m->skin = pvr_mem_malloc(n))) return -1;
    pvr_txr_load(data, m->skin, n); if (b) {              /* the book of patterns takes the colours of the paint */
        static uint16_t book[1024] __attribute__((aligned(32))); const uint16_t *w = (const uint16_t *)data; float p[3], s[3]; for (int k = 0; k < 3; k++) { p[k] = (b->paint >> (16 - 8 * k) & 255) / 255.0f; s[k] = (b->stripe >> (16 - 8 * k) & 255) / 255.0f; } for (int i = 0; i < 1024; i++) book[i] = mixed(w[i], p, s); pvr_txr_load(book, m->skin, 2048);
    }
    header(&h_skin[slot], PVR_LIST_OP_POLY, m->skin, format_of(T_PLAIN), t->side, PVR_MIPMAP_ENABLE, 1, 0, 1); return 0;
}
void render_paint(int slot, const uint8_t *f, const Build *b) { if (models[slot].ok) skin_from(&models[slot], slot, f, b->vinyl, b); }
int render_car(int slot, const uint8_t *f, uint32_t size, const Build *b) {
    Model *m = &models[slot]; drop(m); if (check_car(f, size)) return -1;
    const CarHead *h = (const void *)f; const MeshRec *pick[4][13]; int np[4] = { 0 }; const int wide = b->kit >= WIDEKIT;
    static const uint8_t order[] = { PART_BODY, PART_BASE, PART_FRONT, PART_REAR, PART_SKIRT, PART_HOOD, PART_ROOF, PART_TRUNK, PART_SPOILER, PART_HEAD, PART_TAIL };
    for (int l = 0; l < 3; l++) for (unsigned i = 0; i < sizeof order; i++) {
        int p = order[i], kit = p == PART_BODY ? wide ? b->kit : 0 : p == PART_FRONT || p == PART_REAR || p == PART_SKIRT ? b->kit : p == PART_HOOD ? b->hood : p == PART_SPOILER ? b->spoiler : p == PART_ROOF ? b->roof : 0; if (wide && (p == PART_FRONT || p == PART_REAR || p == PART_SKIRT)) continue;
        const MeshRec *q = find_mesh(h, p, kit, l); if (!q && kit) q = find_mesh(h, p, 0, l); if (q) pick[l][np[l]++] = q;
    }
    const MeshRec *far = find_mesh(h, PART_BODY, wide ? b->kit : 0, 3); if (far && far->lod == 3) pick[3][np[3]++] = far;
    if (gather(m, f, pick, np, 3 + np[3])) return -1;
    memcpy(m->lights, f + h->lights, sizeof m->lights); if (skin_from(m, slot, f, b->vinyl, b)) { drop(m); return -1; } m->ok = 1; return 0;
}
int render_civil(int slot, const uint8_t *f, uint32_t size, int skin) {
    Model *m = &models[slot]; drop(m); if (check_car(f, size)) return -1;
    const CarHead *h = (const void *)f; const MeshRec *pick[3][13]; int np[3] = { 0 }; for (int l = 0; l < 3; l++) { const MeshRec *q = find_mesh(h, PART_BODY, 0, l), *w = find_mesh(h, PART_WHEEL, 0, l); if (!q || !w) return -1; pick[l][0] = q; pick[l][1] = w; np[l] = 2; }
    if (gather(m, f, pick, np, 3)) return -1;
    measure(m, &m->piece[0][1]); for (int l = 0; l < 3; l++) m->npiece[l] = 1;        /* the wheel is taken by itself */
    memcpy(m->lights, f + h->lights, sizeof m->lights); if (skin_from(m, slot, f, skin, NULL)) { drop(m); return -1; } m->ok = 1; return 0;
}
int render_rim(int slot, const uint8_t *f, uint32_t size) {
    Model *m = &rims[slot]; drop(m); if (check_car(f, size)) return -1;
    const MeshRec *pick[3][13]; int np[3] = { 0 }; for (int l = 0; l < 3; l++) { const MeshRec *q = find_mesh((const void *)f, PART_WHEEL, 0, l); if (!q) return -1; pick[l][0] = q; np[l] = 1; }
    if (gather(m, f, pick, np, 3)) return -1;
    measure(m, &m->piece[0][0]); m->ok = 1; return 0;
}
