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
typedef struct { uint16_t branch, branch2, back; uint8_t kind, areg, dst, extra; uint16_t site; } se_cold;
typedef struct {
    uint16_t code[SE_CODE];
    uint32_t pool[SE_POOL];
    uint8_t own[SE_POOL];               /* not shared: something writes to it later */
    se_fix fix[SE_FIX];                 /* PC-relative loads (MOV.L, MOVA) to be aimed at the pool */
    se_cold cold[SE_COLD];
    unsigned n, np, nf, nc;
    int bad;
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
#define S_ROTL(n)       se(e, 0x4004 | (n) << 8)
#define S_ROTR(n)       se(e, 0x4005 | (n) << 8)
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
    unsigned i;
    for (i = 0; i < e->np; i++) if (!e->own[i] && e->pool[i] == v) return i;
    i = se_own(e, v); e->own[i] = 0;
    return i;
}
static void se_aim(se_t *e, unsigned lit) { if (e->nf < SE_FIX) { e->fix[e->nf].at = (uint16_t)e->n; e->fix[e->nf++].lit = (uint16_t)lit; } else e->bad = 1; }
static void se_ldlit(se_t *e, unsigned lit, unsigned r) { se_aim(e, lit); se(e, 0xD000 | r << 8); }     /* MOV.L lit,Rr */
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
static void se_here(se_t *e, unsigned at) { se_to(e, at, e->n); }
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
#endif
