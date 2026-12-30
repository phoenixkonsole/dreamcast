/* The window system: windows are RGB565 pictures in main memory, the PowerVR2 puts them on the
 * screen as textured quads. The CPU only uploads what changed; moving, previews, the overview,
 * translucency and the overscan margin cost nothing but a few vertices. */
#include "kernel.h"
#include "qrx/qgl.h"
#include <dc/pvr.h>
#include <dc/sq.h>
#include <malloc.h>
#include <arch/cache.h>
#include <string.h>

QWin *wm_top, *wm_bottom, *wm_active;
int wm_mx = QRX_SCREEN_W / 2, wm_my = QRX_SCREEN_H / 2;
unsigned wm_buttons;
int video_overscan_pct, video_frames, video_gl_busy;
int expo_on;
float expo_t;
QWin *peek_win;
int peek_x;
static mutex_t wm_mutex = RECURSIVE_MUTEX_INITIALIZER;
static volatile int need = 1;
static pvr_ptr_t wall_tex, cursor_tex;
static int cascade;

void qrx_lock(void) { mutex_lock(&wm_mutex); }
void qrx_unlock(void) { mutex_unlock(&wm_mutex); }
int qrx_trylock(int ms) { return mutex_lock_timed(&wm_mutex, ms) == 0; }
int video_owner(void) { kthread_t *t = wm_mutex.holder; return t > (kthread_t *)0x8C000000 ? (int)t->tid : -1; }
void video_dirty(void) { need = 1; }

/* The PowerVR has one stride register for a whole scene. All pictures therefore live in one sheet
 * of texture memory, SHEET_W pixels wide, and each is a rectangle in it: window contents, the
 * wallpaper and the pictures programs render in 3D. */
#define SHEET_W 640
#define SHEET_MAX 80
static uint8_t *sheet;
static int sheet_h;
static struct srect { int used, x, y, w, h, free_at; QProc *proc; } rects[SHEET_MAX];     /* proc: a program's memory */

static int sheet_fits(int x, int y, int w, int h, int *next)
{
    int i;
    if (x + w > SHEET_W) return 0;
    for (i = 0; i < SHEET_MAX; i++) {
        struct srect *r = &rects[i];
        if (r->used && x < r->x + r->w && r->x < x + w && y < r->y + r->h && r->y < y + h) {
            if (r->y + r->h < *next) *next = r->y + r->h;
            return 0;
        }
    }
    return 1;
}
static struct srect *sheet_find(void *t);
static void *sheet_take(int w, int h)
{
    int i, x, y, slot = -1;
    w = (w + 31) & ~31;
    for (i = 0; i < SHEET_MAX; i++) if (!rects[i].used) { slot = i; break; }
    if (slot < 0) return NULL;
    for (y = 0; y + h <= sheet_h; ) {
        int next = sheet_h;
        for (x = 0; x + w <= SHEET_W; x += 32)
            if (sheet_fits(x, y, w, h, &next)) {
                rects[slot] = (struct srect){ 1, x, y, w, h, 0, NULL };
                return sheet + (y * SHEET_W + x) * 2;
            }
        if (next <= y) break;
        y = next;
    }
    return NULL;
}
void *sheet_alloc(int w, int h)
{
    void *t = sheet_take(w, h);
    if (!t && pad_room_gone()) t = sheet_take(w, h);
    if (!t && input_debug) {
        int i;
        for (i = 0; i < SHEET_MAX; i++) if (rects[i].used) qrx_log("sheet: %d x %d wanted; %d,%d %d x %d%s", w, h, rects[i].x, rects[i].y, rects[i].w, rects[i].h, rects[i].free_at ? " due" : "");
    }
    return t;
}
/* the same at the very end, where it splits nothing */
void *sheet_last(int w, int h)
{
    int i, next = 0;
    for (i = 0; i < SHEET_MAX && rects[i].used; i++) ;
    if (i == SHEET_MAX || !sheet_fits(SHEET_W - w, sheet_h - h, w, h, &next)) return NULL;
    rects[i] = (struct srect){ 1, SHEET_W - w, sheet_h - h, w, h, 0, NULL };
    return sheet + ((sheet_h - h) * SHEET_W + SHEET_W - w) * 2;
}
static struct srect *sheet_find(void *t)
{
    int i, off = ((uint8_t *)t - sheet) / 2;
    for (i = 0; i < SHEET_MAX; i++)
        if (rects[i].used && rects[i].x == off % SHEET_W && rects[i].y == off / SHEET_W && !rects[i].free_at) return &rects[i];
    return NULL;
}
/* When the 16 MB are full: texture memory nobody uses, for programs that take it instead. Through
 * the cache, which writes whole lines: single bytes do not reach texture memory otherwise. */
#define SPARE_KEEP (700 * 1024)
void *qrx_spare_memory(size_t *n)
{
    uint8_t *t;
    int h = 64;
    *n = SHEET_W * 2 * h;
    qrx_lock();
    t = video_sheet_free() < SPARE_KEEP + *n ? NULL : sheet_take(SHEET_W, h);
    if (t) {                                            /* a whole picture has to fit in one piece afterwards */
        void *whole = sheet_take(SHEET_W, QRX_SCREEN_H);
        if (whole) sheet_free_now(whole); else { sheet_free_now(t); t = NULL; }
    }
    if (t) sheet_find(t)->proc = proc_current();
    qrx_unlock();
    if (!t) return NULL;
    t = (uint8_t *)(((uintptr_t)t & 0x1FFFFFFF) | 0x80000000);
    dcache_inval_range((uintptr_t)t, *n);
    memset(t, 0, *n);
    return t;
}
static void spare_gone(QProc *p)
{
    int i;
    for (i = 0; i < SHEET_MAX; i++)
        if (rects[i].used && rects[i].proc == p) {
            dcache_purge_range((((uintptr_t)sheet + (rects[i].y * SHEET_W + rects[i].x) * 2) & 0x1FFFFFFF) | 0x80000000, rects[i].h * SHEET_W * 2);
            rects[i].used = 0; rects[i].proc = NULL;
        }
}
/* A texture may still be in the frame the PowerVR draws: freed three frames later. */
void video_free_later(void *t)
{
    struct srect *r = t ? sheet_find(t) : NULL;
    if (r) r->free_at = video_frames + 3;
    need = 1;
}
/* memory that no picture shows any more; 0 when it is none of the sheet's */
int sheet_free_now(void *t)
{
    struct srect *r = (uint8_t *)t >= sheet && (uint8_t *)t < sheet + sheet_h * SHEET_W * 2 ? sheet_find(t) : NULL;
    if (r) r->used = 0;
    return r != NULL;
}
static void free_due(void)
{
    int i;
    for (i = 0; i < SHEET_MAX; i++)
        if (rects[i].used && rects[i].free_at) { if (video_frames >= rects[i].free_at) rects[i].used = 0; else need = 1; }
}
uint32_t video_sheet_free(void)
{
    int i, n = SHEET_W * sheet_h;
    for (i = 0; i < SHEET_MAX; i++) if (rects[i].used) n -= rects[i].w * rects[i].h;
    return n * 2;
}

static int pot(int n)
{ int p = 8; while (p < n) p <<= 1; return p; }

/* rows of 16-bit pixels to the sheet; x and w are multiples of 16 pixels (32 bytes) */
static void upload(void *tex, const uint16_t *pix, int spitch, int x, int y, int w, int h)
{
    int i;
    for (i = 0; i < h; i++)
        sq_cpy((uint8_t *)tex + ((y + i) * SHEET_W + x) * 2, pix + (y + i) * spitch + x, w * 2);
}

/* ------------------------------------------------------------------ windows */
int wm_listed(QWin *w) { return !(w->flags & (QWF_SHELL | QWF_DESKTOP | QWF_HIDDEN | QWF_POPUP)); }

static void over_gone(QWin *w), over_forget(QWin *w);
/* The menus over a game that has all of the memory: what they are drawn in lies in texture memory
 * too, whole rows of the sheet, through the cache like qrx_spare_memory(). */
#define CACHED(t) (((uintptr_t)(t) & 0x1FFFFFFF) | 0x80000000)
static uint16_t *pix_in_sheet(int bytes)
{
    void *t = sheet_alloc(SHEET_W, (bytes + SHEET_W * 2 - 1) / (SHEET_W * 2));
    if (!t) return NULL;
    dcache_inval_range(CACHED(t), bytes);
    return (uint16_t *)CACHED(t);
}
static void pix_free(uint16_t *pix)
{
    uintptr_t off = CACHED(pix) - CACHED(sheet);
    struct srect *r = pix && sheet && off < (uintptr_t)sheet_h * SHEET_W * 2 ? sheet_find(sheet + off) : NULL;
    if (!r) { free(pix); return; }
    dcache_purge_range(CACHED(pix), r->h * SHEET_W * 2);
    r->used = 0;
}
static int win_memory(QWin *w, int nw, int nh)
{
    int sw = (w->flags & QWF_SCALED) ? w->src_w : nw, sh = (w->flags & QWF_SCALED) ? w->src_h : nh;
    int pitch = (sw + 31) & ~31;
    uint16_t *pix = NULL;
    void *tex;
    if (!(w->flags & QWF_NOBACKING)) {
        pix = memalign(32, pitch * sh * 2);
        if (!pix && (w->flags & QWF_SHELL) && (w->flags & QWF_TOPMOST)) pix = pix_in_sheet(pitch * sh * 2);
        if (!pix) return 0;
        memset(pix, 0, pitch * sh * 2);
    }
    tex = sheet_alloc(pitch, sh);
    if (!tex) { pix_free(pix); return 0; }
    if (!pix) { int i; for (i = 0; i < sh; i++) sq_set((uint8_t *)tex + i * SHEET_W * 2, 0, pitch * 2); }
    if (pix && w->bm.pix) {                             /* what was drawn stays */
        int i, cw = w->bm.w - w->bl - w->br, ch = w->bm.h - w->bt - w->bb;
        if (cw > sw - w->bl - w->br) cw = sw - w->bl - w->br;
        if (ch > sh - w->bt - w->bb) ch = sh - w->bt - w->bb;
        for (i = 0; i < ch; i++) memcpy(pix + (w->bt + i) * pitch + w->bl, w->bm.pix + (w->bt + i) * w->bm.pitch + w->bl, cw * 2);
    }
    pix_free(w->bm.pix);
    over_gone(w);
    video_free_later(w->tex);
    w->bm.pix = pix; w->bm.w = sw; w->bm.h = sh; w->bm.pitch = pitch;
    w->tex = tex; w->tex_pitch = SHEET_W; w->tex_h = sh;
    w->w = nw; w->h = nh;
    w->dx0 = w->dy0 = 0; w->dx1 = sw; w->dy1 = sh;
    return 1;
}
static void unlink_win(QWin *w)
{
    if (w->above) w->above->below = w->below; else if (wm_top == w) wm_top = w->below;
    if (w->below) w->below->above = w->above; else if (wm_bottom == w) wm_bottom = w->above;
    w->above = w->below = NULL;
}
static int layer(const QWin *w) { return w->flags & QWF_DESKTOP ? 0 : w->flags & QWF_TOPMOST ? 2 : 1; }
static void link_front(QWin *w)
{
    QWin *p = wm_top;                                   /* the first one of our layer or below */
    while (p && layer(p) > layer(w)) p = p->below;
    w->below = p;
    w->above = p ? p->above : wm_bottom;
    if (w->above) w->above->below = w; else wm_top = w;
    if (p) p->above = w; else wm_bottom = w;
}
static void link_back(QWin *w)
{
    QWin *p = wm_bottom;                                /* the last one of our layer or above */
    while (p && layer(p) < layer(w)) p = p->above;
    w->above = p;
    w->below = p ? p->below : wm_top;
    if (w->below) w->below->above = w; else wm_bottom = w;
    if (p) p->below = w; else wm_top = w;
}

/* The frame: title bar, close and depth boxes, the resize corner, as on QRX OS One's desktop */
void wm_draw_frame(QWin *w)
{
    QBitmap *b = &w->bm;
    int x;
    if (w->flags & (QWF_BORDERLESS | QWF_SCALED) || !b->pix) return;
    qdraw_fill(b, 0, 0, w->w, TITLE_H, C(w->active ? 0x16325C : SH_PANEL));
    qdraw_fill(b, 0, TITLE_H - 2, w->w, 2, C(w->active ? 0x22B8E0 : SH_HOVER));
    qdraw_fill(b, 0, TITLE_H, 1, w->h - TITLE_H, C(SH_HOVER));
    qdraw_fill(b, w->w - 1, TITLE_H, 1, w->h - TITLE_H, C(SH_HOVER));
    qdraw_fill(b, 0, w->h - 1, w->w, 1, C(SH_HOVER));
    x = w->w - 20;
    if (!(w->flags & QWF_NOCLOSE)) {
        qdraw_round(b, x, 3, 16, 13, C(SH_HOVER));
        qdraw_line(b, x + 5, 6, x + 10, 11, C(0xFFFFFF)); qdraw_line(b, x + 10, 6, x + 5, 11, C(0xFFFFFF));
        qdraw_line(b, x + 6, 6, x + 11, 11, C(0xFFFFFF)); qdraw_line(b, x + 11, 6, x + 6, 11, C(0xFFFFFF));
        x -= 19;
    }
    if (!(w->flags & QWF_NODEPTH)) {
        qdraw_round(b, x, 3, 16, 13, C(SH_HOVER));
        qdraw_fill(b, x + 4, 10, 8, 2, C(0xFFFFFF));
        x -= 19;
    }
    qdraw_text_max(b, 8, 3, w->title, x + 8, QFONT_BOLD, C(w->active ? 0xFFFFFF : SH_DIM));
    if (w->flags & QWF_RESIZE)
        for (x = 3; x < 11; x += 3) qdraw_line(b, w->w - x - 1, w->h - 2, w->w - 2, w->h - x - 1, C(SH_ACCENT2));
    qwin_damage(w, 0, 0, w->w, w->h);
}

void qwin_drop_picture(QWin *w)
{
    if (w->flags & QWF_SHELL) return;
    w->flags |= QWF_NOBACKING;
    if (!w->tex) return;
    over_gone(w);
    video_free_later(w->tex); w->tex = NULL;
    free(w->bm.pix); w->bm.pix = NULL;
}
/* there again, when something is drawn */
static int win_picture(QWin *w)
{
    int i;
    if (w->tex) return 1;
    if (!(w->tex = sheet_alloc(w->bm.pitch, w->bm.h))) return 0;
    for (i = 0; i < w->bm.h; i++) sq_set((uint8_t *)w->tex + i * SHEET_W * 2, 0, w->bm.pitch * 2);
    return 1;
}
QWin *video_whole(void)
{
    QWin *w;
    qrx_lock();
    for (w = wm_top; w && !((w->flags & QWF_FULLSCREEN) && !w->minimized && !(w->flags & QWF_HIDDEN)); w = w->below) ;
    qrx_unlock();
    return w;
}
/* the owner has let go of w's picture in memory and draws all of it again */
int qwin_new_backing(QWin *w)
{
    int ok = 0;
    qrx_lock();
    if (win_picture(w) && (w->bm.pix = memalign(32, w->bm.pitch * w->bm.h * 2))) {
        memset(w->bm.pix, 0, w->bm.pitch * w->bm.h * 2);
        wm_draw_frame(w); ok = 1;
    }
    qrx_unlock();
    return ok;
}
QWin *qwin_open(int x, int y, int cw, int ch, const char *title, uint32_t flags)
{
    QWin *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    if (flags & QWF_FULLSCREEN) flags |= QWF_BORDERLESS;
    if (flags & QWF_POPUP) flags |= QWF_BORDERLESS | QWF_NOFOCUS | QWF_TOPMOST;
    w->flags = flags;
    w->alpha = 255;
    w->min_w = 80; w->min_h = 40;
    w->icon = SH_ACCENT2;
    if (!(flags & QWF_BORDERLESS)) { w->bl = w->br = w->bb = 1; w->bt = TITLE_H; }
    if (title) snprintf(w->title, sizeof w->title, "%s", title);
    if (cw < 1) cw = 1;
    if (ch < 1) ch = 1;
    w->src_w = cw; w->src_h = ch;
    if (flags & QWF_FULLSCREEN) { cw = QRX_SCREEN_W; ch = QRX_SCREEN_H; w->flags |= QWF_SCALED | QWF_TOPMOST; }
    qrx_lock();
    if (!win_memory(w, cw + w->bl + w->br, ch + w->bt + w->bb)) { qrx_unlock(); free(w); return NULL; }
    if (x < 0) {
        x = 24 + cascade * 22; y = 16 + cascade * 20;
        cascade = (cascade + 1) % 7;
        if (x + w->w > QRX_SCREEN_W) x = QRX_SCREEN_W - w->w;
        if (y + w->h > QRX_SCREEN_H - BAR_H) y = QRX_SCREEN_H - BAR_H - w->h;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
    }
    if (flags & QWF_FULLSCREEN) x = y = 0;
    w->x = x; w->y = y;
    w->proc = flags & QWF_SHELL ? NULL : proc_current();
    link_front(w);
    wm_draw_frame(w);
    qrx_unlock();
    if (!(flags & (QWF_NOFOCUS | QWF_HIDDEN))) qwin_activate(w);
    video_dirty();
    return w;
}
static void activate_top(void)
{
    QWin *p;
    for (p = wm_top; p; p = p->below)
        if (!p->minimized && !(p->flags & (QWF_NOFOCUS | QWF_HIDDEN | QWF_DESKTOP))) { qwin_activate(p); return; }
}
void qwin_close(QWin *w)
{
    if (!w) return;
    qrx_lock();
    unlink_win(w);
    if (peek_win == w) peek_win = NULL;
    if (wm_active == w) { wm_active = NULL; activate_top(); }
    qgl_window_gone(w);
    hg_window_gone(w);
    over_gone(w); over_forget(w);
    video_free_later(w->tex);
    pix_free(w->bm.pix);
    qrx_unlock();
    free(w);
    video_dirty();
}
void qwin_title(QWin *w, const char *t)
{
    qrx_lock();
    snprintf(w->title, sizeof w->title, "%s", t);
    wm_draw_frame(w);
    qrx_unlock();
}
void qwin_damage(QWin *w, int x, int y, int cw, int ch)
{
    int x1 = x + cw, y1 = y + ch;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > w->bm.w) x1 = w->bm.w;
    if (y1 > w->bm.h) y1 = w->bm.h;
    if (x >= x1 || y >= y1) return;
    qrx_lock();
    if (w->dx1 <= w->dx0) { w->dx0 = x; w->dy0 = y; w->dx1 = x1; w->dy1 = y1; }
    else {
        if (x < w->dx0) w->dx0 = x;
        if (y < w->dy0) w->dy0 = y;
        if (x1 > w->dx1) w->dx1 = x1;
        if (y1 > w->dy1) w->dy1 = y1;
    }
    qrx_unlock();
    need = 1;
}
void qwin_front(QWin *w)
{
    qrx_lock();
    if (wm_top != w) { unlink_win(w); link_front(w); }
    qrx_unlock();
    need = 1;
}
void qwin_back(QWin *w)
{
    qrx_lock();
    unlink_win(w); link_back(w);
    if (wm_active == w) activate_top();
    qrx_unlock();
    need = 1;
}
void qwin_post(QWin *w, const QEvent *e)
{
    int n;
    if (w->handler) { w->handler(w, e); return; }
    qrx_lock();
    n = (w->qt + 1) % 48;
    if (e->type == QEV_MMOVE && w->qt != w->qh && w->q[(w->qt + 47) % 48].type == QEV_MMOVE)
        w->q[(w->qt + 47) % 48] = *e;                   /* moves run together */
    else if (n != w->qh) { w->q[w->qt] = *e; w->qt = n; }
    qrx_unlock();
    if (w->notify) w->notify(w);
    genwait_wake_all(w);
}
int qwin_event(QWin *w, QEvent *e, int timeout)
{
    uint32_t end = qrx_ms() + (timeout > 0 ? timeout : 0);
    for (;;) {
        int left, irq;
        qrx_lock();
        if (w->qh != w->qt) { *e = w->q[w->qh]; w->qh = (w->qh + 1) % 48; qrx_unlock(); return 1; }
        qrx_unlock();
        if (timeout == 0 || qrx_broken()) return 0;
        left = timeout < 0 ? 200 : (int)(end - qrx_ms());
        if (left <= 0) return 0;
        irq = irq_disable();                            /* no wake-up is lost between look and sleep */
        if (w->qh == w->qt) genwait_wait(w, "qwin_event", left > 200 ? 200 : left);
        irq_restore(irq);
    }
}
void qwin_activate(QWin *w)
{
    QEvent e = { 0 };
    QWin *old;
    qrx_lock();
    old = wm_active;
    e.ms = qrx_ms();
    if (w->minimized) { w->minimized = 0; }
    qwin_front(w);
    if (old != w) {
        wm_active = w;
        if (old) { old->active = 0; wm_draw_frame(old); e.type = QEV_INACTIVE; qwin_post(old, &e); }
        w->active = 1;
        wm_draw_frame(w);
        e.type = QEV_ACTIVE;
        qwin_post(w, &e);
    }
    qrx_unlock();
    need = 1;
}
void qwin_minimize(QWin *w, int on)
{
    qrx_lock();
    w->minimized = on;
    if (on) {
        if (wm_active == w) {
            QEvent e = { QEV_INACTIVE };
            w->active = 0; wm_active = NULL;
            qwin_post(w, &e);
            activate_top();
        }
    } else qwin_activate(w);
    qrx_unlock();
    need = 1;
}
void qwin_move(QWin *w, int x, int y) { w->x = x; w->y = y; need = 1; }
int qwin_resize(QWin *w, int cw, int ch)
{
    QEvent e = { QEV_RESIZE };
    int ok;
    qrx_lock();
    ok = win_memory(w, cw + w->bl + w->br, ch + w->bt + w->bb);
    if (ok) wm_draw_frame(w);
    qrx_unlock();
    need = 1;
    if (ok) { e.x = w->w; e.y = w->h; e.ms = qrx_ms(); qwin_post(w, &e); }
    return ok;
}
QWin *wm_at(int x, int y)
{
    QWin *w;
    for (w = wm_top; w; w = w->below)
        if (!w->minimized && !(w->flags & QWF_HIDDEN) && x >= w->x && y >= w->y && x < w->x + w->w && y < w->y + w->h) return w;
    return NULL;
}
void qrx_mouse(int *x, int *y, unsigned *b) { if (x) *x = wm_mx; if (y) *y = wm_my; if (b) *b = wm_buttons; }

void video_proc_gone(QProc *p)
{
    QWin *w, *n;
    qrx_lock();
    for (w = wm_bottom; w; w = n) { n = w->above; if (w->proc == p && !(w->flags & QWF_SHELL)) qwin_close(w); }
    if (p) spare_gone(p);
    qrx_unlock();
}

/* ------------------------------------------------------------------ pixels from programs */
#define CLIP_BLIT(T) do { \
    if (x < 0) { src -= x; cw += x; x = 0; } if (y < 0) { src -= y * pitch; ch += y; y = 0; } \
    if (x + cw > w->bm.w) cw = w->bm.w - x; if (y + ch > w->bm.h) ch = w->bm.h - y; \
    if (cw <= 0 || ch <= 0) return; } while (0)
/* A window without a backing that shows 8-bit pictures of one size at one place, as games do: the picture
 * is a texture with a palette, which the PowerVR colours itself, and lies over the window. One at a time. When
 * something else is drawn there, it goes into the window, and that window is served the ordinary way for a
 * while: for twice as many pictures each time. */
static struct { QWin *w; uint8_t *tex; int x, y, cw, ch, tw, th; uint16_t pal[256]; } over;
static QWin *over_not;
static unsigned over_wait, over_long;
static void over_end(void) { if (over.tex) video_free_later(over.tex); over.tex = NULL; over.w = NULL; }
static void over_gone(QWin *w) { if (over.w == w) over_end(); }
static void over_forget(QWin *w) { if (over_not == w) { over_not = NULL; over_long = 0; } }
/* where 4 x 8 pixels are: their bits in turn, y first; a wide texture is squares side by side */
static uint32_t over_at(unsigned x, unsigned y)
{
    uint32_t a = 0;
    int i, b = __builtin_ctz(over.tw < over.th ? over.tw : over.th);
    for (i = 0; i < b; i++) a |= (uint32_t)(y >> i & 1) << 2 * i | (uint32_t)(x >> i & 1) << (2 * i + 1);
    return a | (uint32_t)((over.tw > over.th ? x : y) >> b) << 2 * b;
}
static void over_put(const uint8_t *src, int pitch)
{
    static uint32_t ax[256];
    int i, j;
    for (i = 0; i < over.cw; i += 4) ax[i >> 2] = over_at(i, 0);
    sq_lock(over.tex);
    for (j = 0; j < over.ch; j += 8, src += 8 * pitch) {
        uint8_t *to = over.tex + over_at(0, j);
        for (i = 0; i < over.cw; i += 4) {
            const uint8_t *r = src + i;
            uint32_t *q = SQ_MASK_DEST(to + ax[i >> 2]), a, b, m = 0xFF00FF00u, p, o;
#define ROW(v) do { v = *(const uint32_t *)(const void *)r; r += pitch; } while (0)
#define PAIR(k) do { ROW(a); ROW(b); p = a ^ ((a ^ b << 8) & m); a >>= 8; o = a ^ ((a ^ b) & m); \
            __asm__("swap.w %1,%0\n\txtrct %2,%0" : "=&r"(a) : "r"(p), "r"(o)); q[k] = a; \
            __asm__("swap.w %1,%0\n\txtrct %0,%2" : "=&r"(a), "+r"(o), "+r"(p)); q[k + 2] = p; } while (0)
            PAIR(0); PAIR(1); q += 4; PAIR(0); PAIR(1);
#undef PAIR
#undef ROW
            sq_flush(q - 4);
        }
    }
    sq_unlock();
}
/* the picture into the window itself */
static void over_leave(void)
{
    int i, j;
    if (!over.w) return;
    for (j = 0; j < over.ch; j++) {
        volatile uint16_t *d = (volatile uint16_t *)over.w->tex + (over.y + j) * over.w->tex_pitch + over.x;
        for (i = 0; i < over.cw; i += 4) {
            uint32_t a = over_at(i, j & ~7);
            int k;
            for (k = 0; k < 4; k++) d[i + k] = over.pal[*(volatile uint8_t *)(over.tex + a + over_at(k, j & 7))];
        }
    }
    over_not = over.w; over_long = over_long ? over_long * 2 : 30; if (over_long > 100000) over_long = 100000;
    over_wait = over_long;
    over_end();
}
static void over_touch(QWin *w, int x, int y, int cw, int ch)
{ if (over.w == w && x < over.x + over.cw && over.x < x + cw && y < over.y + over.ch && over.y < y + ch) over_leave(); }
static int over_blit(QWin *w, int x, int y, const uint8_t *src, int pitch, const uint16_t *pal, int cw, int ch)
{
    int i;
    if (over.w == w && (over.x != x || over.y != y || over.cw != cw || over.ch != ch)) over_touch(w, x, y, cw, ch);
    if (over.w != w) {
        if (over.w || (over_not == w && over_wait && over_wait--) || cw < 256 || ch < 128 || (cw & 7) || (ch & 7)) return 0;
        over.tw = pot(cw); over.th = pot(ch);
        if (!(over.tex = sheet_alloc(SHEET_W, (over.tw * over.th / 2 + SHEET_W - 1) / SHEET_W))) return 0;
        over.w = w; over.x = x; over.y = y; over.cw = cw; over.ch = ch;
        memset(over.pal, 0, sizeof over.pal);
        pvr_set_pal_format(PVR_PAL_RGB565);
        for (i = 0; i < 256; i++) pvr_set_pal_entry(i, 0);
    }
    if (((uintptr_t)src | pitch) & 3) { over_leave(); return 0; }
    if (memcmp(over.pal, pal, sizeof over.pal))
        for (i = 0; i < 256; i++) if (over.pal[i] != pal[i]) pvr_set_pal_entry(i, over.pal[i] = pal[i]);
    over_put(src, pitch);
    return 1;
}
/* one row; without a backing 16-bit writes go to texture memory in 32-bit pairs */
static void put_row(QWin *w, int x, int y, const uint16_t *row, int n)
{
    if (w->bm.pix) memcpy(w->bm.pix + y * w->bm.pitch + x, row, n * 2);
    else {
        volatile uint16_t *d = (volatile uint16_t *)w->tex + y * w->tex_pitch + x;
        int i = 0;
        if (x & 1) { *d++ = row[i++]; }
        for (; i + 1 < n; i += 2, d += 2) *(volatile uint32_t *)d = row[i] | (uint32_t)row[i + 1] << 16;
        if (i < n) *d = row[i];
    }
}
void qwin_blit32(QWin *w, int x, int y, const uint32_t *src, int pitch, int cw, int ch)
{
    uint16_t row[QRX_SCREEN_W + 32];
    int i, j;
    CLIP_BLIT();
    if (!win_picture(w)) return;
    w->ms2d = qrx_ms();
    if (cw > QRX_SCREEN_W) cw = QRX_SCREEN_W;
    qrx_lock();
    over_touch(w, x, y, cw, ch);
    for (j = 0; j < ch; j++, src += pitch) {
        for (i = 0; i < cw; i++) { uint32_t c = src[i]; row[i] = ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x1F); }
        put_row(w, x, y + j, row, cw);
    }
    qrx_unlock();
    if (w->bm.pix) qwin_damage(w, x, y, cw, ch); else need = 1;
}
void qwin_blit16(QWin *w, int x, int y, const uint16_t *src, int pitch, int cw, int ch)
{
    int j;
    CLIP_BLIT();
    if (!win_picture(w)) return;
    w->ms2d = qrx_ms();
    qrx_lock();
    over_touch(w, x, y, cw, ch);
    for (j = 0; j < ch; j++, src += pitch) put_row(w, x, y + j, src, cw);
    qrx_unlock();
    if (w->bm.pix) qwin_damage(w, x, y, cw, ch); else need = 1;
}
/* 8-bit pictures straight to texture memory through the store queues: some 4 cycles a pixel */
static void rows8(uint8_t *d, int dpitch, const uint8_t *src, int pitch, const uint16_t *pal, int cw, int ch)
{
    static uint32_t lo[256], hi[256];                       /* by signed bytes, which need no instruction */
    const uint32_t *l = lo + 128, *h = hi + 128;
    int i, j;
    sq_lock(d);
    for (i = 0; i < 256; i++) { lo[(uint8_t)(i + 128)] = pal[i]; hi[(uint8_t)(i + 128)] = (uint32_t)pal[i] << 16; }
    for (j = 0; j < ch; j++, src += pitch, d += dpitch) {
        const int8_t *s = (const int8_t *)src;
        uint32_t *q = SQ_MASK_DEST(d);
        for (i = cw >> 4; i; i--, q += 8) {
            __asm__("pref @%0" : : "r"(s + 32));
#define TWO(k) q[k] = l[s[2 * k]] | h[s[2 * k + 1]]
            TWO(0); TWO(1); TWO(2); TWO(3); TWO(4); TWO(5); TWO(6); TWO(7);
#undef TWO
            s += 16;
            sq_flush(q);
        }
    }
    sq_unlock();
}
void qwin_blit8(QWin *w, int x, int y, const uint8_t *src, int pitch, const uint16_t *pal, int cw, int ch)
{
    uint16_t row[QRX_SCREEN_W + 32];
    int i, j;
    CLIP_BLIT();
    if (!win_picture(w)) return;
    w->ms2d = qrx_ms();
    if (cw > QRX_SCREEN_W) cw = QRX_SCREEN_W;
    qrx_lock();
    if (!w->bm.pix && over_blit(w, x, y, src, pitch, pal, cw, ch)) ch = 0;
    else if (!w->bm.pix && !(((uintptr_t)w->tex + x * 2) & 31) && !(w->tex_pitch & 15) && !(cw & 15)) {
        rows8((uint8_t *)w->tex + (y * w->tex_pitch + x) * 2, w->tex_pitch * 2, src, pitch, pal, cw, ch);
        ch = 0;
    }
    for (j = 0; j < ch; j++, src += pitch) {
        for (i = 0; i < cw; i++) row[i] = pal[src[i]];
        put_row(w, x, y + j, row, cw);
    }
    qrx_unlock();
    if (w->bm.pix) qwin_damage(w, x, y, cw, ch); else need = 1;
}

/* ------------------------------------------------------------------ the picture */
static float ox, oy, sx = 1, sy = 1;                    /* the overscan margin */
void video_overscan(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 12) pct = 12;
    video_overscan_pct = pct;
    sx = sy = 1.0f - pct / 100.0f;
    ox = QRX_SCREEN_W * (1 - sx) / 2; oy = QRX_SCREEN_H * (1 - sy) / 2;
    need = 1;
}
#define SHEET 1
#define SMOOTH 2
/* fmt 0: a plain colour. SHEET: a rectangle of the sheet; else a texture of tw x th */
static void quad(void *tex, int fmt, int tw, int th, int flags, float x, float y, float w, float h,
                 float u1, float v1, uint32_t argb, float z)
{
    pvr_poly_cxt_t cxt;
    pvr_poly_hdr_t hdr;
    pvr_vertex_t v;
    if (tex) {
        if (flags & SHEET) fmt |= PVR_TXRFMT_NONTWIDDLED | PVR_TXRFMT_X32_STRIDE;
        pvr_poly_cxt_txr(&cxt, PVR_LIST_TR_POLY, fmt, tw, th, tex, flags & SMOOTH ? PVR_FILTER_BILINEAR : PVR_FILTER_NONE);
        cxt.txr.env = PVR_TXRENV_MODULATEALPHA;
        cxt.txr.uv_clamp = PVR_UVCLAMP_UV;
    } else pvr_poly_cxt_col(&cxt, PVR_LIST_TR_POLY);
    cxt.gen.culling = PVR_CULLING_NONE;
    pvr_poly_compile(&hdr, &cxt);
    pvr_prim(&hdr, sizeof hdr);
    x = ox + x * sx; y = oy + y * sy; w *= sx; h *= sy;
    v.flags = PVR_CMD_VERTEX; v.oargb = 0; v.argb = argb; v.z = z;
    v.x = x; v.y = y + h; v.u = 0; v.v = v1; pvr_prim(&v, sizeof v);
    v.y = y; v.v = 0; pvr_prim(&v, sizeof v);
    v.x = x + w; v.y = y + h; v.u = u1; v.v = v1; pvr_prim(&v, sizeof v);
    v.flags = PVR_CMD_VERTEX_EOL;
    v.y = y; v.v = 0; pvr_prim(&v, sizeof v);
}
static void box(float x, float y, float w, float h, uint32_t argb, float z) { quad(NULL, 0, 0, 0, 0, x, y, w, h, 0, 0, argb, z); }
static void picture(void *tex, int pw, int ph, float x, float y, float w, float h, int alpha, float z, int smooth)
{
    int th = pot(ph);
    if (video_overscan_pct) smooth = 1;
    quad(tex, PVR_TXRFMT_RGB565, 1024, th, SHEET | (smooth ? SMOOTH : 0), x, y, w, h, pw / 1024.0f, (float)ph / th,
         (uint32_t)alpha << 24 | 0xFFFFFF, z);
}
static void draw_win(QWin *w, float x, float y, float ww, float hh, float *z, int alpha)
{
    int scaled = ww != w->bm.w || hh != w->bm.h;
    if (!(w->flags & (QWF_BORDERLESS | QWF_FULLSCREEN)) || (w->flags & QWF_SHELL)) {
        if (!(w->flags & QWF_NOFOCUS)) box(x + 4, y + 5, ww, hh, 0x50000000, *z);                                  /* the shadow */
        *z += 0.1f;
    }
    if (w->tex) picture(w->tex, w->bm.w, w->bm.h, x, y, ww, hh, alpha, *z, scaled);
    *z += 0.1f;
    if (over.w == w) {
        float kx = ww / w->bm.w, ky = hh / w->bm.h;
        quad(over.tex, PVR_TXRFMT_PAL8BPP | PVR_TXRFMT_8BPP_PAL(0) | PVR_TXRFMT_TWIDDLED, over.tw, over.th, scaled || video_overscan_pct ? SMOOTH : 0, x + over.x * kx, y + over.y * ky,
             over.cw * kx, over.ch * ky, (float)over.cw / over.tw, (float)over.ch / over.th, (uint32_t)alpha << 24 | 0xFFFFFF, *z);
        *z += 0.1f;
    }
    if (w->gl) {                                        /* the 3D picture over the client area */
        float kx = ww / w->bm.w, ky = hh / w->bm.h;
        picture(w->gl, w->gl_w, w->gl_h, x + w->bl * kx, y + w->bt * ky, (w->bm.w - w->bl - w->br) * kx, (w->bm.h - w->bt - w->bb) * ky, alpha, *z, 1);
        *z += 0.1f;
    }
}

/* The overview: the windows in a grid, each keeping its shape */
int expo_rect(QWin *win, FRectf *r)
{
    QWin *w;
    int n = 0, i = -1, cols, rows, c, l;
    float cw, ch, k;
    for (w = wm_bottom; w; w = w->above) if (wm_listed(w)) { if (w == win) i = n; n++; }
    if (i < 0) return 0;
    for (cols = 1; cols * cols < n; cols++) ;
    rows = (n + cols - 1) / cols;
    c = i % cols; l = i / cols;
    cw = 616.0f / cols; ch = (QRX_SCREEN_H - BAR_H - 44.0f) / rows;
    k = (cw - 20) / win->w;
    if ((ch - 30) / win->h < k) k = (ch - 30) / win->h;
    if (k > 1) k = 1;
    r->w = win->w * k; r->h = win->h * k;
    r->x = 12 + c * cw + (cw - r->w) / 2;
    r->y = 34 + l * ch + (ch - r->h) / 2;
    return 1;
}

static void flush_windows(void)
{
    QWin *w;
    for (w = wm_bottom; w; w = w->above) {
        int x0, x1;
        if (!w->bm.pix || w->dx1 <= w->dx0) continue;
        if ((w->minimized && peek_win != w && !expo_on) || (w->flags & QWF_HIDDEN)) continue;
        x0 = w->dx0 & ~15; x1 = (w->dx1 + 15) & ~15;
        upload(w->tex, w->bm.pix, w->bm.pitch, x0, w->dy0, x1 - x0, w->dy1 - w->dy0);
        w->dx0 = w->dx1 = 0;
    }
}

static void cursor(float z)
{
    if (cursor_tex && pad_pointer < 2) { int k = pad_pointer ? 2 : 1; quad(cursor_tex, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, 16, 32, 0, wm_mx, wm_my, 16 * k, 32 * k, 1, 1, 0xFFFFFFFF, z); }
}
/* over the picture of a 3D program that has the whole screen, in its scene (hg_direct()) */
void video_flush(void) { free_due(); flush_windows(); }
void video_overlays(QWin *w)
{
    float z = 100000;
    for (; w; w = w->above) if (!w->minimized && !(w->flags & QWF_HIDDEN)) draw_win(w, w->x, w->y, w->w, w->h, &z, w->alpha), z += 1000;
    cursor(z);
}
void video_frame(void)
{
    QWin *w;
    float z = 1.0f, t;
    if (expo_on && expo_t < 1) { expo_t += 0.12f; if (expo_t > 1) expo_t = 1; need = 1; }
    if (!expo_on && expo_t > 0) { expo_t -= 0.15f; if (expo_t < 0) expo_t = 0; need = 1; }
    if (qgl_pending() || hg_pending()) need = 1;
    if (hg_direct(expo_on || expo_t > 0 || peek_win != NULL, need)) { need = 0; return; }
    if (!need) return;
    if (pvr_wait_ready() < 0) return;
    need = 0;
    video_frames++;
    if (hg_windows()) { need = 1; if (pvr_wait_ready() < 0) return; }
    if (qgl_render()) { need = 1; if (pvr_wait_ready() < 0) return; }    /* programs' 3D scenes, into the sheet */
    qrx_lock();
    free_due();
    flush_windows();
    t = expo_t * expo_t * (3 - 2 * expo_t);
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_TR_POLY);
    if (wall_tex) picture(wall_tex, 640, 480, 0, 0, 640, 480, 255, z, 0);
    else box(0, 0, 640, 480, 0xFF000000 | SH_BG, z);
    z += 0.1f;
    for (w = wm_bottom; w; w = w->above) {
        float x = w->x, y = w->y, ww = w->w, hh = w->h;
        FRectf r;
        if (w->flags & QWF_HIDDEN) continue;
        if (t > 0 && (w->flags & QWF_TOPMOST) && (w->flags & QWF_SHELL)) continue;   /* below, over the dimmed desktop */
        if (t > 0 && expo_rect(w, &r)) {
            x += (r.x - x) * t; y += (r.y - y) * t; ww += (r.w - ww) * t; hh += (r.h - hh) * t;
        } else if (w->minimized) continue;
        draw_win(w, x, y, ww, hh, &z, w->alpha);
        if (t > 0 && (w->flags & QWF_DESKTOP)) { box(0, 0, 640, 480, (uint32_t)(150 * t) << 24 | SH_BG, z); z += 0.1f; }
    }
    for (w = wm_bottom; w && t > 0; w = w->above)
        if ((w->flags & QWF_TOPMOST) && (w->flags & QWF_SHELL) && !(w->flags & QWF_HIDDEN)) draw_win(w, w->x, w->y, w->w, w->h, &z, w->alpha);
    if (peek_win && peek_win->tex) {                    /* the preview over a window's button */
        float k = 200.0f / peek_win->w;
        float ph, px;
        if (150.0f / peek_win->h < k) k = 150.0f / peek_win->h;
        if (k > 1) k = 1;
        ph = peek_win->h * k;
        px = peek_x - peek_win->w * k / 2;
        if (px < 8) px = 8;
        if (px + peek_win->w * k > 632) px = 632 - peek_win->w * k;
        box(px - 6, QRX_SCREEN_H - BAR_H - 14 - ph, peek_win->w * k + 12, ph + 12, 0xF0000000 | SH_PANEL, z); z += 0.1f;
        draw_win(peek_win, px, QRX_SCREEN_H - BAR_H - 8 - ph, peek_win->w * k, ph, &z, 255);
    }
    cursor(z + 1);
    pvr_list_finish();
    pvr_scene_finish();
    qrx_unlock();
}

static char wall_path[160];
static int wall_lent;
int video_load_wallpaper(const char *path)
{
    if (path != wall_path) snprintf(wall_path, sizeof wall_path, "%s", path);
    wall_lent = 0;
    /* 640 x 480 RGB565, little endian, made by tools/assets.py */
    static uint16_t line[640 * 8] __attribute__((aligned(32)));
    FILE *f = fopen(path, "rb");
    int y;
    if (!f) return 0;
    if (!wall_tex) wall_tex = sheet_alloc(640, 480);
    for (y = 0; wall_tex && y < 480; y += 8) {
        if (fread(line, 1280, 8, f) != 8) break;
        sq_cpy((uint8_t *)wall_tex + y * SHEET_W * 2, line, 1280 * 8);
    }
    fclose(f);
    need = 1;
    return y == 480;
}
static void make_cursor(void)
{
    static const char *const shape[] = {
        "#", "##", "#.#", "#..#", "#...#", "#....#", "#.....#", "#......#", "#.......#", "#........#",
        "#.........#", "#......#####", "#...#..#", "#..##..#", "#.#  #..#", "##   #..#", "#     #..#", "      #..#", "       ##" };
    uint16_t pix[16 * 32] __attribute__((aligned(32)));
    unsigned y, x;
    memset(pix, 0, sizeof pix);
    for (y = 0; y < sizeof shape / sizeof shape[0]; y++)
        for (x = 0; shape[y][x]; x++) if (shape[y][x] != ' ') pix[y * 16 + x] = shape[y][x] == '#' ? 0xF013 : 0xFFFF;
    cursor_tex = pvr_mem_malloc(sizeof pix);
    pvr_txr_load(pix, cursor_tex, sizeof pix);
}
void video_init(void)
{
    pvr_init_params_t p = { .opb_sizes = { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16 },
                            .vertex_buf_size = 384 * 1024, .opb_overflow_count = 3, .autosort_disabled = 1 };
    vid_set_mode(vid_check_cable() == CT_VGA ? DM_640x480_VGA : flashrom_get_region() == FLASHROM_REGION_EUROPE
                 ? DM_640x480_PAL_IL : DM_640x480_NTSC_IL, PM_RGB565);
    pvr_init(&p);
    pvr_set_bg_color(0.06f, 0.09f, 0.16f);
    /* 1.2 MB stay for the textures of 3D programs */
    sheet_h = (pvr_mem_available() - 1200 * 1024) / (SHEET_W * 2);
    if (sheet_h > 3600) sheet_h = 3600;
    sheet = pvr_mem_malloc(sheet_h * SHEET_W * 2);
    pvr_txr_set_stride(SHEET_W);
    make_cursor();
    dbglog(DBG_INFO, "video: sheet of %d x %d, %lu KB for textures\n", SHEET_W, sheet_h, (unsigned long)pvr_mem_available() / 1024);
}
void video_no_wallpaper(void) { video_free_later(wall_tex); wall_tex = NULL; wall_lent = 0; }
/* The background gives its memory for a menu over a game that has all the rest, and is read again
 * when there is plenty: after the game. */
int video_lend_wallpaper(void)
{
    if (!wall_tex) return 0;
    sheet_free_now(wall_tex); wall_tex = NULL; wall_lent = 1; need = 1;
    qrx_log("the wallpaper makes room for a menu");
    return 1;
}
void video_wallpaper_back(void) { if (wall_lent && video_sheet_free() > 1600 * 1024) { wall_lent = 0; video_load_wallpaper(wall_path); } }
const char *video_cable_text(void)
{
    int c = vid_check_cable();
    return c == CT_VGA ? "640 x 480, VGA cable, 60 Hz" : c == CT_RGB ? "640 x 480 interlaced, RGB cable" : "640 x 480 interlaced, television cable";
}
