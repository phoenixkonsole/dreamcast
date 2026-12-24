/* The calls of graphics that QRX OS One for Dreamcast has. */
#ifndef PROTO_GRAPHICS_H
#define PROTO_GRAPHICS_H
#include <exec/types.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <graphics/view.h>
#include <graphics/gfxmacros.h>
#include <graphics/modeid.h>
#include <graphics/scale.h>
#include <graphics/regions.h>
#include <graphics/displayinfo.h>
#include <graphics/rpattr.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef __NOLIBBASE__
extern struct GfxBase *GfxBase;
#endif
void InitRastPort(struct RastPort *rp);
struct RastPort *CreateRastPort(void);
struct RastPort *CloneRastPort(struct RastPort *rp);
void FreeRastPort(struct RastPort *rp);
void SetAPen(struct RastPort *rp, ULONG pen);
void SetBPen(struct RastPort *rp, ULONG pen);
void SetDrMd(struct RastPort *rp, ULONG mode);
void SetABPenDrMd(struct RastPort *rp, ULONG a, ULONG b, ULONG mode);
ULONG GetAPen(struct RastPort *rp);
ULONG GetBPen(struct RastPort *rp);
ULONG GetDrMd(struct RastPort *rp);
void SetRast(struct RastPort *rp, ULONG pen);
void EraseRect(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1);
void Move(struct RastPort *rp, WORD x, WORD y);
void Draw(struct RastPort *rp, LONG x, LONG y);
void PolyDraw(struct RastPort *rp, LONG n, WORD *xy);
ULONG WritePixel(struct RastPort *rp, LONG x, LONG y);
LONG ReadPixel(struct RastPort *rp, LONG x, LONG y);
void RectFill(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1);
void DrawEllipse(struct RastPort *rp, LONG cx, LONG cy, LONG a, LONG b);
void InitArea(struct AreaInfo *a, APTR buf, WORD n);
struct TmpRas *InitTmpRas(struct TmpRas *t, void *buf, ULONG size);
LONG AreaMove(struct RastPort *rp, WORD x, WORD y);
ULONG AreaDraw(struct RastPort *rp, WORD x, WORD y);
LONG AreaEllipse(struct RastPort *rp, LONG cx, LONG cy, LONG a, LONG b);
LONG AreaEnd(struct RastPort *rp);
void Text(struct RastPort *rp, CONST_STRPTR s, ULONG n);
WORD TextLength(struct RastPort *rp, CONST_STRPTR s, ULONG n);
struct TextFont *OpenFont(struct TextAttr *a);
void CloseFont(struct TextFont *f);
void SetFont(struct RastPort *rp, struct TextFont *f);
ULONG SetSoftStyle(struct RastPort *rp, ULONG style, ULONG enable);
void ScrollRaster(struct RastPort *rp, LONG dx, LONG dy, LONG x0, LONG y0, LONG x1, LONG y1);
struct BitMap *AllocBitMap(ULONG w, ULONG h, ULONG depth, ULONG flags, struct BitMap *friend_bitmap);
void FreeBitMap(struct BitMap *bm);
IPTR GetBitMapAttr(struct BitMap *bm, ULONG attr);
LONG BltBitMap(const struct BitMap *s, WORD sx, WORD sy, struct BitMap *d, WORD dx, WORD dy, WORD w, WORD h, ULONG minterm, ULONG mask, PLANEPTR tmp);
void BltBitMapRastPort(struct BitMap *s, LONG sx, LONG sy, struct RastPort *rp, LONG dx, LONG dy, LONG w, LONG h, ULONG minterm);
void ClipBlit(struct RastPort *s, LONG sx, LONG sy, struct RastPort *d, LONG dx, LONG dy, LONG w, LONG h, UBYTE minterm);
void WaitBlit(void);
void WaitTOF(void);
void SetRGB4(struct ViewPort *vp, ULONG n, ULONG r, ULONG g, ULONG b);
void SetRGB32(struct ViewPort *vp, ULONG n, ULONG r, ULONG g, ULONG b);
void LoadRGB4(struct ViewPort *vp, UWORD *c, LONG n);
void LoadRGB32(struct ViewPort *vp, const ULONG *t);
void GetRGB32(struct ColorMap *cm, ULONG first, ULONG n, ULONG *t);
LONG ObtainBestPenA(struct ColorMap *cm, ULONG r, ULONG g, ULONG b, struct TagItem *tags);
LONG ObtainBestPen(struct ColorMap *cm, ULONG r, ULONG g, ULONG b, ULONG t, ...);
ULONG ObtainPen(struct ColorMap *cm, ULONG n, ULONG r, ULONG g, ULONG b, ULONG flags);
void ReleasePen(struct ColorMap *cm, ULONG n);
ULONG GetVPModeID(struct ViewPort *vp);
void WriteChunkyPixels(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, UBYTE *p, LONG pitch);
LONG WritePixelArray8(struct RastPort *rp, ULONG x0, ULONG y0, ULONG x1, ULONG y1, UBYTE *p, struct RastPort *tmp);
void BltTemplate(const PLANEPTR src, WORD x, WORD mod, struct RastPort *rp, WORD dx, WORD dy, WORD w, WORD h);
void BltPattern(struct RastPort *rp, PLANEPTR mask, WORD x0, WORD y0, WORD x1, WORD y1, ULONG mod);
void BltMaskBitMapRastPort(struct BitMap *s, WORD sx, WORD sy, struct RastPort *rp, WORD dx, WORD dy, WORD w, WORD h, ULONG minterm, PLANEPTR mask);
void BitMapScale(struct BitScaleArgs *a);
UWORD ScalerDiv(UWORD f, UWORD n, UWORD d);
void InitBitMap(struct BitMap *bm, BYTE depth, UWORD w, UWORD h);
BOOL Flood(struct RastPort *rp, ULONG mode, LONG x, LONG y);
PLANEPTR AllocRaster(UWORD w, UWORD h);
void FreeRaster(PLANEPTR p, UWORD w, UWORD h);
WORD TextExtent(struct RastPort *rp, CONST_STRPTR s, ULONG n, struct TextExtent *te);
ULONG TextFit(struct RastPort *rp, CONST_STRPTR s, ULONG n, struct TextExtent *te, struct TextExtent *limit, LONG dir, ULONG w, ULONG h);
ULONG AskSoftStyle(struct RastPort *rp);
ULONG SetWriteMask(struct RastPort *rp, ULONG mask);
ULONG SetOutlinePen(struct RastPort *rp, ULONG pen);
ULONG GetOutlinePen(struct RastPort *rp);
void SetRPAttrsA(struct RastPort *rp, struct TagItem *tags);
void SetRPAttrs(struct RastPort *rp, Tag t, ...);
void GetRPAttrsA(struct RastPort *rp, struct TagItem *tags);
void GetRPAttrs(struct RastPort *rp, Tag t, ...);
void SetRGB32CM(struct ColorMap *cm, ULONG n, ULONG r, ULONG g, ULONG b);
void SetRGB4CM(struct ColorMap *cm, WORD n, UBYTE r, UBYTE g, UBYTE b);
ULONG GetRGB4(struct ColorMap *cm, LONG n);
ULONG FindColor(struct ColorMap *cm, ULONG r, ULONG g, ULONG b, ULONG max);
LONG ReadPixelLine8(struct RastPort *rp, LONG x, LONG y, ULONG w, UBYTE *p, struct RastPort *tmp);
LONG ReadPixelArray8(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, UBYTE *p, struct RastPort *tmp);
LONG WritePixelLine8(struct RastPort *rp, ULONG x, ULONG y, ULONG w, UBYTE *p, struct RastPort *tmp);
struct Region *NewRegion(void);
void DisposeRegion(struct Region *r);
void ClearRegion(struct Region *r);
BOOL OrRectRegion(struct Region *r, struct Rectangle *q);
void AndRectRegion(struct Region *r, struct Rectangle *q);
BOOL ClearRectRegion(struct Region *r, struct Rectangle *q);
BOOL XorRectRegion(struct Region *r, struct Rectangle *q);
BOOL OrRegionRegion(struct Region *a, struct Region *b);
BOOL AndRegionRegion(struct Region *a, struct Region *b);
DisplayInfoHandle FindDisplayInfo(ULONG id);
ULONG NextDisplayInfo(ULONG id);
ULONG GetDisplayInfoData(DisplayInfoHandle h, UBYTE *buf, ULONG size, ULONG tag, ULONG id);
ULONG ModeNotAvailable(ULONG id);
ULONG BestModeIDA(struct TagItem *tags);
#ifdef __cplusplus
}
#endif
#endif
