/* The GameCube on the Dreamcast: start, choice of the program, memory with the MMU, files, controllers, menu, memory cards. After ps2/sys/main.c.
 * (c) 2027 Pascal Papara. GPL v3 or later. */
#include <kos.h>
#include <dc/mmu.h>
#include <dc/sq.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <dc/flashrom.h>
#include <arch/timer.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "dc.h"
#include "gx.h"
#include "jit.h"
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
#define BAR   0xFF304878

/* ---- messages */
static char note[80]; static u64 note_until;
static void tell(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("GC %s\n", note); }
static void show_note(void) { if (timer_ms_gettime64() >= note_until) return; int w = video_text_width(note); video_box(320 - w / 2 - 12, 436, w + 24, 32, 0xC0101828); video_text(320 - w / 2, 440, WHITE, note); }
void say(const char *f, ...) { va_list a; va_start(a, f); printf("GC "); vprintf(f, a); printf("\n"); va_end(a); }
static void stopped(const char *b) {
	printf("GC stop: %s\n", b); sound_pause(1); char l[2][53]; snprintf(l[0], 53, "%s", b); snprintf(l[1], 53, "%s", strlen(b) > 52 ? b + 52 : "");
	for (;;) { for (int i = 0; i < 2; i++) video_text(8, 200 + i * 28, WHITE, l[i]); video_again(); vid_waitvbl(); }
}
void fatal(const char *f, ...) { static char b[120]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); stopped(b); __builtin_unreachable(); }
const u8 *font_glyph(int c) { return bfont_find_char(c); }
void gc_text(const char *s, int n) {                /* what the program says */
#if defined STATS || defined TTY
	fwrite(s, 1, n, stdout);
#endif
	(void)s; (void)n;
}

/* ---- memory. The MMU puts pages of 64 KB where programs of the GameCube expect their memory, when they touch it for the first time. What has no page
 * is a device, or nothing: see jit_fault() */
#define PAGE 65536u
#ifndef NO_SKIP
#define NO_SKIP 0
#endif
static u32 none[256]; u32 *page_top[256];            /* by bits 24 to 31, then 16 to 23 */
u32 mem_most;
extern u32 jit_fault_pc; int jit_in_code(u32 pc); extern u8 jit_fault_entry[]; int jit_start(void);
static u32 zeros_skipped;
void jit_flush_icache(void *at, u32 n) { icache_sync_range((uintptr_t)at & ~31u, n + 64); }
void *jit_code_space(u32 n) { static u8 *p; if (!p) p = memalign(32, n); return p; }
static void __attribute__((noreturn)) out_of_memory(void) { fatal(T("The memory of the Dreamcast is not enough for this program.", "Der Speicher der Dreamcast reicht f\xFCr dieses Programm nicht.")); }
static int probe; extern int jit_looks;            /* 1: does an address that is not aligned raise an exception? 2: it does */
static void look_trap(irq_t code, irq_context_t *c, void *data) { if (!jit_in_code(c->pc)) arch_exit(); jit_fault_pc = c->pc; c->pc = (u32)jit_fault_entry; }        /* from the code itself, see AT() in jit.c */
static void no_memory(irq_t code, irq_context_t *c, void *data) {
	const u32 a = *(volatile u32 *)0xFF00000C; u32 *e = &page_top[a >> 24][a >> 16 & 255]; const int jit = jit_in_code(c->pc);
	if ((code == EXC_DTLB_MISS_READ || code == EXC_DTLB_MISS_WRITE) && (*e == WAITING || *e == AWAY)) {
		if (!NO_SKIP && jit && code == EXC_DTLB_MISS_WRITE && *e == WAITING) {       /* zeros into memory that is not there: it would be full of them anyway */
			const u16 i = *(u16 *)c->pc, k = i >> 12, f = i & 15; if ((k == 1 || (k == 2 && f < 3) || (k == 0 && f > 3 && f < 7)) && !c->r[i >> 4 & 15]) { c->pc += 2; zeros_skipped++; return; }
		}
		if (!page_comes(e)) c->pc = (u32)out_of_memory; return;
	}
	if (!jit && probe) { probe = 2; c->pc += 2; return; }
	if (!jit) {
		dbgio_printf("GC crash %x at %08lx pr %08lx, address %08lx, program of the GameCube at %08lx\n", (int)code, (unsigned long)c->pc, (unsigned long)c->pr, (unsigned long)a, (unsigned long)cpu.pc);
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
extern u32 tlb_count; extern u8 tlb_code[], tlb_end[], tlb_other[]; extern u8 irq_vma_table[];
int mem_init(void) {
	for (int i = 0; i < 256; i++) page_top[i] = none;
	for (int k = 0; k < 2; k++) page_top[0x10 + k] = page_top[0x50 + k] = page_table + k * 256; page_top[ARAM_AT >> 24] = page_table + 512; ram = (u8 *)0x10000000;      /* once more without cache: see J_SHIFT in jit.h */
	if (!jit_code_space(CODE_SIZE)) return -1;
	if (!(mem_most = pages_init())) return -1;
	/* The emulator Flycast leaves the MMU out unless it finds this name of Windows CE at a certain place in the moment
	 * when the MMU is turned on. It is there for that moment only; for the console it means nothing. */
	static const u16 name[11] = { 'S', 'H', '-', '4', ' ', 'K', 'e', 'r', 'n', 'e', 'l' }; u16 *place = (u16 *)0x8C0110A8, was[11];
	int irq = irq_disable(); memcpy(was, place, sizeof was); memcpy(place, name, sizeof was);
	/* and it looks up missing pages in the tables of Windows CE: here are empty ones */
	static u32 nothing[512], groups[64]; for (int i = 0; i < 64; i++) groups[i] = (u32)nothing & 0x1FFFFFFF; *(volatile u32 *)0xFF000008 = (u32)groups & 0x1FFFFFFF;
	*(volatile u32 *)0xFF000010 = 4;                /* old entries of the TLB are void */
	mmu_init_basic();
	memcpy(place, was, sizeof was);
	mmu_page_map_static(0xE0200000, 0x10000000, PAGE_SIZE_1M, MMU_KERNEL_RDWR, false); for (u32 i = 0; i < 2; i++) mmu_page_map_static(0xE0400000 + (i << 20), 0x00800000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	for (u32 i = 0; i < 8; i++) mmu_page_map_static(0xE0800000 + (i << 20), 0x04000000 + (i << 20), PAGE_SIZE_1M, MMU_KERNEL_RDWR, false);
	sq_windows = 1;
	static const irq_t code[] = { EXC_DTLB_MISS_READ, EXC_DTLB_MISS_WRITE, EXC_DATA_ADDRESS_READ, EXC_DATA_ADDRESS_WRITE, EXC_DTLB_PV_READ, EXC_DTLB_PV_WRITE };
	for (int i = 0; i < 6; i++) irq_set_handler(code[i], no_memory, NULL);
	/* the short way for pages that are only not in the TLB. Behind a nop KallistiOS has a jump to the routine that saves all registers */
	u8 *v = irq_vma_table + 0x400; const s16 jump = *(s16 *)(v + 2); const u32 save = (u32)v + 6 + ((s32)(s16)(jump << 4) >> 3); memcpy(v, tlb_code, tlb_end - tlb_code); *(u32 *)(v + (tlb_other - tlb_code)) = save; jit_flush_icache(v, 512);
	irq_restore(irq); irq_set_handler(EXC_TRAPA, look_trap, NULL);
	(void)*(volatile u32 *)ram; probe = 1; { u32 v; __asm__ volatile("mov.l @%1,%0" : "=r"(v) : "r"(ram + 1)); (void)v; } jit_looks = probe == 1; probe = 0; if (jit_looks) say("no exceptions for addresses that are not aligned: this is an emulator"); return 0;
}

/* ---- programs on the disc: GC.LST has FOLDER|PROGRAM|TITLE for each. In the folder may be SD.IMG, too, an SD card with files */
#define GAMES 200
static struct Game { char folder[16], file[48], title[48]; } *game; static int games, chosen; static char root[32];
static void look_for_games(void) {
	game = calloc(GAMES, sizeof *game); FILE *f = fopen("/cd/GC.LST", "r"); char line[160];
	while (f && games < GAMES && fgets(line, sizeof line, f)) {
		char *b = strchr(line, '|'), *c = b ? strchr(b + 1, '|') : NULL; if (!c) continue; *b++ = 0; *c++ = 0; c[strcspn(c, "\r\n")] = 0;
		snprintf(game[games].folder, 16, "%s", line); snprintf(game[games].file, 48, "%s", b); snprintf(game[games++].title, 48, "%.44s", c);
	}
	if (f) fclose(f);
}

/* ---- files: read through a place without the MMU, 32 KB at once; the drive sends to addresses of its own */
#define HAVE 32768u
typedef struct { int fd; u32 size, have_at, have; u8 *b; } Source; static Source image = { .fd = -1 }, sd = { .fd = -1 };
static int source_open(Source *s, const char *name) { char p[100]; snprintf(p, sizeof p, "%s/%s", root, name); s->fd = open(p, O_RDONLY); if (s->fd < 0) return -1; s->size = lseek(s->fd, 0, SEEK_END); s->have = 0; return !s->b && !(s->b = memalign(32, HAVE)) ? -1 : 0; }
static int source_read(Source *s, u32 at, void *to_, u32 n) {
	u8 *to = to_; while (n) {
		if (at >= s->size) { memset(to, 0, n); return 0; }
		if (at - s->have_at >= s->have) { s->have_at = at & ~2047u; lseek(s->fd, s->have_at, SEEK_SET); int r = read(s->fd, s->b, HAVE); s->have = r < 0 ? 0 : r; if (at - s->have_at >= s->have) return -1; }
		u32 o = at - s->have_at, k = s->have - o; if (k > n) k = n; memcpy(to, s->b + o, k); to += k; at += k; n -= k;
	}
	return 0;
}
static int from_image(u32 at, void *to, u32 n) { return source_read(&image, at, to, n); }

/* ---- cards: what the program writes onto its SD card stays in memory, and goes to a memory card of the Dreamcast two seconds after the last change */
#define WRITTEN 384
static struct Written { u32 block; u8 b[512]; } *written[WRITTEN]; static int writtens, sd_dirty;
static int from_sd(u32 b, u8 *to) { for (int i = 0; i < writtens; i++) if (written[i]->block == b) { memcpy(to, written[i]->b, 512); return 0; } return source_read(&sd, b * 512, to, 512); }
static int to_sd(u32 b, const u8 *f) {
	int i = 0; while (i < writtens && written[i]->block != b) i++;
	if (i == writtens) { if (i == WRITTEN || !(written[i] = malloc(sizeof **written))) { tell(T("Too much is written to the SD card", "Zu viel auf die SD-Karte geschrieben")); return 1; } written[i]->block = b; writtens++; } else if (!memcmp(written[i]->b, f, 512)) return 0;
	memcpy(written[i]->b, f, 512); sd_dirty = 1; return 0;
}
static u8 icon[512]; static const u16 icon_pal[4] = { 0x0000, 0xF42A, 0xF86F, 0xFCCF };
static void make_icon(void) { for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { int c = x > 6 && x < 25 && y > 2 && y < 29 ? y < 7 ? 3 : x > 10 && x < 21 && y > 9 && y < 22 ? 2 : 1 : 0; icon[y * 16 + x / 2] |= x & 1 ? c : c << 4; } }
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
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "GAMECUBE"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "GAMECUBE");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b); return r < 0 ? -1 : (n + 511) / 512;
}
static const char *file_of(void) { static char f[16]; u32 h = 5381; for (const char *s = game[chosen].title; *s; s++) h = h * 33 + (u8)*s; snprintf(f, sizeof f, "GC%08lX", (unsigned long)h); return f; }
static void keep_load(void) {
	int n = 0; u8 *p = card_load(file_of(), &n); if (!p || n < 8) { free(p); return; } u32 all = *(u32 *)p; u8 *b = all <= WRITTEN * 516 ? malloc(all) : NULL;
	if (b && !unpack(p + 4, n - 4, b, all)) for (u32 a = 0; a + 516 <= all; a += 516) to_sd(*(u32 *)(b + a), b + a + 4); free(b); free(p); sd_dirty = 0;
}
static u8 *keep_b, *keep_z; static int keep_n; static volatile int keep_busy;
static void *keep_thread(void *a) {
	*(u32 *)keep_z = keep_n; int n = pack(keep_b, keep_n, keep_z + 4, keep_n + 1024), r = n ? card_save(file_of(), game[chosen].title, keep_z, n + 4) : -1; (void)a;
	if (r < 0) tell(T("No memory card with free space: not saved", "Keine Speicherkarte mit Platz: nicht gesichert")); else tell(T("Saved on the memory card, %d blocks", "Auf der Speicherkarte gesichert, %d Bl\xF6""cke"), r);
	free(keep_b); free(keep_z); keep_busy = 0; return NULL;
}
static void keep_frame(void) {
	static int quiet; if (sd_dirty) { sd_dirty = 0; quiet = 120; return; } if (!quiet || --quiet) return; if (keep_busy) { quiet = 20; return; }
	u32 all = writtens * 516; keep_b = malloc(all); keep_z = malloc(all + 1028); if (!keep_b || !keep_z) { free(keep_b); free(keep_z); tell(T("Not enough memory to save", "Zu wenig Speicher zum Sichern")); return; }
	for (int i = 0; i < writtens; i++) { *(u32 *)(keep_b + i * 516) = written[i]->block; memcpy(keep_b + i * 516 + 4, written[i]->b, 512); } keep_n = all; keep_busy = 1; thd_create(1, keep_thread, NULL);
}

/* ---- settings */
static struct { char id[4]; u8 smooth, cross; } set = { "GCA1", 1, 0 };
static void set_load(void) { int n = 0; void *p = card_load("GCSET", &n); if (p && n >= (int)sizeof set && !memcmp(p, "GCA1", 4)) memcpy(&set, p, sizeof set); free(p); set.cross %= 3; }
static void set_save(void) { card_save("GCSET", T("Settings", "Einstellungen"), &set, sizeof set); }

/* ---- controllers: everything is where it is on the GameCube; the left trigger with Start: Z; both with Start: the menu */
static u32 fields, shown_memory;
static cont_state_t *state_of(int player) { int k = 0; for (int p = 0; p < 4; p++) { maple_device_t *d = maple_enum_dev(p, 0); if (d && d->info.functions & MAPLE_FUNC_CONTROLLER && k++ == player) return maple_dev_status(d); } return NULL; }
static u32 held(void) {
	cont_state_t *c = state_of(0); if (!c) return 0; u32 b = c->buttons; if (c->ltrig > 90) b |= 1 << 16; if (c->rtrig > 90) b |= 1 << 17;
	if (c->joyx < -64) b |= CONT_DPAD_LEFT; if (c->joyx > 64) b |= CONT_DPAD_RIGHT; if (c->joyy < -64) b |= CONT_DPAD_UP; if (c->joyy > 64) b |= CONT_DPAD_DOWN; return b;
}
static void scripted(void) {                        /* like host.c: "60:start 90:a" */
	static const struct { const char *n; u16 b; } key[] = { { "a", PAD_A }, { "b", PAD_B }, { "x", PAD_X }, { "y", PAD_Y }, { "z", PAD_Z }, { "l", PAD_L }, { "r", PAD_R }, { "start", PAD_START }, { "up", PAD_UP }, { "down", PAD_DOWN }, { "left", PAD_LEFT }, { "right", PAD_RIGHT } };
	for (const char *k = KEYS; *k;) { char *e; int from = strtol(k, &e, 10), to = from + 6; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e; int m = strcspn(k, " "); if ((int)fields >= from && (int)fields <= to) { for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if ((int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) pad[0].buttons |= key[j].b; if (!strncmp(k, "sright", m)) pad[0].x = 90; if (!strncmp(k, "sup", m)) pad[0].y = 90; } k += m; while (*k == ' ') k++; }
}
static int stick(int v) { v = v * 105 / 128; return v > -6 && v < 6 ? 0 : v; }
static void read_pads(void) {
	for (int i = 0; i < 4; i++) {
		struct Pad *p = &pad[i]; cont_state_t *c = state_of(i); memset(p, 0, sizeof *p); p->there = c || !i; if (!c) continue;
		const u32 h = c->buttons; u16 b = 0; int z = h & CONT_START && c->ltrig > 60 && c->rtrig < 60;
		if (h & CONT_A) b |= PAD_A; if (h & CONT_B) b |= PAD_B; if (h & CONT_X) b |= PAD_X; if (h & CONT_Y) b |= PAD_Y; if (h & CONT_START) b |= z ? PAD_Z : PAD_START;
		p->x = stick(c->joyx); p->y = stick(-c->joyy); p->l = z ? 0 : c->ltrig; p->r = c->rtrig; if (p->l > 200) b |= PAD_L; if (p->r > 200) b |= PAD_R;
		const int x = (h & CONT_DPAD_RIGHT ? 100 : 0) - (h & CONT_DPAD_LEFT ? 100 : 0), y = (h & CONT_DPAD_UP ? 100 : 0) - (h & CONT_DPAD_DOWN ? 100 : 0);
		if (!set.cross) b |= (x < 0 ? PAD_LEFT : 0) | (x > 0 ? PAD_RIGHT : 0) | (y > 0 ? PAD_UP : 0) | (y < 0 ? PAD_DOWN : 0); else if (set.cross == 1) { p->cx = x; p->cy = y; } else if (x || y) { p->x = x; p->y = y; }
		p->buttons = b;
	}
	if (KEYS[0]) scripted();
}

/* ---- menus */
static void wait_release(void) { while (held() & (CONT_START | CONT_A | CONT_B)) thd_sleep(10); }
static u32 again_key(void) { static u32 last; static int n; u32 b = held(), r = b & ~last; if (b == last && b & 0xF0) { if (++n > 20 && n % 4 == 0) r = b & 0xF0; } else n = 0; last = b; return r; }
static void choose(void) {
	if (games == 1) { chosen = 0; return; }
	for (again_key(); ; ) {
		int top = chosen - 6; if (top > games - 13) top = games - 13; if (top < 0) top = 0;
		video_text(60, 24, GOLD, "GameCube"); video_text(180, 24, GREY, games ? T("Choose a program", "Programm ausw\xE4hlen") : T("There is no program on this disc", "Auf dieser Disc ist kein Programm"));
		for (int i = 0; i < 13 && top + i < games; i++) { int y = 66 + i * 28; if (top + i == chosen) video_box(48, y - 2, 544, 28, BAR); video_text(60, y, top + i == chosen ? WHITE : GREY, game[top + i].title); }
		if (games) { char v[40]; sprintf(v, "%d / %d", chosen + 1, games); video_text(60, 440, GREY, v); video_text(300, 440, GREY, T("A or Start: play", "A oder Start: starten")); }
		video_again(); u32 b = again_key(); if (!games) continue;
		if (b & CONT_DPAD_DOWN) chosen = (chosen + 1) % games; if (b & CONT_DPAD_UP) chosen = (chosen + games - 1) % games;
		if (b & CONT_DPAD_RIGHT) chosen = chosen + 13 < games ? chosen + 13 : games - 1; if (b & CONT_DPAD_LEFT) chosen = chosen > 13 ? chosen - 13 : 0;
		if (b & (CONT_A | CONT_START)) break;
	}
	wait_release();
}
static void __attribute__((noreturn)) again(void) { while (keep_busy) thd_sleep(20); sound_pause(1); sq_windows = 0; mmu_shutdown_basic(); arch_reboot(); }      /* the console starts anew from the disc */
static void menu(void) {
	enum { GO, CROSS, LOOK, BACK, ITEMS }; int at_ = 0, change = 0, leave = 0; sound_pause(1); wait_release(); again_key();
	while (!leave) {
		video_text(60, 34, GOLD, "GameCube"); video_text(180, 34, GREY, game[chosen].title);
		for (int i = 0, y = 90; i < ITEMS; i++, y += 36) {
			const char *n = "", *v = "";
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case CROSS: n = T("D-pad is", "Steuerkreuz ist"); v = set.cross == 1 ? T("the C stick", "der C-Stick") : set.cross == 2 ? T("the left stick", "der linke Stick") : T("the D-pad", "das Steuerkreuz"); break;
			case LOOK: n = T("Textures", "Texturen"); v = set.smooth ? T("As on the GameCube", "Wie am GameCube") : T("Sharp dots", "Scharfe Punkte"); break;
			case BACK: n = games > 1 ? T("Another program", "Anderes Programm") : T("Start again", "Neu starten"); break;
			}
			if (i == at_) video_box(48, y - 4, 544, 32, BAR); video_text(60, y, i == at_ ? WHITE : GREY, n); video_text(290, y, i == at_ ? GOLD : GREY, v);
		}
		video_text(60, 270, GREY, T("Left trigger and Start: Z", "Linke Schultertaste und Start: Z")); show_note(); video_again(); u32 b = again_key(); int ok = b & (CONT_A | CONT_DPAD_LEFT | CONT_DPAD_RIGHT);
		if (b & CONT_DPAD_DOWN) at_ = (at_ + 1) % ITEMS; if (b & CONT_DPAD_UP) at_ = (at_ + ITEMS - 1) % ITEMS; if (b & (CONT_B | CONT_START)) leave = 1; if (!ok) continue;
		switch (at_) { case GO: if (b & CONT_A) leave = 1; break; case CROSS: set.cross = (set.cross + (b & CONT_DPAD_LEFT ? 2 : 1)) % 3; change = 1; break; case LOOK: set.smooth ^= 1; change = 1; break; case BACK: if (b & CONT_A) again(); }
	}
	if (change) set_save(); video_smooth = set.smooth; wait_release(); sound_pause(0);
}
#ifdef PROFILE
/* PROFILE=n: where the SH-4 is, 2000 times a second, in the PROFILED pictures before n. tools: sh-elf-addr2line */
#ifndef PROFILED
#define PROFILED 300
#endif
static u16 *hits; static u16 jhits[CODE_SIZE / 16]; void jit_who(const u16 *hits, int least); extern u8 *jit_base; static u32 in_jit, samples, in_other; static void sample(irq_t c, irq_context_t *x, void *a) { timer_clear(TMU1); samples++; u32 p = x->pc & 0x1FFFFFFF; if (jit_in_code(x->pc)) { in_jit++; const u32 w = (x->pc - (u32)jit_base) >> 4; if (w < CODE_SIZE / 16) jhits[w]++; } else if (p >= 0x0C010000 && p < 0x0C110000) hits[(p - 0x0C010000) >> 6]++; else in_other++; }
static void profile(void) {
	if ((int)fields >= PROFILE - PROFILED && !hits) { hits = calloc(0x4000, 2); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 2000, 1); timer_start(TMU1); }
	if (fields >= PROFILE && hits && samples) { timer_stop(TMU1); printf("PROF %lu samples, translated %lu, other %lu\n", (unsigned long)samples, (unsigned long)in_jit, (unsigned long)in_other); for (int i = 0; i < 0x4000; i++) if (hits[i] > samples / 500) printf("PROF %08x %u\n", 0x8C010000 + i * 64, hits[i]); jit_who(jhits, samples / 150); samples = 0; }
}
#endif

/* ---- what is on the screen: the picture of the graphics chip is shown when it is complete; one that the processor made has to be looked for */
static u32 news;                                    /* the field with the last new picture */
static void show_memory(void) {
	if (!vi.xfb || vi.black || !vi.width || !vi.lines) return; const u32 at = PHYS(vi.xfb); if (at + vi.stride * vi.lines > RAM_SIZE) return;
	if (gx_picture) for (int i = 0; i < 4; i++) if (gx_xfb[i] && PHYS(gx_xfb[i]) <= at && at - PHYS(gx_xfb[i]) < 2048) return;
	static u32 last, sum, times; if (fields - last < 2) return; last = fields;
	u32 h = at; for (int y = times & 7; y < vi.lines; y += 8) { const u32 *p = &RAM32((at & ~3u) + y * vi.stride), *e = p + (vi.width >> 1); for (; p < e; p += 2) h = (h ^ p[0] ^ p[1] << 3) * 31; }      /* every eighth line: letters are higher than that */
	if (h == sum && ++times % 12) return; if (h != sum) times &= ~7u, news = fields; sum = h; draw_memory(&RAM32(at & ~3u), vi.width, vi.lines, vi.stride); shown_memory++;
}
/* The machine runs as fast as the time. When the Dreamcast is not fast enough the processor of the GameCube becomes a slower one: programs then
 * leave out pictures, as they would there, and go on at the right speed. cpu_cost: cycles for an instruction. If it is so slow that the sound
 * takes all of its time no picture comes any more, for ever: then it may not be that slow, and all goes on slower than the time instead */
#define COST_LEAST 4
#define COST_MOST 20
static void pace(void) {
	static u64 due; static u32 busy, n; static u64 from; u64 t = timer_us_gettime64(); const u32 one = vi.pal ? 20000 : 16683;
	static u32 waited; if (from) busy += t - from - (video_stats.us_wait - waited); waited = video_stats.us_wait; if (++n == 8) {
		static u32 seen_, pictures, most = COST_MOST, next = 2; static u64 hold; if (gx_picture + gc_idles != seen_) { seen_ = gx_picture + gc_idles; news = fields; }
		if (!pictures && gx_picture) { most = COST_MOST; next = 2; } pictures = gx_picture;        /* until here it was only loading */
		if (fields - news > 90) { if (most == COST_MOST && next < 40) next *= 2; if (most > 8) most--; hold = t + next * 1000000; } else if (t > hold && most < COST_MOST) most++; if (cpu_cost > (int)most) cpu_cost = most;
		if (busy > one * 8 && cpu_cost < (int)most) cpu_cost++; else if (busy < one * 6 && cpu_cost > COST_LEAST) cpu_cost--; n = busy = 0;
	}
	due += one; if (t > due + 120000 || due > t + 200000) due = t; while ((t = timer_us_gettime64()) < due) if (due - t > 1500) thd_sleep(1); from = t;
}
int main(int argc, char **argv) {
	dbgio_dev_select("scif"); dbglog_set_level(DBG_DEAD);
	flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
	vid_set_mode(DM_640x480, PM_RGB565); make_icon(); if (video_init() || sound_init()) { printf("GC no memory\n"); return 1; }
	set_load(); video_smooth = set.smooth; look_for_games(); choose(); gc_time = (u32)(rtc_unix_secs() - 946684800);
	snprintf(root, sizeof root, "/cd/%s", game[chosen].folder);
	if (source_open(&image, game[chosen].file)) fatal(T("This program cannot be loaded", "Dieses Programm ist nicht lesbar"));
	if (!source_open(&sd, "SD.IMG")) { sd_blocks = sd.size / 512; sd_read = from_sd; sd_write = to_sd; keep_load(); }
	if (mem_init() || jit_start()) fatal("no memory"); say("%s: %lu KB for the program", game[chosen].title, (unsigned long)mem_most >> 10);
	u8 h[32]; if (from_image(0, h, 32)) h[28] = 0; const int disc = h[28] == 0xC2 && h[29] == 0x33 && h[30] == 0x9F; if (disc) { disc_read = from_image; disc_size = image.size; }
	if (disc ? gc_boot_disc() : gc_load(from_image)) fatal(T("This program cannot be loaded", "Dieses Programm ist nicht lesbar"));
	pad[0].there = 1; u64 second = timer_us_gettime64(); u32 of = fields;
	for (;;) {
		const u32 b = held(); if (b >> 16 == 3 && b & CONT_START) { menu(); continue; }
		sound_watch(); read_pads(); gc_run_frame(); fields++; show_memory(); keep_frame(); show_note(); pages_watch(fields % 60 == 0);
#ifdef PROFILE
		profile();
#endif
#ifdef STATS
		if (timer_us_gettime64() - second >= 2000000) {
			static struct Stats was; static __typeof__(jit_stats) jwas; static struct Video vwas; u64 t = timer_us_gettime64(); u32 ms = (u32)(t - second) / 1000;
#define D(x, w) (unsigned long)(x - w)
			printf("GC %lu: %lu ms, %lu fields, cost %d, shown %lu, memory %lu, shots %lu, send %lu wait %lu ms, %lu corners %lu K texels lost %lu full %lu free %lu K, tris %lu batches %lu textures %lu plans %lu fifo %lu K, blocks %lu (%lu) flushes %lu faults %lu variants %lu steps %lu, sound late %lu early %lu voices %lu, memory %lu KB (%lu pages put aside, %lu back), zeros %lu, misses %lu, pc %08lx\n",
			       (unsigned long)fields, (unsigned long)ms, D(fields, of), cpu_cost, D(video_stats.shown, vwas.shown), (unsigned long)shown_memory, D(video_stats.shots, vwas.shots), D(video_stats.us_send, vwas.us_send) / 1000, D(video_stats.us_wait, vwas.us_wait) / 1000, D(video_stats.corners, vwas.corners), D(video_stats.texels, vwas.texels) >> 10, (unsigned long)video_stats.lost, D(video_stats.full, vwas.full), (unsigned long)pvr_mem_available() >> 10,
			       D(stats.tris, was.tris), D(stats.batches, was.batches), D(stats.textures, was.textures), D(stats.plans, was.plans), D(stats.fifo, was.fifo) >> 10, D(jit_stats.blocks, jwas.blocks), (unsigned long)jit_stats.blocks, (unsigned long)jit_stats.flushes, D(jit_stats.faults, jwas.faults), D(jit_stats.variants, jwas.variants), D(jit_stats.steps, jwas.steps),
			       (unsigned long)sound_stats.late, (unsigned long)sound_stats.early, (unsigned long)sound_stats.voices, (unsigned long)pages_taken() >> 10, (unsigned long)pages_stats.out, (unsigned long)pages_stats.in, (unsigned long)zeros_skipped, (unsigned long)tlb_count, (unsigned long)cpu.pc); tlb_count = 0;
			was = stats; jwas = jit_stats; vwas = video_stats; second = t; of = fields; shown_memory = 0;
		}
#endif
		pace();
	}
	(void)second; (void)of;
}
