// (c) 2026 Pascal Papara. GPL v3 or later.
#include "ren_data.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

Level level;
Game game;

static_assert(sizeof(Surface) == 28 && sizeof(Vertex) == 20 && sizeof(Triangle) == 8 && sizeof(Node) == 20 && sizeof(Ways) == 16 && sizeof(Place) == 8);
static_assert(sizeof(Model) == 36 && sizeof(Part) == 20 && sizeof(ModelVertex) == 16 && sizeof(Pivot) == 32 && sizeof(Anim) == 32 && sizeof(Track) == 8);
static_assert(sizeof(Weapon) == 136 && sizeof(Soldier) == 48 && sizeof(Vehicle) == 152 && sizeof(Work) == 16 && sizeof(BuildingData) == 76 && sizeof(Start) == 20 && sizeof(Info) == 56 && sizeof(Door) == 52);

FILE *openLarge(const char *path) {
    alignas(32) static char buffer[65536];
    FILE *f = fopen(path, "rb");
    if (f) setvbuf(f, buffer, _IOFBF, sizeof(buffer));
    return f;
}

bool File::open(const char *path) {
    FILE *f = openLarge(path);
    if (!f) return false;
    uint32_t head[4];
    bool good = fread(head, 1, 16, f) == 16 && !memcmp(head, "REN1", 4) && head[1] < 64 && head[2] < 8u << 20;
    if (good) {
        memory = static_cast<uint8_t *>(aligned_alloc(32, (head[2] + 31) & ~31u));
        memcpy(memory, head, 16);
        good = memory && fread(memory + 16, 1, head[2] - 16, f) == head[2] - 16;
    }
    fclose(f);
    return good;
}

const void *File::part(const char *tag, uint32_t &bytes) const {
    const uint32_t *head = reinterpret_cast<const uint32_t *>(memory);
    for (uint32_t i = 0; i < head[1]; ++i) {
        const uint32_t *row = head + 4 + i * 3;
        if (!memcmp(row, tag, 4)) { bytes = row[2]; return memory + row[1]; }
    }
    bytes = 0;
    return nullptr;
}

const char *dataLoad(const char *folder) {
    static char path[96];
    static File a, b;
    snprintf(path, sizeof(path), "%s/level.dat", folder);
    if (!a.open(path)) return "level.dat is missing or broken";
    snprintf(path, sizeof(path), "%s/game.dat", folder);
    if (!b.open(path)) return "game.dat is missing or broken";
    Level &l = level;
    if (!a.get("TEXI", l.textures) || !a.get("MATL", l.materials) || !a.get("SURF", l.surfaces) || !a.get("VERT", l.vertices) || !a.get("INDX", l.indexes) ||
        !a.get("CPNT", l.corners) || !a.get("CTRI", l.triangles) || !a.get("CNOD", l.nodes) || !a.get("WAYS", l.nets[0].ways) || !a.get("NODE", l.nets[0].places) ||
        !a.get("CELL", l.nets[0].cells) || !a.get("GOAL", l.nets[0].goals) || !a.get("RWAY", l.nets[1].ways) || !a.get("RNOD", l.nets[1].places) ||
        !a.get("RCEL", l.nets[1].cells) || !a.get("RGOA", l.nets[1].goals)) return "level.dat does not fit this program";
    Game &g = game;
    if (!b.get("TEXI", g.textures) || !b.get("MATL", g.materials) || !b.get("MODL", g.models) || !b.get("PART", g.parts) || !b.get("RUNS", g.runs) ||
        !b.get("MVRT", g.vertices) || !b.get("MIDX", g.indexes) || !b.get("TREE", g.trees) || !b.get("PIVT", g.pivots) || !b.get("ANIM", g.anims) ||
        !b.get("TRCK", g.tracks) || !b.get("KEYS", g.keys) || !b.get("WEAP", g.weapons) || !b.get("SOLD", g.soldiers) || !b.get("RIDE", g.vehicles) || !b.get("WORK", g.works) || !b.get("MOVE", g.moves) ||
        !b.get("BLDG", g.buildings) || !b.get("SPWN", g.starts) || !b.get("ARMR", g.armour) || !b.get("INFO", g.info) || !b.get("DOOR", g.doors) ||
        !b.get("FONT", g.letters)) return "game.dat does not fit this program";
    return nullptr;
}

void pose(int tree, int number, float frame, const Mat &root, Mat *bones, float extra) {
    const Tree &t = game.trees[tree];
    const Pivot *pivot = game.pivots.data + t.pivot;
    Vec move[48];
    Quat turned_[48];
    for (int i = 0; i < t.pivots; ++i) { move[i] = {0, 0, 0}; turned_[i] = {0, 0, 0, 1}; }
    if (number >= 0) {
        const Anim &a = game.anims[number];
        int first = int(frame);
        if (first > a.frames - 1) first = a.frames - 1;
        float part = frame - first;
        for (int i = 0; i < a.tracks; ++i) {
            const Track &track = game.tracks[a.track + i];
            if (track.pivot >= t.pivots) continue;
            int size = track.turn ? 4 : 3, one = first < track.frames ? first : track.frames - 1, two = one + 1 < track.frames ? one + 1 : one;
            const int16_t *k = game.keys.data + track.key + one * size, *l = game.keys.data + track.key + two * size;
            float v[4];
            for (int j = 0; j < size; ++j) v[j] = k[j] + (l[j] - k[j]) * part;
            if (track.turn) {
                float s = 1 / sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3]);
                turned_[track.pivot] = {v[0] * s, v[1] * s, v[2] * s, v[3] * s};
            } else move[track.pivot] = {v[0] * .001f, v[1] * .001f, v[2] * .001f};
        }
    }
    for (int i = 0; i < t.pivots; ++i) {
        const Pivot &p = pivot[i];
        const Mat &above = p.parent < 0 ? root : bones[p.parent];
        bones[i] = above * (matrix(p.turn, p.move) * matrix(turned_[i], move[i]));
        if (extra && i == 3) {              // C SPINE1: about the axis to the side of the whole figure
            float c = cosf(extra), s = sinf(extra);
            auto tilt = [&](Vec v) { float a = dot(v, root.x), b = dot(v, root.z), y = dot(v, root.y); return root.x * (a * c - b * s) + root.y * y + root.z * (a * s + b * c); };
            bones[i].x = tilt(bones[i].x); bones[i].y = tilt(bones[i].y); bones[i].z = tilt(bones[i].z);
        }
    }
}
