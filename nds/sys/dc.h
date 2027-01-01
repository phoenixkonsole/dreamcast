/* The parts that belong to the Dreamcast. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef DC_H
#define DC_H
#include "nds.h"
int video_init(void); void video_reset(void);
void video_text(float x, float y, u32 colour, const char *t); int video_text_width(const char *t);
void video_box(float x, float y, float w, float h, u32 colour);
void video_again(void);                     /* the menu, before a plain ground */
extern int video_skip;                      /* leave out the next picture */
extern struct Video { u32 shown, corners, tiles, us_send, us_wait; } video_stats;
int sound_init(void); void sound_pause(int on);
/* The way through the store queues to 0x10000000 (polygons), 0x04000000 (textures) and 0x00800000 (sound memory). With the MMU each has
 * a fixed window: KOS would change two entries of the TLB for each transfer, and Flycast forgets to do so after some 30000 */
extern int sq_windows; u32 *sq_open(u32 to); void sq_close(void);
#endif
