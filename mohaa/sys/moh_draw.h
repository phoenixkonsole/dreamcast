// Drawing with the PowerVR2.
#pragma once
#include "moh_map.h"

struct Camera { Vec eye; float yaw, pitch, roll, fov; };        // degrees, as in the engine: pitch down
struct DrawStats { int surfaces, models, movers, figures, vertices, dropped; };
extern DrawStats drawStats;

// The start of the graphics chip clears the screen: "cleared" may paint it again.
bool drawInit(const Map &map, const char *textureFile, void (*cleared)());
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
void drawEnd(void (*layers)(const Vec camera[3], Vec eye));    // "layers" draws with the following:
// a small picture in the world, corners top left, top right, bottom left, bottom right
void drawSprite(const Sprite &s, const Vec corner[4], uint32_t argb, bool near, float closer);
// on the screen, 640 x 480; "turn" in degrees; "from".."to": part of the picture from the top, 0..1
void drawPicture(const Sprite &s, float x, float y, float w, float h, uint32_t argb, float turn = 0, float from = 0, float to = 1);
void drawPictureMirrored(const Sprite &s, float x, float y, float w, float h, uint32_t argb, bool right, bool down);
float drawText(const char *text, float x, float y, uint32_t argb, bool really = true);     // returns the width
