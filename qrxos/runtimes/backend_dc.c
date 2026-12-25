/* qrx-win32 on the Dreamcast: every top-level window is a window of the QRX desktop. The menu bar
 * is drawn by user.c above the client area; a DirectDraw program that asks for the display gets it,
 * the PowerVR stretches its picture to 640 x 480. */
#include "qrxwin.h"
#include <stdlib.h>
#include <string.h>
#include <qrx/qrx.h>

typedef struct bew { QWin *q; uint32_t h; int mbh, full, own; qsurf mb; } bew;
static uint8_t down_vk[256];

static int dc_init(qwin *w) { (void)w; return 1; }
static void latin1(char *d, const wchar16 *s, int max)
{
    int i;
    for (i = 0; s[i] && i < max - 1; i++) d[i] = s[i] < 256 ? (char)s[i] : '?';
    d[i] = 0;
}
/* Pictures of windows are drawn again when they are needed (gdi.c); what else could be free memory? */
static int drop_pictures(qwin *w)
{
    int i, n = 0;
    for (i = 1; i < QW_MAXWND; i++) if (w->wnd[i].used && w->wnd[i].surf.pix) { free(w->wnd[i].surf.pix); w->wnd[i].surf.pix = NULL; n++; }
    return n;
}
int qw_flat_give(size_t n);             /* flat_dc.h */
/* a window larger than the screen shows the part that fits */
static int fit_w(const qwnd *t) { return t->cw > QRX_SCREEN_W ? QRX_SCREEN_W : t->cw; }
static int fit_h(const qwnd *t, int mbh) { return t->ch + mbh > QRX_SCREEN_H ? QRX_SCREEN_H : t->ch + mbh; }
static void dc_create(qwin *w, qwnd *t)
{
    int again = 1;
    bew *b = calloc(1, sizeof *b);
    int popup = (t->style & 0x80000000u) && (t->style & 0x00C00000u) != 0x00C00000u && !t->force_frame;
    char title[64];
    if (!b) return;
    latin1(title, t->text, sizeof title);
    b->h = t->h;
retry:
    if (t->fs_w > 0) {
        b->own = 1;
        b->q = qwin_open(0, 0, t->fs_w, t->fs_h, title, QWF_FULLSCREEN | QWF_NOBACKING);
    } else {
        b->mbh = user_menubar_height(w, t);
        if (popup && t->cw >= QRX_SCREEN_W && t->ch >= QRX_SCREEN_H) t->x = t->y = 0; else
        if (t->x < 0 || t->x + t->cw > QRX_SCREEN_W) t->x = t->cw < QRX_SCREEN_W ? (QRX_SCREEN_W - t->cw) / 2 : 0;
        if (popup && t->cw >= QRX_SCREEN_W && t->ch >= QRX_SCREEN_H) {} else
        if (t->y < 0 || t->y + t->ch > QRX_SCREEN_H - 40) t->y = t->ch < QRX_SCREEN_H - 90 ? (QRX_SCREEN_H - 40 - t->ch) / 2 : 24 + b->mbh;
        if (t->cw >= QRX_SCREEN_W && t->ch >= QRX_SCREEN_H && !b->mbh && (popup || (t->x <= 0 && t->y <= 0))) {      /* it covers the screen: the picture in video memory alone will do */
            t->x = t->y = 0;
            b->q = qwin_open(0, 0, QRX_SCREEN_W, QRX_SCREEN_H, title, QWF_FULLSCREEN | QWF_NOBACKING);
        } else
        b->q = qwin_open(popup ? t->x : t->x > 4 ? t->x - 4 : 0, popup ? t->y - b->mbh : t->y - b->mbh > 24 ? t->y - b->mbh - 24 : 0,
                         fit_w(t), fit_h(t, b->mbh), title, t->cls && t->cls->name[0] == '#' && t->cls->name[4] == '6' ? QWF_POPUP : popup && t->cw == QRX_SCREEN_W && t->ch == QRX_SCREEN_H ? QWF_FULLSCREEN : popup || t->cw + 2 > QRX_SCREEN_W ? QWF_BORDERLESS : 0);
    }
    if (!b->q && again == 1 && (again = 2, drop_pictures(w))) goto retry;
    if (!b->q && again && (again = 0, x86_pack_room((t->cw + 40u) * (t->ch + b->mbh + 40u) * 2u) || qw_flat_give((t->cw + 40u) * (t->ch + b->mbh + 40u) * 2u))) goto retry;
    if (!b->q) { uint32_t f, a, v; qrx_meminfo(&f, &a, &v); free(b); qw_log(w, "no memory for a window of %dx%d (%lu KB free, %lu KB of video memory)", t->cw, t->ch, (unsigned long)f / 1024, (unsigned long)v / 1024); return; }
    b->q->icon = 0x3B82F6;
    b->q->user = b;
    b->full = 1;
    t->be = b;
    t->present = 1;
}
static void dc_destroy(qwin *w, qwnd *t)
{
    bew *b = t->be;
    (void)w;
    if (!b) return;
    qwin_close(b->q);
    free(b->mb.pix);
    free(b);
    t->be = NULL;
}
static void dc_present(qwin *w, qwnd *t)
{
    bew *b = t->be;
    int mbh, x0 = 0, y0 = 0, x1, y1;
    if (!b || !t->surf.pix) return;
    if (!b->own) {
        mbh = user_menubar_height(w, t);
        if (mbh != b->mbh || fit_w(t) != b->q->w - b->q->bl - b->q->br || fit_h(t, mbh) != b->q->h - b->q->bt - b->q->bb) {
            if (!qwin_resize(b->q, fit_w(t), fit_h(t, mbh))) return;
            b->mbh = mbh; b->full = 1;
        }
        if (mbh && b->full) {
            surf_resize(&b->mb, t->cw, mbh);
            if (b->mb.pix) { user_render_menubar(w, t, &b->mb); qwin_blit32(b->q, b->q->bl, b->q->bt, b->mb.pix, t->cw, t->cw, mbh); }
        }
    }
    if (t->frame_direct) { b->full = 0; return; }
    x1 = t->cw < t->surf.w ? t->cw : t->surf.w; y1 = t->ch < t->surf.h ? t->ch : t->surf.h;
    if (!b->full && t->px1 > t->px0 && t->py1 > t->py0) {
        if (t->px0 > x0) x0 = t->px0;
        if (t->py0 > y0) y0 = t->py0;
        if (t->px1 < x1) x1 = t->px1;
        if (t->py1 < y1) y1 = t->py1;
    }
    b->full = 0;
    if (x1 > x0 && y1 > y0) qwin_blit32(b->q, b->q->bl + x0, b->q->bt + b->mbh + y0, t->surf.pix + y0 * t->surf.w + x0, t->surf.w, x1 - x0, y1 - y0);
}
static void dc_title(qwin *w, qwnd *t)
{
    char s[64];
    (void)w;
    latin1(s, t->text, sizeof s);
    if (t->be) qwin_title(((bew *)t->be)->q, s);
}
static void dc_menu(qwin *w, qwnd *t) { (void)w; t->present = 1; if (t->be) ((bew *)t->be)->full = 1; }
uint64_t qw_real_us(void) { return qrx_us(); }
static uint64_t dc_now(qwin *w) { qw_ec64_mix(w); return qrx_ms() + 60000u; }
static void dc_reopen(qwin *w, qwnd *t) { dc_destroy(w, t); dc_create(w, t); }

/* ------------------------------------------------------------------ DirectDraw frames */
/* DirectDraw has the whole screen: the window's own picture would only cost memory */
static void frame_only(qwnd *t)
{
    extern int qw_gdi_used;
    static int idle;
    if (qw_gdi_used) idle = qw_gdi_used = 0;
    if (!t->surf.pix || !((bew *)t->be)->own || ++idle < 4) return;
    free(t->surf.pix);
    t->surf.pix = NULL;
}
static void dc_present8(qwin *w, qwnd *t, const uint8_t *pix, int pitch, const uint32_t *pal, int pw, int ph)
{
    bew *b = t->be;
    uint16_t p[256];
    int i;
    (void)w;
    if (!b) return;
    if (pw > t->cw && !b->own) pw = t->cw;
    if (ph > t->ch && !b->own) ph = t->ch;
    for (i = 0; i < 256; i++) p[i] = QRX_HEX(pal[i]);
    qwin_blit8(b->q, b->q->bl, b->q->bt + b->mbh, pix, pitch, p, pw, ph);
    frame_only(t);
}
static int dc_present_frame(qwin *w, qwnd *t, uint32_t guest, int pitch, int sw, int sh, int bpp, const uint32_t *pal)
{
    static uint32_t row[1280];
    bew *b = t->be;
    int y;
    if (!b || (bpp != 8 && bpp != 16 && bpp != 32) || sw > 1280) return 0;
    if (bpp == 8 && (!pal || (w->cpu.flat && pitch - sw < 64))) return 0;       /* dc_present8 takes it as it lies there */
    if (!b->own) { if (sw > t->cw) sw = t->cw; if (sh > t->ch) sh = t->ch; }
    if (bpp == 8 && sw > 0) {                                   /* some rows at a time: often there is no room for a copy of it all */
        uint16_t p[256];
        int n = (int)sizeof row / sw, i;
        for (i = 0; i < 256; i++) p[i] = QRX_HEX(pal[i]);
        for (y = 0; y < sh; y += n) {
            if (n > sh - y) n = sh - y;
            for (i = 0; i < n; i++) x86_read_mem(&w->cpu, guest + (uint32_t)(y + i) * (uint32_t)pitch, (uint8_t *)row + i * sw, (uint32_t)sw);
            qwin_blit8(b->q, b->q->bl, b->q->bt + b->mbh + y, (uint8_t *)row, sw, p, sw, n);
        }
        t->frame_direct = 1;
        frame_only(t);
        return 1;
    }
    for (y = 0; y < sh; y++) {
        x86_read_mem(&w->cpu, guest + (uint32_t)y * (uint32_t)pitch, row, (uint32_t)sw * (uint32_t)bpp / 8u);
        if (bpp == 16) qwin_blit16(b->q, b->q->bl, b->q->bt + b->mbh + y, (uint16_t *)row, sw, sw, 1);
        else qwin_blit32(b->q, b->q->bl, b->q->bt + b->mbh + y, row, sw, sw, 1);
    }
    t->frame_direct = 1;
    frame_only(t);
    return 1;
}

/* ------------------------------------------------------------------ input */
static int translate(qwin *w, qwnd *t, bew *b, const QEvent *e, qevent *ev)
{
    int i;
    ev->win = b->h;
    ev->x = e->x - b->q->bl; ev->y = e->y - b->q->bt - b->mbh;
    switch (e->type) {
    case QEV_CLOSE: ev->type = QE_CLOSE; return 1;
    case QEV_ACTIVE: ev->type = QE_ACTIVATE; return 1;
    case QEV_INACTIVE:
        for (i = 1; i < 256; i++) if (w->keystate[i] & 0x80) { w->keystate[i] = 0; qw_dinput_key(w, i, 0); }
        memset(down_vk, 0, sizeof down_vk);
        return 0;
    case QEV_MMOVE:
        if (!b->own && !(t->style & 0x80000000u)) { t->x = b->q->x + b->q->bl; t->y = b->q->y + b->q->bt + b->mbh; }
        ev->type = QE_MOUSEMOVE; return 1;
    case QEV_MDOWN: case QEV_MUP:
        if (ev->y < 0 && b->mbh && e->type == QEV_MDOWN) { ev->type = QE_MENUBAR; return 1; }
        ev->type = e->type == QEV_MDOWN ? QE_MOUSEDOWN : QE_MOUSEUP;
        ev->button = e->button; return 1;
    case QEV_KDOWN:
        if (e->repeat && w->frames > 0) return 0;       /* games take their pace from the held state */
        ev->type = QE_KEYDOWN; ev->vk = qrx_key_vk(e->key); ev->ch = e->ch;
        if (e->key >= 0xE0 && e->key <= 0xE7) ev->vk = "\x11\x10\x12\x5B\x11\x10\x12\x5C"[e->key - 0xE0];
        down_vk[e->key & 255] = ev->vk;
        return ev->vk != 0;
    case QEV_KUP:
        ev->type = QE_KEYUP; ev->vk = down_vk[e->key & 255]; down_vk[e->key & 255] = 0;
        return ev->vk != 0;
    }
    return 0;
}
static int dc_wait(qwin *w, uint32_t timeout, qevent *ev)
{
    uint32_t end = qrx_ms() + timeout;
    for (;;) {
        QEvent e;
        int i, any = 0;
        for (i = 0; i < QW_MAXWND; i++) {
            qwnd *t = &w->wnd[i];
            bew *b = t->used ? t->be : NULL;
            if (!b) continue;
            any = 1;
            if (!qwin_event(b->q, &e, 0)) continue;
            memset(ev, 0, sizeof *ev);
            if (translate(w, t, b, &e, ev)) return 1;
            i--;
        }
        (void)any;
        if (qrx_broken()) return -1;
        qw_ec64_mix(w);
        if (!timeout || (int)(end - qrx_ms()) <= 0) return 0;
        qrx_sleep(end - qrx_ms() < 10 ? (int)(end - qrx_ms()) + 1 : 10);
    }
}
static void dc_shutdown(qwin *w)
{
    int i;
    for (i = 0; i < QW_MAXWND; i++) if (w->wnd[i].used && w->wnd[i].be) dc_destroy(w, &w->wnd[i]);
}
const qbackend qw_dc = { "dreamcast", dc_init, dc_create, dc_destroy, dc_present, dc_title, dc_menu, dc_wait, dc_now, dc_shutdown, dc_present8, dc_reopen,
                         NULL, NULL, NULL, NULL, dc_present_frame };
