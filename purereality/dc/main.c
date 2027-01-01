/* Morgenau on the Dreamcast: shows the world of pr.c in 3D. What happens there is decided by the bytecode alone.
   World: x east, y south, z up, 100 units a metre or so. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <math.h>
#include <malloc.h>
#include <stdlib.h>
#include "pr.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
#define PI 3.14159265f
#define NEAR 12.f
#define DATA(n) extern const uint8_t n[], n##_end[]; __asm__(".section .rodata\n.align 5\n.global _" #n "\n_" #n ":\n.incbin \"" #n ".bin\"\n.global _" #n "_end\n_" #n "_end:\n.previous\n")
DATA(world); DATA(textures); DATA(font);
enum { GRASS, COBBLE, PLASTER, SLATES, PLANKS, ASHLAR, BARK, PLAIN, GLOW, SKY, NMAT };
typedef struct { float x, y, z; } V;
typedef struct { float reach; V p[4], n, round[4]; float u[4], v[4]; uint32_t col; uint8_t c, mat, smooth; } Poly;
#define MAXPOLY 7000
static Poly poly[MAXPOLY]; static int npoly, nstatic;
static pvr_poly_hdr_t hdr[NMAT], h_text, h_flat, h_shade; static int nvert, most;
static inline V v3(float x, float y, float z) { V v = { x, y, z }; return v; }
static inline V add(V a, V b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline V sub(V a, V b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V mul(V a, float k) { return v3(a.x * k, a.y * k, a.z * k); }
static inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V cross(V a, V b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline V norm(V a) { float l = dot(a, a); return l > 1e-8f ? mul(a, 1 / sqrtf(l)) : v3(0, 0, 1); }
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

/* ------------------------------------------------------------- the hour */
typedef struct { float r, g, b; } C;
typedef struct { float h; C top, low, sun, amb; } Sky;
static const Sky skies[] = {
    { 0,    { .02f, .03f, .09f }, { .06f, .08f, .17f }, { .16f, .19f, .32f }, { .15f, .17f, .28f } },
    { 5,    { .05f, .07f, .18f }, { .22f, .18f, .28f }, { .18f, .19f, .30f }, { .19f, .20f, .32f } },
    { 6.2f, { .22f, .32f, .56f }, { .93f, .62f, .46f }, { .85f, .52f, .34f }, { .36f, .35f, .44f } },
    { 8,    { .28f, .48f, .80f }, { .80f, .84f, .86f }, { .80f, .72f, .58f }, { .44f, .46f, .52f } },
    { 12,   { .24f, .47f, .85f }, { .74f, .84f, .92f }, { .78f, .75f, .68f }, { .48f, .50f, .54f } },
    { 17,   { .28f, .44f, .74f }, { .90f, .78f, .62f }, { .85f, .66f, .44f }, { .43f, .42f, .47f } },
    { 19,   { .18f, .18f, .40f }, { .90f, .44f, .30f }, { .70f, .36f, .24f }, { .32f, .29f, .40f } },
    { 21,   { .03f, .04f, .12f }, { .10f, .11f, .22f }, { .16f, .19f, .32f }, { .16f, .18f, .29f } },
    { 24,   { .02f, .03f, .09f }, { .06f, .08f, .17f }, { .16f, .19f, .32f }, { .15f, .17f, .28f } } };
static Sky now; static V sun; static float dark;
static C mix(C a, C b, float k) { C c = { a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k }; return c; }
static uint32_t pack(C c) { return 0xff000000 | (int)(clampf(c.r, 0, 1) * 255) << 16 | (int)(clampf(c.g, 0, 1) * 255) << 8 | (int)(clampf(c.b, 0, 1) * 255); }
static void light(float h) {
    int i = 0; while (i < 7 && h >= skies[i + 1].h) i++;
    const Sky *a = &skies[i], *b = a + 1; float k = (h - a->h) / (b->h - a->h);
    now.top = mix(a->top, b->top, k); now.low = mix(a->low, b->low, k); now.sun = mix(a->sun, b->sun, k); now.amb = mix(a->amb, b->amb, k);
    float s = (h - 5.4f) / 13.8f * PI; sun = h > 5.4f && h < 19.2f ? norm(v3(cosf(s), .45f, sinf(s) + .12f)) : norm(v3(-.4f, .5f, .8f));
    dark = h < 12 ? clampf((7.4f - h) / 1.6f, 0, 1) : clampf((h - 17.6f) / 1.6f, 0, 1);
    pvr_fog_table_color(1, now.low.r, now.low.g, now.low.b); pvr_fog_table_linear(1400, 7000);
}
static uint32_t lit(V n, uint32_t col) {
    float d = dot(n, sun), k = d > 0 ? d : 0, up = .8f + .2f * n.z; C c = { (now.amb.r * up + now.sun.r * k) * (col >> 16 & 255) / 255, (now.amb.g * up + now.sun.g * k) * (col >> 8 & 255) / 255, (now.amb.b * up + now.sun.b * k) * (col & 255) / 255 };
    return pack(c);
}

/* ----------------------------------------------------------- the camera */
static V eye, ax, ay, az; static const float zoom = 560;
static void look(V from, V at) { eye = from; az = norm(sub(at, from)); ax = norm(cross(v3(0, 0, 1), az)); ay = cross(az, ax); ax = mul(ax, zoom); ay = mul(ay, zoom); }
typedef struct { float x, y, z, u, v; uint32_t c; } P;
static inline P view(V w, float u, float v, uint32_t c) { V d = sub(w, eye); P p = { dot(d, ax), dot(d, ay), dot(d, az), u, v, c }; return p; }
static inline void put(const P *p, int last) {
    pvr_vertex_t *o = pvr_dr_target(); float w = 1 / p->z; o->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    o->x = 320 + p->x * w; o->y = 240 - p->y * w; o->z = w; o->u = p->u; o->v = p->v; o->argb = p->c; o->oargb = 0; pvr_dr_commit(o); nvert++;
}
static void show(P *p, int n) {                         /* convex, in order around the edge */
    P q[8]; int m = 0, in = 0;
    for (int i = 0; i < n; i++) in += p[i].z >= NEAR;
    if (!in) return;
    if (in < n) {
        for (int i = 0; i < n; i++) {
            P *a = &p[i], *b = &p[(i + 1) % n]; if (a->z >= NEAR) q[m++] = *a;
            if ((a->z >= NEAR) != (b->z >= NEAR)) { float k = (NEAR - a->z) / (b->z - a->z); P c = { a->x + (b->x - a->x) * k, a->y + (b->y - a->y) * k, NEAR, a->u + (b->u - a->u) * k, a->v + (b->v - a->v) * k, a->c }; q[m++] = c; }
        }
        p = q; n = m;
    }
    int l = 1, r = 1, t = 1, u = 1;                     /* wholly to one side of the picture? */
    for (int i = 0; i < n; i++) { float x = p[i].x, y = p[i].y, z = p[i].z; l &= x < -322 * z; r &= x > 322 * z; t &= y > 242 * z; u &= y < -242 * z; }
    if (l | r | t | u) return;
    put(&p[0], 0); for (int i = 1, j = n - 1; i <= j; i++, j--) { put(&p[i], i == j); if (i < j) put(&p[j], i + 1 == j); }
}

/* ------------------------------------------------------- building things */
static Poly *quad(int mat, uint32_t col, V a, V b, V c, V d, float w, float h) {
    if (npoly == MAXPOLY) { static int told; if (!told++) printf("[pr] error: too many polygons\n"); return &poly[npoly - 1]; }
    Poly *p = &poly[npoly++]; p->smooth = 0; p->p[0] = a; p->p[1] = b; p->p[2] = c; p->p[3] = d; p->c = 4; p->mat = mat; p->col = col; p->n = norm(cross(sub(d, a), sub(b, a)));
    p->u[0] = p->u[3] = 0; p->u[1] = p->u[2] = w; p->v[0] = p->v[1] = h; p->v[2] = p->v[3] = 0; return p;
}
static void reach(Poly *p) { p->reach = 0; for (int i = 1; i < p->c; i++) { V d = sub(p->p[i], p->p[0]); float l = sqrtf(dot(d, d)); if (l > p->reach) p->reach = l; } }
static void tri(int mat, uint32_t col, V a, V b, V c, float w, float h) { Poly *p = quad(mat, col, a, b, c, c, w, h); p->c = 3; p->n = norm(cross(sub(c, a), sub(b, a))); p->u[2] = w / 2; }
#define T 160.f                                         /* a texture is this wide */
static void box(int mat, uint32_t col, float x0, float y0, float z0, float x1, float y1, float z1) {
    float w = (x1 - x0) / T, d = (y1 - y0) / T, h = (z1 - z0) / T;
    quad(mat, col, v3(x0, y1, z0), v3(x1, y1, z0), v3(x1, y1, z1), v3(x0, y1, z1), w, h); quad(mat, col, v3(x1, y0, z0), v3(x0, y0, z0), v3(x0, y0, z1), v3(x1, y0, z1), w, h);
    quad(mat, col, v3(x1, y1, z0), v3(x1, y0, z0), v3(x1, y0, z1), v3(x1, y1, z1), d, h); quad(mat, col, v3(x0, y0, z0), v3(x0, y1, z0), v3(x0, y1, z1), v3(x0, y0, z1), d, h);
    quad(mat, col, v3(x0, y1, z1), v3(x1, y1, z1), v3(x1, y0, z1), v3(x0, y0, z1), w, d);
}
/* a square tube from a to b, for legs, posts and trunks; side: which way is right */
static void limb(int mat, uint32_t col, V a, V b, V side, float w0, float d0, float w1, float d1) {
    V l = norm(sub(b, a)), s = norm(sub(side, mul(l, dot(side, l)))), f = cross(l, s), p[8], q[8]; static const float cs[8] = { 1, .71f, 0, -.71f, -1, -.71f, 0, .71f };
    int n = mat == PLAIN ? 8 : 4; for (int i = 0; i < n; i++) { int k = i * 8 / n; float c = cs[k], e = cs[(k + 6) & 7]; p[i] = add(a, add(mul(s, c * w0), mul(f, e * d0))); q[i] = add(b, add(mul(s, c * w1), mul(f, e * d1))); }
    float h = sqrtf(dot(sub(b, a), sub(b, a))) / T; for (int i = 0; i < n; i++) { int j = (i + 1) % n; Poly *o = quad(mat, col, p[j], p[i], q[i], q[j], .5f, h); if (n == 8) { o->smooth = 1; o->round[0] = o->round[3] = norm(sub(p[j], a)); o->round[1] = o->round[2] = norm(sub(p[i], a)); } }
    for (int i = 1; i < n - 2; i += 2) { quad(mat, col, q[0], q[i + 2], q[i + 1], q[i], .3f, .3f); quad(mat, col, p[0], p[i], p[i + 1], p[i + 2], .3f, .3f); }
}
static void ball(int mat, uint32_t col, V m, float rx, float ry, float rz, int n, int k) {
    for (int j = 0; j < k; j++) for (int i = 0; i < n; i++) {
        V c[4]; for (int e = 0; e < 4; e++) { float a = (i + (e == 1 || e == 2)) * 2 * PI / n, b = ((j + (e > 1)) / (float)k - .5f) * PI; c[e] = v3(m.x + rx * cosf(a) * cosf(b), m.y + ry * sinf(a) * cosf(b), m.z + rz * sinf(b)); }
        Poly *p = quad(mat, col, c[0], c[1], c[2], c[3], 1, 1); p->n = norm(sub(mul(add(c[0], c[2]), .5f), m)); p->smooth = 1; for (int e = 0; e < 4; e++) { V o = sub(c[e], m); p->round[e] = norm(v3(o.x / (rx * rx), o.y / (ry * ry), o.z / (rz * rz))); }
    }
}
static unsigned seed = 7; static float rnd(void) { seed = seed * 1103515245 + 12345; return (seed >> 16 & 0x7fff) / 32768.f; }
static void ground(int mat, uint32_t col, float x0, float y0, float x1, float y1, float z) {
    int nx = ceilf((x1 - x0) / 900), ny = ceilf((y1 - y0) / 900); float w = (x1 - x0) / nx, d = (y1 - y0) / ny;
    for (int i = 0; i < nx; i++) for (int j = 0; j < ny; j++) { float x = x0 + i * w, y = y0 + j * d; Poly *p = quad(mat, col, v3(x, y + d, z), v3(x + w, y + d, z), v3(x + w, y, z), v3(x, y, z), 0, 0); for (int k = 0; k < 4; k++) { p->u[k] = (p->p[k].x - x0) / T; p->v[k] = (p->p[k].y - y0) / T; } }
}
static void tree(float x, float y, float s) {
    limb(BARK, 0xb0a090, v3(x, y, -5), v3(x + 8 * s, y, 170 * s), v3(1, 0, 0), 15 * s, 15 * s, 8 * s, 8 * s); uint32_t g = rnd() < .3f ? 0x9a9444 : 0x5c8444;
    ball(GRASS, g, v3(x + 5, y, 230 * s), 95 * s, 95 * s, 80 * s, 7, 4); ball(GRASS, g + 0x080a04, v3(x + 45 * s, y + 30 * s, 290 * s), 65 * s, 65 * s, 58 * s, 6, 4);
}
static float lamps[4][2] = { { 880, 650 }, { 1130, 470 }, { 660, 920 }, { 1430, 1180 } };
static void house(const House *h) {
    float x0 = h->x0, y0 = h->y0, x1 = h->x1, y1 = h->y1, z = 175, o = 22, ym = (y0 + y1) / 2, top = z + (y1 - y0) * .42f;
    box(PLASTER, h->wall, x0, y0, 0, x1, y1, z); box(ASHLAR, 0xd0c8c0, x0 - 5, y0 - 5, 0, x1 + 5, y1 + 5, 26);
    float d = (ym - y0) / T * 1.3f, w = (x1 - x0 + 2 * o) / T, e = z - o * .84f;
    quad(SLATES, h->roof, v3(x0 - o, y1 + o, e), v3(x1 + o, y1 + o, e), v3(x1 + o, ym, top), v3(x0 - o, ym, top), w, d); quad(SLATES, h->roof, v3(x1 + o, y0 - o, e), v3(x0 - o, y0 - o, e), v3(x0 - o, ym, top), v3(x1 + o, ym, top), w, d);
    quad(PLANKS, 0x807060, v3(x1 + o, y1 + o, e), v3(x0 - o, y1 + o, e), v3(x0 - o, ym, top - 4), v3(x1 + o, ym, top - 4), w, d); quad(PLANKS, 0x807060, v3(x0 - o, y0 - o, e), v3(x1 + o, y0 - o, e), v3(x1 + o, ym, top - 4), v3(x0 - o, ym, top - 4), w, d);
    tri(PLASTER, h->wall, v3(x1, y1, z), v3(x1, y0, z), v3(x1, ym, top - 6), 1.6f, .8f); tri(PLASTER, h->wall, v3(x0, y0, z), v3(x0, y1, z), v3(x0, ym, top - 6), 1.6f, .8f);
    box(ASHLAR, 0xc0b0a8, x0 + 70, ym - 45, z + 20, x0 + 110, ym - 10, top + 45);
    /* beams, a door and windows on the two long sides */
    int north = y0 > 700, n = (x1 - x0) / 130; float s = (x1 - x0) / n;
    for (int side = 0; side < 2; side++) {
        float y = side ? y0 : y1, f = side ? -1 : 1;
        for (int i = 0; i <= n; i++) { float x = clampf(x0 + i * s, x0 + 5, x1 - 5); box(PLANKS, 0x9a7a5c, x - 6, side ? y - 4 : y, 0, x + 6, side ? y : y + 4, z); }
        box(PLANKS, 0x9a7a5c, x0, side ? y - 5 : y, z - 14, x1, side ? y : y + 5, z);
        for (int i = 0; i < n; i++) {
            float x = x0 + (i + .5f) * s, q = y + f * 3; int door = side == north && i == n / 2;
            float a = door ? 28 : 25, b = door ? 0 : 68, c = 126;
            V p0 = v3(x - f * a, q, b), p1 = v3(x + f * a, q, b), p2 = v3(x + f * a, q, c), p3 = v3(x - f * a, q, c);
            quad(door ? PLANKS : GLOW, door ? 0xa86c48 : i & 1 ? 0xffc878 : 0xffb058, p0, p1, p2, p3, .4f, .8f);
            if (!door) { float g = q + f * 3; box(PLANKS, 0x7c5c44, x - a - 3, fminf(q, g), b - 6, x + a + 3, fmaxf(q, g), b); box(PLANKS, 0x7c5c44, x - 2, fminf(q, g), b, x + 2, fmaxf(q, g), c); box(PLANKS, 0x7c5c44, x - a, fminf(q, g), 96, x + a, fmaxf(q, g), 100);
                box(PLANKS, 0x5c7c64, x - a - 16, fminf(q, g), b, x - a - 1, fmaxf(q, g), c); box(PLANKS, 0x5c7c64, x + a + 1, fminf(q, g), b, x + a + 16, fmaxf(q, g), c); }
        }
    }
}
static void village(void) {
    ground(GRASS, 0x84a45c, -5000, -5000, 7000, 6400, 0); ground(COBBLE, 0xd8ccb8, -50, 500, 2150, 620, 1.5f); ground(COBBLE, 0xd8ccb8, 900, 620, 1100, 1400, 1.5f); ground(COBBLE, 0xd8ccb8, 640, 980, 900, 1080, 1.5f); ground(COBBLE, 0xd8ccb8, 1100, 980, 1450, 1080, 1.5f);
    ground(COBBLE, 0xc8bcb0, 820, 440, 1180, 500, 1.5f); ground(COBBLE, 0xc8bcb0, 820, 620, 900, 760, 1.5f); ground(COBBLE, 0xc8bcb0, 1100, 620, 1180, 760, 1.5f); ground(ASHLAR, 0xd8d0c8, 1200, 380, 2000, 500, 2.5f);
    /* the railway, with the platform along the station */
    ground(COBBLE, 0x988c80, -5000, 12, 7000, 100, 1); for (int i = -8; i < 48; i++) box(PLANKS, 0x807060, i * 55 - 9, 20, 0, i * 55 + 9, 92, 5);
    for (int k = 0; k < 2; k++) for (int i = -4; i < 7; i++) box(PLAIN, 0x8c8078, i * 1000, 37 + k * 36, 4, i * 1000 + 1000, 41 + k * 36, 11);
    box(ASHLAR, 0xd8d0c8, 1200, 112, 0, 2000, 160, 20);
    for (int i = 0; i < pr.nhouse; i++) house(&pr.house[i]);
    /* the wall around, open where the rails and the road pass */
    box(ASHLAR, 0xc8c0b4, -50, -40, 0, 2150, -8, 62); box(ASHLAR, 0xc8c0b4, -50, 1410, 0, 2150, 1445, 62);
    for (int k = 0; k < 2; k++) { float x = k ? 2108 : -42; box(ASHLAR, 0xc8c0b4, x, 110, 0, x + 34, 490, 62); box(ASHLAR, 0xc8c0b4, x, 630, 0, x + 34, 1410, 62); box(PLANKS, 0x9a7a5c, x, 490, 30, x + 10, 630, 42); box(PLANKS, 0x9a7a5c, x, 490, 58, x + 10, 630, 68); }
    /* the well */
    for (int i = 0; i < 10; i++) { float a = i * PI / 5, b = a - PI / 5; V p[4]; for (int k = 0; k < 4; k++) { float c = k == 0 || k == 3 ? a : b, r = k > 1 ? 44 : 46; p[k] = v3(1000 + r * cosf(c), 600 + r * sinf(c), k > 1 ? 44 : 0); }
        quad(ASHLAR, 0xd8d0c8, p[0], p[1], p[2], p[3], .3f, .4f); V q = add(mul(sub(p[3], v3(1000, 600, 44)), .75f), v3(1000, 600, 44)), r = add(mul(sub(p[2], v3(1000, 600, 44)), .75f), v3(1000, 600, 44));
        quad(ASHLAR, 0xe0d8d0, p[3], p[2], r, q, .3f, .1f); quad(PLAIN, 0x182838, sub(q, v3(0, 0, 12)), sub(r, v3(0, 0, 12)), v3(1000, 600, 32), v3(1000, 600, 32), 0, 0); }
    for (int k = -1; k < 2; k += 2) box(PLANKS, 0x9a7a5c, 1000 + k * 40 - 4, 596, 40, 1000 + k * 40 + 4, 604, 138);
    quad(SLATES, 0xa07058, v3(940, 650, 128), v3(1060, 650, 128), v3(1060, 600, 162), v3(940, 600, 162), .8f, .4f); quad(SLATES, 0xa07058, v3(1060, 550, 128), v3(940, 550, 128), v3(940, 600, 162), v3(1060, 600, 162), .8f, .4f);
    limb(PLANKS, 0x9a7a5c, v3(960, 600, 112), v3(1040, 600, 112), v3(0, 1, 0), 5, 5, 5, 5); limb(PLAIN, 0x604838, v3(1000, 600, 58), v3(1000, 600, 74), v3(1, 0, 0), 7, 7, 9, 9);
    for (int i = 0; i < 4; i++) { float x = lamps[i][0], y = lamps[i][1]; limb(PLAIN, 0x383438, v3(x, y, 0), v3(x, y, 150), v3(1, 0, 0), 5, 5, 3, 3); box(GLOW, 0xffd890, x - 8, y - 8, 150, x + 8, y + 8, 170); limb(PLAIN, 0x383438, v3(x, y, 170), v3(x, y, 180), v3(1, 0, 0), 12, 12, 2, 2); }
    /* things along the walls */
    box(PLANKS, 0xb08c60, 220, 484, 0, 262, 514, 34); box(PLANKS, 0xb89468, 268, 484, 0, 300, 512, 28); box(PLANKS, 0xb08c60, 1700, 384, 0, 1780, 408, 24); box(PLAIN, 0x4c4848, 1470, 1164, 0, 1510, 1190, 36); box(PLANKS, 0x9c7850, 1780, 1164, 0, 1840, 1188, 46);
    limb(PLANKS, 0xa88058, v3(610, 1192, 0), v3(610, 1192, 44), v3(1, 0, 0), 16, 16, 16, 16);
    for (int i = 0; i < 34; i++) { float a = rnd() * 2200, d = 90 + rnd() * 900, s = .9f + rnd() * .7f; int k = i % 4; tree(k == 0 ? -60 - d : k == 1 ? 2160 + d : a, k == 2 ? -60 - d : k == 3 ? 1470 + d : a * .7f + 150, s); }
    for (int i = 0; i < npoly; i++) reach(&poly[i]);
    nstatic = npoly;
}

/* -------------------------------------------------------------- people */
typedef struct { uint32_t skin, hair, coat, legs, extra; int hat; float yaw, stride, pace, x, y; } Look;   /* the numbers after hat change while playing */
static Look looks[MAXACTOR]; static const struct { const char *name; Look l; } known[] = {
    { "Hedda", { 0xf0c8a8, 0xc89858, 0xd8a840, 0x7c5c4c, 0xf4ecdc, 1 } }, { "Oskar", { 0xe8b898, 0x706860, 0x3c5c98, 0x303850, 0xd8b050, 2 } }, { "Mirl", { 0xd8a080, 0xa04828, 0x9c5c44, 0x4c4038, 0x6c4830, 3 } }, { "Runa", { 0xf0c4a4, 0x3c2c28, 0x9c3438, 0x38445c, 0xe8e0d0, 0 } } };
#define AT(f, s, h) add(o, add(add(mul(F, (f) * .7f), mul(S, (s) * .7f)), v3(0, 0, (h) * .7f)))
static void person(const Obj *a, Look *l, float dt) {
    float dx = a->pos[0] - l->x, dy = a->pos[1] - l->y, way = sqrtf(dx * dx + dy * dy), turn = a->rot[1] - l->yaw; l->x = a->pos[0]; l->y = a->pos[1]; if (way > 200) way = 0;
    turn -= 360 * floorf((turn + 180) / 360); l->yaw += turn * clampf(dt * 10, 0, 1); l->stride += way / 26; l->pace += (clampf(dt > 0 ? way / dt / 330 : 0, 0, 1) - l->pace) * clampf(dt * 8, 0, 1);
    float y = l->yaw * PI / 180, s = sinf(l->stride) * l->pace, t = (float)pr.time * 1.6f + a->pos[0], breath = sinf(t) * .6f; V F = v3(cosf(y), sinf(y), 0), S = v3(-F.y, F.x, 0), o = v3(a->pos[0], a->pos[1], a->pos[2] + 1.4f * fabsf(cosf(l->stride)) * l->pace);
    for (int k = -1; k < 2; k += 2) {
        float g = s * k, f = g * 34, up = g > 0 ? 0 : -g * 8, bend = (g < 0 ? 9 : 4) * l->pace + 1;
        V hip = AT(0, k * 9, 86), knee = AT(f * .5f + bend, k * 9.5f, 46), foot = AT(f - (g < 0 ? 8 * l->pace : 0), k * 10, 8 + up); limb(PLAIN, l->legs, knee, hip, S, 6.5f, 6.5f, 8, 8.5f); limb(PLAIN, l->legs, foot, knee, S, 4.2f, 4.6f, 6, 6);
        limb(PLAIN, 0x2c2420, add(foot, v3(-F.x * 4, -F.y * 4, -2)), add(foot, v3(F.x * 12, F.y * 12, -3)), S, 4, 4, 3.5f, 2.6f);
        V sh = AT(0, k * 20, 136 + breath), el = AT(-f * .32f - 2, k * 25, 110), ha = AT(-f * .62f + 6 + 6 * l->pace, k * 23, 88); limb(PLAIN, l->coat, el, sh, S, 4.2f, 4.2f, 5.6f, 5.6f); limb(PLAIN, l->coat, ha, el, S, 3.2f, 3.2f, 4.2f, 4.2f); ball(PLAIN, l->skin, add(ha, v3(0, 0, -3)), 3.6f, 3.6f, 4.4f, 5, 3);
    }
    limb(PLAIN, l->coat, AT(0, 0, 78), AT(1, 0, 112), S, 12.5f, 9, 11.5f, 8); limb(PLAIN, l->coat, AT(1, 0, 112), AT(0, 0, 142 + breath), S, 11.5f, 8, 14, 7.5f); limb(PLAIN, l->skin, AT(0, 0, 140), AT(1, 0, 153), S, 4, 4, 3.6f, 3.6f);
    V h = AT(2, 0, 163); ball(PLAIN, l->skin, h, 8.2f, 8.2f, 10.4f, 8, 6); ball(PLAIN, l->hair, add(h, v3(-F.x * 3.4f, -F.y * 3.4f, 4.4f)), 8.6f, 8.6f, 8.2f, 8, 5); ball(PLAIN, l->skin, add(h, v3(F.x * 8.4f, F.y * 8.4f, -1)), 1.6f, 1.6f, 2, 4, 3);
    for (int k = -1; k < 2; k += 2) ball(PLAIN, 0x201818, add(h, add(add(mul(F, 7.3f), mul(S, k * 3.1f)), v3(0, 0, 1.2f))), 1.1f, 1.1f, 1.4f, 6, 4);
    limb(PLAIN, 0x904840, add(h, add(add(mul(F, 7.2f), mul(S, -2.2f)), v3(0, 0, -5))), add(h, add(add(mul(F, 7.2f), mul(S, 2.2f)), v3(0, 0, -5))), F, .8f, .6f, .8f, .6f);
    if (l->hat == 1) { quad(PLAIN, l->extra, AT(13, 13, 52), AT(13, -13, 52), AT(13, -11, 118), AT(13, 11, 118), 0, 0); ball(PLAIN, 0xb84038, add(h, v3(-F.x * 2, -F.y * 2, 4)), 9.4f, 9.4f, 9, 8, 4); }
    if (l->hat == 2) { limb(PLAIN, 0x28406c, add(h, v3(0, 0, 5)), add(h, v3(0, 0, 11.5f)), S, 9, 9, 10.5f, 10.5f); limb(PLAIN, 0x181818, add(h, add(mul(F, 5), v3(0, 0, 5.5f))), add(h, add(mul(F, 14), v3(0, 0, 4))), S, 7, .8f, 5, .8f); limb(PLAIN, l->extra, add(h, v3(0, 0, 5)), add(h, v3(0, 0, 6.6f)), S, 9.5f, 9.5f, 9.5f, 9.5f); }
    if (l->hat == 3) { quad(PLAIN, l->extra, AT(13, 13, 40), AT(13, -13, 40), AT(13, -9, 126), AT(13, 9, 126), 0, 0); ball(PLAIN, l->hair, add(h, v3(-F.x * 9, -F.y * 9, 0)), 4.5f, 4.5f, 7, 6, 4); }
    if (l->hat == 0) { limb(PLAIN, l->extra, AT(0, 0, 138), AT(1, 0, 148), S, 9, 7, 6, 6); limb(PLAIN, l->hair, add(h, v3(-F.x * 8, -F.y * 8, 2)), AT(-15 - 8 * l->pace, 3 * s, 132), S, 3.6f, 3.6f, 1.2f, 1.2f); }
}

/* ---------------------------------------------------------------- text */
typedef struct { uint16_t x, y, w, pad; } Letter;
static int wide(const char *s, int n) { int w = 0; while (n-- && *s) w += ((const Letter *)font)[(uint8_t)*s++].w; return w; }
static void flat(float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1, uint32_t c) {
    for (int i = 0; i < 4; i++) { pvr_vertex_t *o = pvr_dr_target(); o->flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; o->x = i & 2 ? x1 : x0; o->y = i & 1 ? y0 : y1; o->z = z; o->u = i & 2 ? u1 : u0; o->v = i & 1 ? v0 : v1; o->argb = c; o->oargb = 0; pvr_dr_commit(o); nvert++; }
}
static void letters(float x, float y, uint32_t c, const char *s, int n) {
    for (int pass = 0; pass < 2; pass++) { float px = x + (pass ? 0 : 1.5f), py = y + (pass ? 0 : 1.5f); for (int i = 0; i < n && s[i]; i++) { const Letter *l = &((const Letter *)font)[(uint8_t)s[i]]; if (s[i] != ' ' && l->w) flat(px - 1, py, px + l->w + 2, py + 26, pass ? 12 : 11, l->x / 512.f, l->y / 256.f, (l->x + l->w + 3) / 512.f, (l->y + 26) / 256.f, pass ? c : 0xc0000000); px += l->w; } }
}
static void header(const pvr_poly_hdr_t *h) { pvr_prim((void *)h, sizeof *h); }
static char said[256], who[24]; static float said_for; static Obj *speaker;
static void output(Obj *o, const char *s) { snprintf(said, sizeof said, "%s", s); snprintf(who, sizeof who, "%s", o ? o->name : ""); speaker = o; said_for = 2.5f + strlen(s) * .055f; printf("[say] %.2f %s: %s\n", pr.time, who, s); }

static void shade(float x, float y, float r, float z, uint32_t mid, uint32_t rim) {      /* a round spot on the ground */
    for (int i = 0; i < 10; i++) { float a = i * PI / 5, b = a + PI / 5; P p[3] = { view(v3(x, y, z), 0, 0, mid), view(v3(x + r * cosf(a), y + r * sinf(a), z), 0, 0, rim), view(v3(x + r * cosf(b), y + r * sinf(b), z), 0, 0, rim) }; show(p, 3); }
}
static void sky(void) {
    static const float el[5] = { -.12f, .02f, .2f, .6f, 1.5f }; C c[5] = { now.low, now.low, mix(now.low, now.top, .5f), mix(now.low, now.top, .9f), now.top };
    header(&hdr[SKY]);
    for (int j = 0; j < 4; j++) for (int i = 0; i < 16; i++) { P p[4]; for (int k = 0; k < 4; k++) { float a = (i + (k == 1 || k == 2)) * PI / 8, e = el[j + (k > 1)]; p[k] = view(add(eye, mul(v3(cosf(a) * cosf(e), sinf(a) * cosf(e), sinf(e)), 9600)), 0, 0, pack(c[j + (k > 1)])); } show(p, 4); }
    /* two ranges of mountains */
    for (int m = 0; m < 2; m++) { C far = { .16f + .3f * now.amb.r, .2f + .34f * now.amb.g, .24f + .4f * now.amb.b }; far.r *= .3f + now.amb.r; far.g *= .3f + now.amb.g; far.b *= .3f + now.amb.b; uint32_t top = pack(mix(now.low, far, m ? .85f : .5f)), low = pack(mix(now.low, far, m ? .45f : .2f)); float r = m ? 8400 : 9000;
        for (int i = 0; i < 40; i++) { float h[2]; for (int k = 0; k < 2; k++) { float t = (i + k) % 40 * PI / 20; h[k] = (m ? 800 : 1500) + (m ? 380 : 700) * (sinf(t * 3 + m) * .5f + sinf(t * 7 + 2 * m) * .35f + sinf(t * 13) * .3f); }
            float a = i * PI / 20, b = a + PI / 20; V p = v3(eye.x + r * cosf(a), eye.y + r * sinf(a), -300), q = v3(eye.x + r * cosf(b), eye.y + r * sinf(b), -300); P o[4] = { view(p, 0, 0, low), view(q, 0, 0, low), view(v3(q.x, q.y, h[1]), 0, 0, top), view(v3(p.x, p.y, h[0]), 0, 0, top) }; show(o, 4); } }
}
static uint64_t t_work;
static void draw(Obj *me, float hour) {
    nvert = 0; pvr_wait_ready(); t_work = timer_us_gettime64(); pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY); sky();
    static int16_t next[MAXPOLY], first[NMAT]; memset(first, 255, sizeof first); for (int i = npoly; i--;) { next[i] = first[poly[i].mat]; first[poly[i].mat] = i; }
    for (int m = 0; m < SKY; m++) {
        if (first[m] < 0) continue;
        header(&hdr[m]);
        for (int i = first[m]; i >= 0; i = next[i]) {
            Poly *p = &poly[i]; V d = sub(p->p[0], eye); if (dot(p->n, d) >= 0) continue;
            if (i < nstatic) { float z = dot(d, az), e = p->reach, x, y; if (z < NEAR - e) continue; x = fabsf(dot(d, ax)) - 322 * z; y = fabsf(dot(d, ay)) - 242 * z; if (x > e * 650 || y > e * 620) continue; }       /* wholly outside */
            uint32_t c; if (m == GLOW) { C g = { (p->col >> 16 & 255) / 255.f, (p->col >> 8 & 255) / 255.f, (p->col & 255) / 255.f }, day = { .16f + now.top.r * .3f, .18f + now.top.g * .3f, .2f + now.top.b * .25f }; c = pack(mix(day, g, dark)); } else c = p->smooth ? 0 : lit(p->n, p->col);
            P v[4]; for (int k = 0; k < p->c; k++) v[k] = view(p->p[k], p->u[k], p->v[k], p->smooth ? lit(p->round[k], p->col) : c);
            show(v, p->c);
        }
    }
    pvr_list_finish(); pvr_list_begin(PVR_LIST_TR_POLY); header(&h_shade);
    for (int i = 0; i < pr.nactor; i++) if (looks[i].coat && !pr.actor[i]->gone) shade(pr.actor[i]->pos[0], pr.actor[i]->pos[1], 27, 3.5f, 0x80000000, 0);
    if (dark > .02f) for (int i = 0; i < 4; i++) shade(lamps[i][0], lamps[i][1], 210, 3, (uint32_t)(dark * 90) << 24 | 0xffc060, 0xffc060);
    /* what the player has to know */
    static const char *const fixed[] = { "None", "" }; char s[96]; Obj *clock = pr_find("Clock"); Val *day = pr_var(clock, "Day"), *coins = pr_var(me, "Coins"), *carries = pr_var(me, "Carries");
    header(&h_flat); int m = (int)(hour * 60); snprintf(s, sizeof s, "%02d:%02d", m / 60, m % 60); char t[96]; const char *c = carries ? pr_name(carries->i) : fixed[1]; if (!strcasecmp(c, fixed[0])) c = fixed[1];
    snprintf(t, sizeof t, "Day %d    Coins %d%s%s", day ? day->i : 1, coins ? coins->i : 0, *c ? "    " : "", c); int w = wide(t, 99); flat(28, 22, 118 + w, 58, 10, 0, 0, 0, 0, 0x90101018);
    Obj *near = NULL; float best = 170; for (int i = 0; i < pr.nactor; i++) { Obj *o = pr.actor[i]; float x = o->pos[0] - me->pos[0], y = o->pos[1] - me->pos[1], d = sqrtf(x * x + y * y); if (o != me && looks[i].coat && !o->gone && d < best) { best = d; near = o; } }
    char hint[64] = ""; if (near && said_for <= 0) snprintf(hint, sizeof hint, "A  Talk to %s", near->name);
    int hw = wide(hint, 99); if (*hint) flat(312 - hw / 2, 404, 328 + hw / 2, 438, 10, 0, 0, 0, 0, 0x90101018);
    int cut[5] = { 0 }, lines = 0; if (said_for > 0) { const char *p = said; while (*p && lines < 4) { int n = 0, k = 0; while (p[n]) { while (p[n] && p[n] != ' ') n++; if (wide(p, n) > 500) break; k = n; if (p[n]) n++; } if (!k) k = n; p += k; while (*p == ' ') p++; cut[++lines] = p - said; }
        flat(48, 392 - lines * 26, 592, 444, 10, 0, 0, 0, 0, 0xb0101018); flat(48, 392 - lines * 26, 592, 394 - lines * 26, 10, 0, 0, 0, 0, 0xffd8b070); }
    header(&h_text); letters(40, 27, 0xffffe0a0, s, 9); letters(106, 27, 0xffffffff, t, 99); if (*hint) letters(320 - hw / 2, 408, 0xffffffff, hint, 99);
    if (lines) { letters(66, 398 - lines * 26, 0xffffd080, who, 99); for (int i = 0; i < lines; i++) letters(66, 424 - (lines - i) * 26 + 0, 0xffffffff, said + cut[i], cut[i + 1] - cut[i]); }
    pvr_list_finish(); pvr_scene_finish(); if (nvert > most) most = nvert;
}
static void graphics(void) {
    pvr_init_params_t p = { { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_0 }, 768 * 1024, 0, 0, 0, 3, 0 }; pvr_init(&p); pvr_poly_cxt_t c; const int size = 43712;       /* 128 x 128 with all smaller ones */
    for (int m = 0; m < NMAT; m++) {
        if (m < PLAIN) { pvr_ptr_t t = pvr_mem_malloc(size); pvr_txr_load(textures + m * size, t, size); pvr_poly_cxt_txr(&c, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED, 128, 128, t, PVR_FILTER_BILINEAR); c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = PVR_TXRENV_MODULATE; }
        else pvr_poly_cxt_col(&c, PVR_LIST_OP_POLY);
        c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = m == SKY ? PVR_FOG_DISABLE : PVR_FOG_TABLE; pvr_poly_compile(&hdr[m], &c);
    }
    pvr_ptr_t t = pvr_mem_malloc(512 * 256 * 2); pvr_txr_load(font + 2048, t, 512 * 256 * 2); pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED, 512, 256, t, PVR_FILTER_BILINEAR); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; pvr_poly_compile(&h_text, &c);
    pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.write = PVR_DEPTHWRITE_DISABLE; pvr_poly_compile(&h_shade, &c); c.depth.comparison = PVR_DEPTHCMP_ALWAYS; pvr_poly_compile(&h_flat, &c);
}

/* ---------------------------------------------------------------- game */
static int inside(float x, float y, float z) { if (z > 260) return 0; for (int i = 0; i < pr.nhouse; i++) { House *h = &pr.house[i]; if (x > h->x0 - 30 && x < h->x1 + 30 && y > h->y0 - 30 && y < h->y1 + 30) return 1; } return 0; }
static float room(float x, float y, float yaw) { float r = yaw * PI / 180, f = 40; while (f < 300 && !inside(x - cosf(r) * f, y - sinf(r) * f, 70 + f * .3f)) f += 10; return f; }
static void fatal(const char *s) { printf("[pr] error: %s\n", s); vid_set_mode(DM_640x480, PM_RGB565); vid_clear(60, 0, 0); bfont_draw_str(vram_s + 640 * 200 + 40, 640, 1, s); for (;;) thd_sleep(100); }
#ifdef PILOT                                            /* plays the morning of demo/morgenau.py by itself and stops for pictures */
typedef struct { char what; float x, y; const char *name; } Act;
static const Act acts[] = { { 'p', 0, 0, "start" }, { 'g', 800, 1000, 0 }, { 'g', 800, 600, 0 }, { 't', 0, 0, "Hedda" }, { 'p', 0, 0, "bread" }, { 'g', 800, 520, 0 }, { 'g', 1200, 460, 0 }, { 't', 0, 0, "Oskar" }, { 'p', 0, 0, "coins" }, { 'g', 1950, 460, 0 }, { 'g', 1950, 1240, 0 }, { 't', 0, 0, "Mirl" }, { 'p', 0, 0, "forge" },
    { 'w', 7.05f, 0, 0 }, { 'g', 1200, 1240, 0 }, { 'g', 1200, 780, 0 }, { 'g', 800, 780, 0 }, { 'g', 800, 600, 0 }, { 't', 0, 0, "Hedda" }, { 'p', 0, 0, "morning" }, { 'g', 1100, 780, 0 }, { 'w', 12.6f, 0, 0 }, { 'p', 0, 0, "noon" }, { 'w', 19.1f, 0, 0 }, { 'p', 0, 0, "dusk" }, { 'w', 22, 0, 0 }, { 'p', 0, 0, "night" }, { 'e', 0, 0, 0 } };
static int act, held; static float rest;
#endif
int main(void) {
    pr.output = output; if (!pr_load(world, world_end - world)) fatal(pr.err);
    if (pr.player < 0) fatal("the world has no player");
    graphics(); pr_begin(); village(); Obj *me = pr.actor[pr.player]; Val *hour = pr_var(pr_find("Clock"), "Hour"); if (!hour) fatal("the world has no clock");
    for (int i = 0; i < pr.nactor; i++) { for (unsigned k = 0; k < sizeof known / sizeof *known; k++) if (!strcmp(known[k].name, pr.actor[i]->name)) looks[i] = known[k].l; looks[i].x = pr.actor[i]->pos[0]; looks[i].y = pr.actor[i]->pos[1]; looks[i].yaw = pr.actor[i]->rot[1]; }
    float yaw = -90, dist = 300; uint32_t before = 0, frames = 0; uint64_t last = timer_us_gettime64(), t_vm = 0, t_people = 0, t_draw = 0, mark = last, longest = 0; struct mallinfo mi = mallinfo(); printf("[pr] ready: %d polygons, interpreter %u bytes, heap %d bytes\n", nstatic, (unsigned)pr.bytes, mi.uordblks);
    for (;;) {
        uint64_t t0 = timer_us_gettime64(); float dt = clampf((t0 - last) / 1e6f, .001f, .1f); last = t0; float x = 0, y = 0; int wait = 1;
        maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? (cont_state_t *)maple_dev_status(d) : NULL; uint32_t press = 0;
        if (c) {
            uint32_t b = c->buttons; press = b & ~before; before = b; x = abs(c->joyx) > 14 ? c->joyx / 120.f : 0; y = abs(c->joyy) > 14 ? -c->joyy / 120.f : 0; if (b & CONT_DPAD_LEFT) x = -1; if (b & CONT_DPAD_RIGHT) x = 1; if (b & CONT_DPAD_UP) y = 1; if (b & CONT_DPAD_DOWN) y = -1;
            yaw += (c->rtrig - c->ltrig) / 255.f * 130 * dt; if (b & CONT_X) wait = 8; if ((b & CONT_RESET_BUTTONS) == CONT_RESET_BUTTONS) arch_exit();
        }
        float ry = yaw * PI / 180, fx = cosf(ry), fy = sinf(ry), wx = fx * y - fy * x, wy = fy * y + fx * x;     /* the stick is meant as the camera sees it */
        if (press & CONT_A) pr_press("Use");
#ifdef PILOT
        const Act *a = &acts[act]; wx = wy = 0; wait = 1;
        if (rest > 0) rest -= dt;
        else if (a->what == 'g' || a->what == 't') { Obj *o = a->name ? pr_find(a->name) : NULL; float gx = (o ? o->pos[0] : a->x) - me->pos[0], gy = (o ? o->pos[1] : a->y) - me->pos[1], l = sqrtf(gx * gx + gy * gy); if (l > (o ? 110 : 30)) { wx = gx / l; wy = gy / l; } else { act++; if (o) { pr_press("Use"); rest = .5f; } } }
        else if (a->what == 'w') { if (hour->f >= a->x) act++; else wait = 40; }
        else if (a->what == 'p') { if (held == 8) printf("[shot] %s\n", a->name); if (++held > 45) { held = 0; act++; } }
        else { printf("[pr] done: warnings %d missing %d most vertices %d\n", pr.warnings, pr.missing, most); act--; held = 0; }
#endif
        float far = sqrtf(wx * wx + wy * wy); if (far > .2f) { float to = atan2f(wy, wx) * 180 / PI - yaw; to -= 360 * floorf((to + 180) / 360); if (fabsf(to) < 150) yaw += to * dt * .9f; }
        uint64_t t1 = timer_us_gettime64(); for (int i = 0; i < wait; i++) pr_step(wait > 1 ? 1 / 30.f : dt, -wy, wx);
        uint64_t t2 = timer_us_gettime64(); t_vm += (t2 - t1) / wait; if ((t2 - t1) / wait > longest) longest = (t2 - t1) / wait;
        if (pr.err[0]) fatal(pr.err);
        uint64_t t3 = timer_us_gettime64(); said_for -= dt; light(hour->f); npoly = nstatic; for (int i = 0; i < pr.nactor; i++) if (looks[i].coat && !pr.actor[i]->gone && (pr.actor[i] != me || dist > 75)) person(pr.actor[i], &looks[i], dt);
        t_people += timer_us_gettime64() - t3;
        float px = me->pos[0], py = me->pos[1], free = room(px, py, yaw); static V from, to; static int set;
        if (free < 200) { float l = room(px, py, yaw - 35), q = room(px, py, yaw + 35); yaw += (l > q ? -1 : 1) * (l == q && l < 200 ? 200 : 110) * dt; }
        ry = yaw * PI / 180; fx = cosf(ry); fy = sinf(ry); dist += (free - dist) * (free < dist ? 1 : clampf(dt * 3, 0, 1));
        V e = v3(px - fx * dist, py - fy * dist, 70 + dist * .3f + (dist < 160 ? (160 - dist) * .9f : 0)), at = v3(px + fx * 90, py + fy * 90, 84); float quick = 14;
        if (said_for > 0 && speaker && speaker != me && far < .2f) {   /* a talk: over the shoulder, at the one who speaks */
            float x = speaker->pos[0] - px, y = speaker->pos[1] - py, l = sqrtf(x * x + y * y) + .01f; x /= l; y /= l;
            if (l < 220) { int side = inside(px - x * 60 - y * 62, py - y * 60 + x * 62, 0) ? -1 : 1; if (!inside(px - x * 60 - y * 62 * side, py - y * 60 + x * 62 * side, 0)) { e = v3(px - x * 60 - y * 62 * side, py - y * 60 + x * 62 * side, 124); at = v3(speaker->pos[0], speaker->pos[1], 88); quick = 5; } }
        }
        float k = set ? clampf(dt * quick, 0, 1) : 1; set = 1; from = add(from, mul(sub(e, from), k)); to = add(to, mul(sub(at, to), k)); if (inside(from.x, from.y, from.z)) from = e;
        look(from, to); draw(me, hour->f); t_draw += timer_us_gettime64() - t_work; frames++;
        if (t0 - mark > 5000000) { mi = mallinfo(); printf("[pr] fps %.1f, interpreter %u us (most %u), people %u us, drawing %u us, vertices %d, heap %d, player at %.0f %.0f\n", frames * 1e6 / (t0 - mark), (unsigned)(t_vm / frames), (unsigned)longest, (unsigned)(t_people / frames), (unsigned)(t_draw / frames), nvert, mi.uordblks, me->pos[0], me->pos[1]); frames = 0; t_vm = t_people = t_draw = longest = 0; mark = t0; }
    }
}
