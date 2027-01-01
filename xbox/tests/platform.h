/* What the recompiler needs from the console, under qemu-sh4: memory for the program at its real address, and somebody who looks after
 * accesses that fail. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdlib.h>
#include <stdarg.h>
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>
#include <sys/mman.h>
#include "../sys/jit.h"
void jit_flush_icache(void *at, u32 n) { __builtin___clear_cache((char *)at, (char *)at + n); }
void *jit_code_space(u32 n) { void *p = mmap(NULL, n, 7, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return p == MAP_FAILED ? NULL : p; }
/* qemu forgets the T bit when a signal comes, but it is still there at the start of the handler. The program goes on with jit_back, which
 * sets it again */
u32 jit_t, jit_pc; void segv_first(int, siginfo_t *, void *); extern u8 jit_back[], jit_load[], jit_end[];
asm(".text; .align 2; segv_first: movt r1; mov.l 1f,r2; mov.l r1,@r2; mov #8,r1; shll16 r1; lds r1,fpscr; mov.l 2f,r2; jmp @r2; nop; .align 2; 1: .long jit_t; 2: .long segv\n"
	"jit_back: mov.l r0,@-r15; mov.l r1,@-r15; mov.l 4f,r0; mov.l @r0,r0; mov #1,r1; cmp/eq r1,r0; mov.l 3f,r1; mov.l @r1,r1; mov.l r1,@-r15; lds.l @r15+,pr; mov.l @r15+,r1; rts; mov.l @r15+,r0; .align 2; 4: .long jit_t; 3: .long jit_pc");
#include <setjmp.h>
static sigjmp_buf skip; static int skip_on;
__attribute__((used)) void segv(int s, siginfo_t *i, void *c) {
	u32 *pc = (u32 *)c + 24, *r = pc - 16;          /* where qemu has it, which is not where the header says */
	static u32 fr[16];
	if (!jit_is_code(*pc) && skip_on) siglongjmp(skip, 1);
	if (!jit_is_code(*pc)) { fprintf(stderr, "crash at %08x, address %p, program %08x\n", *pc, i->si_addr, cpu.eip); _exit(4); }
	u32 *f = pc + 7; if (!jit_fault(*pc, r, f, (u32)i->si_addr, 0)) { fprintf(stderr, "what is this at %08x: %04x\n", *pc, *(u16 *)*pc); _exit(4); }
	(void)fr; if (*pc >= (u32)jit_load && *pc < (u32)jit_end) { *pc += 2; return; }     /* T does not matter there */
	jit_pc = *pc + 2; *pc = (u32)jit_back;
}
static void catch_faults(void) { struct sigaction a = { .sa_sigaction = segv_first, .sa_flags = SA_SIGINFO | SA_NODEFER }; sigaction(SIGSEGV, &a, NULL); sigaction(SIGBUS, &a, NULL); }
