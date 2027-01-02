#ifndef NV2A_H
#define NV2A_H
#include "x.h"
extern u32 vsh_code[136][4]; extern float vsh_c[192][4];
void vsh_changed(int slot); void vsh_run(int start, float in[16][4], float out[16][4]);
void gpu_method(u32 m, u32 v);              /* class 97, the 3D engine: gpu.c */
void gpu_methods(u32 m, u32 step, const u32 *v, u32 n); void gpu_reset(void); void gpu_flip(u32 address);
int gpu_drew(u32 address);                  /* the chip drew into the picture there, not the program */
u32 dma_base(u32 handle);
extern struct NvStats { u32 draws, tris, verts, textures, texels, shown, words; } nv_stats;
#endif
