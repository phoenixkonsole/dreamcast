/* What the recompiler needs from Linux on an SH-4 (qemu-sh4). (c) 2027 Pascal Papara. GPL v3 or later. */
#define _GNU_SOURCE
#include <signal.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include "../sys/ps2.h"
extern u32 jit_fault_pc; extern u8 jit_fault_entry[]; int jit_is_code(u32 pc);
void jit_flush_icache(void *at, u32 n) { (void)at; (void)n; }       /* qemu notices */
/* qemu forgets the T bit when a signal comes, but it is still there at the start of the handler */
void segv_first(int, siginfo_t *, void *);
asm(".text; .align 2; segv_first: movt r1; mov.l 1f,r2; mov.l r1,@r2; mov.l 2f,r2; jmp @r2; nop; .align 2; 1: .long jit_fault_t; 2: .long segv");
__attribute__((used)) void segv(int s, siginfo_t *i, void *c) {
	u32 *pc = (u32 *)c + 24; (void)s;              /* where qemu has it, which is not where the header says */
	if (!jit_is_code(*pc)) { static int once; if (once++) _exit(4); fatal("access to %p at %08x", i->si_addr, *pc); }
	jit_fault_pc = *pc; *pc = (u32)(uintptr_t)jit_fault_entry;
}
void *jit_code_space(u32 n) {
	struct sigaction a = { .sa_sigaction = segv_first, .sa_flags = SA_SIGINFO | SA_NODEFER }; sigaction(SIGSEGV, &a, NULL); sigaction(SIGBUS, &a, NULL);
	void *p = mmap(NULL, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return p == MAP_FAILED ? NULL : p;
}
