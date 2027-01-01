/* A whole city that comes from the disc while one moves (newyork/town.py): squares of 256 m around the player, towers from afar and a map of everything below.
   Part of stage.c for dc/city.c. Houses are roofs over the ground; what stands behind other houses is left out. (c) 2026 Pascal Papara, GPL v3 */
#include "town.h"
enum { AROUND = 4, SLOTS = 100, GRID = 5, SIGHT = 3000, FRONTS = 21, FLOORS_ = 4, TOWN_MOST = 27000, GOAL = 20000, SOIL = 3000 };
#define UNIT 2.f
#define WIDE_ 25600.f
enum { NO_WALL = 1, NO_WINDOWS = 2 };
typedef struct { int16_t low, high, x, y; uint16_t reach, first; uint8_t n, style, tint, floor; uint16_t tri, ntri; } House;
typedef struct { int16_t low, high; uint16_t first; uint8_t n, style, tint, pad_; uint16_t pad2_; } Tower;
typedef struct { uint32_t size, at; float across, up; } Face;
typedef struct { uint32_t k, first, n, points; } Row;
typedef struct Square_ {
    int x, y, n, nv, nstreets, ntrees, kind; volatile int state; uint8_t *file; uint32_t bytes; pvr_ptr_t map; pvr_poly_hdr_t *h; float x0, y0, away, top; uint16_t bands[6];
    const int16_t *land, (*corner)[2], (*point)[3], (*way)[3], (*tree)[4]; const House *house; const uint8_t *tri; const uint16_t *band; const Street *street;
} Square_;
static Square_ slot[SLOTS]; static int nw, nh, nrows, ntowers; static const uint32_t (*place_)[2]; static const int16_t *low_, (*far_)[2]; static const Row *row_; static const Tower *tower_; static float x0_, y0_;
static uint32_t roof_of[2][8]; static int dusk_; static pvr_poly_hdr_t *face, *flat, *soil, soil_flat[16], h_map, h_line, h_sea; static Face *faces; static int nfaces; static file_t city_f = FILEHND_INVALID; static volatile int over_; static kthread_t *reader; static float want_[2], ahead_[2]; static int night_; int town_reads, town_us[8];
/* Of each front there is the day or the night in the graphics memory. At dusk the nights come one after the other, and the city lights up */
static uint8_t lit_up[32], *face_room; static pvr_ptr_t face_at[32]; static volatile int face_job = -1, face_done; static file_t face_f; static uint32_t face_base;
static uint32_t face_bytes(int size) { uint32_t n = 2048 + 1; for (int k = size; k > 1; k /= 2) n += k * k / 4; return (n + 31) & ~31; }
static struct { float d; int16_t slot, i; } *seen_; static int nseen_; static int ready_[SLOTS], nready; static uint32_t shade_of[3];
enum { ROAD_, PAVEMENT_, LOT_, GRASS_, WATER_, SAND_, ROOF_, BLANKS };

static void *reading(void *p) {                          /* the nearest square that is missing, again and again */
    (void)p; while (!over_) {
        Square_ *q = NULL; for (int i = 0; i < SLOTS; i++) if (slot[i].state == 1 && (!q || slot[i].away < q->away)) q = &slot[i]; 
        if (!q && face_job >= 0 && !face_done) { const Face *o = &faces[face_job]; fs_seek(face_f, face_base + o->at, SEEK_SET); uint32_t n = face_bytes(o->size); face_done = fs_read(face_f, face_room, n) >= (ssize_t)n - 32 ? 1 : 2; continue; }
        if (!q) { thd_sleep(15); continue; }
        const uint32_t *w = place_[q->y * nw + q->x]; uint32_t n = (w[1] + 2047) & ~2047; uint8_t *b = memalign(32, n); if (!b) { thd_sleep(200); continue; }
        if (fs_seek(city_f, w[0] * 2048, SEEK_SET) < 0 || fs_read(city_f, b, n) < (ssize_t)w[1] || memcmp(b + 8, "NYC1", 4)) { free(b); thd_sleep(300); continue; } q->file = b; q->bytes = w[1]; town_reads++; q->state = 2;
    }
    return NULL;
}
static void drop(Square_ *q) { free(q->file); q->file = NULL; if (q->map) pvr_mem_free(q->map); q->map = NULL; q->state = 0; }
static void settled(Square_ *q) {                       /* a square that has arrived */
    uint32_t data = ((uint32_t *)q->file)[0], pic = ((uint32_t *)q->file)[1], at = (data + 31) & ~31; const uint16_t *c = (const uint16_t *)(q->file + 12); int nk = c[1], ntri = c[2], sum = 0;
    if (!q->h && !(q->h = memalign(32, sizeof *q->h))) return; if (!(q->map = pvr_mem_malloc((pic + 31) & ~31))) { drop(q); return; } pvr_txr_load(q->file + at, q->map, (pic + 31) & ~31);
    pvr_poly_cxt_t x; pvr_poly_cxt_txr(&x, PVR_LIST_OP_POLY, PVR_TXRFMT_PAL4BPP | PVR_TXRFMT_4BPP_PAL(0) | PVR_TXRFMT_TWIDDLED, 128, 128, q->map, PVR_FILTER_BILINEAR); x.txr.mipmap = PVR_MIPMAP_ENABLE; x.txr.uv_clamp = PVR_UVCLAMP_UV; x.txr.env = PVR_TXRENV_MODULATE; x.gen.culling = PVR_CULLING_NONE; x.gen.fog_type = PVR_FOG_TABLE; pvr_poly_compile(q->h, &x);
    uint8_t *small = realloc(q->file, at); if (small) q->file = small; c = (const uint16_t *)(q->file + 12);
    q->n = c[0]; q->nv = c[3]; for (int i = 0; i < 6; i++) { q->bands[i] = c[4 + i]; sum += c[4 + i]; } q->nstreets = c[10]; int nway = c[11]; q->ntrees = c[12]; q->kind = c[13];
    const uint8_t *p = q->file + 8 + 32; q->land = (const int16_t *)p; p += 52; q->house = (const House *)p; p += sizeof(House) * q->n; q->corner = (const int16_t (*)[2])p; p += 4 * nk; q->tri = p; p += (3 * ntri + 3) & ~3; q->point = (const int16_t (*)[3])p; p += (6 * q->nv + 3) & ~3; q->band = (const uint16_t *)p; p += (2 * sum + 3) & ~3; q->street = (const Street *)p; p += 16 * q->nstreets; q->way = (const int16_t (*)[3])p; p += (6 * nway + 3) & ~3; q->tree = (const int16_t (*)[4])p;
    q->x0 = x0_ + q->x * WIDE_; q->y0 = y0_ + q->y * WIDE_; q->top = 3000; for (int i = 0; i < q->n; i++) if (q->house[i].high * UNIT > q->top) q->top = q->house[i].high * UNIT; q->state = 3;
}
void town_near(float x, float y, float dx, float dy) {      /* where somebody is and how fast; every now and then. Reads what will be needed */
    want_[0] = x; want_[1] = y; ahead_[0] = x + dx * 2; ahead_[1] = y + dy * 2; int cx = (int)floorf((ahead_[0] - x0_) / WIDE_), cy = (int)floorf((ahead_[1] - y0_) / WIDE_); 
    if (face_done) { int i = face_job / 2; if (face_done == 1) { pvr_txr_load(face_room, face_at[i], face_bytes(faces[face_job].size)); lit_up[i] = face_job & 1; } face_job = -1; face_done = 0; } else if (face_job < 0) for (int i = 0; i < FRONTS + FLOORS_; i++) if (lit_up[i] != night_) { face_job = i * 2 + night_; break; }
    for (int i = 0; i < SLOTS; i++) { Square_ *q = &slot[i]; if (q->state == 2) { settled(q); break; } }
    for (int i = 0; i < SLOTS; i++) { Square_ *q = &slot[i]; if (!q->state) continue; float a = x0_ + (q->x + .5f) * WIDE_ - ahead_[0], b = y0_ + (q->y + .5f) * WIDE_ - ahead_[1]; q->away = sqrtf(a * a + b * b); if (q->state == 3 && (abs(q->x - cx) > AROUND || abs(q->y - cy) > AROUND)) drop(q); else if (q->state == 1 && (abs(q->x - cx) > AROUND || abs(q->y - cy) > AROUND)) q->state = 1; }
    for (int y_ = cy - AROUND; y_ <= cy + AROUND; y_++) for (int x_ = cx - AROUND; x_ <= cx + AROUND; x_++) {
        if (x_ < 0 || y_ < 0 || x_ >= nw || y_ >= nh || !place_[y_ * nw + x_][1]) continue; int have = 0, none = -1; for (int i = 0; i < SLOTS && !have; i++) { if (slot[i].state) have = slot[i].x == x_ && slot[i].y == y_; else none = i; } if (have || none < 0) continue;
        Square_ *q = &slot[none]; q->x = x_; q->y = y_; float a = x0_ + (x_ + .5f) * WIDE_ - ahead_[0], b = y0_ + (y_ + .5f) * WIDE_ - ahead_[1]; q->away = sqrtf(a * a + b * b); q->state = 1;
    }
}
int town_waits(void) { int n = 0; for (int i = 0; i < SLOTS; i++) n += slot[i].state == 1 || slot[i].state == 2; return n; }
static Square_ *under_(float x, float y) { int a = (int)floorf((x - x0_) / WIDE_), b = (int)floorf((y - y0_) / WIDE_); for (int i = 0; i < SLOTS; i++) if (slot[i].state == 3 && slot[i].x == a && slot[i].y == b) return &slot[i]; return NULL; }
static float on_land(const Square_ *q, float x, float y) {     /* two triangles in each cell, as the ground is drawn */
    float u = (x - q->x0) / (WIDE_ / 4), v = (y - q->y0) / (WIDE_ / 4); int i = u < 0 ? 0 : u >= 4 ? 3 : (int)u, j = v < 0 ? 0 : v >= 4 ? 3 : (int)v; u -= i; v -= j; const int16_t *a = q->land + j * GRID + i; float o = a[0], p = a[1], r = a[GRID], t = a[GRID + 1]; return UNIT * (u + v <= 1 ? o + (p - o) * u + (r - o) * v : t + (r - t) * (1 - u) + (p - t) * (1 - v));
}
float town_ground(float x, float y, float z) {           /* the highest thing to stand on that is not above z: the land or a bridge. Nothing known: -1e9 */
    const Square_ *q = under_(x, y); if (!q) return -1e9f; float best = on_land(q, x, y);
    for (int i = 0; i < SLOTS; i++) {
        const Square_ *o = &slot[i]; if (o->state != 3 || abs(o->x - q->x) > 1 || abs(o->y - q->y) > 1) continue; float px = (x - o->x0) / UNIT, py = (y - o->y0) / UNIT;
        for (int k = 0; k < o->nstreets; k++) { const Street *w = &o->street[k]; if (!(w->way & 4)) continue; const int16_t (*p)[3] = o->way + w->first; float half = w->wide * .25f + 30;
            for (int j = 0; j + 1 < w->n; j++) { float dx = p[j + 1][0] - p[j][0], dy = p[j + 1][1] - p[j][1], l = dx * dx + dy * dy, a = px - p[j][0], b = py - p[j][1], f = l > 0 ? (a * dx + b * dy) / l : 0; if (f < -.05f || f > 1.05f) continue; a -= f * dx; b -= f * dy; if (a * a + b * b > half * half) continue; float h = UNIT * (p[j][2] + (p[j + 1][2] - p[j][2]) * f) + 6; if (h <= z && h > best) best = h; } }
    }
    return best;
}
int town_solid(float x, float y, float z) {              /* in a house? */
    for (int i = 0; i < SLOTS; i++) {
        const Square_ *q = &slot[i]; if (q->state != 3) continue; float px = (x - q->x0) / UNIT, py = (y - q->y0) / UNIT, h = z / UNIT; if (px < -5000 || py < -5000 || px > 17800 || py > 17800) continue;
        for (int k = 0; k < q->n; k++) {
            const House *o = &q->house[k]; if (h > o->high || h + 60 < o->low || fabsf(px - o->x) > o->reach || fabsf(py - o->y) > o->reach) continue; const int16_t (*p)[2] = q->corner + o->first; int in = 0;
            for (int a = 0, b = o->n - 1; a < o->n; b = a++) if ((p[a][1] > py) != (p[b][1] > py) && px < (float)(p[b][0] - p[a][0]) * (py - p[a][1]) / (p[b][1] - p[a][1]) + p[a][0]) in ^= 1; if (in) return 1;
        }
    }
    return 0;
}
int town_squares(void) { return SLOTS; }
int town_streets(int i, const Street **q, const int16_t (**way)[3], float *x, float *y) { const Square_ *o = &slot[i]; if (i < 0 || i >= SLOTS || o->state != 3) return 0; *q = o->street; *way = o->way; *x = o->x0; *y = o->y0; return o->nstreets; }
int town_trees(int i, const int16_t (**t)[4], float *x, float *y) { const Square_ *o = &slot[i]; if (i < 0 || i >= SLOTS || o->state != 3) return 0; *t = o->tree; *x = o->x0; *y = o->y0; return o->ntrees; }

/* ---- drawing */
static inline void turned(T *o, float x, float y, float z) { float w = 1; mat_trans_nodiv(x, y, z, w); (void)w; if (z >= NEAR) { float q = 1 / z; o->x = 320 + x * q; o->y = 240 - y * q; o->w = q; } else { o->x = x; o->y = y; } o->z = z; }
static void square_matrix(float x, float y) {            /* from the units of a square to the picture */
    static matrix_t v __attribute__((aligned(8))); float d[3] = { x - eye[0], y - eye[1], -eye[2] }; for (int j = 0; j < 3; j++) { v[j][0] = ax[j] * zoom * UNIT; v[j][1] = ay[j] * zoom * UNIT; v[j][2] = az[j] * UNIT; v[j][3] = 0; }
    v[3][0] = dot(d, ax) * zoom; v[3][1] = dot(d, ay) * zoom; v[3][2] = dot(d, az); v[3][3] = 1; mat_load(&v);
}
static uint32_t lit_(const float *n, float k, const float *tint) { float d = -dot(n, s->light) * .86f + n[2] * .14f, l = d > 0 ? d : 0, low = 1 + .28f * d; return 0xff000000 | rgb(k * tint[0] * (all_[0] * low + sun_[0] * l * s->light_colour[0]), k * tint[1] * (all_[1] * low + sun_[1] * l * s->light_colour[1]), k * tint[2] * (all_[2] * low + sun_[2] * l * s->light_colour[2])); }
/* four corners, low and high in turn */
static void wall_(const T *q, float u0, float u1, float v0, float v1, uint32_t below, uint32_t above) {
    if (q[0].z >= NEAR && q[1].z >= NEAR && q[2].z >= NEAR && q[3].z >= NEAR) {
        if ((q[0].x < 0 && q[1].x < 0 && q[2].x < 0 && q[3].x < 0) || (q[0].x > 640 && q[1].x > 640 && q[2].x > 640 && q[3].x > 640)) return;
        put(q[0].x, q[0].y, q[0].w, u0, v0, below, 0); put(q[1].x, q[1].y, q[1].w, u0, v1, above, 0); put(q[2].x, q[2].y, q[2].w, u1, v0, below, 0); put(q[3].x, q[3].y, q[3].w, u1, v1, above, 1); return;
    }
    if (q[0].z < NEAR && q[1].z < NEAR && q[2].z < NEAR && q[3].z < NEAR) return;
    float uv[4][2] = { { u0, v0 }, { u0, v1 }, { u1, v0 }, { u1, v1 } }; static const uint16_t i[2][3] = { { 0, 1, 2 }, { 2, 1, 3 } }; for (int k = 0; k < 2; k++) { T t_[3] = { q[i[k][0]], q[i[k][1]], q[i[k][2]] }; for (int j = 0; j < 3; j++) t_[j].c = below; const T *p[3] = { t_, t_ + 1, t_ + 2 }; clipped(p, (const float (*)[2])uv, i[k]); }
}
static const float tints[8][3] = { { 1, 1, 1 }, { .93f, .90f, .86f }, { 1.02f, .97f, .90f }, { .86f, .87f, .90f }, { .97f, .92f, .92f }, { .90f, .93f, .90f }, { 1.05f, 1.03f, .98f }, { .82f, .80f, .78f } };
static const uint8_t blank_of[FRONTS] = { 0, 0, 1, 0, 3, 0, 2, 1, 3, 3, 1, 3, 0, 2, 3, 3, 3, 3, 3, 3, 3 };
/* One house from some way off: walls next to each other share their corners, each has one colour */
static void roof_(const T *q, const int16_t (*p)[2], const uint8_t *tri, int n, uint32_t k);
static void far_house(const int16_t (*p)[2], int n, float low, float high, int style, int tint, const uint8_t *tri, int ntri, int flags, float ex, float ey, float ez) {
    static T q[2][66]; static uint8_t seen[66]; if (n > 64) return; const int lit = lit_up[style]; const Face *f = &faces[style * 2 + lit]; float h = (high - low) * UNIT, up = f->up, v1 = 1 - h / up, at = 0; const float *c = tints[tint & 7]; const pvr_poly_hdr_t *on = NULL; int any = 0; const Face *b_ = &faces[2 * (FRONTS + FLOORS_) + BLANKS + blank_of[style]]; if (up < 2200 && h > 900) v1 = 1 - floorf(h / up * 4 + .5f) / 4;
    for (int i = 0, j = 1; i < n; i++, j = j + 1 < n ? j + 1 : 0) { seen[i] = !(flags && p[i][0] & 1) && (ex - p[i][0]) * (p[j][1] - p[i][1]) - (ey - p[i][1]) * (p[j][0] - p[i][0]) > 0; any |= seen[i]; } int top = ez > high && tri; if (!any && !top) return;
    for (int i = 0; i < n; i++) { float x = p[i][0], y = p[i][1]; turned(&q[1][i], x, y, high); if (q[1][i].z < NEAR) return; if (any) { turned(&q[0][i], x, y, low); if (q[0][i].z < NEAR) return; } }
    if (any) {
        int start = 0; while (start < n && seen[start ? start - 1 : n - 1]) start++; if (start == n) start = 0; T *held = NULL; float hu = 0, hv = 0; uint32_t hc = 0; const pvr_poly_hdr_t *run = NULL;
        for (int k = 0; k < n; k++) {
            int i = start + k; if (i >= n) i -= n; int j = i + 1 < n ? i + 1 : 0; if (!seen[i]) { if (held) { put(held->x, held->y, held->w, hu, hv, hc, 1); held = NULL; } run = NULL; continue; }
            float dx = p[j][0] - p[i][0], dy = p[j][1] - p[i][1], l = sqrtf(dx * dx + dy * dy), m[3] = { dy / l, -dx / l, 0 }; l *= UNIT; int blank = flags && p[i][1] & 1; const pvr_poly_hdr_t *want = blank ? &soil_flat[BLANKS + blank_of[style]] : &flat[style]; float u, v; uint32_t col;
            if (blank) { u = l / b_->across; v = 1 - h / b_->up; col = lit_(m, lit ? .7f : .96f, c); } else { u = l / f->across; if (up < 2200) { u = floorf(u * 4 + .5f) / 4; if (u < .25f) u = .25f; } v = v1; col = lit ? 0xff000000 | rgb(.9f * c[0], .9f * c[1], .92f * c[2]) : lit_(m, .96f, c); }
            if (want != run) { if (held) { put(held->x, held->y, held->w, hu, hv, hc, 1); held = NULL; } if (want != on) header(on = want); run = want; at = 0; put(q[0][i].x, q[0][i].y, q[0][i].w, 0, 1, col, 0); put(q[1][i].x, q[1][i].y, q[1][i].w, 0, v, col, 0); } else if (held) put(held->x, held->y, held->w, hu, hv, hc, 0);
            at -= u; put(q[0][j].x, q[0][j].y, q[0][j].w, at, 1, col, 0); held = &q[1][j]; hu = at; hv = v; hc = col;
        }
        if (held) put(held->x, held->y, held->w, hu, hv, hc, 1);
    }
    if (top) roof_(q[1], p, tri, ntri, roof_of[dusk_][(tint >> 3) & 7]);
}
/* triangles that lie next to each other in the file are drawn as one band */
static void roof_(const T *q, const int16_t (*p)[2], const uint8_t *tri, int n, uint32_t k) {
    header(&soil[ROOF_]); const float e = UNIT / 1200; int a = -1, b = -1;
    for (int i = 0; i < n; i++, tri += 3) {
        int next = i + 1 < n && tri[3] == tri[1] && tri[4] == tri[2]; if (!(a == tri[0] && b == tri[1])) { for (int j = 0; j < 2; j++) { const T *o = &q[tri[j]]; put(o->x, o->y, o->w, p[tri[j]][0] * e, p[tri[j]][1] * e, k, 0); } } const T *o = &q[tri[2]]; put(o->x, o->y, o->w, p[tri[2]][0] * e, p[tri[2]][1] * e, k, !next); a = next ? tri[1] : -1; b = next ? tri[2] : -1;
    }
}
/* one house. near: how far it is. flags: the corners say which walls are hidden */
static void house_(const int16_t (*p)[2], int n, float low, float high, int style, int tint, int floor, const uint8_t *tri, int ntri, float near, int flags, float ex, float ey, float ez) {
    const int night_ = lit_up[style];     /* of this front */
    static T q[2][66]; float top = high, h = (high - low) * UNIT; if (n > 64) return; int first = near > 12000 || !floor || h < 700; float split = first ? low : low + 235; const Face *f = &faces[style * 2 + night_]; float up = f->up, v1 = 1 - h / up; if (up < 2200 && h > 900) v1 = 1 - floorf(h / up * 4 + .5f) / 4;
    const float *c = tints[tint & 7]; float fade = night_ ? 1 : near > 60000 ? .9f : .74f; const pvr_poly_hdr_t *on = NULL; uint32_t done[3] = { 0 }; (void)done; static T mid_[66];
    for (int i = 0; i < n; i++) { float x = p[i][0], y = p[i][1]; turned(&q[0][i], x, y, low); turned(&q[1][i], x, y, top); if (!first) turned(&mid_[i], x, y, split); }
    for (int i = 0, j = 1; i < n; i++, j = j + 1 < n ? j + 1 : 0) {
        int g = flags ? (p[i][0] & 1) | (p[i][1] & 1) << 1 : 0; if (g & NO_WALL) continue; float dx = p[j][0] - p[i][0], dy = p[j][1] - p[i][1]; if ((ex - p[i][0]) * dy - (ey - p[i][1]) * dx <= 0) continue;
        float l = sqrtf(dx * dx + dy * dy), m[3] = { dy / l, -dx / l, 0 }; l *= UNIT; uint32_t above, below; if (night_) { above = 0xff000000 | rgb(.9f * c[0], .9f * c[1], .92f * c[2]); below = above; } else { above = lit_(m, 1, c); below = lit_(m, fade, c); }
        const Face *o = f; const pvr_poly_hdr_t *want = &face[style]; float u = l / f->across, v = v1; if (g & NO_WINDOWS) { o = &faces[2 * (FRONTS + FLOORS_) + BLANKS + blank_of[style]]; want = &soil[BLANKS + blank_of[style]]; u = l / o->across; v = 1 - h / o->up; if (night_) above = below = lit_(m, .7f, c); } else if (up < 2200) { u = floorf(u * 4 + .5f) / 4; if (u < .25f) { u = .25f; if (l < 130) { want = &soil[BLANKS + blank_of[style]]; u = l / 900; if (night_) above = below = lit_(m, .7f, c); } } }
        T r[4] = { q[0][i], q[1][i], q[0][j], q[1][j] }; if (want != on) header(on = want);
        if (first || g & NO_WINDOWS) { wall_(r, u, 0, 1, v, below, above); continue; }
        T t_[4] = { mid_[i], q[1][i], mid_[j], q[1][j] }; wall_(t_, u, 0, 1, 1 - (h - 470) / up, below, above); T b[4] = { q[0][i], mid_[i], q[0][j], mid_[j] }; const Face *e = &faces[2 * (FRONTS + floor - 1) + night_]; float w = floorf(l / e->across * 4 + .5f) / 4; if (w < .25f) w = .25f; if (lit_up[FRONTS + floor - 1]) below = 0xffffffff; else if (night_) below = lit_(m, fade, c); header(on = &face[FRONTS + floor - 1]); wall_(b, w, 0, .99f, .01f, below, below);
    }
    if (ez <= high || !tri) return; header(&soil[ROOF_]); uint32_t k = roof_of[dusk_][(tint >> 3) & 7];
    int whole = 1; for (int i = 0; i < n; i++) whole &= q[1][i].z >= NEAR; if (whole) { roof_(q[1], p, tri, ntri, k); return; }
    for (int i = 0; i < ntri; i++, tri += 3) { const T *a[3] = { &q[1][tri[0]], &q[1][tri[1]], &q[1][tri[2]] }; if (a[0]->z < NEAR || a[1]->z < NEAR || a[2]->z < NEAR) { if (a[0]->z < NEAR && a[1]->z < NEAR && a[2]->z < NEAR) continue; float uv[3][2]; T t_[3]; for (int b = 0; b < 3; b++) { uv[b][0] = p[tri[b]][0] * (UNIT / 1200); uv[b][1] = p[tri[b]][1] * (UNIT / 1200); t_[b] = *a[b]; t_[b].c = k; } static const uint16_t w[3] = { 0, 1, 2 }; const T *z[3] = { t_, t_ + 1, t_ + 2 }; clipped(z, (const float (*)[2])uv, w); continue; }
        for (int b = 0; b < 3; b++) put(a[b]->x, a[b]->y, a[b]->w, p[tri[b]][0] * (UNIT / 1200), p[tri[b]][1] * (UNIT / 1200), k, b == 2); }
}
static void in_order(void) {                            /* what is near first: as exactly as needed */
    enum { N = 512 }; static uint16_t n[N + 1]; static __typeof__(*seen_) *other; if (!other && !(other = malloc(SIGHT * sizeof *other))) return; memset(n, 0, sizeof n);
    #define BIN(x) ({ int b = (x) < 40000 ? (int)((x) * (256 / 40000.f)) : 256 + (int)(((x) - 40000) * (256 / 160000.f)); b < N ? b : N - 1; })
    for (int i = 0; i < nseen_; i++) n[BIN(seen_[i].d) + 1]++; for (int i = 0; i < N; i++) n[i + 1] += n[i]; for (int i = 0; i < nseen_; i++) other[n[BIN(seen_[i].d)]++] = seen_[i]; void *t = seen_; seen_ = other; other = t;
}
static float veil2[HH / 4][HW / 4]; static int veil2_on;      /* of each 4 x 4 places the one that is farthest away */
static void veil2_made(void) { for (int j = 0; j < HH / 4; j++) for (int i = 0; i < HW / 4; i++) { float least = 1e9f; for (int k = 0; k < 4; k++) { const float *a = veil[j * 4 + k] + i * 4; for (int l = 0; l < 4; l++) if (a[l] < least) least = a[l]; } veil2[j][i] = least; } veil2_on = 1; }
/* An upright column, roughly: is it behind the big fronts wherever one could see it? */
static int behind_(float x, float y, float low, float high, float r) {
    float d[3] = { x - eye[0], y - eye[1], (low + high) * .5f - eye[2] }, h = (high - low) * .5f, z = dot(d, az), e = r * sqrtf(1 - az[2] * az[2]) + h * fabsf(az[2]), z0 = z - e, z1 = z + e; if (z0 < NEAR * 2) return 0; float w0 = 1 / z0, w1 = 1 / z1, a = dot(d, ax) * zoom, b = dot(d, ay) * zoom, f = (r * sqrtf(ay[0] * ay[0] + ay[1] * ay[1]) + h * fabsf(ay[2])) * zoom, l = a - r * zoom, m = a + r * zoom, t = b + f, u = b - f;
    l *= l < 0 ? w0 : w1; m *= m > 0 ? w0 : w1; t *= t > 0 ? w0 : w1; u *= u < 0 ? w0 : w1; l = (320 + l) * (1.f / SQUARE) - .5f; m = (320 + m) * (1.f / SQUARE) + .5f; t = (240 - t) * (1.f / SQUARE) - .5f; u = (240 - u) * (1.f / SQUARE) + .5f; if (m < 0 || u < 0 || l >= HW || t >= HH) return 1;
    int i0 = l < 0 ? 0 : (int)l, i1 = m >= HW ? HW - 1 : (int)m, j0 = t < 0 ? 0 : (int)t, j1 = u >= HH ? HH - 1 : (int)u; w0 *= 1.01f; if (veil2_on) { int a = 1; for (int j = j0 >> 2; j <= j1 >> 2 && a; j++) for (int i = i0 >> 2; i <= i1 >> 2; i++) if (veil2[j][i] < w0) { a = 0; break; } if (a) return 1; }
    for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) if (veil[j][i] < w0) return 0; return 1;
}
/* What will be drawn. The big fronts near the eye go into the small picture of hide.h first: then nothing behind them has to be drawn, neither houses nor cars */
static float fewer = 1; static int drawn_;                /* houses smaller than this from here are left out: so many that the picture is done in time */
static void looks_for(Square_ *q, int k, float least) {
    int poor = 0; float z; for (int i = 0; i < q->n && nseen_ < SIGHT && poor < 20; i++) {       /* the largest come first */
        const House *o = &q->house[i]; float r = o->reach * UNIT, h = (o->high - o->low) * UNIT, c[3] = { q->x0 + o->x * UNIT, q->y0 + o->y * UNIT, (o->low + o->high) * (UNIT / 2) }, a = c[0] - eye[0], b = c[1] - eye[1], f = a * az[0] + b * az[1]; if (f < -r - h) continue;
        float d = sqrtf(a * a + b * b) - r; if (d < 1) d = 1; if ((h < r ? h : r) < d * least && h * r < d * d * least * least * 12) { poor++; continue; } poor = 0;
        if (!visible(c, sqrtf(r * r + h * h / 4), &z)) continue; if (veil2_on && behind_(c[0], c[1], o->low * UNIT, o->high * UNIT, r)) continue; seen_[nseen_].d = d; seen_[nseen_].slot = k; seen_[nseen_++].i = i;
    }
}
/* First the houses nearby, whose fronts go into the small picture; then of each square farther away only what rises above them */
static void town_sight(float ease) {
    (void)ease; uint64_t t0 = timer_us_gettime64(); float more = drawn_ / (float)GOAL; fewer *= more > 1.3f ? 1.12f : more > 1.03f ? 1.03f : more < .93f ? .985f : 1; fewer = fewer < .6f ? .6f : fewer > 6 ? 6 : fewer;
    nseen_ = nready = 0; float z; static float away_[SLOTS]; if (!place_) return;
    for (int i = 0; i < SLOTS; i++) { Square_ *q = &slot[i]; if (q->state != 3) continue; float c[3] = { q->x0 + WIDE_ / 2, q->y0 + WIDE_ / 2, 2000 }; if (!visible(c, 22000, &z)) { if (!visible((float[3]){ c[0], c[1], 20000 }, 24000, &z)) continue; } float a = fabsf(eye[0] - c[0]) - WIDE_ / 2, b = fabsf(eye[1] - c[1]) - WIDE_ / 2; a = a < 0 ? 0 : a; b = b < 0 ? 0 : b; q->away = away_[i] = sqrtf(a * a + b * b); int k = nready++; while (k > 0 && away_[ready_[k - 1]] > away_[i]) { ready_[k] = ready_[k - 1]; k--; } ready_[k] = i; }
    float low_eye = eye[2] < 1500 ? 1 : eye[2] > 7500 ? 0 : (7500 - eye[2]) / 6000, least = (.0045f + .0035f * low_eye) * fewer; const float beside = 15000;
    veiled = veil2_on = 0; memset(veil, 0, sizeof veil); int k = 0; for (; k < nready && away_[ready_[k]] < beside; k++) looks_for(&slot[ready_[k]], ready_[k], least); in_order(); int left = 0, near_ones = nseen_;
    for (int m = 0; m < near_ones; m++) {
        const Square_ *q = &slot[seen_[m].slot]; const House *o = &q->house[seen_[m].i]; if (veiled && behind_(q->x0 + o->x * UNIT, q->y0 + o->y * UNIT, o->low * UNIT, o->high * UNIT, o->reach * UNIT)) continue; seen_[left++] = seen_[m];
        float h = (o->high - o->low) * UNIT; if (veil2_on) continue; if (veiled > 190) { veil2_made(); continue; } if (h < 500 || h < seen_[m].d * .06f) continue; const int16_t (*p)[2] = q->corner + o->first; float ex = (eye[0] - q->x0) / UNIT, ey = (eye[1] - q->y0) / UNIT;
        for (int i = 0, j = o->n - 1; i < o->n; j = i++) { float dx = p[i][0] - p[j][0], dy = p[i][1] - p[j][1]; if ((ex - p[j][0]) * dy - (ey - p[j][1]) * dx <= 0 || dx * dx + dy * dy < 160 * 160) continue; float xa = q->x0 + p[j][0] * UNIT, ya = q->y0 + p[j][1] * UNIT, xb = q->x0 + p[i][0] * UNIT, yb = q->y0 + p[i][1] * UNIT, lo = o->low * UNIT, hi = o->high * UNIT; Wall w[2] = { { { { xa, ya, lo }, { xa, ya, hi }, { xb, yb, lo } }, 1 }, { { { xa, ya, hi }, { xb, yb, hi }, { xb, yb, lo } }, 1 } }; veiled += paint(&w[0], NULL) + paint(&w[1], NULL); }
    }
    if (!veil2_on) veil2_made(); nseen_ = left; town_us[2] = near_ones; uint64_t t1 = timer_us_gettime64();
    for (; k < nready; k++) { Square_ *q = &slot[ready_[k]]; if (behind_(q->x0 + WIDE_ / 2, q->y0 + WIDE_ / 2, -2000, q->top, WIDE_ * .72f)) continue; looks_for(q, ready_[k], least); }
    town_us[0] = t1 - t0; town_us[1] = timer_us_gettime64() - t1; town_us[3] = nseen_;
}
static void soils(Square_ *q) {                          /* the ground from near */
    const float n[3] = { 0, 0, 1 }, one[3] = { 1, 1, 1 }, lamp[3] = { 1.25f, 1.0f, .68f }; uint32_t c = lit_(n, 1, night_ ? lamp : one); static T o[SOIL]; static float uv[3][2]; if (q->nv > SOIL) return; for (int i = 0; i < q->nv; i++) { const int16_t *p = q->point[i]; turned(&o[i], p[0], p[1], p[2]); }
    const uint16_t *w = q->band; for (int k = 0; k < 6; k++) {
        const uint16_t *end = w + q->bands[k]; if (w == end) continue; header(&soil[k]); float e = UNIT / faces[2 * (FRONTS + FLOORS_) + k].across;
        while (w < end) {
            const uint16_t *b = w; int whole = 1, left = 1, right = 1, above = 1, below = 1; for (; *w != 0xffff; w++) { const T *p = &o[*w]; if (p->z < NEAR) { whole = 0; continue; } left &= p->x < 0; right &= p->x > 640; above &= p->y < 0; below &= p->y > 480; } w++;
            if (whole) { if (left || right || above || below) continue; for (const uint16_t *i = b; *i != 0xffff; i++) { const T *p = &o[*i]; const int16_t *a = q->point[*i]; put(p->x, p->y, p->w, a[0] * e, a[1] * e, c, i[1] == 0xffff); } continue; }
            for (const uint16_t *i = b; i[2] != 0xffff && i[1] != 0xffff; i++) { T t_[3]; int in = 0; for (int j = 0; j < 3; j++) { t_[j] = o[i[j]]; t_[j].c = c; in += t_[j].z >= NEAR; uv[j][0] = q->point[i[j]][0] * e; uv[j][1] = q->point[i[j]][1] * e; } if (!in) continue; static const uint16_t w3[3] = { 0, 1, 2 }; const T *p[3] = { t_, t_ + 1, t_ + 2 }; clipped(p, (const float (*)[2])uv, w3); }
        }
    }
}
static void sheet(const T *o, int wide, int n, float u0, float v0, float du, float dv, uint32_t c) {      /* a net of places with one picture on it */
    int whole = 1; for (int i = 0; i < wide * n; i++) whole &= o[i].z >= NEAR;
    if (whole) { for (int j = 0; j + 1 < n; j++) for (int i = 0; i < wide; i++) { const T *a = &o[(j + 1) * wide + i], *b = &o[j * wide + i]; put(a->x, a->y, a->w, u0 + i * du, v0 + (j + 1) * dv, c, 0); put(b->x, b->y, b->w, u0 + i * du, v0 + j * dv, c, i + 1 == wide); } return; }
    for (int j = 0; j + 1 < n; j++) for (int i = 0; i + 1 < wide; i++) { T q[4] = { o[(j + 1) * wide + i], o[j * wide + i], o[(j + 1) * wide + i + 1], o[j * wide + i + 1] }; if (q[0].z < NEAR || q[1].z < NEAR || q[2].z < NEAR || q[3].z < NEAR) { float uv[4][2]; if (q[0].z < NEAR && q[1].z < NEAR && q[2].z < NEAR && q[3].z < NEAR) continue; for (int k = 0; k < 4; k++) { uv[k][0] = u0 + (i + (k >> 1)) * du; uv[k][1] = v0 + (j + !(k & 1)) * dv; q[k].c = c; } static const uint16_t w[2][3] = { { 0, 1, 2 }, { 2, 1, 3 } }; for (int k = 0; k < 2; k++) { const T *p[3] = { &q[w[k][0]], &q[w[k][1]], &q[w[k][2]] }; clipped(p, (const float (*)[2])uv, w[k]); } continue; }
        for (int k = 0; k < 4; k++) put(q[k].x, q[k].y, q[k].w, u0 + (i + (k >> 1)) * du, v0 + (j + !(k & 1)) * dv, c, k == 3); }
}
static void lines(const Square_ *q) {                    /* what is painted on the streets, and bridges */
    for (int k = 0; k < q->nstreets; k++) {
        const Street *w = &q->street[k]; const int16_t (*p)[3] = q->way + w->first; int up = w->way & 4, way = w->way & 3; float half = w->wide * .25f; T o[4];
        float mx = q->x0 + p[w->n / 2][0] * UNIT - eye[0], my = q->y0 + p[w->n / 2][1] * UNIT - eye[1], d = sqrtf(mx * mx + my * my), dist = 0; if (d > (up ? 160000 : 32000)) continue;
        if (up) {
            const float n[3] = { 0, 0, 1 }, side_[3] = { .7f, .7f, 0 }, one[3] = { 1, 1, 1 }, grey[3] = { .62f, .62f, .6f }; uint32_t c = lit_(n, 1, one), e = lit_(side_, .8f, grey); float had[2] = { 0, 0 };
            for (int i = 0; i + 1 < w->n; i++) {
                float dx = p[i + 1][0] - p[i][0], dy = p[i + 1][1] - p[i][1], l = sqrtf(dx * dx + dy * dy); if (l < 1) continue; float a = -dy / l * half, b = dx / l * half; if (!i) { had[0] = a; had[1] = b; } float na = a, nb = b; if (i + 2 < w->n) { float ex = p[i + 2][0] - p[i + 1][0], ey = p[i + 2][1] - p[i + 1][1], m = sqrtf(ex * ex + ey * ey); if (m > 1) { na = (a - ey / m * half) / 2; nb = (b + ex / m * half) / 2; } }
                const float x[4] = { p[i][0] - had[0], p[i][0] + had[0], p[i + 1][0] - na, p[i + 1][0] + na }, y[4] = { p[i][1] - had[1], p[i][1] + had[1], p[i + 1][1] - nb, p[i + 1][1] + nb }, z[2] = { p[i][2] + 3, p[i + 1][2] + 3 }; header(&soil[ROAD_]); for (int j = 0; j < 4; j++) turned(&o[j], x[j], y[j], z[j >> 1]); wall_(o, 0, dist / 450 + l / 450, 0, 0, c, c);
                { float u1 = half * 2 / 450, v_ = dist / 450, v2 = (dist + l) / 450; T r[4] = { o[0], o[1], o[2], o[3] }; if (r[0].z >= NEAR && r[1].z >= NEAR && r[2].z >= NEAR && r[3].z >= NEAR) { put(r[0].x, r[0].y, r[0].w, 0, v_, c, 0); put(r[1].x, r[1].y, r[1].w, u1, v_, c, 0); put(r[2].x, r[2].y, r[2].w, 0, v2, c, 0); put(r[3].x, r[3].y, r[3].w, u1, v2, c, 1); } }
                if (d < 45000) { header(&soil[BLANKS + 3]); for (int j = 0; j < 2; j++) { T r[4]; turned(&r[0], x[j], y[j], z[0] - 55); turned(&r[1], x[j], y[j], z[0] + 45); turned(&r[2], x[j + 2], y[j + 2], z[1] - 55); turned(&r[3], x[j + 2], y[j + 2], z[1] + 45); wall_(r, 0, l / 600, .2f, 0, e, e); }
                    { T r[4]; turned(&r[0], x[0], y[0], z[0] - 55); turned(&r[1], x[1], y[1], z[0] - 55); turned(&r[2], x[2], y[2], z[1] - 55); turned(&r[3], x[3], y[3], z[1] - 55); if (eye[2] < z[0] * UNIT) wall_(r, 0, l / 600, 1, 0, e, e); }
                    float g = on_land(q, q->x0 + p[i][0] * UNIT, q->y0 + p[i][1] * UNIT) / UNIT; if (i && z[0] - g > 200) for (int s_ = -1; s_ < 2; s_ += 2) { float px = p[i][0] + a * .7f * s_, py = p[i][1] + b * .7f * s_, t_ = 45; for (int j = 0; j < 2; j++) { T r[4]; float ux = j ? t_ : -t_, uy = t_; turned(&r[0], px - ux, py - uy, g - 50); turned(&r[1], px - ux, py - uy, z[0] - 50); turned(&r[2], px + ux, py + uy, g - 50); turned(&r[3], px + ux, py + uy, z[0] - 50); wall_(r, 0, .2f, (z[0] - g) / 600, 0, e, e); } } }
                had[0] = na; had[1] = nb; dist += l;
            }
        }
        if (d > 22000 || w->way & 8) continue; header(&h_line); const float n[3] = { 0, 0, 1 }, white[3] = { night_ ? 1.1f : .95f, night_ ? .92f : .95f, night_ ? .66f : .92f }, yellow[3] = { .95f, .72f, .16f }; uint32_t cw = lit_(n, 1, white), cy = lit_(n, 1, yellow); int lanes = w->lanes < 1 ? 1 : w->lanes; float lw = 160, all = 0, run = 0; for (int i = 0; i + 1 < w->n; i++) { float a = p[i + 1][0] - p[i][0], b = p[i + 1][1] - p[i][1]; all += sqrtf(a * a + b * b); }
        float cut[2] = { w->way & 16 ? 620 : 0, w->way & 32 ? 620 : 0 }, lift = up ? 5 : 2;
        for (int i = 0; i + 1 < w->n; i++) {
            float dx = p[i + 1][0] - p[i][0], dy = p[i + 1][1] - p[i][1], l = sqrtf(dx * dx + dy * dy); if (l < 1) continue; dx /= l; dy /= l; float from = cut[0] - run, to = all - cut[1] - run, z0 = p[i][2] + lift, dz = (p[i + 1][2] - p[i][2]) / l; if (from < 0) from = 0; if (to > l) to = l;
            #define STRIPE(a_, b_, off, w_, col) do { float A = a_, B = b_, O = off, W = w_; for (int j = 0; j < 4; j++) { float f = j & 2 ? B : A, g = O + (j & 1 ? W : -W); turned(&o[j], p[i][0] + dx * f - dy * g, p[i][1] + dy * f + dx * g, z0 + dz * f); } for (int j = 0; j < 4; j++) o[j].w *= 1.0015f; wall_(o, 0, 0, 0, 0, col, col); } while (0)
            if (to > from) for (int j = 1; j < lanes; j++) {
                float off = (j - lanes * .5f) * lw; if (!way && j * 2 == lanes) { STRIPE(from, to, off - 7, 3, cy); STRIPE(from, to, off + 7, 3, cy); continue; }
                for (float a = ceilf((run + from) / 600) * 600 - run; a < to; a += 600) { float e = a + 150 > to ? to : a + 150, ex = q->x0 + (p[i][0] + dx * a) * UNIT - eye[0], ey = q->y0 + (p[i][1] + dy * a) * UNIT - eye[1]; if (ex * ex + ey * ey < 12000.f * 12000) STRIPE(a, e, off, 4, cw); }
            }
            for (int e = 0; e < 2; e++) if (w->way & (e ? 32 : 16) && !up && d < 16000) {       /* where people cross: bars, and the line where cars stop */
                float a = e ? all - 560 - run : 380 - run; if (a < 0 || a + 180 > l) continue; for (float g = -half + 30; g < half - 20; g += 62) STRIPE(a, a + 180, g, 15, cw); float b = e ? a - 60 : a + 230; if (b > 0 && b + 20 < l) { if (way == 0) STRIPE(b, b + 16, e ? half * .5f : -half * .5f, half * .46f, cw); else if ((way == 1) == (e == 1)) STRIPE(b, b + 16, 0, half * .94f, cw); }
            }
            run += l;
        }
    }
}
#include "marks_draw.h"
/* The sea lies equally high everywhere. Over all of it one sheet that mirrors the sky: hardly when one looks down, almost only that far out. Land hides it where there is land */
static void town_sea(void) {
    enum { RINGS = 13, AROUND_ = 28 }; static const float step[RINGS] = { 0, .5f, 1.1f, 1.9f, 3, 4.8f, 7.5f, 12, 20, 36, 70, 160, 1e6f }; const float level = 100; float h = eye[2] - level; if (!place_ || h < 30) return; if (h > 30000) h = 30000;
    static T o[2][AROUND_ + 1]; static float uv_[2][AROUND_ + 1][2]; const float wide = faces[2 * (FRONTS + FLOORS_) + 12].across, t = (timer_us_gettime64() % 600000000) * 1e-6f, su = fmodf(eye[0] / wide, 64) + t * .021f, sv = fmodf(eye[1] / wide, 64) + t * .013f; float c_[3]; for (int i = 0; i < 3; i++) c_[i] = (sky_c[1][i] * .7f + sky_c[2][i] * .3f) * 1.5f;
    square_matrix(eye[0], eye[1]); header(&h_sea);
    for (int r = 0; r < RINGS; r++) {
        float far_ = h * step[r]; if (far_ > FAR) far_ = FAR; int k = r & 1; float s_ = h / sqrtf(h * h + far_ * far_), f = 1 - s_; f = f * f; f = .03f + .87f * f * f; uint32_t c = (uint32_t)(f * 255) << 24 | rgb(c_[0], c_[1], c_[2]);
        for (int i = 0; i <= AROUND_; i++) { float a = i * 2 * PI / AROUND_, x = cosf(a) * far_, y = sinf(a) * far_; T *p = &o[k][i]; turned(p, x / UNIT, y / UNIT, level / UNIT); p->c = c; uv_[k][i][0] = su + x / wide; uv_[k][i][1] = sv + y / wide; }
        if (r) for (int i = 0; i < AROUND_; i++) {
            const T *q[4] = { &o[!k][i], &o[k][i], &o[!k][i + 1], &o[k][i + 1] }; const float *w[4] = { uv_[!k][i], uv_[k][i], uv_[!k][i + 1], uv_[k][i + 1] }; int in = 0; for (int j = 0; j < 4; j++) in += q[j]->z >= NEAR; if (!in) continue;
            if (in == 4) { if ((q[0]->x < 0 && q[1]->x < 0 && q[2]->x < 0 && q[3]->x < 0) || (q[0]->x > 640 && q[1]->x > 640 && q[2]->x > 640 && q[3]->x > 640) || (q[0]->y > 480 && q[1]->y > 480 && q[2]->y > 480 && q[3]->y > 480)) continue; for (int j = 0; j < 4; j++) put(q[j]->x, q[j]->y, q[j]->w, w[j][0], w[j][1], q[j]->c, j == 3); continue; }
            float u4[4][2]; for (int j = 0; j < 4; j++) { u4[j][0] = w[j][0]; u4[j][1] = w[j][1]; } static const uint16_t n[2][3] = { { 0, 1, 2 }, { 2, 1, 3 } }; for (int j = 0; j < 2; j++) { const T *p[3] = { q[n[j][0]], q[n[j][1]], q[n[j][2]] }; clipped(p, (const float (*)[2])u4, n[j]); }
        }
        if (far_ >= FAR) break;
    }
}
static void town_draw(float ease) {
    uint64_t t0 = timer_us_gettime64();
    if (!place_) return; static int been; night_ = dark > .45f; const float n[3] = { 0, 0, 1 }, one[3] = { 1, 1, 1 }, dim_[3] = { .8f, .8f, .84f }; static const float lamp[3] = { 1.2f, 1.0f, .74f }; shade_of[0] = lit_(n, 1, night_ ? lamp : one); shade_of[1] = lit_(n, .7f, dim_); shade_of[2] = lit_(n, .95f, one); been++; dusk_ = night_; static const float tar[8][3] = { { .95f, .94f, .92f }, { .62f, .60f, .58f }, { .74f, .68f, .62f }, { .50f, .50f, .52f }, { 1.15f, 1.15f, 1.16f }, { .80f, .78f, .74f }, { .60f, .50f, .44f }, { .70f, .72f, .74f } }; for (int k = 0; k < 2; k++) for (int j = 0; j < 8; j++) roof_of[k][j] = lit_(n, k ? .8f : 1, tar[j]);
    static T net[25]; const float far_sheet = eye[2] > 12000 ? 9000 : 17000;
    for (int k = 0; k < nready; k++) { Square_ *q = &slot[ready_[k]]; if (q->away > 5000 && behind_(q->x0 + WIDE_ / 2, q->y0 + WIDE_ / 2, -1000, q->land[12] * UNIT + 300, WIDE_ * .72f)) continue; square_matrix(q->x0, q->y0); if (q->away < far_sheet) { soils(q); } else { for (int j = 0; j < 25; j++) turned(&net[j], j % 5 * 3200, j / 5 * 3200, q->land[j]); header(q->h); if (q->away > 90000) { for (int j = 1; j < 9; j++) net[j] = net[j / 3 * 10 + j % 3 * 2]; sheet(net, 3, 3, 0, 0, .5f, .5f, shade_of[0]); } else sheet(net, 5, 5, 0, 0, .25f, .25f, shade_of[0]); } }
    for (int k = 0; k < nready; k++) { Square_ *q = &slot[ready_[k]]; if (q->nstreets) { square_matrix(q->x0, q->y0); lines(q); } }
    town_us[4] = timer_us_gettime64() - t0; town_us[6] = stage_vertices;
    int last = -1; float ex = 0, ey = 0; for (int k = 0; k < nseen_ && stage_vertices < TOWN_MOST; k++) { const Square_ *q = &slot[seen_[k].slot]; const House *o = &q->house[seen_[k].i]; if (seen_[k].slot != last) { square_matrix(q->x0, q->y0); last = seen_[k].slot; ex = (eye[0] - q->x0) / UNIT; ey = (eye[1] - q->y0) / UNIT; } if (seen_[k].d > 16000) far_house(q->corner + o->first, o->n, o->low, o->high, o->style, o->tint, q->tri + 3 * o->tri, o->ntri, 1, ex, ey, eye[2] / UNIT); else house_(q->corner + o->first, o->n, o->low, o->high, o->style, o->tint, o->floor, q->tri + 3 * o->tri, o->ntri, seen_[k].d, 1, ex, ey, eye[2] / UNIT); }
    (void)ease; float more; drawn_ = stage_vertices; /* the rest of the city: the map of everything, and its towers */
    static uint8_t here_[256 * 32]; memset(here_, 0, sizeof here_); for (int i = 0; i < SLOTS; i++) if (slot[i].state == 3) here_[(slot[i].y * nw + slot[i].x) >> 3] |= 1 << ((slot[i].y * nw + slot[i].x) & 7);
    int cx = (int)((eye[0] - x0_) / WIDE_), cy = (int)((eye[1] - y0_) / WIDE_), r = (int)(FAR / WIDE_), begun = 0; square_matrix(x0_, y0_); float z;
    for (int y = cy - r; y <= cy + r; y++) for (int x = cx - r; x <= cx + r; x++) {
        int in = x >= 0 && y >= 0 && x < nw && y < nh, k = y * nw + x; if (in && here_[k >> 3] >> (k & 7) & 1) continue; float c[3] = { x0_ + (x + .5f) * WIDE_, y0_ + (y + .5f) * WIDE_, 1000 }; if (!visible(c, 19000, &z)) continue; if (!begun) { header(&h_map); begun = 1; }
        T o[4]; float u[2], v[2]; for (int j = 0; j < 4; j++) { int a = x + (j & 1), b = y + (j >> 1), a_ = a < 0 ? 0 : a > nw ? nw : a, b_ = b < 0 ? 0 : b > nh ? nh : b; u[j & 1] = (float)a_ / nw; v[j >> 1] = (float)b_ / nh; square_matrix(x0_ + a * WIDE_, y0_ + b * WIDE_); turned(&o[j], 0, 0, low_[b_ * (nw + 1) + a_]); } sheet(o, 2, 2, u[0], v[0], u[1] - u[0], v[1] - v[0], shade_of[0]);
    }
    static float rare = 1; static int towers_; more = towers_ / 5500.f; rare *= more > 1.4f ? 1.25f : more > 1.03f ? 1.03f : more < .9f ? .985f : 1; rare = rare < .5f ? .5f : rare > 8 ? 8 : rare; int had = stage_vertices; float least = .008f * rare; for (int i = 0; i < nrows; i++) {
        int k = row_[i].k, x = k % nw, y = k / nw; if (here_[k >> 3] >> (k & 7) & 1) continue; float c[3] = { x0_ + (x + .5f) * WIDE_, y0_ + (y + .5f) * WIDE_, 12000 }; if (!visible(c, 30000, &z) || (veiled && behind_(c[0], c[1], -1000, tower_[row_[i].first].high * UNIT, WIDE_ * .72f))) continue; square_matrix(x0_ + x * WIDE_, y0_ + y * WIDE_); float ax_ = (eye[0] - x0_ - x * WIDE_) / UNIT, ay_ = (eye[1] - y0_ - y * WIDE_) / UNIT, d = sqrtf((c[0] - eye[0]) * (c[0] - eye[0]) + (c[1] - eye[1]) * (c[1] - eye[1]));
        const Tower *t_ = tower_ + row_[i].first; for (uint32_t j = 0; j < row_[i].n && stage_vertices < TOWN_MOST + 6000; j++, t_++) { if ((t_->high - t_->low) * UNIT < d * least) break; if (veiled) { const int16_t *a = far_[row_[i].points + t_->first]; if (behind_(x0_ + x * WIDE_ + a[0] * UNIT, y0_ + y * WIDE_ + a[1] * UNIT, t_->low * UNIT, t_->high * UNIT, 1500)) continue; } static const uint8_t roof[6] = { 1, 0, 2, 0, 2, 3 }; far_house(far_ + row_[i].points + t_->first, t_->n, t_->low, t_->high, t_->style, t_->tint, t_->n == 4 ? roof : NULL, 2, 0, ax_, ay_, eye[2] / UNIT); }
    }
    towers_ = stage_vertices - had; town_us[7] = towers_; marks_draw();
    town_us[5] = timer_us_gettime64() - t0;
}
const char *town_open(const uint8_t *index, const char *squares, const char *pictures) {     /* after stage_init */
    const int32_t *h = (const int32_t *)index; if (memcmp(index, "NYI1", 4)) return "no city on the disc"; nw = h[1]; nh = h[2]; nrows = h[3]; ntowers = h[4]; int np = h[5]; if (nw > 256 || nh > 256) return "the city is too large"; x0_ = ((const float *)h)[7] * 100; y0_ = ((const float *)h)[8] * 100; const uint8_t *p = index + 36;
    const uint32_t (*pl)[2] = (const uint32_t (*)[2])p; p += 8 * nw * nh; low_ = (const int16_t *)p; p += 2 * (nw + 1) * (nh + 1); row_ = (const Row *)p; p += sizeof(Row) * nrows; tower_ = (const Tower *)p; p += sizeof(Tower) * ntowers; far_ = (const int16_t (*)[2])p; (void)np;
    file_t f = face_f = fs_open(pictures, O_RDONLY); uint32_t head[4]; if (f == FILEHND_INVALID || fs_read(f, head, 16) != 16 || memcmp(head, "NYF1", 4) || head[2] != FRONTS || head[3] != FLOORS_) return "the fronts of the houses are missing"; nfaces = head[1]; faces = malloc(nfaces * sizeof *faces); uint16_t pal[16]; fs_read(f, faces, nfaces * sizeof *faces); fs_read(f, pal, 32); face_base = (16 + nfaces * sizeof *faces + 32 + 2047) & ~2047;
    pvr_set_pal_format(PVR_PAL_RGB565); for (int i = 0; i < 16; i++) pvr_set_pal_entry(i, pal[i]); face = memalign(32, 2 * (FRONTS + FLOORS_) * sizeof *face); flat = face + FRONTS + FLOORS_; soil = memalign(32, 16 * sizeof *soil); seen_ = malloc(SIGHT * sizeof *seen_); face_room = memalign(32, 96 * 1024); uint8_t *b = memalign(32, 400 * 1024); if (!b || !face || !soil || !seen_ || !face_room) return "out of memory"; const int all = 2 * (FRONTS + FLOORS_);
    for (int i = 0; i < nfaces; i++) {
        if (i < all && i & 1) continue; const Face *q = &faces[i]; uint32_t n = face_bytes(q->size); pvr_ptr_t x = pvr_mem_malloc(n); if (!x) return "the fronts do not fit"; fs_seek(f, face_base + q->at, SEEK_SET); if (fs_read(f, b, n) < (ssize_t)n - 32) return "a file on the disc is not readable"; pvr_txr_load(b, x, n); if (i < all) face_at[i / 2] = x;
        pvr_poly_cxt_t c; pvr_poly_cxt_txr(&c, i == all + 12 ? PVR_LIST_TR_POLY : PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE, q->size, q->size, x, PVR_FILTER_BILINEAR); c.txr.mipmap = PVR_MIPMAP_ENABLE; c.txr.mipmap_bias = PVR_MIPBIAS_0_75; c.txr.env = PVR_TXRENV_MODULATE; c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_TABLE; if (i == all + 12) { c.txr.env = PVR_TXRENV_MODULATEALPHA; c.depth.write = PVR_DEPTHWRITE_DISABLE; } pvr_poly_compile(i < all ? &face[i >> 1] : i < all + 11 ? &soil[i - all] : i == all + 11 ? &h_map : &h_sea, &c); c.gen.shading = PVR_SHADE_FLAT; if (i < all + 11) pvr_poly_compile(i < all ? &flat[i >> 1] : &soil_flat[i - all], &c);
    }
    free(b); if (nfaces < all + 13) return "the water is missing on the disc"; pvr_poly_cxt_t c; pvr_poly_cxt_col(&c, PVR_LIST_OP_POLY); c.gen.culling = PVR_CULLING_NONE; c.gen.fog_type = PVR_FOG_TABLE; pvr_poly_compile(&h_line, &c);
    city_f = fs_open(squares, O_RDONLY); if (city_f == FILEHND_INVALID) return "the city is missing on the disc"; place_ = pl; reader = thd_create(0, reading, NULL); return marks_open("/cd/MARKS.DAT");
}
