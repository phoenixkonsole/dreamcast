/* The sound processor of the Xbox (MCPX APU): up to 256 voices. So far only what programs wait for when they start it.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include "krnl.h"
static u32 small[0x400]; 
void apu_reset(void) { memset(small, 0, sizeof small); }
int apu_irq(void) { return 0; }
void apu_poll(void) { }
u32 apu_read(u32 a, int n) { (void)n; if (a == 0x200C) return (u32)(now_us() * 48 / 1000); if (a == 0x20010) return 0x80; if (a >= 0x2000 && a < 0x3000) return small[(a - 0x2000) >> 2]; if (a < 0x2000) return a == 0x1000 ? 0 : small[a >> 2 & 0x3FF]; return 0; }
void apu_write(u32 a, u32 v, int n) { if (n != 4) return; if (a == 0x1000) return; if (a >= 0x2000 && a < 0x3000) small[(a - 0x2000) >> 2] = v; }
