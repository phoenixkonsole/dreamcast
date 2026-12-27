// Kapitel 9: Der Ring. Stadtplan, Ablauf und Texte; tools/make_ring.py liest die
// Zahlen hier ab und baut daraus Boden, Häuser, Gärten und Licht.
#pragma once
#include <cstdint>
#include "story.h"
#include "vec.h"

namespace ring {
// Freie Flächen als Rechtecke auf dem Raster von 1,5 m. kind: 0 Allee, 1 Gasse, 2 Platz, 3 Garten, 4 Kanal, 5 Treppe und Halle
struct Street { float x0, y0, x1, y1; int kind; };
constexpr Street STREETS[] = {
    {111, 18, 177, 66, 3},                  // Garten, dort kommen sie an
    {132, 66, 156, 150, 0},                 // Allee nach Norden
    {108, 150, 180, 210, 2},                // Platz
    {117, 210, 171, 222, 5},                // Treppe
    {111, 222, 177, 240, 5},                // Vorhalle
    {60, 84, 132, 93, 1}, {156, 84, 228, 93, 1},        // Quergassen
    {60, 93, 70.5f, 183, 1}, {217.5f, 93, 228, 183, 1},
    {60, 172.5f, 108, 183, 1}, {180, 172.5f, 228, 183, 1},
    {70.5f, 93, 132, 114, 4}, {156, 93, 217.5f, 114, 4},      // Kanal, unter der Allee hindurch
    {84, 129, 132, 136.5f, 1}, {156, 129, 204, 136.5f, 1},    // Gassen, die zum Kanal hin enden
    {84, 114, 91.5f, 129, 1}, {196.5f, 114, 204, 129, 1},
    {237, 237, 267, 267, 2},                // Grube, liegt für sich
};
constexpr int STREET_COUNT = sizeof STREETS / sizeof *STREETS;
constexpr float SOIL = 2, TERRACE = 6;      // Höhe der Stadt und der Halle
constexpr Vec START{144, 30}, RIFT{144, 25}, STATUE{144, 184}, KEEPER{144, 177.5f}, SPEAKER{144, 223.5f}, BRIDGE{144, 105};
constexpr float RISE = 210, CREST = 222;      // Treppe von y RISE bis CREST
constexpr Vec BARRICADE{144, 119}, SECOND{144, 164}, STAND{144, 217}, PIT{252, 252};
constexpr Vec SENTRY[] = {{138, 119.5f}, {150, 119.5f}, {136, 225}};        // Geschütze: wer dahinter steht, feuert damit
constexpr int SENTRIES = 3;
constexpr float PIT_R = 13.5f;

constexpr Vec NODES[] = {{144, 40}, {144, 60}, {144, 88.5f}, {144, 105}, {144, 133}, {144, 156}, {66, 88.5f}, {222, 88.5f}, {66, 177}, {222, 177}, {114, 177}, {174, 177}, {126, 200}, {162, 200}, {126, 160}, {162, 160}, {120, 30}, {168, 30}, {120, 56}, {168, 56},
                         {88, 133}, {200, 133}, {88, 112}, {200, 112}, {129, 112}, {159, 112}};
constexpr int NODE_COUNT = sizeof NODES / sizeof *NODES;
struct Link { uint8_t a, b; float half; };
constexpr Link LINKS[] = {{0, 1, 5}, {1, 2, 9}, {2, 3, 9}, {3, 4, 9}, {4, 5, 9}, {2, 6, 3}, {2, 7, 3}, {6, 8, 3.6f}, {7, 9, 3.6f}, {8, 10, 3.6f}, {9, 11, 3.6f}, {10, 14, 5}, {10, 12, 5}, {11, 15, 5}, {11, 13, 5}, {5, 14, 4}, {5, 15, 4},
                          {12, 13, 5}, {16, 18, 4}, {17, 19, 4}, {18, 1, 3}, {19, 1, 3}, {0, 16, 3}, {0, 17, 3}, {4, 20, 2.6f}, {4, 21, 2.6f}, {20, 22, 2.4f}, {21, 23, 2.4f}, {22, 24, .7f}, {23, 25, .7f}};
constexpr int LINK_COUNT = sizeof LINKS / sizeof *LINKS;

enum Kind : uint8_t { LAMP, BENCH, PLANTER, FOUNTAIN, PERGOLA, COLUMN, OBELISK, SHIELD, STALL, KINDS };       // SHIELD: Schutzwand der Barrikaden
struct Site { float x, y, yaw; int kind; };
constexpr Site SITES[] = {
    // Garten: Becken, Lauben, Bänke
    {126, 42, 0, FOUNTAIN}, {162, 42, 0, FOUNTAIN}, {144, 50, 0, PERGOLA}, {118, 24, 0, OBELISK}, {170, 24, 0, OBELISK}, {118, 60, 0, OBELISK}, {170, 60, 0, OBELISK},
    {134, 36, 1.5708f, BENCH}, {154, 36, 1.5708f, BENCH}, {134, 58, 0, BENCH}, {154, 58, 0, BENCH},
    // Allee: Pflanzkübel und Leuchten in zwei Reihen
    {137, 72, 0, LAMP}, {151, 72, 0, LAMP}, {137, 80, 0, PLANTER}, {151, 80, 0, PLANTER}, {137, 97, 0, LAMP}, {151, 97, 0, LAMP}, {137, 113, 0, LAMP}, {151, 113, 0, LAMP}, {137, 126, 0, PLANTER}, {151, 126, 0, PLANTER}, {137, 142, 0, LAMP}, {151, 142, 0, LAMP},
    // Platz
    {116, 158, 0, COLUMN}, {116, 166, 0, COLUMN}, {116, 190, 0, COLUMN}, {116, 198, 0, COLUMN}, {172, 158, 0, COLUMN}, {172, 166, 0, COLUMN}, {172, 190, 0, COLUMN}, {172, 198, 0, COLUMN},
    {129, 172, 0, FOUNTAIN}, {159, 172, 0, FOUNTAIN}, {129, 194, 0, PLANTER}, {159, 194, 0, PLANTER}, {124, 184, 1.5708f, BENCH}, {164, 184, 1.5708f, BENCH}, {135, 158, 0, PLANTER}, {153, 158, 0, PLANTER}, {122, 206, 0, LAMP}, {166, 206, 0, LAMP},
    // Gassen: Marktstände, Bänke, Leuchten
    {118, 91.4f, 3.1416f, STALL}, {104, 85.6f, 0, STALL}, {90, 91.4f, 3.1416f, STALL}, {74, 85.6f, 0, PLANTER}, {170, 85.6f, 0, STALL}, {184, 91.4f, 3.1416f, STALL}, {200, 85.6f, 0, STALL}, {214, 91.4f, 0, PLANTER},
    {62, 110, 1.5708f, BENCH}, {68.6f, 128, 0, PLANTER}, {62, 150, 0, LAMP}, {69, 164, 0, LAMP}, {226, 110, 1.5708f, BENCH}, {219.4f, 128, 0, PLANTER}, {226, 150, 0, LAMP}, {219, 164, 0, LAMP}, {82, 174, 0, PLANTER}, {96, 181.4f, 0, LAMP}, {206, 174, 0, PLANTER}, {192, 181.4f, 0, LAMP},
    // erste Linie auf der Allee, zweite vor dem Platz, dritte auf der Treppe; der Feind kommt von Süden
    {133.6f, 117, 0, SHIELD}, {141, 116.6f, 0, SHIELD}, {147, 116.6f, 0, SHIELD}, {154.4f, 117, 0, SHIELD}, {135.2f, 122.8f, .3f, SHIELD}, {152.8f, 122.8f, -.3f, SHIELD},
    {133.8f, 152, 0, SHIELD}, {141.2f, 153, 0, SHIELD}, {146.8f, 153, 0, SHIELD}, {154.2f, 152, 0, SHIELD},
    {136, 209.6f, 0, SHIELD}, {140, 210.2f, 0, SHIELD}, {148, 210.2f, 0, SHIELD}, {152, 209.6f, 0, SHIELD},
};
constexpr int SITE_COUNT = sizeof SITES / sizeof *SITES;

struct Talk { float x, y, reach; };
constexpr Talk TALKS[] = {{144, 48, 7}, {144, 70, 7}, {118, 88.5f, 7}, {170, 88.5f, 7}, {144, 104, 6}, {144, 134, 7}, {130, 166, 7}, {158, 166, 7}};
constexpr int TALK_COUNT = sizeof TALKS / sizeof *TALKS;

// Alle, die nicht mit Namen auftreten: Bürger, beide Heere, die Fremden. Steht neben Game::extra.
struct Unit {
    enum Kind : uint8_t { MAN, WOMAN, WARD, RIM, IMP, WARDEN, BEAST, SHEPHERD } kind = MAN;       // die ersten vier sind auch Soldier::look
    uint8_t link = 0;
    bool back = false, scared = false, taken = false;      // taken: wird abgeführt
    short mark = -1;                    // Ziel in extra, sonst -1 keins, -2 der Spieler, -3 Whitlock
    float side = 0, wait = 0, cool = 0, health = 0, think = 0, yaw = 0, flash = 0, leap = 0;
    bool alien() const { return kind >= IMP; }
    bool armed() const { return kind == WARD || kind == RIM; }
};
constexpr int UNITS = 300, CIVIL = 96, KEEPER_ = 0, TALIS = 1, VEYD = 2, KESH = 3;      // Namen: Plätze in Game::foe
// Gleiter der Fremden: bringen Nachschub, holen Käfige ab
struct Glider { Vec pos, to; float yaw = 0, age = 0, wait = 0; bool active = false, full = false; };
constexpr int GLIDERS = 6;

enum Stage : uint8_t { NONE, ARRIVE, COUNCIL, REVOLT, FRONT, TORN, LINE1, LINE2, STEPS, CHAINS, ARENA, DONE };
constexpr const char *GOALS[] = {
    "", "Geh über die Allee zum Platz", "", "Überlebt den Aufstand", "Durch die Gassen zur Brücke", "", "Haltet die Allee", "Haltet den Eingang zum Platz", "Haltet die Treppe, so lange ihr könnt", "", "", ""};
constexpr float SHOT_AT = 40, SKY_AT = 5, TORN_TIME = 40, LINE1_TIME = 80, LINE2_TIME = 62, LAST_WORDS = 48, CHAIN_TIME = 58, PIT_TIME = 40;

using story::Card;
using story::Line;
constexpr Card INTRO[] = {
    {"Kapitel 9\nDer Ring"},
    {"Dreieinhalb Milliarden Jahre nach uns.\nDie Sonne ist rot geworden\nund hat ihre Kinder verschlungen."},
    {"Was von den Menschen übrig ist,\nlebt auf einem Band aus Stahl und Gärten.\nEs hat keinen Anfang und kein Ende."},
};
constexpr Card OUTRO[] = {
    {"GAME OVER"},
    {"Diese Reise hat ein Ende."},
    {"@Die Treppe hielt\n%d Minuten und %02d Sekunden.\nNiemand hat es aufgeschrieben."},
    {"Vorlagen in Kapitel 9 (CC BY 4.0, verändert):\nDM-913, tnnv, deecube1,\nBatuhan13, seangorman, nofaced3d,\nGetDeadEntertainment, Scarecrow_original"},
    {"SPALTZEIT\nvom Dschungel bis zum Ring"},
    {"Danke fürs Spielen."},
};
constexpr Line WHERE{"Sgt. Whitlock", "Brandt … der Horizont. Er biegt sich nach oben."};
constexpr Line ARCH{"Brandt", "Das ist kein Himmel. Das ist Boden. Er geht über uns hinweg und kommt hinter uns wieder herunter."};
constexpr Line PEACE{"Sgt. Whitlock", "Kein Schuss. Kein Rauch. Hörst du das? Wasser. Kinderlachen. Ich traue dem nicht."};
constexpr Line TALK[] = {
    {"Gärtnerin", "Vorsicht, der Rasen ist jünger als ihr. Der Boden darunter ist älter als die Berge."},
    {"Bürger", "Seht nicht zu lange hinein. Früher war sie gelb, sagen die Lieder."},
    {"Händler", "Brot vom Rand! Solange der Rand noch Licht bekommt. Ihr versteht schon."},
    {"Frau vom Rand", "Bei uns ist es seit vier Jahren Nacht. Hier blühen Kirschen."},
    {"Bürger", "Die Brücke hält seit zwei Milliarden Jahren. Nur wir halten nicht."},
    {"Ratsgardist", "Heute spricht der Rat. Waffen bleiben gesenkt. Alle Waffen."},
    {"Mann vom Rand", "Wir sind zu Fuß gekommen. Achthundert Tage. Sie werden uns anhören müssen."},
    {"Ratsgardist", "Der Hüter wartet an der Statue. Er sagt, er kennt euch."},
};
constexpr Line KEEPER_1{"Merlin", "Brandt. Whitlock. Ihr kommt spät. Um dreieinhalb Milliarden Jahre."};
constexpr Line KEEPER_2{"Sgt. Whitlock", "Der Alte! Das ist unmöglich. Artus’ Zauberer!"};
constexpr Line KEEPER_3{"Merlin", "Ich habe Camelot begraben und eure Welt danach. Man nennt mich hier den Hüter. Ich erinnere mich, damit es jemand tut."};
constexpr Line VEYD_1{"Ratsherr Veyd", "Bürger des Rings! Die Sonne stirbt. Ihr Licht reicht noch für die Hälfte von uns."};
constexpr Line VEYD_2{"Ratsherr Veyd", "Der Rat hat entschieden. Heute Nacht wird der Rand abgeschaltet."};
constexpr Line KESH_1{"Kesh vom Rand", "Vierhundert Millionen Menschen, Veyd! Du schaltest Menschen ab!"};
constexpr Line KEEPER_4{"Merlin", "Ich habe diesen Satz schon einmal gehört. Immer kurz davor."};
constexpr Line FIRED{"Sgt. Whitlock", "Runter! Sie haben ihn erschossen!"};
constexpr Line TALIS_1{"Hauptfrau Talis", "Garde, zu mir! Ihr zwei! Könnt ihr damit umgehen? Dann nehmt!"};
constexpr Line WHO{"Sgt. Whitlock", "Auf wen schießen wir, Brandt? Auf wen?"};
constexpr Line NOBODY{"Brandt", "Auf den, der auf uns schießt. Mehr weiß ich auch nicht."};
constexpr Line SAME{"Brandt", "Sie sehen alle gleich aus, wenn die Helme ab sind."};
constexpr Line TO_BRIDGE{"Hauptfrau Talis", "Kesh sammelt seine Leute auf der Brücke. Durch die Gassen! Wenn sie fällt, fällt die Stadt!"};
constexpr Line BROTHERS{"Sgt. Whitlock", "Bürgerkrieg. Ich dachte, den hätten wir hinter uns."};
constexpr Line SKY{"Brandt", "Aufhören! Hört auf! Seht nach oben!"};
constexpr Line KNOWN{"Sgt. Whitlock", "Dieses Loch kenne ich. Und dieses Schiff auch."};
constexpr Line FOLLOWED{"Merlin", "Sie sind euch gefolgt. Durch jeden Spalt, den ihr offen gelassen habt."};
constexpr Line HUNGER{"Merlin", "Damals sammelten sie Tiere. Jetzt sammeln sie uns."};
constexpr Line TRUCE_1{"Kesh vom Rand", "Talis. Morgen bringe ich dich um. Heute nicht."};
constexpr Line TRUCE_2{"Hauptfrau Talis", "Einverstanden. Schilde hoch! Alle! Rand und Rat, eine Linie!"};
constexpr Line GUNS{"Hauptfrau Talis", "An die Geschütze! Brandt, stell dich dahinter, es gehorcht dir!"};
constexpr Line BEASTS{"Sgt. Whitlock", "Was sind das für Viecher? Die haben sie abgerichtet!"};
constexpr Line TAKEN{"Brandt", "Sie töten sie nicht. Sie schleppen sie weg. Lebend."};
constexpr Line BREAK_1{"Hauptfrau Talis", "Die Allee ist verloren! Zurück zum Platz! Zurück!"};
constexpr Line GIANT{"Kesh vom Rand", "Der Große da treibt sie an! Schießt auf den Hirten!"};
constexpr Line KESH_2{"Kesh vom Rand", "Geht! Ich halte sie hier. Sagt dem Rand … sagt ihnen, es war hell."};
constexpr Line BREAK_2{"Hauptfrau Talis", "Auf die Treppe! Weiter zurück können wir nicht!"};
constexpr Line KEEPER_5{"Merlin", "Ich kann keinen Spalt mehr öffnen, Brandt. Es gibt kein Danach mehr, in das er führen könnte."};
constexpr Line ENDLESS{"Brandt", "Es werden nicht weniger. Whitlock, es werden nicht weniger."};
constexpr Line LAST_1{"Sgt. Whitlock", "Erinnerst du dich an das Dorf, Brandt? Den ersten Abend? Ich hätte gern … nur einmal … den Fluss gesehen."};
constexpr Line LAST_2{"Brandt", "Whitlock! Whitlock, steh auf!"};
constexpr Line LAST_3{"Merlin", "Es genügt. Ihr habt länger gehalten als alle vor euch."};
constexpr Line CAUGHT{"Brandt", "Sie schießen nicht. Sie nehmen mir nur das Gewehr weg. Fast sanft."};
constexpr Line CHAIN_1{"Kesh vom Rand", "Nicht hinsehen. Wer stehen bleibt, kommt in die Käfige."};
constexpr Line CHAIN_2{"Brandt", "Die Alten zuerst. Dann die, die weinen. Der Rest soll arbeiten."};
constexpr Line CHAIN_3{"Brandt", "Den da kenne ich. Den Kleinen vom Steuer. Er schaut mich an."};
constexpr Line CHAIN_4{"Brandt", "Dann schaut er weg."};
constexpr Line PIT_1{"Brandt", "Unter Tribünen riecht es überall gleich."};
constexpr Line PIT_2{"Brandt", "Whitlock hätte jetzt etwas gesagt. Etwas mit Rekruten."};
constexpr Line PIT_3{"Brandt", "Ich bin 1947 geboren. In Ohio. Dort gab es einen Fluss."};
}
