/* Numbers that jit.c and jit_asm.S share: r13 in translated code is cpu + 64. (c) 2026 Pascal Papara. GPL v3 or later. */
#define C_FN 0
#define C_FZ 4
#define C_FC 8
#define C_FV 12
#define C_THUMB 16
#define C_LEFT 20
#define C_BIAS 24
#define C_TMP 28
#define C_Q 32
#define C_MODE 36
#define C_IRQOFF 40
#define C_NINE 52
#define C_COPY 56
#define C_PLACES 60
#define J_HASH 12                       /* entries of the table of jumps, for each processor */
#define J_SLOW 12                       /* of that of accesses to devices */
