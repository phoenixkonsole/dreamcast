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
    get("INFO", info); get("MATS", materials);
    if (bad) return bad;
    if (info.count != 1) return "INFO";
    for (size_t i = 0; i < surfaces.count; ++i) {
        const Surface &s = surfaces[i];
        if (s.vert + s.verts > vertCount || s.index + s.indexes > indexes.count || (s.indexes && s.material >= materials.count)) return "SURF";
        if (s.verts && s.vert / kPiece != (s.vert + s.verts - 1) / kPiece) return "SURF";
    }
    for (size_t i = 0; i < movers.count; ++i)
        if (movers[i].surface < 0 || movers[i].surfaces < 0 || size_t(movers[i].surface) + movers[i].surfaces > surfaces.count) return "MODL";
    return nullptr;
}
