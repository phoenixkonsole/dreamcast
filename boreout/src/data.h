/* The files of tools/bdata/pack.py as they lie in memory. Little endian, every record a multiple of 2 or 4 bytes. GPL v3 */
#ifndef BD_DATA_H
#define BD_DATA_H
#include <stdint.h>
#define TRACK_MAGIC "BDT7"
#define CAR_MAGIC "BDC4"
#define CATALOG_MAGIC "BDK2"
typedef struct { char magic[4]; uint32_t size, nseg, nnode, nchunk, ntex, ntri, texbytes, haze, nplace, nbar, nglow, segs, nodes, chunks, batches, index, verts, points, faces, first, lists, textable, texdata, sight, bars, glows; } TrackHead;   /* the last two pictures are what cars mirror, outside and below a roof. sight: for each node the number of its place (15 bits; the 16th: below a roof), then for each place one bit a chunk: may be seen from there */
typedef struct { float lo[2]; uint32_t point, npoint, face, nface, first, list; uint16_t nx, nz; } SegRec;     /* collision */
typedef struct { float at[3], mid[3], r; uint32_t vert, batch; uint16_t nvert, nbatch, kind, far; } ChunkRec;     /* what is seen; kind as in its pictures; far 1: backdrop, 2: sky around the eye, 3: stands in for the road where that is too far to be seen */
typedef struct { float p[3], d[2], left, right, dist; uint32_t seg; float hidden[2]; } NodeRec;      /* left < 0 < right, along (dz, -dx) */
typedef struct { uint16_t tex, n; uint32_t index; } BatchRec;                       /* rows of triangles, bit 15 ends one */
typedef struct { int16_t p[3], uv[2], pad; uint32_t c; } VertRec;                   /* 64 a metre; 1024 once the picture */
typedef struct { uint16_t p[3], kind; } FaceRec;                 /* kind: bit 15 a wall. The lists of the squares have the walls first */
typedef struct { uint32_t at; uint16_t side; uint8_t kind, pad; } TexRec;
typedef struct { char magic[4]; uint32_t size, nmesh, ntex, texbytes, meshes, batches, index, verts, textable, texdata, numbers; } CarHead;       /* its pictures may be of kind 4: 16 bits a point, not squeezed */
typedef struct { float at[3], radius; uint32_t lod, front, batch, nbatch; } MeshRec;     /* radius 0: body */
typedef struct { uint16_t tex, n; uint32_t index, color, vert, nvert, gloss; } CarBatch;      /* color 0: paint; gloss: 0 to 255 how much it mirrors, 256: a pane */
typedef struct { int16_t p[3]; int8_t n[3], pad; int16_t uv[2]; } CarVert;          /* 4096 a metre */
typedef struct { float mass, torque, final, gear[6], down, up, red, drag, steer_slow, steer_fast, response, brake, boost_top, front, rear;
    float v_slow, v_fast, steer_drag, engine_brake, roll_brake, roll_accel, roll_steer, roll_drift, drift_sin, drift_min, drift_max, drift_60, drift_110, drift_auto, drift_rate, drift_speed, drift_press, wall, low_speed, low_angle, boost_fwd, boost_up, bounce;
    float half, high, nose, tail, lamp_f[3], lamp_r[3]; } CarNum;       /* from the body: half its width, height, front and rear end, lamps of one side */
typedef struct { char magic[4]; uint32_t size, npic, nfont, pics, fonts, data; } FrontHead;                               /* BDP1 */
typedef struct { uint32_t at; uint16_t side; uint8_t tiles, kind; uint16_t w, h; } PicRec;        /* kind: 0 covers, 2 lets through, 3 adds light; side 0: not there */
typedef struct { float u0, v0, u1, v1, width, before, after; } LetterRec;                       /* from the space on, 224 a font; in heights of a line */
#define CELL 16.0f
#define CORNERS 256              /* most of a chunk */
_Static_assert(sizeof(SegRec) == 36 && sizeof(ChunkRec) == 44 && sizeof(NodeRec) == 44 && sizeof(VertRec) == 16 && sizeof(CarVert) == 14 && sizeof(CarBatch) == 24 && sizeof(MeshRec) == 32 && sizeof(CarNum) == 212 && sizeof(PicRec) == 12 && sizeof(LetterRec) == 28, "records");
#endif
