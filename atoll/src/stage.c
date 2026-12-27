/* Atoll Nord: draws the demo mode: the land with its own colours, the scenery, jungle, people. (c) 2026 Pascal Papara, GPL v3 */
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "draw.h"
#include "demo.h"
#include "story.h"
#define WHITE 0xffffffffu
#define SIDE 16
#define TILE 256.f
#define NTILE 100
#define MANY 20500                                       /* the chip's memory for one picture ends some way behind */
static int many = MANY;                                  /* less where soldiers and effects need the room */
static pvr_poly_hdr_t *pics, h_tile[NTILE], h_soil[64], h_glint; static uint16_t bump_of[2001]; static const struct Soil *fx[16]; static pvr_ptr_t *pic_mem, tile_mem[NTILE]; static int npic, ntile, tiles; static int32_t tile_of[NTILE]; static uint8_t *pic_kind; static uint16_t pic_side[2001];
static uint8_t *shade; static float (*span)[2]; static int npiece; static float (*fine)[2]; static float reach = 1;       /* fine: up to how many radii away a model is worth all its triangles, or a third of them */
static uint32_t day, haze, high; static uint32_t lamp[32]; static float dayk[3]; static matrix_t place_ __attribute__((aligned(32)));

/* ------------------------------------------------------------- files */
enum { X_CLOUD1 = 1, X_CLOUD2, X_CLOUD3, X_FIRE, X_SMOKE, X_MUZZLE, X_FOAM, X_SUN, X_FLARE, X_SCOPE, X_GLASSES, X_BEAM, X_NOISE, X_BLAST, X_STONE }; static uint8_t *flag, *leafy, behind[1600]; static uint32_t *part_at; static uint16_t (*part)[2]; static float (*around)[4];     /* the corners of each group: first, last; leafy: 1 has something solid, 2 leaves */ static int fresh, turn;        /* what is near enough and not behind a hill; an eighth of it is looked at again in each picture */
static uint32_t vq_bytes(int side, int mips) { uint32_t n = 2048; if (!mips) return n + (uint32_t)(side * side / 4); for (int s = side; s >= 2; s >>= 1) n += (uint32_t)(s * s / 4); return n + 1; }
static void header(pvr_poly_hdr_t *h, pvr_list_t list, int format, int side, pvr_ptr_t mem, int mips, int clamp, int how) {       /* how: ADD, TIMES (twice the product, grey does nothing) */
    pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, list, format | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE, side, side, mem, PVR_FILTER_BILINEAR); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_TABLE; c.gen.shading = PVR_SHADE_GOURAUD;
    c.txr.mipmap = mips ? PVR_MIPMAP_ENABLE : PVR_MIPMAP_DISABLE; c.txr.env = list == PVR_LIST_PT_POLY ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; if (clamp) c.txr.uv_clamp = PVR_UVCLAMP_UV;
    if (list == PVR_LIST_TR_POLY) { c.gen.alpha = PVR_ALPHA_ENABLE; c.txr.env = PVR_TXRENV_MODULATEALPHA; c.blend.src = how & TIMES ? PVR_BLEND_DESTCOLOR : how & ADD ? PVR_BLEND_ONE : PVR_BLEND_SRCALPHA; c.blend.dst = how & TIMES ? PVR_BLEND_DESTCOLOR : how & ADD ? PVR_BLEND_ONE : PVR_BLEND_INVSRCALPHA; c.depth.write = PVR_DEPTHWRITE_DISABLE; if (how) c.gen.fog_type = PVR_FOG_DISABLE;      /* SHARP: far up, where no haze is */ if (how & TIMES) c.gen.specular = PVR_SPECULAR_ENABLE; }
    pvr_poly_compile(h, &c);
}
static void bump(pvr_poly_hdr_t *h, int side, pvr_ptr_t mem) {      /* what is already there gets as bright as its bumps say */
    pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_BUMP | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE, side, side, mem, PVR_FILTER_NONE); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.gen.shading = PVR_SHADE_GOURAUD; c.gen.specular = PVR_SPECULAR_ENABLE; c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = PVR_TXRENV_REPLACE; c.gen.alpha = PVR_ALPHA_ENABLE; c.blend.src = PVR_BLEND_ZERO; c.blend.dst = PVR_BLEND_SRCALPHA; c.depth.write = PVR_DEPTHWRITE_DISABLE; pvr_poly_compile(h, &c);
}
static void drop(void) { for (int i = 0; i < npic; i++) if (pic_mem && pic_mem[i]) pvr_mem_free(pic_mem[i]); for (int i = 0; i < ntile; i++) if (tile_mem[i]) pvr_mem_free(tile_mem[i]); free(pics); free(pic_mem); free(pic_kind); pics = NULL; pic_mem = NULL; pic_kind = NULL; npic = ntile = 0; memset(tile_mem, 0, sizeof tile_mem); }
int stage_pictures(const uint8_t *b, uint32_t size) {
    typedef struct { uint16_t side; uint8_t alpha, mips; uint32_t at; uint8_t mean[4]; } Rec; drop(); if (size < 8 || memcmp(b, "DTX1", 4)) return -1; const uint32_t n = *(const uint32_t *)(b + 4); if (n > 2000 || size < 8 + n * sizeof(Rec)) return -1;
    const Rec *r = (const Rec *)(b + 8); pics = memalign(32, (n + 1) * sizeof *pics); pic_mem = calloc(n + 1, sizeof *pic_mem); pic_kind = calloc(n + 1, 1); if (!pics || !pic_mem || !pic_kind) return -1; npic = (int)n;
    for (uint32_t i = 0; i < n; i++) {
        const int side = r[i].side; if (side < 8 || side > 1024 || side & (side - 1)) return -1; const uint32_t bytes = vq_bytes(side, r[i].mips) + 31 & ~31u; if (r[i].at & 31 || r[i].at > size || size - r[i].at < bytes) return -1;
        pic_mem[i] = pvr_mem_malloc(bytes); if (!pic_mem[i]) { printf("AN picture %d of %d: no room\n", (int)i, (int)n); return -1; }
        pvr_txr_load(b + r[i].at, pic_mem[i], bytes); pic_kind[i] = r[i].alpha; header(&pics[i], r[i].alpha ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY, r[i].alpha ? PVR_TXRFMT_ARGB4444 : PVR_TXRFMT_RGB565, side, pic_mem[i], r[i].mips, 0, 0); bump_of[i] = 0; pic_side[i] = (uint16_t)side;
    }
    return 0;
}
int stage_colours(const uint8_t *b, uint32_t size) {
    if (size < 8 || memcmp(b, "DLC1", 4)) return -1; const uint32_t n = *(const uint32_t *)(b + 4); if (n < 1 || n * n > NTILE || size < 8 + 4 * n * n) return -1; tiles = (int)n; memcpy(tile_of, b + 8, 4 * n * n); int most = 0; for (uint32_t i = 0; i < n * n; i++) if (tile_of[i] >= most) most = tile_of[i] + 1;
    const uint32_t at = 8 + 4 * n * n + 31 & ~31u, bytes = vq_bytes(256, 0); if (most > NTILE || size < at + bytes * (uint32_t)most) return -1;
    for (int i = 0; i < most; i++) { tile_mem[i] = pvr_mem_malloc(bytes); if (!tile_mem[i]) { printf("AN land picture %d of %d: no room\n", i, most); return -1; } ntile = i + 1; pvr_txr_load(b + at + bytes * (uint32_t)i, tile_mem[i], bytes); header(&h_tile[i], PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565, 256, tile_mem[i], 0, 1, 0); }
    printf("AN room for pictures left: %d KB\n", (int)(pvr_mem_available() >> 10)); return 0;
}
static pvr_ptr_t soft_mem; static pvr_poly_hdr_t h_first, h_more;       /* the whole picture once more, small: what makes it blurred */
#define SOFTW 256
#define SOFTH 192
typedef struct { float x, y, z, wide, high; uint8_t kind, turn, x_[2]; } Wood; static Wood *woods; static uint32_t wood_at[1601]; static void find_woods(void);
void stage_end(void) { drop(); free(woods); woods = NULL; free(flag); free(part); free(part_at); free(leafy); free(around); around = NULL; flag = leafy = NULL; part = NULL; part_at = NULL; PVR_SET(PVR_PT_ALPHA_REF, 0xff); free(shade); free(span); free(fine); shade = NULL; span = NULL; fine = NULL; if (soft_mem) pvr_mem_free(soft_mem); soft_mem = NULL; FAR = 900; F = 400; pvr_fog_table_color(1, .725f, .827f, .886f); pvr_fog_table_linear(120, FAR); pvr_set_bg_color(.17f, .44f, .55f); }
static int begun;
int stage_begin(void) {
    begun++;
    if (!soft_mem && (soft_mem = pvr_mem_malloc(SOFTW * SOFTH * 2))) { for (int i = 0; i < 2; i++) { pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, i ? PVR_LIST_TR_POLY : PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, 256, 256, soft_mem, PVR_FILTER_BILINEAR); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.gen.shading = PVR_SHADE_GOURAUD; c.txr.uv_clamp = PVR_UVCLAMP_UV; c.txr.env = i ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; if (i) { c.gen.alpha = PVR_ALPHA_ENABLE; c.depth.write = PVR_DEPTHWRITE_DISABLE; c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_INVSRCALPHA; } pvr_poly_compile(i ? &h_more : &h_first, &c); } } { extern void *sbrk(ptrdiff_t); struct mallinfo i = mallinfo(); printf("AN soft picture: %d, room left %d KB; memory left %d KB\n", soft_mem != NULL, (int)(pvr_mem_available() >> 10), (int)((0x8d000000 - 65536 - (uintptr_t)sbrk(0) + (uintptr_t)i.fordblks) >> 10)); }
    const int n = land.row, m = (int)land.h.n / SIDE; free(shade); free(span); free(fine); shade = malloc((size_t)(n * n)); span = malloc((size_t)(m * m) * sizeof *span); fine = malloc((size_t)(d.nmodel + 1) * sizeof *fine); if (!shade || !span || !fine) return -1; npiece = m; const float s = land.h.scale;
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) { const uint16_t *p = land.height + j * n + i; const float a = (float)(p[i ? -1 : 0] - p[i < n - 1 ? 1 : 0]) * s, b = (float)(p[j ? -n : 0] - p[j < n - 1 ? n : 0]) * s, c = 2 * land.h.cell, q = frsqrt(a * a + b * b + c * c); shade[j * n + i] = (uint8_t)(15.5f + 15.5f * clampf((a * .45f + c * .72f + b * .53f) * q, -1, 1)); }
    for (int j = 0; j < m; j++) for (int i = 0; i < m; i++) { int lo = 65535, hi = 0; for (int y = 0; y <= SIDE; y++) { const uint16_t *p = land.height + (j * SIDE + y) * n + i * SIDE; for (int x = 0; x <= SIDE; x++) { if (p[x] < lo) lo = p[x]; if (p[x] > hi) hi = p[x]; } } span[j * m + i][0] = (float)lo * s + land.h.low; span[j * m + i][1] = (float)hi * s + land.h.low; }
    for (int k = 0; k < d.nmodel; k++) { const Mesh *q = demo_mesh(k); const MeshGroup *e = (const MeshGroup *)((const MeshVertex *)(q + 1) + q->nv); int all = 0; for (int i = 0; i < q->ng; i++) all += e[i].many - 2; { int mid = 0; for (int i = q->ng; i < q->ng + q->nfar; i++) mid += e[i].many - 2; fine[k][0] = (1.2f + 105 / sqrtf((float)(all > 1 ? all : 1))) * q->radius + 1; fine[k][1] = q->nlow ? (1.2f + 105 / sqrtf((float)(mid > 1 ? mid : 1))) * q->radius + 3 : 1e6f; }
        for (int i = 0; i < q->ng + q->nfar + q->nlow; i++) if (e[i].picture != 65535 && e[i].picture >= npic) return -1; }
    for (int k = 0; k < d.nkind; k++) if (d.kinds[k].picture >= npic) return -1;
    { int all = 0; for (int k = 0; k < d.nmodel; k++) { const Mesh *q = demo_mesh(k); all += q->ng + q->nfar + q->nlow; } free(part); free(part_at); free(leafy); free(around); around = malloc((size_t)(all + 1) * 16); part = malloc((size_t)(all + 1) * 4); part_at = malloc((size_t)(d.nmodel + 1) * 4); leafy = calloc((size_t)d.nmodel + 1, 1); if (!part || !part_at || !leafy || !around) return -1; all = 0;
      for (int k = 0; k < d.nmodel; k++) { const Mesh *q = demo_mesh(k); const MeshGroup *e = (const MeshGroup *)((const MeshVertex *)(q + 1) + q->nv); const uint16_t *s_ = (const uint16_t *)(e + q->ng + q->nfar + q->nlow); part_at[k] = (uint32_t)all; for (int i = 0; i < q->ng + q->nfar + q->nlow; i++, all++) { int lo = q->nv, hi = -1; for (int j = 0; j < e[i].many; j++) { const int c = s_[e[i].first + j] & 0x7fff; if (c < lo) lo = c; if (c > hi) hi = c; } if (hi < lo || hi - lo >= 4096) { lo = 1; hi = 0; } part[all][0] = (uint16_t)lo; part[all][1] = (uint16_t)hi; { const MeshVertex *v = (const MeshVertex *)(q + 1); float a[3] = { 1e9f, 1e9f, 1e9f }, b[3] = { -1e9f, -1e9f, -1e9f }, l = 0; for (int j = lo; j <= hi; j++) for (int c = 0; c < 3; c++) { a[c] = fminf(a[c], v[j].p[c]); b[c] = fmaxf(b[c], v[j].p[c]); } for (int c = 0; c < 3; c++) { around[all][c] = ((a[c] + b[c]) * .5f) * q->scale + q->mid[c]; l += (b[c] - a[c]) * (b[c] - a[c]); } around[all][3] = lo > hi ? 0 : sqrtf(l) * .5f * q->scale; } if (!(e[i].how & G_UNSEEN)) leafy[k] |= e[i].picture != 65535 && pic_kind[e[i].picture] ? 2 : 1; } } }
    memset(fx, 0, sizeof fx); for (int k = 0; k < d.nsoil; k++) { const struct Soil *q = &d.soils[k]; if (q->picture >= npic) return -1; const int i = q->picture; if (q->kind == 100) { bump(&h_soil[k], pic_side[i], pic_mem[i]); if (q->per >= 0 && q->per < npic) bump_of[(int)q->per] = (uint16_t)(k + 1); continue; } header(&h_soil[k], PVR_LIST_TR_POLY, pic_kind[i] ? PVR_TXRFMT_ARGB4444 : PVR_TXRFMT_RGB565, pic_side[i], pic_mem[i], 1, q->kind && q->kind != X_FOAM && q->kind != X_NOISE, !q->kind || q->kind == X_FOAM ? TIMES : pic_kind[i] ? q->kind == X_SMOKE || q->kind == X_FIRE ? 0 : SHARP : ADD); if (q->kind && q->kind < 16) fx[q->kind] = q; if (q->kind == X_FOAM) header(&h_glint, PVR_LIST_TR_POLY, PVR_TXRFMT_RGB565, pic_side[i], pic_mem[i], 1, 0, ADD); }
    find_woods(); free(flag); flag = calloc((size_t)d.nthing + 1, 1); if (!flag) return -1; memset(behind, 0, sizeof behind); PVR_SET(PVR_PT_ALPHA_REF, 0x78); fresh = 1; return 0;
}

static uint32_t tints[64][32], tint_of[64];              /* the light times the colour of a material */
static uint32_t times(uint32_t a, uint32_t b);
static const uint32_t *tint(uint32_t c) { c |= 0xff000000; const int k = (int)((c ^ c >> 7 ^ c >> 13) & 63); if (tint_of[k] != c) { tint_of[k] = c; for (int i = 0; i < 32; i++) tints[k][i] = times(lamp[i], c); } return tints[k]; }

/* ------------------------------------------------------ time of the day */
static void daylight(void) {
    static const float at[8][10] = {                     /* hour, light, haze, high up */
        { 0, .42f, .48f, .72f, .10f, .15f, .27f, .03f, .06f, .16f }, { 4.8f, .60f, .64f, .80f, .28f, .34f, .48f, .09f, .16f, .34f }, { 5.7f, .92f, .84f, .80f, .80f, .62f, .52f, .24f, .34f, .56f }, { 7.5f, 1, .96f, .88f, .80f, .84f, .86f, .22f, .44f, .70f },
        { 16.5f, 1.02f, .99f, .92f, .75f, .84f, .90f, .17f, .40f, .67f }, { 18.8f, .95f, .72f, .52f, .92f, .60f, .38f, .25f, .30f, .50f }, { 20.5f, .45f, .48f, .70f, .16f, .20f, .33f, .05f, .08f, .20f }, { 24, .42f, .48f, .72f, .10f, .15f, .27f, .03f, .06f, .16f } };
    int k = 0; while (k < 6 && d.clock >= at[k + 1][0]) k++; const float t = clampf((d.clock - at[k][0]) / (at[k + 1][0] - at[k][0]), 0, 1); float v[9]; for (int i = 0; i < 9; i++) v[i] = at[k][i + 1] + (at[k + 1][i + 1] - at[k][i + 1]) * t;
#define RGB(p) (0xff000000 | (uint32_t)(clampf((p)[0], 0, 1) * 255) << 16 | (uint32_t)(clampf((p)[1], 0, 1) * 255) << 8 | (uint32_t)(clampf((p)[2], 0, 1) * 255))
    if (d.night && !d.film_eye) for (int i = 0; i < 9; i++) v[i] = fmaxf(v[i], i < 3 ? .8f : .3f); for (int i = 0; i < 3; i++) dayk[i] = v[i];
    day = RGB(v); high = RGB(v + 6); const uint32_t h = RGB(v + 3); static float far; if (h != haze || far != FAR) { haze = h; far = FAR; pvr_fog_table_color(1, v[3], v[4], v[5]); pvr_fog_table_linear(230, FAR); }
    for (int i = 0; i < 32; i++) {                       /* from the side away from the sun to the one towards it: blue of the sky, then the warm sun */
        const float s = (float)i * (2 / 31.f) - 1, sun = s > 0 ? s * .74f : 0, sky = .50f + .09f * (s + 1); float c[3]; for (int k = 0; k < 3; k++) c[k] = v[k] * sun * (k == 0 ? 1.06f : k == 2 ? .90f : 1) + (v[k] * .62f + (v[3 + k] * .6f + v[6 + k] * .4f) * .62f) * sky * (k == 2 ? 1.08f : 1); lamp[i] = RGB(c); }
    memset(tint_of, 0, sizeof tint_of);
    const float c = .55f; pvr_set_bg_color(v[3] * c, v[4] * c, v[5] * c);
}
static inline uint32_t dim(uint32_t c, uint32_t l) { return 0xff000000 | ((c & 0xff00ff) * l >> 8 & 0xff00ff) | ((c & 0xff00) * l >> 8 & 0xff00); }
static uint32_t times(uint32_t a, uint32_t b) { return 0xff000000 | (a >> 16 & 255) * (b >> 16 & 255) / 255 << 16 | (a >> 8 & 255) * (b >> 8 & 255) / 255 << 8 | (a & 255) * (b & 255) / 255; }
APART void sky(void) {
    head(&h_sky); static const float up[5] = { -.12f, .04f, .16f, .5f, 1.4f }; uint32_t c[5]; for (int i = 0; i < 5; i++) c[i] = mix(haze, high, clampf((up[i] - .03f) * 1.6f, 0, 1));
    mat_load(&view); static V t[5][13]; const float far = 12; for (int j = 0; j < 5; j++) for (int i = 0; i < 13; i++) { const float a = (float)i * PI / 6; project(cam[0] + sinf(a) * far, cam[1] + up[j] * far, cam[2] + cosf(a) * far, &t[j][i]); t[j][i].c = c[j]; }
    for (int j = 0; j < 4; j++) for (int i = 0; i < 12; i++) quad(&t[j][i], &t[j][i + 1], &t[j + 1][i + 1], &t[j + 1][i]);
    V z; project(cam[0], cam[1] + 1.8f * far, cam[2], &z); z.c = c[4]; for (int i = 0; i < 12; i += 2) quad(&z, &t[4][i], &t[4][i + 1], &t[4][i + 2]);
}

static void sprite(const float *p, const float *a, const float *b, float u, float v, float du, uint32_t c) {        /* p: middle, a and b: halves of its sides */
    static const float at[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } }; V t[4]; for (int i = 0; i < 4; i++) { project(p[0] + a[0] * at[i][0] + b[0] * at[i][1], p[1] + a[1] * at[i][0] + b[1] * at[i][1], p[2] + a[2] * at[i][0] + b[2] * at[i][1], &t[i]); t[i].u = u + (at[i][0] * .5f + .5f) * du; t[i].v = v + (.5f - at[i][1] * .5f) * du; t[i].c = c; } quad(&t[0], &t[1], &t[2], &t[3]);
}
static const float sunward[3] = { .45f, .72f, .53f };
APART void clouds(void) {
    static const float sky_[13][4] = { { .2f, .20f, .34f, 1 }, { .95f, .13f, .26f, 2 }, { 1.5f, .36f, .42f, 3 }, { 2.1f, .17f, .30f, 1 }, { 2.75f, .11f, .24f, 2 }, { 3.2f, .30f, .40f, 2 }, { 3.7f, .15f, .30f, 1 }, { 4.3f, .22f, .36f, 3 }, { 4.8f, .12f, .24f, 1 }, { 5.3f, .33f, .44f, 1 }, { 5.8f, .14f, .26f, 2 }, { .6f, .55f, .60f, 3 }, { 3.4f, .60f, .60f, 3 } };
    mat_load(&view); const float far = FAR * .97f; for (int i = 0; i < 13; i++) { const int k = (int)sky_[i][3]; if (!fx[k]) continue; const float a = sky_[i][0] + now * .0007f, e = sky_[i][1], w = sky_[i][2] * far, h = w * (k == 3 ? .55f : .42f), sa = sinf(a), ca = cosf(a), ce = cosf(e), se = sinf(e), dir[3] = { sa * ce, se, -ca * ce }; if (dir[0] * D[0] + dir[1] * D[1] + dir[2] * D[2] < .2f) continue;
        const float sun = clampf(dir[0] * sunward[0] + dir[1] * sunward[1] + dir[2] * sunward[2], 0, 1), p[3] = { cam[0] + dir[0] * far, cam[1] + dir[1] * far, cam[2] + dir[2] * far }, x[3] = { ca * w * .5f, 0, sa * w * .5f }, y[3] = { -sa * se * h * .5f, ce * h * .5f, ca * se * h * .5f }; const uint32_t c = mix(mix(haze, WHITE, .45f), RGB(dayk), .35f + sun * .5f); head(&h_soil[fx[k] - d.soils]); sprite(p, x, y, 0, 0, 1, (c & 0xffffff) | (e < .14f ? 0x90u : k == 3 ? 0x88u : 0xc8u) << 24); }
    if (fx[X_SUN] && dayk[0] > .5f) { float x[3], y[3], p[3]; const float ahead = sunward[0] * D[0] + sunward[1] * D[1] + sunward[2] * D[2]; if (ahead > .1f) { for (int pass = 0; pass < 2; pass++) { const float z = far * (pass ? .06f : .30f); for (int k = 0; k < 3; k++) { p[k] = cam[k] + sunward[k] * far; x[k] = R[k] * z; y[k] = U[k] * z; } head(&h_soil[fx[X_SUN] - d.soils]); sprite(p, x, y, 0, 0, 1, pass ? 0xffffffff : mix(0xff000000, RGB(dayk), .55f)); } } }
}

/* -------------------------------------------------------------- land */
APART void piece(int pi, int pj, int step, int whole, float per) {        /* per: metres that a picture covers */
    static V t[SIDE + 3][SIDE + 3]; const int n = SIDE / step, row = land.row, i0 = pi * SIDE, j0 = pj * SIDE; const float cell = land.h.cell, s = land.h.scale, low = land.h.low, skirt = cell * (float)step * .35f, uv = cell / per; float bu = (float)i0 * uv, bv = (float)j0 * uv; bu -= floorf(bu); bv -= floorf(bv);
    const int from = -1; for (int j = from; j <= n - from; j++) {
        const int y = (j < 0 ? 0 : j > n ? n : j) * step, hang = j < 0 || j > n; const uint16_t *p = land.height + (j0 + y) * row + i0; const uint8_t *q = shade + (j0 + y) * row + i0; V *o = &t[j + 1][from + 1]; const float z = (float)(j0 + y) * cell, v = bv + (float)y * uv;
        for (int i = from; i <= n - from; i++, o++) { const int x = (i < 0 ? 0 : i > n ? n : i) * step; const float h = (float)p[x] * s + low; project((float)(i0 + x) * cell, hang || i < 0 || i > n ? h - skirt : h, z, o); o->u = bu + (float)x * uv; o->v = v; o->c = lamp[q[x]]; }
    }
    for (int j = from; j < n - from; j++) {
        const V *a = &t[j + 1][from + 1], *b = &t[j + 2][from + 1]; const int m = n - 2 * from;
        if (whole == 2) { for (int i = 0; i <= m; i++) { put(PVR_CMD_VERTEX, &a[i]); put(i == m ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &b[i]); } stat_tris += 2 * m; } else for (int i = 0; i < m; i++) { tri(&a[i], &b[i], &a[i + 1]); tri(&a[i + 1], &b[i], &b[i + 1]); }
    }
}
static int hidden(float x, float y, float z, float r) {  /* is there a hill before the top of it? */
    const float dx = x - cam[0], dy = y - cam[1], dz = z - cam[2], l = fsqrt(dx * dx + dz * dz), end = 1 - (r + 6) / l; if (end < .1f) return 0; const float step = fmaxf(end * .11f, 8 / l); for (float t = step; t < end; t += step) if (ground(cam[0] + dx * t, cam[2] + dz * t) > cam[1] + dy * t + 1) return 1; return 0;
}
static int look_again(uint32_t k) { return fresh || (k & 7) == (uint32_t)turn; }
APART void lands(void) {
    mat_load(&view); const float size = land.h.cell * SIDE; const int far = (int)(FAR / size) + 1, ci = (int)floorf(cam[0] / size), cj = (int)floorf(cam[2] / size), per = (int)(TILE / size); int last = -1;
    for (int j = cj - far; j <= cj + far; j++) for (int i = ci - far; i <= ci + far; i++) {
        if (i < 0 || j < 0 || i >= npiece || j >= npiece) continue; const int k = j * npiece + i;
        const int t = tile_of[j / per * tiles + i / per]; if (t < 0 || t >= ntile) continue;
        const float *e = span[k], x = ((float)i + .5f) * size, z = ((float)j + .5f) * size, half = (e[1] - e[0]) * .5f; if (e[1] < -6) continue;
        const float dx = x - cam[0], dz = z - cam[2], dist = fsqrt(dx * dx + dz * dz) - size * .7f; if (k < 1600) { if (look_again((uint32_t)k)) behind[k] = (uint8_t)(dist > 40 && hidden(x, e[1], z, size * .72f)); if (behind[k]) continue; }
        const int in = seen(x, e[0] + half, z, fsqrt(size * size * .5f + half * half)); if (!in) continue; const float l = dist / land.h.cell * (400 / F) / fminf(reach + .2f, 1.1f);
        if (t != last) head(&h_tile[last = t]); piece(i, j, l < 11 ? 1 : l < 27 ? 2 : l < 60 ? 4 : 8, in, TILE);
    }
}
#define NEAR 44.f
static inline void put2(uint32_t flags, const V *t, float a) { pvr_vertex_t *o = pvr_dr_target(); o->flags = flags; o->x = t->x; o->y = t->y; o->z = t->z; o->u = t->u; o->v = t->v; const uint32_t k = (uint32_t)(a * 255), l = (255 - k) >> 1; o->argb = 0xff000000 | k * 0x10101; o->oargb = l * 0x10101; pvr_dr_commit(o); }
APART void grain(void) {                                 /* what the ground is made of, laid over its colours: grey changes nothing, so it can fade */
    if (!d.surface) return; mat_load(&view); static V t[26][26]; static float near_[26][26], up_[26][26]; static uint8_t what[26][26]; const float cell = land.h.cell; const int half = (int)(NEAR / cell) + 1, n = 2 * half, i0 = (int)floorf(cam[0] / cell) - half, j0 = (int)floorf(cam[2] / cell) - half; uint32_t have = 0; const float to = NEAR / clampf(400 / F, .5f, 1);
    for (int j = 0; j <= n; j++) for (int i = 0; i <= n; i++) {
        const int x = i0 + i, z = j0 + j; what[j][i] = 15; near_[j][i] = 0; if (x < 0 || z < 0 || x >= land.row || z >= land.row) continue; const float X = (float)x * cell, Z = (float)z * cell, dx = X - cam[0], dz = Z - cam[2], ahead = dx * D[0] + dz * D[2]; if (ahead < -9) continue;
        const int k = z * land.row + x; const float y = (float)land.height[k] * land.h.scale + land.h.low, dy = y - cam[1], l = fsqrt(dx * dx + dy * dy + dz * dz), f = clampf((1 - l / to) * 1.7f, 0, 1); V *o = &t[j][i]; project(X, y, Z, o); if (o->z != 0) o->z *= 1.0006f; o->u = X; o->v = Z; up_[j][i] = y; near_[j][i] = f; what[j][i] = d.surface[k >> 1] >> (k & 1) * 4 & 15; if (f > 0) have |= 1u << what[j][i];
    }
    static struct { uint8_t i, j, way, front; uint16_t soils; } todo[25 * 25]; int many = 0; for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        const V *a = &t[j][i], *b = &t[j + 1][i], *c = a + 1, *e = b + 1; const float all = near_[j][i] + near_[j + 1][i] + near_[j][i + 1] + near_[j + 1][i + 1]; if (all < .02f || (what[j][i] == 15 && near_[j][i] == 0) || (what[j + 1][i] == 15 && near_[j + 1][i] == 0) || (what[j][i + 1] == 15 && near_[j][i + 1] == 0) || (what[j + 1][i + 1] == 15 && near_[j + 1][i + 1] == 0)) continue;
        const int front = (a->z != 0) + (b->z != 0) + (c->z != 0) + (e->z != 0); if (!front) continue; if (front == 4 && ((a->x < 0 && b->x < 0 && c->x < 0 && e->x < 0) || (a->x > W && b->x > W && c->x > W && e->x > W) || (a->y > H && b->y > H && c->y > H && e->y > H))) continue;
        const float sx = fabsf(up_[j][i] - up_[j][i + 1]), sz = fabsf(up_[j][i] - up_[j + 1][i]); todo[many].i = (uint8_t)i; todo[many].j = (uint8_t)j; todo[many].front = (uint8_t)front; todo[many].way = sx > cell * .9f && sx > sz ? 1 : sz > cell * .9f ? 2 : 0; todo[many++].soils = (uint16_t)(1u << what[j][i] | 1u << what[j + 1][i] | 1u << what[j][i + 1] | 1u << what[j + 1][i + 1]); }
    for (int s = 0; s < d.nsoil && !d.soils[s].kind; s++) {
        if (!(have >> s & 1)) continue; head(&h_soil[s]); const float per = 1 / d.soils[s].per, bu = floorf(cam[0] * per), bv = floorf(cam[2] * per), by = floorf(cam[1] * per);
        for (int r_ = 0; r_ < many; r_++) { if (!(todo[r_].soils >> s & 1)) continue; const int i = todo[r_].i, j = todo[r_].j, front = todo[r_].front, way = todo[r_].way; {
            const int at[4][2] = { { j, i }, { j + 1, i }, { j, i + 1 }, { j + 1, i + 1 } }; float w[4]; V v[4]; for (int k = 0; k < 4; k++) { const int J = at[k][0], I = at[k][1]; w[k] = what[J][I] == s ? near_[J][I] : 0; v[k] = t[J][I]; const float y = up_[J][I] * per - by; v[k].u = way == 1 ? v[k].v * per - bv : v[k].u * per - bu; v[k].v = way ? y : t[J][I].v * per - bv; }        /* steep: seen from the side, else it would be drawn out */
            if (front == 4) { put2(PVR_CMD_VERTEX, &v[0], w[0]); put2(PVR_CMD_VERTEX, &v[1], w[1]); put2(PVR_CMD_VERTEX, &v[2], w[2]); put2(PVR_CMD_VERTEX_EOL, &v[3], w[3]); stat_tris += 2; }
            else for (int h = 0; h < 2; h++) { const int c[3] = { h, h ? 3 : 1, 2 - 0 * h }; V in[3] = { v[c[0]], v[c[1]], v[c[2]] }, o[4]; const float W3[3] = { w[c[0]], w[c[1]], w[c[2]] }; float wo[4]; int m = 0;        /* cut at the eye */
                for (int k = 0; k < 3; k++) { const int e = (k + 1) % 3; const V *a = &in[k], *b = &in[e]; if (a->z != 0) { o[m] = *a; wo[m++] = W3[k]; } if ((a->z != 0) != (b->z != 0)) { const float f = (NEARZ - a->w) / (b->w - a->w); const float ax = a->z != 0 ? a->x * a->w : a->x, ay = a->z != 0 ? a->y * a->w : a->y, bx = b->z != 0 ? b->x * b->w : b->x, by = b->z != 0 ? b->y * b->w : b->y; V *q_ = &o[m]; q_->w = NEARZ; q_->z = 1.0006f / NEARZ; q_->x = (ax + (bx - ax) * f) / NEARZ; q_->y = (ay + (by - ay) * f) / NEARZ; q_->u = a->u + (b->u - a->u) * f; q_->v = a->v + (b->v - a->v) * f; wo[m++] = W3[k] + (W3[e] - W3[k]) * f; } }
                if (m == 3) { put2(PVR_CMD_VERTEX, &o[0], wo[0]); put2(PVR_CMD_VERTEX, &o[1], wo[1]); put2(PVR_CMD_VERTEX_EOL, &o[2], wo[2]); } else if (m == 4) { put2(PVR_CMD_VERTEX, &o[0], wo[0]); put2(PVR_CMD_VERTEX, &o[1], wo[1]); put2(PVR_CMD_VERTEX, &o[3], wo[3]); put2(PVR_CMD_VERTEX_EOL, &o[2], wo[2]); } stat_tris += 2; }
        } }
    }
}

/* ------------------------------------------------------------ models */
#define NLATER 420
static int own = -1, bare;                                         /* the picture alone, without the colour of the material */
static struct { float t[12]; uint16_t m; uint8_t far, whole; uint32_t c; } later[NLATER]; static int nlater;
static void matrix(const float *m, const float *mid, float k) { memset(place_, 0, sizeof place_); for (int c = 0; c < 4; c++) for (int r = 0; r < 3; r++) place_[c][r] = m[r * 4 + c]; for (int r = 0; r < 3; r++) place_[3][r] += m[r * 4] * mid[0] + m[r * 4 + 1] * mid[1] + m[r * 4 + 2] * mid[2]; for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) place_[c][r] *= k; place_[3][3] = 1; mat_load(&view); mat_apply(&place_); }
/* one half of a model: what is solid or its leaves, which belong into another list of the chip. Each group has corners of its own */
static void draw(int which, const float *t, int far, int whole, int leaves, uint32_t colour) {
    static V o[4096]; const float big = fsqrt(fmaxf(t[0] * t[0] + t[4] * t[4] + t[8] * t[8], fmaxf(t[1] * t[1] + t[5] * t[5] + t[9] * t[9], t[2] * t[2] + t[6] * t[6] + t[10] * t[10]))); if (!(leafy[which] >> leaves & 1)) return; const Mesh *m = demo_mesh(which); const uint16_t (*span_)[2] = (const uint16_t (*)[2])part + part_at[which] + (far ? far > 1 ? m->ng + m->nfar : m->ng : 0); const MeshVertex *v = (const MeshVertex *)(m + 1); const MeshGroup *e = (const MeshGroup *)(v + m->nv), *last; const uint16_t *s = (const uint16_t *)(e + m->ng + m->nfar + m->nlow); if (far) e += far > 1 ? m->ng + m->nfar : m->ng; last = e + (far > 1 ? m->nlow : far ? m->nfar : m->ng); if (far > 1 && !m->nlow) return;
    int have = 0; float a = 0, b = 0, c = 0; for (; e < last; e++, span_++) {
        if ((e->picture != 65535 && pic_kind[e->picture]) != leaves || e->how & G_UNSEEN || (stat_tris > many && own < 0)) continue;
        const uint16_t *x = s + e->first, *end = x + e->many; const int lo = (*span_)[0], hi = (*span_)[1]; if (hi < lo) continue;
        int all = whole; if (!whole && which != own) { const float *c_ = around[span_ - (const uint16_t (*)[2])part]; const float X = t[0] * c_[0] + t[1] * c_[1] + t[2] * c_[2] + t[3], Y = t[4] * c_[0] + t[5] * c_[1] + t[6] * c_[2] + t[7], Z = t[8] * c_[0] + t[9] * c_[1] + t[10] * c_[2] + t[11]; all = seen(X, Y, Z, c_[3] * big); if (!all) continue; all = all == 2; }
        if (!have) { have = 1; matrix(t, m->mid, m->scale); const float l = .122f / fsqrt(t[0] * t[0] + t[4] * t[4] + t[8] * t[8] + 1e-12f); a = (t[0] * .45f + t[4] * .72f + t[8] * .53f) * l; b = (t[1] * .45f + t[5] * .72f + t[9] * .53f) * l; c = (t[2] * .45f + t[6] * .72f + t[10] * .53f) * l; }       /* 15.5 of 127 */
        int cut = 0; V *q = o; for (const MeshVertex *w = v + lo; w <= v + hi; w++, q++) { __builtin_prefetch(w + 4); project((float)w->p[0], (float)w->p[1], (float)w->p[2], q); cut |= q->z == 0; q->u = (float)w->uv[0] * (1 / 256.f); q->v = (float)w->uv[1] * (1 / 256.f); const float l = (float)w->n[0] * a + (float)w->n[1] * b + (float)w->n[2] * c; q->c = (uint32_t)(int)(own >= 0 && e->picture < npic && bump_of[e->picture] ? 30 : leaves ? 17.5f + fabsf(l) * .8f : 15.5f + l) & 31; }
        head(e->picture == 65535 ? &h_model : &pics[e->picture]); const uint32_t *col = tint(bare ? colour : times(e->colour, colour)); x = s + e->first;
        if (all || !cut) { for (; x < end; x++) { const V *p = &o[(*x & 0x7fff) - lo]; pvr_vertex_t *z = pvr_dr_target(); z->flags = *x & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; z->x = p->x; z->y = p->y; z->z = p->z; z->u = p->u; z->v = p->v; z->argb = col[p->c]; z->oargb = 0; pvr_dr_commit(z); } stat_tris += e->many; }
        else { V w[3]; int n = 0; for (; x < end; x++) { w[0] = w[1]; w[1] = w[2]; w[2] = o[(*x & 0x7fff) - lo]; w[2].c = col[w[2].c]; if (++n > 2) tri(&w[0], &w[1], &w[2]); if (*x & 0x8000) n = 0; } }
    }
}
#ifdef TOUR
static uint16_t cost[700][3];
#endif
static int mine = -1;                                     /* what the player drives: always with all its triangles */
static int level_of(int k, float l, float size) { l /= reach * size; return l < fine[k][0] ? 0 : l < fine[k][1] ? 1 : 2; }
static void model(int m, const float *t, int far, int whole, uint32_t c) {
#ifdef TOUR
    const int was = stat_tris; draw(m, t, far, whole, 0, c); if (m < 700) { cost[m][0] += (uint16_t)(stat_tris - was); cost[m][far ? 2 : 1]++; }
#else
    draw(m, t, far, whole, 0, c);
#endif
    if (nlater < NLATER && leafy[m] & 2) { later[nlater].m = (uint16_t)m; memcpy(later[nlater].t, t, 48); later[nlater].far = (uint8_t)far; later[nlater].whole = (uint8_t)whole; later[nlater].c = c; nlater++; } }
APART void scenery(void) {
    const float zoom = F / 400; for (int t = 0; t < d.nthing; t++) {
        const int again = look_again((uint32_t)t) || d.shown[t] & 2; if (!again && !flag[t]) continue; const Ball *b = &d.balls[t]; const float x = b->x - cam[0], y = b->y - cam[1], z = b->z - cam[2];
        if (again) { const Thing *q = &d.things[t]; flag[t] = 0; if (!(d.shown[t] & 1) || q->model < 0 || q->kind == C_MAN || q->kind == C_WRECK || q->kind == C_ANIMAL) continue; const float l = fsqrt(x * x + y * y + z * z), e = (b->r * 95 + 16) * fmaxf(reach, .42f) * zoom; if (l > e + 5 || (l > 60 && hidden(b->x, b->y + b->r, b->z, b->r))) continue; flag[t] = 1; }
        const float ahead = x * D[0] + y * D[1] + z * D[2]; if (ahead < -b->r || !(d.shown[t] & 1) || (t == d.car && !d.film_eye)) continue; const int in = seen(b->x, b->y, b->z, b->r); if (!in) continue;
        const Thing *q = &d.things[t]; const float l_ = fsqrt(x * x + y * y + z * z), l = l_ / zoom, end = (b->r * 95 + 16) * fmaxf(reach, .42f) * zoom, up = fminf((end - l_) / (end * .12f), 1); if (up < .05f) continue; float small_[12]; const float *at = q->m; if (up < 1) { memcpy(small_, q->m, sizeof small_); for (int j = 0; j < 3; j++) for (int c = 0; c < 3; c++) small_[4 * j + c] *= up; at = small_; }        /* it does not appear at once */
        model(q->model, at, t == mine ? 0 : level_of(q->model, l, b->r / fmaxf(demo_mesh(q->model)->radius, .01f)), in == 2, WHITE);
    }
}

/* ------------------------------------------------------------ plants */
static uint8_t dark[1600];                               /* squares of plants behind a hill */
typedef struct { const DemoPlant *p; float x, y, z, l, k; } Seen; static Seen near[1500]; static int nnear;
APART void find_plants(void) {
    static int late; late = stat_tris; (void)late; nnear = 0; const float often = fmaxf(reach, .45f), most = 340 * often, zoom = 400 / F; const int ci = (int)floorf(cam[0] / 64), cj = (int)floorf(cam[2] / 64), r = (int)fminf(most / zoom / 64, 22) + 1;
    for (int ring = 0; ring <= r; ring++) for (int j = cj - ring; j <= cj + ring; j++) for (int i = ci - ring; i <= ci + ring; i += j == cj - ring || j == cj + ring || !ring ? 1 : 2 * ring) {
        if (i < 0 || j < 0 || i > 39 || j > 39 || !seen(((float)i + .5f) * 64, cam[1], ((float)j + .5f) * 64, 46 + fabsf(cam[1] - ground(cam[0], cam[2])))) continue;
        if (ring > 1) { const float *e = span[j * npiece + i]; if (npiece == 40) { const int k = j * 40 + i; if (look_again((uint32_t)k)) dark[k] = (uint8_t)hidden(((float)i + .5f) * 64, e[1] + 22, ((float)j + .5f) * 64, 46); if (dark[k]) continue; } }
        const float nx = fmaxf(fabsf(cam[0] - ((float)i + .5f) * 64) - 32, 0), nz = fmaxf(fabsf(cam[2] - ((float)j + .5f) * 64) - 32, 0), least = fsqrt(nx * nx + nz * nz) * zoom * .99f;
        for (uint32_t k = d.cells[j * 40 + i]; k < d.cells[j * 40 + i + 1]; k++) {
            const DemoPlant *p = &d.plants[k]; const PlantKind *q = &d.kinds[p->kind]; { const float h = q->high * (float)p->size * (1 / 32.f); if ((q->flags & 2 ? 16 + h * 26 : 60 + h * 30) * often < least) break; /* they lie with the largest first */ } if (p->gone) continue; const float s = (float)p->size * (1 / 32.f), x = (float)p->x * (2560 / 65535.f), z = (float)p->z * (2560 / 65535.f), y = (float)p->y * (1 / 64.f), dx = x - cam[0], dy = y - cam[1], dz = z - cam[2]; const float l = fsqrt(dx * dx + dy * dy + dz * dz) * zoom, h = q->high * s;
            const float end = (q->flags & 2 ? 16 + h * 26 : 60 + h * 30) * often; const float to = fminf(k & 1 ? end * .62f : end, most); if (l > to) continue; const float up = fminf((to - l) / (to * .22f), 1);          /* they grow out of the ground, none is there at once */ if (!seen(x, y + h * .5f, z, h * .5f + q->wide * s)) continue; if (nnear >= 1500) return; near[nnear++] = (Seen){ p, x, y, z, l, up }; }
    }
}
/* the woods far away: what stands within sixteen metres is one picture of its highest tree, as wide as all of them; it takes over where single plants end */
static void find_woods(void) {
    free(woods); woods = malloc(sizeof *woods * 12000); memset(wood_at, 0, sizeof wood_at); if (!woods) return; uint32_t n = 0; for (int c = 0; c < 1600; c++) {
        wood_at[c] = n; struct { float high, wide, x, z; int many; const DemoPlant *p; } best[16]; memset(best, 0, sizeof best);
        for (uint32_t k = d.cells[c]; k < d.cells[c + 1]; k++) { const DemoPlant *p = &d.plants[k]; const PlantKind *q = &d.kinds[p->kind]; const float s = (float)p->size * (1 / 32.f), h = q->high * s, x = (float)p->x * (2560 / 65535.f), z = (float)p->z * (2560 / 65535.f); if (q->flags & 2 || h < 4.5f) continue; const int b = ((int)(x / 16) & 3) + ((int)(z / 16) & 3) * 4; best[b].many++; best[b].x += x; best[b].z += z; if (h > best[b].high) { best[b].high = h; best[b].wide = q->wide * s; best[b].p = p; } }
        for (int b = 0; b < 16 && n < 12000; b++) if (best[b].many) { const float m = (float)best[b].many; woods[n++] = (Wood){ best[b].x / m, (float)best[b].p->y * (1 / 64.f), best[b].z / m, fminf(best[b].wide * (1 + .22f * fminf(m - 1, 4)), 9), best[b].high, best[b].p->kind, best[b].p->turn, { 0 } }; } }
    wood_at[1600] = n; printf("AN woods %d\n", (int)n);
}
APART void far_woods(void) {
    if (!woods) return; const float often = fmaxf(reach, .45f), zoom = 400 / F, from = 340 * often * .62f / zoom; const int ci = (int)floorf(cam[0] / 64), cj = (int)floorf(cam[2] / 64), r = 17; const uint32_t c = lamp[25]; mat_load(&view); int last = -1;
    for (int ring = 0; ring <= r; ring++) for (int j = cj - ring; j <= cj + ring; j++) for (int i = ci - ring; i <= ci + ring; i += j == cj - ring || j == cj + ring || !ring ? 1 : 2 * ring) {
        if (i < 0 || j < 0 || i > 39 || j > 39 || wood_at[j * 40 + i] == wood_at[j * 40 + i + 1]) continue; const float mx = ((float)i + .5f) * 64, mz = ((float)j + .5f) * 64, ax = mx - cam[0], az = mz - cam[2], l2 = ax * ax + az * az; if (l2 > 1080 * 1080 || l2 < (from - 46) * (from - 46) * (from > 46) || !seen(mx, cam[1], mz, 46 + fabsf(cam[1] - ground(cam[0], cam[2])) + 30)) continue;
        const int k = j * 40 + i; if (npiece == 40) { if (look_again((uint32_t)k)) dark[k] = (uint8_t)hidden(mx, span[k][1] + 22, mz, 46); if (dark[k]) continue; } if (stat_tris > many + 1200) return;
        for (uint32_t w = wood_at[k]; w < wood_at[k + 1]; w++) { const Wood *q = &woods[w]; const float dx = q->x - cam[0], dz = q->z - cam[2], l = fsqrt(dx * dx + dz * dz), up = clampf((l - from) / (from * .22f), 0, 1) * clampf((1080 - l) * .01f, 0, 1); if (up < .05f || (l > 700 && w & 1)) continue; const int pic = d.kinds[q->kind].picture; if (last != pic) head(&pics[last = pic]); const float wide = l > 700 ? q->wide * 1.5f : q->wide; card(q->x, q->y - .5f, q->z, q->turn & 1 ? -wide : wide, q->high * up, c); } }
}
/* the wind: gusts that run over the land, and what each plant does by itself; how far its top is moved for each metre of its height */
static float gust;
static void blown(const Seen *n, float high, float *x, float *z) { const float a = now * 1.1f - n->x * .045f - n->z * .03f, b = now * (high < 2 ? 3.4f : 1.9f) + (float)n->p->turn, k = (high < 2 ? .10f : high < 5 ? .05f : .022f) * gust; *x = (.5f + .6f * sinf(a) + .3f * sinf(b)) * k; *z = (.3f + .4f * sinf(a + .8f) + .3f * cosf(b * .83f)) * k; }
static int whole_plant(const Seen *n) { const PlantKind *q = &d.kinds[n->p->kind]; const float h = q->high * (float)n->p->size * (1 / 32.f); return q->model >= 0 && n->l < (q->flags & 1 ? 60 : q->flags & 2 ? 9 : 14 + h * 1.1f) * reach; }
APART void solid_plants(void) {
    for (int i = 0; i < nnear; i++) { const Seen *n = &near[i]; if (!whole_plant(n)) continue; const float s = (float)n->p->size * (1 / 32.f); { const PlantKind *q = &d.kinds[n->p->kind]; if (q->trunk <= 0 && !d.film_eye && n->l < fminf(q->wide * s * .7f, 1.7f)) continue; }        /* he stands in the middle of it: nothing but a blurred leaf would be seen */
        const float a = (float)n->p->turn * (2 * PI / 256), c = cosf(a) * s, e = sinf(a) * s, up = s * n->k; const PlantKind *q = &d.kinds[n->p->kind]; float wx = 0, wz = 0; if (!(q->flags & 1) && n->l < 70) blown(n, q->high * s, &wx, &wz); const float m[12] = { c, wx * up, -e, n->x, 0, up, 0, n->y, e, wz * up, c, n->z }; const int in = seen(n->x, n->y + q->high * s * .5f, n->z, (q->high * .5f + q->wide) * s); model(q->model, m, level_of(q->model, n->l, s), in == 2, WHITE); }
}
/* a picture of a plant right before the eye is only a blur */
static int at_eye(float x, float z, float w) { const float dx = x - cam[0], dz = z - cam[2], r = .45f * fabsf(w) + .55f; return dx * dx + dz * dz < r * r; }
APART void leaves(void) {
    for (int i = 0; i < nlater; i++) draw(later[i].m, later[i].t, later[i].far, later[i].whole, 1, later[i].c);
    mat_load(&view); int last = -1; const uint32_t c = lamp[27]; static uint16_t of[1500], first[257]; memset(first, 0, sizeof first); for (int i = 0; i < nnear; i++) first[near[i].p->kind + 1]++; for (int k = 0; k < 256; k++) first[k + 1] = (uint16_t)(first[k + 1] + first[k]); for (int i = 0; i < nnear; i++) of[first[near[i].p->kind]++] = (uint16_t)i;        /* by their pictures */
    for (int i_ = 0; i_ < nnear; i_++) { const Seen *n = &near[of[i_]]; if (whole_plant(n) || (stat_tris > many + 2500 && n->l > 25)) continue; const PlantKind *q = &d.kinds[n->p->kind]; if (last != q->picture) head(&pics[last = q->picture]); const float s = (float)n->p->size * (1 / 32.f); const float w = q->wide * s * (.5f + .5f * n->k), h = q->high * s * n->k; lean_x = lean_z = 0; if (!(q->flags & 1) && n->l < 90) { blown(n, h, &lean_x, &lean_z); lean_x *= h; lean_z *= h; } if (!(q->flags & 2)) { if (at_eye(n->x, n->z, w)) continue; card(n->x, n->y - .05f, n->z, n->p->turn & 1 ? -w : w, h, c); continue; }
        const int flat = w > h * 1.3f, many = n->l < 12 ? 4 + flat : n->l < 26 ? 3 : 2; const float wide = flat ? fmaxf(h * 1.1f, w * .45f) : w; uint32_t v = n->p->turn * 7u + n->p->x; for (int j = 0; j < many; j++, v = v * 73u + 41) { const float a = (float)(v & 63) * .098f, o = j ? w * (flat ? .8f : .75f) : 0, b = .72f + (float)(v >> 3 & 7) * .06f; if (at_eye(n->x + sinf(a) * o, n->z + cosf(a) * o, wide)) continue; card(n->x + sinf(a) * o, n->y - .05f, n->z + cosf(a) * o, v & 1 ? -wide * b : wide * b, h * b, c); } } lean_x = lean_z = 0;        /* a tuft, not a board */
}

/* what covers the ground between the plants of the mission: tufts around the eye, always the same at the same place */
#define TUFT .62f
#define TUFTS 52
static struct { int32_t i, j; float y; uint8_t kind, size, turn, there; } tuft[TUFTS * TUFTS]; static uint8_t cover_[2][8]; static int ncover[2];
static void covers(void) { memset(tuft, 255, sizeof tuft); ncover[0] = ncover[1] = 0; for (int k = 0; k < d.nkind && k < 255; k++) if (d.kinds[k].flags & 12) { const int w = d.kinds[k].flags & 4 ? 0 : 1; if (ncover[w] < 8) cover_[w][ncover[w]++] = (uint8_t)k; } }
APART void tufts(void) {
    static const PlantKind *was; if (was != d.kinds) { was = d.kinds; covers(); } if (!d.surface || !d.feel || !(ncover[0] + ncover[1]) || F > 500) return;
    const float far = clampf(15 * reach, 9, 15); const int ci = (int)floorf(cam[0] / TUFT), cj = (int)floorf(cam[2] / TUFT), r = (int)(far / TUFT); int fresh_ = 40; const uint32_t c = lamp[25]; static struct { float x, y, z, k; uint8_t kind, size, turn; } show[900]; int n = 0; uint32_t any[8] = { 0 };
    for (int j = cj - r; j <= cj + r; j++) for (int i = ci - r; i <= ci + r; i++) {
        if (i < 0 || j < 0) continue; const uint32_t v = ((uint32_t)i * 73856093u ^ (uint32_t)j * 19349663u) * 2654435u, u = v >> 9; const float x = ((float)i + (float)(u & 15) * .06f) * TUFT, z = ((float)j + (float)(u >> 4 & 15) * .06f) * TUFT, dx = x - cam[0], dz = z - cam[2], l2 = dx * dx + dz * dz; if (l2 > far * far || l2 < .5f || dx * D[0] + dz * D[2] < 0) continue;
        const int q = (j % TUFTS) * TUFTS + i % TUFTS; if (tuft[q].i != i || tuft[q].j != j) { if (fresh_ <= 0) continue; fresh_--; tuft[q].i = i; tuft[q].j = j; tuft[q].there = 0;
            const int a = (int)clampf(x / land.h.cell + .5f, 0, (float)(land.row - 1)), b = (int)clampf(z / land.h.cell + .5f, 0, (float)(land.row - 1)), at = b * land.row + a, s = d.surface[at >> 1] >> (at & 1) * 4 & 15, f = s < d.nland ? d.feel[s] : 99; const float patch = sinf(x * .31f + sinf(z * .17f) * 2) + sinf(z * .27f + sinf(x * .13f) * 2);        /* it grows in patches */
            const int w = f == FEEL_GRASS ? patch > -.2f || !ncover[1] ? 0 : 1 : f == FEEL_LEAVES || f == FEEL_DIRT ? 1 : -1; if (w < 0 || !ncover[w] || (float)(u >> 8 & 15) > (w ? 7 : 12) + patch * 4) continue; const float y = ground(x, z); int on = -1; if (y < .4f || fabsf(ground(x + .5f, z) - y) + fabsf(ground(x, z + .5f) - y) > 1.3f) continue; demo_floor(x, y, z, .7f, &on); if (on >= 0) continue;
            tuft[q].y = y; tuft[q].kind = cover_[w][(u >> 12) % (uint32_t)ncover[w]]; tuft[q].size = (uint8_t)(u >> 15 & 31); tuft[q].turn = (uint8_t)(v >> 24); tuft[q].there = 1; }
        if (tuft[q].there != 1 || n >= 900) continue; if (!seen(x, tuft[q].y + .2f, z, .5f)) continue; const float l = fsqrt(l2); show[n].x = x; show[n].y = tuft[q].y; show[n].z = z; show[n].k = fminf((far - l) / (far * .3f), 1); show[n].kind = tuft[q].kind; show[n].size = tuft[q].size; show[n].turn = tuft[q].turn; any[tuft[q].kind >> 5] |= 1u << (tuft[q].kind & 31); n++; }
    for (int k = 0; k < d.nkind && k < 255; k++) { if (!(any[k >> 5] >> (k & 31) & 1)) continue; const PlantKind *q = &d.kinds[k]; head(&pics[q->picture]); const float high = .38f, wide = clampf(q->wide / q->high, .5f, 1.3f);
        for (int i = 0; i < n; i++) if (show[i].kind == k) { const float h = high * (.6f + (float)show[i].size * .027f) * show[i].k, w = h * wide * 1.15f; const DemoPlant p = { .turn = show[i].turn }; const Seen s = { .p = &p, .x = show[i].x, .z = show[i].z }; blown(&s, .4f, &lean_x, &lean_z); lean_x *= h; lean_z *= h; card(show[i].x, show[i].y - .03f, show[i].z, show[i].turn & 1 ? -w : w, h, c); } } lean_x = lean_z = 0;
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
static void body(int k, int level, int whole, int leaf, uint32_t colour) {
    const int far = level > 1; static V o[2048]; const BodyHead *h = (const BodyHead *)(d.figures + d.figure_at[k]); const BodyVertex *v = (const BodyVertex *)(h + 1); const MeshGroup *e = (const MeshGroup *)(v + h->nv); const uint16_t *s = (const uint16_t *)(e + h->ng + h->nmid + h->nfar); const int first = !level ? 0 : level == 1 ? h->ng : h->ng + h->nmid, last = first + (!level ? h->ng : level == 1 ? h->nmid : h->nfar);
    int lo = h->nv, hi = -1; for (int i = first; i < last; i++) if ((e[i].picture < npic && pic_kind[e[i].picture]) == leaf) for (int j = 0; j < e[i].many; j++) { const int q = s[e[i].first + j] & 0x7fff; if (q < lo) lo = q; if (q > hi) hi = q; } if (hi < lo || hi - lo >= 2048) return;
    float sun[32][3]; for (int i = 0; i < d.nbone; i++) for (int c = 0; c < 3; c++) sun[i][c] = (bone[i][c] * .45f + bone[i][4 + c] * .72f + bone[i][8 + c] * .53f) * .122f;
    static matrix_t to[32] __attribute__((aligned(32))); for (int i = 0; i < d.nbone; i++) { static matrix_t b __attribute__((aligned(32))); for (int c = 0; c < 4; c++) { for (int j = 0; j < 3; j++) b[c][j] = bone[i][4 * j + c] * (c < 3 ? 1 / 8192.f : 1); b[c][3] = c == 3; } mat_load(&view); mat_apply(&b); mat_store(&to[i]); }
    int now_ = -1, cut = 0; for (int i = lo; i <= hi; i++) {
        const BodyVertex *q = &v[i]; const float a = (float)q->w * (1 / 255.f), *n = sun[q->b[0]]; V *t = &o[i - lo]; if (q->b[0] != now_) mat_load(&to[now_ = q->b[0]]);
        if (a < .98f && !far) { float x = q->p[0], y = q->p[1], z = q->p[2], w = 1; mat_trans_nodiv(x, y, z, w); float X = q->p[0], Y = q->p[1], Z = q->p[2], W_ = 1; mat_load(&to[now_ = q->b[1]]); mat_trans_nodiv(X, Y, Z, W_); (void)z; (void)Z; x = X + (x - X) * a; y = Y + (y - Y) * a; w = W_ + (w - W_) * a; t->w = w; if (w < NEARZ) { t->x = x; t->y = y; t->z = 0; } else { const float k_ = frsqrt(w * w); t->x = x * k_; t->y = y * k_; t->z = k_; } }
        else project(q->p[0], q->p[1], q->p[2], t);
        cut |= t->z == 0; t->u = (float)q->uv[0] * (1 / 256.f); t->v = (float)q->uv[1] * (1 / 256.f); const float l = (float)q->n[0] * n[0] + (float)q->n[1] * n[1] + (float)q->n[2] * n[2]; t->c = (uint32_t)(int)(15.5f + l) & 31; }
    for (int i = first; i < last; i++) { if ((e[i].picture < npic && pic_kind[e[i].picture]) != leaf) continue; head(e[i].picture >= npic ? &h_model : &pics[e[i].picture]); const uint32_t *c = tint(times(e[i].colour, colour)); V w[3]; int n = 0; for (int j = 0; j < e[i].many; j++) { const uint16_t x = s[e[i].first + j]; if (whole || !cut) { V p = o[(x & 0x7fff) - lo]; p.c = c[p.c]; put(x & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &p); stat_tris++; } else { w[0] = w[1]; w[1] = w[2]; w[2] = o[(x & 0x7fff) - lo]; w[2].c = c[w[2].c]; if (++n > 2) tri(&w[0], &w[1], &w[2]); if (x & 0x8000) n = 0; } } }
}
static void hold(int gun) {                              /* what he has in his hand */
    if (gun < 0 || gun > 3) return; const int k = tools[gun].model >> 16; if (k < 0 || k >= d.nmodel) return; const float *b = bone[d.nbone - 1], *r = d.weapon_rest; float m[12]; for (int j = 0; j < 3; j++) for (int c = 0; c < 4; c++) m[4 * j + c] = b[4 * j] * r[c] + b[4 * j + 1] * r[4 + c] + b[4 * j + 2] * r[8 + c] + (c == 3 ? b[4 * j + 3] : 0);
    const float dx = m[3] - cam[0], dy = m[7] - cam[1], dz = m[11] - cam[2], l = fsqrt(dx * dx + dy * dy + dz * dz); if (l > 90) return; model(k, m, l > 16, l > 2.5f, WHITE);
}
APART void people(int leaf) {
    static float close[4]; if (!leaf) { for (int k = 0; k < 4; k++) close[k] = 1e9f; for (int i = 0; i < d.nman; i++) { const Man *m = &men[i]; if (m->state == A_OFF || !seen(m->x, m->y + .9f, m->z, 1.6f)) continue; float l = (m->x - cam[0]) * (m->x - cam[0]) + (m->y - cam[1]) * (m->y - cam[1]) + (m->z - cam[2]) * (m->z - cam[2]); for (int k = 0; k < 4; k++) if (l < close[k]) { const float o = close[k]; close[k] = l; l = o; } } for (int k = 0; k < 4; k++) close[k] = fsqrt(close[k]) * (400 / F) + .01f; }      /* only the nearest get all their triangles */
    for (int i = 0; i < d.nman; i++) {
        const Man *m = &men[i]; if (m->state == A_OFF || m->figure >= d.nfigure) continue; if (m->state == A_DEAD && m->t > 90) continue; const float dx = m->x - cam[0], dy = m->y - cam[1], dz = m->z - cam[2], l = fsqrt(dx * dx + dy * dy + dz * dz) * (400 / F); if (l > 260) continue; const int in = seen(m->x, m->y + .9f, m->z, 1.6f); if (!in) continue;
        const float s = sinf(m->yaw), c = cosf(m->yaw), w[12] = { c, 0, -s, m->x, 0, 1, 0, m->y, s, 0, c, m->z }; pose(m->anim, m->anim_t, m->old, m->old_t, m->blend > 0 ? m->blend / .22f : 0, w); body(m->figure, l < 9 * reach + 2 && l <= close[1] ? 0 : l < 24 * reach + 4 && l <= close[3] ? 1 : 2, in == 2, leaf, WHITE); if (!leaf && m->state != A_DEAD) hold(m->gun); }
    for (int i = 0; i < d.nactor; i++) { const Actor *a = &d.actors[i]; const Thing *t = &d.things[a->thing]; if (!(d.shown[a->thing] & 1)) continue; const float dx = t->m[3] - cam[0], dy = t->m[7] - cam[1], dz = t->m[11] - cam[2], l = fsqrt(dx * dx + dy * dy + dz * dz) * (400 / F); if (l > 200 || (l > 17 && !seen(t->m[3], t->m[7], t->m[11], 14))) continue; pose(a->move, a->t, 0, 0, 0, t->m); body(t->model, l < 16 ? 0 : l < 40 ? 1 : 2, 0, leaf, WHITE); }
}
static int turn_of(float y, float x) { const float a = fabsf(x), b = fabsf(y), k = a > b ? b / (a + 1e-9f) : a / (b + 1e-9f); float t = k * (1.055f - .27f * k) * (256 / 6.2832f); if (b > a) t = 64 - t; if (x < 0) t = 128 - t; return (int)(y < 0 ? 256 - t : t) & 255; }
/* the corners of what is held, moved to where the hands are now: the pose of the moment (aimed or not), and what a movement adds to it */
static float fit_at[5][12];
static void grip(const Gun *e) {
    const int aim = d.part[g.tool] & 48 ? HM_SCOPE : d.part[g.tool] & 2 ? HM_REFLEX : HM_IRON, a = e->moves[HM_IDLE].first, b = e->moves[aim].first, m = d.hand; const float z = clampf(d.zoom, 0, 1), y = z * z * (3 - 2 * z); int p = a, q = a; float s = 0, add = 0;
    if (m != HM_IDLE) { const float f = clampf(d.hand_t, 0, .999f) * (float)(e->moves[m].many - 1); p = e->moves[m].first + (int)f; q = p + (e->moves[m].many > 1); s = f - (float)(int)f; const float in = d.hand_t * e->moves[m].len * 9, out = (1 - d.hand_t) * e->moves[m].len * 7; add = m == HM_FIRE ? 1 - .6f * y : m == HM_SELECT ? fminf(out, 1) : fminf(fminf(in, out), 1); }
    { static float w_[4]; static int n_[6]; const float w[4] = { y, add, s, 1 }; const int n[6] = { a, b, p, q, e->mesh[0], begun }; if (!memcmp(w, w_, sizeof w) && !memcmp(n, n_, sizeof n)) return; memcpy(w_, w, sizeof w); memcpy(n_, n, sizeof n); }      /* they are already so */
    const float wa = 1 - y - add, wp = add * (1 - s), wq = add * s; static int16_t at[2048][3]; for (int i = 0; i < 2; i++) {
        if (e->mesh[i] < 0) continue; const int n = (int)e->spots[i], nv = (int)e->corners[i]; const uint16_t *which = (const uint16_t *)(hands + e->at[i]); const int16_t *c = (const int16_t *)which + ((nv + 1) & ~1), *A = c + a * n * 3, *B = c + b * n * 3, *P = c + p * n * 3, *Q = c + q * n * 3; Mesh *mesh = (Mesh *)demo_mesh(e->mesh[i]); MeshVertex *v = (MeshVertex *)(mesh + 1); const float k = 1 / (8192 * mesh->scale); const float o[3] = { mesh->mid[0] / mesh->scale, mesh->mid[1] / mesh->scale, mesh->mid[2] / mesh->scale };
        for (int j = 0; j < n; j++, A += 3, B += 3, P += 3, Q += 3) { __builtin_prefetch(A + 48); for (int x = 0; x < 3; x++) at[j][x] = (int16_t)clampf(((float)A[x] * wa + (float)B[x] * y + (float)P[x] * wp + (float)Q[x] * wq) * k - o[x], -32700, 32700); }
        for (int j = 0; j < nv; j++) { const int16_t *w = at[which[j]]; v[j].p[0] = w[0]; v[j].p[1] = w[1]; v[j].p[2] = w[2]; }
    }
    const float (*t)[5][12] = (const float (*)[5][12])(hands + e->places); for (int i = 0; i < 5; i++) for (int k = 0; k < 12; k++) fit_at[i][k] = t[a][i][k] * wa + t[b][i][k] * y + t[p][i][k] * wp + t[q][i][k] * wq;
}
static void bumps(int which, const float *t) {            /* the same once more: the light on each bump, as the sun stands to it now */
    static V o[4096]; static uint32_t how[4096]; const Mesh *m = demo_mesh(which); const MeshVertex *v = (const MeshVertex *)(m + 1); const MeshGroup *e = (const MeshGroup *)(v + m->nv); const uint16_t *s = (const uint16_t *)(e + m->ng + m->nfar + m->nlow); const uint16_t (*span_)[2] = (const uint16_t (*)[2])part + part_at[which]; matrix(t, m->mid, m->scale);
    const float sun[3] = { sunward[0] * R[0] + sunward[1] * R[1] + sunward[2] * R[2], sunward[0] * U[0] + sunward[1] * U[1] + sunward[2] * U[2], -(sunward[0] * D[0] + sunward[1] * D[1] + sunward[2] * D[2]) }, l = 1 / fsqrt(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]), x = sun[0] * l, y = sun[1] * l, z = sun[2] * l;
    for (int i = 0; i < m->ng; i++, e++, span_++) { if (e->picture >= npic || !bump_of[e->picture] || (*span_)[1] < (*span_)[0]) continue; const int lo = (*span_)[0]; for (int j = lo; j <= (*span_)[1]; j++) {
            const MeshVertex *w = v + j; V *q = &o[j - lo]; project(w->p[0], w->p[1], w->p[2], q); q->u = (float)w->uv[0] * (1 / 256.f); q->v = (float)w->uv[1] * (1 / 256.f); const float k = 1 / 127.f, nx = w->n[0] * k, ny = w->n[1] * k, nz = w->n[2] * k, tx = (float)((int8_t)w->a & ~1) * k, ty = (float)(int8_t)(w->x & 255) * k, tz = (float)(int8_t)(w->x >> 8) * k, side = w->a & 1 ? -1 : 1;
            const float up = clampf(x * nx + y * ny + z * nz, .12f, 1), a = x * tx + y * ty + z * tz, b = side * (x * (ny * tz - nz * ty) + y * (nz * tx - nx * tz) + z * (nx * ty - ny * tx)), flat = fsqrt(1 - up * up * .999f); how[j - lo] = 80u << 24 | (uint32_t)(up * 175) << 16 | (uint32_t)(flat * 175) << 8 | (uint32_t)turn_of(b, a); }
        head(&h_soil[bump_of[e->picture] - 1]); const uint16_t *c = s + e->first, *end = c + e->many; V w[3]; uint32_t h[3] = { 0 }; int n = 0; for (; c < end; c++) { w[0] = w[1]; w[1] = w[2]; h[0] = h[1]; h[1] = h[2]; const int j = (*c & 0x7fff) - lo; w[2] = o[j]; h[2] = how[j]; if (++n > 2 && w[0].z != 0 && w[1].z != 0 && w[2].z != 0) { for (int q = 0; q < 3; q++) { pvr_vertex_t *p = pvr_dr_target(); p->flags = q == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; p->x = w[q].x; p->y = w[q].y; p->z = w[q].z; p->u = w[q].u; p->v = w[q].v; p->argb = WHITE; p->oargb = h[q]; pvr_dr_commit(p); } stat_tris++; } if (*c & 0x8000) n = 0; } }
}
APART void in_hand(int again) {                              /* before the eye, in a small space of its own */
    const int k = tools[g.tool].model & 0xffff; if (k >= d.nmodel || d.car >= 0 || d.swim || d.glass || (d.zoom > .7f && d.part[g.tool] & 48)) return; const Mesh *q = demo_mesh(k); const float sway = sinf(g.bob) * .010f, dip = fabsf(cosf(g.bob)) * .008f + (g.load > 0 ? sinf(clampf(g.load / tools[g.tool].reload, 0, 1) * PI) * .28f : 0), z = d.zoom, x = .15f * (1 - z) + sway * (1 - z), y = -.17f - dip + z * .075f, w = -(q->mid[2] + .06f) - .34f + g.kick * .03f;
    const Gun *e = guns && guns[g.tool].mesh[0] >= 0 ? &guns[g.tool] : NULL; if (e && !again) grip(e);
    nearest = .06f; static matrix_t keep; memcpy(keep, view, sizeof keep); const float f = 430; memset(view, 0, sizeof view); view[0][0] = f * screen; view[1][1] = -f * screen; view[2][0] = -W / 2 * screen; view[2][1] = -H / 2 * screen; view[2][3] = -1;
    if (e) {
        const float s = 1 - z * .8f, roll = g.kick * .010f, m[12] = { 1, 0, 0, sway * s, 0, 1, 0, -fabsf(cosf(g.bob)) * .008f * s, 0, 0, 1, roll }; const uint32_t c = d.cloaked ? 0xff788890 : WHITE; bare = 1; for (int i = 0; i < 2; i++) { own = e->mesh[i]; if (own < 0) continue; if (again) bumps(own, m); else draw(own, m, 0, 0, 0, c); } own = -1; bare = 0;
        if (!again) for (int i = 0; i < 6; i++) if (e->fit[i] >= 0 && (d.part[g.tool] >> i & 1 || (i == 2 && d.part[g.tool] & 64))) { float t[12]; memcpy(t, fit_at[i > 3 ? 1 : i], sizeof t); for (int k = 0; k < 3; k++) t[4 * k + 3] += m[4 * k + 3]; own = e->fit[i]; draw(own, t, 0, 1, 0, c); }
        own = -1; if (again && d.hand == HM_FIRE && d.hand_t * e->moves[HM_FIRE].len < .05f && !(d.part[g.tool] & 1 && e->fit[0] >= 0) && fx[X_MUZZLE]) {       /* the flash, turned another way each time */
            const float *t = fit_at[4], r = (g.tool == 2 ? .20f : .14f) * (1 - .5f * z), a = (float)(g.clip[g.tool] * 7 % 13), sa = sinf(a) * r, ca = cosf(a) * r, p[3] = { t[3] + m[3], t[7] + m[7], t[11] + m[11] - .04f }, h[3] = { ca, sa, 0 }, v[3] = { -sa, ca, 0 }; mat_load(&view); head(&h_soil[fx[X_MUZZLE] - d.soils]); sprite(p, h, v, 0, 0, 1, WHITE); }
        memcpy(view, keep, sizeof keep); nearest = .25f; bare = 0; return;
    }
    const float m[12] = { 1, 0, 0, x - q->mid[0], 0, 1, 0, y - q->mid[1], 0, 0, 1, w }; if (again) bumps(k, m); else { bare = 1; own = k; draw(k, m, 0, 0, 0, d.cloaked ? 0xff788890 : WHITE); } memcpy(view, keep, sizeof keep); nearest = .25f; bare = 0; own = -1;
}

/* ----------------------------------------------------------- animals */
/* swarms the mission puts somewhere: where each one is follows from the time alone, so none of them has to be remembered */
static float some(uint32_t k) { k = (k ^ 61) ^ k >> 16; k *= 9; k ^= k >> 4; k *= 0x27d4eb2du; k ^= k >> 15; return (float)(k & 65535) * (1 / 65535.f); }
static void swim(uint32_t s, int i, float t, float *p) {         /* a swarm draws loops; within it each has its own */
    const float a = t * (.10f + .05f * some(s)) * (s & 1 ? 1 : -1) + some(s + 7) * 6.28f, r = 6 + 5 * some(s + 3), e = some(s * 31 + (uint32_t)i), f = some(s * 57 + (uint32_t)i + 9); p[0] = cosf(a) * r + sinf(a * 2.7f) * 2.5f + sinf(t * (.35f + .3f * e) + e * 40) * (.5f + 1.6f * f); p[1] = .2f + .6f * f + .15f * sinf(t * .6f + f * 30); p[2] = sinf(a) * r * .8f + cosf(a * 2.3f) * 2.5f + cosf(t * (.32f + .33f * f) + f * 40) * (.5f + 1.6f * e); }
static void fly(uint32_t s, int i, float t, float *p) {
    const float e = some(s * 31 + (uint32_t)i), f = some(s * 57 + (uint32_t)i + 9), a = t * (.17f + .08f * e) * (i & 1 ? 1 : -1) + e * 6.28f, r = 18 + 30 * f; p[0] = cosf(a) * r + sinf(t * .11f + e * 9) * 14; p[1] = 14 + 16 * e + 3 * sinf(t * .4f + f * 20); p[2] = sinf(a) * r + cosf(t * .09f + f * 9) * 14; }
APART void animals(void) {
    for (int t = 0; t < d.nthing; t++) {
        const Thing *q = &d.things[t]; if (q->kind != C_ANIMAL || q->model < 0 || !(d.shown[t] & 1)) continue; const float dx = q->m[3] - cam[0], dz = q->m[11] - cam[2], l2 = (dx * dx + dz * dz) * (400 / F) * (400 / F); const int what = q->nval > 1 ? (int)d.values[q->first + 1] : 0, n = (int)clampf(q->nval ? d.values[q->first] : 4, 1, what == 2 ? 22 : 9); const float most = what == 2 ? 62 : what == 1 ? 450 : 45; if (l2 > most * most) continue;
        for (int i = 0; i < n; i++) {
            float p[3], o[3], roll = 0, size = 1; const float e = some((uint32_t)t * 91 + (uint32_t)i);
            if (what == 2) { swim((uint32_t)t, i, now, p); swim((uint32_t)t, i, now + .2f, o); const float x = q->m[3] + p[0], z = q->m[11] + p[2], low = ground(x, z); if (low > -.55f) continue; const float ax = x - g.x, az = z - g.z, near_ = fsqrt(ax * ax + az * az), by = near_ < 2.6f ? (2.6f - near_) / (near_ + .1f) : 0; o[0] -= p[0]; o[2] -= p[2]; p[0] = x + ax * by; p[2] = z + az * by; const float deep = fminf(-.22f - low - .2f, 2.4f); p[1] = -.18f - fminf(deep, 1.3f) * p[1]; o[1] = 0; size = 1.5f + .8f * e; }      /* they keep out of the way */
            else if (what == 1) { fly((uint32_t)t, i, now, p); fly((uint32_t)t, i, now + .2f, o); for (int k = 0; k < 3; k++) o[k] -= p[k]; p[0] += q->m[3]; p[2] += q->m[11]; p[1] += fmaxf(ground(p[0], p[2]), 0); roll = (i & 1 ? 1 : -1) * .45f + .12f * sinf(now * 7 + e * 9) * (sinf(now * .7f + e * 20) > .2f); size = 1.2f; }
            else { const float beat = now * .33f + e * 10, u = beat - floorf(beat), go = clampf(u * 3, 0, 1); const uint32_t s = (uint32_t)t * 77 + (uint32_t)i * 13 + (uint32_t)beat * 5; const float a0 = some(s) * 7, b0 = some(s + 1) * 7, a1 = some(s + 5) * 7, b1 = some(s + 6) * 7; o[0] = a1 - a0; o[1] = 0; o[2] = b1 - b0; p[0] = q->m[3] + a0 + o[0] * go - 3.5f; p[2] = q->m[11] + b0 + o[2] * go - 3.5f; p[1] = ground(p[0], p[2]) + .01f; if (p[1] < -.3f) continue; }
            const float rx = p[0] - cam[0], ry = p[1] - cam[1], rz = p[2] - cam[2], l = fsqrt(rx * rx + ry * ry + rz * rz) * (400 / F); if (l > most || !seen(p[0], p[1], p[2], 1.2f)) continue; float len = o[0] * o[0] + o[2] * o[2]; if (len < 1e-8f) { o[2] = -1; len = 1; } len = 1 / fsqrt(len); float s = o[0] * len, c = -o[2] * len; if (what == 2) { const float w = .28f * sinf(now * (8 + 4 * e) + e * 50), s_ = s * cosf(w) + c * sinf(w); c = c * cosf(w) - s * sinf(w); s = s_; }
            size *= clampf((most - l) / (most * .15f), .05f, 1); const float C = cosf(roll) * size, S = sinf(roll) * size; float m[12] = { c * C, -c * S, -s * size, p[0], S, C, 0, p[1], s * C, -s * S, c * size, p[2] }; uint32_t tint = WHITE;
            if (what == 2 && cam[1] > .2f) { const float k = (cam[1] - .06f) / (cam[1] - p[1]), deep = clampf(-p[1] * .55f, 0, .75f); if (l > cam[1] * 14 + 6) continue; for (int i_ = 0; i_ < 12; i_++) m[i_] *= k; m[3] += cam[0] * (1 - k); m[7] += cam[1] * (1 - k); m[11] += cam[2] * (1 - k); tint = 0xff000000 | (uint32_t)(255 - 190 * deep) << 16 | (uint32_t)(255 - 90 * deep) << 8 | (uint32_t)(255 - 60 * deep); }      /* the water would hide them where it is deep: they are drawn just above it, smaller, so that they are seen at the same place, and as blue as they are deep */
            model(q->model, m, what == 2 ? l > 16 : level_of(q->model, l, size), 0, tint); }
    }
}

/* ----------------------------------------------------- water, effects */
APART void water(void) {
    static const float at[10] = { 2.5f, 6, 12, 22, 40, 75, 150, 320, 700, 1500 }; enum { M = 10, N = 2 * M + 1 }; static V t[N][N]; static uint32_t shine[N][N]; mat_load(&view); const float bx = floorf(cam[0] / 32) * 32, bz = floorf(cam[2] / 32) * 32, up = 1 + fmaxf(cam[1] - 20, 0) * .03f, high_ = fmaxf(cam[1], .3f); if (cam[1] > 0 && D[1] > .75f) return;
    const uint32_t shallow = times(0xff6fd0c4, day), deep_ = times(0xff15506e, day), sky_ = mix(haze, high, .45f), foam = times(0xffeef4f4, day);
    for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
        const float dx = (i < M ? -at[M - 1 - i] : i > M ? at[i - M - 1] : 0) * up, dz = (j < M ? -at[M - 1 - j] : j > M ? at[j - M - 1] : 0) * up, x = cam[0] + dx, z = cam[2] + dz, l = fsqrt(dx * dx + dz * dz), far = fsqrt(l * l + high_ * high_); V *v = &t[j][i]; if (dx * D[0] + dz * D[2] < -l * .2f - 9 - at[0]) { v->c = 0; v->z = 0; v->w = -1; shine[j][i] = 0; continue; } const float y = l < 60 ? .04f * sinf(x * .7f + now * 1.7f) + .04f * sinf(z * .6f + now * 1.3f) : 0;
        project(x, y, z, v); v->u = (x - bx) * .0625f + now * .03f; v->v = (z - bz) * .0625f + now * .021f;
        const int off = x < 0 || z < 0 || x > land.size || z > land.size; const float g_ = off ? -30 : ground(x, z), deep = clampf(-g_ * .16f, 0, 1), low = 1 - high_ / far, mirror = .04f + .78f * low * low * low * low, edge = g_ > -.9f && g_ < .3f ? .5f * (1 - fabsf(g_ + .3f) * 1.6f) : 0;       /* the flatter one looks, the more of the sky */
        uint32_t c = mix(mix(shallow, deep_, deep), sky_, mirror); if (edge > 0) c = mix(c, foam, edge * (.7f + .3f * sinf(now * .9f + x * .3f + z * .2f))); const float a = clampf(.30f + deep * .50f + mirror * .75f + (edge > 0 ? edge * .5f : 0), 0, .97f); v->c = (c & 0xffffff) | (uint32_t)(a * 255) << 24;
        const float hx = sunward[0] - dx / far, hy = sunward[1] + high_ / far, hz = sunward[2] - dz / far, n = hy * frsqrt(hx * hx + hy * hy + hz * hz); float q = n * n; q *= q; q *= q; q *= q; const uint32_t s = (uint32_t)(clampf(q * q * .8f, 0, 1) * 255 * clampf(dayk[0] * 1.2f - .3f, 0, 1)); shine[j][i] = 0xff000000 | s << 16 | (s * 230 >> 8) << 8 | (s * 190 >> 8);
    }
    head(&h_water); for (int j = 0; j < 2 * M; j++) for (int i = 0; i < 2 * M; i++) if (t[j][i].c && t[j][i + 1].c && t[j + 1][i].c && t[j + 1][i + 1].c) quad(&t[j][i], &t[j][i + 1], &t[j + 1][i + 1], &t[j + 1][i]);
    if (!fx[X_FOAM]) return; head(&h_glint); for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) { V *v = &t[j][i]; v->c = shine[j][i]; v->u = v->u * 2.7f - now * .05f; v->v = v->v * 2.7f + now * .034f; if (v->z != 0) v->z *= 1.0003f; }
    for (int j = 0; j < 2 * M; j++) for (int i = 0; i < 2 * M; i++) if (shine[j][i] && shine[j][i + 1] && shine[j + 1][i] && shine[j + 1][i + 1] && (shine[j][i] | shine[j][i + 1] | shine[j + 1][i] | shine[j + 1][i + 1]) & 0xf0) quad(&t[j][i], &t[j][i + 1], &t[j + 1][i + 1], &t[j + 1][i]);
}
static void puff(float x, float y, float z, float size, float turn_, float u, float v, float du, uint32_t c) {
    /* it is thick: moved towards the eye by a part of that and made as much smaller it looks the same, but the ground does not cut it with a line */
    { const float ahead = (x - cam[0]) * D[0] + (y - cam[1]) * D[1] + (z - cam[2]) * D[2], by = fminf(size * .8f, ahead * .5f); if (ahead > .5f) { const float k = by / ahead; x += (cam[0] - x) * k; y += (cam[1] - y) * k; z += (cam[2] - z) * k; size *= 1 - k; } }
    const float a = cosf(turn_) * size, b = sinf(turn_) * size, p[3] = { x, y, z }, e[3] = { R[0] * a + U[0] * b, R[1] * a + U[1] * b, R[2] * a + U[2] * b }, h[3] = { U[0] * a - R[0] * b, U[1] * a - R[1] * b, U[2] * a - R[2] * b }; sprite(p, e, h, u, v, du, c); }
APART void effects(void) {
    mat_load(&view); for (int i = 0; i < d.nman; i++) {  /* a soft spot under everybody */
        const Man *m = &men[i]; if (m->state == A_OFF || m->figure >= d.nfigure || (m->state == A_DEAD && m->t > 90)) continue; const float dx = m->x - cam[0], dz = m->z - cam[2]; if (dx * dx + dz * dz > 45 * 45 || !seen(m->x, m->y, m->z, 1)) continue; if (!i || 1) head(&h_soft);
        const float r = m->state == A_DEAD ? .8f : .48f, sx = -.18f, sz = -.2f; V q[4]; static const float c[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } }; for (int k = 0; k < 4; k++) { const float x = m->x + sx + c[k][0] * r, z = m->z + sz + c[k][1] * r; project(x, fmaxf(ground(x, z), m->y - .3f) + .03f, z, &q[k]); q[k].u = c[k][0] * .5f + .5f; q[k].v = c[k][1] * .5f + .5f; q[k].c = 0x90000000; if (q[k].z != 0) q[k].z *= 1.002f; } quad(&q[0], &q[1], &q[2], &q[3]); }
    static const uint8_t of[12] = { X_FIRE, X_SMOKE, 0, X_SMOKE, X_SMOKE, 0, 0, 0, 0, X_BLAST, 0, X_STONE }; for (int pass = 0; pass < 6; pass++) {        /* 0: without a picture, dark; 1: smoke; 2: glows; 3: fire; 4: the fan of sparks; 5: stones */
        int begun = 0; for (int i = 0; i < NBIT; i++) {
            const Bit *b = &bits[i]; if (b->t >= b->len || b->t < 0) continue; const int what = of[b->kind], bright = b->kind == B_FIRE || b->kind == B_SPARK || b->kind == B_FLASH || b->kind == B_TRACE || b->kind == B_BLAST || b->kind == B_LIGHT; const int p = !(what && fx[what]) ? bright ? 2 : 0 : what == X_SMOKE ? 1 : what == X_BLAST ? 4 : what == X_STONE ? 5 : 3; if (p != pass) continue; if (!begun) { begun = 1; head(p == 0 ? &h_soft : p == 2 ? &h_glow : &h_soil[fx[what] - d.soils]); }
            const float k = 1 - b->t / b->len; uint32_t a = (uint32_t)((float)(b->colour >> 24) * (b->kind == B_SMOKE ? fminf(k, b->t * 4 + .15f) : b->kind == B_CHIP || b->kind == B_STONE ? fminf(k * 4, 1) : k)), c = b->colour & 0xffffff; if (!bright) c = times(c, day) & 0xffffff; if (pass & 1) { const float dx = b->x - cam[0], dy = b->y - cam[1], dz = b->z - cam[2], l = dx * D[0] + dy * D[1] + dz * D[2] - b->size * .4f; if (l < .3f) continue; if (l < 3) a = (uint32_t)((float)a * (l - .3f) * .37f); }
            if (b->kind == B_TRACE || b->kind == B_SPARK) { V p, q; const float o_ = b->kind == B_TRACE ? .012f : .035f; project(b->x, b->y, b->z, &p); project(b->x - b->vx * o_, b->y - b->vy * o_, b->z - b->vz * o_, &q); if (p.z == 0 || q.z == 0) continue; float dx = q.y - p.y, dy = p.x - q.x; const float l = fsqrt(dx * dx + dy * dy) + .01f, w = fmaxf(b->size * F * screen * p.z, .8f) / l; dx *= w; dy *= w; const uint32_t e = 0xd0000000 | c; V v[4] = { { 1, p.x - dx, p.y - dy, p.z, .5f, .1f, e }, { 1, p.x + dx, p.y + dy, p.z, .5f, .9f, e }, { 1, q.x + dx, q.y + dy, q.z, .5f, .9f, 0 }, { 1, q.x - dx, q.y - dy, q.z, .5f, .1f, 0 } }; quad(&v[0], &v[1], &v[2], &v[3]); }
            else if (pass == 1) puff(b->x, b->y, b->z, b->size * 1.5f, (float)(i & 15) * .4f + b->t * .3f, (float)(i & 1) * .5f + .03f, (float)(i >> 1 & 1) * .5f + .03f, .44f, c | a << 24);
            else if (pass == 3) {                        /* two pictures of the film at once, one into the other */
                const float at = clampf(b->t / b->len, 0, .999f) * 15; const int f = (int)at; const float in = at - (float)f, much = clampf(k * 5, 0, 1) * 255; const float cool = fminf((1 - k) * 3, 1); const uint32_t hot = 0xff0000 | (uint32_t)(255 - 34 * cool) << 8 | (uint32_t)(255 - 88 * cool); for (int j = 0; j < 2; j++) { const int g_ = f + j; const uint32_t l = (uint32_t)(much * (j ? in : 1 - in * in)); if (l > 6) puff(b->x, b->y, b->z, b->size * 2, (float)(i & 15) * .4f + b->t * (i & 1 ? .25f : -.25f), (float)(g_ & 3) * .25f, (float)(g_ >> 2) * .25f, .25f, l << 24 | hot); } }
            else if (pass == 4) { const float e[3] = { R[0] * b->size, 0, R[2] * b->size }, h_[3] = { 0, b->size * 1.15f, 0 }, p_[3] = { b->x, b->y, b->z }; sprite(p_, e, h_, 0, 0, 1, 0xff000000 | a * 0x10101); }
            else if (pass == 5) puff(b->x, b->y, b->z, b->size, (float)i + b->t * (float)((i & 7) - 3) * 2.2f, (float)(i & 3) * .25f, (float)(i >> 2 & 1) * .5f, .25f, c | a << 24);
            else if (b->kind == B_LIGHT) { V q[4]; static const float o[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } }; const uint32_t l = (uint32_t)(k * k * 200); for (int j = 0; j < 4; j++) { const float x = b->x + o[j][0] * b->size, z = b->z + o[j][1] * b->size; project(x, fmaxf(ground(x, z), 0) + .12f, z, &q[j]); q[j].u = o[j][0] * .5f + .5f; q[j].v = o[j][1] * .5f + .5f; q[j].c = l << 24 | c; if (q[j].z != 0) q[j].z *= 1.004f; } quad(&q[0], &q[1], &q[2], &q[3]); }       /* it lights the ground */
            else glow(b->x, b->y, b->z, b->size, c | a << 24); } }
    if (!d.film_eye && F < 500) {                        /* what floats in the air under the trees: it stays where it is and comes back on the other side */
        head(&h_glow); const float light = clampf(dayk[1], .15f, 1); for (int i = 0; i < 36; i++) { const float s = (float)i * 7.31f, b = 14; float p[3] = { s * 3.7f + now * (.25f + (float)(i & 3) * .1f), s * 1.9f + sinf(now * .7f + s) * .5f, s * 5.3f + now * .2f + cosf(now * .5f + s) * .6f }; for (int k = 0; k < 3; k++) { const float r = k == 1 ? 5 : b, o = cam[k] - r * .5f; p[k] = o + fmodf(fmodf(p[k] - o, r) + r, r); }
            if (p[1] < 0 || p[1] < ground(p[0], p[2]) + .1f) continue; const float dx = p[0] - cam[0], dy = p[1] - cam[1], dz = p[2] - cam[2], l = fsqrt(dx * dx + dy * dy + dz * dz), k = clampf((l - .8f) * .7f, 0, 1) * clampf((7 - l) * .5f, 0, 1) * light; if (k < .05f) continue; glow(p[0], p[1], p[2], i % 5 ? .010f : .022f, (uint32_t)(k * (i % 5 ? 150 : 90)) << 24 | (i % 5 ? 0xfff0c8 : 0xc8e8a0)); } }
    if (d.part[g.tool] & 64 && demo_fits(g.tool) & 64 && !d.film_eye && g.state == G_PLAY && d.car < 0 && !d.swim && !d.glass && g.load <= 0) {        /* the laser: a dot where the shot goes, a thin beam to it */
        float n[3] = { 0 }, l = demo_ray(cam, D, 180, NULL, n); const int hit = l < 179; for (int i = 0; i < d.nman; i++) { const Man *m = &men[i]; if (m->state == A_OFF || m->state == A_DEAD) continue; const float x = m->x - cam[0], z = m->z - cam[2], k = x * D[0] + z * D[2], q = D[0] * D[0] + D[2] * D[2] + 1e-5f, t = k / q; if (t < .5f || t > l) continue; const float ax = x - D[0] * t, az = z - D[2] * t, y = cam[1] + D[1] * t - m->y; if (ax * ax + az * az < .09f && y > 0 && y < 1.85f) l = t - .25f; }
        const float p[3] = { cam[0] + D[0] * l - D[0] * .05f, cam[1] + D[1] * l - D[1] * .05f, cam[2] + D[2] * l - D[2] * .05f }, size = (.016f + l * .0022f) * (400 / F + .2f) * (.85f + .3f * (float)(rand() & 7) * .14f); if (hit || l < 179) { head(&h_glow); glow(p[0], p[1], p[2], size, 0xffff3020); glow(p[0], p[1], p[2], size * .4f, 0xffffc0b0); glow(p[0], p[1], p[2], size * 3.5f, 0x50ff1008); }
        if (fx[X_BEAM] && d.zoom < .8f) { V a, b; const float s = .13f * (1 - d.zoom), o[3] = { cam[0] + D[0] * .75f + R[0] * s - U[0] * .11f, cam[1] + D[1] * .75f + R[1] * s - U[1] * .11f, cam[2] + D[2] * .75f + R[2] * s - U[2] * .11f }; project(o[0], o[1], o[2], &a); project(p[0], p[1], p[2], &b); if (a.z != 0 && b.z != 0) { float x = b.y - a.y, y = a.x - b.x; const float k = 1 / (fsqrt(x * x + y * y) + .01f); x *= k; y *= k; const float w = 9 * screen, e = 2.2f * screen, m = now * .7f; head(&h_soil[fx[X_BEAM] - d.soils]); const uint32_t c = 0xff806060, c2 = 0xff302020; (void)m;
            const V v[4] = { { 1, a.x - x * w, a.y - y * w, a.z, 0, .25f, c }, { 1, a.x + x * w, a.y + y * w, a.z, 0, .75f, c }, { 1, b.x + x * e, b.y + y * e, b.z, .7f, .75f, c2 }, { 1, b.x - x * e, b.y - y * e, b.z, .7f, .25f, c2 } }; quad(&v[0], &v[1], &v[2], &v[3]); } } }
    head(&h_glow); for (int i = 0; i < NNADE; i++) if (nades[i].live) { glow(nades[i].x, nades[i].y, nades[i].z, .10f, 0xff405030); glow(nades[i].x, nades[i].y, nades[i].z, .3f, fmodf(nades[i].t, .5f) < .15f ? 0xffff4020 : 0x40ff4020); }
}

/* the goggles: everything brighter, then only green is left of it; the lamp: what is before it, brighter */
static void all_over(pvr_poly_hdr_t *h, uint32_t c, float z) { head(h); const V t[4] = { { 1, 0, 0, z, 0, 0, c }, { 1, W, 0, z, 0, 0, c }, { 1, W, H, z, 0, 0, c }, { 1, 0, H, z, 0, 0, c } }; quad(&t[0], &t[1], &t[2], &t[3]); }
static void goggles(void) {
    static pvr_poly_hdr_t more, only, lamp_; static int made; if (!made) { made = 1; pvr_poly_cxt_t c; pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.fog_type = PVR_FOG_DISABLE; c.gen.culling = PVR_CULLING_NONE; c.depth.write = PVR_DEPTHWRITE_DISABLE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; c.gen.shading = PVR_SHADE_GOURAUD; c.blend.src = PVR_BLEND_DESTCOLOR; c.blend.dst = PVR_BLEND_ONE; pvr_poly_compile(&more, &c); pvr_poly_compile(&lamp_, &c); c.blend.src = PVR_BLEND_DESTCOLOR; c.blend.dst = PVR_BLEND_ZERO; pvr_poly_compile(&only, &c); }
    if (d.part[g.tool] & 4 && d.car < 0 && !d.swim && demo_fits(g.tool) & 4 && dayk[0] < .97f) { const float dark = clampf((1 - dayk[0]) * 2.2f, .25f, 1); head(&lamp_); static const float rad[5] = { 0, 70, 120, 170, 225 }, much[5] = { 1, .85f, .5f, .17f, 0 }; static V ring_[5][17];
        for (int k = 0; k < 5; k++) for (int i = 0; i < 17; i++) { const float a = (float)i * PI / 8; const uint32_t c = (uint32_t)(dark * much[k] * 250); ring_[k][i] = (V){ 1, 320 + cosf(a) * rad[k], 240 + sinf(a) * rad[k], 17, 0, 0, 0xff000000 | c << 16 | c << 8 | c }; }
        for (int pass = 0; pass < 2; pass++) for (int k = 0; k < 4; k++) for (int i = 0; i < 16; i++) quad(&ring_[k][i], &ring_[k][i + 1], &ring_[k + 1][i + 1], &ring_[k + 1][i]); }
    letters_from(20); if (!d.night) return; if (dayk[0] < .7f) { all_over(&more, WHITE, 17.5f); all_over(&more, WHITE, 18); } all_over(&more, 0xff909090, 18.5f); all_over(&only, 0xff48ff58, 19);
    const float r = (float)((int)(now * 50) % 7); for (int i = 0; i < 40; i++) { const float y = (float)i * 12 + r; slab(0, y, W, y + 2, 0x18000000, 0x18000000); }        /* lines and a dark rim, as goggles have */
    slab(0, 0, W, 70, 0xa0000800, 0x00000800); slab(0, H - 70, W, H, 0x00000800, 0xa0000800);
}

/* what the eye adds: the sun blinds, the corners are darker */
static void lens(void) {
    static float sun; const float ahead = sunward[0] * D[0] + sunward[1] * D[1] + sunward[2] * D[2]; float to = 0; if (ahead > .45f && dayk[0] > .5f) { static float free_ = 1; static int when; if (!(when++ & 7)) free_ = demo_ray(cam, sunward, 150, NULL, NULL) >= 149; to = free_ * (ahead - .45f) * 1.8f; to *= to * dayk[0]; } sun += (to - sun) * .12f;
    static pvr_poly_hdr_t add, over_; static int made; if (!made) { made = 1; pvr_poly_cxt_t c; pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.fog_type = PVR_FOG_DISABLE; c.gen.culling = PVR_CULLING_NONE; c.depth.write = PVR_DEPTHWRITE_DISABLE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; c.gen.shading = PVR_SHADE_GOURAUD; pvr_poly_compile(&over_, &c); c.blend.src = PVR_BLEND_ONE; c.blend.dst = PVR_BLEND_ONE; pvr_poly_compile(&add, &c); }
    if (sun > .02f) { V s; mat_load(&view); project(cam[0] + sunward[0] * 100, cam[1] + sunward[1] * 100, cam[2] + sunward[2] * 100, &s); if (s.z != 0) { const uint32_t k = (uint32_t)(clampf(sun, 0, 1) * 110), in = 0xff000000 | k << 16 | (k * 14 / 16) << 8 | k * 10 / 16; head(&add); const V m = { 1, s.x, s.y, 16, 0, 0, in }; for (int i = 0; i < 12; i++) { const float a = (float)i * PI / 6, b = a + PI / 6; const V p = { 1, s.x + cosf(a) * 620, s.y + sinf(a) * 620, 16, 0, 0, 0xff000000 }, q = { 1, s.x + cosf(b) * 620, s.y + sinf(b) * 620, 16, 0, 0, 0xff000000 }; tri(&m, &p, &q); } } }
    head(&over_); const float in = 90; const uint32_t e = 0x34000810, n = 0x00000810; const V o[4] = { { 1, 0, 0, 16.2f, 0, 0, e }, { 1, W, 0, 16.2f, 0, 0, e }, { 1, W, H, 16.2f, 0, 0, e }, { 1, 0, H, 16.2f, 0, 0, e } }, i_[4] = { { 1, in * 1.5f, in, 16.2f, 0, 0, n }, { 1, W - in * 1.5f, in, 16.2f, 0, 0, n }, { 1, W - in * 1.5f, H - in, 16.2f, 0, 0, n }, { 1, in * 1.5f, H - in, 16.2f, 0, 0, n } }; for (int k = 0; k < 4; k++) quad(&o[k], &o[(k + 1) & 3], &i_[(k + 1) & 3], &i_[k]);
}

/* what the mission does to the picture, and what gets on the eye: water, breath, frost, noise; all of it over the whole picture */
static void drops(float much, int run) {                 /* each a dark upper half and a bright lower edge, as a drop shows what is behind it upside down */
    for (int pass = 0; pass < 2; pass++) { head(pass ? &h_glow : &h_soft); for (int i = 0; i < (int)(much * 30); i++) { const float s = (float)i, t = now * (run ? .5f : .2f) * (.7f + .3f * sinf(s * 3)) + s * .37f, k = t - floorf(t), n = floorf(t), x = fmodf(s * 97.3f + n * 211.7f, W), y = fmodf(s * 61.9f + n * 137.1f, H) + k * k * (run ? 90 : 25), w = 7 + fmodf(s * 7.7f, 17), h = w * (run ? 1.5f + k : 1.1f), e = clampf(k * 9, 0, 1) * clampf((1 - k) * 2.5f, 0, 1) * fminf(1, much * 2);
        const float o = pass ? h * .35f : 0, ww = pass ? w * .8f : w, hh = pass ? h * .5f : h; const uint32_t c = pass ? (uint32_t)(e * 80) << 24 | 0xa0b8c8 : (uint32_t)(e * 90) << 24 | 0x182830; const V a[4] = { { 1, x - ww, y + o - hh, 16.5f, 0, 0, c }, { 1, x + ww, y + o - hh, 16.5f, 1, 0, c }, { 1, x + ww, y + o + hh, 16.5f, 1, 1, c }, { 1, x - ww, y + o + hh, 16.5f, 0, 1, c } }; quad(&a[0], &a[1], &a[2], &a[3]); } }
}
static void rim(uint32_t c, float in) {                  /* thick at the edge, nothing in the middle */
    const uint32_t n = c & 0xffffff; head(&h_slab); const V o[4] = { { 1, 0, 0, 16.8f, 0, 0, c }, { 1, W, 0, 16.8f, 0, 0, c }, { 1, W, H, 16.8f, 0, 0, c }, { 1, 0, H, 16.8f, 0, 0, c } }, i_[4] = { { 1, in * 1.3f, in, 16.8f, 0, 0, n }, { 1, W - in * 1.3f, in, 16.8f, 0, 0, n }, { 1, W - in * 1.3f, H - in, 16.8f, 0, 0, n }, { 1, in * 1.3f, H - in, 16.8f, 0, 0, n } }; for (int k = 0; k < 4; k++) quad(&o[k], &o[(k + 1) & 3], &i_[(k + 1) & 3], &i_[k]);
}
static void noise_over(float x0, float y0, float x1, float y1, float k, float z) { if (!fx[X_NOISE] || k < .02f) return; const uint32_t g_ = (uint32_t)(clampf(k, 0, 1) * 255), c = 0xff000000 | g_ * 0x10101; const float u = (float)(rand() & 63) / 64, v = (float)(rand() & 63) / 64, w = (x1 - x0) / 128, h = (y1 - y0) / 128; head(&h_soil[fx[X_NOISE] - d.soils]); const V t[4] = { { 1, x0, y0, z, u, v, c }, { 1, x1, y0, z, u + w, v, c }, { 1, x1, y1, z, u + w, v + h, c }, { 1, x0, y1, z, u, v + h, c } }; quad(&t[0], &t[1], &t[2], &t[3]); }
static void upsets(void) {
    if (d.dof > .02f) { static pvr_poly_hdr_t h; static int made; if (!made) { made = 1; pvr_poly_cxt_t c; pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.fog_type = PVR_FOG_DISABLE; c.gen.culling = PVR_CULLING_NONE; c.depth.write = PVR_DEPTHWRITE_DISABLE; c.gen.shading = PVR_SHADE_FLAT; pvr_poly_compile(&h, &c); }      /* only what is behind the place one looks at */
        for (int i = 0; i < 3; i++) all_over(&h, (uint32_t)(d.dof * 17) << 24 | (haze & 0xffffff), 1 / (d.dof_at * (1 + (float)i * .8f))); }
    if (d.breath > .02f) { all_over(&h_slab, (uint32_t)(clampf(d.breath, 0, 1) * 46) << 24 | 0xd8e0e4, 16.7f); rim((uint32_t)(clampf(d.breath, 0, 1) * 90) << 24 | 0xd8e0e4, 170); } if (d.frost > .02f) { rim((uint32_t)(clampf(d.frost, 0, 1) * 190) << 24 | 0xe8f4ff, 60 + 110 * clampf(d.frost, 0, 1)); rim((uint32_t)(clampf(d.frost, 0, 1) * 110) << 24 | 0xc0e0ff, 210); }
    const float w = fmaxf(d.rain * .8f, d.wet); if (w > .03f) drops(w, d.wet > d.rain);
    if (d.dark > .01f || d.bright < .99f) all_over(&h_slab, (uint32_t)(clampf(fmaxf(d.dark, 1 - d.bright), 0, 1) * 255) << 24, 16.9f); if (d.tint[0] + d.tint[1] + d.tint[2] > .02f) all_over(&h_slab, 0x40000000 | (uint32_t)((1 - d.tint[0]) * 200) << 16 | (uint32_t)((1 - d.tint[1]) * 200) << 8 | (uint32_t)((1 - d.tint[2]) * 200), 16.9f);
    noise_over(0, 0, W, H, d.grain * .22f + d.alien * .30f + d.jam * .35f, 16.95f);
}
/* through a glass: the picture of the game before the eye */
static void glasses(void) {
    const int scope = d.zoom > .7f && d.part[g.tool] & 48; if (!d.glass && !scope) return; if (scope && !d.glass) {
        if (fx[X_SCOPE]) { head(&h_soil[fx[X_SCOPE] - d.soils]); const V t[4] = { { 1, 76, -4, 16.96f, 0, 0, WHITE }, { 1, 564, -4, 16.96f, 1, 0, WHITE }, { 1, 564, 484, 16.96f, 1, 1, WHITE }, { 1, 76, 484, 16.96f, 0, 1, WHITE } }; quad(&t[0], &t[1], &t[2], &t[3]); } else rim(0xff000000, 100);
        head(&h_slab); for (int i = 0; i < 2; i++) { const float a = i ? 560 : 0, b = i ? W : 80; const V t[4] = { { 1, a, 0, 16.97f, 0, 0, 0xff000000 }, { 1, b, 0, 16.97f, 0, 0, 0xff000000 }, { 1, b, H, 16.97f, 0, 0, 0xff000000 }, { 1, a, H, 16.97f, 0, 0, 0xff000000 } }; quad(&t[0], &t[1], &t[2], &t[3]); } return; }
    rim(0xe0000404, 130); rim(0xa0000404, 60); if (fx[X_GLASSES]) for (int i = 0; i < 2; i++) { head(&h_soil[fx[X_GLASSES] - d.soils]); const float a = i ? 540 : 100, b = i ? 260 : 380; const uint32_t c = 0xffc8ffd8; for (int k = 0; k < 2; k++) { const V t[4] = { { 1, a, 60, 16.97f, 0, 0, c }, { 1, b, 60, 16.97f, 1, 0, c }, { 1, b, 420, 16.97f, 1, 1, c }, { 1, a, 420, 16.97f, 0, 1, c } }; quad(&t[0], &t[1], &t[2], &t[3]); } }
}
/* the radar: the land around, turned as one looks, and who is known to be there; how: 0 .. 1 of it is on */
static void ring(float x, float y, float r0, float r1, uint32_t a, uint32_t b, float z) { head(&h_slab); for (int i = 0; i < 24; i++) { const float p = (float)i * PI / 12, q = p + PI / 12, s = sinf(p), c = cosf(p), e = sinf(q), f = cosf(q); const V t[4] = { { 1, x + s * r0, y - c * r0, z, 0, 0, a }, { 1, x + e * r0, y - f * r0, z, 0, 0, a }, { 1, x + e * r1, y - f * r1, z, 0, 0, b }, { 1, x + s * r1, y - c * r1, z, 0, 0, b } }; quad(&t[0], &t[1], &t[2], &t[3]); } }
static void dot(float x, float y, float r, uint32_t c, float z) { const V t[4] = { { 1, x, y - r, z, 0, 0, c }, { 1, x + r, y, z, 0, 0, c }, { 1, x, y + r, z, 0, 0, c }, { 1, x - r, y, z, 0, 0, c } }; quad(&t[0], &t[1], &t[2], &t[3]); }
void stage_radar(float x, float y, float r) {
    enum { RINGS = 5, SPOKES = 16 }; const float far = 75, z = letters_next(), k = r / far, s = sinf(g.yaw), c = cosf(g.yaw), bad = fmaxf(demo_jammed(), d.jam); static V t[RINGS + 1][SPOKES + 1]; for (int j = 0; j <= RINGS; j++) for (int i = 0; i <= SPOKES; i++) {
        const float a = (float)i * 2 * PI / SPOKES, l = (float)j / RINGS * far, e = sinf(a) * l, f = cosf(a) * l, wx = g.x + c * e + s * f, wz = g.z + s * e - c * f, h = ground(wx, wz), up = clampf((h - g.y) * .045f + .42f, .12f, .95f); t[j][i] = (V){ 1, x + e * k, y - f * k, z, 0, 0, 0xb0000000 | (h < -.1f ? 0x143c60 : (uint32_t)(up * 90) << 16 | (uint32_t)(up * 150) << 8 | (uint32_t)(up * 100)) }; }
    head(&h_slab); for (int j = 0; j < RINGS; j++) for (int i = 0; i < SPOKES; i++) quad(&t[j][i], &t[j][i + 1], &t[j + 1][i + 1], &t[j + 1][i]);
    if (bad > .05f) { if (fx[X_NOISE]) { const float u = (float)(rand() & 63) / 64, v = (float)(rand() & 63) / 64; const uint32_t c_ = 0xff000000 | (uint32_t)(clampf(bad * .7f, 0, 1) * 255) * 0x10101; head(&h_soil[fx[X_NOISE] - d.soils]);
        V rim_[17]; for (int i = 0; i <= 16; i++) { const float a = (float)i * PI / 8, e = sinf(a), f = cosf(a); rim_[i] = (V){ 1, x + e * r, y + f * r, z + .05f, u + e * r / 128, v + f * r / 128, c_ }; } const V m_ = { 1, x, y, z + .05f, u, v, c_ }; for (int i = 0; i < 16; i++) tri(&m_, &rim_[i], &rim_[i + 1]); } }
    if (bad < .8f) { head(&h_slab); const float w = .66f; const V o = { 1, x, y, z + .1f, 0, 0, 0x50c0ffd8 }, p = { 1, x - r * w, y - r * .74f, z + .1f, 0, 0, 0x00c0ffd8 }, q = { 1, x + r * w, y - r * .74f, z + .1f, 0, 0, 0x00c0ffd8 }; tri(&o, &p, &q);
        for (int pass = 0; pass < 2; pass++) for (int i = 0; i < (pass ? 16 : d.nman); i++) { float px, pz; uint32_t col; if (!pass) { const Man *m = &men[i]; if (m->state == A_OFF || m->state == A_DEAD) continue; int in = m->tag || m->friend_ || (m->state == A_FIGHT && m->sees); if (!in) continue; px = m->x; pz = m->z; col = m->friend_ ? 0xff60a8ff : m->state == A_FIGHT ? 0xffff3828 : m->state == A_SUSPECT || m->state == A_SEARCH ? 0xffffc030 : 0xff50e060; }
            else { const int w_ = i < 8 ? d.mates[i] : d.marks[i - 8]; if (w_ >= d.nthing) continue; float p_[3] = { 0 }; world_place(w_ + 1, p_, NULL); px = p_[0]; pz = p_[2]; col = i < 8 ? 0xff60a8ff : 0xffffc030; }
            const float dx = px - g.x, dz = pz - g.z; float e = (dx * c + dz * s) * k, f = (dx * s - dz * c) * k; const float l = fsqrt(e * e + f * f + 1e-4f); if (l > r * 2.6f) continue; if (l > r - 3) { e *= (r - 3) / l; f *= (r - 3) / l; } dot(x + e, y - f, 5, 0xc0000000, z + .15f); dot(x + e, y - f, 3.6f, col, z + .2f); }
        const V a = { 1, x, y - 6, z + .3f, 0, 0, WHITE }, b = { 1, x + 4.5f, y + 5, z + .3f, 0, 0, WHITE }, c_ = { 1, x - 4.5f, y + 5, z + .3f, 0, 0, WHITE }; tri(&a, &b, &c_); }
    const uint32_t edge = d.alarm > .95f ? 0xffff3828 : d.alarm > .4f ? 0xffffc030 : 0xff70c8a0; ring(x, y, r - 1, r + 2.5f, edge, edge, z + .35f); ring(x, y, r + 2.5f, r + 7, 0x80000000, 0x00000000, z + .35f); letters_from(z + .5f);
}
static int upset(void) { return soft_mem && (d.blur > .04f || d.radial > .04f || d.daze > .05f || fmaxf(d.alien, d.jam) > .1f); }
/* the small picture made large: several times, a little beside each other or each larger than the one before; in strips where the picture breaks up */
static void copy_(float cx, float cy, float dx, float dy, float s, uint32_t c, int torn) {
    const float z = .5f, um = (float)SOFTW / 256, vm = (float)SOFTH / 256; if (!torn) { const float x0 = cx - cx * s + dx, y0 = cy - cy * s + dy, x1 = x0 + W * s, y1 = y0 + H * s; const V t[4] = { { 1, x0, y0, z, 0, 0, c }, { 1, x1, y0, z, um, 0, c }, { 1, x1, y1, z, um, vm, c }, { 1, x0, y1, z, 0, vm, c } }; quad(&t[0], &t[1], &t[2], &t[3]); return; }
    for (float y = 0; y < H;) { const float h = 8 + (float)(rand() & 31), e = fminf(y + h, H), off = (rand() & 3) ? 0 : (float)((rand() & 63) - 32) * (float)torn * .02f; const V t[4] = { { 1, off - 4, y, z, 0, y / H * vm, c }, { 1, W + off + 4, y, z, um, y / H * vm, c }, { 1, W + off + 4, e, z, um, e / H * vm, c }, { 1, off - 4, e, z, 0, e / H * vm, c } }; quad(&t[0], &t[1], &t[2], &t[3]); y = e; }
}

/* ------------------------------------------------------------- frame */
static void eye(void) {
    float s = d.shake; if (d.film_eye) {
        for (int k = 0; k < 3; k++) { cam[k] = d.eye[k]; D[k] = d.look[k]; U[k] = d.up[k]; } R[0] = D[1] * U[2] - D[2] * U[1]; R[1] = D[2] * U[0] - D[0] * U[2]; R[2] = D[0] * U[1] - D[1] * U[0]; const float w = d.fov > 5 && d.fov < 150 ? d.fov : 60; F = 240 / tanf(w * PI / 360); FAR = 1500; look(); return; }
    FAR = 1350; F = 400 * (d.glass ? demo_magnifies() : 1 + d.zoom * (demo_magnifies() - 1)); { static float f; if (f < 100 || d.zoom > .02f) f = F; else f += (F - f) * .35f; if (d.glass || d.part[g.tool] & 32) { static float s_ = 400; s_ += (F - s_) * .35f; F = s_; } } float swx, swy; demo_sway(&swx, &swy); const float p = g.pitch + swy + g.kick * .008f + s * sinf(now * 47) * .1f, yaw = g.yaw + swx + s * sinf(now * 39) * .08f, roll = g.state == G_LOST ? fminf(g.over, .7f) : sinf(g.bob) * .003f, sy = sinf(yaw), cy = cosf(yaw), sp = sinf(p), cp = cosf(p), sr = sinf(roll), cr = cosf(roll);
    cam[0] = g.x; cam[1] = g.y + g.eye + fabsf(sinf(g.bob)) * .05f; cam[2] = g.z; D[0] = sy * cp; D[1] = sp; D[2] = -cy * cp; const float r[3] = { cy, 0, sy }, u[3] = { -sy * sp, cp, cy * sp }; for (int k = 0; k < 3; k++) { R[k] = r[k] * cr + u[k] * sr; U[k] = u[k] * cr - r[k] * sr; }
    if (d.car >= 0) { const Thing *c = &d.things[d.car]; const float back = 7 + d.balls[d.car].r * .5f; float o[3] = { c->m[3], c->m[7] + 2.4f, c->m[11] }, v[3] = { -D[0], .16f - D[1] * .8f, -D[2] }; const float l = 1 / fsqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); for (int k = 0; k < 3; k++) v[k] *= l; float far = back; for (float a = 1; a < back; a += 1) if (ground(o[0] + v[0] * a, o[2] + v[2] * a) > o[1] + v[1] * a - .5f) { far = a; break; } for (int k = 0; k < 3; k++) cam[k] = o[k] + v[k] * far; }
    look();
}
#ifdef TOUR
static uint64_t clock_at; static uint32_t spent[13], count[13]; static int clocked, tris_at;
#define DONE(k) do { const uint64_t t_ = timer_us_gettime64(); if (k) { spent[k] += (uint32_t)(t_ - clock_at); count[k] += (uint32_t)(stat_tris - tris_at); } tris_at = stat_tris; clock_at = timer_us_gettime64(); } while (0)
#else
#define DONE(k) ((void)0)
#endif
#define GOAL 26.f                                        /* ms: what a picture may cost, so that a steady 30 a second are left; the rest goes into more plants, seen from farther away */
static float last_ = 10;
void stage_frame(void (*over)(void)) {
    now = g.t; const int was = stat_tris; stat_tris = 0; nlater = 0; letters_first(); const uint64_t t0 = timer_us_gettime64(); many += was > 23800 ? -900 : was < 22500 ? 120 : 0; if (many > MANY) many = MANY; if (many < 12000) many = 12000; reach += was > MANY - 4000 ? -.08f : last_ > GOAL + 4 ? -.03f : last_ > GOAL ? -.008f : last_ < GOAL - 2 ? .004f : 0; reach = clampf(reach, .3f, 1.5f); { static float ox, oy, oz; const float dx = cam[0] - ox, dy = cam[1] - oy, dz = cam[2] - oz; fresh = fresh > 0 ? fresh - 1 : 0; if (dx * dx + dy * dy + dz * dz > 15 * 15) fresh = 2; ox = cam[0]; oy = cam[1]; oz = cam[2]; turn = (turn + 1) & 7; } daylight(); screen = upset() ? (float)SOFTW / W : 1; eye(); const int car = d.car; mine = car; if (car >= 0) d.car = -1;        /* seen from behind, so it is drawn */
    gust += ((.75f + .45f * sinf(now * .23f) + .25f * sinf(now * .71f)) - gust) * .03f; DONE(0); find_plants(); DONE(1); const float soft = d.blur, zoomed = fmaxf(d.radial, d.daze * .8f); const int torn = (int)(fmaxf(d.alien, d.jam) * 100), small_ = screen < 1; uint32_t waited = 0; if (small_) pvr_scene_begin_rtt(soft_mem, SOFTW, SOFTH, SOFTW); else pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY); sky(); DONE(2); lands(); DONE(3); scenery(); animals(); DONE(4); solid_plants(); DONE(5); people(0); DONE(6); d.car = car; if (!d.film_eye && g.state == G_PLAY) in_hand(0); pvr_list_finish(); DONE(7);
    pvr_list_begin(PVR_LIST_PT_POLY); leaves(); far_woods(); tufts(); DONE(8); people(1); pvr_list_finish(); DONE(9);
    pvr_list_begin(PVR_LIST_TR_POLY); clouds(); grain(); if (!d.film_eye && g.state == G_PLAY) in_hand(1); DONE(10); water(); DONE(11); effects(); DONE(12);
#ifdef TOUR
    if (clocked == 58) memset(cost, 0, sizeof cost); if (clocked == 59) { int all = 0, n = 0; for (int k = 0; k < 700; k++) { all += cost[k][0]; n += cost[k][1] + cost[k][2]; } printf("AN models %d of %d:", n, all); for (int i = 0; i < 12; i++) { int b = 0; for (int k = 0; k < 700; k++) if (cost[k][0] > cost[b][0]) b = k; printf(" %d:%d/%d+%d", b, cost[b][0], cost[b][1], cost[b][2]); cost[b][0] = 0; } printf("\n"); }
    if (++clocked == 60) { static const char *const what[13] = { "", "find", "sky", "land", "scene", "trees", "men", "hand", "leaf", "men2", "grain", "water", "fx" }; printf("AN us"); for (int k = 1; k < 13; k++) { printf(" %s %d/%d", what[k], (int)(spent[k] / 60), (int)(count[k] / 60)); spent[k] = count[k] = 0; } printf(" all %d reach %.2f last %.1f\n", stat_tris, (double)reach, (double)last_); clocked = 0; }
#endif
    if (small_) { pvr_list_finish(); pvr_scene_finish(); const uint64_t t1 = timer_us_gettime64(); pvr_wait_ready(); waited = (uint32_t)(timer_us_gettime64() - t1); screen = 1; look(); pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY); head(&h_first); copy_(320, 240, 0, 0, 1, WHITE, torn); pvr_list_finish(); pvr_list_begin(PVR_LIST_TR_POLY); head(&h_more);
        for (int i = 1; i < 5; i++) { const float a = (float)i * 1.57f + .6f, o = 1.5f + soft * 5; copy_(320, 240, zoomed > soft ? 0 : cosf(a) * o, zoomed > soft ? 0 : sinf(a) * o, 1 + zoomed * .035f * (float)i, (uint32_t)(255 / (i + 1)) << 24 | 0xffffff, 0); } }
    lens(); upsets(); if (!d.film_eye && g.state == G_PLAY) glasses(); if (!d.film_eye && g.state == G_PLAY) goggles(); DONE(0); over(); DONE(12); pvr_list_finish(); pvr_scene_finish(); last_ = last_ * .7f + (float)(timer_us_gettime64() - t0 - waited) * .0003f;
}
