/* The two 68000: the interpreter C68K of Stephane Dallongeville with a map of the memory for each processor.
 * The words of all memories are kept in the order of the host, so the byte at address a is at a ^ 1. GPL v2 or later. */
#pragma once
#include "types.h"
#define FASTCALL
#define BYTE_OFF 0
#define WORD_OFF 0
#define UNUSED __attribute__((unused))
typedef uintptr_t pointer;
#define C68K_FETCH_SFT 16
#define C68K_FETCH_MASK 255
#define C68K_SR_C_SFT 8
#define C68K_SR_V_SFT 7
#define C68K_SR_Z_SFT 0
#define C68K_SR_N_SFT 7
#define C68K_SR_X_SFT 8
#define C68K_SR_S_SFT 13
#define C68K_SR_C (1 << 8)
#define C68K_SR_V (1 << 7)
#define C68K_SR_Z 0
#define C68K_SR_N (1 << 7)
#define C68K_SR_X (1 << 8)
#define C68K_SR_S (1 << 13)
#define C68K_CCR_MASK 0x1F
#define C68K_SR_MASK 0x271F
#define C68K_ILLEGAL_INSTRUCTION_EX 4
#define C68K_ZERO_DIVIDE_EX 5
#define C68K_CHK_EX 6
#define C68K_TRAPV_EX 7
#define C68K_PRIVILEGE_VIOLATION_EX 8
#define C68K_TRACE_EX 9
#define C68K_1010_EX 10
#define C68K_1111_EX 11
#define C68K_INTERRUPT_AUTOVECTOR_EX 24
#define C68K_TRAP_BASE_EX 32
#define C68K_INT_ACK_AUTOVECTOR -1
#define C68K_RUNNING 1
#define C68K_HALTED 2
#define C68K_WAITING 4
#define C68K_FAULTED 0x40

typedef struct {
	u32 D[8], A[8];                          /* these first, see m68kjit_asm.S */
	u32 flag_C, flag_V, flag_notZ, flag_N, flag_X, flag_I, flag_S, USP;
	pointer PC, BasePC;
	u32 Status; s32 IRQLine, CycleToDo, CycleIO, CycleSup;
	u32 nap;                                 /* 1: a loop that only waits, the rest of its time was given away */
	s32 before;                              /* cycles done before CycleToDo began to count */
	struct { u8 *rd, *wr; } map[256];        /* memory of each 64 KB, NULL: ask the functions. wr + 1: translated programs lie there */
	pointer Fetch[256];
	u32 (*Read_Byte)(u32 a), (*Read_Word)(u32 a);
	void (*Write_Byte)(u32 a, u32 v), (*Write_Word)(u32 a, u32 v);
	s32 (*Interrupt_CallBack)(s32 level);
	void (*Reset_CallBack)(void);
	int (*hle)(u32 pc, u32 op);              /* 0xA...: 1 when it was a call of the rebuilt firmware */
} c68k_struc;

#define MEMORY 0xD0000
extern u8 md_memory[MEMORY], m68k_code[MEMORY / 16];     /* a bit for each word: has been translated */
extern c68k_struc cpu_main, cpu_sub;
void m68k_code_written(u32 at);                /* at: place in md_memory */
void m68k_touch(void *host, u32 n);            /* somebody else has written there */
static inline void m68k_check(u8 *host) { u32 at = host - md_memory; if (at < MEMORY && m68k_code[at >> 4] >> (at >> 1 & 7) & 1) m68k_code_written(at); }
void m68k_init(c68k_struc *c);
void m68k_reset(c68k_struc *c);
int m68k_run(c68k_struc *c, int cycles);       /* returns the cycles done */
int m68k_interpret(c68k_struc *c, int cycles);      /* the same, one instruction after the other */
void m68k_irq(c68k_struc *c, int level);
void m68k_map(c68k_struc *c, int first, int last, void *mem, int mode);   /* pages; mode 1: read, 2: write; the memory repeats after its size */
void m68k_set_pc(c68k_struc *c, u32 pc);
static inline u32 m68k_pc(c68k_struc *c) { return (u32)(c->PC - c->BasePC) & 0xFFFFFF; }
static inline int m68k_done(c68k_struc *c) { return c->Status & C68K_RUNNING ? c->before + c->CycleToDo - (c->CycleIO + c->CycleSup) : 0; }
static inline int m68k_left(c68k_struc *c) { return c->Status & C68K_RUNNING ? c->CycleIO : 0; }
static inline void m68k_take(c68k_struc *c, int n) { if (c->Status & C68K_RUNNING) c->CycleIO -= n; }
u32 m68k_sr(c68k_struc *c);
#define HLE_CYCLES(op) ((op) == 0xA085 || (op) == 0xA083 ? 240 : 40)     /* the original keeps all registers and looks into a table */
u32 m68k_read16(c68k_struc *c, u32 a);
u32 m68k_read8(c68k_struc *c, u32 a);
void m68k_write16(c68k_struc *c, u32 a, u32 v);
void m68k_write8(c68k_struc *c, u32 a, u32 v);
static inline u32 m68k_read32(c68k_struc *c, u32 a) { return m68k_read16(c, a) << 16 | m68k_read16(c, a + 2); }
static inline void m68k_write32(c68k_struc *c, u32 a, u32 v) { m68k_write16(c, a, v >> 16); m68k_write16(c, a + 2, v & 0xFFFF); }
