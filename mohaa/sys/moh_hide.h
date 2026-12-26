// What is hidden behind walls: a coarse picture of depths for the view that is being made.
#pragma once
#include "moh_map.h"
struct Cell { float x, y, z; };         // like a corner on the screen, in cells; z: distance along the view

// m: rows of the camera, position times m gives x * w, y * w, -, w on the screen. x to h: the view on the screen
void hideBegin(const float m[4][4], float x, float y, float w, float h);
// Draws an opaque surface into the picture; both: seen from both sides
void hideDraw(const Map &map, const Surface &s, bool both);
// Everything in this box is behind what was drawn. A gap smaller than a cell (4 x 4 points with four players) counts as closed.
bool hidden(const float low[3], const float high[3]);
bool hidden(const Surface &s);
extern int hideDrawn;                   // since the start, for tests
