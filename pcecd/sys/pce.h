/* The machine: PC Engine with CD-ROM2, Super System Card, Arcade Card, SuperGrafx and HuCards.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#ifndef PCE_H
#define PCE_H
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;

#define CLOCK 7159090                         /* of the HuC6280, high speed */
#define LINE 455                              /* clocks of a picture line */
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

/* ---- processor and memory */
enum { IRQ2 = 1, IRQ1 = 2, IRQT = 4 };        /* as in the registers 1402 and 1403 */
typedef struct {
	/* 8 K pages as the processor sees them, minus their address; NULL: something happens on access */
	u8 *rd[8], *wr[8];
	u8 mpr[8];
	u8 a, x, y, s, p; u16 pc;                  /* p: N V T B D I Z C */
	u8 recut; u8 slow;                         /* 2 at low speed: a clock counts four */
	u8 irq, mask;
	s32 left, owed;                            /* clocks until the next event; owed: taken away to look at interrupts at once */
	u8 timer_on, timer_load; s32 timer;        /* timer: clocks until it is through */
	u32 line_at; s32 run, part;                /* see cpu_now() */
} Cpu;
extern Cpu cpu;
void cpu_reset(void);
void cpu_run(s32 clocks);                      /* exactly on average */
void cpu_map(int page, int bank);
void cpu_remap(void);
void pce_bram(int open), bram_new(void);
u8 slow_read(u32 a);
void slow_write(u32 a, u8 v);
static inline u8 rd8(u32 a) { a &= 0xFFFF; const u8 *p = cpu.rd[a >> 13]; return likely(p != NULL) ? p[a] : slow_read(a); }
static inline void wr8(u32 a, u8 v) { a &= 0xFFFF; u8 *p = cpu.wr[a >> 13]; if (likely(p != NULL)) p[a] = v; else slow_write(a, v); }
static inline void cpu_look(void) { cpu.owed += cpu.left; cpu.left = 0; }      /* interrupts may have changed */
static inline void irq_set(int n) { cpu.irq |= n; cpu_look(); }
static inline void irq_clear(int n) { cpu.irq &= ~n; }
u32 cpu_now(void);                             /* clocks since the start of the picture */

/* ---- cards and discs */
typedef struct {
	u8 *bank_r[256], *bank_w[256];
	u8 ram[0x8000];                            /* 8 K, 32 K with the SuperGrafx */
	u8 cdram[0x40000];                         /* banks 68 to 87 */
	u8 bram[0x800]; u8 bram_open, bram_dirty;
	u8 *rom; u32 rom_size; u8 mapper, latch;   /* mapper 1: Street Fighter II */
	u8 cd, sgx;
	u8 joy[5], joy_wide[5];                    /* held: Left Down Right Up Run Select II I; wide: buttons VI to III */
	u8 pads, six;                              /* six: which pads have six buttons */
	u8 pad_at, pad_sel, pad_page;
	u32 frame;
} Pce;
extern Pce pce;
enum { P_I = 1, P_II = 2, P_SELECT = 4, P_RUN = 8, P_UP = 16, P_RIGHT = 32, P_DOWN = 64, P_LEFT = 128 };
int pce_card(u8 *rom, u32 size, int sgx);      /* a HuCard; the memory stays with the caller */
int pce_disc(void);                            /* the disc that is in the drive, see disc.h */
void pce_reset(void);
void pce_frame(int draw);                      /* one picture; draw 0: only what the program can notice */
void pce_state(void (*io)(void *p, u32 n));    /* all that makes a saved state */
void pce_state_done(void);                     /* after loading one */

/* ---- picture */
typedef struct {
	u16 vram[0x8000], sat[256], reg[20];
	u8 sel, status, burst; u16 rbuf, wlatch; u8 rlow;
	int count, rcr, yoff, sat_wait, sat_pending, dma, dma_hi;
	u8 lists_old;
} Vdc;
extern Vdc vdc[2];
typedef struct { u16 color[512], out[512], bg[256]; u8 ctl; u16 at; u8 prio[2]; u16 win[2]; u8 st; } Vce;
extern Vce vce;
void video_reset(void);
u8 vdc_read(int n, int a);
void vdc_write(int n, int a, u8 v);
u8 vce_read(int a);
void vce_write(int a, u8 v);
void video_cells(void);                        /* after writing to vram[] itself */
void video_colors(void);                       /* all of out[] again */
void video_frame(int draw);
void video_state(void);
/* the picture: a line of 565 for each of the 242 lines, and how wide that line is and where it starts in units of 1/12 of ... see video.c */
#define LINES 242
#define PITCH 1024
typedef struct { u16 width; s16 left; u8 clock, used; } LineInfo;
extern LineInfo line_info[LINES];
extern u16 *picture;                           /* PITCH texels a line, given by the platform */
#ifdef DREAMCAST
void line_out(int row, int width);             /* picture is one line, which is ready now */
#endif
extern int vdc_wait;

/* ---- sound */
void psg_reset(void);
void psg_write(int a, u8 v);
void sound_frame_start(void);
int sound_frame_end(s16 *out, int max);        /* pairs of samples at RATE, returns their number */
#define RATE 44100
int sound_position(void);
extern s32 mix[][2];

/* ---- CD unit */
void cdu_reset(void);
u8 cdu_read(int a);
void cdu_write(int a, u8 v);
void cdu_line(void);                           /* once a line */
void adpcm_mix(s32 (*to)[2], int from, int n);
u8 arcade_read(int a); void arcade_write(int a, u8 v);
u8 arcade_port_read(int n); void arcade_port_write(int n, u8 v);
extern u8 *arcade_ram;                         /* 2 M, or NULL */
extern u8 adpcm_ram[0x10000];
extern int cdu_fast;                           /* loading: 1 as the original, more: so many times faster */

/* ---- the System Card, written anew */
void bios_make(void);                          /* its memory */
void bios_reset(void);
void bios_line(void); const char *bios_name(int n);
void bios_sample(int at, int n, int rate, int loop);
void bios_note(const char *name, int ax, int bx, int cx, int dx, int a, int x, int y, int from);     /* by the platform, with bios_trace */
extern int bios_dead;                          /* 1: no data on this disc, 2: it is none for the PC Engine */
int bios_call(int n);                          /* 0: not finished, comes back */
extern u8 bios_rom[0x2000];
void psgbios_make(void); void psgbios_reset(void); void psgbios_call(void); void psgbios_tick(void);
extern int bios_trace; extern u32 bios_seen[8];
extern void (*st_io)(void *p, u32 n);
#define ST(x) st_io(&(x), sizeof(x))
#endif
