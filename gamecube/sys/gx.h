/* The graphics chip, seen from the rest. (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef GX_H
#define GX_H
#include "gc.h"
#include "draw.h"
#define FIFO_SIZE 65536
extern u32 fifo[FIFO_SIZE / 4 + 16], fifo_state[2];     /* what the program has sent, in the order of the memory; bytes */
#define fifo_n fifo_state[0]
#define fifo_most fifo_state[1]                     /* 0 while the processor does not send to it: for jit_asm.S */
void gx_reset(void);
void gx_run(void);                                  /* works off the fifo */
void gx_list(u32 at, u32 n);                        /* a list of commands in memory */
void gx_flushed(u32 a, u32 n);                      /* the program has written this out of its cache: textures there may be new */
void gx_forget(void);                               /* all textures */
void gx_frame(void);                                /* a picture is shown */
extern u32 gx_picture;                              /* counts pictures that were copied for the screen */
extern u32 gx_xfb[4];                               /* where the last ones went */
/* by hw.c */
void pe_token(u32 v, int irq); void pe_finish(void);
/* tex.c */
typedef struct { u32 at, pal; u16 w, h; u8 format, pal_format, wrap_s, wrap_t, smooth, alpha; } TexWanted;
typedef struct { int tex; float su, sv; u8 alpha; } TexGot;      /* su, sv: what part of the texture is used; alpha: 0 none, 1 on or off, 2 more */
int tex_get(const TexWanted *w, const void *bake, u32 bake_key, TexGot *got);
void tex_flushed(u32 a, u32 n); void tex_forget(void); void tex_frame(void); void tex_target(u32 at, int w, int h, int tex, int tw, int th);
extern u32 (*tex_bake)(const void *how, u32 argb);
#endif
