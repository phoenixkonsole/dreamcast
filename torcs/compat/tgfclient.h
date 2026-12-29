/* The race engine of TORCS wants the library of the PC menus; here is what is left of it. */
#ifndef TC_TGFCLIENT_H
#define TC_TGFCLIENT_H
#include <tgf.h>
extern void GfTime2Str(char *result, int resultSize, tdble sec, int sgn);
static inline void GfuiScreenActivate(void *) {}
#endif
