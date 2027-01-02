/* Programs for corners: what vsh.c (carries them out) and vshjit.c (translates them) have in common. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef VSH_H
#define VSH_H
#include <stddef.h>
enum { I_NOP, I_MOV, I_MUL, I_ADD, I_MAD, I_DP3, I_DPH, I_DP4, I_DST, I_MIN, I_MAX, I_SLT, I_SGE, I_ARL };
typedef struct { u8 kind, reg, neg, sw[4]; } Src;
typedef struct { u8 mac, ilu, r, rmask, imask, ireg, omask, orb, omux, rel, last, v; u8 c; s16 out; Src s[3]; } Op;
const Op *vsh_op(int n); extern int vsh_generation;
/* the corner that comes in, the one that goes out, and what the translated code needs close by. Its places are known to vshjit.c */
extern struct VshMem { float in[16][4], out[16][4], r[12][4]; float tiny, little; const void *nothing; u32 limit; const void *middle; void (*fn[4])(float *); float tmp[4]; } vsh_mem;
/* code for the program that starts there, or NULL. need: for each part of the corner that goes out the components that somebody looks at (1 x, 2 y, 4 z, 8 w).
 * It is called with the address of in[8] */
void (*vsh_ready(int start, const u8 *need))(void);
#define VSH_GO(f) ((void (*)(float *))(f))(vsh_mem.in[8])
#endif
