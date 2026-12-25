// Map of Medal of Honor: Allied Assault in the form of tools/convert.py.
// No hardware in here: this part also runs in the test on the PC.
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
struct Node { int32_t plane, child[2], mins[3], maxs[3]; };
struct Leaf { int32_t cluster, area, mins[3], maxs[3], surface, surfaces, brush, brushes, terrain, terrains, model, models; };
struct Plane { Vec n; float d; };
struct Brush { uint32_t side, sides; };
struct Heights { int16_t x, y, h[9][9], pad; };
struct Part { uint32_t vert, index; uint16_t verts, indexes, material, light; };
struct MeshVertex { Vec p; float u, v; };
struct Placed { Vec axis[3], origin; uint16_t part, parts; float radius; uint32_t light, pad; };
struct Material { uint16_t size; uint8_t form, kind, flags, pad; uint16_t pad2; uint32_t bytes; };
struct Info { Vec start; float yaw, far, fog[3]; int32_t terrain, page, sky[6]; };
static_assert(sizeof(Surface) == 28 && sizeof(Vertex) == 16 && sizeof(Node) == 36 && sizeof(Leaf) == 64, "file layout");
static_assert(sizeof(Heights) == 168 && sizeof(Part) == 16 && sizeof(Placed) == 64 && sizeof(Material) == 12, "file layout");
static_assert(sizeof(Info) == 64 && sizeof(MeshVertex) == 20, "file layout");

enum { KIND_OPAQUE, KIND_TEST, KIND_BLEND, KIND_ADD, KIND_FILTER };
enum { MAT_TWO_SIDED = 1, MAT_MIPMAPS = 2 };

template <class T> struct List {
    const T *data; size_t count;
    const T &operator[](size_t i) const { return data[i]; }
};

struct Trace { float fraction; Vec end, normal; bool solid; };

struct Map {
    List<Surface> surfaces; List<Vertex> verts; List<uint16_t> indexes;
    List<Node> nodes; List<Leaf> leafs; List<Plane> planes;
    List<int32_t> leafSurfaces, leafBrushes; List<uint16_t> leafTerrain, leafModels;
    const uint8_t *vis; int clusters, visBytes;
    List<uint16_t> sides; List<Brush> brushes; List<Heights> heights;
    List<Part> parts; List<MeshVertex> meshVerts; List<uint16_t> meshIndexes; List<Placed> placed; List<uint16_t> light;
    List<Material> materials; const Info *info;

    // nullptr on success, otherwise what is wrong
    const char *open(const uint8_t *file, size_t size);
    int leafAt(Vec p) const;
    bool sees(int from, int to) const;         // clusters
    // a box from low to high (around the point) moves from a to b
    Trace trace(Vec a, Vec b, Vec low, Vec high) const;
    // height of the terrain; false where there is none
    bool ground(float x, float y, float &h, Vec &normal) const;
private:
    mutable uint32_t stamp = 0; mutable uint32_t *seen = nullptr;
    int16_t *cell = nullptr;                   // terrain patch of every 64 units, 256 x 256
public:
    Map() = default;
    Map(const Map &) = delete;
    Map &operator=(const Map &) = delete;
    ~Map();
};

struct Player {
    Vec at, speed; float yaw, pitch; bool grounded;
    // forward and side from -1 to 1
    void move(const Map &map, float forward, float side, bool jump, float seconds);
    Vec eye() const { return {at.x, at.y, at.z + 82}; }
};
