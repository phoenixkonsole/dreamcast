/* The CD32 on the Dreamcast: start, choosing a disc, controllers, the menu, what is saved, and the pace.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include "dc.h"
#include <malloc.h>
#include <stdarg.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <dc/flashrom.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <dc/maple/controller.h>
#include <dc/maple/mouse.h>
#include <dc/maple/keyboard.h>
KOS_INIT_FLAGS(INIT_DEFAULT);
#ifndef KEYS
#define KEYS ""
#endif
uint8_t *ram, *rom, *ext;
static int german, menu_asked, new_start; static uint32_t pictures, dropped;
#define T(en, de) (german ? de : en)
void jit_sync(void *p, uint32_t n) {
#ifdef ALIGN
	extern void jit_slots(const char *, const u16 *, const u16 *); jit_slots("68020", p, (u16 *)((u8 *)p + n));
#endif
 icache_sync_range((uintptr_t)p & ~31u, n + 64); }
int sscanf(const char *s, const char *f, ...) { (void)s; (void)f; return 0; }    /* only KallistiOS asks for it, for terminals */
void serial_out(int c) {
#ifdef STATS
	static char b[128]; static int n; if (c != '\n' && c != '\r' && n < 126) { b[n++] = c; return; } b[n] = 0; if (n) printf("AROS %s\n", b); n = 0;
#endif
	(void)c;
}

/* ---- messages */
static char note[80]; static u64 note_until;
static void tell(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("CD32 %s\n", note); }
static void show_note(void) { if (timer_ms_gettime64() >= note_until) return; int w = video_text_width(note); video_box(320 - w / 2 - 12, 432, w + 24, 32, 0xC0101828); video_text(320 - w / 2, 436, WHITE, note); }
static void fatal(const char *s) { printf("CD32 stop: %s\n", s); for (;;) { video_text(320 - video_text_width(s) / 2, 220, WHITE, s); video_show(1); } }

/* ---- settings and what the CD32 keeps, on a memory card */
static struct { char id[4]; u8 whole, sharp, hands, fast, speed, spare[3]; } set = { "CDa1", 0, 0, 0, 3, 0 };
static u8 icon[512]; static const u16 icon_pal[5] = { 0x0000, 0xFD33, 0xFFFF, 0xF35D, 0xF888 };
static void make_icon(void) {                           /* a disc */
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
		int dx = x * 2 - 31, dy = y * 2 - 31, r = dx * dx + dy * dy, c = r > 900 || r < 30 ? 0 : r < 130 ? 2 : (dx > 0) == (dy > 0) && abs(dx) > abs(dy) / 2 && abs(dy) > abs(dx) / 2 ? 1 : r > 780 ? 3 : 4;
		icon[y * 16 + x / 2] |= x & 1 ? c : c << 4;
	}
}
static maple_device_t *card_with(const char *file, void **b, int *n) {
	maple_device_t *d, *first = NULL;
	for (int i = 0; (d = maple_enum_type(i, MAPLE_FUNC_MEMCARD)); i++) { if (!first) first = d; if (b && vmufs_read(d, file, b, n) >= 0 && *b) return d; }
	return first;
}
static int card_load(const char *file, void *to, int size) {
	void *b = NULL; int n = 0, ok = 0; vmu_pkg_t p; card_with(file, &b, &n);
	if (b && !vmu_pkg_parse(b, n, &p) && p.data_len >= size) { memcpy(to, p.data, size); ok = 1; }
	free(b); return ok;
}
static int card_save(const char *file, const char *text, const void *data, int size) {
	static vmu_pkg_t p; void *old = NULL; u8 *b = NULL; int n = 0, r = -1; maple_device_t *d = card_with(file, &old, &n); free(old); if (!d) return -1;
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "Amiga CD32"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "CD32");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b); return r < 0 ? -1 : (n + 511) / 512;
}
static u8 keep_copy[1024]; static volatile int keep_busy;
static void *keep_thread(void *a) { if (card_save("CD32_NVRAM", T("Saved games", "Spielst\xE4nde"), keep_copy, 1024) < 0) tell(T("No memory card: not saved", "Keine Speicherkarte: nicht gesichert")); else tell(T("Saved on the memory card", "Auf der Speicherkarte gesichert")); keep_busy = 0; return NULL; }
static void keep_frame(void) {                          /* two seconds after the last change, on the side */
	static int quiet; if (nvram_dirty) { nvram_dirty = 0; quiet = 100; return; } if (!quiet || --quiet) return;
	if (keep_busy) { quiet = 20; return; } memcpy(keep_copy, nvram, 1024); keep_busy = 1; thd_create(1, keep_thread, NULL);
}

/* ---- controllers */
static uint32_t held(int port) {
#ifdef MENU                                             /* for tests: a key every half second: u d l r a b m(enu) . */
	static u64 begin; if (!begin) begin = timer_ms_gettime64(); uint32_t t = timer_ms_gettime64() - begin;
	if (!port && t / 500 < sizeof MENU - 1 && t % 500 < 150) switch (MENU[t / 500]) { case 'u': return CONT_DPAD_UP; case 'd': return CONT_DPAD_DOWN; case 'l': return CONT_DPAD_LEFT; case 'r': return CONT_DPAD_RIGHT; case 'a': return CONT_A; case 'b': return CONT_B; case 'm': return CONT_START | 3 << 16; }
#endif
	maple_device_t *d = maple_enum_type(port, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? maple_dev_status(d) : NULL; if (!c) return 0;
	uint32_t b = c->buttons; if (c->ltrig > 80) b |= 1 << 16; if (c->rtrig > 80) b |= 1 << 17; return b;
}
static uint32_t held_any(void) { return held(0) | held(1) | held(2) | held(3); }
static void wait_release(void) { while (held_any() & (CONT_START | CONT_A | CONT_B)) thd_sleep(10); }
static uint32_t again_key(void) { static uint32_t last; static int n; uint32_t b = held_any(), r = b & ~last; if (b == last && b & 0xF0) { if (++n > 20 && n % 4 == 0) r = b & 0xF0; } else n = 0; last = b; return r; }
/* the keys of the keyboard, as USB numbers them, to those of the Amiga */
static const u8 amiga_key[] = { [4] = 0x20, 0x35, 0x33, 0x22, 0x12, 0x23, 0x24, 0x25, 0x17, 0x26, 0x27, 0x28, 0x37, 0x36, 0x18, 0x19, 0x10, 0x13, 0x21, 0x14, 0x16, 0x34, 0x11, 0x32, 0x15, 0x31,
	0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x44, 0x45, 0x41, 0x42, 0x40, 0x0B, 0x0C, 0x1A, 0x1B, 0x0D, 0x2B, 0x29, 0x2A, 0x00, 0x38, 0x39, 0x3A, 0x62, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
	[73] = 0x5F, [76] = 0x46, [79] = 0x4E, 0x4F, 0x4D, 0x4C, [84] = 0x5C, 0x5D, 0x4A, 0x5E, 0x43, 0x1D, 0x1E, 0x1F, 0x2D, 0x2E, 0x2F, 0x3D, 0x3E, 0x3F, 0x0F, 0x3C, [100] = 0x30 };
static int send_up = -1, send_at;                       /* a key that was chosen in the menu goes up again */
static void keyboards(void) {
	static u8 was[104]; static u8 wasmod; static const u8 mods[8] = { 0x63, 0x60, 0x64, 0x66, 0x63, 0x61, 0x65, 0x67 };
	maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_KEYBOARD); kbd_state_t *k = d ? maple_dev_status(d) : NULL; if (!k) return;
	for (unsigned i = 4; i < sizeof amiga_key; i++) { int on = k->key_states[i].is_down; if (on != was[i]) { was[i] = on; if (amiga_key[i] || i == 53) key_send(amiga_key[i] | (on ? 0 : 0x80)); } }
	u8 m = k->cond.modifiers.raw; for (int i = 0; i < 8; i++) if ((m ^ wasmod) >> i & 1) key_send(mods[i] | (m >> i & 1 ? 0 : 0x80)); wasmod = m;
}
/* hands 0: the pad of the CD32. 1: cross and A are a joystick, the stick is the mouse, L and R its buttons. 2: stick and A, B are the mouse */
static void pads(void) {
	pad[0] = pad[1] = 0; mouse_buttons = 0; int mice = 0;
	for (int i = 0; i < 2; i++) {
		maple_device_t *d = maple_enum_type(i, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? maple_dev_status(d) : NULL; if (!c) continue;
		uint32_t b = held(i), p = 0; int x = c->joyx, y = c->joyy, h = i ? 0 : set.hands;
		if (b & CONT_DPAD_UP) p |= P_UP; if (b & CONT_DPAD_DOWN) p |= P_DOWN; if (b & CONT_DPAD_LEFT) p |= P_LEFT; if (b & CONT_DPAD_RIGHT) p |= P_RIGHT;
		if (b & CONT_X) p |= P_GREEN; if (b & CONT_Y) p |= P_YELLOW; if (b & CONT_START) p |= P_PLAY;
		if (h < 2) { if (b & CONT_A) p |= P_RED; if (b & CONT_B) p |= P_BLUE; } else mouse_buttons |= (b & CONT_A ? 1 : 0) | (b & CONT_B ? 2 : 0);
		if (h) {
			static int fx, fy; mice = 1; if (b & 1 << 16) mouse_buttons |= 1; if (b & 1 << 17) mouse_buttons |= 2;
			if (abs(x) < 12) x = 0; if (abs(y) < 12) y = 0; fx += x * abs(x) / 24; fy += y * abs(y) / 24;      /* slow in the middle, fast at the end */
			mouse_move(fx / 64, fy / 64); fx %= 64; fy %= 64;
		} else { if (b & 1 << 16) p |= P_REW; if (b & 1 << 17) p |= P_FFW; if (x < -64) p |= P_LEFT; if (x > 64) p |= P_RIGHT; if (y < -64) p |= P_UP; if (y > 64) p |= P_DOWN; }
		pad[1 - i] = p;                                 /* the first player has port 2 of the Amiga */
	}
	maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_MOUSE); mouse_state_t *m = d ? maple_dev_status(d) : NULL;
	if (m) { mice = 1; mouse_move(m->dx, m->dy); if (m->buttons & MOUSE_LEFTBUTTON) mouse_buttons |= 1; if (m->buttons & MOUSE_RIGHTBUTTON) mouse_buttons |= 2; }
	pad_is_mouse = mice; keyboards();
	if (send_up >= 0 && (int)(pictures - send_at) >= 0) { key_send(send_up | 0x80); send_up = -1; }
}
static void scripted(void) {                            /* KEYS="60:red 90-120:right+red 200:lmb 300:k45", by the picture */
	static const struct { const char *n; int b; } key[] = { { "right", 1 }, { "left", 2 }, { "down", 4 }, { "up", 8 }, { "red", 16 }, { "blue", 32 }, { "green", 64 }, { "yellow", 128 }, { "play", 1024 }, { "lmb", 1 << 16 }, { "rmb", 2 << 16 } };
	for (const char *k = KEYS; *k; ) {
		char *e; int from = strtol(k, &e, 10), to = from + 6; if (*e == '-') to = strtol(e + 1, &e, 10); k = *e == ':' ? e + 1 : e;
		while (*k && *k != ' ') {
			int m = strcspn(k, "+ "), n = pictures;
			if (*k == 'k') { int c = strtol(k + 1, NULL, 16); if (n == from) key_send(c); if (n == to) key_send(c | 0x80); }
			else if (n >= from && n < to) for (unsigned j = 0; j < sizeof key / sizeof *key; j++) if ((int)strlen(key[j].n) == m && !memcmp(k, key[j].n, m)) { pad[1] |= key[j].b & 0xFFFF; mouse_buttons |= key[j].b >> 16; }
			k += m; if (*k == '+') k++; if (!m) break;
		}
		while (*k == ' ') k++;
	}
}

/* ---- the disc is changed: out, a second and a half, and in, as by hand */
static int swap_to = -2; static uint32_t swap_at;
static const char *disc_title(int i) { return i < 0 ? T("The CD in the drive", "Die CD im Laufwerk") : disc_list[i].title; }
static void swap(int i) { swap_to = i; swap_at = pictures + 75; cd_stop(); akiko_media(0); }
static void discs_frame(void) {
	if (swap_to > -2) { if (pictures < swap_at) return; int i = swap_to; swap_to = -2; if (drive_choose(i)) tell(T("This disc cannot be read", "Diese Disc ist nicht lesbar")); else if (i >= 0) tell("%.40s", disc_title(i)); }
	if (drive_now >= 0 && drive_state() >= DRIVE_OPEN && pictures % 100 == 0) tell("%s", T("Put the disc of the emulator back", "Lege die Disc des Emulators wieder ein"));
	int n = drive_poll(); if (n) { akiko_media(n > 0); if (drive_now < 0) tell("%s", n > 0 ? T("The CD is there", "Die CD ist da") : T("The CD is out", "Die CD ist drau\xDF""en")); }
}

/* ---- a saved state, in memory until the console is switched off */
static int state_disc; static void waiting(const char *s) { video_text(320 - video_text_width(s) / 2, 224, WHITE, s); video_show(1); }
static void save(void) {
	if (swap_to > -2) { tell("%s", T("Not while a disc is changed", "Nicht beim Wechseln der CD")); return; }
	waiting(T("Saving the state ...", "Stand wird gesichert ...")); u64 t = timer_ms_gettime64(); uint32_t n = state_save(); state_disc = drive_now;
	if (n) tell(T("State saved: %lu KB, until you switch off", "Stand gesichert: %lu KB, bis zum Ausschalten"), (unsigned long)n >> 10); else tell("%s", T("Not enough memory for a state", "Zu wenig Speicher f\xFCr einen Stand"));
	printf("CD32 state: %lu KB in %lu ms\n", (unsigned long)n >> 10, (unsigned long)(timer_ms_gettime64() - t));
}
static int back(void) {                                 /* to the state, and to the disc that was in the drive */
	if (!state_there()) { tell("%s", T("No state was saved", "Kein Stand gesichert")); return 0; }
	waiting(T("Loading the state ...", "Stand wird geladen ...")); swap_to = -2;
	if (drive_now != state_disc) {
		drive_choose(state_disc); for (int i = 0; i < 500 && drive_state() == DRIVE_WAIT; i++) thd_sleep(10);
		if (drive_state() != DRIVE_READY) { tell("%s", T("Its disc is not there", "Die CD dazu ist nicht da")); return 0; }
		drive_poll();
	}
	u64 t = timer_ms_gettime64(); state_load(); tell("%s", T("State loaded", "Stand geladen")); printf("CD32 state loaded in %lu ms\n", (unsigned long)(timer_ms_gettime64() - t)); return 1;
}

/* ---- menus */
static void from_disc(int i) { if (i < 0) { set.hands = 0; return; } set.hands = disc_list[i].hands; fast_on = disc_list[i].fast; ntsc = disc_list[i].tv == 1; }
static int letter(int i) {                             /* what a title begins with; all that is no letter is one group */
	static const char plain[] = "AAAAAA.CEEEEIIII.NOOOOO..UUUUY.S"; u8 c = i < discs ? (u8)disc_list[i].title[0] : 255;
	if (i >= discs) return 1; if (c >= 0xC0) c = c == 0xFF ? 'Y' : plain[c & 31]; if (c >= 'a' && c <= 'z') c -= 32;
	return c >= 'A' && c <= 'Z' ? c : 0;
}
static int choose(const char *what, int at) {           /* a disc of the list; its last line is the real CD. -2: none */
	int all = discs + 1; if (at < 0) at = discs ? 0 : discs; wait_release();
	for (again_key(); ; ) {
		int top = at - 6; if (top > all - 13) top = all - 13; if (top < 0) top = 0; char v[40];
		video_text(60, 24, GOLD, "AMIGA CD32"); video_text(204, 24, GREY, what);
		for (int i = 0; i < 13 && top + i < all; i++) { int y = 62 + i * 28, k = top + i; char t[45]; sprintf(t, "%.44s", disc_title(k < discs ? k : -1)); if (k == at) video_box(48, y - 2, 544, 28, 0xFF304878); video_text(60, y, k == at ? WHITE : GREY, t); }
		sprintf(v, "%d / %d", at + 1, all); video_text(60, 436, GREY, v); video_text(228, 436, GREY, all > 13 ? T("A: choose  B: back   L R: A-Z", "A: nehmen  B: zur\xFC""ck   L R: A-Z") : T("A: choose   B: back", "A: nehmen   B: zur\xFC""ck"));
		video_show(1); uint32_t b = again_key();
		if (b & CONT_DPAD_DOWN) at = (at + 1) % all; if (b & CONT_DPAD_UP) at = (at + all - 1) % all;
		if (b & CONT_DPAD_RIGHT) at = at + 13 < all ? at + 13 : all - 1; if (b & CONT_DPAD_LEFT) at = at > 13 ? at - 13 : 0;
		if (b & 2 << 16) { int l = letter(at); while (at < all - 1 && letter(at) == l) at++; }       /* R: to the next letter, L: to the start of this one or of the one before */
		if (b & 1 << 16 && at) { int l = letter(--at); while (at && letter(at - 1) == l) at--; }
		if (b & (CONT_A | CONT_START)) break; if (b & CONT_B) { wait_release(); return -2; }
	}
	wait_release(); return at < discs ? at : -1;
}
static void menu(void) {
	enum { GO, SAVE, BACK, SWAP, OTHER, HANDS, KEY, LOOK, DOTS, TV, MEMORY, SPEED, AGAIN, ITEMS };
	static const struct { const char *n; u8 k; } send[] = { { "Space", 0x40 }, { "Return", 0x44 }, { "Esc", 0x45 }, { "F1", 0x50 }, { "F2", 0x51 }, { "F3", 0x52 }, { "F4", 0x53 }, { "F5", 0x54 }, { "F6", 0x55 }, { "F7", 0x56 }, { "F8", 0x57 }, { "F9", 0x58 }, { "F10", 0x59 }, { "Help", 0x5F }, { "1", 1 }, { "2", 2 }, { "3", 3 }, { "4", 4 }, { "Y", 0x15 }, { "N", 0x36 }, { "P", 0x19 }, { "Q", 0x10 }, { "S", 0x21 } };
	static const char *const hands[3][2] = { { "CD32 pad", "CD32-Pad" }, { "Joystick, stick: mouse", "Joystick, Stick: Maus" }, { "Mouse, A B: its buttons", "Maus, A B: ihre Tasten" } };
	static int key; int at = 0, change = 0, leave = 0; const int keys = sizeof send / sizeof *send;
	sound_pause(1); wait_release(); again_key();
	while (!leave) {
		video_text(60, 30, GOLD, "AMIGA CD32"); if (drive_now >= -1) { char t[40]; snprintf(t, sizeof t, "%.32s", disc_title(drive_now)); video_text(204, 30, GREY, t); }
		for (int i = 0, y = 68; i < ITEMS; i++, y += 28) {
			const char *n = "", *v = ""; char b[40];
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case SAVE: n = T("Save the state", "Stand sichern"); v = T("until you switch off", "bis zum Ausschalten"); break;
			case BACK: n = T("Load the state", "Stand laden"); v = state_there() ? "" : T("none yet", "noch keiner"); break;
			case SWAP: n = T("Change the disc", "CD wechseln"); v = T("the program goes on", "das Programm l\xE4uft weiter"); break;
			case OTHER: n = T("Start another", "Andere starten"); break;
			case HANDS: n = T("Controller", "Controller"); v = hands[set.hands][german]; break;
			case KEY: n = T("Press a key", "Taste dr\xFC""cken"); sprintf(b, "< %s >", send[key].n); v = b; break;
			case LOOK: n = T("Picture", "Bild"); v = set.whole ? T("Whole", "Ganz") : T("Large", "Gro\xDF"); break;
			case DOTS: n = T("Dots", "Punkte"); v = set.sharp ? T("Sharp", "Scharf") : T("Soft", "Weich"); break;
			case TV: n = T("Television", "Fernseher"); v = ntsc ? "NTSC, 60 Hz" : "PAL, 50 Hz"; break;
			case MEMORY: n = T("Memory", "Speicher"); sprintf(b, T("%d MB, after a new start", "%d MB, nach Neustart"), 2 + 2 * fast_on); v = b; break;
			case SPEED: n = T("Show the speed", "Tempo zeigen"); v = set.speed ? T("Yes", "Ja") : T("No", "Nein"); break;
			case AGAIN: n = T("Start again", "Neu starten"); break;
			}
			if (i == at) video_box(48, y - 2, 544, 28, 0xFF304878); video_text(60, y, i == at ? WHITE : GREY, n); video_text(260, y, i == at ? GOLD : GREY, v);
		}
		show_note(); video_show(1); uint32_t b = again_key(); int side = b & CONT_DPAD_LEFT ? -1 : b & CONT_DPAD_RIGHT ? 1 : 0, a = b & CONT_A, ok = a || side;
		if (b & CONT_DPAD_DOWN) at = (at + 1) % ITEMS; if (b & CONT_DPAD_UP) at = (at + ITEMS - 1) % ITEMS; if (b & (CONT_B | CONT_START)) leave = 1; if (!ok) continue;
		switch (at) {
		case GO: if (a) leave = 1; break;
		case SAVE: if (a) { save(); leave = 1; } break; case BACK: if (a) leave = back(); break;
		case SWAP: if (a) { int i = choose(T("Change the disc", "CD wechseln"), drive_now); if (i > -2) { swap(i); leave = 1; } again_key(); } break;
		case OTHER: if (a) { int i = choose(T("Start a disc", "CD starten"), drive_now); if (i > -2) { from_disc(i); drive_choose(i); new_start = leave = 1; } again_key(); } break;
		case HANDS: set.hands = (set.hands + (side < 0 ? 2 : 1)) % 3; change = 1; break;
		case KEY: if (a) { key_send(send[key].k); send_up = send[key].k; send_at = pictures + 5; leave = 1; } else key = (key + side + keys) % keys; break;
		case LOOK: set.whole ^= 1; change = 1; break; case DOTS: set.sharp ^= 1; change = 1; break;
		case TV: ntsc ^= 1; break; case MEMORY: fast_on = (fast_on + (side < 0 ? 3 : 1)) & 3; break;
		case SPEED: set.speed ^= 1; change = 1; break; case AGAIN: if (a) new_start = leave = 1; break;
		}
		video_zoom = !set.whole; video_sharp = set.sharp;
	}
	if (change) card_save("CD32_SET", T("Settings", "Einstellungen"), &set, sizeof set);
	wait_release(); sound_pause(0);
}

#ifdef STATS
static void crash(irq_t code, irq_context_t *c, void *a) {
	dbgio_printf("CD32 crash %x at %08lx pr %08lx, program at %06lx\n", (int)code, (unsigned long)c->pc, (unsigned long)c->pr, (unsigned long)cpu_pc());
	for (int i = -24; i < 8; i++) dbgio_printf(" %04x", ((uint16_t *)(c->pc & ~1u))[i]); dbgio_printf("\n");
	for (int i = 0; i < 16; i++) dbgio_printf(" r%d %08lx", i, (unsigned long)c->r[i]); dbgio_printf("\n"); arch_exit();
}
#endif
static int load(const char *name, uint8_t *to) { file_t f = fs_open(name, O_RDONLY); int n = f < 0 ? -1 : fs_read(f, to, ROM_SIZE); if (f >= 0) fs_close(f); return n == (int)ROM_SIZE ? 0 : -1; }
#ifdef PROFILE
#include "dcprofile.h"
#endif
#ifndef DISC
#define DISC 0
#endif

int main(void) {
	flashrom_syscfg_t cfg; dbgio_dev_select("scif"); dbglog_set_level(DBG_CRITICAL);
	german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
	/* a European television shows the 50 pictures of a PAL Amiga as they are */
	vid_set_mode(vid_check_cable() != CT_VGA && flashrom_get_region() == FLASHROM_REGION_EUROPE ? DM_640x480_PAL_IL : DM_640x480, PM_RGB565);
	ram = memalign(32, RAM_SIZE + 32); rom = memalign(32, ROM_SIZE + 32); ext = memalign(32, ROM_SIZE + 32); make_icon();
	{ const char *w = !ram || !rom || !ext ? "memory" : video_init() ? "picture" : sound_init() ? "sound" : drive_init() ? "drive" : NULL; if (w) { printf("CD32 no %s, %d discs, %u KB left\n", w, discs, (unsigned)(mallinfo().fordblks + 0x8D000000 - (u32)sbrk(0) - 65536) >> 10); return 1; } }
	if (load("/cd/AROS.ROM", rom) || load("/cd/AROS.EXT", ext)) fatal(T("The system is not on this disc", "Das System fehlt auf dieser Disc"));
	{ __typeof__(set) s; if (card_load("CD32_SET", &s, sizeof s) && !memcmp(s.id, set.id, 4)) set = s; set.hands %= 3; fast_on = 3; }
	card_load("CD32_NVRAM", nvram, sizeof nvram); video_zoom = !set.whole; video_sharp = set.sharp;
#ifdef STATS
	static const irq_t bad[] = { EXC_ILLEGAL_INSTR, EXC_SLOT_ILLEGAL_INSTR, EXC_DATA_ADDRESS_READ, EXC_DATA_ADDRESS_WRITE, EXC_DTLB_MISS_READ, EXC_DTLB_MISS_WRITE };
	for (int i = 0; i < 6; i++) irq_set_handler(bad[i], crash, NULL);
#endif
#ifdef ALIGN
	{ static char b[8] __attribute__((aligned(4))); int *volatile p = (int *)(b + 1); volatile int seen = *p; (void)seen; }    /* proof that the check works: one line here */
#endif
	int first = discs ? DISC % discs : -1;
#if !defined STATS && !defined PROFILE
	if (discs != 1) while ((first = choose(discs ? T("Choose a disc", "CD ausw\xE4hlen") : T("Put in a CD and press A", "CD einlegen und A dr\xFC""cken"), discs ? 0 : -1)) == -2) ;
#endif
	from_disc(first); drive_choose(first);
	memset(ram, 0, RAM_SIZE); machine_reset(); if (drive_poll() > 0) cd_present = 1;
	printf("CD32 memory: %u KB left\n", (unsigned)(mallinfo().fordblks + 0x8D000000 - (u32)sbrk(0) - 65536) >> 10);
	u64 due = timer_us_gettime64(), second = due, busy = 0; uint32_t of = 0, was = clk, skipped = 0; char speed[24] = "";
	for (;;) {
		pictures++; { uint32_t b = held_any(); menu_asked = b >> 16 == 3 && b & CONT_START; }
		if (menu_asked) {
			menu(); due = second = timer_us_gettime64(); busy = 0; of = 0; dropped = 0;
			if (new_start) { new_start = 0; cd_stop(); memset(ram, 0, RAM_SIZE); int there = drive_state() == DRIVE_READY && swap_to == -2; machine_reset(); cd_present = there; int n = drive_poll(); if (n > 0) cd_present = 1; }
			was = clk; continue;
		}
		pads(); if (KEYS[0]) scripted(); discs_frame();
		u64 t0 = timer_us_gettime64(); machine_frame(); sound_frame();
		uint32_t took = (uint32_t)((u64)(clk - was) * 1000000 / 3546895); was = clk; due += took;          /* so long this picture stood on an Amiga */
		if (!fb_skip) { show_note(); if (set.speed) video_text(24, 24, GOLD, speed); video_show(0); }
		u64 now = timer_us_gettime64(); busy += now - t0; s64 late = now - due;
		if (fb_skip) skipped++; else skipped = 0;
		if (late > 200000) { due = now - 100000; }         /* too slow for longer: the time that is lost is not made up for. Less than a picture late: an easy one may follow */
		fb_skip = late > (s64)took * 5 / 4 && skipped < (late > 80000 ? 6 : 3);     /* the speed and the music come first */
		dropped += fb_skip;
		if (now + 1500 < due) thd_sleep((due - now) / 1000);
		keep_frame();
#ifdef PROFILE
		profile();
#endif
		if (++of == 50) {
			u64 t = timer_us_gettime64(); int real = (int)(t - second) / 1000, want = took * 50 / 1000;
			sprintf(speed, "%d%% %d/s", real <= want + 10 ? 100 : want * 100 / real, (int)(50 - dropped) * 1000 / (real ? real : 1));
#ifdef STATS
			printf("CD32 %lu: %d ms for %d, busy %lu, dropped %lu, wait %u, lines %u, pc %06lx, jit %lu blocks %lu KB %lu flushes, sound late %u early %u lead %d, disc %u %u\n", (unsigned long)pictures, real, want, (unsigned long)busy / 1000, (unsigned long)dropped, video_stats.us_wait / 1000, video_stats.lines,
			       (unsigned long)cpu_pc(), (unsigned long)jit_info(0), (unsigned long)jit_info(1) >> 10, (unsigned long)jit_info(2), sound_stats.late, sound_stats.early, sound_stats.lead, drive_stats.reads, drive_stats.errors);
#endif
			second = t; busy = 0; of = 0; dropped = 0; video_stats.us_wait = video_stats.lines = 0;
		}
	}
}
