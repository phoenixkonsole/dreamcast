/* Nintendon't on the Dreamcast: start, choice of the game, memory with the MMU, controllers, menu, memory cards.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/mmu.h>
#include <dc/sq.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <dc/flashrom.h>
#include <arch/timer.h>
#include <dirent.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "n64.h"
#include "rsp.h"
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
static void tell(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("N64 %s\n", note); }
static void show_note(void) { if (timer_ms_gettime64() >= note_until) return; int w = video_text_width(note); video_box(320 - w / 2 - 12, 436, w + 24, 32, 0xC0101828); video_text(320 - w / 2, 440, WHITE, note); }
void say(const char *f, ...) { va_list a; va_start(a, f); printf("N64 "); vprintf(f, a); printf("\n"); va_end(a); }
void fatal(const char *f, ...) {
	static char b[120]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); printf("N64 stop: %s\n", b);
	for (;;) { video_text(320 - video_text_width(b) / 2, 220, WHITE, b); video_again(); vid_waitvbl(); }
}

/* ---- the MMU puts the memory of the N64 where translated programs expect it, see jit.c */
extern u32 jit_fault_pc; int jit_is_code(u32 pc); extern u8 jit_fault_entry[]; int jit_start(void);
extern struct { u32 blocks, bytes, flushes, faults, wide, interp, again; } jit_stats;
void jit_flush_icache(void *at, u32 n) { icache_sync_range((uintptr_t)at & ~31u, n + 64); }
void *jit_code_space(u32 n) { return memalign(32, n); }
static void no_memory(irq_t code, irq_context_t *c, void *data) {
	if (!jit_is_code(c->pc)) {
		dbgio_printf("N64 crash %x at %08lx pr %08lx, program of the N64 at %08lx\n", (int)code, (unsigned long)c->pc, (unsigned long)c->pr, (unsigned long)cpu.pc);
		for (int i = 0; i < 16; i++) dbgio_printf(" r%d %08lx", i, (unsigned long)c->r[i]); dbgio_printf("\n");
		arch_exit();
	}
	jit_fault_pc = c->pc; c->pc = (u32)jit_fault_entry;
}
#ifdef PROBE
static volatile int missed; static void probe_miss(irq_t code, irq_context_t *c, void *d) { missed = code; c->pc += 2; }
static void probe(void) {
	irq_set_handler(EXC_DTLB_MISS_READ, probe_miss, NULL);
	RAM32(0) = 0x11111111; RAM32(0x100000) = 0x22222222; RAM32(0x200000) = 0x33333333; RAM32(0x300000) = 0x44444444;
	for (u32 a = 0x10000000; a < 0x50000000; a += a & 0xF00000 ? 0x100000 : 0x100000) if ((a & 0xFFFFFFF) < 0x900000) { missed = 0; u32 v = *(volatile u32 *)a; printf("N64 probe %08lx: %x %08lx\n", (unsigned long)a, missed, (unsigned long)v); }
	printf("N64 rdram %p, ptel %08lx\n", rdram, *(volatile unsigned long *)0xFF000004);
	for (int i = 0; i < 64; i++) printf("N64 utlb %d: %08lx %08lx\n", i, *(volatile unsigned long *)(0xF6000000 + i * 256), *(volatile unsigned long *)(0xF7000000 + i * 256));
	irq_set_handler(EXC_DTLB_MISS_READ, no_memory, NULL);
}
#endif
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
/* The entries of the TLB may only be changed by a program that is not in the cache itself */
static void __attribute__((noinline, aligned(32))) entry_off(volatile u32 *e) { *e = 0; asm volatile("nop; nop; nop; nop; nop; nop; nop; nop"); }
static void map_more(u32 a, u32 to) {
	a += 0x90000000;                                /* see J_SHIFT */
	if (to != ~0u) { mmu_page_map_static(a, ((u32)rdram & 0x1FFFFFFF) + to, PAGE_SIZE_1M, MMU_KERNEL_RDWR, true); return; }
	int irq = irq_disable();
	void (*off)(volatile u32 *) = (void (*)(volatile u32 *))(((u32)entry_off & 0x1FFFFFFF) | 0xA0000000);
	for (int i = 0; i < 64; i++) { volatile u32 *e = (volatile u32 *)(0xF6000000 + i * 256); if ((*e & 0xFFF00100) == (a | 0x100)) off(e); }
	irq_restore(irq);
}
int jit_map(void) {
	if (!rdram) rdram = memalign(1 << 20, rdram_size); if (!rdram) return 0;
	/* The emulator Flycast leaves the MMU out unless it finds this name of Windows CE at a certain place in the moment
	 * when the MMU is turned on. It is there for that moment only; for the console it means nothing. */
	static const u16 name[11] = { 'S', 'H', '-', '4', ' ', 'K', 'e', 'r', 'n', 'e', 'l' }; u16 *place = (u16 *)0x8C0110A8, was[11];
	int irq = irq_disable(); memcpy(was, place, sizeof was); memcpy(place, name, sizeof was);
	/* and it looks up missing pages in the tables of Windows CE: here are empty ones */
	static u32 none[512], groups[64]; for (int i = 0; i < 64; i++) groups[i] = (u32)none & 0x1FFFFFFF; *(volatile u32 *)0xFF000008 = (u32)groups & 0x1FFFFFFF;
	*(volatile u32 *)0xFF000010 = 4;                /* old entries of the TLB are void */
	mmu_init_basic();
	memcpy(place, was, sizeof was); irq_restore(irq);
	for (u32 i = 0; i < rdram_size; i += 1 << 20) for (int k = 0; k < 2; k++) mmu_page_map_static(0x10000000 + k * 0x20000000 + i, ((u32)rdram & 0x1FFFFFFF) + i, PAGE_SIZE_1M, MMU_KERNEL_RDWR, true);
	mmu_page_map_static(0xE0200000, 0x10000000, PAGE_SIZE_1M, MMU_KERNEL_RDWR, false); for (u32 i = 0; i < 2; i++) mmu_page_map_static(0xE0400000 + (i << 20), 0x00800000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	for (u32 i = 0; i < 8; i++) mmu_page_map_static(0xE0800000 + (i << 20), 0x04000000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	sq_windows = 1; mem_map = map_more;
	static const irq_t code[] = { EXC_DTLB_MISS_READ, EXC_DTLB_MISS_WRITE, EXC_DATA_ADDRESS_READ, EXC_DATA_ADDRESS_WRITE, EXC_DTLB_PV_READ, EXC_DTLB_PV_WRITE };
	for (int i = 0; i < 6; i++) irq_set_handler(code[i], no_memory, NULL);
	return 1;
}

/* ---- games on the disc: NAME.N64 with the words in the order of this machine, and their titles in GAMES.LST */
#define GAMES 200
static struct Game { char file[24], title[48]; } *game; static int games, chosen;
static void look_for_games(void) {
	game = calloc(GAMES, sizeof *game); DIR *d = opendir("/cd"); struct dirent *e;
	while (d && games < GAMES && (e = readdir(d))) {
		const char *p = strrchr(e->d_name, '.'); if (!p || strcasecmp(p, ".n64") || strlen(e->d_name) > 23) continue;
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
static file_t rom_file = -1; static u8 *rom_mem; static u32 rom_mem_size;
static u32 pages, *page_no, *page_used, page_clock, page_loads;
static const u32 *page_get(u32 at) {
	static u32 last = ~0u; static const u32 *last_at; u32 n = at / ROM_PAGE; if (n == last) return last_at;
	static u16 place[256]; u32 old = place[n & 255]; if (page_no[old] == n) goto have; old = 0;      /* where it was */ for (u32 i = 0; i < pages; i++) { if (page_no[i] == n) { old = i; goto have; } if (page_used[i] < page_used[old]) old = i; }
	fs_seek(rom_file, n * ROM_PAGE, SEEK_SET); { int r = fs_read(rom_file, rom_mem + old * ROM_PAGE, ROM_PAGE); if (r < (int)ROM_PAGE) memset(rom_mem + old * ROM_PAGE + (r < 0 ? 0 : r), 0, ROM_PAGE - (r < 0 ? 0 : r)); }
	page_no[old] = n; page_loads++;
have:
	place[n & 255] = old; page_used[old] = ++page_clock; last = n; return last_at = (u32 *)(rom_mem + old * ROM_PAGE);
}
static int game_load(int g) {                       /* the game is in memory as a whole, or in pieces */
	char path[40]; snprintf(path, sizeof path, "/cd/%s", game[g].file); rom_file = fs_open(path, O_RDONLY); if (rom_file < 0) return -1;
	u32 size = fs_total(rom_file); if (size < 4096) return -1;
	static u32 h[1024] __attribute__((aligned(32))); if (fs_read(rom_file, h, 4096) != 4096) return -1;
	for (int i = 0; i < 1024; i++) h[i] = __builtin_bswap32(h[i]);
	rom.size = size; if (rom_open((u8 *)h)) return -1;
	/* 800 KB stay in one piece: 512 of them for what is translated for the signal processor, if there is something (rspjit.c; without them it is
	 * interpreted), and the pictures that textures are made of. volatile: the compiler leaves out a malloc() that is only freed again */
	for (u32 want = (size + 31) & ~31u; ; want = want > 11 << 19 ? 11 << 19 : want - (256 << 10)) {
		void *volatile spare = malloc(800 << 10); rom_mem = spare ? memalign(32, want) : NULL; free(spare);
		if (rom_mem) { rom_mem_size = want; break; } if (want < 1 << 20) return -1;
	}
	if (rom_mem_size >= size) {
		fs_seek(rom_file, 0, SEEK_SET);
		for (u32 at = 0; at < size; ) {
			u32 k = size - at < 128 << 10 ? size - at : 128 << 10; if (fs_read(rom_file, rom_mem + at, k) != (int)k) return -1; at += k;
			video_text(152, 200, WHITE, game[g].title); video_box(152, 240, 336, 12, 0xFF283858); video_box(152, 240, 336.f * at / size, 12, GOLD); video_again();
		}
		rom_whole = (u32 *)rom_mem; fs_close(rom_file); rom_file = -1;
	} else {
		pages = rom_mem_size / ROM_PAGE; page_no = malloc(pages * 4); page_used = calloc(pages, 4); memset(page_no, 0xFF, pages * 4); rom_page = page_get;
	}
	printf("N64 %s: %lu KB, %lu in memory\n", game[g].title, (unsigned long)size >> 10, (unsigned long)rom_mem_size >> 10);
	return 0;
}

/* ---- settings */
static struct { char id[4]; u8 smooth, cross, layout, full; } set = { "N6A1", 1, 0, 0, 1 };

/* ---- memory cards */
static u8 icon[512]; static const u16 icon_pal[4] = { 0x0000, 0xF2A3, 0xFD33, 0xF25D };
static void make_icon(void) {                       /* an N of three beams */
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
		int c = 0; if (y > 3 && y < 28) { if (x > 4 && x < 11) c = 1; else if (x > 20 && x < 27) c = 3; else if (x > 10 && x < 21 && abs(y - 6 - (x - 10) * 2) < 6) c = 2; }
		icon[y * 16 + x / 2] |= x & 1 ? c : c << 4;
	}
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
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "Nintendon't"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "NINTENDONT");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b); return r < 0 ? -1 : (n + 511) / 512;
}
static const char *file_of(const char *kind) { static char f[16]; snprintf(f, sizeof f, "%s%08lX", kind, (unsigned long)(rom.crc[0] ^ rom.crc[1])); return f; }   /* 10 characters */
static void set_load(void) { int n = 0; void *p = card_load("NINTENDONT", &n); if (p && n >= (int)sizeof set && !memcmp(p, "N6A1", 4)) memcpy(&set, p, sizeof set); free(p); set.layout %= 3; set.cross &= 1; }
static void set_save(void) { card_save("NINTENDONT", T("Settings", "Einstellungen"), &set, sizeof set); }
/* what the cartridge and the memory pak keep; written on the side, two seconds after the last change */
static u8 *keep_copy, *keep_packed; static int keep_n; static char keep_file[16]; static volatile int keep_busy;
static void keep_load(void) {
	int n; u8 *p = card_load(file_of("NS"), &n); if (p && save_size() && !unpack(p, n, save_data, save_size())) printf("N64 saved game: loaded\n"); free(p);
	p = card_load(file_of("NP"), &n); if (p && !unpack(p, n, pak_data, sizeof pak_data)) printf("N64 memory pak: loaded\n"); free(p);
}
static void *keep_thread(void *a) {
	int n = pack(keep_copy, keep_n, keep_packed, keep_n + 1024), r = n ? card_save(keep_file, game[chosen].title, keep_packed, n) : -1;
	if (r < 0) tell(T("No memory card with free space: not saved", "Keine Speicherkarte mit Platz: nicht gesichert")); else tell(T("Saved on the memory card, %d blocks", "Auf der Speicherkarte gesichert, %d Bl\xF6""cke"), r);
	free(keep_copy); free(keep_packed); keep_busy = 0; return NULL;
}
static void keep_frame(void) {
	static int quiet[2]; int *dirty[2] = { &save_dirty, &pak_dirty };
	for (int i = 0; i < 2; i++) {
		if (*dirty[i]) { *dirty[i] = 0; quiet[i] = 120; continue; } if (!quiet[i] || --quiet[i]) continue;
		if (keep_busy) { quiet[i] = 20; continue; }
		keep_n = i ? (int)sizeof pak_data : save_size(); if (!keep_n) continue;
		keep_copy = malloc(keep_n); keep_packed = malloc(keep_n + 1024); if (!keep_copy || !keep_packed) { free(keep_copy); free(keep_packed); continue; }
		memcpy(keep_copy, i ? pak_data : save_data, keep_n); strcpy(keep_file, file_of(i ? "NP" : "NS")); keep_busy = 1; thd_create(1, keep_thread, NULL);
	}
}

/* ---- controllers. N64: A 8000 B 4000 Z 2000 Start 1000, cross 800 400 200 100, L 20 R 10, C 8 4 2 1 (up, down, left, right) */
static maple_device_t *pad_at(int port) { maple_device_t *d = maple_enum_dev(port, 0); return d && d->info.functions & MAPLE_FUNC_CONTROLLER ? d : NULL; }
/* with nothing at A the first one that is there plays in its place */
static cont_state_t *state_of(int player) {
	maple_device_t *d = pad_at(player); int first = 0; if (!pad_at(0)) { while (first < 4 && !pad_at(first)) first++; if (!player) d = first < 4 ? pad_at(first) : NULL; else if (player == first) d = NULL; }
	return d ? maple_dev_status(d) : NULL;
}
static u32 held(int port) {
#ifdef MENU                                         /* for tests: one key every half second, "d" down, "a" A, "b" B, "m" the menu, "." nothing */
	static u64 begin; if (!begin) begin = timer_ms_gettime64(); u32 t = timer_ms_gettime64() - begin;
	if (!port && t / 500 < sizeof MENU - 1 && t % 500 < 150) switch (MENU[t / 500]) { case 'd': return CONT_DPAD_DOWN; case 'a': return CONT_A; case 'b': return CONT_B; case 'm': return CONT_START | 3 << 16; }
#endif
	cont_state_t *c = state_of(port); if (!c) return 0; u32 b = c->buttons; if (c->ltrig > 90) b |= 1 << 16; if (c->rtrig > 90) b |= 1 << 17;
	if (c->joyx < -64) b |= CONT_DPAD_LEFT; if (c->joyx > 64) b |= CONT_DPAD_RIGHT; if (c->joyy < -64) b |= CONT_DPAD_UP; if (c->joyy > 64) b |= CONT_DPAD_DOWN; return b;
}
static const u16 layouts[3][6] = {                  /* A B X Y L R of the Dreamcast */
	{ 0x8000, 4, 0x4000, 2, 0x2000, 0x10 },         /* A and X are A and B, as they lie on the N64; B and Y are C down and left */
	{ 0x8000, 0x4000, 2, 8, 0x2000, 0x10 },         /* A and B are A and B */
	{ 0x8000, 0x4000, 0x2000, 1, 0x20, 0x10 },      /* both shoulders, Z on X */
};
static void pads(void) {
	for (int i = 0; i < 4; i++) {
		cont_state_t *c = state_of(i); pad[i].there = c != NULL; if (!c) { pad[i].buttons = 0; pad[i].x = pad[i].y = 0; continue; }
		const u16 *k = layouts[set.layout]; u16 b = 0; u32 h = c->buttons;
		if (h & CONT_A) b |= k[0]; if (h & CONT_B) b |= k[1]; if (h & CONT_X) b |= k[2]; if (h & CONT_Y) b |= k[3]; if (c->ltrig > 60) b |= k[4]; if (c->rtrig > 60) b |= k[5]; if (h & CONT_START) b |= 0x1000;
		int s = set.cross ? 0 : 8; if (h & CONT_DPAD_UP) b |= 8 << s; if (h & CONT_DPAD_DOWN) b |= 4 << s; if (h & CONT_DPAD_LEFT) b |= 2 << s; if (h & CONT_DPAD_RIGHT) b |= 1 << s;
		/* the stick of the N64 reaches about 80, and nothing around the middle */
		int x = c->joyx, y = -c->joyy; x = abs(x) < 10 ? 0 : x * 85 / 128; y = abs(y) < 10 ? 0 : y * 85 / 128;
		pad[i].buttons = b; pad[i].x = x; pad[i].y = y;
	}
}
static u32 frames;
static void scripted(void) {                        /* like host.c: "60:start 90-120:a+up" */
	for (const char *k = KEYS; *k; ) {
		char *e; int from = strtol(k, &e, 10), to = from + 6; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e;
		static const struct { const char *n; int b, x, y; } key[] = { { "start", 0x1000 }, { "a", 0x8000 }, { "b", 0x4000 }, { "z", 0x2000 }, { "up", 0x800 }, { "down", 0x400 }, { "left", 0x200 }, { "right", 0x100 }, { "l", 0x20 }, { "r", 0x10 }, { "cu", 8 }, { "cd", 4 }, { "cl", 2 }, { "cr", 1 }, { "sl", 0, -80, 0 }, { "sr", 0, 80, 0 }, { "su", 0, 0, 80 }, { "sd", 0, 0, -80 } };
		while (*k && *k != ' ') { int m = strcspn(k, "+ "); if ((int)frames >= from && (int)frames < to) for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if ((int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) { pad[0].buttons |= key[j].b; pad[0].x += key[j].x; pad[0].y += key[j].y; } k += m; if (*k == '+') k++; }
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
		video_text(60, 24, GOLD, "NINTENDON'T"); video_text(216, 24, GREY, games ? T("Choose a game", "Spiel ausw\xE4hlen") : T("There is no game on this disc", "Auf dieser Disc ist kein Spiel"));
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
	enum { GO, LAYOUT, CROSS, LOOK, PAK, BACK, ITEMS }; int at = 0, change = 0, leave = 0;
	static const char *const what[3][2] = { { "A X: A B   B Y: C down left", "A X: A B   B Y: C unten links" }, { "A B: A B   X Y: C left up", "A B: A B   X Y: C links oben" }, { "A B X: A B Z   L R: L R", "A B X: A B Z   L R: L R" } };
	sound_pause(1); wait_release(); again_key();
	while (!leave) {
		video_text(60, 34, GOLD, "NINTENDON'T"); video_text(216, 34, GREY, game[chosen].title);
		for (int i = 0, y = 90; i < ITEMS; i++, y += 36) {
			const char *n = "", *v = "";
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case LAYOUT: n = T("Buttons", "Tasten"); v = what[set.layout][german]; break;
			case CROSS: n = T("Cross", "Steuerkreuz"); v = set.cross ? T("C buttons", "C-Tasten") : T("Cross", "Steuerkreuz"); break;
			case LOOK: n = T("Textures", "Texturen"); v = set.smooth ? T("As on the N64", "Wie am N64") : T("Sharp dots", "Scharfe Punkte"); break;
			case PAK: n = T("Controller pak", "Controller-Pak"); v = pak_kind[0] == PAK_MEMORY ? T("Memory", "Speicher") : T("Nothing", "Nichts"); break;
			case BACK: n = games > 1 ? T("Another game", "Anderes Spiel") : T("Start again", "Neu starten"); break;
			}
			if (i == at) video_box(48, y - 4, 544, 32, 0xFF304878); video_text(60, y, i == at ? WHITE : GREY, n); video_text(250, y, i == at ? GOLD : GREY, v);
		}
		show_note(); video_again(); u32 b = again_key(); int ok = b & (CONT_A | CONT_DPAD_LEFT | CONT_DPAD_RIGHT), d = b & CONT_DPAD_LEFT ? 2 : 1;
		if (b & CONT_DPAD_DOWN) at = (at + 1) % ITEMS; if (b & CONT_DPAD_UP) at = (at + ITEMS - 1) % ITEMS; if (b & (CONT_B | CONT_START)) leave = 1; if (!ok) continue;
		switch (at) {
		case GO: if (b & CONT_A) leave = 1; break; case LAYOUT: set.layout = (set.layout + d) % 3; change = 1; break; case CROSS: set.cross ^= 1; change = 1; break;
		case LOOK: set.smooth ^= 1; change = 1; break; case PAK: pak_kind[0] = pak_kind[0] == PAK_MEMORY ? PAK_NONE : PAK_MEMORY; break;
		case BACK: if (b & CONT_A) { while (keep_busy) thd_sleep(20); extern void again(void); again(); } break;
		}
	}
	if (change) set_save(); video_smooth = set.smooth; wait_release(); sound_pause(0);
}
void again(void) { sq_windows = 0; mmu_shutdown_basic(); arch_reboot(); }    /* the console starts anew from the disc: nothing of the old game is left */

#ifdef PROFILE
#ifndef PROFILE_N
#define PROFILE_N 60
#endif
/* PROFILE=n: where the program is, 4000 times a second, the last PROFILE_N pictures before n; tests/profile.py puts names to it */
static u16 *hits, *rhits; static u32 hits_all, hits_jit, hits_rsp, rsp_at; u32 rsp_jit_from(void); int rsp_jit_block(u32 a); static u16 jhits[10000]; int jit_block_at(u32 pc); u32 jit_block(int i, int *n);
static struct { u32 pr; int n; } callers[64];         /* of memcpy, memset and the like */
static void caller(u32 pr) { for (int i = 0; i < 64; i++) if (callers[i].pr == pr || !callers[i].n) { callers[i].pr = pr; callers[i].n++; return; } }
static void sample(irq_t c, irq_context_t *x, void *a) { timer_clear(TMU1); { u32 p = x->pc; if ((p >= (u32)memcpy && p < (u32)memcpy + 512) || (p >= (u32)memset && p < (u32)memset + 256)) caller(x->pr); } u32 pc = (x->pc & 0x1FFFFFFF) - 0x0C010000; hits_all++; if (pc < 0x100000) hits[pc >> 4]++; else if (rsp_at && (x->pc & 0x1FFFFFFF) - rsp_at < 0x40000) { hits_rsp++; rhits[((x->pc & 0x1FFFFFFF) - rsp_at) >> 4]++; } else if (jit_is_code(x->pc)) { hits_jit++; jhits[jit_block_at(x->pc)]++; } }
static void profile(void) {
	if (frames == PROFILE - PROFILE_N) { hits = calloc(0x10000, 2); rhits = calloc(0x4000, 2); rsp_at = rsp_jit_from(); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
	if (frames != PROFILE) return;
	timer_stop(TMU1); printf("PROF all %lu jit %lu\n", (unsigned long)hits_all, (unsigned long)hits_jit); printf("PROF rsp %lu\n", (unsigned long)hits_rsp);
	{ static u16 at[1024]; for (int i = 0; i < 0x4000; i++) if (rhits[i]) { int b = rsp_jit_block(rsp_at + i * 16 + 15); if (b >= 0) at[b >> 2] += rhits[i]; }
	for (int i = 0; i < 1024; i++) if (at[i] * 300 > hits_all) printf("PROF rspblock %03x %d %08lx\n", i * 4, at[i], (unsigned long)spmem[1024 + i]); }
	for (int i = 0; i < 0x10000; i++) if (hits[i] * 8000 > hits_all) printf("PROF %08x %d\n", 0x8C010000 + i * 16, hits[i]);
	for (int k = 0; k < 14; k++) { int m = 0, n; for (int i = 0; i < 10000; i++) if (jhits[i] > jhits[m]) m = i; if (!jhits[m]) break; u32 a = jit_block(m, &n); printf("PROF block %08lx %d words %d:", (unsigned long)a, jhits[m], n); for (int i = 0; i < 24; i++) printf(" %08lx", (unsigned long)RAM32((mem_code(a) & 0x7FFFFC) + i * 4)); printf("\n"); jhits[m] = 0; }
	for (int i = 0; i < 64; i++) if (callers[i].n > 8) printf("CALLER %08lx %d\n", (unsigned long)callers[i].pr, callers[i].n);
	printf("PROF end\n");
}
#endif
#if defined STATS && !defined PROFILE
static void watch(irq_t c, irq_context_t *x, void *a) {      /* where it is when no picture has come for three seconds */
	static u32 last, same; timer_clear(TMU1); if (frames != last) { last = frames; same = 0; return; } if (++same % 30) return;
	dbgio_printf("N64 stuck at picture %lu: pc %08lx pr %08lx, program at %08lx left %ld, jit %d\n", (unsigned long)frames, (unsigned long)x->pc, (unsigned long)x->pr, (unsigned long)cpu.pc, (long)cpu.left, jit_is_code(x->pc));
	for (int i = 0; i < 16; i++) dbgio_printf(" r%d %08lx", i, (unsigned long)x->r[i]); dbgio_printf("\n");
}
#endif
void viewer_text(const char *s, int n) { printf("%.*s", n, s); }

#ifndef PACE
#define PACE 12
#endif
/* Only KallistiOS asks for it, for terminals nobody opens here, and the C library for the second, for a time zone nobody has set.
 * The real ones take many KB, and the memory is short */
int sscanf(const char *s, const char *f, ...) { (void)s; (void)f; return 0; }
int siscanf(const char *s, const char *f, ...) { (void)s; (void)f; return 0; }

int main(void) {
	dbgio_dev_select("scif"); dbglog_set_level(DBG_DEAD);     /* a full texture memory is nothing to talk about, and talking takes time */
	flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
	vid_set_mode(DM_640x480, PM_RGB565); make_icon();
	rdram = memalign(1 << 20, rdram_size);          /* first of all, as it must begin at a whole megabyte */
	if (!rdram || video_init() || sound_init()) { printf("N64 no memory\n"); return 1; }
	memset(rdram, 0, rdram_size); set_load(); video_smooth = set.smooth;
	look_for_games(); choose();
#ifndef INTERPRETER
	if (!jit_start()) fatal("no memory");
#endif
#ifdef PROBE
	probe();
#endif
	pad[0].there = 1; pak_format(); rsp_init();
	pak_kind[0] = PAK_MEMORY;                       /* the other three have none: there is one memory only */
	if (game_load(chosen)) fatal(T("This game cannot be loaded", "Dieses Spiel ist nicht lesbar"));
	keep_load(); n64_boot();
	printf("N64 memory: %u KB left\n", (unsigned)(mallinfo().fordblks + 0x8D000000 - (u32)sbrk(0) - 65536) >> 10);
#if defined STATS && !defined PROFILE
	irq_set_handler(EXC_TMU1_TUNI1, watch, NULL); timer_prime(TMU1, 10, 1); timer_start(TMU1);
#endif
	u64 due = timer_us_gettime64(), second = due; u32 of = 0; u64 busy = 0;
	for (;;) {
		frames++; int asked = 0; for (int i = 0; i < 4; i++) { u32 b = held(i); asked |= b >> 16 == 3 && b & CONT_START; }
		if (asked) { menu(); due = timer_us_gettime64(); continue; }
		sound_watch(); pads(); if (KEYS[0]) scripted();
		/* behind: the machine goes on, pictures are left out (rdp.c: at most two one after another) */
		u64 now = timer_us_gettime64(), step = rom.pal ? 20000 : 16683; if (now + 1500 < due) { thd_sleep((due - now) / 1000); now = timer_us_gettime64(); }
		s64 late = now - due; video_skip = late > (s64)step; if (late > 150000) due = now - 150000; due += step;
		if (!video_skip) show_note();
		/* Late all the time: a program that never waits. With a slower processor of the N64 it does less for each picture, but
		 * time and sound go on at their speed. The real one often needs more than 2 cycles, too. But many programs go one
		 * step further with each picture they make: when these get fewer the whole game is in slow motion, and nothing is
		 * won. So the brake is let go again when it costs pictures. Is the game far too slow anyway, the pictures made in real
		 * time count: some lose nearly all of them to a slow processor. Then less brake is tried now and then, too, and the old
		 * one once more after it: otherwise a new scene looks like a success. It has to win more than it costs in speed */
		{ static int lates, calm, enough = 240, old = -1, old_made, old_rate, old_slow, blamed, near, tried = -1, tried_rate, tried_took, slows, wait = 240; static u32 since, less, made, hold, down, again = 600, quiet = 240, ease, eased = 600; static int top_made, top_rate; static s64 behind; static u64 began;
		  if (late > (s64)step) { lates++; calm = 0; } else calm++;
		  if (frames - since >= 120) {              /* it does not when it catches up already */
			int m = (int)(stats.shown - made), took = (int)(now - began) / 1000 + 1, rate = m * 100000 / took, slow = (now - began) * 85 > (u64)(frames - since) * step * 100;
			slows = slow ? slows + 1 : 0; near = lates > 12 ? near + 1 : 0;       /* only just too slow, for 6 seconds: some pictures are lost all the time */
			/* the most of the last time: the number goes up and down by itself, and a brake that costs a little each time
			 * must not be put on step by step. Far fewer without another brake is another scene */
			/* a brake was let go because there were fewer pictures. Are there as few without it? Then it was another scene */
			if (blamed && old < 0 && tried < 0) { if (m && (old_slow ? rate * 100 < old_rate * 93 : m * 100 < old_made * 93)) { hold = frames; if (old_slow) wait = 240; else quiet = 240; } blamed = 0; }
			if (old < 0 && tried < 0) {
				top_made -= top_made >> 5; if (m > top_made || m * 100 < top_made * 55) top_made = m;
				top_rate -= top_rate >> 5; if (rate > top_rate || rate * 100 < top_rate * 55) top_rate = rate; }
			if (tried >= 0) {                        /* the old brake once more */
				int lost = tried_took > took ? (int)((s64)(tried_took - took) * 50 / took) : 0;
				if (m && (s64)tried_rate * 100 > (s64)rate * (107 + lost)) { cpu_pace(tried); eased = 600; ease = frames + 600; hold = frames + 240; } else { if (eased < 9600) eased *= 2; ease = frames + eased; }
				tried = -1; }
			else if (old > pace) {                   /* less brake was tried: does it make more pictures? */
				if (m && rate * 100 > old_rate * 107) { tried = pace; tried_rate = rate; tried_took = took; } else { if (eased < 9600) eased *= 2; ease = frames + eased; }
				cpu_pace(old); old = -1; }
			else if (old >= 0) { if (old_slow ? rate * 100 < old_rate * 93 : m * 100 < old_made * 93) { cpu_pace(old); blamed = 1; hold = frames + (old_slow ? wait : quiet); if (old_slow) wait = wait < 3840 ? wait * 2 : wait; else if (quiet < 14400) quiet *= 4; } old = -1; }
			else if (slows > 2 && pace && frames >= ease && m) { old = pace; old_rate = rate; cpu_pace(pace > 4 ? pace / 2 : 0); }
			else if ((lates > 100 || (near > 2 && pace < 2)) && pace < PACE && late > behind - 6000 && frames >= hold) {
				old = pace; old_made = top_made; old_rate = top_rate; old_slow = slow; cpu_pace(pace + 2 > PACE ? PACE : pace + 2); if (frames - less < 600) { enough = 1200; again = 2400; } down = frames + again; if (ease < frames + 360) ease = frames + 360; }
			else if (pace > 6 && !slow && frames >= down) { cpu_pace(pace - 2); less = frames; down = frames + again; }
			behind = late; lates = 0; since = frames; made = stats.shown; began = now; }
		  if (calm > enough && pace > (PACE < 4 ? PACE : 4)) { cpu_pace(pace - 1); calm = 0; less = frames; } }
		/* late half of the time: the voices of the sound with every second sample (alistf.c), until it is on time for 10 seconds */
		{ extern int sound_half; static int lates, calm; static u32 since; if (late > (s64)step) { lates++; calm = 0; } else calm++; if (frames - since >= 60) { if (lates > 30) sound_half = 1; lates = 0; since = frames; } if (calm > 600) sound_half = 0; }
		n64_frame(); keep_frame(); busy += timer_us_gettime64() - now;
#ifdef PROFILE
		profile();
#endif
#ifdef STATS
		if (++of == 60) {
			static struct Stats was; static __typeof__(jit_stats) jwas; u64 t = timer_us_gettime64();
			if (STATS + 0 == 2) printf("N64 %lu: %lu ms for 60, shown %lu\n", (unsigned long)frames, (unsigned long)(t - second) / 1000, (unsigned long)video_stats.shown); else      /* a long line costs 20 ms */
			printf("N64 %lu: %lu ms for 60, busy %lu, shown %lu, send %lu wait %lu ms, %lu corners %lu K texels, tasks %lu, rsp %lu K, tris %lu rects %lu tex %lu again %lu, blocks %lu + %lu (%lu KB) flushes %lu faults %lu interpreted %lu wide %lu, sound late %lu early %lu lead %d, disc %lu, pace %d, made %lu, pc %08lx\n",
			       (unsigned long)frames, (unsigned long)(t - second) / 1000, (unsigned long)busy / 1000, (unsigned long)video_stats.shown, (unsigned long)video_stats.us_send / 1000, (unsigned long)video_stats.us_wait / 1000, (unsigned long)video_stats.corners, (unsigned long)video_stats.texels >> 10,
			       (unsigned long)(stats.tasks - was.tasks), (unsigned long)(stats.rsp_ops - was.rsp_ops) / 1000, (unsigned long)(stats.tris - was.tris), (unsigned long)(stats.rects - was.rects), (unsigned long)(stats.tex - was.tex), (unsigned long)(stats.again - was.again),
			       (unsigned long)(jit_stats.blocks - jwas.blocks), (unsigned long)(jit_stats.again - jwas.again), (unsigned long)jit_stats.bytes >> 10, (unsigned long)jit_stats.flushes, (unsigned long)(jit_stats.faults - jwas.faults), (unsigned long)(jit_stats.interp - jwas.interp), (unsigned long)(jit_stats.wide - jwas.wide),
			       (unsigned long)sound_stats.late, (unsigned long)sound_stats.early, sound_stats.lead, (unsigned long)page_loads, pace, (unsigned long)(stats.shown - was.shown), (unsigned long)cpu.pc);
			was = stats; jwas = jit_stats; memset(&video_stats, 0, sizeof video_stats); second = t; of = 0; busy = 0;
		}
#endif
	}
}
