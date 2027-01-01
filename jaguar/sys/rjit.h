/* The recompiler for GPU and DSP: what rjit.c and rjit_asm.S share.
 *
 * While translated code runs:
 *   r0..r3          free
 *   r4 r5 r6 r12    registers of the processor, as rjit.c likes; each is written to memory at once
 *   r7              the value that Z and N come from, when no register has it any more
 *   r8              &p->left: what follows it in Risc has short offsets
 *   r9              0xFFE00003: an address without these bits is a long in main memory
 *   r10             jag_ram
 *   r11             cycles left
 *   r13, r14        registers 0 and 16 of the bank in use
 */
#define RJ_LEFT 256
#define RJ_PC   4
#define RJ_FZ   8
#define RJ_FN   12
#define RJ_FC   16
#define RJ_BANK 20
#define RJ_REMAIN 40
#define RJ_DIVC 44
#define RJ_HI   48
#define RJ_MOD  52
#define RJ_ACC  56
#define COST_LOAD 4
#define COST_STORE 2
#ifndef __ASSEMBLER__
#include "jag.h"
extern struct RjStats { u32 blocks, bytes, flushes, revived, kills, stepped, enters, gone, moves, circles; } rj_stats;
extern u8 gpu_ram[], dsp_ram[], cpu_code[];
#endif
