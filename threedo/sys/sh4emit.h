/* Writes SH-4 machine code. Names as in the manual, operands in the manual's order (source, target). */
#ifndef SH4EMIT_H
#define SH4EMIT_H
#include <stdint.h>
extern uint16_t *sh_at;
static inline void sh_op(unsigned w) { *sh_at++ = (uint16_t)w; }
#define SH2(name, base) static inline void sh_##name(int m, int n) { sh_op((base) | n << 8 | m << 4); }
#define SH1(name, base) static inline void sh_##name(int n) { sh_op((base) | n << 8); }
SH2(mov, 0x6003) SH2(add, 0x300C) SH2(addc, 0x300E) SH2(sub, 0x3008) SH2(subc, 0x300A) SH2(and, 0x2009) SH2(or, 0x200B) SH2(xor, 0x200A)
SH2(not, 0x6007) SH2(neg, 0x600B) SH2(negc, 0x600A) SH2(tst, 0x2008) SH2(cmpeq, 0x3000) SH2(cmphs, 0x3002) SH2(cmpge, 0x3003) SH2(cmphi, 0x3006) SH2(cmpgt, 0x3007)
SH2(extub, 0x600C) SH2(extuw, 0x600D) SH2(extsb, 0x600E) SH2(extsw, 0x600F) SH2(swapb, 0x6008) SH2(swapw, 0x6009) SH2(xtrct, 0x200D)
SH2(shad, 0x400C) SH2(shld, 0x400D) SH2(mull, 0x0007) SH2(mulsw, 0x200F) SH2(muluw, 0x200E) SH2(dmulsl, 0x300D) SH2(dmulul, 0x3005) SH2(div0s, 0x2007)
SH2(ldl, 0x6002) SH2(ldw, 0x6001) SH2(ldb, 0x6000) SH2(stl, 0x2002) SH2(stw, 0x2001) SH2(stb, 0x2000)       /* @Rm,Rn   Rm,@Rn */
SH2(ldlp, 0x6006) SH2(ldwp, 0x6005) SH2(ldbp, 0x6004) SH2(stlm, 0x2006) SH2(stwm, 0x2005) SH2(stbm, 0x2004)  /* @Rm+,Rn  Rm,@-Rn */
SH2(ldlx, 0x000E) SH2(ldwx, 0x000D) SH2(ldbx, 0x000C) SH2(stlx, 0x0006) SH2(stwx, 0x0005) SH2(stbx, 0x0004)  /* @(R0,Rm),Rn  Rm,@(R0,Rn) */
SH1(movt, 0x0029) SH1(cmppz, 0x4011) SH1(cmppl, 0x4015) SH1(shll, 0x4000) SH1(shlr, 0x4001) SH1(shar, 0x4021) SH1(shal, 0x4020) SH1(rotl, 0x4004) SH1(rotr, 0x4005)
SH1(rotcl, 0x4024) SH1(rotcr, 0x4025) SH1(shll2, 0x4008) SH1(shlr2, 0x4009) SH1(shll8, 0x4018) SH1(shlr8, 0x4019) SH1(shll16, 0x4028) SH1(shlr16, 0x4029)
SH1(jmp, 0x402B) SH1(jsr, 0x400B) SH1(stsmacl, 0x001A) SH1(stsmach, 0x000A) SH1(ldspr, 0x402A) SH1(stspr, 0x002A) SH1(dt, 0x4010) SH1(ocbi, 0x0093) SH1(pref, 0x0083)
static inline void sh_ldld(int d, int m, int n) { sh_op(0x5000 | n << 8 | m << 4 | d >> 2); } /* @(d,Rm),Rn */
static inline void sh_stld(int m, int d, int n) { sh_op(0x1000 | n << 8 | m << 4 | d >> 2); } /* Rm,@(d,Rn) */
static inline void sh_ldwd(int d, int m) { sh_op(0x8500 | m << 4 | d >> 1); }                  /* @(d,Rm),R0 */
static inline void sh_stwd(int d, int n) { sh_op(0x8100 | n << 4 | d >> 1); }                  /* R0,@(d,Rn) */
static inline void sh_ldlg(int d) { sh_op(0xC600 | d >> 2); }                                  /* @(d,GBR),R0 */
static inline void sh_stlg(int d) { sh_op(0xC200 | d >> 2); }
static inline void sh_ldwg(int d) { sh_op(0xC500 | d >> 1); }
static inline void sh_stwg(int d) { sh_op(0xC100 | d >> 1); }
static inline void sh_movi(int i, int n) { sh_op(0xE000 | n << 8 | (i & 255)); }
static inline void sh_addi(int i, int n) { sh_op(0x7000 | n << 8 | (i & 255)); }
static inline void sh_cmpeqi(int i) { sh_op(0x8800 | (i & 255)); }
static inline void sh_tsti(int i) { sh_op(0xC800 | i); }
static inline void sh_andi(int i) { sh_op(0xC900 | i); }
static inline void sh_xori(int i) { sh_op(0xCA00 | i); }
static inline void sh_ori(int i) { sh_op(0xCB00 | i); }
static inline void sh_nop(void) { sh_op(9); }
static inline void sh_clrt(void) { sh_op(8); }
static inline void sh_sett(void) { sh_op(0x18); }
static inline void sh_rts(void) { sh_op(0xB); }
/* Branches forward are written with distance 0 and mended with sh_mend() once the target is known. */
static inline uint16_t *sh_bt(void) { sh_op(0x8900); return sh_at - 1; }
static inline uint16_t *sh_bf(void) { sh_op(0x8B00); return sh_at - 1; }
static inline uint16_t *sh_bts(void) { sh_op(0x8D00); return sh_at - 1; }
static inline uint16_t *sh_bfs(void) { sh_op(0x8F00); return sh_at - 1; }
static inline uint16_t *sh_bra(void) { sh_op(0xA000); return sh_at - 1; }
void sh_mend(uint16_t *branch, const uint16_t *target); /* stops the program if it is too far */
void sh_flush(void *from, void *to);                    /* new code: write back data cache, clear instruction cache */
void sh_shift(int n, int by, int tmp);                  /* Rn << by, or >> -by (logical) */
void sh_shiftar(int n, int by, int tmp);                /* Rn >> by with sign */
#endif
