/* The Nintendo DS on the Dreamcast: start, choice of the game, memory with the MMU, controllers, pen, menu, memory cards.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/mmu.h>
#include <dc/sq.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <dc/flashrom.h>
#include <arch/timer.h>
#include <arch/rtc.h>
#include <dirent.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "nds.h"
#include "draw.h"
#include "dc.h"
#include "../../saturn/sys/pack.h"
#ifndef KEYS
#define KEYS ""
#endif
KOS_INIT_FLAGS(INIT_DEFAULT);

static int german;
#define T(en, de) (german ? de : en)
#define WHITE 0xFFFFFFFF
#define GREY  0xFFA0A8B8
#define GOLD  0xFFFFC040

/* ---- messages */
static char note[80]; static u64 note_until;
static void tell(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("NDS %s\n", note); }
static void show_note(void) { if (timer_ms_gettime64() >= note_until) return; int w = video_text_width(note); video_box(320 - w / 2 - 12, 436, w + 24, 32, 0xC0101828); video_text(320 - w / 2, 440, WHITE, note); }
void say(const char *f, ...) { va_list a; va_start(a, f); printf("NDS "); vprintf(f, a); printf("\n"); va_end(a); }
void fatal(const char *f, ...) {
	static char b[120]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); printf("NDS stop: %s\n", b);
	for (;;) { video_text(320 - video_text_width(b) / 2, 220, WHITE, b); video_again(); vid_waitvbl(); }
}


/* ---- the MMU puts the memory of the DS where translated programs expect it, see jit.c: that of the ARM9 at its own place, that of the ARM7 2^29 higher.
 * A page is entered when it is missed for the first time; devices and video memory have none */
extern u32 jit_fault_pc; int jit_is_code(u32 pc); extern u8 jit_fault_entry[]; int jit_start(void);
extern struct JitStats { u32 blocks, bytes, flushes, faults, interp, again, voids, kills; } jit_stats;
void jit_flush_icache(void *at, u32 n) { icache_sync_range((uintptr_t)at & ~31u, n + 64); }
void *jit_code_space(u32 n) { return memalign(32, n); }
static u32 tlb_misses; extern int jit_askew;
enum { P4K = 1, P64K, P1M };
/* the page with this address: where it lies, how large it is; 0: there is no plain memory */
static int page_of(u32 a, u32 *to) {
	if (a >> 29 == 1) { a &= 0x1FFFFFFF; switch (a >> 24) {
		case 2: *to = (u32)main_ram + (a & 0x300000); return P1M;
		case 3: if (a & 0x800000 || wram_at7 == wram7) { *to = (u32)wram7; return P64K; } *to = (u32)wram_at7 + (a & wram_mask7 & ~4095u); return P4K; }
		return 0; }
	if (a < arm9.itcm_size) { *to = (u32)itcm + (a & 0x7000); return P4K; }
	/* the cache has to find a byte at the same place by both addresses: for that they have to be alike up to bit 13 */
	u32 d = arm9.dtcm, n = arm9.dtcm_size; if (a - d < n) { if (d & 0x3FFF || n < 4096) return 0; *to = (u32)dtcm + (a & 0x3000); return P4K; }
	switch (a >> 24) {
	case 2: {
		u32 at = (u32)main_ram + (a & (MAIN_SIZE - 1)); if (!n || (a ^ d) >> 20) { *to = at & 0xFFF00000; return P1M; }
		if ((a ^ d) >> 16 && ((a & 0xFFFF0000) - d >= n)) { *to = at & 0xFFFF0000; return P64K; } *to = at & 0xFFFFF000; return (a & ~4095u) - d < n || d - (a & ~4095u) < 4096 ? 0 : P4K; }
	case 3: if (!wram_at9) return 0; *to = (u32)wram_at9 + (a & wram_mask9 & ~4095u); return P4K; }
	return 0;
}
static void page_enter(u32 a, u32 to, int kind) {
	static const u32 mask[4] = { 0, 0xFFFFF000, 0xFFFF0000, 0xFFF00000 }, size[4] = { 0, 0x10, 0x80, 0x90 }; tlb_misses++;
	*(volatile u32 *)0xFF000000 = a & mask[kind]; *(volatile u32 *)0xFF000004 = (to & 0x1FFFFFFF & mask[kind]) | 0x100 | size[kind] | 0x60 | 8 | 4 | 2; asm volatile("ldtlb; nop; nop; nop; nop; nop; nop; nop; nop");
}
static void no_memory(irq_t code, irq_context_t *c, void *data) {
	if (code == EXC_DTLB_MISS_READ || code == EXC_DTLB_MISS_WRITE) { u32 a = *(volatile u32 *)0xFF00000C, to; if (a < 0x40000000) { int k = page_of(a, &to); if (k) { page_enter(a, to, k); return; } } }
	extern u8 probe_at[]; if (c->pc == (u32)probe_at) { jit_askew = 0; c->pc += 2; return; }
	if (!jit_is_code(c->pc)) {
		dbgio_printf("NDS crash %x at %08lx pr %08lx address %08lx, arm9 %08lx arm7 %08lx\n", (int)code, (unsigned long)c->pc, (unsigned long)c->pr, *(volatile unsigned long *)0xFF00000C, (unsigned long)arm9.r[15], (unsigned long)arm7.r[15]);
		for (int i = 0; i < 16; i++) dbgio_printf(" r%d %08lx", i, (unsigned long)c->r[i]); dbgio_printf("\n");
		arch_exit();
	}
	jit_fault_pc = c->pc; c->pc = (u32)jit_fault_entry;
}
/* In place of KallistiOS's own (see the Makefile), which writes the two entries of its window for the store queues anew each time. After some ten thousands
 * of that Flycast sends all to the place before: the ends of the lists do not reach the PowerVR and the picture stands still. So only when it changes */
void __wrap_mmu_set_sq_addr(void *addr) {
	u32 to = ((u32)addr & 0x1FF00000) | 0x1FE; volatile u32 *d = (volatile u32 *)(0xF7000000 + 62 * 256);
	if (*d == to) return; d[0] = to; d[256 / 4] = to + 0x100000;
}
int sq_windows;
u32 *sq_open(u32 to) {
	if (!sq_windows) return sq_lock((void *)to);
	to &= 0x1FFFFFFF; return (u32 *)(to >= 0x10000000 ? 0xE0200000 | (to & 0xFFFE0) : to >= 0x04000000 ? 0xE0800000 | (to & 0x7FFFE0) : 0xE0400000 | (to & 0x1FFFE0));
}
void sq_close(void) { sq_wait(); if (!sq_windows) sq_unlock(); }
/* The entries of the TLB may only be changed by a program that is not in the cache itself. Not to 0: Flycast takes that for the page at 0, void or not */
static void __attribute__((noinline, aligned(32))) entry_off(volatile u32 *e) { *e = 0x7FFFF000; asm volatile("nop; nop; nop; nop; nop; nop; nop; nop"); }
static int mapped;
void map_changed(void) {                            /* TCM or WRAM are somewhere else: all pages of the DS are entered anew */
	static u32 had[7]; u32 is[7] = { arm9.itcm_size, arm9.dtcm, arm9.dtcm_size, (u32)wram_at9, (u32)wram_at7, wram_mask9, wram_mask7 }; if (!mapped || !memcmp(is, had, sizeof is)) return; memcpy(had, is, sizeof had);
	int irq = irq_disable(); void (*off)(volatile u32 *) = (void (*)(volatile u32 *))(((u32)entry_off & 0x1FFFFFFF) | 0xA0000000);
	for (int i = 0; i < 64; i++) { volatile u32 *e = (volatile u32 *)(0xF6000000 + i * 256); if (*e & 0x100 && *e < 0x40000000) off(e); }
	irq_restore(irq);
}
static void map(void) {
	/* The emulator Flycast leaves the MMU out unless it finds this name of Windows CE at a certain place in the moment
	 * when the MMU is turned on. It is there for that moment only; for the console it means nothing. */
	static const u16 name[11] = { 'S', 'H', '-', '4', ' ', 'K', 'e', 'r', 'n', 'e', 'l' }; u16 *place = (u16 *)0x8C0110A8, was[11];
	int irq = irq_disable(); memcpy(was, place, sizeof was); memcpy(place, name, sizeof was);
	/* and it looks up missing pages in the tables of Windows CE: here are empty ones */
	static u32 none[512], groups[64]; for (int i = 0; i < 64; i++) groups[i] = (u32)none & 0x1FFFFFFF; *(volatile u32 *)0xFF000008 = (u32)groups & 0x1FFFFFFF;
	*(volatile u32 *)0xFF000010 = 4;                /* old entries of the TLB are void */
	mmu_init_basic();
	memcpy(place, was, sizeof was); irq_restore(irq);
	mmu_page_map_static(0xE0200000, 0x10000000, PAGE_SIZE_1M, MMU_KERNEL_RDWR, false); for (u32 i = 0; i < 2; i++) mmu_page_map_static(0xE0400000 + (i << 20), 0x00800000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	for (u32 i = 0; i < 8; i++) mmu_page_map_static(0xE0800000 + (i << 20), 0x04000000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	sq_windows = 1; mapped = 1;
	static const irq_t code[] = { EXC_DTLB_MISS_READ, EXC_DTLB_MISS_WRITE, EXC_DATA_ADDRESS_READ, EXC_DATA_ADDRESS_WRITE, EXC_DTLB_PV_READ, EXC_DTLB_PV_WRITE };
	for (int i = 0; i < 6; i++) irq_set_handler(code[i], no_memory, NULL);
	/* does a word at an odd place raise an exception? On the console it does, in Flycast only the first time a page is used */
	jit_askew = 1; u32 v = *(volatile u32 *)0x02000000; asm volatile(".global _probe_at\n_probe_at: mov.l @%1, %0" : "=r"(v) : "r"(0x02000002)); (void)v; if (jit_askew) dbgio_printf("NDS: this is no real SH-4, words at odd places cost more\n");
}
void mem_init(void) { memset(main_ram, 0, MAIN_SIZE); arm7.bias = 0x20000000; }

/* ---- games on the disc: NAME.NDS, their titles in GAMES.LST */
#define GAMES 200
static struct Game { char file[24], title[48]; } *game; static int games, chosen;
static void look_for_games(void) {
	game = calloc(GAMES, sizeof *game); DIR *d = opendir("/cd"); struct dirent *e;
	while (d && games < GAMES && (e = readdir(d))) {
		const char *p = strrchr(e->d_name, '.'); if (!p || strcasecmp(p, ".nds") || strlen(e->d_name) > 23) continue;
		strcpy(game[games].file, e->d_name); snprintf(game[games].title, 48, "%.*s", (int)(p - e->d_name), e->d_name); games++;
	}
	if (d) closedir(d);
	FILE *f = fopen("/cd/games.lst", "r"); char line[128];
	while (f && fgets(line, sizeof line, f)) {
		char *b = strchr(line, '|'); if (!b) continue; *b++ = 0; b[strcspn(b, "\r\n")] = 0;
		for (int i = 0; i < games; i++) if (!strcasecmp(game[i].file, line)) snprintf(game[i].title, 48, "%.40s", b);
	}
	if (f) fclose(f);
	for (int i = 1; i < games; i++) for (int k = i; k && strcasecmp(game[k].title, game[k - 1].title) < 0; k--) { struct Game t = game[k]; game[k] = game[k - 1]; game[k - 1] = t; }
}
/* the game and the card of the programs, in pieces of 32 KB, as many as there is memory for; the one that waited longest goes */
#define PIECE (32u << 10)
static file_t file[2] = { -1, -1 }; static u32 file_size[2]; static u8 *pieces; static int npieces; static u32 *piece_no, *piece_used, piece_clock, piece_loads; u32 rom_size;
static const u8 *piece(int f, u32 n) {
	static u32 last = ~0u; static const u8 *last_at; const u32 no = n | (u32)f << 30; if (no == last) return last_at; int old = 0;
	for (int i = 0; i < npieces; i++) { if (piece_no[i] == no) { old = i; goto have; } if (piece_used[i] < piece_used[old]) old = i; }
	u8 *p = pieces + old * PIECE; fs_seek(file[f], n * PIECE, SEEK_SET); int r = fs_read(file[f], p, PIECE); if (r < 0) r = 0; if (r < (int)PIECE) memset(p + r, 0xFF, PIECE - r); piece_no[old] = no; piece_loads++;
have:
	piece_used[old] = ++piece_clock; last = no; return last_at = pieces + old * PIECE;
}
static void file_read(int f, u32 at, u8 *to, u32 n) {
	while (n) { u32 k = PIECE - at % PIECE; if (k > n) k = n; if (at < file_size[f]) memcpy(to, piece(f, at / PIECE) + at % PIECE, k); else memset(to, 0xFF, k); to += k; at += k; n -= k; }
}
int rom_read(u32 at, void *to, u32 n) { file_read(0, at, to, n); return 0; }
/* What programs write onto their card is remembered as long as the console is on */
#define WRITES 512
static struct { u32 sector; u8 *p; } *wrote; static int writes; static int wrote_find(u32 s) { for (int i = 0; i < writes; i++) if (wrote[i].sector == s) return i; return -1; }
int disk_read(u32 s, void *to, int n) { for (u8 *p = to; n; n--, s++, p += 512) { int i = writes ? wrote_find(s) : -1; if (i >= 0) memcpy(p, wrote[i].p, 512); else file_read(1, s * 512, p, 512); } return 0; }
int disk_write(u32 s, const void *from, int n) {
	if (!wrote && !(wrote = calloc(WRITES, sizeof *wrote))) return -1;
	for (const u8 *p = from; n; n--, s++, p += 512) { int i = wrote_find(s); if (i < 0) { if (writes == WRITES || !(wrote[writes].p = malloc(512))) return -1; i = writes++; wrote[i].sector = s; } memcpy(wrote[i].p, p, 512); } return 0;
}
static int game_open(int g) {
	char path[40]; snprintf(path, sizeof path, "/cd/%s", game[g].file); file[0] = fs_open(path, O_RDONLY); if (file[0] < 0) return -1; rom_size = file_size[0] = fs_total(file[0]); if (rom_size < 512) return -1;
	file[1] = fs_open("/cd/FILES.IMG", O_RDONLY); if (file[1] >= 0) { file_size[1] = fs_total(file[1]); disk_there = 1; }
	u32 want = (file_size[0] + PIECE - 1) / PIECE + (file_size[1] + PIECE - 1) / PIECE; if (want > 400) want = 400;
	/* 500 KB are left for the pictures of sprites, for saved games and the menu */
	for (;; want--) { void *volatile rest = malloc(500 << 10); pieces = rest ? memalign(32, want * PIECE) : NULL; free(rest); if (pieces) break; if (want < 8) return -1; }
	npieces = want; piece_no = malloc(want * 4); piece_used = calloc(want, 4); memset(piece_no, 0xFF, want * 4); printf("NDS %s: %lu KB, %lu KB of files, %lu KB of memory for both\n", game[g].title, (unsigned long)rom_size >> 10, (unsigned long)file_size[1] >> 10, (unsigned long)want * 32); return 0;
}
#ifdef CHECKSUMS
void clock_get(int t[7]) { static const int d[7] = { 26, 1, 2, 5, 10, 20, 30 }; memcpy(t, d, sizeof d); }
#else
void clock_get(int t[7]) { time_t x = time(NULL); struct tm *m = gmtime(&x); int y = m->tm_year - 100; t[0] = y < 0 || y > 99 ? 27 : y; t[1] = m->tm_mon + 1; t[2] = m->tm_mday; t[3] = m->tm_wday; t[4] = m->tm_hour; t[5] = m->tm_min; t[6] = m->tm_sec; }
#endif

/* ---- settings */
enum { STACKED, BESIDE, LARGE_UP, LARGE_LOW, ONLY_UP, ONLY_LOW, LAYOUTS };
static const struct Place places[LAYOUTS][2] = {
	{ { 160, 0, 1.25f, 1 }, { 160, 240, 1.25f, 1 } }, { { 0, 120, 1.25f, 1 }, { 320, 120, 1.25f, 1 } }, { { 0, 48, 2, 1 }, { 512, 336, .5f, 1 } },
	{ { 512, 48, .5f, 1 }, { 0, 48, 2, 1 } }, { { 0, 0, 2.5f, 1 }, { 0, 0, 1, 0 } }, { { 0, 0, 1, 0 }, { 0, 0, 2.5f, 1 } } };
static struct { char id[4]; u8 layout, buttons, smooth, stick; } set = { "DSA1", 0, 0, 0, 0 };
static void set_use(void) { place[0] = places[set.layout][0]; place[1] = places[set.layout][1]; smooth_all = set.smooth; }

/* ---- memory cards */
static u8 icon[512]; static const u16 icon_pal[4] = { 0x0000, 0xF888, 0xF4AF, 0xFFFF };
static void make_icon(void) {                       /* two screens, one over the other */
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { int c = 0; if (x > 3 && x < 28 && y != 15 && y != 16 && y > 1 && y < 30) c = x > 7 && x < 24 && ((y > 3 && y < 14) || (y > 17 && y < 28)) ? (y > 16 ? 3 : 2) : 1; icon[y * 16 + x / 2] |= x & 1 ? c : c << 4; }
}
static maple_device_t *card_with(const char *file, void **b, int *n) {
	maple_device_t *d, *first = NULL;
	for (int i = 0; (d = maple_enum_type(i, MAPLE_FUNC_MEMCARD)); i++) { if (!first) first = d; if (b && vmufs_read(d, file, b, n) >= 0 && *b) return d; }
	return first;
}
static void *card_load(const char *file, int *size) {
	void *b = NULL, *r = NULL; int n = 0; vmu_pkg_t p; card_with(file, &b, &n);
	if (b && !vmu_pkg_parse(b, n, &p) && (r = malloc(p.data_len + 1))) { memcpy(r, p.data, p.data_len); *size = p.data_len; }
	free(b); return r;
}
static int card_save(const char *file, const char *text, const void *data, int size) {      /* blocks that it takes, or -1 */
	static vmu_pkg_t p; void *old = NULL; u8 *b = NULL; int n = 0, r = -1; maple_device_t *d = card_with(file, &old, &n); free(old); if (!d) return -1;
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "Nintendo DS"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "NDSDC");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b); return r < 0 ? -1 : (n + 511) / 512;
}
static const char *file_of(void) { static char f[16]; u32 h[4]; rom_read(0, h, 16); u32 k = h[3]; u32 crc; rom_read(0x15C, &crc, 4); snprintf(f, sizeof f, "ND%08lX", (unsigned long)(k ^ crc ^ rom_size << 8)); return f; }
static void set_load(void) { int n = 0; void *p = card_load("NDS_SET", &n); if (p && n >= (int)sizeof set && !memcmp(p, "DSA1", 4)) memcpy(&set, p, sizeof set); free(p); set.layout %= LAYOUTS; set.buttons &= 1; set.smooth &= 1; set.stick &= 1; }
static void set_save(void) { card_save("NDS_SET", T("Settings", "Einstellungen"), &set, sizeof set); }
/* what the cartridge keeps; written on the side, two seconds after the last change */
extern u8 *save_data; extern int save_size, save_dirty; static u8 *keep_copy, *keep_packed; static int keep_n; static volatile int keep_busy;
static void keep_load(void) { int n; u8 *p = card_load(file_of(), &n); if (p && n > 4) { u32 size = R32(p); if (size >= 512 && size <= 1 << 20 && (save_data = malloc(size))) { if (unpack(p + 4, n - 4, save_data, size)) { free(save_data); save_data = NULL; } else { save_size = size; printf("NDS saved game: loaded\n"); } } } free(p); }
static void *keep_thread(void *a) {
	int n = pack(keep_copy, keep_n, keep_packed + 4, keep_n + 1024), r; R32(keep_packed) = keep_n; r = n ? card_save(file_of(), game[chosen].title, keep_packed, n + 4) : -1;
	if (r < 0) tell(T("No memory card with free space: not saved", "Keine Speicherkarte mit Platz: nicht gesichert")); else tell(T("Saved on the memory card, %d blocks", "Auf der Speicherkarte gesichert, %d Bl\xF6""cke"), r);
	free(keep_copy); free(keep_packed); keep_busy = 0; return NULL;
}
static void keep_frame(void) {
	static int quiet_; if (save_dirty) { save_dirty = 0; quiet_ = 120; return; } if (!quiet_ || --quiet_) return; if (keep_busy) { quiet_ = 20; return; }
	keep_n = save_size; if (!keep_n) return; keep_copy = malloc(keep_n); keep_packed = memalign(32, keep_n + 1056); if (!keep_copy || !keep_packed) { free(keep_copy); free(keep_packed); return; }
	memcpy(keep_copy, save_data, keep_n); keep_busy = 1; thd_create(1, keep_thread, NULL);
}

/* ---- controllers, a mouse if there is one. The stick moves the pen, and as long as it shows the right trigger presses it down */
static maple_device_t *pad_at(int port) { maple_device_t *d = maple_enum_dev(port, 0); return d && d->info.functions & MAPLE_FUNC_CONTROLLER ? d : NULL; }
static cont_state_t *state_of(int p) { maple_device_t *d = pad_at(p); return d ? maple_dev_status(d) : NULL; }
static u32 held(int port) {
#ifdef MENU                                         /* for tests: one key every half second, "d" down, "a" A, "b" B, "m" the menu, "." nothing */
	static u64 begin; if (!begin) begin = timer_ms_gettime64(); u32 t = timer_ms_gettime64() - begin;
	if (!port && t / 500 < sizeof MENU - 1 && t % 500 < 150) switch (MENU[t / 500]) { case 'd': return CONT_DPAD_DOWN; case 'a': return CONT_A; case 'b': return CONT_B; case 'm': return CONT_START | 3 << 16; }
#endif
	cont_state_t *c = state_of(port); if (!c) return 0; u32 b = c->buttons; if (c->ltrig > 90) b |= 1 << 16; if (c->rtrig > 90) b |= 1 << 17;
	if (c->joyx < -64) b |= CONT_DPAD_LEFT; if (c->joyx > 64) b |= CONT_DPAD_RIGHT; if (c->joyy < -64) b |= CONT_DPAD_UP; if (c->joyy > 64) b |= CONT_DPAD_DOWN; return b;
}
enum { K_A = 1, K_B = 2, K_SELECT = 4, K_START = 8, K_RIGHT = 16, K_LEFT = 32, K_UP = 64, K_DOWN = 128, K_R = 256, K_L = 512, K_X = 1024, K_Y = 2048 };
static float pen_x = 128, pen_y = 96; static int pen_shows; static u32 frames;
static int asked;                                   /* for the menu, the next layout */
static void pads(void) {
	u32 k = 0; int down = 0; asked = 0; static u32 was;
	for (int i = 0; i < 4; i++) {
		cont_state_t *c = state_of(i); if (!c) continue; u32 h = c->buttons; int l = c->ltrig > 60, r = c->rtrig > 60;
		if (l && r) { u32 n = h & ~was; if (h & CONT_START) asked |= 1; if (n & CONT_X) asked |= 2; was = h; continue; } was = h;
		if (set.buttons) { if (h & CONT_A) k |= K_B; if (h & CONT_B) k |= K_A; if (h & CONT_X) k |= K_Y; if (h & CONT_Y) k |= K_X; } else { if (h & CONT_A) k |= K_A; if (h & CONT_B) k |= K_B; if (h & CONT_X) k |= K_X; if (h & CONT_Y) k |= K_Y; }
		if (h & CONT_DPAD_UP) k |= K_UP; if (h & CONT_DPAD_DOWN) k |= K_DOWN; if (h & CONT_DPAD_LEFT) k |= K_LEFT; if (h & CONT_DPAD_RIGHT) k |= K_RIGHT;
		int x = c->joyx, y = c->joyy; if (abs(x) < 14) x = 0; if (abs(y) < 14) y = 0;
		if (set.stick) { if (x < -50) k |= K_LEFT; if (x > 50) k |= K_RIGHT; if (y < -50) k |= K_UP; if (y > 50) k |= K_DOWN; }
		else if (x || y) { pen_x += x * abs(x) * (1 / 3200.f); pen_y += y * abs(y) * (1 / 3200.f); pen_shows = 240; }
		if (h & CONT_START) k |= l ? K_SELECT : K_START; else if (l) k |= K_L; if (r) { if (pen_shows) down = 1, pen_shows = 240; else k |= K_R; }
	}
	maple_device_t *m = maple_enum_type(0, MAPLE_FUNC_MOUSE); mouse_state_t *s = m ? maple_dev_status(m) : NULL;
	if (s) { if (s->dx || s->dy || s->buttons) { pen_x += s->dx * .5f; pen_y += s->dy * .5f; pen_shows = 240; } if (s->buttons & MOUSE_LEFTBUTTON) down = 1; if (s->buttons & MOUSE_RIGHTBUTTON) k |= K_A; }
	if (pen_x < 0) pen_x = 0; if (pen_x > 255) pen_x = 255; if (pen_y < 0) pen_y = 0; if (pen_y > 191) pen_y = 191; if (pen_shows) pen_shows--; pad.keys = k; pad.touch = down; pad.x = pen_x; pad.y = pen_y;
}
static void show_pen(void) {
	if (!pen_shows || !place[1].on) return; float s = place[1].s < 1 ? 1 : place[1].s, x = place[1].x + (pen_x + .5f) * place[1].s, y = place[1].y + (pen_y + .5f) * place[1].s; u32 c = pad.touch ? 0xFFFF4040 : 0xFFFFFFFF;
	for (int i = 0; i < 2; i++) { float g = i ? 0 : 1, a = 2 * s, b = 6 * s; u32 q = i ? c : 0xC0000000; video_box(x - b - g, y - 1 - g, b - a + 2 * g, 2 + 2 * g, q); video_box(x + a - g, y - 1 - g, b - a + 2 * g, 2 + 2 * g, q); video_box(x - 1 - g, y - b - g, 2 + 2 * g, b - a + 2 * g, q); video_box(x - 1 - g, y + a - g, 2 + 2 * g, b - a + 2 * g, q); }
}
static void scripted(void) {                        /* like host.c: "60:start 90-120:a+up 130:t128/96" */
	for (const char *k = KEYS; *k; ) {
		char *e; int from = strtol(k, &e, 10), to = from + 6; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e;
		static const char *const key[] = { "a", "b", "select", "start", "right", "left", "up", "down", "r", "l", "x", "y" };
		while (*k && *k != ' ') { int m = strcspn(k, "+ "); if ((int)frame_no >= from && (int)frame_no < to) { if (*k == 't' && k[1] >= '0' && k[1] <= '9') { pad.touch = 1; pen_x = pad.x = strtol(k + 1, &e, 10); pen_y = pad.y = strtol(e + 1, &e, 10); } else for (int j = 0; j < 12; j++) if ((int)strlen(key[j]) == m && !memcmp(k, key[j], m)) pad.keys |= 1 << j; } k += m; if (*k == '+') k++; }
		while (*k == ' ') k++;
	}
}

/* ---- menus */
static u32 held_any(void) { return held(0) | held(1) | held(2) | held(3); }      /* each controller works in the menus */
static void wait_release(void) { while (held_any() & (CONT_START | CONT_A | CONT_B)) thd_sleep(10); }
static u32 again_key(void) { static u32 last; static int n; u32 b = held_any(), r = b & ~last; if (b == last && b & 0xF0) { if (++n > 20 && n % 4 == 0) r = b & 0xF0; } else n = 0; last = b; return r; }
static void choose(void) {
	if (games == 1) { chosen = 0; return; }
	for (again_key(); ; ) {
		int top = chosen - 6; if (top > games - 13) top = games - 13; if (top < 0) top = 0;
		video_text(60, 24, GOLD, "NINTENDO DS"); video_text(216, 24, GREY, games ? T("Choose a game", "Spiel ausw\xE4hlen") : T("There is no game on this disc", "Auf dieser Disc ist kein Spiel"));
		for (int i = 0; i < 13 && top + i < games; i++) { int y = 66 + i * 28; if (top + i == chosen) video_box(48, y - 2, 544, 28, 0xFF304878); video_text(60, y, top + i == chosen ? WHITE : GREY, game[top + i].title); }
		if (games) { char v[40]; sprintf(v, "%d / %d", chosen + 1, games); video_text(60, 440, GREY, v); video_text(300, 440, GREY, T("A or Start: play", "A oder Start: spielen")); }
		video_again(); u32 b = again_key(); if (!games) continue;
		if (b & CONT_DPAD_DOWN) chosen = (chosen + 1) % games; if (b & CONT_DPAD_UP) chosen = (chosen + games - 1) % games;
		if (b & CONT_DPAD_RIGHT) chosen = chosen + 13 < games ? chosen + 13 : games - 1; if (b & CONT_DPAD_LEFT) chosen = chosen > 13 ? chosen - 13 : 0;
		if (b & (CONT_A | CONT_START)) break;
	}
	wait_release();
}
static void menu(void) {
	enum { GO, LAYOUT, LOOK, BUTTONS, STICK, BACK, ITEMS }; int at = 0, change = 0, leave = 0;
	static const char *const what[LAYOUTS][2] = { { "One above the other", "\xDC""bereinander" }, { "Side by side", "Nebeneinander" }, { "Upper one large", "Oberer gro\xDF" }, { "Lower one large", "Unterer gro\xDF" }, { "Only the upper one", "Nur der obere" }, { "Only the lower one", "Nur der untere" } };
	sound_pause(1); wait_release(); again_key();
	while (!leave) {
		video_text(60, 34, GOLD, "NINTENDO DS"); video_text(216, 34, GREY, game[chosen].title);
		for (int i = 0, y = 90; i < ITEMS; i++, y += 36) {
			const char *n = "", *v = "";
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case LAYOUT: n = T("Screens", "Bildschirme"); v = what[set.layout][german]; break;
			case LOOK: n = T("Picture", "Bild"); v = set.smooth ? T("Smooth", "Weich") : T("Sharp dots", "Scharfe Punkte"); break;
			case BUTTONS: n = T("Buttons", "Tasten"); v = set.buttons ? T("As they lie on the DS", "Wie sie am DS liegen") : T("As they are called", "Wie sie hei\xDF""en"); break;
			case STICK: n = T("Stick", "Stick"); v = set.stick ? T("Cross", "Steuerkreuz") : T("Pen, right trigger presses", "Stift, rechts hinten dr\xFC""ckt"); break;
			case BACK: n = games > 1 ? T("Another game", "Anderes Spiel") : T("Start again", "Neu starten"); break;
			}
			if (i == at) video_box(48, y - 4, 544, 32, 0xFF304878); video_text(60, y, i == at ? WHITE : GREY, n); video_text(220, y, i == at ? GOLD : GREY, v);
		}
		video_text(60, 330, GREY, T("L + Start: Select", "L + Start: Select")); video_text(60, 358, GREY, T("L + R + Start: this menu", "L + R + Start: dieses Men\xFC")); video_text(60, 386, GREY, T("L + R + X: other screens", "L + R + X: andere Bildschirme"));
		show_note(); video_again(); u32 b = again_key(); int ok = b & (CONT_A | CONT_DPAD_LEFT | CONT_DPAD_RIGHT), d = b & CONT_DPAD_LEFT ? LAYOUTS - 1 : 1;
		if (b & CONT_DPAD_DOWN) at = (at + 1) % ITEMS; if (b & CONT_DPAD_UP) at = (at + ITEMS - 1) % ITEMS; if (b & (CONT_B | CONT_START)) leave = 1; if (!ok) continue;
		switch (at) {
		case GO: if (b & CONT_A) leave = 1; break; case LAYOUT: set.layout = (set.layout + d) % LAYOUTS; change = 1; break; case LOOK: set.smooth ^= 1; change = 1; break;
		case BUTTONS: set.buttons ^= 1; change = 1; break; case STICK: set.stick ^= 1; change = 1; break;
		case BACK: if (b & CONT_A) { while (keep_busy) thd_sleep(20); extern void again(void); again(); } break;
		}
	}
	if (change) set_save(); set_use(); wait_release(); sound_pause(0);
}
void again(void) { sq_windows = 0; mmu_shutdown_basic(); arch_reboot(); }    /* the console starts anew from the disc: nothing of the old game is left */

#ifdef PROFILE
#ifndef PROFILE_N
#define PROFILE_N 60
#endif
/* PROFILE=n: where the program is, 4000 times a second, the last PROFILE_N pictures before n; tests/profile.py puts names to it */
static u16 hits[0x10000]; static u32 hits_all, hits_jit; void jit_took(u32 pc), jit_took_start(void), jit_took_end(u32 all);
static void sample(irq_t c, irq_context_t *x, void *a) { timer_clear(TMU1); u32 pc = (x->pc & 0x1FFFFFFF) - 0x0C010000; hits_all++; if (jit_is_code(x->pc)) { hits_jit++; jit_took(x->pc); } else if (pc < 0x100000) hits[pc >> 4]++; }
static void profile(void) {
	if (frames == PROFILE - PROFILE_N) { jit_took_start(); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
	if (frames != PROFILE) return;
	timer_stop(TMU1); printf("PROF all %lu jit %lu\n", (unsigned long)hits_all, (unsigned long)hits_jit);
	for (int i = 0; i < 0x10000; i++) if (hits[i] * 2000 > hits_all) printf("PROF %08x %d\n", 0x8C010000 + i * 16, hits[i]);
	jit_took_end(hits_all);
	printf("PROF end\n");
}
#endif
#if defined STATS && !defined PROFILE
static void watch(irq_t c, irq_context_t *x, void *a) {      /* where it is when no picture has come for three seconds */
	static u32 last, same; timer_clear(TMU1); if (frames != last) { last = frames; same = 0; return; } if (++same % 30) return;
	dbgio_printf("NDS stuck at picture %lu: pc %08lx pr %08lx, arm9 %08lx arm7 %08lx left %ld %ld, jit %d\n", (unsigned long)frames, (unsigned long)x->pc, (unsigned long)x->pr, (unsigned long)arm9.r[15], (unsigned long)arm7.r[15], (long)arm9.left, (long)arm7.left, jit_is_code(x->pc));
}
#endif
/* Only KallistiOS asks for it, for terminals nobody opens here. The real one takes many KB, and the memory is short */
int sscanf(const char *s, const char *f, ...) { (void)s; (void)f; return 0; }

int main(void) {
	dbgio_dev_select("scif"); dbglog_set_level(DBG_DEAD);     /* a full texture memory is nothing to talk about, and talking takes time */
	flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN; user_lang = german ? 3 : 1;
	vid_set_mode(DM_640x480, PM_RGB565); make_icon();
	main_ram = memalign(1 << 20, MAIN_SIZE);        /* first of all, as it must begin at a whole megabyte */
	wram7 = memalign(64 << 10, 64 << 10); itcm = memalign(16 << 10, 96 << 10); wram = itcm + (32 << 10); dtcm = wram + (32 << 10);
	if (!main_ram || !wram7 || !itcm || video_init() || sound_init()) { printf("NDS no memory\n"); return 1; }
	set_load(); set_use(); look_for_games(); choose(); map();
	if (!jit_start()) fatal("no memory");
	if (game_open(chosen)) fatal(T("This game cannot be read", "Dieses Spiel ist nicht lesbar")); keep_load();
	if (nds_load()) fatal(T("This is no game for the Nintendo DS", "Das ist kein Spiel f\xFCr den Nintendo DS"));
#if defined STATS && !defined PROFILE
	irq_set_handler(EXC_TMU1_TUNI1, watch, NULL); timer_prime(TMU1, 10, 1); timer_start(TMU1);
#endif
	u64 due = timer_us_gettime64(), second = due, busy = 0; u32 of = 0; int left_out = 0; const s64 step = 16715;      /* 59.83 pictures a second */
	for (;;) {
		frames++; pads(); if (KEYS[0]) scripted(); if (asked & 1) { menu(); due = timer_us_gettime64(); continue; } if (asked & 2) { set.layout = (set.layout + 1) % LAYOUTS; set_use(); }
		/* behind: the machine goes on, pictures are left out, at most three one after another */
		u64 t = timer_us_gettime64(); if (t + 1500 < due) { thd_sleep((due - t) / 1000); t = timer_us_gettime64(); }
		s64 late = t - due; int pairs = gpu_captures();          /* two screens by turns: an even number is left out, so that both get theirs */
		video_skip = pairs ? (late > step && left_out < 4) || left_out & 1 : late > step && left_out < 3; left_out = video_skip ? left_out + 1 : 0; if (late > 150000) due = t - 150000; due += step;
		{ extern int gx_ahead; int gpu_captured(void); gx_ahead = gpu_captured() || late < 2 * step ? 0 : left_out < 4 ? 4 - left_out : 1; }       /* in so many pictures one is shown again */
		if (!video_skip) { show_note(); show_pen(); }
		nds_frame(); keep_frame(); busy += timer_us_gettime64() - t;
#ifdef PROFILE
		profile();
#endif
#ifdef STATS
		if (++of == 60) {
			static struct Stats was; static struct JitStats jwas; u64 n = timer_us_gettime64(); static u32 misses;
			printf("NDS %lu: %lu ms for 60, busy %lu, shown %lu, send %lu wait %lu, arm9 %lu arm7 %lu 2d %lu 3d %lu ms, %lu corners %lu tiles %lu polys %lu texs, io %lu slices %lu, blocks %lu + %lu (%lu KB) flushes %lu void %lu faults %lu in C %lu naps %lu steps %lu tlb %lu disc %lu, pc %08lx %08lx\n",
			       (unsigned long)frames, (unsigned long)(n - second) / 1000, (unsigned long)busy / 1000, (unsigned long)video_stats.shown, (unsigned long)video_stats.us_send / 1000, (unsigned long)video_stats.us_wait / 1000, (unsigned long)(stats.us9 - was.us9) / 1000, (unsigned long)(stats.us7 - was.us7) / 1000, (unsigned long)(stats.us2d - was.us2d) / 1000, (unsigned long)(stats.us3d - was.us3d) / 1000,
			       (unsigned long)video_stats.corners, (unsigned long)video_stats.tiles, (unsigned long)(stats.polys - was.polys), (unsigned long)(stats.texs - was.texs), (unsigned long)(stats.io - was.io), (unsigned long)(stats.slices - was.slices), (unsigned long)(jit_stats.blocks - jwas.blocks), (unsigned long)(jit_stats.again - jwas.again), (unsigned long)jit_stats.bytes >> 10, (unsigned long)jit_stats.flushes, (unsigned long)(jit_stats.voids - jwas.voids), (unsigned long)(jit_stats.faults - jwas.faults), (unsigned long)(jit_stats.interp - jwas.interp), (unsigned long)(stats.naps - was.naps), (unsigned long)(stats.steps - was.steps), (unsigned long)(tlb_misses - misses), (unsigned long)piece_loads, (unsigned long)arm9.r[15], (unsigned long)arm7.r[15]);
			was = stats; jwas = jit_stats; misses = tlb_misses; memset(&video_stats, 0, sizeof video_stats); second = timer_us_gettime64(); of = 0; busy = 0;
		}
#endif
	}
}
