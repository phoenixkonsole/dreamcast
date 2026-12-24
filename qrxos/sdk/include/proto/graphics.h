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
#ifdef __cplusplus
}
#endif
#endif
