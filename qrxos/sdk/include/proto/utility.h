/* The calls of utility that QRX OS One for Dreamcast has. */
#ifndef PROTO_UTILITY_H
#define PROTO_UTILITY_H
#include <exec/types.h>
#include <utility/tagitem.h>
#include <utility/hooks.h>
#include <utility/date.h>
#include <utility/utility.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef __NOLIBBASE__
extern struct UtilityBase *UtilityBase;
#endif
struct TagItem *FindTagItem(Tag t, const struct TagItem *l);
IPTR GetTagData(Tag t, IPTR def, const struct TagItem *l);
struct TagItem *NextTagItem(struct TagItem **l);
BOOL TagInArray(Tag t, const Tag *a);
struct TagItem *CloneTagItems(const struct TagItem *l);
void FreeTagItems(struct TagItem *l);
LONG Stricmp(CONST_STRPTR a, CONST_STRPTR b);
LONG Strnicmp(CONST_STRPTR a, CONST_STRPTR b, LONG n);
UBYTE ToUpper(ULONG c);
UBYTE ToLower(ULONG c);
IPTR CallHookPkt(struct Hook *h, APTR obj, APTR msg);
void Amiga2Date(ULONG secs, struct ClockData *d);
ULONG Date2Amiga(const struct ClockData *d);
LONG SMult32(LONG a, LONG b);
ULONG UMult32(ULONG a, ULONG b);
#ifdef __cplusplus
}
#endif
#endif
