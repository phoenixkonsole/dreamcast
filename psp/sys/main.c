/* The PSP on the Dreamcast: start, choice of the game, memory with the MMU, files, controller, menu, memory cards.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/mmu.h>
#include <dc/sq.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <dc/flashrom.h>
#include <arch/timer.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "psp.h"
#include "file.h"
#include "draw.h"
#include "dc.h"
#include "../../saturn/sys/pack.h"
#ifndef KEYS
#define KEYS ""
#endif
KOS_INIT_FLAGS(INIT_DEFAULT);

static int german, language = 1;
#define T(en, de) (german ? de : en)
#define WHITE 0xFFFFFFFF
#define GREY  0xFFA0A8B8
#define GOLD  0xFF60C0FF
extern char dialog_text[]; void pad_latch(void), sound_reset(void); int ask_exit(void), jit_start(void), jit_is_code(u32 pc);
struct Pad pad = { 0, 128, 128 };

/* ---- messages */
static char note[80]; static u64 note_until;
static void tell(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("PSP %s\n", note); }
static void show_note(void) { if (timer_ms_gettime64() >= note_until) return; int w = video_text_width(note); video_box(320 - w / 2 - 12, 436, w + 24, 32, 0xC0101828); video_text(320 - w / 2, 440, WHITE, note); }
void say(const char *f, ...) {
#ifdef STATS
	va_list a; va_start(a, f); printf("PSP "); vprintf(f, a); printf("\n"); va_end(a);
#endif
}
static void lines(const char *s, int y, u32 colour) {       /* in the middle, at most 48 letters in a line */
	while (*s) { int n = strcspn(s, "\n"); if (n > 48) { n = 48; while (n > 20 && s[n] != ' ') n--; if (n == 20) n = 48; } char b[52]; snprintf(b, sizeof b, "%.*s", n, s); video_text(320 - n * 6, y, colour, b); y += 26; s += n; while (*s == ' ') s++; if (*s == '\n') s++; }
}
static int in_menu; static void leave(void); static u32 held_any(void);
void fatal(const char *f, ...) {
	static char b[200]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); printf("PSP stop: %s\n", b); in_menu = 1; sound_pause(1); while (held_any()) thd_sleep(10);
	for (int n = 0; ; n++) { lines(b, 190, WHITE); video_text(320 - 12 * 6, 400, GREY, T("Start: back", "Start: zur\xFC""ck")); video_again(); if (n > 30 && held_any() & CONT_START) leave(); }
}
void over_picture(void) { if (in_menu) return; if (dialog_text[0]) { video_box(40, 130, 560, 220, 0xD0101828); lines(dialog_text, 150, WHITE); } show_note(); }

/* ---- time */
u64 now_us(void) { return timer_us_gettime64(); }
void plat_date(u32 *s) { *s = rtc_unix_secs(); }
int plat_language(void) { return language; }

/* ---- the MMU puts the memory of the PSP at its own addresses. The PSP has 26 MB of it and the Dreamcast 16 in all: a megabyte gets its
 * place when the program touches it for the first time, and most programs never touch all of them */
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
static u8 *frame[256]; static int frames, frames_free;
static const char *volatile stopped; static u32 stopped_at;
static int page_of(u32 a) { u32 b = a & 0x3FFFFFFF; return a < 0x80000000 && (b - RAM_BASE < RAM_SIZE || b - VRAM_BASE < VRAM_SIZE || b - PAD_BASE < 0x4000) ? (int)(b >> 16) : -1; }
int plat_touched(u32 at) { int p = page_of(at); return p < 0 || tlb_table[p]; }
/* The entries of the TLB may only be changed by a program that is not in the cache itself */
static void __attribute__((noinline, aligned(32))) entry_off(volatile u32 *e) { *e = 0; asm volatile("nop; nop; nop; nop; nop; nop; nop; nop"); }
static void entries_off(int page) {                 /* -1: all those of the PSP */
	int irq = irq_disable(); void (*off)(volatile u32 *) = (void (*)(volatile u32 *))(((u32)entry_off & 0x1FFFFFFF) | 0xA0000000);
	for (int i = 0; i < 64; i++) { volatile u32 *e = (volatile u32 *)(0xF6000000 + i * 256); u32 v = *e; if (v & 0x100 && v < 0x80000000 && (page < 0 || (v >> 16 & 0x3FFF) == (u32)page)) off(e); }
	irq_restore(irq);
}
/* a page without the bit that says it has been written: the first write is an exception, and that sets it */
#define WRITTEN 4
int plat_written(u32 at, u32 n) { for (u32 a = at & ~(PAGE - 1u); a < at + n; a += PAGE) { int p = page_of(a); if (p < 0 || tlb_table[p] & WRITTEN) return 1; } return 0; }
void plat_clean(u32 at, u32 n) { int some = 0; for (u32 a = at & ~(PAGE - 1u); a < at + n; a += PAGE) { int p = page_of(a); if (p >= 0 && tlb_table[p] & WRITTEN) { tlb_table[p] &= ~WRITTEN; some = 1; } } if (some) entries_off(-1); }
static int is_empty(const u32 *p) { for (const u32 *e = p + PAGE / 4; p < e; p += 8) if (p[0] | p[1] | p[2] | p[3] | p[4] | p[5] | p[6] | p[7]) return 0; return 1; }
static u32 frame_get(void) {
	/* all are in use: programs clear a lot of memory they do not need. What is empty goes back */
	if (!frames_free) { for (int p = 0; p < 0x1000; p++) if (tlb_table[p]) { u8 *f = (u8 *)((tlb_table[p] & 0x1FFF0000) | 0x80000000); if (is_empty((u32 *)f)) { tlb_table[p] = 0; frame[frames_free++] = f; } } entries_off(-1); }
	return frames_free ? ((u32)frame[--frames_free] & 0x1FFFFFFF) | HERE : 0;
}
static void frames_back(void) { for (int p = 0; p < 0x1000; p++) { if (tlb_table[p]) { frame[frames_free] = (u8 *)((tlb_table[p] & 0x1FFF0000) | 0x80000000); memset(frame[frames_free++], 0, PAGE); } tlb_table[p] = 0; } entries_off(-1); }
static void stop_here(void) { in_menu = 0; fatal(stopped, (unsigned)stopped_at, (unsigned)cpu.pc, (unsigned)cpu.r[31]); }
static void touched(irq_t code, irq_context_t *c, void *data) {
	u32 a = *(volatile u32 *)0xFF00000C; int p = page_of(a);
	if (p >= 0 && tlb_table[p] && code == EXC_INITIAL_PAGE_WRITE) { tlb_table[p] |= WRITTEN; entries_off(p); return; }
	if (p >= 0 && !tlb_table[p] && (code == EXC_DTLB_MISS_READ || code == EXC_DTLB_MISS_WRITE)) {
		if ((tlb_table[p] = frame_get())) return;
		stopped = T("This program needs more memory than the Dreamcast has. (%08X)", "Dieses Programm braucht mehr Speicher, als die Dreamcast hat. (%08X)");
	}
	dbgio_printf("PSP crash %x at %08lx pr %08lx, address %08lx, program at %08lx ra %08lx\n", (int)code, (unsigned long)c->pc, (unsigned long)c->pr, (unsigned long)a, (unsigned long)cpu.pc, (unsigned long)cpu.r[31]);
	if (!stopped) stopped = T("The program reached for an address that does not exist: %08X (near %08X, %08X)", "Das Programm griff auf eine Adresse zu, die es nicht gibt: %08X (bei %08X, %08X)");
	stopped_at = a; c->pc = (u32)stop_here; c->sr &= ~0x10000000; c->r[15] = (c->r[15] & ~7u) - 64;
}
static int memory_init(void) {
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

/* ---- files of the disc. The drive writes to memory by itself and knows nothing of the MMU: so through a piece of ordinary memory */
#define PIECE 32768
struct File { file_t f; unsigned size, at; }; struct Dir { file_t d; char name[260]; };
static u8 piece[PIECE] __attribute__((aligned(32)));
const char *plat_fonts = "/cd/FONT";
File *file_open(const char *p) { file_t f = fs_open(p, O_RDONLY); if (f < 0) return NULL; File *q = malloc(sizeof *q); if (!q) { fs_close(f); return NULL; } q->f = f; q->at = 0; q->size = fs_total(f); if ((int)q->size < 0) { fs_close(f); free(q); return NULL; } return q; }
/* Many programs read a few bytes at a time, and each command to the drive takes its time. So the piece is a window into the file that was read
 * last: short when somebody jumps about, long when it goes on where it was */
static File *piece_of; static unsigned piece_at, piece_n;
int file_read(File *f, void *to, int n) {
	int all = 0; if ((unsigned)n > f->size - f->at) n = f->at < f->size ? f->size - f->at : 0;
	while (n > 0) {
		unsigned in = f->at - piece_at;
		if (piece_of != f || in >= piece_n) {
			int on = piece_of == f && f->at == piece_at + piece_n; unsigned from = f->at & ~2047u, want = on || n > PIECE / 4 ? PIECE : PIECE / 4; piece_of = NULL;
			if (fs_tell(f->f) != (off_t)from) fs_seek(f->f, from, SEEK_SET);
			int r = fs_read(f->f, piece, want); if (r <= 0) break; piece_of = f; piece_at = from; piece_n = r; in = f->at - from; if (in >= piece_n) break;
		}
		int k = piece_n - in; if (k > n) k = n; memcpy((u8 *)to + all, piece + in, k); all += k; n -= k; f->at += k;
	}
	return all;
}
void file_seek(File *f, unsigned at) { f->at = at; }
unsigned file_size(File *f) { return f->size; }
void file_close(File *f) { if (piece_of == f) piece_of = NULL; fs_close(f->f); free(f); }
Dir *dir_open(const char *p) { file_t d = fs_open(p, O_RDONLY | O_DIR); if (d < 0) return NULL; Dir *q = malloc(sizeof *q); if (!q) { fs_close(d); return NULL; } q->d = d; return q; }
const char *dir_next(Dir *d, int *folder, unsigned *size) { const dirent_t *e = fs_readdir(d->d); if (!e) return NULL; snprintf(d->name, sizeof d->name, "%s", e->name); *folder = (e->attr & O_DIR) != 0; *size = *folder || e->size < 0 ? 0 : e->size; return d->name; }
void dir_close(Dir *d) { fs_close(d->d); free(d); }

/* ---- games on the disc: a folder for each, GAMES.LST says "folder|program|title" */
#define GAMES 300
static struct Game { char folder[12], file[64], title[48]; } *game; static int games, chosen;
static void look_for_games(void) {
	game = calloc(GAMES, sizeof *game); FILE *f = fopen("/cd/games.lst", "r"); static char line[200];
	while (f && games < GAMES && fgets(line, sizeof line, f)) {
		char *b = strchr(line, '|'), *t = b ? strchr(b + 1, '|') : NULL; if (!t) continue; *b++ = 0; *t++ = 0; t[strcspn(t, "\r\n")] = 0;
		struct Game *g = &game[games++]; snprintf(g->folder, sizeof g->folder, "%s", line); snprintf(g->file, sizeof g->file, "%s", b); snprintf(g->title, sizeof g->title, "%s", t);
	}
	if (f) fclose(f);
}

/* ---- settings */
static struct { char id[4]; u8 smooth, stick, swap, spare; } set = { "PSP1", 1, 0, 0, 0 };      /* stick: 0 stick, 1 cross; swap: A is the circle */

/* ---- memory cards */
static u8 icon[512]; static const u16 icon_pal[5] = { 0x0000, 0xF6CF, 0xFF8A, 0xF7DA, 0xFFBE };
static void make_icon(void) {                       /* the four signs of its buttons */
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
		int q = (y > 15) * 2 + (x > 15), u = (x & 15) - 7, v = (y & 15) - 7, c = 0, r = u * u + v * v;
		if (q == 0) c = v <= 5 && v >= -5 && abs(u) * 2 <= v + 6 && (v > 3 || abs(u) * 2 > v + 2) ? 3 : 0; else if (q == 1) c = r <= 32 && r > 14 ? 2 : 0; else if (q == 2) c = abs(abs(u) - abs(v)) < 2 && abs(u) < 6 && abs(v) < 6 ? 1 : 0; else c = abs(u) < 6 && abs(v) < 6 && (abs(u) > 3 || abs(v) > 3) ? 4 : 0;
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
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "PSP"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "PSPONDC");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b); return r < 0 ? -1 : (n + 511) / 512;
}
static void set_load(void) { int n = 0; void *p = card_load("PSPONDC", &n); if (p && n >= (int)sizeof set && !memcmp(p, "PSP1", 4)) memcpy(&set, p, sizeof set); free(p); }
static void set_save(void) { card_save("PSPONDC", T("Settings", "Einstellungen"), &set, sizeof set); }
/* what the program has written: all its files in one packed file, two seconds after the last change */
#define CARD_MOST (190 * 512)
static u8 *keep_copy, *keep_packed; static u32 keep_n, keep_room; static char keep_file[16]; static volatile int keep_busy;
static const char *keep_name(void) { static char f[16]; u32 h = 2166136261u; for (const char *s = game[chosen].title; *s; s++) h = (h ^ (u8)*s) * 16777619; snprintf(f, sizeof f, "PSP%08lX", (unsigned long)h); return f; }
static void keep_load(void) {                       /* the first four bytes: how much it is when it is unpacked */
	int n = 0; u8 *p = card_load(keep_name(), &n), *o; u32 size; if (!p) return; memcpy(&size, p, 4);
	if (n > 4 && size < 2 << 20 && (o = malloc(size + 1))) { if (!unpack(p + 4, n - 4, o, size)) { saves_put(o, size); printf("PSP saved files: %lu bytes\n", (unsigned long)size); } free(o); } free(p); saves_dirty = 0;
}
static void *keep_thread(void *a) {
	memcpy(keep_packed, &keep_n, 4); int n = pack(keep_copy, keep_n, keep_packed + 4, keep_room), r = n ? card_save(keep_file, game[chosen].title, keep_packed, n + 4) : -1;
	if (r < 0) tell(T("No memory card with free space: not saved", "Keine Speicherkarte mit Platz: nicht gesichert")); else tell(T("Saved on the memory card, %d blocks", "Auf der Speicherkarte gesichert, %d Bl\xF6""cke"), r);
	free(keep_copy); free(keep_packed); keep_busy = 0; return NULL;
}
static void keep_start(void) {
	keep_n = saves_size(); if (!keep_n) return; keep_room = keep_n + 1024 > CARD_MOST ? CARD_MOST : keep_n + 1024; keep_copy = malloc(keep_n); keep_packed = malloc(keep_room + 4); if (!keep_copy || !keep_packed) { free(keep_copy); free(keep_packed); return; }
	saves_get(keep_copy); strcpy(keep_file, keep_name()); keep_busy = 1; if (!thd_create(1, keep_thread, NULL)) { free(keep_copy); free(keep_packed); keep_busy = 0; }
}
static void keep_frame(void) { static int quiet; if (saves_dirty) { saves_dirty = 0; quiet = 120; return; } if (!quiet || --quiet) return; if (keep_busy) quiet = 20; else keep_start(); }
static void leave(void) {                           /* the console starts anew from the disc: nothing of the old program is left */
	while (keep_busy) thd_sleep(20); if (saves_dirty) { saves_dirty = 0; keep_start(); while (keep_busy) thd_sleep(20); } snd_reset(); if (sq_windows) { sq_windows = 0; mmu_shutdown_basic(); } arch_reboot();
}

/* ---- controller */
#define MENU_KEYS (CONT_START | 3 << 16)
static cont_state_t *state_of(int player) { maple_device_t *d = maple_enum_type(player, MAPLE_FUNC_CONTROLLER); return d ? maple_dev_status(d) : NULL; }
static u32 held(int i) {
#ifdef MENU                                         /* for tests: one key every half second, "d" down, "a" A, "b" B, "m" the menu, "." nothing */
	static u64 begin; if (!begin) begin = timer_ms_gettime64(); u32 t = timer_ms_gettime64() - begin;
	if (!i && t / 500 < sizeof MENU - 1 && t % 500 < 150) switch (MENU[t / 500]) { case 'd': return CONT_DPAD_DOWN; case 'a': return CONT_A; case 'b': return CONT_B; case 'm': return MENU_KEYS; }
#endif
	cont_state_t *c = state_of(i); if (!c) return 0; u32 b = c->buttons; if (c->ltrig > 90) b |= 1 << 16; if (c->rtrig > 90) b |= 1 << 17; return b;
}
static u32 held_menu(int i) { u32 b = held(i); cont_state_t *c = state_of(i); if (!c) return b; if (c->joyx < -64) b |= CONT_DPAD_LEFT; if (c->joyx > 64) b |= CONT_DPAD_RIGHT; if (c->joyy < -64) b |= CONT_DPAD_UP; if (c->joyy > 64) b |= CONT_DPAD_DOWN; return b; }
static u32 held_any(void) { return held_menu(0) | held_menu(1) | held_menu(2) | held_menu(3); }
static u32 pictures;
static void scripted(int *x, int *y) {              /* like tests/host.c: "60:start 90-120:cross+up" */
	static const struct { const char *n; u32 b; int x, y; } key[] = { { "select", 1 }, { "start", 8 }, { "up", 16 }, { "right", 32 }, { "down", 64 }, { "left", 128 }, { "l", 256 }, { "r", 512 }, { "triangle", 4096 }, { "circle", 8192 }, { "cross", 16384 }, { "square", 32768 }, { "sl", 0, -127, 0 }, { "sr", 0, 127, 0 }, { "su", 0, 0, -127 }, { "sd", 0, 0, 127 } };
	for (const char *k = KEYS; *k; ) { char *e; int from = strtol(k, &e, 10), to = from + 6; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e; while (*k && *k != ' ') { int m = strcspn(k, "+ "); for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if ((int)pictures >= from && (int)pictures < to && (int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) { pad.buttons |= key[j].b; *x += key[j].x; *y += key[j].y; } k += m; if (*k == '+') k++; } while (*k == ' ') k++; }
}
static void pads(void) {                            /* select is L + R + Y: the Dreamcast has one button less */
	cont_state_t *c = state_of(0); u32 h = held(0), b = 0; int x = 0, y = 0;
	if (h & CONT_DPAD_UP) b |= 16; if (h & CONT_DPAD_RIGHT) b |= 32; if (h & CONT_DPAD_DOWN) b |= 64; if (h & CONT_DPAD_LEFT) b |= 128; if (h & CONT_START) b |= 8; if (h & CONT_X) b |= 0x8000; if (h & CONT_Y) b |= 0x1000;
	if (h & CONT_A) b |= set.swap ? 0x2000 : 0x4000; if (h & CONT_B) b |= set.swap ? 0x4000 : 0x2000; if (h >> 16 & 1) b |= 0x100; if (h >> 17 & 1) b |= 0x200; if (h >> 16 == 3 && h & CONT_Y) b = (b & ~0x1300) | 1;
	if (c) { x = abs(c->joyx) < 12 ? 0 : c->joyx; y = abs(c->joyy) < 12 ? 0 : c->joyy; } if (set.stick) { if (x < -50) b |= 128; if (x > 50) b |= 32; if (y < -50) b |= 16; if (y > 50) b |= 64; x = y = 0; }
	pad.buttons = b; if (KEYS[0]) scripted(&x, &y); x += 128; y += 128; pad.x = x < 0 ? 0 : x > 255 ? 255 : x; pad.y = y < 0 ? 0 : y > 255 ? 255 : y; pad_latch();
}

/* ---- menus */
static void wait_release(void) { while (held_any() & (CONT_START | CONT_A | CONT_B)) thd_sleep(10); }
static u32 again_key(void) { static u32 last; static int n; u32 b = held_any(), r = b & ~last; if (b == last && b & 0xF0) { if (++n > 20 && n % 4 == 0) r = b & 0xF0; } else n = 0; last = b; return r; }
static void choose(void) {
	if (games == 1) { chosen = 0; return; }
	for (again_key(); ; ) {
		int top = chosen - 6; if (top > games - 13) top = games - 13; if (top < 0) top = 0;
		video_text(60, 24, GOLD, "PSP"); video_text(120, 24, GREY, games ? T("Choose a game", "Spiel ausw\xE4hlen") : T("There is no game on this disc", "Auf dieser Disc ist kein Spiel"));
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
	enum { GO, SWAP, STICK, LOOK, HOME, BACK, ITEMS }; int at = 0, change = 0, done = 0, home = 0; in_menu = 1; sound_pause(1); wait_release(); again_key();
	while (!done) {
		video_text(60, 34, GOLD, "PSP"); video_text(120, 34, GREY, game[chosen].title);
		for (int i = 0, y = 90; i < ITEMS; i++, y += 36) {
			const char *n = "", *v = "";
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case SWAP: n = T("Buttons", "Tasten"); v = set.swap ? T("A: circle   B: cross", "A: Kreis   B: Kreuz") : T("A: cross   B: circle", "A: Kreuz   B: Kreis"); break;
			case STICK: n = T("Stick", "Stick"); v = set.stick ? T("Cross", "Steuerkreuz") : T("Stick", "Stick"); break;
			case LOOK: n = T("Textures", "Texturen"); v = set.smooth ? T("As on the PSP", "Wie auf der PSP") : T("Sharp dots", "Scharfe Punkte"); break;
			case HOME: n = T("Quit", "Beenden"); v = T("the program may save", "das Programm kann sichern"); break;
			case BACK: n = games > 1 ? T("Another game", "Anderes Spiel") : T("Start again", "Neu starten"); break;
			}
			if (i == at) video_box(48, y - 4, 544, 32, 0xFF304878); video_text(60, y, i == at ? WHITE : GREY, n); video_text(250, y, i == at ? GOLD : GREY, v);
		}
		video_text(60, 340, GREY, "L + R + Y: Select"); show_note(); video_again(); u32 b = again_key(); int ok = b & (CONT_A | CONT_DPAD_LEFT | CONT_DPAD_RIGHT);
		if (b & CONT_DPAD_DOWN) at = (at + 1) % ITEMS; if (b & CONT_DPAD_UP) at = (at + ITEMS - 1) % ITEMS; if (b & (CONT_B | CONT_START)) done = 1; if (!ok) continue;
		switch (at) {
		case GO: if (b & CONT_A) done = 1; break; case SWAP: set.swap ^= 1; change = 1; break; case STICK: set.stick ^= 1; change = 1; break; case LOOK: set.smooth ^= 1; change = 1; break;
		case HOME: if (b & CONT_A) { home = 1; done = 1; } break; case BACK: if (b & CONT_A) leave(); break;
		}
	}
	if (change) set_save(); video_smooth = set.smooth; wait_release(); in_menu = 0; sound_pause(0); if (home && !ask_exit()) leave();
}

/* ---- the clock of the pictures. It is looked at between two slices of the program, and while nothing is to be done */
static u64 next_v; static u32 slept;
#if defined STATS || defined PROFILE
extern struct { u32 blocks, bytes, flushes, faults, wide, interp, again; } jit_stats __attribute__((weak)); void jit_report(void) __attribute__((weak));
static void second(void) {
	static u64 was; static struct Stats s0; if (pictures % 60) return; u64 t = now_us();
	printf("PSP %lu: %lu ms for 60, idle %lu ms, shown %lu, send %lu wait %lu ms, %lu corners %lu K texels lost %lu, tris %lu tex %lu calls %lu, sound late %lu full %lu, memory %d of %d KB, video %lu K, pc %08lx\n", (unsigned long)pictures, (unsigned long)(t - was) / 1000, (unsigned long)slept / 1000, (unsigned long)video_stats.shown, (unsigned long)video_stats.us_send / 1000, (unsigned long)video_stats.us_wait / 1000, (unsigned long)video_stats.corners, (unsigned long)video_stats.texels >> 10, (unsigned long)video_stats.lost,
	       (unsigned long)(stats.tris - s0.tris), (unsigned long)(stats.uploads - s0.uploads), (unsigned long)(stats.calls - s0.calls), (unsigned long)sound_stats.late, (unsigned long)sound_stats.full, (frames - frames_free) * 64, frames * 64, (unsigned long)pvr_mem_available() >> 10, (unsigned long)cpu.pc);
	was = now_us(); s0 = stats; memset(&video_stats, 0, sizeof video_stats); slept = 0;
}
#endif
#ifdef PROFILE
#ifndef PROFILE_N
#define PROFILE_N 4
#endif
/* PROFILE=n: where the program is, 4000 times a second, in the last PROFILE_N seconds before second n. tests/profile.py puts names to it */
static u16 hits[0x10000]; static u32 hits_all, hits_jit, in_code[16000]; static struct { u32 pc, n; } hot[1024]; u32 jit_block_at(u32 pc);
static void sample(irq_t c, irq_context_t *x, void *a) { timer_clear(TMU1); u32 pc = (x->pc & 0x1FFFFFFF) - 0x0C010000; hits_all++; if (jit_is_code(x->pc)) { if (hits_jit < 16000) in_code[hits_jit++] = x->pc; } else if (pc < 0x100000) hits[pc >> 4]++; }
static void profile(void) {
	static int state; static u64 begin; if (!begin) begin = now_us(); u32 t = (now_us() - begin) / 1000000;
	if (!state && t >= PROFILE - PROFILE_N) { state = 1; irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
	if (state != 1 || t < PROFILE) return; state = 2;
	timer_stop(TMU1); for (u32 k = 0; k < hits_jit; k++) { u32 p = jit_block_at(in_code[k]), h = (p >> 2 ^ p >> 12) & 1023; for (int i = 0; i < 64; i++, h = (h + 1) & 1023) if (hot[h].pc == p || !hot[h].n) { hot[h].pc = p; hot[h].n++; break; } }
	printf("PROF all %lu jit %lu\n", (unsigned long)hits_all, (unsigned long)hits_jit); for (int i = 0; i < 0x10000; i++) if (hits[i]) printf("PROF %08x %d\n", 0x8C010000 + i * 16, hits[i]);
	for (int k = 0; k < 150; k++) { int m = 0; for (int i = 0; i < 1024; i++) if (hot[i].n > hot[m].n) m = i; if (!hot[m].n) break; printf("PROF block %08lx %lu:", (unsigned long)hot[m].pc, (unsigned long)hot[m].n); for (int i = 0; i < 24 && hot[m].pc; i++) printf(" %08lx", (unsigned long)M32(hot[m].pc + i * 4)); printf("\n"); hot[m].n = 0; } printf("PROF end\n");
}
#endif
static void clock_goes(void) {
	u64 t = now_us(); if (t < next_v) return; static int nested; if (nested) return; nested = 1;
	if (t - next_v > 200000) next_v = t;            /* far too late: the time in between is lost */
	while (next_v <= t) { next_v += PICTURE_US; pictures++; pads(); ge_vblank(); kernel_vblank(); }
	sound_watch(); keep_frame();
#if defined STATS || defined PROFILE
	second();
#endif
#ifdef PROFILE
	profile();
#endif
	for (int i = 0; i < 4; i++) if ((held(i) & MENU_KEYS) == MENU_KEYS) { menu(); next_v = now_us(); break; }
	nested = 0;
}
void plat_idle(u64 until) {
	u64 t = now_us(), e = until < next_v ? until : next_v; if (e > t) { slept += e - t; if (e - t > 2500) thd_sleep((e - t - 1000) / 1000); while (now_us() < e) thd_pass(); } clock_goes();
}

/* only KallistiOS asks for it, for terminals nobody opens here. The real one takes many KB, and the memory is short */
int sscanf(const char *s, const char *f, ...) { (void)s; (void)f; return 0; }

int main(void) {
	dbgio_dev_select("scif"); dbglog_set_level(DBG_DEAD);
	flashrom_syscfg_t cfg; if (!flashrom_get_syscfg(&cfg)) { static const u8 of[6] = { 0, 1, 4, 2, 3, 5 }; german = cfg.language == FLASHROM_LANG_GERMAN; if (cfg.language >= 0 && cfg.language < 6) language = of[cfg.language]; }
	vid_set_mode(DM_640x480, PM_RGB565); make_icon(); if (video_init() || sound_init()) { printf("PSP no memory\n"); return 1; }
	in_menu = 1; set_load(); video_smooth = set.smooth; look_for_games(); choose(); printf("PSP %s\n", game[chosen].title);
	hle_init();
#ifdef TRACE
	extern int hle_trace; hle_trace = 1;
#endif
#ifndef INTERPRETER
	if (!jit_start()) fatal("no memory");
#endif
	if (!memory_init()) fatal("no memory");
	char folder[40], file[300], arg[300]; snprintf(folder, sizeof folder, "/cd/%s", game[chosen].folder); snprintf(file, sizeof file, "%s", game[chosen].file);
	kernel_reset(); ge_reset(); sound_reset(); io_reset(folder, "GAME"); keep_load();
	lines(game[chosen].title, 200, WHITE); video_again();
	for (;;) {
		char path[340]; snprintf(path, sizeof path, "%s/%s", folder, file); if (load_program(path, &module)) fatal("%s", load_error);
		printf("PSP %u KB are left, %d KB for the program\n", (unsigned)(mallinfo().fordblks + 0x8D000000 - (u32)sbrk(0) - 65536) >> 10, frames * 64);
		if (!strncasecmp(file, "PSP_GAME", 8)) snprintf(arg, sizeof arg, "disc0:/%s", file); else snprintf(arg, sizeof arg, "ms0:/PSP/GAME/GAME/%s", file);
		kernel_start(module.entry, module.gp, strlen(arg) + 1, arg); in_menu = 0; next_v = now_us() + PICTURE_US;
		while (kernel_run()) clock_goes();
		if (exit_game != 2 || !start_next[0]) break;
		const char *n = strchr(start_next, ':'); n = n ? n + 1 : start_next; while (*n == '/') n++; if (!strncasecmp(n, "PSP/GAME", 8)) { n += 8; for (int k = 0; k < 2; k++) { n += strcspn(n, "/"); while (*n == '/') n++; } } snprintf(file, sizeof file, "%s", n); start_next[0] = 0;
		printf("PSP goes on with %s\n", file); kernel_reset(); ge_reset(); sound_reset(); io_reset(NULL, NULL); cpu_forget(0, ~0u); frames_back();
	}
	printf("PSP the program is over\n"); leave(); return 0;
}
