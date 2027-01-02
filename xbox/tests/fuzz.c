/* The interpreter against the processor of this PC: random instructions, all registers, flags and memory. A program with 32 bits:
 *   make -C xbox/tests fuzz && build/xbox/fuzz [instructions] [start]        (c) 2026 Pascal Papara. GPL v3 or later. */
#include <stdlib.h>
#include <stdarg.h>
#include <math.h>
#include <signal.h>
#include <setjmp.h>
#include <sys/mman.h>
#include "../sys/x.h"
#include "gen.h"
u8 *mem; int verbose;
u32 io_read(u32 a, int n) { return 0; } void io_write(u32 a, u32 v, int n) {} u64 rdtsc_(void) { return 0; } void hle(u32 a) {} u32 mem_peek(u32 a) { return G32(a); } void mem_copied(u32 a, u32 b, u32 n) {}
void say(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); }
double fmod(double a, double b) { long double x = a; u16 s; do asm("fprem; fnstsw %1" : "+t"(x), "=a"(s) : "u"((long double)b)); while (s & 0x400); return x; }       /* missing in the static library */
static sigjmp_buf out; static void fault(int s) { siglongjmp(out, s); }
static u32 regs[8], eflags, host_sp; static u8 fx[512] __attribute__((aligned(16))); static void *code;
static int native(void) {
	int s = sigsetjmp(out, 1); if (s) return s;
	asm volatile("pusha; mov %%esp,%0; fxrstor %1; push %2; popf; mov %3,%%eax; mov 4+%3,%%ecx; mov 8+%3,%%edx; mov 12+%3,%%ebx; mov 20+%3,%%ebp; mov 24+%3,%%esi; mov 28+%3,%%edi; call *%4;"
		"mov %%eax,%3; pushf; pop %%eax; mov %%eax,%2; mov %%ecx,4+%3; mov %%edx,8+%3; mov %%ebx,12+%3; mov %%ebp,20+%3; mov %%esi,24+%3; mov %%edi,28+%3; fxsave %1; cld; mov %0,%%esp; popa"
		: "+m"(host_sp), "+m"(fx), "+m"(eflags) : "m"(regs), "m"(code) : "memory", "cc");
	return 0;
}
static double f80(const u8 *p) { long double v; memcpy(&v, p, 10); return v; }
static int same(double a, double b, double e) { return (a != a && b != b) || a == b || fabs(a - b) <= e * fabs(a) + 1e-300; }
int main(int n, char **v) {
	long many = n > 1 ? atol(v[1]) : 2000000, start = n > 2 ? atol(v[2]) : 1, bad = 0, done = 0, traps = 0;
	mmap((void *)DATA, 0x20000, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0); mem = 0;
	stack_t ss = { malloc(65536), 0, 65536 }; sigaltstack(&ss, NULL); struct sigaction sa = { .sa_handler = fault, .sa_flags = SA_ONSTACK | SA_NODEFER }; sigaction(SIGFPE, &sa, NULL); sigaction(SIGILL, &sa, NULL); sigaction(SIGSEGV, &sa, NULL); sigaction(SIGTRAP, &sa, NULL);
	static u8 before[2048], native_after[2048];
	for (long t = start; t < start + many && bad < 20; t++) {
		seed_ = t * 7919; rnd(); rnd(); int kind = rnd() % 8; kind = kind < 5 ? 0 : kind - 4;
		at_ = (u8 *)CODE; code = at_; if (kind == 0) gen_int(); else if (kind == 1) gen_sse(); else if (kind == 2) gen_mmx(); else gen_x87();
		int len = at_ - (u8 *)CODE; *at_ = 0xC3;
		for (int i = 0; i < 8; i++) cpu.r[i] = number(); cpu.r[EBX] &= 15 * 16; cpu.r[ECX] &= 31 * 8; if (rnd() & 1 && kind != 0) cpu.r[ECX] &= ~15;
		for (int i = 0; i < 2048; i += 4) { u32 x = number(); if (kind == 1 || kind == 3) { float f = (s32)rnd() / (float)(1 << rnd() % 30); if (rnd() & 7) memcpy(&x, &f, 4); } *(u32 *)(DATA + i) = x; }
		memcpy(before, (void *)DATA, 2048);
		cpu.flags = rnd() & 0x8D5; cpu.fl = 0; cpu.mxcsr = 0x1F80; cpu.fcw = 0x27F; cpu.fsw = 0; cpu.top = 0; cpu.tag = 255; cpu.is_whole = 0;
		asm volatile("fninit; fxsave %0" : "=m"(fx)); *(u16 *)fx = 0x27F; fx[4] = 255; *(u32 *)(fx + 24) = 0x1F80;
		for (int i = 0; i < 8; i++) {
			if (kind == 2) { cpu.mm[i] = (u64)number() << 32 | number(); memcpy(fx + 32 + i * 16, &cpu.mm[i], 8); fx[40 + i * 16] = fx[41 + i * 16] = 255; }
			else { double d = (s32)rnd() / (double)(1 << rnd() % 30); if (!(rnd() & 7)) d = i - 3; cpu.st[i] = d; long double l = d; memcpy(fx + 32 + i * 16, &l, 10); }
			for (int k = 0; k < 4; k++) { float f = (s32)rnd() / (float)(1 << rnd() % 30); if (!(rnd() & 7)) f = k; cpu.x[i].f[k] = f; } memcpy(fx + 160 + i * 16, &cpu.x[i], 16);
		}
		memcpy(regs, cpu.r, 32); eflags = cpu.flags | 0x202; if (*(u8 *)CODE != 0x9E) cpu.r[ESP] = regs[ESP]; Cpu was = cpu;
		int sig = native(); asm volatile("fninit; cld"); if (sig) { traps++; continue; }
		memcpy(native_after, (void *)DATA, 2048); memcpy((void *)DATA, before, 2048);
		cpu.eip = CODE; x86_forget(CODE, 16); x86_bad = 0; x86_step(); flags_sync(); done++;
		int wrong = x86_bad || cpu.eip != CODE + len; for (int i = 0; i < 8; i++) if (i != ESP && cpu.r[i] != regs[i]) wrong |= 2;
		u32 care = 0x8D5 & ~gen_undefined; if (kind == 0 && ((((u8 *)CODE)[0] == 0x66 ? ((u8 *)CODE)[1] : ((u8 *)CODE)[0]) & 0xFC) == 0xD0) { /* by 0: the flags stay */ }
		if ((cpu.flags ^ eflags) & care) wrong |= 4;
		if (kind == 1 || kind == 3) { for (int i = 0; i < 2048; i += 4) { float a, b; u32 *x = (u32 *)(native_after + i), *y = (u32 *)(DATA + i); memcpy(&a, x, 4); memcpy(&b, y, 4); if (*x != *y && !same(a, b, 1e-6)) wrong |= 8; } } else if (memcmp(native_after, (void *)DATA, 2048)) wrong |= 8;
		for (int i = 0; i < 8; i++) {
			if (kind == 1) for (int k = 0; k < 4; k++) { u32 x = *(u32 *)(fx + 160 + i * 16 + k * 4); float f; memcpy(&f, &x, 4); if (x != cpu.x[i].u[k] && !same(f, cpu.x[i].f[k], 1e-6)) wrong |= 16; }
			if (kind == 2 && memcmp(fx + 32 + i * 16, &cpu.mm[i], 8)) wrong |= 32;
			if (kind == 3 && !same(f80(fx + 32 + i * 16), cpu.st[(cpu.top + i) & 7], 1e-12)) wrong |= 64;
		}
		if (wrong) {
			bad++; printf("%ld: wrong %d, kind %d, %d bytes:", t, wrong, kind, len); for (int i = 0; i < len; i++) printf(" %02X", ((u8 *)CODE)[i]);
			printf("\n  "); for (int i = 0; i < 8; i++) printf("%08x ", was.r[i]); printf("%03x\n  ", was.flags); for (int i = 0; i < 8; i++) printf("%08x ", regs[i]); printf("%03x real\n  ", eflags & 0x8D5); for (int i = 0; i < 8; i++) printf("%08x ", cpu.r[i]); printf("%03x here, eip +%d\n", cpu.flags, cpu.eip - CODE);
		}
	}
	printf("%ld instructions, %ld traps, %ld wrong\n", done, traps, bad); return bad != 0;
}
