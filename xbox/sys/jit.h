/* The recompiler: x86 into SH-4. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef JIT_H
#define JIT_H
#define C_FL 36
#define C_FLAGS 52
#define C_LOOK 56
#define C_LINK 60
#define TABLE 8192                                  /* entries of the table: address in the program, code for it */
#ifndef __ASSEMBLER__
#include "x.h"
int jit_start(u32 bytes);
void jit_go(void);                                  /* until cpu.look */
void jit_forget(u32 from, u32 n);                   /* the program has other code there */
int jit_is_code(u32 pc);
/* an access that failed: to a chip, or to an address that is no multiple of its size. Registers of the SH-4, in order; 1: done, go on behind it */
int jit_fault(u32 pc, u32 *r, u32 *fr, u32 address, int write);
extern struct Jit_stats { u32 blocks, bytes, flushes, faults, odd, found, steps; u32 by_op[512]; } jit_stats;
u32 jit_where(u32 pc);                               /* the block of the program that this code was made from, or 0 */
extern int jit_keep_empty; extern int jit_all_odd; extern int jit_all_flags;                           /* tests: flags count at the end of a block, too */
void jit_flush_icache(void *at, u32 n); void *jit_code_space(u32 n);    /* platform */
#endif
#endif
