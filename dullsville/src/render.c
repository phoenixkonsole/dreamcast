/* Drawing with the PowerVR2 in a comic style: flat colours, light in three hard steps from a
   ramp texture, and ink outlines from a slightly larger, inside-out copy of every shape. */
#include <kos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "render.h"
#define DD_TABLES
#include "assets.h"

#define NEARZ 0.4f
#define FAR 520.0f
#define WHITE 0xffffffff
#define INKC 0xff1a1628
int stat_quads;

typedef struct { float p[4][3], uv[4][2]; uint32_t c; float n[3], d; } Quad;       /* 100 bytes; n, d: the plane, as for the meshes */
typedef struct { Quad *q; int start[NTEX + 3]; float cx, cz, r, dusk; } Chunk;      /* the last groups: ink hulls, neon tubes; dusk: when its lights go on */
#define T_INK NTEX
#define T_NEON (NTEX + 1)
#define MAXEXTRA 72
static Chunk chunks[GRID + 1][GRID + 1], extra[MAXEXTRA]; static int nextra;
static pvr_ptr_t vram[NTEX];
static pvr_poly_hdr_t h_flat_[2], h_tex[NTEX], h_ink, h_flat, h_car, h_sky, h_tree[3], h_cloud, h_fx, h_font, h_trans, h_toast, h_glow;
static matrix_t view __attribute__((aligned(32)));
static float F, camr[3], camu[3], camf[3];
/* the window of the player who is being drawn, and how far one can see in it */
static float X0 = 0, Y0 = 0, X1 = 640, Y1 = 480, CX = 320, CY = 240, seefar = 1; static int split;
#define small (split ? (g.nh > 2 ? 0.55f : 0.8f) : 1.0f)       /* what is drawn smaller needs less detail */
/* the light of the hour */
static uint32_t amb = WHITE, inkc = INKC, bands[5]; static float nt, dusky;

/* make LAPS=1: where the time goes, in microseconds per frame; the number is the part that has just ended */
#ifdef DD_LAPS
static uint64_t laps[17], lapt;
#define LAP(n) { uint64_t q_ = timer_us_gettime64(); laps[n] += q_ - lapt; lapt = q_; }
#else
#define LAP(n)
#endif

/* ------------------------------------------------------------ output */
static inline void vert(uint32_t flags, float x, float y, float z, float u, float v, uint32_t c) {
    pvr_vertex_t *o = pvr_dr_target();
    o->flags = flags; o->x = x; o->y = y; o->z = z; o->u = u; o->v = v; o->argb = c; o->oargb = 0;
    pvr_dr_commit(o);
}
static void head(const pvr_poly_hdr_t *h) {
    if (!split) { pvr_prim(h, sizeof *h); return; }
    static uint32_t c[8] __attribute__((aligned(32))); memcpy(c, h, 32); c[0] |= 2 << 16;         /* only inside of the window */
    pvr_prim(c, 32);
}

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
    const float a = X0, b = Y0, c = X1, d = Y1;
    if (t[0].x < a * t[0].w && t[1].x < a * t[1].w && t[2].x < a * t[2].w && t[3].x < a * t[3].w) return;
    if (t[0].y < b * t[0].w && t[1].y < b * t[1].w && t[2].y < b * t[2].w && t[3].y < b * t[3].w) return;
    if (t[0].x > c * t[0].w && t[1].x > c * t[1].w && t[2].x > c * t[2].w && t[3].x > c * t[3].w) return;
    if (t[0].y > d * t[0].w && t[1].y > d * t[1].w && t[2].y > d * t[2].w && t[3].y > d * t[3].w) return;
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
    q->c = c;
    float u[3], w[3], *n = q->n; for (int k = 0; k < 3; k++) { u[k] = p[2][k] - p[0][k]; w[k] = p[3][k] - p[1][k]; }
    n[0] = u[1] * w[2] - u[2] * w[1]; n[1] = u[2] * w[0] - u[0] * w[2]; n[2] = u[0] * w[1] - u[1] * w[0];
    float l = 1 / sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2] + 1e-12f), a = 0; q->d = 1e9f;
    for (int k = 0; k < 3; k++) n[k] *= l;
    for (int k = 0; k < 4; k++) q->d = fminf(q->d, p[k][0] * n[0] + p[k][1] * n[1] + p[k][2] * n[2]);
    for (int k = 0; k < 3; k++) a += (p[0][k] - p[1][k]) * n[k];
    if (tex >= T_NEON || fabsf(a) > 0.02f) { n[0] = n[1] = n[2] = 0; q->d = -1; }          /* seen from both sides, or bent */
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
    add(tex, p, uv, tex == T_INK ? INKC : tex == T_NEON ? c : mul(c, sidelight[side]));
}
/* seen from below */
static void under(float x0, float z0, float x1, float z1, float a, float b, float c, float d, int tex, uint32_t col) {
    float p[4][3] = { { x0, a, z0 }, { x1, d, z0 }, { x1, c, z1 }, { x0, b, z1 } }, uv[4][2] = { { 0, 0 }, { (x1 - x0) / 16, 0 }, { (x1 - x0) / 16, (z1 - z0) / 16 }, { 0, (z1 - z0) / 16 } };
    add(tex, p, uv, col);
}
static void both(int tex, float ax, float az, float bx, float bz, float y0, float y1, float ya, float yb, uint32_t c) {     /* a thin wall, y0..y1 at a, ya..yb at b */
    float p[4][3] = { { ax, y0, az }, { ax, y1, az }, { bx, yb, bz }, { bx, ya, bz } }, q[4][3], n = (fabsf(ax - bx) + fabsf(az - bz)) / 8, uv[4][2] = { { 0, 1 }, { 0, 0 }, { n, 0 }, { n, 1 } };
    for (int i = 0; i < 4; i++) memcpy(q[i], p[3 - i], 12);
    add(tex, p, uv, c); add(tex, q, uv, c);
}
static void building(const Box *b, int variant) {
    static const uint8_t tx[] = { T_GLASS, T_OFFICE, T_BRICK, T_PLASTER, T_SHED, T_SHED };
    int kind = b->kind, shop = kind <= B_PLASTER && b->y1 - b->y0 > 8 && b->x1 - b->x0 > 10;
    float hi = fmaxf(fmaxf(ground(b->x0, b->z0), ground(b->x1, b->z0)), fmaxf(ground(b->x0, b->z1), ground(b->x1, b->z1)));
    float y = shop ? hi + 5 : b->y0;
    for (int s = 0; s < 4; s++) {
        if (b->x1 - b->x0 < 6 || b->z1 - b->z0 < 6) { wall(tx[kind], b, s, y, b->y1, 8, 16, b->tint, 0); wall(T_INK, b, s, b->y0, b->y1 + 0.12f, 0, 0, INKC, 0.12f); continue; }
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
    if (b->air) under(b->x0, b->z0, b->x1, b->z1, b->y0, b->y0, b->y0, b->y0, T_SHED, 0xff8078a0);
    static const uint32_t tube[6] = { 0xff30e8ff, 0xffff40c0, 0xffa050ff, 0xffff9030, 0xff50ffa0, 0xffff5070 };
    if (shop) for (int s = 0; s < 4; s++) wall(T_NEON, b, s, y - 0.12f, y + 0.18f, 0, 0, tube[(variant * 5 + 1) % 6], 0.42f);
    if (shop && b->y1 - hi > 24) {                                      /* tubes around the roof and up the corners */
        uint32_t c = tube[variant % 6];
        for (int s = 0; s < 4; s++) wall(T_NEON, b, s, b->y1 - 0.9f, b->y1 - 0.2f, 0, 0, c, 0.5f);
        for (int s = 0; s < 4; s++) { Box q = *b; if (s & 1 ? s == 1 : s == 0) { q.x0 = q.x1 - 0.7f; } else q.x1 = q.x0 + 0.7f; if (s == 1 || s == 2) q.z0 = q.z1 - 0.7f; else q.z1 = q.z0 + 0.7f; if (variant & 1) wall(T_NEON, &q, s, y + 1, b->y1 - 0.9f, 0, 0, c, 0.45f); }
    }
    if (kind <= B_OFFICE && b->y1 - hi > 24 && b->x1 - b->x0 > 24 && variant % 4 == 0) {
        int ad = (int[]){ T_SIGN, T_SIGN2, T_SIGN3 }[variant / 4 % 3], ad2 = (int[]){ T_SIGN2, T_SIGN3, T_SIGN }[variant / 4 % 3];
        Box s = *b; float m = (b->x0 + b->x1) / 2; s.x0 = m - 11; s.x1 = m + 11;
        wall(ad, &s, 0, hi + 9, hi + 20, 0, 0, 0xffffffff, 0.25f);
        s = *b; m = (b->z0 + b->z1) / 2; s.z0 = m - 11; s.z1 = m + 11;
        wall(ad2, &s, variant & 4 ? 1 : 3, hi + 9, hi + 20, 0, 0, 0xffffffff, 0.25f);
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
    Box b = { x0, z0, x1, z1, 0, 0, 0, 0, 0 };
    wall(T_SHED, &b, side, y, y + 1, 8, 1, 0xffff7840, 0);
    wall(T_SHED, &b, (side + 2) & 3, -1, y + 1, 8, 4, 0xffa090a8, 0);
    floor4(T_WALK, x0, z0, x1, z1, y + 1, y + 1, y + 1, y + 1, 4, 4, 0, 0xffffffff);
}

static void finish_chunk(Chunk *k, float cx, float cz, float r) {
    k->q = memalign(32, nbuild * sizeof(Quad) + 32); k->cx = cx; k->cz = cz; k->r = r;
    if (nbuild >= maxbuild) printf("DD a chunk is full\n");
    int n = 0;
    k->dusk = 0.15f + 0.7f * (((int)(cx * 0.37f + cz * 0.91f) & 1023) * 7 % 100) / 100;
    for (int t = 0; t <= T_NEON; t++) { k->start[t] = n; for (int q = 0; q < nbuild; q++) if (btex[q] == t) k->q[n++] = build[q]; }
    k->start[T_NEON + 1] = n; nbuild = 0;
}
static void parking(int i, int j) {
    float x = GX(i), z = GZ(j), h = MFLOOR;
    static const float X[4] = { 0, GR0, GR1, GLEN };
    for (int k = 0; k <= GLEV; k++) {
        float y = h + k * GH, lo = y - 0.35f; uint32_t c = k & 1 ? 0xffd8d4e8 : 0xffe8e0d8;
        if (k) { floor4(T_WALK, x, z + (k == GLEV ? 16 : GSTRIP), x + GLEN, z + GWID - GSTRIP, y, y, y, y, 16, 16, 0, c); under(x, z + GSTRIP, x + GLEN, z + GWID - GSTRIP, lo, lo, lo, lo, T_WALK, 0xff8880a8); }
        for (int p = 0; p < 2; p++) {
            float z0 = p ? z + GWID - GSTRIP : z, z1 = z0 + GSTRIP;
            for (int e = 0; e < 3; e++) if (k && (e != 1 || garage_deck(k, p))) {
                if (k == GLEV && p == 0) { if (e != 1) floor4(T_WALK, x + X[e], z0, x + X[e + 1], z0 + 16, y, y, y, y, 16, 16, 0, c); }
                else floor4(T_WALK, x + X[e], z0, x + X[e + 1], z1, y, y, y, y, 16, 16, 0, c);
                under(x + X[e], z0, x + X[e + 1], z1, lo, lo, lo, lo, T_WALK, 0xff8880a8);
            }
            if (k < GLEV && (k & 1) == p) {
                float a = p ? y + GH : y, b = p ? y : y + GH, zi = p ? z0 : z1;
                floor4(T_ROOF, x + GR0, z0, x + GR1, z1, a, a, b, b, 40, 40, 0, 0xffffc840);
                under(x + GR0, z0, x + GR1, z1, a - .3f, a - .3f, b - .3f, b - .3f, T_WALK, 0xff8880a8);
                both(T_SHED, x + GR0, zi, x + GR1, zi, a - .3f, a + .1f, b - .3f, b + .1f, 0xffe85038);
            }
        }
        if (!k) continue;
        uint32_t w = 0xff58b0b0;
        both(T_SHED, x, z, x, z + GWID, lo, y + .9f, lo, y + .9f, w); both(T_SHED, x + GLEN, z, x + GLEN, z + GWID, lo, y + .9f, lo, y + .9f, w);
        both(T_SHED, x, z + GWID, x + GLEN, z + GWID, lo, y + .9f, lo, y + .9f, w);
        both(T_SHED, x, z, x + (k == GLEV ? 38 : GLEN), z, lo, y + .9f, lo, y + .9f, w);
        if (k == GLEV) {
            both(T_SHED, x + 58, z, x + GLEN, z, lo, y + .9f, lo, y + .9f, w);
            float t = y + 16 * 0.11f;                   /* the jump */
            floor4(T_WALK, x + GR0, z, x + 38, z + 16, y, y, y, y, 16, 16, 0, c); floor4(T_WALK, x + 58, z, x + GR1, z + 16, y, y, y, y, 16, 16, 0, c);
            floor4(T_SHED, x + 38, z, x + 58, z + 16, t, y, y, t, 8, 16, 0, 0xffffc828);
            both(T_SHED, x + 38, z, x + 38, z + 16, y, t, y, y + .02f, 0xffc06818); both(T_SHED, x + 58, z, x + 58, z + 16, y, t, y, y + .02f, 0xffc06818); both(T_SHED, x + 38, z, x + 58, z, y, t, y, t, 0xffc06818);
        }
    }
}
static void mountain_chunks(void) {
    static float path[NPATH];
    for (int a = 0; a + 1 < MN; a += 7) for (int b = 0; b + 1 < MN; b += 7) {
        for (int i = a; i < a + 7 && i + 1 < MN; i++) for (int j = b; j < b + 7 && j + 1 < MN; j++) {
            float x0 = MX0 + mbreak[i], x1 = MX0 + mbreak[i + 1], z0 = MZ0 + mountain_z(j), z1 = MZ0 + mountain_z(j + 1);
            if (x1 <= x0 || z1 <= z0) continue;
            if (i == MCOR && (z1 <= TUN0 + 1 || z0 >= TUN1 - 1)) continue;              /* the open cut */
            float h[4] = { mheight[i][j], mheight[i][j + 1], mheight[i + 1][j + 1], mheight[i + 1][j] };
            float p[4][3] = { { x1, h[3], z0 }, { x0, h[0], z0 }, { x0, h[1], z1 }, { x1, h[2], z1 } }, uv[4][2];      /* the diagonal of mountain() */
            for (int k = 0; k < 4; k++) { uv[k][0] = p[k][0] / 11; uv[k][1] = p[k][2] / 11; }
            float sx = (h[3] + h[2] - h[0] - h[1]) / (2 * (x1 - x0)), sz = (h[1] + h[2] - h[0] - h[3]) / (2 * (z1 - z0)), l = (0.74f - 0.42f * sx + 0.52f * sz) / sqrtf(1 + sx * sx + sz * sz);
            uint32_t c = l > 0.72f ? 0xffffffff : l > 0.45f ? 0xffd0c8e0 : 0xff9890b8;
            if (sx * sx + sz * sz > 0.30f) add(T_DIRT, p, uv, c); else add(T_GRASS, p, uv, c);
        }
        int m = a + 7 < MN ? a + 7 : MN - 1, n = b + 7 < MN ? b + 7 : MN - 1;
        float x = MX0 + (mbreak[a] + mbreak[m]) / 2, z = MZ0 + (mountain_z(b) + mountain_z(n)) / 2;
        if (nbuild && nextra < MAXEXTRA) finish_chunk(&extra[nextra++], x, z, 42);
        nbuild = 0;
    }
    /* the winding road: a ribbon a little above the ground */
    for (int k = 1; k < NPATH; k++) path[k] = path[k - 1] + hypotf(mpath[k][0] - mpath[k - 1][0], mpath[k][2] - mpath[k - 1][2]);
    for (int k = 0; k + 1 < NPATH; k++) {
        float e[2][3][3];
        for (int s = 0; s < 2; s++) {
            int m = k + s, a = m ? m - 1 : 0, b = m + 1 < NPATH ? m + 1 : m;
            float dx = mpath[b][0] - mpath[a][0], dz = mpath[b][2] - mpath[a][2], l = hypotf(dx, dz) + 1e-5f;
            for (int t = 0; t < 3; t++) {
                float *q = e[s][t], o = (t - 1) * 6.5f;
                q[0] = MX0 + mpath[m][0] + dz / l * o; q[2] = MZ0 + mpath[m][2] - dx / l * o;
                q[1] = q[2] < MZ0 || q[2] > MZ0 + MSIZE ? MFLOOR + 0.06f : mountain(MX0 + mpath[m][0] + dz / l * o * 0.98f, q[2]) + 0.06f;
            }
        }
        for (int t = 0; t < 2; t++) {
            float p[4][3], v0 = path[k] / 28, v1 = path[k + 1] / 28, u0 = t ? 0.51f : 0.02f, u1 = t ? 0.98f : 0.51f;
            memcpy(p[0], e[0][t], 12); memcpy(p[1], e[1][t], 12); memcpy(p[2], e[1][t + 1], 12); memcpy(p[3], e[0][t + 1], 12);
            float uv[4][2] = { { u0, v0 }, { u0, v1 }, { u1, v1 }, { u1, v0 } };
            add(T_ROAD, p, uv, 0xffffffff);
        }
        if (nbuild >= 60 || k == NPATH - 2) { if (nextra < MAXEXTRA) finish_chunk(&extra[nextra++], MX0 + mpath[k - (k % 30) / 2][0], MZ0 + mpath[k - (k % 30) / 2][2], 90); nbuild = 0; }
    }
    /* cut and tunnel */
    float x0 = TUNX - HROAD, x1 = TUNX + HROAD, f = MFLOOR, t = f + TUNH;
    floor4(T_ROAD, x0, MZ0, x1, TUN0, f, f, f, f, 0, ROADW, 0, 0xffffffff); floor4(T_ROAD, x0, TUN1, x1, MZ0 + MSIZE, f, f, f, f, 0, ROADW, 0, 0xffffffff);
    for (float z = TUN0; z < TUN1 - 1; z += 24) {
        floor4(T_ROAD, x0, z, x1, z + 24, f, f, f, f, 0, ROADW, 0, 0xffb0a8c8);
        both(T_SHED, x0, z, x0, z + 24, f, t, f, t, 0xffd0a868); both(T_SHED, x1, z, x1, z + 24, f, t, f, t, 0xffd0a868);
        under(x0, z, x1, z + 24, t, t, t, t, T_SHED, 0xff585078);
        for (int s = -1; s <= 1; s += 2) under(TUNX + s * 7 - 1, z + 9, TUNX + s * 7 + 1, z + 15, t - .1f, t - .1f, t - .1f, t - .1f, T_RAMP, 0xfffff0a0);
    }
    for (int b = 0; b + 1 < MN; b++) {
        float z0 = MZ0 + mountain_z(b), z1 = MZ0 + mountain_z(b + 1);
        if (z1 <= z0 || (z0 >= TUN0 - 1 && z1 <= TUN1 + 1)) continue;
        for (int s = 0; s < 2; s++) both(T_WALK, s ? x1 : x0, z0, s ? x1 : x0, z1, f, mheight[MCOR + s][b], f, mheight[MCOR + s][b + 1], 0xffb0a8c0);
    }
    for (int e = 0; e < 2; e++) {
        float z = e ? TUN1 : TUN0; int b = 0; while (b < MN - 1 && MZ0 + mountain_z(b) < z - 1) b++;
        both(T_WALK, x0, z, x1, z, t, mheight[MCOR][b], t, mheight[MCOR + 1][b], 0xffe0d0c0);
    }
    if (nextra < MAXEXTRA) finish_chunk(&extra[nextra++], TUNX, MZ0 + MSIZE / 2, 160);
    nbuild = 0;
}
static void airport_chunk(int i) {
    float x = i * CELL + (i == 7 ? HROAD : 0), x1 = (i + 1) * CELL - (i == 9 ? HROAD : 0), z = 8 * CELL + HROAD, f = MFLOOR, r0 = RUNZ - RUNW / 2, r1 = RUNZ + RUNW / 2, e = GRID * CELL - HROAD;
    floor4(T_WALK, x, z, x1, z + 80, f, f, f, f, 40, 40, 0, 0xffc8c4d8); floor4(T_GRASS, x, z + 80, x1, r0, f, f, f, f, 11, 11, 0, 0xffffffff);
    floor4(T_GRASS, x, r1, x1, e, f, f, f, f, 11, 11, 0, 0xffffffff);
    float p[4][3] = { { x, f, r0 }, { x, f, r1 }, { x1, f, r1 }, { x1, f, r0 } }, uv[4][2] = { { x / 20, 1 }, { x / 20, 0 }, { x1 / 20, 0 }, { x1 / 20, 1 } };
    add(T_RUNWAY, p, uv, 0xffffffff);
}
static void side(float x0, float z0, float x1, float z1, uint32_t c) { both(T_SHED, x0, z0, x1, z1, -3, MFLOOR, -3, MFLOOR, c); }

static void make_chunk(int i, int j) {
    float x = i * CELL, z = j * CELL, h = hmap[i][j], r = HROAD, L = CELL;
    nbuild = 0;
    int hidden = (i == 1 && j == 8) || (i >= 8 && i <= 9 && j == 9), dirt = i == 3 && j == 9;
    if (!hidden) floor4(dirt ? T_DIRT : T_CROSS, x - r, z - r, x + r, z + r, h, h, h, h, 0, 0, 0, 0xffffffff);
    int sx = i < GRID && street(i, j, i + 1, j), sz = j < GRID && street(i, j, i, j + 1);
    int fx = j == 9 && (i == 2 || i == 3), fz = i == 3 && j >= 8 && j < GRID;                  /* tracks in the forest */
    if (sx || fx) floor4(sx ? T_ROAD : T_DIRT, x + r, z - r, x + L - r, z + r, h, h, hmap[i + 1][j], hmap[i + 1][j], ROADW, 0, 1, 0xffffffff);
    if (sz && j == CANAL) {
        floor4(T_ROAD, x - r, z + r, x + r, CANAL0, h, h, h, h, 0, ROADW, 0, 0xffffffff); floor4(T_ROAD, x - r, CANAL1, x + r, z + L - r, h, h, h, h, 0, ROADW, 0, 0xffffffff);
        if (!ISDRAW(i)) {
            floor4(T_ROAD, x - r, CANAL0, x + r, CANAL1, h, h, h, h, 0, ROADW, 0, 0xffffffff);
            for (int s = -1; s <= 1; s += 2) both(T_SHED, x + s * r, CANAL0, x + s * r, CANAL1, h - 2, h + 1, h - 2, h + 1, 0xff58b0b0);
        } else for (int s = -1; s <= 1; s += 2) for (int e = 0; e < 2; e++) {                    /* towers */
            float a = x + s * (r + 1.5f), b = e ? CANAL1 + 2 : CANAL0 - 2; Box t = { a - 1.4f, b - 1.4f, a + 1.4f, b + 1.4f, h, h + 8, B_BRICK, 0, 0xffe8a090 };
            for (int k = 0; k < 4; k++) { wall(T_SHED, &t, k, h, h + 8, 8, 8, 0xffe85038, 0); wall(T_INK, &t, k, h, h + 8.15f, 0, 0, INKC, 0.15f); }
            floor4(T_ROOF, t.x0, t.z0, t.x1, t.z1, h + 8, h + 8, h + 8, h + 8, 0, 0, 0, 0xffffc840);
        }
    } else if (sz && !(i == 1 && (j == 7 || j == 8))) floor4(T_ROAD, x - r, z + r, x + r, z + L - r, h, hmap[i][j + 1], hmap[i][j + 1], h, 0, ROADW, 0, 0xffffffff);
    else if (fz) floor4(T_DIRT, x - r, z + r, x + r, z + L - r, h, hmap[i][j + 1], hmap[i][j + 1], h, 0, ROADW, 0, 0xffffffff);
    float e = 1.5f;
    if (i == 0 && j < GRID) quay(x - r - 2 * e, z - r - e, x - r, z - r - e + L + (j == GRID - 1 ? 2 * r + 2 * e : 0), h, 1);
    if (i == GRID && j < GRID) quay(x + r, z - r - e, x + r + 2 * e, z - r - e + L + (j == GRID - 1 ? 2 * r + 2 * e : 0), h, 3);
    if (j == 0 && i < GRID && i >= 7) quay(x - r - e, z - r - 2 * e, x - r - e + L + (i == GRID - 1 ? 2 * r + 2 * e : 0), z - r, h, 2);
    if (j == 0 && i < 7) floor4(T_SAND, x - r - (i ? 0 : 60), -75, x - r + L, -r, 4 - 61 * .09f, 4, 4, 4 - 61 * .09f, 16, 16, 0, 0xffffffff);
    if (j == GRID && i < GRID) quay(x - r - e, z + r, x - r - e + L + (i == GRID - 1 ? 2 * r + 2 * e : 0), z + r + 2 * e, h, 0);
    if (i < GRID && j < GRID) {
        const Cell *c = &city[i][j];
        float a = hmap[i][j], b = hmap[i][j + 1], d = hmap[i + 1][j + 1], f = hmap[i + 1][j], w = CELL - ROADW;
        int n = a == b && b == d && d == f ? 1 : 4, tex = c->district == D_PARK || c->district == D_FOREST ? T_GRASS : T_WALK;
#define BL(u, v) ((a + (f - a) * (u)) * (1 - (v)) + (b + (d - b) * (u)) * (v))
        if (c->district == D_CANAL) {
            floor4(T_GRASS, x + r, z + r, x + r + w, CANAL0, h, h, h, h, 11, 11, 0, 0xffffffff); floor4(T_GRASS, x + r, CANAL1, x + r + w, z + r + w, h, h, h, h, 11, 11, 0, 0xffffffff);
            side(x - r, CANAL0, x + L - r, CANAL0, 0xffc0b0b8); side(x - r, CANAL1, x + L - r, CANAL1, 0xff9088b0);
        } else if (c->district == D_AIRPORT) { if (j == 8) airport_chunk(i); }
        else if (c->district != D_MOUNTAIN) for (int p = 0; p < n; p++) for (int q = 0; q < n; q++) {
            float u0 = (float)p / n, u1 = (p + 1.0f) / n, v0 = (float)q / n, v1 = (q + 1.0f) / n;
            floor4(tex, x + r + w * u0, z + r + w * v0, x + r + w * u1, z + r + w * v1, BL(u0, v0), BL(u0, v1), BL(u1, v1), BL(u1, v0),
                   tex == T_GRASS ? 11 : 8.25f, tex == T_GRASS ? 11 : 8.25f, 0, c->district == D_HARBOUR || c->district == D_INDUSTRY ? 0xffb8b4c8 : 0xffffffff);
        }
        if (c->district == D_GARAGE) parking(i, j);
        for (int k = 0; k < c->nbox; k++) building(&c->box[k], i * 5 + j * 3 + k);
        for (int k = 0; k < NSHOP; k++) if ((int)(shops[k][0] / CELL) == i && (int)(shops[k][2] / CELL) == j) {
            float a = shops[k][0] - 7, b = a + 14, zf = shops[k][2] - 9.4f, y0 = c->box[c->nbox - 1].y1 - 0.05f, y1 = y0 + 3.5f, u[4][2] = { { 0, 1 }, { 0, 0 }, { 1, 0 }, { 1, 1 } };
            float p[4][3] = { { a, y0, zf }, { a, y1, zf }, { b, y1, zf }, { b, y0, zf } }, q[4][3] = { { b, y0, zf + 0.3f }, { b, y1, zf + 0.3f }, { a, y1, zf + 0.3f }, { a, y0, zf + 0.3f } };
            add(T_SPRAY, p, u, 0xffffffff); add(T_SHED, q, u, 0xff48b8b0);
        }
        for (int k = 0; k < c->nramp; k++) ramp(&c->ramp[k]);
    }
    finish_chunk(&chunks[i][j], x + CELL / 2 - r, z + CELL / 2 - r, j == 8 && i >= 7 ? 260 : 118);
}

/* --------------------------------------------------------------- cars */
enum { C_PAINT, C_GLASS, C_DARK, C_LIGHT, C_TAIL, C_RIM, C_TRIM, C_STRIPE, NMAT };
typedef struct { float p[3], n[3]; } MV;
typedef struct { uint8_t v[4], mat; float n[3], d; } MQ;       /* n, d: whoever is below this plane does not see the front */
#define MAXMESH 252
typedef struct { int nv, nq; MV v[MAXMESH]; MQ q[MAXMESH]; } Mesh;
static Mesh model[NMODEL], detail[NMODEL], wheel, rim, cube, plane, thing[NOBJ];     /* detail and rim: only seen from near */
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
static void bx(Mesh *m, float x0, float y0, float z0, float x1, float y1, float z1, int mat) {       /* a box */
    int a = m->nv;
    for (int k = 0; k < 8; k++) mv(m, k & 1 ? x1 : x0, k & 2 ? y1 : y0, k & 4 ? z1 : z0);
    static const uint8_t f[6][4] = { { 5, 7, 6, 4 }, { 0, 2, 3, 1 }, { 1, 3, 7, 5 }, { 4, 6, 2, 0 }, { 2, 6, 7, 3 }, { 4, 0, 1, 5 } };
    for (int k = 0; k < 6; k++) mq(m, a + f[k][0], a + f[k][1], a + f[k][2], a + f[k][3], mat);
}
static void tube(Mesh *m, const float (*ring)[2], const uint8_t *mat, int n, int alt) {              /* eight sides; height, radius; alt: every other side */
    int a = m->nv;
    for (int l = 0; l < n; l++) for (int k = 0; k < 8; k++) mv(m, ring[l][1] * cosf(k * PI / 4), ring[l][0], ring[l][1] * sinf(k * PI / 4));
    for (int l = 0; l + 1 < n; l++) for (int k = 0; k < 8; k++) { int e = (k + 1) & 7; mq(m, a + l * 8 + k, a + l * 8 + 8 + k, a + l * 8 + 8 + e, a + l * 8 + e, alt >= 0 && (k & 1) ? alt : mat[l]); }
    a += n * 8 - 8;
    for (int k = 0; k < 3; k++) mq(m, a, a + ((2 * k + 3) & 7), a + 2 * k + 2, a + 2 * k + 1, mat[n - 1]);
}
static void disc(Mesh *m, float y, float r, float z, int back, int mat) {                             /* octagon facing -z, or +z */
    int a = m->nv;
    for (int k = 0; k < 8; k++) mv(m, r * sinf(k * PI / 4 + PI / 8) * (back ? -1 : 1), y + r * cosf(k * PI / 4 + PI / 8), z);
    for (int k = 0; k < 3; k++) mq(m, a, a + 2 * k + 1, a + 2 * k + 2, a + ((2 * k + 3) & 7), mat);
}
static void normals(Mesh *m) {
    if (m->nv > MAXMESH || m->nq > MAXMESH) printf("DD a mesh is too big: %d %d\n", m->nv, m->nq);
    for (int i = 0; i < m->nq; i++) {
        MQ *q = &m->q[i]; float *a = m->v[q->v[0]].p, *b = m->v[q->v[1]].p, *c = m->v[q->v[2]].p, *d = m->v[q->v[3]].p, u[3], w[3], n[3];
        for (int k = 0; k < 3; k++) { u[k] = c[k] - a[k]; w[k] = d[k] - b[k]; }
        /* left-handed, clockwise from outside */
        n[0] = u[1] * w[2] - u[2] * w[1]; n[1] = u[2] * w[0] - u[0] * w[2]; n[2] = u[0] * w[1] - u[1] * w[0];
        float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-6f;
        q->d = 1e9f; for (int k = 0; k < 3; k++) q->n[k] = n[k] / l;
        for (int e = 0; e < 4; e++) { const float *o = m->v[q->v[e]].p; q->d = fminf(q->d, o[0] * q->n[0] + o[1] * q->n[1] + o[2] * q->n[2]); }
        if (fabsf((a[0] - b[0]) * q->n[0] + (a[1] - b[1]) * q->n[1] + (a[2] - b[2]) * q->n[2]) > 0.02f) q->d = -1e9f;         /* bent: the triangles are asked one by one */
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
/* ---- what only shows from near: seams, pillars, arches, grille, plates, stripes */
typedef struct { const float (*s)[6]; int n; } Body;
static void section(const Body *b, float z, float o[6]) {
    int i = 0; while (i < b->n - 2 && z > b->s[i + 1][0]) i++;
    float t = clampf((z - b->s[i][0]) / (b->s[i + 1][0] - b->s[i][0]), 0, 1);
    for (int k = 0; k < 6; k++) o[k] = b->s[i][k] + (b->s[i + 1][k] - b->s[i][k]) * t;
}
static float flank(const Body *b, float z, float y) {               /* half width of the body there */
    float o[6]; section(b, z, o);
    float mid = o[2] + (o[3] - o[2]) * 0.45f, w = o[1];
    if (y < mid) return w * (0.94f + 0.06f * clampf((y - o[2]) / (mid - o[2]), 0, 1));
    if (y < o[3]) return w * (1 - 0.05f * (y - mid) / (o[3] - mid));
    return w * 0.95f + (o[5] - w * 0.95f) * clampf((y - o[3]) / (o[4] - o[3]), 0, 1);
}
/* on both flanks; p: z, y from rear bottom, rear top, front top, front bottom; x: fixed half width or 0 */
static void patch(Mesh *m, const Body *b, const float (*p)[2], float x, int mat) {
    for (int s = -1; s <= 1; s += 2) {
        int a = m->nv;
        for (int k = 0; k < 4; k++) { const float *q = p[s > 0 ? k : 3 - k]; mv(m, s * (x > 0 ? x : flank(b, q[0], q[1]) + 0.012f), q[1], q[0]); }
        mq(m, a, a + 1, a + 2, a + 3, mat);
    }
}
static void strip(Mesh *m, const Body *b, float z0, float y0, float z1, float y1, float w, int mat) { /* an upright strip */
    float p[4][2] = { { z0 - w, y0 }, { z1 - w, y1 }, { z1 + w, y1 }, { z0 + w, y0 } }; patch(m, b, p, 0, mat);
}
static void lengthwise(Mesh *m, const Body *b, float z0, float z1, float y0, float y1, int mat) {
    float p[4][2] = { { z0, y0 }, { z0, y1 }, { z1, y1 }, { z1, y0 } }; patch(m, b, p, 0, mat);
}
static void details(int k, const float (*s)[6], int n, const float *seam, int nseam, const float *pillar, int npillar) {
    Mesh *m = &detail[k]; Body b = { s, n }; float o[6], front = s[n - 1][0], rear = s[0][0];
    for (int i = 0; i < nseam; i++) {
        section(&b, seam[i], o); float mid = o[2] + (o[3] - o[2]) * 0.45f;
        strip(m, &b, seam[i], o[2] + 0.06f, seam[i], mid, 0.012f, C_DARK); strip(m, &b, seam[i], mid, seam[i], o[3], 0.012f, C_DARK);
        if (i) { section(&b, seam[i] + 0.16f, o); lengthwise(m, &b, seam[i] + 0.07f, seam[i] + 0.25f, o[3] - 0.13f, o[3] - 0.09f, C_RIM); }
    }
    for (int i = 0; i < npillar; i++) { section(&b, pillar[i], o); strip(m, &b, pillar[i], o[3], pillar[i], o[4], 0.045f, C_PAINT); }
    if (k != M_TRUCK && k < M_FIRE) for (int w = 1; w <= 2; w++) {                 /* wheel arches */
        float z = wheelpos[k][w], x = wheelpos[k][0] + 0.115f, a[5][2]; section(&b, z, o); x = fmaxf(x, o[1] + 0.008f);
        for (int e = 0; e < 5; e++) { a[e][0] = z - 0.43f * cosf(e * PI / 4); a[e][1] = 0.34f + 0.43f * sinf(e * PI / 4); }
        for (int e = 0; e < 4; e++) { float p[4][2] = { { a[e][0], 0.2f }, { a[e][0], a[e][1] }, { a[e + 1][0], a[e + 1][1] }, { a[e + 1][0], 0.2f } }; patch(m, &b, p, x, C_DARK); }
    }
    for (int i = 0; i + 1 < n; i++) {                                /* two stripes over the bonnet, roof and boot */
        int ca = s[i][4] - s[i][3] > 0.3f, cb = s[i + 1][4] - s[i + 1][3] > 0.3f;
        if (ca != cb || k == M_VAN || k == M_TRUCK || k >= M_OFFICE) continue;
        for (int e = -1; e <= 1; e += 2) {
            float x0 = e * 0.24f - 0.1f, x1 = e * 0.24f + 0.1f; int a = m->nv;
            mv(m, x0, s[i][4] + 0.012f, s[i][0]); mv(m, x0, s[i + 1][4] + 0.012f, s[i + 1][0]); mv(m, x1, s[i + 1][4] + 0.012f, s[i + 1][0]); mv(m, x1, s[i][4] + 0.012f, s[i][0]);
            mq(m, a, a + 1, a + 2, a + 3, C_STRIPE);
        }
    }
    float w = s[n - 1][1] * 0.38f, h = s[n - 1][3] - s[n - 1][2], y = s[n - 1][2];
    panel(m, -w, y + h * 0.35f, w, y + h * 0.85f, front + 0.02f, C_DARK);                /* grille */
    for (int i = 0; i < 2; i++) panel(m, -w * 0.94f, y + h * (0.46f + 0.18f * i), w * 0.94f, y + h * (0.51f + 0.18f * i), front + 0.03f, C_RIM);
    y = s[0][2]; h = s[0][3] - y;
    panel(m, -s[0][1] * 0.9f, y + 0.02f, s[0][1] * 0.9f, y + h * 0.2f, rear - 0.02f, C_DARK);       /* bumper, plate, exhausts */
    panel(m, -0.25f, y + h * 0.36f, 0.25f, y + h * 0.36f + 0.13f, rear - 0.035f, C_RIM); panel(m, -0.2f, y + h * 0.36f + 0.045f, 0.2f, y + h * 0.36f + 0.085f, rear - 0.045f, C_DARK);
    bx(m, 0.42f, y - 0.03f, rear - 0.09f, 0.54f, y + 0.06f, rear + 0.05f, C_RIM);
    if (k != M_VAN && k != M_TRUCK && k < M_OFFICE) bx(m, -0.54f, y - 0.03f, rear - 0.09f, -0.42f, y + 0.06f, rear + 0.05f, C_RIM);
    for (int i = 0; i + 1 < n; i++) if (s[i][4] - s[i][3] < 0.3f && s[i + 1][4] - s[i + 1][3] > 0.3f)       /* rear window: louvres or heating wires */
        for (int e = 1; e <= 4; e++) {
            float t0 = e * 0.2f - 0.01f, t1 = t0 + (k == M_MUSCLE ? 0.09f : 0.025f), P[2][3]; int a = m->nv;
            for (int q = 0; q < 2; q++) { float t = q ? t1 : t0; P[q][0] = (s[i][5] + (s[i + 1][5] - s[i][5]) * t) * 0.86f; P[q][1] = s[i][4] + (s[i + 1][4] - s[i][4]) * t + 0.015f; P[q][2] = s[i][0] + (s[i + 1][0] - s[i][0]) * t - 0.01f; }
            mv(m, -P[0][0], P[0][1], P[0][2]); mv(m, -P[1][0], P[1][1], P[1][2]); mv(m, P[1][0], P[1][1], P[1][2]); mv(m, P[0][0], P[0][1], P[0][2]);
            mq(m, a, a + 1, a + 2, a + 3, k == M_MUSCLE ? C_DARK : C_TRIM);
        }
}
static void mirrors(int k, float x, float y, float z) { for (int s = -1; s <= 1; s += 2) bx(&model[k], s > 0 ? x : -x - 0.2f, y, z - 0.05f, s > 0 ? x + 0.2f : -x, y + 0.13f, z + 0.07f, C_PAINT); }
/* people from boxes: six poses for walking, two with raised arms */
static void limb(Mesh *m, float x0, float y0, float z0, float x1, float y1, float z1, float w, float d, int mat) {     /* from the lower to the upper end */
    float dy = y1 - y0, dz = z1 - z0, l = 1 / sqrtf(dy * dy + dz * dz + 1e-6f); int a = m->nv;
    for (int k = 0; k < 8; k++) { float s = k & 4 ? d : -d; mv(m, (k & 2 ? x1 : x0) + (k & 1 ? w : -w), (k & 2 ? y1 : y0) - dz * l * s, (k & 2 ? z1 : z0) + dy * l * s); }
    static const uint8_t f[6][4] = { { 5, 7, 6, 4 }, { 0, 2, 3, 1 }, { 1, 3, 7, 5 }, { 4, 6, 2, 0 }, { 2, 6, 7, 3 }, { 4, 0, 1, 5 } };
    for (int k = 0; k < 6; k++) mq(m, a + f[k][0], a + f[k][1], a + f[k][2], a + f[k][3], mat);
}
#define NPOSE 10             /* 0..5 walking, 6, 7 arms up, 8, 9 a zombie */
static Mesh folk[NPK][NPOSE], ghost;
static void person(Mesh *m, int kind, int pose) {      /* paint: top, glass: skin, dark: hair and shoes, rim: extra, trim: trousers, stripe: second colour */
    int zo = pose >= 8, up = pose >= 6 && !zo, sk = kind == N_SKATER, gr = kind == N_GRANNY, wo = kind == N_WOMAN;
    float a = up || zo ? (pose - 6) * PI + PI / 2 : pose * PI / 3, lean = sk ? 0.24f : kind == N_JOGGER || up ? 0.1f : gr ? 0.12f : 0, amp = kind == N_JOGGER || up ? 0.42f : gr ? 0.14f : 0.28f;
    if (gr && up) { amp = 0.12f; lean = 0; }
    if (zo) { amp = 0.22f; lean = 0.16f; }
    for (int s = -1; s <= 1; s += 2) {
        float q = sinf(a) * s, x = 0.11f * s, fx = x, fz = q * amp, fy = 0.1f + 0.12f * fmaxf(0, cosf(a) * s) * (amp > 0.2f);
        if (sk) { fx = s * (0.13f + 0.22f * fmaxf(0, q)); fz = -0.34f * fmaxf(0, q); fy = 0.2f + 0.08f * fmaxf(0, q); }
        if (gr) limb(m, fx, fy, fz, x, 0.4f, 0, 0.05f, 0.05f, C_GLASS);
        else if (sk) { limb(m, fx, fy, fz, x * 1.1f, 0.6f, 0.08f, 0.06f, 0.06f, C_GLASS); limb(m, x * 1.1f, 0.55f, 0.08f, x, 0.95f, -0.02f, 0.13f, 0.13f, C_TRIM); }
        else limb(m, fx, fy, fz, x, 0.88f, 0, wo ? 0.055f : 0.085f, wo ? 0.055f : 0.09f, wo ? C_GLASS : C_TRIM);
        bx(m, fx - 0.075f, fy - 0.1f, fz - 0.1f, fx + 0.075f, fy + 0.03f, fz + 0.19f, sk ? C_RIM : C_DARK);
        if (sk) bx(m, fx - 0.03f, fy - 0.2f, fz - 0.13f, fx + 0.03f, fy - 0.1f, fz + 0.22f, C_STRIPE);           /* a row of wheels */
        float hx = 0.33f * s, hy = 0.92f, hz2 = lean - q * amp * 0.9f;
        if (kind == N_JOGGER) { hy = 1.1f; hz2 = lean + 0.18f - q * 0.25f; }
        if (sk) { hx = 0.5f * s; hy = 1.12f; hz2 = lean - q * 0.3f; }
        if (up && !(gr && s < 0)) { hx = 0.36f * s; hy = gr ? 1.86f : 1.88f + 0.06f * q; hz2 = lean; if (gr) hx = 0.02f; }
        if (zo) { hx = 0.24f * s; hy = 1.42f + 0.08f * s * (pose == 8 ? 1 : -1); hz2 = lean + 0.62f; }
        if (hy > 1.36f) limb(m, 0.25f * s, 1.32f, lean, hx, hy, hz2, 0.055f, 0.055f, C_PAINT); else limb(m, hx, hy, hz2, 0.25f * s, 1.36f, lean, 0.055f, 0.06f, C_PAINT);
        bx(m, hx - 0.06f, hy - 0.07f, hz2 - 0.06f, hx + 0.06f, hy + 0.06f, hz2 + 0.06f, C_GLASS);
        if (s > 0 && !up && !zo && kind == N_CLERK) bx(m, hx - 0.05f, hy - 0.38f, hz2 - 0.22f, hx + 0.05f, hy - 0.06f, hz2 + 0.22f, C_DARK);                /* briefcase */
        if (s > 0 && !up && !zo && wo) bx(m, hx - 0.06f, hy - 0.32f, hz2 - 0.14f, hx + 0.06f, hy - 0.08f, hz2 + 0.14f, C_STRIPE);                             /* shopping */
        if (s > 0 && !up && gr) limb(m, hx, 0.12f, hz2 + 0.12f, hx, hy, hz2, 0.045f, 0.045f, C_STRIPE);                                               /* umbrella, still closed */
    }
    static const float skirt[][2] = { { 0.32f, 0.3f }, { 0.95f, 0.19f } }, mini[][2] = { { 0.58f, 0.25f }, { 0.95f, 0.17f } }; static const uint8_t cloth[] = { C_TRIM, C_TRIM };
    if (gr) tube(m, skirt, cloth, 2, -1); else if (wo) tube(m, mini, cloth, 2, -1);
    limb(m, 0, 0.86f, 0, 0, 1.42f, lean, wo ? 0.17f : 0.21f, 0.125f, C_PAINT);
    float z = lean + 0.02f, big = gr ? 0.15f : 0.16f;
    bx(m, -big, 1.45f, z - big, big, 1.79f, z + big, C_GLASS);
    int hair = gr ? C_RIM : C_DARK;
    bx(m, -big - 0.02f, 1.7f, z - big - 0.03f, big + 0.02f, 1.85f, z + big * 0.7f, hair); bx(m, -big - 0.02f, wo ? 1.4f : 1.58f, z - big - 0.03f, big + 0.02f, 1.72f, z - big * 0.4f, hair);
    panel(m, -0.1f, 1.61f, -0.04f, 1.67f, z + big + 0.012f, C_DARK); panel(m, 0.04f, 1.61f, 0.1f, 1.67f, z + big + 0.012f, C_DARK);               /* eyes */
    if (up && !gr) panel(m, -0.05f, 1.49f, 0.05f, 1.57f, z + big + 0.012f, C_DARK);
    if (gr) { bx(m, -0.08f, 1.82f, z - 0.16f, 0.08f, 1.96f, z, C_RIM); panel(m, -0.13f, 1.58f, 0.13f, 1.6f, z + big + 0.02f, C_DARK); }            /* bun and glasses */
    if (kind == N_CLERK) panel(m, -0.035f, 1.0f, 0.035f, 1.38f, lean + 0.15f, C_STRIPE);
    if (kind == N_WALKER) { bx(m, -0.19f, 1.76f, z - 0.18f, 0.19f, 1.9f, z + 0.18f, C_STRIPE); bx(m, -0.15f, 1.76f, z + 0.16f, 0.15f, 1.8f, z + 0.34f, C_STRIPE); }
    if (kind == N_JOGGER) bx(m, -0.18f, 1.7f, z - 0.19f, 0.18f, 1.76f, z + 0.18f, C_STRIPE);
    if (sk) {                                          /* big headphones, goggles, rucksack */
        for (int s = -1; s <= 1; s += 2) bx(m, s * 0.21f - 0.05f, 1.52f, z - 0.09f, s * 0.21f + 0.05f, 1.72f, z + 0.09f, C_RIM);
        bx(m, -0.24f, 1.84f, z - 0.05f, 0.24f, 1.92f, z + 0.05f, C_RIM); bx(m, -0.17f, 1.6f, z + 0.1f, 0.17f, 1.7f, z + 0.2f, C_STRIPE); bx(m, -0.16f, 0.98f, lean - 0.38f, 0.16f, 1.36f, lean - 0.12f, C_STRIPE);
    }
    if (gr && up) {
        static const float roof[][2] = { { 2.42f, 1.0f }, { 2.7f, 0.62f }, { 2.84f, 0.06f } }; static const uint8_t rm[] = { C_STRIPE, C_STRIPE, C_DARK };
        limb(m, 0.02f, 1.7f, 0, 0.0f, 2.95f, 0, 0.025f, 0.025f, C_DARK); tube(m, roof, rm, 3, C_PAINT);
        int v = m->nv; for (int k = 0; k < 8; k++) mv(m, 0.99f * cosf(k * PI / 4), 2.42f, 0.99f * sinf(k * PI / 4)); for (int k = 0; k < 3; k++) mq(m, v + 2 * k + 1, v + 2 * k + 2, v + ((2 * k + 3) & 7), v, C_TAIL);      /* the underside, never in the shade */
    }
    if (gr) for (int i = 0; i < m->nv; i++) m->v[i].p[1] *= 0.9f;
    normals(m);
}
static void make_people(void) {
    for (int k = 0; k < NPK; k++) for (int p = 0; p < NPOSE; p++) person(&folk[k][p], k, p);
    static const float body[][2] = { { 0.1f, 0.36f }, { 0.35f, 0.27f }, { 1.15f, 0.26f }, { 1.45f, 0.1f } }; static const uint8_t bm[] = { C_RIM, C_RIM, C_RIM, C_RIM };
    tube(&ghost, body, bm, 4, -1);
    for (int s = -1; s <= 1; s += 2) { limb(&ghost, s * 0.25f, 0.8f, -0.1f, s * 0.62f, 1.3f, -0.25f, 0.16f, 0.03f, C_RIM); bx(&ghost, s * 0.09f - 0.03f, 1.0f, 0.22f, s * 0.09f + 0.03f, 1.12f, 0.29f, C_DARK); }
    for (int s = -1; s <= 1; s += 2) { bx(&ghost, s * 0.2f - 0.03f, 1.66f, -0.23f, s * 0.2f + 0.03f, 1.7f, 0.23f, C_LIGHT); bx(&ghost, -0.23f, 1.66f, s * 0.2f - 0.03f, 0.23f, 1.7f, s * 0.2f + 0.03f, C_LIGHT); }
    normals(&ghost);
}
static void make_things(void) {
    static const float cone[][2] = { { 0.05f, 0.2f }, { 0.25f, 0.15f }, { 0.42f, 0.11f }, { 0.72f, 0.04f } }, bin[][2] = { { 0, 0.26f }, { 0.8f, 0.32f }, { 0.82f, 0.36f }, { 0.98f, 0.26f } },
        hyd[][2] = { { 0, 0.22f }, { 0.1f, 0.15f }, { 0.55f, 0.15f }, { 0.6f, 0.2f }, { 0.8f, 0.08f } }, para[][2] = { { 2.05f, 1.6f }, { 2.45f, 0.9f }, { 2.65f, 0.08f } };
    static const uint8_t mc[] = { C_PAINT, C_RIM, C_PAINT, C_PAINT }, mb[] = { C_PAINT, C_DARK, C_DARK, C_DARK }, mh[] = { C_DARK, C_PAINT, C_RIM, C_PAINT, C_PAINT }, mp[] = { C_PAINT, C_PAINT, C_PAINT };
    Mesh *m = thing;
    bx(&m[O_CONE], -0.24f, 0, -0.24f, 0.24f, 0.06f, 0.24f, C_DARK); tube(&m[O_CONE], cone, mc, 4, -1);
    tube(&m[O_BIN], bin, mb, 4, -1); tube(&m[O_HYDRANT], hyd, mh, 5, -1); bx(&m[O_HYDRANT], -0.26f, 0.36f, -0.07f, 0.26f, 0.5f, 0.07f, C_RIM);
    bx(&m[O_WARN], -0.04f, 0, -0.03f, 0.04f, 2.0f, 0.03f, C_DARK);
    for (int e = 0; e < 3; e++) {                       /* triangle: edge, face, back */
        float r = e == 1 ? 0.42f : 0.62f, z = e == 0 ? -0.05f : e == 1 ? -0.07f : 0.05f, x = e == 2 ? -r : r; int a = m[O_WARN].nv;
        mv(&m[O_WARN], -x * 0.9f, 1.75f - r * 0.5f, z); mv(&m[O_WARN], -x * 0.03f, 1.75f + r, z); mv(&m[O_WARN], x * 0.03f, 1.75f + r, z); mv(&m[O_WARN], x * 0.9f, 1.75f - r * 0.5f, z);
        mq(&m[O_WARN], a, a + 1, a + 2, a + 3, e == 1 ? C_RIM : e ? C_DARK : C_PAINT);
    }
    panel(&m[O_WARN], -0.04f, 1.74f, 0.04f, 1.98f, -0.08f, C_DARK); panel(&m[O_WARN], -0.04f, 1.6f, 0.04f, 1.68f, -0.08f, C_DARK);
    bx(&m[O_SIGN], -0.04f, 0, -0.03f, 0.04f, 2.1f, 0.03f, C_DARK);
    disc(&m[O_SIGN], 2.1f, 0.45f, -0.05f, 0, C_PAINT); disc(&m[O_SIGN], 2.1f, 0.32f, -0.07f, 0, C_RIM); disc(&m[O_SIGN], 2.1f, 0.45f, 0.05f, 1, C_TRIM);
    panel(&m[O_SIGN], -0.2f, 2.05f, 0.2f, 2.15f, -0.085f, C_DARK);
    for (int k = -1; k <= 1; k += 2) { bx(&m[O_BARRIER], k * 0.8f - 0.05f, 0, -0.3f, k * 0.8f + 0.05f, 0.08f, 0.3f, C_DARK); bx(&m[O_BARRIER], k * 0.8f - 0.04f, 0.08f, -0.04f, k * 0.8f + 0.04f, 1.1f, 0.04f, C_DARK); }
    for (int k = 0; k < 6; k++) bx(&m[O_BARRIER], -1.08f + k * 0.36f, 0.72f, -0.07f, -0.72f + k * 0.36f, 1.02f, 0.02f, k & 1 ? C_RIM : C_PAINT);
    for (int k = -1; k <= 1; k += 2) bx(&m[O_BENCH], k * 0.8f - 0.05f, 0, -0.25f, k * 0.8f + 0.05f, 0.42f, 0.28f, C_DARK);
    bx(&m[O_BENCH], -1, 0.42f, -0.28f, 1, 0.5f, 0.22f, C_PAINT); bx(&m[O_BENCH], -1, 0.62f, 0.24f, 1, 0.95f, 0.31f, C_PAINT);
    bx(&m[O_PALLET], -0.7f, 0, -0.7f, 0.7f, 0.14f, 0.7f, C_DARK); bx(&m[O_PALLET], -0.62f, 0.14f, -0.62f, 0.02f, 0.75f, 0.6f, C_PAINT); bx(&m[O_PALLET], 0.05f, 0.14f, -0.6f, 0.64f, 0.7f, 0.62f, C_RIM);
    bx(&m[O_PALLET], -0.4f, 0.75f, -0.4f, 0.3f, 1.3f, 0.35f, C_TRIM);
    bx(&m[O_PARASOL], -0.05f, 0, -0.05f, 0.05f, 2.4f, 0.05f, C_RIM); tube(&m[O_PARASOL], para, mp, 3, C_RIM);
    { Mesh *q = &m[O_PARASOL]; int a = q->nv; for (int k = 0; k < 8; k++) mv(q, 1.58f * cosf(k * PI / 4), 2.05f, 1.58f * sinf(k * PI / 4)); for (int k = 0; k < 3; k++) mq(q, a + 2 * k + 1, a + 2 * k + 2, a + ((2 * k + 3) & 7), a, C_TRIM); }
    for (int k = 0; k < O_PARKED; k++) normals(&m[k]);
}
#define LOFTP(a) loft(&plane, a, sizeof a / sizeof a[0], 0)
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
    static const float office[][6] = { { -2.3f, .84f, .4f, .84f, .94f, .74f }, { -1.9f, .93f, .24f, .88f, .97f, .78f }, { -1.15f, .94f, .22f, .87f, 1.42f, .62f },
        { .1f, .94f, .22f, .85f, 1.46f, .63f }, { .95f, .92f, .22f, .82f, .92f, .74f }, { 2.0f, .88f, .24f, .7f, .77f, .7f }, { 2.25f, .76f, .34f, .58f, .62f, .62f } };
    static const float fcab[][6] = { { 1.9f, 1.18f, .5f, 1.6f, 2.55f, 1.08f }, { 3.7f, 1.18f, .45f, 1.6f, 2.55f, 1.08f }, { 4.05f, 1.12f, .5f, 1.5f, 1.62f, 1.02f } };
    static const float fbox[][6] = { { -4.0f, 1.2f, .65f, 2.5f, 2.6f, 1.14f }, { 1.8f, 1.2f, .65f, 2.5f, 2.6f, 1.14f } };
    static const float tcab[][6] = { { 3.4f, 1.18f, .5f, 1.6f, 2.8f, 1.06f }, { 4.7f, 1.18f, .45f, 1.6f, 2.8f, 1.06f }, { 5.3f, 1.16f, .45f, 1.5f, 1.62f, 1.06f }, { 5.5f, 1.05f, .5f, 1.35f, 1.45f, 1.0f } };
    static const float tank[][6] = { { -5.4f, .7f, 1.5f, 2.6f, 2.7f, .4f }, { -5.1f, 1.15f, 1.0f, 2.7f, 3.15f, .62f }, { 2.7f, 1.15f, 1.0f, 2.7f, 3.15f, .62f }, { 3.0f, .7f, 1.5f, 2.6f, 2.7f, .4f } };
#define LOFT(k, a, g) loft(&model[k], a, sizeof a / sizeof a[0], g)
    LOFT(M_COUPE, coupe, 1); LOFT(M_MUSCLE, muscle, 1); LOFT(M_WEDGE, wedge, 1); LOFT(M_HATCH, hatch, 1); LOFT(M_VAN, van, 1); LOFT(M_TRUCK, cab, 1); LOFT(M_TRUCK, load, 0); LOFT(M_FIRE, fcab, 1); LOFT(M_FIRE, fbox, 0); LOFT(M_TANKER, tcab, 1); LOFT(M_TANKER, tank, 0); lights(&model[M_FIRE], 1.1f, 4.05f, -4.0f, .85f, .72f); lights(&model[M_TANKER], 1.1f, 5.5f, -5.4f, .8f, 1.55f);
    LOFT(M_OFFICE, office, 1); lights(&model[M_OFFICE], .74f, 2.25f, -2.3f, .42f, .66f);
    lights(&model[M_COUPE], .7f, 2.1f, -2.1f, .37f, .62f); lights(&model[M_MUSCLE], .84f, 2.4f, -2.35f, .54f, .66f); lights(&model[M_WEDGE], .8f, 2.2f, -2.05f, .2f, .64f);
    lights(&model[M_HATCH], .72f, 1.95f, -1.9f, .44f, .66f); lights(&model[M_VAN], .8f, 2.4f, -2.4f, .58f, .8f); lights(&model[M_TRUCK], 1.0f, 3.6f, -3.6f, .8f, .55f);
    /* wings */
    static const float wing[][6] = { { -2.15f, .86f, 1.16f, 1.19f, 1.22f, .8f }, { -1.8f, .86f, 1.14f, 1.17f, 1.2f, .8f } };
    LOFT(M_COUPE, wing, 0); LOFT(M_WEDGE, wing, 0);
    static const float wp[NMODEL][3] = { { .84f, 1.3f, -1.3f }, { .9f, 1.45f, -1.4f }, { .9f, 1.35f, -1.25f }, { .8f, 1.25f, -1.2f }, { .86f, 1.5f, -1.5f }, { 1.0f, 2.6f, -2.3f }, { .84f, 1.4f, -1.4f }, { 1.04f, 2.9f, -2.6f }, { 1.04f, 4.3f, -4.2f } };
    memcpy(wheelpos, wp, sizeof wp);
    static const float se[NMODEL][3] = { { .6f, -.55f }, { .38f, -.85f }, { .62f, -.42f }, { .66f, -.18f, -.95f }, { 1.35f, .35f, -.85f }, { 2.86f, 2.0f }, { .66f, -.18f, -1.0f }, { 3.6f, 2.7f }, { 4.6f, 3.7f } };
    static const float pi[NMODEL][3] = { { -.52f }, { -.8f }, { -.38f }, { -.16f, -.92f }, { .38f, -.7f, -1.7f }, { 2.0f }, { -.16f, -.95f }, { 2.7f }, { 3.8f } };
#define DETAIL(k, a, n, p) details(k, a, sizeof a / sizeof a[0], se[k], n, pi[k], p)
    DETAIL(M_COUPE, coupe, 2, 1); DETAIL(M_MUSCLE, muscle, 2, 1); DETAIL(M_WEDGE, wedge, 2, 1); DETAIL(M_HATCH, hatch, 3, 2); DETAIL(M_VAN, van, 3, 3); DETAIL(M_TRUCK, cab, 2, 1); DETAIL(M_OFFICE, office, 3, 2); DETAIL(M_FIRE, fcab, 2, 1); DETAIL(M_TANKER, tcab, 2, 1);
    mirrors(M_COUPE, .88f, .82f, .62f); mirrors(M_MUSCLE, .92f, .9f, .4f); mirrors(M_WEDGE, .9f, .72f, .66f); mirrors(M_HATCH, .84f, .88f, .72f); mirrors(M_VAN, .9f, 1.06f, 1.38f); mirrors(M_TRUCK, 1.1f, 1.6f, 3.0f); mirrors(M_OFFICE, .88f, .86f, .74f); mirrors(M_FIRE, 1.16f, 1.7f, 3.8f); mirrors(M_TANKER, 1.16f, 1.8f, 4.9f);
    for (int s = -1; s <= 1; s += 2) bx(&model[M_FIRE], s * .42f - .05f, 2.8f, -4.3f, s * .42f + .05f, 2.92f, 3.2f, C_RIM);                          /* the ladder */
    for (int k = 0; k < 7; k++) bx(&model[M_FIRE], -.4f, 2.82f, -3.9f + k * 1.1f, .4f, 2.9f, -3.8f + k * 1.1f, C_RIM);
    bx(&model[M_FIRE], -.3f, 2.6f, -1.2f, .3f, 2.82f, -.6f, C_DARK); bx(&model[M_TANKER], -.5f, .72f, -5.0f, .5f, 1.02f, 3.4f, C_DARK); bx(&model[M_TANKER], -.25f, 3.1f, -1.4f, .25f, 3.3f, -.9f, C_DARK);
    { Body b = { fbox, 2 }; lengthwise(&detail[M_FIRE], &b, -3.9f, 1.7f, 1.5f, 1.72f, C_STRIPE); for (int k = 0; k < 3; k++) lengthwise(&detail[M_FIRE], &b, -3.6f + k * 1.8f, -2.2f + k * 1.8f, 1.85f, 2.4f, C_RIM); panel(&detail[M_FIRE], -1.0f, .8f, 1.0f, 2.3f, -4.02f, C_RIM); }
    { Body b = { tank, 4 }; lengthwise(&detail[M_TANKER], &b, -4.6f, 2.4f, 1.9f, 2.15f, C_STRIPE); }
    for (int s = -1; s <= 1; s += 2) for (int k = 0; k < 2; k++) bx(&model[k ? M_WEDGE : M_COUPE], s * .6f - .04f, .92f, -2.05f, s * .6f + .04f, 1.16f, -1.9f, C_DARK);
    bx(&model[M_MUSCLE], -.3f, .92f, .95f, .3f, 1.08f, 1.65f, C_PAINT); panel(&detail[M_MUSCLE], -.25f, .97f, .25f, 1.06f, 1.67f, C_DARK);          /* scoop */
    for (int s = -1; s <= 1; s += 2) bx(&model[M_HATCH], s * .52f - .03f, 1.47f, -1.4f, s * .52f + .03f, 1.56f, .1f, C_DARK);                         /* roof rails */
    bx(&model[M_OFFICE], -.55f, 1.46f, -.5f, .55f, 1.53f, -.2f, C_DARK);
    { Body b = { office, 7 }; lengthwise(&detail[M_OFFICE], &b, -.95f, .62f, .52f, .7f, C_STRIPE); }
    { Body b = { load, 2 }; for (int k = 0; k < 7; k++) lengthwise(&detail[M_TRUCK], &b, -3.3f + k * .7f, -3.2f + k * .7f, 1.9f, 3.15f, C_TRIM); lengthwise(&detail[M_TRUCK], &b, -3.5f, 1.4f, 1.72f, 1.84f, C_STRIPE);
      panel(&detail[M_TRUCK], -1.0f, .95f, -.02f, 3.05f, -3.62f, C_TRIM); panel(&detail[M_TRUCK], .02f, .95f, 1.0f, 3.05f, -3.62f, C_TRIM); }
    for (int i = 0; i < NMODEL; i++) normals(&detail[i]);
    for (int i = 0; i < NMODEL; i++) normals(&model[i]);
    /* wheel: 8 corners, axis along x, the visible side at +x */
    for (int s = 0; s < 2; s++) for (int k = 0; k < 8; k++) mv(&wheel, s ? 0.12f : -0.12f, 0.34f * cosf(k * PI / 4), 0.34f * sinf(k * PI / 4));
    for (int k = 0; k < 8; k++) { int l = (k + 1) & 7; mq(&wheel, k, 8 + k, 8 + l, l, C_DARK); }
    for (int k = 0; k < 3; k++) mq(&wheel, 8 + 0, 8 + 2 * k + 1, 8 + 2 * k + 2, 8 + ((2 * k + 3) & 7), C_DARK);
    int b = wheel.nv;
    for (int k = 0; k < 4; k++) mv(&wheel, 0.14f, 0.21f * cosf(k * PI / 2), 0.21f * sinf(k * PI / 2));
    mq(&wheel, b, b + 1, b + 2, b + 3, C_RIM);
    normals(&wheel);
    for (int s = 0; s < 2; s++) for (int k = 0; k < 12; k++) mv(&rim, s ? 0.12f : -0.12f, 0.345f * cosf(k * PI / 6), 0.345f * sinf(k * PI / 6));
    for (int k = 0; k < 12; k++) { int l = (k + 1) % 12; mq(&rim, k, 12 + k, 12 + l, l, C_DARK); }
    for (int k = 0; k < 5; k++) mq(&rim, 12, 12 + 2 * k + 1, 12 + 2 * k + 2, 12 + (2 * k + 3) % 12, C_DARK);
    for (int k = 0; k < 5; k++) {                                   /* five spokes and a ring between them */
        float a = k * PI * 0.4f; int v = rim.nv;
#define RV(r, w) mv(&rim, 0.135f, (r) * cosf(w), (r) * sinf(w))
        RV(0.07f, a - 0.7f); RV(0.25f, a - 0.2f); RV(0.25f, a + 0.2f); RV(0.07f, a + 0.7f); mq(&rim, v, v + 1, v + 2, v + 3, C_RIM);
        RV(0.22f, a + 0.15f); RV(0.26f, a + 0.15f); RV(0.26f, a + 1.11f); RV(0.22f, a + 1.11f); mq(&rim, v + 4, v + 5, v + 6, v + 7, C_RIM);
    }
    { int v = rim.nv; for (int k = 0; k < 4; k++) RV(0.075f, k * PI / 2); mq(&rim, v, v + 1, v + 2, v + 3, C_RIM); }
    normals(&rim); make_things(); make_people();
    /* a paper cup with a sleeve: eight sides, wider at the top */
    static const float ring[5][2] = { { 0, .5f }, { .5f, .58f }, { 1.1f, .68f }, { 1.5f, .74f }, { 1.62f, .8f } };
    for (int l = 0; l < 5; l++) for (int k = 0; k < 8; k++) mv(&cube, ring[l][1] * cosf(k * PI / 4), ring[l][0], ring[l][1] * sinf(k * PI / 4));
    for (int l = 0; l < 4; l++) for (int k = 0; k < 8; k++) { int n = (k + 1) & 7; mq(&cube, l * 8 + k, l * 8 + 8 + k, l * 8 + 8 + n, l * 8 + n, l == 1 ? C_PAINT : l == 3 ? C_DARK : C_RIM); }
    for (int k = 0; k < 3; k++) mq(&cube, 32, 32 + ((2 * k + 3) & 7), 32 + 2 * k + 2, 32 + 2 * k + 1, C_DARK);
    normals(&cube);
    static const float hull[][6] = { { -15, .5f, 3.4f, 4.0f, 4.3f, .3f }, { -9, 1.6f, 1.9f, 3.5f, 4.4f, 1.0f }, { 9, 1.9f, 1.2f, 3.2f, 4.4f, 1.1f }, { 13, 1.6f, 1.3f, 2.8f, 3.7f, .9f }, { 15.5f, .5f, 1.9f, 2.4f, 2.7f, .3f } };
    static const float wings[][6] = { { -3.2f, 14, 1.9f, 2.05f, 2.2f, 13.6f }, { 2.4f, 14, 1.8f, 2.0f, 2.2f, 13.6f } };
    static const float tail[][6] = { { -15, 5, 4.0f, 4.1f, 4.2f, 4.8f }, { -12.4f, 5, 3.9f, 4.05f, 4.2f, 4.8f } };
    static const float fin[][6] = { { -15.4f, .22f, 4, 6, 8.2f, .16f }, { -13.4f, .22f, 4, 6, 8.2f, .16f }, { -10.5f, .22f, 4, 4.2f, 4.4f, .16f } };
    LOFTP(hull); LOFTP(wings); LOFTP(tail); LOFTP(fin);
    for (int e = 0; e < 2; e++) {
        float en[2][6] = { { -1.6f, .8f, .5f, 1.2f, 1.8f, .5f }, { 2.6f, .8f, .5f, 1.2f, 1.8f, .5f } };
        int v = plane.nv; loft(&plane, en, 2, 0);
        for (; v < plane.nv; v++) plane.v[v].p[0] += e ? 5.5f : -5.5f;
    }
    for (int i = 0; i < plane.nq; i++) if (plane.q[i].mat == C_TRIM) plane.q[i].mat = C_RIM;
    normals(&plane);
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
static inline float turn(const TV *a, const TV *b, const TV *c) __attribute__((unused));
static inline float turn(const TV *a, const TV *b, const TV *c) { return a->x * (b->y * c->w - c->y * b->w) - a->y * (b->x * c->w - c->x * b->w) + a->w * (b->x * c->y - c->x * b->y); }
typedef struct { float x, y, z, u; int out, seen; } SV;                    /* on the screen already */
static inline void emit(uint32_t flags, const SV *v, float u, uint32_t c) { vert(flags, v->x, v->y, v->z, u, 0.5f, c); }
/* The time goes into the corners: first ask which faces look at the camera, then turn only their corners. */
static void draw_mesh(const Mesh *m, const Frame *f, const uint32_t *pal, float damage, int ink) {
    static SV s[MAXMESH]; static int now; float l[3], line = 0; uint32_t hue[NMAT];
    for (int k = 0; k < NMAT; k++) hue[k] = ink ? inkc : amb == WHITE || k == C_LIGHT || k == C_TAIL ? pal[k] : mul(pal[k], amb);
    float r[3] = { g.cam[0] - f->o[0], g.cam[1] - f->o[1], g.cam[2] - f->o[2] }, e[3];         /* the camera, seen from the mesh */
    use(f, l); now++;
    if (ink) line = clampf(0.018f - (r[0] * camf[0] + r[1] * camf[1] + r[2] * camf[2]) * 0.0030f, 0.02f, 0.22f);
    for (int c = 0; c < 3; c++) e[c] = f->m[c][0] * r[0] + f->m[c][1] * r[1] + f->m[c][2] * r[2];
    int skip = 0; if (ink) for (int k = C_LIGHT; k <= C_TAIL; k++) skip |= 1 << k;
    if (!pal[C_STRIPE]) skip |= 1 << C_STRIPE;
    const float x0 = X0, y0 = Y0, x1 = X1, y1 = Y1; const MQ *end = m->q + m->nq;
    for (const MQ *k = m->q; k < end; k++) {
        if (skip >> k->mat & 1) continue;
        __builtin_prefetch(k + 2);
        if (damage <= 0 && k->d > -1e8f) {
            float h = k->n[0] * e[0] + k->n[1] * e[1] + k->n[2] * e[2] - k->d;
            if (ink ? h > line * 1.5f + 0.05f : h < -0.001f) continue;
        }
        const SV *w[4]; int all = 15, any = 0;
        for (int c = 0; c < 4; c++) {
            int i = k->v[c]; SV *o = &s[i]; w[c] = o;
            if (o->seen != now) {
                const MV *v = &m->v[i]; float x = v->p[0], y = v->p[1], z = v->p[2], one = 1; o->seen = now;
                if (ink) { x += v->n[0] * line; y += v->n[1] * line; z += v->n[2] * line; o->u = 0.5f; }
                else o->u = clampf(0.5f + 0.5f * (v->n[0] * l[0] + v->n[1] * l[1] + v->n[2] * l[2]), 0.02f, 0.9f);
                if (damage > 0) { x += crumple(i, 0, damage); y += crumple(i, 1, damage) * (v->p[1] > 0.4f); z += crumple(i, 2, damage); }
                mat_trans_nodiv(x, y, z, one); (void)z;
                if (one < NEARZ) o->out = 16;
                else { float q = 1.0f / one; x *= q; y *= q; o->x = x; o->y = y; o->z = q; o->out = (x < x0) | (x > x1) << 1 | (y < y0) << 2 | (y > y1) << 3; }
            }
            all &= o->out; any |= o->out;
        }
        if (all || any & 16) continue;
        const SV *a = w[0], *b = w[1], *c = w[2], *d = w[3];
        float cx = c->x - a->x, cy = c->y - a->y, p = (b->x - a->x) * cy - (b->y - a->y) * cx, o = cx * (d->y - a->y) - cy * (d->x - a->x);
        if (ink ? p > 0 && o > 0 : p < 0 && o < 0) continue;
        uint32_t col = hue[k->mat]; stat_quads++;
        if (k->mat == C_LIGHT || k->mat == C_TAIL) { emit(PVR_CMD_VERTEX, a, 0.98f, col); emit(PVR_CMD_VERTEX, b, 0.98f, col); emit(PVR_CMD_VERTEX, d, 0.98f, col); emit(PVR_CMD_VERTEX_EOL, c, 0.98f, col); }
        else { emit(PVR_CMD_VERTEX, a, a->u, col); emit(PVR_CMD_VERTEX, b, b->u, col); emit(PVR_CMD_VERTEX, d, d->u, col); emit(PVR_CMD_VERTEX_EOL, c, c->u, col); }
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
    return d > -r && d < far * seefar + r && fabsf(s) < (d > 0 ? d : 0) * (((X1 - X0) * 0.5f + 10) / F) + r * 1.5f;
}
static float fast_ground(const Car *c, float x, float z) { return c->wreck > 0 ? groundy(x, z, c->y + 1) : groundy(x, z, c->y); }
static void draw_car_(const Car *c, int ink);
static void draw_car(const Car *c, int ink) {   /* paint shines a little, also at night */
    uint32_t keep = amb; if (nt > 0) amb = mixc(amb, WHITE, (c->neon ? 0.5f : 0.25f) * nt);
    draw_car_(c, ink); amb = keep;
}
static void draw_car_(const Car *c, int ink) {
    float d = hypotf(c->x - g.cam[0], c->z - g.cam[2]);
    if (ink && d > (c->kind == K_TRAFFIC ? 70 : 160) * seefar) return;
    uint32_t line = inkc; if (ink && c->neon && nt > 0) inkc = mixc(inkc, c->neon, 0.5f * nt);
    uint32_t st = c->kind == K_POLICE ? 0xff20908c : c->stripe;
    uint32_t pal[NMAT] = { c->color, 0xff485c88, 0xff34303c, 0xfffff8c0, c->brake > 0 ? 0xffff5040 : 0xffb82030, 0xffe8e8f0, mul(c->color, 0xff8880a0), st };
    Frame f, w;
    car_frame(c, &f);
    draw_mesh(&model[c->model], &f, pal, c->damage, ink);
    inkc = line;
    if (!ink && d < (split ? (c == &cars[g.who] ? 20 : g.nh > 2 ? 7 : 13) : c->kind == K_PLAYER ? 60 : 30)) draw_mesh(&detail[c->model], &f, pal, c->damage, 0);
    if (d > 70 * small || (ink && d > 25 * small)) return;
    const float *p = wheelpos[c->model];
    int axles = c->model == M_TANKER ? 8 : c->model == M_FIRE ? 6 : 4;
    for (int k = 0; k < axles; k++) {
        float side = k & 1 ? 1 : -1, z = k < 2 ? p[1] : k < 4 ? p[2] : p[2] + (k < 6 ? 0.85f : 4.4f), a = k < 2 ? c->steer * 0.4f : 0, sa = sinf(a), ca = cosf(a), sw = sinf(c->wheel * side), cw = cosf(c->wheel * side);
        float R[3], W[3];                   /* the outer side is +x of the wheel */
        for (int e = 0; e < 3; e++) { R[e] = (f.m[0][e] * ca - f.m[2][e] * sa) * side; W[e] = (f.m[2][e] * ca + f.m[0][e] * sa) * side; }
        for (int e = 0; e < 3; e++) {
            w.m[0][e] = R[e]; w.m[1][e] = f.m[1][e] * cw - W[e] * sw; w.m[2][e] = W[e] * cw + f.m[1][e] * sw;
            w.o[e] = f.o[e] + f.m[0][e] * p[0] * side + f.m[1][e] * 0.34f + f.m[2][e] * z;
        }
        draw_mesh(d < 14 * small && !ink ? &rim : &wheel, &w, pal, 0, ink);
    }
}
/* the things on the street that are near enough, once per frame */
#define NSEEN 384
static short seen_[NPLAYER][NSEEN]; static int nseen_[NPLAYER];
#define seen seen_[g.who]
#define nseen nseen_[g.who]
static void find_things(void) {
    nseen = 0;
    for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) {
        if (!visible(chunks[i][j].cx, chunks[i][j].cz, 150, 170)) continue;
        for (int k = propcell[i * GRID + j]; k < propcell[i * GRID + j + 1] && nseen < NSEEN; k++) {
            const Prop *o = &props[k];
            if (visible(o->x, o->z, 3, o->kind == O_PARKED ? 150 : 80)) seen[nseen++] = k;
        }
    }
}
static Car parked_car(const Prop *o) {
    return (Car){ .x = o->x, .y = o->y, .z = o->z, .yaw = o->yaw, .pitch = o->a, .roll = o->b, .color = o->color, .kind = K_TRAFFIC, .model = o->model, .wreck = o->hit, .damage = o->hit ? 0.7f : 0 };
}
static void draw_things(int ink) {
    static const uint32_t pal[O_PARKED][NMAT] = {               /* paint, -, dark, -, -, light, trim */
        [O_CONE] = { 0xffff7020, 0, 0xffe06018, 0, 0, 0xffffffff, 0, 0 }, [O_WARN] = { 0xffe83030, 0, 0xff38343f, 0, 0, 0xfffff0c0, 0, 0 }, [O_SIGN] = { 0xffe83030, 0, 0xff48445a, 0, 0, 0xffffffff, 0xffa0a0b0, 0 },
        [O_BARRIER] = { 0xffe83030, 0, 0xff58546a, 0, 0, 0xffffffff, 0, 0 }, [O_BIN] = { 0xff508868, 0, 0xff38504c, 0, 0, 0, 0, 0 }, [O_BENCH] = { 0xffc08850, 0, 0xff48445a, 0, 0, 0, 0, 0 },
        [O_HYDRANT] = { 0xffe04030, 0, 0xff802828, 0, 0, 0xfff0d050, 0, 0 }, [O_PALLET] = { 0xffd8a868, 0, 0xffa07848, 0, 0, 0xffe8d0a0, 0xffc09060, 0 }, [O_PARASOL] = { 0xffe85038, 0, 0, 0, 0, 0xffffffff, 0xffa09090, 0 } };
    static const float mid[O_PARKED] = { .35f, 1, 1.1f, .5f, .5f, .45f, .4f, .6f, 1.2f }, thin[O_PARKED] = { .24f, .1f, .1f, .1f, .3f, .3f, .2f, .6f, 1.2f };
    for (int i = 0; i < nseen; i++) {
        const Prop *o = &props[seen[i]];
        if (o->kind == O_PARKED) { Car c = parked_car(o); draw_car(&c, ink); continue; }
        if (ink && hypotf(o->x - g.cam[0], o->z - g.cam[2]) > 40 * small) continue;
        Car c = { .x = o->x, .y = o->y, .z = o->z, .yaw = o->yaw, .pitch = o->a, .roll = o->b }; Frame f; uint32_t p[NMAT];
        car_frame(&c, &f);
        if (o->hit) { float up = fabsf(f.m[1][1]), h = mid[o->kind]; for (int e = 0; e < 3; e++) f.o[e] -= f.m[1][e] * h; f.o[1] += up * h + (1 - up) * thin[o->kind]; }
        memcpy(p, pal[o->kind], sizeof p); if (o->color) p[C_PAINT] = o->color;
        draw_mesh(&thing[o->kind], &f, p, 0, ink);
    }
}
static void draw_people(int ink) {
    static const uint32_t skin[4] = { 0xfff0c8a0, 0xffd8a078, 0xffa87050, 0xff7c5040 }, hair[4] = { 0xff402c30, 0xff785038, 0xffd8a848, 0xff282838 };
    for (int i = 0; i < NPED; i++) {
        const Ped *p = &peds[i];
        if (!p->state || !visible(p->x, p->z, 2, p->state == PD_FLY ? 200 : ink ? (p->state == PD_ZOMBIE ? 18 : 45) : split ? 90 : p->state == PD_ZOMBIE ? 85 : 120)) continue;
        Car c = { .x = p->x, .y = p->y, .z = p->z, .yaw = p->yaw }; Frame f; const Mesh *m = &folk[p->kind][(int)(p->phase * 1.2f) % 6];
        if (p->state == PD_FLY || p->state == PD_HIT) { c.pitch = p->a; c.roll = p->b; m = &folk[p->kind][p->state == PD_HIT ? 6 : 6 + ((int)(p->t * 3) & 1)]; }
        else if (p->state == PD_GHOST) m = &ghost;
        else if (p->state == PD_ZOMBIE) { m = &folk[p->kind][8 + ((int)(p->phase * 0.6f) & 1)]; c.roll = 0.12f * sinf(p->phase * 1.9f); }
        else if (p->state == PD_BEAM || p->state == PD_DROP) { m = &folk[p->kind][6 + ((int)(p->t * 6) & 1)]; c.roll = p->b; }
        else if (p->kind == N_SKATER && p->b > 0) { c.yaw += p->b * 2 * PI; m = &folk[p->kind][6]; }
        else if (p->fear > 0) m = &folk[p->kind][6 + ((int)p->phase & 1)];
        car_frame(&c, &f);
        if (p->state == PD_HIT) { for (int e = 0; e < 3; e++) f.o[e] -= f.m[1][e] * 0.9f; f.o[1] += 0.9f * fabsf(f.m[1][1]) + 0.25f; }
        uint32_t pal[NMAT] = { p->color, skin[i & 3], hair[(i >> 2) & 3], 0xffffe860, p->color2, 0xffe8e8f4, p->kind == N_WOMAN || p->kind == N_GRANNY ? mul(p->color, 0xffa8a0c8) : i & 1 ? 0xff485888 : 0xff685c58, p->color2 };
        if (p->state == PD_ZOMBIE) { pal[C_GLASS] = 0xff90c860; pal[C_PAINT] = mixc(p->color, 0xff607050, 0.55f); pal[C_TRIM] = mixc(pal[C_TRIM], 0xff485040, 0.5f); }
        uint32_t keep = amb; if (nt > 0 && p->state >= PD_BEAM) amb = mixc(amb, WHITE, 0.5f * nt);
        draw_mesh(m, &f, pal, 0, ink); amb = keep;
    }
}
static void draw_cars(int ink) {
    for (int i = 0; i < NCAR; i++) {
        const Car *c = &cars[i];
        if (!c->kind || !visible(c->x, c->z, 5, c->kind == K_TRAFFIC ? 260 : 330)) continue;
        if (i != g.who && hypotf(c->x - g.cam[0], c->z - g.cam[2]) < (g.nh == 2 ? 4.4f : 2.6f)) continue;      /* the camera is inside */
        if (c->safe > 0 && c->kind == K_PLAYER && ((int)(c->safe * 12) & 1)) continue;
        draw_car(c, ink);
    }
    static const uint32_t cp[NMAT] = { 0xffc07840, 0xffffffff, 0xff704830, 0xffffffff, 0xffffffff, 0xffffffff, 0xffc05820, 0 };
    static const uint32_t pp[2][NMAT] = { { 0xffffffff, 0, 0, 0, 0, 0xffe85038, 0 }, { 0xfff0e0c0, 0, 0, 0, 0, 0xff3890b0, 0 } };
    static const float parked[3][3] = { { 1232, 1394, 2.6f }, { 1330, 1398, 3.5f }, { 1500, 1396, 2.9f } };
    for (int i = 0; i < 4; i++) {
        float p[3] = { 0, MFLOOR, 0 }, yaw = -PI / 2, tilt = 0;
        if (i < 3) { p[0] = parked[i][0]; p[2] = parked[i][1]; yaw = parked[i][2]; } else { plane_pos(p); if (p[1] > MFLOOR + 0.1f) tilt = p[0] > 1360 ? 0.03f : 0.14f; }
        if (!visible(p[0], p[2], 18, i < 3 ? 320 : 480)) continue;
        float s = sinf(yaw), k = cosf(yaw), a = sinf(tilt), b = cosf(tilt);
        Frame f = { { { k, 0, -s }, { -s * a, b, -k * a }, { s * b, a, k * b } }, { p[0], p[1], p[2] } };
        draw_mesh(&plane, &f, pp[i & 1], 0, ink);
    }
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
    return CY - F * ((camu[0] * camf[0] + camu[2] * camf[2]) / l) / l;
}
static void round_(float x, float y, float r, float low, int stripes, uint32_t top, uint32_t end) {        /* a disc of slabs, cut off at the horizon */
    for (int i = 0; i < 16; i++) {
        float a = -1 + i / 8.0f, b = a + 0.125f, w = sqrtf(fmaxf(0, 1 - (a + 0.0625f) * (a + 0.0625f))) * r, y0 = y + a * r, y1 = y + b * r;
        if (stripes && i > 6) y1 -= 0.0125f * r * (i - 6) * 1.1f;
        if (y0 >= low) break;
        rect(x - w, y0, x + w, fminf(y1, low), 0.00014f, mixc(top, end, i / 15.0f));
    }
}
static void heavens(float hy) {                 /* h_sky is set: stars, moon, a sun that takes its time with the good-bye */
    float cy = atan2f(camf[0], camf[2]), t = g.tod, low = hy + 4;
    if (nt > 0.4f) for (int i = 0; i < 60; i++) {
        float a = wrap(i * 2.39996f - cy), e = 0.1f + 0.75f * ((i * 37) % 61) / 61.0f;
        if (fabsf(a) > 0.9f) continue;
        float x = CX + F * tanf(a), y = hy - F * e, s = (i % 5 ? 0.8f : 1.5f) * (X1 - X0) / 640, b = (nt - 0.4f) / 0.6f * (0.6f + 0.4f * sinf(g.t * 2 + i));
        if (x > X0 && x < X1 && y > Y0) rect(x - s, y - s, x + s, y + s, 0.00013f, mixc(bands[1], 0xffffffff, b));
    }
    float a = wrap(0.9f - cy), e = t < 0.5f ? 0.95f * (1 - t / (NIGHT - 0.01f)) - 0.06f : t > DAWN ? (t - DAWN) * 3.4f - 0.1f : -1;       /* the sun */
    if (fabsf(a) < 1.1f && e > -0.25f) round_(CX + F * tanf(a), hy - F * e, F * (0.1f + 0.1f * dusky), low, dusky > 0.3f, mixc(0xfffff4c0, 0xffffe860, dusky), mixc(0xffffe890, 0xffff3090, dusky));
    a = wrap(-1.1f - cy); e = nt * 0.42f - 0.12f;
    if (fabsf(a) < 1.1f && nt > 0) { float x = CX + F * tanf(a), y = hy - F * e, r = F * 0.06f; round_(x, y, r, low, 0, 0xfffff8e0, 0xffe0d8ff); }
}
static void sky(void) {
    float hy = horizon(), y = Y0 - 10;
    head(&h_sky);
    for (int i = 0; i < 5; i++) {
        float e = i == 4 ? hy + 30 : hy - F * (float[]){ 0.62f, 0.38f, 0.2f, 0.08f }[i];
        if (e > y) { rect(X0, y, X1, e, 0.00012f, bands[i]); y = e; }
    }
    heavens(hy);
}
static void water(void) {
    static const float R[4][4] = { { -3000, -3000, 4600, -14 }, { -3000, 1614, 4600, 4600 }, { -3000, -14, -14, 1614 }, { 1614, -14, 4600, 1614 } };
    head(&h_tex[T_WATER]);
    float w = sinf(g.t * 0.5f) * 0.1f;
    for (int i = 0; i < 4; i++) {
        TV t[4]; const float *r = R[i]; float X[4] = { r[0], r[0], r[2], r[2] }, Z[4] = { r[1], r[3], r[3], r[1] };
        for (int k = 0; k < 4; k++) { project(X[k], 0, Z[k], &t[k]); t[k].u = X[k] / 40 + w; t[k].v = Z[k] / 40 + g.t * 0.03f; t[k].c = amb; }
        quad(t);
    }
    float X[4] = { -20, -20, WORLD + 20, WORLD + 20 }, Z[4] = { CANAL0, CANAL1, CANAL1, CANAL0 }; TV t[4];
    for (int k = 0; k < 4; k++) { project(X[k], 0.9f, Z[k], &t[k]); t[k].u = X[k] / 24 + g.t * 0.05f; t[k].v = Z[k] / 24; t[k].c = mul(0xffd0f0ff, amb); }
    quad(t);
}
#ifndef DD_CULLTEST
#define TURNED_AWAY continue;
#else                                           /* must never be seen: pink */
#define TURNED_AWAY { for (int m = 0; m < 4; m++) { project(q->p[m][0], q->p[m][1], q->p[m][2], &v[m]); v[m].u = q->uv[m][0]; v[m].v = q->uv[m][1]; v[m].c = 0xffff00ff; } head(&h_flat_[t == T_INK]); quad(v); head(t == T_NEON ? &h_flat : t == T_INK ? &h_ink : &h_tex[lit ? dark[t] : t]); continue; }
#endif
static void world(void) {
    static Chunk *vis[(GRID + 1) * (GRID + 1) + MAXEXTRA]; int n = 0;
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) if (visible(chunks[i][j].cx, chunks[i][j].cz, chunks[i][j].r, FAR - 60)) vis[n++] = &chunks[i][j];
    for (int i = 0; i < nextra; i++) if (visible(extra[i].cx, extra[i].cz, extra[i].r, FAR - 60)) vis[n++] = &extra[i];
    static const uint8_t dark[NTEX + 2] = { [T_GLASS] = T_GLASSN, [T_OFFICE] = T_OFFICEN, [T_BRICK] = T_BRICKN, [T_PLASTER] = T_PLASTERN, [T_SHOP] = T_SHOPN };
    static const uint8_t bright[NTEX + 2] = { [T_SIGN] = 1, [T_SIGN2] = 1, [T_SIGN3] = 1, [T_SPRAY] = 1, [T_RAMP] = 1, [T_NEON] = 1 };
    for (int t = 0; t <= T_NEON; t++) for (int lit = 0; lit < (dark[t] ? 2 : 1); lit++) {
        int first = 1;
        if (t == T_NEON && nt <= 0) continue;
        for (int k = 0; k < n; k++) {
            const Chunk *c = vis[k];
            const Quad *q = c->q + c->start[t], *e = c->q + c->start[t + 1];
            if (q == e) continue;
            int on = nt > c->dusk;
            if ((dark[t] && on != lit) || (t == T_NEON && !on)) continue;
            if (first) { head(t == T_NEON ? &h_flat : t == T_INK ? &h_ink : &h_tex[lit ? dark[t] : t]); first = 0; }
            uint32_t light = lit || (bright[t] && (on || t == T_RAMP)) ? WHITE : amb, last = 1, col = 0;
            for (; q < e; q++) {
                TV v[4];
                __builtin_prefetch((const char *)(q + 2)); __builtin_prefetch((const char *)(q + 2) + 64);
                float h = q->n[0] * g.cam[0] + q->n[1] * g.cam[1] + q->n[2] * g.cam[2] - q->d;         /* half of the walls look elsewhere */
                if (t == T_INK ? h > 0.05f && q->d != -1 : h < 0) TURNED_AWAY
                if (q->c != last) { last = q->c; col = t == T_INK ? inkc : light == WHITE ? last : mul(last, light); }
                for (int m = 0; m < 4; m++) { project(q->p[m][0], q->p[m][1], q->p[m][2], &v[m]); v[m].u = q->uv[m][0]; v[m].v = q->uv[m][1]; v[m].c = col; }
                quad(v);
            }
        }
    }
}
static void dq(const float p[4][3], const float uv[4][2], uint32_t c) {
    TV t[4];
    for (int k = 0; k < 4; k++) { project(p[k][0], p[k][1], p[k][2], &t[k]); t[k].u = uv ? uv[k][0] : 0; t[k].v = uv ? uv[k][1] : 0; t[k].c = c; }
    quad(t);
}
static void dqc(const Quad *q) {
    TV v[4];
    for (int m = 0; m < 4; m++) { project(q->p[m][0], q->p[m][1], q->p[m][2], &v[m]); v[m].u = q->uv[m][0]; v[m].v = q->uv[m][1]; v[m].c = q->c; }
    quad(v);
}
static void bridges(void) {
    for (int pass = 0; pass < 2; pass++) {
        head(pass ? &h_flat : &h_tex[T_ROAD]);
        for (int i = 0; i <= GRID; i++) {
            if (!ISDRAW(i) || !visible(i * CELL, CANAL0 + 12, 24, 400)) continue;
            float a = bridge_angle(i), c = cosf(a) * (a < 0.01f ? 12 : LEAF), s = sinf(a) * LEAF, x0 = i * CELL - HROAD, x1 = i * CELL + HROAD, h = MFLOOR;
            for (int e = 0; e < 2; e++) {
                float z0 = e ? CANAL1 : CANAL0, z1 = e ? CANAL1 - c : CANAL0 + c, v = LEAF / ROADW;
                float p[4][3] = { { x0, h, z0 }, { x0, h + s, z1 }, { x1, h + s, z1 }, { x1, h, z0 } }, u[4][2] = { { 0, 0 }, { 0, v }, { 1, v }, { 1, 0 } };
                if (e) { float q[3]; for (int k = 0; k < 2; k++) { memcpy(q, p[k], 12); memcpy(p[k], p[3 - k], 12); memcpy(p[3 - k], q, 12); float w[2]; memcpy(w, u[k], 8); memcpy(u[k], u[3 - k], 8); memcpy(u[3 - k], w, 8); } }
                if (!pass) { dq(p, u, amb); continue; }
                float tip[4][3] = { { x0, h + s - 1, z1 }, { x0, h + s, z1 }, { x1, h + s, z1 }, { x1, h + s - 1, z1 } }; dq(tip, 0, 0xffffd020);
                float low[4][3] = { { x0, h - 1, z0 }, { x0, h + s - 1, z1 }, { x1, h + s - 1, z1 }, { x1, h - 1, z0 } }; dq(low, 0, mul(0xff403858, amb));
                for (int k = 0; k < 2; k++) { float x = k ? x1 : x0, r[4][3] = { { x, h - 1, z0 }, { x, h + 1, z0 }, { x, h + s + 1, z1 }, { x, h + s - 1, z1 } }; dq(r, 0, mul(0xffe85038, amb)); }
                if (a > 0) for (int k = 0; k < 2; k++) board(i * CELL + (k ? 15.5f : -15.5f), h + 8.1f, z0 + (e ? 2 : -2), 0.7f, 1.2f, 0, 0, 0, 0, ((int)(g.t * 4) & 1) ? 0xffff3030 : 0xff601818);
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
            if (split && !visible(l->x, l->z, 2, 90)) continue;
            board(l->x, l->y + 6.2f, l->z, 0.75f, 0.55f, 0, 0, 0, 0, INKC);
            board(l->x - camf[0] * 0.05f, l->y + 6.32f, l->z - camf[2] * 0.05f, 0.62f, 0.3f, 0, 0, 0, 0, 0xfffff0a0);
        }
    }
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) {               /* traffic lights */
        if ((i == 1 && j == 8) || (i == 3 && j == 9) || (i >= 8 && i <= 9 && j == 9)) continue;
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

static void beacons(void) {                     /* h_flat is still set */
    for (int i = FIRSTP; i < NCAR; i++) {
        const Car *c = &cars[i]; int fire = c->model == M_FIRE;
        if (!c->kind || (i >= FIRSTT && !fire) || c->wreck > 0 || !visible(c->x, c->z, 5, 330) || hypotf(c->x - g.cam[0], c->z - g.cam[2]) < 2.6f) continue;
        int on = g.heat >= 1 || fire ? (int)(g.t * 6 + i) & 1 : 2; float s = sinf(c->yaw), k = cosf(c->yaw);
        for (int e = 0; e < 2; e++) {
            float o = e ? 0.33f : -0.33f, b = fire ? 2.6f : -0.35f, h = c->y + (fire ? 2.62f : 1.5f); if (fire) o *= 2; float x = c->x + k * o + s * b, z = c->z - s * o + k * b;
            board(x, h, z, 0.23f, 0.26f, 0, 0, 0, 0, INKC);
            board(x - camf[0] * 0.24f, h + 0.03f, z - camf[2] * 0.24f, 0.18f, 0.18f, 0, 0, 0, 0, e == on ? (e && !fire ? 0xffffd020 : 0xff50c0ff) : e && !fire ? 0xff806020 : 0xff285078);
        }
    }
}

/* ------------------------------------------------- boost, trails, tyre marks */
#define NTRAIL 14
#define NMARK 360
typedef struct { float p[2][3], t; } Lampos;
static struct { Lampos tr[NTRAIL]; int n; float lit, last[3], wheel[2][2][3]; uint8_t was, on; } fx[FIRSTT];
static struct { float p[4][3], t; } marks[NMARK]; static int nextmark;
static const float tail[NMODEL][4] = { { -2.1f, .46f, .69f, .43f }, { -2.35f, .56f, .73f, .43f }, { -2.05f, .53f, .71f, .41f }, { -1.9f, .48f, .73f, .39f }, { -2.4f, .53f, .87f, .4f }, { -3.6f, .66f, .62f, .5f }, { -2.3f, .5f, .73f, .42f }, { -4.0f, .66f, .62f, .5f }, { -5.4f, .66f, .62f, .5f } };
static void place(const Frame *f, float x, float y, float z, float o[3]) { for (int e = 0; e < 3; e++) o[e] = f->o[e] + f->m[0][e] * x + f->m[1][e] * y + f->m[2][e] * z; }
static void follow_cars(void) {                 /* once per frame: where were lamps and wheels? */
    for (int i = 0; i < FIRSTT; i++) {
        const Car *c = &cars[i]; Frame f;
        float dx = c->x - fx[i].last[0], dz = c->z - fx[i].last[2];
        if (!c->kind || c->wreck > 0 || dx * dx + dz * dz > 100) { fx[i].n = 0; fx[i].on = 0; fx[i].lit = -9; }
        fx[i].last[0] = c->x; fx[i].last[2] = c->z;
        if (!c->kind || c->wreck > 0) { fx[i].was = 0; continue; }
        car_frame(c, &f);
        if (c->boosting && !fx[i].was) fx[i].lit = g.t;
        fx[i].was = c->boosting;
        if (i <= NRIVAL && (c->boosting || c->vf > 62)) {
            Lampos now; now.t = g.t;
            for (int s = 0; s < 2; s++) place(&f, tail[c->model][1] * (s ? 1 : -1), tail[c->model][2], tail[c->model][0] - 0.05f, now.p[s]);
            Lampos *a = fx[i].tr; float d = fx[i].n > 1 ? hypotf(now.p[0][0] - a[1].p[0][0], now.p[0][2] - a[1].p[0][2]) : 9;
            if (d > 1.4f) { memmove(a + 1, a, (NTRAIL - 1) * sizeof *a); if (fx[i].n < NTRAIL) fx[i].n++; }
            a[0] = now;                         /* the first one sticks to the car */
        }
        int slip = c->ground && ((c->drift > 0.4f && fabsf(c->vl) > 2.2f) || (c->hand && c->vf > 8) || (c->brake > 0.6f && c->vf > 16));
        if (!slip) { fx[i].on = 0; continue; }
        float now[2][2][3], x = wheelpos[c->model][0], z = wheelpos[c->model][2];
        for (int s = 0; s < 2; s++) for (int e = 0; e < 2; e++) {
            place(&f, (s ? x : -x) + (e ? 0.13f : -0.13f), 0, z, now[s][e]);
            now[s][e][1] = groundy(now[s][e][0], now[s][e][2], c->y + 0.3f) + 0.03f;
        }
        if (fx[i].on && hypotf(now[0][0][0] - fx[i].wheel[0][0][0], now[0][0][2] - fx[i].wheel[0][0][2]) < 0.9f) continue;
        if (fx[i].on) for (int s = 0; s < 2; s++) {
            if (fabsf(now[s][0][1] - fx[i].wheel[s][0][1]) > 1 || fabsf(now[s][1][1] - now[s][0][1]) > 0.3f) continue;      /* over an edge */
            memcpy(marks[nextmark].p[0], fx[i].wheel[s][0], 12); memcpy(marks[nextmark].p[1], now[s][0], 12); memcpy(marks[nextmark].p[2], now[s][1], 12); memcpy(marks[nextmark].p[3], fx[i].wheel[s][1], 12);
            marks[nextmark].t = g.t; nextmark = (nextmark + 1) % NMARK;
        }
        memcpy(fx[i].wheel, now, sizeof now); fx[i].on = 1;
    }
}
/* a flame: a long diamond that turns its flat side to the camera, and an eight-pointed star seen from behind; ink, blue, light blue, white */
static void flames(void) {                      /* h_flat is still set */
    static const uint32_t col[4] = { INKC, 0xff2060f0, 0xff60c8ff, 0xffffffff };
    static const float len[4] = { 1.08f, 1, 0.72f, 0.42f }, wid[4] = { 0.215f, 0.17f, 0.115f, 0.06f };
    for (int i = 0; i <= NRIVAL; i++) {
        const Car *c = &cars[i]; Frame f;
        if (!c->kind || !c->boosting || c->wreck > 0 || !visible(c->x, c->z, 6, 260)) continue;
        car_frame(c, &f);
        float age = g.t - fx[i].lit, kick = age >= 0 && age < 0.3f ? 1 + (0.3f - age) * 4 : 1;
        for (int s = 0; s < 2; s++) {
            float o[3], v[3], n[3], flick = 0.8f + 0.2f * sinf(g.t * 61 + i * 2 + s * 1.9f) + 0.14f * sinf(g.t * 97 + s), L = 1.7f * flick * kick, w = (0.9f + 0.1f * flick) * (kick > 1 ? 1.25f : 1);
            place(&f, s ? 0.48f : -0.48f, tail[c->model][3], tail[c->model][0] - 0.1f, o);
            for (int e = 0; e < 3; e++) v[e] = g.cam[e] - o[e];
            const float *d = f.m[2];
            n[0] = d[1] * v[2] - d[2] * v[1]; n[1] = d[2] * v[0] - d[0] * v[2]; n[2] = d[0] * v[1] - d[1] * v[0];
            float l = 1 / (sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-3f), q = 1 / (sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + 1e-3f);
            int away = 1 / q > 45;                  /* far away: ink and two colours, no star */
            for (int k = 0; k < (away ? 3 : 4); k++) {
                float p[4][3], near = 0.025f * k * q, W = wid[k] * w;
                for (int e = 0; e < 3; e++) {
                    float b = o[e] + v[e] * near;
                    p[0][e] = b + d[e] * 0.05f; p[2][e] = b - d[e] * L * len[k]; p[1][e] = b - d[e] * L * 0.22f + n[e] * l * W; p[3][e] = b - d[e] * L * 0.22f - n[e] * l * W;
                }
                dq(p, 0, col[k]);
                for (int r = away ? 2 : 0; r < 2; r++) {
                    float a = g.t * 9 + s + r * PI / 4, sa = sinf(a) * W * 1.25f, ca = cosf(a) * W * 1.25f;
                    for (int m = 0; m < 4; m++) {
                        float x = m == 0 ? sa : m == 1 ? ca : m == 2 ? -sa : -ca, y = m == 0 ? ca : m == 1 ? -sa : m == 2 ? -ca : sa;
                        for (int e = 0; e < 3; e++) p[m][e] = o[e] + v[e] * near - d[e] * L * 0.22f + camr[e] * x + camu[e] * y;
                    }
                    dq(p, 0, col[k]);
                }
            }
        }
    }
}

/* ------------------------------------------------------------- see-through */
static void tyre_marks(void) {
    head(&h_trans);
    for (int i = 0; i < NMARK; i++) {
        float age = g.t - marks[i].t, a = age < 0 || marks[i].t == 0 ? 0 : clampf((14 - age) / 4, 0, 1);
        if (a <= 0 || !visible(marks[i].p[0][0], marks[i].p[0][2], 2, 110)) continue;
        uint32_t c = (INKC & 0xffffff) | (uint32_t)(150 * a) << 24; TV t[4];
        for (int k = 0; k < 4; k++) { project(marks[i].p[k][0], marks[i].p[k][1], marks[i].p[k][2], &t[k]); t[k].x *= 0.997f; t[k].y *= 0.997f; t[k].w *= 0.997f; t[k].u = t[k].v = 0; t[k].c = c; }
        quad(t);
    }
}
static void trails(void) {
    head(&h_trans);
    for (int i = 0; i <= NRIVAL; i++) for (int s = 0; s < 2; s++) for (int k = 0; k + 1 < fx[i].n; k++) {
        const Lampos *a = &fx[i].tr[k], *b = a + 1; float u[2] = { 1 - (g.t - a->t) / 0.5f - k / (float)NTRAIL, 1 - (g.t - b->t) / 0.5f - (k + 1) / (float)NTRAIL };
        if (u[0] <= 0 || g.t < a->t || !visible(a->p[s][0], a->p[s][2], 4, 260)) continue;
        if (u[1] < 0) u[1] = 0;
        float d[3], v[3], n[3]; TV t[4];
        for (int e = 0; e < 3; e++) { d[e] = b->p[s][e] - a->p[s][e]; v[e] = g.cam[e] - a->p[s][e]; }
        n[0] = d[1] * v[2] - d[2] * v[1]; n[1] = d[2] * v[0] - d[0] * v[2]; n[2] = d[0] * v[1] - d[1] * v[0];
        float l = 0.055f / (sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-4f);
        for (int m = 0; m < 4; m++) {
            const Lampos *q = m == 0 || m == 3 ? a : b; float o = (m < 2 ? l : -l) * (q == a ? u[0] : u[1]);
            project(q->p[s][0] + n[0] * o, q->p[s][1] + n[1] * o, q->p[s][2] + n[2] * o, &t[m]);
            t[m].u = t[m].v = 0; t[m].c = (nt > 0.3f && cars[i].neon ? cars[i].neon & 0xffffff : 0xff3040) | (uint32_t)(165 * clampf(q == a ? u[0] : u[1], 0, 1)) << 24;
        }
        quad(t);
    }
    /* the bang when a boost starts: two rings that run away from the tail */
    for (int i = 0; i <= NRIVAL; i++) {
        const Car *c = &cars[i]; Frame f; float age = (g.t - fx[i].lit) / 0.38f;
        if (!c->kind || c->wreck > 0 || age < 0 || age >= 1 || !visible(c->x, c->z, 6, 260)) continue;
        car_frame(c, &f);
        for (int r = 0; r < 3; r++) {               /* ink, cyan, white */
            static const uint32_t col[3] = { INKC & 0xffffff, 0x60d8ff, 0xffffff };
            float in = 1 - (1 - age) * (1 - age), R = (r == 2 ? 0.3f + 1.2f * in : 0.4f + 1.9f * in), th = (r == 0 ? 0.5f : r == 1 ? 0.36f : 0.2f) * (1 - age) + 0.02f, z = tail[c->model][0] - 0.2f - 0.5f * in;
            uint32_t a = (uint32_t)(230 * (1 - age * age)) << 24;
            for (int k = 0; k < 14; k++) {
                float p[4][3];
                for (int m = 0; m < 4; m++) {
                    float w = (k + (m == 1 || m == 2)) * 2 * PI / 14, q = m < 2 ? R + th / 2 : R - th / 2;
                    if (q < 0) q = 0;
                    place(&f, sinf(w) * q, fmaxf(0.7f + cosf(w) * q, 0.05f), z, p[m]);
                }
                dq(p, 0, col[r] | a);
            }
        }
    }
}
static void shadows(void) {
    head(&h_fx);
    for (int i = 0; i < NCAR + nseen; i++) {
        Car tmp; const Car *c = &cars[i];
        if (i >= NCAR) { const Prop *o = &props[seen[i - NCAR]]; if (o->kind != O_PARKED) continue; tmp = parked_car(o); c = &tmp; }
        if (!c->kind || !visible(c->x, c->z, 4, i < NCAR ? 160 : 90)) continue;
        float s = sinf(c->yaw), k = cosf(c->yaw), l = (float[]){ 2.45f, 2.45f, 2.45f, 2.45f, 2.45f, 4, 2.45f, 4.3f, 5.8f }[c->model], w = l > 3 ? 1.45f : 1.2f;
        if (c->loop) continue;
        TV t[4];
        for (int e = 0; e < 4; e++) {
            float a = e == 1 || e == 2 ? l : -l, b = e >= 2 ? w : -w, x = c->x + s * a + k * b, z = c->z + k * a - s * b;
            project(x, fast_ground(c, x, z) + 0.05f, z, &t[e]);
            t[e].x *= 0.997f; t[e].y *= 0.997f; t[e].w *= 0.997f;               /* a little closer than the street */
            t[e].u = e >= 2 ? 0.97f : 0.53f; t[e].v = e == 1 || e == 2 ? 0.52f : 0.98f; t[e].c = 0xffffffff;
        }
        quad(t);
    }
    for (int i = 0; i < NPED; i++) {
        const Ped *p = &peds[i];
        if (!p->state || p->state == PD_GHOST || !visible(p->x, p->z, 2, 60)) continue;
        float h = groundy(p->x, p->z, p->y) + 0.05f; TV t[4];
        if (p->y - h > 8) continue;
        for (int e = 0; e < 4; e++) {
            project(p->x + (e >= 2 ? 0.45f : -0.45f), h, p->z + (e == 1 || e == 2 ? 0.45f : -0.45f), &t[e]); t[e].x *= 0.997f; t[e].y *= 0.997f; t[e].w *= 0.997f;
            t[e].u = e >= 2 ? 0.97f : 0.53f; t[e].v = e == 1 || e == 2 ? 0.52f : 0.98f; t[e].c = 0xffffffff;
        }
        quad(t);
    }
}
static void particles(void) {
    if (g.state == S_INTRO && intro.scene < IN_LIFT) {              /* sheets of paper, tumbling */
        head(&h_trans);
        for (int i = 0; i < NPART; i++) {
            const Part *p = &parts[i]; if (!p->kind) continue;
            float a = i + p->life * 5, w = 0.1f, ux = cosf(a) * w, uz = sinf(a) * w, vy = 0.14f * cosf(a * 0.7f + i), vx = -0.14f * sinf(a * 0.7f + i) * sinf(a), vz = 0.14f * sinf(a * 0.7f + i) * cosf(a);
            float q[4][3] = { { p->x - ux - vx, p->y - vy, p->z - uz - vz }, { p->x - ux + vx, p->y + vy, p->z - uz + vz }, { p->x + ux + vx, p->y + vy, p->z + uz + vz }, { p->x + ux - vx, p->y - vy, p->z + uz - vz } };
            dq(q, 0, i & 1 ? 0xfffffff8 : 0xffe8e4dc);
        }
        return;
    }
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
/* ------------------------------------------------------------- light that adds up */
static uint32_t dim(uint32_t c, float k) {
    k = clampf(k, 0, 1);
    return 0xff000000 | (uint32_t)((c >> 16 & 255) * k) << 16 | (uint32_t)((c >> 8 & 255) * k) << 8 | (uint32_t)((c & 255) * k);
}
static void pool(float x, float z, float s, float k, float l, float w, const float h[4], uint32_t c) {     /* flat on the ground, along s, k */
    TV t[4];
    for (int e = 0; e < 4; e++) {
        float a = e == 1 || e == 2 ? l : -l, b = e >= 2 ? w : -w;
        project(x + s * a + k * b, h[e] + 0.06f, z + k * a - s * b, &t[e]);
        t[e].x *= 0.996f; t[e].y *= 0.996f; t[e].w *= 0.996f;
        t[e].u = e >= 2 ? 0.98f : 0.02f; t[e].v = e == 1 || e == 2 ? 0.02f : 0.98f; t[e].c = c;
    }
    quad(t);
}
static void beam(const Car *c, float l, uint32_t col) {       /* two lights that become one and get wider */
    float s = sinf(c->yaw), k = cosf(c->yaw), f = half[c->model] + 0.6f; TV t[4];
    for (int e = 0; e < 4; e++) {
        int far_ = e == 1 || e == 2; float a = far_ ? f + l : f - 1.5f, b = (e >= 2 ? 1 : -1) * (far_ ? 5.2f : 1.5f), x = c->x + s * a + k * b, z = c->z + k * a - s * b, h = groundy(x, z, c->y + 0.8f); if (fabsf(h - c->y) > 2.5f) h = c->y;
        project(x, h + 0.06f, z, &t[e]); t[e].x *= 0.996f; t[e].y *= 0.996f; t[e].w *= 0.996f;
        t[e].u = e >= 2 ? 0.98f : 0.02f; t[e].v = far_ ? 0.02f : 0.52f; t[e].c = col;         /* brightest near the car */
    }
    quad(t);
}
static void carpool(const Car *c, float ahead, float l, float w, uint32_t col) {
    float s = sinf(c->yaw), k = cosf(c->yaw), x = c->x + s * ahead, z = c->z + k * ahead, h[4];
    for (int e = 0; e < 4; e++) { float a = e == 1 || e == 2 ? l : -l, b = e >= 2 ? w : -w; h[e] = groundy(x + s * a + k * b, z + k * a - s * b, c->y + 0.8f); if (fabsf(h[e] - c->y) > 2.5f) h[e] = c->y; }
    pool(x, z, s, k, l, w, h, col);
}
static void halo(float x, float y, float z, float r, uint32_t c) { board(x - camf[0] * 0.4f, y - r, z - camf[2] * 0.4f, r, 2 * r, 0.02f, 0.02f, 0.98f, 0.98f, c); }
static float lampy[GRID][GRID][8][4];
#define POOL 6.5f
static const uint32_t lampcol[3][2] = { { 0xffff50b0, 0xff40c0ff }, { 0xffffa850, 0xffffc070 }, { 0xff50ffc0, 0xffffb050 } };
static uint32_t lamp_colour(int i, int j, int k) { int d = city[i][j].district; return lampcol[d == D_DOWNTOWN || d == D_PLAZA ? 0 : d == D_CANAL || d == D_PARK || d >= D_INDUSTRY ? 2 : 1][(k >> 1 ^ k) & 1]; }
static void glows(void) {
    head(&h_glow);
    float cx = -camf[0], cz = -camf[2], l = 1 / hypotf(cx, cz); cx *= l; cz *= l;
    if (nt > 0) for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) {
        if (!visible(chunks[i][j].cx, chunks[i][j].cz, 118, 120) || nt < chunks[i][j].dusk) continue;
        for (int k = 0; k < 8; k++) {
            const Lamp *m = &city[i][j].lamp[k];
            if (m->broken || !visible(m->x, m->z, 7, 120)) continue;
            uint32_t c = lamp_colour(i, j, k);
            pool(m->x, m->z, 0, 1, POOL, POOL, lampy[i][j][k], dim(c, 0.55f));
            halo(m->x, m->y + 6.4f, m->z, 1.7f, dim(c, 0.8f));
            if (visible(m->x, m->z, 3, 60)) {                        /* the wet street: a streak towards whoever looks */
                float x = m->x + cx * 6, z = m->z + cz * 6, a = m->y, b = street_y(m->x + cx * 12, m->z + cz * 12), h[4] = { a, b, b, a };
                pool(x, z, cx, cz, 6.5f, 0.7f, h, dim(c, 0.5f));
            }
        }
    }
    if (nt > 0.3f) for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) {      /* traffic lights */
        if ((i == 1 && j == 8) || (i == 3 && j == 9) || (i >= 8 && i <= 9 && j == 9) || !visible(i * CELL, j * CELL, 20, 130)) continue;
        int alongx = fabsf(camf[0]) > fabsf(camf[2]), go = green(alongx);
        for (int s = -1; s <= 1; s += 2) halo(i * CELL + s * 15.2f, hmap[i][j] + (go ? 4.85f : 5.5f), j * CELL + (alongx ? -s : s) * 15.2f, 1.3f, dim(go ? 0xff30e060 : 0xffff3030, 0.7f * nt));
    }
    for (int i = 0; i < NCAR; i++) {
        const Car *c = &cars[i]; int own = i <= NRIVAL;
        if (!c->kind || c->wreck > 0 || !visible(c->x, c->z, 8, own ? 170 : 110)) continue;
        if (c->safe > 0 && c->kind == K_PLAYER && ((int)(c->safe * 12) & 1)) continue;
        if (c->neon && !c->loop) carpool(c, 0, 4.0f, 2.9f, dim(c->neon, (0.35f + 0.65f * nt) * (0.92f + 0.08f * sinf(g.t * 9 + i))));
        int blue = (i >= FIRSTP && i < FIRSTT && g.heat >= 1) || c->model == M_FIRE; float s = sinf(c->yaw), k = cosf(c->yaw);
        if (blue) { int on = (int)(g.t * 6 + i) & 1; uint32_t q = on && c->model != M_FIRE ? 0xffffb020 : 0xff3080ff; float h = c->model == M_FIRE ? 2.8f : 1.65f, b = c->model == M_FIRE ? 2.6f : -0.35f;
            halo(c->x + s * b + k * (on ? 0.5f : -0.5f), c->y + h, c->z + k * b - s * (on ? 0.5f : -0.5f), 2.2f, dim(q, 0.4f + 0.5f * nt)); if (nt > 0.2f) carpool(c, 0, 7, 6, dim(q, 0.45f * nt)); }
        if (nt <= 0.2f || c->loop) continue;
        float front = half[c->model] + 1.0f, near = hypotf(c->x - g.cam[0], c->z - g.cam[2]);
        if (near < 90) beam(c, 24, dim(0xffffe0a0, (i == g.who ? 0.6f : 0.26f) * nt));
        float back = tail[c->model][0], w = tail[c->model][1]; int towards = s * camf[0] + k * camf[2] < 0;
        for (int e = -1; e <= 1; e += 2) {
            float f = towards ? front : back - 0.1f;
            halo(c->x + s * f + k * w * e, c->y + 0.6f, c->z + k * f - s * w * e, towards ? 1.0f : c->brake > 0 ? 1.0f : 0.6f, dim(towards ? 0xfffff0c0 : 0xffff2030, (towards ? 0.75f : 0.8f) * nt));
        }
    }
}
/* tubes under the doors, seen by day as well; h_flat is set */
static void sills(void) {
    for (int i = 0; i <= NRIVAL; i++) {
        const Car *c = &cars[i]; Frame f;
        if (!c->kind || !c->neon || c->wreck > 0 || !visible(c->x, c->z, 5, 120)) continue;
        car_frame(c, &f); float x = wheelpos[c->model][0] + 0.02f, z = wheelpos[c->model][1] - 0.5f, y = wheelpos[c->model][2] + 0.5f;
        for (int e = -1; e <= 1; e += 2) { float p[4][3]; place(&f, x * e, 0.15f, y, p[0]); place(&f, x * e, 0.24f, y, p[1]); place(&f, x * e, 0.24f, z, p[2]); place(&f, x * e, 0.15f, z, p[3]); dq(p, 0, c->neon); }
    }
}
#include "weird_draw.h"
static void draw_stunts(void) {                 /* h_flat is set */
    static const uint32_t tube[4] = { 0xff30e8ff, 0xffff40c0, 0xffffd020, 0xffa050ff };
    for (int n = 0; n < nstunt; n++) {
        const Stunt *q = &stunts[n]; if (!visible(q->x, q->z, 24, 400)) continue;
        float dx = q->dx, dz = q->dz, rx = dz, rz = -dx; uint32_t hot = tube[n & 3];
#define AT(o, l, r, h) do { float a_ = l, b_ = r; (o)[0] = q->x + dx * a_ + rx * b_; (o)[2] = q->z + dz * a_ + rz * b_; (o)[1] = h; } while (0)
        if (q->kind == ST_KICK) {
            float p[4][3], base[5], b2 = street_y(q->x + dx * KICKL, q->z + dz * KICKL);
            for (int k = 0; k <= 4; k++) base[k] = q->y + (b2 - q->y) * k / 4 + KICKH * k / 4;
            for (int k = 0; k < 4; k++) for (int e = 0; e < 2; e++) {       /* arrows */
                float a = KICKL * k / 4, b = a + KICKL / 8, c = a + KICKL / 4, m = 6, o = e ? 11 : 1, h0 = base[k] + .03f, h1 = (base[k] + base[k + 1]) / 2 + .03f, h2 = base[k + 1] + .03f;
                AT(p[0], a, o, h0); AT(p[1], b, o, h1); AT(p[2], c, m, h2); AT(p[3], b, m, h1); dq(p, 0, mul(k & 1 ? 0xffffd020 : 0xff302c48, amb));
                AT(p[0], b, o, h1); AT(p[1], c, o, h2); AT(p[2], c, m, h2); AT(p[3], c, m, h2); dq(p, 0, mul(k & 1 ? 0xff302c48 : 0xffffd020, amb));
                AT(p[0], a, o, h0); AT(p[1], b, m, h1); AT(p[2], a, m, h0); AT(p[3], a, m, h0); dq(p, 0, mul(k & 1 ? 0xff302c48 : 0xffffd020, amb));
            }
            for (int e = 0; e < 2; e++) { float o = e ? 11.05f : 0.95f; AT(p[0], 0, o, q->y); AT(p[1], 0, o, q->y + .02f); AT(p[2], KICKL, o, base[4]); AT(p[3], KICKL, o, b2 - .2f); dq(p, 0, mul(0xffe85038, amb));
                AT(p[0], 0, o, q->y + .02f); AT(p[1], 0, o, q->y + .25f); AT(p[2], KICKL, o, base[4] + .25f); AT(p[3], KICKL, o, base[4]); dq(p, 0, hot); }
            AT(p[0], KICKL, 1, b2 - .2f); AT(p[1], KICKL, 1, base[4]); AT(p[2], KICKL, 11, base[4]); AT(p[3], KICKL, 11, b2 - .2f); dq(p, 0, mul(0xffb03828, amb));
        } else for (int k = 0; k < 28; k++) {
            float p[4][3], e[2][4]; int lit = ((int)(g.t * 14) - k) % 7 == 0;
            for (int s = 0; s < 2; s++) { float a = (k + s) * 2 * PI / 28; e[s][0] = LOOPR * sinf(a); e[s][1] = q->y + LOOPR * (1 - cosf(a)) + .04f; e[s][2] = LOOPIN + (LOOPOUT - LOOPIN) * (k + s) / 28; e[s][3] = a; }
#define RIB(i, r0, r1, c) do { AT(p[0], e[0][0], e[0][2] + (r0), e[0][1]); AT(p[1], e[1][0], e[1][2] + (r0), e[1][1]); AT(p[2], e[1][0], e[1][2] + (r1), e[1][1]); AT(p[3], e[0][0], e[0][2] + (r1), e[0][1]); dq(p, 0, c); } while (0)
            RIB(0, -3, 3, mul(k & 1 ? 0xfff0f0f8 : 0xffff7030, mul(amb, k > 7 && k < 20 ? 0xffd0c8e0 : WHITE))); RIB(0, -3.35f, -3, lit ? WHITE : hot); RIB(0, 3, 3.35f, lit ? WHITE : hot);
        }
    }
}
static const uint32_t modecol[NMODE] = { 0, 0xffffd020, 0xffff4060, 0xff40e0ff, 0xffff9030, 0xffff50d0, 0xff60ff70, 0xffa070ff };
static void columns(void) {
    head(&h_trans); weird_beams();
    if (g.state == S_PLAY && g.mode == G_FREE)
        for (int i = 0; i < NSHOP; i++) if (visible(shops[i][0], shops[i][2] - 11, 20, 500)) column(shops[i][0], shops[i][2] - 11, 3, 26, 0xffff70b0);
    if (g.state == S_PLAY && g.mode == G_FREE)
        for (int i = 0; i < NEVENT; i++) if (visible(events[i].i * CELL, events[i].j * CELL, 20, g.guide == i + 1 ? 1500 : 450) && hypotf(events[i].i * CELL - g.cam[0], events[i].j * CELL - g.cam[2]) > 24) column(events[i].i * CELL, events[i].j * CELL, g.guide == i + 1 ? 9 : 5, g.guide == i + 1 ? 120 : 50, modecol[events[i].mode]);
    const Car *p = &cars[g.who]; int hill = g.mode == G_HILL || (g.mode == G_DRIFT && !g.nroute);
    if (g.mode != G_FREE && g.mode != G_HUNT && p->cp < g.ncp && !p->finish)
        column(g.cpx[p->cp], g.cpz[p->cp], hill ? 5 : 8, hill ? 40 : 90, p->cp == g.ncp - 1 ? 0xffffffff : modecol[g.mode]);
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
static void star(float cx, float cy, float r, uint32_t c) {
    hz += 0.01f;
    for (int k = 0; k < 5; k++) {
        float a = k * PI * 0.4f, X[4], Y[4], q[4] = { 0, a - PI / 5, a, a + PI / 5 }, l[4] = { 0, 0.45f, 1, 0.45f };
        for (int i = 0; i < 4; i++) { X[i] = cx + sinf(q[i]) * l[i] * r; Y[i] = cy - cosf(q[i]) * l[i] * r; }
        vert(PVR_CMD_VERTEX, X[1], Y[1], hz, 0, 0, c); vert(PVR_CMD_VERTEX, X[2], Y[2], hz, 0, 0, c); vert(PVR_CMD_VERTEX, X[0], Y[0], hz, 0, 0, c); vert(PVR_CMD_VERTEX_EOL, X[3], Y[3], hz, 0, 0, c);
    }
}
static void arc(float cx, float cy, float r0, float r1, float a0, float a1, uint32_t c) {      /* 0 is up */
    int n = 1 + (int)(fabsf(a1 - a0) / 0.22f); hz += 0.01f;
    for (int k = 0; k <= n; k++) {
        float a = a0 + (a1 - a0) * k / n, s = sinf(a), q = -cosf(a);
        vert(PVR_CMD_VERTEX, cx + s * r1, cy + q * r1, hz, 0, 0, c); vert(k == n ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, cx + s * r0, cy + q * r0, hz, 0, 0, c);
    }
}
static void spot(float x, float y, float r, uint32_t c) { arc(x, y, 0, r, 0, 2 * PI, c); }
static const uint32_t medalcol[4] = { 0xff3a3468, 0xffd88848, 0xffd8dcf0, 0xffffd020 };
static void medal(float x, float y, float r, int m) { spot(x, y, r + 2.5f, INKC); spot(x, y, r, medalcol[m]); if (m) { spot(x, y, r * 0.68f, mixc(medalcol[m], INKC, 0.25f)); star(x, y, r * 0.6f, 0xffffffff); } }
static void diamond(float x, float y, float r, uint32_t c) {
    hz += 0.01f;
    vert(PVR_CMD_VERTEX, x - r, y, hz, 0, 0, c); vert(PVR_CMD_VERTEX, x, y - r, hz, 0, 0, c); vert(PVR_CMD_VERTEX, x, y + r, hz, 0, 0, c); vert(PVR_CMD_VERTEX_EOL, x + r, y, hz, 0, 0, c);
}
static void clock_text(char *b, float t) { sprintf(b, "%d:%04.1f", (int)(t / 60), (double)(t - 60 * (int)(t / 60))); }
/* the city from above; h_trans is set. big: the map of the races and that of three players */
static void map(float x0, float y1, float size, int big) {
    const float s = size / WORLD, w = big ? size / 128 : 1; const uint32_t hot = g.mode == G_FREE && g.state != S_MAP ? 0xffffd020 : modecol[g.state == S_MAP ? events[g.menu].mode : g.mode];
#define MX(x) (x0 + (x) * s)
#define MY(z) (y1 - (z) * s)
    hz += 0.01f; rect(x0 - 5, y1 - size - 5, x0 + size + 5, y1 + 5, hz, big ? hot : INKC);
    hz += 0.01f; rect(x0 - 3, y1 - size - 3, x0 + size + 3, y1 + 3, hz, 0xff1a1640);
    hz += 0.01f;
    static const struct { short x0, z0, x1, z1; uint32_t c; } area[] = { { 14, 1134, 306, 1426, 0xff34506c }, { 334, 1294, 626, 1586, 0xff1c5c5c }, { 1134, 1294, 1586, 1586, 0xff4c4880 },
        { 1134, 1480, 1586, 1520, 0xff2a2650 }, { 0, 868, 1600, 892, 0xff2078c0 }, { 0, -12, 1100, 0, 0xffb09070 } };
    for (unsigned k = 0; k < sizeof area / sizeof area[0]; k++) rect(MX(area[k].x0), MY(area[k].z1), MX(area[k].x1), MY(area[k].z0), hz, area[k].c);
    hz += 0.01f; uint32_t road = big ? 0xff544c94 : 0xff8078b8;
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) {
        if (street(i, j, i + 1, j)) rect(MX(i * CELL) - w, MY(j * CELL) - w, MX(i * CELL + CELL) + w, MY(j * CELL) + w, hz, road);
        if (street(i, j, i, j + 1)) rect(MX(i * CELL) - w, MY(j * CELL + CELL) - w, MX(i * CELL) + w, MY(j * CELL) + w, hz, road);
    }
    int hunt = g.state == S_MAP ? events[g.menu].mode == G_HUNT : g.mode == G_HUNT;
    if (g.ncp && !hunt) for (int pass = big ? 0 : 1; pass < 2; pass++) {           /* the way: a glow and a line */
        float q = pass ? w * 1.1f : w * 2.4f; uint32_t c = pass ? hot : (hot & 0xffffff) | 0x50000000; hz += 0.01f;
        if (g.nroute) for (int k = 0; k + 1 < g.nroute; k++) {
            float a = MX(g.rx[k] * CELL), b = MX(g.rx[k + 1] * CELL), m = MY(g.rz[k] * CELL), n = MY(g.rz[k + 1] * CELL);
            rect(fminf(a, b) - q, fminf(m, n) - q, fmaxf(a, b) + q, fmaxf(m, n) + q, hz, c);
        } else for (int k = 16; k < NPATH - 5; k += 2) { float a = MX(MX0 + mpath[k][0]), m = MY(MZ0 + mpath[k][2]); rect(a - q, m - q, a + q, m + q, hz, c); }
    }
    if (g.state == S_MAP) {
        if (g.ncp && !hunt) {
            float t = fmodf(g.t * 5, g.nroute ? g.nroute - 1 : (NPATH - 21) / 6), f = t - (int)t, x, z; int k = (int)t;         /* somebody drives ahead */
            if (g.nroute) { x = (g.rx[k] + (g.rx[k + 1] - g.rx[k]) * f) * CELL; z = (g.rz[k] + (g.rz[k + 1] - g.rz[k]) * f) * CELL; } else { k = 16 + (int)(t * 6); x = MX0 + mpath[k][0]; z = MZ0 + mpath[k][2]; }
            spot(MX(x), MY(z), 6, (hot & 0xffffff) | 0x80000000); spot(MX(x), MY(z), 3.5f, 0xffffffff);
            if (!events[g.menu].w) { float a = MX(g.cpx[g.ncp - 1]), b = MY(g.cpz[g.ncp - 1]); for (int m = 0; m < 9; m++) rect(a - 7.5f + m % 3 * 5, b - 7.5f + m / 3 * 5, a - 2.5f + m % 3 * 5, b - 2.5f + m / 3 * 5, hz + 0.001f, m & 1 ? INKC : 0xffffffff); hz += 0.01f; }
        }
        for (int k = 0; k < NEVENT; k++) {
            float x = MX(events[k].i * CELL), y = MY(events[k].j * CELL); int on = k == g.menu; float r = on ? 11 + 2.5f * sinf(g.t * 6) : 7.5f;
            if (on) { diamond(x, y, r + 7, (modecol[events[k].mode] & 0xffffff) | 0x60000000); diamond(x, y, r + 3.5f, 0xffffffff); } else diamond(x, y, r + 3, INKC);
            diamond(x, y, r, modecol[events[k].mode]); if (g.medal[k] && g.nh < 2) { spot(x + 6, y + 6, 4.5f, INKC); spot(x + 6, y + 6, 3.2f, medalcol[g.medal[k]]); }
        }
        if (g.from == S_PLAY && g.nh < 2) { arrow(MX(cars[0].x), MY(cars[0].z), cars[0].yaw, 11, 0xffffffff); arrow(MX(cars[0].x), MY(cars[0].z), cars[0].yaw, 8, 0xff30b0ff); }
        return;
    }
    if (g.mode == G_FREE) for (int k = 0; k < NEVENT; k++) { int on = g.guide == k + 1; diamond(MX(events[k].i * CELL), MY(events[k].j * CELL), on ? 4.5f + sinf(g.t * 8) : 2.6f, on ? 0xffffffff : modecol[events[k].mode]); }
    if (g.mode == G_FREE) for (int k = 0; k < NSHOP; k++) rect(MX(shops[k][0]) - 2.5f, MY(shops[k][2]) - 2.5f, MX(shops[k][0]) + 2.5f, MY(shops[k][2]) + 2.5f, hz, 0xffff70b0);
    if (g.nh < 2 && g.mode != G_FREE && g.mode != G_HUNT && cars[0].cp < g.ncp) { int k = cars[0].cp; diamond(MX(g.cpx[k]), MY(g.cpz[k]), 5, 0xffffffff); }
    { float x, z; if (weird.kind && weird_where(&x, &z)) { hz += 0.01f; diamond(MX(x), MY(z), 6 + sinf(g.t * 9), INKC); diamond(MX(x), MY(z), 4 + sinf(g.t * 9), 0xffff50d0); } }
    hz += 0.01f;
    if (g.heat >= 1) for (int k = FIRSTP; k < FIRSTT; k++) if (cars[k].kind) rect(MX(cars[k].x) - 2.5f, MY(cars[k].z) - 2.5f, MX(cars[k].x) + 2.5f, MY(cars[k].z) + 2.5f, hz, (int)(g.t * 6 + k) & 1 ? 0xffffd020 : 0xff50c0ff);
    float r = big ? 1.7f : 1;
    for (int k = NRIVAL; k >= g.nh; k--) if (cars[k].kind) { hz += 0.01f; rect(MX(cars[k].x) - 2 * r, MY(cars[k].z) - 2 * r, MX(cars[k].x) + 2 * r, MY(cars[k].z) + 2 * r, hz, 0xffff4050); }
    for (int k = g.nh - 1; k >= 0; k--) { arrow(MX(cars[k].x), MY(cars[k].z), cars[k].yaw, 6.4f * r, g.nh > 1 ? 0xffffffff : INKC); arrow(MX(cars[k].x), MY(cars[k].z), cars[k].yaw, 4.5f * r, g.nh > 1 ? cars[k].color : 0xff60f0ff); }
}
static int racing(void) { return g.mode == G_SPRINT || g.mode == G_HILL || g.mode == G_STUNT || g.mode == G_DRAG; }
static int field(void) { int n = 0; for (int i = 0; i <= NRIVAL; i++) n += cars[i].kind != K_NONE; return n; }
static void fit(float x, float y, const char *s, float k, float most, uint32_t col, int align) { float w = textw(s, 1); text(x, y, s, w * k > most ? most / w : k, col, align); }
static void tacho(const Car *p, float x, float y, float R) {       /* the green part is where a gear wants to be changed */
    char b[8]; const float A = 2.2f; int hot = p->rpm >= SHIFT0 && p->rpm <= SHIFT1 && p->gear < 6 && g.count <= 0.6f;
#define RA(v) (-A + 2 * A * (v) / 1.1f)
    head(&h_trans);
    if (hot) spot(x, y, R * 1.2f, 0x8040ff80);
    spot(x, y, R + 5, INKC); spot(x, y, R, 0xff241e48);
    arc(x, y, R * 0.8f, R * 0.95f, RA(0), RA(SHIFT0), 0xff6860a8);
    if (g.count > 0.6f) arc(x, y, R * 0.74f, R * 0.95f, RA(0.72f), RA(0.92f), 0xff40ff80); else arc(x, y, R * 0.74f, R * 0.95f, RA(SHIFT0), RA(SHIFT1), 0xff40ff80);
    arc(x, y, R * 0.8f, R * 0.95f, RA(SHIFT1), RA(1.1f), 0xffff3050);
    if (p->heat > 0.3f && !p->blown) arc(x, y, R * 0.58f, R * 0.68f, -A, -A + 2 * A * clampf(p->heat / 2.6f, 0, 1), (int)(g.t * 8) & 1 ? 0xffffffff : 0xffff3050);
    float a = RA(clampf(p->rpm, 0, 1.1f)), s = sinf(a), c = -cosf(a), t = R * 0.045f; hz += 0.01f;
    vert(PVR_CMD_VERTEX, x + c * t, y - s * t, hz, 0, 0, 0xffffffff); vert(PVR_CMD_VERTEX, x + s * R * 0.9f, y + c * R * 0.9f, hz, 0, 0, 0xffffffff); vert(PVR_CMD_VERTEX_EOL, x - c * t, y + s * t, hz, 0, 0, 0xffffffff);
    spot(x, y, R * 0.4f, hot ? 0xff40ff80 : INKC);
    head(&h_font); sprintf(b, "%d", p->gear); text(x, y - R * 0.36f, b, R / 38, hot ? INKC : 0xffffffff, 1);
}
static void progress(float x0, float x1, float y) {     /* of the drag race */
    head(&h_trans); hz += 0.01f; rect(x0 - 3, y - 4, x1 + 3, y + 4, hz, INKC); hz += 0.01f; rect(x0, y - 1.5f, x1, y + 1.5f, hz, 0xff8078b8);
    float dx = g.rx[1] - g.rx[0], dz = g.rz[1] - g.rz[0], all = (g.nroute - 1) * CELL;
    for (int k = NRIVAL; k >= 0; k--) if (cars[k].kind) { float s = clampf(((cars[k].x - g.rx[0] * CELL) * dx + (cars[k].z - g.rz[0] * CELL) * dz) / all, 0, 1), x = x0 + (x1 - x0) * s; diamond(x, y, k < g.nh ? 10 : 8, k < g.nh ? 0xffffffff : INKC); diamond(x, y, k < g.nh ? 7 : 6, cars[k].color); }
}
static void speedlines(const Car *p) {
    if (g.state != S_PLAY || (!p->boosting && p->vf <= 62) || p->wreck > 0 || p->loop) return;
    head(&h_trans); float q = (X1 - X0) / 640, e = (Y1 - Y0) / 480; uint32_t c = p->neon && nt > 0.3f ? (mixc(0xffffffff, p->neon, 0.55f) & 0xffffff) | 0xb0000000 : 0xb0ffffff;
    for (int i = 0; i < (split ? 8 : 14); i++) {
        float a = (rnd() & 1023) * PI / 512, r = 270 + frnd() * 90, s = sinf(a), k = cosf(a), w = 0.012f;
        vert(PVR_CMD_VERTEX, CX + s * r * q, CY + k * r * 0.75f * e, hz, 0, 0, c);
        vert(PVR_CMD_VERTEX, CX + sinf(a - w) * 480 * q, CY + cosf(a - w) * 400 * e, hz, 0, 0, c);
        vert(PVR_CMD_VERTEX_EOL, CX + sinf(a + w) * 480 * q, CY + cosf(a + w) * 400 * e, hz, 0, 0, c);
    }
}
static void gate_arrow(const Car *p, float y, float r) {
    float x = 0, z = 0; int on = 0;
    if (g.state != S_PLAY) return;
    if (g.mode == G_FREE && g.guide) { on = 1; x = events[g.guide - 1].i * CELL; z = events[g.guide - 1].j * CELL; }
    else if (g.mode == G_FREE && weird.kind) on = weird_where(&x, &z);
    else if (g.mode != G_FREE && g.mode != G_HUNT && g.mode != G_DRAG && p->cp < g.ncp && !p->finish) { on = 1; x = g.cpx[p->cp]; z = g.cpz[p->cp]; }
    else if (g.mode == G_HUNT) { float best = 1e9f; for (int k = 0; k <= NRIVAL; k++) { const Car *c = &cars[k]; if (c == p || !c->kind || c->wreck > 0) continue; float d = hypotf(c->x - p->x, c->z - p->z); if (d < best) { best = d; x = c->x; z = c->z; on = d > 25; } } }
    if (!on) return;
    float a = wrap(atan2f(x - p->x, z - p->z) - g.camyaw);
    if (g.mode == G_FREE && !g.guide && fabsf(a) < 0.4f && hypotf(x - p->x, z - p->z) < 110) return;       /* cannot be overlooked */
    head(&h_trans); arrow(CX, y, a, r * 1.3f, INKC); arrow(CX, y + 1, a, r, g.mode != G_FREE ? modecol[g.mode] : g.guide ? modecol[events[g.guide - 1].mode] : 0xffff50d0);
}
static uint32_t boost_colour(const Car *p) { return p->boosting ? 0xff60e0ff : p->boost >= 100 ? (((int)(g.t * 8) & 1) ? 0xffffffff : 0xff50f090) : 0xffff9028; }
static float kmh(const Car *p) { return (p->wreck > 0 ? hypotf(p->vx, p->vz) : fabsf(p->vf)) * 3.6f + 0.5f; }
static void result_line(char *b, const Car *c) {
    char t[24]; clock_text(t, c->finish);
    if (g.mode == G_DRIFT) sprintf(b, L(POINTS), (int)c->pts); else if (g.mode == G_HUNT) sprintf(b, "%d", c->hunted); else if (c->finish > 0 && c->finish < 9000) strcpy(b, t); else strcpy(b, L(NOTDONE));
}
/* everything for one of several players */
static void hud_split(int n) {
    const Car *p = &cars[n]; char b[64]; int r = X0 > 0; float W = X1 - X0, ax = r ? X1 - 24 : X0 + 24, top = Y0 + (Y0 > 0 ? 6 : 18), low = Y1 - (Y0 > 0 ? 22 : 8), bx = r ? ax - 118 : ax;
    speedlines(p); gate_arrow(p, top + 20, 14);
    head(&h_trans);
    slab(bx - 4, low - 16, bx + 116, low, INKC); slab(bx - 1, low - 13, bx + 113, low - 3, 0xff58506c);
    if (p->boost > 1) slab(bx - 1, low - 13, bx - 1 + 114 * p->boost / 100, low - 3, boost_colour(p));
    slab(r ? ax - 34 : ax - 4, top, r ? ax + 2 : ax + 32, top + 20, p->color);
    head(&h_font);
    sprintf(b, "%d", n + 1); text(r ? ax - 14 : ax + 16, top - 2, b, 0.75f, 0xffffffff, 1);
    sprintf(b, "%d.", p->place); text(r ? ax - 42 : ax + 40, top - 6, b, 1.25f, 0xffffd020, r ? 2 : 0);
    if (g.mode == G_DRIFT) sprintf(b, "%d", (int)p->pts); else if (g.mode == G_HUNT) sprintf(b, "%d", p->hunted); else b[0] = 0;
    if (b[0]) text(ax, top + 24, b, 0.9f, 0xffffffff, r ? 2 : 0);
    if (g.mode == G_DRIFT && p->chain > 20) { sprintf(b, "%d x%d", (int)p->chain, p->mult); text(CX, CY - 40, b, 1, modecol[G_DRIFT], 1); }
    sprintf(b, "%d", (int)kmh(p)); text(r ? ax : ax + 2, low - 46, b, 0.95f, 0xffffffff, r ? 2 : 0);
    if (g.mode == G_DRAG && !p->finish) tacho(p, CX, Y1 - (Y0 > 0 ? 58 : 44), 34);
    head(&h_font);
    if (p->finish && g.state == S_PLAY) { sprintf(b, "%d.", p->place); text(CX, CY - 44, b, 2.4f, 0xffffd020, 1); fit(CX, CY + 14, L(FINISHED), 1, W - 30, 0xffffffff, 1); }
    else if (g.count > 0.6f) { sprintf(b, "%d", (int)(g.count - 0.6f) + 1); text(CX, CY - 30, b, 2.2f, 0xffffd020, 1); }
    else if (g.msgt > 0) { fit(CX, CY - 62, g.msg, 0.95f + 0.6f * fmaxf(0, g.msgt - 2), W - 24, 0xffffffff, 1); if (g.sub[0]) fit(CX, CY - 32, g.sub, 0.6f, W - 24, 0xffffd020, 1); }
}
static void hud_shared(void) {                  /* between the windows */
    char b[48]; head(&h_trans); hz += 1; rect(0, 224, 640, 256, hz, INKC);
    if (g.nh > 2) { hz += 0.01f; rect(318, 0, 322, 480, hz, INKC); }
    if (g.nh == 3) { hz += 0.01f; rect(322, 256, 640, 480, hz, 0xff120e2c); }
    if (g.mode == G_DRAG) progress(g.nh == 3 ? 350 : 250, g.nh == 3 ? 600 : 390, g.nh == 3 ? 300 : 240); else if (g.nh == 3) map(388, 458, 184, 1); else map(g.nh == 2 ? 512 : 276, g.nh == 2 ? 284 : 284, 88, 0);
    head(&h_font);
    int run = g.over > 0 || !racing(); clock_text(b, run ? g.limit : g.clock); if (g.mode == G_TIME && !g.over) clock_text(b, g.clock);
    text(40, 226, b, 0.85f, run && g.limit < 10 && ((int)(g.t * 4) & 1) ? 0xffff5050 : 0xffffffff, 0);
    fit(g.nh == 2 ? 490 : 604, 229, g.ev >= 0 ? events[g.ev].name : LN(FREE, g.mode), 0.7f, 200, modecol[g.mode], 2);
}
static void hud(void) {                         /* one player, and the menus of all */
    const Car *p = &cars[0]; char b[96]; static float bars;
    int play = (g.state == S_PLAY || g.state == S_PAUSE) && g.nh < 2, drag = g.mode == G_DRAG;
    if (play) speedlines(p);
    /* the cinema: when somebody flies, and before the start */
    int film = play && g.state == S_PLAY && (p->wreck > 0 || g.focust > 0.05f || p->loop || (g.mode != G_FREE && g.count > 1.1f)); bars += ((film ? 24 : 0) - bars) * 0.18f;
    head(&h_trans); if (bars > 1) { hz += 0.01f; rect(0, 0, 640, bars, hz, 0xff08060f); rect(0, 480 - bars, 640, 480, hz, 0xff08060f); }
    int radio = g.radiot > 0 && play, song = song_wanted();
    if (radio) { slab(38, 284, 262, 328, 0xe01a1628); arrow(52, 297, 0, 6, 0xffffd020); arrow(48, 316, PI, 6, 0xffffd020); }
    if (play) {
        if (!drag) map(40, 436, 96, 0);
        slab(396, 404, 604, 432, INKC); slab(401, 408, 599, 428, 0xff58506c);
        if (p->boost > 1) slab(401, 408, 401 + 198 * p->boost / 100, 428, boost_colour(p));
        gate_arrow(p, weird.kind ? 94 : 74, 23);
        head(&h_trans);
        if (g.heat >= 1) {
            for (int k = 0; k < 5; k++) star(480 + k * 27, 118, 14, INKC);
            for (int k = 0; k < 5; k++) star(480 + k * 27, 118, 10, k < (int)g.heat && !(g.calm > 5 && ((int)(g.t * 5) & 1)) ? 0xffffd020 : 0xff58506c);
            if (g.bust > 0.1f) { slab(466, 136, 600, 148, INKC); slab(468, 138, 468 + 130 * clampf(g.bust / 2.2f, 0, 1), 146, 0xffff4050); }
        }
        weird_hud(0);
        if (drag) { progress(200, 440, 48); tacho(p, 320, 388, 62); }
    }
    head(&h_trans);
    if (g.state == S_PAINT) {
        slab(130, 326, 510, 462, 0xe01a1628); slab(146, 334 + g.menu * 32, 494, 364 + g.menu * 32, 0xffe84838);
        for (int k = 0; k < 3; k++) for (int e = -1; e <= 1; e += 2) arrow(e < 0 ? 266 : 482, 349 + k * 32, e * PI / 2, 8, 0xffffd020);
    }
    if (g.state == S_TITLE) { slab(44, 214, 330, 222, 0xffff50d0); slab(48, 216, 326, 219, 0xffffffff); slab(40, 234 + g.menu * 28, 340, 261 + g.menu * 28, 0xe0e84838); }
    int over = g.state == S_RESULT && g.nh > 1, y = over ? 288 : 262;
    if (g.state == S_PAUSE || g.state == S_RESULT) { hz += 1; slab(150, over ? 104 : 140, 480, y + (g.state == S_PAUSE ? 154 : 118), 0xe81a1628); slab(150, over ? 104 : 140, 480, over ? 108 : 144, g.mode == G_FREE ? 0xffff50d0 : modecol[g.mode]); slab(170, y + g.menu * 36, 460, y + 32 + g.menu * 36, 0xffe84838); }
    if (g.state == S_RESULT && g.nh < 2) medal(224, 176, 22, g.won3);

    head(&h_font);
    if (radio) { text(68, 284, song < 0 ? L(RADIOOFF) : g.radio ? stations[song] : L(AUTODJ), 0.62f, 0xffffd020, 0); if (song >= 0) text(64, 305, songs[song], fminf(0.62f, 186 / textw(songs[song], 1)), 0xffffffff, 0); }
    if (play) {
        weird_hud(1); sprintf(b, "%d", (int)kmh(p));
        text(556, 326, b, 1.7f, 0xffffffff, 2); text(562, 354, "km/h", 0.75f, 0xffffffff, 0);
        text(410, 381, p->boosting ? L(BOOSTING) : p->boost >= 100 ? L(READY) : g.oncoming ? L(ONCOMING) : "BOOST", 0.66f, p->boost >= 100 || p->boosting ? 0xff80ffb0 : g.oncoming ? 0xffff9070 : 0xffffffff, 0);
        if (racing()) { sprintf(b, "%d.", g.place); text(40, 26, b, 2, 0xffffd020, 0); sprintf(b, L(OF6), field()); text(98, 60, b, 0.8f, 0xffffffff, 0); }
        if (g.mode == G_HUNT) { sprintf(b, "%d/%d", g.hunted, g.goal); text(40, 30, b, 1.6f, 0xffff6070, 0); }
        if (g.mode == G_TIME) { sprintf(b, L(GATES), p->cp < g.ncp ? p->cp + 1 : g.ncp, g.ncp); text(40, 34, b, 1, 0xffffffff, 0); }
        if (g.mode == G_DRIFT) {
            int k = 0; while (k < 2 && p->pts >= driftgoal[k]) k++;
            sprintf(b, "%d", (int)p->pts); text(40, 26, b, 1.6f, modecol[G_DRIFT], 0); sprintf(b, "/ %d", driftgoal[k]); text(44, 68, b, 0.8f, medalcol[k + 1], 0);
            if (p->chain > 20) { sprintf(b, "%d", (int)p->chain); text(320, 206, b, 1.5f + fminf(1, p->chain / 6000), 0xffffffff, 1); sprintf(b, "x%d", p->mult); text(320, 178, b, 1.1f, modecol[G_DRIFT], 1); }
        }
        if (g.mode == G_FREE) { sprintf(b, L(CRATES), g.ncrate, NCRATE); text(40, 34, b, 0.9f, 0xffffffff, 0); text(38, 60, L(OPENMAP), 0.62f, 0xffc8c0f0, 0); }
        else { clock_text(b, g.limit); text(600, 30, b, 1.4f, g.limit < 8 && ((int)(g.t * 4) & 1) ? 0xffff5050 : 0xffffffff, 2); }
        sprintf(b, "%d", g.score); text(600, g.mode == G_FREE ? 34 : 76, b, 0.8f, 0xffffe890, 2);
        if (drag && p->rpm >= SHIFT0 && p->rpm <= SHIFT1 && p->gear < 6 && g.count <= 0) text(320, 284, L(SHIFT), 1.1f, 0xff40ff80, 1);
        if (g.count > 0.6f) { sprintf(b, "%d", (int)(g.count - 0.6f) + 1); float k = g.count - 0.6f - (int)(g.count - 0.6f); text(320, 190 - 14 * k, b, 3.2f + 0.8f * k, 0xffffd020, 1); }
        else if (g.near_event && g.mode == G_FREE && g.state == S_PLAY) { const Event *e = &events[g.near_event - 1]; text(320, 272, e->name, 1.2f, modecol[e->mode], 1); sprintf(b, "%s  -  %s", LN(FREE, e->mode), L(STARTRACE)); text(320, 308, b, 0.8f, 0xffffffff, 1); }
        if (g.msgt > 0 && g.state != S_PAUSE) { float k = g.count > 0.6f ? 1.4f : 1.4f + fmaxf(0, g.msgt - 2) * 2; fit(320, 124, g.msg, k, 590, g.mode != G_FREE && g.count > 0.6f ? modecol[g.mode] : 0xffffffff, 1); if (g.sub[0]) fit(320, 172, g.sub, 0.8f, 600, 0xffffd020, 1); }
    }
    if (g.state == S_TITLE) {
        text(44, 88, "DULLSVILLE", 2.5f, 0xffffe0a8, 0); text(72, 150, "DRIFT", 2.5f, 0xffff9838, 0);
        sprintf(b, L(CAR), LN(CAR0, p->model & 3)); const char *const item[7] = { L(FREE), L(RACEMAP), L(MULTI), b, L(INTRO), L(KEYS), L(LANGUAGE) };
        for (int i = 0; i < 7; i++) text(56, 232 + i * 28, item[i], 0.95f, 0xffffffff, 0);
        char c[48]; int n = 0; for (int e = 0; e < NEVENT; e++) n += g.medal[e] > 0; sprintf(c, L(MEDALS), n, NEVENT); text(600, 380, c, 0.7f, 0xffffd020, 2);
        text(600, 404, L(START), 0.8f, 0xffffffff, 2);
        text(320, 434, "A Dreamcast game by Pascal Papara", 0.6f, 0xffffffff, 1);
    }
    if (g.state == S_PAINT) {
        text(320, 40, L(WORKSHOP), 1.8f, 0xffff90c0, 1);
        const char *const what[3][2] = { { L(PAINT), LN(P0, g.paint) }, { L(STRIPE), LN(S0, g.stripe) }, { L(NEON), LN(N0, g.neon) } };
        for (int k = 0; k < 3; k++) { text(158, 332 + 32 * k, what[k][0], 0.85f, 0xffffffff, 0); text(374, 332 + 32 * k, what[k][1], 0.85f, k == 2 && g.neon ? neons[g.neon] : 0xffffffff, 1); }
        text(320, 434, L(DONE), 0.7f, 0xffffd020, 1);
    }
    if (g.state == S_PAUSE) { text(320, 172, L(PAUSE), 1.6f, 0xffffffff, 1); for (int k = 0; k < 4; k++) text(190, 261 + 36 * k, k == 0 ? L(CONTINUE) : k == 1 ? L(RACEMAP) : k == 2 ? L(KEYS) : L(TOTITLE), 0.95f, 0xffffffff, 0); }
    if (g.state == S_RESULT) {
        for (int k = 0; k < 3; k++) text(190, y - 1 + 36 * k, k == 0 ? L(AGAIN) : k == 1 ? L(RACEMAP) : g.nh > 1 ? L(TOTITLE) : L(FREE), 0.95f, 0xffffffff, 0);
        if (g.nh > 1) {
            for (int k = 0; k < g.nh; k++) {
                int row = 0; for (int o = 0; o < g.nh; o++) row += cars[o].place < cars[k].place;
                char c[32]; sprintf(b, L(PLAYER), k + 1); text(256 - 6 * row, 150 + row * 32, b, 0.9f, mixc(cars[k].color, 0xffffffff, 0.35f), 0); sprintf(c, "%d.", cars[k].place); text(216 - 6 * row, 150 + row * 32, c, 0.9f, 0xffffd020, 0);
                result_line(b, &cars[k]); fit(504 - 6 * row, 151 + row * 32, b, 0.8f, 118, 0xffffffff, 2);
            }
            int w = 0; for (int k = 1; k < g.nh; k++) if (cars[k].place < cars[w].place) w = k;
            char c[32]; sprintf(c, L(PLAYER), w + 1); sprintf(b, "%s!", c); text(360, 112, b, 1.2f, 0xffffffff, 1);
        } else {
            int m = g.won3; fit(352, 150, m ? (m == 3 ? L(GOLD) : m == 2 ? L(SILVER) : L(BRONZE)) : p->blown ? L(BLOWN) : g.limit <= 0 ? L(TIMEUP) : L(BEATEN), 1.4f, 200, m ? medalcol[m] : 0xffff7070, 1);
            char c[16]; clock_text(c, g.clock);
            if (racing() && p->finish && p->finish < 9000) sprintf(b, L(PLACE), g.place, c); else if (g.mode == G_HUNT) sprintf(b, "%d/%d  -  %s", g.hunted, g.goal, c); else if (g.mode == G_DRIFT) sprintf(b, L(POINTS), (int)p->pts); else sprintf(b, "%s", c);
            text(320, 214, b, 0.9f, 0xffffffff, 1);
        }
    }
}
static void toasty(void) {                      /* leans in from the right, stays a moment, leans out */
    if (g.toast <= 0 || g.state != S_PLAY) return;
    float in = clampf(fminf((1.8f - g.toast) / 0.18f, g.toast / 0.22f), 0, 1); in = in * (2 - in);
    float x = 640 - 470 * in, y = 480 - 235; hz += 1;
    head(&h_toast);
    vert(PVR_CMD_VERTEX, x, 480, hz, 0, 1, 0xffffffff); vert(PVR_CMD_VERTEX, x, y, hz, 0, 0, 0xffffffff); vert(PVR_CMD_VERTEX, x + 470, 480, hz, 1, 1, 0xffffffff); vert(PVR_CMD_VERTEX_EOL, x + 470, y, hz, 1, 0, 0xffffffff);
    head(&h_font);
    text(x + 450 - textw(L(TOASTY), 1.7f), 222, L(TOASTY), 1.7f, 0xffffd020, 0);
}

#include "intro_draw.h"

/* ------------------------------------------------------------------ frame */
static void camera_matrix(void) {
    float f[3] = { g.look[0] - g.cam[0], g.look[1] - g.cam[1], g.look[2] - g.cam[2] }, l = 1 / sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int i = 0; i < 3; i++) camf[i] = f[i] * l;
    l = 1 / hypotf(camf[0], camf[2]);
    camr[0] = camf[2] * l; camr[1] = 0; camr[2] = -camf[0] * l;
    camu[0] = camf[1] * camr[2] - camf[2] * camr[1]; camu[1] = camf[2] * camr[0] - camf[0] * camr[2]; camu[2] = camf[0] * camr[1] - camf[1] * camr[0];
    F = (X1 - X0) * 0.5f / tanf(g.fov * 0.5f);
    for (int c = 0; c < 3; c++) { view[c][0] = F * camr[c] + CX * camf[c]; view[c][1] = -F * camu[c] + CY * camf[c]; view[c][2] = 0; view[c][3] = camf[c]; }
    for (int r = 0; r < 4; r++) view[3][r] = -(view[0][r] * g.cam[0] + view[1][r] * g.cam[1] + view[2][r] * g.cam[2]);
}
/* window k of n: the whole screen, two halves or four quarters, all of whole tiles of 32 pixels */
static void window(int k, int n) {
    int row = n == 2 ? k : k >> 1, col = n == 2 ? 0 : k & 1;
    split = n > 1; X0 = 0; Y0 = 0; X1 = 640; Y1 = 480;
    if (split) { Y0 = row * 256; Y1 = Y0 + 224; if (n > 2) { X0 = col * 320; X1 = X0 + 320; } }
    CX = (X0 + X1) / 2; CY = (Y0 + Y1) / 2;
    if (split) { uint32_t c[8] __attribute__((aligned(32))) = { PVR_CMD_USERCLIP, 0, 0, 0, (uint32_t)X0 / 32, (uint32_t)Y0 / 32, (uint32_t)X1 / 32 - 1, (uint32_t)Y1 / 32 - 1 }; pvr_prim(c, 32); }
}
static void player_window(int k) { use_view(k); window(k, g.nh); camera_matrix(); mat_load(&view); }
static void whole(void) { use_view(0); window(0, 1); }

/* the colours of the hour, from one to the next */
static void light(void) {
    static const struct { float t; uint32_t amb, ink, band[5]; } H[] = {
        { 0.00f, 0xffffe8d0, INKC,       { 0xff4078d0, 0xff6098e0, 0xff98b8f0, 0xffe0c8e0, 0xfffff0d8 } },
        { 0.06f, 0xffffffff, INKC,       { 0xff2c8ce0, 0xff48a8ec, 0xff6cc4f4, 0xff98dcf8, 0xffc8f0f8 } },
        { 0.28f, 0xffffffff, INKC,       { 0xff2c8ce0, 0xff48a8ec, 0xff6cc4f4, 0xff98dcf8, 0xffc8f0f8 } },
        { 0.34f, 0xffffd8b8, INKC,       { 0xff4060c0, 0xff8070c8, 0xffe088b0, 0xffffa878, 0xffffd888 } },
        { 0.39f, 0xffe098a8, 0xff20143c, { 0xff2c1c78, 0xff702c98, 0xffd03c90, 0xffff6858, 0xffffb050 } },
        { 0.44f, 0xff9878b8, 0xff241848, { 0xff141050, 0xff301c78, 0xff702890, 0xffb83888, 0xffe85c78 } },
        { 0.48f, 0xff6866b0, 0xff2a2060, { 0xff080824, 0xff100e3c, 0xff1c1658, 0xff302078, 0xff4a2c90 } },
        { 0.88f, 0xff6866b0, 0xff2a2060, { 0xff080824, 0xff100e3c, 0xff1c1658, 0xff302078, 0xff4a2c90 } },
        { 0.94f, 0xffb8a0c8, 0xff20183c, { 0xff283078, 0xff5048a0, 0xff9868b8, 0xffe890a8, 0xffffc098 } },
        { 1.00f, 0xffffe8d0, INKC,       { 0xff4078d0, 0xff6098e0, 0xff98b8f0, 0xffe0c8e0, 0xfffff0d8 } } };
    static float far_ = 0; int day = g.state == S_INTRO, k = 0; float t = day ? 0.15f : g.tod;
    while (k < (int)(sizeof H / sizeof H[0]) - 2 && t >= H[k + 1].t) k++;
    float f = clampf((t - H[k].t) / (H[k + 1].t - H[k].t), 0, 1); int same = H[k].amb == H[k + 1].amb;
    amb = same ? H[k].amb : mixc(H[k].amb, H[k + 1].amb, f); inkc = mixc(H[k].ink, H[k + 1].ink, f);
    for (int i = 0; i < 5; i++) bands[i] = same ? H[k].band[i] : mixc(H[k].band[i], H[k + 1].band[i], f);
    nt = day ? 0 : night(); dusky = clampf(1 - fabsf(t - 0.40f) / 0.07f, 0, 1) + clampf(1 - fabsf(t - 0.96f) / 0.05f, 0, 1);
    weird_light();
    float r = (bands[4] >> 16 & 255) / 255.0f, e = (bands[4] >> 8 & 255) / 255.0f, b = (bands[4] & 255) / 255.0f;
    pvr_set_bg_color(r, e, b); pvr_fog_table_color(1, r, e, b);
    seefar = g.state == S_INTRO || g.nh < 2 ? 1 : g.nh == 2 ? 0.7f : 0.4f;
    if (far_ != seefar) { far_ = seefar; pvr_fog_table_linear(170 * seefar, (FAR - 40) * seefar); }
}
static void clouds(void) {
    float hy = horizon(), cy = atan2f(camf[0], camf[2]); uint32_t c = mixc(0xffffffff, bands[3], fmaxf(dusky * 0.45f, nt * 0.85f));
    head(&h_cloud);
    for (int i = 0; i < 9; i++) {
        float a = wrap(i * 0.7f + (i & 1) * 0.2f + g.t * 0.002f - cy);
        if (fabsf(a) > 1.1f) continue;
        float x = CX + F * tanf(a), s = F * (0.07f + 0.02f * (i % 3)), y = hy - F * (0.16f + 0.05f * (i * 5 % 4));
        if (x + s * 1.6f < X0 || x - s * 1.6f > X1) continue;
        vert(PVR_CMD_VERTEX, x - s * 1.6f, y + s, 0.0002f, 0.01f, 0.49f, c); vert(PVR_CMD_VERTEX, x - s * 1.6f, y - s, 0.0002f, 0.01f, 0.01f, c);
        vert(PVR_CMD_VERTEX, x + s * 1.6f, y + s, 0.0002f, 0.49f, 0.49f, c); vert(PVR_CMD_VERTEX_EOL, x + s * 1.6f, y - s, 0.0002f, 0.49f, 0.01f, c);
    }
}
static void trees(void) {
    for (int kind = 0; kind < 3; kind++) {
        head(&h_tree[kind]);
        for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) {
            if (!city[i][j].ntree || !visible(chunks[i][j].cx, chunks[i][j].cz, 118, 400)) continue;
            for (int k = 0; k < city[i][j].ntree; k++) { const Tree *t = &city[i][j].tree[k]; if (t->kind == kind) board(t->x, t->y - 0.1f, t->z, t->size * 0.5f, t->size, 0, 0.01f, 1, 0.99f, amb); }
        }
        if (kind == 2) for (int k = 0; k < 24; k++) if (visible(palms[k].x, palms[k].z, 5, 400)) board(palms[k].x, palms[k].y - 0.1f, palms[k].z, palms[k].size * 0.5f, palms[k].size, 0, 0.01f, 1, 0.99f, amb);
    }
}

/* the map of the races: nothing of the city has to be drawn */
static void map_screen(void) {
    const Event *e = &events[g.menu]; char b[96], t[32]; uint32_t hot = modecol[e->mode]; hz = 10;
    head(&h_trans); rect(0, 0, 640, 480, hz, 0xff0c0a24); hz += 0.01f;
    for (int k = 0; k < 16; k++) { float a = k * 42 + fmodf(g.t * 14, 42) - 42; vert(PVR_CMD_VERTEX, a, 480, hz, 0, 0, 0xff141038); vert(PVR_CMD_VERTEX, a + 96, 0, hz, 0, 0, 0xff141038); vert(PVR_CMD_VERTEX, a + 14, 480, hz, 0, 0, 0xff141038); vert(PVR_CMD_VERTEX_EOL, a + 110, 0, hz, 0, 0, 0xff141038); }
    map(38, 440, 356, 1);
    slab(410, 78, 622, 82, hot); slab(410, 148, 426 + 0.8f * textw(e->mode == G_SPRINT && e->w ? L(CIRCUIT) : LN(FREE, e->mode), 1), 172, hot);
    for (int k = 0; k < 3; k++) star(424 + k * 24, 214, 11, k < e->level ? hot : 0xff3a3468);
    if (g.nh < 2) medal(590, 262, 17, g.medal[g.menu]);
    for (int m = 1, r = 0; m < NMODE; m++, r++) { float x = 420 + r % 2 * 104, y = 344 + r / 2 * 21; diamond(x, y, m == e->mode ? 8 : 6, modecol[m]); }
    head(&h_font);
    text(38, 28, L(RACEMAP), 1.3f, 0xffffffff, 0);
    int n = 0; for (int k = 0; k < NEVENT; k++) n += g.medal[k] > 0;
    if (g.nh < 2) { sprintf(b, L(MEDALS), n, NEVENT); text(604, 38, b, 0.75f, 0xffffd020, 2); }
    fit(414, 92, e->name, 1.25f, 196, 0xffffffff, 0);
    const char *kind = e->mode == G_SPRINT && e->w ? L(CIRCUIT) : LN(FREE, e->mode); fit(420, 147, kind, 0.8f, 190, 0xffffffff, 0);
    float km = 0; for (int k = 0; k + 1 < g.nroute; k++) km += CELL / 1000; if (!g.nroute) km = 1.6f;
    if (e->mode == G_HUNT) sprintf(b, "3 / 5 / 8"); else { sprintf(b, "%.1f km", (double)km); if (e->laps) { sprintf(t, L(LAPS), e->laps); strcat(b, "  -  "); strcat(b, t); } }
    text(414, 178, b, 0.75f, 0xffc8c0f0, 0);
    fit(414, 230, e->mode == G_DRAG && g.pedals ? L(H_DRAG2) : LN(H_FREE, e->mode), 0.62f, 206, 0xffffffff, 0);
    if (g.nh < 2) {
        if (g.best[g.menu] > 0) { if (e->mode == G_DRIFT || e->mode == G_HUNT) sprintf(t, "%d", (int)g.best[g.menu]); else clock_text(t, g.best[g.menu]); sprintf(b, L(BEST), t); } else strcpy(b, L(NEVER));
        fit(414, 254, b, 0.75f, 154, 0xffffd020, 0);
    }
    for (int m = 1, r = 0; m < NMODE; m++, r++) fit(434 + r % 2 * 104, 335 + r / 2 * 21, LN(FREE, m), 0.55f, 74, m == e->mode ? 0xffffffff : 0xffa8a0d0, 0);
    fit(320, 450, g.nh > 1 ? L(MAPKEYS2) : L(MAPKEYS), 0.75f, 600, 0xffffffff, 1);
}
/* what the buttons do */
static void keys_screen(void) {
    int p = g.pedals; hz = 10;
    const char *const row[10][2] = { { L(KSTEER), L(KPAD) }, { L(KGAS), p ? "A" : "R" }, { L(KBRAKE), p ? "X" : "L" }, { L(KBOOST), p ? "R" : "A" }, { L(KHAND), "B" }, { L(KLOOK), p ? "L" : "X" },
        { L(KMAP), "Y" }, { L(KRADIO), L(KUPDOWN) }, { "Pause", "Start" }, { L(KDRAG), p ? "R, L" : "A, X" } };
    head(&h_trans); rect(0, 0, 640, 480, hz, 0xff0c0a24); hz += 0.01f;
    slab(38, 82 + g.menu * 32, 604, 110 + g.menu * 32, 0xffe84838);
    for (int k = 0; k < 10; k += 2) slab(38, 190 + k * 23, 604, 213 + k * 23, 0xff1c1650);
    if (g.menu < 2) for (int e = -1; e <= 1; e += 2) arrow(460 + e * 104, 96 + g.menu * 32, e * PI / 2, 10, 0xffffd020);
    head(&h_font); text(38, 26, L(KEYS), 1.3f, 0xffffffff, 0);
    text(56, 81, L(PEDALS), 0.9f, 0xffffffff, 0); text(460, 81, LN(PDL0, p), 0.9f, 0xffffffff, 1);
    text(56, 113, L(SENS), 0.9f, 0xffffffff, 0); text(460, 113, LN(SENS0, g.sens), 0.9f, 0xffffffff, 1); text(56, 145, L(BACK), 0.9f, 0xffffffff, 0);
    for (int k = 0; k < 10; k++) { fit(56, 191 + k * 23, row[k][0], 0.72f, 280, 0xffffffff, 0); fit(352, 191 + k * 23, row[k][1], 0.72f, 240, 0xffffd020, 0); }
    fit(320, 436, L(KEYSKEYS), 0.75f, 600, 0xffffffff, 1);
}
/* the lobby: everybody's car on a turntable */
static void lobby_camera(int k, Car *c) {
    window(k, 4); View *v = &g.view; float a = g.t * 0.5f + k * 1.3f;
    memset(c, 0, sizeof *c); c->kind = K_PLAYER; c->model = g.pad[k]; c->color = paints[g.coat[k]]; c->stripe = stripes[1]; c->neon = (uint32_t[]){ neons[5], neons[1], neons[3], neons[2] }[k]; c->y = 500; c->steer = 0.7f * sinf(g.t);
    v->cam[0] = sinf(a) * 6.6f; v->cam[1] = 502.1f; v->cam[2] = cosf(a) * 6.6f; v->look[0] = v->look[2] = 0; v->look[1] = 500.6f; v->fov = 0.95f; camera_matrix(); mat_load(&view);
}
static void lobby_scene(void) {
    View keep = g.view; Car c; amb = WHITE; nt = 1; inkc = 0xff2a2060; seefar = 1; hz = 10;
    pvr_wait_ready(); pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY);
    for (int k = 0; k < 4; k++) {
        static const uint32_t band[5] = { 0xff141050, 0xff301c78, 0xff702890, 0xffb83888, 0xffe85c78 };
        lobby_camera(k, &c); head(&h_sky); int on = !k || g.join[k];
        for (int i = 0; i < 5; i++) rect(X0, Y0 + i * 26, X1, Y0 + i * 26 + 26, 0.0001f, on ? band[i] : 0xff141034 + i * 0x040408);
        rect(X0, Y0 + 130, X1, Y1, 0.0001f, on ? 0xff18123c : 0xff100c28);
        if (!on) continue;
        head(&h_car); draw_car(&c, 0); head(&h_ink); draw_car(&c, 1); head(&h_flat);
    }
    window(0, 1); head(&h_sky); rect(0, 224, 640, 256, 0.9f, INKC); rect(318, 0, 322, 480, 0.9f, INKC);
    pvr_list_finish(); pvr_list_begin(PVR_LIST_TR_POLY);
    for (int k = 0; k < 4; k++) if (!k || g.join[k]) { lobby_camera(k, &c); float h[4] = { 500, 500, 500, 500 }; head(&h_glow); pool(0, 0, 0, 1, 5.0f, 3.9f, h, c.neon); pool(0, 0, 0, 1, 3.6f, 2.6f, h, c.neon); }
    char b[64];
    for (int k = 0; k < 4; k++) {
        window(k, 4); int on = !k || g.join[k]; float y = Y0 + (Y0 > 0 ? 10 : 22), low = Y1 - (Y0 > 0 ? 48 : 34);
        head(&h_trans); if (on) { slab(X0 + 22, y, X0 + 150, y + 26, paints[g.coat[k]]); for (int e = -1; e <= 1; e += 2) arrow(CX + e * 110, low + 12, e * PI / 2, 10, 0xffffd020); }
        head(&h_font); sprintf(b, L(PLAYER), k + 1); text(X0 + 34, y + 1, b, 0.8f, on ? 0xffffffff : 0xff6860a8, 0);
        if (on) { fit(CX, low, LN(CAR0, g.pad[k]), 0.95f, 196, 0xffffffff, 1); } else text(CX, CY - 12, L(JOIN), 1.1f, (int)(g.t * 2) & 1 ? 0xffffd020 : 0xffa89860, 1);
    }
    window(0, 1); head(&h_font); fit(320, 230, g.msgt > 0 ? g.msg : L(LOBBYKEYS), 0.7f, 600, g.msgt > 0 ? 0xffff7070 : 0xffffffff, 1);
    pvr_list_finish(); pvr_scene_finish(); g.view = keep;
}

void render_frame(void) {
    stat_quads = 0;
    use_view(0); light();
    if (g.state == S_INTRO) { window(0, 1); camera_matrix(); intro_scene(); return; }
    if (g.state == S_LOBBY) { lobby_scene(); return; }
    if (g.state == S_MAP) { window(0, 1); pvr_wait_ready(); pvr_scene_begin(); pvr_list_begin(PVR_LIST_TR_POLY); map_screen(); pvr_list_finish(); pvr_scene_finish(); return; }
    if (g.state == S_KEYS) { window(0, 1); pvr_wait_ready(); pvr_scene_begin(); pvr_list_begin(PVR_LIST_TR_POLY); keys_screen(); pvr_list_finish(); pvr_scene_finish(); return; }
    follow_cars();
    pvr_wait_ready();
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    for (int k = 0; k < g.nh; k++) {
        player_window(k);
        LAP(0) sky();
        mat_load(&view);
        water(); LAP(1) world(); LAP(2) bridges(); posts(); beacons(); flames();
        head(&h_flat); sills(); draw_stunts();
        LAP(3) head(&h_car); draw_people(0); LAP(4) find_things(); draw_things(0); LAP(5) draw_cars(0);
        draw_weird(0); LAP(6) head(&h_ink); draw_people(1); LAP(7) draw_things(1); LAP(8) draw_cars(1); draw_weird(1); LAP(9)
    }
    pvr_list_finish();
    pvr_list_begin(PVR_LIST_PT_POLY);
    for (int k = 0; k < g.nh; k++) { player_window(k); clouds(); trees(); } LAP(10)
    pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY);
    for (int k = 0; k < g.nh; k++) { player_window(k); tyre_marks(); LAP(11) shadows(); weird_shadows(); LAP(12) glows(); weird_glows(); LAP(13) trails(); columns(); particles(); LAP(14) }
    hz = 10;
    if (g.nh > 1) { for (int k = 0; k < g.nh; k++) { use_view(k); window(k, g.nh); hud_split(k); } whole(); hud_shared(); }
    whole(); hud(); toasty(); LAP(15)
    pvr_list_finish();
    pvr_scene_finish(); LAP(16)
#ifdef DD_LAPS
    static int fr; if (++fr == 120) { fr = 0; for (int i = 0; i < 17; i++) { printf("%s%d", i ? " " : "DD laps ", (int)(laps[i] / 120)); laps[i] = 0; } printf("\n"); }
#endif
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
    pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1536 * 1024, 0, 0, 1, 3, 0 };
    if (pvr_init(&p) < 0) return -1;
    for (int i = 0; i < NTEX; i++) {
        if (!(vram[i] = pvr_mem_malloc(texinfo[i].size))) return -1;
        pvr_txr_load((const char *)textures + texinfo[i].off, vram[i], texinfo[i].size);
        header(&h_tex[i], PVR_LIST_OP_POLY, i, PVR_CULLING_CCW, 1, PVR_FILTER_BILINEAR);
    }
    header(&h_flat_[0], PVR_LIST_OP_POLY, -1, PVR_CULLING_CCW, 0, 0); header(&h_flat_[1], PVR_LIST_OP_POLY, -1, PVR_CULLING_CW, 0, 0);
    header(&h_ink, PVR_LIST_OP_POLY, -1, PVR_CULLING_CW, 1, 0);
    header(&h_flat, PVR_LIST_OP_POLY, -1, PVR_CULLING_NONE, 1, 0);
    header(&h_sky, PVR_LIST_OP_POLY, -1, PVR_CULLING_NONE, 0, 0);
    header(&h_car, PVR_LIST_OP_POLY, T_RAMP, PVR_CULLING_CCW, 1, PVR_FILTER_NONE);
    for (int k = 0; k < 3; k++) header(&h_tree[k], PVR_LIST_PT_POLY, T_TREE + k, PVR_CULLING_NONE, 1, PVR_FILTER_BILINEAR);
    header(&h_cloud, PVR_LIST_PT_POLY, T_FX, PVR_CULLING_NONE, 0, PVR_FILTER_BILINEAR);
    header(&h_fx, PVR_LIST_TR_POLY, T_FX, PVR_CULLING_NONE, 0, PVR_FILTER_BILINEAR);
    header(&h_font, PVR_LIST_TR_POLY, T_FONT, PVR_CULLING_NONE, 0, PVR_FILTER_BILINEAR);
    header(&h_toast, PVR_LIST_TR_POLY, T_TOASTY, PVR_CULLING_NONE, 0, PVR_FILTER_BILINEAR);
    header(&h_trans, PVR_LIST_TR_POLY, -1, PVR_CULLING_NONE, 0, 0);
    {   /* light: added to what is there */
        pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, (texinfo[T_GLOW].fmt ? PVR_TXRFMT_ARGB4444 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED, texinfo[T_GLOW].w, texinfo[T_GLOW].h, vram[T_GLOW], PVR_FILTER_BILINEAR);
        c.txr.mipmap = texinfo[T_GLOW].mip; c.txr.env = PVR_TXRENV_MODULATE; c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.write = PVR_DEPTHWRITE_DISABLE;
        c.blend.src = PVR_BLEND_ONE; c.blend.dst = PVR_BLEND_ONE; pvr_poly_compile(&h_glow, &c);
    }
    for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) for (int k = 0; k < 8; k++) for (int e = 0; e < 4; e++) {
        const Lamp *m = &city[i][j].lamp[k]; float a = e == 1 || e == 2 ? POOL : -POOL, b = e >= 2 ? POOL : -POOL, h = groundy(m->x + b, m->z + a, m->y + 0.6f); lampy[i][j][k][e] = fabsf(h - m->y) < 1.5f ? fmaxf(h, m->y - 0.5f) : m->y;
    }
    maxbuild = 1100; build = malloc(maxbuild * sizeof(Quad)); btex = malloc(maxbuild);
    if (!build || !btex) return -1;
    int n = 0;
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) { make_chunk(i, j); n += chunks[i][j].start[T_NEON + 1]; }
    mountain_chunks();
    if (nextra == MAXEXTRA) printf("DD too many pieces of the mountain\n");
    for (int i = 0; i < nextra; i++) n += extra[i].start[T_NEON + 1];
    make_models(); make_weird(); make_intro();
    free(build); free(btex);
    printf("DD city: %d quads, %d KB; texture memory free: %d KB\n", n, (int)(n * sizeof(Quad) / 1024), (int)(pvr_mem_available() / 1024));
    return 0;
}
