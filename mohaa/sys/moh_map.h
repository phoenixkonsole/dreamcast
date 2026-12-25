// What of a converted map (tools/convert.py) is only there to be seen: meshes,
// materials, light. Tree, visibility and collision come from the engine (cm).
#pragma once
#include <cstdint>
#include <cstddef>

struct Vec { float x, y, z; };
inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator*(Vec a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Surface { uint32_t vert, index; uint16_t verts, indexes, material; int16_t page, low[3], high[3]; };
struct Vertex { int16_t p[3], t[2]; uint16_t l[2], c; };
struct NodeBox { int16_t low[3], high[3]; };
struct LeafBox { int16_t low[3], high[3]; uint16_t model, models; };
struct Mover { int32_t surface, surfaces; };        // brush model: door, gate, ...
struct Part { uint32_t vert, index; uint16_t verts, indexes, material, light; };
struct MeshVertex { Vec p; float u, v; };
struct Placed { Vec axis[3], origin; uint16_t part, parts; float radius; uint32_t light, pad; };
struct Material { uint16_t size; uint8_t form, kind, flags, pad; uint16_t pad2; uint32_t bytes; };
struct Info { Vec start; float yaw, far, fog[3]; int32_t terrain, page, sky[6]; };
static_assert(sizeof(Surface) == 28 && sizeof(Vertex) == 16 && sizeof(NodeBox) == 12 && sizeof(LeafBox) == 16, "file layout");
static_assert(sizeof(Part) == 16 && sizeof(Placed) == 64 && sizeof(Material) == 12, "file layout");
static_assert(sizeof(Info) == 64 && sizeof(MeshVertex) == 20 && sizeof(Mover) == 8, "file layout");

enum { KIND_OPAQUE, KIND_TEST, KIND_BLEND, KIND_ADD, KIND_FILTER };
enum { MAT_TWO_SIDED = 1, MAT_MIPMAPS = 2 };

template <class T> struct List {
    T *data; size_t count;
    const T &operator[](size_t i) const { return data[i]; }
};

struct Map {
    static constexpr int kPiece = 4096;         // vertices; a surface lies in one piece
    List<Surface> surfaces; List<uint16_t> indexes;
    List<NodeBox> nodes; List<LeafBox> leafs; List<uint16_t> leafModels; List<Mover> movers;
    List<Part> parts; List<MeshVertex> meshVerts; List<uint16_t> meshIndexes; List<Placed> placed; List<uint16_t> light;
    List<Material> materials; List<Info> info;
    Vertex *verts[64]; size_t vertCount;
    const Vertex *vertex(uint32_t i) const { return verts[i / kPiece] + i % kPiece; }

    // nullptr on success, otherwise what is wrong. Every part has its own block
    // of memory: after the start of the game there is no large one left.
    const char *open(const char *path);
};
