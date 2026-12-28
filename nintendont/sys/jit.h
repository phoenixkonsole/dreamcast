/* The recompiler, see jit.c. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef JIT_H
#define JIT_H
#define C_MISC 512                      /* where cpu.mlo is: pc, left and so on follow */
#define C_PC (C_MISC + 16)
#define C_NPC (C_MISC + 20)
#define C_LEFT (C_MISC + 24)
#define C_FCC (C_MISC + 28)
#define C_HOLD (C_MISC + 32)             /* a place for the recompiler */
#define J_HASH 12                       /* 2 ^ this many places in the table of blocks */
#define J_SHIFT 0x90                    /* the memory of the N64 is at its address + this << 24 */
#endif
