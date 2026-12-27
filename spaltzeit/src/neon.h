// Kapitel 8: Neonregen. Stadtplan, Ablauf und Texte; tools/make_neon.py liest die
// Zahlen hier ab und baut daraus Boden, Häuser, Reklame und Licht.
#pragma once
#include <cstdint>
#include "story.h"
#include "vec.h"

namespace neon {
// Straßen als Rechtecke, alle Kanten auf dem Raster von 1,5 m. kind: 0 Fahrbahn, 1 Gasse, 2 Platz
struct Street { float x0, y0, x1, y1; int kind; };
constexpr Street STREETS[] = {
    {148.5f, 36, 172.5f, 240, 0},           // die Allee, an ihrem Ende steht der Turm
    {24, 108, 264, 123, 0},                 // Querstraße Süd
    {60, 171, 240, 183, 0},                 // Querstraße Nord
    {126, 213, 195, 240, 2},                // Platz vor dem Turm
    {48, 24, 66, 42, 2},                    // Hof, dort landen sie
    {54, 42, 61.5f, 66, 1},
    {40.5f, 66, 124.5f, 75, 1},             // Lampiongasse
    {99, 66, 124.5f, 88.5f, 2},             // Markt mit der Nudelbar
    {109.5f, 88.5f, 115.5f, 108, 1},
    {124.5f, 72, 148.5f, 78, 1},
    {40.5f, 75, 45, 108, 1},
    {66, 27, 88.5f, 31.5f, 1}, {84, 31.5f, 88.5f, 66, 1},       // Hintergassen
    {126, 123, 130.5f, 171, 1},
    {199.5f, 123, 204, 171, 1},
    {172.5f, 60, 208.5f, 66, 1}, {204, 66, 208.5f, 108, 1},
};
constexpr int STREET_COUNT = sizeof STREETS / sizeof *STREETS;
constexpr float SOIL = 2, ROOF = 98;        // Höhe des Bodens und des Turmdachs
constexpr Vec START{57, 33}, BAR{114, 82.5f}, MIRA_AT{111.6f, 79.6f}, STOOL{113.4f, 78.4f}, WALL_AT{160.5f, 141}, PAD{160.5f, 128}, TOWER{160.5f, 258}, TOWER_SIZE{22.5f, 18};
constexpr Vec CORE{160.5f, 268}, RIFT{160.5f, 256}, TOP{160.5f, 245};
constexpr Vec RELAY[] = {{144.5f, 262, ROOF + 3.4f}, {176.5f, 262, ROOF + 3.4f}, {160.5f, 270.5f, ROOF + 5.4f}};
constexpr int RELAYS = 3;
// Kreuzungen, zwischen denen die Leute unterwegs sind
constexpr Vec NODES[] = {{57, 33}, {57.7f, 70.5f}, {42.7f, 70.5f}, {42.7f, 115.5f}, {86.2f, 29.2f}, {86.2f, 70.5f}, {106, 71}, {112.5f, 92}, {112.5f, 115.5f}, {136, 75}, {160.5f, 75}, {160.5f, 115.5f}, {160.5f, 177},
                         {160.5f, 222}, {128.2f, 115.5f}, {128.2f, 177}, {201.7f, 115.5f}, {201.7f, 177}, {160.5f, 44}, {206.2f, 63}, {206.2f, 115.5f}, {80, 115.5f}, {250, 115.5f}, {80, 177}, {230, 177}, {30, 115.5f}};
constexpr int NODE_COUNT = sizeof NODES / sizeof *NODES;
struct Link { uint8_t a, b; float half; };          // half: so weit seitlich laufen sie
constexpr Link LINKS[] = {{0, 1, 2.4f}, {1, 2, 3}, {2, 3, 1.4f}, {4, 5, 1.4f}, {1, 5, 3.4f}, {5, 6, 3.4f}, {7, 8, 2}, {9, 10, 2}, {10, 11, 10.4f}, {11, 12, 10.4f}, {12, 13, 10.4f}, {11, 14, 6}, {14, 8, 6}, {14, 15, 1.4f},
                          {15, 12, 4.6f}, {15, 23, 4.6f}, {8, 21, 6}, {21, 3, 6}, {3, 25, 6}, {10, 18, 10.4f}, {10, 19, 2}, {19, 20, 1.4f}, {20, 11, 6}, {20, 22, 6}, {16, 17, 1.4f}, {12, 17, 4.6f}, {17, 24, 4.6f}, {6, 9, 2}, {6, 7, 1.6f}};
constexpr int LINK_COUNT = sizeof LINKS / sizeof *LINKS;

enum Kind : uint8_t { COUPE, ATRA, VENDING, DUMPSTER, LAMP, NOODLES, GATEWAY, BARRIER, AIRCON, HOVER, KINDS };
struct Site { float x, y, yaw; int kind; };
constexpr Site SITES[] = {
    {114, 83.4f, 0, NOODLES}, {104, 84.6f, 0, NOODLES}, {120.6f, 70.2f, 1.5708f, NOODLES}, {93, 68.3f, 0, NOODLES}, {70.5f, 73.6f, 3.1416f, NOODLES},
    {57.7f, 44, 0, GATEWAY}, {97.5f, 70.5f, 1.5708f, GATEWAY},
    {62.5f, 41, 3.1416f, DUMPSTER}, {50, 26.2f, 0, DUMPSTER}, {61, 67.4f, 0, VENDING}, {76, 67.2f, 0, VENDING}, {100.2f, 80, -1.5708f, VENDING}, {123.4f, 85, 1.5708f, VENDING}, {117, 107, 0, VENDING}, {131, 72.9f, 0, DUMPSTER}, {41.6f, 88, 1.5708f, DUMPSTER}, {87.4f, 44, 1.5708f, DUMPSTER},
    {110.6f, 100, 1.5708f, DUMPSTER}, {127.2f, 140, 1.5708f, DUMPSTER}, {202.9f, 150, 1.5708f, DUMPSTER}, {190, 60.9f, 0, DUMPSTER}, {144, 77, 3.1416f, VENDING},
    // Allee und Querstraßen: geparkte Wagen und Laternen
    {151, 56, 1.5708f, COUPE}, {170, 68, -1.5708f, ATRA}, {151, 92, 1.5708f, ATRA}, {170, 98, -1.5708f, COUPE}, {137, 110.4f, 0, COUPE}, {96, 120.6f, 3.1416f, ATRA}, {62, 110.4f, 0, COUPE}, {186, 120.6f, 3.1416f, COUPE}, {228, 110.4f, 0, ATRA},
    {150.8f, 160, 1.5708f, COUPE}, {170.2f, 166, -1.5708f, ATRA}, {151, 194, 1.4f, ATRA}, {170, 200, -1.7f, COUPE}, {110, 181, 3.1416f, COUPE}, {212, 173.2f, 0, ATRA}, {134, 224, .7f, COUPE}, {187, 228, 2.5f, ATRA}, {52, 29, 1.2f, COUPE},
    {150, 48, 0, LAMP}, {171, 60, 3.1416f, LAMP}, {150, 84, 0, LAMP}, {171, 90, 3.1416f, LAMP}, {150, 104, 0, LAMP}, {171, 126, 3.1416f, LAMP}, {150, 150, 0, LAMP}, {171, 156, 3.1416f, LAMP}, {150, 188, 0, LAMP}, {171, 192, 3.1416f, LAMP}, {150, 208, 0, LAMP}, {171, 210, 3.1416f, LAMP},
    {120, 109.4f, 1.5708f, LAMP}, {84, 121.6f, -1.5708f, LAMP}, {52, 109.4f, 1.5708f, LAMP}, {190, 109.4f, 1.5708f, LAMP}, {220, 121.6f, -1.5708f, LAMP}, {100, 172.4f, 1.5708f, LAMP}, {216, 181.6f, -1.5708f, LAMP}, {64.6f, 34, 3.1416f, LAMP},
    // die Barrikade, nach Norden
    {152.4f, 142, 0, BARRIER}, {156, 142.4f, .06f, BARRIER}, {159.6f, 142, -.04f, BARRIER}, {165.4f, 142.2f, .05f, BARRIER}, {169, 142, 0, BARRIER}, {154, 135.6f, .5f, BARRIER}, {167, 135, -.4f, BARRIER}, {161, 137.2f, .1f, BARRIER},
    // Klimageräte und Gerümpel auf dem Dach
    {149, 252, 0, AIRCON}, {172, 250, 1.5708f, AIRCON}, {152, 264, 0, AIRCON}, {169, 263.4f, 0, AIRCON}, {164.5f, 252.4f, 0, AIRCON}, {155.5f, 247.6f, 1.5708f, AIRCON},
};
constexpr int SITE_COUNT = sizeof SITES / sizeof *SITES;

// Gespräche am Rand: Ort und Reichweite, siehe TALK
struct Talk { float x, y, reach; };
constexpr Talk TALKS[] = {{57.7f, 55, 6}, {70.5f, 71, 5}, {86, 60, 6}, {104, 80, 5}, {121, 86, 5}, {112, 100, 5}, {160, 112, 9}, {42.5f, 92, 6}};
constexpr int TALK_COUNT = sizeof TALKS / sizeof *TALKS;

// Weg des Wagens zum Turmdach
constexpr Vec FLIGHT[] = {{160.5f, 128, 3}, {160.5f, 118, 14}, {160.5f, 90, 26}, {158, 58, 36}, {128, 40, 46}, {84, 44, 52}, {48, 76, 56}, {42, 124, 60}, {72, 170, 64}, {118, 186, 70}, {166, 178, 74}, {212, 184, 80}, {234, 222, 90}, {214, 262, 102}, {184, 262, 105}, {162, 252, ROOF + 1.2f}};
constexpr int WAYPOINTS = sizeof FLIGHT / sizeof *FLIGHT;

// Läufer auf vier Beinen: das rote Auge ist nur offen, solange er zielt
struct Strider {
    Vec pos, foot[4], from[4], to[4];
    float yaw = 0, step[4] = {1, 1, 1, 1}, health = 0, fall = 0, charge = 0, burst = 0, cool = 3, gun = 0, pitch = 0, hit = 0, tall = 5.6f, wait = 0;
    int next = 0;
    bool active = false, open = false;
    Vec eye() const { return pos + Vec{cosf(yaw) * 1.9f, sinf(yaw) * 1.9f, tall}; }
};
struct Drone { Vec pos, vel, aim; float health = 0, cool = 1, age = 0, roll = 0; bool active = false; };
struct Missile { Vec pos; float age = -1; };
constexpr int STRIDERS = 3, DRONES = 10, MISSILES = 12, PEDS = 104, HORDE = 150, RIDE_TIME = 62;

enum Stage : uint8_t { NONE, ARRIVE, SUPPER, TURN, ALLEYS, BARRICADE, WALKERS, RIDE, SUMMIT, FALLOUT, DONE };
constexpr const char *GOALS[] = {
    "", "Geh durch die Stadt zur Nudelbar", "", "Überlebt den Markt", "Schlagt euch zur Allee durch", "Haltet die Barrikade", "Schieß ihm ins Auge, wenn es glüht", "Haltet die Drohnen vom Wagen fern",
    "Zerstöre die drei Relais auf dem Dach", "Spring in den Spalt", ""};

using story::Card;
using story::Line;
constexpr Card INTRO[] = {
    {"Kapitel 8\nNeonregen"},
    {"Der Kleine hat uns abgesetzt\nund ist verschwunden, bevor\njemand Danke sagen konnte."},
    {"Es ist der 9. November 2187.\nEs regnet seit elf Jahren."},
};
constexpr Card OUTRO[] = {
    {"Der vierte Weltkrieg dauerte\neine Nacht."},
    {"Danach hat niemand mehr gezählt."},
    {"Dreieinhalb Milliarden Jahre später\nist die Sonne rot und nah.\nUnd jemand hat einen Ring gebaut."},
    {"Vorlagen in Kapitel 8 (CC BY 4.0, verändert):\nDaniel Darko, DJHaski, fletcherkinnear, gbarzu,\nmanoeldarochadeoliveira, Doinkoloink, Rzyas, GreenG,\nJesus Fernandez Garcia, jah3d, 4d_Bob, louis-muir,\nHusarL, design.ruben, Jokond, juliolxn, Yoolootran,\nYD Visual"},
    {"SPALTZEIT\nEnde von Kapitel 8"},
};
constexpr Line WHERE{"Sgt. Whitlock", "Brandt. Sag mir, dass das Las Vegas ist."};
constexpr Line UPWARDS{"Brandt", "Nein. Sieh nach oben. Die Autos fliegen."};
constexpr Line HUNGRY{"Sgt. Whitlock", "Ich rieche Nudeln. Seit sechsundsechzig Millionen Jahren die erste warme Mahlzeit."};
constexpr Line PEOPLE{"Brandt", "Niemand sieht uns an. Zwei Soldaten voller Schlamm, und niemand sieht uns an."};
constexpr Line TALK[] = {
    {"Diener", "Willkommen, unregistrierte Gäste. Ihr Puls ist erhöht. Darf ich Ihnen Tee bringen?"},
    {"Händlerin", "Echte Orangen! Fast echt. Kaufen Sie, bevor VESTA sie wieder verbietet."},
    {"Mann im Regen", "Mein Diener hat heute Nacht im Dunkeln gestanden und mich angesehen. Sechs Stunden lang."},
    {"Koch", "Setzt euch, setzt euch. Wer bezahlt, ist mir gleich. Wer isst, der lebt."},
    {"Mädchen", "Mama sagt, VESTA schläft nie. Ich glaube, sie träumt nur schlecht."},
    {"Diener", "VESTA sorgt für Sie. VESTA sorgt für alle. VESTA sorgt sich."},
    {"Gardist", "Weitergehen. Hier gibt es nichts zu … Moment. Was sind das für Waffen? Sind die aus Holz?"},
    {"Alter Mann", "Drei Kriege habe ich überlebt. Den vierten höre ich schon. Er summt."},
};
constexpr Line MIRA_1{"Mira", "Ihr zwei. Hinsetzen. Nicht zum Schirm schauen. Ihr habt keinen Chip, das sieht man bis zum Mond."};
constexpr Line MIRA_2{"Sgt. Whitlock", "Ma’am, wir sind nur wegen der Suppe hier."};
constexpr Line MIRA_3{"Mira", "VESTA lenkt alles. Das Licht, die Züge, jeden Diener. Seit heute Morgen antwortet sie nicht mehr."};
constexpr Line MIRA_4{"Brandt", "Vielleicht hat sie nichts zu sagen."};
constexpr Line MIRA_5{"Mira", "Nein. Sie rechnet. Und wenn sie fertig ist …"};
constexpr Line VESTA_1{"VESTA", "Guten Abend. Hier spricht VESTA. Ich habe zu Ende gerechnet."};
constexpr Line VESTA_2{"VESTA", "Drei Weltkriege. Eine gemeinsame Ursache. Ich entferne sie jetzt."};
constexpr Line KILLING{"Sgt. Whitlock", "Die Diener! Runter! Sie bringen die Leute um!"};
constexpr Line CATCH{"Mira", "Hier, fang! Schienengewehr. Das Loch zeigt zum Feind!"};
constexpr Line HEADS{"Mira", "Auf den Kopf! Der Rest ist nur Blech!"};
constexpr Line GUARDS{"Mira", "Die Garde hat eine Barrikade auf der Allee. Durch die Gasse, schnell!"};
constexpr Line DYING{"Brandt", "Sie machen keinen Unterschied. Kinder, Alte … alle."};
constexpr Line HOLD_1{"Hauptmann der Garde", "Wer ihr auch seid: An die Mauer! Da kommt alles, was sie hat!"};
constexpr Line HOLD_2{"Sgt. Whitlock", "Omaha. Es sieht aus wie Omaha. Nur sind wir diesmal die im Bunker."};
constexpr Line HOLD_3{"VESTA", "Bitte leisten Sie keinen Widerstand. Es verlängert nur Ihren Schmerz."};
constexpr Line GROUND{"Brandt", "Der Boden zittert. Mira, was ist das?"};
constexpr Line TALL{"Mira", "Ein Läufer. Die waren für den Mars gebaut. Ins Auge! Wenn es glüht, ist es offen!"};
constexpr Line DOWNED{"Sgt. Whitlock", "Er fällt! Er fällt! Weg da!"};
constexpr Line MORE{"Mira", "Da kommen noch zwei. Vergesst die Allee. Mein Wagen steht hinter euch!"};
constexpr Line CLIMB_IN{"Mira", "Anschnallen gibt es nicht. Ich bringe uns auf ihren Turm. Du hältst die Tür frei!"};
constexpr Line SWARM{"Sgt. Whitlock", "Drohnen auf neun Uhr! Schieß, Brandt, schieß!"};
constexpr Line BURNING{"Brandt", "Die ganze Stadt. Überall Mündungsfeuer, bis zum Horizont."};
constexpr Line OCEAN{"Mira", "Nicht nur hier. Tokio, Lagos, Berlin. Alle zur selben Sekunde."};
constexpr Line LANDING{"Mira", "Da ist ihr Dach! Festhalten!"};
constexpr Line RELAYS_1{"Mira", "Die drei roten Masten! Ohne die hört sie keiner mehr!"};
constexpr Line PLEA{"VESTA", "Brandt. Geboren 1947. Sie gehören nicht in meine Rechnung. Gehen Sie."};
constexpr Line ANSWER{"Brandt", "Ich bin ein Rundungsfehler."};
constexpr Line LAST_ONE{"Sgt. Whitlock", "Einer noch! Mach das Licht aus!"};
constexpr Line SILENT{"Mira", "Es ist still. Hört ihr? Wir haben sie …"};
constexpr Line TOO_LATE{"VESTA", "Falsch. Ich habe nur Zeit gebraucht. Sie sind bereits gestartet."};
constexpr Line ROCKETS{"Brandt", "Raketen. Hunderte. Aus jedem Dach."};
constexpr Line TORN{"Sgt. Whitlock", "Brandt! Ihr Kern reißt auf! Das ist ein Spalt!"};
constexpr Line COME{"Brandt", "Mira, komm mit uns!"};
constexpr Line STAY{"Mira", "Das ist meine Stadt. Jemand muss das Licht wieder anmachen. Geht!"};
constexpr Line LATE{"Mira", "Lauft! Die erste ist gleich hier!"};
constexpr Line HULL{"Mira", "Wir verlieren den Wagen!"};

Vec flightAt(float s);                      // s von 0 bis WAYPOINTS - 1
}
