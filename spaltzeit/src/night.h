// Vorspiel: ein Dorf bei Nacht, Napalm, die Flucht zum Hubschrauber, der Flug
// und der Absturz. Orte und Texte; tools/make_night.py liest die Zahlen hier ab.
#pragma once
#include <cstdint>
#include "story.h"
#include "vec.h"

namespace night {
constexpr Vec VILLAGE{240, 96}, LZ{250, 362};
// Pfad vom Dorftor zur Lichtung
constexpr Vec TRAIL[] = {{240, 104}, {240, 128}, {222, 158}, {236, 190}, {268, 214}, {272, 246}, {240, 268}, {214, 296}, {226, 330}, {246, 350}};
constexpr int TRAILS = sizeof TRAIL / sizeof *TRAIL;
// Flugbahn, einmal gegen den Uhrzeigersinn, damit links immer das Innere liegt
constexpr Vec FLIGHT[] = {{250, 362, 6}, {244, 376, 13}, {200, 374, 21}, {146, 352, 22}, {112, 300, 21}, {106, 236, 20}, {116, 166, 20}, {150, 100, 21}, {196, 56, 22},
                          {252, 48, 22}, {306, 66, 21}, {338, 122, 20}, {344, 196, 21}, {338, 270, 22}, {318, 336, 21}, {268, 378, 21}, {204, 376, 20}, {150, 346, 19}, {126, 292, 19}, {120, 232, 20}, {120, 160, 21}};
constexpr int FLIGHTS = sizeof FLIGHT / sizeof *FLIGHT;
// Lichtungen links der Flugbahn, dort stehen Gegner
constexpr Vec CAMP[] = {{176, 344}, {138, 262}, {146, 180}, {178, 112}, {238, 84}, {290, 104}, {308, 178}, {306, 262}, {250, 350}, {176, 346}, {150, 262}};
constexpr int CAMPS = sizeof CAMP / sizeof *CAMP;
// Reisfelder: Mitte und Halbachsen
struct Field { float x, y, a, b; };
constexpr Field FIELDS[] = {{240, 34, 86, 22}, {146, 180, 34, 28}, {298, 104, 26, 30}};

enum Kind : uint8_t { HUT_A, HUT_B, BUNKER, CRATE, POTS };
struct Site { float x, y, yaw; int kind; };
constexpr Site SITES[] = {
    {222, 90, .25f, 0}, {259, 88, 2.95f, 0}, {224, 110, 1.35f, 1}, {258, 108, -.35f, 1}, {223, 73, 1.2f, 1}, {258, 74, -.5f, 1}, {273, 98, .5f, 1}, {206, 101, -.2f, 1},
    {234, 93, .7f, 3}, {235, 94.2f, 1.9f, 3}, {248, 95, .4f, 4}, {230, 101, 2.0f, 4}, {251, 101, 1.2f, 3},
    {168, 348, .4f, 2}, {130, 258, 1.2f, 2}, {300, 186, 2.2f, 2}, {308, 254, -.5f, 1}, {182, 118, .9f, 1}, {262, 372, .3f, 3}, {263, 370.6f, 1.4f, 3},
};
constexpr int SITE_COUNT = sizeof SITES / sizeof *SITES;

enum Stage : uint8_t { MUSTER, DEFEND, STRIKE, TRAIL_RUN, LANDING, BOARD, FLY, HIT, FALL, OVER };
constexpr const char *GOALS[] = {
    "", "Verteidige das Dorf", "In Deckung!", "Lauf! Durch den Dschungel zum Hubschrauber", "Rein in den Hubschrauber",
    "", "Halte den Boden frei", "", "", ""};

using story::Line;
constexpr story::Card INTRO[] = {
    {"Zentrales Hochland, Vietnam\nNovember 1968"},
    {"Ein Dorf, das auf keiner Karte steht.\n02:40 Uhr. Sechs Mann.\nSeit einer Stunde kein Funk."},
};
constexpr Line WAKE{"Sgt. Whitlock", "Brandt, auf die Beine! Sie kommen über die Reisfelder!"};
constexpr Line JETS{"Ruiz", "Ich habe Luftunterstützung! Zwei Phantoms … die sind viel zu nah!"};
constexpr Line NAPALM{"Sgt. Whitlock", "Napalm! Raus hier! Alle zum Hubschrauber, lauft!"};
constexpr Line POINT{"Kowalski", "Ich gehe vor. Bleibt auf dem Pfad!"};
constexpr Line SPIKES{"Sgt. Whitlock", "Kowalski! … Bambusfalle. Er ist tot. Augen auf den Boden!"};
constexpr Line WIRES{"Dale", "Drähte! Nicht drauftreten, springt drüber!"};
constexpr Line LEG{"Dale", "Mein Bein! Wo ist mein Bein?! Mama!"};
constexpr Line LEAVE{"Sgt. Whitlock", "Dem hilft keiner mehr. Weiter, Brandt, weiter!"};
constexpr Line CONTACT{"Miller", "Kontakt! Vor uns, zwischen den Bäumen!"};
constexpr Line BURNT{"Miller", "Ich seh nichts mehr! Mein Gesicht! Helft mir!"};
constexpr Line CLOSE{"Ruiz", "Ich höre den Rotor! Noch hundert Meter!"};
constexpr Line BOARDING{"Pilot", "Rein, rein, rein! Ich warte nicht!"};
constexpr Line GUNNER{"Pilot", "Brandt, ans MG! Links unten, die ganze Baumlinie!"};
constexpr Line ROCKET{"Pilot", "Rakete! Festhalten!"};
constexpr Line AGAIN{"Sgt. Whitlock", "Noch ein Trupp, halb links! Gib ihnen Zunder!"};
constexpr Line HOME{"Pilot", "Noch eine Runde, dann drehen wir ab nach Hause."};
constexpr Line STRUCK{"Pilot", "Treffer! Heckrotor weg! Wir drehen uns!"};
constexpr Line TEAR{"Ruiz", "Was ist das da vorn? Der Himmel … der reißt auf!"};
}
