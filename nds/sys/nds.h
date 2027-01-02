/* The Nintendo DS: what the parts of the emulator know of each other. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef NDS_H
#define NDS_H
#include <stdint.h>
#include <stddef.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;

/* ---- the two processors. The first 128 bytes are known to jit.h */
typedef struct Cpu {
	u32 r[16];                          /* r[15]: the instruction that comes next */
	u32 fn, fz, fc, fv;                 /* flags: N is bit 31 of fn, Z is fz == 0, C and V are 0 or 1 */
	u32 thumb; s32 left;                /* cycles left of this slice */
	u32 bias;                           /* where its memory is for translated programs */
	u32 fault;                          /* the jit's */
	u32 q, mode, irq_off, halted;       /* halted: 1 until an interrupt, 2 for ever */
	s32 budget; u32 nine;               /* cycles this slice had; 1: the ARM946, 0: the ARM7 */
	u32 copy_at;                        /* the jit's: where a loop began to write */
	void *places;                       /* the jit's: its table of jumps */
	u32 ime, ie, iff, waiting;          /* waiting: within IntrWait */
	u32 r13[6], r14[6], spsr[6], fiq[2][5];
	u32 control, dtcm_reg, itcm_reg, dtcm, dtcm_size, itcm_size;
	u32 ops;
} Cpu;
extern Cpu arm9, arm7; extern int watching, watch_bad;
#define USED(c) ((c)->budget - (c)->left)           /* cycles of this slice that are gone */
#define PSR_T 0x20
u32 cpsr_get(Cpu *c); void cpsr_set(Cpu *c, u32 v, u32 mask); void mode_set(Cpu *c, u32 mode);
void cpu_irq(Cpu *c);                       /* takes the interrupt */
void cpu_back(Cpu *c);                      /* out of it: the CPSR from before */
void cpu_end_slice(Cpu *c);
u32 thumb_to_arm(u32 op);                   /* the same as an instruction of 32 bits. Those without a twin: */
enum { T_BCC = 0xF0, T_B = 0xF1, T_BL1 = 0xF2, T_BL2 = 0xF3, T_BLX = 0xF4 /* both halves of bl at once, bit 23: blx */ };
void arm_step(Cpu *c);                      /* one instruction in C */
extern int c_ran; int irq_quiet(Cpu *c); void quiet_reset(void); void quiet_touch(Cpu *c, u32 a, int write, u32 v, int size); int cpu_cond(Cpu *c, u32 k);                     /* an interrupt at the end of a line for one who rests */
void arm_many(Cpu *c, u32 op, u32 pc);
void arm_one(Cpu *c, u32 op, u32 pc);       /* this one; r[15] is where it goes on */
int arm_cost(u32 op);
void cpu_run(Cpu *c);                       /* until nothing is left */
void swi(Cpu *c, int n);
void icache_void(void);                     /* the program says that there is new code */
void code_written(Cpu *c, u32 at, u32 n);   /* by DMA and the like */

/* ---- memory */
#define MAIN_SIZE (4u << 20)
extern u8 *main_ram, *itcm, *dtcm, *wram, *wram7;   /* 4 MB, 32 KB, 16 KB, 32 KB, 64 KB */
extern u8 vram[], palette[2048], oam[2048]; extern u8 bios9[256], bios7[256];
#define VRAM_SIZE (656u << 10)
extern u32 vram_time, vram_gen[];           /* for each KB when it was written last, in pictures */
extern u32 palette_gen, oam_gen;
extern u8 io9[0x1100], io7[0x600];
extern u32 wram_mask9, wram_mask7; extern u8 *wram_at9, *wram_at7;
u32 mem_read(Cpu *c, u32 a, int size);      /* 0, 1, 2: 8, 16, 32 bits */
void mem_write(Cpu *c, u32 a, u32 v, int size);
u8 *mem_at(Cpu *c, u32 a, u32 *room, int write);    /* plain memory from here on, room bytes; NULL: none, or not for this */
static inline u32 rd32(Cpu *c, u32 a) { return mem_read(c, a & ~3u, 2); }
static inline u32 rd16(Cpu *c, u32 a) { return mem_read(c, a & ~1u, 1); }
static inline u32 rd8(Cpu *c, u32 a) { return mem_read(c, a, 0); }
static inline void wr32(Cpu *c, u32 a, u32 v) { mem_write(c, a & ~3u, v, 2); }
static inline void wr16(Cpu *c, u32 a, u32 v) { mem_write(c, a & ~1u, v, 1); }
static inline void wr8(Cpu *c, u32 a, u32 v) { mem_write(c, a, v, 0); }
#define R16(p) (*(u16 *)(p))
#define R32(p) (*(u32 *)(p))
#define IO9(a) R16(io9 + (a))
#define IO9L(a) R32(io9 + (a))
void mem_init(void); void mem_reset(void); void tcm_set(void);
void map_changed(void);                     /* by the platform or the jit: TCM or WRAM are somewhere else */
/* what banks of video memory are where, in pieces of 16 KB: number of the piece in vram, or -1 */
extern s8 v_bg[2][32], v_obj[2][16], v_tex[32], v_texpal[8], v_bgx[2][2], v_objx[2], v_arm7[16];
extern u8 v_cnt[9];

/* ---- interrupts */
enum { I_VBLANK, I_HBLANK, I_VCOUNT, I_TIMER, I_RTC = 7, I_DMA, I_KEYS = 12, I_GBA, I_IPC = 16, I_SENT, I_RECV, I_CARD, I_CARDIRQ, I_GX, I_LID, I_SPI, I_WIFI };
void irq(Cpu *c, int n);
void irq_check(Cpu *c);

/* ---- time: in cycles of 33.5 MHz, as the ARM7 has them */
#define LINE_CYCLES 2130
#define LINES 263
extern u64 now_base; extern int line; extern u32 frame_no;
u64 now(Cpu *c); extern u64 timers_due, timers_irq; int line_matters(void);      /* when the next timer runs over, and the next one that somebody waits for */
void nds_frame(void);                       /* one picture, from the first line on */
int nds_load(void);                         /* the game that the platform gives; 0: fine */
void dma_start(int when, int nine);
void timers_run(u64 t);
enum { DMA_NOW, DMA_VBLANK, DMA_HBLANK, DMA_LINE, DMA_MAIN, DMA_CARD, DMA_GBA, DMA_GX };

/* ---- from the platform */
int rom_read(u32 at, void *to, u32 n);      /* 0: fine; what lies behind the end is 0xFF */
extern u32 rom_size;
int disk_read(u32 sector, void *to, int n);  /* the memory card of the programs, 512 bytes each; 0: fine */
int disk_write(u32 sector, const void *from, int n);
extern int disk_there;
void say(const char *f, ...); void fatal(const char *f, ...);
void clock_get(int t[7]);                   /* year - 2000, month, day, weekday, hour, minute, second */
extern struct Pad { u32 keys; int touch, x, y; } pad;    /* keys like KEYINPUT, 1: pressed: A B select start right left up down R L X Y */
extern u8 user_lang;

/* ---- 3D */
void gx_reset(void); void gx_write(u32 a, u32 v); u32 gx_read(u32 a); void gx_fifo(const u32 *p, u32 n); void gx_swap(void);
void gx_power(void);
/* ---- pictures */
void gpu_line(int line);                    /* the registers for this line are as the program wants them */
void gpu_picture(void);
void gpu_plan(int ahead, int every); extern int gx_ahead, gx_every, gx_before;
int gpu_captures(void);                     /* does the program take pictures of its screen at the moment? */
void gpu_reset(void);
/* ---- sound */
void sound_reset(void); void sound_write(u32 a, u32 v, int size); u32 sound_read(u32 a); void sound_frame(void);

extern struct Stats { u32 polys, tris2d, tiles, texs, texbytes, io, slow, swis, slices, gxcmds; u32 naps, steps; u32 us9, us7, us2d, us3d; } stats;
#endif
