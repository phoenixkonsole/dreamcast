/* A Neo Geo CD and AES without the system ROM of the original: the parts that are the same on the Dreamcast and the PC.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#ifndef NEO_H
#define NEO_H
#include <malloc.h>
#include "core.h"
enum { LINES = 264, LINE_CYCLES = 768, TOP = 16, BOTTOM = 240, WIDTH = 320, HEIGHT = 224 };     /* of 264 lines, 16 to 239 are shown */
enum { UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, BTN_A = 16, BTN_B = 32, BTN_C = 64, BTN_D = 128 };
enum { START1 = 1, SELECT1 = 2, START2 = 4, SELECT2 = 8 };
enum { RAM_SIZE = 0x200000, RAM_AT = 0x100000 };                     /* where the RAM of the cartridge console begins */

extern struct Neo {
	int cd, mvs, country;                       /* disc or cartridge; 1: as in the arcade; 0 Japan, 1 USA, 2 Europe */
	/* the 68000: words in the order of the host. Cartridge: 1 MB of the program, then RAM; disc: all RAM */
	u8 *ram; u8 *prog; u32 prog_size, bank;     /* the program beyond 1 MB, what of it is at 0x200000 */
	/* graphics of the text layer, sound program (disc: RAM of the Z80) */
	u8 *fix, *board; u32 fix_size; int fix_kind; u8 *z80; u32 z80_size;
	const u8 *pcm[2]; u32 pcm_size[2];         /* ADPCM-A and ADPCM-B; the disc has one of 1 MB for both */
	u32 tiles;                                  /* sprite tiles, a power of two */
	u16 vram[0x8800], pal[2][4096];
	int palbank, shadow, use_board;             /* use_board: the letters of the system ROM */
	u16 at, mod; u8 aa_speed, aa_off, aa_timer, aa; /* automatic animation */
	int line; u8 timer_on; s32 timer; u32 timer_set;
	u8 no_sprites, no_fix, dark;                /* switches of the CD console */
	u8 pad[2], start;                           /* what is pressed, bits are 1 */
	u8 sound_code, sound_reply, nmi_on, nmi, z80_stop;
	int irq;                                    /* waiting: 4 picture, 2 timer */
	u8 area, spr_bank, pcm_bank;                /* the window at 0xE00000 */
	struct { u32 a, b, len; u16 val, mode; } dma;
	int raster; int sprites_y, fix_y;           /* drawn up to here */
	u32 frame; int skip;                        /* skip: do not draw this one */
	int ngh; char title[48];
	u8 card[8192]; int card_dirty;
	u8 *sram;                                   /* only the arcade has it */
} neo;
extern struct NeoStats { u32 vram, pal, bands, z80, hle; } neo_stats;

/* mem.c */
extern u16 pal_version[2][256];                    /* counted up when one of these 16 colours changes */
int neo_init(void); void neo_reset(void); void neo_frame(void);
u32 rd8(u32 a), rd16(u32 a), rd32(u32 a); void wr8(u32 a, u32 v), wr16(u32 a, u32 v), wr32(u32 a, u32 v);
void neo_program(int bank); void neo_fetch(void);
void lspc_catch_up(int upto_sprites, int upto_fix);
u32 neo_dma(void);
/* bios.c */
void bios_init(void); void bios_call(int n); void bios_poke(void);
extern u16 bios_rom[0x8000];                        /* 64 KB at 0xC00000 */
/* cd.c */
int cd_start(void);                                /* 0, or what is wrong */
int cd_load(u32 list); void cd_upload(void); int cd_copy(int kind, int bank, u32 to, const u8 *from, u32 bytes);
void cd_command(int cmd, int track);
enum { PRG, FIX, SPR, Z80, PCM, PAT };
/* cart.c */
typedef struct { u32 at[8], size[8], sizes; } NeoFile;   /* the parts of a .neo file: P S M V1 V2 C */
int neo_header(const u8 *h, NeoFile *f);
/* z80.c */
void z80_reset(void); int z80_run(int cycles); void z80_banks(void);
/* ym2610.c */
void ym_reset(void); void ym_write(int port, int v); int ym_read(int port);
void ym_line(int cycles);                          /* the timers, in cycles of the Z80 */
extern int ym_irq;
const u8 *pcm_part(int which, u32 at);             /* 32 KB of the samples from at on, which is a multiple of it; NULL: the disc is still turning */
int ym_samples(s16 *left, s16 *right, int n);      /* 55555 a second */
void sound_catch_up(void);
/* 68000 */
int cpu_run(int cycles); void cpu_irq(int level); void cpu_reset(u32 sp, u32 pc);

/* ---- what a platform has to do */
void gfx_spr_write(u32 at, const u8 *from, u32 bytes);   /* as on the disc */
void gfx_spr_read(u32 at, u8 *to, u32 bytes);
void gfx_fix_changed(u32 at, u32 bytes);
int neo_arcade_only(void);
void gfx_begin(void);
extern u8 gfx_touched[512];                         /* columns of sprites that have got other tiles or another height */
int gfx_keep_sprite(int i, int line);                 /* this sprite changes at a line: 1 if that is kept and drawn at the end */
int gfx_keep_colours(int n, int line);               /* the same for a table of colours */
void gfx_sprites(int y0, int y1);                  /* draw with what is in neo now; lines from 0 to 263 */
void gfx_fix(int y0, int y1);
void gfx_end(void);
void sound_out(int left_until_end);                /* the sound up to now is due */
int disc_read(u32 sector, void *to, u32 n);        /* of the data track: 0 is right */
void cdda_play(int track, int loop); void cdda_pause(void); void cdda_resume(void);
void neo_say(const char *fmt, ...);
#endif
