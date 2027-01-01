/* The Atari Jaguar on the Dreamcast: start, choice of the game, controllers, menu, discs, memory cards. (c) 2026 Pascal Papara. GPL v3 or later.
 *
 * For tests: KEYS="60:a 300:pause,b" presses buttons of the Jaguar by the picture, STATS=1 prints what a second costs, PROFILE=n where the
 * time goes, TOUR=n runs all games of the disc one after the other for n pictures each. */
#include <kos.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <dc/flashrom.h>
#include <dc/scif.h>
#include <malloc.h>
#include <stdlib.h>
#include "dc.h"
#ifndef KEYS
#define KEYS ""
#endif
KOS_INIT_FLAGS(INIT_DEFAULT);
#ifdef JIT
void risc_jit_reset(void);
#endif

static int german;
#define T(en, de) (german ? de : en)
#define WHITE 0xFFFFFFFF
#define GREY  0xFFA8A0A8
#define RED   0xFFFF5040
#define MARK  0xC0701818

/* ---- a message for some seconds, over the picture */
static char note[80]; static u64 note_until;
static void tell(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 3000; printf("JAG %s\n", note); }
static void show_note(void) { if (timer_ms_gettime64() >= note_until) return; int w = video_text_width(note); video_box(320 - w / 2 - 12, 436, w + 24, 32, 0xC0181018); video_text(320 - w / 2, 440, WHITE, note); }
static void middle(int y, u32 c, const char *s) { video_text(320 - video_text_width(s) / 2, y, c, s); }
static const char port_by[] = "Dreamcast Port by Pascal Papara";

/* ---- settings */
enum { LAYOUTS = 4 };
static struct { char id[4]; u8 smooth, square, layout, extra; } set = { "JAG1", 1, 0, 0, PAD_0 };
static const u8 layout[LAYOUTS][4] = {       /* A B X Y of the Dreamcast */
	{ PAD_B, PAD_A, PAD_C, PAD_OPTION }, { PAD_A, PAD_B, PAD_C, PAD_OPTION }, { PAD_C, PAD_B, PAD_A, PAD_OPTION }, { PAD_B, PAD_C, PAD_A, PAD_OPTION } };
static const char pad_name[][7] = { "", "", "", "", "7", "4", "1", "*", "8", "5", "2", "0", "9", "6", "3", "#", "A", "B", "C", "Option", "Pause" };
static const u8 pad_keys[12] = { PAD_1, PAD_2, PAD_3, PAD_4, PAD_5, PAD_6, PAD_7, PAD_8, PAD_9, PAD_STAR, PAD_0, PAD_HASH };

/* ---- memory cards */
static u8 icon[512]; static const u16 icon_pal[4] = { 0x0000, 0xFD22, 0xFFFF, 0xF611 };
static void make_icon(void) {                /* a claw mark: three stripes */
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
		int c = 0; for (int k = 0; k < 3; k++) { int m = 24 - y / 2 - (1 - k) * 9 + 1, w = 3 - abs(y - 16) / 6; if (y > 2 && y < 29 && abs(x - m + 1) < w) c = abs(x - m + 1) < w - 1 ? 1 : 3; }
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
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "Atari Jaguar"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "JAGUARDC");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b); return r < 0 ? -1 : (n + 511) / 512;
}
static void set_load(void) { int n = 0; void *p = card_load("JAGUAR_SET", &n); if (p && n >= (int)sizeof set && !memcmp(p, "JAG1", 4)) memcpy(&set, p, sizeof set); free(p); set.layout %= LAYOUTS; if (set.extra < 4 || set.extra > PAD_PAUSE) set.extra = PAD_0; }
static void set_save(void) { card_save("JAGUAR_SET", T("Settings", "Einstellungen"), &set, sizeof set); }
/* what the module keeps: 128 bytes, written on the side a second after the last change */
static u16 keep[64]; static char keep_file[16], keep_title[48]; static volatile int keep_busy;
static void *keep_thread(void *a) {
	int r = card_save(keep_file, keep_title, keep, sizeof keep);
	if (r < 0) tell(T("No memory card with free space: not saved", "Keine Speicherkarte mit Platz: nicht gesichert")); else tell(T("Saved on the memory card", "Auf der Speicherkarte gesichert"));
	keep_busy = 0; return NULL;
}
static void keep_load(u32 sum, const char *title) {
	int n = 0; snprintf(keep_file, sizeof keep_file, "JG%08lX", (unsigned long)sum); snprintf(keep_title, sizeof keep_title, "%s", title);
	memset(eeprom, 0xFF, sizeof eeprom); u8 *p = card_load(keep_file, &n); if (p && n == sizeof eeprom) memcpy(eeprom, p, n); free(p); eeprom_changed = 0;
}
static void keep_frame(void) {
	static int quiet;
	if (eeprom_changed) { eeprom_changed = 0; quiet = 60; return; }
	if (!quiet || --quiet) return;
	if (keep_busy) { quiet = 20; return; }
	memcpy(keep, eeprom, sizeof keep); keep_busy = 1; thd_create(1, keep_thread, NULL);
}

/* ---- the state of the game: one in the memory, and on a memory card if it is small enough */
static u32 file_sum; static int on_cd;
static struct { u8 *p; u32 size, game; int busy; } kept; static char kept_file[16], kept_title[48]; static volatile int kept_done;
static u32 state_game(void) { return on_cd ? 0 : file_sum; }      /* of a CD, state_load looks itself */
static void *kept_thread(void *a) {
	kept_done = card_save(kept_file, kept_title, kept.p, kept.size); kept.busy = 0; return NULL;
}
static void kept_frame(void) {               /* what the thread has to tell */
	static int was; if (was && !kept.busy) { if (kept_done < 0) tell(T("Kept in the memory only: the card is missing or full", "Nur im Speicher: Karte fehlt oder ist voll")); else tell(T("State on the memory card, %d blocks", "Spielstand auf der Karte, %d Bl\xF6""cke"), (int)kept_done); } was = kept.busy;
}
static void kept_save(void) {
	static const u32 sizes[] = { 1 << 20, 400 << 10, 150 << 10 }; u32 n = 0;
	if (kept.busy) { tell(T("The card is still being written", "Die Karte wird noch beschrieben")); return; }
	free(kept.p); kept.p = NULL; kept.size = 0;
	for (int i = 0; i < 3 && !n; i++) { if (!(kept.p = malloc(sizes[i]))) continue; n = state_save(kept.p, sizes[i], state_game()); if (!n) { free(kept.p); kept.p = NULL; if (!i) break; } }
	if (!n) { tell(T("Too much for a state of this game", "Zu gro\xDF f\xFCr einen Spielstand")); return; }
	u8 *q = realloc(kept.p, n); if (q) kept.p = q; kept.size = n; kept.game = file_sum;
	if (n > 190 * 512 - 1024) { tell(T("State kept until power off (%d KB)", "Spielstand bis zum Ausschalten (%d KB)"), (int)(n >> 10)); return; }
	snprintf(kept_file, sizeof kept_file, "JS%08lX", (unsigned long)file_sum); snprintf(kept_title, sizeof kept_title, "%s: %s", T("State", "Stand"), keep_title);
	tell(T("State kept, writing the card ...", "Gesichert, schreibe auf die Karte ...")); kept.busy = 1; thd_create(1, kept_thread, NULL);
}
static int kept_load(void) {
	int r = 1, n = 0;
	if (kept.p && kept.game == file_sum) r = state_load(kept.p, kept.size, state_game());
	else if (!kept.busy) { char name[16]; snprintf(name, sizeof name, "JS%08lX", (unsigned long)file_sum); u8 *p = card_load(name, &n); if (p) r = state_load(p, n, state_game()); else { tell(T("There is no state of this game", "Von diesem Spiel gibt es keinen Stand")); return 0; } free(p); }
	if (r) tell(r == 2 ? T("Put in the CD it was made with", "Bitte die CD von damals einlegen") : r == 3 ? T("Not enough memory", "Zu wenig Speicher") : T("This state does not fit", "Dieser Spielstand passt nicht"));
	else tell(T("State loaded", "Spielstand geladen"));
	return !r;
}

/* ---- controllers */
#define TRIG_L (1 << 16)
#define TRIG_R (1 << 17)
static u32 held(int port) {                  /* triggers and stick as buttons */
	maple_device_t *d = maple_enum_type(port, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? maple_dev_status(d) : NULL; if (!c) return 0;
	u32 b = c->buttons; if (c->ltrig > 90 || b & CONT_C) b |= TRIG_L; if (c->rtrig > 90 || b & CONT_Z) b |= TRIG_R;
	int x = c->joyx, y = c->joyy, ax = abs(x), ay = abs(y);
	if (ax * ax + ay * ay > 48 * 48) { if (ax * 5 > ay * 2) b |= x < 0 ? CONT_DPAD_LEFT : CONT_DPAD_RIGHT; if (ay * 5 > ax * 2) b |= y < 0 ? CONT_DPAD_UP : CONT_DPAD_DOWN; }
	return b;
}
/* The Jaguar has a number pad: it is on the screen while the left trigger is held */
static int pad_at[2] = { 4, 4 };
static u32 buttons(int port, u32 b, u32 fresh) {
	u32 r = 0; const u8 *k = layout[set.layout];
	if (b & CONT_START) r |= 1 << PAD_PAUSE;
	if (b & TRIG_R) r |= 1 << set.extra;
	if (b & TRIG_L) {
		int *at = &pad_at[port];
		if (fresh & CONT_DPAD_LEFT && *at % 3) --*at; if (fresh & CONT_DPAD_RIGHT && *at % 3 < 2) ++*at; if (fresh & CONT_DPAD_UP && *at > 2) *at -= 3; if (fresh & CONT_DPAD_DOWN && *at < 9) *at += 3;
		if (b & (CONT_A | CONT_B | CONT_X | CONT_Y)) r |= 1 << pad_keys[*at];
		int x = port ? 480 : 40; video_box(x, 300, 120, 128, 0xB0181018); video_box(x + *at % 3 * 40, 300 + *at / 3 * 32, 40, 32, b & (CONT_A | CONT_B | CONT_X | CONT_Y) ? 0xFFFF5040 : MARK);
		for (int i = 0; i < 12; i++) video_text(x + 14 + i % 3 * 40, 304 + i / 3 * 32, WHITE, pad_name[pad_keys[i]]);
		return r;
	}
	if (b & CONT_DPAD_UP) r |= 1 << PAD_UP; if (b & CONT_DPAD_DOWN) r |= 1 << PAD_DOWN; if (b & CONT_DPAD_LEFT) r |= 1 << PAD_LEFT; if (b & CONT_DPAD_RIGHT) r |= 1 << PAD_RIGHT;
	if (b & CONT_A) r |= 1 << k[0]; if (b & CONT_B) r |= 1 << k[1]; if (b & CONT_X) r |= 1 << k[2]; if (b & CONT_Y) r |= 1 << k[3];
	return r;
}
static u32 frames;
static u32 scripted(void) {
	static const char *const names[] = { "up", "down", "left", "right", "7", "4", "1", "star", "8", "5", "2", "0", "9", "6", "3", "hash", "a", "b", "c", "option", "pause", "save", "load" };
	static struct { u32 at, b; } list[600]; static int n = -1;
	if (n < 0) {
		char *s1, *s2; n = 0;
		for (char *w = strtok_r(strdup(KEYS), " ", &s1); w && n < 600; w = strtok_r(NULL, " ", &s1)) {
			char *e; list[n].at = strtol(w, &e, 10); if (*e++ != ':') continue; list[n].b = 0;
			for (char *k = strtok_r(e, ",", &s2); k; k = strtok_r(NULL, ",", &s2)) for (int i = 0; i < 23; i++) if (!strcmp(k, names[i])) list[n].b |= 1 << i;
			n++;
		}
	}
	u32 r = 0; for (int i = 0; i < n; i++) if (frames - list[i].at < 8) r |= list[i].b;
	return r;
}
static u32 again_key(void) {                 /* a new press, or a held direction that repeats */
	static u32 last; static int n; u32 b = held(0) | held(1), r = b & ~last;
	if (b == last && b & 0xF0) { if (++n > 20 && n % 4 == 0) r = b & 0xF0; } else n = 0;
	last = b; return r;
}
static void wait_release(void) { while (held(0) & ~0xF0u) thd_sleep(10); }

/* ---- games */
static u8 *file; static u32 file_room; static int chosen = -1;      /* the place for a module stays: later there may be no 6 MB in a piece */
static void loading(u32 done, u32 all) { middle(190, WHITE, game[chosen].title); video_box(152, 240, 336, 12, 0xFF402020); video_box(152, 240, 336.f * done / all, 12, RED); video_plain(); }
static int is_cd(int n) { const char *e = strrchr(game[n].file, '.'); return e && !strcmp(e, ".JCD"); }
static int start_cd(int n) {
	loading(1, 8); drive_block(1);
	int r = drive_insert(n) || cd_boot(); drive_block(0);
	if (r) { cd_inside = 0; return -1; }
	u32 sum = 0; for (u32 i = 0; i < cd_index.tracks; i++) sum = sum * 31 + cd_index.track[i].sectors + cd_index.track[i].lba;
	file_sum = sum; keep_load(sum, n < 0 ? "Jaguar CD" : game[n].title); on_cd = 1; return 0;
}
static int start_game(int n) {
	cd_inside = 0; cd_changed(); on_cd = 0; chosen = n < 0 ? 0 : n; jag_no_module();
	if (n < 0) strcpy(game[0].title, "Jaguar CD");
#ifdef JIT
	risc_jit_reset();
#endif
	if (n < 0 || is_cd(n)) return start_cd(n);
	u32 size = game[n].size, room = (size + 8192 + 4096 + 31) & ~31;
	if (room > file_room) { free(file); file = memalign(32, room); file_room = file ? room : 0; }
	if (!file) { tell(T("Not enough memory", "Zu wenig Speicher")); return -1; }
	if (drive_load(&game[n], file, loading)) { tell(T("The disc cannot be read", "Die Disc ist nicht lesbar")); return -1; }
	memset(file + size, 0, room - size);
	file_sum = size; for (u32 i = 0; i < size; i += 4) file_sum = (file_sum << 5 | file_sum >> 27) ^ *(u32 *)(file + i);
	if (jag_load(file, size, game[n].file)) { tell(T("This program cannot be started", "Dieses Programm startet nicht")); return -1; }
	keep_load(file_sum, game[n].title); jag_reset();
	return 0;
}
/* Waits for a disc. 1: a new one is there, 0: back */
static int wait_disc(int back) {
	int was = drive_changed();
	for (;;) {
		int s = drive_state();
		if (s == DRIVE_READY && (drive_changed() != was || !back)) return 1;
		middle(110, RED, "ATARI JAGUAR");
		middle(176, WHITE, T("Open the lid, put in another disc", "Deckel \xF6""ffnen, eine andere Disc")); middle(208, WHITE, T("and close the lid.", "einlegen und den Deckel schlie\xDF""en."));
		middle(272, GREY, s == DRIVE_OPEN ? T("The lid is open", "Der Deckel ist offen") : s == DRIVE_WAIT ? T("Reading ...", "Lese ...") : s == DRIVE_WRONG ? T("This disc has nothing for the Jaguar", "Auf dieser Disc ist nichts f\xFCr den Jaguar") : s == DRIVE_EMPTY ? T("No disc", "Keine Disc") : "");
		if (back) middle(336, GREY, T("B: back", "B: zur\xFC""ck"));
		video_plain(); vid_waitvbl();
		if (again_key() & CONT_B && back) return 0;
	}
}
/* The list. only: CDs, for the change of the disc. Returns the number of the game, -1 a real CD, -2 back */
static int choose(int only, int back) {
	static int at; static u16 row[GAMES]; int n = 0, was = drive_changed(), top = 0;
	if (drive_real()) return -1;
	for (int i = 0; i < games; i++) if (!only || is_cd(i)) row[n++] = i;
	if (!n) return -2;
	if (n == 1) return row[0];
	if (at >= n) at = 0;
	again_key();
	for (;;) {
		if (at < top) top = at; if (at > top + 12) top = at - 12;
		video_text(40, 24, RED, only ? T("WHICH CD?", "WELCHE CD?") : "ATARI JAGUAR"); if (!only) video_text(212, 24, GREY, port_by);
		for (int i = top; i < n && i < top + 13; i++) {
			int y = 60 + (i - top) * 28; if (i == at) video_box(32, y - 2, 576, 28, MARK);
			video_text(40, y, i == at ? WHITE : GREY, game[row[i]].title); if (is_cd(row[i])) video_text(572, y, RED, "CD");
		}
		if (n > 13) { video_box(618, 60, 4, 364, 0xFF302028); video_box(618, 60 + 364.f * top / n, 4, 364.f * 13 / n, RED); }
		video_text(40, 440, GREY, back ? T("A: start   B: back   L, R: page", "A: starten   B: zur\xFC""ck   L, R: Seite") : T("A: start   L, R: page", "A: starten   L, R: Seite"));
		video_plain(); vid_waitvbl();
		if (drive_changed() != was || drive_state() == DRIVE_OPEN) { if (!wait_disc(0)) return -2; return choose(only, back); }
		u32 b = again_key();
		if (b & CONT_DPAD_DOWN) at = (at + 1) % n; if (b & CONT_DPAD_UP) at = (at + n - 1) % n;
		if (b & (TRIG_R | CONT_DPAD_RIGHT)) at = at + 13 < n ? at + 13 : n - 1; if (b & (TRIG_L | CONT_DPAD_LEFT)) at = at > 13 ? at - 13 : 0;
		if (b & (CONT_A | CONT_START)) { wait_release(); return row[at]; }
		if (b & CONT_B && back) return -2;
	}
}
static void pick(void) {                     /* until something runs */
	for (;;) {
		if (drive_state() != DRIVE_READY) wait_disc(0);
		int n = choose(0, 0);
		if (n != -2 && !start_game(n)) return;
		cd_inside = 0; if (games < 2) wait_disc(1);
	}
}
/* the program goes on, and finds another CD in the drive */
static int change_cd(void) {
	int n = 0; for (int i = 0; i < games; i++) n += is_cd(i);
	if (n < 2 || drive_state() != DRIVE_READY) { if (!wait_disc(1)) return 0; }
	int c = choose(1, 1); if (c == -2) return 0;
	cd_inside = 0; cd_changed(); for (int i = 0; i < 60; i++) { screen_skip = 1; jag_frame(); }      /* the lid is open for a second: programs look for that */
	if (drive_insert(c)) { tell(T("This CD cannot be read", "Diese CD ist nicht lesbar")); return 0; }
	tell(T("In the drive: %s", "Im Laufwerk: %s"), c < 0 ? "Jaguar CD" : game[c].title); return 1;
}
/* somebody has opened the lid while a CD runs */
static void lid(void) {
	static int gone; int s = drive_state();
	if (!on_cd) return;
	if (s != DRIVE_READY && s != DRIVE_WAIT) { if (!gone) { gone = 1; cd_inside = 0; cd_changed(); tell(T("The CD is out", "Die CD ist heraus")); } return; }
	if (!gone || s != DRIVE_READY) return;
	gone = 0; sound_pause(1);
	int c = choose(1, 0); if (c == -2 || drive_insert(c)) { gone = 1; tell(T("No CD of the Jaguar", "Keine CD des Jaguar")); } else tell(T("In the drive: %s", "Im Laufwerk: %s"), c < 0 ? "Jaguar CD" : game[c].title);
	sound_pause(0);
}

/* ---- menu */
static void menu(void) {
	enum { GO, SAVE, LOAD, CHANGE, LAYOUT, EXTRA, LOOK, SIZE, AGAIN, OTHER, ITEMS };
	int at = 0, change = 0, leave = 0; char v[80];
	sound_pause(1); video_dim = 1; wait_release(); again_key();
	while (!leave) {
		video_box(40, 40, 560, 400, 0xC0181018);
		video_text(60, 52, RED, "ATARI JAGUAR"); video_text(224, 52, GREY, keep_title);
		for (int i = 0, y = 84; i < ITEMS; i++, y += 27) {
			const char *n = "", *val = "";
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case SAVE: n = T("Save state", "Stand sichern"); break;
			case LOAD: n = T("Load state", "Stand laden"); val = kept.p && kept.game == file_sum ? T("(from the memory)", "(aus dem Speicher)") : T("(from the memory card)", "(von der Speicherkarte)"); break;
			case CHANGE: n = T("Change the CD", "CD wechseln"); val = on_cd ? "" : T("(no CD is running)", "(es l\xE4uft keine CD)"); break;
			case LAYOUT: { const u8 *k = layout[set.layout]; n = T("Buttons", "Tasten"); sprintf(v, "A:%s B:%s X:%s Y:%s", pad_name[k[0]], pad_name[k[1]], pad_name[k[2]], pad_name[k[3]]); val = v; } break;
			case EXTRA: n = T("Right trigger", "Trigger rechts"); val = pad_name[set.extra]; break;
			case LOOK: n = T("Picture", "Bild"); val = set.smooth ? T("Smooth", "Weich") : T("Sharp", "Scharf"); break;
			case SIZE: n = T("Size", "Gr\xF6\xDF""e"); val = set.square ? T("Smaller, all visible", "Kleiner, alles sichtbar") : T("Whole screen", "Ganzer Schirm"); break;
			case AGAIN: n = T("Restart", "Neu starten"); break;
			case OTHER: n = T("Another game or disc", "Anderes Spiel, andere Disc"); break;
			}
			if (i == at) video_box(48, y - 1, 544, 27, MARK);
			video_text(60, y, i == at ? WHITE : GREY, n); video_text(248, y, i == at ? WHITE : GREY, i == OTHER ? "" : val);
		}
		video_text(60, 362, GREY, T("L held: number pad   Start: Pause", "L halten: Ziffernfeld   Start: Pause"));
		video_text(60, 386, GREY, T("L+R+Start: this menu", "L+R+Start: dieses Men\xFC"));
		video_text(60, 410, RED, port_by); show_note();
		video_smooth = set.smooth; video_square = set.square; video_frame(); vid_waitvbl();
		u32 b = again_key(); int d = b & CONT_DPAD_RIGHT ? 1 : b & CONT_DPAD_LEFT ? -1 : 0, ok = !!(b & CONT_A);
		if (b & CONT_DPAD_DOWN) at = (at + 1) % ITEMS; if (b & CONT_DPAD_UP) at = (at + ITEMS - 1) % ITEMS;
		if (b & (CONT_B | CONT_START)) leave = 1;
		if (!d && !ok) continue; if (!d) d = 1;
		switch (at) {
		case GO: if (ok) leave = 1; break;
		case SAVE: if (ok) { kept_save(); leave = 1; } break;
		case LOAD: if (ok) leave = kept_load(); break;
		case CHANGE: if (ok && on_cd) { video_dim = 0; leave = change_cd(); video_dim = 1; } break;
		case LAYOUT: set.layout = (set.layout + d + LAYOUTS) % LAYOUTS; change = 1; break;
		case EXTRA: set.extra = 4 + (set.extra - 4 + d + PAD_PAUSE - 3) % (PAD_PAUSE - 3); change = 1; break;
		case LOOK: set.smooth ^= 1; change = 1; break;
		case SIZE: set.square ^= 1; change = 1; break;
		case AGAIN: if (ok) { if (on_cd) { drive_block(1); if (cd_boot()) tell(T("The CD does not start", "Die CD startet nicht")); drive_block(0); } else if (start_game(chosen)) { video_dim = 0; pick(); } leave = 1; } break;
		case OTHER: if (ok) { video_dim = 0; if (change) set_save(); change = 0; pick(); leave = 1; } break;
		}
	}
	if (change) set_save();
	wait_release(); video_dim = 0; sound_pause(0);
}

#ifdef PROFILE
/* PROFILE=n: where the program is, 4000 times a second, printed in picture n and counted from n - 120 on (saturn/tests/profile.py) */
#include <arch/timer.h>
static u16 *hits; static u32 hits_all, hits_jit; extern char _executable_start, _etext;
u32 profile_guest[2][1024 * 8]; extern u32 risc_where(u32 pc, int *who);
static void sample(irq_t c, irq_context_t *x, void *a) {
	timer_clear(TMU1); u32 pc = (x->pc & 0x1FFFFFFF) - 0x0C010000; hits_all++;
	if (x->pc < (u32)&_etext && pc < 0x200000) hits[pc >> 5]++; else hits_jit++;
}
static void profile(void) {
	if (frames == PROFILE - 120) { hits = calloc(0x10000, 2); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
	if (frames != PROFILE) return;
	timer_stop(TMU1); printf("PROF all %lu jit %lu heap 0\n", (unsigned long)hits_all, (unsigned long)hits_jit);
	for (int i = 0; i < 0x10000; i++) if (hits[i] * 2000 > hits_all) printf("PROF %08x %d\n", 0x8C010000 + i * 32, hits[i]);
	printf("PROF end\n");
}
#endif

int main(void) {
#ifdef STATS
	scif_set_parameters(1562500, 1); scif_init();     /* what is measured must not wait for what it writes */
#endif
	dbgio_dev_select("scif");
	flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
	vid_set_mode(DM_640x480, PM_RGB565);
	screen = memalign(32, (SCREEN_W * SCREEN_H + 16) * 2);
	if (!screen || video_init() || jag_init() || drive_init()) { printf("JAG no memory\n"); return 1; }
	memset(screen, 0, SCREEN_W * SCREEN_H * 2); screen_w = 320; screen_h = 240;
	file_room = (6 << 20) + 16384; if (!(file = memalign(32, file_room))) file_room = 0;
	sound_init(); make_icon(); set_load(); video_smooth = set.smooth; video_square = set.square;
	drive_look();
	u64 shown = timer_ms_gettime64();
	middle(120, RED, "ATARI JAGUAR"); middle(156, WHITE, T("Emulator for the Dreamcast", "Emulator f\xFCr die Dreamcast")); middle(220, WHITE, port_by);
	middle(300, GREY, T("Free software, GPL 3 or later", "Freie Software, GPL 3 oder neuer")); middle(330, GREY, T("No BIOS of Atari is needed or included", "Ohne BIOS von Atari")); video_plain();
	while (drive_state() == DRIVE_WAIT) thd_sleep(10);
#ifdef TOUR
	int tour = 0; while (start_game(tour)) { printf("TOUR %s fail\n", game[tour].file); tour++; }
#else
	while (timer_ms_gettime64() - shown < 1500 && !held(0)) thd_sleep(10);
	pick();
#endif
	printf("JAG memory: %u KB left\n", (unsigned)(mallinfo().fordblks + 0x8D000000 - (u32)sbrk(0) - 65536) >> 10);
	tell(T("L+R+Start: menu   L: number pad", "L+R+Start: Men\xFC   L: Ziffernfeld"));
	u64 due = timer_us_gettime64(); int skipped = 0; u32 last[2] = { 0, 0 };
#ifdef STATS
	u32 of = 0, drawn = 0; u64 busy = 0, second = due;
#endif
	for (;;) {
		u32 b[2] = { held(0), held(1) }; frames++;
		if ((b[0] & (TRIG_L | TRIG_R | CONT_START)) == (TRIG_L | TRIG_R | CONT_START)) { menu(); due = timer_us_gettime64(); continue; }
		for (int i = 0; i < 2; i++) { jag_pad[i] = buttons(i, b[i], b[i] & ~last[i]); last[i] = b[i]; }
		u32 told = scripted(); jag_pad[0] |= told & 0x1FFFFF;
		static u32 told_was; if (told & ~told_was & 1 << 21) kept_save(); if (told & ~told_was & 1 << 22) { free(kept.p); kept.p = NULL; kept_load(); }      /* from the card */ told_was = told;
		/* behind: the machine goes on, pictures are left out, at most three in a row */
		u64 at = timer_us_gettime64(); u32 step = jag_pal ? 20000 : 16683;
#ifdef TOUR
		if (at < due) due = at;              /* as fast as it can */
#endif
		if (at + 1000 < due) { thd_sleep((due - at) / 1000); }
		s64 late = at - due; screen_skip = late > (s64)step && skipped < 3; skipped = screen_skip ? skipped + 1 : 0;
#if defined(TOUR) && !defined(SKIP)       /* -DSKIP: leaves out pictures, as in a game */
		screen_skip = 0;
#endif
		if (late > 200000) due = at;
		due += step; at = timer_us_gettime64();
		lid(); jag_frame(); sound_frame(); keep_frame(); kept_frame();
#ifdef STATS
		busy += timer_us_gettime64() - at; u64 v = timer_us_gettime64(); u32 w = video_us_wait;
#endif
		if (!screen_skip) { show_note(); video_frame(); }
#ifdef PROFILE
		profile();
#endif
#ifdef STATS
		busy += timer_us_gettime64() - v - (video_us_wait - w); drawn += !screen_skip;
		if (++of == 60) {
			extern void risc_stats(void); u64 t = timer_us_gettime64();
			printf("JAG %lu: %lu ms for 60, busy %lu, drawn %lu, load %lu, 68k %06lX gpu %d %06lX dsp %d %06lX, blits %lu %lu K\n", (unsigned long)frames, (unsigned long)(t - second) / 1000, (unsigned long)busy / 1000, (unsigned long)drawn, (unsigned long)video_us_load / 1000,
				(unsigned long)cpu_get(16), (int)RUNS(&gpu), (unsigned long)gpu.pc, (int)RUNS(&dsp), (unsigned long)dsp.pc, (unsigned long)blit_stats.blits, (unsigned long)blit_stats.pixels >> 10);
			memset(&blit_stats, 0, sizeof blit_stats); of = drawn = video_us_load = 0; busy = 0;
#ifdef JIT
			risc_stats();
#endif
			second = timer_us_gettime64();
		}
#endif
#ifdef TOUR
		static u64 began; if (frames == 1) began = timer_ms_gettime64();
		if (frames == TOUR || (frames >= 60 && !(frames % 60) && timer_ms_gettime64() - began > (TOUR > 540 ? TOUR * 17 : 9000))) { do { tour++; if (tour >= games) { printf("TOUR end\n"); for (;;) thd_sleep(1000); } } while (start_game(tour) && printf("TOUR %s fail\n", game[tour].file)); frames = 0; }
		if (frames == 1) printf("TOUR %s\n", game[tour].file);
#endif
	}
}
