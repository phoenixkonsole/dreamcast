/* Dullsville: a hilly island of 10 x 10 blocks, always the same. */
#include "game.h"
#include <string.h>

Cell city[GRID][GRID];
float hmap[GRID + 1][GRID + 1];
Crate crates[NCRATE];
Stunt stunts[NSTUNT]; int nstunt;

static uint32_t seed;
static float r01(void) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) * (1.0f / 16777216.0f); }
static float rr(float a, float b) { return a + (b - a) * r01(); }

/* Crossings are flat, streets are straight slopes in between, blocks blend all four corners */
#define base street_y
float street_y(float x, float z) {
    float a = clampf((x + HROAD) / CELL, 0, GRID), b = clampf((z + HROAD) / CELL, 0, GRID);
    int i = (int)a, j = (int)b;
    float u = ((a - i) * CELL - ROADW) / (CELL - ROADW), v = ((b - j) * CELL - ROADW) / (CELL - ROADW);
    if (u < 0) u = 0;
    if (v < 0) v = 0;
    int i1 = i < GRID ? i + 1 : i, j1 = j < GRID ? j + 1 : j;
    float p = hmap[i][j] + (hmap[i1][j] - hmap[i][j]) * u, q = hmap[i][j1] + (hmap[i1][j1] - hmap[i][j1]) * u;
    return p + (q - p) * v;
}

/* ------------------------------------------------------------- streets */
int street(int ax, int az, int bx, int bz) {
    if (ax < 0 || az < 0 || bx < 0 || bz < 0 || ax > GRID || az > GRID || bx > GRID || bz > GRID) return 0;
    if ((ax - bx) * (ax - bx) + (az - bz) * (az - bz) != 1) return 0;           /* not neighbours */
    int i = ax < bx ? ax : bx, j = az < bz ? az : bz;
    if (ax != bx) return !((j == 8 && i <= 1) || (j == 9 && (i == 2 || i == 3 || i >= 7)));     /* mountain, forest, airport */
    return !((i == 3 && j >= 8) || (i >= 8 && i <= 9 && j >= 8));                                 /* x = 160 is the tunnel */
}

/* -------------------------------------------------------------- canal */
float bridge_angle(int i) {
    float t = fmodf(g.t + i * 4.0f, 26);
    float k = t < 12 ? 0 : t < 14 ? (t - 12) / 2 : t < 24 ? 1 : (26 - t) / 2;
    return ISDRAW(i) ? k * 0.35f : 0;
}

/* ----------------------------------------------------------- mountain */
float mbreak[MN], mheight[MN][MN], mpath[NPATH][3];
static float mdist[MN][MN];                     /* to the winding road */
static uint8_t mcell[2][74];                    /* metre / 4 -> grid cell, for x and for z */
static float zbreak[MN];

static void mountain_init(void) {
    static const float P[][2] = { { 36, -12 }, { 36, -4 }, { 36, 28 }, { 70, 58 }, { 146, 60 }, { 222, 60 }, { 252, 81 }, { 222, 103 }, { 146, 104 }, { 70, 104 }, { 40, 126 },
        { 70, 147 }, { 146, 147 }, { 222, 147 }, { 252, 168 }, { 222, 190 }, { 146, 190 }, { 70, 190 }, { 40, 212 }, { 70, 234 }, { 146, 234 }, { 222, 236 }, { 256, 264 }, { 256, 296 }, { 256, 304 } };
    int np = sizeof P / sizeof P[0] - 3;
    float len = 0;
    for (int k = 0; k < NPATH; k++) {
        float t = (float)k / (NPATH - 1) * (np - 0.0001f); int a = (int)t; t -= a;
        for (int c = 0; c < 2; c++) {
            float p0 = P[a][c], p1 = P[a + 1][c], p2 = P[a + 2][c], p3 = P[a + 3][c];
            mpath[k][c * 2] = 0.5f * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (3 * p1 - p0 - 3 * p2 + p3) * t * t * t);
        }
        if (k) len += hypotf(mpath[k][0] - mpath[k - 1][0], mpath[k][2] - mpath[k - 1][2]);
        mpath[k][1] = len;
    }
    for (int k = 0; k < NPATH; k++) {
        float t = mpath[k][1] / len, u = 1 - fabsf(2 * t - 1);
        mpath[k][1] = MFLOOR + 50 * (u > 0.9f ? 0.9f + (u - 0.9f) * (1 - (u - 0.9f) * 5) : u);
    }
    /* grid lines: every 8 m, the tunnel is one cell wide */
    int n = 0;
    for (int m = 0; m <= 32; m += 2) mbreak[n++] = m;
    mbreak[n - 1] = 32; mbreak[n++] = 33;
    for (int m = 40; m < 73; m += 2) mbreak[n++] = m;
    mbreak[n++] = 73;
    while (n < MN) mbreak[n++] = 73;
    n = 0;
    for (int m = 0; m <= 8; m += 2) zbreak[n++] = m;
    for (int m = 9; m <= 63; m += 2) zbreak[n++] = m;
    for (int m = 65; m <= 73; m += 2) zbreak[n++] = m;
    while (n < MN) zbreak[n++] = 73;
    for (int a = 0; a < MN; a++) { mbreak[a] *= 4; zbreak[a] *= 4; }
    for (int m = 0; m < 74; m++) {
        int a = 0, b = 0;
        while (a < MN - 2 && mbreak[a + 1] <= m * 4) a++;
        while (b < MN - 2 && zbreak[b + 1] <= m * 4) b++;
        mcell[0][m] = a; mcell[1][m] = b;
    }
    for (int a = 0; a < MN; a++) for (int b = 0; b < MN; b++) {
        float x = mbreak[a], z = zbreak[b], sw = 0, sh = 0, dm = 1e9f;
        for (int k = 0; k < NPATH; k++) {
            float d = (x - mpath[k][0]) * (x - mpath[k][0]) + (z - mpath[k][2]) * (z - mpath[k][2]), w = 1 / (d * d + 20);
            sw += w; sh += w * mpath[k][1];
            if (d < dm) dm = d;
        }
        dm = sqrtf(dm);
        float h = sh / sw + clampf((dm - 9) / 14, 0, 1) * 3 * sinf(x * 0.21f + z * 0.13f);
        float e = fminf(fminf(x, MSIZE - x), fminf(z, MSIZE - z)), f = fmaxf(clampf(e / 26, 0, 1), dm < 9 ? 1 : 0);
        h = MFLOOR + (h - MFLOOR) * f;
        if (a == MCOR || a == MCOR + 1) if (z > 35 && z < 253) h = fmaxf(h, MFLOOR + TUNH + 1.5f);
        mheight[a][b] = h; mdist[a][b] = dm;
    }
}
float mountain_z(int b) { return zbreak[b]; }
float mountain(float x, float z) {              /* the same two triangles per cell as they are drawn */
    x = clampf(x - MX0, 0, MSIZE - 0.01f); z = clampf(z - MZ0, 0, MSIZE - 0.01f);
    int a = mcell[0][(int)(x / 4)], b = mcell[1][(int)(z / 4)];
    float u = (x - mbreak[a]) / (mbreak[a + 1] - mbreak[a]), v = (z - zbreak[b]) / (zbreak[b + 1] - zbreak[b]);
#define TRI(m) (u + v <= 1 ? m[a][b] + (m[a + 1][b] - m[a][b]) * u + (m[a][b + 1] - m[a][b]) * v \
                           : m[a + 1][b + 1] + (m[a][b + 1] - m[a + 1][b + 1]) * (1 - u) + (m[a + 1][b] - m[a + 1][b + 1]) * (1 - v))
    return TRI(mheight) + (TRI(mdist) < 7.5f ? 0.25f : 0);
}

/* ------------------------------------------------------------ garages */
int garage_deck(int k, int p) { return !(k < GLEV && (k & 1) == p) && !(k >= 1 && ((k - 1) & 1) == p); }
static float garage(float x, float z, float y, float h) {       /* x, z from the corner */
    float best = h;
    if (x < 0 || z < 0 || x > GLEN || z > GWID) return h;
    int p = z < GSTRIP ? 0 : z > GWID - GSTRIP ? 1 : -1, on = p >= 0 && x > GR0 && x < GR1;
    float t = (x - GR0) / (GR1 - GR0);
    if (p == 1) t = 1 - t;
    for (int k = 0; k <= GLEV; k++) {
        float s;
        if (on && k < GLEV && (k & 1) == p) s = h + (k + t) * GH;
        else if (on && !garage_deck(k, p)) continue;
        else s = h + k * GH;
        if (k == GLEV && z < 16 && x > 38 && x < 58) s += (16 - z) * 0.11f;         /* the way down */
        if (s <= y + 1.0f && s > best) best = s;
    }
    return best;
}

float groundy(float x, float z, float y) {
    if (x > MX0 && x < MX0 + MSIZE && z > MZ0 && z < MZ0 + MSIZE) {
        if (fabsf(x - TUNX) < HROAD && (z < TUN0 || z > TUN1 || y < MFLOOR + TUNH - 0.5f)) return MFLOOR;
        return mountain(x, z);
    }
    if (z > CANAL0 && z < CANAL1) {
        int i = (int)(x / CELL + 0.5f);
        float h = MFLOOR;
        if (fabsf(x - i * CELL) > HROAD || y < h - 1.5f) return -3;
        float a = bridge_angle(i), d = fminf(z - CANAL0, CANAL1 - z);
        if (a < 0.01f) return h;
        return d < LEAF * cosf(a) ? h + d * tanf(a) : -3;
    }
    if (z < -HROAD && x < BEACHX) return 4 + (z + HROAD) * 0.09f;
    float h = base(x, z);
    for (int k = 0; k < nstunt; k++) {
        const Stunt *q = &stunts[k]; float a = x - q->x, b = z - q->z, l = a * q->dx + b * q->dz, r = a * q->dz - b * q->dx;
        if (q->kind == ST_KICK && l > 0 && l < KICKL && r > 1 && r < 11) h += KICKH * l / KICKL;
    }
    int i = (int)(x / CELL), j = (int)(z / CELL);
    if (x > 0 && z > 0 && i < GRID && j < GRID) {
        const Cell *c = &city[i][j];
        if (c->district == D_GARAGE) return garage(x - GX(i), z - GZ(j), y, h);
        for (int k = 0; k < c->nramp; k++) {
            const Ramp *r = &c->ramp[k];
            float along = r->alongx ? x - r->x : z - r->z, side = r->alongx ? z - r->z : x - r->x;
            float t = 1 - fabsf(along) / (r->l * 0.5f);
            if (t > 0 && fabsf(side) < r->w * 0.5f) h += r->h * t;
        }
    }
    return h;
}
float ground(float x, float z) { return groundy(x, z, 1e9f); }

void plane_pos(float p[3]) {
    p[0] = 2700 - fmodf(g.t * 55, 3500); p[2] = RUNZ;
    p[1] = 5 + fmaxf(0, fabsf(p[0] - 1360) - 170) * 0.13f;
}

/* ----------------------------------------------------------- building */
Tree palms[24];
Prop props[NPROP];
int nprop;
short propcell[GRID * GRID + 1];
float shops[NSHOP][3];
float chimneys[8][3];
static void box(Cell *c, float x0, float z0, float x1, float z1, float h, int kind, uint32_t tint) {
    if (c->nbox >= MAXBOX) return;
    Box *b = &c->box[c->nbox++];
    float lo = 1e9f, hi = -1e9f, g4[4] = { base(x0, z0), base(x1, z0), base(x0, z1), base(x1, z1) };
    for (int i = 0; i < 4; i++) { if (g4[i] < lo) lo = g4[i]; if (g4[i] > hi) hi = g4[i]; }
    *b = (Box){ x0, z0, x1, z1, lo, hi + h, (uint8_t)kind, 0, tint };
}

/* in the air: from y0 to y1 above the ground */
static void beam(Cell *c, float x0, float z0, float x1, float z1, float y0, float y1, uint32_t tint) {
    int n = c->nbox;
    box(c, x0, z0, x1, z1, y1, B_SHED, tint);
    if (c->nbox > n) { Box *b = &c->box[n]; b->y0 += y0; b->air = 1; }
}
static void tree(Cell *c, float x, float z) {
    if (c->ntree < MAXTREE) c->tree[c->ntree++] = (Tree){ x, z, base(x, z), rr(6, 10), 0 };
}
static void crane(Cell *c, float x, float z) {
    for (int k = 0; k < 4; k++) { float a = x + (k & 1 ? 11 : 0), b = z + (k & 2 ? 9 : 0); box(c, a, b, a + 1.2f, b + 1.2f, 24, B_SHED, 0xffe85038); }
    beam(c, x - 14, z + 3, x + 30, z + 7, 24, 27, 0xffe85038);
}

static void prop(int kind, float x, float z, float yaw, int model, uint32_t color) {
    if (nprop >= NPROP) return;
    props[nprop++] = (Prop){ .x = x, .y = groundy(x, z, street_y(x, z) + 1), .z = z, .yaw = yaw, .kind = kind, .model = model, .color = color };
}
/* on a street: s metres from its start, o metres to the right */
static void sprop(int kind, int i, int j, int d, float s, float o, float yaw, int model, uint32_t color) {
    prop(kind, i * CELL + (d ? o : s), j * CELL + (d ? s : -o), yaw + (d ? 0 : PI / 2), model, color);
}
static void furnish(void) {
    static const uint32_t cars[8] = { 0xffd8c8a8, 0xffc8b898, 0xff98a0a8, 0xffe8e0d0, 0xff786860, 0xff8ca0b0, 0xffa85848, 0xff607858 };
    nprop = 0;
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) for (int d = 0; d < 2; d++) {
        if (!street(i, j, i + !d, j + d)) continue;
        int tunnel = d && i == 1 && (j == 7 || j == 8), canal = d && j == CANAL, works = !tunnel && !canal && r01() < 0.24f, ws = r01() < 0.5f ? 1 : -1;
        if (tunnel) continue;
        if (works) {
            float s = rr(55, 85);
            for (int k = 0; k < 7; k++) sprop(O_CONE, i, j, d, s + k * 3.2f, ws * (13.2f - fminf(k, 6 - k) * 0.9f), 0, 0, 0);
            sprop(O_BARRIER, i, j, d, s + 6.5f, ws * 12.6f, 0, 0, 0); sprop(O_BARRIER, i, j, d, s + 13, ws * 12.6f, 0, 0, 0);
            sprop(O_WARN, i, j, d, s - 6 * ws, ws * 13, ws > 0 ? 0 : PI, 0, 0);
        }
        for (int e = -1; e <= 1; e += 2) {
            if (!works && !canal && r01() < 0.4f) {                  /* an island in the middle, near the crossing */
                float q = e > 0 ? 26 : 134;
                sprop(O_SIGN, i, j, d, q, 0, e > 0 ? 0 : PI, 0, 0); sprop(O_CONE, i, j, d, q - e * 2.5f, 0, 0, 0, 0); sprop(O_CONE, i, j, d, q + e * 2.5f, 0, 0, 0, 0); sprop(O_CONE, i, j, d, q + e * 5, 0, 0, 0, 0);
            }
            float full = r01() < 0.25f ? 0.65f : 0.24f;                 /* some sides are parked up */
            for (float s = 27; s < 134; s += 8.5f) {
                if (works && e == ws) break;
                if (canal && s > 50 && s < 110) continue;
                if (r01() < full) sprop(O_PARKED, i, j, d, s, e * 12.6f, e > 0 ? 0 : PI, (int[]){ M_HATCH, M_COUPE, M_HATCH, M_VAN, M_MUSCLE }[(int)(r01() * 5)], cars[(int)(r01() * 8)]);
            }
            int out = (d && ((i == 0 && e < 0) || (i == GRID && e > 0))) || (!d && ((j == 0 && e > 0) || (j == GRID && e < 0)));
            if (out) continue;                                      /* the sea */
            for (float s = 20; s < 140; s += 10) {
                if (canal && s > 60 && s < 100) continue;
                float a = r01(), o = e * 15.9f, q = s + rr(0, 5);
                if (a < 0.17f) sprop(O_BIN, i, j, d, q, o, 0, 0, 0);
                else if (a < 0.30f) sprop(O_BENCH, i, j, d, q, o, e > 0 ? -PI / 2 : PI / 2, 0, 0);
                else if (a < 0.38f) sprop(O_HYDRANT, i, j, d, q, o, 0, 0, 0);
                else if (a < 0.50f) sprop(O_SIGN, i, j, d, q, e * 15.2f, e > 0 ? 0 : PI, 0, 0);
            }
        }
    }
    for (int k = 0; k < 14; k++) prop(O_CONE, 1170 + k * 24, RUNZ + (k & 1 ? 7 : -7), 0, 0, 0);            /* a slalom on the runway */
    for (int k = 0; k < 12; k++) prop(O_PARASOL, 40 + k * 88 + rr(-15, 15), -34 - rr(0, 12), 0, 0, k & 1 ? 0xffe85038 : 0xff38a0a8);
    for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) {
        const Cell *c = &city[i][j]; float x = i * CELL + 80, z = j * CELL + 80;
        if (c->district == D_PLAZA) for (int k = 0; k < 10; k++) prop(O_CONE, x + 27 * sinf(k * 0.628f), z + 27 * cosf(k * 0.628f), 0, 0, 0);
        if (c->district == D_CANAL) for (int k = 0; k < 4; k++) { prop(O_BENCH, x - 40 + k * 27, CANAL0 - 3, PI, 0, 0); prop(O_BIN, x - 36 + k * 27, CANAL1 + 3, 0, 0, 0); }
        if (c->district == D_HARBOUR || c->district == D_INDUSTRY) for (int k = 0; k < 12; k++) {
            float a = i * CELL + 22 + rr(0, 116), b = j * CELL + 22 + rr(0, 116); int ok = 1;
            for (int m = 0; m < c->nbox; m++) if (a > c->box[m].x0 - 2 && a < c->box[m].x1 + 2 && b > c->box[m].z0 - 2 && b < c->box[m].z1 + 2) ok = 0;
            if (ok) prop(k % 3 ? O_PALLET : O_CONE, a, b, rr(0, 3), 0, 0);
        }
        if (c->district == D_GARAGE) for (int k = 0; k < 6; k++) prop(O_PARKED, GX(i) + 18 + k * 12, GZ(j) + 25 + 14 * (k & 1), k & 1 ? 0 : PI, k % 3 ? M_HATCH : M_VAN, cars[k]);
    }
    /* nothing in front of the workshops, nothing on the start of the mountain race */
    int n = 0;
    for (int k = 0; k < nprop; k++) {
        int ok = hypotf(props[k].x - MX0 - 36, props[k].z - MZ0 + 14) > 26 && hypotf(props[k].x - MX0 - 256, props[k].z - MZ0 - MSIZE - 14) > 26;
        for (int m = 0; m < NSHOP; m++) if (fabsf(props[k].x - shops[m][0]) < 13 && fabsf(props[k].z - shops[m][2] + 10) < 26) ok = 0;
        if (ok) props[n++] = props[k];
    }
    nprop = n;
    static Prop tmp[NPROP]; memcpy(tmp, props, sizeof tmp); n = 0;
    for (int c = 0; c < GRID * GRID; c++) { propcell[c] = n; for (int k = 0; k < nprop; k++) if (pcell(tmp[k].x) * GRID + pcell(tmp[k].z) == c) props[n++] = tmp[k]; }
    propcell[GRID * GRID] = n;
}
static void workshops(void) {
    static const int at[NSHOP][2] = { { 5, 3 }, { 1, 3 }, { 8, 7 }, { 4, 7 } };
    for (int m = 0; m < NSHOP; m++) {
        Cell *c = &city[at[m][0]][at[m][1]];
        float x = at[m][0] * CELL + 80, z0 = at[m][1] * CELL + HROAD + 7, z1 = z0 + SHOPL; int n = 0;
        for (int k = 0; k < c->nbox; k++) if (c->box[k].x1 < x - 12 || c->box[k].x0 > x + 12 || c->box[k].z0 > z1 + 5) c->box[n++] = c->box[k];
        c->nbox = n; n = 0;
        for (int k = 0; k < c->ntree; k++) if (fabsf(c->tree[k].x - x) > 13 || c->tree[k].z > z1 + 4) c->tree[n++] = c->tree[k];
        c->ntree = n; n = 0;
        for (int k = 0; k < c->nramp; k++) if (fabsf(c->ramp[k].x - x) > 20 || c->ramp[k].z > z1 + 20) c->ramp[n++] = c->ramp[k];
        c->nramp = n;
        box(c, x - SHOPW - 0.6f, z0, x - SHOPW, z1, 5, B_SHED, 0xff48b8b0); box(c, x + SHOPW, z0, x + SHOPW + 0.6f, z1, 5, B_SHED, 0xff48b8b0);
        box(c, x - SHOPW - 0.6f, z1, x + SHOPW + 0.6f, z1 + 0.6f, 5, B_SHED, 0xff48b8b0);
        beam(c, x - SHOPW - 0.6f, z0 - 1.5f, x + SHOPW + 0.6f, z1 + 0.6f, 7, 6, 0xfff0d050);
        Box *b = &c->box[c->nbox - 1]; float top = 0;
        for (int k = 2; k <= 4; k++) top = fmaxf(top, c->box[c->nbox - k].y1);
        for (int k = 2; k <= 4; k++) c->box[c->nbox - k].y1 = top;
        b->y0 = top; b->y1 = top + 1;
        shops[m][0] = x; shops[m][1] = base(x, z0 + 8); shops[m][2] = z0 + 8;
    }
}

static const uint32_t pastel[6] = { 0xfff0d8c0, 0xffe8b898, 0xffd8c8a8, 0xffc8d0c8, 0xffe8d0a0, 0xffd8a890 };
static const uint32_t steel[5] = { 0xffc05030, 0xff3a7a78, 0xffc89038, 0xff5a6a90, 0xff8a8a88 };

void city_init(void) {
    seed = 20451;
    memset(city, 0, sizeof city);
    for (int i = 0; i <= GRID; i++) for (int j = 0; j <= GRID; j++) {
        float dx = (i - 2.8f) / 2.2f, dz = (j - 2.6f) / 1.7f, d = dx * dx + dz * dz;
        float h = 5 + 34 * expf(-d) + 5 * sinf(i * 1.9f) * cosf(j * 1.3f);
        if (i == 0 || j == 0 || i == GRID || j == GRID) h = 4;
        else if (i >= 7 && j <= 3) h = 4.5f;            /* the harbour is flat */
        /* so are the canal, the mountain's foot, the garages and the airport */
        if (j == CANAL || j == CANAL + 1 || (i <= 2 && j >= 7 && j <= 9) || (i >= 7 && j >= 8) || (j == 7 && (i == 3 || i == 6 || i == 7))) h = MFLOOR;
        hmap[i][j] = h < 4 ? 4 : h;
    }
    mountain_init();
    int nchim = 0;
    for (int i = 0; i < GRID; i++) for (int j = 0; j < GRID; j++) {
        Cell *c = &city[i][j];
        float x = i * CELL + HROAD + 6, z = j * CELL + HROAD + 6, w = CELL - ROADW - 12;    /* inside the pavement */
        float cd = hypotf(i - 5.0f, j - 4.5f);
        int hash = (i * 7 + j * 13) % 11;
        c->district = (i >= 7 && j <= 2) ? D_HARBOUR : hash == 3 ? D_PARK : hash == 7 ? D_PLAZA : cd < 2.6f ? D_DOWNTOWN : D_OLDTOWN;
        if (j == CANAL) c->district = D_CANAL;
        if (j == 6 && (i == 2 || i == 6)) c->district = D_GARAGE;
        if (i >= 8 && (j == 3 || j == 4)) c->district = D_INDUSTRY;
        if ((i == 2 || i == 3) && j >= 8) c->district = D_FOREST;
        if (i >= 7 && j >= 8) c->district = D_AIRPORT;
        if (i <= 1 && (j == 7 || j == 8)) c->district = D_MOUNTAIN;
        switch (c->district) {
        case D_CANAL:
            box(c, x, z, x + 14, z + 12, 5, B_PLASTER, pastel[i % 6]);
            box(c, x + w - 14, z + w - 12, x + w, z + w, 5, B_BRICK, pastel[(i + 3) % 6]);
            /* jump over the water, both ways */
            c->ramp[c->nramp++] = (Ramp){ x + w * 0.5f, CANAL0 - 17, 10, 32, 3.4f, 0 };
            c->ramp[c->nramp++] = (Ramp){ x + w * 0.5f, CANAL1 + 17, 10, 32, 3.4f, 0 };
            for (int k = 0; k < 6; k++) tree(c, x + 26 + (k % 3) * 12 + (k % 3 == 2 ? 30 : 0), k < 3 ? z + 4 : z + w - 4);
            break;
        case D_GARAGE:
            for (int k = 0; k < 8; k++) {
                float a = GX(i) + 12 + (k & 3) * 24, b = GZ(j) + (k < 4 ? 13 : 50);
                box(c, a, b, a + 1, b + 1, GLEV * GH - 0.3f, B_SHED, 0xffd8d0e0);
            }
            break;
        case D_INDUSTRY: {
            box(c, x, z, x + 44, z + 34, 11, B_SHED, steel[(i + j) % 5]);
            box(c, x + 70, z + w - 30, x + w, z + w, 9, B_SHED, steel[(i * 2 + j) % 5]);
            for (int k = 0; k < 2; k++) {
                float a = x + 8 + k * 16, b = z + 48;
                box(c, a, b, a + 5, b + 5, 34 + 8 * k, B_BRICK, 0xffe09078);
                if (nchim < 8) { chimneys[nchim][0] = a + 2.5f; chimneys[nchim][1] = base(a, b) + 35 + 8 * k; chimneys[nchim++][2] = b + 2.5f; }
            }
            for (int k = 0; k < 4; k++) { float a = x + 66 + (k & 1) * 24, b = z + 6 + (k >> 1) * 24; box(c, a, b, a + 13, b + 13, 9, B_SHED, 0xfff0e8e0); }
            beam(c, x + 44, z + 11, x + 66, z + 13, 6, 7.5f, 0xff50a898); beam(c, x + 71, z + 43, x + 73, z + w - 30, 6, 7.5f, 0xffe8b030);
            break; }
        case D_FOREST:
            for (int k = 0; k < 90 && c->ntree < MAXTREE; k++) {
                float px = x + rr(0, w), pz = z + rr(0, w);
                if (fabsf(px - x - w * 0.5f) < 9 || fabsf(pz - z - w * 0.5f) < 9) continue;         /* clearings */
                tree(c, px, pz); c->tree[c->ntree - 1].kind = 1; c->tree[c->ntree - 1].size = rr(9, 15);
            }
            c->ramp[c->nramp++] = (Ramp){ x + w * 0.5f, z + w * 0.5f, 9, 30, 2.6f, (uint8_t)(j & 1) };
            break;
        case D_AIRPORT:
            if (j == 8 && i == 7) { box(c, x + 10, z + 6, x + w, z + 34, 12, B_GLASS, 0xffffffff); box(c, x + 40, z + 60, x + 48, z + 68, 34, B_OFFICE, 0xffffffff); }
            if (j == 8 && i == 8) { box(c, x, z + 6, x + 70, z + 34, 12, B_GLASS, 0xffffffff); box(c, x + 88, z + 6, x + w + 10, z + 46, 14, B_SHED, 0xff58a0c8); }
            if (j == 8 && i == 9) { box(c, x + 10, z + 6, x + 58, z + 46, 14, B_SHED, 0xffe8a040); box(c, x + 74, z + 6, x + w, z + 46, 14, B_SHED, 0xff58a0c8); }
            break;
        case D_MOUNTAIN:
            for (int k = 0; k < 200 && c->ntree < MAXTREE; k++) {
                float px = x + rr(0, w), pz = z + rr(0, w), d = 1e9f;
                for (int m = 0; m < NPATH; m++) d = fminf(d, hypotf(px - MX0 - mpath[m][0], pz - MZ0 - mpath[m][2]));
                if (d < 12 || fabsf(px - TUNX) < 18) continue;
                tree(c, px, pz); Tree *t = &c->tree[c->ntree - 1]; t->kind = 1; t->y = mountain(px, pz); t->size = rr(8, 13);
            }
            break;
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
            if (j == 0) { c->nbox = 1; crane(c, x + 70, z + 10); crane(c, x + 70, z + 60); }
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
        if (c->district == D_DOWNTOWN || c->district == D_OLDTOWN) for (int k = 0; k < 8; k++) {        /* along the pavement */
            float t = (k & 1 ? 0.62f : 0.38f) * (CELL - ROADW), n = k & 4 ? CELL - ROADW - 4.2f : 4.2f;
            tree(c, i * CELL + HROAD + (k & 2 ? t : n), j * CELL + HROAD + (k & 2 ? n : t)); c->tree[c->ntree - 1].size = rr(4.2f, 5.4f);
        }
        for (int k = 0; k < 8; k++) {
            float a = i * CELL + HROAD + 1.2f, b = j * CELL + HROAD + 1.2f, s = CELL - ROADW - 2.4f, t = (k & 1) ? 0.72f : 0.28f;
            Lamp *l = &c->lamp[k];
            l->x = k < 2 ? a : k < 4 ? a + s : a + s * t;
            l->z = k < 4 ? b + s * t : k < 6 ? b : b + s;
            l->y = base(l->x, l->z);
            if (c->district >= D_FOREST || (c->district == D_CANAL && k < 4 && (l->z > CANAL0 - 2 && l->z < CANAL1 + 2))) l->broken = 1;
        }
    }
    workshops();
    for (int k = 0; k < 24; k++) {
        float x = 20 + k * 45 + rr(-8, 8), z = -24 - rr(0, 16);
        palms[k] = (Tree){ x, z, ground(x, z), rr(7, 9), 2 };
    }
    /* coffee: first at the sights, the rest in alleys and open blocks */
    static const float sight[][3] = { { MX0 + 146, MZ0 + 147, 99 }, { TUNX + 5, MZ0 + 146, 6 }, { GX(2) + 48, GZ(6) + 32, 99 }, { GX(6) + 48, GZ(6) + 32, 99 }, { GX(6) + 80, GZ(6) + 30, 9.5f },
        { 1200, RUNZ, 99 }, { 1500, RUNZ, 99 }, { 480, 1440, 99 }, { 300, -40, 99 }, { 900, -44, 99 }, { 5 * CELL, 880, 99 }, { 2 * CELL, 880, 99 }, { MX0 + 40, MZ0 + 212, 99 } };
    int n = 0;
    for (; n < (int)(sizeof sight / sizeof sight[0]); n++) { float x = sight[n][0], z = sight[n][1]; crates[n] = (Crate){ x, groundy(x, z, sight[n][2]), z, 0 }; }
    for (int k = 0; n < NCRATE && k < 6000; k++) {
        int i = (k * 37 + k / 100) % GRID, j = (k * 61 / 10 + k / 100) % GRID;
        Cell *c = &city[i][j];
        if (c->district == D_CANAL || c->district == D_GARAGE || c->district >= D_AIRPORT) continue;
        float x = i * CELL + HROAD + 6 + rr(2, 118), z = j * CELL + HROAD + 6 + rr(2, 118);
        if (c->nramp && k < 100) { x = c->ramp[0].x; z = c->ramp[0].z; }
        int ok = 1;
        for (int b = 0; b < c->nbox; b++)
            if (x > c->box[b].x0 - 2.5f && x < c->box[b].x1 + 2.5f && z > c->box[b].z0 - 2.5f && z < c->box[b].z1 + 2.5f) ok = 0;
        for (int t = 0; t < c->ntree; t++) if (hypotf(x - c->tree[t].x, z - c->tree[t].z) < 4) ok = 0;
        for (int m = 0; m < n; m++) if (hypotf(x - crates[m].x, z - crates[m].z) < 60) ok = 0;
        if (ok) crates[n++] = (Crate){ x, ground(x, z), z, 0 };
    }
    furnish();
}
