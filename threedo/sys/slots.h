#ifndef SLOTS_H
#define SLOTS_H
#include <stdint.h>
#define SLOTS 3
extern struct slot { uint32_t raw, size; int game, pal; uint32_t fields; char title[48]; } slot[SLOTS];     /* raw 0: empty; the rest are the caller's */
int slot_save(int i);                                    /* -1: no memory left; what was in it is gone then */
int slot_load(int i);                                    /* -1: no memory for it; less: the machine is undefined */
void slot_free(int i);
#endif
