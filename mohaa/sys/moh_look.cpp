// PC only: how large the textures of a map ought to be. Finds all places where a player can stand, looks around from
// there in half of the screen, and counts for every material which size would show one of its points on one of the screen.
//   MOH_LOOK=map.dat mohgame 3 ... +map NAME      prints "[look] material, share of the view at 8, 16, ... 2048 points"
// tools/mohdata/looks.py makes *.looks of it, for Textures.fit() in convert.py.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "moh_map.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <set>
#include <string>
#include <vector>

namespace {
constexpr int kSolid = CONTENTS_SOLID | CONTENTS_PLAYERCLIP | CONTENTS_FENCE;
constexpr float kDeep = 100;            // under the lowest place to begin: the sea and its ground
constexpr float kStep = 24, kFocus = 320 / 0.8391f;     // 80 degrees over 640 points
constexpr int kPlaces = 4000, kRays = 1500, kSizes = 9;
struct Triangle { float a[3], ab[3], ac[3], middle[3]; int material; float density; };
struct Box { float low[3], high[3]; int first, count, right; };
std::vector<Triangle> triangles;
std::vector<Box> tree;

void add(const float p[3][3], const float t[3][2], int material) {
    Triangle r;
    float n[3];
    for (int k = 0; k < 3; ++k) { r.a[k] = p[0][k]; r.ab[k] = p[1][k] - p[0][k]; r.ac[k] = p[2][k] - p[0][k]; r.middle[k] = (p[0][k] + p[1][k] + p[2][k]) / 3; }
    CrossProduct(r.ab, r.ac, n);
    const float area = VectorLength(n), points = fabsf((t[1][0] - t[0][0]) * (t[2][1] - t[0][1]) - (t[2][0] - t[0][0]) * (t[1][1] - t[0][1]));
    if (area < 0.01f) return;
    r.material = material;
    r.density = sqrtf(points / area);
    triangles.push_back(r);
}

template <class F> void strips(const uint16_t *index, int count, F corner, int material) {
    float p[3][3], t[3][2];
    for (int i = 0, start = 0; i < count; ++i) {
        if (i - start >= 2) {
            for (int k = 0; k < 3; ++k) corner(index[i - 2 + k] & 0x7fff, p[k], t[k]);
            add(p, t, material);
        }
        if (index[i] & 0x8000) start = i + 1;
    }
}

int grow(int first, int count) {
    Box b;
    for (int k = 0; k < 3; ++k) { b.low[k] = 1e9f; b.high[k] = -1e9f; }
    for (int i = first; i < first + count; ++i) for (int k = 0; k < 3; ++k) {
        const Triangle &t = triangles[i];
        const float x = t.a[k], y = x + t.ab[k], z = x + t.ac[k];
        b.low[k] = std::min({b.low[k], x, y, z}); b.high[k] = std::max({b.high[k], x, y, z});
    }
    b.first = first; b.count = count; b.right = 0;
    const int me = tree.size();
    tree.push_back(b);
    if (count > 6) {
        int axis = 0;
        for (int k = 1; k < 3; ++k) if (b.high[k] - b.low[k] > b.high[axis] - b.low[axis]) axis = k;
        const int half = count / 2;
        std::nth_element(triangles.begin() + first, triangles.begin() + first + half, triangles.begin() + first + count,
                         [axis](const Triangle &x, const Triangle &y) { return x.middle[axis] < y.middle[axis]; });
        tree[me].count = 0;
        grow(first, half);
        tree[me].right = grow(first + half, count - half);
    }
    return me;
}

const Triangle *cast(const float *from, const float *way, float &near) {
    const Triangle *hit = nullptr;
    int stack[64], top = 0;
    stack[top++] = 0;
    while (top) {
        const int me = stack[--top];
        const Box &b = tree[me];
        float in = 0, out = near;
        for (int k = 0; k < 3; ++k) {
            const float v = 1 / (way[k] ? way[k] : 1e-9f);
            float x = (b.low[k] - from[k]) * v, y = (b.high[k] - from[k]) * v;
            if (x > y) std::swap(x, y);
            in = std::max(in, x); out = std::min(out, y);
        }
        if (in > out) continue;
        if (!b.count) { stack[top++] = me + 1; stack[top++] = b.right; continue; }
        for (int i = b.first; i < b.first + b.count; ++i) {
            const Triangle &t = triangles[i];
            float p[3], s[3], q[3];
            CrossProduct(way, t.ac, p);
            const float det = DotProduct(t.ab, p);
            if (fabsf(det) < 1e-6f) continue;
            VectorSubtract(from, t.a, s);
            const float u = DotProduct(s, p) / det;
            if (u < 0 || u > 1) continue;
            CrossProduct(s, t.ab, q);
            const float v = DotProduct(way, q) / det, far = DotProduct(t.ac, q) / det;
            if (v < 0 || u + v > 1 || far < 1 || far >= near) continue;
            near = far; hit = &t;
        }
    }
    return hit;
}

// Where a player can get to from the places where the game begins: walks, falls, and jumps as high as 48 units.
std::vector<Vec> places() {
    std::vector<Vec> found;
    std::set<std::array<int, 3>> known;
    std::deque<Vec> next;
    float bottom = -1e9f, lowest = 1e9f;
    const vec3_t low = {-15, -15, 0}, high = {15, 15, 94};
    auto stand = [&](Vec p) {
        trace_t t;
        vec3_t a = {p.x, p.y, p.z}, b = {p.x, p.y, p.z - 4000};
        CM_BoxTrace(&t, a, b, low, high, 0, kSolid, qfalse);
        if (t.startsolid || t.fraction == 1 || t.plane.normal[2] < 0.7f || t.endpos[2] < bottom) return;
        const std::array<int, 3> key = {int(floorf(p.x / kStep + 0.5f)), int(floorf(p.y / kStep + 0.5f)), int(floorf(t.endpos[2] / 32))};
        if (!known.insert(key).second) return;
        next.push_back({p.x, p.y, t.endpos[2]});
        found.push_back(next.back());
    };
    // the engine has thrown its copy of the entities away
    char *data = nullptr, *text = nullptr;
    const int size = FS_ReadFile(va("maps/%s.bsp", Cvar_VariableString("mapname")), reinterpret_cast<void **>(&data));
    if (size > 0) {
        const int *head = reinterpret_cast<const int *>(data), *lump = head + 3 + 2 * (head[1] == 18 ? 15 : 14);
        text = data + lump[0];
    }
    while (text) {
        const char *word = COM_Parse(&text);
        if (!text || *word != '{') break;
        vec3_t at = {0, 0, 0};
        bool player = false;
        while (*(word = COM_Parse(&text)) != '}' && text) {
            const std::string name = word, value = COM_Parse(&text);
            if (name == "origin") sscanf(value.c_str(), "%f %f %f", at, at + 1, at + 2);
            if (name == "classname") player = value.compare(0, 11, "info_player") == 0 && value.find("intermission") == std::string::npos;
        }
        if (player) lowest = std::min(lowest, at[2]);
        if (player) stand({kStep * roundf(at[0] / kStep), kStep * roundf(at[1] / kStep), at[2] + 8});
    }
    bottom = lowest - kDeep;
    printf("[look] %d places to begin\n", int(found.size()));
    while (!next.empty()) {
        const Vec p = next.front();
        next.pop_front();
        for (int i = 0; i < 4; ++i) for (float up : {18.f, 48.f}) {
            trace_t t;
            const float dx = i == 0 ? kStep : i == 1 ? -kStep : 0, dy = i == 2 ? kStep : i == 3 ? -kStep : 0;
            vec3_t a = {p.x, p.y, p.z + 1}, b = {p.x, p.y, p.z + up}, c = {p.x + dx, p.y + dy, p.z + up};
            CM_BoxTrace(&t, a, b, low, high, 0, kSolid, qfalse);
            if (t.fraction < 1) continue;
            CM_BoxTrace(&t, b, c, low, high, 0, kSolid, qfalse);
            if (t.fraction == 1) { stand({c[0], c[1], c[2]}); break; }
        }
    }
    return found;
}
}

void look(const char *file) {
    static Map map;
    if (const char *bad = map.open(file)) { printf("[look] Error: %s\n", bad); return; }
    for (size_t i = 0; i < map.surfaces.count; ++i) {
        const Surface &s = map.surfaces[i];
        const Vertex *v = s.indexes ? map.vertex(s.vert) : nullptr;
        if (v) strips(&map.indexes[s.index], s.indexes, [&](int n, float *p, float *t) {
            for (int k = 0; k < 3; ++k) p[k] = v[n].p[k] / 4.f;
            for (int k = 0; k < 2; ++k) t[k] = v[n].t[k] / 256.f;
        }, s.material);
    }
    for (size_t i = 0; i < map.placed.count; ++i) for (int k = 0; k < map.placed[i].parts; ++k) {
        const Placed &m = map.placed[i];
        const Part &part = map.parts[m.part + k];
        const MeshVertex *v = &map.meshVerts[part.vert];
        strips(&map.meshIndexes[part.index], part.indexes, [&](int n, float *p, float *t) {
            const Vec q = v[n].p;
            p[0] = m.origin.x + m.axis[0].x * q.x + m.axis[1].x * q.y + m.axis[2].x * q.z;
            p[1] = m.origin.y + m.axis[0].y * q.x + m.axis[1].y * q.y + m.axis[2].y * q.z;
            p[2] = m.origin.z + m.axis[0].z * q.x + m.axis[1].z * q.y + m.axis[2].z * q.z;
            t[0] = v[n].u; t[1] = v[n].v;
        }, part.material);
    }
    grow(0, triangles.size());
    const std::vector<Vec> all = places();
    if (all.empty()) return;
    std::vector<std::array<int, kSizes>> seen(map.materials.count);
    auto random = [] { return (rand() & 0x7fff) / 32768.f; };
    long hits = 0;
    for (int i = 0; i < kPlaces; ++i) {
        const Vec p = all[size_t(random() * all.size())];
        const float eye[3] = {p.x, p.y, p.z + 82};
        for (int k = 0; k < kRays; ++k) {
            const float yaw = random() * 6.2832f, pitch = (random() + random() - 1) * 0.5f, x = (random() - 0.5f) * 640 / kFocus, y = (random() - 0.5f) * 224 / kFocus;
            const float c = cosf(pitch), s = sinf(pitch), f = c - y * s;
            const float way[3] = {f * cosf(yaw) - x * sinf(yaw), f * sinf(yaw) + x * cosf(yaw), s + y * c};      // 1 along the axis of the view
            float far = 6000;
            const Triangle *t = cast(eye, way, far);
            if (!t) continue;
            ++hits;
            const float size = kFocus / (far * (t->density > 1e-6f ? t->density : 1e-6f));
            ++seen[t->material][std::clamp(int(floorf(log2f(size) + 0.5f)) - 3, 0, kSizes - 1)];
        }
    }
    printf("[look] %d triangles, %d places, %ld of %ld looks hit something\n", int(triangles.size()), int(all.size()), hits, long(kPlaces) * kRays);
    for (size_t i = 0; i < seen.size(); ++i) {
        int sum = 0;
        for (int n : seen[i]) sum += n;
        if (!sum) continue;
        printf("[look] %d", int(i));
        for (int n : seen[i]) printf(" %.7f", double(n) / hits);
        puts("");
    }
}
