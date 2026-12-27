/* Where the time goes: looks 1000 times a second which function runs. make EXTRA=-DTC_PROF; tools/prof.py reads the log. (c) 2026 Pascal Papara, GPL v3 */
#include <arch/timer.h>
#include <arch/irq.h>
extern "C" { extern char _start, etext; }
static uint16_t *prof;
static uint32_t prof_n;
static int prof_on;
static void prof_tick(irq_t, irq_context_t *c, void *) {
    uint32_t at = (CONTEXT_PC(*c) & 0x1fffffff) - 0x0c010000;
    timer_clear(TMU1);
    if (prof_on && at >> 5 < prof_n) prof[at >> 5]++;
}
static void prof_start(void) {
    if (!prof) {
        prof_n = (((uint32_t)&etext & 0x1fffffff) - 0x0c010000) >> 5;
        prof = (uint16_t *)calloc(prof_n, 2);
        irq_set_handler(EXC_TMU1_TUNI1, prof_tick, NULL);
        timer_prime(TMU1, 1000, 1);
        timer_start(TMU1);
    }
    prof_on = 1;
}
static void prof_print(const char *name) {
    prof_on = 0;
    printf("PROF %s\n", name);
    for (uint32_t i = 0; i < prof_n; i++) if (prof[i]) printf("P %x %d\n", (unsigned)(0x8c010000 + (i << 5)), prof[i]);
    printf("PROF end\n");
    memset(prof, 0, prof_n * 2);
}
