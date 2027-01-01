/* The Mega Drive with its two additions, what the parts share. (c) 2026 Pascal Papara, GPL v2 or later */
#pragma once
#include "types.h"
#include "m68k.h"
#include "z80.h"

/* ---- the picture: 8 bits for each pixel, 0..63 colours, in lines with sh 64.. darker, 128.. brighter; in others bits 6 and 7 mean nothing. The colours may change on the way
 * down, so each line names its set. For the 32X there is a second picture, see mars.h. */
#define SETS 64
typedef struct {
	u8 pix[240][320 + 32];              /* starts at 16 */
	u8 set[240], wide[240], sh[240];    /* wide: 320 instead of 256 pixels */
	u16 colour[SETS][64];               /* as in the colour RAM */
	int sets, lines, drawn, overlay;    /* overlay: colour 0 is transparent, the 32X lies behind it */
	u32 stamp[240];                       /* the same number again: the line is still the same */
} Picture;
extern Picture picture;

/* ---- vdp.c */
typedef struct {
	u16 vram[0x8000], cram[64], vsram[64];
	u8 reg[32];
	u16 status, addr; u8 code, pending, hint_pending, vint_pending, fill, dma_busy;
	int hcount, line, lines, total, odd; s32 busy_until;
	u32 change;                         /* counts writes to the colours */
	int vs_new, vs_flat;                /* the vertical scroll has changed; 1: the same everywhere, 2: in each plane, 0: not */
	int sat_new;                        /* it has changed */
	u16 sat[4 * 80];                    /* the part of the sprite table the chip keeps: Y, size and link */
} Vdp;
extern Vdp vdp;
void vdp_reset(void);
u32 vdp_read(u32 a);                    /* words */
void vdp_write(u32 a, u32 v);
void vdp_words(u32 src, int len);           /* like as many writes to the data port */
void vdp_begin(void);                   /* a new picture */
void vdp_render(int line);
void vdp_irq(void);                     /* tells the 68000 what is pending */
s32 vdp_ack(s32 level);
u16 vdp_dma_word(u32 a);                /* from the machine: a word for a transfer */

/* ---- fm.c, psg.c. Both write into buffers of the length of a picture. */
#define FM_CLOCK 7670453
#define SOUND_MOST 1200
extern int sound_step;                  /* 1: 53267 Hz, 2: half of it */
extern s16 sound_buf[SOUND_MOST * 2];   /* stereo */
void fm_reset(void); void fm_write(int port, u32 v); u32 fm_read(void); int fm_quiet(void);
void fm_run(int upto);                  /* until this sample of the picture */
void psg_reset(void); void psg_write(u32 v); void psg_run(int upto);
int sound_begin(int count); int sound_end(void);      /* returns the samples in sound_buf */
int sound_now(void);                    /* the sample of this moment, from md.c */

/* ---- md.c */
enum { PAD_UP = 1, PAD_DOWN = 2, PAD_LEFT = 4, PAD_RIGHT = 8, PAD_B = 16, PAD_C = 32, PAD_A = 64, PAD_START = 128, PAD_Z = 256, PAD_Y = 512, PAD_X = 1024, PAD_MODE = 2048 };
enum { MD_CART = 0, MD_CD = 1, MD_32X = 2 };
/* md_memory: all that programs can be changed in, work RAM, then program RAM and word RAM of the Mega CD */
#define md_ram md_memory
#define md_prg (md_memory + 0x10000)
#define md_word (md_memory + 0x90000)
extern struct Md {
	u8 *rom; u32 rom_size;                /* words in the order of the host */
	int kind;                             /* bits MD_CD, MD_32X */
	int pal, overseas, six;               /* console */
	int skip;                             /* 1: this picture is not drawn */
	u32 pad[2];
	u8 *sram; u32 sram_start, sram_end; int sram_on, sram_dirty, eeprom;
	int frame, line, line_start;          /* line_start: cycles of the 68000 before this line */
	int z80_bus, z80_reset, z80_at; u32 z80_bank;
	int cycles;                           /* of the 68000 for each line */
} md;
int md_start(u8 *rom, u32 size, int kind);   /* 0: fine */
void md_reset(void);
void md_frame(void);
int md_now(void);                         /* cycles of the 68000 since the picture began */
const char *md_title(void);
void md_sync_z80(void);
static inline u32 rom32(const u8 *p, u32 a) { return *(u16 *)(p + a) << 16 | *(u16 *)(p + a + 2); }

/* Mega CD, cd.c */
int cd_init(void); void cd_reset(void); void cd_line(int cycles);
u32 cd_main_read(u32 a); void cd_main_write(u32 a, u32 v, int size);
/* 32X, mars.c */
int mars_init(void); void mars_vectors(void); void mars_reset(void); void mars_line(int line); void mars_vblank(int on);
int mars_late(void);                      /* the 68000 is still in the interrupt of the picture, because it waits for an SH-2 that is too slow: no new one then */
u32 mars_main_read(u32 a, int size); int mars_main_write(u32 a, u32 v, int size);
