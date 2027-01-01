/* The recompiler for the HuC6280, see jit.c. Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#ifndef JIT_H
#define JIT_H
#include "pce.h"
#ifdef DREAMCAST
/* the registers on the way between the interpreter and translated code, in the form both work with; the order is known to the assembler */
typedef struct { u32 a, x, y, nz; s32 left; u8 *zp; u32 c, v, s, p, pc; } JitRegs;
extern JitRegs J; extern int jit_on;
extern u8 *jit_ram[256];                       /* memory in banks that translated code comes from: writes must be looked at */
extern struct { u32 blocks, flushes, hits, bytes; } jit_stats;
int jit_init(void);
void jit_go(void);                             /* runs from J.pc as long as there is translated code */
void jit_flush(void);
void jit_banks(void);
void jit_loaded(int bank);
void jit_new(void);                            /* another program */
void jit_write(int bank, u32 a, u8 v);
static inline u8 *bank_for_writing(int b) { jit_loaded(b); return pce.bank_w[b]; }
int waits(const u8 *q, const u8 *end);
void jit_test(void);                           /* TEST_JIT=1, see jittest.c */
#else
static inline void jit_flush(void) { }
static inline void jit_new(void) { }
static inline u8 *bank_for_writing(int b) { return pce.bank_w[b]; }
#endif
#endif
