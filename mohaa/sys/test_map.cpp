// PC test of the converted map: structure, visibility and walking.
//   build/mohaa/test-map out/mohaa/map.dat
#include "moh_map.h"
#include <cstdio>
#include <vector>
#include <cmath>
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(int argc, char **argv) {
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : nullptr;
    if (!f) { printf("usage: test-map map.dat\n"); return 2; }
    std::vector<uint32_t> raw;
    fseek(f, 0, SEEK_END);
    size_t size = ftell(f);
    rewind(f);
    raw.resize(size / 4 + 1);
    CHECK(fread(raw.data(), 1, size, f) == size);
    fclose(f);
    Map map;
    const char *bad = map.open(reinterpret_cast<uint8_t *>(raw.data()), size);
    if (bad) { printf("FAILED to open: %s\n", bad); return 1; }
    Map broken;
    CHECK(broken.open(reinterpret_cast<uint8_t *>(raw.data()), size / 2));

    for (size_t i = 0; i < map.surfaces.count; ++i) {
        const Surface &s = map.surfaces[i];
        for (unsigned k = 0; k < s.indexes; ++k) CHECK((map.indexes[s.index + k] & 0x7fff) < s.verts);
        if (s.indexes) CHECK(map.indexes[s.index + s.indexes - 1] & 0x8000);
    }
    for (size_t i = 0; i < map.placed.count; ++i)
        for (int k = 0; k < map.placed[i].parts; ++k) {
            const Part &p = map.parts[map.placed[i].part + k];
            CHECK(map.placed[i].light + p.light + p.verts <= map.light.count);
        }

    Player p{map.info->start, {0, 0, 0}, map.info->yaw * float(M_PI) / 180, 0, false};
    int leaf = map.leafAt(p.eye()), seen = 0;
    CHECK(map.leafs[leaf].cluster >= 0);
    for (size_t i = 0; i < map.leafs.count; ++i) seen += map.leafs[i].cluster >= 0 && map.sees(map.leafs[leaf].cluster, map.leafs[i].cluster);
    CHECK(seen > 1);
    for (int i = 0; i < 180; ++i) p.move(map, 0, 0, false, 1 / 60.f);
    printf("start %.0f %.0f %.0f -> stands at %.0f %.0f %.0f, %d of %zu leaves in sight\n",
           map.info->start.x, map.info->start.y, map.info->start.z, p.at.x, p.at.y, p.at.z, seen, map.leafs.count);
    CHECK(p.grounded && fabsf(p.at.z - map.info->start.z) < 64);

    // walk in 16 directions for 12 s each: never leave the world, never get stuck in a wall
    float best = 0;
    Player home = p;
    for (int d = 0; d < 16; ++d) {
        Player q = home;
        q.yaw = d * float(M_PI) / 8;
        int inside = 0;
        for (int i = 0; i < 720; ++i) {
            q.move(map, 1, 0, i % 200 == 100, 1 / 60.f);
            inside += map.trace(q.at + Vec{0, 0, 1}, q.at + Vec{0, 0, 1}, {-14, -14, 0}, {14, 14, 90}).solid;
            CHECK(q.at.z > -1000 && fabsf(q.at.x) < 8192 && fabsf(q.at.y) < 8192);
        }
        float way = hypotf(q.at.x - home.at.x, q.at.y - home.at.y);
        best = fmaxf(best, way);
        printf("direction %3d: %5.0f units, ends at %.0f %.0f %.0f, %d frames in walls\n", d * 45 / 2, way, q.at.x, q.at.y, q.at.z, inside);
        CHECK(inside == 0);
    }
    CHECK(best > 300);
    printf("map test passed\n");
}
