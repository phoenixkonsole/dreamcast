/* The Saturn emulator for the Dreamcast: what the parts share. */
#pragma once
#include "core.h"

/* saturn.c */
int saturn_init(int region, int sh2core);  /* 0 when a disc was started */
void saturn_frame(void);
int saturn_save(void **data, size_t *size);   /* size only when data is NULL */
int saturn_load(void *data, size_t size);
extern int saturn_skip;                    /* 1: this picture is not drawn */
extern const char *saturn_error;
extern int saturn_saved;                   /* counts writes to the backup memory */
void yabsys_sound_reset(void);
void SaturnError(const char *);

/* scsp.c */
extern u8 scsp_dirty[512];
void scsp_run(u32 samples_fp);
int SoundSaveState(STATE *f);
int SoundLoadState(STATE *f);
const u16 *scsp_voice(int n);

/* the platform: sound.c on the Dreamcast, nothing on the PC */
void snd_init(void);
void snd_exit(void);
void snd_key_on(int n, const u16 *slot);
void snd_key_off(int n);
void snd_stop(int n);
void snd_ended(int n);
void snd_reg(int n, int reg, const u16 *slot);
void snd_master(int vol);
void snd_frame(void);
