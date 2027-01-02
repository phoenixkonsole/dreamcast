/* Between iop.c, the native programs of the second processor, and iopk.c, which runs the ones that games bring along.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef IOPK_H
#define IOPK_H
#include "ps2.h"
#define CMD_BUF 0x1F8000u                   /* where packets go to */
#define DATA_BUF 0x1C0000u                  /* and the arguments of a call of a native program */
#define IOP_TEXT 0x1F9000u                  /* packets for the handlers of modules */
#define BACK_BUF 0x1FB000u                  /* what the main processor answers to SDRDRV */
#define MAIL 32                             /* words in a packet */
/* iopk.c */
void iopk_reset(void); void iopk_vblank(void);
int iopk_load(const char *name, const u8 *file, u32 n, const char *args, u32 nargs, int id, const u32 *w);     /* 1: it runs, and answers the packet w when it has started. 0: not one for here */
int iopk_bind(u32 sid, u32 *sd, u32 *buf, u32 *cbuf); int iopk_call(const u32 *w); int iopk_command(const u32 *w, u32 words); int iopk_any(void); int iopk_answered(const u32 *w);
u32 iop_alloc(int how, u32 n, u32 where); int iop_free(u32 a);
/* iop.c */
u32 *iop_packet(u32 cmd, int words); void iop_soon(u32 cycles); void iop_when_idle(void); void iop_answer(const u32 *w, int kind, u32 sd, u32 buf, u32 cbuf); void iop_to_ee(u32 to, const void *s, u32 n);
int iop_open(const char *name, u32 flags), iop_close(int i), iop_read(int i, void *to, u32 n), iop_write(int i, const void *s, u32 n), iop_seek(int i, s32 to, int how);
u32 iop_sd(int fn, u32 a, u32 b); void iop_spu_send(u32 from, u32 to, u32 n); void iop_ring(u32 mode, u32 from, u32 size, u32 first);
#endif
