/* Quick packing for save states (pack.c). */
#pragma once
#include <stddef.h>
size_t pack(const void *from, size_t n, void *to, size_t room);        /* 0: does not fit */
int unpack(const void *from, size_t n, void *to, size_t size);         /* 0: exactly size bytes came out */
