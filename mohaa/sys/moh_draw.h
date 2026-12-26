// Drawing with the PowerVR2.
#pragma once
#include "moh_map.h"

struct Camera { Vec eye; float yaw, pitch, roll, fov; };        // degrees, as in the engine: pitch down
struct DrawStats { int part[4]; unsigned waited, held; int surfaces, models, movers, figures, vertices, dropped, far; };
extern DrawStats drawStats;
// "EXTRA=-DMOH_COMPARE=1" switches one of these off and on again every 16 pictures and prints what a picture takes both ways:
// 1 hidden walls, 2 tiny surfaces, 4 coarse weapons in the hands, 8 fog by speed, 16 the same surfaces twice
#ifdef MOH_COMPARE
extern bool compareOff;
extern unsigned compareTime[4];         // world, entities, hands, handing over
uint64_t compareClock();
constexpr int kCompare = MOH_COMPARE;
#else
constexpr bool compareOff = false;
constexpr int kCompare = 0;
#endif
constexpr bool comparing(int what) { return (kCompare & what) != 0; }
#define DRAW_USES(what) (!comparing(what) || !compareOff)

// The start of the graphics chip clears the screen: "cleared" may paint it again.
bool drawInit(const Map &map, const char *textureFile, void (*cleared)(), int players);
// Several players share the screen: each has a rectangle of whole tiles (32 points),
// the chip cuts off what sticks out. 240 lines are no whole number of tiles, so
// the parts are 224 high and a band of 32 lines between them stays free.
struct Part2D { int x, y, w, h; };
constexpr int kBandTop = 224, kBandHigh = 32;
Part2D drawPart(int view, int views);
// A frame: drawStart, for every view drawBegin and then everything that is to be
// seen there in any order, then drawEnd.
void drawStart(const Map &map, int views);
void drawBegin(const Map &map, const Camera &camera);
// Which sides of the picture cut the box (bits), -1: it is outside. "sides": the ones to look at.
constexpr int kAllSides = 31;
int drawBoxSides(const int16_t *low, const int16_t *high, int sides);
bool drawBallInside(Vec at, float radius);
// Several players: behind walls that were already handed over with drawSurface. So the near ones should come first.
bool drawHides();                        // this view looks for them now: only where it is worth the time
bool drawHidden(Vec low, Vec high);
float drawSize(Vec at, float radius);            // of a ball on the screen, in points
// Several players: every other picture of a view may show the surfaces and models of the last one again, as long as
// it has hardly moved. They were collected with a margin, so nothing is missing at the sides. drawAgain, right after
// drawBegin: they are there, no need to walk through the map. drawKept: all have been handed over.
bool drawAgain(int cluster);
void drawKept(int cluster);
void drawSurface(int number, int sides);
void drawPlaced(int number, bool (*seen)(int number, Vec at, float radius));
void drawMover(int number, const Vec axis[3], Vec origin);
// Figures: first where it stands, then its bones, then the parts of its meshes.
// "near": the weapon in the hands of the player, in front of everything.
// "coarse": from far away.
void drawFigure(const Vec axis[3], Vec origin, bool near, bool coarse);
int drawBones(int count);                       // number of the first one, -1: too many
void drawBone(int number, const float bone[4][3], float unit);     // unit: of the vertices on it
// map: bone of the mesh -> bone of the figure; stays valid until drawEnd
void drawFigurePart(int surface, int material, int bones, const uint8_t *map, const float light[3]);
extern int (*drawMark)();                // gives a number for the lowest 8 lines: 20 bits, for tools/steady.py
// "layers" is called for every view, "over" (or nullptr) once for the whole screen. They draw with the
// following; places on the screen count from the corner of the view.
// How long the last picture took, in microseconds: with several players the fog comes nearer when it is too long.
void drawPace(unsigned us);
void drawEnd(void (*layers)(int view, const Vec camera[3], Vec eye), void (*over)(), void (*handOver)());
// a small picture in the world, corners top left, top right, bottom left, bottom right
void drawSprite(const Sprite &s, const Vec corner[4], uint32_t argb, bool near, float closer);
// on the screen, 640 x 480 for one player; "turn" in degrees; "from".."to": part of the picture from the top, 0..1
void drawPicture(const Sprite &s, float x, float y, float w, float h, uint32_t argb, float turn = 0, float from = 0, float to = 1);
void drawPictureMirrored(const Sprite &s, float x, float y, float w, float h, uint32_t argb, bool right, bool down);
float drawText(const char *text, float x, float y, uint32_t argb, bool really = true);     // returns the width
