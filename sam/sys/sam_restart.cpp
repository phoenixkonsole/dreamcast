// The console starts the program anew for every level after the first. A level
// needs nearly all of the memory, and after one has been there the free memory is in
// pieces; a new start is as good as the first one, always. What has to stay lies below
// the program, where the start block of the disc was. GNU GPL v2.
#ifdef __DREAMCAST__
#include <kos.h>
#include <arch/arch.h>
#include <kos/linker.h>
#include <dc/pvr.h>
#include <dc/sound/sound.h>
#include <stdlib.h>
#include <string.h>
#include "sam_save.h"
#include "sam_input.h"

extern unsigned long samFrame;

namespace {

struct Kept {
    char magic[8];
    unsigned sum;
    unsigned long frame;
    SamSave save;
    SamNext next;
    SamControls controls;
};
Kept *const kept = (Kept *)0xAC009000;  // not through the cache

unsigned Sum(const Kept &k) {
    unsigned s = 1;
    for (const unsigned char *p = (const unsigned char *)&k.frame; p < (const unsigned char *)(&k + 1); ++p) s = s * 31 + *p;
    return s;
}

}  // namespace

extern "C" {
extern unsigned _arch_old_sr, _arch_old_vbr, _arch_old_stack, _arch_old_fpscr;
void hardware_shutdown(void);
void timer_shutdown(void);
unsigned char *Sam_FirstData(unsigned &at, unsigned &size);
}

int Sam_KeptPlayers(void) {
    if (getenv("SAM_PLAYERS")) return atoi(getenv("SAM_PLAYERS"));
    Kept k;
    memcpy(&k, kept, sizeof(k));
    return !memcmp(k.magic, "SAMNEXT", 8) && k.sum == Sum(k) ? k.next.players : 0;
}

bool Sam_Restarted(void) {
    Kept k;
    memcpy(&k, kept, sizeof(k));
    kept->magic[0] = 0;
    if (memcmp(k.magic, "SAMNEXT", 8) || k.sum != Sum(k)) return false;
    samSave = k.save;
    samNext = k.next;
    samControls = k.controls;
    samFrame = k.frame;
    return true;
}

bool Sam_Restart(void) {
    unsigned at, size;
    unsigned char *data = Sam_FirstData(at, size);
    if (!data) return false;
    Kept k;
    memset(&k, 0, sizeof(k));
    memcpy(k.magic, "SAMNEXT", 8);
    k.save = samSave;
    k.next = samNext;
    k.controls = samControls;
    k.frame = samFrame;
    k.sum = Sum(k);
    memcpy(kept, &k, sizeof(k));
    printf("[SAM] new start for %s\n", samNext.level);

    pvr_wait_ready();
    snd_shutdown();
    hardware_shutdown();
    irq_disable();
    timer_shutdown();
    pvr_shutdown();
    irq_shutdown();
    // From here on nothing may use a variable of the program: they get the values
    // they had on the disc. The rest is cleared by the start code.
    // sr changes the bank of r0 to r7, so what is still needed then is in others.
    register unsigned sr asm("r8") = _arch_old_sr, vbr asm("r9") = _arch_old_vbr, fpscr asm("r10") = _arch_old_fpscr,
                      stack asm("r11") = _arch_old_stack, start asm("r12") = 0xAC010000;
    unsigned *to = (unsigned *)(at | 0x20000000);
    const unsigned *from = (const unsigned *)data, *end = (const unsigned *)(data + size);
    dcache_purge_all();
    while (from < end) *to++ = *from++;
    __asm__ __volatile__(
        "ldc %0,sr\n\t"
        "ldc %1,vbr\n\t"
        "lds %2,fpscr\n\t"
        "mov %3,r15\n\t"
        "lds.l @r15+,pr\n\t"
        "jmp @%4\n\t"
        "nop\n"
        : : "r"(sr), "r"(vbr), "r"(fpscr), "r"(stack), "r"(start));
    __builtin_unreachable();
}
#endif
