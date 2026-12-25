// Drawing with the PowerVR2.
#pragma once
#include "moh_map.h"

struct Camera { Vec eye; float yaw, pitch, roll, fov; };        // degrees, as in the engine: pitch down
struct DrawStats { int surfaces, models, movers, vertices, dropped; };
extern DrawStats drawStats;

bool drawInit(const Map &map, const char *textureFile);
// A frame: drawBegin, then everything that is to be seen in any order, then drawEnd.
void drawBegin(const Map &map, const Camera &camera);
bool drawBoxInside(const int16_t *low, const int16_t *high);
bool drawBallInside(Vec at, float radius);
void drawSurface(int number);
void drawPlaced(int number);
void drawMover(int number, const Vec axis[3], Vec origin);
void drawEnd();
