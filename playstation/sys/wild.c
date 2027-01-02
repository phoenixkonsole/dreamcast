/* Reads, writes and jumps of a program to where nothing is. Part of the PlayStation emulator, GPL v2 or later. */
#include <kos.h>
#include <libpcsxcore/lightrec/mem.h>
#include "playstation.h"
void *lightrec_way_out(uint32_t pc);

/* Compiled code reads and writes the PlayStation's memory itself. A program that follows a wild pointer leaves what is mapped: there
 * nothing is written, and 0 is read. The instruction (also one in a delay slot) is done here, and the program goes on. */
unsigned wild_count; uint32_t wild_where, wild_address;
static bool wild_step(irq_context_t *x, uint16_t c, uint32_t address)
{
	const unsigned n = c >> 8 & 15, m = c >> 4 & 15, low = c & 15;
	uint32_t *const r = x->r;
	(void)address;
	switch (c >> 12) {
	case 0:
		if (low >= 4 && low <= 6) return true;                         /* mov.x Rm,@(R0,Rn) */
		if (low >= 12 && low <= 14) { r[n] = 0; return true; }         /* mov.x @(R0,Rm),Rn */
		return false;
	case 1: return true;                                                   /* mov.l Rm,@(d,Rn) */
	case 2:
		if (low < 3) return true;
		if (low >= 4 && low <= 6) { r[n] -= 1 << (low - 4); return true; }
		return false;
	case 5: r[n] = 0; return true;                                         /* mov.l @(d,Rm),Rn */
	case 6:
		if (low < 3) { r[n] = 0; return true; }
		if (low >= 4 && low <= 6) { if (n != m) r[m] += 1 << (low - 4); r[n] = 0; return true; }
		return false;
	case 8:
		if (n < 2) return true;
		if (n == 4 || n == 5) { r[0] = 0; return true; }
		return false;
	case 15:
		if (low == 7 || low == 10) return true;
		if (low == 11) { r[n] -= 4; return true; }
		if (low == 6 || low == 8) { ((uint32_t *)x->fr)[n] = 0; return true; }
		if (low == 9) { r[m] += 4; ((uint32_t *)x->fr)[n] = 0; return true; }
		return false;
	}
	return false;
}

static void wild(irq_t code, irq_context_t *x, void *data)
{
	const uint32_t pc = x->pc, address = *(volatile uint32_t *)0xff00000c;
	(void)data;
	if (pc - (uint32_t)code_buffer < CODE_BUFFER_SIZE) {
		const uint16_t c = *(uint16_t *)pc; const int32_t d8 = (int8_t)c * 2, d12 = (int32_t)((uint32_t)c << 20) >> 19;
		const unsigned n = c >> 8 & 15;
		uint32_t to = 0, pr = x->pr;
		if ((c & 0xf000) == 0xa000) to = pc + 4 + d12;
		else if ((c & 0xf000) == 0xb000) { to = pc + 4 + d12; pr = pc + 4; }
		else if ((c & 0xff00) == 0x8d00) to = (x->sr & 1) ? pc + 4 + d8 : pc + 4;
		else if ((c & 0xff00) == 0x8f00) to = (x->sr & 1) ? pc + 4 : pc + 4 + d8;
		else if ((c & 0xf0ff) == 0x402b) to = x->r[n];
		else if ((c & 0xf0ff) == 0x400b) { to = x->r[n]; pr = pc + 4; }
		else if ((c & 0xf0ff) == 0x0023) to = pc + 4 + x->r[n];
		else if ((c & 0xf0ff) == 0x0003) { to = pc + 4 + x->r[n]; pr = pc + 4; }
		else if (c == 0x000b) to = x->pr;
		if (wild_step(x, to ? *(uint16_t *)(pc + 2) : c, address)) {
			x->pc = to ? to : pc + 2; x->pr = pr;
			if (!wild_count++) { wild_where = pc; wild_address = address; }
			return;
		}
	}
	/* the program has jumped to somewhere. It ends like one that returns */
	if (pc < 0x20000000 || pc - (uint32_t)code_buffer < CODE_BUFFER_SIZE) {
		printf("PS wild jump: code %03x pc %08x\n", (unsigned)code, (unsigned)pc);
		x->r[8] = 0x80000000 | BIOS_HALT; x->r[1] = 0;               /* JIT_V0: the next PC, LIGHTREC_REG_CYCLE: none left */
		x->pc = (uint32_t)lightrec_way_out(0x80000000 | BIOS_HALT);
		return;
	}
	printf("PS fault: code %03x pc %08x pr %08x address %08x\n", (unsigned)code, (unsigned)pc, (unsigned)x->pr, (unsigned)address);
	for (int i = 0; i < 16; i++) printf("%08x%c", (unsigned)x->r[i], i % 8 == 7 ? '\n' : ' ');
	arch_panic("unhandled exception");
}

void wild_init(void)
{
	irq_set_handler(EXC_DTLB_MISS_READ, wild, NULL);
	irq_set_handler(EXC_DTLB_MISS_WRITE, wild, NULL);
	irq_set_handler(EXC_DTLB_PV_READ, wild, NULL);
	irq_set_handler(EXC_DTLB_PV_WRITE, wild, NULL);
	irq_set_handler(EXC_INITIAL_PAGE_WRITE, wild, NULL);
	irq_set_handler(EXC_DATA_ADDRESS_READ, wild, NULL);
	irq_set_handler(EXC_ILLEGAL_INSTR, wild, NULL);
	irq_set_handler(EXC_SLOT_ILLEGAL_INSTR, wild, NULL);
	irq_set_handler(EXC_DATA_ADDRESS_WRITE, wild, NULL);
}
