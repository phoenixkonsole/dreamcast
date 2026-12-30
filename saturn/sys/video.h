/* The picture of the Saturn, drawn by the PowerVR (video.c). */
#pragma once
#include "core.h"

enum { FILTER_SHARP, FILTER_SMOOTH, FILTER_LINES, FILTER_SMOOTH_LINES, FILTERS };
extern int video_filter;        /* one of the above */
extern int video_full;          /* 1: the picture fills the screen, 0: whole multiples of its lines */
extern int video_dim;           /* 1: darkened, a menu lies over it */
extern struct { u32 pictures, same, quads, cells, texels, ms_make, ms_send; } video_stats;

int video_init(void);
void video_flush(void);         /* forgets every texture, after loading a state */
void video_again(void);         /* shows the last picture once more, for the menu */
void video_text(float x, float y, u32 argb, const char *text);   /* over the next picture; 640 x 480 */
void video_box(float x, float y, float w, float h, u32 argb);
int video_save(STATE *);
int video_load(STATE *);
int video_text_width(const char *text);
