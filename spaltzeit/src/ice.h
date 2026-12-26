// Kapitel 3: ein zugefrorener See, zwei Heere und der Weg nach Camelot. Orte und
// Texte; tools/make_ice.py liest die Zahlen hier ab.
#pragma once
#include <cstdint>
#include "story.h"
#include "vec.h"

namespace ice {
// See als Ellipse, das Eis liegt auf Höhe 0
constexpr Vec LAKE{240, 300}, REACH{128, 82};
constexpr Vec START{240, 292}, SWORD{235.6f, 288.4f}, OFFER{248.5f, 296.5f}, SHORE{240, 215}, RING{240, 205};
// Vom Ufer durch den Wald zum Aussichtspunkt, gegenüber die Burg
constexpr Vec TRAIL[] = {{240, 215}, {239, 196}, {228, 173}, {208, 152}, {196, 126}, {206, 103}, {222, 90}};
constexpr int TRAILS = sizeof TRAIL / sizeof *TRAIL;
constexpr Vec LOOKOUT = TRAIL[TRAILS - 1], CASTLE{258, 32};

// Dünnes Eis vor dem Südufer: ein Netz aus Schollen, das unter den Reitern bricht
constexpr int ACROSS = 9, DOWN = 5, SLABS = ACROSS * DOWN;
constexpr float THIN_X = 200, THIN_Y = 225, SLAB_X = 80.f / ACROSS, SLAB_Y = 40.f / DOWN;
Vec corner(int i, int j);               // Eckpunkt des Netzes, i 0..ACROSS, j 0..DOWN
int slabAt(Vec p);                      // Scholle unter diesem Punkt, sonst -1

enum Kind : uint8_t { PAVILION, TENT, BANNER, BANNER_RED, CART, CATAPULT, SHIELDS, CAMPFIRE, KINDS };
struct Site { float x, y, yaw; int kind; };
constexpr Site SITES[] = {
    // Lager von Artus am Südufer
    {214, 203, .5f, 1}, {204, 210, .2f, 0}, {219, 190, 1.1f, 1}, {268, 206, 2.6f, 1}, {277, 212, 2.9f, 0}, {262, 191, 2.0f, 1}, {290, 206, 2.8f, 1}, {193, 204, .1f, 1},
    {224, 214.5f, 1.57f, 2}, {256, 214.5f, 1.57f, 2}, {208, 219.5f, 1.5f, 2}, {272, 219.5f, 1.6f, 2}, {233, 193, 1.57f, 2}, {247, 193, 1.57f, 2},
    {258, 199, .7f, 4}, {223, 208, 2.4f, 6}, {259, 210, -.6f, 6}, {216, 214, 1.3f, 5}, {265, 214.5f, 1.8f, 5}, {226, 199, 0, 7}, {271, 198, 0, 7},
    // Lager der Gegner am Nordufer
    {212, 392, -1.2f, 1}, {228, 396, -1.5f, 0}, {254, 397, -1.6f, 0}, {270, 391, -1.9f, 1}, {240, 388, -1.57f, 3}, {222, 386, -1.57f, 3}, {260, 386, -1.57f, 3}, {200, 384, -1.57f, 3}, {282, 383, -1.57f, 3},
    {248, 392, 0, 7}, {218, 388, 0, 7}, {276, 387, -1.4f, 5},
    // Zurückgelassenes auf dem Eis
    {222, 281, 2.0f, 4}, {262, 306, .4f, 6}, {226, 309, 1.9f, 3}, {257, 279, 1.4f, 2},
    // am Weg
    {234, 176, .6f, 4}, {198.5f, 142, 1.2f, 6},
};
constexpr int SITE_COUNT = sizeof SITES / sizeof *SITES;

enum Stage : uint8_t { NONE, LANDING, CHOOSE, MELEE, RETREAT, BREAKING, DUEL, ROAD, DONE };
constexpr const char *GOALS[] = {
    "", "", "Entscheide dich: Nimm das Schwert von Artus", "Halte die Linie", "Zurück ans Ufer, runter vom Eis!", "", "Besiege König Morcant", "Folge Artus nach Camelot", ""};

using story::Card;
using story::Line;
constexpr Card INTRO[] = {
    {"Kapitel 3\nDas Eis"},
    {"Der Winter eines Jahres,\ndas niemand aufgeschrieben hat."},
};
constexpr Card OUTRO[] = {
    {"Camelot.\nEin Dach, ein Feuer, heißer Wein.\nZum ersten Mal schläft Whitlock durch."},
    {"Über dem Nordturm steht\nin dieser Nacht ein violettes Licht.\nDer Hofzauberer fehlt beim Mahl."},
    {"Vorlagen in Kapitel 3 (CC BY 4.0, verändert):\nWolf3D, mykola, SomeDude, JakeHoughton,\nnaminoff, m4rcu5j4ck50n, soidev, Raymond,\nLady Lion Studios, LucasPresoto, ArchViz,\nPeter Nox, IZ, iedalton, crowinhand,\nClintonAbbott.Art\nWiehern: Peet J van Eeden (CC BY 3.0)"},
    {"SPALTZEIT\nEnde von Kapitel 3"},
};
constexpr Line WHERE{"Sgt. Whitlock", "Brandt? Steh auf. Das ist Eis. Und das da sind … Ritter."};
constexpr Line EMPTY{"Brandt", "Keine Patrone, kein Pfeil. Und wir stehen genau in der Mitte."};
constexpr Line CHARGE{"Sgt. Whitlock", "Sie kommen. Von beiden Seiten!"};
constexpr Line ASK{"Artus", "Fremde ohne Farben! Heute gibt es hier nur zwei Seiten. Mein Schwert liegt vor dir."};
constexpr Line HERALD{"Herold", "Kniet vor König Morcant, und ihr dürft leben!"};
constexpr Line REFUSE{"Brandt", "Die da drüben erschlagen Verwundete. Nicht mit uns."};
constexpr Line DECIDE{"Sgt. Whitlock", "Der mit der Krone hat dir gerade das Leben gerettet. Mir reicht das."};
constexpr Line SWORN{"Artus", "Dann steh neben mir! Schild hoch, und schlag zu, wenn sie sich öffnen!"};
constexpr Line AXE{"Sgt. Whitlock", "Eine Axt. Mein Alter war Holzfäller. Damit kann ich arbeiten."};
constexpr Line GOOD{"Artus", "Gut gehalten! Sie weichen!"};
constexpr Line RIDERS{"Artus", "Morcants Reiter! Zurück ans Ufer, dort trägt das Eis kein Pferd!"};
constexpr Line RUN{"Sgt. Whitlock", "Nicht umdrehen, Brandt! Lauf!"};
constexpr Line CRACKS{"Artus", "Das Eis! Es bricht!"};
constexpr Line CLIMBS{"Sgt. Whitlock", "Da kommt einer wieder raus. In voller Rüstung!"};
constexpr Line TAUNT{"Morcant", "Dein König kniet im Schnee. Wer bist du, dass du noch stehst?"};
constexpr Line HINT{"Sgt. Whitlock", "Er ist gepanzert! Wehr den Hieb im letzten Moment ab, dann ist er offen!"};
constexpr Line RAGE{"Morcant", "Zu mir! Bringt mir seinen Kopf!"};
constexpr Line WON{"Artus", "Du hast gestanden, wo ich lag. Das vergesse ich nicht. Kommt mit mir."};
constexpr Line WALK{"Sgt. Whitlock", "Ein warmes Bett, Brandt. Mehr will ich vom Mittelalter nicht."};
constexpr Line HOME{"Artus", "Dort. Camelot."};
constexpr Line LIGHT{"Artus", "Dieses Licht über dem Turm … das war gestern nicht da."};
}
