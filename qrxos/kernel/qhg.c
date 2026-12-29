/* Triangles of the Windows programs (qrx/qhg.h) for the PowerVR2. The program's thread clips and projects
 * into lists of PowerVR primitives; the desktop's thread hands finished lists to the tile accelerator.
 * A window that has the whole screen is drawn straight to it, others into a texture.
 *
 * The PowerVR draws all opaque triangles first, then those with holes, then the translucent ones, these in
 * the order they came. Where a program relies on its own order, opaque triangles go to the last list.
 * Its depth is 1/w: what programs give as z decides only where w says nothing. */
#include "kernel.h"
#include "qrx/qhg.h"
#include <dc/pvr.h>
#include <dc/sq.h>
#include <malloc.h>
#include <math.h>
#include <string.h>

#define MAXTEX 2048
#define MAXUNITS 11000                  /* headers and vertices of a frame: the vertex buffer has 384 KB */
#define NEARW 1e-5f
#define WSCALE 256.0f
#define LAYER 4096.0f                   /* what is drawn after the depth was cleared lies before everything */

typedef struct { uint32_t w[8]; } Unit;
typedef struct { Unit *v; int n, cap; } List;
enum { L_OP, L_PT, L_TR };
typedef struct Tex {
    void *mem;
    uint16_t w, h, tw, th;              /* the program's size, that in texture memory */
    uint8_t fmt, flat, linear, wrap_s, wrap_t, blank, inv;    /* fmt 0: 565, 1: 1555, 4: 4444; flat: rows of the sheet */
    int used;                           /* the last frame that shows it */
} Tex;
typedef struct Hg {
    struct Hg *next;
    QProc *proc;
    QWin *win;
    int tw, th;                         /* the program's target */
    int direct, rw, rh;                 /* where it goes: the screen or a texture of rw x rh */
    float kx, ky;
    void *rtt;
    int rttw, rtth;
    List l[2][3];
    int fill;
    volatile int pending;
    int shown, empty;                   /* the other lists hold a picture; nothing drawn since the last one */
    semaphore_t done;
    float bg[2][3], fog[2][3];
    int ptref[2];
    float a, b, layer;                  /* depth = a + b / w, as the program's projection has it */
    int layers, tr_free, pt_free;       /* later pictures without depth must come last */
    int frame, lost, nomem, notex, draws;
    uint32_t last_ms;
    QRXHGState hs[3];                   /* what the last header of each list was made of */
    int hok[3];
    Tex *tex[MAXTEX];
} Hg;
static Hg *hgs;
int hg_debug;
typedef struct Dead { struct Dead *next; void *mem; Hg *hg; int frame, at; } Dead;
static Dead *dead;

static Hg *cur(void)
{
    QProc *p = proc_current();
    Hg *c;
    for (c = hgs; c; c = c->next) if (c->proc == p) return c;
    return NULL;
}
static Hg *need_cur(void)
{
    Hg *c = cur();
    if (c) return c;
    c = memalign(32, sizeof *c);
    if (!c) return NULL;
    memset(c, 0, sizeof *c);
    c->proc = proc_current();
    c->tw = 640; c->th = 480; c->kx = c->ky = 1; c->rw = 640; c->rh = 480; c->direct = 1;
    c->a = 1; c->b = -1; c->layer = WSCALE; c->empty = 1;
    sem_init(&c->done, 0);
    qrx_lock();
    c->next = hgs; hgs = c;
    qrx_unlock();
    return c;
}
void qrx_hg_state_default(QRXHGState *s)
{
    memset(s, 0, sizeof *s);
    s->src = HG_BLEND_ONE; s->dst = HG_BLEND_ZERO; s->depth_func = HG_CMP_LESS; s->depth_write = true;
    s->alpha_func = HG_CMP_ALWAYS; s->color_write = true; s->front_ccw = true;
}

/* ------------------------------------------------------------------ texture memory */
/* until the finished picture is being drawn */
static void idle(Hg *c)
{
    int n = 0;
    while (c->pending && !qrx_broken()) {
        sem_wait_timed(&c->done, 100);
        if (++n == 20) qrx_log("3D: the picture is not drawn: direct %d, shown %d, window %p, on top %p, 2D %d, 3D %d, ready %d, TA %08lx %08lx", c->direct, c->shown, c->win, wm_top, c->win ? (int)c->win->ms2d : 0, (int)c->last_ms, pvr_wait_ready(), (unsigned long)PVR_GET(PVR_TA_VERTBUF_POS), (unsigned long)PVR_GET(PVR_TA_OPB_POS));
    }
}
static void mem_free(void *m) { if (!sheet_free_now(m)) pvr_mem_free(m); }
/* Pictures in work may still show it: it is free when the frame being made now has been drawn. */
static void bury(Hg *c, void *m)
{
    Dead *d;
    if (!m) return;
    if (!(d = malloc(sizeof *d))) return;
    d->mem = m; d->hg = c; d->frame = c->frame; d->at = 0;
    qrx_lock();
    d->next = dead; dead = d;
    qrx_unlock();
}
static int mourn(void)                  /* locked; the number that are free soon */
{
    Dead **pp = &dead, *d;
    int n = 0;
    while ((d = *pp)) {
        if (!d->at && (!d->hg || d->hg->frame >= d->frame + 2 || (d->hg->frame > d->frame && !d->hg->pending))) d->at = video_frames + 2;
        if (d->at && video_frames >= d->at) { mem_free(d->mem); *pp = d->next; free(d); continue; }
        n += d->at != 0;
        pp = &d->next;
    }
    return n;
}
static void *vram_try(int bytes)        /* locked */
{
    void *m = NULL;
    if ((int)pvr_mem_available() >= bytes) {
        extern int dbglog_level;
        int l = dbglog_level;
        dbglog_set_level(DBG_DEAD);     /* what KallistiOS says when it finds none would go to the console, which may wait for this lock */
        m = pvr_mem_malloc(bytes);
        dbglog_set_level(l);
    }
    return m ? m : sheet_alloc(640, (bytes + 1279) / 1280);
}
/* The largest texture that this picture does not show gets half as wide and high: four texels in a row are a square. */
static int shrink(Hg *c)
{
    Tex *t, *best = NULL;
    uint16_t *px;
    volatile uint16_t *s;
    void *m;
    int i, n, size = 0;
    for (i = 1; i < MAXTEX; i++) {
        if (!(t = c->tex[i]) || !t->mem || t->flat || t->used == c->frame || t->tw < 32 || t->th < 32) continue;
        n = t->tw * t->th; if (t->used < c->frame - 30) n *= 4;
        if (n > size) { size = n; best = t; }
    }
    if (!(t = best)) return 0;
    n = t->tw * t->th / 4;
    if (!(px = memalign(32, n * 2))) return 0;
    idle(c);
    for (i = 0, s = t->mem; i < n; i++, s += 4) {
        uint32_t a = s[0], b = s[1], g = s[2], h = s[3], hi = t->fmt == 4 ? 0xF0F0 : t->fmt == 1 ? 0x7C1F : 0xF81F, lo = t->fmt == 4 ? 0x0F0F : t->fmt == 1 ? 0x03E0 : 0x07E0;
        px[i] = (((a & hi) + (b & hi) + (g & hi) + (h & hi)) >> 2 & hi) | (((a & lo) + (b & lo) + (g & lo) + (h & lo)) >> 2 & lo) | (t->fmt == 1 ? ((a >> 15) + (b >> 15) + (g >> 15) + (h >> 15) > 1) << 15 : 0);
    }
    qrx_lock();
    pvr_wait_render_done();
    mem_free(t->mem);
    m = vram_try(n * 2);
    qrx_unlock();
    t->mem = m; t->tw >>= 1; t->th >>= 1;
    if (m) sq_cpy(m, px, n * 2);
    free(px);
    return 1;
}
static void *vram(Hg *c, int bytes)
{
    void *m;
    int wait, tries = 0;
    for (;;) {
        qrx_lock();
        wait = mourn();
        m = vram_try(bytes);
        qrx_unlock();
        if (m) return m;
        if (wait && !tries++) {                 /* what waits is free when the picture in work is there */
            Dead *d;
            idle(c);
            qrx_lock();
            pvr_wait_ready(); pvr_wait_render_done();
            for (d = dead; d; d = d->next) if (d->hg == c && d->frame < c->frame) d->at = 1;
            mourn();
            qrx_unlock();
            continue;
        }
        if (!c->lost++) qrx_log("3D: the texture memory is full, textures get smaller");
        if (!shrink(c)) return NULL;
    }
}
static int pot8(int n) { int p = 8; while (p < n) p <<= 1; return p; }

/* gamma: out = in ^ (1 / g). The product of two brightened colours is the brightened product, so passes that
   multiply come out right; one that multiplies by 1 - texel (GLQuake's light) needs its texels the other way. */
static float gam = 1;
static int gon;
static uint8_t glut[256], gilut[256];
void qrx_hg_gamma(float g)
{
    int i;
    if (!(g > 0.2f && g < 5)) g = 1;
    if (g == gam) return;
    for (i = 0; i < 256; i++) glut[i] = (uint8_t)(255 * powf(i / 255.0f, 1 / g) + 0.5f);
    for (i = 0; i < 256; i++) gilut[i] = 255 - glut[255 - i];
    gam = g; gon = g != 1;
}
static inline float gf(float v) { return gon ? glut[v <= 0 ? 0 : v >= 1 ? 255 : (int)(v * 255 + 0.5f)] / 255.0f : v; }
static uint32_t g16(uint32_t v, int fmt, const uint8_t *l)
{
    if (fmt == 4) return (v & 0xF000) | (l[(v >> 8 & 15) * 17] >> 4) << 8 | (l[(v >> 4 & 15) * 17] >> 4) << 4 | l[(v & 15) * 17] >> 4;
#define G5(x) (l[(x) << 3 | (x) >> 2] >> 3)
    if (fmt == 1) return (v & 0x8000) | G5(v >> 10 & 31) << 10 | G5(v >> 5 & 31) << 5 | G5(v & 31);
    return G5(v >> 11) << 11 | (l[(v >> 5 & 63) << 2 | (v >> 9 & 3)] >> 2) << 5 | G5(v & 31);
#undef G5
}
/* where texels come from */
typedef struct { const uint8_t *p; int pitch, bpp; const uint16_t *pal; const uint8_t *g; } Src;
static inline uint32_t texel(const Src *s, int fmt, int x, int y)
{
    const uint8_t *q = s->p + y * s->pitch + x * s->bpp;
    if (s->bpp == 4) {
        uint8_t n[4];
        if (s->g) { n[0] = s->g[q[0]]; n[1] = s->g[q[1]]; n[2] = s->g[q[2]]; n[3] = q[3]; q = n; }
        if (fmt == 4) return (q[3] >> 4) << 12 | (q[0] >> 4) << 8 | (q[1] >> 4) << 4 | q[2] >> 4;
        if (fmt == 1) return (q[3] >> 7) << 15 | (q[0] >> 3) << 10 | (q[1] >> 3) << 5 | q[2] >> 3;
        return (q[0] >> 3) << 11 | (q[1] >> 2) << 5 | q[2] >> 3;
    }
    {
        uint32_t v = s->pal ? s->pal[*q] : *(const uint16_t *)(const void *)q;
        return s->g ? g16(v, fmt, s->g) : v;
    }
}
static uint32_t twid(unsigned x, unsigned y, int w, int h)
{
    uint32_t a = 0;
    int i, b = __builtin_ctz(w < h ? w : h);
    for (i = 0; i < b; i++) a |= (y >> i & 1) << 2 * i | (x >> i & 1) << (2 * i + 1);
    return a | ((w > h ? x : y) >> b) << 2 * b;
}
/* The whole texture: 4 x 4 texels are 32 bytes in a row. */
static void load(Tex *t, const Src *s)
{
    static uint32_t ax[256];
    int x, y, i, k, fx = t->w * 65536 / t->tw, fy = t->h * 65536 / t->th;
    if (t->flat) {
        for (y = 0; y < t->h; y++) {
            uint32_t *q;
            sq_lock((uint8_t *)t->mem + y * 1280);
            q = SQ_MASK_DEST((uint8_t *)t->mem + y * 1280);
            for (x = 0; x < t->w; x += 16, q += 8) {
                for (i = 0; i < 8; i++) {
                    int p = x + i * 2;
                    uint32_t a = p < t->w ? texel(s, t->fmt, p, y) : 0, b = p + 1 < t->w ? texel(s, t->fmt, p + 1, y) : 0;
                    q[i] = a | b << 16;
                }
                sq_flush(q);
            }
            sq_unlock();
        }
        return;
    }
    for (x = 0; x < t->tw; x += 4) ax[x >> 2] = twid(x, 0, t->tw, t->th);
    sq_lock(t->mem);
    for (y = 0; y < t->th; y += 4) {
        uint32_t ay = twid(0, y, t->tw, t->th);
        int sy[4];
        for (i = 0; i < 4; i++) sy[i] = (y + i) * fy >> 16;
        for (x = 0; x < t->tw; x += 4) {
            static const uint8_t bx[8] = { 0, 1, 0, 1, 2, 3, 2, 3 }, by[8] = { 0, 0, 2, 2, 0, 0, 2, 2 };
            uint32_t *q = SQ_MASK_DEST((uint8_t *)t->mem + (ax[x >> 2] | ay) * 2);
            int sx[4];
            for (i = 0; i < 4; i++) sx[i] = (x + i) * fx >> 16;
            for (k = 0; k < 8; k++) q[k] = texel(s, t->fmt, sx[bx[k]], sy[by[k]]) | texel(s, t->fmt, sx[bx[k]], sy[by[k] + 1]) << 16;
            sq_flush(q);
        }
    }
    sq_unlock();
}
/* the texels are there already, brightened as colours: now as what is taken from 1 */
static void invert(Hg *c, Tex *t)
{
    uint8_t l[256];
    volatile uint16_t *d = (volatile uint16_t *)t->mem;
    int i, x, y, w = t->flat ? t->w : t->tw, h = t->flat ? t->h : t->th;
    (void)c;
    for (i = 0; i < 256; i++) l[i] = gilut[(int)(255 * powf(i / 255.0f, gam) + 0.5f)];
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) { volatile uint16_t *q = d + y * (t->flat ? 640 : w) + x; *q = g16(*q, t->fmt, l); }
    t->inv = 1;
}
static uint32_t texture(uint32_t id, unsigned w, unsigned h, const Src *s, int fmt, bool linear, bool ws, bool wt)
{
    Hg *c = need_cur();
    Tex *t;
    int tw, th, flat;
    if (!c || !w || !h || w > 2048 || h > 2048) return 0;
    if (!id) {
        for (id = 1; id < MAXTEX && c->tex[id]; id++) ;
        if (id >= MAXTEX) return 0;
    }
    if (id >= MAXTEX) return 0;
    t = c->tex[id];
    if (!t) { if (!(t = calloc(1, sizeof *t))) return 0; c->tex[id] = t; }
    /* sizes that are no power of two lie flat in the sheet, which has no repeating */
    flat = ((w & (w - 1)) || (h & (h - 1))) && w <= 640 && w * h >= 64 * 64;
    if (t->mem && (t->w != w || t->h != h || t->used == c->frame)) { bury(c, t->mem); t->mem = NULL; }
    if (t->mem) { tw = t->tw; th = t->th; flat = t->flat; }
    else if (flat && (qrx_lock(), mourn(), t->mem = sheet_alloc(w, h), qrx_unlock(), t->mem)) { tw = w; th = h; }
    else {
        flat = 0;
        tw = pot8(w); th = pot8(h);
        if (tw > 1024) tw = 1024;
        if (th > 1024) th = 1024;
        while (tw * th > (c->lost ? 128 * 128 : 256 * 256)) { if (tw >= th) tw >>= 1; else th >>= 1; }
        while (!(t->mem = vram(c, tw * th * 2)) && tw * th > 64) {
            if (tw >= th) { tw >>= 1; if (th > 8 && tw * th > 4096) th >>= 1; } else { th >>= 1; if (tw > 8 && tw * th > 4096) tw >>= 1; }
        }
    }
    t->w = w; t->h = h; t->tw = tw; t->th = th; t->flat = flat; t->fmt = fmt; t->blank = !s->p;
    t->linear = linear; t->wrap_s = ws; t->wrap_t = wt; t->used = -9;
    if (t->mem && s->p) { Src n = *s; n.g = !gon ? NULL : t->inv ? gilut : glut; load(t, &n); }
    c->hok[0] = c->hok[1] = c->hok[2] = 0;
    return id;
}
static int alpha_kind(const uint8_t *p, unsigned n)
{
    int k = 0;
    for (p += 3; n--; p += 4) if (*p != 255) { if (*p) return 4; k = 1; }
    return k;
}
uint32_t qrx_hg_texture(uint32_t id, unsigned w, unsigned h, const void *rgba, bool linear, bool ws, bool wt)
{
    Src s = { rgba, (int)w * 4, 4, NULL };
    return texture(id, w, h, &s, rgba ? alpha_kind(rgba, w * h) : 0, linear, ws, wt);
}
uint32_t qrx_hg_texture16(uint32_t id, unsigned w, unsigned h, const void *px, int pitch, int alpha, const uint16_t *pal, bool linear, bool ws, bool wt)
{
    Src s = { px, pitch, pal ? 1 : 2, pal };
    return texture(id, w, h, &s, alpha, linear, ws, wt);
}
static Tex *get(Hg *c, uint32_t id) { return c && id && id < MAXTEX ? c->tex[id] : NULL; }
static void tex_sub(Hg *c, uint32_t id, unsigned x, unsigned y, unsigned w, unsigned h, Src s)
{
    Tex *t = get(c, id);
    unsigned i, j, x1, y1;
    if (!t || !t->mem || !s.p) return;
    s.g = !gon ? NULL : t->inv ? gilut : glut;
    if (t->blank && s.bpp == 4) {
        const void *rgba = s.p; t->blank = 0; t->fmt = alpha_kind(rgba, w * h); c->hok[0] = c->hok[1] = c->hok[2] = 0; }
    if (x >= t->w || y >= t->h) return;
    /* the texels of ours that lie in the rectangle */
    x1 = (x + w) * t->tw / t->w; y1 = (y + h) * t->th / t->h;
    if (x1 > t->tw) x1 = t->tw;
    if (y1 > t->th) y1 = t->th;
    for (j = (y * t->th + t->h - 1) / t->h; j < y1; j++) {
        unsigned sy = j * t->h / t->th - y;
        for (i = (x * t->tw + t->w - 1) / t->w; i < x1; i++) {
            unsigned sx = i * t->w / t->tw - x;
            volatile uint16_t *d = (volatile uint16_t *)t->mem + (t->flat ? j * 640 + i : twid(i, j, t->tw, t->th));
            if (sx < w && sy < h) *d = texel(&s, t->fmt, sx, sy);
        }
    }
}
void qrx_hg_texture_sub(uint32_t id, unsigned x, unsigned y, unsigned w, unsigned h, const void *rgba) { tex_sub(cur(), id, x, y, w, h, (Src){ rgba, (int)w * 4, 4, NULL }); }
void qrx_hg_texture_sub16(uint32_t id, unsigned x, unsigned y, unsigned w, unsigned h, const void *px, int pitch, const uint16_t *pal) { tex_sub(cur(), id, x, y, w, h, (Src){ px, pitch, pal ? 1 : 2, pal }); }
void qrx_hg_texture_sampler(uint32_t id, bool linear, bool ws, bool wt)
{
    Hg *c = cur();
    Tex *t = get(c, id);
    if (!t || (t->linear == linear && t->wrap_s == ws && t->wrap_t == wt)) return;
    t->linear = linear; t->wrap_s = ws; t->wrap_t = wt;
    c->hok[0] = c->hok[1] = c->hok[2] = 0;
}
void qrx_hg_texture_free(uint32_t id)
{
    Hg *c = cur();
    Tex *t = get(c, id);
    if (!t) return;
    bury(c, t->mem);
    free(t);
    c->tex[id] = NULL;
    c->hok[0] = c->hok[1] = c->hok[2] = 0;
}

/* ------------------------------------------------------------------ frames */
static void fresh(Hg *c)
{
    List *l = c->l[c->fill];
    l[0].n = l[1].n = l[2].n = 0;
    c->hok[0] = c->hok[1] = c->hok[2] = 0;
    c->layer = WSCALE; c->layers = 0; c->tr_free = c->pt_free = 0;
    c->ptref[c->fill] = 128;
}
static int whole_screen(const QWin *w) { return w->x <= 0 && w->y <= 0 && w->w >= QRX_SCREEN_W && w->h >= QRX_SCREEN_H && (w->flags & (QWF_FULLSCREEN | QWF_BORDERLESS)); }
/* the program's window for the picture, and where it goes; locked */
static void aim(Hg *c)
{
    QWin *w, *best = NULL;
    int rw, rh, direct;
    for (w = wm_top; w; w = w->below) {
        if (w->proc != c->proc || w->minimized || (w->flags & (QWF_HIDDEN | QWF_POPUP | QWF_SHELL))) continue;
        if (whole_screen(w)) { best = w; break; }
        if (!best || w->w * w->h > best->w * best->h) best = w;
    }
    c->win = best;
    if (!best) return;
    direct = whole_screen(best);
    rw = direct ? QRX_SCREEN_W : best->w - best->bl - best->br; rh = direct ? QRX_SCREEN_H : best->h - best->bt - best->bb;
    if (rw > c->tw) rw = c->tw;
    if (rh > c->th) rh = c->th;
    if (direct) { rw = QRX_SCREEN_W; rh = QRX_SCREEN_H; }
    if (c->rtt && (direct || rw != c->rttw || rh != c->rtth)) {
        if (best->gl == c->rtt) best->gl = NULL;
        video_free_later(c->rtt); c->rtt = NULL;
    }
    if (!direct && !c->rtt && (c->rtt = sheet_alloc(rw, rh))) { c->rttw = rw; c->rtth = rh; }
    if (direct) qwin_drop_picture(best);
    c->direct = direct; c->rw = rw; c->rh = rh;
    c->kx = (float)rw / c->tw; c->ky = (float)rh / c->th;
}
bool qrx_hg_open(unsigned width, unsigned height)
{
    Hg *c;
    if (!width || !height || width > 2048 || height > 2048 || !(c = need_cur())) return false;
    qrx_lock();
    c->tw = width; c->th = height;
    aim(c);
    fresh(c);
    qrx_unlock();
    qrx_log("3D: %u x %u on the PowerVR2, %s", width, height, c->direct ? "the whole screen" : "in a window");
    return true;
}
static void swap(Hg *c, int wait)
{
    List *l = c->l[c->fill];
    if (c->pending) {
        if (wait) idle(c);
        if (c->pending) return;
    }
    if (l[0].n + l[1].n + l[2].n == 0 && c->empty) return;      /* shown again as it is */
    if (hg_debug && c->frame % 16 == 0) { int i, n = 0, m = 0; for (i = 0; i < MAXTEX; i++) if (c->tex[i]) { n++; m += !c->tex[i]->mem; } qrx_log("3D: frame %d: %d draws, lists of %d %d %d, %d lost, %d without texture; %d textures, %d without memory, %lu KB free", c->frame, c->draws, l[0].n, l[1].n, l[2].n, c->nomem, c->notex, n, m, (unsigned long)pvr_mem_available() / 1024); }
    c->draws = c->nomem = c->notex = 0;
    qrx_lock();
    c->fill ^= 1;
    c->shown = 1; c->empty = 1;
    c->last_ms = qrx_ms();
    c->frame++;
    memcpy(c->bg[c->fill], c->bg[c->fill ^ 1], sizeof c->bg[0]);
    memcpy(c->fog[c->fill], c->fog[c->fill ^ 1], sizeof c->fog[0]);
    aim(c);
    fresh(c);
    c->pending = c->win != NULL;
    qrx_unlock();
    video_dirty();
}
void qrx_hg_present(void) { Hg *c = cur(); if (c) swap(c, 1); }
uint64_t qrx_hg_frames(void) { Hg *c = cur(); return c ? c->frame : 0; }
uint64_t qrx_hg_pixels(void) { return 0; }
bool qrx_hg_active(void) { Hg *c = cur(); return c && c->shown && qrx_ms() - c->last_ms < 500; }
void qrx_hg_release(void) { }
bool qrx_hg_read_frame(void *rgba, unsigned *w, unsigned *h) { (void)rgba; (void)w; (void)h; return false; }
bool qrx_hg_read_target(void *rgba, unsigned *w, unsigned *h) { (void)rgba; (void)w; (void)h; return false; }
int qrx_hg_read565(uint16_t *to, int pitch, int w, int h)
{
    Hg *c = cur();
    const volatile uint16_t *s;
    int x, y, sp, sw, sh;
    if (!c || !c->shown || (!c->direct && !c->rtt)) return 0;
    if (c->direct) { s = vram_s; sp = sw = QRX_SCREEN_W; sh = QRX_SCREEN_H; }
    else { s = c->rtt; sp = 640; sw = c->rttw; sh = c->rtth; }
    for (y = 0; y < h; y++, to = (uint16_t *)((uint8_t *)to + pitch))
        for (x = 0; x < w; x++) to[x] = s[(sh == h ? y : y * sh / h) * sp + (sw == w ? x : x * sw / w)];
    return 1;
}

/* on the desktop's thread */
static void scene(Hg *c, QWin *over)                     /* over: windows from this one up lie on it */
{
    static const int kind[3] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY };
    int i, f = c->fill ^ 1;
    pvr_set_bg_color(c->bg[f][0], c->bg[f][1], c->bg[f][2]);
    pvr_fog_vertex_color(c->fog[f][0], c->fog[f][1], c->fog[f][2]);
    PVR_SET(PVR_PT_ALPHA_REF, c->ptref[f]);
    for (i = 0; i < 3; i++) {
        List *l = &c->l[f][i];
        if (!l->n && !(over && i == 2)) continue;
        pvr_list_begin(kind[i]);
        if (l->n) pvr_prim(l->v, l->n * 32);
        if (over && i == 2) video_overlays(over);
        pvr_list_finish();
    }
}
static void done(Hg *c) { c->pending = 0; sem_signal(&c->done); pvr_set_bg_color(0.06f, 0.09f, 0.16f); }
int hg_pending(void)
{
    Hg *c;
    for (c = hgs; c; c = c->next) if (c->pending) return 1;
    return 0;
}
/* The program whose window has the whole screen and shows its 3D picture: 1 when the screen is its. */
int hg_direct(int blocked, int dirty)
{
    Hg *c;
    QWin *w, *over = NULL;                              /* the controller's menu, keyboard and notes: with the game below them */
    int r = 0;
    qrx_lock();
    for (w = wm_top; w; w = w->below) {
        if (w->minimized || (w->flags & QWF_HIDDEN)) continue;
        if ((w->flags & (QWF_SHELL | QWF_NOFOCUS | QWF_TOPMOST | QWF_DESKTOP)) != (QWF_SHELL | QWF_NOFOCUS | QWF_TOPMOST)) break;
        over = w;
    }
    for (c = hgs; c; c = c->next) {
        if (!c->direct || !c->shown) continue;
        if (c->win != w || !w || blocked || (int)(w->ms2d - c->last_ms) > 600) {        /* not to be seen */
            if (c->pending) done(c); else pvr_set_bg_color(0.06f, 0.09f, 0.16f);
            continue;
        }
        r = 1;
        if (!c->pending && !(over && dirty)) continue;
        if (pvr_wait_ready() < 0) break;
        video_frames++;
        mourn();
        if (over) video_flush();
        pvr_scene_begin();
        scene(c, over);
        pvr_scene_finish();
        if (c->pending) done(c);
    }
    qrx_unlock();
    return r;
}
/* the pictures of windows; the number drawn */
int hg_windows(void)
{
    Hg *c;
    int n = 0;
    qrx_lock();
    mourn();
    for (c = hgs; c; c = c->next) {
        if (!c->pending || c->direct) continue;
        if (c->rtt && c->win) {
            if (n && pvr_wait_ready() < 0) break;
            if (pvr_scene_begin_rtt(c->rtt, c->rttw, c->rtth, 640) == 0) { scene(c, NULL); pvr_scene_finish(); n++; }
            c->win->gl = c->rtt; c->win->gl_w = c->rttw; c->win->gl_h = c->rtth;
        }
        done(c);
    }
    qrx_unlock();
    return n;
}
void hg_window_gone(QWin *w)
{
    Hg *c;
    for (c = hgs; c; c = c->next) if (c->win == w) { c->win = NULL; c->shown = 0; if (c->pending) done(c); }
}
void hg_proc_gone(QProc *p)
{
    Hg **pp, *c;
    Dead *d;
    int i;
    qrx_lock();
    for (pp = &hgs; (c = *pp); pp = &c->next) if (c->proc == p) {
        *pp = c->next;
        if (c->win && c->rtt && c->win->gl == c->rtt) c->win->gl = NULL;
        if (c->rtt) video_free_later(c->rtt);
        pvr_wait_render_done();
        for (d = dead; d; d = d->next) if (d->hg == c) { d->hg = NULL; d->at = video_frames + 2; }
        for (i = 0; i < MAXTEX; i++) if (c->tex[i]) { if (c->tex[i]->mem) mem_free(c->tex[i]->mem); free(c->tex[i]); }
        for (i = 0; i < 6; i++) free(c->l[i / 3][i % 3].v);
        sem_destroy(&c->done);
        free(c);
        break;
    }
    qrx_unlock();
}

/* ------------------------------------------------------------------ clearing */
void qrx_hg_clear(bool color, bool depth, float r, float g, float b, float a, float z)
{
    Hg *c = need_cur();
    List *l;
    (void)a; (void)z;
    if (!c) return;
    l = c->l[c->fill];
    if (color) {
        fresh(c);
        c->empty = 0;
        c->bg[c->fill][0] = gf(r); c->bg[c->fill][1] = gf(g); c->bg[c->fill][2] = gf(b);
    } else if (depth && l[0].n + l[1].n + l[2].n && c->layers < 2) {
        c->layers++; c->layer *= LAYER;
        /* no depth can be cleared twice in one picture: from here on everything lies nearer */
    }
}
void qrx_hg_clear_rect(bool color, bool depth, float r, float g, float b, float a, float z, int x, int y, int w, int h)
{
    Hg *c = need_cur();
    QRXHGState s;
    QRXHGVertex v[4];
    int i;
    if (!c) return;
    if (x <= 0 && y <= 0 && x + w >= c->tw && y + h >= c->th) { qrx_hg_clear(color, depth, r, g, b, a, z); return; }
    if (depth) qrx_hg_clear(false, true, 0, 0, 0, 0, 1);
    if (!color) return;
    qrx_hg_state_default(&s);
    s.depth_write = false;
    for (i = 0; i < 4; i++) {
        v[i] = (QRXHGVertex){ 2.0f * (x + (i == 1 || i == 2 ? w : 0)) / c->tw - 1, 1 - 2.0f * (y + (i > 1 ? h : 0)) / c->th, 0, 1, 0, 0, r, g, b, 1 };
    }
    qrx_hg_draw(&s, v, 4, HG_FAN);
}

/* ------------------------------------------------------------------ triangles */
static Unit *room(Hg *c, int li, int n)
{
    List *l = &c->l[c->fill][li];
    if (l->n + n > l->cap) {
        List *all = c->l[c->fill];
        int cap = l->cap ? l->cap + l->cap / 2 : 512;
        Unit *v;
        while (cap < l->n + n) cap += 512;
        if (all[0].n + all[1].n + all[2].n + n > MAXUNITS || !(v = memalign(32, cap * sizeof *v))) { c->nomem++; return NULL; }
        if (l->n) memcpy(v, l->v, l->n * sizeof *v);
        free(l->v);
        l->v = v; l->cap = cap;
    }
    l->n += n;
    return l->v + l->n - n;
}
static int blendf(int f)
{
    static const uint8_t t[10] = { PVR_BLEND_ZERO, PVR_BLEND_ONE, PVR_BLEND_DESTCOLOR, PVR_BLEND_INVDESTCOLOR, PVR_BLEND_SRCALPHA,
                                   PVR_BLEND_INVSRCALPHA, PVR_BLEND_DESTALPHA, PVR_BLEND_INVDESTALPHA, PVR_BLEND_DESTCOLOR, PVR_BLEND_INVDESTCOLOR };
    return t[f > 9 ? 1 : f];
}
static int cmpf(int f, int flip)
{
    static const uint8_t t[8] = { PVR_DEPTHCMP_NEVER, PVR_DEPTHCMP_GREATER, PVR_DEPTHCMP_EQUAL, PVR_DEPTHCMP_GEQUAL,
                                  PVR_DEPTHCMP_LESS, PVR_DEPTHCMP_NOTEQUAL, PVR_DEPTHCMP_LEQUAL, PVR_DEPTHCMP_ALWAYS };
    static const uint8_t back[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };
    f &= 7;
    return t[flip ? back[f] : f];
}
typedef struct { Hg *c; Tex *t; int li, clip, persp, fogged, dt, inv; float ox, oy, hx, hy, su, sv, fe, fk; const QRXHGState *s; } Draw;
static int header(Draw *d)
{
    Hg *c = d->c;
    const QRXHGState *s = d->s;
    static const int kind[3] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY };
    pvr_poly_cxt_t x;
    pvr_poly_hdr_t *h;
    Tex *t = d->t;
    int li = d->li;
    if (c->hok[li] && !memcmp(&c->hs[li], s, sizeof *s)) return 1;
    if (t) {
        static const int fmts[5] = { PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB1555, 0, 0, PVR_TXRFMT_ARGB4444 };
        int f = fmts[t->fmt] | (t->flat ? PVR_TXRFMT_NONTWIDDLED | PVR_TXRFMT_X32_STRIDE : PVR_TXRFMT_TWIDDLED);
        pvr_poly_cxt_txr(&x, kind[li], f, t->flat ? 1024 : t->tw, t->flat ? pot8(t->th) : t->th, t->mem, t->linear ? PVR_FILTER_BILINEAR : PVR_FILTER_NONE);
        x.txr.env = s->env == HG_ENV_REPLACE ? PVR_TXRENV_REPLACE : s->env == HG_ENV_DECAL ? PVR_TXRENV_DECAL : PVR_TXRENV_MODULATEALPHA;
        x.txr.uv_clamp = (t->wrap_s && !t->flat ? 0 : PVR_UVCLAMP_U) | (t->wrap_t && !t->flat ? 0 : PVR_UVCLAMP_V);
        x.txr.alpha = t->fmt ? PVR_TXRALPHA_ENABLE : PVR_TXRALPHA_DISABLE;
    } else pvr_poly_cxt_col(&x, kind[li]);
    x.gen.alpha = li == L_OP ? PVR_ALPHA_DISABLE : PVR_ALPHA_ENABLE;
    x.gen.culling = PVR_CULLING_NONE;
    if (t && s->fog) { x.gen.fog_type = PVR_FOG_VERTEX; x.gen.specular = PVR_SPECULAR_ENABLE; }
    x.depth.comparison = s->depth_test ? cmpf(s->depth_func, s->depth_flip) : PVR_DEPTHCMP_ALWAYS;
    x.depth.write = s->depth_test && s->depth_write ? PVR_DEPTHWRITE_ENABLE : PVR_DEPTHWRITE_DISABLE;
    if (li == L_TR) {
        if (s->blend) { x.blend.src = blendf(s->src); x.blend.dst = blendf(s->dst); }
        else if (s->alpha_test && t && t->fmt) { x.blend.src = PVR_BLEND_SRCALPHA; x.blend.dst = PVR_BLEND_INVSRCALPHA; }
        else { x.blend.src = PVR_BLEND_ONE; x.blend.dst = PVR_BLEND_ZERO; }
    }
    if (!(h = (pvr_poly_hdr_t *)(void *)room(c, li, 1))) return 0;
    pvr_poly_compile(h, &x);
    c->hs[li] = *s; c->hok[li] = 1;
    return 1;
}
static inline uint32_t c8(float f) { int i = (int)(f * 255.0f + 0.5f); return i < 0 ? 0 : i > 255 ? 255 : i; }
static inline void put(const Draw *d, Unit *o, const QRXHGVertex *v, float iw, int last)
{
    pvr_vertex_t *p = (pvr_vertex_t *)(void *)o;
    Hg *c = d->c;
    float q = iw, r = v->r, g = v->g, b = v->b;
    if (!d->persp) {                                    /* a parallel projection: z where the others have 1/w */
        q = c->b != 0 ? (v->z * iw - c->a) / c->b : 1;
        if (!(q > 1e-6f)) q = 1e-6f;
        if (q > 1e4f) q = 1e4f;
        if (d->s->depth_flip && c->b < 0) q = 1;
    }
    p->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    p->x = d->ox + v->x * iw * d->hx;
    p->y = d->oy - v->y * iw * d->hy;
    p->z = q * c->layer;
    p->u = v->u * d->su; p->v = v->v * d->sv;
    p->oargb = 0;
    if (d->fogged) {
        float f = (v->w - d->s->fog_start) * d->fk;
        f = f < 0 ? 0 : f > 1 ? 1 : f;
        if (d->t) p->oargb = c8(f) << 24;
        else { r += (d->s->fog_rgb[0] - r) * f; g += (d->s->fog_rgb[1] - g) * f; b += (d->s->fog_rgb[2] - b) * f; }
    }
    if (gon) { const uint8_t *l = d->inv ? gilut : glut; p->argb = c8(v->a) << 24 | l[c8(r)] << 16 | l[c8(g)] << 8 | l[c8(b)]; }
    else p->argb = c8(v->a) << 24 | c8(r) << 16 | c8(g) << 8 | c8(b);
}
static float dist(const QRXHGVertex *v, int k)
{
    return k == 0 ? v->w - NEARW : k == 1 ? v->z : k == 2 ? v->x + v->w : k == 3 ? v->w - v->x : k == 4 ? v->y + v->w : v->w - v->y;
}
static int clip(QRXHGVertex *in, int n, QRXHGVertex *out, int k)
{
    int i, j, m = 0;
    for (i = 0; i < n; i++) {
        const QRXHGVertex *p = &in[i], *q = &in[i + 1 < n ? i + 1 : 0];
        float a = dist(p, k), b = dist(q, k);
        if (a >= 0) out[m++] = *p;
        if ((a >= 0) != (b >= 0)) {
            const float *x = &p->x, *y = &q->x;
            float *z = &out[m++].x, t = a / (a - b);
            for (j = 0; j < 10; j++) z[j] = x[j] + (y[j] - x[j]) * t;
        }
    }
    return m;
}
/* A convex polygon of 3 or more vertices */
static void poly(Draw *d, const QRXHGVertex *const *in, int n)
{
    QRXHGVertex ca[16], cb[16];
    const QRXHGVertex *p[16];
    float iw[16];
    Unit *o;
    Hg *c = d->c;
    int i, k, m = n, out[6] = { 0 }, persp = 0;
    for (i = 0; i < n; i++) {
        const QRXHGVertex *v = in[i];
        out[0] += v->w < NEARW; out[1] += v->z < 0;
        out[2] += v->x < -v->w; out[3] += v->x > v->w; out[4] += v->y < -v->w; out[5] += v->y > v->w;
        p[i] = v;
    }
    for (k = 0; k < 6; k++) if (out[k] == n) return;
    if (out[0] || (out[1] && d->dt) || (d->clip && (out[2] | out[3] | out[4] | out[5]))) {
        for (i = 0; i < n; i++) ca[i] = *in[i];
        for (k = 0; k < 6; k++) {
            if (!out[k] || (k == 1 && !d->dt) || (k > 1 && !d->clip)) continue;
            m = clip(ca, m, cb, k);
            if (m < 3) return;
            memcpy(ca, cb, m * sizeof ca[0]);
        }
        for (i = 0; i < m; i++) p[i] = &ca[i];
    }
    for (i = 0; i < m; i++) { if (p[i]->w != 1.0f) persp = 1; iw[i] = p[i]->w == 1.0f ? 1.0f : 1.0f / p[i]->w; }
    if (d->s->cull) {
        float ax = p[0]->x * iw[0], ay = p[0]->y * iw[0], area = 0;
        for (i = 1; i + 1 < m; i++)
            area += (p[i]->x * iw[i] - ax) * (p[i + 1]->y * iw[i + 1] - ay) - (p[i + 1]->x * iw[i + 1] - ax) * (p[i]->y * iw[i] - ay);
        if (area == 0 || ((area > 0) == (d->s->front_ccw != 0)) != (d->s->cull == HG_CULL_BACK)) return;
    }
    if (persp && d->dt && d->s->depth_write) {          /* how the program's depth hangs on w */
        float r = iw[1] - iw[0];
        if (fabsf(r) > 0.1f * iw[0]) {
            float b = (p[1]->z * iw[1] - p[0]->z * iw[0]) / r;
            if ((b < 0) == !d->s->depth_flip && b != 0) { c->b = b; c->a = p[0]->z * iw[0] - b * iw[0]; }
        }
    }
    d->persp = persp || !d->dt;
    if (!header(d) || !(o = room(c, d->li, m))) return;
    for (i = 0; i < m; i++) { k = i & 1 ? (i + 1) / 2 : (m - i / 2) % m; put(d, o + i, p[k], iw[k], i == m - 1); }
}
void qrx_hg_draw(const QRXHGState *st, const QRXHGVertex *v, unsigned n, int kind)
{
    Hg *c = need_cur();
    QRXHGState s;
    Draw d;
    const QRXHGVertex *p[8];
    unsigned i;
    int vx, vy, vw, vh, holes, order, depth;
    if (!c || n < 3 || (!st->color_write)) return;
    memset(&s, 0, sizeof s);                            /* states are compared byte by byte */
#define COPY(f) s.f = st->f
    COPY(blend); COPY(src); COPY(dst); COPY(depth_test); COPY(depth_write); COPY(depth_func); COPY(cull); COPY(front_ccw);
    COPY(alpha_test); COPY(alpha_func); COPY(alpha_ref); COPY(texture); COPY(env); COPY(depth_flip);
    if (st->fog && st->fog_end != st->fog_start) { COPY(fog); COPY(fog_rgb[0]); COPY(fog_rgb[1]); COPY(fog_rgb[2]); COPY(fog_start); COPY(fog_end); }
    if (s.blend && s.src == HG_BLEND_ONE && s.dst == HG_BLEND_ZERO) s.blend = false;
    if (s.alpha_func != HG_CMP_GREATER && s.alpha_func != HG_CMP_GEQUAL) s.alpha_test = false;
    if (!s.depth_test || (s.depth_func & 7) == HG_CMP_ALWAYS) { if (!s.depth_write) s.depth_test = false; }
    d.t = get(c, s.texture);
    if (d.t && !d.t->mem) d.t = NULL;
    c->draws++; if (!d.t && s.texture) c->notex++;
    if (!d.t) s.texture = 0; else d.t->used = c->frame;
    /* holes: alpha testing that can reject something */
    holes = s.alpha_test && ((d.t && d.t->fmt) || (s.blend && v[0].a < 1));
    if (!holes) s.alpha_test = false;
    depth = s.depth_test && (s.depth_func & 7) != HG_CMP_ALWAYS && s.depth_write;
    order = c->tr_free || ((!depth) && (c->pt_free || c->l[c->fill][L_TR].n));
    d.li = s.blend || order ? L_TR : holes ? depth ? L_PT : L_TR : L_OP;
    if (d.li == L_PT) c->pt_free = 1;
    if (d.li == L_TR && !depth && !(s.depth_test && (s.depth_func & 7) != HG_CMP_ALWAYS)) c->tr_free = 1;
    if (d.li == L_PT) { int r = (int)(s.alpha_ref * 255.0f) + 1; c->ptref[c->fill] = r > 255 ? 255 : r; }
    c->empty = 0;
    vx = 0; vy = 0; vw = c->tw; vh = c->th;
    if (st->vw > 0 && st->vh > 0) { vx = st->vx; vy = st->vy; vw = st->vw; vh = st->vh; }
    d.c = c; d.s = &s;
    d.inv = gon && s.blend && s.src == HG_BLEND_ZERO && s.dst == HG_BLEND_INV_SRC_COLOR;
    if (d.inv && d.t && !d.t->inv) invert(c, d.t);
    d.dt = s.depth_test;
    d.clip = vx > 0 || vy > 0 || vx + vw < c->tw || vy + vh < c->th;
    d.hx = vw * 0.5f * c->kx; d.hy = vh * 0.5f * c->ky;
    d.ox = vx * c->kx + d.hx; d.oy = vy * c->ky + d.hy;
    if (c->direct && video_overscan_pct) {
        float k = 1 - video_overscan_pct / 100.0f;
        d.hx *= k; d.hy *= k; d.ox = d.ox * k + QRX_SCREEN_W * (1 - k) / 2; d.oy = d.oy * k + QRX_SCREEN_H * (1 - k) / 2;
    }
    d.su = d.sv = 1;
    if (d.t && d.t->flat) { d.su = d.t->tw / 1024.0f; d.sv = (float)d.t->th / pot8(d.t->th); }
    d.fogged = s.fog;
    if (s.fog) { d.fk = 1.0f / (s.fog_end - s.fog_start); for (i = 0; i < 3; i++) c->fog[c->fill][i] = gf(s.fog_rgb[i]); }
    switch (kind) {
    case HG_TRIANGLES:
        for (i = 0; i + 2 < n; i += 3) { p[0] = v + i; p[1] = v + i + 1; p[2] = v + i + 2; poly(&d, p, 3); }
        break;
    case HG_STRIP:
        for (i = 0; i + 2 < n; i++) { p[0] = v + (i & 1 ? i + 1 : i); p[1] = v + (i & 1 ? i : i + 1); p[2] = v + i + 2; poly(&d, p, 3); }
        break;
    case HG_QUADS:
        for (i = 0; i + 3 < n; i += 4) { p[0] = v + i; p[1] = v + i + 1; p[2] = v + i + 2; p[3] = v + i + 3; poly(&d, p, 4); }
        break;
    case HG_FAN:
        for (i = 1; i + 1 < n; ) {                      /* parts of up to eight corners */
            int k = 0;
            p[k++] = v; p[k++] = v + i;
            while (k < 8 && i + 1 < n) p[k++] = v + ++i;
            poly(&d, p, k);
        }
    }
}
void qrx_hg_triangles(const QRXHGState *s, const QRXHGVertex *v, unsigned n) { qrx_hg_draw(s, v, n, HG_TRIANGLES); }
