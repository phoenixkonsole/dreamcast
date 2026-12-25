// Zeichnen auf dem PowerVR. Alle Listen werden im RAM gesammelt und am Ende
// des Bildes am Stück übergeben.
#pragma once
#include <cstdint>
#include "game.h"

enum Tex : uint8_t { T_GROUND, T_GRASS, T_ROCK, T_BARK, T_FOLIAGE, T_WATER, T_METAL,
                     T_RAPTOR, T_LONGNECK, T_TYRANT, T_SOLDIER, T_BILLBOARD, T_SMOKE, T_GLOW, T_RIFT, T_FONT, T_TROOPER, T_FEATHER, T_FOLIAGE2, T_SHADOW, T_COUNT };
enum Mat : uint8_t { M_GROUND, M_GRASS, M_ROCK, M_BARK, M_METAL, M_RAPTOR, M_LONGNECK, M_TYRANT, M_SOLDIER, M_TROOPER, M_PLAIN, M_SKY, M_SEA,
                     M_FOLIAGE, M_BILLBOARD, M_FEATHER, M_FOLIAGE2,
                     M_GRASS_T, M_ROCK_T, M_SHADE, M_CAST, M_CAST_END = M_CAST + 6, M_WATER = M_CAST_END, M_SMOKE, M_GLOW, M_BEAM, M_SHADOW, M_RIFT, M_TEXT, M_FILL, M_COUNT };

struct Corner { Vec p; float u, v; uint32_t c; };

namespace gfx {
bool init();
void frame(const Game &g);
struct Stats { unsigned vertices, dropped, hidden, buildUs, waitUs; };
extern Stats stats;
extern bool culling;                    // Verdecktes weglassen, nur zum Vergleich abschaltbar

// für creature.cpp
extern Vec camera;
struct Screen { float x, y, d; };       // vor der Teilung durch die Tiefe
struct Point { Screen s; float u, v; uint32_t c; };
Point place(const Corner &c);           // einmal rechnen, in zwei Streifen nutzen
void emit(Mat m, const Point *p, int n);
void weapon(Vec at, Vec f, Vec u);      // Gewehr ohne Arme
// Schneller Weg für Figuren ganz vor der Kamera: Eckpunkte einmal fertig
// rechnen und danach nur noch kopieren. `tube` verbindet zwei Ringe.
struct Ready { uint32_t flags; float x, y, z, u, v; uint32_t c, o; };
bool inFront(Vec c, float r);
void ready(const Corner &c, Ready &out);
void tube(Mat m, const Ready *a, const Ready *b, int n);
bool hidden(Vec c, float r, float height); // Säule ab c ganz hinter Büschen oder Bergen?
// Schatten einer Figur: zwischen Anfang und Ende gemeldete Glieder werden auf
// den Boden projiziert. castBegin meldet 0, wenn kein Platz ist, 1, wenn die
// Glieder gebraucht werden, und 2, wenn der letzte Umriss noch gut genug ist.
int castBegin(const void *who, Vec foot);
void cast(Vec a, float ra, Vec b, float rb);
void castEnd();
float lightAt(Vec p);                   // 1 in der Sonne, weniger im Schatten der Bäume
void strip(Mat m, const Corner *c, int n);
void tri(Mat m, const Corner &a, const Corner &b, const Corner &c);
bool visible(Vec center, float radius);
}

void drawDino(const Dino &d, float time);
enum Trooper { WHITLOCK, RUIZ };
void drawSoldier(Vec at, float yaw, Trooper who, float time);
