/* Functions of ours for those of the libraries in the programs. (c) 2027 Pascal Papara. GPL v3 or later. */
#ifndef NATIVE_H
#define NATIVE_H
#include "gc.h"
typedef struct { int (*run)(void); const char *name; } Native;     /* takes the registers of the processor; 0: it did nothing */
extern const Native natives[]; extern const int native_count;
int native_at(u32 at); u32 native_sum(u32 at, int words);
#endif
