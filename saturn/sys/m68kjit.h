/* The recompiler for the 68000, what m68kjit.c and m68kjit_asm.S share.
 *
 *   r0..r3    free, r1 and r3 survive the functions for the memory
 *   r4..r9    hold registers of the 68000, each change is written to the context, too
 *   r10       &C68K.flag_C        r11  0xFFF80000, tests whether an address is in sound RAM
 *   r12       sound RAM           r13  cycles left           r14  &C68K, the registers come first */
#define L68_TIME   0       /* cycles are up, or no code for this address */
#define L68_INTERP 1       /* the interpreter has to do the next instruction */
#define L68_LINK   2       /* a jump that is not linked yet */
#define L68_HUNT   3       /* a long jump back while somebody waits for one, see scsp.c */
#define L68_BIAS   0x100000        /* taken from the cycles when a write has changed translated code */
#define H68        10      /* log2 of the entries of the table for jumps whose target is not known */
#ifndef __ASSEMBLER__
extern unsigned char m68k_code[0x80000 / 16];    /* a bit for each word of sound RAM: has been translated */
extern int m68k_exact;                           /* for the test: keep every flag */
int m68k_step(void);
int m68k_run(int cycles);                        /* like C68k_Exec */
void m68k_flush(void);
void m68k_code_written(unsigned long a);
extern struct M68kJitStats { int blocks, guest, host, flushes, interpreted, enters, why[4], kept; } m68k_stats;
#endif
