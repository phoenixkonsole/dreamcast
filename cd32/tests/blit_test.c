/* Random blits: prints a sum of all they leave, to compare two versions of ../sys/chip.c: cc -DCHIP='"old/chip.c"' ... */
#include <stdio.h>
#include <stdlib.h>
#ifndef CHIP
#define CHIP "../sys/chip.c"
#endif
#include CHIP
static uint8_t mem[RAM_SIZE + 64] __attribute__((aligned(64))), map[(RAM_SIZE >> 8) + 2]; uint8_t *ram = mem, *code_map = map;
static uint64_t rs = 88172645463325252ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static uint32_t dirty; void code_written(uint32_t a, uint32_t n) { dirty = (dirty ^ a ^ n) * 16777619u; }
int main(int n, char **v)
{
    static const uint16_t often[] = { 0xFCA, 0xFF2, 0xFE2, 0x9F0, 0xDFC, 0xBFA, 0xB0A, 0x7CA, 0x100, 0x1FF }; uint32_t sum = 0; int i, k, t = n > 1 ? atoi(v[1]) : 20000;
    memset(map, 1, sizeof map); 
#ifdef OLD
    fill_init();
#endif
    for (i = 0; i < 0x20000; i++) mem[i] = (uint8_t)rnd();
    for (k = 0; k < t; k++) {
        int w = 1 + (int)(rnd() % 12), h = 1 + (int)(rnd() % 14);
        for (i = 0; i < 4; i++) { C.bltpt[i] = 0x4000 + (rnd() % 0x14000 & ~1u); C.bltmod[i] = (int16_t)((int)(rnd() % 80 - 20) & ~1); C.bltdat[i] = (uint16_t)rnd(); }
        if (rnd() % 4 == 0) C.bltpt[3] = C.bltpt[rnd() % 3] + (rnd() % 16 & ~1u);
        C.bltcon0 = (uint16_t)(rnd() & 1 ? rnd() : often[rnd() % 10] | (rnd() & 1 ? rnd() & 0xF000 : 0)); C.bltcon1 = (uint16_t)(rnd() & 0xF000); C.bltbhold = (uint16_t)rnd();
        if (rnd() % 3 == 0) C.bltcon1 |= 2; if (rnd() % 4 == 0) { C.bltcon1 |= rnd() & 0x1C; if (rnd() & 1) C.bltcon1 &= 0xFFF; }
        if (rnd() % 3 == 0) { C.bltcon0 &= 0xFFF; C.bltcon1 &= 0xFFF; }
        if (rnd() % 6 == 0) C.bltcon0 = (uint16_t)(0x9F0 | (rnd() & 0xF000));
        C.bltafwm = C.bltalwm = 0xFFFF; if (rnd() & 1) C.bltafwm = (uint16_t)rnd(); if (rnd() & 1) C.bltalwm = (uint16_t)rnd();
        sum = (sum ^ blit_area(w, h)) * 16777619u;
        for (i = 0; i < 4; i++) sum = (sum ^ C.bltpt[i]) * 16777619u; for (i = 0; i < 3; i++) sum = (sum ^ C.bltdat[i]) * 16777619u; sum = (sum ^ C.bltbhold ^ C.bltzero) * 16777619u;
        if (k % 256 == 255 || k == t - 1) for (i = 0; i < 0x20000; i += 4) sum = (sum ^ *(uint32_t *)(void *)(mem + i)) * 16777619u;
    }
    printf("%d blits, sum %08x\n", t, sum);
    return 0;
}
