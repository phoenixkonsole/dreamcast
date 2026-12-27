/* Atoll Nord: drawing with the PowerVR2. The land is a square of squares, coarser the further away; everything else is boxes and
   cards. The matrix unit turns places on the island into places on the screen. (c) 2026 Pascal Papara, GPL v3 */
#include <stdlib.h>
#include <string.h>
#include "draw.h"
#define SIDE 16                                          /* squares of heights a side in one piece of land */
#define FOGCOLOUR 0xffb9d3e2
#define SEACOLOUR 0xff2b6f8c
int stat_tris;
static struct { pvr_ptr_t mem; int side, kind, mips; } tex[NTEX]; static uint8_t wide[128];
static pvr_poly_hdr_t h_ground, h_metal, h_frond, h_palm, h_bush, h_font; pvr_poly_hdr_t h_model, h_sky, h_water, h_glow, h_slab, h_soft;
matrix_t view __attribute__((aligned(32))); float nearest = .25f, F = 400, FAR = 900, cam[3], R[3], U[3], D[3], now;
static uint8_t *tint; static uint32_t shade[256]; static int npiece; static float (*span)[2];

/* ------------------------------------------------------------ output */
uint32_t mix(uint32_t a, uint32_t b, float t) { uint32_t r = 0; for (int s = 0; s < 32; s += 8) { const float p = (float)(a >> s & 255), q = (float)(b >> s & 255); r |= (uint32_t)(p + (q - p) * t) << s; } return r; }
static uint32_t lit(uint32_t c, float k) { uint32_t r = c & 0xff000000; for (int s = 0; s < 24; s += 8) { const float p = (float)(c >> s & 255) * k; r |= (uint32_t)(p > 255 ? 255 : p) << s; } return r; }
APART void clipped(const V *const *t, int n) {        /* some of it is behind the eye */
    V p[4], o[8]; int k = 0; for (int i = 0; i < n; i++) { p[i] = *t[i]; if (p[i].z != 0) { p[i].x *= p[i].w; p[i].y *= p[i].w; } }
    for (int i = 0; i < n; i++) {
        const V *a = &p[i], *b = &p[i + 1 < n ? i + 1 : 0]; if (a->w >= NEARZ) o[k++] = *a;
        if ((a->w >= NEARZ) != (b->w >= NEARZ)) { const float q = (NEARZ - a->w) / (b->w - a->w); o[k++] = (V){ NEARZ, a->x + (b->x - a->x) * q, a->y + (b->y - a->y) * q, 0, a->u + (b->u - a->u) * q, a->v + (b->v - a->v) * q, mix(a->c, b->c, q) }; }
    }
    for (int i = 0; i < k; i++) { const float q = 1 / o[i].w; o[i].x *= q; o[i].y *= q; o[i].z = q; }
    for (int i = 2; i < k; i++) { put(PVR_CMD_VERTEX, &o[0]); put(PVR_CMD_VERTEX, &o[i - 1]); put(PVR_CMD_VERTEX_EOL, &o[i]); stat_tris++; }
}
static inline int outside(const V *a, const V *b, const V *c) { return (a->x < 0 && b->x < 0 && c->x < 0) || (a->x > W && b->x > W && c->x > W) || (a->y < 0 && b->y < 0 && c->y < 0) || (a->y > H && b->y > H && c->y > H); }
SHARED void tri(const V *a, const V *b, const V *c) {
    if (a->z != 0 && b->z != 0 && c->z != 0) { if (outside(a, b, c)) return; put(PVR_CMD_VERTEX, a); put(PVR_CMD_VERTEX, b); put(PVR_CMD_VERTEX_EOL, c); stat_tris++; } else if (a->z != 0 || b->z != 0 || c->z != 0) { const V *t[3] = { a, b, c }; clipped(t, 3); }
}
SHARED void quad(const V *a, const V *b, const V *c, const V *d) {       /* round the edge */
    if (a->z != 0 && b->z != 0 && c->z != 0 && d->z != 0) { if (outside(a, b, c) && outside(b, c, d)) return; put(PVR_CMD_VERTEX, a); put(PVR_CMD_VERTEX, b); put(PVR_CMD_VERTEX, d); put(PVR_CMD_VERTEX_EOL, c); stat_tris += 2; }
    else if (a->z != 0 || b->z != 0 || c->z != 0 || d->z != 0) { const V *t[4] = { a, b, c, d }; clipped(t, 4); }
}

/* ------------------------------------------------------------- start */
void make_header(pvr_poly_hdr_t *h, pvr_list_t list, int t, int how) {
    pvr_poly_cxt_t c; if (t < 0) pvr_poly_cxt_col(&c, list); else pvr_poly_cxt_txr(&c, list, (tex[t].kind ? PVR_TXRFMT_ARGB4444 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_TWIDDLED, tex[t].side, tex[t].side, tex[t].mem, how & SHARP ? PVR_FILTER_NONE : PVR_FILTER_BILINEAR);
    c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = how & FOG ? PVR_FOG_TABLE : PVR_FOG_DISABLE; c.gen.shading = how & SMOOTH ? PVR_SHADE_GOURAUD : PVR_SHADE_FLAT;
    if (t >= 0) { c.txr.mipmap = tex[t].mips ? PVR_MIPMAP_ENABLE : PVR_MIPMAP_DISABLE; c.txr.env = tex[t].kind ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; if (list == PVR_LIST_TR_POLY && !tex[t].kind) c.txr.env = PVR_TXRENV_MODULATEALPHA; if (how & CLAMP) c.txr.uv_clamp = PVR_UVCLAMP_UV; }
    if (list == PVR_LIST_TR_POLY) { c.gen.alpha = PVR_ALPHA_ENABLE; c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = how & ADD ? PVR_BLEND_ONE : PVR_BLEND_INVSRCALPHA; c.depth.write = PVR_DEPTHWRITE_DISABLE; }
    if (how & TIMES) { c.blend.src = PVR_BLEND_DESTCOLOR; c.blend.dst = PVR_BLEND_INVSRCALPHA; }
    if (how & BEHIND) c.depth.write = PVR_DEPTHWRITE_DISABLE;
    pvr_poly_compile(h, &c);
}
int render_init(const uint8_t *art, uint32_t size) {
    if (size < 8 + 8 * NTEX + 128 || memcmp(art, "ART1", 4) || *(const uint32_t *)(art + 4) != NTEX) return -1;
    pvr_init_params_t p = { .opb_sizes = { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, .vertex_buf_size = 928 * 1024, .opb_overflow_count = 3 }; if (pvr_init(&p) < 0) return -1;
    for (int i = 0; i < NTEX; i++) {
        const uint8_t *e = art + 8 + 8 * i; const uint32_t at = *(const uint32_t *)(e + 4); tex[i].side = *(const uint16_t *)e; tex[i].kind = e[2]; tex[i].mips = e[3]; const uint32_t n = (uint32_t)(tex[i].side * tex[i].side);
        const uint32_t bytes = (tex[i].mips ? 6 + (n * 4 - 1) / 3 * 2 : n * 2) + 31 & ~31u; if (at + bytes > size) return -1;
        tex[i].mem = pvr_mem_malloc(bytes); if (!tex[i].mem) return -1;
        pvr_txr_load(art + at, tex[i].mem, bytes);
    }
    memcpy(wide, art + 8 + 8 * NTEX, 128);
    make_header(&h_ground, PVR_LIST_OP_POLY, T_GROUND, FOG | SMOOTH); make_header(&h_metal, PVR_LIST_OP_POLY, T_METAL, FOG); make_header(&h_model, PVR_LIST_OP_POLY, -1, FOG | SMOOTH); make_header(&h_sky, PVR_LIST_OP_POLY, -1, SMOOTH | BEHIND);
    make_header(&h_frond, PVR_LIST_PT_POLY, T_FROND, FOG | CLAMP | SMOOTH); make_header(&h_palm, PVR_LIST_PT_POLY, T_PALM, FOG | CLAMP); make_header(&h_bush, PVR_LIST_PT_POLY, T_BUSH, FOG | CLAMP | SMOOTH);
    make_header(&h_water, PVR_LIST_TR_POLY, T_WATER, FOG | SMOOTH); make_header(&h_glow, PVR_LIST_TR_POLY, T_GLOW, ADD | CLAMP); make_header(&h_soft, PVR_LIST_TR_POLY, T_GLOW, CLAMP);
    make_header(&h_font, PVR_LIST_TR_POLY, T_FONT, CLAMP | SHARP); make_header(&h_slab, PVR_LIST_TR_POLY, -1, SMOOTH);
    pvr_fog_table_color(1, .725f, .827f, .886f); pvr_fog_table_linear(120, FAR); pvr_set_bg_color(.17f, .44f, .55f); return 0;
}
/* eight kinds of ground in 32 steps of light, worked out once: a byte for each height */
int render_land(void) {
    static const uint32_t kind[8] = { 0xff4a7a78, 0xffe8d8a8, 0xffcdbf86, 0xff7d9a48, 0xff4f7c34, 0xff8a8750, 0xff8d8276, 0xffb0aaa2 };
    static int first = 1; if (first) { first = 0; for (int i = 0; i < 256; i++) { const float k = (float)(i & 31) / 31; uint32_t c = kind[i >> 5], o = 0xff000000; static const float sun[3] = { .98f, 1.10f, 1.22f }, sky[3] = { .52f, .44f, .38f }; for (int s = 0; s < 3; s++) { const float v = (float)(c >> 8 * s & 255) * (sky[s] + k * sun[s]); o |= (uint32_t)(v > 255 ? 255 : v) << 8 * s; } shade[i] = o; } }
    const int n = land.row, m = (int)land.h.n / SIDE; free(tint); free(span); tint = malloc((size_t)(n * n)); span = malloc((size_t)(m * m) * sizeof *span); if (!tint || !span) { free(tint); free(span); tint = NULL; span = NULL; return -1; }
    npiece = m; const float s = land.h.scale; static const float sun[3] = { .45f, .72f, .53f };
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        const uint16_t *p = land.height + j * n + i; const float y = (float)*p * s + land.h.low, a = (float)(p[i ? -1 : 0] - p[i < n - 1 ? 1 : 0]) * s, b = (float)(p[j ? -n : 0] - p[j < n - 1 ? n : 0]) * s, c = 2 * land.h.cell, q = frsqrt(a * a + b * b + c * c), up = c * q;
        const float light = clampf((a * sun[0] + c * sun[1] + b * sun[2]) * q, 0, 1); uint32_t r = (uint32_t)(i * 7919 + j * 104729); r ^= r >> 7; r *= 2654435761u; const float d = (float)(r >> 24) * (1 / 255.f), h = y + d * 1.4f; int k;
        if (h < .3f) k = 0; else if (h < 2.6f) k = up < .75f ? 6 : 1; else if (up < .72f + d * .08f) k = y > 420 ? 7 : 6; else if (h < 4.2f) k = 2; else if (y > 380 + d * 60) k = 7; else if (up < .84f) k = 5; else k = (i * 3 + j * 5) >> 4 & 1 ? 3 + (d > .3f) : 3 + (d > .75f);
        tint[j * n + i] = (uint8_t)(k << 5 | (int)(light * 28 + d * 3));
    }
    for (int j = 0; j < m; j++) for (int i = 0; i < m; i++) { int lo = 65535, hi = 0; for (int y = 0; y <= SIDE; y++) { const uint16_t *p = land.height + (j * SIDE + y) * n + i * SIDE; for (int x = 0; x <= SIDE; x++) { if (p[x] < lo) lo = p[x]; if (p[x] > hi) hi = p[x]; } } span[j * m + i][0] = (float)lo * s + land.h.low; span[j * m + i][1] = (float)hi * s + land.h.low; }
    return 0;
}

/* ------------------------------------------------------------ camera */
APART void camera(void) {
    const float p = g.pitch + g.kick * .008f, roll = g.state == G_LOST ? fminf(g.over, .7f) : sinf(g.bob) * .004f, sy = sinf(g.yaw), cy = cosf(g.yaw), sp = sinf(p), cp = cosf(p), sr = sinf(roll), cr = cosf(roll);
    cam[0] = g.x; cam[1] = g.y + g.eye + fabsf(sinf(g.bob)) * .06f; cam[2] = g.z; if (cam[1] < .35f) cam[1] = .35f + .05f * sinf(now * 2);
    D[0] = sy * cp; D[1] = sp; D[2] = -cy * cp; const float r[3] = { cy, 0, sy }, u[3] = { -sy * sp, cp, cy * sp }; for (int k = 0; k < 3; k++) { R[k] = r[k] * cr + u[k] * sr; U[k] = u[k] * cr - r[k] * sr; }
    look();
}
float screen = 1;
SHARED void look(void) {
    float dc = 0, rc = 0, uc = 0; for (int k = 0; k < 3; k++) { dc += D[k] * cam[k]; rc += R[k] * cam[k]; uc += U[k] * cam[k]; }
    const float w = W / 2 * screen, h = H / 2 * screen, f = F * screen; for (int k = 0; k < 3; k++) { view[k][0] = w * D[k] + f * R[k]; view[k][1] = h * D[k] - f * U[k]; view[k][2] = 0; view[k][3] = D[k]; }
    view[3][0] = -(w * dc + f * rc); view[3][1] = -(h * dc - f * uc); view[3][2] = 0; view[3][3] = -dc;
}
int seen(float x, float y, float z, float r) {    /* 2: nothing of it is behind the eye */
    x -= cam[0]; y -= cam[1]; z -= cam[2]; const float d = x * D[0] + y * D[1] + z * D[2]; if (d < -r || d > FAR + r) return 0;
    if (fabsf(x * R[0] + y * R[1] + z * R[2]) > d * (W / 2 / F) + r * 1.29f || fabsf(x * U[0] + y * U[1] + z * U[2]) > d * (H / 2 / F) + r * 1.17f) return 0;
    return d - r > NEARZ ? 2 : 1;
}
int on_screen(float x, float y, float z, float *sx, float *sy) { V t; mat_load(&view); project(x, y, z, &t); if (t.z == 0) return 0; *sx = t.x; *sy = t.y; return t.x > 0 && t.x < W && t.y > 0 && t.y < H; }
APART void place(float x, float y, float z, float yaw, float size) {
    static matrix_t m __attribute__((aligned(32))); const float s = sinf(yaw) * size, c = cosf(yaw) * size; memset(m, 0, sizeof m); m[0][0] = c; m[0][2] = s; m[1][1] = size; m[2][0] = -s; m[2][2] = c; m[3][0] = x; m[3][1] = y; m[3][2] = z; m[3][3] = 1; mat_load(&view); mat_apply(&m);
}

/* --------------------------------------------------------------- sky */
APART void sky(void) {
    head(&h_sky); static const float up[5] = { -.12f, .06f, .2f, .5f, 1.4f }; static const uint32_t c[5] = { FOGCOLOUR, 0xffa9cbe2, 0xff7fb2dc, 0xff4f8fce, 0xff2c66ac };
    /* behind the land, but before the plane of the background, which lies at .0001. Bands round the eye; far enough away it does not matter that they have corners */
    mat_load(&view); static V t[5][13]; for (int j = 0; j < 5; j++) for (int i = 0; i < 13; i++) { const float a = (float)i * PI / 6; project(cam[0] + sinf(a) * 1000, cam[1] + up[j] * 1000, cam[2] + cosf(a) * 1000, &t[j][i]); t[j][i].c = c[j]; if (t[j][i].z != 0) t[j][i].z *= .35f; }
    for (int j = 0; j < 4; j++) for (int i = 0; i < 12; i++) quad(&t[j][i], &t[j][i + 1], &t[j + 1][i + 1], &t[j + 1][i]);
    V z[4]; static const float y[4] = { 1.4f, 1.4f, 1.4f, 1.4f }; for (int i = 0; i < 4; i++) { const float a = (float)i * PI / 2; project(cam[0] + sinf(a) * 1500, cam[1] + y[i] * 1000, cam[2] + cosf(a) * 1500, &z[i]); z[i].c = 0xff2c66ac; if (z[i].z != 0) z[i].z *= .35f; }
    quad(&z[0], &z[1], &z[2], &z[3]);
}

/* -------------------------------------------------------------- land */
APART void piece(int pi, int pj, int step, int whole) {
    static V t[SIDE + 3][SIDE + 3]; const int n = SIDE / step, row = land.row, i0 = pi * SIDE, j0 = pj * SIDE; const float cell = land.h.cell, s = land.h.scale, low = land.h.low, skirt = cell * (float)step * .35f, uv = cell / 9, u0 = (float)i0 * uv, v0 = (float)j0 * uv; const float bu = u0 - floorf(u0), bv = v0 - floorf(v0);
    const int from = step > 0 && whole != 3 ? -1 : 0;   /* one more row all round that hangs down and hides the gaps */
    for (int j = from; j <= n - from; j++) {
        const int y = (j < 0 ? 0 : j > n ? n : j) * step; const uint16_t *p = land.height + (j0 + y) * row + i0; const uint8_t *q = tint + (j0 + y) * row + i0; V *o = &t[j + 1][from + 1]; const float z = (float)(j0 + y) * cell, v = bv + (float)y * uv; const int hang = j < 0 || j > n;
        for (int i = from; i <= n - from; i++, o++) { const int x = (i < 0 ? 0 : i > n ? n : i) * step; float h = (float)p[x] * s + low; if (hang || i < 0 || i > n) h -= skirt; project((float)(i0 + x) * cell, h, z, o); o->u = bu + (float)x * uv; o->v = v; o->c = shade[q[x]]; }
    }
    for (int j = from; j < n - from; j++) {
        const V *a = &t[j + 1][from + 1], *b = &t[j + 2][from + 1]; const int m = n - 2 * from;
        if (whole == 2) { for (int i = 0; i <= m; i++) { put(PVR_CMD_VERTEX, &a[i]); put(i == m ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &b[i]); } stat_tris += 2 * m; }
        else for (int i = 0; i < m; i++) { tri(&a[i], &b[i], &a[i + 1]); tri(&a[i + 1], &b[i], &b[i + 1]); }
    }
}
APART void lands(void) {
    mat_load(&view); head(&h_ground); const float size = land.h.cell * SIDE; const int far = (int)(FAR / size) + 1, ci = (int)(cam[0] / size), cj = (int)(cam[2] / size);
    for (int j = cj - far; j <= cj + far; j++) for (int i = ci - far; i <= ci + far; i++) {
        if (i < 0 || j < 0 || i >= npiece || j >= npiece) continue;
        const float *e = span[j * npiece + i], x = ((float)i + .5f) * size, z = ((float)j + .5f) * size, half = (e[1] - e[0]) * .5f; if (e[1] < -9) continue;        /* nobody sees that far down */
        const int in = seen(x, e[0] + half, z, fsqrt(size * size * .5f + half * half)); if (!in) continue;
        const float dx = x - cam[0], dz = z - cam[2], d = (fsqrt(dx * dx + dz * dz) - size * .7f) / land.h.cell; piece(i, j, d < 14 ? 1 : d < 36 ? 2 : d < 90 ? 4 : 8, in);
    }
}

/* ------------------------------------------------------------- boxes */
typedef struct { float x, y, z, a, b, c; } Box;          /* middle and half the size */
static float turned, sun2[3];                            /* light as the thing being drawn sees it */
APART void lamp(float yaw) { const float s = sinf(yaw), c = cosf(yaw); turned = yaw; sun2[0] = .45f * c + .53f * s; sun2[1] = .72f; sun2[2] = -.45f * s + .53f * c; }
/* narrow: how much smaller at the top; lean: how far the top is moved; spin: turned round its middle */
APART void box(const Box *b, float narrow, float lean, float spin, uint32_t colour) {
    V t[8]; const float s = sinf(spin), c = cosf(spin); for (int i = 0; i < 8; i++) { const int top = i >> 2; const float k = top ? narrow : 1, x = ((i & 3) == 1 || (i & 3) == 2 ? b->a : -b->a) * k, z = ((i & 3) > 1 ? b->c : -b->c) * k, l = top ? lean : 0; project(b->x + (x + l) * c - z * s, b->y + (top ? b->b : -b->b), b->z + (x + l) * s + z * c, &t[i]); }
    static const uint8_t side[6][4] = { { 0, 1, 5, 4 }, { 1, 2, 6, 5 }, { 2, 3, 7, 6 }, { 3, 0, 4, 7 }, { 4, 5, 6, 7 }, { 3, 2, 1, 0 } }; static const float nx[6] = { 0, 1, 0, -1, 0, 0 }, ny[6] = { 0, 0, 0, 0, 1, -1 }, nz[6] = { -1, 0, 1, 0, 0, 0 };
    for (int f = 0; f < 6; f++) {
        const float X = nx[f] * c - nz[f] * s, Z = nx[f] * s + nz[f] * c, l = X * sun2[0] + ny[f] * sun2[1] + Z * sun2[2]; const uint32_t k = lit(colour, .5f + (l > 0 ? l * .75f : l * .12f)); V *q[4];
        for (int i = 0; i < 4; i++) { q[i] = &t[side[f][i]]; q[i]->c = k; q[i]->u = i == 1 || i == 2 ? .5f : 0; q[i]->v = i > 1 ? .5f : 0; }
        quad(q[0], q[1], q[2], q[3]);
    }
}
APART void crab(const Mob *m) {
    const int dead = m->state == M_DEAD; const uint32_t hull = m->flash > 0 ? 0xffffffff : dead ? 0xff403c38 : m->stun > 0 ? 0xff7090b8 : 0xffd98a2b, leg = dead ? 0xff302c2a : 0xff4c5258; const float down = dead ? .45f : m->stun > 0 ? .3f : 0;
    place(m->x, m->y, m->z, m->yaw, 1); lamp(m->yaw); box(&(Box){ 0, 1.0f - down, 0, .62f, .22f, .5f }, .72f, 0, 0, hull); box(&(Box){ 0, 1.28f - down, .1f, .3f, .1f, .24f }, .8f, 0, 0, leg); box(&(Box){ 0, 1.32f - down, -.32f, .07f, .07f, .3f }, 1, 0, 0, leg);
    for (int i = 0; i < 4; i++) { const float side = i & 1 ? 1 : -1, front = i & 2 ? 1 : -1, w = m->walk + (i == 1 || i == 2 ? PI : 0), lift = dead ? 0 : fmaxf(0, sinf(w)) * .22f, go = dead ? 0 : cosf(w) * .2f; box(&(Box){ side * .8f, .88f - down * .8f + lift, front * .42f + go * .5f, .3f, .07f, .08f }, 1, 0, side * front * .4f, leg); box(&(Box){ side * 1.08f, .45f - down * .4f + lift, front * .55f + go, .07f, .45f - down * .4f, .07f }, 1.5f, -side * .06f, 0, hull); }
}
APART void kite(const Mob *m) {
    const int dead = m->state == M_DEAD; const uint32_t hull = m->flash > 0 ? 0xffffffff : dead ? 0xff403c38 : m->stun > 0 ? 0xff7090b8 : 0xffe6e2d4; place(m->x, m->y, m->z, m->yaw + (dead ? m->t * 3 * (m->t < 2) : 0), 1); lamp(m->yaw);
    box(&(Box){ 0, 0, 0, .3f, .16f, .5f }, .6f, 0, 0, hull); for (int i = -1; i < 2; i += 2) { const float flap = dead ? 0 : sinf(now * 3 + m->hx) * .06f; box(&(Box){ (float)i * .85f, .08f + flap, .05f, .6f, .03f, .22f }, .9f, 0, (float)i * .25f, 0xffc2492e); box(&(Box){ (float)i * 1.35f, .16f + flap, .2f, .05f, .16f, .12f }, .6f, 0, 0, hull); }
}
APART void mast(const Mast *m, int i) {
    place(m->x, m->y, m->z, (float)i, 1); lamp((float)i); box(&(Box){ 0, .3f, 0, .9f, .5f, .9f }, .9f, 0, 0, 0xffa8a49a); box(&(Box){ 0, 4.6f, 0, .2f, 4, .2f }, .5f, 0, 0, i & 1 ? 0xffe8e4da : 0xffd2d6d8);
    for (int k = 0; k < 3; k++) box(&(Box){ 0, 3.2f + (float)k * 2, 0, .9f - (float)k * .2f, .05f, .06f }, 1, 0, (float)k * 1.05f, 0xffc2492e);
    box(&(Box){ 0, 1.2f, -.62f, .34f, .42f, .16f }, .85f, 0, 0, 0xff3e464c);
}
APART void things(void) {
    head(&h_metal); for (int i = 0; i < NMOB; i++) { const Mob *m = &mobs[i]; if (i >= (int)land.h.nmob || (m->state == M_DEAD && m->t > 60)) continue; const float x = m->x - cam[0], z = m->z - cam[2]; if (x * x + z * z > 330 * 330 || !seen(m->x, m->y + .7f, m->z, 1.8f)) continue; if (m->kind == CRAB) crab(m); else kite(m); }
    for (int i = 0; i < (int)land.h.nmast; i++) if (seen(masts[i].x, masts[i].y + 4.4f, masts[i].z, 5)) mast(&masts[i], i);
}

/* ------------------------------------------------------------ models */
#define NMODEL 24
typedef struct { char name[24]; uint16_t nv, nt; float scale, radius; } ModelRec; typedef struct { int16_t p[3], a; int8_t n[3], b; } Corner; typedef struct { uint16_t i[3], c; } Tri;
static const ModelRec *models[NMODEL]; static int nmodel; static float radii[NMODEL];
const float *render_radii(void) { return radii; }
int render_models(const uint8_t *file, uint32_t size) {
    const uint32_t *h = (const uint32_t *)file; nmodel = 0; if (size < 12 || memcmp(file, "MDL1", 4) || h[1] > NMODEL || h[2] > h[1] || size < 12 + 4 * h[1]) return -1;
    for (uint32_t k = 0; k < h[1]; k++) {
        const uint32_t at = h[3 + k]; if (at & 3 || at > size || size - at < sizeof(ModelRec)) return -1;
        const ModelRec *m = (const ModelRec *)(file + at); if (m->nv > 4096 || size - at < sizeof *m + m->nv * sizeof(Corner) + m->nt * sizeof(Tri)) return -1;
        const Tri *t = (const Tri *)((const Corner *)(m + 1) + m->nv); for (int i = 0; i < m->nt; i++) for (int j = 0; j < 3; j++) if (t[i].i[j] >= m->nv) return -1;
        models[k] = m; radii[k] = m->radius;
    }
    nmodel = (int)h[1]; return (int)h[2];
}
APART void model(int k) {                                /* after place() and lamp(); a colour for each triangle, light for each corner */
    static V t[4096]; static uint8_t light[4096]; const ModelRec *m = models[k]; const Corner *v = (const Corner *)(m + 1); const Tri *f = (const Tri *)(v + m->nv); const float s = m->scale;
    for (int i = 0; i < m->nv; i++) { project((float)v[i].p[0] * s, (float)v[i].p[1] * s, (float)v[i].p[2] * s, &t[i]); t[i].u = t[i].v = 0; const float l = ((float)v[i].n[0] * sun2[0] + (float)v[i].n[1] * sun2[1] + (float)v[i].n[2] * sun2[2]) * (1 / 127.f); light[i] = (uint8_t)(120 + (l > 0 ? l * 130 : l * 40)); }
    for (int i = 0; i < m->nt; i++) { V q[3]; const uint32_t c = f[i].c, r = c >> 8 & 0xf8, e = c >> 3 & 0xfc, b = c << 3 & 0xf8; for (int j = 0; j < 3; j++) { q[j] = t[f[i].i[j]]; const uint32_t l = light[f[i].i[j]]; q[j].c = 0xff000000 | (r * l >> 8) << 16 | (e * l >> 8) << 8 | b * l >> 8; } tri(&q[0], &q[1], &q[2]); }
}
APART void scenery(void) {
    head(&h_model); for (int i = 0; i < nprop; i++) { const Prop *p = &props[i]; const float x = p->x - cam[0], z = p->z - cam[2]; if (p->model >= nmodel || x * x + z * z > 280 * 280 || !seen(p->x, p->y + p->r * .5f, p->z, p->r * 1.6f + 1)) continue; place(p->x, p->y, p->z, p->yaw, 1); lamp(p->yaw); model(p->model); }
}

/* ------------------------------------------------------------ plants */
typedef struct { Plant p; float d; int in; } Near; static Near near[640]; static int nnear;
APART void find_plants(void) {
    nnear = 0; const float most = 300; const int r = (int)(most / PATCH), ci = (int)(cam[0] / PATCH), cj = (int)(cam[2] / PATCH);
    for (int j = cj - r; j <= cj + r; j++) for (int i = ci - r; i <= ci + r; i++) {
        const float x = ((float)i + .5f) * PATCH - cam[0], z = ((float)j + .5f) * PATCH - cam[2], d2 = x * x + z * z; if (d2 > most * most || (d2 > 400 && x * D[0] + z * D[2] < 0 && fabsf(D[1]) < .5f)) continue;
        const float side = x * R[0] + z * R[2], ahead = x * D[0] + z * D[2]; if (fabsf(D[1]) < .4f && fabsf(side) > fabsf(ahead) * .95f + 14) continue;
        if (nnear >= 640) return; Near *q = &near[nnear]; if (!plant_at(i, j, &q->p)) continue; const float d = fsqrt(d2); if (q->p.kind == P_BUSH && d > 130) continue; if (d > 190 && (i + j) & 1) continue;
        q->in = seen(q->p.x, q->p.y + 2.8f, q->p.z, 4.4f); if (!q->in) continue; q->d = d; nnear++;
    }
}
#define MESH 42                                          /* up to here a palm has a trunk and leaves of its own */
APART void solid_plants(void) {
    for (int k = 0; k < nnear; k++) {
        const Near *q = &near[k]; if (q->p.kind == P_ROCK) { place(q->p.x, q->p.y, q->p.z, q->p.yaw, q->p.size); lamp(q->p.yaw); box(&(Box){ 0, .25f, 0, 1.05f, .7f, .8f }, .62f, .15f, 0, 0xff9a9184); box(&(Box){ .5f, .1f, .5f, .6f, .45f, .6f }, .6f, 0, .8f, 0xff8b8378); }
        else if (q->p.kind == P_PALM && q->d < MESH) { place(q->p.x, q->p.y, q->p.z, q->p.yaw, q->p.size); lamp(q->p.yaw); float x = 0; for (int i = 0; i < 3; i++) { const float lean = .22f + (float)i * .06f; box(&(Box){ x, .7f + (float)i * 1.7f, 0, .17f - (float)i * .025f, .87f, .17f - (float)i * .025f }, .84f, lean, 0, i & 1 ? 0xffa08460 : 0xff8f7554); x += lean; } }
    }
}
float lean_x, lean_z;                             /* where the top of a card is blown to */
SHARED void card(float x, float y, float z, float wide, float high, uint32_t c) {        /* stands upright and faces the eye */
    V t[4]; const float l = 1 / (fsqrt(R[0] * R[0] + R[2] * R[2]) + 1e-4f), a = R[0] * l * wide, b = R[2] * l * wide; project(x - a, y, z - b, &t[0]); project(x + a, y, z + b, &t[1]); project(x + a + lean_x, y + high, z + b + lean_z, &t[2]); project(x - a + lean_x, y + high, z - b + lean_z, &t[3]);
    for (int i = 0; i < 4; i++) { t[i].c = c; t[i].u = i == 1 || i == 2; t[i].v = i < 2; } quad(&t[0], &t[1], &t[2], &t[3]);
}
APART void leaves(void) {
    head(&h_frond); for (int k = 0; k < nnear; k++) {
        const Near *q = &near[k]; if (q->p.kind != P_PALM || q->d >= MESH) continue; place(q->p.x, q->p.y, q->p.z, q->p.yaw, q->p.size);
        for (int i = 0; i < 9; i++) {                    /* two bent pieces each */
            const float a = (float)i * (2 * PI / 9), s = sinf(a), c = cosf(a), w = .62f, up = (i & 1 ? .55f : .15f) + sinf(now * 1.2f + a + q->p.x) * .06f, X = .84f, Y = 4.95f; V t[6]; const float o[3] = { .05f, 1.35f, 2.5f }, h[3] = { 0, up, up - 1.0f };
            for (int j = 0; j < 3; j++) for (int e = 0; e < 2; e++) { const float side = e ? w : -w; V *v = &t[j * 2 + e]; project(X + s * o[j] + c * side, Y + h[j] - (j ? .12f : 0), c * o[j] - s * side, v); v->u = (float)j * .5f; v->v = (float)e; v->c = j == 0 ? 0xff9aa090 : j == 1 ? 0xffffffff : 0xffd8dcc8; }
            quad(&t[0], &t[1], &t[3], &t[2]); quad(&t[2], &t[3], &t[5], &t[4]);
        }
    }
    mat_load(&view); head(&h_palm); for (int k = 0; k < nnear; k++) { const Near *q = &near[k]; if (q->p.kind == P_PALM && q->d >= MESH) card(q->p.x, q->p.y - .1f, q->p.z, 3.3f * q->p.size, 6.9f * q->p.size, 0xfff4f4ee); }
    head(&h_bush); for (int k = 0; k < nnear; k++) {
        const Near *q = &near[k]; if (q->p.kind != P_BUSH) continue; const float s = q->p.size; if (q->d > 34) { card(q->p.x, q->p.y - .1f, q->p.z, 1.3f * s, 1.9f * s, 0xffe4e8d8); continue; }
        for (int e = 0; e < 3; e++) { const float a = q->p.yaw + (float)e * PI / 3, x = cosf(a) * 1.3f * s, z = sinf(a) * 1.3f * s, y = fminf(ground(q->p.x - x * .5f, q->p.z - z * .5f), ground(q->p.x + x * .5f, q->p.z + z * .5f)) - .08f, sway = sinf(now * 1.5f + q->p.x) * .05f; V t[4]; project(q->p.x - x, y, q->p.z - z, &t[0]); project(q->p.x + x, y, q->p.z + z, &t[1]); project(q->p.x + x + sway, y + 1.9f * s, q->p.z + z, &t[2]); project(q->p.x - x + sway, y + 1.9f * s, q->p.z - z, &t[3]); for (int i = 0; i < 4; i++) { t[i].c = i < 2 ? 0xff8c9484 : 0xffffffff; t[i].u = i == 1 || i == 2; t[i].v = i < 2; } quad(&t[0], &t[1], &t[2], &t[3]); }
    }
}

/* ------------------------------------------------------------- water */
APART void water(void) {
    static const float at[8] = { 3, 8, 18, 40, 90, 200, 450, 1000 }; static V t[17][17]; mat_load(&view); const float bx = floorf(cam[0] / 32) * 32, bz = floorf(cam[2] / 32) * 32;
    for (int j = 0; j < 17; j++) for (int i = 0; i < 17; i++) {
        const float x = cam[0] + (i < 8 ? -at[7 - i] : i > 8 ? at[i - 9] : 0), z = cam[2] + (j < 8 ? -at[7 - j] : j > 8 ? at[j - 9] : 0), dx = x - cam[0], dz = z - cam[2], d = fsqrt(dx * dx + dz * dz), y = d < 60 ? .05f * sinf(x * .7f + now * 1.7f) + .05f * sinf(z * .6f + now * 1.3f) : 0;
        V *v = &t[j][i]; project(x, y, z, v); v->u = (x - bx) * .0625f + now * .03f; v->v = (z - bz) * .0625f + now * .021f; const float deep = clampf(-ground(x, z) * .16f, 0, 1), a = clampf(.42f + deep * .35f + d * .0035f, 0, .97f); v->c = mix(0x0062c4c0, 0x002a7ea8, deep) & 0xffffff; v->c |= (uint32_t)(a * 255) << 24;
    }
    head(&h_water); for (int j = 0; j < 16; j++) for (int i = 0; i < 16; i++) quad(&t[j][i], &t[j][i + 1], &t[j + 1][i + 1], &t[j + 1][i]);
}

/* ----------------------------------------------------------- effects */
SHARED void glow(float x, float y, float z, float size, uint32_t c) {
    V m; project(x, y, z, &m); if (m.z == 0 || m.w > 400) return; const float s = size * F * screen * m.z, d = m.z * 1.01f; V t[4] = { { m.w, m.x - s, m.y - s, d, 0, 0, c }, { m.w, m.x + s, m.y - s, d, 1, 0, c }, { m.w, m.x + s, m.y + s, d, 1, 1, c }, { m.w, m.x - s, m.y + s, d, 0, 1, c } }; quad(&t[0], &t[1], &t[2], &t[3]);
}
APART void lights(void) {
    mat_load(&view); head(&h_soft); for (int i = 0; i < NPUFF; i++) { const Puff *p = &puffs[i]; if (p->t < p->len && p->colour >> 24 != 255) { const float k = p->t / p->len; glow(p->x, p->y + k * 1.5f, p->z, p->size * (.4f + k * .6f), (p->colour & 0xffffff) | (uint32_t)((float)(p->colour >> 24) * (1 - k)) << 24); } }
    head(&h_glow); for (int i = 0; i < NPUFF; i++) { const Puff *p = &puffs[i]; if (p->t < p->len && p->colour >> 24 == 255) { const float k = p->t / p->len; glow(p->x, p->y, p->z, p->size * (.5f + k * .5f), (p->colour & 0xffffff) | (uint32_t)(255 * (1 - k)) << 24); } }
    for (int i = 0; i < NBOLT; i++) if (bolts[i].live) { const Bolt *b = &bolts[i]; const uint32_t c = b->mine ? 0xffffd060 : 0xffff5038; const float s = b->mine ? .07f : .28f; for (int k = 0; k < 3; k++) glow(b->x - b->vx * .006f * (float)k, b->y - b->vy * .006f * (float)k, b->z - b->vz * .006f * (float)k, s * (1 - (float)k * .2f), c); if (!b->mine) glow(b->x, b->y, b->z, .12f, 0xffffffff); }
    for (int i = 0; i < NMOB; i++) { const Mob *m = &mobs[i]; if (m->state == M_DEAD) continue; const float f = m->kind == CRAB ? .62f : .55f, y = m->y + (m->kind == CRAB ? 1.32f : -.02f), k = m->charge > 0 ? 1 - m->charge / .45f : 0; if (m->stun > 0) glow(m->x, y, m->z, .7f + .2f * sinf(now * 30 + m->x), 0xa060a0ff); else glow(m->x + sinf(m->yaw) * f, y, m->z - cosf(m->yaw) * f, .16f + k * .55f, m->state == M_IDLE ? 0xc040ff90 : 0xffff4020); }
    for (int i = 0; i < (int)land.h.nmast; i++) { const Mast *m = &masts[i]; const float k = m->free ? .8f : fmodf(now, 1.2f) < .5f ? 1 : .2f; glow(m->x, m->y + 8.8f, m->z, 1.3f * k, m->free ? 0xff40ff80 : 0xffff3020); if (!m->free) glow(m->x, m->y + 1.4f, m->z, .5f + m->done, 0x6040c0ff); }
    if (g.pulse_t > 0) { const float k = 1 - g.pulse_t / .8f; const uint32_t c = 0x5080c0ff & 0xffffff; for (int i = 0; i < 48; i++) { const float a = (float)i * (2 * PI / 48), x = g.x + sinf(a) * k * 24, z = g.z + cosf(a) * k * 24; glow(x, fmaxf(ground(x, z), 0) + .6f, z, .9f, c | (uint32_t)(220 * (1 - k)) << 24); } }
}

/* -------------------------------------------------------------- tool */
APART void tool(void) {                                 /* the nailer in the hand; its own small space before the eye, so nothing cuts into it */
    static matrix_t m __attribute__((aligned(32))); memset(m, 0, sizeof m); const float sway = sinf(g.bob) * .012f, dip = fabsf(cosf(g.bob)) * .010f + (g.load > 0 ? sinf(g.load / 1.3f * PI) * .22f : 0), F2 = 430;
    m[0][0] = F2; m[2][0] = W / 2; m[1][1] = -F2; m[2][1] = H / 2; m[2][3] = 1; m[3][0] = F2 * (.24f + sway); m[3][1] = F2 * (.22f + dip); m[3][3] = -g.kick * .025f; mat_load(&m); lamp(g.yaw + PI);        /* z ahead */
    const int k = tools[g.tool].model; if (k >= 0 && k < nmodel) { mat_translate(0, 0, .85f);        /* models lie round their middle */ head(&h_model); model(k); return; }
    head(&h_metal); box(&(Box){ 0, 0, .75f, .05f, .055f, .26f }, .8f, 0, 0, 0xffd98a2b); box(&(Box){ 0, .01f, 1.1f, .018f, .018f, .14f }, 1, 0, 0, 0xff5a6066); box(&(Box){ 0, -.12f, .72f, .03f, .09f, .05f }, 1.1f, 0, 0, 0xff3c4246); box(&(Box){ 0, .075f, .7f, .014f, .02f, .10f }, .8f, 0, 0, 0xff3c4246); box(&(Box){ .075f, -.01f, .72f, .032f, .05f, .12f }, .9f, 0, 0, 0xff6c7a40);
}

/* ------------------------------------------------------------ letters */
static float depth;                                      /* later ones before earlier ones */
static int letter(const unsigned char **s) {             /* UTF-8, only what German needs */
    int c = *(*s)++; if (c == 0xc3 && **s) { static const uint8_t to[7] = { 0x84, 0x96, 0x9c, 0xa4, 0xb6, 0xbc, 0x9f }; const int d = *(*s)++; for (int i = 0; i < 7; i++) if (to[i] == d) return 95 + i; return 0; }
    return c >= 32 && c < 127 ? c - 32 : 0;
}
float text_width(float size, const char *s) { const unsigned char *p = (const unsigned char *)s; float w = 0; while (*p) w += (float)wide[letter(&p)] * size; return w; }
void text(float x, float y, float size, uint32_t colour, const char *s) {
    const float z = depth += .5f; head(&h_font); for (int pass = 0; pass < 2; pass++) { const uint32_t c = pass ? colour : (colour >> 24) * 3 / 4 << 24; float at = x + (pass ? 0 : 1.5f); const float top = y + (pass ? 0 : 1.5f); const unsigned char *p = (const unsigned char *)s;
        while (*p) { const int l = letter(&p); if (l) { const float u = (float)(l % 10 * 24) / 256, v = (float)(l / 10 * 23) / 256, k = 24.f / 256, q = 23.f / 256, e = 24 * size, h = 23 * size, d = z + (float)pass * .25f; V t[4] = { { 1, at, top, d, u, v, c }, { 1, at + e, top, d, u + k, v, c }, { 1, at + e, top + h, d, u + k, v + q, c }, { 1, at, top + h, d, u, v + q, c } }; quad(&t[0], &t[1], &t[2], &t[3]); } at += (float)wide[l] * size; } }
}
void slab(float x0, float y0, float x1, float y1, uint32_t top, uint32_t bottom) { const float d = depth += .5f; head(&h_slab); const V t[4] = { { 1, x0, y0, d, 0, 0, top }, { 1, x1, y0, d, 0, 0, top }, { 1, x1, y1, d, 0, 0, bottom }, { 1, x0, y1, d, 0, 0, bottom } }; quad(&t[0], &t[1], &t[2], &t[3]); }
/* a bow around the middle of the screen, thick in its own middle, thin at the ends: where a hit came from */
void bow(float dir, float r, float wide, float thick, uint32_t c) {
    const float d = depth += .5f; head(&h_slab); const int n = 10; const uint32_t c0 = c & 0xffffff;
    for (int i = 0; i < n; i++) { const float u = (float)i * 2 / n - 1, w = (float)(i + 1) * 2 / n - 1, a = dir + u * wide, b = dir + w * wide, p = r + thick * (1 - u * u), q = r + thick * (1 - w * w);
        const V t[4] = { { 1, 320 + sinf(a) * r, 240 - cosf(a) * r, d, 0, 0, c0 }, { 1, 320 + sinf(b) * r, 240 - cosf(b) * r, d, 0, 0, c0 }, { 1, 320 + sinf(b) * q, 240 - cosf(b) * q, d, 0, 0, c }, { 1, 320 + sinf(a) * p, 240 - cosf(a) * p, d, 0, 0, c } }; quad(&t[0], &t[1], &t[2], &t[3]); }
}
void letters_first(void) { depth = 10; }
void letters_from(float z) { depth = z; }
float letters_next(void) { return depth += .5f; }
void render_frame(void (*over)(void), int playing) {
    now = g.t; stat_tris = 0; depth = 10; camera(); find_plants(); pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY); sky(); lands(); things(); scenery(); solid_plants(); if (playing && g.state == G_PLAY) tool(); pvr_list_finish();
    pvr_list_begin(PVR_LIST_PT_POLY); leaves(); pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY); water(); lights(); over(); pvr_list_finish(); pvr_scene_finish();
}
