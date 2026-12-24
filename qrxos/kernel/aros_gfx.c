/* graphics.library and cybergraphics.library on RGB565 pictures. A BitMap made here has the
 * QBitmap in Planes[0] and its window, if any, in Planes[1]. */
#include "aros_int.h"
#include <graphics/gfxbase.h>
#include <cybergraphx/cybergraphics.h>

static struct GfxBase gfxbase;
struct GfxBase *GfxBase = &gfxbase;
struct TextFont aros_font, aros_ui_font;
uint32_t aros_pal[256];
static UBYTE pen_used[256];

void aros_bind_bm(struct BitMap *b, QBitmap *q, QWin *w)
{ b->BytesPerRow = q->pitch * 2; b->Rows = q->h; b->Depth = 16; b->Flags = 0; b->pad = 0x5158; b->Planes[0] = (PLANEPTR)q; b->Planes[1] = (PLANEPTR)w; }
QBitmap *aros_bm(struct RastPort *rp, QWin **w)
{
    struct BitMap *b = rp->BitMap;
    if (!b || b->pad != 0x5158) return NULL;
    if (w) *w = (QWin *)b->Planes[1];
    return (QBitmap *)b->Planes[0];
}
/* on a full screen the picture may be a part of the window, see aros_intui.c */
static void dmg(QWin *w, int x, int y, int cw, int ch) { if (w) { if (w->flags & QWF_FULLSCREEN) qwin_damage(w, 0, 0, w->bm.w, w->bm.h); else qwin_damage(w, x, y, cw, ch); } }
static uint16_t apen(struct RastPort *rp) { return PEN565(rp->DrawMode & INVERSVID ? rp->BgPen : rp->FgPen); }

/* ------------------------------------------------------------------ rastports */
void InitRastPort(struct RastPort *rp) { memset(rp, 0, sizeof *rp); rp->Mask = 0xFF; rp->FgPen = -1; rp->AOlPen = -1; rp->LinePtrn = 0xFFFF; rp->DrawMode = JAM2; rp->PenWidth = rp->PenHeight = 1; SetFont(rp, &aros_font); }
struct RastPort *CreateRastPort(void) { struct RastPort *r = AllocVec(sizeof *r, 0); if (r) InitRastPort(r); return r; }
struct RastPort *CloneRastPort(struct RastPort *s) { struct RastPort *r = AllocVec(sizeof *r, 0); if (r) *r = *s; return r; }
void FreeRastPort(struct RastPort *r) { FreeVec(r); }
void SetAPen(struct RastPort *rp, ULONG p) { rp->FgPen = p; }
void SetBPen(struct RastPort *rp, ULONG p) { rp->BgPen = p; }
void SetDrMd(struct RastPort *rp, ULONG m) { rp->DrawMode = m; }
void SetABPenDrMd(struct RastPort *rp, ULONG a, ULONG b, ULONG m) { rp->FgPen = a; rp->BgPen = b; rp->DrawMode = m; }
ULONG GetAPen(struct RastPort *rp) { return (UBYTE)rp->FgPen; }
ULONG GetBPen(struct RastPort *rp) { return (UBYTE)rp->BgPen; }
ULONG GetDrMd(struct RastPort *rp) { return rp->DrawMode; }
/* windows: drawing over the frame is kept away for all but the bottom and right edges, as on AROS
 * programs know their borders */
static void rect(struct RastPort *rp, int x, int y, int w, int h, int xor, uint16_t c)
{
    QWin *win;
    QBitmap *b = aros_bm(rp, &win);
    if (!b || w <= 0 || h <= 0) return;
    if (!xor) qdraw_fill(b, x, y, w, h, c);
    else {
        int i, j;
        for (j = y < 0 ? 0 : y; j < y + h && j < b->h; j++) for (i = x < 0 ? 0 : x; i < x + w && i < b->w; i++) b->pix[j * b->pitch + i] ^= 0xFFFF;
    }
    dmg(win, x, y, w, h);
}
void SetRast(struct RastPort *rp, ULONG p) { QBitmap *b = aros_bm(rp, NULL); if (b) rect(rp, 0, 0, b->w, b->h, 0, PEN565(p)); }
void EraseRect(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1) { rect(rp, x0, y0, x1 - x0 + 1, y1 - y0 + 1, 0, PEN565(0)); }
void RectFill(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1)
{
    if (rp->AreaPtrn && rp->AreaPtSz >= 0) {            /* a 16 pixel wide pattern of two colours */
        QWin *win;
        QBitmap *b = aros_bm(rp, &win);
        int x, y;
        if (!b) return;
        for (y = y0 < 0 ? 0 : y0; y <= y1 && y < b->h; y++) {
            UWORD p = rp->AreaPtrn[y & ((1 << rp->AreaPtSz) - 1)];
            for (x = x0 < 0 ? 0 : x0; x <= x1 && x < b->w; x++) {
                if (p & (0x8000 >> (x & 15))) b->pix[y * b->pitch + x] = PEN565(rp->FgPen);
                else if (rp->DrawMode & JAM2) b->pix[y * b->pitch + x] = PEN565(rp->BgPen);
            }
        }
        dmg(win, x0, y0, x1 - x0 + 1, y1 - y0 + 1);
        return;
    }
    rect(rp, x0, y0, x1 - x0 + 1, y1 - y0 + 1, rp->DrawMode & COMPLEMENT, apen(rp));
}
void Move(struct RastPort *rp, WORD x, WORD y) { rp->cp_x = x; rp->cp_y = y; rp->linpatcnt = 15; }
void Draw(struct RastPort *rp, LONG x, LONG y)
{
    QWin *w;
    QBitmap *b = aros_bm(rp, &w);
    int x0 = rp->cp_x, y0 = rp->cp_y;
    rp->cp_x = x; rp->cp_y = y;
    if (!b) return;
    if (rp->LinePtrn == 0xFFFF && !(rp->DrawMode & COMPLEMENT)) qdraw_line(b, x0, y0, x, y, apen(rp));
    else {
        int dx = abs(x - x0), dy = abs(y - y0), ix = x > x0 ? 1 : -1, iy = y > y0 ? 1 : -1, e = dx - dy, cx = x0, cy = y0, n = 0;
        for (;; n++) {
            int e2 = 2 * e, on = rp->LinePtrn & (0x8000 >> (n & 15));
            if ((unsigned)cx < (unsigned)b->w && (unsigned)cy < (unsigned)b->h) {
                uint16_t *p = &b->pix[cy * b->pitch + cx];
                if (rp->DrawMode & COMPLEMENT) { if (on) *p ^= 0xFFFF; } else if (on) *p = apen(rp); else if (rp->DrawMode & JAM2) *p = PEN565(rp->BgPen);
            }
            if (cx == x && cy == y) break;
            if (e2 > -dy) { e -= dy; cx += ix; }
            if (e2 < dx) { e += dx; cy += iy; }
        }
    }
    dmg(w, x0 < x ? x0 : x, y0 < y ? y0 : y, abs(x - x0) + 1, abs(y - y0) + 1);
}
void PolyDraw(struct RastPort *rp, LONG n, WORD *xy) { for (; n > 0; n--, xy += 2) Draw(rp, xy[0], xy[1]); }
ULONG WritePixel(struct RastPort *rp, LONG x, LONG y)
{
    QWin *w;
    QBitmap *b = aros_bm(rp, &w);
    if (!b || (unsigned)x >= (unsigned)b->w || (unsigned)y >= (unsigned)b->h) return -1;
    if (rp->DrawMode & COMPLEMENT) b->pix[y * b->pitch + x] ^= 0xFFFF; else b->pix[y * b->pitch + x] = apen(rp);
    dmg(w, x, y, 1, 1);
    return 0;
}
static uint32_t rgb(uint16_t c) { return ((c >> 8) & 0xF8) << 16 | ((c >> 3) & 0xFC) << 8 | ((c << 3) & 0xF8); }
int aros_nearest(uint32_t c)
{
    int i, best = 0, bd = 1 << 30;
    for (i = 0; i < 256; i++) {
        int r = (aros_pal[i] >> 16 & 255) - (c >> 16 & 255), g = (aros_pal[i] >> 8 & 255) - (c >> 8 & 255), b = (aros_pal[i] & 255) - (c & 255), d = r * r + g * g + b * b;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}
LONG ReadPixel(struct RastPort *rp, LONG x, LONG y)
{
    QBitmap *b = aros_bm(rp, NULL);
    int i;
    uint16_t c;
    if (!b || (unsigned)x >= (unsigned)b->w || (unsigned)y >= (unsigned)b->h) return -1;
    c = b->pix[y * b->pitch + x];
    for (i = 0; i < 256; i++) if (PEN565(i) == c) return i;
    return aros_nearest(rgb(c));
}
static int isq(int v) { int r = 0, k = 1 << 14; for (; k; k >>= 1) if ((r + k) * (r + k) <= v) r += k; return r; }
void DrawEllipse(struct RastPort *rp, LONG cx, LONG cy, LONG a, LONG b)
{
    int x, y, lx = 0;
    if (a < 1 || b < 1) return;
    for (y = b; y >= 0; y--) {
        x = a * isq((b * b - y * y) * 16) / (4 * b);
        for (; lx <= x; lx++) { WritePixel(rp, cx + lx, cy - y); WritePixel(rp, cx - lx, cy - y); WritePixel(rp, cx + lx, cy + y); WritePixel(rp, cx - lx, cy + y); }
        lx = x;
    }
}
/* ------------------------------------------------------------------ filled areas */
void InitArea(struct AreaInfo *a, APTR buf, WORD n) { memset(a, 0, sizeof *a); a->VctrTbl = a->VctrPtr = buf; a->FlagTbl = a->FlagPtr = (BYTE *)buf + n * 4; a->MaxCount = n; }
struct TmpRas *InitTmpRas(struct TmpRas *t, void *b, ULONG n) { t->RasPtr = b; t->Size = n; return t; }
static LONG area(struct RastPort *rp, int x, int y, int first)
{
    struct AreaInfo *a = rp->AreaInfo;
    if (!a || a->Count >= a->MaxCount) return -1;
    a->VctrPtr[0] = x; a->VctrPtr[1] = y; a->VctrPtr += 2; *a->FlagPtr++ = first; a->Count++;
    return 0;
}
LONG AreaMove(struct RastPort *rp, WORD x, WORD y) { return area(rp, x, y, 1); }
ULONG AreaDraw(struct RastPort *rp, WORD x, WORD y) { return area(rp, x, y, 0); }
LONG AreaEllipse(struct RastPort *rp, LONG cx, LONG cy, LONG a, LONG b)
{
    int y;
    for (y = -b; y <= b; y++) { int x = b ? a * isq((b * b - y * y) * 16) / (4 * b) : a; rect(rp, cx - x, cy + y, 2 * x + 1, 1, rp->DrawMode & COMPLEMENT, apen(rp)); }
    return 0;
}
LONG AreaEnd(struct RastPort *rp)
{
    struct AreaInfo *a = rp->AreaInfo;
    WORD *v;
    int n, y, y0 = 32767, y1 = -32768, i, s;
    if (!a) return -1;
    n = a->Count; v = a->VctrTbl;
    for (i = 0; i < n; i++) { if (v[2 * i + 1] < y0) y0 = v[2 * i + 1]; if (v[2 * i + 1] > y1) y1 = v[2 * i + 1]; }
    for (y = y0; y <= y1 && n > 2; y++) {
        int xs[32], k = 0, j;
        for (s = 0; s < n; ) {                          /* each closed figure */
            int e = s + 1;
            while (e < n && !a->FlagTbl[e]) e++;
            for (i = s; i < e; i++) {
                int j2 = i + 1 < e ? i + 1 : s, ya = v[2 * i + 1], yb = v[2 * j2 + 1], xa = v[2 * i], xb = v[2 * j2];
                if (ya == yb) { if (ya == y) rect(rp, xa < xb ? xa : xb, y, abs(xa - xb) + 1, 1, 0, apen(rp)); continue; }
                if ((y >= ya && y < yb) || (y >= yb && y < ya)) if (k < 32) xs[k++] = xa + (xb - xa) * (y - ya) / (yb - ya);
            }
            s = e;
        }
        for (i = 1; i < k; i++) for (j = i; j && xs[j - 1] > xs[j]; j--) { int t = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = t; }
        for (i = 0; i + 1 < k; i += 2) rect(rp, xs[i], y, xs[i + 1] - xs[i] + 1, 1, rp->DrawMode & COMPLEMENT, apen(rp));
    }
    a->Count = 0; a->VctrPtr = a->VctrTbl; a->FlagPtr = a->FlagTbl;
    return 0;
}

/* ------------------------------------------------------------------ text */
static int fontno(struct RastPort *rp) { return rp->Font == &aros_ui_font ? rp->AlgoStyle & FSF_BOLD ? QFONT_BOLD : QFONT_UI : QFONT_MONO; }
void Text(struct RastPort *rp, CONST_STRPTR s, ULONG n)
{
    QWin *win;
    QBitmap *b = aros_bm(rp, &win);
    int f = fontno(rp), w = qdraw_textw(s, n, f), h = qdraw_fonth(f), y = rp->cp_y - qdraw_baseline(f), x = rp->cp_x;
    rp->cp_x += w;
    if (!b) return;
    if (rp->DrawMode & COMPLEMENT) { rect(rp, x, y, w, h, 1, 0); return; }
    if (rp->DrawMode & JAM2 || rp->DrawMode & INVERSVID) qdraw_fill(b, x, y, w, h, PEN565(rp->DrawMode & INVERSVID ? rp->FgPen : rp->BgPen));
    qdraw_text(b, x, y, s, n, f, PEN565(rp->DrawMode & INVERSVID ? rp->BgPen : rp->FgPen));
    if (rp->AlgoStyle & FSF_BOLD && f == QFONT_MONO) qdraw_text(b, x + 1, y, s, n, f, apen(rp));
    if (rp->AlgoStyle & FSF_UNDERLINED) qdraw_fill(b, x, rp->cp_y + 1, w, 1, apen(rp));
    dmg(win, x, y, w + 1, h);
}
WORD TextLength(struct RastPort *rp, CONST_STRPTR s, ULONG n) { return qdraw_textw(s, n, fontno(rp)); }
struct TextFont *OpenFont(struct TextAttr *a) { return a && a->ta_Name && !Strnicmp(a->ta_Name, "topaz", 5) ? &aros_font : a && a->ta_Name && Strnicmp(a->ta_Name, "courier", 7) ? &aros_ui_font : &aros_font; }
void CloseFont(struct TextFont *f) { }
void SetFont(struct RastPort *rp, struct TextFont *f)
{
    if (!f) return;
    rp->Font = f; rp->TxHeight = f->tf_YSize; rp->TxWidth = f->tf_XSize; rp->TxBaseline = f->tf_Baseline;
}
ULONG SetSoftStyle(struct RastPort *rp, ULONG st, ULONG en) { rp->AlgoStyle = (rp->AlgoStyle & ~en) | (st & en); return rp->AlgoStyle; }

/* ------------------------------------------------------------------ copies */
static void copy(QBitmap *s, int sx, int sy, QBitmap *d, int dx, int dy, int w, int h, int mt)
{
    int i, up;
    uint16_t no = PEN565(0);
    if (!s || !d) return;
    if (sx < 0) { dx -= sx; w += sx; sx = 0; }
    if (sy < 0) { dy -= sy; h += sy; sy = 0; }
    if (dx < 0) { sx -= dx; w += dx; dx = 0; }
    if (dy < 0) { sy -= dy; h += dy; dy = 0; }
    if (sx + w > s->w) w = s->w - sx;
    if (sy + h > s->h) h = s->h - sy;
    if (dx + w > d->w) w = d->w - dx;
    if (dy + h > d->h) h = d->h - dy;
    if (w <= 0 || h <= 0) return;
    up = s->pix == d->pix && dy > sy;
    for (i = 0; i < h; i++) {
        int k = up ? h - 1 - i : i, x;
        uint16_t *q = d->pix + (dy + k) * d->pitch + dx, *p = s->pix + (sy + k) * s->pitch + sx;
        if ((mt & 0xF0) == 0xC0) memmove(q, p, w * 2);
        else if ((mt & 0xF0) == 0x50) for (x = 0; x < w; x++) q[x] = ~q[x];
        else if ((mt & 0xF0) == 0x60) for (x = 0; x < w; x++) q[x] ^= p[x];
        else if ((mt & 0xF0) == 0x30) for (x = 0; x < w; x++) q[x] = ~p[x];
        else for (x = 0; x < w; x++) {                  /* pen 0 counts as no bit set, as with planes */
            int a = p[x] != no, b = q[x] != no, on = mt >> (a * 2 + b + 4) & 1;
            q[x] = !on ? no : a ? p[x] : b ? q[x] : PEN565(1);
        }
    }
}
void ClipBlit(struct RastPort *s, LONG sx, LONG sy, struct RastPort *d, LONG dx, LONG dy, LONG w, LONG h, UBYTE mt)
{ QWin *win = NULL; QBitmap *a = aros_bm(s, NULL), *b = aros_bm(d, &win); copy(a, sx, sy, b, dx, dy, w, h, mt); dmg(win, dx, dy, w, h); }
static QBitmap *qb(const struct BitMap *b) { return b && b->pad == 0x5158 ? (QBitmap *)b->Planes[0] : NULL; }
/* a BitMap of planes, as programs build them by hand */
static void planar(const struct BitMap *s, int sx, int sy, QBitmap *d, int dx, int dy, int w, int h)
{
    int x, y, p;
    for (y = 0; y < h && sy + y < s->Rows; y++) for (x = 0; x < w; x++) {
        int c = 0, X = sx + x;
        if ((unsigned)(dx + x) >= (unsigned)d->w || (unsigned)(dy + y) >= (unsigned)d->h || X / 8 >= s->BytesPerRow) continue;
        for (p = 0; p < s->Depth && p < 8; p++) if (s->Planes[p] && (s->Planes[p] == (PLANEPTR)-1 || (s->Planes[p][(sy + y) * s->BytesPerRow + X / 8] & (0x80 >> (X & 7))))) c |= 1 << p;
        d->pix[(dy + y) * d->pitch + dx + x] = PEN565(c);
    }
}
void BltBitMapRastPort(struct BitMap *s, LONG sx, LONG sy, struct RastPort *d, LONG dx, LONG dy, LONG w, LONG h, ULONG mt)
{
    QWin *win = NULL;
    QBitmap *b = aros_bm(d, &win);
    if (!b) return;
    if (qb(s)) copy(qb(s), sx, sy, b, dx, dy, w, h, mt); else planar(s, sx, sy, b, dx, dy, w, h);
    dmg(win, dx, dy, w, h);
}
LONG BltBitMap(const struct BitMap *s, WORD sx, WORD sy, struct BitMap *d, WORD dx, WORD dy, WORD w, WORD h, ULONG mt, ULONG mask, PLANEPTR t)
{
    if (!qb(d)) return 0;
    if (qb(s)) copy(qb(s), sx, sy, qb(d), dx, dy, w, h, mt); else planar(s, sx, sy, qb(d), dx, dy, w, h);
    dmg((QWin *)d->Planes[1], dx, dy, w, h);
    return d->Depth;
}
void ScrollRaster(struct RastPort *rp, LONG dx, LONG dy, LONG x0, LONG y0, LONG x1, LONG y1)
{
    QWin *win = NULL;
    QBitmap *b = aros_bm(rp, &win);
    int w = x1 - x0 + 1, h = y1 - y0 + 1, cw = w - abs(dx), ch = h - abs(dy);
    uint16_t bg = PEN565(rp->BgPen);
    if (!b) return;
    if (cw > 0 && ch > 0) copy(b, dx > 0 ? x0 + dx : x0, dy > 0 ? y0 + dy : y0, b, dx < 0 ? x0 - dx : x0, dy < 0 ? y0 - dy : y0, cw, ch, 0xC0);
    else { cw = ch = 0; dx = w; }
    if (dx) qdraw_fill(b, dx > 0 ? x0 + cw : x0, y0, abs(dx), h, bg);
    if (dy) qdraw_fill(b, x0, dy > 0 ? y0 + ch : y0, w, abs(dy), bg);
    dmg(win, x0, y0, w, h);
}
struct BitMap *AllocBitMap(ULONG w, ULONG h, ULONG depth, ULONG flags, struct BitMap *fr)
{
    int pitch = (w + 15) & ~15;
    struct BitMap *b = AllocVec(sizeof *b + sizeof(QBitmap) + pitch * h * 2 + 32, MEMF_CLEAR);
    QBitmap *q;
    if (!b) return NULL;
    q = (QBitmap *)(b + 1);
    q->w = w; q->h = h; q->pitch = pitch; q->pix = (uint16_t *)(((uintptr_t)(q + 1) + 31) & ~31);
    aros_bind_bm(b, q, NULL);
    return b;
}
void FreeBitMap(struct BitMap *b) { FreeVec(b); }
IPTR GetBitMapAttr(struct BitMap *b, ULONG a)
{
    QBitmap *q = qb(b);
    switch (a) { case BMA_HEIGHT: return b->Rows; case BMA_DEPTH: return b->Depth; case BMA_WIDTH: return q ? q->w : b->BytesPerRow * 8; case BMA_FLAGS: return q ? 0 : BMF_STANDARD; }
    return 0;
}
void WaitBlit(void) { }
void WaitTOF(void) { krn_vbl(); }

/* ------------------------------------------------------------------ colours */
static void setpen(ULONG n, uint32_t c) { if (n < 256) { aros_pal[n] = c; pen_used[n] = 1; } }
void SetRGB4(struct ViewPort *vp, ULONG n, ULONG r, ULONG g, ULONG b) { setpen(n, (r & 15) * 17 << 16 | (g & 15) * 17 << 8 | (b & 15) * 17); }
void SetRGB32(struct ViewPort *vp, ULONG n, ULONG r, ULONG g, ULONG b) { setpen(n, (r >> 24) << 16 | (g >> 24) << 8 | b >> 24); }
void LoadRGB4(struct ViewPort *vp, UWORD *c, LONG n) { int i; for (i = 0; i < n; i++) SetRGB4(vp, i, c[i] >> 8, c[i] >> 4, c[i]); }
void LoadRGB32(struct ViewPort *vp, const ULONG *t)
{
    while (*t) { int n = *t >> 16, f = *t & 0xFFFF; for (t++; n > 0; n--, f++, t += 3) SetRGB32(vp, f, t[0], t[1], t[2]); }
}
void GetRGB32(struct ColorMap *cm, ULONG f, ULONG n, ULONG *t)
{ for (; n > 0; n--, f++) { uint32_t c = aros_pal[f & 255]; *t++ = (c >> 16 & 255) * 0x01010101u; *t++ = (c >> 8 & 255) * 0x01010101u; *t++ = (c & 255) * 0x01010101u; } }
LONG ObtainBestPenA(struct ColorMap *cm, ULONG r, ULONG g, ULONG b, struct TagItem *tags)
{
    uint32_t c = (r >> 24) << 16 | (g >> 24) << 8 | b >> 24;
    int i;
    for (i = 0; i < 256; i++) if (pen_used[i] && aros_pal[i] == c) return i;
    for (i = 255; i > 7; i--) if (!pen_used[i]) { setpen(i, c); return i; }
    return aros_nearest(c);
}
LONG ObtainBestPen(struct ColorMap *cm, ULONG r, ULONG g, ULONG b, ULONG t, ...) { return ObtainBestPenA(cm, r, g, b, NULL); }
ULONG ObtainPen(struct ColorMap *cm, ULONG n, ULONG r, ULONG g, ULONG b, ULONG f)
{
    if (n == (ULONG)-1) { for (n = 255; n > 7 && pen_used[n]; n--) ; if (n == 7) return -1; }
    else if (n > 255 || (pen_used[n] && n < 8)) return -1;
    if (f & PENF_NO_SETCOLOR) pen_used[n] = 1; else SetRGB32(NULL, n, r, g, b);
    return n;
}
void ReleasePen(struct ColorMap *cm, ULONG n) { if (n > 7 && n < 256) pen_used[n] = 0; }
ULONG GetVPModeID(struct ViewPort *vp) { return 0x29000; }

/* ------------------------------------------------------------------ pictures from memory */
void WriteChunkyPixels(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, UBYTE *p, LONG pitch)
{
    QWin *w;
    QBitmap *b = aros_bm(rp, &w);
    int x, y;
    if (!b) return;
    for (y = y0; y <= y1; y++, p += pitch) if ((unsigned)y < (unsigned)b->h) for (x = x0; x <= x1; x++) if ((unsigned)x < (unsigned)b->w) b->pix[y * b->pitch + x] = PEN565(p[x - x0]);
    dmg(w, x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}
LONG WritePixelArray8(struct RastPort *rp, ULONG x0, ULONG y0, ULONG x1, ULONG y1, UBYTE *p, struct RastPort *t) { WriteChunkyPixels(rp, x0, y0, x1, y1, p, (x1 - x0 + 16) & ~15); return (x1 - x0 + 1) * (y1 - y0 + 1); }
LONG FillPixelArray(struct RastPort *rp, UWORD x, UWORD y, UWORD w, UWORD h, ULONG c) { rect(rp, x, y, w, h, 0, QRX_HEX(c)); return w * h; }
ULONG WriteRGBPixel(struct RastPort *rp, UWORD x, UWORD y, ULONG c) { rect(rp, x, y, 1, 1, 0, QRX_HEX(c)); return 0; }
ULONG ReadRGBPixel(struct RastPort *rp, UWORD x, UWORD y) { QBitmap *b = aros_bm(rp, NULL); return !b || x >= b->w || y >= b->h ? (uint32_t)-1 : rgb(b->pix[y * b->pitch + x]); }
static int bpp(int f) { return f == RECTFMT_RGB || f == RECTFMT_BGR24 ? 3 : f == RECTFMT_LUT8 || f == RECTFMT_GREY8 ? 1 : f == RECTFMT_RGB16 ? 2 : 4; }
ULONG WritePixelArray(APTR src, UWORD sx, UWORD sy, UWORD mod, struct RastPort *rp, UWORD x, UWORD y, UWORD w, UWORD h, UBYTE f)
{
    QWin *win;
    QBitmap *b = aros_bm(rp, &win);
    int n = bpp(f), i, j;
    if (!b) return 0;
    for (j = 0; j < h && y + j < b->h; j++) {
        const UBYTE *s = (UBYTE *)src + (sy + j) * mod + sx * n;
        uint16_t *d = b->pix + (y + j) * b->pitch + x;
        for (i = 0; i < w && x + i < b->w; i++, s += n)
            switch (f) {
            case RECTFMT_RGB: d[i] = QRX_RGB(s[0], s[1], s[2]); break;
            case RECTFMT_RGBA: d[i] = QRX_RGB(s[0], s[1], s[2]); break;
            case RECTFMT_ARGB: d[i] = QRX_RGB(s[1], s[2], s[3]); break;
            case RECTFMT_GREY8: d[i] = QRX_RGB(s[0], s[0], s[0]); break;
            case RECTFMT_LUT8: d[i] = PEN565(s[0]); break;
            case RECTFMT_RAW: { uint32_t c = *(const uint32_t *)s; d[i] = QRX_HEX(c); break; }
            case RECTFMT_RGB16: d[i] = *(const uint16_t *)s; break;
            default: d[i] = QRX_RGB(s[2], s[1], s[0]);  /* BGRA32, BGR24 */
            }
    }
    dmg(win, x, y, w, h);
    return w * h;
}
ULONG ReadPixelArray(APTR dst, UWORD dx, UWORD dy, UWORD mod, struct RastPort *rp, UWORD x, UWORD y, UWORD w, UWORD h, UBYTE f)
{
    QBitmap *b = aros_bm(rp, NULL);
    int n = bpp(f), i, j;
    if (!b) return 0;
    for (j = 0; j < h && y + j < b->h; j++) {
        UBYTE *d = (UBYTE *)dst + (dy + j) * mod + dx * n;
        for (i = 0; i < w && x + i < b->w; i++, d += n) {
            uint32_t c = rgb(b->pix[(y + j) * b->pitch + x + i]);
            UBYTE r = c >> 16, g = c >> 8, bl = c;
            if (f == RECTFMT_ARGB) { d[0] = 255; d[1] = r; d[2] = g; d[3] = bl; }
            else if (f == RECTFMT_RGBA) { d[0] = r; d[1] = g; d[2] = bl; d[3] = 255; }
            else if (f == RECTFMT_RGB) { d[0] = r; d[1] = g; d[2] = bl; }
            else if (n == 4) { d[0] = bl; d[1] = g; d[2] = r; d[3] = 255; }
        }
    }
    return w * h;
}
LONG WriteLUTPixelArray(APTR src, UWORD sx, UWORD sy, UWORD mod, struct RastPort *rp, APTR lut, UWORD x, UWORD y, UWORD w, UWORD h, UBYTE f)
{
    QWin *win;
    QBitmap *b = aros_bm(rp, &win);
    const ULONG *t = lut;
    int i, j;
    if (!b) return 0;
    for (j = 0; j < h && y + j < b->h; j++) for (i = 0; i < w && x + i < b->w; i++) { ULONG c = t[((UBYTE *)src)[(sy + j) * mod + sx + i]]; b->pix[(y + j) * b->pitch + x + i] = QRX_HEX(c); }
    dmg(win, x, y, w, h);
    return w * h;
}
IPTR GetCyberMapAttr(struct BitMap *b, ULONG a)
{
    QBitmap *q = qb(b);
    if (!q) return a == CYBRMATTR_ISCYBERGFX ? 0 : (IPTR)-1;
    switch (a) {
    case CYBRMATTR_XMOD: return q->pitch * 2;
    case CYBRMATTR_BPPIX: return 2;
    case CYBRMATTR_DISPADR: return (IPTR)q->pix;
    case CYBRMATTR_PIXFMT: return PIXFMT_RGB16PC;
    case CYBRMATTR_WIDTH: return q->w;
    case CYBRMATTR_HEIGHT: return q->h;
    case CYBRMATTR_DEPTH: return 16;
    case CYBRMATTR_ISCYBERGFX: return TRUE;
    case CYBRMATTR_ISLINEARMEM: return TRUE;
    }
    return 0;
}
BOOL IsCyberModeID(ULONG id) { return TRUE; }

static void font(struct TextFont *f, const char *n, int q, int prop)
{
    f->tf_Message.mn_Node.ln_Type = NT_FONT; f->tf_Message.mn_Node.ln_Name = (char *)n;
    f->tf_YSize = qdraw_fonth(q); f->tf_Baseline = qdraw_baseline(q); f->tf_XSize = qdraw_textw("0", 1, q);
    f->tf_LoChar = 32; f->tf_HiChar = 255; f->tf_Flags = FPF_ROMFONT | (prop ? FPF_PROPORTIONAL : 0); f->tf_Accessors = 1;
}
void aros_gfx_init(void)
{
    static const uint32_t def[8] = { 0xAEB8C6, 0x0F172A, 0xFFFFFF, 0x3B82F6, 0x64748B, 0xCBD5E1, 0xF59E0B, 0xE2E8F0 };
    int i;
    for (i = 0; i < 256; i++) aros_pal[i] = i < 8 ? def[i] : (i >> 5) * 36 << 16 | (i >> 2 & 7) * 36 << 8 | (i & 3) * 85;
    for (i = 0; i < 8; i++) pen_used[i] = 1;
    font(&aros_font, "topaz.font", QFONT_MONO, 0);
    font(&aros_ui_font, "inter.font", QFONT_UI, 1);
    gfxbase.LibNode.lib_Node.ln_Name = "graphics.library"; gfxbase.LibNode.lib_Version = 45;
    gfxbase.DefaultFont = &aros_font;
    gfxbase.DisplayFlags = NTSC;
    gfxbase.NormalDisplayRows = 480; gfxbase.NormalDisplayColumns = 640;
    NEWLIST(&gfxbase.TextFonts);
}
