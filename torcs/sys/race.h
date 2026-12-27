/* A race of TORCS without its menus and its display. (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#include <tgf.h>
#include <track.h>
#include <car.h>
#include <raceman.h>
#include <robot.h>
#include <robottools.h>

enum { MOST_CARS = 10, MOST_HUMANS = 2 };

/* what a player holds; up, down, limiter: pressed */
struct Pad { float steer, gas, brake; int shift_up, shift_down, limiter; };
struct Help { int manual, no_abs, no_tcs; };
struct Entry { int human;                       /* 0: a bot, 1..: this player */
               int bot;                         /* which of the ten of bt */
               char car[32]; };

extern tRmInfo tc;                              /* the race, as the parts of TORCS know it */
extern Pad pads[MOST_HUMANS];
extern Help helps[MOST_HUMANS];
extern char race_msg[64], race_big[48];         /* messages of the race, empty when they are old */
extern double sim_step;

int race_track(const char *file);               /* 0: done */
void race_no_track(void);
int race_begin(const Entry *e, int n, int laps, int type, int skill);
void race_run(double seconds);                  /* goes on for so long */
void race_end(void);
static inline int race_over(void) { return tc.s->_raceState == RM_RACE_ENDED; }
tCarElt *race_car(int human);                   /* of player 1.. */
