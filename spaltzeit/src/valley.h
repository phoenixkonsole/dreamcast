// Kapitel 2: ein Tal, ein Jagdlager, ein Dorf und die Pyramide. Orte und Texte;
// tools/make_valley.py liest die Zahlen hier ab.
#pragma once
#include <cstdint>
#include "story.h"
#include "vec.h"
#include "world.h"

namespace valley {
constexpr Vec ARRIVAL{240, 44}, START{240, 52}, CAMP{214, 150}, BOW{212.5f, 152.5f}, GATE{258, 208}, VILLAGE{258, 240};
// Pfad vom Spalt zur Treppe
constexpr Vec TRAIL[] = {{240, 52}, {228, 84}, {206, 112}, {212, 146}, {236, 178}, {258, 208}, {258, 240}, {246, 276}, {240, 300}};
constexpr int TRAILS = sizeof TRAIL / sizeof *TRAIL;

// Stufenpyramide: Mitte, halbe Seite unten und oben, Höhe, Absätze, halbe Breite
// der Treppe, Fuß der Treppe (y), Bodenhöhe
constexpr Mound PYRAMID{240, 352, 40, 11, 26, 6, 4, 306, 3};
constexpr Vec RIFT{240, 357.5f}, TOP{240, 345};

enum Kind : uint8_t { TENT, TOTEM, FIREPLACE, BASKET, COLUMN, FACESTONE, SKULLS, PILLAR, KINDS };
struct Site { float x, y, yaw; int kind; };
constexpr Site SITES[] = {
    {204, 158, -.7f, 0}, {209, 151, 0, 2}, {214, 156.5f, .4f, 3}, {220, 143, .3f, 1},
    {249, 206, 0, 1}, {267, 206, .2f, 1}, {243, 226, .9f, 0}, {274, 224, 2.3f, 0}, {238, 243, .1f, 0}, {279, 242, 3.0f, 0}, {243, 259, -.8f, 0}, {272, 260, -2.4f, 0},
    {258, 239, .5f, 2}, {261.5f, 229, 0, 1}, {251, 233, .3f, 3}, {266, 250, 1.1f, 3}, {264, 236.5f, 2.0f, 6}, {252, 251, .8f, 3},
    {232, 303, 0, 4}, {248, 303, 0, 4}, {232, 288, .2f, 1}, {254, 288, -.2f, 1}, {229.5f, 299, .7f, 6}, {251, 299, 2.2f, 6}, {250.5f, 303.5f, .5f, 3},
    {234, 345.5f, 0, 7}, {246, 345.5f, 0, 7}, {234, 356, 0, 7}, {246, 356, 0, 7}, {231, 343, 0, 4}, {249, 343, 0, 4}, {248.8f, 354, .6f, 3}, {231.2f, 354, 1.6f, 6},
    {235.2f, 306.5f, 0, 5}, {244.8f, 306.5f, 0, 5},
};
constexpr int SITE_COUNT = sizeof SITES / sizeof *SITES;

// Krieger: Ort, Blick, Speer statt Bogen, Gruppe
struct Post { float x, y, yaw; bool spear; uint8_t group; };
constexpr Post POSTS[] = {
    {203, 140, -1.6f, false, 0}, {219, 138, -1.4f, true, 0}, {209, 161, -1.7f, false, 0}, {223, 150, -2.0f, true, 0},
    {252, 212, -1.6f, true, 1}, {265, 213, -1.7f, false, 1}, {255, 236, .9f, true, 1}, {261, 242, 2.6f, false, 1}, {244, 236, .2f, true, 1}, {271, 234, 3.0f, true, 1},
    {247, 255, .8f, false, 1}, {268, 255, 2.2f, false, 1}, {256, 264, -1.5f, true, 1},
    {236, 296, -1.57f, true, 2}, {244, 296, -1.57f, true, 2}, {230, 315, -1.4f, false, 2}, {250, 315, -1.7f, false, 2}, {233, 320.5f, -1.5f, false, 2}, {248, 326, -1.6f, false, 2}, {232, 332, -1.5f, false, 2},
};
constexpr int POST_COUNT = sizeof POSTS / sizeof *POSTS;

enum Stage : uint8_t { NONE, ARRIVE, HUNTERS, TAKE_BOW, SNEAK, CLIMB, PRIEST, RIFT_OPEN, DONE };
constexpr const char *GOALS[] = {
    "", "Folge dem Pfad, den Trommeln nach", "Wehr die Jäger ab", "Nimm den Bogen am Feuer", "Durch das Dorf zur Pyramide",
    "Steig die Treppe hinauf", "Besiege den Hohepriester", "Geh durch den Spalt", ""};

using story::Card;
using story::Line;
constexpr Card INTRO[] = {
    {"Kapitel 2\nDie Pyramide"},
    {"Ruiz ist zurückgeblieben.\nBrandt und Whitlock gehen weiter.\nEin Magazin, dann ist Schluss."},
};
constexpr Card OUTRO[] = {
    {"Ein Sturz durch weißes Licht.\nDann Schnee im Gesicht."},
    {"Hörner. Stahl.\nZwei Heere auf dem Eis,\nund wir genau dazwischen."},
    {"Vorlagen in Kapitel 2 (CC BY 4.0, verändert):\nGeorgia.Perry, jesusmolina, naomimoore, flioink,\nrankinstudio, scrampunk, Amarveer, koss2712,\nTactical_Beard, den4ik4irik, Abimael Gonzalez"},
    {"SPALTZEIT\nEnde von Kapitel 2"},
};
constexpr Line DRUMS{"Sgt. Whitlock", "Trommeln. Hier leben Menschen. Halt den Kopf unten, Brandt."};
constexpr Line LAST{"Brandt", "Zwanzig Schuss. Danach werfe ich mit Steinen."};
constexpr Line AMBUSH{"Sgt. Whitlock", "Pfeile! Zwischen den Bäumen, in Deckung!"};
constexpr Line EMPTY{"Sgt. Whitlock", "Ich bin auch leer. Da am Feuer liegen ihre Bögen. Nimm einen!"};
constexpr Line TAKEN{"Brandt", "Als Junge habe ich damit Hasen gejagt. Lange her."};
constexpr Line QUIET{"Sgt. Whitlock", "Das Dorf. Ein Bogen macht keinen Lärm. Geduckt durchs Gras, dann merken sie nichts."};
constexpr Line TAME{"Brandt", "Sie halten sich Raptoren. Wie Hunde."};
constexpr Line ALARM{"Sgt. Whitlock", "Sie haben uns gesehen!"};
constexpr Line PYRAMID_AHEAD{"Sgt. Whitlock", "Da oben, der Spalt! Die Treppe ist der einzige Weg."};
constexpr Line VOLLEY{"Sgt. Whitlock", "Schützen auf den Absätzen! Nicht stehen bleiben!"};
constexpr Line CURSE{"Hohepriester", "Akhar sethu! Mar okhuun … sethu mar!"};
constexpr Line ANSWER{"Brandt", "Kein Wort verstanden. Freundlich war es nicht."};
constexpr Line SHIELD{"Sgt. Whitlock", "Der Spalt schützt ihn! Erst seine Krieger!"};
constexpr Line OPEN{"Sgt. Whitlock", "Spürst du das? Kälte. Da drüben schneit es."};
constexpr Line FEW{"Sgt. Whitlock", "Zieh die Pfeile wieder raus, wir brauchen jeden."};
}
