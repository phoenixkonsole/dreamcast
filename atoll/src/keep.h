/* Atoll Nord: a mission on its way, small enough for a memory card. (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_KEEP_H
#define ATOLL_KEEP_H
#include <stdint.h>
int keep_pack(uint8_t *to, uint32_t most, int level);    /* what has changed since the mission began -> bytes, 0: no room */
int keep_level(const uint8_t *b, uint32_t size);         /* -1: not for this mission, or damaged */
int keep_unpack(const uint8_t *b, uint32_t size);        /* begins the mission and goes to that place; 0: done, otherwise it is at its start */
#endif
