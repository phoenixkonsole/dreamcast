// Drawing with the PowerVR2.
#pragma once
#include "moh_map.h"

struct Camera { Vec eye; float yaw, pitch, roll, fov; };        // degrees, as in the engine: pitch down
struct DrawStats { int part[4]; unsigned waited, held; int surfaces, models, movers, figures, vertices, dropped; };
extern DrawStats drawStats;

// The start of the graphics chip clears the screen: "cleared" may paint it again.
bool drawInit(const Map &map, const char *textureFile, void (*cleared)());
// A frame: drawBegin, then everything that is to be seen in any order, then drawEnd.
void drawBegin(const Map &map, const Camera &camera);
// Which sides of the picture cut the box (bits), -1: it is outside. "sides": the ones to look at.
constexpr int kAllSides = 31;
int drawBoxSides(const int16_t *low, const int16_t *high, int sides);
bool drawBallInside(Vec at, float radius);
float drawSize(Vec at, float radius);            // of a ball on the screen, in points
void drawSurface(int number, int sides);
void drawPlaced(int number, bool (*seen)(int number, Vec at, float radius));
void drawMover(int number, const Vec axis[3], Vec origin);
// Figures: first where it stands, then its bones, then the parts of its meshes.
// "near": the weapon in the hands of the player, in front of everything.
// "coarse": from far away.
void drawFigure(const Vec axis[3], Vec origin, bool near, bool coarse);
int drawBones(int count);                       // number of the first one, -1: too many
void drawBone(int number, const float bone[4][3]);
// map: bone of the mesh -> bone of the figure; stays valid until drawEnd
void drawFigurePart(int surface, int material, int bones, const uint8_t *map, const float light[3]);
extern int drawMark;                     // -1, or a number for the lowest 8 lines: 20 bits, for tools/steady.py
void drawEnd(void (*layers)(const Vec camera[3], Vec eye), void (*handOver)());    // "layers" draws with the following:
// a small picture in the world, corners top left, top right, bottom left, bottom right
void drawSprite(const Sprite &s, const Vec corner[4], uint32_t argb, bool near, float closer);
// on the screen, 640 x 480; "turn" in degrees; "from".."to": part of the picture from the top, 0..1
void drawPicture(const Sprite &s, float x, float y, float w, float h, uint32_t argb, float turn = 0, float from = 0, float to = 1);
void drawPictureMirrored(const Sprite &s, float x, float y, float w, float h, uint32_t argb, bool right, bool down);
float drawText(const char *text, float x, float y, uint32_t argb, bool really = true);     // returns the width
