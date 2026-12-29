// What is solid, and the ways for the bots.
#pragma once
#include "ren_math.h"

enum { SOLID_BODY = 1, SOLID_SHOT = 2 };
struct Hit { float part; Vec at, normal; int owner; };      // owner: number of the building + 1, 0 for everything else

// "ignore": number of a building + 1 that is not in the way.
bool worldRay(Vec from, Vec to, int mask, Hit *hit = nullptr, int ignore = 0);

struct Body { Vec at, speed; bool ground; float height; };
void worldMove(Body &body, float seconds);                  // walks, falls, slides along walls

// A vehicle: discs along its middle against the walls, four points on the ground.
struct Hull {
    Vec at, up;                             // on the ground below the middle
    float yaw, speed, fall;
    float half, wide, middle, tall;         // half length, half width, middle of the length before "at", height
    bool ground;
    float bumped;                           // how much was in the way
};
// "free": does not touch walls (harvesters in their dock)
void worldDrive(Hull &hull, float turn, float seconds, bool free = false);
constexpr int kDiscs = 4;
int hullDiscs(const Hull &hull, Vec *discs);                // middles, the radius is hull.wide

enum { ON_FOOT, IN_VEHICLE };                               // nets
int placeOf(Vec at, int net = ON_FOOT);                     // number of the place or -1
Vec placeAt(int place, int net = ON_FOOT);
int placeNext(int place, int goal, int net = ON_FOOT);      // the next one on the way to a building, -1 at the end
