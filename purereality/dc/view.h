/* The files of convert/scene.py and the figure in them. (c) 2026 Pascal Papara, GPL v3 */
#ifndef VIEW_H
#define VIEW_H
#include <stddef.h>
#include <stdint.h>
enum { UNLIT = 1, MASKED = 2, ALPHA = 4, ADD = 8, GUESSED = 16 };
typedef struct { uint32_t form, size; const uint8_t *data; } Texture;
typedef struct { int16_t texture; uint16_t flags; uint32_t colour; } Material;
typedef struct { uint32_t n; const uint16_t *w; } Part;
typedef struct { uint32_t n, nparts; const float (*pos)[3], (*uv)[2]; const int8_t (*nrm)[4]; Part *part; } Mesh;
typedef struct { uint32_t mesh, nuse; const float (*m)[4]; const uint32_t *use; } Placed;
typedef struct { uint32_t frames; float fps; const int16_t (*turn)[4]; const float (*move)[3]; } Move;
typedef struct { Mesh mesh; const uint32_t *use; const uint8_t (*bone)[4], (*weight)[4]; uint32_t nbones, nmoves; const int16_t *parent; const float (*back)[3][4], (*size)[3]; Move move[2]; } Figure;
typedef struct { uint32_t rate, size; const uint8_t *data; } Sound;
typedef struct { uint32_t ntextures, nmaterials, nmeshes, nplaced, nsounds; Texture *texture; const Material *material; Mesh *mesh; Placed *placed; Figure figure; Sound *sound; float light[3], light_colour[3], start[3][4]; } Scene;
const char *scene_open(Scene *s, const uint8_t *file, size_t size);     /* NULL: good. The file has to stay, at a multiple of 4 */
/* walk: 0 stands, 1 walks, between is mixed. Points and directions go to pos and nrm, in the world */
void figure_pose(const Scene *s, float time, float walk, const float *at, float turn, float (*pos)[3], float (*nrm)[3]);
#endif
