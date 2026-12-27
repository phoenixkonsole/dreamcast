/* Atoll Nord: the demo mode. (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "demo.h"
#include "story.h"
Demo d; Heard heard[NHEARD]; int nheard; const Gun *guns; const uint8_t *hands; Man men[NMAN]; static Man men0[NMAN]; Bit bits[NBIT]; Nade nades[NNADE]; Loose loose[NLOOSE];
#define CELL 32.f                                        /* squares in which things are looked for */
#define MANY 80
#define WALK 1280
typedef struct { int32_t thing; float low, high; uint16_t first, many; } Area; typedef struct { uint16_t first, many; } Talk; typedef struct { uint16_t who, text; float before, len; uint16_t voice, x; } Line; typedef struct { float len; uint32_t first, many; } Film; typedef struct { int32_t thing; uint16_t what, x; uint32_t first, many; } Track; typedef struct { float t, v[4]; } Key; /* what a track does: see Demo.screen in tools/atoll/demo.py */
enum { K_PLACE = 1, K_TURN, K_WIDE, K_MOVE, K_SAY, K_SHOWN, K_EVENT };
static const Area *areas; static int narea; static const float *points; static uint8_t *inside; static const Talk *talks; static int ntalk; static const Line *lines; static int nline; static const uint8_t *walkable; static const Film *films; static int nfilm; static const Track *tracks; static const Key *keys;
static uint32_t *gfirst; static uint16_t *gitem; static uint16_t moved[256]; static int nmoved; static float *values0; static uint8_t *fallen; static Thing *things0; static int nvalue; static uint32_t seed; static int hard, searches; static int talk_node, film_node; static float sensed[256]; static uint8_t alarmed[256]; static struct { int16_t node; float t; } soon[64]; /* orders that nobody can follow are done after a moment, or graphs that repeat them would run hot */
static float rnd(void) { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) * (1 / 16777216.0f); }
static float wrap(float a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
static float value(int t, int k, float other) { const Thing *q = &d.things[t]; return k < q->nval ? d.values[q->first + (uint32_t)k] : other; }
static void set_value(int t, int k, float v) { const Thing *q = &d.things[t]; if (k < q->nval) d.values[q->first + (uint32_t)k] = v; }
#define GONE(t) (!(d.shown[t] & 1))

/* ------------------------------------------------------- what is heard */
static void hear(int kind, float loud, float x, float y, float z) { if (nheard < NHEARD) heard[nheard++] = (Heard){ x, y, z, loud, (uint16_t)kind, 0 }; }
static void own(int kind, float loud) { if (nheard < NHEARD) heard[nheard++] = (Heard){ g.x, g.y, g.z, loud, (uint16_t)kind, 1 }; }
static int feels(float x, float y, float z, int thing) {     /* what something is made of */
    if (thing >= 0) { const int k = d.things[thing].model; return d.feel && k >= 0 ? d.feel[d.nland + k] : FEEL_STONE; }
    if (y < .15f && ground(x, z) < -.05f) return FEEL_WATER; if (!d.surface || !d.feel) return FEEL_SAND;
    const int i = (int)clampf(x / land.h.cell + .5f, 0, (float)(land.row - 1)), j = (int)clampf(z / land.h.cell + .5f, 0, (float)(land.row - 1)), n = j * land.row + i, s = d.surface[n >> 1] >> (n & 1) * 4 & 15; return s < d.nland ? d.feel[s] : FEEL_GRASS;
}

/* -------------------------------------------------------------- files */
int demo_models(const void *file, uint32_t size) {
    const uint32_t *h = file; d.nmodel = 0; if (size < 8 || memcmp(file, "DMD1", 4) || h[1] > 4096 || size < 8 + 4 * h[1]) return -1;
    for (uint32_t k = 0; k < h[1]; k++) {
        const uint32_t at = h[2 + k]; if (at & 3 || at > size || size - at < sizeof(Mesh)) return -1;
        const Mesh *m = (const Mesh *)((const uint8_t *)file + at); const uint32_t need = (uint32_t)(sizeof(Mesh) + m->nv * sizeof(MeshVertex) + (size_t)(m->ng + m->nfar + m->nlow) * sizeof(MeshGroup) + m->ns * 2u); if (size - at < need || m->nv > 16384) return -1;
        const MeshGroup *g_ = (const MeshGroup *)((const MeshVertex *)(m + 1) + m->nv); const uint16_t *s = (const uint16_t *)(g_ + m->ng + m->nfar + m->nlow);
        for (int i = 0; i < m->ng + m->nfar + m->nlow; i++) if (g_[i].first + g_[i].many > m->ns || (g_[i].many && !(s[g_[i].first + g_[i].many - 1] & 0x8000))) return -1;
        for (int i = 0; i < m->ns; i++) if ((s[i] & 0x7fff) >= m->nv) return -1;
    }
    d.models = file; d.model_at = h + 2; d.nmodel = (int)h[1]; return 0;
}
const Mesh *demo_mesh(int k) { return (const Mesh *)(d.models + d.model_at[k]); }
int demo_figures(const void *file, uint32_t size) {
    const uint32_t *h = file; d.nfigure = 0; if (size < 20 || memcmp(file, "DFG1", 4) || h[1] < 17 || h[1] > 32 || h[2] < NMOVE || h[2] > 64 || h[3] > 64 || h[4] > 20000) return -1;
    const uint32_t need = 20 + h[2] * (uint32_t)sizeof(Move) + 64 + h[4] * h[1] * (uint32_t)sizeof(BonePose) + 4 * h[3]; if (size < need) return -1;
    d.nbone = (int)h[1]; d.nmove = (int)h[2]; d.moves = (const Move *)(h + 5); d.weapon_rest = (const float *)(d.moves + h[2]); d.poses = (const BonePose *)(d.weapon_rest + 16); d.figure_at = (const uint32_t *)(d.poses + h[4] * h[1]); d.figures = file;
    for (uint32_t k = 0; k < h[2]; k++) if (d.moves[k].many < 1 || d.moves[k].first + (uint32_t)d.moves[k].many > h[4] || !(d.moves[k].rate > 0)) return -1;
    for (uint32_t k = 0; k < h[3]; k++) {
        const uint32_t at = d.figure_at[k]; if (at & 3 || at > size || size - at < sizeof(BodyHead)) return -1;
        const BodyHead *b = (const BodyHead *)(d.figures + at); if (b->nv > 4096 || size - at < sizeof *b + b->nv * sizeof(BodyVertex) + (size_t)(b->ng + b->nmid + b->nfar) * sizeof(MeshGroup) + b->ns * 2u) return -1;
        const BodyVertex *v = (const BodyVertex *)(b + 1); for (int i = 0; i < b->nv; i++) if (v[i].b[0] >= h[1] || v[i].b[1] >= h[1]) return -1;
        const uint8_t *q = (const uint8_t *)(v + b->nv); for (int i = 0; i < b->ng + b->nmid + b->nfar; i++) { MeshGroup m; memcpy(&m, q + i * (int)sizeof m, sizeof m); if (m.first + m.many > b->ns) return -1; }
        q += (size_t)(b->ng + b->nmid + b->nfar) * sizeof(MeshGroup); for (int i = 0; i < b->ns; i++) { uint16_t s; memcpy(&s, q + 2 * i, 2); if ((s & 0x7fff) >= b->nv) return -1; }
    }
    d.nfigure = (int)h[3]; return 0;
}
static void ball_of(int t) {
    const Thing *q = &d.things[t]; Ball *b = &d.balls[t]; b->x = q->m[3]; b->y = q->m[7]; b->z = q->m[11]; b->r = 1; if (q->model < 0 || q->kind == C_MAN || q->kind == C_WRECK) return;
    const Mesh *m = demo_mesh(q->model); const float *a = q->m; float s = 0; for (int c = 0; c < 3; c++) { const float l = a[c] * a[c] + a[4 + c] * a[4 + c] + a[8 + c] * a[8 + c]; if (l > s) s = l; }
    b->x += a[0] * m->mid[0] + a[1] * m->mid[1] + a[2] * m->mid[2]; b->y += a[4] * m->mid[0] + a[5] * m->mid[1] + a[6] * m->mid[2]; b->z += a[8] * m->mid[0] + a[9] * m->mid[1] + a[10] * m->mid[2]; b->r = m->radius * sqrtf(s);
}
static int solid(int t) { const int k = d.things[t].kind; return d.things[t].model >= 0 && (k == C_PROP || k == C_STILL || k == C_BREAK || k == C_BLAST || k == C_LOOSE || k == C_CAR || k == C_BOAT || k == C_USE || k == C_DOOR); }
void demo_free(void) { free(gfirst); free(gitem); free(d.balls); free(d.shown); free(inside); free(values0); free(things0); free(fallen); fallen = NULL; gfirst = NULL; gitem = NULL; d.balls = NULL; d.shown = NULL; inside = NULL; values0 = NULL; things0 = NULL; d.nthing = 0; story_free(); }
int demo_use(void *file, uint32_t size) {
    enum { L_THINGS, L_VALUES, L_AREAS, L_POINTS, L_KINDS, L_CELLS, L_PLANTS, L_NODES, L_INPUTS, L_EDGES, L_TOKENS, L_TALKS, L_LINES, L_TEXTS, L_CHARS, L_WALK, L_TOOLS, L_FILMS, L_TRACKS, L_KEYS, L_SOILS, L_SURFACE, L_FEEL, NLIST };
    static const uint16_t each[NLIST] = { sizeof(Thing), 4, sizeof(Area), 8, sizeof(PlantKind), 4, sizeof(DemoPlant), sizeof(StoryNode), sizeof(StoryInput), sizeof(StoryEdge), 4, 4, sizeof(Line), 4, 1, WALK / 8, sizeof(Tool), sizeof(Film), sizeof(Track), sizeof(Key), sizeof(struct Soil), 1, 1 };
    _Static_assert(sizeof(Thing) == 64 && sizeof(PlantKind) == 24 && sizeof(DemoPlant) == 10 && sizeof(Mesh) == 44 && sizeof(MeshVertex) == 16 && sizeof(MeshGroup) == 12 && sizeof(BodyVertex) == 16 && sizeof(Move) == 32 && sizeof(StoryInput) == 16, "as in the files");
    demo_free(); if (size < 4 + 8 * NLIST || memcmp(file, "DEM1", 4)) return -1;
    uint8_t *b = file; const uint32_t *h = (const uint32_t *)(b + 4); uint32_t n[NLIST]; void *p[NLIST]; for (int k = 0; k < NLIST; k++) { n[k] = h[2 * k]; if (h[2 * k + 1] & 3 || h[2 * k + 1] > size || n[k] > (size - h[2 * k + 1]) / each[k]) return -1; p[k] = b + h[2 * k + 1]; }
    if (n[L_THINGS] > 20000 || n[L_CELLS] != 1601 || n[L_WALK] != WALK || n[L_TOOLS] != 4 || n[L_CHARS] < 1 || n[L_KINDS] > 256 || n[L_TEXTS] < 2) return -1;
    d.things = p[L_THINGS]; d.nthing = (int)n[L_THINGS]; d.values = p[L_VALUES]; nvalue = (int)n[L_VALUES]; areas = p[L_AREAS]; narea = (int)n[L_AREAS]; points = p[L_POINTS]; d.kinds = p[L_KINDS]; d.nkind = (int)n[L_KINDS]; d.cells = p[L_CELLS]; d.plants = p[L_PLANTS]; d.nplant = (int)n[L_PLANTS]; talks = p[L_TALKS]; ntalk = (int)n[L_TALKS]; lines = p[L_LINES]; nline = (int)n[L_LINES]; d.texts = p[L_TEXTS]; d.ntext = (int)n[L_TEXTS] / 2; d.chars = p[L_CHARS]; walkable = p[L_WALK]; films = p[L_FILMS]; nfilm = (int)n[L_FILMS]; tracks = p[L_TRACKS]; keys = p[L_KEYS];
    if (d.chars[n[L_CHARS] - 1] || n[L_SOILS] > 64) return -1; d.soils = p[L_SOILS]; d.nsoil = (int)n[L_SOILS]; d.surface = n[L_SURFACE] >= (uint32_t)(land.row * land.row + 1) / 2 ? p[L_SURFACE] : NULL; d.nland = 0; while (d.nland < d.nsoil && !d.soils[d.nland].kind) d.nland++; d.feel = n[L_FEEL] >= (uint32_t)(d.nland + d.nmodel) ? p[L_FEEL] : NULL; for (uint32_t k = 0; k < n[L_FEEL]; k++) if (d.feel && d.feel[k] > FEEL_LEAVES) return -1;
    for (int k = 0; k < d.nthing; k++) { const Thing *t = &d.things[k]; const int figure = t->kind == C_MAN || t->kind == C_WRECK; if (t->kind >= NCLASS || t->model >= (figure ? d.nfigure : d.nmodel) || (figure && t->model < 0) || t->up >= d.nthing || t->first > n[L_VALUES] || t->nval > n[L_VALUES] - t->first) return -1; for (int i = 0; i < 12; i++) if (!(fabsf(t->m[i]) < 1e5f)) return -1; }
    for (int k = 0; k < narea; k++) if (areas[k].thing >= d.nthing || areas[k].first + (uint32_t)areas[k].many > n[L_POINTS] || areas[k].many < 2) return -1;
    for (int k = 0; k < 1600; k++) if (d.cells[k] > d.cells[k + 1]) return -1;
    if (d.cells[1600] != n[L_PLANTS]) return -1;
    for (int k = 0; k < d.nplant; k++) if (d.plants[k].kind >= d.nkind) return -1;
    for (int k = 0; k < d.nkind; k++) if (d.kinds[k].model >= d.nmodel) return -1;
    for (int k = 0; k < ntalk; k++) if (talks[k].first + talks[k].many > nline) return -1;
    for (int k = 0; k < nline; k++) if (lines[k].text >= d.ntext) return -1;
    for (uint32_t k = 0; k < n[L_TEXTS]; k++) if (d.texts[k] >= n[L_CHARS]) return -1;
    for (int k = 0; k < nfilm; k++) if (films[k].first > n[L_TRACKS] || films[k].many > n[L_TRACKS] - films[k].first) return -1;
    for (uint32_t k = 0; k < n[L_TRACKS]; k++) if (tracks[k].thing >= d.nthing || tracks[k].first > n[L_KEYS] || tracks[k].many > n[L_KEYS] - tracks[k].first || !tracks[k].many) return -1;
    { uint32_t t[2 + 4 * sizeof(Tool) / 4]; memcpy(t, "TOL1", 4); t[1] = 4; memcpy(t + 2, p[L_TOOLS], 4 * sizeof(Tool)); if (tools_use(t, sizeof t)) return -1; }
    if (story_use(p[L_NODES], n[L_NODES], p[L_INPUTS], n[L_INPUTS], p[L_EDGES], n[L_EDGES], p[L_TOKENS], n[L_TOKENS])) return -1;
    { const StoryNode *q = p[L_NODES]; for (uint32_t k = 0; k < n[L_NODES]; k++) if (q[k].thing >= d.nthing) return -1; }
    d.balls = malloc((size_t)(d.nthing + 1) * sizeof(Ball)); d.shown = calloc((size_t)d.nthing + 1, 1); inside = calloc((size_t)narea + 1, 1); fallen = calloc((size_t)d.nplant / 8 + 1, 1); gfirst = calloc(MANY * MANY + 1, 4); values0 = malloc((size_t)(nvalue + 1) * 4); things0 = malloc((size_t)(d.nthing + 1) * sizeof(Thing)); if (!d.balls || !d.shown || !fallen || !inside || !gfirst || !values0 || !things0) { demo_free(); return -1; }
    memcpy(values0, d.values, (size_t)nvalue * 4); memcpy(things0, d.things, (size_t)d.nthing * sizeof(Thing));
    for (int k = 0; k < d.nthing; k++) ball_of(k);
    for (int pass = 0; pass < 2; pass++) {               /* count, then fill */
        for (int k = d.nthing - 1; k >= 0; k--) {
            if (!solid(k)) continue;
            const Ball *q = &d.balls[k]; const int x0 = (int)clampf((q->x - q->r) / CELL, 0, MANY - 1), x1 = (int)clampf((q->x + q->r) / CELL, 0, MANY - 1), z0 = (int)clampf((q->z - q->r) / CELL, 0, MANY - 1), z1 = (int)clampf((q->z + q->r) / CELL, 0, MANY - 1);
            for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) if (pass) gitem[--gfirst[z * MANY + x]] = (uint16_t)k; else gfirst[z * MANY + x]++;
        }
        if (!pass) { for (int c = 1; c <= MANY * MANY; c++) gfirst[c] += gfirst[c - 1]; gitem = malloc((gfirst[MANY * MANY] + 1) * 2); if (!gitem) { demo_free(); return -1; } }
    }
    return 0;
}
int demo_hands(const void *file, uint32_t size) {
    guns = NULL; hands = file; const uint32_t *h = file; const Gun *q = (const Gun *)(h + 2); if (size < 8 + 4 * sizeof(Gun) || memcmp(file, "DHN1", 4) || h[1] != 4) return -1;
    for (int k = 0; k < 4; k++) {
        const Gun *e = &q[k]; if (e->mesh[0] < 0) continue; if (e->pictures < 1 || e->pictures > 1000 || e->places & 3 || e->places > size || e->pictures * 240 > size - e->places) return -1;
        for (int i = 0; i < 2; i++) { if (e->mesh[i] < 0) continue; if (e->mesh[i] >= d.nmodel || e->corners[i] != demo_mesh(e->mesh[i])->nv || e->at[i] & 3 || e->at[i] > size || e->spots[i] > 2048 || e->corners[i] * 2ull + 2 + (uint64_t)e->pictures * e->spots[i] * 6 > size - e->at[i]) return -1; const uint16_t *w = (const uint16_t *)((const uint8_t *)file + e->at[i]); for (uint32_t j = 0; j < e->corners[i]; j++) if (w[j] >= e->spots[i]) return -1; }
        for (int i = 0; i < 6; i++) if (e->fit[i] >= d.nmodel) return -1;
        for (int i = 0; i < HM_MOVES; i++) if (!e->moves[i].many || e->moves[i].first + e->moves[i].many > e->pictures || !(e->moves[i].len > .01f)) return -1;
    }
    guns = q; return 0;
}
float demo_magnifies(void) { static const float glass[3] = { 2, 4, 8 }; const int p = d.part[g.tool]; if (d.glass) return glass[d.stage % 3]; return p & 32 ? d.stage & 1 ? 10 : 4 : p & 16 ? 3.5f : tools[g.tool].automatic ? p & 2 ? 2 : 1.8f : 1.5f; }       /* as their weapons have it */
int demo_fits(int t) { if (!guns || guns[t].mesh[0] < 0) return t == 2 ? 70 : 71; int m = 0; for (int i = 0; i < 6; i++) if (guns[t].fit[i] >= 0) m |= 1 << i; return m & 4 ? m | 64 : m; }
/* how much what one holds before the eye sways: more to see, steadier after a moment, and when one lies */
void demo_sway(float *a, float *b) { const float m = demo_magnifies(), k = (d.glass || d.part[g.tool] & 48 ? (d.glass ? 1 : clampf(d.zoom * 2 - 1, 0, 1)) : 0) * (d.prone ? .5f : g.low ? .75f : 1) * (1 + fmaxf(0, 1.5f - d.steady)) * (m > 5 ? .5f : 1); *a = .0052f * k * (sinf(g.t * .9f) + .4f * sinf(g.t * 2.3f + 1)); *b = .0062f * k * (sinf(g.t * 1.3f + 2) + .35f * sinf(g.t * 2.9f)); }
const char *demo_text(int n) { return n > 0 && n < d.ntext ? d.chars + d.texts[2 * n + (d.german != 0)] : ""; }

/* ---------------------------------------------------- what is in the way */
static float turned_back(const float *m, float *r) {     /* the other way round, and how large */
    const float a = m[5] * m[10] - m[6] * m[9], b = m[6] * m[8] - m[4] * m[10], c = m[4] * m[9] - m[5] * m[8], e = m[0] * a + m[1] * b + m[2] * c, k = fabsf(e) > 1e-9f ? 1 / e : 0;
    r[0] = a * k; r[1] = (m[2] * m[9] - m[1] * m[10]) * k; r[2] = (m[1] * m[6] - m[2] * m[5]) * k; r[3] = b * k; r[4] = (m[0] * m[10] - m[2] * m[8]) * k; r[5] = (m[2] * m[4] - m[0] * m[6]) * k; r[6] = c * k; r[7] = (m[1] * m[8] - m[0] * m[9]) * k; r[8] = (m[0] * m[5] - m[1] * m[4]) * k; return k;
}
static void times(const float *r, float x, float y, float z, float *o) { o[0] = r[0] * x + r[1] * y + r[2] * z; o[1] = r[3] * x + r[4] * y + r[5] * z; o[2] = r[6] * x + r[7] * y + r[8] * z; }
#define TRIANGLES(m, ...) do { const MeshVertex *v_ = (const MeshVertex *)((m) + 1); const MeshGroup *g_ = (const MeshGroup *)(v_ + (m)->nv); const uint16_t *s_ = (const uint16_t *)(g_ + (m)->ng + (m)->nfar + (m)->nlow); \
    for (int i_ = 0; i_ < (m)->ng; i_++) { if (g_[i_].how & G_SOFT) continue; const uint16_t *e_ = s_ + g_[i_].first, *f_ = e_ + g_[i_].many; const int16_t *A = NULL, *B = NULL; for (; e_ < f_; e_++) { const int16_t *C = v_[*e_ & 0x7fff].p; if (A) { __VA_ARGS__ } A = B; B = C; if (*e_ & 0x8000) A = B = NULL; } } } while (0)
static float ray_thing(int t, const float *o, const float *v, float len, float *normal) {
    const Thing *q = &d.things[t]; const Mesh *m = demo_mesh(q->model); float r[9], a[3], b[3]; if (turned_back(q->m, r) == 0) return len;
    times(r, o[0] - q->m[3], o[1] - q->m[7], o[2] - q->m[11], a); times(r, v[0], v[1], v[2], b); const float k = 1 / m->scale; float lo = 0, hi = len;
    for (int c = 0; c < 3; c++) { a[c] -= m->mid[c]; const float h = m->half[c] + .02f; if (fabsf(b[c]) < 1e-7f) { if (fabsf(a[c]) > h) return len; continue; } float p = (-h - a[c]) / b[c], s = (h - a[c]) / b[c]; if (p > s) { const float w = p; p = s; s = w; } if (p > lo) lo = p; if (s < hi) hi = s; if (lo > hi) return len; }
    for (int c = 0; c < 3; c++) { a[c] *= k; b[c] *= k; }
    float best = len, n[3] = { 0, 1, 0 }; TRIANGLES(m, {
        const float ex = (float)(B[0] - A[0]), ey = (float)(B[1] - A[1]), ez = (float)(B[2] - A[2]), fx = (float)(C[0] - A[0]), fy = (float)(C[1] - A[1]), fz = (float)(C[2] - A[2]);
        const float px = b[1] * fz - b[2] * fy, py = b[2] * fx - b[0] * fz, pz = b[0] * fy - b[1] * fx, det = ex * px + ey * py + ez * pz; if (fabsf(det) > 1e-3f) {
            const float w = 1 / det, tx = a[0] - A[0], ty = a[1] - A[1], tz = a[2] - A[2], u = (tx * px + ty * py + tz * pz) * w; if (u >= -.001f && u <= 1.001f) {
                const float qx = ty * ez - tz * ey, qy = tz * ex - tx * ez, qz = tx * ey - ty * ex, s = (b[0] * qx + b[1] * qy + b[2] * qz) * w; if (s >= -.001f && u + s <= 1.001f) { const float l = (fx * qx + fy * qy + fz * qz) * w; if (l > 0 && l < best) { best = l; n[0] = ey * fz - ez * fy; n[1] = ez * fx - ex * fz; n[2] = ex * fy - ey * fx; } } } }
    });
    if (best < len && normal) { const float *w = q->m, x = w[0] * n[0] + w[1] * n[1] + w[2] * n[2], y = w[4] * n[0] + w[5] * n[1] + w[6] * n[2], z = w[8] * n[0] + w[9] * n[1] + w[10] * n[2]; float l = 1 / (sqrtf(x * x + y * y + z * z) + 1e-9f); if (x * v[0] + y * v[1] + z * v[2] > 0) l = -l; normal[0] = x * l; normal[1] = y * l; normal[2] = z * l; }
    return best;
}
static int in_ball(const Ball *b, const float *o, const float *v, float len) { const float x = b->x - o[0], y = b->y - o[1], z = b->z - o[2], k = clampf(x * v[0] + y * v[1] + z * v[2], 0, len), p = x - v[0] * k, q = y - v[1] * k, r = z - v[2] * k; return p * p + q * q + r * r < b->r * b->r; }
static float ray_land(const float *o, const float *v, float len) {
    float was = o[1] - ground(o[0], o[2]), at = 0; if (was < 0) return len;
    while (at < len) { float step = clampf(was * .7f, 1.2f, 24); if (at + step > len) step = len - at; at += step; const float y = o[1] + v[1] * at - ground(o[0] + v[0] * at, o[2] + v[2] * at); if (y < 0) { return at - step * -y / (was - y + 1e-6f); } was = y; if (step <= 0) break; }
    return len;
}
static uint32_t stamp; static uint32_t seen_at[32]; static uint16_t seen_what[32];       /* things that lie in several squares */
static int again(int t) { const int k = t & 31; if (seen_at[k] == stamp && seen_what[k] == t) return 1; seen_at[k] = stamp; seen_what[k] = (uint16_t)t; return 0; }
static float ray_things(const float *o, const float *v, float len, int *thing, float *normal, int not_) {
    float best = len; stamp++; for (int i = 0; i < nmoved; i++) { const int t = moved[i]; if (t == not_ || GONE(t) || !in_ball(&d.balls[t], o, v, best)) continue; const float k = ray_thing(t, o, v, best, normal); if (k < best) { best = k; if (thing) *thing = t; } }
    float at = 0; int cx = (int)floorf(o[0] / CELL), cz = (int)floorf(o[2] / CELL); for (int n = 0; n < 80 && at < best; n++) {
        if (cx >= 0 && cz >= 0 && cx < MANY && cz < MANY) for (uint32_t i = gfirst[cz * MANY + cx]; i < gfirst[cz * MANY + cx + 1]; i++) { const int t = gitem[i]; if (t == not_ || d.shown[t] & 2 || GONE(t) || !in_ball(&d.balls[t], o, v, best) || again(t)) continue; const float k = ray_thing(t, o, v, best, normal); if (k < best) { best = k; if (thing) *thing = t; } }
        const float x = v[0] > 1e-6f ? ((float)(cx + 1) * CELL - o[0]) / v[0] : v[0] < -1e-6f ? ((float)cx * CELL - o[0]) / v[0] : 1e9f, z = v[2] > 1e-6f ? ((float)(cz + 1) * CELL - o[2]) / v[2] : v[2] < -1e-6f ? ((float)cz * CELL - o[2]) / v[2] : 1e9f; if (x > 1e8f && z > 1e8f) break;
        if (x < z) { at = x; cx += v[0] > 0 ? 1 : -1; } else { at = z; cz += v[2] > 0 ? 1 : -1; }
    }
    return best;
}
float demo_ray(const float *o, const float *v, float len, int *thing, float *normal) {
    if (thing) *thing = -1;
    float best = ray_land(o, v, len); if (best < len && normal) { const float x = o[0] + v[0] * best, z = o[2] + v[2] * best, a = ground(x - 1, z) - ground(x + 1, z), b = ground(x, z - 1) - ground(x, z + 1), l = 1 / sqrtf(a * a + b * b + 4); normal[0] = a * l; normal[1] = 2 * l; normal[2] = b * l; }
    return ray_things(o, v, best, thing, normal, -1);
}
float demo_floor(float x, float y, float z, float up, int *thing) {
    const float o[3] = { x, y + up, z }, v[3] = { 0, -1, 0 }, land_y = ground(x, z), len = up + 60; if (thing) *thing = -1;
    const float k = ray_things(o, v, len, thing, NULL, d.car >= 0 ? d.car : -1), h = y + up - k; if (k >= len || h < land_y) { if (thing) *thing = -1; return land_y; } return h;
}
/* pushes a ball out of everything near; floors are left alone, one stands on them */
static int push_thing(int t, float *p, float r) {
    const Ball *b = &d.balls[t]; const float bx = p[0] - b->x, by = p[1] - b->y, bz = p[2] - b->z, s = b->r + r; if (bx * bx + by * by + bz * bz > s * s) return 0;
    const Thing *q = &d.things[t]; const Mesh *m = demo_mesh(q->model); float inv[9], a[3]; if (turned_back(q->m, inv) == 0) return 0;
    const float size = sqrtf(q->m[0] * q->m[0] + q->m[4] * q->m[4] + q->m[8] * q->m[8]), k = 1 / m->scale, rr = r / size * k; if (size < 1e-6f) return 0;
    times(inv, p[0] - q->m[3], p[1] - q->m[7], p[2] - q->m[11], a); for (int c = 0; c < 3; c++) { a[c] = a[c] - m->mid[c]; if (fabsf(a[c]) > m->half[c] + r / size) return 0; a[c] *= k; }
    /* up, as it sees it */
    const float ux = inv[1] * size, uy = inv[4] * size, uz = inv[7] * size; float best = rr * rr, o[3] = { 0, 0, 0 }; TRIANGLES(m, {
        const float ax = (float)A[0], ay = (float)A[1], az = (float)A[2]; if (!((a[0] - ax > rr && a[0] - B[0] > rr && a[0] - C[0] > rr) || (ax - a[0] > rr && B[0] - a[0] > rr && C[0] - a[0] > rr) || (a[2] - az > rr && a[2] - B[2] > rr && a[2] - C[2] > rr) || (az - a[2] > rr && B[2] - a[2] > rr && C[2] - a[2] > rr) || (a[1] - ay > rr && a[1] - B[1] > rr && a[1] - C[1] > rr) || (ay - a[1] > rr && B[1] - a[1] > rr && C[1] - a[1] > rr))) {
        const float ex = B[0] - ax, ey = B[1] - ay, ez = B[2] - az, fx = C[0] - ax, fy = C[1] - ay, fz = C[2] - az; const float nx = ey * fz - ez * fy, ny = ez * fx - ex * fz, nz = ex * fy - ey * fx, nl = sqrtf(nx * nx + ny * ny + nz * nz);
        if (nl > 1 && fabsf(nx * ux + ny * uy + nz * uz) < .7f * nl) {
            /* the nearest point of a triangle */
            const float px = a[0] - ax, py = a[1] - ay, pz = a[2] - az; const float d1 = ex * px + ey * py + ez * pz, d2 = fx * px + fy * py + fz * pz, ee = ex * ex + ey * ey + ez * ez, ff = fx * fx + fy * fy + fz * fz, ef = ex * fx + ey * fy + ez * fz; float u = d1 * ff - d2 * ef, w = d2 * ee - d1 * ef; const float det = ee * ff - ef * ef + 1e-6f;
            if (u >= 0 && w >= 0 && u + w <= det) { u /= det; w /= det; } else { float bd = 1e30f; const float e1 = clampf(d1 / (ee + 1e-6f), 0, 1), e2 = clampf(d2 / (ff + 1e-6f), 0, 1), gx = fx - ex, gy = fy - ey, gz = fz - ez, e3 = clampf(((px - ex) * gx + (py - ey) * gy + (pz - ez) * gz) / (gx * gx + gy * gy + gz * gz + 1e-6f), 0, 1); const float cu[3] = { e1, 0, 1 - e3 }, cw[3] = { 0, e2, e3 }; for (int j = 0; j < 3; j++) { const float x = px - ex * cu[j] - fx * cw[j], y = py - ey * cu[j] - fy * cw[j], z = pz - ez * cu[j] - fz * cw[j], l = x * x + y * y + z * z; if (l < bd) { bd = l; u = cu[j]; w = cw[j]; } } }
            const float x = px - ex * u - fx * w, y = py - ey * u - fy * w, z = pz - ez * u - fz * w, l = x * x + y * y + z * z; if (l < best) { best = l; const float s2 = sqrtf(l); if (s2 > 1e-3f) { o[0] = x / s2; o[1] = y / s2; o[2] = z / s2; } else { o[0] = nx / nl; o[1] = ny / nl; o[2] = nz / nl; } } } }
    });
    if (best >= rr * rr) return 0;
    const float by_ = (rr - sqrtf(best)) * m->scale, *w = q->m; const float wx = (w[0] * o[0] + w[1] * o[1] + w[2] * o[2]) * by_, wz = (w[8] * o[0] + w[9] * o[1] + w[10] * o[2]) * by_; p[0] += wx; p[2] += wz; return 1;
}
static int push(float *p, float r, int not_) {
    int n = 0; stamp++; for (int i = 0; i < nmoved; i++) if (moved[i] != not_ && !GONE(moved[i])) n += push_thing(moved[i], p, r);
    const int x0 = (int)clampf((p[0] - r) / CELL, 0, MANY - 1), x1 = (int)clampf((p[0] + r) / CELL, 0, MANY - 1), z0 = (int)clampf((p[2] - r) / CELL, 0, MANY - 1), z1 = (int)clampf((p[2] + r) / CELL, 0, MANY - 1);
    for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) for (uint32_t i = gfirst[z * MANY + x]; i < gfirst[z * MANY + x + 1]; i++) { const int t = gitem[i]; if (t != not_ && !(d.shown[t] & 2) && !GONE(t) && !((x0 != x1 || z0 != z1) && again(t))) n += push_thing(t, p, r); }
    return n;
}
static void moves_now(int t) { if (!(d.shown[t] & 2)) { if (nmoved >= 256) return; d.shown[t] |= 2; moved[nmoved++] = (uint16_t)t; } ball_of(t); }
static int plants_near(float *x, float *z, float y, float r, int push_) {
    int hits = 0; const int cx = (int)(*x / 64), cz = (int)(*z / 64); for (int j = cz - 1; j <= cz + 1; j++) for (int i = cx - 1; i <= cx + 1; i++) {
        if (i < 0 || j < 0 || i > 39 || j > 39) continue;
        if (*x < (float)i * 64 - 5 || *x > (float)i * 64 + 69 || *z < (float)j * 64 - 5 || *z > (float)j * 64 + 69) continue;
        for (uint32_t k = d.cells[j * 40 + i]; k < d.cells[j * 40 + i + 1]; k++) { const DemoPlant *p = &d.plants[k]; const PlantKind *q = &d.kinds[p->kind]; if (q->trunk <= 0 || p->gone) continue; const float s = (float)p->size / 32, dx = *x - (float)p->x * (2560 / 65535.f), dz = *z - (float)p->z * (2560 / 65535.f), t = q->trunk * s + r, l = dx * dx + dz * dz; if (l > t * t || l < 1e-8f || y > (float)p->y / 64 + q->high * s * .9f) continue; hits++; if (push_) { const float m = t / sqrtf(l) - 1; *x += dx * m; *z += dz * m; } }
    }
    return hits;
}

/* ------------------------------------------------------------- effects */
static Bit *bit(int kind, float x, float y, float z, float vx, float vy, float vz, float len, float size, float grow, uint32_t colour) {
    int k = 0; for (int i = 0; i < NBIT; i++) { if (bits[i].t >= bits[i].len) { k = i; break; } if (bits[i].len - bits[i].t < bits[k].len - bits[k].t) k = i; }
    bits[k] = (Bit){ x, y, z, vx, vy, vz, 0, len, size, grow, colour, (uint8_t)kind }; return &bits[k];
}
static void noise(float x, float z, float far, int foe);
static void hurt_man(Man *m, float by, float fx, float fz, int mine);
static void hurt_player(float by, float dx, float dz) {  /* from there */
    if (g.state != G_PLAY || d.film_eye) return;
    by *= .75f + .35f * (float)hard; g.wait = 0; g.hurt = 1; g.hurtdir = wrap(atan2f(dx, -dz) - g.yaw); g.events |= E_HURT; own(H_HURT, .9f); d.shake = fminf(d.shake + by * .004f, .3f);
    if (d.suit == SUIT_ARMOUR && d.energy > 0) { const float take = fminf(d.energy, by * .85f); d.energy -= take; by -= take; d.tired = 1.5f; }
    g.hp -= by; if (g.hp <= 0) { g.hp = 0; g.state = G_LOST; g.over = 0; }
}
static void broken(int t, float dx, float dy, float dz) {
    if (GONE(t)) return;
    d.shown[t] &= (uint8_t)~1; d.shown[t] |= 4; const Ball b = d.balls[t]; const int boom = d.things[t].kind == C_BLAST; g.events |= E_BREAK; d.wrecked++; { const int f = feels(0, 0, 0, t); if (!boom) hear(f == FEEL_METAL ? H_BREAK_METAL : f == FEEL_STONE ? H_BREAK_GLASS : H_BREAK_WOOD, 1, b.x, b.y, b.z); }
    for (int i = 0; i < 9; i++) bit(B_CHIP, b.x + (rnd() - .5f) * b.r, b.y + (rnd() - .5f) * b.r, b.z + (rnd() - .5f) * b.r, dx + (rnd() - .5f) * 5, dy + 1 + rnd() * 3, dz + (rnd() - .5f) * 5, 1.5f + rnd(), .06f + b.r * .12f * rnd(), 0, 0xff806850);
    story_event(t, I_EXPLODE, 1); story_event(t, I_DESTROYED, 1); if (boom) demo_boom(b.x, b.y, b.z, value(t, 2, 6), value(t, 1, 150), 1);
}
static void shove(int t, float dx, float dy, float dz, float px, float py, float pz) {
    int k = -1; for (int i = 0; i < NLOOSE; i++) if (loose[i].thing == t) { k = i; break; } if (k < 0) { for (int i = 0; i < NLOOSE; i++) if (loose[i].thing < 0) { k = i; break; } if (k < 0) return; memset(&loose[k], 0, sizeof loose[k]); loose[k].thing = (int16_t)t; }
    const float m = 1 / fmaxf(value(t, 0, 10), 1); Loose *l = &loose[k]; const Ball *b = &d.balls[t]; dx = clampf(dx * m, -9, 9); dy = clampf(dy * m, -9, 9); dz = clampf(dz * m, -9, 9); l->vx += dx; l->vy += dy; l->vz += dz; l->rest = 0;
    const float x = (px - b->x), y = (py - b->y), z = (pz - b->z), s = 1.5f / (b->r * b->r + .05f); l->wx = clampf(l->wx + (y * dz - z * dy) * s, -12, 12); l->wy = clampf(l->wy + (z * dx - x * dz) * s, -12, 12); l->wz = clampf(l->wz + (x * dy - y * dx) * s, -12, 12); moves_now(t);
}
static void hit_thing(int t, float harm, const float *p, const float *v) {
    if (t < 0) return;
    const int k = d.things[t].kind; d.prop_hits++;
    if (k == C_BREAK || k == C_BLAST) { const float hp = value(t, 0, 100) - harm; set_value(t, 0, hp); story_event(t, I_HIT, 1); if (hp <= 0) broken(t, v[0] * 2, v[1] * 2, v[2] * 2); }
    else if (k == C_LOOSE) shove(t, v[0] * harm * .8f, v[1] * harm * .8f + harm * .2f, v[2] * harm * .8f, p[0], p[1], p[2]);
    else if ((k == C_CAR || k == C_BOAT) && value(t, 0, 1) > 0) { const float hp = value(t, 0, 600) - harm * .5f; set_value(t, 0, hp); if (hp <= 0) { const Ball b = d.balls[t]; story_kind(S_VEHICLE_VEHICLEDAMAGE, t, I_DESTROYED, 1); demo_boom(b.x, b.y, b.z, 9, 260, 1); } }
}
void demo_boom(float x, float y, float z, float r, float harm, int by) {
    static int deep; if (deep > 6) return; deep++; g.events |= E_BANG; const float px = x - g.x, pz = z - g.z, far = sqrtf(px * px + pz * pz); hear(far > 70 ? H_BOOM_FAR : r > 8.5f && harm < 300 ? H_BOOM_BIG : H_BOOM, 1.6f, x, y, z); d.shake = fminf(d.shake + clampf(3 / (far + 3), 0, .5f), .6f);
    { const float floor_ = ground(x, z), wet = y < .6f && floor_ < -.8f; const uint32_t dust = wet ? 0xb0e8f2f4 : 0x90a08c70;
        bit(B_FLASH, x, y + .6f, z, 0, 0, 0, .16f, r * 1.7f, 0, 0xfffff0d0); bit(B_LIGHT, x, fmaxf(floor_, 0) + .06f, z, 0, 0, 0, .55f, r * 1.9f, 0, 0xffffa850); if (!wet) bit(B_BLAST, x, y + r * .42f, z, 0, r * .25f, 0, .38f, r * .62f, r * .5f, 0xffffffff);
        for (int i = 0; i < 9; i++) { const float a = (float)i * .785f + rnd() * .6f, o = i ? r * (.12f + rnd() * .22f) : 0; Bit *b = bit(B_FIRE, x + cosf(a) * o, y + r * (.14f + rnd() * .16f), z + sinf(a) * o, cosf(a) * r * .5f * (i > 0), r * (.35f + rnd() * .5f), sinf(a) * r * .5f * (i > 0), i ? .7f + rnd() * .6f : 1.2f, i ? r * .17f : r * .32f, r * .22f, 0xffffffff); b->t = -(i ? rnd() * .16f : 0); }     /* one in the middle, others burst out of it */
        for (int i = 0; i < 9; i++) { const float a = rnd() * 2 * PI, o = r * .22f * rnd(); Bit *b = bit(B_SMOKE, x + cosf(a) * o, y + r * (.15f + rnd() * .3f), z + sinf(a) * o, cosf(a) * r * .16f + .5f, r * (.16f + rnd() * .30f), sinf(a) * r * .16f, 2.6f + rnd() * 2.6f, r * .20f, r * .10f, wet ? 0x90d8e4e8 : i & 1 ? 0xc02c2824 : 0xb0484038); b->t = -.12f - rnd() * .5f; }     /* smoke comes after the fire and stays */
        for (int i = 0; i < 12; i++) { const float a = (float)i * PI / 6 + rnd() * .3f, c = cosf(a), e = sinf(a); bit(B_DUST, x + c * r * .2f, fmaxf(floor_, 0) + .35f, z + e * r * .2f, c * r * (1.1f + rnd() * .5f), .5f + rnd() * .7f, e * r * (1.1f + rnd() * .5f), 1.1f + rnd() * .9f, r * .09f, r * .11f, dust); }      /* what lay on the ground runs away over it */
        for (int i = 0; i < 26; i++) { const float a = rnd() * 2 * PI, v = 6 + rnd() * r * 1.6f; bit(B_SPARK, x, y + .3f, z, cosf(a) * v, 3 + rnd() * r * 1.3f, sinf(a) * v, .5f + rnd() * .8f, .035f, 0, i & 1 ? 0xffffd890 : 0xffffa040); }
        for (int i = 0; i < 14; i++) { const float a = rnd() * 2 * PI, v = 2 + rnd() * r * .9f; bit(wet ? B_SPLASH : B_STONE, x, y + .3f, z, cosf(a) * v, 4 + rnd() * r, sinf(a) * v, 1.6f + rnd() * 1.2f, .07f + rnd() * .16f, 0, wet ? 0xc0f0f8ff : 0xff786c60); } }
    { const int cx = (int)(x / 64), cz = (int)(z / 64); const float reach = r * .7f; for (int j = cz - 1; j <= cz + 1; j++) for (int i = cx - 1; i <= cx + 1; i++) if (i >= 0 && j >= 0 && i < 40 && j < 40) for (uint32_t k = d.cells[j * 40 + i]; k < d.cells[j * 40 + i + 1]; k++) {
        DemoPlant *p = &d.plants[k]; const float dx = (float)p->x * (2560 / 65535.f) - x, dz = (float)p->z * (2560 / 65535.f) - z; if (p->gone || d.kinds[p->kind].flags & 1 || dx * dx + dz * dz > reach * reach || fabsf((float)p->y / 64 - y) > r) continue;
        p->gone = 1; for (int q = 0; q < 3; q++) bit(B_CHIP, x + dx, (float)p->y / 64 + rnd() * 2, z + dz, dx + (rnd() - .5f) * 3, 2 + rnd() * 3, dz + (rnd() - .5f) * 3, 1.5f, .12f, 0, 0xff405a28); } }
    noise(x, z, 160, -1); for (int i = 0; i < d.nman; i++) { Man *m = &men[i]; if (m->state == A_OFF || m->state == A_DEAD) continue; const float dx = m->x - x, dy = m->y + .9f - y, dz = m->z - z, l = sqrtf(dx * dx + dy * dy + dz * dz); if (l < r) hurt_man(m, harm * (1 - l / r) * 1.3f, x, z, by); }
    { const float dx = g.x - x, dy = g.y + .9f - y, dz = g.z - z, l = sqrtf(dx * dx + dy * dy + dz * dz); if (l < r * 1.8f) d.daze = fmaxf(d.daze, clampf(1.7f - l / r, .2f, 1)); if (l < r) hurt_player(harm * (1 - l / r) * .45f, x - g.x, z - g.z); }
    for (int t = 0; t < d.nthing; t++) { const int k = d.things[t].kind; if ((k != C_BREAK && k != C_BLAST && k != C_LOOSE && k != C_CAR && k != C_BOAT) || GONE(t)) continue; const Ball *b = &d.balls[t]; const float dx = b->x - x, dy = b->y - y, dz = b->z - z, l = sqrtf(dx * dx + dy * dy + dz * dz); if (l < r + b->r * .5f) { const float f = clampf(1.2f - l / r, .1f, 1), i = 1 / (l + .1f), v[3] = { dx * i, dy * i + .5f, dz * i }, p[3] = { x, y, z }; hit_thing(t, harm * f, p, v); } }
    deep--;
}
static void bits_frame(float dt) {
    for (int i = 0; i < NBIT; i++) { Bit *b = &bits[i]; if (b->t >= b->len) continue; b->t += dt; if (b->t < 0) continue; b->x += b->vx * dt; b->y += b->vy * dt; b->z += b->vz * dt; b->size += b->grow * dt;
        if (b->kind == B_CHIP || b->kind == B_STONE || b->kind == B_SPARK || b->kind == B_BLOOD || b->kind == B_SPLASH) { b->vy -= 9.8f * dt; if (b->kind == B_CHIP || b->kind == B_STONE) { const float h = ground(b->x, b->z) + .03f; if (b->y < h) { b->y = h; b->vy *= -.3f; b->vx *= .5f; b->vz *= .5f; } } } else if (b->kind != B_TRACE) { const float k = fmaxf(0, 1 - dt * (b->kind == B_DUST ? 2.6f : 1.5f)); b->vx *= k; b->vz *= k; b->vy *= k; } }
    static float beat; beat += dt; if (beat < .1f) return; const float step = beat; beat = 0;
    for (int t = 0; t < d.nthing; t++) { const Thing *q = &d.things[t]; if (q->kind != C_EFFECT || !q->on) continue; const float *m = q->m, dx = m[3] - g.x, dz = m[11] - g.z, l = dx * dx + dz * dz; const int k = (int)value(t, 0, 0); const float s = value(t, 1, 1); if (l > 110 * 110) continue; const float many = l < 40 * 40 ? 1 : .4f;
        if (k == 1 && rnd() < 7 * step * many) { bit(B_FIRE, m[3] + (rnd() - .5f) * .3f * s, m[7] + .1f, m[11] + (rnd() - .5f) * .3f * s, (rnd() - .5f) * .3f, 1.1f, (rnd() - .5f) * .3f, .6f, .28f * s, -.2f * s, 0xffffa040); if (rnd() < .2f) bit(B_SMOKE, m[3], m[7] + 1 * s, m[11], .2f, 1.1f, .1f, 2.5f, .3f * s, .35f, 0x50404040); }
        else if (k == 2 && rnd() < 2.5f * step * many) bit(B_SMOKE, m[3], m[7], m[11], .3f + (rnd() - .5f) * .3f, .9f, (rnd() - .5f) * .3f, 4, .5f * s, .5f * s, 0x60b0b0b0);
        else if (k == 3 && rnd() < 3 * step * many) bit(B_SPLASH, m[3] + (rnd() - .5f) * s, m[7], m[11] + (rnd() - .5f) * s, (rnd() - .5f), 1.5f, (rnd() - .5f), .6f, .15f, .2f, 0x80e8f4ff); }
}
static void loose_frame(float dt) {
    for (int i = 0; i < NLOOSE; i++) {
        Loose *l = &loose[i]; if (l->thing < 0) continue;
        const int t = l->thing; Thing *q = &d.things[t]; Ball *b = &d.balls[t]; if (GONE(t)) { l->thing = -1; continue; }
        const float wet = b->y < 0 ? 1 : 0; l->vy -= (wet ? -4 : 9.8f) * dt; if (wet) { const float k = fmaxf(0, 1 - 2 * dt); l->vx *= k; l->vy *= k; l->vz *= k; }
        float s[3] = { l->vx * dt, l->vy * dt, l->vz * dt }; const float r = b->r * .55f; float p[3] = { b->x + s[0], b->y + s[1], b->z + s[2] }; const float bx = p[0], bz = p[2]; if (push(p, r * .8f, t)) { const float nx = p[0] - bx, nz = p[2] - bz, n = nx * nx + nz * nz; if (n > 1e-8f) { const float v = (l->vx * nx + l->vz * nz) / n; if (v < 0) { l->vx -= 1.4f * v * nx; l->vz -= 1.4f * v * nz; } } s[0] = p[0] - b->x; s[2] = p[2] - b->z; }
        float h = ground(b->x + s[0], b->z + s[2]); { const float o[3] = { b->x + s[0], b->y, b->z + s[2] }, v[3] = { 0, -1, 0 }; const float k = ray_things(o, v, r + 1, NULL, NULL, t); if (k < r + 1 && b->y - k > h) h = b->y - k; }
        if (b->y + s[1] < h + r) { if (l->vy < -2.5f) g.events |= E_CLINK; s[1] = h + r - b->y; l->vy *= -.35f; const float k = fmaxf(0, 1 - 4 * dt); l->vx *= k; l->vz *= k; const float roll = .4f; l->wx += (l->vz / r - l->wx) * roll; l->wz += (-l->vx / r - l->wz) * roll; l->wy *= k; if (fabsf(l->vy) < .5f && l->vx * l->vx + l->vz * l->vz < .06f) l->rest += dt; else l->rest = 0; }
        const float w = sqrtf(l->wx * l->wx + l->wy * l->wy + l->wz * l->wz), a = w * dt; if (a > 1e-4f) {        /* round its middle */
            const float x = l->wx / w, y = l->wy / w, z = l->wz / w, c = cosf(a), sn = sinf(a), k = 1 - c, m[9] = { c + x * x * k, x * y * k - z * sn, x * z * k + y * sn, y * x * k + z * sn, c + y * y * k, y * z * k - x * sn, z * x * k - y * sn, z * y * k + x * sn, c + z * z * k }; float n[12]; const float ox = q->m[3] - b->x, oy = q->m[7] - b->y, oz = q->m[11] - b->z;
            for (int j = 0; j < 3; j++) { for (int e = 0; e < 3; e++) n[j * 4 + e] = m[j * 3] * q->m[e] + m[j * 3 + 1] * q->m[4 + e] + m[j * 3 + 2] * q->m[8 + e]; n[j * 4 + 3] = m[j * 3] * ox + m[j * 3 + 1] * oy + m[j * 3 + 2] * oz; } n[3] += b->x; n[7] += b->y; n[11] += b->z; memcpy(q->m, n, sizeof n); }
        q->m[3] += s[0]; q->m[7] += s[1]; q->m[11] += s[2]; b->x += s[0]; b->y += s[1]; b->z += s[2]; if (l->rest > .5f || q->m[7] < -60) l->thing = -1;
    }
}

/* ------------------------------------------------------------ the way */
int demo_can_walk(float x, float z) { const int i = (int)(x * .5f), j = (int)(z * .5f); return i >= 0 && j >= 0 && i < WALK && j < WALK && walkable[j * (WALK / 8) + (i >> 3)] >> (i & 7) & 1; }
static int free_line(float x, float z, float tx, float tz) { const float dx = tx - x, dz = tz - z, l = sqrtf(dx * dx + dz * dz); const int n = (int)(l * .7f) + 1; for (int i = 1; i <= n; i++) if (!demo_can_walk(x + dx * (float)i / (float)n, z + dz * (float)i / (float)n)) return 0; return 1; }
#define SPAN 128
int demo_path(float x, float z, float tx, float tz, uint16_t *out, int most) {
    static uint16_t cost[SPAN * SPAN]; static uint8_t from[SPAN * SPAN]; static struct { uint16_t f, n; } heap[3000]; int nh = 0;
    { const float dx = tx - x, dz = tz - z, l = sqrtf(dx * dx + dz * dz); if (l > 100) { tx = x + dx * 100 / l; tz = z + dz * 100 / l; } }
    if (free_line(x, z, tx, tz)) { out[0] = (uint16_t)(tx * .5f); out[1] = (uint16_t)(tz * .5f); return 1; }
    const int x0 = (int)clampf((x + tx) * .25f - SPAN / 2, 0, WALK - SPAN), z0 = (int)clampf((z + tz) * .25f - SPAN / 2, 0, WALK - SPAN), sx = (int)(x * .5f) - x0, sz = (int)(z * .5f) - z0; int gx = (int)(tx * .5f) - x0, gz = (int)(tz * .5f) - z0;
#define IN(a, b) ((a) >= 0 && (b) >= 0 && (a) < SPAN && (b) < SPAN)
#define OPEN(a, b) (walkable[((b) + z0) * (WALK / 8) + (((a) + x0) >> 3)] >> (((a) + x0) & 7) & 1)
    if (!IN(sx, sz) || !IN(gx, gz)) return 0;
    if (!OPEN(gx, gz)) { int bx = -1, bz = 0, best = 1 << 30; for (int j = -6; j <= 6; j++) for (int i = -6; i <= 6; i++) if (IN(gx + i, gz + j) && OPEN(gx + i, gz + j) && i * i + j * j < best) { best = i * i + j * j; bx = gx + i; bz = gz + j; } if (bx < 0) return 0; gx = bx; gz = bz; }
    memset(cost, 255, sizeof cost); cost[sz * SPAN + sx] = 0; heap[nh].f = 0; heap[nh++].n = (uint16_t)(sz * SPAN + sx); static const int8_t dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, dz[8] = { 0, 0, 1, -1, 1, -1, 1, -1 }; const int goal = gz * SPAN + gx; int near = sz * SPAN + sx, nd = 1 << 30, found = 0;
    for (int steps = 0; nh && steps < 2600; steps++) {
        const int n = heap[0].n; const uint16_t lf = heap[--nh].f, ln = heap[nh].n; int k = 0; for (;;) { int c = 2 * k + 1; if (c >= nh) break; if (c + 1 < nh && heap[c + 1].f < heap[c].f) c++; if (heap[c].f >= lf) break; heap[k] = heap[c]; k = c; } heap[k].f = lf; heap[k].n = ln;
        if (n == goal) { found = 1; break; }
        const int cx = n % SPAN, cz = n / SPAN; { const int e = (cx - gx) * (cx - gx) + (cz - gz) * (cz - gz); if (e < nd) { nd = e; near = n; } }
        for (int j = 0; j < 8; j++) { const int a = cx + dx[j], b = cz + dz[j]; if (!IN(a, b) || !OPEN(a, b) || (j > 3 && (!OPEN(cx + dx[j], cz) || !OPEN(cx, cz + dz[j])))) continue; const int c = cost[n] + (j > 3 ? 14 : 10), m = b * SPAN + a; if (c >= cost[m] || c > 60000 || nh >= 2999) continue; cost[m] = (uint16_t)c; from[m] = (uint8_t)j; const int ax = abs(a - gx), az = abs(b - gz), f = c + 10 * (ax > az ? ax : az) + 4 * (ax > az ? az : ax); int q = nh++; while (q && heap[(q - 1) / 2].f > f) { heap[q] = heap[(q - 1) / 2]; q = (q - 1) / 2; } heap[q].f = (uint16_t)f; heap[q].n = (uint16_t)m; }
    }
    int at = found ? goal : near; static uint16_t line[1024]; int n = 0; while (at != sz * SPAN + sx && n < 1024) { line[n++] = (uint16_t)at; const int j = from[at]; at -= dz[j] * SPAN + dx[j]; } if (!n) return 0;
    int k = 0, i = n - 1; float px = x, pz = z; while (i >= 0 && k < most) { int far = i; for (int s = i; s >= 0 && i - s < 40; s -= 3) { if (free_line(px, pz, (float)(line[s] % SPAN + x0) * 2 + 1, (float)(line[s] / SPAN + z0) * 2 + 1)) far = s; } if (i - far < 1 && i > 0) far = i; px = (float)(line[far] % SPAN + x0) * 2 + 1; pz = (float)(line[far] / SPAN + z0) * 2 + 1; out[2 * k] = (uint16_t)(px * .5f); out[2 * k + 1] = (uint16_t)(pz * .5f); k++; i = far - 1; }
    return k;
}

/* ------------------------------------------------------------- people */
static void play_move(Man *m, int k, int once) { if (m->anim == k && !(once && !m->once)) { if (once && m->once) m->anim_t = 0; m->once = (uint8_t)once; return; } m->old = m->anim; m->old_t = m->anim_t; m->anim = (uint8_t)k; m->anim_t = 0; m->blend = .22f; m->once = (uint8_t)once; }
static int sees(const Man *m, float x, float y, float z, float range) {
    const float ey = m->y + (m->stance == 2 ? .4f : m->stance ? 1.1f : 1.6f), dx = x - m->x, dy = y - ey, dz = z - m->z, l = sqrtf(dx * dx + dy * dy + dz * dz); if (l > range) return 0; if (l < .5f) return 1;
    const float o[3] = { m->x, ey, m->z }, v[3] = { dx / l, dy / l, dz / l }; if (demo_ray(o, v, l - .4f, NULL, NULL) < l - .45f) return 0;
    return 1;
}
static struct { float signal, shout, checked; } team[256]; static float grenade_wait, voice_wait; static int looks;
/* what he calls out: only one at a time, and not again before some time is over */
static void shout(const Man *m, int kind, float chance, float block) {
    if (m->friend_) return; const int hard_ = kind == H_SAY_PAIN || kind == H_SAY_DEATH; const float x = m->x - g.x, z = m->z - g.z, far = kind == H_SAY_CHAT ? 26 : 75; if (x * x + z * z > far * far || d.film_eye || rnd() >= chance) return;
    if (!hard_ && (voice_wait > 0 || team[m->group & 255].shout > 0)) return; hear(kind, 1.25f, m->x, m->y + 1.6f, m->z); if (!hard_) { voice_wait = .8f; team[m->group & 255].shout = block; }
}
enum { P_DECIDE, P_RUN, P_COVER, P_PEEK, P_HIDE, P_FLEE, P_SPRAY, P_SEEK, P_CLOSE };
static void go(Man *m, int phase, float t) { m->phase = (uint8_t)phase; m->phase_t = t; m->npath = 0; }
static void group_alarm(int group, int level) {          /* 1: something is wrong, 2: they fight */
    const int k = group & 255; if (alarmed[k] >= level) return; alarmed[k] = (uint8_t)level; StoryNode n; for (int i = 0; !story_node(i, &n); i++) if (n.kind == S_AI_AIGROUPALERTNESS && (int)story_number(i, I_GROUPID, -1) == group) { story_out(i, I_ALERTNESS, (float)level); story_out(i, level > 1 ? I_RED : I_ORANGE, 1); }
    if (level < 2) return;
    for (int t = 0; t < d.nthing; t++) if (d.things[t].kind == C_HELP && d.things[t].on && (int)value(t, 0, 0) == group) { d.things[t].on = 0; story_event(t, I_GROUPID, (float)group); story_event(t, I_CALLED, 1); }
}
static void fights(Man *m, int foe, float x, float z) { if (m->state == A_DEAD || m->state == A_OFF || m->state == A_RIDE || m->ignore) return; m->foe = (int16_t)foe; m->seenx = x; m->seenz = z; if (m->state != A_FIGHT) { if (m->friend_ && m->state == A_ORDER) return; m->state = A_FIGHT; m->t = 0; m->think = rnd() * .4f; m->cool = .35f + rnd() * .8f; m->cover = -1; m->npath = 0; m->order = -1; m->lost = 0; m->react = 9; m->tries = 0; m->stance = 0; go(m, P_DECIDE, .1f + rnd() * .5f); } if (!m->friend_) group_alarm(m->group, 2); }
static void warn_group(const Man *who, int foe, float x, float z) { for (int i = 0; i < d.nman; i++) { Man *m = &men[i]; if (m != who && m->group == who->group && m->friend_ == who->friend_ && m->state != A_FIGHT) { const float dx = m->x - who->x, dz = m->z - who->z; if (dx * dx + dz * dz < 60 * 60) fights(m, foe, x + (rnd() - .5f) * 8, z + (rnd() - .5f) * 8); } } }
static void noise(float x, float z, float far, int foe) {
    for (int i = 0; i < d.nman; i++) { Man *m = &men[i]; if (m->friend_ || (m->state != A_IDLE && m->state != A_SEARCH && m->state != A_SUSPECT && m->state != A_ORDER) || m->ignore) continue; const float dx = m->x - x, dz = m->z - z, l = dx * dx + dz * dz; if (l > far * far) continue;
        if (foe >= 0 && l < far * far * .2f) { fights(m, foe, x, z); continue; } if (m->state == A_ORDER && m->hold) continue; const int before = m->state == A_SUSPECT; m->threat = foe >= 0 || (before && m->threat); m->state = A_SUSPECT; m->t = 0; m->seenx = x; m->seenz = z; m->aware = fmaxf(m->aware, .5f); if (!before) { go(m, 0, .2f + rnd() * .8f); shout(m, m->threat ? H_SAY_THREAT : H_SAY_HEAR, .8f, 5); } group_alarm(m->group, 1); }
}
/* it whistles past him, or somebody beside him falls: into cover first of all */
static void ducks(Man *m) { if (m->state != A_FIGHT || m->react < 3 || m->mounted || m->phase == P_FLEE) return; m->react = 0; shout(m, H_SAY_RAIN, .5f, 4); go(m, P_HIDE, 3); m->hold = 0; }
static void one_down(const Man *w) {
    int near = -1; float l = 25 * 25; for (int i = 0; i < d.nman; i++) { Man *m = &men[i]; if (m == w || m->friend_ != w->friend_ || m->group != w->group || m->state == A_DEAD || m->state == A_OFF) continue; const float x = m->x - w->x, z = m->z - w->z, e = x * x + z * z; if (e > 25 * 25) continue; if (e < l) { l = e; near = i; } if (m->state == A_FIGHT && e < 15 * 15) ducks(m); } if (near >= 0) shout(&men[near], H_SAY_DOWN, 1, 4);
}
static void hurt_man(Man *m, float by, float fx, float fz, int mine) {
    if (m->state == A_DEAD || m->state == A_OFF || m->friend_) return;
    m->hp -= by; m->flinch = .35f; g.events |= E_HIT; hear(H_HIT_FLESH, .8f, m->x, m->y + 1, m->z); if (m->state != A_FIGHT) { fights(m, mine ? 1000 : m->foe, mine ? g.x : fx, mine ? g.z : fz); warn_group(m, 1000, fx, fz); }
    if (m->hp > 0) { shout(m, H_SAY_PAIN, .6f, 0); if (rnd() < .5f) ducks(m); if (m->state != A_RIDE && by > 20 && rnd() < .5f && !m->once) play_move(m, MV_FLINCH, 1); return; }
    const float a = wrap(atan2f(fx - m->x, -(fz - m->z)) - m->yaw); if (m->state == A_RIDE && m->car >= 0) { m->x += 1.6f; }
    hear(H_FALL, .8f, m->x, m->y, m->z); shout(m, H_SAY_DEATH, by > 900 ? .3f : .9f, 0); if (m->state != A_IDLE || !mine) m->found = 1; if (m->found) one_down(m); m->state = A_DEAD; m->t = 0; m->car = -1; m->npath = 0; m->order = -1; play_move(m, fabsf(a) < 1.6f ? MV_BACK : MV_FRONT, 1); if (mine) { d.killed++; g.kills++; } story_event(m->thing, I_DEAD, 1);
}
static void shot_trace(float x, float y, float z, const float *v, float len, uint32_t colour) { Bit *b = bit(B_TRACE, x + v[0] * 1.5f, y + v[1] * 1.5f, z + v[2] * 1.5f, v[0] * 260, v[1] * 260, v[2] * 260, clampf((len - 1.5f) / 260, .02f, .5f), .035f, 0, colour); (void)b; }
static void mark(const float *p, const float *n, int thing) {
    const float h = ground(p[0], p[2]); { const int f = feels(p[0], p[1], p[2], thing); hear(H_HIT_SAND + f, .7f, p[0], p[1], p[2]); if ((f == FEEL_METAL || f == FEEL_STONE) && rnd() < .3f) hear(H_RICOCHET, .7f, p[0], p[1], p[2]); } if (p[1] < .1f && h < 0) { for (int i = 0; i < 4; i++) bit(B_SPLASH, p[0], .05f, p[2], (rnd() - .5f), 2 + rnd() * 2, (rnd() - .5f), .5f, .12f, .3f, 0xa0e8f4ff); return; }
    bit(B_DUST, p[0] + n[0] * .1f, p[1] + n[1] * .1f, p[2] + n[2] * .1f, n[0] * .8f, n[1] * .8f + .3f, n[2] * .8f, .5f, .1f, .6f, thing < 0 ? 0x90c8b890 : 0x90c0c0c0); if (thing >= 0) for (int i = 0; i < 2; i++) bit(B_SPARK, p[0], p[1], p[2], n[0] * 3 + (rnd() - .5f) * 3, n[1] * 3 + rnd() * 2, n[2] * 3 + (rnd() - .5f) * 3, .25f, .03f, 0, 0xffffe090);
}
static void man_shoots(Man *m, float x, float y, float z, int at) {
    const float ey = m->y + (m->stance == 2 ? .35f : m->stance ? 1.0f : 1.42f), sx = m->x + sinf(m->yaw) * .55f, sz = m->z - cosf(m->yaw) * .55f; float v[3] = { x - sx, y - ey, z - sz }; const float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + .01f; for (int k = 0; k < 3; k++) v[k] /= l;
    const float move = sqrtf(g.vx * g.vx + g.vz * g.vz); float p = m->reach * (.34f + .12f * (float)hard) * clampf(1.15f - l / 80, .06f, 1); if (at == 1000) p *= (move > 5 ? .5f : 1) * (d.prone ? .5f : g.low ? .75f : 1) * (d.cloaked ? .15f : 1); if (m->friend_) p *= .8f;
    bit(B_FLASH, sx + v[0] * .4f, ey + v[1] * .4f, sz + v[2] * .4f, 0, 0, 0, .06f, .22f, 0, 0xffffd890); g.events |= E_FOE; { const float fx = m->x - g.x, fz = m->z - g.z; hear(m->friend_ ? H_FRIEND : fx * fx + fz * fz > 55 * 55 ? H_FOE_FAR : H_FOE_NEAR, 1.3f, m->x, m->y, m->z); if (at == 1000 && rnd() < .3f) own(H_WHIZ, .6f); } const int pellets = m->gun == 2 ? 3 : 1; for (int k = 0; k < pellets; k++) {
        const float o[3] = { sx, ey, sz }; const int good = rnd() < p; float w[3] = { v[0], v[1], v[2] }; if (!good) for (int c = 0; c < 3; c++) w[c] += (rnd() - .5f) * (.05f + 1.2f / (l + 8)); int t; float n[3] = { 0, 1, 0 }; const float free_ = demo_ray(o, w, good ? l : 120, &t, n); shot_trace(sx, ey, sz, w, free_, 0xffffc878);
        if (good && free_ >= l - .5f) { if (at == 1000) hurt_player((m->gun == 2 ? 9 : m->gun == 3 ? 8 : 10), m->x - g.x, m->z - g.z); else if (at >= 0 && at < d.nman) hurt_man(&men[at], 28, m->x, m->z, 0); } else if (free_ < 119) { const float q[3] = { o[0] + w[0] * free_, o[1] + w[1] * free_, o[2] + w[2] * free_ }; mark(q, n, t); if (k == 0) hit_thing(t, 12, q, w); }
    }
}
/* a place to hide from (fx, fz), behind what stands there: spots of the mission, trunks, rocks, crates, walls. way 0: the next one, 3: the next, but another one, 1: one that is nearer to the enemy, 2: anywhere round (fx, fz).
   side: a way round is wanted. -> 1, 0: none, -1: ask again, others look already */
static int find_cover(const Man *m, float fx, float fz, int way, float side, float far, float *ox, float *oz) {
    if (looks >= 1) return -1; looks++; float most = 1e9f; int found = 0; const float mx = way == 2 ? fx : m->x, mz = way == 2 ? fz : m->z, tx = fx - m->x, tz = fz - m->z, now = sqrtf(tx * tx + tz * tz) + .01f, sa = sinf(side), ca = cosf(side), wx = (tx * ca - tz * sa) / now, wz = (tx * sa + tz * ca) / now;
#define TRY(X, Z, R) do { const float x_ = (X), z_ = (Z), ex = x_ - fx, ez = z_ - fz, e = sqrtf(ex * ex + ez * ez) + .01f, k_ = way == 2 ? 0 : (R) + .55f, px = x_ + ex / e * k_, pz = z_ + ez / e * k_, dx = px - m->x, dz = pz - m->z, l = sqrtf(dx * dx + dz * dz), on = (dx * wx + dz * wz) / (l + .01f); \
        float v = way == 2 ? rnd() * 100 : l + (way == 1 ? (1 - on) * 6 : 0); if (v >= most || (way < 2 && e < 9) || (way == 3 && (e < 6 || l < 3)) || (way == 1 && (l < 2.5f || on < .1f)) || !demo_can_walk(px, pz)) break; \
        int used = 0; for (int i = 0; i < d.nman && !used; i++) if (&men[i] != m && men[i].state == A_FIGHT) { const float ux = men[i].cx - px, uz = men[i].cz - pz; used = ux * ux + uz * uz < 2.5f * 2.5f; } if (used) break; most = v; found = 1; *ox = px; *oz = pz; } while (0)
    for (int t = 0; t < d.nthing; t++) {
        const Thing *q = &d.things[t]; const float *b = q->kind == C_ANCHOR ? NULL : &d.balls[t].x, X = b ? b[0] : q->m[3], Z = b ? b[2] : q->m[11], dx = X - mx, dz = Z - mz; if (dx * dx + dz * dz > far * far) continue;
        if (!b) { if (value(t, 0, 0) == 1) TRY(X, Z, -.55f); continue; } const float r = d.balls[t].r; if (!solid(t) || !(d.shown[t] & 1) || d.shown[t] & 4 || r < .7f || r > 3.5f || fabsf(b[1] - m->y - r * .5f) > 1.6f) continue; TRY(X, Z, r * .75f); }
    const int i0 = (int)((mx - far) / 64), i1 = (int)((mx + far) / 64), j0 = (int)((mz - far) / 64), j1 = (int)((mz + far) / 64); for (int j = j0 < 0 ? 0 : j0; j <= j1 && j < 40; j++) for (int i = i0 < 0 ? 0 : i0; i <= i1 && i < 40; i++) for (uint32_t k = d.cells[j * 40 + i]; k < d.cells[j * 40 + i + 1]; k++) {
        const DemoPlant *p = &d.plants[k]; const PlantKind *q = &d.kinds[p->kind]; if (p->gone || (q->trunk <= .1f && !(way == 2 && q->high > 1.4f))) continue; const float s = (float)p->size * (1 / 32.f), X = (float)p->x * (2560 / 65535.f), Z = (float)p->z * (2560 / 65535.f), dx = X - mx, dz = Z - mz; if (dx * dx + dz * dz > far * far || (q->flags & 1 && q->high * s < .8f)) continue; TRY(X, Z, q->trunk * s); }
#undef TRY
    return found;
}
static void later(int node, float t) { for (int i = 0; i < 64; i++) if (soon[i].t <= 0) { soon[i].node = (int16_t)node; soon[i].t = t; return; } }
static void done(Man *m) { if (m->order >= 0) { const int o = m->order; m->order = -1; story_out(o, I_SUCCEED, 1); story_out(o, I_DONE, 1); } }
static int steer(Man *m, float x, float z, float speed, float dt) {       /* 1: there */
    const float gx = x - m->x, gz = z - m->z; if (gx * gx + gz * gz < 1.4f * 1.4f) { m->want = 0; return 1; }
    const float mx = x - m->gx, mz = z - m->gz; if (m->npath == 0 || mx * mx + mz * mz > 9) { if (searches >= 2) { return 0; } searches++; m->npath = (uint8_t)demo_path(m->x, m->z, x, z, m->path, 10); m->ipath = 0; m->gx = x; m->gz = z; m->stuck = 0; }
    float tx = x, tz = z; if (m->ipath < m->npath) { tx = (float)m->path[2 * m->ipath] * 2 + 1; tz = (float)m->path[2 * m->ipath + 1] * 2 + 1; const float ax = tx - m->x, az = tz - m->z; if (ax * ax + az * az < 1.2f * 1.2f) { if (++m->ipath >= m->npath) { if (gx * gx + gz * gz > 12 * 12) m->npath = 0; } } }
    const float a = atan2f(tx - m->x, -(tz - m->z)); m->want = speed; const float turn = wrap(a - m->yaw); if (m->state != A_FIGHT || speed > 2.5f) m->yaw = wrap(m->yaw + clampf(turn, -6 * dt, 6 * dt));
    const float px = m->x, pz = m->z, v = speed * (m->state != A_FIGHT && fabsf(turn) > 1 ? .3f : 1) * dt; float p[3] = { m->x + sinf(a) * v, m->y + .9f, m->z - cosf(a) * v }; const float far = (m->x - g.x) * (m->x - g.x) + (m->z - g.z) * (m->z - g.z); if (far < 90 * 90) push(p, .3f, m->car); plants_near(&p[0], &p[2], m->y, .25f, 1);
    if (ground(p[0], p[2]) > -1.2f || ground(m->x, m->z) < -1.2f) { m->x = p[0]; m->z = p[2]; } m->vx = (m->x - px) / dt; m->vz = (m->z - pz) / dt;
    const float went = (m->x - px) * (m->x - px) + (m->z - pz) * (m->z - pz); if (went < v * v * .15f) m->stuck += dt; else m->stuck = fmaxf(0, m->stuck - dt); if (m->stuck > 1) { m->npath = 0; m->stuck = 0; m->wounded++; if (m->wounded > 5) { m->wounded = 0; m->x = clampf(tx, 5, 2550); m->z = clampf(tz, 5, 2550); } }       /* rather a jump that nobody sees than stuck for ever */
    return 0;
}
static void look_at(Man *m, float x, float z, float dt) { m->yaw = wrap(m->yaw + clampf(wrap(atan2f(x - m->x, -(z - m->z)) - m->yaw), -5 * dt, 5 * dt)); }
/* What the soldiers do is what their scripts say (scripts/ai: Cover2, Camper, Sneaker, Leader and their goal pipes), with the same times and distances */
static void home_again(Man *m) { shout(m, H_SAY_RELAX, .7f, 6); m->state = A_SUSPECT; m->threat = 0; m->t = 0; m->stance = 0; go(m, 4, 40); }
static void suspects(Man *m, float dt) {                 /* Cover2Interested, Cover2Threatened: he goes and looks */
    const float x = m->seenx - m->x, z = m->seenz - m->z, l = sqrtf(x * x + z * z); m->phase_t -= dt; switch (m->phase) {
    case 0: look_at(m, m->seenx, m->seenz, dt); m->hold = 0; if (m->phase_t <= 0) go(m, l > 20 && m->threat ? 1 : 2, 10); break;
    case 1: if (l < 20 || m->phase_t <= 0) go(m, 2, 12); else steer(m, m->seenx, m->seenz, 4.4f, dt); break;                      /* run, but not all the way */
    case 2: if (l < (m->threat ? 5 : 3) || m->phase_t <= 0 || steer(m, m->seenx, m->seenz, 1.7f, dt)) { m->tries = 3; go(m, 3, 0); } break;      /* the rest quietly */
    case 3: if (m->phase_t <= 0) { if (!m->tries--) { if (m->threat) { m->state = A_SEARCH; m->t = 0; m->tries = 0; go(m, 0, 0); } else home_again(m); break; } m->phase_t = 1 + rnd() * 2; m->want = 0; const float a = m->yaw + (rnd() - .5f) * 4.2f; m->lookx = m->x + sinf(a) * 9; m->lookz = m->z - cosf(a) * 9; } look_at(m, m->lookx, m->lookz, dt * .5f); break;
    default: if (steer(m, m->homex, m->homez, 1.6f, dt) || m->phase_t <= 0) { m->state = A_IDLE; m->aware = 0; m->threat = 0; m->lookx = m->x + sinf(m->homeyaw) * 9; m->lookz = m->z - cosf(m->homeyaw) * 9; m->looktime = 1.5f; if (alarmed[m->group & 255] == 1) alarmed[m->group & 255] = 0; }
    }
}
static void seeks(Man *m, float dt) {                    /* Cover2Search: from one hiding place to the next round where he was last, looks about at each */
    m->phase_t -= dt; switch (m->phase) {
    case 0: { if (m->t == dt || m->tries == 0) shout(m, H_SAY_SEARCH, .6f, 7); const int k = find_cover(m, m->seenx, m->seenz, 2, 0, 25, &m->tx, &m->tz); if (k < 0) break; if (!k) { m->tx = m->seenx + (rnd() - .5f) * 24; m->tz = m->seenz + (rnd() - .5f) * 24; if (!demo_can_walk(m->tx, m->tz)) break; } m->tries++; m->stance = 0; go(m, 1, 14); break; }
    case 1: if (steer(m, m->tx, m->tz, 1.8f, dt) || m->phase_t <= 0) { go(m, 2, 1 + rnd() * 2); m->hold = 2; } break;
    default: if (m->phase_t <= 0) { if (m->hold) { m->hold--; m->phase_t = 1 + rnd() * 1.5f; const float a = m->yaw + (rnd() - .5f) * 4.2f; m->lookx = m->x + sinf(a) * 9; m->lookz = m->z - cosf(a) * 9; } else if (m->t > 38) home_again(m); else go(m, 0, 0); } else look_at(m, m->lookx, m->lookz, dt * .5f);
    }
}
static int others(const Man *m) { int n = 0; for (int i = 0; i < d.nman; i++) n += &men[i] != m && men[i].group == m->group && men[i].state == A_FIGHT && men[i].friend_ == m->friend_; return n; }
static void decides(Man *m, float fx, float fz, float l) {        /* COVER_NORMALATTACK */
    const int k_ = m->group & 255, camper = m->role == 1 || m->friend_; m->stance = 0; m->hold = 0; m->cx = m->cz = -99;
    if (m->foe == 1000 && m->lost > 5) {                 /* they have lost him: the nearest goes straight there, the others come after */
        int nearest_ = 1; for (int i = 0; i < d.nman; i++) if (men[i].group == m->group && &men[i] != m && men[i].state == A_FIGHT) { const float x = men[i].x - fx, z = men[i].z - fz; if (x * x + z * z < l * l) nearest_ = 0; }
        if (++m->quiet > 2 || l < 4 || m->lost > 25) { m->quiet = 0; m->state = A_SEARCH; m->t = 0; m->tries = 0; m->aware = .6f; go(m, 0, 0); return; } shout(m, nearest_ ? H_SAY_TAUNT : H_SAY_LOST, .5f, 5);
        const float stop = nearest_ ? 2 : l > 30 ? 29 : l - 15; m->tx = fx; m->tz = fz; if (stop > 2) { m->tx = m->x + (fx - m->x) * (1 - stop / l); m->tz = m->z + (fz - m->z) * (1 - stop / l); } go(m, P_SEEK, nearest_ ? 15 : 9); return; }
    if (l > 10 && l < 45 && m->nades && m->foe == 1000 && grenade_wait <= 0 && !d.cloaked && rnd() < .30f + .1f * (float)hard && !m->once) for (int i = 0; i < NNADE; i++) if (!nades[i].live) {        /* one in nine seconds, whoever it is */
            m->nades--; grenade_wait = 9; shout(m, H_SAY_GRENADE, 1, 3); const float t = .9f + l * .022f; nades[i] = (Nade){ m->x, m->y + 1.7f, m->z, (fx - m->x) / t, 4.9f * t - 1, (fz - m->z) / t, 3.2f, 1, 0, 0 }; play_move(m, MV_THROW, 1); g.events |= E_NOTE; hear(H_THROW, .8f, m->x, m->y, m->z); go(m, P_PEEK, 1.6f); return; }
    if (!m->friend_ && team[k_].signal <= 0 && (m->role == 3 || rnd() < .25f) && !m->once && l > 15 && others(m) >= 2) { team[k_].signal = 9 + rnd() * 5; shout(m, H_SAY_MOVE, 1, 3); play_move(m, MV_SIGNAL, 1); int n = 0; for (int i = 0; i < d.nman; i++) if (men[i].group == m->group && &men[i] != m && men[i].state == A_FIGHT) men[i].side = (uint8_t)(1 + (n++ & 1)); go(m, P_PEEK, 1.4f); return; }      /* he sends them round both sides */
    const float ax = m->x - g.x, az = m->z - g.z; if (m->foe == 1000 && l < 20 && ax * sinf(g.yaw) - az * cosf(g.yaw) < l * .86f) shout(m, H_SAY_TAUNT, .33f, 5); else shout(m, H_SAY_COMBAT, .33f, 5);
    if (m->tries && m->tries < (camper ? 6 : 3)) { m->tries++; go(m, P_COVER, .3f + rnd() * .5f); return; } m->tries = 0;      /* still good where he is */
    const float side = m->side ? (m->side == 1 ? .95f : -.95f) : m->role == 2 ? (m->thing & 1 ? .7f : -.7f) : 0; const int way = camper ? 0 : l < 14 ? 3 : 1, k = find_cover(m, fx, fz, way, side, m->role == 2 ? 22 : 17, &m->tx, &m->tz); if (k < 0) { go(m, P_DECIDE, .03f); return; } m->side = 0;
    if (k) { m->cx = m->tx; m->cz = m->tz; m->tries = 1; m->hold = 1; go(m, P_RUN, 8); if (way == 1 && others(m) > 1) shout(m, H_SAY_COVER, .2f, 6); return; }
    const float a = atan2f(fx - m->x, -(fz - m->z)) + (l > 20 ? side + (rnd() - .5f) * .7f : rnd() < .5f ? 1.5f : -1.5f), s = l > 20 ? fminf(18, l - 14) : 5; m->tx = m->x + sinf(a) * s; m->tz = m->z - cosf(a) * s; if (camper || !demo_can_walk(m->tx, m->tz)) { m->stance = rnd() < .6f; go(m, P_PEEK, 1.2f + rnd()); return; } m->hold = 1; go(m, P_RUN, 6);
}
static void fight(Man *m, int me, float dt) {
    float fx = m->seenx, fy, fz = m->seenz; if (m->foe == 1000) fy = g.y + g.eye * .6f; else if (m->foe >= 0 && m->foe < d.nman && men[m->foe].state != A_DEAD && men[m->foe].state != A_OFF) { fx = m->seenx = men[m->foe].x; fz = m->seenz = men[m->foe].z; fy = men[m->foe].y + 1.1f; m->sees = 1; } else { m->foe = m->friend_ ? -1 : 1000; fy = g.y + 1; }
    if (m->sees) { if (m->foe == 1000) { fx = g.x; fz = g.z; } if (m->lost > 5) shout(m, H_SAY_COMBAT, .6f, 4); m->lost = 0; m->t = 0; m->quiet = 0; } else m->lost += dt; m->react += dt; m->phase_t -= dt;
    const float dx = fx - m->x, dz = fz - m->z, l = sqrtf(dx * dx + dz * dz); int shoots = 0; m->hold = 0;
    if (!m->friend_ && !m->mounted && m->phase != P_FLEE) for (int i = 0; i < NNADE; i++) if (nades[i].live && nades[i].mine && !nades[i].flat && nades[i].t < 2.6f) { const float x = m->x - nades[i].x, z = m->z - nades[i].z, e = sqrtf(x * x + z * z) + .01f; if (e < 8) { shout(m, H_SAY_INCOMING, 1, 3); m->tx = m->x + x / e * 11; m->tz = m->z + z / e * 11; m->tries = 0; m->stance = 0; go(m, P_FLEE, 2.4f); break; } }
    if (m->mounted) { look_at(m, fx, fz, dt); shoots = 1; if (m->lost > 16) { m->state = A_IDLE; m->aware = .4f; return; } }
    else switch (m->phase) {
    case P_DECIDE: if (m->phase_t <= 0) decides(m, fx, fz, l); shoots = 1; break;
    case P_RUN: m->hold = 1; shoots = 1; if (steer(m, m->tx, m->tz, m->role == 2 ? 5.6f : 5, dt) || m->phase_t <= 0) { if (m->tries) go(m, P_COVER, .3f + rnd() * .4f); else { m->stance = rnd() < .5f; go(m, P_PEEK, 1.2f + rnd() * .8f); } } break;
    case P_COVER: m->stance = 1; if (m->phase_t <= 0) { m->stance = 0; go(m, P_PEEK, 1.2f + rnd() * 1.2f); } break;
    case P_PEEK: shoots = m->lost < 5; if (!m->sees && m->tries && m->lost < 5) { const float a = atan2f(dx, -dz) + (me & 1 ? 1.2f : -1.2f); m->hold = 1; if (demo_can_walk(m->x + sinf(a) * 2, m->z - cosf(a) * 2)) { m->x += sinf(a) * 1.3f * dt; m->z -= cosf(a) * 1.3f * dt; m->vx = sinf(a) * 1.3f; m->vz = -cosf(a) * 1.3f; } } if (m->phase_t <= 0) go(m, P_DECIDE, 0); break;      /* a step out of the cover until he sees him */
    case P_HIDE: { if (!m->tries) { float x, z; const int k = find_cover(m, fx, fz, 0, 0, 15, &x, &z); if (k < 0) break; m->tries = 1; m->tx = k ? x : m->x; m->tz = k ? z : m->z; m->cx = m->tx; m->cz = m->tz; m->npath = 0; } m->hold = 1; const float x = m->tx - m->x, z = m->tz - m->z; if (x * x + z * z < 2.2f * 2.2f || steer(m, m->tx, m->tz, 5.5f, dt)) { m->hold = 0; m->stance = 1; if (m->phase_t > .7f) m->phase_t = .4f + rnd() * .9f; } else m->stance = 0; if (m->phase_t <= 0) go(m, P_DECIDE, 0); break; }
    case P_FLEE: m->hold = 1; if (steer(m, m->tx, m->tz, 6, dt) || m->phase_t <= 0) go(m, P_DECIDE, .3f); break;
    case P_SPRAY: shoots = 2; m->stance = me & 1; if (m->phase_t <= 0) go(m, P_HIDE, 3); break;      /* he was there a moment ago */
    case P_SEEK: shoots = 1; if (steer(m, m->tx, m->tz, l > 10 ? 5 : 1.9f, dt) || m->phase_t <= 0 || (m->sees && m->phase_t < 13)) go(m, P_DECIDE, .2f); break;
    }
    if (m->foe == 1000 && d.cloaked && !m->sees && m->lost > .3f && m->lost < .3f + dt * 2 && l < 30 && !m->mounted) { shout(m, H_SAY_BLIND, 1, 4); go(m, P_SPRAY, 1 + rnd() * 2); }
    if ((!m->hold && m->phase != P_SEEK) || m->want < 2) look_at(m, fx, fz, dt);
    if ((m->cool -= dt) > 0) return; m->cool = .15f; const float off = fabsf(wrap(atan2f(dx, -dz) - m->yaw)); if (!shoots || m->once || l > 85 || (off > .4f && !m->hold) || (!m->sees && shoots < 2 && !(m->lost < 1.6f && m->burst)) || (m->hold && m->want > 3 && off > 1.9f)) return;
    if (shoots == 2) { const float a = (rnd() - .5f) * l * .35f; man_shoots(m, fx + a, fy, fz + (rnd() - .5f) * l * .35f, -1); } else man_shoots(m, fx, fy, fz, m->foe); m->burst++; const int n = m->gun == 3 || m->gun == 2 ? 1 : 3 + (int)(rnd() * 3); if (m->burst >= n) { m->burst = 0; m->wounded = 0; m->cool = (m->gun == 2 ? 1.2f : m->gun == 3 ? .55f : .55f + l * .008f) + rnd() * (1.1f - .3f * (float)hard); if (++m->threat > (m->gun == 1 ? 7 : 6)) { m->threat = 0; shout(m, H_SAY_RELOAD, .7f, 4); if (!m->hold) play_move(m, MV_RELOAD, 1); m->cool = 2.6f; if (m->tries) go(m, P_COVER, 2.4f); } } else m->cool = m->gun == 3 ? .3f : .1f;
}
static void ride(int car, int who);
static void man_frame(Man *m, float dt) {
    if (m->state == A_OFF) return;
    m->t += dt; m->anim_t += dt; m->old_t += dt; if (m->blend > 0) m->blend -= dt; if (m->flinch > 0) m->flinch -= dt; m->want = 0; m->vx = m->vz = 0;
    const float px = g.x - m->x, pz = g.z - m->z, far = sqrtf(px * px + pz * pz); const int me = (int)(m - men);
    if (m->state == A_DEAD) { const float h = far < 80 && m->t < 2 ? demo_floor(m->x, m->y, m->z, .5f, NULL) : m->y; if (m->y > h) { m->vy -= 12 * dt; m->y = fmaxf(h, m->y + m->vy * dt); } return; }
    if (m->state == A_RIDE) { ride(m->car, me); }
    if (far > 240 && m->state == A_IDLE) return;         /* nobody is there to see it */
    /* what he knows of the player, or of the friends of the player */
    if (!m->friend_ && !m->ignore && (m->step -= dt) <= 0) {
        const float long_ = m->step = far < 60 ? .16f : .35f; const float to = atan2f(px, -pz), off = fabsf(wrap(to - m->yaw)); float see = 0; m->sees = 0;
        const float range = m->sight * (m->state == A_FIGHT ? 1.35f : 1) * (d.clock > 6.5f && d.clock < 19 ? 1 : .7f) * m->sense; if (far < range && (off < .75f || (off < 2.1f && far < range * .45f) || far < 2.5f) && g.state == G_PLAY && !d.film_eye) {
            const float hide = d.cloaked ? (far < 4 ? .5f : .04f) : 1, low = d.car >= 0 ? 1.4f : d.prone ? .35f : g.low ? .6f : 1; if (hide > .1f || far < 4) if (sees(m, g.x, g.y + g.eye * .85f, g.z, range + 5)) { const float v = sqrtf(g.vx * g.vx + g.vz * g.vz); see = hide * low * (off < .75f ? 1 : .5f) * (.6f + v * .08f) * (1.25f - far / range); m->sees = see > .05f; } }
        if (see > 0) { m->aware = fminf(1.2f, m->aware + see * long_ * (2.2f + (float)hard * .8f)); if (m->sees) { m->seenx = g.x; m->seenz = g.z; } } else m->aware = fmaxf(0, m->aware - long_ * .12f);
        if (m->aware > 1 && m->sees) { if (m->state != A_FIGHT) { g.events |= E_ALERT; shout(m, H_SAY_CONTACT, 1, 4); fights(m, 1000, g.x, g.z); warn_group(m, 1000, g.x, g.z); } m->foe = 1000; } else if (m->aware > .45f && m->sees && m->state == A_IDLE) { m->state = A_SUSPECT; m->t = 0; m->threat = 0; go(m, 0, .4f + rnd() * .6f); shout(m, H_SAY_SEE, .9f, 5); group_alarm(m->group, 1); }
        if (m->state != A_FIGHT) { const int i = (int)(rnd() * (float)d.nman); Man *w = &men[i < d.nman ? i : 0]; if (w->state == A_DEAD && !w->found && !w->friend_) { const float x = w->x - m->x, z = w->z - m->z; if (x * x + z * z < 22 * 22 && fabsf(wrap(atan2f(x, -z) - m->yaw)) < 1.2f && sees(m, w->x, w->y + .4f, w->z, 24)) { w->found = 1; shout(m, H_SAY_BODY, 1, 5); m->state = A_SUSPECT; m->threat = 1; m->t = 0; m->seenx = w->x; m->seenz = w->z; m->aware = .7f; go(m, 0, .5f); group_alarm(m->group, 1); } } }        /* somebody lies there */
        if (m->aware > d.alarm) d.alarm = m->aware;
        if (!m->sees && m->state != A_FIGHT) for (int i = 0; i < d.nman; i++) if (men[i].friend_ && men[i].state != A_OFF && men[i].state != A_ORDER) { const float x = men[i].x - m->x, z = men[i].z - m->z; if (x * x + z * z < 35 * 35 && men[i].state == A_FIGHT && sees(m, men[i].x, men[i].y + 1.3f, men[i].z, 40)) { fights(m, i, men[i].x, men[i].z); break; } }
    } else if (m->friend_ && (m->step -= dt) <= 0) {     /* friends shoot at who fights */
        m->step = .5f; if (m->state != A_ORDER && m->state != A_RIDE) { int best = -1; float near = 45; for (int i = 0; i < d.nman; i++) if (!men[i].friend_ && men[i].state == A_FIGHT) { const float x = men[i].x - m->x, z = men[i].z - m->z, l = sqrtf(x * x + z * z); if (l < near && sees(m, men[i].x, men[i].y + 1.2f, men[i].z, 50)) { near = l; best = i; } } m->sees = best >= 0; if (best >= 0) { if (m->state != A_FIGHT) { m->state = A_FIGHT; m->t = 0; } m->foe = (int16_t)best; m->seenx = men[best].x; m->seenz = men[best].z; } else if (m->state == A_FIGHT) m->state = m->leader ? A_FOLLOW : A_IDLE; }
    }
    switch (m->state) {
    case A_IDLE: if (!m->friend_ && far < 25 && (m->peace -= dt) < 0) { m->peace = 14 + rnd() * 24; for (int i = 0; i < d.nman; i++) if (i != me && men[i].state == A_IDLE && !men[i].friend_ && (men[i].x - m->x) * (men[i].x - m->x) + (men[i].z - m->z) * (men[i].z - m->z) < 64) { shout(m, H_SAY_CHAT, .8f, 9); break; } } if (m->looktime > 0) { m->looktime -= dt; look_at(m, m->lookx, m->lookz, dt); } break;
    case A_ORDER: {
        const int kind = m->orderport; if (kind == 2) { if (m->t > m->speed) { m->state = A_IDLE; done(m); } else if (m->looktime > 0) look_at(m, m->lookx, m->lookz, dt); break; }      /* wait */
        if (kind == 3) { look_at(m, m->lookx, m->lookz, dt); if ((m->cool -= dt) <= 0 && m->t > .4f) { man_shoots(m, m->lookx, m->vy, m->lookz, -1); m->cool = m->burst++ % 5 == 4 ? .8f : .11f; } if (m->t > m->speed) { m->vy = 0; m->state = A_IDLE; done(m); } break; }
        if (kind == 4 && m->way >= 0) { const Area *a = &areas[m->way]; const float *p = points + 2 * (a->first + (uint32_t)m->wayat); if (steer(m, p[0], p[1], m->speed, dt)) { if (++m->wayat >= a->many) { m->way = -1; m->state = A_IDLE; done(m); } } break; }
        if (steer(m, m->tx, m->tz, m->speed, dt)) { m->state = m->friend_ && m->leader ? A_FOLLOW : A_IDLE; done(m); } break; }
    case A_SUSPECT: suspects(m, dt); break;
    case A_SEARCH: seeks(m, dt); break;
    case A_FOLLOW: { float x = g.x, z = g.z; if (m->leader > 0 && m->leader <= d.nman) { x = men[m->leader - 1].x; z = men[m->leader - 1].z; } const float l = (x - m->x) * (x - m->x) + (z - m->z) * (z - m->z); if (l > 60 * 60 && !d.film_eye) { const float a = g.yaw + PI, tx = x + sinf(a) * 14, tz = z - cosf(a) * 14; if (demo_can_walk(tx, tz)) { m->x = tx; m->z = tz; m->y = ground(tx, tz); m->npath = 0; } } else if (l > 8 * 8 || (m->hold && l > 4 * 4)) { m->hold = 1; steer(m, x, z, l > 18 * 18 ? 6 : l > 11 * 11 ? 4.2f : 1.9f, dt); } else { m->hold = 0; look_at(m, m->x + (m->x - x), m->z + (m->z - z), dt * .2f); } break; }
    case A_FIGHT: fight(m, me, dt); break;
    default: break;
    }
    /* on the ground */
    if (m->state != A_RIDE) { if (far < 70 || m->want > 0) { const int k = (int)(g.t * 15) + me; static float h_[NMAN]; if (far < 45 || k % 4 == 0 || fabsf(h_[me] - m->y) > 3) h_[me] = far < 120 ? demo_floor(m->x, m->y, m->z, .8f, NULL) : ground(m->x, m->z); const float h = fmaxf(h_[me], -1.2f); m->y += clampf(h - m->y, -6 * dt, 7 * dt); } }
    /* how it looks */
    if (m->once) { const Move *q = &d.moves[m->anim]; if (m->anim_t * q->rate >= (float)q->many - 1) m->once = 0; else return; }
    const float v = sqrtf(m->vx * m->vx + m->vz * m->vz), ahead = m->vx * sinf(m->yaw) - m->vz * cosf(m->yaw), side = m->vx * cosf(m->yaw) + m->vz * sinf(m->yaw); const int armed = m->state == A_FIGHT || m->state == A_SEARCH || m->state == A_SUSPECT || (m->state == A_ORDER && m->orderport == 3) || (m->friend_ && m->state != A_IDLE); int k;
    if (m->state == A_RIDE) k = MV_DRINK; else if (m->y < -.9f && v > .2f) k = MV_SWIM; else if (v > 3) k = MV_RUN; else if (v > .25f) k = m->stance == 1 ? MV_CWALK : !armed ? MV_WALK : fabsf(side) > fabsf(ahead) ? (side > 0 ? MV_ARIGHT : MV_ALEFT) : ahead < 0 ? MV_ABACK : MV_AWALK; else k = m->stance == 2 ? MV_PRONE : m->stance == 1 ? MV_CROUCH : armed ? MV_AIM : MV_IDLE;
    play_move(m, k, 0); if (v > .25f && d.moves[k].way > .3f) m->anim_t += dt * (clampf(v / d.moves[k].way, .5f, 2.2f) - 1);
}

/* ------------------------------------------------------- cars and boats */
static float car_speed[64]; static int16_t cars[64]; static int ncar;
static int car_number(int t) { for (int i = 0; i < ncar; i++) if (cars[i] == t) return i; return -1; }
static void car_moves(int t, float turn, float gas, float dt) {
    const int k = car_number(t); if (k < 0 || value(t, 0, 0) <= 0) return; Thing *q = &d.things[t]; const Mesh *mesh = demo_mesh(q->model); const int boat = q->kind == C_BOAT; float *v = &car_speed[k]; const float top = boat ? 17 : 19; *v += gas * (boat ? 7 : 9) * dt; *v -= *v * dt * (gas == 0 ? 1.2f : .35f); *v = clampf(*v, -6, top);
    float yaw = atan2f(-q->m[2], q->m[10]); yaw = wrap(yaw + turn * dt * clampf(*v * .22f, -1, 1) * (boat ? 1.1f : 1.4f)); const float s = sinf(yaw), c = cosf(yaw); float p[3] = { q->m[3] + s * *v * dt, q->m[7] + 1.1f, q->m[11] - c * *v * dt }; const float long_ = mesh->half[2] * .75f, wide = mesh->half[0] * .8f;
    float hit = 0; for (int e = -1; e < 2; e += 2) { float a[3] = { p[0] + s * long_ * (float)e, p[1], p[2] - c * long_ * (float)e }; const float bx = a[0], bz = a[2]; push(a, wide, t); plants_near(&a[0], &a[2], p[1], wide * .7f, 1); if (a[0] != bx || a[2] != bz) { hit += fabsf(*v); p[0] += a[0] - bx; p[2] += a[2] - bz; } }
    if (hit > 6 && t == d.car) { hurt_player(hit * .5f, s, -c); g.events |= E_CLINK; own(H_HIT_METAL, 1); } if (hit > 0) *v *= .4f;
    const float h = ground(p[0], p[2]); if (boat ? h > -.7f : h < -.9f) { *v *= -.3f; p[0] = q->m[3]; p[2] = q->m[11]; }
    float up[3] = { 0, 1, 0 }, y; if (boat) { y = .1f + .05f * sinf(g.t * 1.4f); up[0] = .03f * sinf(g.t); up[2] = .03f * cosf(g.t * 1.2f); } else { const float a = ground(p[0] + s * long_, p[2] - c * long_), b = ground(p[0] - s * long_, p[2] + c * long_), e = ground(p[0] + c * wide, p[2] + s * wide), f = ground(p[0] - c * wide, p[2] - s * wide), fy = (a - b) / (2 * long_), ry = (e - f) / (2 * wide); y = (a + b + e + f) * .25f; up[0] = -s * fy - c * ry; up[2] = c * fy - s * ry; const float l = 1 / sqrtf(up[0] * up[0] + 1 + up[2] * up[2]); up[0] *= l; up[1] = l; up[2] *= l; }
    float r[3] = { c, 0, s }, f[3]; const float w = r[0] * up[0] + r[2] * up[2]; r[0] -= up[0] * w; r[1] -= up[1] * w; r[2] -= up[2] * w; f[0] = r[1] * up[2] - r[2] * up[1]; f[1] = r[2] * up[0] - r[0] * up[2]; f[2] = r[0] * up[1] - r[1] * up[0];
    for (int i = 0; i < 3; i++) { q->m[4 * i] = r[i]; q->m[4 * i + 1] = up[i]; q->m[4 * i + 2] = f[i]; } q->m[3] = p[0]; q->m[7] += clampf(y - q->m[7], -9 * dt, 9 * dt); if (fabsf(q->m[7] - y) < .05f || boat) q->m[7] = y; q->m[11] = p[2]; moves_now(t);
    if (fabsf(*v) > 5) for (int i = 0; i < d.nman; i++) { Man *m = &men[i]; if (m->state == A_DEAD || m->state == A_OFF || m->state == A_RIDE) continue; const float dx = m->x - p[0], dz = m->z - p[2]; if (dx * dx + dz * dz < 2.2f * 2.2f) hurt_man(m, fabsf(*v) * 14, p[0], p[2], t == d.car); }
}
static void ride(int car, int who) {
    Man *m = &men[who]; if (car < 0 || value(car, 0, 0) <= 0) { m->state = A_IDLE; if (car >= 0) hurt_man(m, 999, g.x, g.z, 1); m->car = -1; return; }
    const Thing *q = &d.things[car]; const float side = m->mounted ? 0 : (m->wayat & 1) ? .45f : -.45f; m->x = q->m[3] + q->m[0] * side; m->y = q->m[7] + (m->mounted ? .9f : .25f); m->z = q->m[11] + q->m[8] * side; if (!m->mounted) m->yaw = atan2f(-q->m[2], q->m[10]);
    if (m->orderport && m->order >= 0) { const float dx = m->tx - m->x, dz = m->tz - m->z, l = sqrtf(dx * dx + dz * dz), a = wrap(atan2f(dx, -dz) - atan2f(-q->m[2], q->m[10])); if (l < 7) { car_moves(car, 0, -car_speed[car_number(car) < 0 ? 0 : car_number(car)] * .5f, .05f); if (m->way >= 0) { const Area *w = &areas[m->way]; if (++m->wayat < w->many) { m->tx = points[2 * (w->first + (uint32_t)m->wayat)]; m->tz = points[2 * (w->first + (uint32_t)m->wayat) + 1]; return; } m->way = -1; } m->orderport = 0; done(m); } else car_moves(car, clampf(a * 2, -1, 1), fabsf(a) > 1.2f ? .35f : .8f, .033f); }
}

/* ------------------------------------------------------------ player */
static float reach_used(void) {                          /* what is there to be used */
    d.use = -1; if (d.car >= 0) { d.use = d.car; return 0; } float best = 3.2f; for (int t = 0; t < d.nthing; t++) { const Thing *q = &d.things[t]; if (GONE(t) || (q->kind != C_CAR && q->kind != C_BOAT && q->kind != C_USE && q->kind != C_DOOR && q->kind != C_PICKUP)) continue; if ((q->kind == C_CAR || q->kind == C_BOAT) && (value(t, 0, 0) <= 0 || value(t, 2, 0) != 0)) continue; if (q->kind == C_USE && value(t, 0, 1) == 0) continue;
        const Ball *b = &d.balls[t]; const float dx = b->x - g.x, dy = b->y - g.y - 1, dz = b->z - g.z; float l = sqrtf(dx * dx + dy * dy + dz * dz); if (q->kind == C_CAR || q->kind == C_BOAT) l -= b->r * .75f; if (l < best && (l < 1 || (dx * sinf(g.yaw) - dz * cosf(g.yaw)) > 0)) { best = l; d.use = t; } }
    return best;
}
static void note(int text, float time) { const char *t = strstr(demo_text(text), "[ "); if (t && t[2] >= 'a' && t[2] <= 'z') return; d.note = text; d.note_t = time; }        /* a key that has no button here: nothing to teach */
static void take(int t) {
    const int k = (int)value(t, 0, 0); g.events |= E_PICK; own(H_PICK, .8f); d.shown[t] &= (uint8_t)~1; if (k < 4) { if (d.have[k]) d.spare[k] += (int)tools[k].clip; else { d.have[k] = 1; d.spare[k] += 2 * (int)tools[k].clip; g.clip[k] = (int)tools[k].clip; g.tool = k; } } else if (k == 9) d.nades += 2; else for (int i = 0; i < 4; i++) if (d.have[i]) d.spare[i] += (int)tools[i].clip * 2; if (k < 2 || k > 9) d.shells = d.shells < 8 ? d.shells + 2 : 10;
}
static void use(void) {
    const int t = d.use; if (t < 0) return; Thing *q = &d.things[t];
    if (q->kind == C_CAR || q->kind == C_BOAT) { if (d.car >= 0) { const float *m = q->m, s = demo_mesh(q->model)->half[0] + .8f; d.car = -1; g.x = m[3] - m[0] * s; g.z = m[11] - m[8] * s; g.y = fmaxf(demo_floor(g.x, m[7] + .5f, g.z, 1, NULL), -1.2f); g.vx = g.vz = 0; story_kind(S_GAME_ACTORSENSOR, -1, I_EXITVEHICLE, (float)(t + 1)); story_kind(S_VEHICLE_VEHICLEPASSENGER, t, I_ACTOROUT, WHO_PLAYER); } else { for (int i = 0; i < d.nman; i++) if (men[i].car == t && men[i].state == A_RIDE && !men[i].friend_) return; d.car = t; g.low = d.prone = 0; g.yaw = atan2f(-q->m[2], q->m[10]); story_kind(S_GAME_ACTORSENSOR, -1, I_ENTERVEHICLE, (float)(t + 1)); story_kind(S_VEHICLE_VEHICLEPASSENGER, t, I_ACTORIN, WHO_PLAYER); } g.events |= E_LOAD; own(H_SELECT, .7f); }
    else if (q->kind == C_USE) { q->group ^= 1; g.events |= E_LOAD; own(H_CLICK, .8f); story_event(t, I_USED, WHO_PLAYER); story_event(t, q->group ? I_TURNEDON : I_TURNEDOFF, 1); }
    else if (q->kind == C_DOOR && value(t, 1, 0) == 0) { q->group ^= 1; const float a = value(t, 0, 1.5f) * (q->group ? 1 : -1), c = cosf(a), s = sinf(a); float n[12]; memcpy(n, q->m, sizeof n); for (int i = 0; i < 3; i++) { n[4 * i] = q->m[4 * i] * c - q->m[4 * i + 2] * s; n[4 * i + 2] = q->m[4 * i] * s + q->m[4 * i + 2] * c; } memcpy(q->m, n, sizeof n); moves_now(t); g.events |= E_LOAD; own(H_HIT_WOOD, .5f); }
    else if (q->kind == C_PICKUP) take(t);
}
static void walk(const DemoPad *q, float dt) {
    const Pad *p = &q->p; g.yaw = wrap(g.yaw + p->turn * (d.zoom > .5f ? .4f : 1)); g.pitch = clampf(g.pitch + p->look * (d.zoom > .5f ? .4f : 1), -1.4f, 1.4f);
    if (d.car >= 0) {                                    /* at the wheel */
        car_moves(d.car, p->movex, p->movez, dt); const Thing *c = &d.things[d.car]; const Mesh *m = demo_mesh(c->model); static float was; static int at = -1; const float yaw = atan2f(-c->m[2], c->m[10]); if (at != d.car) { at = d.car; was = yaw; } g.yaw = wrap(g.yaw + wrap(yaw - was)); was = yaw; const int k = car_number(d.car); g.vx = c->m[2] * -(k >= 0 ? car_speed[k] : 0); g.vz = c->m[10] * -(k >= 0 ? car_speed[k] : 0);
        g.x = c->m[3]; g.y = c->m[7] + m->half[1] * .9f - 1; g.z = c->m[11]; g.eye = 1.65f; g.ground = 1; g.events |= E_ENGINE; return;
    }
    if (p->crouch) { if (d.prone) { d.prone = 0; g.low = 1; } else if (g.low) d.prone = 1; else g.low = 1; }
    const float land_y = ground(g.x, g.z), floor_ = demo_floor(g.x, g.y, g.z, .65f, NULL); d.swim = floor_ < -1.25f && g.y < -.9f; if (d.swim) g.low = d.prone = 0;
    float mx = p->movex, mz = p->movez; const float l = sqrtf(mx * mx + mz * mz); if (l > 1) { mx /= l; mz /= l; }
    const int fast = d.suit == SUIT_SPEED && d.energy > 1, run = p->run && mz > .3f && !d.swim; if (run) { g.low = d.prone = 0; if (fast && l > .1f) { d.energy -= 26 * dt; d.tired = .8f; } }
    const float speed = d.swim ? (fast ? 5 : 3) : d.prone ? 1.1f : g.low ? 2.3f : run ? (fast ? 14 : 7.2f) : (fast ? 5.6f : 4.6f) * (d.zoom > .5f ? .55f : 1), s = sinf(g.yaw), c = cosf(g.yaw), wx = (c * mx + s * mz) * speed, wz = (s * mx - c * mz) * speed, k = fminf(1, dt * (g.ground || d.swim ? 11 : 2)); g.vx += (wx - g.vx) * k; g.vz += (wz - g.vz) * k;
    const float ox = g.x, oz = g.z; int steps = (int)(sqrtf(g.vx * g.vx + g.vz * g.vz) * dt / .25f) + 1; if (steps > 6) steps = 6; const float r = .34f; for (int i = 0; i < steps; i++) {
        float nx = g.x + g.vx * dt / (float)steps, nz = g.z + g.vz * dt / (float)steps; const float h0 = fmaxf(ground(g.x, g.z), g.y - .3f); const float dx = nx - g.x, dz = nz - g.z, far = sqrtf(dx * dx + dz * dz); if (far > 1e-5f && !d.swim && g.y < land_y + .4f) { const float ux = dx / far * .6f, uz = dz / far * .6f; if (ground(g.x + ux, g.z + uz) - h0 > .72f && demo_floor(g.x + ux, g.y, g.z + uz, .65f, NULL) - g.y > .6f) { if (ground(g.x + ux, g.z) - h0 <= fabsf(ux) * 1.2f) nz = g.z; else if (ground(g.x, g.z + uz) - h0 <= fabsf(uz) * 1.2f) nx = g.x; else { nx = g.x; nz = g.z; } } }
        plants_near(&nx, &nz, g.y, r, 1); const float low = d.prone ? .45f : .8f, high = d.prone ? 0 : g.low ? 1.05f : 1.5f; float a[3] = { nx, g.y + low, nz }; for (int n = 0; n < 2; n++) if (!push(a, r, -1)) break; if (high > 0) { a[1] = g.y + high; for (int n = 0; n < 2; n++) if (!push(a, r, -1)) break; } g.x = clampf(a[0], 4, land.size - 4); g.z = clampf(a[2], 4, land.size - 4);
        for (int n = 0; n < d.nman; n++) { const Man *m = &men[n]; if (m->state == A_OFF || m->state == A_DEAD || m->state == A_RIDE) continue; const float ex = g.x - m->x, ez = g.z - m->z, e = ex * ex + ez * ez; if (e < .5f && e > 1e-6f && fabsf(m->y - g.y) < 1.6f) { const float f = .707f / sqrtf(e); g.x = m->x + ex * f; g.z = m->z + ez * f; } } }
    const float h = demo_floor(g.x, g.y, g.z, .65f, NULL);
    if (d.swim) { g.y += (-1.35f - g.y) * fminf(1, 4 * dt); g.vy = 0; g.ground = 0; if (h > -1.2f) { g.y = h; g.ground = 1; } if (h > g.y) g.y = h; if (l > .1f) { static float splash; if ((splash += dt) > .5f) { splash = 0; g.events |= E_SPLASH; own(H_SWIM, .7f); bit(B_SPLASH, g.x, .05f, g.z, 0, .4f, 0, .8f, .4f, .8f, 0x70e8f4ff); } } }
    else {
        if (g.ground && p->jump) { const int strong = d.suit == SUIT_STRENGTH && d.energy > 20; if (d.prone || g.low) { g.low = d.prone = 0; } else { g.vy = strong ? 9.2f : 5.4f; if (strong) { d.energy -= 20; d.tired = 1; } g.ground = 0; } }
        if (g.ground) { if (g.y - h > .55f) { g.ground = 0; g.vy = 0; } else g.y = h; }
        if (!g.ground) { g.vy = fmaxf(g.vy - 14 * dt, -55); if (g.vy > 0) { const float o[3] = { g.x, g.y + 1.2f, g.z }, v[3] = { 0, 1, 0 }; if (ray_things(o, v, .7f + g.vy * dt, NULL, NULL, -1) < .7f + g.vy * dt) g.vy = 0; } g.y += g.vy * dt; if (g.y <= h) { const float hard_ = d.suit == SUIT_STRENGTH || d.suit == SUIT_ARMOUR ? 17 : 14; if (g.vy < -hard_ && h > -.8f && g.t > d.safe) hurt_player((-g.vy - hard_) * 7, 0, 1); if (h < -.8f && g.vy < -3) { g.events |= E_SPLASH; own(H_SPLASH, .9f); } else own(H_LAND, clampf(-g.vy * .1f, .2f, 1)); g.y = fmaxf(h, -1.35f); g.vy = 0; g.ground = 1; g.events |= E_STEP; } else if (g.y < -1.3f && h < -1.3f) { g.events |= E_SPLASH; own(H_SPLASH, .9f); g.y = -1.35f; g.vy = 0; } } }
    const float went = sqrtf((g.x - ox) * (g.x - ox) + (g.z - oz) * (g.z - oz)), was = g.bob; if (g.ground) g.bob += went * 1.5f; if (!d.swim && !d.prone && (int)(was / PI) != (int)(g.bob / PI)) { g.events |= E_STEP; int on; demo_floor(g.x, g.y, g.z, .4f, &on); own(H_STEP_SAND + feels(g.x, g.y, g.z, on), g.low ? .35f : run ? 1 : .65f); if (run) noise(g.x, g.z, fast ? 14 : 10, -1); }
    g.eye += ((d.prone ? .42f : g.low ? 1.02f : 1.68f) - g.eye) * fminf(1, dt * 8);
}
/* who is looked at for a moment through a glass stays on the radar */
static void spots(const float *e, const float *f, float dt) {
    if (!d.glass && !(d.zoom > .8f && d.part[g.tool] & 48)) return; static int turn; for (int n = 0; n < 6 && n < d.nman; n++) { turn = (turn + 1) % d.nman; Man *m = &men[turn]; if (m->tag || m->state == A_OFF || m->state == A_DEAD || m->friend_) continue; const float x = m->x - e[0], y = m->y + 1.1f - e[1], z = m->z - e[2], l = sqrtf(x * x + y * y + z * z) + .01f; if (l > 400 || (x * f[0] + y * f[1] + z * f[2]) / l < cosf(.16f / demo_magnifies())) { m->seen_by = 0; continue; }
        const float v[3] = { x / l, y / l, z / l }; if (demo_ray(e, v, l - .6f, NULL, NULL) < l - .7f) continue; m->seen_by += dt * (float)d.nman / 6; if (m->seen_by > .45f) { m->tag = 1; own(H_TAGGED, .8f); } }
}
static void bang(const DemoPad *q, float dt) {
    const Pad *p = &q->p; const Tool *t = &tools[g.tool]; int *clip = &g.clip[g.tool], *spare = &d.spare[g.tool]; g.cool = fmaxf(-dt, g.cool - dt); g.kick *= fmaxf(0, 1 - dt * 10); d.spread = fmaxf(0, d.spread - dt * 2.4f); if (d.rounds > 0 && (g.load > 0 || g.clip[g.tool] <= 0)) d.rounds = 0; if (d.mode[g.tool] > 1 && !(d.part[g.tool] & 8)) d.mode[g.tool] = 0; const int tube = d.mode[g.tool] == 2, fire = (p->fire && ((t->automatic && !d.mode[g.tool]) || !g.held)) || d.rounds > 0; if (!p->fire) { if (g.held && d.tail > 2.5f && g.load <= 0) own(H_TAIL, .7f); d.tail = 0; g.held = 0; }
    const int fits = demo_fits(g.tool), low = d.part[g.tool] & 1 & fits, single = d.mode[g.tool], burst_ = g.tool == 3 && single; d.hand_t += dt / fmaxf(guns && guns[g.tool].mesh[0] >= 0 && d.hand != HM_LOAD ? guns[g.tool].moves[d.hand].len : t->reload, .05f); if (d.hand_t >= 1) { d.hand = HM_IDLE; d.hand_t = 0; }
    if (q->fit && g.load <= 0 && fits & q->fit) {        /* 2, 4: the next of those that go to the same place */
        int *o = &d.part[g.tool]; const int was = *o; static const int tops[4] = { 0, 2, 16, 32 }, sides[3] = { 0, 4, 64 }; const int top = q->fit == 2, all = top ? 50 : 68, n = top ? 4 : 3; const int *w = top ? tops : sides;
        if (top || q->fit == 4) { int k = 0; while (k < n && w[k] != (*o & all)) k++; do k = (k + 1) % n; while (w[k] && !(fits & w[k])); *o = (*o & ~all) | w[k]; d.stage = 0; } else *o ^= q->fit;
        own(q->fit == 4 ? H_CLICK : H_ATTACH, .8f); d.hand = HM_MODE; d.hand_t = 0; g.cool = .5f; g.held = 1; if (*o & ~was) story_kind(S_WEAPON_ACCESSORYCHANGED, -1, I_ACCESSORYADDED, 1); }
    if (q->mode && g.load <= 0) { d.mode[g.tool] = (d.mode[g.tool] + 1) % (d.part[g.tool] & 8 ? 3 : 2); own(H_MODE, .9f); d.hand = HM_MODE; d.hand_t = 0; g.cool = .3f; g.held = 1; }
    if (q->night) { d.night ^= 1; own(d.night ? H_NIGHT_ON : H_NIGHT_OFF, .9f); if (!d.night) story_kind(S_HUD_NIGHTVISION, -1, I_DEACTIVATED, 1); }
    if (d.swim || d.car >= 0) d.glass = 0; else if (q->glass) { d.glass ^= 1; d.stage = 0; d.steady = 0; own(d.glass ? H_GLASS_ON : H_GLASS_OFF, .8f); g.held = 1; }
    if (q->zoom && (d.glass || (d.zoom > .5f && d.part[g.tool] & 32))) { d.stage = (d.stage + 1) % (d.glass ? 3 : 2); d.steady = 0; own(H_ZOOM, .8f); } if (!d.glass && d.zoom < .1f) d.steady = 0; else if (g.vx * g.vx + g.vz * g.vz < .2f) d.steady = fminf(d.steady + dt, 1.5f); else d.steady = 0;
    d.zoom += ((q->aim && g.load <= 0 && !d.glass ? 1 : 0) - d.zoom) * fminf(1, dt * 9);
    if (p->next) { d.glass = 0; for (int i = 1; i < 4; i++) { const int k = (g.tool + i) & 3; if (d.have[k]) { g.tool = k; g.load = 0; g.cool = .55f; g.held = 1; d.rounds = 0; g.events |= E_TOOL; own(H_SELECT, .8f); d.hand = HM_SELECT; d.hand_t = 0; return; } } }
    if (g.load > 0) { g.load -= dt; if (g.load <= 0) { const int n = (int)t->clip - *clip, m = n < *spare ? n : *spare; *clip += m; *spare -= m; } } else if (*spare > 0 && ((p->load && *clip < (int)t->clip) || (*clip == 0 && p->fire))) { g.load = t->reload; g.events |= E_LOAD; own(H_LOAD_SCAR + g.tool, .9f); d.hand = HM_LOAD; d.hand_t = 0; } else if (p->fire && !*clip && !g.held) { g.held = 1; g.events |= E_EMPTY; own(H_DRY, .8f); }
    if (q->nade && d.nades > 0) for (int i = 0; i < NNADE; i++) if (!nades[i].live) { const float cp = cosf(g.pitch), v = d.suit == SUIT_STRENGTH ? 24 : 15; nades[i] = (Nade){ g.x, g.y + g.eye - .1f, g.z, sinf(g.yaw) * cp * v + g.vx, sinf(g.pitch) * v + 3, -cosf(g.yaw) * cp * v + g.vz, 3.2f, 1, 1, 0 }; d.nades--; g.events |= E_TOOL; own(H_THROW, .8f); break; }
    float sx, sy; demo_sway(&sx, &sy); const float cp = cosf(g.pitch + sy), f[3] = { sinf(g.yaw + sx) * cp, sinf(g.pitch + sy), -cosf(g.yaw + sx) * cp }, e[3] = { g.x, g.y + g.eye, g.z };
    spots(e, f, dt);
    if (q->melee && g.cool <= 0) { g.cool = .7f; g.kick = 2; g.events |= E_KNIFE; own(H_KNIFE, .8f); d.hand = HM_MELEE; d.hand_t = 0; const int strong = d.suit == SUIT_STRENGTH && d.energy > 15; if (strong) { d.energy -= 15; d.tired = 1; } for (int i = 0; i < d.nman; i++) { Man *m = &men[i]; const float x = m->x - g.x, z = m->z - g.z, l = sqrtf(x * x + z * z); if (l < 2.3f && (x * f[0] + z * f[2]) > .5f * l && fabsf(m->y - g.y) < 1.6f) { own(H_PUNCH, .9f); hurt_man(m, strong ? 400 : m->state == A_FIGHT ? 70 : 220, g.x, g.z, 1); } } int k; float n[3]; const float l = demo_ray(e, f, 2.4f, &k, n); if (l < 2.4f) { const float h[3] = { e[0] + f[0] * l, e[1] + f[1] * l, e[2] + f[2] * l }; hit_thing(k, strong ? 260 : 60, h, f); mark(h, n, k); } return; }
    if (d.launch_t > 0) { const float was = d.launch_t; d.launch_t -= dt; if (was > 2.6f && d.launch_t <= 2.6f && d.shells > 0 && tube) { own(H_LOAD_LAUNCHER, .9f); d.hand = HM_RELOAD; d.hand_t = 0; } }
    if (tube) {                                          /* the launcher: one at a time, straight on and with a curve */
        if (!p->fire || g.held || g.load > 0 || g.cool > 0 || d.launch_t > 0 || d.glass) return; g.held = 1; if (d.shells <= 0) { own(H_DRY, .8f); return; }
        for (int i = 0; i < NNADE; i++) if (!nades[i].live) { nades[i] = (Nade){ e[0] - f[2] * .1f, e[1] - .1f, e[2] + f[0] * .1f, f[0] * 60, f[1] * 60 + 1.2f, f[2] * 60, 5, 1, 1, 1 }; d.shells--; d.launch_t = 3.2f; own(H_LAUNCH, 1); d.hand = HM_LAUNCH; d.hand_t = 0; g.kick = 2; g.events |= E_SHOT; noise(g.x, g.z, 60, 1000); if (d.suit == SUIT_CLOAK) { d.energy = 0; d.tired = 1; } break; }
        return; }
    if (!fire || g.load > 0 || g.cool > 0 || *clip <= 0 || d.glass) return;
    float a[3] = { f[0], f[1], f[2] }; float much = demo_magnifies(), best = d.zoom > .5f ? 1 - .0018f / (much * much) : .9975f; for (int i = 0; i < d.nman; i++) { const Man *m = &men[i]; if (m->state == A_DEAD || m->state == A_OFF || m->friend_) continue; const float x = m->x - e[0], y = m->y + (m->stance == 2 ? .3f : m->stance ? .9f : 1.25f) - e[1], z = m->z - e[2], l = sqrtf(x * x + y * y + z * z); if (l > (much > 3 ? 240 : 120) || l < .5f) continue; const float k = (x * f[0] + y * f[1] + z * f[2]) / l; if (k > best) { best = k; a[0] = x / l; a[1] = y / l; a[2] = z / l; } }        /* a thumb is no mouse */
    const float move = sqrtf(g.vx * g.vx + g.vz * g.vz), wide = (t->spread * .5f + .004f + d.spread * .02f + move * .0016f) * (d.zoom > .5f ? d.part[g.tool] & 32 ? .05f : d.part[g.tool] & 16 ? .10f : d.part[g.tool] & 2 & fits ? .18f : .3f : d.part[g.tool] & 64 ? .6f : 1) * (g.tool == 2 && single ? .45f : 1) * (burst_ ? .8f : 1) * (d.prone ? .5f : g.low ? .7f : 1); d.ammo_shot++;
    for (uint32_t n = 0; n < t->shots; n++) {
        float v[3]; for (int k = 0; k < 3; k++) v[k] = a[k] + (rnd() - .5f) * 2 * wide; const float vl = 1 / sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); for (int k = 0; k < 3; k++) v[k] *= vl; int thing; float nn[3] = { 0, 1, 0 }; float len = demo_ray(e, v, 260, &thing, nn); Man *who = NULL; float where = 0;
        for (int i = 0; i < d.nman; i++) { Man *m = &men[i]; if (m->state == A_DEAD || m->state == A_OFF) continue; const float high = m->stance == 2 ? .6f : m->stance ? 1.3f : 1.8f, x = m->x - e[0], z = m->z - e[2], h = v[0] * v[0] + v[2] * v[2], k = h > 1e-6f ? (x * v[0] + z * v[2]) / h : 0; if (k < 0 || k > len) continue; const float dx = e[0] + v[0] * k - m->x, dz = e[2] + v[2] * k - m->z, y = e[1] + v[1] * k - m->y; if (dx * dx + dz * dz < .3f * .3f && y > -.05f && y < high) { len = k; who = m; where = y / high; } }
        shot_trace(e[0] + f[2] * -.12f, e[1] - .12f, e[2] + f[0] * .12f, v, len, 0xffffe0a0); const float h[3] = { e[0] + v[0] * len, e[1] + v[1] * len, e[2] + v[2] * len }; if (who) { hurt_man(who, t->damage * (where > .86f ? 6 : where < .45f ? .7f : 1) * (len > 60 ? .7f : 1), g.x, g.z, 1); for (int k = 0; k < 4; k++) bit(B_BLOOD, h[0], h[1], h[2], (rnd() - .5f) * 2 - v[0], rnd() * 2, (rnd() - .5f) * 2 - v[2], .35f, .07f, .1f, 0xc0701810); } else if (len < 260) { mark(h, nn, thing); hit_thing(thing, t->damage * .8f, h, v); }
        if (len < 260 || who) for (int i = 0; i < d.nman; i++) { Man *m = &men[i]; if (m->friend_ || m->state == A_FIGHT || m->state == A_DEAD || m->state == A_OFF) continue; const float x = m->x - h[0], z = m->z - h[2]; if (x * x + z * z < 6 * 6) { m->seenx = g.x; m->seenz = g.z; fights(m, 1000, g.x, g.z); } }
        for (int i = 0; i < d.nman; i++) { Man *m = &men[i]; if (m->friend_ || m->state != A_FIGHT || m == who) continue; const float x = m->x - e[0], y = m->y + 1.2f - e[1], z = m->z - e[2], k = clampf(x * v[0] + y * v[1] + z * v[2], 0, len), ax = x - v[0] * k, ay = y - v[1] * k, az = z - v[2] * k; if (ax * ax + ay * ay + az * az < 1.6f * 1.6f && rnd() < .35f) ducks(m); } }
    --*clip; if (burst_) { d.rounds = d.rounds > 0 ? d.rounds - 1 : 2; g.cool += d.rounds ? .07f : .35f; } else g.cool += 1 / t->rate * (t->automatic && single ? 1.25f : g.tool == 2 && single ? 1.15f : 1); g.held = 1; d.tail += t->automatic && !single && !low; own((low ? H_SCAR_LOW : H_SCAR) + g.tool, low ? .7f : 1); d.hand = HM_FIRE; d.hand_t = 0; g.kick = fminf(g.kick + (t->automatic ? .45f : 1.4f), 2); d.spread = fminf(d.spread + .35f, 1.5f); g.pitch = clampf(g.pitch + (t->automatic ? .0035f : .012f), -1.4f, 1.4f); g.events |= E_SHOT; noise(g.x, g.z, low ? 14 : 95, 1000); if (d.suit == SUIT_CLOAK) { d.energy = 0; d.tired = 1; }
}
static void suit(const DemoPad *q, float dt) {
    if (q->suit) { d.suit = (q->suit - 1) & 3; g.events |= E_SUIT; own(H_ARMOUR + d.suit, .9f); } if (d.tired > 0) d.tired -= dt; const float v = sqrtf(g.vx * g.vx + g.vz * g.vz); d.cloaked = d.suit == SUIT_CLOAK && d.energy > 0 && d.car < 0; if (d.cloaked) { d.energy -= (2.2f + v * 1.6f) * dt; if (d.energy <= 0) { d.energy = 0; d.suit = SUIT_ARMOUR; g.events |= E_SUIT; d.tired = 2; } } else if (d.tired <= 0) d.energy = fminf(100, d.energy + 22 * dt);
    if (d.energy < 0) d.energy = 0; if (g.state == G_PLAY && g.wait > (d.suit == SUIT_ARMOUR ? 3 : 5)) g.hp = fminf(100, g.hp + (d.suit == SUIT_ARMOUR ? 16 : 9) * dt);
}
static void nades_frame(float dt) {
    for (int i = 0; i < NNADE; i++) { Nade *n = &nades[i]; if (!n->live) continue; n->t -= dt; n->vy -= 9.8f * dt; float v[3] = { n->vx, n->vy, n->vz }; const float s = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + 1e-4f, o[3] = { n->x, n->y, n->z }; for (int k = 0; k < 3; k++) v[k] /= s; float m[3] = { 0, 1, 0 }; const float l = demo_ray(o, v, s * dt + .08f, NULL, m); int man = -1; if (n->flat) for (int j = 0; j < d.nman; j++) { const Man *q = &men[j]; if (q->state == A_OFF || q->state == A_DEAD || (n->mine && q->friend_)) continue; const float x = q->x - o[0], y = q->y + .95f - o[1], z = q->z - o[2], c = clampf(x * v[0] + y * v[1] + z * v[2], 0, fminf(l, s * dt)), ax = x - v[0] * c, ay = y - v[1] * c, az = z - v[2] * c; if (ax * ax + az * az < .2f && fabsf(ay) < 1) man = j; }
        if (n->flat && (man >= 0 || l < s * dt + .08f || n->y < 0 || n->y < ground(n->x, n->z) || n->t <= 0)) { n->live = 0; const float k = l < s * dt + .08f ? l - .15f : 0; demo_boom(n->x + v[0] * k, fmaxf(n->y + v[1] * k, .1f), n->z + v[2] * k, 9, 300, n->mine); continue; }
        if (l < s * dt + .08f) { const float k = n->vx * m[0] + n->vy * m[1] + n->vz * m[2]; n->x += v[0] * (l - .08f); n->y += v[1] * (l - .08f); n->z += v[2] * (l - .08f); if (k < -1.5f) { g.events |= E_CLINK; hear(H_CLINK, .8f, n->x, n->y, n->z); } n->vx = (n->vx - 1.45f * k * m[0]) * .72f; n->vy = (n->vy - 1.45f * k * m[1]) * .72f; n->vz = (n->vz - 1.45f * k * m[2]) * .72f; } else { n->x += n->vx * dt; n->y += n->vy * dt; n->z += n->vz * dt; } const float h = ground(n->x, n->z) + .06f; if (n->y < h) { n->y = h; if (n->vy < 0) n->vy *= -.3f; } if (n->t <= 0) { n->live = 0; demo_boom(n->x, n->y + .2f, n->z, 9, 320, n->mine); } }
}

/* ----------------------------------------------------------- the story */
static Man *man_of(int who) { if (who < 1 || who > d.nthing || d.things[who - 1].kind != C_MAN) return NULL; for (int i = 0; i < d.nman; i++) if (men[i].thing == who - 1) return &men[i]; return NULL; }
void world_place(int who, float *p, float *ahead) {
    float yaw = 0; if (who == WHO_PLAYER) { p[0] = g.x; p[1] = g.y; p[2] = g.z; yaw = g.yaw; } else { const Man *m = man_of(who); if (m && m->state != A_OFF) { p[0] = m->x; p[1] = m->y; p[2] = m->z; yaw = m->yaw; } else if (who > 0 && who <= d.nthing) { const float *q = d.things[who - 1].m; p[0] = q[3]; p[1] = q[7]; p[2] = q[11]; if (ahead) { ahead[0] = -q[2]; ahead[1] = -q[6]; ahead[2] = -q[10]; } return; } else return; }
    if (ahead) { ahead[0] = sinf(yaw); ahead[1] = 0; ahead[2] = -cosf(yaw); }
}
static void man_on(int t, int on) {
    Man *m = man_of(t + 1); if (!m || m->state == A_DEAD) return;
    if (on && m->state == A_OFF) { m->state = m->leader ? A_FOLLOW : A_IDLE; const float *q = d.things[t].m; m->x = q[3]; m->y = q[7]; m->z = q[11]; m->yaw = atan2f(-q[2], q[10]); story_event(t, I_ENABLED, 1); } else if (!on) { m->state = A_OFF; m->car = -1; }
}
static void show(int t, int on) { if (on) d.shown[t] |= 1; else d.shown[t] &= (uint8_t)~1; d.things[t].on = (uint8_t)on; for (int k = 0; k < d.nthing; k++) if (d.things[k].up == t && d.things[k].kind != C_MAN && k != t) { if (on) d.shown[k] |= 1; else d.shown[k] &= (uint8_t)~1; } }
static void order(Man *m, int node, int kind) { if (m->state == A_DEAD || m->state == A_OFF) return; m->order = (int16_t)node; m->orderport = (int16_t)kind; m->way = -1; m->npath = 0; if (m->state != A_RIDE) { if (m->state == A_FIGHT && !m->friend_ && kind != 1 && kind != 4) return; m->state = A_ORDER; } m->t = 0; m->hold = kind == 1; }
static void wait_for(Man *m, int node, float time) { order(m, node, 2); m->speed = time; if (m->state != A_ORDER) { m->order = -1; later(node, fmaxf(time, .3f)); } }
static float pace(float run, int stance, Man *m) { m->stance = (uint8_t)(stance == 1 || stance == 3 ? 1 : 0); return run >= 2 ? 6.2f : run >= 1 ? 4.4f : run <= -1 ? 1 : 1.7f; }
static int way_named(int name) { for (int i = 0; i < narea; i++) if (areas[i].thing == -2 - name) return i; return -1; }
static void leave(int car) { int k = 0; for (int i = 0; i < d.nman; i++) if (men[i].car == car && men[i].state == A_RIDE) { Man *m = &men[i]; const float *q = d.things[car].m, s = (k & 1 ? 2.2f : -2.2f), e = (float)(k / 2) * 1.5f; k++; m->x = q[3] + q[0] * s + q[2] * e; m->z = q[11] + q[8] * s + q[10] * e; m->y = fmaxf(ground(m->x, m->z), -1.2f); m->car = -1; m->state = A_IDLE; m->mounted = 0; story_kind(S_VEHICLE_VEHICLEPASSENGER, car, I_ACTOROUT, (float)(m->thing + 1)); if (alarmed[m->group & 255] > 1) fights(m, 1000, g.x, g.z); } }
static void begin_film(int k, int node) { if (k < 1 || k > nfilm) { story_out(node, I_STARTED, 1); story_out(node, I_DONE, 1); return; } d.film = k; film_node = node; d.film_t = 0; d.film_eye = 0; const Film *f = &films[k - 1]; for (uint32_t i = 0; i < f->many; i++) if (tracks[f->first + i].thing < 0) d.film_eye = 1; story_out(node, I_STARTED, 1); }
static struct { int film, node; float t; } small[6];     /* films without an eye go on beside the game */
static Actor *actor(int t) { for (int i = 0; i < d.nactor; i++) if (d.actors[i].thing == t) return &d.actors[i]; return NULL; }
static void film_at(const Film *f, float t, float was) {
    for (uint32_t i = 0; i < f->many; i++) {
        const Track *q = &tracks[f->first + i]; const Key *k = keys + q->first; uint32_t n = 0; while (n + 1 < q->many && k[n + 1].t <= t) n++;
        const Key *a = &k[n], *b = n + 1 < q->many ? &k[n + 1] : a; const int who = q->thing; float s = b->t > a->t ? clampf((t - a->t) / (b->t - a->t), 0, 1) : 0, v[4] = { 0 };
        if (q->what == K_SAY) { if (a->t <= t && (a->t > was || was <= 0)) { d.said = (int)a->v[0]; d.said_t = a->v[2]; d.say = (int)a->v[1]; } continue; }
        if (q->what == K_EVENT) { for (uint32_t j = 0; j < q->many; j++) if (k[j].t <= t && (k[j].t > was || (was <= 0 && k[j].t <= 0)) && k[j].v[0] < I_PORTS) { const int port = (int)k[j].v[0]; if (d.things[who].kind == C_EFFECT) d.things[who].on = port == I_ENABLE || port == I_ACTIVATE; story_event(who, port, 1); } continue; }
        if (q->what == K_WIDE) { d.fov = a->v[0] + (b->v[0] - a->v[0]) * s; continue; }
        if (q->what == K_SHOWN) { if (a->t <= t) { if (a->v[0] != 0) d.shown[who] |= 1; else d.shown[who] &= (uint8_t)~1; } continue; }
        if (q->what == K_MOVE) { Actor *c = actor(who); if (c && a->v[0] < (float)d.nmove) { c->move = (uint8_t)a->v[0]; c->t = t - a->v[1]; } continue; }
        if (q->what == K_PLACE) { const Key *p = n ? &k[n - 1] : a, *e = n + 2 < q->many ? &k[n + 2] : b; const float gap = b->t - a->t, ga = b->t - p->t, gb = e->t - a->t; for (int c = 0; c < 3; c++) { const float u = ga > 1e-3f ? (b->v[c] - p->v[c]) * gap / ga : 0, w = gb > 1e-3f ? (e->v[c] - a->v[c]) * gap / gb : 0, s2 = s * s, s3 = s2 * s; v[c] = (2 * s3 - 3 * s2 + 1) * a->v[c] + (s3 - 2 * s2 + s) * u + (3 * s2 - 2 * s3) * b->v[c] + (s3 - s2) * w; } }
        else { float dot = 0; for (int c = 0; c < 4; c++) dot += a->v[c] * b->v[c]; float l = 0; for (int c = 0; c < 4; c++) { v[c] = a->v[c] * (1 - s) + (dot < 0 ? -b->v[c] : b->v[c]) * s; l += v[c] * v[c]; } l = 1 / sqrtf(l + 1e-9f); for (int c = 0; c < 4; c++) v[c] *= l; }
        const float x = v[0], y = v[1], z = v[2], w = v[3]; if (who < 0) { if (q->what == K_PLACE) { d.eye[0] = x; d.eye[1] = y; d.eye[2] = z; } else { d.look[0] = -(2 * (x * z + y * w)); d.look[1] = -(2 * (y * z - x * w)); d.look[2] = -(1 - 2 * (x * x + y * y)); d.up[0] = 2 * (x * y - z * w); d.up[1] = 1 - 2 * (x * x + z * z); d.up[2] = 2 * (y * z + x * w); } continue; }
        Man *man = d.things[who].kind == C_MAN ? man_of(who + 1) : NULL; float *m = d.things[who].m; if (q->what == K_PLACE) { m[3] = x; m[7] = y; m[11] = z; if (man && man->state != A_OFF) { man->x = x; man->y = y; man->z = z; } }
        else { const float size = sqrtf(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]), r[9] = { 1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y) }; for (int c = 0; c < 9; c++) m[c / 3 * 4 + c % 3] = r[c] * size; if (man) man->yaw = atan2f(-m[2], m[10]); }
        if (solid(who)) moves_now(who); else ball_of(who); }
}
static void end_film(void) { if (d.film_eye) { d.blur = d.radial = d.dof = d.grain = d.alien = d.rain = d.breath = d.frost = d.dark = 0; d.bright = 1; memset(d.tint, 0, sizeof d.tint); }       /* what was done to the picture was for the film */
    const int n = film_node; film_at(&films[d.film - 1], films[d.film - 1].len + .01f, 1e9f); d.say = d.said_t > 0 ? -1 : 0; d.said_t = 0; d.fov = 0; d.film = 0; d.film_eye = 0; film_node = -1; story_out(n, I_DONE, 1); }
static void films_frame(float dt) {
    if (d.film) { d.film_t += dt; const Film *f = &films[d.film - 1]; if (d.film_t >= f->len) end_film(); else film_at(f, d.film_t, d.film_t - dt); }
    for (int i = 0; i < 6; i++) if (small[i].film) { const Film *f = &films[small[i].film - 1]; small[i].t += dt; film_at(f, fminf(small[i].t, f->len), small[i].t - dt); if (small[i].t >= f->len) { small[i].film = 0; story_out(small[i].node, I_DONE, 1); } }
}
void world_arrive(int node, int kind, int thing, int port, const float *v) {
    const int who = story_who(node, I_ENTITYID); Man *m = man_of(who); const int on = port == I_ENABLE || port == I_SHOW || port == I_ACTIVATE || port == I_SPAWN, off = port == I_DISABLE || port == I_HIDE || port == I_DEACTIVATE; (void)v;
    switch (kind) {
    case S_ENTITY_GRUNT: if (on) man_on(thing, 1); else if (off) man_on(thing, 0); else if (port == I_KILL && m) { const int f = m->friend_; m->friend_ = 0; hurt_man(m, 1e6f, m->x + 1, m->z, 0); m->friend_ = (uint8_t)f; } break;
    case S_ENTITY_AREATRIGGER: case S_ENTITY_PROXIMITYTRIGGER: if (thing >= 0 && (on || off)) { d.things[thing].on = (uint8_t)on; story_out(node, on ? I_ENABLE : I_DISABLE, 1); } break;
    case S_ENTITY_AIREINFORCEMENTSPOT: case S_ENTITY_PARTICLEEFFECT: case S_ENTITY_SPAWNPOINT: if (thing >= 0 && (on || off)) d.things[thing].on = (uint8_t)on; break;
    case S_ENTITY_NONE: case S_ENTITY_VOLUMEOBJECT: case S_ENTITY_ANIMOBJECT: case S_ENTITY_ASIAN_LTV: case S_ENTITY_US_SMALLBOAT: case S_ENTITY_ASIAN_HELICOPTER: case S_ENTITY_SCOUT: if (thing >= 0 && (on || off)) { show(thing, on); if (on) story_out(node, kind == S_ENTITY_SCOUT ? I_ENABLED : I_ENABLE, 1); } break;
    case S_ENTITY_DESTROYABLEOBJECT: if (thing >= 0) { if (port == I_EXPLODE) broken(thing, 0, 1, 0); else if (on || off) show(thing, on); } break;
    case S_ENTITY_INTERACTIVEENTITY: if (thing >= 0) { if (port == I_ENABLEUSABLE) set_value(thing, 0, 1); else if (port == I_DISABLEUSABLE) set_value(thing, 0, 0); else if (port == I_SETPROGRESS) { d.progress = v[0]; d.progress_t = v[0] > 0 && v[0] < 1; } else if (on || off) show(thing, on); } break;
    case S_ENTITY_MISSIONOBJECTIVE: if (thing < 0) break; { Thing *q = &d.things[thing]; const int was = q->group; if (port == I_ACTIVATE || port == I_SILENTACTIVATE) { if (q->group != 1) { q->group = 1; if (port == I_ACTIVATE) { d.goal = thing; note((int)value(thing, 0, 0), 5); g.events |= E_NOTE; own(H_NOTE, .9f); } } } else if (port == I_COMPLETED) q->group = 2; else if (port == I_FAILED) q->group = 3; else if (port == I_DEACTIVATE || port == I_SILENTDEACTIVATE) q->group = 0; if (port == I_COMPLETED && was != 2) { story_out(node, I_COMPLETED, 1); g.events |= E_DONE; own(H_GOAL, 1); } } break;
    case S_ENTITY_BEAMENTITY: if (port == I_BEAM) { const float *p = story_vector(node, I_POSITION), *a = story_vector(node, I_ROTATION); const int w = who ? who : thing + 1; if (p[0] == 0 && p[2] == 0) break; const float yaw = a[0] * a[0] + a[2] * a[2] > .01f ? atan2f(a[0], -a[2]) : 99; if (w == WHO_PLAYER) { g.x = p[0]; g.y = fmaxf(p[1], -1.35f); g.z = p[2]; g.vx = g.vy = g.vz = 0; g.ground = 0; d.safe = g.t + 12; d.car = -1; if (yaw < 9) { g.yaw = yaw; g.pitch = 0; } } else if (w > 0 && w <= d.nthing) { Man *q = man_of(w); float *t = d.things[w - 1].m; t[3] = p[0]; t[7] = p[1]; t[11] = p[2]; if (q) { q->x = p[0]; q->y = p[1]; q->z = p[2]; q->npath = 0; if (yaw < 9) q->yaw = yaw; } if (solid(w - 1)) moves_now(w - 1); else ball_of(w - 1); } story_out(node, I_DONE, 1); } break;
    case S_AI_AIGOTOSPEEDSTANCE: if (port == I_CANCEL) { if (m && m->order == node) { m->order = -1; m->state = A_IDLE; } break; } if (port != I_SINK) break; if (!m || m->state == A_OFF || m->state == A_DEAD) { later(node, 1); break; } { const float *p = story_vector(node, I_POS); order(m, node, 1); m->tx = p[0]; m->tz = p[2]; m->speed = pace(story_number(node, I_RUN, 0), (int)story_number(node, I_STANCE, 0), m); if (p[0] == 0 && p[2] == 0) { m->state = A_IDLE; m->order = -1; later(node, .3f); } else if (m->state != A_ORDER && m->state != A_RIDE) { m->order = -1; later(node, 2); } } break;
    case S_AI_AIFOLLOWPATHSPEEDSTANCE: if (port != I_SINK || !m) break; { const int w = way_named((int)story_number(node, I_TEXT, -1)); if (w < 0) { wait_for(m, node, .5f); break; } order(m, node, 4); m->way = (int16_t)w; m->wayat = 0; m->tx = points[2 * areas[w].first]; m->tz = points[2 * areas[w].first + 1]; m->speed = pace(story_number(node, I_RUN, 0), 0, m); } break;
    case S_AI_AIEXECUTE: if (port != I_SINK) break; if (!m) break; { const float *a = story_vector(node, I_TEXT); const int what = (int)a[0]; switch (what) {
        case 2: m->quiet = 0; m->looktime = 0; wait_for(m, node, .2f); break; case 4: order(m, node, 1); m->speed = 6.2f; { float p[3] = { m->x, 0, m->z }; const int o = (int)story_number(node, I_OBJECTID, 0); if (o) world_place(o, p, NULL); m->tx = p[0]; m->tz = p[2]; } break;
        case 5: case 6: case 14: case 15: order(m, node, 1); m->speed = what == 6 ? 1.7f : 5; { float p[3] = { m->x, 0, m->z }; const int o = (int)story_number(node, I_OBJECTID, 0); if (o) world_place(o, p, NULL); m->tx = p[0]; m->tz = p[2]; } break;
        case 7: { float p[3] = { 0 }; const int o = (int)story_number(node, I_OBJECTID, 0); if (o) { world_place(o, p, NULL); m->lookx = p[0]; m->lookz = p[2]; m->looktime = 3; } wait_for(m, node, a[1] > 900 ? .5f : a[1] > 0 ? a[1] : 2); break; }
        case 8: m->leader = 1000; if (m->state != A_RIDE) m->state = A_FOLLOW; story_out(node, I_SUCCEED, 1); break; case 9: m->leader = 0; if (m->state == A_FOLLOW) m->state = A_IDLE; story_out(node, I_SUCCEED, 1); break; case 12: if (m->car >= 0) leave(m->car); story_out(node, I_SUCCEED, 1); break; case 13: m->stance = 1; wait_for(m, node, .5f); break; default: wait_for(m, node, .4f); } } break;
    case S_AI_AIWEAPONDRAW: case S_AI_AISIGNAL: case S_AI_NONE: case S_AI_AIUSEOBJECT: if (port == I_SINK) { story_out(node, I_SUCCEED, 1); story_out(node, I_DONE, 1); } break;
    case S_AI_AIANIM: if (port == I_SINK) { if (m && m->state != A_OFF && m->state != A_DEAD) play_move(m, MV_SIGNAL, 1); story_out(node, I_SUCCEED, 1); } break;
    case S_AI_AISTANCE: if (port == I_SINK) { if (m) m->stance = (uint8_t)((int)story_number(node, I_STANCE, 0) == 1 ? 1 : (int)story_number(node, I_STANCE, 0) == 0 && 0 ? 2 : 0); story_out(node, I_DONE, 1); story_out(node, I_SUCCEED, 1); } break;
    case S_AI_AISHOOTAT: if (port == I_SINK && m) { const float *p = story_vector(node, I_TARGETPOS); m->lookx = p[0]; m->lookz = p[2]; order(m, node, 3); m->vy = p[1]; m->speed = clampf(story_number(node, I_DURATION, 3), .5f, 20); if (m->state != A_ORDER) m->vy = 0; } break;
    case S_AI_AILOOKAT: if (port == I_SINK && m) { const float *p = story_vector(node, I_POS), *a = story_vector(node, I_DIRECTION); if (p[0] != 0) { m->lookx = p[0]; m->lookz = p[2]; } else { m->lookx = m->x + a[0] * 9; m->lookz = m->z + a[2] * 9; } m->looktime = 2; wait_for(m, node, clampf(story_number(node, I_DURATION, 1), .3f, 8)); } break;
    case S_AI_AIIGNORE: if (m) m->ignore = port == I_IGNORE; break;
    case S_AI_PERCEPTIONSCALE: if (m && port == I_TRIGGER) m->sense = clampf(story_number(node, I_VALUE, 1), 0, 2); break;
    case S_AI_AIFOLLOW: if (port == I_SINK && m) { const int l = (int)story_number(node, I_LEADERID, 0); Man *q = man_of(l); m->leader = (int16_t)(q ? (int)(q - men) + 1 : 1000); m->state = A_FOLLOW; story_out(node, I_SUCCEED, 1); } break;
    case S_AI_AIMERGEGROUPS: if (port == I_SINK) { const int a = (int)story_number(node, I_ID, -1), b = (int)story_number(node, I_TOID, -1); for (int i = 0; i < d.nman; i++) if (men[i].group == a) men[i].group = (int16_t)b; } break;
    case S_VEHICLE_ENTER: if (port == I_SINK && m) { const int c = (int)story_number(node, I_VEHICLEID, 0) - 1; if (c >= 0 && c < d.nthing && (d.things[c].kind == C_CAR || d.things[c].kind == C_BOAT) && m->state != A_OFF && m->state != A_DEAD) { m->state = A_RIDE; m->car = (int16_t)c; m->order = -1; m->orderport = 0; m->wayat = (int16_t)story_number(node, I_SEATNUMBER, 1); m->mounted = m->wayat == 2 && value(c, 1, 0) > 0; story_kind(S_VEHICLE_VEHICLEPASSENGER, c, I_ACTORIN, (float)who); } story_out(node, I_SUCCEED, 1); } break;
    case S_VEHICLE_UNLOAD: if (port == I_SINK) { int c = who - 1; if (m) c = m->car; if (c >= 0 && c < d.nthing) leave(c); story_out(node, I_SUCCEED, 1); } break;
    case S_DIALOG_PLAYDIALOG: if (port == I_PLAY) { const int k = (int)story_number(node, I_TEXT, -1); if (k < 0 || k >= ntalk || !talks[k].many) { story_out(node, I_STARTED, 1); story_out(node, I_DONE, 1); story_out(node, I_DONEFOA, 1); break; } if (d.talk >= 0 && talk_node >= 0) { const int o = talk_node; talk_node = -1; story_out(o, I_ABORTED, 1); story_out(o, I_DONEFOA, 1); } d.talk = k; d.talk_line = (int)clampf(story_number(node, I_STARTLINE, 0), 0, (float)(talks[k].many - 1)); d.talk_t = -lines[talks[k].first + d.talk_line].before; talk_node = node; story_out(node, I_STARTED, 1); } else if (port == I_STOP && talk_node == node) { d.talk = -1; talk_node = -1; d.said_t = 0; d.say = -1; story_out(node, I_ABORTED, 1); story_out(node, I_DONEFOA, 1); } break;
    case S_HUD_OVERLAYMSG: case S_HUD_SHOWHUDMESSAGE: if (port == I_SHOW || port == I_TRIGGER) { note((int)story_number(node, I_TEXT, 0), clampf(story_number(node, I_TIMEOUT, 4), 1, 12)); g.events |= E_NOTE; } else if (port == I_HIDE && d.note == (int)story_number(node, I_TEXT, 0)) d.note_t = 0; break;
    case S_HUD_PROGRESSBAR: if (port == I_PROGRESS) d.progress = v[0]; else if (port == I_SHOW) d.progress_t = 1; else if (port == I_HIDE) d.progress_t = 0; break;
    case S_SYSTEM_SAVEGAME: if (port == I_SAVE && !d.film_eye) { d.save[0] = g.x; d.save[1] = g.y; d.save[2] = g.z; d.save[3] = g.yaw; d.checkpoint++; } break;
    case S_CRYSISFX_SCREENFADER: if (port == I_FADEOUT || port == I_FADEIN) { { const float *q = story_vector(node, I_FADECOLOR); d.fade_white = q[0] > .5f; } d.fade_to = port == I_FADEOUT; d.fade_rate = 1 / fmaxf(story_number(node, I_FADETIME, 1), .05f); if (d.fade_to > 0) story_out(node, I_FADEDOUT, 1); } break;
    case S_IMAGE_FILTERBLUR: case S_IMAGE_FILTERRADIALBLUR: case S_IMAGE_DEPTHOFFIELD: case S_IMAGE_FILTERGRAIN: case S_IMAGE_ALIENINTERFERENCE: case S_IMAGE_RAINDROPS: case S_IMAGE_EFFECTCONDENSATION: case S_IMAGE_EFFECTFROST: case S_IMAGE_COLORCORRECTION: {
        const int is = story_number(node, I_ENABLED, 1) != 0; const float k = is ? clampf(story_number(node, I_VALUE, 1), 0, 10) : 0; switch (kind) {
        case S_IMAGE_FILTERBLUR: d.blur = fminf(k, 3); break; case S_IMAGE_FILTERRADIALBLUR: d.radial = fminf(d.film_eye ? k : fmaxf(k - 1, 0), 2);      /* outside of films 1 is where it comes to rest */ break; case S_IMAGE_DEPTHOFFIELD: d.dof = is && story_number(node, I_ON, 1) != 0 ? fminf(k, 1) : 0; d.dof_at = fmaxf(story_number(node, I_A, 10) + story_number(node, I_B, 10), 2); break; case S_IMAGE_FILTERGRAIN: d.grain = fminf(k, 1); break; case S_IMAGE_ALIENINTERFERENCE: d.alien = fminf(k, 1); break;
        case S_IMAGE_RAINDROPS: d.rain = fminf(k, 1); break; case S_IMAGE_EFFECTCONDENSATION: d.breath = fminf(k, 1); break; case S_IMAGE_EFFECTFROST: d.frost = fminf(k, 1); break;
        default: d.dark = is ? clampf(story_number(node, I_RADIUS, 0), 0, 1) : 0; d.bright = is ? clampf(story_number(node, I_A, 1), 0, 3) : 1; for (int i = 0; i < 3; i++) d.tint[i] = is ? clampf(story_number(node, I_X + i, 0), 0, 1) : 0; } break; }
    case S_HUD_INTERFERENCEEFFECT: if (port == I_TRIGGER) { d.jam = clampf(story_number(node, I_VALUE, 100) * .01f, .3f, 1); d.jam_t = 1.6f; } break;
    case S_HUD_HUDCONTROL: if (port == I_BREAKSEQ || port == I_BOOTSEQ) { d.jam = 1; d.jam_t = port == I_BOOTSEQ ? 2.2f : 1.2f; } if (port == I_HIDE || port == I_BREAKSEQ) d.hud_off = 1; else if (port == I_SHOW || port == I_BOOTSEQ) d.hud_off = 0; break;
    case S_HUD_RADARJAMMER: if (on) d.jammer = node; else if (off && d.jammer == node) d.jammer = -1; break;
    case S_HUD_RADARCONTROL: { const int w = who - 1; if (w < 0) break; uint16_t *l = port == I_ADDTORADAR ? d.marks : d.mates; if (port == I_REMOVETEAMMATE) { for (int i = 0; i < 8; i++) if (l[i] == w) l[i] = 65535; } else if (port == I_ADDTEAMMATE || port == I_ADDTORADAR) for (int i = 0; i < 8; i++) if (l[i] == w || l[i] == 65535) { l[i] = (uint16_t)w; break; } } break;
    case S_AI_AIFORMATION: if (port == I_SINK) { story_out(node, I_SUCCEED, 1); story_out(node, I_DONE, 1); } break;
    case S_CAMERA_VIEWSHAKE: if (port == I_TRIGGER) d.shake = fminf(d.shake + .2f, .5f); break;
    case S_ANIMATIONS_PLAYSEQUENCE: if (port == I_TRIGGER) { const int k = (int)story_number(node, I_TEXT, 0); int eye = 0; if (k > 0 && k <= nfilm) for (uint32_t i = 0; i < films[k - 1].many; i++) if (tracks[films[k - 1].first + i].thing < 0) eye = 1; if (eye) { if (d.film) end_film(); begin_film(k, node); } else { int i = 0; while (i < 6 && small[i].film) i++; story_out(node, I_STARTED, 1); if (i < 6 && k > 0 && k <= nfilm) { small[i].film = k; small[i].node = node; small[i].t = 0; } else story_out(node, I_DONE, 1); } } else if (port == I_STOP) { if (d.film && film_node == node) end_film(); for (int i = 0; i < 6; i++) if (small[i].film && small[i].node == node) small[i].film = 0; } break;
    case S_SOUND_MUSICVOLUME: if (port == I_STARTFADE) { d.mvol_to = clampf(story_number(node, I_TARGETVALUE, 0), 0, 1); d.mvol_rate = 1 / fmaxf(story_number(node, I_FADETIME, 1), .05f); story_out(node, I_DONE, 1); } break;
    case S_ENTITY_MUSICTHEMESELECTOR: if (port == I_SETTHEME) { d.theme = (int)story_number(node, I_TEXT, 0); d.theme_t = story_number(node, I_DELAY, 0); if (story_number(node, I_A, 0) == 0) d.mood = (int)story_number(node, I_VALUE, 0); d.mvol_to = 1; d.mvol_rate = 1; d.tune_end = d.tune_end == 3 ? 3 : 1; } else if (port == I_ENDTHEME) { d.theme = 0; d.tune_end = 1; } break;
    case S_ENTITY_MUSICMOODSELECTOR: if (port == I_SETMOOD) { d.mood = (int)story_number(node, I_VALUE, 0); d.tune_end = 1; } break;
    case S_ENTITY_MUSICPLAYPATTERN: if (port == I_PLAYPATTERN) d.tune = (int)story_number(node, I_TEXT, 0); break;
    case S_ENTITY_MUSICENDTHEME: if (port == I_STOP) { d.theme = 0; d.tune = 0; d.tune_end = story_number(node, I_PLAY, 0) != 0 ? 2 : 1; } break;
    case S_ENTITY_MUSICLOGICTRIGGER: case S_SOUND_MUSICLOGICCONTROL: if (port == I_ENABLE || port == I_START) d.follows = 1; else if (port == I_DISABLE || port == I_STOP) d.follows = 0; break;
    case S_SOUND_PLAYSOUNDEVENT: if (port == I_PLAYTRIGGER) { const float *a = story_vector(node, I_TEXT); if (a[0] > 0) { if (a[1] != 0) d.say = (int)a[0]; else { float p[3] = { g.x, g.y, g.z }; if (who) world_place(who, p, NULL); hear((int)a[0], 1.3f, p[0], p[1], p[2]); } } story_out(node, I_DONE, 1); } break;
    case S_SOUND_SFXVOLUME: if (port == I_PLAYTRIGGER || port == I_PLAY || port == I_TRIGGER) story_out(node, I_DONE, 1); break;
    case S_INVENTORY_ADDITEM: if (port == I_ADD) { const int k = (int)story_number(node, I_TEXT, 99); if (k < 4 && !d.have[k]) { d.have[k] = 1; g.clip[k] = (int)tools[k].clip; d.spare[k] += 2 * (int)tools[k].clip; } } break;
    case S_INVENTORY_ADDEQUIPPACK: case S_INVENTORY_REMOVEALLITEMS: case S_INVENTORY_STOREPLAYERINVENTORY: story_out(node, I_DONE, 1); break;
    case S_NANOSUIT_NANOSUITGET: if (port == I_TRIGGER) { static const int p[4] = { I_DEFENSE, I_STRENGTH, I_SPEED, I_CLOAK }; story_out(node, p[d.suit], 1); } break;
    case S_GAME_DAMAGEACTOR: if (port == I_TRIGGER) { const float by = story_number(node, I_DAMAGE, 0); if (who == WHO_PLAYER) hurt_player(by, 0, 1); else if (m) hurt_man(m, by, m->x, m->z + 1, 0); } break;
    case S_GAME_DIFFICULTYLEVEL: if (port == I_TRIGGER) story_out(node, hard == 0 ? I_EASY : hard == 1 ? I_NORMAL : I_HARD, 1); break;
    case S_TIME_TIMEOFDAY: if (port == I_SET) { d.clock = story_number(node, I_TIME, d.clock); d.clock_speed = story_number(node, I_SPEED, d.clock_speed); } else if (port == I_SETSPEED) d.clock_speed = story_number(node, I_SPEED, 0); else if (port == I_GET) story_out(node, I_CURTIME, d.clock); break;
    case S_MISSION_ENDLEVELNEW: if (port == I_TRIGGER && g.state == G_PLAY) { g.state = G_WON; g.over = 0; } break;
    case S_MOVEMENT_MOVEENTITYTO: case S_MOVEMENT_ROTATEENTITYTO: if (port == I_START) { const float *p = story_vector(node, I_DESTINATION); if (kind == S_MOVEMENT_MOVEENTITYTO && who > 0 && who <= d.nthing && p[0] != 0) { float *q = d.things[who - 1].m; q[3] = p[0]; q[7] = p[1]; q[11] = p[2]; if (solid(who - 1)) moves_now(who - 1); else ball_of(who - 1); } story_out(node, I_DONETRIGGER, 1); } break;
    default: break;
    }
}
static void triggers(float dt) {
    static float wait; wait += dt; if (wait < .12f || d.film_eye) return; wait = 0;
    for (int i = 0; i < narea; i++) { const Area *a = &areas[i]; if (a->thing < 0 || !d.things[a->thing].on) continue; int in = 0; if (g.y + 1.2f > a->low - .5f && g.y < a->high + .5f) { const float *p = points + 2 * a->first; for (int j = 0, k = a->many - 1; j < a->many; k = j++) if ((p[2 * j + 1] > g.z) != (p[2 * k + 1] > g.z) && g.x < (p[2 * k] - p[2 * j]) * (g.z - p[2 * j + 1]) / (p[2 * k + 1] - p[2 * j + 1]) + p[2 * j]) in = !in; }
        if (in != inside[i]) { inside[i] = (uint8_t)in; story_event(a->thing, in ? I_ENTER : I_LEAVE, WHO_PLAYER); if (in && value(a->thing, 0, 0) != 0) d.things[a->thing].on = 0; } }
    for (int t = 0; t < d.nthing; t++) if (d.things[t].kind == C_NEAR && d.things[t].on) { const float *m = d.things[t].m; const int in = fabsf(g.x - m[3]) < value(t, 1, 4) * .5f && fabsf(g.y + .5f - m[7]) < value(t, 3, 4) * .5f + 1 && fabsf(g.z - m[11]) < value(t, 2, 4) * .5f; if (in != d.things[t].group) { d.things[t].group = (uint16_t)in; story_event(t, in ? I_ENTER : I_LEAVE, WHO_PLAYER); if (in && value(t, 0, 0) != 0) d.things[t].on = 0; } }
}
int demo_goals(int *out, int most) { int n = 0; for (int t = 0; t < d.nthing && n < most; t++) if (d.things[t].kind == C_GOAL && d.things[t].group == 1) out[n++] = t; return n; }
float demo_jammed(void) { if (d.jammer < 0) return 0; float p[3] = { 0 }; const int w = story_who(d.jammer, I_ENTITYID); if (!w) return 0; world_place(w, p, NULL); const float x = p[0] - g.x, z = p[2] - g.z, r = story_number(d.jammer, I_RADIUS, 275); return clampf((r - sqrtf(x * x + z * z)) / (r * .3f), 0, 1); }
int demo_goal_text(int t) { return (int)value(t, 0, 0); }
static void talk_frame(float dt) {
    if (d.said_t > 0) d.said_t -= dt;
    if (d.talk < 0) return;
    const Talk *t = &talks[d.talk]; const Line *l = &lines[t->first + d.talk_line]; if (d.talk_t <= 0 && d.talk_t + dt > 0) { d.said = l->text; d.said_t = l->len; if (l->voice) d.say = l->voice; } d.talk_t += dt; if (d.talk_t < l->len) return;
    if (++d.talk_line < t->many) { d.talk_t = -lines[t->first + d.talk_line].before; if (talk_node >= 0) story_out(talk_node, I_CURLINE, (float)d.talk_line); return; }
    d.talk = -1; const int n = talk_node; talk_node = -1; if (n >= 0) { story_out(n, I_DONE, 1); story_out(n, I_DONEFOA, 1); }
}

/* ------------------------------------------------------------- start */
void demo_start(int level) {
    if (!d.nthing) return;
    memcpy(d.values, values0, (size_t)nvalue * 4); memcpy(d.things, things0, (size_t)d.nthing * sizeof(Thing)); memset(d.shown, 0, (size_t)d.nthing); memset(inside, 0, (size_t)narea); for (int k = 0; k < d.nplant; k++) d.plants[k].gone = 0; nmoved = 0; memset(&g, 0, sizeof g); memset(men, 0, sizeof men); memset(bits, 0, sizeof bits); memset(nades, 0, sizeof nades); memset(small, 0, sizeof small); memset(alarmed, 0, sizeof alarmed); memset(team, 0, sizeof team); grenade_wait = voice_wait = 0; memset(sensed, 0, sizeof sensed); for (int i = 0; i < NLOOSE; i++) loose[i].thing = -1; memset(puffs, 0, sizeof puffs); memset(bolts, 0, sizeof bolts);
    nheard = 0; memset(&d.energy, 0, sizeof d - offsetof(Demo, energy)); hard = level; seed = 4242; d.mvol = d.mvol_to = d.mvol_rate = 1; memset(soon, 0, sizeof soon); d.nactor = 0; d.progress = d.progress_t = d.safe = d.say = 0; d.fov = 0; g.hp = 100; g.eye = 1.68f; g.ground = 1; g.wait = 99; d.energy = 100; d.tired = d.swim = d.spread = d.zoom = d.alarm = d.shake = d.fade = d.fade_to = d.over = d.progress = d.note_t = 0; d.fade_rate = 1; d.suit = 0; d.nades = 4; d.shells = 4; d.jammer = -1; d.bright = 1; memset(d.mates, 255, sizeof d.mates); memset(d.marks, 255, sizeof d.marks); d.car = d.use = d.talk = d.goal = -1; d.film = d.film_eye = d.checkpoint = d.wrecked = d.killed = d.cloaked = d.prone = d.prop_hits = d.ammo_shot = 0; d.clock = 8; d.clock_speed = 0; talk_node = film_node = -1;
    for (int k = 0; k < 4; k++) { d.have[k] = k == 0 || k == 3; g.clip[k] = (int)tools[k].clip; d.spare[k] = d.have[k] ? 3 * (int)tools[k].clip : 0; } g.tool = 0; d.nman = 0; ncar = 0; int first = -1;
    for (int t = 0; t < d.nthing; t++) {
        Thing *q = &d.things[t]; ball_of(t); if (q->on || q->kind == C_STILL) d.shown[t] |= 1; if ((q->kind == C_CAR || q->kind == C_BOAT) && ncar < 64) { car_speed[ncar] = 0; cars[ncar++] = (int16_t)t; } if (q->kind == C_SPAWN && q->on) first = t;
        if (q->kind == C_WRECK && d.nactor < NACTOR) d.actors[d.nactor++] = (Actor){ (int16_t)t, MV_BACK, 99 };
        if (q->kind != C_MAN || d.nman >= NMAN) continue;
        Man *m = &men[d.nman++]; m->thing = (int16_t)t; m->figure = q->model; m->x = q->m[3]; m->y = q->m[7]; m->z = q->m[11]; m->yaw = atan2f(-q->m[2], q->m[10]); m->hp = value(t, 0, 180); m->gun = (uint8_t)clampf(value(t, 1, 1), 0, 3); m->group = (int16_t)value(t, 2, 0); m->friend_ = value(t, 3, 0) != 0; m->sight = clampf(value(t, 4, 70), 10, 120); m->reach = clampf(value(t, 6, 1), .2f, 1.5f); m->mounted = value(t, 8, 0) != 0; m->nades = value(t, 9, 0) != 0 ? 2 : 0; m->state = value(t, 10, 0) != 0 ? A_OFF : A_IDLE; m->foe = m->cover = m->order = m->car = m->way = -1; m->sense = 1; m->role = (uint8_t)clampf(value(t, 11, 0), 0, 3); m->homex = m->x; m->homez = m->z; m->homeyaw = m->yaw; m->cx = m->cz = -99; m->peace = 3 + rnd() * 15; m->step = rnd() * .3f; m->anim_t = rnd() * 3; m->anim = m->old = MV_IDLE;
    }
    if (first >= 0) { const float *m = d.things[first].m; g.x = m[3]; g.z = m[11]; g.yaw = atan2f(-m[2], m[10]); g.y = fmaxf(demo_floor(g.x, m[7], g.z, 1, NULL), -1.35f); } else { g.x = g.z = land.size * .5f; g.y = ground(g.x, g.z); }
    d.save[0] = g.x; d.save[1] = g.y; d.save[2] = g.z; d.save[3] = g.yaw; memcpy(men0, men, sizeof men0); story_start();
}
int demo_parts(Part *p) {
#define P(x, w) p[n++] = (Part){ &(x), sizeof(x), w }
    int n = 0; p[n++] = (Part){ &d.energy, sizeof d - offsetof(Demo, energy), NULL }; p[n++] = (Part){ d.values, (uint32_t)nvalue * 4, values0 }; p[n++] = (Part){ d.things, (uint32_t)d.nthing * sizeof(Thing), things0 }; p[n++] = (Part){ d.shown, (uint32_t)d.nthing, NULL }; p[n++] = (Part){ inside, (uint32_t)narea, NULL };
    P(g, NULL); P(men, men0); P(nades, NULL); P(loose, NULL); P(moved, NULL); P(nmoved, NULL); P(alarmed, NULL); P(team, NULL); P(grenade_wait, NULL); P(sensed, NULL); P(soon, NULL); P(small, NULL); P(hard, NULL); P(seed, NULL); P(talk_node, NULL); P(film_node, NULL); P(car_speed, NULL); memset(fallen, 0, (size_t)d.nplant / 8 + 1); for (int k = 0; k < d.nplant; k++) if (d.plants[k].gone) fallen[k >> 3] |= (uint8_t)(1 << (k & 7)); p[n++] = (Part){ fallen, (uint32_t)d.nplant / 8 + 1, NULL }; return n + story_parts(p + n);
#undef P
}
uint32_t demo_key(void) { return (uint32_t)(d.nthing * 7919 + nvalue * 31 + d.nplant * 3 + narea) + story_size() * 101 + (uint32_t)sizeof(Demo) * 13 + (uint32_t)sizeof(men) + (uint32_t)sizeof(Game); }
void demo_loaded(void) { for (int k = 0; k < d.nplant; k++) d.plants[k].gone = fallen[k >> 3] >> (k & 7) & 1; for (int t = 0; t < d.nthing; t++) ball_of(t); memset(bits, 0, sizeof bits); nheard = 0; if (d.goal >= d.nthing || d.car >= d.nthing || g.tool < 0 || g.tool > 3 || nmoved < 0 || nmoved > 256) demo_start(1); }
void demo_again(void) { g.state = G_PLAY; g.over = 0; g.hp = 100; g.hurt = 0; d.energy = 100; g.x = d.save[0]; g.y = d.save[1]; g.z = d.save[2]; g.yaw = d.save[3]; g.pitch = 0; g.vx = g.vy = g.vz = 0; g.low = d.prone = 0; d.car = -1; g.wait = 99; for (int i = 0; i < d.nman; i++) if (!men[i].friend_ && men[i].state == A_FIGHT) { men[i].state = A_IDLE; men[i].aware = 0; } for (int k = 0; k < 4; k++) if (d.have[k] && d.spare[k] < (int)tools[k].clip) d.spare[k] = 2 * (int)tools[k].clip; }
static void world_frame(float dt) { talk_frame(dt); films_frame(dt); for (int i = 0; i < 64; i++) if (soon[i].t > 0 && (soon[i].t -= dt) <= 0) { soon[i].t = 0; story_out(soon[i].node, I_SUCCEED, 1); story_out(soon[i].node, I_DONE, 1); } story_frame(dt); }
static void tunes(float dt) {                           /* what the music should be like now */
    d.mvol += clampf(d.mvol_to - d.mvol, -d.mvol_rate * dt, d.mvol_rate * dt); if (d.theme_t > 0) d.theme_t -= dt; if (d.mood_t > 0) d.mood_t -= dt; if (!d.follows || d.mood_t > 0) return;
    int fight = 0, look = 0; for (int i = 0; i < d.nman; i++) if (!men[i].friend_) { const float x = men[i].x - g.x, z = men[i].z - g.z; if (x * x + z * z > 110 * 110) continue; if (men[i].state == A_FIGHT) fight++; else if (men[i].state == A_SUSPECT || men[i].state == A_SEARCH) look++; }
    const int want = fight ? MOOD_ACTION : look ? MOOD_MIDDLE : d.mood == MOOD_ACTION || d.mood == MOOD_MIDDLE ? MOOD_AMBIENT : d.mood; if (want == d.mood) return;
    d.mood = want; d.mood_t = want == MOOD_ACTION ? 14 : want == MOOD_MIDDLE ? 10 : 6; d.tune_end = 1;
}
void demo_frame(const DemoPad *p, float dt) {
    static const DemoPad none; g.events = 0; nheard = 0; g.t += dt; { static int swam; if (swam && !d.swim) d.wet = 1; swam = d.swim > 0; } d.wet = fmaxf(0, d.wet - dt * .3f); d.daze = fmaxf(0, d.daze - dt * .7f); if (d.jam_t > 0 && (d.jam_t -= dt) <= 0) d.jam = 0; searches = looks = 0; grenade_wait -= dt; voice_wait -= dt; for (int i = 0; i < 256; i++) { if (team[i].signal > 0) team[i].signal -= dt; if (team[i].shout > 0) team[i].shout -= dt; } if (g.state != G_PLAY) { g.over += dt; p = &none; if (g.state == G_LOST) g.eye += (.35f - g.eye) * fminf(1, dt * 3); }
    const int skip = p->skip; if (d.film_eye) p = &none;
    d.alarm = fmaxf(0, d.alarm - dt * .25f); if (g.state != G_LOST && !d.film_eye) { reach_used(); if (p->use) use(); walk(p, dt); if (d.car < 0) bang(p, dt); suit(p, dt); }
    for (int i = 0; i < d.nman; i++) man_frame(&men[i], dt);
    nades_frame(dt); loose_frame(dt); bits_frame(dt); triggers(dt); world_frame(dt); if (skip && d.film_eye && d.film_t > .5f) { const int k = d.film; const float to = films[k - 1].len; for (float t = d.film_t; t < to + .2f && d.film == k; t += .07f) world_frame(.07f); d.say = -1; }       /* the graph has to live through all of it, only faster */
    for (int i = 0; i < ncar; i++) if (cars[i] != d.car && fabsf(car_speed[i]) > .05f) { int driven = 0; for (int k = 0; k < d.nman; k++) if (men[k].car == cars[i] && men[k].state == A_RIDE && men[k].order >= 0) driven = 1; if (!driven) car_moves(cars[i], 0, 0, dt); }
    for (int t = 0; t < d.nthing; t++) if (d.things[t].kind == C_PICKUP && !GONE(t)) { const float *m = d.things[t].m, x = m[3] - g.x, y = m[7] - g.y - .5f, z = m[11] - g.z; if (x * x + y * y + z * z < 1.1f && g.state == G_PLAY && (value(t, 0, 0) > 3 || d.have[(int)value(t, 0, 0)])) take(t); }
    tunes(dt); d.fade += clampf(d.fade_to - d.fade, -d.fade_rate * dt, d.fade_rate * dt); d.shake *= fmaxf(0, 1 - 3 * dt); if (d.note_t > 0) d.note_t -= dt; d.clock += d.clock_speed * dt; while (d.clock >= 24) d.clock -= 24; g.hurt = fmaxf(0, g.hurt - dt * 1.6f); g.wait += dt; if (d.ntext && d.goal >= 0 && d.things[d.goal].group != 1) d.goal = -1;
}
