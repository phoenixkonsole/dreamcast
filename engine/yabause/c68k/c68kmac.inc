/*  Copyright 2003-2004 Stephane Dallongeville

    This file is part of Yabause.

    Yabause is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Yabause is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Yabause; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/

// internals core macros
/////////////////////////

#define LSL(A, C)       ((A) << (C))
#define LSR(A, C)       ((A) >> (C))

#define LSR_32(A, C)    ((C) < 32 ? (A) >> (C) : 0)
#define LSL_32(A, C)    ((C) < 32 ? (A) << (C) : 0)

#define ROL_8(A, C)     (LSL(A, C) | LSR(A, 8-(C)))
#if defined(C68K_JAGUAR) && !defined(C68K_GEN)
#include "c68k_jaguar.h"         /* jaguar/sys: its own memory */
#endif
/* Sound RAM without a call, everything else through the handlers */
#ifdef C68K_NEOGEO          /* the 68000 of the Neo Geo has its memory in neogeo/sys/mem.c */
extern u32 rd8(u32 a), rd16(u32 a); extern void wr8(u32 a, u32 v), wr16(u32 a, u32 v);
#define HUNT(D, N)
#define C68K_RB rd8
#define C68K_RW rd16
#define C68K_WB wr8
#define C68K_WW wr16
#elif !defined C68K_GEN && !defined C68K_JAGUAR
extern u8 *SoundRam;
extern u8 scsp_dirty[512];
/* the last values that were changed, see scsp.c */
extern u32 m68k_writes;
#ifdef DREAMCAST            /* the recompiler wants to know when translated words change */
extern u8 m68k_code[]; void m68k_code_written(unsigned long a);
#define C68K_CODE(a) if (m68k_code[(a) >> 4] >> ((a) >> 1 & 7) & 1) m68k_code_written(a)
#else
#define C68K_CODE(a)
#endif
#define HUNT(D, N) if ((s32)(D) < -20 && CPU->hunt) { CPU->hunt = 2; CCnt -= (N); goto C68k_Exec_Really_End; }
#define C68K_IN_RAM(A) (!((A) & 0xF80000))
/* where a waiting program looks, see scsp.c. Not inline: hundreds of instructions read, and few come here at all */
extern u8 *m68k_looks;
#define C68K_NOTE(a) if (__builtin_expect(m68k_looks != 0, 0) && C68K_IN_RAM(a)) m68k_looks[(a) >> 7 & 4095] |= 1 << ((a) >> 4 & 7)
static __attribute__((noinline, unused)) u32 C68K_RB(u32 a) { C68K_NOTE(a); return C68K_IN_RAM(a) ? SoundRam[(a & 0x7FFFF) ^ 1] : C68K.Read_Byte(a); }
static __attribute__((noinline, unused)) u32 C68K_RW(u32 a) { C68K_NOTE(a); return C68K_IN_RAM(a) ? *(u16 *)(SoundRam + (a & 0x7FFFE)) : C68K.Read_Word(a); }
static inline __attribute__((always_inline)) void C68K_WB(u32 a, u32 d) { if (C68K_IN_RAM(a)) { a &= 0x7FFFF;
	u8 *p = SoundRam + (a ^ 1); if (*p == (u8)d) return;
	m68k_writes += 8; *p = d; scsp_dirty[a >> 10] = 3; C68K_CODE(a); } else C68K.Write_Byte(a, d); }
static inline __attribute__((always_inline)) void C68K_WW(u32 a, u32 d) { if (C68K_IN_RAM(a)) { a &= 0x7FFFE;
	u16 *p = (u16 *)(SoundRam + a); int by = (s16)(d - *p); if (!by) return;
	struct M68kChange *c = m68k_change + (m68k_writes++ & 7); c->at = a; c->by = by;
	*p = d; scsp_dirty[a >> 10] = 3; C68K_CODE(a); } else C68K.Write_Word(a, d); }
#endif

#define ROL_9(A, C)     (LSL(A, C) | LSR(A, 9-(C)))
#define ROL_16(A, C)    (LSL(A, C) | LSR(A, 16-(C)))
#define ROL_17(A, C)    (LSL(A, C) | LSR(A, 17-(C)))
#define ROL_32(A, C)    (LSL_32(A, C) | LSR_32(A, 32-(C)))
#define ROL_33(A, C)    (LSL_32(A, C) | LSR_32(A, 33-(C)))

#define ROR_8(A, C)     (LSR(A, C) | LSL(A, 8-(C)))
#define ROR_9(A, C)     (LSR(A, C) | LSL(A, 9-(C)))
#define ROR_16(A, C)    (LSR(A, C) | LSL(A, 16-(C)))
#define ROR_17(A, C)    (LSR(A, C) | LSL(A, 17-(C)))
#define ROR_32(A, C)    (LSR_32(A, C) | LSL_32(A, 32-(C)))
#define ROR_33(A, C)    (LSR_32(A, C) | LSL_32(A, 33-(C)))


#ifdef TRACE_WITH_Q68
extern void TRACE(int,c68k_struc*,int,int);
#else
# define TRACE(a,b,c,d) /*nothing*/
#endif
#ifndef C68K_NO_JUMP_TABLE
#define NEXT                    \
    PRE_IO                      \
    Opcode = FETCH_WORD;        \
    PC += 2;                    \
    TRACE(PC, CPU, Opcode, CCnt); \
    goto *JumpTable[Opcode];
#else
#define NEXT                    \
    PRE_IO                      \
    Opcode = FETCH_WORD;        \
    PC += 2;                    \
    TRACE(PC, CPU, Opcode, CCnt); \
    goto SwitchTable;
#endif

#define RET(A)                  \
    CCnt -= (A);                \
    if (CCnt <= 0) goto C68k_Exec_End; \
    NEXT

#define SET_PC(A)               \
    CPU->BasePC = CPU->Fetch[((A) >> C68K_FETCH_SFT) & C68K_FETCH_MASK];    \
    CPU->BasePC -= (A) & 0xFF000000;    \
    PC = (A) + CPU->BasePC;

#define PRE_IO                  \
    CPU->CycleIO = CCnt;

#define POST_IO                 \
    CCnt = CPU->CycleIO;

#define READ_BYTE_F(A, D)           \
    D = C68K_RB(A) & 0xFF;

#define READ_WORD_F(A, D)           \
    D = C68K_RW(A) & 0xFFFF;

#ifdef C68K_BIG_ENDIAN
    #define READ_LONG_F(A, D)           \
    D = C68K_RW((A)) << 16;   \
    D |= C68K_RW((A) + 2) & 0xFFFF;

    #define READ_LONG_DEC_F(A, D)       \
    D = C68K_RW((A) + 2) & 0xFFFF;  \
    D |= C68K_RW((A)) << 16;
#else
    #define READ_LONG_F(A, D)               \
    D = C68K_RW((A)) << 16;          \
    D |= C68K_RW((A) + 2) & 0xFFFF;

    #define READ_LONG_DEC_F(A, D)           \
    D = C68K_RW((A) + 2) & 0xFFFF;   \
    D |= C68K_RW((A)) << 16;
#endif

#define READSX_BYTE_F(A, D)             \
    D = (s32)(s8)C68K_RB(A);

#define READSX_WORD_F(A, D)             \
    D = (s32)(s16)C68K_RW(A);
    
#ifdef C68K_BIG_ENDIAN
    #define READSX_LONG_F(A, D)         \
    D = C68K_RW((A)) << 16;   \
    D |= C68K_RW((A) + 2) & 0xFFFF;

    #define READSX_LONG_DEC_F(A, D)     \
    D = C68K_RW((A) + 2) & 0xFFFF;  \
    D |= C68K_RW((A)) << 16;
#else
    #define READSX_LONG_F(A, D)             \
    D = C68K_RW((A)) << 16;          \
    D |= C68K_RW((A) + 2) & 0xFFFF;

    #define READSX_LONG_DEC_F(A, D)         \
    D = C68K_RW((A) + 2) & 0xFFFF;   \
    D |= C68K_RW((A)) << 16;
#endif

#define WRITE_BYTE_F(A, D)      \
    C68K_WB(A, D);

#define WRITE_WORD_F(A, D)      \
    C68K_WW(A, D);

#ifdef C68K_BIG_ENDIAN
    #define WRITE_LONG_F(A, D)              \
    C68K_WW((A), (D) >> 16);     \
    C68K_WW((A) + 2, (D) & 0xFFFF);

    #define WRITE_LONG_DEC_F(A, D)          \
    C68K_WW((A) + 2, (D) & 0xFFFF);    \
    C68K_WW((A), (D) >> 16);
#else
    #define WRITE_LONG_F(A, D)              \
    C68K_WW((A), (D) >> 16);        \
    C68K_WW((A) + 2, (D) & 0xFFFF);

    #define WRITE_LONG_DEC_F(A, D)          \
    C68K_WW((A) + 2, (D) & 0xFFFF); \
    C68K_WW((A), (D) >> 16);
#endif

#if defined(C68K_JAGUAR) && !defined(C68K_GEN)     /* longs in one go, C68K_JAGUAR_LONG */
#undef READ_LONG_F
#undef READ_LONG_DEC_F
#undef READSX_LONG_F
#undef READSX_LONG_DEC_F
#undef WRITE_LONG_F
#undef WRITE_LONG_DEC_F
#define READ_LONG_F(A, D) D = C68K_RL(A);
#define READ_LONG_DEC_F(A, D) D = C68K_RL(A);
#define READSX_LONG_F(A, D) D = C68K_RL(A);
#define READSX_LONG_DEC_F(A, D) D = C68K_RL(A);
#define WRITE_LONG_F(A, D) C68K_WL(A, D);
#define WRITE_LONG_DEC_F(A, D) C68K_WL(A, D);
#endif

#define PUSH_16_F(D)                    \
    C68K_WW(CPU->A[7] -= 2, D); \

#define POP_16_F(D)                     \
    D = (u16)C68K_RW(CPU->A[7]); \
    CPU->A[7] += 2;

#ifdef C68K_BIG_ENDIAN
    #define PUSH_32_F(D)                        \
    CPU->A[7] -= 4;                             \
    C68K_WW(CPU->A[7] + 2, (D) & 0xFFFF);  \
    C68K_WW(CPU->A[7], (D) >> 16);
    
    #define POP_32_F(D)                         \
    D = C68K_RW(CPU->A[7]) << 16;     \
    D |= C68K_RW(CPU->A[7] + 2) & 0xFFFF;   \
    CPU->A[7] += 4;
#else
    #define PUSH_32_F(D)                            \
    CPU->A[7] -= 4;                                 \
    C68K_WW(CPU->A[7] + 2, (D) & 0xFFFF);   \
    C68K_WW(CPU->A[7], (D) >> 16);

    #define POP_32_F(D)                             \
    D = C68K_RW(CPU->A[7]) << 16;            \
    D |= C68K_RW(CPU->A[7] + 2) & 0xFFFF;    \
    CPU->A[7] += 4;
#endif

#define FETCH_BYTE          \
((*(u16*)PC) & 0xFF)

#define FETCH_WORD          \
(*(u16*)PC)


#define FETCH_LONG          \
(*(u32*)PC)

#define DECODE_EXT_WORD     \
{                           \
    u32 ext;                \
                            \
    ext = (*(u16*)PC);      \
    PC += 2;                \
                            \
    adr += (s32)((s8)(ext));                            \
    if (ext & 0x0800) adr += (s32) CPU->D[ext >> 12];   \
    else adr += (s32)((s16)(CPU->D[ext >> 12]));        \
}

#ifndef C68K_BIG_ENDIAN
#ifdef C68K_BYTE_SWAP_OPT
    #undef FETCH_LONG
    #define FETCH_LONG          \
    ((((u32)(*(u16*)PC)) << 16) | ((u32)(*(u16*)(PC + 2))))
//    ((((u32)(*(u8*)(PC + 2))) | (((u32)(*(u8*)(PC + 3))) << 8) | (((u32)(*(u8*)PC)) << 16) | (((u32)(*(u8*)(PC + 1))) << 24)))
#else
    #undef FETCH_BYTE
    #define FETCH_BYTE          \
    (*(u16*)PC) >> 8)

    #undef FETCH_WORD
    #define FETCH_WORD          \
    ((((u16)(*(u8*)PC)) << 8) | ((u16)(*(u8*)(PC + 1))))
//    ((((u16)(*(u8*)(PC + 1))) | (((u16)(*(u8*)PC)) << 8)))

    #undef FETCH_LONG
    #define FETCH_LONG          \
    ((((u32)(*(u8*)PC)) << 24) | (((u32)(*(u8*)(PC + 1))) << 16) | (((u32)(*(u8*)(PC + 2))) << 8) | ((u32)(*(u8*)(PC + 3))))
//    ((((u32)(*(u8*)(PC + 3))) | (((u32)(*(u8*)(PC + 2))) << 8) | (((u32)(*(u8*)(PC + 1))) << 16) | (((u32)(*(u8*)PC)) << 24)))

    #undef DECODE_EXT_WORD
    #define DECODE_EXT_WORD     \
    {                           \
        u32 ext;                \
                                \
        ext = (*(u16*)PC);      \
        PC += 2;                \
                                \
        adr += (s32)((s8)(ext >> 8));                                   \
        if (ext & 0x0008) adr += (s32) CPU->D[(ext >> 4) & 0x000F];     \
        else adr += (s32)((s16)(CPU->D[(ext >> 4) & 0x000F]));          \
    }
#endif
#endif

#define GET_CCR                                     \
    (((CPU->flag_C >> (C68K_SR_C_SFT - 0)) & 1) |   \
     ((CPU->flag_V >> (C68K_SR_V_SFT - 1)) & 2) |   \
     (((!CPU->flag_notZ) & 1) << 2) |               \
     ((CPU->flag_N >> (C68K_SR_N_SFT - 3)) & 8) |   \
     ((CPU->flag_X >> (C68K_SR_X_SFT - 4)) & 0x10))

#define GET_SR                  \
    ((CPU->flag_S << 0)  |      \
     (CPU->flag_I << 8)  |      \
     GET_CCR)

#define SET_CCR(A)                              \
    CPU->flag_C = (A) << (C68K_SR_C_SFT - 0);   \
    CPU->flag_V = (A) << (C68K_SR_V_SFT - 1);   \
    CPU->flag_notZ = ~(A) & 4;                  \
    CPU->flag_N = (A) << (C68K_SR_N_SFT - 3);   \
    CPU->flag_X = (A) << (C68K_SR_X_SFT - 4);

#define SET_SR(A)                   \
    SET_CCR(A)                      \
    CPU->flag_I = ((A) >> 8) & 7;   \
    CPU->flag_S = (A) & C68K_SR_S;

#define CHECK_INT                                     \
    {                                                 \
        s32 line, vect;                               \
                                                      \
        line = CPU->IRQLine;                          \
                                                      \
        if ((line == 7) || (line > (s32)CPU->flag_I)) \
        {                                             \
            /* get vector */                                        \
            CPU->IRQLine = 0;                                       \
            vect = CPU->Interrupt_CallBack(line);                   \
            if (vect == C68K_INT_ACK_AUTOVECTOR)                    \
                vect = C68K_INTERRUPT_AUTOVECTOR_EX + (line & 7);   \
                                                                    \
            /* adjust CCnt */                                       \
            CCnt -= c68k_exception_cycle_table[vect];               \
                                                                    \
            /* swap A7 and USP */              \
            if (!CPU->flag_S)                  \
            {                                  \
                u32 tmpSP;                     \
                                               \
                tmpSP = CPU->USP;              \
                CPU->USP = CPU->A[7];          \
                CPU->A[7] = tmpSP;             \
            }                                  \
                                               \
            PRE_IO                             \
                                               \
            /* push PC and SR */               \
            PUSH_32_F((u32)(PC - CPU->BasePC)) \
            PUSH_16_F(GET_SR)                  \
                                               \
            /* adjust SR */                    \
            CPU->flag_S = C68K_SR_S;           \
            CPU->flag_I = line;                \
                                               \
            /* fetch new PC */                 \
            READ_LONG_F(vect * 4, PC)          \
            SET_PC(PC)                         \
                                               \
            POST_IO                            \
        }                                      \
    }
