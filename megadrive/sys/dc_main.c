/* The emulator on the Dreamcast: start, choice of the game, controllers, menu, memory cards.
 * For tests: KEYS="350:start 700-720:right" presses buttons by the picture, STATS=1 prints what 60 pictures cost.
 * HANDS="4000:a 9000:menu" the controller itself by milliseconds after the start, for the menus. PROFILE=n
 * tells where the time goes in the 60 pictures before n. (c) 2026 Pascal Papara, GPL v2 or later */
#include <kos.h>
#include <dc/flashrom.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <arch/timer.h>
#include <dirent.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "dc.h"
#include "state.h"
#include "cd.h"
#include "m68kjit.h"
#include "sh2.h"
#include "sh2jit.h"
#include "mars.h"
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
#define TITLE "MEGA DRIVE / CD / 32X"
static char note[80]; static u64 note_until;
static void tell(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("MD %s\n", note); }
static void show_note(void) { if (timer_ms_gettime64() >= note_until) return; int w = video_width(note); video_box(320 - w / 2 - 12, 432, w + 24, 32, 0xC0101828); video_text(320 - w / 2, 436, WHITE, note); }

/* ---- games: NAME.MD, NAME.32X with their words in the order of this machine, NAME.TOC with NAME.DAT. Titles in GAMES.LST:
 * file|title|kind, where kind can hold "x" for a disc of the CD 32X */
#define GAMES 400
static struct Game { char file[16], title[44]; u8 kind; } *game; static int games, chosen;
static void look_for_games(void) {
	game = calloc(GAMES, sizeof *game); DIR *d = opendir("/cd"); struct dirent *e;
	while (d && games < GAMES && (e = readdir(d))) {
		const char *p = strrchr(e->d_name, '.'); if (!p || strlen(e->d_name) > 15) continue;
		int k = !strcasecmp(p, ".md") ? 0 : !strcasecmp(p, ".32x") ? MD_32X : !strcasecmp(p, ".toc") ? MD_CD : -1; if (k < 0) continue;
		strcpy(game[games].file, e->d_name); snprintf(game[games].title, 44, "%.*s", (int)(p - e->d_name), e->d_name); game[games++].kind = k;
	}
	if (d) closedir(d);
	FILE *f = fopen("/cd/games.lst", "r"); char line[128];
	while (f && fgets(line, sizeof line, f)) {
		char *b = strchr(line, '|'), *c; if (!b) continue; *b++ = 0; b[strcspn(b, "\r\n")] = 0; if ((c = strchr(b, '|'))) *c++ = 0;
		for (int i = 0; i < games; i++) if (!strcasecmp(game[i].file, line)) { snprintf(game[i].title, 44, "%.40s", b); if (c && strchr(c, 'x')) game[i].kind |= MD_32X; }
	}
	if (f) fclose(f);
	for (int i = 1; i < games; i++) for (int k = i; k && strcasecmp(game[k].title, game[k - 1].title) < 0; k--) { struct Game t = game[k]; game[k] = game[k - 1]; game[k - 1] = t; }
}
static const char *kind_name(int k) { static const char *const n[] = { "MD", "CD", "32X", "CD32X" }; return n[k & 3]; }
static void loading(int part, int of) { video_text(320 - video_width(game[chosen].title) / 2, 200, WHITE, game[chosen].title); video_box(152, 240, 336, 12, 0xFF283858); if (of) video_box(152, 240, (int)(336.f * part / of), 12, GOLD); video_again(); }
static int game_load(int g) {
	struct Game *m = game + g;
	if (m->kind & MD_CD) {
		if (drive_init()) return -1; char name[16]; strcpy(name, m->file); for (char *p = name; *p; p++) *p = toupper((int)*p);
		drive_insert(name); for (int i = 0; i < 400 && drive_state() == DRIVE_WAIT; i++) { loading(0, 0); thd_sleep(10); }
		if (drive_state() != DRIVE_READY) return -1;
		static u8 s[2048]; cdisc_patient = 1; if (cdisc_read(0, s) != 1) return -1;
		int j = memchr(s + 0x1F0, 'J', 4) != NULL, u = memchr(s + 0x1F0, 'U', 4) != NULL, e = memchr(s + 0x1F0, 'E', 4) != NULL; md.overseas = u || !j; md.pal = e && !u && !j;
		int r = md_start(NULL, 0, m->kind); return r;
	}
	char path[32]; snprintf(path, sizeof path, "/cd/%s", m->file); file_t f = fs_open(path, O_RDONLY); if (f < 0) return -1;
	u32 size = fs_total(f); u8 *rom = memalign(32, (size + 0x1FFFF) & ~0xFFFF); if (!rom) return -2;
	memset(rom + (size & ~31), 0, ((size + 0x1FFFF) & ~0xFFFF) - (size & ~31));
	for (u32 at = 0; at < size; ) { u32 k = size - at < 128 << 10 ? size - at : 128 << 10; if (fs_read(f, rom + at, k) != (int)k) return -1; at += k; loading(at, size); }
	fs_close(f); return md_start(rom, size, m->kind);
}
/* ---- settings */
static struct { char id[4]; u8 smooth, full, scan, layout, six; } set = { "MDS1", 0, 1, 0, 0, 0 };
/* ---- memory cards */
static u8 icon[512]; static const u16 icon_pal[16] = { 0x0000, 0xFFFF, 0xF24D, 0xF135 };
static void make_icon(void) { for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { int c = 0, dx = x - 16, dy = y - 16, r = dx * dx + dy * dy; if (r < 220) c = 3; if (r < 150) c = 2; if (r < 40) c = 1; icon[y * 16 + x / 2] |= x & 1 ? c : c << 4; } }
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
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "Mega Drive"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "MEGADRIVE");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b); return r < 0 ? -1 : (n + 511) / 512;
}
static void set_load(void) { int n = 0; void *p = card_load("MEGADRIVE", &n); if (p && n >= (int)sizeof set && !memcmp(p, "MDS1", 4)) memcpy(&set, p, sizeof set); free(p); set.layout %= 3; }
static void set_use(void) { video_smooth = set.smooth; video_full = set.full; video_scan = set.scan; md.six = set.six; }
/* what the cartridge or the Mega CD keeps, written two seconds after the last change */
static char keep_file[16]; static u8 *keep_packed, *keep_copy; static int keep_n; static volatile int keep_busy;
static u8 *keep_mem(int *n, int **dirty) { if (md.kind & MD_CD) { *n = 0x2000; *dirty = &cd.bram_dirty; return cd.bram; } *n = md.sram ? (int)(md.sram_end - md.sram_start + 1) : 0; *dirty = &md.sram_dirty; return md.sram; }
static void keep_load(void) {
	int n, size, *dirty; u8 *m = keep_mem(&size, &dirty); u32 h = 2166136261u;
	if (md.kind & MD_CD) strcpy(keep_file, "MEGACD_BRAM");      /* one memory for all discs, as on the console */
	else { for (int i = 0x100; i < 0x200; i++) h = (h ^ md.rom[i]) * 16777619u; snprintf(keep_file, sizeof keep_file, "MD%08lX", (unsigned long)h); }
	if (!m || !size) return;
	u8 *p = card_load(keep_file, &n); if (p && !unpack(p, n, m, size)) printf("MD saved game: loaded\n"); free(p); *dirty = 0;
}
static void *keep_thread(void *a) {
	int n = pack(keep_copy, keep_n, keep_packed, keep_n + 1024), r = n ? card_save(keep_file, md.kind & MD_CD ? "Mega CD" : game[chosen].title, keep_packed, n) : -1;
	if (r < 0) tell(T("No memory card with free space: not saved", "Keine Speicherkarte mit Platz: nicht gesichert")); else tell(T("Saved on the memory card, %d blocks", "Auf der Speicherkarte gesichert, %d Bl\xF6""cke"), r);
	free(keep_copy); free(keep_packed); keep_busy = 0; return NULL;
}
static void keep_frame(void) {
	static int wait; int n, *dirty; u8 *m = keep_mem(&n, &dirty);
	if (*dirty) { *dirty = 0; wait = 120; return; } if (!wait || --wait) return;
	if (keep_busy) { wait = 20; return; } if (!m || !n) return;
	keep_n = n; keep_copy = malloc(n); keep_packed = malloc(n + 1024); if (!keep_copy || !keep_packed) { free(keep_copy); free(keep_packed); return; }
	memcpy(keep_copy, m, n); keep_busy = 1; thd_create(1, keep_thread, NULL);
}
/* ---- saved states: three places in memory, and on the memory card when there is room for it */
#define PLACES 3
static struct { u8 *p; u32 n; } place[PLACES]; static int place_at;
static const char *place_file(void) { static char f[24]; u32 size; sprintf(f, "MQ%08lX%d", (unsigned long)state_game(&size), place_at + 1); return f; }
static void state_keep(void) {
	u32 size, n; state_game(&size); size += size / 128 + 4096; u8 *b = malloc(size); if (!b) { free(place[place_at].p); place[place_at].p = NULL; b = malloc(size); }
	if (!b || !(n = state_save(b, size))) { free(b); tell(T("Not enough memory: not saved", "Zu wenig Speicher: nicht gesichert")); return; }
	u8 *fit = realloc(b, n); free(place[place_at].p); place[place_at].p = fit ? fit : b; place[place_at].n = n; printf("MD state: %lu bytes\n", (unsigned long)n);
	void *old = NULL; int was = 0, blocks = -1; while (keep_busy) thd_sleep(20); maple_device_t *d = n < 100000 ? card_with(place_file(), &old, &was) : NULL;
	if (d && vmufs_free_blocks(d) + (old ? (was + 511) / 512 : 0) >= (int)(n + 640 + 511) / 512) blocks = card_save(place_file(), game[chosen].title, place[place_at].p, n); free(old);
	if (blocks > 0) tell(T("State %d saved, %d blocks of the memory card", "Stand %d gesichert, %d Bl\xF6""cke der Speicherkarte"), place_at + 1, blocks);
	else tell(T("State %d saved until you switch off", "Stand %d gesichert, bis zum Ausschalten"), place_at + 1);
}
static int state_back(void) {
	int n = place[place_at].n; u8 *p = place[place_at].p; while (keep_busy) thd_sleep(20); int own = !p; if (own) p = card_load(place_file(), &n);
	int r = p ? state_load(p, n) : 0; printf("MD state: %s from the %s\n", r ? "loaded" : "not loaded", own ? "card" : "memory"); if (own) free(p);
	if (r) tell(T("State %d loaded", "Stand %d geladen"), place_at + 1); else tell(T("There is no state %d of this game", "Kein Stand %d von diesem Spiel"), place_at + 1); return r;
}
/* ---- controllers */
static cont_state_t *state_of(int n) {
	for (int p = 0; p < 4; p++) { maple_device_t *d = maple_enum_dev(p, 0); if (d && d->info.functions & MAPLE_FUNC_CONTROLLER && !n--) return maple_dev_status(d); } return NULL;
}
#ifdef HANDS
static u32 hands(void) {
	static const struct { const char *n; u32 b; } key[] = { { "a", CONT_A }, { "b", CONT_B }, { "start", CONT_START }, { "up", CONT_DPAD_UP }, { "down", CONT_DPAD_DOWN }, { "left", CONT_DPAD_LEFT }, { "right", CONT_DPAD_RIGHT }, { "menu", CONT_START | 3 << 16 } };
	static u64 t0; u64 now = timer_ms_gettime64(); if (!t0) t0 = now; int t = now - t0;
	for (const char *k = HANDS; *k; ) { char *e; int from = strtol(k, &e, 10); k = e + 1; int m = strcspn(k, " "); if (t >= from && t < from + 120) for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if ((int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) return key[j].b; k += m; while (*k == ' ') k++; }
	return 0;
}
#endif
static u32 held(int n) {
#ifdef HANDS
	if (!n) return hands();
#endif
	cont_state_t *c = state_of(n); if (!c) return 0; u32 b = c->buttons; if (c->ltrig > 90) b |= 1 << 16; if (c->rtrig > 90) b |= 1 << 17;
	if (c->joyx < -64) b |= CONT_DPAD_LEFT; if (c->joyx > 64) b |= CONT_DPAD_RIGHT; if (c->joyy < -64) b |= CONT_DPAD_UP; if (c->joyy > 64) b |= CONT_DPAD_DOWN; return b;
}
static const u16 layouts[3][6] = {                  /* X A B, then Y L R of the Dreamcast */
	{ PAD_A, PAD_B, PAD_C, PAD_Y, PAD_X, PAD_Z },
	{ PAD_B, PAD_A, PAD_C, PAD_Y, PAD_X, PAD_Z },
	{ PAD_A, PAD_C, PAD_B, PAD_Y, PAD_X, PAD_Z },
};
static void pads(void) {
	for (int i = 0; i < 2; i++) {
		u32 h = held(i), b = 0; const u16 *k = layouts[set.layout];
		if (h & CONT_X) b |= k[0]; if (h & CONT_A) b |= k[1]; if (h & CONT_B) b |= k[2]; if (h & CONT_Y) b |= k[3]; if (h & 1 << 16) b |= k[4]; if (h & 1 << 17) b |= k[5]; if (h & CONT_START) b |= PAD_START;
		if (h & CONT_DPAD_UP) b |= PAD_UP; if (h & CONT_DPAD_DOWN) b |= PAD_DOWN; if (h & CONT_DPAD_LEFT) b |= PAD_LEFT; if (h & CONT_DPAD_RIGHT) b |= PAD_RIGHT; md.pad[i] = b;
	}
}
static void scripted(void) {
	static const struct { const char *n; int b; } key[] = { { "start", PAD_START }, { "a", PAD_A }, { "b", PAD_B }, { "c", PAD_C }, { "x", PAD_X }, { "y", PAD_Y }, { "z", PAD_Z }, { "up", PAD_UP }, { "down", PAD_DOWN }, { "left", PAD_LEFT }, { "right", PAD_RIGHT } };
	for (const char *k = KEYS; *k; ) {
		char *e; int from = strtol(k, &e, 10), to = from + 6; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e;
		while (*k && *k != ' ') { int m = strcspn(k, "+ "); if (md.frame >= from && md.frame < to) for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if ((int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) md.pad[0] |= key[j].b; k += m; if (*k == '+') k++; }
		while (*k == ' ') k++;
	}
}
/* ---- menus */
static u32 held_any(void) { return held(0) | held(1) | held(2) | held(3); }
static void wait_release(void) { while (held_any() & (CONT_START | CONT_A | CONT_B)) thd_sleep(10); }
static u32 again_key(void) { static u32 last; static int n; u32 b = held_any(), r = b & ~last; if (b == last && b & 0xF0) { if (++n > 20 && n % 4 == 0) r = b & 0xF0; } else n = 0; last = b; return r; }
/* the list. discs: only those, for a change of the disc. Returns the number or -1 */
static int choose(int discs, int at) {
	static s16 row[GAMES]; int n = 0, pos = 0; for (int i = 0; i < games; i++) if (!discs || game[i].kind & MD_CD) { if (i == at) pos = n; row[n++] = i; }
	if (!discs && n == 1) return row[0];
	for (again_key(); ; ) {
		int top = pos - 6; if (top > n - 13) top = n - 13; if (top < 0) top = 0;
		video_text(60, 24, GOLD, TITLE); if (!n) video_text(60, 80, WHITE, T("There is no game on this disc", "Auf dieser Disc ist kein Spiel"));
		for (int i = 0; i < 13 && top + i < n; i++) { struct Game *g = game + row[top + i]; int y = 66 + i * 28, on = top + i == pos; if (on) video_box(48, y - 2, 544, 28, 0xFF304878); video_text(60, y, on ? WHITE : GREY, g->title); video_text(590 - video_width(kind_name(g->kind)), y, on ? GOLD : 0xFF607090, kind_name(g->kind)); }
		if (n) { char v[40]; sprintf(v, "%d / %d", pos + 1, n); video_text(60, 440, GREY, v); video_text(300, 440, GREY, discs ? T("A: put in   B: back", "A: einlegen   B: zur\xFC""ck") : T("A or Start: play", "A oder Start: spielen")); }
		video_again(); u32 b = again_key(); if (discs && b & CONT_B) { wait_release(); return -1; } if (!n) continue;
		if (b & CONT_DPAD_DOWN) pos = (pos + 1) % n; if (b & CONT_DPAD_UP) pos = (pos + n - 1) % n;
		if (b & CONT_DPAD_RIGHT) pos = pos + 13 < n ? pos + 13 : n - 1; if (b & CONT_DPAD_LEFT) pos = pos > 13 ? pos - 13 : 0;
		if (b & (CONT_A | CONT_START)) { wait_release(); return row[pos]; }
	}
}
static int close_at;                                /* the picture when a changed disc is in */
static void put_in(int g) { char name[16]; strcpy(name, game[g].file); for (char *p = name; *p; p++) *p = toupper((int)*p); drive_insert(name); tell("%s", game[g].title); }
static void menu(void) {
	enum { GO, SAVE, LOAD, DISC, LAYOUT, SIX, SIZE, LOOK, RESET, BACK, ITEMS }; int at = 0, change = 0, leave = 0;
	static const char *const what[3] = { "X A B = A B C", "X A B = B A C", "X A B = A C B" };
	sound_pause(1); if (md.kind & MD_CD) drive_quiet(1); wait_release(); again_key();
	while (!leave) {
		video_text(60, 34, GOLD, TITLE); video_text(340, 34, GREY, game[chosen].title);
		for (int i = 0, y = 90; i < ITEMS; i++, y += 34) {
			char number[40]; const char *n = "", *v = ""; int dim = i == DISC && !(md.kind & MD_CD);
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case SAVE: case LOAD: n = i == SAVE ? T("Save the state", "Stand sichern") : T("Load the state", "Stand laden"); sprintf(number, T("Place %d%s", "Platz %d%s"), place_at + 1, place[place_at].p ? " *" : ""); v = number; break;
			case DISC: n = T("Change the disc", "Disc wechseln"); v = dim ? "" : T("or open the lid", "oder Deckel \xF6""ffnen"); break;
			case LAYOUT: n = T("Buttons", "Tasten"); v = what[set.layout]; break;
			case SIX: n = T("Controller", "Controller"); v = set.six ? T("6 buttons", "6 Tasten") : T("3 buttons", "3 Tasten"); break;
			case SIZE: n = T("Picture", "Bild"); v = set.full ? T("Whole height", "Volle H\xF6he") : T("Two lines each", "Genau doppelt"); break;
			case LOOK: n = T("Dots", "Punkte"); v = set.scan ? T("With scan lines", "Mit Rasterzeilen") : set.smooth ? T("Soft", "Weich") : T("Sharp", "Scharf"); break;
			case RESET: n = T("Reset", "Neu starten"); break;
			case BACK: n = games > 1 ? T("Another game", "Anderes Spiel") : T("Start again", "Von vorn"); break;
			}
			if (i == at) video_box(48, y - 4, 544, 32, 0xFF304878); video_text(60, y, dim ? 0xFF505868 : i == at ? WHITE : GREY, n); video_text(290, y, i == at ? GOLD : GREY, v);
		}
		show_note(); video_again(); u32 b = again_key(); int ok = b & (CONT_A | CONT_DPAD_LEFT | CONT_DPAD_RIGHT), d = b & CONT_DPAD_LEFT ? 2 : 1;
		if (b & CONT_DPAD_DOWN) at = (at + 1) % ITEMS; if (b & CONT_DPAD_UP) at = (at + ITEMS - 1) % ITEMS; if (b & (CONT_B | CONT_START)) leave = 1; if (!ok) continue;
		switch (at) {
		case GO: if (b & CONT_A) leave = 1; break;
		case SAVE: case LOAD: if (!(b & CONT_A)) place_at = (place_at + d) % PLACES; else if (at == SAVE) { video_text(60, 444, GREY, T("Saving ...", "Sichere ...")); video_again(); state_keep(); leave = 1; } else leave = state_back(); break;
		case DISC: if (md.kind & MD_CD && b & CONT_A) { int g = choose(1, chosen); if (g >= 0) { put_in(g); leave = 1; } } break;
		case LAYOUT: set.layout = (set.layout + d) % 3; change = 1; break; case SIX: set.six ^= 1; change = 1; break; case SIZE: set.full ^= 1; change = 1; break;
		case LOOK: { int k = ((set.scan ? 2 : set.smooth) + d) % 3; set.scan = k == 2; set.smooth = k > 0; change = 1; break; }
		case RESET: if (b & CONT_A) { cdisc_patient = 1; md_reset(); cdisc_patient = 0; leave = 1; } break;
		case BACK: if (b & CONT_A) { while (keep_busy) thd_sleep(20); arch_reboot(); } break;
		}
	}
	set_use(); if (change) card_save("MEGADRIVE", T("Settings", "Einstellungen"), &set, sizeof set); wait_release(); if (md.kind & MD_CD) drive_quiet(0); sound_pause(0);
}
#ifdef PROFILE
#ifndef PROFILE_N
#define PROFILE_N 60
#endif
static u16 hits_at[0x8000]; static u16 *hits; static u32 hits_all, hits_jit[2], hits_sh; int m68k_is_code(u32 pc);
static void sample(irq_t c, irq_context_t *x, void *a) { timer_clear(TMU1); u32 pc = (x->pc & 0x1FFFFFFF) - 0x0C010000; hits_all++; if (pc < 0x100000) hits[pc >> 4]++; else { int k = m68k_is_code(x->pc); if (k) hits_jit[k - 1]++; else if (sh2_is_code(x->pc)) { hits_sh++; hits_at[(x->pc - (u32)sh2_code_base()) >> 5 & 0x7FFF]++; } } }
static void profile(void) {
	if (md.frame == PROFILE - PROFILE_N) { hits = calloc(0x10000, 2); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
	if (md.frame != PROFILE) return;
	timer_stop(TMU1); printf("PROF all %lu jit %lu sub %lu sh %lu\n", (unsigned long)hits_all, (unsigned long)hits_jit[0], (unsigned long)hits_jit[1], (unsigned long)hits_sh);
	for (int i = 0; i < 0x10000; i++) if (hits[i] * 8000 > hits_all) printf("PROF %08x %d\n", 0x8C010000 + i * 16, hits[i]);
	for (int i = 0; i < 0x8000; i++) if (hits_at[i] * 400 > hits_all) printf("PROFSH %x %d\n", i * 32, hits_at[i]);
	{ extern void sh2_dump(int, int); int n = 0; for (int i = 0; i < 0x8000 && n < 40; i++) if (hits_at[i] * 60 > hits_all) { sh2_dump(i * 32, 32); n++; } }
	printf("PROF end\n");
}
#endif
#ifdef DISC_TEST                                    /* DISC_TEST=n: puts the other disc in at picture n */
static void disc_test(void) { if (md.frame == DISC_TEST) for (int i = 0; i < games; i++) if (i != chosen && game[i].kind & MD_CD) { put_in(i); break; } }
#endif
int main(void) {
#ifdef STATS
	scif_set_parameters(1562500, 1); scif_init();     /* at the usual 115200 the numbers took 3 % of the time they measure */
#endif
	dbgio_dev_select("scif"); dbglog_set_level(DBG_DEAD);
	flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
	vid_set_mode(DM_640x480, PM_RGB565); make_icon();
	if (video_init() || sound_init()) { printf("MD no memory\n"); return 1; }
	sound_step = 2; set_load(); set_use(); look_for_games(); if ((chosen = choose(0, 0)) < 0) return 1;
	int r = game_load(chosen); if (r) { printf("MD cannot start %d\n", r); for (;;) { const char *t = T("This game cannot be loaded", "Dieses Spiel ist nicht lesbar"); video_text(320 - video_width(t) / 2, 220, WHITE, t); video_again(); if (again_key() & CONT_START) arch_reboot(); } }
	cdisc_patient = 0; keep_load(); printf("MD start %s, %s %s\n", game[chosen].title, kind_name(md.kind), md.pal ? "PAL" : "NTSC");
	u64 due = timer_us_gettime64(), second = due; u32 busy = 0, of = 0; int left_out = 0;
	for (;;) {
		u32 h = held(0) | held(1); if ((h >> 16 & 3) == 3 && h & CONT_START) { menu(); due = timer_us_gettime64(); continue; }
		pads(); if (KEYS[0]) scripted();
#ifdef DISC_TEST
		disc_test();
#endif
		u64 now = timer_us_gettime64(); int step = md.pal ? 20000 : 16683;
		while (now < due) { if (now + 300 < due) thd_pass(); now = timer_us_gettime64(); }      /* not asleep: that can last 10 ms too long */
		s64 late = now - due; static u32 waited; if (late > 0 && late < step * 2) late = late > waited ? late - waited : 0;
		video_waited = 0;
		if (md.kind & MD_32X) {                  /* every second picture is left out first, then the SH-2 get less to do, at last more pictures are left out */
			if (late > step) mars_clock -= late > step * 2 ? 16 : 6; else if (late < step / 2) mars_clock += 3;
			mars_clock = mars_clock < 32 ? 32 : mars_clock > 256 ? 256 : mars_clock;
		}
		md.skip = late > (md.kind & MD_32X ? mars_clock > 250 ? step / 2 : 1000 : step) && left_out < (md.kind & MD_32X && (late < step * 4 || mars_clock > 100) ? 1 : late > step * 7 ? 5 : 3); left_out = md.skip ? left_out + 1 : 0; if (late > 200000) due = now - 200000; due += step;
		md_frame(); sound_frame(sound_end());
		if (!md.skip) { show_note(); video_game(); }
		waited = video_waited; keep_frame(); busy += timer_us_gettime64() - now;
#ifdef PROFILE
		profile();
#endif
#ifdef STATS
		if (++of == 60) {
			u64 t = timer_us_gettime64(); static struct M68kJitStats was[2]; struct M68kJitStats *a = m68k_stats, *b = was;
			printf("MD %d: %lu ms for 60, busy %lu, shown %lu, video %lu ms, sets %lu slow %lu, blocks %d %d, flushes %d %d, single %d %d, enters %d %d, sound late %d lead %d, waits %u errors %u, pc %06lx %06lx\n", md.frame, (unsigned long)(t - second) / 1000, (unsigned long)busy / 1000,
				(unsigned long)video_stats.shown, (unsigned long)video_stats.us / 1000, (unsigned long)video_stats.sets, (unsigned long)video_stats.slow, a[0].blocks - b[0].blocks, a[1].blocks - b[1].blocks, a[0].flushes, a[1].flushes,
				a[0].interpreted - b[0].interpreted, a[1].interpreted - b[1].interpreted, a[0].enters - b[0].enters, a[1].enters - b[1].enters, sound_stats.late, sound_stats.lead, drive_stats.waits, drive_stats.errors, (unsigned long)m68k_pc(&cpu_main), (unsigned long)m68k_pc(&cpu_sub));
			if (md.kind & MD_32X) { static struct Sh2JitStats w; struct Sh2JitStats *q = &sh2_stats; extern char *mars_trace(void); printf("MARS clock %d blocks %d flushes %d killed %d stepped %d enters %d idle %d\n%s\n", mars_clock, q->blocks - w.blocks, q->flushes, q->killed - w.killed, q->stepped - w.stepped, q->enters - w.enters, q->idle - w.idle, md.frame % 600 ? "" : mars_trace()); w = *q; }
			memcpy(was, a, sizeof was); memset(&video_stats, 0, sizeof video_stats); second = t; of = 0; busy = 0;
		}
#endif
	}
}
