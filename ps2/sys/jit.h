/* The recompiler, see jit.c. (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef JIT_H
#define JIT_H
/* seen from cpu.lo, see ps2.h; the registers of the FPU lie before it */
#define C_F (-128)
#define C_HI 128
#define C_MLO 256
#define C_MHI 272
#define C_PC 288
#define C_LEFT 292
#define C_ACC 300
#define C_CC 308
#define C_HOLD 312
#define C_UP 320
#define J_HASH 12                       /* 2 ^ this many places in the table of blocks */
#endif
