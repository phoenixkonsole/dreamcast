/* The small part of OpenGL that Cro-Mag Rally needs, on the PowerVR 2. MIT licence.
 *
 * Opaque triangles go to the chip while the game draws. Those with holes and the
 * translucent ones wait in memory until the end of the frame, as the chip wants
 * one list after the other. Sorting by the chip is off, so translucent things
 * appear in the order in which the game draws them, as with OpenGL. */
#include <kos.h>
#include <math.h>
#include <string.h>
#include <SDL3/SDL_opengl.h>
#include <dc/fmath.h>
#include "dc.h"

#define SCREEN_W 640
#define SCREEN_H 480
#define FAR_Z 1e-7f                                     /* what is drawn before the 3D scene without a depth test */

typedef struct { uint32_t cmd; float x, y, z, u, v; uint32_t c, c2; } TV;    /* as the chip takes them: 32 bytes */
typedef struct { float x, y, w, u, v, c[4]; } CV;
typedef struct { pvr_ptr_t mem; uint32_t fmt, size, sum; uint16_t tw, th; float us, vs; uint8_t alpha, clamp_u, clamp_v, nearest, used, mip; } Tex;
enum { A_NONE, A_HOLES, A_SOFT };

/* ------------------------------------------------------------- state */
#define MAXTEX 1024
#define STACK 24
typedef float M4[16] __attribute__((aligned(32)));
static Tex tex[MAXTEX];
static unsigned bound;
static struct { bool tex, blend, depth, cull, light, fog, norm, alpha, lights[8], colmat; } on = { .colmat = true };
static struct { bool pos, nrm, uv, col; } arr;
static const float *a_pos, *a_nrm, *a_uv; static const uint8_t *a_col;
static GLenum bsrc = GL_ONE, bdst = GL_ZERO, afunc = GL_ALWAYS;
static bool zwrite = true;
static float color[4] = { 1, 1, 1, 1 };
static float ambient[3], ldiff[8][3], ldir[8][3];       /* directions as seen from the camera */
static M4 mats[2][STACK]; static int top[2], mode;      /* 0 model and view, 1 projection */
static int vx, vy, vw = SCREEN_W, vh = SCREEN_H;
static float cx0, cx1, cy0, cy1; static float sx, ex, sy, ey;
static int clip_tiles[2], clip_id, clip_have[3];
static int phase;                                       /* 0 background, 1 scene, 2 on top of everything */
static bool in_scene;
static float eye_x, eye_z; static bool coarse_ok;       /* for the ground, the small pictures of three and four players */
DC_Stats dc_stats;

/* ------------------------------------------------------------ output */
#define PTMAX (320 * 1024)
#define TRMAX (640 * 1024)
static uint8_t ptbuf[PTMAX] __attribute__((aligned(32))), trbuf[TRMAX] __attribute__((aligned(32)));
static uint8_t *ptpos, *trpos;
static bool have[3];

#if CM_STATS > 1
/* What the chip keeps of the triangles, as emulators don't: strips of at most six, one entry in each tile they touch. */
static struct { int n, bytes; float x[2], y[2], x0, x1, y0, y1; } strip; static uint16_t tiles[3][15][20]; static uint32_t *out; static int out_list;
static void count_strip(int tris) {
    strip.bytes += 12 + 24 * (tris + 2);
    int a = strip.x0 / 32, b = strip.x1 / 32, c = strip.y0 / 32, d = strip.y1 / 32;
    for (int y = c < 0 ? 0 : c; y <= d && y < 15; y++) for (int x = a < 0 ? 0 : a; x <= b && x < 20; x++) tiles[out_list][y][x]++;
}
static void count(const TV *t, bool end) {
    int n = strip.n++;
    if (n > 2 && (n - 2) % 6 == 0) {
        count_strip(6); strip.x0 = fminf(strip.x[0], strip.x[1]); strip.x1 = fmaxf(strip.x[0], strip.x[1]); strip.y0 = fminf(strip.y[0], strip.y[1]); strip.y1 = fmaxf(strip.y[0], strip.y[1]);
    }
    if (!n) { strip.x0 = strip.x1 = t->x; strip.y0 = strip.y1 = t->y; }
    strip.x0 = fminf(strip.x0, t->x); strip.x1 = fmaxf(strip.x1, t->x); strip.y0 = fminf(strip.y0, t->y); strip.y1 = fmaxf(strip.y1, t->y);
    strip.x[n & 1] = t->x; strip.y[n & 1] = t->y;
    if (end) { count_strip((n - 2) % 6 + 1); strip.n = 0; }
}
static void count_all(void) {               /* blocks of 32, 16 and 16 words, the last word leads to the next block */
    static const int size[3] = { 32, 16, 16 }; int more = 0;
    for (int l = 0; l < 3; l++) for (int y = 0; y < 15; y++) for (int x = 0; x < 20; x++) more += tiles[l][y][x] / (size[l] - 1) * size[l] * 4;
    if (strip.bytes > dc_stats.chip) dc_stats.chip = strip.bytes;
    if (more > dc_stats.lists) dc_stats.lists = more;
    strip.bytes = 0; memset(tiles, 0, sizeof tiles);
}
#define COUNT(t, end) count(t, end)
#else
#define COUNT(t, end)
#endif
/* The chip has CHIP_MAX bytes for the triangles of a picture; what is too much would run into other memory.
 * chip_used is never less than what it really takes: strips of six at most, 24 bytes a point, 12 for each strip.
 * Before it gets that far split screens see less far, dc_far. */
#define CHIP_MAX (1100 * 1024)
/* An even pace. A picture is given to the chip just after its vertical blank, not as soon as it is ready, so it appears
 * at the next one whether it took long or not: what comes a few milliseconds late still makes it. If the work does not
 * fit, less detail in the distance comes first (quality 1 to 0), then every second blank: 30 even pictures look
 * smoother than 40 to 55 uneven ones. */
static struct { int every, due, steps, age, easy, changes; float quality, missed, load; uint64_t from; } pace = { .every = 1, .steps = 1, .quality = 1 };
static volatile int blanks;
static void on_blank(uint32_t code, void *data) { (void)code; (void)data; blanks++; genwait_wake_all((void *)&blanks); }
float DC_FrameSeconds(void) { return pace.steps / 59.94f; }        /* the time from the picture before to this one, as seen on the screen */
static void keep_pace(void) {
    const int work = timer_us_gettime64() - pace.from; const float load = work / (16683.0f * pace.every);
    const int want = pace.due + pace.every;
    int now = blanks;
    if (now - want > 20) {                              /* loading: start afresh */
        pace.every = 1; pace.quality = 1; pace.missed = pace.load = 0; pace.steps = 1; pace.due = now; pace.age = pace.easy = pace.changes = 0; return;
    }
    while (blanks < want) { irq_disable_scoped(); if (blanks < want) genwait_wait((void *)&blanks, "pace", 50); }
    now = blanks;
    const bool late = now > want;
    pace.steps = now - pace.due; pace.due = now;
    pace.load += (load - pace.load) * 0.1f;
    if (load > 1.0f || late) pace.quality -= 0.05f; else if (pace.load > 0.92f) pace.quality -= 0.01f; else if (pace.load < 0.84f) pace.quality += 0.005f;
    pace.quality = pace.quality < 0 ? 0 : pace.quality > 1 ? 1 : pace.quality;
    pace.missed = pace.missed * 0.985f + late;
    /* going back and forth would look uneven again, so there is one way back in a race. The flight over the track before
     * the start doesn't count. */
    if (++pace.age < 480) { pace.missed = 0; return; }
    pace.easy = pace.every == 2 && pace.load < 0.45f ? pace.easy + 1 : 0;
    if (pace.every == 1 ? pace.missed > 3 && pace.quality < 0.5f : pace.easy > 200 && pace.changes < 2) {
        pace.every ^= 3; pace.changes++; pace.missed = pace.easy = 0; pace.quality = pace.every == 1 ? 0.5f : 1; pace.load = pace.every == 1 ? 0.9f : 0.6f;
    }
}
static int chip_used; static float dc_far = 1;
static inline void spend(int points, int strips) { chip_used += 34 * points - 18 * strips + (points ? 32 : 0); }
float DC_ViewScale(void) { return dc_far * (0.65f + 0.35f * pace.quality); }
/* Everything is written through the store queues or into memory in the same way, start to start + 32 and so on.
 * The queues for the chip repeat every 32 bytes, all their addresses lead to its input. */
#define QUEUE ((uint32_t *)0xe0000000)
static inline void flush_queue(uint32_t *d) { __asm__ volatile("pref @%0" : : "r"(d) : "memory"); }  /* the compiler may move its own prefetch */
static inline uint32_t *put32(uint32_t *d, const uint32_t *s) {
    d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; d[4] = s[4]; d[5] = s[5]; d[6] = s[6]; d[7] = s[7];
    flush_queue(d);
    return d + 8;
}
#ifdef CM_ALIGN
extern void dc_check_align(const char *what, const void *p, unsigned need, const void *from);
#define EVEN(p, need) dc_check_align(__func__, p, need, __builtin_return_address(0))
#else
#define EVEN(p, need)
#endif
static inline uint32_t *vert(uint32_t *d, const TV *t) {
    COUNT(t, false); EVEN(t, 8); EVEN(d, 32);
    __asm__ volatile("fschg\n fmov.d @%1+,dr0\n fmov.d @%1+,dr2\n fmov.d @%1+,dr4\n fmov.d @%1+,dr6\n add #32,%0\n"
                     "fmov.d dr6,@-%0\n fmov.d dr4,@-%0\n fmov.d dr2,@-%0\n fmov.d dr0,@-%0\n pref @%0\n fschg\n add #32,%0"
                     : "+r"(d), "+r"(t) : : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "memory");
    return d;
}
static inline uint32_t *vert_last(uint32_t *d, const TV *t) {
    COUNT(t, true);
    const uint32_t *s = (const uint32_t *)t; EVEN(t, 4); EVEN(d, 32);
    d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; d[4] = s[4]; d[5] = s[5]; d[6] = s[6]; d[7] = 0; d[0] = PVR_CMD_VERTEX_EOL;
    flush_queue(d);
    return d + 8;
}

/* ---------------------------------------------------------- matrices */
static inline void copy16(float *o, const float *i) { for (int k = 0; k < 16; k += 4) { float a = i[k], b = i[k + 1], c = i[k + 2], d = i[k + 3]; o[k] = a; o[k + 1] = b; o[k + 2] = c; o[k + 3] = d; } }
static inline float *cur(int m) { return mats[m][top[m]]; }
static M4 screen_m; static bool screen_ok; static float near_w;

static void mul(float *o, const float *a, const float *b) {     /* o = a * b, b is applied first */
    mat_load((const matrix_t *)a); mat_apply((const matrix_t *)b); mat_store((matrix_t *)o);
}
void glMatrixMode(GLenum m) { mode = m == GL_PROJECTION; }
static bool proj_new[STACK];             /* the projection is another one since it was pushed */
static inline void touched(void) { if (mode) { screen_ok = false; proj_new[top[1]] = true; } }
void glLoadMatrixf(const float *m) { copy16(cur(mode), m); touched(); }
void glLoadIdentity(void) { static const float i[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; glLoadMatrixf(i); }
void glMultMatrixf(const float *m) { M4 t; copy16(t, m); mul(cur(mode), cur(mode), t); touched(); }
void glPushMatrix(void) { if (top[mode] < STACK - 1) { copy16(mats[mode][top[mode] + 1], cur(mode)); top[mode]++; if (mode) proj_new[top[1]] = false; } }
void glPopMatrix(void) { if (mode && proj_new[top[1]]) screen_ok = false; if (top[mode] > 0) top[mode]--; }
void glOrtho(double l, double r, double b, double t, double n, double f) {
    M4 m = { 2 / (r - l), 0, 0, 0, 0, 2 / (t - b), 0, 0, 0, 0, -2 / (f - n), 0, -(r + l) / (r - l), -(t + b) / (t - b), -(f + n) / (f - n), 1 };
    glMultMatrixf(m);
}
void glTranslatef(float x, float y, float z) { M4 m = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1 }; glMultMatrixf(m); }
void glScalef(float x, float y, float z) { M4 m = { x, 0, 0, 0, 0, y, 0, 0, 0, 0, z, 0, 0, 0, 0, 1 }; glMultMatrixf(m); }
void glRotatef(float a, float x, float y, float z) {
    float l = sqrtf(x * x + y * y + z * z), s = sinf(a * (float)M_PI / 180), c = cosf(a * (float)M_PI / 180), i = 1 - c;
    if (l < 1e-9f) return;
    x /= l; y /= l; z /= l;
    M4 m = { x * x * i + c, y * x * i + z * s, x * z * i - y * s, 0, x * y * i - z * s, y * y * i + c, y * z * i + x * s, 0,
             x * z * i + y * s, y * z * i - x * s, z * z * i + c, 0, 0, 0, 0, 1 };
    glMultMatrixf(m);
}
void glViewport(int x, int y, int w, int h) {
    vx = x; vy = y; vw = w; vh = h; screen_ok = false;
    cx0 = x; cx1 = x + w; cy0 = SCREEN_H - (y + h); cy1 = SCREEN_H - y;
    if (cx0 > 0) { sx = 1; ex = cx0; } else if (cx1 < SCREEN_W) { sx = -1; ex = -cx1; } else { sx = 0; ex = -1; }
    if (cy0 > 0) { sy = 1; ey = cy0; } else if (cy1 < SCREEN_H) { sy = -1; ey = -cy1; } else { sy = 0; ey = -1; }
    int t0 = x / 32, t1 = (x + w - 1) / 32;             /* the border in the middle is one between two tiles of the chip */
    clip_tiles[0] = t0; clip_tiles[1] = t1; clip_id = t0 << 8 | t1;
    phase = dc_overlay() ? 2 : 0;
}
/* from the model to the screen: x and y still have to be divided by w */
static void load_matrix(void) {
    if (!screen_ok) {
        const float *p = cur(1); float hw = vw * 0.5f, hh = vh * 0.5f, ox = vx + hw, oy = SCREEN_H - vy - hh;
        for (int i = 0; i < 4; i++) {
            const float *c = p + i * 4; float *o = screen_m + i * 4;
            o[0] = c[0] * hw + c[3] * ox; o[1] = -c[1] * hh + c[3] * oy; o[2] = c[2]; o[3] = c[3];
        }
        near_w = 1e-4f;
        if (p[11] != 0) { float n = p[14] / (p[10] - 1); if (n > near_w) near_w = n; }
        screen_ok = true;
    }
    mat_load((const matrix_t *)screen_m); mat_apply((const matrix_t *)cur(0));
}
static inline void xform(const float *p, float *x, float *y, float *w) {
    register float a __asm__("fr0") = p[0], b __asm__("fr1") = p[1], c __asm__("fr2") = p[2], d __asm__("fr3") = 1;
    __asm__("ftrv xmtrx, fv0" : "+f"(a), "+f"(b), "+f"(c), "+f"(d));
    *x = a; *y = b; *w = d;
}
static inline float inverse(float w) {                  /* of something positive */
    float r = w * w; __asm__("fsrra %0" : "+f"(r)); return r;
}

/* What the corners of a box have in common: 1 right, 2 left, 4 above, 8 below, 16 before, 32 behind what is seen.
 * *some: what at least one has. base: NULL or from the box to the world. Boxes of less than two pixels, four in the small
 * pictures, count as behind. */
static bool reach_ok; static float reach_x, reach_y, reach_z, reach_w, reach_n;     /* how much a step of 1 changes w - x, w - y, w - z, w and z at most */
int DC_BoxCodes(const float *view, const float *base, const float *box, int *some) {
    /* first the ball around the box: that decides most of them */
    if (!reach_ok) {
        float l[4]; for (int i = 0; i < 4; i++) l[i] = sqrtf(view[i] * view[i] + view[4 + i] * view[4 + i] + view[8 + i] * view[8 + i]);
        reach_x = sqrtf(l[0] * l[0] + l[3] * l[3]); reach_y = sqrtf(l[1] * l[1] + l[3] * l[3]);    /* x, y and w are square to each other, z goes with w */
        reach_z = fabsf(l[2] - l[3]) + 1e-5f; reach_w = l[3]; reach_n = l[2]; reach_ok = true;
    }
    {
        float x = (box[0] + box[3]) * 0.5f, y = (box[1] + box[4]) * 0.5f, z = (box[2] + box[5]) * 0.5f, dx = box[3] - x, dy = box[4] - y, dz = box[5] - z, rr = dx * dx + dy * dy + dz * dz;
        if (base) {
            float X = base[0] * x + base[4] * y + base[8] * z + base[12], Y = base[1] * x + base[5] * y + base[9] * z + base[13], Z = base[2] * x + base[6] * y + base[10] * z + base[14];
            float a = base[0] * base[0] + base[1] * base[1] + base[2] * base[2], b = base[4] * base[4] + base[5] * base[5] + base[6] * base[6], c = base[8] * base[8] + base[9] * base[9] + base[10] * base[10];
            rr *= a > b ? (a > c ? a : c) : b > c ? b : c; x = X; y = Y; z = Z;
        }
        float r = sqrtf(rr), W = view[3] * x + view[7] * y + view[11] * z + view[15], X = fabsf(view[0] * x + view[4] * y + view[8] * z + view[12]);
        int out = 0;
        if (W + r * reach_w < 0) out = 16;
        else if (X - W > r * reach_x) out = 1;
        else {
            float Y = fabsf(view[1] * x + view[5] * y + view[9] * z + view[13]), Z = view[2] * x + view[6] * y + view[10] * z + view[14];
            if (Y - W > r * reach_y) out = 4;
            else if (Z - W > r * reach_z) out = 32;
            else {
                if (base) { float near = (W + r) * ((coarse_ok ? 2.0f : 1.0f) / 0.9f) / vh; if (W > r && rr < near * near) out = 32; }
                if (!out && W - X > r * reach_x && W - Y > r * reach_y && W - Z > r * reach_z && Z > r * reach_n) { if (some) *some = 0; return 0; }
            }
        }
        if (out) { if (some) *some = out; return out; }
    }
    M4 a, b; copy16(a, view);
    mat_load((const matrix_t *)a);
    if (base) { copy16(b, base); mat_apply((const matrix_t *)b); }
    int all = 63, any = 0; float far = 0;
    for (int i = 0; i < 8; i++) {
        register float x __asm__("fr0") = box[i & 4 ? 3 : 0], y __asm__("fr1") = box[i & 2 ? 4 : 1], z __asm__("fr2") = box[i & 1 ? 5 : 2], w __asm__("fr3") = 1;
        __asm__("ftrv xmtrx, fv0" : "+f"(x), "+f"(y), "+f"(z), "+f"(w));
        float X = x, Y = y, Z = z, W = w, N = -W;
        int c = (X > W) | (X < N) << 1 | (Y > W) << 2 | (Y < N) << 3 | (Z < 0) << 4 | (Z > W) << 5;
        all &= c; any |= c; if (W > far) far = W;
    }
    if (some) *some = any;
    if (base && !all && !(any & 48)) {                  /* the size on the screen, seen from the front */
        float dx = box[3] - box[0], dy = box[4] - box[1], dz = box[5] - box[2], s = base[4] * base[4] + base[5] * base[5] + base[6] * base[6];
        float size = (dx * dx + dy * dy + dz * dz) * s, near = far * ((coarse_ok ? 4.0f : 2.0f) / 0.9f) / vh;
        if (size < near * near) all = 32;
    }
    return all;
}

/* ---------------------------------------------------------- textures */
void glGenTextures(int n, GLuint *o) {
    static unsigned next = 1;
    while (n--) {
        unsigned i, k = next;
        for (i = 1; i < MAXTEX && tex[k].used; i++) k = k + 1 < MAXTEX ? k + 1 : 1;
        if (i == MAXTEX) dc_fatal("Too many textures");
        memset(&tex[k], 0, sizeof tex[k]); tex[k].used = 1; tex[k].us = tex[k].vs = 1; *o++ = k; next = k + 1 < MAXTEX ? k + 1 : 1;
    }
}
void glDeleteTextures(int n, const GLuint *t) {
    while (n--) {
        unsigned k = *t++;
        if (!k || k >= MAXTEX || !tex[k].used) continue;
        if (tex[k].mem) { pvr_wait_ready(); pvr_wait_render_done();   /* no picture may need it any more */ pvr_mem_free(tex[k].mem); }
        memset(&tex[k], 0, sizeof tex[k]);
        if (bound == k) bound = 0;
    }
}
void glBindTexture(GLenum t, GLuint k) { (void)t; bound = k < MAXTEX ? k : 0; }
void glTexParameteri(GLenum t, GLenum p, int v) {
    (void)t;
    if (!bound) return;
    if (p == GL_TEXTURE_WRAP_S) tex[bound].clamp_u = v != GL_REPEAT;
    if (p == GL_TEXTURE_WRAP_T) tex[bound].clamp_v = v != GL_REPEAT;
    if (p == GL_TEXTURE_MAG_FILTER) tex[bound].nearest = v == GL_NEAREST;
}
bool DC_IsTexture(const void *p) { return !memcmp(p, "CMTX", 4); }
#ifdef CM_STATS
static uint32_t sum_of(const volatile uint32_t *p, uint32_t bytes) { uint32_t s = 0; for (uint32_t i = 0; i < bytes / 4; i++) s = (s << 1 | s >> 31) ^ p[i]; return s; }
void dc_check_textures(void) {      /* is everything in video memory as it was put there? */
    int n = 0, bad = 0;
    for (int i = 0; i < MAXTEX; i++) if (tex[i].mem) { n++; if (sum_of(tex[i].mem, tex[i].size) != tex[i].sum) { bad++; printf("CM texture %d at %p has changed\n", i, tex[i].mem); } }
    printf("CM %d textures, %d wrong\n", n, bad);
}
#endif
void DC_TexImage(const DC_Texture *h) {
    Tex *t = &tex[bound];
    if (!bound || !DC_IsTexture(h)) { printf("CM not a texture\n"); return; }
    if (t->mem) pvr_mem_free(t->mem);
    t->fmt = h->fmt; t->tw = h->tw; t->th = h->th; t->alpha = h->alpha; t->mip = h->fmt >> 31;
    t->us = h->scaled ? 1 : (float)h->w / h->tw; t->vs = h->scaled ? 1 : (float)h->h / h->th;
    t->mem = pvr_mem_malloc((h->size + 31) & ~31);
    if (!t->mem) { printf("CM no video memory for %dx%d, %lu bytes, %lu free\n", h->w, h->h, (unsigned long)h->size, (unsigned long)pvr_mem_available()); return; }
    pvr_txr_load(h + 1, t->mem, h->size);
#ifdef CM_STATS
    t->size = h->size; t->sum = sum_of((const uint32_t *)(h + 1), h->size);
#endif
}

/* ------------------------------------------------------------ lists */
static int blend_of(GLenum f, bool src) {
    switch (f) {
    case GL_ZERO: return PVR_BLEND_ZERO;
    case GL_SRC_ALPHA: return PVR_BLEND_SRCALPHA;
    case GL_ONE_MINUS_SRC_ALPHA: return PVR_BLEND_INVSRCALPHA;
    case GL_DST_COLOR: case GL_SRC_COLOR: return PVR_BLEND_DESTCOLOR;       /* the other of both, depending on the side */
    case GL_ONE_MINUS_DST_COLOR: case GL_ONE_MINUS_SRC_COLOR: return PVR_BLEND_INVDESTCOLOR;
    case GL_DST_ALPHA: return PVR_BLEND_DESTALPHA;
    case GL_ONE_MINUS_DST_ALPHA: return PVR_BLEND_INVDESTALPHA;
    default: (void)src; return PVR_BLEND_ONE;
    }
}
/* Chooses the list and writes the header if it differs from the one before. Returns the fixed depth or 0,
 * less than 0 if there is no room for that many points. out: where they belong. */
static uint32_t *out; static int out_list; static uint32_t keys[3];
static float begin(bool textured, uint32_t amin, bool cull, int most) {
    const Tex *t = textured ? &tex[bound] : NULL;
    bool plain = bsrc == GL_SRC_ALPHA && bdst == GL_ONE_MINUS_SRC_ALPHA, blend = on.blend, holes = false;
    int kind = t ? t->alpha : A_NONE; float fixed = 0;
    if (blend && plain && amin == 255 && kind != A_SOFT) blend = false;
    if (!blend && kind != A_NONE && on.alpha) holes = true;
    if (afunc == GL_EQUAL && on.alpha && amin == 255) { blend = false; holes = kind != A_NONE; }
    if (on.depth) { if (!phase) phase = 1; }
    else { if (phase) phase = 2; else fixed = FAR_Z; }
    int list = blend || phase == 2 ? 2 : holes ? (on.depth ? 1 : 2) : 0;

    out_list = list; out = list == 0 ? QUEUE : (uint32_t *)(list == 1 ? ptpos : trpos);
    if (list && (uint8_t *)out + (most + 2) * 32 > (list == 1 ? ptbuf + PTMAX : trbuf + TRMAX)) { dc_stats.lost++; return -1; }
    if (chip_used + most * 34 > CHIP_MAX - (!on.depth ? 2048 : list == 2 ? 220 * 1024 : 40 * 1024)) {
        dc_stats.lost++; if (dc_far > 0.7f) dc_far -= 0.002f;       /* smoke goes first, then the world, the displays never */
        return -1;
    }
    uint32_t key = (t && t->mem ? bound : 0) | (uint32_t)blend << 10 | (uint32_t)holes << 11 | (uint32_t)cull << 12 | (uint32_t)on.depth << 13 | (uint32_t)(fixed != 0) << 14 | (uint32_t)zwrite << 15
                 | (t ? t->clamp_u << 16 | t->clamp_v << 17 : 0) | (blend ? (blend_of(bsrc, true) | blend_of(bdst, false) << 3) << 18 : 0) | 1u << 31;
    if (clip_have[list] != clip_id) {
        uint32_t cut[8] = { PVR_CMD_USERCLIP, 0, 0, 0, clip_tiles[0], 0, clip_tiles[1], SCREEN_H / 32 - 1 };
        out = put32(out, cut); clip_have[list] = clip_id; have[list] = false;
    }
    if (!have[list] || keys[list] != key) {
        pvr_poly_cxt_t c;
        int pl = list == 2 ? PVR_LIST_TR_POLY : list == 1 ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY;
        if (t && t->mem) {
            pvr_poly_cxt_txr(&c, pl, t->fmt & 0x7fffffff, t->tw, t->th, t->mem, t->nearest ? PVR_FILTER_NEAREST : PVR_FILTER_BILINEAR);
            c.txr.mipmap = t->mip; c.txr.env = list ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; c.txr.alpha = kind == A_NONE;
            c.txr.uv_clamp = t->clamp_u ? (t->clamp_v ? PVR_UVCLAMP_UV : PVR_UVCLAMP_U) : t->clamp_v ? PVR_UVCLAMP_V : PVR_UVCLAMP_NONE;
        } else pvr_poly_cxt_col(&c, pl);
        c.gen.culling = cull ? PVR_CULLING_CW : PVR_CULLING_NONE;
        c.gen.alpha = list != 0; c.gen.clip_mode = PVR_USERCLIP_INSIDE;
        c.depth.comparison = !on.depth && !fixed ? PVR_DEPTHCMP_ALWAYS : PVR_DEPTHCMP_GEQUAL;
        c.depth.write = on.depth && zwrite && !(list == 2 && kind == A_SOFT) ? PVR_DEPTHWRITE_ENABLE : PVR_DEPTHWRITE_DISABLE;
        if (list == 2) {
            c.blend.src = blend ? blend_of(bsrc, true) : holes ? PVR_BLEND_SRCALPHA : PVR_BLEND_ONE;
            c.blend.dst = blend ? blend_of(bdst, false) : holes ? PVR_BLEND_INVSRCALPHA : PVR_BLEND_ZERO;
        } else if (list == 1) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_INVSRCALPHA; }
        static pvr_poly_hdr_t h __attribute__((aligned(32))); memset(&h, 0, sizeof h); pvr_poly_compile(&h, &c);
        out = put32(out, (const uint32_t *)&h); keys[list] = key; have[list] = true;
    }
    return fixed;
}
static inline void finish(uint32_t *d) { if (out_list == 1) ptpos = (uint8_t *)d; else if (out_list == 2) trpos = (uint8_t *)d; }

/* --------------------------------------------------------- triangles */
#define MAXV 4096
#ifndef DETAIL
#define DETAIL 1.4f      /* points on the screen */
#endif
static TV tv[MAXV] __attribute__((aligned(32))); static uint8_t codes[MAXV];
static float zfix;

/* The bits of a point: 1 too close, 2 beyond the border to the picture beside, 4 to the one above or below.
 * The chip cuts at the first border and at the edges of the screen, see user_clip. */
/* outside if sx * x < ex, the same for y */
#define CUT 5
static inline int byte(float f) { int i = (int)(f * 255.0f + 0.5f); return i < 0 ? 0 : i > 255 ? 255 : i; }
static inline uint32_t pack(float r, float g, float b, float a) { return byte(a) << 24 | byte(r) << 16 | byte(g) << 8 | byte(b); }

static inline float dist(const CV *v, int plane) {
    return plane ? sy * v->y - ey * v->w : v->w - near_w;
}
static uint32_t *clipped(uint32_t *to, const float *const p[3], const TV *const t[3]) {
    CV a[12], b[12], *in = a, *out = b; int n = 3;
    for (int i = 0; i < 3; i++) {
        xform(p[i], &a[i].x, &a[i].y, &a[i].w); a[i].u = t[i]->u; a[i].v = t[i]->v;
        for (int k = 0; k < 4; k++) a[i].c[k] = t[i]->c >> (k * 8) & 255;
    }
    for (int plane = 0; plane < 2 && n >= 3; plane++) {
        int m = 0; float d0 = dist(&in[n - 1], plane);
        for (int i = 0; i < n; i++) {
            const CV *q = &in[i ? i - 1 : n - 1], *r = &in[i]; float d1 = dist(r, plane);
            if ((d0 >= 0) != (d1 >= 0)) {
                float f = d0 / (d0 - d1); const float *s = &q->x, *e = &r->x; float *o = &out[m++].x;
                for (int k = 0; k < 9; k++) o[k] = s[k] + (e[k] - s[k]) * f;
            }
            if (d1 >= 0) out[m++] = *r;
            d0 = d1;
        }
        CV *s = in; in = out; out = s; n = m;
    }
    if (n < 3) return to;
    for (int i = 0; i < n; i++) {
        const CV *v = &in[i & 1 ? (i + 1) / 2 : i ? n - i / 2 : 0]; TV o __attribute__((aligned(8))); float z = 1 / v->w; o.c2 = 0;
        o.x = v->x * z; o.y = v->y * z; o.z = zfix ? zfix : z; o.u = v->u; o.v = v->v;
        o.c = (uint32_t)v->c[3] << 24 | (uint32_t)v->c[2] << 16 | (uint32_t)v->c[1] << 8 | (uint32_t)v->c[0];
        o.cmd = PVR_CMD_VERTEX; to = i == n - 1 ? vert_last(to, &o) : vert(to, &o);
    }
    return to;
}

/* The same if nothing is too close, only over the border: everything is known from the points on the screen. */
static inline uint32_t mix(uint32_t a, uint32_t b, uint32_t k) {
    if (a == b) return a;
    uint32_t i = 256 - k;
    return (((a & 0xff00ff) * i + (b & 0xff00ff) * k) >> 8 & 0xff00ff) | (((a >> 8 & 0xff00ff) * i + (b >> 8 & 0xff00ff) * k) & 0xff00ff00);
}
static uint32_t *at_border(uint32_t *to, const TV *a, const TV *b, const TV *c) {
    static TV cut[2] __attribute__((aligned(32))); const TV *f[4], *t[3] = { a, b, c }; float d[3]; int n = 0, m = 0;
    for (int i = 0; i < 3; i++) d[i] = sy * t[i]->y - ey;
    for (int i = 0; i < 3; i++) {
        int k = i == 2 ? 0 : i + 1; const TV *p = t[i], *q = t[k];
        if (d[i] >= 0) f[n++] = p;
        if ((d[i] >= 0) != (d[k] >= 0) && m < 2) {
            float s = d[i] / (d[i] - d[k]), z = p->z + (q->z - p->z) * s, l = s * q->z / z; TV *o = &cut[m++];
            o->cmd = PVR_CMD_VERTEX; o->c2 = 0; o->x = p->x + (q->x - p->x) * s; o->y = ey * sy; o->z = z;
            o->u = p->u + (q->u - p->u) * l; o->v = p->v + (q->v - p->v) * l; o->c = mix(p->c, q->c, (int)(l * 256.0f)); f[n++] = o;
        }
    }
    if (n < 3) return to;
    to = vert(to, f[0]); to = vert(to, f[1]);
    if (n == 3) return vert_last(to, f[2]);
    to = vert(to, f[3]); return vert_last(to, f[2]);
}

/* Where the points are on the screen. Returns the bits all of them have, *any: at least one. */
static uint32_t place(TV *o, uint8_t *code, const float *pos, int n, uint32_t *any) {
    uint32_t all = 7, some = 0, c; float *q = &o->u; const float *ahead;
    EVEN(o, 32); EVEN(pos, 4);
    register float nw __asm__("fr8") = near_w, x1 __asm__("fr9") = sx, x0 __asm__("fr10") = ex, y1 __asm__("fr11") = sy, y0 __asm__("fr6") = ey;
    __asm__ volatile(
        ".balign 4\n"
        "1: fmov.s @%[p]+,fr0\n mov %[p],%[a]\n fmov.s @%[p]+,fr1\n add #60,%[a]\n fmov.s @%[p]+,fr2\n fldi1 fr3\n pref @%[a]\n mov #0,%[c]\n"
        "ftrv xmtrx,fv0\n fcmp/gt fr3,%[nw]\n bt 2f\n"
        "fmul fr3,fr3\n fsrra fr3\n fmul fr3,fr0\n fmul fr3,fr1\n fmov.s fr3,@-%[q]\n"
        "fmov fr0,fr4\n fmul %[x1],fr4\n fmov fr1,fr5\n fmul %[y1],fr5\n fmov.s fr1,@-%[q]\n"
        "fcmp/gt fr5,%[y0]\n rotcl %[c]\n fcmp/gt fr4,%[x0]\n rotcl %[c]\n fmov.s fr0,@-%[q]\n shll %[c]\n"
        "3: and %[c],%[all]\n or %[c],%[some]\n mov.b %[c],@%[k]\n add #1,%[k]\n dt %[n]\n bf/s 1b\n add #44,%[q]\n"
        "bra 4f\n nop\n"
        "2: mov #1,%[c]\n bra 3b\n add #-12,%[q]\n"
        "4:"
        : [p] "+r"(pos), [q] "+r"(q), [k] "+r"(code), [n] "+r"(n), [all] "+r"(all), [some] "+r"(some), [c] "=&r"(c), [a] "=&r"(ahead)
        : [nw] "f"(nw), [x1] "f"(x1), [x0] "f"(x0), [y1] "f"(y1), [y0] "f"(y0)
        : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "t", "memory");
    *any = some;
    return all;
}
/* One or two lights, L their direction and D their colour * 255, A the light around. The sum may be more than white. */
static void shade2(TV *o, const float *nrm, int n, float L[4][4], float D[4][3], const float *A, int lights, uint32_t alpha) {
    static M4 m; for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) m[k * 4 + i] = i < lights ? L[i][k] : 0;
    m[12] = m[13] = m[14] = m[15] = 0;
    mat_load((const matrix_t *)m);
    uint32_t *q = &o->c, r, g, b; const float *ahead; static float k[10]; const float *from = k;
    for (int i = 0; i < 3; i++) { k[i] = D[0][i]; k[3 + i] = lights > 1 ? D[1][i] : 0; k[6 + i] = A[i]; }
    k[9] = 255; EVEN(o, 32); EVEN(nrm, 4);
    __asm__ volatile(
        "fmov.s fr12,@-r15\n fmov.s fr13,@-r15\n fmov.s fr14,@-r15\n fmov.s fr15,@-r15\n"
        "fmov.s @%[f]+,fr5\n fmov.s @%[f]+,fr6\n fmov.s @%[f]+,fr7\n fmov.s @%[f]+,fr8\n fmov.s @%[f]+,fr9\n fmov.s @%[f]+,fr10\n"
        "fmov.s @%[f]+,fr11\n fmov.s @%[f]+,fr12\n fmov.s @%[f]+,fr13\n fmov.s @%[f]+,fr14\n fldi0 fr15\n"
        ".balign 4\n"
        "1: fmov.s @%[p]+,fr0\n mov %[p],%[a]\n fmov.s @%[p]+,fr1\n add #60,%[a]\n fmov.s @%[p]+,fr2\n fmov fr15,fr3\n pref @%[a]\n"
        "ftrv xmtrx,fv0\n"
        "fmov fr11,fr2\n fcmp/gt fr15,fr0\n fmov fr12,fr3\n bf/s 2f\n fmov fr13,fr4\n"
        "fmac fr0,fr5,fr2\n fmac fr0,fr6,fr3\n fmac fr0,fr7,fr4\n"
        "2: fcmp/gt fr15,fr1\n bf/s 3f\n fmov fr1,fr0\n"
        "fmac fr0,fr8,fr2\n fmac fr0,fr9,fr3\n fmac fr0,fr10,fr4\n"
        "3: fcmp/gt fr14,fr2\n bf 4f\n fmov fr14,fr2\n"
        "4: ftrc fr2,fpul\n fcmp/gt fr14,fr3\n sts fpul,%[r]\n bf 5f\n fmov fr14,fr3\n"
        "5: ftrc fr3,fpul\n fcmp/gt fr14,fr4\n sts fpul,%[g]\n bf 6f\n fmov fr14,fr4\n"
        "6: ftrc fr4,fpul\n shll16 %[r]\n sts fpul,%[b]\n shll8 %[g]\n or %[alpha],%[r]\n or %[g],%[b]\n or %[r],%[b]\n"
        "mov.l %[b],@%[q]\n dt %[n]\n bf/s 1b\n add #32,%[q]\n"
        "fmov.s @r15+,fr15\n fmov.s @r15+,fr14\n fmov.s @r15+,fr13\n fmov.s @r15+,fr12\n"
        : [p] "+r"(nrm), [q] "+r"(q), [n] "+r"(n), [f] "+r"(from), [r] "=&r"(r), [g] "=&r"(g), [b] "=&r"(b), [a] "=&r"(ahead)
        : [alpha] "r"(alpha), "m"(k)
        : "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11", "fpul", "t", "memory");
}
/* The general case. n lights, their direction and colour * 255; the light around in A */
static void shade(TV *o, const float *nrm, const uint8_t *col, int n, float L[4][4], float D[4][3], const float *A, uint32_t alpha) {
    static M4 m; for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) m[k * 4 + i] = L[i][k];
    m[12] = m[13] = m[14] = m[15] = 0;
    mat_load((const matrix_t *)m);
    const float ar = A[0], ag = A[1], ab = A[2], r0 = D[0][0], g0 = D[0][1], b0 = D[0][2], r1 = D[1][0], g1 = D[1][1], b1 = D[1][2];
    for (TV *e = o + n; o < e; o++) {
        register float a __asm__("fr0") = nrm[0], b __asm__("fr1") = nrm[1], c __asm__("fr2") = nrm[2], d __asm__("fr3") = 0;
        __builtin_prefetch(nrm + 16);
        nrm += 3;
        __asm__("ftrv xmtrx, fv0" : "+f"(a), "+f"(b), "+f"(c), "+f"(d));
        float d0 = a, d1 = b, r = ar, g = ag, l = ab;
        if (d0 > 0) { r += d0 * r0; g += d0 * g0; l += d0 * b0; }
        if (d1 > 0) { r += d1 * r1; g += d1 * g1; l += d1 * b1; }
        float d2 = c, d3 = d;
        if (d2 > 0) { r += d2 * D[2][0]; g += d2 * D[2][1]; l += d2 * D[2][2]; } if (d3 > 0) { r += d3 * D[3][0]; g += d3 * D[3][1]; l += d3 * D[3][2]; }
        r = r > 255 ? 255 : r; g = g > 255 ? 255 : g; l = l > 255 ? 255 : l;
        uint32_t ir = (int)r, ig = (int)g, ib = (int)l;
        if (col) { ir = ir * col[0] >> 8; ig = ig * col[1] >> 8; ib = ib * col[2] >> 8; alpha = (uint32_t)col[3] << 24; col += 4; }
        o->c = alpha | ir << 16 | ig << 8 | ib;
    }
}
static void draw(const float *pos, const float *nrm, const float *uv, const uint8_t *col, int n, const uint16_t *ix, int nt) {
    if (!in_scene || nt <= 0 || n <= 0) return;
    if (n > MAXV) { printf("CM %d points are too many\n", n); return; }
    bool textured = on.tex && uv && bound; const Tex *t = &tex[bound];
    uint32_t any, amin = 255;
    if (!col) amin = byte(color[3]);
    else if (on.blend) {
        uint32_t amax = 0; const uint8_t *a = col + 3;
        for (int i = 0; i < n; i++, a += 4) { if (*a < amin) amin = *a; if (*a > amax) amax = *a; }
        if (!amax) return;
    }
    if (on.blend && !amin && !col) return;
    load_matrix();
    if (place(tv, codes, pos, n, &any)) return;                /* outside */

    if (textured) {
        float us = t->us, vs = t->vs;
        if (us == 1 && vs == 1) for (TV *o = tv, *e = tv + n; o < e; o++, uv += 2) { ((uint32_t *)&o->u)[0] = ((const uint32_t *)uv)[0]; ((uint32_t *)&o->u)[1] = ((const uint32_t *)uv)[1]; __builtin_prefetch(uv + 12); }
        else for (TV *o = tv, *e = tv + n; o < e; o++, uv += 2) { o->u = uv[0] * us; o->v = uv[1] * vs; }
    }
    if (on.light && nrm) {
        int nl = 0; float L[4][4] = { { 0 } }, D[4][3] = { { 0 } }, A[3]; const float *m = cur(0); float s = 1, f[3];
        for (int k = 0; k < 3; k++) f[k] = col ? 256 : color[k] * 255;
        if (on.norm) { s = m[4] * m[4] + m[5] * m[5] + m[6] * m[6]; s = s > 0 ? inverse(s) : 1; }       /* 1 / s, the root comes below */
        if (on.norm) s = sqrtf(s);
        for (int i = 0; i < 8 && nl < 4; i++) if (on.lights[i]) {           /* turned into the space of the model */
            for (int k = 0; k < 3; k++) { L[nl][k] = s * (m[k * 4] * ldir[i][0] + m[k * 4 + 1] * ldir[i][1] + m[k * 4 + 2] * ldir[i][2]); D[nl][k] = ldiff[i][k] * f[k]; }
            nl++;
        }
        for (int k = 0; k < 3; k++) A[k] = ambient[k] * f[k] + 0.5f;
        if (!col && nl <= 2) shade2(tv, nrm, n, L, D, A, nl, amin << 24);
        else shade(tv, nrm, col, n, L, D, A, amin << 24);
    } else if (col && !on.light) {
        const uint32_t *q = (const uint32_t *)col;
        for (TV *o = tv, *e = tv + n; o < e; o++) { uint32_t c = *q++; o->c = (c & 0xff00ff00) | (c & 0xff) << 16 | (c >> 16 & 0xff); }
    } else {
        float f[3] = { 1, 1, 1 }; if (on.light) memcpy(f, ambient, 12);
        uint32_t c = pack(f[0] * color[0], f[1] * color[1], f[2] * color[2], color[3]);
        for (TV *o = tv, *e = tv + n; o < e; o++) o->c = c;
    }

    zfix = begin(textured, amin, on.cull, 3 * nt * (any & CUT ? 2 : 1));
    if (zfix < 0) return;
    if (zfix) for (int i = 0; i < n; i++) tv[i].z = zfix;
    const uint16_t *e = ix + 3 * nt; bool clip = any & CUT; uint32_t *d = out, *const d0 = d; int strips = 0;
    if (clip) load_matrix();                            /* the light has used its place */
    dc_stats.tris += nt;
    while (ix < e) {
        int i0 = ix[0], p0 = ix[1], p1 = ix[2];
        if (clip) {
            uint32_t a = codes[i0], b = codes[p0], c = codes[p1];
            if (a & b & c) { ix += 3; continue; }
            if ((a | b | c) & CUT) {
                const float *p[3] = { pos + 3 * i0, pos + 3 * p0, pos + 3 * p1 }; const TV *t3[3] = { &tv[i0], &tv[p0], &tv[p1] };
                d = (a | b | c) & 1 || zfix ? clipped(d, p, t3) : at_border(d, t3[0], t3[1], t3[2]); ix += 3;
                continue;
            }
        }
        /* a strip goes on as long as the next triangle shares the right edge */
        d = vert(d, &tv[i0]); d = vert(d, &tv[p0]);
        for (ix += 3; ix < e; ix += 3) {
            if (ix[0] != p1 || ix[1] != p0) break;
            if (clip && (codes[ix[2]] & CUT)) break;
            d = vert(d, &tv[p1]); p0 = p1; p1 = ix[2]; ix += 3;
            if (ix >= e || ix[0] != p0 || ix[1] != p1) break;
            if (clip && (codes[ix[2]] & CUT)) break;
            d = vert(d, &tv[p1]); p0 = p1; p1 = ix[2];
        }
        d = vert_last(d, &tv[p1]); strips++;
    }
    spend((d - d0) / 8, strips);
    finish(d);
}

void glEnableClientState(GLenum a) { if (a == GL_VERTEX_ARRAY) arr.pos = 1; if (a == GL_NORMAL_ARRAY) arr.nrm = 1; if (a == GL_COLOR_ARRAY) arr.col = 1; if (a == GL_TEXTURE_COORD_ARRAY) arr.uv = 1; }
void glDisableClientState(GLenum a) { if (a == GL_VERTEX_ARRAY) arr.pos = 0; if (a == GL_NORMAL_ARRAY) arr.nrm = 0; if (a == GL_COLOR_ARRAY) arr.col = 0; if (a == GL_TEXTURE_COORD_ARRAY) arr.uv = 0; }
void glVertexPointer(int n, GLenum t, int s, const void *p) { (void)n; (void)t; (void)s; a_pos = p; }
void glNormalPointer(GLenum t, int s, const void *p) { (void)t; (void)s; a_nrm = p; }
void glTexCoordPointer(int n, GLenum t, int s, const void *p) { (void)n; (void)t; (void)s; a_uv = p; }
void glColorPointer(int n, GLenum t, int s, const void *p) { (void)n; (void)t; (void)s; a_col = p; }
float DC_AllowedError(float reach) {    /* how far the points of a mesh may be off before it shows, in its own units */
    const float *m = cur(0), *p = cur(1);
    if (p[11] == 0) return 0;                           /* flat pictures and menus */
    float scale = sqrtf(m[4] * m[4] + m[5] * m[5] + m[6] * m[6]), far = -m[14] - reach * scale;
    return far > 0 ? DETAIL * (2.5f - 1.5f * pace.quality) * far / (scale * p[5] * vh * 0.5f) : 0;
}
void glDrawElements(GLenum m, int count, GLenum points, const void *ix) {       /* always triangles with short indices, the type says how many points */
    (void)m;
    draw(a_pos, arr.nrm ? a_nrm : NULL, arr.uv ? a_uv : NULL, arr.col ? a_col : NULL, points, ix, count / 3);
}

/* ---------------------------------------------------- glBegin, glEnd */
#define MAXI 1024
static float i_pos[MAXI][3], i_uv[MAXI][2], i_st[2]; static uint8_t i_col[MAXI][4]; static uint16_t i_ix[MAXI * 3][3]; static int i_n; static GLenum i_mode;
void glBegin(GLenum m) { i_mode = m; i_n = 0; }
void glTexCoord2f(float u, float v) { i_st[0] = u; i_st[1] = v; }
void glVertex3f(float x, float y, float z) {
    if (i_n >= MAXI) return;
    i_pos[i_n][0] = x; i_pos[i_n][1] = y; i_pos[i_n][2] = z; i_uv[i_n][0] = i_st[0]; i_uv[i_n][1] = i_st[1];
    for (int k = 0; k < 4; k++) i_col[i_n][k] = byte(color[k]);
    i_n++;
}
void glVertex2f(float x, float y) { glVertex3f(x, y, 0); }
static inline void tri(int n, int a, int b, int c) { i_ix[n][0] = a; i_ix[n][1] = b; i_ix[n][2] = c; }
void glEnd(void) {
    int n = 0;
    switch (i_mode) {
    case GL_TRIANGLES: for (int i = 0; i + 2 < i_n; i += 3) tri(n++, i, i + 1, i + 2); break;
    case GL_QUADS: for (int i = 0; i + 3 < i_n; i += 4) { tri(n++, i + 1, i + 2, i); tri(n++, i, i + 2, i + 3); } break;
    case GL_TRIANGLE_FAN: for (int i = 2; i < i_n; i++) tri(n++, 0, i - 1, i); break;
    case GL_QUAD_STRIP: case GL_TRIANGLE_STRIP: for (int i = 0; i + 2 < i_n; i++) if (i & 1) tri(n++, i + 1, i, i + 2); else tri(n++, i, i + 1, i + 2); break;
    default: return;                                    /* lines are only for debugging */
    }
    draw(i_pos[0], NULL, i_uv[0], i_col[0], i_n, i_ix[0], n);
}

/* A band through n pairs of points with one colour for each pair, for the marks of the wheels */
void DC_DrawBand(const float *pos, const float *rgba, int n) {
    static uint16_t ix[128][3]; static uint8_t col[130][4] __attribute__((aligned(4)));
    if (!ix[0][1]) for (int i = 0; i < 128; i++) { ix[i][0] = i + (i & 1); ix[i][1] = i + !(i & 1); ix[i][2] = i + 2; }
    while (n > 1 && rgba[3] <= 0 && rgba[7] <= 0) { n--; pos += 6; rgba += 4; }         /* what has faded */
    if (n > 65) n = 65;
    if (n < 2) return;
    for (int i = 0; i < n; i++, rgba += 4) {
        uint32_t c = pack(rgba[2], rgba[1], rgba[0], rgba[3]);          /* red comes first in memory */
        ((uint32_t *)col)[2 * i] = ((uint32_t *)col)[2 * i + 1] = c;
    }
    draw(pos, NULL, NULL, col[0], 2 * n, ix[0], 2 * n - 2);
}

/* ------------------------------------------------------- particles */
/* Smoke, sparks, snow: squares that face the screen, n places of which used says who is there. uv: the picture, left top and
 * right bottom of it at 0 and 4. The view is the current matrix, size belongs to a scale of 1. */
void DC_DrawParticles(const DC_Dot *dot, int n, const float *uv, float size, float yon) {
    static struct { float x, y, z; const DC_Dot *dot; } list[256]; int many = 0;
    if (!in_scene || !bound || !tex[bound].mem) return;
    load_matrix();
    const float *v = cur(0), *q = cur(1), one = sqrtf(v[0] * v[0] + v[4] * v[4] + v[8] * v[8]);
    const float hx = size * one * q[0] * vw * 0.5f, hy = size * one * q[5] * vh * 0.5f, back = 1 / yon;
    const float nw = near_w, x0 = cx0, x1 = cx1, y0 = cy0, y1 = cy1, reach = 1.42f * hx;
    for (const DC_Dot *e = dot + n; dot < e && many < 256; dot++) {
        float x, y, w; __builtin_prefetch(dot + 1); xform(&dot->x, &x, &y, &w);
        if (w <= nw) continue;
        float z = inverse(w), r = reach * dot->size * z;
        if (z < back || r < 0.6f) continue;
        x *= z; y *= z;
        if (x + r < x0 || x - r > x1 || y + r < y0 || y - r > y1) continue;
        list[many].x = x; list[many].y = y; list[many].z = z; list[many++].dot = dot;
    }
    if (!many) return;
    if (begin(true, 0, false, 6 * many) < 0) return;
    const float us = tex[bound].us, vs = tex[bound].vs, u0 = uv[0] * us, v0 = uv[1] * vs, u1 = uv[4] * us, v1 = uv[5] * vs;
    uint32_t *d = out, *const d0 = d; TV o[4] __attribute__((aligned(32))); int strips = 0;
    for (int i = 0; i < 4; i++) { o[i].cmd = PVR_CMD_VERTEX; o[i].c2 = 0; }
    o[0].u = o[1].u = u0; o[2].u = o[3].u = u1; o[0].v = o[2].v = v0; o[1].v = o[3].v = v1;        /* a strip: left above, left below, right above, right below */
    for (int k = 0; k < many; k++) {
        const DC_Dot *const a = list[k].dot; const float x = list[k].x, y = list[k].y, z = list[k].z, c = a->c * z, s = a->s * z, r = 1.42f * a->size * z * hy;
        const float p = c + s, m = c - s, px = p * hx, py = p * hy, mx = m * hx, my = m * hy;
        o[0].x = x - px; o[0].y = y - my; o[1].x = x - mx; o[1].y = y + py; o[2].x = x + mx; o[2].y = y - py; o[3].x = x + px; o[3].y = y + my;
        o[0].z = o[1].z = o[2].z = o[3].z = z; o[0].c = o[1].c = o[2].c = o[3].c = a->color;
        int cut = 0; if (y - r < cy0 || y + r > cy1) for (int j = 0; j < 4; j++) cut += sy * o[j].y < ey;
        if (!cut) { d = vert(d, &o[0]); d = vert(d, &o[1]); d = vert(d, &o[2]); d = vert_last(d, &o[3]); strips++; continue; }
        if (cut == 4) continue;
        static const uint8_t round[4] = { 0, 1, 3, 2 }; TV f[6] __attribute__((aligned(32))); int g = 0;     /* over the border to the picture above or below */
        for (int j = 0; j < 4; j++) {
            const TV *b = &o[round[j]], *e = &o[round[(j + 1) & 3]]; float db = sy * b->y - ey, de = sy * e->y - ey;
            if (db >= 0) f[g++] = *b;
            if ((db >= 0) != (de >= 0)) { float t = db / (db - de); TV *w = &f[g++]; *w = *b; w->x += (e->x - b->x) * t; w->y += (e->y - b->y) * t; w->u += (e->u - b->u) * t; w->v += (e->v - b->v) * t; }
        }
        for (int j = 0; j < g; j++) { const TV *w = &f[j & 1 ? (j + 1) / 2 : j ? g - j / 2 : 0]; d = j == g - 1 ? vert_last(d, w) : vert(d, w); }
        strips++;
    }
    dc_stats.tris += 2 * many;
    spend((d - d0) / 8, strips); finish(d);
}

/* ------------------------------------------------------- the ground */
/* A piece of the ground, 8 x 8 squares of 800 units. In the small pictures of three and four players those further
 * away have only 4 x 4; where such a piece begins the nearer one follows its edge, so there are no gaps. */
void DC_GroundFrom(float x, float z, bool small) { eye_x = x; eye_z = z; coarse_ok = small; reach_ok = false; }
static inline bool coarse(int row, int col) {
    float x = (col + 4) * 800.0f - eye_x, z = (row + 4) * 800.0f - eye_z;
    return coarse_ok && x * x + z * z > 11500.0f * 11500.0f;
}
void DC_DrawSuperTile(int row, int col, GLuint name) {
    extern float **gMapYCoords; extern uint8_t **gMapSplitMode;
    static float p[81][3]; static TV grid[2][81] __attribute__((aligned(32))); static uint8_t cd[81]; static bool ready; const float x0 = col * 800.0f;
    if (!ready) {
        ready = true;
        for (int k = 0; k < 2; k++) for (int n = k ? 4 : 8, r = 0; r <= n; r++) for (int c = 0; c <= n; c++) {
            TV *o = &grid[k][r * (n + 1) + c]; o->u = 0.5f / 128 + c * (127.0f / 128 / n); o->v = 0.5f / 128 + r * (127.0f / 128 / n);
            o->c = 0xffffffff; o->cmd = PVR_CMD_VERTEX; o->c2 = 0;
        }
    }
    if (!in_scene) return;
    const bool low = coarse(row, col); const int step = low ? 2 : 1, n = low ? 4 : 8, w = n + 1; TV *g = grid[low];
    bound = name; tex[bound].clamp_u = tex[bound].clamp_v = 1;
    load_matrix();
    uint32_t any; float *q = p[0];
    for (int r = 0; r <= 8; r += step) {
        const float *h = &gMapYCoords[row + r][col]; const float zz = (row + r) * 800.0f; float xx = x0;
        for (int c = 0; c <= 8; c += step) { *q++ = xx; *q++ = h[c]; *q++ = zz; xx += 800 * step; }
    }
    if (coarse_ok && !low) {
        if (coarse(row - 8, col)) for (int i = 1; i < 8; i += 2) p[i][1] = (p[i - 1][1] + p[i + 1][1]) * 0.5f;
        if (coarse(row + 8, col)) for (int i = 73; i < 80; i += 2) p[i][1] = (p[i - 1][1] + p[i + 1][1]) * 0.5f;
        if (coarse(row, col - 8)) for (int i = 9; i < 72; i += 18) p[i][1] = (p[i - 9][1] + p[i + 9][1]) * 0.5f;
        if (coarse(row, col + 8)) for (int i = 17; i < 80; i += 18) p[i][1] = (p[i - 9][1] + p[i + 9][1]) * 0.5f;
    }
    if (place(g, cd, p[0], w * w, &any)) return;
    bool blend = on.blend; on.blend = false; zfix = begin(true, 255, false, 2 * 2 * n * n); on.blend = blend;
    if (zfix < 0) return;
    uint32_t *to = out, *const to0 = to; int strips = 0; bool clip = any & CUT;
    for (int r = 0; r < n; r++) {
        const uint8_t *split = &gMapSplitMode[row + r * step][col], *k = cd + r * w; const TV *u = g + r * w, *d = u + w, *hold = NULL; int was = -1;
        for (int c = 0; c < n; c++) {
            const TV *ul = &u[c], *ur = &u[c + 1], *dl = &d[c], *dr = &d[c + 1]; int fwd = split[c * step] != 0;
            if (clip) {
                uint32_t some = (k[c] | k[c + 1] | k[c + w] | k[c + w + 1]) & CUT, both = k[c] & k[c + 1] & k[c + w] & k[c + w + 1];
                if (some || both) {
                    if (hold) { to = vert_last(to, hold); strips++; hold = NULL; }
                    was = -1;
                    if (both) continue;
                    const float *pu = p[r * w + c], *pd = pu + 3 * w;
                    const float *pa[3] = { pd, pd + 3, pu }, *pb[3] = { pd + 3, pu + 3, pu }; const TV *ta[3] = { dl, dr, ul }, *tb[3] = { dr, ur, ul };
                    const float *qa[3] = { pu + 3, pu, pd }, *qb[3] = { pd + 3, pu + 3, pd }; const TV *sa[3] = { ur, ul, dl }, *sb[3] = { dr, ur, dl };
                    if (!(some & 1)) { if (fwd) { to = at_border(to, ur, ul, dl); to = at_border(to, dr, ur, dl); } else { to = at_border(to, dl, dr, ul); to = at_border(to, dr, ur, ul); } }
                    else if (fwd) { to = clipped(to, qa, sa); to = clipped(to, qb, sb); } else { to = clipped(to, pa, ta); to = clipped(to, pb, tb); }
                    dc_stats.tris += 2;
                    continue;
                }
            }
            if (was < 0) { to = vert(to, fwd ? ul : dl); to = vert(to, fwd ? dl : ul); }
            else { to = vert(to, hold); if (was != fwd) to = vert(to, fwd ? dl : ul); }
            to = vert(to, fwd ? ur : dr); hold = fwd ? dr : ur; was = fwd; dc_stats.tris += 2;
        }
        if (hold) { to = vert_last(to, hold); strips++; }
    }
    spend((to - to0) / 8, strips);
    finish(to);
}

/* ------------------------------------------------------------- state */
static bool *flag(GLenum c) {
    static bool none;
    switch (c) {
    case GL_TEXTURE_2D: return &on.tex; case GL_BLEND: return &on.blend; case GL_DEPTH_TEST: return &on.depth; case GL_CULL_FACE: return &on.cull;
    case GL_LIGHTING: return &on.light; case GL_FOG: return &on.fog; case GL_NORMALIZE: return &on.norm; case GL_ALPHA_TEST: return &on.alpha; case GL_COLOR_MATERIAL: return &on.colmat;
    default: return c >= GL_LIGHT0 && c < GL_LIGHT0 + 8 ? &on.lights[c - GL_LIGHT0] : &none;
    }
}
void glEnable(GLenum c) { *flag(c) = true; }
void glDisable(GLenum c) { *flag(c) = false; }
GLboolean glIsEnabled(GLenum c) { return *flag(c); }
static struct { typeof(on) on; float color[4]; GLenum src, dst; bool zwrite; } saved[32];
void DC_SaveState(int i) { typeof(&saved[0]) s = &saved[i & 31]; s->on = on; for (int k = 0; k < 4; k++) s->color[k] = color[k]; s->src = bsrc; s->dst = bdst; s->zwrite = zwrite; }
void DC_RestoreState(int i) { typeof(&saved[0]) s = &saved[i & 31]; on = s->on; for (int k = 0; k < 4; k++) color[k] = s->color[k]; bsrc = s->src; bdst = s->dst; zwrite = s->zwrite; }
void glColor4f(float r, float g, float b, float a) { color[0] = r; color[1] = g; color[2] = b; color[3] = a; }
void glColor3f(float r, float g, float b) { glColor4f(r, g, b, 1); }
void glColor4fv(const float *c) { glColor4f(c[0], c[1], c[2], c[3]); }
void glBlendFunc(GLenum s, GLenum d) { bsrc = s; bdst = d; }
void glAlphaFunc(GLenum f, float v) { (void)v; afunc = f; }
void glDepthMask(GLboolean f) { zwrite = f; }
void glLightModelfv(GLenum p, const float *v) { if (p == GL_LIGHT_MODEL_AMBIENT) memcpy(ambient, v, 12); }
void glLightfv(GLenum l, GLenum p, const float *v) {
    int i = l - GL_LIGHT0;
    if (i < 0 || i >= 8) return;
    if (p == GL_DIFFUSE) memcpy(ldiff[i], v, 12);
    if (p == GL_POSITION) { const float *m = cur(0); for (int k = 0; k < 3; k++) ldir[i][k] = m[k] * v[0] + m[k + 4] * v[1] + m[k + 8] * v[2]; }
}
void glGetFloatv(GLenum p, float *o) { if (p == GL_CURRENT_COLOR) memcpy(o, color, 16); }
void glGetIntegerv(GLenum p, int *o) { *o = p == GL_BLEND_SRC ? (int)bsrc : p == GL_BLEND_DST ? (int)bdst : p == GL_MAX_TEXTURE_SIZE ? 1024 : 0; }
void glGetBooleanv(GLenum p, GLboolean *o) { *o = p == GL_DEPTH_WRITEMASK ? zwrite : 0; }
const GLubyte *glGetString(GLenum n) { return (const GLubyte *)(n == GL_VENDOR ? "NEC" : n == GL_RENDERER ? "PowerVR 2" : "1.1"); }

/* ------------------------------------------------------------- frame */
static float bg[3];
void glClearColor(float r, float g, float b, float a) { (void)a; bg[0] = r; bg[1] = g; bg[2] = b; }
void glClear(GLbitfield b) {
    (void)b;
    if (in_scene) return;
    pvr_wait_ready(); pace.from = timer_us_gettime64();
    pvr_set_bg_color(bg[0], bg[1], bg[2]);
    pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY);
    ptpos = ptbuf; trpos = trbuf; have[0] = have[1] = have[2] = false; clip_have[0] = clip_have[1] = clip_have[2] = -1; phase = 0; in_scene = true;
    dc_stats.tris = 0;
}
void dc_gl_swap(void) {
    if (!in_scene) return;
    pvr_list_finish();
    pvr_list_begin(PVR_LIST_PT_POLY); if (ptpos > ptbuf) pvr_prim(ptbuf, ptpos - ptbuf); pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY); if (trpos > trbuf) pvr_prim(trbuf, trpos - trbuf);
    keep_pace();
    pvr_list_finish();                                  /* the last list: the chip begins to draw */
    pvr_scene_finish(); in_scene = false;
    if (chip_used > CHIP_MAX * 7 / 8) dc_far = dc_far > 0.5f ? dc_far * 0.94f : 0.5f;
    else if (chip_used < CHIP_MAX * 3 / 4 && dc_far < 1) dc_far = dc_far < 0.99f ? dc_far + 0.01f : 1;
#ifdef CM_STATS
    if (chip_used > dc_stats.spent) dc_stats.spent = chip_used;
    if (dc_far * 100 < dc_stats.far || !dc_stats.far) dc_stats.far = dc_far * 100;
#endif
    chip_used = 0;
#if CM_STATS > 1
    count_all();
#endif
#ifdef CM_STATS
    { static int n, h[8], half; h[pace.steps > 7 ? 7 : pace.steps]++; half += pace.every == 2; if (++n % 300 == 0) { printf("GAPS"); for (int i = 0; i < 8; i++) printf(" %d", h[i]); printf(" of these at 30: %d quality %d load %d\n", half, (int)(pace.quality * 100), (int)(pace.load * 100)); memset(h, 0, sizeof h); half = 0; } }
#endif
    dc_stats.pt = ptpos - ptbuf; dc_stats.tr = trpos - trbuf;
}
void dc_gl_init(void) {
    pvr_init_params_t p = { .opb_sizes = { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 },
        .vertex_buf_size = CHIP_MAX, .autosort_disabled = 1, .opb_overflow_count = 1 };
    pvr_init(&p); vblank_handler_add(on_blank, NULL);
    for (int i = 0; i < MAXV; i++) { tv[i].cmd = PVR_CMD_VERTEX; tv[i].c2 = 0; }
    pvr_set_zclip(FAR_Z / 100);                         /* the plane behind everything */
    PVR_SET(PVR_PT_ALPHA_REF, 0x60);
    for (int m = 0; m < 2; m++) { mode = m; glLoadIdentity(); }
    mode = 0; glViewport(0, 0, SCREEN_W, SCREEN_H);
    printf("CM %lu KB of video memory for textures\n", (unsigned long)pvr_mem_available() / 1024);
}
