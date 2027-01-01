/* The recompiler for the 68000, what m68kjit.c and m68kjit_asm.S share.
 *
 *   r0..r3    free, r1 and r3 survive the functions for the memory
 *   r4..r9    hold registers of the 68000, each change is written to the context, too
 *   r10       &C68K.flag_C        r11  0xFFE00000, tests whether an address is in the memory
 *   r12       the memory          r13  cycles left           r14  &C68K, the registers come first */
#define L68_TIME   0       /* cycles are up, or no code for this address */
#define L68_INTERP 1       /* the interpreter has to do the next instruction */
#define L68_LINK   2       /* a jump that is not linked yet */
#define L68_WAIT   3       /* a loop that only looks at something */
#define H68        10      /* log2 of the entries of the table for jumps whose target is not known */
#ifndef __ASSEMBLER__
extern int m68k_exact;                           /* for the test: keep every flag */
extern int m68k_state;                           /* 0: does not run now */
int m68k_run(int cycles);                        /* like C68k_Exec */
void m68k_interrupt(void);                       /* look for interrupts soon */
void m68k_stop(void);                            /* end this slice */
int m68k_left(void);                             /* cycles left while it runs */
void m68k_flush(void);
extern struct M68kJitStats { int blocks, guest, host, flushes, interpreted, enters, why[4]; } m68k_stats;
#endif
