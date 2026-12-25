#include "moh_map.h"
#include <cstring>
#include <cstdlib>
#include <cmath>

namespace {
struct Section { char tag[4]; uint32_t offset, bytes; };

const char *find(const uint8_t *file, size_t size, const char *tag, size_t item, const uint8_t *&data, size_t &count) {
    uint32_t n;
    memcpy(&n, file + 4, 4);
    if (n > 64 || 16 + n * sizeof(Section) > size) return "damaged header";
    const Section *s = reinterpret_cast<const Section *>(file + 16);
    for (uint32_t i = 0; i < n; ++i)
        if (!memcmp(s[i].tag, tag, 4)) {
            if (s[i].offset > size || s[i].bytes > size - s[i].offset || s[i].bytes % item || s[i].offset % 4) return tag;
            data = file + s[i].offset;
            count = s[i].bytes / item;
            return nullptr;
        }
    return tag;
}
}

const char *Map::open(const uint8_t *file, size_t size) {
    if (size < 16 || memcmp(file, "MOH1", 4)) return "no map of this program";
    const char *bad = nullptr;
    auto get = [&](const char *tag, auto &list) {
        const uint8_t *data = nullptr;
        size_t count = 0;
        if (!bad) bad = find(file, size, tag, sizeof(*list.data), data, count);
        list.data = reinterpret_cast<decltype(list.data)>(data);
        list.count = count;
    };
    List<Info> infos; List<uint8_t> visData;
    get("SURF", surfaces); get("VERT", verts); get("INDX", indexes); get("NODE", nodes); get("LEAF", leafs);
    get("PLAN", planes); get("LSUR", leafSurfaces); get("LBRU", leafBrushes); get("LTER", leafTerrain); get("LSTA", leafModels);
    get("VISI", visData); get("BSID", sides); get("BRUS", brushes); get("HGHT", heights); get("MPAR", parts);
    get("MVER", meshVerts); get("MIDX", meshIndexes); get("MPLA", placed); get("MLIT", light); get("INFO", infos); get("MATS", materials);
    if (bad) return bad;
    if (infos.count != 1 || visData.count < 8) return "INFO";
    info = infos.data;
    memcpy(&clusters, visData.data, 4);
    memcpy(&visBytes, visData.data + 4, 4);
    vis = visData.data + 8;
    if (clusters < 0 || visBytes < 0 || size_t(clusters) * visBytes + 8 > visData.count) return "VISI";
    for (size_t i = 0; i < surfaces.count; ++i) {
        const Surface &s = surfaces[i];
        if (s.vert + s.verts > verts.count || s.index + s.indexes > indexes.count || (s.indexes && s.material >= materials.count)) return "SURF";
    }
    free(seen);
    seen = static_cast<uint32_t *>(calloc(brushes.count + 1, sizeof(uint32_t)));
    if (!seen) return "memory";
    if (!cell) cell = static_cast<int16_t *>(malloc(256 * 256 * sizeof(int16_t)));
    if (!cell) return "memory";
    memset(cell, -1, 256 * 256 * sizeof(int16_t));
    for (size_t i = 0; i < heights.count; ++i) {
        int x = (heights[i].x + 8192) >> 6, y = (heights[i].y + 8192) >> 6;
        for (int k = 0; k < 64; ++k) {
            int cx = x + k % 8, cy = y + k / 8;
            if (cx >= 0 && cx < 256 && cy >= 0 && cy < 256) cell[cy * 256 + cx] = int16_t(i);
        }
    }
    return nullptr;
}

Map::~Map() { free(seen); free(cell); }

int Map::leafAt(Vec p) const {
    int n = 0;
    while (n >= 0) {
        const Plane &plane = planes[nodes[n].plane];
        n = nodes[n].child[dot(plane.n, p) < plane.d];
    }
    return -1 - n;
}

bool Map::sees(int from, int to) const {
    if (from < 0 || from >= clusters) return true;
    if (to < 0 || to >= clusters) return false;
    return vis[from * visBytes + (to >> 3)] >> (to & 7) & 1;
}

Trace Map::trace(Vec a, Vec b, Vec low, Vec high) const {
    Trace t{1, b, {0, 0, 0}, false};
    ++stamp;
    Vec from{fminf(a.x, b.x) + low.x - 1, fminf(a.y, b.y) + low.y - 1, fminf(a.z, b.z) + low.z - 1};
    Vec to{fmaxf(a.x, b.x) + high.x + 1, fmaxf(a.y, b.y) + high.y + 1, fmaxf(a.z, b.z) + high.z + 1};
    int stack[128], depth = 0;
    stack[depth++] = 0;
    while (depth) {
        int n = stack[--depth];
        if (n >= 0) {
            const Plane &p = planes[nodes[n].plane];
            float front = p.n.x * (p.n.x > 0 ? to.x : from.x) + p.n.y * (p.n.y > 0 ? to.y : from.y) + p.n.z * (p.n.z > 0 ? to.z : from.z) - p.d;
            float back = p.n.x * (p.n.x > 0 ? from.x : to.x) + p.n.y * (p.n.y > 0 ? from.y : to.y) + p.n.z * (p.n.z > 0 ? from.z : to.z) - p.d;
            if (front >= 0 && depth < 127) stack[depth++] = nodes[n].child[0];
            if (back < 0 && depth < 127) stack[depth++] = nodes[n].child[1];
            continue;
        }
        const Leaf &leaf = leafs[-1 - n];
        for (int i = 0; i < leaf.brushes; ++i) {
            int number = leafBrushes[leaf.brush + i];
            const Brush &brush = brushes[number];
            if (seen[number] == stamp || !brush.sides) continue;
            seen[number] = stamp;
            float enter = -1, leave = 1;
            Vec normal{0, 0, 0};
            bool starts = true, hit = true;
            for (uint32_t k = 0; k < brush.sides; ++k) {
                const Plane &p = planes[sides[brush.side + k]];
                // the plane moves out by the corner of the box behind it
                float d = p.d - (p.n.x * (p.n.x > 0 ? low.x : high.x) + p.n.y * (p.n.y > 0 ? low.y : high.y) + p.n.z * (p.n.z > 0 ? low.z : high.z));
                float d1 = dot(p.n, a) - d, d2 = dot(p.n, b) - d;
                if (d1 > 0) starts = false;
                if (d1 > 0 && (d2 >= 0.03125f || d2 >= d1)) { hit = false; break; }
                if (d1 <= 0 && d2 <= 0) continue;
                if (d1 > d2) {
                    float f = (d1 - 0.03125f) / (d1 - d2);
                    if (f < 0) f = 0;
                    if (f > enter) { enter = f; normal = p.n; }
                } else {
                    float f = (d1 + 0.03125f) / (d1 - d2);
                    if (f < leave) leave = f;
                }
            }
            if (!hit) continue;
            if (starts) { t.solid = true; continue; }
            if (enter < leave && enter > -1 && enter < t.fraction) { t.fraction = enter; t.normal = normal; }
        }
    }
    t.end = a + (b - a) * t.fraction;
    return t;
}

bool Map::ground(float x, float y, float &h, Vec &normal) const {
    int cx = int(floorf((x + 8192) / 64)), cy = int(floorf((y + 8192) / 64));
    if (cx < 0 || cx > 255 || cy < 0 || cy > 255 || cell[cy * 256 + cx] < 0) return false;
    const Heights &p = heights[cell[cy * 256 + cx]];
    float fx = (x - p.x) / 64, fy = (y - p.y) / 64;
    int ix = int(fx), iy = int(fy);
    if (ix > 7) ix = 7;
    if (iy > 7) iy = 7;
    fx -= ix; fy -= iy;
    float a = p.h[iy][ix], b = p.h[iy][ix + 1], c = p.h[iy + 1][ix], d = p.h[iy + 1][ix + 1], sx, sy;
    if (fx + fy <= 1) { sx = b - a; sy = c - a; h = a + sx * fx + sy * fy; }
    else { sx = d - c; sy = d - b; h = d - sx * (1 - fx) - sy * (1 - fy); }
    float n = 1 / sqrtf(sx * sx + sy * sy + 4096);
    normal = {-sx * n, -sy * n, 64 * n};
    return true;
}

namespace {
const Vec kLow{-15, -15, 0}, kHigh{15, 15, 94};

// Slide along what is in the way, at most four times.
Vec slide(const Map &map, Vec at, Vec &speed, float seconds) {
    float left = seconds;
    for (int i = 0; i < 4 && left > 0; ++i) {
        Trace t = map.trace(at, at + speed * left, kLow, kHigh);
        at = t.end;
        if (t.fraction == 1) break;
        left *= 1 - t.fraction;
        float into = dot(speed, t.normal);
        if (into < 0) speed = speed - t.normal * (into * 1.001f);
    }
    return at;
}
}

void Player::move(const Map &map, float forward, float side, bool jump, float seconds) {
    if (seconds > 0.1f) seconds = 0.1f;
    float s = sinf(yaw), c = cosf(yaw);
    Vec wish{(c * forward + s * side) * 250, (s * forward - c * side) * 250, 0};
    float follow = grounded ? fminf(1, seconds * 10) : fminf(1, seconds);
    speed.x += (wish.x - speed.x) * follow;
    speed.y += (wish.y - speed.y) * follow;
    if (jump && grounded) { speed.z = 270; grounded = false; }
    if (!grounded) speed.z -= 800 * seconds;
    else speed.z = 0;

    Vec before = speed, old = at;
    Vec low = slide(map, at, speed, seconds);
    if (grounded) {
        // the same way from 18 units higher, for steps
        Trace up = map.trace(old, old + Vec{0, 0, 18}, kLow, kHigh);
        Vec fast = before, high = slide(map, up.end, fast, seconds);
        Trace down = map.trace(high, high - Vec{0, 0, up.end.z - old.z}, kLow, kHigh);
        auto far = [&](Vec p) { return (p.x - old.x) * (p.x - old.x) + (p.y - old.y) * (p.y - old.y); };
        if (!down.solid && (down.fraction == 1 || down.normal.z > 0.7f) && far(down.end) > far(low) + 0.01f) {
            low = down.end;
            speed = fast;
            speed.z = 0;
        }
    }
    at = low;

    Trace feet = map.trace(at, at - Vec{0, 0, grounded ? 18.f : 0.25f}, kLow, kHigh);
    bool stands = speed.z <= 0.01f && feet.fraction < 1 && feet.normal.z > 0.7f;
    float h;
    Vec n;
    // The terrain has no brushes. Rooms below it count as below from 48 units on.
    if (map.ground(at.x, at.y, h, n) && at.z > h - 48) {
        float floor = stands ? feet.end.z : -1e9f;
        if (h > floor && (at.z <= h + 0.25f || (grounded && speed.z <= 0.01f && at.z < h + 18))) {
            if (n.z > 0.6f) { at.z = h; stands = true; }
            else { at.z = fmaxf(at.z, h); at.x += n.x * 200 * seconds; at.y += n.y * 200 * seconds; }
            if (speed.z < 0) speed.z = 0;
            grounded = stands;
            return;
        }
    }
    if (stands) at = feet.end;
    grounded = stands;
}
