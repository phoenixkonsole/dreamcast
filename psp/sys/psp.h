/* A PSP for the Dreamcast. What the parts of the machine share.
 * (c) 2026 Pascal Papara. GPL v3 or later.
 *
 * Both machines are little-endian, and the addresses a program of the PSP uses (0x08800000 memory, 0x04000000 video memory, 0x00010000
 * scratchpad, and the same + 0x40000000) are free on the SH-4. So the MMU puts the memory of the PSP at its own addresses: a pointer of the
 * program is a pointer here, for translated code as for everything written in C. */
#ifndef PSP_H
#define PSP_H
#include <stdint.h>
#include <stddef.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define AT(a) ((void *)(uintptr_t)(a))
#define M8(a) (*(u8 *)AT(a))
#define M16(a) (*(u16 *)AT(a))
#define M32(a) (*(u32 *)AT(a))
#define MF(a) (*(float *)AT(a))
#define RAM_BASE 0x08800000u
#define RAM_SIZE (24u << 20)
#define RAM_END (RAM_BASE + RAM_SIZE)
#define USER_BASE 0x08804000u                       /* before it: our own stubs and the stack for interrupts */
#define VRAM_BASE 0x04000000u
#define VRAM_SIZE (2u << 20)
#define PAD_BASE 0x00010000u
static inline int good(u32 a) { a &= 0x3FFFFFFF; return (a - RAM_BASE < RAM_SIZE) || (a - VRAM_BASE < VRAM_SIZE) || (a - PAD_BASE < 0x4000); }

/* ---- the processor. The recompiler sees it from r (r14) and r + 16 (r13), see jit.h */
typedef struct {
	float f[32];
	u32 r[32];
	u32 lo, hi, pc, fcc;
	s32 left;                                       /* instructions until somebody looks at the clock */
	u32 fcr31, hold, hold2;
	u32 vcc, vs, vt, vd;                            /* VFPU: conditions, prefixes */
	u32 spare[4];
	float v[128];                                   /* matrix * 16 + column * 4 + row: a column lies in one piece */
} Cpu;
extern Cpu cpu;
#define CPU_SMALL offsetof(Cpu, v)
void cpu_reset(void);
void cpu_interpret(void);                           /* until cpu.left is used up */
void cpu_op(u32 op);                                /* one instruction that is no jump */
extern const float konst[20]; void vfpu_op(u32 op);
extern void (*cpu_go)(void);                        /* interpreter or recompiler, until cpu.left <= 0 */
extern void (*cpu_forget)(u32 from, u32 to);        /* this program has been changed */

/* ---- kernel */
void kernel_reset(void);
void kernel_start(u32 entry, u32 gp, u32 args, const char *arg);
int kernel_run(void);                               /* one slice; 0: the program is over */
void kernel_vblank(void);                           /* the platform calls it, or kernel_idle() does */
void kernel_soon(void);                             /* look for the best thread after this call */
u32 guest_call(u32 at, u32 a0, u32 a1, u32 a2, u32 a3);     /* runs a function of the program now */
int callback_notify(u32 uid, u32 arg);
extern int exit_game, in_guest; extern char start_next[256];
u32 mem_alloc(const char *name, int type, u32 size, u32 at, u32 *uid);      /* type 0 low, 1 high, 2 at; 0: no room */
void mem_free_all(u32 uid); u32 mem_largest(void), mem_total(void);
u32 wait_until(u64 us, int cb); void wait_vblank(int n, int cb); void wait_ge(int list); void ge_done(int list);
enum { W_NONE, W_SLEEP, W_DELAY, W_END, W_SEMA, W_EVENT, W_MBX, W_PIPE_IN, W_PIPE_OUT, W_MUTEX, W_LWMUTEX, W_FPL, W_VPL, W_VBLANK, W_GE, W_AUDIO };
extern u32 vcount; extern u64 vblank_us;
u32 thread_wait_async(void);
#define PICTURE_US 16683

/* ---- calls of the system: arguments are in the registers, the result goes to r2 */
#define A0 cpu.r[4]
#define A1 cpu.r[5]
#define A2 cpu.r[6]
#define A3 cpu.r[7]
#define A4 cpu.r[8]
#define A5 cpu.r[9]
#define A6 cpu.r[10]
#define A7 cpu.r[11]
#define RET(x) do { cpu.r[2] = (u32)(x); return; } while (0)
#define RET64(x) do { u64 v_ = (x); cpu.r[2] = (u32)v_; cpu.r[3] = (u32)(v_ >> 32); return; } while (0)
typedef struct { const char *name; void (*f)(void); u32 nid; } Call;
#define CALL(n) { #n, h_##n, 0 }
extern const Call kernel_calls[], io_calls[], misc_calls[], sound_calls[], ge_calls[];
void hle_init(void);
int hle_find(u32 nid, const char *lib);             /* number for the syscall instruction */
int hle_own(void (*f)(void));
void hle_call(u32 n);                               /* the program counter is already where it goes on */
#define OP_SYSCALL(n) ((n) << 6 | 12)
enum { SYS_RETURN, SYS_THREAD_EXIT, SYS_FIRST };
const char *str(u32 a);                             /* a string of the program, never NULL */

/* ---- programs */
typedef struct { char name[28]; u32 entry, gp, base, end, start, stop, attr; u32 uid; } Module;
extern Module module;
int load_program(const char *path, Module *m);      /* 0, or what was wrong */
extern const char *load_error;

/* ---- files. Paths of the program are turned into paths here; what it writes stays in memory and on the memory card */
void io_reset(const char *folder, const char *name);          /* ms0:/PSP/GAME/name/ is this folder */
extern int saves_dirty; u32 saves_size(void); void saves_get(u8 *to); void saves_put(const u8 *from, u32 n);

/* ---- the platform */
u64 now_us(void);
void plat_idle(u64 until);                          /* nothing to do until then, or until the next picture */
void plat_date(u32 *seconds);                       /* since 1970, local time */
extern struct Pad { u32 buttons; u8 x, y; } pad;
int plat_language(void);
void fatal(const char *f, ...) __attribute__((noreturn));
void say(const char *f, ...);

/* ---- graphics */
void ge_reset(void);
int ge_work(void);                                  /* goes on with the lists; called after each call that adds to one */
void ge_display(u32 addr, u32 width, u32 format);   /* the program shows this buffer */
void ge_vblank(void); extern u32 ge_turn;
void ge_written(u32 from, u32 n);                   /* the program has changed memory and says so */

/* ---- sound. Eight channels of the PSP, each of them two voices of the sound chip; and the 32 voices of its synthesizer, each of them one */
void snd_open(int ch), snd_close(int ch);
void snd_play(int ch, const s16 *s, int n, int stereo, int left, int right, u32 rate);      /* volumes 0 to 0x8000 */
int snd_rest(int ch);                               /* samples not yet played */
void voice_data(int v, const s16 *s, int n, int loop);      /* mono samples; loop: from here on, or -1 */
void voice_set(int v, int pitch, int left, int right);      /* 4096 is 44100 per second */
void voice_start(int v), voice_stop(int v); int voice_at(int v);    /* sample that is played now */
void snd_reset(void), sas_tick(void);
extern struct Stats { u32 tris, verts, tex, uploads, calls, slices, lists, shown; } stats;
#endif
