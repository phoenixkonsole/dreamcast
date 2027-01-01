/* What translated code, its way in and out (jit_asm.S) and the translator know of each other. (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef JIT_H
#define JIT_H
#define J_SHIFT 0x90                                /* << 24: from an address of the GameCube to where the MMU has the memory: 0x80000000 is at 0x10000000 */
#define J_HASH 13
/* places in Cpu. GBR points to G_BASE */
#define C_F 128
#define C_P1 384
#define G_BASE 512
#define G_CR 0
#define G_LR 8
#define G_CTR 12
#define G_CA 16
#define G_XER 20
#define G_SINGLE 24
#define G_PAIR 28
#define G_MSR 32
#define G_WAIT 36
#define G_PC 40
#define G_NPC 44
#define G_LEFT 48
#ifndef __ASSEMBLER__
extern struct JitStats { u32 blocks, bytes, flushes, faults, retags, steps, variants, natives; } jit_stats;
#endif
#endif
