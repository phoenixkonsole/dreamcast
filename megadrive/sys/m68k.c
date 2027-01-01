/* Runs the interpreter C68K (engine/yabause/c68k, GPL v2 or later) for the main and the sub processor. */
#include <string.h>
#include "m68k.h"
#include "m68kcyc.inc"
#include "m68kmac.inc"
c68k_struc cpu_main, cpu_sub; u8 m68k_code[MEMORY / 16];
#ifdef M68K_JIT
#include "m68kjit.h"
#endif

int m68k_interpret(c68k_struc *cpu, int cycle) {
	static void *JumpTable[0x10000]; static int ready;
	c68k_struc *CPU = cpu; pointer PC; s32 CCnt; u32 Opcode;
	if (!ready) {
		u32 i, j;
		#include "c68k_ini.inc"
		ready = 1;
	}
	if (cycle <= 0) return 0;
	PC = CPU->PC;
	CPU->CycleToDo = CCnt = cycle;
	CPU->CycleSup = 0;
	CPU->Status |= C68K_RUNNING;
	CHECK_INT
	if (CPU->Status & (C68K_HALTED | C68K_WAITING)) { CPU->Status &= ~C68K_RUNNING; CPU->PC = PC; return cycle; }
	NEXT
	#include "c68k_op0.inc"
	#include "c68k_op1.inc"
	#include "c68k_op2.inc"
	#include "c68k_op3.inc"
	#include "c68k_op4.inc"
	#include "c68k_op5.inc"
	#include "c68k_op6.inc"
	#include "c68k_op7.inc"
	#include "c68k_op8.inc"
	#include "c68k_op9.inc"
OP_0xA000:                                       /* the rebuilt firmware lives here */
	PRE_IO
	CPU->PC = PC;
	if (CPU->hle && CPU->hle((u32)(PC - 2 - CPU->BasePC) & 0xFFFFFF, Opcode)) { PC = CPU->PC; POST_IO RET(HLE_CYCLES(Opcode)) }
	{
		u32 res;
		PC -= 2;
		if (!CPU->flag_S) { res = CPU->USP; CPU->USP = CPU->A[7]; CPU->A[7] = res; }
		CCnt -= c68k_exception_cycle_table[C68K_1010_EX];
		PRE_IO
		PUSH_32_F((u32)(PC - CPU->BasePC))
		PUSH_16_F(GET_SR)
		CPU->flag_S = C68K_SR_S;
		READ_LONG_F(C68K_1010_EX * 4, PC)
		SET_PC(PC)
		POST_IO
	}
	RET(4)
	#include "c68k_opB.inc"
	#include "c68k_opC.inc"
	#include "c68k_opD.inc"
	#include "c68k_opE.inc"
	#include "c68k_opF.inc"
C68k_Exec_End:
	if (!(CPU->Status & (C68K_HALTED | C68K_WAITING)) || CPU->IRQLine) { CHECK_INT }
	if ((CCnt += CPU->CycleSup) > 0) { CPU->CycleSup = 0; NEXT; }
C68k_Exec_Really_End:
	CPU->Status &= ~C68K_RUNNING;
	CPU->PC = PC;
	return CPU->CycleToDo - CCnt;
}
static s32 no_ack(s32 level) { return C68K_INT_ACK_AUTOVECTOR; }
static void nothing(void) { }
static u32 no_read(u32 a) { return 0; }
static void no_write(u32 a, u32 v) { }
void m68k_init(c68k_struc *c) {
	memset(c, 0, sizeof *c);
	c->Read_Byte = c->Read_Word = no_read; c->Write_Byte = c->Write_Word = no_write;
	c->Interrupt_CallBack = no_ack; c->Reset_CallBack = nothing;
}
void m68k_set_pc(c68k_struc *CPU, u32 pc) { pointer PC; pc &= 0xFFFFFF; SET_PC(pc) CPU->PC = PC; }
void m68k_reset(c68k_struc *c) {
	memset(c, 0, offsetof(c68k_struc, map));
	c->flag_notZ = 1; c->flag_I = 7; c->flag_S = C68K_SR_S;
	c->A[7] = m68k_read32(c, 0); m68k_set_pc(c, m68k_read32(c, 4));
}
void m68k_irq(c68k_struc *c, int level) {
	c->IRQLine = level;
	if (!level) return;
	if (level == 7 || level > (s32)c->flag_I) {
		c->Status &= ~(C68K_HALTED | C68K_WAITING);
#ifdef M68K_JIT
		if (m68k_stop(c)) return;
#endif
	}
	if (c->Status & C68K_RUNNING) { c->CycleSup += c->CycleIO; c->CycleIO = 0; }
}
static u16 nowhere[0x8000];
void m68k_map(c68k_struc *c, int first, int last, void *mem, int mode) {
	for (int i = first; i <= last; i++) {
		u8 *p = mem ? (u8 *)mem + ((i - first) << 16) : NULL;
		if (mode & 1) {
#ifdef M68K_JIT
			if (p != c->map[i].rd) m68k_moved(c, i);
#endif
			c->map[i].rd = p; c->Fetch[i] = (pointer)(p ? p : (u8 *)nowhere) - ((pointer)i << 16);
		}
		if (mode & 2) {
#ifdef M68K_JIT
			u32 at = p - md_memory; if (p && at < MEMORY && m68k_pages[at >> 16]) p++;
#endif
			c->map[i].wr = p;
		}
	}
}
u32 m68k_sr(c68k_struc *CPU) { return GET_SR; }
u32 m68k_read16(c68k_struc *CPU, u32 a) { return C68K_RW(a) & 0xFFFF; }
u32 m68k_read8(c68k_struc *CPU, u32 a) { return C68K_RB(a) & 0xFF; }
void m68k_write16(c68k_struc *CPU, u32 a, u32 v) { C68K_WW(a, v); }
void m68k_write8(c68k_struc *CPU, u32 a, u32 v) { C68K_WB(a, v); }
#ifndef M68K_JIT
int m68k_run(c68k_struc *c, int cycles) { return m68k_interpret(c, cycles); }
void m68k_code_written(u32 at) { }
void m68k_touch(void *host, u32 n) { }
#endif
