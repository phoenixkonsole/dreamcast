/* The parts that belong to the Dreamcast. (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef DC_H
#define DC_H
#include <kos.h>
#include "ps2.h"
int video_init(void); void video_reset(void);
void video_text(float x, float y, u32 colour, const char *t); int video_text_width(const char *t);
void video_box(float x, float y, float w, float h, u32 colour);
void video_again(void);                     /* a plain ground with the texts: the menu */
extern int video_smooth;                    /* 0 dots, 1 as the program wants it */
extern struct Video { u32 shown, corners, texels, us_send, us_wait, lost; } video_stats;
int sound_init(void); void sound_pause(int on); void sound_watch(void);
extern struct Sound { u32 late, voices; } sound_stats;
/* The way through the store queues to 0x10000000 (polygons), 0x04000000 (textures) and 0x00800000 (sound memory). With the MMU each has
 * a fixed window: KOS would change two entries of the TLB for each transfer, and Flycast forgets to do so after some 30000 */
extern int sq_windows; u32 *sq_open(u32 to); void sq_close(void);
/* pages.c: the tables of the MMU, and what of the memory of the PS2 has to wait elsewhere */
#define WAITING 1u
#define AWAY 2u
#define ONDISC 3u
int disc_part(u32 sector, u32 byte, u8 *to, u32 n);      /* main.c: for a page that is read again */
extern u32 page_table[]; u32 pages_init(void), pages_taken(void); int page_comes(u32 *entry, irq_context_t *c), pages_less(void); void pages_watch(int second), pages_back(void), pages_report(void);
extern u32 *page_top[]; void page_written(u32 a);
extern struct Pages { u32 out, in, dropped, disc, written; } pages_stats;
u8 *pages_lend(int n); void pages_returned(void);
void sound_film(int on);                    /* on: the sound of the program stops, and another stream can play; off: as before */
int video_film(int on);                     /* room for its pictures. 0: there is none */
#endif
