/* TORCS for the Dreamcast: start, menus, controllers, memory card. (c) 2026 Pascal Papara, GPL v3 */
#include "dc.h"
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#include <dc/flashrom.h>
#include <dc/sound/sound.h>
#include "draw.h"
#include "files.h"
#include "race.h"
#include "sound.h"

KOS_INIT_FLAGS(INIT_DEFAULT);

enum { WHITE = 0xffffffff, GREY = 0xffa8b0b8, DIM = 0xff707880, YELLOW = 0xffffd21c, RED = 0xffff4830, GREEN = 0xff50e060, DARK = 0xb0101418, SHADE = 0x90000000 };
static const char *common, *pictures;
struct TrackInfo { char file[16], xml[80], title[40], kind[12], id[24]; int length; };
struct CarInfo { char file[16], id[40], title[48], kind[24], drive[8]; int mass; };
static TrackInfo tracks[99];
static CarInfo cars_[99];
static int ntrack, ncar;
static int german;
static const char *L(const char *en, const char *de) { return german ? de : en; }

/* --------------------------------------------------------------- files */
static char *load(const char *name, uint32_t *size)
{
	char path[40];
	snprintf(path, sizeof path, "/cd/%s", name);
	file_t f = fs_open(path, O_RDONLY);
	if (f < 0) { printf("TC missing %s\n", path); return 0; }
	size_t n = fs_total(f), got = 0;
	char *b = (char *)memalign(32, (n + 95) & ~31);
	while (b && got < n) { ssize_t r = fs_read(f, b + got, n - got < 262144 ? n - got : 262144); if (r <= 0) break; got += r; }
	fs_close(f);
	if (!b || got != n) { printf("TC cannot read %s: %u of %u\n", path, (unsigned)got, (unsigned)n); free(b); return 0; }
	if (size) *size = n;
	return b;
}

static void fail(const char *why)
{
	printf("TC failed: %s\n", why);
	vid_clear(90, 10, 10);
	bfont_draw_str(vram_s + 640 * 220 + 60, 640, 1, why);
	for (;;) thd_sleep(1000);
}

static void catalog(void)
{
	const char *s = tc_file("catalog", 0);
	while (s && *s) {
		char line[256], *w[8];
		int n = strcspn(s, "\n"), k = 0;
		snprintf(line, sizeof line, "%.*s", n, s);
		s += n + (s[n] != 0);
		for (char *p = line; k < 8; ) { w[k++] = p; if (!(p = strchr(p, '|'))) break; *p++ = 0; }
		if (*w[0] == 'T' && k >= 7 && ntrack < 99) {
			TrackInfo *t = &tracks[ntrack++];
			snprintf(t->file, sizeof t->file, "%s", w[1]); snprintf(t->xml, sizeof t->xml, "%s", w[2]); snprintf(t->title, sizeof t->title, "%s", w[3]);
			snprintf(t->kind, sizeof t->kind, "%s", w[4]); t->length = atoi(w[5]); snprintf(t->id, sizeof t->id, "%s", w[6]);
		} else if (*w[0] == 'C' && k >= 7 && ncar < 99) {
			CarInfo *c = &cars_[ncar++];
			snprintf(c->file, sizeof c->file, "%s", w[1]); snprintf(c->id, sizeof c->id, "%s", w[2]); snprintf(c->title, sizeof c->title, "%s", w[3]);
			snprintf(c->kind, sizeof c->kind, "%s", w[4]); snprintf(c->drive, sizeof c->drive, "%s", w[5]); c->mass = atoi(w[6]);
		}
	}
}
static int car_of(const char *id) { for (int i = 0; i < ncar; i++) if (!strcmp(cars_[i].id, id)) return i; return -1; }

/* ------------------------------------------------- what is remembered */
struct Season { uint8_t on, round, car, field; uint16_t points[MOST_CARS]; };
struct Save { char magic[4]; uint8_t track, car[2], laps, bots, field, manual[2], no_abs[2], no_tcs[2], view[2], volume, lang, map, pro; Season season;
              struct { uint32_t id; float lap; } best[60]; };
static Save opt = { { 'T', 'C', 'S', '1' }, 0, { 0, 0 }, 3, 5, 0, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, 8, 255, 1, 0, {}, {} };
static volatile int saving;
static int dirty;
#define SAVEFILE "TORCS.S"

static float *best_of(int track, int make)
{
	uint32_t id = 5381;
	for (const char *s = tracks[track].id; *s; s++) id = id * 33 + (uint8_t)*s;
	for (auto &b : opt.best) if (b.id == id) return &b.lap;
	if (make) for (auto &b : opt.best) if (!b.id) { b.id = id; return &b.lap; }
	return 0;
}

static void vmu_load(void)
{
	maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
	void *b = 0;
	int n = 0;
	vmu_pkg_t p;
	if (!vmu || vmufs_read(vmu, SAVEFILE, &b, &n) < 0 || !b) return;
	if (vmu_pkg_parse((uint8_t *)b, n, &p) == 0 && p.data_len >= (int)sizeof opt && !memcmp(p.data, "TCS1", 4)) {
		memcpy(&opt, p.data, sizeof opt);
		if (opt.track >= ntrack) opt.track = 0;
		for (int i = 0; i < 2; i++) { if (opt.car[i] >= ncar) opt.car[i] = 0; opt.manual[i] &= 1; opt.no_abs[i] &= 1; opt.no_tcs[i] &= 1; opt.view[i] %= NVIEW; }
		if (opt.laps < 1 || opt.laps > 50) opt.laps = 3;
		if (opt.bots >= MOST_CARS) opt.bots = 5;
		if (opt.volume > 10) opt.volume = 8;
		opt.field &= 1; opt.map &= 1; opt.pro &= 1;
		if (opt.season.car >= ncar || opt.season.round > 20) opt.season.on = 0;
		if (opt.lang != 255) german = opt.lang == 1;
		printf("TC saved game loaded\n");
	}
	free(b);
}

static void *vmu_write(void *arg)
{
	static uint8_t icon[512];
	static vmu_pkg_t p;
	uint8_t *b = 0;
	int n = 0, r = -1;
	maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
	if (vmu) {
		memset(&p, 0, sizeof p);
		strcpy(p.desc_short, "TORCS");
		strcpy(p.desc_long, "The Open Racing Car Simulator");
		strcpy(p.app_id, "TORCS_DC");
		p.icon_cnt = 1; p.icon_data = icon; p.data = (const uint8_t *)arg; p.data_len = sizeof(Save);
		static const uint16_t pal[4] = { 0xf222, 0xffff, 0xf000, 0xffa0 };
		memcpy(p.icon_pal, pal, sizeof pal);
		for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {             /* a chequered flag */
			const int c = x < 4 ? 3 : y > 21 || x > 29 || y < 2 ? 0 : ((x - 4) / 5 + (y - 2) / 5) & 1 ? 1 : 2;
			if (x & 1) icon[y * 16 + x / 2] |= c; else icon[y * 16 + x / 2] = c << 4;
		}
		r = vmu_pkg_build(&p, &b, &n);
		if (r >= 0) r = vmufs_write(vmu, SAVEFILE, b, n, VMUFS_OVERWRITE);
		printf("TC save: %s, %d bytes\n", r < 0 ? "failed" : "ok", n);
		free(b);
	}
	saving = 0;
	return 0;
}
static void autosave(void)
{
	static Save s;
	if (!dirty || saving) return;
	dirty = 0;
	saving = 1;
	s = opt;
	if (!thd_create(1, vmu_write, &s)) saving = 0;
}

/* --------------------------------------------------------- controllers */
struct Input { float steer, gas, brake; int left, right, up, down, a, b, x, y, start, hold_b, there, any; };
static Input in[MOST_HUMANS];
static void read_pads(void)
{
	static uint32_t old_[MOST_HUMANS];
	static int stick_[MOST_HUMANS][2], wait_[MOST_HUMANS];
	for (int k = 0; k < MOST_HUMANS; k++) {
		Input *i = &in[k];
		memset(i, 0, sizeof *i);
		maple_device_t *dev = maple_enum_type(k, MAPLE_FUNC_CONTROLLER);
		cont_state_t *s = dev ? (cont_state_t *)maple_dev_status(dev) : 0;
		if (!s) continue;
		i->there = 1;
		float x = s->joyx / 127.0f, a = fabsf(x);
		a = a < .08f ? 0 : (a - .08f) / .9f;
		if (a > 1) a = 1;
		a = a * (.45f + .55f * a);                       /* fine in the middle */
		i->steer = x < 0 ? -a : a;
		if (s->buttons & CONT_DPAD_LEFT) i->steer = -1;
		if (s->buttons & CONT_DPAD_RIGHT) i->steer = 1;
		i->gas = s->rtrig / 255.0f; i->brake = s->ltrig / 255.0f;
		if (i->gas < .04f) i->gas = 0;
		if (i->brake < .04f) i->brake = 0;
		const int sx = s->joyx > 70 ? 1 : s->joyx < -70 ? -1 : 0, sy = s->joyy > 70 ? 1 : s->joyy < -70 ? -1 : 0;
		uint32_t b = s->buttons, down = b & ~old_[k];
		if (b & (CONT_DPAD_LEFT | CONT_DPAD_RIGHT) || sx) { if (++wait_[k] > 28 && !(wait_[k] & 3)) { if (b & CONT_DPAD_LEFT || sx < 0) i->left = 1; else i->right = 1; } } else wait_[k] = 0;
		i->left |= (down & CONT_DPAD_LEFT) != 0 || (sx < 0 && stick_[k][0] >= 0); i->right |= (down & CONT_DPAD_RIGHT) != 0 || (sx > 0 && stick_[k][0] <= 0);
		i->up = (down & CONT_DPAD_UP) != 0 || (sy < 0 && stick_[k][1] >= 0); i->down = (down & CONT_DPAD_DOWN) != 0 || (sy > 0 && stick_[k][1] <= 0);
		i->a = (down & CONT_A) != 0; i->b = (down & CONT_B) != 0; i->x = (down & CONT_X) != 0; i->y = (down & CONT_Y) != 0; i->start = (down & CONT_START) != 0;
		i->hold_b = (b & CONT_B) != 0;
		i->any = down != 0 || i->left || i->right || i->up || i->down;
		stick_[k][0] = sx; stick_[k][1] = sy; old_[k] = b;
		if ((b & (CONT_A | CONT_B | CONT_X | CONT_Y | CONT_START)) == (CONT_A | CONT_B | CONT_X | CONT_Y | CONT_START)) { while (saving) thd_sleep(10); arch_menu(); }
	}
}

/* ---------------------------------------------------------------- race */
enum { QUICK, TRAINING, SEASON, DUEL, SHOW };
static const char *const bot_car[10] = { "car1-stock1", "car1-stock1", "car1-trb1", "car2-trb1", "car3-trb1", "car4-trb1", "car5-trb1", "car6-trb1", "car7-trb1", "car1-trb3" };
static const uint8_t bot_order[10] = { 8, 5, 3, 6, 9, 2, 4, 7, 0, 1 };    /* a field of the same class first */
static int mode, humans, now_track = -1, racing_views[2];
static Entry field[MOST_CARS];
static int nfield;

static void loading(const char *what, int part, int of)
{
	pvr_wait_ready();
	draw_begin();
	draw_show_car(MOST_CARS - 1, 0, 0);
	draw_over();
	pic(0, 0, 0, 640, 480, 0xffffffff);
	box(0, 396, 640, 84, SHADE);
	text(40, 404, 1, WHITE, what);
	box(40, 446, 560, 6, 0x60ffffff);
	box(40, 446, 560.0f * part / of, 6, YELLOW);
	draw_end();
}

static void leave_race(void)
{
	sound_race(0, 0, 0, 0);
	if (now_track >= 0) { race_end(); race_no_track(); }
	draw_no_track();
	draw_no_cars();
	sound_no_cars();
	now_track = -1;
}

static int start_race(int track)
{
	const TrackInfo *t = &tracks[track];
	leave_race();
	const uint64_t begin = timer_ms_gettime64();
	pic_show(0, pictures, 1);
	loading(t->title, 0, nfield + 2);
	uint32_t size;
	char *f = load(t->file, &size);
	if (!f || draw_track(f, size)) { draw_no_track(); return -1; }
	loading(t->title, 1, nfield + 2);
	if (race_track(t->xml)) { draw_no_track(); return -1; }
	for (int i = 0; i < nfield; i++) {
		int c = car_of(field[i].car);
		if (c < 0) { c = i % ncar; snprintf(field[i].car, sizeof field[i].car, "%s", cars_[c].id); }
		loading(cars_[c].title, i + 2, nfield + 2);
		f = load(cars_[c].file, &size);
		if (f) sound_car(i, f);
		if (!f || draw_car(i, f, size, field[i].human ? -1 : field[i].bot, field[i].human ? 512 : 256)) { race_no_track(); draw_no_track(); draw_no_cars(); return -1; }
	}
	for (int i = 0; i < humans; i++) { helps[i].manual = opt.manual[i]; helps[i].no_abs = opt.no_abs[i]; helps[i].no_tcs = opt.no_tcs[i]; memset(&pads[i], 0, sizeof pads[i]); }
	const int laps = mode == TRAINING || mode == SHOW ? 99 : opt.laps;
	if (race_begin(field, nfield, laps, mode == TRAINING ? RM_TYPE_PRACTICE : RM_TYPE_RACE, opt.pro ? 3 : 1)) { race_no_track(); draw_no_track(); draw_no_cars(); return -1; }
	now_track = track;
	struct mallinfo mi = mallinfo();
	printf("TC race on %s: %d cars, %u ms to load, heap %d KB in use, video memory %d KB free, sound %d KB\n", t->id, nfield, (unsigned)(timer_ms_gettime64() - begin), mi.uordblks / 1024, (int)pvr_mem_available() / 1024, (int)snd_mem_available() / 1024);
	return 0;
}

static void again(void)                                 /* the same race from its start */
{
	race_end();
	draw_marks_clear();
	race_begin(field, nfield, mode == TRAINING || mode == SHOW ? 99 : opt.laps, mode == TRAINING ? RM_TYPE_PRACTICE : RM_TYPE_RACE, opt.pro ? 3 : 1);
}

/* humans at the end of the grid, as in a quick race of TORCS */
static void make_field(int bots, int car0, int car1, int same)
{
	nfield = 0;
	memset(field, 0, sizeof field);
	for (int i = 0; i < bots && nfield < MOST_CARS - humans; i++) {
		Entry *e = &field[nfield++];
		e->bot = bot_order[i % 10];
		snprintf(e->car, sizeof e->car, "%s", same && humans ? cars_[car0].id : bot_car[e->bot]);
	}
	for (int h = 0; h < humans; h++) {
		Entry *e = &field[nfield++];
		e->human = h + 1;
		snprintf(e->car, sizeof e->car, "%s", cars_[h ? car1 : car0].id);
	}
}

static const char *time_of(float t)
{
	static char b[4][16];
	static int k;
	char *s = b[k = (k + 1) & 3];
	if (t <= 0) return "--:--.--";
	const int c = (int)(t * 100 + .5f);
	snprintf(s, 16, "%d:%02d.%02d", c / 6000, c / 100 % 60, c % 100);
	return s;
}

static void gauge(const tCarElt *car, float x, float y, float k)         /* right lower corner */
{
	char b[16];
	const float rpm = car->_enginerpm / car->_enginerpmMax, red = car->_enginerpmRedLine / car->_enginerpmMax;
	box(x - 176 * k, y - 74 * k, 176 * k, 74 * k, SHADE);
	for (int i = 0; i < 20; i++) {
		const float at = i / 20.0f;
		const uint32_t c = at < rpm ? at > red - .06f ? RED : at > red - .2f ? YELLOW : 0xffe8ecf0 : 0x40ffffff;
		box(x - (168 - 8 * i) * k, y - (22 + i * .5f) * k, 6 * k, (14 + i * .5f) * k, c);
	}
	snprintf(b, sizeof b, "%d", (int)(fabsf(car->_speed_x) * 3.6f + .5f));
	text_right(x - 52 * k, y - 72 * k, 1.6f * k, WHITE, b);
	text(x - 48 * k, y - 50 * k, .55f * k, GREY, "km/h");
	const char *g = car->_gear < 0 ? "R" : !car->_gear ? "N" : 0;
	if (!g) { snprintf(b, sizeof b, "%d", car->_gear); g = b; }
	text_right(x - 8 * k, y - 78 * k, 1.05f * k, rpm > red - .06f ? RED : YELLOW, g);
}

static void hud(int p, int players)
{
	const tCarElt *car = race_car(p + 1);
	const float top = players > 1 && p ? 256 : 0, bottom = players > 1 && !p ? 224 : 480, k = players > 1 ? .8f : 1;
	char b[80];
	if (!car) return;
	gauge(car, 616, bottom - 14, k);
	const float y = top + 14;
	if (mode != TRAINING) {
		snprintf(b, sizeof b, "%d", car->_pos);
		float x = text(28, y - 4, 2 * k, WHITE, b);
		snprintf(b, sizeof b, "/%d", tc.s->_ncars);
		text(x + 2, y + 18 * k, .9f * k, GREY, b);
	}
	const int lap = car->_laps < 1 ? 1 : car->_laps;
	if (mode == TRAINING) snprintf(b, sizeof b, "%s %d", L("Lap", "Runde"), lap);
	else snprintf(b, sizeof b, "%s %d/%d", L("Lap", "Runde"), lap > opt.laps ? opt.laps : lap, opt.laps);
	text_right(612, y - 4, .95f * k, WHITE, b);
	text_right(612, y + 22 * k, .85f * k, car->_commitBestLapTime ? WHITE : RED, time_of(car->_laps < 1 ? 0 : (float)car->_curLapTime));
	snprintf(b, sizeof b, "%s %s", L("Last", "Letzte"), time_of(car->_lastLapTime));
	text_right(612, y + 46 * k, .65f * k, GREY, b);
	snprintf(b, sizeof b, "%s %s", L("Best", "Beste"), time_of(car->_bestLapTime));
	text_right(612, y + 64 * k, .65f * k, GREY, b);
	/* those around */
	if (mode != TRAINING && players < 2) {
		int from = car->_pos - 3;
		if (from > tc.s->_ncars - 5) from = tc.s->_ncars - 5;
		if (from < 0) from = 0;
		for (int i = from; i < from + 5 && i < tc.s->_ncars; i++) {
			const tCarElt *c = tc.s->cars[i];
			const float yy = 74 + (i - from) * 19;
			snprintf(b, sizeof b, "%d  %s", i + 1, c->_name);
			text(28, yy, .65f, c == car ? YELLOW : c->_state & RM_CAR_STATE_ELIMINATED ? DIM : WHITE, b);
			if (c != car && !(c->_state & RM_CAR_STATE_NO_SIMU) && car->_laps > 0) {
				const float gap = (c->_distRaced - car->_distRaced) / MAX(15.0f, (i < car->_pos - 1 ? car : c)->pub.speed);
				if (fabsf(gap) < 99) { snprintf(b, sizeof b, "%+.1f", (double)-gap); text_right(158, yy, .65f, GREY, b); }
			}
		}
	}
	if (opt.map && players < 2) draw_map(car, 28, 480 - 24 - 104, 104);
	/* fuel and damage */
	const float gx = 616 - 176 * k, gy = bottom - 14 - 86 * k;
	snprintf(b, sizeof b, "%.0f l", (double)car->_fuel);
	text(gx, gy - 6 * k, .6f * k, car->_fuel < 5 ? RED : GREY, b);
	const float hurt = car->_dammage / 10000.0f;
	box(gx + 60 * k, gy + 3 * k, 116 * k, 5 * k, 0x50ffffff);
	box(gx + 60 * k, gy + 3 * k, 116 * k * (hurt > 1 ? 1 : hurt), 5 * k, hurt > .6f ? RED : YELLOW);
	/* news */
	const float mid = top + (bottom - top) * .24f;
	if (race_big[0]) text_middle(320, mid, 2 * k, YELLOW, race_big);
	else if (car->_state & RM_CAR_STATE_ELIMINATED) text_middle(320, mid, 1.3f * k, RED, L("Out of the race", "Ausgeschieden"));
	else if (car->_state & RM_CAR_STATE_FINISH) { snprintf(b, sizeof b, "%s %d", L("Finished: place", "Im Ziel: Platz"), car->_pos); text_middle(320, mid, 1.4f * k, YELLOW, b); }
	if (race_msg[0]) text_middle(320, top + 10, .75f * k, WHITE, race_msg);
	if (car->ctrl.msg[2][0]) text_middle(320, top + 32, .75f * k, GREEN, car->ctrl.msg[2]);
	if (car->ctrl.msg[3][0]) text_middle(320, top + 52, .75f * k, RED, car->ctrl.msg[3]);
	if (car->_speed_x < -1.5f || cosf(RtTrackSideTgAngleL((tTrkLocPos *)&car->_trkPos) - car->_yaw) < -.3f) if (tc.s->currentTime > 3 && car->_gear > 0) text_middle(320, mid + 44, 1.2f * k, RED, L("Wrong way", "Falsche Richtung"));
}

/* ------------------------------------------------------------ screens */
enum { S_MAIN, S_SETUP, S_OPTIONS, S_RACE, S_PAUSE, S_RESULT, S_TABLE, S_ABOUT };
static int screen, item, shown_car = -1, shown_track = -1, shown_pic0 = -1;
static float turn, rest;
static int setup_car;                                   /* whose car is seen */

static const char *const season_tracks[] = { "corkscrew", "wheel-1", "brondehach", "e-track-3", "g-track-1", "e-track-6", "g-track-3", "street-1", "wheel-2", "ruudskogen", "aalborg", "alpine-1" };
static int season_n(void)
{
	int n = 0;
	for (auto s : season_tracks) for (int i = 0; i < ntrack; i++) if (!strcmp(tracks[i].id, s)) n++;
	return n ? n : ntrack < 5 ? ntrack : 5;
}
static int season_track(int k)
{
	int n = 0;
	for (auto s : season_tracks) for (int i = 0; i < ntrack; i++) if (!strcmp(tracks[i].id, s)) if (n++ == k) return i;
	return k % ntrack;
}

static void go(int s) { screen = s; item = 0; rest = 0; }
static void beep(int k) { sound_beep(k, opt.volume); }

/* what a menu wants while the picture is being drawn is done after it */
enum { T_NOTHING, T_START, T_LEAVE, T_AGAIN, T_RESULT };
static int todo, todo_screen;
static void leave_to(int s) { todo = T_LEAVE; todo_screen = s; }

static void menu_end(void) { leave_race(); shown_car = shown_track = shown_pic0 = -1; }

static void start(int m, int players)
{
	mode = m;
	humans = players;
	int t = opt.track;
	if (m == SEASON) {
		t = season_track(opt.season.round);
		make_field(MOST_CARS - 1, opt.season.car, 0, opt.season.field);
	} else make_field(m == TRAINING ? 0 : m == SHOW ? 8 : opt.bots, opt.car[0], opt.car[1], opt.field);
	if (!nfield) { humans = 1; make_field(0, opt.car[0], 0, 0); }
	for (int i = 0; i < 2; i++) racing_views[i] = opt.view[i];
	shown_car = shown_track = shown_pic0 = -1;
	if (start_race(t)) { menu_end(); go(S_MAIN); printf("TC the race could not begin\n"); return; }
	go(S_RACE);
}

static void hint(const char *s) { text_middle(320, 448, .65f, GREY, s); }
static void title(const char *s) { slope(0, 18, 640, 44, 0xd0c01818, 0x20c01818); text(36, 24, 1.3f, WHITE, s); }

static void arrows(float x0, float x1, float y) { text(x0, y, .8f, YELLOW, "<"); text(x1, y, .8f, YELLOW, ">"); }

static void menu_pictures(int background, float dt)
{
	if (shown_pic0 != background) { shown_pic0 = background; pic_show(0, pictures, background); }
	if (screen != S_SETUP) return;
	if (shown_track != opt.track && mode != SEASON) { shown_track = opt.track; pic_show(1, pictures, 4 + opt.track); }
	const int want = mode == SEASON ? opt.season.car : opt.car[setup_car];
	if (shown_car != want && (rest += dt) > .3f) {
		uint32_t size;
		char *f = load(cars_[want].file, &size);
		shown_car = want;
		if (f && !draw_car(0, f, size, -1, 512)) snprintf(draw_model(0)->name, sizeof draw_model(0)->name, "%s", cars_[want].id);
	}
}

static int step(int v, int by, int n) { return (v + by + n) % n; }

static void main_menu(const Input *i)
{
	const char *const items[] = { L("Quick race", "Schnelles Rennen"), L("Practice", "Training"), L("Championship", "Meisterschaft"), L("Two players", "Zwei Spieler"), L("Options", "Optionen"), L("About", "Über TORCS") };
	enum { N = 6 };
	if (i->up) { item = step(item, -1, N); beep(0); }
	if (i->down) { item = step(item, 1, N); beep(0); }
	if (i->a || i->start) {
		beep(1);
		setup_car = 0;
		if (item < 4) { mode = item == 0 ? QUICK : item == 1 ? TRAINING : item == 2 ? SEASON : DUEL; const int was = item; go(S_SETUP); if (was == 2 && !opt.season.on) { opt.season.car = opt.car[0]; } }
		else if (item == 4) go(S_OPTIONS); else go(S_ABOUT);
		return;
	}
	slope(0, 26, 640, 92, 0xe0b01414, 0x10b01414);
	text(44, 26, 2.7f, WHITE, "TORCS");
	text(48, 88, .72f, 0xffffe0d0, "The Open Racing Car Simulator");
	for (int k = 0; k < N; k++) {
		const float y = 176 + k * 38;
		if (k == item) slope(0, y - 3, 380, 34, 0xc0ffc400, 0x00ffc400);
		text(52, y, 1.1f, k == item ? 0xff101010 : WHITE, items[k]);
	}
	hint(L("A: choose", "A: auswählen"));
}

static void row(int k, float y, const char *name, const char *value)
{
	if (k == item) slope(0, y - 2, 420, 26, 0xc0ffc400, 0x20ffc400);
	text(36, y, .85f, k == item ? 0xff101010 : GREY, name);
	if (value) { text(190, y, .85f, k == item ? 0xff101010 : WHITE, value); }
}

static void setup_menu(const Input *i)
{
	enum { TRACK, CAR, CAR2, LAPS, BOTS, FIELD, GO, NEW };
	int list[8], n = 0;
	const int fresh = !opt.season.on;
	if (mode == SEASON) { if (fresh) { list[n++] = CAR; list[n++] = FIELD; } list[n++] = LAPS; list[n++] = GO; if (!fresh) list[n++] = NEW; }
	else { list[n++] = TRACK; list[n++] = CAR; if (mode == DUEL) list[n++] = CAR2; if (mode != TRAINING) { list[n++] = LAPS; list[n++] = BOTS; list[n++] = FIELD; } list[n++] = GO; }
	if (item >= n) item = n - 1;
	if (i->up) { item = step(item, -1, n); beep(0); }
	if (i->down) { item = step(item, 1, n); beep(0); }
	const int what = list[item], by = i->right ? 1 : i->left ? -1 : 0;
	if (what == CAR) setup_car = 0;
	if (what == CAR2) setup_car = 1;
	if (by) {
		beep(0);
		dirty = 1;
		if (what == TRACK) opt.track = step(opt.track, by, ntrack);
		else if (what == CAR || what == CAR2) { uint8_t *c = mode == SEASON ? &opt.season.car : &opt.car[setup_car]; *c = step(*c, by, ncar); rest = 0; }
		else if (what == LAPS) opt.laps = opt.laps + by < 1 ? 50 : opt.laps + by > 50 ? 1 : opt.laps + by;
		else if (what == BOTS) opt.bots = step(opt.bots, by, MOST_CARS - (mode == DUEL ? 1 : 0));
		else if (what == FIELD) { if (mode == SEASON) opt.season.field ^= 1; else opt.field ^= 1; }
	}
	if (i->b) { beep(1); autosave(); leave_to(S_MAIN); return; }
	if (i->start || (i->a && what == GO)) {
		beep(2);
		if (mode == SEASON && fresh) { const uint8_t c = opt.season.car, f = opt.season.field; memset(&opt.season, 0, sizeof opt.season); opt.season.car = c; opt.season.field = f; opt.season.on = 1; dirty = 1; }
		todo = T_START;
		return;
	}
	if (i->a && what == NEW) { opt.season.on = 0; dirty = 1; item = 0; beep(1); return; }
	const char *const names[] = { L("Quick race", "Schnelles Rennen"), L("Practice", "Training"), L("Championship", "Meisterschaft"), L("Two players", "Zwei Spieler") };
	title(names[mode]);
	char b[80];
	const int t = mode == SEASON ? season_track(fresh ? 0 : opt.season.round) : opt.track, c = mode == SEASON ? opt.season.car : opt.car[setup_car];
	for (int k = 0; k < n; k++) {
		const float y = 82 + k * 30;
		switch (list[k]) {
		case TRACK: row(k, y, L("Track", "Strecke"), tracks[opt.track].title); break;
		case CAR: row(k, y, mode == DUEL ? L("Car 1", "Auto 1") : L("Car", "Auto"), cars_[mode == SEASON ? opt.season.car : opt.car[0]].title); break;
		case CAR2: row(k, y, L("Car 2", "Auto 2"), cars_[opt.car[1]].title); break;
		case LAPS: snprintf(b, sizeof b, "%d", opt.laps); row(k, y, L("Laps", "Runden"), b); break;
		case BOTS: snprintf(b, sizeof b, "%d", opt.bots); row(k, y, L("Opponents", "Gegner"), b); break;
		case FIELD: row(k, y, L("They drive", "Sie fahren"), (mode == SEASON ? opt.season.field : opt.field) ? L("the same car", "dasselbe Auto") : L("their own cars", "ihre eigenen Autos")); break;
		case GO: row(k, y, L("Start", "Start"), 0); break;
		case NEW: row(k, y, L("New championship", "Neue Meisterschaft"), 0); break;
		}
		if (k == item && list[k] < GO) arrows(174, 404, y);
	}
	/* the track */
	const float x = 452;
	box(x - 12, 78, 184, 206, SHADE);
	if (mode == SEASON) {
		snprintf(b, sizeof b, "%s %d/%d", L("Race", "Rennen"), (fresh ? 0 : opt.season.round) + 1, season_n());
		text(x, 84, .75f, GREY, b);
		text(x, 106, .8f, WHITE, tracks[t].title);
		if (!fresh) {
			snprintf(b, sizeof b, "%d %s", opt.season.points[MOST_CARS - 1], L("points", "Punkte"));
			text(x, 136, .8f, YELLOW, b);
		}
	} else pic(1, x + 6, 84, 148, 148, 0xffffffff);
	snprintf(b, sizeof b, "%s, %.1f km", !strcmp(tracks[t].kind, "road") ? L("Road", "Straße") : !strcmp(tracks[t].kind, "dirt") ? L("Dirt", "Schotter") : "Oval", (double)tracks[t].length / 1000);
	text(x, 236, .65f, GREY, b);
	const float *best = best_of(t, 0);
	snprintf(b, sizeof b, "%s %s", L("Best", "Beste"), time_of(best ? *best : 0));
	text(x, 256, .65f, GREY, b);
	snprintf(b, sizeof b, "%s   %s   %s   %d kg", cars_[c].title, cars_[c].kind, cars_[c].drive, cars_[c].mass);
	text_middle(320, 424, .65f, WHITE, b);
	hint(L("Left, right: change   A, Start: go   B: back", "Links, rechts: ändern   A, Start: los   B: zurück"));
}

static void options_menu(const Input *i)
{
	enum { N = 11 };
	if (i->up) { item = step(item, -1, N); beep(0); }
	if (i->down) { item = step(item, 1, N); beep(0); }
	const int by = i->right || i->a ? 1 : i->left ? -1 : 0;
	if (by) {
		dirty = 1;
		switch (item) {
		case 0: case 1: opt.manual[item & 1] ^= 1; break;
		case 2: case 3: opt.no_abs[item & 1] ^= 1; break;
		case 4: case 5: opt.no_tcs[item & 1] ^= 1; break;
		case 6: opt.view[0] = step(opt.view[0], by, NVIEW); break;
		case 7: opt.pro ^= 1; break;
		case 8: opt.map ^= 1; break;
		case 9: opt.volume = step(opt.volume, by, 11); break;
		case 10: german ^= 1; opt.lang = german; break;
		}
		beep(1);
	}
	if (i->b || i->start) { beep(1); autosave(); go(S_MAIN); return; }
	title(L("Options", "Optionen"));
	char b[40];
	const char *const on = L("on", "an"), *const off = L("off", "aus");
	const char *const views[] = { L("behind", "dahinter"), L("far behind", "weit dahinter"), L("bonnet", "Motorhaube"), L("road", "Straße") };
	for (int k = 0; k < N; k++) {
		const float y = 80 + k * 31;
		const char *name = "", *v = "";
		const int p = k & 1;
		if (k < 6) snprintf(b, sizeof b, "%s %d", k < 2 ? L("Gears", "Schaltung") : k < 4 ? "ABS" : L("Traction", "Traktion"), p + 1);
		switch (k) {
		case 0: case 1: name = b; v = opt.manual[p] ? L("manual", "von Hand") : L("automatic", "Automatik"); break;
		case 2: case 3: name = b; v = opt.no_abs[p] ? off : on; break;
		case 4: case 5: name = b; v = opt.no_tcs[p] ? off : on; break;
		case 6: name = L("View", "Ansicht"); v = views[opt.view[0]]; break;
		case 7: name = L("Rules", "Regeln"); v = opt.pro ? L("with penalties", "mit Strafen") : L("simple", "einfach"); break;
		case 8: name = L("Map", "Karte"); v = opt.map ? on : off; break;
		case 9: name = L("Volume", "Lautstärke"); snprintf(b, sizeof b, "%d", opt.volume); v = b; break;
		case 10: name = "Language"; v = german ? "Deutsch" : "English"; break;
		}
		row(k, y, name, v);
	}
	hint(L("The numbers are those of the players   B: back", "Die Nummern sind die der Spieler   B: zurück"));
}

static void about(const Input *i)
{
	if (i->any) { beep(1); go(S_MAIN); return; }
	title(L("About", "Über TORCS"));
	static const char *const en[] = { "TORCS 1.3.7, The Open Racing Car Simulator, torcs.org", "(c) Eric Espié, Christophe Guionneau, Bernhard Wymann", "and those who built its tracks and cars.", "Free software: GNU GPL 2 or later.", "", "R, L: gas and brake       Stick: steering", "A, X: gears, when they are shifted by hand", "Y: view       B: limiter for the pits       Start: pause", "", "Stop in your pit for fuel and repairs.", "", "Dreamcast version (c) 2026 Pascal Papara, GPL 3" };
	static const char *const de[] = { "TORCS 1.3.7, The Open Racing Car Simulator, torcs.org", "(c) Eric Espie, Christophe Guionneau, Bernhard Wymann", "und alle, die Strecken und Autos gebaut haben.", "Freie Software: GNU GPL 2 oder neuer.", "", "R, L: Gas und Bremse       Stick: lenken", "A, X: Gänge, wenn von Hand geschaltet wird", "Y: Ansicht       B: Begrenzer für die Box       Start: Pause", "", "Halte in deiner Box für Benzin und Reparaturen.", "", "Dreamcast-Fassung (c) 2026 Pascal Papara, GPL 3" };
	for (unsigned k = 0; k < sizeof en / sizeof *en; k++) text(40, 86 + k * 28, .75f, WHITE, german ? de[k] : en[k]);
}

static const uint8_t points[MOST_CARS] = { 10, 8, 6, 5, 4, 3, 2, 1, 0, 0 };

static void to_result(void)
{
	for (int i = 0; i < tc.s->_ncars; i++) {
		const tCarElt *c = tc.s->cars[i];
		if (c->_driverType == RM_DRV_HUMAN && c->_bestLapTime > 0) { float *b = best_of(now_track, 1); if (b && (!*b || c->_bestLapTime < *b)) { *b = c->_bestLapTime; dirty = 1; } }
		if (mode == SEASON && !(c->_state & RM_CAR_STATE_ELIMINATED)) opt.season.points[c->index] += points[i];
	}
	if (mode == SEASON) { opt.season.round++; dirty = 1; }
	pic_show(0, pictures, 3);
	autosave();
	go(S_RESULT);
}

static void result(const Input *i)
{
	title(L("Result", "Ergebnis"));
	char b[64];
	box(24, 74, 592, 350, SHADE);
	text(400, 80, .65f, GREY, L("Time", "Zeit")); text(510, 80, .65f, GREY, L("Best lap", "Beste Runde"));
	for (int k = 0; k < tc.s->_ncars; k++) {
		const tCarElt *c = tc.s->cars[k];
		const float y = 102 + k * 31;
		const uint32_t col = c->_driverType == RM_DRV_HUMAN ? YELLOW : WHITE;
		snprintf(b, sizeof b, "%d", k + 1);
		text_right(64, y, .85f, col, b);
		text(80, y, .85f, col, c->_name);
		const int o = car_of(c->_carName);
		text(196, y + 3, .65f, GREY, o >= 0 ? cars_[o].title : "");
		if (c->_state & RM_CAR_STATE_ELIMINATED) text(400, y, .75f, RED, L("out", "aus"));
		else if (c->_laps - 1 < opt.laps && mode != TRAINING) { snprintf(b, sizeof b, "+%d %s", opt.laps - MAX(0, c->_laps - 1), L("laps", "Rd.")); text(400, y, .75f, GREY, b); }
		else text(400, y, .75f, col, time_of((float)c->_curTime));
		text(510, y, .75f, col, time_of(c->_bestLapTime));
	}
	hint(L("A: go on", "A: weiter"));
	if (rest > .5f && (i->a || i->start || i->b)) { beep(1); if (mode == SEASON) go(S_TABLE); else leave_to(S_SETUP); }
}

static void table(const Input *i)
{
	const int end = opt.season.round >= season_n();
	title(end ? L("Final standings", "Endstand") : L("Standings", "Gesamtwertung"));
	int order[MOST_CARS];
	for (int k = 0; k < nfield; k++) { int j = k; for (; j > 0 && opt.season.points[order[j - 1]] < opt.season.points[k]; j--) order[j] = order[j - 1]; order[j] = k; }
	char b[64];
	box(120, 74, 400, 350, SHADE);
	for (int k = 0; k < nfield; k++) {
		const tCarElt *c = &tc.carList[order[k]];
		const float y = 84 + k * 33;
		const uint32_t col = c->_driverType == RM_DRV_HUMAN ? YELLOW : WHITE;
		snprintf(b, sizeof b, "%d", k + 1);
		text_right(180, y, .9f, col, b);
		text(200, y, .9f, col, c->_name);
		snprintf(b, sizeof b, "%d", opt.season.points[order[k]]);
		text_right(490, y, .9f, col, b);
	}
	hint(L("A: go on", "A: weiter"));
	if (rest > .5f && (i->a || i->start || i->b)) { beep(1); if (end) { opt.season.on = 0; dirty = 1; autosave(); } leave_to(end ? S_MAIN : S_SETUP); }
}

static void pause_menu(const Input *i)
{
	const char *const items[] = { L("Go on", "Weiter"), L("Start again", "Neustart"), L("Quit", "Beenden") };
	if (i->up) { item = step(item, -1, 3); beep(0); }
	if (i->down) { item = step(item, 1, 3); beep(0); }
	box(0, 0, 640, 480, 0x80000000);
	text_middle(320, 130, 1.8f, WHITE, "Pause");
	for (int k = 0; k < 3; k++) {
		if (k == item) box(200, 206 + k * 42, 240, 34, 0xd0ffc400);
		text_middle(320, 210 + k * 42, 1.05f, k == item ? 0xff101010 : WHITE, items[k]);
	}
	if (i->b || i->start || (i->a && item == 0)) { beep(1); go(S_RACE); }
	else if (i->a && item == 1) { beep(1); todo = T_AGAIN; }
	else if (i->a) {
		beep(1);
		if (mode == TRAINING) todo = T_RESULT; else leave_to(S_SETUP);
	}
}

/* ------------------------------------------- TOUR.TXT, for the tests */
#ifdef TC_PROFILE
#include "profile.inc"
#endif
static char *tour;
static float tour_left;
static int tour_shot, tour_drive, tour_still;
static void tour_next(void)
{
	char line[80], what[16] = "", a[40] = "", b[40] = "";
	tour_shot++;
	int n = strcspn(tour, "\n"), v = 0;
	float s = 1, warp = 0;
#ifdef TC_PROFILE
	if (now_track >= 0) prof_stop("all");
#endif
	if (!*tour) { printf("TC tour complete\n"); for (;;) thd_sleep(1000); }
	snprintf(line, sizeof line, "%.*s", n, tour);
	tour += n + (tour[n] != 0);
	if (sscanf(line, "race %39s %39s %d %f %f", a, b, &v, &s, &warp) == 5) {         /* track, car, view, seconds before the picture, seconds nobody sees */
		tour_drive = v >= 10;
		v %= 10;
		for (int i = 0; i < ntrack; i++) if (!strcmp(tracks[i].id, a)) opt.track = i;
		if (car_of(b) >= 0) opt.car[0] = car_of(b);
		opt.car[1] = opt.car[0];
		menu_end();
		start(tour_drive ? DUEL : SHOW, tour_drive ? 2 : 0);
		racing_views[0] = racing_views[1] = v;
		if (now_track >= 0) {
			const uint64_t t = timer_ms_gettime64();
#ifdef TC_PROFILE
			prof_start();
#endif
			for (float at = 0; at < warp; at += .1f) race_run(.1);
#ifdef TC_PROFILE
			prof_stop("race");
			prof_start();
#endif
			printf("TC %.0f s of the race in %u ms\n", (double)warp, (unsigned)(timer_ms_gettime64() - t));
		}
	} else if (sscanf(line, "%15s %f", what, &s) >= 1) {
		menu_end();
		screen = !strcmp(what, "setup") ? S_SETUP : !strcmp(what, "options") ? S_OPTIONS : !strcmp(what, "about") ? S_ABOUT : S_MAIN;
		mode = QUICK;
		setup_car = 0;
	}
	tour_left = s + .8f;
	tour_still = 0;
}

/* ---------------------------------------------------------------- main */
int main(void)
{
	uint32_t size;
	if (!(common = load("COMMON.BIN", &size)) || tc_mount(common)) fail("COMMON.BIN is missing");
	pictures = tc_file("pictures", 0);
	catalog();
	if (!pictures || !ntrack || !ncar) fail("There are no tracks or cars");
	flashrom_syscfg_t sys;
	if (flashrom_get_syscfg(&sys) >= 0) german = sys.language == FLASHROM_LANG_GERMAN;
	if (draw_init() < 0) fail("Video memory");
	sound_init();
	vmu_load();
	printf("TC %d tracks, %d cars, heap %d KB\n", ntrack, ncar, mallinfo().uordblks / 1024);
	file_t f = fs_open("/cd/TOUR.TXT", O_RDONLY);
	if (f >= 0) { fs_close(f); if ((tour = load("TOUR.TXT", &size))) tour[size] = 0; }
	uint64_t last = timer_us_gettime64(), mark = last, sim = 0, busy = 0;
	int frames = 0, most = 0;
	float idle = 0;
	for (;;) {
		const uint64_t t = timer_us_gettime64();
		float dt = (t - last) / 1e6f;
		last = t;
		if (dt > .1f) dt = .1f;
		read_pads();
		Input all = in[0];
		if (mode == DUEL || screen < S_RACE) { const Input &o = in[1]; all.up |= o.up; all.down |= o.down; all.left |= o.left; all.right |= o.right; all.a |= o.a; all.b |= o.b; all.start |= o.start; all.any |= o.any; }
		rest += screen >= S_RESULT ? dt : 0;
		if (tour && (tour_left -= dt) <= 0) { tour_next(); last = timer_us_gettime64(); continue; }
		if (tour && tour_left < .8f) { if (tour_still < 3 && ++tour_still == 3) printf("TC place %d\n", tour_shot); if (tour_still) dt = 0; }
		const int race = screen == S_RACE || screen == S_PAUSE;
		uint64_t a = timer_us_gettime64();
		if (screen == S_RACE) {
			for (int h = 0; h < humans; h++) {
				Pad *p = &pads[h];
				p->steer = in[h].steer; p->gas = in[h].gas; p->brake = in[h].brake; p->limiter = in[h].hold_b;
				p->shift_up |= in[h].a; p->shift_down |= in[h].x;
				if (in[h].y) { racing_views[h] = opt.view[h] = (racing_views[h] + 1) % NVIEW; dirty = 1; }
				if (tour_drive) { p->gas = .5f; p->steer = 0; }
			}
			race_run(dt);
			if (mode == SHOW && !tour && all.any) { menu_end(); go(S_MAIN); continue; }
			if (all.start && mode != SHOW) { go(S_PAUSE); }
			bool done = race_over();
			if (!done && humans) {                                  /* nobody waits for the last bots */
				static float over;
				done = true;
				for (int h = 0; h < humans; h++) { const tCarElt *c = race_car(h + 1); if (!(c->_state & (RM_CAR_STATE_FINISH | RM_CAR_STATE_ELIMINATED))) done = false; }
				over = done ? over + dt : 0;
				done = done && (over > 8 || (over > 1.5f && all.a));
				if (done) over = 0;
			}
			if (done) { if (mode == SHOW) { menu_end(); go(S_MAIN); } else to_result(); continue; }
		}
		uint64_t b = timer_us_gettime64();
		sim += b - a;
		const int menu = !race && screen != S_RESULT && screen != S_TABLE;
		if (menu) menu_pictures(screen == S_MAIN || screen == S_ABOUT ? 0 : 2, dt);
		const tCarElt *who[2];
		int players = mode == DUEL && humans == 2 ? 2 : 1, views[2] = { racing_views[0], racing_views[1] };
		if (race) {
			for (int h = 0; h < players; h++) who[h] = race_car(h + 1);
			if (mode == SHOW) {                                     /* others are seen from time to time */
				const int k = tour ? 1 : (int)(tc.s->currentTime / 12 + 1) % tc.s->_ncars;
				who[0] = tc.s->cars[k];
				if (!tour) views[0] = (int)(tc.s->currentTime / 12) & 1 ? VIEW_CHASE : VIEW_TV;
			}
		}
		pvr_wait_ready();
		uint64_t c = timer_us_gettime64();
		draw_begin();
		if (race) draw_race(who, views, players, screen == S_PAUSE ? 0 : dt);
		else draw_show_car(screen == S_SETUP ? 0 : MOST_CARS - 1, turn += dt * .6f, dt);
		draw_over();
		if (race) {
			if (mode != SHOW) { for (int h = 0; h < players; h++) hud(h, players); if (players > 1) box(0, 224, 640, 32, 0xff000000); }
			else if (!tour) { text(36, 24, 1.6f, WHITE, "TORCS"); if ((int)(tc.s->currentTime * 1.5) & 1) text_middle(320, 430, .9f, YELLOW, L("Press Start", "Start drücken")); }
			if (screen == S_PAUSE) pause_menu(&all);
		} else {
			if (screen != S_SETUP) pic(0, 0, 0, 640, 480, 0xffffffff);
			const int s = screen;
			if (s == S_MAIN) main_menu(&all); else if (s == S_SETUP) setup_menu(&all); else if (s == S_OPTIONS) options_menu(&all); else if (s == S_RESULT) result(&all); else if (s == S_TABLE) table(&all); else about(&all);
		}
		draw_end();
		busy += timer_us_gettime64() - c;
		const float eyes[2][3] = { { draw_eye(0)[0], draw_eye(0)[1], draw_eye(0)[2] }, { draw_eye(1)[0], draw_eye(1)[1], draw_eye(1)[2] } };
		if (screen == S_RACE && now_track >= 0 && who[0]) sound_race(who, players, eyes, mode == SHOW && !tour ? opt.volume / 2 : opt.volume); else sound_race(0, 0, 0, 0);
		if (todo) {
			const int what = todo;
			todo = T_NOTHING;
			pvr_wait_ready();                                       /* nothing is taken away while the chip draws with it */
			if (what == T_START) start(mode, mode == DUEL ? 2 : 1);
			else if (what == T_AGAIN) { again(); go(S_RACE); }
			else if (what == T_RESULT) to_result();
			else { menu_end(); go(todo_screen); }
			last = timer_us_gettime64();
			continue;
		}
		idle = all.any || screen != S_MAIN ? 0 : idle + dt;
		if (idle > 45 && !tour) { idle = 0; opt.track = rand() % ntrack; start(SHOW, 0); last = timer_us_gettime64(); }
		if (draw_corners > most) most = draw_corners;
		if (++frames == 120) {
			printf("TC fps %.1f race %.1f ms draw %.1f ms corners %d heap %d\n", 120e6 / (double)(t - mark), (double)sim / 120e3, (double)busy / 120e3, most, mallinfo().uordblks / 1024);
			mark = t; sim = busy = 0; frames = most = 0;
		}
	}
}
