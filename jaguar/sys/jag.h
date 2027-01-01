/* The Atari Jaguar for the Dreamcast: what all parts share. (c) 2026 Pascal Papara, GPL v3 or later.
 *
 * All memory is kept as 16-bit words in the order of the machine it runs on (little endian): a word lies at its address, a byte at
 * address ^ 1, and a long has its halves exchanged. That suits the 68000 and 16-bit pixels, and costs the two RISC processors one swap.w. */
#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)

#define RAM_SIZE 0x200000
#define LINE_CYCLES 1690                 /* of the RISC processors in a line, 26.6 MHz; the 68000 has half */
extern u8 *jag_ram, *jag_rom;            /* 2 MB; what lies at 800000 */
extern u32 jag_rom_size;
extern u16 tom[0x2000];                  /* F00000..F03FFF by words: registers, palette, line buffer */
extern u16 jer[0x8000];                  /* F10000..F1FFFF by words */
extern int jag_pal, jag_booted;

typedef u32 __attribute__((may_alias)) a32; typedef u16 __attribute__((may_alias)) a16;
static inline u32 swap16(u32 v) { return v << 16 | v >> 16; }
static inline u32 mem32(const u8 *p, u32 a) { return swap16(*(const a32 *)(p + a)); }              /* a: a multiple of 4 */
static inline void put32(u8 *p, u32 a, u32 v) { *(a32 *)(p + a) = swap16(v); }
static inline u32 mem16(const u8 *p, u32 a) { return *(const a16 *)(p + a); }
static inline void put16(u8 *p, u32 a, u32 v) { *(a16 *)(p + a) = v; }

/* ---- the two RISC processors, risc.c */
typedef struct Risc {
	u32 r[64];                           /* bank 0, bank 1 */
	s32 left;                            /* cycles */
	u32 pc, fz, fn, fc;                  /* Z when fz is 0, N is bit 31 of fn, C is 0 or 1 */
	u32 bank;                            /* 0 or 32: where the registers in use start in r */
	u32 flags, ctrl;                     /* G_FLAGS without Z N C, G_CTRL */
	u32 mtxc, mtxa, remain, divc, hidata, mod;
	s64 acc;
	u8 *ram; u32 base, mask;
	int dsp, retire, recheck, slot, target, taken;   /* see risc_flags */
	int idle;                            /* waits for somebody: 1 until something may have changed */
	s32 spare;                           /* cycles left over when it stopped or began to wait */
	u32 ran;                             /* for the statistics */
	u32 under;                           /* the stack below this: in an interrupt routine, also when it allows others in between */
} Risc;
#define IN_IRQ(p) ((p)->r[31] < (p)->under)
extern Risc gpu, dsp;
void risc_run(Risc *p, int cycles);      /* the recompiler or the interpreter */
void risc_interpret(Risc *p);            /* until left is used up or it stops */
void risc_step(Risc *p);
void risc_irq(Risc *p, int line);
void risc_irqs(Risc *p);                 /* looks for interrupts to take */
u32 risc_reg_read(Risc *p, u32 a);
void risc_reg_write(Risc *p, u32 a, u32 v, int self);
void risc_flags(Risc *p, u32 v, int self);
void risc_retire(Risc *p);
void risc_code_changed(Risc *p, u32 a, u32 n);     /* local memory was written from outside, n bytes */
u32 risc_divide(u32 a, u32 b, int offset, u32 *remain);
typedef struct { u32 pc, bank, needs, r[32], f[3], mod, run; s32 left, cost; int sure, flags, n, known; u32 r0[32], f0[3], mod0; struct { u32 a, v, v0; int stored; } look[16]; } Wait;      /* a loop that waits */
int risc_circles(Risc *p, Wait *w); int risc_still(Risc *p, Wait *w, u32 run);
int risc_waits(Risc *p, u32 from, u32 to);         /* a loop that only looks at memory */
enum { IMASK = 8, REGPAGE = 0x4000 };
#define RUNS(p) ((p)->ctrl & 1)

/* ---- the bus, bus.c. who: 0 the 68000, 1 the GPU, 2 the DSP, 3 the blitter */
enum { CPU68, GPU, DSP, BLIT };
u32 bus_r8(u32 a, int who); u32 bus_r16(u32 a, int who); u32 bus_r32(u32 a, int who);
void bus_w8(u32 a, u32 v, int who); void bus_w16(u32 a, u32 v, int who); void bus_w32(u32 a, u32 v, int who);
void bus_reset(void);
void tom_irq(int bit);                   /* 0 picture, 1 GPU, 2 object processor, 3 timer, 4 JERRY */
void jerry_irq(int bit);                 /* 0 outside, 1 DSP, 2 and 3 timers, 5 sound */
u32 now(void);                           /* cycles since the line began, for whoever runs now */
extern u32 jag_pad[2];                   /* the buttons, bit n: see PAD_ */
enum { PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_7, PAD_4, PAD_1, PAD_STAR, PAD_8, PAD_5, PAD_2, PAD_0, PAD_9, PAD_6, PAD_3, PAD_HASH, PAD_A, PAD_B, PAD_C, PAD_OPTION, PAD_PAUSE };
extern u16 eeprom[64]; extern int eeprom_changed;
extern int jag_vc, jag_line, jag_vc_read; extern u32 jag_lines;             /* half line and line */
extern u32 i2s_period;                   /* cycles between two samples, 0: silent */
extern u32 timer_period[3];              /* JERRY 1, 2, TOM */
extern s64 timer_left[3];

/* ---- blitter.c */
void blit(u32 cmd);
u32 tom_beam(void); u32 tom_blitter(void); u32 jerry_clock(void);
extern u32 blreg[0x28];                  /* F02200.., as numbers */
extern u32 blit_cost;                    /* cycles the last one takes */
extern struct BlitStats { u32 blits, pixels, slow; } blit_stats;

/* ---- op.c */
void op_reset(void);
void op_line(int vc);                    /* draws line vc / 2 into screen */
u32 op_line_read(u32 n); void op_line_write(u32 n, u32 v, int side);
void op_palette(u32 n);                  /* colour n has changed */
void op_release(void);                   /* the GPU lets the object processor go on */
#define SCREEN_W 720
#define SCREEN_H 256
extern u16 *screen;                      /* 5:6:5, SCREEN_W words a line */
extern int screen_w, screen_h, screen_skip;       /* skip 1: nobody will look at this picture */
extern u16 cry565[0x10000];

/* ---- machine.c */
int jag_init(void);                      /* memory */
int jag_load(u8 *file, u32 size, const char *name);
	/* a module or a program: 0 when it can start. The buffer has room for 8 KB more and stays with the machine when jag_rom points into it */
void jag_reset(void); void jag_no_module(void);
void jag_frame(void);
void jag_sync(int who);                  /* the 68000 or the GPU has started or asked somebody: end its slice */
void jag_tell(int who);
void jag_sound_starts(void), jag_dsp_starts(void);
void jag_meet(int who);                  /* the 68000 looks at the memory of the GPU or DSP */
extern u32 jag_frames;
#define SOUND_RING 8192
extern s16 sound_ring[SOUND_RING * 2]; extern volatile u32 sound_w; /* pairs, always counting up */
extern u32 run_address;
void cpu_reset(u32 pc, u32 sp); int cpu_run(int cycles); void cpu_irq(int level); void cpu_break(void); int cpu_left(void); int cpu_stopped(void); int cpu_running(void); void cpu_irq_off(void);
extern int cpu_waited;
u32 cpu_get(int n); void cpu_set(int n, u32 v);   /* 0..7 D, 8..15 A, 16 PC */
void cpu_code_changed(u32 a, u32 n); void op_list_changed(void); void risc_far_changed(u32 a, u32 e); extern u8 cpu_code[];

/* ---- state.c: each part names what belongs to its state; after(load) puts right what follows from it */
extern u8 *state_file; extern u32 state_file_size;
u32 state_save(u8 *to, u32 room, u32 game); int state_load(const u8 *from, u32 n, u32 game);
void state_io(void *p, u32 n);
#define KEEP(x) state_io(&(x), sizeof (x))
void machine_state(int load); void bus_state(int load); void blit_state(int load); void op_state(int load); void cd_state(int load); void cpu_state(int load);

/* ---- cd.c */
extern int cd_inside;                    /* a CD is in the drive */
int cd_boot(void);                       /* 0: started */
int cd_call(u32 pc);                     /* the 68000 stands at pc, 1: this was a call of the BIOS and is done */
void cd_line(void);
u32 cd_read(u32 a); void cd_write(u32 a, u32 v);  /* BUTCH, DFFF00.., 16 bits */
void cd_tick(void); void cd_sample(s16 *l, s16 *r);          /* what comes from the CD to the DSP */
void cd_changed(void);                   /* another disc is in the drive, or none */
/* the platform */
typedef struct { u8 number, session; u16 pad; u32 lba, sectors, at; } CdTrack;     /* at: where the first sector lies in the file, counted in sectors */
typedef struct { char id[4]; u32 tracks, leadout, zero; CdTrack track[99]; } CdIndex;       /* the head of a .JCD file, 2048 bytes; then the sectors */
extern CdIndex cd_index;
int cd_sector(u32 lba, u8 *to);          /* 2352 bytes: 1, 0 not here yet, -1 there is none */
void cd_ahead(u32 lba);                  /* this will be wanted soon */
