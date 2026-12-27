/* The race: what Speed Dreams' own race manager does, without its windows. The rest of the program sees only this.
   (c) 2026 Pascal Papara, GPL v3 */
#ifndef RACE_H
#define RACE_H
#include <tgf.h>
#include <track.h>
#include <car.h>
#include <raceman.h>

#define RACE_CARS 12

struct RacePad {            /* one player's hands, filled in before each race_run */
    float steer;            /* 1 left .. -1 right */
    float gas, brake;       /* 0..1 */
    bool handbrake, up, down;
};

struct RaceSetup {
    const char *track;      /* tracks/circuit/espie/espie.xml */
    int laps;
    int type;               /* RM_TYPE_PRACTICE or RM_TYPE_RACE */
    float skill;            /* of the drivers: 0 best .. 30 slow */
    int ncars, players;
    struct { int player; const char *car; int driver; } grid[RACE_CARS];   /* player 0..3, or -1 and driver = index in usr_sc.xml */
    bool autogear[4], helps[4];   /* gears, ABS and traction control */
    float damage, fuel;     /* factors, 0 is off */
};

struct RaceMsg { char text[64]; double until; bool big; };

bool race_init(const RaceSetup &s, void (*progress)(int, int) = nullptr);
void race_step();                      /* one step of race_dt */
void race_end();

extern double race_dt;                 /* 2 ms as in the original; up to 4 ms when there are many cars */
extern RacePad race_pad[4];
extern tRmInfo *ReInfo;
extern RaceMsg race_msg;
extern int race_startlight;            /* 2 ready, 1 set, 0 go */
tCarElt *race_player(int n);
#endif
