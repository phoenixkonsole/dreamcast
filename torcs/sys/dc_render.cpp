/* Drawing with the PowerVR2. The matrix unit turns the whole numbers of the files straight into places on the screen; what is near comes
   first, so the hidden parts cost no picture. (c) 2026 Pascal Papara, GPL v3 */
#include "dc_kos.h"
#include <arch/cache.h>
#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <track.h>
#include <car.h>
#include <raceman.h>
#include <robottools.h>
#include "dc_render.h"
#include "tc_race.h"

#define NEARZ 0.35f
#define APART static __attribute__((noinline))             /* all in one is too much for the registers of the SH4 */
#define INL static inline __attribute__((always_inline))
int stat_tris, stat_corners, stat_soft, stat_cars;
float rd_quality = 1;

typedef struct { float w, x, y, z, u, v; uint32_t c, s; } TV;       /* in front: x, y on the screen, z = 1 / w; else x and y still times w and z 0 */
static TV *cache;
static uint32_t ncache;
static matrix_t view __attribute__((aligned(32)));
static float F, cam[3], R[3], U[3], D[3], far_ = 700;
static float X0 = 0, X1 = 640, Y0 = 0, Y1 = 480, CX = 320, CY = 240, half_wide = 320, half_high = 240;
static uint32_t cut;                                       /* header bits: only inside of the part of the screen */
static int nview;

static TrackFile *trk;
static const Cell *cells;
static const Batch *batches;
static const Corner *corners;
static const uint16_t *indices;
static const PicRec *pics;
static pvr_ptr_t trackmem;
static pvr_poly_hdr_t *h_pic, *h_soft, h_back;
static uint32_t fog_colour;
static float sun[3] = { .4f, -.5f, .77f };

typedef struct { CarFile *f; pvr_ptr_t rim, paint[8]; pvr_poly_hdr_t h_rim, h_paint[8]; } Model;
static Model models[NCARFILE];
static struct { int car, paint; } slots[MAXSLOT];

static pvr_poly_hdr_t h_flat, h_flat_tr, h_mark, h_font, h_puff, h_glow, h_shadow;
static pvr_ptr_t fontmem, puffmem, shadowmem;
static uint8_t widths[192];

typedef struct { pvr_vertex_t *at, *from; int most; } Held;
static Held holes, soft;                                   /* wait in the main memory for their lists: pictures with holes, and what fades in far away */
enum { NOW, HOLES, SOFT };                                 /* where a row goes */

/* ------------------------------------------------------------ output */
static inline void vert(uint32_t flags, float x, float y, float z, float u, float v, uint32_t c, uint32_t s) {
    pvr_vertex_t *o = (pvr_vertex_t *)pvr_dr_target();
    o->flags = flags; o->x = x; o->y = y; o->z = z; o->u = u; o->v = v; o->argb = c; o->oargb = s;
    pvr_dr_commit(o);
}
INL pvr_vertex_t *hold(const int to) { Held *h = to == SOFT ? &soft : &holes; return h->at < h->from + h->most ? h->at++ : h->from + h->most; }     /* the last place is for what is too much */
INL void header_to(const int held, const pvr_poly_hdr_t *h) {
    uint32_t w[8] __attribute__((aligned(32)));
    memcpy(w, h, 32);
    w[0] |= cut;
    stat_tris++;
    if (held) memcpy(hold(held), w, 32); else pvr_prim(w, 32);
}
INL void put(const int held, uint32_t flags, const TV *t) {
    pvr_vertex_t *o = held ? hold(held) : (pvr_vertex_t *)pvr_dr_target();
    o->flags = flags; o->x = t->x; o->y = t->y; o->z = t->z; o->u = t->u; o->v = t->v; o->argb = t->c; o->oargb = t->s;
    if (!held) pvr_dr_commit(o);
}
static void view_cut(int held) {                           /* from here on the chip knows this part of the screen */
    uint32_t w[8] __attribute__((aligned(32))) = { PVR_CMD_USERCLIP, 0, 0, 0, (uint32_t)X0 / 32, (uint32_t)Y0 / 32, (uint32_t)X1 / 32 - 1, (uint32_t)Y1 / 32 - 1 };
    if (held) memcpy(hold(held), w, 32); else pvr_prim(w, 32);
}
static uint32_t mixc(uint32_t a, uint32_t b, float t) {
    uint32_t r = 0;
    for (int s = 0; s < 32; s += 8) r |= (uint32_t)((float)((a >> s) & 255) + ((float)((b >> s) & 255) - (float)((a >> s) & 255)) * t) << s;
    return r;
}
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static uint32_t rgb(float r, float g, float b) { return 0xff000000 | (uint32_t)(clampf(r, 0, 1) * 255) << 16 | (uint32_t)(clampf(g, 0, 1) * 255) << 8 | (uint32_t)(clampf(b, 0, 1) * 255); }

INL void project(float x, float y, float z, TV *t) {
    float w = 1;
    mat_trans_nodiv(x, y, z, w);
    (void)z;
    t->w = w;
    if (w < NEARZ) { t->x = x; t->y = y; t->z = 0; return; }
    float k = frsqrt(w * w);                               /* 1 / w; a division takes ten times as long */
    t->x = x * k; t->y = y * k; t->z = k;
}
APART void clipped(const int held, const TV *const *t, int n) {
    TV p[4], o[8];
    int k = 0;
    for (int i = 0; i < n; i++) { p[i] = *t[i]; if (p[i].z != 0) { p[i].x *= p[i].w; p[i].y *= p[i].w; } }
    for (int i = 0; i < n; i++) {
        const TV *a = &p[i], *b = &p[i + 1 < n ? i + 1 : 0];
        if (a->w >= NEARZ) o[k++] = *a;
        if ((a->w >= NEARZ) != (b->w >= NEARZ)) {
            float q = (NEARZ - a->w) / (b->w - a->w);
            TV m = { NEARZ, a->x + (b->x - a->x) * q, a->y + (b->y - a->y) * q, 0, a->u + (b->u - a->u) * q, a->v + (b->v - a->v) * q, mixc(a->c, b->c, q), mixc(a->s, b->s, q) };
            o[k++] = m;
        }
    }
    if (k < 3) return;
    int l = 0, r = 0, a_ = 0, b_ = 0;
    for (int i = 0; i < k; i++) {
        float q = 1 / o[i].w;
        o[i].x *= q; o[i].y *= q; o[i].z = q;
        l += o[i].x < X0; r += o[i].x > X1; a_ += o[i].y < Y0; b_ += o[i].y > Y1;
    }
    if (l == k || r == k || a_ == k || b_ == k) return;
    for (int i = 2; i < k; i++) { put(held, PVR_CMD_VERTEX, &o[0]); put(held, PVR_CMD_VERTEX, &o[i - 1]); put(held, PVR_CMD_VERTEX_EOL, &o[i]); }
    stat_tris += k - 2;
}
INL int clear(const TV *t, const uint16_t *i, const uint16_t *e) { uint32_t a = 0; for (; i < e; i++) a |= t[*i & 0x7fff].c; return a < 0x4000000; }
/* rows of triangles. whole: all of it is on the screen */
INL void rows(const int held, const int whole, const TV *t, const uint16_t *i, int n) {
    const uint16_t *end = i + n;
    stat_tris += n;
    if (whole) {
        while (i < end) { int k = *i++; __builtin_prefetch(i + 8); put(held, k & ENDSTRIP ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t[k & 0x7fff]); }
        return;
    }
    while (i < end) {
        const uint16_t *e = i;
        int out = 15, front = 0, k;
        do {
            k = *e++;
            const TV *a = &t[k & 0x7fff];
            if (a->z != 0) { front++; out &= (a->x < X0) | (a->x > X1) << 1 | (a->y < Y0) << 2 | (a->y > Y1) << 3; } else out = 0;
        } while (!(k & ENDSTRIP) && e < end);
        if (front == e - i) {
            if (!out && !(held == SOFT && clear(t, i, e))) for (; i < e; i++) put(held, *i & ENDSTRIP ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t[*i & 0x7fff]);
        } else if (front) {                                /* reaches behind the eye: what is in front stays a row, the others one by one */
            int kind = 0, open = 0;
            const TV *p[3] = { NULL, &t[i[0] & 0x7fff], &t[i[1] & 0x7fff] };
            for (const uint16_t *a = i + 2; a <= e; a++) {
                const TV *q = NULL;
                kind = 0;
                if (a < e) {
                    q = &t[*a & 0x7fff];
                    kind = (p[1]->z != 0) + (p[2]->z != 0) + (q->z != 0);
                    if (kind == 3 && ((p[1]->x < X0 && p[2]->x < X0 && q->x < X0) || (p[1]->x > X1 && p[2]->x > X1 && q->x > X1) || (p[1]->y < Y0 && p[2]->y < Y0 && q->y < Y0) || (p[1]->y > Y1 && p[2]->y > Y1 && q->y > Y1))) kind = 0;
                }
                if (open) { put(held, kind == 3 ? PVR_CMD_VERTEX : PVR_CMD_VERTEX_EOL, p[2]); open = kind == 3; }
                else if (kind == 3) { put(held, PVR_CMD_VERTEX, p[1]); put(held, PVR_CMD_VERTEX, p[2]); open = 1; }
                if (kind == 1 || kind == 2) { const TV *c[3] = { p[1], p[2], q }; clipped(held, c, 3); }
                p[1] = p[2]; p[2] = q;
            }
        }
        i = e;
    }
}

/* ------------------------------------------------------------ camera */
static void norm3(float *v) { float l = 1 / sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + 1e-12f); v[0] *= l; v[1] *= l; v[2] *= l; }
static void look(const float *from, const float *to, const float *up, float f) {
    F = f * half_wide / 320;
    if (half_high > half_wide * .7f && half_wide < 320) F = f * half_high / 240;            /* corners: the same picture, only smaller */
    for (int k = 0; k < 3; k++) { cam[k] = from[k]; D[k] = to[k] - from[k]; }
    norm3(D);
    R[0] = D[1] * up[2] - D[2] * up[1]; R[1] = D[2] * up[0] - D[0] * up[2]; R[2] = D[0] * up[1] - D[1] * up[0];
    norm3(R);
    U[0] = R[1] * D[2] - R[2] * D[1]; U[1] = R[2] * D[0] - R[0] * D[2]; U[2] = R[0] * D[1] - R[1] * D[0];
    float dc = 0, rc = 0, uc = 0;
    for (int k = 0; k < 3; k++) { dc += D[k] * cam[k]; rc += R[k] * cam[k]; uc += U[k] * cam[k]; }
    for (int k = 0; k < 3; k++) { view[k][0] = CX * D[k] + F * R[k]; view[k][1] = CY * D[k] - F * U[k]; view[k][2] = 0; view[k][3] = D[k]; }
    view[3][0] = -(CX * dc + F * rc); view[3][1] = -(CY * dc - F * uc); view[3][2] = 0; view[3][3] = -dc;
}
static float turned(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
static int eyeless;                                        /* this car is not drawn: the eye is in it */
APART void camera(View *v, float dt) {
    static const float up[3] = { 0, 0, 1 };
    float from[3], to[3];
    eyeless = -1;
    if (v->mode == V_SHOW) {
        float c = cosf(v->turn), s = sinf(v->turn);
        from[0] = c * 6.2f; from[1] = s * 6.2f; from[2] = 2.1f; to[0] = to[1] = 0; to[2] = .15f;
        look(from, to, up, 640);
        return;
    }
    const tCarElt *c = &ReInfo->carList[v->car];
    const float x = c->_pos_X, y = c->_pos_Y, z = c->_pos_Z;
    if (v->mode == V_BONNET || v->mode == V_BUMPER) {      /* fixed to the car */
        const sgMat4 &m = *(const sgMat4 *)&c->_posMat;
        float p[3], q[3], h[3], way = v->back ? -1 : 1;
        if (v->mode == V_BONNET) { p[0] = c->_bonnetPos_x; p[1] = c->_bonnetPos_y; p[2] = c->_bonnetPos_z; }
        else { p[0] = c->_drvPos_x + .4f; p[1] = 0; p[2] = c->_drvPos_z + .05f; eyeless = v->car; }
        if (v->back) { p[0] = -c->_dimension_x * .5f; p[1] = 0; p[2] = c->_dimension_z * .8f; eyeless = v->car; }
        for (int k = 0; k < 3; k++) { from[k] = p[0] * m[0][k] + p[1] * m[1][k] + p[2] * m[2][k] + m[3][k]; q[k] = m[0][k] * way; h[k] = m[2][k]; }
        for (int k = 0; k < 3; k++) to[k] = from[k] + q[k] * 20 - h[k] * 1.2f;
        look(from, to, h, 330);
        return;
    }
    if (v->mode == V_SIDE) {                               /* stands beside the track */
        tTrkLocPos p;
        memset(&p, 0, sizeof p);
        tTrackSeg *s = c->_trkPos.seg;
        for (int i = 0; i < 6; i++) if (((s->id / 6) * 6) != s->id) s = s->prev;
        p.seg = s; p.toStart = 0; p.toRight = s->width + 3; p.toLeft = -3;
        RtTrackLocal2Global(&p, &from[0], &from[1], TR_TORIGHT);
        from[2] = RtTrackHeightL(&p) + 3.5f;
        to[0] = x; to[1] = y; to[2] = z;
        float d = sqrtf((from[0] - x) * (from[0] - x) + (from[1] - y) * (from[1] - y));
        look(from, to, up, clampf(d * 22, 340, 1500));
        return;
    }
    float goal = c->_yaw;                                  /* behind: follows with a little delay, as in grcam.cpp */
    float speed = sqrtf(c->_speed_X * c->_speed_X + c->_speed_Y * c->_speed_Y);
    if (speed > 8 && c->_speed_x > 0) goal = c->_yaw + .35f * turned(atan2f(c->_speed_Y, c->_speed_X) - c->_yaw);
    float d = turned(goal - v->yaw);
    if (fabsf(d) > 1.6f || dt <= 0) v->yaw = goal; else v->yaw += d * clampf(dt * 9, 0, 1);
    float a = turned(v->yaw) + (v->back ? PI : 0), dist = v->mode == V_FAR ? 9.5f : 6.4f, high = v->mode == V_FAR ? 3.2f : 2.05f, fx = cosf(a), fy = sinf(a);
    from[0] = x - dist * fx; from[1] = y - dist * fy;
    from[2] = RtTrackHeightG(c->_trkPos.seg, from[0], from[1]);
    if (!(fabsf(from[2] - z) < 12)) from[2] = z;
    if (from[2] < z - .6f) from[2] = z - .6f;
    from[2] += high;
    to[0] = x + fx * 7; to[1] = y + fy * 7; to[2] = z + (nview == 2 ? -.5f : nview > 2 ? .2f : .45f);
    look(from, to, up, 430 - clampf(speed, 0, 80) * .9f);
}
static int seen(float x, float y, float z, float r) {
    float dx = x - cam[0], dy = y - cam[1], dz = z - cam[2], d = dx * D[0] + dy * D[1] + dz * D[2];
    if (d < -r || d > far_ + r) return 0;
    float s = fabsf(dx * R[0] + dy * R[1] + dz * R[2]), t = fabsf(dx * U[0] + dy * U[1] + dz * U[2]), kx = half_wide / F, ky = half_high / F, a = r * sqrtf(1 + kx * kx), b = r * sqrtf(1 + ky * ky);
    s -= d * kx; t -= d * ky;
    return s >= a || t >= b ? 0 : s < -a && t < -b && d - r > NEARZ ? 2 : 1;                 /* 2: all of it */
}

/* ------------------------------------------------------------- track */
static struct Near { int c, all; float d; } shown[1024];
static int nshown;
static int nearer(const void *a, const void *b) { float d = ((const Near *)a)->d - ((const Near *)b)->d; return d < 0 ? -1 : d > 0; }
static float reach;                                        /* as far as anything is seen; follows the time a picture takes */
APART void find_cells(void) {
    nshown = 0;
    for (uint32_t i = 0; i < trk->ncell; i++) {
        const Cell *c = &cells[i];
        int in = seen(c->x, c->y, c->z, c->r);
        if (!in) continue;
        float dx = c->x - cam[0], dy = c->y - cam[1], dz = c->z - cam[2], d = sqrtf(dx * dx + dy * dy + dz * dz) - c->r;
        if (d < reach && nshown < 1024) { Near n = { (int)i, in > 1, d }; shown[nshown++] = n; }
    }
    qsort(shown, nshown, sizeof *shown, nearer);
}
/* Nothing jumps into the picture: each kind of thing has a distance up to which it is seen, and over the last part of the way to there each
   corner becomes clearer by itself. That needs the list for what is seen through, so only the squares there go into it. */
APART void draw_cells(int budget) {
    static matrix_t m __attribute__((aligned(32)));
    static const float small[4] = { 420, 330, 230, 230 }, form[4] = { 160, 110, 45, 45 };
    const float shape = form[nview - 1] * (.6f + .4f * rd_quality), ends[3] = { small[nview - 1] * (.6f + .4f * rd_quality), reach, reach * (.6f + .4f * rd_quality) };       /* the last: woods */
    const int stop = stat_tris + budget;
    for (int i = 0; i < nshown && stat_tris < stop; i++) {
        const Cell *c = &cells[shown[i].c];
        const float d = shown[i].d;
        memset(m, 0, sizeof m);
        m[0][0] = m[1][1] = m[2][2] = c->scale; m[3][0] = c->x; m[3][1] = c->y; m[3][2] = c->z; m[3][3] = 1;
        mat_load(&view);
        mat_apply(&m);
        const Batch *b = batches + c->batch;
        for (int n = c->nbatch; n--; b++) {
            if (b->detail > 2 && (b->detail == 4) != (d > shape)) continue;
            const float end = ends[!b->detail ? 0 : pics[b->pic].holes ? 2 : 1], from = end * .8f;
            if (d > end) continue;
            const Corner *v = corners + b->corner;
            const int fades = d + 2 * c->r > from && soft.at + b->nindex + 1 < soft.from + soft.most, to = fades ? SOFT : pics[b->pic].holes ? HOLES : NOW;
            TV *t = cache;
            for (int k = b->ncorner; k--; v++, t++) {
                __builtin_prefetch(v + 6);
                arch_dcache_alloc_line(t);
                project(v->p[0], v->p[1], v->p[2], t);
                uint32_t c16 = v->c;
                t->c = 0xff000000 | (c16 & 0xf800) << 8 | (c16 & 0x7e0) << 5 | (c16 & 31) << 3;
                t->u = v->uv[0] * (1 / 1024.0f); t->v = v->uv[1] * (1 / 1024.0f); t->s = 0;
            }
            if (fades) {                                   /* by the way there, not by the depth, or things would fade when the eye turns */
                const float f = 1 / F, k255 = 255 / (end - from);
                TV *q = cache;
                for (int k = b->ncorner; k--; q++) if (q->z != 0) {
                    const float x = (q->x - CX) * f, y = (q->y - CY) * f, a = (end - q->w * sqrtf(1 + x * x + y * y)) * k255;
                    if (a < 255) q->c = (q->c & 0xffffff) | (a > 0 ? (uint32_t)a << 24 : 0);
                }
            }
            header_to(to, to == SOFT ? &h_soft[b->pic] : &h_pic[b->pic]);
            const uint16_t *x = indices + b->index;
            if (to == SOFT) rows(SOFT, 0, cache, x, b->nindex);
            else if (to == HOLES) { if (shown[i].all) rows(HOLES, 1, cache, x, b->nindex); else rows(HOLES, 0, cache, x, b->nindex); }
            else if (shown[i].all) rows(NOW, 1, cache, x, b->nindex); else rows(NOW, 0, cache, x, b->nindex);
        }
    }
    mat_load(&view);
}
/* the picture around everything goes round as in grscene.cpp */
APART void background(void) {
    const uint32_t white = 0xffffffff;
    TV t[4];
    mat_load(&view);
    if (trk->back < 0) return;
    header_to(0, &h_back);
    const int faces = 36;
    const float low = trk->backtype == 4 ? -1 : -.5f, B = far_ + 300;
    static float cs[37][2];
    if (cs[0][0] == 0) for (int i = 0; i <= faces; i++) { cs[i][0] = cosf(i * 2 * PI / faces); cs[i][1] = sinf(i * 2 * PI / faces); }
    for (int i = 0; i < faces; i++) {
        float mx = cs[i][0] + cs[i + 1][0], my = cs[i][1] + cs[i + 1][1];
        if (mx * D[0] + my * D[1] < -.6f) continue;
        for (int k = 0; k < 4; k++) {
            int j = i + (k >> 1), up = k & 1;
            float v = trk->backtype == 2 ? ((i / 9) & 1) * .5f + up * .5f : up;
            project(cam[0] + cs[j][0] * B, cam[1] + cs[j][1] * B, cam[2] + (up ? 1 : low) * B, &t[k]);
            t[k].u = (float)j / faces * (trk->backtype == 4 ? 1 : 4); t[k].v = 1 - v; t[k].c = white; t[k].s = 0;
        }
        if (t[0].z != 0 && t[1].z != 0 && t[2].z != 0 && t[3].z != 0) { put(0, PVR_CMD_VERTEX, &t[0]); put(0, PVR_CMD_VERTEX, &t[1]); put(0, PVR_CMD_VERTEX, &t[2]); put(0, PVR_CMD_VERTEX_EOL, &t[3]); }
        else { const TV *q[4] = { &t[0], &t[1], &t[3], &t[2] }; clipped(0, q, 4); }
    }
}

/* -------------------------------------------------------------- cars */
static uint32_t car_light[8][64], car_gloss[32];
static void daylight(void) {
    for (int i = 0; i < 64; i++) for (int k = 0; k < 8; k++) { float n = i / 63.0f, up = .34f + (k + .5f) / 28; car_light[k][i] = rgb(up + .52f * n, up + .51f * n, up * 1.03f + .46f * n); }
    for (int i = 0; i < 32; i++) { float g = powf(i / 31.0f, 5) * .45f; car_gloss[i] = rgb(g, g, g * .92f) & 0xffffff; }
}
static matrix_t mine __attribute__((aligned(32)));
/* l, h: the sun and the way half to the eye, as the car sees them */
APART void mesh(const CarFile *f, const MeshRec *r, const float *l, const float *h, int whole, float gloss) {
    const CarCorner *v = (const CarCorner *)((const char *)f + r->at);
    const uint16_t *t = (const uint16_t *)((const char *)v + ((r->nv * sizeof *v + 3) & ~3));
    if (r->nv > ncache) return;
    const float lx = l[0] * .496f, ly = l[1] * .496f, lz = l[2] * .496f, k = gloss * 31.9f / 127, hx = h[0] * k, hy = h[1] * k, hz = h[2] * k;
    TV *o = cache;
    for (int i = r->nv; i--; v++, o++) {
        __builtin_prefetch(v + 3);
        arch_dcache_alloc_line(o);                         /* all of it is written, so nothing need be read */
        project(v->p[0], v->p[1], v->p[2], o);
        float a = v->n[0], b = v->n[1], c = v->n[2];
        int light = (int)(a * lx + b * ly + c * lz), shiny = (int)(a * hx + b * hy + c * hz);
        o->u = v->uv[0] * (1 / 4096.0f); o->v = v->uv[1] * (1 / 4096.0f);
        o->c = car_light[(v->n[2] + 128) >> 5][light < 0 ? 0 : light]; o->s = car_gloss[shiny < 0 ? 0 : shiny];
    }
    if (whole) rows(0, 1, cache, t, r->ni); else rows(0, 0, cache, t, r->ni);
}
static void in_car(const float m[4][4], const float *v, float *o) { for (int k = 0; k < 3; k++) o[k] = m[k][0] * v[0] + m[k][1] * v[1] + m[k][2] * v[2]; }
/* m: rows are ahead, left, up, place. wheel: place, camber, spin, steering, radius, half width; NULL: as they stand in the menu */
APART void car_at(int car, int paint, const float m[4][4], const tCarElt *c) {
    Model *q = &models[car];
    const CarFile *f = q->f;
    if (!f || !seen(m[3][0], m[3][1], m[3][2], 3)) return;
    float to[3] = { cam[0] - m[3][0], cam[1] - m[3][1], cam[2] - m[3][2] }, d = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]), l[3], h[3], e[3];
    norm3(to);
    in_car(m, sun, l); in_car(m, to, e);
    for (int k = 0; k < 3; k++) h[k] = l[k] + e[k];
    norm3(h);
    const int whole = (m[3][0] - cam[0]) * D[0] + (m[3][1] - cam[1]) * D[1] + (m[3][2] - cam[2]) * D[2] > 3 + NEARZ;
    memcpy(mine, m, sizeof mine);
    for (int k = 0; k < 3; k++) for (int j = 0; j < 3; j++) mine[k][j] *= 1 / 4096.0f;
    mine[0][3] = mine[1][3] = mine[2][3] = 0; mine[3][3] = 1;
    mat_load(&view); mat_apply(&mine);
    const float fine = nview > 2 ? 5 : nview > 1 ? 7.2f : 10 + 12 * rd_quality, rough = nview > 2 ? 8 + 6 * rd_quality : nview > 1 ? 18 + 12 * rd_quality : 28 + 24 * rd_quality,
        tiny = nview > 2 ? 24 + 10 * rd_quality : nview > 1 ? 50 + 20 * rd_quality : 100;       /* the second form differs only in small things */
    header_to(0, &q->h_paint[q->paint[paint] ? paint : 0]);
    const MeshRec *body = d > tiny && f->dot.ni ? &f->dot : &f->body[d < fine ? 0 : d < rough ? 1 : 2];
    if (!body->ni) body = &f->body[0];
    mesh(f, body, l, h, whole, 1);
    if (d < (nview > 2 ? 50 : nview > 1 ? 120 : 200)) {     /* then they are two dots each */
        header_to(0, &q->h_rim);
        const MeshRec *w = &f->wheel[d < (nview > 2 ? 7.2f : fine) ? 0 : 1];
        for (int i = 0; i < 4 && c; i++) {
            const tPosd *p = &c->priv.wheel[i].relPos;
            const float rad = c->_wheelRadius(i), wide = c->_tireWidth(i) * .5f, st = sinf(p->az), ct = cosf(p->az), sr = sinf(p->ay), cr = cosf(p->ay), cb = p->ax;
            if (d > 9 && (p->y > 0 ? e[1] : -e[1]) < -.25f) continue;                       /* behind the body */
            /* ahead, left and up of the wheel, as the car sees them */
            float A[3] = { ct, st, 0 }, B[3] = { -st, ct, cb }, C[3] = { 0, -cb, 1 }, a[3], b[3], g[3], wl[3], wh[3];
            for (int k = 0; k < 3; k++) { float x = A[k] * cr - C[k] * sr, z = C[k] * cr + A[k] * sr; a[k] = x; b[k] = B[k]; g[k] = z; }
            for (int k = 0; k < 3; k++) {
                mine[0][k] = (a[0] * m[0][k] + a[1] * m[1][k] + a[2] * m[2][k]) * rad / 4096;
                mine[1][k] = (b[0] * m[0][k] + b[1] * m[1][k] + b[2] * m[2][k]) * wide / 4096;
                mine[2][k] = (g[0] * m[0][k] + g[1] * m[1][k] + g[2] * m[2][k]) * rad / 4096;
                mine[3][k] = p->x * m[0][k] + p->y * m[1][k] + p->z * m[2][k] + m[3][k];
            }
            wl[0] = a[0] * l[0] + a[1] * l[1] + a[2] * l[2]; wl[1] = b[0] * l[0] + b[1] * l[1] + b[2] * l[2]; wl[2] = g[0] * l[0] + g[1] * l[1] + g[2] * l[2];
            wh[0] = wh[1] = wh[2] = 0;
            mat_load(&view); mat_apply(&mine);
            mesh(f, w, wl, wh, whole, 0);
        }
    }
    mat_load(&view);
}
APART void draw_cars(void) {
    const tSituation *s = ReInfo->s;
    for (int i = 0; i < s->_ncars && i < MAXSLOT; i++) {
        const tCarElt *c = &ReInfo->carList[i];
        if (i != eyeless && !((c->_state & RM_CAR_STATE_NO_SIMU) && !(c->_state & (RM_CAR_STATE_PIT | RM_CAR_STATE_DNF)) && c->_state & RM_CAR_STATE_FINISH)) car_at(slots[i].car, slots[i].paint, *(const float (*)[4][4])&c->_posMat, c);
    }
}

/* ----------------------------------------------------- smoke and marks */
#define NPUFF 72
#define NMARK 420
static struct { float x, y, z, r, t, grow; uint32_t c; } puffs[NPUFF];
static struct { float a[3], b[3], c[3], d[3]; uint8_t dark; } marks[NMARK];
static struct { float p[2][3]; int on; } last[MAXSLOT][4];
static int npuff, nmark;
void rd_reset(void) { memset(puffs, 0, sizeof puffs); memset(marks, 0, sizeof marks); memset(last, 0, sizeof last); }
static void puff(const float *p, float r, float grow, float t, uint32_t c) {
    auto *q = &puffs[npuff++ % NPUFF];
    q->x = p[0]; q->y = p[1]; q->z = p[2]; q->r = r; q->t = t; q->grow = grow; q->c = c;
}
APART void traces(float dt) {
    static float wait;
    if (dt <= 0) return;
    int now = (wait -= dt) <= 0;
    if (now) wait = .05f;
    for (int i = 0; i < NPUFF; i++) if (puffs[i].t > 0) { puffs[i].t -= dt; puffs[i].r += puffs[i].grow * dt; puffs[i].z += .5f * dt; }
    const tSituation *s = ReInfo->s;
    for (int i = 0; i < s->_ncars && i < MAXSLOT; i++) {
        const tCarElt *c = &ReInfo->carList[i];
        const sgMat4 &m = *(const sgMat4 *)&c->_posMat;
        if (c->_state & RM_CAR_STATE_NO_SIMU) { for (int w = 0; w < 4; w++) last[i][w].on = 0; continue; }
        for (int w = 0; w < 4; w++) {
            const tPosd *p = &c->priv.wheel[w].relPos;
            float skid = c->_skid[w], q[2][3];
            const tTrackSeg *seg = c->priv.wheel[w].seg;
            const char *mat = seg && seg->surface ? seg->surface->material : "";
            const int soft = strstr(mat, "grass") || strstr(mat, "dirt") || strstr(mat, "sand") || strstr(mat, "gravel") || strstr(mat, "mud");
            const float high = p->z - c->_wheelRadius(w) + .03f, wide = c->_tireWidth(w) * .5f;
            for (int e = 0; e < 2; e++) for (int k = 0; k < 3; k++) q[e][k] = p->x * m[0][k] + (p->y + (e ? wide : -wide)) * m[1][k] + high * m[2][k] + m[3][k];
            const float speed = c->pub.speed;
            if (now && ((skid > .25f && speed > 4) || (soft && speed > 12)) && (npuff & 1 || nview < 3)) {
                float o[3] = { (q[0][0] + q[1][0]) * .5f, (q[0][1] + q[1][1]) * .5f, q[0][2] + .15f };
                puff(o, .35f, soft ? 1.6f : 1.9f, soft ? .7f : .6f + skid * .5f, soft ? strstr(mat, "sand") || strstr(mat, "dirt") ? 0xa08860 : 0x80785c : 0xd0d0d4);
            }
            const int on = skid > .12f && !soft && speed > 1.5f;
            auto *l = &last[i][w];
            if (on && l->on) {
                float dx = q[0][0] - l->p[0][0], dy = q[0][1] - l->p[0][1];
                if (dx * dx + dy * dy < .16f) continue;    /* the beginning stays until the piece is long enough */
                auto *k = &marks[nmark++ % NMARK];
                memcpy(k->a, l->p[0], 12); memcpy(k->b, l->p[1], 12); memcpy(k->c, q[0], 12); memcpy(k->d, q[1], 12);
                k->dark = (uint8_t)clampf(skid * 190, 40, 150);
            }
            l->on = on;
            memcpy(l->p, q, sizeof q);
        }
        if (now && c->_dammage > 5000 && c->pub.speed > 1) { float o[3] = { m[3][0] + m[0][0] * 1.4f, m[3][1] + m[0][1] * 1.4f, m[3][2] + .5f }; puff(o, .3f, 1.2f, .8f, 0x404044); }
    }
}
static void quad3(const float *a, const float *b, const float *c, const float *d, uint32_t col, float nearer_, int tex) {
    TV t[4];
    const float *p[4] = { a, b, c, d };
    for (int k = 0; k < 4; k++) {
        project(p[k][0], p[k][1], p[k][2], &t[k]);
        if (t[k].z == 0) return;
        t[k].z *= nearer_; t[k].c = col; t[k].s = 0; t[k].u = tex ? (k >> 1) * 1.0f : 0; t[k].v = tex ? (k & 1) * 1.0f : 0;
    }
    if ((t[0].x < X0 && t[1].x < X0 && t[2].x < X0 && t[3].x < X0) || (t[0].x > X1 && t[1].x > X1 && t[2].x > X1 && t[3].x > X1) || (t[0].y > Y1 && t[1].y > Y1 && t[2].y > Y1 && t[3].y > Y1)) return;
    for (int k = 0; k < 4; k++) put(0, k == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, &t[k]);
}
static void sprite(float x, float y, float z, float r, uint32_t c, float nearer_) {
    TV t;
    project(x, y, z, &t);
    if (t.z == 0 || t.w > far_) return;
    float k = r * F * t.z;
    if (t.x + k < X0 || t.x - k > X1 || t.y + k < Y0 || t.y - k > Y1) return;
    float q = t.z * nearer_;
    vert(PVR_CMD_VERTEX, t.x - k, t.y + k, q, 0, 1, c, 0); vert(PVR_CMD_VERTEX, t.x - k, t.y - k, q, 0, 0, c, 0); vert(PVR_CMD_VERTEX, t.x + k, t.y + k, q, 1, 1, c, 0); vert(PVR_CMD_VERTEX_EOL, t.x + k, t.y - k, q, 1, 0, c, 0);
}
APART void see_through(void) {
    const tSituation *s = ReInfo->s;
    mat_load(&view);
    header_to(0, &h_mark);
    for (int i = 0; i < NMARK; i++) if (marks[i].dark) {
        float dx = marks[i].a[0] - cam[0], dy = marks[i].a[1] - cam[1], along = dx * D[0] + dy * D[1];
        if (along > 0 && along < 130) quad3(marks[i].a, marks[i].b, marks[i].c, marks[i].d, (uint32_t)marks[i].dark << 24 | 0x101010, 1.004f, 0);
    }
    header_to(0, &h_shadow);
    for (int i = 0; i < s->_ncars && i < MAXSLOT; i++) {
        const tCarElt *c = &ReInfo->carList[i];
        const sgMat4 &m = *(const sgMat4 *)&c->_posMat;
        float dx = m[3][0] - cam[0], dy = m[3][1] - cam[1], p[4][3];
        if (i == eyeless || dx * dx + dy * dy > 150 * 150 || !seen(m[3][0], m[3][1], m[3][2], 4)) continue;
        for (int k = 0; k < 4; k++) {
            float a = (k >> 1 ? .5f : -.5f) * (c->_dimension_x + .5f), b = (k & 1 ? .5f : -.5f) * (c->_dimension_y + .5f);
            p[k][0] = m[3][0] + a * m[0][0] + b * m[1][0]; p[k][1] = m[3][1] + a * m[0][1] + b * m[1][1];
            p[k][2] = RtTrackHeightG(c->_trkPos.seg, p[k][0], p[k][1]) + .02f;
            if (!(fabsf(p[k][2] - m[3][2]) < 4)) p[k][2] = m[3][2] - .4f;
        }
        quad3(p[0], p[1], p[2], p[3], 0xc0000000, 1.003f, 1);
    }
    header_to(0, &h_glow);
    for (int i = 0; i < s->_ncars && i < MAXSLOT; i++) {   /* brake lights */
        const tCarElt *c = &ReInfo->carList[i];
        const sgMat4 &m = *(const sgMat4 *)&c->_posMat;
        if (i == eyeless || c->_brakeCmd < .05f || c->_state & RM_CAR_STATE_NO_SIMU) continue;
        float dx = cam[0] - m[3][0], dy = cam[1] - m[3][1];
        if (dx * m[0][0] + dy * m[0][1] > 0) continue;     /* seen from ahead */
        for (int e = -1; e < 2; e += 2) {
            float a = -c->_dimension_x * .5f - .05f, b = e * c->_dimension_y * .33f, h = c->_dimension_z * .30f;
            sprite(a * m[0][0] + b * m[1][0] + h * m[2][0] + m[3][0], a * m[0][1] + b * m[1][1] + h * m[2][1] + m[3][1], a * m[0][2] + b * m[1][2] + h * m[2][2] + m[3][2], .32f, 0xd0ff2818, 1.03f);
        }
    }
    header_to(0, &h_puff);
    for (int i = 0; i < NPUFF; i++) if (puffs[i].t > 0) sprite(puffs[i].x, puffs[i].y, puffs[i].z, puffs[i].r, (uint32_t)(clampf(puffs[i].t, 0, .7f) * 170) << 24 | puffs[i].c, 1.0f);
}

/* ----------------------------------------------------------- overlay */
static float zed;
static const void *now;
static void use(const void *h) { if (now != h) { pvr_prim((void *)h, 32); now = h; } zed += 0.01f; }
static int glyph(const char **s) {                         /* UTF-8 up to U+00FF */
    int c = (uint8_t)*(*s)++;
    if ((c == 0xc2 || c == 0xc3) && ((uint8_t)**s & 0xc0) == 0x80) c = (c & 3) << 6 | ((uint8_t)*(*s)++ & 63);
    return c >= 160 ? c - 64 : c == 183 ? 95 : c >= 32 && c < 127 ? c - 32 : 0;
}
float text_width(float size, const char *s) { float w = 0; while (*s) w += widths[glyph(&s)]; return w * size; }
static void letters(float x, float y, float k, uint32_t c, const char *s) {
    while (*s) {
        int i = glyph(&s);
        float u = (i % 16) * 32 / 512.0f, v = (i / 16) * 40 / 512.0f, U1 = u + 31.5f / 512, V1 = v + 39.5f / 512;
        if (i) { vert(PVR_CMD_VERTEX, x, y + 39.5f * k, zed, u, V1, c, 0); vert(PVR_CMD_VERTEX, x, y, zed, u, v, c, 0); vert(PVR_CMD_VERTEX, x + 31.5f * k, y + 39.5f * k, zed, U1, V1, c, 0); vert(PVR_CMD_VERTEX_EOL, x + 31.5f * k, y, zed, U1, v, c, 0); }
        x += widths[i] * k;
    }
}
float text(float x, float y, float size, uint32_t c, const char *fmt, ...) {
    char b[128];
    va_list a;
    va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    use(&h_font);
    letters(x + 1.5f, y + 1.5f, size, (c >> 25) << 24, b);
    zed += 0.01f;
    letters(x, y, size, c, b);
    return x + text_width(size, b);
}
void center(float x, float y, float size, uint32_t c, const char *s) { text(x - text_width(size, s) / 2, y, size, c, "%s", s); }
void right(float x, float y, float size, uint32_t c, const char *s) { text(x - text_width(size, s), y, size, c, "%s", s); }
void picture(const Pic *p, float x0, float y0, float x1, float y1, uint32_t c) {
    if (!p->mem) return;
    use(p->h);
    vert(PVR_CMD_VERTEX, x0, y1, zed, 0, 1, c, 0); vert(PVR_CMD_VERTEX, x0, y0, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX, x1, y1, zed, 1, 1, c, 0); vert(PVR_CMD_VERTEX_EOL, x1, y0, zed, 1, 0, c, 0);
}
void picture_behind(const Pic *p, uint32_t c) { const float z = zed; zed = 2e-5f; picture(p, 0, 0, 640, 640, c); zed = z; }     /* the cars of the players stand in front of it */
void box(float x0, float y0, float x1, float y1, uint32_t a, uint32_t b) {
    use(&h_flat_tr);
    vert(PVR_CMD_VERTEX, x0, y1, zed, 0, 0, b, 0); vert(PVR_CMD_VERTEX, x0, y0, zed, 0, 0, a, 0); vert(PVR_CMD_VERTEX, x1, y1, zed, 0, 0, b, 0); vert(PVR_CMD_VERTEX_EOL, x1, y0, zed, 0, 0, a, 0);
}
void line(float x0, float y0, float x1, float y1, float w, uint32_t c) {
    float dx = x1 - x0, dy = y1 - y0, l = w / 2 / sqrtf(dx * dx + dy * dy + 1e-4f), nx = -dy * l, ny = dx * l;
    use(&h_flat_tr);
    vert(PVR_CMD_VERTEX, x0 + nx, y0 + ny, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX, x0 - nx, y0 - ny, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX, x1 + nx, y1 + ny, zed, 0, 0, c, 0); vert(PVR_CMD_VERTEX_EOL, x1 - nx, y1 - ny, zed, 0, 0, c, 0);
}
void dot(float x, float y, float r, uint32_t c) {
    static const float o[8][2] = { { -1, .4f }, { -1, -.4f }, { -.4f, 1 }, { -.4f, -1 }, { .4f, 1 }, { .4f, -1 }, { 1, .4f }, { 1, -.4f } };
    use(&h_flat_tr);
    for (int i = 0; i < 8; i++) vert(i == 7 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX, x + o[i][0] * r, y + o[i][1] * r, zed, 0, 0, c, 0);
}
void clock_text(char *b, double t) { int c = (int)(t * 1000 + .5); sprintf(b, "%d:%02d.%03d", c / 60000, c / 1000 % 60, c % 1000); }

/* ------------------------------------------------------------- frame */
static void sit_down(const View *v) {
    X0 = v->x0; Y0 = v->y0; X1 = v->x1; Y1 = v->y1; CX = (X0 + X1) / 2; CY = (Y0 + Y1) / 2; half_wide = (X1 - X0) / 2; half_high = (Y1 - Y0) / 2;
    cut = X0 > 0 || Y0 > 0 || X1 < 640 || Y1 < 480 ? 2 << 16 : 0;
}
typedef struct { matrix_t view; float F, cam[3], R[3], U[3], D[3]; int eyeless; } Eye;
static Eye eyes[MAXVIEW] __attribute__((aligned(32)));
void rd_frame(View *v, int n, float dt, void (*overlay)(void)) {
    stat_tris = stat_cars = 0;
    nview = n ? n : 1;
    const int show = n && v[0].mode == V_SHOW, scene = n && !show && trk && ReInfo;
    static int fog_for = -1;
    if (scene && fog_for != n) {                           /* the more eyes the nearer the haze */
        far_ = n > 2 ? 380 : n > 1 ? 520 : 750;
        pvr_fog_table_linear(far_ * .45f, far_ - 30);
        fog_for = n;
    }
    if (show && fog_for) { pvr_fog_table_linear(500, 900); fog_for = 0; }                 /* none in the menu */
    if (scene) traces(dt);
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    holes.at = holes.from; soft.at = soft.from;
    if (scene || show) for (int i = 0; i < n; i++) {
        sit_down(&v[i]);
        if (cut) { view_cut(NOW); view_cut(HOLES); view_cut(SOFT); }
        camera(&v[i], dt);
        if (scene) {
            reach = far_ * (.4f + .6f * rd_quality);
            find_cells();
            const int before = stat_tris, share = (39000 - stat_tris) / (n - i);          /* the memory of the chip takes about 34 bytes for each and needs some for the overlay; the same for each player */
            draw_cars();
            stat_cars += stat_tris - before;
            draw_cells(share - (stat_tris - before));
            background();
            Eye *e = &eyes[i];
            memcpy(e->view, view, sizeof view); e->F = F; memcpy(e->cam, cam, 12); memcpy(e->R, R, 12); memcpy(e->U, U, 12); memcpy(e->D, D, 12); e->eyeless = eyeless;
        } else {
            static const float m[4][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
            static tCarElt still;                          /* wheels as the file of the car has them */
            const CarFile *f = v[i].slot >= 0 ? models[v[i].slot].f : NULL;
            if (f) {
                for (int w = 0; w < 4; w++) {
                    tPosd *p = &still.priv.wheel[w].relPos;
                    still.info.wheel[w].wheelRadius = .33f; still.info.wheel[w].tireWidth = .28f;
                    p->x = w < 2 ? f->hi[0] * .60f : f->lo[0] * .58f; p->y = (w & 1 ? 1 : -1) * (f->hi[1] - .16f); p->z = f->lo[2] + .30f; p->az = w < 2 ? .35f : 0;
                }
                car_at(v[i].slot, v[i].paint, m, &still);
            }
        }
    }
    cut = 0;
    X0 = Y0 = 0; X1 = 640; Y1 = 480; CX = 320; CY = 240; half_wide = 320; half_high = 240;
    if (!scene) { pvr_prim(&h_flat, 32); vert(PVR_CMD_VERTEX, 0, 480, 1e-5f, 0, 0, 0xff080a10, 0); vert(PVR_CMD_VERTEX, 0, 0, 1e-5f, 0, 0, 0xff202a3c, 0); vert(PVR_CMD_VERTEX, 640, 480, 1e-5f, 0, 0, 0xff080a10, 0); vert(PVR_CMD_VERTEX_EOL, 640, 0, 1e-5f, 0, 0, 0xff202a3c, 0); }
    pvr_list_finish();
    if (holes.at > holes.from) { pvr_list_begin(PVR_LIST_PT_POLY); pvr_prim(holes.from, (holes.at - holes.from) * 32); pvr_list_finish(); }
    stat_corners = holes.at - holes.from; stat_soft = soft.at - soft.from;
    pvr_list_begin(PVR_LIST_TR_POLY);
    if (soft.at > soft.from) pvr_prim(soft.from, (soft.at - soft.from) * 32);
    if (scene) for (int i = 0; i < n; i++) {
        sit_down(&v[i]);
        if (cut) view_cut(0);
        const Eye *e = &eyes[i];
        memcpy(view, e->view, sizeof view); F = e->F; memcpy(cam, e->cam, 12); memcpy(R, e->R, 12); memcpy(U, e->U, 12); memcpy(D, e->D, 12); eyeless = e->eyeless;
        see_through();
    }
    cut = 0;
    X0 = Y0 = 0; X1 = 640; Y1 = 480; CX = 320; CY = 240; half_wide = 320; half_high = 240;
    now = NULL; zed = 10;
    if (overlay) overlay();
    pvr_list_finish();
    pvr_scene_finish();
}

/* ------------------------------------------------------------- start */
static void header(pvr_poly_hdr_t *h, pvr_list_t list, pvr_ptr_t tex, int fmt, int side, int mip, int fog, int add) {
    pvr_poly_cxt_t c;
    if (!tex) pvr_poly_cxt_col(&c, list);
    else {
        pvr_poly_cxt_txr(&c, list, fmt, side, side, tex, PVR_FILTER_BILINEAR);
        c.txr.mipmap = mip;
        c.txr.env = list == PVR_LIST_OP_POLY ? PVR_TXRENV_MODULATE : PVR_TXRENV_MODULATEALPHA;
    }
    c.gen.culling = PVR_CULLING_NONE;
    c.gen.fog_type = fog ? PVR_FOG_TABLE : PVR_FOG_DISABLE;
    if (list == PVR_LIST_TR_POLY) c.depth.write = PVR_DEPTHWRITE_DISABLE;
    if (add) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; }
    pvr_poly_compile(h, &c);
}
#define VQ565 (PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE)
#define VQ1555 (PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE)
static int room(uint32_t need) {
    if (need <= ncache) return 0;
    free(cache);
    cache = (TV *)memalign(32, need * sizeof(TV));
    ncache = cache ? need : 0;
    return cache ? 0 : -1;
}
int rd_init(const uint8_t *f) {
    pvr_init_params_t p = { { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1536 * 1024, 0, 0, 1, 3, 0 };
    if (pvr_init(&p) < 0) return -1;
    pvr_set_zclip(0.000001f);
    holes.most = 9000;
    holes.at = holes.from = (pvr_vertex_t *)memalign(32, (holes.most + 1) * 32);
    soft.most = 9000;
    soft.at = soft.from = (pvr_vertex_t *)memalign(32, (soft.most + 1) * 32);
    fontmem = pvr_mem_malloc(512 * 512 * 2); puffmem = pvr_mem_malloc(32 * 32 * 2); shadowmem = pvr_mem_malloc(32 * 32 * 2);
    if (!holes.from || !soft.from || !fontmem || !puffmem || !shadowmem || room(3000)) return -1;
    memcpy(widths, f + 4, 192);
    pvr_txr_load_ex(f + 224, fontmem, 512, 512, PVR_TXRLOAD_16BPP);
    static uint16_t b[32 * 32] __attribute__((aligned(32)));
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { float a = clampf(1 - hypotf(x - 15.5f, y - 15.5f) / 15.5f, 0, 1); b[y * 32 + x] = (uint16_t)(a * a * (3 - 2 * a) * 15.4f) << 12 | 0xfff; }
    pvr_txr_load_ex(b, puffmem, 32, 32, PVR_TXRLOAD_16BPP);
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { float dx = clampf((15.5f - fabsf(x - 15.5f)) / 6, 0, 1), dy = clampf((15.5f - fabsf(y - 15.5f)) / 6, 0, 1); b[y * 32 + x] = (uint16_t)(dx * dy * 15.4f) << 12 | 0xfff; }
    pvr_txr_load_ex(b, shadowmem, 32, 32, PVR_TXRLOAD_16BPP);
    const int fmt = PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED;
    header(&h_flat, PVR_LIST_OP_POLY, NULL, 0, 0, 0, 0, 0); header(&h_flat_tr, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 0, 0); header(&h_mark, PVR_LIST_TR_POLY, NULL, 0, 0, 0, 1, 0);
    header(&h_font, PVR_LIST_TR_POLY, fontmem, fmt, 512, 0, 0, 0); header(&h_puff, PVR_LIST_TR_POLY, puffmem, fmt, 32, 0, 1, 0); header(&h_glow, PVR_LIST_TR_POLY, puffmem, fmt, 32, 0, 0, 1);
    header(&h_shadow, PVR_LIST_TR_POLY, shadowmem, fmt, 32, 0, 1, 0);
    daylight();
    return 0;
}
int rd_picture(Pic *p, const uint8_t *f) {
    if (p->mem) { pvr_mem_free(p->mem); p->mem = NULL; }
    if (!f) return 0;
    uint32_t side, a;
    memcpy(&side, f, 4); memcpy(&a, f + 4, 4);
    uint32_t bytes = 2048;
    for (uint32_t s = side; s > 1; s >>= 1) bytes += s * s / 4;
    bytes = (bytes + 1 + 31) & ~31;
    if (!(p->mem = pvr_mem_malloc(bytes))) return -1;
    p->side = side;
    pvr_txr_load(f + 32, p->mem, bytes);
    header((pvr_poly_hdr_t *)p->h, PVR_LIST_TR_POLY, p->mem, a ? VQ1555 : VQ565, side, PVR_MIPMAP_ENABLE, 0, 0);
    return 0;
}
int rd_track(uint8_t *f, size_t bytes) {
    if (trackmem) pvr_mem_free(trackmem);
    free(h_pic); free(trk);
    free(h_soft);
    trackmem = NULL; h_pic = h_soft = NULL; trk = NULL;
    if (!f) return 0;
    TrackFile *t = (TrackFile *)f;
    if (bytes < sizeof *t || memcmp(t->magic, "DCT1", 4) || t->bytes != bytes) { free(f); return -1; }
    trackmem = pvr_mem_malloc(t->picbytes);
    h_pic = (pvr_poly_hdr_t *)memalign(32, t->npic * sizeof *h_pic);
    h_soft = (pvr_poly_hdr_t *)memalign(32, t->npic * sizeof *h_soft);
    if (!trackmem || !h_pic || !h_soft || room(t->most)) { printf("TC no room for the track: %u KB of pictures, free %u KB\n", (unsigned)t->picbytes / 1024, (unsigned)pvr_mem_available() / 1024); free(f); return -1; }
    pvr_txr_load(f + t->picdata, trackmem, t->picbytes);
    trk = t = (TrackFile *)realloc(f, t->picdata);         /* their memory is needed elsewhere */
    f = (uint8_t *)t;
    cells = (const Cell *)(f + t->cells); batches = (const Batch *)(f + t->batches); corners = (const Corner *)(f + t->corners); indices = (const uint16_t *)(f + t->index); pics = (const PicRec *)(f + t->pics);
    for (uint32_t i = 0; i < t->npic; i++) header(&h_pic[i], pics[i].holes ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY, (pvr_ptr_t)((char *)trackmem + pics[i].at), pics[i].holes ? VQ1555 : VQ565, pics[i].side, PVR_MIPMAP_ENABLE, 1, 0);
    for (uint32_t i = 0; i < t->npic; i++) header(&h_soft[i], PVR_LIST_TR_POLY, (pvr_ptr_t)((char *)trackmem + pics[i].at), pics[i].holes ? VQ1555 : VQ565, pics[i].side, PVR_MIPMAP_ENABLE, 1, 0);
    if (t->back >= 0) { const PicRec *b = &pics[t->back]; header(&h_back, PVR_LIST_OP_POLY, (pvr_ptr_t)((char *)trackmem + b->at), b->holes ? VQ1555 : VQ565, b->side, PVR_MIPMAP_ENABLE, 0, 0); }
    fog_colour = rgb(t->sky[0], t->sky[1], t->sky[2]);
    pvr_set_bg_color(t->sky[0], t->sky[1], t->sky[2]);
    pvr_fog_table_color(1, t->sky[0], t->sky[1], t->sky[2]);
    memcpy(sun, t->sun, 12);
    if (sun[2] < .3f) sun[2] = .3f;
    norm3(sun);
    rd_reset();
    return 0;
}
int rd_has_model(int car) { return models[car].f != NULL; }
int rd_model(int car, uint8_t *file, size_t bytes, uint32_t paints) {
    Model *m = &models[car];
    if (m->rim) pvr_mem_free(m->rim);
    for (int i = 0; i < 8; i++) if (m->paint[i]) pvr_mem_free(m->paint[i]);
    free(m->f);
    memset(m, 0, sizeof *m);
    if (!file) return 0;
    CarFile *f = (CarFile *)file;
    if (bytes < sizeof *f || memcmp(f->magic, "DCC1", 4)) { free(file); return -1; }
    /* the pictures follow each other without gaps, and may begin at any even byte */
    const uint8_t *from = file + f->pics;
    uint32_t big = f->paintbytes > f->rimbytes ? f->paintbytes : f->rimbytes;
    uint8_t *b = (uint8_t *)memalign(32, (big + 63) & ~31);
    int bad = !b;
    if (b) {
        m->rim = pvr_mem_malloc((f->rimbytes + 31) & ~31);
        if (m->rim) { memcpy(b, from, f->rimbytes); pvr_txr_load(b, m->rim, (f->rimbytes + 31) & ~31); header(&m->h_rim, PVR_LIST_OP_POLY, m->rim, VQ565, f->rimside, PVR_MIPMAP_ENABLE, 1, 0); } else bad = 1;
        for (uint32_t i = 0; i < f->npaint && i < 8; i++) if (paints >> i & 1) {
            if (!(m->paint[i] = pvr_mem_malloc((f->paintbytes + 31) & ~31))) { bad = 1; break; }
            memcpy(b, from + f->rimbytes + i * f->paintbytes, f->paintbytes);
            pvr_txr_load(b, m->paint[i], (f->paintbytes + 31) & ~31);
            pvr_poly_cxt_t c;
            pvr_poly_cxt_txr(&c, PVR_LIST_OP_POLY, VQ565, f->side, f->side, m->paint[i], PVR_FILTER_BILINEAR);
            c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.env = PVR_TXRENV_MODULATE; c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_TABLE; c.gen.specular = PVR_SPECULAR_ENABLE;
            pvr_poly_compile(&m->h_paint[i], &c);
        }
        free(b);
    }
    if (bad) printf("TC no room for car %d\n", car);
    m->f = (CarFile *)realloc(file, f->pics);
    return bad ? -1 : 0;
}
void rd_slot(int slot, int car, int paint) { if (slot < MAXSLOT) { slots[slot].car = car; slots[slot].paint = paint; } }
