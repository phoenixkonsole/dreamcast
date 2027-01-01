/* Quick packing for save states (pack.c). */
#pragma once
#include <stddef.h>
size_t pack(const void *from, size_t n, void *to, size_t room);        /* 0: does not fit */
int unpack(const void *from, size_t n, void *to, size_t size);         /* 0: exactly size bytes came out */
/* The same through a buffer. turn makes room in it when writing, and brings the next bytes when reading: it changes p and
 * end; not 0: that cannot be. Without it the buffer is all there is. */
typedef struct Flow { unsigned char *p, *end; int (*turn)(struct Flow *); } Flow;
int pack_flow(const void *from, size_t n, Flow *f);                    /* 0: done */
int unpack_flow(Flow *f, void *to, size_t size);
