/* (c) 2026 Pascal Papara, GPL v3 */
#include "rk_world.h"
#include <math.h>
#include <string.h>
static inline float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static inline int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

typedef struct { uint32_t n; float cell, x, y, z, scale, lift; uint32_t pad; } HgtHead;
typedef struct { uint32_t nvert, ntri, nx, ny; float x, y, cell; uint32_t nlist; } TriHead;
typedef struct { uint32_t n, nlist, pad[2]; } PostHead;

int rk_world_use(rkWorld *w, const void *hgts, const void *tris, const void *posts) {
    memset(w, 0, sizeof *w);
    if (hgts) {
        const HgtHead *h = hgts; w->hn = h->n; w->hcell = h->cell; w->hx = h->x; w->hy = h->y; w->hz = h->z; w->hscale = h->scale; w->roadlift = h->lift;
        w->hgt = (const int16_t *)(h + 1); w->hsurf = (const uint8_t *)(w->hgt + w->hn * w->hn);
    }
    if (!tris) return hgts ? 0 : 1;
    const TriHead *t = tris; w->nvert = t->nvert; w->ntri = t->ntri; w->nx = t->nx; w->ny = t->ny; w->gx = t->x; w->gy = t->y; w->gcell = t->cell;
    w->vert = (const float *)(t + 1); w->start = (const uint32_t *)(w->vert + 3 * w->nvert); w->tri = (const uint16_t *)(w->start + w->nx * w->ny + 1);
    w->list = w->tri + 3 * w->ntri; w->tsurf = (const uint8_t *)(w->list + t->nlist);
    if (posts) {                                         /* in the same grid */
        const PostHead *p = posts; w->npost = p->n; w->post = (const rkPost *)(p + 1); w->pstart = (const uint32_t *)(w->post + p->n); w->plist = (const uint16_t *)(w->pstart + w->nx * w->ny + 1);
    }
    return 0;
}

static inline float height(const rkWorld *w, int i, int k) { return w->hz + w->hscale * w->hgt[k * w->hn + i]; }

/* each square is two triangles, cut from (0,0) to (1,1) */
float rk_ground(const rkWorld *w, float x, float y, float n[3], uint8_t *surf) {
    if (!w->hn) return -1e6f;
    float u = (x - w->hx) / w->hcell, v = (y - w->hy) / w->hcell; int i = (int)u, k = (int)v;
    if (u < 0 || v < 0 || i >= w->hn - 1 || k >= w->hn - 1) return -1e6f;
    u -= i; v -= k;
    float a = height(w, i, k), b = height(w, i + 1, k), c = height(w, i, k + 1), d = height(w, i + 1, k + 1), gx, gy;
    if (u > v) { gx = b - a; gy = d - b; } else { gx = d - c; gy = c - a; }
    if (n) { float nx = -gx, ny = -gy, nz = w->hcell, l = 1 / sqrtf(nx * nx + ny * ny + nz * nz); n[0] = nx * l; n[1] = ny * l; n[2] = nz * l; }
    uint8_t s = w->hsurf[k * w->hn + i]; if (surf) *surf = s;
    return a + gx * u + gy * v + ((s & RK_KIND) == RK_ROAD ? w->roadlift : 0);
}

static int ray_tri(const rkWorld *w, int t, const float o[3], const float d[3], float *best, float n[3]) {
    const uint16_t *q = w->tri + 3 * t; const float *a = w->vert + 3 * q[0], *b = w->vert + 3 * q[1], *c = w->vert + 3 * q[2];
    float e[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, f[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
    float p[3] = { d[1] * f[2] - d[2] * f[1], d[2] * f[0] - d[0] * f[2], d[0] * f[1] - d[1] * f[0] }, det = dot(e, p);
    if (fabsf(det) < 1e-9f) return 0;
    float inv = 1 / det, s[3] = { o[0] - a[0], o[1] - a[1], o[2] - a[2] }, u = dot(s, p) * inv; if (u < -.0005f || u > 1.0005f) return 0;
    float r[3] = { s[1] * e[2] - s[2] * e[1], s[2] * e[0] - s[0] * e[2], s[0] * e[1] - s[1] * e[0] }, v = dot(d, r) * inv; if (v < -.0005f || u + v > 1.0005f) return 0;
    float x = dot(f, r) * inv; if (x < 0 || x >= *best) return 0;
    *best = x; n[0] = e[1] * f[2] - e[2] * f[1]; n[1] = e[2] * f[0] - e[0] * f[2]; n[2] = e[0] * f[1] - e[1] * f[0];
    float l = 1 / sqrtf(dot(n, n)); if (dot(n, d) > 0) l = -l;                 /* always against the ray */
    n[0] *= l; n[1] *= l; n[2] *= l; return 1;
}

int rk_ray(const rkWorld *w, const float o[3], const float d[3], float len, rkHit *hit) {
    float best = len; int found = 0;
    if (w->hn && d[2] < -.05f) {                         /* walks down to the ground: a plane, and again where that one is met */
        float t = 0, n[3]; uint8_t s = 0; int ok = 0;
        for (int k = 0; k < 4; k++) {
            float x = o[0] + d[0] * t, y = o[1] + d[1] * t, g = rk_ground(w, x, y, n, &s); if (g < -1e5f) { ok = 0; break; }
            float over = o[2] + d[2] * t - g, nd = dot(n, d); if (nd > -.01f) break;
            float step = -over * n[2] / nd; t += step; ok = 1; if (fabsf(step) < .002f) break;
        }
        if (ok && t < best && t > -1.5f) { best = t; hit->n[0] = n[0]; hit->n[1] = n[1]; hit->n[2] = n[2]; hit->surf = s; found = 1; }      /* below 0: the wheel is in the ground */
    }
    if (w->ntri) {
        float ex = o[0] + d[0] * len, ey = o[1] + d[1] * len;
        int x0 = (int)((fminf(o[0], ex) - w->gx) / w->gcell), x1 = (int)((fmaxf(o[0], ex) - w->gx) / w->gcell), y0 = (int)((fminf(o[1], ey) - w->gy) / w->gcell), y1 = (int)((fmaxf(o[1], ey) - w->gy) / w->gcell);
        x0 = clampi(x0, 0, w->nx - 1); x1 = clampi(x1, 0, w->nx - 1); y0 = clampi(y0, 0, w->ny - 1); y1 = clampi(y1, 0, w->ny - 1);
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) for (uint32_t k = w->start[y * w->nx + x]; k < w->start[y * w->nx + x + 1]; k++) {
            int t = w->list[k]; float n[3];
            if (ray_tri(w, t, o, d, &best, n)) { memcpy(hit->n, n, sizeof n); hit->surf = w->tsurf[t]; found = 1; }
        }
    }
    if (found) { hit->d = best; for (int k = 0; k < 3; k++) hit->p[k] = o[k] + d[k] * best; }
    return found;
}

void rk_near(const rkWorld *w, const float lo[3], const float hi[3], rkNear *out) {
    out->w = w; out->n = out->np = 0; memcpy(out->lo, lo, 12); memcpy(out->hi, hi, 12); if (!w->nx) return;
    int x0 = clampi((int)((lo[0] - w->gx) / w->gcell), 0, w->nx - 1), x1 = clampi((int)((hi[0] - w->gx) / w->gcell), 0, w->nx - 1);
    int y0 = clampi((int)((lo[1] - w->gy) / w->gcell), 0, w->ny - 1), y1 = clampi((int)((hi[1] - w->gy) / w->gcell), 0, w->ny - 1);
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        int g = y * w->nx + x;
        for (uint32_t k = w->start[g]; k < w->start[g + 1] && out->n < 96; k++) {
            int t = w->list[k]; const uint16_t *q = w->tri + 3 * t; const float *a = w->vert + 3 * q[0], *b = w->vert + 3 * q[1], *c = w->vert + 3 * q[2]; int in = 1;
            for (int i = 0; i < 3 && in; i++) if ((a[i] < lo[i] && b[i] < lo[i] && c[i] < lo[i]) || (a[i] > hi[i] && b[i] > hi[i] && c[i] > hi[i])) in = 0;
            if (in && (x1 > x0 || y1 > y0)) for (int i = 0; i < out->n; i++) if (out->t[i] == t) { in = 0; break; }
            if (in) out->t[out->n++] = t;
        }
        if (w->npost) for (uint32_t k = w->pstart[g]; k < w->pstart[g + 1] && out->np < 16; k++) {
            int t = w->plist[k]; const rkPost *p = w->post + t; int in = p->x + p->r > lo[0] && p->x - p->r < hi[0] && p->y + p->r > lo[1] && p->y - p->r < hi[1] && p->z < hi[2] && p->z + p->h > lo[2];
            if (in) for (int i = 0; i < out->np; i++) if (out->p[i] == t) { in = 0; break; }
            if (in) out->p[out->np++] = t;
        }
    }
}

/* the place on a triangle that is nearest to p (Ericson, Real-Time Collision Detection, the usual regions) */
static void nearest(const float *a, const float *b, const float *c, const float *p, float *o) {
    float ab[3], ac[3], ap[3]; for (int i = 0; i < 3; i++) { ab[i] = b[i] - a[i]; ac[i] = c[i] - a[i]; ap[i] = p[i] - a[i]; }
    float d1 = dot(ab, ap), d2 = dot(ac, ap); if (d1 <= 0 && d2 <= 0) { memcpy(o, a, 12); return; }
    float bp[3] = { p[0] - b[0], p[1] - b[1], p[2] - b[2] }, d3 = dot(ab, bp), d4 = dot(ac, bp); if (d3 >= 0 && d4 <= d3) { memcpy(o, b, 12); return; }
    float vc = d1 * d4 - d3 * d2; if (vc <= 0 && d1 >= 0 && d3 <= 0) { float v = d1 / (d1 - d3); for (int i = 0; i < 3; i++) o[i] = a[i] + v * ab[i]; return; }
    float cp[3] = { p[0] - c[0], p[1] - c[1], p[2] - c[2] }, d5 = dot(ab, cp), d6 = dot(ac, cp); if (d6 >= 0 && d5 <= d6) { memcpy(o, c, 12); return; }
    float vb = d5 * d2 - d1 * d6; if (vb <= 0 && d2 >= 0 && d6 <= 0) { float v = d2 / (d2 - d6); for (int i = 0; i < 3; i++) o[i] = a[i] + v * ac[i]; return; }
    float va = d3 * d6 - d5 * d4; if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { float v = (d4 - d3) / (d4 - d3 + d5 - d6); for (int i = 0; i < 3; i++) o[i] = b[i] + v * (c[i] - b[i]); return; }
    float q = 1 / (va + vb + vc), v = vb * q, u = vc * q; for (int i = 0; i < 3; i++) o[i] = a[i] + ab[i] * v + ac[i] * u;
}

int rk_ball(const rkNear *near, const float c[3], float r, rkHit *hits, int most) {
    const rkWorld *w = near->w; int n = 0; float normal[3]; uint8_t s;
    float g = rk_ground(w, c[0], c[1], normal, &s);
    if (g > -1e5f && (c[2] - g) * normal[2] < r && n < most) {
        rkHit *h = hits + n++; float dist = (c[2] - g) * normal[2]; memcpy(h->n, normal, 12); h->d = r - dist; h->surf = s; for (int i = 0; i < 3; i++) h->p[i] = c[i] - normal[i] * dist;
    }
    for (int k = 0; k < near->n && n < most; k++) {
        const uint16_t *q = w->tri + 3 * near->t[k]; float o[3]; nearest(w->vert + 3 * q[0], w->vert + 3 * q[1], w->vert + 3 * q[2], c, o);
        float d[3] = { c[0] - o[0], c[1] - o[1], c[2] - o[2] }, l = dot(d, d); if (l >= r * r || l < 1e-8f) continue;
        l = sqrtf(l); rkHit *h = hits + n; for (int i = 0; i < 3; i++) { h->n[i] = d[i] / l; h->p[i] = o[i]; }
        h->d = r - l; h->surf = w->tsurf[near->t[k]]; int same = 0;
        for (int i = 0; i < n; i++) if (dot(hits[i].n, h->n) > .995f) { if (h->d > hits[i].d) hits[i] = *h; same = 1; break; }    /* two triangles of one face */
        if (!same) n++;
    }
    for (int k = 0; k < near->np && n < most; k++) {
        const rkPost *p = w->post + near->p[k]; if (c[2] < p->z - r || c[2] > p->z + p->h) continue;
        float dx = c[0] - p->x, dy = c[1] - p->y, l = sqrtf(dx * dx + dy * dy); if (l >= r + p->r || l < 1e-4f) continue;
        rkHit *h = hits + n++; h->n[0] = dx / l; h->n[1] = dy / l; h->n[2] = 0; h->p[0] = p->x + h->n[0] * p->r; h->p[1] = p->y + h->n[1] * p->r; h->p[2] = c[2]; h->d = r + p->r - l; h->surf = RK_POST;
    }
    return n;
}
