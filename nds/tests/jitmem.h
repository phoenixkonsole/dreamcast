/* What the Dreamcast has the MMU for, done with the memory of Linux: for the recompiler under qemu-sh4. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef MFD_CLOEXEC
int memfd_create(const char *name, unsigned flags);
#endif
#include <sys/prctl.h>
#include <sys/mman.h>
#include <signal.h>
#include <unistd.h>
extern int jit_askew; extern u32 jit_fault_pc; int jit_is_code(u32 pc); extern u8 jit_fault_entry[]; int jit_start(void);
extern struct JitStats { u32 blocks, bytes, flushes, faults, interp, again, voids, kills; } jit_stats;
void jit_flush_icache(void *at, u32 n) { __builtin___clear_cache((char *)at, (char *)at + n); }
void *jit_code_space(u32 n) { void *p = mmap(NULL, n, 7, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return p == MAP_FAILED ? NULL : p; }
static void segv(int s, siginfo_t *i, void *c) {
	u32 *pc = (u32 *)c + 24;                       /* where qemu has it, which is not where the header says */
	if (!jit_is_code(*pc)) { fprintf(stderr, "crash at %08x, address %p, arm9 %08x, arm7 %08x\n", *pc, i->si_addr, arm9.r[15], arm7.r[15]); _exit(4); }
	jit_fault_pc = *pc; *pc = (u32)jit_fault_entry;
}
static int f_main, f_itcm, f_dtcm, f_wram, f_wram7;
static u8 *ram(const char *n, int *f, u32 size) { *f = memfd_create(n, 0); if (ftruncate(*f, size)) return NULL; return mmap(NULL, size, 3, MAP_SHARED, *f, 0); }
static void at(u32 a, int f, u32 off, u32 size) { if (mmap((void *)a, size, 3, MAP_SHARED | MAP_FIXED, f, off) != (void *)a) fprintf(stderr, "no place for %08x\n", a); }
static u32 had[6]; static u32 old_d, old_dn;
void map_changed(void) {
	if (!main_ram) return; u32 now[6] = { arm9.itcm_size, arm9.dtcm, arm9.dtcm_size, (u32)wram_at9, (u32)wram_at7, wram_mask9 }; if (!memcmp(now, had, sizeof now)) return; memcpy(had, now, sizeof had);
	if (old_dn) munmap((void *)old_d, old_dn); old_dn = 0; for (u32 i = 0; i < 4; i++) at(0x02000000 + i * MAIN_SIZE, f_main, 0, MAIN_SIZE);
	for (int i = 0; i < 2; i++) { u32 a = i ? 0x01FF8000 : 0x01000000; if (a < arm9.itcm_size) at(a, f_itcm, 0, 0x8000); else munmap((void *)a, 0x8000); }
	for (u32 i = 0; i < 2; i++) { u32 a = i ? 0x037F8000 : 0x03000000; if (wram_at9) for (u32 k = 0; k < 0x8000; k += wram_mask9 + 1) at(a + k, f_wram, wram_at9 - wram, wram_mask9 + 1); else munmap((void *)a, 0x8000); }
	for (u32 i = 0; i < 2; i++) { u32 a = i ? 0x237F0000 : 0x23000000; for (u32 k = 0; k < 0x10000; k += wram_mask7 + 1) if (wram_at7 == wram7) at(a + k, f_wram7, 0, 0x10000); else at(a + k, f_wram, wram_at7 - wram, wram_mask7 + 1); }
	if (arm9.dtcm_size) { u32 n = arm9.dtcm_size > 0x4000 ? 0x4000 : arm9.dtcm_size; if (n >= 4096 && arm9.dtcm >= 0x10000 && !(arm9.dtcm >> 29)) { at(arm9.dtcm, f_dtcm, 0, n); if (arm9.dtcm >> 24 != 2) old_d = arm9.dtcm, old_dn = n; } }
}
void mem_init(void) {
	if (main_ram) return; arm7.bias = 0x20000000;
	main_ram = ram("main", &f_main, MAIN_SIZE); itcm = ram("itcm", &f_itcm, 0x8000); dtcm = ram("dtcm", &f_dtcm, 0x4000); wram = ram("wram", &f_wram, 0x8000); wram7 = ram("wram7", &f_wram7, 0x10000);
	for (u32 i = 0; i < 4; i++) at(0x22000000 + i * MAIN_SIZE, f_main, 0, MAIN_SIZE); at(0x23800000, f_wram7, 0, 0x10000);
	if (getenv("ASKEW")) jit_askew = 1; else prctl(6, 2, 0, 0, 0);      /* qemu: what is askew is an exception, as on the real one */
	struct sigaction a = { .sa_sigaction = segv, .sa_flags = SA_SIGINFO | SA_NODEFER }; sigaction(SIGSEGV, &a, NULL); sigaction(SIGBUS, &a, NULL); if (!jit_start()) fatal("no room for the jit");
}
