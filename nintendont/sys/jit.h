/* The recompiler, see jit.c. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef JIT_H
#define JIT_H
/* seen from cpu.lo, see n64.h */
#define C_LO 64                         /* where it is */
#define C_HI 192
#define C_ODD 320                       /* the odd registers of the FPU */
#define C_MISC 448                      /* cpu.mlo: pc, left and so on follow */
#define C_PC (C_MISC + 16)
#define C_NPC (C_MISC + 20)
#define C_LEFT (C_MISC + 24)
#define C_FCC (C_MISC + 28)
#define C_FCR (C_MISC + 40)
#define C_HOLD (C_MISC + 32)             /* a place for the recompiler */
#define C_HOLD2 (C_MISC + 36)
#define J_HASH 13                       /* 2 ^ this many places in the table of blocks */
#ifdef __linux__
#define JIT_DN 0                        /* FPSCR >> 16 of translated programs with 32 bits: tiny numbers count as 0 on the console */
#else
#define JIT_DN 4
#endif
#define J_SHIFT 0x90                    /* the memory of the N64 is at its address + this << 24 */
#endif
