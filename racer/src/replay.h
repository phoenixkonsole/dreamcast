// The race once more: writes down where the cars were and puts them there again.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#ifndef REPLAY_H
#define REPLAY_H
#include "sim.h"
#ifdef __cplusplus
extern "C" {
#endif

int replay_open(int cars,int most);             // most: bytes it may take; 0 = there is no room
void replay_close(void);
void replay_add(int ms,const int *braking);     // after each sim_run; braking: one number for each car
int replay_length(void);                        // ms
// Sets sim_car() to that time. passed: ms since the last picture, for wheels and smoke.
// sim_refresh() brings the cars of the race back.
void replay_jump(void);                         // before a time that does not follow: no smoke and marks from before
void replay_trail(int car,int at);               // smoke and marks of a car that is only shown, every 50 ms
void replay_show(int at,int passed,int *braking);
#ifdef __cplusplus
}
#endif
#endif
