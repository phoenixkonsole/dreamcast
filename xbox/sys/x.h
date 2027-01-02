/* The Xbox as a program sees it: processor, memory, and the parts that stand in for its kernel and chips.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef X_H
#define X_H
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#ifdef DREAMCAST                                    /* uint32_t is a long there, which printf() would have to be told */
typedef unsigned int u32; typedef int s32;
#else
typedef uint32_t u32; typedef int32_t s32;
#endif
typedef uint8_t u8; typedef uint16_t u16; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int64_t s64;

/* ---- memory. Physical and virtual addresses are the same here: 64 MB at 0, and once more at 0x80000000 and 0xF0000000, where programs look
 * for what the video chip shares with them. One AND leads all three to the same place, and the chips at 0xFD000000 to where nothing is:
 * on the console the MMU reports that, and jit_asm.S asks the chip. Pages get real memory when they are touched for the first time */
#define MASK 0x07FFFFFFu
#define RAM_SIZE 0x04000000u
#define REACH 0x04F00000u                          /* addresses behind the 64 MB that a program can reserve, and fill later. The chips do not see what is there */
#ifdef FLAT                                         /* the PC: one piece of memory somewhere */
extern u8 *mem;
#define GP(a) ((void *)(mem + ((u32)(a) & MASK)))
#else
#define GP(a) ((void *)((u32)(a) & MASK))
#endif
#define IS_IO(a) ((u32)(a) >= 0xFD000000u && (u32)(a) < 0xFF000000u)
u32 io_read(u32 a, int size); void io_write(u32 a, u32 v, int size);
typedef u16 __attribute__((aligned(1), may_alias)) u16a; typedef u32 __attribute__((aligned(1), may_alias)) u32a; typedef u64 __attribute__((aligned(1), may_alias)) u64a;
static inline u32 R8(u32 a) { return __builtin_expect(IS_IO(a), 0) ? io_read(a, 1) : *(u8 *)GP(a); }
/* the SH-4 reads byte by byte what may lie anywhere */
static inline u32 any16(const void *p) { return (u32)(unsigned long)p & 1 ? *(u16a *)p : *(u16 *)p; }
static inline u32 any32(const void *p) { return (u32)(unsigned long)p & 3 ? *(u32a *)p : *(u32 *)p; }
static inline u32 R16(u32 a) { return __builtin_expect(IS_IO(a), 0) ? io_read(a, 2) : any16(GP(a)); }
static inline u32 R32(u32 a) { return __builtin_expect(IS_IO(a), 0) ? io_read(a, 4) : any32(GP(a)); }
static inline void W8(u32 a, u32 v) { if (__builtin_expect(IS_IO(a), 0)) io_write(a, v, 1); else *(u8 *)GP(a) = v; }
static inline void W16(u32 a, u32 v) { if (__builtin_expect(IS_IO(a), 0)) io_write(a, v, 2); else if (a & 1) *(u16a *)GP(a) = v; else *(u16 *)GP(a) = v; }
static inline void W32(u32 a, u32 v) { if (__builtin_expect(IS_IO(a), 0)) io_write(a, v, 4); else if (a & 3) *(u32a *)GP(a) = v; else *(u32 *)GP(a) = v; }
#define G32(a) (*(u32a *)GP(a))                     /* surely memory */
#define G16(a) (*(u16a *)GP(a))
#define G8(a) (*(u8 *)GP(a))
#define A32(a) (*(u32 *)GP(a))                      /* and a multiple of 4 */

/* ---- processor. jit_asm.S and jit.c know the places of the first fields */
enum { EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI };
enum { CF = 1, PF = 4, AF = 16, ZF = 64, SF = 128, IF = 512, DF = 1024, OF = 2048 };
/* flags that were not calculated yet: what was done, with which numbers */
enum { FL_NONE, FL_ADD, FL_SUB, FL_LOGIC, FL_INC, FL_DEC, FL_SHL, FL_SHR, FL_SAR };
typedef union { float f[4]; u32 u[4]; u64 q[2]; } Xmm;
typedef struct {
	u32 r[8];                           /* 0 */
	u32 eip;                            /* 32 */
	u32 fl, fa, fb, fr;                 /* 36: FL_ | size in bytes << 4, both numbers, result */
	u32 flags;                          /* 52: valid when fl is 0 */
	volatile u32 look;                  /* 56: something happened, leave translated code */
	u32 hold;                           /* 60 */
	Xmm x[8] __attribute__((aligned(16)));      /* 64 */
	double st[8];                       /* 192: the x87, by their real number */
	s64 whole[8];                       /* 256: what FILD of 64 bits read, as a double may be too small for it */
	u32 top; u32 is_whole;              /* 320: bit n: whole[n] counts */
	u32 fcw, fsw, mxcsr, tag;           /* 328: tag: bit n: st[n] is in use */
	u64 mm[8];                          /* 344 */
	u32 tmp[4];                         /* for the recompiler */
	u32 fs;                             /* where the KPCR is */

} Cpu;
extern Cpu cpu;
extern u64 x86_steps;                               /* instructions so far, of all threads */

typedef struct {                                    /* one instruction, taken apart */
	u32 next, disp, imm;
	u8 op, map;                         /* map 1: after 0F */
	u8 m, mod, reg, rm;                 /* m: has a ModRM byte */
	u8 base, index, scale, seg;         /* 8: none; seg 4: FS */
	u8 o16, rep;                        /* rep: 0, F2 or F3 */
} Ins;
void x86_decode(u32 at, Ins *i);
int x86_step(void);                                 /* one instruction; 0: it is not known */
s32 x86_sint(float f, int cut); void x86_do(const Ins *i); void x86_do_light(const Ins *i, int makes); void x86_x87(const Ins *i);
void x86_forget(u32 from, u32 n);                   /* there is other code now */
void flags_sync(void);
extern int x86_bad;
void x86_run(int n);                                /* the interpreter, until cpu.look or n instructions */
u64 rdtsc_(void);

/* ---- addresses where no memory is: a jump there calls something in C. krnl.c */
#define HLE_BASE 0x04F00000u
#define HLE(n) (HLE_BASE + (n) * 16)
#define IS_HLE(a) (((a) & 0xFFFF0000u) == HLE_BASE)
void hle(u32 at);

void die(const char *f, ...) __attribute__((format(printf, 1, 2), noreturn));
void say(const char *f, ...) __attribute__((format(printf, 1, 2)));
extern int verbose;
#define LOG(...) do { if (verbose) say(__VA_ARGS__); } while (0)
#endif
