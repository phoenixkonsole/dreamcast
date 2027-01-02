/* The PlayStation emulator on the Dreamcast: start, list of discs, controllers, menu and memory cards.
 * Part of the PlayStation emulator, GPL v2 or later.
 *
 * For tests: STATS=1 prints what a second costs and takes buttons from the disc, "60:start 300:a" by the picture (tests/mk.py). */
#include <kos.h>
#include <arch/timer.h>
#include <dc/flashrom.h>
#include <dc/maple/controller.h>
#include <dc/maple/mouse.h>
#include <dc/maple/purupuru.h>
#include <dc/scif.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <libpcsxcore/cdrom.h>
#include <libpcsxcore/misc.h>
#include <libpcsxcore/plugins.h>
#include <libpcsxcore/psxcommon.h>
#include <libpcsxcore/psxmem.h>
#include <libpcsxcore/r3000a.h>
#include <libpcsxcore/sio.h>
#include <psemu_plugin_defs.h>
#include <frontend/plugin_lib.h>
#include "playstation.h"
#include "disc.h"
#include "sound.h"
#include "ui.h"
#include "pack.h"
#define NO_GPULIB
#include "gpudc.h"
#ifdef STATS
extern char disc_keys[];
#define KEYS disc_keys
#else
#define KEYS ""
#endif
KOS_INIT_FLAGS(INIT_DEFAULT);
void playstation_says(int c) {                 /* tests/swap.c */
#ifdef STATS
	static char said[80]; static int n;
	if (c == '\n' || n > 78) { said[n] = 0; printf("PS says %s\n", said); n = 0; } else said[n++] = c;
#endif
}
/* OpenBIOS comes with the program, where its empty data will be; this runs before that is cleared */
static void copy_bios(void) {
	uint8_t *bios = (uint8_t *)(_arch_mem_top + 0x10000); memcpy(bios, _bss_start, 0x80000);
	/* Two functions of the original leave all registers but $t6 as they are. The library of the pads goes by the result of the call
	 * before, and "Ghost in the Shell" waits for ever if it is lost. */
	static const uint32_t was[] = { 0x3C020000, 0x24030001, 0x03E00008, 0xAC434C80, 0x3C020000, 0x03E00008, 0xAC404C80 },
		is[] = { 0x240E0001, 0x03E00008, 0xAC0E4C80, 0, 0x03E00008, 0xAC004C80, 0 };
	/* A program that patches the original in a way that is not known is let go on, and not stopped for ever */
	if (*(uint32_t *)(bios + 0x7B40) == 0x10400037) *(uint32_t *)(bios + 0x7B40) = 0;
	if (!memcmp(bios + 0x7330, was, sizeof was)) memcpy(bios + 0x7330, is, sizeof is);
}
KOS_INIT_EARLY(copy_bios);
extern uint32_t idle_skipped;
static int german;
#define T(en, de) (german ? de : en)
#define WHITE 0xFFFFFFFF
#define GREY  0xFFA0A8B8
#define GOLD  0xFFFFC040
static char note[80]; static uint64_t note_until;
static void say(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(note, sizeof note, f, a); va_end(a); note_until = timer_ms_gettime64() + 2500; printf("PS %s\n", note); }
static void show_note(void) {
	if (timer_ms_gettime64() >= note_until) return;
	int w = ui_width(note); ui_box(320 - w / 2 - 12, 436, w + 24, 32, 0xC0101828); ui_text(320 - w / 2, 440, WHITE, note);
}
static void middle(int y, uint32_t color, const char *s) { ui_text(320 - ui_width(s) / 2, y, color, s); }

/* ---- memory cards of the Dreamcast */
static uint8_t icon[512];
static const uint16_t icon_pal[4] = { 0x0000, 0xF99A, 0xF445, 0xFFFF };
static void make_icon(void) {                 /* a memory card with its label */
	for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
		int c = x > 5 && x < 26 && y > 2 && y < 29 ? 1 : 0;
		if (c && (x == 6 || x == 25 || y == 3 || y == 28 || (y > 23 && x % 3 == 0))) c = 2;
		if (c && y > 8 && y < 19 && x > 9 && x < 22) c = 3;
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
	static vmu_pkg_t p; void *old = NULL; uint8_t *b = NULL; int n = 0, r = -1;
	maple_device_t *d = card_with(file, &old, &n); free(old);
	if (!d) return -1;
	memset(&p, 0, sizeof p); strcpy(p.desc_short, "PlayStation"); snprintf(p.desc_long, sizeof p.desc_long, "%.31s", text); strcpy(p.app_id, "PLAYSTDC");
	memcpy(p.icon_pal, icon_pal, sizeof icon_pal); p.icon_cnt = 1; p.icon_data = icon; p.data = data; p.data_len = size;
	if (vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, file, b, n, VMUFS_OVERWRITE);
	free(b);
	return r < 0 ? -1 : (n + 511) / 512;
}
/* settings, the same for all discs */
static struct { char id[4]; uint8_t triggers, analog, rumble, clock; } set = { "PSC1", 0, 0, 1, 0 };
static void set_load(void) { int n; void *p = card_load("PLAYST_SET", &n); if (p && n >= (int)sizeof set && !memcmp(p, "PSC1", 4)) memcpy(&set, p, sizeof set); free(p); }
static void set_save(void) { card_save("PLAYST_SET", T("Settings", "Einstellungen"), &set, sizeof set); }

/* The memory card of the PlayStation, one for each game; written on the side, two seconds after the program's last write */
static uint8_t mc_copy[MCD_SIZE], *mc_packed; static char mc_file[16], mc_now[16], mc_title[40]; static volatile int mc_busy; static int mc_quiet;
#define MC_MAX (90 << 10)
static const char *mc_name(void) {             /* all discs of a game share the card of its first one */
	static char f[16]; int k = disc_now, n = 2; strcpy(f, "PS");
	if (disc.group) for (k = 0; k < disc_now && disc_list[k].group != disc.group; k++) ;
	const DiscHead *h = disc_list + k; int own = h->serial[0] != 0;
	for (const char *p = own ? h->serial : h->title; *p && p < (own ? h->serial + 12 : h->title + 40) && n < 12; p++) { int c = *p >= 'a' && *p <= 'z' ? *p - 32 : *p; if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')) f[n++] = c; }
	f[n] = 0; snprintf(mc_title, sizeof mc_title, "%.39s", h->title);
	return f;
}
static void mc_blank(uint8_t *c) {             /* an empty card, formatted */
	memset(c, 0, MCD_SIZE); c[0] = 'M'; c[1] = 'C'; c[127] = 'M' ^ 'C';
	for (int i = 1; i < 16; i++) { uint8_t *p = c + i * 128; p[0] = 0xA0; p[8] = p[9] = 0xFF; p[127] = 0xA0; }
	for (int i = 16; i < 36; i++) { uint8_t *p = c + i * 128; memset(p, 0xFF, 4); p[8] = p[9] = 0xFF; }
	memcpy(c + 63 * 128, c, 128);
}
static void mc_load(void) {
	int n; strcpy(mc_now, mc_name()); mc_blank((uint8_t *)Mcd1Data);
	uint8_t *p = card_load(mc_now, &n);
	if (p && !unpack(p, n, mc_copy, MCD_SIZE)) { memcpy(Mcd1Data, mc_copy, MCD_SIZE); printf("PS memory card %s: loaded\n", mc_now); }
	memcpy(mc_copy, Mcd1Data, MCD_SIZE); free(p); McdDisable[0] = 0; McdDisable[1] = 1; McdFlag[0] |= 8; mc_quiet = 0;
}
void card_written(void) { mc_quiet = 120; }
static void *mc_thread(void *a) {
	int n = pack(mc_copy, MCD_SIZE, mc_packed, MC_MAX), r = n ? card_save(mc_file, mc_title, mc_packed, n) : -1;
	if (r < 0) say(T("No memory card with free space: not saved", "Keine Speicherkarte mit Platz: nicht gesichert"));
	else say(T("Saved on the memory card, %d blocks", "Auf der Speicherkarte gesichert, %d Bl\xF6""cke"), r);
	mc_busy = 0;
	return NULL;
}
static void mc_frame(int now) {
	if (!mc_quiet || (--mc_quiet && !now)) return;
	while (mc_busy && now) thd_sleep(10);
	if (mc_busy) { mc_quiet = 30; return; }
	mc_quiet = 0;
	/* the kernel writes sector 63 to see whether a card works */
	if (!memcmp(mc_copy, Mcd1Data, 63 * 128) && !memcmp(mc_copy + 64 * 128, Mcd1Data + 64 * 128, MCD_SIZE - 64 * 128)) return;
	memcpy(mc_copy, Mcd1Data, MCD_SIZE); strcpy(mc_file, mc_now); mc_busy = 1;
	if (now) mc_thread(NULL); else thd_create(1, mc_thread, NULL);
}

/* ---- controllers */
#define LT (1u << 16)
#define RT (1u << 17)
static unsigned frames;
static uint32_t held(int port) {
	maple_device_t *d = maple_enum_dev(port, 0);
	cont_state_t *c = d && d->info.functions & MAPLE_FUNC_CONTROLLER ? maple_dev_status(d) : NULL;
	if (!c) return 0;
	uint32_t b = c->buttons & 0xFFFF;
	if (c->ltrig > 90) b |= LT;
	if (c->rtrig > 90) b |= RT;
	return b;
}
static uint32_t stick(int x, int y) {
	int ax = abs(x), ay = abs(y); uint32_t b = 0;
	if (ax * ax + ay * ay > 48 * 48) { if (ax * 5 > ay * 2) b |= x < 0 ? CONT_DPAD_LEFT : CONT_DPAD_RIGHT; if (ay * 5 > ax * 2) b |= y < 0 ? CONT_DPAD_UP : CONT_DPAD_DOWN; }
	return b;
}
static uint32_t scripted(void) {
	static const struct { const char *n; uint32_t b; } B[] = { { "right", CONT_DPAD_RIGHT }, { "left", CONT_DPAD_LEFT }, { "down", CONT_DPAD_DOWN }, { "up", CONT_DPAD_UP }, { "start", 1 << 20 }, { "select", 1 << 21 }, { "a", CONT_A }, { "b", CONT_B }, { "x", CONT_X }, { "y", CONT_Y }, { "l", LT }, { "r", RT }, { "menu", CONT_START | LT | RT } };
	static struct { uint32_t at, b, n; } list[1500]; static int n = -1;       /* 60:a for six pictures, 60:a:30 for thirty */
	if (n < 0) {
		n = 0; char *save;
		for (char *k = strdup(KEYS), *w = strtok_r(k, " ", &save); w && n < 1500; w = strtok_r(NULL, " ", &save)) {
			int at = 0, len = 6; char b[16];
			if (sscanf(w, "%d:%15[a-z]:%d", &at, b, &len) >= 2) for (unsigned i = 0; i < sizeof B / sizeof *B; i++) if (!strcmp(b, B[i].n)) { list[n].at = at; list[n].n = len; list[n++].b = B[i].b; }
		}
	}
	uint32_t r = 0;
	for (int i = 0; i < n; i++) if (frames - list[i].at < list[i].n) r |= list[i].b;
	return r;
}
/* A pad of the Dreamcast lacks Select, the second pair L2 and R2, L3, R3 and the right stick: Start and another button, or the stick, together are
 * those. So Start alone is only known when it is let go, and is pressed then for four pictures. */
static struct pad { uint32_t was; int start, used; uint16_t keys; uint8_t lx, ly, rx, ry; } pad[4];
static int mice; static int mouse_x, mouse_y; static uint16_t mouse_keys;
int in_type[8]; unsigned short in_keystate[8];
#define K(n) (1u << DKEY_##n)
static uint8_t axis(int a, int other, int all) {       /* the stick is round here, and reaches the corners of a square there */
	int big = abs(a) > abs(other) ? abs(a) : abs(other); if (!big) return 128;
	a = a * all / big; a = a < -128 ? -128 : a > 127 ? 127 : a;
	return 128 + a;
}
static int length(int x, int y) { const int n = (int)__builtin_sqrtf((float)(x * x + y * y)); return n < 16 ? 0 : n + n / 16; }
static void read_pads(void) {
	for (int i = 0; i < 4; i++) {
		struct pad *p = pad + i; maple_device_t *d = maple_enum_dev(i, 0); cont_state_t *c = d && d->info.functions & MAPLE_FUNC_CONTROLLER ? maple_dev_status(d) : NULL;
		uint32_t b = held(i) | (i ? 0 : scripted()), k = 0; int x = c ? c->joyx : 0, y = c ? c->joyy : 0, x2 = c ? c->joy2x : 0, y2 = c ? c->joy2y : 0;
		const int shift = b & CONT_START && (b & (CONT_START | LT | RT)) != (CONT_START | LT | RT), n = length(x, y);
		if (shift) { if (!(p->was & CONT_START)) p->used = 0; if (n || b & (CONT_A | CONT_B | CONT_X | LT | RT)) p->used = 1; }
		else if (p->was & CONT_START && !p->used && !(b & CONT_START)) p->start = 4;
		p->was = b;
		if (p->start) { p->start--; k |= K(START); }
		if (b >> 20 & 1) k |= K(START);
		if (b >> 21 & 1) k |= K(SELECT);
		if (shift) { k |= (b & CONT_A ? K(SELECT) : 0) | (b & CONT_X ? K(L3) : 0) | (b & CONT_B ? K(R3) : 0); x2 = x; y2 = y; x = y = 0; }
		else k |= (b & CONT_A ? K(CROSS) : 0) | (b & CONT_X ? K(SQUARE) : 0) | (b & CONT_B ? K(CIRCLE) : 0);
		if (b & CONT_Y) k |= K(TRIANGLE);
		const int second = !shift != !set.triggers;
		if (b & LT) k |= second ? K(L2) : K(L1);
		if (b & RT) k |= second ? K(R2) : K(R1);
		/* pads with more buttons */
		if (b & CONT_C) k |= K(L2);
		if (b & CONT_Z) k |= K(R2);
		if (b & CONT_D) k |= K(SELECT);
		p->lx = p->ly = 128;
		if (set.analog) { const int l = length(x, y); p->lx = axis(x, y, l); p->ly = axis(y, x, l); } else b |= stick(x, y);
		{ const int l = length(x2, y2); p->rx = axis(x2, y2, l); p->ry = axis(y2, x2, l); }
		k |= (b & CONT_DPAD_UP ? K(UP) : 0) | (b & CONT_DPAD_DOWN ? K(DOWN) : 0) | (b & CONT_DPAD_LEFT ? K(LEFT) : 0) | (b & CONT_DPAD_RIGHT ? K(RIGHT) : 0);
		p->keys = k; in_keystate[i] = k;
	}
	maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_MOUSE); mouse_state_t *m = d ? maple_dev_status(d) : NULL;
	mice = m != NULL; mouse_keys = 0;
	if (m) { mouse_x += m->dx; mouse_y += m->dy; mouse_keys = (m->buttons & MOUSE_LEFTBUTTON ? 0x800 : 0) | (m->buttons & MOUSE_RIGHTBUTTON ? 0x400 : 0); }
}
static int there(int port) { maple_device_t *d = maple_enum_dev(port, 0); return d && d->info.functions & MAPLE_FUNC_CONTROLLER; }
static int analog_told[8];                     /* the "Analog" button of the pad: pressed when the setting is another than last time */
static void one_pad(PadDataS *p, int port, int index) {
	if (!there(port) && port) {
		p->controllerType = PSE_PAD_TYPE_NONE; p->buttonStatus = 0xFFFF;
		/* a mouse takes the second socket, or the first one if there is no pad at all */
		if (mice && port == 1) {
			int x = mouse_x < -128 ? -128 : mouse_x > 127 ? 127 : mouse_x, y = mouse_y < -128 ? -128 : mouse_y > 127 ? 127 : mouse_y;
			p->controllerType = PSE_PAD_TYPE_MOUSE; p->buttonStatus = ~mouse_keys; p->moveX = x; p->moveY = y; mouse_x -= x; mouse_y -= y;
		}
		in_type[index] = p->controllerType;
		return;
	}
	struct pad *a = pad + port;
	in_type[index] = p->controllerType = PSE_PAD_TYPE_ANALOGPAD; p->buttonStatus = ~a->keys;
	p->leftJoyX = a->lx; p->leftJoyY = a->ly; p->rightJoyX = a->rx; p->rightJoyY = a->ry;
	if (analog_told[index] != set.analog) { analog_told[index] = set.analog; if (p->ds.padMode != set.analog) padToggleAnalog(index); }
}
void PAD1_readPort(PadDataS *p, int *tap) { if (tap) *tap = 0; one_pad(p, 0, 0); }
void PAD2_readPort(PadDataS *p, int *tap) {
	if (tap) *tap = there(2) || there(3);
	one_pad(p, p->requestPadIndex & 3 ? p->requestPadIndex & 3 : 1, p->requestPadIndex & 7);
}
long PAD__open(void) { memset(pad, 0, sizeof pad); memset(analog_told, 0, sizeof analog_told); mouse_x = mouse_y = 0; return 0; }
long PAD__close(void) { for (int i = 0; i < 4; i++) plat_trigger_vibrate(i, 0, 0); return 0; }
void pl_gun_byte2(int port, unsigned char b) { }
void plat_trigger_vibrate(int i, int low, int high) {  /* low: the small motor, on or off; high: the large one, 0 to 255 */
	maple_device_t *d; static uint8_t shakes[4]; if (i < 0 || i > 3) return;
	const int power = !set.rumble ? 0 : high > 32 ? 1 + high * 6 / 255 : low ? 2 : 0;
	if (!power && !shakes[i]) return;
	for (int u = 1; u < 3; u++) if ((d = maple_enum_dev(i, u)) && d->info.functions & MAPLE_FUNC_PURUPURU) {
		purupuru_effect_t e = { .cont = power != 0, .motor = 1, .fpow = power, .freq = high > 32 ? 26 : 45, .inc = 0 };
		purupuru_rumble(d, &e); shakes[i] = power != 0;
	}
}

/* ---- menu */
static void wait_release(void) { while (held(0) & ~0xF0) thd_sleep(10); }
static uint32_t again_key(void) {              /* a new press, or a held direction that repeats */
	static uint32_t last; static int n; cont_state_t *c = NULL; maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); if (d) c = maple_dev_status(d);
	uint32_t b = held(0) | held(1) | (c ? stick(c->joyx, c->joyy) : 0), r = b & ~last;
	if (b == last && b & 0xF0) { if (++n > 20 && n % 5 == 0) r = b & 0xF0; } else n = 0;
	last = b;
#ifdef STATS
	/* tests: "m:dda" are the buttons in the menus, one after the other */
	static int calls, k; const char *m = strstr(KEYS, "m:"); if (m && ++calls % 20 == 0 && m[2 + k] > ' ') { const char *a = "duabs"; static const uint32_t B[] = { CONT_DPAD_DOWN, CONT_DPAD_UP, CONT_A, CONT_B, CONT_START }; const char *w = strchr(a, m[2 + k++]); if (w) r = B[w - a]; }
#endif
	return r;
}
static void background(void) { ui_box(0, 0, 640, 480, 0xFF0A1018); ui_box(0, 0, 640, 60, 0xFF18243C); ui_box(0, 60, 640, 2, 0xFF4068B0); }
/* one of the discs of this image; -1: back */
static int choose(int now, int back) {
	int at = now < 0 ? 0 : now, top = 0; again_key();
	for (;;) {
		if (drive_state() != DRIVE_READY) return -1;
		if (at < top) top = at; if (at > top + 13) top = at - 13;
		background(); ui_text(36, 18, GOLD, "PLAYSTATION"); char v[64]; snprintf(v, sizeof v, "%d / %d", at + 1, disc_count); ui_text(604 - ui_width(v), 18, GREY, v);
		for (int i = 0; i < 14 && top + i < disc_count; i++) {
			int k = top + i; if (k == at) ui_box(28, 73 + i * 26, 584, 26, 0xFF304878);
			ui_text(36, 74 + i * 26, k == at ? WHITE : GREY, disc_list[k].title); if (k == now) ui_text(592, 74 + i * 26, GOLD, "*");
		}
		ui_text(36, 446, GREY, back ? T("A: choose   B: back   L, R: page", "A: w\xE4hlen   B: zur\xFC""ck   L, R: Seite") : T("A: start   L, R: page", "A: starten   L, R: Seite"));
		ui_picture(); vid_waitvbl();
		uint32_t b = again_key();
		if (b & CONT_DPAD_DOWN) at = (at + 1) % disc_count; if (b & CONT_DPAD_UP) at = (at + disc_count - 1) % disc_count;
		if (b & (RT | CONT_DPAD_RIGHT)) at = at + 14 < disc_count ? at + 14 : disc_count - 1; if (b & (LT | CONT_DPAD_LEFT)) at = at > 14 ? at - 14 : 0;
		if (b & (CONT_A | CONT_START)) { wait_release(); return at; }
		if (back && b & CONT_B) return -1;
	}
}
static void want_disc(void) {                  /* until there is one */
	while (drive_state() != DRIVE_READY) {
		int s = drive_state();
		background(); ui_text(36, 18, GOLD, "PLAYSTATION");
		middle(176, WHITE, T("Open the lid of the Dreamcast, put in a", "Deckel der Dreamcast \xF6""ffnen, eine")); middle(206, WHITE, T("PlayStation disc and close the lid.", "PlayStation-Disc einlegen und schlie\xDF""en."));
		middle(276, GREY, s == DRIVE_OPEN ? T("The lid is open", "Der Deckel ist offen") : s == DRIVE_WAIT ? T("Reading ...", "Lese ...") : s == DRIVE_WRONG ? T("This is no PlayStation disc", "Das ist keine PlayStation-Disc") : T("No disc", "Keine Disc"));
		ui_picture(); vid_waitvbl();
		if (again_key() & CONT_A && s != DRIVE_WAIT) drive_look();
	}
}
/* What is too much for the SH-4: the game shall not become slow motion. The program gets a slower processor and draws fewer pictures
 * then, while its time, its music and the screen go on as they should. Looked at each half second; the menu can switch it off. */
static unsigned clock_now = 1024;
static void clock_reset(void) { clock_now = 1024; playstation_clock(1024); }
static void clock_frame(uint32_t took, uint32_t slept, uint32_t nominal) {
	static uint32_t t, s, n, k, slow, raised;
	t += took; s += slept; n += nominal; if (++k < 30) return;
	unsigned c = clock_now;
	/* compiling new parts of the program takes about 0.8 ms for a block, at any clock, and passes */
	extern unsigned lightrec_compiled; static unsigned before; const unsigned new = lightrec_compiled - (lightrec_compiled >= before ? before : 0); before = lightrec_compiled;
	if (set.clock) c = 1024;
	/* time went by with waiting for the PowerVR: another clock does not change that */
	else if (t > n + n / 32 && t - s < n / 2) slow = 0;
	/* too slow for a whole second, much too slow, or already by the last step up */
	else if (t > n + n / 32) { if (++slow >= 2 || raised || t > n + n / 2 + new * 800) { uint32_t f = (uint64_t)n * 1000 / t; if (f < 650) f = 650; c = c * f / 1000; if (c < 410) c = 410; raised = 0; } }
	else {                                       /* back up as far as the time left allows: the work grows with the clock at most */
		slow = raised = 0; const uint32_t work = t > s ? t - s : 1, most = n - n / 10;
		if (work < most) { const uint32_t f = (uint64_t)most * 1000 / work; c = c * (f < 1300 ? f : 1300) / 1000 + 1; if (c > 1024) c = 1024; raised = c > clock_now + clock_now / 8; }
	}
	if (c != clock_now) playstation_clock(clock_now = c);
	t = s = n = k = 0;
}
static int restart = 0;                        /* 1: the program again, 2: another one has been chosen */
static void menu(void) {
	enum { GO, SWAP, TRIGGERS, ANALOG, RUMBLE, CLOCK, AGAIN, OTHER, ITEMS };
	int at = 0, change = 0, leave = 0;
	sound_pause(1); disc_pause(1); again_key();
	while (!leave) {
		background(); ui_text(36, 18, GOLD, "PLAYSTATION"); char v[40]; snprintf(v, sizeof v, "%.34s", disc.title); ui_text(192, 18, GREY, v);
		for (int i = 0, y = 66; i < ITEMS; i++, y += 33) {
			const char *n = "", *val = "";
			switch (i) {
			case GO: n = T("Continue", "Weiter"); break;
			case SWAP: n = T("Change the disc", "Disc wechseln"); val = disc_count > 1 ? T("another one of this image", "andere dieses Images") : T("or open the lid", "oder Deckel \xF6""ffnen"); break;
			case TRIGGERS: n = "L, R"; val = set.triggers ? "L2, R2" : "L1, R1"; break;
			case ANALOG: n = T("Stick", "Stick"); val = set.analog ? T("Analog", "Analog") : T("Like the pad", "Wie das Steuerkreuz"); break;
			case RUMBLE: n = T("Vibration", "Vibration"); val = set.rumble ? T("On", "An") : T("Off", "Aus"); break;
			case CLOCK: n = T("Processor", "Prozessor"); val = set.clock ? T("Always the full clock", "Immer voller Takt") : T("Slower if needed", "Langsamer, wenn n\xF6""tig"); break;
			case AGAIN: n = T("Restart", "Neu starten"); break;
			case OTHER: n = T("Another program", "Anderes Programm"); break;
			}
			if (i == at) ui_box(28, y - 3, 584, 31, 0xFF304878);
			ui_text(36, y, i == at ? WHITE : GREY, n); ui_text(300, y, i == at ? GOLD : GREY, val);
		}
		ui_text(36, 342, GREY, T("Start with A: Select, with L, R: the", "Start mit A: Select, mit L, R: die"));
		ui_text(36, 366, GREY, T("other pair, with X, B: L3, R3.  L+R+Start: menu", "anderen beiden, mit X, B: L3, R3"));
		ui_text(36, 406, GOLD, "Dreamcast Port by Pascal Papara"); ui_text(36, 432, GREY, "PCSX-ReARMed, Lightrec by Paul Cercueil, OpenBIOS");
		ui_picture(); vid_waitvbl();
		uint32_t b = again_key(); int d = b & (CONT_DPAD_RIGHT | CONT_DPAD_LEFT), ok = b & CONT_A;
		if (b & CONT_DPAD_DOWN) at = (at + 1) % ITEMS; if (b & CONT_DPAD_UP) at = (at + ITEMS - 1) % ITEMS;
		if (b & (CONT_B | CONT_START)) leave = 1;
		if (!d && !ok) continue;
		switch (at) {
		case GO: if (ok) leave = 1; break;
		case SWAP: if (ok && disc_count > 1) { int n = choose(disc_now, 1); if (n >= 0) { disc_select(n); disc_lid(90); leave = 1; } } break;
		case TRIGGERS: set.triggers ^= 1; change = 1; break;
		case ANALOG: set.analog ^= 1; change = 1; break;
		case RUMBLE: set.rumble ^= 1; change = 1; break;
		case CLOCK: set.clock ^= 1; change = 1; clock_reset(); break;
		case AGAIN: if (ok) { restart = 1; leave = 1; } break;
		case OTHER: if (ok && disc_count > 1) { int n = choose(disc_now, 1); if (n >= 0) { mc_frame(1); disc_select(n); restart = 2; leave = 1; } } break;
		}
	}
	if (change) set_save();
	wait_release(); sound_pause(0); disc_pause(0);
}

/* many programs of the Net Yaroze return to the PC they came from; here they begin again, or another one can be chosen */
void playstation_ended(void) { printf("PS ended\n"); restart = disc_count > 1 ? 3 : 1; psxRegs.stop = 1; }

#ifdef PROFILE
/* PROFILE=n: where the program is, 4000 times a second, printed in picture n and counted from n - 120 (or PROFILE_LAST) on (tests/profile.py) */
#ifndef PROFILE_LAST
#define PROFILE_LAST 120
#endif
static uint32_t *hits; static unsigned hits_all, hits_jit, hits_heap; extern char _etext; extern void *code_buffer;
static void sample(irq_t c, irq_context_t *x, void *a) {
	timer_clear(TMU1); uint32_t pc = (x->pc & 0x1FFFFFFF) - 0x0C010000; hits_all++;
	if (x->pc < (uint32_t)&_etext && pc < 0x200000) hits[pc >> 4]++; else if (x->pc - (uint32_t)code_buffer < CODE_BUFFER_SIZE) hits_jit++; else hits_heap++;
}
static void profile(void) {
	if (frames == PROFILE - PROFILE_LAST) { hits = calloc(0x20000, 4); irq_set_handler(EXC_TMU1_TUNI1, sample, NULL); timer_prime(TMU1, 4000, 1); timer_start(TMU1); }
	if (frames != PROFILE) return;
	timer_stop(TMU1); printf("PROF all %u jit %u heap %u\n", hits_all, hits_jit, hits_heap);
	for (int i = 0; i < 0x20000; i++) if ((uint64_t)hits[i] * 20000 > hits_all) printf("PROF %08x %u\n", 0x8C010000 + i * 16, hits[i]);
	printf("PROF end\n");
}
#endif

/* ---- once a picture of the PlayStation */
static uint64_t due;
void pl_frame_limit(void) {
	static uint64_t busy_from, busy; static uint32_t second; static unsigned drawn, of;
	/* the program says in which rhythm it wants to run, as with the real one */
	Config.PsxType = GPU_readStatus() >> 20 & 1;
	uint64_t now = timer_us_gettime64(); const uint32_t step = Config.PsxType ? 20000 : 16683;
	busy += now - busy_from; frames++;
	/* behind: the machine goes on, pictures are left out */
	static uint64_t last; uint32_t took = last ? now - last : step, slept = 0; last = now;
	if (now + 1000 < due) { thd_sleep((due - now) / 1000); slept = timer_us_gettime64() - now; }
	slept += screen_waited; screen_waited = 0;
	if (took < 500000) clock_frame(took, slept, step);
	int64_t late = (int64_t)(now - due);
	dc_rearmed_cbs.fskip_advice = late > (int64_t)step;                      /* gpulib never leaves out two in a row */
	if (late > 150000) due = now;
	due += step;
	read_pads();
	if ((held(0) & (LT | RT | CONT_START)) == (LT | RT | CONT_START) || (scripted() & (CONT_START | LT)) == (CONT_START | LT)) { wait_release(); menu(); pad[0].start = 0; due = timer_us_gettime64(); }
	if (disc_frame()) LidInterrupt();
	mc_frame(0); show_note();
	/* a program that returns, or crashes, ends in this loop of OpenBIOS: begin again, or choose another one */
	static int ended; ended = (psxRegs.pc & 0x1FFFFFFF) == BIOS_HALT ? ended + 1 : 0;
	if (ended == 1) { psxCpu->Notify(R3000ACPU_NOTIFY_BEFORE_SAVE, (void *)1); printf("PS halt: cause %08x epc %08x ra %08x\n", (unsigned)psxRegs.CP0.n.Cause, (unsigned)psxRegs.CP0.n.EPC, (unsigned)psxRegs.GPR.n.ra); }
	if (ended == 60) { ended = 0; playstation_ended(); }
	if (restart) psxRegs.stop = 1;
#ifdef PROFILE
	profile();
#endif
#ifdef STATS
	extern unsigned lightrec_compiled, lightrec_code_full;
	if (++of == 60) {
		uint32_t t = timer_ms_gettime64();
#define PUT(n) printf(" %u " #n, gpu_count.n);
		printf("PS gpu:"); GPU_COUNTS(PUT) printf("\n"); memset(&gpu_count, 0, sizeof gpu_count);
		printf("PS %u: %u ms for 60 (busy %u) of %u, %u drawn, %ux%u-%u, sound %u keys %u blocks %u dry %u full, disc %u reads %u waits %u errors, idle %u%%, clock %u, compiled %u full %u, pc %08x\n", frames, (unsigned)(t - second), (unsigned)(busy / 1000), Config.PsxType ? 1200 : 1001, frames_drawn - drawn, (unsigned)(640 / screen_fw), (unsigned)(480 / screen_fh), screen_bpp,
		       sound_stats.keys, sound_stats.blocks, sound_stats.dry, sound_stats.full, drive_stats.reads, drive_stats.waits, drive_stats.errors, (unsigned)(idle_skipped / (Config.PsxType ? 406428 : 338688)), clock_now * 100 / 1024, lightrec_compiled, lightrec_code_full, (unsigned)psxRegs.pc); { extern unsigned wild_count; extern uint32_t wild_where, wild_address; if (wild_count) printf("PS wild: %u, first at %08x address %08x (pc %08x)\n", wild_count, (unsigned)wild_where, (unsigned)wild_address, (unsigned)psxRegs.pc); wild_count = 0; } { extern uint32_t idle_count[6]; printf("PS idle: asked %u known %u short %u resting %u vain %u new %u\n", (unsigned)idle_count[0], (unsigned)idle_count[1], (unsigned)idle_count[2], (unsigned)idle_count[3], (unsigned)idle_count[4], (unsigned)idle_count[5]); memset(idle_count, 0, sizeof idle_count); } idle_skipped = lightrec_compiled = 0;
		memset(&sound_stats, 0, sizeof sound_stats); memset(&drive_stats, 0, sizeof drive_stats); second = t; of = 0; busy = 0; drawn = frames_drawn;
	}
#endif
	busy_from = timer_us_gettime64();
}

/* OpenBIOS sets up its kernel, and what it does next with the drive takes 8 seconds. Here the program is loaded at once: behind
 * the setup lies an instruction that no R3000A has, and the recompiler comes here with it */
#define BIOS_WORD (*(uint32_t *)(_arch_mem_top + 0x10000 + (FAST_BOOT_AT & 0x7FFFF)))
#define BIOS_CODE 0x0FF0199F            /* jal 0xBFC0667C */
static void fast_boot(int on) { if (BIOS_WORD == (on ? BIOS_CODE : 0xEC000000 | 0x3FFFFFF)) BIOS_WORD = on ? 0xEC000000 | 0x3FFFFFF : BIOS_CODE; }
int playstation_boot(void) {
	fast_boot(0); psxCpu->Clear(FAST_BOOT_AT, 1);
	psxCpu->Notify(R3000ACPU_NOTIFY_BEFORE_SAVE, (void *)1);
	const uint32_t pc = psxRegs.pc; psxRegs.pc = 0x80030000;
	const int r = LoadCdromMainExe(NULL);
	/* OpenBIOS goes on by itself: jal 0xBFC0667C; addiu $a0, $fp, -0x7240, this place is compiled already */
	if (r) { psxRegs.pc = 0xBFC0667C; psxRegs.GPR.n.ra = pc + 8; psxRegs.GPR.n.a0 = psxRegs.GPR.n.fp - 0x7240; }
	/* some programs read registers they never wrote */
	else {
		for (int i = 1; i < 32; i++) if ((i < 4 || i > 5) && (i < 26 || i > 30)) psxRegs.GPR.r[i] = 0;
		/* where it comes back to, and where its _exit() leads, A(3A): there OpenBIOS stops, and frame() sees that the program has ended */
		psxRegs.GPR.n.ra = 0xA0000000 | BIOS_HALT; if (psxMu32(0x200) >> 20 == 0xBFC) psxMu32ref(0x2E8) = 0xA0000000 | BIOS_HALT;
	}
	psxCpu->Notify(R3000ACPU_NOTIFY_AFTER_LOAD, (void *)1);
	printf("PS boot: %d, pc %08x\n", r, (unsigned)psxRegs.pc);
	return r;
}

/* ---- start */
static int fifty = -1;
static void screen_mode(int pal) {             /* 50 Hz for discs from Europe; a VGA screen has only 60 */
	pal = pal && vid_check_cable() != CT_VGA; if (pal == fifty) return;
	fifty = pal; vid_set_mode(pal ? DM_640x480_PAL_IL : DM_640x480, PM_RGB565);
}
static void hello(void) {
	const uint64_t end = timer_ms_gettime64() + 2500;
	again_key();
	while (timer_ms_gettime64() < end) {
		background(); ui_text(36, 18, GOLD, "PLAYSTATION");
		middle(190, WHITE, "Dreamcast Port by Pascal Papara"); middle(236, GREY, "PCSX-ReARMed, Lightrec, OpenBIOS");
		ui_picture(); vid_waitvbl();
		if (again_key()) break;
	}
}
int main(int argc, char **argv) {
#ifdef STATS
	scif_set_parameters(1562500, 1); scif_init(); dbgio_dev_select("scif");      /* the time that is measured must not wait for the output */
#endif
	flashrom_syscfg_t lang; german = !flashrom_get_syscfg(&lang) && lang.language == FLASHROM_LANG_GERMAN;
	make_icon(); mc_packed = malloc(MC_MAX);
	memset(&Config, 0, sizeof Config);
	Config.PsxAuto = 1; Config.cycle_multiplier = CYCLE_MULT_DEFAULT; Config.GpuListWalking = -1; Config.FractionalFramerate = -1; Config.AlternativeFlip = -1;
	strcpy(Config.PluginsDir, "plugins"); strcpy(Config.Gpu, "gpulib"); strcpy(Config.Spu, "aica");
	screen_mode(0);
	if (gpu_start() || ui_init() || drive_init()) arch_panic("no memory");
	if (EmuInit() < 0 || LoadPlugins() < 0) arch_panic("PCSX does not start");
	if (!*KEYS) hello();
	set_load();
	printf("PS memory: %u KB left\n", (unsigned)((_arch_mem_top - THD_KERNEL_STACK_SIZE - (uint32_t)sbrk(0) + mallinfo().fordblks) >> 10));
	for (restart = 0;;) {
		if (restart != 1) {
			want_disc();
			if (restart != 2 && disc_count > 1) { int n = choose(disc_now, 0); if (n < 0) continue; disc_select(n); }
			screen_mode(disc.pal);
		}
		restart = 0;
		PAD__open();
		if (OpenPlugins(1) < 0) arch_panic("no plugins");
		CheckCdrom(); disc.pal |= Config.PsxType;
		mc_load(); clock_reset(); fast_boot(1); EmuReset();
		say(T("L+R+Start: menu, change the disc", "L+R+Start: Men\xFC, Disc wechseln"));
		due = timer_us_gettime64(); psxRegs.stop = 0;
		while (!psxRegs.stop) psxCpu->Execute(&psxRegs);
		mc_frame(1); PAD__close(); ClosePlugins();
	}
}
