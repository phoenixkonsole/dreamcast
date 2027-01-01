/* The parts that belong to the Dreamcast. (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef DC_H
#define DC_H
#include "gc.h"
int video_init(void); void video_reset(void);
void video_text(float x, float y, u32 colour, const char *t); int video_text_width(const char *t);
void video_box(float x, float y, float w, float h, u32 colour);
void video_again(void);                     /* a plain ground with the texts: the menu */
extern int video_smooth;                    /* 0 dots, 1 as the program wants it */
extern struct Video { u32 shown, corners, texels, us_send, us_wait, lost, shots, full; } video_stats;
int sound_init(void); void sound_pause(int on); void sound_watch(void);
extern struct Sound { u32 late, early, voices; } sound_stats;
/* The way through the store queues to 0x10000000 (polygons), 0x04000000 (textures) and 0x00800000 (sound memory). With the MMU each has
 * a fixed window: KOS would change two entries of the TLB for each transfer, and Flycast forgets to do so after some 30000 */
extern int sq_windows; u32 *sq_open(u32 to); void sq_close(void);
/* pages.c: the tables of the MMU, and what of the memory of the GameCube has to wait elsewhere */
#define ARAM_AT 0x60000000u                 /* the memory of the signal processor. An address of the program is never there */
#define WAITING 1u
#define AWAY 2u
extern u32 page_table[]; u32 pages_init(void), pages_taken(void); int jit_give_back(void), tex_less(void); void draw_less(void); int page_comes(u32 *entry), pages_less(void), aram_there(u32 a); void pages_watch(int second), pages_back(void);
extern struct Pages { u32 out, in; } pages_stats;
#endif
