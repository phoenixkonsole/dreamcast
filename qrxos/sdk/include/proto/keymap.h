/* The calls of keymap that QRX OS One for Dreamcast has: the layout of the settings. */
#ifndef PROTO_KEYMAP_H
#define PROTO_KEYMAP_H
#include <exec/types.h>
#include <devices/inputevent.h>
#include <devices/keymap.h>
#ifdef __cplusplus
extern "C" {
#endif
extern struct Library *KeymapBase;
LONG MapRawKey(struct InputEvent *e, STRPTR buf, LONG size, struct KeyMap *map);
struct KeyMap *AskKeyMapDefault(void);
LONG MapANSI(CONST_STRPTR s, LONG n, STRPTR buf, LONG size, struct KeyMap *map);
#ifdef __cplusplus
}
#endif
#endif
