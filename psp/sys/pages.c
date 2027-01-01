/* The memory of the PSP. The MMU puts it at its own addresses, in pages of 64 KB. The PSP has 26 MB of it and the Dreamcast 16 in all: a page
 * gets its place when the program touches it for the first time, and when there is no more, the one that was not used for the longest time
 * has to go. What was read from a file and not changed since comes from the disc again, the rest waits in the free part of the memory of the
 * PowerVR. Programs load much that they do not look at again for minutes. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/sq.h>
#include <malloc.h>
#include <string.h>
#include <stdlib.h>
#include <dc/mmu.h>
#include "psp.h"
#include "draw.h"
#include "dc.h"
extern int german;
#define T(en, de) (german ? de : en)

void jit_flush_icache(void *at, u32 n) { icache_sync_range((uintptr_t)at & ~31u, n + 64); }
void __real_mmu_set_sq_addr(void *addr);
void __wrap_mmu_set_sq_addr(void *addr) {           /* as in nintendont/sys/main.c: only when it changes */
	u32 to = ((u32)addr & 0x1FF00000) | 0x1FE; volatile u32 *d = (volatile u32 *)(0xF7000000 + 62 * 256);
	if (*d == to) return; d[0] = to; d[256 / 4] = to + 0x100000;
}
int sq_windows;
u32 *sq_open(u32 to) {
	if (!sq_windows) return sq_lock((void *)to);
	to &= 0x1FFFFFFF; return (u32 *)(to >= 0x10000000 ? 0xE0200000 | (to & 0xFFFE0) : to >= 0x04000000 ? 0xE0800000 | (to & 0x7FFFE0) : 0xE0400000 | (to & 0x1FFFE0));
}
void sq_close(void) { sq_wait(); if (!sq_windows) sq_unlock(); }
#define PAGE 65536
#define HERE 0x1EE                                  /* valid, 64 KB, may be written, cached, shared; has been written */
u32 tlb_table[0x1000], tlb_rest; extern u32 tlb_gate[]; extern u8 tlb_fill[];      /* for each 64 KB of the PSP what the TLB gets, or 0: see tlb.S */
static u8 *frame[256]; int frames, frames_free;
static const char *volatile stopped; static u32 stopped_at;
static int page_of(u32 a) { u32 b = a & 0x3FFFFFFF; return a < 0x80000000 && (b - RAM_BASE < RAM_SIZE || b - VRAM_BASE < VRAM_SIZE || b - PAD_BASE < 0x4000) ? (int)(b >> 16) : -1; }

/* The TLB may only be changed by a program that is not in the cache itself. Everything goes, and those entries that are not of the PSP come back:
 * to delete single ones would do on the SH-4, but Flycast goes on with what it knew */
static struct { u32 at, what, where; } others[64];
static void __attribute__((noinline, aligned(32))) tlb_anew(int n) {
	volatile u32 *c = (volatile u32 *)0xFF000010; *c |= 4; asm volatile("nop; nop; nop; nop; nop; nop; nop; nop");
	for (int i = 0; i < n; i++) { volatile u32 *e = (volatile u32 *)others[i].at; e[0x1000000 / 4] = others[i].where; *e = others[i].what; } asm volatile("nop; nop; nop; nop; nop; nop; nop; nop");
}
static void entries_off(int page) {                 /* the one of a page, -1: all those of the PSP */
	int irq = irq_disable(), n = 0; void (*anew)(int) = (void (*)(int))(((u32)tlb_anew & 0x1FFFFFFF) | 0xA0000000);
	for (int i = 0; i < 64; i++) { volatile u32 *e = (volatile u32 *)(0xF6000000 + i * 256); u32 v = *e; if (v & 0x100 && v >= 0x80000000) { others[n].at = (u32)e; others[n].what = v; others[n++].where = e[0x1000000 / 4]; } }
	anew(n); irq_restore(irq);
}
/* a page without the bit that says it has been written: the first write is an exception, and that sets it */
#define WRITTEN 4
int plat_written(u32 at, u32 n) { for (u32 a = at & ~(PAGE - 1u); a < at + n; a += PAGE) { int p = page_of(a); if (p < 0 || tlb_table[p] & WRITTEN) return 1; } return 0; }
void plat_clean(u32 at, u32 n) { int some = 0; for (u32 a = at & ~(PAGE - 1u); a < at + n; a += PAGE) { int p = page_of(a); if (p >= 0 && tlb_table[p] & WRITTEN) { tlb_table[p] &= ~WRITTEN; some = 1; } } if (some) entries_off(-1); }
static int is_empty(const u32 *p) { for (const u32 *e = p + PAGE / 4; p < e; p += 8) if (p[0] | p[1] | p[2] | p[3] | p[4] | p[5] | p[6] | p[7]) return 0; return 1; }

/* ---- pages that have to go. Each has up to two copies: a place in the memory of the PowerVR and a place in a file, both only as long as the
 * program does not write to it. A page with neither is empty. tlb.S notes which ones are used */
#define FIRST (RAM_BASE >> 16)
#define PAGES (RAM_SIZE >> 16)
#define SLOTS 80
#define LEAVE (1200 << 10)                          /* of the video memory: for the textures of the next pictures */
#define NAMES 24
#define OPEN 2
u8 tlb_used[0x1000]; struct Pages pages_stats;
static struct { s8 slot, file; u8 age; u32 at, when, sum; } pg[PAGES];
static u8 *slot[SLOTS]; static s16 slot_of[SLOTS]; static int slots, slots_free;      /* -1: nothing is there */
static char *name_of[NAMES]; static int names; static struct { file_t f; int name; } open_[OPEN];
static u32 turn; static int dirty_frames;
int plat_touched(u32 at) { int p = page_of(at), i = p - FIRST; return p < 0 || tlb_table[p] || ((unsigned)i < PAGES && (pg[i].slot >= 0 || pg[i].file >= 0)); }
#define FRAME(p) ((u8 *)((tlb_table[p] & 0x1FFF0000) | 0x80000000))
static void slot_off(int i) { int s = pg[i].slot; if (s >= 0) { slot_of[s] = -1; slots_free++; pg[i].slot = -1; } }
static void copies_off(int p) { int i = p - FIRST; if ((unsigned)i < PAGES) { slot_off(i); pg[i].file = -1; } }
static void ages(void) { for (int i = 0; i < PAGES; i++) if (tlb_table[FIRST + i]) { if (tlb_used[FIRST + i]) pg[i].age = 0; else if (pg[i].age < 255) pg[i].age++; tlb_used[FIRST + i] = 0; } entries_off(-1); }
static void give(int p) { u8 *f = FRAME(p); tlb_table[p] = 0; frame[frames_free++] = f; }
/* more places in the video memory. Also in the middle of an exception: nobody reaches for memory of the PSP while he is in pvr_mem_malloc */
static void slots_more(void) { while (slots_free < 4 && slots < SLOTS && pvr_mem_available() > LEAVE + PAGE) { u8 *m = pvr_mem_malloc(PAGE); if (!m) break; slot_of[slots] = -1; slots_free++; slot[slots++] = (u8 *)(((u32)m & 0x00FFFFFF) | 0xA4000000); } }
static int slot_get(void) {
	if (slots_free) for (int s = 0; s < slots; s++) if (slot_of[s] < 0) return s;
	int b = -1; for (int s = 0; s < slots; s++) { int i = slot_of[s]; if (tlb_table[FIRST + i] && (b < 0 || pg[i].when > pg[slot_of[b]].when)) b = s; }      /* copies of pages that are here */
	if (b >= 0) slot_off(slot_of[b]); return b;
}
static void copy_out(volatile u32 *to, const u32 *from) { for (int i = 0; i < PAGE / 4; i += 8) { to[0] = from[0]; to[1] = from[1]; to[2] = from[2]; to[3] = from[3]; to[4] = from[4]; to[5] = from[5]; to[6] = from[6]; to[7] = from[7]; to += 8; from += 8; } }
/* A page that is said to be as it came is looked at once more before it goes. On the SH-4 that would not be needed, but Flycast does not always
 * tell of the first write when the page was read before */
static u32 sum_of(const u32 *p) { u32 a = 1, b = 0; for (const u32 *e = p + PAGE / 4; p < e; p += 4) { a += p[0]; b += a; a += p[1]; b += a; a += p[2]; b += a; a += p[3]; b += a; } return a ^ (b << 7 | b >> 25); }
#ifdef CHECK_PAGES
#define SUM_IN(i, f, how) do { if (pg[i].sum != sum_of((u32 *)(f))) dbgio_printf("PSP page %x is wrong: from %s, file %d at %lx\n", FIRST + (i), how, pg[i].file, (unsigned long)pg[i].at); } while (0)
#else
#define SUM_IN(i, f, how) ((void)0)
#endif
static int page_goes(void) {                        /* the one that has not been used for the longest time. 0: none can */
	static u32 last; int irq = irq_disable(), best = -1, most = -1; if (turn - last > 12) { last = turn; ages(); }
	slots_more(); int room = slots_free; if (!room) for (int s = 0; s < slots && !room; s++) room = tlb_table[FIRST + slot_of[s]] != 0;
	for (int i = 0; i < PAGES; i++) {
		int p = FIRST + i; if (!tlb_table[p] || turn - pg[i].when < 8) continue; int clean = !(tlb_table[p] & WRITTEN), cheap = clean && pg[i].slot >= 0, disc = clean && pg[i].file >= 0;
		if (!cheap && !disc && !room) continue;
		u32 old = turn - pg[i].when; int score = (pg[i].age << 9) + (old > 511 ? 511 : old); if (!cheap && !room) score >>= 1;      /* the disc is slow */ if (score > most) { most = score; best = p; }
	}
	if (best >= 0) {
		int i = best - FIRST, clean = !(tlb_table[best] & WRITTEN); u8 *f = FRAME(best); u32 sum = sum_of((u32 *)f);
		if (clean && (pg[i].slot >= 0 || pg[i].file >= 0) && sum != pg[i].sum) { copies_off(best); clean = 0; if (!slots_free && !room) { tlb_table[best] |= WRITTEN; irq_restore(irq); return page_goes(); } } pg[i].sum = sum;
		if (!clean && is_empty((u32 *)f)) copies_off(best); else if (!(clean && pg[i].slot >= 0)) { int s = -1; if ((slots_free || !(clean && pg[i].file >= 0)) && (s = slot_get()) >= 0) { copy_out((volatile u32 *)slot[s], (u32 *)f); slot_of[s] = i; slots_free--; pg[i].slot = s; pages_stats.out++; } else pages_stats.dropped++; }
		give(best); entries_off(best);
	}
	irq_restore(irq); return best >= 0;
}
/* a place for a page. clear: with nothing in it */
static u32 frame_get(int clear) {
	/* all are in use: programs clear a lot of memory they do not need. What is empty goes back */
	static u32 looked; if (!frames_free && (!looked || turn - looked > 400)) { looked = turn | 1; for (int p = 0; p < 0x1000; p++) if (tlb_table[p] && is_empty((u32 *)FRAME(p))) { copies_off(p); give(p); } entries_off(-1); dirty_frames = 1; }
	if (!frames_free) { dirty_frames = 1; if (!page_goes()) return 0; }
	u8 *f = frame[--frames_free]; if (clear && dirty_frames) memset(f, 0, PAGE); return ((u32)f & 0x1FFFFFFF) | HERE;
}
/* now and then, when nothing else goes on: a little in advance, so that the program does not wait */
void pages_watch(int second) {
	if (frames_free > 12) return; if (second) ages();
	slots_more();
	for (int n = 0; n < 2 && frames_free < 3; n++) { dirty_frames = 1; if (!page_goes()) break; }
}
/* the textures need the place. 0: there is nothing to give */
int pages_less(void) {
	int irq = irq_disable(), b = -1; for (int s = 0; s < slots; s++) { int i = slot_of[s]; if (i < 0 || tlb_table[FIRST + i] || pg[i].file >= 0) { b = s; if (i < 0) break; } }
	if (b >= 0) { int i = slot_of[b]; if (i >= 0) slot_off(i); void *m = slot[b]; slots--; slots_free--; if (b != slots) { slot[b] = slot[slots]; slot_of[b] = slot_of[slots]; if (slot_of[b] >= 0) pg[slot_of[b]].slot = b; } pvr_mem_free(m); }
	irq_restore(irq); return b >= 0;
}

/* ---- what comes from files: pages that are full of it can come again */
int pages_name(const char *s) { for (int i = 0; i < names; i++) if (!strcmp(name_of[i], s)) return i; if (names == NAMES || !(name_of[names] = strdup(s))) return -1; return names++; }
/* Many programs read small pieces one after the other. As long as nobody else writes there in between, which the MMU would tell, it is as good as one */
static struct { int name; u32 from, at, to; } runs[2], run; static int run_at;      /* two: the place of the C library and the one it copies to */
static void pages_from_file(u32 to, int n, int name, u32 at) {
	int some = 0;
	for (u32 a = (to + PAGE - 1) & ~(PAGE - 1u); a + PAGE <= to + n; a += PAGE) { int p = page_of(a), i = p - FIRST; if ((unsigned)i >= PAGES || !tlb_table[p] || (pg[i].file == name && !(tlb_table[p] & WRITTEN))) continue; slot_off(i); pg[i].file = name; pg[i].at = at + (a - to); pg[i].sum = sum_of((u32 *)FRAME(p)); tlb_table[p] &= ~WRITTEN; some = 1; }
	if (some) entries_off(-1);
}
/* n bytes of the file are about to go there, and are there */
void pages_reads(u32 to, int name, u32 at) {
	int p = page_of(to); if (p < 0 || name < 0) { run.name = -1; return; }
	runs[run_at] = run; for (int k = 0; k < 2; k++) if (runs[k].name == name && runs[k].to == to && runs[k].at + (to - runs[k].from) == at) { run = runs[run_at = k]; break; } else if (k) { run_at ^= 1; run = runs[run_at]; }
	if (run.name == name && run.to == to && run.at + (to - run.from) == at && (!(to & (PAGE - 1)) || (tlb_table[p] && !(tlb_table[p] & WRITTEN)))) return;
	run.name = name; run.from = run.to = to; run.at = at;
}
void pages_read(int n) {
	if (run.name < 0) return; u32 was = run.to; run.to += n; u32 a = was & ~(PAGE - 1u), full = a < run.from ? run.from : a; if ((run.to ^ was) >= PAGE) pages_from_file(full, run.to - full, run.name, run.at + (full - run.from));
	int p = page_of(run.to - 1), i = p - FIRST; if ((unsigned)i < PAGES && run.to & (PAGE - 1) && (run.to & ~(PAGE - 1u)) >= run.from && tlb_table[p] & WRITTEN) { copies_off(p); tlb_table[p] &= ~WRITTEN; entries_off(p); }
}
/* A page that comes from the disc: that cannot be done in an exception. The program goes on here, and what it was doing is put back afterwards */
static irq_context_t before __attribute__((aligned(32))); static u32 coming; static u8 sector[2048] __attribute__((aligned(32)));
static file_t file_of(int name) {
	static int next; for (int i = 0; i < OPEN; i++) if (open_[i].f > 0 && open_[i].name == name) return open_[i].f;
	int i = next++ % OPEN; if (open_[i].f > 0) fs_close(open_[i].f); open_[i].f = fs_open(name_of[name], O_RDONLY); open_[i].name = name; return open_[i].f;
}
static void from_disc(int p) {
	int i = p - FIRST; u8 *m = (u8 *)(coming & 0x1FFF0000 | 0x80000000); u32 at = pg[i].at, d = at & 2047; file_t f = file_of(pg[i].file); int ok = 0;
	for (int k = 0; k < 4 && !ok; k++) ok = f >= 0 && fs_seek(f, at - d, SEEK_SET) >= 0 && fs_read(f, m, PAGE) == PAGE && (!d || fs_read(f, sector, 2048) >= (int)d);
	if (!ok) fatal(T("The disc cannot be read", "Die Disc ist nicht lesbar")); if (d) { memmove(m, m + d, PAGE - d); memcpy(m + PAGE - d, sector, d); }
	SUM_IN(i, m, name_of[pg[i].file]); tlb_table[p] = coming & ~WRITTEN; pages_stats.disc++; asm volatile("trapa #0x51"); for (;;) ;
}
static void goes_on(irq_t code, irq_context_t *c, void *data) { *c = before; }
static int page_comes(int p, irq_context_t *c) {
	int i = p - FIRST, ram = (unsigned)i < PAGES, s = ram ? pg[i].slot : -1; turn++; u32 e = frame_get(s < 0 && (!ram || pg[i].file < 0)); if (!e) return 0;
	tlb_used[p] = 1; if (!ram) { tlb_table[p] = e; return 1; } pg[i].age = 0; pg[i].when = turn;
	if (s >= 0) { u32 *to = (u32 *)((e & 0x1FFF0000) | 0x80000000); const volatile u32 *from = (volatile u32 *)slot[s]; for (int k = 0; k < PAGE / 4; k++) to[k] = from[k]; SUM_IN(i, to, "the video memory"); tlb_table[p] = e & ~WRITTEN; pages_stats.in++; return 1; }
	if (pg[i].file < 0) { tlb_table[p] = e; return 1; }
	before = *c; coming = e; c->pc = (u32)from_disc; c->r[4] = p; c->r[15] = (c->r[15] & ~31u) - 64; c->sr &= ~0xF0; c->fpscr = 0x40000; return 1;
}
void frames_back(void) {
	for (int p = 0; p < 0x1000; p++) { if (tlb_table[p]) { memset(FRAME(p), 0, PAGE); give(p); } copies_off(p); } entries_off(-1); dirty_frames = 1;
	for (int i = 0; i < OPEN; i++) if (open_[i].f > 0) { fs_close(open_[i].f); open_[i].f = 0; }
}
static void stop_here(void) { fatal(stopped, (unsigned)stopped_at, (unsigned)cpu.pc, (unsigned)cpu.r[31]); }
static void touched(irq_t code, irq_context_t *c, void *data) {
	u32 a = *(volatile u32 *)0xFF00000C; int p = page_of(a);
	if (p >= 0 && tlb_table[p] && code == EXC_INITIAL_PAGE_WRITE) { tlb_table[p] |= WRITTEN; copies_off(p); entries_off(p); return; }
	if (p >= 0 && !tlb_table[p] && (code == EXC_DTLB_MISS_READ || code == EXC_DTLB_MISS_WRITE)) {
		if (page_comes(p, c)) return;
		stopped = T("This program needs more memory than the Dreamcast has. (%08X)", "Dieses Programm braucht mehr Speicher, als die Dreamcast hat. (%08X)");
	}
	dbgio_printf("PSP crash %x at %08lx pr %08lx, address %08lx, program at %08lx ra %08lx\n", (int)code, (unsigned long)c->pc, (unsigned long)c->pr, (unsigned long)a, (unsigned long)cpu.pc, (unsigned long)cpu.r[31]);
	if (!stopped) stopped = T("The program reached for an address that does not exist: %08X (near %08X, %08X)", "Das Programm griff auf eine Adresse zu, die es nicht gibt: %08X (bei %08X, %08X)");
	stopped_at = a; c->pc = (u32)stop_here; c->sr &= ~0x10000000; c->r[15] = (c->r[15] & ~7u) - 64;
}
int memory_init(void) {
	memset(pg, -1, sizeof pg); irq_set_handler(IRQ_TRAP_CODE(0x51), goes_on, NULL);
	/* everything else has its place now: all that is left, but for the files the program changes, lists of its threads and the like */
	for (frames = 224; frames > 32; frames--) { void *volatile spare = malloc(700 << 10); u8 *m = spare ? memalign(PAGE, frames * PAGE) : NULL; free(spare); if (m) { memset(m, 0, frames * PAGE); for (int i = 0; i < frames; i++) frame[i] = m + (frames - 1 - i) * PAGE; break; } }
	frames_free = frames; if (frames <= 32) return 0;
	{ u32 at; asm("stc vbr,%0" : "=r"(at)); u16 *p = (u16 *)(at + 0x400); if ((p[1] & 0xF000) != 0xA000) return 0; int d = (p[1] & 0xFFF) << 20 >> 20; tlb_rest = (u32)(p + 1) + 4 + d * 2; int irq = irq_disable(); memcpy(p, tlb_gate, 12); icache_sync_range((u32)p, 32); irq_restore(irq); }
	/* see nintendont/sys/main.c: Flycast has an MMU only for a program with this name at this place, and empty tables */
	static const u16 name[11] = { 'S', 'H', '-', '4', ' ', 'K', 'e', 'r', 'n', 'e', 'l' }; u16 *place = (u16 *)0x8C0110A8, was[11];
	int irq = irq_disable(); memcpy(was, place, sizeof was); memcpy(place, name, sizeof was);
	static u32 none[512], groups[64]; for (int i = 0; i < 64; i++) groups[i] = (u32)none & 0x1FFFFFFF; *(volatile u32 *)0xFF000008 = (u32)groups & 0x1FFFFFFF;
	*(volatile u32 *)0xFF000010 = 4; mmu_init_basic(); memcpy(place, was, sizeof was); irq_restore(irq);
	mmu_page_map_static(0xE0200000, 0x10000000, PAGE_SIZE_1M, MMU_KERNEL_RDWR, false); for (u32 i = 0; i < 2; i++) mmu_page_map_static(0xE0400000 + (i << 20), 0x00800000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	for (u32 i = 0; i < 8; i++) mmu_page_map_static(0xE0800000 + (i << 20), 0x04000000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	sq_windows = 1; static const irq_t code[] = { EXC_DTLB_MISS_READ, EXC_DTLB_MISS_WRITE, EXC_DATA_ADDRESS_READ, EXC_DATA_ADDRESS_WRITE, EXC_DTLB_PV_READ, EXC_DTLB_PV_WRITE, EXC_INITIAL_PAGE_WRITE, EXC_ITLB_MISS };
	for (unsigned i = 0; i < sizeof code / sizeof *code; i++) irq_set_handler(code[i], touched, NULL); return 1;
}

