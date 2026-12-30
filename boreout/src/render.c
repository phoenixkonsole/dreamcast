/* Drawing with the PowerVR2: segments of the track near the player, cars, letters of the console's own font. GPL v3 */
#include <kos.h>
#include <dc/biosfont.h>
#include <dc/fmath.h>
#include <dc/matrix.h>
#include <stdlib.h>
#include <string.h>
#include "render.h"
#include "fx.h"
#include "ui.h"
#define NEARZ .4f
#define FARTHEST 700.0f                                /* as far as the converter looked for what may be seen */
#define NEAREST 300.0f
#define FINE 2.5f
#define COARSE 12.0f                                  /* pieces of so few points are left out: first those, then the distance */
#define VERTEX_KB 1536
#define MOST (VERTEX_KB * 1024 / 32 - 6000)           /* corners of the land: more would run over the memory of the chip. The rest is for cars and letters */
#define MAXTEX 256
typedef struct { float x, y, z, w, u, v; uint32_t c; } TV;
typedef struct { const CarHead *h; pvr_poly_hdr_t head[8]; pvr_ptr_t mem; float reach; int guest; } Model;
extern int stat_verts; int view_kind, look_back, wide_screen, stat_tris; uint64_t render_began; static Model models[NMODEL]; static int model_of[NCAR]; static uint32_t paint_of[NCAR]; static TV *cache; static uint32_t ncache;
static pvr_poly_hdr_t heads[MAXTEX], far_heads[MAXTEX], flat, flat_tr, letters; static pvr_ptr_t texmem, fontmem; static matrix_t view __attribute__((aligned(32))); float eye[3]; static float F = 430, camyaw, side_x, side_y, dim = 1; static struct { int model; uint32_t paint; float turn, x, far; } show = { -1, 0, 0, 0, 6 };
#define NCOPY 5
#define COPY 4200
static struct { int car, n; float sum; const CarHead *h; CarVert *v; } copies[NCOPY];                    /* bodies that are pushed in */
static const char *base(const TrackHead *t) { return (const char *)t; }

static float side_of_[3], up_of_[3], roof; static pvr_poly_hdr_t mirror[2], mirror_show; static int mirrors;      /* what shines: the picture of what is around, laid over the car by where its faces look */
static float nearest = NEAREST, reach_ = FARTHEST, least = FINE;            /* how far one sees and how small: follows the time a picture takes */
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
    memcpy(side_of_, r, 12); memcpy(up_of_, u, 12); const float Fx = wide_screen ? F * .75f : F;      /* a wide screen stretches the picture: more is seen at its sides */ for (int k = 0; k < 3; k++) { view[k][0] = 320 * d[k] + Fx * r[k]; view[k][1] = 240 * d[k] - F * u[k]; view[k][2] = 0; view[k][3] = d[k]; } view[3][0] = -(320 * dc + Fx * rc); view[3][1] = -(240 * dc - F * uc); view[3][2] = 0; view[3][3] = -dc;
}
static float shake; static uint32_t noise = 9; static float jitter(void) { noise = noise * 1103515245 + 12345; return (float)(noise >> 16 & 1023) / 511.5f - 1; }
/* a place beside the road, so far before or behind the wreck */
static void roadside(const Car *c, float metres, float part, float up, float *p) { const NodeRec *a = &node[ahead(c->node, metres)]; const float s = clampf(a->left + (a->right - a->left) * part, a->left + 1.5f, a->right - 1.5f); p[0] = a->p[0] + a->d[1] * s; p[2] = a->p[2] - a->d[0] * s; p[1] = a->p[1] + up; float h; if (ground(p[0], p[1] - up + 1, p[2], a->seg, &h, 0) && fabsf(h - a->p[1]) < 5) p[1] = h + up; }
/* A crash is shown the way the original does it: as it happens from the side, then the same blow again from above, what comes of it from
   down the road, and once more from behind while the camera is left standing. So the steps before are remembered, and the cars are put
   back for a picture. Which places the cameras take differs from crash to crash */
#define NPAST 330
typedef struct { float x, y, z, yaw, vf, pitch, roll, lean, dive, steer, crash, age, body[3][3], vel[3]; int16_t node; uint8_t ndent, flags; } Past;
static Past past[NPAST][NCAR]; static uint32_t steps; static uint32_t blow; static int cut_ = -1, plan, struck; static Car kept[NCAR];
static const struct { float from, to, back; uint8_t eye; } cuts[4][4] = {      /* till when it is shown, how much earlier it was, whose eye */
    { { 0, .85f, 0, 0 }, { .85f, 1.6f, 1.0f, 1 }, { 1.6f, 2.25f, 1.0f, 2 }, { 2.25f, 9, 2.35f, 3 } },
    { { 0, .3f, 0, 3 }, { .3f, 1.15f, .3f, 0 }, { 1.15f, 2.15f, 1.3f, 1 }, { 2.15f, 9, 2.25f, 4 } },
    { { 0, .8f, 0, 4 }, { .8f, 1.7f, .95f, 0 }, { 1.7f, 2.3f, 1.05f, 1 }, { 2.3f, 9, 2.4f, 3 } },
    { { 0, .85f, 0, 0 }, { .85f, 1.75f, 1.0f, 4 }, { 1.75f, 2.4f, 1.1f, 1 }, { 2.4f, 9, 2.5f, 2 } } };
void replay_note(void) {
    if (g.state == S_GRID) { cut_ = -1; steps = 0; } if (g.events & E_CRASH) { blow = steps; plan = (plan + 1 + (steps & 1)) & 3; struck = 0; } Past *p = past[steps++ % NPAST];
    for (int i = 0; i < NCAR; i++, p++) { const Car *c = &cars[i]; p->x = c->x; p->y = c->y; p->z = c->z; p->yaw = c->yaw; p->vf = c->vf; p->pitch = c->pitch; p->roll = c->roll; p->lean = c->lean; p->dive = c->dive; p->steer = c->steer; p->crash = c->crash; p->age = c->age; memcpy(p->body, c->body, sizeof p->body); memcpy(p->vel, c->vel, sizeof p->vel); p->node = c->node; p->ndent = c->ndent; p->flags = c->brakes | c->burning << 1; }
}
int replay_begin(void) {                              /* which cut, and the cars as they were then */
    const Car *c = &cars[0]; if (c->crash <= 0 || g.state != S_DRIVE) { cut_ = -1; return 0; } int k = 0; while (k < 3 && c->age >= cuts[plan][k].to) k++; const int fresh = k != cut_; cut_ = k;
    const int back = cuts[plan][k].back * 60; if (!back || back + 1 > (int)steps || back >= NPAST - 1) { struck = 1; return 0; } const uint32_t t = steps - 1 - back; if (fresh) struck = t > blow + 4; if (t >= blow && !(struck & 1)) struck |= 3;      /* struck: 1 the blow is over in this cut, 2 it has just come */
    memcpy(kept, cars, sizeof kept); const Past *p = past[t % NPAST]; for (int i = 0; i < NCAR; i++, p++) { Car *o = &cars[i]; o->x = p->x; o->y = p->y; o->z = p->z; o->yaw = p->yaw; o->vf = p->vf; o->pitch = p->pitch; o->roll = p->roll; o->lean = p->lean; o->dive = p->dive; o->steer = p->steer; o->crash = p->crash; o->age = p->age; memcpy(o->body, p->body, sizeof p->body); memcpy(o->vel, p->vel, sizeof p->vel); o->node = p->node; if (p->ndent < o->ndent) o->ndent = p->ndent; o->brakes = p->flags & 1; o->burning = p->flags >> 1 & 1; } return 1;
}
void replay_end(void) { memcpy(cars, kept, sizeof kept); }
int replay_shown(void) { return cut_ >= 0 && cuts[plan][cut_].back > 0; }
int replay_event(void) { const int r = struck >> 1 & 1; struck &= ~2; return r; }
static void crash_camera(const Car *c, float dt) {
    static float at[3], spin; static int shot = -1; static uint32_t of; const int k = cut_ < 0 ? 0 : cut_, kind = cuts[plan][k].eye; const Past *hit = &past[blow % NPAST][0]; static float ran; ran += dt;
    if (k != shot || of != blow) {
        shot = k; of = blow; ran = 0; spin = c->yaw + (blow & 1 ? .6f : -.6f); const NodeRec *q = &node[hit->node]; const float mid = (q->left + q->right) / 2, s0 = (hit->x - q->p[0]) * q->d[1] - (hit->z - q->p[2]) * q->d[0]; Car c_ = *c; c_.node = hit->node;
        if (kind == 0) { const NodeRec *a = &node[ahead(hit->node, 9)]; const float s = clampf(s0 + (s0 < mid ? 8.5f : -8.5f), a->left + 1, a->right - 1); at[0] = a->p[0] + a->d[1] * s; at[2] = a->p[2] - a->d[0] * s; at[1] = a->p[1] + .85f; }
        else if (kind == 2) roadside(&c_, 26, (s0 - q->left) / (q->right - q->left + .1f) * .6f + .2f, 3.2f, at); else if (kind == 3) roadside(&c_, -9, (s0 - q->left) / (q->right - q->left + .1f) * .5f + .25f, 2.4f, at); else if (kind == 4) roadside(&c_, 15, s0 < mid ? .85f : .15f, .45f, at);
        F = kind == 0 ? 470 : kind == 1 ? 430 : kind == 2 ? 620 : kind == 3 ? 430 : 520; }
    float from[3], to[3] = { c->x, c->y + .55f, c->z }; memcpy(from, at, sizeof from); spin += dt * .7f;
    if (kind == 1) { const float far = 5.2f - ran * .9f; from[0] = c->x + sinf(spin) * far; from[1] = c->y + 7.2f - ran * 1.2f; from[2] = c->z + cosf(spin) * far; } if (kind == 3) from[1] += ran * .55f; if (kind == 2) from[1] += ran * .3f;
    const float dx = to[0] - from[0], dz = to[2] - from[2]; if (dx * dx + dz * dz < 9) { const float l = sqrtf(dx * dx + dz * dz) + .01f; from[0] = to[0] - dx / l * 4; from[2] = to[2] - dz / l * 4; from[1] = fmaxf(from[1], c->y + 2.2f); }
    const float shake_ = c->crash > 0 && c->age < .35f ? .14f : 0; for (int i = 0; i < 3; i++) from[i] += jitter() * shake_; look(from, to);
}
static void camera(float dt) {
    const Car *c = &cars[0]; static float spin; static int shown_crash;
    if (c->crash > 0 || cut_ >= 0) { crash_camera(c, dt); shown_crash = 1; return; }
    if (shown_crash) { shown_crash = 0; camyaw = c->yaw; }
    if (g.state == S_FINISH || g.state == S_OVER) { spin += dt * .35f; F += (440 - F) * .05f; const float from[3] = { c->x + sinf(spin) * 7, c->y + 1.6f, c->z + cosf(spin) * 7 }, to[3] = { c->x, c->y + .7f, c->z }; look(from, to); camyaw = c->yaw; return; }
    spin = c->yaw + PI; const float aim = c->yaw - c->slip * .55f; camyaw = wrap(camyaw + wrap(aim - camyaw) * fminf(1, dt * 7)); const float v = fabsf(c->vf), wish = 440 - v * 1.7f - (c->burning ? 75 : 0); F += (wish - F) * fminf(1, dt * (c->burning ? 5 : 2.5f));
    static float push; push += ((c->burning ? c->n->boost_fwd : 0) - push) * fminf(1, dt * 3); const float high = g.state == S_GRID ? clampf((g.count - .4f) / 2.6f, 0, 1) : 0, lift = high * high * (3 - 2 * high);
    const int in = view_kind == V_BUMPER; const float a = (in ? c->yaw : camyaw + lift * .5f) + (look_back ? PI : 0), fx = sinf(a), fz = cosf(a), back = in ? look_back ? c->n->tail + .5f : -(c->n->nose - .5f) : (view_kind == V_FAR ? 7.6f : 5.4f) - push + lift * 3, up = (in ? .75f : view_kind == V_FAR ? 2.5f : 1.75f) + lift * 6;
    shake = (c->burning ? .018f : 0) + (v > 50 ? .006f : 0) + (g.events & (E_SCRAPE | E_HIT) ? .03f : 0); const float p = c->pitch * back, jx = jitter() * shake, jy = jitter() * shake;
    float from[3] = { c->x - fx * back + fz * jx, c->y + up - p + jy, c->z - fz * back - fx * jx }, to[3] = { c->x + fx * 9, c->y + .8f + c->pitch * 9 - lift * 1.2f, c->z + fz * 9 }; look(from, to);
}
static void showcamera(void) { const float from[3] = { -show.x, 1.75f, -show.far }, to[3] = { -show.x, .28f, 0 }; F = 560; look(from, to); }
int render_reach(void) { return (int)reach_; }
static int seen(const ChunkRec *s, float *w) {
    if (s->far == 2) { *w = 0; return 1; } const float reach = s->far ? 1500 : reach_;
    float dx = s->mid[0] - eye[0], dy = s->mid[1] - eye[1], dz = s->mid[2] - eye[2]; *w = dx * view[0][3] + dy * view[1][3] + dz * view[2][3]; if (*w < NEARZ - s->r || *w > reach + s->r || (s->far == 3 && *w - s->r < reach_ * .9f) || s->r * F < *w * (s->far ? FINE : least)) return 0;      /* behind, too far, or a few points of the screen */
    float x = dx * view[0][0] + dy * view[1][0] + dz * view[2][0] - 320 * *w, y = dx * view[0][1] + dy * view[1][1] + dz * view[2][1] - 240 * *w; return fabsf(x) - *w * 320 < s->r * side_x && fabsf(y) - *w * 240 < s->r * side_y;
}
static void place(const float m[3][3], const float *at, float scale) { static matrix_t k __attribute__((aligned(32))); for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) k[i][j] = m[i][j] * scale; k[i][3] = 0; k[3][i] = at[i]; } k[3][3] = 1; mat_load(&view); mat_apply(&k); }

/* which pieces may be seen from the road here (the top bit of a place's number says: under a roof). NULL where the eye is somewhere else: high up or beside the road */
static const uint32_t *places(void) {
    const NodeRec *q = &node[cars[0].node]; const float dx = eye[0] - q->p[0], dz = eye[2] - q->p[2], s = dx * q->d[1] - dz * q->d[0], y = eye[1] - q->p[1]; if (s < q->left - 3 || s > q->right + 3 || y < -4 || y > 12 || dx * dx + dz * dz > 60 * 60) return NULL;
    const char *f = base(track) + track->sight; return (const uint32_t *)(f + (track->nnode + 1) / 2 * 4) + place_of(cars[0].node) * ((track->nchunk + 31) / 32);
}
static void draw_track(int kind) {
    const uint32_t *may = places(); const char *f = base(track); const ChunkRec *s = (const void *)(f + track->chunks); static const float one[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }; float w;
    for (uint32_t i = 0; i < track->nchunk; i++, s++) {
        if (may) { if (!may[i >> 5]) { s += 31 - (i & 31); i |= 31; continue; } if (!(may[i >> 5] >> (i & 31) & 1)) continue; } __builtin_prefetch(s + 2); if (s->kind != kind || !seen(s, &w)) continue; if (stat_sent > MOST) return; place(one, s->far == 2 ? eye : s->at, s->far == 2 ? 10 / 64.0f : 1 / 64.0f); const VertRec *v = (const VertRec *)(f + track->verts) + s->vert; TV *o = cache;
        for (int k = s->nvert; k--; v++, o++) { __builtin_prefetch(v + 4); project(v->p[0], v->p[1], v->p[2], o); o->u = v->uv[0] * (1 / 1024.0f); o->v = v->uv[1] * (1 / 1024.0f); o->c = v->c; }
        stat_verts += s->nvert; const BatchRec *b = (const BatchRec *)(f + track->batches) + s->batch; for (int k = s->nbatch; k--; b++) { head(s->far ? &far_heads[b->tex] : &heads[b->tex]); rows(cache, (const uint16_t *)(f + track->index) + b->index, b->n, w - s->r > NEARZ); }
    }
}
static void draw_mesh(const Model *m, const MeshRec *r, const float turn[3][3], const float *at, int whole, uint32_t paint, const CarVert *verts) {
    const char *f = (const char *)m->h; const CarBatch *b = (const CarBatch *)(f + m->h->batches) + r->batch; place(turn, at, 1 / 4096.0f);
    float l[3]; for (int k = 0; k < 3; k++) l[k] = (turn[k][0] * .3f + turn[k][1] * .8f - turn[k][2] * .5f) * (110 / 127.0f) * dim; const int grey = 160 * dim, dark = 90 * dim;
    for (uint32_t k = 0; k < r->nbatch; k++, b++) {
        const uint32_t c = b->color ? b->color : paint; const int cr = c >> 16 & 255, cg = c >> 8 & 255, cb = c & 255; if (b->gloss & 256 && !r->lod) continue;      /* panes come later, one looks through them */ head(b->tex < m->h->ntex ? &m->head[b->tex] : &flat);
        const CarVert *v = (verts ? verts : (const CarVert *)(f + m->h->verts)) + b->vert; TV *o = cache;
        for (uint32_t j = b->nvert; j--; v++, o++) { __builtin_prefetch(v + 3); project(v->p[0], v->p[1], v->p[2], o); o->u = v->uv[0] * (1 / 1024.0f); o->v = v->uv[1] * (1 / 1024.0f); int q = grey + (int)(v->n[0] * l[0] + v->n[1] * l[1] + v->n[2] * l[2]); q = q < dark ? dark : q > 256 ? 256 : q; o->c = 0xff000000 | (cr * q >> 8) << 16 | (cg * q >> 8) << 8 | cb * q >> 8; }
        rows(cache, (const uint16_t *)(f + m->h->index) + b->index, b->n, whole);
    }
}
static int broken;                                       /* the panes of this one are */
static void draw_gloss(const Model *m, const MeshRec *r, const float turn[3][3], const float *at, int whole, const CarVert *verts, const pvr_poly_hdr_t *h, float strong) {
    const char *f = (const char *)m->h; const CarBatch *b = (const CarBatch *)(f + m->h->batches) + r->batch; place(turn, at, 1 / 4096.0f); int sent = 0; float s[3], u[3];
    for (int k = 0; k < 3; k++) { s[k] = (turn[k][0] * side_of_[0] + turn[k][1] * side_of_[1] + turn[k][2] * side_of_[2]) * (.49f / 127); u[k] = (turn[k][0] * up_of_[0] + turn[k][1] * up_of_[1] + turn[k][2] * up_of_[2]) * (.49f / 127); }
    for (uint32_t k = 0; k < r->nbatch; k++, b++) {
        const int pane = b->gloss & 256 && !r->lod, a = h ? (float)(b->gloss & 255) * strong * (b->gloss & 256 ? 1.25f : 1) : 0; if (a < 6 && !pane) continue; if (a >= 6 && !sent++) head(h); const uint32_t c = (uint32_t)(a > 255 ? 255 : a) << 24 | 0xffffff;
        const CarVert *v = (verts ? verts : (const CarVert *)(f + m->h->verts)) + b->vert; TV *o = cache; for (uint32_t j = b->nvert; j--; v++, o++) { __builtin_prefetch(v + 3); project(v->p[0], v->p[1], v->p[2], o); o->z *= 1.0004f; o->u = .5f + v->n[0] * s[0] + v->n[1] * s[1] + v->n[2] * s[2]; o->v = .5f - v->n[0] * u[0] - v->n[1] * u[1] - v->n[2] * u[2]; o->c = c; }
        if (a >= 6) rows(cache, (const uint16_t *)(f + m->h->index) + b->index, b->n, whole);
        if (pane) { o = cache; for (uint32_t j = b->nvert; j--; o++) { o->z *= .9998f; o->c = 0x68060a0e; } head(&flat_tr); rows(cache, (const uint16_t *)(f + m->h->index) + b->index, b->n, whole); sent = 0;
            if (broken && ui_head(P_CRACK, 0)) { v = (verts ? verts : (const CarVert *)(f + m->h->verts)) + b->vert; o = cache; for (uint32_t j = b->nvert; j--; v++, o++) { const int flat_ = abs(v->n[0]) > 90; o->z *= 1.0006f; o->c = 0xffffffff; o->u = (float)v->p[flat_ ? 2 : 0] * (1.1f / 4096); o->v = (float)(v->p[1] + (flat_ ? 0 : v->p[2])) * (1.1f / 4096); } rows(cache, (const uint16_t *)(f + m->h->index) + b->index, b->n, whole); } }
    }
}
static void gloss_model(const Model *m, const float t[3][3], const float *at, uint32_t lod, int whole, const CarVert *verts, const pvr_poly_hdr_t *h, float strong) {
    const MeshRec *r = (const MeshRec *)((const char *)m->h + m->h->meshes); for (uint32_t i = 0; i < m->h->nmesh; i++, r++) if (r->lod == lod && r->radius <= 0) { float p[3]; for (int k = 0; k < 3; k++) p[k] = at[k] + t[1][k] * r->at[1]; draw_gloss(m, r, t, p, whole, verts, h, strong); }
}
/* a copy of the body near a dent moves towards the middle of the car, ragged; the same corner always the same way */
static const CarVert *dented(int n, const Car *c, const Model *m) {
    float sum = 0; for (int i = 0; i < c->ndent; i++) sum += c->dent[i][3] + c->dent[i][2] * .01f; int k = -1, free_ = -1; for (int i = 0; i < NCOPY; i++) { if (copies[i].car == n && copies[i].h == m->h) k = i; else if (copies[i].car < 0 || !cars[copies[i].car].n || !cars[copies[i].car].ndent) free_ = i; }
    if (k >= 0 && copies[k].n == c->ndent && copies[k].sum == sum) return copies[k].v; if (k < 0) { if (n == 0 && free_ < 0) free_ = 0; if (free_ < 0) return NULL; k = free_; } if (!copies[k].v) return NULL;
    const char *f = (const char *)m->h; const MeshRec *r = (const MeshRec *)(f + m->h->meshes); const CarBatch *b = (const CarBatch *)(f + m->h->batches) + r->batch; uint32_t end = 0; for (uint32_t i = 0; i < r->nbatch; i++) if (b[i].vert + b[i].nvert > end) end = b[i].vert + b[i].nvert; if (end > COPY) return NULL;
    copies[k].car = n; copies[k].n = c->ndent; copies[k].sum = sum; copies[k].h = m->h; const CarVert *v = (const CarVert *)(f + m->h->verts); CarVert *o = copies[k].v; const float lift = r->at[1], low = .12f - lift;
    for (uint32_t i = 0; i < end; i++, v++, o++) {
        *o = *v; float p[3] = { v->p[0] * (1 / 4096.0f), v->p[1] * (1 / 4096.0f), v->p[2] * (1 / 4096.0f) }; uint32_t h = (uint32_t)(v->p[0] >> 5) * 73856093u ^ (uint32_t)(v->p[1] >> 5) * 19349663u ^ (uint32_t)(v->p[2] >> 5) * 83492791u; int hit = 0;
        for (int j = 0; j < c->ndent; j++) {
            const float *d = c->dent[j], deep = d[3], wide = .75f + deep * 1.3f, ex = p[0] - d[0], ey = (p[1] + lift - d[1]) * .8f, ez = p[2] - d[2], q = ex * ex + ey * ey + ez * ez; if (q > wide * wide) continue; const float t = 1 - sqrtf(q) / wide, z = d[2] * .75f, len = sqrtf(d[0] * d[0] + z * z) + .05f, a = deep * t * (1.5f - .5f * t); hit = 1; h = h * 1664525u + 1013904223u;
            p[0] -= d[0] / len * a - ((float)(h >> 8 & 255) / 255 - .5f) * a * .55f; p[1] += ((float)(h >> 16 & 255) / 255 - .55f) * a * .6f; p[2] -= z / len * a - ((float)(h >> 24) / 255 - .5f) * a * .55f; }
        if (!hit) continue; if (p[1] < low) p[1] = low; for (int k_ = 0; k_ < 3; k_++) { o->p[k_] = (int)clampf(p[k_] * 4096, -32767, 32767); o->n[k_] = (int)clampf(v->n[k_] + (float)((int)(h >> (8 * k_) & 127) - 64), -127, 127); }
    }
    return copies[k].v;
}
static void draw_model(const Model *m, const Car *c, int n, const float t[3][3], const float *place_, uint32_t lod, int whole, uint32_t paint, const CarVert *verts, float turned, float steer) {
    const MeshRec *r = (const MeshRec *)((const char *)m->h + m->h->meshes); static float roll[NCAR + 1]; (void)c;
    for (uint32_t i = 0; i < m->h->nmesh; i++, r++) {
        if (r->lod != lod) continue; float at[3]; for (int k = 0; k < 3; k++) at[k] = place_[k] + t[0][k] * r->at[0] + t[1][k] * r->at[1] + t[2][k] * r->at[2];
        if (r->radius <= 0) { draw_mesh(m, r, t, at, whole, paint, verts); continue; }
        if (r->front) roll[n] = wrap(roll[n] + clampf(turned * .5f / r->radius, -1.5f, 1.5f)); float q[3][3]; const float s = sinf(roll[n]), e = cosf(roll[n]); memcpy(q, t, sizeof q); if (r->front) { const float a = sinf(steer), b = cosf(steer); for (int k = 0; k < 3; k++) { q[0][k] = t[0][k] * b - t[2][k] * a; q[2][k] = t[2][k] * b + t[0][k] * a; } }
        for (int k = 0; k < 3; k++) { const float a = q[1][k], b = q[2][k]; q[1][k] = a * e + b * s; q[2][k] = b * e - a * s; } draw_mesh(m, r, q, at, whole, paint, NULL);
    }
}
#define MIRROR .4f                                      /* how strong, against the numbers of the materials */
static void draw_car(int n, int shine) {
    const Car *c = &cars[n]; const Model *m = &models[model_of[n]]; if (!c->n || !m->h || (n == 0 && view_kind == V_BUMPER && c->crash <= 0 && g.state < S_FINISH)) return; const float R = m->reach;
    const float dx = c->x - eye[0], dy = c->y + 1 - eye[1], dz = c->z - eye[2], w = dx * view[0][3] + dy * view[1][3] + dz * view[2][3]; if (w < NEARZ - R || w > IN_SIGHT || fabsf(dx * view[0][0] + dy * view[1][0] + dz * view[2][0] - 320 * w) - w * 320 > R * side_x) return;
    if (n && dy > -4.5f && dy < 2) { const float s = sinf(c->yaw), e = cosf(c->yaw); if (fabsf(dx * e - dz * s) < c->n->half + .5f && fabsf(dx * s + dz * e) < R + .3f) return; }       /* the eye is inside this one: a bus would hide the road */
    float t[3][3]; car_axes(c, t); const CarVert *v = c->ndent && w < 70 ? dented(n, c, m) : NULL; const float q = 1 + (least - FINE) / (COARSE - FINE); const uint32_t lod = v || !n ? 0 : w * q > 42 ? 2 : w * q > 11 ? 1 : 0; const float at[3] = { c->x, c->y, c->z };
    if (shine) { const float k = MIRROR * (n ? clampf((30 - w * q) / 10, 0, 1) : 1) * fabsf(1 - 2 * roof); const int on = mirrors && k > .03f && stat_sent < MOST + 2500; broken = c->crash > 0 && c->ndent; if (on || !lod) gloss_model(m, t, at, lod, w - R > NEARZ, v, on ? &mirror[roof > .5f] : NULL, k); return; }
    draw_model(m, c, n, t, at, lod, w - R > NEARZ, paint_of[n], v, c->crash > 0 && c->age > 1.5f ? 0 : c->vf * TICK, c->steer);
}
static void draw_show(int shine) {
    const Model *m = show.model >= 0 && show.model < NMODEL ? &models[show.model] : NULL; if (!m || !m->h) return; const float s = sinf(show.turn), e = cosf(show.turn), at[3] = { 0, 0, 0 };
    float t[3][3] = { { e, 0, -s }, { 0, 1, 0 }, { s, 0, e } }; if (shine) { broken = 0; gloss_model(m, t, at, 0, 1, NULL, ui_has(P_CARBG) ? &mirror_show : NULL, .75f); t[1][1] = -1; gloss_model(m, t, at, 0, 1, NULL, ui_has(P_CARBG) ? &mirror_show : NULL, .3f); return; } draw_model(m, NULL, NCAR, t, at, 0, 1, show.paint, NULL, 0, .3f); t[1][1] = -1; dim = .5f; draw_model(m, NULL, NCAR, t, at, 0, 1, show.paint, NULL, 0, .3f); dim = 1;      /* and once more, as the floor shows it */
}
static float front;                                      /* each thing on the screen lies a little nearer than the one before: the chip sorts by depth */
static float far_front;
void depth(int behind) { if (behind) { if (front > 1) { far_front = front; front = .001f; } } else if (front < 1) front = fmaxf(far_front, 50); }
void layer(void) { front += front < 1 ? .0001f : .01f; }
void flat_head(void) { head(&flat_tr); }
void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t a, uint32_t b, float k) { const TV t[4] = { { x0, y1, front, 1, u0, v1, b }, { x0 + k, y0, front, 1, u0, v0, a }, { x1, y1, front, 1, u1, v1, b }, { x1 + k, y0, front, 1, u1, v0, a } }; for (int i = 0; i < 4; i++) emit(i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t[i]); }
void shade(float x0, float y0, float x1, float y1, uint32_t l, uint32_t r) { const TV t[4] = { { x0, y1, front, 1, 0, 0, l }, { x0, y0, front, 1, 0, 0, l }, { x1, y1, front, 1, 0, 0, r }, { x1, y0, front, 1, 0, 0, r } }; for (int i = 0; i < 4; i++) emit(i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t[i]); }
void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c) { const TV t[3] = { { x0, y0, front, 1, 0, 0, c }, { x1, y1, front, 1, 0, 0, c }, { x2, y2, front, 1, 0, 0, c } }; for (int i = 0; i < 3; i++) emit(i == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t[i]); }
void box(float x0, float y0, float x1, float y1, uint32_t a, uint32_t b) { layer(); head(&flat_tr); quad(x0, y0, x1, y1, 0, 0, 0, 0, a, b, 0); }
float text_width(float size, const char *s) { return strlen(s) * size * .5f; }
float text(float x, float y, float size, uint32_t c, const char *s) { layer(); head(&letters); for (; *s; s++, x += size * .5f) { int k = (uint8_t)*s - 33; if (k < 0 || k > 93) continue; float u = (k % 16) * 16 / 256.0f, v = (k / 16) * 24 / 256.0f; quad(x, y, x + size * .5f, y + size, u, v, u + 12 / 256.0f, v + 24 / 256.0f, c, c, 0); } return x; }

void world_begin(void) { mat_load(&view); }
void face(const float *a, const float *b, const float *c, const float *d, float u0, float v0, float u1, float v1, uint32_t ab, uint32_t cd, float nearer) {
    TV t[4]; const float *p[4] = { c, a, d, b }; int gone = 0; for (int i = 0; i < 4; i++) { project(p[i][0], p[i][1], p[i][2], &t[i]); t[i].u = i < 2 ? u0 : u1; t[i].v = i & 1 ? v0 : v1; t[i].c = i & 1 ? ab : cd; gone += t[i].z == 0; t[i].z *= nearer; }
    if (gone == 4) return; if (gone) { cut(&t[0], &t[1], &t[2]); cut(&t[1], &t[3], &t[2]); return; } if (off(&t[0], &t[1], &t[2]) && off(&t[1], &t[2], &t[3])) return; for (int i = 0; i < 4; i++) emit(i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t[i]);
}
void spot(const float *p, float size, float angle, uint32_t c, float nearer, float u0, float v0, float u1, float v1) {
    TV m; project(p[0], p[1], p[2], &m); if (m.z == 0) return; const float r = size * F * m.z; if (r < .4f || r > 700 || m.x < -r || m.x > 640 + r || m.y < -r || m.y > 480 + r) return; const float s = angle ? sinf(angle) * r : 0, e = angle ? cosf(angle) * r : r; m.z *= nearer; m.c = c;
    for (int i = 0; i < 4; i++) { const float x = i & 2 ? 1 : -1, y = i & 1 ? -1 : 1; TV t = m; t.x += x * e - y * s; t.y += x * s + y * e; t.u = i & 2 ? u1 : u0; t.v = i & 1 ? v0 : v1; emit(i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t); }
}

static void make_head(pvr_poly_hdr_t *h, int kind, int side, pvr_ptr_t mem) {
    const int full = kind == 4; if (full) kind = 0; pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, kind ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY, (kind ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | (full ? 0 : PVR_TXRFMT_VQ_ENABLE) | PVR_TXRFMT_TWIDDLED, side, side, mem, PVR_FILTER_BILINEAR);
    c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = kind ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; pvr_poly_compile(h, &c);
}
static void make_mirror(pvr_poly_hdr_t *h, int side, pvr_ptr_t mem) {
    pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_VQ_ENABLE | PVR_TXRFMT_TWIDDLED, side, side, mem, PVR_FILTER_BILINEAR);
    c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = PVR_TXRENV_MODULATEALPHA; c.txr.uv_clamp = PVR_UVCLAMP_UV; c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_DISABLE; c.gen.alpha = PVR_ALPHA_ENABLE; c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; c.depth.write = PVR_DEPTHWRITE_DISABLE; pvr_poly_compile(h, &c);
}
int render_init(void) {
    pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, VERTEX_KB * 1024, 0, 0, 1, 3, 0 }; if (pvr_init(&p) < 0) return -1; pvr_set_bg_color(.58f, .72f, .86f); PVR_SET(PVR_CHEAP_SHADOW, 0);
    pvr_poly_cxt_t c; pvr_poly_cxt_col(&c, PVR_LIST_OP_POLY); c.gen.culling = PVR_CULLING_NONE; pvr_poly_compile(&flat, &c); pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY); c.gen.culling = PVR_CULLING_NONE; pvr_poly_compile(&flat_tr, &c);
    ncache = 6000; cache = memalign(32, ncache * sizeof *cache); fontmem = pvr_mem_malloc(256 * 256 * 2); uint16_t *b = memalign(32, 256 * 256 * 2); if (!cache || !fontmem || !b) return -1; memset(b, 0, 256 * 256 * 2);
    bfont_set_encoding(BFONT_CODE_ISO8859_1); for (int k = 0; k < 94; k++) { const uint8_t *g_ = bfont_find_char(33 + k); uint16_t *o = b + (k / 16) * 24 * 256 + (k % 16) * 16; for (int y = 0; y < 24; y++) for (int x = 0; x < 12; x++) { int bit = y * 12 + x; if (g_[bit >> 3] >> (7 - (bit & 7)) & 1) o[y * 256 + x] = 0xffff; } }
    pvr_txr_load(b, fontmem, 256 * 256 * 2); free(b); for (int i = 0; i < NCOPY; i++) { copies[i].car = -1; copies[i].v = memalign(32, COPY * sizeof(CarVert)); } pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, 256, 256, fontmem, PVR_FILTER_BILINEAR); c.gen.culling = PVR_CULLING_NONE; pvr_poly_compile(&letters, &c); return 0;
}
void render_drop(void) { pvr_wait_ready(); pvr_wait_render_done(); if (texmem) pvr_mem_free(texmem); texmem = 0; for (int i = 0; i < NMODEL; i++) { if (models[i].mem && !models[i].guest) pvr_mem_free(models[i].mem); memset(&models[i], 0, sizeof models[i]); } for (int i = 0; i < NCOPY; i++) copies[i].car = -1; show.model = -1; }
int render_track(const void *file) {
    const TrackHead *t = file; const TexRec *r = (const void *)((const char *)file + t->textable); if (t->ntex > MAXTEX || !t->texbytes || !(texmem = pvr_mem_malloc(t->texbytes))) return -1; pvr_txr_load((const char *)file + t->texdata, texmem, t->texbytes);
    for (uint32_t i = 0; i < t->ntex; i++) { if (r[i].at >= t->texbytes) return -1; make_head(&heads[i], r[i].kind, r[i].side, (char *)texmem + r[i].at); far_heads[i] = heads[i]; far_heads[i].mode2 = (far_heads[i].mode2 & ~(3u << 22 | 15u << 8)) | 2u << 22 | 1u << 8; }        /* finer steps of the picture: a front is wide and low */
    mirrors = t->ntex >= 2 && !r[t->ntex - 1].kind && !r[t->ntex - 2].kind; for (int i = 0; mirrors && i < 2; i++) make_mirror(&mirror[i], r[t->ntex - 2 + i].side, (char *)texmem + r[t->ntex - 2 + i].at); roof = 0;
    const float R = (t->haze >> 16 & 255) / 255.0f, G = (t->haze >> 8 & 255) / 255.0f, B = (t->haze & 255) / 255.0f; pvr_set_bg_color(R, G, B); camyaw = 0; nearest = fmaxf(R, fmaxf(G, B)) < .18f ? 190 : NEAREST; /* at night the dark hides the end */ reach_ = FARTHEST; least = FINE; return 0;
}
void render_show(int model, uint32_t paint, float turn, float x, float far) { show.model = model; show.paint = paint; show.turn = turn; show.x = x; show.far = far; }
int render_car(int n, const void *file, uint32_t size) {
    const CarHead *h = file; const char *f = file; if (n < 0 || n >= NMODEL || size < sizeof *h || memcmp(h->magic, CAR_MAGIC, 4) || h->size > size || h->ntex > 8 || !h->nmesh) return -1;
    const uint32_t *p = &h->meshes; for (int i = 0; i < 7; i++) if (p[i] > h->size || p[i] & 31 || (i && p[i] < p[i - 1])) return -1;
    const uint32_t nb = (h->index - h->batches) / sizeof(CarBatch), ni = (h->verts - h->index) / 2, nv = (h->textable - h->verts) / sizeof(CarVert); if (h->nmesh > (h->batches - h->meshes) / sizeof(MeshRec) || h->ntex > (h->texdata - h->textable) / sizeof(TexRec) || h->texbytes > h->numbers - h->texdata || h->size - h->numbers < sizeof(CarNum)) return -1;
    const MeshRec *r = (const void *)(f + h->meshes); const CarBatch *b = (const void *)(f + h->batches); const uint16_t *ix = (const void *)(f + h->index); const CarVert *v = (const void *)(f + h->verts); const TexRec *t = (const void *)(f + h->textable); float far = 0;
    for (uint32_t i = 0; i < h->nmesh; i++) {
        if (r[i].batch > nb || r[i].nbatch > nb - r[i].batch) return -1;
        for (uint32_t k = 0; k < r[i].nbatch; k++) { const CarBatch *q = &b[r[i].batch + k]; if (q->nvert > ncache || q->vert > nv || q->nvert > nv - q->vert || q->index > ni || q->n > ni - q->index || !q->n || !(ix[q->index + q->n - 1] & 0x8000)) return -1; for (int j = 0; j < q->n; j++) if ((ix[q->index + j] & 0x7fff) >= q->nvert) return -1; if (r[i].radius <= 0) for (uint32_t j = 0; j < q->nvert; j++) { const int16_t *a = v[q->vert + j].p; far = fmaxf(far, (float)a[0] * a[0] + (float)a[1] * a[1] + (float)a[2] * a[2]); } }
    }
    for (uint32_t i = 0; i < h->ntex; i++) if (t[i].at >= h->texbytes || (t[i].kind > 1 && t[i].kind != 4)) return -1;
    Model *m = &models[n]; for (int i = 0; i < n && !m->mem; i++) if (models[i].h == h) { m->mem = models[i].mem; m->guest = 1; }      /* the same car in another colour shares the pictures */
    if (h->texbytes && !m->mem) { if (!(m->mem = pvr_mem_malloc(h->texbytes))) return -1; pvr_txr_load(f + h->texdata, m->mem, h->texbytes); } for (uint32_t i = 0; i < h->ntex; i++) make_head(&m->head[i], t[i].kind, t[i].side, (char *)m->mem + t[i].at); for (uint32_t i = 0; i < h->ntex; i++) if (t[i].kind == 1) make_head(&m->head[i], 0, t[i].side, (char *)m->mem + t[i].at);
    m->reach = sqrtf(far) / 4096 + 1; m->h = h; return 0;
}
void render_mirror(int side, void *mem) { make_mirror(&mirror_show, side, mem); }
void car_model(int car, int model, uint32_t paint) { model_of[car] = model; paint_of[car] = paint; }
int stat_us[6], stat_verts;                             /* land, cars, land with holes, letters; waiting for the chip */
void render_frame(void (*overlay)(void), int world, float dt) {
    const int again = world == W_ROAD && replay_begin();
    uint64_t t0 = timer_us_gettime64(), t1; pvr_wait_ready(); render_began = t1 = timer_us_gettime64(); stat_us[4] = t1 - t0; t0 = t1; stat_tris = stat_verts = stat_sent = 0; front = 50;
#define LAP(k) (t1 = timer_us_gettime64(), stat_us[k] = t1 - t0, t0 = t1)
    pvr_scene_begin(); if (world == W_ROAD) { camera(dt); watch[0] = eye[0]; watch[1] = eye[2]; watch[2] = view[0][3]; watch[3] = view[2][3]; watched = 1; } else if (world) showcamera(); if (world) { side_x = sqrtf(F * F * (wide_screen ? .5625f : 1) + 320 * 320); side_y = sqrtf(F * F + 240 * 240); }
    pvr_list_begin(PVR_LIST_OP_POLY); if (world == W_ROAD) draw_track(0); else if (world) draw_show(0); LAP(0); if (world == W_ROAD) for (int i = 0; i < NCAR; i++) draw_car(i, 0); pvr_list_finish(); LAP(1);
    pvr_list_begin(PVR_LIST_PT_POLY); if (world == W_ROAD) draw_track(1); pvr_list_finish(); LAP(2);
    pvr_list_begin(PVR_LIST_TR_POLY); if (world == W_ROAD) { const int under = roofed(cars[0].node); roof = clampf(roof + (under ? .06f : -.06f), 0, 1); for (int i = 0; i < NCAR; i++) draw_car(i, 1); } else if (world) draw_show(1); if (world == W_ROAD) { world_begin(); fx_draw(); } if (again) replay_end(); if (overlay) overlay(); pvr_list_finish(); pvr_scene_finish(); LAP(3);
    if (world == W_ROAD) {                               /* too slow: leave out more of what is small, then see less far; and back again */
        const int us = t1 - render_began; if (us > 14500) { if (least < COARSE) least += .5f; else reach_ = fmaxf(reach_ - 8, nearest); } else if (us < 12500) { if (reach_ < FARTHEST) reach_ += 3; else least = fmaxf(least - .06f, FINE); }
    }
}
