/* Nintendon't: a Nintendo 64 for the Dreamcast. What the parts of the machine share.
 * (c) 2026 Pascal Papara. GPL v3 or later.
 *
 * Memory of the N64 is kept as 32-bit words in the order of this machine, so a word is one access; bytes are
 * at address ^ 3, halfwords at address ^ 2. Time is counted in cycles of the N64's processor (93.75 MHz). */
#ifndef N64_H
#define N64_H
#include <stdint.h>
#include <stddef.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

/* ---- the processor. The recompiler knows this layout: it sees it from lo and from lo + 16 (r14 and r13), and what is
 * 128 bytes around the latter costs one instruction less. The even registers of the FPU are the ones that are used most */
typedef union { u32 w[2]; u64 d; float s; double f; } Fpr;
typedef struct {
	Fpr f0[8];                          /* even registers of the FPU, 0 to 14: see FPR */
	u32 lo[32];                         /* general registers, lower halves */
	Fpr f16[8];                         /* 16 to 30 */
	u32 hi[32];                         /* upper halves; only valid in wide mode, see jit.c */
	Fpr f1[16];                         /* the odd ones */
	u32 mlo, mhi, mlo_hi, mhi_hi;       /* LO and HI, each in two halves */
	u32 pc, npc;                        /* next instruction, and the one behind it */
	s32 left;                           /* cycles until the next event */
	u32 fcc, hold, hold2, fcr31;        /* condition of the FPU, two places for the recompiler, control register of the FPU */
	u32 wide;                           /* the upper halves are not all copies of the sign */
	u32 cop0[32];
	u32 llbit;
	u64 due;                            /* when the next event is */
} Cpu;
extern Cpu cpu;
#define FPR(c, n) (*((n) & 1 ? &(c).f1[(n) >> 1] : (n) < 16 ? &(c).f0[(n) >> 1] : &(c).f16[((n) >> 1) - 8]))
enum { C0_INDEX, C0_RANDOM, C0_LO0, C0_LO1, C0_CONTEXT, C0_MASK, C0_WIRED, C0_BADV = 8, C0_COUNT, C0_HI, C0_COMPARE, C0_STATUS, C0_CAUSE, C0_EPC,
       C0_PRID, C0_CONFIG, C0_LLADDR, C0_WATCHLO, C0_WATCHHI, C0_XCONTEXT, C0_TAGLO = 28, C0_TAGHI, C0_ERROREPC };
#define ST_IE 1
#define ST_EXL 2
#define ST_ERL 4
#define ST_FR (1u << 26)
#define ST_CU1 (1u << 29)
extern int pace;                            /* how much slower than the best case the processor is: 0 one cycle for .left is one of the N64, 2 one and a half, 4 two, and so on up to 12 */
static inline s32 paced(s32 left) { return left + (s32)((s64)left * pace >> 2); }
static inline u64 now(void) { return cpu.due - paced(cpu.left); }
void cpu_no_message(void);                  /* the program allows interrupts again: is it only asking for a message all the time? */
void cpu_pace(int p);                       /* what is translated stays as it is */

#define cpi 2                               /* cycles that one instruction takes; more of them: pace */
void cpu_reset(void);
void cpu_interpret(int many);               /* runs instructions, at least until the next event or this many */
void cpu_events(void);                      /* time is up: does what is due and sets cpu.due */
void cpu_check(void);                       /* takes an interrupt if one is wanted and allowed */
void cpu_exception(int code, u32 pc, int delay, u32 vector);
void cpu_soon(void); u32 cpu_eret(void);                        /* an event was added: look again at once */
u32 cpu_mfc0(int r); void cpu_mtc0(int r, u32 v);
void cpu_cache(int op, u32 at); void cpu_fpu(u32 op);
extern void (*cpu_go)(void);                /* runs until cpu.left is used up: interpreter or recompiler */
extern void (*cpu_forget)(u32 from, u32 to);        /* physical range whose translations are void */

/* events */
enum { EV_VI, EV_COMPARE, EV_AI, EV_PI, EV_SI, EV_SP, EV_DP, EVENTS };
extern u64 ev_at[EVENTS];
void ev_in(int ev, u32 cycles);
void ev_off(int ev);

/* ---- memory and devices */
extern u8 *rdram; extern u32 rdram_size;    /* 4 or 8 MB */
extern u32 spmem[2048];                     /* DMEM, IMEM */
#define dmem ((u8 *)spmem)
#define RAM32(a) (*(u32 *)(rdram + (a)))
#define RAM16(a) (*(u16 *)(rdram + ((a) ^ 2)))
#define RAM8(a) (rdram[(a) ^ 3])
u32 mem_read(u32 a, int size);              /* virtual address, size 0, 1, 2 for 1, 2, 4 bytes; not sign-extended */
void mem_poll(u32 at, u32 v, int timed);           /* a register of a device or a clock has been read */
void mem_write(u32 a, u32 v, int size);
int mem_fault(void);                        /* the last access had no translation: exception is taken */
u32 mem_fetch(u32 a);
/* Pages of memory that were translated last. read, write: MEM_TAG of the page, when that is allowed; at + host is where it is, at & 4095 | frame on the N64 */
u32 mem_look(u32 a, int write); int unpack_known(u32 (*code)(u32), u32 pc); void unpack_go(void);      /* unpack.c */
extern struct mem_seen { u32 read, write, host, frame; } mem_seen[64];
#define MEM_TAG(a) (~((a) >> 12))
#define MEM_SEEN(a) (((a) >> 12 ^ (a) >> 20) & 63)     /* some have many pages with 1 MB between them. jit_asm.S does the same */
u32 cpu_float(int n);
u32 mem_code(u32 pc);                      /* where this instruction and the next one are in rdram, or ~0; no exception */
extern void (*cpu_moved)(u32 frame);       /* the 4 KB at this place are no longer the program they were */
u32 mem_phys(u32 a, int write);             /* ~0: no translation */
void mem_reset(void);
extern void (*mem_map)(u32 a, u32 to); int mem_direct(u32 a); u32 mem_fixed(u32 a); void tlb_write(int index); void tlb_read(void); void tlb_probe(void);

enum { MI_SP = 1, MI_SI = 2, MI_AI = 4, MI_VI = 8, MI_PI = 16, MI_DP = 32 };
void mi_raise(int bits); void mi_drop(int bits);
extern struct Vi { u32 r[16]; } vi;
enum { VI_CONTROL, VI_ORIGIN, VI_WIDTH, VI_INTR, VI_CURRENT, VI_BURST, VI_VSYNC, VI_HSYNC, VI_LEAP, VI_HSTART, VI_VSTART, VI_VBURST, VI_XSCALE, VI_YSCALE };
extern struct Sp { u32 mem, dram, status, sema, pc; } sp;
#define SPS_HALT 1
#define SPS_BROKE 2
#define SPS_INTR 0x40
extern struct Dp { u32 start, end, cur, status; } dp;
void sp_status_write(u32 v); void sp_dma(int write, u32 v);
void dp_reg_write(int r, u32 v);

/* ---- cartridge */
extern struct Rom {
	u32 size; char title[21]; char id[5]; u32 crc[2]; int pal, save, rpak;       /* save: SAVE_... */
	int cic;
} rom;
enum { SAVE_NONE, SAVE_EEP4, SAVE_EEP16, SAVE_SRAM, SAVE_FLASH };
void rom_read(u32 at, u32 dram, u32 n);     /* from the cartridge into RDRAM (byte addresses, any alignment) */
u32 rom_word(u32 at);
int rom_open(const u8 header[4096]);        /* after the source was set; 0 on success */
extern int (*rom_source)(u32 at, void *to, u32 n);          /* bytes in the order of a .z64; may wait for the disc */
extern const u32 *rom_whole;                /* the whole cartridge as words, when it is in memory */
#define ROM_PAGE 32768u
extern const u32 *(*rom_page)(u32 at);      /* or the piece with this address, as words */
extern u8 save_data[131072]; extern int save_dirty; int save_size(void);
extern struct Pad { u16 buttons; s8 x, y; u8 there, rumble; } pad[4];
enum { PAK_NONE, PAK_MEMORY, PAK_RUMBLE }; extern u8 pak_kind[4], pak_data[32768]; extern int pak_dirty; void pak_format(void);
void n64_boot(void);
void n64_frame(void);                       /* runs until the next vertical blank */

/* the PIF: 64 bytes of memory with the commands for the controllers */
void pif_command(void); extern u8 pif_ram[64];

/* ---- signal processor and what it does for known programs */
void rsp_run(void);                         /* the program in IMEM, until it stops */
int hle_task(void);                         /* 1: a known task was done natively */
int gfx_task(u32 list, u32 ucode, int kind); int gfx_held(void); int gfx_goes_on(void);      /* 0: it waits for the rest of the list */ int gfx_kind(u32 ucode, u32 data, u32 size);
void audio_task(u32 list, u32 size);
void gfx_reset(void);

/* ---- drawing processor */
void rdp_reset(void);
int rdp_run(const u32 *words, int n);       /* commands; how many words were used */
void rdp_vi(void);                          /* vertical blank: shows the picture */

/* ---- sound */
void ai_play(u32 addr, u32 n, u32 rate);    /* given by the platform: n bytes in RDRAM, 16 bit, two channels */
void fatal(const char *f, ...);
void say(const char *f, ...);               /* for the log */
extern struct Stats { u32 tasks, rsp_ops, tris, rects, tex, again, lists, shown, instr; } stats;
#endif
