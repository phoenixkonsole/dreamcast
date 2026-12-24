/* intuition.library: an AROS window is a window of the desktop. The pictures behind windows are
 * kept, so programs get no refresh events except when the size changes. */
#include "aros_int.h"
#include <intuition/gadgetclass.h>
#include <intuition/sghooks.h>
#include <intuition/extensions.h>
#include <intuition/diattr.h>
#include <devices/inputevent.h>
#include <libraries/gadtools.h>
#include <graphics/clip.h>
#include <graphics/layers.h>

/* A program's own screen: a picture that fills the display. Its windows are parts of that picture. */
typedef struct CScr {
    struct Screen s;                                    /* first */
    struct CScr *next;
    void *proc;
    QWin *q;
    struct BitMap bm;
    struct ColorMap cm;
    struct TextAttr ta;
    uint32_t pal[256];                                  /* the colours before */
    char title[80];
} CScr;
static CScr *cscrs;
typedef struct AWin {
    struct Window w;                                    /* first: a struct Window * is an AWin * */
    CScr *cs;                                           /* on this screen, NULL: on the desktop */
    QBitmap part;
    struct Layer layer;
    struct AWin *next;
    void *proc;
    QWin *q;
    struct RastPort rp;
    struct BitMap bm;
    char title[80];
    struct Gadget *act;                                 /* the pressed or the edited gadget */
    int editing, closing, ownport, lastm;
    ULONG quals;
} AWin;
static AWin *wins;
static struct IntuitionBase ibase;
struct IntuitionBase *IntuitionBase = &ibase;
static struct Screen scr;
static struct ColorMap cmap;
static struct QBitmap scr_q = { NULL, 640, 480, 640 };
static struct TextAttr topaz = { "topaz.font", 13, 0, 0 };
static UWORD pens[NUMDRIPENS + 1];
static struct DrawInfo dri;
struct TagItem *aros_tags(Tag t, va_list a, struct TagItem *out, int max);
static void rebind(AWin *a);
static void gadget_draw(AWin *a, struct Gadget *g, int hl);
static int isgt(struct Gadget *g) { return (g->GadgetType & (GTYP_GADTOOLS | GTYP_GTYPEMASK)) == (GTYP_GADTOOLS | GTYP_CUSTOMGADGET); }

/* ------------------------------------------------------------------ messages */
static int send_(AWin *a, ULONG class, UWORD code, APTR iaddr)
{
    struct IntuiMessage *m;
    long long s;
    int us;
    if (!(a->w.IDCMPFlags & class) || !a->w.UserPort || a->closing) return 0;
    m = krn_malloc(sizeof(struct ExtIntuiMessage));
    if (!m) return 0;
    m->ExecMessage.mn_ReplyPort = (struct MsgPort *)-1;                                      /* ReplyMsg() frees it */
    m->ExecMessage.mn_Length = sizeof *m;
    m->Class = class; m->Code = code; m->Qualifier = a->quals; m->IAddress = iaddr; m->IDCMPWindow = &a->w;
    m->MouseX = a->w.MouseX; m->MouseY = a->w.MouseY;
    krn_time(&s, &us);
    m->Seconds = s - 252460800; m->Micros = us;
    PutMsg(a->w.UserPort, &m->ExecMessage);
    return 1;
}
static ULONG quals(const QEvent *e)
{
    unsigned b;
    ULONG q = 0;
    qrx_mouse(NULL, NULL, &b);
    if (e->mods & QMOD_SHIFT) q |= IEQUALIFIER_LSHIFT;
    if (e->mods & QMOD_CTRL) q |= IEQUALIFIER_CONTROL;
    if (e->mods & QMOD_ALT) q |= IEQUALIFIER_LALT;
    if (e->mods & QMOD_CAPS) q |= IEQUALIFIER_CAPSLOCK;
    if (e->mods & QMOD_META) q |= IEQUALIFIER_LCOMMAND;
    if (e->repeat) q |= IEQUALIFIER_REPEAT;
    if (b & 1) q |= IEQUALIFIER_LEFTBUTTON;
    if (b & 2) q |= IEQUALIFIER_RBUTTON;
    return q;
}

/* ------------------------------------------------------------------ gadgets: buttons and strings */
static void gbox(AWin *a, struct Gadget *g, int *x, int *y, int *w, int *h)
{
    *x = g->LeftEdge + (g->Flags & GFLG_RELRIGHT ? a->w.Width - 1 : 0);
    *y = g->TopEdge + (g->Flags & GFLG_RELBOTTOM ? a->w.Height - 1 : 0);
    *w = g->Width + (g->Flags & GFLG_RELWIDTH ? a->w.Width : 0);
    *h = g->Height + (g->Flags & GFLG_RELHEIGHT ? a->w.Height : 0);
}
static struct Gadget *gat(AWin *a, int mx, int my)
{
    struct Gadget *g;
    int x, y, w, h;
    for (g = a->w.FirstGadget; g; g = g->NextGadget) {
        gbox(a, g, &x, &y, &w, &h);
        if (!(g->Flags & GFLG_DISABLED) && mx >= x && my >= y && mx < x + w && my < y + h) return g;
    }
    return NULL;
}
static void gadget_draw(AWin *a, struct Gadget *g, int hl)
{
    struct RastPort rp = a->rp;
    int x, y, w, h, type = g->GadgetType & GTYP_GTYPEMASK;
    APTR r = hl && (g->Flags & GFLG_GADGHIGHBITS) == GFLG_GADGHIMAGE ? g->SelectRender : g->GadgetRender;
    gbox(a, g, &x, &y, &w, &h);
    SetDrMd(&rp, JAM1);
    if (g->GadgetType & GTYP_GADTOOLS) aros_gt_draw(&rp, g, x, y, w, h, hl);
    if (isgt(g)) return;
    if (type == GTYP_STRGADGET) {
        struct StringInfo *s = g->SpecialInfo;
        char *t = s->Buffer;
        int n = strlen(t), cw = aros_font.tf_XSize, vis = w / cw, d = s->DispPos;
        if (s->BufferPos < d) d = s->BufferPos;
        if (s->BufferPos >= d + vis) d = s->BufferPos - vis + 1;
        s->DispPos = d; s->NumChars = n;
        if (r) DrawBorder(&rp, r, x, y);
        SetAPen(&rp, 0); RectFill(&rp, x, y, x + w - 1, y + h - 1);
        SetAPen(&rp, 1); Move(&rp, x, y + (h - aros_font.tf_YSize) / 2 + aros_font.tf_Baseline);
        if (n > d) Text(&rp, t + d, n - d > vis ? vis : n - d);
        if (a->act == g && a->editing) { SetAPen(&rp, 3); RectFill(&rp, x + (s->BufferPos - d) * cw, y, x + (s->BufferPos - d) * cw + 1, y + h - 1); }
        return;
    }
    if (r) { if (g->Flags & GFLG_GADGIMAGE) DrawImage(&rp, r, x, y); else DrawBorder(&rp, r, x, y); }
    if (g->GadgetText && (g->Flags & GFLG_LABELMASK) == GFLG_LABELITEXT) PrintIText(&rp, g->GadgetText, x, y);
    if (hl && (g->Flags & GFLG_GADGHIGHBITS) == GFLG_GADGHCOMP) { SetDrMd(&rp, COMPLEMENT); RectFill(&rp, x, y, x + w - 1, y + h - 1); }
    if (g->Flags & GFLG_DISABLED) { static const UWORD pat[2] = { 0x4444, 0x1111 }; rp.AreaPtrn = pat; rp.AreaPtSz = 1; SetAPen(&rp, 1); RectFill(&rp, x, y, x + w - 1, y + h - 1); }
}
void RefreshGList(struct Gadget *g, struct Window *w, struct Requester *r, LONG n) { for (; g && n; g = g->NextGadget, n--) gadget_draw((AWin *)w, g, g->Flags & GFLG_SELECTED); }
void RefreshGadgets(struct Gadget *g, struct Window *w, struct Requester *r) { RefreshGList(g, w, r, -1); }
UWORD AddGList(struct Window *w, struct Gadget *g, ULONG pos, LONG n, struct Requester *r)
{
    struct Gadget **pp = &w->FirstGadget, *l = g;
    UWORD p = 0;
    while (*pp && p < pos) { pp = &(*pp)->NextGadget; p++; }
    while (l->NextGadget && n != 1) { l = l->NextGadget; if (n > 0) n--; }
    l->NextGadget = *pp; *pp = g;
    return p;
}
UWORD AddGadget(struct Window *w, struct Gadget *g, ULONG pos) { return AddGList(w, g, pos, 1, NULL); }
UWORD RemoveGList(struct Window *w, struct Gadget *g, LONG n)
{
    struct Gadget **pp = &w->FirstGadget;
    UWORD p = 0;
    for (; *pp && *pp != g; pp = &(*pp)->NextGadget) p++;
    if (!*pp) return -1;
    for (; g->NextGadget && n != 1; n--) g = g->NextGadget;
    *pp = g->NextGadget; g->NextGadget = NULL;
    return p;
}
UWORD RemoveGadget(struct Window *w, struct Gadget *g) { return RemoveGList(w, g, 1); }
void OnGadget(struct Gadget *g, struct Window *w, struct Requester *r) { g->Flags &= ~GFLG_DISABLED; gadget_draw((AWin *)w, g, 0); }
void OffGadget(struct Gadget *g, struct Window *w, struct Requester *r) { g->Flags |= GFLG_DISABLED; gadget_draw((AWin *)w, g, 0); }
BOOL ActivateGadget(struct Gadget *g, struct Window *w, struct Requester *r)
{ AWin *a = (AWin *)w; if ((g->GadgetType & GTYP_GTYPEMASK) != GTYP_STRGADGET) return FALSE; a->act = g; a->editing = 1; gadget_draw(a, g, 0); return TRUE; }
static void edit_end(AWin *a, int code, int tell)
{
    struct Gadget *g = a->act;
    a->act = NULL; a->editing = 0;
    if (!g) return;
    if (g->Activation & GACT_LONGINT) ((struct StringInfo *)g->SpecialInfo)->LongInt = atoi(((struct StringInfo *)g->SpecialInfo)->Buffer);
    gadget_draw(a, g, 0);
    if (tell && (g->Activation & GACT_RELVERIFY)) send_(a, IDCMP_GADGETUP, code, g);
}
static void edit_key(AWin *a, const QEvent *e)
{
    struct StringInfo *s = a->act->SpecialInfo;
    char *t = s->Buffer;
    int n = strlen(t), p = s->BufferPos;
    if (p > n) p = n;
    if (e->ch == 13) { edit_end(a, 0, 1); return; }
    if (e->ch == 9) {                                   /* to the next string */
        struct Gadget *g = a->act->NextGadget;
        edit_end(a, 9, 1);
        for (; g; g = g->NextGadget) if ((g->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET) { ActivateGadget(g, &a->w, NULL); break; }
        return;
    }
    if (e->ch == 8) { if (p) { memmove(t + p - 1, t + p, n - p + 1); p--; } }
    else if (e->key == 0x4C) { if (p < n) memmove(t + p, t + p + 1, n - p); }
    else if (e->key == 0x50) { if (p) p--; }
    else if (e->key == 0x4F) { if (p < n) p++; }
    else if (e->ch >= 32 && n < s->MaxChars - 1 && (!(a->act->Activation & GACT_LONGINT) || (e->ch >= '0' && e->ch <= '9') || e->ch == '-'))
    { memmove(t + p + 1, t + p, n - p + 1); t[p++] = e->ch; }
    s->BufferPos = p;
    gadget_draw(a, a->act, 0);
}

/* ------------------------------------------------------------------ menus: the right button opens all of a strip in columns */
static QWin *mq;
static AWin *mw;
static struct { int x, y, w, h; UWORD code; int on; } mi[96];
static int nmi, mhot = -1;
static const char *itext(struct MenuItem *i) { return (i->Flags & ITEMTEXT) && i->ItemFill ? (char *)((struct IntuiText *)i->ItemFill)->IText : ""; }
static void menu_shut(int pick)
{
    AWin *a = mw;
    QWin *q = mq;
    if (!q) return;
    mq = NULL; mw = NULL;
    qwin_close(q);
    if (pick >= 0) {
        struct MenuItem *i = ItemAddress(a->w.MenuStrip, mi[pick].code);
        if (i && (i->Flags & CHECKIT)) { if (i->Flags & MENUTOGGLE) i->Flags ^= CHECKED; else i->Flags |= CHECKED; }
        if (i) i->NextSelect = MENUNULL;
    }
    send_(a, IDCMP_MENUPICK, pick >= 0 ? mi[pick].code : MENUNULL, NULL);
}
static void menu_paint(void)
{
    struct Menu *m;
    int mn = 0, k = 0, x = 4;
    qdraw_fill(&mq->bm, 0, 0, mq->w, mq->h, QRX_HEX(0x1E293B)); qdraw_frame(&mq->bm, 0, 0, mq->w, mq->h, QRX_HEX(0x60A5FA));
    for (m = mw->w.MenuStrip; m && k < nmi; m = m->NextMenu, mn++) {
        qdraw_text(&mq->bm, x + 6, 4, m->MenuName, -1, QFONT_BOLD, QRX_HEX(0x60A5FA));
        for (; k < nmi && MENUNUM(mi[k].code) == mn; k++) {
            struct MenuItem *i = ItemAddress(mw->w.MenuStrip, mi[k].code);
            char t[80];
            snprintf(t, sizeof t, "%s%s%s", i->Flags & CHECKED ? "* " : "", SUBNUM(mi[k].code) != NOSUB ? "- " : "", itext(i));
            if (k == mhot && mi[k].on) qdraw_fill(&mq->bm, mi[k].x, mi[k].y, mi[k].w, mi[k].h, QRX_HEX(0x3B82F6));
            qdraw_text_max(&mq->bm, mi[k].x + 6, mi[k].y + 1, t, mi[k].w - 24, QFONT_UI, QRX_HEX(mi[k].on ? 0xE2E8F0 : 0x64748B));
            if (i->Flags & COMMSEQ) { char c[2] = { i->Command, 0 }; qdraw_text(&mq->bm, mi[k].x + mi[k].w - 14, mi[k].y + 1, c, 1, QFONT_BOLD, QRX_HEX(0x94A3B8)); }
            x = mi[k].x;
        }
        x += 136;
    }
    qwin_damage(mq, 0, 0, mq->w, mq->h);
}
static int menu_event(QWin *q, const QEvent *e)
{
    int k, h = -1;
    static int moved;
    if (e->type == QEV_INACTIVE) { menu_shut(-1); return 1; }
    for (k = 0; k < nmi; k++) if (e->x >= mi[k].x && e->y >= mi[k].y && e->x < mi[k].x + mi[k].w && e->y < mi[k].y + mi[k].h && mi[k].on) h = k;
    if (e->type == QEV_MMOVE && h != mhot) { mhot = h; moved = 1; menu_paint(); }
    if (e->type == QEV_MUP && (h >= 0 || moved)) { moved = 0; menu_shut(h); }
    else if (e->type == QEV_KDOWN && e->ch == 27) menu_shut(-1);
    return 1;
}
static void gt_mouse(AWin *a, struct Gadget *g, int phase, const QEvent *e);
static int aevent(AWin *a, const QEvent *e);
static void menu_open(AWin *a)
{
    struct Menu *m;
    struct MenuItem *i, *s;
    int cols = 0, high = 0, mn = 0, x, y;
    nmi = 0; mhot = -1;
    for (m = a->w.MenuStrip; m; m = m->NextMenu, mn++, cols++) {
        int in = 0, ry = 22;
        for (i = m->FirstItem; i; i = i->NextItem, in++) {
            int sn = NOSUB;
            for (s = i->SubItem; ; s = s->NextItem) {
                struct MenuItem *it = i->SubItem ? s : i;
                if (i->SubItem && !s) break;
                if (i->SubItem) sn = sn == NOSUB ? 0 : sn + 1;
                if (nmi < 96) {
                    mi[nmi].x = 4 + cols * 136; mi[nmi].y = ry; mi[nmi].w = 134; mi[nmi].h = 17; mi[nmi].on = (it->Flags & ITEMENABLED) && (m->Flags & MENUENABLED);
                    mi[nmi++].code = FULLMENUNUM(mn, in, i->SubItem ? sn : NOSUB);
                    ry += 17;
                }
                if (!i->SubItem) break;
            }
        }
        if (ry > high) high = ry;
    }
    if (!nmi) return;
    qrx_mouse(&x, &y, NULL);
    if (x + cols * 136 + 8 > 640) x = 640 - cols * 136 - 8;
    if (x < 0) x = 0;
    if (y + high + 6 > 448) y = 448 - high - 6;
    if (y < 0) y = 0;
    mw = a;
    mq = qwin_open(x, y, cols * 136 + 6 > 640 ? 640 : cols * 136 + 6, high + 4, NULL, QWF_BORDERLESS | QWF_TOPMOST | QWF_SHELL);
    if (!mq) { mw = NULL; return; }
    mq->handler = menu_event;
    menu_paint();
}
struct MenuItem *ItemAddress(struct Menu *m, UWORD n)
{
    struct MenuItem *i;
    int k;
    if (n == MENUNULL) return NULL;
    for (k = MENUNUM(n); m && k; k--) m = m->NextMenu;
    if (!m) return NULL;
    for (i = m->FirstItem, k = ITEMNUM(n); i && k; k--) i = i->NextItem;
    if (i && SUBNUM(n) != NOSUB && i->SubItem) for (i = i->SubItem, k = SUBNUM(n); i && k; k--) i = i->NextItem;
    return i;
}
BOOL ResetMenuStrip(struct Window *w, struct Menu *m) { w->MenuStrip = m; return TRUE; }
static void menu_on(struct Window *w, UWORD n, int on)
{
    struct MenuItem *i = ItemAddress(w->MenuStrip, n);
    struct Menu *m;
    int k;
    if (i && ITEMNUM(n) != NOITEM) { if (on) i->Flags |= ITEMENABLED; else i->Flags &= ~ITEMENABLED; return; }
    for (m = w->MenuStrip, k = MENUNUM(n); m && k; k--) m = m->NextMenu;
    if (m) { if (on) m->Flags |= MENUENABLED; else m->Flags &= ~MENUENABLED; }
}
void OnMenu(struct Window *w, UWORD n) { menu_on(w, n, 1); }
void OffMenu(struct Window *w, UWORD n) { menu_on(w, n, 0); }
BOOL SetMenuStrip(struct Window *w, struct Menu *m) { w->MenuStrip = m; return TRUE; }
void ClearMenuStrip(struct Window *w) { qrx_lock(); if (mw == (AWin *)w) menu_shut(-1); w->MenuStrip = NULL; qrx_unlock(); }
static int menu_key(AWin *a, int ch)
{
    struct Menu *m;
    struct MenuItem *i;
    int mn = 0, in;
    for (m = a->w.MenuStrip; m; m = m->NextMenu, mn++) for (i = m->FirstItem, in = 0; i; i = i->NextItem, in++)
        if ((i->Flags & COMMSEQ) && (i->Flags & ITEMENABLED) && ToUpper(i->Command) == ToUpper(ch)) { i->NextSelect = MENUNULL; send_(a, IDCMP_MENUPICK, FULLMENUNUM(mn, in, NOSUB), NULL); return 1; }
    return 0;
}

/* ------------------------------------------------------------------ events, on the desktop's thread */
static void gt_mouse(AWin *a, struct Gadget *g, int phase, const QEvent *e)        /* GadTools' own kinds: 0 down, 1 moved, 2 up */
{
    int x, y, w, h, r;
    UWORD code = 0;
    gbox(a, g, &x, &y, &w, &h);
    r = aros_gt_mouse(g, phase, e->x - x, e->y - y, w, h, &code);
    if (r & 1) gadget_draw(a, g, phase == 0 || (phase == 1 && e->x >= x && e->y >= y && e->x < x + w && e->y < y + h));
    if (r & 2) send_(a, IDCMP_GADGETDOWN, code, g);
    if (r & 4) send_(a, IDCMP_MOUSEMOVE, code, g);
    if (r & 8) send_(a, IDCMP_GADGETUP, code, g);
}
static int event(QWin *q, const QEvent *e) { return aevent(q->user, e); }
static int scr_event(QWin *q, const QEvent *e)          /* a program's screen: the window under the mouse, the active one for keys */
{
    CScr *c = q->user;
    AWin *a, *t = NULL;
    QEvent v = *e;
    if (!c) return 0;
    if (e->type == QEV_KDOWN && (e->mods & QMOD_META) && (e->ch | 32) == 'm') { qwin_minimize(q, 1); return 1; }
    c->s.MouseX = e->x; c->s.MouseY = e->y;
    for (a = wins; a; a = a->next) {
        if (a->cs != c) continue;
        if (e->type >= QEV_MDOWN && e->type <= QEV_MMOVE && a->act) { t = a; break; }
        if (e->type != QEV_MDOWN) { if (&a->w == ibase.ActiveWindow) t = a; else if (!t) t = a; }
        else if (!t && e->x >= a->w.LeftEdge && e->y >= a->w.TopEdge && e->x < a->w.LeftEdge + a->w.Width && e->y < a->w.TopEdge + a->w.Height) t = a;
    }
    if (!t) { if (e->type == QEV_CLOSE && c->proc) qrx_break(c->proc); return 1; }
    if (e->type == QEV_MDOWN && ibase.ActiveWindow != &t->w) {
        QEvent k = { QEV_INACTIVE };
        for (a = wins; a; a = a->next) if (&a->w == ibase.ActiveWindow && a->cs == c) { aevent(a, &k); break; }
        k.type = QEV_ACTIVE; aevent(t, &k);
    }
    if (e->type >= QEV_MDOWN && e->type <= QEV_MMOVE) { v.x -= t->w.LeftEdge; v.y -= t->w.TopEdge; }
    if (e->type == QEV_MDOWN && t->w.BorderTop && (t->w.Flags & WFLG_CLOSEGADGET) && v.y < t->w.BorderTop && v.x >= t->w.Width - 14) v.type = QEV_CLOSE;
    return aevent(t, &v);
}
static int aevent(AWin *a, const QEvent *e)
{
    struct Gadget *g;
    int gzz;
    if (!a || a->closing) return 0;
    a->quals = quals(e);
    gzz = a->w.Flags & WFLG_GIMMEZEROZERO;
    if (e->type >= QEV_MDOWN && e->type <= QEV_MMOVE) {
        a->w.MouseX = e->x; a->w.MouseY = e->y;
        a->w.GZZMouseX = e->x - (gzz ? a->w.BorderLeft : 0); a->w.GZZMouseY = e->y - (gzz ? a->w.BorderTop : 0);
    }
    switch (e->type) {
    case QEV_MDOWN:
        if (e->button == QBTN_LEFT) {
            if (a->editing && gat(a, e->x, e->y) != a->act) edit_end(a, 0, 0);
            if ((g = gat(a, e->x, e->y)) && isgt(g)) {
                a->act = g; a->editing = 0;
                gt_mouse(a, g, 0, e);
                return 1;
            }
            if (g) {
                if ((g->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET) {
                    struct StringInfo *s = g->SpecialInfo;
                    int x, y, w, h, p;
                    gbox(a, g, &x, &y, &w, &h);
                    p = s->DispPos + (e->x - x) / aros_font.tf_XSize;
                    s->BufferPos = p > (int)strlen(s->Buffer) ? (int)strlen(s->Buffer) : p;
                    a->act = g; a->editing = 1;
                    gadget_draw(a, g, 0);
                } else {
                    a->act = g;
                    if (g->Activation & GACT_TOGGLESELECT) g->Flags ^= GFLG_SELECTED; else g->Flags |= GFLG_SELECTED;
                    gadget_draw(a, g, g->Flags & GFLG_SELECTED || (g->Activation & GACT_TOGGLESELECT));
                }
                if (g->Activation & GACT_IMMEDIATE) send_(a, IDCMP_GADGETDOWN, 0, g);
                return 1;
            }
            send_(a, IDCMP_MOUSEBUTTONS, SELECTDOWN, NULL);
        } else if (e->button == QBTN_RIGHT) {
            if (a->w.MenuStrip && !(a->w.Flags & WFLG_RMBTRAP)) menu_open(a);
            else send_(a, IDCMP_MOUSEBUTTONS, MENUDOWN, NULL);
        } else send_(a, IDCMP_MOUSEBUTTONS, MIDDLEDOWN, NULL);
        break;
    case QEV_MUP:
        if (e->button == QBTN_LEFT) {
            if (a->act && isgt(a->act)) { g = a->act; a->act = NULL; gt_mouse(a, g, 2, e); return 1; }
            if (a->act && !a->editing) {
                g = a->act; a->act = NULL;
                if (!(g->Activation & GACT_TOGGLESELECT)) g->Flags &= ~GFLG_SELECTED;
                gadget_draw(a, g, g->Flags & GFLG_SELECTED);
                if (gat(a, e->x, e->y) == g) { if (g->Activation & GACT_RELVERIFY) send_(a, IDCMP_GADGETUP, 0, g); }
                else send_(a, IDCMP_MOUSEBUTTONS, SELECTUP, NULL);
                return 1;
            }
            if (a->editing) return 1;
            send_(a, IDCMP_MOUSEBUTTONS, SELECTUP, NULL);
        } else send_(a, IDCMP_MOUSEBUTTONS, e->button == QBTN_RIGHT ? MENUUP : MIDDLEUP, NULL);
        break;
    case QEV_MMOVE:
        if (a->act && isgt(a->act)) { if ((ULONG)(e->ms - a->lastm) >= 20) { a->lastm = e->ms; gt_mouse(a, a->act, 1, e); } return 1; }
        if ((a->w.Flags & WFLG_REPORTMOUSE) || (a->act && !a->editing && (a->act->Activation & GACT_FOLLOWMOUSE))) {
            if ((ULONG)(e->ms - a->lastm) >= 20) { a->lastm = e->ms; send_(a, IDCMP_MOUSEMOVE, 0, NULL); }          /* 50 a second are enough */
        }
        break;
    case QEV_WHEEL:
        send_(a, IDCMP_RAWKEY, e->y > 0 ? 0x7B : 0x7A, NULL);
        break;
    case QEV_KDOWN: case QEV_KUP: {
        int k = qrx_key_amiga(e->key);
        if (a->editing && e->type == QEV_KDOWN) { edit_key(a, e); return 1; }
        if (e->type == QEV_KDOWN && (e->mods & QMOD_META) && e->ch > 32 && menu_key(a, e->ch)) return 1;
        if (e->type == QEV_KDOWN && e->ch && (a->w.IDCMPFlags & IDCMP_VANILLAKEY)) { send_(a, IDCMP_VANILLAKEY, e->key == 0x4C ? 127 : e->ch, NULL); return 1; }
        if (k >= 0) send_(a, IDCMP_RAWKEY, k | (e->type == QEV_KUP ? IECODE_UP_PREFIX : 0), NULL);
        break; }
    case QEV_CLOSE:
        if (!(a->w.IDCMPFlags & IDCMP_CLOSEWINDOW)) { if (a->proc) qrx_break(a->proc); }
        else send_(a, IDCMP_CLOSEWINDOW, 0, NULL);
        break;
    case QEV_ACTIVE: a->w.Flags |= WFLG_WINDOWACTIVE; ibase.ActiveWindow = &a->w; send_(a, IDCMP_ACTIVEWINDOW, 0, NULL); break;
    case QEV_INACTIVE: a->w.Flags &= ~WFLG_WINDOWACTIVE; if (ibase.ActiveWindow == &a->w) ibase.ActiveWindow = NULL; send_(a, IDCMP_INACTIVEWINDOW, 0, NULL); break;
    case QEV_RESIZE:
        rebind(a);
        RefreshGList(a->w.FirstGadget, &a->w, NULL, -1);
        send_(a, IDCMP_NEWSIZE, 0, NULL); send_(a, IDCMP_CHANGEWINDOW, 0, NULL); send_(a, IDCMP_REFRESHWINDOW, 0, NULL);
        break;
    }
    return 1;
}

/* ------------------------------------------------------------------ windows */
/* a window of a program's screen: its part of the picture, with a small frame of its own */
static void part_frame(AWin *a)
{
    QBitmap *b = &a->part;
    if (!a->w.BorderTop) return;
    qdraw_fill(b, 0, 0, b->w, a->w.BorderTop, PEN565(3));
    qdraw_frame(b, 0, 0, b->w, b->h, PEN565(1));
    qdraw_text_max(b, 4, 0, a->title, b->w - 22, QFONT_UI, PEN565(2));
    if (a->w.Flags & WFLG_CLOSEGADGET) { qdraw_line(b, b->w - 12, 4, b->w - 5, 11, PEN565(2)); qdraw_line(b, b->w - 5, 4, b->w - 12, 11, PEN565(2)); }
    qwin_damage(a->q, 0, 0, a->q->bm.w, a->q->bm.h);
}
static void part_box(AWin *a, int x, int y, int w, int h)
{
    QBitmap *s = &a->q->bm;
    if (w > s->w) w = s->w;
    if (h > s->h) h = s->h;
    if (x + w > s->w) x = s->w - w;
    if (y + h > s->h) y = s->h - h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    a->part.pix = s->pix + y * s->pitch + x; a->part.w = w; a->part.h = h; a->part.pitch = s->pitch;
    aros_bind_bm(&a->bm, &a->part, a->q);
    a->w.LeftEdge = x; a->w.TopEdge = y; a->w.Width = w; a->w.Height = h;
    a->w.GZZWidth = w - a->w.BorderLeft - a->w.BorderRight; a->w.GZZHeight = h - a->w.BorderTop - a->w.BorderBottom;
}
static void rebind(AWin *a)
{
    QWin *q = a->q;
    if (a->cs) return;
    aros_bind_bm(&a->bm, &q->bm, q);
    a->w.Width = q->w; a->w.Height = q->h; a->w.LeftEdge = q->x; a->w.TopEdge = q->y;
    a->w.GZZWidth = q->w - q->bl - q->br; a->w.GZZHeight = q->h - q->bt - q->bb;
}
struct Window *OpenWindowTagList(struct NewWindow *nw, struct TagItem *tags)
{
    static struct NewWindow none = { 50, 30, 300, 150, (UBYTE)-1, (UBYTE)-1 };
    struct TagItem *s = tags, *t;
    int x, y, w, h, iw = -1, ih = -1, b;
    AWin *a;
    ULONG f, idcmp, qf = 0;
    CONST_STRPTR title;
    struct Gadget *gl;
    int minw, minh;
    CScr *cs = NULL, *k;
    struct Screen *on = NULL;
    if (!nw) nw = &none;
    else if ((nw->Type & 15) == CUSTOMSCREEN) on = nw->Screen;
    x = nw->LeftEdge; y = nw->TopEdge; w = nw->Width; h = nw->Height; f = nw->Flags; idcmp = nw->IDCMPFlags; title = nw->Title; gl = nw->FirstGadget;
    minw = nw->MinWidth; minh = nw->MinHeight;
#define FL(b_) do { if (t->ti_Data) f |= (b_); else f &= ~(b_); } while (0)
    while ((t = NextTagItem(&s))) switch (t->ti_Tag) {
        case WA_Left: x = t->ti_Data; break; case WA_Top: y = t->ti_Data; break;
        case WA_Width: w = t->ti_Data; break; case WA_Height: h = t->ti_Data; break;
        case WA_InnerWidth: iw = t->ti_Data; break; case WA_InnerHeight: ih = t->ti_Data; break;
        case WA_IDCMP: idcmp = t->ti_Data; break; case WA_Flags: f |= t->ti_Data; break;
        case WA_Title: title = (CONST_STRPTR)t->ti_Data; break; case WA_Gadgets: gl = (struct Gadget *)t->ti_Data; break;
        case WA_CustomScreen: case WA_PubScreen: on = (struct Screen *)t->ti_Data; break;
        case WA_AutoAdjust: break;
        case WA_MinWidth: minw = t->ti_Data; break; case WA_MinHeight: minh = t->ti_Data; break;
        case WA_SizeGadget: FL(WFLG_SIZEGADGET); break; case WA_DragBar: FL(WFLG_DRAGBAR); break;
        case WA_DepthGadget: FL(WFLG_DEPTHGADGET); break; case WA_CloseGadget: FL(WFLG_CLOSEGADGET); break;
        case WA_Backdrop: FL(WFLG_BACKDROP); break; case WA_ReportMouse: FL(WFLG_REPORTMOUSE); break;
        case WA_Borderless: FL(WFLG_BORDERLESS); break; case WA_Activate: FL(WFLG_ACTIVATE); break;
        case WA_RMBTrap: FL(WFLG_RMBTRAP); break; case WA_GimmeZeroZero: FL(WFLG_GIMMEZEROZERO); break;
    }
    b = !(f & WFLG_BORDERLESS) || title;
    for (k = cscrs; k; k = k->next) if (&k->s == on) cs = k;
    if (cs) b = title || !(f & (WFLG_BORDERLESS | WFLG_BACKDROP));
    if (!b) qf |= QWF_BORDERLESS;
    if (f & WFLG_BACKDROP) qf |= QWF_DESKTOP;
    if (f & WFLG_SIZEGADGET) qf |= QWF_RESIZE;
    if (!(f & WFLG_CLOSEGADGET)) qf |= QWF_NOCLOSE;
    if (!(f & WFLG_DRAGBAR)) qf |= QWF_NODRAG;
    if (!(f & WFLG_DEPTHGADGET)) qf |= QWF_NODEPTH;
    if (w <= 0 || w > QRX_SCREEN_W) w = QRX_SCREEN_W;
    if (h <= 0 || h > QRX_SCREEN_H - 32) h = QRX_SCREEN_H - 32;
    if (iw < 0) iw = b ? w - 2 : w;
    if (ih < 0) ih = b ? h - 21 : h;
    /* as WA_AutoAdjust: a window made for a larger screen opens as large as this one allows */
    if (iw > QRX_SCREEN_W - 2 * !!b) iw = QRX_SCREEN_W - 2 * !!b;
    if (ih > QRX_SCREEN_H - 32 - 21 * !!b && !cs) ih = QRX_SCREEN_H - 32 - 21 * !!b;
    a = krn_malloc(sizeof *a);
    if (!a) return NULL;
    a->proc = krn_proc();
    a->cs = cs;
    if (cs) {
        a->q = cs->q;
        if (b) { a->w.BorderLeft = a->w.BorderRight = a->w.BorderBottom = 1; a->w.BorderTop = 15; }
        snprintf(a->title, sizeof a->title, "%s", title ? title : "");
        a->w.Flags = f;
        InitRastPort(&a->rp);
        a->rp.BitMap = &a->bm;
        part_box(a, x, y, iw + 2 * !!b, ih + 16 * !!b);
        goto made;
    }
    if (x + iw > QRX_SCREEN_W) x = QRX_SCREEN_W - iw;
    if (y + ih > QRX_SCREEN_H - 32) y = QRX_SCREEN_H - 32 - ih;
    a->q = qwin_open(x < 0 ? 0 : x, y < 0 ? 0 : y, iw, ih, title ? title : "", qf | QWF_HIDDEN);
    if (!a->q) { krn_free(a); return NULL; }
    a->q->user = a; a->q->icon = 0xF59E0B;
    a->q->min_w = minw > 0 ? (minw < a->q->w ? minw : a->q->w) : 60; a->q->min_h = minh > 0 ? (minh < a->q->h ? minh : a->q->h) : 40;
    InitRastPort(&a->rp);
    a->rp.BitMap = &a->bm;
    rebind(a);
made:
    a->w.RPort = a->w.BorderRPort = &a->rp;
    a->layer.rp = &a->rp; a->layer.Window = &a->w; a->layer.bounds.MaxX = a->w.Width - 1; a->layer.bounds.MaxY = a->w.Height - 1;
    a->layer.Width = a->w.Width; a->layer.Height = a->w.Height; a->w.WLayer = a->rp.Layer = &a->layer;
    if (!cs) {
    a->w.BorderLeft = a->q->bl; a->w.BorderTop = a->q->bt; a->w.BorderRight = a->q->br; a->w.BorderBottom = a->q->bb; a->w.MinWidth = a->q->min_w; a->w.MinHeight = a->q->min_h;
    }
    a->w.Flags = f; a->w.IDCMPFlags = idcmp; a->w.WScreen = cs ? &cs->s : &scr; a->w.FirstGadget = gl; a->w.IFont = &aros_font;
    a->w.DetailPen = 0; a->w.BlockPen = 1; a->w.MaxWidth = 640; a->w.MaxHeight = 448;
    snprintf(a->title, sizeof a->title, "%s", title ? title : ""); a->w.Title = title ? (UBYTE *)a->title : NULL;
    SetAPen(&a->rp, 1); SetBPen(&a->rp, 0);
    if (idcmp) { a->w.UserPort = CreateMsgPort(); a->ownport = 1; }
    if (f & WFLG_GIMMEZEROZERO) qrx_log("%s: GIMMEZEROZERO windows have no inner layer here", krn_name());
    qdraw_fill(cs ? &a->part : &a->q->bm, a->w.BorderLeft, a->w.BorderTop, a->w.Width - a->w.BorderLeft - a->w.BorderRight, a->w.Height - a->w.BorderTop - a->w.BorderBottom, PEN565(0));
    if (cs) part_frame(a);
    RefreshGList(gl, &a->w, NULL, -1);
    qrx_lock();
    a->next = wins; wins = a;
    a->w.NextWindow = a->w.WScreen->FirstWindow; a->w.WScreen->FirstWindow = &a->w;
    if (cs) {
        if (!ibase.ActiveWindow || (f & (WFLG_ACTIVATE | WFLG_BACKDROP)) || ((AWin *)ibase.ActiveWindow)->cs != cs) { a->w.Flags |= WFLG_WINDOWACTIVE; ibase.ActiveWindow = &a->w; send_(a, IDCMP_ACTIVEWINDOW, 0, NULL); }
        qwin_damage(a->q, 0, 0, a->q->bm.w, a->q->bm.h);
        qrx_unlock();
        return &a->w;
    }
    a->q->handler = event;
    a->q->flags &= ~QWF_HIDDEN;
    qwin_damage(a->q, 0, 0, a->q->w, a->q->h);
    if (!(f & WFLG_BACKDROP)) qwin_activate(a->q);
    qrx_unlock();
    return &a->w;
}
struct Window *OpenWindow(struct NewWindow *nw) { return OpenWindowTagList(nw, nw->Flags & WFLG_NW_EXTENDED ? ((struct ExtNewWindow *)nw)->Extension : NULL); }
struct Window *OpenWindowTags(struct NewWindow *nw, Tag t, ...) { struct TagItem l[48]; va_list a; va_start(a, t); aros_tags(t, a, l, 48); va_end(a); return OpenWindowTagList(nw, l); }
static void shut(AWin *a)                               /* locked */
{
    AWin **pp;
    struct Window **wp;
    a->closing = 1;
    if (mw == a) { QWin *q = mq; mq = NULL; mw = NULL; qwin_close(q); }
    for (pp = &wins; *pp; pp = &(*pp)->next) if (*pp == a) { *pp = a->next; break; }
    for (wp = &a->w.WScreen->FirstWindow; *wp; wp = &(*wp)->NextWindow) if (*wp == &a->w) { *wp = a->w.NextWindow; break; }
    if (ibase.ActiveWindow == &a->w) ibase.ActiveWindow = NULL;
    if (a->cs) { qdraw_fill(&a->part, 0, 0, a->part.w, a->part.h, PEN565(0)); qwin_damage(a->q, 0, 0, a->q->bm.w, a->q->bm.h); return; }
    a->q->user = NULL; a->q->handler = NULL;
    qwin_close(a->q);
}
void CloseWindow(struct Window *w)
{
    AWin *a = (AWin *)w;
    struct Message *m;
    if (!w) return;
    qrx_lock(); shut(a); qrx_unlock();
    if (a->w.UserPort && a->ownport) { while ((m = GetMsg(a->w.UserPort))) ReplyMsg(m); DeleteMsgPort(a->w.UserPort); }
    krn_free(a);
}
static int scr_gone(void *proc);
void aros_intui_gone(void *proc)
{
    AWin *a, *n;
    qrx_lock();
    for (a = wins; a; a = n) { n = a->next; if (a->proc == proc) { shut(a); krn_free(a); } }
    while (scr_gone(proc)) ;
    qrx_unlock();
}
void MoveWindow(struct Window *w, LONG dx, LONG dy) { if (((AWin *)w)->cs) { ChangeWindowBox(w, w->LeftEdge + dx, w->TopEdge + dy, w->Width, w->Height); return; } QWin *q = ((AWin *)w)->q; qwin_move(q, q->x + dx, q->y + dy); w->LeftEdge = q->x; w->TopEdge = q->y; }
void ChangeWindowBox(struct Window *w, LONG x, LONG y, LONG cw, LONG ch)
{
    AWin *a = (AWin *)w;
    if (a->cs) {                                        /* the picture moves along */
        QBitmap o = a->part;
        int i, n = o.w < cw ? o.w : cw, m = o.h < ch ? o.h : ch, sz = o.w != cw || o.h != ch;
        uint16_t *t = malloc(n * m * 2 + 2);
        if (!t) return;
        for (i = 0; i < m; i++) memcpy(t + i * n, o.pix + i * o.pitch, n * 2);
        qdraw_fill(&o, 0, 0, o.w, o.h, PEN565(0));
        part_box(a, x, y, cw, ch);
        qdraw_fill(&a->part, 0, 0, a->part.w, a->part.h, PEN565(0));
        for (i = 0; i < m && i < a->part.h; i++) memcpy(a->part.pix + i * a->part.pitch, t + i * n, (n < a->part.w ? n : a->part.w) * 2);
        free(t);
        part_frame(a);
        if (sz) { RefreshGList(w->FirstGadget, w, NULL, -1); send_(a, IDCMP_NEWSIZE, 0, NULL); send_(a, IDCMP_REFRESHWINDOW, 0, NULL); }
        qwin_damage(a->q, 0, 0, a->q->bm.w, a->q->bm.h);
        return;
    }
    QWin *q = ((AWin *)w)->q; qwin_move(q, x, y); if (cw != q->w || ch != q->h) qwin_resize(q, cw - q->bl - q->br, ch - q->bt - q->bb); else rebind((AWin *)w); }
void SizeWindow(struct Window *w, LONG dx, LONG dy) { ChangeWindowBox(w, ((AWin *)w)->cs ? w->LeftEdge : ((AWin *)w)->q->x, ((AWin *)w)->cs ? w->TopEdge : ((AWin *)w)->q->y, w->Width + dx, w->Height + dy); }
BOOL WindowLimits(struct Window *w, WORD a, WORD b, UWORD c, UWORD d) { QWin *q = ((AWin *)w)->q; if (((AWin *)w)->cs) return TRUE; if (a) w->MinWidth = q->min_w = a; if (b) w->MinHeight = q->min_h = b; return TRUE; }
void SetWindowTitles(struct Window *w, CONST_STRPTR t, CONST_STRPTR s) { AWin *a = (AWin *)w; if (t && t != (CONST_STRPTR)-1) { snprintf(a->title, sizeof a->title, "%s", t); a->w.Title = (UBYTE *)a->title; if (a->cs) part_frame(a); else qwin_title(a->q, t); } }
void WindowToFront(struct Window *w) { qwin_front(((AWin *)w)->q); }
void WindowToBack(struct Window *w) { qwin_back(((AWin *)w)->q); }
void ActivateWindow(struct Window *w) { qwin_activate(((AWin *)w)->q); }
BOOL ModifyIDCMP(struct Window *w, ULONG f)
{
    AWin *a = (AWin *)w;
    qrx_lock();
    w->IDCMPFlags = f;
    if (f && !w->UserPort) { w->UserPort = CreateMsgPort(); a->ownport = 1; }
    if (!f && w->UserPort && a->ownport) { struct MsgPort *p = w->UserPort; struct Message *m; w->UserPort = NULL; while ((m = GetMsg(p))) ReplyMsg(m); DeleteMsgPort(p); }
    qrx_unlock();
    return TRUE;
}
void RefreshWindowFrame(struct Window *w) { RefreshGList(w->FirstGadget, w, NULL, -1); }
void BeginRefresh(struct Window *w) { }
void EndRefresh(struct Window *w, BOOL c) { }
void ReportMouse(BOOL on, struct Window *w) { if (on) w->Flags |= WFLG_REPORTMOUSE; else w->Flags &= ~WFLG_REPORTMOUSE; }
void SetWindowPointerA(struct Window *w, struct TagItem *t) { }
void SetPointer(struct Window *w, UWORD *p, LONG h, LONG wd, LONG x, LONG y) { }
void ClearPointer(struct Window *w) { }

/* ------------------------------------------------------------------ pictures */
void DrawBorder(struct RastPort *rp, struct Border *b, LONG x, LONG y)
{
    for (; b; b = b->NextBorder) {
        int i;
        SetAPen(rp, b->FrontPen); SetDrMd(rp, b->DrawMode);
        for (i = 0; i < b->Count; i++) { int px = x + b->LeftEdge + b->XY[2 * i], py = y + b->TopEdge + b->XY[2 * i + 1]; if (i) Draw(rp, px, py); else Move(rp, px, py); }
    }
}
void PrintIText(struct RastPort *rp, struct IntuiText *t, LONG x, LONG y)
{
    for (; t; t = t->NextText) {
        struct TextFont *o = rp->Font;
        if (t->ITextFont) SetFont(rp, OpenFont(t->ITextFont));
        SetABPenDrMd(rp, t->FrontPen, t->BackPen, t->DrawMode);
        Move(rp, x + t->LeftEdge, y + t->TopEdge + rp->TxBaseline);
        Text(rp, t->IText, strlen(t->IText));
        SetFont(rp, o);
    }
}
LONG IntuiTextLength(struct IntuiText *t) { struct RastPort rp; InitRastPort(&rp); if (t->ITextFont) SetFont(&rp, OpenFont(t->ITextFont)); return TextLength(&rp, t->IText, strlen(t->IText)); }
void DrawImage(struct RastPort *rp, struct Image *i, LONG x, LONG y)
{
    for (; i; i = i->NextImage) {
        int px, py, p, mod = (i->Width + 15) / 16;
        QWin *w;
        QBitmap *b = aros_bm(rp, &w);
        if (!b) return;
        for (py = 0; py < i->Height; py++) for (px = 0; px < i->Width; px++) {
            int c = i->PlaneOnOff & ~i->PlanePick, k = 0, X = x + i->LeftEdge + px, Y = y + i->TopEdge + py;
            for (p = 0; p < 8 && i->ImageData; p++) if (i->PlanePick & (1 << p)) { if (i->ImageData[(k * i->Height + py) * mod + px / 16] & (0x8000 >> (px & 15))) c |= 1 << p; k++; }
            if ((unsigned)X < (unsigned)b->w && (unsigned)Y < (unsigned)b->h) b->pix[Y * b->pitch + X] = PEN565(c);
        }
        if (w) qwin_damage(w, x + i->LeftEdge, y + i->TopEdge, i->Width, i->Height);
    }
}

/* ------------------------------------------------------------------ the screen */
static void scr_shut(CScr *c)                           /* locked */
{
    CScr **pp;
    struct Screen **sp;
    AWin *a, *n;
    for (a = wins; a; a = n) { n = a->next; if (a->cs == c) shut(a); }
    for (pp = &cscrs; *pp; pp = &(*pp)->next) if (*pp == c) { *pp = c->next; break; }
    for (sp = &ibase.FirstScreen; *sp; sp = &(*sp)->NextScreen) if (*sp == &c->s) { *sp = c->s.NextScreen; break; }
    ibase.ActiveScreen = ibase.FirstScreen;
    c->q->user = NULL; c->q->handler = NULL;
    qwin_close(c->q);
    memcpy(aros_pal, c->pal, sizeof c->pal);
    krn_free(c);
}
static int scr_gone(void *proc) { CScr *c; for (c = cscrs; c; c = c->next) if (c->proc == proc) { scr_shut(c); return 1; } return 0; }
struct Screen *OpenScreenTagList(struct NewScreen *ns, struct TagItem *tags)
{
    struct TagItem *s = tags, *t;
    int w = 640, h = 480, type = CUSTOMSCREEN, i;
    CONST_STRPTR title = NULL;
    const struct ColorSpec *cs = NULL;
    const ULONG *c32 = NULL;
    LONG *err = NULL;
    CScr *c;
    if (ns) { w = ns->Width; h = ns->Height; type = ns->Type & 15; title = ns->DefaultTitle; }
    while ((t = NextTagItem(&s))) switch (t->ti_Tag) {
        case SA_Width: w = t->ti_Data; break; case SA_Height: h = t->ti_Data; break;
        case SA_Title: title = (CONST_STRPTR)t->ti_Data; break; case SA_Type: type = t->ti_Data & 15; break;
        case SA_LikeWorkbench: if (t->ti_Data) type = WBENCHSCREEN; break;
        case SA_Colors: cs = (const struct ColorSpec *)t->ti_Data; break; case SA_Colors32: c32 = (const ULONG *)t->ti_Data; break;
        case SA_ErrorCode: err = (LONG *)t->ti_Data; break;
    }
    if (type == WBENCHSCREEN) { scr.BlockPen = 1; return &scr; }
    if (w <= 0 || w > 640) w = 640;
    if (h <= 0 || h > 480) h = 480;
    c = krn_malloc(sizeof *c);
    if (c) c->q = qwin_open(0, 0, w, h, title ? title : krn_name(), QWF_FULLSCREEN);
    if (!c || !c->q) { krn_free(c); if (err) *err = OSERR_NOMEM; return NULL; }
    c->proc = krn_proc();
    memcpy(c->pal, aros_pal, sizeof c->pal);
    c->s = scr;
    c->s.FirstWindow = NULL; c->s.Width = w; c->s.Height = h; c->s.Flags = CUSTOMSCREEN; c->s.UserData = NULL;
    snprintf(c->title, sizeof c->title, "%s", title ? title : "");
    c->s.Title = c->s.DefaultTitle = (UBYTE *)c->title;
    aros_bind_bm(&c->bm, &c->q->bm, c->q);
    InitRastPort(&c->s.RastPort);
    c->s.RastPort.BitMap = &c->bm;
    c->cm = cmap; c->s.ViewPort.ColorMap = &c->cm; c->s.ViewPort.DWidth = w; c->s.ViewPort.DHeight = h;
    if (cs) for (; cs->ColorIndex != -1; cs++) SetRGB4(&c->s.ViewPort, cs->ColorIndex, cs->Red, cs->Green, cs->Blue);
    if (c32) LoadRGB32(&c->s.ViewPort, c32);
    for (i = 0; i < c->q->bm.h; i++) qdraw_fill(&c->q->bm, 0, i, c->q->bm.w, 1, PEN565(0));
    c->q->user = c;
    qrx_lock();
    c->next = cscrs; cscrs = c;
    c->s.NextScreen = ibase.FirstScreen; ibase.FirstScreen = ibase.ActiveScreen = &c->s;
    c->q->handler = scr_event;
    qwin_damage(c->q, 0, 0, w, h);
    qrx_unlock();
    return &c->s;
}
struct Screen *OpenScreen(struct NewScreen *ns) { return OpenScreenTagList(ns, ns->Type & NS_EXTENDED ? ((struct ExtNewScreen *)ns)->Extension : NULL); }
struct Screen *OpenScreenTags(struct NewScreen *ns, Tag t, ...) { struct TagItem l[48]; va_list a; va_start(a, t); aros_tags(t, a, l, 48); va_end(a); return OpenScreenTagList(ns, l); }
BOOL CloseScreen(struct Screen *s)
{
    CScr *c;
    if (s == &scr) return TRUE;
    qrx_lock();
    for (c = cscrs; c && &c->s != s; c = c->next) ;
    if (c && !c->s.FirstWindow) scr_shut(c); else c = NULL;
    qrx_unlock();
    return c != NULL;
}
static CScr *cscr_of(struct Screen *s) { CScr *c; for (c = cscrs; c && &c->s != s; c = c->next) ; return c; }
struct ScreenBuffer *AllocScreenBuffer(struct Screen *s, struct BitMap *bm, ULONG flags)
{
    struct ScreenBuffer *b = AllocVec(sizeof *b + 128, MEMF_CLEAR);
    if (!b) return NULL;
    b->sb_DBufInfo = (struct DBufInfo *)(b + 1);
    b->sb_BitMap = flags & SB_SCREEN_BITMAP ? s->RastPort.BitMap : bm ? bm : AllocBitMap(s->Width, s->Height, 16, 0, NULL);
    b->sb_DBufInfo->dbi_UserData1 = bm || (flags & SB_SCREEN_BITMAP) ? NULL : b->sb_BitMap;
    if (!b->sb_BitMap) { FreeVec(b); return NULL; }
    return b;
}
void FreeScreenBuffer(struct Screen *s, struct ScreenBuffer *b) { if (b) { if (b->sb_DBufInfo->dbi_UserData1) FreeBitMap(b->sb_DBufInfo->dbi_UserData1); FreeVec(b); } }
ULONG ChangeScreenBuffer(struct Screen *s, struct ScreenBuffer *b)      /* the picture is copied, the caller's stays its own */
{
    struct DBufInfo *d = b->sb_DBufInfo;
    if (b->sb_BitMap != s->RastPort.BitMap) BltBitMapRastPort(b->sb_BitMap, 0, 0, &s->RastPort, 0, 0, s->Width, s->Height, 0xC0);
    WaitTOF();
    if (d->dbi_SafeMessage.mn_ReplyPort) PutMsg(d->dbi_SafeMessage.mn_ReplyPort, &d->dbi_SafeMessage);
    if (d->dbi_DispMessage.mn_ReplyPort) PutMsg(d->dbi_DispMessage.mn_ReplyPort, &d->dbi_DispMessage);
    return 1;
}
struct List *LockPubScreenList(void)
{
    static struct List l;
    static struct PubScreenNode n;
    NEWLIST(&l); n.psn_Node.ln_Name = "Workbench"; n.psn_Screen = &scr; AddTail(&l, &n.psn_Node);
    return &l;
}
void UnlockPubScreenList(void) { }
void GetDefaultPubScreen(UBYTE *name) { strcpy((char *)name, "Workbench"); }
void SetDefaultPubScreen(CONST_STRPTR n) { }
UWORD PubScreenStatus(struct Screen *s, UWORD f) { return 0; }
UWORD SetPubScreenModes(UWORD m) { return 0; }
void ShowTitle(struct Screen *s, BOOL on) { }
IPTR GetDrawInfoAttr(struct DrawInfo *d, ULONG a, IPTR *err)
{
    if (err) *err = 0;
    if ((a & 0xFFFF0000) == GDIA_Pen) return (a & 0xFFFF) < NUMDRIPENS ? pens[a & 0xFFFF] : 1;
    if (err) *err = 1;
    return 0;
}
struct Screen *LockPubScreen(CONST_STRPTR n) { return !n || !Stricmp(n, "Workbench") ? &scr : NULL; }
void UnlockPubScreen(CONST_STRPTR n, struct Screen *s) { }
struct DrawInfo *GetScreenDrawInfo(struct Screen *s) { return &dri; }
void FreeScreenDrawInfo(struct Screen *s, struct DrawInfo *d) { }
void ScreenToFront(struct Screen *s) { CScr *c = cscr_of(s); if (c) { qwin_minimize(c->q, 0); qwin_activate(c->q); } }
void ScreenToBack(struct Screen *s) { CScr *c = cscr_of(s); if (c) qwin_minimize(c->q, 1); }
void DisplayBeep(struct Screen *s) { qsnd_beep(700, 150); }
void CurrentTime(ULONG *s, ULONG *us) { struct timeval tv; GetSysTime(&tv); *s = tv.tv_secs; *us = tv.tv_micro; }
BOOL DoubleClick(ULONG s0, ULONG u0, ULONG s1, ULONG u1) { return (LONG)((s1 - s0) * 1000 + ((LONG)u1 - (LONG)u0) / 1000) <= 500; }
IPTR LockIBase(IPTR n) { qrx_lock(); return 1; }
void UnlockIBase(IPTR n) { qrx_unlock(); }

/* ------------------------------------------------------------------ requesters */
static LONG ask(const char *title, const char *text, const char *gads)
{
    char g[128], *b[8], *p;
    int n = 0, lines = 1, w = 180, i, res, x, tw, th = qdraw_fonth(QFONT_UI) + 2;
    const char *s, *e;
    QWin *q;
    QEvent ev;
    snprintf(g, sizeof g, "%s", gads);
    for (p = g; p && n < 8; ) { b[n++] = p; p = strchr(p, '|'); if (p) *p++ = 0; }
    for (s = text; *s; s = *e ? e + 1 : e) { e = s + strcspn(s, "\n"); tw = qdraw_textw(s, e - s, QFONT_UI); if (tw + 32 > w) w = tw + 32; if (*e) lines++; }
    for (tw = 16, i = 0; i < n; i++) tw += qdraw_textw(b[i], -1, QFONT_UI) + 28;
    if (tw > w) w = tw;
    if (w > 600) w = 600;
    q = qwin_open((640 - w) / 2, 130, w, lines * th + 56, title, QWF_NODEPTH | QWF_NOCLOSE | QWF_TOPMOST);
    if (!q) return 0;
    qdraw_fill(&q->bm, q->bl, q->bt, w, lines * th + 56, QRX_HEX(0x1E293B));
    for (i = 0, s = text; ; s = e + 1, i++) { e = s + strcspn(s, "\n"); qdraw_text(&q->bm, 16, q->bt + 12 + i * th, s, e - s, QFONT_UI, QRX_HEX(0xE2E8F0)); if (!*e) break; }
    for (i = 0, x = 14; i < n; i++) { tw = qdraw_textw(b[i], -1, QFONT_UI) + 20; if (i == n - 1 && n > 1) x = q->w - tw - 14; qdraw_round(&q->bm, x, q->h - 32, tw, 23, QRX_HEX(i ? 0x334155 : 0x3B82F6)); qdraw_text(&q->bm, x + 10, q->h - 28, b[i], -1, QFONT_UI, 0xFFFF); x += tw + 8; }
    qwin_damage(q, 0, 0, q->w, q->h);
    for (res = -1; res < 0; ) {
        if (!qwin_event(q, &ev, 500)) { if (qrx_broken()) res = 0; continue; }
        if (ev.type == QEV_KDOWN && ev.ch == 13) res = n > 1 ? 1 : 0;
        if (ev.type == QEV_KDOWN && ev.ch == 27) res = 0;
        if (ev.type == QEV_MUP && ev.y >= q->h - 32) for (i = 0, x = 14; i < n; i++) { tw = qdraw_textw(b[i], -1, QFONT_UI) + 20; if (i == n - 1 && n > 1) x = q->w - tw - 14; if (ev.x >= x && ev.x < x + tw) res = i == n - 1 ? 0 : i + 1; x += tw + 8; }
    }
    qwin_close(q);
    return res;
}
/* the requester is answered before BuildEasyRequestArgs returns, SysReqHandler tells the answer */
struct Window *BuildEasyRequestArgs(struct Window *w, const struct EasyStruct *es, ULONG idcmp, APTR args)
{ struct Window *r = AllocVec(sizeof *r, MEMF_CLEAR); if (r) r->UserData = (BYTE *)(IPTR)EasyRequestArgs(w, es, NULL, args); return r; }
LONG SysReqHandler(struct Window *w, ULONG *idcmp, BOOL wait) { return (LONG)(IPTR)w->UserData; }
void FreeSysRequest(struct Window *w) { if ((IPTR)w > 1) FreeVec(w); }
LONG EasyRequestArgs(struct Window *w, const struct EasyStruct *es, ULONG *idcmp, APTR args)
{
    char t[512];
    static IPTR none[8];
    aros_vformat(t, sizeof t, es->es_TextFormat, args ? args : none);
    return ask(es->es_Title ? (char *)es->es_Title : "System Request", t, es->es_GadgetFormat);
}
LONG EasyRequest(struct Window *w, const struct EasyStruct *es, ULONG *idcmp, ...) { IPTR v[12]; va_list a; int i; va_start(a, idcmp); for (i = 0; i < 12; i++) v[i] = va_arg(a, IPTR); va_end(a); return EasyRequestArgs(w, es, idcmp, v); }
BOOL AutoRequest(struct Window *w, struct IntuiText *body, struct IntuiText *pos, struct IntuiText *neg, ULONG pf, ULONG nf, UWORD cw, UWORD ch)
{
    char t[512] = "", g[80];
    for (; body; body = body->NextText) snprintf(t + strlen(t), sizeof t - strlen(t), "%s%s", t[0] ? "\n" : "", body->IText);
    snprintf(g, sizeof g, "%s%s%s", pos ? (char *)pos->IText : "", pos ? "|" : "", (char *)neg->IText);
    return ask("System Request", t, g);
}

void aros_intui_init(void)
{
    static struct BitMap bm;
    int i;
    ibase.LibNode.lib_Node.ln_Name = "intuition.library"; ibase.LibNode.lib_Version = 45;
    ibase.ActiveScreen = ibase.FirstScreen = &scr;
    scr.Width = 640; scr.Height = 480; scr.Title = scr.DefaultTitle = "QRX OS One"; scr.Flags = WBENCHSCREEN;
    scr.BarHeight = 0; scr.WBorTop = 5; scr.WBorLeft = scr.WBorRight = scr.WBorBottom = 1; scr.Font = &topaz;
    InitRastPort(&scr.RastPort);
    aros_bind_bm(&bm, &scr_q, NULL);
    bm.pad = 0;                                         /* nothing is drawn on the screen itself */
    scr.RastPort.BitMap = &bm; scr.ViewPort.ColorMap = &cmap; scr.ViewPort.DWidth = 640; scr.ViewPort.DHeight = 480;
    cmap.Count = 256; cmap.Type = 3; cmap.VPModeID = 0x29000;
    for (i = 0; i < NUMDRIPENS; i++) pens[i] = 1;
    pens[DETAILPEN] = 0; pens[BLOCKPEN] = 1; pens[TEXTPEN] = 1; pens[SHINEPEN] = 2; pens[SHADOWPEN] = 1; pens[FILLPEN] = 3; pens[FILLTEXTPEN] = 2; pens[BACKGROUNDPEN] = 0; pens[HIGHLIGHTTEXTPEN] = 2;
    pens[NUMDRIPENS] = (UWORD)~0;
    dri.dri_Version = 2; dri.dri_NumPens = NUMDRIPENS; dri.dri_Pens = pens; dri.dri_Font = &aros_font; dri.dri_Depth = 16; dri.dri_Resolution.X = dri.dri_Resolution.Y = 22; dri.dri_Flags = DRIF_NEWLOOK;
}

IPTR WindowAction(struct Window *w, ULONG a, struct TagItem *t)
{
    AWin *x = (AWin *)w;
    if (a == WAC_WINDOWTOFRONT) WindowToFront(w);
    else if (a == WAC_WINDOWTOBACK) WindowToBack(w);
    else if (a == WAC_HIDEWINDOW && !x->cs) qwin_minimize(x->q, 1);
    else if (a == WAC_SHOWWINDOW && !x->cs) qwin_minimize(x->q, 0);
    else if (a == WAC_SENDIDCMPCLOSE) send_(x, IDCMP_CLOSEWINDOW, 0, NULL);
    return 0;
}
void ZipWindow(struct Window *w) { }

/* ------------------------------------------------------------------ keymap.library */
LONG MapRawKey(struct InputEvent *e, STRPTR buf, LONG size, struct KeyMap *map)
{
    int i, q = e->ie_Qualifier, c;
    if (e->ie_Class != IECLASS_RAWKEY || (e->ie_Code & IECODE_UP_PREFIX)) return 0;
    if (e->ie_Code >= 0x4C && e->ie_Code <= 0x4F) { if (size < 2) return -1; buf[0] = 0x9B; buf[1] = "ABCD"[e->ie_Code - 0x4C]; return 2; }
    if (e->ie_Code >= 0x50 && e->ie_Code <= 0x59) { if (size < 3) return -1; buf[0] = 0x9B; buf[1] = '0' + e->ie_Code - 0x50; buf[2] = '~'; return 3; }
    if (e->ie_Code == 0x46) { if (size < 1) return -1; buf[0] = 127; return 1; }
    for (i = 4; i < 0xE0; i++) if (qrx_key_amiga(i) == e->ie_Code) break;
    if (i == 0xE0) return 0;
    c = input_char(i, (q & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT) ? QMOD_SHIFT : 0) | (q & IEQUALIFIER_CONTROL ? QMOD_CTRL : 0) |
                      (q & (IEQUALIFIER_LALT | IEQUALIFIER_RALT) ? QMOD_ALT : 0) | (q & IEQUALIFIER_CAPSLOCK ? QMOD_CAPS : 0));
    if (!c) return 0;
    if (size < 1) return -1;
    buf[0] = c;
    return 1;
}
struct KeyMap *AskKeyMapDefault(void) { static struct KeyMap m; return &m; }
LONG MapANSI(CONST_STRPTR s, LONG n, STRPTR buf, LONG size, struct KeyMap *map)    /* characters to (code, qualifier) pairs */
{
    int k, i, q;
    for (k = 0; k < n; k++) {
        for (q = 0; q < 4; q++) {
            unsigned m = (q & 1 ? QMOD_SHIFT : 0) | (q & 2 ? QMOD_ALT : 0);
            for (i = 4; i < 0x64; i++) if (qrx_key_amiga(i) >= 0 && input_char(i, m) == (UBYTE)s[k]) goto got;
        }
        return 0;
    got:
        if (k >= size) return -1;
        buf[k * 2] = qrx_key_amiga(i); buf[k * 2 + 1] = (q & 1 ? IEQUALIFIER_LSHIFT : 0) | (q & 2 ? IEQUALIFIER_LALT : 0);
    }
    return n;
}
