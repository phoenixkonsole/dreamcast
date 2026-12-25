/* gadtools.library: buttons, check boxes, cycles, lists, sliders ... drawn with the pens of the
 * screen. Buttons and strings are gadgets intuition knows (aros_intui.c); the others come here
 * for drawing and for the mouse. */
#include "aros_int.h"
#include <intuition/gadgetclass.h>
#include <intuition/sghooks.h>

typedef struct GT {
    struct Gadget g;                    /* first */
    struct StringInfo si;
    struct Rectangle box;               /* the whole gadget with its frame, relative to g */
    int kind, place, dis;
    char label[80];
    int us;                             /* the underlined character, -1: none */
    char *buf;                          /* a string's memory */
    const char *text;                   /* TEXT */
    LONG num, min, max, vis;            /* NUMBER; CYCLE, MX, CHECKBOX, PALETTE, LISTVIEW: chosen; SLIDER, SCROLLER */
    CONST_STRPTR *labels;               /* CYCLE, MX */
    struct List *list;                  /* LISTVIEW */
    LONG top, ro, border, off, just;
    char fmt[40];
    int drag;
} GT;
#define GTG(g) ((g)->GadgetType & GTYP_GADTOOLS ? (GT *)(g) : NULL)

static void bevel(struct RastPort *rp, int x, int y, int w, int h, int in)
{
    if (w < 2 || h < 2) return;
    SetAPen(rp, in ? 1 : 2);
    Move(rp, x, y + h - 1); Draw(rp, x, y); Draw(rp, x + w - 2, y);
    SetAPen(rp, in ? 2 : 1);
    Move(rp, x + w - 1, y); Draw(rp, x + w - 1, y + h - 1); Draw(rp, x + 1, y + h - 1);
}
static void fill(struct RastPort *rp, int pen, int x, int y, int w, int h) { if (w > 0 && h > 0) { SetAPen(rp, pen); RectFill(rp, x, y, x + w - 1, y + h - 1); } }
static void say(struct RastPort *rp, int pen, int x, int y, const char *t, int n, int maxw)
{
    if (n < 0) n = strlen(t);
    while (n && TextLength(rp, t, n) > maxw) n--;
    SetAPen(rp, pen); Move(rp, x, y + rp->TxBaseline); Text(rp, t, n);
}
static void ghost(struct RastPort *rp, int x, int y, int w, int h)
{
    static const UWORD pat[2] = { 0x4444, 0x1111 };
    rp->AreaPtrn = pat; rp->AreaPtSz = 1; SetAPen(rp, 1); RectFill(rp, x, y, x + w - 1, y + h - 1); rp->AreaPtrn = NULL;
}
static int nlabels(CONST_STRPTR *l) { int n = 0; while (l && l[n]) n++; return n; }
static struct Node *item(struct List *l, int n) { struct Node *d; if (!l || l == (struct List *)~0) return NULL; for (d = l->lh_Head; d->ln_Succ && n; n--) d = d->ln_Succ; return d->ln_Succ ? d : NULL; }
static int nitems(struct List *l) { struct Node *d; int n = 0; if (l && l != (struct List *)~0) for (d = l->lh_Head; d->ln_Succ; d = d->ln_Succ) n++; return n; }
static int rowh(void) { return aros_font.tf_YSize + 1; }

/* knobs of SLIDER and SCROLLER; vertical when they are taller than wide */
static void knob(GT *t, int w, int h, int *pos, int *len)
{
    int up = h > w, room = (up ? h : w) - 4, range, at;
    if (t->kind == SLIDER_KIND) { range = t->max - t->min; at = t->num - t->min; *len = 10; }
    else { range = t->max - t->vis; at = t->num; *len = t->max > 0 && t->vis < t->max ? room * t->vis / t->max : room; if (*len < 8) *len = 8; }
    if (*len > room) *len = room;
    if (up && t->kind == SLIDER_KIND) at = range - at;
    *pos = range > 0 ? (room - *len) * at / range : 0;
}
static void setknob(GT *t, int w, int h, int at)
{
    int up = h > w, room = (up ? h : w) - 4, pos, len, range = t->kind == SLIDER_KIND ? t->max - t->min : t->max - t->vis, v;
    knob(t, w, h, &pos, &len);
    if (range <= 0 || room <= len) return;
    v = ((at - 2 - len / 2) * range + (room - len) / 2) / (room - len);
    if (up && t->kind == SLIDER_KIND) v = range - v;
    if (v < 0) v = 0;
    if (v > range) v = range;
    t->num = t->kind == SLIDER_KIND ? t->min + v : v;
}

void aros_gt_draw(struct RastPort *rp, struct Gadget *g, int x, int y, int w, int h, int hl)
{
    GT *t = GTG(g);
    int i, n, tw = TextLength(rp, t->label, strlen(t->label)), th = rp->TxHeight, lx, ly;
    char b[96];
    SetDrMd(rp, JAM1);
    switch (t->kind) {
    case GENERIC_KIND: return;
    case BUTTON_KIND:
        fill(rp, hl ? 3 : 0, x, y, w, h); bevel(rp, x, y, w, h, hl);
        break;
    case STRING_KIND: case INTEGER_KIND:
        bevel(rp, x - 4, y - 3, w + 8, h + 6, 0); bevel(rp, x - 3, y - 2, w + 6, h + 4, 1);
        break;
    case CHECKBOX_KIND:
        fill(rp, 0, x, y, w, h); bevel(rp, x, y, w, h, 0);
        if (t->num) { SetAPen(rp, 1); for (i = 0; i < 2; i++) { Move(rp, x + w / 4 + i, y + h / 2); Draw(rp, x + w / 2 - 1 + i, y + h - 4); Draw(rp, x + w * 3 / 4 + i, y + 3); } }
        break;
    case CYCLE_KIND:
        fill(rp, hl ? 3 : 0, x, y, w, h); bevel(rp, x, y, w, h, hl);
        SetAPen(rp, 1); Move(rp, x + 18, y + 2); Draw(rp, x + 18, y + h - 3);
        DrawEllipse(rp, x + 9, y + h / 2, 5, h / 2 - 4 > 5 ? 5 : h / 2 - 4); fill(rp, 1, x + 12, y + h / 2 - 1, 5, 2);
        if (t->num < nlabels(t->labels)) { const char *l = t->labels[t->num]; i = TextLength(rp, l, strlen(l)); say(rp, hl ? 2 : 1, x + 20 + (i < w - 22 ? (w - 22 - i) / 2 : 0), y + (h - th) / 2, l, -1, w - 22); }
        break;
    case MX_KIND:
        for (i = 0, n = nlabels(t->labels); i < n; i++) {
            int yy = y + i * (h / (n ? n : 1)), d = h / (n ? n : 1) - 2;
            if (d > 11) d = 11;
            fill(rp, i == t->num ? 3 : 0, x, yy, MX_WIDTH, d); bevel(rp, x, yy, MX_WIDTH, d, i == t->num);
            tw = TextLength(rp, t->labels[i], strlen(t->labels[i]));
            say(rp, 1, t->place & PLACETEXT_LEFT ? x - tw - 8 : x + MX_WIDTH + 8, yy + (d - th) / 2, t->labels[i], -1, 400);
        }
        return;
    case TEXT_KIND: case NUMBER_KIND: {
        const char *s = t->text ? t->text : "";
        if (t->kind == NUMBER_KIND) { IPTR v = t->num; aros_vformat(b, sizeof b, t->fmt, &v); s = b; }
        fill(rp, 0, x, y, w, h);
        if (t->border) bevel(rp, x, y, w, h, 1);
        i = TextLength(rp, s, strlen(s));
        say(rp, 1, x + (t->border ? 5 : 0) + (t->just == GTJ_CENTER && i < w - 10 ? (w - 10 - i) / 2 : t->just == GTJ_RIGHT && i < w - 10 ? w - 10 - i : 0), y + (h - th) / 2, s, -1, w - (t->border ? 8 : 0));
        break; }
    case PALETTE_KIND: {
        int cols = t->max > 8 ? 8 : t->max, rows, cw, ch;
        if (cols < 1) cols = 1;
        rows = (t->max + cols - 1) / cols; cw = w / cols; ch = h / (rows ? rows : 1);
        for (i = 0; i < t->max; i++) {
            int cx = x + i % cols * cw, cy = y + i / cols * ch;
            fill(rp, 0, cx, cy, cw, ch); fill(rp, t->off + i, cx + 2, cy + 2, cw - 4, ch - 4);
            if (t->off + i == t->num) bevel(rp, cx, cy, cw, ch, 1);
        }
        break; }
    case SLIDER_KIND: case SCROLLER_KIND: {
        int pos, len, up = h > w;
        knob(t, w, h, &pos, &len);
        fill(rp, 5, x, y, w, h); bevel(rp, x, y, w, h, 1);
        if (up) { fill(rp, t->drag ? 3 : 0, x + 2, y + 2 + pos, w - 4, len); bevel(rp, x + 2, y + 2 + pos, w - 4, len, 0); }
        else { fill(rp, t->drag ? 3 : 0, x + 2 + pos, y + 2, len, h - 4); bevel(rp, x + 2 + pos, y + 2, len, h - 4, 0); }
        if (t->kind == SLIDER_KIND && t->fmt[0]) {
            IPTR v = t->num;
            aros_vformat(b, sizeof b, t->fmt, &v);
            n = TextLength(rp, "0000", 4); i = TextLength(rp, b, strlen(b)); if (i > n) n = i;
            if (t->just & PLACETEXT_RIGHT) { fill(rp, 0, x + w + 6, y + (h - th) / 2, n, th); say(rp, 1, x + w + 6, y + (h - th) / 2, b, -1, n); }
            else if (t->just & PLACETEXT_ABOVE) { fill(rp, 0, x + (w - n) / 2, y - th - 2, n, th); say(rp, 1, x + (w - i) / 2, y - th - 2, b, -1, n); }
            else if (t->just & PLACETEXT_BELOW) { fill(rp, 0, x + (w - n) / 2, y + h + 2, n, th); say(rp, 1, x + (w - i) / 2, y + h + 2, b, -1, n); }
            else { fill(rp, 0, x - n - 6, y + (h - th) / 2, n, th); say(rp, 1, x - i - 6, y + (h - th) / 2, b, -1, n); tw += n; }
        }
        break; }
    case LISTVIEW_KIND: {
        int rows = (h - 4) / rowh(), all = nitems(t->list), kh = h - 4, kl = all > rows ? kh * rows / all : kh, kp = all > rows ? (kh - kl) * t->top / (all - rows) : 0;
        struct Node *d = item(t->list, t->top);
        fill(rp, 0, x, y, w, h); bevel(rp, x, y, w - 16, h, t->ro);
        for (i = 0; i < rows && d && d->ln_Succ; i++, d = d->ln_Succ) {
            int sel = t->top + i == t->num;
            if (sel) fill(rp, 3, x + 2, y + 2 + i * rowh(), w - 20, rowh());
            say(rp, sel ? 2 : 1, x + 5, y + 2 + i * rowh(), d->ln_Name ? d->ln_Name : "", -1, w - 26);
        }
        fill(rp, 5, x + w - 15, y, 15, h); bevel(rp, x + w - 15, y, 15, h, 1);
        fill(rp, 0, x + w - 13, y + 2 + kp, 11, kl); bevel(rp, x + w - 13, y + 2 + kp, 11, kl, 0);
        break; }
    }
    if (t->label[0]) {                                  /* the label beside, above or in the gadget */
        int bx = x + t->box.MinX, by = y + t->box.MinY, bw = t->box.MaxX, bh = t->box.MaxY;
        ly = by + (bh - th) / 2;
        if (t->place & PLACETEXT_IN) lx = bx + (bw - tw) / 2;
        else if (t->place & PLACETEXT_RIGHT) lx = bx + bw + 8;
        else if (t->place & PLACETEXT_ABOVE) { lx = bx + (bw - tw) / 2; ly = by - th - 3; }
        else if (t->place & PLACETEXT_BELOW) { lx = bx + (bw - tw) / 2; ly = by + bh + 3; }
        else lx = bx - tw - 8;
        say(rp, hl && t->kind == BUTTON_KIND ? 2 : 1, lx, ly, t->label, -1, 600);
        if (t->us >= 0) { i = lx + TextLength(rp, t->label, t->us); Move(rp, i, ly + rp->TxBaseline + 2); Draw(rp, i + TextLength(rp, t->label + t->us, 1) - 1, ly + rp->TxBaseline + 2); }
    }
    if (g->Flags & GFLG_DISABLED) ghost(rp, x, y, w, h);
}

int aros_gt_mouse(struct Gadget *g, int phase, int x, int y, int w, int h, UWORD *code)
{
    GT *t = GTG(g);
    int in = x >= 0 && y >= 0 && x < w && y < h, r = 1, old = t->num, n;
    switch (t->kind) {
    case CHECKBOX_KIND:
        if (phase == 2 && in) { t->num = !t->num; if (t->num) g->Flags |= GFLG_SELECTED; else g->Flags &= ~GFLG_SELECTED; r |= 8; } else if (phase == 1) r = 0;
        break;
    case CYCLE_KIND:
        n = nlabels(t->labels);
        if (phase == 2 && in && n) { t->num = (t->num + 1) % n; r |= 8; } else if (phase == 1) r = 0;
        break;
    case MX_KIND:
        n = nlabels(t->labels);
        if (phase || !n) return 0;
        t->num = y / (h / n);
        if (t->num >= n) t->num = n - 1;
        r = t->num == old ? 0 : 3;
        break;
    case PALETTE_KIND: {
        int cols = t->max > 8 ? 8 : t->max < 1 ? 1 : t->max, rows = (t->max + cols - 1) / cols, c;
        if (phase || !in) return phase == 2 ? 8 : 0;
        c = y * rows / h * cols + x * cols / w;
        if (c < t->max) t->num = t->off + c;
        break; }
    case SLIDER_KIND: case SCROLLER_KIND:
        if (phase == 0) t->drag = 1;
        if (phase < 2) setknob(t, w, h, h > w ? y : x); else t->drag = 0;
        r = phase == 1 && t->num == old ? 0 : 1;
        if (phase == 0 && (g->Activation & GACT_IMMEDIATE)) r |= 2;
        if (phase < 2 && t->num != old && (g->Activation & GACT_FOLLOWMOUSE)) r |= 4;
        if (phase == 2 && (g->Activation & GACT_RELVERIFY)) r |= 8;
        break;
    case LISTVIEW_KIND: {
        int rows = (h - 4) / rowh(), all = nitems(t->list);
        if (phase == 0) t->drag = x >= w - 16;
        if (t->drag) {
            if (phase == 2) { t->drag = 0; return 0; }
            t->top = all > rows ? (y - 2) * (all - rows) / (h - 4) : 0;
            if (t->top > all - rows) t->top = all - rows;
            if (t->top < 0) t->top = 0;
            return 1;
        }
        if (phase || t->ro || !in) return 0;
        n = t->top + (y - 2) / rowh();
        if (n >= all || (y - 2) / rowh() >= rows) return 0;
        t->num = n; r |= 8;
        break; }
    default: return 0;
    }
    *code = t->num;
    return r;
}

/* ------------------------------------------------------------------ making gadgets */
static void apply(GT *t, struct TagItem *tags, int fresh)
{
    struct TagItem *s = tags, *i;
    struct Gadget *g = &t->g;
    int act = 0;
    while ((i = NextTagItem(&s))) {
        IPTR d = i->ti_Data;
        switch (i->ti_Tag) {
        case GA_Disabled: if (d) g->Flags |= GFLG_DISABLED; else g->Flags &= ~GFLG_DISABLED; break;
        case GA_Immediate: act = GACT_IMMEDIATE; goto flag; case GA_RelVerify: act = GACT_RELVERIFY; goto flag;
        case GA_FollowMouse: act = GACT_FOLLOWMOUSE;
        flag: if (d) g->Activation |= act; else g->Activation &= ~act; break;
        case GT_Underscore: if (fresh) { char *p = strchr(t->label, (char)d); if (p) { t->us = p - t->label; memmove(p, p + 1, strlen(p)); } } break;
        case GTCB_Checked: t->num = !!d; if (d) g->Flags |= GFLG_SELECTED; else g->Flags &= ~GFLG_SELECTED; break;
        case GTCY_Labels: case GTMX_Labels: t->labels = (CONST_STRPTR *)d; break;
        case GTCY_Active: case GTMX_Active: t->num = d; break;
        case GTLV_Labels: t->list = (struct List *)d; if (d != (IPTR)~0 && t->top >= nitems(t->list)) t->top = 0; break;
        case GTLV_Selected: t->num = d == (IPTR)~0 || d == 0xFFFF ? -1 : (LONG)d; break;
        case GTLV_Top: t->top = d; break; case GTLV_ReadOnly: t->ro = d; break;
        case GTLV_MakeVisible: { int rows = (g->Height - 4) / rowh(); if ((LONG)d < t->top) t->top = d; else if ((LONG)d >= t->top + rows) t->top = d - rows + 1; break; }
        case GTTX_Text: t->text = (const char *)d; break; case GTTX_Border: case GTNM_Border: t->border = d; break;
        case GTTX_Justification: t->just = d; break;
        case GTNM_Number: if (t->kind == NUMBER_KIND) t->num = d; break;
        case GTNM_Format: case GTSL_LevelFormat: snprintf(t->fmt, sizeof t->fmt, "%s", d ? (char *)d : ""); break;
        case GTPA_Depth: t->max = 1 << (d > 6 ? 6 : d); break; case GTPA_NumColors: t->max = d > 64 ? 64 : d; break;
        case GTPA_Color: t->num = d; break; case GTPA_ColorOffset: t->off = d; break;
        case GTSC_Top: case GTSL_Level: t->num = (WORD)d; break; case GTSC_Total: case GTSL_Max: t->max = (WORD)d; break;
        case GTSC_Visible: t->vis = d; break; case GTSL_Min: t->min = (WORD)d; break; case GTSL_LevelPlace: t->just = d; break;
        case GTST_String: if (t->buf) { snprintf(t->buf, t->si.MaxChars, "%s", d ? (char *)d : ""); t->si.BufferPos = t->si.DispPos = 0; t->si.NumChars = strlen(t->buf); } break;
        case GTIN_Number: if (t->buf) { snprintf(t->buf, t->si.MaxChars, "%ld", (long)(LONG)d); t->si.LongInt = d; t->si.BufferPos = t->si.DispPos = 0; } break;
        }
    }
}
struct Gadget *CreateContext(struct Gadget **l)
{
    GT *t = AllocVec(sizeof *t, MEMF_CLEAR);
    if (!t) return NULL;
    t->g.GadgetType = GTYP_GADTOOLS | GTYP_CUSTOMGADGET; t->us = -1;
    if (l) *l = &t->g;
    return &t->g;
}
struct Gadget *CreateGadgetA(ULONG kind, struct Gadget *prev, struct NewGadget *ng, struct TagItem *tags)
{
    static const UBYTE place[] = { 0, PLACETEXT_IN, PLACETEXT_LEFT, PLACETEXT_LEFT, PLACETEXT_ABOVE, PLACETEXT_LEFT, PLACETEXT_LEFT, PLACETEXT_LEFT, PLACETEXT_LEFT, PLACETEXT_LEFT, 0, PLACETEXT_LEFT, PLACETEXT_LEFT, PLACETEXT_LEFT };
    GT *t;
    struct Gadget *g;
    int max;
    if (!prev || !ng || kind >= NUM_KINDS || kind == 10) return NULL;
    t = AllocVec(sizeof *t, MEMF_CLEAR);
    if (!t) return NULL;
    g = &t->g;
    t->kind = kind; t->us = -1;
    t->place = ng->ng_Flags & 0x1F ? ng->ng_Flags & 0x1F : place[kind];
    snprintf(t->label, sizeof t->label, "%s", ng->ng_GadgetText ? ng->ng_GadgetText : "");
    g->LeftEdge = ng->ng_LeftEdge; g->TopEdge = ng->ng_TopEdge; g->Width = ng->ng_Width; g->Height = ng->ng_Height;
    g->GadgetID = ng->ng_GadgetID; g->UserData = ng->ng_UserData;
    g->GadgetType = GTYP_GADTOOLS | GTYP_CUSTOMGADGET; g->Activation = GACT_RELVERIFY;
    switch (kind) {
    case BUTTON_KIND: g->GadgetType = GTYP_GADTOOLS | GTYP_BOOLGADGET; g->Flags = GFLG_GADGHNONE; break;
    case CHECKBOX_KIND: if (!GetTagData(GTCB_Scaled, 0, tags)) { g->Width = CHECKBOX_WIDTH; if (g->Height > 15 || g->Height < CHECKBOX_HEIGHT) g->Height = 13; } break;
    case MX_KIND: {
        int n = nlabels((CONST_STRPTR *)GetTagData(GTMX_Labels, 0, tags)), sp = GetTagData(GTMX_Spacing, 1, tags), one = GetTagData(GTMX_Scaled, 0, tags) ? g->Height : aros_font.tf_YSize;
        g->Width = MX_WIDTH; g->Height = n * (one + sp); g->Activation = GACT_IMMEDIATE;
        if (!(ng->ng_Flags & PLACETEXT_LEFT)) t->place = PLACETEXT_RIGHT;
        t->label[0] = 0;
        break; }
    case LISTVIEW_KIND: t->num = -1; break;
    case NUMBER_KIND: strcpy(t->fmt, "%ld"); break;
    case PALETTE_KIND: t->max = 2; t->num = 1; break;
    case SLIDER_KIND: t->max = 15; t->just = PLACETEXT_LEFT; g->Activation = 0; break;
    case SCROLLER_KIND: t->vis = 2; g->Activation = 0; break;
    case STRING_KIND: case INTEGER_KIND:
        max = GetTagData(kind == STRING_KIND ? GTST_MaxChars : GTIN_MaxChars, kind == STRING_KIND ? 64 : 10, tags) + 1;
        t->buf = AllocVec(max, MEMF_CLEAR);
        if (!t->buf) { FreeVec(t); return NULL; }
        g->GadgetType = GTYP_GADTOOLS | GTYP_STRGADGET; g->Flags = GFLG_GADGHNONE;
        if (kind == INTEGER_KIND) g->Activation |= GACT_LONGINT;
        t->si.Buffer = (STRPTR)t->buf; t->si.MaxChars = max; g->SpecialInfo = &t->si;
        if (kind == INTEGER_KIND) strcpy(t->buf, "0");
        g->LeftEdge += 4; g->TopEdge += 3; g->Width -= 8; g->Height -= 6;
        t->box.MinX = -4; t->box.MinY = -3;
        break;
    }
    t->box.MaxX = kind == CHECKBOX_KIND ? g->Width : ng->ng_Width; t->box.MaxY = kind == CHECKBOX_KIND ? g->Height : ng->ng_Height;
    apply(t, tags, 1);
    prev->NextGadget = g;
    return g;
}
struct Gadget *CreateGadget(ULONG k, struct Gadget *p, struct NewGadget *ng, Tag t, ...) { struct TagItem l[32]; va_list a; va_start(a, t); aros_tags(t, a, l, 32); va_end(a); return CreateGadgetA(k, p, ng, l); }
void FreeGadgets(struct Gadget *g) { while (g) { struct Gadget *n = g->NextGadget; GT *t = GTG(g); if (t) { if (t->buf) FreeVec(t->buf); FreeVec(t); } g = n; } }
void GT_SetGadgetAttrsA(struct Gadget *g, struct Window *w, struct Requester *r, struct TagItem *tags)
{
    GT *t = g ? GTG(g) : NULL;
    if (!t) return;
    qrx_lock(); apply(t, tags, 0); qrx_unlock();
    if (w) RefreshGList(g, w, r, 1);
}
void GT_SetGadgetAttrs(struct Gadget *g, struct Window *w, struct Requester *r, Tag t, ...) { struct TagItem l[32]; va_list a; va_start(a, t); aros_tags(t, a, l, 32); va_end(a); GT_SetGadgetAttrsA(g, w, r, l); }
LONG GT_GetGadgetAttrsA(struct Gadget *g, struct Window *w, struct Requester *r, struct TagItem *tags)
{
    GT *t = g ? GTG(g) : NULL;
    struct TagItem *s = tags, *i;
    LONG n = 0;
    if (!t) return 0;
    while ((i = NextTagItem(&s))) {
        IPTR v;
        switch (i->ti_Tag) {
        case GA_Disabled: v = !!(g->Flags & GFLG_DISABLED); break;
        case GTCB_Checked: case GTCY_Active: case GTMX_Active: case GTPA_Color: case GTSC_Top: case GTSL_Level: case GTNM_Number: case GTLV_Selected: v = t->num; break;
        case GTCY_Labels: case GTMX_Labels: v = (IPTR)t->labels; break; case GTLV_Labels: v = (IPTR)t->list; break;
        case GTLV_Top: v = t->top; break; case GTTX_Text: v = (IPTR)t->text; break;
        case GTSC_Total: case GTSL_Max: v = t->max; break; case GTSC_Visible: v = t->vis; break; case GTSL_Min: v = t->min; break;
        case GTST_String: v = (IPTR)t->buf; break; case GTIN_Number: v = t->buf ? atoi(t->buf) : 0; break;
        default: continue;
        }
        *(IPTR *)i->ti_Data = v; n++;
    }
    return n;
}
LONG GT_GetGadgetAttrs(struct Gadget *g, struct Window *w, struct Requester *r, Tag t, ...) { struct TagItem l[32]; va_list a; va_start(a, t); aros_tags(t, a, l, 32); va_end(a); return GT_GetGadgetAttrsA(g, w, r, l); }
struct IntuiMessage *GT_GetIMsg(struct MsgPort *p) { return (struct IntuiMessage *)GetMsg(p); }
void GT_ReplyIMsg(struct IntuiMessage *m) { if (m) ReplyMsg(&m->ExecMessage); }
struct IntuiMessage *GT_FilterIMsg(struct IntuiMessage *m) { return m; }
struct IntuiMessage *GT_PostFilterIMsg(struct IntuiMessage *m) { return m; }
void GT_RefreshWindow(struct Window *w, struct Requester *r) { RefreshGList(w->FirstGadget, w, r, -1); }
void GT_BeginRefresh(struct Window *w) { }
void GT_EndRefresh(struct Window *w, BOOL c) { }
void DrawBevelBoxA(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h, struct TagItem *tags)
{
    int in = FindTagItem(GTBB_Recessed, tags) != NULL, f = GetTagData(GTBB_FrameType, BBFT_BUTTON, tags);
    UBYTE p = rp->FgPen;
    bevel(rp, x, y, w, h, in);
    if (f != BBFT_BUTTON) bevel(rp, x + 1, y + 1, w - 2, h - 2, !in);
    SetAPen(rp, p);
}
void DrawBevelBox(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h, Tag t, ...) { struct TagItem l[8]; va_list a; va_start(a, t); aros_tags(t, a, l, 8); va_end(a); DrawBevelBoxA(rp, x, y, w, h, l); }
APTR GetVisualInfoA(struct Screen *s, struct TagItem *t) { return s; }
APTR GetVisualInfo(struct Screen *s, Tag t, ...) { return s; }
void FreeVisualInfo(APTR v) { }

/* ------------------------------------------------------------------ menus */
typedef struct { struct Menu m; APTR user; char name[]; } GMenu;
typedef struct { struct MenuItem i; APTR user; struct IntuiText t; char name[]; } GItem;
struct Menu *CreateMenusA(struct NewMenu *nm, struct TagItem *tags)
{
    struct Menu *first = NULL, *m = NULL;
    struct MenuItem *it = NULL, *sub = NULL;
    for (; nm->nm_Type != NM_END; nm++) {
        int type = nm->nm_Type & 63;
        const char *l = nm->nm_Label && nm->nm_Label != NM_BARLABEL && !(nm->nm_Type & 0x80) ? (const char *)nm->nm_Label : NULL;
        if (nm->nm_Type & NM_IGNORE) continue;
        if (type == NM_TITLE) {
            GMenu *n = AllocVec(sizeof *n + (l ? strlen(l) : 0) + 1, MEMF_CLEAR);
            if (!n) break;
            strcpy(n->name, l ? l : ""); n->m.MenuName = (STRPTR)n->name; n->user = nm->nm_UserData;
            n->m.Flags = (nm->nm_Flags & NM_MENUDISABLED) ? 0 : MENUENABLED;
            if (m) m->NextMenu = &n->m; else first = &n->m;
            m = &n->m; it = sub = NULL;
        } else if (m) {
            GItem *n = AllocVec(sizeof *n + (l ? strlen(l) : 0) + 1, MEMF_CLEAR);
            if (!n) break;
            n->user = nm->nm_UserData; n->i.MutualExclude = nm->nm_MutualExclude; n->i.NextSelect = MENUNULL;
            n->i.Flags = ((nm->nm_Flags & ~HIGHFLAGS) ^ ITEMENABLED) | HIGHCOMP;
            if (l) { strcpy(n->name, l); n->t.IText = (STRPTR)n->name; n->t.FrontPen = 1; n->i.ItemFill = &n->t; n->i.Flags |= ITEMTEXT; } else n->i.Flags &= ~(ITEMENABLED | ITEMTEXT);
            if (nm->nm_CommKey && !(nm->nm_Flags & NM_COMMANDSTRING)) { n->i.Flags |= COMMSEQ; n->i.Command = nm->nm_CommKey[0]; } else n->i.Flags &= ~COMMSEQ;
            if (type == NM_SUB && it) { if (sub) sub->NextItem = &n->i; else it->SubItem = &n->i; sub = &n->i; }
            else { if (it) it->NextItem = &n->i; else m->FirstItem = &n->i; it = &n->i; sub = NULL; }
        }
    }
    return first;
}
struct Menu *CreateMenus(struct NewMenu *nm, Tag t, ...) { return CreateMenusA(nm, NULL); }
void FreeMenus(struct Menu *m)
{
    while (m) {
        struct Menu *n = m->NextMenu;
        struct MenuItem *i = m->FirstItem, *in, *s, *sn;
        for (; i; i = in) { in = i->NextItem; for (s = i->SubItem; s; s = sn) { sn = s->NextItem; FreeVec(s); } FreeVec(i); }
        FreeVec(m);
        m = n;
    }
}
BOOL LayoutMenusA(struct Menu *m, APTR vi, struct TagItem *t)
{
    int x = 0;
    for (; m; m = m->NextMenu) {
        struct MenuItem *i;
        int y = 0;
        m->LeftEdge = x; m->Width = qdraw_textw(m->MenuName, -1, QFONT_UI) + 16; m->Height = 13; x += m->Width;
        for (i = m->FirstItem; i; i = i->NextItem) { i->TopEdge = y; i->Width = 134; i->Height = 17; y += 17; }
    }
    return TRUE;
}
BOOL LayoutMenus(struct Menu *m, APTR vi, Tag t, ...) { return LayoutMenusA(m, vi, NULL); }
BOOL LayoutMenuItemsA(struct MenuItem *i, APTR vi, struct TagItem *t) { return TRUE; }
