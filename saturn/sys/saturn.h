/* The Saturn emulator for the Dreamcast: what the parts share. */
#pragma once
#include "core.h"

/* saturn.c */
int saturn_init(int region, int sh2core);  /* 0 when a disc was started */
int saturn_restart(void);                  /* the same with another disc or from the beginning */
void saturn_frame(void);
void odd_start(void);                       /* odd addresses are no reason to stop, see odd.c */
int saturn_save(void **data, size_t *size);   /* size only when data is NULL */
int saturn_load(void *data, size_t size);
#define SATURN_PAGE 0x4000
extern u8 saturn_page[];                          /* a buffer for one */
size_t saturn_pack_pages(int (*page)(u32 n, void *p, int load));      /* a state in pages wherever they are */
int saturn_unpack_pages(int (*page)(u32 n, void *p, int load), size_t n);
size_t saturn_pack(void *to, size_t room);         /* the same packed: bytes, 0 when it does not fit */
int saturn_unpack(const void *from, size_t n);
extern int saturn_skip;                    /* 1: this picture is not drawn */
extern int saturn_clock, saturn_coarse, saturn_sound;
extern const char *saturn_error;
extern int saturn_saved;                   /* counts writes to the backup memory */
void yabsys_sound_reset(void);
extern struct SH2Interface_struct SH2Jit;
void SaturnError(const char *);

/* scsp.c */
extern u8 scsp_dirty[512];
void scsp_run(u32 samples_fp);
int SoundSaveState(STATE *f);
int SoundLoadState(STATE *f);
const u16 *scsp_voice(int n);

/* the platform: sound.c on the Dreamcast, nothing on the PC */
void voice_init(void);
void voice_exit(void);
void voice_key_on(int n, const u16 *slot);
void voice_key_off(int n);
void voice_stop(int n);
void voice_ended(int n);
void voice_reg(int n, int reg, const u16 *slot);
void voice_master(int vol);
void voice_frame(void);
