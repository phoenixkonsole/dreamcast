/* (c) 2026 Pascal Papara, GPL v3 */
#ifndef LIVE_H
#define LIVE_H
#include <stdint.h>
void live_panes(void);                                  /* what the game shows above the picture, with the five below */
int  live_wide(const char *s, int n);                   /* of letters 26 high */
void live_text(float x, float y, float size, uint32_t c, const char *s, int n);
void live_box(float x0, float y0, float x1, float y1, uint32_t c);
void live_picture(float x0, float y0, float x1, float y1, uint32_t c, int material);
int  live_where(const float *p, float *o);              /* where a point of the level is to be seen, and how large 1 is there. 0: behind the eye */
#endif
