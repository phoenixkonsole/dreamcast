/* Engines, tyres, crashes on the AICA. (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#include "race.h"
int sound_init(void);                                   /* after tc_mount of COMMON.BIN */
void sound_car(int slot, const char *file);             /* the engine of this car */
void sound_no_cars(void);
void sound_race(const tCarElt *const *who, int players, const float (*cam)[3], int volume);      /* each picture; players 0: silence */
void sound_beep(int kind, int volume);                  /* 0: menu, 1: chosen, 2: go */
