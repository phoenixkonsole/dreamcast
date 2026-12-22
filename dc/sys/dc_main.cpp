// KOS reserves 64 KiB for the initial thread. The engine exceeds that
// during renderer initialization after loading the demo declarations.
#include <kos/thread.h>
#include <stdio.h>

extern int DC_EngineMain(int argc, char **argv);

struct EngineArgs {
    int argc;
    char **argv;
    int status;
};

static void *RunEngine(void *data) {
    EngineArgs *args = static_cast<EngineArgs *>(data);
    args->status = DC_EngineMain(args->argc, args->argv);
    return NULL;
}

#ifdef DC_PROFILE
extern char etext;
// Prints program counter and return address of the engine thread every
// 10 ms, 16 samples per line. tools/profile.py sums them up by function.
static void *Sample(void *thread) {
    kthread_t *engine = static_cast<kthread_t *>(thread);
    unsigned pc[16], pr[16];
    unsigned waits = 0;
    for (;;) {
        for (int i = 0; i < 16; ++i) {
            thd_sleep(10);
            pc[i] = engine->context.pc;
            pr[i] = engine->context.pr;
            // four times a second while it waits: print the code addresses
            // on the stack
            const unsigned sp = CONTEXT_SP(engine->context);
            if (engine->state == STATE_WAIT && ++waits % 25 == 0) {
                printf("[WAIT]");
                const unsigned *top = reinterpret_cast<unsigned *>(sp);
                for (int k = 0; k < 300; ++k) {
                    if (top[k] >= 0x8c010000 && top[k] < reinterpret_cast<unsigned>(&etext)) printf(" %x", top[k]);
                }
                printf("\n");
            }
        }
        printf("[PC]");
        for (int i = 0; i < 16; ++i) printf(" %x/%x", pc[i], pr[i]);
        printf("\n");
    }
    return NULL;
}
#endif

int main(int argc, char **argv) {
    EngineArgs args = { argc, argv, 1 };
    kthread_attr_t attr = {};
    attr.stack_size = 256 * 1024;
    attr.label = "doom3";
    kthread_t *engine = thd_create_ex(&attr, RunEngine, &args);
    if (!engine) {
        printf("[DC] Could not create engine thread\n");
        return 1;
    }
#ifdef DC_PROFILE
    kthread_attr_t sampler = {};
    sampler.prio = PRIO_DEFAULT - 1;
    sampler.create_detached = true;
    sampler.label = "profile";
    thd_create_ex(&sampler, Sample, engine);
#endif
    return thd_join(engine, NULL) == 0 ? args.status : 1;
}
