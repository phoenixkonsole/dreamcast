/* The recompiler for the SH-2, what sh2jit.c and sh2jit_asm.S share. The SH-4 knows every instruction of the SH-2, so most stay what
 * they are with other registers; the work is in the memory.
 *
 *   r0, r1    free                    r2..r9    R0..R7 of the SH-2
 *   r10, r11  what makes an address one of this machine, for up to two base registers
 *   r12       Sh2.map                 r13       cycles left
 *   r14       the context + 32: R8..R15, PR, GBR, T, SR, table for jumps, two words for passing, cycles
 *   T, M, Q, MACH, MACL   as on the SH-2 */
#define JS_PR    32          /* from r14 */
#define JS_GBR   36
#define JS_T     40
#define JS_SR    44
#define JS_HASH  48
#define JS_TMP   52
#define JS_LEFT  60
#define JS_MACH  64
#define JS_PC    72
#define JS_LEVEL 88
#define JS_TIME   0          /* cycles are up, or no code for this address */
#define JS_INTERP 1          /* the interpreter has to do the next instruction */
#define JS_LINK   2          /* a jump that is not linked yet, Sh2.pc: where its record is */
#define JS_IDLE   3          /* waits for somebody else */
#ifndef __ASSEMBLER__
extern struct Sh2JitStats { int blocks, guest, host, flushes, killed, stepped, enters, idle; } sh2_stats;
int sh2_is_code(unsigned long pc); int sh2_soft(const void *host, int n); void *sh2_code_base(void); void sh2_dump(int at, int n);
extern int sh2_exact;                            /* for the test: loops that wait are not cut short */
#endif
