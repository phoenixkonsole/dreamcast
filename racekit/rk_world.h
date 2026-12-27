/* What cars can touch: a field of heights, triangles in a grid, and posts (trees). z is up, metres.
   Knows nothing of the console and is tested on the PC. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RK_WORLD_H
#define RK_WORLD_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { RK_TERRAIN = 0x00, RK_ROAD = 0x20, RK_PIPE = 0x40, RK_WALL = 0x60, RK_OBJECT = 0x80, RK_POST = 0xA0, RK_KIND = 0xE0 };    /* the lower five bits: which material */
typedef struct { float x, y, z, r, h; } rkPost;
typedef struct { float p[3], n[3], d; uint8_t surf; } rkHit;                   /* d: how far along the ray, or how deep a ball is inside */
typedef struct {
    int hn; float hcell, hx, hy, hz, hscale; const int16_t *hgt; const uint8_t *hsurf;    /* hn * hn heights in rows of y; hsurf: one for each square, first the road */
    int ntri, nvert; const float *vert; const uint16_t *tri; const uint8_t *tsurf;        /* corners of the triangles */
    int nx, ny; float gx, gy, gcell; const uint32_t *start; const uint16_t *list;         /* triangles of each square of the grid */
    int npost; const rkPost *post; const uint32_t *pstart; const uint16_t *plist;
    float roadlift;                                                                       /* the road lies so high above the ground */
} rkWorld;
/* the parts of a file by tools/rk/world.py; 0: fine */
int  rk_world_use(rkWorld *w, const void *hgts, const void *tris, const void *posts);
float rk_ground(const rkWorld *w, float x, float y, float n[3], uint8_t *surf);           /* of the field of heights alone; -1e6 outside */
int  rk_ray(const rkWorld *w, const float o[3], const float d[3], float len, rkHit *hit); /* the nearest thing; posts do not count */
typedef struct { const rkWorld *w; int n, np; uint16_t t[96], p[16]; float lo[3], hi[3]; } rkNear;
void rk_near(const rkWorld *w, const float lo[3], const float hi[3], rkNear *out);        /* what is in this box */
int  rk_ball(const rkNear *near, const float c[3], float r, rkHit *hits, int most);
#ifdef __cplusplus
}
#endif
#endif
