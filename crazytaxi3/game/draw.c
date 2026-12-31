/* Models and pictures for the PowerVR2. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <dc/fmath.h>
#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#define NEARZ 4.f
#define FAR 12000.f                                      /* at most; nearer where too much is to be seen */
#define MOST 52000                                      /* corners in a frame: 32 bytes each in video memory */
typedef struct { float x, y, d, w, u, v; uint32_t c, out; } Point;
typedef struct { const Bank *b; int mesh, mode, bright; uint32_t tint; float light, at[3]; matrix_t m; } Job;                          /* mode 0: city, 1: a model in it, 2: sky, 3: on the screen, 4: one model that has its place in the city */
typedef struct { const pvr_poly_hdr_t *h; float xy[8], u0, v0, u1, v1; uint32_t c; } Quad;
static Point point[4096] __attribute__((aligned(32)));
static Job job[640] __attribute__((aligned(32))); static Quad quad[224]; static int jobs, quads, low_quads;
static matrix_t sight __attribute__((aligned(32))), view __attribute__((aligned(32))), flat __attribute__((aligned(32)));
static pvr_poly_hdr_t beam __attribute__((aligned(32))); static int lamps; static float glow[9][7][3];
static float eye[3], right[3], up[3], ahead[3], zoom_ = 540; static pvr_poly_hdr_t plain __attribute__((aligned(32)));
int corners, lost, shown; float range = FAR; static float fine = 1;         /* where even that is too much: less than 1, small things go earlier */ static uint32_t shade[3], shades[2][3]; static int shaded, shaded_[2];
static float now[6] = { 1, .8f, .5f, 1, 1, .7f };        /* the light where the taxi is: from everywhere, of the lamps */
static float dim[3] = { 1, 1, 1 };                      /* what the lamps do to all that moves: 1 where the game starts */
typedef struct { float p[4][3]; uint32_t c; } Patch; static Patch patch[448]; static int patches;
static struct { float p[3], size; uint32_t c; } puff[80]; static int puffs; static pvr_poly_hdr_t soft __attribute__((aligned(32))); static pvr_poly_hdr_t dark __attribute__((aligned(32)));

void stop(const char *what, const char *name) {
    printf("CT3 fatal: %s %s\n", what, name);
    vid_set_mode(DM_640x480, PM_RGB565);
    bfont_draw_str(vram_s + 640 * 200 + 40, 640, 1, what);
    bfont_draw_str(vram_s + 640 * 230 + 40, 640, 1, name);
    for (;;) thd_sleep(1000);
}

void *load(const char *name, uint32_t *size) {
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
        sound_poll();
    }
    fs_close(f);
    return p;
}

void bank_load(Bank *b, const char *name, int fog) {
    uint32_t size, *h = load(name, &size);
    if (size < 32 || memcmp(h, "CTM3", 4)) stop("not a model file:", name);
    memcpy(b, h + 1, 28);
    const PicRec *pic = (const PicRec *)(h + 8);
    b->mesh = (const MeshRec *)(pic + b->pics);
    b->block = (const BlockRec *)(b->mesh + b->meshes);
    b->batch = (const BatchRec *)(b->block + b->blocks);
    b->corner = (const Corner *)(b->batch + b->batches);
    b->index = (const uint16_t *)(b->corner + b->corners);
    const uint32_t *lit = (const uint32_t *)(((uint32_t)(b->index + b->indices) + 3) & ~3);
    b->lit = (const Lit *)(lit + 1); b->which = (const uint16_t *)(b->lit + *lit);
    uint32_t models = ((uint32_t)((uint8_t *)(b->which + b->batches) - (uint8_t *)h) + 31) & ~31;
    if (models + b->bytes != size) stop("wrong size:", name);
    b->memory = pvr_mem_malloc(b->bytes);
    if (!b->memory) stop("not enough video memory for", name);
    pvr_txr_load((uint8_t *)h + models, b->memory, b->bytes);

    b->file = h;
    b->head = memalign(32, (b->pics + 1) * 4 * sizeof *b->head);
    b->bound = malloc(b->batches * sizeof *b->bound);
    if (!b->head || !b->bound) stop("not enough memory for", name);
    static const int lists[4] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY, PVR_LIST_OP_POLY };    /* the last: its colour is added */
    for (uint32_t i = 0; i < (b->pics + 1) * 4; i++) {
        pvr_poly_cxt_t c;
        const PicRec *t = &pic[i / 4];
        if (i / 4 < b->pics) {
            pvr_poly_cxt_txr(&c, lists[i % 4], (t->flags & 4 ? PVR_TXRFMT_ARGB4444 : t->flags & 1 ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_VQ_ENABLE | PVR_TXRFMT_TWIDDLED,
                             t->w, t->h, (uint8_t *)b->memory + t->place, PVR_FILTER_BILINEAR);
            c.txr.mipmap = PVR_MIPMAP_ENABLE;
            if (!fog) c.txr.mipmap_bias = PVR_MIPBIAS_0_50;
            c.txr.env = i % 4 == 2 ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE;
            c.txr.uv_flip = (t->flags & 256 ? PVR_UVFLIP_U : 0) | (t->flags & 512 ? PVR_UVFLIP_V : 0);
            c.txr.uv_clamp = (t->flags & 1024 ? PVR_UVCLAMP_U : 0) | (t->flags & 2048 ? PVR_UVCLAMP_V : 0);
            if (t->flags & 4096 && i % 4 == 2) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_ONE; c.depth.comparison = PVR_DEPTHCMP_GEQUAL; c.depth.write = PVR_DEPTHWRITE_DISABLE; }       /* a shine, also on what is in the same place */
            if (t->flags & 8192 && i % 4 == 2) { c.blend.src = PVR_BLEND_DESTCOLOR; c.blend.dst = PVR_BLEND_INVSRCALPHA; }       /* a tinted pane */
        } else pvr_poly_cxt_col(&c, lists[i % 4]);
        c.gen.specular = i % 4 == 3 ? PVR_SPECULAR_ENABLE : PVR_SPECULAR_DISABLE;
        c.gen.culling = PVR_CULLING_NONE;
        c.gen.fog_type = fog ? PVR_FOG_TABLE : PVR_FOG_DISABLE;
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
            o->low = low | (t->kind & 96 ? 0x8000 : 0);      /* soft light: known without a look at the batch */
            o->large = 0;
            for (uint32_t n = t->first; n < t->first + t->large; n++) if ((b->index[n] & 0x7fff) - low >= o->large) o->large = (b->index[n] & 0x7fff) - low + 1;
        }
    }
    /* the pictures are in video memory now */
    if (!realloc(h, models)) stop("cannot shrink", name);
    printf("CT3 %s: %lu batches, %lu corners, %lu KB in memory, %lu KB of pictures\n", name, (unsigned long)b->batches,
           (unsigned long)b->corners, (unsigned long)(models + b->batches * sizeof *b->bound) >> 10, (unsigned long)b->bytes >> 10);
}

/* a pack with room for one picture of 128 x 128, 565 with VQ, that is changed while playing */
void slot_make(Pack *p) {
    pvr_poly_cxt_t c;
    p->count = 1; p->rec = calloc(1, sizeof *p->rec); p->head = memalign(32, sizeof *p->head); p->memory = pvr_mem_malloc(2048 + 4096);
    if (!p->rec || !p->head || !p->memory) stop("not enough memory for", "a picture");
    p->rec->w = p->rec->h = p->rec->uw = p->rec->uh = 128;
    pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_VQ_ENABLE | PVR_TXRFMT_TWIDDLED, 128, 128, p->memory, PVR_FILTER_BILINEAR);
    c.gen.culling = PVR_CULLING_NONE; c.txr.env = PVR_TXRENV_MODULATEALPHA; c.txr.uv_clamp = PVR_UVCLAMP_UV;
    pvr_poly_compile(p->head, &c);
}
void slot_set(Pack *p, const void *picture) { pvr_wait_render_done(); pvr_txr_load(picture, p->memory, 2048 + 4096); }

void bank_free(Bank *b) {
    if (!b->file) return;
    pvr_mem_free(b->memory); free(b->head); free(b->bound); free(b->file); memset(b, 0, sizeof *b);
}

void pack_load(Pack *p, const char *name) {
    uint32_t size, *h = load(name, &size);
    if (size < 16 || memcmp(h, "CTS1", 4)) stop("not a file of pictures:", name);
    uint32_t n = h[1], bytes = h[2], head = (16 + n * sizeof(SpriteRec) + 31) & ~31;
    if (head + bytes != size) stop("wrong size:", name);
    p->count = n;
    p->rec = malloc(n * sizeof *p->rec);
    p->head = memalign(32, n * sizeof *p->head);
    p->memory = pvr_mem_malloc(bytes);
    if (!p->rec || !p->head || !p->memory) stop("not enough memory for", name);
    memcpy(p->rec, h + 4, n * sizeof *p->rec);
    pvr_txr_load((uint8_t *)h + head, p->memory, bytes);
    static const uint32_t form[4] = { PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB4444, PVR_TXRFMT_RGB565 | PVR_TXRFMT_VQ_ENABLE, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_VQ_ENABLE };
    for (uint32_t i = 0; i < n; i++) {
        pvr_poly_cxt_t c;
        pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, form[p->rec[i].form] | PVR_TXRFMT_TWIDDLED, p->rec[i].w, p->rec[i].h, (uint8_t *)p->memory + p->rec[i].place, PVR_FILTER_BILINEAR);
        c.gen.culling = PVR_CULLING_NONE;
        c.txr.env = PVR_TXRENV_MODULATEALPHA;
        c.txr.uv_clamp = PVR_UVCLAMP_UV;
        pvr_poly_compile(&p->head[i], &c);
    }
    free(h);
}

void forget(void) { jobs = quads = low_quads = lamps = patches = puffs = 0; }
void under(void) { low_quads = quads; }

void pack_free(Pack *p) {
    forget();
    if (!p->rec) return;
    pvr_wait_ready(); pvr_wait_render_done();         /* the last frame still needs the pictures */
    pvr_mem_free(p->memory); free(p->rec); free(p->head); memset(p, 0, sizeof *p);
}

/* ------------------------------------------------------------------ drawing */
static inline void put(const Point *p, uint32_t flags) {
    pvr_vertex_t *o = pvr_dr_target();
    o->flags = flags; o->x = p->x * p->w; o->y = p->y * p->w; o->z = p->w;
    o->u = p->u; o->v = p->v; o->argb = p->c; o->oargb = p->out;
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
            o->u = p->u + (q->u - p->u) * t; o->v = p->v + (q->v - p->v) * t; o->c = p->c; o->out = p->out;
        }
    }
    if (n < 3) return;
    put(&out[0], PVR_CMD_VERTEX);
    put(&out[1], PVR_CMD_VERTEX);
    if (n == 3) put(&out[2], PVR_CMD_VERTEX_EOL);
    else { put(&out[3], PVR_CMD_VERTEX); put(&out[2], PVR_CMD_VERTEX_EOL); }
}

/* soft light around what glows, as wide on the screen as in the demo wherever it is: chains of corners that each know the way outward (u, v: s8 x y z * 64) */
#define SEAM 9.f
static pvr_poly_hdr_t seam __attribute__((aligned(32)));
static void seams(const Bank *b, const BatchRec *t, const Bound *o, const BlockRec *k, const pvr_poly_hdr_t **last) {
    if (corners + 2 * (int)t->count > MOST) { lost++; return; }
    if (*last != &seam) { pvr_poly_hdr_t *q = (pvr_poly_hdr_t *)pvr_dr_target(); *q = seam; pvr_dr_commit(q); *last = &seam; }
    const uint16_t *i = &b->index[t->first]; const Corner *p = &b->corner[o->corner - (o->low & 0x7fff) + (*i & 0x7fff)]; const float per = SEAM / zoom_, thin = 1 / (64 * k->scale);
    shown++; corners += 2 * t->count;
    for (int n = t->count; n > 0; n--, i++, p++) {      /* they lie in the order they are needed */
        __builtin_prefetch(p + 2);
        const int8_t *to = (const int8_t *)&p->u;
        register float x __asm__("fr4") = p->x, y __asm__("fr5") = p->y, z __asm__("fr6") = p->z, w __asm__("fr7") = 1;
        __asm__ volatile("ftrv xmtrx,fv4" : "+f"(x), "+f"(y), "+f"(z), "+f"(w));
        const float px = x, py = y, pz = z, wide = fminf(pz * per, 14) * thin; const uint32_t c = p->c | 0xff000000, flags = *i & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
        x = to[0] * wide; y = to[1] * wide; z = to[2] * wide; w = 0;
        const float a = frsqrt(pz * pz);
        pvr_vertex_t *q = pvr_dr_target();
        q->flags = PVR_CMD_VERTEX; q->x = px * a; q->y = py * a; q->z = a * 1.002f; q->argb = c; pvr_dr_commit(q);
        __asm__ volatile("ftrv xmtrx,fv4" : "+f"(x), "+f"(y), "+f"(z), "+f"(w));
        const float oz = pz + z, e = frsqrt(oz * oz);
        q = pvr_dr_target();
        q->flags = flags; q->x = (px + x) * e; q->y = (py + y) * e; q->z = e * 1.002f; q->argb = 0xff000000; pvr_dr_commit(q);
    }
}

static float edge[2], depth;

/* how a ball lies to what is seen: 0 outside, 1 all of it before the eye, 2 cut */
static int seen(float x, float y, float z, float r, float far) {
    float p[3] = { x - eye[0], y - eye[1], z - eye[2] };
    float d = p[0] * ahead[0] + p[1] * ahead[1] + p[2] * ahead[2];
    if (d + r < NEARZ || d - r > far) return 0;
    depth = d;
    float s = fabsf(p[0] * right[0] + p[1] * right[1] + p[2] * right[2]), t = fabsf(p[0] * up[0] + p[1] * up[1] + p[2] * up[2]);
    if (s * zoom_ - d * 320 > r * edge[0] || t * zoom_ - d * 240 > r * edge[1]) return 0;
    return d - r >= NEARZ ? 1 : 2;
}

/* does all of it look away? e: the eye */
static inline int behind(const BatchRec *t, const Bound *o, const float *e) {
    if (t->limit == 127) return 0;
    float x = o->x - e[0], y = o->y - e[1], z = o->z - e[2], d = x * t->dir[0] + y * t->dir[1] + z * t->dir[2] - o->r * 130;
    return d > 0 && d * d > (x * x + y * y + z * z) * t->limit * t->limit;
}

static void header(const Bank *b, const BatchRec *t, const pvr_poly_hdr_t **last) {
    const pvr_poly_hdr_t *h = &b->head[(t->pic < b->pics ? t->pic : b->pics) * 4 + (t->kind & 24 ? 3 : t->kind & 3)];
    if (h == *last) return;
    pvr_poly_hdr_t *q = (pvr_poly_hdr_t *)pvr_dr_target(); *q = *h; pvr_dr_commit(q); *last = h;
}

/* corners as the graphics chip wants them: place on the screen, 1 / depth, u, v, colour. Most of the time of a picture is spent here and in rows() */
static inline void ready(const Corner *v, uint32_t *to, int n, uint32_t alpha) {
    register float part __asm__("fr2") = 1 / 1024.f;
    uint32_t skip = 60, t0, t1; to += 7;
    __asm__ volatile(
        ".align 4\n"
        "1: mov.w @%[v]+,r0\n   mov.w @%[v]+,%[t0]\n   lds r0,fpul\n   float fpul,fr4\n"
        "   lds %[t0],fpul\n    mov.w @%[v]+,r0\n      float fpul,fr5\n  mov.w @%[v]+,%[t0]\n"
        "   lds r0,fpul\n       float fpul,fr6\n       mov.w @%[v]+,r0\n lds %[t0],fpul\n"
        "   fldi1 fr7\n         float fpul,fr0\n       add #2,%[v]\n     lds r0,fpul\n"
        "   ftrv xmtrx,fv4\n    float fpul,fr1\n       mov.l @%[v]+,%[t1]\n"
        "   fmul fr2,fr0\n      mov %[v],r0\n          fmov fr6,fr3\n    add #64,r0\n"
        "   fmul fr6,fr3\n      or %[a],%[t1]\n        fmul fr2,fr1\n    pref @r0\n"
        "   fsrra fr3\n         mov.l %[t1],@-%[to]\n  dt %[n]\n         fmov.s fr1,@-%[to]\n"
        "   fmul fr3,fr4\n      fmov.s fr0,@-%[to]\n   fmul fr3,fr5\n    fmov.s fr3,@-%[to]\n"
        "   fmov.s fr5,@-%[to]\n fmov.s fr4,@-%[to]\n  mov.l %[f],@-%[to]\n bf.s 1b\n         add %[s],%[to]\n"
        : [v] "+r"(v), [to] "+r"(to), [n] "+r"(n), [t0] "=&r"(t0), [t1] "=&r"(t1), "+f"(part)
        : [a] "r"(alpha), [s] "r"(skip), [f] "r"(PVR_CMD_VERTEX) : "r0", "fr0", "fr1", "fr3", "fr4", "fr5", "fr6", "fr7", "fpul", "t", "memory");
}

static void tint(uint32_t *p, int n) {
    if (shade[0] == shade[1] && shade[1] == shade[2] && shade[0] <= 256) {           /* only darker: two colours at once, nothing to be cut off */
        for (const uint32_t m = 0xff00ff, k = shade[0]; n > 0; n--, p += 8) { uint32_t c = p[6]; p[6] = (c & 0xff000000) | ((c & m) * k >> 8 & m) | ((c & 0xff00) * k >> 8 & 0xff00); }
        return;
    }
    for (; n > 0; n--, p += 8) {
        uint32_t c = p[6], r = (c >> 16 & 255) * shade[0] >> 8, g = (c >> 8 & 255) * shade[1] >> 8, l = (c & 255) * shade[2] >> 8;
        p[6] = (c & 0xff000000) | (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (l > 255 ? 255 : l);
    }
}

/* what turns: the corners keep the way they look (3 signed bytes); light from everywhere and more of the lamp the more they look at it */
typedef struct { const void *job, *lit; uint32_t when, id; int on, way[3]; uint32_t all[3], one[3]; float to[3], up[3], right[3], sky[3]; } Turned;
static Turned turns_[64], *turned; static uint32_t pictures;         /* found once in a picture for each model and material; turned: NULL if it keeps its colours */
static struct { uint32_t key, colour; } lately[256]; static uint32_t model_;       /* light once found: which model, colour of the paint, how much lamp; many corners share it */
static uint32_t another(void) { if ((++model_ & 1023) == 0) { memset(lately, 0, sizeof lately); memset(turns_, 0, sizeof turns_); model_++; } return model_ << 22; }
static uint32_t lit(uint32_t at, uint32_t key, uint32_t w, uint32_t t, int painted) {
    const uint32_t *a = turned->all, *b = turned->one, k = w * 4 + (w ? 2 : 0);
    uint32_t r = (a[0] + k * b[0]) >> 8, g = (a[1] + k * b[1]) >> 8, l = (a[2] + k * b[2]) >> 8;
    if (painted) { r = r * ((t >> 11) * 529 >> 6) >> 8; g = g * ((t >> 5 & 63) * 1041 >> 8) >> 8; l = l * ((t & 31) * 529 >> 6) >> 8; }
    lately[at].key = key;
    return lately[at].colour = (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (l > 255 ? 255 : l);
}
/* how much of the lamp, 0 to 63 */
static inline uint32_t lamp_on(uint32_t c, int x, int y, int z) {
    int w = (int8_t)c * z; c >>= 8; w += (int8_t)c * y; c >>= 8; w += (int8_t)c * x;
    w >>= 10; return w & ~(w >> 31);
}
static void turn_light(uint32_t *p, const Corner *v, int n, int painted) {
    const int x = turned->way[0], y = turned->way[1], z = turned->way[2];
    const uint32_t model = turned->id, top = *(uint32_t *)&p[6] & 0xff000000;       /* a part has one alpha */
    uint32_t *q = p + 6;
    if (!painted) for (; n > 0; n--, q += 8) {
        const uint32_t w = lamp_on(*q, x, y, z), key = model | w;
        *q = top | (lately[w].key == key ? lately[w].colour : lit(w, key, w, 0, 0));
    } else for (; n > 0; n--, q += 8, v++) {
        const uint32_t w = lamp_on(*q, x, y, z), t = v->base, key = model | t << 6 | w, at = (w ^ t ^ t >> 5) & 255;
        *q = top | (lately[at].key == key ? lately[at].colour : lit(at, key, w, t, 1));
    }
}

/* paint mirrors a soft light above the horizon, as the picture of a ball in the demo has it; all of it seen from the same side */
static void mirror(const Corner *v, int n) {
    const float *to = turned->to, *up_ = turned->up, *side = turned->right;
    const float tu = to[0] * up_[0] + to[1] * up_[1] + to[2] * up_[2], tr = to[0] * side[0] + to[1] * side[1] + to[2] * side[2];
    for (Point *p = point; n > 0; n--, p++, v++) {
        const float x = (int8_t)(v->c >> 16) * (1 / 124.f), y = (int8_t)(v->c >> 8) * (1 / 124.f), z = (int8_t)v->c * (1 / 124.f);
        const float d = 2 * fipr(x, y, z, 0, to[0], to[1], to[2], 0), u = tu - d * fipr(x, y, z, 0, up_[0], up_[1], up_[2], 0);
        if (u <= 0) { p->out = 0; continue; }                       /* the ground: nothing */
        const float r = tr - d * fipr(x, y, z, 0, side[0], side[1], side[2], 0);
        float s = 3.2f * u; const float t = 1.3f - .85f * u; if (s > t) s = t; if (s > 1) s = 1;
        s *= 1 - .75f * r * r; if (s < 0) s = 0;
        p->out = (uint32_t)(turned->sky[0] * s) << 16 | (uint32_t)(turned->sky[1] * s) << 8 | (uint32_t)(turned->sky[2] * s);
    }
}

static void light_up(const Bank *b, const BatchRec *t, const Bound *o, int n) {
    if (t->kind & 16) { if (turned) mirror(&b->corner[o->corner], n); else for (int i = 0; i < n; i++) point[i].out = 0; }
    if (turned) turn_light((uint32_t *)point, &b->corner[o->corner], n, turned->on == 2);
    else if (shaded) tint((uint32_t *)point, n);
    if (t->kind & 8) for (int i = 0; i < n; i++) { point[i].out = point[i].c & 0xffffff; point[i].c = 0xffffffff; }
}

/* rows of triangles straight to the graphics chip, 8 bytes at once; its door is 8 MB wide, so that the place only has to grow */
static inline void rows(const uint16_t *k, int n, const char *base) {
    uint32_t to = (pvr_dr_addr ^ 32) + 32, five = 5, t0;
    __asm__ volatile(
        "fschg\n"
        ".align 4\n"
        "1: mov.w @%[k]+,%[t0]\n mov %[mask],r0\n     and %[t0],r0\n       shld %[five],r0\n"
        "   add %[b],r0\n        cmp/pz %[t0]\n         fmov.d @r0+,dr0\n    fmov.d @r0+,dr2\n"
        "   fmov.d @r0+,dr4\n    fmov.d @r0+,dr6\n      fmov.d dr6,@-%[to]\n fmov.d dr4,@-%[to]\n"
        "   fmov.d dr2,@-%[to]\n bt.s 2f\n              fmov.d dr0,@-%[to]\n mov.l %[e],@%[to]\n"
        "2: dt %[n]\n            pref @%[to]\n          bf.s 1b\n            add #64,%[to]\n"
        "fschg\n"
        : [k] "+r"(k), [n] "+r"(n), [to] "+r"(to), [t0] "=&r"(t0)
        : [b] "r"(base), [mask] "r"(0x7fff), [five] "r"(five), [e] "r"(PVR_CMD_VERTEX_EOL)
        : "r0", "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "t", "memory");
    pvr_dr_addr = ((to - 64) & 32) | (pvr_dr_addr & ~32);
}

static void batch_whole(const Bank *b, uint32_t j, int far, const pvr_poly_hdr_t **last) {
    const BatchRec *t = &b->batch[j]; const Bound *o = &b->bound[j];
    const int n = far ? o->large : o->corners, count = far ? t->large : t->count;
    if (!count) return;
    ready(&b->corner[o->corner], (uint32_t *)point, n, (uint32_t)t->alpha << 24);
    light_up(b, t, o, n);
    header(b, t, last);
    corners += count; shown++;
    rows(&b->index[t->first], count, (const char *)point - ((o->low & 0x7fff) << 5));
}

static void batch(const Bank *b, uint32_t j, int whole, int far, const pvr_poly_hdr_t **last) {
    const BatchRec *t = &b->batch[j];
    const Bound *o = &b->bound[j];
    if (corners + (int)t->count > MOST) { lost++; return; }
    if (whole) { batch_whole(b, j, far, last); return; }
    const Corner *v = &b->corner[o->corner];
    for (int i = 0; i < o->corners; i++, v++) {
        register float x __asm__("fr4") = v->x, y __asm__("fr5") = v->y, z __asm__("fr6") = v->z, w __asm__("fr7") = 1;
        __asm__ volatile("ftrv xmtrx,fv4" : "+f"(x), "+f"(y), "+f"(z), "+f"(w));
        Point *p = &point[i];
        p->x = x; p->y = y; p->d = z; p->w = 1 / z;
        p->u = v->u * (1 / 1024.f); p->v = v->v * (1 / 1024.f); p->c = v->c | (uint32_t)t->alpha << 24;
    }
    light_up(b, t, o, o->corners);
    header(b, t, last);
    const int low = o->low & 0x7fff;
    const uint16_t *k = &b->index[t->first], *end = k + (far ? t->large : t->count);
    shown++;
    const Point *a = NULL, *c = NULL;
    for (; k < end; k++) {
        const Point *p = &point[(*k & 0x7fff) - low];
        if (a) cut(a, c, p);
        a = c; c = p;
        if (*k & 0x8000) a = c = NULL;
    }
}

/* the light where the taxi is shines on the whole view, as in the demo: colours of all that is lit (kind & 4), a part of the city in each picture */
static inline uint32_t most_(uint32_t c, uint32_t k) { c = (c > 255 ? 255 : c) * k >> 4; return c > 255 ? 255 : c; }
void lamps_colour(Bank *b, const float to[6]) {
    static const float start[6] = { 1, .8f, .5f, 1, 1, .7f }; static uint32_t at, left; static const Bank *of; int first = of != b; of = b; if (first) left = b->batches;            /* at first, and far away at once, all of it */
    for (int i = 0; i < 6; i++) if (fabsf(to[i] - now[i]) > .012f) {
        for (int k = 0; k < 6; k++) if (fabsf(to[k] - now[k]) > .15f) first = 1;
        memcpy(now, to, sizeof now); left = b->batches;
        for (int k = 0; k < 3; k++) dim[k] = (now[k] * .5f + now[k + 3] * .35f) / (start[k] * .5f + start[k + 3] * .35f);
        break;
    }
    for (int work = first ? 1 << 30 : 9000; work > 0 && left; left--) {
        if (++at >= b->batches) at = 0;
        work -= 8;
        if (!(b->batch[at].kind & 4)) continue;
        const Bound *o = &b->bound[at]; const Lit *l = &b->lit[b->which[at]];
        Corner *c = (Corner *)&b->corner[o->corner]; uint32_t s[3], a[3]; const uint32_t k = l->strong; int n = o->corners;
        work -= n;
        for (int i = 0; i < 3; i++) {                   /* what stays the same, and how much comes with the corner; * 256 */
            const float all = l->around[i] * now[i], one = l->lamp[i] * now[i + 3];
            s[i] = l->way ? 0 : (all + l->glow[i]) * 256; a[i] = (l->way ? all + one * l->front / 255 + (l->way == 2 ? l->glow[i] : 0) : one) * (256 / 255.f);
            if (l->way == 1) s[i] = l->glow[i] * 256;
        }
        if (!l->way) for (; n; n--, c++) { const uint32_t w = c->base; c->c = most_((s[0] + w * a[0]) >> 8, k) << 16 | most_((s[1] + w * a[1]) >> 8, k) << 8 | most_((s[2] + w * a[2]) >> 8, k); }
        else for (; n; n--, c++) {
            const uint32_t w = c->base, r = w >> 11, g = w >> 5 & 63, u = w & 31;
            c->c = most_((s[0] + (r << 3 | r >> 2) * a[0]) >> 8, k) << 16 | most_((s[1] + (g << 2 | g >> 4) * a[1]) >> 8, k) << 8 | most_((s[2] + (u << 3 | u >> 2) * a[2]) >> 8, k);
        }
    }
}

/* what is seen of everything is found once in a picture, then drawn list by list */
#define PARTS 6000
typedef struct { uint32_t batch; uint16_t block, job; uint8_t whole, far; int16_t next; } Part;
static Part part[PARTS]; static int parts, first_[2][3], end_[2][3];       /* models, city; each kind */

static void find(int n) {
    const Job *q = &job[n];
    const Bank *b = q->b;
    const int city = q->mode == 0 || q->mode == 4, large = !q->mode;
    const float near_ = fminf(1500, range * .8f), small_ = 84 * fine, plain = 10 * fine;
    uint32_t m = q->mode ? q->mesh : 0, to = q->mode ? m + 1 : b->meshes;
    float e[3] = { eye[0], eye[1], eye[2] };
    if (q->mode == 1) for (int i = 0; i < 3; i++) e[i] = (eye[0] - q->m[3][0]) * q->m[i][0] + (eye[1] - q->m[3][1]) * q->m[i][1] + (eye[2] - q->m[3][2]) * q->m[i][2];
    for (; m < to; m++) for (uint32_t i = b->mesh[m].first; i < b->mesh[m].first + b->mesh[m].count; i++) {
        const BlockRec *k = &b->block[i];
        int s = city ? seen(k->x, k->y, k->z, k->r, range) : q->mode == 1 ? seen(q->at[0], q->at[1], q->at[2], sqrtf(k->x * k->x + k->y * k->y + k->z * k->z) + k->r, range) : q->mode == 2 ? 2 : 1;
        if (!s) continue;
        const float away = depth;
        if (city) mat_load(&sight);
        const Bound *o = &b->bound[k->batch];
        for (uint32_t j = k->batch; j < k->batch + k->batches; j++, o++) {
            __builtin_prefetch(o + 2);
            if (o->low & 0x8000 && away - k->r > near_) continue;
            int t = s; float d = away;
            if (city) {                                 /* as seen(), with the matrix; small things vanish earlier */
                register float x __asm__("fr4") = o->x, y __asm__("fr5") = o->y, z __asm__("fr6") = o->z, w __asm__("fr7") = 1;
                __asm__ volatile("ftrv xmtrx,fv4" : "+f"(x), "+f"(y), "+f"(z), "+f"(w));
                const float l = o->r; d = z;
                if (d - l > range || d - l > l * small_ || d + l < NEARZ) continue;
                if (fabsf(x) - d * 320 > l * edge[0] || fabsf(y) - d * 240 > l * edge[1]) continue;
                t = d - l >= NEARZ ? 1 : 2;
                if (o->low & 0x8000 && (d > near_ || d > l * 12)) continue;           /* no fog on it, and not where it is too small to be seen */
            } else if (q->mode == 1 && d > o->r * 90) continue;
            const BatchRec *c = &b->batch[j];
            if ((q->mode < 2 || city) && q->light > 0 && behind(c, o, e)) continue;
            if (parts == PARTS) { lost++; return; }
            int kind = c->kind & 3;
            part[parts] = (Part){ j, i, n, t == 1, large ? d > o->r * plain : q->mode == 1 && d > o->r * 45, -1 };
            if (first_[large][kind] < 0) first_[large][kind] = parts; else part[end_[large][kind]].next = parts;
            end_[large][kind] = parts++;
        }
    }
}

static void find_all(void) {
    parts = 0; memset(first_, -1, sizeof first_);
    for (int i = 0; i < jobs; i++) if (job[i].mode) find(i);           /* first, so that they are not left out */
    for (int i = 0; i < jobs; i++) if (!job[i].mode) find(i);
}

static void draw(int large, int kind) {
    const pvr_poly_hdr_t *last = NULL; int of = -1, block = -1, last_ = -1;
    for (int i = first_[large][kind]; i >= 0; i = part[i].next) {
        const Part *p = &part[i]; const Job *q = &job[p->job]; const Bank *b = q->b;
        if (p->job != of) {
            of = p->job; block = last_ = -1;
            for (int l = 0; l < 2; l++) {               /* what shines by itself, what is lit */
                const float *d = l && q->mode == 1 && !q->bright ? dim : (const float[]){ 1, 1, 1 };
                for (int k = 0; k < 3; k++) shades[l][k] = (q->tint >> (16 - 8 * k) & 255) * q->light * d[k] * (256 / 255.f);
                shaded_[l] = shades[l][0] != 256 || shades[l][1] != 256 || shades[l][2] != 256;
            }
        }
        if (p->block != block) {
            const BlockRec *k = &b->block[block = p->block];
            mat_load(q->mode == 3 ? &flat : &view);
            if (q->mode) mat_apply(&((Job *)q)->m);
            mat_translate(k->x, k->y, k->z);
            mat_scale(k->scale, k->scale, k->scale);
        }
        const int l = b->batch[p->batch].kind >> 2 & 1;
        if (l != last_) { last_ = l; shaded = shaded_[l]; for (int k = 0; k < 3; k++) shade[k] = shades[l][k]; }
        turned = NULL;
        if (l && q->mode) {
            const Lit *t = &b->lit[b->which[p->batch]];
            if (t->way == 3) turned = &turns_[((q - job) * 5 + b->which[p->batch]) & 63];
            if (turned && (turned->job != q || turned->lit != t || turned->when != pictures)) {
                static const float from[3] = { -.5f, .707f, .5f };
                turned->id = another(); turned->on = 1 + (t->front != 0); turned->job = q; turned->lit = t; turned->when = pictures;
                for (int k = 0; k < 3; k++) {           /* 124 * 528 >> 8 is 255 */
                    const float *r = q->m[k], much = q->light * (q->tint >> (16 - 8 * k) & 255) / 255.f;
                    turned->way[k] = (r[0] * from[0] + r[1] * from[1] + r[2] * from[2]) * 528;
                    turned->all[k] = (now[k] * t->around[k] + t->glow[k]) * much * 256; turned->one[k] = now[k + 3] * t->lamp[k] * much * (256 / 255.f);
                }
                if (b->batch[p->batch].kind & 16) {     /* its glow is that of the sky */
                    float w[3], l = 0; for (int k = 0; k < 3; k++) { w[k] = q->m[3][k] + 8 * q->m[1][k] - eye[k]; l += w[k] * w[k]; } l = 1 / sqrtf(fmaxf(l, 1));
                    for (int k = 0; k < 3; k++) {
                        const float *r = q->m[k]; turned->sky[k] = t->glow[k]; turned->all[k] = now[k] * t->around[k] * q->light * 256;
                        turned->to[k] = (r[0] * w[0] + r[1] * w[1] + r[2] * w[2]) * l; turned->up[k] = r[0] * up[0] + r[1] * up[1] + r[2] * up[2]; turned->right[k] = r[0] * right[0] + r[1] * right[1] + r[2] * right[2];
                    }
                }
            }
        }
        if (b->batch[p->batch].kind & 32) { if (p->whole) seams(b, &b->batch[p->batch], &b->bound[p->batch], &b->block[p->block], &last); continue; }     /* close by, it is all glare */
        batch(b, p->batch, p->whole, p->far, &last);
    }
}

static Job *add(const Bank *b, int mesh, int mode, float light) {
    if (jobs == (int)(sizeof job / sizeof *job)) return &job[jobs - 1];
    Job *q = &job[jobs++];
    q->b = b; q->mesh = mesh; q->mode = mode; q->light = light; q->tint = 0xffffff; q->bright = 0;
    memset(q->m, 0, sizeof q->m);
    for (int i = 0; i < 4; i++) q->m[i][i] = 1;
    return q;
}

void bright(void) { if (jobs) job[jobs - 1].bright = 1; }
void add_city(const Bank *b) { add(b, 0, 0, 1); }
void add_part(const Bank *b, int mesh) { add(b, mesh, 4, 1); }
void add_tinted(const Bank *b, int mesh, matrix_t where, float light, uint32_t tint) { Job *q = add(b, mesh, 1, light); memcpy(q->m, where, sizeof q->m); memcpy(q->at, where[3], 12); q->tint = tint; }
void add_model(const Bank *b, int mesh, matrix_t where, float light) { add_tinted(b, mesh, where, light, 0xffffff); }
void add_sky(const Bank *b, int mesh) { Job *q = add(b, mesh, 2, 1); for (int i = 0; i < 3; i++) q->m[3][i] = i == 1 ? 0 : eye[i]; }

/* something flat and see-through on the ground: a shadow; corners left top, right top, left bottom, right bottom */
void add_patch(float p[4][3], uint32_t c) {
    if (patches == (int)(sizeof patch / sizeof *patch)) return;
    memcpy(patch[patches].p, p, sizeof patch->p); patch[patches++].c = c;
}

static void patches_draw(void) {
    if (!patches) return;
    pvr_poly_hdr_t *o = (pvr_poly_hdr_t *)pvr_dr_target(); *o = dark; pvr_dr_commit(o);
    for (int i = 0; i < patches; i++) {
        float s[4][3]; int in = 1;
        for (int k = 0; k < 4; k++) {
            float x = 0, y = 0, z = 0;
            for (int a = 0; a < 3; a++) { float q = patch[i].p[k][a] - eye[a]; x += q * right[a]; y += q * up[a]; z += q * ahead[a]; }
            if (z < NEARZ) { in = 0; break; }
            z = 1 / z; s[k][0] = 320 + x * zoom_ * z; s[k][1] = 240 - y * zoom_ * z; s[k][2] = z * 1.0015f;
        }
        for (int k = 0; in && k < 4; k++) {
            pvr_vertex_t *v = pvr_dr_target();
            v->flags = k == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; v->x = s[k][0]; v->y = s[k][1]; v->z = s[k][2]; v->u = v->v = 0; v->argb = patch[i].c; v->oargb = 0;
            pvr_dr_commit(v);
        }
    }
}

/* a soft ball that always faces the eye */
void add_smoke(const float *p, float size, uint32_t c) {
    if (puffs == (int)(sizeof puff / sizeof *puff)) return;
    memcpy(puff[puffs].p, p, 12); puff[puffs].size = size; puff[puffs++].c = c;
}

static void puffs_draw(void) {
    if (!puffs) return;
    pvr_poly_hdr_t *o = (pvr_poly_hdr_t *)pvr_dr_target(); *o = soft; pvr_dr_commit(o);
    for (int i = 0; i < puffs; i++) {
        float x = 0, y = 0, z = 0;
        for (int a = 0; a < 3; a++) { float q = puff[i].p[a] - eye[a]; x += q * right[a]; y += q * up[a]; z += q * ahead[a]; }
        if (z < NEARZ * 2) continue;
        z = 1 / z; x = 320 + x * zoom_ * z; y = 240 - y * zoom_ * z;
        float r = puff[i].size * zoom_ * z;
        for (int k = 0; k < 4; k++) {
            pvr_vertex_t *v = pvr_dr_target();
            v->flags = k == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; v->x = x + (k & 1 ? r : -r); v->y = y + (k & 2 ? r : -r) * .8f; v->z = z * 1.01f; v->u = k & 1; v->v = k >> 1; v->argb = puff[i].c; v->oargb = 0;
            pvr_dr_commit(v);
        }
    }
}

static void soft_make(void) {
    static uint16_t dot[32 * 32] __attribute__((aligned(32)));
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
        float a = (x - 15.5f) / 16, b = (y - 15.5f) / 16, f = 1 - a * a - b * b; int at = 0, l = f > 0 ? (int)(f * f * 15.9f) : 0;
        for (int i = 0; i < 5; i++) at |= (y >> i & 1) << (2 * i) | (x >> i & 1) << (2 * i + 1);
        dot[at] = l << 12 | 0xfff;
    }
    pvr_ptr_t m = pvr_mem_malloc(sizeof dot); pvr_poly_cxt_t c;
    if (!m) stop("not enough video memory for", "smoke");
    pvr_txr_load(dot, m, sizeof dot);
    pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_TWIDDLED, 32, 32, m, PVR_FILTER_BILINEAR);
    c.gen.culling = PVR_CULLING_NONE; c.txr.env = PVR_TXRENV_MODULATEALPHA; c.depth.write = PVR_DEPTHWRITE_DISABLE;
    pvr_poly_compile(&soft, &c);
}

/* close before the eye but turned as in the city: the arrow; x, y: pixels */
void add_before(const Bank *b, int mesh, float x, float y, float far, float size, float a, uint32_t tint) {
    float p[3]; matrix_t m __attribute__((aligned(32)));
    for (int i = 0; i < 3; i++) p[i] = eye[i] + ahead[i] * far + right[i] * (x - 320) * far / zoom_ + up[i] * (240 - y) * far / zoom_;
    placed(m, p, a);
    for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) m[i][k] *= size;
    add_tinted(b, mesh, m, 2.2f, tint);
}

int project(const float *p, float *x, float *y) {
    float a = 0, b = 0, d = 0;
    for (int i = 0; i < 3; i++) { float q = p[i] - eye[i]; a += q * right[i]; b += q * up[i]; d += q * ahead[i]; }
    if (d < NEARZ) return 0;
    *x = 320 + a * zoom_ / d; *y = 240 - b * zoom_ / d;
    return 1;
}
float eye_to(const float *p) { float x = p[0] - eye[0], y = p[1] - eye[1], z = p[2] - eye[2]; return sqrtf(x * x + y * y + z * z); }

/* a net over the ground ahead of the taxi; what lies below becomes up to twice as bright and a bit more */
void add_lamps(void) {
    float s = sinf(yaw), c = cosf(yaw);
    lamps = 1;
    for (int i = 0; i < 9; i++) for (int k = 0; k < 7; k++) {
        float d = 24 + i * 42, w = (k - 3) * (3 + i * 4.7f), *p = glow[i][k];
        p[0] = pos[0] + s * d + c * w; p[2] = pos[2] + c * d - s * w;
        p[1] = ground(p[0], p[2], pos[1] + 30, NULL);
        p[1] = p[1] < -1e5f ? pos[1] : p[1] + .4f + i * .15f;
    }
}

static void lamps_draw(void) {
    static const float along[9] = { 0, .8f, 1, 1, .9f, .7f, .45f, .2f, 0 }, across[7] = { 0, .85f, 1, 1, 1, .85f, 0 };
    for (int pass = 0; pass < 2; pass++) {
        pvr_poly_hdr_t *o = (pvr_poly_hdr_t *)pvr_dr_target(); *o = beam; pvr_dr_commit(o);
        for (int i = 0; i < 8; i++) for (int k = 0; k < 7; k++) for (int j = 0; j < 2; j++) {
            const float *p = glow[i + j][k];
            float x = 0, y = 0, z = 0, l = along[i + j] * across[k] * 255;
            const float *e = glow[i][0], *g_ = glow[i + 1][6];
            if ((e[0] - eye[0]) * ahead[0] + (e[1] - eye[1]) * ahead[1] + (e[2] - eye[2]) * ahead[2] < NEARZ || (g_[0] - eye[0]) * ahead[0] + (g_[1] - eye[1]) * ahead[1] + (g_[2] - eye[2]) * ahead[2] < NEARZ) l = 0;
            for (int a = 0; a < 3; a++) { float q = p[a] - eye[a]; x += q * right[a]; y += q * up[a]; z += q * ahead[a]; }
            if (z < NEARZ) z = NEARZ;
            z = 1 / z;
            pvr_vertex_t *v = pvr_dr_target();
            int g = l * (pass ? .4f : 1);
            v->flags = k == 6 && j ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            v->x = 320 + x * zoom_ * z; v->y = 240 - y * zoom_ * z; v->z = z * (1.001f + pass * .001f); v->u = v->v = 0;
            v->argb = 0xff000000 | g << 16 | g << 8 | g * 7 / 8; v->oargb = 0;
            pvr_dr_commit(v);
        }
    }
    lamps = 0;
}

/* before the eye at distance 5, with the light of day */
void add_screen(const Bank *b, int mesh, float x, float y, float size, float roll, float turn, float pitch, uint32_t tint) {
    Job *q = add(b, mesh, 3, 1);
    q->tint = tint;
    float a = size * 5 / 540, cr = cosf(roll), sr = sinf(roll), ct = cosf(turn), st = sinf(turn), cp = cosf(pitch), sp = sinf(pitch);
    float r[3][3] = { { cr * ct, sr * ct, -st }, { cr * st * sp - sr * cp, sr * st * sp + cr * cp, ct * sp }, { cr * st * cp + sr * sp, sr * st * cp - cr * sp, ct * cp } };
    for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) q->m[i][k] = r[i][k] * a;
    q->m[3][0] = (x - 320) * 5 / 540; q->m[3][1] = (240 - y) * 5 / 540; q->m[3][2] = 0;
}

void piece(const Pack *p, int n, const float *xy, float u0, float v0, float u1, float v1, uint32_t c) {
    if (quads == (int)(sizeof quad / sizeof *quad)) return;
    Quad *q = &quad[quads++];
    q->h = p ? &p->head[n] : &plain;
    memcpy(q->xy, xy, 32); q->c = c;
    float w = p ? 1.f / p->rec[n].w : 1, h = p ? 1.f / p->rec[n].h : 1;
    q->u0 = u0 * w; q->v0 = v0 * h; q->u1 = u1 * w; q->v1 = v1 * h;
}

void sprite(const Pack *p, int n, float x, float y, float w, float h, uint32_t c) {
    float xy[8] = { x, y, x + w, y, x, y + h, x + w, y + h };
    piece(p, n, xy, 0, 0, p ? p->rec[n].uw : 1, p ? p->rec[n].uh : 1, c);
}

void box(float x, float y, float w, float h, uint32_t c) { sprite(NULL, 0, x, y, w, h, c); }

void draw_init(void) {
    pvr_init_params_t p = { { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 }, 1792 * 1024, 0, 0, 0, 3 };
    vid_set_mode(DM_640x480, PM_RGB565);
    pvr_init(&p);
    PVR_SET(PVR_PT_ALPHA_REF, 0x80);
    pvr_set_zclip(.00001f);                             /* the sky is 28,000 away: before the background, not behind it */
    pvr_poly_cxt_t c;
    pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY);
    c.gen.culling = PVR_CULLING_NONE;
    pvr_poly_compile(&plain, &c);
    pvr_poly_cxt_t d = c; d.depth.write = PVR_DEPTHWRITE_DISABLE; pvr_poly_compile(&dark, &d);
    d.blend.src = d.blend.dst = PVR_BLEND_ONE; pvr_poly_compile(&seam, &d);
    soft_make();
    c.blend.src = PVR_BLEND_DESTCOLOR; c.blend.dst = PVR_BLEND_ONE;
    c.depth.write = PVR_DEPTHWRITE_DISABLE;
    pvr_poly_compile(&beam, &c);
    flat[0][0] = 540; flat[1][1] = -540; flat[2][0] = -320; flat[2][1] = -240; flat[2][2] = -1;              /* z of a model looks at you */
    flat[3][0] = 1600; flat[3][1] = 1200; flat[3][2] = 5; flat[3][3] = 1;
}

#ifdef TOUR
int spent[8];
void spend(int n) { static uint64_t last; uint64_t t = timer_us_gettime64(); if (n) spent[n] += (int)(t - last); last = t; }
#endif

/* back: colour of what is behind everything, and of the haze */
void frame(uint32_t back) {
    float r = (back >> 16 & 255) / 255.f, g = (back >> 8 & 255) / 255.f, b = (back & 255) / 255.f;
    corners = lost = shown = 0;
    find_all(); CLOCK(3);
    uint64_t w = timer_us_gettime64(); pvr_wait_ready(); int waited = (int)(timer_us_gettime64() - w); CLOCK(4);
    pvr_set_bg_color(r, g, b);
    pvr_fog_table_color(1, r, g, b);
    pvr_fog_table_linear(range * .8f, range);
    pvr_scene_begin();
    for (int kind = 0; kind < 3; kind++) {
        pvr_list_begin(kind == 0 ? PVR_LIST_OP_POLY : kind == 1 ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY);
        if (kind == 2) { patches_draw(); puffs_draw(); if (lamps) lamps_draw(); }
        draw(0, kind);
        CLOCK(5);
        draw(1, kind);
        CLOCK(6);
        if (kind == 2) for (int i = 0; i < quads; i++) {
            const Quad *q = &quad[i];
            pvr_poly_hdr_t *o = (pvr_poly_hdr_t *)pvr_dr_target(); *o = *q->h; pvr_dr_commit(o);
            for (int k = 0; k < 4; k++) {
                Point p = { q->xy[k * 2], q->xy[k * 2 + 1], 1, 1, k & 1 ? q->u1 : q->u0, k & 2 ? q->v1 : q->v0, q->c, 0 };
                pvr_vertex_t *v = pvr_dr_target();
                v->flags = k == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX; v->x = p.x; v->y = p.y; v->z = i < low_quads ? .004f + i * .0002f : 1 + i * .01f; v->u = p.u; v->v = p.v; v->argb = p.c; v->oargb = 0;
                pvr_dr_commit(v);
            }
        }
        pvr_list_finish();
    }
    pvr_scene_finish(); CLOCK(7);
    /* sees as far as there is time for 60 pictures a second, but at least 600 m if they fit into the video memory */
    static uint64_t since; uint64_t t = timer_us_gettime64(); int took = (int)(t - since) - waited; since = t;
    if (lost || corners > MOST * .92f) range = fmaxf(range * .95f, 1500);
    else if (took > 15800 && range > 6000) range = fmaxf(range * .97f, 6000);
    else if (took > 16400) fine = fmaxf(fine * .98f, .52f);
    else if (took < 14800 && fine < 1) fine = fminf(fine * 1.01f, 1);
    else if (corners < MOST * .84f && took < 14800) range = fminf(range * 1.01f, FAR);
    pictures++; jobs = quads = low_quads = patches = puffs = 0;
}

void look(const float *from, const float *to, float zoom) {
    zoom_ = zoom; edge[0] = sqrtf(zoom * zoom + 320 * 320); edge[1] = sqrtf(zoom * zoom + 240 * 240);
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
        view[i][0] = right[i] * zoom + ahead[i] * 320;
        view[i][1] = -up[i] * zoom + ahead[i] * 240;
        view[i][2] = ahead[i];
        for (int k = 0; k < 3; k++) m[k] -= view[i][k] * from[i];
    }
    /* x, y and depth from the middle of the screen, for find() */
    memset(sight, 0, sizeof sight); sight[3][3] = 1;
    for (int i = 0; i < 3; i++) {
        sight[i][0] = right[i] * zoom; sight[i][1] = up[i] * zoom; sight[i][2] = ahead[i];
        for (int k = 0; k < 3; k++) sight[3][k] -= sight[i][k] * from[i];
    }
    view[3][0] = m[0]; view[3][1] = m[1]; view[3][2] = m[2]; view[3][3] = 1;
}

