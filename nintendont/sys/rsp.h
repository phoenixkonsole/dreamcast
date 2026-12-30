/* The signal processor of the N64, see rsp.c. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef RSP_H
#define RSP_H
#include "n64.h"
typedef union { s16 s[8]; u16 u[8]; u32 w[4]; } Vec __attribute__((aligned(16)));     /* element 0 first, whatever the machine */
typedef struct {
	u32 r[32];
	Vec v[32];
	u16 al[8]; s32 ah[8];               /* accumulator: the lower 16 bits, and the upper 32 as one number */
	u8 co[8], ne[8], cl[8], ch[8], ce[8];   /* VCO low, high; VCC low, high; VCE: 0 or 1 */
	u32 pc, npc;
	s16 divin, divout; int divdp;
	int polls, going;
} Rsp;
extern Rsp rsp;
extern void (*const rsp_vector[64])(u32 op);
void rsp_load(u32 op); void rsp_store(u32 op);      /* vector loads and stores */
void rsp_move(u32 op);                              /* mfc2, cfc2, mtc2, ctc2 */
u32 rsp_mfc0(int r); void rsp_mtc0(int r, u32 v);
void rsp_init(void);
s32 rsp_reciprocal(s32 in);
void (*rsp_known(u32 pc))(void);                    /* rspknown.c: a loop at this place that can be done natively */
extern int rsp_known_whole;                         /* it is not a loop but all up to the return */
extern int rsp_known_off;
extern int rsp_new, rsp_jit_off;                    /* its instruction memory has changed; for tests */
int rsp_interpret(int many);                        /* 0: it has stopped or waits */
#endif
