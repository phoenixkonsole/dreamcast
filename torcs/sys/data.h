/* What tools/tcdata writes: tracks (TCM1), cars (TCC1), pictures and sounds inside of archives (TCP1).
   (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#include <stdint.h>

/* a track. Places: offsets from the head. Rows of triangles: each corner makes one with the two before; the last has 0x8000 */
struct TrackMesh { char magic[4]; uint32_t nchunk, nbatch, nvert, nrow; float sun[3], ambient[3], diffuse[3], back[3];
                   float low, high; uint16_t round[4];                  /* the panorama: height of its edges over its distance; pictures from +x to the left */
                   uint32_t chunks, batches, verts, rows; };
struct Chunk { float c[3], r, scale; uint32_t batch; uint16_t nbatch, pad; };                /* both: seen from behind as well */
struct Batch { uint16_t tex, both, nv, nr; uint32_t vert, row; float uv; };
struct TrackVert { int16_t p[3]; uint16_t c; int16_t uv[2]; };         /* c: RGB565, light and shadow */

/* a car: x ahead, y left, z up; 1/4096 of a metre */
enum { CAR_LODS = 3, CAR_BOTS = 10 };
struct CarMesh { char magic[4]; uint16_t nskin, nother; uint8_t bot[CAR_BOTS], pad[2]; float low, high, length; struct { uint32_t first, n; } lod[CAR_LODS]; };
struct CarBatch { uint16_t tex, both, nv, nr; uint32_t vert, row; };    /* behind the head; tex 0: the paint */
struct CarVert { int16_t p[3]; int8_t n[3], pad; int16_t uv[2]; };

struct TexRec { uint32_t at; uint16_t side, flags; };                  /* VQ, square, twiddled; small versions first */
enum { TEX_ALPHA = 1, TEX_NOMIPS = 2 };
struct SoundRec { uint32_t rate, samples; };                           /* 16-bit samples follow */
