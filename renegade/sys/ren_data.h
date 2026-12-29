// The files of tools/convert.py in memory.
#pragma once
#include "ren_math.h"
#include <cstddef>
#include <cstdio>

constexpr float kStep = 1 / 100.f;          // of the points of the level (tools/level.py, SCALE)
constexpr uint16_t kNone = 0xffff;

enum { KIND_OPAQUE, KIND_TEST, KIND_BLEND, KIND_ADD, KIND_FILTER };
enum { TWO_SIDED = 1, MIPMAPS = 2, CLAMPED = 4, ENVIRONMENT = 8 };
enum { NEAR = 1, FAR = 2 };                 // of a surface: only seen from nearby; points in steps of four
enum { FLASH = 1 };                         // of a part of a model

struct Texture { uint32_t offset, bytes; uint16_t size; uint8_t format, mipmaps; };
struct Material { uint16_t texture; uint8_t kind, flags; float scroll[2]; };
struct Surface { int16_t at[3]; uint16_t radius; uint32_t vertex, index; uint16_t vertices, indexes, material, light; uint8_t owner, flags; uint16_t layer; };
struct Vertex { float p[3], uv[2], light[2]; uint32_t argb; };       // metres; a line of the cache
struct Triangle { uint16_t corner[3]; uint8_t flags, owner; };
struct Node { int16_t low[3], high[3]; uint16_t next, count; uint32_t first; };
struct Ways { int16_t x, y, wide, deep, pad, goals; uint32_t places; };
struct Place { int16_t p[3]; uint8_t links, room; };

struct Model { char name[20]; uint16_t tree, part, parts, pad; float scale, reach; };
struct Part { uint16_t material, flags; uint32_t vertex, index; uint16_t vertices, indexes, run, runs; };
struct Run { uint16_t bone, vertices; };
struct ModelVertex { int16_t p[3], uv[2]; int8_t n[4]; uint16_t colour; };
struct Tree { uint16_t pivot, pivots; };
struct Pivot { int16_t parent; uint16_t pad; Vec move; Quat turn; };
struct Anim { char name[20]; uint16_t tree, frames, track, tracks; float rate; };
struct Track { uint8_t pivot, turn; uint16_t frames; uint32_t key; };

struct Weapon {
    char name[20];
    int16_t held, own, hands[4], gun[4];    // models; animations: idle, fire, reload, enter
    int16_t style, clip, most, warhead, fireSound, reloadSound;
    float reload, rate, damage, range, speed, gravity, spread, count, fuse;
    float blastRadius, blastDamage, homing;  // homing: radians a second
    int32_t blastWarhead;
    Vec offset;
    float iconUv[4];
    uint16_t icon;
    int16_t missile;
};
struct Soldier { char name[20]; int16_t team, weapon, price, hands, model[4]; float health, armour, speed; };
struct Vehicle {                            // bones: -1 without
    char name[20];
    int16_t team, price, weapon, second, model[3], turret, barrel, muzzle[2], muzzle2[2], wheels, wheel[8], tracked, skin, shield, sounds[3], anim, seats;
    float health, armour, turning, low, high, speed, push, turn, worth, kill, rest, radius;     // worth: points for damage, kill: for the end
    float bend, squish;                     // part of the speed left with full steering; faster than this it runs somebody over
    Vec centre, half;                       // of the body
};
struct Work { Vec at; float yaw; };         // tools/level.py, works()
struct BuildingData { char name[24]; int16_t team, pad, attacked[2], lost[2]; float health; Vec console, low, high; };
struct Start { Vec at; float yaw; int32_t team; };
struct Info { Vec sun, sunColour, ambient, fog; float fogFrom, fogTo; };
struct Door { int16_t model, anim; float m[12]; };
struct Letter { uint8_t x, y, wide; };

template <class T> struct Table {
    const T *data = nullptr;
    uint32_t count = 0;
    const T &operator[](size_t i) const { return data[i]; }
    const T *begin() const { return data; }
    const T *end() const { return data + count; }
};

FILE *openLarge(const char *path);           // reads many sectors at once; one file at a time

struct File {
    uint8_t *memory = nullptr;
    bool open(const char *path);
    const void *part(const char *tag, uint32_t &bytes) const;
    template <class T> bool get(const char *tag, Table<T> &t) const {
        uint32_t bytes;
        t.data = static_cast<const T *>(part(tag, bytes));
        t.count = t.data ? bytes / sizeof(T) : 0;
        return t.data && t.count && bytes % sizeof(T) == 0;
    }
};

struct Level {
    Table<Texture> textures;
    Table<Material> materials;
    Table<Surface> surfaces;
    Table<Vertex> vertices;
    Table<uint16_t> indexes;
    Table<int16_t> corners;
    Table<Triangle> triangles;
    Table<Node> nodes;
    struct Net {
        Table<Ways> ways;
        Table<Place> places;
        Table<uint16_t> cells;
        Table<uint8_t> goals;
    } nets[2];                              // on foot, in a vehicle
};
struct Game {
    Table<Texture> textures;
    Table<Material> materials;
    Table<Model> models;
    Table<Part> parts;
    Table<Run> runs;
    Table<ModelVertex> vertices;
    Table<uint16_t> indexes;
    Table<Tree> trees;
    Table<Pivot> pivots;
    Table<Anim> anims;
    Table<Track> tracks;
    Table<int16_t> keys;
    Table<Weapon> weapons;
    Table<Soldier> soldiers;
    Table<Vehicle> vehicles;
    Table<Work> works;
    Table<int16_t> moves;                   // [hold style][legs], then the deaths
    Table<BuildingData> buildings;
    Table<Start> starts;
    Table<float> armour;                    // [kind][warhead]
    Table<Info> info;
    Table<Door> doors;
    Table<Letter> letters;
};
extern Level level;
extern Game game;
// Returns what is wrong or nullptr.
const char *dataLoad(const char *folder);

// The matrices of all bones; "extra" turns the upper body up and down.
void pose(int tree, int anim, float frame, const Mat &root, Mat *bones, float extra = 0);
