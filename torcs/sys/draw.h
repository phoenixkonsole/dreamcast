/* Drawing with the PowerVR2. (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#include <stdint.h>
#include <stdarg.h>
#include "data.h"
#include "race.h"

enum { VIEW_CHASE, VIEW_FAR, VIEW_HOOD, VIEW_ROAD, NVIEW, VIEW_TV };
struct Model { char *file; const CarMesh *mesh; void *tex[8]; uint32_t skin_bytes[8]; char name[32]; };
extern int draw_corners, draw_vram_low;

int draw_init(void);
/* pictures of the menu */
int pic_show(int slot, const char *book, int n);                      /* puts picture n of a book into the video memory */
enum { NPIC = 4 };

/* takes the file (from malloc) and keeps what is needed of it; 0: done */
int draw_track(char *file, uint32_t size);
void draw_no_track(void);
int draw_car(int slot, char *file, uint32_t size, int bot, int side);   /* bot: whose paint, -1: its own; side: 256 or 512 */
void draw_no_cars(void);
Model *draw_model(int slot);

void draw_begin(void);
void draw_race(const tCarElt *const *who, const int *view, int players, float dt);       /* 1 or 2 pictures */
void draw_show_car(int slot, float turn, float dt);                     /* a car in the menu */
void draw_marks_clear(void);
const float *draw_eye(int player);                                      /* where the picture was taken from */
void draw_over(void);                                                   /* from here on what is before the picture */
void draw_end(void);

/* flat things, after draw_over. Colours: ARGB */
void box(float x, float y, float w, float h, uint32_t c);
void slope(float x, float y, float w, float h, uint32_t left, uint32_t right);
void line(float x0, float y0, float x1, float y1, float w, uint32_t c);
void pic(int slot, float x, float y, float w, float h, uint32_t c);
float text(float x, float y, float size, uint32_t c, const char *s);     /* size 1: 22 lines; returns the end */
float text_right(float x, float y, float size, uint32_t c, const char *s);
float text_middle(float x, float y, float size, uint32_t c, const char *s);
float text_width(float size, const char *s);
void ball(float x, float y, float r, uint32_t c);
void draw_map(const tCarElt *me, float x, float y, float side);
