// Eine Karte: Höhenfeld, Pflanzen, Hindernisse. Daten aus tools/make_assets.py.
#pragma once
#include <cstdint>
#include <vector>
#include "vec.h"

struct Ground { uint16_t h; uint8_t grass, rock; uint32_t ground, top; };   // Farben 0xAARRGGBB, Alpha von ground: Beschattung
struct Plant { float x, y, z; uint8_t kind, rot, scale, light; };
enum PlantKind { PALM, TREE, FERN, BOULDER, TUFT, HORSETAIL, GIANT, BROADLEAF, SHRUB, LOG, BAMBOO, FIR, SNAG, CRAG, REED };
struct Block { float x, y, c, s, a, b, h; };        // fester Kasten: Mitte, Drehung, halbe Seiten, Höhe

// Stufenpyramide mit einer Treppe auf der Seite nach -y. Sie liegt auf dem
// Gelände und zählt für alle Figuren als Boden.
struct Mound {
    float x, y, base, top, height; int tiers; float stair, foot, ground;
    float half(int k) const { return base - (base - top) * k / (tiers - 1); }
    float slope() const { return height / (y - top - foot); }
    float at(float px, float py) const;     // Höhe über dem Meer, sonst -100
};

struct Lid { float cracks = 0; const float *at = nullptr; };       // dünnes Eis, siehe Game::crackAt

struct World {
    Lid lid;
    static constexpr int CHUNK = 8;
    uint32_t n = 0, chunks = 0;
    float cell = 1;
    const Ground *ground = nullptr;
    const uint32_t *first = nullptr;
    const Plant *plants = nullptr;
    const Block *blocks = nullptr;
    int blockCount = 0;
    const Mound *mound = nullptr;

    bool load(const uint8_t *data, size_t size);
    float vertex(int i, int j) const { return ground[j * (n + 1) + i].h * (1 / 512.f) - 16; }
    float height(float x, float y) const;
    float land(float x, float y) const;     // nur das Gelände
    bool onMound(float x, float y) const { return mound && fabsf(x - mound->x) < mound->base + 1.5f && y > mound->foot - 1.5f && y < mound->y + mound->base + 1.5f; }
    // Kommt jemand, der bei `from` steht, einen kleinen Schritt weiter nach `to`?
    bool passable(Vec from, Vec to) const;
    // Steckt der Punkt im Boden, in einem Stamm oder in einem Bau? Für Pfeile.
    bool solid(Vec p) const;
    Vec normal(float x, float y) const;
    // Schiebt einen Kreis aus Stämmen, Felsen und Bauten.
    void push(Vec &p, float radius) const;
    // Farn oder Gras in der Nähe, in dem man sich ducken kann
    bool cover(Vec p) const;
    // Erster Treffer auf Boden oder Stamm, sonst `range`
    float trace(Vec from, Vec dir, float range) const;
};
extern World world;                      // die Karte, auf der gerade gespielt wird
extern World maps[4];                    // Vorspiel, Bucht, Tal und See, siehe Game::travel
