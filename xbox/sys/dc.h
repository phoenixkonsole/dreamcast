/* The parts that belong to the Dreamcast. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef DC_H
#define DC_H
#include "krnl.h"
int video_init(void);
void video_text(float x, float y, u32 colour, const char *t); int video_text_width(const char *t);
void video_box(float x, float y, float w, float h, u32 colour);
void video_again(void);                     /* a picture with the texts only */
extern struct Video { u32 shown, corners, texels, us_send, us_wait; } video_stats;
int sound_init(void); void sound_pause(int on);
/* mem.c: memory of the Xbox by the MMU, in pieces of 64 KB */
int mem_init(u32 keep);                     /* takes all memory but so much */
int mem_leave(void);                        /* gives up a piece in the memory of the PowerVR */
int mem_there(u32 a);                       /* something was written or loaded there */
extern struct Mem { u32 chunks, free, loads, evicted, chips, packed, unpacked, tries, tough, carried, same, annex; } mem_stats;
/* The way through the store queues to 0x10000000 (polygons), 0x04000000 (textures) and 0x00800000 (sound memory), see nintendont/sys/dc.h */
u32 *sq_open(u32 to); void sq_close(void);
void fatal(const char *f, ...) __attribute__((format(printf, 1, 2), noreturn));
#endif
