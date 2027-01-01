/* The 64 MB of the Xbox in the 16 MB of the Dreamcast. The MMU shows them at address 0 in pieces of 64 KB, and a piece gets real memory
 * when the program writes there for the first time; until then all of them show the same zeros. What a program only loaded from the disc and never changed
 * is given up when space is short, and read again. Most programs take far more than they use: pictures and depth that only the
 * PowerVR draws are never touched.
 *
 * A miss is answered by a few instructions in the vector of the exception (fast). Whatever takes longer, the disc or a chip of the Xbox, must not happen
 * within an exception: the state is put aside, work() runs as a normal program, and a TRAPA brings the old state back.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/mmu.h>
#include <dc/sq.h>
#include <malloc.h>
#include "dc.h"
#include "jit.h"
#define CHUNK 65536u
#define PIECES (RAM_SIZE / CHUNK)
#define CLEAN 0x18E                                 /* valid, 64 KB, for the kernel to read, cached, shared. Not by the bit for "never written": Flycast does not look at it */
#define DIRTY 0x1AE
struct Mem mem_stats;
static volatile u32 table[PIECES] __attribute__((aligned(32)));      /* what goes into the TLB; 0: ask miss() */
static u8 *chunk; static s16 owner[256], spare[256]; static int chunks, spares, hand; static s16 at_[PIECES];     /* at_: which chunk, -1 none */
static u8 *zeros; static int guard;         /* guard: the MMU stops writes where they are not allowed. Flycast does not: there only parts that the program says it never changes can be given up */
static struct { u32 a, n; u64 at; int fixed; } rom[160]; static int roms;
static u8 *real(int c) { return chunk + (u32)c * CHUNK; }
static u32 phys(const void *p) { return (u32)p & 0x1FFFFFFF; }

/* The entries of the TLB may only be changed by a program that is not in the cache itself */
static void __attribute__((noinline, aligned(32))) entry_off(volatile u32 *e) { *e = 0; asm volatile("nop; nop; nop; nop; nop; nop; nop; nop"); }
static void drop(u32 i) {                           /* the TLB forgets piece i */
	int irq = irq_disable(); void (*off)(volatile u32 *) = (void (*)(volatile u32 *))(((u32)entry_off & 0x1FFFFFFF) | 0xA0000000);
	for (int k = 0; k < 64; k++) { volatile u32 *e = (volatile u32 *)(0xF6000000 + k * 256); if ((*e & 0xFFFF0100) == (i << 16 | 0x100)) off(e); }
	irq_restore(irq);
}
static int covered(u32 i) { u32 a = i * CHUNK; for (int k = 0; k < roms; k++) if (rom[k].a < a + CHUNK && rom[k].a + rom[k].n > a) return 1; return 0; }
static int fixed(u32 i) { u32 a = i * CHUNK, n = 0; for (int k = 0; k < roms; k++) if (rom[k].a < a + CHUNK && rom[k].a + rom[k].n > a) { if (!rom[k].fixed) return 0; n++; } return n != 0; }
static void release(u32 i) { if (at_[i] >= 0) { owner[at_[i]] = -1; spare[spares++] = at_[i]; at_[i] = -1; mem_stats.free = spares; } if (table[i]) { table[i] = 0; drop(i); } }
static int take(u32 i) {                            /* a chunk for piece i */
	if (!spares) for (int k = 0; k < chunks; k++) { hand = (hand + 1) % chunks; int o = owner[hand]; if (o >= 0 && !(table[o] & 32) && covered(o)) { release(o); mem_stats.evicted++; break; } }
	if (!spares) return -1;
	int c = spare[--spares]; owner[c] = i; at_[i] = c; mem_stats.free = spares; return c;
}
static void full(void) { fatal("The program needs more memory than there is"); }
/* what lies on the disc for [a, a + n) comes into the chunk of its piece */
static void fill(u32 i, u32 from, u32 to) {
	u32 a = i * CHUNK;
	for (int k = 0; k < roms; k++) { u32 b = rom[k].a > from ? rom[k].a : from, e = rom[k].a + rom[k].n < to ? rom[k].a + rom[k].n : to; if (b < e) disc_read(rom[k].at + (b - rom[k].a), real(at_[i]) + (b - a), e - b); }
}
static void bring(u32 i) {
	if (at_[i] >= 0) return; int c = take(i); if (c < 0) full(); if (table[i]) drop(i);
	memset(real(c), 0, CHUNK); fill(i, i * CHUNK, (i + 1) * CHUNK); mem_stats.loads++; table[i] = phys(real(c)) | (guard || fixed(i) ? CLEAN : DIRTY);
}
static void cut(u32 a, u32 n) {                     /* the disc has nothing more for [a, a + n) */
	for (int k = 0; k < roms; k++) {
		u32 b = rom[k].a, e = b + rom[k].n; if (b >= a + n || e <= a) continue;
		if (e > a + n && b < a) { if (roms == 160) fatal("too many sections"); rom[roms].a = a + n; rom[roms].n = e - (a + n); rom[roms].fixed = rom[k].fixed; rom[roms++].at = rom[k].at + (a + n - b); rom[k].n = a - b; }
		else if (b < a) rom[k].n = a - b;
		else if (e > a + n) { rom[k].at += a + n - b; rom[k].a = a + n; rom[k].n = e - (a + n); }
		else rom[k--] = rom[--roms];
	}
}
static void empty(u32 a, u32 n, int zero) {
	a &= MASK; if (a >= RAM_SIZE) return; if (n > RAM_SIZE - a) n = RAM_SIZE - a; u32 e = a + n;
	if (zero) for (u32 i = a >> 16; i < (e + CHUNK - 1) >> 16; i++) {       /* pieces that are only touched in part, and have something around it */
		u32 b = i * CHUNK > a ? i * CHUNK : a, f = (i + 1) * CHUNK < e ? (i + 1) * CHUNK : e; if (f - b == CHUNK) continue;
		if (at_[i] >= 0) { memset(real(at_[i]) + (b & (CHUNK - 1)), 0, f - b); if (!(table[i] & 32)) { table[i] |= 32; drop(i); } }
	}
	cut(a, n);
	for (u32 i = (a + CHUNK - 1) >> 16; i < e >> 16; i++) release(i);
}
void mem_zero(u32 a, u32 n) { empty(a, n, 1); }
void mem_free(u32 a, u32 n) { empty(a, n, 0); }
void mem_dirty(u32 a) { u32 i = (a & MASK) >> 16; (void)*(volatile u32 *)(a & MASK); if (!(table[i] & 32)) { table[i] |= 32; drop(i); } }
int mem_rom(u32 a, u32 n, u64 at, int fixed) {
	a &= MASK; cut(a, n); if (roms == 160) fatal("too many sections"); rom[roms].a = a; rom[roms].n = n; rom[roms].fixed = fixed; rom[roms++].at = at;
	for (u32 i = a >> 16; i <= (a + n - 1) >> 16; i++) if (at_[i] >= 0) fill(i, a, a + n); else if (table[i]) { table[i] = 0; drop(i); }
	return 0;
}
int mem_there(u32 a) { a &= MASK; return a < RAM_SIZE && at_[a >> 16] >= 0; }

/* ---- exceptions */
enum { BRING, CHIP };
static struct { irq_context_t c; u32 address; int what; } aside[8] __attribute__((aligned(32))); static int deep; static u32 usual_fpscr;
static void __attribute__((noreturn)) work(void) {
	int k = deep - 1;
	if (aside[k].what == BRING) bring(aside[k].address >> 16);
	else { mem_stats.chips++; if (!jit_fault(aside[k].c.pc, (u32 *)aside[k].c.r, (u32 *)aside[k].c.fr, aside[k].address, 0)) fatal("what is this at %08lx: %04x", (unsigned long)aside[k].c.pc, *(u16 *)aside[k].c.pc); aside[k].c.pc += 2; }
	asm volatile("trapa #0x70"); __builtin_unreachable();
}
static void back(irq_t code, irq_context_t *c, void *d) { (void)code; (void)d; *c = aside[--deep].c; }
static void later(irq_context_t *c, int what, u32 a) {
	if (deep == 8) { dbgio_printf("XBOX too deep\n"); arch_exit(); }
	aside[deep].c = *c; aside[deep].what = what; aside[deep++].address = a; c->pc = (u32)work; c->r[15] = (c->r[15] - 64) & ~15u; c->fpscr = usual_fpscr;
}
static void miss(irq_t code, irq_context_t *c, void *data) {
	u32 a = *(volatile u32 *)0xFF00000C, i = a >> 16; (void)data;
	if (i < PIECES && (code == EXC_DTLB_MISS_READ || code == EXC_DTLB_MISS_WRITE || code == EXC_DTLB_PV_WRITE)) {
		if (at_[i] >= 0) { if (code != EXC_DTLB_MISS_READ) { if (table[i] & 32) return; table[i] |= 32; drop(i); } return; }
		if (covered(i)) { later(c, BRING, a); return; }
		if (code == EXC_DTLB_MISS_READ && guard) { table[i] = phys(zeros) | CLEAN; return; }
		int k = take(i); if (k < 0) { later(c, BRING, a); return; }
		memset(real(k), 0, CHUNK); table[i] = phys(real(k)) | DIRTY; drop(i); return;
	}
	if (jit_is_code(c->pc)) { later(c, CHIP, a); return; }
	dbgio_printf("XBOX crash %x at %08lx pr %08lx, address %08lx, program at %08lx\n", (int)code, (unsigned long)c->pc, (unsigned long)c->pr, (unsigned long)a, (unsigned long)cpu.eip);
	for (int k = 0; k < 16; k++) dbgio_printf(" r%d %08lx", k, (unsigned long)c->r[k]); dbgio_printf("\n"); arch_exit();
}
/* goes to VBR + 0x400. The registers r0 to r7 are the other ones there, and free */
extern u8 fast[], fast_end[]; extern u32 fast_table, fast_slow; void irq_save_regs(void);
asm(".text; .align 5; _fast: mov #-1,r1; shll16 r1; shll8 r1; mov.l @(12,r1),r0; mov.l 1f,r2; cmp/hs r2,r0; bt 9f; mov.l _fast_table,r2; shlr16 r0; shll2 r0; mov.l @(r0,r2),r0; tst r0,r0; bt 9f\n"
	"mov.l r0,@(4,r1); ldtlb; nop; nop; rte; nop; 9: mov.l _fast_slow,r0; jmp @r0; mov #2,r4; .align 2; 1: .long 0x04000000; _fast_table: .long 0; _fast_slow: .long 0; _fast_end:\n");

/* In place of KallistiOS's own, as in nintendont/sys/main.c: the window for the store queues only changes when it has to */
void __wrap_mmu_set_sq_addr(void *addr) { u32 to = ((u32)addr & 0x1FF00000) | 0x1FE; volatile u32 *d = (volatile u32 *)(0xF7000000 + 62 * 256); if (*d == to) return; d[0] = to; d[256 / 4] = to + 0x100000; }
static int windows;
u32 *sq_open(u32 to) {
	if (!windows) return (u32 *)sq_lock((void *)to);
	to &= 0x1FFFFFFF; return (u32 *)(to >= 0x10000000 ? 0xE0200000 | (to & 0xFFFE0) : to >= 0x04000000 ? 0xE0800000 | (to & 0x7FFFE0) : 0xE0400000 | (to & 0x1FFFE0));
}
void sq_close(void) { sq_wait(); if (!windows) sq_unlock(); }
void jit_flush_icache(void *at, u32 n) { icache_sync_range((uintptr_t)at & ~31u, n + 64); }
void *jit_code_space(u32 n) { return memalign(32, n); }
int mem_init(u32 keep) {
	void *volatile rest = malloc(keep); u8 *area = NULL; u32 n = 15 << 20; for (; n > 1 << 20; n -= CHUNK) if ((area = memalign(CHUNK, n))) break; free(rest); if (!area || !rest) return -1;
	zeros = area; memset(zeros, 0, CHUNK); dcache_wback_range((uintptr_t)zeros, CHUNK); chunk = area + CHUNK; chunks = n / CHUNK - 1; for (int i = chunks; i--; ) { spare[spares++] = i; owner[i] = -1; } memset(at_, 255, sizeof at_); mem_stats.chunks = mem_stats.free = chunks;
	asm volatile("sts fpscr,%0" : "=r"(usual_fpscr));
	/* Flycast: see jit_map() in nintendont/sys/main.c */
	static const u16 name[11] = { 'S', 'H', '-', '4', ' ', 'K', 'e', 'r', 'n', 'e', 'l' }; u16 *place = (u16 *)0x8C0110A8, was[11];
	int irq = irq_disable(); memcpy(was, place, sizeof was); memcpy(place, name, sizeof was);
	static u32 none[512], groups[64]; for (int i = 0; i < 64; i++) groups[i] = phys(none); *(volatile u32 *)0xFF000008 = phys(groups); *(volatile u32 *)0xFF000010 = 4;
	mmu_init_basic(); memcpy(place, was, sizeof was);
	u32 vbr; asm volatile("stc vbr,%0" : "=r"(vbr)); fast_table = (u32)table; fast_slow = (u32)irq_save_regs; memcpy((void *)(vbr + 0x400), fast, fast_end - fast); icache_sync_range(vbr + 0x400, 128);
	irq_restore(irq);
	mmu_page_map_static(0xE0200000, 0x10000000, PAGE_SIZE_1M, MMU_KERNEL_RDWR, false); for (u32 i = 0; i < 2; i++) mmu_page_map_static(0xE0400000 + (i << 20), 0x00800000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	for (u32 i = 0; i < 8; i++) mmu_page_map_static(0xE0800000 + (i << 20), 0x04000000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	windows = 1; static const irq_t code[] = { EXC_DTLB_MISS_READ, EXC_DTLB_MISS_WRITE, EXC_DATA_ADDRESS_READ, EXC_DATA_ADDRESS_WRITE, EXC_DTLB_PV_READ, EXC_DTLB_PV_WRITE, EXC_INITIAL_PAGE_WRITE };
	for (int i = 0; i < 7; i++) irq_set_handler(code[i], miss, NULL); irq_set_handler(EXC_TRAP | 0x70, back, NULL);
	guard = 1; (void)*(volatile u32 *)0x10; *(volatile u32 *)0x10 = 7; guard = !*(volatile u32 *)(zeros + 16); *(volatile u32 *)(zeros + 16) = 0; release(0); if (table[0]) { table[0] = 0; drop(0); } printf("XBOX writes are %s\n", guard ? "guarded" : "not guarded");
	return 0;
}
