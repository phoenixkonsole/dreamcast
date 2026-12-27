/* make PROFILE=1: where the time goes, a sample every half millisecond. tools/profile.py reads the log. MIT licence. */
#ifdef CM_PROFILE
#include <kos.h>
#include <arch/timer.h>
#include "dc.h"

extern char _start[], etext[];
#define N 40000
static uint16_t hits[N]; static volatile int count;
static void sample(irq_t code, irq_context_t *c, void *d) {
    (void)code; (void)d;
    uint32_t k = (CONTEXT_PC(*c) - 0x8c010000) >> 5;
    if (k < N) hits[k]++;
    count++;
    timer_clear(TMU1);
}
void dc_profile(int frames) {
    static bool on; static uint64_t last;
    if (!on) { on = true; irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 2000, 1); timer_enable_ints(TMU1); timer_start(TMU1); last = timer_ms_gettime64(); return; }
    if (timer_ms_gettime64() - last < 12000) return;
    timer_stop(TMU1);
    printf("PROF %d %d\n", count, frames);
    for (int i = 0; i < N; i++) if (hits[i] > count / 4000) printf("P %x %d\n", 0x8c010000 + i * 32, hits[i]);
    printf("PROF end\n");
    memset(hits, 0, sizeof hits); count = 0; last = timer_ms_gettime64(); timer_enable_ints(TMU1); timer_start(TMU1);
}
#endif
