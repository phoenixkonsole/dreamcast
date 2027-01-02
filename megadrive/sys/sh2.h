/* The two SH-2 of the 32X. (c) 2026 Pascal Papara, GPL v2 or later */
#pragma once
#include "types.h"
typedef struct Sh2 {
	/* the order up to here is known to sh2jit_asm.S */
	u32 r[16], pr, gbr, t, sr;            /* sr: without T (bit 0), which is in t as 0 or 1 */
	void *hash; u32 tmp[2];
	s32 left;                             /* cycles of this run */
	u32 mach, macl, pc, vbr;
	s32 hold;                             /* cycles put aside to stop soon */
	u32 frt_tmp;
	int level, vector;                    /* the highest interrupt that waits, 0: none */
	int asleep, id, slice;
	const u16 *wait; u32 wait_at, wait_value; u8 waits;      /* 1: a loop looks at `wait`, 2: at the register wait_at, until it is not wait_value any more, 3: see sh2spin.c */
	u32 done;                             /* cycles before this run */
	int ext;                              /* level from outside */
	u8 chip[0x200];                       /* the registers from FFFFFE00, bytes as the program sees them */
	u32 dmac[2][4], vcrdma[2], dmaor, dvsr, dvcr, vcrdiv, dvh, dvl;
	u32 frt_base; u32 frt_at; u8 frt_flags; u16 ocr[2]; u8 wdt_count; u32 wdt_at; u8 wdt_flag;
	u16 *cache;                           /* the memory at C0000000 */
	u16 ctl;                              /* what the 32X has at 4000 for this one */
	struct Sh2Page { uintptr_t rd, wr; } *map;      /* for each 64 KB: what makes an address one of this machine, 0: none */
} Sh2;
extern Sh2 sh2[2];
#define SH2_PICTURE(a) (((a) >> 24 & 0x1F) == 4)      /* bytes of 0 change nothing there */
#define SH2_SDRAM 0x40000
#define SH2_MEMORY (SH2_SDRAM + 0x20000)  /* the SDRAM and the two caches as memory, 64 KB for each */
extern u8 *sh2_memory; extern u16 mars_comm[8];
#define SR_M 0x200
#define SR_Q 0x100
#define SR_S 2
#define SH2_LEVEL(s) ((s)->sr >> 4 & 15)
int sh2_init(void);
void sh2_reset(Sh2 *s);
int sh2_run(Sh2 *s, int cycles);          /* returns the cycles done */
int sh2_interpret(Sh2 *s, int cycles);
int sh2_spins(Sh2 *s), sh2_still(Sh2 *s); void sh2_spun(Sh2 *s); void sh2_rests(Sh2 *s, int cycles); int sh2_again(Sh2 *s); void sh2_restless(void);
void sh2_step(Sh2 *s);                    /* one instruction with what is in its slot */
void sh2_take_irq(Sh2 *s);
void sh2_irq(Sh2 *s);                     /* looks again who wants something */
void sh2_map(Sh2 *s, u32 at, void *mem, u32 size, int mode);   /* 1: read, 2: write */
static inline u32 sh2_now(Sh2 *s) { return s->done + (s->slice - s->left - s->hold); }
static inline void sh2_back(Sh2 *s, int k) { s->done -= k; s->frt_at -= k; s->wdt_at -= k; }      /* the last k cycles were for nothing: they come once more, and its clocks do not see it */
u32 sh2_r8(Sh2 *s, u32 a), sh2_r16(Sh2 *s, u32 a), sh2_r32(Sh2 *s, u32 a);
void sh2_w8(Sh2 *s, u32 a, u32 v), sh2_w16(Sh2 *s, u32 a, u32 v), sh2_w32(Sh2 *s, u32 a, u32 v);
void sh2_dma(Sh2 *s, int c);              /* goes on with it if it can */
void sh2_timers(Sh2 *s);
void sh2_touch(u32 at, u32 n);            /* somebody else has written to the SDRAM */
void sh2_flush(void); int sh2_marked(Sh2 *s, u32 a, u32 v, int size);
/* mars.c */
u32 mars_sh_read(Sh2 *s, u32 a, int size); void mars_sh_write(Sh2 *s, u32 a, u32 v, int size);
int mars_beam(Sh2 *s, int left);          /* with so many cycles left: how many until the picture's state is another one */
int mars_dreq(Sh2 *s, int c);             /* what waits for this DMA channel, in units */
