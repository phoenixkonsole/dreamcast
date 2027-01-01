/* The decoder for films of the PS2 is not there: programs that wait for it get grey pictures instead of waiting forever.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "ps2.h"
static u32 ctrl, cmd;
void dma_ipu(void);
void ipu_reset(void) { ctrl = cmd = 0; }
void ipu_data(const u32 *p, u32 qwords) { (void)p; (void)qwords; }
u32 ipu_read(u32 a) { switch (a & 0xF0) { case 0: return cmd; case 0x10: return ctrl & ~0x80000000u; } return 0; }
void ipu_write(u32 a, u32 v) { if ((a & 0xF0) == 0) { cmd = v; intc_raise(INTC_IPU); dma_ipu(); } else if ((a & 0xF0) == 0x10) ctrl = v; }
u32 ipu_out(u32 *to, u32 qwords) { memset(to, 0x80, qwords * 16); return qwords; }
