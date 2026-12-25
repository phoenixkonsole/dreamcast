// Drawing of the map with the PowerVR2.
#pragma once
#include "moh_map.h"

struct DrawStats { int surfaces, models, vertices, dropped; };
bool drawInit(const Map &map, const char *textureFile);
void drawFrame(const Map &map, Vec eye, float yaw, float pitch);
extern DrawStats drawStats;
