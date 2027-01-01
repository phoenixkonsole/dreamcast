/* Neo Geo on the Dreamcast: start, choice of the game, change of the disc, controllers, menu, memory cards.
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <kos.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <dc/flashrom.h>
#include <arch/timer.h>
#include <dirent.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "dc.h"
#include "m68kjit.h"
#include "c68k/c68k.h"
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
#define MARK  0xFF304878

/* ---- messages */
static char note[48]; static u64 note_until;
static void tell(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("NEO %s\n", note); }
static void middle(int y, u32 c, const char *t) { video_text(160 - video_text_width(t) / 2, y, c, t); }
static void credit(void) { middle(208, GOLD, "Dreamcast Port by Pascal Papara"); }
static void show_note(void) { if (timer_ms_gettime64() >= note_until) return; int w = video_text_width(note); video_box(160 - w / 2 - 6, 208, w + 12, 20, 0xC0101828); middle(210, WHITE, note); }
void neo_say(const char *f, ...) {
#ifdef STATS
	static int n; if (n++ > 200) return; va_list a; va_start(a, f); printf("NEO "); vprintf(f, a); va_end(a);
#endif
}
static void stop(const char *t) { printf("NEO stop: %s\n", t); for (;;) { middle(110, WHITE, t); video_again(); vid_waitvbl(); } }

static struct Game { char file[24], title[48]; } *game; static int games, chosen;
static u64 last_picture; static int loads;
void loading(u32 done, u32 all) {
	u64 now = timer_ms_gettime64(); if (!all) { sound_pause(1); loads = 1; } if (now - last_picture < (all ? 60 : 300) || !video_idle()) return; last_picture = now;
	middle(90, WHITE, neo.title[0] ? neo.title : game[chosen].title);
	credit(); if (all) { video_box(60, 118, 200, 6, 0xFF283858); video_box(60, 118, 200.f * done / all, 6, GOLD); } else middle(118, GOLD, T("Loading", "L\xE4""dt"));
	video_again();
}

/* ---- games on the disc: GAMEnnn.NGO, their titles in GAMES.LST; or the disc is one of the Neo Geo CD itself */
#define GAMES 400
static int original;
static void look_for_games(void) {
	if (!game) game = malloc(GAMES * sizeof *game); games = chosen = 0; memset(game, 0, GAMES * sizeof *game);
	if ((original = disc_original(game[0].title))) { games = 1; return; }
	DIR *d = opendir("/cd"); struct dirent *e;
	while (d && games < GAMES && (e = readdir(d))) {
		const char *p = strrchr(e->d_name, '.'); if (!p || strcasecmp(p, ".ngo") || strlen(e->d_name) > 23) continue;
		strcpy(game[games].file, e->d_name); snprintf(game[games].title, 48, "%.*s", (int)(p - e->d_name), e->d_name); games++;
	}
	if (d) closedir(d);
	FILE *f = fopen("/cd/games.lst", "r"); char line[128];
	while (f && fgets(line, sizeof line, f)) {
		char *b = strchr(line, '|'); if (!b) continue; *b++ = 0; b[strcspn(b, "\r\n")] = 0;
		for (int i = 0; i < games; i++) if (!strcasecmp(game[i].file, line)) snprintf(game[i].title, 48, "%.36s", b);
	}
	if (f) fclose(f);
	for (int i = 1; i < games; i++) for (int k = i; k && strcasecmp(game[k].title, game[k - 1].title) < 0; k--) { struct Game t = game[k]; game[k] = game[k - 1]; game[k - 1] = t; }
}

/* ---- settings: country 1 America, 2 Europe, 0 Japan */
static struct { char id[4]; u8 layout, country, arcade, unused; } set = { "NGA1", 0, 1, 0, 0 };

/* ---- memory cards */
static u8 icon[512]; static const u16 icon_pal[4] = { 0x0000, 0xFC22, 0xFFFF, 0xF24B };
static void make_icon(void) {                       /* a card with an N */
	memset(icon, 0, sizeof icon);
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
		int c = 0; if (x > 3 && x < 28 && y > 1 && y < 30) c = 3; if (c && y > 6 && y < 24) { if ((x > 7 && x < 12) || (x > 19 && x < 24)) c = 2; else if (x > 11 && x < 20 && abs(y - 7 - (x - 11) * 2) < 4) c = 1; }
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
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "Neo Geo"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "NEOGEODC");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b); return r < 0 ? -1 : (n + 511) / 512;
}
static void set_load(void) { int n = 0; void *p = card_load("NEOGEODC", &n); if (p && n >= (int)sizeof set && !memcmp(p, "NGA1", 4)) memcpy(&set, p, sizeof set); free(p); set.layout %= 3; set.country %= 3; set.arcade &= 1; }
static void set_save(void) { card_save("NEOGEODC", T("Settings", "Einstellungen"), &set, sizeof set); }
/* the memory card of the Neo Geo, one for each game; written on the side, two seconds after the last change */
static const char *file_of(void) { static char f[16]; u32 h = 2166136261u ^ neo.ngh; for (const char *p = neo.title; *p; p++) h = (h ^ (u8)*p) * 16777619u; snprintf(f, sizeof f, "NG%08lX", (unsigned long)h); return f; }
static u8 *keep_copy, *keep_packed; static char keep_file[16], keep_title[48]; static volatile int keep_busy;
static void keep_load(void) {
	int n; memset(neo.card, 0, sizeof neo.card); u8 *p = card_load(file_of(), &n); if (p && !unpack(p, n, neo.card, sizeof neo.card)) printf("NEO card: loaded\n"); free(p); neo.card_dirty = 0;
}
static void *keep_thread(void *a) {
	int n = pack(keep_copy, sizeof neo.card, keep_packed, sizeof neo.card + 512), r = n ? card_save(keep_file, keep_title, keep_packed, n) : -1;
	if (r < 0) tell(T("No memory card with free space", "Keine Speicherkarte mit Platz")); else tell(T("Saved, %d blocks", "Gesichert, %d Bl\xF6""cke"), r);
	free(keep_copy); free(keep_packed); keep_busy = 0; return NULL;
}
static void keep_now(void) {
	keep_copy = malloc(sizeof neo.card); keep_packed = malloc(sizeof neo.card + 512); if (!keep_copy || !keep_packed) { free(keep_copy); free(keep_packed); return; }
	memcpy(keep_copy, neo.card, sizeof neo.card); strcpy(keep_file, file_of()); strcpy(keep_title, neo.title); keep_busy = 1; if (!thd_create(1, keep_thread, NULL)) keep_thread(NULL);
}
static int keep_quiet;
static void keep_frame(void) {
	if (neo.card_dirty) { neo.card_dirty = 0; keep_quiet = 120; return; } if (!keep_quiet || --keep_quiet) return;
	if (keep_busy) keep_quiet = 20; else keep_now();
}

/* ---- controllers */
static maple_device_t *pad_at(int port) { maple_device_t *d = maple_enum_dev(port, 0); return d && d->info.functions & MAPLE_FUNC_CONTROLLER ? d : NULL; }
static u32 held(int player) {                       /* the first controllers that are there play, wherever they are */
	int port = 0; for (int n = -1; port < 4; port++) if (pad_at(port) && ++n == player) break; if (port == 4) return 0;
	cont_state_t *c = maple_dev_status(pad_at(port)); if (!c) return 0; u32 b = c->buttons; if (c->ltrig > 90) b |= 1 << 16; if (c->rtrig > 90) b |= 1 << 17;
	if (c->joyx < -50) b |= CONT_DPAD_LEFT; if (c->joyx > 50) b |= CONT_DPAD_RIGHT; if (c->joyy < -50) b |= CONT_DPAD_UP; if (c->joyy > 50) b |= CONT_DPAD_DOWN; return b;
}
static const u8 layouts[3][6] = {                   /* A B X Y L R of the Dreamcast */
	{ BTN_A, BTN_B, BTN_C, BTN_D, BTN_A | BTN_B, BTN_C | BTN_D },
	{ BTN_B, BTN_D, BTN_A, BTN_C, BTN_A | BTN_B, BTN_C | BTN_D },       /* fists left, feet right, as on many sticks */
	{ BTN_A, BTN_B, BTN_D, BTN_C, BTN_D, BTN_C },
};
static void pads(void) {
	neo.start = 0;
	for (int i = 0; i < 2; i++) {
		static const u32 from[6] = { CONT_A, CONT_B, CONT_X, CONT_Y, 1 << 16, 1 << 17 }; u32 h = held(i), b = 0;
		if (h & CONT_DPAD_UP) b |= UP; else if (h & CONT_DPAD_DOWN) b |= DOWN; if (h & CONT_DPAD_LEFT) b |= LEFT; else if (h & CONT_DPAD_RIGHT) b |= RIGHT;
		for (int k = 0; k < 6; k++) if (h & from[k]) b |= layouts[set.layout][k];
		if (h & CONT_START) neo.start |= h & 1 << 16 ? SELECT1 << 2 * i : START1 << 2 * i;       /* L and start: select */
		neo.pad[i] = b;
	}
}
static int menu_asked; static char keys[600] = KEYS;                       /* or, for tests made with STATS, the file KEYS.TXT of the disc */
static void scripted(void) {                        /* as in host.c: "200:s,210:,400:a" */
	static u8 pad, start; const char *k = keys;
	while (k) {
		if (strtoul(k, NULL, 10) == neo.frame) { pad = start = 0; for (const char *p = strchr(k, ':') + 1; *p && *p != ','; p++) { const char *q = strchr("udlrabcx", *p); if (q) pad |= 1 << (q - "udlrabcx"); if (*p == 's') start |= 1; if (*p == 'e') start |= 2; if (*p == 'm') menu_asked = 1; } }
		k = strchr(k, ','); if (k) k++;
	}
	neo.pad[0] |= pad; neo.start |= start;
}

/* ---- menus */
static char menu_keys[64]; static int menu_asked;     /* for tests, the second line of KEYS.TXT: one key each half second */
static u32 held_any(void) {
	u32 b = held(0) | held(1) | held(2) | held(3); static u32 at, quiet; if (!menu_keys[0]) return b;
	static u64 since; u64 now = timer_ms_gettime64(); if (now - since < 500) return now - since < 100 ? b | quiet : b;
	since = now; quiet = 0; switch (menu_keys[at] ? menu_keys[at++] : 0) { case 'u': quiet = CONT_DPAD_UP; break; case 'd': quiet = CONT_DPAD_DOWN; break; case 'r': quiet = CONT_DPAD_RIGHT; break; case 'a': quiet = CONT_A; break; case 'b': quiet = CONT_B; break; case 'y': quiet = CONT_Y; break; }
	return b | quiet;
}
static void wait_release(void) { while (held_any() & (CONT_START | CONT_A | CONT_B)) thd_sleep(10); }
static u32 again_key(void) { static u32 last; static int n; u32 b = held_any(), r = b & ~last; if (b == last && b & 0xF0) { if (++n > 20 && n % 4 == 0) r = b & 0xF0; } else n = 0; last = b; return r; }
/* another disc: one of the creator with more games, or a Neo Geo CD */
static void change_disc(void) {
	for (int was_open = 0, wait = 0; ; ) {
		int s = disc_drive(); if (s == 1) was_open = 1;
		middle(60, GOLD, "NEO GEO"); middle(96, WHITE, s == 1 ? T("Put in a disc and close the lid", "Disc einlegen, Deckel schliessen") : was_open ? T("Reading the disc", "Lese die Disc") : T("Open the lid", "\xD6""ffne den Deckel"));
		middle(128, GREY, T("Neo Geo CD or a disc of the creator", "Neo Geo CD oder Disc vom Creator")); if (!was_open) middle(180, GREY, T("B: back", "B: zur\xFC""ck"));
		credit(); video_again(); if (!was_open && again_key() & CONT_B) { wait_release(); return; }
		if (was_open && !s && ++wait > 60) { disc_changed(); look_for_games(); return; } if (s) wait = 0;
	}
}
static void choose(void) {
	enum { ROWS = 8 }; again_key(); if (games == 1) { chosen = 0; return; }
	for (;;) {
		int top = chosen - ROWS / 2; if (top > games - ROWS) top = games - ROWS; if (top < 0) top = 0;
		video_text(16, 12, GOLD, "NEO GEO"); video_text(88, 12, GREY, games ? T("Choose a game", "Spiel ausw\xE4hlen") : T("No game on this disc", "Kein Spiel auf der Disc"));
		for (int i = 0; i < ROWS && top + i < games; i++) { int y = 36 + i * 19; if (top + i == chosen) video_box(8, y - 1, 304, 18, MARK); video_text(16, y, top + i == chosen ? WHITE : GREY, game[top + i].title); }
		credit(); video_text(16, 188, GREY, games ? T("A: play   Y: change the disc", "A: spielen   Y: Disc wechseln") : T("Y: change the disc", "Y: Disc wechseln"));
		video_again(); u32 b = again_key(); if (b & CONT_Y) { change_disc(); if (games == 1) return; continue; } if (!games) continue;
		if (b & CONT_DPAD_DOWN) chosen = (chosen + 1) % games; if (b & CONT_DPAD_UP) chosen = (chosen + games - 1) % games;
		if (b & CONT_DPAD_RIGHT) chosen = chosen + ROWS < games ? chosen + ROWS : games - 1; if (b & CONT_DPAD_LEFT) chosen = chosen > ROWS ? chosen - ROWS : 0;
		if (b & (CONT_A | CONT_START)) break;
	}
	wait_release();
}
enum { STAY, RESTART, OTHER, DISC };
static int menu(void) {
	enum { GO, LAYOUT, COUNTRY, ARCADE, BEGIN, GAME, CHANGE, ITEMS }; int at = 0, change = 0, leave = 0, what = STAY;
	static const char *const keys[3] = { "A B X Y = A B C D", "X A Y B = A B C D", "A B Y X = A B C D" };
	static const char *const country[3][2] = { { "Japan", "Japan" }, { "America", "Amerika" }, { "Europe", "Europa" } };
	sound_pause(1); if (neo.cd) cdda_pause(); wait_release(); again_key();
	while (!leave) {
		video_text(16, 14, GOLD, "NEO GEO"); video_text(88, 14, GREY, neo.title);
		for (int i = 0, y = 40; i < ITEMS; i++, y += 20) {
			const char *n = "", *v = "";
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case LAYOUT: n = T("Buttons", "Tasten"); v = keys[set.layout]; break;
			case COUNTRY: n = T("Country", "Land"); v = country[set.country][german]; break;
			case ARCADE: n = T("Console", "Ger\xE4t"); v = neo.cd ? "Neo Geo CD" : set.arcade ? T("Arcade (MVS)", "Automat (MVS)") : T("Home (AES)", "Heim (AES)"); break;
			case BEGIN: n = T("Start again", "Neu starten"); break;
			case GAME: n = T("Another game", "Anderes Spiel"); v = games > 1 ? "" : "-"; break;
			case CHANGE: n = T("Change the disc", "Disc wechseln"); break;
			}
			if (i == at) video_box(8, y - 2, 304, 19, MARK); video_text(16, y, i == at ? WHITE : GREY, n); video_text(136, y, i == at ? GOLD : GREY, v);
		}
		credit(); video_text(16, 188, GREY, T("Country, console: after a new start", "Land, Ger\xE4t: nach neuem Start"));
		show_note(); video_again(); u32 b = again_key(); int ok = b & (CONT_A | CONT_DPAD_LEFT | CONT_DPAD_RIGHT), d = b & CONT_DPAD_LEFT ? 2 : 1;
		if (b & CONT_DPAD_DOWN) at = (at + 1) % ITEMS; if (b & CONT_DPAD_UP) at = (at + ITEMS - 1) % ITEMS; if (b & (CONT_B | CONT_START)) leave = 1; if (!ok) continue;
		switch (at) {
		case GO: if (b & CONT_A) leave = 1; break; case LAYOUT: set.layout = (set.layout + d) % 3; change = 1; break; case COUNTRY: set.country = (set.country + d) % 3; change = 1; break;
		case ARCADE: if (!neo.cd) { set.arcade ^= 1; change = 1; } break;
		case BEGIN: if (b & CONT_A) { what = RESTART; leave = 1; } break; case GAME: if (b & CONT_A && games > 1) { what = OTHER; leave = 1; } break; case CHANGE: if (b & CONT_A) { what = DISC; leave = 1; } break;
		}
	}
	if (change) set_save(); wait_release(); if (what == STAY) { sound_pause(0); if (neo.cd) cdda_resume(); }
	else { while (keep_busy) thd_sleep(20); if (keep_quiet || neo.card_dirty) { keep_quiet = neo.card_dirty = 0; keep_now(); while (keep_busy) thd_sleep(20); } }
	return what;
}

#ifdef PROFILE
#ifndef PROFILE_N
#define PROFILE_N 240
#endif
/* PROFILE=n: where the program is, 4000 times a second, the last PROFILE_N pictures before n; tests/profile.py puts names to it */
static u16 *hits; static u32 hits_all, hits_jit; u32 m68k_code_from(void);
static void sample(irq_t c, irq_context_t *x, void *a) { timer_clear(TMU1); u32 pc = (x->pc & 0x1FFFFFFF) - 0x0C010000; hits_all++; if ((x->pc & 0x1FFFFFFF) - (m68k_code_from() & 0x1FFFFFFF) < 0x300000) hits_jit++; else if (pc < 0x100000) hits[pc >> 4]++; }
static void profile(void) {
	if (neo.frame == PROFILE - PROFILE_N) { hits = calloc(0x10000, 2); if (!hits) { printf("PROF no memory\n"); return; } irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
	if (neo.frame != PROFILE || !hits) return;
	timer_stop(TMU1); printf("PROF all %lu jit %lu\n", (unsigned long)hits_all, (unsigned long)hits_jit);
	for (int i = 0; i < 0x10000; i++) if (hits[i] * 4000 > hits_all) printf("PROF %08x %d\n", 0x8C010000 + i * 16, hits[i]);
	printf("PROF end\n");
}
#endif

/* Only KallistiOS asks for it, for terminals nobody opens here. The real one takes many KB, and the memory is short */
int sscanf(const char *s, const char *f, ...) { (void)s; (void)f; return 0; }
#ifdef INTERPRETER
int cpu_run(int n) { return C68k_Exec(&C68K, n); }
#else
int cpu_run(int n) { return m68k_run(n); }
#endif

static void game_start(void) {
	neo.title[0] = 0;
	neo.country = set.country; memset(neo.ram, 0, RAM_SIZE); neo.prog = NULL; neo.prog_size = 0; neo.frame = 0;
	if (original ? disc_open_original() : disc_open(game[chosen].file)) stop(T("This game cannot be read", "Das Spiel ist nicht lesbar"));
	if (original) strcpy(neo.title, game[0].title); neo.mvs = !neo.cd && set.arcade;
	if (disc_load() || video_game() || disc_fill(96 << 10)) stop(T("The memory is too small for it", "Der Speicher reicht nicht"));
	if (neo_arcade_only()) neo.mvs = 1;
	neo.sram = neo.mvs ? calloc(1, 0x10000) : NULL;
	keep_load(); neo_init();
#ifndef INTERPRETER
	if (mallinfo().fordblks + 0x8D000000 - (u32)sbrk(0) > 7 << 20) m68k_room(1);
	m68k_flush();
#endif
	neo_reset(); sound_pause(0);
	printf("NEO start: %s, %lu KB left\n", neo.title, (unsigned long)(mallinfo().fordblks + 0x8D000000 - (u32)sbrk(0) - 65536) >> 10);
}
static void game_end(void) { sound_pause(1); if (neo.cd) cdda_pause(); free(neo.sram); neo.sram = NULL; video_game_end(); disc_end();
#ifndef INTERPRETER
	m68k_room(0); m68k_flush();
#endif
}

/* one picture of the Neo Geo for each of the screen */
static volatile u32 screens; static semaphore_t screen;
static void new_screen(uint32_t code, void *data) { screens++; sem_signal(&screen); }
#ifdef STATS
/* says where the program is when no picture comes for some seconds */
static kthread_t *first_thread;
static void *watch(void *x) {
	int was = -1, times = 0;
	for (;;) {
		thd_sleep(3000); if ((int)neo.frame != was) { was = neo.frame; times = 0; continue; }
		if (times++ < 6) { irq_context_t *c = &first_thread->context; printf("NEO stands still: frame %d line %d at %08lx from %08lx, r0-r15", was, (int)neo.line, (unsigned long)c->pc, (unsigned long)c->pr); for (int i = 0; i < 16; i++) printf(" %lx", (unsigned long)c->r[i]); printf("\n"); }
	}
	return x;
}
#endif
int main(void) {
#ifdef STATS
	first_thread = thd_current; thd_create(1, watch, NULL);
#endif
	sem_init(&screen, 0);
	dbgio_dev_select("scif"); dbglog_set_level(DBG_DEAD);
	flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
	neo.ram = memalign(32, RAM_SIZE); make_icon();
	if (!neo.ram || video_init() || sound_init() || disc_init()) { printf("NEO no memory\n"); return 1; }
#ifndef INTERPRETER
	if (!m68k_init()) stop("no memory");      /* before the rest of the memory is filled with the game */
#endif
#ifdef STATS
	{ FILE *f = fopen("/cd/keys.txt", "r"); if (f) { if (fgets(keys, sizeof keys, f)) keys[strcspn(keys, "\r\n")] = 0; if (fgets(menu_keys, sizeof menu_keys, f)) menu_keys[strcspn(menu_keys, "\r\n")] = 0; fclose(f); } }
#endif
	set_load(); look_for_games(); while (choose(), !games) ; game_start();
	vblank_handler_add(new_screen, NULL); u32 due = screens; u64 second = timer_us_gettime64(), busy = 0, longest = 0; u32 of = 0, left_out = 0, held_up = 0, was_held = 0; int skipped = 0;
	for (;;) {
		int asked = 0; for (int i = 0; i < 2; i++) { u32 b = held(i); asked |= b >> 16 == 3 && b & CONT_START; }
		asked |= menu_asked; menu_asked = 0;
		int what = asked ? menu() : STAY;
		if (what) { game_end(); if (what == OTHER) choose(); if (what == DISC) { change_disc(); while (choose(), !games) ; } game_start(); }
		if (asked) { due = screens; memset(&video_stats, 0, sizeof video_stats); was_held = 0; of = 0; busy = longest = 0; left_out = 0; second = timer_us_gettime64(); }
		pads(); if (keys[0]) scripted();
		/* behind: the machine goes on, pictures are left out, at most two one after another */
		static int ahead;                       /* a picture took too long not long ago: for some time one is made in advance */
		while ((s32)(screens - due) < (ahead ? -1 : 0)) { sem_wait_timed(&screen, 50); }
		u64 now = timer_us_gettime64(); s32 late = screens - due; neo.skip = late > 0 && skipped < 2; if (late > 0) ahead = 180; else if (ahead) ahead--; skipped = neo.skip ? skipped + 1 : 0; left_out += neo.skip; if (late > 6) due = screens - 6; due++;
		if (!neo.skip) show_note();
		disc_frame(); neo_frame(); keep_frame(); { u64 t = timer_us_gettime64() - now; busy += t; if (t > longest) longest = t; }
		left_out += video_stats.held - was_held; was_held = video_stats.held;
		/* another scene of a game that is larger than the memory: the machine stands still until its graphics have come from the disc,
		 * if that takes longer than the last picture may stay */
		if (disc_pending() > 6 && !video_holds()) { sound_pause(1); loads = 1; for (int i = 0; i < 400 && disc_pending(); i++) thd_sleep(5); held_up++; }
		if (loads) { loads = 0; sound_pause(0); due = screens; }
#ifdef PROFILE
		profile();
#endif
#ifdef STATS
		if (++of == 60) {
			static struct NeoStats was; static __typeof__(m68k_stats) jwas; static u32 dr, dw, sl; u64 t = timer_us_gettime64();
			if (STATS + 0 < 2)                       /* the long line takes so much time that a picture is left out */
				printf("NEO %lu: %lu %lu %lu %lu %lu %lu %d held %lu\n", (unsigned long)neo.frame, (unsigned long)(t - second) / 1000, (unsigned long)(busy - video_stats.us_wait) / 1000, (unsigned long)longest / 1000, (unsigned long)left_out, (unsigned long)(video_stats.missing + video_stats.dropped), (unsigned long)(neo_stats.bands - was.bands), sound_late - (int)sl, (unsigned long)held_up);
			else printf("NEO %lu: %lu ms for 60, busy %lu worst %lu wait %lu draw %lu, left out %lu, tiles %lu letters %lu headers %lu more %lu loads %lu missing %lu, bands %lu pal %lu, blocks %lu flushes %lu interpreted %lu enters %lu waits %lu, sound late %d lead %d, disc %lu %lu, pc %06lx\n",
			       (unsigned long)neo.frame, (unsigned long)(t - second) / 1000, (unsigned long)busy / 1000, (unsigned long)longest / 1000, (unsigned long)video_stats.us_wait / 1000, (unsigned long)video_stats.us_draw / 1000, (unsigned long)left_out,
			       (unsigned long)video_stats.tiles / 60, (unsigned long)video_stats.letters / 60, (unsigned long)video_stats.headers / 60, (unsigned long)video_stats.more_colours, (unsigned long)video_stats.loads, (unsigned long)video_stats.missing,
			       (unsigned long)(neo_stats.bands - was.bands), (unsigned long)(neo_stats.pal - was.pal), (unsigned long)(m68k_stats.blocks - jwas.blocks), (unsigned long)(m68k_stats.flushes - jwas.flushes), (unsigned long)(m68k_stats.interpreted - jwas.interpreted), (unsigned long)(m68k_stats.enters - jwas.enters), (unsigned long)(m68k_stats.waits - jwas.waits),
			       sound_late - (int)sl, sound_lead, (unsigned long)(disc_reads - dr), (unsigned long)(disc_waits - dw), (unsigned long)(C68K.PC - C68K.BasePC));
			was = neo_stats; jwas = m68k_stats; dr = disc_reads; dw = disc_waits; sl = sound_late; memset(&video_stats, 0, sizeof video_stats); was_held = 0; second = t; of = 0; busy = longest = 0; left_out = 0;
		}
#endif
	}
}
