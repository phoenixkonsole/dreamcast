/* Atoll Nord: what render.c and stage.c share. (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_DRAW_H
#define ATOLL_DRAW_H
#include <kos.h>
#include <dc/fmath.h>
#include "render.h"
#define APART static __attribute__((noinline))           /* else the compiler gives up: too much for one function */
#define SHARED __attribute__((noinline))
#define NEARZ nearest
#define W 640
#define H 480
typedef struct { float w, x, y, z, u, v; uint32_t c; } V;
enum { T_GROUND, T_WATER, T_METAL, T_FROND, T_PALM, T_BUSH, T_GLOW, T_FONT, NTEX };
enum { FOG = 1, SMOOTH = 2, ADD = 4, SHARP = 8, CLAMP = 16, BEHIND = 32, TIMES = 64 };
extern float nearest; extern matrix_t view; extern float F, FAR, cam[3], R[3], U[3], D[3], now; extern pvr_poly_hdr_t h_sky, h_water, h_glow, h_soft, h_slab, h_model;
static inline void put(uint32_t flags, const V *t) { pvr_vertex_t *o = pvr_dr_target(); o->flags = flags; o->x = t->x; o->y = t->y; o->z = t->z; o->u = t->u; o->v = t->v; o->argb = t->c; o->oargb = 0; pvr_dr_commit(o); }
static inline void head(const pvr_poly_hdr_t *h) { pvr_prim(h, sizeof *h); }
static inline void project(float x, float y, float z, V *t) {
    float w = 1; mat_trans_nodiv(x, y, z, w); (void)z; t->w = w; if (w < NEARZ) { t->x = x; t->y = y; t->z = 0; return; }
    const float k = frsqrt(w * w); t->x = x * k; t->y = y * k; t->z = k;
}
uint32_t mix(uint32_t a, uint32_t b, float t);
void  tri(const V *a, const V *b, const V *c);
void  quad(const V *a, const V *b, const V *c, const V *d);              /* round the edge */
void  look(void);                                        /* the matrix from cam, R, U, D and F */
int   seen(float x, float y, float z, float r);          /* 2: nothing of it is behind the eye */
void  make_header(pvr_poly_hdr_t *h, pvr_list_t list, int t, int how);
void  card(float x, float y, float z, float wide, float high, uint32_t c);
void  glow(float x, float y, float z, float size, uint32_t c);
void  letters_first(void);                               /* what is written comes before everything else, later things before earlier ones */
void  letters_from(float z);
float letters_next(void);
extern float screen;                                     /* how large the picture is that is being drawn, 1: the whole */
extern float lean_x, lean_z;                             /* see card */
#endif
