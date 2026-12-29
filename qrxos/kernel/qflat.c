/* The accelerator for programs with a renderer of their own: textured quads in screen coordinates,
 * drawn in their order by the PowerVR2 into a picture of the sheet and handed back row by row, so the
 * program can go on drawing over them. Pixels no quad covers are FLAT_KEY. Everything is done when
 * qflat_run returns; the caller need not wait for the desktop. */
#include "kernel.h"
#include <dc/pvr.h>
#include <dc/sq.h>
#include <arch/cache.h>
#include <malloc.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#define FLAT_KEY 0xF81F
#define MAXT 256
#define SHEET_PITCH 640
#define MAXV 6000                               /* what the vertex buffer holds beside headers */
typedef struct { void *mem; pvr_poly_hdr_t hdr; float ku, kv; short w, h; } FTex;
static struct { QProc *proc; void *pic, *net; int w, h; FTex *t; uint16_t *tmp; pvr_poly_hdr_t neth; } f;   /* net: every other pixel */

static void shut(void)                          /* locked */
{
    int i;
    pvr_wait_ready(); pvr_wait_render_done();
    for (i = 0; f.t && i < MAXT; i++) if (f.t[i].mem) pvr_mem_free(f.t[i].mem);
    free(f.t); free(f.tmp);
    if (f.net) pvr_mem_free(f.net);
    if (f.pic) video_free_later(f.pic);
    memset(&f, 0, sizeof f);
}
void qflat_proc_gone(QProc *p) { qrx_lock(); if (f.proc == p) shut(); qrx_unlock(); }
void qflat_close(void) { qflat_proc_gone(proc_current()); }
static int bufs(QProc *p)                       /* locked: what qflat needs of the main memory */
{
    if (f.proc && f.proc != p) return 0;
    if (!f.t && (f.t = memalign(32, MAXT * sizeof *f.t))) memset(f.t, 0, MAXT * sizeof *f.t);       /* the headers want to be at a multiple of 32 */
    if (!f.tmp) f.tmp = memalign(32, 256 * 256 * 2);
    f.proc = p;
    return f.t && f.tmp;
}
/* For the start of a program that is going to fill the memory: later there may be no 128 KB in one piece */
int qflat_reserve(void)
{
    int ok;
    qrx_lock();
    ok = bufs(proc_current());
    if (!ok && f.proc == proc_current()) shut();
    qrx_unlock();
    return ok;
}
/* A picture of w x h. One program at a time; 0: no memory, or another program has it. */
int qflat_open(int w, int h)
{
    QProc *p = proc_current();
    int ok = 0;
    if (w < 32 || h < 32 || w > 640 || h > 480 || (w & 31)) return 0;
    qrx_lock();
    if (f.proc == p && f.w && (f.w != w || f.h != h)) shut();
    if (!f.proc || (f.proc == p && !f.w)) {
        pvr_poly_cxt_t c;
        int i;
        bufs(p); f.w = w; f.h = h; f.pic = sheet_alloc(w, h);
        f.net = pvr_mem_malloc(8 * 8 * 2);
        if (!f.t || !f.tmp || !f.pic || !f.net) shut();
        else {
            for (i = 0; i < 64; i++) f.tmp[i] = (i ^ i >> 3) & 1 ? 0xFFFF : 0x7FFF;
            sq_cpy(f.net, f.tmp, 128);
            pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_NONTWIDDLED, 8, 8, f.net, PVR_FILTER_NONE);
            c.gen.culling = PVR_CULLING_NONE;
            c.gen.shading = PVR_SHADE_FLAT;
            c.txr.env = PVR_TXRENV_MODULATE;
            pvr_poly_compile(&f.neth, &c);
        }
    }
    ok = f.proc == p;
    qrx_unlock();
    return ok;
}
void qflat_drop(int id)
{
    if (id < 0 || id >= MAXT || !f.t || !f.t[id].mem) return;
    qrx_lock(); pvr_mem_free(f.t[id].mem); f.t[id].mem = NULL; qrx_unlock();
}
/* RGB565 texels, pitch in bytes; keyed: those equal to key are not drawn. 0: no memory. A slot is filled anew without further ado. */
int qflat_texture(int id, const void *pix, int pitch, int w, int h, int keyed, unsigned key)
{
    pvr_poly_cxt_t c;
    FTex *t;
    int tw = 16, th = 8, x, y;
    if (f.proc != proc_current() || id < 0 || id >= MAXT || w < 1 || h < 1 || w > 256 || h > 256) return 0;
    while (tw < w) tw <<= 1;
    while (th < h) th <<= 1;
    t = &f.t[id];
    if (t->mem && t->w * t->h != tw * th) qflat_drop(id);
    if (!t->mem) {
        qrx_lock();
        if ((int)pvr_mem_available() >= tw * th * 2) {
            extern int dbglog_level;
            int l = dbglog_level;
            dbglog_set_level(DBG_DEAD);         /* a full memory is no news */
            t->mem = pvr_mem_malloc(tw * th * 2);
            dbglog_set_level(l);
        }
        qrx_unlock();
        if (!t->mem) return 0;
    }
    t->w = tw; t->h = th;
    for (y = 0; y < th; y++) {
        const uint16_t *s = (const uint16_t *)((const uint8_t *)pix + (y < h ? y : h - 1) * pitch);
        uint16_t *d = f.tmp + y * tw;
        if (keyed) for (x = 0; x < w; x++) d[x] = s[x] == key ? 0 : 0x8000 | (s[x] >> 1 & 0x7FE0) | (s[x] & 31);
        else for (x = 0; x < w; x++) d[x] = s[x] == FLAT_KEY ? 0xF01E : s[x];
        for (; x < tw; x++) d[x] = d[w - 1];
    }
    sq_cpy(t->mem, f.tmp, tw * th * 2);
    t->ku = (float)w / tw; t->kv = (float)h / th;
    pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, (keyed ? PVR_TXRFMT_ARGB1555 : PVR_TXRFMT_RGB565) | PVR_TXRFMT_NONTWIDDLED, tw, th, t->mem, PVR_FILTER_NONE);
    c.gen.culling = PVR_CULLING_NONE;
    c.gen.shading = PVR_SHADE_FLAT;
    c.txr.env = PVR_TXRENV_REPLACE;
    c.txr.uv_clamp = PVR_UVCLAMP_UV;
    if (!keyed) { c.blend.src = PVR_BLEND_ONE; c.blend.dst = PVR_BLEND_ZERO; }
    pvr_poly_compile(&t->hdr, &c);
    return 1;
}
/* Corners go round: texels (0,0) (w,0) (w,h) (0,h). Along edges that are not parallel the texture runs
 * evenly, as in span renderers, not in the two halves of a pair of triangles: such quads get more bands. */
static int emit(const QFlatQuad *q, float z, int room)
{
    static int last;
    FTex *t = q->tex < 0 ? NULL : &f.t[q->tex];
    float x[4], y[4], cx = 0, cy = 0, k;
    pvr_vertex_t v[2 * 9 + 1] __attribute__((aligned(32))), *p = v;
    int i, n;
    if (room == MAXV) last = -2;
    for (i = 0; i < 4; i++) { x[i] = q->x[i]; y[i] = q->y[i]; cx += x[i]; cy += y[i]; }
    for (i = 0; i < 4; i++) { if (x[i] * 4 > cx) x[i] += 1; if (y[i] * 4 > cy) y[i] += 1; }  /* the last column and row belong to it */
    if (x[0] == x[1] && x[1] == x[2] && x[2] == x[3]) { if (fabsf(y[0] - y[1]) < fabsf(y[1] - y[2])) x[1]++, x[2]++; else x[2]++, x[3]++; }
    if (y[0] == y[1] && y[1] == y[2] && y[2] == y[3]) { if (fabsf(x[0] - x[1]) < fabsf(x[1] - x[2])) y[1]++, y[2]++; else y[2]++, y[3]++; }
    k = fabsf(x[0] - x[1] + x[2] - x[3]) + fabsf(y[0] - y[1] + y[2] - y[3]);
    n = k < 4 ? 1 : k > 32 ? 8 : (int)(k / 4);
    if (room < 2000 || !t) n = 1;
    if (last != q->tex) { memcpy(p++, t ? &t->hdr : &f.neth, 32); last = q->tex; }
    for (i = 0; i <= n; i++) {
        float s = (float)i / n, tv = t ? s * t->kv : 0;
        p[0].flags = PVR_CMD_VERTEX; p[1].flags = i == n ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
        p[0].x = x[0] + (x[3] - x[0]) * s; p[0].y = y[0] + (y[3] - y[0]) * s; p[0].z = z; p[0].u = 0; p[0].v = tv;
        p[1].x = x[1] + (x[2] - x[1]) * s; p[1].y = y[1] + (y[2] - y[1]) * s; p[1].z = z; p[1].u = t ? t->ku : 0; p[1].v = tv;
        if (!t) { int k; for (k = 0; k < 2; k++) { p[k].u = p[k].x * 0.125f; p[k].v = p[k].y * 0.125f; } }
        p[0].argb = p[1].argb = t ? 0xFFFFFFFF : 0xFF000000; p[0].oargb = p[1].oargb = 0;
        p += 2;
    }
    pvr_prim(v, (p - v) * 32);
    return 2 * n + 2;
}
/* Draws n quads. Then *y0..*y1 are the rows to fetch. */
int qflat_run(const QFlatQuad *q, int n, int *y0, int *y1)
{
    int i, j, room = MAXV, lo = f.h, hi = 0, ok = 0;
    if (f.proc != proc_current()) return 0;
    qrx_lock();
    if (pvr_wait_ready() == 0) {
        pvr_set_bg_color(1, 0, 1);
        if (pvr_scene_begin_rtt(f.pic, f.w, f.h, SHEET_PITCH) == 0) {
            pvr_list_begin(PVR_LIST_TR_POLY);
            for (i = 0; i < n && room > 20; i++) {
                int a = 32767, b = -32768, c = 32767, d = -32768;
                for (j = 0; j < 4; j++) { if (q[i].x[j] < a) a = q[i].x[j]; if (q[i].x[j] > b) b = q[i].x[j]; if (q[i].y[j] < c) c = q[i].y[j]; if (q[i].y[j] > d) d = q[i].y[j]; }
                if (b < 0 || d < 0 || a >= f.w || c >= f.h || q[i].tex >= MAXT || (q[i].tex >= 0 && !f.t[q[i].tex].mem)) continue;
                if (c < lo) lo = c;
                if (d >= hi) hi = d + 1;
                room -= emit(&q[i], 1.0f + i * (1.0f / 4096), room);
            }
            pvr_list_finish();
            ok = pvr_scene_finish() == 0 && pvr_wait_ready() == 0 && pvr_wait_render_done() == 0;
        }
        pvr_set_bg_color(0.06f, 0.09f, 0.16f);
    }
    qrx_unlock();
    *y0 = lo < 0 ? 0 : lo; *y1 = hi > f.h ? f.h : hi;
    return ok;
}
/* A row of the picture, in cached memory until the next call. */
const uint16_t *qflat_row(int y)
{
    uint8_t *s;
    if (f.proc != proc_current() || y < 0 || y >= f.h) return NULL;
    s = (uint8_t *)((((uintptr_t)f.pic + y * SHEET_PITCH * 2) & 0x1FFFFFFF) | 0x80000000);
    dcache_inval_range((uintptr_t)s, f.w * 2);
    return (const uint16_t *)s;
}
