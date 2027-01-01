/* What lies behind walls does not have to be drawn. The big sides of everything that never moves are painted into a small
   picture that only knows how near they are; whatever would lie behind it everywhere is left out. (c) 2026 Pascal Papara. GPL v3 */
#ifdef TOWN
#define FINER 2
#else
#define FINER 1
#endif
enum { HW = 40 * FINER, HH = 30 * FINER, SQUARE = 640 / HW, SIDES = 3000, PAINTED = 260 };
typedef struct { float v[3][3]; uint8_t both; } Wall;
static Wall *wall; static uint32_t *walls_of, nstill; static float (*bounds)[2][3]; static float veil[HH][HW]; static int veiled;

static int wallsof(const Placed *q, float least, Wall *to) {      /* how many sides at least that big one thing has */
    const Mesh *m = &s->mesh[q->mesh[0]]; int n = 0; if (!q->m) return 0;
    for (uint32_t k = 0; k < m->nparts; k++) {
        int f = s->material[q->use[0][k]].flags; if (f & (ALPHA | ADD | MASKED)) continue; const uint16_t *w = m->part[k].w, *end = w + m->part[k].n; if (m->part[k].n < 3) continue;
        for (; w + 2 < end; w++) {
            if (w[2] == 0xffff) { w += 2; continue; }
            if (w[0] == w[1] || w[1] == w[2] || w[0] == w[2]) continue; Wall t; float a[3], b[3], r[3], n_[3] = { 0, 0, 0 }, up[3];
            for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { const float *p = m->pos[w[i]]; t.v[i][j] = q->m[j][0] * p[0] + q->m[j][1] * p[1] + q->m[j][2] * p[2] + q->m[j][3]; n_[j] += m->nrm[w[i]][j]; }
            for (int j = 0; j < 3; j++) { a[j] = t.v[1][j] - t.v[0][j]; b[j] = t.v[2][j] - t.v[0][j]; } cross(r, a, b); if (dot(r, r) < 4 * least * least) continue;
            for (int j = 0; j < 3; j++) { float c[3] = { q->m[j][0], q->m[j][1], q->m[j][2] }; up[j] = dot(c, n_); } if (dot(up, r) < 0) { memcpy(a, t.v[1], 12); memcpy(t.v[1], t.v[2], 12); memcpy(t.v[2], a, 12); }
            t.both = (f & BOTH) != 0; if (to) to[n] = t; n++;
        }
    }
    return n;
}
static void walls_init(void) {
    nstill = 0; while (nstill < s->nplaced && s->placed[nstill].m) nstill++; if (!(walls_of = malloc((nstill + 1) * 4)) || !(bounds = malloc(s->nmeshes * sizeof *bounds + 4))) { nstill = 0; return; }
    for (uint32_t i = 0; i < s->nmeshes; i++) { const Mesh *m = &s->mesh[i]; for (int j = 0; j < 3; j++) { bounds[i][0][j] = 1e9f; bounds[i][1][j] = -1e9f; } for (uint32_t k = 0; k < m->n; k++) for (int j = 0; j < 3; j++) { float v = m->pos[k][j]; if (v < bounds[i][0][j]) bounds[i][0][j] = v; if (v > bounds[i][1][j]) bounds[i][1][j] = v; } }
    float least = 8000; int n; for (;; least *= 1.5f) { n = 0; for (uint32_t i = 0; i < nstill; i++) n += wallsof(&s->placed[i], least, NULL); if (n <= SIDES) break; }
    if (!(wall = malloc(n * sizeof *wall + 4))) { nstill = 0; return; } n = 0; for (uint32_t i = 0; i < nstill; i++) { walls_of[i] = n; n += wallsof(&s->placed[i], least, wall + n); } walls_of[nstill] = n;
}
static int paint(const Wall *q, const float (*m)[4]) {      /* m: where it stands, or NULL */
    float t[3][3], a[3], b[3], u[3], d[3]; const float (*v)[3] = q->v; if (m) { for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) t[i][j] = m[j][0] * v[i][0] + m[j][1] * v[i][1] + m[j][2] * v[i][2] + m[j][3]; v = (const float (*)[3])t; }
    for (int j = 0; j < 3; j++) { a[j] = v[1][j] - v[0][j]; b[j] = v[2][j] - v[0][j]; d[j] = eye[j] - v[0][j]; } cross(u, a, b); float away_ = dot(d, u); if (away_ <= 0 && !q->both) return 0; norm(u); away_ = dot(d, u); if ((away_ < 2 && !q->both) || (away_ < 2 && away_ > -2)) return 0;
    float p[3][3], o[5][2]; int n = 0; for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) d[j] = v[i][j] - eye[j]; p[i][0] = dot(d, ax) * zoom; p[i][1] = dot(d, ay) * zoom; p[i][2] = dot(d, az); }
    for (int i = 0; i < 3; i++) {                       /* cut off what is behind the eye */
        const float *a = p[i], *b = p[(i + 1) % 3]; if (a[2] >= NEAR) { float w = 1 / a[2]; o[n][0] = (320 + a[0] * w) * (1.f / SQUARE); o[n++][1] = (240 - a[1] * w) * (1.f / SQUARE); }
        if ((a[2] >= NEAR) != (b[2] >= NEAR)) { float k = (NEAR - a[2]) / (b[2] - a[2]), w = 1 / NEAR; o[n][0] = (320 + (a[0] + (b[0] - a[0]) * k) * w) * (1.f / SQUARE); o[n++][1] = (240 - (a[1] + (b[1] - a[1]) * k) * w) * (1.f / SQUARE); }
    }
    if (n < 3) return 0; float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f; for (int i = 0; i < n; i++) { if (o[i][0] < x0) x0 = o[i][0]; if (o[i][0] > x1) x1 = o[i][0]; if (o[i][1] < y0) y0 = o[i][1]; if (o[i][1] > y1) y1 = o[i][1]; }
    if (x1 < 0 || y1 < 0 || x0 > HW || y0 > HH || (x1 - x0) * (y1 - y0) < 5) return 0;
    /* 1 / depth is a plane over the picture */
    float k = -1 / away_, gx = dot(u, ax) * k * SQUARE / zoom, gy = -dot(u, ay) * k * SQUARE / zoom, g0 = dot(u, az) * k - gx * (HW / 2) - gy * (HH / 2); int j0 = y0 < 0 ? 0 : (int)(y0 + .5f), j1 = y1 > HH ? HH : (int)(y1 + .5f);
    float l_[HH], r_[HH]; for (int j = j0; j < j1; j++) { l_[j] = 1e9f; r_[j] = -1e9f; }
    for (int i = 0; i < n; i++) {
        const float *a = o[i], *b = o[(i + 1) % n]; if (a[1] > b[1]) { const float *c = a; a = b; b = c; } int c0 = a[1] < 0 ? 0 : (int)(a[1] + .5f), c1 = b[1] > HH ? HH : (int)(b[1] + .5f); if (c0 >= c1) continue;
        float k = (b[0] - a[0]) / (b[1] - a[1]), x = a[0] + (c0 + .5f - a[1]) * k; for (int j = c0; j < c1; j++, x += k) { if (x < l_[j]) l_[j] = x; if (x > r_[j]) r_[j] = x; }
    }
    for (int j = j0; j < j1; j++) {
        float y = j + .5f, l = l_[j], r = r_[j];
        int i0 = l < 0 ? 0 : l > HW ? HW : (int)(l + .5f), i1 = r < 0 ? 0 : r > HW ? HW : (int)(r + .5f); float w = g0 + gy * y + gx * (i0 + .5f), *t = veil[j] + i0; for (int i = i0; i < i1; i++, w += gx, t++) if (w > *t) *t = w;
    }
    return 1;
}
static void veil_(void) {                               /* sight is sorted: what is near first */
    memset(veil, 0, sizeof veil); veiled = 0; int looked = 0; for (int i = 0; i < nsight && veiled < PAINTED && looked < 5 * PAINTED; i++) { const Placed *q = &s->placed[sight[i]]; uint32_t k = q->of ? (uint32_t)q->of - 1 : (uint32_t)sight[i]; if (k >= nstill) continue; for (uint32_t w = walls_of[k]; w < walls_of[k + 1]; w++, looked++) veiled += paint(&wall[w], q->of ? q->m : NULL); }
}
static int hidden(const float (*b)[3], const float (*m)[4]) {     /* a box: is it behind the walls wherever one could see it? */
    if (!veiled) return 0; float o[3], e[3][3], x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, z0 = 1e9f, d[3];
    for (int j = 0; j < 3; j++) d[j] = m[j][0] * b[0][0] + m[j][1] * b[0][1] + m[j][2] * b[0][2] + m[j][3] - eye[j]; o[0] = dot(d, ax) * zoom; o[1] = dot(d, ay) * zoom; o[2] = dot(d, az);
    for (int i = 0; i < 3; i++) { float l = b[1][i] - b[0][i], c[3] = { m[0][i] * l, m[1][i] * l, m[2][i] * l }; e[i][0] = dot(c, ax) * zoom; e[i][1] = dot(c, ay) * zoom; e[i][2] = dot(c, az); }
    for (int i = 0; i < 8; i++) { float x = o[0], y = o[1], z = o[2]; for (int k = 0; k < 3; k++) if (i & 1 << k) { x += e[k][0]; y += e[k][1]; z += e[k][2]; } if (z < NEAR * 2) return 0; float w = 1 / z; x *= w; y *= w; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; if (z < z0) z0 = z; }
    x0 = (320 + x0) / SQUARE - .6f; x1 = (320 + x1) / SQUARE + .6f; float t = (240 - y1) / SQUARE - .6f, u = (240 - y0) / SQUARE + .6f; if (x1 < 0 || u < 0 || x0 >= HW || t >= HH) return 1;
    int i0 = x0 < 0 ? 0 : (int)x0, i1 = x1 >= HW ? HW - 1 : (int)x1, j0 = t < 0 ? 0 : (int)t, j1 = u >= HH ? HH - 1 : (int)u; float w = 1.01f / z0;
    for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) if (veil[j][i] < w) return 0;
    return 1;
}
