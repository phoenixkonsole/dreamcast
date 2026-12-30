/* Loads what tools/convert.py made on a Dreamcast and drives through it: a test of the converter, not a game.
   Little squares of the ground come from WORLD.CTC. y is up, ten units are about one metre.
   Stick: steer; R: gas; L: brake, backwards; Y: view (behind, driver, side); X: next place; Start: back to the first place. TOUR: goes by itself.
   (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <dc/fmath.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

KOS_INIT_FLAGS(INIT_DEFAULT);
#define NEARZ 4.f
#define FAR 5200.f                                      /* at most; nearer where too much is to be seen */
#define ZOOM 380.f                                      /* pixels at distance 1 */
#define CELL 256.f
#define NX 160
#define NZ 122
#define X0 (-23000.f)
#define Z0 (-15200.f)
#define MOST 42000                                      /* corners in a frame: 32 bytes each in video memory */

typedef struct { uint32_t place; uint16_t w, h, flags, zero; } PicRec;
typedef struct { float x, y, z, r; uint32_t first, count; } MeshRec;
typedef struct { float x, y, z, r, scale; uint32_t corner, batch; uint16_t corners, batches; } BlockRec;
typedef struct { uint16_t pic, colour; uint32_t first, count; } BatchRec;
typedef struct { int16_t x, y, z; uint16_t c; int16_t u, v; } Corner;
typedef struct { float x, y, z, r; uint32_t corner; uint16_t corners, low, holes, zero; } Bound;     /* worked out when loading */
typedef struct { float n[3], p[4][3]; uint8_t surface, used; uint16_t zero; } Face;
typedef struct {
    uint32_t pics, meshes, blocks, batches, corners, indices, bytes;
    const MeshRec *mesh; const BlockRec *block; const BatchRec *batch; const Corner *corner; const uint16_t *index;
    Bound *bound; pvr_poly_hdr_t *head; pvr_ptr_t memory;
} Bank;
typedef struct { float x, y, d, w, u, v; uint32_t c, out; } Point;

static Bank city, cab;
static Face *face; static int faces; static uint32_t *cellat; static uint16_t *cellof;
static Point point[4096] __attribute__((aligned(32)));
static matrix_t view __attribute__((aligned(32)));
static float eye[3], right[3], up[3], ahead[3];
static int corners, lost, shown;
static float range = FAR;

static void stop(const char *what, const char *name) {
    printf("CT3 fatal: %s %s\n", what, name);
    vid_set_mode(DM_640x480, PM_RGB565);
    bfont_draw_str(vram_s + 640 * 200 + 40, 640, 1, what);
    bfont_draw_str(vram_s + 640 * 230 + 40, 640, 1, name);
    for (;;) thd_sleep(1000);
}

static void *load(const char *name, uint32_t *size) {
    char path[40];
    snprintf(path, sizeof path, "/cd/%s", name);
    file_t f = fs_open(path, O_RDONLY);
    if (f < 0) stop("missing on the disc:", name);
    *size = fs_total(f);
    uint8_t *p = memalign(32, (*size + 63) & ~31);
    if (!p) stop("not enough memory for", name);
    for (uint32_t at = 0; at < *size;) {
        ssize_t n = fs_read(f, p + at, *size - at < 65536 ? *size - at : 65536);
        if (n <= 0) stop("cannot read", name);
        at += n;
    }
    fs_close(f);
    return p;
}

static void bank_load(Bank *b, const char *name) {
    uint32_t size, *h = load(name, &size);
    if (size < 32 || memcmp(h, "CTM1", 4)) stop("not a model file:", name);
    memcpy(b, h + 1, 28);
    const PicRec *pic = (const PicRec *)(h + 8);
    b->mesh = (const MeshRec *)(pic + b->pics);
    b->block = (const BlockRec *)(b->mesh + b->meshes);
    b->batch = (const BatchRec *)(b->block + b->blocks);
    b->corner = (const Corner *)(b->batch + b->batches);
    b->index = (const uint16_t *)(b->corner + b->corners);
    uint32_t models = ((uint32_t)((uint8_t *)(b->index + b->indices) - (uint8_t *)h) + 31) & ~31;
    if (models + b->bytes != size) stop("wrong size:", name);
    b->memory = pvr_mem_malloc(b->bytes);
    if (!b->memory) stop("not enough video memory for", name);
    pvr_txr_load((uint8_t *)h + models, b->memory, b->bytes);

    b->head = memalign(32, (b->pics + 1) * sizeof *b->head);
    b->bound = malloc(b->batches * sizeof *b->bound);
    if (!b->head || !b->bound) stop("not enough memory for", name);
    for (uint32_t i = 0; i <= b->pics; i++) {
        pvr_poly_cxt_t c;
        int holes = i < b->pics && pic[i].flags & 1, list = holes ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY;
        if (i < b->pics) {
            pvr_poly_cxt_txr(&c, list, (holes ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_VQ_ENABLE | PVR_TXRFMT_TWIDDLED,
                             pic[i].w, pic[i].h, (uint8_t *)b->memory + pic[i].place, PVR_FILTER_BILINEAR);
            c.txr.mipmap = PVR_MIPMAP_ENABLE;
            c.txr.env = PVR_TXRENV_MODULATE;
        } else pvr_poly_cxt_col(&c, list);
        c.gen.culling = PVR_CULLING_NONE;
        c.gen.fog_type = PVR_FOG_TABLE;
        pvr_poly_compile(&b->head[i], &c);
    }
    for (uint32_t i = 0; i < b->blocks; i++) {
        const BlockRec *k = &b->block[i];
        for (uint32_t j = k->batch; j < k->batch + k->batches; j++) {
            const BatchRec *t = &b->batch[j];
            Bound *o = &b->bound[j];
            int low = 65535, high = 0, lo[3] = { 99999, 99999, 99999 }, hi[3] = { -99999, -99999, -99999 };
            for (uint32_t n = t->first; n < t->first + t->count; n++) {
                int v = b->index[n] & 0x7fff;
                const int16_t *p = &b->corner[k->corner + v].x;
                if (v < low) low = v;
                if (v > high) high = v;
                for (int a = 0; a < 3; a++) { if (p[a] < lo[a]) lo[a] = p[a]; if (p[a] > hi[a]) hi[a] = p[a]; }
            }
            if (high - low >= 4096 || k->corner + high >= b->corners) stop("wrong corners:", name);
            float d[3] = { hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2] };
            o->x = k->x + (lo[0] + hi[0]) * .5f * k->scale;
            o->y = k->y + (lo[1] + hi[1]) * .5f * k->scale;
            o->z = k->z + (lo[2] + hi[2]) * .5f * k->scale;
            o->r = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) * .5f * k->scale;
            o->corner = k->corner + low;
            o->corners = high - low + 1;
            o->low = low;
            o->holes = t->pic < b->pics && pic[t->pic].flags & 1;
        }
    }
    /* the pictures are in video memory now */
    if (!realloc(h, models)) stop("cannot shrink", name);
    printf("CT3 %s: %lu batches, %lu corners, %lu KB in memory, %lu KB of pictures\n", name, (unsigned long)b->batches,
           (unsigned long)b->corners, (unsigned long)(models + b->batches * sizeof *b->bound) >> 10, (unsigned long)b->bytes >> 10);
}

/* ------------------------------------------------------------------ ground and walls */
static int cell(float v, float from, int most) {
    int i = (int)floorf((v - from) / CELL);
    return i < 0 ? 0 : i >= most ? most - 1 : i;
}

static void world_load(void) {
    uint32_t size, *h = load("WORLD.CTC", &size);
    faces = h[1];
    face = (Face *)(h + 2);
    if (memcmp(h, "CTC1", 4) || 8 + faces * sizeof(Face) != size || faces > 65535) stop("not a world:", "WORLD.CTC");
    cellat = calloc(NX * NZ + 1, 4);
    if (!cellat) stop("not enough memory for", "the grid");
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < faces; i++) {
            float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };
            for (int k = 0; k < 4; k++) for (int a = 0; a < 2; a++) {
                float v = face[i].p[k][a * 2];
                if (v < lo[a]) lo[a] = v;
                if (v > hi[a]) hi[a] = v;
            }
            for (int z = cell(lo[1] - 20, Z0, NZ); z <= cell(hi[1] + 20, Z0, NZ); z++)
                for (int x = cell(lo[0] - 20, X0, NX); x <= cell(hi[0] + 20, X0, NX); x++) {
                    if (pass) cellof[--cellat[z * NX + x]] = i;
                    else cellat[z * NX + x]++;
                }
        }
        if (!pass) {
            for (int i = 1; i <= NX * NZ; i++) cellat[i] += cellat[i - 1];
            if (!(cellof = malloc(cellat[NX * NZ] * 2))) stop("not enough memory for", "the grid");
        }
    }
    printf("CT3 world: %d surfaces, %lu in the grid\n", faces, (unsigned long)cellat[NX * NZ]);
}

/* is the place inside, seen along the axis the surface faces most? */
static int inside(const Face *f, const float *p) {
    float n[3] = { fabsf(f->n[0]), fabsf(f->n[1]), fabsf(f->n[2]) };
    int a = n[1] >= n[0] && n[1] >= n[2] ? 0 : n[0] >= n[2] ? 1 : 0, b = n[1] >= n[0] && n[1] >= n[2] ? 2 : n[0] >= n[2] ? 2 : 1;
    int more = 0, less = 0;
    for (int i = 0, k = f->used - 1; i < f->used; k = i++) {
        float s = (f->p[i][a] - f->p[k][a]) * (p[b] - f->p[k][b]) - (f->p[i][b] - f->p[k][b]) * (p[a] - f->p[k][a]);
        if (s > .01f) more = 1;
        if (s < -.01f) less = 1;
    }
    return !(more && less);
}

/* the highest ground not above top; -1e6: none */
static float ground(float x, float z, float top, float *n) {
    float best = -1e6f, p[3] = { x, 0, z };
    int c = cell(z, Z0, NZ) * NX + cell(x, X0, NX);
    for (uint32_t i = cellat[c]; i < cellat[c + 1]; i++) {
        const Face *f = &face[cellof[i]];
        if (f->n[1] < .4f || !inside(f, p)) continue;
        float y = f->p[0][1] - ((x - f->p[0][0]) * f->n[0] + (z - f->p[0][2]) * f->n[2]) / f->n[1];
        if (y <= top && y > best) { best = y; if (n) memcpy(n, f->n, 12); }
    }
    return best;
}

/* moves a ball out of walls; gives how many */
static int walls(float *p, float r) {
    int hits = 0, c = cell(p[2], Z0, NZ) * NX + cell(p[0], X0, NX);
    for (uint32_t i = cellat[c]; i < cellat[c + 1]; i++) {
        const Face *f = &face[cellof[i]];
        if (fabsf(f->n[1]) >= .4f || !inside(f, p)) continue;
        float d = (p[0] - f->p[0][0]) * f->n[0] + (p[1] - f->p[0][1]) * f->n[1] + (p[2] - f->p[0][2]) * f->n[2];
        if (d > r || d < -r * .5f) continue;
        p[0] += f->n[0] * (r - d); p[2] += f->n[2] * (r - d);
        hits++;
    }
    return hits;
}

/* ------------------------------------------------------------------ drawing */
static inline uint32_t colour(uint16_t c) {
    uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31;
    return 0xff000000 | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}

static inline void put(const Point *p, uint32_t flags) {
    pvr_vertex_t *o = pvr_dr_target();
    o->flags = flags; o->x = p->x * p->w; o->y = p->y * p->w; o->z = p->w;
    o->u = p->u; o->v = p->v; o->argb = p->c; o->oargb = 0;
    pvr_dr_commit(o);
    corners++;
}

static void cut(const Point *a, const Point *b, const Point *c) {
    const Point *in[3] = { a, b, c };
    Point out[4]; int n = 0;
    for (int i = 0; i < 3; i++) {
        const Point *p = in[i], *q = in[(i + 1) % 3];
        if (p->d >= NEARZ) out[n++] = *p;
        if ((p->d >= NEARZ) != (q->d >= NEARZ)) {
            float t = (NEARZ - p->d) / (q->d - p->d);
            Point *o = &out[n++];
            o->x = p->x + (q->x - p->x) * t; o->y = p->y + (q->y - p->y) * t; o->d = NEARZ; o->w = 1 / NEARZ;
            o->u = p->u + (q->u - p->u) * t; o->v = p->v + (q->v - p->v) * t; o->c = p->c;
        }
    }
    if (n < 3) return;
    put(&out[0], PVR_CMD_VERTEX);
    put(&out[1], PVR_CMD_VERTEX);
    if (n == 3) put(&out[2], PVR_CMD_VERTEX_EOL);
    else { put(&out[3], PVR_CMD_VERTEX); put(&out[2], PVR_CMD_VERTEX_EOL); }
}

/* how a ball lies to what is seen: 0 outside, 1 all of it before the eye, 2 cut */
static int seen(float x, float y, float z, float r, float far) {
    float p[3] = { x - eye[0], y - eye[1], z - eye[2] };
    float d = p[0] * ahead[0] + p[1] * ahead[1] + p[2] * ahead[2];
    if (d + r < NEARZ || d - r > far) return 0;
    float s = fabsf(p[0] * right[0] + p[1] * right[1] + p[2] * right[2]), t = fabsf(p[0] * up[0] + p[1] * up[1] + p[2] * up[2]);
    if (s * ZOOM - d * 320 > r * 496.8f || t * ZOOM - d * 240 > r * 449.5f) return 0;
    return d - r >= NEARZ ? 1 : 2;
}

static void batch(const Bank *b, uint32_t j, int whole, const pvr_poly_hdr_t **last) {
    const BatchRec *t = &b->batch[j];
    const Bound *o = &b->bound[j];
    if (corners + (int)t->count > MOST) { lost++; return; }
    const Corner *v = &b->corner[o->corner];
    for (int i = 0; i < o->corners; i++, v++) {
        register float x __asm__("fr4") = v->x, y __asm__("fr5") = v->y, z __asm__("fr6") = v->z, w __asm__("fr7") = 1;
        __asm__ volatile("ftrv xmtrx,fv4" : "+f"(x), "+f"(y), "+f"(z), "+f"(w));
        Point *p = &point[i];
        p->x = x; p->y = y; p->d = z; p->w = 1 / z;
        p->u = v->u * (1 / 1024.f); p->v = v->v * (1 / 1024.f); p->c = colour(v->c);
    }
    const pvr_poly_hdr_t *h = &b->head[t->pic < b->pics ? t->pic : b->pics];
    if (h != *last) { pvr_poly_hdr_t *q = (pvr_poly_hdr_t *)pvr_dr_target(); *q = *h; pvr_dr_commit(q); *last = h; }
    const uint16_t *k = &b->index[t->first], *end = k + t->count;
    const int low = o->low;
    shown++;
    if (whole) {
        for (; k < end; k++) put(&point[(*k & 0x7fff) - low], *k & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX);
        return;
    }
    const Point *a = NULL, *c = NULL;
    for (; k < end; k++) {
        const Point *p = &point[(*k & 0x7fff) - low];
        if (a) cut(a, c, p);
        a = c; c = p;
        if (*k & 0x8000) a = c = NULL;
    }
}

/* one list of a model; where: NULL or how it stands */
static void model(const Bank *b, uint32_t from, uint32_t to, int holes, matrix_t *where, const float *at) {
    const pvr_poly_hdr_t *last = NULL;
    for (uint32_t m = from; m < to; m++) for (uint32_t i = b->mesh[m].first; i < b->mesh[m].first + b->mesh[m].count; i++) {
        const BlockRec *k = &b->block[i];
        int s = where ? seen(at[0], at[1], at[2], k->r + 30, range) : seen(k->x, k->y, k->z, k->r, range), ready = 0;
        if (!s) continue;
        for (uint32_t j = k->batch; j < k->batch + k->batches; j++) {
            const Bound *o = &b->bound[j];
            if (o->holes != holes) continue;
            /* small things vanish earlier */
            int t = where ? s : seen(o->x, o->y, o->z, o->r, o->r * 40 < range ? o->r * 40 : range);
            if (!t) continue;
            if (!ready) {
                mat_load(&view);
                if (where) mat_apply(where);
                mat_translate(k->x, k->y, k->z);
                mat_scale(k->scale, k->scale, k->scale);
                ready = 1;
            }
            batch(b, j, t == 1, &last);
        }
    }
}

static void look(const float *from, const float *to) {
    float l;
    for (int i = 0; i < 3; i++) { eye[i] = from[i]; ahead[i] = to[i] - from[i]; }
    l = 1 / sqrtf(ahead[0] * ahead[0] + ahead[1] * ahead[1] + ahead[2] * ahead[2]);
    for (int i = 0; i < 3; i++) ahead[i] *= l;
    l = 1 / sqrtf(ahead[0] * ahead[0] + ahead[2] * ahead[2] + 1e-6f);
    right[0] = -ahead[2] * l; right[1] = 0; right[2] = ahead[0] * l;
    up[0] = right[1] * ahead[2] - right[2] * ahead[1];
    up[1] = right[2] * ahead[0] - right[0] * ahead[2];
    up[2] = right[0] * ahead[1] - right[1] * ahead[0];
    memset(view, 0, sizeof view);
    float m[4] = { 0 };
    for (int i = 0; i < 3; i++) {
        view[i][0] = right[i] * ZOOM + ahead[i] * 320;
        view[i][1] = -up[i] * ZOOM + ahead[i] * 240;
        view[i][2] = ahead[i];
        for (int k = 0; k < 3; k++) m[k] -= view[i][k] * from[i];
    }
    view[3][0] = m[0]; view[3][1] = m[1]; view[3][2] = m[2]; view[3][3] = 1;
}

/* ------------------------------------------------------------------ the car */
static float pos[3], yaw, speed, fall, turn, floor_[3] = { 0, 1, 0 };
static int bumps;

static void place(int n) {                              /* the middle of a long piece of road */
    int seen_ = 0;
    for (int round = 0; round < 2; round++) for (int i = 0; i < faces; i++) {
        const Face *f = &face[i];
        if (f->surface || f->used != 4 || f->n[1] < .98f) continue;
        float x = f->p[1][0] - f->p[0][0], z = f->p[1][2] - f->p[0][2], u = f->p[2][0] - f->p[1][0], v = f->p[2][2] - f->p[1][2];
        float a = x * x + z * z, b = u * u + v * v;
        if (a < 250000 && b < 250000) continue;
        if (seen_++ != n * 23) continue;
        for (int k = 0; k < 3; k++) pos[k] = (f->p[0][k] + f->p[1][k] + f->p[2][k] + f->p[3][k]) * .25f;
        yaw = a > b ? atan2f(x, z) : atan2f(u, v);
        speed = fall = turn = 0;
        pos[1] = ground(pos[0], pos[2], pos[1] + 30, floor_);
        printf("CT3 place %d: %d %d %d\n", n, (int)pos[0], (int)pos[1], (int)pos[2]);
        return;
    }
    if (n) place(0);
    else stop("no road in", "WORLD.CTC");
}

static void drive(float dt, float steer, float gas, float brake) {
    speed += (gas * 220 - brake * (speed > 0 ? 500 : 160) - speed * .35f) * dt;
    if (speed < -150) speed = -150;
    turn += (steer - turn) * fminf(1, dt * 8);
    float grip = speed / (120 + fabsf(speed) * .9f);
    yaw -= turn * grip * 1.9f * dt;
    int steps = 1 + (int)(fabsf(speed) * dt / 8);
    for (int i = 0; i < steps; i++) {
        float t = dt / steps, s = sinf(yaw), c = cosf(yaw), old[3] = { pos[0], pos[1], pos[2] };
        pos[0] += s * speed * t; pos[2] += c * speed * t;
        for (int k = -1; k < 2; k += 2) {               /* one ball in front, one behind */
            float b[3] = { pos[0] + s * 14 * k, pos[1] + 11, pos[2] + c * 14 * k }, x = b[0], z = b[2];
            if (walls(b, 9)) { pos[0] += b[0] - x; pos[2] += b[2] - z; speed *= 1 - fminf(1, 3 * t); bumps++; }
        }
        float n[3], y = ground(pos[0], pos[2], pos[1] + 12, n);
        if (y < -1e5f) { memcpy(pos, old, sizeof pos); speed = 0; break; }
        fall -= 98 * t; pos[1] += fall * t;
        if (pos[1] <= y) { pos[1] = y; fall = 0; for (int k = 0; k < 3; k++) floor_[k] += (n[k] - floor_[k]) * fminf(1, t * 10); }
    }
}

static void stand(matrix_t m) {                         /* z of the model is ahead, y along the ground's normal */
    float f[3] = { sinf(yaw), 0, cosf(yaw) }, u[3], l = 0, d = 0;
    for (int i = 0; i < 3; i++) l += floor_[i] * floor_[i];
    for (int i = 0; i < 3; i++) { u[i] = floor_[i] / sqrtf(l); d += u[i] * f[i]; }
    for (int i = 0; i < 3; i++) f[i] -= u[i] * d;
    l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int i = 0; i < 3; i++) f[i] /= l;
    memset(m, 0, sizeof(matrix_t));
    m[0][0] = u[1] * f[2] - u[2] * f[1]; m[0][1] = u[2] * f[0] - u[0] * f[2]; m[0][2] = u[0] * f[1] - u[1] * f[0];
    for (int i = 0; i < 3; i++) { m[1][i] = u[i]; m[2][i] = f[i]; m[3][i] = pos[i]; }
    m[3][3] = 1;
}

int main(void) {
    pvr_init_params_t p = { { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_0, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1600 * 1024, 0, 0, 0, 3 };
    vid_set_mode(DM_640x480, PM_RGB565);
    pvr_init(&p);
    pvr_set_bg_color(.62f, .74f, .88f);
    pvr_fog_table_color(1, .62f, .74f, .88f);
    PVR_SET(PVR_PT_ALPHA_REF, 0x80);
    uint64_t begin = timer_ms_gettime64();
    bank_load(&city, "BANK11.CTM");
    bank_load(&cab, "BANK44.CTM");
    world_load();
    struct mallinfo mi = mallinfo();
    printf("CT3 loaded in %d ms; %d KB used, %d KB of video memory free\n", (int)(timer_ms_gettime64() - begin), (int)(mi.uordblks >> 10), (int)(pvr_mem_available() >> 10));

    int at = 0, near = 0, frames = 0, worst = 0, sum = 0, peak = 0, all = 0; uint32_t before = 0;
    float from[3] = { 0 }, clock = 0; int fresh = 1;
    uint64_t last = timer_us_gettime64(), told = last;
    place(0);
    for (;;) {
        uint64_t now = timer_us_gettime64();
        float dt = fminf((now - last) * 1e-6f, .1f), steer = 0, gas = 0, brake = 0;
        last = now;
        uint32_t held = 0;
        maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
        cont_state_t *s = dev ? maple_dev_status(dev) : NULL;
        if (s) {
            held = s->buttons;
            steer = abs(s->joyx) > 12 ? s->joyx / 128.f : held & CONT_DPAD_LEFT ? -1 : held & CONT_DPAD_RIGHT ? 1 : 0;
            gas = s->rtrig / 255.f; brake = s->ltrig / 255.f;
            if (held & CONT_A) gas = 1;
            if (held & CONT_B) brake = 1;
        }
        uint32_t down = held & ~before; before = held;
#ifdef TOUR
        gas = clock > 1; down = 0; steer = clock > 2.5f ? (at & 2 ? -.5f : .5f) : 0;                                       /* into the walls */
        if (clock > 5) { if (++at == TOUR) { printf("CT3 tour complete\n"); at = 0; } clock = 0; place(at); fresh = 1; near = at % 3; }
#endif
        clock += dt;
        if (down & CONT_Y) { near = (near + 1) % 3; fresh = 1; }
        if (down & CONT_X) { place(++at); fresh = 1; }
        if (down & CONT_START) { place(at = 0); fresh = 1; }
        drive(dt, steer, gas, brake);

        float s_ = sinf(yaw), c_ = cosf(yaw), back = near ? -8 : 85, high = near ? 13 : 36;
        float want[3] = { pos[0] - s_ * back, pos[1] + high, pos[2] - c_ * back }, to[3] = { pos[0] + s_ * 60, pos[1] + 14, pos[2] + c_ * 60 };
        if (near == 2) { want[0] = pos[0] + c_ * 55 + s_ * 25; want[1] = pos[1] + 16; want[2] = pos[2] - s_ * 55 + c_ * 25; memcpy(to, pos, sizeof to); to[1] += 8; }
        for (int i = 0; i < 3; i++) from[i] = fresh || near ? want[i] : from[i] + (want[i] - from[i]) * fminf(1, dt * 9);
        float low = ground(from[0], from[2], from[1] + 40, NULL) + 8;
        if (!near && from[1] < low) from[1] = low;
        if (fresh) range = FAR * .6f;
        else if (lost || corners > MOST * .8f) range = fmaxf(range * .95f, 1500);
        else if (corners < MOST * .7f) range = fminf(range * 1.01f, FAR);
        pvr_fog_table_linear(range * .45f, range * .95f);
        fresh = 0;
        look(from, to);

        corners = lost = shown = 0;
        pvr_wait_ready();
        uint64_t t0 = timer_us_gettime64();
        matrix_t m __attribute__((aligned(32)));
        stand(m);
        pvr_scene_begin();
        for (int holes = 0; holes < 2; holes++) {
            pvr_list_begin(holes ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY);
            if (near != 1) model(&cab, 13, 15, holes, &m, pos);
            for (int w = 0; w < 4 && near != 1; w++) {
                matrix_t q __attribute__((aligned(32)));
                float x = w & 1 ? -9.f : 9.f, z = w & 2 ? -17.f : 14.f;
                memcpy(q, m, sizeof q);
                for (int i = 0; i < 3; i++) q[3][i] = m[3][i] + m[0][i] * x + m[1][i] * 3 + m[2][i] * z;
                model(&cab, w & 1, (w & 1) + 1, holes, &q, pos);
            }
            model(&city, 0, city.meshes, holes, NULL, NULL);
            pvr_list_finish();
        }
        pvr_scene_finish();
        int took = (int)(timer_us_gettime64() - t0);
        sum += took; frames++; all += lost;
        if (took > worst) worst = took;
        if (corners > peak) peak = corners;
        if (now - told > 2000000) {
            pvr_stats_t st; pvr_get_stats(&st);
            printf("CT3 at %d %d %d: %d frames in %d ms, %d us (most %d) a frame, %d corners (most %d), %d batches, %d left out, %d km/h, %d bumps, sight %d m, render %d us\n", (int)pos[0], (int)pos[1], (int)pos[2],
                   frames, (int)((now - told) / 1000), sum / frames, worst, corners, peak, shown, all, (int)(speed * .36f), bumps, (int)(range / 10), (int)(st.rnd_last_time / 1000));
            told = now; frames = sum = worst = peak = all = 0;
        }
    }
}
