/* Looks at the files of tools/convert.py on a Dreamcast: flies through levels, turns models. No game. (c) 2026 Pascal Papara, GPL v3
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

/* the formats: tools/shdata/bank.py and convert.py */
typedef struct { uint32_t place; uint16_t w, h, flags, zero; } PicRec;
typedef struct { char name[24]; float x, y, z, r; uint32_t first, count, part, zero; } MeshRec;
typedef struct { float x, y, z, r, scale; uint32_t corner, batch; uint16_t corners, batches; } BlockRec;
typedef struct { uint16_t pic; uint8_t kind, zero; uint32_t first; uint16_t count, zero2; } BatchRec;
typedef struct { int16_t x, y, z; uint16_t c; int16_t u, v; } Corner;
typedef struct { int32_t part, low[3], high[3]; } SeenRec;
typedef struct { uint16_t c[3], zero; float n[3]; uint32_t kind; } GroundRec;
typedef struct { float x, y, d, w, u, v; uint32_t c, pad; } Point;

static struct {
    uint32_t pics, meshes, blocks, batches, corners, indices, bytes;
    const MeshRec *mesh; const BlockRec *block; const BatchRec *batch; const Corner *corner; const uint16_t *index;
    pvr_poly_hdr_t *head; pvr_ptr_t memory; void *file;
} bank;
static struct { void *file; const float *p; const GroundRec *t; uint32_t corners, tris; } ground;
static struct { void *file; const SeenRec *r; uint32_t count; } seen_;
static char name[48][16], song[16][16]; static int names, songs, now, playing = -1;
static Point point[4096] __attribute__((aligned(32)));
static matrix_t view __attribute__((aligned(32)));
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

static void unload(void) {
    if (!bank.file) return;
    pvr_wait_ready(); pvr_wait_render_done();           /* the last frame still needs the pictures */
    pvr_mem_free(bank.memory); free(bank.head); free(bank.file); free(ground.file); free(seen_.file);
    memset(&bank, 0, sizeof bank); memset(&ground, 0, sizeof ground); memset(&seen_, 0, sizeof seen_);
}

static void open_file(const char *n) {
    uint32_t size, *h;
    unload();
    h = load(n, &size, 1);
    if (size < 32 || memcmp(h, "SHM1", 4)) stop("not a model file:", n);
    memcpy(&bank, h + 1, 28);
    const PicRec *pic = (const PicRec *)(h + 8);
    bank.mesh = (const MeshRec *)(pic + bank.pics);
    bank.block = (const BlockRec *)(bank.mesh + bank.meshes);
    bank.batch = (const BatchRec *)(bank.block + bank.blocks);
    bank.corner = (const Corner *)(bank.batch + bank.batches);
    bank.index = (const uint16_t *)(bank.corner + bank.corners);
    uint32_t models = ((uint32_t)((uint8_t *)(bank.index + bank.indices) - (uint8_t *)h) + 31) & ~31;
    if (models + bank.bytes != size) stop("wrong size:", n);
    bank.memory = pvr_mem_malloc(bank.bytes ? bank.bytes : 32);
    if (!bank.memory) stop("not enough video memory for", n);
    if (bank.bytes) pvr_txr_load((uint8_t *)h + models, bank.memory, bank.bytes);
    bank.head = memalign(32, (bank.pics + 1) * 4 * sizeof *bank.head);
    if (!bank.head) stop("not enough memory for", n);
    static const int lists[4] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY, PVR_LIST_TR_POLY };
    for (uint32_t i = 0; i < (bank.pics + 1) * 4; i++) {
        pvr_poly_cxt_t c;
        const PicRec *t = &pic[i / 4];
        int kind = i % 4;
        if (i / 4 < bank.pics) {
            pvr_poly_cxt_txr(&c, lists[kind], (t->flags & 4 ? PVR_TXRFMT_ARGB4444 : t->flags & 1 ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_VQ_ENABLE | PVR_TXRFMT_TWIDDLED,
                             t->w, t->h, (uint8_t *)bank.memory + t->place, PVR_FILTER_BILINEAR);
            c.txr.mipmap = PVR_MIPMAP_ENABLE;
            c.txr.env = kind >= 2 ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE;
        } else pvr_poly_cxt_col(&c, lists[kind]);
        c.gen.culling = PVR_CULLING_NONE;
        if (kind >= 2) c.depth.write = PVR_DEPTHWRITE_DISABLE;
        if (kind == 3) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; }
        pvr_poly_compile(&bank.head[i], &c);
    }
    bank.file = h;
    if (!realloc(h, models)) stop("cannot shrink", n);  /* the pictures are in video memory now */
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

static void draw_mesh(const MeshRec *m, int list) {
    if (!inside(&m->x, m->r)) return;
    for (const BlockRec *k = &bank.block[m->first], *e = k + m->count; k < e; k++) {
        int s = inside(&k->x, k->r), ready = 0;
        if (!s) continue;
        for (const BatchRec *t = &bank.batch[k->batch], *te = t + k->batches; t < te; t++) {
            if ((t->kind > 2 ? 2 : t->kind) != list) continue;
            if (corners + t->count > MOST) { lost++; continue; }
            if (!ready) { mat_load(&view); mat_translate(k->x, k->y, k->z); mat_scale(k->scale, k->scale, k->scale); ready = 1; }
            header(&bank.head[(t->pic < bank.pics ? t->pic : bank.pics) * 4 + t->kind]);
            /* corners as they are needed: batches of a block have their own, one after the other */
            const uint16_t *i = &bank.index[t->first], *ie = i + t->count;
            const Corner *v = &bank.corner[k->corner];
            static uint16_t have[4096]; static uint32_t have_block[4096];
            static uint32_t round; round++;
            const Point *a = NULL, *b = NULL;
            for (; i < ie; i++) {
                int n = *i & 0x7fff, at = n & 4095;
                Point *p = &point[at];
                if (have_block[at] != round || have[at] != n) {
                    const Corner *c = &v[n];
                    turn(p, c->x, c->y, c->z);
                    p->u = c->u * (1 / 1024.f); p->v = c->v * (1 / 1024.f); p->c = colour(c->c, t->kind >= 2);
                    have_block[at] = round; have[at] = n;
                }
                if (s == 1) put(p, *i & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX);
                else {
                    if (a) cut(a, b, p);
                    a = b; b = p;
                    if (*i & 0x8000) a = b = NULL;
                }
            }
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

static void frame(int one, int help) {
    corners = lost = 0;
    pvr_wait_ready();
    pvr_set_bg_color(.18f, .2f, .24f);
    pvr_scene_begin();
    for (int list = 0; list < 3; list++) {
        pvr_list_begin(list == 0 ? PVR_LIST_OP_POLY : list == 1 ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY);
        if (solid_ground && ground.tris) { if (!list) draw_ground(); }
        else if (one >= 0) draw_mesh(&bank.mesh[one], list);
        else for (uint32_t i = 0; i < bank.meshes; i++) if (visible(&bank.mesh[i])) draw_mesh(&bank.mesh[i], list);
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
static snd_stream_hnd_t stream; static file_t music = FILEHND_INVALID; static uint32_t left, whole;
static void *more(snd_stream_hnd_t h, int wanted, int *got) {
    static uint8_t piece[16384 * 2] __attribute__((aligned(32)));
    (void)h;
    if (wanted > (int)sizeof piece) wanted = sizeof piece;
    if (!left) { fs_seek(music, 16, SEEK_SET); left = whole; }
    if ((uint32_t)wanted > left) wanted = left;
    ssize_t n = fs_read(music, piece, wanted);
    if (n <= 0) { memset(piece, 0x80, wanted); n = wanted; }
    left -= n; *got = n;
    return piece;
}

static void next_song(void) {
    uint32_t head[4]; char path[40];
    if (playing >= 0) { snd_stream_stop(stream); fs_close(music); music = FILEHND_INVALID; }
    if (++playing >= songs) { playing = -1; return; }
    snprintf(path, sizeof path, "/cd/%s", song[playing]);
    music = fs_open(path, O_RDONLY);
    if (music == FILEHND_INVALID || fs_read(music, head, 16) != 16 || memcmp(head, "SHA1", 4)) stop("not music:", song[playing]);
    left = whole = head[2];
    snd_stream_start_adpcm(stream, head[1], 0);
}

/* ------------------------------------------------------------------ */
static int order(const void *a, const void *b) { return strcmp(a, b); }

static void find(void) {
    file_t d = fs_open("/cd", O_RDONLY | O_DIR);
    const dirent_t *e;
    while (d >= 0 && (e = fs_readdir(d))) {
        const char *dot = strrchr(e->name, '.');
        if (!dot || strlen(e->name) > 12) continue;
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

int main(void) {
    pvr_init_params_t p = { { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1792 * 1024, 0, 0, 0, 3 };
    vid_set_mode(DM_640x480, PM_RGB565);
    pvr_init(&p);
    PVR_SET(PVR_PT_ALPHA_REF, 0x80);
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
    float at[3] = { 0 }, to[3], yaw = 0, pitch = 0, far = 3; int one = 0, level = 0, fresh = 1, help = 1; uint32_t was = ~0u, frames = 0, place = 0;
    uint64_t start = timer_ms_gettime64(), before = start;
#ifdef TOUR
    int step = 0, wait = 0;
#endif
    for (;;) {
        if (fresh) {
            open_file(name[now]); fresh = 0; one = 0; solid_ground = 0; yaw = 3.6f; pitch = -.2f; far = 2.1f; place = 0;
            level = ground.tris != 0 || seen_.count;
            near_ = level ? 8 : .5f;
            if (level) { stand(0, 24, at, to); yaw = atan2f(to[0] - at[0], to[2] - at[2]); }
        }
        uint32_t held = 0; float jx = 0, jy = 0, lift = 0;
        maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
        cont_state_t *s = d ? (cont_state_t *)maple_dev_status(d) : NULL;
        if (s) {
            held = s->buttons; lift = (s->rtrig - s->ltrig) / 255.f;
            jx = abs(s->joyx) > 12 ? s->joyx / 128.f : 0; jy = abs(s->joyy) > 12 ? s->joyy / 128.f : 0;
        }
        uint32_t hit = held & ~was; was = held;
        uint64_t t = timer_ms_gettime64(); float dt = fminf((t - before) / 1000.f, .1f); before = t;
        yaw -= jx * 2 * dt; pitch = fminf(fmaxf(pitch - jy * 1.5f * dt, -1.45f), 1.45f);
        if (hit & CONT_START) { now = (now + 1) % names; fresh = 1; continue; }
        if (hit & CONT_Y) help = !help;
        if (hit & CONT_B && songs) next_song();
        if (hit & CONT_X) solid_ground = !solid_ground;
#ifdef TOUR
        /* goes through everything by itself and says when a picture is to be taken */
        if (++wait > 20) {
            int last = level ? 13 : (int)(bank.meshes < 4 ? bank.meshes : 4);
            printf("[SHOT] %s-%02d\n", strtok(strcpy((char[16]){ 0 }, name[now]), "."), step);
            thd_sleep(600);
            wait = 0;
            if (++step >= last) { step = 0; if (++now == names) { printf("[QUIT]\n"); thd_sleep(3000); return 0; } fresh = 1; continue; }
            if (level) { stand(step * 2, 24, at, to); yaw = atan2f(to[0] - at[0], to[2] - at[2]); pitch = -.1f; solid_ground = step == 12; }
            else one = step * bank.meshes / last;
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
            if (hit & CONT_DPAD_RIGHT) one = (one + 1) % bank.meshes;
            if (hit & CONT_DPAD_LEFT) one = (one + bank.meshes - 1) % bank.meshes;
            far = fminf(fmaxf(far - lift * 3 * dt, 1.2f), 12);
            m = &bank.mesh[one];
            float r = fmaxf(m->r, 1) * far;
            for (int i = 0; i < 3; i++) { to[i] = (&m->x)[i]; at[i] = to[i] - dir[i] * r; }
            say(0, "%s   %s", name[now], m->name);
            say(1, "Pad: other model  L, R: far, near");
        }
        say(2, "START: next file  X: ground  B: music");
        look(at, to);
        frame(level ? -1 : one, help);
        if (playing >= 0) snd_stream_poll(stream);
        if (++frames % 120 == 0) { printf("SHV %d frames a second, %d corners, range %d\n", (int)(120000 / (t - start + 1)), corners, (int)range); start = t; }
    }
}
