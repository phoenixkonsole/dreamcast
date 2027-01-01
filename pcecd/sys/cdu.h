/* What bios.c needs of the CD unit. Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#ifndef CDU_H
#define CDU_H
#include "pce.h"
int cdu_seek(u32 to);                         /* lines the head needs to get there */
u32 cdu_track_start(int track);
void cdu_play(u32 from, u32 to, int mode);    /* mode as in the command D9: 0 silent, 1 again and again, 2 and 3 once */
void cdu_play_from(u32 from, int go);
void cdu_play_to(u32 to, int mode);
void cdu_resume_to(u32 to, int mode);
void cdu_pause(void);
int cdu_playing(void);
int cdu_subq(u8 *p);
int cdu_info(int kind, int track, u8 *p);
void cdu_fade(u8 v);
int adpcm_busy(void);
int adpcm_flags(void);                        /* 1 less than half is left, 2 at the end */
void adpcm_set(int cmd);
void adpcm_address(u16 a);
void adpcm_rate(int f);
void cdu_state_done(void);
void cdu_at(u32 lba);                         /* the head is here now */
void cdu_stop_all(void);
int cdu_quiet(void);                          /* answers an interrupt nobody waits for */
u32 adpcm_left(void);
void adpcm_feed(const u8 *p, int n);          /* more for a voice that plays from the disc */
#endif
