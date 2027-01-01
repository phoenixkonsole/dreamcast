/* The Dreamcast's side of the CD32. (c) 2026 Pascal Papara. GPL v3 or later. */
#pragma once
#include <kos.h>
#include "cd32.h"
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int16_t s16; typedef int64_t s64;
/* ---- dcdisc.c: the discs in CD32.LST, or a real CD */
typedef struct {                        /* as tools/gdicreator/creator/cd32.py writes it, little endian */
	char title[48], file[12];
	uint32_t leadout;
	uint16_t size, tracks;              /* of a sector in the file: 2048, or 2336 from the subheader on */
	uint8_t hands, fast, tv, spare;     /* how the buttons lie, boards of 2 MB, 1: 60 Hz */
} disc_head;
typedef struct { uint8_t number, ctl, mode, native; uint32_t lba, first, sectors; } disc_track;
extern disc_head *disc_list; extern int discs;
enum { DRIVE_WAIT, DRIVE_READY, DRIVE_OPEN, DRIVE_EMPTY, DRIVE_WRONG };
int drive_init(void);                   /* reads the list and starts the thread that reads */
int drive_choose(int i);                /* one of the list, or -1: the real CD in the drive */
int drive_state(void);
int drive_poll(void);                   /* once a picture: 1 a disc came, -1 it is gone, 0 nothing new */
extern int drive_now;                   /* the one that lies in, -1: a real one */
extern struct { unsigned reads, waits, errors; } drive_stats;
/* ---- dcvideo.c */
#define WHITE 0xFFFFFFFF
#define GREY  0xFFA0A8B8
#define GOLD  0xFFFFC040
int video_init(void);
void video_text(float x, float y, uint32_t argb, const char *t);
int video_text_width(const char *t);
void video_box(float x, float y, float w, float h, uint32_t argb);
void video_show(int again);             /* the last picture with the letters; again: nothing new came, before a dark ground */
extern int video_zoom, video_sharp;
extern struct video_stats { unsigned shown, us_wait, lines; } video_stats;
/* ---- dcsound.c */
int sound_init(void);
void sound_pause(int on);
void sound_frame(void);                 /* takes what Paula has made */
extern struct sound_stats { unsigned late, early; int lead; } sound_stats;
