/* Boreout DC: drawing with the PowerVR2. GPL v3 */
#ifndef BD_RENDER_H
#define BD_RENDER_H
#include "game.h"
#define NMODEL 12
enum { V_CHASE, V_FAR, V_BUMPER, NVIEW };
enum { W_NONE, W_ROAD, W_SHOW };                         /* what lies behind the flat things */
extern int look_back, wide_screen; extern int view_kind, stat_tris, stat_verts, stat_sent, stat_us[6]; int render_reach(void); extern uint64_t render_began;       /* when the chip was free for this picture */
extern float eye[3];
int   render_init(void);
int   render_track(const void *file);                   /* the file has to stay in memory */
int   render_car(int model, const void *file, uint32_t size);     /* so has this one */
void  render_drop(void);
void  replay_note(void);                                 /* after every step of the game: remembers how the cars stood */
int   replay_begin(void);                              /* puts the cars where the camera of a crash sees them; 0: they are there */
void  replay_end(void);
int   replay_shown(void);                              /* the camera shows what was */
void  render_mirror(int side, void *mem);               /* what a car mirrors in the showroom */
int   replay_event(void);                               /* 1: a camera has just shown the crash once more */
void  render_frame(void (*overlay)(void), int world, float dt);
void  render_show(int model, uint32_t paint, float turn, float x, float far);       /* a car in the showroom; model -1: none */
void  car_model(int car, int model, uint32_t paint);
/* flat things, each a little nearer than the one before */
void  depth(int behind);                                 /* 1: behind the car of the showroom */
void  layer(void);
void  flat_head(void);
void  quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t top, uint32_t bottom, float slant);
void  shade(float x0, float y0, float x1, float y1, uint32_t left, uint32_t right);
void  tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c);
void  box(float x0, float y0, float x1, float y1, uint32_t top, uint32_t bottom);
float text(float x, float y, float size, uint32_t c, const char *s);     /* the console's own letters. Returns where it ends */
float text_width(float size, const char *s);
/* things in the world for the list of what lets light through: a head has to be sent before */
void  world_begin(void);
void  face(const float *a, const float *b, const float *c, const float *d, float u0, float v0, float u1, float v1, uint32_t ab, uint32_t cd, float nearer);      /* a b at v0, c d at v1; c lies below a */
void  spot(const float *p, float size, float angle, uint32_t c, float nearer, float u0, float v0, float u1, float v1);        /* always seen from the front */
#endif
