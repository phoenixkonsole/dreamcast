// (c) 2026 Pascal Papara. GPL v3 or later.
//
// Opaque things go to the first list, those with holes to the second. The light maps
// follow in the third list and multiply what is there; then come glass, fire, displays.
#include "ren_draw.h"
#define Vec KosVec
#include <dc/fmath_base.h>
#include <kos.h>
#undef Vec
#include <cstdio>
#include <cstdlib>
#include <cstring>

DrawStats drawStats;

namespace {
constexpr int kVertexBuffer = 1408 * 1024, kPoints = 26000, kMostSurfaces = 900, kMostModels = 96, kBones = 1400, kQuads = 900, kReserve = 6000, kMostVertices = 1600, kShades = 63;
constexpr float kNearest = .12f, kFarthest = 420, kInside = 38, kBehind = 32768;

struct Point { float x, y, z; };            // z = 1/w; before the near plane: place times w, w - kBehind
struct Seen { uint16_t surface; int16_t next; int32_t point; bool cut; };
struct Drawn { int16_t model; uint16_t bones; bool flash, own, cut; float light; };
struct Quad { Point p[4]; float u0, v0, u1, v1; uint32_t argb; const pvr_poly_hdr_t *header; float uv[2]; };
struct Set {
    pvr_ptr_t *memory;
    pvr_poly_hdr_t *headers, *light, *quads;                    // per material; per texture; per texture two
} world, things;
pvr_poly_hdr_t boxHeader __attribute__((aligned(32))), skyHeader __attribute__((aligned(32)));

Point *points, scratch[kMostVertices];
uint32_t shade[kMostVertices];
int used, budget, seenCount, drawnCount, boneCount, quadCount;
Seen seen[kMostSurfaces];
int16_t *first;
Drawn drawn[kMostModels];
Mat *bones;
Quad *quads;
matrix_t camera __attribute__((aligned(32))), work __attribute__((aligned(32)));
Vec viewer, axis[3];
struct Plane { Vec n; float d; } frustum[5];
float focus, depth = 1, nearBy = kNearest;

int listOf(const Material &m) { return m.kind == KIND_OPAQUE ? PVR_LIST_OP_POLY : m.kind == KIND_TEST ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY; }

int formatOf(const Texture &t) {
    static const int forms[] = {PVR_TXRFMT_ARGB1555, PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB4444};
    return forms[t.format] | PVR_TXRFMT_TWIDDLED | PVR_TXRFMT_VQ_ENABLE;
}

void context(pvr_poly_cxt_t &c, int list, const Set &s, const Table<Texture> &textures, int texture) {
    if (texture == kNone) { pvr_poly_cxt_col(&c, pvr_list_t(list)); return; }
    const Texture &t = textures[texture];
    pvr_poly_cxt_txr(&c, pvr_list_t(list), formatOf(t), t.size, t.size, s.memory[texture], PVR_FILTER_BILINEAR);
    c.txr.mipmap = t.mipmaps ? PVR_MIPMAP_ENABLE : PVR_MIPMAP_DISABLE;
}

bool load(Set &s, const Table<Texture> &textures, const Table<Material> &materials, const char *path) {
    FILE *f = openLarge(path);
    if (!f) return false;
    uint32_t most = 0;
    for (const Texture &t : textures) if (t.bytes > most) most = t.bytes;
    uint8_t *buffer = static_cast<uint8_t *>(aligned_alloc(32, most));
    s.memory = static_cast<pvr_ptr_t *>(calloc(textures.count, sizeof(pvr_ptr_t)));
    s.headers = static_cast<pvr_poly_hdr_t *>(aligned_alloc(32, materials.count * sizeof(pvr_poly_hdr_t)));
    s.light = static_cast<pvr_poly_hdr_t *>(aligned_alloc(32, textures.count * sizeof(pvr_poly_hdr_t)));
    s.quads = static_cast<pvr_poly_hdr_t *>(aligned_alloc(32, textures.count * 2 * sizeof(pvr_poly_hdr_t)));
    if (!buffer || !s.memory || !s.headers || !s.light || !s.quads) { fclose(f); return false; }
    for (size_t i = 0; i < textures.count; ++i) {
        const Texture &t = textures[i];
        s.memory[i] = pvr_mem_malloc(t.bytes);
        if (!s.memory[i] || fread(buffer, 1, t.bytes, f) != t.bytes) { printf("[ren] texture %d does not fit\n", int(i)); fclose(f); return false; }
        pvr_txr_load(buffer, s.memory[i], t.bytes);
        pvr_poly_cxt_t c;
        context(c, PVR_LIST_TR_POLY, s, textures, i);
        c.gen.culling = PVR_CULLING_NONE;
        c.gen.fog_type = PVR_FOG_DISABLE;
        c.depth.comparison = PVR_DEPTHCMP_GEQUAL;
        c.depth.write = PVR_DEPTHWRITE_DISABLE;
        c.txr.env = PVR_TXRENV_MODULATE;
        c.blend.src = PVR_BLEND_DESTCOLOR;
        c.blend.dst = PVR_BLEND_ZERO;
        c.txr.uv_clamp = PVR_UVCLAMP_UV;
        pvr_poly_compile(&s.light[i], &c);
        c.txr.env = PVR_TXRENV_MODULATEALPHA;
        c.gen.alpha = PVR_ALPHA_ENABLE;
        c.blend.src = PVR_BLEND_SRCALPHA;
        for (int mode = 0; mode < 2; ++mode) {
            c.blend.dst = mode ? PVR_BLEND_ONE : PVR_BLEND_INVSRCALPHA;
            pvr_poly_compile(&s.quads[i * 2 + mode], &c);
        }
    }
    free(buffer);
    fclose(f);
    for (size_t i = 0; i < materials.count; ++i) {
        const Material &m = materials[i];
        int list = listOf(m);
        pvr_poly_cxt_t c;
        context(c, list, s, textures, m.texture);
        c.gen.culling = m.flags & TWO_SIDED ? PVR_CULLING_NONE : PVR_CULLING_CW;
        c.gen.fog_type = m.kind == KIND_ADD || m.kind == KIND_FILTER ? PVR_FOG_DISABLE : PVR_FOG_TABLE;
        if (m.flags & CLAMPED) c.txr.uv_clamp = PVR_UVCLAMP_UV;
        c.txr.env = list == PVR_LIST_OP_POLY ? PVR_TXRENV_MODULATE : PVR_TXRENV_MODULATEALPHA;
        if (list != PVR_LIST_OP_POLY) c.gen.alpha = PVR_ALPHA_ENABLE;
        if (list == PVR_LIST_TR_POLY) {
            c.depth.write = PVR_DEPTHWRITE_DISABLE;
            c.depth.comparison = PVR_DEPTHCMP_GEQUAL;
            c.blend.src = m.kind == KIND_FILTER ? PVR_BLEND_DESTCOLOR : PVR_BLEND_SRCALPHA;
            c.blend.dst = m.kind == KIND_ADD ? PVR_BLEND_ONE : m.kind == KIND_FILTER ? PVR_BLEND_ZERO : PVR_BLEND_INVSRCALPHA;
        }
        pvr_poly_compile(&s.headers[i], &c);
    }
    return true;
}

inline void send(const pvr_poly_hdr_t &h) {
    pvr_poly_hdr_t *to = static_cast<pvr_poly_hdr_t *>(pvr_dr_target());
    *to = h;
    pvr_dr_commit(to);
    --budget;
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

inline Point onScreen(float x, float y, float w, bool &cut) {
    if (w < nearBy) { cut = true; return {x, y, w - kBehind}; }
    float z = __frsqrt(w * w);              // 1 / w, but quicker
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

// a strip or several that are wholly in front of the eye
template <class Get> void whole(const uint16_t *index, const uint16_t *end, const Point *p, Get look) {
    const float front = depth;
    uintptr_t target = pvr_dr_addr;
    budget -= end - index;
    for (; index < end; ++index) {
        const int k = *index & 0x7fff;
        const Point &q = p[k];
        target ^= 32;
        pvr_vertex_t *to = reinterpret_cast<pvr_vertex_t *>(target);
        to->flags = PVR_CMD_VERTEX | (*index >> 15) << 28;
        to->x = q.x; to->y = q.y; to->z = q.z * front;
        look(k, to);
        to->oargb = 0;
        sq_flush(to);
    }
    pvr_dr_addr = target;
}

template <class Get> void strips(const uint16_t *index, int count, const Point *p, bool cut, Get look) {
    if (budget < (cut ? count * 3 : count) + kReserve) { drawStats.dropped += count; return; }
    if (!cut) {
        whole(index, index + count, p, look);
        return;
    }
    auto looks = [&](int k) { pvr_vertex_t v; look(k, &v); return Look{v.u, v.v, v.argb}; };
    auto corner = [&](int k) {
        const Point &q = p[k];
        if (q.z <= 0) return Corner{q.x, q.y, q.z + kBehind, looks(k)};
        float w = 1 / q.z;
        return Corner{q.x * w, q.y * w, w, looks(k)};
    };
    for (int start = 0; start < count;) {
        int end = start;
        bool in = false, out = false;
        for (;; ++end) {
            (p[index[end] & 0x7fff].z > 0 ? in : out) = true;
            if (index[end] & 0x8000) break;
        }
        if (in && !out) {
            whole(index + start, index + end + 1, p, look);
        } else if (in) {
            for (int i = start; i + 2 <= end; ++i) {
                Corner c[3];
                for (int k = 0; k < 3; ++k) c[k] = corner(index[i + k] & 0x7fff);
                clipped(c, (i - start) & 1);
            }
        }
        start = end + 1;
    }
}

// camera times place, for points in steps of "scale"
void place(const Mat &m, float scale) {
    const Vec columns[4] = {m.x * scale, m.y * scale, m.z * scale, m.at};
    for (int i = 0; i < 4; ++i) { work[i][0] = columns[i].x; work[i][1] = columns[i].y; work[i][2] = columns[i].z; work[i][3] = i == 3; }
    mat_load(&camera);
    mat_apply(&work);
}

const Point *project(Seen &v) {
    const Surface &s = level.surfaces[v.surface];
    if (v.point < 0) {
        if (used + s.vertices > kPoints) return nullptr;
        v.point = used;
        used += s.vertices;
        const Vertex *from = level.vertices.data + s.vertex;
        Point *to = points + v.point;
        bool cut = false;
        mat_load(&camera);
        for (int i = 0; i < s.vertices; ++i, ++from, ++to) {
            __builtin_prefetch(from + 2);
            float x = from->p[0], y = from->p[1], z = from->p[2], w;
            mat_trans_single3_nodivw(x, y, z, w);
            *to = onScreen(x, y, w, cut);
        }
        v.cut = cut;
    }
    return points + v.point;
}

void drawLevel(int list, float time, bool upper) {
    for (size_t m = 0; m < level.materials.count; ++m) {
        const Material &material = level.materials[m];
        if (first[m] < 0 || listOf(material) != list) continue;
        bool sent = false;
        float du = fmodf(material.scroll[0] * time, 1), dv = fmodf(material.scroll[1] * time, 1);
        for (int n = first[m]; n >= 0; n = seen[n].next) {
            const Surface &s = level.surfaces[seen[n].surface];
            if ((s.layer > 0) != upper) continue;
            if (!sent) { send(world.headers[m]); sent = true; }
            const Point *p = project(seen[n]);
            if (!p) { drawStats.dropped += s.indexes; continue; }
            const Vertex *v = level.vertices.data + s.vertex;
            const uint32_t white = s.light != kNone ? 0xffffffu : 0;
            const uint16_t *index = level.indexes.data + s.index;
            if (material.scroll[0] || material.scroll[1]) strips(index, s.indexes, p, seen[n].cut, [=](int k, pvr_vertex_t *to) { to->u = v[k].uv[0] + du; to->v = v[k].uv[1] + dv; to->argb = v[k].argb | white; });
            else strips(index, s.indexes, p, seen[n].cut, [=](int k, pvr_vertex_t *to) { to->u = v[k].uv[0]; to->v = v[k].uv[1]; to->argb = v[k].argb | white; });
        }
    }
}

void drawLight() {
    int last = -1;
    for (int n = 0; n < seenCount; ++n) {
        const Surface &s = level.surfaces[seen[n].surface];
        if (s.light == kNone) continue;
        const Point *p = project(seen[n]);
        if (!p) continue;
        if (last != s.light) { send(world.light[s.light]); last = s.light; }
        const Vertex *v = level.vertices.data + s.vertex;
        strips(level.indexes.data + s.index, s.indexes, p, seen[n].cut, [=](int k, pvr_vertex_t *to) { to->u = v[k].light[0]; to->v = v[k].light[1]; to->argb = 0xffffffffu; });
    }
}

// from the colour of the fog at the horizon to a dark blue above
void drawSky() {
    const Info &info = game.info[0];
    send(skyHeader);
    auto at = [&](float y) {
        float rise = atan2f(axis[0].z * focus - axis[2].z * (y - kHigh / 2), focus * flat(axis[0]) + .001f);
        float t = clamp(rise / 1.1f, 0, 1);
        t = 1 - (1 - t) * (1 - t);
        return 0xff000000u | uint32_t(255 * info.fog.x * (1 - .62f * t)) << 16 | uint32_t(255 * info.fog.y * (1 - .58f * t)) << 8 | uint32_t(255 * info.fog.z * (1 - .38f * t));
    };
    for (int i = 0; i <= 12; ++i) {
        float y = i * kHigh / 12;
        uint32_t c = at(y);
        send(0, y, .0001f, 0, 0, c, false);
        send(kWide, y, .0001f, 0, 0, c, i == 12);
    }
}

void drawThings(int list) {
    const Info &info = game.info[0];
    for (int i = 0; i < drawnCount; ++i) {
        const Drawn &d = drawn[i];
        const Model &m = game.models[d.model];
        depth = d.own ? 12 : 1;
        nearBy = d.own ? .03f : kNearest;
        const Vec c = info.sunColour * (d.light * 1.6f), a = info.ambient * (d.light * 1.6f);
        uint32_t white[kShades + 1];                        // nearly all points are white: their colour by the light
        auto lit = [&](float red, float green, float blue, float l) {
            red *= a.x + c.x * l; green *= a.y + c.y * l; blue *= a.z + c.z * l;
            return 0xff000000u | uint32_t(smaller(red, 255)) << 16 | uint32_t(smaller(green, 255)) << 8 | uint32_t(smaller(blue, 255));
        };
        bool ready = false;
        for (int j = 0; j < m.parts; ++j) {
            const Part &part = game.parts[m.part + j];
            const Material &material = game.materials[part.material];
            if (listOf(material) != list || ((part.flags & FLASH) && !d.flash) || part.vertices > kMostVertices) continue;
            if (!ready) { for (int n = 0; n <= kShades; ++n) white[n] = lit(255, 255, 255, float(n) / kShades); ready = true; }
            bool cut = false, bright = (part.flags & FLASH) || material.kind == KIND_ADD;
            const ModelVertex *v = game.vertices.data + part.vertex, *from = v;
            int k = 0;
            for (int r = 0; r < part.runs; ++r) {
                const Run &run = game.runs[part.run + r];
                const Mat &bone = bones[d.bones + run.bone];
                place(bone, m.scale);
                Vec sun = back(bone, info.sun) * (1 / 127.f);
                for (int e = k + run.vertices; k < e; ++k, ++from) {
                    float x = from->p[0], y = from->p[1], z = from->p[2], w;
                    mat_trans_single3_nodivw(x, y, z, w);
                    scratch[k] = onScreen(x, y, w, cut);
                    const int red = from->colour >> 8 & 0xf8, green = from->colour >> 3 & 0xfc, blue = from->colour << 3 & 0xf8;
                    if (bright) { shade[k] = 0xff000000u | red << 16 | green << 8 | blue; continue; }
                    float l = from->n[0] * sun.x + from->n[1] * sun.y + from->n[2] * sun.z;
                    l = clamp(l, 0, 1);
                    shade[k] = from->colour == 0xffff ? white[int(l * kShades + .5f)] : lit(red, green, blue, l);
                }
            }
            send(things.headers[part.material]);
            strips(game.indexes.data + part.index, part.indexes, scratch, cut, [=](int n, pvr_vertex_t *to) { to->u = v[n].uv[0] * (1 / 1024.f); to->v = v[n].uv[1] * (1 / 1024.f); to->argb = shade[n]; });
        }
    }
    depth = 1;
    nearBy = kNearest;
}

void quad(const Point &a, const Point &b, const Point &c, const Point &d, float u0, float v0, float u1, float v1, uint32_t argb, const pvr_poly_hdr_t *h) {
    if (quadCount < kQuads) quads[quadCount++] = {{a, b, c, d}, u0, v0, u1, v1, argb, h, {0, 0}};
}

bool transformed(Vec p, Point &out) {
    float w = camera[0][3] * p.x + camera[1][3] * p.y + camera[2][3] * p.z + camera[3][3];
    if (w < kNearest) return false;
    float z = 1 / w;
    out = {(camera[0][0] * p.x + camera[1][0] * p.y + camera[2][0] * p.z + camera[3][0]) * z, (camera[0][1] * p.x + camera[1][1] * p.y + camera[2][1] * p.z + camera[3][1]) * z, z};
    return true;
}
const pvr_poly_hdr_t *quadHeader(int material, int mode) {
    int t = material < 0 ? kNone : game.materials[material].texture;
    return t == kNone ? &boxHeader : &things.quads[t * 2 + mode];
}
}

bool drawInit(const char *folder, void (*cleared)()) {
    pvr_init_params_t params = {};
    params.opb_sizes[PVR_LIST_OP_POLY] = PVR_BINSIZE_32;
    params.opb_sizes[PVR_LIST_TR_POLY] = PVR_BINSIZE_32;
    params.opb_sizes[PVR_LIST_PT_POLY] = PVR_BINSIZE_16;
    params.vertex_buf_size = kVertexBuffer;
    params.autosort_disabled = 1;
    params.opb_overflow_count = 3;
    if (pvr_init(&params) < 0) return false;
    if (cleared) cleared();
    char path[96];
    snprintf(path, sizeof(path), "%s/level.tex", folder);
    if (!load(world, level.textures, level.materials, path)) return false;
    snprintf(path, sizeof(path), "%s/game.tex", folder);
    if (!load(things, game.textures, game.materials, path)) return false;
    pvr_poly_cxt_t c;
    pvr_poly_cxt_col(&c, PVR_LIST_TR_POLY);
    c.gen.culling = PVR_CULLING_NONE;
    c.depth.write = PVR_DEPTHWRITE_DISABLE;
    pvr_poly_compile(&boxHeader, &c);
    pvr_poly_cxt_col(&c, PVR_LIST_OP_POLY);
    c.gen.culling = PVR_CULLING_NONE;
    pvr_poly_compile(&skyHeader, &c);
    points = static_cast<Point *>(malloc(kPoints * sizeof(Point)));
    first = static_cast<int16_t *>(malloc(level.materials.count * 2));
    bones = static_cast<Mat *>(malloc(kBones * sizeof(Mat)));
    quads = static_cast<Quad *>(malloc(kQuads * sizeof(Quad)));
    if (!points || !first || !bones || !quads) return false;
    const Info &i = game.info[0];
    pvr_set_bg_color(i.fog.x, i.fog.y, i.fog.z);
    pvr_fog_table_color(1, i.fog.x, i.fog.y, i.fog.z);
    pvr_fog_table_linear(i.fogFrom, i.fogTo);
    printf("[ren] textures loaded, %lu bytes of video memory free\n", (unsigned long)pvr_mem_available());
    return true;
}

bool drawSees(Vec at, float radius) {
    for (const Plane &p : frustum) if (dot(p.n, at) + radius < p.d) return false;
    return true;
}

void drawBegin(const Camera &c) {
    float cy = cosf(c.yaw), sy = sinf(c.yaw), cp = cosf(c.pitch), sp = sinf(c.pitch), cr = cosf(c.roll), sr = sinf(c.roll);
    Vec forward{cp * cy, cp * sy, sp}, right0{sy, -cy, 0}, up0{-sp * cy, -sp * sy, cp};
    Vec right = right0 * cr - up0 * sr, up = up0 * cr + right0 * sr;
    float side = tanf(c.fov / 2), tall = side * kHigh / kWide;
    focus = kWide / 2 / side;
    Vec x = right * focus + forward * (kWide / 2), y = up * -focus + forward * (kHigh / 2);
    float m[4][4] = {{x.x, y.x, 0, forward.x}, {x.y, y.y, 0, forward.y}, {x.z, y.z, 0, forward.z}, {-dot(x, c.eye), -dot(y, c.eye), 1, -dot(forward, c.eye)}};
    memcpy(camera, m, sizeof(m));
    viewer = c.eye;
    axis[0] = forward; axis[1] = right; axis[2] = up;
    Vec n[5] = {forward * side + right, forward * side - right, forward * tall + up, forward * tall - up, forward * -1};
    for (int i = 0; i < 5; ++i) {
        n[i] = unit(n[i]);
        frustum[i] = {n[i], dot(n[i], c.eye)};
    }
    frustum[4].d -= kFarthest;
    seenCount = drawnCount = boneCount = quadCount = used = 0;
    drawStats = {};
    memset(first, -1, level.materials.count * 2);
    for (size_t i = 0; i < level.surfaces.count && seenCount < kMostSurfaces; ++i) {
        const Surface &s = level.surfaces[i];
        float scale = s.flags & FAR ? kStep * 4 : kStep, radius = s.radius * scale;
        Vec at{s.at[0] * scale, s.at[1] * scale, s.at[2] * scale};
        if (s.flags & NEAR) {
            Vec d = at - viewer;
            float far = kInside + radius;
            if (dot(d, d) > far * far) continue;
        }
        if (!drawSees(at, radius)) continue;
        seen[seenCount] = {uint16_t(i), first[s.material], -1, false};
        first[s.material] = int16_t(seenCount++);
    }
    drawStats.surfaces = seenCount;
}

void drawModel(int model, const Mat *from, bool flash, bool own, float light) {
    if (model < 0 || drawnCount == kMostModels) return;
    int count = game.trees[game.models[model].tree].pivots;
    if (boneCount + count > kBones) return;
    memcpy(bones + boneCount, from, count * sizeof(Mat));
    drawn[drawnCount++] = {int16_t(model), uint16_t(boneCount), flash, own, false, light};
    boneCount += count;
    ++drawStats.models;
}

bool drawWhere(Vec at, float &x, float &y) {
    Point p;
    if (!transformed(at, p)) return false;
    x = p.x; y = p.y;
    return true;
}

void drawSprite(int material, Vec at, float size, uint32_t argb, int mode, float angle) {
    Point p;
    if (!transformed(at, p) || p.z > 4) return;
    float r = size * focus * p.z, c = cosf(angle) * r, s = sinf(angle) * r;
    if (p.x + r * 1.5f < 0 || p.x - r * 1.5f > kWide || p.y + r * 1.5f < 0 || p.y - r * 1.5f > kHigh) return;
    quad({p.x - c + s, p.y - s - c, p.z}, {p.x + c + s, p.y + s - c, p.z}, {p.x - c - s, p.y - s + c, p.z}, {p.x + c - s, p.y + s + c, p.z}, 0, 0, 1, 1, argb, quadHeader(material, mode));
}

void drawBeam(int material, Vec from, Vec to, float wide, uint32_t argb, int mode) {
    // only the part before the eye
    float a = dot(from - viewer, axis[0]), b = dot(to - viewer, axis[0]);
    if (a < .3f && b < .3f) return;
    if (a < .3f) from = from + (to - from) * ((.3f - a) / (b - a));
    if (b < .3f) to = from + (to - from) * ((a - .3f) / (a - b));
    Vec side = unit(cross(to - from, viewer - from)) * wide;
    Point p[4];
    if (transformed(from - side, p[0]) && transformed(to - side, p[1]) && transformed(from + side, p[2]) && transformed(to + side, p[3]))
        quad(p[0], p[1], p[2], p[3], 0, 0, 1, 1, argb, quadHeader(material, mode));
}

void drawImage(int material, float x, float y, float w, float h, uint32_t argb, float u0, float v0, float u1, float v1) {
    constexpr float z = 100;
    quad({x, y, z}, {x + w, y, z}, {x, y + h, z}, {x + w, y + h, z}, u0, v0, u1, v1, argb, quadHeader(material, BLENDED));
}
void drawBox(float x, float y, float w, float h, uint32_t argb) { drawImage(-1, x, y, w, h, argb); }

float textWide(const char *text, float size) {
    float w = 0;
    for (; *text; ++text) if (*text >= 32 && *text < 127) w += (game.letters[*text - 32].wide + 1) * size;
    return w;
}
void drawText(float x, float y, const char *text, uint32_t argb, float size) {
    for (; *text; ++text) {
        if (*text < 32 || *text > 126) continue;
        const Letter &l = game.letters[*text - 32];
        if (*text != ' ') {
            uint32_t dark = (argb >> 24) * 3 / 4 << 24;
            drawImage(0, x + 1.5f, y + 1.5f, l.wide * size, 24 * size, dark, l.x / 256.f, l.y / 256.f, (l.x + l.wide) / 256.f, (l.y + 24) / 256.f);
            drawImage(0, x, y, l.wide * size, 24 * size, argb, l.x / 256.f, l.y / 256.f, (l.x + l.wide) / 256.f, (l.y + 24) / 256.f);
        }
        x += (l.wide + 1) * size;
    }
}

void drawEnd(float time) {
    uint64_t begin = timer_us_gettime64();
    pvr_wait_ready();
    drawStats.waited = timer_us_gettime64() - begin;
    budget = kVertexBuffer / 32;
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    drawSky();
    drawLevel(PVR_LIST_OP_POLY, time, false);
    drawThings(PVR_LIST_OP_POLY);
    pvr_list_finish();
    pvr_list_begin(PVR_LIST_PT_POLY);
    drawLevel(PVR_LIST_PT_POLY, time, false);
    drawThings(PVR_LIST_PT_POLY);
    pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY);
    depth = 1.0002f;                                // their strips differ: a little in front
    drawLevel(PVR_LIST_TR_POLY, time, true);        // more layers of the ground, below the light
    drawLight();
    depth = 1;
    drawLevel(PVR_LIST_TR_POLY, time, false);
    drawThings(PVR_LIST_TR_POLY);
    const pvr_poly_hdr_t *last = nullptr;
    for (int i = 0; i < quadCount && budget > 8; ++i) {
        const Quad &q = quads[i];
        if (q.header != last) { send(*q.header); last = q.header; }
        send(q.p[0].x, q.p[0].y, q.p[0].z, q.u0, q.v0, q.argb, false);
        send(q.p[1].x, q.p[1].y, q.p[1].z, q.u1, q.v0, q.argb, false);
        send(q.p[2].x, q.p[2].y, q.p[2].z, q.u0, q.v1, q.argb, false);
        send(q.p[3].x, q.p[3].y, q.p[3].z, q.u1, q.v1, q.argb, true);
    }
    pvr_list_finish();
    pvr_scene_finish();
    drawStats.corners = kVertexBuffer / 32 - budget;
}
