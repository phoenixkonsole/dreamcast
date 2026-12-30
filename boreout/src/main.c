/* Boreout DC: menus, loading, controller. An arcade racer of its own; tracks and cars of a disc the player has can join in. GPL v3 */
#include <kos.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#include <stdlib.h>
#include <string.h>
#include "render.h"
#include "sound.h"
#include "mission.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
#ifdef BD_TOUR                                           /* make TOUR=n: road n by itself, for tests in an emulator */
#define PLAYER NULL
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
typedef struct { char magic[4]; uint32_t ntrack, ncar, nsong; Entry e[]; } Catalog;
enum { M_TITLE, M_MAIN, M_MISSION, M_TRACK, M_CAR, M_LOAD, M_RACE, M_PAUSE, M_RESULT };
static Catalog *cat; static int mode, picked_track, picked_car, row; static uint8_t *trackfile, *carfile[4]; static size_t carsize[4]; static CarNum nums[4]; static int nmodel; static char note[64], why[64]; static float note_t;
static int sim_us; static uint32_t old; static const uint32_t paints[6] = { 0xffe8592b, 0xff3d7fd0, 0xffe0c040, 0xff58a868, 0xffd8dce0, 0xff8a5cc0 };

static Save save; static Mission job; static Tally tally; static int in_job, picked_job, picked_main, won; static volatile int saving; static int dirty;
#define SAVEFILE "BOREOUT_DC"
static void vmu_load(void) {
    maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD); void *b = NULL; int n = 0; vmu_pkg_t p; if (!vmu || vmufs_read(vmu, SAVEFILE, &b, &n) < 0 || !b) return;
    if (vmu_pkg_parse(b, n, &p) == 0 && p.data_len >= (int)sizeof save) memcpy(&save, p.data, sizeof save); free(b);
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

static void *load_once(const char *file, size_t *size) {
    char path[32]; snprintf(path, sizeof path, "/cd/%.12s", file); file_t f = fs_open(path, O_RDONLY); if (f == FILEHND_INVALID) return 0; size_t n = fs_total(f), got = 0; uint8_t *b = n && n < 12u << 20 ? memalign(32, (n + 31) & ~31u) : 0;
    while (b && got < n) { ssize_t r = fs_read(f, b + got, n - got < 65536 ? n - got : 65536); if (r <= 0) { free(b); b = 0; break; } got += r; } fs_close(f); if (size) *size = n; return b;
}
static void *load(const char *file, size_t *size) { void *b = NULL; for (int i = 0; i < 4 && !(b = load_once(file, size)); i++) { printf("BD %s: read again\n", file); thd_sleep(150); } return b; }      /* a burned disc may need another try */
static void centre(float y, float size, uint32_t c, const char *s) { text(320 - text_width(size, s) / 2, y, size, c, s); }
static void clock_(char *b, size_t n, float t) { int c = (int)(t * 100); snprintf(b, n, "%d:%02d.%02d", c / 6000, c / 100 % 60, c % 100); }
static void list(const char *title, const Entry *e, int n, int at) {
    box(0, 0, 640, 480, 0xff16324a, 0xff0a141e); box(0, 70, 640, 74, 0xffe8592b, 0xffe8592b); text(48, 30, 32, 0xffffffff, title); int from = at > 5 ? at - 5 : 0;
    for (int i = from; i < n && i < from + 10; i++) { float y = 96 + (i - from) * 32; if (i == at) box(40, y - 2, 600, y + 28, 0xffe8592b, 0xffb03c18); char s[25] = { 0 }; memcpy(s, e[i].name, 24); text(56, y, 24, i == at ? 0xffffffff : 0xffa8bccc, s); } text(48, 436, 20, 0xffa8bccc, "A choose   B back");
}
static void overlay(void) {
    char s[64], t[24]; const Car *c = &cars[0];
    if (mode == M_TITLE) { box(0, 0, 640, 480, 0xff16324a, 0xff0a141e); box(60, 214, 580, 220, 0xffe8592b, 0xffe8592b); centre(140, 64, 0xffffffff, "BOREOUT DC"); centre(236, 24, 0xffa8bccc, "Traffic is only boring if you brake"); centre(360, 28, 0xffffffff, "PRESS START"); if (why[0]) centre(420, 20, 0xffff8060, why); return; }
    if (mode == M_MAIN) { static const char *const what[3] = { "Missions", "Single race", "Back" }; box(0, 0, 640, 480, 0xff16324a, 0xff0a141e); box(0, 70, 640, 74, 0xffe8592b, 0xffe8592b); text(48, 30, 32, 0xffffffff, "BOREOUT DC"); for (int i = 0; i < 3; i++) { if (i == picked_main) box(40, 158 + i * 48, 600, 194 + i * 48, 0xffe8592b, 0xffb03c18); text(56, 162 + i * 48, 28, i == picked_main ? 0xffffffff : 0xffa8bccc, what[i]); } int n = 0; for (int i = 0; i < NMISSION; i++) n += save.done >> i & 1; snprintf(s, sizeof s, "%d of %d missions done", n, NMISSION); text(48, 436, 20, 0xffa8bccc, s); return; }
    if (mode == M_MISSION) {
        box(0, 0, 640, 480, 0xff16324a, 0xff0a141e); box(0, 70, 640, 74, 0xffe8592b, 0xffe8592b); text(48, 30, 32, 0xffffffff, "MISSIONS"); const int from = picked_job > 5 ? picked_job - 5 : 0;
        for (int i = from; i < NMISSION && i < from + 9; i++) { Mission k; mission_get(i, cat->ntrack, cat->ncar, &k); const float y = 92 + (i - from) * 32; const int open = mission_open(&save, i); if (i == picked_job) box(40, y - 2, 600, y + 28, 0xffe8592b, 0xffb03c18); snprintf(s, sizeof s, "%2d  %s", i + 1, open ? k.text : "locked"); text(56, y, 24, i == picked_job ? 0xffffffff : open ? 0xffa8bccc : 0xff607080, s); if (save.done >> i & 1) text(540, y, 24, 0xff80e080, "OK"); }
        Mission k; mission_get(picked_job, cat->ntrack, cat->ncar, &k); if (mission_open(&save, picked_job)) { snprintf(s, sizeof s, "%.23s, %.23s, %d lap%s", cat->e[k.road].name, cat->e[cat->ntrack + k.car].name, k.laps, k.laps > 1 ? "s" : ""); text(48, 392, 22, 0xffffffff, s); } text(48, 436, 20, 0xffa8bccc, "A choose   B back"); return;
    }
    if (mode == M_TRACK) { list("ROAD", cat->e, cat->ntrack, picked_track); if (picked_track < NBEST && save.best[picked_track] > 0) { clock_(t, sizeof t, save.best[picked_track]); snprintf(s, sizeof s, "Best lap %s", t); text(608 - text_width(20, s), 436, 20, 0xffffffff, s); } return; }
    if (mode == M_CAR) { list("CAR", cat->e + cat->ntrack, cat->ncar, picked_car); return; }
    if (mode == M_LOAD) { box(0, 0, 640, 480, 0xff16324a, 0xff0a141e); centre(220, 32, 0xffffffff, "LOADING"); if (in_job) centre(280, 24, 0xffffe070, job.text); return; }
    snprintf(s, sizeof s, "%d", (int)(fabsf(c->vf) * 3.6f)); text(604 - text_width(48, s), 404, 48, 0xffffffff, s); text(556, 448, 16, 0xffd0dce4, "km/h"); snprintf(s, sizeof s, "POS %d/%d", c->place, NRACER); text(32, 28, 28, 0xffffffff, s);
    int lap = c->lap < 1 ? 1 : c->lap > g.laps ? g.laps : c->lap; snprintf(s, sizeof s, "LAP %d/%d", lap, g.laps); text(32, 58, 24, 0xffffffff, s); clock_(t, sizeof t, g.t); text(608 - text_width(28, t), 28, 28, 0xffffffff, t);
    box(32, 436, 236, 454, 0xa0101820, 0xa0101820); box(34, 438, 34 + 200 * c->boost, 452, c->burning ? 0xffffffff : 0xff50d0ff, 0xff2070c0); text(32, 412, 18, 0xffffffff, "BOOST");
    if (g.state == S_GRID) { snprintf(s, sizeof s, "%d", (int)g.count + 1); centre(150, 88, 0xffffffff, s); } else if (note_t > 0) centre(120, 36, 0xffffe070, note);
    if (in_job && mode != M_RESULT) { if (job.goal == G_CLOSE) snprintf(s, sizeof s, "Close passes %d/%d", tally.close, (int)job.want); else if (job.goal == G_CLEAN) snprintf(s, sizeof s, "Wrecks %d/%d", tally.wrecks, (int)job.want); else if (job.goal == G_TIME) { clock_(t, sizeof t, job.want); snprintf(s, sizeof s, "Lap below %s", t); } else snprintf(s, sizeof s, "%s", job.text); text(608 - text_width(20, s), 60, 20, 0xffffe070, s); }
    if (mode == M_PAUSE) { box(170, 170, 470, 310, 0xe016324a, 0xe00a141e); centre(186, 32, 0xffffffff, "PAUSE"); centre(232, 24, row ? 0xffa8bccc : 0xffffffff, row ? "Continue" : "> Continue <"); centre(266, 24, row ? 0xffffffff : 0xffa8bccc, row ? "> Give up <" : "Give up"); }
    if (mode == M_RESULT) { box(120, 150, 520, 330, 0xe016324a, 0xe00a141e); snprintf(s, sizeof s, "PLACE %d", c->place); centre(166, 44, 0xffffffff, s); clock_(t, sizeof t, c->finish); snprintf(s, sizeof s, "Time %s", t); centre(222, 26, 0xffffffff, s); clock_(t, sizeof t, c->best); snprintf(s, sizeof s, "Best lap %s", t); centre(254, 26, 0xffffffff, s); centre(296, 20, 0xffa8bccc, "Press A"); if (in_job) { box(120, 100, 520, 144, won ? 0xe0208040 : 0xe0902020, won ? 0xe0104020 : 0xe0401010); centre(106, 32, 0xffffffff, won ? "MISSION DONE" : "MISSION FAILED"); } }
}
static void drop(void) { render_drop(); free(trackfile); trackfile = 0; for (int i = 0; i < 4; i++) { free(carfile[i]); carfile[i] = 0; } memset(cars, 0, sizeof cars); }
static void song(int n) { char s[9] = { 0 }; if (n < 0 || n >= (int)cat->nsong) return; memcpy(s, cat->e[cat->ntrack + cat->ncar + n].file, 8); sound_music(s); }
static void leave(void) { drop(); sound_engine(NULL); song(0); }
static int begin(void) {
    static int turn; mode = M_LOAD; sound_music(NULL); for (int i = 0; i < 3; i++) render_frame(overlay, 0, 0); drop(); size_t n; snprintf(why, sizeof why, "Track could not be read"); if (!(trackfile = load(cat->e[picked_track].file, &n)) || track_use(trackfile, n) || render_track(trackfile)) return -1;
    static const CarNum *of[NCAR]; nmodel = cat->ncar < 4 ? cat->ncar : 4; snprintf(why, sizeof why, "Car could not be read");
    for (int i = 0; i < nmodel; i++) { const Entry *e = &cat->e[cat->ntrack + (picked_car + i) % cat->ncar]; if (!(carfile[i] = load(e->file, &carsize[i])) || carsize[i] < sizeof(CarHead)) return -1; const CarHead *h = (const void *)carfile[i]; if (h->numbers + sizeof(CarNum) > carsize[i]) return -1; memcpy(&nums[i], carfile[i] + h->numbers, sizeof(CarNum)); }
    for (int i = 0; i < 6; i++) { int m = i % nmodel; if (render_car(i, carfile[m], carsize[m], paints[i])) return -1; }
    for (int i = 0; i < NCAR; i++) { int m = i < NRACER ? i : 4 + (i & 1); of[i] = &nums[m % nmodel]; car_model(i, m); } race_start(of, NRACER, NCIVIL, in_job ? job.laps : 3); tally = (Tally){ 0 }; won = 0; if (in_job) mission_par(&job, &job); char e[13]; snprintf(e, sizeof e, "E%.7s", cat->e[cat->ntrack + picked_car].file + 1); sound_engine(e); if (cat->nsong) song(cat->nsong > 1 ? 1 + (turn++ + picked_track) % (cat->nsong - 1) : 0); why[0] = 0; mode = M_RACE; note_t = 0; return 0;
}
static void say(const char *s) { snprintf(note, sizeof note, "%s", s); note_t = 1.6f; }
int main(void) {
    int tv = vid_check_cable(); vid_set_mode(tv == CT_VGA ? DM_640x480_VGA : flashrom_get_region() == FLASHROM_REGION_EUROPE ? DM_640x480_PAL_IL : DM_640x480_NTSC_IL, PM_RGB565); size_t n;
    printf("BD start of the video chip\n"); const int bad = render_init(); printf("BD video %d, %u KB free\n", bad, bad ? 0 : (unsigned)(pvr_mem_available() >> 10)); if (bad || !(cat = load("CATALOG.BIN", &n))) { bfont_draw_str(vram_s + 640 * 200 + 160, 640, 1, "Disc cannot be read"); for (;;) thd_sleep(100); }
    if (n < 16 || memcmp(cat->magic, "BDK1", 4) || !cat->ntrack || !cat->ncar || cat->ntrack > 99 || cat->ncar > 99 || cat->nsong > 99 || 16 + (cat->ntrack + cat->ncar + cat->nsong) * sizeof(Entry) > n) { bfont_draw_str(vram_s + 640 * 200 + 160, 640, 1, "Disc cannot be read"); for (;;) thd_sleep(100); }
    printf("BD catalog\n"); vmu_load(); save_fit(&save, cat->ntrack, cat->ncar); printf("BD card\n"); sound_init(load); printf("BD sounds\n"); song(0); printf("BD start: %d tracks, %d cars, %d songs\n", (int)cat->ntrack, (int)cat->ncar, (int)cat->nsong); uint64_t last = timer_us_gettime64(); float owed = 0; int shown = 0;
#ifdef BD_TOUR
    picked_track = (BD_TOUR - 1) % cat->ntrack; if (begin()) printf("BD failed: %s\n", why); else printf("BD road %s, %u KB of memory left, %u KB of video memory\n", track ? "loaded" : "?", room(), (unsigned)(pvr_mem_available() >> 10)); last = timer_us_gettime64();
#endif
    for (;;) {
        maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *s = dev ? (cont_state_t *)maple_dev_status(dev) : 0; uint32_t b = s ? s->buttons : 0, hit = b & ~old; old = b;
#ifdef BD_FLOW
        static int shot, step, was = -1, rounds; if (mode != was) { was = mode; shot = 0; printf("BD flow: mode %d, mission %d, road %d, %u KB, video %u KB, sound %u KB, done %x\n", mode, picked_job, picked_track, room(), (unsigned)(pvr_mem_available() >> 10), (unsigned)(snd_mem_available() >> 10), (unsigned)save.done); }
        hit = 0; if (++shot % 40 == 0) { step++; if (mode == M_TITLE || mode == M_MAIN || mode == M_TRACK || mode == M_CAR || mode == M_RESULT) hit = CONT_A; else if (mode == M_MISSION) { if (rounds++ % 4 == 3) hit = CONT_B, picked_main = 1; else { save.done |= 1; picked_job = (rounds * 7) % NMISSION; save.done |= (1u << NMISSION) - 1; hit = CONT_A; } } else if (mode == M_RACE && shot == 120) hit = CONT_START; else if (mode == M_PAUSE) hit = CONT_START; }
#endif
 Input in = { 0 }; (void)in; int move = !!(hit & CONT_DPAD_DOWN) - !!(hit & CONT_DPAD_UP);
        if (s) { float x = s->joyx / 100.0f; in.steer = fabsf(x) < .12f ? 0 : clampf(x, -1, 1); if (b & CONT_DPAD_LEFT) in.steer = -1; if (b & CONT_DPAD_RIGHT) in.steer = 1; in.gas = s->rtrig / 255.0f; in.brake = s->ltrig / 255.0f; in.boost = !!(b & CONT_A); }
        if (mode < M_LOAD && hit & CONT_START) hit |= CONT_A;
        uint64_t now = timer_us_gettime64(); float dt = fminf((now - last) * 1e-6f, .1f); last = now;
        if (mode == M_TITLE) { if (hit & (CONT_START | CONT_A)) mode = M_MAIN; }
        else if (mode == M_MAIN) { picked_main = (picked_main + move + 3) % 3; if (hit & CONT_A) mode = picked_main == 0 ? M_MISSION : picked_main == 1 ? M_TRACK : M_TITLE; if (hit & CONT_B) mode = M_TITLE; in_job = 0; }
        else if (mode == M_MISSION) { picked_job = (picked_job + move + NMISSION) % NMISSION; if (hit & CONT_B) mode = M_MAIN; if (hit & CONT_A && mission_open(&save, picked_job)) { mission_get(picked_job, cat->ntrack, cat->ncar, &job); in_job = 1; picked_track = job.road; picked_car = job.car; if (begin()) { leave(); mode = M_TITLE; } last = timer_us_gettime64(); owed = 0; } }
        else if (mode == M_TRACK) { picked_track = (picked_track + move + cat->ntrack) % cat->ntrack; if (hit & CONT_A) mode = M_CAR; if (hit & CONT_B) mode = M_MAIN; }
        else if (mode == M_CAR) { picked_car = (picked_car + move + cat->ncar) % cat->ncar; if (hit & CONT_B) mode = M_TRACK; if (hit & CONT_A) { if (begin()) { leave(); mode = M_TITLE; } last = timer_us_gettime64(); owed = 0; } }
        else if (mode == M_PAUSE) { if (move) row ^= 1; if (hit & CONT_START) mode = M_RACE; if (hit & CONT_A) { if (row) { leave(); mode = in_job ? M_MISSION : M_TRACK; } else mode = M_RACE; } }
        else if (mode == M_RACE || mode == M_RESULT) {
            if (hit & CONT_Y) view_kind = (view_kind + 1) % NVIEW; note_t -= dt; owed += dt;
            const uint64_t sim0 = timer_us_gettime64(); uint32_t all = 0;
#ifdef BD_FLOW
            owed *= 8;
#endif
            for (; owed >= TICK; owed -= TICK) { race_tick(PLAYER); all |= g.events; tally.close += !!(g.events & E_NEAR); tally.wrecks += !!(g.events & E_CRASH); if (g.events & E_GO) say("GO"); if (g.events & E_LAP) say("NEXT LAP"); if (g.events & E_NEAR) say("CLOSE!"); if (g.events & E_CRASH) say("WRECKED"); if (g.events & E_FINISH) { mode = M_RESULT; if (picked_track < NBEST && cars[0].best > 0 && (save.best[picked_track] <= 0 || cars[0].best < save.best[picked_track])) { save.best[picked_track] = cars[0].best; dirty = 1; } if (in_job && (won = mission_won(&job, &tally)) && !(save.done >> picked_job & 1)) { save.done |= 1u << picked_job; dirty = 1; } } } if (mode == M_RESULT) autosave(); sim_us = timer_us_gettime64() - sim0; g.events = all;
            if (mode == M_RACE && hit & CONT_START) { mode = M_PAUSE; row = 0; } else if (mode == M_RESULT && hit & CONT_A && g.t > cars[0].finish + 1) { leave(); mode = in_job ? M_MISSION : M_TRACK; }
        }
        if (mode < M_LOAD || mode == M_PAUSE) { if (move) sound_play(SND_MOVE, 160); if (hit & (CONT_A | CONT_START)) sound_play(SND_PICK, 180); } sound_frame(mode == M_RACE || mode == M_RESULT);
        int world = mode >= M_RACE && trackfile; render_frame(overlay, world, dt); const int draw_us = timer_us_gettime64() - render_began; if (world && ++shown % 300 == 0) printf("BD %d triangles, %d us a picture, node %d, lap %d, %d km/h, rules %d us, drawing %d us (land %d, cars %d, holes %d, letters %d, waited %d; %d corners)\n", stat_tris, (int)(dt * 1e6f), cars[0].node, cars[0].lap, (int)(cars[0].vf * 3.6f), sim_us, draw_us, stat_us[0], stat_us[1], stat_us[2], stat_us[3], stat_us[4], stat_verts); (void)draw_us;
#if defined BD_TOUR || defined BD_FLOW
        if (world && shown % 300 == 0) { printf("BD %d corners sent, view %d m\n", stat_sent, render_reach()); }
#endif
    }
}
