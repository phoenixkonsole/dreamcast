/* The Z80 of the Mega Drive. (c) 2026 Pascal Papara, GPL v2 or later */
#pragma once
#include "types.h"
typedef struct {
	union { u16 w; struct { u8 l, h; } b; } bc, de, hl, ix, iy, wz;
	u8 a, f, i, r, r7, iff1, iff2, im, halted, irq, after_ei;
	u16 sp, pc, af2, bc2, de2, hl2;
	int left, quiet;        /* quiet: so many cycles what z80_read() gave last stays the same */
} Z80;
extern Z80 z80;
extern u8 z80_ram[0x2000 + 32];
void z80_reset(void);
int z80_run(int cycles);        /* returns the cycles that were too many */
u32 z80_read(u32 a);            /* 0x2000 and above, given by the machine; it may take from z80.left */
void z80_write(u32 a, u32 v);
