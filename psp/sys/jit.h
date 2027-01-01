/* Where things lie, for jit.c and jit_asm.S. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef JIT_H
#define JIT_H
#define C_LOW 132                                   /* r14: register 1 */
#define C_HIGH 196                                  /* r13: register 17 */
#define C_LO 256
#define C_HI 260
#define C_PC 264
#define C_FCC 268
#define C_LEFT 272
#define C_HOLD 280
#define C_VCC 288
#define C_VS 292
#define C_V 320
#define J_HASH 13
#endif
