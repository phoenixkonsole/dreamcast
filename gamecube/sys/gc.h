/* The machine: a GameCube. (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef GC_H
#define GC_H
#include <stdint.h>
#include <stddef.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;

/* ---- the processor. The recompiler knows these places, see jit.h */
typedef union { double d; float s; u32 w[2]; } Fpr;       /* w[0] is the lower half of d */
typedef struct {
	u32 r[32];                                      /* 0 */
	Fpr f[32];                                      /* 128 */
	float p1[32];                                   /* 384: the second value */
	u8 cr[8];                                       /* 512: a field each: less 8, greater 4, equal 2, overflow 1 */
	u32 lr, ctr, ca, xer;                           /* 520: the carry has its own place, 0 or 1; xer has the rest */
	u32 single, pair;                               /* 536: bits for the registers of the FPU: holds a float; has a second value of its own */
	u32 msr, wait;                                  /* 544: wait: an interrupt would like to be served */
	u32 pc, npc;                                    /* 552 */
	s32 left;                                       /* 560: instructions until the next event */
	u32 fpscr, reserve, hold[5];                    /* 564 */
	u32 srr0, srr1, sprg[4], dar, dsisr, dec_set;
	u32 hid[3], l2cr, gqr[8], dma[2], wpar;
	u32 sr[16], bat[16];
	u64 dec_at, tb_off;
} Cpu;
extern Cpu cpu;
#define MSR_EE 0x8000
#define MSR_FP 0x2000
#define MSR_DR 0x10
enum { LT = 8, GT = 4, EQ = 2, SO = 1 };
void cpu_reset(u32 pc);
void cpu_run(void);                                 /* until cpu.left is used up */
void cpu_step(u32 op);                              /* one instruction at cpu.pc; cpu.npc says what follows */
void cpu_exception(int vector, u32 back);
void cpu_soon(void);                                /* something has happened: look before going on */
void cpu_check(void);                               /* does an interrupt wait, and may it? */
void cpu_forget(u32 a, u32 n);                      /* this memory has something new: translations of it are void */
u32 cpu_mfspr(int n); void cpu_mtspr(int n, u32 v);
extern int cpu_cost;                                /* cycles for an instruction: a slow machine is a GameCube with a slow processor */
extern u32 cpu_gqr_used;                            /* translations depend on these */
static inline double fget(int n) { return cpu.single >> n & 1 ? (double)cpu.f[n].s : cpu.f[n].d; }
static inline void fset(int n, double v) { cpu.f[n].d = v; cpu.single &= ~(1u << n); }
static inline void fsets(int n, float v) { cpu.f[n].s = v; cpu.single |= 1u << n; cpu.pair &= ~(1u << n); }
static inline float fget1(int n) { return cpu.pair >> n & 1 ? cpu.p1[n] : (float)fget(n); }

/* ---- memory. Words are in the order of this machine, bytes and halves are turned within the word.
 * ram is where 0x80000000 lies. On the Dreamcast only what is used has memory behind it, see main.c */
#define RAM_SIZE (24u << 20)
#define ARAM_SIZE (16u << 20)
extern u8 *ram, lcache[16384 + 8];
#define RAM8(a) ram[(a) ^ 3]
#define RAM16(a) (*(u16 *)(ram + ((a) ^ 2)))
#define RAM32(a) (*(u32 *)(ram + (a)))
#define PHYS(a) ((a) & 0x3FFFFFFF)
u32 mem_read(u32 a, int size);                      /* 1, 2, 4 bytes, at any address */
void mem_write(u32 a, u32 v, int size);
void mem_in(u32 to, const void *from, u32 n);       /* bytes in their natural order */
void mem_out(void *to, u32 from, u32 n);
void mem_fill(u32 to, u32 n);                       /* zeros */
int ram_there(u32 a);                               /* is there anything but zeros? */
void mem_fifo(u32 v, int size);

/* ---- time and events */
#define CLOCK 486000000u
extern u64 now;                                     /* cycles when cpu.left was set */
extern s32 slice;                                   /* cpu.left, when it was set */
#define NOW() (now + (u64)((u32)(slice - cpu.left)) * (u32)cpu_cost)
enum { EV_LINE, EV_DEC, EV_AUDIO, EV_DSP, EV_DISC, EV_SI, EV_EXI, EV_PE, EVENTS };
void ev_set(int e, u64 at); void ev_off(int e);
void gc_run_frame(void);                            /* until the next picture */
int gc_load(int (*get)(u32 at, void *to, u32 n));   /* a program from a file; 0: fine */
void gc_start(void);
int gc_boot_disc(void);                             /* from disc_read */
extern int (*disc_read)(u32 at, void *to, u32 n);   /* of the disc image */
extern u32 disc_size;
u32 tb_now(void); u64 by12(u64 t);
extern u32 gc_idles; void gc_idle(void);                                 /* the program waits: on to the next event */

/* ---- devices */
enum { PI_ERROR = 1, PI_RSW = 2, PI_DI = 4, PI_SI = 8, PI_EXI = 16, PI_AI = 32, PI_DSP = 64, PI_MEM = 128, PI_VI = 256, PI_TOKEN = 512, PI_FINISH = 1024, PI_CP = 2048 };
void pi_raise(u32 b); void pi_drop(u32 b);
extern struct Pi { u32 cause, mask, fifo_base, fifo_end, fifo_at; } pi;
u32 io_read(u32 a, int size); void io_write(u32 a, u32 v, int size);
struct Pad { u16 buttons; s8 x, y, cx, cy; u8 l, r, there; }; extern struct Pad pad[4];
enum { PAD_LEFT = 1, PAD_RIGHT = 2, PAD_DOWN = 4, PAD_UP = 8, PAD_Z = 16, PAD_R = 32, PAD_L = 64, PAD_A = 256, PAD_B = 512, PAD_X = 1024, PAD_Y = 2048, PAD_START = 4096 };
extern struct Vi { u32 frames; u32 xfb, xfb2; int pal, lines, width, stride, interlaced, black; } vi;
extern u8 sram[64]; extern int sram_dirty;
extern u8 *card[2]; extern u32 card_size[2]; extern int card_dirty[2];        /* memory cards, if there are any */
u8 font_rom(u32 at); const u8 *font_glyph(int c);     /* 12x24 points, a bit each, or 0 */
extern u32 sd_blocks; extern int sd_slots; extern int (*sd_read)(u32 block, u8 *to), (*sd_write)(u32 block, const u8 *from); void sd_select(void); u8 sd_byte(int write, u8 v);
extern u32 gc_time;                                 /* seconds since 2000 */
void gc_text(const char *t, int n);                 /* what the program writes for a developer */
struct Stats { u32 tris, batches, textures, texels, flush, fifo, plans; }; extern struct Stats stats;

/* ---- the signal processor and its memory */
extern int (*aram_io)(u32 at, u32 mem, u32 n, int to_ram);
void dsp_reset(void); void dsp_goes(void); void dsp_mail(u32 v); u32 dsp_mail_from(int take); int dsp_mail_waits(void); void dsp_poke(void); int dsp_event(void);
void audio_out(u32 mem, u32 bytes, u32 rate);       /* by the platform: 16 bits, right then left */
/* sounds that are complete in memory are played by the sound chip itself. kind: 1 16 bits, 2 the other order or no sign. -1: no room, it is mixed */
int voice_start(u32 at, u32 size, int kind, int loop, u32 hz, int left, int right); void voice_change(int v, u32 hz, int left, int right); void voice_stop(int v); void voice_on(int v);
typedef struct { u8 on, format; u32 at, end, loop; u32 rate; u16 left, right; } Voice;
#endif
