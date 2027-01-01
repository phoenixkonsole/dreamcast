/* (c) 2026 Pascal Papara. GPL v2 or later. */
#ifndef SMALL_H
#define SMALL_H
#include <stdint.h>
#ifndef NEO_H
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
#endif
enum { SMALL_LENS = 26, SMALL_FAR = 24, SMALL_CODES = 256 + SMALL_LENS + SMALL_FAR };
int small_codes(const u8 *bits);                    /* how many bits each code has: bytes, lengths, distances; 0 is right */
int small_unpack(const void *from, const void *end, u32 *to);
#endif
