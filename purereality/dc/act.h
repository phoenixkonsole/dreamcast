/* (c) 2026 Pascal Papara, GPL v3 */
#ifndef ACT_H
#define ACT_H
#include "view.h"
/* t: 0 begins, 1 is over. ready: 1 stands as for a fight. clock: seconds, for what goes on. number: of the strike, left and right take turns */
void act_pose(Pose *p, const char *act, float t, float ready, float clock, int number);
#endif
