/* An Amiga CD32 for the Dreamcast, see ../README.md. GPL v3 or later.
 * Time counts in colour clocks (CCK, 3.5469 MHz with PAL): 227 a line. The CPU has four cycles in one. */
#ifndef CD32_H
#define CD32_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define CHIP_SIZE 0x200000u
#ifndef FAST_SIZE
#define FAST_SIZE 0x600000u             /* behind the chip memory; two boards configure themselves there */
#endif
#ifndef RAM_SIZE
#define RAM_SIZE (CHIP_SIZE + FAST_SIZE)
#endif
#define ROM_SIZE 0x80000u               /* each: aros-rom.bin at F80000, aros-ext.bin at E00000 */
#define LINE_CCK 227

extern uint8_t *ram, *rom, *ext;        /* as the 68020 sees them: the high byte first */
extern int fast_on, ntsc;

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define BE16(v) __builtin_bswap16(v)
#define BE32(v) __builtin_bswap32(v)
#else
#define BE16(v) (v)
#define BE32(v) (v)
#endif
static inline uint32_t rd16(const uint8_t *p) { return BE16(*(const uint16_t *)(const void *)p); }
static inline void wr16(uint8_t *p, uint32_t v) { *(uint16_t *)(void *)p = BE16((uint16_t)v); }
static inline uint32_t rd32(const uint8_t *p)
{ return (uintptr_t)p & 3 ? rd16(p) << 16 | rd16(p + 2) : BE32(*(const uint32_t *)(const void *)p); }
static inline void wr32(uint8_t *p, uint32_t v)
{ if ((uintptr_t)p & 3) { wr16(p, v >> 16); wr16(p + 2, v); } else *(uint32_t *)(void *)p = BE32(v); }
#define CHIPA(a) ((a) & (CHIP_SIZE - 2))

/* ---- time (machine.c) */
enum { EV_LINE, EV_COP, EV_BLT, EV_CIAA, EV_CIAB, EV_AUD, EV_AKIKO = EV_AUD + 4, EV_DISK, EV_KEY, EV_IRQ, EV_N };
extern uint32_t clk, clk_end;           /* the time of the last event; where the CPU's slice ends */
/* What the CPU works on, for Musashi and the recompiler (jit.h), whose code counts on these places. */
typedef struct {
    uint32_t r[16];                     /* D0-D7, A0-A7 */
    int32_t n, z, v, c, x;              /* the recompiler's flags: n < 0, z == 0, v, c, x 0 or 1 */
    uint32_t pc;
    int32_t left;                       /* CPU cycles to clk_end, while it runs */
    uint32_t link, bail;
    uint8_t *m; uint32_t top; uint8_t *map;
    uint32_t tmp, spare[4];
} cpu_state;
extern cpu_state cs;
#define cpu_left cs.left
#ifndef SLOW
#define SLOW 2                          /* what an access to the chip memory costs more than Musashi's tables say, in CPU cycles */
#endif
extern uint32_t ev_at[EV_N], ev_on;
static inline uint32_t now(void) { return clk_end - (uint32_t)(cpu_left >> 2); }
void ev_set(int ev, uint32_t at);
/* ---- saved states (state.c): each part names what it must not forget; load: 0 count, 1 save, 2 load */
typedef void state_fn(void *p, uint32_t n);
#define S_(x) f(&(x), sizeof (x))
void machine_state(state_fn *f, int load), chip_state(state_fn *f), lisa_state(state_fn *f), paula_state(state_fn *f), poll_state(state_fn *f), cia_state(state_fn *f), floppy_state(state_fn *f), akiko_state(state_fn *f, int load), cpu_state_(state_fn *f, int load);
uint32_t machine_top(void), state_save(void); int state_there(void), state_load(void); void state_forget(void);
static inline void ev_off(int ev) { ev_on &= ~(1u << ev); }
void cpu_cut(void);                     /* the CPU stops at the end of its instruction or block */
void machine_init(void);
void machine_reset(void);
void machine_frame(void);               /* to the next vertical blank */
extern uint32_t frames;

/* ---- the CPU: cpu.c */
void cpu_reset(void);
uint32_t jit_info(int what);             /* how many blocks, bytes, times that all was thrown away */
void jit_trim(void);
void cpu_drop(void);                    /* all translated code */
uint32_t blt_info(void);
void cpu_top(uint32_t bytes);           /* so much memory there is, from 0 on */
uint32_t cpu_at(void);                  /* the instruction that reads or writes right now */
uint32_t poll_wait(uint32_t pc, uint32_t a); void poll_irq(void); extern uint32_t asleep, asleep_to;      /* the CPU only waits: 1 until something changes the memory or interrupts it, 2 until asleep_to */
int poll_shape(uint32_t pc, uint32_t end), poll_spin(uint32_t pc);
int poll_busy(uint32_t pc); uint32_t custom_busy(void);
uint32_t blit_left(void); uint32_t custom_look(uint32_t r);
void cpu_run(void);                     /* until cpu_left <= 0 */
void cpu_ipl(int level);
uint32_t cpu_pc(void);
uint32_t cpu_reg(int i);                /* D0-D7, A0-A7 */
extern uint8_t *code_map;               /* a byte for 256: translated code there */
void code_written(uint32_t a, uint32_t n);
#ifdef CD32_TRACE
void cd32_wrote(uint32_t a, uint32_t n);
#else
#define cd32_wrote(a, n) (void)0
#endif
static inline void mem_dirty(uint32_t a, uint32_t n)
{ cd32_wrote(a, n); if (code_map) { uint32_t i = a >> 8, e = (a + n - 1) >> 8; for (; i <= e; i++) if (code_map[i]) { code_written(a, n); return; } } }

/* ---- the bus: everything that is not memory. z: 0 byte, 1 word, 2 long */
uint32_t bus_r(uint32_t a, int z);
void bus_w(uint32_t a, uint32_t v, int z);
extern uint32_t bus_unknown;            /* how many accesses went to nothing */

/* ---- chip.c: Agnus and Lisa */
enum { INT_TBE, INT_DSKBLK, INT_SOFT, INT_PORTS, INT_COPER, INT_VERTB, INT_BLIT, INT_AUD0, INT_RBF = 11, INT_DSKSYN, INT_EXTER, INT_INTEN };
extern uint16_t dmacon, intena, intreq, adkcon;
extern int vpos, lines, lof;
extern uint32_t line_at;
void chip_reset(void);
uint32_t custom_r(uint32_t a);
void custom_w(uint32_t a, uint32_t v);
void intreq_set(int bit);
void irq_update(void);
void chip_line(void);                   /* EV_LINE */
void copper_event(void);
void blit_event(void);
/* The picture: 565, one line of the Amiga each, 736 pixels or 368 */
#define FB_W 736
#define FB_H 288
extern int fb_lines, fb_x0, fb_x1, fb_y0, fb_y1, fb_skip;           /* x0-y1: what the display windows used; skip: do not draw */
/* the front end's: line y, r * 368 pixels of it; the 32 bytes before and behind it may be read. And before that:
 * does the picture that is made have the line of this number already? If not it gets it now */
void video_line(int y, int r, const uint16_t *pixels);
int video_known(int y, uint32_t a, uint32_t b);
void serial_out(int c);                 /* the front end's: AROS tells here what goes wrong */
void video_frame(void);                 /* the front end's: a picture is ready */

/* ---- paula.c */
void paula_reset(void);
void paula_dma(uint16_t was);
void paula_w(uint32_t reg, uint32_t v);
void paula_event(int ch);
int paula_out(int16_t *out, int max);   /* stereo, SOUND_HZ, what has come up to now */
#define SOUND_HZ 44100

/* ---- cia.c: both CIAs, keyboard, joypads, floppy drive */
void cia_reset(void);
uint32_t cia_r(uint32_t a);
void cia_w(uint32_t a, uint32_t v);
void cia_event(int which);
void cia_tod(int which);
int cia_line(int which);                 /* it holds its interrupt wire */
void cia_index(void);
void key_send(int code);                /* raw key code, 0x80: up */
void key_event(void);
/* the CD32's pad; the first plays in port 2, as on the console */
enum { P_RIGHT = 1, P_LEFT = 2, P_DOWN = 4, P_UP = 8, P_RED = 16, P_BLUE = 32, P_GREEN = 64, P_YELLOW = 128, P_FFW = 256, P_REW = 512, P_PLAY = 1024 };
extern uint32_t pad[2];
extern int8_t pad_is_mouse;             /* port 1 is a mouse */
void mouse_move(int dx, int dy);
extern uint32_t mouse_buttons;          /* 1 left, 2 right */
uint32_t joydat_r(int port);
uint32_t potgor_r(void);
void potgo_w(uint32_t v);
/* floppy.c */
void floppy_insert(uint8_t *adf, uint32_t size);        /* drive 0: 901120 bytes that stay the caller's; NULL takes it out */
extern int floppy_on, floppy_dirty;     /* is there a drive at all; somebody has written */
void floppy_ctl(uint32_t prb);
uint32_t floppy_pra(void);
void floppy_reset(void);
void floppy_event(void);
void floppy_dsklen(uint32_t v);
uint32_t floppy_dskbytr(void);
extern uint32_t dskpt, dsksync;

/* ---- akiko.c */
void akiko_reset(void);
uint32_t akiko_r(uint32_t a, int z);
void akiko_w(uint32_t a, uint32_t v, int z);
int akiko_irq(void);
void akiko_event(void);
void akiko_media(int present);          /* the disc was changed */
extern uint8_t nvram[1024];
extern int nvram_dirty;
extern int cd_read_sector;              /* the last one read, for the light */

/* ---- the CD: disc.c on the PC, dcdisc.c on the Dreamcast */
typedef struct { int track, ctl; uint32_t lba; } cd_track;     /* ctl 4: data */
typedef struct { int n; cd_track t[99]; uint32_t leadout; } cd_toc;
extern cd_toc toc;
extern int cd_present;
int cd_sector(uint32_t lba, uint8_t *raw);     /* 2352 bytes; 1 ok, 0 not there yet, -1 never */
void cd_ahead(uint32_t lba);            /* this one is wanted soon */
void cd_play(uint32_t from, uint32_t to);
void cd_pause(int on);
void cd_stop(void);
int cd_playing(uint32_t *lba);          /* 1 plays, 2 paused, 0 finished */
void cd_mute(int on);
void cd_make_raw(uint32_t lba, const uint8_t *user, int mode2, uint8_t *raw);
#endif
