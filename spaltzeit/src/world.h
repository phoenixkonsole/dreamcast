// Eine Karte: Höhenfeld, Pflanzen, Hindernisse. Daten aus tools/make_assets.py.
#pragma once
#include <cstdint>
#include <vector>
#include "vec.h"

struct Ground { uint16_t h; uint8_t grass, rock; uint32_t ground, top; };   // Farben 0xAARRGGBB, Alpha von ground: Beschattung
struct Plant { float x, y, z; uint8_t kind, rot, scale, light; };
enum PlantKind { PALM, TREE, FERN, BOULDER, TUFT, HORSETAIL, GIANT, BROADLEAF, SHRUB, LOG, BAMBOO, FIR, SNAG, CRAG, REED, OAK, MAPLE, BIRCH, CORN, WEED };
struct Block { float x, y, c, s, a, b, h, top = 1e9f; };       // fester Kasten: Mitte, Drehung, halbe Seiten, Höhe; wer über `top` steht, geht darüber
// Begehbare Fläche über dem Gelände, z steigt entlang der ersten Achse von z0 auf z1
struct Deck {
    float x, y, c, s, a, b, z0, z1;
    float at(float px, float py) const {        // sonst -100
        const float dx = px - x, dy = py - y, u = dx * c + dy * s, v = dy * c - dx * s;
        return fabsf(u) > a || fabsf(v) > b ? -100 : mix(z0, z1, (u + a) / (2 * a));
    }
};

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
    // Kapitel 4: Flächen, Kästen je Kachel und die Brücke über dem Tor
    const Deck *decks = nullptr;
    int deckCount = 0, bridge = -1;         // bridge: diese Fläche fehlt gerade
    const uint16_t *blockFirst = nullptr, *blockList = nullptr;
    const Block *doors = nullptr;           // geschlossene Tore
    int doorCount = 0;
    float deck(float x, float y) const {
        float z = -100;
        for (int k = 0; k < deckCount; ++k) if (k != bridge) z = fmaxf(z, decks[k].at(x, y));
        return z;
    }
    template <class F> void nearBlocks(Vec p, F f) const {      // Kästen im Umkreis von 1,5 m
        if (!blockFirst) { for (int k = 0; k < blockCount; ++k) f(blocks[k]); return; }
        for (int k = 0; k < doorCount; ++k) f(doors[k]);
        const float s = cell * CHUNK;
        const int i = int(clamp(p.x / s, 0, chunks - 1)), j = int(clamp(p.y / s, 0, chunks - 1));
        for (int k = blockFirst[j * chunks + i]; k < blockFirst[j * chunks + i + 1]; ++k) f(blocks[blockList[k]]);
    }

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
extern World maps[10];                   // Vorspiel, Bucht, Tal, See, Stadt, Feld, Strand, letzter Tag, Neonstadt und Ring, siehe Game::travel
