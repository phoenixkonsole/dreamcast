// Where the time goes on the console: SAM_PROFILE=N in SAM.INI looks N times,
// each 10 ms, where the game is and prints the places, from picture
// SAM_PROFILE_AT (30) on or with
// SAM_PROFILE_LOADING=1 while a level is read. sam/tools/profile.py
// names them. GNU GPL v2.
#ifdef _arch_dreamcast
#include <kos.h>
#undef LIST_HEAD
#include <stdio.h>
#include <stdlib.h>

static kthread_t *game;
static int samples;

static void *Watch(void *) {
    unsigned *pc = static_cast<unsigned *>(malloc(samples * 8));
    if (!pc) return NULL;
    for (int i = 0; i < samples; ++i) {
        thd_sleep(10);
        pc[i * 2] = game->context.pc;
        pc[i * 2 + 1] = game->context.pr;
    }
    for (int i = 0; i < samples; i += 8) {
        char line[180];
        int n = 0;
        for (int k = i; k < i + 8 && k < samples; ++k) n += sprintf(line + n, " %x:%x", pc[k * 2] & 0xffffff, pc[k * 2 + 1] & 0xffffff);
        printf("[PROF]%s\n", line);
    }
    printf("[PROF] end\n");
    free(pc);
    return NULL;
}

void Sam_Profile(void) {
    if (samples || !getenv("SAM_PROFILE")) return;
    game = thd_get_current();
    samples = atoi(getenv("SAM_PROFILE"));
    kthread_attr_t attr = {};
    attr.create_detached = true;
    attr.prio = PRIO_DEFAULT - 2;
    attr.label = "profile";
    thd_create_ex(&attr, Watch, NULL);
}
#endif
