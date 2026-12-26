// What is solid, and the ways for the bots.
#pragma once
#include "ren_math.h"

enum { SOLID_BODY = 1, SOLID_SHOT = 2 };
struct Hit { float part; Vec at, normal; int owner; };      // owner: number of the building + 1, 0 for everything else

// "ignore": number of a building + 1 that is not in the way.
bool worldRay(Vec from, Vec to, int mask, Hit *hit = nullptr, int ignore = 0);

struct Body { Vec at, speed; bool ground; float height; };
void worldMove(Body &body, float seconds);                  // walks, falls, slides along walls

int placeOf(Vec at);                                        // number of the place or -1
Vec placeAt(int place);
int placeNext(int place, int goal);                         // the next one on the way to a building, -1 at the end
