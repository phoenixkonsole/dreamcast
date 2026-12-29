// Kapitel 6: die Landung in der Normandie. Boot, Strand, Ufermauer, Minenfeld,
// Graben und Geschützbunker. Orte und Texte; tools/make_shore.py liest die Zahlen hier ab.
#pragma once
#include <cstdint>
#include "story.h"
#include "vec.h"

namespace shore {
// Das Meer liegt bei kleinem y, der Strand steigt nach +y, dahinter steht der Hang
constexpr Vec SEA_START{240, -72}, BEACHED{240, 103.5f}, RAMP{240, 110}, BREACH{240, 216}, TORPEDO{218, 196};
constexpr Vec DROP{250, 243}, NEST{286, 289}, NEST_BACK{286, 295.5f}, GUN_AT{196, 315.6f}, DOOR{199, 326.5f}, CHARGE{198.2f, 317.6f}, RIFT{196, 319.6f}, MG{214, 336.6f};
constexpr float FLOOR = .22f, WATER_Y = 121, WALL_Y = 214, HALF = 5.4f;         // Boden im Boot; halbe Länge des Boots
constexpr float GUNNER_YAW = 1.5708f;
// Deckung auf dem Strand in der Reihenfolge des Wegs, jeweils auf der Seite zum Meer
constexpr Vec COVER[] = {{238, 121}, {232, 139.6f}, {245.6f, 147.4f}, {238, 166.6f}, {229.4f, 175.4f}, {242.6f, 182.4f}, {236, 197.6f}, {234, 212.6f}};
// Gasse durchs Minenfeld, Schlucht im Hang, dann der Graben
constexpr Vec PATH[] = {{240, 212}, {240, 220}, {244, 230}, {237, 241}, {246, 252}, {256, 262}, {261, 276}, {258, 289}, {261.25f, 302}, {261.25f, 306.25f}};
constexpr Vec TRENCH[] = {{261.25f, 306.25f}, {261.25f, 326.25f}, {225, 326.25f}, {218, 327}, {204, 330}, {199, 327.5f}, {199, 322}};
constexpr Vec SIDE[] = {{261.25f, 306.25f}, {284.5f, 306.25f}, {286, 296}};
constexpr Vec CRATER[] = {{232, 138}, {238, 166}, {236, 197}, {218, 196}, {252, 170}, {214, 160}, {222, 132}, {262, 142}, {200, 180}, {272, 186}, {184, 142}, {292, 156}, {160, 176}, {318, 142}, {340, 184}, {136, 150}, {110, 170}, {366, 160}, {216, 186}, {258, 200},
    {246, 236}, {222, 238}, {266, 232}, {230, 256}, {240, 292}, {222, 306}, {276, 316}, {246, 344}, {226, 356}, {202, 350}, {190, 372}, {236, 380}, {214, 392}, {258, 362}, {174, 340}};
constexpr Vec MINES[] = {{234, 224}, {247, 224}, {236, 232}, {251, 236}, {243, 245}, {231, 238}, {238, 251}, {252, 248}, {248, 259}, {228, 230}, {256, 228}, {262, 256}, {224, 246}, {232, 262}, {264, 243}, {240, 260}};
constexpr int PATHS = sizeof PATH / sizeof *PATH, TRENCHES = sizeof TRENCH / sizeof *TRENCH, COVERS = sizeof COVER / sizeof *COVER, CRATERS = sizeof CRATER / sizeof *CRATER, MINE_COUNT = sizeof MINES / sizeof *MINES;

enum Kind : uint8_t { HEDGEHOG, LOG, TANK, BAGS, SEAWALL, WIRE, PILLBOX, REVET, CASEMATE, CRATES, GUN, WRECKED, SIGN, POST, STEELGATE, KINDS };
struct Site { float x, y, yaw; int kind; };
constexpr Site SITES[] = {
    // Sperren und Panzer, von Hand auf dem Weg des Spielers
    {238, 123, 0.3f, 0}, {232, 141.6f, 0.9f, 0}, {224.2f, 199.4f, 0.5f, 0}, {246.5f, 151, 2.5f, 2}, {229.5f, 177, 1.1f, 0}, {243.5f, 186, 0.55f, 2}, {250, 131, 0.8f, 0}, {226, 150, 0.2f, 0},
    // Reihen von Panzersperren und Pfählen
    {67.34f, 115.59f, -1.4f, 1}, {84.07f, 119.98f, -1.68f, 1}, {103.34f, 114.54f, -1.33f, 1}, {126.31f, 115.4f, -1.64f, 1}, {147.23f, 117.26f, -1.4f, 1}, {164.36f, 117.5f, -1.48f, 1}, {182.05f, 114.89f, -1.46f, 1}, {201.79f, 114.06f, -1.37f, 1},
    {221.3f, 118.19f, -1.51f, 1}, {253.33f, 119.31f, -1.49f, 1}, {276.63f, 114.04f, -1.54f, 1}, {290.15f, 116.84f, -1.61f, 1}, {303.55f, 114.42f, -1.3f, 1}, {322, 115.51f, -1.47f, 1}, {341.06f, 115.48f, -1.7f, 1}, {357.52f, 115.79f, -1.7f, 1},
    {376.49f, 119.09f, -1.7f, 1}, {393.49f, 114.67f, -1.31f, 1}, {406.98f, 118.34f, -1.47f, 1}, {69, 128.33f, 1.59f, 0}, {84.32f, 129.1f, 0.89f, 0}, {102.3f, 128.15f, 1.63f, 0}, {114.4f, 125.8f, 0.13f, 0}, {128.41f, 128.48f, 0.83f, 0},
    {146.83f, 124.3f, 2.73f, 0}, {165.45f, 126.17f, 1.14f, 0}, {178.74f, 128.03f, 1.3f, 0}, {196.77f, 126.68f, 0.65f, 0}, {210.72f, 125.02f, 2.99f, 0}, {225.9f, 126.91f, 2.22f, 0}, {270.8f, 128.59f, 2.56f, 0}, {292.48f, 128.8f, 2.24f, 0},
    {304.67f, 124.03f, 1.98f, 0}, {320.83f, 129.97f, 0.88f, 0}, {341.51f, 126.62f, 2.51f, 0}, {348.84f, 128.51f, 1.8f, 0}, {371.77f, 126.35f, 1.64f, 0}, {386.19f, 129.23f, 1.93f, 0}, {402.46f, 124.79f, 2.58f, 0}, {69.04f, 141.42f, 0.06f, 0},
    {84.06f, 142.98f, 0.48f, 0}, {99.17f, 141.71f, 1.06f, 0}, {113.1f, 146.68f, 2.57f, 0}, {131.18f, 144.02f, 0.18f, 0}, {142.71f, 145.1f, 1.87f, 0}, {161.78f, 146.64f, 2.98f, 0}, {176.45f, 146.62f, 0.28f, 0}, {190.25f, 146.17f, 2.69f, 0},
    {205.94f, 144.32f, 0.33f, 0}, {256.75f, 144.44f, 1.64f, 0}, {276.6f, 143.21f, 2.13f, 0}, {299.84f, 143.7f, 1.65f, 0}, {311.99f, 146.12f, 0.94f, 0}, {324.27f, 143.97f, 2.49f, 0}, {346.68f, 146.12f, 0.45f, 0}, {361.9f, 144.84f, 0.17f, 0},
    {378.66f, 142.31f, 2.27f, 0}, {396.48f, 146.52f, 1.12f, 0}, {412.21f, 143.61f, 1.55f, 0}, {71.65f, 159.44f, 1.42f, 0}, {88.94f, 163.29f, 2.21f, 0}, {116.06f, 159.9f, 1.44f, 0}, {135, 160.35f, 1.91f, 0}, {155.1f, 160.98f, 1.54f, 0},
    {176.09f, 159.93f, 1.39f, 0}, {202.94f, 162.08f, 0.89f, 0}, {224.19f, 159.82f, 2.9f, 0}, {266.31f, 160.13f, 0.34f, 0}, {292.81f, 162.76f, 2.69f, 0}, {307.77f, 164.29f, 1.38f, 0}, {333.96f, 160.39f, 1.44f, 0}, {355.09f, 162.76f, 0.82f, 0},
    {377.96f, 159.37f, 2.63f, 0}, {402.49f, 160.06f, 0.64f, 0},
    // weitere Panzer und Boote
    {168, 158, 1.2f, 2}, {322, 170, 2, 2}, {196, 120, 1.4f, 11}, {296, 124, 1.75f, 11}, {120, 122, 1.62f, 11},
    // Ufermauer und Draht, je Stück 5 m; das Stück bei x = 240 sprengt der Spieler
    {150, 214, 0, 4}, {155, 214, 0, 4}, {160, 214, 0, 4}, {165, 214, 0, 4}, {170, 214, 0, 4}, {175, 214, 0, 4}, {180, 214, 0, 4}, {185, 214, 0, 4},
    {190, 214, 0, 4}, {195, 214, 0, 4}, {200, 214, 0, 4}, {205, 214, 0, 4}, {210, 214, 0, 4}, {215, 214, 0, 4}, {220, 214, 0, 4}, {225, 214, 0, 4},
    {230, 214, 0, 4}, {235, 214, 0, 4}, {245, 214, 0, 4}, {250, 214, 0, 4}, {255, 214, 0, 4}, {260, 214, 0, 4}, {265, 214, 0, 4}, {270, 214, 0, 4},
    {275, 214, 0, 4}, {280, 214, 0, 4}, {285, 214, 0, 4}, {290, 214, 0, 4}, {295, 214, 0, 4}, {300, 214, 0, 4}, {305, 214, 0, 4}, {310, 214, 0, 4},
    {315, 214, 0, 4}, {320, 214, 0, 4}, {325, 214, 0, 4}, {330, 214, 0, 4}, {170, 218.4f, 0, 5}, {175, 218.4f, 0, 5}, {180, 218.4f, 0, 5}, {185, 218.4f, 0, 5},
    {190, 218.4f, 0, 5}, {195, 218.4f, 0, 5}, {200, 218.4f, 0, 5}, {205, 218.4f, 0, 5}, {210, 218.4f, 0, 5}, {215, 218.4f, 0, 5}, {220, 218.4f, 0, 5}, {225, 218.4f, 0, 5},
    {230, 218.4f, 0, 5}, {235, 218.4f, 0, 5}, {245, 218.4f, 0, 5}, {250, 218.4f, 0, 5}, {255, 218.4f, 0, 5}, {260, 218.4f, 0, 5}, {265, 218.4f, 0, 5}, {270, 218.4f, 0, 5},
    {275, 218.4f, 0, 5}, {280, 218.4f, 0, 5}, {285, 218.4f, 0, 5}, {290, 218.4f, 0, 5}, {295, 218.4f, 0, 5}, {300, 218.4f, 0, 5}, {305, 218.4f, 0, 5}, {310, 218.4f, 0, 5},
    {315, 218.4f, 0, 5}, {240, 216, 0, 5},
    // Drahtverhaue auf dem Strand, dazwischen Lücken
    {219, 134.4f, 0.05f, 5}, {224, 134, -0.05f, 5}, {250.6f, 137.4f, 0.08f, 5}, {255.6f, 137.8f, 0.05f, 5}, {250.4f, 157, -0.06f, 5}, {255.4f, 156.7f, -0.05f, 5}, {217.6f, 168.4f, 0.03f, 5}, {222.6f, 168.6f, 0.04f, 5},
    {250, 174.4f, 0.06f, 5}, {255, 174.8f, 0.08f, 5}, {220, 191, -0.05f, 5}, {225, 190.7f, -0.04f, 5}, {250.6f, 194, 0.04f, 5}, {255.6f, 194.3f, 0.06f, 5},
    {126, 137.95f, -0.0f, 5}, {131, 136.8f, 0.02f, 5}, {136, 137.86f, -0.02f, 5}, {141, 135.68f, 0.04f, 5}, {161, 135.88f, 0.0f, 5}, {166, 135.57f, 0.01f, 5}, {171, 135.67f, 0.04f, 5}, {176, 137.98f, -0.02f, 5},
    {196, 137.92f, 0.04f, 5}, {201, 136.93f, -0.04f, 5}, {206, 137.21f, 0.05f, 5}, {211, 135.58f, 0.02f, 5}, {267, 138.11f, 0.05f, 5}, {272, 137.7f, 0.02f, 5}, {277, 138.17f, -0.06f, 5}, {282, 136.14f, -0.02f, 5},
    {302, 135.43f, 0.05f, 5}, {307, 135.46f, 0.02f, 5}, {312, 135.57f, -0.0f, 5}, {317, 137.09f, 0.04f, 5}, {337, 136.82f, 0.03f, 5}, {342, 137.27f, 0.05f, 5}, {347, 137.23f, -0.01f, 5}, {352, 135.48f, 0.06f, 5},
    {126, 158.39f, 0.03f, 5}, {131, 159.17f, -0.03f, 5}, {141, 157.24f, 0.05f, 5}, {161, 157.46f, 0.04f, 5}, {166, 156.96f, 0.02f, 5}, {171, 156.42f, 0.03f, 5}, {176, 158.48f, 0.03f, 5}, {196, 157.83f, -0.05f, 5},
    {201, 158.31f, -0.03f, 5}, {206, 159.1f, -0.03f, 5}, {211, 157.53f, 0.01f, 5}, {267, 158.46f, -0.0f, 5}, {272, 158.33f, -0.02f, 5}, {277, 158.25f, 0.02f, 5}, {307, 157.14f, -0.02f, 5}, {312, 156.98f, 0.04f, 5},
    {337, 157.81f, -0.01f, 5}, {342, 157.84f, 0.03f, 5}, {347, 158.81f, -0.02f, 5}, {126, 172.89f, -0.04f, 5}, {136, 173.39f, 0.03f, 5}, {156, 171.99f, -0.0f, 5}, {161, 171.81f, -0.04f, 5}, {166, 172.15f, -0.04f, 5},
    {171, 171.44f, -0.05f, 5}, {191, 173.45f, 0.05f, 5}, {196, 173.78f, -0.04f, 5}, {201, 172.92f, 0.01f, 5}, {267, 173.43f, 0.02f, 5}, {272, 172.99f, 0.05f, 5}, {297, 172.39f, -0.01f, 5}, {302, 172.3f, -0.05f, 5},
    {307, 172.67f, -0.03f, 5}, {332, 174.0f, -0.03f, 5}, {342, 174.09f, -0.06f, 5}, {347, 173.94f, 0.02f, 5}, {126, 192.85f, -0.04f, 5}, {131, 192.87f, 0.06f, 5}, {136, 194.13f, 0.02f, 5}, {141, 191.41f, 0.03f, 5},
    {161, 192.07f, -0.0f, 5}, {166, 191.41f, -0.05f, 5}, {171, 191.34f, 0.0f, 5}, {176, 193.19f, -0.04f, 5}, {196, 193.34f, -0.03f, 5}, {201, 193.59f, 0.05f, 5}, {206, 193.03f, -0.02f, 5}, {211, 192.1f, 0.03f, 5},
    {267, 193.06f, -0.02f, 5}, {272, 193.42f, -0.01f, 5}, {282, 192.23f, 0.03f, 5}, {302, 192.43f, -0.02f, 5}, {307, 192.66f, -0.04f, 5}, {312, 191.84f, -0.05f, 5}, {317, 193.86f, -0.05f, 5}, {337, 192.94f, -0.02f, 5},
    {342, 193.56f, 0.03f, 5}, {347, 193.59f, 0.05f, 5}, {352, 191.96f, 0.03f, 5},
    // Stahltore im flachen Wasser, weitere Panzersperren auf dem Weg
    {228, 119.6f, -1.5f, 14}, {247.5f, 119.2f, -1.65f, 14}, {209.5f, 117.8f, -1.5f, 14}, {263.5f, 118.4f, -1.6f, 14}, {283, 118, -1.5f, 14}, {190, 118.6f, -1.62f, 14}, {172.6f, 119, -1.5f, 14}, {311.5f, 118.3f, -1.6f, 14}, {331, 118.6f, -1.52f, 14}, {154.8f, 118.5f, -1.6f, 14}, {136.6f, 118.4f, -1.55f, 14}, {349, 118.7f, -1.6f, 14},
    {241.5f, 131.5f, 0.4f, 0}, {233.6f, 154.6f, 1.9f, 0}, {247.6f, 164.8f, 0.7f, 0}, {226.8f, 199.4f, 2.2f, 0}, {248, 201.5f, 0.9f, 0}, {236.6f, 186.8f, 1.4f, 0}, {217, 143, 2.6f, 0}, {262.6f, 150.6f, 0.5f, 0}, {214.5f, 176, 1.2f, 0}, {259.6f, 184.6f, 2.4f, 0}, {210.8f, 190.5f, 0.6f, 0}, {268.6f, 172.4f, 1.7f, 0},
    // Minenschilder am weißen Band
    {233, 225, -1.4f, 12}, {250, 233, -1.7f, 12}, {229, 246, -1.5f, 12}, {262, 250, -1.6f, 12}, {214, 232, -1.6f, 12}, {278, 238, -1.5f, 12},
    // Bunker an der Kante: Schießscharte zum Meer
    {205, 287, -1.57f, 6}, {286, 289, -1.57f, 6}, {140, 288, -1.57f, 6}, {348, 288, -1.57f, 6},
    // Schützengraben: Bretterwände je 5 m, die Schauseite nach -y bei Drehung 0
    {258.75f, 305, 1.57f, 7}, {258.75f, 310, 1.57f, 7}, {258.75f, 315, 1.57f, 7}, {258.75f, 320, 1.57f, 7}, {258.75f, 322.5f, 1.57f, 7}, {263.75f, 310, -1.57f, 7}, {263.75f, 315, -1.57f, 7}, {263.75f, 320, -1.57f, 7},
    {263.75f, 325, -1.57f, 7}, {260, 328.75f, 0, 7}, {255, 328.75f, 0, 7}, {250, 328.75f, 0, 7}, {245, 328.75f, 0, 7}, {240, 328.75f, 0, 7}, {235, 328.75f, 0, 7}, {230, 328.75f, 0, 7},
    {227.5f, 328.75f, 0, 7}, {255, 323.75f, 3.14f, 7}, {250, 323.75f, 3.14f, 7}, {245, 323.75f, 3.14f, 7}, {240, 323.75f, 3.14f, 7}, {235, 323.75f, 3.14f, 7}, {230, 323.75f, 3.14f, 7}, {227.5f, 323.75f, 3.14f, 7},
    {267.5f, 308.75f, 0, 7}, {272.5f, 308.75f, 0, 7}, {277.5f, 308.75f, 0, 7}, {282.5f, 308.75f, 0, 7}, {285, 308.75f, 0, 7}, {266.5f, 303.75f, 3.14f, 7}, {271.5f, 303.75f, 3.14f, 7}, {276.5f, 303.75f, 3.14f, 7},
    {288.75f, 306.25f, -1.57f, 7},
    // Geschützbunker
    {196, 318, -1.57f, 8}, {196, 315.6f, -1.57f, 10},
    // Sandsäcke: Nest für das erbeutete MG, Stellungen am Graben
    {208.2f, 338.6f, 0, 3}, {210.2f, 338.9f, 0.1f, 3}, {217.8f, 338.9f, -0.1f, 3}, {219.8f, 338.5f, 0, 3}, {206.9f, 337.2f, 1.3f, 3}, {221.2f, 337.1f, 1.8f, 3}, {212.2f, 339.2f, 0.05f, 3}, {214.1f, 339.3f, 0, 3},
    {215.9f, 339.2f, -0.05f, 3}, {252, 296.5f, 0.1f, 3}, {254, 296.8f, -0.05f, 3}, {268.5f, 296.6f, 0.05f, 3}, {270.4f, 296.3f, -0.1f, 3}, {240, 300, 0.1f, 3}, {242, 300.2f, 0, 3}, {282, 299, 0.4f, 3},
    {236, 316, 0.2f, 3}, {238, 316.2f, -0.1f, 3}, {226, 331.6f, 1.5f, 3}, {203, 331, 0.2f, 3}, {205, 331.2f, 0, 3}, {246, 333, 0.1f, 3}, {248, 333.2f, 0, 3},
    // Kisten
    {217.4f, 335.6f, 0.4f, 9}, {200.5f, 322.6f, 0.2f, 9}, {191.4f, 321.8f, 1.2f, 9}, {266, 310.6f, 0.1f, 9}, {233, 330.6f, 0.3f, 9}, {290, 297, 0.8f, 9}, {224, 205, 0.5f, 9}, {258, 207, 1, 9},
    // Zaunpfähle auf der Wiese
    {176, 358.6f, 0.1f, 13}, {182, 359.2f, 0, 13}, {188, 358.3f, 0.6f, 13}, {194, 358.9f, 0.5f, 13}, {200, 358, 0.4f, 13}, {206, 358.6f, 0.3f, 13}, {212, 359.2f, 0.2f, 13}, {218, 358.3f, 0.1f, 13},
    {224, 358.9f, 0, 13}, {230, 358, 0.6f, 13}, {236, 358.6f, 0.5f, 13}, {242, 359.2f, 0.4f, 13}, {248, 358.3f, 0.3f, 13}, {254, 358.9f, 0.2f, 13},
};
constexpr int SITE_COUNT = sizeof SITES / sizeof *SITES;

enum Stage : uint8_t { NONE, BOAT, LANDING, BEACH, WALL, BLOW, GAP, TRENCHES_, BUNKER, BATTERY, FUSE, HOLD, OPEN, DONE };
constexpr const char *GOALS[] = {
    "", "Omaha Beach, 6. Juni 1944", "Raus aus dem Boot!", "Von Deckung zu Deckung bis zur Ufermauer", "Hol die Sprengladung am Strand", "Zurück in Deckung!",
    "Durch das Minenfeld, bleib am weißen Band", "Stürme den Graben", "Spreng das MG-Nest", "Nimm den Geschützbunker", "Raus hier, gleich fliegt alles in die Luft!",
    "Halte die Stellung am erbeuteten MG", "In den Spalt", ""};

constexpr int BOATS = 11, NESTS = 4, CREW = 26, GIS = BOATS * CREW, GRENADIERS = 96, FOUNTS = 10;      // Boot 0 trägt den Spieler
struct Boat { Vec pos; float yaw = 0, ramp = 0, clock = 0, start = 0, sink = 0; bool doomed = false; uint8_t out = 0, state = 0; };        // ramp: 0 zu, 1 liegt; state: 0 fährt an, 1 liegt am Strand, 2 fährt zurück
struct Nest { Vec at; float yaw = 0, cool = 0; bool alive = true; };
struct Fount { Vec pos; float age = 9, size = 1; bool wet = false; };       // Einschlag: Säule aus Sand oder Wasser
constexpr int SPURTS = 28, TRAILS = 14, CHUNKS = 12, DOGS = 4;
struct Spurt { Vec pos; float age = 9; bool wet = false; };                 // Einschlag einer einzelnen Kugel
struct Trail { Vec a, b; float age = 9; };                                  // Kugel unter Wasser, zieht Blasen hinter sich her
struct Chunk { Vec pos, vel; float turn = 0, age = 99; uint8_t kind = 0; bool still = false; };      // abgerissen: 0 Bein, 1 Arm, 2 Gewehr
struct Dog { Vec pos; float yaw = 0, speed = 0, phase = 0, fall = 0, health = 0, cool = 0, wait = 0, leap = 0, side = 1, stuck = 0; bool active = false; };
constexpr float FLIGHT = .7f, RISE = 4.9f, SURFACE = 6.3f, THROWN = 4.3f;     // Sturz über Bord: Eintauchen, Auftauchen; Zeit bis dahin
constexpr Vec DEEP{244.6f, 106.2f}, OUT_AT{243.4f, 110.8f};                  // tiefes Loch neben dem Boot; hier fasst der Spieler wieder Fuß
struct Shell { Vec at; float fuse = -1; };                                  // Werfergranate, pfeift vorher
enum Arm : uint8_t { M16, GARAND, THOMPSON, PLASMA, RAIL, PULSE, SENTRY };
struct Gun { int clip; float pace, reload, wide, power; };
constexpr Gun ARMS[] = {{20, .14f, 1.7f, .022f, 34}, {8, .27f, 1.9f, .012f, 78}, {30, .085f, 2.1f, .034f, 36}, {40, .12f, 1.6f, .018f, 24}, {45, .11f, 1.7f, .016f, 34}, {36, .10f, 1.5f, .016f, 38}, {90, .062f, 2.4f, .020f, 52}};

using story::Card;
using story::Line;
constexpr Card INTRO[] = {
    {"Kapitel 6\nDer Strand"},
    {"Vor der Küste der Normandie.\nDer 6. Juni 1944, kurz nach halb sieben."},
    {"Dreißig Mann in einer Kiste aus Sperrholz.\nZwei davon gehören nicht hierher."},
};
constexpr Card OUTRO[] = {
    {"An diesem Tag fielen an diesem Strand\nmehr als zweitausend Mann.\nWir haben überlebt. Wieder."},
    {"Dann ist es heiß.\nFarne. Harz. Fauliges Wasser.\nDiesen Geruch kennen wir."},
    {"Wir sind zurück, wo alles anfing.\nNur stehen jetzt zwei Sonnen am Himmel."},
    {"Eine davon wird größer."},
    {"Vorlagen in Kapitel 6 (CC BY 4.0, verändert):\nHerdyn, Armored Wave, Raymond, Tactical_Beard,\nL. Virolainen, Danya, Killian_Delias,\nKelisei Ventura, mudroljub, avhatar,\nPaleo Modelist"},
    {"SPALTZEIT\nEnde von Kapitel 6"},
};
constexpr Line PRAYER{"Pfc. Weiss", "Der Herr ist mein Hirte, mir wird nichts mangeln … mir wird nichts mangeln …"};
constexpr Line WHERE{"Brandt", "Whitlock. Die Helme. Die Boote. Das ist die Normandie."};
constexpr Line FATHER{"Sgt. Whitlock", "Mein Vater war hier. Er hat nie davon erzählt. Kein einziges Wort."};
constexpr Line RIFLES{"Lt. Callahan", "Ihr zwei! Wo sind eure Gewehre? Nehmt die von Harris und Boyd, die brauchen sie nicht mehr."};
constexpr Line ORDERS{"Lt. Callahan", "Eine Minute! Raus und weg von der Rampe! Nicht stehen bleiben! Wer am Wasser liegen bleibt, stirbt!"};
constexpr Line CLOSE{"Bootsführer", "Dreißig Sekunden! Gott mit euch!"};
constexpr Line GATE{"Lt. Callahan", "Rampe!"};
constexpr Line OUT{"Sgt. Whitlock", "Nicht nach vorn! Über die Seite, Brandt! Über die Seite!"};
constexpr Line ASHORE{"Sgt. Whitlock", "Brandt! Atmen! Du lebst! Und jetzt raus aus dem Wasser!"};
constexpr Line TORN{"Sgt. Whitlock", "Sieh nicht hin! Du kannst ihnen nicht helfen! Weiter!"};
constexpr Line HOUNDS{"Cpl. Moreno", "Hunde! Sie hetzen die Hunde auf uns!"};
constexpr Line HEDGES{"Sgt. Whitlock", "Hinter die Sperren! Von da nehmen wir das nächste Loch!"};
constexpr Line BELT{"Sgt. Whitlock", "Er lädt nach! Jetzt! Lauf!"};
constexpr Line DOWN{"Sgt. Whitlock", "Er hat dich! Runter!"};
constexpr Line MORTAR{"Sgt. Whitlock", "Granatwerfer! Nicht liegen bleiben!"};
constexpr Line HALFWAY{"Sgt. Whitlock", "Die Hälfte. Sieh nicht nach hinten, Brandt. Sieh nach vorn."};
constexpr Line SHELTER{"Cpl. Moreno", "Hier rüber! An die Mauer! Kopf runter!"};
constexpr Line PIONEER{"Cpl. Moreno", "Der Draht! Unser Pionier liegt da draußen, dreißig Meter links. Er hat die Bangalore bei sich!"};
constexpr Line FETCHED{"Cpl. Moreno", "Er hat sie! Gebt ihm Feuerschutz! Schieb das Ding unter den Draht!"};
constexpr Line FIRE_HOLE{"Cpl. Moreno", "Achtung, Sprengung! Köpfe runter!"};
constexpr Line THROUGH{"Cpl. Moreno", "Der Draht ist offen! Los, los, los! Bleibt am weißen Band!"};
constexpr Line MINED{"Sgt. Whitlock", "Minen, Brandt! Wie damals auf dem Pfad. Tritt nur, wo das Band liegt."};
constexpr Line CHATTER{"Cpl. Moreno", "Schützen oben an der Schlucht!"};
constexpr Line TOMMY{"Sgt. Whitlock", "Nimm die Thompson. Im Graben ist sie mehr wert als das Gewehr."};
constexpr Line DITCH{"Sgt. Whitlock", "Der Graben! Rein da, bevor sie sich sammeln!"};
constexpr Line SATCHEL{"Cpl. Moreno", "Das MG rechts mäht die Jungs am Strand noch immer nieder. Leg ihm die Ladung an die Tür!"};
constexpr Line PLACED{"Sgt. Whitlock", "Liegt! Weg da!"};
constexpr Line SILENCED{"Cpl. Moreno", "Das Nest ist still! Sie kommen durch! Seht euch das an, sie kommen durch!"};
constexpr Line VIOLET{"Sgt. Whitlock", "Links, der große Bunker. Siehst du das Licht in der Scharte? Das ist kein Mündungsfeuer."};
constexpr Line FALK{"Leutnant Falk", "Nicht schießen! Hört ihr das nicht? Es brüllt. Seit drei Nächten brüllt es da drin."};
constexpr Line FALK2{"Leutnant Falk", "Wenn das Geschütz fällt, geht es ganz auf. Das lasse ich nicht zu!"};
constexpr Line SPIKE{"Sgt. Whitlock", "Die Ladung an den Verschluss, dann raus!"};
constexpr Line BLAST{"Sgt. Whitlock", "Gegenangriff! Von der Hecke! An das MG, Brandt, ich halte die Seite!"};
constexpr Line GROWS{"Sgt. Whitlock", "Der Spalt wächst. Er braucht noch Zeit. Und wir auch."};
constexpr Line FLANKED{"Sgt. Whitlock", "Links! Sie laufen durch die Trichter!"};
constexpr Line PLANES{"Cpl. Moreno", "Jabos! Unsere! Köpfe runter!"};
constexpr Line READY_{"Sgt. Whitlock", "Er ist offen. Hör mal. Das kenne ich. Das haben wir schon einmal gehört."};
constexpr Line THANKS{"Cpl. Moreno", "He, ihr zwei! Zu welcher Kompanie gehört ihr überhaupt?"};
}
