/* The 64 MB of the Xbox in the 16 MB of the Dreamcast. The MMU shows them at address 0 in pieces of 64 KB, and a piece gets real memory
 * when the program writes there for the first time; until then all of them show the same zeros. What a program only loaded from the disc and never changed
 * is given up when space is short, and read again. Most programs take far more than they use: pictures and depth that only the
 * PowerVR draws are never touched.
 *
 * A miss is answered by a few instructions in the vector of the exception (fast). Whatever takes longer, the disc or a chip of the Xbox, must not happen
 * within an exception: the state is put aside, work() runs as a normal program, and a TRAPA brings the old state back.
 *
 * When space is short, pieces that nobody used for a while are packed and wait in chunks of their own (store). To see who is used, a
 * piece is hidden from the TLB (asleep): if somebody wants it, miss() shows it again. What cannot be packed goes to the memory of the
 * PowerVR, as long as enough of it remains for pictures (ROOM).
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/mmu.h>
#include <dc/sq.h>
#include <dc/pvr.h>
#include <malloc.h>
#include "dc.h"
#include "jit.h"
#ifdef PROFILE                                      /* to see them one by one */
#define PART __attribute__((noinline))
#else
#define PART
#endif
#include "pack.h"
#define CHUNK 65536u
#define PIECES (RAM_SIZE / CHUNK)
#define CLEAN 0x18E                                 /* valid, 64 KB, for the kernel to read, cached, shared. Not by the bit for "never written": Flycast does not look at it */
#define DIRTY 0x1AE
struct Mem mem_stats;
static volatile u32 table[PIECES] __attribute__((aligned(32)));      /* what goes into the TLB; 0: ask miss() */
static u8 *chunk; static s16 owner[256], spare[256]; static int chunks, spares, hand; static s16 at_[PIECES];     /* at_: which chunk, -1 none */
#define STORE (-2)                                  /* the owner of a chunk with packed pieces */
#define RESERVE 4
#define ROOM (2 << 20)
static u32 asleep[PIECES]; static u64 full_[256]; static u8 tough[PIECES];     /* asleep: what was in table; full_: which KB of a store are in use; tough: could not be packed, try later */
static struct { s16 c; u8 at, n; u32 stamp; } packed_[PIECES];     /* n KB at KB at of chunk c; n = 0: not packed; c < 0: as it is, in the memory of the PowerVR */
static pvr_ptr_t away[64];
/* A program loads most of what cannot be packed from a file, and never changes it. lo, hi: the part of the piece that came from the disc, where the piece would begin at
 * byte at; sum: of that part, in any order; gone: it is only there. So such a piece costs nothing but the time to read it again */
static struct { u64 at; u32 lo, hi, sum; u8 gone, level; } file_[PIECES];
static PART u32 parts(const u32 *p, u32 from, u32 to) { u32 s = 0, m = from / 4 * 0x9E3779B2u + 1; for (u32 k = from / 4; k < to / 4; k++, m += 0x9E3779B2u) s += p[k] * m + (p[k] >> 16); return s; }
static u32 buffer[12288 + 4]; static u32 loaded[PIECES];      /* loaded: the sum of what came from the disc */
static PART u32 sum(const u32 *p) { u32 s = 0; for (u32 k = 0; k < CHUNK / 4; k += 4) s = (s << 5 | s >> 27) + (p[k] ^ p[k + 1] * 3 ^ p[k + 2] * 5 ^ p[k + 3] * 7); return s; }
static u8 *zeros; static int guard;         /* guard: the MMU stops writes where they are not allowed. Flycast does not: there only parts that the program says it never changes can be given up */
static struct { u32 a, n; u64 at; int fixed; } rom[160]; static int roms;
static u8 *real(int c) { return chunk + (u32)c * CHUNK; }
static u32 phys(const void *p) { return (u32)p & 0x1FFFFFFF; }

/* The entries of the TLB may only be changed by a program that is not in the cache itself */
static void __attribute__((noinline, aligned(32))) entry_off(volatile u32 *e) { *e = 0; asm volatile("nop; nop; nop; nop; nop; nop; nop; nop"); }
static PART void drop(u32 i) {                           /* the TLB forgets piece i */
	int irq = irq_disable(); void (*off)(volatile u32 *) = (void (*)(volatile u32 *))(((u32)entry_off & 0x1FFFFFFF) | 0xA0000000);
	for (int k = 0; k < 64; k++) { volatile u32 *e = (volatile u32 *)(0xF6000000 + k * 256); if ((*e & 0xFFFF0100) == (i << 16 | 0x100)) off(e); }
	if (!guard) {                                   /* Flycast keeps copies of the entries, and only loses them when the whole TLB is made void */
		static u32 e[64][2]; for (int k = 0; k < 64; k++) { e[k][0] = *(volatile u32 *)(0xF6000000 + k * 256); e[k][1] = *(volatile u32 *)(0xF7000000 + k * 256); }
		*(volatile u32 *)0xFF000010 |= 4; for (int k = 0; k < 64; k++) if (e[k][0] & 0x100) { *(volatile u32 *)(0xF7000000 + k * 256) = e[k][1]; *(volatile u32 *)(0xF6000000 + k * 256) = e[k][0]; }
	}
	irq_restore(irq);
}
static int covered(u32 i) { u32 a = i * CHUNK; for (int k = 0; k < roms; k++) if (rom[k].a < a + CHUNK && rom[k].a + rom[k].n > a) return 1; return 0; }
static int fixed(u32 i) {                           /* nothing else is in this piece: what lies between two sections is shorter than 256 bytes */
	u32 a = i * CHUNK, all = 0; for (int k = 0; k < roms; k++) { u32 b = rom[k].a > a ? rom[k].a : a, e = rom[k].a + rom[k].n < a + CHUNK ? rom[k].a + rom[k].n : a + CHUNK; if (b < e) { if (!rom[k].fixed) return 0; all += e - b; } } return all + 256 >= CHUNK;
}
static void give(int c) { owner[c] = -1; spare[spares++] = c; mem_stats.free = spares; }
static u64 bits(int i) { int n = packed_[i].n; return (n > 63 ? ~0ull : (1ull << n) - 1) << packed_[i].at; }
static void unstore(u32 i) { if (!packed_[i].n) return; int c = packed_[i].c; if (c < 0) { pvr_mem_free(away[~c]); away[~c] = NULL; packed_[i].n = 0; mem_stats.packed--; return; } full_[c] &= ~bits(i); packed_[i].n = 0; mem_stats.packed--; if (!full_[c]) give(c); }
static void release(u32 i) { unstore(i); file_[i].hi = file_[i].lo = file_[i].gone = file_[i].level = 0; if (at_[i] >= 0) { give(at_[i]); at_[i] = -1; } asleep[i] = 0; if (table[i]) { table[i] = 0; drop(i); } }
static void awake(u32 i) { if (at_[i] >= 0 && !table[i]) { table[i] = asleep[i]; } }
static PART int store(u32 i, u32 n) {                    /* n KB of buffer */
	int c; u32 at = 0; u64 m = n > 63 ? ~0ull : (1ull << n) - 1;
	for (c = 0; c < chunks; c++) if (owner[c] == STORE) { for (at = 0; at + n <= 64 && full_[c] & m << at; ) at++; if (at + n <= 64) break; }
	if (c == chunks) { if (!spares) return 0; c = spare[--spares]; owner[c] = STORE; full_[c] = 0; at = 0; }
	packed_[i].c = c; packed_[i].at = at; packed_[i].n = n; full_[c] |= bits(i); memcpy(real(c) + at * 1024, buffer, n * 1024); u32 s = n; for (u32 k = 0; k < n * 256; k++) s = (s << 7 | s >> 25) * 5 + buffer[k]; packed_[i].stamp = s | 1; mem_stats.packed++; return 1;
}
static PART int carry(u32 i) {                            /* without the store queues: whoever wanted this piece may be in the middle of using them */
	int k = 0; while (k < 64 && away[k]) k++; if (k == 64 || pvr_mem_available() < ROOM + CHUNK || !(away[k] = pvr_mem_malloc(CHUNK))) return 0;
	volatile u32 *to = (volatile u32 *)away[k]; const u32 *s = (u32 *)real(at_[i]); u32 h = 1; for (u32 j = 0; j < CHUNK / 4; j++) { u32 w = s[j]; to[j] = w; h = (h << 7 | h >> 25) * 5 + w; }
	packed_[i].c = ~k; packed_[i].at = 0; packed_[i].n = 64; packed_[i].stamp = h | 1; mem_stats.packed++; return 1;
}
static PART int squeeze(void) {                          /* makes room: the first piece that was not used since the last time we came along */
	for (int k = 0; k < 3 * chunks; k++) {
		hand = (hand + 1) % chunks; int o = owner[hand]; if (o < 0) continue;
		if (table[o]) { asleep[o] = table[o]; table[o] = 0; drop(o); continue; }
		if (tough[o]) { tough[o]--; continue; }
		/* what is on the disc as well goes first. There are programs that change what they said they would not */
		if (covered(o) && (guard ? !(asleep[o] & 32) : sum((u32 *)real(hand)) == loaded[o])) { release(o); mem_stats.evicted++; return 1; }
		int again = file_[o].lo == 0 && file_[o].hi == CHUNK; if (again && parts((u32 *)real(hand), 0, CHUNK) != file_[o].sum) again = file_[o].hi = 0;
		mem_stats.tries++; u32 n = pack((u32 *)real(hand), buffer, again ? 7168 : 12288);
		if (n) memset(buffer + n, 0, -n * 4 & 1023); if (n && store(o, (n * 4 + 1023) >> 10)) { give(hand); at_[o] = -1; return 1; }
		if (again) { file_[o].gone = 1; mem_stats.evicted++; give(hand); at_[o] = -1; return 1; }
		if (!n && carry(o)) { mem_stats.carried++; give(hand); at_[o] = -1; return 1; }
		mem_stats.tough++; tough[o] = 5 << file_[o].level; if (file_[o].level < 5) file_[o].level++;
	}
	return 0;
}
static int take(u32 i) { if (!spares) return -1; int c = spare[--spares]; owner[c] = i; at_[i] = c; tough[i] = 0; mem_stats.free = spares; return c; }     /* a chunk for piece i */
static void full(void) { fatal("The program needs more memory than there is"); }
/* what lies on the disc for [from, to) comes into the chunk of piece i, as far as it belongs there */
static PART void fill(u32 i, u32 from, u32 to) {
	u32 a = i * CHUNK; if (from < a) from = a; if (to > a + CHUNK) to = a + CHUNK;
	for (int k = 0; k < roms; k++) { u32 b = rom[k].a > from ? rom[k].a : from, e = rom[k].a + rom[k].n < to ? rom[k].a + rom[k].n : to; if (b < e) disc_read(rom[k].at + (b - rom[k].a), real(at_[i]) + (b - a), e - b); }
}
static PART void again(u64 at, u8 *to) {            /* whole sectors to where the DMA can put them, then into place */
	u32 o = at & 2047; if (!(o & 31)) { disc_read(at, to, CHUNK); return; }
	disc_read(at - o, to, CHUNK); memmove(to, to + o, CHUNK - o); disc_read(at - o + CHUNK, to + CHUNK - o, o);
}
static void bring(u32 i) {
	if (at_[i] >= 0) return; while (spares < RESERVE && squeeze()) ; int c = take(i); if (c < 0) full(); if (table[i]) drop(i);
	if (packed_[i].n && packed_[i].c < 0) { const volatile u32 *s = (volatile u32 *)away[~packed_[i].c]; u32 *to = (u32 *)real(c); for (u32 j = 0; j < CHUNK / 4; j++) to[j] = s[j]; unstore(i); table[i] = phys(to) | (asleep[i] & 0x1FF); mem_stats.unpacked++; return; }
	if (packed_[i].n) { unpack((u32 *)(real(packed_[i].c) + packed_[i].at * 1024), (u32 *)real(c)); unstore(i); table[i] = phys(real(c)) | (asleep[i] & 0x1FF); mem_stats.unpacked++; return; }
	if (file_[i].gone) { file_[i].gone = 0; again(file_[i].at, real(c)); mem_stats.loads++; table[i] = phys(real(c)) | (asleep[i] & 0x1FF); tough[i] = 4; return; }
	memset(real(c), 0, CHUNK); fill(i, i * CHUNK, (i + 1) * CHUNK); mem_stats.loads++; if (!guard) loaded[i] = sum((u32 *)real(c)); table[i] = phys(real(c)) | (guard || fixed(i) ? CLEAN : DIRTY);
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
		if (packed_[i].n || file_[i].gone) bring(i); awake(i); if (at_[i] >= 0) file_[i].hi = file_[i].lo = 0;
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
	for (u32 i = a >> 16; i <= (a + n - 1) >> 16; i++) if (packed_[i].n || file_[i].gone) { bring(i); fill(i, a, a + n); } else if (at_[i] >= 0) fill(i, a, a + n); else if (table[i]) { table[i] = 0; drop(i); }
	return 0;
}
u32 mem_stamp(u32 a) { u32 i = (a & MASK) >> 16; return i >= PIECES ? 0 : packed_[i].n ? packed_[i].stamp : file_[i].gone ? file_[i].sum | 1 : 0; }
int mem_there(u32 a) { a &= MASK; return a < RAM_SIZE && (at_[a >> 16] >= 0 || packed_[a >> 16].n || file_[a >> 16].gone); }
void mem_came(u32 a, u32 n, u64 at) {               /* [a, a + n) was just read from the disc, from byte at on */
	a &= MASK; if (a >= RAM_SIZE || n > RAM_SIZE - a) return;
	while (n) {
		u32 i = a >> 16, lo = a & (CHUNK - 1), k = CHUNK - lo < n ? CHUNK - lo : n, hi = lo + k; u64 b = at - lo; __typeof__(&file_[0]) f = &file_[i];
		if ((lo | hi) & 3 || at < lo) f->hi = f->lo = 0;
		else {
			u32 s = parts((u32 *)(i * CHUNK), lo, hi);
			if (f->hi && f->at == b && f->hi == lo) { f->hi = hi; f->sum += s; } else if (f->hi && f->at == b && f->lo == hi) { f->lo = lo; f->sum += s; } else { f->at = b; f->lo = lo; f->hi = hi; f->sum = s; }
		}
		a += k; at += k; n -= k;
	}
}

/* ---- exceptions */
enum { BRING, CHIP };
static struct { irq_context_t c; u32 address; int what; } aside[8] __attribute__((aligned(32))); static int deep; static u32 usual_fpscr;
static void __attribute__((noreturn)) work(void) {
	int k = deep - 1;
#ifdef PROFILE                                      /* who wants what back */
	if (aside[k].what == BRING && packed_[aside[k].address >> 16].n) printf("PB %lx %lx %lx\n", (unsigned long)aside[k].c.pc, (unsigned long)jit_where(aside[k].c.pc), (unsigned long)aside[k].address >> 16);
#endif
	if (aside[k].what == BRING) bring(aside[k].address >> 16);
	else { mem_stats.chips++; if (!jit_fault(aside[k].c.pc, (u32 *)aside[k].c.r, (u32 *)aside[k].c.fr, aside[k].address, 0)) fatal("what is this at %08lx: %04x", (unsigned long)aside[k].c.pc, *(u16 *)aside[k].c.pc); aside[k].c.pc += 2; }
	asm volatile("trapa #0x70"); __builtin_unreachable();
}
static void back(irq_t code, irq_context_t *c, void *d) { (void)code; (void)d; *c = aside[--deep].c; }
static void later(irq_context_t *c, int what, u32 a) {
	if (deep == 8) { dbgio_printf("XBOX too deep\n"); arch_exit(); }
	aside[deep].c = *c; aside[deep].what = what; aside[deep++].address = a; c->pc = (u32)work; c->r[15] = (c->r[15] - 64) & ~15u; c->fpscr = usual_fpscr;
}
static void wrong(irq_t code, irq_context_t *c, void *d) {   /* anything else: never expected */
	(void)d; dbgio_printf("XBOX exception %x at %08lx pr %08lx sp %08lx, program at %08lx\n", (int)code, (unsigned long)c->pc, (unsigned long)c->pr, (unsigned long)c->r[15], (unsigned long)cpu.eip);
	for (int k = 0; k < 16; k++) dbgio_printf(" r%d %08lx", k, (unsigned long)c->r[k]); dbgio_printf("\nXBOX stack"); for (int k = 0; k < 24; k++) dbgio_printf(" %08lx", (unsigned long)((u32 *)(c->r[15] & ~3u))[k]); for (int k = 0; k < 100; k++) dbgio_printf("\n                                                                                "); arch_exit();
}
static void miss(irq_t code, irq_context_t *c, void *data) {
	u32 a = *(volatile u32 *)0xFF00000C, i = a >> 16; (void)data;
	if (c->pc < 0x80000000) { wrong(code, c, data); return; }                 /* code of the Xbox is no code of the SH-4 */
	if (i < PIECES && (code == EXC_DTLB_MISS_READ || code == EXC_DTLB_MISS_WRITE || code == EXC_DTLB_PV_WRITE)) {
		if (at_[i] >= 0) { awake(i); if (code != EXC_DTLB_MISS_READ) { if (table[i] & 32) return; table[i] |= 32; drop(i); } return; }
		if (covered(i) || packed_[i].n || file_[i].gone || spares <= RESERVE) { later(c, BRING, a); return; }
		if (code == EXC_DTLB_MISS_READ && guard) { table[i] = phys(zeros) | CLEAN; return; }
		int k = take(i);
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
	static const irq_t bad[] = { EXC_ILLEGAL_INSTR, EXC_SLOT_ILLEGAL_INSTR, EXC_GENERAL_FPU, EXC_SLOT_FPU, EXC_FPU }; for (u32 i = 0; i < sizeof bad / sizeof *bad; i++) irq_set_handler(bad[i], wrong, NULL);
	guard = 1; (void)*(volatile u32 *)0x10; *(volatile u32 *)0x10 = 7; guard = !*(volatile u32 *)(zeros + 16); *(volatile u32 *)(zeros + 16) = 0; release(0); if (table[0]) { table[0] = 0; drop(0); } printf("XBOX writes are %s\n", guard ? "guarded" : "not guarded");
	return 0;
}
#ifdef STATS
void mem_census(void) {
	int st = 0, kb = 0, hard = 0, sleepy = 0, aw = 0, small[5] = { 0 }; for (int i = 0; i < chunks; i++) { int o = owner[i]; if (o == STORE) { st++; kb += __builtin_popcountll(full_[i]); } else if (o >= 0) { if (tough[o]) hard++; if (table[o]) aw++; else sleepy++; } } for (int i = 0; i < 64; i++) aw += 0; int vr = 0; for (int i = 0; i < 64; i++) vr += away[i] != NULL;
	for (u32 i = 0; i < PIECES; i++) if (packed_[i].n && packed_[i].c >= 0) small[packed_[i].n <= 1 ? 0 : packed_[i].n <= 8 ? 1 : packed_[i].n <= 24 ? 2 : packed_[i].n <= 40 ? 3 : 4]++;
	printf("XBOX census: store %d (%d KB used), cannot be packed %d, asleep %d, awake %d, in the PowerVR %d, free there %u K; packed to 1/8/24/40/48 KB: %d %d %d %d %d\n", st, kb, hard, sleepy, aw, vr, (unsigned)pvr_mem_available() >> 10, small[0], small[1], small[2], small[3], small[4]);
}
void mem_map(void) {                                /* for each piece in use: pages of 4 KB with something in them; + for what could be read from the disc again */
	printf("XBOX map:"); for (u32 i = 0; i < PIECES; i++) if (at_[i] >= 0) { int n = 0; u32 *q = (u32 *)real(at_[i]); for (int k = 0; k < 16; k++) { u32 o = 0; for (int j = 0; j < 1024; j++) o |= q[k * 1024 + j]; n += o != 0; } printf(" %x:%d%s", i, n, covered(i) ? table[i] & 32 ? "!" : "+" : ""); } printf("\n");
}
void mem_check(void) {                              /* what should still be as on the disc, but is not */
	static u8 b[4096] __attribute__((aligned(32)));
	printf("XBOX evicted %u, loads %u, free %d\n", mem_stats.evicted, mem_stats.loads, spares);
	for (int k = 0; k < roms; k++) if (rom[k].fixed) for (u32 o = 0; o < rom[k].n; o += 4096) { u32 a = rom[k].a + o, n = rom[k].n - o < 4096 ? rom[k].n - o : 4096, d = 0, f = 0; if (at_[a >> 16] < 0 || at_[(a + n - 1) >> 16] < 0) continue; disc_read(rom[k].at + o, b, n);
		for (u32 j = 0; j < n; j++) if (*(u8 *)(a + j) != b[j]) { if (!d++) f = a + j; } if (d) printf("XBOX %x: %u bytes of %u differ, first %08x: %02x not %02x\n", a, d, n, f, *(u8 *)f, b[f - a]); }
}
#endif
