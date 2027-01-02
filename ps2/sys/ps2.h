/* A PlayStation 2 for the Dreamcast, for homebrew. What the parts of the machine share.
 * (c) 2027 Pascal Papara. GPL v3 or later.
 *
 * There is no BIOS: the calls of the kernel (kernel.c) and the programs of Sony for the second processor (iop.c) are native, those of games run in iopk.c.
 * Time is counted in cycles of the main processor, 294.912 MHz. On the console it is the real time: what the SH-4 does not
 * get done in a sixtieth of a second is missing, as if the PS2 had a slower processor. */
#ifndef PS2_H
#define PS2_H
#include <stdint.h>
#include <stddef.h>
#ifdef DREAMCAST                            /* KallistiOS has functions of these names */
#define fs_open ps2_open
#define fs_read ps2_read
#define fs_write ps2_write
#define fs_seek ps2_seek
#define fs_close ps2_close
#define elf_load ps2_elf_load
#endif
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

/* ---- memory. Under the recompiler the addresses of the PS2 are addresses of this machine: the MMU brings them to memory, which
 * is only taken when a program touches it (64 KB at a time). On a PC everything lies behind mem_base instead */
#define RAM_SIZE 0x02000000u
#define IOP_AT 0x1C000000u                  /* memory of the second processor, 2 MB */
#define SPR_AT 0x70000000u                  /* scratchpad, 16 KB */
#define VUMEM_AT 0x11000000u                /* VU0: program 4 KB, data 4 KB at 0x4000; VU1: 16 KB each at 0x8000 and 0xC000 */
#define GSMEM_AT 0x40000000u                /* not on the PS2: here are the 4 MB of the graphics chip */
#ifdef JIT
#define mem_base ((u8 *)0)
#else
extern u8 *mem_base;
#endif
u32 mem_state(const void *p, u32 n, int arm);        /* of n bytes of memory: another one when somebody has written there. 0: not known; arm: from now on it is. See pages.c */
static inline u8 *at(u32 a) {               /* NULL: no memory */
	u32 k = a >> 28, p = a & 0x1FFFFFFF; if ((k & 14) == 2) return mem_base + (a & (RAM_SIZE - 1));      /* the same without cache */
	if (likely(k <= 3 || k == 8 || k == 9 || k == 10 || k == 11)) {
		if (likely(p < RAM_SIZE)) return mem_base + p;
		if (p - IOP_AT < 0x200000) return mem_base + p;
		if (p - VUMEM_AT < 0x10000) { p &= 0xFFFF; return mem_base + VUMEM_AT + (p < 0x8000 ? p & 0x4FFF : p); }
		return NULL;
	}
	if (k == 7) return mem_base + SPR_AT + (a & 0x3FFF);
	return NULL;
}
#define M8(a) (*(u8 *)at(a))
#define M16(a) (*(u16 *)at(a))
#define M32(a) (*(u32 *)at(a))
#define M64(a) (*(u64 *)at(a))
int mem_init(void); void mem_clear(void);   /* given by the platform */
extern u32 mem_taken, mem_most;             /* bytes that programs have touched, and how many there are */
/* origin.c: what of the memory is as it came from the disc */
void origin_reset(void), origin_before(const void *to, u32 n), origin_read(const void *to, u32 n, u32 sector, u32 byte), origin_copy(const void *to, const void *from, u32 n);
int origin_whole(int page), origin_same(int page, const u32 *m), origin_again(int page, u8 *to, int (*read)(u32 sector, u32 byte, u8 *to, u32 n));
u8 *mem_dma(u32 a);                         /* address of a DMA channel: bit 31 is the scratchpad */
u32 io_read(u32 a); void io_write(u32 a, u32 v); void io_write64(u32 a, u64 v); u64 io_read64(u32 a);
void io_write128(u32 a, const u32 *v);

/* ---- the main processor. The recompiler knows this layout, see jit.h */
typedef struct {
	u32 f[32];
	u32 lo[32];                         /* general registers, bits 0 to 31 */
	u32 hi[32];                         /* bits 32 to 63 */
	u32 mlo[4], mhi[4];                 /* LO and HI, 128 bits */
	u32 pc; s32 left; u32 fcr31, acc, sa, cc, hold[2];       /* left: instructions until somebody looks at the time; cc: the condition of the FPU, 0 or 1 */
	u32 up[32][2];                      /* bits 64 to 127 */
	u32 cop0[32];
	u32 wide;                           /* bits 32 to 63 are not all copies of the sign, see jit.c */
	u32 pad[3];
} Cpu;                                      /* 128 + 128 + 128 + 32 + 32 + 256 + 128 + 16 bytes */
extern Cpu cpu;
#define R64(r) ((u64)cpu.hi[r] << 32 | cpu.lo[r])
static inline void set64(int r, u64 v) { if (r) { cpu.lo[r] = (u32)v; cpu.hi[r] = (u32)(v >> 32); } }
static inline void set32(int r, s32 v) { if (r) { cpu.lo[r] = (u32)v; cpu.hi[r] = (u32)(v >> 31); } }
enum { zero_, at_, v0, v1, a0, a1, a2, a3, t0, t1, t2, t3, t4, t5, t6, t7, s0, s1, s2, s3, s4, s5, s6, s7, t8, t9, k0, k1, gp, sp, fp, ra };
enum { C0_COUNT = 9, C0_COMPARE = 11, C0_STATUS = 12, C0_CAUSE = 13, C0_EPC = 14, C0_PRID = 15 };
#define FC (1u << 23)                       /* where the program sees cc in fcr31 */
#define STUB 0x000F0000u                 /* the last 64 KB of the kernel: two tiny programs, and the stack of the handlers */
void ee_op(u32 op); void (*ee_quick(u32 op))(u32);                         /* one instruction that is no jump */
void ee_run(void);                          /* until cpu.left is used up */
extern void (*cpu_go)(void);                /* this, or the recompiler */
extern void (*cpu_forget)(void);            /* programs may have changed */
int ee_known(u32 op);                       /* 0: the processor does not have it */
void cop2_op(u32 op);

/* ---- time and interrupts: machine.c */
#define EE_HZ 294912000ull
#define FRAME_CYCLES (EE_HZ * 1001 / 60000)
u64 now(void);                              /* given by the platform */
void idle(u64 until);                       /* nobody has anything to do until then */
extern int slice;                           /* instructions until somebody looks */
extern u64 due;                             /* when the next thing happens */
void machine_reset(void);
void machine_events(void);                  /* does what is due */
int machine_boot(const char *elf);          /* name in the folder of the game; 0: it runs */
void machine_frame(void);                   /* until the next vertical blank */
extern u32 frames; extern int machine_over; /* the program has ended; 2: it wants another one */
extern u32 intc_stat, intc_mask, dmac_stat, intc_late; extern int intc_polls;
void intc_raise(int n); void dmac_raise(int n);
enum { INTC_GS, INTC_SBUS, INTC_VBON, INTC_VBOFF, INTC_VIF0, INTC_VIF1, INTC_VU0, INTC_VU1, INTC_IPU, INTC_T0, INTC_T1, INTC_T2, INTC_T3, INTC_SFIFO, INTC_VU0WD };
enum { DMAC_VIF0, DMAC_VIF1, DMAC_GIF, DMAC_FROM_IPU, DMAC_TO_IPU, DMAC_SIF0, DMAC_SIF1, DMAC_SIF2, DMAC_FROM_SPR, DMAC_TO_SPR };
void dma_reset(void); u32 dma_read(u32 a); void dma_write(u32 a, u32 v);

/* ---- kernel.c */
void kernel_reset(void); int kernel_next(void); void path_of(const char *s, char *o); void kernel_start(u32 pc, u32 gp, const char *name, int argc, const u32 *argv);
void kernel_syscall(void);
void kernel_interrupts(void);               /* calls the handlers of the program */
u32 guest_call(u32 f, u32 a, u32 b, u32 c, u32 g);      /* a function of the program, with interrupts off */
int kernel_idle(void);                      /* all threads wait for something */
extern u32 vsync_flag[2]; u64 kernel_alarm(void); void kernel_alarms(void);
void kernel_after(u32 cycles, void (*f)(u32), u32 x);    /* later */
int elf_load(const char *name, u32 *entry, u32 *gp); int elf_load_mem(const u8 *p, u32 n, u32 *entry, u32 *gp);

/* ---- loops of well known libraries, as finished code: native.c */
int native_loop(u32 pc); int native_unpack(u32 pc); int native_length(int i); void native_run(u32 i);

/* ---- the second processor: iop.c, sound.c (platform) */
void iop_reset(void); u32 iop_dma(u32 list, int n); u32 iop_reg(int r); void iop_reg_set(int r, u32 v); void iop_frame(void);
extern struct Pad { u16 buttons; u8 lx, ly, rx, ry, there; } pads[2];       /* buttons: 1 is pressed, in the order of the PS2 */
enum { P_SELECT = 1, P_L3 = 2, P_R3 = 4, P_START = 8, P_UP = 16, P_RIGHT = 32, P_DOWN = 64, P_LEFT = 128, P_L2 = 256, P_R2 = 512, P_L1 = 1024, P_R1 = 2048,
       P_TRIANGLE = 4096, P_CIRCLE = 8192, P_CROSS = 16384, P_SQUARE = 32768 };
extern int iop_mode; void iop_syscall(void); void iop_run(void); u64 iop_due(void); int iop_busy(void); int iop_idle(void); void iop_slice(void);      /* iopk.c: modules of games */
int find_on_disc(const char *name, u32 *o);  /* iop.c, in an image of a disc: sector, size, name[16] */
int fs_open(const char *name, int flags); int fs_read(int f, void *to, u32 n); int fs_write(int f, const void *s, u32 n); int fs_seek(int f, s32 to, int how); void fs_close(int f);
typedef struct { char name[64]; u32 size; u8 folder; } FsEntry; int fs_list(const char *name, int i, FsEntry *e);   /* 1: there is an entry i */
int image_map(const u32 *p, u32 n); u32 image_sectors(void), image_at(u32 sector, u32 *n);      /* origin.c: images without films */
int image_film(u32 sector, u32 *at, u32 *bytes);
int fs_sector(u32 sector, int n, void *to);                     /* of the image of a CD; 0: there is none */
enum { FS_READ = 1, FS_WRITE = 2, FS_CREATE = 4, FS_TRUNC = 8, FS_APPEND = 16 };

/* sound: a stream, and voices of the sound chip */
int snd_stream(int hz, int bits, int channels);     /* starts it; 0 */
int snd_queued(void), snd_room(void);               /* bytes of the program's format */
int snd_write(const void *s, int n); void snd_stop(void); void snd_volume(int percent);
typedef struct { u32 addr, loop, size; int hz; s16 left, right; } Voice;  /* addr: 4-bit samples of the PS2 in the sound memory; loop: ~0 none; volumes up to 0x3FFF */
void voice_play(int v, const Voice *p); void voice_set(int v, const Voice *p); void voice_off(int v); int voice_busy(int v); u32 voice_at(int v);
void spu_written(u32 from, u32 n); u8 *spu_mem(void);      /* the 2 MB sound memory of the PS2, as far as used */

/* ---- vector units and the way to the graphics chip: vif.c, vu.c, vujit.c */
typedef struct {
	float vf[32][4]; float acc[4];
	u32 vi[16];                         /* 16 bits are used */
	float q, p, i, r; u32 mac, status, clip; u32 top, itop, tops, base, ofst, dbf;
	u32 pc; u32 cmsar; u8 *code, *data; u32 mask;       /* mask: size of each memory - 1 */
	u32 running;
} Vu;
extern Vu vu[2];
void vu_reset(void); void vu_start(int n, u32 pc); void vu_run(int n); void vu_code_changed(int n); void vu_upper(Vu *v, u32 op); void vu_lower(Vu *v, u32 op);
extern void (*vu_go)(int n);
void vif_reset(void); void vif_data(int n, const u32 *p, u32 words); void vif_tag(int n, const u32 *tag); u32 vif_reg(int n, int r); void vif_reg_set(int n, int r, u32 v);
void gif_data(int path, const u32 *p, u32 qwords); void gif_kick(u32 at);           /* at: qword in the memory of VU1 */
void gs_reset(void); u32 gs_priv_read(u32 a); void gs_priv_write(u32 a, u64 v); void gs_vblank(int on); void gs_show(void);
void gs_waiting(void);                      /* the program waits: what it has drawn is complete */
void ipu_reset(void); void ipu_data(const u32 *p, u32 qwords); u32 ipu_read(u32 a); void ipu_write(u32 a, u32 v); u32 ipu_out(u32 *to, u32 qwords); void ipu_wake(void);

void fatal(const char *f, ...) __attribute__((noreturn, format(printf, 1, 2)));
void say(const char *f, ...) __attribute__((format(printf, 1, 2)));
void tty(const char *s, int n);             /* what the program prints */
extern int talk;                            /* 1: say what is not there */
extern struct Stats { u32 prims, tex, texels, vu_runs, vu_ops, gif, kept, sys, blocks, instr; } stats;
#endif
