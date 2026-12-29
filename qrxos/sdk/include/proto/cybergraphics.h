/* The calls of cybergraphics that QRX OS One for Dreamcast has. */
#ifndef PROTO_CYBERGRAPHICS_H
#define PROTO_CYBERGRAPHICS_H
#include <exec/types.h>
#include <graphics/rastport.h>
#include <cybergraphx/cybergraphics.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef __NOLIBBASE__
extern struct Library *CyberGfxBase;
#endif
LONG FillPixelArray(struct RastPort *rp, UWORD x, UWORD y, UWORD w, UWORD h, ULONG argb);
ULONG WriteRGBPixel(struct RastPort *rp, UWORD x, UWORD y, ULONG argb);
ULONG ReadRGBPixel(struct RastPort *rp, UWORD x, UWORD y);
ULONG WritePixelArray(APTR src, UWORD sx, UWORD sy, UWORD mod, struct RastPort *rp, UWORD x, UWORD y, UWORD w, UWORD h, UBYTE fmt);
ULONG ReadPixelArray(APTR dst, UWORD dx, UWORD dy, UWORD mod, struct RastPort *rp, UWORD x, UWORD y, UWORD w, UWORD h, UBYTE fmt);
LONG WriteLUTPixelArray(APTR src, UWORD sx, UWORD sy, UWORD mod, struct RastPort *rp, APTR clut, UWORD x, UWORD y, UWORD w, UWORD h, UBYTE fmt);
IPTR GetCyberMapAttr(struct BitMap *bm, ULONG attr);
BOOL IsCyberModeID(ULONG id);
IPTR GetCyberIDAttr(ULONG attr, ULONG id);
ULONG BestCModeIDTagList(struct TagItem *tags);
ULONG WritePixelArrayAlpha(APTR src, UWORD sx, UWORD sy, UWORD mod, struct RastPort *rp, UWORD x, UWORD y, UWORD w, UWORD h, ULONG alpha);
#ifdef __cplusplus
}
#endif
#endif
