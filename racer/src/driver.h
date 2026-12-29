// The computer as a driver, and who is ahead of whom.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#ifndef DRIVER_H
#define DRIVER_H
#include "sim.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct
{
  int node;                             // of the path, the last one that was passed
  float at,side;                        // way since the start of the path; metres left of the ideal line
  float aim;                            // where the driver wants to be, metres left of that line
  float skill;                          // 1 = as fast as the path says
  int stuck,back,wrong,off;                 // ms
  float total;                          // way since the start of the race
  float ahead;                          // last at
} Driver;
void driver_open(const Pack *track);
void driver_reset(Driver *d,int car,float skill);
void driver_watch(Driver *d,int car,int ms);            // has to be called for people as well
void driver_think(Driver *d,int car,int cars,Driver *all,int ms,SimInput *in);
void driver_rescue(Driver *d,int car);                  // back on the road
int driver_has_path(void);
float driver_length(void);
#ifdef __cplusplus
}
#endif
#endif
