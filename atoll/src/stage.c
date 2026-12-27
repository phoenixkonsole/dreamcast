/* Atoll Nord: draws the demo mode: the land with its own colours, the scenery, jungle, people. (c) 2026 Pascal Papara, GPL v3 */
#include <stdlib.h>
#include <string.h>
#include "draw.h"
#include "demo.h"
#define SIDE 16
#define TILE 256.f
#define NTILE 100
#define MANY 27000                                       /* the chip's memory for one picture ends some way behind */
static pvr_poly_hdr_t *pics, h_tile[NTILE], h_detail; static pvr_ptr_t *pic_mem, tile_mem[NTILE]; static int npic, ntile, tiles; static int32_t tile_of[NTILE]; static uint8_t *pic_kind;
static uint8_t *shade; static float (*span)[2]; static int npiece; static float *fine; static float reach = 1;       /* fine: up to how many radii away a model is worth all its triangles */
static uint32_t day, haze, high; static float dayk[3]; static matrix_t place_ __attribute__((aligned(32)));

/* ------------------------------------------------------------- files */
static uint32_t vq_bytes(int side, int mips) { uint32_t n = 2048; if (!mips) return n + (uint32_t)(side * side / 4); for (int s = side; s >= 2; s >>= 1) n += (uint32_t)(s * s / 4); return n + 1; }
static void header(pvr_poly_hdr_t *h, pvr_list_t list, int format, int side, pvr_ptr_t mem, int mips, int clamp) {
    pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, list, format | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE, side, side, mem, PVR_FILTER_BILINEAR); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_TABLE; c.gen.shading = PVR_SHADE_GOURAUD;
    c.txr.mipmap = mips ? PVR_MIPMAP_ENABLE : PVR_MIPMAP_DISABLE; c.txr.env = list == PVR_LIST_PT_POLY ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; if (clamp) c.txr.uv_clamp = PVR_UVCLAMP_UV; pvr_poly_compile(h, &c);
}
static void drop(void) { for (int i = 0; i < npic; i++) if (pic_mem && pic_mem[i]) pvr_mem_free(pic_mem[i]); for (int i = 0; i < ntile; i++) if (tile_mem[i]) pvr_mem_free(tile_mem[i]); free(pics); free(pic_mem); free(pic_kind); pics = NULL; pic_mem = NULL; pic_kind = NULL; npic = ntile = 0; memset(tile_mem, 0, sizeof tile_mem); }
int stage_pictures(const uint8_t *b, uint32_t size) {
    typedef struct { uint16_t side; uint8_t alpha, mips; uint32_t at; uint8_t mean[4]; } Rec; drop(); if (size < 8 || memcmp(b, "DTX1", 4)) return -1; const uint32_t n = *(const uint32_t *)(b + 4); if (n > 2000 || size < 8 + n * sizeof(Rec)) return -1;
    const Rec *r = (const Rec *)(b + 8); pics = memalign(32, (n + 1) * sizeof *pics); pic_mem = calloc(n + 1, sizeof *pic_mem); pic_kind = calloc(n + 1, 1); if (!pics || !pic_mem || !pic_kind) return -1; npic = (int)n;
    for (uint32_t i = 0; i < n; i++) {
        const int side = r[i].side; if (side < 8 || side > 1024 || side & (side - 1)) return -1; const uint32_t bytes = vq_bytes(side, r[i].mips) + 31 & ~31u; if (r[i].at & 31 || r[i].at > size || size - r[i].at < bytes) return -1;
        pic_mem[i] = pvr_mem_malloc(bytes); if (!pic_mem[i]) { printf("AN picture %d of %d: no room\n", (int)i, (int)n); return -1; }
        pvr_txr_load(b + r[i].at, pic_mem[i], bytes); pic_kind[i] = r[i].alpha; header(&pics[i], r[i].alpha ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY, r[i].alpha ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565, side, pic_mem[i], r[i].mips, 0);
    }
    return 0;
}
int stage_colours(const uint8_t *b, uint32_t size) {
    if (size < 8 || memcmp(b, "DLC1", 4)) return -1; const uint32_t n = *(const uint32_t *)(b + 4); if (n < 1 || n * n > NTILE || size < 8 + 4 * n * n) return -1; tiles = (int)n; memcpy(tile_of, b + 8, 4 * n * n); int most = 0; for (uint32_t i = 0; i < n * n; i++) if (tile_of[i] >= most) most = tile_of[i] + 1;
    const uint32_t at = 8 + 4 * n * n + 31 & ~31u, bytes = vq_bytes(256, 0); if (most > NTILE || size < at + bytes * (uint32_t)most) return -1;
    for (int i = 0; i < most; i++) { tile_mem[i] = pvr_mem_malloc(bytes); if (!tile_mem[i]) { printf("AN land picture %d of %d: no room\n", i, most); return -1; } ntile = i + 1; pvr_txr_load(b + at + bytes * (uint32_t)i, tile_mem[i], bytes); header(&h_tile[i], PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565, 256, tile_mem[i], 0, 1); }
    printf("AN room for pictures left: %d KB\n", (int)(pvr_mem_available() >> 10)); return 0;
}
void stage_end(void) { drop(); free(shade); free(span); free(fine); shade = NULL; span = NULL; fine = NULL; FAR = 900; F = 400; pvr_fog_table_color(1, .725f, .827f, .886f); pvr_fog_table_linear(120, FAR); pvr_set_bg_color(.17f, .44f, .55f); }
int stage_begin(void) {
    const int n = land.row, m = (int)land.h.n / SIDE; free(shade); free(span); free(fine); shade = malloc((size_t)(n * n)); span = malloc((size_t)(m * m) * sizeof *span); fine = malloc((size_t)(d.nmodel + 1) * sizeof *fine); if (!shade || !span || !fine) return -1; npiece = m; const float s = land.h.scale;
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) { const uint16_t *p = land.height + j * n + i; const float a = (float)(p[i ? -1 : 0] - p[i < n - 1 ? 1 : 0]) * s, b = (float)(p[j ? -n : 0] - p[j < n - 1 ? n : 0]) * s, c = 2 * land.h.cell, q = frsqrt(a * a + b * b + c * c); shade[j * n + i] = (uint8_t)(150 + 105 * clampf((a * .45f + c * .72f + b * .53f) * q, 0, 1)); }
    for (int j = 0; j < m; j++) for (int i = 0; i < m; i++) { int lo = 65535, hi = 0; for (int y = 0; y <= SIDE; y++) { const uint16_t *p = land.height + (j * SIDE + y) * n + i * SIDE; for (int x = 0; x <= SIDE; x++) { if (p[x] < lo) lo = p[x]; if (p[x] > hi) hi = p[x]; } } span[j * m + i][0] = (float)lo * s + land.h.low; span[j * m + i][1] = (float)hi * s + land.h.low; }
    for (int k = 0; k < d.nmodel; k++) { const Mesh *q = demo_mesh(k); const MeshGroup *e = (const MeshGroup *)((const MeshVertex *)(q + 1) + q->nv); int all = 0; for (int i = 0; i < q->ng; i++) all += e[i].many - 2; fine[k] = q->nfar ? 1.2f + 110 / sqrtf((float)(all > 1 ? all : 1)) : 1e6f;
        for (int i = 0; i < q->ng + q->nfar; i++) if (e[i].picture != 65535 && e[i].picture >= npic) return -1; }
    for (int k = 0; k < d.nkind; k++) if (d.kinds[k].picture >= npic) return -1;
    make_header(&h_detail, PVR_LIST_TR_POLY, T_GROUND, SMOOTH | TIMES); return 0;
}

/* ------------------------------------------------------ time of the day */
#ifdef TOUR
static const uint8_t *orig; static void check(void) { if (!orig) return; int bad = 0; for (int i = 0; i < npic; i++) { const uint32_t *e = (const uint32_t *)(orig + 8 + 12 * i); const int n = (int)(vq_bytes(*(const uint16_t *)e, 1)) & ~3; const uint32_t *a = (const uint32_t *)(orig + e[1]); const volatile uint32_t *b = (const volatile uint32_t *)((uintptr_t)pic_mem[i] ); for (int k = 0; k < n / 4; k += 7) if (a[k] != b[k]) { if (bad++ < 12) printf("AN broken picture %d at %p word %d: %08lx %08lx\n", i, pic_mem[i], k, (unsigned long)a[k], (unsigned long)b[k]); break; } } printf("AN %d broken\n", bad); }
void stage_keep(const uint8_t *b) { orig = b; }
#endif
static void daylight(void) {
    static const float at[8][10] = {                     /* hour, light, haze, high up */
        { 0, .42f, .48f, .72f, .10f, .15f, .27f, .03f, .06f, .16f }, { 4.8f, .60f, .64f, .80f, .28f, .34f, .48f, .09f, .16f, .34f }, { 5.7f, .92f, .84f, .80f, .80f, .62f, .52f, .24f, .34f, .56f }, { 7.5f, 1, .96f, .88f, .80f, .84f, .86f, .22f, .44f, .70f },
        { 16.5f, 1.02f, .99f, .92f, .75f, .84f, .90f, .17f, .40f, .67f }, { 18.8f, .95f, .72f, .52f, .92f, .60f, .38f, .25f, .30f, .50f }, { 20.5f, .45f, .48f, .70f, .16f, .20f, .33f, .05f, .08f, .20f }, { 24, .42f, .48f, .72f, .10f, .15f, .27f, .03f, .06f, .16f } };
    int k = 0; while (k < 6 && d.clock >= at[k + 1][0]) k++; const float t = clampf((d.clock - at[k][0]) / (at[k + 1][0] - at[k][0]), 0, 1); float v[9]; for (int i = 0; i < 9; i++) v[i] = at[k][i + 1] + (at[k + 1][i + 1] - at[k][i + 1]) * t;
#define RGB(p) (0xff000000 | (uint32_t)(clampf((p)[0], 0, 1) * 255) << 16 | (uint32_t)(clampf((p)[1], 0, 1) * 255) << 8 | (uint32_t)(clampf((p)[2], 0, 1) * 255))
    for (int i = 0; i < 3; i++) dayk[i] = v[i];
    day = RGB(v); high = RGB(v + 6); const uint32_t h = RGB(v + 3); static float far; if (h != haze || far != FAR) { haze = h; far = FAR; pvr_fog_table_color(1, v[3], v[4], v[5]); pvr_fog_table_linear(150, FAR); }
    const float c = .55f; pvr_set_bg_color(v[3] * c, v[4] * c, v[5] * c);
}
static inline uint32_t dim(uint32_t c, uint32_t l) { return 0xff000000 | ((c & 0xff00ff) * l >> 8 & 0xff00ff) | ((c & 0xff00) * l >> 8 & 0xff00); }
static uint32_t times(uint32_t a, uint32_t b) { return 0xff000000 | (a >> 16 & 255) * (b >> 16 & 255) / 255 << 16 | (a >> 8 & 255) * (b >> 8 & 255) / 255 << 8 | (a & 255) * (b & 255) / 255; }
APART void sky(void) {
    head(&h_sky); static const float up[5] = { -.12f, .04f, .16f, .5f, 1.4f }; uint32_t c[5]; for (int i = 0; i < 5; i++) c[i] = mix(haze, high, clampf((up[i] - .03f) * 1.6f, 0, 1));
    mat_load(&view); static V t[5][13]; const float far = 12; for (int j = 0; j < 5; j++) for (int i = 0; i < 13; i++) { const float a = (float)i * PI / 6; project(cam[0] + sinf(a) * far, cam[1] + up[j] * far, cam[2] + cosf(a) * far, &t[j][i]); t[j][i].c = c[j]; }
    for (int j = 0; j < 4; j++) for (int i = 0; i < 12; i++) quad(&t[j][i], &t[j][i + 1], &t[j + 1][i + 1], &t[j + 1][i]);
    V z[4]; for (int i = 0; i < 4; i++) { const float a = (float)i * PI / 2; project(cam[0] + sinf(a) * far * 1.5f, cam[1] + 1.4f * far, cam[2] + cosf(a) * far * 1.5f, &z[i]); z[i].c = c[4]; } quad(&z[0], &z[1], &z[2], &z[3]);
}

/* -------------------------------------------------------------- land */
APART void piece(int pi, int pj, int step, int whole, float per, float fade) {        /* per: metres that a picture covers; fade > 0: only the grain, up to there */
    static V t[SIDE + 3][SIDE + 3]; const int n = SIDE / step, row = land.row, i0 = pi * SIDE, j0 = pj * SIDE; const float cell = land.h.cell, s = land.h.scale, low = land.h.low, skirt = cell * (float)step * .35f, uv = cell / per; float bu = (float)i0 * uv, bv = (float)j0 * uv; bu -= floorf(bu); bv -= floorf(bv);
    const int from = fade > 0 ? 0 : -1; for (int j = from; j <= n - from; j++) {
        const int y = (j < 0 ? 0 : j > n ? n : j) * step, hang = j < 0 || j > n; const uint16_t *p = land.height + (j0 + y) * row + i0; const uint8_t *q = shade + (j0 + y) * row + i0; V *o = &t[j + 1][from + 1]; const float z = (float)(j0 + y) * cell, v = bv + (float)y * uv;
        for (int i = from; i <= n - from; i++, o++) { const int x = (i < 0 ? 0 : i > n ? n : i) * step; const float h = (float)p[x] * s + low; project((float)(i0 + x) * cell, hang || i < 0 || i > n ? h - skirt : h, z, o); o->u = bu + (float)x * uv; o->v = v; if (fade > 0) { const float a = clampf((1 - o->w / fade) * 1.4f, 0, .85f); const uint32_t k = (uint32_t)(a * 255), l = (uint32_t)fminf(a * 330, 255); o->c = k << 24 | l << 16 | l << 8 | l; if (o->z != 0) o->z *= 1.0004f; } else o->c = dim(day, q[x]); }
    }
    for (int j = from; j < n - from; j++) {
        const V *a = &t[j + 1][from + 1], *b = &t[j + 2][from + 1]; const int m = n - 2 * from;
        if (whole == 2) { for (int i = 0; i <= m; i++) { put(PVR_CMD_VERTEX, &a[i]); put(i == m ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &b[i]); } stat_tris += 2 * m; } else for (int i = 0; i < m; i++) { tri(&a[i], &b[i], &a[i + 1]); tri(&a[i + 1], &b[i], &b[i + 1]); }
    }
}
static int hidden(float x, float y, float z, float r) {  /* is there a hill before the top of it? */
    const float dx = x - cam[0], dy = y - cam[1], dz = z - cam[2], l = fsqrt(dx * dx + dz * dz), end = 1 - (r + 6) / l; if (end < .1f) return 0; const float step = fmaxf(end * .11f, 8 / l); for (float t = step; t < end; t += step) if (ground(cam[0] + dx * t, cam[2] + dz * t) > cam[1] + dy * t + 1) return 1; return 0;
}
APART void lands(int grain) {
    mat_load(&view); const float size = land.h.cell * SIDE, most = grain ? 48 : FAR; const int far = (int)(most / size) + 1, ci = (int)floorf(cam[0] / size), cj = (int)floorf(cam[2] / size), per = (int)(TILE / size); int last = -1; if (grain) head(&h_detail);
    for (int j = cj - far; j <= cj + far; j++) for (int i = ci - far; i <= ci + far; i++) {
        if (i < 0 || j < 0 || i >= npiece || j >= npiece) continue;
        const int t = tile_of[j / per * tiles + i / per]; if (t < 0 || t >= ntile) continue;
        const float *e = span[j * npiece + i], x = ((float)i + .5f) * size, z = ((float)j + .5f) * size, half = (e[1] - e[0]) * .5f; if (e[1] < -6) continue;
        const int in = seen(x, e[0] + half, z, fsqrt(size * size * .5f + half * half)); if (!in) continue;
        const float dx = x - cam[0], dz = z - cam[2], dist = fsqrt(dx * dx + dz * dz) - size * .7f, k = dist / land.h.cell * (400 / F) / fminf(reach + .2f, 1); if (grain) { if (dist < most && fabsf(cam[1] - e[1]) < 60) piece(i, j, 1, in, 7, 48); continue; }
        if (dist > 40 && hidden(x, e[1], z, size * .72f)) continue; if (t != last) head(&h_tile[last = t]); piece(i, j, k < 12 ? 1 : k < 28 ? 2 : k < 64 ? 4 : 8, in, TILE, 0);
    }
}

/* ------------------------------------------------------------ models */
#define NLATER 420
static int bare;                                         /* the picture alone, without the colour of the material */
static struct { const Mesh *m; float t[12]; uint8_t far, whole; uint32_t c; } later[NLATER]; static int nlater;
static void matrix(const float *m, const float *mid) { memset(place_, 0, sizeof place_); for (int c = 0; c < 4; c++) for (int r = 0; r < 3; r++) place_[c][r] = m[r * 4 + c]; for (int r = 0; r < 3; r++) place_[3][r] += m[r * 4] * mid[0] + m[r * 4 + 1] * mid[1] + m[r * 4 + 2] * mid[2]; place_[3][3] = 1; mat_load(&view); mat_apply(&place_); }
/* one half of a model: what is solid or its leaves, which belong into another list of the chip. Each group has corners of its own */
static void draw(const Mesh *m, const float *t, int far, int whole, int leaves, uint32_t colour) {
    static V o[4096]; const MeshVertex *v = (const MeshVertex *)(m + 1); const MeshGroup *e = (const MeshGroup *)(v + m->nv), *last = e + (far ? m->ng + m->nfar : m->ng); const uint16_t *s = (const uint16_t *)(e + m->ng + m->nfar); if (far) e += m->ng;
    int have = 0; float k = m->scale, a = 0, b = 0, c = 0; for (; e < last; e++) {
        if ((e->picture != 65535 && pic_kind[e->picture]) != leaves || e->how & G_UNSEEN || stat_tris > MANY) continue;
        const uint16_t *x = s + e->first, *end = x + e->many; int lo = m->nv, hi = -1; for (; x < end; x++) { const int q = *x & 0x7fff; if (q < lo) lo = q; if (q > hi) hi = q; } if (hi < lo || hi - lo >= 4096) continue;
        if (!have) { have = 1; matrix(t, m->mid); const float l = .87f / fsqrt(t[0] * t[0] + t[4] * t[4] + t[8] * t[8] + 1e-12f); a = (t[0] * .45f + t[4] * .72f + t[8] * .53f) * l; b = (t[1] * .45f + t[5] * .72f + t[9] * .53f) * l; c = (t[2] * .45f + t[6] * .72f + t[10] * .53f) * l; }       /* 110 of 127 */
        V *q = o; for (const MeshVertex *w = v + lo; w <= v + hi; w++, q++) { project((float)w->p[0] * k, (float)w->p[1] * k, (float)w->p[2] * k, q); q->u = (float)w->uv[0] * (1 / 256.f); q->v = (float)w->uv[1] * (1 / 256.f); const float l = (float)w->n[0] * a + (float)w->n[1] * b + (float)w->n[2] * c; q->c = (uint32_t)(int)(146 + (leaves ? fabsf(l) * .8f : l > 0 ? l : l * .35f)); }
        head(e->picture == 65535 ? &h_model : &pics[e->picture]); const uint32_t col = bare ? colour : times(e->colour, colour); x = s + e->first;
        if (whole) { for (; x < end; x++) { const V *p = &o[(*x & 0x7fff) - lo]; pvr_vertex_t *z = pvr_dr_target(); z->flags = *x & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; z->x = p->x; z->y = p->y; z->z = p->z; z->u = p->u; z->v = p->v; z->argb = dim(col, p->c); z->oargb = 0; pvr_dr_commit(z); } stat_tris += e->many; }
        else { V w[3]; int n = 0; for (; x < end; x++) { w[0] = w[1]; w[1] = w[2]; w[2] = o[(*x & 0x7fff) - lo]; w[2].c = dim(col, w[2].c); if (++n > 2) tri(&w[0], &w[1], &w[2]); if (*x & 0x8000) n = 0; } }
    }
}
static void model(const Mesh *m, const float *t, int far, int whole, uint32_t c) { draw(m, t, far, whole, 0, c); if (nlater < NLATER) { later[nlater].m = m; memcpy(later[nlater].t, t, 48); later[nlater].far = (uint8_t)far; later[nlater].whole = (uint8_t)whole; later[nlater].c = c; nlater++; } }
APART void scenery(void) {
    const float zoom = F / 400; for (int t = 0; t < d.nthing; t++) {
        const Thing *q = &d.things[t]; if (!(d.shown[t] & 1) || q->model < 0 || q->kind == C_MAN || q->kind == C_WRECK) continue; const Ball *b = &d.balls[t]; const float x = b->x - cam[0], y = b->y - cam[1], z = b->z - cam[2], ahead = x * D[0] + y * D[1] + z * D[2]; if (ahead < -b->r) continue;
        const float l = fsqrt(x * x + y * y + z * z) / zoom; if (l > (b->r * 70 + 12) * reach || (t == d.car && !d.film_eye)) continue; const int in = seen(b->x, b->y, b->z, b->r); if (!in || (l > 60 && hidden(b->x, b->y + b->r, b->z, b->r))) continue; model(demo_mesh(q->model), q->m, l > b->r * fine[q->model] * reach + 1, in == 2, day);
    }
}

/* ------------------------------------------------------------ plants */
typedef struct { const DemoPlant *p; float x, y, z, l; } Seen; static Seen near[1500]; static int nnear;
APART void find_plants(void) {
    static int late; late = stat_tris; (void)late; nnear = 0; const float most = 330 * reach, zoom = 400 / F; const int ci = (int)floorf(cam[0] / 64), cj = (int)floorf(cam[2] / 64), r = (int)(most / 64) + 1;
    for (int ring = 0; ring <= r; ring++) for (int j = cj - ring; j <= cj + ring; j++) for (int i = ci - ring; i <= ci + ring; i += j == cj - ring || j == cj + ring || !ring ? 1 : 2 * ring) {
        if (i < 0 || j < 0 || i > 39 || j > 39 || !seen(((float)i + .5f) * 64, cam[1], ((float)j + .5f) * 64, 46 + fabsf(cam[1] - ground(cam[0], cam[2])))) continue;
        if (ring > 1) { const float *e = span[j * npiece + i]; if (npiece == 40 && hidden(((float)i + .5f) * 64, e[1] + 22, ((float)j + .5f) * 64, 46)) continue; }
        for (uint32_t k = d.cells[j * 40 + i]; k < d.cells[j * 40 + i + 1]; k++) {
            const DemoPlant *p = &d.plants[k]; if (p->gone) continue; const PlantKind *q = &d.kinds[p->kind]; const float s = (float)p->size * (1 / 32.f), x = (float)p->x * (2560 / 65535.f), z = (float)p->z * (2560 / 65535.f), y = (float)p->y * (1 / 64.f), dx = x - cam[0], dy = y - cam[1], dz = z - cam[2]; const float l = fsqrt(dx * dx + dy * dy + dz * dz) * zoom, h = q->high * s;
            const float end = (q->flags & 2 ? 16 + h * 26 : 60 + h * 30) * reach; if (l > end || l > most || (l > end * .6f && k & 1)) continue; if (!seen(x, y + h * .5f, z, h * .5f + q->wide * s)) continue; if (nnear >= 1500) return; near[nnear++] = (Seen){ p, x, y, z, l }; }
    }
}
static int whole_plant(const Seen *n) { const PlantKind *q = &d.kinds[n->p->kind]; const float h = q->high * (float)n->p->size * (1 / 32.f); return q->model >= 0 && n->l < (q->flags & 1 ? 60 : q->flags & 2 ? 9 : 14 + h * 1.1f) * reach; }
APART void solid_plants(void) {
    for (int i = 0; i < nnear; i++) { const Seen *n = &near[i]; if (!whole_plant(n)) continue; const float s = (float)n->p->size * (1 / 32.f), a = (float)n->p->turn * (2 * PI / 256), c = cosf(a) * s, e = sinf(a) * s, m[12] = { c, 0, -e, n->x, 0, s, 0, n->y, e, 0, c, n->z }; const PlantKind *q = &d.kinds[n->p->kind]; const int in = seen(n->x, n->y + q->high * s * .5f, n->z, (q->high * .5f + q->wide) * s); model(demo_mesh(q->model), m, n->l > (q->flags & 1 ? q->wide * s * 1.4f * fine[q->model] + 1 : 12) * reach, in == 2, day); }
}
APART void leaves(void) {
    for (int i = 0; i < nlater; i++) draw(later[i].m, later[i].t, later[i].far, later[i].whole, 1, later[i].c);
    mat_load(&view); int last = -1; const uint32_t c = dim(day, 238); for (int k = 0; k < d.nkind; k++) for (int i = 0; i < nnear; i++) { const Seen *n = &near[i]; if (n->p->kind != k || whole_plant(n)) continue; const PlantKind *q = &d.kinds[k]; if (last != q->picture) head(&pics[last = q->picture]); const float s = (float)n->p->size * (1 / 32.f); card(n->x, n->y - .05f, n->z, q->wide * s * (n->p->turn & 1 ? -1 : 1), q->high * s, c); }
}

/* ------------------------------------------------------------ people */
static float bone[32][12];                               /* where each bone moves what hangs on it */
static void pose_at(int k, float t, float *q, float *p) { /* nb * 4, nb * 3 */
    const Move *m = &d.moves[k]; float f = t * m->rate; int a, b; if (m->circle) { f = fmodf(f, (float)m->many); if (f < 0) f += (float)m->many; a = (int)f; b = a + 1 < m->many ? a + 1 : 0; } else { f = clampf(f, 0, (float)(m->many - 1)); a = (int)f; b = a + 1 < m->many ? a + 1 : a; } f -= (float)a; if (a >= m->many) a = 0;
    const BonePose *x = d.poses + (m->first + a) * d.nbone, *y = d.poses + (m->first + b) * d.nbone;
    for (int i = 0; i < d.nbone; i++, x++, y++, q += 4, p += 3) { const float dot = (float)x->q[0] * y->q[0] + (float)x->q[1] * y->q[1] + (float)x->q[2] * y->q[2] + (float)x->q[3] * y->q[3], u = (1 - f) * (1 / 32767.f), v = (dot < 0 ? -f : f) * (1 / 32767.f); for (int c = 0; c < 4; c++) q[c] = (float)x->q[c] * u + (float)y->q[c] * v; for (int c = 0; c < 3; c++) p[c] = ((float)x->p[c] * (1 - f) + (float)y->p[c] * f) * (1 / 2048.f); }
}
static void pose(int k, float t, int old, float ot, float blend, const float *w) {    /* w: 3 by 4, the figure in the world */
    float q[32 * 4], p[32 * 3]; pose_at(k, t, q, p); if (blend > 0) { float Q[32 * 4], P[32 * 3]; pose_at(old, ot, Q, P); for (int i = 0; i < d.nbone; i++) { float *a = q + 4 * i, *b = Q + 4 * i; const float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], v = dot < 0 ? -blend : blend; for (int c = 0; c < 4; c++) a[c] = a[c] * (1 - blend) + b[c] * v; for (int c = 0; c < 3; c++) p[3 * i + c] = p[3 * i + c] * (1 - blend) + P[3 * i + c] * blend; } }
    for (int i = 0; i < d.nbone; i++) {
        const float *a = q + 4 * i, n = 2 / (a[0] * a[0] + a[1] * a[1] + a[2] * a[2] + a[3] * a[3] + 1e-9f), x = a[0], y = a[1], z = a[2], v = a[3], r[9] = { 1 - n * (y * y + z * z), n * (x * y - z * v), n * (x * z + y * v), n * (x * y + z * v), 1 - n * (x * x + z * z), n * (y * z - x * v), n * (x * z - y * v), n * (y * z + x * v), 1 - n * (x * x + y * y) }, *t_ = p + 3 * i;
        for (int j = 0; j < 3; j++) { const float *e = w + 4 * j; for (int c = 0; c < 3; c++) bone[i][4 * j + c] = e[0] * r[c] + e[1] * r[3 + c] + e[2] * r[6 + c]; bone[i][4 * j + 3] = e[0] * t_[0] + e[1] * t_[1] + e[2] * t_[2] + e[3]; } }
}
static void body(int k, int far, int whole, int leaf, uint32_t colour) {
    static V o[1200]; const BodyHead *h = (const BodyHead *)(d.figures + d.figure_at[k]); const BodyVertex *v = (const BodyVertex *)(h + 1); const MeshGroup *e = (const MeshGroup *)(v + h->nv); const uint16_t *s = (const uint16_t *)(e + h->ng + h->nfar); const int first = far ? h->ng : 0, last = far ? h->ng + h->nfar : h->ng;
    int lo = h->nv, hi = -1; for (int i = first; i < last; i++) if ((e[i].picture < npic && pic_kind[e[i].picture]) == leaf) for (int j = 0; j < e[i].many; j++) { const int q = s[e[i].first + j] & 0x7fff; if (q < lo) lo = q; if (q > hi) hi = q; } if (hi < lo || hi - lo >= 1200) return;
    float sun[32][3]; for (int i = 0; i < d.nbone; i++) for (int c = 0; c < 3; c++) sun[i][c] = (bone[i][c] * .45f + bone[i][4 + c] * .72f + bone[i][8 + c] * .53f) * .87f;
    mat_load(&view); for (int i = lo; i <= hi; i++) {
        const BodyVertex *q = &v[i]; const float x = (float)q->p[0] * (1 / 8192.f), y = (float)q->p[1] * (1 / 8192.f), z = (float)q->p[2] * (1 / 8192.f), a = (float)q->w * (1 / 255.f), b = 1 - a; const float *A = bone[q->b[0]], *n = sun[q->b[0]]; float p[3];
        if (b > .02f) { const float *B = bone[q->b[1]]; for (int c = 0; c < 3; c++) p[c] = (A[4 * c] * a + B[4 * c] * b) * x + (A[4 * c + 1] * a + B[4 * c + 1] * b) * y + (A[4 * c + 2] * a + B[4 * c + 2] * b) * z + A[4 * c + 3] * a + B[4 * c + 3] * b; } else for (int c = 0; c < 3; c++) p[c] = A[4 * c] * x + A[4 * c + 1] * y + A[4 * c + 2] * z + A[4 * c + 3];
        V *t = &o[i - lo]; project(p[0], p[1], p[2], t); t->u = (float)q->uv[0] * (1 / 256.f); t->v = (float)q->uv[1] * (1 / 256.f); const float l = (float)q->n[0] * n[0] + (float)q->n[1] * n[1] + (float)q->n[2] * n[2]; t->c = (uint32_t)(int)(146 + (l > 0 ? l : l * .4f)); }
    for (int i = first; i < last; i++) { if ((e[i].picture < npic && pic_kind[e[i].picture]) != leaf) continue; head(e[i].picture >= npic ? &h_model : &pics[e[i].picture]); const uint32_t c = times(e[i].colour, colour); V w[3]; int n = 0; for (int j = 0; j < e[i].many; j++) { const uint16_t x = s[e[i].first + j]; if (whole) { V p = o[(x & 0x7fff) - lo]; p.c = dim(c, p.c); put(x & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &p); stat_tris++; } else { w[0] = w[1]; w[1] = w[2]; w[2] = o[(x & 0x7fff) - lo]; w[2].c = dim(c, w[2].c); if (++n > 2) tri(&w[0], &w[1], &w[2]); if (x & 0x8000) n = 0; } } }
}
static void hold(int gun) {                              /* what he has in his hand */
    if (gun < 0 || gun > 3) return; const int k = tools[gun].model >> 16; if (k < 0 || k >= d.nmodel) return; const float *b = bone[d.nbone - 1], *r = d.weapon_rest; float m[12]; for (int j = 0; j < 3; j++) for (int c = 0; c < 4; c++) m[4 * j + c] = b[4 * j] * r[c] + b[4 * j + 1] * r[4 + c] + b[4 * j + 2] * r[8 + c] + (c == 3 ? b[4 * j + 3] : 0);
    const float dx = m[3] - cam[0], dy = m[7] - cam[1], dz = m[11] - cam[2], l = fsqrt(dx * dx + dy * dy + dz * dz); if (l > 90) return; model(demo_mesh(k), m, l > 16, l > 2.5f, day);
}
APART void people(int leaf) {
    for (int i = 0; i < d.nman; i++) {
        const Man *m = &men[i]; if (m->state == A_OFF || m->figure >= d.nfigure) continue; if (m->state == A_DEAD && m->t > 90) continue; const float dx = m->x - cam[0], dy = m->y - cam[1], dz = m->z - cam[2], l = fsqrt(dx * dx + dy * dy + dz * dz) * (400 / F); if (l > 260) continue; const int in = seen(m->x, m->y + .9f, m->z, 1.6f); if (!in) continue;
        const float s = sinf(m->yaw), c = cosf(m->yaw), w[12] = { c, 0, -s, m->x, 0, 1, 0, m->y, s, 0, c, m->z }; pose(m->anim, m->anim_t, m->old, m->old_t, m->blend > 0 ? m->blend / .22f : 0, w); body(m->figure, l > 17, in == 2, leaf, day); if (!leaf && m->state != A_DEAD) hold(m->gun); }
    for (int i = 0; i < d.nactor; i++) { const Actor *a = &d.actors[i]; const Thing *t = &d.things[a->thing]; if (!(d.shown[a->thing] & 1)) continue; const float dx = t->m[3] - cam[0], dy = t->m[7] - cam[1], dz = t->m[11] - cam[2], l = fsqrt(dx * dx + dy * dy + dz * dz) * (400 / F); if (l > 200 || (l > 17 && !seen(t->m[3], t->m[7], t->m[11], 14))) continue; pose(a->move, a->t, 0, 0, 0, t->m); body(t->model, l > 26, 0, leaf, day); }
}
APART void in_hand(void) {                              /* before the eye, in a small space of its own */
    const int k = tools[g.tool].model & 0xffff; if (k >= d.nmodel || d.car >= 0 || d.swim) return; const Mesh *q = demo_mesh(k); const float sway = sinf(g.bob) * .010f, dip = fabsf(cosf(g.bob)) * .008f + (g.load > 0 ? sinf(clampf(g.load / tools[g.tool].reload, 0, 1) * PI) * .28f : 0), z = d.zoom, x = .15f * (1 - z) + sway * (1 - z), y = -.17f - dip + z * .075f, w = -(q->mid[2] + .06f) - .34f + g.kick * .03f;
    nearest = .06f; static matrix_t keep; memcpy(keep, view, sizeof keep); const float f = 430; memset(view, 0, sizeof view); view[0][0] = f; view[1][1] = -f; view[2][0] = -W / 2; view[2][1] = -H / 2; view[2][3] = -1;
    const float m[12] = { 1, 0, 0, x - q->mid[0], 0, 1, 0, y - q->mid[1], 0, 0, 1, w }; bare = 1; draw(q, m, 0, 0, 0, d.cloaked ? dim(day, 120) : day); memcpy(view, keep, sizeof keep); nearest = .25f; bare = 0;
}

/* ----------------------------------------------------- water, effects */
APART void water(void) {
    static const float at[8] = { 3, 8, 18, 40, 90, 200, 450, 1100 }; static V t[17][17]; mat_load(&view); const float bx = floorf(cam[0] / 32) * 32, bz = floorf(cam[2] / 32) * 32, up = 1 + fmaxf(cam[1] - 20, 0) * .03f; const uint32_t shallow = times(0xff62c4c0, day), deep_ = times(0xff1f5a78, day);
    for (int j = 0; j < 17; j++) for (int i = 0; i < 17; i++) {
        const float x = cam[0] + (i < 8 ? -at[7 - i] : i > 8 ? at[i - 9] : 0) * up, z = cam[2] + (j < 8 ? -at[7 - j] : j > 8 ? at[j - 9] : 0) * up, dx = x - cam[0], dz = z - cam[2], l = fsqrt(dx * dx + dz * dz), y = l < 60 ? .04f * sinf(x * .7f + now * 1.7f) + .04f * sinf(z * .6f + now * 1.3f) : 0;
        V *v = &t[j][i]; project(x, y, z, v); v->u = (x - bx) * .0625f + now * .03f; v->v = (z - bz) * .0625f + now * .021f; const int off = x < 0 || z < 0 || x > land.size || z > land.size; const float deep = off ? 1 : clampf(-ground(x, z) * .16f, 0, 1), a = clampf(.40f + deep * .42f + l * .0035f, 0, .97f); v->c = (mix(shallow, deep_, deep) & 0xffffff) | (uint32_t)(a * 255) << 24;
    }
    head(&h_water); for (int j = 0; j < 16; j++) for (int i = 0; i < 16; i++) quad(&t[j][i], &t[j][i + 1], &t[j + 1][i + 1], &t[j + 1][i]);
}
APART void effects(void) {
    mat_load(&view); head(&h_soft); for (int pass = 0; pass < 2; pass++) {
        if (pass) head(&h_glow);
        for (int i = 0; i < NBIT; i++) {
            const Bit *b = &bits[i]; if (b->t >= b->len) continue; const int bright = b->kind == B_FIRE || b->kind == B_SPARK || b->kind == B_FLASH || b->kind == B_TRACE; if (bright != pass) continue; const float k = 1 - b->t / b->len; uint32_t a = (uint32_t)((float)(b->colour >> 24) * (b->kind == B_SMOKE ? fminf(k, b->t * 4 + .15f) : b->kind == B_CHIP ? 1 : k)), c = b->colour & 0xffffff; if (!pass) c = times(c, day) & 0xffffff;
            if (b->kind == B_TRACE) { V p, q; project(b->x, b->y, b->z, &p); project(b->x - b->vx * .012f, b->y - b->vy * .012f, b->z - b->vz * .012f, &q); if (p.z == 0 || q.z == 0) continue; float dx = q.y - p.y, dy = p.x - q.x; const float l = fsqrt(dx * dx + dy * dy) + .01f, w = fmaxf(b->size * F * p.z, .8f) / l; dx *= w; dy *= w; const uint32_t e = 0xd0000000 | c; V v[4] = { { 1, p.x - dx, p.y - dy, p.z, .5f, .1f, e }, { 1, p.x + dx, p.y + dy, p.z, .5f, .9f, e }, { 1, q.x + dx, q.y + dy, q.z, .5f, .9f, 0 }, { 1, q.x - dx, q.y - dy, q.z, .5f, .1f, 0 } }; quad(&v[0], &v[1], &v[2], &v[3]); }
            else glow(b->x, b->y, b->z, b->size, c | a << 24); } }
    for (int i = 0; i < NNADE; i++) if (nades[i].live) { glow(nades[i].x, nades[i].y, nades[i].z, .10f, 0xff405030); glow(nades[i].x, nades[i].y, nades[i].z, .3f, fmodf(nades[i].t, .5f) < .15f ? 0xffff4020 : 0x40ff4020); }
}

/* ------------------------------------------------------------- frame */
static void eye(void) {
    float s = d.shake; if (d.film_eye) {
        for (int k = 0; k < 3; k++) { cam[k] = d.eye[k]; D[k] = d.look[k]; U[k] = d.up[k]; } R[0] = D[1] * U[2] - D[2] * U[1]; R[1] = D[2] * U[0] - D[0] * U[2]; R[2] = D[0] * U[1] - D[1] * U[0]; const float w = d.fov > 5 && d.fov < 150 ? d.fov : 60; F = 240 / tanf(w * PI / 360); FAR = 1500; look(); return; }
    FAR = 1000; F = 400 * (1 + d.zoom * (tools[g.tool].automatic ? 1.3f : .5f)); const float p = g.pitch + g.kick * .008f + s * sinf(now * 47) * .1f, yaw = g.yaw + s * sinf(now * 39) * .08f, roll = g.state == G_LOST ? fminf(g.over, .7f) : sinf(g.bob) * .003f, sy = sinf(yaw), cy = cosf(yaw), sp = sinf(p), cp = cosf(p), sr = sinf(roll), cr = cosf(roll);
    cam[0] = g.x; cam[1] = g.y + g.eye + fabsf(sinf(g.bob)) * .05f; cam[2] = g.z; D[0] = sy * cp; D[1] = sp; D[2] = -cy * cp; const float r[3] = { cy, 0, sy }, u[3] = { -sy * sp, cp, cy * sp }; for (int k = 0; k < 3; k++) { R[k] = r[k] * cr + u[k] * sr; U[k] = u[k] * cr - r[k] * sr; }
    if (d.car >= 0) { const Thing *c = &d.things[d.car]; const float back = 7 + d.balls[d.car].r * .5f; float o[3] = { c->m[3], c->m[7] + 2.4f, c->m[11] }, v[3] = { -D[0], .16f - D[1] * .8f, -D[2] }; const float l = 1 / fsqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); for (int k = 0; k < 3; k++) v[k] *= l; float far = back; for (float a = 1; a < back; a += 1) if (ground(o[0] + v[0] * a, o[2] + v[2] * a) > o[1] + v[1] * a - .5f) { far = a; break; } for (int k = 0; k < 3; k++) cam[k] = o[k] + v[k] * far; }
    look();
}
void stage_frame(void (*over)(void)) {
    now = g.t; const int was = stat_tris; int c0, c1, c2, c3, c4, c5, c6; stat_tris = 0; nlater = 0; letters_first(); reach += was > 22000 ? -.08f : was > 15000 ? -.02f : was < 12500 ? .004f : 0; reach = clampf(reach, .4f, 1.2f); daylight(); eye(); const int car = d.car; if (car >= 0) d.car = -1;        /* seen from behind, so it is drawn */
    find_plants(); pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY); sky(); lands(0); c0 = stat_tris; scenery(); c1 = stat_tris; solid_plants(); c2 = stat_tris; people(0); c3 = stat_tris; d.car = car; if (!d.film_eye && g.state == G_PLAY) in_hand(); pvr_list_finish();
    pvr_list_begin(PVR_LIST_PT_POLY); leaves(); c4 = stat_tris; people(1); c5 = stat_tris; pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY); lands(1); water(); effects(); c6 = stat_tris;
#ifdef TOUR
    static int often; if (often == 0 || often == 400) check(); if (often++ % 60 == 0) printf("AN land %d scenery %d plants %d people %d leaves %d people %d water %d later %d reach %.2f\n", c0, c1 - c0, c2 - c1, c3 - c2, c4 - c3, c5 - c4, c6 - c5, nlater, (double)reach);
#else
    (void)c0; (void)c1; (void)c2; (void)c3; (void)c4; (void)c5; (void)c6;
#endif
    over(); pvr_list_finish(); pvr_scene_finish();
}
