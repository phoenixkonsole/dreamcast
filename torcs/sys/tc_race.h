/* One race of TORCS without its PC menus. (c) 2026 Pascal Papara, GPL v2 or later like TORCS */
#ifndef TC_RACE_H
#define TC_RACE_H
#include <raceman.h>
#include <track.h>
#include <car.h>
#include <robot.h>

/* what libs/raceengineclient calls */
void ReSetRaceMsg(const char *msg);
void ReSetRaceBigMsg(const char *msg);
static inline void ReResScreenAddText(const char *) {}
static inline void ReUpdateQualifCurRes(tCarElt *) {}
static inline void ReSavePracticeLap(tCarElt *) {}
int ReInitCars(void);
void ReRaceCleanDrivers(void);
void ReOneStep(double dt);
void ReStop(void);
extern tRmInfo *ReInfo;

#define TC_MAXHUMAN 4
#define TC_MAXCARS 8

typedef struct {
    float steer, gas, brake;            /* steer: left is positive, as in TORCS */
    int up, down;                       /* gears, pressed since the last look */
    int limit;                          /* held: keep to the speed allowed in the pits */
} TcPad;
extern TcPad tc_pads[TC_MAXHUMAN];

typedef struct {
    int humans;
    char car[TC_MAXHUMAN][32];
    char name[TC_MAXHUMAN][32];
    int manual[TC_MAXHUMAN];            /* shifts by hand */
    int noaids[TC_MAXHUMAN];            /* no ABS, no traction control */
    int rivals;                         /* robots */
    struct { char module[16]; int index; } rival[TC_MAXCARS];
    char track[32], category[16];
    int laps, type;                     /* RM_TYPE_RACE or RM_TYPE_PRACTICE */
    int skill;                          /* 0 rookie: no penalties and less damage .. 3 pro */
    int ngrid, grid[TC_MAXCARS];        /* who starts where: robots are 0 .. rivals - 1, then the players. ngrid 0: in this order */
} TcSetup;
extern TcSetup tc_setup;
extern char tc_msg[64], tc_bigmsg[64];

int tc_race_start(void);                /* 0: ready to run */
extern void (*tc_loaded)(float);        /* called while tc_race_start works: 0 .. 1 */
void tc_race_step(float dt);            /* moves the race on by that much time */
void tc_race_end(void);
extern double tc_step;                  /* length of one step of the simulation */
extern int tc_steps;                    /* for measuring */

FILE *tc_open(const char *path);        /* a text of TORCS, by the name it has there */
FILE *tc_open_file(const char *path);   /* the same without dots; dc_files.c or pc_main.cpp */
void tc_os_init(void);
tCarElt *tc_human_car(int k);
void tc_auto(int k);                    /* moves the controller of player k */
#endif
