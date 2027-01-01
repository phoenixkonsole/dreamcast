/* A small assembler for the SH-4, for the translators of 80386 (jit86.h) and 68000 (jit68.h) code.
 * One block at a time: the hot path, behind it the cold paths and the literals. Literals hold
 * everything that changes later (page tags, links to other blocks): data, so no cache flush. */
#ifndef SH4EMIT_H
#define SH4EMIT_H
#include <stdint.h>
#include <string.h>
#define SE_CODE 720                     /* half words of code at most */
#define SE_POOL 200
#define SE_FIX 220
#define SE_COLD 48
typedef struct { uint16_t at, lit; } se_fix;
typedef struct { uint16_t branch, branch2, back; uint8_t kind, areg, dst, extra; uint16_t site, relit; } se_cold;     /* relit: R4 holds this literal (+ 1) where it comes back */
typedef struct {
    uint16_t code[SE_CODE];
    uint32_t pool[SE_POOL];
    uint8_t own[SE_POOL];               /* not shared: something writes to it later */
    se_fix fix[SE_FIX];                 /* PC-relative loads (MOV.L, MOVA) to be aimed at the pool */
    se_cold cold[SE_COLD];
    unsigned n, np, nf, nc;
    int bad;
    unsigned label;                     /* R4 may still hold a literal loaded behind here (+ 1); 0: never */
    unsigned keep;                      /* a cold path of this kind returns a value in R4 */
} se_t;
static inline void se(se_t *e, unsigned op) { if (e->n < SE_CODE) e->code[e->n++] = (uint16_t)op; else e->bad = 1; }
/* names as in the manual, operands in its order: source, destination */
#define S_MOV(m, n)     se(e, 0x6003 | (n) << 8 | (m) << 4)
#define S_MOVI(i, n)    se(e, 0xE000 | (n) << 8 | ((i) & 0xFF))
#define S_ADD(m, n)     se(e, 0x300C | (n) << 8 | (m) << 4)
#define S_ADDI(i, n)    se(e, 0x7000 | (n) << 8 | ((i) & 0xFF))
#define S_SUB(m, n)     se(e, 0x3008 | (n) << 8 | (m) << 4)
#define S_NEG(m, n)     se(e, 0x600B | (n) << 8 | (m) << 4)
#define S_NOT(m, n)     se(e, 0x6007 | (n) << 8 | (m) << 4)
#define S_AND(m, n)     se(e, 0x2009 | (n) << 8 | (m) << 4)
#define S_OR(m, n)      se(e, 0x200B | (n) << 8 | (m) << 4)
#define S_XOR(m, n)     se(e, 0x200A | (n) << 8 | (m) << 4)
#define S_TST(m, n)     se(e, 0x2008 | (n) << 8 | (m) << 4)
#define S_TSTI(i)       se(e, 0xC800 | ((i) & 0xFF))            /* with R0 */
#define S_ANDI(i)       se(e, 0xC900 | ((i) & 0xFF))
#define S_XORI(i)       se(e, 0xCA00 | ((i) & 0xFF))
#define S_ORI(i)        se(e, 0xCB00 | ((i) & 0xFF))
#define S_CMPEQ(m, n)   se(e, 0x3000 | (n) << 8 | (m) << 4)     /* T = Rn == Rm */
#define S_CMPHS(m, n)   se(e, 0x3002 | (n) << 8 | (m) << 4)     /* T = Rn >= Rm, unsigned */
#define S_CMPGE(m, n)   se(e, 0x3003 | (n) << 8 | (m) << 4)
#define S_CMPHI(m, n)   se(e, 0x3006 | (n) << 8 | (m) << 4)     /* T = Rn > Rm, unsigned */
#define S_CMPGT(m, n)   se(e, 0x3007 | (n) << 8 | (m) << 4)
#define S_CMPPZ(n)      se(e, 0x4011 | (n) << 8)
#define S_CMPPL(n)      se(e, 0x4015 | (n) << 8)
#define S_CMPEQI(i)     se(e, 0x8800 | ((i) & 0xFF))            /* T = R0 == i */
#define S_MOVT(n)       se(e, 0x0029 | (n) << 8)
#define S_EXTUB(m, n)   se(e, 0x600C | (n) << 8 | (m) << 4)
#define S_EXTUW(m, n)   se(e, 0x600D | (n) << 8 | (m) << 4)
#define S_EXTSB(m, n)   se(e, 0x600E | (n) << 8 | (m) << 4)
#define S_EXTSW(m, n)   se(e, 0x600F | (n) << 8 | (m) << 4)
#define S_SWAPB(m, n)   se(e, 0x6008 | (n) << 8 | (m) << 4)
#define S_SWAPW(m, n)   se(e, 0x6009 | (n) << 8 | (m) << 4)
#define S_SHLL(n)       se(e, 0x4000 | (n) << 8)
#define S_SHLR(n)       se(e, 0x4001 | (n) << 8)
#define S_SHAR(n)       se(e, 0x4021 | (n) << 8)
#define S_CLRT()        se(e, 0x0008)
#define S_ROTL(n)       se(e, 0x4004 | (n) << 8)
#define S_ROTR(n)       se(e, 0x4005 | (n) << 8)
#define S_ROTCL(n)      se(e, 0x4024 | (n) << 8)
#define S_ROTCR(n)      se(e, 0x4025 | (n) << 8)
#define S_SHLL2(n)      se(e, 0x4008 | (n) << 8)
#define S_SHLR2(n)      se(e, 0x4009 | (n) << 8)
#define S_SHLL8(n)      se(e, 0x4018 | (n) << 8)
#define S_SHLR8(n)      se(e, 0x4019 | (n) << 8)
#define S_SHLL16(n)     se(e, 0x4028 | (n) << 8)
#define S_SHLR16(n)     se(e, 0x4029 | (n) << 8)
#define S_SHAD(m, n)    se(e, 0x400C | (n) << 8 | (m) << 4)
#define S_SHLD(m, n)    se(e, 0x400D | (n) << 8 | (m) << 4)
#define S_MULL(m, n)    se(e, 0x0007 | (n) << 8 | (m) << 4)
#define S_MULSW(m, n)   se(e, 0x200F | (n) << 8 | (m) << 4)
#define S_MULUW(m, n)   se(e, 0x200E | (n) << 8 | (m) << 4)
#define S_DMULS(m, n)   se(e, 0x300D | (n) << 8 | (m) << 4)
#define S_DMULU(m, n)   se(e, 0x3005 | (n) << 8 | (m) << 4)
#define S_STSL(n)       se(e, 0x001A | (n) << 8)                /* STS MACL,Rn */
#define S_STSH(n)       se(e, 0x000A | (n) << 8)
#define S_LDL(m, d, n)  se(e, 0x5000 | (n) << 8 | (m) << 4 | (d) >> 2)          /* MOV.L @(d,Rm),Rn */
#define S_STL(m, d, n)  se(e, 0x1000 | (n) << 8 | (m) << 4 | (d) >> 2)          /* MOV.L Rm,@(d,Rn) */
#define S_LDX(z, m, n)  se(e, (0x000C + (z)) | (n) << 8 | (m) << 4)             /* MOV.x @(R0,Rm),Rn; z 0 B, 1 W, 2 L */
#define S_STX(z, m, n)  se(e, (0x0004 + (z)) | (n) << 8 | (m) << 4)             /* MOV.x Rm,@(R0,Rn) */
#define S_LD(z, m, n)   se(e, (0x6000 + (z)) | (n) << 8 | (m) << 4)             /* MOV.x @Rm,Rn */
#define S_ST(z, m, n)   se(e, (0x2000 + (z)) | (n) << 8 | (m) << 4)             /* MOV.x Rm,@Rn */
#define S_POPL(m, n)    se(e, 0x6006 | (n) << 8 | (m) << 4)     /* MOV.L @Rm+,Rn */
#define S_PUSHL(m, n)   se(e, 0x2006 | (n) << 8 | (m) << 4)     /* MOV.L Rm,@-Rn */
#define S_JMP(n)        se(e, 0x402B | (n) << 8)
#define S_JSR(n)        se(e, 0x400B | (n) << 8)
#define S_NOP()         se(e, 0x0009)
/* a pool word of its own; n of them in a row */
static unsigned se_own(se_t *e, uint32_t v)
{
    if (e->np >= SE_POOL) { e->bad = 1; return 0; }
    e->own[e->np] = 1; e->pool[e->np] = v;
    return e->np++;
}
static unsigned se_word(se_t *e, uint32_t v)
{
    static uint8_t last[64];                                    /* where such a word was last; mostly it still is */
    unsigned i, h = (v * 2654435761u) >> 26;
    i = last[h];
    if (i < e->np && !e->own[i] && e->pool[i] == v) return i;
    i = se_own(e, v); e->own[i] = 0; last[h] = (uint8_t)i;
    return i;
}
static void se_aim(se_t *e, unsigned lit) { if (e->nf < SE_FIX) { e->fix[e->nf].at = (uint16_t)e->n; e->fix[e->nf++].lit = (uint16_t)lit; } else e->bad = 1; }
/* does this instruction leave R4 alone? (no for some that do) */
static int se_not4(unsigned op)
{
    unsigned n = op >> 8 & 15, m = op >> 4 & 15, k = op & 15;
    switch (op >> 12) {
    case 1: case 12: return 1;
    case 2: return n != 4 || k < 3 || k == 8;
    case 3: return n != 4 || k < 4 || k == 6 || k == 7;
    case 0: return (n != 4 && (op & 0xFF) != 0x23 && (op & 0xFF) != 0x03 && k != 11 && k != 15) || (k >= 4 && k < 7);
    case 4: return n != 4 && k != 11 && k != 15;
    case 6: return n != 4 && (m != 4 || k < 4 || k > 6);
    case 5: case 7: case 9: case 13: case 14: case 8: return n != 4;
    default: return 0;
    }
}
static int se_has4(se_t *e, unsigned lit)
{
    unsigned i, at = e->n, f;
    if (!e->label || e->n >= SE_CODE) return 0;
    while (at >= e->label && se_not4(e->code[at - 1])) at--;
    if (at-- < e->label || (e->code[at] & 0xFF00) != 0xD400) return 0;
    for (f = e->nf; f && e->fix[f - 1].at > at; f--) ;
    if (!f || e->fix[f - 1].at != at || e->fix[f - 1].lit != lit) return 0;
    for (i = 0; i < e->nc; i++) if (e->cold[i].branch > at && e->cold[i].kind - e->keep < 3) return 0;
    for (i = 0; i < e->nc; i++) if (e->cold[i].branch > at) e->cold[i].relit = (uint16_t)(lit + 1);
    return 1;
}
static void se_ldlit(se_t *e, unsigned lit, unsigned r) { if (r == 4 && se_has4(e, lit)) return; se_aim(e, lit); se(e, 0xD000 | r << 8); }     /* MOV.L lit,Rr */
static void se_mova(se_t *e, unsigned lit) { se_aim(e, lit); se(e, 0xC700); }                           /* address -> R0 */
static void se_const(se_t *e, uint32_t v, unsigned r)
{
    if ((int32_t)v >= -128 && (int32_t)v < 128) S_MOVI(v, r);
    else if ((int32_t)v >= 128 && (int32_t)v < 256) { S_MOVI(v, r); S_EXTUB(r, r); }
    else se_ldlit(e, se_word(e, v), r);
}
static void se_addc(se_t *e, uint32_t v, unsigned r, unsigned tmp)
{
    if (!v) return;
    if ((int32_t)v >= -128 && (int32_t)v < 128) S_ADDI(v, r);
    else if ((int32_t)v >= -256 && (int32_t)v < 254) { int32_t h = (int32_t)v / 2; S_ADDI(h, r); S_ADDI((int32_t)v - h, r); }
    else { se_const(e, v, tmp); S_ADD(tmp, r); }
}
/* shift by a constant; kind 0 left, 1 right, 2 right arithmetic; n 1..31 */
static void se_shift(se_t *e, unsigned r, unsigned kind, unsigned n, unsigned tmp)
{
    static const uint8_t cost[33] = { 0,1,1,2,2,3,3,4,1,2,2,3,3,4,4,5,1,2,2,3,3,4,4,5,2,3,3,4,4,5,5,6,0 };
    if (kind == 2) { if (n == 1) S_SHAR(r); else if (n == 2) { S_SHAR(r); S_SHAR(r); } else { S_MOVI(-(int)n, tmp); S_SHAD(tmp, r); } return; }
    if (cost[n] > 2) { S_MOVI(kind ? -(int)n : (int)n, tmp); S_SHLD(tmp, r); return; }
    while (n >= 16) { if (kind) S_SHLR16(r); else S_SHLL16(r); n -= 16; }
    while (n >= 8) { if (kind) S_SHLR8(r); else S_SHLL8(r); n -= 8; }
    while (n >= 2) { if (kind) S_SHLR2(r); else S_SHLL2(r); n -= 2; }
    if (n) { if (kind) S_SHLR(r); else S_SHLL(r); }
}
/* BT, BF to a place not known yet; se_here() aims it. true: branches when T is `t` */
static unsigned se_br(se_t *e, int t) { unsigned at = e->n; se(e, t ? 0x8900 : 0x8B00); return at; }
static unsigned se_bra(se_t *e) { unsigned at = e->n; se(e, 0xA000); return at; }
static void se_to(se_t *e, unsigned at, unsigned to)
{
    int d = (int)to - (int)at - 2;
    if (at >= SE_CODE || to > SE_CODE) return;
    if ((e->code[at] & 0xF000) == 0xA000) e->code[at] = (uint16_t)(0xA000 | (d & 0xFFF));
    else if (d < -128 || d > 127) e->bad = 1;
    else e->code[at] = (uint16_t)((e->code[at] & 0xFF00) | (d & 0xFF));
}
static void se_here(se_t *e, unsigned at) { se_to(e, at, e->n); if (e->label) e->label = e->n + 1; }
/* bytes the block takes; the literals must stay within 1020 bytes of their first use */
static unsigned se_size(const se_t *e) { return ((e->n + 1) & ~1u) * 2 + e->np * 4; }
static int se_done(se_t *e, uint8_t *to)
{
    unsigned i, pool;
    if (e->n & 1) S_NOP();
    pool = e->n * 2;
    if (e->bad || e->nc) return 0;
    for (i = 0; i < e->nf; i++) {
        unsigned at = e->fix[i].at * 2, d = pool + e->fix[i].lit * 4 - (at & ~3u) - 4;
        if (d > 1020) return 0;
        e->code[e->fix[i].at] |= (uint16_t)(d >> 2);
    }
    memcpy(to, e->code, pool);
    memcpy(to + pool, e->pool, e->np * 4);
    return 1;
}
/* ------------------------------------------------------------------ order
 * The SH-4 starts two instructions at a time when they are of different kinds (or simple moves and
 * tests), and what was loaded is there two cycles later. So between branches and their targets the
 * instructions are put into an order that has fewer gaps. */
enum { SU_MT, SU_EX, SU_LS, SU_CO, SU_NO };                     /* NO: stays where it is */
#define SR_T (1u << 16)
#define SR_MAC (1u << 17)
#define SR_MEM (1u << 18)                                       /* the program's memory */
#define SR_CPU (1u << 19)                                       /* x86cpu, m68k: through R6 */
static unsigned se_what(unsigned op, uint32_t *rd, uint32_t *wr)
{
    unsigned n = op >> 8 & 15, m = op >> 4 & 15, k = op & 15, b = op & 0xFF;
    uint32_t N = 1u << n, M = 1u << m;
    *rd = *wr = 0;
    switch (op >> 12) {
    case 0:
        if (k >= 4 && k < 7) { *rd = N | M | 1; *wr = SR_MEM | SR_CPU; return SU_LS; }
        if (k >= 12 && k < 15) { *rd = M | 1 | SR_MEM | SR_CPU; *wr = N; return SU_LS; }
        if (k == 7) { *rd = N | M; *wr = SR_MAC; return SU_CO; }
        if (b == 0x29) { *rd = SR_T; *wr = N; return SU_EX; }
        if (b == 0x1A || b == 0x0A) { *rd = SR_MAC; *wr = N; return SU_CO; }
        if (op == 8 || op == 0x18) { *wr = SR_T; return SU_MT; }
        return SU_NO;
    case 1: *rd = N | M; *wr = n == 6 ? SR_CPU : SR_MEM; return SU_LS;
    case 2:
        if (k < 3) { *rd = N | M; *wr = SR_MEM; return SU_LS; }
        if (k >= 4 && k < 7) { *rd = N | M; *wr = SR_MEM | N; return SU_LS; }
        *rd = N | M;
        if (k == 8 || k == 12) { *wr = SR_T; return SU_MT; }
        if (k == 14 || k == 15) { *wr = SR_MAC; return SU_CO; }
        *wr = N; return k == 3 || k == 7 ? SU_NO : SU_EX;
    case 3:
        *rd = N | M;
        if (k == 0 || k == 2 || k == 3 || k == 6 || k == 7) { *wr = SR_T; return SU_MT; }
        if (k == 5 || k == 13) { *wr = SR_MAC; return SU_CO; }
        *wr = N;
        if (k == 10 || k == 14) { *rd |= SR_T; *wr |= SR_T; }
        if (k == 11 || k == 15) *wr |= SR_T;
        return k == 1 || k == 4 || k == 9 ? SU_NO : SU_EX;
    case 4:
        *rd = *wr = N;
        switch (b) {
        case 0x24: case 0x25: *rd |= SR_T; /* fall through */
        case 0x00: case 0x01: case 0x20: case 0x21: case 0x04: case 0x05: case 0x10: *wr |= SR_T; return SU_EX;
        case 0x08: case 0x18: case 0x28: case 0x09: case 0x19: case 0x29: return SU_EX;
        case 0x11: case 0x15: *wr = SR_T; return SU_MT;
        }
        *rd |= M; return k == 12 || k == 13 ? SU_EX : SU_NO;
    case 5: *rd = M | (m == 6 ? SR_CPU : SR_MEM); *wr = N; return SU_LS;
    case 6:
        *rd = M; *wr = N;
        if (k == 3) return SU_MT;
        if (k < 7) { *rd |= SR_MEM; if (k > 3) *wr |= M; return SU_LS; }
        if (k == 10) { *rd |= SR_T; *wr |= SR_T; }
        return SU_EX;
    case 7: *rd = *wr = N; return SU_EX;
    case 8:
        if (n < 2) { *rd = M | 1; *wr = SR_MEM | SR_CPU; return SU_LS; }
        if (n == 4 || n == 5) { *rd = M | SR_MEM | SR_CPU; *wr = 1; return SU_LS; }
        if (n == 8) { *rd = 1; *wr = SR_T; return SU_MT; }
        return SU_NO;
    case 12:
        if (n == 7) { *wr = 1; return SU_EX; }
        *rd = 1;
        if (n == 8) { *wr = SR_T; return SU_MT; }
        *wr = 1; return n > 8 && n < 12 ? SU_EX : SU_NO;
    case 13: *wr = N; return SU_LS;
    case 14: *wr = N; return SU_MT;
    }
    return SU_NO;
}
#define SE_RUN 24                       /* (its time goes with the square) */
static struct { uint32_t rd, wr; uint8_t unit; } se_ops[SE_CODE + 2];     /* what se_order() found out */
static void se_run(se_t *e, unsigned from, unsigned n, int branch)
{
    static uint32_t rd[SE_RUN], wr[SE_RUN];
    static uint16_t was[SE_RUN], to[SE_RUN];
    static uint8_t unit[SE_RUN], far_[SE_RUN], left[SE_RUN], when[SE_RUN], many[SE_RUN], edge[SE_RUN][SE_RUN];   /* edge: j << 2 | how many cycles after i it starts at least */
    uint8_t ready[SE_RUN];
    unsigned i, j, k, cycle = 0, nr = 0, f;
    int moved = 0;
    for (i = 0; i < n; i++) { was[i] = e->code[from + i]; rd[i] = se_ops[from + i].rd; wr[i] = se_ops[from + i].wr; unit[i] = se_ops[from + i].unit; left[i] = when[i] = 0; }
    for (i = n; i--; ) {
        uint32_t ri = rd[i], wi = wr[i];
        unsigned far = branch && (wi & SR_T) ? 1 : 0, m = 0;
        for (j = i + 1; j < n; j++) {
            unsigned l;
            if (!((wi & (rd[j] | wr[j])) | (ri & wr[j]))) continue;
            if (wi & rd[j]) l = unit[i] == SU_LS && (wi & rd[j] & 0xFFFF) && !((was[i] & 0xF00F) >= 0x6004 && (was[i] & 0xF00F) < 0x6007 && !(rd[j] & 1u << (was[i] >> 8 & 15))) ? 2 : unit[i] == SU_CO ? 3 : 1;
            else l = (wi & wr[j]) != 0;
            edge[i][m++] = (uint8_t)(j << 2 | l); left[j]++;
            if (far_[j] + l > far) far = far_[j] + l;
        }
        far_[i] = (uint8_t)far; many[i] = (uint8_t)m;
    }
    for (i = 0; i < n; i++) if (!left[i]) ready[nr++] = (uint8_t)i;
    for (k = 0; k < n; ) {
        int took = -1, slot;
        for (slot = 0; slot < 2 && k < n; slot++) {
            int best = -1;
            unsigned at = 0;
            for (f = 0; f < nr; f++) {
                i = ready[f];
                if (when[i] > cycle) continue;
                if (slot && (unit[i] == SU_CO || (unit[i] == took && took != SU_MT))) continue;
                if (best < 0 || far_[i] > far_[best] || (far_[i] == far_[best] && (!slot && (unit[best] == SU_MT) != (unit[i] == SU_MT) ? unit[best] == SU_MT : (int)i < best))) { best = (int)i; at = f; }
            }
            if (best < 0) break;
            took = unit[best]; ready[at] = ready[--nr]; moved |= k != (unsigned)best; to[k++] = (uint16_t)best;
            for (f = 0; f < many[best]; f++) {
                unsigned l = edge[best][f] & 3;
                j = edge[best][f] >> 2;
                if (cycle + l > when[j]) when[j] = (uint8_t)(cycle + l);
                if (!--left[j]) ready[nr++] = (uint8_t)j;
            }
            if (took == SU_CO) break;
        }
        cycle++;
    }
    if (!moved) return;
    for (k = 0; k < n; k++) e->code[from + k] = was[to[k]];
    for (f = 0; f < e->nf; f++) if (e->fix[f].at >= from && e->fix[f].at < from + n) { for (k = 0; to[k] != e->fix[f].at - from; k++) ; e->fix[f].at = (uint16_t)(from + k); }
}
/* after the last of the code, with every branch aimed; `at`: n more places something jumps to */
static void se_order(se_t *e, const unsigned *at, unsigned n)
{
    static uint8_t mark[SE_CODE + 2];
    unsigned i, from;
    if (e->bad) return;
    memset(mark, 0, e->n + 2);
    for (i = 0; i < n; i++) mark[at[i] / 2] = 1;
    for (i = 0; i < e->n; i++) {
        unsigned op = e->code[i], k = op >> 8;
        if (k == 0x89 || k == 0x8B || k == 0x8D || k == 0x8F) mark[(i + 2 + (int8_t)op) % (SE_CODE + 2)] = 1;
        else if (op >> 12 == 0xA) mark[(i + 2 + ((int32_t)((uint32_t)op << 20) >> 20)) % (SE_CODE + 2)] = 1;
    }
    for (from = i = 0; i < e->n; i++) {
        unsigned op = e->code[i], k = op >> 8, br = k == 0x89 || k == 0x8B;
        int slot = op >> 12 == 0xA || op >> 12 == 0xB || k == 0x8D || k == 0x8F || (op & 0xF0DF) == 0x400B || (op & 0xF0DF) == 0x0003 || op == 0x000B;
        if (i > from && (mark[i] || i - from >= SE_RUN)) { if (i - from > 2) se_run(e, from, i - from, 0); from = i; }
        if (op >> 12 == 13 && i + 2 < e->n && e->code[i + 1] == 0x402B) { if (i - from > 2) se_run(e, from, i - from, 0); i += 2; from = i + 1; continue; }     /* this is changed later */
        if (!br && !slot) se_ops[i].unit = (uint8_t)se_what(op, &se_ops[i].rd, &se_ops[i].wr);
        if (br || slot || se_ops[i].unit == SU_NO) {
            if (i - from > 2) se_run(e, from, i - from, br);
            if (slot) i++;
            from = i + 1;
        }
    }
    if (e->n - from > 2 && from < e->n) se_run(e, from, e->n - from, 0);
}
#endif
