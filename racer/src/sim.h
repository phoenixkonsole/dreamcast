// The way into the car physics of Racer 0.5 for the rest of the port.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#ifndef SIM_H
#define SIM_H
#include "data.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_CARS 6
#define SIM_WHEELS 4

typedef struct
{
  int steer;                            // -1000 left .. 1000 right
  int throttle,brakes,handbrake,clutch; // 0 .. 1000
  int up,down,starter,automatic;
} SimInput;

typedef struct
{
  float m[16];                          // columns left, up, ahead and place
  float vel[3];
  float wheel[SIM_WHEELS][3],spin[SIM_WHEELS],turn[SIM_WHEELS],turns[SIM_WHEELS];     // turns: how fast they spin, rad/s
  float ground[SIM_WHEELS];             // height below each wheel
  int surface[SIM_WHEELS],touches,marks,dust;           // bits of the wheels: on the ground, leave a mark, on loose ground
  float steer;                          // angle of the steering wheel
  float rpm,max_rpm,speed,skid;         // speed in m/s
  float lock;                           // the lowest slip of a wheel, -1 = it stands while the car moves
  float slip;                           // of the wheels that are driven, 0 = they roll
  int gear,stalled;                     // 0 neutral, 1 reverse, 2 first
  int shifts,scratches,starts,hits;     // go up each time
  int lap,line,lap_start,last_lap,best_lap;    // lap -1 before the start; times in ms
  int laps[32];
} SimCar;

int sim_open(const Pack *track,const char *dir);        // dir has racer.ini, debug.ini and data/cars
int sim_add(const char *name,const Pack *car);          // folder in data/cars; number of the car or -1
void sim_close(void);
void sim_place(int car,int where);
void sim_put(int car,const float from[3],const float to[3]);    // nose at from, tail towards to
void sim_input(int car,const SimInput *in);
void sim_run(int ms);
// How a car moves: place, how it lies (w x y z), speed and turning in the world. For cars that another console drives.
void sim_motion(int car,float *p,float *q,float *v,float *w);
void sim_follow(int car,const float *p,const float *q,const float *v,const float *w,float age,int ms);    // age: s since then
int sim_time(void);
const SimCar *sim_car(int car);
SimCar *sim_edit(int car);                              // for the replay; sim_refresh() undoes it
void sim_refresh(void);
int sim_part(int car,const char *what);                 // part of the car for body, steer, wheel0, brakes ...; -1 none
float sim_lock(int car);
float sim_number(int car,const char *path);             // from car.ini
int sim_text(int car,const char *path,char *out,int size);
float sim_height(float x,float y,float z,int *surface);
int sim_places(void);

// what the tyres leave behind
#define SKID_MARKS 768
#define PUFFS 48
typedef struct { float a[3],b[3]; float shade; } SkidMark;      // from here to there
typedef struct { float p[3],v[3],age,life; int kind; } Puff;    // kind 0 smoke, 1 dust
extern SkidMark sim_marks[SKID_MARKS];
extern int sim_mark_count;                              // in all; only the last ones are kept
extern Puff sim_puffs[PUFFS];
void sim_puff(const float *p,const float *v,int kind);
void sim_mark(const float *a,const float *b);
void sim_age(int ms);                                   // the smoke goes on

#ifdef __cplusplus
}
#endif
#endif
