/* Drawing with the PowerVR2. (c) 2026 Pascal Papara, GPL v3 */
#ifndef DC_RENDER_H
#define DC_RENDER_H
#include <stdint.h>
#include "data.h"

#define MAXVIEW 4
#define MAXSLOT 8                       /* cars in one race */
#define NCARFILE 14
enum { V_NEAR, V_FAR, V_BONNET, V_BUMPER, V_SIDE, V_SHOW, NVIEW = V_SIDE };         /* the last ones only for the demo and the menu */

typedef struct { uint32_t h[8] __attribute__((aligned(32))); void *mem; int side; } Pic;
typedef struct {
    int car;                            /* index of tCarElt; -1: only the car of the menu */
    int mode, back;                     /* back: looks behind */
    float x0, y0, x1, y1;               /* on the screen, in steps of 32 when there are several */
    float yaw;                          /* follows the car */
    int slot, paint; float turn;        /* V_SHOW */
} View;
extern int stat_tris, stat_corners, stat_soft, stat_cars;
extern float rd_quality;                /* .4 .. 1: how much of the world is drawn; dc_main.cpp keeps it as high as the time allows */

int rd_init(const uint8_t *letters);
int rd_track(uint8_t *file, size_t bytes);                  /* takes the file; NULL: none */
int rd_model(int car, uint8_t *file, size_t bytes, uint32_t paints);                 /* the same; paints: which are needed */
int rd_has_model(int car);
void rd_reset(void);                                        /* smoke and marks */
void rd_slot(int slot, int car, int paint);                 /* tCarElt number slot looks like this */
void rd_frame(View *views, int n, float dt, void (*overlay)(void));                  /* n 0: only the overlay */
int rd_picture(Pic *p, const uint8_t *file);                /* TITLE.BIN and so on; NULL: free */

/* only in the overlay */
float text(float x, float y, float size, uint32_t c, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
float text_width(float size, const char *s);
void center(float x, float y, float size, uint32_t c, const char *s);
void right(float x, float y, float size, uint32_t c, const char *s);
void box(float x0, float y0, float x1, float y1, uint32_t top, uint32_t bottom);
void line(float x0, float y0, float x1, float y1, float w, uint32_t c);
void dot(float x, float y, float r, uint32_t c);
void picture(const Pic *p, float x0, float y0, float x1, float y1, uint32_t c);
void picture_behind(const Pic *p, uint32_t c);
void clock_text(char *b, double t);
#endif
