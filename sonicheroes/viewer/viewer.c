/* Looks at the files of tools/convert.py on a Dreamcast: flies through levels, shows models and how they move. No game. (c) 2026 Pascal Papara, GPL v3
   Clipping and rows of triangles as in crazytaxi3/game/draw.c. */
#include <kos.h>
#include <dc/fmath.h>
#include <dc/sound/stream.h>
#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NEARZ near_
#define FAR 16000.f
#define MOST 52000                                      /* corners in a frame: 32 bytes each in video memory */
#define LINES 3
#define BONES 64
#define SHAPES 16

/* the formats: tools/shdata/bank.py, motion.py, objects.py and convert.py */
typedef struct { uint32_t place; uint16_t w, h, flags, zero; } PicRec;
typedef struct { char name[24]; float x, y, z, r; uint32_t first, count, part, bone; uint16_t bones, shapes; uint32_t extra, shape, zero; } MeshRec;
typedef struct { uint32_t kind, count; float length; union { float slide[26]; uint16_t turn[52]; } k; } MoveRec;
typedef struct { float x, y, z, r, scale; uint32_t corner, batch; uint16_t corners, batches; } BlockRec;
typedef struct { uint16_t pic; uint8_t kind, zero; uint32_t first; uint16_t count, move, shine, much; } BatchRec;
typedef struct { int32_t above; uint32_t number; float back[12]; } BoneRec;
typedef struct { int8_t n[3]; uint8_t light, bone[4], much[4]; } ExtraRec;
typedef struct { int16_t x, y, z; uint16_t c; int16_t u, v; } Corner;
typedef struct { char name[24]; float length; uint32_t count, first; float size; uint32_t kind, zero; } MotionRec;
typedef struct { uint16_t t; int16_t q[4], p[3]; } KeyRec;
typedef struct { float p[3]; int32_t turn[3]; uint32_t flags; uint8_t file, list, kind, link; uint16_t reach, parts; uint32_t first; uint8_t data[32]; } ThingRec;
typedef struct { uint16_t model, far_, row, motion, then, way, light, shadow; float m[12], speed, n[6]; } PartRec;
typedef struct { float around[3], sun[3], to[3]; } LampRec;
typedef struct { int32_t part, low[3], high[3]; } SeenRec;
typedef struct { uint16_t c[3], zero; float n[3]; uint32_t kind; } GroundRec;
typedef struct { float x, y, d, w, u, v; uint32_t c, pad; } Point;
enum { STILL, TURN, RING, HOVER, RUIN, WAVE, LEAP, GULL, BIRD };

typedef struct {
    uint32_t pics, meshes, blocks, batches, corners, indices, bytes, moves, bones, extras, shapes;
    const MeshRec *mesh; const MoveRec *move; const BlockRec *block; const BatchRec *batch; const BoneRec *bone; const ExtraRec *extra; const int16_t *shape; const Corner *corner; const uint16_t *index;
    pvr_poly_hdr_t *head; pvr_ptr_t memory; void *file;
    uint32_t motions; const MotionRec *motion; const uint32_t *track; const KeyRec *key; void *motion_file;     /* how its models move */
} Bank;
static Bank bank, extra_bank;                           /* the file that is shown; what stands in the level */
static struct { void *file; uint32_t count, parts, lamps; const ThingRec *r; const PartRec *part; const LampRec *lamp; float *since; } things;
static struct { void *file; const float *p; const GroundRec *t; uint32_t corners, tris; } ground;
static struct { void *file; const SeenRec *r; uint32_t count; } seen_;
static char name[48][16], song[16][16]; static int names, songs, now, playing = -1;
static Point point[4096] __attribute__((aligned(32)));
static matrix_t view __attribute__((aligned(32))), place_ __attribute__((aligned(32)));
static float now_;                                      /* seconds since the start */
static float near_ = 8, eye[3], right[3], up[3], ahead[3], range = FAR, edge[2]; static const float zoom = 420;
static int corners, lost, solid_ground;
static pvr_poly_hdr_t plain[2] __attribute__((aligned(32))), text_head[LINES] __attribute__((aligned(32)));
static pvr_ptr_t text_memory[LINES]; static char text_now[LINES][44];

static void stop(const char *what, const char *which) {
    printf("SHV fatal: %s %s\n", what, which);
    vid_set_mode(DM_640x480, PM_RGB565);
    bfont_draw_str(vram_s + 640 * 200 + 40, 640, 1, what);
    bfont_draw_str(vram_s + 640 * 230 + 40, 640, 1, which);
    for (;;) thd_sleep(1000);
}

static void *load(const char *n, uint32_t *size, int must) {
    char path[40];
    snprintf(path, sizeof path, "/cd/%s", n);
    file_t f = fs_open(path, O_RDONLY);
    if (f < 0) { if (must) stop("missing on the disc:", n); return NULL; }
    *size = fs_total(f);
    uint8_t *p = memalign(32, (*size + 63) & ~31);
    if (!p) stop("not enough memory for", n);
    for (uint32_t at = 0; at < *size;) {
        ssize_t k = fs_read(f, p + at, *size - at < 65536 ? *size - at : 65536);
        if (k <= 0) stop("cannot read", n);
        at += k;
    }
    fs_close(f);
    return p;
}

static void unload_bank(Bank *b) {
    if (!b->file) return;
    pvr_mem_free(b->memory); free(b->head); free(b->file); free(b->motion_file);
    memset(b, 0, sizeof *b);
}

static void unload(void) {
    if (!bank.file) return;
    pvr_wait_ready(); pvr_wait_render_done();           /* the last frame still needs the pictures */
    unload_bank(&bank); unload_bank(&extra_bank);
    free(ground.file); free(seen_.file); free(things.file); free(things.since);
    memset(&ground, 0, sizeof ground); memset(&seen_, 0, sizeof seen_); memset(&things, 0, sizeof things);
}

static void open_motions(Bank *b, const char *n) {
    uint32_t size, *h = load(n, &size, 0);
    if (!h) return;
    b->motion_file = h; b->motions = h[1];
    b->motion = (const MotionRec *)(h + 4); b->track = (const uint32_t *)(b->motion + b->motions); b->key = (const KeyRec *)(b->track + 2 * h[2]);
    if (memcmp(h, "SHN1", 4) || (uint32_t)((const uint8_t *)(b->key + h[3]) - (uint8_t *)h) != size) stop("wrong file:", n);
}

static void open_bank(Bank *b, const char *n) {
    uint32_t size, *h = load(n, &size, 1);
    if (size < 64 || memcmp(h, "SHM2", 4)) stop("not a model file:", n);
    memcpy(b, h + 1, 44);
    const PicRec *pic = (const PicRec *)(h + 16);
    b->mesh = (const MeshRec *)(pic + b->pics);
    b->move = (const MoveRec *)(b->mesh + b->meshes);
    b->block = (const BlockRec *)(b->move + b->moves);
    b->batch = (const BatchRec *)(b->block + b->blocks);
    b->bone = (const BoneRec *)(b->batch + b->batches);
    b->extra = (const ExtraRec *)(b->bone + b->bones);
    b->shape = (const int16_t *)(b->extra + b->extras);
    b->corner = (const Corner *)(((uint32_t)(b->shape + 3 * b->shapes) + 3) & ~3);
    b->index = (const uint16_t *)(b->corner + b->corners);
    uint32_t models = ((uint32_t)((uint8_t *)(b->index + b->indices) - (uint8_t *)h) + 31) & ~31;
    if (models + b->bytes != size) stop("wrong size:", n);
    for (uint32_t i = 0; i < b->meshes; i++) if (b->mesh[i].bones > BONES || b->mesh[i].shapes > SHAPES) stop("too many bones in", n);
    b->memory = pvr_mem_malloc(b->bytes ? b->bytes : 32);
    if (!b->memory) stop("not enough video memory for", n);
    if (b->bytes) pvr_txr_load((uint8_t *)h + models, b->memory, b->bytes);
    b->head = memalign(32, (b->pics + 1) * 5 * sizeof *b->head);
    if (!b->head) stop("not enough memory for", n);
    static const int lists[5] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY, PVR_LIST_TR_POLY, PVR_LIST_TR_POLY };
    for (uint32_t i = 0; i < (b->pics + 1) * 5; i++) {
        pvr_poly_cxt_t c;
        const PicRec *t = &pic[i / 5];
        int kind = i % 5;
        if (i / 5 < b->pics) {
            pvr_poly_cxt_txr(&c, lists[kind], (t->flags & 4 ? PVR_TXRFMT_ARGB4444 : t->flags & 1 ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_VQ_ENABLE | PVR_TXRFMT_TWIDDLED,
                             t->w, t->h, (uint8_t *)b->memory + t->place, PVR_FILTER_BILINEAR);
            c.txr.mipmap = PVR_MIPMAP_ENABLE;
            c.txr.env = kind >= 2 ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE;
        } else pvr_poly_cxt_col(&c, lists[kind]);
        c.gen.culling = PVR_CULLING_NONE;
        if (kind >= 2) c.depth.write = PVR_DEPTHWRITE_DISABLE;
        if (kind == 3) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; }
        if (kind == 4) { c.blend.src = PVR_BLEND_ZERO; c.blend.dst = PVR_BLEND_INVDESTCOLOR; }
        pvr_poly_compile(&b->head[i], &c);
    }
    b->file = h;
    if (!realloc(h, models)) stop("cannot shrink", n);  /* the pictures are in video memory now */
    char other[16];
    strcpy(other, n);
    other[strlen(other) - 1] = 'N';
    open_motions(b, other);
}

static void open_file(const char *n) {
    uint32_t size, *h;
    unload();
    open_bank(&bank, n);
    char other[16];
    snprintf(other, sizeof other, "%s", n);
    char *dot = strrchr(other, '.');
    strcpy(dot, ".SHB");
    if ((seen_.file = h = load(other, &size, 0))) {
        seen_.count = h[1]; seen_.r = (const SeenRec *)(h + 2);
        if (memcmp(h, "SHB1", 4) || 8 + seen_.count * sizeof(SeenRec) != size) stop("wrong file:", other);
    }
    strcpy(dot, ".SHC");
    if ((ground.file = h = load(other, &size, 0))) {
        ground.corners = h[1]; ground.tris = h[2]; ground.p = (const float *)(h + 4); ground.t = (const GroundRec *)(ground.p + 3 * ground.corners);
        if (memcmp(h, "SHC1", 4) || 16 + 12 * ground.corners + ground.tris * sizeof(GroundRec) != size) stop("wrong file:", other);
    }
    strcpy(dot, ".SHO");
    if ((things.file = h = load(other, &size, 0))) {
        things.count = h[1]; things.parts = h[2]; things.lamps = h[3];
        things.r = (const ThingRec *)(h + 4); things.part = (const PartRec *)(things.r + things.count); things.lamp = (const LampRec *)(things.part + things.parts);
        if (memcmp(h, "SHO1", 4) || (uint32_t)((const uint8_t *)(things.lamp + things.lamps) - (uint8_t *)h) != size || !things.lamps) stop("wrong file:", other);
        if (!(things.since = malloc(4 * things.parts + 4))) stop("not enough memory for", other);
        for (uint32_t i = 0; i < things.parts; i++) things.since[i] = -1;
        strcpy(dot, "O.SHM");
        open_bank(&extra_bank, other);
    }
    range = FAR;
    struct mallinfo m = mallinfo();
    printf("SHV %s: %lu models, %lu blocks, %lu batches, %lu corners, %lu KB of pictures; %d KB used, %lu KB video memory free\n", n, (unsigned long)bank.meshes, (unsigned long)bank.blocks,
           (unsigned long)bank.batches, (unsigned long)bank.corners, (unsigned long)bank.bytes >> 10, m.uordblks >> 10, (unsigned long)pvr_mem_available() >> 10);
}

/* ------------------------------------------------------------------ drawing */
static void look(const float *from, const float *to) {
    float l = 0;
    for (int i = 0; i < 3; i++) { eye[i] = from[i]; ahead[i] = to[i] - from[i]; l += ahead[i] * ahead[i]; }
    l = 1 / sqrtf(l);
    for (int i = 0; i < 3; i++) ahead[i] *= l;
    l = 1 / sqrtf(ahead[0] * ahead[0] + ahead[2] * ahead[2] + 1e-6f);
    right[0] = -ahead[2] * l; right[1] = 0; right[2] = ahead[0] * l;
    up[0] = right[1] * ahead[2] - right[2] * ahead[1];
    up[1] = right[2] * ahead[0] - right[0] * ahead[2];
    up[2] = right[0] * ahead[1] - right[1] * ahead[0];
    memset(view, 0, sizeof view);
    view[3][3] = 1;
    for (int i = 0; i < 3; i++) {
        view[i][0] = right[i] * zoom + ahead[i] * 320; view[i][1] = -up[i] * zoom + ahead[i] * 240; view[i][2] = ahead[i];
        for (int k = 0; k < 3; k++) view[3][k] -= view[i][k] * from[i];
    }
    edge[0] = sqrtf(zoom * zoom + 320 * 320); edge[1] = sqrtf(zoom * zoom + 240 * 240);
}

/* how a ball lies to what is seen: 0 outside, 1 all of it before the eye, 2 cut */
static int inside(const float *c, float r) {
    float p[3] = { c[0] - eye[0], c[1] - eye[1], c[2] - eye[2] }, d = p[0] * ahead[0] + p[1] * ahead[1] + p[2] * ahead[2];
    if (d + r < NEARZ || (d - r > range && r < 2500)) return 0;       /* the sky and the sea far away are large */
    if (fabsf(p[0] * right[0] + p[1] * right[1] + p[2] * right[2]) * zoom - d * 320 > r * edge[0]) return 0;
    if (fabsf(p[0] * up[0] + p[1] * up[1] + p[2] * up[2]) * zoom - d * 240 > r * edge[1]) return 0;
    return d - r >= NEARZ ? 1 : 2;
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

static inline void turn(Point *p, float a, float b, float c) {
    register float x __asm__("fr4") = a, y __asm__("fr5") = b, z __asm__("fr6") = c, w __asm__("fr7") = 1;
    __asm__ volatile("ftrv xmtrx,fv4" : "+f"(x), "+f"(y), "+f"(z), "+f"(w));
    p->x = x; p->y = y; p->d = z; p->w = 1 / z;
}

static inline uint32_t colour(uint16_t c, int soft) {
    if (soft) return (uint32_t)(c >> 12) * 0x11000000 | (c >> 8 & 15) * 0x110000 | (c >> 4 & 15) * 0x1100 | (c & 15) * 0x11;
    uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31;
    return 0xff000000 | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}

static void header(const pvr_poly_hdr_t *h) { pvr_poly_hdr_t *q = (pvr_poly_hdr_t *)pvr_dr_target(); *q = *h; pvr_dr_commit(q); }

/* how a model is drawn; what is 0 is not there */
typedef struct { const float *m; float grow; const float (*bone)[12]; const float *much; const LampRec *lamp; float speed, alpha; int dull; } How;

static void mix(float *out, const float *a, const float *b) {   /* first a, then b: rows are directions, the last one the place */
    for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++)
        out[3 * i + k] = a[3 * i] * b[k] + a[3 * i + 1] * b[3 + k] + a[3 * i + 2] * b[6 + k] + (i == 3 ? b[9 + k] : 0);
}

static inline uint32_t bright(uint32_t c, const float *l, int amount) {
    uint32_t out = c & 0xff000000;
    for (int i = 0; i < 3; i++) {
        int s = 16 - 8 * i;
        float v = (c >> s & 255), k = amount == 255 ? v * l[i] : v + amount * l[i];
        out |= (uint32_t)(k > 255 ? 255 : k) << s;
    }
    return out;
}

static void draw_mesh(const Bank *b, const MeshRec *m, int list, const How *how) {
    float mid[3] = { m->x, m->y, m->z }, sun[3] = { 0 }, r = m->r;
    const float *w = how->m;
    if (w) {
        for (int k = 0; k < 3; k++) mid[k] = m->x * w[k] + m->y * w[3 + k] + m->z * w[6 + k] + w[9 + k];
        r *= how->grow;
    }
    if (how->bone || how->much) r = r * 2 + 1;          /* arms and legs go further than at rest */
    if (!inside(mid, r)) return;
    if (how->lamp) for (int i = 0; i < 3; i++) {        /* where the sun is, seen from the model */
        const float *t = how->lamp->to;
        sun[i] = w ? -(w[3 * i] * t[0] + w[3 * i + 1] * t[1] + w[3 * i + 2] * t[2]) / (how->grow * 127) : -t[i] / 127;
    }
    const ExtraRec *extra = m->extra == ~0u ? NULL : b->extra + m->extra - b->block[m->first].corner;
    for (const BlockRec *k = &b->block[m->first], *e = k + m->count; k < e; k++) {
        float at[3] = { k->x, k->y, k->z };
        if (w) for (int i = 0; i < 3; i++) at[i] = k->x * w[i] + k->y * w[3 + i] + k->z * w[6 + i] + w[9 + i];
        int s = inside(at, m->count == 1 ? r + 1e-3f : k->r * how->grow), ready = 0;
        if (!s) continue;
        for (const BatchRec *t = &b->batch[k->batch], *te = t + k->batches; t < te; t++) {
            int shine = list == 2 && t->kind < 2 && t->shine < b->pics && extra && how->lamp && !how->dull;
            if ((t->kind > 2 ? 2 : t->kind) != list && !shine) continue;
            if (corners + t->count > MOST) { lost++; continue; }
            if (!ready) {
                mat_load(&view);
                if (w) {
                    for (int i = 0; i < 4; i++) { for (int j = 0; j < 3; j++) place_[i][j] = w[3 * i + j]; place_[i][3] = i == 3; }
                    mat_apply(&place_);
                }
                if (!how->bone) { mat_translate(k->x, k->y, k->z); mat_scale(k->scale, k->scale, k->scale); }
                ready = 1;
            }
            uint32_t pic = t->pic; float du = 0, dv = 0;
            if (t->move) {                              /* the picture moves */
                const MoveRec *q = &b->move[t->move - 1];
                float a = now_ * 60 * how->speed; a -= q->length * floorf(a / q->length);
                if (q->kind == 1) {
                    const float *f = q->k.slide; uint32_t i = 1;
                    while (i + 1 < q->count && f[3 * i] < a) i++;
                    if (q->count > 1) {
                        const float *g = f + 3 * i, *p = g - 3; float x = g[0] > p[0] ? fminf(fmaxf((a - p[0]) / (g[0] - p[0]), 0), 1) : 0;
                        du = p[1] + (g[1] - p[1]) * x; dv = p[2] + (g[2] - p[2]) * x;
                    }
                } else for (uint32_t i = 0; i < q->count; i++) if (!i || q->k.turn[2 * i + 1] <= a + 1) pic = q->k.turn[2 * i];
            }
            if (shine) pic = t->shine;
            header(&b->head[(pic < b->pics ? pic : b->pics) * 5 + (shine ? 3 : t->kind)]);
            /* corners as they are needed: batches of a block have their own, one after the other */
            const uint16_t *i = &b->index[t->first], *ie = i + t->count;
            const Corner *v = &b->corner[k->corner];
            static uint16_t have[4096]; static uint32_t have_block[4096];
            static uint32_t round; round++;
            const Point *a = NULL, *a2 = NULL;
            for (; i < ie; i++) {
                int n = *i & 0x7fff, slot = n & 4095;
                Point *p = &point[slot];
                if (have_block[slot] != round || have[slot] != n) {
                    const Corner *c = &v[n];
                    const ExtraRec *x = extra ? &extra[k->corner + n] : NULL;
                    float q[3] = { c->x, c->y, c->z }, nn[3] = { 0 };
                    if (how->much) for (int j = 0; j < m->shapes; j++) if (how->much[j] != 0) {
                        const int16_t *o = b->shape + 3 * (m->shape + (uint32_t)j * k->corners + n);
                        for (int l = 0; l < 3; l++) q[l] += o[l] * how->much[j];
                    }
                    if (x) { nn[0] = x->n[0]; nn[1] = x->n[1]; nn[2] = x->n[2]; }
                    if (how->bone && x) {
                        float o[3] = { 0 }, on[3] = { 0 };
                        q[0] = q[0] * k->scale + k->x; q[1] = q[1] * k->scale + k->y; q[2] = q[2] * k->scale + k->z;
                        for (int j = 0; j < 4; j++) if (x->much[j]) {
                            const float *f = how->bone[x->bone[j]]; float g = x->much[j] * (1 / 255.f);
                            for (int l = 0; l < 3; l++) {
                                o[l] += g * (q[0] * f[l] + q[1] * f[3 + l] + q[2] * f[6 + l] + f[9 + l]);
                                on[l] += g * (nn[0] * f[l] + nn[1] * f[3 + l] + nn[2] * f[6 + l]);
                            }
                        }
                        memcpy(q, o, 12); memcpy(nn, on, 12);
                    }
                    turn(p, q[0], q[1], q[2]);
                    p->u = c->u * (1 / 1024.f) + du; p->v = c->v * (1 / 1024.f) + dv; p->c = colour(c->c, t->kind >= 2);
                    if (shine) {                        /* what it mirrors: where the normal looks to, seen from the eye */
                        float o[3], g = .5f / 127;
                        if (w) { for (int l = 0; l < 3; l++) o[l] = nn[0] * w[l] + nn[1] * w[3 + l] + nn[2] * w[6 + l]; g /= how->grow; } else memcpy(o, nn, 12);
                        p->u = .5f + g * (o[0] * right[0] + o[1] * right[1] + o[2] * right[2]);
                        p->v = .5f - g * (o[0] * up[0] + o[1] * up[1] + o[2] * up[2]);
                        p->c = 0xff000000 | (t->much > 255 ? 255 : t->much) * 0x10101;
                    } else if (x && x->light && how->lamp) {
                        float l[3], f = nn[0] * sun[0] + nn[1] * sun[1] + nn[2] * sun[2];
                        if (f < 0) f = 0;
                        for (int j = 0; j < 3; j++) l[j] = how->lamp->around[j] + how->lamp->sun[j] * f;
                        p->c = bright(p->c, l, x->light);
                    }
                    if (t->kind == 4) p->c = bright(p->c, (float[3]){ how->alpha, how->alpha, how->alpha }, 255);
                    else if (how->alpha < 1) p->c = (p->c & 0xffffff) | (uint32_t)((p->c >> 24) * how->alpha) << 24;
                    have_block[slot] = round; have[slot] = n;
                }
                if (s == 1) put(p, *i & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX);
                else {
                    if (a) cut(a, a2, p);
                    a = a2; a2 = p;
                    if (*i & 0x8000) a = a2 = NULL;
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ motions */
static float key_at(const Bank *b, const MotionRec *m, uint32_t track, float t, const KeyRec **from) {
    const uint32_t *r = &b->track[2 * (m->first + track)];
    const KeyRec *k = &b->key[r[0]]; uint32_t lo = 0, hi = r[1] - 1; float x = t / m->length * 65535;
    *from = k;
    if (r[1] < 2) return 0;
    while (hi - lo > 1) { uint32_t mid = (lo + hi) / 2; if (k[mid].t <= x) lo = mid; else hi = mid; }
    *from = k += lo;
    return k[1].t > k->t ? fminf(fmaxf((x - k->t) / (k[1].t - k->t), 0), 1) : 0;
}

/* the matrices of the bones at a time, from the model at rest to where it is then */
static void pose(const Bank *b, const MeshRec *mesh, const MotionRec *m, float t, float (*out)[12]) {
    static float whole_[BONES][12];
    for (int i = 0; i < mesh->bones; i++) {
        const BoneRec *r = &b->bone[mesh->bone + i];
        const KeyRec *k; float f = key_at(b, m, i, t, &k), q[4], p[3], own[12], l = 0;
        const KeyRec *n = f > 0 ? k + 1 : k;
        for (int j = 0; j < 4; j++) l += (float)k->q[j] * n->q[j];
        for (int j = 0; j < 4; j++) q[j] = k->q[j] * (1 - f) + n->q[j] * (l < 0 ? -f : f);
        l = 1 / sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] + 1e-6f);
        for (int j = 0; j < 4; j++) q[j] *= l;
        for (int j = 0; j < 3; j++) p[j] = (k->p[j] + (n->p[j] - k->p[j]) * f) * m->size * (1 / 32767.f);
        float x = q[0], y = q[1], z = q[2], w = q[3];
        float turned[12] = { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w),
                             2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), p[0], p[1], p[2] };
        if (r->above >= 0) mix(own, turned, whole_[r->above]); else memcpy(own, turned, sizeof own);
        memcpy(whole_[i], own, sizeof own);
        mix(out[i], r->back, own);
    }
}

static void amounts(const Bank *b, const MeshRec *mesh, const MotionRec *m, float t, float *out) {
    for (uint32_t i = 0; i < mesh->shapes; i++) {
        const KeyRec *k; float f = i < m->count ? key_at(b, m, i, t, &k) : 0;
        out[i] = i < m->count ? (k->q[0] + ((f > 0 ? k[1].q[0] : k->q[0]) - k->q[0]) * f) * m->size * (1 / 32767.f) : 0;
    }
}

static int fits(const MeshRec *mesh, const MotionRec *m) { return m->kind ? mesh->shapes && m->count == mesh->shapes : mesh->bones && m->count == mesh->bones; }

/* ------------------------------------------------------------------ what stands in the level */
static void about_y(float *m, float degrees, float x, float y, float z) {
    float a = degrees * (F_PI / 180), c = fcos(a), s = fsin(a);
    float r[12] = { c, 0, -s, 0, 1, 0, s, 0, c, x, y, z };
    memcpy(m, r, sizeof r);
}

/* 0: not to be seen now */
static int placed(const PartRec *p, float *since, float *out, How *how, float *own) {
    float a[12], b[12], c[12], t = now_; const float *n = p->n;
    memcpy(out, p->m, sizeof p->m);
    *own = t * p->speed;
    switch (p->way) {
    case TURN: about_y(a, n[0] * fmodf(t, 360), 0, 0, 0); mix(out, a, p->m); break;
    case RING: about_y(a, 7 * 1024 / (2 * F_PI) * (1 - fcos(2 * F_PI * fmodf(t * 60 / 1024, 1))), 0, 0, 0); mix(out, a, p->m); break;
    case HOVER: out[10] += n[0] * fsin(2 * F_PI * fmodf(t / n[1], 1)); break;
    case RUIN: {
        float d[3] = { eye[0] - n[2], eye[1] - n[3], eye[2] - n[4] };
        if (*since < 0 && d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < n[5] * n[5]) *since = t;
        float y = *since < 0 ? n[0] : n[0] + (t - *since) * n[1];
        out[10] += y < 0 ? y : 0;
        break; }
    case WAVE: how->alpha = -1; break;                  /* its motion says how much */
    case LEAP: {
        float d[3] = { eye[0] - n[3], eye[1] - n[4], eye[2] - n[5] }, far = n[2] + 300;
        if (*since < 0 || t - *since > 8) { if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > far * far) return 0; *since = t; }
        float at = -170, v = 0;
        for (int i = (int)((t - *since) * 60); i > 0 && at < 170; i--) {
            if (at < -90) v = fminf(v + .4f, 4); else if (at < 25) v = fmaxf(v - .1f, 1.7f); else v = fminf(v + .09f, 5);
            at += v;
        }
        if (at >= 170) return 0;
        float s = fsin(at * (F_PI / 180)), k = fcos(at * (F_PI / 180));
        float r[12] = { n[1], 0, 0, 0, n[1] * k, n[1] * s, 0, -n[1] * s, n[1] * k, 0, n[0] * k, n[0] * s };
        mix(out, r, p->m);
        break; }
    case GULL: {
        float r = n[0], ph = fmodf(t * 180 + n[2] * 7, 360) * (F_PI / 180), q = fmodf(t * 420 + n[2] * 3, 360) * (F_PI / 180), low = fminf(r, 350);
        about_y(a, n[1] > 0 ? 90 : -90, r + .12f * low * fsin(ph), .11f * low * fsin(q), 0);
        about_y(b, n[2] + fmodf(n[1] * t, 360), 0, 0, 0);
        mix(c, a, b); mix(out, c, p->m);
        break; }
    case BIRD:
        about_y(a, n[1] >= 0 ? 180 : 0, n[0] * (1 + .06f * fsin(fmodf(t * .5f, 2 * F_PI))), 45 * fsin(fmodf(t * .7f, 2 * F_PI)), 0);
        for (int i = 0; i < 9; i++) a[i] *= n[3];
        about_y(b, fmodf(n[1] * t, 360), 0, 0, 0);
        mix(c, a, b); mix(out, c, p->m);
        break;
    }
    return 1;
}

static void draw_things(int list) {
    static float bones[BONES][12], much[SHAPES], m[12];
    for (uint32_t i = 0; i < things.count; i++) {
        const ThingRec *t = &things.r[i];
        float d[3] = { t->p[0] - eye[0], t->p[1] - eye[1], t->p[2] - eye[2] }, far = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], reach = t->reach + 200;
        if (!t->parts || far > reach * reach) continue;
        for (uint32_t k = t->first; k < t->first + t->parts; k++) {
            const PartRec *p = &things.part[k]; How how = { m, 1, NULL, NULL, &things.lamp[p->light], p->speed, 1, far > 400 * 400 }; float at;
            if (!placed(p, &things.since[k], m, &how, &at)) continue;
            float near = far;
            if (p->way == RING) { float e[3] = { p->m[9] - eye[0], p->m[10] - eye[1], p->m[11] - eye[2] }; near = e[0] * e[0] + e[1] * e[1] + e[2] * e[2]; how.dull = 0; }
            if (p->shadow) {
                float most = p->n[1] * p->n[1];
                how.alpha = p->n[0] * (most > 0 ? fminf((most - near) * 4.4444e-5f, 1) : 1);
                if (how.alpha <= 0) continue;
            }
            how.grow = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            uint32_t n = near > 150 * 150 ? p->far_ : p->model;
            if (p->row > 1) n = p->model + (uint32_t)(at * 60) % p->row;
            const MeshRec *mesh = &extra_bank.mesh[n];
            const MotionRec *q = p->motion ? &extra_bank.motion[p->motion - 1] : NULL;
            if (q && p->n[5] > 0 && p->then) {          /* it sleeps until one is near */
                if (things.since[k] < 0 && far < p->n[5] * p->n[5]) things.since[k] = now_;
                at = things.since[k] < 0 ? 0 : now_ - things.since[k];
                if (at >= q->length) { at -= q->length; q = &extra_bank.motion[p->then - 1]; }
            }
            if (q && fits(mesh, q)) {
                at = fmodf(at, q->length);
                if (how.alpha < 0) { float f = at / q->length; how.alpha = fminf(fmaxf((.5f - (f > .5f ? 1 - f : f)) * 1.6f + .2f, .2f), 1); }
                if (q->kind) { amounts(&extra_bank, mesh, q, at, much); how.much = much; } else { pose(&extra_bank, mesh, q, at, bones); how.bone = (const float (*)[12])bones; }
            }
            draw_mesh(&extra_bank, mesh, list, &how);
        }
    }
}

static void draw_ground(void) {                         /* the collision: a colour for each kind */
    header(&plain[0]);
    mat_load(&view);
    for (uint32_t i = 0; i < ground.tris && corners < MOST; i++) {
        const GroundRec *t = &ground.t[i];
        const float *a = &ground.p[3 * t->c[0]];
        if ((eye[0] - a[0]) * t->n[0] + (eye[1] - a[1]) * t->n[1] + (eye[2] - a[2]) * t->n[2] < 0 || !inside(a, 600)) continue;
        Point p[3];
        uint32_t k = t->kind * 2654435761u, l = 120 + 120 * fabsf(t->n[1] * .8f + t->n[0] * .4f + t->n[2] * .2f);
        uint32_t c = 0xff000000 | ((k >> 24 & 127) + 128) * l / 255 << 16 | ((k >> 16 & 127) + 128) * l / 255 << 8 | ((k >> 8 & 127) + 128) * l / 255;
        for (int j = 0; j < 3; j++) { const float *q = &ground.p[3 * t->c[j]]; turn(&p[j], q[0], q[1], q[2]); p[j].u = p[j].v = 0; p[j].c = c; }
        cut(&p[0], &p[1], &p[2]);
    }
}

static void say(int line, const char *form, ...) {
    static uint16_t dots[512 * 32] __attribute__((aligned(32)));
    char s[44]; va_list v;
    va_start(v, form); vsnprintf(s, sizeof s, form, v); va_end(v);
    s[42] = 0;
    if (!strcmp(s, text_now[line])) return;
    strcpy(text_now[line], s);
    memset(dots, 0, sizeof dots);
    bfont_draw_str(dots, 512, 0, s);
    pvr_txr_load(dots, text_memory[line], sizeof dots);
}

static void quad(const pvr_poly_hdr_t *h, float x, float y, float w, float t, float u, float v, uint32_t c, float z) {
    header(h);
    for (int k = 0; k < 4; k++) {
        pvr_vertex_t *o = pvr_dr_target();
        o->flags = k == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; o->x = x + (k & 1) * w; o->y = y + (k >> 1) * t; o->z = z;
        o->u = (k & 1) * u; o->v = (k >> 1) * v; o->argb = c; o->oargb = 0;
        pvr_dr_commit(o);
    }
}

static int visible(const MeshRec *m) {
    int in = 0;
    if (!m->part) return 1;
    for (uint32_t i = 0; i < seen_.count; i++) {
        const SeenRec *r = &seen_.r[i];
        if (eye[0] < r->low[0] || eye[0] > r->high[0] || eye[1] < r->low[1] || eye[1] > r->high[1] || eye[2] < r->low[2] || eye[2] > r->high[2]) continue;
        in = 1;
        if (r->part == (int)m->part) return 1;
    }
    return !in;                                         /* outside of all of them everything is shown */
}

static void frame(int one, int motion, float since, int help) {
    static const LampRec day = { { .29f, .33f, .37f }, { 1, 1, 1 }, { -.34f, -.87f, -.34f } };
    static float bones[BONES][12], much[SHAPES];
    How how = { NULL, 1, NULL, NULL, &day, 1, 1, 0 };
    corners = lost = 0;
    pvr_wait_ready();
    pvr_set_bg_color(.18f, .2f, .24f);
    if (one >= 0 && motion >= 0) {
        const MotionRec *q = &bank.motion[motion]; float t = fmodf(now_ - since, q->length);
        if (q->kind) { amounts(&bank, &bank.mesh[one], q, t, much); how.much = much; } else { pose(&bank, &bank.mesh[one], q, t, bones); how.bone = (const float (*)[12])bones; }
    }
    pvr_scene_begin();
    for (int list = 0; list < 3; list++) {
        pvr_list_begin(list == 0 ? PVR_LIST_OP_POLY : list == 1 ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY);
        if (solid_ground && ground.tris) { if (!list) draw_ground(); }
        else if (one >= 0) draw_mesh(&bank, &bank.mesh[one], list, &how);
        else {
            for (uint32_t i = 0; i < bank.meshes; i++) if (visible(&bank.mesh[i])) draw_mesh(&bank, &bank.mesh[i], list, &how);
            draw_things(list);
        }
        if (list == 2 && help) {
            quad(&plain[1], 24, 24, 592, 28 * LINES + 12, 0, 0, 0x90000000, 1);
            for (int i = 0; i < LINES; i++) quad(&text_head[i], 36, 30 + 28 * i, 512, 32, 1, 1, 0xffffffff, 1.1f);
        }
        pvr_list_finish();
    }
    pvr_scene_finish();
    if (lost || corners > MOST * .9f) range = fmaxf(range * .95f, 1500);
    else if (corners < MOST * .75f) range = fminf(range * 1.01f, FAR);
}

/* ------------------------------------------------------------------ music */
static snd_stream_hnd_t stream; static file_t music = FILEHND_INVALID; static uint32_t left, again, bytes_; static int ended;
static void *more(snd_stream_hnd_t h, int wanted, int *got) {
    static uint8_t piece[16384 * 2] __attribute__((aligned(32)));
    (void)h;
    if (wanted > (int)sizeof piece) wanted = sizeof piece;
    for (int at = 0; at < wanted;) {
        if (!left && again != ~0u) { fs_seek(music, 32 + again, SEEK_SET); left = bytes_ - again; }
        ssize_t n = left ? fs_read(music, piece + at, (uint32_t)(wanted - at) > left ? left : (uint32_t)(wanted - at)) : 0;
        if (n <= 0) { memset(piece + at, 0x80, wanted - at); ended++; break; }     /* up, down, up: silence */
        left -= n; at += n;
    }
    *got = wanted;
    return piece;
}

static void next_song(void) {
    uint32_t head[8]; char path[40];
    if (playing >= 0) { snd_stream_stop(stream); fs_close(music); music = FILEHND_INVALID; }
    if (++playing >= songs) { playing = -1; return; }
    snprintf(path, sizeof path, "/cd/%s", song[playing]);
    music = fs_open(path, O_RDONLY);
    if (music == FILEHND_INVALID || fs_read(music, head, 32) != 32 || memcmp(head, "SHA2", 4)) stop("not music:", song[playing]);
    left = bytes_ = head[2]; again = head[4]; ended = 0;
    snd_stream_start_adpcm(stream, head[1], head[3] == 2);
    printf("SHV music %s: %lu Hz, %lu channels\n", song[playing], (unsigned long)head[1], (unsigned long)head[3]);
}

/* ------------------------------------------------------------------ */
static int order(const void *a, const void *b) { return strcmp(a, b); }

static void find(void) {
    file_t d = fs_open("/cd", O_RDONLY | O_DIR);
    const dirent_t *e;
    while (d >= 0 && (e = fs_readdir(d))) {
        const char *dot = strrchr(e->name, '.');
        if (!dot || strlen(e->name) > 12) continue;
        if (dot - e->name == 4 && (e->name[0] | 32) == 's' && (e->name[3] | 32) == 'o' && !strcasecmp(dot, ".SHM")) continue;     /* comes with its level */
        char *to = !strcasecmp(dot, ".SHM") && names < 48 ? name[names++] : !strcasecmp(dot, ".SHA") && strncasecmp(e->name, "BANK", 4) && songs < 16 ? song[songs++] : NULL;
        if (to) for (int i = 0; (to[i] = e->name[i] >= 'a' && e->name[i] <= 'z' ? e->name[i] - 32 : e->name[i]); i++);
    }
    if (d >= 0) fs_close(d);
    qsort(name, names, sizeof *name, order); qsort(song, songs, sizeof *song, order);
    if (!names) stop("no models on the disc", "");
}

/* a place above ground n of count, and the one after it */
static void stand(uint32_t n, uint32_t count, float *from, float *to) {
    float *out[2] = { from, to };
    for (int k = 0; k < 2; k++) {
        uint32_t i = ground.tris ? (uint64_t)((n + k) % count) * ground.tris / count : 0;
        while (i + 1 < ground.tris && ground.t[i].n[1] < .8f) i++;
        const float *p = ground.tris ? &ground.p[3 * ground.t[i].c[0]] : &bank.mesh[0].x;
        out[k][0] = p[0]; out[k][1] = p[1] + (k ? 60 : 180); out[k][2] = p[2];
    }
}

/* where a level begins to be shown: in front of the first row of rings; 0: there is none */
static int first_row(float *from, float *to) {
    for (uint32_t i = 0; i < things.count; i++) {
        const ThingRec *t = &things.r[i];
        if (t->list || t->kind != 3 || t->parts < 6) continue;
        const float *a = things.part[t->first].m + 9, *b = things.part[t->first + t->parts / 2 - 1].m + 9;     /* the shadows come after the rings */
        float x = b[0] - a[0], z = b[2] - a[2], l = sqrtf(x * x + z * z);
        if (l < 60) continue;
        memcpy(to, b, 12);
        from[0] = a[0] - x / l * 60; from[1] = a[1] + 35; from[2] = a[2] - z / l * 60;
        return 1;
    }
    return 0;
}

/* the next one that fits the model; -1: none, at rest */
static int next_motion(int one, int motion, int step) {
    for (uint32_t i = 0; i < bank.motions; i++) {
        motion += step;
        if (motion < -1) motion = bank.motions - 1;
        if (motion >= (int)bank.motions || motion < 0) return -1;
        if (fits(&bank.mesh[one], &bank.motion[motion])) return motion;
    }
    return -1;
}

#ifdef TOUR
/* TOUR.TXT on the disc: only these places of the first level; each line: from x y z, to x y z */
static int listed(int want, float *from, float *to) {
    static char *text; uint32_t size;
    if (!text && (text = load("TOUR.TXT", &size, 0))) text[size] = 0;
    const char *p = text;
    while (p && want-- > 0) if ((p = strchr(p, '\n'))) p++;
    return p ? sscanf(p, "%f %f %f %f %f %f", from, from + 1, from + 2, to, to + 1, to + 2) == 6 ? 1 : -1 : 0;
}

/* one of each kind of thing in the level: where to look at it from */
static int kinds(int want, float *from, float *to) {
    static uint16_t had[64]; int n = 0;
    for (uint32_t i = 0; i < things.count; i++) {
        const ThingRec *t = &things.r[i]; uint16_t k = t->list << 8 | t->kind; int j = 0;
        if (!t->parts) continue;
        while (j < n && had[j] != k) j++;
        if (j < n || n == 64) continue;
        had[n] = k;
        if (n++ == want) {
            const PartRec *p = &things.part[t->first]; const MeshRec *m = &extra_bank.mesh[p->model];
            float r = fminf(fmaxf(m->r * 3, 60), 900), grow = sqrtf(p->m[0] * p->m[0] + p->m[1] * p->m[1] + p->m[2] * p->m[2]);
            for (int x = 0; x < 3; x++) to[x] = p->m[9 + x] + m->x * p->m[x] + m->y * p->m[3 + x] + m->z * p->m[6 + x];
            if (p->way >= GULL) r = p->n[0];
            r *= grow;
            from[0] = to[0] + r * .45f; from[1] = to[1] + r * .35f; from[2] = to[2] + r * .85f;
            printf("SHV thing %04x: %d parts\n", k, t->parts);
            return 1;
        }
    }
    return 0;
}
#endif

int main(void) {
    pvr_init_params_t p = { { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1792 * 1024, 0, 0, 0, 3 };
    vid_set_mode(DM_640x480, PM_RGB565);
    pvr_init(&p);
    PVR_SET(PVR_PT_ALPHA_REF, 0x80);
    pvr_set_zclip(1e-7f);                               /* else the background hides the sky, which is 50000 units away */
    pvr_poly_cxt_t c;
    for (int i = 0; i < 2; i++) { pvr_poly_cxt_col(&c, i ? PVR_LIST_TR_POLY : PVR_LIST_OP_POLY); c.gen.culling = PVR_CULLING_NONE; pvr_poly_compile(&plain[i], &c); }
    for (int i = 0; i < LINES; i++) {
        text_memory[i] = pvr_mem_malloc(512 * 32 * 2);
        pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, 512, 32, text_memory[i], PVR_FILTER_NONE);
        c.gen.culling = PVR_CULLING_NONE;
        pvr_poly_compile(&text_head[i], &c);
    }
    snd_stream_init(); stream = snd_stream_alloc(more, 16384);
    find();
    float at[3] = { 0 }, to[3], yaw = 0, pitch = 0, far = 3, since = 0; int motion = -1, one = 0, level = 0, fresh = 1, help = 1; uint32_t was = ~0u, frames = 0, place = 0;
    uint64_t start = timer_ms_gettime64(), before = start;
#ifdef TOUR
    int step = 0, wait = 0;
#endif
    for (;;) {
        if (fresh) {
            open_file(name[now]); fresh = 0; one = 0; solid_ground = 0; yaw = 3.6f; pitch = -.2f; far = 2.1f; place = 0;
            level = ground.tris != 0 || seen_.count; motion = -1;
            near_ = level ? 8 : .5f;
            if (level) { if (!first_row(at, to)) stand(0, 24, at, to); yaw = atan2f(to[0] - at[0], to[2] - at[2]); }
        }
        uint32_t held = 0; float jx = 0, jy = 0, lift = 0;
        maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
        cont_state_t *s = d ? (cont_state_t *)maple_dev_status(d) : NULL;
        if (s) {
            held = s->buttons; lift = (s->rtrig - s->ltrig) / 255.f;
            jx = abs(s->joyx) > 12 ? s->joyx / 128.f : 0; jy = abs(s->joyy) > 12 ? s->joyy / 128.f : 0;
        }
        uint32_t hit = held & ~was; was = held;
        if (hit) printf("SHV pressed %s%s%s%s%s%s%s%s%s\n", hit & CONT_A ? "A " : "", hit & CONT_B ? "B " : "", hit & CONT_X ? "X " : "", hit & CONT_Y ? "Y " : "", hit & CONT_START ? "START " : "",
                        hit & CONT_DPAD_UP ? "UP " : "", hit & CONT_DPAD_DOWN ? "DOWN " : "", hit & CONT_DPAD_LEFT ? "LEFT " : "", hit & CONT_DPAD_RIGHT ? "RIGHT " : "");
        uint64_t t = timer_ms_gettime64(); float dt = fminf((t - before) / 1000.f, .1f); before = t; now_ += dt;
        yaw -= jx * 2 * dt; pitch = fminf(fmaxf(pitch - jy * 1.5f * dt, -1.45f), 1.45f);
        if (hit & CONT_START) { now = (now + 1) % names; fresh = 1; continue; }
        if (hit & CONT_Y) help = !help;
        if (hit & CONT_B && songs) next_song();
        if (hit & CONT_X) solid_ground = !solid_ground;
#ifdef TOUR
        /* goes through everything by itself and says when a picture is to be taken */
        if (++wait > 20) {
            float look_from[3], look_to[3];
            int last = level ? 13 : (int)(bank.meshes < 4 ? bank.meshes : 4);
            printf("[SHOT] %s-%02d\n", strtok(strcpy((char[16]){ 0 }, name[now]), "."), step);
            thd_sleep(600);
            wait = 0;
            ++step;
            int only = listed(step - 1, look_from, look_to);
            if (only < 0) { printf("[QUIT]\n"); thd_sleep(3000); return 0; }
            if (only) help = 0;
            if (only || (level && step >= 13 && kinds(step - 13, look_from, look_to))) {
                memcpy(at, look_from, 12);
                float d[3] = { look_to[0] - at[0], look_to[1] - at[1], look_to[2] - at[2] };
                yaw = atan2f(d[0], d[2]); pitch = atan2f(d[1], sqrtf(d[0] * d[0] + d[2] * d[2])); solid_ground = 0;
                wait = -30;
            } else if (step >= last) { step = 0; if (++now == names) { printf("[QUIT]\n"); thd_sleep(3000); return 0; } fresh = 1; continue; }
            else if (level) { stand(step * 2, 24, at, to); yaw = atan2f(to[0] - at[0], to[2] - at[2]); pitch = -.1f; solid_ground = step == 12; }
            else { one = step * bank.meshes / last; motion = -1; for (int i = 0; i <= step; i++) motion = next_motion(one, motion, 1); since = now_; }
        }
#endif
        float cp = fcos(pitch), dir[3] = { fsin(yaw) * cp, fsin(pitch), fcos(yaw) * cp };
        if (level) {
            float v = (held & CONT_A ? 3000 : 900) * dt, go = !!(held & CONT_DPAD_UP) - !!(held & CONT_DPAD_DOWN), side = !!(held & CONT_DPAD_RIGHT) - !!(held & CONT_DPAD_LEFT);
            at[0] += (dir[0] * go - fcos(yaw) * side) * v; at[1] += (dir[1] * go + lift) * v; at[2] += (dir[2] * go + fsin(yaw) * side) * v;
            for (int i = 0; i < 3; i++) to[i] = at[i] + dir[i];
            if (hit & CONT_A && !(held & (CONT_DPAD_UP | CONT_DPAD_DOWN | CONT_DPAD_LEFT | CONT_DPAD_RIGHT))) { place = (place + 1) % 24; stand(place, 24, at, to); }
            say(0, "%s   %d %d %d", name[now], (int)at[0], (int)at[1], (int)at[2]);
            say(1, "Pad, L, R: fly  A: fast / next place");
        } else {
            const MeshRec *m = &bank.mesh[one];
            if (hit & CONT_DPAD_RIGHT) { one = (one + 1) % bank.meshes; motion = -1; }
            if (hit & CONT_DPAD_LEFT) { one = (one + bank.meshes - 1) % bank.meshes; motion = -1; }
            if (hit & (CONT_DPAD_UP | CONT_DPAD_DOWN)) motion = next_motion(one, motion, hit & CONT_DPAD_UP ? 1 : -1), since = now_;
            far = fminf(fmaxf(far - lift * 3 * dt, 1.2f), 12);
            m = &bank.mesh[one];
            float r = fmaxf(m->r, 1) * far;
            for (int i = 0; i < 3; i++) { to[i] = (&m->x)[i]; at[i] = to[i] - dir[i] * r; }
            say(0, "%s   %s", name[now], m->name);
            if (motion >= 0) say(1, "%s  %d/100 s", bank.motion[motion].name, (int)(bank.motion[motion].length * 100));
            else say(1, "Pad: other model, up: motion  L, R: far");
        }
        say(2, "START: next file  X: ground  B: music");
        look(at, to);
        frame(level ? -1 : one, motion, since, help);
        if (playing >= 0) snd_stream_poll(stream);
        if (ended > 3) { ended = 0; snd_stream_stop(stream); }
        if (++frames % 120 == 0) { printf("SHV %d frames a second, %d corners, range %d\n", (int)(120000 / (t - start + 1)), corners, (int)range); start = t; }
    }
}
