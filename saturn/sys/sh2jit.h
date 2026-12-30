/* The SH-2 recompiler: what sh2jit.c and sh2jit_asm.S share.
 *
 * While translated code runs:
 *   r0, r1    free
 *   r2..r8    R0..R6 of the Saturn's processor
 *   r9        host address of a base register whose range has been checked (inside a block)
 *   r10       -0x06000000: makes an address in high work RAM an offset
 *   r11       0xFFF00000: tests such an offset
 *   r12       high work RAM
 *   r13       cycles left
 *   r14       &regs.R[7]: R7..R15, PR, GBR, T, two temporary words and PC with short offsets
 *   T, M, Q, MACH, MACL   as on the Saturn. T is saved to jT where it would get lost and somebody needs it.
 */
#define J_REGS   28          /* r14 = context + this */
#define J_FLAGS  0x60000     /* r14 + this + (offset >> 8): which 256 bytes of high work RAM hold or adjoin translated code */
#define J_FINE   0x1000      /* from those marks: a bit for every 32 bytes with translated code */
#define J_DVSR   0x180B8     /* onchip.DVSR and what follows */
#define J_TIER   0x18092
#define J_CACHE  0x185C4     /* DataArray, the cache as memory */
#define J_PR     36          /* from r14 */
#define J_T      44
#define J_COND   48
#define J_TMP    52
#define J_PC     56
#define J_SR     60
#define J_MACH   68
#define J_MACL   72
#define J_REASON 76          /* jit[0]: why the code was left */
#define J_INFO   80          /* jit[1] */
#define CD_HIRQ  6           /* in Cs2Area */
#define CD_CR1   10
#define CD_FLAGS 492         /* isonesectorstored, isdiskchanged, isbufferfull */
#define J_HASH   13          /* log2 of the entries of the table for indirect jumps */

#define LEAVE_TIME   0       /* cycles are up, or no code for this address */
#define LEAVE_INTERP 1       /* the interpreter has to do the next instruction */
#define LEAVE_DEOPT  2       /* a base register does not point to RAM, info: the block */
#define LEAVE_LINK   3       /* a jump that is not linked yet, info: its record */

#ifndef __ASSEMBLER__
typedef struct { int blocks, guest, host, idle, pointers, killed, deopts, naps, flushes, interpreted, again, revived, copied; } JitStats;
extern JitStats jit_stats;
void jit_flush(void);
extern u32 jit_line[3];                       /* where the last write to the memory of the VDP2 was: see _jit_wl. [2] has to be 0 in every new picture */
#endif
