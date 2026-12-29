/* The calls of diskfont that QRX OS One for Dreamcast has: the system's own fonts. */
#ifndef PROTO_DISKFONT_H
#define PROTO_DISKFONT_H
#include <exec/types.h>
#include <diskfont/diskfont.h>
#ifdef __cplusplus
extern "C" {
#endif
extern struct Library *DiskfontBase;
struct TextFont *OpenDiskFont(struct TextAttr *a);
LONG AvailFonts(STRPTR buf, LONG size, LONG flags);
#ifdef __cplusplus
}
#endif
#endif
