/* The SH-4 stops at an access to an address that does not fit its size; Flycast and qemu-sh4 just go on.
 * Linked with this file a test under qemu-sh4 (user mode) stops, too, and tells where: also in translated code and assembler,
 * which -fsanitize=alignment does not see. Compile the test with -DSTRICT as well. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/prctl.h>
static void strict_bus(int n, siginfo_t *i, void *u)
{
    const unsigned *m = (const unsigned *)u + 8;                /* where qemu-sh4 8.2 puts r0..r15, pc, pr */
    int k;
    (void)n;
    fflush(stdout);
    fprintf(stderr, "ALIGN: access to %p at pc %08lx (insn %04x), pr %08lx\n", i->si_addr, (unsigned long)m[16], *(const unsigned short *)(uintptr_t)(m[16] & ~1u), (unsigned long)m[17]);
    for (k = 0; k < 16; k++) fprintf(stderr, " r%d %08lx", k, (unsigned long)m[k]);
    fprintf(stderr, "\n");
    _exit(99);
}
static void __attribute__((constructor)) strict_on(void)
{
    struct sigaction s = { 0 };
    s.sa_sigaction = strict_bus; s.sa_flags = SA_SIGINFO;
    sigaction(SIGBUS, &s, NULL);
    if (prctl(PR_SET_UNALIGN, PR_UNALIGN_SIGBUS, 0, 0, 0)) { fprintf(stderr, "ALIGN: no strict mode\n"); _exit(98); }
    if (getenv("STRICT_TEST")) { static char b[8] __attribute__((aligned(4))); volatile int *volatile p = (volatile int *)(b + 1); (void)*p; }
    fprintf(stderr, "ALIGN: strict\n");
}
