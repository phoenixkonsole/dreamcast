/* Atoll Nord: drawing. (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_RENDER_H
#define ATOLL_RENDER_H
#include "game.h"
extern int stat_tris;
int   render_init(const uint8_t *art, uint32_t size);
int   render_models(const uint8_t *file, uint32_t size); /* the file stays in use; how many can stand around, -1: unusable */
const float *render_radii(void);
int   render_land(void);                                 /* light and colour of the island in use; 0: there was room */
void  render_frame(void (*over)(void), int playing);
void  text(float x, float y, float size, uint32_t colour, const char *s);
float text_width(float size, const char *s);
void  bow(float dir, float r, float wide, float thick, uint32_t c);
void  slab(float x0, float y0, float x1, float y1, uint32_t top, uint32_t bottom);
int   on_screen(float x, float y, float z, float *sx, float *sy);
/* the demo mode, src/stage.c */
int   stage_pictures(const uint8_t *file, uint32_t size);                /* go to the memory of the graphics chip, the files can go afterwards */
int   stage_colours(const uint8_t *file, uint32_t size);
int   stage_begin(void);                                 /* after demo_use */
void  stage_end(void);
void  stage_frame(void (*over)(void));
void  stage_radar(float x, float y, float r);            /* among what is written */
#endif
