/* Reads the files of convert/scene.py and moves the figures. Also runs on a PC, for tests. (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "view.h"
static const uint8_t *at, *end; static int bad;
static const void *take(size_t n, size_t each) { static const uint32_t nothing[16]; if (bad || (each && n > (size_t)(end - at) / each)) { bad = 1; return nothing; } const void *p = at; at += n * each; return p; }
static uint32_t num(void) { return *(const uint32_t *)take(1, 4); }
static float real(void) { return *(const float *)take(1, 4); }
static void mesh(Mesh *m) {
    m->n = num(); if (m->n > 65000) bad = 1;
    m->pos = take(m->n, 12); m->uv = take(m->n, 8); m->nrm = take(m->n, 4); m->nparts = num(); if (m->nparts > 256) bad = 1;
    if (bad || !(m->part = calloc(m->nparts + 1, sizeof(Part)))) { bad = 1; return; }
    for (uint32_t i = 0; i < m->nparts; i++) { m->part[i].n = num(); m->part[i].w = take(m->part[i].n, 2); if (bad) return; for (uint32_t k = 0; k < m->part[i].n; k++) if (m->part[i].w[k] != 0xffff && m->part[i].w[k] >= m->n) bad = 1; if ((size_t)at & 3 || (m->part[i].n && m->part[i].w[m->part[i].n - 1] != 0xffff)) bad = 1; }
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }, r = 0;
    for (uint32_t i = 0; i < m->n; i++) for (int k = 0; k < 3; k++) { float v = m->pos[i][k]; if (v < lo[k]) lo[k] = v; if (v > hi[k]) hi[k] = v; }
    for (int k = 0; k < 3; k++) { m->middle[k] = m->n ? (lo[k] + hi[k]) / 2 : 0; float e = m->n ? hi[k] - m->middle[k] : 0; r += e * e; }
    m->reach = sqrtf(r);
}
static void materials(const uint32_t *use, uint32_t n, uint32_t most) { for (uint32_t i = 0; i < n && !bad; i++) if (use[i] >= most) bad = 1; }
static void placed(Scene *s, Placed *p) {
    p->mesh[0] = num(); p->mesh[1] = num(); p->far = real(); p->seen = real(); p->m = take(12, 4); p->nuse[0] = num(); p->nuse[1] = num(); if (bad) return;
    for (int k = 0; k < 2; k++) { p->use[k] = take(p->nuse[k], 4); if (p->mesh[k] >= s->nmeshes || p->nuse[k] != s->mesh[p->mesh[k]].nparts) { bad = 1; return; } materials(p->use[k], p->nuse[k], s->nmaterials); if (bad) return;
        for (uint32_t i = 0; i < p->nuse[k]; i++) { int f = s->material[p->use[k][i]].flags; p->lists |= f & (ALPHA | ADD) ? 4 : f & MASKED ? 2 : 1; } }
    const Mesh *m = &s->mesh[p->mesh[0]]; float big = 0; for (int i = 0; i < 3; i++) p->middle[i] = p->m[i][0] * m->middle[0] + p->m[i][1] * m->middle[1] + p->m[i][2] * m->middle[2] + p->m[i][3];
    for (int i = 0; i < 3; i++) { float l = p->m[0][i] * p->m[0][i] + p->m[1][i] * p->m[1][i] + p->m[2][i] * p->m[2][i]; if (l > big) big = l; }
    p->reach = m->reach * sqrtf(big); const float (*k)[4] = p->m;
    p->mirrored = k[0][0] * (k[1][1] * k[2][2] - k[1][2] * k[2][1]) - k[0][1] * (k[1][0] * k[2][2] - k[1][2] * k[2][0]) + k[0][2] * (k[1][0] * k[2][1] - k[1][1] * k[2][0]) < 0;
}
static void figure(const Scene *s, Figure *f) {
    for (int k = 0; k < 2; k++) { Skin *q = &f->skin[k]; mesh(&q->mesh); if (bad) return; q->use = take(q->mesh.nparts, 4); materials(q->use, q->mesh.nparts, s->nmaterials); q->bone = take(q->mesh.n, 4); q->weight = take(q->mesh.n, 4); }
    f->nbones = num(); if (bad || !f->nbones || f->nbones > 255) { bad = 1; return; }
    f->parent = take((f->nbones + 1) & ~1u, 2); f->back = take(f->nbones, 48); f->size = take(f->nbones, 12); f->nmoves = num(); if (f->nmoves > 4) bad = 1;
    for (uint32_t i = 0; i < f->nbones && !bad; i++) if (f->parent[i] >= (int)i) bad = 1;
    for (int q = 0; q < 2; q++) for (uint32_t i = 0; i < f->skin[q].mesh.n && !bad; i++) for (int k = 0; k < 4; k++) { int b = f->skin[q].bone[i][k]; if (b >= (int)f->nbones) bad = 1; else if (!k || (!q && f->skin[q].weight[i][k])) f->need[q][b] = 1; }
    for (int q = 0; q < 2 && !bad; q++) for (int i = f->nbones - 1; i >= 0; i--) if (f->need[q][i] && f->parent[i] >= 0) f->need[q][f->parent[i]] = 1;
    for (uint32_t i = 0; i < f->nmoves && !bad; i++) { Move *m = &f->move[i]; m->frames = num(); m->fps = real(); if (bad || !m->frames || m->frames > 100000 || !(m->fps > 0 && m->fps < 1000)) { bad = 1; return; } m->turn = take(m->frames * f->nbones, 8); m->move = take(m->frames * f->nbones, 12); }
}
const char *scene_open(Scene *s, const uint8_t *file, size_t size) {
    memset(s, 0, sizeof *s); at = file; end = file + size; bad = 0; if (memcmp(take(1, 4), "PRS2", 4)) return "not a file of convert.py, or of an older one";
    s->ntextures = num(); s->nmaterials = num(); s->nmeshes = num(); s->nplaced = num(); s->nfigures = num(); s->nsounds = num(); s->wide = num(); s->high = num(); s->x0 = real(); s->y0 = real(); s->cell = real();
    memcpy(s->light, take(3, 4), 12); memcpy(s->light_colour, take(3, 4), 12); memcpy(s->start, take(12, 4), 48);
    if (bad || s->ntextures > 4096 || s->nmaterials > 4096 || s->nmeshes > 16384 || s->nplaced > 65536 || s->nfigures > 256 || s->nsounds > 1024 || s->wide > 4096 || s->high > 4096 || !(s->cell > 0)) return "damaged file";
    s->texture = calloc(s->ntextures + 1, sizeof(Texture)); s->mesh = calloc(s->nmeshes + 1, sizeof(Mesh)); s->placed = calloc(s->nplaced + 1, sizeof(Placed)); s->figure = calloc(s->nfigures + 1, sizeof(Figure)); s->sound = calloc(s->nsounds + 1, sizeof(Sound)); if (!s->texture || !s->mesh || !s->placed || !s->figure || !s->sound) return "out of memory";
    for (uint32_t i = 0; i < s->ntextures; i++) {
        Texture *t = &s->texture[i]; uint32_t f = num(); t->form = f & 3; t->squeezed = f >> 2; t->size = num(); uint32_t o = num(), n = 0; if (f > 7 || t->form > 2 || t->size < 8 || t->size > 1024 || t->size & (t->size - 1)) return "damaged file";
        for (uint32_t k = t->size; k; k /= 2) n += k * k; n = t->squeezed ? 2048 + 1 + n / 4 : n * 2 + 6;
        if (o > size || n > size - o) return "damaged file"; t->data = file + o; t->bytes = n;
    }
    for (uint32_t i = 0; i < s->nsounds; i++) { uint32_t o = num(); if (o > size) return "damaged file"; s->sound[i].data = file + o; }
    s->material = take(s->nmaterials, sizeof(Material)); for (uint32_t i = 0; i < s->nmaterials && !bad; i++) if (s->material[i].texture >= (int)s->ntextures) bad = 1;
    for (uint32_t i = 0; i < s->nmeshes && !bad; i++) mesh(&s->mesh[i]);
    for (uint32_t i = 0; i < s->nplaced && !bad; i++) placed(s, &s->placed[i]);
    for (uint32_t i = 0; i < s->nfigures && !bad; i++) figure(s, &s->figure[i]);
    for (uint32_t i = 0; i < s->nsounds; i++) { s->sound[i].rate = num(); s->sound[i].size = num(); if (s->sound[i].size > size - (s->sound[i].data - file)) bad = 1; }
    s->ground = take((size_t)s->wide * s->high, 2);
    return bad ? "damaged file" : NULL;
}
int scene_ground(const Scene *s, float x, float y) {
    if (!s->wide) return (int)s->start[2][3];
    x = (x - s->x0) / s->cell; y = (y - s->y0) / s->cell; if (!(x >= 0 && y >= 0 && x < s->wide && y < s->high)) return BLOCKED;
    return s->ground[(int)y * s->wide + (int)x];
}
static void mix(float *o, const float *a, const float *b, float k, int n) { float d = 0, l = 0; if (n == 4) for (int i = 0; i < 4; i++) d += a[i] * b[i]; float e = d < 0 ? -k : k; for (int i = 0; i < n; i++) o[i] = a[i] * (1 - k) + b[i] * e; if (n == 4) { for (int i = 0; i < 4; i++) l += o[i] * o[i]; l = l > 0 ? 1 / sqrtf(l) : 1; for (int i = 0; i < 4; i++) o[i] *= l; } }
static void sample(const Move *m, uint32_t bones, uint32_t b, float time, float *q, float *v, int rough) {
    float p = time * m->fps, w = floorf(p); uint32_t i = (uint32_t)w % m->frames, j = (i + 1) % m->frames; float x[4], y[4]; const int16_t *s = m->turn[i * bones + b], *t = m->turn[j * bones + b];
    if (rough) { for (int k = 0; k < 4; k++) q[k] = s[k] * (1 / 32767.f); for (int k = 0; k < 3; k++) v[k] = m->move[i * bones + b][k]; return; }
    for (int k = 0; k < 4; k++) { x[k] = s[k]; y[k] = t[k]; }
    mix(q, x, y, p - w, 4); mix(v, m->move[i * bones + b], m->move[j * bones + b], p - w, 3);
}
void figure_pose(const Figure *f, int far, float time, float way, float walk, const float *where, float turn, float (*pos)[3], float (*nrm)[3]) {
    static float w[255][3][4], k[255][3][4]; float c = cosf(turn), e = sinf(turn); if (!f->nmoves) return; if (far) walk = walk > .5f;
    for (uint32_t b = 0; b < f->nbones; b++) {
        if (!f->need[far][b]) continue;
        float q[4] = { 0, 0, 0, 1 }, v[3] = { 0, 0, 0 }, r[4], u[3];
        if (f->nmoves < 2 || walk < .99f) sample(&f->move[0], f->nbones, b, time, q, v, far);
        if (f->nmoves > 1 && walk > .01f) { sample(&f->move[1], f->nbones, b, way, r, u, far); if (walk < .99f) { mix(q, q, r, walk, 4); mix(v, v, u, walk, 3); } else { memcpy(q, r, 16); memcpy(v, u, 12); } }
        float X = q[0], Y = q[1], Z = q[2], W = q[3]; const float *z = f->size[b];
        float m[3][4] = { { (1 - 2 * (Y * Y + Z * Z)) * z[0], 2 * (X * Y - Z * W) * z[1], 2 * (X * Z + Y * W) * z[2], v[0] }, { 2 * (X * Y + Z * W) * z[0], (1 - 2 * (X * X + Z * Z)) * z[1], 2 * (Y * Z - X * W) * z[2], v[1] }, { 2 * (X * Z - Y * W) * z[0], 2 * (Y * Z + X * W) * z[1], (1 - 2 * (X * X + Y * Y)) * z[2], v[2] } };
        const float place[3][4] = { { c, -e, 0, where[0] }, { e, c, 0, where[1] }, { 0, 0, 1, where[2] } }; const float (*p)[4] = f->parent[b] < 0 ? place : (const float (*)[4])w[f->parent[b]];
        for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) w[b][i][j] = p[i][0] * m[0][j] + p[i][1] * m[1][j] + p[i][2] * m[2][j] + (j == 3 ? p[i][3] : 0);
        for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) k[b][i][j] = w[b][i][0] * f->back[b][0][j] + w[b][i][1] * f->back[b][1][j] + w[b][i][2] * f->back[b][2][j] + (j == 3 ? w[b][i][3] : 0);
    }
    const Skin *s = &f->skin[far];
    for (uint32_t i = 0; i < s->mesh.n; i++) {
        const float *p = s->mesh.pos[i]; const int8_t *n = s->mesh.nrm[i]; const uint8_t *b = s->bone[i], *g = s->weight[i]; float o[3] = { 0, 0, 0 };
        if (far || g[0] == 255) { const float (*m)[4] = (const float (*)[4])k[b[0]]; for (int a = 0; a < 3; a++) o[a] = m[a][0] * p[0] + m[a][1] * p[1] + m[a][2] * p[2] + m[a][3]; }
        else for (int j = 0; j < 4 && g[j]; j++) { const float (*m)[4] = (const float (*)[4])k[b[j]]; float h = g[j] * (1 / 255.f); for (int a = 0; a < 3; a++) o[a] += h * (m[a][0] * p[0] + m[a][1] * p[1] + m[a][2] * p[2] + m[a][3]); }
        const float (*m)[4] = (const float (*)[4])k[b[0]]; for (int a = 0; a < 3; a++) { pos[i][a] = o[a]; nrm[i][a] = (m[a][0] * n[0] + m[a][1] * n[1] + m[a][2] * n[2]) * (1 / 127.f); }     /* the heaviest bone turns the direction */
    }
}
