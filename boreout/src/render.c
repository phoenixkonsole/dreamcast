/* Drawing with the PowerVR2: segments of the track near the player, cars, letters of the console's own font. GPL v3 */
#include <kos.h>
#include <dc/biosfont.h>
#include <dc/fmath.h>
#include <dc/matrix.h>
#include <stdlib.h>
#include <string.h>
#include "render.h"
#define NEARZ .4f
#define FARTHEST 420.0f
#define NEAREST 190.0f
#define VERTEX_KB 1536
#define MOST (VERTEX_KB * 1024 / 32 - 6000)           /* corners of the land: more would run over the memory of the chip. The rest is for cars and letters */
#define NMODEL 8
#define MAXTEX 256
typedef struct { float x, y, z, w, u, v; uint32_t c; } TV;
typedef struct { const CarHead *h; pvr_poly_hdr_t head[8]; pvr_ptr_t mem; uint32_t paint; float reach; int guest; } Model;
extern int stat_verts; int view_kind, stat_tris; uint64_t render_began; static Model models[NMODEL]; static int model_of[NCAR]; static TV *cache; static uint32_t ncache;
static pvr_poly_hdr_t heads[MAXTEX], flat, flat_tr, letters; static pvr_ptr_t texmem, fontmem; static matrix_t view __attribute__((aligned(32))); static float eye[3], F = 430, camyaw, side_x, side_y;
static const char *base(const TrackHead *t) { return (const char *)t; }

static float reach_ = FARTHEST;                          /* how far one sees: follows the time a picture takes */
int stat_sent;
static inline void emit(uint32_t flags, const TV *t) { pvr_vertex_t *o = pvr_dr_target(); stat_sent++; o->flags = flags; o->x = t->x; o->y = t->y; o->z = t->z; o->u = t->u; o->v = t->v; o->argb = t->c; o->oargb = 0; pvr_dr_commit(o); }
static void head(const pvr_poly_hdr_t *h) { pvr_prim(h, sizeof *h); }
static uint32_t mix(uint32_t a, uint32_t b, float t) { uint32_t r = 0; for (int s = 0; s < 32; s += 8) { float p = a >> s & 255, q = b >> s & 255; r |= (uint32_t)(p + (q - p) * t) << s; } return r; }
static inline void project(float px, float py, float pz, TV *t) {
    register float x __asm__("fr12") = px, y __asm__("fr13") = py, z __asm__("fr14") = pz, w __asm__("fr15") = 1; __asm__("ftrv xmtrx, fv12" : "+f"(x), "+f"(y), "+f"(z), "+f"(w));
    t->w = w; if (w < NEARZ) { t->x = x; t->y = y; t->z = 0; return; } float k = frsqrt(w); k *= k; t->x = x * k; t->y = y * k; t->z = k;
}
static __attribute__((noinline)) void cut(const TV *a, const TV *b, const TV *c) {      /* a triangle partly behind the eye */
    const TV *p[3] = { a, b, c }; TV o[5]; int n = 0;
    for (int i = 0; i < 3; i++) {
        TV s = *p[i], e = *p[(i + 1) % 3]; if (s.z != 0) { s.x *= s.w; s.y *= s.w; } if (e.z != 0) { e.x *= e.w; e.y *= e.w; }
        if (s.w >= NEARZ) o[n++] = s;
        if ((s.w >= NEARZ) != (e.w >= NEARZ)) { float q = (NEARZ - s.w) / (e.w - s.w); o[n++] = (TV){ s.x + (e.x - s.x) * q, s.y + (e.y - s.y) * q, 0, NEARZ, s.u + (e.u - s.u) * q, s.v + (e.v - s.v) * q, mix(s.c, e.c, q) }; }
    }
    for (int i = 0; i < n; i++) { float k = 1 / o[i].w; o[i].x *= k; o[i].y *= k; o[i].z = k; }
    for (int i = 2; i < n; i++) { emit(PVR_CMD_VERTEX, &o[0]); emit(PVR_CMD_VERTEX, &o[i - 1]); emit(PVR_CMD_VERTEX_EOL, &o[i]); stat_tris++; }
}
static inline int off(const TV *a, const TV *b, const TV *c) { return (a->x < 0 && b->x < 0 && c->x < 0) || (a->x > 640 && b->x > 640 && c->x > 640) || (a->y < 0 && b->y < 0 && c->y < 0) || (a->y > 480 && b->y > 480 && c->y > 480); }
/* rows of triangles. whole: nothing of them is behind the eye, so they go to the chip as they are; it cuts at the edges of the screen */
static void rows(const TV *t, const uint16_t *i, int n, int whole) {
    if (whole) { stat_tris += n; while (n--) { const int k = *i++; if (k & 0x8000) stat_tris -= 2; emit(k & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t[k & 0x7fff]); } return; }
    const TV *a = 0, *b = 0; int have = 0;
    while (n--) {
        const int k = *i++; const TV *c = &t[k & 0x7fff];
        if (have >= 2) {
            if (a->z != 0 && b->z != 0 && c->z != 0) { if (!off(a, b, c)) { emit(PVR_CMD_VERTEX, a); emit(PVR_CMD_VERTEX, b); emit(PVR_CMD_VERTEX_EOL, c); stat_tris++; } }
            else if (a->z != 0 || b->z != 0 || c->z != 0) cut(a, b, c);
        }
        a = b; b = c; have = k & 0x8000 ? 0 : have + 1;
    }
}
static void look(const float *from, const float *to) {
    float d[3], r[3], u[3], l = 0; for (int k = 0; k < 3; k++) { eye[k] = from[k]; d[k] = to[k] - from[k]; l += d[k] * d[k]; } l = 1 / sqrtf(l); for (int k = 0; k < 3; k++) d[k] *= l;
    l = 1 / sqrtf(d[0] * d[0] + d[2] * d[2]); r[0] = d[2] * l; r[1] = 0; r[2] = -d[0] * l; u[0] = d[1] * r[2]; u[1] = d[2] * r[0] - d[0] * r[2]; u[2] = -d[1] * r[0]; float dc = 0, rc = 0, uc = 0; for (int k = 0; k < 3; k++) { dc += d[k] * from[k]; rc += r[k] * from[k]; uc += u[k] * from[k]; }
    for (int k = 0; k < 3; k++) { view[k][0] = 320 * d[k] + F * r[k]; view[k][1] = 240 * d[k] - F * u[k]; view[k][2] = 0; view[k][3] = d[k]; } view[3][0] = -(320 * dc + F * rc); view[3][1] = -(240 * dc - F * uc); view[3][2] = 0; view[3][3] = -dc;
}
static void camera(float dt) {
    const Car *c = &cars[0]; camyaw = wrap(camyaw + wrap(c->yaw - camyaw) * fminf(1, dt * 7)); F = 430 - fabsf(c->vf) * 1.3f - (c->burning ? 40 : 0); float a = view_kind == V_BUMPER ? c->yaw : camyaw, fx = sinf(a), fz = cosf(a), back = view_kind == V_BUMPER ? -1 : view_kind == V_FAR ? 8 : 5.6f, up = view_kind == V_BUMPER ? .8f : view_kind == V_FAR ? 2.7f : 1.8f;
    float p = c->pitch * back, from[3] = { c->x - fx * back, c->y + up - p, c->z - fz * back }, to[3] = { c->x + fx * 9, c->y + .8f + c->pitch * 9, c->z + fz * 9 }; look(from, to);
}
int render_reach(void) { return (int)reach_; }
static int seen(const ChunkRec *s, float *w) {
    float dx = s->mid[0] - eye[0], dy = s->mid[1] - eye[1], dz = s->mid[2] - eye[2]; *w = dx * view[0][3] + dy * view[1][3] + dz * view[2][3]; if (*w < NEARZ - s->r || *w > reach_ + s->r || s->r * F < *w * 2) return 0;      /* behind, too far, or a few points of the screen */
    float x = dx * view[0][0] + dy * view[1][0] + dz * view[2][0] - 320 * *w, y = dx * view[0][1] + dy * view[1][1] + dz * view[2][1] - 240 * *w; return fabsf(x) - *w * 320 < s->r * side_x && fabsf(y) - *w * 240 < s->r * side_y;
}
static void place(const float m[3][3], const float *at, float scale) { static matrix_t k __attribute__((aligned(32))); for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) k[i][j] = m[i][j] * scale; k[i][3] = 0; k[3][i] = at[i]; } k[3][3] = 1; mat_load(&view); mat_apply(&k); }

static void draw_track(int kind) {
    const char *f = base(track); const ChunkRec *s = (const void *)(f + track->chunks); static const float one[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }; float w; side_x = sqrtf(F * F + 320 * 320); side_y = sqrtf(F * F + 240 * 240);
    for (uint32_t i = track->nchunk; i--; s++) {
        if (s->kind != kind || !seen(s, &w)) continue; if (stat_sent > MOST) return; place(one, s->at, 1 / 64.0f); const VertRec *v = (const VertRec *)(f + track->verts) + s->vert; TV *o = cache;
        for (int k = s->nvert; k--; v++, o++) { __builtin_prefetch(v + 4); project(v->p[0], v->p[1], v->p[2], o); o->u = v->uv[0] * (1 / 1024.0f); o->v = v->uv[1] * (1 / 1024.0f); o->c = v->c; }
        stat_verts += s->nvert; const BatchRec *b = (const BatchRec *)(f + track->batches) + s->batch; for (int k = s->nbatch; k--; b++) { head(&heads[b->tex]); rows(cache, (const uint16_t *)(f + track->index) + b->index, b->n, w - s->r > NEARZ); }
    }
}
static void draw_mesh(const Model *m, const MeshRec *r, const float turn[3][3], const float *at, int whole) {
    const char *f = (const char *)m->h; const CarBatch *b = (const CarBatch *)(f + m->h->batches) + r->batch; place(turn, at, 1 / 4096.0f);
    float l[3]; for (int k = 0; k < 3; k++) l[k] = (turn[k][0] * .3f + turn[k][1] * .8f - turn[k][2] * .5f) * (110 / 127.0f);
    for (uint32_t k = 0; k < r->nbatch; k++, b++) {
        const uint32_t c = b->color ? b->color : m->paint; const int cr = c >> 16 & 255, cg = c >> 8 & 255, cb = c & 255; head(b->tex < m->h->ntex ? &m->head[b->tex] : &flat);
        const CarVert *v = (const CarVert *)(f + m->h->verts) + b->vert; TV *o = cache;
        for (uint32_t j = b->nvert; j--; v++, o++) { __builtin_prefetch(v + 3); project(v->p[0], v->p[1], v->p[2], o); o->u = v->uv[0] * (1 / 1024.0f); o->v = v->uv[1] * (1 / 1024.0f); int q = 160 + (int)(v->n[0] * l[0] + v->n[1] * l[1] + v->n[2] * l[2]); q = q < 90 ? 90 : q > 256 ? 256 : q; o->c = 0xff000000 | (cr * q >> 8) << 16 | (cg * q >> 8) << 8 | cb * q >> 8; }
        rows(cache, (const uint16_t *)(f + m->h->index) + b->index, b->n, whole);
    }
}
static void draw_car(int n) {
    const Car *c = &cars[n]; const Model *m = &models[model_of[n]]; if (!c->n || !m->h || (n == 0 && view_kind == V_BUMPER)) return; const float R = m->reach;
    const float dx = c->x - eye[0], dy = c->y + 1 - eye[1], dz = c->z - eye[2], w = dx * view[0][3] + dy * view[1][3] + dz * view[2][3]; if (w < NEARZ - R || w > 260 || fabsf(dx * view[0][0] + dy * view[1][0] + dz * view[2][0] - 320 * w) - w * 320 > R * side_x) return;
    if (n && dy > -4.5f && dy < 2) { const float s = sinf(c->yaw), e = cosf(c->yaw); if (fabsf(dx * e - dz * s) < 1.7f && fabsf(dx * s + dz * e) < R + .3f) return; }       /* the eye is inside this one: a bus would hide the road */
    const uint32_t lod = n && w > 50 ? 2 : n && w > 16 ? 1 : 0; const float over = c->crash > 0 ? c->crash * PI : 0;
    const float sy = sinf(c->yaw), cy = cosf(c->yaw), pi_ = c->pitch + (c->crash > 0 ? sinf(c->crash * 3) * .5f : 0), sp = sinf(pi_), cp = cosf(pi_), sr = sinf(c->roll + over), cr = cosf(c->roll + over);
    float fw[3] = { sy * cp, sp, cy * cp }, rt[3] = { cy, 0, -sy }, up[3], t[3][3]; up[0] = fw[1] * rt[2] - fw[2] * rt[1]; up[1] = fw[2] * rt[0] - fw[0] * rt[2]; up[2] = fw[0] * rt[1] - fw[1] * rt[0];
    for (int k = 0; k < 3; k++) { t[0][k] = rt[k] * cr + up[k] * sr; t[1][k] = up[k] * cr - rt[k] * sr; t[2][k] = fw[k]; }
    const MeshRec *r = (const MeshRec *)((const char *)m->h + m->h->meshes); static float roll[NCAR]; const float lift = c->crash > 0 ? fabsf(sinf(c->crash * 2.4f)) * 1.2f : 0;
    for (uint32_t i = 0; i < m->h->nmesh; i++, r++) {
        if (r->lod != lod) continue; const float at[3] = { c->x + t[0][0] * r->at[0] + t[1][0] * r->at[1] + t[2][0] * r->at[2], c->y + lift + t[0][1] * r->at[0] + t[1][1] * r->at[1] + t[2][1] * r->at[2], c->z + t[0][2] * r->at[0] + t[1][2] * r->at[1] + t[2][2] * r->at[2] };
        const int whole = w - R > NEARZ; if (r->radius <= 0) { draw_mesh(m, r, t, at, whole); continue; }
        if (r->front) roll[n] = wrap(roll[n] + clampf(c->vf * TICK * .5f / r->radius, -1.5f, 1.5f)); float q[3][3]; const float s = sinf(roll[n]), e = cosf(roll[n]); memcpy(q, t, sizeof q); if (r->front) { const float a = sinf(c->steer), b = cosf(c->steer); for (int k = 0; k < 3; k++) { q[0][k] = t[0][k] * b - t[2][k] * a; q[2][k] = t[2][k] * b + t[0][k] * a; } }
        for (int k = 0; k < 3; k++) { const float a = q[1][k], b = q[2][k]; q[1][k] = a * e + b * s; q[2][k] = b * e - a * s; } draw_mesh(m, r, q, at, whole);
    }
}
static float front;                                      /* each thing on the screen lies a little nearer than the one before: the chip sorts by depth */
static void quad2(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t a, uint32_t b) { TV t[4] = { { x0, y1, front, 1, u0, v1, b }, { x0, y0, front, 1, u0, v0, a }, { x1, y1, front, 1, u1, v1, b }, { x1, y0, front, 1, u1, v0, a } }; for (int i = 0; i < 4; i++) emit(i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t[i]); }
void box(float x0, float y0, float x1, float y1, uint32_t a, uint32_t b) { front += .01f; head(&flat_tr); quad2(x0, y0, x1, y1, 0, 0, 0, 0, a, b); }
float text_width(float size, const char *s) { return strlen(s) * size * .5f; }
float text(float x, float y, float size, uint32_t c, const char *s) { front += .01f; head(&letters); for (; *s; s++, x += size * .5f) { int k = (uint8_t)*s - 33; if (k < 0 || k > 93) continue; float u = (k % 16) * 16 / 256.0f, v = (k / 16) * 24 / 256.0f; quad2(x, y, x + size * .5f, y + size, u, v, u + 12 / 256.0f, v + 24 / 256.0f, c, c); } return x; }

static void make_head(pvr_poly_hdr_t *h, int kind, int side, pvr_ptr_t mem) {
    pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, kind ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY, (kind ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_VQ_ENABLE | PVR_TXRFMT_TWIDDLED, side, side, mem, PVR_FILTER_BILINEAR);
    c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = kind ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_TABLE; pvr_poly_compile(h, &c);
}
int render_init(void) {
    pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, VERTEX_KB * 1024, 0, 0, 1, 3, 0 }; if (pvr_init(&p) < 0) return -1; pvr_set_bg_color(.58f, .72f, .86f); pvr_fog_table_color(1, .58f, .72f, .86f); pvr_fog_table_linear(reach_ * .45f, reach_); PVR_SET(PVR_CHEAP_SHADOW, 0);
    pvr_poly_cxt_t c; pvr_poly_cxt_col(&c, PVR_LIST_OP_POLY); c.gen.culling = PVR_CULLING_NONE; pvr_poly_compile(&flat, &c); pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.culling = PVR_CULLING_NONE; pvr_poly_compile(&flat_tr, &c);
    ncache = 6000; cache = memalign(32, ncache * sizeof *cache); fontmem = pvr_mem_malloc(256 * 256 * 2); uint16_t *b = memalign(32, 256 * 256 * 2); if (!cache || !fontmem || !b) return -1; memset(b, 0, 256 * 256 * 2);
    bfont_set_encoding(BFONT_CODE_ISO8859_1); for (int k = 0; k < 94; k++) { const uint8_t *g_ = bfont_find_char(33 + k); uint16_t *o = b + (k / 16) * 24 * 256 + (k % 16) * 16; for (int y = 0; y < 24; y++) for (int x = 0; x < 12; x++) { int bit = y * 12 + x; if (g_[bit >> 3] >> (7 - (bit & 7)) & 1) o[y * 256 + x] = 0xffff; } }
    pvr_txr_load(b, fontmem, 256 * 256 * 2); free(b); pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, 256, 256, fontmem, PVR_FILTER_BILINEAR); c.gen.culling = PVR_CULLING_NONE; pvr_poly_compile(&letters, &c); return 0;
}
void render_drop(void) { pvr_wait_ready(); pvr_wait_render_done(); if (texmem) pvr_mem_free(texmem); texmem = 0; for (int i = 0; i < NMODEL; i++) { if (models[i].mem && !models[i].guest) pvr_mem_free(models[i].mem); memset(&models[i], 0, sizeof models[i]); } }
int render_track(const void *file) {
    const TrackHead *t = file; const TexRec *r = (const void *)((const char *)file + t->textable); if (t->ntex > MAXTEX || !t->texbytes || !(texmem = pvr_mem_malloc(t->texbytes))) return -1; pvr_txr_load((const char *)file + t->texdata, texmem, t->texbytes);
    for (uint32_t i = 0; i < t->ntex; i++) { if (r[i].at >= t->texbytes) return -1; make_head(&heads[i], r[i].kind, r[i].side, (char *)texmem + r[i].at); } camyaw = 0; return 0;
}
int render_car(int n, const void *file, uint32_t size, uint32_t paint) {
    const CarHead *h = file; const char *f = file; if (n < 0 || n >= NMODEL || size < sizeof *h || memcmp(h->magic, "BDC2", 4) || h->size > size || h->ntex > 8 || !h->nmesh) return -1;
    const uint32_t *p = &h->meshes; for (int i = 0; i < 7; i++) if (p[i] > h->size || p[i] & 31 || (i && p[i] < p[i - 1])) return -1;
    const uint32_t nb = (h->index - h->batches) / sizeof(CarBatch), ni = (h->verts - h->index) / 2, nv = (h->textable - h->verts) / sizeof(CarVert); if (h->nmesh > (h->batches - h->meshes) / sizeof(MeshRec) || h->ntex > (h->texdata - h->textable) / sizeof(TexRec) || h->texbytes > h->numbers - h->texdata || h->size - h->numbers < sizeof(CarNum)) return -1;
    const MeshRec *r = (const void *)(f + h->meshes); const CarBatch *b = (const void *)(f + h->batches); const uint16_t *ix = (const void *)(f + h->index); const CarVert *v = (const void *)(f + h->verts); const TexRec *t = (const void *)(f + h->textable); float far = 0;
    for (uint32_t i = 0; i < h->nmesh; i++) {
        if (r[i].batch > nb || r[i].nbatch > nb - r[i].batch) return -1;
        for (uint32_t k = 0; k < r[i].nbatch; k++) { const CarBatch *q = &b[r[i].batch + k]; if (q->nvert > ncache || q->vert > nv || q->nvert > nv - q->vert || q->index > ni || q->n > ni - q->index || !q->n || !(ix[q->index + q->n - 1] & 0x8000)) return -1; for (int j = 0; j < q->n; j++) if ((ix[q->index + j] & 0x7fff) >= q->nvert) return -1; if (r[i].radius <= 0) for (uint32_t j = 0; j < q->nvert; j++) { const int16_t *a = v[q->vert + j].p; far = fmaxf(far, (float)a[0] * a[0] + (float)a[1] * a[1] + (float)a[2] * a[2]); } }
    }
    for (uint32_t i = 0; i < h->ntex; i++) if (t[i].at >= h->texbytes || t[i].kind > 1) return -1;
    Model *m = &models[n]; for (int i = 0; i < n && !m->mem; i++) if (models[i].h == h) { m->mem = models[i].mem; m->guest = 1; }      /* the same car in another colour shares the pictures */
    if (h->texbytes && !m->mem) { if (!(m->mem = pvr_mem_malloc(h->texbytes))) return -1; pvr_txr_load(f + h->texdata, m->mem, h->texbytes); } for (uint32_t i = 0; i < h->ntex; i++) make_head(&m->head[i], t[i].kind, t[i].side, (char *)m->mem + t[i].at); for (uint32_t i = 0; i < h->ntex; i++) if (t[i].kind) make_head(&m->head[i], 0, t[i].side, (char *)m->mem + t[i].at);
    m->reach = sqrtf(far) / 4096 + 1; m->h = h; m->paint = paint; return 0;
}
void car_model(int car, int model) { model_of[car] = model; }
int stat_us[6], stat_verts;                             /* land, cars, land with holes, letters; waiting for the chip */
void render_frame(void (*overlay)(void), int world, float dt) {
    uint64_t t0 = timer_us_gettime64(), t1; pvr_wait_ready(); render_began = t1 = timer_us_gettime64(); stat_us[4] = t1 - t0; t0 = t1; stat_tris = stat_verts = stat_sent = 0; front = 50;
#define LAP(k) (t1 = timer_us_gettime64(), stat_us[k] = t1 - t0, t0 = t1)
    pvr_scene_begin(); if (world) camera(dt);
    pvr_list_begin(PVR_LIST_OP_POLY); if (world) draw_track(0); LAP(0); if (world) for (int i = 0; i < NCAR; i++) draw_car(i); pvr_list_finish(); LAP(1);
    pvr_list_begin(PVR_LIST_PT_POLY); if (world) draw_track(1); pvr_list_finish(); LAP(2);
    pvr_list_begin(PVR_LIST_TR_POLY); if (overlay) overlay(); pvr_list_finish(); pvr_scene_finish(); LAP(3);
    static float fog = FARTHEST; if (world) { const int us = t1 - render_began; reach_ = clampf(reach_ + (us > 14500 ? -8 : us < 12000 ? 2 : 0), NEAREST, FARTHEST); if (fabsf(reach_ - fog) > 6) { fog = reach_; pvr_fog_table_linear(fog * .45f, fog); } }
}
