/* The recompiler for the 68000, what m68kjit.c and m68kjit_asm.S share.
 *
 *   r0..r3    free, r1 and r3 survive the functions for the memory
 *   r4..r9    hold registers of the 68000, each change is written to the context, too
 *   r10       &cpu->flag_C        r11  cpu->map        r12  table for jumps whose target is not known
 *   r13       cycles left         r14  cpu, the registers come first */
#define L68_TIME   0       /* cycles are up, or no code for this address */
#define L68_INTERP 1       /* the interpreter has to do the next instruction */
#define L68_LINK   2       /* a jump that is not linked yet */
#define L68_BIAS   0x100000        /* taken from the cycles to stop soon */
#define L68_IO     52              /* CycleIO seen from flag_C */
#define L68_MAP    68              /* map seen from flag_C */
#define H68        11      /* log2 of the entries of the table for jumps */
#ifndef __ASSEMBLER__
extern int m68k_exact;                           /* for the test: keep every flag */
extern int m68k_nap;                             /* loops that wait give away their time */
extern int m68k_moving;                          /* the cartridge changes its banks */
extern u8 m68k_pages[];
extern unsigned m68k_port; extern int (*m68k_port_to)(unsigned v);      /* an address programs write thousands of words to, and who takes them. Gives 0: the usual way */
extern struct M68kStream { u16 *to; int left; } m68k_stream;           /* the next ones of them only have to be put there */
void m68k_flush(c68k_struc *c);
int m68k_stop(c68k_struc *c);
void m68k_moved(c68k_struc *c, int page);
int m68k_interpret(c68k_struc *c, int cycles);
extern u32 m68k_time;
extern struct M68kJitStats { int blocks, guest, host, flushes, interpreted, enters, why[4]; } m68k_stats[2];
#endif
