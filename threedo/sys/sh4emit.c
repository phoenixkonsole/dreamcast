#include "sh4emit.h"
#include <stdio.h>
#include <stdlib.h>
uint16_t *sh_at;
void sh_mend(uint16_t *b, const uint16_t *t) {
    int d = (int)(t - b) - 2;
    if((*b & 0xF000) == 0xA000 || (*b & 0xF000) == 0xB000) { if(d < -2048 || d > 2047) goto far; *b = (*b & 0xF000) | (d & 0xFFF); return; }
    if(d < -128 || d > 127) goto far;
    *b = (*b & 0xFF00) | (d & 255);
    return;
far:
    printf("sh4emit: branch of %d too far\n", d); abort();
}
#ifdef _arch_dreamcast
#include <arch/cache.h>
void sh_flush(void *from, void *to) {
    uintptr_t a = (uintptr_t)from & ~31, n = (uintptr_t)to - a;
    dcache_flush_range(a, n); icache_flush_range(a, n);
}
#else
#include <sys/syscall.h>
#include <unistd.h>
void sh_flush(void *from, void *to) {
#ifdef __sh__
    syscall(__NR_cacheflush, from, (char *)to - (char *)from, 3);
#endif
}
#endif
void sh_shift(int n, int by, int tmp) {
    int k = by < 0 ? -by : by, left = by > 0;
    static const signed char steps[33] = {0,1,1,2,2,3,3,9,1,2,2,3,3,9,9,9,1,2,2,3,3,9,9,9,2,3,3,9,9,3,3,2,1};
    if(!k) return;
    if(k >= 32) { sh_movi(0, n); return; }
    if(k == 31 && left) { sh_rotr(n); sh_movi(1, tmp); sh_rotr(tmp); sh_and(tmp, n); return; }
    if(k == 31) { sh_shll(n); sh_movt(n); return; }
    if(steps[k] > 2) { sh_movi(by, tmp); sh_shld(tmp, n); return; }
    if(k >= 16) { if(left) sh_shll16(n); else sh_shlr16(n); k -= 16; }
    if(k >= 8) { if(left) sh_shll8(n); else sh_shlr8(n); k -= 8; }
    while(k >= 2) { if(left) sh_shll2(n); else sh_shlr2(n); k -= 2; }
    if(k) { if(left) sh_shll(n); else sh_shlr(n); }
}
void sh_shiftar(int n, int by, int tmp) {
    if(by >= 31) { sh_shll(n); sh_subc(n, n); return; }
    if(by <= 2) { while(by--) sh_shar(n); return; }
    if(by == 16) { sh_swapw(n, n); sh_extsw(n, n); return; }
    sh_movi(-by, tmp); sh_shad(tmp, n);
}
