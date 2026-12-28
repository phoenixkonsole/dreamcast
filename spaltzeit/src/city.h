// Kapitel 4: Camelot. Stadtplan, Ablauf und Texte; tools/make_city.py liest die
// Zahlen hier ab und baut daraus Gelände, Häuser, Mauern und Licht.
#pragma once
#include <cstdint>
#include "story.h"
#include "vec.h"

struct Block;
struct Deck;

namespace city {
// Stadtmauer als Vieleck, die Südmauer (erste Kante) ist begehbar
constexpr Vec WALL[] = {{84, 98}, {204, 98}, {214, 176}, {200, 250}, {88, 250}, {74, 176}};
constexpr Vec GATE{144, 98}, KEEP_GATE{146, 204}, MARKET{146, 158}, YARD{160, 226}, RIFT{176, 230}, TOWER{186, 236};
constexpr float WALK = 6, THICK = 1.7f, DROP = 204;            // Höhe des Wehrgangs über dem Boden, halbe Mauerdicke, Südrand der Burg
// Halle: lange Achse nach Osten, dort ist die Tür. Mitte, halbe Seiten
constexpr Vec HALL{118, 230}, HALL_SIZE{15, 8.5f}, TABLE{121, 230}, SEAT{106.5f, 230};
constexpr Vec CHURCH{178, 134}, CHURCH_SIZE{10, 5.5f};         // Tür nach Westen
constexpr Vec SMITHY{121, 128}, TAVERN{163, 164};
constexpr Vec TREBUCHET[] = {{96, 26}, {124, 18}, {164, 18}, {192, 26}};
constexpr int TREBUCHETS = sizeof TREBUCHET / sizeof *TREBUCHET;
constexpr Vec STAIR[] = {{121, 100.9f}, {167, 100.9f}};        // Fuß der Treppen innen an der Südmauer, sie steigen zum Tor hin
constexpr Vec LADDER[] = {{104, 96.2f}, {128, 96.2f}, {159, 96.2f}, {184, 96.2f}};
constexpr int LADDERS = sizeof LADDER / sizeof *LADDER;

// Straßen: Linienzüge, je Punkt x, y und Breite; eine Breite von 0 beendet den Zug
struct Node { float x, y, wide; };
constexpr Node STREETS[] = {
    {144, 60, 7}, {144, 98, 6}, {144, 114, 7}, {138, 130, 7}, {145, 148, 7}, {0, 0, 0},                 // vom Feld durch das Tor zum Markt
    {149, 168, 6}, {154, 182, 6}, {147, 196, 6}, {146, 210, 6}, {0, 0, 0},                              // zur Burg hinauf
    {92, 107, 4.4f}, {144, 107, 5}, {197, 107, 4.4f}, {0, 0, 0},                                        // Mauergasse
    {144, 112, 4}, {160, 116, 3.6f}, {166, 130, 3.4f}, {160, 146, 3.6f}, {156, 152, 4}, {0, 0, 0},      // Gerbergasse
    {166, 130, 3.4f}, {166, 134, 3.4f}, {0, 0, 0},
    {197, 107, 4}, {196, 128, 3.4f}, {192, 146, 3.4f}, {176, 152, 3.6f}, {160, 158, 4}, {0, 0, 0},      // Ostgasse an der Kirche vorbei
    {160, 116, 3.4f}, {178, 119, 3.2f}, {196, 120, 3.4f}, {0, 0, 0},
    {140, 118, 4}, {127, 119, 5}, {108, 122, 3.6f}, {98, 138, 3.4f}, {102, 154, 3.6f}, {118, 160, 3.8f}, {134, 159, 4.4f}, {0, 0, 0},        // Schmiedegasse
    {92, 107, 4}, {94, 122, 3.2f}, {98, 138, 3.2f}, {0, 0, 0},
    {127, 119, 3.6f}, {122, 138, 3.2f}, {128, 150, 3.2f}, {134, 154, 4}, {0, 0, 0},
    {102, 154, 3.4f}, {100, 176, 3.4f}, {114, 192, 3.4f}, {132, 196, 3.6f}, {147, 196, 4}, {0, 0, 0},   // Webergasse
    {118, 160, 3.2f}, {122, 178, 3.2f}, {114, 192, 3.2f}, {0, 0, 0},
    {192, 146, 3.4f}, {194, 168, 3.4f}, {184, 190, 3.4f}, {164, 194, 3.6f}, {147, 196, 4}, {0, 0, 0},   // Küfergasse
    {160, 160, 3.4f}, {176, 172, 3.4f}, {184, 190, 3.4f}, {0, 0, 0},
};
constexpr int STREET_NODES = sizeof STREETS / sizeof *STREETS;
struct Square { float x, y, r; };
constexpr Square SQUARES[] = {{146, 158, 14}, {144, 104, 7}, {121, 128, 7}, {98, 138, 5}, {178, 172, 5.5f}, {166, 134, 5}, {122, 178, 5}};      // Plätze

enum Kind : uint8_t { STALL, HAYCART, ANVIL, BRAZIER, THRONE, CHANDELIER, WELL, BARRELS, CRATES, BENCH, BANNER, TROUGH, WOODPILE, KINDS };
struct Site { float x, y, yaw; int kind; };
constexpr Site SITES[] = {
    {139, 165, -.9f, 0}, {155.5f, 163, 3.6f, 0}, {137, 153, .8f, 0}, {151, 149.5f, 1.9f, 0}, {158.3f, 156, 3.0f, 0},
    {146, 159, .3f, 6}, {98, 138, .2f, 6}, {178.5f, 173, .2f, 6},
    {141, 151, .7f, 7}, {135.2f, 157.6f, 1.2f, 8}, {150.5f, 168.6f, .4f, 7}, {157, 167, 2.2f, 8}, {142.5f, 169.5f, .2f, 9},
    {119.3f, 128.5f, 2.2f, 2}, {123.6f, 131.6f, .4f, 7}, {116.6f, 125.4f, 1.8f, 12}, {126, 126, 2.8f, 1}, {118.4f, 131.6f, .2f, 11},
    {139.4f, 103.5f, .4f, 3}, {148.6f, 103.5f, .4f, 3}, {150, 109.6f, 1.6f, 8}, {137, 105, .2f, 8},
    {141, 201.4f, 0, 3}, {151, 201.4f, 0, 3}, {140.4f, 206.8f, 0, 3}, {151.6f, 206.8f, 0, 3},
    {136, 226.8f, 0, 3}, {136, 233.2f, 0, 3},
    {106.5f, 230, 0, 4}, {121, 230, 0, 5}, {111, 230, 0, 5},
    {180, 168, 2.6f, 1}, {174.5f, 175.5f, .6f, 7}, {168.4f, 137.6f, .5f, 8}, {163.5f, 137.4f, .2f, 9}, {124.6f, 180.6f, .9f, 12}, {119, 175, 1.2f, 7}, {101, 134.6f, 2, 8},
    {104.5f, 107.6f, .2f, 7}, {182, 106, 1.4f, 1}, {191, 106.4f, .3f, 12}, {112, 105.6f, 1.5f, 8},
    {170, 210, 1.2f, 1}, {192, 214, .3f, 8}, {150, 240, .3f, 12}, {100, 211, .4f, 7}, {112, 212, 0, 11}, {166, 246, .2f, 8},
    {157, 219, 0, 3}, {171, 219, 0, 3}, {163, 238, 0, 3}, {180, 224, 0, 3}, {150.5f, 229, 0, 3}, {190, 243, 0, 3},
    {156, 211.5f, 1.4f, 8}, {183, 212, .8f, 12}, {197, 226, 1.5f, 1}, {160, 243, .2f, 9}, {174, 243, .1f, 7}, {144.5f, 235, .4f, 6}, {193, 220, 2.2f, 7},
    {140.6f, 86, 0, 3}, {147.4f, 86, 0, 3}, {140.6f, 72, 0, 3}, {147.4f, 72, 0, 3},
};
constexpr int SITE_COUNT = sizeof SITES / sizeof *SITES;

// Weg, den Artus vorausgeht
constexpr Vec PATH[] = {{144, 82}, {144, 98}, {144, 112}, {138.5f, 129}, {141, 146}, {139.5f, 158}, {148, 172}, {153, 182}, {147, 196}, {146, 210}, {140, 226}, {134, 230}, {127, 230}};
constexpr int PATHS = sizeof PATH / sizeof *PATH;
// Was man unterwegs hört, wenn man stehen bleibt: Ort und Reichweite, siehe TALK
struct Talk { float x, y, reach; };
constexpr Talk TALKS[] = {{144, 92, 5}, {121, 128, 8}, {146, 158, 7}, {166, 135, 5}, {178, 172, 6}, {98, 138, 6}, {150, 176, 5}, {150, 210, 6}};
constexpr int TALK_COUNT = sizeof TALKS / sizeof *TALKS;

// Leute: Anfang und Ende ihres Wegs, Frau oder Mann
struct Walker { float x, y, u, v; bool woman; };
constexpr Walker FOLK[] = {
    {141, 108, 142, 124, 0}, {146.5f, 116, 142, 138, 1}, {142.6f, 161.5f, 150, 162.5f, 1}, {149, 155, 142, 154, 0}, {154, 160, 154, 153, 1}, {137.6f, 162, 137, 156, 0},
    {120.6f, 126.6f, 120.6f, 126.6f, 0}, {124, 122, 108, 123, 1}, {99.5f, 141, 101.5f, 152, 0}, {165, 128, 162, 143, 1}, {176.5f, 170, 170, 167, 0}, {180, 175, 184, 187, 1},
    {151, 174, 153, 187, 0}, {148, 192, 138, 196, 1}, {122, 176, 121, 164, 1}, {158, 212, 176, 216, 0},
};
constexpr int FOLKS = sizeof FOLK / sizeof *FOLK;

// Was beim Sturm in der Stadt brennt: Ort und Höhe über dem Boden
struct Lamp { float x, y, z; };
constexpr Lamp BURNT[] = {{136, 138, 5}, {150.5f, 140, 7}, {139, 165, .8f}, {155.5f, 163, .8f}, {131, 147, 6}, {158, 175, 7}, {146, 188, 6}, {137, 153, .7f}, {160, 188, 8}, {126, 126, .8f}, {150, 120, 7}, {136, 116, 7}, {152, 160, .3f}, {143, 178, 7}};
constexpr int BURNTS = sizeof BURNT / sizeof *BURNT, SIDE = 192;
constexpr float CELLS = 1.5f;

enum Stage : uint8_t { NONE, ARRIVE, FEAST, ALARM, RAMPART, BREACH, STREET, COURT, MERLIN, DONE };
constexpr const char *GOALS[] = {
    "", "Folge Artus durch die Stadt zur Halle", "", "Lauf zurück zur Südmauer!", "Halte die Mauer", "Zurück zum Markt, haltet sie auf!", "Hinauf zur Burg!", "Besiege Mabon", "Geh durch den Spalt", ""};

using story::Card;
using story::Line;
constexpr Card INTRO[] = {
    {"Kapitel 4\nCamelot"},
    {"Eine Stunde Fußmarsch durch den Schnee.\nDann Mauern, höher als jeder Baum."},
};
constexpr Card OUTRO[] = {
    {"Merlin sagt, der Spalt suche sich\nseine Zeiten selbst.\nEr halte ihn nur offen."},
    {"Kein Schnee mehr. Nasses Gras,\nMorgennebel, der Geruch von Pulver.\nIrgendwo schlägt eine Trommel."},
    {"„Rotröcke“, sagt Whitlock.\n„Brandt … das da drüben sind Rotröcke.“"},
    {"Vorlagen in Kapitel 4 (CC BY 4.0, verändert):\nDJMaesen, carmenpaloma, jubabuba2512,\niedalton, Cyril43, 3D_Kod, m4rcu5j4ck50n,\npersnetto, Matt LeMoine, matthew.baldini\nMauern und Pflaster: Poly Haven (CC0)"},
    {"SPALTZEIT\nEnde von Kapitel 4"},
};
constexpr Line WELCOME{"Artus", "Öffnet das Tor! Diese beiden standen auf dem Eis neben mir."};
constexpr Line WOW{"Sgt. Whitlock", "Heiliger … Brandt, das ist eine ganze Stadt."};
constexpr Line LEAD{"Artus", "Seht euch um, wenn ihr wollt. Ich warte. In der Halle brennt ein Feuer für euch."};
constexpr Line TALK[] = {
    {"Torwache", "Fremde in grünem Tuch? Wenn der König sagt, sie sind Freunde, dann sind sie es."},
    {"Schmied", "Drei Nächte hämmern wir jetzt. Der König rüstet, und keiner sagt, gegen wen."},
    {"Marktfrau", "Kauft Brot, solange es welches gibt! Im Nordturm brennt wieder das violette Licht."},
    {"Küster", "Gestern waren sechs Gräber offen. Von innen."},
    {"Fuhrmann", "Aus dem Süden kommt kein Wagen mehr. Kein einziger."},
    {"Alte Frau", "Mabon hat früher Kinder geheilt. Jetzt grüßt er nicht einmal mehr die Lebenden."},
    {"Bettler", "Der alte Merlin ist fort. Seitdem friert es, Herr. Seitdem friert es."},
    {"Burgwache", "Die Halle ist links. Der Turm rechts ist verboten. Befehl des Hofzauberers."},
};
constexpr Line TABLE_1{"Artus", "Setzt euch. An diesem Tisch gibt es kein oben und kein unten."};
constexpr Line TABLE_2{"Sgt. Whitlock", "Ein Stuhl ist leer."};
constexpr Line TABLE_3{"Artus", "Mabons Stuhl. Mein Hofzauberer. Er war seit der Schlacht nicht mehr hier."};
constexpr Line TABLE_4{"Artus", "Morcants Männer liegen unter dem Eis. Wer sollte uns heute noch …"};
constexpr Line BELL{"Wache", "Feuer auf der Südmauer! Sie kommen über das Feld! Herr … es sind die Ertrunkenen!"};
constexpr Line RUSH{"Artus", "Auf die Mauer! Alle auf die Mauer!"};
constexpr Line INCOMING{"Sgt. Whitlock", "Die werfen mit Feuer! Kopf runter und weiter!"};
constexpr Line SEEN{"Brandt", "Das sind Hunderte. Und keiner von denen atmet."};
constexpr Line LADDER_UP{"Artus", "Leitern! Lasst keinen herüber!"};
constexpr Line HOLD{"Sgt. Whitlock", "Links von dir, Brandt! Da kommt der Nächste hoch!"};
constexpr Line VOICE{"Mabon", "Camelot. Ich habe eure Toten geweckt. Jetzt hole ich euch dazu."};
constexpr Line GATE_GONE{"Artus", "Das Tor! Zurück zum Markt! Lasst die Mauer!"};
constexpr Line STAND{"Artus", "Hier! Zwischen den Ständen! Hier halten wir sie!"};
constexpr Line BURNS{"Sgt. Whitlock", "Die ganze verdammte Straße brennt!"};
constexpr Line FALL_BACK{"Artus", "Es sind zu viele. Hinauf zur Burg! Ich schließe hinter euch!"};
constexpr Line GREETING{"Mabon", "Der Junge aus der falschen Zeit. Du riechst nach dem Spalt."};
constexpr Line MIRROR{"Artus", "Sein Feuer prallt ab! Heb den Schild im letzten Moment und wirf es zurück!"};
constexpr Line RISE{"Mabon", "Steht auf! Alle!"};
constexpr Line ENOUGH{"Mabon", "Genug. Knie."};
constexpr Line STAFF{"Merlin", "Nein, Mabon. Heute kniet hier keiner."};
constexpr Line GONE{"Mabon", "Alter Mann! Du warst tot! Ich habe dich …"};
constexpr Line AFTER{"Merlin", "Er hat den Spalt geöffnet, um Tote zu holen. Euch hat er dabei mitgerissen."};
constexpr Line WAY{"Merlin", "Ich kann euch nicht nach Hause schicken. Nur weiter. Manchmal ist das derselbe Weg."};
constexpr Line FAREWELL{"Artus", "Dein Platz am Tisch bleibt frei, Brandt."};
constexpr Line GO{"Sgt. Whitlock", "Ich hatte mich gerade an das Bett gewöhnt. Los, bevor er zugeht."};

// Aus city.dat: feste Kästen, begehbare Flächen und das Wegenetz
struct Plan {
    const Block *block = nullptr;
    const Deck *deck = nullptr;
    const uint16_t *first = nullptr, *list = nullptr;      // Kästen je Kachel der Karte
    const uint8_t *open = nullptr;                         // je Zelle: 1 begehbar
    int blocks = 0, decks = 0;
    bool load(const uint8_t *data, size_t size);
};
extern Plan plan, plans[3];              // plan gilt gerade; plans: Camelot, die Neonstadt aus Kapitel 8 und der Ring aus Kapitel 9
}
