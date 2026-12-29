/* The OpenGL subset of qrx/qgl.h. The program's thread transforms, lights and clips its vertices
 * into a list of PowerVR primitives; the desktop's thread hands finished lists to the tile
 * accelerator and lets the PowerVR render them into the window's texture. */
#include "kernel.h"
#include "qrx/qgl.h"
#include <dc/pvr.h>
#include <math.h>
#include <malloc.h>
#include <string.h>

typedef float M4[16];                                   /* column major, as in OpenGL */
typedef struct { pvr_vertex_t *v; int n, cap; } List;
typedef struct Tex { struct Tex *next; GLuint id; pvr_ptr_t mem; int w, h, fmt, filter, clamp, alpha; int free_at; } Tex;
typedef struct { float x, y, z, w, u, v; float c[4]; } Vtx;
typedef struct { const uint8_t *p; int size, type, stride, on; } Arr;
typedef struct Ctx {
    struct Ctx *next;
    QProc *proc;
    QWin *win;
    void *tex;
    int w, h, vx, vy, vw, vh;
    M4 stack[2][20], mvp;
    int sp[2], mode, dirty;
    float col[4], n[3], uv[2], clear[4], bg[4];
    struct { float amb[4], dif[4], pos[4]; int on; } light[2];
    float model_amb[4], mat_amb[4], mat_dif[4];
    int lighting, colmat, depth, dmask, dfunc, blend, bsrc, bdst, cull, cullback, ccw, tex2d, flat;
    Tex *texs, *cur;
    GLuint next_id;
    GLenum prim, err;
    Vtx pv[4], first;
    int np, odd;
    List l[2][2];                                       /* [frame][opaque, translucent] */
    int fill;                                           /* the frame the program writes */
    volatile int pending;                               /* the other one waits for the PowerVR */
    int hdr_ok[2];
    semaphore_t done;
    Arr av, an, ac, at;
} Ctx;
static Ctx *ctxs;
#define MAXPRIMS 10000

static Ctx *cur(void)
{
    QProc *p = proc_current();
    Ctx *c;
    static Ctx none;                                    /* calls without a window do no harm */
    for (c = ctxs; c; c = c->next) if (c->proc == p) return c;
    return &none;
}
static void ident(M4 m) { memset(m, 0, sizeof(M4)); m[0] = m[5] = m[10] = m[15] = 1; }
static void mul(M4 r, const M4 a, const M4 b)
{
    M4 t;
    int i, j;
    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++)
        t[i * 4 + j] = a[j] * b[i * 4] + a[4 + j] * b[i * 4 + 1] + a[8 + j] * b[i * 4 + 2] + a[12 + j] * b[i * 4 + 3];
    memcpy(r, t, sizeof t);
}
int qglOpen(QWin *w, int width, int height)
{
    Ctx *c = calloc(1, sizeof *c);
    if (!c) return 0;
    if (width > QRX_SCREEN_W) width = QRX_SCREEN_W;
    if (height > QRX_SCREEN_H) height = QRX_SCREEN_H;
    qrx_lock();
    c->tex = sheet_alloc(width, height);
    if (!c->tex) { qrx_unlock(); free(c); return 0; }
    c->proc = proc_current(); c->win = w;
    c->w = c->vw = width; c->h = c->vh = height;
    ident(c->stack[0][0]); ident(c->stack[1][0]);
    c->col[0] = c->col[1] = c->col[2] = c->col[3] = 1; c->n[2] = 1;
    c->model_amb[0] = c->model_amb[1] = c->model_amb[2] = 0.2f;
    c->mat_amb[0] = c->mat_amb[1] = c->mat_amb[2] = 0.2f;
    c->mat_dif[0] = c->mat_dif[1] = c->mat_dif[2] = 0.8f; c->mat_dif[3] = 1;
    c->light[0].dif[0] = c->light[0].dif[1] = c->light[0].dif[2] = 1; c->light[0].pos[2] = c->light[1].pos[2] = 1;
    c->dmask = 1; c->dfunc = GL_LESS; c->bsrc = GL_ONE; c->bdst = GL_ZERO; c->cullback = 1; c->ccw = 1;
    c->dirty = 1; c->next_id = 1;
    sem_init(&c->done, 0);
    c->next = ctxs; ctxs = c;
    qrx_unlock();
    return 1;
}
static void drop(Ctx *c)                                /* the window list is locked */
{
    Ctx **pp;
    Tex *t;
    int i;
    for (pp = &ctxs; *pp; pp = &(*pp)->next) if (*pp == c) { *pp = c->next; break; }
    if (c->win && c->win->gl == c->tex) c->win->gl = NULL;
    video_free_later(c->tex);
    pvr_wait_render_done();
    while ((t = c->texs)) { c->texs = t->next; if (t->mem) pvr_mem_free(t->mem); free(t); }
    for (i = 0; i < 4; i++) free(c->l[i >> 1][i & 1].v);
    sem_destroy(&c->done);
    free(c);
}
void qglClose(void)
{
    QProc *p = proc_current();
    Ctx *c;
    qrx_lock();
    for (c = ctxs; c; c = c->next) if (c->proc == p) { drop(c); break; }
    qrx_unlock();
}
void qgl_proc_gone(QProc *p)
{
    Ctx *c, *n;
    qrx_lock();
    for (c = ctxs; c; c = n) { n = c->next; if (c->proc == p) drop(c); }
    qrx_unlock();
}
void qgl_window_gone(QWin *w)
{
    Ctx *c;
    for (c = ctxs; c; c = c->next) if (c->win == w) { c->win = NULL; if (c->pending) { c->pending = 0; sem_signal(&c->done); } }
}
void qglSwap(void)
{
    Ctx *c = cur();
    if (!c->win) { qrx_sleep(10); return; }
    qrx_lock();
    if (c->pending) {
        qrx_unlock();
        while (c->pending && !qrx_broken()) sem_wait_timed(&c->done, 100);
        qrx_lock();
    }
    memcpy(c->bg, c->clear, sizeof c->bg);
    c->fill ^= 1;
    c->l[c->fill][0].n = c->l[c->fill][1].n = 0;
    c->hdr_ok[0] = c->hdr_ok[1] = 0;
    c->pending = 1;
    qrx_unlock();
    video_dirty();
}
int qgl_pending(void)
{
    Ctx *c;
    for (c = ctxs; c; c = c->next) if (c->pending) return 1;
    return 0;
}
/* On the desktop's thread. Several programs take turns; each scene needs the accelerator alone. */
int qgl_render(void)
{
    Ctx *c;
    int n = 0, i, f;
    qrx_lock();
    for (c = ctxs; c; c = c->next) {
        if (!c->pending || !c->win) continue;
        if (n && pvr_wait_ready() < 0) break;
        f = c->fill ^ 1;
        pvr_set_bg_color(c->bg[0], c->bg[1], c->bg[2]);
        if (pvr_scene_begin_rtt(c->tex, c->w, c->h, SHEET_PITCH) == 0) {
            for (i = 0; i < 2; i++) {
                List *l = &c->l[f][i];
                pvr_list_begin(i ? PVR_LIST_TR_POLY : PVR_LIST_OP_POLY);
                if (l->n) pvr_prim(l->v, l->n * 32);
                pvr_list_finish();
            }
            pvr_scene_finish();
        }
        c->win->gl = c->tex; c->win->gl_w = c->w; c->win->gl_h = c->h;
        c->pending = 0;
        sem_signal(&c->done);
        n++;
    }
    pvr_set_bg_color(0.06f, 0.09f, 0.16f);
    qrx_unlock();
    return n;
}

/* ------------------------------------------------------------------ vertices */
static int blendf(int f)
{
    switch (f) {
    case GL_ZERO: return PVR_BLEND_ZERO;
    case GL_SRC_ALPHA: return PVR_BLEND_SRCALPHA;
    case GL_ONE_MINUS_SRC_ALPHA: return PVR_BLEND_INVSRCALPHA;
    case GL_DST_ALPHA: return PVR_BLEND_DESTALPHA;
    case GL_ONE_MINUS_DST_ALPHA: return PVR_BLEND_INVDESTALPHA;
    case GL_SRC_COLOR: case GL_DST_COLOR: return PVR_BLEND_DESTCOLOR;
    case GL_ONE_MINUS_SRC_COLOR: case GL_ONE_MINUS_DST_COLOR: return PVR_BLEND_INVDESTCOLOR;
    default: return PVR_BLEND_ONE;
    }
}
static pvr_vertex_t *room(Ctx *c, int li, int n)
{
    List *l = &c->l[c->fill][li];
    if (l->n + n > l->cap) {
        int cap = l->cap ? l->cap * 2 : 512;
        pvr_vertex_t *v;
        while (cap < l->n + n) cap *= 2;
        if (l->n + n > MAXPRIMS) return NULL;
        v = memalign(32, cap * sizeof *v);
        if (!v) { c->err = GL_OUT_OF_MEMORY; return NULL; }
        if (l->n) memcpy(v, l->v, l->n * sizeof *v);
        free(l->v);
        l->v = v; l->cap = cap;
    }
    l->n += n;
    return l->v + l->n - n;
}
static int header(Ctx *c)
{
    static const uint8_t depth[8] = { PVR_DEPTHCMP_NEVER, PVR_DEPTHCMP_GREATER, PVR_DEPTHCMP_EQUAL, PVR_DEPTHCMP_GEQUAL,
                                      PVR_DEPTHCMP_LESS, PVR_DEPTHCMP_NOTEQUAL, PVR_DEPTHCMP_LEQUAL, PVR_DEPTHCMP_ALWAYS };
    int li = c->blend ? 1 : 0, list = li ? PVR_LIST_TR_POLY : PVR_LIST_OP_POLY;
    pvr_poly_cxt_t x;
    pvr_poly_hdr_t *h;
    Tex *t = c->tex2d ? c->cur : NULL;
    if (c->hdr_ok[li]) return li;
    if (t && t->mem) {
        pvr_poly_cxt_txr(&x, list, t->fmt | PVR_TXRFMT_TWIDDLED, t->w, t->h, t->mem, t->filter);
        x.txr.env = PVR_TXRENV_MODULATEALPHA;
        x.txr.uv_clamp = t->clamp;
        x.txr.alpha = t->alpha ? PVR_TXRALPHA_ENABLE : PVR_TXRALPHA_DISABLE;
    } else pvr_poly_cxt_col(&x, list);
    x.gen.culling = PVR_CULLING_NONE;                   /* done below, with the program's winding */
    x.gen.shading = c->flat ? PVR_SHADE_FLAT : PVR_SHADE_GOURAUD;
    x.depth.comparison = c->depth ? depth[c->dfunc & 7] : PVR_DEPTHCMP_ALWAYS;
    x.depth.write = c->depth && c->dmask ? PVR_DEPTHWRITE_ENABLE : PVR_DEPTHWRITE_DISABLE;
    if (li) { x.blend.src = blendf(c->bsrc); x.blend.dst = blendf(c->bdst); }
    h = (pvr_poly_hdr_t *)room(c, li, 1);
    if (!h) return -1;
    pvr_poly_compile(h, &x);
    c->hdr_ok[li] = 1;
    return li;
}
static inline uint32_t clamp8(float f) { int i = f * 255.0f; return i < 0 ? 0 : i > 255 ? 255 : i; }
static void put(Ctx *c, pvr_vertex_t *o, const Vtx *v, int last)
{
    float iw = 1.0f / v->w;
    o->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    o->x = c->vx + (v->x * iw + 1) * 0.5f * c->vw;
    o->y = c->h - (c->vy + (v->y * iw + 1) * 0.5f * c->vh);
    o->z = c->stack[1][c->sp[1]][15] == 1 ? 1.0f / (2.001f + v->z) : iw;       /* parallel projection */
    o->u = v->u; o->v = v->v;
    o->argb = clamp8(v->c[3]) << 24 | clamp8(v->c[0]) << 16 | clamp8(v->c[1]) << 8 | clamp8(v->c[2]);
    o->oargb = 0;
}
static void lerp(Vtx *o, const Vtx *a, const Vtx *b, float t)
{
    const float *p = &a->x, *q = &b->x;
    float *r = &o->x;
    unsigned i;
    for (i = 0; i < sizeof(Vtx) / 4; i++) r[i] = p[i] + (q[i] - p[i]) * t;
}
#define NEAR(v) ((v)->z + (v)->w)
/* A convex polygon of 3 or 4 vertices: rejected, culled, clipped at the near plane */
static void poly(Ctx *c, const Vtx *const *in, int n)
{
    Vtx cl[8];
    const Vtx *p[8];
    int i, m = 0, all[5] = { 0 }, li;
    pvr_vertex_t *o;
    for (i = 0; i < n; i++) {
        const Vtx *v = in[i];
        all[0] += v->x < -v->w; all[1] += v->x > v->w; all[2] += v->y < -v->w; all[3] += v->y > v->w; all[4] += NEAR(v) < 1e-4f;
    }
    if (all[0] == n || all[1] == n || all[2] == n || all[3] == n || all[4] == n) return;
    if (all[4]) {
        for (i = 0; i < n; i++) {
            const Vtx *a = in[i], *b = in[(i + 1) % n];
            float da = NEAR(a) - 1e-4f, db = NEAR(b) - 1e-4f;
            if (da >= 0) cl[m++] = *a;
            if ((da >= 0) != (db >= 0)) lerp(&cl[m++], a, b, da / (da - db));
        }
        for (i = 0; i < m; i++) p[i] = &cl[i];
    } else for (m = 0; m < n; m++) p[m] = in[m];
    if (m < 3) return;
    if (c->cull) {
        float ax = p[0]->x / p[0]->w, ay = p[0]->y / p[0]->w, area = 0;
        for (i = 1; i + 1 < m; i++)
            area += (p[i]->x / p[i]->w - ax) * (p[i + 1]->y / p[i + 1]->w - ay) - (p[i + 1]->x / p[i + 1]->w - ax) * (p[i]->y / p[i]->w - ay);
        if ((area > 0) != (c->ccw == c->cullback)) return;
    }
    li = header(c);
    if (li < 0 || !(o = room(c, li, m))) return;
    /* a convex polygon as a strip: 0 1 n-1 2 n-2 ... */
    for (i = 0; i < m; i++) put(c, o + i, p[i & 1 ? (i + 1) / 2 : (m - i / 2) % m], i == m - 1);
}
/* points and lines as thin quads in screen space */
static void line(Ctx *c, const Vtx *a, const Vtx *b)
{
    Vtx q[4];
    const Vtx *p[4] = { &q[0], &q[1], &q[2], &q[3] };
    float dx, dy, l;
    int cull = c->cull;
    if (NEAR(a) < 1e-4f || NEAR(b) < 1e-4f) return;
    dx = (b->x / b->w - a->x / a->w) * c->vw; dy = (b->y / b->w - a->y / a->w) * c->vh;
    l = sqrtf(dx * dx + dy * dy);
    if (l < 0.01f) { dx = 1; dy = 0; l = 1; }
    dx /= l; dy /= l;
    q[0] = q[3] = *a; q[1] = q[2] = *b;
    q[0].x -= dy * a->w / c->vw; q[0].y += dx * a->w / c->vh; q[3].x += dy * a->w / c->vw; q[3].y -= dx * a->w / c->vh;
    q[1].x -= dy * b->w / c->vw; q[1].y += dx * b->w / c->vh; q[2].x += dy * b->w / c->vw; q[2].y -= dx * b->w / c->vh;
    if (a == b) { q[1].x += 2 * a->w / c->vw; q[2].x += 2 * a->w / c->vw; }
    c->cull = 0;
    poly(c, p, 4);
    c->cull = cull;
}
static void light(Ctx *c, float x, float y, float z, float *out)
{
    const float *m = c->stack[0][c->sp[0]];
    const float *dif = c->colmat ? c->col : c->mat_dif, *amb = c->colmat ? c->col : c->mat_amb;
    float n[3], l, e[3], r[3];
    int i, k;
    for (i = 0; i < 3; i++) {
        n[i] = m[i] * c->n[0] + m[4 + i] * c->n[1] + m[8 + i] * c->n[2];
        e[i] = m[i] * x + m[4 + i] * y + m[8 + i] * z + m[12 + i];
        r[i] = amb[i] * c->model_amb[i];
    }
    l = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    l = l > 0 ? 1.0f / sqrtf(l) : 0;
    for (k = 0; k < 2; k++) {
        float d[3], dl, dot;
        const float *pos = c->light[k].pos;
        if (!c->light[k].on) continue;
        for (i = 0; i < 3; i++) d[i] = pos[3] != 0 ? pos[i] - e[i] : pos[i];
        dl = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        dl = dl > 0 ? 1.0f / sqrtf(dl) : 0;
        dot = (n[0] * d[0] + n[1] * d[1] + n[2] * d[2]) * l * dl;
        if (dot < 0) dot = 0;
        for (i = 0; i < 3; i++) r[i] += amb[i] * c->light[k].amb[i] + dif[i] * c->light[k].dif[i] * dot;
    }
    out[0] = r[0]; out[1] = r[1]; out[2] = r[2]; out[3] = dif[3];
}
static void vertex(Ctx *c, float x, float y, float z)
{
    const float *m = c->mvp;
    Vtx v;
    const Vtx *p[4];
    if (!c->win) return;
    v.x = m[0] * x + m[4] * y + m[8] * z + m[12];
    v.y = m[1] * x + m[5] * y + m[9] * z + m[13];
    v.z = m[2] * x + m[6] * y + m[10] * z + m[14];
    v.w = m[3] * x + m[7] * y + m[11] * z + m[15];
    v.u = c->uv[0]; v.v = c->uv[1];
    if (c->lighting) light(c, x, y, z, v.c); else memcpy(v.c, c->col, sizeof v.c);
    c->pv[c->np++] = v;
#define P(a, b, d) (p[0] = &c->pv[a], p[1] = &c->pv[b], p[2] = &c->pv[d])
    switch (c->prim) {
    case GL_POINTS: line(c, &c->pv[0], &c->pv[0]); c->np = 0; break;
    case GL_LINES: if (c->np == 2) { line(c, &c->pv[0], &c->pv[1]); c->np = 0; } break;
    case GL_LINE_LOOP: case GL_LINE_STRIP:
        if (c->np == 1) c->first = c->pv[0]; else { line(c, &c->pv[0], &c->pv[1]); c->pv[0] = c->pv[1]; c->np = 1; }
        break;
    case GL_TRIANGLES: if (c->np == 3) { P(0, 1, 2); poly(c, p, 3); c->np = 0; } break;
    case GL_TRIANGLE_STRIP:
        if (c->np == 3) {
            if (c->odd) P(1, 0, 2); else P(0, 1, 2);
            poly(c, p, 3);
            c->odd ^= 1; c->pv[0] = c->pv[1]; c->pv[1] = c->pv[2]; c->np = 2;
        }
        break;
    case GL_TRIANGLE_FAN: case GL_POLYGON:
        if (c->np == 3) { P(0, 1, 2); poly(c, p, 3); c->pv[1] = c->pv[2]; c->np = 2; }
        break;
    case GL_QUADS: if (c->np == 4) { P(0, 1, 2); p[3] = &c->pv[3]; poly(c, p, 4); c->np = 0; } break;
    case GL_QUAD_STRIP:
        if (c->np == 4) { P(0, 1, 3); p[3] = &c->pv[2]; poly(c, p, 4); c->pv[0] = c->pv[2]; c->pv[1] = c->pv[3]; c->np = 2; }
        break;
    default: c->np = 0;
    }
}
static void begin(Ctx *c, GLenum mode)
{
    if (c->dirty) { mul(c->mvp, c->stack[1][c->sp[1]], c->stack[0][c->sp[0]]); c->dirty = 0; }
    c->prim = mode; c->np = c->odd = 0;
}
static void finish(Ctx *c) { if (c->prim == GL_LINE_LOOP && c->np == 1) line(c, &c->pv[0], &c->first); c->np = 0; }
void glBegin(GLenum mode) { begin(cur(), mode); }
void glEnd(void) { finish(cur()); }
void glVertex2f(GLfloat x, GLfloat y) { vertex(cur(), x, y, 0); }
void glVertex3f(GLfloat x, GLfloat y, GLfloat z) { vertex(cur(), x, y, z); }
void glVertex3fv(const GLfloat *v) { vertex(cur(), v[0], v[1], v[2]); }
void glNormal3f(GLfloat x, GLfloat y, GLfloat z) { Ctx *c = cur(); c->n[0] = x; c->n[1] = y; c->n[2] = z; }
void glTexCoord2f(GLfloat s, GLfloat t) { Ctx *c = cur(); c->uv[0] = s; c->uv[1] = t; }
void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { Ctx *c = cur(); c->col[0] = r; c->col[1] = g; c->col[2] = b; c->col[3] = a; }
void glNormal3fv(const GLfloat *v) { glNormal3f(v[0], v[1], v[2]); }
void glColor3fv(const GLfloat *v) { glColor4f(v[0], v[1], v[2], 1); }
void glColor3f(GLfloat r, GLfloat g, GLfloat b) { glColor4f(r, g, b, 1); }
void glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a) { glColor4f(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f); }
void glColor3ub(GLubyte r, GLubyte g, GLubyte b) { glColor4ub(r, g, b, 255); }

/* ------------------------------------------------------------------ state */
void glClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a) { Ctx *c = cur(); c->clear[0] = r; c->clear[1] = g; c->clear[2] = b; c->clear[3] = a; }
void glClear(GLbitfield mask)
{
    Ctx *c = cur();
    if (!(mask & GL_COLOR_BUFFER_BIT)) return;          /* the PowerVR has a depth buffer per tile, always cleared */
    c->l[c->fill][0].n = c->l[c->fill][1].n = 0;
    c->hdr_ok[0] = c->hdr_ok[1] = 0;
}
static void cap(GLenum k, int on)
{
    Ctx *c = cur();
    switch (k) {
    case GL_CULL_FACE: c->cull = on; return;
    case GL_LIGHTING: c->lighting = on; return;
    case GL_COLOR_MATERIAL: c->colmat = on; return;
    case GL_LIGHT0: case GL_LIGHT1: c->light[k - GL_LIGHT0].on = on; return;
    case GL_DEPTH_TEST: c->depth = on; break;
    case GL_BLEND: c->blend = on; break;
    case GL_TEXTURE_2D: c->tex2d = on; break;
    default: return;
    }
    c->hdr_ok[0] = c->hdr_ok[1] = 0;
}
void glEnable(GLenum k) { cap(k, 1); }
void glDisable(GLenum k) { cap(k, 0); }
#define STATE(...) do { Ctx *c = cur(); __VA_ARGS__; c->hdr_ok[0] = c->hdr_ok[1] = 0; } while (0)
void glBlendFunc(GLenum s, GLenum d) { STATE(c->bsrc = s; c->bdst = d); }
void glDepthFunc(GLenum f) { STATE(c->dfunc = f); }
void glDepthMask(GLboolean on) { STATE(c->dmask = on); }
void glShadeModel(GLenum m) { STATE(c->flat = m == GL_FLAT); }
void glCullFace(GLenum f) { cur()->cullback = f == GL_BACK; }
void glFrontFace(GLenum f) { cur()->ccw = f == GL_CCW; }
void glViewport(GLint x, GLint y, GLsizei w, GLsizei h) { Ctx *c = cur(); c->vx = x; c->vy = y; c->vw = w; c->vh = h; }
void glHint(GLenum t, GLenum m) { (void)t; (void)m; }
void glTexEnvi(GLenum t, GLenum p, GLint v) { (void)t; (void)p; (void)v; }
void glFlush(void) { }
void glFinish(void) { }
GLenum glGetError(void) { Ctx *c = cur(); GLenum e = c->err; c->err = 0; return e; }
const GLubyte *glGetString(GLenum n)
{
    return (const GLubyte *)(n == GL_VENDOR ? "QRX OS One" : n == GL_RENDERER ? "PowerVR2 CLX2" : n == GL_VERSION ? "1.1 subset" : "");
}

/* ------------------------------------------------------------------ matrices */
#define TOP(c) (c)->stack[(c)->mode][(c)->sp[(c)->mode]]
void glMatrixMode(GLenum m) { cur()->mode = m == GL_PROJECTION; }
void glLoadIdentity(void) { Ctx *c = cur(); ident(TOP(c)); c->dirty = 1; }
void glLoadMatrixf(const GLfloat *m) { Ctx *c = cur(); memcpy(TOP(c), m, sizeof(M4)); c->dirty = 1; }
void glMultMatrixf(const GLfloat *m) { Ctx *c = cur(); mul(TOP(c), TOP(c), m); c->dirty = 1; }
void glPushMatrix(void) { Ctx *c = cur(); if (c->sp[c->mode] < 19) { memcpy(c->stack[c->mode][c->sp[c->mode] + 1], TOP(c), sizeof(M4)); c->sp[c->mode]++; } }
void glPopMatrix(void) { Ctx *c = cur(); if (c->sp[c->mode]) c->sp[c->mode]--; c->dirty = 1; }
void glTranslatef(GLfloat x, GLfloat y, GLfloat z) { M4 m; ident(m); m[12] = x; m[13] = y; m[14] = z; glMultMatrixf(m); }
void glScalef(GLfloat x, GLfloat y, GLfloat z) { M4 m; ident(m); m[0] = x; m[5] = y; m[10] = z; glMultMatrixf(m); }
void glRotatef(GLfloat a, GLfloat x, GLfloat y, GLfloat z)
{
    M4 m;
    float s = sinf(a * (float)M_PI / 180), k = cosf(a * (float)M_PI / 180), l = sqrtf(x * x + y * y + z * z), t = 1 - k;
    if (l == 0) return;
    x /= l; y /= l; z /= l;
    ident(m);
    m[0] = x * x * t + k; m[4] = x * y * t - z * s; m[8] = x * z * t + y * s;
    m[1] = y * x * t + z * s; m[5] = y * y * t + k; m[9] = y * z * t - x * s;
    m[2] = x * z * t - y * s; m[6] = y * z * t + x * s; m[10] = z * z * t + k;
    glMultMatrixf(m);
}
void glFrustum(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f)
{
    M4 m;
    memset(m, 0, sizeof m);
    m[0] = 2 * n / (r - l); m[5] = 2 * n / (t - b); m[8] = (r + l) / (r - l); m[9] = (t + b) / (t - b);
    m[10] = -(f + n) / (f - n); m[11] = -1; m[14] = -2 * f * n / (f - n);
    glMultMatrixf(m);
}
void glOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f)
{
    M4 m;
    ident(m);
    m[0] = 2 / (r - l); m[5] = 2 / (t - b); m[10] = -2 / (f - n);
    m[12] = -(r + l) / (r - l); m[13] = -(t + b) / (t - b); m[14] = -(f + n) / (f - n);
    glMultMatrixf(m);
}
void gluPerspective(GLdouble fovy, GLdouble aspect, GLdouble n, GLdouble f)
{
    double t = n * tanf(fovy * (float)M_PI / 360);
    glFrustum(-t * aspect, t * aspect, -t, t, n, f);
}
void gluLookAt(GLdouble ex, GLdouble ey, GLdouble ez, GLdouble cx, GLdouble cy, GLdouble cz, GLdouble ux, GLdouble uy, GLdouble uz)
{
    M4 m;
    float f[3] = { cx - ex, cy - ey, cz - ez }, s[3], u[3], l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    int i;
    if (l == 0) return;
    f[0] /= l; f[1] /= l; f[2] /= l;
    s[0] = f[1] * uz - f[2] * uy; s[1] = f[2] * ux - f[0] * uz; s[2] = f[0] * uy - f[1] * ux;
    l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    if (l == 0) return;
    s[0] /= l; s[1] /= l; s[2] /= l;
    u[0] = s[1] * f[2] - s[2] * f[1]; u[1] = s[2] * f[0] - s[0] * f[2]; u[2] = s[0] * f[1] - s[1] * f[0];
    ident(m);
    for (i = 0; i < 3; i++) { m[i * 4] = s[i]; m[i * 4 + 1] = u[i]; m[i * 4 + 2] = -f[i]; }
    glMultMatrixf(m);
    glTranslatef(-ex, -ey, -ez);
}

/* ------------------------------------------------------------------ light */
void glLightfv(GLenum k, GLenum p, const GLfloat *v)
{
    Ctx *c = cur();
    const float *m = c->stack[0][c->sp[0]];
    int i;
    k -= GL_LIGHT0;
    if (k > 1) return;
    if (p == GL_AMBIENT) memcpy(c->light[k].amb, v, 16);
    else if (p == GL_DIFFUSE) memcpy(c->light[k].dif, v, 16);
    else if (p == GL_POSITION) for (i = 0; i < 4; i++) c->light[k].pos[i] = m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2] + m[12 + i] * v[3];
}
void glLightModelfv(GLenum p, const GLfloat *v) { if (p == GL_LIGHT_MODEL_AMBIENT) memcpy(cur()->model_amb, v, 16); }
void glMaterialfv(GLenum f, GLenum p, const GLfloat *v)
{
    Ctx *c = cur();
    (void)f;
    if (p == GL_AMBIENT || p == GL_AMBIENT_AND_DIFFUSE) memcpy(c->mat_amb, v, 16);
    if (p == GL_DIFFUSE || p == GL_AMBIENT_AND_DIFFUSE) memcpy(c->mat_dif, v, 16);
}
void glColorMaterial(GLenum f, GLenum m) { (void)f; (void)m; }

/* ------------------------------------------------------------------ textures */
static Tex *tex_find(Ctx *c, GLuint id) { Tex *t; for (t = c->texs; t; t = t->next) if (t->id == id) return t; return NULL; }
void glGenTextures(GLsizei n, GLuint *t) { Ctx *c = cur(); while (n-- > 0) *t++ = c->next_id++; }
void glBindTexture(GLenum target, GLuint id)
{
    Ctx *c = cur();
    Tex *t = tex_find(c, id);
    (void)target;
    if (!c->win) return;
    if (!t && (t = calloc(1, sizeof *t))) { t->id = id; t->filter = PVR_FILTER_BILINEAR; t->next = c->texs; c->texs = t; }
    c->cur = t;
    c->hdr_ok[0] = c->hdr_ok[1] = 0;
}
static void tex_unload(Tex *t)                          /* no picture in work may use it */
{
    int f = video_frames;
    if (!t->mem) return;
    video_dirty();
    while (video_frames < f + 2) { video_dirty(); thd_sleep(5); }
    qrx_lock(); pvr_mem_free(t->mem); qrx_unlock();
    t->mem = NULL;
}
void glDeleteTextures(GLsizei n, const GLuint *ids)
{
    Ctx *c = cur();
    for (; n-- > 0; ids++) {
        Tex *t = tex_find(c, *ids), **pp;
        if (!t) continue;
        while (c->pending) sem_wait_timed(&c->done, 50);
        tex_unload(t);
        for (pp = &c->texs; *pp; pp = &(*pp)->next) if (*pp == t) { *pp = t->next; break; }
        if (c->cur == t) c->cur = NULL;
        free(t);
    }
    c->hdr_ok[0] = c->hdr_ok[1] = 0;
}
void glTexImage2D(GLenum target, GLint level, GLint ifmt, GLsizei w, GLsizei h, GLint border, GLenum fmt, GLenum type, const GLvoid *pix)
{
    Ctx *c = cur();
    Tex *t = c->cur;
    const uint8_t *s = pix;
    uint16_t *d;
    int i, n, bpp = fmt == GL_RGBA ? 4 : fmt == GL_RGB ? 3 : 1;
    (void)target; (void)border; (void)ifmt;
    if (level || !t) return;
    if (fmt == GL_RGB && type == GL_UNSIGNED_SHORT_5_6_5) bpp = 2; else if (type != GL_UNSIGNED_BYTE) w = 0;
    if (w < 8 || h < 8 || w > 1024 || h > 1024 || (w & (w - 1)) || (h & (h - 1))) { c->err = GL_INVALID_VALUE; return; }
    n = w * h;
    if (t->mem && (t->w != w || t->h != h)) { while (c->pending) sem_wait_timed(&c->done, 50); tex_unload(t); }
    if (!t->mem) { qrx_lock(); t->mem = pvr_mem_malloc(n * 2); qrx_unlock(); }
    d = memalign(32, n * 2);
    if (!t->mem || !d) { free(d); c->err = GL_OUT_OF_MEMORY; return; }
    t->w = w; t->h = h; t->alpha = fmt == GL_RGBA; t->fmt = t->alpha ? PVR_TXRFMT_ARGB4444 : PVR_TXRFMT_RGB565;
    for (i = 0; s && i < n; i++, s += bpp)
        d[i] = t->alpha ? (s[3] >> 4) << 12 | (s[0] >> 4) << 8 | (s[1] >> 4) << 4 | s[2] >> 4
             : bpp == 3 ? QRX_RGB(s[0], s[1], s[2]) : bpp == 2 ? *(const uint16_t *)s : QRX_RGB(s[0], s[0], s[0]);
    if (!s) memset(d, 0, n * 2);
    qrx_lock();
    pvr_txr_load_ex(d, t->mem, w, h, PVR_TXRLOAD_16BPP);
    qrx_unlock();
    free(d);
    c->hdr_ok[0] = c->hdr_ok[1] = 0;
}
void glTexParameteri(GLenum target, GLenum p, GLint v)
{
    Ctx *c = cur();
    Tex *t = c->cur;
    (void)target;
    if (!t) return;
    if (p == GL_TEXTURE_MAG_FILTER) t->filter = v == GL_NEAREST ? PVR_FILTER_NONE : PVR_FILTER_BILINEAR;
    if (p == GL_TEXTURE_WRAP_S) t->clamp = (t->clamp & ~PVR_UVCLAMP_U) | (v == GL_REPEAT ? 0 : PVR_UVCLAMP_U);
    if (p == GL_TEXTURE_WRAP_T) t->clamp = (t->clamp & ~PVR_UVCLAMP_V) | (v == GL_REPEAT ? 0 : PVR_UVCLAMP_V);
    c->hdr_ok[0] = c->hdr_ok[1] = 0;
}

/* ------------------------------------------------------------------ arrays */
static Arr *arr(Ctx *c, GLenum a) { return a == GL_VERTEX_ARRAY ? &c->av : a == GL_NORMAL_ARRAY ? &c->an : a == GL_COLOR_ARRAY ? &c->ac : &c->at; }
void glEnableClientState(GLenum a) { arr(cur(), a)->on = 1; }
void glDisableClientState(GLenum a) { arr(cur(), a)->on = 0; }
static void setarr(Arr *a, int size, GLenum type, int stride, const void *p)
{ a->p = p; a->size = size; a->type = type; a->stride = stride ? stride : size * (type == GL_FLOAT ? 4 : 1); }
void glVertexPointer(GLint n, GLenum t, GLsizei s, const GLvoid *p) { setarr(&cur()->av, n, t, s, p); }
void glNormalPointer(GLenum t, GLsizei s, const GLvoid *p) { setarr(&cur()->an, 3, t, s, p); }
void glColorPointer(GLint n, GLenum t, GLsizei s, const GLvoid *p) { setarr(&cur()->ac, n, t, s, p); }
void glTexCoordPointer(GLint n, GLenum t, GLsizei s, const GLvoid *p) { setarr(&cur()->at, n, t, s, p); }
static void element(Ctx *c, int i)
{
    const float *f;
    if (c->an.on) { f = (const float *)(c->an.p + i * c->an.stride); c->n[0] = f[0]; c->n[1] = f[1]; c->n[2] = f[2]; }
    if (c->at.on) { f = (const float *)(c->at.p + i * c->at.stride); c->uv[0] = f[0]; c->uv[1] = f[1]; }
    if (c->ac.on) {
        const uint8_t *b = c->ac.p + i * c->ac.stride;
        int k;
        f = (const float *)b;
        for (k = 0; k < c->ac.size; k++) c->col[k] = c->ac.type == GL_FLOAT ? f[k] : b[k] / 255.0f;
    }
    f = (const float *)(c->av.p + i * c->av.stride);
    vertex(c, f[0], f[1], c->av.size > 2 ? f[2] : 0);
}
void glDrawArrays(GLenum mode, GLint first, GLsizei n)
{
    Ctx *c = cur();
    if (!c->av.on) return;
    begin(c, mode);
    for (; n-- > 0; first++) element(c, first);
    finish(c);
}
void glDrawElements(GLenum mode, GLsizei n, GLenum type, const GLvoid *idx)
{
    Ctx *c = cur();
    int i;
    if (!c->av.on) return;
    begin(c, mode);
    for (i = 0; i < n; i++)
        element(c, type == GL_UNSIGNED_BYTE ? ((const uint8_t *)idx)[i] : type == GL_UNSIGNED_SHORT ? ((const uint16_t *)idx)[i] : (int)((const uint32_t *)idx)[i]);
    finish(c);
}
