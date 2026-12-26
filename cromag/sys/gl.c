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
#include "dc.h"

#define SCREEN_W 640
#define SCREEN_H 480
#define FAR_Z 1e-7f                                     /* what is drawn before the 3D scene without a depth test */

typedef struct { float x, y, z, u, v; uint32_t c; uint32_t code; float w; } TV;
typedef struct { float x, y, w, u, v, c[4]; } CV;
typedef struct { pvr_ptr_t mem; uint32_t fmt; uint16_t tw, th; float us, vs; uint8_t alpha, clamp_u, clamp_v, nearest, used, mip; } Tex;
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
static float cx0, cx1, cy0, cy1; static uint32_t clipmask;
static int phase;                                       /* 0 background, 1 scene, 2 on top of everything */
static bool in_scene;
DC_Stats dc_stats;

/* ------------------------------------------------------------ output */
#define PTMAX (320 * 1024)
#define TRMAX (640 * 1024)
static uint8_t ptbuf[PTMAX] __attribute__((aligned(32))), trbuf[TRMAX] __attribute__((aligned(32)));
static uint8_t *ptpos, *trpos, *outpos, *outend;
static bool direct;                                     /* to the chip, not into memory */
static pvr_poly_hdr_t last[3]; static bool have[3];

static inline void put32(const uint32_t *s) {
    if (direct) {
        uint32_t *d = pvr_dr_target();
        d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; d[4] = s[4]; d[5] = s[5]; d[6] = s[6]; d[7] = s[7];
        pvr_dr_commit(d);
    } else if (outpos < outend) { memcpy(outpos, s, 32); outpos += 32; }
    else dc_stats.lost++;
}
static inline void vert(const TV *t, uint32_t cmd) {
    if (direct) {
        pvr_vertex_t *d = pvr_dr_target();
        d->flags = cmd; d->x = t->x; d->y = t->y; d->z = t->z; d->u = t->u; d->v = t->v; d->argb = t->c; d->oargb = 0;
        pvr_dr_commit(d);
        return;
    }
    if (outpos >= outend) { dc_stats.lost++; return; }
    pvr_vertex_t *d = (pvr_vertex_t *)outpos; outpos += 32;
    d->flags = cmd; d->x = t->x; d->y = t->y; d->z = t->z; d->u = t->u; d->v = t->v; d->argb = t->c; d->oargb = 0;
}

/* ---------------------------------------------------------- matrices */
static inline float *cur(int m) { return mats[m][top[m]]; }
static M4 screen_m; static bool screen_ok; static float near_w;

static void mul(float *o, const float *a, const float *b) {     /* o = a * b, b is applied first */
    mat_load((const matrix_t *)a); mat_apply((const matrix_t *)b); mat_store((matrix_t *)o);
}
void glMatrixMode(GLenum m) { mode = m == GL_PROJECTION; }
void glLoadMatrixf(const float *m) { memcpy(cur(mode), m, 64); screen_ok = false; }
void glLoadIdentity(void) { static const float i[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; glLoadMatrixf(i); }
void glMultMatrixf(const float *m) { M4 t; memcpy(t, m, 64); mul(cur(mode), cur(mode), t); screen_ok = false; }
void glPushMatrix(void) { if (top[mode] < STACK - 1) { memcpy(mats[mode][top[mode] + 1], cur(mode), 64); top[mode]++; } }
void glPopMatrix(void) { if (top[mode] > 0) top[mode]--; screen_ok = false; }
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
    clipmask = 1 | (cx0 > 0 ? 2 : 0) | (cx1 < SCREEN_W ? 4 : 0) | (cy0 > 0 ? 8 : 0) | (cy1 < SCREEN_H ? 16 : 0);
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
        if (tex[k].mem) { pvr_wait_render_done(); pvr_mem_free(tex[k].mem); }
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
void DC_TexImage(const DC_Texture *h) {
    Tex *t = &tex[bound];
    if (!bound || !DC_IsTexture(h)) { printf("CM not a texture\n"); return; }
    if (t->mem) pvr_mem_free(t->mem);
    t->fmt = h->fmt; t->tw = h->tw; t->th = h->th; t->alpha = h->alpha; t->mip = h->fmt >> 31;
    t->us = h->scaled ? 1 : (float)h->w / h->tw; t->vs = h->scaled ? 1 : (float)h->h / h->th;
    t->mem = pvr_mem_malloc((h->size + 31) & ~31);
    if (!t->mem) { printf("CM no video memory for %dx%d, %lu bytes, %lu free\n", h->w, h->h, (unsigned long)h->size, (unsigned long)pvr_mem_available()); return; }
    pvr_txr_load(h + 1, t->mem, h->size);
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
/* Chooses the list and writes the header if it differs from the one before. Returns the fixed depth or 0. */
static float begin(bool textured, uint32_t amin, bool cull) {
    const Tex *t = textured ? &tex[bound] : NULL;
    bool plain = bsrc == GL_SRC_ALPHA && bdst == GL_ONE_MINUS_SRC_ALPHA, blend = on.blend, holes = false;
    int kind = t ? t->alpha : A_NONE; float fixed = 0;
    if (blend && plain && amin == 255 && kind != A_SOFT) blend = false;
    if (!blend && kind != A_NONE && on.alpha) holes = true;
    if (afunc == GL_EQUAL && on.alpha && amin == 255) { blend = false; holes = kind != A_NONE; }
    if (on.depth) { if (!phase) phase = 1; }
    else { if (phase) phase = 2; else fixed = FAR_Z; }
    int list = blend || phase == 2 ? 2 : holes ? (on.depth ? 1 : 2) : 0;

    pvr_poly_cxt_t c;
    int pl = list == 2 ? PVR_LIST_TR_POLY : list == 1 ? PVR_LIST_PT_POLY : PVR_LIST_OP_POLY;
    if (t && t->mem) {
        pvr_poly_cxt_txr(&c, pl, t->fmt & 0x7fffffff, t->tw, t->th, t->mem, t->nearest ? PVR_FILTER_NEAREST : PVR_FILTER_BILINEAR);
        c.txr.mipmap = t->mip; c.txr.env = list ? PVR_TXRENV_MODULATEALPHA : PVR_TXRENV_MODULATE; c.txr.alpha = kind == A_NONE;
        c.txr.uv_clamp = t->clamp_u ? (t->clamp_v ? PVR_UVCLAMP_UV : PVR_UVCLAMP_U) : t->clamp_v ? PVR_UVCLAMP_V : PVR_UVCLAMP_NONE;
    } else pvr_poly_cxt_col(&c, pl);
    c.gen.culling = cull ? PVR_CULLING_CW : PVR_CULLING_NONE;
    c.gen.alpha = list != 0;
    c.depth.comparison = !on.depth && !fixed ? PVR_DEPTHCMP_ALWAYS : PVR_DEPTHCMP_GEQUAL;
    c.depth.write = on.depth && zwrite && !(list == 2 && kind == A_SOFT) ? PVR_DEPTHWRITE_ENABLE : PVR_DEPTHWRITE_DISABLE;
    if (list == 2) {
        c.blend.src = blend ? blend_of(bsrc, true) : holes ? PVR_BLEND_SRCALPHA : PVR_BLEND_ONE;
        c.blend.dst = blend ? blend_of(bdst, false) : holes ? PVR_BLEND_INVSRCALPHA : PVR_BLEND_ZERO;
    } else if (list == 1) { c.blend.src = PVR_BLEND_SRCALPHA; c.blend.dst = PVR_BLEND_INVSRCALPHA; }
    direct = list == 0;
    if (list) { outpos = list == 1 ? ptpos : trpos; outend = list == 1 ? ptbuf + PTMAX : trbuf + TRMAX; }
    pvr_poly_hdr_t h; memset(&h, 0, sizeof h); pvr_poly_compile(&h, &c);
    if (!have[list] || memcmp(&h, &last[list], 32)) { put32((const uint32_t *)&h); last[list] = h; have[list] = true; }
    return fixed;
}
static inline void finish(void) { if (!direct) { if (outend == ptbuf + PTMAX) ptpos = outpos; else trpos = outpos; } }

/* --------------------------------------------------------- triangles */
#define VERT PVR_CMD_VERTEX
#define LAST PVR_CMD_VERTEX_EOL
#define MAXV 4096
static TV tv[MAXV];
static float zfix;

static inline uint32_t code_of(float x, float y, float w) {
    return (w < near_w) | (x < cx0 * w) << 1 | (x > cx1 * w) << 2 | (y < cy0 * w) << 3 | (y > cy1 * w) << 4;
}
static inline int byte(float f) { int i = (int)(f * 255.0f + 0.5f); return i < 0 ? 0 : i > 255 ? 255 : i; }
static inline uint32_t pack(float r, float g, float b, float a) { return byte(a) << 24 | byte(r) << 16 | byte(g) << 8 | byte(b); }

static inline float dist(const CV *v, int plane) {
    switch (plane) {
    case 0: return v->w - near_w;
    case 1: return v->x - cx0 * v->w;
    case 2: return cx1 * v->w - v->x;
    case 3: return v->y - cy0 * v->w;
    default: return cy1 * v->w - v->y;
    }
}
static void clipped(const float *const p[3], const TV *const t[3], uint32_t codes) {
    CV a[12], b[12], *in = a, *out = b; int n = 3;
    for (int i = 0; i < 3; i++) {
        xform(p[i], &a[i].x, &a[i].y, &a[i].w); a[i].u = t[i]->u; a[i].v = t[i]->v;
        for (int k = 0; k < 4; k++) a[i].c[k] = t[i]->c >> (k * 8) & 255;
    }
    for (int plane = 0; plane < 5 && n >= 3; plane++) {
        if (plane && !(codes >> plane & 1)) continue;
        if (!plane && !(codes & 1)) continue;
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
    if (n < 3) return;
    for (int i = 0; i < n; i++) {
        const CV *v = &in[i & 1 ? (i + 1) / 2 : i ? n - i / 2 : 0]; TV o; float z = 1 / v->w;
        o.x = v->x * z; o.y = v->y * z; o.z = zfix ? zfix : z; o.u = v->u; o.v = v->v;
        o.c = (uint32_t)v->c[3] << 24 | (uint32_t)v->c[2] << 16 | (uint32_t)v->c[1] << 8 | (uint32_t)v->c[0];
        vert(&o, i == n - 1 ? LAST : VERT);
    }
}

static void draw(const float *pos, const float *nrm, const float *uv, const uint8_t *col, int n, const uint16_t *ix, int nt) {
    if (!in_scene || nt <= 0 || n <= 0) return;
    if (n > MAXV) { printf("CM %d points are too many\n", n); return; }
    bool textured = on.tex && uv && bound; const Tex *t = &tex[bound];
    float us = textured ? t->us : 1, vs = textured ? t->vs : 1;
    if (!col && on.blend && color[3] <= 0) return;
    load_matrix();

    /* the lights, turned into the space of the model */
    int nl = 0; float L[4][3], D[4][3], A[3] = { 0, 0, 0 };
    if (on.light) {
        const float *m = cur(0); float s = 1;
        if (on.norm) { s = m[4] * m[4] + m[5] * m[5] + m[6] * m[6]; s = s > 0 ? 1 / sqrtf(s) : 1; }
        for (int i = 0; i < 8 && nl < 4; i++) if (on.lights[i]) {
            for (int k = 0; k < 3; k++) { L[nl][k] = s * (m[k * 4] * ldir[i][0] + m[k * 4 + 1] * ldir[i][1] + m[k * 4 + 2] * ldir[i][2]); D[nl][k] = ldiff[i][k]; }
            nl++;
        }
        for (int k = 0; k < 3; k++) A[k] = ambient[k];
    }
    uint32_t all = 31, any = 0, amin = 255, amax = 0, flat = 0;
    if (!col) { amin = amax = byte(color[3]); if (!on.light) flat = pack(color[0], color[1], color[2], color[3]); }
    for (int i = 0; i < n; i++) {
        TV *o = &tv[i]; float x, y, w;
        __builtin_prefetch(o + 2);
        xform(pos, &x, &y, &w); pos += 3;
        uint32_t c = code_of(x, y, w); o->code = c; all &= c; any |= c;
        if (!(c & 1)) { float z = inverse(w); o->x = x * z; o->y = y * z; o->z = z; }
        if (textured) { o->u = uv[0] * us; o->v = uv[1] * vs; uv += 2; } else o->u = o->v = 0;
        if (on.light) {
            float r = A[0], g = A[1], b = A[2], nx = 0, ny = 0, nz = 1;
            if (nrm) { nx = nrm[0]; ny = nrm[1]; nz = nrm[2]; nrm += 3; }
            for (int k = 0; k < nl; k++) {
                float d = nx * L[k][0] + ny * L[k][1] + nz * L[k][2];
                if (d > 0) { r += d * D[k][0]; g += d * D[k][1]; b += d * D[k][2]; }
            }
            if (col) { o->c = pack(r * col[0] * (1 / 255.0f), g * col[1] * (1 / 255.0f), b * col[2] * (1 / 255.0f), 0) | (uint32_t)col[3] << 24; }
            else o->c = pack(r * color[0], g * color[1], b * color[2], 0) | amin << 24;
        } else o->c = col ? (uint32_t)col[3] << 24 | (uint32_t)col[0] << 16 | (uint32_t)col[1] << 8 | col[2] : flat;
        if (col) { uint32_t a = col[3]; if (a < amin) amin = a; if (a > amax) amax = a; col += 4; }
    }
    if (all) return;                                    /* outside */
    if (on.blend && !amax) return;
    zfix = begin(textured, amin, on.cull);
    if (zfix) for (int i = 0; i < n; i++) tv[i].z = zfix;
    const float *base = pos - 3 * n;
    const uint16_t *e = ix + 3 * nt; bool clip = any & clipmask;
    dc_stats.tris += nt;
    while (ix < e) {
        const TV *a = &tv[ix[0]], *b = &tv[ix[1]], *c = &tv[ix[2]];
        if (clip) {
            if (a->code & b->code & c->code) { ix += 3; continue; }
            uint32_t some = (a->code | b->code | c->code) & clipmask;
            if (some) {
                const float *p[3] = { base + 3 * ix[0], base + 3 * ix[1], base + 3 * ix[2] }; const TV *t3[3] = { a, b, c };
                clipped(p, t3, some); ix += 3;
                continue;
            }
        }
        /* a strip goes on as long as the next triangle shares the right edge */
        vert(a, VERT); vert(b, VERT);
        int p0 = ix[1], p1 = ix[2]; bool odd = true; ix += 3;
        for (; ix < e; ix += 3, odd = !odd) {
            if (odd ? ix[0] != p1 || ix[1] != p0 : ix[0] != p0 || ix[1] != p1) break;
            if (clip && (tv[ix[2]].code & clipmask)) break;
            vert(&tv[p1], VERT); p0 = p1; p1 = ix[2];
        }
        vert(&tv[p1], LAST);
    }
    finish();
}

void glEnableClientState(GLenum a) { if (a == GL_VERTEX_ARRAY) arr.pos = 1; if (a == GL_NORMAL_ARRAY) arr.nrm = 1; if (a == GL_COLOR_ARRAY) arr.col = 1; if (a == GL_TEXTURE_COORD_ARRAY) arr.uv = 1; }
void glDisableClientState(GLenum a) { if (a == GL_VERTEX_ARRAY) arr.pos = 0; if (a == GL_NORMAL_ARRAY) arr.nrm = 0; if (a == GL_COLOR_ARRAY) arr.col = 0; if (a == GL_TEXTURE_COORD_ARRAY) arr.uv = 0; }
void glVertexPointer(int n, GLenum t, int s, const void *p) { (void)n; (void)t; (void)s; a_pos = p; }
void glNormalPointer(GLenum t, int s, const void *p) { (void)t; (void)s; a_nrm = p; }
void glTexCoordPointer(int n, GLenum t, int s, const void *p) { (void)n; (void)t; (void)s; a_uv = p; }
void glColorPointer(int n, GLenum t, int s, const void *p) { (void)n; (void)t; (void)s; a_col = p; }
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

/* ------------------------------------------------------- the ground */
void DC_DrawSuperTile(int row, int col, GLuint name) {
    extern float **gMapYCoords; extern uint8_t **gMapSplitMode;
    static float p[9][9][3]; static TV g[9][9];
    if (!in_scene) return;
    bound = name; tex[bound].clamp_u = tex[bound].clamp_v = 1;
    load_matrix();
    uint32_t all = 31, any = 0;
    for (int r = 0; r < 9; r++) {
        const float *h = &gMapYCoords[row + r][col];
        for (int c = 0; c < 9; c++) {
            float *q = p[r][c], x, y, w; TV *o = &g[r][c];
            q[0] = (col + c) * 800.0f; q[1] = h[c]; q[2] = (row + r) * 800.0f;
            xform(q, &x, &y, &w);
            uint32_t k = code_of(x, y, w); o->code = k; all &= k; any |= k;
            if (!(k & 1)) { float z = inverse(w); o->x = x * z; o->y = y * z; o->z = z; }
            o->u = 0.5f / 128 + c * (127.0f / 128 / 8); o->v = 0.5f / 128 + r * (127.0f / 128 / 8); o->c = 0xffffffff;
        }
    }
    if (all) return;
    bool blend = on.blend; on.blend = false; zfix = begin(true, 255, false); on.blend = blend;
    bool clip = any & clipmask;
    for (int r = 0; r < 8; r++) {
        const uint8_t *split = &gMapSplitMode[row + r][col]; const TV *u = g[r], *d = g[r + 1], *hold = NULL; int was = -1;
        for (int c = 0; c < 8; c++) {
            const TV *ul = &u[c], *ur = &u[c + 1], *dl = &d[c], *dr = &d[c + 1]; int fwd = split[c] != 0;
            if (clip) {
                uint32_t some = (ul->code | ur->code | dl->code | dr->code) & clipmask, both = ul->code & ur->code & dl->code & dr->code;
                if (some || both) {
                    if (hold) { vert(hold, LAST); hold = NULL; }
                    was = -1;
                    if (both) continue;
                    const float *pu = p[r][c], *pd = p[r + 1][c];
                    const float *pa[3] = { pd, pd + 3, pu }, *pb[3] = { pd + 3, pu + 3, pu }; const TV *ta[3] = { dl, dr, ul }, *tb[3] = { dr, ur, ul };
                    const float *qa[3] = { pu + 3, pu, pd }, *qb[3] = { pd + 3, pu + 3, pd }; const TV *sa[3] = { ur, ul, dl }, *sb[3] = { dr, ur, dl };
                    if (fwd) { clipped(qa, sa, some); clipped(qb, sb, some); } else { clipped(pa, ta, some); clipped(pb, tb, some); }
                    dc_stats.tris += 2;
                    continue;
                }
            }
            if (was < 0) { vert(fwd ? ul : dl, VERT); vert(fwd ? dl : ul, VERT); }
            else { vert(hold, VERT); if (was != fwd) vert(fwd ? dl : ul, VERT); }
            vert(fwd ? ur : dr, VERT); hold = fwd ? dr : ur; was = fwd; dc_stats.tris += 2;
        }
        if (hold) vert(hold, LAST);
    }
    finish();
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
    pvr_wait_ready();
    pvr_set_bg_color(bg[0], bg[1], bg[2]);
    pvr_scene_begin(); pvr_list_begin(PVR_LIST_OP_POLY);
    ptpos = ptbuf; trpos = trbuf; have[0] = have[1] = have[2] = false; phase = 0; in_scene = true;
    dc_stats.tris = 0;
}
void dc_gl_swap(void) {
    if (!in_scene) return;
    pvr_list_finish();
    pvr_list_begin(PVR_LIST_PT_POLY); if (ptpos > ptbuf) pvr_prim(ptbuf, ptpos - ptbuf); pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY); if (trpos > trbuf) pvr_prim(trbuf, trpos - trbuf); pvr_list_finish();
    pvr_scene_finish(); in_scene = false;
    dc_stats.pt = ptpos - ptbuf; dc_stats.tr = trpos - trbuf;
}
void dc_gl_init(void) {
    pvr_init_params_t p = { .opb_sizes = { PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 },
        .vertex_buf_size = 1100 * 1024, .autosort_disabled = 1, .opb_overflow_count = 1 };
    pvr_init(&p);
    pvr_set_zclip(FAR_Z / 100);                         /* the plane behind everything */
    PVR_SET(PVR_PT_ALPHA_REF, 0x60);
    for (int m = 0; m < 2; m++) { mode = m; glLoadIdentity(); }
    mode = 0; glViewport(0, 0, SCREEN_W, SCREEN_H);
    printf("CM %lu KB of video memory for textures\n", (unsigned long)pvr_mem_available() / 1024);
}
