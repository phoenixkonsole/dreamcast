/* Drawing with the PowerVR2 in a comic style: flat colours, light in three hard steps from a
   ramp texture, and ink outlines from a slightly larger, inside-out copy of every shape. */
#include <kos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "render.h"
#define KK_TABLES
#include "assets.h"

#define NEARZ 0.4f
#define FAR 520.0f
#define INKC 0xff1a1628
int stat_quads;

typedef struct { float p[4][3], uv[4][2]; uint32_t c[4]; } Quad;
typedef struct { Quad *q; int start[NTEX + 2]; float cx, cz; } Chunk;      /* the last group: ink hulls */
#define T_INK NTEX
static Chunk chunks[GRID + 1][GRID + 1];
static pvr_ptr_t vram[NTEX];
static pvr_poly_hdr_t h_tex[NTEX], h_ink, h_flat, h_car, h_sky, h_tree, h_cloud, h_fx, h_font, h_trans;
static matrix_t view __attribute__((aligned(32)));
static float F, camr[3], camu[3], camf[3];

/* ------------------------------------------------------------ output */
static inline void vert(uint32_t flags, float x, float y, float z, float u, float v, uint32_t c) {
    pvr_vertex_t *o = pvr_dr_target();
    o->flags = flags; o->x = x; o->y = y; o->z = z; o->u = u; o->v = v; o->argb = c; o->oargb = 0;
    pvr_dr_commit(o);
}
static void head(const pvr_poly_hdr_t *h) { pvr_prim(h, sizeof *h); }

typedef struct { float x, y, w, u, v; uint32_t c; } TV;                     /* x and y still times w */
static inline void out(uint32_t f, const TV *t) { float z = 1.0f / t->w; vert(f, t->x * z, t->y * z, z, t->u, t->v, t->c); }

static uint32_t mixc(uint32_t a, uint32_t b, float t) {
    uint32_t r = 0;
    for (int s = 0; s < 32; s += 8) r |= (uint32_t)(((a >> s) & 255) + ((float)((b >> s) & 255) - (float)((a >> s) & 255)) * t) << s;
    return r;
}
static void clipped(const TV *t) {
    TV o[6]; int n = 0;
    for (int i = 0; i < 4; i++) {
        const TV *a = &t[i], *b = &t[(i + 1) & 3];
        if (a->w >= NEARZ) o[n++] = *a;
        if ((a->w >= NEARZ) != (b->w >= NEARZ)) {
            float k = (NEARZ - a->w) / (b->w - a->w);
            o[n++] = (TV){ a->x + (b->x - a->x) * k, a->y + (b->y - a->y) * k, NEARZ, a->u + (b->u - a->u) * k, a->v + (b->v - a->v) * k, mixc(a->c, b->c, k) };
        }
    }
    for (int i = 2; i < n; i++) { out(PVR_CMD_VERTEX, &o[0]); out(PVR_CMD_VERTEX, &o[i - 1]); out(PVR_CMD_VERTEX_EOL, &o[i]); }
}
static inline void quad(const TV *t) {
    if (t[0].x < 0 && t[1].x < 0 && t[2].x < 0 && t[3].x < 0) return;
    if (t[0].y < 0 && t[1].y < 0 && t[2].y < 0 && t[3].y < 0) return;
    if (t[0].x > 640 * t[0].w && t[1].x > 640 * t[1].w && t[2].x > 640 * t[2].w && t[3].x > 640 * t[3].w) return;
    if (t[0].y > 480 * t[0].w && t[1].y > 480 * t[1].w && t[2].y > 480 * t[2].w && t[3].y > 480 * t[3].w) return;
    int in = (t[0].w >= NEARZ) + (t[1].w >= NEARZ) + (t[2].w >= NEARZ) + (t[3].w >= NEARZ);
    if (!in) return;
    stat_quads++;
    if (in < 4) { clipped(t); return; }
    out(PVR_CMD_VERTEX, &t[0]); out(PVR_CMD_VERTEX, &t[1]); out(PVR_CMD_VERTEX, &t[3]); out(PVR_CMD_VERTEX_EOL, &t[2]);
}
/* XMTRX: view or view * model */
static inline void project(float x, float y, float z, TV *t) {
    float w = 1;
    mat_trans_nodiv(x, y, z, w);
    (void)z;
    t->x = x; t->y = y; t->w = w;
}

/* ------------------------------------------------------ city geometry */
static Quad *build; static uint8_t *btex; static int nbuild, maxbuild;
static void add(int tex, const float p[4][3], const float uv[4][2], uint32_t c) {
    if (nbuild >= maxbuild) return;
    Quad *q = &build[nbuild]; btex[nbuild++] = tex;
    memcpy(q->p, p, sizeof q->p); memcpy(q->uv, uv, sizeof q->uv);
    for (int i = 0; i < 4; i++) q->c[i] = c;
}
static uint32_t mul(uint32_t a, uint32_t b) {
    return 0xff000000 | (((a >> 16 & 255) * (b >> 16 & 255) / 255) << 16) | (((a >> 8 & 255) * (b >> 8 & 255) / 255) << 8) | ((a & 255) * (b & 255) / 255);
}
/* seen from above; corners in the order west-south, west-north, east-north, east-south */
static void floor4(int tex, float x0, float z0, float x1, float z1, float a, float b, float c, float d, float su, float sv, int turn, uint32_t col) {
    float p[4][3] = { { x0, a, z0 }, { x0, b, z1 }, { x1, c, z1 }, { x1, d, z0 } }, uv[4][2];
    float U = su ? (x1 - x0) / su : 1, V = sv ? (z1 - z0) / sv : 1;
    if (turn) { float t[4][2] = { { 0, 0 }, { U, 0 }, { U, V }, { 0, V } }; memcpy(uv, t, sizeof uv); }
    else { float t[4][2] = { { 0, V }, { 0, 0 }, { U, 0 }, { U, V } }; memcpy(uv, t, sizeof uv); }
    add(tex, p, uv, col);
}
/* sides 0..3 = south, east, north, west; seen from outside */
static const uint32_t sidelight[4] = { 0xffffffff, 0xffe4dcf0, 0xffa098cc, 0xffbcb4dc };
static void wall(int tex, const Box *b, int side, float y0, float y1, float tu, float tv, uint32_t c, float grow) {
    float x0 = b->x0 - grow, x1 = b->x1 + grow, z0 = b->z0 - grow, z1 = b->z1 + grow;
    float ax = side == 0 || side == 3 ? x0 : x1, az = side < 2 ? z0 : z1, bx = side < 2 ? x1 : x0, bz = side == 0 || side == 3 ? z0 : z1;
    float len = fabsf(bx - ax) + fabsf(bz - az), n = tu ? floorf(len / tu + 0.5f) : 1, v = tv ? (y1 - y0) / tv : 1;
    if (n < 1) n = 1;
    float p[4][3] = { { ax, y0, az }, { ax, y1, az }, { bx, y1, bz }, { bx, y0, bz } }, uv[4][2] = { { 0, v }, { 0, 0 }, { n, 0 }, { n, v } };
    add(tex, p, uv, tex == T_INK ? INKC : mul(c, sidelight[side]));
}
static void building(const Box *b, int variant) {
    static const uint8_t tx[] = { T_GLASS, T_OFFICE, T_BRICK, T_PLASTER, T_SHED, T_SHED };
    int kind = b->kind, shop = kind <= B_PLASTER;
    float hi = fmaxf(fmaxf(ground(b->x0, b->z0), ground(b->x1, b->z0)), fmaxf(ground(b->x0, b->z1), ground(b->x1, b->z1)));
    float y = shop ? hi + 5 : b->y0;
    for (int s = 0; s < 4; s++) {
        if (shop) {
            if (hi - b->y0 > 0.05f) wall(T_SHED, b, s, b->y0, hi, 16, 0, 0xff706888, 0);
            wall(T_SHOP, b, s, hi, y, 32, 0, 0xffffffff, 0);
        }
        wall(tx[kind], b, s, y, b->y1, kind == B_CONTAINER ? 8 : 16, 16, kind == B_GLASS ? mixc(b->tint, 0xffffffff, 0.75f) : b->tint, 0);
        wall(T_INK, b, s, b->y0, b->y1 + 0.35f, 0, 0, INKC, kind == B_CONTAINER ? 0.12f : 0.35f);
    }
    floor4(T_ROOF, b->x0, b->z0, b->x1, b->z1, b->y1, b->y1, b->y1, b->y1, 16, 16, 0, kind >= B_SHED ? b->tint : 0xffffffff);
    float o = 0.35f, t = b->y1 + 0.35f;
    floor4(T_INK, b->x0 - o, b->z0 - o, b->x1 + o, b->z1 + o, t, t, t, t, 0, 0, 0, INKC);
    if (kind <= B_OFFICE && variant % 4 == 0) {
        Box s = *b; float m = (b->x0 + b->x1) / 2; s.x0 = m - 11; s.x1 = m + 11;
        wall(T_SIGN, &s, 0, hi + 9, hi + 20, 0, 0, 0xffffffff, 0.25f);
        s = *b; m = (b->z0 + b->z1) / 2; s.z0 = m - 11; s.z1 = m + 11;
        wall(T_SIGN, &s, variant & 4 ? 1 : 3, hi + 9, hi + 20, 0, 0, 0xffffffff, 0.25f);
    }
}
static void ramp(const Ramp *r) {
    float hl = r->l / 2, hw = r->w / 2, e = 0.01f, P[6][3];
    for (int i = 0; i < 6; i++) {                                       /* three rows of two */
        float a = (i / 2 - 1) * hl, s = (i & 1) ? hw : -hw, sx = r->alongx ? a : s, sz = r->alongx ? s : a;
        P[i][0] = r->x + sx; P[i][2] = r->z + sz;
        P[i][1] = ground(r->x + sx * (1 - e), r->z + sz * (1 - e));
    }
    static const float uv[4][2] = { { 0, 0 }, { 0, 3 }, { 1, 3 }, { 1, 0 } };
#define RQ(a, b, c, d, col) do { float p[4][3]; memcpy(p[0], P[a], 12); memcpy(p[1], P[b], 12); memcpy(p[2], P[c], 12); memcpy(p[3], P[d], 12); \
        if (r->alongx) { float t[3]; memcpy(t, p[1], 12); memcpy(p[1], p[3], 12); memcpy(p[3], t, 12); } add(T_SHED, p, uv, col); } while (0)
    RQ(0, 2, 3, 1, 0xffffc828); RQ(2, 4, 5, 3, 0xffe89820);
    RQ(0, 4, 2, 2, 0xffc06818); RQ(1, 3, 3, 5, 0xffc06818);
}
static void quay(float x0, float z0, float x1, float z1, float y, int side) {     /* the wall towards the sea */
    Box b = { x0, z0, x1, z1, 0, 0, 0, 0 };
    wall(T_SHED, &b, side, y, y + 1, 8, 1, 0xffff7840, 0);
    wall(T_SHED, &b, (side + 2) & 3, -1, y + 1, 8, 4, 0xffa090a8, 0);
    floor4(T_WALK, x0, z0, x1, z1, y + 1, y + 1, y + 1, y + 1, 4, 4, 0, 0xffffffff);
}

static void make_chunk(int i, int j) {
    float x = i * CELL, z = j * CELL, h = hmap[i][j], r = HROAD;
    nbuild = 0;
    floor4(T_CROSS, x - r, z - r, x + r, z + r, h, h, h, h, 0, 0, 0, 0xffffffff);
    if (i < GRID) floor4(T_ROAD, x + r, z - r, x + CELL - r, z + r, h, h, hmap[i + 1][j], hmap[i + 1][j], ROADW, 0, 1, 0xffffffff);
    if (j < GRID) floor4(T_ROAD, x - r, z + r, x + r, z + CELL - r, h, hmap[i][j + 1], hmap[i][j + 1], h, 0, ROADW, 0, 0xffffffff);
    float e = 1.5f, L = CELL;
    if (i == 0 && j < GRID) quay(x - r - 2 * e, z - r - e, x - r, z - r - e + L + (j == GRID - 1 ? 2 * r + 2 * e : 0), h, 1);
    if (i == GRID && j < GRID) quay(x + r, z - r - e, x + r + 2 * e, z - r - e + L + (j == GRID - 1 ? 2 * r + 2 * e : 0), h, 3);
    if (j == 0 && i < GRID) quay(x - r - e, z - r - 2 * e, x - r - e + L + (i == GRID - 1 ? 2 * r + 2 * e : 0), z - r, h, 2);
    if (j == GRID && i < GRID) quay(x - r - e, z + r, x - r - e + L + (i == GRID - 1 ? 2 * r + 2 * e : 0), z + r + 2 * e, h, 0);
    if (i < GRID && j < GRID) {
        const Cell *c = &city[i][j];
        float a = hmap[i][j], b = hmap[i][j + 1], d = hmap[i + 1][j + 1], f = hmap[i + 1][j], w = CELL - ROADW;
        int n = a == b && b == d && d == f ? 1 : 4, tex = c->district == D_PARK ? T_GRASS : T_WALK;
#define BL(u, v) ((a + (f - a) * (u)) * (1 - (v)) + (b + (d - b) * (u)) * (v))
        for (int p = 0; p < n; p++) for (int q = 0; q < n; q++) {
            float u0 = (float)p / n, u1 = (p + 1.0f) / n, v0 = (float)q / n, v1 = (q + 1.0f) / n;
            floor4(tex, x + r + w * u0, z + r + w * v0, x + r + w * u1, z + r + w * v1, BL(u0, v0), BL(u0, v1), BL(u1, v1), BL(u1, v0),
                   tex == T_GRASS ? 11 : 8.25f, tex == T_GRASS ? 11 : 8.25f, 0, c->district == D_HARBOUR ? 0xffb8b4c8 : 0xffffffff);
        }
        for (int k = 0; k < c->nbox; k++) building(&c->box[k], i * 5 + j * 3 + k);
        for (int k = 0; k < c->nramp; k++) ramp(&c->ramp[k]);
    }
    Chunk *k = &chunks[i][j];
    k->q = memalign(32, nbuild * sizeof(Quad)); k->cx = x + CELL / 2 - r; k->cz = z + CELL / 2 - r;
    int n = 0;
    for (int t = 0; t <= NTEX; t++) { k->start[t] = n; for (int q = 0; q < nbuild; q++) if (btex[q] == t) k->q[n++] = build[q]; }
    k->start[NTEX + 1] = n;
}

/* --------------------------------------------------------------- cars */
enum { C_PAINT, C_GLASS, C_DARK, C_LIGHT, C_TAIL, C_RIM, C_TRIM, NMAT };
typedef struct { float p[3], n[3]; } MV;
typedef struct { uint8_t v[4], mat; } MQ;
typedef struct { int nv, nq; MV v[176]; MQ q[176]; } Mesh;
static Mesh model[NMODEL], wheel, cube;
static float wheelpos[NMODEL][3];      /* half track, front, rear */

static void mq(Mesh *m, int a, int b, int c, int d, int mat) {
    MQ *q = &m->q[m->nq++]; q->v[0] = a; q->v[1] = b; q->v[2] = c; q->v[3] = d; q->mat = mat;
}
static int mv(Mesh *m, float x, float y, float z) { m->v[m->nv] = (MV){ { x, y, z }, { 0, 0, 0 } }; return m->nv++; }
static void panel(Mesh *m, float x0, float y0, float x1, float y1, float z, int mat) {      /* facing +z or -z by its sign */
    int a = m->nv;
    if (z > 0) { float t = x0; x0 = x1; x1 = t; }
    mv(m, x0, y0, z); mv(m, x0, y1, z); mv(m, x1, y1, z); mv(m, x1, y0, z);
    mq(m, a, a + 1, a + 2, a + 3, mat);
}
static void normals(Mesh *m) {
    for (int i = 0; i < m->nq; i++) {
        MQ *q = &m->q[i]; float *a = m->v[q->v[0]].p, *b = m->v[q->v[1]].p, *c = m->v[q->v[2]].p, *d = m->v[q->v[3]].p, u[3], w[3], n[3];
        for (int k = 0; k < 3; k++) { u[k] = c[k] - a[k]; w[k] = d[k] - b[k]; }
        /* left-handed, clockwise from outside */
        n[0] = u[1] * w[2] - u[2] * w[1]; n[1] = u[2] * w[0] - u[0] * w[2]; n[2] = u[0] * w[1] - u[1] * w[0];
        float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-6f;
        for (int e = 0; e < 4; e++) for (int k = 0; k < 3; k++) m->v[q->v[e]].n[k] += n[k] / l;
    }
    for (int i = 0; i < m->nv; i++) {
        float *n = m->v[i].n, l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-6f;
        for (int k = 0; k < 3; k++) n[k] /= l;
    }
}
/* a body from cross sections, rear to front: z, half width, bottom, belt, top, half width of the top */
static void loft(Mesh *m, const float (*s)[6], int n, int glass) {
    int base = m->nv;
    for (int i = 0; i < n; i++) {
        float z = s[i][0], w = s[i][1], b = s[i][2], h = s[i][3], t = s[i][4], r = s[i][5], mid = b + (h - b) * 0.45f;
        mv(m, -w * 0.94f, b, z); mv(m, -w, mid, z); mv(m, -w * 0.95f, h, z); mv(m, -r, t, z);
        mv(m, r, t, z); mv(m, w * 0.95f, h, z); mv(m, w, mid, z); mv(m, w * 0.94f, b, z);
    }
    for (int i = 0; i + 1 < n; i++) {
        int a = base + i * 8, b = a + 8, ca = s[i][4] - s[i][3] > 0.3f, cb = s[i + 1][4] - s[i + 1][3] > 0.3f;
        for (int e = 0; e < 7; e++) {
            int mat = C_PAINT;
            if (glass && (e == 2 || e == 4) && (ca || cb)) mat = C_GLASS;
            if (glass && e == 3 && ca != cb) mat = C_GLASS;
            if (e == 0 || e == 6) mat = C_TRIM;
            mq(m, b + e, b + e + 1, a + e + 1, a + e, mat);
        }
    }
    int f = base + (n - 1) * 8, r = base;
    for (int e = 0; e < 3; e++) {
        mq(m, f + 7 - e, f + 6 - e, f + 1 + e, f + e, e ? C_PAINT : C_TRIM);
        mq(m, r + e, r + 1 + e, r + 6 - e, r + 7 - e, e ? C_PAINT : C_TRIM);
    }
}
static void lights(Mesh *m, float w, float front, float rear, float yf, float yr) {
    for (int s = -1; s <= 1; s += 2) {
        float a = s * w * 0.88f, b = s * w * 0.45f, lo = fminf(a, b), hi = fmaxf(a, b);
        panel(m, lo, yf, hi, yf + 0.15f, front + 0.03f, C_LIGHT); panel(m, lo, yr, hi, yr + 0.15f, rear - 0.03f, C_TAIL);
    }
}
static void make_models(void) {
    static const float coupe[][6] = { { -2.1f, .8f, .42f, .82f, .92f, .7f }, { -1.75f, .92f, .24f, .86f, .96f, .74f }, { -.75f, .95f, .2f, .84f, 1.24f, .6f },
        { .05f, .94f, .2f, .82f, 1.27f, .6f }, { .85f, .92f, .2f, .78f, .86f, .72f }, { 1.75f, .88f, .22f, .62f, .7f, .66f }, { 2.1f, .7f, .32f, .52f, .56f, .52f } };
    static const float muscle[][6] = { { -2.35f, .86f, .42f, .86f, .96f, .78f }, { -1.95f, .98f, .28f, .92f, 1.0f, .82f }, { -1.0f, 1.0f, .24f, .92f, 1.38f, .68f },
        { -.1f, 1.0f, .24f, .9f, 1.4f, .68f }, { .5f, .98f, .24f, .9f, .99f, .8f }, { 2.0f, .96f, .26f, .84f, .94f, .8f }, { 2.4f, .84f, .36f, .74f, .8f, .72f } };
    static const float wedge[][6] = { { -2.05f, .9f, .4f, .84f, .98f, .84f }, { -1.6f, 1.0f, .2f, .9f, 1.02f, .82f }, { -.5f, 1.0f, .16f, .78f, 1.14f, .56f },
        { .2f, .98f, .16f, .72f, 1.12f, .54f }, { 1.15f, .96f, .16f, .6f, .68f, .7f }, { 1.9f, .92f, .18f, .44f, .5f, .74f }, { 2.2f, .8f, .22f, .34f, .38f, .7f } };
    static const float hatch[][6] = { { -1.9f, .82f, .38f, .86f, .96f, .76f }, { -1.6f, .88f, .24f, .9f, 1.44f, .64f }, { -.6f, .9f, .22f, .88f, 1.52f, .66f },
        { .35f, .9f, .22f, .86f, 1.46f, .64f }, { 1.05f, .88f, .22f, .84f, .92f, .72f }, { 1.7f, .84f, .24f, .72f, .78f, .68f }, { 1.95f, .72f, .34f, .6f, .64f, .6f } };
    static const float van[][6] = { { -2.4f, .94f, .34f, 1.1f, 1.98f, .82f }, { -.4f, .96f, .28f, 1.1f, 2.06f, .84f }, { .9f, .96f, .28f, 1.08f, 2.0f, .82f },
        { 1.6f, .95f, .28f, 1.0f, 1.12f, .84f }, { 2.25f, .9f, .32f, .84f, .92f, .8f }, { 2.4f, .8f, .4f, .74f, .8f, .72f } };
    static const float cab[][6] = { { 1.7f, 1.12f, .5f, 1.5f, 2.6f, 1.02f }, { 2.9f, 1.12f, .45f, 1.5f, 2.6f, 1.02f }, { 3.45f, 1.1f, .45f, 1.45f, 1.56f, 1.02f }, { 3.6f, 1.0f, .5f, 1.3f, 1.4f, .95f } };
    static const float load[][6] = { { -3.6f, 1.18f, .75f, 3.2f, 3.3f, 1.12f }, { 1.5f, 1.18f, .75f, 3.2f, 3.3f, 1.12f } };
#define LOFT(k, a, g) loft(&model[k], a, sizeof a / sizeof a[0], g)
    LOFT(M_COUPE, coupe, 1); LOFT(M_MUSCLE, muscle, 1); LOFT(M_WEDGE, wedge, 1); LOFT(M_HATCH, hatch, 1); LOFT(M_VAN, van, 1); LOFT(M_TRUCK, cab, 1); LOFT(M_TRUCK, load, 0);
    lights(&model[M_COUPE], .7f, 2.1f, -2.1f, .37f, .62f); lights(&model[M_MUSCLE], .84f, 2.4f, -2.35f, .54f, .66f); lights(&model[M_WEDGE], .8f, 2.2f, -2.05f, .2f, .64f);
    lights(&model[M_HATCH], .72f, 1.95f, -1.9f, .44f, .66f); lights(&model[M_VAN], .8f, 2.4f, -2.4f, .58f, .8f); lights(&model[M_TRUCK], 1.0f, 3.6f, -3.6f, .8f, .55f);
    /* wings */
    static const float wing[][6] = { { -2.15f, .86f, 1.16f, 1.19f, 1.22f, .8f }, { -1.8f, .86f, 1.14f, 1.17f, 1.2f, .8f } };
    LOFT(M_COUPE, wing, 0); LOFT(M_WEDGE, wing, 0);
    static const float wp[NMODEL][3] = { { .84f, 1.3f, -1.3f }, { .9f, 1.45f, -1.4f }, { .9f, 1.35f, -1.25f }, { .8f, 1.25f, -1.2f }, { .86f, 1.5f, -1.5f }, { 1.0f, 2.6f, -2.3f } };
    memcpy(wheelpos, wp, sizeof wp);
    for (int i = 0; i < NMODEL; i++) normals(&model[i]);
    /* wheel: 8 corners, axis along x, the visible side at +x */
    for (int s = 0; s < 2; s++) for (int k = 0; k < 8; k++) mv(&wheel, s ? 0.12f : -0.12f, 0.34f * cosf(k * PI / 4), 0.34f * sinf(k * PI / 4));
    for (int k = 0; k < 8; k++) { int l = (k + 1) & 7; mq(&wheel, k, 8 + k, 8 + l, l, C_DARK); }
    for (int k = 0; k < 3; k++) mq(&wheel, 8 + 0, 8 + 2 * k + 1, 8 + 2 * k + 2, 8 + ((2 * k + 3) & 7), C_DARK);
    int b = wheel.nv;
    for (int k = 0; k < 4; k++) mv(&wheel, 0.14f, 0.21f * cosf(k * PI / 2), 0.21f * sinf(k * PI / 2));
    mq(&wheel, b, b + 1, b + 2, b + 3, C_RIM);
    normals(&wheel);
    static const float cb[][6] = { { -.7f, .7f, 0, 1.3f, 1.4f, .7f }, { .7f, .7f, 0, 1.3f, 1.4f, .7f } };
    loft(&cube, cb, 2, 0); normals(&cube);
}

static const float sun[3] = { 0.42f, 0.74f, -0.52f };
typedef struct { float m[3][3], o[3]; } Frame;                              /* columns: right, up, forward */
static void use(const Frame *f, float light[3]) {
    static matrix_t m __attribute__((aligned(32)));
    for (int c = 0; c < 3; c++) for (int r = 0; r < 4; r++)
        m[c][r] = view[0][r] * f->m[c][0] + view[1][r] * f->m[c][1] + view[2][r] * f->m[c][2];
    for (int r = 0; r < 4; r++) m[3][r] = view[0][r] * f->o[0] + view[1][r] * f->o[1] + view[2][r] * f->o[2] + view[3][r];
    mat_load(&m);
    for (int c = 0; c < 3; c++) light[c] = f->m[c][0] * sun[0] + f->m[c][1] * sun[1] + f->m[c][2] * sun[2];
}
static float crumple(int i, int k, float d) { return d > 0 ? ((float)((i * 73 + k * 151) % 17) / 16 - 0.5f) * 0.42f * d : 0; }
static void draw_mesh(const Mesh *m, const Frame *f, const uint32_t *pal, float damage, int ink) {
    TV t[176], q[4]; float l[3];
    use(f, l);
    float line = 0;
    if (ink) {
        float d = (f->o[0] - g.cam[0]) * camf[0] + (f->o[1] - g.cam[1]) * camf[1] + (f->o[2] - g.cam[2]) * camf[2];
        line = clampf(0.018f + d * 0.0030f, 0.02f, 0.22f);
    }
    for (int i = 0; i < m->nv; i++) {
        const MV *v = &m->v[i];
        project(v->p[0] + v->n[0] * line + crumple(i, 0, damage), v->p[1] + v->n[1] * line + crumple(i, 1, damage) * (v->p[1] > 0.4f),
                v->p[2] + v->n[2] * line + crumple(i, 2, damage), &t[i]);
        t[i].u = clampf(0.5f + 0.5f * (v->n[0] * l[0] + v->n[1] * l[1] + v->n[2] * l[2]), 0.02f, 0.9f); t[i].v = 0.5f;
    }
    for (int i = 0; i < m->nq; i++) {
        const MQ *s = &m->q[i];
        if (ink && s->mat >= C_LIGHT && s->mat <= C_TAIL) continue;
        for (int k = 0; k < 4; k++) { q[k] = t[s->v[k]]; q[k].c = ink ? INKC : pal[s->mat]; if (s->mat == C_LIGHT || s->mat == C_TAIL) q[k].u = 0.98f; }
        if (q[0].w < NEARZ || q[1].w < NEARZ || q[2].w < NEARZ || q[3].w < NEARZ) continue;
        quad(q);
    }
}
static void car_frame(const Car *c, Frame *f) {
    float s = sinf(c->yaw), k = cosf(c->yaw), sp = sinf(c->pitch), cp = cosf(c->pitch), sr = sinf(c->roll), cr = cosf(c->roll);
    float fw[3] = { s * cp, sp, k * cp }, r0[3] = { k, 0, -s }, u0[3] = { -s * sp, cp, -k * sp };
    for (int i = 0; i < 3; i++) { f->m[0][i] = r0[i] * cr + u0[i] * sr; f->m[1][i] = u0[i] * cr - r0[i] * sr; f->m[2][i] = fw[i]; }
    f->o[0] = c->x; f->o[1] = c->y; f->o[2] = c->z;
    if (c->wreck > 0) for (int i = 0; i < 3; i++) f->o[i] += (i == 1 ? 0.55f : 0) - f->m[1][i] * 0.55f;     /* tumbles around its middle */
}
static int visible(float x, float z, float r, float far) {
    float dx = x - g.cam[0], dz = z - g.cam[2], d = dx * camf[0] + dz * camf[2], s = dx * camr[0] + dz * camr[2];
    return d > -r && d < far + r && fabsf(s) < (d > 0 ? d : 0) * (330 / F) + r * 1.5f;
}
static void draw_cars(int ink) {
    for (int i = 0; i < NCAR; i++) {
        const Car *c = &cars[i];
        if (!c->kind || !visible(c->x, c->z, 5, 330)) continue;
        if (c->safe > 0 && c->kind == K_PLAYER && ((int)(c->safe * 12) & 1)) continue;
        float d = hypotf(c->x - g.cam[0], c->z - g.cam[2]);
        uint32_t pal[NMAT] = { c->color, 0xff485c88, 0xff34303c, 0xfffff8c0, c->brake > 0 ? 0xffff5040 : 0xffb82030, 0xffe8e8f0, mul(c->color, 0xff8880a0) };
        Frame f, w;
        car_frame(c, &f);
        draw_mesh(&model[c->model], &f, pal, c->damage, ink);
        if (d > 110 || (ink && d > 40)) continue;
        const float *p = wheelpos[c->model];
        for (int k = 0; k < 4; k++) {
            float side = k & 1 ? 1 : -1, z = p[k < 2 ? 1 : 2], a = k < 2 ? c->steer * 0.4f : 0, sa = sinf(a), ca = cosf(a), sw = sinf(c->wheel * side), cw = cosf(c->wheel * side);
            float R[3], W[3];                   /* the outer side is +x of the wheel */
            for (int e = 0; e < 3; e++) { R[e] = (f.m[0][e] * ca - f.m[2][e] * sa) * side; W[e] = (f.m[2][e] * ca + f.m[0][e] * sa) * side; }
            for (int e = 0; e < 3; e++) {
                w.m[0][e] = R[e]; w.m[1][e] = f.m[1][e] * cw - W[e] * sw; w.m[2][e] = W[e] * cw + f.m[1][e] * sw;
                w.o[e] = f.o[e] + f.m[0][e] * p[0] * side + f.m[1][e] * 0.34f + f.m[2][e] * z;
            }
            draw_mesh(&wheel, &w, pal, 0, ink);
        }
    }
    static const uint32_t cp[NMAT] = { 0xffff8a30, 0xffff8a30, 0xffff8a30, 0xffffffff, 0xffffffff, 0xffffffff, 0xffc05820 };
    for (int i = 0; i < NCRATE; i++) {
        const Crate *c = &crates[i];
        if (c->taken || !visible(c->x, c->z, 3, 200)) continue;
        float s = sinf(g.t * 1.7f + i), k = cosf(g.t * 1.7f + i);
        Frame f = { { { k, 0, -s }, { 0, 1, 0 }, { s, 0, k } }, { c->x, c->y + 0.4f + 0.2f * sinf(g.t * 3 + i), c->z } };
        draw_mesh(&cube, &f, cp, 0, ink);
    }
}

/* ------------------------------------------------------------- scenery */
static void rect(float x0, float y0, float x1, float y1, float z, uint32_t c) {     /* on the screen */
    vert(PVR_CMD_VERTEX, x0, y1, z, 0, 0, c); vert(PVR_CMD_VERTEX, x0, y0, z, 0, 0, c);
    vert(PVR_CMD_VERTEX, x1, y1, z, 0, 0, c); vert(PVR_CMD_VERTEX_EOL, x1, y0, z, 0, 0, c);
}
/* stands upright and faces the camera */
static void board(float x, float y, float z, float hw, float h, float u0, float v0, float u1, float v1, uint32_t c) {
    TV t[4];
    float rx = camr[0] * hw, rz = camr[2] * hw;
    project(x - rx, y, z - rz, &t[0]); project(x - rx, y + h, z - rz, &t[1]); project(x + rx, y + h, z + rz, &t[2]); project(x + rx, y, z + rz, &t[3]);
    t[0].u = t[1].u = u0; t[2].u = t[3].u = u1; t[0].v = t[3].v = v1; t[1].v = t[2].v = v0;
    for (int i = 0; i < 4; i++) t[i].c = c;
    quad(t);
}
static float horizon(void) {
    float l = hypotf(camf[0], camf[2]);
    return 240 - F * ((camu[0] * camf[0] + camu[2] * camf[2]) / l) / l;
}
static void sky(void) {
    static const uint32_t band[5] = { 0xff2c8ce0, 0xff48a8ec, 0xff6cc4f4, 0xff98dcf8, 0xffc8f0f8 };
    float hy = horizon(), y = -10;
    head(&h_sky);
    for (int i = 0; i < 5; i++) {
        float e = i == 4 ? hy + 30 : hy - F * (float[]){ 0.62f, 0.38f, 0.2f, 0.08f }[i];
        if (e > y) { rect(0, y, 640, e, 0.00012f, band[i]); y = e; }
    }
}
static void water(void) {
    static const float R[4][4] = { { -3000, -3000, 4600, -14 }, { -3000, 1614, 4600, 4600 }, { -3000, -14, -14, 1614 }, { 1614, -14, 4600, 1614 } };
    head(&h_tex[T_WATER]);
    float w = sinf(g.t * 0.5f) * 0.1f;
    for (int i = 0; i < 4; i++) {
        TV t[4]; const float *r = R[i]; float X[4] = { r[0], r[0], r[2], r[2] }, Z[4] = { r[1], r[3], r[3], r[1] };
        for (int k = 0; k < 4; k++) { project(X[k], 0, Z[k], &t[k]); t[k].u = X[k] / 40 + w; t[k].v = Z[k] / 40 + g.t * 0.03f; t[k].c = 0xffffffff; }
        quad(t);
    }
}
static void world(void) {
    static Chunk *vis[(GRID + 1) * (GRID + 1)]; int n = 0;
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) if (visible(chunks[i][j].cx, chunks[i][j].cz, 118, FAR - 60)) vis[n++] = &chunks[i][j];
    for (int t = 0; t <= NTEX; t++) {
        int first = 1;
        for (int k = 0; k < n; k++) {
            const Chunk *c = vis[k];
            const Quad *q = c->q + c->start[t], *e = c->q + c->start[t + 1];
            if (q == e) continue;
            if (first) { head(t == T_INK ? &h_ink : &h_tex[t]); first = 0; }
            for (; q < e; q++) {
                TV v[4];
                __builtin_prefetch(q + 1);
                for (int m = 0; m < 4; m++) { project(q->p[m][0], q->p[m][1], q->p[m][2], &v[m]); v[m].u = q->uv[m][0]; v[m].v = q->uv[m][1]; v[m].c = q->c[m]; }
                quad(v);
            }
        }
    }
}
static void posts(void) {
    head(&h_flat);
    for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) {
        if (!visible(chunks[i][j].cx, chunks[i][j].cz, 118, 240)) continue;
        for (int k = 0; k < 8; k++) {
            const Lamp *l = &city[i][j].lamp[k];
            if (l->broken || !visible(l->x, l->z, 2, 240)) continue;
            board(l->x, l->y, l->z, 0.13f, 6.4f, 0, 0, 0, 0, INKC);
            board(l->x, l->y + 6.2f, l->z, 0.75f, 0.55f, 0, 0, 0, 0, INKC);
            board(l->x - camf[0] * 0.05f, l->y + 6.32f, l->z - camf[2] * 0.05f, 0.62f, 0.3f, 0, 0, 0, 0, 0xfffff0a0);
        }
    }
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) {               /* traffic lights */
        if (!visible(i * CELL, j * CELL, 20, 200)) continue;
        int alongx = fabsf(camf[0]) > fabsf(camf[2]);
        uint32_t c = green(alongx) ? 0xff40f070 : 0xffff3838;
        for (int s = -1; s <= 1; s += 2) {
            float x = i * CELL + s * 15.2f, z = j * CELL + (alongx ? -s : s) * 15.2f, y = hmap[i][j];
            board(x, y, z, 0.12f, 5, 0, 0, 0, 0, INKC);
            board(x, y + 4.4f, z, 0.5f, 1.5f, 0, 0, 0, 0, INKC);
            board(x - camf[0] * 0.06f, y + (green(alongx) ? 4.55f : 5.2f), z - camf[2] * 0.06f, 0.33f, 0.58f, 0, 0, 0, 0, c);
        }
    }
}

/* ------------------------------------------------------------- see-through */
static void shadows(void) {
    head(&h_fx);
    for (int i = 0; i < NCAR; i++) {
        const Car *c = &cars[i];
        if (!c->kind || !visible(c->x, c->z, 4, 160)) continue;
        float s = sinf(c->yaw), k = cosf(c->yaw), l = c->model == M_TRUCK ? 4 : 2.45f, w = c->model == M_TRUCK ? 1.45f : 1.2f;
        TV t[4];
        for (int e = 0; e < 4; e++) {
            float a = e == 1 || e == 2 ? l : -l, b = e >= 2 ? w : -w, x = c->x + s * a + k * b, z = c->z + k * a - s * b;
            project(x, ground(x, z) + 0.05f, z, &t[e]);
            t[e].x *= 0.997f; t[e].y *= 0.997f; t[e].w *= 0.997f;               /* a little closer than the street */
            t[e].u = e >= 2 ? 0.97f : 0.53f; t[e].v = e == 1 || e == 2 ? 0.52f : 0.98f; t[e].c = 0xffffffff;
        }
        quad(t);
    }
}
static void particles(void) {
    head(&h_fx);
    for (int i = 0; i < NPART; i++) {
        const Part *p = &parts[i];
        if (!p->kind || !visible(p->x, p->z, 2, 200)) continue;
        float a = p->life / p->max, s = p->size * (p->kind == P_FLAME ? a + 0.3f : p->kind == P_SPARK ? 2.2f * a : 1);
        int k = p->kind == P_SMOKE ? 0 : p->kind == P_FLAME ? 2 : 1;
        float u = (k & 1) * 0.5f, v = (k >> 1) * 0.5f;
        uint32_t c = p->kind == P_FLAME ? 0xffffffff : (p->color & 0xffffff) | (uint32_t)(255 * fminf(1, a * 2)) << 24;
        board(p->x, p->y - s, p->z, s, 2 * s, u + 0.01f, v + 0.01f, u + 0.49f, v + 0.49f, c);
    }
}
static void column(float x, float z, float r, float h, uint32_t c) {
    float y = ground(x, z);
    float puls = 1 + 0.06f * sinf(g.t * 5);
    board(x, y, z, r * puls, h, 0, 0, 0, 0, (c & 0xffffff) | 0x50000000); board(x, y, z, r * 0.6f * puls, h, 0, 0, 0, 0, (c & 0xffffff) | 0x60000000);
}
static void columns(void) {
    static const uint32_t mc[NMODE] = { 0, 0xffffd020, 0xffff4060, 0xff40e0ff };
    head(&h_trans);
    if (g.state == S_PLAY && g.mode == G_FREE)
        for (int i = 0; i < 6; i++) if (visible(event_at[i][0] * CELL, event_at[i][1] * CELL, 20, 900)) column(event_at[i][0] * CELL, event_at[i][1] * CELL, 5, 60, mc[event_at[i][2]]);
    if (g.mode != G_FREE && g.mode != G_HUNT && cars[0].cp < g.ncp)
        column(g.cpx[cars[0].cp] * CELL, g.cpz[cars[0].cp] * CELL, 8, 90, cars[0].cp == g.ncp - 1 ? 0xffffffff : 0xffffd020);
}

/* --------------------------------------------------------------- head-up display */
static float hz;                                /* every layer a little closer */
static float textw(const char *s, float k) {
    float w = 0;
    for (; *s; s++) { int c = (uint8_t)*s; if (c == 0xc3) c = (uint8_t)*++s + 0x40; w += glyphs[c].adv * k; }
    return w;
}
static void text(float x, float y, const char *s, float k, uint32_t col, int align) {       /* align: 0 left, 1 middle, 2 right */
    x -= align * 0.5f * textw(s, k);
    hz += 0.01f;
    for (; *s; s++) {
        int c = (uint8_t)*s; if (c == 0xc3) c = (uint8_t)*++s + 0x40;               /* UTF-8, two bytes */
        if (glyphs[c].w) {
            float u0 = glyphs[c].x / 512.0f, v0 = glyphs[c].y / 256.0f, u1 = u0 + glyphs[c].w / 512.0f, v1 = v0 + GLYPH_H / 256.0f;
            float x0 = x - 4 * k, x1 = x0 + glyphs[c].w * k, y1 = y + GLYPH_H * k;
            vert(PVR_CMD_VERTEX, x0, y1, hz, u0, v1, col); vert(PVR_CMD_VERTEX, x0, y, hz, u0, v0, col);
            vert(PVR_CMD_VERTEX, x1, y1, hz, u1, v1, col); vert(PVR_CMD_VERTEX_EOL, x1, y, hz, u1, v0, col);
        }
        x += glyphs[c].adv * k;
    }
}
static void slab(float x0, float y0, float x1, float y1, uint32_t c) {              /* slanted like the letters */
    float s = (y1 - y0) * 0.2f; hz += 0.01f;
    vert(PVR_CMD_VERTEX, x0, y1, hz, 0, 0, c); vert(PVR_CMD_VERTEX, x0 + s, y0, hz, 0, 0, c);
    vert(PVR_CMD_VERTEX, x1, y1, hz, 0, 0, c); vert(PVR_CMD_VERTEX_EOL, x1 + s, y0, hz, 0, 0, c);
}
static void arrow(float cx, float cy, float a, float r, uint32_t c) {
    static const float P[4][2] = { { 0, -1 }, { 0.75f, 0.8f }, { 0, 0.4f }, { -0.75f, 0.8f } };
    float X[4], Y[4], s = sinf(a), k = cosf(a);
    for (int i = 0; i < 4; i++) { X[i] = cx + (P[i][0] * k - P[i][1] * s) * r; Y[i] = cy + (P[i][0] * s + P[i][1] * k) * r; }
    hz += 0.01f;
    vert(PVR_CMD_VERTEX, X[0], Y[0], hz, 0, 0, c); vert(PVR_CMD_VERTEX, X[1], Y[1], hz, 0, 0, c); vert(PVR_CMD_VERTEX_EOL, X[2], Y[2], hz, 0, 0, c);
    vert(PVR_CMD_VERTEX, X[0], Y[0], hz, 0, 0, c); vert(PVR_CMD_VERTEX, X[2], Y[2], hz, 0, 0, c); vert(PVR_CMD_VERTEX_EOL, X[3], Y[3], hz, 0, 0, c);
}
static void map(void) {
    const float x0 = 40, y1 = 436, s = 96.0f / WORLD;
#define MX(x) (x0 + (x) * s)
#define MY(z) (y1 - (z) * s)
    hz += 0.01f; rect(x0 - 5, y1 - 101, x0 + 101, y1 + 5, hz, INKC);
    hz += 0.01f; rect(x0 - 2, y1 - 98, x0 + 98, y1 + 2, hz, 0xff58506c);
    hz += 0.01f;
    for (int i = 0; i <= GRID; i++) { rect(MX(i * CELL) - 1, y1 - 97, MX(i * CELL) + 1, y1 + 1, hz, 0xff8c86a4); rect(x0 - 1, MY(i * CELL) - 1, x0 + 97, MY(i * CELL) + 1, hz, 0xff8c86a4); }
    hz += 0.01f;
    if (g.mode == G_SPRINT || g.mode == G_TIME) for (int k = 0; k < g.ncp; k++) {
        float r = k == cars[0].cp ? 3.5f : 2;
        if (k >= cars[0].cp) rect(MX(g.cpx[k] * CELL) - r, MY(g.cpz[k] * CELL) - r, MX(g.cpx[k] * CELL) + r, MY(g.cpz[k] * CELL) + r, hz, k == g.ncp - 1 ? 0xffffffff : 0xffffd020);
    }
    if (g.mode == G_FREE) for (int k = 0; k < 6; k++) rect(MX(event_at[k][0] * CELL) - 2.5f, MY(event_at[k][1] * CELL) - 2.5f, MX(event_at[k][0] * CELL) + 2.5f, MY(event_at[k][1] * CELL) + 2.5f, hz, 0xffffd020);
    hz += 0.01f;
    for (int k = 1; k <= NRIVAL; k++) if (cars[k].kind) rect(MX(cars[k].x) - 2, MY(cars[k].z) - 2, MX(cars[k].x) + 2, MY(cars[k].z) + 2, hz, 0xffff4050);
    arrow(MX(cars[0].x), MY(cars[0].z), cars[0].yaw, 6, INKC); arrow(MX(cars[0].x), MY(cars[0].z), cars[0].yaw, 4.5f, 0xff60f0ff);
}
static void clock_text(char *b, float t) { sprintf(b, "%d:%04.1f", (int)(t / 60), (double)(t - 60 * (int)(t / 60))); }

static void hud(void) {
    const Car *p = &cars[0]; char b[64];
    static const char *names[4] = { "Komet", "Hammer", "Pfeil", "Floh" };
    int play = g.state == S_PLAY || g.state == S_PAUSE;
    hz = 10;
    head(&h_trans);
    if (g.state == S_PLAY && (p->boosting || p->vf > 62) && p->wreck <= 0)             /* speed lines */
        for (int i = 0; i < 14; i++) {
            float a = (rnd() & 1023) * PI / 512, r = 270 + frnd() * 90, s = sinf(a), c = cosf(a), w = 0.012f;
            vert(PVR_CMD_VERTEX, 320 + s * r, 230 + c * r * 0.75f, hz, 0, 0, 0xb0ffffff);
            vert(PVR_CMD_VERTEX, 320 + sinf(a - w) * 480, 230 + cosf(a - w) * 400, hz, 0, 0, 0xb0ffffff);
            vert(PVR_CMD_VERTEX_EOL, 320 + sinf(a + w) * 480, 230 + cosf(a + w) * 400, hz, 0, 0, 0xb0ffffff);
        }
    if (play) {
        map();
        slab(396, 404, 604, 432, INKC); slab(401, 408, 599, 428, 0xff58506c);
        float q = p->boost / 100;
        if (q > 0.01f) slab(401, 408, 401 + 198 * q, 428, p->boosting ? 0xff60e0ff : p->boost >= 100 ? (((int)(g.t * 8) & 1) ? 0xffffffff : 0xff50f090) : 0xffff9028);
        if ((g.mode == G_SPRINT || g.mode == G_TIME) && p->cp < g.ncp && g.state == S_PLAY) {
            float a = wrap(atan2f(g.cpx[p->cp] * CELL - p->x, g.cpz[p->cp] * CELL - p->z) - g.camyaw);
            arrow(320, 74, a, 30, INKC); arrow(320, 75, a, 23, 0xffffd020);
        }
    }
    if (g.state == S_TITLE) { slab(44, 214, 330, 222, 0xffffd020); slab(40, 252 + g.menu * 34, 330, 282 + g.menu * 34, 0xe0e84838); }
    if (g.state == S_PAUSE || g.state == S_RESULT) { slab(150, 150, 480, 344, 0xe01a1628); slab(170, 262 + g.menu * 36, 460, 294 + g.menu * 36, 0xffe84838); }

    head(&h_font);
    if (play) {
        sprintf(b, "%d", (int)((p->wreck > 0 ? hypotf(p->vx, p->vz) : fabsf(p->vf)) * 3.6f + 0.5f));
        text(556, 326, b, 1.7f, 0xffffffff, 2); text(562, 354, "km/h", 0.75f, 0xffffffff, 0);
        text(410, 381, p->boosting ? "BOOST!" : p->boost >= 100 ? "BOOST BEREIT" : g.oncoming ? "GEGENVERKEHR" : "BOOST", 0.66f, p->boost >= 100 || p->boosting ? 0xff80ffb0 : g.oncoming ? 0xffff9070 : 0xffffffff, 0);
        if (g.mode == G_SPRINT) { sprintf(b, "%d.", g.place); text(40, 26, b, 2, 0xffffd020, 0); text(98, 60, "von 6", 0.8f, 0xffffffff, 0); }
        if (g.mode == G_HUNT) { sprintf(b, "%d/%d", g.hunted, g.goal); text(40, 30, b, 1.6f, 0xffff6070, 0); }
        if (g.mode == G_TIME) { sprintf(b, "Tor %d/%d", p->cp < g.ncp ? p->cp + 1 : g.ncp, g.ncp); text(40, 34, b, 1, 0xffffffff, 0); }
        if (g.mode == G_FREE) { sprintf(b, "Kisten %d/%d", g.ncrate, NCRATE); text(40, 34, b, 0.9f, 0xffffffff, 0); }
        else { clock_text(b, g.limit); text(600, 30, b, 1.4f, g.limit < 8 && ((int)(g.t * 4) & 1) ? 0xffff5050 : 0xffffffff, 2); }
        sprintf(b, "%d", g.score); text(600, g.mode == G_FREE ? 34 : 76, b, 0.8f, 0xffffe890, 2);
        if (g.count > 0.6f) { sprintf(b, "%d", (int)(g.count - 0.6f) + 1); text(320, 190, b, 3.2f, 0xffffd020, 1); }
        else if (g.near_event && g.mode == G_FREE && g.state == S_PLAY) text(320, 300, "Y: Rennen starten", 1, 0xffffd020, 1);
        if (g.msgt > 0 && g.count <= 0.6f) { float k = 1.4f + fmaxf(0, g.msgt - 2) * 2; text(320, 124, g.msg, k, 0xffffffff, 1); if (g.sub[0]) text(320, 172, g.sub, 0.8f, 0xffffd020, 1); }
        else if (g.msgt > 0) { text(320, 108, g.msg, 1.4f, 0xffffffff, 1); text(320, 156, g.sub, 0.8f, 0xffffd020, 1); }
    }
    if (g.state == S_TITLE) {
        static const char *m[4] = { "Freie Fahrt", "Sprint", "Jagd", "Zeitfahren" };
        text(44, 92, "KUPFER", 2.6f, 0xffff9838, 0); text(72, 156, "KÜSTE", 2.1f, 0xffffffff, 0);
        for (int i = 0; i < 4; i++) text(56, 250 + i * 34, m[i], 0.95f, 0xffffffff, 0);
        sprintf(b, "Wagen: %s", names[p->model & 3]); text(56, 250 + 4 * 34, b, 0.95f, 0xffffffff, 0);
        text(600, 420, "A: Start", 0.8f, 0xffffffff, 2);
    }
    if (g.state == S_PAUSE) { text(320, 172, "PAUSE", 1.6f, 0xffffffff, 1); text(190, 261, "Weiter", 0.95f, 0xffffffff, 0); text(190, 297, "Zum Titel", 0.95f, 0xffffffff, 0); }
    if (g.state == S_RESULT) {
        text(320, 158, g.won ? "GEWONNEN!" : g.mode == G_SPRINT && p->finish ? "GESCHLAGEN" : "ZEIT VORBEI", 1.3f, g.won ? 0xffffd020 : 0xffff7070, 1);
        char c[16]; clock_text(c, g.clock);
        if (g.mode == G_SPRINT && p->finish) sprintf(b, "Platz %d  -  %s", g.place, c); else if (g.mode == G_HUNT) sprintf(b, "%d von %d  -  %s", g.hunted, g.goal, c); else sprintf(b, "%s", c);
        text(320, 212, b, 0.9f, 0xffffffff, 1); text(190, 261, "Nochmal", 0.95f, 0xffffffff, 0); text(190, 297, "Freie Fahrt", 0.95f, 0xffffffff, 0);
    }
}

/* ------------------------------------------------------------------ frame */
static void camera_matrix(void) {
    float f[3] = { g.look[0] - g.cam[0], g.look[1] - g.cam[1], g.look[2] - g.cam[2] }, l = 1 / sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int i = 0; i < 3; i++) camf[i] = f[i] * l;
    l = 1 / hypotf(camf[0], camf[2]);
    camr[0] = camf[2] * l; camr[1] = 0; camr[2] = -camf[0] * l;
    camu[0] = camf[1] * camr[2] - camf[2] * camr[1]; camu[1] = camf[2] * camr[0] - camf[0] * camr[2]; camu[2] = camf[0] * camr[1] - camf[1] * camr[0];
    F = 320 / tanf(g.fov * 0.5f);
    for (int c = 0; c < 3; c++) { view[c][0] = F * camr[c] + 320 * camf[c]; view[c][1] = -F * camu[c] + 240 * camf[c]; view[c][2] = 0; view[c][3] = camf[c]; }
    for (int r = 0; r < 4; r++) view[3][r] = -(view[0][r] * g.cam[0] + view[1][r] * g.cam[1] + view[2][r] * g.cam[2]);
}

void render_frame(void) {
    stat_quads = 0;
    camera_matrix();
    pvr_wait_ready();
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    sky();
    mat_load(&view);
    water(); world(); posts();
    head(&h_car); draw_cars(0);
    head(&h_ink); draw_cars(1);
    pvr_list_finish();

    mat_load(&view);
    pvr_list_begin(PVR_LIST_PT_POLY);
    float hy = horizon(), cy = atan2f(camf[0], camf[2]);
    head(&h_cloud);
    for (int i = 0; i < 9; i++) {
        float a = wrap(i * 0.7f + (i & 1) * 0.2f + g.t * 0.002f - cy);
        if (fabsf(a) > 1.1f) continue;
        float x = 320 + F * tanf(a), s = F * (0.07f + 0.02f * (i % 3)), y = hy - F * (0.16f + 0.05f * (i * 5 % 4));
        vert(PVR_CMD_VERTEX, x - s * 1.6f, y + s, 0.0002f, 0.01f, 0.49f, 0xffffffff); vert(PVR_CMD_VERTEX, x - s * 1.6f, y - s, 0.0002f, 0.01f, 0.01f, 0xffffffff);
        vert(PVR_CMD_VERTEX, x + s * 1.6f, y + s, 0.0002f, 0.49f, 0.49f, 0xffffffff); vert(PVR_CMD_VERTEX_EOL, x + s * 1.6f, y - s, 0.0002f, 0.49f, 0.01f, 0xffffffff);
    }
    head(&h_tree);
    for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) {
        if (!city[i][j].ntree || !visible(chunks[i][j].cx, chunks[i][j].cz, 118, 400)) continue;
        for (int k = 0; k < city[i][j].ntree; k++) { const Tree *t = &city[i][j].tree[k]; board(t->x, t->y - 0.1f, t->z, t->size * 0.5f, t->size, 0, 0.01f, 1, 0.99f, 0xffffffff); }
    }
    pvr_list_finish();

    pvr_list_begin(PVR_LIST_TR_POLY);
    shadows(); columns(); particles(); hud();
    pvr_list_finish();
    pvr_scene_finish();
}

/* ------------------------------------------------------------------ start */
static void header(pvr_poly_hdr_t *h, int list, int tex, int cull, int fog, int filter) {
    pvr_poly_cxt_t c;
    if (tex < 0) pvr_poly_cxt_col(&c, list);
    else {
        int fmt = (texinfo[tex].fmt ? PVR_TXRFMT_ARGB4444 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED;
        pvr_poly_cxt_txr(&c, list, fmt, texinfo[tex].w, texinfo[tex].h, vram[tex], filter);
        c.txr.mipmap = texinfo[tex].mip;
        c.txr.env = list == PVR_LIST_OP_POLY ? PVR_TXRENV_MODULATE : PVR_TXRENV_MODULATEALPHA;
    }
    c.gen.culling = cull;
    c.gen.fog_type = fog ? PVR_FOG_TABLE : PVR_FOG_DISABLE;
    if (list == PVR_LIST_TR_POLY) c.depth.write = PVR_DEPTHWRITE_DISABLE;
    pvr_poly_compile(h, &c);
}
int render_init(const void *textures) {
    pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1024 * 1024, 0, 0, 1, 3, 0 };
    if (pvr_init(&p) < 0) return -1;
    for (int i = 0; i < NTEX; i++) {
        if (!(vram[i] = pvr_mem_malloc(texinfo[i].size))) return -1;
        pvr_txr_load((const char *)textures + texinfo[i].off, vram[i], texinfo[i].size);
        header(&h_tex[i], PVR_LIST_OP_POLY, i, PVR_CULLING_CCW, 1, PVR_FILTER_BILINEAR);
    }
    header(&h_ink, PVR_LIST_OP_POLY, -1, PVR_CULLING_CW, 1, 0);
    header(&h_flat, PVR_LIST_OP_POLY, -1, PVR_CULLING_NONE, 1, 0);
    header(&h_sky, PVR_LIST_OP_POLY, -1, PVR_CULLING_NONE, 0, 0);
    header(&h_car, PVR_LIST_OP_POLY, T_RAMP, PVR_CULLING_CCW, 1, PVR_FILTER_NONE);
    header(&h_tree, PVR_LIST_PT_POLY, T_TREE, PVR_CULLING_NONE, 1, PVR_FILTER_BILINEAR);
    header(&h_cloud, PVR_LIST_PT_POLY, T_FX, PVR_CULLING_NONE, 0, PVR_FILTER_BILINEAR);
    header(&h_fx, PVR_LIST_TR_POLY, T_FX, PVR_CULLING_NONE, 0, PVR_FILTER_BILINEAR);
    header(&h_font, PVR_LIST_TR_POLY, T_FONT, PVR_CULLING_NONE, 0, PVR_FILTER_BILINEAR);
    header(&h_trans, PVR_LIST_TR_POLY, -1, PVR_CULLING_NONE, 0, 0);
    pvr_set_bg_color(0.78f, 0.94f, 0.97f);
    pvr_fog_table_color(1, 0.78f, 0.94f, 0.97f);
    pvr_fog_table_linear(170, FAR - 40);
    maxbuild = 400; build = malloc(maxbuild * sizeof(Quad)); btex = malloc(maxbuild);
    if (!build || !btex) return -1;
    int n = 0;
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) { make_chunk(i, j); if (nbuild >= maxbuild) printf("KK chunk %d %d is full\n", i, j); n += nbuild; }
    free(build); free(btex);
    make_models();
    printf("KK city: %d quads, %d KB; texture memory free: %d KB\n", n, (int)(n * sizeof(Quad) / 1024), (int)(pvr_mem_available() / 1024));
    return 0;
}
