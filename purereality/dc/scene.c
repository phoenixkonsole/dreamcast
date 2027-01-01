/* Reads the files of convert/scene.py and moves the figures. Also runs on a PC, for tests. (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "view.h"
int scene_spare; static const uint8_t *at, *end; static int bad;
static const void *take(size_t n, size_t each) { static const uint32_t nothing[16]; if (bad || (each && n > (size_t)(end - at) / each)) { bad = 1; return nothing; } const void *p = at; at += n * each; return p; }
static uint32_t num(void) { return *(const uint32_t *)take(1, 4); }
static uint32_t half(void) { return *(const uint16_t *)take(1, 2); }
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
static const uint8_t *shades(uint32_t n) {             /* two points in each byte: 7 as usual, below it darker, above it lighter */
    uint32_t b = (n + 7) / 8 * 4; const uint8_t *p = take(b, 1); for (uint32_t i = 0; !bad && i < b; i++) if ((p[i] & 15) > 10 || p[i] >> 4 > 10) bad = 1; return p;
}
int scene_close_up(const Scene *s, Close *c, const uint8_t *file, size_t size) {
    at = file; end = file + size; bad = 0; memset(c, 0, sizeof *c); mesh(&c->mesh); c->nuse = num(); c->use = take(c->nuse, 4); if (!bad && c->nuse == c->mesh.nparts) materials(c->use, c->nuse, s->nmaterials); else bad = 1;
    if (!bad && num()) { c->baked = shades(c->mesh.n); c->sun = take((c->mesh.n + 1) & ~1u, 2); } if (bad) { free(c->mesh.part); c->mesh.part = NULL; } return !bad;
}
static void placed(Scene *s, Placed *p) {
    p->mesh[0] = num(); p->mesh[1] = num(); p->mesh[2] = num(); p->far = real(); p->seen = real(); p->m = take(12, 4); p->nuse[0] = num(); p->nuse[1] = num(); p->nuse[2] = num(); if (bad) return;
    for (int k = 0; k < 3; k++) { p->use[k] = take(p->nuse[k], 4); if (p->mesh[k] >= s->nmeshes || p->nuse[k] != s->mesh[p->mesh[k]].nparts) { bad = 1; return; } materials(p->use[k], p->nuse[k], s->nmaterials); if (bad) return;
        for (uint32_t i = 0; i < p->nuse[k]; i++) { int f = s->material[p->use[k][i]].flags; p->lists |= (f & (ALPHA | ADD) ? 4 : f & MASKED ? 2 : 1) | (f & SHINY ? 4 : 0); } }
    uint32_t lit = num(), sun = num(), all = 0, day = 0;
    for (int k = 0; lit && k < 3; k++) { p->baked[k] = shades(s->mesh[p->mesh[k]].n); all += (s->mesh[p->mesh[k]].n + 7) / 8 * 4; s->baked = 1; }
    for (int k = 0; sun && k < 3; k++) { uint32_t n = (s->mesh[p->mesh[k]].n + 1) & ~1u; p->sun[k] = take(n, 2); day += n * 2; s->moves = 1; }
    p->more = num(); p->nmore = num(); if (bad || (lit && lit != all) || (sun && sun != day)) { bad = 1; return; }
    const Mesh *m = &s->mesh[p->mesh[0]]; float big = 0; for (int i = 0; i < 3; i++) p->middle[i] = p->m[i][0] * m->middle[0] + p->m[i][1] * m->middle[1] + p->m[i][2] * m->middle[2] + p->m[i][3];
    for (int i = 0; i < 3; i++) { float l = p->m[0][i] * p->m[0][i] + p->m[1][i] * p->m[1][i] + p->m[2][i] * p->m[2][i]; if (l > big) big = l; }
    p->reach = m->reach * sqrtf(big); const float (*k)[4] = p->m;
    p->mirrored = k[0][0] * (k[1][1] * k[2][2] - k[1][2] * k[2][1]) - k[0][1] * (k[1][0] * k[2][2] - k[1][2] * k[2][0]) + k[0][2] * (k[1][0] * k[2][1] - k[1][1] * k[2][0]) < 0;
}
static void crown(Figure *f) {                          /* which way the head's own bone points up, when it stands as it was made */
    int b = bad || !f->limb ? -1 : f->limb[9].bone; f->crown[0] = 1; if (b < 0) return; float d[3], l = 0; for (int k = 0; k < 3; k++) { d[k] = f->back[b][k][2]; l += d[k] * d[k]; } l = l > 0 ? 1 / sqrtf(l) : 0; for (int k = 0; k < 3; k++) f->crown[k] = d[k] * l; }
static void figure(const Scene *s, Figure *f) {
    for (int k = 0; k < 3; k++) { Skin *q = &f->skin[k]; mesh(&q->mesh); if (bad) return; q->use = take(q->mesh.nparts, 4); materials(q->use, q->mesh.nparts, s->nmaterials); q->bone = take(q->mesh.n, 4); q->weight = take(q->mesh.n, 4); }
    f->nbones = num(); if (bad || !f->nbones || f->nbones > 255) { bad = 1; return; }
    f->parent = take((f->nbones + 1) & ~1u, 2); f->back = take(f->nbones, 48); f->size = take(f->nbones, 12); f->nmoves = num(); int like_ = f->nmoves >> 16 ? (int)(f->nmoves & 0xffff) : -1; if (like_ >= 0) { if (like_ >= f - s->figure || s->figure[like_].nbones != f->nbones) { bad = 1; return; } f->move = s->figure[like_].move; f->nmoves = s->figure[like_].nmoves; }     /* moves like another one */
    else if (f->nmoves > 256 || !(f->move = calloc(f->nmoves + 1, sizeof(Move)))) { bad = 1; return; }
    for (uint32_t i = 0; i < f->nbones && !bad; i++) if (f->parent[i] >= (int)i) bad = 1;
    for (int q = 0; q < 3; q++) for (uint32_t i = 0; i < f->skin[q].mesh.n && !bad; i++) for (int k = 0; k < 4; k++) { int b = f->skin[q].bone[i][k]; if (b >= (int)f->nbones) bad = 1; else if (!k || (q < 2 && f->skin[q].weight[i][k])) f->need[q][b] = 1; }
    for (int q = 0; q < 3 && !bad; q++) for (int i = f->nbones - 1; i >= 0; i--) if (f->need[q][i] && f->parent[i] >= 0) f->need[q][f->parent[i]] = 1;
    for (uint32_t i = 0; like_ < 0 && i < f->nmoves && !bad; i++) { Move *m = &f->move[i]; m->frames = num(); if (m->frames >> 31) { const uint32_t who = m->frames >> 16 & 0x7fff, no = m->frames & 0xffff; if (who >= (uint32_t)(f - s->figure) || s->figure[who].nbones != f->nbones || no >= s->figure[who].nmoves) { bad = 1; return; } *m = s->figure[who].move[no]; continue; } m->fps = real(); if (bad || !m->frames || m->frames > 100000 || !(m->fps > 0 && m->fps < 1000)) { bad = 1; return; } m->nt = half(); m->nm = half(); if (bad || m->nt > f->nbones || m->nm > f->nbones) { bad = 1; return; }
        m->turns = take(f->nbones, 2); m->moves = take(f->nbones, 2); if (bad) return; for (uint32_t b = 0; b < f->nbones; b++) if (m->turns[b] >= m->nt || m->moves[b] >= m->nm || -1 - m->turns[b] >= (int)f->nbones - m->nt || -1 - m->moves[b] >= (int)f->nbones - m->nm) { bad = 1; return; }
        m->turn0 = take(f->nbones - m->nt, 8); m->move0 = take(f->nbones - m->nm, 12); m->turn = take(m->frames * m->nt, 8); m->move = take(m->frames * m->nm, 12); }
    f->limb = take(10, sizeof(Limb)); f->front = real(); for (int i = 0; i < 10 && !bad; i++) if (f->limb[i].bone >= (int)f->nbones) bad = 1;
    crown(f);
}
size_t scene_core(const uint8_t *head, size_t size) {   /* the first texture, or the first sound, stands behind everything else */
    uint32_t n[37]; memcpy(n, head, sizeof n); if (memcmp(head, "PRS9", 4)) return size; uint32_t o = n[1] ? n[34 + 2] : n[6] ? n[34] : size; return o < 136 || o > size ? size : o;
}
const char *scene_open(Scene *s, const uint8_t *file, size_t size) {
    memset(s, 0, sizeof *s); at = file; end = file + size; bad = 0; if (size >= 148) end = file + scene_core(file, size); if (memcmp(take(1, 4), "PRS9", 4)) return "not a file of convert.py, or of an older one";
    s->ntextures = num(); s->nmaterials = num(); s->nmeshes = num(); s->nplaced = num(); s->nfigures = num(); s->nsounds = num(); s->nlamps = num(); s->wide = num(); s->high = num(); s->x0 = real(); s->y0 = real(); s->cell = real();
    memcpy(s->light, take(3, 4), 12); memcpy(s->light_colour, take(3, 4), 12); memcpy(s->start, take(12, 4), 48); memcpy(s->haze, take(3, 4), 12);
    if (bad || s->ntextures > 4096 || s->nmaterials > 4096 || s->nmeshes > 16384 || s->nplaced > 65536 || s->nfigures > 256 || s->nsounds > 1024 || s->nlamps > 4096 || s->wide > 4096 || s->high > 4096 || !(s->cell > 0) || !(s->haze[0] >= 0) || !(s->haze[1] > s->haze[0]) || !(s->haze[2] >= 1000) || s->haze[2] > 1e6f) return "damaged file";
    s->texture = calloc(s->ntextures + 1, sizeof(Texture)); s->mesh = calloc(s->nmeshes + 1, sizeof(Mesh)); s->placed = calloc(s->nplaced + 1 + scene_spare, sizeof(Placed)); s->figure = calloc(s->nfigures + 1, sizeof(Figure)); s->sound = calloc(s->nsounds + 1, sizeof(Sound)); if (!s->texture || !s->mesh || !s->placed || !s->figure || !s->sound) return "out of memory";
    for (uint32_t i = 0; i < s->ntextures; i++) {
        Texture *t = &s->texture[i]; uint32_t f = num(); t->form = f & 3; t->squeezed = f >> 2 & 1; t->day = f >> 3; t->size = num(); uint32_t o = num(), n = 0; t->fine = num(); t->more = num(); if (f > 23 || (t->day && !t->squeezed) || t->form > 2 || t->size < 8 || t->size > 1024 || t->size & (t->size - 1)) return "damaged file";
        for (uint32_t k = t->size; k; k /= 2) n += k * k; n = t->squeezed ? 2048 + 1 + n / 4 : n * 2 + 6;
        if (o > size || n > size - o) return "damaged file"; t->data = file + o; t->bytes = n; if (t->day) { if (t->fine != 9 || t->more > size || ((n + 2047) & ~2047u) * 9 > size - t->more) return "damaged file"; s->moves = 1; continue; } if (t->fine && (!t->squeezed || t->fine <= t->size || t->fine > 1024 || t->fine & (t->fine - 1) || t->more > size || 2048 + t->fine * t->fine / 3 > size - t->more)) return "damaged file";
    }
    for (uint32_t i = 0; i < s->nsounds; i++) { uint32_t o = num(); if (o > size) return "damaged file"; s->sound[i].data = file + o; }
    s->material = take(s->nmaterials, sizeof(Material)); for (uint32_t i = 0; i < s->nmaterials && !bad; i++) if (s->material[i].texture >= (int)s->ntextures) bad = 1;
    for (uint32_t i = 0; i < s->nmeshes && !bad; i++) mesh(&s->mesh[i]);
    for (uint32_t i = 0; i < s->nplaced && !bad; i++) placed(s, &s->placed[i]);
    for (uint32_t i = 0; i < s->nfigures && !bad; i++) figure(s, &s->figure[i]);
    for (uint32_t i = 0; i < s->nsounds; i++) { s->sound[i].rate = num(); s->sound[i].size = num(); if (s->sound[i].size > size - (s->sound[i].data - file)) bad = 1; }
    s->ground = take((size_t)s->wide * s->high, 2); if (s->wide * s->high & 1) take(1, 2); s->lamp = take(s->nlamps, sizeof(Lamp));
    s->nmeadows = num(); if (bad || s->nmeadows > 256 || !(s->meadow = calloc(s->nmeadows + 1, sizeof(Meadow)))) return "damaged file";
    for (uint32_t i = 0; i < s->nmeadows && !bad; i++) {
        Meadow *m = &s->meadow[i]; m->material = num(); m->nsquares = num(); m->ntufts = num(); memcpy(&m->wide, take(8, 4), 32); m->square = take(m->nsquares, sizeof(Square)); m->tuft = take(m->ntufts, sizeof(Tuft));
        if (bad || m->material >= s->nmaterials || !(m->cell > 0)) { bad = 1; break; } for (uint32_t k = 0; k < m->nsquares; k++) if (m->square[k].first > m->ntufts || m->square[k].n > m->ntufts - m->square[k].first) bad = 1;
    }
    return bad ? "damaged file" : NULL;
}
int scene_ground(const Scene *s, float x, float y) {
    if (!s->wide) return (int)s->start[2][3];
    x = (x - s->x0) / s->cell; y = (y - s->y0) / s->cell; if (!(x >= 0 && y >= 0 && x < s->wide && y < s->high)) return BLOCKED;
    return s->ground[(int)y * s->wide + (int)x];
}
static void mix(float *o, const float *a, const float *b, float k, int n) { float d = 0, l = 0; if (n == 4) for (int i = 0; i < 4; i++) d += a[i] * b[i]; float e = d < 0 ? -k : k; for (int i = 0; i < n; i++) o[i] = a[i] * (1 - k) + b[i] * e; if (n == 4) { for (int i = 0; i < 4; i++) l += o[i] * o[i]; l = l > 0 ? 1 / sqrtf(l) : 1; for (int i = 0; i < 4; i++) o[i] *= l; } }
static void sample(const Move *m, uint32_t bones, uint32_t b, float time, float *q, float *v, int rough) {
    float p = time * m->fps, w = floorf(p); uint32_t i = (uint32_t)w % m->frames, j = (i + 1) % m->frames; float x[4], y[4]; (void)bones; const int c = m->turns[b], e = m->moves[b];
    const int16_t *s = c < 0 ? m->turn0[-1 - c] : m->turn[i * m->nt + c], *t = c < 0 ? s : m->turn[j * m->nt + c]; const float *g = e < 0 ? m->move0[-1 - e] : m->move[i * m->nm + e], *h = e < 0 ? g : m->move[j * m->nm + e];
    if (rough) { for (int k = 0; k < 4; k++) q[k] = s[k] * (1 / 32767.f); for (int k = 0; k < 3; k++) v[k] = g[k]; return; }
    for (int k = 0; k < 4; k++) { x[k] = s[k]; y[k] = t[k]; }
    mix(q, x, y, p - w, 4); mix(v, g, h, p - w, 3);
}
static void turned(float (*m)[4], const float *axis, float sine, float cosine) {     /* the directions of m about an axis of length 1 */
    float x = axis[0], y = axis[1], z = axis[2], k = 1 - cosine; const float r[3][3] = { { x * x * k + cosine, x * y * k - z * sine, x * z * k + y * sine }, { x * y * k + z * sine, y * y * k + cosine, y * z * k - x * sine }, { x * z * k - y * sine, y * z * k + x * sine, z * z * k + cosine } };
    for (int j = 0; j < 3; j++) { float a = m[0][j], b = m[1][j], c = m[2][j]; for (int i = 0; i < 3; i++) m[i][j] = r[i][0] * a + r[i][1] * b + r[i][2] * c; }
}
static void point(float (*m)[4], const float *next, const float *to, float pull) {   /* what begins at next then lies in this direction */
    float d[3], t[3], l = 0, n = 0, a[3]; for (int i = 0; i < 3; i++) { d[i] = m[i][0] * next[0] + m[i][1] * next[1] + m[i][2] * next[2]; l += d[i] * d[i]; } if (l < 1e-6f) return; l = 1 / sqrtf(l);
    for (int i = 0; i < 3; i++) { d[i] *= l; t[i] = d[i] * (1 - pull) + to[i] * pull; n += t[i] * t[i]; } if (n < 1e-4f) return; n = 1 / sqrtf(n); for (int i = 0; i < 3; i++) t[i] *= n;
    a[0] = d[1] * t[2] - d[2] * t[1]; a[1] = d[2] * t[0] - d[0] * t[2]; a[2] = d[0] * t[1] - d[1] * t[0]; float e = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); if (e < 1e-4f) return; for (int i = 0; i < 3; i++) a[i] /= e; turned(m, a, e, d[0] * t[0] + d[1] * t[1] + d[2] * t[2]);
}
static void quads(float (*m)[4], const float *q, const float *z, const float *v) {     /* turn, size and place as a matrix */
    float X = q[0], Y = q[1], Z = q[2], W = q[3]; const float r[3][4] = { { (1 - 2 * (Y * Y + Z * Z)) * z[0], 2 * (X * Y - Z * W) * z[1], 2 * (X * Z + Y * W) * z[2], v[0] }, { 2 * (X * Y + Z * W) * z[0], (1 - 2 * (X * X + Z * Z)) * z[1], 2 * (Y * Z - X * W) * z[2], v[1] }, { 2 * (X * Z - Y * W) * z[0], 2 * (Y * Z + X * W) * z[1], (1 - 2 * (X * X + Y * Y)) * z[2], v[2] } }; memcpy(m, r, sizeof r);
}
static void after(float (*o)[4], const float (*p)[4], const float (*m)[4]) { for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) o[i][j] = p[i][0] * m[0][j] + p[i][1] * m[1][j] + p[i][2] * m[2][j] + (j == 3 ? p[i][3] : 0); }
static void several(const Figure *f, const Mix *x, int n, uint32_t b, float *q, float *v, int rough) {     /* one bone in several movements */
    float sum = 0; for (int i = 0; i < n; i++) {
        float r[4], u[3]; if (x[i].weight < .01f || x[i].move < 0 || x[i].move >= (int)f->nmoves) continue; const Move *m = &f->move[x[i].move]; float end = (m->frames - 1) / m->fps, t = x[i].time; sample(m, f->nbones, b, t > end ? end : t < 0 ? 0 : t, r, u, rough);
        if (!sum) { memcpy(q, r, 16); memcpy(v, u, 12); sum = x[i].weight; if (rough) return; } else { sum += x[i].weight; mix(q, q, r, x[i].weight / sum, 4); mix(v, v, u, x[i].weight / sum, 3); }
    }
}
/* where all bones are, seen from the figure. The ones above always come first in the list */
void figure_bones(const Figure *f, const Mix *x, int n, int most, float (*at)[3]) {
    static float m[255][3][4]; int nb = f->nbones < 255 ? f->nbones : 255; if (nb > most) nb = most;
    for (int b = 0; b < nb; b++) { float q[4] = { 0, 0, 0, 1 }, v[3] = { 0, 0, 0 }, o[3][4]; several(f, x, n, b, q, v, 0); quads(o, q, f->size[b], v); int u = f->parent[b]; if (u >= 0 && u < b) after(m[b], (const float (*)[4])m[u], (const float (*)[4])o); else memcpy(m[b], o, sizeof o); for (int k = 0; k < 3; k++) at[b][k] = m[b][k][3]; }
}
void figure_bone(const Figure *f, const Mix *x, int n, int bone, float (*out)[4]) {
    static const float still[3][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } }; memcpy(out, still, sizeof still);
    for (int b = bone; b >= 0 && b < (int)f->nbones; b = f->parent[b]) { float q[4] = { 0, 0, 0, 1 }, v[3] = { 0, 0, 0 }, m[3][4], o[3][4]; several(f, x, n, b, q, v, 0); quads(m, q, f->size[b], v); after(o, (const float (*)[4])m, (const float (*)[4])out); memcpy(out, o, sizeof o); }
}
/* the same in the world, for a body whose limbs lie in these directions */
static void lies(const Figure *f, float (*m)[4], int b, const float (*along)[3]) {
    for (int l = 0; l < 10; l++) if (f->limb[l].bone == b && l != 8) { if (l < 8) point(m, f->limb[l].next, along[l], 1); else point(m, f->crown, along[9], .8f); }
}
void figure_held(const Figure *f, const Mix *x, int n, int bone, const float (*place)[4], const float (*along)[3], float (*out)[4]) {
    int chain[64], c = 0; for (int b = bone; b >= 0 && b < (int)f->nbones && c < 64; b = f->parent[b]) chain[c++] = b; memcpy(out, place, 48);
    while (c--) { int b = chain[c]; float q[4] = { 0, 0, 0, 1 }, v[3] = { 0, 0, 0 }, m[3][4], o[3][4]; several(f, x, n, b, q, v, 0); quads(m, q, f->size[b], v); after(o, (const float (*)[4])out, (const float (*)[4])m); memcpy(out, o, sizeof o); if (along) lies(f, out, b, along); }
}
void figure_limbs(const Figure *f, const Mix *x, int n, const float (*place)[4], float (*at)[3]) {     /* shoulder, elbow, hand, hip, knee, foot on the left, the same right, and above the head */
    float m[3][4]; for (int l = 0; l < 8; l++) { int i = l / 4 * 6 + (l & 3) + ((l & 3) > 1); const Limb *q = &f->limb[l]; figure_held(f, x, n, q->bone, place, NULL, m); for (int k = 0; k < 3; k++) { at[i][k] = m[k][3]; if (l & 1) at[i + 1][k] = m[k][0] * q->next[0] + m[k][1] * q->next[1] + m[k][2] * q->next[2] + m[k][3]; } }
    if (f->limb[9].bone >= 0) { figure_held(f, x, n, f->limb[9].bone, place, NULL, m); for (int k = 0; k < 3; k++) at[12][k] = m[k][3]; float d[3], l = 0; for (int k = 0; k < 3; k++) { d[k] = at[12][k] - (at[0][k] + at[6][k]) / 2; l += d[k] * d[k]; } l = l > 1 ? 14 / sqrtf(l) : 0; for (int k = 0; k < 3; k++) at[12][k] += d[k] * l; }
    else for (int k = 0; k < 3; k++) at[12][k] = (at[0][k] + at[6][k]) / 2 + (k == 2 ? 25 : 0);
}
static void posed(const Figure *f, int skin, float time, float way, float walk, const Pose *pose, const float (*place)[4], const float *left, const float *ahead, const Mix *x, int n, const float (*along)[3], float (*pos)[3], float (*nrm)[3]);
void figure_mix(const Figure *f, int skin, const Mix *mix, int n, const float (*place)[4], const float (*along)[3], float (*pos)[3], float (*nrm)[3]) { posed(f, skin, 0, 0, 0, NULL, place, NULL, NULL, mix, n, along, pos, nrm); }
void figure_pose(const Figure *f, int skin, float time, float way, float walk, const Pose *pose, const float *where, float turn, float (*pos)[3], float (*nrm)[3]) {
    if (pose) turn += pose->spin; float ahead[2] = { cosf(turn), sinf(turn) }; turn -= f->front; float c = cosf(turn), e = sinf(turn); if (!f->nmoves) return;
    float place[3][4] = { { c, -e, 0, where[0] }, { e, c, 0, where[1] }, { 0, 0, 1, where[2] } }; const float left[3] = { ahead[1], -ahead[0], 0 };       /* angles about left are positive backwards */
    if (pose && pose->fall > 0) { turned(place, left, sinf(pose->fall), cosf(pose->fall)); place[2][3] += 13 * sinf(pose->fall); }
    posed(f, skin, time, way, walk, pose, (const float (*)[4])place, left, ahead, NULL, 0, NULL, pos, nrm);
}
static void posed(const Figure *f, int skin, float time, float way, float walk, const Pose *pose, const float (*place)[4], const float *left, const float *ahead, const Mix *x, int n, const float (*along)[3], float (*pos)[3], float (*nrm)[3]) {
    static float w[255][3][4], k[255][3][4]; int far = skin == 2; if (!f->nmoves) return;
    if (far) walk = walk > .5f;
    for (uint32_t b = 0; b < f->nbones; b++) {
        if (!f->need[skin][b]) continue;
        float q[4] = { 0, 0, 0, 1 }, v[3] = { 0, 0, 0 }, r[4], u[3];
        if (n) several(f, x, n, b, q, v, far);
        else if (f->nmoves < 2 || walk < .99f) sample(&f->move[0], f->nbones, b, time, q, v, far);
        if (!n && f->nmoves > 1 && walk > .01f) { sample(&f->move[1], f->nbones, b, way, r, u, far); if (walk < .99f) { mix(q, q, r, walk, 4); mix(v, v, u, walk, 3); } else { memcpy(q, r, 16); memcpy(v, u, 12); } }
        float m[3][4]; quads(m, q, f->size[b], v); after(w[b], f->parent[b] < 0 ? place : (const float (*)[4])w[f->parent[b]], (const float (*)[4])m);
        if (along) lies(f, w[b], b, along);
        if (pose) for (int l = 0; l < 10; l++) if (f->limb[l].bone == (int)b) {
            if (l > 7) { float a = l > 8 ? pose->nod : pose->lean; if (a) turned(w[b], left, -sinf(a), cosf(a)); }
            else if (pose->pull[l] > 0) { const float *t = pose->to[l], to[3] = { left[0] * t[0] + ahead[0] * t[1], left[1] * t[0] + ahead[1] * t[1], t[2] }; point(w[b], f->limb[l].next, to, pose->pull[l]); }
        }
        for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) k[b][i][j] = w[b][i][0] * f->back[b][0][j] + w[b][i][1] * f->back[b][1][j] + w[b][i][2] * f->back[b][2][j] + (j == 3 ? w[b][i][3] : 0);
    }
    const Skin *s = &f->skin[skin];
    for (uint32_t i = 0; i < s->mesh.n; i++) {
        const float *p = s->mesh.pos[i]; const int8_t *n = s->mesh.nrm[i]; const uint8_t *b = s->bone[i], *g = s->weight[i]; float o[3] = { 0, 0, 0 };
        if (far || g[0] == 255) { const float (*m)[4] = (const float (*)[4])k[b[0]]; for (int a = 0; a < 3; a++) o[a] = m[a][0] * p[0] + m[a][1] * p[1] + m[a][2] * p[2] + m[a][3]; }
        else for (int j = 0; j < 4 && g[j]; j++) { const float (*m)[4] = (const float (*)[4])k[b[j]]; float h = g[j] * (1 / 255.f); for (int a = 0; a < 3; a++) o[a] += h * (m[a][0] * p[0] + m[a][1] * p[1] + m[a][2] * p[2] + m[a][3]); }
        const float (*m)[4] = (const float (*)[4])k[b[0]]; for (int a = 0; a < 3; a++) { pos[i][a] = o[a]; nrm[i][a] = (m[a][0] * n[0] + m[a][1] * n[1] + m[a][2] * n[2]) * (1 / 127.f); }     /* the heaviest bone turns the direction */
    }
}
