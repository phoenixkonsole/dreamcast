/* The DSP as a recompiler for the SH-4. Included at the end of opera_dsp.c, whose private state it works on.
 *
 * The DSP runs one program from address 0 to "sleep" for every sample, 44100 times a second. All it changes rarely (base
 * and map of the registers, set by the program itself) is known at translation time, so every operand turns into one
 * address. A block follows jumps and goes on behind conditional branches; it ends at "sleep" or at a jump backwards.
 *
 *   r8  accumulator    r9, r10  operands of the last calculation, r14 its result before the shifter: for the flags
 *   r11 &IMem[0x40]    r12  struct dj    gbr  &IMem[0x100]    r0-r7, r13 free
 *
 * What is rare (an operand that is missing) is left to the interpreter. */
#include "../../sys/sh4emit.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

enum { DF_X = 1, DF_V = 2, DF_C = 4, DF_N = 8, DF_Z = 16 };       /* as in the index of BRCONDTAB */
static struct dj {
    int32_t tmp[8];
    uint32_t flag[5];          /* x v c n z, 0 or 1 */
    uint32_t y;
    void *read, *write;        /* up to here in reach of mov.l @(d,Rn) */
    uint32_t rbsr;
} dj __attribute__((aligned(32)));
#define DJ_BYTES (96 * 1024)
#define DJ_SPARE (24 * 1024)
#define DJ_INTERP 0x80000000u
#define DJ_SLEEP 0xFFFFFFFFu
#define DJ_KEY(pc, rb, map) ((pc) | (rb) >> 2 << 10 | (map) << 16 | dj_mask << 19 | dj_call_nr << 24)
static uint32_t dj_call_nr;                                        /* where the subroutine we are in was called from: index into dj_back, 0: not known */
static uint16_t dj_back[63]; static int dj_backs;
static uint32_t dj_mask, dj_kept;                                  /* operands that stay as they were (now; anywhere in the program: these are kept) */
typedef struct DjBlock { struct DjBlock *next; uint32_t key; void *code; } DjBlock;
static DjBlock dj_block[1024], *dj_at[1024]; static int dj_blocks;
static uint16_t *dj_code, *dj_end, *dj_pos;
static uint32_t dj_covered[32];                                    /* words of the program that were translated */
static bool dj_stale = true;
uint32_t dsp_jit_flushes, dsp_jit_blocks;
extern uint32_t dsp_jit_enter(void *code, struct dj *, uint16_t *imem40, uint16_t *imem100);
extern void dsp_jit_leave(void); extern void dsp_jit_hop(void);
/* The jumps whose target is only known when they are made (returns, backwards) look here first and leave for C if it is not there. */
struct dj_hop { uint32_t key; void *code; } dj_hop[256] __attribute__((aligned(32), used));
static void dj_hop_set(uint32_t key, void *code) { struct dj_hop *h = &dj_hop[(key + (key >> 24)) & 255]; h->key = key; h->code = code; }
static uint32_t *dj_slot;                                          /* the jump by which the last block was left */
#define DJ_STR2(x) #x
#define DJ_STR(x) DJ_STR2(x)
#define DJ_SYM(n) DJ_STR(__USER_LABEL_PREFIX__) #n
asm(".text\n.align 5\n.globl " DJ_SYM(dsp_jit_enter) "\n" DJ_SYM(dsp_jit_enter) ":\n"
"  mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r14,@-r15\n sts.l pr,@-r15\n stc.l gbr,@-r15\n sts.l macl,@-r15\n"
"  mov r5,r12\n mov r6,r11\n ldc r7,gbr\n jmp @r4\n mov.l @(52,r12),r8\n"
/* r0: result, r1: the slot of this jump or 0 */
".align 5\n.globl " DJ_SYM(dsp_jit_leave) "\n" DJ_SYM(dsp_jit_leave) ":\n"
"  mov.l r8,@(52,r12)\n mov.l r1,@(28,r12)\n lds.l @r15+,macl\n ldc.l @r15+,gbr\n lds.l @r15+,pr\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
/* r0: the key of where to go, all flags stored */
".align 5\n.globl " DJ_SYM(dsp_jit_hop) "\n" DJ_SYM(dsp_jit_hop) ":\n"
"  mov r0,r3\n mov.l 2f,r2\n shlr16 r3\n shlr8 r3\n add r0,r3\n extu.b r3,r3\n shll2 r3\n shll r3\n add r3,r2\n mov.l @r2,r3\n mov.l 3f,r1\n cmp/eq r3,r0\n bf 1f\n"
"  mov.l @r1,r3\n dt r3\n bt 1f\n mov.l r3,@r1\n mov.l @(4,r2),r1\n jmp @r1\n nop\n"
"1: bra " DJ_SYM(dsp_jit_leave) "\n mov #0,r1\n.align 2\n2: .long " DJ_SYM(dj_hop) "\n3: .long " DJ_SYM(dj_budget) "\n");

/* The shifter with an amount that is an operand, and the rotation through carry. */
static uint32_t dj_shifter(uint32_t Y, uint32_t bs) {
    switch(bs) {
    case 1: case 17: return Y << 1;  case 2: case 18: return Y << 2;  case 3: case 19: return Y << 3;
    case 4: case 20: return Y << 4;  case 5: case 21: return Y << 5;  case 6: case 22: return Y << 8;
    case 9: return (int32_t)Y >> 16; case 10: return (int32_t)Y >> 8; case 11: return (int32_t)Y >> 5; case 12: return (int32_t)Y >> 4;
    case 13: return (int32_t)Y >> 3; case 14: return (int32_t)Y >> 2; case 15: return (int32_t)Y >> 1;
    case 25: return Y >> 16; case 26: return Y >> 8; case 27: return Y >> 5; case 28: return Y >> 4; case 29: return Y >> 3; case 30: return Y >> 2; case 31: return Y >> 1;
    case 7: case 23: return dj.flag[1] ? (dj.flag[3] ? 0x7FFFF000 : 0x80000000) : Y;
    case 8: case 24: { uint32_t c = Y >> 31; dj.flag[2] = c; return ((Y << 1) & 0xFFFE0000) | c << 16 | (Y & 0xF000); }
    }
    return Y;
}

/* ---- constants and exits ---- */
static struct { uint16_t *at; uint32_t v; bool slot; } dj_lit[200]; static int dj_nlit; static uint16_t *dj_first;
static void dj_literal(uint32_t v, int n, bool slot) {
    if(!dj_first) dj_first = sh_at;
    dj_lit[dj_nlit].at = sh_at; dj_lit[dj_nlit].slot = slot; dj_lit[dj_nlit++].v = v; sh_op(0xD000 | n << 8);
}
static void dj_dump(bool over) {
    uint16_t *skip = NULL; int i;
    if(!dj_nlit) return;
    if(over) { skip = sh_bra(); sh_nop(); }
    if((uintptr_t)sh_at & 2) sh_nop();
    for(i = 0; i < dj_nlit; i++) {
        uint32_t *to = (uint32_t *)sh_at; int d = (int)((uintptr_t)to - (((uintptr_t)dj_lit[i].at & ~3) + 4)) >> 2;
        if(d < 0 || d > 255) { printf("dsp_jit: constant too far (%d)\n", d); abort(); }
        *dj_lit[i].at |= d; sh_at += 2;
        if(dj_lit[i].slot) { /* leads to the lines behind it until the block it wants exists */
            *to = (uintptr_t)sh_at; sh_op(0xD000 | 2); sh_op(0xD100 | 3); sh_op(0xD200 | 3); sh_op(0x422B); sh_nop(); sh_nop();
            *(uint32_t *)sh_at = dj_lit[i].v; sh_at += 2; *(uint32_t *)sh_at = (uintptr_t)to; sh_at += 2; *(uint32_t *)sh_at = (uintptr_t)dsp_jit_leave; sh_at += 2;
        } else *to = dj_lit[i].v;
    }
    dj_nlit = 0; dj_first = NULL;
    if(skip) sh_mend(skip, sh_at);
}
static void dj_const(int32_t v, int n) {
    if(v >= -128 && v < 128) sh_movi(v, n);
    else if(!(v & 0xFFFF) && v >> 16 >= -128 && v >> 16 < 128) { sh_movi(v >> 16, n); sh_shll16(n); }
    else dj_literal(v, n, false);
}

/* ---- flags ---- */
enum { DK_MEM, DK_LOGIC, DK_ADD, DK_SUB };
static int dk, dk_r;                                               /* where the flags come from, register of the result */
/* Puts a flag into T. Returns 1 if T means the flag is set, 0 if T means it is clear. */
static int dj_flag(int f) {
    int i = __builtin_ctz(f);
    if(dk == DK_MEM) { sh_ldld(32 + i * 4, 12, 0); sh_tst(0, 0); return 0; }
    switch(f) {
    case DF_Z: sh_mov(dk_r, 0); sh_shlr16(0); sh_tst(0, 0); return 1;
    case DF_N: sh_cmppz(dk_r); return 0;
    case DF_X: sh_mov(dk_r, 0); sh_shlr8(0); sh_tsti(0xF0); return 1;
    }
    if(dk == DK_LOGIC) { sh_sett(); return 0; }
    if(f == DF_C) { if(dk == DK_ADD) sh_cmphi(dk_r, 9); else sh_cmphs(10, 9); return 1; }
    sh_mov(9, 0); sh_xor(dk_r, 0); sh_mov(10, 1); sh_xor(dk == DK_ADD ? dk_r : 9, 1); sh_and(1, 0); sh_cmppz(0); return 0;
}
static void dj_flags_store(int need) {
    if(dk == DK_MEM) return;
    for(int i = 0; i < 5; i++) if(need >> i & 1) { int t = dj_flag(1 << i); sh_movt(0); if(!t) sh_xori(1); sh_stld(0, 32 + i * 4, 12); }
}
static uint32_t dj_word(uint32_t pc) { pc &= 0x3FF; dj_covered[pc >> 5] |= 1u << (pc & 31); return DSP.NMem[pc]; }
/* The ARM turns the knobs of a sound by writing numbers into the program. Such a word is "soft" once that was seen: the code reads it. */
static uint32_t dj_soft[32], dj_soft_used[32]; static int16_t dj_value[1024];
#define DJ_NUMBER(w) ((w) >> 14 == 3)
static int16_t dj_number(uint32_t w) { ITAG_t o; o.raw = w; return o.iof.IMMEDIATE << (o.iof.JUSTIFY & 3); }
/* The same for jumps: that is how the system starts and stops a sound. */
#define DJ_IS_JUMP(w) (((w) & 0xFC00) == 0x8400)
static uint32_t dj_target[1024];
int32_t dj_budget __attribute__((used));                                         /* a program that never ends must not stop the machine */
static struct { uint32_t to, way_out; int next, pc; } dj_link[256]; static int dj_links, dj_first_link[1024];     /* each translated one; 0: none */
static bool dj_soft_jump(uint32_t pc) {
    uint32_t w = DSP.NMem[pc &= 0x3FF]; if(!DJ_IS_JUMP(w) || !(dj_soft[pc >> 5] >> (pc & 31) & 1)) return false;
    dj_soft_used[pc >> 5] |= 1u << (pc & 31); dj_target[pc] = w & 0x3FF; return true;
}
static uint32_t dj_operand(uint32_t pc, int *soft) {
    uint32_t w = DSP.NMem[pc &= 0x3FF];
    *soft = -1; if(!DJ_NUMBER(w) || !(dj_soft[pc >> 5] >> (pc & 31) & 1)) return dj_word(pc);
    dj_soft_used[pc >> 5] |= 1u << (pc & 31); dj_value[pc] = dj_number(w); *soft = pc; return w;
}
/* Which flags may be asked for from here on? */
static int dj_live(uint32_t pc) {
    for(int n = 0; n < 24; n++) {
        if(dj_soft_jump(pc)) return 31;
        uint32_t w = dj_word(pc++), c = w >> 7 & 0xFF;
        if(!(w & 0x8000)) { ITAG_t i; i.raw = w; return i.aif.ALU == 3 || i.aif.ALU == 5 ? DF_C : 0; }
        if(c == 7) return 0;
        if(c >= 8 && c < 32) { pc = w & 0x3FF; if(c >= 16 && c < 24) return 31; continue; }
        if(c >= 32 && c < 64) { pc++; continue; }
        if(c == 1 || c == 4 || c >= 64) return 31;
    }
    return 31;
}

/* ---- operands ---- */
enum { DO_IMM, DO_MEM, DO_TMP, DO_KEPT, DO_SOFT };
#define DJ_KEPT(i) ((int)((uint8_t *)(&DSP.flags.MULT1 + (i)) - (uint8_t *)(DSP.IMem + 0x40)))    /* MULT1, MULT2, ALU1, ALU2 */
typedef struct { int kind, v; } DjOp;
static int dj_tmps; static uint32_t dj_rb, dj_map, dj_pc;
static uint32_t dj_reg(uint32_t r) { return DSP.REGCONV[dj_map][r & 15] ^ dj_rb; }
static void dj_call(int fn) { sh_ldld(offsetof(struct dj, read) + fn * 4, 12, 0); sh_jsr(0); }
static int dj_memory(uint32_t a) { /* index in IMem, or -1 if reading does more than reading */
    if(a >= 0x100 && a < 0x300) return (a - 0x100) | 0x100;
    if((a >= 0x70 && a <= 0x7C) || (a >= 0xD0 && a <= 0xFC && a != 0xDF && !(a >= 0xE4 && a <= 0xE9))) return -1;
    return a & 0x7F;
}
static DjOp dj_keep(void) { DjOp o = {DO_TMP, dj_tmps}; sh_extsw(0, 0); sh_stld(0, offsetof(struct dj, tmp) + dj_tmps++ * 4, 12); return o; }
static DjOp dj_read(uint32_t a, bool indirect) {
    int m = dj_memory(a); DjOp o;
    if(a == 0xEE) { o.kind = DO_IMM; o.v = (int16_t)dj_pc; return indirect ? dj_read(dj_pc, false) : o; }
    if(m >= 0 && !indirect) { o.kind = DO_MEM; o.v = m; return o; }
    if(m < 0) { dj_const(a, 4); dj_call(0); sh_nop(); if(!indirect) return dj_keep(); }
    else if(m >= 0x100) sh_ldwg((m - 0x100) * 2);
    else { sh_movi((m - 0x40) * 2, 0); sh_ldwx(11, 0); }
    sh_extuw(0, 4); dj_call(0); sh_nop();
    return dj_keep();
}
static int dj_load(DjOp o, int n) {
    if(o.kind == DO_IMM) dj_const(o.v, n);
    else if(o.kind == DO_TMP) sh_ldld(offsetof(struct dj, tmp) + o.v * 4, 12, n);
    else if(o.kind == DO_SOFT) { dj_literal((uintptr_t)(dj_value + o.v), 0, false); sh_ldw(0, n); }
    else if(o.kind == DO_KEPT) { dj_const(DJ_KEPT(o.v), 0); sh_ldwx(11, n); }
    else if(o.v >= 0x100) { sh_ldwg((o.v - 0x100) * 2); if(n) sh_mov(0, n); }
    else { sh_movi((o.v - 0x40) * 2, 0); sh_ldwx(11, n); }
    return n;
}
static void dj_load_high(DjOp o, int n) { if(o.kind == DO_IMM) dj_const((uint32_t)o.v << 16, n); else { dj_load(o, n); sh_shll16(n); } }
/* Writes the low half of rn (not r0) to a place known now. */
static void dj_store(uint32_t a, int n) {
    a &= 0x3FF;
    if(a < 0x100 || a == 0x3FD) return;
    if((a >= 0x3EB && a <= 0x3EF) || (a >= 0x3F0 && a <= 0x3F3)) { if(n != 5) sh_mov(n, 5); sh_extuw(5, 5); dj_const(a, 4); dj_call(1); sh_nop(); return; }
    if(a < 0x300) { sh_mov(n, 0); sh_stwg((((a - 0x100) | 0x100) - 0x100) * 2); return; }
    dj_const(((int)a - 0x40) * 2, 0); sh_stwx(n, 11);
}
static void dj_jump(uint32_t pc) { /* flags must be stored already */
    pc &= 0x3FF;
    if(pc < dj_pc) { dj_const(DJ_KEY(pc, dj_rb, dj_map), 0); dj_literal((uintptr_t)dsp_jit_hop, 2, false); sh_jmp(2); sh_nop(); } /* backwards: counted by dsp_jit_run() */
    else { dj_literal(DJ_KEY(pc, dj_rb, dj_map), 1, true); sh_jmp(1); sh_nop(); }
}
static void dj_quit(uint32_t result) { dj_const(result, 0); if(!(result & DJ_INTERP)) { dj_literal((uintptr_t)dsp_jit_hop, 2, false); sh_jmp(2); sh_nop(); return; } sh_movi(0, 1); dj_literal((uintptr_t)dsp_jit_leave, 2, false); sh_jmp(2); sh_nop(); }

/* One calculation. false: leave it to the interpreter. */
static bool dj_alu(ITAG_t in) {
    REQ_t req = DSP.INSTTRAS[in.raw].req, all = req; int bs = DSP.INSTTRAS[in.raw].BS, want = in.aif.NUMOPS, n = 0, i, alu = in.aif.ALU, live, a, b;
    DjOp op[9], m1 = {0, 0}, m2 = {0, 0}, a1 = {0, 0}, a2 = {0, 0}, bo = {0, 0};
    uint32_t wb = 0, gwb = 0; int soft = -1; int wbt = -1, gwbt = -1; bool acsbu = alu == 3 || alu == 5; uint32_t pc = dj_pc;
    if(!want && req.raw) want = 4;
    if(want) req.raw &= ~dj_mask;
    /* a look ahead first: are there enough operands? */
    if(want) {
        uint32_t p = pc;
        do { uint32_t t = dj_operand(p++, &soft) >> 13; n += t < 4 ? 3 : t == 4 ? 1 : t == 5 ? 1 + (DSP.NMem[(p - 1) & 0x3FF] >> 10 & 1) : 1; } while(n < want);
        if(n < __builtin_popcount(req.raw & 31) || n > 8) return false;
        n = 0;
    }
    if(want) do {
        ITAG_t o; o.raw = dj_operand(dj_pc++, &soft);
        switch(o.nrof.TYPE) {
        case 0: case 1: case 2: case 3:
            op[n++] = dj_read(dj_reg(o.r3of.R3), o.r3of.R3_DI);
            op[n++] = dj_read(dj_reg(o.r3of.R2), o.r3of.R2_DI);
            wb = dj_reg(o.r3of.R1); wbt = -1; op[n++] = dj_read(wb, o.r3of.R1_DI);
            break;
        case 4:
            wb = o.nrof.OP_ADDR; wbt = -1; op[n++] = dj_read(wb, o.nrof.DI);
            if(o.nrof.WB1) { gwb = wb; gwbt = -1; }
            break;
        case 5:
            for(i = o.r2of.NUMREGS ? 1 : 0; i >= 0; i--) {
                wb = dj_reg(i ? o.r2of.R2 : o.r2of.R1); wbt = -1;
                if(i ? o.r2of.R2_DI : o.r2of.R1_DI) {
                    DjOp t = dj_read(wb, false); if(t.kind != DO_TMP) { dj_load(t, 0); t = dj_keep(); }
                    if(dj_tmps > 5) return false;
                    wbt = t.v; dj_load(t, 4); sh_extuw(4, 4); dj_call(0); sh_nop(); op[n++] = dj_keep();
                } else op[n++] = dj_read(wb, false);
                if(i ? o.r2of.WB2 : o.r2of.WB1) { gwb = wb; gwbt = wbt; }
            }
            break;
        default:
            op[n].kind = DO_IMM; op[n].v = dj_number(o.raw); wb = (uint16_t)op[n].v; wbt = -1; if(soft >= 0) op[n].kind = DO_SOFT, op[n].v = soft; n++;
        }
        if(dj_tmps > 5) return false;
    } while(n < want);
    i = 0;
    {
        DjOp *to[4] = { &m1, &m2, &a1, &a2 }; const int now[4] = { req.rq.MULT1, req.rq.MULT2, req.rq.ALU1, req.rq.ALU2 }, use[4] = { all.rq.MULT1, all.rq.MULT2, all.rq.ALU1, all.rq.ALU2 };
        REQ_t keep; keep.raw = dj_kept; const int kept[4] = { keep.rq.MULT1, keep.rq.MULT2, keep.rq.ALU1, keep.rq.ALU2 };
        for(int j = 0; j < 4; j++) {
            if(now[j]) { *to[j] = op[i++]; if(kept[j]) { dj_load(*to[j], 1); dj_const(DJ_KEPT(j), 0); sh_stwx(1, 11); } }
            else if(use[j]) to[j]->kind = DO_KEPT, to[j]->v = j;
        }
    }
    if(req.rq.BS) { bo = op[i++]; bs = bo.kind == DO_IMM ? (bo.v & 0xFFFF) : -1; }
    if(soft >= 0 && n != i && (!gwb || gwbt >= 0)) dj_word(soft);                 /* used as an address too */
    int other = -1; uint32_t otherwb = 0; /* where to if the computed address is 0 */
    if(n != i && gwbt >= 0) { other = wbt; otherwb = wb; }
    if(n == i || gwb || gwbt >= 0) { wb = gwb; wbt = gwbt; }
    live = dj_live(dj_pc);
    if(bs == 7 || bs == 23) live |= DF_V | DF_N;
    if(bs == 8 || bs == 24 || bs == -1) live = 31;

    /* A in r9 or r8, B in r10 or r8 */
    bool cv = live & (DF_C | DF_V) && alu >= 1 && alu <= 7;
    if(acsbu) { int t = dj_flag(DF_C); sh_movt(7); if(!t) { sh_mov(7, 0); sh_xori(1); sh_mov(0, 7); } }
    if(alu == 1) a = -1;
    else switch(in.aif.MUXA) {
    case 0: a = 8; break;
    case 1: dj_load_high(a1, 9); a = 9; break;
    case 2: dj_load_high(a2, 9); a = 9; break;
    default:
        a = 9; dj_load(m1, 2);
        if(!in.aif.M2SEL) {
            if(acsbu) { sh_shll16(2); sh_neg(7, 9); sh_and(2, 9); }
            else { sh_mov(8, 0); sh_shlr16(0); sh_mulsw(0, 2); sh_stsmacl(9); sh_shll(9); }
        } else { dj_load(m2, 3); sh_mulsw(2, 3); sh_stsmacl(9); sh_shll(9); }
    }
    if(alu == 0 || alu == 6 || alu == 7 || alu == 8 || alu == 9) b = -1;
    else if(acsbu) { b = 10; sh_mov(7, 10); sh_shll16(10); }
    else switch(in.aif.MUXB) {
    case 0: b = 8; break;
    case 1: dj_load_high(a1, 10); b = 10; break;
    case 2: dj_load_high(a2, 10); b = 10; break;
    default:
        b = 10; dj_load(m1, 2);
        if(!in.aif.M2SEL) { sh_mov(8, 3); sh_movi(-15, 0); sh_shad(0, 3); sh_mull(2, 3); sh_stsmacl(10); sh_shlr(10); sh_shll(10); }
        else { dj_load(m2, 3); sh_mulsw(2, 3); sh_stsmacl(10); sh_shll(10); }
    }
    if(cv) {
        if(a == 8) { sh_mov(8, 9); a = 9; } else if(a < 0) { sh_movi(0, 9); a = 9; }
        if(b == 8) { sh_mov(8, 10); b = 10; }
        if(alu == 6 || alu == 7) { sh_movi(16, 10); sh_shll8(10); b = 10; }
    }
    switch(alu) {
    case 0: case 8: if(a != 8) sh_mov(a, 8); break;
    case 9: sh_not(a, 8); break;
    case 1: sh_neg(b, 8); break;
    case 4: case 5: if(a == 8) sh_sub(b, 8); else if(b == 8) { sh_neg(8, 8); sh_add(a, 8); } else { sh_mov(a, 8); sh_sub(b, 8); } break;
    case 6: case 7: if(!cv) { sh_movi(alu == 6 ? 16 : -16, 0); sh_shll8(0); if(a != 8) sh_mov(a, 8); sh_add(0, 8); } else { sh_mov(a, 8); if(alu == 6) sh_add(b, 8); else sh_sub(b, 8); } break;
    default:
        if(b == 8) { int t = a; a = b; b = t; }
        if(a != 8) sh_mov(a, 8);
        if(alu < 4) sh_add(b, 8); else if(alu < 12) sh_and(b, 8); else if(alu < 14) sh_or(b, 8); else sh_xor(b, 8);
        if(alu >= 10 && alu & 1) sh_not(8, 8);
    }
    dk = alu >= 1 && alu <= 7 ? (alu == 2 || alu == 3 || alu == 6 ? DK_ADD : DK_SUB) : DK_LOGIC; dk_r = 8;

    if(bs && live && !(bs == 16)) { sh_mov(8, 14); dk_r = 14; }
    switch(bs) {
    case 0: case 16: break;
    case 1: case 17: sh_shll(8); break;
    case 2: case 18: sh_shll2(8); break;
    case 3: case 19: sh_shll2(8); sh_shll(8); break;
    case 4: case 20: sh_shll2(8); sh_shll2(8); break;
    case 5: case 21: sh_shift(8, 5, 0); break;
    case 6: case 22: sh_shll8(8); break;
    case 9: sh_shiftar(8, 16, 0); break;
    case 10: sh_shiftar(8, 8, 0); break;
    case 11: case 12: case 13: case 14: case 15: sh_shiftar(8, 16 - bs, 0); break;
    case 25: sh_shlr16(8); break;
    case 26: sh_shlr8(8); break;
    case 27: case 28: case 29: case 30: case 31: sh_shift(8, bs - 32, 0); break;
    case 7: case 23:
        if(dk != DK_LOGIC) {
            uint16_t *no, *neg; dj_flag(DF_V); no = sh_bt(); /* fits */
            sh_movi(1, 8); sh_cmppz(14); neg = sh_bts(); sh_rotr(8);
            sh_movi(-16, 8); sh_shll8(8); sh_shll(8); sh_shlr(8); /* 7FFFF000 */
            sh_mend(neg, sh_at); sh_mend(no, sh_at);
        }
        break;
    default:
        dj_flags_store(31); dk = DK_MEM; sh_mov(8, 4);
        if(bs < 0) { dj_load(bo, 5); sh_extuw(5, 5); } else dj_const(bs, 5);
        dj_literal((uintptr_t)dj_shifter, 0, false); sh_jsr(0); sh_nop(); sh_mov(0, 8);
    }
    if(wbt >= 0) { uint16_t *no; sh_ldld(offsetof(struct dj, tmp) + wbt * 4, 12, 4); sh_extuw(4, 4); sh_tst(4, 4);
        if(other >= 0 || otherwb) { uint16_t *has = sh_bf(); if(other >= 0) { sh_ldld(offsetof(struct dj, tmp) + other * 4, 12, 4); sh_extuw(4, 4); } else dj_const(otherwb, 4); sh_tst(4, 4); sh_mend(has, sh_at); }
        no = sh_bt(); sh_mov(8, 5); sh_shlr16(5); dj_call(1); sh_nop(); sh_mend(no, sh_at); }
    else if(wb) { sh_mov(8, 1); sh_shlr16(1); dj_store(wb, 1); }
    return true;
}

static void dj_branch(ITAG_t in) {
    uint32_t to = in.cif.BCH_ADDR; int f, i, k, deps = 0, kd[5], inv[5], n = 0, fixed = dk == DK_LOGIC ? DF_C | DF_V : 0; uint32_t table = 0, small = 0; uint16_t *no; int yes;
    for(i = 0; i < 32; i++) if(!(i & fixed) && DSP.BRCONDTAB[in.br.bits][i] & 1) table |= 1u << i;
    for(f = 1; f < 32; f <<= 1) if(!(f & fixed)) for(i = 0; i < 32; i++) if(!(i & (f | fixed)) && ((table >> i ^ table >> (i | f)) & 1)) deps |= f;
    if(!deps) { if(table & 1) { dj_flags_store(dj_live(to)); dj_jump(to); } return; }
    for(f = 16; f; f >>= 1) if(deps & f) kd[n++] = f;
    if(n == 1) { yes = dj_flag(kd[0]); if(!(table >> kd[0] & 1)) yes = !yes; } /* yes: T means the jump is taken */
    else {
        for(i = 0; i < n; i++) { inv[i] = !dj_flag(kd[i]); sh_rotcl(7); }
        for(k = 0; k < 1 << n; k++) { int at = 0; for(i = 0; i < n; i++) if((k >> (n - 1 - i) & 1) ^ inv[i]) at |= kd[i]; if(table >> at & 1) small |= 1u << k; }
        sh_mov(7, 0); sh_andi((1 << n) - 1); sh_neg(0, 7); dj_const(small, 0); sh_shld(7, 0); sh_tsti(1); yes = 0;
    }
    no = yes ? sh_bf() : sh_bt();
    dj_flags_store(dj_live(to)); dj_jump(to);
    sh_mend(no, sh_at);
}
static void *dj_compile(uint32_t key) {
    uint16_t *entry; int n = 0, back_to = -1, called = 0;                      /* back_to: where "return" leads, if the call was in this block */
    ITAG_t in; uint32_t c;
    dj_pc = key & 0x3FF; dj_rb = (key >> 10 & 0x3F) << 2; dj_map = key >> 16 & 7; dj_mask = key >> 19 & 31; dj_call_nr = key >> 24 & 63; if(dj_call_nr) back_to = dj_back[dj_call_nr], called = 1;
    while((uintptr_t)sh_at & 31) sh_nop();
    entry = sh_at; dk = DK_MEM; dj_nlit = 0; dj_first = NULL;
    for(;;) {
        if(dj_first && (sh_at - dj_first > 200 || dj_nlit > 40)) dj_dump(true);
        if(++n > 200) { dj_flags_store(31); if(called) dj_quit(DJ_KEY(dj_pc & 0x3FF, dj_rb, dj_map)); else dj_jump(dj_pc); break; }
        dj_tmps = 0;
        if(dj_soft_jump(dj_pc)) {
            int l = dj_links < 255 ? ++dj_links : 0, pc = dj_pc & 0x3FF;
            dj_flags_store(31);
            if(l) { /* over a word that is changed with the target */
                dj_literal((uintptr_t)&dj_link[l].to, 1, false); sh_ldl(1, 1); sh_jmp(1); sh_nop();
                dj_link[l].to = dj_link[l].way_out = (uintptr_t)sh_at; dj_link[l].pc = pc; dj_link[l].next = dj_first_link[pc]; dj_first_link[pc] = l;
            }
            uint16_t *on;
            dj_literal((uintptr_t)(dj_target + pc), 1, false); sh_ldl(1, 0); dj_const(pc, 2); sh_cmphi(2, 0); dj_const(DJ_KEY(0, dj_rb, dj_map), 1);
            on = sh_bt(); sh_add(1, 0); dj_literal((uintptr_t)dsp_jit_hop, 2, false); sh_jmp(2); sh_nop(); sh_mend(on, sh_at); sh_add(1, 0);     /* backwards: counted */
            if(l) dj_literal((uintptr_t)&dj_link[l].to, 1, false); else sh_movi(0, 1);
            dj_literal((uintptr_t)dsp_jit_leave, 2, false); sh_jmp(2); sh_nop(); break;
        }
        in.raw = dj_word(dj_pc);
        if(!(in.raw & 0x8000)) {
            uint32_t pc = dj_pc; uint16_t *back = sh_at, *first = dj_first; int lit = dj_nlit;
            dj_pc++;
            if(!dj_alu(in)) { sh_at = back; dj_first = first; dj_nlit = lit; dj_flags_store(31); dj_pc = pc; dj_quit(DJ_INTERP | DJ_KEY(pc, dj_rb, dj_map)); break; }
            continue;
        }
        dj_pc++; c = in.raw >> 7 & 0xFF;
        if(c == 0 || c == 6) continue;
        if(c == 2) { dj_rb = (in.cif.BCH_ADDR & 0x3F) << 2; continue; }
        if(c == 3) { dj_map = in.cif.BCH_ADDR & 7; continue; }
        if(c == 7) { dj_quit(DJ_SLEEP); break; }
        if(c == 5 && !(in.raw & 31 & ~dj_kept)) { dj_mask = in.raw & 31; continue; }
        if(c == 4 && back_to >= 0) { dj_pc = back_to; back_to = -1; called = n > 120 ? 2 : 0; dj_call_nr = 0; continue; }
        if(c == 1 || c == 4) {                                   /* to where the accumulator or the last call says */
            dj_flags_store(31);
            if(c == 4) { dj_literal((uintptr_t)&dj.rbsr, 1, false); sh_ldl(1, 0); } else { sh_mov(8, 0); sh_shlr16(0); }
            dj_const(0x3FF, 1); sh_and(1, 0); dj_const(DJ_KEY(0, dj_rb, dj_map), 1); sh_add(1, 0);
            dj_literal((uintptr_t)dsp_jit_hop, 2, false); sh_jmp(2); sh_nop(); break;
        }
        if(c == 5) { dj_kept |= in.raw & 31; dj_stale = true; }       /* found late: new blocks from the next run on */
        if(c == 5) { dj_flags_store(31); dj_quit(DJ_INTERP | DJ_KEY(dj_pc - 1, dj_rb, dj_map)); break; }
        if(c < 32) {
            uint32_t to = in.cif.BCH_ADDR;
            if(c >= 16 && c < 24) { back_to = dj_pc; dj_call_nr = 0; dj_const(dj_pc, 0); dj_literal((uintptr_t)&dj.rbsr, 1, false); sh_stl(0, 1); }
            if(c >= 16 && c < 24 && !called) {
                if(to < dj_pc) { uint16_t *on; dj_literal((uintptr_t)&dj_budget, 1, false); sh_ldl(1, 0); sh_dt(0); sh_stl(0, 1); on = sh_bf(); dj_quit(DJ_SLEEP); sh_mend(on, sh_at); }
                { int i; for(i = 1; i <= dj_backs && dj_back[i] != dj_pc; i++); if(i > dj_backs && i < 62) dj_back[dj_backs = i] = dj_pc; dj_call_nr = i < 62 ? i : 0; }
                called = 1; dj_pc = to; continue;
            }      /* also backwards: once, as a part of this block */
            if(to < dj_pc) { dj_flags_store(dj_live(to)); dj_jump(to); break; }
            dj_pc = to; continue;
        }
        if(c < 64) {
            ITAG_t o; DjOp v, at; uint32_t a; int soft;
            o.raw = dj_operand(dj_pc++, &soft);
            switch(o.nrof.TYPE) {
            case 0: case 1: case 2: case 3: v = dj_read(dj_reg(o.r3of.R3), o.r3of.R3_DI); break;
            case 4: v = dj_read(o.nrof.OP_ADDR, o.nrof.DI); break;
            case 5: v = dj_read(dj_reg(o.r2of.R1), o.r2of.R1_DI); break;
            default: v.kind = DO_IMM; v.v = dj_number(o.raw); if(soft >= 0) v.kind = DO_SOFT, v.v = soft;
            }
            a = c < 48 ? dj_reg(in.r2of.R1) : in.cif.BCH_ADDR;
            if(c < 48 ? in.r2of.R1_DI : in.nrof.DI) {
                at = dj_read(a, false);
                dj_load(at, 4); sh_extuw(4, 4); dj_load(v, 5); sh_extuw(5, 5); dj_call(1); sh_nop();
            } else { dj_load(v, 1); dj_store(a, 1); }
            continue;
        }
        dj_branch(in);
    }
    dj_dump(false);
    sh_flush(entry, sh_at); dsp_jit_blocks++;
    return entry;
}
static void dj_flush(void) {
    int i;
    if(!dj_code) {
        dj_code = aligned_alloc(32, DJ_BYTES); if(!dj_code) { printf("dsp_jit: no memory\n"); abort(); }
        dj_end = dj_code + (DJ_BYTES - DJ_SPARE) / 2;
#ifndef _arch_dreamcast
        extern int mprotect(void *, size_t, int); mprotect((void *)((uintptr_t)dj_code & ~4095), DJ_BYTES + 4096, 7);
#endif
        dj.read = dsp_read; dj.write = dsp_write;
    }
    memset(dj_at, 0, sizeof dj_at); memset(dj_hop, 0xFF, sizeof dj_hop); memset(dj_covered, 0, sizeof dj_covered); memset(dj_soft_used, 0, sizeof dj_soft_used); memset(dj_first_link, 0, sizeof dj_first_link); dj_links = 0; dj_blocks = 0; dj_pos = dj_code; dj_stale = false; dj_kept = 0; dj_backs = 0; dsp_jit_flushes++;
    for(i = 0; i < 1024; i++) if((DSP.NMem[i] & 0xFF80) == 0x8280) dj_kept |= DSP.NMem[i] & 31;
}
static void dsp_jit_written(uint32_t at, uint32_t now) {             /* before it is written */
    bool number = DJ_NUMBER(DSP.NMem[at]) && DJ_NUMBER(now), jump = DJ_IS_JUMP(DSP.NMem[at]) && DJ_IS_JUMP(now); uint32_t w = at >> 5, bit = 1u << (at & 31);
    if(number) dj_value[at] = dj_number(now); else if(jump) { dj_target[at] = now & 0x3FF; for(int l = dj_first_link[at]; l; l = dj_link[l].next) dj_link[l].to = dj_link[l].way_out; } else if(dj_soft_used[w] & bit) dj_stale = true;
    if(dj_covered[w] & bit) { dj_stale = true; if(number || jump) dj_soft[w] |= bit; }
}
static void *dj_find(uint32_t key) {
    DjBlock *b; uint16_t *keep;
    for(b = dj_at[key & 1023]; b; b = b->next) if(b->key == key) return b->code;
    if(dj_pos > dj_end || dj_blocks == 1024) { dj_flush(); dj_slot = NULL; }
    keep = sh_at; sh_at = dj_pos;
    b = &dj_block[dj_blocks++]; b->key = key; b->code = dj_compile(key); b->next = dj_at[key & 1023]; dj_at[key & 1023] = b;
    dj_pos = sh_at; sh_at = keep;
    return b->code;
}
/* One run of the program, up to "sleep". */
static void dsp_jit_run(void) {
    uint32_t key = 0; int rounds = 0; dj_mask = dj_call_nr = 0;
    /* What waited forever in the last sample does so again; now and then it gets the whole time, it may be another program by now. */
    static int endless; static unsigned turn; const int budget = endless && ++turn & 31 ? 24 : 400; dj_budget = budget;
    if(dj_stale || dsp_all_new) { dsp_all_new = false; dj_flush(); }
    memset(dj.flag, 0, sizeof dj.flag); dj.y = dj.rbsr = 0; dj_slot = NULL;
    for(;;) {
        const struct dj_hop *h = &dj_hop[(key + (key >> 24)) & 255]; void *code = h->key == key && !dj_slot ? h->code : dj_find(key);
        if(h->key != key) dj_hop_set(key, code);
        if(dj_slot) *dj_slot = (uintptr_t)code;
        key = dsp_jit_enter(code, &dj, DSP.IMem + 0x40, DSP.IMem + 0x100);
        if(key == DJ_SLEEP) { endless = dj_budget <= 1; return; }
        dj_slot = (uint32_t *)dj.tmp[7];
        if((uintptr_t)dj_slot - (uintptr_t)dj_link < sizeof dj_link && (key & 0x3FF) <= (uint32_t)dj_link[((uintptr_t)dj_slot - (uintptr_t)dj_link) / sizeof dj_link[0]].pc) dj_slot = NULL;     /* backwards: counted */
        if(key & DJ_INTERP) {
            DSP.dregs.PC = key & 0x3FF; DSP.RBASEx4 = (key >> 10 & 0x3F) << 2; DSP.REGi = key >> 16 & 7; DSP.flags.nOP_MASK = ~(key >> 19 & 31);
            dsp_interpret(dj.y, dj.rbsr, dj.flag[4] | dj.flag[3] << 8 | dj.flag[2] << 16 | dj.flag[1] << 24, dj.flag[0]);
            return;
        }
        if(++rounds > budget || dj_budget <= 1) { endless = 1; return; } /* the program does not come to an end */
    }
}
