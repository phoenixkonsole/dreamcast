/* Looks at the files of tools/convert.py on a Dreamcast: flies through levels, shows models and how they move, and lets the team run (play.h). (c) 2026 Pascal Papara, GPL v3
   Clipping and rows of triangles as in crazytaxi3/game/draw.c. */
#include <kos.h>
#include <dc/fmath.h>
#include <dc/sound/sfxmgr.h>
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
typedef struct { float p[3], turn, range, scope, sx, sz; uint16_t start, arm, motion[7], come; float step; uint32_t first, side, wait; } WalkRec;
typedef struct { uint16_t model, form, side, times, many, more, first, last, flags, wait, most, life, longer, zero; float roll[4], colour[4], change[4], keep, fall, step[2], box[3], speed[3], faster[3], size[4]; } SprayRec;
typedef struct { uint32_t thing; uint16_t spray, way; float p[3], turn; } SpringRec;
typedef struct { int32_t part, low[3], high[3]; } SeenRec;
typedef struct { uint16_t c[3], zero; float n[3]; uint32_t kind; } GroundRec;
typedef struct { float x, y, d, w, u, v; uint32_t c, tag; } Point;
enum { STILL, TURN, RING, HOVER, RUIN, WAVE, LEAP, GULL, BIRD, PAWN, PULSE, RAINBOW, SPIN };

typedef struct {
    uint32_t pics, meshes, blocks, batches, corners, indices, bytes, moves, bones, extras, shapes;
    const MeshRec *mesh; const MoveRec *move; const BlockRec *block; const BatchRec *batch; const BoneRec *bone; const ExtraRec *extra; const int16_t *shape; const Corner *corner; const uint16_t *index;
    pvr_poly_hdr_t *head; pvr_ptr_t memory; void *file; uint16_t *span;
    uint32_t motions; const MotionRec *motion; const uint32_t *track; const KeyRec *key; void *motion_file;     /* how its models move */
} Bank;
static Bank bank, extra_bank, team_bank;                           /* the file that is shown; what stands in the level */
typedef struct { struct Pull *pull; float *uv; uint32_t count, corners, of[65]; } Skin;
static struct { const MeshRec *m; Skin *s; } skins[96]; static int skins_n; static uint32_t skins_;      /* models with bones, made ready */
static struct { void *file; uint32_t count, parts, lamps; const ThingRec *r; const PartRec *part; const LampRec *lamp; float *since; } things;
/* a pawn on its way; a source of sparks; a spark */
typedef struct { float p[3], to[2], speed; int a, state, ticks, motion; float at, foot[2][3]; } Walk;
typedef struct { const SprayRec *s; const Bank *b; float p[3], turn; int left, wait, alive, on, once; } Jet;
typedef struct { float p[3], v[3], size, grow, roll, spin, pic, step, c[4]; int life, jet; } Spark;
static struct { const WalkRec *r; const int16_t *high; const SprayRec *spray; const SpringRec *spring; uint32_t count, sprays, springs; Walk *w; Jet *jet; } live;
#define JETS 48                                         /* sources that come of hits, after those of the level */
static Spark spark[640]; static int sparks; static uint32_t ticks;
static struct { void *file; const float *p; const GroundRec *t; uint32_t corners, tris; } ground, death;
static struct { void *file; const SeenRec *r; uint32_t count; } seen_;
#define MOST_NAMES 512                                  /* the whole game has a few hundred */
#define MOST_SONGS 96
static char name[MOST_NAMES][16], song[MOST_SONGS][16]; static int names, songs, now, playing = -1;
static int team_no;                                     /* 0: TEAM, 1 to 3: TEAM1 ... */
static Point point[4096] __attribute__((aligned(32)));
static matrix_t view __attribute__((aligned(32))), place_ __attribute__((aligned(32)));
static const float *who;                                 /* whom the enemies see: the eye, or the figure */
static float now_;                                      /* seconds since the start */
static float near_ = 8, eye[3], right[3], up[3], ahead[3], range = FAR, edge[2], zoom = 500;     /* the game: 520 across, 480 up and down */
static int corners, lost, solid_ground, most = MOST;    /* most: so many corners may be there after what is drawn now */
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
        /* the end of a file goes to an odd address first: so it does not come as a stream, whose last 32 bytes KallistiOS waits for for ever in Flycast */
        uint32_t left = *size - at, odd = left < 2048 && left > 31;
        ssize_t k = fs_read(f, p + at + odd, left >= 65536 ? 65536 : left >= 2048 ? left & ~2047 : left);
        if (odd && k > 0) memmove(p + at, p + at + 1, k);
        if (k <= 0) stop("cannot read", n);
        at += k;
    }
    fs_close(f);
    return p;
}

#include "values.h"

static int fits_in(const char *n, int pictures) {       /* is there room for this file? */
    char path[24]; uint32_t h[16]; snprintf(path, sizeof path, "/cd/%s", n);
    file_t f = fs_open(path, O_RDONLY); if (f < 0) return 0;
    uint32_t size = fs_total(f); int ok = !pictures || (fs_read(f, h, 64) == 64 && h[11] < pvr_mem_available()); fs_close(f);
    void *p = ok ? malloc(size + (pictures ? 400 << 10 : 0)) : NULL; free(p);
    return p != NULL;
}

static void forget_skins(void) {                        /* their models go */
    while (skins_n) { Skin *s = skins[--skins_n].s; if (s) { free(s->pull); free(s->uv); free(s); } }
    skins_ = 0;
}

static void unload_bank(Bank *b) {
    if (!b->file) return;
    pvr_mem_free(b->memory); free(b->head); free(b->span); forget_skins(); free(b->file); free(b->motion_file);
    memset(b, 0, sizeof *b);
}

static void unload(void) {
    if (!bank.file) return;
    pvr_wait_ready(); pvr_wait_render_done();           /* the last frame still needs the pictures */
    unload_bank(&bank); unload_bank(&extra_bank);
    free(ground.file); free(death.file); free(seen_.file); free(things.file); free(things.since); free(live.w); free(live.jet);
    memset(&ground, 0, sizeof ground); memset(&death, 0, sizeof death); memset(&seen_, 0, sizeof seen_); memset(&things, 0, sizeof things);
    memset(&live, 0, sizeof live); sparks = 0;
}

static void open_motions(Bank *b, const char *n) {
    uint32_t size, *h = load(n, &size, 0);
    if (!h) return;
    b->motion_file = h; b->motions = h[1];
    b->motion = (const MotionRec *)(h + 4); b->track = (const uint32_t *)(b->motion + b->motions); b->key = (const KeyRec *)(b->track + 2 * h[2]);
    if (memcmp(h, "SHN1", 4) || (uint32_t)((const uint8_t *)(b->key + h[3]) - (uint8_t *)h) != size) stop("wrong file:", n);
}

static void open_kept(void);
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
    for (uint32_t i = 0; i < b->meshes; i++) {          /* in which lists something of it is drawn; 8: something mirrors */
        MeshRec *m = (MeshRec *)&b->mesh[i]; m->zero = 0;
        for (uint32_t k = m->first; k < m->first + m->count; k++) for (uint32_t j = b->block[k].batch; j < b->block[k].batch + b->block[k].batches; j++) {
            const BatchRec *t = &b->batch[j];
            m->zero |= 1 << (t->kind > 2 ? 2 : t->kind); if (t->kind < 2 && t->shine < b->pics) m->zero |= 8;
        }
    }
    b->span = malloc(4 * b->batches + 4);               /* which corners a batch has: the first, and how many */
    if (!b->span) stop("not enough memory for", n);
    for (uint32_t i = 0; i < b->batches; i++) {
        uint32_t low = 0x7fff, high = 0;
        for (uint32_t j = b->batch[i].first; j < b->batch[i].first + b->batch[i].count; j++) { uint32_t c = b->index[j] & 0x7fff; if (c < low) low = c; if (c > high) high = c; }
        b->span[2 * i] = low; b->span[2 * i + 1] = high >= low ? high - low + 1 : 0;
    }
    b->memory = pvr_mem_malloc(b->bytes ? b->bytes : 32);
    if (!b->memory) stop("not enough video memory for", n);
    if (b->bytes) pvr_txr_load((uint8_t *)h + models, b->memory, b->bytes);
    b->head = memalign(32, (b->pics + 1) * 8 * sizeof *b->head);
    if (!b->head) stop("not enough memory for", n);
    static const int lists[8] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY, PVR_LIST_TR_POLY, PVR_LIST_TR_POLY, PVR_LIST_TR_POLY, PVR_LIST_TR_POLY, PVR_LIST_TR_POLY };
    for (uint32_t i = 0; i < (b->pics + 1) * 8; i++) {
        pvr_poly_cxt_t c;
        const PicRec *t = &pic[i / 8];
        int kind = i % 8;
        if (i / 8 < b->pics && kind != 6) {
            pvr_poly_cxt_txr(&c, lists[kind], (t->flags & 4 ? PVR_TXRFMT_ARGB4444 : t->flags & 1 ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_VQ_ENABLE | PVR_TXRFMT_TWIDDLED,
                             t->w, t->h, (uint8_t *)b->memory + t->place, PVR_FILTER_BILINEAR);
            c.txr.mipmap = PVR_MIPMAP_ENABLE;
            c.txr.env = kind >= 2 ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE;
        } else pvr_poly_cxt_col(&c, lists[kind]);
        c.gen.culling = PVR_CULLING_NONE;
        if (kind >= 2) c.depth.write = PVR_DEPTHWRITE_DISABLE;
        if (kind == 3) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; }
        if (kind == 5) { c.blend.src = PVR_BLEND_ONE; c.blend.dst = PVR_BLEND_INVSRCALPHA; }
        if (kind == 4) { c.blend.src = PVR_BLEND_ZERO; c.blend.dst = PVR_BLEND_INVDESTCOLOR; }
        if (kind == 6) { c.blend.src = PVR_BLEND_INVDESTCOLOR; c.blend.dst = PVR_BLEND_ZERO; }      /* turns the colours round */
        if (kind == 7) { c.blend.src = PVR_BLEND_ONE; c.blend.dst = PVR_BLEND_ONE; }
        pvr_poly_compile(&b->head[i], &c);
    }
    b->file = h;
    if (!realloc(h, models)) stop("cannot shrink", n);  /* the pictures are in video memory now */
    char other[16];
    strcpy(other, n);
    other[strlen(other) - 1] = 'N';
    open_motions(b, other);
}

static inline void header(const pvr_poly_hdr_t *h);
#include "screens.h"
static void open_grid(void); static void open_solids(void); static void open_team(void), open_sounds(void), open_lead(const char *n), open_harm(void); static void close_play(void); static void open_hints(const char *n);       /* play.h */
static void act_in(const char *level); static void open_boss(int level), close_boss(void); static int is_level(const char *n);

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
    char deep[20]; snprintf(deep, sizeof deep, "%.*s_XX.SHC", (int)(dot - other), other);
    if ((death.file = h = load(deep, &size, 0))) {      /* who comes there is lost */
        death.corners = h[1]; death.tris = h[2]; death.p = (const float *)(h + 4); death.t = (const GroundRec *)(death.p + 3 * death.corners);
        if (memcmp(h, "SHC1", 4) || 16 + 12 * death.corners + death.tris * sizeof(GroundRec) != size) stop("wrong file:", deep);
    }
    act_in(n);                                        /* before there is anything else: it needs the room */
    strcpy(dot, ".SHO"); int own = 0;
    if (team_no) {                                      /* each team has things of its own, where the game has them */
        char n2[20]; snprintf(n2, sizeof n2, "%.*s_%d.SHO", (int)(dot - other), other, team_no);
        if ((h = things.file = load(n2, &size, 0))) own = 1;
    }
    if (own || (things.file = h = load(other, &size, 0))) {
        things.count = h[1]; things.parts = h[2]; things.lamps = h[3];
        live.count = h[4]; live.sprays = h[6]; live.springs = h[7];
        things.r = (const ThingRec *)(h + 8); things.part = (const PartRec *)(things.r + things.count); things.lamp = (const LampRec *)(things.part + things.parts);
        live.r = (const WalkRec *)(things.lamp + things.lamps); live.high = (const int16_t *)(live.r + live.count); live.spray = (const SprayRec *)(live.high + h[5]);
        live.spring = (const SpringRec *)(live.spray + live.sprays);
        if (memcmp(h, "SHO2", 4) || (uint32_t)((const uint8_t *)(live.spring + live.springs) - (uint8_t *)h) != size || !things.lamps) stop("wrong file:", other);
        live.w = calloc(live.count + 1, sizeof *live.w); live.jet = calloc(live.springs + live.count + JETS, sizeof *live.jet);
        if (!live.w || !live.jet) stop("not enough memory for", other);
        if (!(things.since = malloc(4 * things.parts + 4))) stop("not enough memory for", other);
        for (uint32_t i = 0; i < things.parts; i++) things.since[i] = -1;
        if (own) sprintf(dot, "O%d.SHM", team_no); else strcpy(dot, "O.SHM");
        open_bank(&extra_bank, other);
        open_kept();
    }
    if (things.count) {
        open_team(); open_sounds(); open_boss(is_level(n) ? atoi(n + 1) : 0);
        strcpy(dot, ".SHD"); open_screens(&stage_, other);
        static int over_for; char n3[12] = "PLAY.SHD"; if (team_no) sprintf(n3, "PLAY%d.SHD", team_no);      /* their faces */
        if (over_.file && over_for != team_no) close_screens(&over_);
        if (!over_.file) { over_for = team_no; open_screens(&over_, n3); if (!over_.file && team_no) open_screens(&over_, "PLAY.SHD"); }
        strcpy(dot, ".SHW");
    }
    open_lead(things.count ? other : NULL);
    char told[20]; snprintf(told, sizeof told, team_no ? "%.*s_%d.SHT" : "%.*s.SHT", (int)(dot - other), other, team_no); open_hints(things.count ? told : NULL);
    open_grid(); open_solids(); close_play(); open_harm(); sparks = 0;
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

#ifdef TOUR
static uint64_t took[8], took_from;                     /* microseconds: logic, level, things, team, hits, camera, waiting, the rest */
#define TAKES(k) do { uint64_t t_ = timer_us_gettime64(); took[k] += t_ - took_from; took_from = t_; } while (0)
#else
#define TAKES(k) (void)0
#endif

static float closer = 1;                                /* what is drawn over the same triangles comes a hair nearer: the console sorts by depth */

static inline void put(const Point *p, uint32_t flags) {
    pvr_vertex_t *o = pvr_dr_target();
    o->flags = flags; o->x = p->x * p->w; o->y = p->y * p->w; o->z = p->w * closer;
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

static inline void header(const pvr_poly_hdr_t *h) { pvr_poly_hdr_t *q = (pvr_poly_hdr_t *)pvr_dr_target(); *q = *h; pvr_dr_commit(q); }

/* how a model is drawn; what is 0 is not there */
typedef struct { const float *m; float grow; const float (*bone)[12]; const float *much; const LampRec *lamp; float speed, alpha; int dull; const float *tint; int glow, pass, light; } How;

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* What bones move is reckoned once a frame for all lists, and bone after bone, not corner after corner: loading a bone costs more than turning a corner.
   A pull is one bone at one corner, with its share already in it; what comes out holds first the sums, then what is drawn */
typedef struct Pull { float p[3], share, n[3]; uint32_t to; } __attribute__((aligned(32))) Pull;         /* to: the corner, 1 << 28 first, 1 << 29 last, 1 << 30 soft colours, 1 << 31 white and all in the light */
typedef struct { float x, y, w, u, v; uint32_t c; float d, zero; } __attribute__((aligned(32))) Kept;      /* x, y on the picture; u, v: what it mirrors */
typedef struct { const void *bone; const MeshRec *mesh; uint32_t frame; Kept *at; const float *uv; int front; } Skinned;
#define KEPT 14000
#define SKINNED 24
static Kept *kept; static uint32_t kept_used, frame_; static Skinned skinned[SKINNED]; static int skinned_, passing;       /* passing: these bones are not there for the whole frame */
static void open_kept(void) { if (!kept) kept = memalign(32, KEPT * sizeof *kept); }

static void mix(float *out, const float *a, const float *b) {   /* first a, then b: rows are directions, the last one the place */
    for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++)
        out[3 * i + k] = a[3 * i] * b[k] + a[3 * i + 1] * b[3 + k] + a[3 * i + 2] * b[6 + k] + (i == 3 ? b[9 + k] : 0);
}

static inline uint32_t bright(uint32_t c, const float *l, int amount) {
    int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    if (amount == 255) { r = r * l[0]; g = g * l[1]; b = b * l[2]; }
    else { float f = amount; r += (int)(f * l[0]); g += (int)(f * l[1]); b += (int)(f * l[2]); }
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return (c & 0xff000000) | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
}

/* a bone together with the eye: where a corner on it is to be seen, how much sun it gets, or what it mirrors */
typedef struct { matrix_t m; float t[3], pad[5]; } __attribute__((aligned(32))) Seen;       /* m: the corner's x, y, depth; and what the direction gives */

/* the shortest way to the chip for a corner: written from its end to its beginning, as the processor likes it */
static inline void vertex_(uint32_t *q, uint32_t flags, float x, float y, float z, float u, float v, uint32_t c) {
    uint32_t *e = q + 8;
    __asm__ volatile("mov.l %7,@-%0\n\tmov.l %6,@-%0\n\tfmov.s %5,@-%0\n\tfmov.s %4,@-%0\n\tfmov.s %3,@-%0\n\tfmov.s %2,@-%0\n\tfmov.s %1,@-%0\n\tmov.l %8,@-%0\n\tpref @%0"
                     : "+r"(e) : "f"(x), "f"(y), "f"(z), "f"(u), "f"(v), "r"(c), "r"(0), "r"(flags) : "memory");
}

#define SENDS(...) do { \
    uint32_t *q_ = (uint32_t *)pvr_dr_target(); const uint32_t go_ = PVR_CMD_VERTEX, end_ = PVR_CMD_VERTEX_EOL; \
    if (i < ie) for (;;) { int n_ = *i++; const uint32_t f_ = n_ < 0 ? end_ : go_; const Kept *o = &k[n_ & 0x7fff]; __VA_ARGS__ if (i == ie) break; q_ = (uint32_t *)((uint32_t)q_ ^ 32); } \
    pvr_dr_addr = (uint32_t)q_; \
} while (0)

static __attribute__((noinline)) void send_all(const Kept *k, const int16_t *i, const int16_t *ie) { SENDS(vertex_(q_, f_, o->x, o->y, o->w, o->u, o->v, o->c);); }
static __attribute__((noinline)) void send_mirror(const Kept *k, const int16_t *i, const int16_t *ie, uint32_t c) { SENDS(vertex_(q_, f_, o->x, o->y, o->w, o->u, o->v, c);); }
static __attribute__((noinline)) void send_skin(const Kept *k, const int16_t *i, const int16_t *ie, const float *uv, float du, float dv) {
    SENDS(const float *t = &uv[2 * (n_ & 0x7fff)]; vertex_(q_, f_, o->x, o->y, o->w, t[0] + du, t[1] + dv, o->c););
}

/* corners of what has no bones, all of a batch: as they are, in the light, or as a mirror (across and high: the eye's right and up from the model) */
#define ALL(...) \
    for (; n > 0; n--, c++, k++) { \
        __builtin_prefetch(c + 3); \
        register float x_ __asm__("fr4") = c->x, y_ __asm__("fr5") = c->y, z_ __asm__("fr6") = c->z, w_ __asm__("fr7") = 1; \
        __asm__ volatile("ftrv xmtrx,fv4" : "+f"(x_), "+f"(y_), "+f"(z_), "+f"(w_)); \
        float px = x_, py = y_, d = z_; if (d == 0) d = 1e-6f; \
        float w = 1 / d; k->x = px * w; k->y = py * w; k->w = w; k->d = d; \
        __VA_ARGS__ \
    }

static __attribute__((noinline)) void flat_(Kept *k, const Corner *c, int n, float du, float dv, int soft) {
    const float s = 1 / 1024.f;
    ALL(k->u = c->u * s + du; k->v = c->v * s + dv; k->c = colour(c->c, soft);)
}

/* how bright it gets in a light, from beside the sun to towards it in steps of 1/127: white, and 256 times as much as a colour had */
typedef struct { LampRec of; uint32_t white[160]; int16_t much[160][4]; } Shades;
static const Shades *shades_of(const LampRec *lamp) {
    static Shades have[6]; static int next;
    for (int i = 0; i < 6; i++) if (have[i].white[0] && !memcmp(&have[i].of, lamp, sizeof *lamp)) return &have[i];
    Shades *s = &have[next]; next = (next + 1) % 6; s->of = *lamp;
    for (int i = 0; i < 160; i++) {
        float l[3]; for (int k = 0; k < 3; k++) { l[k] = lamp->around[k] + lamp->sun[k] * i * (1 / 127.f); s->much[i][k] = fminf(fmaxf(l[k] * 256 + .5f, 0), 32000); }
        s->white[i] = bright(0xffffffff, l, 255);
    }
    return s;
}

static __attribute__((noinline)) void lit_(Kept *k, const Corner *c, int n, float du, float dv, int soft, const ExtraRec *e, const float *sun, const LampRec *lamp) {
    const Shades *t = shades_of(lamp);
    const float s = 1 / 1024.f, s0 = sun[0], s1 = sun[1], s2 = sun[2];
    ALL(uint32_t was = colour(c->c, soft); k->u = c->u * s + du; k->v = c->v * s + dv;
        if (e->light) {
            float f = e->n[0] * s0 + e->n[1] * s1 + e->n[2] * s2; if (f < 0) f = 0;
            if (e->light == 255) {
                int l = f * 127; if (l > 159) l = 159;
                if (c->c == 0xffff) was = t->white[l];
                else {
                    const int16_t *y = t->much[l]; int r_ = (int16_t)(was >> 16 & 255) * y[0] >> 8, g_ = (int16_t)(was >> 8 & 255) * y[1] >> 8, b_ = (int16_t)(was & 255) * y[2] >> 8;
                    was = (was & 0xff000000) | (r_ > 255 ? 255 : r_) << 16 | (g_ > 255 ? 255 : g_) << 8 | (b_ > 255 ? 255 : b_);
                }
            } else was = bright(was, (float[3]){ lamp->around[0] + lamp->sun[0] * f, lamp->around[1] + lamp->sun[1] * f, lamp->around[2] + lamp->sun[2] * f }, e->light);
        }
        k->c = was; e++;)
}

static __attribute__((noinline)) void mirror_(Kept *k, const Corner *c, int n, uint32_t much, const ExtraRec *e, const float *across, const float *high, float g) {
    const float a0 = across[0] * g, a1 = across[1] * g, a2 = across[2] * g, h0 = high[0] * g, h1 = high[1] * g, h2 = high[2] * g;
    ALL(float n0 = e->n[0]; float n1 = e->n[1]; float n2 = e->n[2]; k->u = .5f + n0 * a0 + n1 * a1 + n2 * a2; k->v = .5f - n0 * h0 - n1 * h1 - n2 * h2; k->c = much; e++;)
}

/* strips of a block that reaches behind the eye: whole ones go as they are, only those that cross it are cut */
static __attribute__((noinline)) void send_near(const Kept *k, const int16_t *i, const int16_t *ie, const float *uv, float du, float dv, uint32_t paint) {     /* uv: where its picture is, if not in k; paint: one colour for all, if not 0 */
    while (i < ie) {
        const int16_t *e = i; float low = 1e9f, high = -1e9f;
        for (;;) { int n = *e++; float d = k[n & 0x7fff].d; if (d < low) low = d; if (d > high) high = d; if (n < 0 || e == ie) break; }
        if (low >= NEARZ) { if (uv) send_skin(k, i, e, uv, du, dv); else if (paint) send_mirror(k, i, e, paint); else send_all(k, i, e); corners += e - i; }
        else if (high >= NEARZ) {
            Point p[3]; int n = 0;
            for (; i < e; i++, n++) {
                const Kept *o = &k[*i & 0x7fff];
                p[n % 3] = (Point){ o->x * o->d, o->y * o->d, o->d, o->w, o->u, o->v, paint && !uv ? paint : o->c, 0 };
                if (uv) { const float *q = &uv[2 * (*i & 0x7fff)]; p[n % 3].u = q[0] + du; p[n % 3].v = q[1] + dv; }
                if (n >= 2) cut(&p[(n - 2) % 3], &p[(n - 1) % 3], &p[n % 3]);
            }
        }
        i = e;
    }
}

static Skin *skin_of(const Bank *b, const MeshRec *m) {     /* made when it is first needed */
    for (int i = 0; i < skins_n; i++) if (skins[i].m == m) return skins[i].s;
    if (skins_n == 96) return NULL;
    Skin *s = NULL; const BlockRec *k = &b->block[m->first]; const ExtraRec *x = b->extra + m->extra; uint32_t pulls = 0;
    if (m->count == 1 && m->extra != ~0u && m->bones <= 64 && !m->shapes) {
        for (uint32_t i = 0; i < k->corners; i++) for (int j = 0; j < 4; j++) { if (x[i].much[j]) pulls++; if (x[i].much[j] == 255) break; }
        if (skins_ + pulls * sizeof(Pull) < 900 << 10 && (s = calloc(1, sizeof *s)) && (!(s->pull = memalign(32, pulls * sizeof(Pull) + 32)) || !(s->uv = malloc(8 * k->corners)))) { free(s->pull); free(s); s = NULL; }
    }
    if (s) {
        uint8_t *left = calloc(k->corners, 2), *soft = left ? left + k->corners : NULL; const Corner *c = b->corner + k->corner;
        if (!left) { free(s->pull); free(s->uv); free(s); return NULL; }
        for (uint32_t i = 0; i < k->corners; i++) for (int j = 0; j < 4; j++) { if (x[i].much[j]) left[i]++; if (x[i].much[j] == 255) break; }
        for (const BatchRec *t = &b->batch[k->batch], *e = t + k->batches; t < e; t++) if (t->kind >= 2) for (int i = 0; i < t->count; i++) soft[b->index[t->first + i] & 0x7fff] = 1;
        for (uint32_t i = 0; i < k->corners; i++) { s->uv[2 * i] = c[i].u * (1 / 1024.f); s->uv[2 * i + 1] = c[i].v * (1 / 1024.f); }
        for (uint32_t i = 0; i < k->corners; i++) soft[i] |= left[i] << 1;
        for (int o = 0; o < m->bones; o++) {
            s->of[o] = s->count;
            for (uint32_t i = 0; i < k->corners; i++) for (int j = 0; j < 4; j++) {
                if (x[i].much[j] && x[i].bone[j] == o) {
                    Pull *p = &s->pull[s->count++]; float h = x[i].much[j] * (1 / 255.f);
                    p->p[0] = (c[i].x * k->scale + k->x) * h; p->p[1] = (c[i].y * k->scale + k->y) * h; p->p[2] = (c[i].z * k->scale + k->z) * h; p->share = h;
                    for (int l = 0; l < 3; l++) p->n[l] = x[i].n[l] * h;
                    p->to = i | (x[i].light == 255 && c[i].c == 0xffff ? 1u << 31 : 0) | (left[i] == soft[i] >> 1 ? 1u << 28 : 0) | (left[i] == 1 ? 1u << 29 : 0) | (soft[i] & 1u) << 30;
                    left[i]--;
                }
                if (x[i].much[j] == 255) break;
            }
        }
        s->of[m->bones] = s->count; s->corners = k->corners; skins_ += pulls * sizeof(Pull); free(left);
    }
    skins[skins_n].m = m; skins[skins_n++].s = s;
    return s;
}

/* the corners of a model as its bones have them now, seen from the eye and in the light */
static Kept *skin(const Bank *b, const MeshRec *m, const How *how, const matrix_t all, const float *sun, const float **uv, int *front) {       /* front: all of it is before the eye */
    static matrix_t e __attribute__((aligned(32)));
    if (!kept || passing) return NULL;
    if (skinned_ && skinned[0].frame != frame_) skinned_ = kept_used = 0;
    for (int i = 0; i < skinned_; i++) if (skinned[i].bone == how->bone && skinned[i].mesh == m) { *uv = skinned[i].uv; *front = skinned[i].front; return skinned[i].at; }
    const Skin *s = skin_of(b, m);
    if (!s || skinned_ == SKINNED || kept_used + s->corners > KEPT || !how->lamp) return NULL;
    Kept *out = kept + kept_used; kept_used += s->corners;
    float low = 1e9f;
    const Corner *c = b->corner + b->block[m->first].corner; const ExtraRec *x = b->extra + m->extra; const LampRec *lamp = how->lamp;
    const uint32_t *shades = shades_of(lamp)->white;    /* white in the light */
    const float g = .5f / 127 / how->grow / zoom, a0 = lamp->around[0], a1 = lamp->around[1], a2 = lamp->around[2], s0 = lamp->sun[0], s1 = lamp->sun[1], s2 = lamp->sun[2];
    for (int o = 0; o < m->bones; o++) if (s->of[o] < s->of[o + 1]) {
        const float *f = how->bone[o];
        for (int i = 0; i < 4; i++) {
            float f0 = f[3 * i], f1 = f[3 * i + 1], f2 = f[3 * i + 2];
            for (int l = 0; l < 3; l++) e[i][l] = f0 * all[0][l] + f1 * all[1][l] + f2 * all[2][l] + (i == 3 ? all[3][l] : 0);
            e[i][3] = i < 3 ? f0 * sun[0] + f1 * sun[1] + f2 * sun[2] : 0;
        }
        mat_load(&e);
        for (const Pull *p = s->pull + s->of[o], *pe = s->pull + s->of[o + 1]; p < pe; p++) {
            __builtin_prefetch(p + 1);
            register float x0 __asm__("fr0") = p->p[0], x1 __asm__("fr1") = p->p[1], x2 __asm__("fr2") = p->p[2], x3 __asm__("fr3") = p->share;
            register float n0 __asm__("fr4") = p->n[0], n1 __asm__("fr5") = p->n[1], n2 __asm__("fr6") = p->n[2], n3 __asm__("fr7") = 0;
            __asm__ volatile("ftrv xmtrx,fv0\n\tftrv xmtrx,fv4" : "+f"(x0), "+f"(x1), "+f"(x2), "+f"(x3), "+f"(n0), "+f"(n1), "+f"(n2), "+f"(n3));
            uint32_t to = p->to, n = to & 0xffff; Kept *k = &out[n]; float *sum = &k->x;
            float px = x0, py = x1, pd = x2, nx = n0, ny = n1, nd = n2, nl = n3;
            if (!(to & 1 << 28)) { px += sum[0]; py += sum[1]; pd += sum[2]; nl += sum[3]; nx += sum[4]; ny += sum[6]; nd += sum[7]; }
            if (!(to & 1 << 29)) { sum[0] = px; sum[1] = py; sum[2] = pd; sum[3] = nl; sum[4] = nx; sum[6] = ny; sum[7] = nd; continue; }
            if (pd < low) low = pd;
            if (pd == 0) pd = 1e-6f;
            float w = 1 / pd; k->d = pd; k->w = w; k->x = px * w; k->y = py * w; k->u = .5f + g * (nx - 320 * nd); k->v = .5f + g * (ny - 240 * nd);
            if (nl < 0) nl = 0;
            if ((int32_t)to < 0) { int l = nl * 127; k->c = shades[l < 159 ? l : 159]; continue; }
            uint32_t was = colour(c[n].c, to >> 30 & 1); int much = x[n].light;
            k->c = much ? bright(was, (float[3]){ a0 + s0 * nl, a1 + s1 * nl, a2 + s2 * nl }, much) : was;
        }
    }
    *uv = s->uv; *front = low >= NEARZ;
    skinned[skinned_++] = (Skinned){ how->bone, m, frame_, out, s->uv, *front };
    return out;
}

/* whether something of a model is in this list and can be seen, before its bones are moved */
static int wanted_(const MeshRec *m, int list, const How *how, int moves) {
    float mid[3] = { m->x, m->y, m->z }, r = m->r; const float *w = how->m;
    if (!(how->light ? list == 2 : m->zero & (list == 2 ? how->dull ? 4 : 12 : 1 << list))) return 0;
    if (w) { for (int k = 0; k < 3; k++) mid[k] = m->x * w[k] + m->y * w[3 + k] + m->z * w[6 + k] + w[9 + k]; r *= how->grow; }
    return inside(mid, moves ? r * 2 + 1 : r);          /* arms and legs go further than at rest */
}

static void draw_mesh(const Bank *b, const MeshRec *m, int list, const How *how) {
    static Seen seen[BONES]; static uint32_t round_; int bones = 0, made = -1; int front = 0; Kept *old = NULL; const float *uv = NULL; static Kept flat[4096];
    float sun[3] = { 0 }, side[3], high[3], r = m->r;
    const float *w = how->m;
    if (!wanted_(m, list, how, how->bone || how->much)) return;
    if (w) r *= how->grow;
    if (how->bone || how->much) r = r * 2 + 1;
    if (how->lamp) for (int i = 0; i < 3; i++) {        /* where the sun is, seen from the model */
        const float *t = how->lamp->to;
        sun[i] = w ? -(w[3 * i] * t[0] + w[3 * i + 1] * t[1] + w[3 * i + 2] * t[2]) / (how->grow * 127) : -t[i] / 127;
    }
    for (int i = 0; i < 3; i++) if (w) { side[i] = w[3 * i] * right[0] + w[3 * i + 1] * right[1] + w[3 * i + 2] * right[2]; high[i] = w[3 * i] * up[0] + w[3 * i + 1] * up[1] + w[3 * i + 2] * up[2]; }
                                else { side[i] = right[i]; high[i] = up[i]; }
    const ExtraRec *extra = m->extra == ~0u ? NULL : b->extra + m->extra - b->block[m->first].corner;
    for (const BlockRec *k = &b->block[m->first], *e = k + m->count; k < e; k++) {
        float at[3] = { k->x, k->y, k->z };
        if (w) for (int i = 0; i < 3; i++) at[i] = k->x * w[i] + k->y * w[3 + i] + k->z * w[6 + i] + w[9 + i];
        int s = inside(at, m->count == 1 ? r + 1e-3f : k->r * how->grow), ready = 0;
        if (!s) continue;
        for (const BatchRec *t = &b->batch[k->batch], *te = t + k->batches; t < te; t++) {
            int shine = list == 2 && t->kind < 2 && t->shine < b->pics && extra && how->lamp && !how->dull;
            if ((t->kind > 2 || how->light ? 2 : t->kind) != list && !shine) continue;
            if (corners + (int)t->count > most) { lost++; continue; }
            if (!ready) {
                mat_load(&view);
                if (w) {
                    for (int i = 0; i < 4; i++) { for (int j = 0; j < 3; j++) place_[i][j] = w[3 * i + j]; place_[i][3] = i == 3; }
                    mat_apply(&place_);
                }
                if (!how->bone) { mat_translate(k->x, k->y, k->z); mat_scale(k->scale, k->scale, k->scale); }
                else if (!bones) {
                    matrix_t all __attribute__((aligned(32))); mat_store(&all);
                    if ((old = skin(b, m, how, all, sun, &uv, &front))) bones = m->bones;
                    for (; bones < m->bones; bones++) {
                        const float *f = how->bone[bones]; Seen *o = &seen[bones];
                        for (int i = 0; i < 4; i++) {
                            float f0 = f[3 * i], f1 = f[3 * i + 1], f2 = f[3 * i + 2];
                            for (int l = 0; l < 3; l++) o->m[i][l] = f0 * all[0][l] + f1 * all[1][l] + f2 * all[2][l] + (i == 3 ? all[3][l] : 0);
                        }
                    }
                }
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
            header(&b->head[(pic < b->pics ? pic : b->pics) * 8 + (shine || (how->light && t->kind < 4) ? 3 : how->pass ? how->pass & 1 ? 6 : 7 : how->glow && t->kind == 2 ? 5 : t->kind)]);
            /* corners as they are needed: batches of a block have their own, one after the other */
            const uint16_t *i = &b->index[t->first], *ie = i + t->count;
            const Corner *v = &b->corner[k->corner];
            uint32_t round = round_ += 8;               /* a corner of this batch: its number, and the round */
            const Point *a = NULL, *a2 = NULL;
            const float (*bone)[12] = how->bone, *much = how->much, *tint = how->tint, alpha = how->alpha, scale = k->scale, g = .5f / 127 / (w ? how->grow : 1);
            const LampRec *lamp = how->lamp; const ExtraRec *own = extra ? &extra[k->corner] : NULL;
            const int kind = t->kind, soft = kind >= 2, light = how->light && kind < 2, pass = how->pass & 1, special = kind == 4 || alpha < 1 || tint || pass || light;
            const float *s1 = shine ? side : sun; const uint32_t mirror = 0xff000000 | (t->much > 255 ? 255 : t->much) * 0x10101;
            int loaded = -1;                            /* the bone in the matrix registers */
            if (bone && made != shine) for (int j = 0; j < m->bones; j++) for (int l = 0; l < 3; l++) {
                const float *f = &bone[j][3 * l];
                seen[j].m[l][3] = f[0] * s1[0] + f[1] * s1[1] + f[2] * s1[2];
                if (shine) seen[j].t[l] = f[0] * high[0] + f[1] * high[1] + f[2] * high[2];
            }
            made = shine;
            if (!special && !much && !how->pass && closer == 1) {     /* most of what there is: nothing to ask at each corner */
                const uint16_t *span = &b->span[2 * (t - b->batch)]; const int16_t *f = (const int16_t *)i, *fe = (const int16_t *)ie;
                if (old && (s == 1 || front)) { if (shine) send_mirror(old, f, fe, mirror); else send_skin(old, f, fe, uv, du, dv); corners += t->count; continue; }
                if (old) { send_near(old, f, fe, shine ? NULL : uv, du, dv, mirror); continue; }
                if (!bone && span[1] <= 4096) {
                    const Corner *c = v + span[0]; const Kept *k0 = flat - span[0];
                    if (shine) mirror_(flat, c, span[1], mirror, own + span[0], side, high, g);
                    else if (own && lamp) lit_(flat, c, span[1], du, dv, soft, own + span[0], sun, lamp);
                    else flat_(flat, c, span[1], du, dv, soft);
                    if (s == 1) { send_all(k0, f, fe); corners += t->count; } else send_near(k0, f, fe, NULL, 0, 0, 0);
                    continue;
                }
            }
            const uint16_t *span = &b->span[2 * (t - b->batch)];
            if (!much && (old ? front || s == 1 : !bone && s == 1) && span[1] <= 4096) {      /* clear, painted or a hair nearer: the same, then once more over the colours */
                if (old) { const Kept *o = old + span[0]; const float *q = uv + 2 * span[0]; for (int j = 0; j < span[1]; j++) { flat[j] = o[j]; if (shine) flat[j].c = mirror; else { flat[j].u = q[2 * j] + du; flat[j].v = q[2 * j + 1] + dv; } } }
                else if (shine) mirror_(flat, v + span[0], span[1], mirror, own + span[0], side, high, g);
                else if (own && lamp) lit_(flat, v + span[0], span[1], du, dv, soft, own + span[0], sun, lamp);
                else flat_(flat, v + span[0], span[1], du, dv, soft);
                const float l[3] = { (kind == 4 ? alpha : 1) * (tint ? tint[0] : 1), (kind == 4 ? alpha : 1) * (tint ? tint[1] : 1), (kind == 4 ? alpha : 1) * (tint ? tint[2] : 1) }; int paints = tint || (kind == 4 && alpha != 1), fades = kind != 4 && alpha < 1;
                for (int j = 0; j < span[1]; j++) {
                    uint32_t c = flat[j].c;
                    if (light) c |= 0xff000000;
                    if (paints) c = bright(c, l, 255);
                    if (fades) c = (c & 0xffffff) | (uint32_t)((c >> 24) * alpha) << 24;
                    flat[j].c = pass ? 0xffffffff : c; flat[j].w *= closer;
                }
                send_all(flat - span[0], (const int16_t *)i, (const int16_t *)ie); corners += t->count; continue;
            }
            for (; i < ie; i++) {
                int n = *i & 0x7fff;
                Point *p = &point[n & 4095]; uint32_t tag = round + (n >> 12);
                if (p->tag != tag) {
                    p->tag = tag;
                    const Corner *c = &v[n];
                    const ExtraRec *x = own ? &own[n] : NULL;
                    float q0 = c->x, q1 = c->y, q2 = c->z, f = 0, f2 = 0;
                    if (old) {
                        const Kept *o = &old[n];
                        p->x = o->x; p->y = o->y; p->d = o->d; p->w = o->w; p->x *= o->d; p->y *= o->d;
                        if (shine) { p->u = o->u; p->v = o->v; p->c = mirror; } else { p->u = c->u * (1 / 1024.f) + du; p->v = c->v * (1 / 1024.f) + dv; p->c = light ? o->c | 0xff000000 : o->c; }
                        goto kept_;
                    }
                    if (much) for (int j = 0; j < m->shapes; j++) if (much[j] != 0) {
                        const int16_t *o = b->shape + 3 * (m->shape + (uint32_t)j * k->corners + n);
                        q0 += o[0] * much[j]; q1 += o[1] * much[j]; q2 += o[2] * much[j];
                    }
                    if (bone && x) {
                        float px = 0, py = 0, pd = 0, n0 = x->n[0], n1 = x->n[1], n2 = x->n[2];
                        q0 = q0 * scale + k->x; q1 = q1 * scale + k->y; q2 = q2 * scale + k->z;
                        for (int j = 0; j < 4; j++) if (x->much[j]) {
                            const Seen *o = &seen[x->bone[j]];
                            if (loaded != x->bone[j]) mat_load(&seen[loaded = x->bone[j]].m);
                            register float a0 __asm__("fr0") = q0, a1 __asm__("fr1") = q1, a2_ __asm__("fr2") = q2, a3 __asm__("fr3") = 1;
                            register float b0 __asm__("fr4") = n0, b1 __asm__("fr5") = n1, b2 __asm__("fr6") = n2, b3 __asm__("fr7") = 0;
                            __asm__ volatile("ftrv xmtrx,fv0\n\tftrv xmtrx,fv4" : "+f"(a0), "+f"(a1), "+f"(a2_), "+f"(a3), "+f"(b0), "+f"(b1), "+f"(b2), "+f"(b3));
                            if (x->much[j] == 255) { px = a0; py = a1; pd = a2_; f = b3; if (shine) f2 = n0 * o->t[0] + n1 * o->t[1] + n2 * o->t[2]; break; }
                            float h = x->much[j] * (1 / 255.f);
                            px += h * a0; py += h * a1; pd += h * a2_; f += h * b3;
                            if (shine) f2 += h * (n0 * o->t[0] + n1 * o->t[1] + n2 * o->t[2]);
                        }
                        p->x = px; p->y = py; p->d = pd; p->w = 1 / pd;
                    } else {
                        turn(p, q0, q1, q2);
                        if (x) { f = x->n[0] * s1[0] + x->n[1] * s1[1] + x->n[2] * s1[2]; if (shine) f2 = x->n[0] * high[0] + x->n[1] * high[1] + x->n[2] * high[2]; }
                    }
                    if (shine) { p->u = .5f + g * f; p->v = .5f - g * f2; p->c = mirror; }      /* what it mirrors: where the normal looks to, seen from the eye */
                    else {
                        p->u = c->u * (1 / 1024.f) + du; p->v = c->v * (1 / 1024.f) + dv; p->c = colour(c->c, soft);
                        if (light) p->c |= 0xff000000;
                        if (x && x->light && lamp) {
                            float l[3];
                            if (f < 0) f = 0;
                            for (int j = 0; j < 3; j++) l[j] = lamp->around[j] + lamp->sun[j] * f;
                            p->c = bright(p->c, l, x->light);
                        }
                    }
                    kept_:
                    if (special) {
                        if (kind == 4) p->c = bright(p->c, (float[3]){ alpha, alpha, alpha }, 255);
                        else if (alpha < 1) p->c = (p->c & 0xffffff) | (uint32_t)((p->c >> 24) * alpha) << 24;
                        if (tint) p->c = bright(p->c, tint, 255);
                        if (pass) p->c = 0xffffffff;
                    }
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

/* takes a shadow away from the ground, as the game does. The console cannot do that in one go: it turns the colours round, adds the shadow, and turns them round again */
static void draw_shade(const Bank *b, const MeshRec *m, const float *at, float dark, const float *much) {
    How how = { at, sqrtf(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]), NULL, NULL, NULL, 1, dark, 1, much, 0, 0, 0 };
    if (corners + 24 > most) return;                    /* all three or none */
    if (dark > 0) for (how.pass = 1; how.pass < 4; how.pass++) { closer = 1 + 1.5e-5f * how.pass; draw_mesh(b, m, 2, &how); }
    closer = 1;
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

static float whole_[BONES][12];                         /* where the bones are after pose() */

/* the matrices of the bones at a time, from the model at rest to where it is then */
static void pose(const Bank *b, const MeshRec *mesh, const MotionRec *m, float t, float (*out)[12]) {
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

/* the bone with this number after pose() of the same model, and its place in the level */
static int bone_whole(const Bank *b, const MeshRec *mesh, uint32_t number, float *out) {
    for (int i = 0; i < mesh->bones; i++) if (b->bone[mesh->bone + i].number == number) { memcpy(out, whole_[i], 48); return 1; }
    return 0;
}

static int bone_at(const Bank *b, const MeshRec *mesh, uint32_t number, const float *m, float *p) {
    float w[12], o[12];
    if (!bone_whole(b, mesh, number, w)) return 0;
    mix(o, w, m); memcpy(p, o + 9, 12);
    return 1;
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

static void rainbow(float t, float *c);
/* ------------------------------------------------------------------ pawns: what they do is as in the game, their speeds are in of_game (values.h), the times are our own; without a player the eye takes that place.
   All of it goes in ticks of 1/60 s; turns: 65536 is once around */
enum { STAND, WAKE, HOME, AIM, RUSH, WATCH, SHOOT, PICK, FACE, STROLL, HIDDEN, COMING, RISE, SEARCH };
enum { M_UP, M_WALK, M_RUN, M_SEARCH, M_AT, M_ATRUN, M_CANNON };

static float chance(void) {                             /* 0 to 1 */
    static uint32_t x = 1; x = x * 1103515245 + 12345; return (x >> 16 & 32767) * (1 / 32768.f);
}

static float about(float a, float b) { return sqrtf(a * a + b * b); }
static float fsin_of(int a) { return fsin((a & 65535) * (2 * F_PI / 65536)); }
static float fcos_of(int a) { return fcos((a & 65535) * (2 * F_PI / 65536)); }

/* the ground at a place; 0: it does not go there */
static int ground_at(const WalkRec *r, float x, float z, float *y) {
    const int16_t *h = live.high + r->first; int n = r->side, half = n / 2;
    float u = (x - r->p[0]) / r->step + half, v = (z - r->p[2]) / r->step + half;
    u = fminf(fmaxf(u, 0), n - 1); v = fminf(fmaxf(v, 0), n - 1);
    int middle = h[(int)(v + .5f) * n + (int)(u + .5f)], i = u, k = v, i2 = i + 1 < n ? i + 1 : i, k2 = k + 1 < n ? k + 1 : k;
    if (middle == -32768) return 0;
    float q[4] = { h[k * n + i], h[k * n + i2], h[k2 * n + i], h[k2 * n + i2] };
    for (int j = 0; j < 4; j++) if (q[j] == -32768) q[j] = middle;
    u -= i; v -= k;
    *y = r->p[1] + ((q[0] * (1 - u) + q[1] * u) * (1 - v) + (q[2] * (1 - u) + q[3] * u) * v) * .125f;
    return 1;
}

static void muzzle(const ThingRec *t, const WalkRec *r, const Walk *w);

static void begin(const WalkRec *r, Walk *w, int state) {
    static const int8_t motion[] = { M_UP, M_UP, M_WALK, M_WALK, M_RUN, M_SEARCH, M_CANNON, M_WALK, M_WALK, M_WALK, M_UP, M_UP, M_UP, M_SEARCH };
    int m = state == RUSH && r->arm == 1 ? M_AT : motion[state];
    if (m != w->motion || state == WAKE || state == RISE || state == SHOOT) { w->motion = m; w->at = 0; }
    w->state = state; w->ticks = 0;
    if (state == AIM) { w->to[0] = who[0]; w->to[1] = who[2]; }
}

/* turns it to where it wants to go; 1: it looks there */
static int face(Walk *w) {
    int a = (int)(atan2f(w->to[0] - w->p[0], w->to[1] - w->p[2]) * (32768 / F_PI)), d = (int16_t)(a - w->a);
    w->a = abs(d) <= of_game.pawn_turn ? a : w->a + (int)(d < 0 ? -of_game.pawn_turn : of_game.pawn_turn);
    return abs(d) < of_game.pawn_look;
}

static int unseen;                                      /* the team is not to be seen for them */
static void walk(const ThingRec *t, const WalkRec *r, Walk *w, Jet *come) {
    static const float fast[] = { 1, 1, .85f, .55f, .65f, 1, 1 };
    float want = 0;
    int sees = !unseen && about(who[0] - r->p[0] - r->sx, who[2] - r->p[2] - r->sz) < r->scope, then = -1, edge_ = -1;
    w->ticks++;
    if (w->state != STAND && w->state != HIDDEN && w->state != COMING) w->at += fast[w->motion] * (w->state == RISE ? 2 : 1) / 60;
    float length = r->motion[w->motion] ? extra_bank.motion[r->motion[w->motion] - 1].length : 0;
    switch (w->state) {
    case STAND: if (sees) then = WAKE; break;
    case WAKE: case RISE: if (w->at >= length) then = HOME; break;
    case HOME:
        if (sees) { then = AIM; break; }
        w->to[0] = r->p[0]; w->to[1] = r->p[2];
        if (about(w->to[0] - w->p[0], w->to[1] - w->p[2]) < 2) { if (w->speed <= 0) w->at = 0; } else if (face(w)) want = of_game.pawn_run;
        break;
    case AIM: if (face(w)) then = r->arm == 2 ? SHOOT : RUSH; break;
    case RUSH: case STROLL:
        edge_ = w->state == RUSH ? WATCH : PICK;
        if (about(w->to[0] - w->p[0], w->to[1] - w->p[2]) < 2) then = PICK; else want = w->state == RUSH ? of_game.pawn_run : of_game.pawn_stroll;
        if (w->motion == M_AT && w->at >= length) { w->motion = M_ATRUN; w->at = 0; }
        break;
    case WATCH:
        if (!sees) { then = PICK; break; }
        w->to[0] = who[0]; w->to[1] = who[2];
        if (about(who[0] - r->p[0], who[2] - r->p[2]) < r->range) then = AIM; else face(w);
        break;
    case SHOOT:
        if (w->ticks == (int)r->wait + 1) muzzle(t, r, w);
        if (w->ticks > (int)r->wait + 80) then = PICK;           /* it gathers first */
        break;
    case PICK:
        if (sees) then = AIM;
        else {
            float far = r->range * chance(); int a = 65536 * chance();
            w->to[0] = r->p[0] + far * fsin_of(a); w->to[1] = r->p[2] + far * fcos_of(a);
            then = FACE;
        }
        break;
    case FACE: if (face(w)) then = STROLL; break;
    case HIDDEN: if (sees) { then = COMING; if (r->come) { come->b = &extra_bank; come->s = &live.spray[r->come - 1]; memcpy(come->p, r->p, 12); come->left = come->s->times; come->wait = 0; come->on = 1; } } break;
    case COMING: if (w->ticks > 55) then = RISE; break;
    }
    w->speed = w->speed < want ? fminf(w->speed + of_game.pawn_faster, want) : fmaxf(w->speed - 2 * of_game.pawn_faster, want);
    if (w->speed > 0) {
        float x = w->p[0] + w->speed * fsin_of(w->a), z = w->p[2] + w->speed * fcos_of(w->a), far = about(x - r->p[0], z - r->p[2]);
        if (far > r->range) { x = r->p[0] + (x - r->p[0]) * r->range / far; z = r->p[2] + (z - r->p[2]) * r->range / far; if (edge_ >= 0) then = edge_; }
        if (ground_at(r, x, z, &w->p[1])) { w->p[0] = x; w->p[2] = z; }
        else { w->speed = 0; if (edge_ >= 0) then = PICK; }
    }
    if (then >= 0) begin(r, w, then);
}

static void rest(const WalkRec *r, Walk *w) {
    static const uint8_t first[] = { STAND, PICK, STAND, STAND, HIDDEN, STAND, SEARCH };
    memset(w, 0, sizeof *w);
    memcpy(w->p, r->p, 12); w->a = r->turn; w->motion = -1;
    ground_at(r, r->p[0], r->p[2], &w->p[1]);
    begin(r, w, first[r->start > 6 ? 0 : r->start]);
}

/* ------------------------------------------------------------------ sparks */
enum { RADIAL = 2, SPREAD = 4, FRACTION = 16, STAY = 32, LIFE = 64, FADE = 128, MIRROR = 256, SIDES = 1024, UPDOWN = 2048, LOOP = 4096, ANY = 8192 };

static void shoot(int number, Jet *j) {
    const SprayRec *s = j->s; int n = s->many + s->more * chance();
    float part = n ? 65536.f / n : 0, a = s->flags & SPREAD ? part * chance() : 0;
    for (; n > 0 && sparks < (int)(sizeof spark / sizeof *spark) && (!s->most || j->alive < s->most); n--, a += part) {
        Spark *q = &spark[sparks++]; float along = fsin_of(a), across = fcos_of(a), v[3];
        j->alive++; q->jet = number;
        for (int i = 0; i < 3; i++) v[i] = s->speed[i] + s->faster[i] * chance();
        if (s->form == 3) {                             /* a ball: to its middle */
            float far = s->box[1] + (s->box[0] - s->box[1]) * chance(); int b = 65536 * chance(), c = 65536 * chance();
            float to[3] = { -fsin_of(b), fsin_of(c) * fcos_of(b), fcos_of(c) * fcos_of(b) };
            for (int i = 0; i < 3; i++) { q->p[i] = to[i] * far; q->v[i] = -to[i] * v[0]; }
        } else {
            if (s->form == 1) { float far = s->box[0] + s->box[1] * chance(); q->p[0] = far * along; q->p[1] = s->box[2] * chance(); q->p[2] = far * across; }
            else for (int i = 0; i < 3; i++) q->p[i] = (.5f - chance()) * s->box[i];
            if (s->flags & RADIAL) { q->v[0] = v[0] * along + v[2] * across; q->v[1] = v[1]; q->v[2] = v[0] * across - v[2] * along; }
            else {
                memcpy(q->v, v, 12);
                if (s->flags & SIDES) { if (chance() > .5f) q->v[0] = -v[0]; if (chance() > .5f) q->v[2] = -v[2]; }
                if (s->flags & UPDOWN && chance() < .5f) q->v[1] = -v[1];
            }
        }
        if (j->turn != 0) {
            float e = fcos(j->turn), g = fsin(j->turn);
            for (float *f = q->p; f; f = f == q->p ? q->v : NULL) { float x = f[0], z = f[2]; f[0] = x * e + z * g; f[2] = z * e - x * g; }
        }
        for (int i = 0; i < 3; i++) q->p[i] += j->p[i];
        q->size = s->size[0] + s->size[1] * chance(); q->grow = s->size[2] + s->size[3] * chance();
        q->roll = s->roll[0] + s->roll[1] * chance(); q->spin = s->roll[2] + s->roll[3] * chance();
        if (s->flags & MIRROR && chance() > .5f) { q->roll = -q->roll; q->spin = -q->spin; }
        q->pic = s->first + (s->flags & (LOOP | ANY) ? (s->last + 1 - s->first) * chance() : s->flags & FRACTION ? chance() : 0);
        q->step = s->step[0] + s->step[1] * chance();
        memcpy(q->c, s->colour, 16);
        q->life = s->flags & LIFE && (s->life || s->longer) ? s->life + (int)(s->longer * chance()) : -1;
    }
}

/* 0: it is gone */
static int fly(Spark *q, const SprayRec *s) {
    if (q->life >= 0 && !q->life--) return 0;
    q->roll += q->spin; q->size += q->grow; q->pic += q->step;
    if (q->size < 0) return 0;
    for (int i = 0; i < 3; i++) { q->p[i] += q->v[i]; q->v[i] *= s->keep; }
    q->v[1] += s->fall;
    for (int i = 0; i < 4; i++) q->c[i] = fminf(fmaxf(q->c[i] + s->change[i], 0), 255);
    if (s->flags & FADE && q->c[3] <= 0) return 0;
    if (q->pic >= s->last + 1) { if (s->flags & LOOP) q->pic = s->first; else if (s->flags & STAY) q->pic = s->last; else return s->first == s->last && q->step == 0; }
    return 1;
}

/* a square that looks at the eye */
static void dot(const float *p, float size, float roll, int cell, int side, uint32_t c) {
    float x = fcos_of(roll) * size * .5f, y = fsin_of(roll) * size * .5f, one = 1.f / side, in = one * .03f, u = cell % side * one, v = cell / side % side * one;
    Point q[4];
    for (int i = 0; i < 4; i++) {
        float a = i & 1 ? 1 : -1, b = i & 2 ? -1 : 1, r = a * x - b * y, t = a * y + b * x;
        turn(&q[i], p[0] + right[0] * r + up[0] * t, p[1] + right[1] * r + up[1] * t, p[2] + right[2] * r + up[2] * t);
        if (q[i].d < NEARZ) return;
        q[i].u = i & 1 ? u + one - in : u + in; q[i].v = i & 2 ? v + one - in : v + in; q[i].c = c;
    }
    for (int i = 0; i < 4; i++) put(&q[i], i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX);
}

static const pvr_poly_hdr_t *head_in(const Bank *b, int model, int kind) {
    const BatchRec *t = &b->batch[b->block[b->mesh[model].first].batch];
    return &b->head[(t->pic < b->pics ? t->pic : b->pics) * 8 + (kind ? kind : t->kind)];
}

static uint32_t packed(const float *c, float much, float alpha) {
    uint32_t out = (uint32_t)alpha << 24;
    for (int i = 0; i < 3; i++) out |= (uint32_t)fminf(c[i] * much, 255) << (16 - 8 * i);
    return out;
}

static void draw_sparks(void) {
    const SprayRec *was = NULL;
    mat_load(&view);
    for (int i = 0; i < sparks && corners < MOST; i++) {
        const Spark *q = &spark[i]; const SprayRec *s = live.jet[q->jet].s;
        if (!inside(q->p, q->size)) continue;
        if (s != was) header(head_in(live.jet[q->jet].b, s->model, 0));
        was = s;
        float p[3]; for (int k = 0; k < 3; k++) p[k] = q->p[k] - ahead[k] * q->size * .4f;         /* a little nearer: else the ground cuts them */
        dot(p, q->size, q->roll + 16384, q->pic, s->side, packed(q->c, 1, q->c[3]));
    }
    for (uint32_t i = 0; i < live.springs; i++) {       /* the dots around a hint */
        const SpringRec *r = &live.spring[i];
        if (r->way != 1 || !live.jet[i].on || !inside(r->p, 10)) continue;
        for (int layer = 0; layer < 2; layer++) {
            header(head_in(&extra_bank, r->spray, layer ? 3 : 4));  /* the first makes it dark there */
            for (int k = 0; k < 12; k++) {
                int a = (int16_t)(k * 65536 / 12 + ticks * 256); float c[3], x = -7 * fsin_of(a + 8192), y = 7 * fcos_of(a + 8192);
                float p[3] = { r->p[0] + x * fcos_of(r->turn), r->p[1] + y, r->p[2] - x * fsin_of(r->turn) };
                if (layer) for (int j = 0; j < 3; j++) p[j] += (eye[j] - p[j]) * .01f;   /* before the dark ones: the console sorts by depth */
                rainbow((a & 65535) / 65536.f, c);
                dot(p, ((32768 - abs(a)) / 16384.f + 2) * (layer ? 1 : .9f), 0, 0, 1, packed(c, (192 + 64 * fsin_of(ticks * 512 + 3 * a)) * (layer ? 1.5f : 6), 255));
            }
        }
    }
}

#include "hints.h"
#include "play.h"

static void rainbow(float t, float *c) {                /* the colour at t of a round, 0 to 1, from the table of the game */
    int k = rules.colours ? rules.colour[(uint32_t)((t - floorf(t)) * rules.colours) % rules.colours] : 0x7fff;
    for (int j = 0; j < 3; j++) c[j] = (k >> 5 * j & 31) * (1 / 31.f);
}

/* everything that goes on by itself, n ticks of it */
static void go_on(int n, uint32_t held, uint32_t hit, float jx, float jy) {
    unseen = team.on && team.veil;
    int stands = team.on && (team.blast || team.still);                 /* all wait for the attack of the whole team */
    if (team.on) for (int j = 0; j < n && team.on; j++) { play(held, j ? 0 : hit, jx, jy); if (team.won) break; }
    for (uint32_t i = 0; i < things.count; i++) {       /* those far away begin anew */
        const ThingRec *t = &things.r[i];
        if (!t->parts || things.since[t->first] == GONE) continue;
        float d[3] = { t->p[0] - who[0], t->p[1] - who[1], t->p[2] - who[2] }, reach = t->reach + 200, far = dot3(d, d);
        if (things.part[t->first].way != PAWN) {        /* a searcher with a cannon: it waits, shoots, and all of that again; a shot needs 45 ticks to gather */
            float sees = short_in(t, 4);
            if (t->list == 0x15 && !t->kind && t->data[3] == 2 && !stands && !team.veil && !(harm && harm[i].stun) && d[0] * d[0] + d[2] * d[2] < sees * sees) for (int j = 0; j < n; j++) if ((ticks + j + i * 37) % (uint32_t)fmaxf(short_in(t, 8) + short_in(t, 10) + 1, 46) == 0) {
                float p[3] = { t->p[0], t->p[1] + 4, t->p[2] }, to[3] = { who[0], who[1] + (team.on ? 5 : 0), who[2] };
                fire(p, to, fminf(fmaxf(number_in(t, 0x18), .5f), 8), 0);
            }
            continue;
        }
        if (stands) continue;
        uint32_t k = things.part[t->first].n[5]; Walk *w = &live.w[k];
        if (far > reach * reach) { w->ticks = -1; continue; }
        if (w->ticks < 0 || !w->p[0]) rest(&live.r[k], w);
        if (harm && harm[i].stun) { w->speed = 0; continue; }
        for (int j = n; j > 0; j--) walk(t, &live.r[k], w, &live.jet[live.springs + k]);
    }
    for (uint32_t i = 0; i < live.springs; i++) {
        const SpringRec *r = &live.spring[i]; const ThingRec *t = &things.r[r->thing]; Jet *j = &live.jet[i];
        float d[3] = { t->p[0] - eye[0], t->p[1] - eye[1], t->p[2] - eye[2] }, reach = t->reach + 200;
        int on = dot3(d, d) < reach * reach;
        if (on && !j->on && !r->way) { j->b = &extra_bank; j->s = &live.spray[r->spray]; memcpy(j->p, r->p, 12); j->left = j->s->times; j->wait = 0; }
        j->on = on;
    }
    for (int j = n; j > 0; j--) {
        ticks++;
        shots(); scattered(); if (!stands) { recover(1); boss_tick(); }
        for (int i = 0; i < sparks;) {
            Jet *k = &live.jet[spark[i].jet];
            if (k->on && fly(&spark[i], k->s)) i++; else { k->alive--; spark[i] = spark[--sparks]; }
        }
        for (uint32_t i = 0; i < live.springs + live.count + JETS; i++) {
            Jet *k = &live.jet[i];
            if (k->once && k->on && !k->left && k->alive <= 0) k->on = 0;
            if (!k->on || !k->s || !k->left) continue;
            if (k->wait-- > 0) continue;
            k->wait = k->s->wait;
            shoot(i, k);
            if (k->left != 255 || k->once) k->left--;
        }
    }
}

/* 0: not to be seen now */
static int placed(const PartRec *p, float *since, float *out, How *how, float *own) {
    float a[12], b[12], c[12], t = now_; const float *n = p->n;
    if (*since == GONE) return 0;
    memcpy(out, p->m, sizeof p->m);
    *own = t * p->speed;
    switch (p->way) {
    case TURN: about_y(a, fmodf(n[0] * t, 360), 0, 0, 0); mix(out, a, p->m); break;
    case RING: about_y(a, 7 * 1024 / (2 * F_PI) * (1 - fcos(2 * F_PI * fmodf(t * 60 / 1024, 1))), 0, 0, 0); mix(out, a, p->m); break;
    case HOVER: out[10] += n[0] * fsin(2 * F_PI * fmodf(t / n[1], 1)); break;
    case RUIN: {
        float d[3] = { who[0] - n[2], who[1] - n[3], who[2] - n[4] }; int in = n[5] > 0 && dot3(d, d) < n[5] * n[5];
        if (n[5] < 0) { int box = -n[5]; in = fabsf(d[0]) < 4 * (box & 255) && fabsf(d[1]) < 4 * (box >> 8 & 255) && fabsf(d[2]) < 4 * (box >> 16); }
        if (*since < 0 && in) *since = t;
        float k = *since < 0 ? 0 : (t - *since) * 60, y;        /* in ticks */
        if (n[0] > 0) y = fmaxf(n[0] - .025f * k * k, 0);       /* sinks faster and faster */
        else {                                          /* rises: faster for 15 ticks, then slower down to 1.5 a tick */
            float first = fminf(k, 15), v = 15 * n[1], rest = k - first, slow = v > 1.5f ? logf(1.5f / v) / logf(.94f) : 0, s = fminf(rest, slow);
            y = fminf(n[0] + n[1] * first * first / 2 + v * (powf(.94f, s) - 1) / logf(.94f) + 1.5f * (rest - s), 0);
        }
        out[10] += y;
        break; }
    case PULSE: case RAINBOW: {
        static float c[3];
        float k = n[0] + (n[2] > 0 ? n[1] * fsin(2 * F_PI * fmodf(t / n[2], 1)) : 0);
        if (p->way == PULSE) c[0] = c[1] = c[2] = k; else { rainbow(t / 6, c); if (n[0] > 0) { how->alpha = k; how->glow = 1; } }
        how->tint = c;
        break; }
    case SPIN: {
        float s = fsin(fmodf(n[0] * t, 360) * (F_PI / 180)), k = fcos(fmodf(n[0] * t, 360) * (F_PI / 180)), z[12] = { k, s, 0, -s, k, 0, 0, 0, 1, 0, 0, 0 };
        about_y(b, fmodf(n[1] * t, 360), 0, 0, 0);
        mix(c, z, b); mix(out, c, p->m);
        break; }
    case PAWN: {
        const Walk *w = &live.w[(int)n[5]]; const float *h = live.r[(int)n[5]].p;
        if (w->ticks < 0 || w->state == HIDDEN || w->state == COMING) return 0;
        if (p->shadow && p->then) {                     /* under a foot: draw_things() has seen where it is */
            const float *f = w->foot[p->then == 1108]; float y;
            if (f[0] == 0 && f[2] == 0) return 0;
            ground_at(&live.r[(int)n[5]], h[0], h[2], &y); out[9] += f[0] - h[0]; out[10] += w->p[1] - y; out[11] += f[2] - h[2];
        } else if (p->shadow) { float y; ground_at(&live.r[(int)n[5]], h[0], h[2], &y); out[9] += w->p[0] - h[0]; out[10] += w->p[1] - y; out[11] += w->p[2] - h[2]; }
        else about_y(out, ((w->a + 32768) & 65535) * (360 / 65536.f), w->p[0], w->p[1], w->p[2]);
        *own = w->at;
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

/* what is to be seen of the things: found once a frame, for all three lists */
typedef struct { float m[12]; How how; const MeshRec *mesh; const MotionRec *q; const PartRec *p; float at, tint[3]; int bones; } Item;
#define ITEMS 420
#define POSED 14
static Item item[ITEMS]; static int items;

static void see_things(void) {
    static float posed_[POSED][BONES][12]; int posed = 0;
    items = 0;
    for (uint32_t i = 0; i < things.count && items < ITEMS; i++) {
        const ThingRec *t = &things.r[i];
        float d[3] = { t->p[0] - eye[0], t->p[1] - eye[1], t->p[2] - eye[2] }, far = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], reach = t->reach + 200;
        if (!t->parts || far > reach * reach) continue;
        for (uint32_t k = t->first; k < t->first + t->parts && items < ITEMS; k++) {
            const PartRec *p = &things.part[k]; Item *o = &item[items]; How how = { o->m, 1, NULL, NULL, &things.lamp[p->light], p->speed, 1, far > 400 * 400, NULL, 0, 0, 0 };
            float *m = o->m, at; int moves = p->way != STILL && p->way != TURN && p->way != RING && p->way != PULSE && p->way != RAINBOW;
            if (things.since[k] == GONE) continue;
            if (!moves && !p->motion && !p->shadow) {   /* it stays where it is: a look at that is enough */
                const MeshRec *e = &extra_bank.mesh[p->model]; const float *w = p->m; float mid[3], big = sqrtf(dot3(w, w)), l = p->way == TURN || p->way == RING ? sqrtf(e->x * e->x + e->z * e->z) : 0;
                for (int x = 0; x < 3; x++) mid[x] = w[9 + x] + e->x * w[x] + e->y * w[3 + x] + e->z * w[6 + x];
                if (!inside(mid, (e->r + 2 * l) * big)) continue;
            }
            if (!placed(p, &things.since[k], m, &how, &at)) continue;
            if (harm && (harm[i].stun || harm[i].low > 0) && !p->shadow) {     /* it lies there, head down if it has a head */
                const Harm *h = &harm[i];
                if (p->way == PAWN) { if (h->stun > 30 || h->deep < 0) { for (int x = 0; x < 6; x++) m[x] = -m[x]; m[10] += 17; } } else m[10] -= h->low;
            }
            if (how.tint) { memcpy(o->tint, how.tint, 12); how.tint = o->tint; }
            float near = far;
            if (p->way == PAWN) { float e[3] = { m[9] - eye[0], m[10] - eye[1], m[11] - eye[2] }; near = e[0] * e[0] + e[1] * e[1] + e[2] * e[2]; how.dull = near > 400 * 400; }
            if (p->way == RING) { float e[3] = { p->m[9] - eye[0], p->m[10] - eye[1], p->m[11] - eye[2] }; near = e[0] * e[0] + e[1] * e[1] + e[2] * e[2]; how.dull = 0; }
            o->p = p; o->q = NULL; o->bones = -1; o->at = 0;
            if (p->shadow) {
                float most_ = p->n[1] * p->n[1];
                how.alpha = p->n[0] * (most_ > 0 ? fminf((most_ - near) * 4.4444e-5f, 1) : 1);
                o->mesh = &extra_bank.mesh[p->model];
                if (how.alpha <= 0 || !inside(m + 9, o->mesh->r * sqrtf(dot3(m, m)) + sqrtf(o->mesh->x * o->mesh->x + o->mesh->y * o->mesh->y + o->mesh->z * o->mesh->z) * sqrtf(dot3(m, m)))) continue;
                o->how = how; items++;
                continue;
            }
            how.grow = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            uint32_t n = near > 150 * 150 ? p->far_ : p->model;
            if (p->row > 1) n = p->model + (uint32_t)(at * 60) % p->row;
            const MeshRec *mesh = &extra_bank.mesh[n];
            int which = p->way == PAWN ? live.r[(int)p->n[5]].motion[live.w[(int)p->n[5]].motion] : p->motion;
            const MotionRec *q = which ? &extra_bank.motion[which - 1] : NULL;
            if (q && p->n[5] > 0 && p->then) {          /* it sleeps until one is near */
                if (things.since[k] < 0 && far < p->n[5] * p->n[5]) things.since[k] = now_;
                at = things.since[k] < 0 ? 0 : now_ - things.since[k];
                if (at >= q->length) { at -= q->length; q = &extra_bank.motion[p->then - 1]; }
            }
            int seen = 0; for (int l = 0; l < 3 && !seen; l++) seen = wanted_(mesh, l, &how, q != NULL);
            if (!seen && p->way != PAWN) continue;      /* a pawn's feet are needed for its shadows */
            if (q && fits(mesh, q)) {
                at = fmodf(at, q->length);
                if (how.alpha < 0) { float f = at / q->length; how.alpha = fminf(fmaxf((.5f - (f > .5f ? 1 - f : f)) * 1.6f + .2f, .2f), 1); }
                if (q->kind) { o->q = q; o->at = at; }
                else if (posed < POSED) { pose(&extra_bank, mesh, q, at, posed_[posed]); how.bone = (const float (*)[12])posed_[posed++]; }
                else { static float spare[BONES][12]; o->q = q; o->at = at; pose(&extra_bank, mesh, q, at, spare); }      /* more of them than usual: each time anew */
                if (p->way == PAWN) for (int j = 0; j < 2; j++) bone_at(&extra_bank, mesh, 1106 + 2 * j, m, live.w[(int)p->n[5]].foot[j]);
            }
            if (!seen) continue;
            o->mesh = mesh; o->how = how; items++;
        }
    }
}

static void draw_things(int list) {
    static float bones[BONES][12], much[SHAPES];
    if (!list) see_things();
    for (int i = 0; i < items; i++) {
        const Item *o = &item[i];
        if (o->p->shadow) { if (list == 2) draw_shade(&extra_bank, o->mesh, o->m, o->how.alpha, o->p->n + 2); continue; }
        if (!o->q) { draw_mesh(&extra_bank, o->mesh, list, &o->how); continue; }
        How how = o->how;
        if (!wanted_(o->mesh, list, &how, 1)) continue;
        if (o->q->kind) { amounts(&extra_bank, o->mesh, o->q, o->at, much); how.much = much; } else { pose(&extra_bank, o->mesh, o->q, o->at, bones); how.bone = (const float (*)[12])bones; }
        passing = 1; draw_mesh(&extra_bank, o->mesh, list, &how); passing = 0;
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

static void song_for(const char *n, int letters);
#include "menu.h"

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
    How how = { NULL, 1, NULL, NULL, &day, 1, 1, 0, NULL, 0, 0, 0 };
    corners = lost = 0;
    pvr_wait_ready();
    pvr_set_bg_color(.18f, .2f, .24f);
    if (one >= 0 && motion >= 0) {
        const MotionRec *q = &bank.motion[motion]; float t = fmodf(now_ - since, q->length);
        if (q->kind) { amounts(&bank, &bank.mesh[one], q, t, much); how.much = much; } else { pose(&bank, &bank.mesh[one], q, t, bones); how.bone = (const float (*)[12])bones; }
    }
    TAKES(6);
    pvr_scene_begin(); frame_++;
    for (int list = 0; list < 3; list++) {
        pvr_list_begin(list == 0 ? PVR_LIST_OP_POLY : list == 1 ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY);
        if (menu.mode == LOGO || menu.mode == TITLE || menu.mode == CHOOSE) ;
        else if (solid_ground && ground.tris) { if (!list) draw_ground(); }
        else if (one >= 0) draw_mesh(&bank, &bank.mesh[one], list, &how);
        else {
            most = MOST - (rules.file ? 9000 : 0);      /* the team and what it hits come last */
            for (uint32_t i = 0; i < bank.meshes; i++) if (visible(&bank.mesh[i])) draw_mesh(&bank, &bank.mesh[i], list, &how);
            TAKES(1); draw_things(list); TAKES(2);
            most = MOST;
            if (rules.file && things.count) { if (team.on) draw_team(list); draw_boss(list); TAKES(3); draw_hits(list); TAKES(4); }
            if (list == 2) { draw_sparks(); if (team.on) { draw_gift(); draw_hint(); draw_bar(); } }
        }
        if (list == 2 && (menu.mode || (team.on && over_.file))) draw_menu();
        if (list == 2 && help && !(team.on && over_.file)) {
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

static void play_song(int n) {                         /* -1: none */
    uint32_t head[8]; char path[40];
    if (playing >= 0) { snd_stream_stop(stream); fs_close(music); music = FILEHND_INVALID; }
    if ((playing = n < songs ? n : -1) < 0) return;
    snprintf(path, sizeof path, "/cd/%s", song[playing]);
    music = fs_open(path, O_RDONLY);
    if (music == FILEHND_INVALID || fs_read(music, head, 32) != 32 || memcmp(head, "SHA2", 4)) stop("not music:", song[playing]);
    left = bytes_ = head[2]; again = head[4]; ended = 0;
    snd_stream_start_adpcm(stream, head[1], head[3] == 2);
    printf("SHV music %s: %lu Hz, %lu channels\n", song[playing], (unsigned long)head[1], (unsigned long)head[3]);
}

/* the music of a level, or of the title; there is none: silence */
static void song_for(const char *n, int letters) {
    int i = 0; while (i < songs && strncmp(song[i], n, letters)) i++;
    if (playing != (i < songs ? i : -1)) play_song(i);
}

#include "film.h"
#include "event.h"

static int is_level(const char *n) { return n[0] == 'S' && n[1] >= '0' && n[1] <= '9' && n[2] >= '0' && n[2] <= '9' && n[3] == '.'; }

/* ------------------------------------------------------------------ */
static int order(const void *a, const void *b) { return strcmp(a, b); }

static void find(void) {
    file_t d = fs_open("/cd", O_RDONLY | O_DIR);
    const dirent_t *e;
    while (d >= 0 && (e = fs_readdir(d))) {
        const char *dot = strrchr(e->name, '.');
        if (!dot || strlen(e->name) > 12) continue;
        if ((e->name[0] | 32) == 'e' && dot - e->name == 5 && e->name[1] >= '0' && e->name[1] <= '9') continue;      /* a scene: see event.h */
        if (dot - e->name >= 4 && (e->name[0] | 32) == 's' && (e->name[3] | 32) == 'o' && !strcasecmp(dot, ".SHM")) continue;     /* comes with its level */
        char *to = !strcasecmp(dot, ".SHM") && names < MOST_NAMES ? name[names++] : !strcasecmp(dot, ".SHA") && strncasecmp(e->name, "BANK", 4) && songs < MOST_SONGS ? song[songs++] : NULL;
        if (to) for (int i = 0; (to[i] = e->name[i] >= 'a' && e->name[i] <= 'z' ? e->name[i] - 32 : e->name[i]); i++);
    }
    if (d >= 0) fs_close(d);
    qsort(name, names, sizeof *name, order); qsort(song, songs, sizeof *song, order);
    if (!names) stop("no models on the disc", "");
    open_values(); open_tale();
    if (!to_choose() && !tale.n[0]) for (int i = 0; i < names && tale.n[0] < 40; i++) if (is_level(name[i])) snprintf(tale.row[0][tale.n[0]++], 8, "%.3s", name[i]);      /* without GAME.TXT: one after the other */
}

static int has_level(const char *n) { for (int i = 0; i < names; i++) if (is_level(name[i]) && !strncmp(name[i], n, 3)) return 1; return 0; }

/* what was loaded for playing goes */
static void put_away(void) { close_boss(); team.on = 0; who = eye; unload(); close_team(); close_screens(&over_); close_screens(&stage_); }

/* the films that come now, then the next level: it is in now; 0: the story is over */
static int go_on_telling(void) {
    int t = tale.team;
    for (; tale.at < tale.n[t]; tale.at++) {
        const char *n = tale.row[t][tale.at];
        if (n[0] == 'E') { put_away(); show_film(n); continue; }
        for (now = 0; now < names && !(is_level(name[now]) && !strncmp(name[now], n, 3)); now++);
        if (now == names) continue;
        tale.now = n; team_no = t & 3;
        return 1;
    }
    now = 0; return 0;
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

static int near_enemy(void) {                           /* what the nearest pawn does */
    float far = 1e9f; int out = -1;
    for (uint32_t i = 0; i < live.count; i++) if (live.w[i].p[0] != 0 && apart(live.w[i].p, who) < far) { far = apart(live.w[i].p, who); out = live.w[i].state * 1000 + (int)fminf(far, 999); }
    return out;
}

/* PLAY.TXT on the disc: "at x y z yaw who" puts the team there, "hold buttons jx jy ticks" presses, "snap name" takes a picture, "say" tells how it stands, "menu n" shows one of menu.h, "go n" does what one of them wants, "level a b c", "win" is the goal, "film name". 0: there is none, or it is over */
static int wanted_go;
static int acted(uint32_t *held, uint32_t *hit, float *jx, float *jy, float *yaw, float *at) {
    static char *p; static uint32_t size, b, was; static int left, none, wait; static float x, y; char n[32]; int k2; float w;
    if (none) return 0;
    if (!p) { if (!(p = load("PLAY.TXT", &size, 0))) { none = 1; return 0; } p[size] = 0; }
    *held = *hit = 0; *jx = *jy = 0;
    if (wait) { wait--; return 1; }
    while (left <= 0) {
        int k = 0;
        if (sscanf(p, " at %f %f %f %f %f%n", at, at + 1, at + 2, yaw, &w, &k) == 5) { p += k; team.on = 0; *hit = CONT_Y; team.who = w; team.safe = 0; return 1; }
        if (sscanf(p, " hold %lx %f %f %d%n", &b, &x, &y, &left, &k) == 4) { p += k; break; }
        if (sscanf(p, " gauge %d%n", &team.gauge, &k) == 1 && k) { p += k; team.drain = 0; continue; }
        if (sscanf(p, " menu %d%n", &k2, &k) == 1 && k) { p += k; set_menu(k2); continue; }
        if (sscanf(p, " go %d%n", &k2, &k) == 1 && k) { p += k; wanted_go = k2; wait = 2; return 1; }
        int told = sscanf(p, " tell %d%n", &k2, &k) == 1 && k;                     /* with the scenes in it */
        if (told || (sscanf(p, " team %d%n", &k2, &k) == 1 && k)) { p += k; tale.team = k2; tale.single = !told; for (tale.at = 0; tale.at < tale.n[k2] && tale.row[k2][tale.at][0] != 'S'; tale.at++); wanted_go = BEGIN_LEVEL; wait = 2; return 1; }      /* its first level */
        if (!strncmp(p + strspn(p, " \n"), "win", 3)) { p += strspn(p, " \n") + 3; team.won = 1; continue; }
        if (sscanf(p, " boss %d%n", &k2, &k) == 1 && k) { p += k; const Body *f = &team.b[team.who]; team.run = 0; memcpy(team.begin, f->p, 12); memcpy(team.begin_look, f->look, 12); memcpy(team.back, f->p, 12); memcpy(team.back_look, f->look, 12); team.rings = 50; team.safe = 30000; open_boss(k2); begin_boss(); continue; }
        if (sscanf(p, " scene %7s%n", n, &k) == 1 && k) { p += k; act(n); return 1; }
        if (sscanf(p, " film %7s%n", n, &k) == 1 && k) { p += k; put_away(); show_film(n); printf("[QUIT]\n"); thd_sleep(3000); none = 1; return 0; }
        if (sscanf(p, " level %d %d %d%n", &team.level[0], &team.level[1], &team.level[2], &k) == 3 && k) { p += k; continue; }
        if (sscanf(p, " snap %31s%n", n, &k) == 1) { p += k; printf("[SHOT] %s\n", n); thd_sleep(500); wait = 0; continue; }
        if (!strncmp(p + strspn(p, " \n"), "say", 3)) {
            const Body *f = &team.b[team.who]; int shots_ = 0; for (int i = 0; i < 32; i++) shots_ += shot[i].state != 0;
            p += strspn(p, " \n") + 3; printf("SHV team at %d %d %d, state %d, act %d, ground %d, speed %d/100, rings %d, hits %d, shots %d, sparks %d, enemy %d\n", (int)f->p[0], (int)f->p[1], (int)f->p[2], f->state, f->act,
                                              f->ground, (int)(100 * sqrtf(dot3(f->v, f->v))), team.rings, team.hits, shots_, sparks, near_enemy());
            if (boss.there) printf("SHV boss %d, tick %d, over %d, %d of %d left, at %d %d %d, ground %d; rival at %d %d %d, state %d\n", boss.kind, boss.ticks, boss.over, boss.mark[0].hp, boss.mark[0].most, (int)boss.p[0], (int)boss.p[1], (int)boss.p[2], (int)boss.high, (int)boss.rival[0].b.p[0], (int)boss.rival[0].b.p[1], (int)boss.rival[0].b.p[2], boss.rival[0].b.state);
            printf("SHV camera %d, mode %d, %d ticks in it, %d/100 free, %d %d %d from the team; score %d, team %d, lives %d, way %d, checkpoint %d\n", cam.now ? (int)(cam.now - lead_.cam) : -1, cam.now ? cam.now->mode : 0, cam.ramp,
                   (int)(100 * ray(cam.at, cam.eye, NULL)), (int)(cam.eye[0] - f->p[0]), (int)(cam.eye[1] - f->p[1]), (int)(cam.eye[2] - f->p[2]), team.score, team.gauge, team.lives, team.way, team.check);
            continue;
        }
        printf("[QUIT]\n"); thd_sleep(3000); none = 1; return 0;
    }
    *held = b; *hit = b & ~was; was = b; *jx = x; *jy = -y; left -= 2;
    if (left <= 0) was = 0;
    return 1;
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
    int first = 0, begins = 0, back_to = 0; while (first < names && !is_level(name[first])) first++;
    file_t f = fs_open("/cd/TITLE.SHD", O_RDONLY); title_there = f >= 0 && first < names; if (f >= 0) fs_close(f);
#ifndef TOUR
    if (title_there) { open_screens(&title_, "TITLE.SHD"); if (title_.file) { set_menu(scene_of(&title_, "LOGO") >= 0 ? LOGO : TITLE); fresh = 0; song_for("TITLE", 5); } }
#endif
    for (;;) {
        if (fresh) {
            open_file(name[now]); fresh = 0; one = 0; solid_ground = 0; yaw = 3.6f; pitch = -.2f; far = 2.1f; place = 0;
            level = ground.tris != 0 || seen_.count; motion = -1;
            near_ = level ? 8 : .5f;
            if (level) { if (!first_row(at, to)) stand(0, 24, at, to); yaw = atan2f(to[0] - at[0], to[2] - at[2]); }
            if (begins && level && rules.file && things.count) {
                const int *w = begins_at(name[now]);
                if (w) { for (int i = 0; i < 3; i++) at[i] = w[i]; yaw = w[3] * (F_PI / 32768); }
                start_team(at, yaw, w && w[4] == 1 ? w[5] : 0);
                set_menu(CARD); char n[8]; snprintf(n, sizeof n, "STG%.2s", name[now] + 1); song_for(n, 5);
            }
            begins = 0; before = timer_ms_gettime64();
        }
        uint32_t held = 0; float jx = 0, jy = 0, lift = 0;
        maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
        cont_state_t *s = d ? (cont_state_t *)maple_dev_status(d) : NULL;
        if (s) {
            held = s->buttons; lift = (s->rtrig - s->ltrig) / 255.f;
            jx = abs(s->joyx) > 12 ? s->joyx / 128.f : 0; jy = abs(s->joyy) > 12 ? s->joyy / 128.f : 0;
        }
        if (s && s->ltrig > 128 && s->rtrig > 128) { held |= CONT_Z; lift = 0; }
        uint32_t hit = held & ~was; was = held;
        if (hit) printf("SHV pressed %s%s%s%s%s%s%s%s%s\n", hit & CONT_A ? "A " : "", hit & CONT_B ? "B " : "", hit & CONT_X ? "X " : "", hit & CONT_Y ? "Y " : "", hit & CONT_START ? "START " : "",
                        hit & CONT_DPAD_UP ? "UP " : "", hit & CONT_DPAD_DOWN ? "DOWN " : "", hit & CONT_DPAD_LEFT ? "LEFT " : "", hit & CONT_DPAD_RIGHT ? "RIGHT " : "");
        uint64_t t = timer_ms_gettime64(); float dt = fminf((t - before) / 1000.f, .1f); before = t;
#ifndef TOUR
        if (!stands_still()) now_ += dt;
#endif
        if (!team.on) { yaw -= jx * 2 * dt; pitch = fminf(fmaxf(pitch - jy * 1.5f * dt, -1.45f), 1.45f); }
#ifdef TOUR
        if (((level && rules.file) || menu.mode) && acted(&held, &hit, &jx, &jy, &yaw, at)) { help = 2; dt = 1 / 30.f; now_ += dt; } else now_ += dt;
#endif
        int go = menu.mode ? run_menu(dt, &held, &hit, jy) : GO_ON;
#ifdef TOUR
        if (wanted_go) { go = wanted_go; wanted_go = 0; }
#endif
        int again_ = go == NEXT_LEVEL && tale.single; if (go == BEGIN_LEVEL) back_to = menu.item;   /* it was chosen: choose another one */
        if (go == NEXT_LEVEL || go == BEGIN_LEVEL) {
            if (go == NEXT_LEVEL) tale.at++; else close_screens(&title_);
            menu.mode = NO_MENU;
            if (!again_ && go_on_telling()) { begins = fresh = 1; team.on = 0; who = eye; continue; }
            if (title_there) go = TO_TITLE; else { tale.at = 0; go_on_telling(); begins = fresh = 1; continue; }
        }
        if (go == TO_TITLE) {
            put_away(); level = 0; if (!title_.file) open_screens(&title_, "TITLE.SHD"); song_for("TITLE", 5);
            set_menu(title_.file ? TITLE : NO_MENU); if (again_ && title_.file) { set_menu(CHOOSE); choose(tale.team, back_to); } fresh = !title_.file; before = timer_ms_gettime64(); continue;
        }
        if (go == TO_FILES) { close_screens(&title_); menu.mode = NO_MENU; fresh = 1; begins = 0; team.on = 0; who = eye; song_for("?", 1); continue; }
        if (menu.mode == TITLE && menu.at > 2400) { set_menu(TITLE); if (show_film("OPENING")) song_for("TITLE", 5); before = timer_ms_gettime64(); }
        if (menu.mode == LOGO || menu.mode == TITLE || menu.mode == CHOOSE) { frame(-1, -1, 0, 0); frames++; if (playing >= 0) snd_stream_poll(stream); continue; }
        if (!menu.mode && hit & CONT_START) { now = (now + 1) % names; fresh = 1; continue; }
        if (menu.mode) ;
        else if (level && rules.file && things.count) {
            if (hit & CONT_Y) {                         /* play, or fly on from where the figure is */
                if (team.on) { team.on = 0; who = eye; pitch = -.2f; yaw = team.yaw; } else start_team(at, yaw, 0);
                hit &= ~CONT_Y;
            }
        } else if (hit & CONT_Y) help = !help;
        if (!menu.mode && hit & (team.on ? CONT_DPAD_UP : CONT_B) && songs) play_song(playing + 1);
        if (!menu.mode && hit & (team.on ? CONT_DPAD_DOWN : CONT_X)) solid_ground = !solid_ground;
#ifdef TOUR
        /* goes through everything by itself and says when a picture is to be taken */
        if (help < 2 && ++wait > 20) {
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
        if (team.on) {
            say(0, "Score %d   Rings %d   x%d%s", team.score, team.rings, team.lives, team.won ? "  GOAL" : team.barrier ? "  barrier" : "");
            static const char *const all[] = { "Sonic", "Tails", "Knuckles", "Shadow", "Rouge", "Omega", "Amy", "Cream", "Big", "Espio", "Charmy", "Vector" }, *const can[] = { "jump, home in  X: whirl", "jump, fly  X: thunder", "jump, glide  X: fire" };
            say(1, "%s  A: %s", all[3 * team_no + team.who], can[team.who]);
            if (team.gauge >= 100) say(2, "Team 100  L and R together: all at once!"); else say(2, "Team %d   B: change  L, R: look  Y: fly", team.gauge);
        } else if (level) {
            float v = (held & CONT_A ? 3000 : 900) * dt, go = !!(held & CONT_DPAD_UP) - !!(held & CONT_DPAD_DOWN), side = !!(held & CONT_DPAD_RIGHT) - !!(held & CONT_DPAD_LEFT);
            at[0] += (dir[0] * go - fcos(yaw) * side) * v; at[1] += (dir[1] * go + lift) * v; at[2] += (dir[2] * go + fsin(yaw) * side) * v;
            for (int i = 0; i < 3; i++) to[i] = at[i] + dir[i];
            if (hit & CONT_A && !(held & (CONT_DPAD_UP | CONT_DPAD_DOWN | CONT_DPAD_LEFT | CONT_DPAD_RIGHT))) { place = (place + 1) % 24; stand(place, 24, at, to); }
            say(0, "%s   %d %d %d", name[now], (int)at[0], (int)at[1], (int)at[2]);
            say(1, "Pad, L, R: fly  A: fast  Y: play");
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
        if (!team.on) say(2, "START: next file  X: ground  B: music");
        static float spent; spent += dt * 60; int n = spent; spent -= n; if (n > 6) n = 6;
        if (stands_still()) n = 0;
        if (!team.on) look(at, to);
#ifdef TOUR
        TAKES(7);
#endif
        if (level && things.count) go_on(n, held, hit, jx, -jy);
        TAKES(0);
        if (team.on) { camera(n, lift * .04f, at, to); look(at, to); who = team.b[team.who].p; }
        TAKES(5);
        frame(level ? -1 : one, motion, since, help == 1 || (help == 2 && team.on));
        if (playing >= 0) snd_stream_poll(stream);
        if (ended > 3) { ended = 0; snd_stream_stop(stream); }
        if (++frames % 120 == 0) { printf("SHV %d frames a second, %d corners, range %d\n", (int)(120000 / (t - start + 1)), corners, (int)range); start = t;
#ifdef TOUR
            printf("SHV times: logic %d, level %d, things %d, team %d, hits %d, camera %d, waiting %d, rest %d (1/100 ms)\n", (int)(took[0] / 1200), (int)(took[1] / 1200), (int)(took[2] / 1200), (int)(took[3] / 1200), (int)(took[4] / 1200), (int)(took[5] / 1200), (int)(took[6] / 1200), (int)(took[7] / 1200));
            memset(took, 0, sizeof took);
#endif
        }
    }
}
