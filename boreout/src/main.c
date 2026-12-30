/* Boreout DC: menus, loading, controller. An arcade racer of its own; tracks and cars of a disc the player has can join in. GPL v3 */
#include <kos.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#include <stdlib.h>
#include <string.h>
#include "render.h"
#include "sound.h"
#include "mission.h"
#include "ui.h"
#include <dc/scif.h>
#include "fx.h"
#include "options.h"
#include <dc/maple/purupuru.h>
#include <dc/sound/sound.h>
KOS_INIT_FLAGS(INIT_DEFAULT);
#ifdef BD_TOUR                                           /* make TOUR=n: road n by itself, for tests in an emulator */
#define PLAYER wild(&in)
#elif defined BD_FLOW                                    /* make FLOW=1: plays through menus and missions by itself, eight times as fast */
#define PLAYER NULL
#else
#define PLAYER &in
#endif
#if defined BD_TOUR || defined BD_FLOW
#include <malloc.h>
#include <unistd.h>
#include <dc/sound/sound.h>
static unsigned room(void) { return (0x8d000000u - 65536 - (uintptr_t)sbrk(0) + mallinfo().fordblks) >> 10; }
#endif
typedef struct { char name[24], file[8]; } Entry;
typedef struct { char magic[4]; uint32_t ntrack, ncar, nsong, nother; Entry e[]; } Catalog;
enum { M_INTRO, M_TITLE, M_MAIN, M_MISSION, M_CAR, M_GEAR, M_TRACK, M_OPTIONS, M_SPECIAL, M_RECORDS, M_VOICES, M_LOAD, M_RACE, M_PAUSE, M_PAUSED, M_RESULT };      /* PAUSED: the options within a pause */
enum { R_RACE, R_TIME, R_JOB };                          /* against others and the clock; alone; a mission */
#define NTRAFFIC 6
#define NPAINT 8
static Catalog *cat; static int mode, picked_track, picked_car, picked_paint, row, kind; static uint8_t *trackfile, *carfile[4], *otherfile[NTRAFFIC]; static size_t carsize[4], othersize[NTRAFFIC]; static CarNum nums[4], others[NTRAFFIC]; static int nmodel, nother; static char why[64]; static float note_t, since, turn_, moved, progress, flash; static char note[64]; static int note_kind;
static int sim_us, shown_car = -1, nvoices; static uint32_t old; static const uint32_t paints[NPAINT] = { 0xff1e1e74, 0xff7c0c08, 0xff9ca4a6, 0xffe6c014, 0xff141416, 0xff7894ac, 0xff0a3a3a, 0xffb04c10 }, dull[8] = { 0xffc8ccd0, 0xff8c9298, 0xff3c5078, 0xff7c2c28, 0xff40584a, 0xffb8a888, 0xff303236, 0xffe4e4e0 };
#ifdef BD_TOUR
static const Input *wild(Input *in) {                    /* drives fast, drifts now and then, and every 14 seconds into what comes along */
    const float t = fmodf(g.t, 14); autopilot(&cars[0], in); in->gas = 1; in->boost = 1;
#ifdef BD_TANK
    if (cars[0].crash <= 0) cars[0].boost = 1;
#endif
    in->brake = 0; in->skip = 0; if (t > 11 && cars[0].crash <= 0) { const Car *best = NULL; float near = 90; for (int i = NRACER; i < NCAR; i++) { const float dx = cars[i].x - cars[0].x, dz = cars[i].z - cars[0].z, d = dx * sinf(cars[0].yaw) + dz * cosf(cars[0].yaw); if (cars[i].n && d > 4 && d < near) { near = d; best = &cars[i]; } } if (best) in->steer = clampf(wrap(atan2f(best->x - cars[0].x, best->z - cars[0].z) - cars[0].yaw) * 4, -1, 1); }
    else if (t > 5 && t < 6 && fabsf(in->steer) > .15f) { in->brake = 1; in->steer = in->steer > 0 ? 1 : -1; } return in;
}
#endif
Save save; static Mission job; static Tally tally; static int picked_job, won; static volatile int saving; int dirty;
#define SAVEFILE "BOREOUT_DC"
static int vmu_load(void) {
    int bad = 1; maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD); void *b = NULL; int n = 0; vmu_pkg_t p; if (!vmu || vmufs_read(vmu, SAVEFILE, &b, &n) < 0 || !b) return 1;
    if (vmu_pkg_parse(b, n, &p) == 0 && p.data_len >= (int)sizeof save) memcpy(&save, p.data, sizeof save), bad = 0; free(b); return bad;
}
static void *vmu_write(void *arg) {                       /* in a thread of its own: a card takes seconds */
    static uint8_t icon[512]; static vmu_pkg_t p; uint8_t *b = NULL; int n = 0; maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
    if (vmu) {
        memset(&p, 0, sizeof p); strcpy(p.desc_short, "Boreout DC"); strcpy(p.desc_long, "Missions and best laps"); strcpy(p.app_id, "BOREOUTDC"); p.icon_cnt = 1; p.icon_data = icon; p.icon_pal[0] = 0xf134; p.icon_pal[1] = 0xfe52; p.icon_pal[2] = 0xffff;
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { const int c = y > 12 && y < 22 && x > 3 && x < 28 ? 1 : (y > 20 && y < 25 && ((x > 6 && x < 11) || (x > 20 && x < 25))) || (y > 8 && y < 13 && x > 9 && x < 22) ? 2 : 0; icon[y * 16 + x / 2] |= x & 1 ? c : c << 4; }
        p.data = arg; p.data_len = sizeof save; if (vmu_pkg_build(&p, &b, &n) >= 0) vmufs_write(vmu, SAVEFILE, b, n, VMUFS_OVERWRITE); free(b); memset(icon, 0, sizeof icon);
    } saving = 0; return NULL;
}
static void autosave(void) { static Save s; if (!dirty || saving) return; dirty = 0; saving = 1; s = save; if (!thd_create(1, vmu_write, &s)) saving = 0; }

static void (*hook)(float); static void *load_once(const char *file, size_t *size) {
    char path[32]; snprintf(path, sizeof path, "/cd/%.12s", file); file_t f = fs_open(path, O_RDONLY); if (f == FILEHND_INVALID) return 0; size_t n = fs_total(f), got = 0; uint8_t *b = n && n < 12u << 20 ? memalign(32, (n + 31) & ~31u) : 0;
    while (b && got < n) { ssize_t r = fs_read(f, b + got, n - got < 65536 ? n - got : 65536); if (r <= 0) { free(b); b = 0; break; } got += r; if (hook && !(got >> 16 & 7)) hook((float)got / n); } fs_close(f); if (size) *size = n; return b;
}
static void *load(const char *file, size_t *size) { void *b = NULL; for (int i = 0; i < 4 && !(b = load_once(file, size)); i++) { printf("BD %s: read again\n", file); thd_sleep(150); } return b; }      /* a burned disc may need another try */
static void dollars(char *b, size_t n, int m) { if (m >= 1000000) snprintf(b, n, "$%d,%03d,%03d", m / 1000000, m / 1000 % 1000, m % 1000); else if (m >= 1000) snprintf(b, n, "$%d,%03d", m / 1000, m % 1000); else snprintf(b, n, "$%d", m); }
static void clock_(char *b, size_t n, float t) { int c = (int)(t * 1000); snprintf(b, n, "%d:%02d.%03d", c / 60000, c / 1000 % 60, c % 1000); }
/* a name of the catalog holds more behind strokes: of a car how hard it is, of a road its map and its picture */
#if defined BD_TOUR || defined BD_FLOW
static void shoot(int n) {                              /* tests: the picture on the screen as text, half as wide and high */
    static int fast; if (!fast++) scif_set_parameters(1562500, 1), scif_init(); static char line[320 * 4 + 1]; const volatile uint16_t *p = (const volatile uint16_t *)(0xa5000000 + (*(volatile uint32_t *)0xa05f8050 & 0x7ffffc)); printf("BDSHOT %d mode %d node %d at %d %d %d road %d cm, eye %d %d %d\n", n, mode, cars[0].node, (int)(cars[0].x * 100), (int)(cars[0].y * 100), (int)(cars[0].z * 100), track ? (int)(node[cars[0].node].p[1] * 100) : 0, (int)(eye[0] * 100), (int)(eye[1] * 100), (int)(eye[2] * 100));
    for (int y = 0; y < 240; y++) { for (int x = 0; x < 320; x++) { const unsigned v = p[y * 2 * 640 + x * 2]; for (int k = 0; k < 4; k++) line[x * 4 + k] = "0123456789abcdef"[v >> (12 - 4 * k) & 15]; } printf("BDL%s\n", line); }
}
#endif
static const Entry *road(int i) { return &cat->e[i]; }
static const Entry *car_(int i) { return &cat->e[cat->ntrack + i]; }
static int part(const Entry *e, int n, char *out) { int k = 0; for (int i = 0; i < 24 && e->name[i]; i++) { if (e->name[i] == '|') { if (!n--) break; continue; } if (!n && k < 23) out[k++] = e->name[i]; } out[k] = 0; return k; }
static int number(const Entry *e, int n) { char s[24]; part(e, n, s); return atoi(s); }
static void list(const char *const *what, int n, int at, float y, float step, uint32_t open) { for (int i = 0; i < n; i++) ui_item(82, y + i * step, what[i], i == at, open >> i & 1); }
static void arrows(float y) {
    if (!ui_part(P_BUTTONS, 64, y, 94, y + 40, 5, 88, 34, 126, 0xffffffff)) { flat_head(); tri(94, y, 64, y + 20, 94, y + 40, 0xffffffff); } if (!ui_part(P_BUTTONS, 546, y, 576, y + 40, 34, 88, 5, 126, 0xffffffff)) { flat_head(); tri(546, y, 576, y + 20, 546, y + 40, 0xffffffff); }
}
static void behind(int k) { if (!ui_pic(P_ROAD + (k > 0 && k <= 16 ? k - 1 : 0), 0, 60, 640, 480, 0xffffffff)) box(0, 60, 640, 480, 0xff1c3f9c, 0xff060c20); }
/* the road that is picked: its picture, its map, and what is asked for */
static void preview(const char *title) {
    char s[48], t[24]; const Entry *e = road(picked_track); const int map = number(e, 1); depth(1); behind(number(e, 2)); ui_frame(title, -1); if (map > 0 && map <= 7) ui_pic(P_MAP + map - 1, 318, 100, 590, 440, 0xd0605cf0); depth(0); if (mode == M_TRACK) return;
    if (kind == R_JOB) { ui_text(F_EDGE, 114, 118, 26, 0xffffffff, job.text, 0); snprintf(s, sizeof s, "%d", job.laps); } else { snprintf(s, sizeof s, "%d", kind == R_TIME ? 5 : 3); if (picked_track < NBEST && save.best[picked_track] > 0) { ui_text(F_EDGE, 114, 118, 26, 0xffffffff, "Best Lap:", 0); clock_(t, sizeof t, save.best[picked_track]); ui_right(F_EDGE, 380, 118, 26, 0xffffffff, t, 0); } }
    ui_text(F_EDGE, 114, 148, 26, 0xffffffff, "Laps:", 0); ui_right(F_EDGE, 380, 148, 26, 0xffffffff, s, 0);
    part(car_(picked_car), 0, t); ui_text(F_EDGE, 84, 376, 30, 0xffffffff, t, .25f); part(e, 0, t); ui_text(F_EDGE, 344, 376, 30, 0xffffffff, t, .25f);
}
static void hud(void) {
    char s[64], t[24]; const Car *c = &cars[0]; static float drop_; const float dt = TICK; note_t -= 0;
    if (flash > 0) { box(0, 0, 640, 480, (uint32_t)(flash * 255) << 24 | 0xffffff, (uint32_t)(flash * 255) << 24 | 0xffffff); }
    if (c->crash > 0) { drop_ = 2.2f; if (g.money > 0) { dollars(s, sizeof s, g.money); const float grow = c->age < .25f ? 1 + (.25f - c->age) * 2 : 1; ui_centre(F_HEAD, 320, 372, 30 * grow, 0xffe02820, s, .25f); if (g.pile > 1) { snprintf(s, sizeof s, "%d vehicles", g.pile); ui_centre(F_EDGE, 320, 406, 22, 0xffffffff, s, 0); } } if (c->age < .1f) box(0, 0, 640, 480, 0x90ffffff, 0x90ffffff); return; }
    if (drop_ > 0 && g.lastmoney > 0) { drop_ -= dt; dollars(s, sizeof s, g.lastmoney); ui_centre(F_HEAD, 320, 372, 30, 0xffe02820, s, .25f); }
    if (c->burning || fabsf(c->vf) > 54) {               /* the air at the edges of the picture */
        static uint32_t n; const float hard = c->burning ? 1 : (fabsf(c->vf) - 54) / 12; layer(); flat_head(); for (int i = 0; i < 26; i++) { n = n * 1103515245 + 12345; const float a = i * (2 * PI / 26) + (n >> 16 & 63) * .003f, x = cosf(a), y = sinf(a) * .8f, in_ = 250 + (n >> 22 & 127), out = 470; const uint32_t q = (uint32_t)(clampf(hard, 0, 1) * (22 + (n >> 10 & 31))); const float w = 5; tri(320 + x * in_, 240 + y * in_, 320 + x * out - y * w, 240 + y * out + x * w, 320 + x * out + y * w, 240 + y * out - x * w, q << 24 | 0xdcecff); } }
    ui_text(F_EDGE, 58, 56, 26, 0xffffffff, "Timer:", 0); clock_(t, sizeof t, g.t); ui_text(F_EDGE, 132, 56, 26, 0xffffffff, t, 0); if (c->best > 0) { clock_(t, sizeof t, c->best); ui_text(F_EDGE, 58, 84, 22, 0xffd8dce0, "Best:", 0); ui_text(F_EDGE, 132, 84, 22, 0xffd8dce0, t, 0); }
    if (g.timed && g.state == S_DRIVE) { const float add = g.sector > 0 && g.t - g.sector < 1.6f; snprintf(s, sizeof s, "%d", (int)ceilf(g.clock)); ui_centre(F_BIG, 320, 44, g.clock < 10 && !add && g.clock - floorf(g.clock) > .5f ? 62 : 54, add ? 0xff20d030 : 0xffe82820, s, .1f); }
    { snprintf(s, sizeof s, "%08d", (int)g.score); int z = 0; while (z < 7 && s[z] == '0') z++; const float w = ui_width(F_EDGE, 26, s), x = 583 - w; ui_right(F_EDGE, x - 6, 56, 26, 0xffffffff, "Score:", 0); char lead[9]; memcpy(lead, s, z); lead[z] = 0; ui_text(F_EDGE, x, 56, 26, 0xff80848c, lead, 0); ui_text(F_EDGE, x + ui_width(F_EDGE, 26, lead), 56, 26, 0xffffffff, s + z, 0); }
    int lap = c->lap < 1 ? 1 : c->lap > g.laps ? g.laps : c->lap; snprintf(s, sizeof s, "Lap: %d/%d", lap, g.laps); ui_right(F_EDGE, 583, 84, 26, 0xffffffff, s, 0); if (cars[1].n) { snprintf(s, sizeof s, "Pos: %d/%d", c->place, NRACER); ui_right(F_EDGE, 583, 112, 26, 0xffffffff, s, 0); }
    ui_dial(427, 314, (int)(fabsf(c->vf) * 2.237f), g.state == S_GRID ? 1200 : c->rpm, g.state == S_GRID ? 0 : c->gear);
    const int beat = c->ready && ((int)(g.t * (c->burning ? 12 : 5)) & 1); if (ui_part(P_BOOST, 54, 408, 184, 441, 0, c->ready ? 5 : 93, 128, c->ready ? 38 : 126, 0xffffffff)) ui_part(P_BOOST, 60, 415, 60 + 118 * c->boost, 433, 6, c->ready ? 44 : 70, 6 + 115 * c->boost, c->ready ? 62 : 88, beat ? 0xffffffff : 0xffd8d8d8);
    else { box(54, 408, 184, 440, 0xe0000000, 0xe0000000); box(58, 412, 58 + 122 * c->boost, 436, beat ? 0xffffffff : c->ready ? 0xffff5020 : 0xffffd020, c->ready ? 0xffe02010 : 0xffe09010); }
    const int sign = g.state == S_DRIVE ? fx_sign() : 0; if (sign) ui_pic(P_SIGN + sign - 1, 288, g.timed ? 108 : 60, 352, g.timed ? 172 : 124, 0xffffffff); if ((sign == 1 || sign == 2) && (int)(g.t * 4) & 1) ui_part(P_BEND, sign == 2 ? 518 : 122, 171, sign == 2 ? 580 : 60, 285, 0, 0, 64, 128, 0xb018d818);
    s[0] = 0; if (c->drift || g.drifted > 25) snprintf(s, sizeof s, "Drift: %dm", (int)g.drifted); else if (g.against > 12) snprintf(s, sizeof s, "Oncoming: %dm", (int)g.against); if (s[0] && g.state == S_DRIVE) ui_centre(F_HEAD, 320, 414, 25, 0xff30e040, s, 0);
    if (g.state == S_GRID) { const float q = g.count - floorf(g.count); snprintf(s, sizeof s, "%d", (int)g.count + 1); const float size = 90 + 60 * q; ui_centre(F_BIG, 320, 210 - size / 2, size, 0xff20d030, s, .1f); if (kind == R_JOB) ui_centre(F_EDGE, 320, 290, 28, 0xffffffff, job.text, .2f); }
    else if (note_t > 0) ui_centre(note_kind ? F_BIG : F_HEAD, 320, note_kind ? 176 : 336, note_kind ? 58 : 28, 0xff30e040, note, note_kind ? .1f : 0);
    if (kind == R_JOB && g.state == S_DRIVE) { if (job.goal == G_CLOSE) snprintf(s, sizeof s, "Near misses %d/%d", tally.close, (int)job.want); else if (job.goal == G_CLEAN) snprintf(s, sizeof s, "Crashes %d/%d", tally.wrecks, (int)job.want); else if (job.goal == G_TIME) { clock_(t, sizeof t, job.want); snprintf(s, sizeof s, "Lap below %s", t); } else snprintf(s, sizeof s, "%s", job.text); ui_text(F_EDGE, 58, 380, 22, 0xffffe070, s, 0); }
}
static const int logos[5] = { P_LEGAL, P_ACCLAIM, P_CRIT, P_RENDER, P_DOLBY }; static int logo;
static float opened;                                     /* so long ago the screen changed */
static void overlay(void) {
    char s[64], t[24]; ui_fly((mode >= M_MAIN && mode <= M_VOICES) || mode == M_PAUSED ? opened : 9);
    if (mode == M_INTRO) { const float in_ = clampf(since / .45f, 0, 1), out = clampf((3.8f - since) / .45f, 0, 1), k = fminf(in_, out); const uint32_t q = 255 * k; ui_pic(logos[logo], 0, 0, 640, 480, 0xff000000 | q << 16 | q << 8 | q); return; }
    if (mode == M_TITLE) {
        if (!ui_pic(P_TITLE, 0, 0, 640, 480, 0xffffffff)) { box(0, 0, 640, 480, 0xff16324a, 0xff0a141e); box(60, 214, 580, 220, 0xffe8592b, 0xffe8592b); text(320 - text_width(64, "BOREOUT DC") / 2, 140, 64, 0xffffffff, "BOREOUT DC"); text(320 - text_width(24, "Traffic is only boring if you brake") / 2, 236, 24, 0xffa8bccc, "Traffic is only boring if you brake"); }
        ui_pic(P_LOGO, 150, 18, 488, 102, 0xffffffff); const uint32_t a = 90 + 165 * (.5f + .5f * sinf(since * 4)); ui_centre(F_HEAD, 320, 400, 32, a << 24 | 0xffffff, "Press START", 0); if (why[0]) ui_centre(F_EDGE, 320, 440, 22, 0xffff8060, why, 0); return; }
    if (mode == M_MAIN) { static const char *const what[6] = { "Missions", "Single Race", "Time Attack", "Special", "Options", "High Scores" }; ui_frame("Boreout DC", P_MENU); list(what, 6, row, 118, 42, ~0u); int n = 0; for (int i = 0; i < NMISSION; i++) n += save.done >> i & 1; snprintf(s, sizeof s, "Missions: %d/%d", n, NMISSION); ui_text(F_EDGE, 82, 410, 22, 0xffc8d4e8, s, 0); ui_buttons(NULL, "Select"); return; }
    if (mode == M_MISSION) {
        ui_frame("Missions", P_MENU); const int from = picked_job > 4 ? picked_job - 4 : 0; for (int i = from; i < NMISSION && i < from + 7; i++) { Mission k; mission_get(i, cat->ntrack, cat->ncar, &k); const int open = mission_open(&save, i); ui_item(82, 108 + (i - from) * 36, open ? k.text : "Locked", i == picked_job, open); if (save.done >> i & 1) ui_right(F_EDGE, 584, 110 + (i - from) * 36, 26, 0xff40e050, "OK", 0); }
        Mission k; mission_get(picked_job, cat->ntrack, cat->ncar, &k); if (mission_open(&save, picked_job)) { char b[24]; part(road(k.road), 0, t); part(car_(picked_car), 0, b); snprintf(s, sizeof s, "%s, %s, %d lap%s", t, b, k.laps, k.laps > 1 ? "s" : ""); ui_centre(F_EDGE, 320, 368, 26, 0xffffffff, s, 0); } ui_buttons("Back", "Select"); return; }
    if (mode == M_CAR) {
        const Entry *e = car_(picked_car); depth(1); ui_frame("Vehicle Select", P_CARBG); depth(0); layer(); flat_head(); quad(0, 384, 640, 480, 0, 0, 0, 0, 0, 0xff000000, 0); part(e, 0, t); ui_item(82, 116, t, 1, 1); part(e, 1, s); ui_text(F_HEAD, 360, 112, 32, 0xffffffff, s, 0); arrows(250);
        const uint32_t c = paints[picked_paint]; if (!ui_part(P_BUTTONS, 558, 98, 588, 122, 1, 1, 32, 25, 0xffffffff)) { flat_head(); tri(558, 122, 573, 98, 588, 122, 0xffffffff); } box(562, 124, 584, 142, c, c); if (!ui_part(P_BUTTONS, 558, 144, 588, 168, 1, 26, 32, 50, 0xffffffff)) { flat_head(); tri(558, 144, 573, 168, 588, 144, 0xffffffff); }
        if (shown_car != picked_car) ui_centre(F_EDGE, 320, 260, 24, 0xffc8d4e8, "Loading", 0); ui_buttons("Back", "Select"); return; }
    if (mode == M_TRACK) { preview("Choose Track"); const int from = picked_track > 4 ? picked_track - 4 : 0; for (int i = from; i < (int)cat->ntrack && i < from + 7; i++) { part(road(i), 0, t); ui_item(82, 112 + (i - from) * 36, t, i == picked_track, 1); } if (picked_track < NBEST && save.best[picked_track] > 0) { clock_(t, sizeof t, save.best[picked_track]); snprintf(s, sizeof s, "Best lap: %s", t); ui_text(F_EDGE, 82, 370, 24, 0xffffe070, s, 0); } ui_buttons("Back", "Select"); return; }
    if (mode == M_LOAD) { preview("Loading"); if (ui_part(P_BUTTONS, 200, 416, 442, 440, 0, 66, 128, 87, 0xffffffff)) ui_part(P_BUTTONS, 207, 420, 207 + 228 * progress, 436, 4, 53, 4 + 118 * progress, 66, 0xffffffff); else { box(200, 418, 442, 438, 0xff000000, 0xff000000); box(204, 422, 204 + 234 * progress, 434, 0xff40c8ff, 0xff2080d0); } return; }
    if (mode == M_OPTIONS || mode == M_SPECIAL) { options_draw(); return; }
    if (mode == M_GEAR) { static const char *const what[2] = { "Automatic", "Manual" }; ui_frame("Transmission", P_MENU); list(what, 2, row, 118, 44, ~0u); ui_buttons("Back", "Select"); return; }
    if (mode == M_VOICES) { ui_frame("Voices", P_MENU); if (!nvoices) ui_centre(F_EDGE, 320, 220, 26, 0xffffffff, "There are none on this disc", 0); for (int i = 0; i < nvoices; i++) { snprintf(s, sizeof s, "Voice %d", i + 1); ui_item(i < 6 ? 82 : 330, 112 + (i % 6) * 44, s, i == row, 1); } ui_buttons("Back", nvoices ? "Play" : NULL); return; }
    if (mode == M_RECORDS) { ui_frame("High Scores", P_WIN); dollars(t, sizeof t, save.money); snprintf(s, sizeof s, "Best score: %08d     Worst crash: %s", (int)save.score, t); ui_centre(F_EDGE, 320, 102, 24, 0xffffe070, s, 0); const int from = row; for (int i = from; i < (int)cat->ntrack && i < NBEST && i < from + 8; i++) { const float y = 136 + (i - from) * 32; part(road(i), 0, t); ui_text(F_EDGE, 92, y, 26, 0xffffffff, t, 0); if (save.best[i] > 0) clock_(t, sizeof t, save.best[i]); else strcpy(t, "-:--.---"); ui_right(F_EDGE, 550, y, 26, 0xffffffff, t, 0); } ui_buttons("Back", NULL); return; }
    const Car *c = &cars[0]; if (mode == M_RACE) hud();
    if (mode == M_PAUSE || mode == M_PAUSED) box(0, 0, 640, 480, 0xb0000000, 0xb0000000); if (mode == M_PAUSED) options_draw();
    if (mode == M_PAUSE) { static const char *const what[4] = { "Continue", "Options", "Restart Race", "Quit Race" }; ui_title("Game Paused"); list(what, 4, row, 150, 45, ~0u); ui_buttons(NULL, "Select"); }
    if (mode == M_RESULT) {
        const int over = g.state == S_OVER; if (over) ui_centre(F_BIG, 320, 120, 74, 0xffe82820, "Game Over!", .1f); else if (kind == R_JOB) ui_centre(F_HEAD, 320, 120, 44, won ? 0xff30e040 : 0xffe82820, won ? "Mission complete" : "Mission failed", 0); else { static const char *const at[4] = { "1st", "2nd", "3rd", "4th" }; ui_centre(F_HEAD, 320, 116, 60, 0xffffe020, kind == R_TIME ? "Finish" : at[(c->place - 1) & 3], 0); }
        clock_(t, sizeof t, over ? g.t : c->finish); snprintf(s, sizeof s, "Time: %s", t); ui_centre(F_EDGE, 320, 220, 30, 0xffffffff, s, 0); if (c->best > 0) { clock_(t, sizeof t, c->best); snprintf(s, sizeof s, "Best lap: %s", t); ui_centre(F_EDGE, 320, 254, 30, 0xffffffff, s, 0); } snprintf(s, sizeof s, "Score: %08d", (int)g.score); ui_centre(F_EDGE, 320, 288, 30, 0xffffffff, s, 0); ui_buttons(NULL, "Continue"); }
}
static void drop_cars(int from) { for (int i = from; i < 4; i++) { free(carfile[i]); carfile[i] = 0; } for (int i = 0; i < NTRAFFIC; i++) { free(otherfile[i]); otherfile[i] = 0; } }
static void drop(void) { render_drop(); free(trackfile); trackfile = 0; drop_cars(0); shown_car = -1; memset(cars, 0, sizeof cars); fx_clear(); }
int songs(void) { return cat->nsong; }
void song(int n) { char s[9] = { 0 }; if (n < 0 || n >= (int)cat->nsong) return; memcpy(s, cat->e[cat->ntrack + cat->ncar + n].file, 8); sound_music(s); }
static void leave(void) { drop(); sound_engine(NULL); song(0); }
static int read_car(const Entry *e, uint8_t **file, size_t *size, CarNum *n) { if (!(*file = load(e->file, size)) || *size < sizeof(CarHead)) return -1; const CarHead *h = (const void *)*file; if (h->numbers > *size || *size - h->numbers < sizeof *n || h->numbers & 3) return -1; memcpy(n, *file + h->numbers, sizeof *n); const float *f = (const float *)n; for (size_t i = 0; i < sizeof *n / 4; i++) if (!(fabsf(f[i]) < 1e6f)) return -1; return n->half > .3f && n->half < 3 && n->high > .3f && n->high < 6 && n->nose > .5f && n->nose < 12 && n->tail < -.5f && n->tail > -12 && n->mass > 1 && n->boost_top > 20 && n->final > 0 ? 0 : -1; }
static int show_car(void) { void (*h)(float) = hook; hook = NULL; render_drop(); drop_cars(0); shown_car = -1; const int bad = read_car(car_(picked_car), &carfile[0], &carsize[0], &nums[0]) || render_car(0, carfile[0], carsize[0]); hook = h; if (!bad) shown_car = picked_car; else snprintf(why, sizeof why, "Car could not be read"); return bad; }
static float part_from, part_size; static void draw_load(float f) { progress = part_from + part_size * f; render_show(shown_car >= 0 ? 0 : -1, paints[picked_paint], .75f, -1.45f, fmaxf(7.2f, 1.75f * (nums[0].nose - nums[0].tail))); render_frame(overlay, W_SHOW, 0); }
static void step(float from, float to) { part_from = from; part_size = to - from; draw_load(0); }
void settings_use(void) { sound_levels(save.music, save.effects); sound_mono(save.set & SET_MONO); wide_screen = !!(save.set & SET_WIDE); }
int card_store(void) { if (!maple_enum_type(0, MAPLE_FUNC_MEMCARD)) return 1; dirty = 1; autosave(); return 0; }
int card_fetch(void) { if (saving || vmu_load()) return 1; save_fit(&save, cat->ntrack, cat->ncar); settings_use(); dirty = 0; return 0; }
static void rumble(int hard) { maple_device_t *d = save.set & SET_STILL ? NULL : maple_enum_type(0, MAPLE_FUNC_PURUPURU); if (d) { const purupuru_effect_t e = { .raw = hard ? 0x021a7010 : 0x021a3010 }; purupuru_rumble(d, &e); } }      /* a short thud of the jump pack, if there is one */
static int begin(void) {
    static int turn; turn++; view_kind = save.view; mode = M_LOAD; progress = 0; sound_music(NULL); why[0] = 0; if (shown_car != picked_car && show_car()) return -1; for (int i = 0; i < 2; i++) step(0, 0); hook = draw_load; int bad = -1; size_t n; static const CarNum *of[NCAR]; const char *reg = number(road(picked_track), 1) > 3 ? "UB" : number(road(picked_track), 1) > 0 ? "EB" : "EUB";
    do {
        snprintf(why, sizeof why, "Track could not be read"); step(0, .6f); if (!(trackfile = load(road(picked_track)->file, &n)) || track_use(trackfile, n) || render_track(trackfile)) break;
        snprintf(why, sizeof why, "Car could not be read"); nmodel = kind == R_TIME ? 1 : cat->ncar < 4 ? cat->ncar : 4; int i; for (i = 1; i < nmodel; i++) { step(.6f + .08f * i, .68f + .08f * i); if (read_car(car_((picked_car + i) % cat->ncar), &carfile[i], &carsize[i], &nums[i]) || render_car(i, carfile[i], carsize[i])) break; } if (i < nmodel) break;
        nother = 0; const Entry *o = &cat->e[cat->ntrack + cat->ncar + cat->nsong]; for (i = 0; i < (int)cat->nother && nother < NTRAFFIC; i++) { const Entry *e = &o[(i + turn * 5) % cat->nother]; if (!strchr(reg, e->name[0])) continue; step(.92f + .013f * nother, .93f + .013f * nother); if (read_car(e, &otherfile[nother], &othersize[nother], &others[nother]) || render_car(4 + nother, otherfile[nother], othersize[nother])) { printf("BD %.8s: left out\n", e->file); continue; } nother++; }
        for (i = 0; i < NCAR; i++) { if (i < NRACER) { const int m = i % nmodel; of[i] = &nums[m]; car_model(i, m, i ? paints[(picked_paint + i * 3) % NPAINT] : paints[picked_paint]); } else { const int k = i - NRACER; if (nother) { of[i] = &others[k % nother]; car_model(i, 4 + k % nother, dull[(k * 3 + turn) & 7]); } else { of[i] = &nums[k % nmodel]; car_model(i, k % nmodel, dull[(k * 3 + turn) & 7]); } } }
        char e[13]; snprintf(e, sizeof e, "E%.7s", car_(picked_car)->file + 1); sound_engine(e); step(1, 1); if (cat->nsong) song(cat->nsong > 1 ? 1 + (turn + picked_track) % (cat->nsong - 1) : 0);
        race_start(of, kind == R_TIME ? 1 : NRACER, NCIVIL, kind == R_JOB ? job.laps : kind == R_TIME ? 5 : 3, kind == R_RACE); fx_clear(); tally = (Tally){ 0 }; won = 0; if (kind == R_JOB) mission_par(&job, &job); why[0] = 0; mode = M_RACE; note_t = flash = 0; bad = 0;
    } while (0);
    hook = NULL; return bad;
}
static void say(const char *s, int big) { snprintf(note, sizeof note, "%s", s); note_t = big ? 1.5f : 1; note_kind = big; }
static void fail(void) { printf("BD no disc\n"); bfont_draw_str(vram_s + 640 * 200 + 160, 640, 1, "Disc cannot be read"); for (;;) thd_sleep(100); }
static void next_logo(void) { since = 0; while (++logo < 5 && !ui_has(logos[logo])) ; if (logo >= 5) { mode = M_TITLE; song(0); } }
int main(void) {
    int tv = vid_check_cable(); vid_set_mode(tv == CT_VGA ? DM_640x480_VGA : flashrom_get_region() == FLASHROM_REGION_EUROPE ? DM_640x480_PAL_IL : DM_640x480_NTSC_IL, PM_RGB565); size_t n;
    printf("BD reads " TRACK_MAGIC " " CAR_MAGIC " " CATALOG_MAGIC "\n");      /* the tests of the image creator look for these in the program */ const int bad = render_init(); printf("BD video %d, %u KB free\n", bad, bad ? 0 : (unsigned)(pvr_mem_available() >> 10)); if (bad || !(cat = load("CATALOG.BIN", &n))) fail();
    if (n < 20 || memcmp(cat->magic, CATALOG_MAGIC, 4) || !cat->ntrack || !cat->ncar || cat->ntrack > 99 || cat->ncar > 99 || cat->nsong > 99 || cat->nother > 99 || 20 + (cat->ntrack + cat->ncar + cat->nsong + cat->nother) * sizeof(Entry) > n) fail();
    void *f = load("FRONT.BIN", &n); printf("BD pictures %d, %u KB free\n", f ? ui_load(f, n) : -2, (unsigned)(pvr_mem_available() >> 10)); free(f); logo = -1; next_logo();
    vmu_load(); save_fit(&save, cat->ntrack, cat->ncar); printf("BD card\n"); sound_init(load); settings_use(); printf("BD sounds, %u KB of sound memory left\n", (unsigned)snd_mem_available() >> 10); printf("BD start: %d tracks, %d cars, %d songs, %d others\n", (int)cat->ntrack, (int)cat->ncar, (int)cat->nsong, (int)cat->nother); uint64_t last = timer_us_gettime64(); float owed = 0; int shown = 0;
    if (mode == M_TITLE) song(0);
#ifdef BD_TOUR
    picked_track = (BD_TOUR - 1) % cat->ntrack; picked_car = 2 % cat->ncar; cars[0].boost = 0; if (begin()) printf("BD failed: %s\n", why); else printf("BD road %s, %u KB of memory left, %u KB of video memory\n", track ? "loaded" : "?", room(), (unsigned)(pvr_mem_available() >> 10)); last = timer_us_gettime64();
#ifdef BD_NODE                                            /* SHOTS=-DBD_NODE=n: starts at that place of the road */
    { Car *c = &cars[0]; const NodeRec *a = &node[BD_NODE % nnode]; const float m = a->left + (a->right - a->left) * .65f; c->node = BD_NODE % nnode; c->x = a->p[0] + a->d[1] * m; c->z = a->p[2] - a->d[0] * m; c->y = a->p[1]; c->yaw = atan2f(a->d[0], a->d[1]); c->last[0] = c->x; c->last[1] = c->z; c->last[2] = c->yaw; }
#endif
#endif
#ifdef BD_LOAD                                            /* SHOTS=-DBD_LOAD: loads every mission and every road once */
    for (int i = 0; i < NMISSION + (int)cat->ntrack; i++) {
        if (i < NMISSION) { kind = R_JOB; mission_get(i, cat->ntrack, cat->ncar, &job); picked_track = job.road; picked_car = job.car; } else { kind = i & 1 ? R_RACE : R_TIME; picked_track = i - NMISSION; picked_car = i % cat->ncar; }
        const int no = begin(); for (int k = 0; !no && k < 90; k++) { race_tick(NULL); fx_tick(); render_frame(overlay, W_ROAD, TICK); }
        printf("BD load %s %d: road %d, car %d, %s, video %u KB\n", i < NMISSION ? "mission" : "road", i < NMISSION ? i : i - NMISSION, picked_track, picked_car, no ? why : "sound", (unsigned)(pvr_mem_available() >> 10)); leave();
    } printf("BD load: done\n"); mode = M_TITLE; last = timer_us_gettime64();
#endif
    for (;;) {
        maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *s = dev ? (cont_state_t *)maple_dev_status(dev) : 0; uint32_t b = s ? s->buttons : 0; if (s) { if (s->joyy < -64) b |= CONT_DPAD_UP << 16; if (s->joyy > 64) b |= CONT_DPAD_DOWN << 16; if (s->joyx < -64) b |= CONT_DPAD_LEFT << 16; if (s->joyx > 64) b |= CONT_DPAD_RIGHT << 16; } uint32_t hit = b & ~old; old = b; hit |= hit >> 16;
        uint64_t now = timer_us_gettime64(); float dt = fminf((now - last) * 1e-6f, .1f); last = now; since += dt; moved += dt; { static int before = -1; opened += fminf(dt, .05f); const int at = mode == M_OPTIONS || mode == M_SPECIAL || mode == M_PAUSED ? mode + 100 * (1 + options_page()) : mode; if (at != before) { before = at; opened = 0; } } turn_ = wrap(turn_ + dt * .9f);
#ifdef BD_FLOW
        static int shot, was = -1, rounds, path = BD_FLOW - 1; if (mode != was) { was = mode; shot = 0; printf("BD flow: mode %d, mission %d, road %d, car %d, %u KB, video %u KB, sound %u KB, done %x\n", mode, picked_job, picked_track, picked_car, room(), (unsigned)(pvr_mem_available() >> 10), (unsigned)(snd_mem_available() >> 10), (unsigned)save.done); }
        hit = 0; if (++shot % 40 == 0) {
            if (mode == M_INTRO || mode == M_TITLE || mode == M_RESULT) hit = CONT_A; else if (mode == M_MAIN) { row = path++ % 6; hit = CONT_A; } else if (mode == M_MISSION) { if (rounds++ % 3 == 2) hit = CONT_B; else { picked_job = (rounds * 7) % NMISSION; save.done |= (1u << NMISSION) - 1; hit = CONT_A; } }
            else if (mode == M_CAR) hit = shot >= 240 ? CONT_A : shot % 80 ? CONT_DPAD_RIGHT : CONT_DPAD_UP; else if (mode == M_GEAR) hit = shot >= 80 ? CONT_A : CONT_DPAD_DOWN; else if (mode == M_TRACK) hit = shot >= 160 ? CONT_A : CONT_DPAD_RIGHT; else if (mode == M_OPTIONS || mode == M_SPECIAL || mode == M_PAUSED) { static int k; static const uint32_t keys[8] = { CONT_A, CONT_DPAD_RIGHT, CONT_DPAD_DOWN, CONT_DPAD_LEFT, CONT_DPAD_DOWN, CONT_DPAD_LEFT, CONT_B, CONT_DPAD_DOWN }; hit = shot >= (mode == M_PAUSED ? 800 : 1500) ? CONT_B : keys[k++ % 8]; printf("BD flow: page %d, key %x, music %d, effects %d, set %d, view %d\n", options_page(), (unsigned)hit, save.music, save.effects, save.set, save.view); }
            else if (mode == M_VOICES) hit = shot >= 200 ? CONT_B : shot % 80 ? CONT_A : CONT_DPAD_DOWN; else if (mode == M_RECORDS) hit = shot >= 120 ? CONT_B : CONT_DPAD_DOWN;
            else if (mode == M_RACE && (shot == 80 || shot == 160)) hit = CONT_START, was = mode; else if (mode == M_PAUSE) { static int stops; if (++stops & 1) hit = CONT_START; else { row = stops % 8 == 4 ? 2 : stops % 8 == 0 ? 3 : 1; hit = CONT_A; printf("BD flow: pause, row %d, at node %d\n", row, cars[0].node); } } }
#endif
        Input in = { 0 }; (void)in; const int move = !!(hit & CONT_DPAD_DOWN) - !!(hit & CONT_DPAD_UP), side = !!(hit & CONT_DPAD_RIGHT) - !!(hit & CONT_DPAD_LEFT);
        if (s) { float x = s->joyx / 100.0f; in.steer = fabsf(x) < .12f ? 0 : clampf(x, -1, 1); if (b & CONT_DPAD_LEFT) in.steer = -1; if (b & CONT_DPAD_RIGHT) in.steer = 1; in.gas = s->rtrig / 255.0f; in.brake = s->ltrig / 255.0f; in.boost = !!(b & CONT_A); int horn = b & CONT_B; if (save.set & SET_PADB) { horn = s->ltrig > 60; in.boost = s->rtrig > 60; in.gas = !!(b & CONT_A); in.brake = !!(b & CONT_B); }
            in.skip = !!(b & (save.set & SET_PADB ? CONT_START : CONT_A | CONT_START)); in.manual = !!(save.set & SET_MANUAL); in.shift = !!(hit & CONT_Y) - !!(hit & CONT_X); look_back = mode == M_RACE && b & CONT_DPAD_DOWN; static int tooted; if (horn && !tooted && mode == M_RACE && cars[0].crash <= 0) sound_play(SND_HORN, 200); tooted = horn; }
        if (mode < M_LOAD && hit & CONT_START) hit |= CONT_A;
        const int was_mode = mode; int go = 0;
        if (mode == M_INTRO) { if (since > 3.8f || (hit & CONT_A && since > .3f)) next_logo(); }
        else if (mode == M_TITLE) { if (hit & CONT_A) { mode = M_MAIN; row = 0; why[0] = 0; } }
        else if (mode == M_MAIN) { row = (row + move + 6) % 6; if (hit & CONT_A) { const int k = row; if (k < 3) { kind = k == 0 ? R_JOB : k == 1 ? R_RACE : R_TIME; mode = M_CAR; moved = 1; } else { mode = k == 3 ? M_SPECIAL : k == 4 ? M_OPTIONS : M_RECORDS; row = 0; options_open(k == 3 ? O_SPECIAL : O_OPTIONS); } } else if (hit & CONT_B) mode = M_TITLE; }
        else if (mode == M_MISSION) { picked_job = (picked_job + move + NMISSION) % NMISSION; if (hit & CONT_B) { mode = M_GEAR; row = !!(save.set & SET_MANUAL); } else if (hit & CONT_A && mission_open(&save, picked_job)) { mission_get(picked_job, cat->ntrack, cat->ncar, &job); picked_track = job.road; go = 1; } }
        else if (mode == M_CAR) { if (side) { picked_car = (picked_car + side + cat->ncar) % cat->ncar; moved = 0; } picked_paint = (picked_paint + move + NPAINT) % NPAINT; if (shown_car != picked_car && moved > .3f) { if (show_car()) mode = M_TITLE; last = timer_us_gettime64(); } else if (hit & CONT_B) { mode = M_MAIN; row = kind == R_JOB ? 0 : kind == R_TIME ? 2 : 1; } else if (hit & CONT_A && shown_car == picked_car) { mode = M_GEAR; row = !!(save.set & SET_MANUAL); } }
        else if (mode == M_GEAR) { row = (row + move + 2) % 2; if (hit & CONT_B) { mode = M_CAR; moved = 1; } else if (hit & CONT_A) { if (row != !!(save.set & SET_MANUAL)) { save.set ^= SET_MANUAL; dirty = 1; } mode = kind == R_JOB ? M_MISSION : M_TRACK; } }
        else if (mode == M_TRACK) { picked_track = (picked_track + side + move + cat->ntrack) % cat->ntrack; if (hit & CONT_B) { mode = M_GEAR; row = !!(save.set & SET_MANUAL); } else if (hit & CONT_A) go = 1; }
        else if (mode == M_OPTIONS || mode == M_SPECIAL || mode == M_PAUSED) { const int what = options_step(move, side, hit & CONT_A, hit & CONT_B); if (what == O_VOICES) { nvoices = voices_open(); mode = M_VOICES; row = 0; } else if (what == O_BACK) { if (mode == M_PAUSED) { mode = M_PAUSE; row = 1; } else { row = mode == M_OPTIONS ? 4 : 3; mode = M_MAIN; autosave(); } } }
        else if (mode == M_VOICES) { if (nvoices) { row = (row + move + (side ? 6 * side : 0) + nvoices * 6) % nvoices; if (hit & CONT_A) voices_play(row); } if (hit & CONT_B) { voices_close(); mode = M_SPECIAL; } }
        else if (mode == M_RECORDS) { const int most = (int)cat->ntrack > 8 ? cat->ntrack - 8 : 0; row = clampf(row + move, 0, most); if (hit & CONT_B) { mode = M_MAIN; row = 5; } }
        else if (mode == M_PAUSE) { row = (row + move + 4) % 4; if (hit & CONT_B || (hit & CONT_A && row == 0)) mode = M_RACE; else if (hit & CONT_START) mode = M_RACE; else if (hit & CONT_A) { if (row == 1) { mode = M_PAUSED; options_open(O_PAUSE); } else if (row == 2) { static const CarNum *of[NCAR]; for (int i = 0; i < NCAR; i++) of[i] = i < NRACER ? &nums[i % nmodel] : nother ? &others[(i - NRACER) % nother] : &nums[(i - NRACER) % nmodel]; race_start(of, kind == R_TIME ? 1 : NRACER, NCIVIL, g.laps, g.timed); fx_clear(); tally = (Tally){ 0 }; note_t = 0; mode = M_RACE; } else { leave(); mode = kind == R_JOB ? M_MISSION : M_MAIN; row = kind == R_TIME ? 2 : 1; } } }
        else if (mode == M_RACE || mode == M_RESULT) {
            if (hit & CONT_DPAD_UP && b & CONT_DPAD_UP || (hit & CONT_Y && !(save.set & SET_MANUAL))) view_kind = (view_kind + 1) % NVIEW; note_t -= dt; owed += dt; flash = fmaxf(0, flash - dt * 2.5f);
            const uint64_t sim0 = timer_us_gettime64(); uint32_t all = 0;
#ifdef BD_FLOW
            owed *= 8;
#elif defined BD_FAST
            owed *= BD_FAST;
#endif
            for (; owed >= TICK; owed -= TICK) {
                race_tick(PLAYER); in.shift = 0; replay_note(); { const int again = replay_begin(); if (again && replay_event()) { fx_crash(); sound_crash(); } fx_tick(); if (again) replay_end(); } const uint32_t e = g.events; all |= e; tally.close += !!(e & E_NEAR); tally.wrecks += !!(e & E_CRASH); if (g.money > (int)save.money) { save.money = g.money; dirty = 1; }
                if (e & E_GO) say("GO!", 1); if (e & E_CHECK) say(cars[0].lap > g.laps ? "Finish" : "Checkpoint", 1); if (e & E_LAP && cars[0].lap == g.laps) say("Final Lap", 1); if (e & E_NEAR) say("Near Miss", 0); if (e & E_BACK) flash = 1;
                if (e & (E_FINISH | E_OVER)) { mode = M_RESULT; since = 0; if (picked_track < NBEST && cars[0].best > 0 && (save.best[picked_track] <= 0 || cars[0].best < save.best[picked_track])) { save.best[picked_track] = cars[0].best; dirty = 1; } if (g.score > save.score) { save.score = g.score; dirty = 1; } if (kind == R_JOB && (won = mission_won(&job, &tally)) && !(save.done >> picked_job & 1)) { save.done |= 1u << picked_job; dirty = 1; } }
            } sim_us = timer_us_gettime64() - sim0; g.events = all; { static float still; still -= dt; if (all & E_CRASH) rumble(1), still = .6f; else if (all & (E_HIT | E_BUMP) && still <= 0) rumble(0), still = .25f; } if (mode == M_RESULT) autosave();
            if (mode == M_RACE && hit & CONT_START && cars[0].crash <= 0) { mode = M_PAUSE; row = 0; } else if (mode == M_RESULT && hit & (CONT_A | CONT_START) && since > 1.2f) { leave(); mode = kind == R_JOB ? M_MISSION : M_MAIN; row = kind == R_TIME ? 2 : 1; }
        }
        if (go) { sound_play(SND_PICK, 200); if (begin()) { printf("BD failed: %s\n", why); leave(); mode = M_TITLE; } last = timer_us_gettime64(); owed = 0; }
        else if (was_mode < M_LOAD || was_mode == M_PAUSE || was_mode == M_PAUSED) { if (move || side) sound_play(SND_MOVE, 190); if (hit & CONT_A) sound_play(SND_PICK, 200); else if (hit & CONT_B && was_mode > M_TITLE) sound_play(SND_BACK, 190); }
        sound_frame(mode == M_RACE || mode == M_RESULT); if (mode < M_LOAD) g.events = 0;
        const int world = mode >= M_RACE && trackfile ? W_ROAD : mode == M_CAR && shown_car == picked_car ? W_SHOW : W_NONE; if (world == W_SHOW) render_show(0, paints[picked_paint], turn_, 0, fmaxf(5.2f, 1.3f * (nums[0].nose - nums[0].tail)));
        render_frame(overlay, world, dt); const int draw_us = timer_us_gettime64() - render_began; if (world == W_ROAD && ++shown % 300 == 0) printf("BD %d triangles, %d us a picture, node %d, lap %d, %d km/h, rules %d us, drawing %d us (land %d, cars %d, holes %d, letters %d, waited %d; %d corners)\n", stat_tris, (int)(dt * 1e6f), cars[0].node, cars[0].lap, (int)(cars[0].vf * 3.6f), sim_us, draw_us, stat_us[0], stat_us[1], stat_us[2], stat_us[3], stat_us[4], stat_verts); (void)draw_us;
#if defined BD_TOUR || defined BD_FLOW
#ifndef BD_FIRST
#define BD_FIRST 0
#endif
#ifndef BD_EVERY
#ifdef BD_FLOW
#define BD_EVERY 30
#else
#define BD_EVERY 60
#endif
#endif
        static int pictures; if (mode >= M_MAIN && ++pictures % BD_EVERY == 0 && pictures >= BD_FIRST) { shoot(pictures); last = timer_us_gettime64(); }
        static int worst, slow; if (world == W_ROAD) { const int us = dt * 1e6f; if (us > worst) worst = us; slow += us > 20000; } if (world == W_ROAD && shown % 300 == 0) { printf("BD %d corners sent, view %d m, worst picture %d us, %d of 300 slow\n", stat_sent, render_reach(), worst, slow); worst = slow = 0; }
#endif
    }
}
