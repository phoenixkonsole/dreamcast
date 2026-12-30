/* Boreout DC: the missions and what is kept on the memory card. Knows nothing of the console. GPL v3 */
#ifndef BD_MISSION_H
#define BD_MISSION_H
#include "game.h"
#define NMISSION 15
#define NBEST 32
enum { G_PLACE, G_TIME, G_CLOSE, G_CLEAN, NGOAL };
typedef struct { int goal, road, car, laps; float want; char text[48]; } Mission;    /* want: place, seconds a lap, passes, wrecks */
typedef struct { char magic[4]; uint32_t disc, done; float best[NBEST]; uint8_t music, effects, view, set; uint32_t money; float score; } Save;
typedef struct { int wrecks, close; } Tally;
void mission_get(int i, int roads, int cars, Mission *m);                            /* text without the seconds of a lap */
void mission_par(const Mission *m, Mission *out);                                    /* once the road is there: how long its lap may take */
int  mission_won(const Mission *m, const Tally *t);                                  /* after the finish */
int  mission_open(const Save *s, int i);                                             /* the first three, and two beyond those that are done */
void save_fit(Save *s, int roads, int cars);                                         /* a card of another disc or a damaged one starts anew */
#endif
