/* Drawing for racing games: ground, blocks, plants, cars, water, writing. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RK_DRAW_H
#define RK_DRAW_H
#ifdef __DREAMCAST__
#include <kos.h>
#endif
#include "rk_data.h"
#include "rk_world.h"
#ifdef __cplusplus
extern "C" {
#endif
#ifndef __DREAMCAST__
typedef struct { uint32_t cmd[8]; } pvr_poly_hdr_t;         /* tests on a PC draw nothing */
#endif
#define NSLOT 12
#define PI 3.14159265f
typedef struct { float pos[3], rot[4]; } Place;                                    /* turn: x, y, z, w */
typedef struct { float pos[3], m[3][3], vel[3];                                    /* m: where the car looks, its left, its up */
    int nwheel; struct { float pos[3], spin, steer, r, slip, down[3]; uint8_t on, surf; } wheel[8];
    float speed, rpm, turns, gas, brake, skid, damage, boost, boosting, hit, inwater; int gear, round; float way[3]; } CarState;      /* way: where the eye behind it looks */ /* rpm: 0 .. 1 of the most; turns: per minute; round: a ball */
typedef struct { void *mem; pvr_poly_hdr_t h; int w, high; } Pic;
extern const TrackHead *trk; extern const CarHead *model[NSLOT]; extern rkWorld world; extern int stat_tris; extern float detail; extern float cam[3], camF[3], camU[3];
float clampf(float v, float a, float b);
int  draw_init(const uint8_t *font);
int  draw_track(uint8_t *f, const uint8_t *pictures);     /* 0: fine; the file has to stay, the pictures not */
void draw_drop_track(void);
int  draw_model(int slot, const uint8_t *f, int skin);    /* the file has to stay */
void draw_look(const float *from, const float *to, const float *up, float zoom);    /* zoom: 1 is 90 degrees from side to side */
void draw_effects_reset(void);
void draw_effects(const CarState *c, int slot, float dt);  /* dust, marks and so on; colours by surface: rk_dust */
int  draw_loose(float dt);                                 /* what lies around and flies away; dt < 0: all of it back to its place. Gives how fast the car was that hit something, or 0 */
extern uint32_t rk_dust[256];                              /* by surface as in the world: colour with alpha, 0: none */
typedef struct { const CarState *car; int slot; float ghost; } Shown;               /* ghost: 0 solid .. 1 */
extern Shown shown[NSLOT]; extern int nshown;
extern struct { float pos[3], r; int on; } gate;           /* the next place to pass */
void draw_frame(void (*overlay)(void), float dt, int scene);
/* writing and pictures, only from overlay */
float text_width(float size, const char *s);
float text(float x, float y, float size, uint32_t c, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
void center(float x, float y, float size, uint32_t c, const char *s);
void box(float x0, float y0, float x1, float y1, uint32_t a, uint32_t b);
void line(float x0, float y0, float x1, float y1, float w, uint32_t c);
void dot(float x, float y, float r, uint32_t c);
void picture(const Pic *p, float x0, float y0, float x1, float y1, uint32_t c);
int  pic_load(Pic *p, const void *data, int w, int h, int flags);
void pic_free(Pic *p);
const Pic *draw_map(void);
#ifdef __cplusplus
}
#endif
#endif
