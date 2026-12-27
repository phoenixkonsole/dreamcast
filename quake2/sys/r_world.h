/* Converted levels and models: tools/q2data writes them. GPL-2.0-or-later. */
#ifndef R_WORLD_H
#define R_WORLD_H
#include <stdint.h>
enum { W_NODES, W_LEAFS, W_MARKS, W_SURFS, W_CORNERS, W_VERTS, W_TEXINFO, W_NAMES, W_MODELS, W_LIGHT, W_LUMPS };
typedef struct { char magic[4]; int32_t pages; struct { int32_t at, size; } lump[W_LUMPS]; } worldHead_t;
typedef struct {                /* child < 0: leaf -1 - child */
	int32_t visframe;
	int16_t mins[3], maxs[3];
	uint16_t plane;
	int16_t child[2];
	uint16_t parent;            /* 0xffff: none */
	uint16_t firstsurf, numsurf;
} wnode_t;
typedef struct {
	int32_t visframe;
	int16_t mins[3], maxs[3];
	uint16_t parent;
	int16_t cluster, area;
	uint16_t firstmark, nummark, zero;
} wleaf_t;
typedef struct {
	uint16_t plane;
	uint8_t side, page;         /* page 255: no light map */
	uint16_t texinfo, corners;  /* water and the like: single triangles */
	uint32_t first;
	int16_t mins[2];
	uint8_t ext[2], lx, ly;     /* in luxels */
	uint8_t styles[4];
	int32_t light;              /* light that changes: here are four floats, then the samples; else -1 */
	int32_t visframe;
} wsurf_t;
typedef struct { uint16_t vert; int16_t u, v; uint16_t lu, lv; } wcorner_t;   /* 1/32 of a texel; 1/65536 of a page */
typedef struct { float vecs[2][4]; int32_t flags; int16_t next, frames, texture; uint16_t w, h, zero; } wtexinfo_t;
typedef struct { float mins[3], maxs[3], origin[3], radius; int32_t headnode, firstsurf, numsurf; } wmodel_t;

typedef struct {
	char magic[4];              /* QMD1 */
	int32_t skins, verts, corners, strips, frames, framesize;
	int32_t atSkins, atCorners, atStrips, atFrames, size;
	int32_t places, atPlaces;   /* uint16_t for every frame of the original: which it is here, 0x8000: between it and the next */
} meshHead_t;
typedef struct { float u, v; uint16_t vert, zero; } mcorner_t;
typedef struct { float scale[3], move[3]; uint8_t v[4][4]; } mframe_t;
#endif
