/* More of graphics.library, layers.library and diskfont.library: templates, regions, display modes. */
#include "aros_int.h"
#include <graphics/gfxbase.h>
#include <cybergraphx/cybergraphics.h>

static void dmg(QWin *w, int x, int y, int cw, int ch) { if (w) { if (w->flags & QWF_FULLSCREEN) qwin_damage(w, 0, 0, w->bm.w, w->bm.h); else qwin_damage(w, x, y, cw, ch); } }
#define BIT(p, x) ((p)[(x) >> 3] & (0x80 >> ((x) & 7)))
void BltTemplate(const PLANEPTR s, WORD sx, WORD mod, struct RastPort *rp, WORD dx, WORD dy, WORD w, WORD h)
{
    QWin *win;
    QBitmap *b = aros_bm(rp, &win);
    uint16_t fg = PEN565(rp->FgPen), bg = PEN565(rp->BgPen);
    int x, y, inv = rp->DrawMode & INVERSVID;
    if (!b) return;
    for (y = 0; y < h; y++) {
        const UBYTE *p = s + y * mod;
        uint16_t *d = b->pix + (dy + y) * b->pitch + dx;
        if ((unsigned)(dy + y) >= (unsigned)b->h) continue;
        for (x = 0; x < w; x++) {
            int on = !BIT(p, sx + x) == !!inv;
            if ((unsigned)(dx + x) >= (unsigned)b->w) continue;
            if (rp->DrawMode & COMPLEMENT) { if (on) d[x] ^= 0xFFFF; } else if (on) d[x] = fg; else if (rp->DrawMode & JAM2) d[x] = bg;
        }
    }
    dmg(win, dx, dy, w, h);
}
void BltPattern(struct RastPort *rp, PLANEPTR m, WORD x0, WORD y0, WORD x1, WORD y1, ULONG mod)
{
    int x, y;
    if (!m) { RectFill(rp, x0, y0, x1, y1); return; }
    for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) if (BIT(m + (y - y0) * mod, x - x0)) RectFill(rp, x, y, x, y);
}
void BltMaskBitMapRastPort(struct BitMap *s, WORD sx, WORD sy, struct RastPort *rp, WORD dx, WORD dy, WORD w, WORD h, ULONG mt, PLANEPTR mask)
{
    int mod = GetBitMapAttr(s, BMA_FLAGS) & BMF_STANDARD ? s->BytesPerRow : ((GetBitMapAttr(s, BMA_WIDTH) + 15) >> 4) * 2, y;
    for (y = 0; y < h; y++) {                           /* the runs of set bits */
        const UBYTE *m = mask + (sy + y) * mod;
        int x = 0, a;
        while (x < w) {
            while (x < w && !BIT(m, sx + x)) x++;
            for (a = x; x < w && BIT(m, sx + x); x++) ;
            if (x > a) BltBitMapRastPort(s, sx + a, sy + y, rp, dx + a, dy + y, x - a, 1, 0xC0);
        }
    }
}
UWORD ScalerDiv(UWORD f, UWORD n, UWORD d) { return d ? ((ULONG)f * n + d / 2) / d : 0; }
void BitMapScale(struct BitScaleArgs *a)
{
    struct RastPort rs, rd;
    QBitmap *s, *d;
    struct BitMap *tmp = NULL;
    QWin *win = NULL;
    int x, y;
    a->bsa_DestWidth = ScalerDiv(a->bsa_SrcWidth, a->bsa_XDestFactor, a->bsa_XSrcFactor);
    a->bsa_DestHeight = ScalerDiv(a->bsa_SrcHeight, a->bsa_YDestFactor, a->bsa_YSrcFactor);
    if (a->bsa_Flags & 1) return;                       /* BSAF_CALCULATE is not in the headers */
    InitRastPort(&rs); InitRastPort(&rd); rs.BitMap = a->bsa_SrcBitMap; rd.BitMap = a->bsa_DestBitMap;
    d = aros_bm(&rd, &win);
    if (!aros_bm(&rs, NULL)) {                          /* planes: through a picture */
        tmp = AllocBitMap(a->bsa_SrcX + a->bsa_SrcWidth, a->bsa_SrcY + a->bsa_SrcHeight, 16, 0, NULL);
        if (!tmp) return;
        rs.BitMap = tmp;
        BltBitMapRastPort(a->bsa_SrcBitMap, 0, 0, &rs, 0, 0, a->bsa_SrcX + a->bsa_SrcWidth, a->bsa_SrcY + a->bsa_SrcHeight, 0xC0);
    }
    s = aros_bm(&rs, NULL);
    if (s && d) for (y = 0; y < a->bsa_DestHeight && a->bsa_DestY + y < d->h; y++) {
        int sy = a->bsa_SrcY + y * a->bsa_SrcHeight / a->bsa_DestHeight;
        if (sy >= s->h) break;
        for (x = 0; x < a->bsa_DestWidth && a->bsa_DestX + x < d->w; x++) {
            int sx = a->bsa_SrcX + x * a->bsa_SrcWidth / a->bsa_DestWidth;
            if (sx < s->w) d->pix[(a->bsa_DestY + y) * d->pitch + a->bsa_DestX + x] = s->pix[sy * s->pitch + sx];
        }
    }
    dmg(win, a->bsa_DestX, a->bsa_DestY, a->bsa_DestWidth, a->bsa_DestHeight);
    if (tmp) FreeBitMap(tmp);
}
void InitBitMap(struct BitMap *b, BYTE d, UWORD w, UWORD h) { b->BytesPerRow = ((w + 15) >> 4) * 2; b->Rows = h; b->Depth = d; b->Flags = BMF_STANDARD; b->pad = 0; }
PLANEPTR AllocRaster(UWORD w, UWORD h) { return AllocVec((ULONG)((w + 15) >> 4) * 2 * h + 2, MEMF_CHIP); }
void FreeRaster(PLANEPTR p, UWORD w, UWORD h) { FreeVec(p); }

BOOL Flood(struct RastPort *rp, ULONG mode, LONG x, LONG y)
{
    QWin *win;
    QBitmap *b = aros_bm(rp, &win);
    uint16_t c, o = PEN565((UBYTE)rp->AOlPen), n = PEN565(rp->FgPen);
    int *st, max = 1024, k = 0;
#define IN(q) ((mode ? (q) == c : (q) != o) && (q) != n)
    if (!b || (unsigned)x >= (unsigned)b->w || (unsigned)y >= (unsigned)b->h) return FALSE;
    c = b->pix[y * b->pitch + x];
    if (!IN(c)) return TRUE;
    st = malloc(max * sizeof *st);
    if (!st) return FALSE;
    st[k++] = y << 16 | x;
    while (k) {                                         /* a line at a time */
        int yy, a, e, d;
        uint16_t *p;
        yy = st[--k] >> 16; a = e = st[k] & 0xFFFF; p = b->pix + yy * b->pitch;
        if (!IN(p[a])) continue;
        while (a && IN(p[a - 1])) a--;
        while (e < b->w - 1 && IN(p[e + 1])) e++;
        for (x = a; x <= e; x++) p[x] = n;
        for (d = -1; d <= 1; d += 2) {
            int r = 0;
            if ((unsigned)(yy + d) >= (unsigned)b->h) continue;
            for (p = b->pix + (yy + d) * b->pitch, x = a; x <= e; x++) {
                int in = IN(p[x]);
                if (in && !r) {
                    if (k == max) { int *t = realloc(st, (max *= 2) * sizeof *st); if (!t) { free(st); return FALSE; } st = t; }
                    st[k++] = (yy + d) << 16 | x;
                }
                r = in;
            }
        }
    }
    free(st);
    dmg(win, 0, 0, b->w, b->h);
    return TRUE;
}

/* ------------------------------------------------------------------ text and rastports */
WORD TextExtent(struct RastPort *rp, CONST_STRPTR s, ULONG n, struct TextExtent *t)
{
    int w = TextLength(rp, s, n);
    t->te_Width = w; t->te_Height = rp->TxHeight;
    t->te_Extent.MinX = 0; t->te_Extent.MaxX = w ? w - 1 : 0; t->te_Extent.MinY = -rp->TxBaseline; t->te_Extent.MaxY = rp->TxHeight - rp->TxBaseline - 1;
    return w;
}
ULONG TextFit(struct RastPort *rp, CONST_STRPTR s, ULONG n, struct TextExtent *t, struct TextExtent *lim, LONG dir, ULONG w, ULONG h)
{
    ULONG k = 0;
    int have = 0;
    if (lim && w > lim->te_Width) w = lim->te_Width;
    if (h < rp->TxHeight) n = 0;
    for (; k < n; k++) { int c = TextLength(rp, dir < 0 ? s - k : s + k, 1); if (have + c > (LONG)w) break; have += c; }
    if (t) TextExtent(rp, dir < 0 ? s - k + 1 : s, k, t);
    return k;
}
ULONG AskSoftStyle(struct RastPort *rp) { return FSF_BOLD | FSF_UNDERLINED; }
ULONG SetWriteMask(struct RastPort *rp, ULONG m) { rp->Mask = m; return 1; }
ULONG SetOutlinePen(struct RastPort *rp, ULONG p) { ULONG o = (UBYTE)rp->AOlPen; rp->AOlPen = p; rp->Flags |= AREAOUTLINE; return o; }
ULONG GetOutlinePen(struct RastPort *rp) { return (UBYTE)rp->AOlPen; }
void SetRPAttrsA(struct RastPort *rp, struct TagItem *s)
{
    struct TagItem *t;
    while ((t = NextTagItem(&s))) switch (t->ti_Tag) {
        case RPTAG_Font: SetFont(rp, (struct TextFont *)t->ti_Data); break; case RPTAG_APen: SetAPen(rp, t->ti_Data); break;
        case RPTAG_BPen: SetBPen(rp, t->ti_Data); break; case RPTAG_DrMd: SetDrMd(rp, t->ti_Data); break;
        case RPTAG_OutlinePen: SetOutlinePen(rp, t->ti_Data); break; case RPTAG_WriteMask: rp->Mask = t->ti_Data; break;
        case RPTAG_FgColor: SetAPen(rp, aros_nearest(t->ti_Data)); break; case RPTAG_BgColor: SetBPen(rp, aros_nearest(t->ti_Data)); break;
    }
}
void GetRPAttrsA(struct RastPort *rp, struct TagItem *s)
{
    struct TagItem *t;
    while ((t = NextTagItem(&s))) {
        IPTR *p = (IPTR *)t->ti_Data;
        switch (t->ti_Tag) {
        case RPTAG_Font: *p = (IPTR)rp->Font; break; case RPTAG_APen: *p = GetAPen(rp); break; case RPTAG_BPen: *p = GetBPen(rp); break;
        case RPTAG_DrMd: *p = GetDrMd(rp); break; case RPTAG_OutlinePen: *p = (UBYTE)rp->AOlPen; break; case RPTAG_WriteMask: *p = rp->Mask; break;
        case RPTAG_MaxPen: *p = 255; break; case RPTAG_FgColor: *p = aros_pal[(UBYTE)rp->FgPen]; break; case RPTAG_BgColor: *p = aros_pal[(UBYTE)rp->BgPen]; break;
        case RPTAG_DrawBounds: { struct Rectangle *r = (struct Rectangle *)p; QBitmap *b = aros_bm(rp, NULL); r->MinX = r->MinY = 0; r->MaxX = b ? b->w - 1 : -1; r->MaxY = b ? b->h - 1 : -1; break; }
        }
    }
}
void SetRPAttrs(struct RastPort *rp, Tag t, ...) { struct TagItem l[16]; va_list a; va_start(a, t); aros_tags(t, a, l, 16); va_end(a); SetRPAttrsA(rp, l); }
void GetRPAttrs(struct RastPort *rp, Tag t, ...) { struct TagItem l[16]; va_list a; va_start(a, t); aros_tags(t, a, l, 16); va_end(a); GetRPAttrsA(rp, l); }

/* ------------------------------------------------------------------ colours, pens from pictures */
void SetRGB32CM(struct ColorMap *cm, ULONG n, ULONG r, ULONG g, ULONG b) { SetRGB32(NULL, n, r, g, b); }
void SetRGB4CM(struct ColorMap *cm, WORD n, UBYTE r, UBYTE g, UBYTE b) { SetRGB4(NULL, n, r, g, b); }
ULONG GetRGB4(struct ColorMap *cm, LONG n) { uint32_t c = aros_pal[n & 255]; return (c >> 20 & 15) << 8 | (c >> 12 & 15) << 4 | (c >> 4 & 15); }
ULONG FindColor(struct ColorMap *cm, ULONG r, ULONG g, ULONG b, ULONG max)
{
    int i, best = 0, bd = 1 << 30, m = max > 255 ? 255 : (int)max;
    for (i = 0; i <= m; i++) {
        int x = (int)(aros_pal[i] >> 16 & 255) - (int)(r >> 24), y = (int)(aros_pal[i] >> 8 & 255) - (int)(g >> 24), z = (int)(aros_pal[i] & 255) - (int)(b >> 24), d = x * x + y * y + z * z;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}
LONG ReadPixelLine8(struct RastPort *rp, LONG x, LONG y, ULONG w, UBYTE *p, struct RastPort *t) { ULONG i; for (i = 0; i < w; i++) p[i] = ReadPixel(rp, x + i, y); return w; }
LONG ReadPixelArray8(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, UBYTE *p, struct RastPort *t)
{ LONG y; for (y = y0; y <= y1; y++, p += (x1 - x0 + 16) & ~15) ReadPixelLine8(rp, x0, y, x1 - x0 + 1, p, t); return (x1 - x0 + 1) * (y1 - y0 + 1); }
LONG WritePixelLine8(struct RastPort *rp, ULONG x, ULONG y, ULONG w, UBYTE *p, struct RastPort *t) { WriteChunkyPixels(rp, x, y, x + w - 1, y, p, w); return w; }
ULONG WritePixelArrayAlpha(APTR src, UWORD sx, UWORD sy, UWORD mod, struct RastPort *rp, UWORD x, UWORD y, UWORD w, UWORD h, ULONG alpha)
{
    QWin *win;
    QBitmap *b = aros_bm(rp, &win);
    int i, j, ga = alpha >> 24;
    if (!b) return 0;
    for (j = 0; j < h && y + j < b->h; j++) {
        const UBYTE *s = (UBYTE *)src + (sy + j) * mod + sx * 4;    /* ARGB bytes */
        uint16_t *d = b->pix + (y + j) * b->pitch + x;
        for (i = 0; i < w && x + i < b->w; i++, s += 4) {
            int a = s[0] * ga / 255, r = d[i] >> 8 & 0xF8, g = d[i] >> 3 & 0xFC, l = d[i] << 3 & 0xF8;
            if (a) d[i] = QRX_RGB(r + (s[1] - r) * a / 255, g + (s[2] - g) * a / 255, l + (s[3] - l) * a / 255);
        }
    }
    dmg(win, x, y, w, h);
    return w * h;
}

/* ------------------------------------------------------------------ regions: rectangles that do not overlap */
typedef struct RegionRectangle RR;
static void bounds(struct Region *r)
{
    RR *q = r->RegionRectangle;
    if (!q) { memset(&r->bounds, 0, sizeof r->bounds); r->bounds.MaxX = r->bounds.MaxY = -1; return; }
    r->bounds = q->bounds;
    for (; q; q = q->Next) {
        if (q->bounds.MinX < r->bounds.MinX) r->bounds.MinX = q->bounds.MinX;
        if (q->bounds.MinY < r->bounds.MinY) r->bounds.MinY = q->bounds.MinY;
        if (q->bounds.MaxX > r->bounds.MaxX) r->bounds.MaxX = q->bounds.MaxX;
        if (q->bounds.MaxY > r->bounds.MaxY) r->bounds.MaxY = q->bounds.MaxY;
    }
}
static int put(struct Region *r, int x0, int y0, int x1, int y1)
{
    RR *q;
    if (x1 < x0 || y1 < y0) return 1;
    q = AllocVec(sizeof *q, 0);
    if (!q) return 0;
    q->bounds.MinX = x0; q->bounds.MinY = y0; q->bounds.MaxX = x1; q->bounds.MaxY = y1;
    q->Prev = NULL; q->Next = r->RegionRectangle;
    if (q->Next) q->Next->Prev = q;
    r->RegionRectangle = q;
    return 1;
}
static void clear(struct Region *r) { RR *q = r->RegionRectangle, *n; for (; q; q = n) { n = q->Next; FreeVec(q); } r->RegionRectangle = NULL; }
struct Region *NewRegion(void) { struct Region *r = AllocVec(sizeof *r, MEMF_CLEAR); if (r) bounds(r); return r; }
void DisposeRegion(struct Region *r) { if (r) { clear(r); FreeVec(r); } }
void ClearRegion(struct Region *r) { clear(r); bounds(r); }
BOOL ClearRectRegion(struct Region *r, struct Rectangle *c)
{
    RR *q = r->RegionRectangle, *n;
    int ok = 1;
    r->RegionRectangle = NULL;
    for (; q; q = n) {
        struct Rectangle b = q->bounds;
        n = q->Next; FreeVec(q);
        if (c->MaxX < b.MinX || c->MinX > b.MaxX || c->MaxY < b.MinY || c->MinY > b.MaxY) { ok &= put(r, b.MinX, b.MinY, b.MaxX, b.MaxY); continue; }
        ok &= put(r, b.MinX, b.MinY, b.MaxX, c->MinY - 1);
        ok &= put(r, b.MinX, c->MaxY + 1, b.MaxX, b.MaxY);
        if (c->MinY > b.MinY) b.MinY = c->MinY;
        if (c->MaxY < b.MaxY) b.MaxY = c->MaxY;
        ok &= put(r, b.MinX, b.MinY, c->MinX - 1, b.MaxY);
        ok &= put(r, c->MaxX + 1, b.MinY, b.MaxX, b.MaxY);
    }
    bounds(r);
    return ok;
}
BOOL OrRectRegion(struct Region *r, struct Rectangle *c)
{ int ok = ClearRectRegion(r, c) && put(r, c->MinX, c->MinY, c->MaxX, c->MaxY); bounds(r); return ok; }
void AndRectRegion(struct Region *r, struct Rectangle *c)
{
    RR *q = r->RegionRectangle, *n;
    r->RegionRectangle = NULL;
    for (; q; q = n) {
        struct Rectangle b = q->bounds;
        n = q->Next; FreeVec(q);
        put(r, b.MinX > c->MinX ? b.MinX : c->MinX, b.MinY > c->MinY ? b.MinY : c->MinY, b.MaxX < c->MaxX ? b.MaxX : c->MaxX, b.MaxY < c->MaxY ? b.MaxY : c->MaxY);
    }
    bounds(r);
}
BOOL OrRegionRegion(struct Region *a, struct Region *b) { RR *q; int ok = 1; if (a != b) for (q = a->RegionRectangle; q; q = q->Next) ok &= OrRectRegion(b, &q->bounds); return ok; }
BOOL AndRegionRegion(struct Region *a, struct Region *b)
{
    struct Region o = { 0 };
    RR *p, *q;
    int ok = 1;
    if (a == b) return 1;
    for (p = a->RegionRectangle; p; p = p->Next) for (q = b->RegionRectangle; q; q = q->Next)
        ok &= put(&o, p->bounds.MinX > q->bounds.MinX ? p->bounds.MinX : q->bounds.MinX, p->bounds.MinY > q->bounds.MinY ? p->bounds.MinY : q->bounds.MinY,
                  p->bounds.MaxX < q->bounds.MaxX ? p->bounds.MaxX : q->bounds.MaxX, p->bounds.MaxY < q->bounds.MaxY ? p->bounds.MaxY : q->bounds.MaxY);
    clear(b);
    b->RegionRectangle = o.RegionRectangle;
    bounds(b);
    return ok;
}
BOOL XorRectRegion(struct Region *r, struct Rectangle *c)
{
    struct Region n = { 0 };
    RR *q;
    int ok = put(&n, c->MinX, c->MinY, c->MaxX, c->MaxY);
    for (q = r->RegionRectangle; q; q = q->Next) ok &= ClearRectRegion(&n, &q->bounds);
    ok &= ClearRectRegion(r, c);
    for (q = n.RegionRectangle; q; q = q->Next) ok &= put(r, q->bounds.MinX, q->bounds.MinY, q->bounds.MaxX, q->bounds.MaxY);
    clear(&n); bounds(r);
    return ok;
}

/* ------------------------------------------------------------------ layers: a part of a picture */
struct Layer_Info *NewLayerInfo(void) { return AllocVec(sizeof(struct Layer_Info), MEMF_CLEAR); }
void DisposeLayerInfo(struct Layer_Info *l) { FreeVec(l); }
typedef struct { struct Layer l; struct RastPort rp; struct BitMap bm; QBitmap q; } LPart;
struct Layer *CreateUpfrontLayer(struct Layer_Info *li, struct BitMap *bm, LONG x0, LONG y0, LONG x1, LONG y1, LONG flags, struct BitMap *super)
{
    LPart *p = AllocVec(sizeof *p, MEMF_CLEAR);
    struct RastPort t;
    QWin *w = NULL;
    QBitmap *b;
    if (!p) return NULL;
    InitRastPort(&p->rp); t.BitMap = bm; b = aros_bm(&t, &w);
    p->l.rp = &p->rp; p->l.LayerInfo = li; p->l.Flags = flags; p->l.bounds.MinX = x0; p->l.bounds.MinY = y0; p->l.bounds.MaxX = x1; p->l.bounds.MaxY = y1;
    p->l.Width = x1 - x0 + 1; p->l.Height = y1 - y0 + 1; p->rp.Layer = &p->l; p->rp.BitMap = bm;
    if (b && x0 >= 0 && y0 >= 0 && x0 < b->w && y0 < b->h) {
        p->q.pix = b->pix + y0 * b->pitch + x0; p->q.pitch = b->pitch;
        p->q.w = x1 < b->w ? x1 - x0 + 1 : b->w - x0; p->q.h = y1 < b->h ? y1 - y0 + 1 : b->h - y0;
        aros_bind_bm(&p->bm, &p->q, w); p->rp.BitMap = &p->bm;
        SetRast(&p->rp, 0);
    }
    p->l.back = li->top_layer; li->top_layer = &p->l;
    if (p->l.back) p->l.back->front = &p->l;
    return &p->l;
}
struct Layer *CreateBehindLayer(struct Layer_Info *li, struct BitMap *bm, LONG x0, LONG y0, LONG x1, LONG y1, LONG f, struct BitMap *s) { return CreateUpfrontLayer(li, bm, x0, y0, x1, y1, f, s); }
LONG DeleteLayer(LONG d, struct Layer *l)
{
    if (!l) return FALSE;
    if (l->front) l->front->back = l->back; else if (l->LayerInfo) l->LayerInfo->top_layer = l->back;
    if (l->back) l->back->front = l->front;
    FreeVec(l);
    return TRUE;
}
struct Layer *WhichLayer(struct Layer_Info *li, LONG x, LONG y) { struct Layer *l = li->top_layer; for (; l; l = l->back) if (x >= l->bounds.MinX && y >= l->bounds.MinY && x <= l->bounds.MaxX && y <= l->bounds.MaxY) return l; return NULL; }
struct Region *InstallClipRegion(struct Layer *l, struct Region *r) { struct Region *o = l->ClipRegion; l->ClipRegion = r; return o; }
void LockLayer(LONG d, struct Layer *l) { }
void UnlockLayer(struct Layer *l) { }
void LockLayerInfo(struct Layer_Info *l) { }
void UnlockLayerInfo(struct Layer_Info *l) { }

/* ------------------------------------------------------------------ one display mode: 640 x 480 in 65536 colours */
#define MODE 0x29000
static const struct Rectangle full = { 0, 0, 639, 479 };
DisplayInfoHandle FindDisplayInfo(ULONG id) { return id == MODE ? (DisplayInfoHandle)MODE : NULL; }
ULONG NextDisplayInfo(ULONG id) { return id == (ULONG)INVALID_ID ? MODE : (ULONG)INVALID_ID; }
ULONG ModeNotAvailable(ULONG id) { return id == MODE ? 0 : DI_AVAIL_NOMONITOR; }
ULONG BestModeIDA(struct TagItem *t) { return MODE; }
ULONG BestCModeIDTagList(struct TagItem *t) { return MODE; }
IPTR GetCyberIDAttr(ULONG a, ULONG id)
{
    switch (a) { case CYBRIDATTR_PIXFMT: return PIXFMT_RGB16PC; case CYBRIDATTR_WIDTH: return 640; case CYBRIDATTR_HEIGHT: return 480; case CYBRIDATTR_DEPTH: return 16; case CYBRIDATTR_BPPIX: return 2; }
    return (IPTR)-1;
}
ULONG GetDisplayInfoData(DisplayInfoHandle h, UBYTE *buf, ULONG size, ULONG tag, ULONG id)
{
    union { struct DisplayInfo d; struct DimensionInfo m; struct MonitorInfo o; struct NameInfo n; } u;
    ULONG n;
    memset(&u, 0, sizeof u);
    switch (tag) {
    case DTAG_DISP: n = sizeof u.d; u.d.PropertyFlags = DIPF_IS_WB | DIPF_IS_FOREIGN; u.d.Resolution.x = u.d.Resolution.y = 22; u.d.PixelSpeed = 35; u.d.PaletteRange = 65535; u.d.RedBits = u.d.BlueBits = 5; u.d.GreenBits = 6; break;
    case DTAG_DIMS: n = sizeof u.m; u.m.MaxDepth = 16; u.m.MinRasterWidth = 32; u.m.MinRasterHeight = 32; u.m.MaxRasterWidth = 640; u.m.MaxRasterHeight = 480; u.m.Nominal = u.m.MaxOScan = u.m.VideoOScan = u.m.TxtOScan = u.m.StdOScan = full; break;
    case DTAG_MNTR: n = sizeof u.o; u.o.ViewPositionRange = full; u.o.TotalRows = 525; u.o.TotalColorClocks = 114; u.o.PreferredModeID = MODE; break;
    case DTAG_NAME: n = sizeof u.n; strcpy((char *)u.n.Name, "Dreamcast: 640x480 16bit"); break;
    default: return 0;
    }
    if (n > size) n = size;
    memcpy(buf, &u, n);
    return n;
}

/* ------------------------------------------------------------------ fonts: the system's own */
struct TextFont *OpenDiskFont(struct TextAttr *a) { return OpenFont(a); }
LONG AvailFonts(STRPTR buf, LONG size, LONG flags)
{
    struct TextFont *f[2] = { &aros_font, &aros_ui_font };
    LONG need = sizeof(struct AvailFontsHeader) + 2 + 2 * sizeof(struct AvailFonts);
    struct AvailFontsHeader *h = (struct AvailFontsHeader *)buf;
    struct AvailFonts *a = (struct AvailFonts *)&h[1];
    int i;
    if (size < need) return need - size;
    h->afh_NumEntries = 2;
    for (i = 0; i < 2; i++) { struct TextAttr t = { f[i]->tf_Message.mn_Node.ln_Name, f[i]->tf_YSize, 0, f[i]->tf_Flags }; memcpy(&a[i].af_Attr, &t, sizeof t); a[i].af_Type = AFF_MEMORY; }
    return 0;
}
