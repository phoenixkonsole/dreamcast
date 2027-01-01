/* The parts that belong to the Dreamcast. (c) 2026 Pascal Papara. GPL v2 or later. */
#ifndef DC_H
#define DC_H
#include "neo.h"
/* video.c */
int video_init(void); int video_game(void); void video_game_end(void); int video_holds(void);      /* the last: a picture has been left out because its graphics are still on the disc */ int video_idle(void);         /* the second when the sizes in neo are known */
void video_text(int x, int y, u32 colour, const char *t); int video_text_width(const char *t);
void video_box(int x, int y, int w, int h, u32 colour);
void video_again(void);                             /* only the texts, for menus */
extern struct Video { u32 tiles, letters, headers, more_colours, loads, missing, held, dropped, us_wait, us_draw; } video_stats;
/* sound.c */
int sound_init(void); void sound_pause(int on); extern int sound_lead, sound_late;
/* disc.c */
#define PAGE 32768u
enum { PAGES_MOST = 4400 };
int disc_init(void); int disc_original(char *title); int disc_open_original(void); void disc_end(void); void disc_changed(void);
int disc_drive(void);                               /* 0 there is a disc, 1 the lid is open, 2 busy or empty */
 int disc_open(const char *file); int disc_load(void); int disc_fill(u32 keep);
const u8 *disc_page(u32 n);                         /* 32 KB of the file, or NULL: comes soon */
void disc_frame(void); int disc_pending(void);
extern u32 disc_reads, disc_waits;
extern int block_small; extern u32 block_count; extern u32 *block_at; extern u8 *tile_empty;      /* packed graphics, 32 tiles each */
void loading(u32 done, u32 all);
#endif
