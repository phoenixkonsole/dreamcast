/* X11 windows of Linux programs as windows of the Dreamcast desktop (included by qrx_x11.c) */
#include <qrx/qrx.h>
static void native_present(qxx_window *w)
{
    QWin *q = w->native;
    if (q && w->mapped) qwin_blit32(q, q->bl, q->bt, w->pixels, w->w, w->w, w->h);
}
static void native_close(qxx_window *w) { if (w->native) qwin_close(w->native); w->native = NULL; }
static int native_open(qxx_window *w)
{
    QWin *q = qwin_open(w->x > 0 ? w->x : -1, w->x > 0 ? w->y : -1, w->w, w->h, w->title[0] ? w->title : "X11", 0);
    if (!q) return 0;
    q->icon = 0x10B981;
    w->native = q;
    return 1;
}
static void native_title(qxx_window *w) { if (w->native) qwin_title(w->native, w->title); }
void qxx_pump(qxx *x)
{
    unsigned i;
    for (i = 0; i < QXX_WINDOWS; i++) {
        qxx_window *w = &x->windows[i];
        QWin *q = w->native;
        QEvent e;
        while (q && qwin_event(q, &e, 0)) {
            int px = e.x - q->bl, py = e.y - q->bt;
            if (e.type == QEV_CLOSE) {
                if (w->mask & (1u << 17)) event(x, w, 17, 0, 0, 0);
                native_close(w);
                free(w->pixels);
                memset(w, 0, sizeof *w);
                break;
            }
            if (e.type == QEV_MMOVE && (w->mask & (1u << 6))) event(x, w, 6, 0, px, py);
            if ((e.type == QEV_MDOWN || e.type == QEV_MUP) && (w->mask & (1u << (e.type == QEV_MUP ? 3 : 2))))
                event(x, w, e.type == QEV_MUP ? 5 : 4, e.button == QBTN_LEFT ? 1 : e.button == QBTN_RIGHT ? 3 : 2, px, py);
            if ((e.type == QEV_KDOWN || e.type == QEV_KUP) && e.ch >= 8 && e.ch < 256 && (w->mask & (1u << (e.type == QEV_KUP ? 1 : 0))))
                event(x, w, e.type == QEV_KUP ? 3 : 2, e.ch, px, py);
        }
    }
}
