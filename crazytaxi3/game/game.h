/* Crazy Taxi 3's demo on a Dreamcast with the files of tools/convert.py. (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#include <kos.h>
#include <stdint.h>

/* world.c */
extern float pos[3], yaw, speed, turn; extern int bumps;
void  world_load(void);
void  world_start(const float *at);                     /* place and direction */
float ground(float x, float z, float top, float *n);
void  drive(float dt, float steer, float gas, float brake, int back);
void  stand(matrix_t m);

/* draw.c */
typedef struct { uint32_t place; uint16_t w, h, flags, zero; } PicRec;
typedef struct { float x, y, z, r; uint32_t first, count; } MeshRec;
typedef struct { float x, y, z, r, scale; uint32_t corner, batch; uint16_t corners, batches; } BlockRec;
typedef struct { uint16_t pic; uint8_t kind, alpha; uint32_t first; uint16_t count; int8_t dir[3], limit; uint16_t large; } BatchRec;
typedef struct { int16_t x, y, z; uint16_t c; int16_t u, v; } Corner;
typedef struct { float x, y, z, r; uint32_t corner; uint16_t corners, low; } Bound;
typedef struct {
    uint32_t pics, meshes, blocks, batches, corners, indices, bytes;
    const MeshRec *mesh; const BlockRec *block; const BatchRec *batch; const Corner *corner; const uint16_t *index;
    Bound *bound; pvr_poly_hdr_t *head; pvr_ptr_t memory; void *file;
} Bank;
typedef struct { uint32_t place; uint16_t w, h, uw, uh, form, zero; } SpriteRec;
typedef struct { uint32_t count; SpriteRec *rec; pvr_poly_hdr_t *head; pvr_ptr_t memory; } Pack;

extern int corners, lost, shown; extern float range;
void  stop(const char *what, const char *name) __attribute__((noreturn));
void *load(const char *name, uint32_t *size);
void  draw_init(void);
void  bank_load(Bank *b, const char *name, int fog);
void  bank_free(Bank *b);
void  pack_load(Pack *p, const char *name);
void  pack_free(Pack *p);
void  look(const float *from, const float *to, float zoom);
/* what is to be drawn, in the next frame() */
void  add_city(const Bank *b);
void  add_model(const Bank *b, int mesh, matrix_t where, float light);
void  add_lamps(void);                                  /* the light of the taxi on the road */
void  add_sky(const Bank *b, int mesh);
void  add_screen(const Bank *b, int mesh, float x, float y, float size, float roll, float yaw, float pitch);   /* size: pixels of one unit */
void  sprite(const Pack *p, int n, float x, float y, float w, float h, uint32_t c);
void  piece(const Pack *p, int n, const float *xy, float u0, float v0, float u1, float v1, uint32_t c);          /* xy: left top, right top, left bottom, right bottom; u, v in pixels */
void  box(float x, float y, float w, float h, uint32_t c);
void  forget(void);                                     /* what was to be drawn */
void  frame(uint32_t back);
