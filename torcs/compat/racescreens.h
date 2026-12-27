#ifndef TC_RACESCREENS_H
#define TC_RACESCREENS_H
#include <raceman.h>
static inline void RmLoadingScreenSetText(const char *) {}
/* the menu in the pits is part of sys/tc_race.cpp */
void RmPitMenuStart(tCarElt *car, tRmInfo *info, void *userdata, void (*callback)(void *));
#endif
