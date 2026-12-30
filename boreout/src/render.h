/* Boreout DC: drawing with the PowerVR2. GPL v3 */
#ifndef BD_RENDER_H
#define BD_RENDER_H
#include "game.h"
enum { V_CHASE, V_FAR, V_BUMPER, NVIEW };
extern int view_kind, stat_tris, stat_verts, stat_sent, stat_us[6]; int render_reach(void); extern uint64_t render_began;       /* when the chip was free for this picture */
int   render_init(void);
int   render_track(const void *file);                   /* the file has to stay in memory */
int   render_car(int model, const void *file, uint32_t size, uint32_t paint);     /* so has this one */
void  render_drop(void);
void  render_frame(void (*overlay)(void), int world, float dt);
void  car_model(int car, int model);
float text(float x, float y, float size, uint32_t c, const char *s);     /* returns where it ends */
float text_width(float size, const char *s);
void  box(float x0, float y0, float x1, float y1, uint32_t top, uint32_t bottom);
#endif
