// The picture: level, models, sprites and displays with the PowerVR2.
#pragma once
#include "ren_data.h"

constexpr float kWide = 640, kHigh = 480;
struct Camera { Vec eye; float yaw, pitch, roll, fov; };        // radians
struct DrawStats { int surfaces, models, corners, dropped; unsigned waited; };
extern DrawStats drawStats;

bool drawInit(const char *folder, void (*cleared)());           // "cleared": the screen is empty after the start of the chip
void drawBegin(const Camera &camera);
bool drawSees(Vec at, float radius);
// "bones" are copied. "own": the weapon in the hands, always in front.
void drawModel(int model, const Mat *bones, bool flash, bool own = false, float light = 1);
enum { BLENDED, GLOWING };
void drawSprite(int material, Vec at, float size, uint32_t argb, int mode, float turned = 0);
void drawBeam(int material, Vec from, Vec to, float wide, uint32_t argb, int mode);
bool drawWhere(Vec at, float &x, float &y);                     // on the screen
void drawBox(float x, float y, float w, float h, uint32_t argb);
void drawImage(int material, float x, float y, float w, float h, uint32_t argb, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1);
float textWide(const char *text, float size = 1);
void drawText(float x, float y, const char *text, uint32_t argb, float size = 1);
void drawEnd(float time);
