/* (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef NATIVE_H
#define NATIVE_H
/* doubles are in two registers: a0 a1, a2 a3, v0 v1, the lower half first; floats in f12 and f0 */
enum { N_NONE, N_ADD, N_SUB, N_MUL, N_DIV, N_CMP, N_CMPG, N_EXTEND, N_TRUNC, N_FROMINT, N_TOINT, N_TOUINT, N_COPY, N_FILL, N_MATRIX, N_VERTEX, N_LAST };     /* CMP: -1, 0, 1; numbers that are none give 1, with CMPG -1 */
#ifndef __ASSEMBLER__
void native_look(u32 from, u32 to);                 /* after loading */
void native_add(u32 at, int what);
void native_copy(void), native_fill(void), native_matrix(void); int native_vertex(void);      /* memcpy, memset and a matrix (a0) from two others (a1 times a2, columns one after the other), with the registers of the program */
void plat_copy(u32 to, u32 from, u32 n);             /* memcpy; the machine may want to know where things come from */
int native_at(u32 at);                              /* N_ of a function, 0: it is none of them */
int native_length(u32 at); u32 native_sum(u32 at, int n);
/* quake.c */
void own_look(u32 from, u32 to); void lua_here(void);
extern int ge_models;                                /* the models of this program stay as they are, see model.h */
void quake_look(u32 from, u32 to); int quake_over(u32 at, float z);
#endif
#endif
