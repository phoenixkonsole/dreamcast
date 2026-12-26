// Kapitel 5: Unabhängigkeitskrieg. Eine Farm im Herbstnebel, eine Steinmauer und
// zwei Heere in Linie. Orte und Texte; tools/make_war.py liest die Zahlen hier ab.
#pragma once
#include <cstdint>
#include "story.h"
#include "vec.h"

namespace war {
constexpr Vec START{150, 66}, CORN{158, 142}, FARM{170, 166}, CHEST{173.5f, 181}, WALL{172, 192};
constexpr Vec HILL{292, 284}, PIECE{284, 291}, PIECE2{291, 296}, FOOT{236, 236};
constexpr Vec BRIDGE{180, 345}, SQUARE{186, 396}, CHURCH{190, 424}, RIFT{190, 419};
constexpr float DECK = 4;                // so hoch liegt der Belag im Netz der Brücke
constexpr float WALL_Y = 200, CREEK_Y = 345, FIELD_X = 176;
// Landstraße, auf der am Anfang die Rotröcke ziehen; Weg durchs Maisfeld; Weg durch den Wald auf den Hügel; Dorfstraße
constexpr Vec ROAD[] = {{10, 112}, {60, 116}, {110, 111}, {170, 115}, {230, 108}, {300, 118}, {380, 110}, {470, 116}};
constexpr Vec PATH[] = {{150, 66}, {148, 92}, {154, 112}, {158, 142}, {168, 157}, {171, 178}};
constexpr Vec FLANK[] = {{215, 193}, {240, 190}, {262, 205}, {275, 228}, {282, 252}, {287, 272}};
constexpr Vec LANE[] = {{180, 312}, {180, 345}, {182, 368}, {186, 392}, {190, 412}};
constexpr int FLANKS = sizeof FLANK / sizeof *FLANK, LANES = sizeof LANE / sizeof *LANE;

enum Kind : uint8_t { FARMHOUSE, BARN, HOUSE, CHURCH_, BRIDGE_, STONEWALL, FENCE, HAY, CART5, CANNON, CRATES, FLAG_US, FLAG_UK, CAMP5, LOGS5, KINDS };
struct Site { float x, y, yaw; int kind; };
constexpr Site SITES[] = {
    {160, 168, 0, 0}, {190, 160, 1.45f, 1},
    // Steinmauer, je Stück 6 m; zwei Lücken
    {131, 199.5f, .05f, 5}, {137, 200, .02f, 5}, {143, 200.2f, 0, 5}, {149, 200, -.03f, 5}, {155, 200, .02f, 5}, {161, 200.1f, 0, 5}, {167, 200, -.02f, 5}, {173, 200, .03f, 5},
    {179, 200.1f, 0, 5}, {185, 200, -.02f, 5}, {195, 200, .02f, 5}, {201, 200, 0, 5}, {207, 199.8f, -.05f, 5}, {213, 199.4f, -.08f, 5},
    {127.6f, 196.8f, 1.5f, 5}, {127.2f, 191, 1.6f, 5},
    // Zäune um Mais und Hof
    {135, 122, .02f, 6}, {138.2f, 122, 0, 6}, {141.4f, 122, -.02f, 6}, {144.6f, 122, .02f, 6}, {164, 122, 0, 6}, {167.2f, 122, .03f, 6}, {170.4f, 122.1f, 0, 6}, {173.6f, 122, -.03f, 6}, {176.8f, 122, 0, 6},
    {200, 176, 1.5f, 6}, {200, 179.2f, 1.6f, 6}, {200, 182.4f, 1.55f, 6}, {146, 180, .0f, 6}, {142.8f, 180, .04f, 6},
    {180, 176, .3f, 7}, {181.6f, 177.8f, 1.2f, 7}, {199, 170, .1f, 7}, {200.6f, 168, .9f, 7}, {150, 191, .5f, 7}, {164, 193.4f, .1f, 7}, {189.8f, 194, 1.6f, 7}, {206, 193, .2f, 7},
    {177, 171, 2.2f, 8}, {212, 186, .4f, 8},
    {174.6f, 182, .3f, 10}, {155, 188.6f, .2f, 10}, {186, 188, 1.1f, 10},
    {170, 196.5f, 1.57f, 11}, {204, 195.5f, 1.57f, 11},
    // britische Batterie auf dem Hügel
    {284, 291, 3.4f, 9}, {291, 296, 3.1f, 9}, {292, 289, .4f, 10}, {294.5f, 286, 1.2f, 10}, {298, 292, 0, 12}, {300, 283, 2.6f, 13}, {304, 290, 2.9f, 13}, {287, 283, .4f, 14}, {279, 286, 1.0f, 14},
    // Bach, Brücke und Dorf
    {180, 345, 0, 4}, {166, 372, .1f, 2}, {204, 374, 1.6f, 2}, {158, 392, 1.5f, 2}, {214, 394, 1.62f, 2}, {162, 412, .05f, 2}, {220, 414, 1.5f, 1},
    {190, 424, -1.5708f, 3}, {150, 374, .2f, 0},
    {196, 384, 1.1f, 8}, {178, 386, .5f, 7}, {177, 387.7f, 1.5f, 7}, {199, 400, .2f, 7}, {174, 402, .4f, 10}, {202, 408, 1.2f, 10}, {181, 414, 1.57f, 12}, {199, 414, 1.57f, 12},
    {174, 364, .1f, 6}, {170.8f, 364, 0, 6}, {190, 364, 0, 6}, {193.2f, 364, .05f, 6}, {196.4f, 364, 0, 6},
    // auf dem Feld zurückgelassen
    {150, 246, 2.4f, 8}, {206, 262, .7f, 14}, {164, 276, 1.2f, 14}, {214, 300, .3f, 7}, {146, 304, .3f, 7}, {196, 322, .8f, 7},
};
constexpr int SITE_COUNT = sizeof SITES / sizeof *SITES;

enum Stage : uint8_t { NONE, WAKE, MUSTER, HOLD, WOODS, BATTERY, GUNS, ADVANCE, VILLAGE, POWDER, DONE };
constexpr const char *GOALS[] = {
    "", "Schleich dich ungesehen durch den Mais zur Farm", "Nimm die Muskete von der Kiste", "Halte die Steinmauer", "Durch den Wald auf den Hügel",
    "Nimm die britischen Kanonen", "Brich die Linie mit der Kanone", "Rücke mit der Linie vor bis über die Brücke", "Stell den Colonel im Dorf", "Weg von der Kirche!", ""};

// Kompanien: je MEN Mann in RANKS Gliedern, das Fußvolk auf dem Feld
constexpr int COMPANIES = 7, MEN = 60, RANKS = 3, FILES = MEN / RANKS;
enum Order : uint8_t { GONE, STAND, MARCH, READY, PRESENT, FIRE, LOAD, ROUT };

constexpr float RELOAD_TIME = 4.2f;         // so lange lädt der Spieler

struct Company {
    Vec pos, goal;                      // Mitte des ersten Glieds
    float yaw = 0, clock = 0, pace = 1.7f, broken = 0;
    Order order = GONE;
    bool ours = false, engaged = false, fired = false;
    int start = 0, left = 0;            // Mann am Anfang und jetzt
};
struct Bank { Vec pos; float age = 99, life = 16, size = 4; };      // Pulverdampf, zieht mit dem Wind

using story::Card;
using story::Line;
constexpr Card INTRO[] = {
    {"Kapitel 5\nRauch und Musketen"},
    {"Nordamerika.\nEin Morgen im Oktober 1777."},
    {"Merlin hat den Spalt geöffnet.\nWohin er führt, hat er nicht gesagt."},
};
constexpr Card OUTRO[] = {
    {"Der Rauch schließt sich hinter uns.\nIn den Geschichtsbüchern steht\nüber dieses Dorf kein Wort."},
    {"Diesmal riecht es nach Diesel.\nUnd nach Salzwasser."},
    {"Vor uns ist eine Stahlwand.\nHinter uns betet jemand auf Englisch.\nDann fällt die Rampe."},
    {"Vorlagen in Kapitel 5 (CC BY 4.0, verändert):\nThrillDaWill, Andy Woodhead, massive-graphisme,\nRaphael Escamilla, andrewriddle, adam127,\nadamnordgren, Akshat, evolveduk, atrodler,\ngilles.schaeck, GAIA"},
    {"SPALTZEIT\nEnde von Kapitel 5"},
};
constexpr Line FOG{"Sgt. Whitlock", "Brandt. Unten bleiben. Hörst du das? Trommeln."};
constexpr Line COATS{"Brandt", "Rote Röcke. Musketen. Whitlock, das ist die Revolution."};
constexpr Line KNOW{"Sgt. Whitlock", "Dann wissen wir wenigstens, auf welcher Seite wir geboren sind. Durch den Mais, geduckt."};
constexpr Line SEEN{"Rotrock", "Da ist jemand im Mais! Feuer!"};
constexpr Line PASSWORD{"Captain Reed", "Halt! Keinen Schritt! … Was in Gottes Namen tragt ihr da?"};
constexpr Line HANDS{"Captain Reed", "Mir gleich. Ich habe vierzig Bauern und eine Mauer. Könnt ihr schießen? Nehmt euch eine Muskete."};
constexpr Line ADA{"Ada", "Heute Nacht stand ein violettes Licht über der Kirche im Dorf. Der Colonel hat Wachen davorgestellt."};
constexpr Line LIGHT{"Sgt. Whitlock", "Merlin hatte recht. Er sucht sich die Zeiten selbst. Immer die mit den meisten Toten."};
constexpr Line ONE{"Captain Reed", "Ein Schuss, dann laden! Zielt tief, und zieht den Kopf ein, wenn sie anlegen!"};
constexpr Line COME{"Captain Reed", "Da kommen sie. Niemand schießt, bevor sie stehen!"};
constexpr Line HALT{"Britischer Offizier", "Kompanie, halt! Fertig!"};
constexpr Line PRESENT_{"Britischer Offizier", "Legt an!"};
constexpr Line DUCK{"Captain Reed", "Runter! Hinter die Mauer!"};
constexpr Line LEADER{"Captain Reed", "Der Offizier liegt! Jetzt wissen sie nicht mehr, wann sie schießen sollen!"};
constexpr Line STEEL{"Captain Reed", "Bajonette! Sie kommen über die Mauer!"};
constexpr Line BROKE{"Captain Reed", "Sie weichen! Laden, sie kommen wieder!"};
constexpr Line SHELLS{"Captain Reed", "Kanonen auf dem Hügel! Das hält die Mauer nicht aus!"};
constexpr Line GO{"Captain Reed", "Ihr zwei! Durch den Wald und in ihre Flanke. Bringt diese Kanonen zum Schweigen!"};
constexpr Line WOODSMEN{"Sgt. Whitlock", "Lustig, Brandt. Diesmal sind wir die im Wald."};
constexpr Line CREW{"Sgt. Whitlock", "Da oben. Zwei Geschütze und die Mannschaft. Leise bis zum Rand, dann los."};
constexpr Line OURS_NOW{"Sgt. Whitlock", "Die gehört jetzt uns. Ich lade, du zielst. Dreh sie auf die Linie!"};
constexpr Line LOADED{"Sgt. Whitlock", "Geladen!"};
constexpr Line CLIMBERS{"Sgt. Whitlock", "Sie kommen den Hügel hoch! Weg vom Geschütz!"};
constexpr Line CHEERS{"Captain Reed", "Die Linie bricht! Ganze Front, vorwärts! Trommler, schlagt zum Angriff!"};
constexpr Line STEADY{"Captain Reed", "Schließt die Lücken! Im Schritt bleiben, dicht zusammen!"};
constexpr Line HORSE{"Captain Reed", "Dragoner von links! Bajonette hoch!"};
constexpr Line ACROSS{"Captain Reed", "Über die Brücke! Treibt sie ins Dorf!"};
constexpr Line CHURCHED{"Ada", "Der Colonel ist an der Kirche. Dort liegt sein ganzes Pulver!"};
constexpr Line COLONEL{"Colonel Ashcombe", "Wenn der König dieses Licht nicht bekommt, bekommt es niemand. Die Lunte!"};
constexpr Line FUSE{"Sgt. Whitlock", "Das Pulver brennt! Lauf, Brandt! Lauf!"};
constexpr Line OPEN{"Sgt. Whitlock", "Da. Mitten im Feuer. Hörst du das auch? Motoren. Und Wellen."};
constexpr Line FAREWELL{"Captain Reed", "Wer seid ihr? … Schon gut. Geht. Ich habe nichts gesehen."};
}
