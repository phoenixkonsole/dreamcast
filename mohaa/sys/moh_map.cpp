#include "moh_map.h"
#include "moh_disc.h"
#include <cstdlib>
#include <cstring>

const char *Map::open(const char *path) {
    struct { char tag[4]; uint32_t offset, bytes; } section[32];
    struct { char magic[4]; uint32_t sections, size, pad; } head;
    Disc disc;
    if (!discOpen(disc, path)) return "map.dat is missing";
    if (discRead(disc, &head, sizeof(head)) != sizeof(head) || memcmp(head.magic, "MOH2", 4) || head.sections > 32) return "map.dat is of another version";
    if (head.size != uint32_t(disc.size) || discRead(disc, section, head.sections * 12) != head.sections * 12) return "map.dat is cut off";
    memset(static_cast<void *>(this), 0, sizeof(*this));
    const char *bad = nullptr;
    auto find = [&](const char *tag, size_t item) -> size_t {
        for (uint32_t i = 0; i < head.sections; ++i)
            if (!memcmp(section[i].tag, tag, 4) && section[i].bytes % item == 0 && section[i].offset + section[i].bytes <= head.size) {
                disc.at = section[i].offset;
                return section[i].bytes / item;
            }
        bad = tag;
        return 0;
    };
    auto get = [&](const char *tag, auto &list) {
        if (bad) return;
        list.count = find(tag, sizeof(*list.data));
        if (bad || !list.count) return;
        list.data = static_cast<decltype(list.data)>(malloc(list.count * sizeof(*list.data)));
        if (!list.data) bad = "no memory for map.dat";
        else if (discRead(disc, list.data, list.count * sizeof(*list.data)) != list.count * sizeof(*list.data)) bad = tag;
    };
    get("SURF", surfaces);
    vertCount = bad ? 0 : find("VERT", sizeof(Vertex));
    if (vertCount > 64 * kPiece) bad = "too many vertices";
    for (size_t i = 0; !bad && i < vertCount; i += kPiece) {
        size_t bytes = (vertCount - i < kPiece ? vertCount - i : kPiece) * sizeof(Vertex);
        Vertex *&piece = verts[i / kPiece];
        piece = static_cast<Vertex *>(malloc(bytes));
        if (!piece) bad = "no memory for map.dat";
        else if (discRead(disc, piece, bytes) != bytes) bad = "VERT";
    }
    get("INDX", indexes); get("NBOX", nodes); get("LBOX", leafs); get("LSTA", leafModels); get("MODL", movers);
    get("MPAR", parts); get("MVER", meshVerts); get("MIDX", meshIndexes); get("MPLA", placed); get("MLIT", light);
    get("FMSH", figures); get("FSRF", figureSurfaces); get("FVRT", figureVerts); get("FXTR", extras);
    get("FIDX", figureIndexes); get("FMAT", figureMaterials); get("LGRD", grid);
    get("INFO", info); get("MATS", materials);
    get("SPRT", sprites); get("PALT", palettes); get("SPAG", spritePage); get("FONT", letters); get("EFFT", effects);
    if (bad) return bad;
    if (info.count != 1) return "INFO";
    for (size_t i = 0; i < surfaces.count; ++i) {
        const Surface &s = surfaces[i];
        if (s.vert + s.verts > vertCount || s.index + s.indexes > indexes.count || (s.indexes && s.material >= materials.count)) return "SURF";
        if (s.verts && s.vert / kPiece != (s.vert + s.verts - 1) / kPiece) return "SURF";
    }
    for (size_t i = 0; i < movers.count; ++i)
        if (movers[i].surface < 0 || movers[i].surfaces < 0 || size_t(movers[i].surface) + movers[i].surfaces > surfaces.count) return "MODL";
    for (size_t i = 0; i < figureSurfaces.count; ++i) {
        const FigureSurface &s = figureSurfaces[i];
        if (s.vert + s.verts > figureVerts.count || s.extra + s.blended > extras.count || s.index + s.indexes > figureIndexes.count) return "FSRF";
    }
    return letters.count == 256 && effects.count && !effects[effects.count - 1] ? nullptr : "FONT";
}

uint32_t nameHash(const char *name) {
    const char *end = strrchr(name, '.');
    if (end && strchr(end, '/')) end = nullptr;
    uint32_t h = 0x811c9dc5;
    for (char before = '/'; *name && name != end; ++name) {
        char c = *name == '\\' ? '/' : *name >= 'A' && *name <= 'Z' ? *name + 32 : *name;
        if (c != '/' || before != '/') h = (h ^ uint8_t(c)) * 0x01000193;
        before = c;
    }
    return h;
}

namespace {
template <class T> int find(const List<T> &list, uint32_t h) {
    size_t low = 0, high = list.count;
    while (low < high) {
        size_t middle = (low + high) / 2;
        if (list[middle].hash < h) low = middle + 1; else high = middle;
    }
    return low < list.count && list[low].hash == h ? int(low) : -1;
}
}

int Map::figure(const char *path) const { return find(figures, nameHash(path)); }
int Map::sprite(const char *name) const {
    uint32_t h = nameHash(name);
    for (size_t i = 0; i < sprites.count; ++i) if (sprites[i].hash == h) return int(i);     // the first of its frames
    return -1;
}
int Map::material(const char *shader) const {
    int i = find(figureMaterials, nameHash(shader));
    return i < 0 ? -1 : int(figureMaterials[i].material);
}

void Map::lightAt(Vec p, float rgb[3]) const {
    const LightGrid &g = *reinterpret_cast<const LightGrid *>(grid.data);
    const uint8_t *body = reinterpret_cast<const uint8_t *>(g.column + g.wide * g.deep);
    float fx = (p.x - g.low.x) / g.step - 0.5f, fy = (p.y - g.low.y) / g.step - 0.5f;
    int z = int((p.z - g.low.z) / g.up), x = int(fx), y = int(fy);
    float sum = 0;
    fx -= x; fy -= y;
    rgb[0] = rgb[1] = rgb[2] = 0;
    for (int i = 0; i < 4; ++i) {
        int cx = x + (i & 1), cy = y + (i >> 1);
        if (cx < 0 || cy < 0 || cx >= g.wide || cy >= g.deep) continue;
        const uint8_t *c = body + g.column[cx * g.deep + cy];
        if (z < c[0] || z >= c[0] + c[1] || !c[2 + z - c[0]]) continue;     // inside of a wall
        const uint8_t *colour = g.colours[c[2 + z - c[0]]];
        float w = (i & 1 ? fx : 1 - fx) * (i >> 1 ? fy : 1 - fy) + 0.001f;
        for (int k = 0; k < 3; ++k) rgb[k] += colour[k] * w;
        sum += w;
    }
    for (int k = 0; k < 3; ++k) rgb[k] = sum > 0 ? rgb[k] / sum : 90;
}
