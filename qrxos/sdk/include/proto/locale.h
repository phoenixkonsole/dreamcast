/* locale.library: always the built-in strings */
#ifndef PROTO_LOCALE_H
#define PROTO_LOCALE_H
#include <exec/types.h>
#include <libraries/locale.h>
#include <utility/tagitem.h>
#ifdef __cplusplus
extern "C" {
#endif
struct Catalog *OpenCatalogA(const struct Locale *l, CONST_STRPTR name, const struct TagItem *tags);
struct Catalog *OpenCatalog(const struct Locale *l, CONST_STRPTR name, Tag tag, ...);
void CloseCatalog(struct Catalog *c);
CONST_STRPTR GetCatalogStr(const struct Catalog *c, ULONG n, CONST_STRPTR s);
ULONG ConvToUpper(const struct Locale *l, ULONG c);
ULONG ConvToLower(const struct Locale *l, ULONG c);
ULONG IsPrint(const struct Locale *l, ULONG c);
ULONG IsUpper(const struct Locale *l, ULONG c);
ULONG IsLower(const struct Locale *l, ULONG c);
ULONG IsAlpha(const struct Locale *l, ULONG c);
ULONG IsDigit(const struct Locale *l, ULONG c);
ULONG IsSpace(const struct Locale *l, ULONG c);
LONG StrnCmp(const struct Locale *l, CONST_STRPTR a, CONST_STRPTR b, LONG n, ULONG type);
struct Locale *OpenLocale(CONST_STRPTR name);
void CloseLocale(struct Locale *l);
#ifdef __cplusplus
}
#endif
#endif
