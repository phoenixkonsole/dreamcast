/* From c68kmac.inc of C68K (c) 2003-2004 Stephane Dallongeville, GPL v2 or later. The memory is ours: a map for each processor. */
#define C68K_BYTE_SWAP_OPT
// internals core macros
/////////////////////////

#define LSL(A, C)       ((A) << (C))
#define LSR(A, C)       ((A) >> (C))

#define LSR_32(A, C)    ((C) < 32 ? (A) >> (C) : 0)
#define LSL_32(A, C)    ((C) < 32 ? (A) << (C) : 0)

#define ROL_8(A, C)     (LSL(A, C) | LSR(A, 8-(C)))
#define HUNT(D, N)
static __attribute__((noinline, unused)) u32 C68K_RB_(c68k_struc *CPU, u32 a) { u8 *p = CPU->map[a >> 16 & 255].rd; return p ? p[(a & 0xFFFF) ^ 1] : CPU->Read_Byte(a & 0xFFFFFF); }
static __attribute__((noinline, unused)) u32 C68K_RW_(c68k_struc *CPU, u32 a) { u8 *p = CPU->map[a >> 16 & 255].rd; return p ? *(u16 *)(p + (a & 0xFFFE)) : CPU->Read_Word(a & 0xFFFFFE); }
static __attribute__((noinline, unused)) void C68K_WB_(c68k_struc *CPU, u32 a, u32 d) {
	pointer p = (pointer)CPU->map[a >> 16 & 255].wr; if (!p) { CPU->Write_Byte(a & 0xFFFFFF, d & 255); return; }
	if (!(d & 255) && (a >> 18 & 63) == 0x21) return;      /* the picture of the 32X: bytes of 0 change nothing */
	u8 *q = (u8 *)(p & ~(pointer)1) + ((a & 0xFFFF) ^ 1); if (p & 1) { if (*q == (u8)d) return; m68k_check(q); } *q = d;
}
static __attribute__((noinline, unused)) void C68K_WW_(c68k_struc *CPU, u32 a, u32 d) {
	pointer p = (pointer)CPU->map[a >> 16 & 255].wr; if (!p) { CPU->Write_Word(a & 0xFFFFFE, d & 0xFFFF); return; }
	u16 *q = (u16 *)((p & ~(pointer)1) + (a & 0xFFFE)); if (p & 1) { if (*q == (u16)d) return; m68k_check((u8 *)q); } *q = d;
}
#define C68K_RB(a) C68K_RB_(CPU, a)
#define C68K_RW(a) C68K_RW_(CPU, a)
#define C68K_WB(a, d) C68K_WB_(CPU, a, d)
#define C68K_WW(a, d) C68K_WW_(CPU, a, d)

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

#define PUSH_16_F(D)                    \
    { u32 v_ = (D); CPU->A[7] -= 2; C68K_WW(CPU->A[7], v_); }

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
