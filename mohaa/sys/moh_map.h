// What of a converted map (tools/mohdata/convert.py) is only there to be seen: meshes,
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
struct Vertex { int16_t p[3], t[2]; uint8_t l[2]; uint16_t c; };       // l: half points of the page with the light
struct NodeBox { int16_t low[3], high[3]; };
struct LeafBox { int16_t low[3], high[3]; uint16_t model, models; };
struct Mover { int32_t surface, surfaces; };        // brush model: door, gate, ...
// "far": a coarse picture for the distance, its indexes follow the fine ones.
struct Part { uint32_t vert, index; uint16_t verts, indexes, material, light, farVerts, farIndexes; };
struct MeshVertex { Vec p; float u, v; };
struct Placed { Vec axis[3], origin; uint16_t part, parts; float radius; uint32_t light, pad; };
// Meshes on a skeleton. A vertex hangs on one bone; the last "blended" ones of a
// surface also hang on the bone of an Extra, their positions are already weighted.
uint32_t nameHash(const char *name);     // tools/mohdata/figures.py, name_hash()
struct FigureMesh { uint32_t hash; uint16_t surface; uint8_t surfaces, coarse; };       // coarse: units of 2^coarse / 32
struct FigureSurface { uint32_t vert, extra, index; uint16_t verts, blended, indexes, farIndexes; float us, vs; };
struct FigureVertex { int16_t p[3]; uint8_t u, v, normal, bone; };        // bone | 128: not in the distance
struct Extra { int16_t p[3]; uint8_t bone, weight; };
struct FigureMaterial { uint32_t hash, material; };
struct LightGrid { Vec low; int32_t wide, deep, tall; float step, up; uint8_t colours[256][3]; uint32_t column[1]; };
// Small pictures (tools/mohdata/sprites.py): "frames" of them follow each other.
struct Sprite { uint32_t hash; uint8_t page, kind, frames, rate; uint16_t u, v, w, h; uint8_t look, pad[3]; float wide, high, middle; };
struct Letter { uint8_t x, y, w, h; };
enum { SPRITE_BLEND, SPRITE_ADD, SPRITE_FILTER };
enum { SPRITE_FACE, SPRITE_BEAM };
struct Material { uint16_t size; uint8_t form, kind, flags, pad; uint16_t pad2; uint32_t bytes; };
struct Info { Vec start; float yaw, far, fog[3]; int32_t terrain, page, sky[6]; };
static_assert(sizeof(Surface) == 28 && sizeof(Vertex) == 14 && sizeof(NodeBox) == 12 && sizeof(LeafBox) == 16, "file layout");
static_assert(sizeof(Part) == 20 && sizeof(Placed) == 64 && sizeof(Material) == 12, "file layout");
static_assert(sizeof(Info) == 64 && sizeof(MeshVertex) == 20 && sizeof(Mover) == 8, "file layout");
static_assert(sizeof(FigureMesh) == 8 && sizeof(FigureSurface) == 28 && sizeof(FigureVertex) == 10 && sizeof(Extra) == 8, "file layout");
static_assert(sizeof(Sprite) == 32 && sizeof(Letter) == 4, "file layout");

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
    List<FigureMesh> figures; List<FigureSurface> figureSurfaces; List<FigureVertex> figureVerts; List<Extra> extras;
    List<uint16_t> figureIndexes; List<FigureMaterial> figureMaterials; List<uint32_t> grid;
    List<Material> materials; List<Info> info;
    List<Sprite> sprites; List<uint32_t> palettes, spritePage; List<Letter> letters; List<char> effects;
    Vertex *verts[64]; size_t vertCount;
    const Vertex *vertex(uint32_t i) const { return verts[i / kPiece] + i % kPiece; }

    // nullptr on success, otherwise what is wrong. Every part has its own block
    // of memory: after the start of the game there is no large one left.
    const char *open(const char *path);
    int figure(const char *path) const;         // number in figures, -1: not there
    int sprite(const char *name) const;         // number in sprites, -1: not there
    int material(const char *shader) const;     // number in materials, -1: not there
    void lightAt(Vec p, float rgb[3]) const;    // 0 to 255
};
