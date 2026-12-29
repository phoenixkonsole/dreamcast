/* The parts that belong to the Dreamcast. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef DC_H
#define DC_H
#include "n64.h"
int video_init(void); void video_reset(void);
void video_text(float x, float y, u32 colour, const char *t); int video_text_width(const char *t);
void video_box(float x, float y, float w, float h, u32 colour);
void video_again(void);                     /* the last picture once more, with the texts */
extern int video_skip, video_dim, video_smooth;             /* leave out the next pictures; darker, for the menu; 0 dots, 1 as the game wants it */
extern struct Video { u32 shown, corners, texels, us_send, us_wait; } video_stats;
int sound_init(void); void sound_pause(int on);
void sound_watch(void);
extern struct Sound { u32 late, early; int lead; } sound_stats;
/* The way through the store queues to 0x10000000 (polygons), 0x04000000 (textures) and 0x00800000 (sound memory). With the MMU each has
 * a fixed window: KOS would change two entries of the TLB for each transfer, and Flycast forgets to do so after some 30000 */
extern int sq_windows; u32 *sq_open(u32 to); void sq_close(void);
#endif
