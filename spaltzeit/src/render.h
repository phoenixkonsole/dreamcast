// Zeichnen auf dem PowerVR. Alle Listen werden im RAM gesammelt und am Ende
// des Bildes am Stück übergeben.
#pragma once
#include <cstdint>
#include "game.h"

enum Tex : uint8_t { T_GROUND, T_GRASS, T_ROCK, T_BARK, T_FOLIAGE, T_WATER, T_METAL,
                     T_RAPTOR, T_LONGNECK, T_TYRANT, T_SOLDIER, T_RUIZ, T_RIFLE, T_BILLBOARD, T_SMOKE, T_GLOW, T_RIFT, T_FONT, T_FOLIAGE2, T_SHADOW, T_COUNT };
enum Mat : uint8_t { M_GROUND, M_GRASS, M_ROCK, M_BARK, M_METAL, M_RAPTOR, M_LONGNECK, M_TYRANT, M_SOLDIER, M_RUIZ, M_RIFLE, M_PLAIN, M_SKY, M_SEA,
                     M_FOLIAGE, M_BILLBOARD, M_FOLIAGE2,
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
// Netze mit Skelett (tools/import_models.py). Die Ruhelage steht in der Datei,
// `pose` gibt je Knochen Ort und Achsen im Raum, samt Maßstab.
enum Model { G_RAPTOR, G_TYRANT, G_LONGNECK, G_SOLDIER, G_ARMS, G_COUNT };
struct Bind { Vec head, tail, up; float length, thick; };
struct Pose { Vec o, x, y, z; };
const Bind *skeleton(Model m, int &bones);
void skin(Mat mat, Model m, int level, const Pose *pose, float light, bool ahead);
enum Prop { P_RIFLE, P_RIFLE_FAR, P_RADIO, P_BANDAGE, P_COUNT };
void prop(Prop p, Vec at, Vec f, Vec u, float light);
void muzzle(Vec at, float size);        // Mündungsfeuer
bool inFront(Vec c, float r);           // Kugel ganz vor der Kamera: kein Beschneiden nötig
bool hidden(Vec c, float r, float height); // Säule ab c ganz hinter Büschen oder Bergen?
// Schatten einer Figur: zwischen Anfang und Ende gemeldete Glieder werden auf
// den Boden projiziert. castBegin meldet 0, wenn kein Platz ist, 1, wenn die
// Glieder gebraucht werden, und 2, wenn der letzte Umriss noch gut genug ist.
int castBegin(const void *who, Vec foot);
void cast(Vec a, float ra, Vec b, float rb);
void castEnd();
float lightAt(Vec p);                   // 1 in der Sonne, weniger im Schatten der Bäume
void strip(Mat m, const Corner *c, int n);
bool visible(Vec center, float radius);
}

void drawDino(const Dino &d, float time);
void drawSoldier(const Soldier &m, float time);
void drawArms(Vec at, Vec f, Vec u, float light);
