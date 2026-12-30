/* The files of tools/bdata/pack.py as they lie in memory. Little endian, every record a multiple of 2 or 4 bytes. GPL v3 */
#ifndef BD_DATA_H
#define BD_DATA_H
#include <stdint.h>
typedef struct { char magic[4]; uint32_t size, nseg, nnode, nchunk, ntex, ntri, texbytes, segs, nodes, chunks, batches, index, verts, points, faces, first, lists, textable, texdata; } TrackHead;   /* BDT2 */
typedef struct { float lo[2]; uint32_t point, npoint, face, nface, first, list; uint16_t nx, nz; } SegRec;     /* collision */
typedef struct { float at[3], mid[3], r; uint32_t vert, batch; uint16_t nvert, nbatch, kind, pad; } ChunkRec;     /* what is seen; kind as in its pictures */
typedef struct { float p[3], d[2], left, right, dist; uint32_t seg; } NodeRec;      /* left < 0 < right, along (dz, -dx) */
typedef struct { uint16_t tex, n; uint32_t index; } BatchRec;                       /* rows of triangles, bit 15 ends one */
typedef struct { int16_t p[3], uv[2], pad; uint32_t c; } VertRec;                   /* 64 a metre; 1024 once the picture */
typedef struct { uint16_t p[3], kind; } FaceRec;
typedef struct { uint32_t at; uint16_t side; uint8_t kind, pad; } TexRec;
typedef struct { char magic[4]; uint32_t size, nmesh, ntex, texbytes, meshes, batches, index, verts, textable, texdata, numbers; } CarHead;                       /* BDC2 */
typedef struct { float at[3], radius; uint32_t lod, front, batch, nbatch; } MeshRec;     /* radius 0: body */
typedef struct { uint16_t tex, n; uint32_t index, color, vert, nvert; } CarBatch;      /* color 0: paint */
typedef struct { int16_t p[3]; int8_t n[3], pad; int16_t uv[2]; } CarVert;          /* 4096 a metre */
typedef struct { float mass, torque, final, gear[6], down, up, red, drag, steer_slow, steer_fast, response, brake, boost_top, front, rear; } CarNum;
#define CELL 16.0f
#define CORNERS 256              /* most of a chunk */
_Static_assert(sizeof(SegRec) == 36 && sizeof(ChunkRec) == 44 && sizeof(NodeRec) == 36 && sizeof(VertRec) == 16 && sizeof(CarVert) == 14 && sizeof(CarBatch) == 20 && sizeof(MeshRec) == 32, "records");
#endif
