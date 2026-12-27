/* The files on the disc, made by tools/make_data.py. Little endian. (c) 2026 Pascal Papara, GPL v3 */
#ifndef TC_DATA_H
#define TC_DATA_H
#include <stdint.h>

#define ENDSTRIP 0x8000                 /* in an index: the last corner of its row of triangles */

/* TRnn.BIN: a track. Pictures: VQ, twiddled, with mipmaps; they are at the end so that their memory can be given back */
typedef struct {
    char magic[4];                      /* DCT1 */
    uint32_t bytes, ncell, nbatch, ncorner, nindex, npic, most, picbytes;
    uint32_t cells, batches, corners, index, pics, picdata;     /* where they are in the file */
    int32_t back, backtype;             /* picture around everything, or -1; how it goes round, as in grscene.cpp */
    float sky[3], sun[3];
    char name[28];
} TrackFile;
typedef struct { float x, y, z, r, scale; uint32_t batch; uint16_t nbatch, zero; } Cell;
typedef struct { uint16_t pic, detail; uint32_t corner, index; uint16_t ncorner, nindex; } Batch;     /* detail: 0 small things, 1 middle, 2 large, 3 large and near, 4 the same from far away */
typedef struct { int16_t p[3]; uint16_t c; int16_t uv[2]; } Corner;                 /* place: * scale + middle; picture: / 1024 */
typedef struct { uint32_t at; uint16_t side, holes; } PicRec;

/* CARnn.BIN: a car of three forms and two wheels (radius 1, half as wide as 1, axle along y); its rim and its paints at the end */
typedef struct { uint16_t nv, ni; uint32_t at; } MeshRec;
typedef struct {
    char magic[4];                      /* DCC1 */
    uint32_t npaint, side, paintbytes, rimside, rimbytes, pics;
    float lo[3], hi[3];
    MeshRec body[3], wheel[2], dot;     /* dot: the body when it is only some pixels; empty in older files */
} CarFile;
typedef struct { int16_t p[3]; int8_t n[3], z; int16_t uv[2]; } CarCorner;          /* / 4096 */

/* BASE.BIN: the catalogue, letters, sounds */
typedef struct {
    char magic[4];                      /* DCB1 */
    uint32_t ntrack, ncar, nrobot, nsound, nfx;                  /* the sounds after the first nfx are engines */
    uint32_t tracks, cars, robots, letters, sounds, samples;
} BaseFile;
typedef struct { char id[20], category[8], name[40], author[40]; float length, width; uint16_t file, pits; int8_t map[64][2]; } TrackRec;
typedef struct { char id[20], name[32], category[20]; uint16_t file, engine, drive, npaint; float rpmscale, mass; uint32_t power; } CarRec;
typedef struct { char module[12], name[24]; uint16_t index, car, paint, zero; } RobotRec;
typedef struct { uint32_t rate, at, bytes; } SoundRec;
enum { FX_SKID, FX_ROAD, FX_GRASS, FX_CRASH1, FX_CRASH2, FX_CRASH3, FX_BOTTOM, FX_GEAR, FX_BACKFIRE, FX_BEEP, FX_GO, FX_MENU, NFX };

/* TEXTS.BIN: "DCX1", number, 0; for each: place of the name, place, packed bytes, bytes. Sorted by name, packed by deflate */
typedef struct { uint32_t name, at, packed, bytes; } TextRec;
/* TITLE.BIN, MENU.BIN: side, holes, zeros up to 32, picture. MUSIC.BIN: "DCM1", rate, bytes, zeros up to 2048, ADPCM */
#endif
