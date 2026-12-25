// Drawing with the PowerVR2.
#pragma once
#include "moh_map.h"

struct Camera { Vec eye; float yaw, pitch, roll, fov; };        // degrees, as in the engine: pitch down
struct DrawStats { int surfaces, models, movers, figures, vertices, dropped; };
extern DrawStats drawStats;

bool drawInit(const Map &map, const char *textureFile);
// A frame: drawBegin, then everything that is to be seen in any order, then drawEnd.
void drawBegin(const Map &map, const Camera &camera);
bool drawBoxInside(const int16_t *low, const int16_t *high);
bool drawBallInside(Vec at, float radius);
void drawSurface(int number);
void drawPlaced(int number);
void drawMover(int number, const Vec axis[3], Vec origin);
// Figures: first where it stands, then its bones, then the parts of its meshes.
// "near": the weapon in the hands of the player, in front of everything.
void drawFigure(const Vec axis[3], Vec origin, bool near);
int drawBones(int count);                       // number of the first one, -1: too many
void drawBone(int number, const float bone[4][3]);
// map: bone of the mesh -> bone of the figure; stays valid until drawEnd
void drawFigurePart(int surface, int material, int bones, const uint8_t *map, const float light[3]);
void drawEnd();
