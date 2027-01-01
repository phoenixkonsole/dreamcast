/* The parts that belong to the Dreamcast. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef DC_H
#define DC_H
#include "psp.h"
int video_init(void); void video_reset(void);
void video_text(float x, float y, u32 colour, const char *t); int video_text_width(const char *t);
void video_box(float x, float y, float w, float h, u32 colour);
void video_again(void);                             /* a plain ground with the texts, for the menu */
void over_picture(void);                            /* called before each picture goes out: texts over it */
extern int video_smooth; extern struct Video { u32 shown, corners, texels, us_send, us_wait, lost; } video_stats;
int sound_init(void); void sound_watch(void); void sound_pause(int on); extern struct Sound { u32 late, full; } sound_stats;
/* The way through the store queues to 0x10000000 (polygons), 0x04000000 (textures) and 0x00800000 (sound memory). With the MMU each has
 * a fixed window: KOS would change two entries of the TLB for each transfer, and Flycast forgets to do so after some 30000 */
extern int sq_windows; u32 *sq_open(u32 to); void sq_close(void);
/* pages.c */
int memory_init(void); void frames_back(void); void pages_watch(int second); int pages_less(void), pages_closer(void), ge_less(void); void video_less(void); int pages_name(const char *file); void pages_reads(u32 to, int name, u32 at), pages_read(int n);
extern int frames, frames_free; extern struct Pages { u32 out, in, disc, dropped; } pages_stats;      /* to and from the video memory, from the disc, simply gone */
#endif
