// Kapitel 7: der letzte Tag der Kreide. Orte, Räume des Schiffs und Texte;
// tools/make_impact.py liest die Zahlen hier ab.
#pragma once
#include <cstdint>
#include "story.h"
#include "vec.h"
#include "world.h"

namespace last {
// Wildwechsel vom Spalt über die Ebene zum Lager, durch den Wald zum Landeplatz und zum Schiff
constexpr Vec START{112, 42}, PLAIN{228, 166}, LAKE{236, 138}, CAMP{286, 214}, FIELD{330, 312}, BEAM{206, 404};
constexpr Vec PATH[] = {{112, 42}, {122, 74}, {106, 110}, {128, 142}, {166, 158}, {210, 172}, {256, 188}, {286, 214}, {292, 250}, {268, 278}, {286, 304}, {322, 314}, {300, 350}, {262, 372}, {224, 392}, {206, 404}};
constexpr int PATHS = sizeof PATH / sizeof *PATH, AT_CAMP = 7, AT_FIELD = 11;
constexpr Vec LEVER{340.5f, 318.5f}, ARMS_AT{289.5f, 219};

// Mutterschiff: schwebt über der Lichtung, der Bug zeigt nach x
constexpr Vec SHIP{206, 404, 84};
constexpr float SHIP_YAW = -.62f, WARNING = 92;     // so lange bleibt es nach dem Signal noch
// Das Innere liegt in der Ecke der Karte, wo niemand hinkommt
struct Room { float x0, y0, x1, y1, h; };
constexpr float DECK = 30;
constexpr Room ROOMS[] = {{392, 44, 428, 78, 9}, {406.8f, 76, 413.2f, 98, 3.6f}, {396, 96, 424, 126, 6}, {406.8f, 124, 413.2f, 140, 3.6f}, {394, 138, 426, 170, 12}, {406.8f, 168, 413.2f, 184, 3.6f}, {394, 182, 426, 202, 6.4f}};
constexpr int ROOM_COUNT = sizeof ROOMS / sizeof *ROOMS;
enum { HOLD_ROOM = 0, NURSERY = 2, ENGINE = 4, HELM = 6 };
constexpr Vec INSIDE{410, 49, DECK}, REACTOR{410, 154, DECK}, CONSOLE{410, 196.5f, DECK}, WINDOW{410, 202, DECK};

enum Kind : uint8_t { CAGE, BIGCAGE, LAMP, CHEST, POD, SHUTTLE, DESK, KINDS };
struct Site { float x, y, yaw; int kind; };
constexpr Site SITES[] = {
    // Lager: drei Käfige, Lampen, Kisten
    {279, 222, .3f, 0}, {287, 226, 1.6f, 0}, {296, 210, 2.6f, 0}, {278, 208, 0, 2}, {294, 219, 0, 2}, {290.4f, 220.2f, .5f, 3}, {282, 215.5f, 1.2f, 3}, {291, 206.5f, .2f, 3},
    // Landeplatz: der große Käfig in der Mitte, zwei Fähren, Käfige am Rand
    {347, 322, .2f, 1}, {318, 334, 2.2f, 5}, {356, 296, -2.6f, 5}, {312, 300, .2f, 0}, {334, 340, 1.2f, 0}, {330, 288, 1.8f, 0},
    {322, 306, 0, 2}, {340, 304, 0, 2}, {328, 326, 0, 2}, {354, 310, 0, 2}, {326, 317.5f, .3f, 3}, {334, 310.5f, 1.1f, 3}, {316, 316, .1f, 3}, {337, 328, 2.0f, 3}, {345, 306, .7f, 3}, {324, 296, .9f, 3},
    // unter dem Schiff
    {192, 396, .4f, 3}, {220, 412, 1.4f, 3}, {198, 416, 0, 2}, {218, 394, 0, 2},
};
constexpr int SITE_COUNT = sizeof SITES / sizeof *SITES;
// Einrichtung an Bord: Käfige im Frachtraum, Kapseln, Pulte
constexpr Site ABOARD[] = {
    {396.5f, 56, 0, 0}, {396.5f, 65, 0, 0}, {423.5f, 56, 0, 0}, {423.5f, 65, 0, 0}, {403, 60, .2f, 3}, {416.5f, 63, 1.2f, 3}, {409, 69, .5f, 3}, {418, 72, .1f, 3}, {402, 71.5f, .7f, 3},
    {399, 101, 0, 4}, {399, 107, 0, 4}, {399, 113, 0, 4}, {399, 119, 0, 4}, {421, 101, 0, 4}, {421, 107, 0, 4}, {421, 113, 0, 4}, {421, 119, 0, 4}, {405, 110, 0, 4}, {415, 112, 0, 4}, {410, 119, 0, 4},
    {399, 146, 0, 3}, {420, 163, .4f, 3}, {400, 163, .9f, 3}, {421, 145, .3f, 3},
    {410, 197.6f, 1.5708f, 6}, {400.5f, 195, 2.1f, 6}, {419.5f, 195, 1.0f, 6},
};
constexpr int ABOARD_COUNT = sizeof ABOARD / sizeof *ABOARD;

// Das kleine Volk. Laut, viele, und mutig nur, solange ein Aufseher hinter ihnen steht.
struct Imp {
    enum Mode : uint8_t { WORK, TAKE_COVER, SHOOT, PANIC, FLEE, SERVE } mode = WORK;     // SERVE: ergibt sich und steuert
    Vec pos, aim, home;
    float yaw = 0, speed = 0, phase = 0, health = 0, ready = 0, cool = 0, wait = 0, fall = 0, side = 1, flash = 0, voice = 0, nerve = 1, lift = 0, trip = 0, stuck = 0;
    int left = 0;
    uint8_t group = 0, look = 0;
    bool active = false, big = false, armed = true, awake = false, seen = false, herd = false;      // herd: der Hirte, größer als die Aufseher
};
struct Bolt { Vec pos, vel; float age = 9; bool ours = false, live = false, heavy = false; };
struct Rock { Vec pos, vel; float age = 0, size = 1; bool live = false; };      // Vorboten des Einschlags
constexpr int IMPS = 28, PLASMAS = 40, ROCKS = 6, CHIEF = IMPS - 1;

struct Post { float x, y, yaw; uint8_t group; bool big; };
constexpr Post POSTS[] = {
    // 0 Lager
    {281, 219, 1.2f, 0, false}, {284.5f, 223, 1.9f, 0, false}, {292, 213, -.4f, 0, false}, {283, 210, 2.4f, 0, false}, {289, 222, 1.5f, 0, false}, {279, 214, -2.6f, 0, false}, {294, 207, .6f, 0, false},
    // 1 Hinterhalt im Wald
    {270, 292, -1.8f, 1, false}, {279, 297, -2.3f, 1, false}, {262, 288, -1.2f, 1, false}, {285, 293, -2.6f, 1, false}, {274, 300, -1.9f, 1, true},
    // 2 Landeplatz
    {318, 311, 3.0f, 2, false}, {322, 319, 3.1f, 2, false}, {328, 304, 2.8f, 2, false}, {327, 314, 3.1f, 2, false}, {335, 312, 3.1f, 2, false}, {333, 322, -2.9f, 2, false}, {339, 300, 2.6f, 2, false}, {318, 326, -2.4f, 2, false},
    {343, 312, 3.1f, 2, false}, {338, 331, -2.4f, 2, false}, {325, 292, 2.2f, 2, false}, {346, 303, 2.8f, 2, true},
    // 3 Frachtraum
    {404, 63, -1.6f, 3, false}, {415, 66, -1.7f, 3, false}, {410, 72, -1.5f, 3, false}, {399, 71, -1.0f, 3, false}, {421, 72, -2.0f, 3, false}, {406, 75, -1.5f, 3, false}, {414, 75, -1.6f, 3, true},
    // 4 Brutkammer
    {404, 104, -1.2f, 4, false}, {416, 106, -1.9f, 4, false}, {410, 114, -1.5f, 4, false}, {402, 121, -1.2f, 4, false}, {418, 121, -1.9f, 4, false}, {412, 123, -1.6f, 4, false},
    // 5 Antrieb
    {401, 143, -.8f, 5, false}, {419, 148, -2.4f, 5, false}, {404, 160, -1.0f, 5, false}, {416, 161, -2.0f, 5, false}, {410, 165, -1.5f, 5, false}, {398, 155, -.7f, 5, false}, {422, 156, -2.3f, 5, false}, {410, 167, -1.5f, 5, true},
    // 6 Brücke, der Kapitän kommt dazu
    {400, 193, -1.0f, 6, false}, {420, 193, -2.1f, 6, false}, {405, 199, -1.4f, 6, false}, {415, 199, -1.7f, 6, false}, {410, 199.5f, -1.5f, 6, false},
};
constexpr int POST_COUNT = sizeof POSTS / sizeof *POSTS;

enum Stage : uint8_t { NONE, ARRIVE, HERDS, STRANGERS, WEAPON, TRACKS, LANDING_FIELD, LOOSE, RUN, LIFT, CARGO, BROOD, ENGINES, BRIDGE, IMPACT, DONE };
constexpr const char *GOALS[] = {
    "", "Folge dem Wildwechsel", "Über die Ebene", "Vertreib die Fremden", "Nimm ihre Waffe", "Folge ihren Spuren durch den Wald", "Zum großen Käfig: Zieh den Riegel",
    "Überlass ihm das Feld", "Lauf zum Strahl unter dem Schiff", "", "Kämpf dich durch den Frachtraum", "Durch die Brutkammer", "Am Antrieb vorbei zur Brücke", "Besiege den Kapitän", "", ""};

// Der Einschlag, Sekunden ab dem Griff ans Steuer
constexpr float STRIKE = 9, QUAKE = 18, WALL_AT = 27, CLIMB = 31, ORBIT = 50, JUMP = 62, OVER = 68;
constexpr float QUAKE_SPEED = 120, WALL_SPEED = 62;       // Bodenwelle und Druckwelle, Meter je Sekunde über der Karte
constexpr Vec GROUND_ZERO{206, 2600};                     // weit hinter dem Rand
// Wie weit ist die Welle? y der Front auf der Karte, sie läuft nach Süden
constexpr float quakeAt(float t) { return 560 - (t - QUAKE) * QUAKE_SPEED; }
constexpr float wallAt(float t) { return 620 - (t - WALL_AT + 3) * WALL_SPEED; }
struct Flight { Vec pos; float yaw, pitch, roll; };
Flight flightAt(float t);                                 // Lage des Schiffs während des Einschlags
float starAt(float time, int stage, float stageTime);     // Größe des Sterns am Himmel, 0..1

using story::Card;
using story::Line;
constexpr Card INTRO[] = {
    {"Kapitel 7\nDer letzte Tag"},
    {"Sechsundsechzig Millionen Jahre vor uns.\nEin Dienstag, wenn es nach Whitlock geht."},
    {"Zwei Sonnen am Himmel.\nEine davon wird größer."},
};
constexpr Card OUTRO[] = {
    {"Drei von vier Arten sterben an diesem Tag\nund in den Jahren danach."},
    {"Ein paar hundert Tiere nicht.\nSie stehen unten im Frachtraum\nund schreien."},
    {"Unter uns Wolken. Dann Lichter.\nMehr Lichter, als es Sterne gibt."},
    {"Vorlagen in Kapitel 7 (CC BY 4.0, verändert):\nArtistForge16, DJMaesen, Michael Wright,\nwojciechmiedziocha, Chistodrako._., curichenkow,\nArtem Goyko, Idmenthal, Inditrion Dradnon"},
    {"SPALTZEIT\nEnde von Kapitel 7"},
};
constexpr Line BACK{"Sgt. Whitlock", "Farne. Harz. Hitze. Ich habe diesen verdammten Dschungel fast vermisst."};
constexpr Line SUNS{"Brandt", "Whitlock. Das da oben ist keine zweite Sonne."};
constexpr Line QUIET{"Sgt. Whitlock", "Hörst du das? Nichts. Kein Vogel, kein Insekt. Sie wissen es."};
constexpr Line HERD{"Brandt", "Sieh dir die Herde an. Sie starren alle in dieselbe Richtung."};
constexpr Line RUNNING{"Sgt. Whitlock", "Sie laufen! Aus dem Weg, die trampeln uns platt!"};
constexpr Line HUNTERS{"Brandt", "Raptoren! Nein … warte. Die jagen nicht. Die fliehen mit."};
constexpr Line WHAT{"Sgt. Whitlock", "Brandt. Sag mir, dass du das auch siehst."};
constexpr Line CAGES{"Brandt", "Sie fangen die Tiere ein. Wie auf einer Arche."};
constexpr Line NOISY{"Sgt. Whitlock", "Klein, laut und feige. Wie Rekruten!"};
constexpr Line TAKE_IT{"Sgt. Whitlock", "Meine Taschen sind leer. Nimm so ein Ding, vielleicht passt ein Finger an den Abzug."};
constexpr Line WARM{"Brandt", "Es summt. Es ist warm. Als würde es atmen."};
constexpr Line FALLING{"Sgt. Whitlock", "Da fallen schon Brocken runter! Das große Stück kommt gleich hinterher!"};
constexpr Line AMBUSH{"Sgt. Whitlock", "Im Farn! Und da ist ein Großer bei ihnen!"};
constexpr Line BRAVE{"Brandt", "Solange der Große steht, schießen sie. Fällt er, rennen sie."};
constexpr Line VESSEL{"Sgt. Whitlock", "Gott im Himmel. Das ist kein Berg. Das ist ein Schiff."};
constexpr Line IDEA{"Brandt", "In dem Käfig sitzt unser alter Freund. Ich lasse ihn raus."};
constexpr Line FREE{"Sgt. Whitlock", "Du hast den Verstand verloren! Weg da! Runter!"};
constexpr Line GOOD{"Brandt", "Braver Junge."};
constexpr Line SIREN{"Sgt. Whitlock", "Sie starten! Wer jetzt nicht an Bord ist, bleibt für immer! Lauf!"};
constexpr Line TOGETHER{"Brandt", "Sie schießen nicht mehr. Die laufen einfach nur neben uns her."};
constexpr Line HURRY{"Sgt. Whitlock", "Weiter! Sieh nicht nach oben!"};
constexpr Line UP{"Brandt", "Der Boden … Whitlock, der Boden ist weg!"};
constexpr Line HOLD_TIGHT{"Sgt. Whitlock", "Ein Zoo. Wir sind in einem gottverdammten Zoo."};
constexpr Line BABIES{"Brandt", "Das sind ihre Kinder. Schieß nicht auf die Kapseln."};
constexpr Line HEART{"Sgt. Whitlock", "Das Ding schlägt. Das ganze Schiff lebt."};
constexpr Line CAPTAIN{"Brandt", "Der Kapitän. Er weiß, dass wir ihn nicht vorbeilassen."};
constexpr Line PLEASE{"Brandt", "Du da. Ja, du. Flieg."};
constexpr Line SHAKING{"Sgt. Whitlock", "Es zittert am ganzen Leib. Aber es drückt Knöpfe. Gut so, Kleiner."};
constexpr Line THERE{"Sgt. Whitlock", "Herrgott. Da kommt es."};
constexpr Line SILENT{"Brandt", "Kein Geräusch. Warum hört man nichts?"};
constexpr Line GROUND{"Sgt. Whitlock", "Der Boden schlägt Wellen. Wie Wasser."};
constexpr Line WAVE{"Brandt", "Jetzt hört man es. Festhalten!"};
constexpr Line WOODS{"Brandt", "Der Wald … er legt sich einfach hin."};
constexpr Line CLIMBING{"Sgt. Whitlock", "Hoch! Hoch mit der Kiste, hoch!"};
constexpr Line ALL{"Brandt", "Alles, was wir hier gesehen haben. Alles."};
constexpr Line LEAP{"Sgt. Whitlock", "Es hat einen Spalt auf dem Schirm. Kleiner … wo bringst du uns hin?"};
constexpr Line LATE{"Sgt. Whitlock", "Es hebt ab … Brandt … es hebt ohne uns ab."};
}
