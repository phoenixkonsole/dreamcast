/* The Saturn emulator on the Dreamcast: start, controllers, menu, memory cards and save states.
 * GPL v2 or later.
 *
 * For tests: KEYS="60:start 300:a" presses buttons by the picture, STATS=1 prints what a second costs,
 * STATE=n saves in picture n and the next ones and loads later. */
#include <dc/scif.h>
#include <kos.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <dc/sd.h>
#include <dc/flashrom.h>
#include <kos/blockdev.h>
#include <fat/fs_fat.h>
#include <stdlib.h>
#include <string.h>
#include "sh2core.h"
#include "sh2int.h"
#include "vdp1.h"
#include "vdp2.h"
#include "cs2.h"
#include "cdbase.h"
#include "m68kc68k.h"
#include "peripheral.h"
#include "scsp.h"
#include "yabause.h"
#include "saturn.h"
#include "m68kjit.h"
#include "disc.h"
#include "dcdisc.h"
#include "video.h"
#include "pack.h"
#include "sh2jit.h"
#ifndef KEYS
#define KEYS ""
#endif

KOS_INIT_FLAGS(INIT_DEFAULT);

extern VideoInterface_struct VIDPowerVR;
#ifndef SH2_CORE
#define SH2_CORE -1
#endif
SH2Interface_struct *SH2CoreList[] = { &SH2Jit, &SH2DebugInterpreter, NULL };
VideoInterface_struct *VIDCoreList[] = { &VIDPowerVR, NULL };
CDInterface *CDCoreList[] = { &SaturnDisc, NULL };
PerInterface_struct *PERCoreList[] = { &PERDummy, NULL };
M68K_struct *M68KCoreList[] = { &M68KC68K, NULL };
void YuiSwapBuffers(void) { }
void YuiErrorMsg(const char *s) { printf("SAT error: %s\n", s); }
int YabThreadStart(unsigned id, void (*f)(void *), void *a) { return -1; } void YabThreadSleep(void) { } void YabThreadWake(unsigned id) { } void YabThreadWait(unsigned id) { } void YabThreadYield(void) { } void YabThreadRemoteSleep(unsigned id) { }
u8 *saturn_ram(void) { u8 *p = memalign(0x100000, 0x200000); if (p) memset(p, 0, 0x200000); return p; }
void sound_pause(int on);

static int german;
#define T(en, de) (german ? de : en)
#define WHITE 0xFFFFFFFF
#define GREY  0xFFA0A8B8
#define GOLD  0xFFFFC040

/* ---- a message for some seconds, over the picture */
static char note[80]; static u64 note_until;
static void say(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("SAT %s\n", note); }
static void show_note(void) {
	if (timer_ms_gettime64() >= note_until) return;
	int w = video_text_width(note);
	video_box(320 - w / 2 - 12, 436, w + 24, 32, 0xC0101828); video_text(320 - w / 2, 440, WHITE, note);
}

/* ---- who made it */
static const char port_by[] = "Dreamcast Port by Pascal Papara", tested_by[] = "Tested by Will Fowler";
static void middle(int y, u32 color, const char *s) { video_text(320 - video_text_width(s) / 2, y, color, s); }

/* ---- settings, the same for all discs */
enum { LAYOUTS = 4 };
static const char *const pad_name[] = { "-", "A", "B", "C", "X", "Y", "Z", "L", "R", "Start" };
#ifndef FIRST_LAYOUT
#define FIRST_LAYOUT 0
#endif
static struct { char id[4]; u8 filter, full, place, layout, own[6]; } set = { "SAC1", 0, 0, 0, FIRST_LAYOUT, { 1, 2, 4, 3, 7, 8 } };
static const u8 layout[LAYOUTS - 1][6] = {    /* A B X Y L R of the Dreamcast */
	{ 1, 2, 3, 4, 7, 8 },                     /* adventures: A does, B goes back */
	{ 1, 2, 4, 5, 3, 6 },                     /* six buttons: C and Z on the triggers */
	{ 3, 2, 1, 5, 7, 8 },                     /* driving: C is the pedal, below the thumb */
};
static const char *layout_name(int n) { return n == 0 ? "Adventure" : n == 1 ? T("Six buttons", "Sechs Tasten") : n == 2 ? T("Driving", "Rennspiel") : T("Own", "Eigene"); }
static const u8 *keys_of(void) { return set.layout < LAYOUTS - 1 ? layout[set.layout] : set.own; }

/* ---- memory cards */
static u8 icon[512];
static const u16 icon_pal[4] = { 0x0000, 0xF248, 0xF8BF, 0xFFFF };
static void make_icon(void) {                 /* a planet with its ring */
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
		int dx = 2 * x - 31, dy = 2 * y - 31, d = dx * dx + dy * dy, r = dx * dx / 4 + (dy + dx / 3) * (dy + dx / 3) * 5;
		int c = d < 330 ? dx + dy < -10 ? 2 : 1 : 0;
		if (r > 160 && r < 235 && (d >= 330 || dy + dx / 3 > 0)) c = 3;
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
static int card_save(const char *file, const char *text, const void *data, int size) {      /* blocks that it takes, or -1 */
	static vmu_pkg_t p; void *old = NULL; u8 *b = NULL; int n = 0, r = -1;
	maple_device_t *d = card_with(file, &old, &n); free(old);
	if (!d) return -1;
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "Sega Saturn"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "SATURNDC");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b);
	return r < 0 ? -1 : (n + 511) / 512;
}
static const char *file_of(const char *kind) {       /* 12 characters: the kind and the product number */
	static char f[16]; int n = sprintf(f, "%s", kind);
	for (const char *p = disc.product; *p && p < disc.product + 10 && n < 12; p++) if ((*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z')) f[n++] = *p;
	f[n] = 0;
	return f;
}
static void set_load(void) { int n; void *p = card_load("SATURN_SET", &n); if (p && n >= (int)sizeof set && !memcmp(p, "SAC1", 4)) memcpy(&set, p, sizeof set); free(p); set.layout %= LAYOUTS; set.filter %= FILTERS; set.place %= 3; }
static void set_save(void) { card_save("SATURN_SET", T("Settings", "Einstellungen"), &set, sizeof set); }

/* the backup memory of the Saturn; it is written on the side, two seconds after the program's last write */
static u8 bup_copy[0x10000], bup_packed[0x8000 + 600]; static char bup_file[16]; static volatile int bup_busy;
static void bup_load(void) {
	int n; u8 *p = card_load(file_of("SB"), &n);
	if (p && !unpack(p, n, bup_copy, 0x10000)) { memcpy(BupRam, bup_copy, 0x10000); printf("SAT backup memory: loaded\n"); }
	free(p);
}
static void *bup_thread(void *a) {
	int n = pack(bup_copy, 0x10000, bup_packed, sizeof bup_packed), r = n ? card_save(bup_file, disc.title, bup_packed, n) : -1;
	if (r < 0) say(T("No memory card with free space: the game cannot save", "Keine Speicherkarte mit Platz: Spielstand nicht gesichert"));
	else say(T("Saved on the memory card, %d blocks", "Auf der Speicherkarte gesichert, %d Bl\xF6""cke"), r);
	bup_busy = 0;
	return NULL;
}
static void bup_frame(void) {
	static int seen, quiet;
	if (saturn_saved != seen) { seen = saturn_saved; quiet = 120; return; }
	if (!quiet || --quiet) return;
	if (bup_busy) { quiet = 30; return; }
	memcpy(bup_copy, BupRam, 0x10000); strcpy(bup_file, file_of("SB")); bup_busy = 1;
	thd_create(1, bup_thread, NULL);
}

/* ---- save states: always in memory, and on a card if that is wanted */
enum { P_MEMORY, P_SD, P_VMU };
#define SLOTS 3
#define PAGES 256
/* The pages of a state lie where there is room: in the memory of the console, in that of the sound chip, whose upper half nobody
 * needs, and if that is not enough in the texture memory. When all is full the oldest state gives way. */
static struct { u32 packed, at[PAGES]; u32 age; } slot[SLOTS], fresh; static int slot_now;
u32 video_lend(u32 bytes); extern int sound_off;
#define SOUND_PAGES 0x00100000
#define KEEP_FREE (160 << 10)                 /* for the memory cards and the like */
static u32 memory_left(void) { return mallinfo().fordblks + 0x8D000000 - (u32)sbrk(0) - 65536; }
static int in_use(u32 at) {
	for (int k = 0; k <= SLOTS; k++) { u32 *p = k == SLOTS ? fresh.at : slot[k].at; for (int i = 0; i < PAGES; i++) if (p[i] == at) return 1; }
	return 0;
}
static u32 lent[64]; static int lents, gone;   /* gone: the state that gave way, from 1 */
static void drop(u32 *at) {
	for (int i = 0; i < PAGES; i++) { if (at[i] >> 24 == 0x8C || at[i] >> 24 == 0x8D) free((void *)at[i]); at[i] = 0; }
	int k = 0; while (k < lents && !in_use(lent[k])) k++;
	if (lents && k == lents) { lents = 0; video_lend(0); }
}
static u32 new_page(void) {
	for (;;) {
		if (memory_left() <= KEEP_FREE + SATURN_PAGE) disc_let_go();
		void *p = memory_left() > KEEP_FREE + SATURN_PAGE ? malloc(SATURN_PAGE) : NULL; if (p) return (u32)p;
		for (u32 a = SOUND_PAGES; a < 0x00200000; a += SATURN_PAGE) if (!in_use(a)) return a;
		for (int k = 0; k < lents; k++) if (!in_use(lent[k])) return lent[k];
		int old = -1; for (int k = 0; k < SLOTS; k++) if (slot[k].packed && (old < 0 || slot[k].age < slot[old].age)) old = k;
		if (old >= 0) { if (slot[old].age) gone = old + 1; slot[old].packed = 0; drop(slot[old].at); continue; }
		u32 v = lents < 64 ? video_lend(SATURN_PAGE) : 0; if (!v) return 0;
		return lent[lents++] = v;
	}
}
static u32 *paging;
static int page_io(u32 n, void *p, int load) {
	if (n >= PAGES || (!paging[n] && (load || !(paging[n] = new_page())))) return -1;
	const u32 a = paging[n];
	if (a < 0x01000000) { if (load) spu_memread(p, a, SATURN_PAGE); else spu_memload_sq(a, p, SATURN_PAGE); }
	else { u32 *to = load ? p : (u32 *)a; const u32 *from = load ? (u32 *)a : p; for (int i = SATURN_PAGE / 4; i--; ) *to++ = *from++; }
	return 0;
}
static const char *place_name(int p) { return p == P_MEMORY ? T("Console, until power-off", "Konsole, bis zum Aus") : p == P_SD ? T("SD card", "SD-Karte") : T("Memory card (VMU)", "Speicherkarte (VMU)"); }
static int sd_ready(void) {
	static int ok; static kos_blockdev_t dev; uint8_t type;
	if (ok) return 1;
	if (sd_init() || sd_blockdev_for_partition(0, &dev, &type)) return 0;
	fs_fat_init();
	return ok = !fs_fat_mount("/sd", &dev, FS_FAT_MOUNT_READWRITE);
}
static const char *sd_name(int s) { static char n[64]; snprintf(n, sizeof n, "/sd/%s.%d", file_of("SS"), s + 1); return n; }
static void state_save(int s) {
	static u32 age;
	const int sounds = !sound_off; if (sounds) sound_pause(1);
	/* the state that is there now stays until the new one is complete, if there is room for both */
	gone = 0; slot[s].age = 0; paging = fresh.at; u32 n = saturn_pack_pages(page_io);
	if (sounds) sound_pause(0);
	if (!n) { drop(fresh.at); say(T("The state could not be saved", "Speichern nicht m\xF6glich")); return; }
	slot[s].packed = 0; drop(slot[s].at);
	memcpy(slot[s].at, fresh.at, sizeof fresh.at); memset(fresh.at, 0, sizeof fresh.at);
	slot[s].packed = n; slot[s].age = ++age;
	if (gone && !set.place) say(T("State %d saved, no room for state %d any more", "Stand %d gespeichert, kein Platz mehr f\xFCr Stand %d"), s + 1, gone);
	else say(T("State %d saved", "Stand %d gespeichert"), s + 1);
	paging = slot[s].at;
	if (set.place == P_SD) {
		FILE *f = sd_ready() ? fopen(sd_name(s), "wb") : NULL; int ok = !!f;
		for (u32 at = 0; ok && at < n; at += SATURN_PAGE) ok = !page_io(at / SATURN_PAGE, saturn_page, 1) && fwrite(saturn_page, n - at < SATURN_PAGE ? n - at : SATURN_PAGE, 1, f) == 1;
		if (f && fclose(f)) ok = 0;
		if (ok) fs_fat_sync("/sd");
		say(ok ? T("State %d saved on the SD card", "Stand %d auf der SD-Karte gespeichert") : T("State %d: only in the console, no SD card", "Stand %d: nur in der Konsole, keine SD-Karte"), s + 1);
	} else if (set.place == P_VMU) {
		u8 *b = n < 100 << 10 ? malloc(n + SATURN_PAGE) : NULL; int r = -1;
		if (b) { for (u32 at = 0; at < n; at += SATURN_PAGE) { page_io(at / SATURN_PAGE, saturn_page, 1); memcpy(b + at, saturn_page, SATURN_PAGE); } r = card_save(file_of(s == 0 ? "S1" : s == 1 ? "S2" : "S3"), disc.title, b, n); free(b); }
		say(r > 0 ? T("State %d saved on the memory card", "Stand %d auf der Speicherkarte gespeichert") : T("State %d: only in the console, it needs %d blocks", "Stand %d: nur in der Konsole, er braucht %d Bl\xF6""cke"), s + 1, (int)(n + 1200) / 512);
	}
	int where[3] = { 0 }; for (int i = 0; i < PAGES; i++) if (slot[s].at[i]) where[slot[s].at[i] < 0x01000000 ? 1 : slot[s].at[i] >> 24 == 0xA4 ? 2 : 0]++;
	printf("SAT state: %u bytes, %d pages in memory, %d in the sound chip's, %d in the video chip's, %u KB left\n", (unsigned)n, where[0], where[1], where[2], (unsigned)memory_left() >> 10);
}
static void state_load(int s) {
	paging = slot[s].at;
	if (!slot[s].packed && set.place) {           /* from the card */
		u32 n = 0; int ok = 0;
		if (set.place == P_VMU) {
			int c = 0; u8 *b = card_load(file_of(s == 0 ? "S1" : s == 1 ? "S2" : "S3"), &c);
			if (b) for (n = c, ok = 1; ok && (u32)c > 0; c -= c < SATURN_PAGE ? c : SATURN_PAGE) { u32 at = n - c; memcpy(saturn_page, b + at, c < SATURN_PAGE ? c : SATURN_PAGE); ok = !page_io(at / SATURN_PAGE, saturn_page, 0); }
			free(b);
		} else if (sd_ready()) {
			FILE *f = fopen(sd_name(s), "rb"); size_t k;
			if (f) { for (ok = 1; ok && (k = fread(saturn_page, 1, SATURN_PAGE, f)); n += k) ok = !page_io(n / SATURN_PAGE, saturn_page, 0); fclose(f); }
		}
		if (ok && n > 32) slot[s].packed = n; else drop(slot[s].at);
	}
	if (!slot[s].packed) { say(T("State %d is empty", "Stand %d ist leer"), s + 1); return; }
	const int sounds = !sound_off; if (sounds) sound_pause(1);
	const int bad = saturn_unpack_pages(page_io, slot[s].packed);
	if (sounds) sound_pause(0);
	if (bad) { say(T("This state cannot be loaded", "Dieser Stand ist nicht lesbar")); return; }
	say(T("State %d loaded", "Stand %d geladen"), s + 1);
}

/* ---- controllers */
static PerPad_struct *pad[2];
static u32 held(int port) {                    /* buttons of a controller, triggers and stick as buttons */
	maple_device_t *d = maple_enum_type(port, MAPLE_FUNC_CONTROLLER); cont_state_t *c = d ? maple_dev_status(d) : NULL;
	if (!c) return 0;
	u32 b = c->buttons;
	if (c->ltrig > 90) b |= 1 << 16;
	if (c->rtrig > 90) b |= 1 << 17;
	if (b & CONT_C) b |= 1 << 16;                /* an arcade stick has two buttons more and no triggers */
	if (b & CONT_Z) b |= 1 << 17;
	/* a stick has no edges: eight directions, a slant counts from 22 degrees */
	int x = c->joyx, y = c->joyy, ax = abs(x), ay = abs(y);
	if (ax * ax + ay * ay > 48 * 48) { if (ax * 5 > ay * 2) b |= x < 0 ? CONT_DPAD_LEFT : CONT_DPAD_RIGHT; if (ay * 5 > ax * 2) b |= y < 0 ? CONT_DPAD_UP : CONT_DPAD_DOWN; }
	return b;
}
static const struct { u8 i, m; } bit[10] = { { 0, 0 }, { 0, 4 }, { 0, 1 }, { 0, 2 }, { 1, 0x40 }, { 1, 0x20 }, { 1, 0x10 }, { 1, 8 }, { 1, 0x80 }, { 0, 8 } };
static const u32 dc_button[6] = { CONT_A, CONT_B, CONT_X, CONT_Y, 1 << 16, 1 << 17 };
/* The Saturn has two buttons more: those that the layout leaves out are at L+R+A and L+R+B */
static int left_out(int n) { const u8 *k = keys_of(); for (int s = 1; s <= 8; s++) { int i = 0; while (i < 6 && k[i] != s) i++; if (i == 6 && !n--) return s; } return 0; }
static void press(PerPad_struct *p, u32 b) {
	p->padbits[0] = p->padbits[1] = 0xFF;
	const u8 *k = keys_of();
	if (b >> 16 == 3 && b & (CONT_A | CONT_B)) {
		for (int i = 0; i < 2; i++) if (b & (i ? CONT_B : CONT_A)) { int s = left_out(i); p->padbits[bit[s].i] &= ~bit[s].m; }
		b &= ~(3 << 16 | CONT_A | CONT_B);
	}
	for (int i = 0; i < 6; i++) if (b & dc_button[i]) p->padbits[bit[k[i]].i] &= ~bit[k[i]].m;
	if (b & CONT_START) p->padbits[0] &= ~8;
	if (b & CONT_DPAD_RIGHT) p->padbits[0] &= ~0x80; if (b & CONT_DPAD_LEFT) p->padbits[0] &= ~0x40;
	if (b & CONT_DPAD_DOWN) p->padbits[0] &= ~0x20; if (b & CONT_DPAD_UP) p->padbits[0] &= ~0x10;
}
static u32 frames;
static u32 scripted(void) {
	static const struct { const char *n; u32 b; } B[] = { { "right", CONT_DPAD_RIGHT }, { "left", CONT_DPAD_LEFT }, { "down", CONT_DPAD_DOWN }, { "up", CONT_DPAD_UP }, { "start", CONT_START }, { "a", CONT_A }, { "b", CONT_B }, { "c", CONT_X }, { "x", CONT_Y }, { "l", 1 << 16 }, { "r", 1 << 17 }, { "menu", CONT_START | 3 << 16 } };
	static struct { u32 at, b; } list[1500]; static int n = -1;       /* read once, reading takes time */
	if (n < 0) {
		int len = 0, at = 0; char b[16]; n = 0;
		for (char *k = strdup(KEYS), *w = strtok(k, " "); w && n < 1500; w = strtok(NULL, " "))
			if (sscanf(w, "%d:%15[a-z]%n", &at, b, &len) == 2) for (int i = 0; i < 12; i++) if (!strcmp(b, B[i].n)) { list[n].at = at; list[n++].b = B[i].b; }
	}
	u32 r = 0;
	for (int i = 0; i < n; i++) if (frames - list[i].at < 6) r |= list[i].b;
	return r;
}

/* ---- menu */
static int swap_disc(int first);
static void wait_release(void) { while (held(0) & ~(CONT_DPAD_UP | CONT_DPAD_DOWN | CONT_DPAD_LEFT | CONT_DPAD_RIGHT)) thd_sleep(10); }
static void combo_release(void) { while (held(0) & (3 << 16 | CONT_X | CONT_Y)) thd_sleep(10); }     /* who drives may stay on the gas */
static u32 again_key(void) {                   /* a new press, or a held direction that repeats */
	static u32 last; static int n; u32 b = held(0) | held(1), r = b & ~last;
	if (b == last && b & 0xF0) { if (++n > 20 && n % 5 == 0) r = b & 0xF0; } else n = 0;
	last = b;
	return r;
}
static void menu(void) {
	enum { GO, SAVE, LOAD, PLACE, LAYOUT, OWN, LOOK, SIZE, AGAIN, SWAP, ITEMS };
	int at = 0, change = 0, leave = 0, own = 0; char v[80];
	sound_pause(1); video_dim = 1; again_key();
	while (!leave) {
		video_box(40, 26, 560, 442, 0xB0080C18);
		video_text(60, 34, GOLD, "SEGA SATURN"); video_text(220, 34, GREY, disc.title[0] ? disc.title : "");
		for (int i = 0, y = 68; i < ITEMS; i++, y += 30) {
			const char *n = "", *val = "";
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case SAVE: n = T("Save state", "Stand speichern"); sprintf(v, "< %d >%s", slot_now + 1, slot[slot_now].packed ? T("  used", "  belegt") : ""); val = v; break;
			case LOAD: n = T("Load state", "Stand laden"); sprintf(v, "< %d >", slot_now + 1); val = v; break;
			case PLACE: n = T("States are kept in", "St\xE4nde liegen in"); val = place_name(set.place); break;
			case LAYOUT: n = T("Buttons", "Tasten"); val = layout_name(set.layout); break;
			case OWN: { static char w[90]; const u8 *k = keys_of(); int p = 0; static const char *dn[] = { "A", "B", "X", "Y", "L", "R" };
				for (int j = 0; j < 6; j++) p += sprintf(w + p, at == OWN && own == j ? "[%s:%s] " : "%s:%s ", dn[j], pad_name[k[j]]); n = T("  Dreamcast:Saturn", "  Dreamcast:Saturn"); val = w; } break;
			case LOOK: n = T("Picture", "Bild"); val = set.filter == 0 ? T("Sharp", "Scharf") : set.filter == 1 ? T("Smooth", "Weich") : set.filter == 2 ? T("Scan lines", "Bildzeilen") : T("Smooth, scan lines", "Weich, Bildzeilen"); break;
			case SIZE: n = T("Size", "Gr\xF6\xDF""e"); val = set.full ? T("Whole screen", "Ganzer Schirm") : T("Exact lines", "Genaue Zeilen"); break;
			case AGAIN: n = T("Restart the game", "Spiel neu starten"); break;
			case SWAP: n = T("Another disc", "Andere Disc einlegen"); break;
			}
			if (i == at) video_box(48, y - 3, 544, 29, 0xC0304878);
			video_text(60, y, i == at ? WHITE : GREY, n); video_text(288, y, i == at ? GOLD : GREY, val);
		}
		if (at == OWN) sprintf(v, "%s", T("Left, right: choose   A: change", "Links, rechts: w\xE4hlen   A: \xE4ndern"));
		else sprintf(v, "L+R+A: %s   L+R+B: %s   (Saturn)", pad_name[left_out(0)], pad_name[left_out(1)]);
		video_text(60, 372, at == OWN ? WHITE : GREY, v);
		video_text(60, 393, GREY, T("L+R and Start: menu  X: save  Y: load", "L+R und Start: Men\xFC  X: speichern  Y: laden"));
		video_text(60, 418, GOLD, port_by); video_text(60, 439, GREY, tested_by);
		show_note();
		video_filter = set.filter; video_full = set.full;
		video_again(); vid_waitvbl();
		u32 b = again_key(); int d = b & CONT_DPAD_RIGHT ? 1 : b & CONT_DPAD_LEFT ? -1 : 0, ok = b & CONT_A;
		if (b & CONT_DPAD_DOWN) at = (at + 1) % ITEMS;
		if (b & CONT_DPAD_UP) at = (at + ITEMS - 1) % ITEMS;
		if (b & (CONT_B | CONT_START)) leave = 1;
		if (!d && !ok) continue;
		switch (at) {
		case GO: if (ok) leave = 1; break;
		case SAVE: if (ok) state_save(slot_now); else slot_now = (slot_now + d + SLOTS) % SLOTS; break;
		case LOAD: if (ok) { state_load(slot_now); leave = 1; } else slot_now = (slot_now + d + SLOTS) % SLOTS; break;
		case PLACE: set.place = (set.place + (d ? d : 1) + 3) % 3; change = 1; break;
		case LAYOUT: set.layout = (set.layout + (d ? d : 1) + LAYOUTS) % LAYOUTS; change = 1; break;
		case OWN: if (set.layout != LAYOUTS - 1) { memcpy(set.own, keys_of(), 6); set.layout = LAYOUTS - 1; }
			if (d) own = (own + d + 6) % 6; else set.own[own] = (set.own[own] + 1) % 9; change = 1; break;
		case LOOK: set.filter = (set.filter + (d ? d : 1) + FILTERS) % FILTERS; change = 1; break;
		case SIZE: set.full ^= 1; change = 1; break;
		case AGAIN: if (ok) { drive_block(1); if (saturn_restart()) say(T("The disc cannot be started", "Die Disc startet nicht")); drive_block(0); leave = 1; } break;
		case SWAP: if (ok) leave = swap_disc(0); break;
		}
	}
	if (change) set_save();
	wait_release();
	video_dim = 0; sound_pause(0);
}

/* ---- another disc: one of the creator or a real one of the Saturn */
static int swap_disc(int first) {              /* 1: there is a disc to start, 0: back */
	int opened = 0;
	for (;;) {
		int s = drive_state();
		if (s == DRIVE_OPEN) opened = 1;
		if (s == DRIVE_READY && (opened || first)) {
			if (first) return 1;
			/* the same program asks for its next disc: it goes on; anything else starts */
			static char was[16]; (void)was;
			return 1;
		}
		video_text(152, 120, GOLD, "SEGA SATURN");
		video_text(152, 176, WHITE, T("Open the lid of the Dreamcast,", "Deckel der Dreamcast \xF6""ffnen,"));
		video_text(152, 208, WHITE, T("put in a Saturn disc and", "eine Saturn-Disc einlegen und"));
		video_text(152, 240, WHITE, T("close the lid.", "den Deckel schlie\xDF""en."));
		video_text(152, 304, GREY, s == DRIVE_OPEN ? T("The lid is open", "Der Deckel ist offen") : s == DRIVE_WAIT ? T("Reading ...", "Lese ...") : s == DRIVE_WRONG ? T("This is no Saturn disc", "Das ist keine Saturn-Disc") : s == DRIVE_EMPTY ? T("No Saturn disc", "Keine Saturn-Disc") : "");
		video_text(152, 360, GREY, first ? T("A: look again", "A: noch einmal nachsehen") : T("A: look again   B: back", "A: noch einmal nachsehen   B: zur\xFC""ck"));
		video_again(); vid_waitvbl();
		u32 b = again_key();
		if (!first && b & CONT_B) return 0;
		if (b & CONT_A && s != DRIVE_WAIT) drive_look(0);
	}
}

/* ---- the title, while the disc is read */
static void title(void) {
	for (int i = 0; i < 3; i++) {                 /* until it is the one on the screen */
		middle(130, GOLD, "SEGA SATURN"); middle(162, WHITE, T("Emulator for the Dreamcast", "Emulator f\xFCr die Dreamcast"));
		middle(226, WHITE, port_by); middle(258, WHITE, tested_by);
		middle(322, GREY, T("Based on Yabause, GPL 2 or later", "Beruht auf Yabause, GPL 2 oder neuer")); middle(346, GREY, "Guillaume Duhamel, Theo Berkau and others");
		video_again(); vid_waitvbl();
	}
}

static void fail(const char *s) {
	printf("SAT stop: %s\n", s);
	for (;;) { video_text(320 - video_text_width(s) / 2, 220, WHITE, s); const char *o = T("Open the lid", "Deckel \xF6""ffnen"); video_text(320 - video_text_width(o) / 2, 260, GREY, o); video_again(); vid_waitvbl(); if (drive_state() == DRIVE_OPEN) break; }
}

#ifdef STATS
static void watch(u32 code, void *a) {         /* a picture takes longer than 4 seconds: where is the program? */
	static u32 was, n; if (frames != was) { was = frames; n = 0; return; }
	if (++n < 240 || n % 20 || n > 440) return;
	irq_context_t *c = irq_get_context();
	dbgio_printf("SAT stuck in picture %lu line %d: pc %08lx pr %08lx sr %08lx r0 %08lx r1 %08lx r13 %08lx r14 %08lx r15 %08lx, SH-2 %08lx %08lx\n", (unsigned long)frames, (int)yabsys.LineCount, (unsigned long)c->pc, (unsigned long)c->pr, (unsigned long)c->sr,
	             (unsigned long)c->r[0], (unsigned long)c->r[1], (unsigned long)c->r[13], (unsigned long)c->r[14], (unsigned long)c->r[15], (unsigned long)MSH2->regs.PC, (unsigned long)SSH2->regs.PC);
}
#endif

#ifdef PROFILE
/* PROFILE=n: where the program is, 4000 times a second, printed in picture n and counted from n - 120 on (tests/profile.py) */
#include <arch/timer.h>
static u32 (*hot)[2]; static u16 *hits; static u32 hits_all, hits_jit, hits_heap; extern u16 *code_base; extern char _executable_start, _etext;
static void sample(irq_t c, irq_context_t *x, void *a) {
	timer_clear(TMU1);
	u32 pc = (x->pc & 0x1FFFFFFF) - 0x0C010000;
	hits_all++;
	if (x->pc < (u32)&_etext && pc < 0x200000) hits[pc >> 5]++; else if (x->pc - (u32)code_base >= 2 << 20) hits_heap++; else { hits_jit++; extern u32 jit_guest(u32); u32 at = hits_all & 15 ? 0 : jit_guest(x->pc); if (at) hot[at >> 1 & 0x3FFF][0] = at, hot[at >> 1 & 0x3FFF][1] += 16; }
}
static void profile(void) {
	if (frames == PROFILE - 120) { hits = calloc(0x10000, 2); hot = calloc(0x4000, 8); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
	if (frames != PROFILE) return;
	timer_stop(TMU1); printf("PROF all %lu jit %lu heap %lu\n", (unsigned long)hits_all, (unsigned long)hits_jit, (unsigned long)hits_heap);
	for (int i = 0; i < 0x10000; i++) if (hits[i] * 12000 > hits_all) printf("PROF %08x %d\n", 0x8C010000 + i * 32, hits[i]);
	for (int k = 0; k < 24; k++) { u32 b = 0; for (u32 i = 0; i < 0x4000; i++) if (hot[i][1] > hot[b][1]) b = i; printf("PROF of the Saturn %08lx %lu.%lu %%\n", (unsigned long)hot[b][0], (unsigned long)(hot[b][1] * 100 / hits_all), (unsigned long)(hot[b][1] * 1000 / hits_all % 10)); hot[b][1] = 0; }
	printf("PROF end\n");
}
#endif

#define SLOWEST 176                          /* see saturn_clock */
int main(void) {
	odd_start();
#ifdef STATS
	scif_set_parameters(1562500, 1); scif_init();     /* what is measured must not wait for what it writes */
#endif
	dbgio_dev_select("scif");
	flashrom_syscfg_t cfg; german = !flashrom_get_syscfg(&cfg) && cfg.language == FLASHROM_LANG_GERMAN;
	vid_set_mode(DM_640x480, PM_RGB565);
	make_icon();
	disc_left = memory_left;
	if (video_init() || drive_init()) { printf("SAT no memory\n"); return 1; }
	set_load(); video_filter = set.filter; video_full = set.full;
	drive_look(1);
	while (drive_state() == DRIVE_WAIT) thd_sleep(10);
	static u8 black[sizeof(Vdp2)] __attribute__((aligned(4))); Vdp2 *real = Vdp2Regs; Vdp2Regs = (Vdp2 *)black;
	if (drive_state() != DRIVE_READY) swap_disc(1);
	title(); const u64 shown = timer_ms_gettime64();
	Vdp2Regs = real;
	drive_block(1);
	int r = saturn_init(0, SH2_CORE);
	drive_block(0);
	printf("SAT start %d %s\n", r, saturn_error ? saturn_error : "");
	printf("SAT memory: %u KB left\n", (unsigned)(mallinfo().fordblks + 0x8D000000 - (u32)sbrk(0) - 65536) >> 10);
	pad[0] = PerPadAdd(&PORTDATA1); pad[1] = NULL;
	while (r) { fail(T("This disc cannot be started", "Diese Disc startet nicht")); while (drive_state() != DRIVE_READY) swap_disc(1); drive_block(1); r = saturn_restart(); drive_block(0); }
	bup_load();
	while (timer_ms_gettime64() - shown < 2500 && !held(0)) thd_sleep(10);        /* long enough to be read, a button goes on */
	say(T("L+R+Start: menu, buttons, save states", "L+R+Start: Men\xFC, Tasten, Spielst\xE4nde")); note_until += 5000;
#ifdef STATS
	vblank_handler_add(watch, NULL);
#endif
	u64 due = timer_us_gettime64(); int skipped = 0; u32 second = 0, of = 0; u64 busy = 0; (void)second; (void)of; (void)busy;
	for (;;) {
		u32 b = held(0) | scripted();
		frames++;
#ifdef STATE_FILE                            /* a state of the version for the PC: the test starts in the middle of a game */
		{ extern const u8 state_file[], state_file_end[];
		  __asm__(".section .rodata\n.balign 4\n.global _state_file\n_state_file: .incbin \"" STATE_FILE "\"\n.global _state_file_end\n_state_file_end:\n.previous");
		  char n[12]; sprintf(n, "%d", (int)frames - 3); if (!saturn_skip) video_text(4, 456, WHITE, n);
		  if (frames == 3) printf("SAT state file: %d\n", saturn_unpack(state_file, state_file_end - state_file)); }
#endif
#ifdef STATE_TEST
		if (frames == STATE_TEST) state_save(0);                  /* the others make it give way when there is little room */
		if (frames == STATE_TEST + 20 || frames == STATE_TEST + 40) state_save(1);
		if (frames == STATE_TEST + 100) state_load(1);
#endif
		if (b >> 16 == 3) {                       /* both triggers and a button are for the emulator */
			if (b & CONT_START) { wait_release(); menu(); due = timer_us_gettime64(); continue; }
			if (b & CONT_X) { state_save(slot_now); combo_release(); due = timer_us_gettime64(); }
			else if (b & CONT_Y) { state_load(slot_now); combo_release(); due = timer_us_gettime64(); }
		}
		press(pad[0], b);
		if (!pad[1] && maple_enum_type(1, MAPLE_FUNC_CONTROLLER)) pad[1] = PerPadAdd(&PORTDATA2);
		if (pad[1]) press(pad[1], held(1));
		/* behind: the machine goes on, pictures are left out, at most three in a row */
		u64 now = timer_us_gettime64(), step = yabsys.IsPal ? 20000 : 16683;
		if (now + 1000 < due) thd_sleep((due - now) / 1000);
		s64 late = now - due;
		{ static u64 last; u64 at = timer_us_gettime64(); u32 took = at - last > 200000 ? step : at - last; last = at; saturn_sound = took * 256 / (u32)step; if (saturn_sound < 32) saturn_sound = 32; }
		saturn_skip = late > (s64)step && skipped < 3; skipped = saturn_skip ? skipped + 1 : 0;
		/* Most of the time between the lines goes into the change from one part of the machine to the next (Sonic R: 100 ms of a second).
		 * So that is saved first, for two seconds after the last delay. Then the speed of both SH-2: down at once, the further behind the
		 * more, and up again slowly: hard parts often come back after a second */
		if (late > (s64)step) saturn_coarse = 120; else if (saturn_coarse) saturn_coarse--;
		/* Only if leaving pictures out is not enough, that is if four do not make up for one. After one long picture, as when a scene is loaded,
		 * they do. Less speed right then did harm: a program that has to begin with it may never get done in time (the fighters of the Jo Engine) */
		static s64 was; static int behind;
		if (late <= (s64)step) behind = 0; else if (!behind) { behind = 1; was = late; }
		else if (skipped == 3) { if (was - late < (s64)step) { saturn_clock -= late > 3 * (s64)step ? 16 : 6; if (saturn_clock < SLOWEST) saturn_clock = SLOWEST; } was = late; }
		if (late < (s64)step && saturn_clock < 256 && frames & 1) saturn_clock++;
		if (late > 200000) due = now;
		due += step;
		if (!saturn_skip) show_note();
		if (frames < 4 || frames < 100 && frames % 10 == 0) printf("SAT picture %d at %d ms, %d blocks %d flushes\n", (int)frames, (int)timer_ms_gettime64(), jit_stats.blocks, jit_stats.flushes);
		saturn_frame(); drive_frame(); bup_frame();
		busy += timer_us_gettime64() - now;
#ifdef PROFILE
		profile();
#endif
#ifdef STATS
		static int lost;
		if (!lost && (MSH2->regs.PC & ~0xFu) == 0x06000600 && MSH2->regs.SR.all & 0xF0) {   /* the program took a wrong turn */
			lost = 1; printf("SAT lost in picture %lu: PR %08lx, R", (unsigned long)frames, (unsigned long)MSH2->regs.PR);
			for (int i = 0; i < 16; i++) printf(" %08lx", (unsigned long)MSH2->regs.R[i]);
			printf(", stack"); for (int i = 0; i < 24; i++) printf(" %08lx", (unsigned long)MSH2->MappedMemoryReadLong(MSH2, MSH2->regs.R[15] + i * 4));
			printf("\n");
		}
#ifdef SUMS
		{ extern void saturn_sums(void); if (frames == SUMS) saturn_sums(); }
#endif
		if (++of == 60) {
			u32 t = timer_ms_gettime64();
			printf("S68 %d blocks %d -> %d, %d flushes, %d alone, entered %d: time %d, rare %d, new %d, long jump %d\n", m68k_stats.blocks, m68k_stats.guest, m68k_stats.host, m68k_stats.flushes, m68k_stats.interpreted, m68k_stats.enters,
			       m68k_stats.why[0], m68k_stats.why[1], m68k_stats.why[2], m68k_stats.why[3]); m68k_stats.enters = m68k_stats.interpreted = 0; memset(m68k_stats.why, 0, sizeof m68k_stats.why);
			printf("SAT %lu: %lu ms for 60 (busy %lu), %lu drawn, make %lu send %lu ms, %lu quads %lu cells %lu K texels, %d deopts %d interpreted %d flushes %d naps, %d revived, PC %08lx %08lx clock %d\n", (unsigned long)frames, (unsigned long)(t - second), (unsigned long)busy / 1000, (unsigned long)(video_stats.pictures + video_stats.same),
			       (unsigned long)video_stats.ms_make / 1000, (unsigned long)video_stats.ms_send / 1000, (unsigned long)video_stats.quads / (video_stats.pictures ? video_stats.pictures : 1), (unsigned long)video_stats.cells, (unsigned long)video_stats.texels >> 10,
			       jit_stats.deopts, jit_stats.interpreted, jit_stats.flushes, jit_stats.naps, jit_stats.revived, (unsigned long)MSH2->regs.PC, (unsigned long)SSH2->regs.PC, saturn_clock);
			{ extern int video_again_vram, video_again_color, video_new, video_lost; printf("SAT textures: %d new, %d without room, %d written, %d other colours, FBCR %x TVMR %x PTMR %x TVMD %x BGON %x erase %x %x\n", video_new, video_lost, video_again_vram, video_again_color, Vdp1Regs->FBCR, Vdp1Regs->TVMR, Vdp1Regs->PTMR, Vdp2Regs->TVMD, Vdp2Regs->BGON, Vdp1Regs->EWLR, Vdp1Regs->EWRR); video_lost = video_new = video_again_vram = video_again_color = 0; }
#ifdef STATS_WHERE
			{ extern u32 jit_where[1024][2]; printf("SAT slow:"); for (int k = 0; k < 14; k++) { int b = 0; for (int i = 1; i < 1024; i++) if (jit_where[i][1] > jit_where[b][1]) b = i; printf(" %c%08lx %lu", jit_where[b][0] & 1 ? 'w' : 'r', (unsigned long)jit_where[b][0] & ~3ul, (unsigned long)jit_where[b][1]); jit_where[b][1] = 0; } printf("\n"); memset(jit_where, 0, 1024 * 8); }
#endif
			if (jit_stats.interpreted > 20000) {
				extern u32 jit_often[]; printf("SAT interpreted");
				for (int k = 0; k < 10; k++) { int b = 0; for (int i = 1; i < 65536; i++) if (jit_often[i] > jit_often[b]) b = i; printf(" %04x %lu", b, (unsigned long)jit_often[b]); jit_often[b] = 0; }
				printf("\n"); memset(jit_often, 0, 4 * 65536);
			}
			memset(&video_stats, 0, sizeof video_stats); second = t; of = 0; busy = 0; jit_stats.deopts = jit_stats.interpreted = jit_stats.naps = jit_stats.revived = 0;
		}
#endif
	}
}
