// Where the time goes: every 20 ms a second thread notes at which place the
// game is. "make -f game.mk dc EXTRA=-DMOH_SAMPLE=540" watches the 60 pictures from number 540 on; tools/samples.py reads the log.
#ifdef MOH_SAMPLE
#include <kos.h>
#include <cstdio>
#include "moh_game.h"

static uint32_t places[4096][2];
static volatile unsigned count;
static kthread_t *watched;

static void *watch(void *) {
    for (;;) {
        thd_sleep(20);
        if (count < 4096) { places[count][0] = CONTEXT_PC(watched->context); places[count][1] = watched->context.pr; count = count + 1; }
    }
}
void MOH_SampleStart() {
    watched = thd_get_current();
    kthread_t *t = thd_create(true, watch, nullptr);
    thd_set_prio(t, PRIO_DEFAULT - 5);
}
void MOH_SampleReset() { count = 0; }
void MOH_SamplePrint(const char *what) {
    unsigned n = count;
    printf("[sample] %s %u\n", what, n);
    for (unsigned i = 0; i < n; ++i) printf("%lx,%lx%c", (unsigned long)places[i][0], (unsigned long)places[i][1], i % 8 == 7 || i == n - 1 ? '\n' : ' ');
    printf("[sample] end\n");
    count = 0;
}
#endif
