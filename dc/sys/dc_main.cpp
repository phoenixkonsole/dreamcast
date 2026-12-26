// KOS reserves 64 KiB for the initial thread. The engine exceeds that
// during renderer initialization after loading the demo declarations.
#include <kos/dbgio.h>
#include <kos/fs.h>
#include <kos/thread.h>
#include <stdio.h>
#include <string.h>

#include "dc_crash.h"

extern int DC_EngineMain(int argc, char **argv);

struct EngineArgs {
    int argc;
    char **argv;
    int status;
};

static void PaintStack();

static void *RunEngine(void *data) {
    PaintStack();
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

// how deep the engine ever got into its stack, for the heap report
static unsigned char *stackBase;
static unsigned stackSize;

static void PaintStack() {
    stackBase = static_cast<unsigned char *>(thd_get_current()->stack);
    stackSize = thd_get_current()->stack_size;
    unsigned char *here = static_cast<unsigned char *>(__builtin_frame_address(0)) - 256;
    for (unsigned char *p = stackBase; p < here; ++p) *const_cast<volatile unsigned char *>(p) = 0xa5;
}

unsigned int DC_StackUsed(unsigned int *size) {
    unsigned n = 0;
    while (n < stackSize && stackBase[n] == 0xa5) ++n;
    *size = stackSize;
    return stackSize - n;
}

// The console waits for the serial port with every letter, cable or not: 30 KB
// are written until the first map runs, that is 2.7 seconds. Only discs for
// tests have this file (scripts/make-test-disc.sh); a crash turns it on again.
static void SerialOutput() {
#if !defined(DC_FRAMESTATS) && !defined(DC_PROFILE)
    const char *device = dbgio_dev_get();
    if (!device || strcmp(device, "scif")) return;
    const file_t f = fs_open("/cd/SERIAL.TXT", O_RDONLY);
    if (f >= 0) fs_close(f);
    else dbgio_disable();
#endif
}

int main(int argc, char **argv) {
    SerialOutput();
    EngineArgs args = { argc, argv, 1 };
    kthread_attr_t attr = {};
    attr.stack_size = 128 * 1024;  // 87 KB used, see "stack:" in the heap report
    attr.label = "doom3";
    kthread_t *engine = thd_create_ex(&attr, RunEngine, &args);
    if (!engine) {
        printf("[DC] Could not create engine thread\n");
        return 1;
    }
    DC_CrashInit(engine);
#ifdef DC_CRASHTEST
    thd_sleep(DC_CRASHTEST);
    __asm__(".word 0xfffd");     // no such instruction
#endif
#ifdef DC_PROFILE
    kthread_attr_t sampler = {};
    sampler.prio = PRIO_DEFAULT - 1;
    sampler.create_detached = true;
    sampler.label = "profile";
    thd_create_ex(&sampler, Sample, engine);
#endif
    return thd_join(engine, NULL) == 0 ? args.status : 1;
}
