/* The files of tools/sdata/pack.py, cars.py and make.py as they lie in memory. (c) 2026 Pascal Papara, GPL v3 */
#ifndef SN_DATA_H
#define SN_DATA_H
#include <stdint.h>
#define PROFILE 9
#define NOSHAPE 0xffff
typedef struct {                                         /* SNT1: a city along one race */
    char magic[4]; uint32_t size, nnode, nthing, ncell, percell, nshape, ntex, nlamp, biggest, closed, sky, texbytes;
    uint32_t nodes, things, cells, lists, shapes, batches, index, verts, lamps, textable, texdata; char name[32]; uint32_t pad[8];
} TownHead;
typedef struct { float p[3], r[3], left, right; int16_t h[PROFILE]; uint16_t leaves, pad[2]; } NodeRec;      /* leaves: how many trees are near */
typedef struct { float turn[9], at[3], r; uint16_t shape[3], flags; } ThingRec;      /* at: the middle; shape: near, less, far; flags 4: only forward, 8: only backward; 1: can be knocked over, and which one it is is flags >> 4 */
typedef struct { uint32_t first, n; } CellRec;                             /* lists: thing | which shape << 14, what matters most first. The second half of them is for two players */
typedef struct { float scale; uint32_t vert, batch; uint16_t nvert; uint8_t nbatch, nplain; } ShapeRec;
typedef struct { uint16_t tex, n; uint32_t index; } BatchRec;              /* index: rows of triangles, bit 15 ends one */
typedef struct { int16_t p[3], uv[2], pad; uint32_t c; } VertRec;          /* uv: 1024 is once the picture */
typedef struct { float x, y, z, r; uint32_t c; } LampRec;
typedef struct { uint32_t at; uint16_t side; uint8_t kind, wet; } TexRec;
enum { T_PLAIN, T_HOLES, T_THROUGH, T_LIGHT };

typedef struct {                                         /* what a car drives by: tonnes, metres, 1000 Nm */
    float mass, len, wid, high, wheel[4][5];             /* x, y, z, radius, width; front left, front right, rear left, rear right */
    float final, rear, reverse, idle, red, most, ngear, gear[6], torque[9], more[3][9];
} CarNum;
enum { PART_BODY, PART_BASE, PART_FRONT, PART_REAR, PART_SKIRT, PART_HOOD, PART_SPOILER, PART_ROOF, PART_TRUNK, PART_HEAD, PART_TAIL, PART_WHEEL, NPART };
#define WIDEKIT 16
typedef struct { uint8_t part, kit, lod, pad; uint16_t nvert, nbatch; uint32_t vert, batch; } MeshRec;
typedef struct { int16_t p[3]; int8_t n[3]; uint8_t shade; int16_t uv[2]; } CarVert;  /* p: 4096 is a metre, uv: 2048 once the picture */
typedef struct { uint32_t key, at; uint16_t side; uint8_t kind, pad; } CarTex;
#define PAINT 0xffff                                     /* picture of a batch: that of the paint */
typedef struct {                                         /* SNC1 */
    char magic[4]; uint32_t size, nmesh, nbatch, nindex, ntex, skin, nskin;
    uint32_t num, lights, meshes, batches, index, verts, textable, texdata; char name[32];
} CarHead;

typedef struct { char name[32], file[16]; float length; uint32_t closed; int8_t map[96][2]; } TownEntry;
typedef struct { char name[32], file[16]; uint8_t kits[32], hoods[32], spoilers[32], roofs[32]; uint8_t nkit, nhood, nspoiler, nroof, nvinyl, pad[3]; CarNum num; } CarEntry;
typedef struct { char name[32], file[16]; } FileEntry;
typedef struct { char magic[4]; uint32_t ntown, ncar, ncivil, nrim, nsong, pad[2]; } Catalog;      /* SNK1, then towns, cars, civil cars (CarEntry), songs (FileEntry) */
typedef struct { uint32_t id, rate, at, bytes, loop; } SoundRec;      /* rate: with the top bit 4 bits a sample */           /* SNS1: magic, number, then these */
_Static_assert(sizeof(TownHead) == 160 && sizeof(NodeRec) == 56 && sizeof(ThingRec) == 60 && sizeof(ShapeRec) == 16 && sizeof(VertRec) == 16 && sizeof(LampRec) == 20, "town");
_Static_assert(sizeof(CarNum) == 292 && sizeof(MeshRec) == 16 && sizeof(CarVert) == 14 && sizeof(CarTex) == 12 && sizeof(CarHead) == 96, "car");
_Static_assert(sizeof(TownEntry) == 248 && sizeof(CarEntry) == 476, "catalog");
#endif
