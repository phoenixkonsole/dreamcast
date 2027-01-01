/* The PC Engine CD emulator on the Dreamcast: start, list of games, controllers, menu, memory cards and save states.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later.
 *
 * For tests: KEYS="60:run 300:i" presses buttons by the picture, STATS=1 prints what a second costs, AUTO=n runs every game of
 * the disc for n pictures and prints a line for each, STATE=n saves in picture n and loads 100 later, PROFILE=n see below, MENU="dda" presses buttons in the menu. */
#include <dc/flashrom.h>
#include <dc/scif.h>
#include <dc/sd.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <fat/fs_fat.h>
#include <kos/blockdev.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "dc.h"
#include "pack.h"
#include "jit.h"
#ifndef KEYS
#define KEYS ""
#endif
KOS_INIT_FLAGS(INIT_DEFAULT);

static int german;
#define T(en, de) (german ? de : en)
#define WHITE 0xFFFFFFFF
#define GREY  0xFFA0A8B8
#define GOLD  0xFFFF9A3C
static const char port_by[] = "Dreamcast Port by Pascal Papara";
static void middle(int y, u32 color, const char *s) { text(320 - text_width(s) / 2, y, color, s); }

/* ---- a message for some seconds, over the picture */
static char note[80]; static u64 note_until;
static void say(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, 52, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("PCE %s\n", note); }
static void show_note(void) {
	if (timer_ms_gettime64() >= note_until) return;
	const int w = text_width(note);
	box(320 - w / 2 - 12, 436, w + 24, 32, 0xC0101828); text(320 - w / 2, 440, WHITE, note);
}

/* ---- settings, the same for all games */
enum { K_I = 1, K_II, K_III, K_IV, K_V, K_VI, K_SELECT, K_RUN, K_FAST_I, K_FAST_II, KINDS };
static const char *const key_name[KINDS] = { "-", "I", "II", "III", "IV", "V", "VI", "Select", "Run", "Turbo I", "Turbo II" };
enum { LAYOUTS = 4, P_MEMORY = 0, P_SD, P_VMU };
static struct { char id[4]; u8 filter, size, place, layout, own[6], zero[2]; } set = { { 'P', 'C', 'S', '1' }, 1, SIZE_TV, 0, 0, { K_I, K_II, K_FAST_II, K_FAST_I, K_SELECT, K_RUN }, { 0 } };
static const u8 layout[LAYOUTS - 1][6] = {    /* A B X Y L R of the Dreamcast */
	{ K_I, K_II, K_II, K_FAST_I, K_SELECT, K_RUN },
	{ K_II, K_I, K_FAST_II, K_FAST_I, K_SELECT, K_RUN },
	{ K_III, K_II, K_IV, K_V, K_VI, K_I },       /* the pad with six buttons; Select is Start with the left trigger */
};
static const char *layout_name(int n) { return n == 0 ? T("Two buttons", "Zwei Tasten") : n == 1 ? T("Two buttons, swapped", "Zwei Tasten, getauscht") : n == 2 ? T("Six buttons", "Sechs Tasten") : T("Own", "Eigene"); }
static const u8 *keys_of(void) { return set.layout < LAYOUTS - 1 ? layout[set.layout] : set.own; }
static void set_use(void) { screen_smooth = set.filter & 1; screen_lines = set.filter >> 1 & 1; screen_size = set.size; }

/* ---- memory cards */
static u8 icon[512];
static const u16 icon_pal[4] = { 0x0000, 0xFFFF, 0xFF82, 0xF444 };
static void make_icon(void) {                 /* the little white console with its card */
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
		int c = x > 2 && x < 29 && y > 6 && y < 27 ? 1 : 0;
		if (c && (y == 26 || x == 28)) c = 3;
		if (x > 9 && x < 22 && y > 3 && y < 15) c = y > 11 ? 3 : 2;
		if (y == 21 && x > 5 && x < 12) c = 3;
		icon[y * 16 + x / 2] |= x & 1 ? c : c << 4;
	}
}
static maple_device_t *card_with(const char *file, void **b, int *n) {
	maple_device_t *d, *first = NULL;
	for (int i = 0; (d = maple_enum_type(i, MAPLE_FUNC_MEMCARD)); i++) { if (!first) first = d; if (b && vmufs_read(d, file, b, n) >= 0 && *b) return d; }
	return first;
}
static void *card_load(const char *file, int *size) {
	void *b = NULL, *r = NULL; int n = 0; vmu_pkg_t p;
	card_with(file, &b, &n);
	if (b && !vmu_pkg_parse(b, n, &p) && (r = malloc(p.data_len + 1))) { memcpy(r, p.data, p.data_len); *size = p.data_len; }
	free(b);
	return r;
}
static int card_save(const char *file, const char *what, const void *data, int size) {      /* blocks that it takes, or -1 */
	static vmu_pkg_t p; void *old = NULL; u8 *b = NULL; int n = 0, r = -1;
	maple_device_t *d = card_with(file, &old, &n); free(old);
	if (!d) return -1;
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "PC Engine CD"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", what); strcpy(p.app_id, "PCENGINEDC");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b);
	return r < 0 ? -1 : (n + 511) / 512;
}
static void set_load(void) { int n; void *p = card_load("PCENGINE_SET", &n); if (p && n >= (int)sizeof set && !memcmp(p, "PCS1", 4)) memcpy(&set, p, sizeof set); free(p); set.layout %= LAYOUTS; set.filter %= 4; set.place %= 3; set.size %= SIZES; for (int i = 0; i < 6; i++) set.own[i] %= KINDS; }
static void set_save(void) { card_save("PCENGINE_SET", T("Settings", "Einstellungen"), &set, sizeof set); }

/* The memory of the CD unit for games to save in: 2 K for all of them, as on the console. It is written on the side, two seconds
 * after the program's last write. */
static u8 bram_copy[0x800]; static volatile int bram_busy;
static void bram_load(void) { int n; u8 *p = card_load("PCENGINE_BUP", &n); if (p && n >= 0x800) memcpy(pce.bram, p, 0x800); free(p); }
static void *bram_thread(void *a) {
	const int r = card_save("PCENGINE_BUP", T("Backup memory", "Speicher der Spiele"), bram_copy, 0x800); (void)a;
	if (r < 0) say(T("No memory card with space: nothing is saved", "Keine Speicherkarte mit Platz: nichts gesichert"));
	else say(T("Saved on the memory card, %d blocks", "Auf der Speicherkarte gesichert, %d Bl\xF6""cke"), r);
	bram_busy = 0;
	return NULL;
}
static void bram_frame(void) {
	static int quiet;
	if (pce.bram_dirty) { pce.bram_dirty = 0; quiet = 120; return; }
	if (!quiet || --quiet) return;
	if (bram_busy) { quiet = 30; return; }
	if (!memcmp(bram_copy, pce.bram, 0x800)) return;
	memcpy(bram_copy, pce.bram, 0x800); bram_busy = 1;
	thd_create(1, bram_thread, NULL);
}

/* ---- save states: always in memory, and on a card if that is wanted. Every part is packed for itself: its size, then itself */
#define SLOTS 3
#define PART 0x10000
static struct { u8 *p; u32 n; } slot[SLOTS]; static int slot_now; static u32 game_id;
static u8 *work; static u32 work_at, work_size; static int work_bad;
static void state_out(void *p, u32 n) {
	for (u8 *s = p; n; ) {
		const u32 k = n < PART ? n : PART; if (work_bad || work_at + k + 4 > work_size) { work_bad = 1; return; }
		u32 c = pack(s, k, work + work_at + 4, k - 1); if (!c) { memcpy(work + work_at + 4, s, k); c = k; }
		memcpy(work + work_at, &c, 4); work_at += 4 + c; s += k; n -= k;
	}
}
static void state_in(void *p, u32 n) {
	for (u8 *s = p; n; ) {
		const u32 k = n < PART ? n : PART; u32 c; if (work_bad || work_at + 4 > work_size) { work_bad = 1; return; }
		memcpy(&c, work + work_at, 4); if (c > k || work_at + 4 + c > work_size) { work_bad = 1; return; }
		if (c == k) memcpy(s, work + work_at + 4, k); else if (unpack(work + work_at + 4, c, s, k)) { work_bad = 1; return; }
		work_at += 4 + c; s += k; n -= k;
	}
}
static const char *place_name(int p) { return p == P_MEMORY ? T("Console, until power-off", "Konsole, bis zum Aus") : p == P_SD ? T("SD card", "SD-Karte") : T("Memory card (VMU)", "Speicherkarte (VMU)"); }
static int sd_ready(void) {
	static int ok; static kos_blockdev_t dev; uint8_t type;
	if (ok) return 1;
	if (sd_init() || sd_blockdev_for_partition(0, &dev, &type)) return 0;
	fs_fat_init();
	return ok = !fs_fat_mount("/sd", &dev, FS_FAT_MOUNT_READWRITE);
}
static const char *state_file(int s, int sd) { static char n[32]; snprintf(n, sizeof n, sd ? "/sd/PCE%08lX.S%d" : "PCE%08lX%d", (unsigned long)game_id, s + 1); return n; }
static u32 memory_left(void) { return mallinfo().fordblks + 0x8D000000 - (u32)sbrk(0) - 65536; }
static void state_save(int s) {
	/* first into the largest piece of memory there is, then into one that fits. No room: the other states give way */
	u8 *b = NULL; u32 size = 0; free(slot[s].p); slot[s].p = NULL; slot[s].n = 0;
	for (int k = 0; ; k++) {
		size = memory_left(); size = size > (3 << 20) ? 3 << 20 : size & ~4095u;
		while (size > 64 << 10 && !(b = malloc(size))) size -= 64 << 10;
		if (b) { work = b; work_at = 0; work_size = size; work_bad = 0; pce_state(state_out); if (!work_bad) break; free(b); b = NULL; }
		int old = -1; for (int i = 0; i < SLOTS; i++) if (slot[i].p) old = i;
		if (old < 0) { say(T("The state could not be saved", "Speichern nicht m\xF6glich")); return; }
		free(slot[old].p); slot[old].p = NULL; slot[old].n = 0; (void)k;
	}
	const u32 n = work_at; u8 *fit = realloc(b, n); slot[s].p = fit ? fit : b; slot[s].n = n;
	if (set.place == P_SD) {
		FILE *f = sd_ready() ? fopen(state_file(s, 1), "wb") : NULL; int ok = f && fwrite(slot[s].p, n, 1, f) == 1;
		if (f && fclose(f)) ok = 0;
		if (ok) fs_fat_sync("/sd");
		say(ok ? T("State %d saved on the SD card", "Stand %d auf der SD-Karte gespeichert") : T("State %d: only in the console, no SD card", "Stand %d: nur in der Konsole, keine SD-Karte"), s + 1);
	} else if (set.place == P_VMU) {
		const int r = n < 100 << 10 ? card_save(state_file(s, 0), disc.tracks ? disc.title : T("Save state", "Spielstand"), slot[s].p, n) : -1;
		say(r > 0 ? T("State %d saved on the memory card", "Stand %d auf der Speicherkarte gespeichert") : T("State %d: only in the console, needs %d blocks", "Stand %d: nur in der Konsole, braucht %d Bl\xF6""cke"), s + 1, (int)(n + 1200) / 512);
	} else say(T("State %d saved", "Stand %d gespeichert"), s + 1);
	printf("PCE state: %lu bytes, %lu KB left\n", (unsigned long)n, (unsigned long)memory_left() >> 10);
}
static void state_load(int s) {
	if (!slot[s].p && set.place == P_VMU) { int n = 0; slot[s].p = card_load(state_file(s, 0), &n); slot[s].n = n; }
	else if (!slot[s].p && set.place == P_SD && sd_ready()) {
		FILE *f = fopen(state_file(s, 1), "rb");
		if (f) { fseek(f, 0, SEEK_END); const u32 n = ftell(f); fseek(f, 0, SEEK_SET); if (n < 3 << 20 && (slot[s].p = malloc(n)) && fread(slot[s].p, n, 1, f) != 1) free(slot[s].p), slot[s].p = NULL; slot[s].n = n; fclose(f); }
	}
	if (!slot[s].p) { say(T("State %d is empty", "Stand %d ist leer"), s + 1); return; }
	work = slot[s].p; work_size = slot[s].n; work_at = 0; work_bad = 0;
	pce_state(state_in);
	if (work_bad) { say(T("This state cannot be loaded", "Dieser Stand ist nicht lesbar")); pce_reset(); return; }
	pce_state_done(); say(T("State %d loaded", "Stand %d geladen"), s + 1);
}
static void states_forget(void) { for (int i = 0; i < SLOTS; i++) { free(slot[i].p); slot[i].p = NULL; slot[i].n = 0; } }

/* ---- controllers */
#define TRIG_L (1 << 16)
#define TRIG_R (1 << 17)
#define DIRECTIONS (CONT_DPAD_UP | CONT_DPAD_DOWN | CONT_DPAD_LEFT | CONT_DPAD_RIGHT)
static u32 held(int n) {                       /* buttons of the controller number n, triggers and stick as buttons */
	maple_device_t *d = maple_enum_type(n, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? maple_dev_status(d) : NULL;
	if (!c) return 0;
	u32 b = c->buttons;
	if (c->ltrig > 90 || b & CONT_C) b |= TRIG_L;
	if (c->rtrig > 90 || b & CONT_Z) b |= TRIG_R;
	/* a stick has no edges: eight directions, a slant counts from 22 degrees */
	const int x = c->joyx, y = c->joyy, ax = abs(x), ay = abs(y);
	if (ax * ax + ay * ay > 48 * 48) { if (ax * 5 > ay * 2) b |= x < 0 ? CONT_DPAD_LEFT : CONT_DPAD_RIGHT; if (ay * 5 > ax * 2) b |= y < 0 ? CONT_DPAD_UP : CONT_DPAD_DOWN; }
	return b;
}
static u32 frames;
static void press(int n, u32 b) {
	static const u32 button[6] = { CONT_A, CONT_B, CONT_X, CONT_Y, TRIG_L, TRIG_R };
	static const struct { u8 i, m; } bit[KINDS] = { { 0, 0 }, { 0, P_I }, { 0, P_II }, { 1, 1 }, { 1, 2 }, { 1, 4 }, { 1, 8 }, { 0, P_SELECT }, { 0, P_RUN }, { 0, P_I }, { 0, P_II } };
	u8 r[2] = { 0, 0 }; const u8 *k = keys_of(); int six = 0;
	if (b & CONT_START && b & TRIG_L && !(b & TRIG_R)) b &= ~(CONT_START | TRIG_L), r[0] |= P_SELECT;       /* for layouts that have no Select */
	for (int i = 0; i < 6; i++) {
		if (k[i] >= K_III && k[i] <= K_VI) six = 1;
		if (b & button[i] && (k[i] < K_FAST_I || frames & 2)) r[bit[k[i]].i] |= bit[k[i]].m;
	}
	if (b & CONT_START) r[0] |= P_RUN;
	if (b & CONT_DPAD_UP) r[0] |= P_UP;
	if (b & CONT_DPAD_DOWN) r[0] |= P_DOWN;
	if (b & CONT_DPAD_LEFT) r[0] |= P_LEFT;
	if (b & CONT_DPAD_RIGHT) r[0] |= P_RIGHT;
	pce.joy[n] = r[0]; pce.joy_wide[n] = r[1]; pce.six = six ? pce.six | 1 << n : pce.six & ~(1 << n);
}
static int menu_wanted;
static void scripted(void) {
	static const struct { const char *n; u8 b; } B[] = { { "i", P_I }, { "ii", P_II }, { "run", P_RUN }, { "select", P_SELECT }, { "up", P_UP }, { "down", P_DOWN }, { "left", P_LEFT }, { "right", P_RIGHT }, { "menu", 0 } };
	static struct { u32 at, n; u8 b, menu; } list[600]; static int n = -1;
	if (n < 0) {
		n = 0;
		for (char *k = strdup(KEYS), *w = strtok(k, " "); w && n < 600; w = strtok(NULL, " ")) {
			char *e; list[n].at = strtoul(w, &e, 10); list[n].n = 6;
			for (e++; *e; ) {
				int len = strcspn(e, "+*"); for (int i = 0; i < 9; i++) if ((int)strlen(B[i].n) == len && !strncmp(e, B[i].n, len)) { list[n].b |= B[i].b; list[n].menu |= !B[i].b; }
				e += len; if (*e == '*') { list[n].n = atoi(e + 1); break; } if (*e) e++;
			}
			n++;
		}
	}
	for (int i = 0; i < n; i++) if (frames - list[i].at < list[i].n) { pce.joy[0] |= list[i].b; if (list[i].menu && frames == list[i].at) menu_wanted = 1; }
}
static void wait_release(void) { while (held(0) & ~DIRECTIONS) thd_sleep(10); }
static int menu_at = -1;
static u32 again_key(void) {                   /* a new press, or a held direction that repeats */
	static u32 last; static int n; const u32 b = held(0) | held(1); u32 r = b & ~last;
	if (b == last && b & DIRECTIONS) { if (++n > 20 && n % 4 == 0) r = b & DIRECTIONS; } else n = 0;
	last = b;
#ifdef MENU
	/* MENU="ddddrra": presses for the menu and the list of games: u d l r a b x, S start, . waits */
	static const char *k = MENU; static int wait; static const char name[] = "udlrabS"; static const u32 what[] = { CONT_DPAD_UP, CONT_DPAD_DOWN, CONT_DPAD_LEFT, CONT_DPAD_RIGHT, CONT_A, CONT_B, CONT_START };
	if (*k && ++wait % 24 == 0) { const char *f = strchr(name, *k++); if (f) return what[f - name]; if (k[-1] >= '0' && k[-1] <= ';') menu_at = k[-1] - '0'; }      /* 0 to ; : to this line of the menu */
#endif
	return r;
}

/* ---- games */
static int playing = -1; static u8 *card_rom;   /* the number in the list; -1: none */
static void message(const char *a, const char *b) { for (int i = 0; i < 2; i++) { middle(200, WHITE, a); middle(240, GREY, b); screen_show(0); } }
static int is_card(int n) { return games[n].kind == 'H' || games[n].kind == 'S'; }
static u32 hash(const void *p, u32 n) { u32 h = 2166136261u; for (const u8 *b = p; n--; ) h = (h ^ *b++) * 16777619u; return h; }
static int start_game(int n) {                 /* 0: it runs */
	message(games[n].title, T("Reading ...", "Lese ..."));
	memset(line_info, 0, sizeof line_info); screen_target(); screen_target();
	states_forget(); drive_out(); free(card_rom); card_rom = NULL; pce.rom = NULL; playing = -1; frames = 0;
	if (is_card(n)) {
		u32 size; if (!(card_rom = drive_card(n, &size)) || pce_card(card_rom, size, games[n].kind == 'S')) return -1;
		game_id = hash(card_rom, size);
	} else {
		if (drive_disc(n) || pce_disc()) return -1;
		game_id = hash(&disc, sizeof disc);
	}
	pce.pads = 5; playing = n; drive_changed();
	printf("PCE start: %s, %lu KB left\n", games[n].title, (unsigned long)memory_left() >> 10);
	return 0;
}
static int cds(void) { int n = 0; for (int i = 0; i < game_count; i++) n += !is_card(i); return n; }
static int next_cd(int from, int d) { for (int i = 1; i <= game_count; i++) { const int k = ((from + i * d) % game_count + game_count) % game_count; if (!is_card(k)) return k; } return -1; }

/* ---- another disc: one of the creator or a real CD of the PC Engine. 1: there is one, 0: back */
static int swap_disc(int first) {
	int opened = 0;
	for (;;) {
		const int s = drive_state();
		if (s == DRIVE_OPEN) opened = 1;
		if (s == DRIVE_READY && (opened || first)) return 1;
		if (screen_dim) box(24, 16, 592, 448, 0xC0080C18);
		text(140, 120, GOLD, "PC ENGINE CD");
		text(140, 176, WHITE, T("Open the lid of the Dreamcast,", "Deckel der Dreamcast \xF6""ffnen,"));
		text(140, 208, WHITE, T("put in a PC Engine CD and", "eine PC-Engine-CD einlegen und"));
		text(140, 240, WHITE, T("close the lid.", "den Deckel schlie\xDF""en."));
		text(140, 304, GREY, s == DRIVE_OPEN ? T("The lid is open", "Der Deckel ist offen") : s == DRIVE_WAIT ? T("Reading ...", "Lese ...") : s == DRIVE_WRONG ? T("This is no PC Engine CD", "Das ist keine PC-Engine-CD") : s == DRIVE_EMPTY ? T("No disc", "Keine Disc") : "");
		text(140, 360, GREY, first ? T("A: look again", "A: noch einmal nachsehen") : T("A: look again   B: back", "A: noch einmal nachsehen   B: zur\xFC""ck"));
		middle(430, GREY, port_by);
		screen_show(0);
		const u32 b = again_key();
		if (!first && b & CONT_B) return 0;
		if (b & CONT_A && s != DRIVE_WAIT) drive_look();
	}
}

/* the list of games. -1: back */
static int choose(int can_go_back) {
	static int at; const int rows = 13; if (at >= game_count) at = 0;
	if (playing >= 0) at = playing;
	again_key();
	for (;;) {
		if (drive_state() == DRIVE_OPEN) { if (!swap_disc(1)) return -1; at = 0; }
		if (game_count == 1) return 0;
		const int top = at < rows / 2 ? 0 : at > game_count - rows + rows / 2 ? game_count > rows ? game_count - rows : 0 : at - rows / 2; char v[60];
		if (screen_dim) box(16, 14, 608, 454, 0xC0080C18);
		text(40, 24, GOLD, "PC ENGINE CD"); snprintf(v, sizeof v, "%d / %d", at + 1, game_count); text(600 - text_width(v), 24, GREY, v);
		for (int i = top, y = 64; i < top + rows && i < game_count; i++, y += 28) {
			if (i == at) box(32, y - 2, 576, 28, 0xC0304878);
			text(40, y, i == at ? WHITE : GREY, games[i].title); const char *k = is_card(i) ? "HuCard" : "CD"; text(600 - text_width(k), y, i == at ? GOLD : 0xFF606878, k);
		}
		text(40, 436, GREY, can_go_back ? T("A: start   B: back   L, R: page", "A: starten   B: zur\xFC""ck   L, R: Seite") : T("A: start   L, R: page", "A: starten   L, R: Seite"));
		screen_show(0);
		const u32 b = again_key();
		if (b & CONT_DPAD_DOWN) at = (at + 1) % game_count;
		if (b & CONT_DPAD_UP) at = (at + game_count - 1) % game_count;
		if (b & (TRIG_R | CONT_DPAD_RIGHT)) at = at + rows < game_count ? at + rows : game_count - 1;
		if (b & (TRIG_L | CONT_DPAD_LEFT)) at = at > rows ? at - rows : 0;
		if (b & (CONT_A | CONT_START)) return at;
		if (can_go_back && b & CONT_B) return -1;
	}
}
static void run_one(int n) {                   /* starts it, or lets choose until one runs */
	while (n < 0 || start_game(n)) {
		if (n >= 0) { message(T("This cannot be started", "Das startet nicht"), games[n].title); thd_sleep(2000); }
		if (drive_state() != DRIVE_READY || game_count == 1) swap_disc(1);
		n = choose(0);
	}
	wait_release();
}

/* ---- menu */
static void menu(void) {
	enum { GO, SAVE, LOAD, PLACE, LAYOUT, OWN, LOOK, SIZE, CD, GAME, AGAIN, SWAP, ITEMS };
	int at = 0, change = 0, leave = 0, own = 0, cd = playing; char v[96];
	sound_pause(1); screen_dim = 1; again_key();
	while (!leave) {
		box(40, 22, 560, 446, 0xB0080C18);
		text(60, 30, GOLD, "PC ENGINE CD"); snprintf(v, 31, "%s", playing >= 0 && playing < game_count ? games[playing].title : ""); text(228, 30, GREY, v);
		for (int i = 0, y = 62; i < ITEMS; i++, y += 27) {
			const char *n = "", *val = "";
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case SAVE: n = T("Save state", "Stand speichern"); sprintf(v, "< %d >%s", slot_now + 1, slot[slot_now].p ? T("  used", "  belegt") : ""); val = v; break;
			case LOAD: n = T("Load state", "Stand laden"); sprintf(v, "< %d >", slot_now + 1); val = v; break;
			case PLACE: n = T("States are kept in", "St\xE4nde liegen in"); val = place_name(set.place); break;
			case LAYOUT: n = T("Buttons", "Tasten"); val = layout_name(set.layout); break;
			case OWN: { static const char *const dn[] = { "A", "B", "X", "Y", "L", "R" }; n = at == OWN ? T("  Own button", "  Eigene Taste") : ""; if (at == OWN) sprintf(v, "< %s >  %s", dn[own], key_name[keys_of()[own]]); else { *v = 0; for (int j = 0; j < 6; j++) { static const char *const s[] = { "-", "1", "2", "3", "4", "5", "6", "Se", "Ru", "T1", "T2" }; sprintf(v + strlen(v), "%s:%s ", dn[j], s[keys_of()[j]]); } } val = v; } break;
			case LOOK: n = T("Picture", "Bild"); val = set.filter == 0 ? T("Sharp", "Scharf") : set.filter == 1 ? T("Smooth", "Weich") : set.filter == 2 ? T("Scan lines", "Bildzeilen") : T("Smooth, scan lines", "Weich, Bildzeilen"); break;
			case SIZE: n = T("Size", "Gr\xF6\xDF""e"); val = set.size == SIZE_TV ? T("Like a television", "Wie am Fernseher") : set.size == SIZE_EXACT ? T("Exact dots", "Genaue Punkte") : T("Whole screen", "Ganzer Schirm"); break;
			case CD: n = T("CD in the unit", "CD im Laufwerk"); if (cd >= 0 && cd < game_count && !is_card(cd)) snprintf(v, 26, "%s", games[cd].title); else strcpy(v, "-"); val = v; break;
			case GAME: n = T("Another game", "Anderes Spiel"); sprintf(v, "%d", game_count); val = v; break;
			case AGAIN: n = T("Restart the game", "Spiel neu starten"); break;
			case SWAP: n = T("Another disc", "Andere Disc einlegen"); break;
			}
			if (i == at) box(48, y - 2, 544, 27, 0xC0304878);
			text(60, y, i == at ? WHITE : GREY, n); text(i == OWN && i != at ? 588 - text_width(val) : 288, y, i == at ? GOLD : GREY, val);
		}
		text(60, 392, GREY, at == CD ? T("Left, right: swap the CD, the game goes on", "Links, rechts: CD wechseln, Spiel l\xE4uft") : at == OWN ? T("Left, right: which   A: change", "Links, rechts: welche   A: \xE4ndern") : T("L+R and Start: menu  X: save  Y: load", "L+R und Start: Men\xFC  X: sichern  Y: laden"));
		text(60, 418, GREY, T("L and Start: Select", "L und Start: Select")); text(60, 442, GOLD, port_by);
		show_note(); set_use(); screen_show(0);
		const u32 b = again_key(); const int d = b & CONT_DPAD_RIGHT ? 1 : b & CONT_DPAD_LEFT ? -1 : 0, ok = b & CONT_A;
		if (b & CONT_DPAD_DOWN) at = (at + 1) % ITEMS;
		if (b & CONT_DPAD_UP) at = (at + ITEMS - 1) % ITEMS;
		if (menu_at >= 0) at = menu_at, menu_at = -1;
		if (b & (CONT_B | CONT_START)) leave = 1;
		if (!d && !ok) continue;
		switch (at) {
		case GO: if (ok) leave = 1; break;
		case SAVE: if (ok) state_save(slot_now); else slot_now = (slot_now + d + SLOTS) % SLOTS; break;
		case LOAD: if (ok) { state_load(slot_now); leave = 1; } else slot_now = (slot_now + d + SLOTS) % SLOTS; break;
		case PLACE: set.place = (set.place + (d ? d : 1) + 3) % 3; change = 1; break;
		case LAYOUT: set.layout = (set.layout + (d ? d : 1) + LAYOUTS) % LAYOUTS; change = 1; break;
		case OWN: if (d) { own = (own + d + 6) % 6; break; } if (set.layout != LAYOUTS - 1) { memcpy(set.own, keys_of(), 6); set.layout = LAYOUTS - 1; }
			set.own[own] = (set.own[own] + 1) % KINDS; change = 1; break;
		case LOOK: set.filter = (set.filter + (d ? d : 1) + 4) % 4; change = 1; break;
		case SIZE: set.size = (set.size + (d ? d : 1) + SIZES) % SIZES; change = 1; break;
		case CD: if (pce.cd && cds() > 1) { const int k = next_cd(cd, d ? d : 1); if (k >= 0 && !drive_disc(k)) { cd = playing = k; say(T("The CD was swapped", "Die CD wurde gewechselt")); } } break;
		case GAME: if (ok && game_count > 1) { const int k = choose(1); if (k >= 0) { screen_dim = 0; run_one(k); leave = 1; } } break;
		case AGAIN: if (ok) { if (pce.cd) { if (playing >= 0) drive_disc(playing); pce_disc(); } else pce_reset(); pce.pads = 5; frames = 0; leave = 1; } break;
		case SWAP: if (ok) { if (swap_disc(0)) { screen_dim = 0; drive_changed(); run_one(game_count > 1 ? choose(0) : 0); leave = 1; } } break;
		}
	}
	if (change) set_save();
	wait_release();
	screen_dim = 0; sound_pause(0);
}

#ifdef PROFILE
/* PROFILE=n: where the program is, 4000 times a second, printed in picture n and counted from n - 180 on (tests/profile.py) */
#include <arch/timer.h>
static u16 *hits; static u32 hits_all; extern char _executable_start, _etext;
static void sample(irq_t c, irq_context_t *x, void *a) { (void)c; (void)a; timer_clear(TMU1); const u32 pc = (x->pc & 0x1FFFFFFF) - 0x0C010000; hits_all++; if (x->pc < (u32)&_etext && pc < 0x200000) hits[pc >> 4]++; }
static void profile(void) {
	static int state; if (!state && frames >= PROFILE - 180) { state = 1; hits = calloc(0x20000, 2); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
	if (state != 1 || frames < PROFILE) return;
	state = 2;
	timer_stop(TMU1); printf("PROF all %lu\n", (unsigned long)hits_all);
	for (int i = 0; i < 0x20000; i++) if (hits[i] * 8000 > (int)hits_all) printf("PROF %08x %d\n", 0x8C010000 + i * 16, hits[i]);
	printf("PROF end\n");
}
#endif

int main(void) {
#if defined(STATS) || defined(AUTO)
	scif_set_parameters(1562500, 1); scif_init();     /* what is measured must not wait for what it writes */
#endif
	dbgio_dev_select("scif");
	flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
	vid_set_mode(DM_640x480, PM_RGB565);
	make_icon();
	arcade_ram = memalign(32, 0x200000);
	if (screen_init() || drive_init() || sound_init() || jit_init()) { printf("PCE no memory\n"); return 1; }
#ifdef TEST_JIT
	jit_test();
#endif
	set_load(); set_use(); bram_load(); memcpy(bram_copy, pce.bram, 0x800);
	const u64 shown = timer_ms_gettime64();
	while (drive_state() == DRIVE_WAIT || timer_ms_gettime64() - shown < 2200) {
		middle(130, GOLD, "PC ENGINE CD"); middle(162, WHITE, T("Emulator for the Dreamcast", "Emulator f\xFCr die Dreamcast"));
		middle(226, WHITE, port_by); middle(290, GREY, T("No BIOS needed. GPL 3 or later", "Ohne BIOS. GPL 3 oder neuer"));
		screen_show(0);
		if (drive_state() != DRIVE_WAIT && held(0)) break;
#ifdef AUTO
		if (drive_state() != DRIVE_WAIT) break;
#endif
	}
	if (drive_state() != DRIVE_READY) swap_disc(1);
#ifdef AUTO
	int automatic = AUTO_FIRST; run_one(automatic);
#else
	run_one(game_count > 1 ? choose(0) : 0);
#endif
	say(T("L+R+Start: menu, buttons, save states", "L+R+Start: Men\xFC, Tasten, Spielst\xE4nde")); note_until += 3000;
	u32 done = blanks; int skipped = 0, dead = 0;
	u32 of = 0, drawn = 0, late_sum = 0, worst = 0, worst_drawn = 60, total_drawn = 0; u64 busy = 0, total = 0, second = timer_us_gettime64();
	for (;;) {
		const u32 b = held(0);
		frames++;
		if ((b & (TRIG_L | TRIG_R)) == (TRIG_L | TRIG_R)) {       /* both triggers and a button are for the emulator */
			if (b & CONT_START) menu_wanted = 1;
			else if (b & (CONT_X | CONT_Y)) { if (b & CONT_X) state_save(slot_now); else state_load(slot_now); while (held(0) & (CONT_X | CONT_Y)) thd_sleep(10); done = blanks; }
		}
		if (menu_wanted) { menu_wanted = 0; wait_release(); menu(); done = blanks; dead = 0; }
#ifdef STATE
		if (frames == STATE) state_save(0);
		if (frames == STATE + 100) state_load(0);
#endif
		press(0, b); for (int i = 1; i < 4; i++) press(i, held(i));
		scripted();
		if (pce.cd && drive_changed()) {           /* the lid was open: the program goes on with the other CD */
			int k = next_cd(game_count - 1, 1); if (k >= 0 && !drive_disc(k)) { playing = k; say(T("The CD was swapped", "Die CD wurde gewechselt")); }
		} else if (pce.cd && disc.tracks && drive_state() != DRIVE_READY) drive_out();
		/* A picture for each one of the television. Behind: the machine goes on, pictures are left out, at most three in a row */
		const s32 late = blanks - done; const int skip = late > 1 && skipped < 3;
		if (late > 8) done = blanks;
		skipped = skip ? skipped + 1 : 0; done++;
		const u64 from = timer_us_gettime64();
		pce_frame(!skip);
		static s16 out[1100 * 2]; const int n = sound_frame_end(out, 1100); sound_put(out, n);
		bram_frame();
		if (!skip) { screen_target(); show_note(); }
		if (bios_dead && ++dead == 60) say(T("This CD is not for the PC Engine", "Diese CD ist nicht f\xFCr die PC Engine"));
		busy += timer_us_gettime64() - from;
		if (!skip) { screen_show(1); drawn++; }
		while ((s32)(blanks - done) < 0) thd_sleep(1);
#ifdef PROFILE
		profile();
#endif
		if (++of == 60) {
			const u64 t = timer_us_gettime64(); const u32 ms = (t - second) / 1000; (void)late_sum;
#ifdef STATS
			printf("PCE %lu: %lu ms for 60 (busy %lu), %lu drawn, sound %d ahead %d holes, disc %lu reads %lu waits, pc %04x, code %lu blocks %lu flushes %lu written\n", (unsigned long)frames, (unsigned long)ms, (unsigned long)(busy / 1000), (unsigned long)drawn, sound_fill, sound_holes, (unsigned long)drive_stats.reads, (unsigned long)drive_stats.waits, cpu.pc, (unsigned long)jit_stats.blocks, (unsigned long)jit_stats.flushes, (unsigned long)jit_stats.hits);
#endif
			(void)ms; if (frames > 60) { if (busy / 1000 > worst) worst = busy / 1000; if (drawn < worst_drawn) worst_drawn = drawn; total += busy; total_drawn += drawn; }
			of = 0; busy = 0; drawn = 0; second = t;
		}
#ifdef AUTO
		if (frames >= AUTO) {
			u32 h = 2166136261u; for (int i = 0; i < 0x8000; i++) h = (h ^ vdc[0].vram[i]) * 16777619u;
			const int secs = frames / 60 - 1;
			printf("AUTO %d|%c|%s|%lu ms a second|worst %lu|drawn %lu of %d|worst %lu|holes %d|vram %08lx|pc %04x|dead %d\n", automatic, games[automatic].kind, games[automatic].title, (unsigned long)(total / 1000 / secs), (unsigned long)worst, (unsigned long)total_drawn, secs * 60, (unsigned long)worst_drawn, sound_holes, (unsigned long)h, cpu.pc, bios_dead);
			automatic += AUTO_STEP; if (automatic >= game_count) { printf("AUTO end\n"); for (;;) thd_sleep(1000); }
			worst = 0; worst_drawn = 60; total_drawn = 0; total = busy = 0; of = drawn = 0; sound_holes = 0; run_one(automatic); done = blanks; dead = 0; second = timer_us_gettime64();
		}
#endif
	}
}
void bios_note(const char *n, int ax, int bx, int cx, int dx, int a, int x, int y, int from) { printf("PCE %5lu %-10s ax %04x bx %04x cx %04x dx %04x  a %02x x %02x y %02x  from %04x\n", (unsigned long)frames, n, ax, bx, cx, dx, a, x, y, from); }
