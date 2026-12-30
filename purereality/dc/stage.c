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
#define FAR 9000.f
#define STEPS 64
#define SQ ((pvr_vertex_t *)0xe0000000)
typedef struct { float x, y, z, w; uint32_t c; } T;     /* x and y already on the screen if z >= NEAR */
int stage_vertices; int stage_cost[4];     /* points of what is near, far, people, sky and letters */
static Scene *s; static const uint8_t *letters; static pvr_poly_hdr_t *hdr[2], h_sky, h_text, h_flat, h_shade; static T *t; static T *room; static uint32_t roomy; enum { ROOM = 24000 };     /* t: the points now in work, one of the places in room */
static float (*pos)[3], (*nrm)[3]; static uint32_t (*lit)[STEPS];
static float eye[3], ax[3], ay[3], az[3]; static const float zoom = 520; static T **kept; enum { PEOPLE = 64 }; static int16_t *sight; static uint8_t *less; static int nsight; static float *away; enum { MOST = 45000 };       /* points in one picture; what is far falls away first */
static int nearer(const void *a, const void *b) { float d = away[*(const int16_t *)a] - away[*(const int16_t *)b]; return (d > 0) - (d < 0); }
static float sky_c[5][3]; static const float sky_day[5][3] = { { .52f, .58f, .62f }, { .74f, .80f, .84f }, { .62f, .74f, .86f }, { .34f, .52f, .80f }, { .22f, .40f, .72f } };

static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void norm(float *a) { float l = dot(a, a); if (l > 0) { l = 1 / sqrtf(l); for (int i = 0; i < 3; i++) a[i] *= l; } }
static void cross(float *o, const float *a, const float *b) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
void stage_look(const float *from, const float *at) { const float up[3] = { 0, 0, 1 }; for (int i = 0; i < 3; i++) { eye[i] = from[i]; az[i] = at[i] - from[i]; } norm(az); cross(ax, up, az); norm(ax); cross(ay, az, ax); }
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

static void clipped(const T *const *p, const float (*uv)[2], const uint16_t *i) {       /* a triangle that reaches behind the camera */
    float q[4][5]; uint32_t c = p[0]->c; int m = 0;
    for (int k = 0; k < 3; k++) {
        const T *a = p[k], *b = p[(k + 1) % 3]; const float *u = uv[i[k]], *v = uv[i[(k + 1) % 3]]; int in = a->z >= NEAR, on = b->z >= NEAR;
        float ax_ = in ? (a->x - 320) * a->z : a->x, ay_ = in ? (240 - a->y) * a->z : a->y, bx = on ? (b->x - 320) * b->z : b->x, by = on ? (240 - b->y) * b->z : b->y;
        if (in) { q[m][0] = ax_; q[m][1] = ay_; q[m][2] = a->z; q[m][3] = u[0]; q[m++][4] = u[1]; }
        if (in != on) { float f = (NEAR - a->z) / (b->z - a->z); q[m][0] = ax_ + (bx - ax_) * f; q[m][1] = ay_ + (by - ay_) * f; q[m][2] = NEAR; q[m][3] = u[0] + (v[0] - u[0]) * f; q[m++][4] = u[1] + (v[1] - u[1]) * f; }
    }
    static const int order[2][4] = { { 0, 1, 2, 0 }, { 0, 1, 3, 2 } }; for (int k = 0; k < m; k++) { float *a = q[order[m == 4][k]], w = 1 / a[2]; put(320 + a[0] * w, 240 - a[1] * w, w, a[3], a[4], c, k == m - 1); }
}
/* the points are in t, their brightness as a step in c. Bands end with ffff */
static void bands(const Mesh *m, const uint32_t *use, int list, int cut, int mirrored) {
    for (uint32_t k = 0; k < m->nparts; k++) {
        int f = s->material[use[k]].flags; if ((f & (ALPHA | ADD) ? 2 : f & MASKED ? 1 : 0) != list) continue;
        const uint32_t *l = lit[use[k]]; const uint16_t *w = m->part[k].w, *end = w + m->part[k].n; const float (*uv)[2] = m->uv; header(&hdr[mirrored][use[k]]);
        if (!cut) { while (w < end) { band(t, uv, l, w); while (*w++ != 0xffff); } continue; }
        while (w < end) {
            const uint16_t *e = w, *from = w; int whole = 1; while (*e != 0xffff) whole &= t[*e++].z >= NEAR;
            if (whole) band(t, uv, l, w);
            else for (; w + 2 < e; w++) { T q[3] = { t[w[0]], t[w[1]], t[w[2]] }; const T *p[3] = { q, q + 1, q + 2 }; const uint16_t *o = w; uint16_t back[3] = { w[1], w[0], w[2] }; if ((w - from) & 1) { T x = q[0]; q[0] = q[1]; q[1] = x; o = back; } int n = 0; for (int i = 0; i < 3; i++) { n += q[i].z >= NEAR; q[i].c = l[q[i].c]; } if (n == 3) for (int i = 0; i < 3; i++) put(q[i].x, q[i].y, q[i].w, uv[o[i]][0], uv[o[i]][1], q[i].c, i == 2); else if (n) clipped(p, uv, o); }
            w = e + 1;
        }
    }
}
/* m: from the model into the world; lamp: the light as the model sees it, for directions of length 127 */
static void points(const Mesh *m, const float (*k)[4], const float (*own)[3], const float (*dir)[3]) {
    float d[3] = { k[0][3] - eye[0], k[1][3] - eye[1], k[2][3] - eye[2] }, lamp[3]; static matrix_t v __attribute__((aligned(8)));     /* columns one after the other */
    for (int j = 0; j < 3; j++) { float c[3] = { k[0][j], k[1][j], k[2][j] }, l = sqrtf(dot(c, c)); v[j][0] = dot(c, ax) * zoom; v[j][1] = dot(c, ay) * zoom; v[j][2] = dot(c, az); v[j][3] = 0; l = l > 0 ? 1 / l : 0; lamp[j] = (-dot(c, s->light) * .86f + c[2] * .14f) * l * (own ? STEPS / 2 - 1 : (STEPS / 2 - 1) / 127.f); }
    v[3][0] = dot(d, ax) * zoom; v[3][1] = dot(d, ay) * zoom; v[3][2] = dot(d, az); v[3][3] = 1; mat_load(&v);
    const float *p = own ? own[0] : m->pos[0]; T *o = t;
    for (uint32_t i = 0; i < m->n; i++, p += 3, o++) {
        float x = p[0], y = p[1], z = p[2], w = 1; mat_trans_nodiv(x, y, z, w); (void)w; __builtin_prefetch(p + 16);
        if (z >= NEAR) { float q = 1 / z; o->x = 320 + x * q; o->y = 240 - y * q; o->w = q; } else { o->x = x; o->y = y; } o->z = z;
        float b = own ? dir[i][0] * lamp[0] + dir[i][1] * lamp[1] + dir[i][2] * lamp[2] : m->nrm[i][0] * lamp[0] + m->nrm[i][1] * lamp[1] + m->nrm[i][2] * lamp[2]; int c = (int)(b + STEPS / 2); o->c = c < 0 ? 0 : c >= STEPS ? STEPS - 1 : c;
    }
}
static int visible(const float *c, float r, float *far) {
    float d[3] = { c[0] - eye[0], c[1] - eye[1], c[2] - eye[2] }, z = dot(d, az); *far = z; if (z < NEAR - r || z - r > FAR) return 0;
    float x = fabsf(dot(d, ax)), y = fabsf(dot(d, ay)); return x * zoom - 322 * z < r * 612 && y * zoom - 242 * z < r * 574;     /* the edges of the picture are planes through the eye */
}
static void sky(void) {
    static const float el[5] = { -1.5f, .0f, .12f, .5f, 1.5f }; header(&h_sky);
    for (int j = 0; j < 4; j++) for (int i = 0; i < 24; i++) { float o[4][3]; int ok = 1; for (int k = 0; k < 4; k++) { float a = (i + (k & 1)) * PI / 12, e = el[j + (k > 1)], d[3] = { 9500 * cosf(a) * cosf(e), 9500 * sinf(a) * cosf(e), 9500 * sinf(e) }; o[k][0] = dot(d, ax) * zoom; o[k][1] = dot(d, ay) * zoom; o[k][2] = dot(d, az); ok &= o[k][2] > 200; } if (ok) for (int k = 0; k < 4; k++) { float w = 1 / o[k][2]; const float *q = sky_c[j + (k > 1)]; put(320 + o[k][0] * w, 240 - o[k][1] * w, w, 0, 0, 0xff000000 | rgb(q[0], q[1], q[2]), k == 3); } }
}
static void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t c) { put(x0, y1, 10, u0, v1, c, 0); put(x0, y0, 10, u0, v0, c, 0); put(x1, y1, 10, u1, v1, c, 0); put(x1, y0, 10, u1, v0, c, 1); }
void stage_box(float x0, float y0, float x1, float y1, uint32_t c) { header(&h_flat); quad(x0, y0, x1, y1, 0, 0, 0, 0, c); }
int stage_wide(const char *q, int n) { int w = 0; while (n-- && *q) w += ((const uint16_t *)letters)[4 * (uint8_t)*q++ + 2]; return w; }
void stage_text(float x, float y, uint32_t c, const char *q, int n) {
    header(&h_text);
    while (n-- && *q) { const uint16_t *l = (const uint16_t *)letters + 4 * (uint8_t)*q++; float u = l[0], v = l[1], w = l[2] + 3; if (l[2]) { quad(x + 1, y + 1, x + 1 + w, y + 27, u / 512, v / 256, (u + w) / 512, (v + 26) / 256, 0xc0000000); quad(x, y, x + w, y + 26, u / 512, v / 256, (u + w) / 512, (v + 26) / 256, c); } x += l[2]; }
}
static void spot(const float *at, float r) {                /* a soft shadow below somebody */
    for (int i = 0; i < 10; i++) { float q[3][3]; int ok = 1; for (int k = 0; k < 3; k++) { float a = (i + (k == 2)) * PI / 5, d[3] = { at[0] + (k ? r * cosf(a) : 0) - eye[0], at[1] + (k ? r * sinf(a) : 0) - eye[1], at[2] + 2 - eye[2] }; q[k][0] = dot(d, ax) * zoom; q[k][1] = dot(d, ay) * zoom; q[k][2] = dot(d, az); ok &= q[k][2] > NEAR; } if (ok) for (int k = 0; k < 3; k++) { float w = 1 / q[k][2]; put(320 + q[k][0] * w, 240 - q[k][1] * w, w * 1.004f, 0, 0, k ? 0 : 0x70000000, k == 2); } }
}
void stage_draw(Person *p, int n, void (*over)(void)) {
    static const float still[3][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } }; float z; static float ease = 1; static uint64_t work; nsight = 0; ease *= work > 30500 ? .95f : work < 27000 ? 1.01f : 1; ease = ease > 1 ? 1 : ease < .3f ? .3f : ease;     /* heavy views: simple models sooner, so that 30 pictures stay */ stage_vertices = 0; memset(stage_cost, 0, sizeof stage_cost);
    for (uint32_t i = 0; i < s->nplaced; i++) { const Placed *q = &s->placed[i]; if (visible(q->middle, q->reach, &z) && z - q->reach < q->seen * (.25f + .75f * ease)) { away[i] = z - q->reach; less[i] = away[i] > q->far * ease; sight[nsight++] = i; } }
    qsort(sight, nsight, 2, nearer);
    pvr_wait_ready(); work = timer_us_gettime64(); pvr_scene_begin(); sq = SQ; roomy = 0;
    if (n > PEOPLE) n = PEOPLE; for (int j = 0; j < nsight + n; j++) kept[j] = NULL;
    for (int list = 0; list < 3; list++) {
        static const int kind[3] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY }; pvr_list_begin(kind[list]); if (!list) sky();
        for (int j = 0; j < nsight; j++) {
            const Placed *q = &s->placed[sight[j]]; if (!(q->lists & 1 << list) || (stage_vertices > MOST && !kept[j])) continue;
            int f = less[sight[j]], had = stage_vertices; const Mesh *m = &s->mesh[q->mesh[f]]; if (kept[j]) t = kept[j]; else { t = room + (roomy + m->n <= ROOM ? roomy : ROOM); points(m, q->m, NULL, NULL); if (roomy + m->n <= ROOM) { kept[j] = t; roomy += m->n; } }
            bands(m, q->use[f], list, away[sight[j]] < NEAR, q->mirrored); stage_cost[f] += stage_vertices - had;
        }
        for (int j = 0; j < n; j++) {
            const Person *q = &p[j]; if (q->figure < 0 || q->figure >= (int)s->nfigures) continue;
            float c[3] = { q->at[0], q->at[1], q->at[2] + 90 }; if (!visible(c, 130, &z) || z > 4500) continue;
            const Figure *f = &s->figure[q->figure]; int d = z > 600, use = 0, had = stage_vertices; const Skin *k = &f->skin[d]; for (uint32_t i = 0; i < k->mesh.nparts; i++) { int g = s->material[k->use[i]].flags; use |= (g & (ALPHA | ADD) ? 2 : g & MASKED ? 1 : 0) == list; }
            if (use) {
                T **g = &kept[nsight + j]; if (*g) t = *g; else { t = room + (roomy + k->mesh.n <= ROOM ? roomy : ROOM); figure_pose(f, d, q->time, q->way, q->walk, q->at, q->turn - PI / 2, pos, nrm); points(&k->mesh, still, (const float (*)[3])pos, (const float (*)[3])nrm); if (roomy + k->mesh.n <= ROOM) { *g = t; roomy += k->mesh.n; } }
                bands(&k->mesh, k->use, list, z < 150, 0); stage_cost[2] += stage_vertices - had;
            }
            if (list == 2) { header(&h_shade); spot(q->at, 38); }
        }
        if (list == 2 && over) over();
        pvr_list_finish();
    }
    pvr_scene_finish(); work = timer_us_gettime64() - work;
}
static float soft(float a, float b, float x) { x = (x - a) / (b - a); x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }
void stage_hour(float h) {                              /* sun, sky and fog as they are at this time */
    static const float dusk[5][3] = { { .30f, .24f, .26f }, { .86f, .56f, .40f }, { .66f, .48f, .52f }, { .30f, .32f, .52f }, { .16f, .20f, .40f } }, night[5][3] = { { .03f, .04f, .07f }, { .07f, .09f, .16f }, { .05f, .07f, .14f }, { .03f, .04f, .10f }, { .02f, .03f, .07f } };
    float day = soft(5.2f, 7.6f, h) * (1 - soft(18, 20.6f, h)), red = soft(4.9f, 6.2f, h) * (1 - soft(6.6f, 8.6f, h)) + soft(16.6f, 18.6f, h) * (1 - soft(19.2f, 20.8f, h));
    for (int j = 0; j < 5; j++) for (int k = 0; k < 3; k++) { float c = night[j][k] + (sky_day[j][k] - night[j][k]) * day; sky_c[j][k] = c + (dusk[j][k] - c) * red * .8f; }
    float sun[3] = { (.10f + .56f * day) * (1 + .15f * red), (.11f + .53f * day) * (1 - .10f * red), (.16f + .44f * day) * (1 - .32f * red) }, all[3] = { .17f + .33f * day, .19f + .33f * day, .29f + .26f * day };
    for (uint32_t i = 0; i < s->nmaterials; i++) {
        const Material *m = &s->material[i]; float col[3] = { (m->colour >> 16 & 255) / 255.f, (m->colour >> 8 & 255) / 255.f, (m->colour & 255) / 255.f }; uint32_t a = m->flags & (ALPHA | ADD) && m->texture < 0 ? 0x90000000 : 0xff000000;
        for (int k = 0; k < STEPS; k++) { float d = (k - STEPS / 2) / (STEPS / 2.f), l = d > 0 ? d : 0, low = 1 + .28f * d; lit[i][k] = a | (m->flags & UNLIT ? rgb(col[0], col[1], col[2]) : rgb(col[0] * (all[0] * low + sun[0] * l * s->light_colour[0]), col[1] * (all[1] * low + sun[1] * l * s->light_colour[1]), col[2] * (all[2] * low + sun[2] * l * s->light_colour[2]))); }
    }
    pvr_fog_table_color(1, sky_c[1][0], sky_c[1][1], sky_c[1][2]); pvr_fog_table_linear(3500, FAR);
}
const char *stage_init(Scene *scene, const uint8_t *font) {
    s = scene; letters = font; pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1536 * 1024, 0, 0, 0, 3, 0 }; pvr_init(&p); pvr_poly_cxt_t c;
    uint32_t n = 0; for (uint32_t i = 0; i < s->nmeshes; i++) if (s->mesh[i].n > n) n = s->mesh[i].n; uint32_t f = 0; for (uint32_t i = 0; i < s->nfigures; i++) if (s->figure[i].skin[0].mesh.n > f) f = s->figure[i].skin[0].mesh.n; if (f > n) n = f;
    pvr_ptr_t *tex = calloc(s->ntextures + 1, sizeof *tex); for (int k = 0; k < 2; k++) hdr[k] = memalign(32, (s->nmaterials + 1) * sizeof **hdr); room = memalign(32, (n + 1 + ROOM) * sizeof *t); kept = malloc((s->nplaced + PEOPLE) * sizeof *kept); pos = malloc((f + 1) * 12); nrm = malloc((f + 1) * 12); lit = malloc((s->nmaterials + 1) * sizeof *lit); sight = malloc((s->nplaced + 1) * 2); less = malloc(s->nplaced + 1); away = malloc((s->nplaced + 1) * 4);
    if (!tex || !hdr[0] || !hdr[1] || !room || !kept || !pos || !nrm || !lit || !sight || !less || !away) return "out of memory";
    for (uint32_t i = 0; i < s->ntextures; i++) { const Texture *x = &s->texture[i]; uint32_t b = (x->bytes + 31) & ~31; if (!(tex[i] = pvr_mem_malloc(b))) return "the textures do not fit"; pvr_txr_load(x->data, tex[i], b); }
    static const uint32_t form[3] = { PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB4444, PVR_TXRFMT_ARGB1555 };
    for (uint32_t i = 0; i < s->nmaterials; i++) {
        const Material *m = &s->material[i]; int tr = m->flags & (ALPHA | ADD), list = tr ? PVR_LIST_TR_POLY : m->flags & MASKED ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY; 
        if (m->texture >= 0) { const Texture *x = &s->texture[m->texture]; pvr_poly_cxt_txr(&c, list, form[x->form] | PVR_TXRFMT_TWIDDLED | (x->squeezed ? PVR_TXRFMT_VQ_ENABLE : 0), x->size, x->size, tex[m->texture], PVR_FILTER_BILINEAR); c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = tr || m->flags & MASKED ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; } else pvr_poly_cxt_col(&c, list);
        c.gen.fog_type = PVR_FOG_TABLE; if (m->flags & ADD) c.blend.dst = PVR_BLEND_ONE;
        for (int k = 0; k < 2; k++) { c.gen.culling = m->flags & BOTH ? PVR_CULLING_NONE : k ? PVR_CULLING_CCW : PVR_CULLING_CW; pvr_poly_compile(&hdr[k][i], &c); }
    }
    free(tex); pvr_poly_cxt_col(&c, PVR_LIST_OP_POLY); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; pvr_poly_compile(&h_sky, &c);
    pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.write = PVR_DEPTHWRITE_DISABLE; pvr_poly_compile(&h_shade, &c); c.depth.comparison = PVR_DEPTHCMP_ALWAYS; pvr_poly_compile(&h_flat, &c);
    pvr_ptr_t x = pvr_mem_malloc(512 * 256 * 2); if (!x) return "the letters do not fit"; pvr_txr_load(font + 2048, x, 512 * 256 * 2); pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED, 512, 256, x, PVR_FILTER_BILINEAR); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.depth.comparison = PVR_DEPTHCMP_ALWAYS; pvr_poly_compile(&h_text, &c);
stage_hour(12); return NULL;
}
