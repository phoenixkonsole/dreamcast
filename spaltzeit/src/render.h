// Zeichnen auf dem PowerVR. Alle Listen werden im RAM gesammelt und am Ende
// des Bildes am Stück übergeben.
#pragma once
#include <cstdint>
#include "game.h"

enum Tex : uint8_t { T_GROUND, T_GRASS, T_ROCK, T_BARK, T_FOLIAGE, T_WATER, T_METAL,
                     T_RAPTOR, T_LONGNECK, T_TYRANT, T_SOLDIER, T_BILLBOARD, T_SMOKE, T_GLOW, T_RIFT, T_FONT, T_TROOPER, T_FEATHER, T_COUNT };
enum Mat : uint8_t { M_GROUND, M_GRASS, M_ROCK, M_BARK, M_METAL, M_RAPTOR, M_LONGNECK, M_TYRANT, M_SOLDIER, M_TROOPER, M_PLAIN, M_SKY, M_SEA,
                     M_FOLIAGE, M_BILLBOARD, M_FEATHER,
                     M_GRASS_T, M_ROCK_T, M_WATER, M_SMOKE, M_GLOW, M_BEAM, M_SHADOW, M_RIFT, M_TEXT, M_FILL, M_COUNT };

struct Corner { Vec p; float u, v; uint32_t c; };

namespace gfx {
bool init();
void frame(const Game &g);
struct Stats { unsigned vertices, dropped, buildUs, waitUs; };
extern Stats stats;

// für creature.cpp
extern Vec camera;
struct Screen { float x, y, d; };       // vor der Teilung durch die Tiefe
struct Point { Screen s; float u, v; uint32_t c; };
Point place(const Corner &c);           // einmal rechnen, in zwei Streifen nutzen
void emit(Mat m, const Point *p, int n);
void weapon(Vec at, Vec f, Vec u);      // Gewehr ohne Arme
void strip(Mat m, const Corner *c, int n);
void tri(Mat m, const Corner &a, const Corner &b, const Corner &c);
bool visible(Vec center, float radius);
}

void drawDino(const Dino &d, float time);
enum Trooper { WHITLOCK, RUIZ };
void drawSoldier(Vec at, float yaw, Trooper who, float time);
