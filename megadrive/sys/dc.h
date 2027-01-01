/* The parts for the Dreamcast. (c) 2026 Pascal Papara, GPL v2 or later */
#pragma once
#include "md.h"
/* dc_video.c */
extern u32 video_waited; extern struct Video { u32 shown, us, sets, slow; } video_stats;
extern int video_smooth, video_full, video_scan;
int video_init(void);
int video_ready(void);                           /* the chip takes a new picture */
void video_game(void);                           /* shows `picture` and what was written over it */
void video_again(void);                          /* the menu: letters and boxes before a plain ground */
int video_width(const char *t);
void video_text(int x, int y, u32 colour, const char *t);
void video_box(int x, int y, int w, int h, u32 colour);
/* dc_sound.c */
int sound_init(void);
void sound_frame(int count);                     /* what the picture has made: sound_buf, pcm_buf */
void sound_pause(int on);
extern struct SoundStats { int late, lead; } sound_stats;
/* dc_disc.c */
enum { DRIVE_WAIT, DRIVE_READY, DRIVE_OPEN, DRIVE_EMPTY, DRIVE_WRONG };
int drive_init(void);
int drive_insert(const char *toc);               /* a disc that lies in a file on this one, "/cd/D001.TOC" */
int drive_state(void);
void drive_quiet(int on);                        /* the menu is open: music waits */
extern struct DriveStats { unsigned reads, waits, errors; } drive_stats;
extern int cdisc_patient;
