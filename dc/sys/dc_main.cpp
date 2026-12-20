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
    return thd_join(engine, NULL) == 0 ? args.status : 1;
}
