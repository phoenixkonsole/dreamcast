// The blue screen that tells on the television why the game stopped: the one of
// the port of Doom 3 (docs/CRASH.md), with a line of this game. GPL 3, like it.
#define DC_CRASH_GAME "Medal of Honor"
#include "../../dc/sys/dc_crash.cpp"
#include "moh_disc.h"
extern "C" {
#include "moh_game.h"
#include <unistd.h>
}

const char *DC_CrashWhere() {       // the last step, free memory, the last reading and what it gave
    static char text[160];
    snprintf(text, sizeof(text), "after \"%s\"  free %lu KB\ndisc %s", MOH_stage,
             (unsigned long)(_arch_mem_top - THD_KERNEL_STACK_SIZE - (uintptr_t)sbrk(0)) / 1024, discLast());
    return text;
}

// no memory for "new", or an exception that nobody catches
extern "C" void __wrap_abort() { DC_CrashText("abort"); for (;;) {} }
