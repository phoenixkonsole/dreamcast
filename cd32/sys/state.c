/* A saved state: all that the machine knows, kept in memory until the console is switched off. Chip and fast memory are packed in
 * blocks of 64 KB, the way LZ4 does it: a few letters as they are, then a copy of what was there before. */
#include <stdlib.h>
#include "cd32.h"
#define BLOCK 0x10000u
#define ROOM (BLOCK + BLOCK / 255 + 16)
static struct { uint8_t *p; uint32_t n; } block[RAM_SIZE / BLOCK + 1];
static uint8_t *regs; static uint32_t nregs, top, at; static int mode;      /* mode 0: count, 1: save, 2: load */
static void each(void *p, uint32_t n) { if (mode == 1) memcpy(regs + at, p, n); else if (mode == 2) memcpy(p, regs + at, n); at += n; }
static void walk(int m) { mode = m; at = 0; machine_state(each, m); chip_state(each); lisa_state(each); paula_state(each); poll_state(each); cia_state(each); floppy_state(each); akiko_state(each, m); cpu_state_(each, m); }

static uint8_t *length(uint8_t *o, uint32_t n) { for (; n >= 255; n -= 255) *o++ = 255; *o++ = (uint8_t)n; return o; }
static uint32_t pack(const uint8_t *s, uint32_t n, uint8_t *o0, uint16_t *seen)
{
    uint32_t i = 0, from = 0; uint8_t *o = o0;
    memset(seen, 0, 8192 * sizeof *seen);
    while (i + 12 < n) {
        uint32_t h = rd32(s + i) * 2654435761u >> 19, c = seen[h], k;
        seen[h] = (uint16_t)i;
        if (c >= i || rd32(s + c) != rd32(s + i)) { i += 2 + ((i - from) >> 6 & ~1u); continue; }       /* even places only: it is a 68000's memory */
        for (k = 4; i + k < n && s[c + k] == s[i + k]; k++) ;
        while (i > from && c && s[i - 1] == s[c - 1]) { i--; c--; k++; }
        {
            uint32_t lit = i - from, m = k - 4; uint8_t *t = o++;
            *t = (uint8_t)((lit < 15 ? lit : 15) << 4 | (m < 15 ? m : 15));
            if (lit >= 15) o = length(o, lit - 15);
            memcpy(o, s + from, lit); o += lit;
            *o++ = (uint8_t)(i - c); *o++ = (uint8_t)((i - c) >> 8);
            if (m >= 15) o = length(o, m - 15);
        }
        i = from = i + k; i += i & 1;
    }
    { uint32_t lit = n - from; *o++ = (uint8_t)((lit < 15 ? lit : 15) << 4); if (lit >= 15) o = length(o, lit - 15); memcpy(o, s + from, lit); o += lit; }
    return (uint32_t)(o - o0);
}
static void unpack(const uint8_t *s, uint32_t n, uint8_t *o)
{
    const uint8_t *end = s + n;
    for (;;) {
        unsigned t = *s++; uint32_t k = t >> 4, d; uint8_t v;
        if (k == 15) do { v = *s++; k += v; } while (v == 255);
        memcpy(o, s, k); o += k; s += k;
        if (s >= end) return;
        d = (uint32_t)s[0] | (uint32_t)s[1] << 8; s += 2; k = t & 15;
        if (k == 15) do { v = *s++; k += v; } while (v == 255);
        k += 4;
        if (d >= k) { memcpy(o, o - d, k); o += k; } else if (d == 1) { memset(o, o[-1], k); o += k; } else while (k--) { *o = o[-(int32_t)d]; o++; }
    }
}
void state_forget(void) { uint32_t i; for (i = 0; i < sizeof block / sizeof *block; i++) { free(block[i].p); block[i].p = NULL; } free(regs); regs = NULL; }
/* how many bytes it takes, or 0: there is not enough memory for it, and no state any more */
uint32_t state_save(void)
{
    uint32_t i, sum; uint16_t *seen; uint8_t *room;
    state_forget(); jit_trim();
    walk(0); nregs = at; top = machine_top();
    seen = malloc(8192 * sizeof *seen); room = malloc(ROOM); regs = malloc(nregs); sum = nregs;
    if (!seen || !room || !regs) goto none;
    walk(1);
    for (i = 0; i < top / BLOCK; i++) {
        uint32_t n = pack(ram + i * BLOCK, BLOCK, room, seen);
        if (!(block[i].p = malloc(n))) goto none;
        memcpy(block[i].p, room, n); block[i].n = n; sum += n;
    }
    { void *spare = malloc(0x40000); if (!spare) goto none; free(spare); }                              /* the rest of the program needs some, too */
    free(seen); free(room); return sum;
none:
    free(seen); free(room); state_forget(); return 0;
}
int state_there(void) { return regs != NULL; }
int state_load(void)
{
    uint32_t i;
    if (!regs) return 0;
    for (i = 0; i < top / BLOCK; i++) unpack(block[i].p, block[i].n, ram + i * BLOCK);
    walk(2);
    return 1;
}
