// The world goes to the PowerVR2 in three lists: opaque surfaces, surfaces with
// holes (leaves, fences), and blended ones. The lightmaps are a second,
// multiplied layer in the blended list ("destination times two").
#include "moh_draw.h"
#include "moh_disc.h"
#include <kos.h>
#include <dc/pvr.h>
#include <dc/matrix.h>
#include <dc/fmath.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

DrawStats drawStats;

namespace {
constexpr float kNear = 4, kWidth = 640, kHeight = 480;
constexpr int kCache = 16000, kMaxSurfaces = 3500, kMaxModels = 400, kMaxMovers = 64, kMaxBones = 1100, kMaxParts = 160, kVertexBuffer = 1472 * 1024;
constexpr int kHeaders = 1500, kLayers = 1500;     // parts of it: headers, and vertices kept for effects and displays
constexpr float kLightmapFar = 2200;    // beyond: the light at the corners will do

struct Point { float x, y, w; };        // screen position times w
struct Visible { uint16_t surface; int16_t next; int16_t mover; int32_t point; };
struct VisibleModel { uint16_t placed; };

pvr_ptr_t *memory;
pvr_poly_hdr_t *headers, *lightHeaders;
Point *points;
int usedPoints, budget;
Visible *visible;
int visibleCount;
VisibleModel models[kMaxModels];
int modelCount;
matrix_t movers[kMaxMovers] __attribute__((aligned(32)));    // camera and place in one
int moverCount, loadedMover;
struct FigurePart { uint16_t surface, material; int16_t bones; bool near; const uint8_t *map; uint8_t light[3]; };
FigurePart parts[kMaxParts];
matrix_t *bones;                        // to the screen; third column: the light, seen from the bone
matrix_t owner __attribute__((aligned(32)));
Vec ownerLight;                         // direction to the light in the axes of the figure
bool ownerNear;
int partCount, boneCount;
float nearBy = kNear, depth = 1;        // for the weapon in the hands
Vec normals[256];
const Map *scene;
Vec viewer;
int16_t *first;                         // per material: chain of surfaces
uint32_t *surfaceFrame, *modelFrame;
uint32_t frame;
struct Plane { Vec n; float d; } frustum[5];
Vec cameraAxis[3];
pvr_poly_hdr_t *spriteHeaders;           // per page: blend, add, filter, screen
const void *lastHeader;
float farAway;
matrix_t camera __attribute__((aligned(32)));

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
    pvr_dr_commit(to);
}

inline void send(float x, float y, float z, float u, float v, uint32_t argb, bool last) {
    pvr_vertex_t *to = static_cast<pvr_vertex_t *>(pvr_dr_target());
    to->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    to->x = x; to->y = y; to->z = z; to->u = u; to->v = v; to->argb = argb; to->oargb = 0;
    pvr_dr_commit(to);
    --budget;
}

struct Corner { Point p; float u, v; uint32_t argb; };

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
        bool ia = a.p.w >= nearBy, ib = b.p.w >= nearBy;
        if (ia) out[n++] = a;
        if (ia != ib) {
            float t = (nearBy - a.p.w) / (b.p.w - a.p.w);
            out[n++] = {{a.p.x + (b.p.x - a.p.x) * t, a.p.y + (b.p.y - a.p.y) * t, nearBy},
                        a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t, mix(a.argb, b.argb, t)};
        }
    }
    if (n < 3) return;
    static const int even3[] = {0, 1, 2}, odd3[] = {0, 2, 1}, even4[] = {0, 1, 3, 2}, odd4[] = {0, 3, 1, 2};
    const int *order = n == 3 ? (odd ? odd3 : even3) : (odd ? odd4 : even4);
    for (int i = 0; i < n; ++i) {
        const Corner &v = out[order[i]];
        float z = 1 / v.p.w;
        send(v.p.x * z, v.p.y * z, z * depth, v.u, v.v, v.argb, i == n - 1);
    }
}

// Strips with their corners from "corner(k)".
template <class Get> void strips(const uint16_t *index, int count, const Point *p, Get corner) {
    int start = 0;
    while (start < count) {
        int end = start;
        bool near = false, any = false;
        for (;; ++end) {
            bool in = p[index[end] & 0x7fff].w >= nearBy;
            near |= !in;
            any |= in;
            if (index[end] & 0x8000) break;
        }
        int length = end - start + 1;
        if (budget < length * 3) { drawStats.dropped += length; start = end + 1; continue; }
        if (!near) {
            for (int i = start; i <= end; ++i) {
                Corner c = corner(index[i] & 0x7fff);
                float z = 1 / c.p.w;
                send(c.p.x * z, c.p.y * z, z * depth, c.u, c.v, c.argb, i == end);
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
    float side = tanf(c.fov * k / 2), height = side * kHeight / kWidth, focus = kWidth / 2 / side;
    Vec x = right * focus + ahead * (kWidth / 2), y = up * -focus + ahead * (kHeight / 2);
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

bool boxInside(const float *low, const float *high) {
    for (const Plane &p : frustum) {
        float d = p.n.x * (p.n.x > 0 ? high[0] : low[0]) + p.n.y * (p.n.y > 0 ? high[1] : low[1]) + p.n.z * (p.n.z > 0 ? high[2] : low[2]);
        if (d < p.d) return false;
    }
    return true;
}

bool ballInside(Vec at, float radius) {
    for (const Plane &p : frustum) if (dot(p.n, at) + radius < p.d) return false;
    return true;
}

void add(int number, int mover) {
    const Surface &s = scene->surfaces[number];
    if (!s.indexes || visibleCount == kMaxSurfaces) return;
    visible[visibleCount] = {uint16_t(number), first[s.material], int16_t(mover), -1};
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
            to->x = x; to->y = y; to->w = w;
        }
    }
    return points + v.point;
}

bool lightmapped(const Surface &s, const Point *p) {
    if (s.page < 0) return false;
    for (int i = 0; i < s.verts; ++i) if (p[i].w < kLightmapFar) return true;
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
            bool layered = list == PVR_LIST_OP_POLY && lightmapped(s, p);
            strips(&map.indexes[s.index], s.indexes, p, [&](int k) {
                return Corner{p[k], v[k].t[0] * (1 / 256.f), v[k].t[1] * (1 / 256.f), layered ? 0xffffffffu : colour(v[k].c)};
            });
        }
    }
}

void drawLight(const Map &map) {
    int page = -1;
    for (int n = 0; n < visibleCount; ++n) {
        const Surface &s = map.surfaces[visible[n].surface];
        if (map.materials[s.material].kind != KIND_OPAQUE || visible[n].point < 0) continue;
        const Point *p = points + visible[n].point;
        if (!lightmapped(s, p)) continue;
        if (page != s.page) send(lightHeaders[page = s.page]);
        const Vertex *v = map.vertex(s.vert);
        strips(&map.indexes[s.index], s.indexes, p, [&](int k) {
            return Corner{p[k], v[k].l[0] * (1 / 65536.f), v[k].l[1] * (1 / 65536.f), 0xffffffffu};
        });
    }
}

void drawModels(const Map &map, int list) {
    static_assert(sizeof(Point) == 12);
    Point *local = points + usedPoints;          // the rest of the memory for corners
    int room = kCache - usedPoints;
    for (int n = 0; n < modelCount; ++n) {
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
            const MeshVertex *v = &map.meshVerts[part.vert];
            const uint16_t *light = &map.light[m.light + part.light];
            for (int i = 0; i < part.verts; ++i) {
                float x = v[i].p.x, y = v[i].p.y, z = v[i].p.z, w;
                mat_trans_single3_nodivw(x, y, z, w);
                local[i] = {x, y, w};
            }
            send(headers[part.material]);
            strips(&map.meshIndexes[part.index], part.indexes, local, [&](int i) {
                return Corner{local[i], v[i].u, v[i].v, colour(light[i])};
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
    for (int n = 0; n < partCount; ++n) {
        const FigurePart &f = parts[n];
        const FigureSurface &s = map.figureSurfaces[f.surface];
        if (listOf(map.materials[f.material]) != list || s.verts > room || s.verts > sizeof(shade)) continue;
        const FigureVertex *v = &map.figureVerts[s.vert];
        const Extra *e = &map.extras[s.extra];
        int bone = -1, whole = s.verts - s.blended;
        Vec light{0, 0, 0};
        for (int i = 0; i < s.verts; ++i) {
            if (v[i].bone != bone) loadBone(f, bone = v[i].bone, light);
            float x = v[i].p[0], y = v[i].p[1], z = v[i].p[2], w = i < whole ? 1 : (255 - e[i - whole].weight) * (1 / 255.f);
            mat_trans_nodiv(x, y, z, w);
            local[i] = {x, y, w};
            float d = dot(normals[v[i].normal], light);
            shade[i] = uint8_t(d > 0 ? 8 + d * 23 : 8 + d * 5);
        }
        bone = -1;
        for (int i = whole; i < s.verts; ++i) {
            const Extra &q = e[i - whole];
            if (q.bone != bone) loadBone(f, bone = q.bone, light);
            float x = q.p[0], y = q.p[1], z = q.p[2], w = q.weight * (1 / 255.f);
            mat_trans_nodiv(x, y, z, w);
            local[i].x += x; local[i].y += y; local[i].w += w;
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
        nearBy = f.near ? 1 : kNear;
        depth = f.near ? 12 : 1;
        send(headers[f.material]);
        strips(&map.figureIndexes[s.index], s.indexes, local, [&](int i) {
            return Corner{local[i], v[i].u * s.us, v[i].v * s.vs, colours[shade[i]]};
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
        for (int k = 0; k < 4; ++k) {
            Vec at = eye + (sides[i][0] + sides[i][1] * (k & 1 ? 1.f : -1.f) + sides[i][2] * (k & 2 ? 1.f : -1.f)) * size;
            float x = at.x, y = at.y, z = at.z, w;
            mat_trans_single3_nodivw(x, y, z, w);
            p[k] = {x, y, w};
        }
        send(headers[map.info[0].sky[i]]);
        strips(index, 4, p, [&](int k) { return Corner{p[k], k & 1 ? 0.998f : 0.002f, k & 2 ? 0.998f : 0.002f, 0xffffffffu}; });
    }
}
}

bool drawInit(const Map &map, const char *textureFile, void (*cleared)()) {
    pvr_init_params_t params = {};
    params.opb_sizes[PVR_LIST_OP_POLY] = PVR_BINSIZE_32;
    params.opb_sizes[PVR_LIST_TR_POLY] = PVR_BINSIZE_32;
    params.opb_sizes[PVR_LIST_PT_POLY] = PVR_BINSIZE_16;
    params.vertex_buf_size = kVertexBuffer;
    params.autosort_disabled = 1;           // the layers come in the right order
    params.opb_overflow_count = 3;
    if (pvr_init(&params) < 0) return false;
    if (cleared) cleared();

    for (int i = 0; i < 256; ++i) {         // tools/figures.py, normal_table()
        float z = 1 - (2 * i + 1) / 256.f, a = i * 2.399963229728653f, r = sqrtf(1 - z * z);
        normals[i] = {r * cosf(a), r * sinf(a), z};
    }
    bones = static_cast<matrix_t *>(aligned_alloc(32, kMaxBones * sizeof(matrix_t)));
    if (!bones) return false;
    size_t n = map.materials.count;
    memory = static_cast<pvr_ptr_t *>(calloc(n, sizeof(*memory)));
    headers = static_cast<pvr_poly_hdr_t *>(aligned_alloc(32, n * sizeof(*headers)));
    lightHeaders = headers + map.info[0].page;
    points = static_cast<Point *>(malloc(kCache * sizeof(*points)));
    visible = static_cast<Visible *>(malloc(kMaxSurfaces * sizeof(*visible)));
    first = static_cast<int16_t *>(malloc(n * sizeof(*first)));
    surfaceFrame = static_cast<uint32_t *>(calloc(map.surfaces.count, sizeof(uint32_t)));
    modelFrame = static_cast<uint32_t *>(calloc(map.placed.count + 1, sizeof(uint32_t)));
    uint32_t most = 0;
    for (size_t i = 0; i < n; ++i) if (map.materials[i].bytes > most) most = map.materials[i].bytes;
    uint8_t *buffer = static_cast<uint8_t *>(aligned_alloc(32, (most + 63) & ~31u));
    Disc f;
    bool found = discOpen(f, textureFile);
    if (!memory || !headers || !points || !visible || !first || !surfaceFrame || !modelFrame || !buffer || !found) return false;
    for (size_t i = 0; i < n; ++i) {
        const Material &m = map.materials[i];
        uint32_t bytes = (m.bytes + 31) & ~31u;
        memory[i] = pvr_mem_malloc(bytes);
        if (!memory[i] || discRead(f, buffer, bytes) != bytes) {
            printf("[moh] texture %d of %d does not fit or is cut off\n", int(i), int(n));
            return false;
        }
        pvr_txr_load(buffer, memory[i], bytes);
        bool light = int(i) >= map.info[0].page;
        compile(m, memory[i], light ? PVR_LIST_TR_POLY : listOf(m), headers[i], light);
    }
    free(buffer);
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
    farAway = info.far > 0 ? info.far : 12000;
    pvr_set_bg_color(info.fog[0], info.fog[1], info.fog[2]);
    if (info.far > 0) {
        pvr_fog_table_color(1, info.fog[0], info.fog[1], info.fog[2]);
        pvr_fog_table_linear(farAway * 0.3f, farAway);
    }
    printf("[moh] textures loaded, %lu bytes of video memory free\n", (unsigned long)pvr_mem_available());
    return true;
}

void drawBegin(const Map &map, const Camera &c) {
    scene = &map;
    viewer = c.eye;
    drawStats = {};
    visibleCount = modelCount = usedPoints = moverCount = partCount = boneCount = 0;
    ++frame;
    memset(first, -1, map.materials.count * sizeof(*first));
    setCamera(c);
}

bool drawBoxInside(const int16_t *low, const int16_t *high) {
    float l[3] = {float(low[0]), float(low[1]), float(low[2])}, h[3] = {float(high[0]), float(high[1]), float(high[2])};
    return boxInside(l, h);
}
bool drawBallInside(Vec at, float radius) { return ballInside(at, radius); }

void drawSurface(int number) {
    if (surfaceFrame[number] == frame) return;
    surfaceFrame[number] = frame;
    const Surface &s = scene->surfaces[number];
    if (!s.indexes) return;
    float low[3], high[3];
    for (int k = 0; k < 3; ++k) { low[k] = s.low[k] * 0.25f; high[k] = s.high[k] * 0.25f; }
    if (boxInside(low, high)) add(number, -1);
}

void drawPlaced(int number) {
    if (modelFrame[number] == frame) return;
    modelFrame[number] = frame;
    const Placed &m = scene->placed[number];
    if (m.parts && modelCount < kMaxModels && ballInside(m.origin, m.radius)) models[modelCount++].placed = uint16_t(number);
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

void drawFigure(const Vec axis[3], Vec o, bool near) {
    matrix_t own __attribute__((aligned(32))) = {
        {axis[0].x, axis[0].y, axis[0].z, 0}, {axis[1].x, axis[1].y, axis[1].z, 0}, {axis[2].x, axis[2].y, axis[2].z, 0}, {o.x, o.y, o.z, 1}};
    mat_load(&camera);
    mat_apply(&own);
    mat_store(&owner);
    const Vec sun{0.36f, 0.24f, 0.9f};
    float size = 1 / sqrtf(dot(axis[0], axis[0]));
    ownerLight = Vec{dot(axis[0], sun), dot(axis[1], sun), dot(axis[2], sun)} * size;
    ownerNear = near;
    ++drawStats.figures;
}

int drawBones(int count) {
    if (boneCount + count > kMaxBones) return -1;
    int first = boneCount;
    boneCount += count;
    return first;
}

void drawBone(int number, const float b[4][3]) {
    constexpr float s = 1 / 32.f;           // SCALE in tools/figures.py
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
    f = {uint16_t(surface), uint16_t(material), int16_t(firstBone), ownerNear, map, {}};
    for (int k = 0; k < 3; ++k) f.light[k] = uint8_t(light[k] < 0 ? 0 : light[k] > 255 ? 255 : light[k]);
}

void drawSprite(const Sprite &s, const Vec corner[4], uint32_t argb, bool near, float closer) {
    static const uint16_t index[] = {0, 1, 2, 0x8003};
    const pvr_poly_hdr_t *h = &spriteHeaders[s.page * 4 + s.kind];
    if (lastHeader != h) { send(*h); lastHeader = h; mat_load(&camera); }
    Point p[4];
    for (int i = 0; i < 4; ++i) {
        float x = corner[i].x, y = corner[i].y, z = corner[i].z, w;
        mat_trans_single3_nodivw(x, y, z, w);
        p[i] = {x, y, w};
    }
    nearBy = near ? 1 : kNear;
    depth = near ? 13 : closer;
    float u = s.u / 256.f, v = s.v / 256.f, uw = s.w / 256.f, vh = s.h / 256.f;
    strips(index, 4, p, [&](int k) { return Corner{p[k], u + (k & 1 ? uw : 0), v + (k & 2 ? vh : 0), argb}; });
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
    float cx = x + w / 2, cy = y + h / 2, a = turn * F_PI / 180, c = cosf(a), n = sinf(a);
    for (int k = 0; k < 4; ++k) {
        float dx = k & 1 ? w / 2 : -w / 2, dy = h * ((k & 2 ? to : from) - 0.5f);
        send(cx + dx * c - dy * n, cy + dx * n + dy * c, 100, (s.u + (k & 1 ? s.w : 0)) / 256.f, (s.v + s.h * (k & 2 ? to : from)) / 256.f, argb, k == 3);
    }
}

void drawPictureMirrored(const Sprite &s, float x, float y, float w, float h, uint32_t argb, bool right, bool down) {
    if (budget < 100) return;
    screen(s.page);
    for (int k = 0; k < 4; ++k)
        send(x + (k & 1 ? w : 0), y + (k & 2 ? h : 0), 100, (s.u + (((k & 1) != 0) != right ? s.w : 0)) / 256.f, (s.v + (((k & 2) != 0) != down ? s.h : 0)) / 256.f, argb, k == 3);
}

float drawText(const char *text, float x, float y, uint32_t argb, bool really) {
    float start = x;
    if (really) screen(1);
    for (; *text; ++text) {
        const Letter &l = scene->letters[uint8_t(*text)];
        if (really && l.w && *text != ' ' && budget > 100)
            for (int k = 0; k < 4; ++k)
                send(x + (k & 1 ? l.w : 0), y + (k & 2 ? l.h : 0), 100, (l.x + (k & 1 ? l.w : 0)) / 256.f, (l.y + (k & 2 ? l.h : 0)) / 256.f, argb, k == 3);
        x += l.w + 1;
    }
    return x - start;
}

void drawEnd(void (*layers)(const Vec camera[3], Vec eye)) {
    const Map &map = *scene;
    budget = kVertexBuffer / 32 - kHeaders - kLayers;
    drawStats.surfaces = visibleCount;
    drawStats.models = modelCount;
    drawStats.movers = moverCount;
    pvr_wait_ready();
    pvr_scene_begin();
    int before = budget;

    pvr_list_begin(PVR_LIST_OP_POLY);
    if (map.info[0].far <= 0) drawSky(map, viewer);      // otherwise the fog closes the view
    drawSurfaces(map, PVR_LIST_OP_POLY);
    drawModels(map, PVR_LIST_OP_POLY);
    drawFigureParts(map, PVR_LIST_OP_POLY);
    pvr_list_finish();

    pvr_list_begin(PVR_LIST_PT_POLY);
    drawSurfaces(map, PVR_LIST_PT_POLY);
    drawModels(map, PVR_LIST_PT_POLY);
    drawFigureParts(map, PVR_LIST_PT_POLY);
    pvr_list_finish();

    pvr_list_begin(PVR_LIST_TR_POLY);
    drawLight(map);
    drawSurfaces(map, PVR_LIST_TR_POLY);
    drawModels(map, PVR_LIST_TR_POLY);
    drawFigureParts(map, PVR_LIST_TR_POLY);
    lastHeader = nullptr;
    budget += kLayers;                      // a full scene never hides the displays
    if (layers) layers(cameraAxis, viewer);
    pvr_list_finish();
    pvr_scene_finish();
    drawStats.vertices = before + kLayers - budget;
}
