/* GPL v2 or newer, like the rest of Yabause.
 *
 * A Saturn program that has lost its way reads longs at odd addresses: the second processor of Dragon Ball Z waits in a loop that is
 * loaded over, and runs on into what is there now. The Saturn takes an exception, and the program goes on when the processor is started
 * again. A Dreamcast would take one as well, but in the emulator, and stop. So what cannot be done is done at the address below. This
 * costs nothing as long as all is well. Flycast has no such exception: tests/jit.c calls odd_step() itself. */
#include <kos.h>
#include "saturn.h"
int odd_accesses;
/* one load or store of 16 or 32 bits. 0: it is something else, or its address was right and that was not the matter */
static int moved(irq_context_t *c, u16 op, int always) {
	u32 *r = c->r, *n = r + (op >> 8 & 15), *m = r + (op >> 4 & 15), *reg, a; int size = op & 1 ? 2 : 4, store = 0;
	switch (op >> 12) {
	case 0: if ((op & 15) == 5 || (op & 15) == 6) { store = 1; a = *n + r[0]; reg = m; } else if ((op & 15) == 13 || (op & 15) == 14) { a = *m + r[0]; reg = n; } else return 0; break;
	case 1: store = 1; size = 4; a = *n + (op & 15) * 4; reg = m; break;
	case 5: size = 4; a = *m + (op & 15) * 4; reg = n; break;
	case 2: if ((op & 15) != 1 && (op & 15) != 2 && (op & 15) != 5 && (op & 15) != 6) return 0; store = 1; a = *n - (op & 4 ? size : 0); reg = m; break;
	case 6: if ((op & 15) != 1 && (op & 15) != 2 && (op & 15) != 5 && (op & 15) != 6) return 0; a = *m; reg = n; break;
	case 8: if ((op >> 8 & 15) != 1 && (op >> 8 & 15) != 5) return 0; size = 2; store = !(op & 0x400); a = *m + (op & 15) * 2; reg = r; break;
	case 12: { const int k = op >> 8 & 15; if (k != 1 && k != 2 && k != 5 && k != 6) return 0; size = k & 1 ? 2 : 4; store = k < 4; a = c->gbr + (op & 255) * size; reg = r; break; }
	default: return 0;
	}
	if (!always && !(a & (size - 1))) return 0;
	const u32 at = a & -size, v = *reg;
	if (op >> 12 == 2 && op & 4) *n = a;
	if (op >> 12 == 6 && op & 4) *m = a + size;
	if (store) { if (size == 2) *(volatile u16 *)at = v; else *(volatile u32 *)at = v; } else *reg = size == 2 ? (u32)*(volatile s16 *)at : *(volatile u32 *)at;
	return 1;
}
/* The instruction at the PC, or that behind the branch there: then the branch has not been taken yet */
int odd_step(irq_context_t *c, int always) {
	const u32 pc = c->pc; if (pc & 1) return 0;
	const u16 op = *(u16 *)pc, next = ((u16 *)pc)[1]; u32 to = pc + 4, pr = c->pr; const u32 reg = c->r[op >> 8 & 15];
	if (moved(c, op, always)) { c->pc = pc + 2; return 1; }
	if (op >> 13 == 5) { to += (s32)((u32)op << 20) >> 19; if (op & 0x1000) pr = pc + 4; }
	else if (op >> 8 == 0x8D || op >> 8 == 0x8F) { if ((c->sr & 1) == (op >> 8 == 0x8D)) to += (s8)op * 2; }
	else if ((op & 0xF0DF) == 0x400B) { to = reg; if (!(op & 0x20)) pr = pc + 4; }
	else if ((op & 0xF0DF) == 0x0003) { to += reg; if (!(op & 0x20)) pr = pc + 4; }
	else if (op == 0x000B) to = pr;
	else return 0;
	if (!moved(c, next, always)) return 0;
	c->pc = to; c->pr = pr; return 1;
}
static void odd(irq_t code, irq_context_t *c, void *data) {
	odd_accesses++;
	if (odd_step(c, 0)) return;
	dbgio_printf("address error %x at %08lx PR %08lx: %04x\n", (int)code, (long)c->pc, (long)c->pr, c->pc & 1 ? 0 : *(u16 *)c->pc);
	arch_panic("address error");
}
void odd_start(void) { irq_set_handler(EXC_DATA_ADDRESS_READ, odd, NULL); irq_set_handler(EXC_DATA_ADDRESS_WRITE, odd, NULL); }
