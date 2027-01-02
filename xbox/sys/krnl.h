/* What stands in for the kernel of the Xbox, for its files and its chips. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef KRNL_H
#define KRNL_H
#include "x.h"
/* ---- krnl.c */
int krnl_start(const char *path);           /* load a program, e.g. \Device\CdRom0\default.xbe, and begin it */
int krnl_run(void);                         /* until the program ends (0), starts another one (1: krnl_next has its path) or cannot go on (-1) */
extern char krnl_next[520]; extern char krnl_title[44];
u32 pool_alloc(u32 n); void pool_free(u32 a);
/* the picture that the program set up */
extern struct Screen { u32 address, pitch, format, mode; int w, h; } screen;
extern u32 programs_end;                    /* code of the program lies below */
/* ---- fs.c: the disc, which is read only, and a hard disk in memory */
enum { AT_NONE, AT_FILE, AT_DIR };
typedef struct { u8 kind, disc, used, dirty; s16 node; u32 start, size; } File;          /* start: first byte on the disc; node: in memory */
int xfs_init(void);
int xfs_find(const char *path, File *f);     /* full path, e.g. \Device\CdRom0\media\a.txt; AT_ */
int xfs_make(const char *path, File *f, int dir);
int xfs_read(const File *f, u64 at, u32 to, u32 n); int xfs_write(File *f, u64 at, u32 from, u32 n);
void xfs_resize(File *f, u32 n); void xfs_delete(File *f);
typedef struct { char name[256]; u32 size; u8 dir; } Entry;
int xfs_entry(const File *dir, int n, Entry *e);
/* ---- hw.c, usb.c: chips */
enum { IRQ_USB = 1, IRQ_NET = 4, IRQ_GPU = 3, IRQ_APU = 5, IRQ_AC97 = 6 };
void hw_reset(void); u32 hw_irqs(void);     /* the lines that are active now */
void hw_vblank(void); void hw_poll(void);   /* often: let the chips go on */
u32 usb_read(u32 a); void usb_write(u32 a, u32 v); int usb_irq(void); void usb_frame(u64 us); void usb_reset(void);
u32 apu_read(u32 a, int n); void apu_write(u32 a, u32 v, int n); void apu_poll(void); void apu_reset(void); int apu_irq(void);
extern struct Pad { u8 there; u16 buttons; u8 analog[8]; s16 lx, ly, rx, ry; u16 rumble[2]; } pad[4];
enum { P_UP = 1, P_DOWN = 2, P_LEFT = 4, P_RIGHT = 8, P_START = 16, P_BACK = 32, P_LSTICK = 64, P_RSTICK = 128 };    /* analog: A B X Y black white L R */
/* ---- nv2a.c: the video chip */
void nv_reset(void); void nv_run(u32 get, u32 put); void nv_method(u32 sub, u32 m, u32 v); int nv_hold(void);
u32 nv_read(u32 a); void nv_write(u32 a, u32 v);
extern u32 nv_ramht(u32 handle);            /* the class of an object */
/* ---- by the platform */
u64 now_us(void); u64 real_us(void); void clock_picture(void); void idle_us(u32 us);
int disc_read(u64 at, void *to, u32 n);     /* the image of the program, 2048 bytes a sector; 0: fine */
void mem_zero(u32 a, u32 n);                /* must be empty now */
void mem_free(u32 a, u32 n);                /* not needed any more */
u32 mem_peek(u32 a);                                 /* the 32 bits at a, a multiple of 4. What is packed stays packed */
u32 mem_stamp(u32 a);                       /* a number for what is in these 64 KB while they are packed, 0 if they are not */
void mem_dirty(u32 a);                      /* the kernel changed something of the program there */
void mem_copied(u32 to, u32 from, u32 n); void mem_came(u32 a, u32 n, u64 at);                  /* this was just read from the disc */
int mem_rom(u32 a, u32 n, u64 at, int fixed);          /* is on the disc at this place and may come when it is needed; 1: no, read it now */
void cpu_go(void);                          /* runs the program until cpu.look */
void cpu_idle(void);                       /* called while all threads wait */
void cpu_forget(u32 a, u32 n);              /* other code may be there */
void sound_out(u32 a, u32 samples, u32 rate);       /* stereo with 16 bits */
int sound_left(void);                       /* samples of it that were not heard yet */
void video_frame(void);                     /* once for every picture of the screen */
#endif
