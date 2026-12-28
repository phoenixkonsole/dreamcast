// Zeichnen auf dem PowerVR. Alle Listen werden im RAM gesammelt und am Ende
// des Bildes am Stück übergeben.
#pragma once
#include <cstddef>
#include <cstdint>
#include "game.h"

enum Tex : uint8_t { T_GROUND, T_GRASS, T_ROCK, T_BARK, T_FOLIAGE, T_WATER, T_METAL,
                     T_RAPTOR, T_LONGNECK, T_TYRANT, T_SOLDIER, T_RUIZ, T_RIFLE, T_BILLBOARD, T_SMOKE, T_GLOW, T_RIFT, T_FONT, T_FOLIAGE2, T_SHADOW, T_ENEMY, T_HANDS, T_THINGS, T_M60, T_AK, T_FIRE,
                     T_STONE, T_WARRIOR, T_WARRIOR2, T_PRIEST, T_KNIGHT, T_NORMAN, T_ARTUS, T_MORCANT, T_HORSE, T_SNOW, T_ICE, T_FIR, T_CROWD, T_SHIELD, T_MAN, T_WOMAN, T_MABON, T_MERLIN, T_RUBBLE, T_HOUSE, T_NEON, T_HEAD, T_COUNT = T_HEAD + 10 };
enum Mat : uint8_t { M_GROUND, M_GRASS, M_ROCK, M_BARK, M_METAL, M_RAPTOR, M_LONGNECK, M_TYRANT, M_SOLDIER, M_RUIZ, M_RIFLE, M_ENEMY, M_HANDS, M_THINGS, M_M60, M_AK, M_STONE, M_WARRIOR, M_WARRIOR2, M_PRIEST, M_KNIGHT, M_NORMAN, M_ARTUS, M_MORCANT, M_HORSE, M_MAN, M_WOMAN, M_MABON, M_MERLIN, M_SHIELD, M_RUBBLE, M_HOUSE, M_HEAD, M_PLAIN = M_HEAD + 10, M_SKY, M_SEA, M_TOWERS,
                     M_FOLIAGE, M_BILLBOARD, M_FOLIAGE2, M_FIR, M_CROWD,
                     M_GRASS_T, M_ROCK_T, M_SHADE, M_CAST, M_CAST_END = M_CAST + 6, M_WATER = M_CAST_END, M_SMOKE, M_GLOW, M_FIRE, M_BEAM, M_BLUR, M_SHADOW, M_RIFT, M_NEON, M_HOLO, M_TEXT, M_FILL, M_COUNT };

struct Corner { Vec p; float u, v; uint32_t c; };

namespace gfx {
bool init();
bool pass(const char *name, const uint8_t *data, size_t size);     // eine Textur aus einem Paket
void common();                          // nach dem gemeinsamen Paket
void clear();                           // Texturen und Netze des alten Kapitels fort
void chapter();                         // nach dem Paket des Kapitels, die Karten sind da
void loading(const char *title, float done);
void frame(const Game &g);
enum Part { PREPARE, PLANTS, TERRAIN, MODELS, SKY, FIGURES, EFFECTS, SEND, PARTS };       // Abschnitte des Bildes für die Messung
struct Stats {
    unsigned vertices, dropped, hidden, buildUs, waitUs, list[3], part[PARTS], points[PARTS];
    int beat;                           // Bildschirmtakte seit dem vorigen Bild: 2, solange keins ausfällt
};
extern Stats stats;
extern float fine;                                      // Abstand des drittnächsten Kämpfers, siehe drawSoldier
extern const Soldier *closest;                          // nur dieser Krieger bekommt die feinste Stufe
// Lastregelung: unter 1 wechseln Pflanzen und Figuren früher zur einfacheren
// Stufe. In der Rundreise aus, damit Bilder und Messwerte vergleichbar bleiben.
extern bool adapt;
extern float ease;
extern bool culling;                    // Verdecktes weglassen, nur zum Vergleich abschaltbar

// für creature.cpp
extern Vec camera;
// Netze mit Skelett (tools/import_models.py). Die Ruhelage steht in der Datei,
// `pose` gibt je Knochen Ort und Achsen im Raum, samt Maßstab.
enum Model { G_RAPTOR, G_TYRANT, G_LONGNECK, G_SOLDIER, G_ENEMY, G_WARRIOR, G_PRIEST, G_KNIGHT, G_NORMAN, G_ARTUS, G_MORCANT, G_HORSE, G_MAN, G_WOMAN, G_MABON, G_MERLIN, G_HEAD, G_COUNT = G_HEAD + 10 };
struct Bind { Vec head, tail, up; float length, thick; };
struct Pose { Vec o, x, y, z; };
const Bind *skeleton(Model m, int &bones);
void skin(Mat mat, Model m, int level, const Pose *pose, float light, bool ahead);
enum Prop { P_RIFLE, P_RIFLE_FAR, P_RADIO, P_BANDAGE, P_RIFLE_L, P_RIFLE_R, P_M60, P_M60_L, P_M60_R, P_AK, P_AK_FAR, P_STUMP, P_WHIP,
            P_BOW, P_BOW_FAR, P_ARROW, P_ARROW_FAR, P_SPEAR, P_SPEAR_FAR, P_QUIVER, P_HEADDRESS, P_HEADDRESS_FAR, P_FEATHER, P_BOW_L, P_NOCK_R,
            P_SWORD, P_AXE = P_SWORD + 3, P_KITE_R = P_AXE + 3, P_KITE_B = P_KITE_R + 3, P_HEATER = P_KITE_B + 3, P_LANCE = P_HEATER + 2, P_HELM = P_LANCE + 2,       // je Stufe eins
            P_CROWN = P_HELM + 2, P_CROWN2, P_CROWN2_FAR, P_SWORD_R, P_SHIELD_L, P_SHIELD, P_BESS, P_BESS_L = P_BESS + 4, P_BESS_R, P_PLASMA, P_PLASMA_FAR, P_PLASMA_L, P_PLASMA_R, P_COUNT };
void piece(Prop p, Vec at, Vec x, Vec y, Vec z, float light);      // wie prop, Achsen dürfen gestreckt sein
void glow(Vec at, float size, uint32_t color);
void prop(Prop p, Vec at, Vec f, Vec u, float light);
void muzzle(Vec at, float size);        // Mündungsfeuer
void line(Vec a, Vec b, float width, uint32_t color);
bool inFront(Vec c, float r);           // Kugel ganz vor der Kamera: kein Beschneiden nötig
bool hidden(Vec c, float r, float height); // Säule ab c ganz hinter Büschen oder Bergen?
// Schatten einer Figur: zwischen Anfang und Ende gemeldete Glieder werden auf
// den Boden projiziert. castBegin meldet 0, wenn kein Platz ist, 1, wenn die
// Glieder gebraucht werden, und 2, wenn der letzte Umriss noch gut genug ist.
int castBegin(const void *who, Vec foot, bool still = false);
void cast(Vec a, float ra, Vec b, float rb);
void castEnd();
extern bool modern;                     // Kapitel 6: Uniformen und Gewehre von 1944
extern bool future;                     // Kapitel 8: Diener, Garde und Leute der Stadt
extern bool ringed;                     // Kapitel 9: Ratsgarde, Randleute, Fremde; future gilt dann auch
extern float colossal;                     // über 0: die nächste Figur wird als Lichtbild so viel größer gezeichnet
extern bool cramped;                // Kapitel 6: ein Boot voller Leute, da reicht weniger je Mann
extern bool sabres;                     // Kapitel 5: Reiter tragen Säbel statt Lanzen
extern bool pale;                       // die nächste Figur ist tot und läuft trotzdem
extern float shadowReach;                              // bis hier werfen Figuren Schatten
float lightAt(Vec p);                   // 1 in der Sonne, weniger im Schatten der Bäume
void strip(Mat m, const Corner *c, int n);
bool visible(Vec center, float radius);
}

void drawDino(const Dino &d, float time);
void drawSoldier(const Soldier &m, float time, const Heli &heli);
void drawStrider(const neon::Strider &w, float time);
void drawImp(const last::Imp &m, float time, float size = 1);
void drawRider(const Rider &r, float time);
void drawDog(const shore::Dog &d, float time);
void drawLimb(Vec at, Vec x, Vec z, int kind, float light);     // 0 Unterschenkel, 1 Unterarm
