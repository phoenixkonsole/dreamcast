// The world goes to the PowerVR2 in three lists: opaque surfaces, surfaces with
// holes (leaves, fences), and blended ones. The lightmaps are a second,
// multiplied layer in the blended list ("destination times two").
#include "moh_draw.h"
#include "moh_disc.h"
#include "moh_hide.h"
#include <initializer_list>
#include <kos.h>
#include <dc/pvr.h>
#include <dc/matrix.h>
#include <dc/fmath.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

DrawStats drawStats;
#ifdef MOH_COMPARE
bool compareOff;
unsigned compareTime[4];
uint64_t compareClock() { return timer_us_gettime64(); }
#endif
int (*drawMark)();

namespace {
constexpr float kNear = 4;
constexpr int kViews = 4;
constexpr int kCache = 16000, kMaxSurfaces = 3500, kMaxModels = 400, kMaxMovers = 128, kMaxBones = 1600, kMaxParts = 256, kVertexBuffer = 1472 * 1024;
constexpr int kHeaders = 1500, kMoreHeaders = 700, kLayers = 1500;     // parts of it: headers, and vertices kept for effects and displays
constexpr float kCoarseModel = 60;      // points on the screen: smaller models get the coarse picture
constexpr float kLightmapFar = 2200;    // beyond: the light at the corners will do
constexpr float kLightmapFarSmall = 500;    // the same for a quarter of the screen
constexpr int kLayersSmall = 700;       // what a small view has at least for effects and displays

constexpr float kTiny = 2;              // points: what is smaller is left out of a quarter of the screen
constexpr unsigned kPace = 48000;       // microseconds a picture may take before the fog comes nearer: 20 a second
constexpr float kNearestFog = 1200, kNearestPace = 2400;    // so near when corners run out, and when it is slow

constexpr float kTurned = 0.045f, kMoved = 16, kMovedHiding = 1.5f;   // so far (radians, units) the surfaces of the last picture will do
constexpr int kWorth = 200;             // surfaces of a view that must be hidden to make looking for them worth the time
constexpr int kHiders = 24;             // so many surfaces of a view may hide others,
constexpr float kHides = 0.04f;         // if they take this part of it

constexpr float kBehind = 32768;
// On the screen, z = 1/w. In front of the near plane: position times w, and w - kBehind.
struct Point { float x, y, z; };
struct Visible { uint16_t surface; int16_t next; int16_t mover; bool near, lit; int32_t point; };
struct VisibleModel { uint16_t placed; bool coarse; };

pvr_ptr_t *memory;
pvr_poly_hdr_t *headers, *lightHeaders;
Point *points;
int usedPoints, budget;
int forLight;                           // corners set aside for the layer of the light
Visible *visible;
int visibleCount;
VisibleModel models[kMaxModels];
int modelCount;
matrix_t movers[kMaxMovers] __attribute__((aligned(32)));    // camera and place in one
int moverCount, loadedMover;
struct FigurePart { uint16_t surface, material; int16_t bones; bool near, coarse; const uint8_t *map; uint8_t light[3]; };
FigurePart parts[kMaxParts];
matrix_t *bones;                        // to the screen; third column: the light, seen from the bone
matrix_t owner __attribute__((aligned(32)));
Vec ownerLight;                         // direction to the light in the axes of the figure
bool ownerNear, ownerCoarse;
int partCount, boneCount;
float nearBy = kNear, depth = 1;        // for the weapon in the hands
Vec normals[256];
const Map *scene;
int boneRoom;
Vec viewer;
int16_t *first;                         // per material: chain of surfaces
uint32_t *surfaceFrame, *modelFrame;    // the last one that showed it; surfaces: times 32, 1: flat, seen from one side, 2 to 16: was hidden from this view
uint32_t frame;
struct Plane { Vec n; float d; } frustum[5];
Vec cameraAxis[3];
pvr_poly_hdr_t *spriteHeaders;           // per page: blend, add, filter, screen
const void *lastHeader;
float focus;                            // points on the screen for one unit at distance one
Plane narrow[5];                        // the frustum without the margin
bool hiding;                            // this view looks for what is hidden
// What a view showed last, and whether looking for hidden surfaces is worth it there: tried out now and then.
struct Habit { Vec eye, ahead, up; float focus; int cluster, surfaces, models; bool again, hides, hid; int without; uint16_t *surface; VisibleModel model[kMaxModels / 4]; } *habits;
int hiders;                             // surfaces that hide others, in this view
float pace;                             // microseconds for a picture, smoothed
float farAway, farthest;                // what is seen now, and what the map allows
int needed[kViews], lost[kViews];        // corners the views wanted in the last picture, and those left out
matrix_t camera __attribute__((aligned(32)));

// What belongs to one of the views. The variables above are those of the open one.
struct View {
    matrix_t camera;
    Vec viewer, axis[3];
    float focus;
    Part2D part;
    int16_t *first;
    int surfaces[2], models[2], parts[2];       // from, to
    int budget, forLight, had;
} views[kViews] __attribute__((aligned(32)));
int viewCount = 1, viewNow = -1;
Part2D area = {0, 0, 640, 480};
int16_t *firsts;                        // of all views
uint32_t clipBits;                      // "only inside of the rectangle", for every header
float cornerX, cornerY;                 // of the view, for pictures on the screen

void closeView() {
    if (viewNow < 0) return;
    View &v = views[viewNow];
    v.surfaces[1] = visibleCount; v.models[1] = modelCount; v.parts[1] = partCount;
    viewNow = -1;
}

// Takes up a view again to draw it; its rectangle goes to every list anew.
void enter(int number) {
    const View &v = views[number];
    memcpy(camera, v.camera, sizeof(camera));
    viewer = v.viewer;
    memcpy(cameraAxis, v.axis, sizeof(cameraAxis));
    focus = v.focus;
    first = v.first;
    budget = v.budget;
    forLight = v.forLight;
    area = v.part;
    viewNow = number;
}
void leave() { views[viewNow].budget = budget; views[viewNow].forLight = forLight; }

void clipTo(const Part2D &p) {
    if (viewCount == 1) return;
    uint32_t *to = reinterpret_cast<uint32_t *>(pvr_dr_target());
    to[0] = PVR_CMD_USERCLIP;
    to[1] = to[2] = to[3] = 0;
    to[4] = p.x / 32; to[5] = p.y / 32; to[6] = (p.x + p.w) / 32 - 1; to[7] = (p.y + p.h) / 32 - 1;
    pvr_dr_commit(to);
}

int format(const Material &m) {
    static const int forms[] = {PVR_TXRFMT_ARGB1555, PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB4444};
    if (m.form == 3) return PVR_TXRFMT_PAL8BPP | PVR_TXRFMT_8BPP_PAL(m.flags) | PVR_TXRFMT_TWIDDLED;
    return forms[m.form] | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE;
}

int listOf(const Material &m) {
    return m.kind == KIND_OPAQUE ? PVR_LIST_OP_POLY : m.kind == KIND_TEST ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY;
}

void compile(const Material &m, pvr_ptr_t at, int list, pvr_poly_hdr_t &out, bool light) {
    pvr_poly_cxt_t c;
    pvr_poly_cxt_txr(&c, pvr_list_t(list), format(m), m.size, m.size, at, PVR_FILTER_BILINEAR);
    c.gen.culling = (m.flags & MAT_TWO_SIDED) ? PVR_CULLING_NONE : PVR_CULLING_CCW;
    c.gen.fog_type = PVR_FOG_TABLE;
    c.txr.mipmap = (m.flags & MAT_MIPMAPS) ? PVR_MIPMAP_ENABLE : PVR_MIPMAP_DISABLE;
    c.txr.env = PVR_TXRENV_MODULATE;
    if (light) {
        c.gen.culling = PVR_CULLING_NONE;
        c.gen.fog_type = PVR_FOG_DISABLE;
        c.txr.uv_clamp = PVR_UVCLAMP_UV;
        c.depth.comparison = PVR_DEPTHCMP_GEQUAL;
        c.depth.write = PVR_DEPTHWRITE_DISABLE;
        c.blend.src = PVR_BLEND_DESTCOLOR;
        c.blend.dst = PVR_BLEND_DESTCOLOR;      // of the source, for this factor
    } else if (list == PVR_LIST_TR_POLY) {
        c.gen.alpha = PVR_ALPHA_ENABLE;
        c.txr.env = PVR_TXRENV_MODULATEALPHA;
        c.depth.write = PVR_DEPTHWRITE_DISABLE;
        c.blend.src = m.kind == KIND_FILTER ? PVR_BLEND_DESTCOLOR : PVR_BLEND_SRCALPHA;
        c.blend.dst = m.kind == KIND_ADD ? PVR_BLEND_ONE : m.kind == KIND_FILTER ? PVR_BLEND_ZERO : PVR_BLEND_INVSRCALPHA;
    } else if (list == PVR_LIST_PT_POLY) {
        c.txr.env = PVR_TXRENV_MODULATEALPHA;
        c.gen.alpha = PVR_ALPHA_ENABLE;
    }
    pvr_poly_compile(&out, &c);
}

inline uint32_t colour(uint16_t c) {
    uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31;
    return 0xff000000u | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}

inline void send(const pvr_poly_hdr_t &h) {
    pvr_poly_hdr_t *to = static_cast<pvr_poly_hdr_t *>(pvr_dr_target());
    *to = h;
    *reinterpret_cast<uint32_t *>(to) |= clipBits;
    pvr_dr_commit(to);
}

inline void send(float x, float y, float z, float u, float v, uint32_t argb, bool last) {
    pvr_vertex_t *to = static_cast<pvr_vertex_t *>(pvr_dr_target());
    to->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    to->x = x; to->y = y; to->z = z; to->u = u; to->v = v; to->argb = argb; to->oargb = 0;
    pvr_dr_commit(to);
    --budget;
}

struct Look { float u, v; uint32_t argb; };
struct Corner { float x, y, w; Look look; };

inline Point screenPoint(float x, float y, float w, bool &near) {
    if (w < nearBy) { near = true; return {x, y, w - kBehind}; }
    float z = 1 / w;
    return {x * z, y * z, z};
}

uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t out = 0;
    for (int s = 0; s < 32; s += 8) {
        float x = a >> s & 255, y = b >> s & 255;
        out |= uint32_t(x + (y - x) * t) << s;
    }
    return out;
}

// One triangle of a strip that crosses the near plane.
void clipped(const Corner *c, bool odd) {
    Corner out[4];
    int n = 0;
    for (int i = 0; i < 3; ++i) {
        const Corner &a = c[i], &b = c[(i + 1) % 3];
        bool ia = a.w >= nearBy, ib = b.w >= nearBy;
        if (ia) out[n++] = a;
        if (ia != ib) {
            float t = (nearBy - a.w) / (b.w - a.w);
            out[n++] = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, nearBy,
                        {a.look.u + (b.look.u - a.look.u) * t, a.look.v + (b.look.v - a.look.v) * t, mix(a.look.argb, b.look.argb, t)}};
        }
    }
    if (n < 3) return;
    static const int even3[] = {0, 1, 2}, odd3[] = {0, 2, 1}, even4[] = {0, 1, 3, 2}, odd4[] = {0, 3, 1, 2};
    const int *order = n == 3 ? (odd ? odd3 : even3) : (odd ? odd4 : even4);
    for (int i = 0; i < n; ++i) {
        const Corner &v = out[order[i]];
        float z = 1 / v.w;
        send(v.x * z, v.y * z, z * depth, v.look.u, v.look.v, v.look.argb, i == n - 1);
    }
}

// Strips with the look of their corners from "look(k)". "near": some points are in front of the near plane.
template <class Get> inline void strips(const uint16_t *index, int count, const Point *p, bool near, Get look) {
    if (!near && budget >= count) {         // nearly always
        budget -= count;
        float deep = depth;
        for (const uint16_t *end = index + count; index < end; ++index) {
            int k = *index & 0x7fff;
            const Point &at = p[k];
            const Look l = look(k);
            pvr_vertex_t *to = static_cast<pvr_vertex_t *>(pvr_dr_target());
            to->flags = *index & 0x8000 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            to->x = at.x; to->y = at.y; to->z = at.z * deep; to->u = l.u; to->v = l.v; to->argb = l.argb; to->oargb = 0;
            pvr_dr_commit(to);
        }
        return;
    }
    auto corner = [&](int k) {
        const Point &q = p[k];
        if (q.z <= 0) return Corner{q.x, q.y, q.z + kBehind, look(k)};
        float w = 1 / q.z;
        return Corner{q.x * w, q.y * w, w, look(k)};
    };
    int start = 0;
    while (start < count) {
        int end = start;
        bool cut = false, any = false;
        for (;; ++end) {
            bool in = p[index[end] & 0x7fff].z > 0;
            cut |= !in;
            any |= in;
            if (index[end] & 0x8000) break;
        }
        int length = end - start + 1;
        if (any && budget < (cut ? length * 4 : length)) drawStats.dropped += length;
        else if (!cut) {
            for (int i = start; i <= end; ++i) {
                const Point &at = p[index[i] & 0x7fff];
                const Look l = look(index[i] & 0x7fff);
                send(at.x, at.y, at.z * depth, l.u, l.v, l.argb, i == end);
            }
        } else if (any) {
            for (int i = 0; i + 2 < length; ++i) {
                Corner c[3];
                for (int k = 0; k < 3; ++k) c[k] = corner(index[start + i + k] & 0x7fff);
                clipped(c, i & 1);
            }
        }
        start = end + 1;
    }
}

void setCamera(const Camera &c) {
    constexpr float k = F_PI / 180;
    float cy = cosf(c.yaw * k), sy = sinf(c.yaw * k), cp = cosf(c.pitch * k), sp = -sinf(c.pitch * k), cr = cosf(c.roll * k), sr = sinf(c.roll * k);
    Vec eye = c.eye, ahead{cp * cy, cp * sy, sp}, right0{sy, -cy, 0}, up0{-sp * cy, -sp * sy, cp};
    Vec right = right0 * cr - up0 * sr, up = up0 * cr + right0 * sr;
    float side = tanf(c.fov * k / 2);
    if (area.w > area.h * 2) side *= 1.4f;      // two players: wide and low, or little would be seen above and below
    float height = side * area.h / area.w;
    focus = area.w * 0.5f / side;
    Vec x = right * focus + ahead * (area.x + area.w * 0.5f), y = up * -focus + ahead * (area.y + area.h * 0.5f);
    // columns: x, y (times w), unused, w
    float m[4][4] = {{x.x, y.x, 0, ahead.x}, {x.y, y.y, 0, ahead.y}, {x.z, y.z, 0, ahead.z},
                     {-dot(x, eye), -dot(y, eye), 1, -dot(ahead, eye)}};
    memcpy(camera, m, sizeof(m));
    cameraAxis[0] = ahead; cameraAxis[1] = right * -1; cameraAxis[2] = up;
    Vec n[5] = {ahead * side + right, ahead * side - right, ahead * height + up, ahead * height - up, ahead * -1};
    for (int i = 0; i < 5; ++i) {
        n[i] = n[i] * (1 / sqrtf(dot(n[i], n[i])));
        frustum[i] = {n[i], dot(n[i], eye)};
    }
    frustum[4].d -= farAway;
}

int boxSides(const int16_t *low, const int16_t *high, float scale, int sides) {
    if (!sides) return 0;
    float x = (low[0] + high[0]) * scale * 0.5f, y = (low[1] + high[1]) * scale * 0.5f, z = (low[2] + high[2]) * scale * 0.5f;
    float wide = high[0] * scale - x, deep = high[1] * scale - y, tall = high[2] * scale - z;
    int cut = 0;
    for (int i = 0; i < 5; ++i) {
        if (!(sides >> i & 1)) continue;
        const Plane &p = frustum[i];
        float d = p.n.x * x + p.n.y * y + p.n.z * z - p.d, r = fabsf(p.n.x) * wide + fabsf(p.n.y) * deep + fabsf(p.n.z) * tall;
        if (d < -r) return -1;
        if (d < r) cut |= 1 << i;
    }
    return cut;
}

bool ballInside(Vec at, float radius) {
    for (const Plane &p : frustum) if (dot(p.n, at) + radius < p.d) return false;
    return true;
}

Vec corner(const Surface &s, int i) {
    const Vertex &v = scene->vertex(s.vert)[scene->indexes[s.index + i] & 0x7fff];
    return {v.p[0] * 0.25f, v.p[1] * 0.25f, v.p[2] * 0.25f};
}

Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// Only for flat ones: do we look at the side that is not drawn?
bool fromBehind(const Surface &s) {
    Vec a = corner(s, 0), n = cross(corner(s, 1) - a, corner(s, 2) - a);
    const float d = dot(n, viewer - a);
    return d > 0 && (viewCount < 2 || d * d > kMoved * kMoved * dot(n, n));     // also from where it may be used again
}

bool flat(const Surface &s) {
    if (s.indexes < 3 || scene->materials[s.material].flags & MAT_TWO_SIDED) return false;
    Vec a = corner(s, 0), n = cross(corner(s, 1) - a, corner(s, 2) - a);
    float size = sqrtf(dot(n, n));
    if (size < 16) return false;
    for (int i = 0, start = 0; i < s.indexes; ++i) {
        if (fabsf(dot(n, corner(s, i) - a)) > size * 0.5f) return false;
        if (i >= start + 2) {               // all triangles on the same side
            Vec b = corner(s, i - 2), m = cross(corner(s, i - 1) - b, corner(s, i) - b);
            if (dot(m, n) * ((i - start) & 1 ? -1 : 1) < 0) return false;
        }
        if (scene->indexes[s.index + i] & 0x8000) start = i + 1;
    }
    return true;
}

void add(int number, int mover) {
    const Surface &s = scene->surfaces[number];
    if (!s.indexes || visibleCount == kMaxSurfaces) return;
    visible[visibleCount] = {uint16_t(number), first[s.material], int16_t(mover), false, false, -1};
    first[s.material] = int16_t(visibleCount++);
}

// Corners of a surface on the screen, kept for the layer of the light.
const Point *project(const Map &map, Visible &v, const Surface &s) {
    if (v.point < 0) {
        if (usedPoints + s.verts > kCache) return nullptr;
        v.point = usedPoints;
        usedPoints += s.verts;
        const Vertex *from = map.vertex(s.vert);
        if (v.mover != loadedMover) {
            loadedMover = v.mover;
            mat_load(v.mover < 0 ? &camera : &movers[v.mover]);
        }
        Point *to = points + v.point;
        for (int i = 0; i < s.verts; ++i, ++from, ++to) {
            float x = from->p[0] * 0.25f, y = from->p[1] * 0.25f, z = from->p[2] * 0.25f, w;
            mat_trans_single3_nodivw(x, y, z, w);
            *to = screenPoint(x, y, w, v.near);
        }
    }
    return points + v.point;
}

bool lightmapped(const Surface &s, const Point *p) {
    if (s.page < 0) return false;
    const float least = 1 / (viewCount > 2 ? kLightmapFarSmall : kLightmapFar);
    for (int i = 0; i < s.verts; ++i) if (p[i].z > least || p[i].z <= 0) return true;
    return false;
}

void drawSurfaces(const Map &map, int list) {
    mat_load(&camera);
    loadedMover = -1;
    for (size_t m = 0; m < map.materials.count; ++m) {
        if (first[m] < 0 || listOf(map.materials[m]) != list) continue;
        send(headers[m]);
        for (int n = first[m]; n >= 0; n = visible[n].next) {
            const Surface &s = map.surfaces[visible[n].surface];
            const Point *p = project(map, visible[n], s);
            if (!p) { drawStats.dropped += s.verts; continue; }
            const Vertex *v = map.vertex(s.vert);
            // White, with the light on top: only when there is room for both.
            // Otherwise the light at the corners must do.
            bool lit = list == PVR_LIST_OP_POLY && lightmapped(s, p) && budget > s.indexes * 4;
            int before = budget;
            if (lit) strips(&map.indexes[s.index], s.indexes, p, visible[n].near, [=](int k) { return Look{v[k].t[0] * (1 / 256.f), v[k].t[1] * (1 / 256.f), 0xffffffffu}; });
            else strips(&map.indexes[s.index], s.indexes, p, visible[n].near, [=](int k) { return Look{v[k].t[0] * (1 / 256.f), v[k].t[1] * (1 / 256.f), colour(v[k].c)}; });
            visible[n].lit = lit;
            if (lit) { forLight += before - budget; budget -= before - budget; }
            else if (visible[n].point + s.verts == usedPoints) usedPoints = visible[n].point;      // only the light needs them again
        }
    }
}

void drawLight(const Map &map) {
    int page = -1;
    budget += forLight;
    for (int n = views[viewNow].surfaces[0]; n < views[viewNow].surfaces[1]; ++n) {
        if (!visible[n].lit) continue;
        const Surface &s = map.surfaces[visible[n].surface];
        if (page != s.page) send(lightHeaders[page = s.page]);
        const Vertex *v = map.vertex(s.vert);
        strips(&map.indexes[s.index], s.indexes, points + visible[n].point, visible[n].near, [=](int k) {
            return Look{v[k].l[0] * (1 / 256.f), v[k].l[1] * (1 / 256.f), 0xffffffffu};
        });
    }
}

void drawModels(const Map &map, int list) {
    static_assert(sizeof(Point) == 12);
    Point *local = points + usedPoints;          // the rest of the memory for corners
    int room = kCache - usedPoints;
    for (int n = views[viewNow].models[0]; n < views[viewNow].models[1]; ++n) {
        const Placed &m = map.placed[models[n].placed];
        bool loaded = false;
        for (int k = 0; k < m.parts; ++k) {
            const Part &part = map.parts[m.part + k];
            if (listOf(map.materials[part.material]) != list || part.verts > room) continue;
            if (!loaded) {
                matrix_t own __attribute__((aligned(32))) = {
                    {m.axis[0].x, m.axis[0].y, m.axis[0].z, 0}, {m.axis[1].x, m.axis[1].y, m.axis[1].z, 0},
                    {m.axis[2].x, m.axis[2].y, m.axis[2].z, 0}, {m.origin.x, m.origin.y, m.origin.z, 1}};
                mat_load(&camera);
                mat_apply(&own);
                loaded = true;
            }
            bool coarse = models[n].coarse && list == PVR_LIST_OP_POLY;     // leaves stay
            int verts = coarse ? part.farVerts : part.verts;
            const MeshVertex *v = &map.meshVerts[part.vert];
            const uint16_t *light = &map.light[m.light + part.light];
            bool near = false;
            for (int i = 0; i < verts; ++i) {
                float x = v[i].p.x, y = v[i].p.y, z = v[i].p.z, w;
                mat_trans_single3_nodivw(x, y, z, w);
                local[i] = screenPoint(x, y, w, near);
            }
            send(headers[part.material]);
            strips(&map.meshIndexes[part.index + (coarse ? part.indexes : 0)], coarse ? part.farIndexes : part.indexes, local, near, [=](int i) {
                return Look{v[i].u, v[i].v, colour(light[i])};
            });
        }
    }
}

inline void loadBone(const FigurePart &f, int bone, Vec &light) {
    const matrix_t &m = bones[f.bones + f.map[bone]];
    mat_load(&m);
    light = {m[0][2], m[1][2], m[2][2]};
}

void drawFigureParts(const Map &map, int list) {
    Point *local = points + usedPoints;
    static uint8_t shade[1000];
    int room = kCache - usedPoints;
    for (int n = views[viewNow].parts[0]; n < views[viewNow].parts[1]; ++n) {
        const FigurePart &f = parts[n];
        const FigureSurface &s = map.figureSurfaces[f.surface];
        if (listOf(map.materials[f.material]) != list || s.verts > room || s.verts > sizeof(shade)) continue;
        const FigureVertex *v = &map.figureVerts[s.vert];
        const Extra *e = &map.extras[s.extra];
        int bone = -1, whole = s.verts - s.blended;
        bool near = false;
        const uint8_t skip = f.coarse ? 128 : 0;
        Vec light{0, 0, 0};
        nearBy = f.near ? 1 : kNear;
        depth = f.near ? 12 : 1;
        for (int i = 0; i < s.verts; ++i) {
            if (v[i].bone & skip) continue;
            if ((v[i].bone & 127) != bone) loadBone(f, bone = v[i].bone & 127, light);
            float x = v[i].p[0], y = v[i].p[1], z = v[i].p[2], w = i < whole ? 1 : (255 - e[i - whole].weight) * (1 / 255.f);
            mat_trans_nodiv(x, y, z, w);
            local[i] = i < whole ? screenPoint(x, y, w, near) : Point{x, y, w};
            float d = dot(normals[v[i].normal], light);
            shade[i] = uint8_t(d > 0 ? 8 + d * 23 : 8 + d * 5);
        }
        bone = -1;
        for (int i = whole; i < s.verts; ++i) {
            if (v[i].bone & skip) continue;
            const Extra &q = e[i - whole];
            if (q.bone != bone) loadBone(f, bone = q.bone, light);
            float x = q.p[0], y = q.p[1], z = q.p[2], w = q.weight * (1 / 255.f);
            mat_trans_nodiv(x, y, z, w);
            local[i] = screenPoint(local[i].x + x, local[i].y + y, local[i].z + w, near);
        }
        uint32_t colours[32];
        for (int i = 0; i < 32; ++i) {
            uint32_t c = 0xff000000u;
            for (int k = 0; k < 3; ++k) {
                int part = f.light[k] * (i + 9) >> 5;
                c |= uint32_t(part > 255 ? 255 : part) << (16 - 8 * k);
            }
            colours[i] = c;
        }
        send(headers[f.material]);
        strips(&map.figureIndexes[s.index + (f.coarse ? s.indexes : 0)], f.coarse ? s.farIndexes : s.indexes, local, near, [&](int i) {
            return Look{v[i].u * s.us, v[i].v * s.vs, colours[shade[i]]};
        });
    }
    nearBy = kNear;
    depth = 1;
}

// Six pictures around the eye, behind everything else.
void drawSky(const Map &map, Vec eye) {
    // right, back, left, front, up, down: centre, to the right, down
    static const Vec sides[6][3] = {
        {{1, 0, 0}, {0, -1, 0}, {0, 0, -1}}, {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}}, {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}},
        {{0, -1, 0}, {-1, 0, 0}, {0, 0, -1}}, {{0, 0, 1}, {0, -1, 0}, {1, 0, 0}}, {{0, 0, -1}, {0, -1, 0}, {-1, 0, 0}}};
    static const uint16_t index[] = {0, 1, 2, 0x8003};
    float size = farAway * 1.5f;
    mat_load(&camera);
    for (int i = 0; i < 6; ++i) {
        if (map.info[0].sky[i] < 0) continue;
        Point p[4];
        bool near = false;
        for (int k = 0; k < 4; ++k) {
            Vec at = eye + (sides[i][0] + sides[i][1] * (k & 1 ? 1.f : -1.f) + sides[i][2] * (k & 2 ? 1.f : -1.f)) * size;
            float x = at.x, y = at.y, z = at.z, w;
            mat_trans_single3_nodivw(x, y, z, w);
            p[k] = screenPoint(x, y, w, near);
        }
        send(headers[map.info[0].sky[i]]);
        strips(index, 4, p, near, [&](int k) { return Look{k & 1 ? 0.998f : 0.002f, k & 2 ? 0.998f : 0.002f, 0xffffffffu}; });
    }
}
}

bool drawInit(const Map &map, const char *textureFile, void (*cleared)(), int players) {
    pvr_init_params_t params = {};
    params.opb_sizes[PVR_LIST_OP_POLY] = PVR_BINSIZE_32;
    params.opb_sizes[PVR_LIST_TR_POLY] = PVR_BINSIZE_32;
    params.opb_sizes[PVR_LIST_PT_POLY] = PVR_BINSIZE_16;
    params.vertex_buf_size = kVertexBuffer;
    params.autosort_disabled = 1;           // the layers come in the right order
    params.opb_overflow_count = 3;
    if (pvr_init(&params) < 0) return false;
    if (cleared) cleared();

    for (int i = 0; i < 256; ++i) {         // tools/mohdata/figures.py, normal_table()
        float z = 1 - (2 * i + 1) / 256.f, a = i * 2.399963229728653f, r = sqrtf(1 - z * z);
        normals[i] = {r * cosf(a), r * sinf(a), z};
    }
    boneRoom = players > 1 ? kMaxBones : 1100;
    bones = static_cast<matrix_t *>(aligned_alloc(32, boneRoom * sizeof(matrix_t)));
    if (!bones) return false;
    size_t n = map.materials.count;
    memory = static_cast<pvr_ptr_t *>(calloc(n, sizeof(*memory)));
    headers = static_cast<pvr_poly_hdr_t *>(aligned_alloc(32, n * sizeof(*headers)));
    lightHeaders = headers + map.info[0].page;
    points = static_cast<Point *>(malloc(kCache * sizeof(*points)));
    visible = static_cast<Visible *>(malloc(kMaxSurfaces * sizeof(*visible)));
    if (players > 1) {
        habits = static_cast<Habit *>(calloc(players, sizeof(*habits)));
        for (int i = 0; i < players; ++i) habits[i].surface = static_cast<uint16_t *>(malloc(kMaxSurfaces / players * sizeof(uint16_t)));
    }
    firsts = static_cast<int16_t *>(malloc(n * players * sizeof(*firsts)));
    surfaceFrame = static_cast<uint32_t *>(calloc(map.surfaces.count, sizeof(uint32_t)));
    modelFrame = static_cast<uint32_t *>(calloc(map.placed.count + 1, sizeof(uint32_t)));
    uint32_t most = 0;
    for (size_t i = 0; i < n; ++i) if (map.materials[i].bytes > most) most = map.materials[i].bytes;
    uint8_t *buffer = static_cast<uint8_t *>(aligned_alloc(32, (most + 63) & ~31u));
    Disc f;
    bool found = discOpen(f, textureFile);
    if (!memory || !headers || !points || !visible || !firsts || !surfaceFrame || !modelFrame || !buffer || !found) return false;
    for (size_t i = 0; i < n; ++i) {
        const Material &m = map.materials[i];
        uint32_t bytes = (m.bytes + 31) & ~31u;
        memory[i] = pvr_mem_malloc(bytes);
        const size_t got = memory[i] ? discRead(f, buffer, bytes) : 0;
        if (got != bytes) {
            printf("[moh] texture %d of %d %s: %u of %u bytes, %u bytes of video memory free\n", int(i), int(n), memory[i] ? "is cut off" : "does not fit", unsigned(got), unsigned(bytes), unsigned(pvr_mem_available()));
            return false;
        }
        pvr_txr_load(buffer, memory[i], bytes);
        bool light = int(i) >= map.info[0].page;
        compile(m, memory[i], light ? PVR_LIST_TR_POLY : listOf(m), headers[i], light);
    }
    free(buffer);
    scene = &map;
    int flats = 0;
    for (size_t i = 0; i < map.surfaces.count; ++i) flats += surfaceFrame[i] = map.surfaces[i].indexes && flat(map.surfaces[i]);
    printf("[moh] %d of %d surfaces are flat\n", flats, int(map.surfaces.count));
    pvr_set_pal_format(PVR_PAL_ARGB8888);
    for (size_t i = 0; i < map.palettes.count; ++i) pvr_set_pal_entry(i, map.palettes[i]);
    size_t pages = map.palettes.count / 256;
    spriteHeaders = static_cast<pvr_poly_hdr_t *>(aligned_alloc(32, pages * 4 * sizeof(*spriteHeaders)));
    if (!spriteHeaders) return false;
    for (size_t i = 0; i < pages * 4; ++i) {
        const Material &m = map.materials[map.spritePage[0] + i / 4];
        int kind = i % 4;
        pvr_poly_cxt_t c;
        pvr_poly_cxt_txr(&c, PVR_LIST_TR_POLY, format(m), m.size, m.size, memory[map.spritePage[0] + i / 4], PVR_FILTER_BILINEAR);
        c.gen.culling = PVR_CULLING_NONE;
        c.gen.fog_type = kind == SPRITE_BLEND ? PVR_FOG_TABLE : PVR_FOG_DISABLE;
        c.depth.write = PVR_DEPTHWRITE_DISABLE;
        if (kind == 3) c.depth.comparison = PVR_DEPTHCMP_ALWAYS;
        c.txr.env = PVR_TXRENV_MODULATEALPHA;
        c.blend.src = kind == SPRITE_FILTER ? PVR_BLEND_DESTCOLOR : PVR_BLEND_SRCALPHA;
        c.blend.dst = kind == SPRITE_ADD ? PVR_BLEND_ONE : kind == SPRITE_FILTER ? PVR_BLEND_ZERO : PVR_BLEND_INVSRCALPHA;
        pvr_poly_compile(&spriteHeaders[i], &c);
    }
    for (int side : map.info[0].sky) if (side >= 0) {     // no fog, no culling
        pvr_poly_cxt_t c;
        const Material &m = map.materials[side];
        pvr_poly_cxt_txr(&c, PVR_LIST_OP_POLY, format(m), m.size, m.size, memory[side], PVR_FILTER_BILINEAR);
        c.gen.culling = PVR_CULLING_NONE;
        c.gen.fog_type = PVR_FOG_DISABLE;
        c.txr.uv_clamp = PVR_UVCLAMP_UV;
        pvr_poly_compile(&headers[side], &c);
    }
    const Info &info = map.info[0];
    farAway = farthest = info.far > 0 ? info.far : 12000;
    memset(needed, 0, sizeof(needed));
    memset(lost, 0, sizeof(lost));
    pvr_set_bg_color(info.fog[0], info.fog[1], info.fog[2]);
    if (info.far > 0) {
        pvr_fog_table_color(1, info.fog[0], info.fog[1], info.fog[2]);
        pvr_fog_table_linear(farAway * 0.3f, farAway);
    }
    printf("[moh] textures loaded, %lu bytes of video memory free\n", (unsigned long)pvr_mem_available());
    return true;
}

Part2D drawPart(int view, int count) {
    if (count == 1) return {0, 0, 640, 480};
    const int low = kBandTop + kBandHigh;
    if (count == 2) return {0, view ? low : 0, 640, kBandTop};
    return {view & 1 ? 320 : 0, view & 2 ? low : 0, 320, kBandTop};
}

void drawStart(const Map &map, int count) {
    scene = &map;
    drawStats = {};
    visibleCount = modelCount = usedPoints = moverCount = partCount = boneCount = 0;
    viewCount = 0;
    viewNow = -1;
    for (int i = 0; i < count; ++i) views[i].part = drawPart(i, count);
}

void drawBegin(const Map &map, const Camera &c) {
    closeView();
    View &v = views[viewNow = viewCount++];
    area = v.part;
    first = v.first = firsts + (v.part.w == 640 && v.part.h == 480 ? 0 : viewNow * map.materials.count);
    v.surfaces[0] = visibleCount; v.models[0] = modelCount; v.parts[0] = partCount;
    viewer = v.viewer = c.eye;
    ++frame;
    memset(first, -1, map.materials.count * sizeof(*first));
    setCamera(c);
    memcpy(v.camera, camera, sizeof(camera));
    memcpy(v.axis, cameraAxis, sizeof(cameraAxis));
    v.focus = focus;
    hiders = 0;
    memcpy(narrow, frustum, sizeof(narrow));
    if (viewCount < 2) return;
    for (int i = 0; i < 5; ++i) {
        Plane &p = frustum[i];
        if (i < 4) p.n = p.n + cameraAxis[0] * kTurned;     // not quite of length 1 any more, a little wider for it
        p.d = i < 4 ? dot(p.n, viewer) - kMoved * 1.1f : p.d - 2 * kMoved - farAway * kTurned * 0.6f;
    }
    const unsigned time = (frame / viewCount + viewNow * 15) % 61;      // 0 to 3: without, 4 to 11: with, then what was better
    const bool tries = habits[viewNow].hides || !((frame / viewCount + viewNow * 15) / 61 + viewNow & 3);     // seldom where it was of no use
    hiding = DRAW_USES(1) && time > 3 && (habits[viewNow].hides || (tries && time < 12));
    const float side = area.w * kTurned, high = area.h * kTurned;
    if (hiding) hideBegin(camera, area.x - side, area.y - high, area.w + 2 * side, area.h + 2 * high);
}

bool drawHides() { return viewCount > 1 && hiding; }
bool drawHidden(Vec low, Vec high) { return viewCount > 1 && hiding && hidden(&low.x, &high.x); }
void drawPace(unsigned us) { pace += (float(us > 80000 ? 80000 : us) - pace) * 0.1f; }     // one long picture says nothing

int drawBoxSides(const int16_t *low, const int16_t *high, int sides) { return boxSides(low, high, 1, sides); }
bool drawBallInside(Vec at, float radius) { return ballInside(at, radius); }
float drawSize(Vec at, float radius) {
    Vec d = at - viewer;
    float far = dot(d, d);
    return radius * radius >= far ? 1e6f : radius * focus / sqrtf(far);
}

bool drawAgain(int cluster) {
    if (viewCount < 2) return false;
    Habit &h = habits[viewNow];
    const Vec way = viewer - h.eye;
    const float far = hiding ? kMovedHiding : kMoved;       // a step aside, and much more comes into sight behind a corner
    const float turn = 1 - kTurned * kTurned * 0.18f;     // in the corners of the picture a turn moves less of the margin
    if (!DRAW_USES(16) || !h.again || h.cluster != cluster || h.hid != hiding || h.focus != focus || dot(way, way) > far * far
        || dot(h.ahead, cameraAxis[0]) < turn || dot(h.up, cameraAxis[2]) < turn) return false;
    h.again = false;
    for (int i = 0; i < h.surfaces; ++i) add(h.surface[i], -1);
    for (int i = 0; i < h.models && modelCount < kMaxModels; ++i) models[modelCount++] = h.model[i];
    memcpy(frustum, narrow, sizeof(narrow));
    return true;
}

void drawKept(int cluster) {
    if (viewCount < 2) return;
    Habit &h = habits[viewNow];
    const View &v = views[viewNow];
    const int count = visibleCount - v.surfaces[0], count2 = modelCount - v.models[0];
    const unsigned time = (frame / viewCount + viewNow * 15) % 61;
    if (!DRAW_USES(1)) ;
    else if (time < 4) h.without = count;
    else if (time < 12 && hiding) h.hides = h.without - count > kWorth;
    h.again = count <= kMaxSurfaces / viewCount && count2 <= kMaxModels / 4;
    h.eye = viewer; h.ahead = cameraAxis[0]; h.up = cameraAxis[2]; h.focus = focus;
    h.cluster = cluster; h.hid = hiding;
    if (h.again) {
        h.surfaces = count; h.models = count2;
        for (int i = 0; i < count; ++i) h.surface[i] = visible[v.surfaces[0] + i].surface;
        memcpy(h.model, models + v.models[0], count2 * sizeof(*models));
    }
    memcpy(frustum, narrow, sizeof(narrow));
}

void drawSurface(int number, int sides) {
    uint32_t &seen = surfaceFrame[number];
    if (seen >> 5 == frame) return;
    seen = frame << 5 | (seen & 31);
    const Surface &s = scene->surfaces[number];
    if (!s.indexes) return;
    if (boxSides(s.low, s.high, 0.25f, sides) < 0 || ((seen & 1) && fromBehind(s))) return;
    if (viewCount > 1) {
        const Vec size{float(s.high[0] - s.low[0]), float(s.high[1] - s.low[1]), float(s.high[2] - s.low[2])};     // quarters
        const Vec away{(s.low[0] + s.high[0]) * 0.125f - viewer.x, (s.low[1] + s.high[1]) * 0.125f - viewer.y, (s.low[2] + s.high[2]) * 0.125f - viewer.z};
        const float far = dot(away, away), most = fmaxf(size.x, fmaxf(size.y, size.z)) * focus * 0.25f;
        if (viewCount > 2 && DRAW_USES(2) && most * most < far * (kTiny * kTiny)) return;
        if (hiding) {
            // what was seen lately is looked at only now and then: at worst it is drawn for nothing
            const uint32_t mine = 2u << viewNow;
            if (seen & mine || !((number + (frame >> 2)) & 3)) {
                if (hidden(s)) { seen |= mine; return; }
                seen &= ~mine;
            }
            const float sides = size.x * size.y + size.y * size.z + size.z * size.x;
            if (hiders < kHiders && sides * focus * focus * (1 / 16.f) > far * (area.w * area.h * kHides)) {
                const Material &m = scene->materials[s.material];
                if (m.kind == KIND_OPAQUE) { hideDraw(*scene, s, m.flags & MAT_TWO_SIDED); ++hiders; }
            }
        }
    }
    add(number, -1);
}

void drawPlaced(int number, bool (*seen)(int number, Vec at, float radius)) {
    if (modelFrame[number] == frame) return;
    modelFrame[number] = frame;
    const Placed &m = scene->placed[number];
    if (m.parts && modelCount < kMaxModels && ballInside(m.origin, m.radius)) {
        float size = drawSize(m.origin, m.radius);
        if (size > 2 && !drawHidden(m.origin - Vec{m.radius, m.radius, m.radius}, m.origin + Vec{m.radius, m.radius, m.radius}) && seen(number, m.origin, m.radius)) models[modelCount++] = {uint16_t(number), size < kCoarseModel};
    }
}

void drawMover(int number, const Vec axis[3], Vec origin) {
    if (size_t(number) >= scene->movers.count || moverCount == kMaxMovers) return;
    matrix_t own __attribute__((aligned(32))) = {
        {axis[0].x, axis[0].y, axis[0].z, 0}, {axis[1].x, axis[1].y, axis[1].z, 0}, {axis[2].x, axis[2].y, axis[2].z, 0}, {origin.x, origin.y, origin.z, 1}};
    mat_load(&camera);
    mat_apply(&own);
    mat_store(&movers[moverCount]);
    const Mover &m = scene->movers[number];
    for (int i = 0; i < m.surfaces; ++i) add(m.surface + i, moverCount);
    ++moverCount;
}

void drawFigure(const Vec axis[3], Vec o, bool near, bool coarse) {
    matrix_t own __attribute__((aligned(32))) = {
        {axis[0].x, axis[0].y, axis[0].z, 0}, {axis[1].x, axis[1].y, axis[1].z, 0}, {axis[2].x, axis[2].y, axis[2].z, 0}, {o.x, o.y, o.z, 1}};
    mat_load(&camera);
    mat_apply(&own);
    mat_store(&owner);
    const Vec sun{0.36f, 0.24f, 0.9f};
    float size = 1 / sqrtf(dot(axis[0], axis[0]));
    ownerLight = Vec{dot(axis[0], sun), dot(axis[1], sun), dot(axis[2], sun)} * size;
    ownerNear = near;
    ownerCoarse = coarse;
    ++drawStats.figures;
}

int drawBones(int count) {
    if (boneCount + count > boneRoom) return -1;
    int first = boneCount;
    boneCount += count;
    return first;
}

void drawBone(int number, const float b[4][3], float s) {
    matrix_t own __attribute__((aligned(32))) = {
        {b[0][0] * s, b[0][1] * s, b[0][2] * s, 0}, {b[1][0] * s, b[1][1] * s, b[1][2] * s, 0}, {b[2][0] * s, b[2][1] * s, b[2][2] * s, 0}, {b[3][0], b[3][1], b[3][2], 1}};
    matrix_t &to = bones[number];
    mat_load(&owner);
    mat_apply(&own);
    mat_store(&to);
    for (int i = 0; i < 3; ++i) to[i][2] = b[i][0] * ownerLight.x + b[i][1] * ownerLight.y + b[i][2] * ownerLight.z;
}

void drawFigurePart(int surface, int material, int firstBone, const uint8_t *map, const float light[3]) {
    if (partCount == kMaxParts || !scene->figureSurfaces[surface].indexes) return;
    FigurePart &f = parts[partCount++];
    f = {uint16_t(surface), uint16_t(material), int16_t(firstBone), ownerNear, ownerCoarse, map, {}};
    for (int k = 0; k < 3; ++k) f.light[k] = uint8_t(light[k] < 0 ? 0 : light[k] > 255 ? 255 : light[k]);
}

void drawSprite(const Sprite &s, const Vec corner[4], uint32_t argb, bool near, float closer) {
    static const uint16_t index[] = {0, 1, 2, 0x8003};
    const pvr_poly_hdr_t *h = &spriteHeaders[s.page * 4 + s.kind];
    if (lastHeader != h) { send(*h); lastHeader = h; mat_load(&camera); }
    Point p[4];
    bool cut = false;
    nearBy = near ? 1 : kNear;
    depth = near ? 13 : closer;
    for (int i = 0; i < 4; ++i) {
        float x = corner[i].x, y = corner[i].y, z = corner[i].z, w;
        mat_trans_single3_nodivw(x, y, z, w);
        p[i] = screenPoint(x, y, w, cut);
    }
    float u = s.u / 256.f, v = s.v / 256.f, uw = s.w / 256.f, vh = s.h / 256.f;
    strips(index, 4, p, cut, [&](int k) { return Look{u + (k & 1 ? uw : 0), v + (k & 2 ? vh : 0), argb}; });
    nearBy = kNear;
    depth = 1;
}

namespace {
void screen(int page) {
    const pvr_poly_hdr_t *h = &spriteHeaders[page * 4 + 3];
    if (lastHeader != h) { send(*h); lastHeader = h; }
}
}

void drawPicture(const Sprite &s, float x, float y, float w, float h, uint32_t argb, float turn, float from, float to) {
    if (budget < 100) return;
    screen(s.page);
    x += cornerX;
    y += cornerY;
    float cx = x + w / 2, cy = y + h / 2, a = turn * F_PI / 180, c = cosf(a), n = sinf(a);
    for (int k = 0; k < 4; ++k) {
        float dx = k & 1 ? w / 2 : -w / 2, dy = h * ((k & 2 ? to : from) - 0.5f);
        send(cx + dx * c - dy * n, cy + dx * n + dy * c, 100, (s.u + (k & 1 ? s.w : 0)) / 256.f, (s.v + s.h * (k & 2 ? to : from)) / 256.f, argb, k == 3);
    }
}

void drawPictureMirrored(const Sprite &s, float x, float y, float w, float h, uint32_t argb, bool right, bool down) {
    if (budget < 100) return;
    screen(s.page);
    x += cornerX;
    y += cornerY;
    for (int k = 0; k < 4; ++k)
        send(x + (k & 1 ? w : 0), y + (k & 2 ? h : 0), 100, (s.u + (((k & 1) != 0) != right ? s.w : 0)) / 256.f, (s.v + (((k & 2) != 0) != down ? s.h : 0)) / 256.f, argb, k == 3);
}

float drawText(const char *text, float x, float y, uint32_t argb, bool really) {
    if (really) { screen(1); x += cornerX; y += cornerY; }
    float start = x;
    for (; *text; ++text) {
        const Letter &l = scene->letters[uint8_t(*text)];
        if (really && l.w && *text != ' ' && budget > 100)
            for (int k = 0; k < 4; ++k)
                send(x + (k & 1 ? l.w : 0), y + (k & 2 ? l.h : 0), 100, (l.x + (k & 1 ? l.w : 0)) / 256.f, (l.y + (k & 2 ? l.h : 0)) / 256.f, argb, k == 3);
        x += l.w + 1;
    }
    return x - start;
}

namespace {
void mark(unsigned number) {
    pvr_poly_cxt_t c;
    pvr_poly_hdr_t h;
    pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY);
    c.gen.alpha = PVR_ALPHA_DISABLE;
    c.gen.culling = PVR_CULLING_NONE;
    c.gen.fog_type = PVR_FOG_DISABLE;
    c.depth.comparison = PVR_DEPTHCMP_ALWAYS;
    c.blend.src = PVR_BLEND_ONE;
    c.blend.dst = PVR_BLEND_ZERO;
    pvr_poly_compile(&h, &c);
    send(h);
    unsigned bits = number << 2 | 1;        // in front white and black, so that it can be found
    for (int i = 0; i < 40; ++i) for (int k = 0; k < 4; ++k)
        send((i + (k & 1)) * 16.f, k & 2 ? 480 : 472, 200, 0, 0, i < 22 && bits >> i & 1 ? 0xffffffffu : 0xff000000u, k == 3);
}
}

namespace {
// Several players: who looks at a wall leaves room for who looks over the harbour.
void shareOut(int all) {
    int want[kViews], sum = 0;
    for (int i = 0; i < viewCount; ++i) sum += want[i] = (needed[i] + lost[i]) * 5 / 4 + 1000;
    for (int i = 0; i < viewCount; ++i)
        views[i].had = views[i].budget = sum > all ? int(float(all) * want[i] / sum) : want[i] + (all - sum) / viewCount;
}

// When it is still too much, the fog comes nearer until everything in front of it can be drawn.
void reach() {
    if (viewCount < 2 || scene->info[0].far <= 0) return;
    int missing = 0;
    for (int i = 0; i < viewCount; ++i) missing += lost[i];
    const float limit = farthest < kNearestPace ? farthest : kNearestPace;
    float now = missing > 600 ? farAway * 0.93f : missing > 0 ? farAway * 0.98f
        : DRAW_USES(8) && !comparing(7) && pace > kPace && farAway > limit ? fmaxf(farAway * 0.99f, limit) : pace > kPace * 0.9f ? farAway : farAway * 1.004f;
    now = now > farthest ? farthest : now < kNearestFog ? kNearestFog : now;
    if (now == farAway) return;
    farAway = now;
    pvr_fog_table_linear(farAway * 0.3f, farAway);
}
}

void drawEnd(void (*layers)(int view, const Vec camera[3], Vec eye), void (*over)(), void (*handOver)()) {
    const Map &map = *scene;
    closeView();
    const int layerRoom = viewCount > 2 ? kLayersSmall : kLayers / viewCount;
    const int share = (kVertexBuffer / 32 - kHeaders - kMoreHeaders * (viewCount - 1)) / viewCount - layerRoom;
    shareOut(share * viewCount);
    for (int i = 0; i < viewCount; ++i) views[i].forLight = lost[i] = 0;
    drawStats.surfaces = visibleCount;
    drawStats.models = modelCount;
    drawStats.movers = moverCount;
    uint64_t t0 = timer_us_gettime64();
    pvr_wait_ready();
    drawStats.waited = timer_us_gettime64() - t0;
    clipBits = viewCount > 1 ? 2u << 16 : 0;        // PVR_USERCLIP_INSIDE
    pvr_scene_begin();

    for (int list : {PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY}) {
        pvr_list_begin(pvr_list_t(list));
        for (int i = 0; i < viewCount; ++i) {
            enter(i);
            clipTo(area);
            int last = budget, before = drawStats.dropped;
            auto part = [&](int k) { drawStats.part[k] += last - budget; last = budget; };
            if (list == PVR_LIST_OP_POLY && map.info[0].far <= 0) drawSky(map, viewer);      // otherwise the fog closes the view
            if (list == PVR_LIST_TR_POLY) { last += forLight; drawLight(map); part(3); }
            drawSurfaces(map, list); part(0);
            drawModels(map, list); part(1);
            drawFigureParts(map, list); part(2);
            if (list == PVR_LIST_TR_POLY) {
                lastHeader = nullptr;
                needed[i] = views[i].had - budget;
                budget += layerRoom;            // a full scene never hides the displays
                cornerX = area.x;
                cornerY = area.y;
                if (layers) layers(i, cameraAxis, viewer);
                cornerX = cornerY = 0;
            }
            lost[i] += drawStats.dropped - before;
            leave();
        }
        if (list == PVR_LIST_TR_POLY) {
            clipBits = 0;
            lastHeader = nullptr;
            if (over) { budget = 800; over(); }
            if (drawMark) mark(drawMark());
        }
        pvr_list_finish();
    }
    viewNow = -1;
    t0 = timer_us_gettime64();
    handOver();
    drawStats.held = timer_us_gettime64() - t0;
    pvr_scene_finish();
    for (int i = 0; i < viewCount; ++i) drawStats.vertices += views[i].had + layerRoom - views[i].budget;
    reach();
    drawStats.far = int(farAway);
}
