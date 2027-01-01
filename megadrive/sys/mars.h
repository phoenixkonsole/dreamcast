/* The 32X, what its parts share. (c) 2026 Pascal Papara, GPL v2 or later */
#pragma once
#include "md.h"
#define PWM_MOST 1024
extern s16 pwm_buf[PWM_MOST * 2]; extern int pwm_count, pwm_rate;
/* what the second picture is made of. It is complete when the beam has reached the bottom: mars_show() is called then, before the program changes it */
enum { MARS_BLANK, MARS_PACKED, MARS_DIRECT, MARS_RUNS };
typedef struct {
	u8 mode[240], shift[240];
	int pri, lines, mixed;                /* pri: it is in front, except for colours with bit 15. mixed: the modes of the lines differ */
	u16 *ram;                             /* the frame buffer that is shown, words */
	u16 colour[256];
} MarsPicture;
extern MarsPicture mars_picture; extern int mars_on;
extern u32 mars_swaps;                     /* how often the frame buffers changed places. The one that is shown cannot be written to */
extern int mars_clock;                    /* 256: the SH-2 have all their cycles. Less where the machine is too slow: time goes on as it should, but they get less done in it */
void mars_show(void);                     /* from the machine this runs on */
void mars_runs(int y, u8 *line);          /* 320 points of a line in runs */
void mars_sync(void);                     /* the SH-2 come up to the time of the 68000 */
