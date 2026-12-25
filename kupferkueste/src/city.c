/* The city: a hilly island of 10 x 10 blocks, always the same. */
#include "game.h"
#include <string.h>

Cell city[GRID][GRID];
float hmap[GRID + 1][GRID + 1];
Crate crates[NCRATE];

static uint32_t seed;
static float r01(void) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) * (1.0f / 16777216.0f); }
static float rr(float a, float b) { return a + (b - a) * r01(); }

/* Crossings are flat, streets are straight slopes in between, blocks blend all four corners */
static float base(float x, float z) {
    float a = clampf((x + HROAD) / CELL, 0, GRID), b = clampf((z + HROAD) / CELL, 0, GRID);
    int i = (int)a, j = (int)b;
    float u = ((a - i) * CELL - ROADW) / (CELL - ROADW), v = ((b - j) * CELL - ROADW) / (CELL - ROADW);
    if (u < 0) u = 0;
    if (v < 0) v = 0;
    int i1 = i < GRID ? i + 1 : i, j1 = j < GRID ? j + 1 : j;
    float p = hmap[i][j] + (hmap[i1][j] - hmap[i][j]) * u, q = hmap[i][j1] + (hmap[i1][j1] - hmap[i][j1]) * u;
    return p + (q - p) * v;
}

float ground(float x, float z) {
    float h = base(x, z);
    int i = (int)(x / CELL), j = (int)(z / CELL);
    if (x > 0 && z > 0 && i < GRID && j < GRID) {
        const Cell *c = &city[i][j];
        for (int k = 0; k < c->nramp; k++) {
            const Ramp *r = &c->ramp[k];
            float along = r->alongx ? x - r->x : z - r->z, side = r->alongx ? z - r->z : x - r->x;
            float t = 1 - fabsf(along) / (r->l * 0.5f);
            if (t > 0 && fabsf(side) < r->w * 0.5f) h += r->h * t;
        }
    }
    return h;
}

static void box(Cell *c, float x0, float z0, float x1, float z1, float h, int kind, uint32_t tint) {
    if (c->nbox >= 14) return;
    Box *b = &c->box[c->nbox++];
    float lo = 1e9f, hi = -1e9f, g4[4] = { base(x0, z0), base(x1, z0), base(x0, z1), base(x1, z1) };
    for (int i = 0; i < 4; i++) { if (g4[i] < lo) lo = g4[i]; if (g4[i] > hi) hi = g4[i]; }
    *b = (Box){ x0, z0, x1, z1, lo, hi + h, (uint8_t)kind, tint };
}

static void tree(Cell *c, float x, float z) {
    if (c->ntree < 16) c->tree[c->ntree++] = (Tree){ x, z, base(x, z), rr(6, 10) };
}

static const uint32_t pastel[6] = { 0xfff0d8c0, 0xffe8b898, 0xffd8c8a8, 0xffc8d0c8, 0xffe8d0a0, 0xffd8a890 };
static const uint32_t steel[5] = { 0xffc05030, 0xff3a7a78, 0xffc89038, 0xff5a6a90, 0xff8a8a88 };

void city_init(void) {
    seed = 20451;
    memset(city, 0, sizeof city);
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) {
        float dx = (i - 3.5f) / 3.6f, dz = (j - 6.0f) / 3.4f, d = dx * dx + dz * dz;
        float h = 5 + 34 * expf(-d) + 5 * sinf(i * 1.9f) * cosf(j * 1.3f);
        if (i == 0 || j == 0 || i == GRID || j == GRID) h = 4;
        else if (i >= 7 && j <= 3) h = 4.5f;            /* the harbour is flat */
        hmap[i][j] = h < 4 ? 4 : h;
    }
    for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) {
        Cell *c = &city[i][j];
        float x = i * CELL + HROAD + 6, z = j * CELL + HROAD + 6, w = CELL - ROADW - 12;    /* inside the pavement */
        float cd = hypotf(i - 5.0f, j - 4.5f);
        int hash = (i * 7 + j * 13) % 11;
        c->district = (i >= 7 && j <= 2) ? D_HARBOUR : hash == 3 ? D_PARK : hash == 7 ? D_PLAZA : cd < 2.6f ? D_DOWNTOWN : D_OLDTOWN;
        switch (c->district) {
        case D_DOWNTOWN: {
            int n = r01() < 0.5f ? 2 : 3;
            float gap = 11, s = (w - gap * (n - 1)) / n;
            for (int a = 0; a < n; a++) for (int b = 0; b < n; b++) {
                float in = rr(0, 3), px = x + a * (s + gap), pz = z + b * (s + gap);
                box(c, px + in, pz + in, px + s - in, pz + s - in, rr(28, n == 2 ? 105 : 70), r01() < 0.55f ? B_GLASS : B_OFFICE,
                    pastel[(int)(r01() * 6)]);
            }
            break; }
        case D_OLDTOWN: {
            float gap = 10, s = (w - gap * 2) / 3;
            for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) {
                float px = x + a * (s + gap), pz = z + b * (s + gap);
                if (a == 1 && b == 1) { tree(c, px + s * 0.3f, pz + s * 0.3f); tree(c, px + s * 0.7f, pz + s * 0.65f); continue; }
                box(c, px, pz, px + s, pz + s, rr(9, 22), r01() < 0.5f ? B_BRICK : B_PLASTER, pastel[(int)(r01() * 6)]);
            }
            break; }
        case D_HARBOUR:
            box(c, x, z + 8, x + 46, z + w - 8, 12, B_SHED, steel[(int)(r01() * 5)]);
            for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) if (r01() < 0.85f) {
                float px = x + 62 + a * 18, pz = z + 4 + b * 39;
                box(c, px, pz, px + 6, pz + 26, 2.9f * (1 + (int)(r01() * 3)), B_CONTAINER, steel[(int)(r01() * 5)]);
            }
            break;
        case D_PLAZA:
            box(c, x + w * 0.5f - 15, z + w * 0.5f - 15, x + w * 0.5f + 15, z + w * 0.5f + 15, rr(70, 120), B_GLASS, 0xfff0c8a0);
            c->ramp[c->nramp++] = (Ramp){ x + 18, z + w * 0.5f, 9, 34, 3.6f, 0 };
            c->ramp[c->nramp++] = (Ramp){ x + w * 0.5f, z + w - 18, 9, 34, 3.6f, 1 };
            for (int k = 0; k < 4; k++) tree(c, x + (k & 1 ? w - 6 : 6), z + (k & 2 ? w - 6 : 6));
            break;
        case D_PARK:
            c->ramp[c->nramp++] = (Ramp){ x + w * 0.5f, z + w * 0.5f, 12, 40, 4.4f, (uint8_t)(i & 1) };
            for (int k = 0; k < 16; k++) {
                float px = x + rr(4, w - 4), pz = z + rr(4, w - 4);
                /* the two ways across stay free */
                if (fabsf(px - x - w * 0.5f) > 13 && fabsf(pz - z - w * 0.5f) > 13) tree(c, px, pz);
            }
            break;
        }
        for (int k = 0; k < 8; k++) {
            float a = i * CELL + HROAD + 1.2f, b = j * CELL + HROAD + 1.2f, s = CELL - ROADW - 2.4f, t = (k & 1) ? 0.72f : 0.28f;
            Lamp *l = &c->lamp[k];
            l->x = k < 2 ? a : k < 4 ? a + s : a + s * t;
            l->z = k < 4 ? b + s * t : k < 6 ? b : b + s;
            l->y = base(l->x, l->z);
        }
    }
    /* crates: in alleys, on ramps and in the open blocks */
    int n = 0;
    for (int k = 0; n < NCRATE && k < 4000; k++) {
        int i = (k * 37 + k / 100) % GRID, j = (k * 61 / 10 + k / 100) % GRID;
        Cell *c = &city[i][j];
        float x = i * CELL + HROAD + 6 + rr(2, 118), z = j * CELL + HROAD + 6 + rr(2, 118);
        if (c->nramp && k < 100) { x = c->ramp[0].x; z = c->ramp[0].z; }
        int ok = 1;
        for (int b = 0; b < c->nbox; b++)
            if (x > c->box[b].x0 - 2.5f && x < c->box[b].x1 + 2.5f && z > c->box[b].z0 - 2.5f && z < c->box[b].z1 + 2.5f) ok = 0;
        for (int t = 0; t < c->ntree; t++) if (hypotf(x - c->tree[t].x, z - c->tree[t].z) < 4) ok = 0;
        for (int m = 0; m < n; m++) if (hypotf(x - crates[m].x, z - crates[m].z) < 60) ok = 0;
        if (ok) crates[n++] = (Crate){ x, ground(x, z), z, 0 };
    }
}
