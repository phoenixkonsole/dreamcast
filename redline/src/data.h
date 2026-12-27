/* The files of tools/rdata/pack.py and make.py as they lie in memory. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RA_DATA_H
#define RA_DATA_H
#include <stdint.h>
#define PROFILE 9
typedef struct {
    char magic[4]; uint32_t size, nblock, nnode, ntex, biggest, closed, texbytes;
    uint32_t blocks, nodes, verts, batches, quads, textable, texdata;      /* from the start of the file */
    uint32_t zenith, horizon; char name[32];
    uint16_t panel, npanel; uint32_t clouds; float angle, low, high; uint32_t nmover, movers;      /* horizon: first picture, how many (0: none), height of its edges over distance */
} TrackHead;
typedef struct { float x, y, z, r, scale; uint32_t vert; uint16_t nvert, nhigh, nlow, pad; uint32_t batch; } BlockRec;  /* low batches follow the high ones */
typedef struct { uint32_t nkey; float step; uint32_t at, pad; } MoverRec;    /* its shape: BlockRec nblock + i; at: from the first of these, float[7] each: place, quaternion */
typedef struct { float p[3], r[3], left, right; int16_t h[PROFILE]; uint16_t rough, block, pad; } NodeRec;
typedef struct { int16_t x, y, z; uint16_t c; } VertRec;
typedef struct { uint16_t tex, n; uint32_t quad; } BatchRec;
typedef struct { uint16_t v[4]; uint8_t uv[8]; } QuadRec;                  /* uv: 64 is once the picture */
typedef struct { uint32_t at; uint16_t side, alpha; } TexRec;                    /* alpha: 1 has holes, 2 lies on the road */

typedef struct { uint16_t nv, ni; uint32_t at; } MeshRec;                  /* the corners, then ni numbers of them: rows of triangles, the last of a row has bit 15 */
#define TORQUE 32
typedef struct {                                         /* tools/rdata/drive.py; the arrays by gear, 0 is reverse */
    float up[8], revs[8], pull[8], torque[TORQUE];       /* m/s to change up; share of the highest revs for each m/s; m/s2 with full torque; share of it from 0 to the highest revs */
    float top, accel, drag, idle, shift, brake, front_brake, front_drive, front_grip, transfer, down, coast, circle;
    float gas_on, gas_off, brake_on, brake_off, steer_in, steer_out; uint32_t ngear, abs;
} Phys;
typedef struct {
    char magic[4]; uint32_t nskin, side, skinbytes; char name[32];
    float mass, top, accel, grip, half[3], wheel[4][3]; MeshRec mesh[6];   /* body, body from afar, four wheels */
    Phys phys;
} CarHead;
typedef struct { int16_t p[3]; int8_t n[3], pad; int16_t uv[2]; } CarVert;  /* p and uv: 4096 is 1 */

typedef struct { char name[32], file[16], origin[16]; float length; int8_t map[64][2]; } TrackEntry;
typedef struct { char name[32], file[16], origin[16]; float mass, top, accel, grip; } CarEntry;
typedef struct { char name[32], file[16]; } SongEntry;
typedef struct { char magic[4]; uint32_t ntrack, ncar, ncivil, npolice, nsong, nfilm, pad; } Catalog;     /* then the entries in this order; civil and police: CarEntry; films: SongEntry */
typedef struct { uint32_t id, rate, at, bytes; } SoundRec;                        /* RLS1: magic, number, then these */

typedef struct { uint32_t at; uint16_t side, kind; } PicRec;                        /* kind 0: patterns, 1: with holes, 2: plain; 4 more: is added to what is there */
typedef struct { char magic[4]; uint32_t npic, revs, text, textbytes, pad[3]; } PicHead;                    /* RLP1, then the PicRecs */
typedef struct { uint16_t line, rate; uint32_t at, bytes; } SpeechRec;            /* RLV1: magic, number, then these */
typedef struct { char magic[4]; uint32_t frames, fps, rate, soundbytes, w, h, pad; } FilmHead;              /* RLF1, the sound, then from a whole sector on the pictures */

_Static_assert(sizeof(PicHead) == 32 && sizeof(SpeechRec) == 12 && sizeof(FilmHead) == 32 && sizeof(MoverRec) == 16, "extras");
_Static_assert(sizeof(TrackHead) == 128 && sizeof(BlockRec) == 36 && sizeof(NodeRec) == 56 && sizeof(QuadRec) == 16, "track");
_Static_assert(sizeof(CarHead) == 480 && sizeof(CarVert) == 14 && sizeof(TrackEntry) == 196 && sizeof(CarEntry) == 80, "car");
#endif
