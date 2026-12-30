/* TORCS for the Dreamcast: menus, controllers, what stands over the picture, memory card. (c) 2026 Pascal Papara, GPL v3 */
#include "dc_kos.h"
#include <dc/flashrom.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <tgf.h>
#include <robottools.h>
#include "tc_race.h"
#include "dc_files.h"
#include "dc_render.h"
#include "dc_sound.h"
KOS_INIT_FLAGS(INIT_DEFAULT);

#define WHITE 0xffffffff
#define PALE 0xffb8c0cc
#define DIM 0xff707884
#define RED 0xffff3828
#define GOLD 0xffffc030
static const uint32_t colour[TC_MAXHUMAN] = { 0xffff5040, 0xff48a0ff, 0xff50e070, 0xffffd038 };
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static int cycle(int v, int by, int n) { return (v + by + n) % n; }

/* ---------------------------------------------------------- what is kept */
#define NTRACKMAX 40
/* a championship: who takes part, and how far it is. Drivers have numbers: the robots 0 .. rivals - 1, then the players */
typedef struct {
    uint8_t races, at, stage, quali;                       /* races 0: there is none; stage 1: the grid is known, the race follows */
    uint8_t laps, skill, humans, rivals;
    struct { uint8_t port, car, paint; } who[TC_MAXHUMAN];
    uint8_t robot[TC_MAXCARS], grid[TC_MAXCARS], wins[TC_MAXCARS];
    uint16_t points[TC_MAXCARS];
} Season;
typedef struct {
    char magic[4];
    uint8_t lang, music, effects, mph;
    uint8_t track, laps, rivals, skill, humans;
    struct { uint8_t car, paint, manual, noaids, view; } who[TC_MAXHUMAN];
    uint8_t feel[2], pad;                                  /* half a byte for each controller: how strongly it steers, 1 to 9; 0 means 5 */
    float best[NTRACKMAX];
    Season season;                                         /* not in the files of the first version */
} Save;
static Save opt;
static int dirty;
#define T(de, en) (opt.lang ? en : de)

/* ------------------------------------------------------------- catalogue */
static BaseFile base;
static const TrackRec *tracks;
static const CarRec *cars;
static const RobotRec *robots;

static void fail(const char *why) {
    printf("TC failed: %s\n", why);
    vid_clear(120, 20, 20);
    bfont_draw_str(vram_s + 640 * 220 + 60, 640, 1, why);
    for (;;) thd_sleep(1000);
}

/* the championship of the original (raceman/champ.xml), without two tracks whose licence is not free */
static uint8_t season_list[16];
static int season_tracks(void) {
    static const char *const l[] = { "wheel-1", "e-track-3", "g-track-1", "e-track-6", "g-track-3", "street-1", "wheel-2", "ruudskogen", "aalborg", "alpine-1", "dirt-3", "michigan", "forza", "alpine-2", "e-track-2" };
    static int n;
    if (n) return n;
    for (unsigned i = 0; i < sizeof l / sizeof *l; i++) for (uint32_t t = 0; t < base.ntrack; t++) if (!strcmp(tracks[t].id, l[i])) season_list[n++] = t;
    if (n < 5) for (n = 0; n < 15 && n < (int)base.ntrack; n++) season_list[n] = n;           /* another game with other tracks: all in turn */
    return n;
}
static int season_place(int k) { season_tracks(); return season_list[k & 15]; }

/* ----------------------------------------------------------- memory card */
#define SAVEFILE "TORCS.S"
static volatile int saving;
static void vmu_load(void) {
    maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
    void *b = NULL;
    int n = 0;
    vmu_pkg_t p;
    if (!vmu || vmufs_read(vmu, SAVEFILE, &b, &n) < 0 || !b) return;
    if (vmu_pkg_parse((uint8_t *)b, n, &p) == 0 && p.data_len >= (int)offsetof(Save, season) && !memcmp(p.data, "TCS1", 4)) {
        memcpy(&opt, p.data, p.data_len < (int)sizeof opt ? p.data_len : (int)sizeof opt);
        opt.lang &= 1; opt.mph &= 1; opt.track %= base.ntrack; opt.skill &= 3;
        if (opt.music > 10) opt.music = 10;
        if (opt.effects > 10) opt.effects = 10;
        if (opt.laps < 1 || opt.laps > 50) opt.laps = 3;
        if (opt.humans < 1 || opt.humans > TC_MAXHUMAN) opt.humans = 1;
        if (opt.rivals > TC_MAXCARS - 1) opt.rivals = 4;
        for (int i = 0; i < TC_MAXHUMAN; i++) { opt.who[i].car %= base.ncar; opt.who[i].paint %= cars[opt.who[i].car].npaint; opt.who[i].view %= NVIEW; }
        Season *q = &opt.season;
        int bad = q->at >= q->races || q->races > season_tracks() || q->laps < 1 || q->humans < 1 || q->humans > TC_MAXHUMAN || q->humans + q->rivals > TC_MAXCARS;
        for (int i = 0, seen = 0; !bad && i < q->humans + q->rivals; i++) {
            if (q->stage) { bad |= q->grid[i] >= q->humans + q->rivals || seen >> q->grid[i] & 1; seen |= 1 << (q->grid[i] & 15); }
            if (i < q->rivals) bad |= q->robot[i] >= base.nrobot;
            if (i < q->humans) bad |= q->who[i].port >= TC_MAXHUMAN || q->who[i].car >= base.ncar || q->who[i].paint >= cars[q->who[i].car].npaint;
        }
        if (bad) memset(q, 0, sizeof *q);
        printf("TC saved settings loaded, championship %d of %d\n", q->at, q->races);
    }
    free(b);
}
static void *vmu_write(void *arg) {
    static uint8_t icon[512];
    static vmu_pkg_t p;
    uint8_t *b = NULL;
    int n = 0;
    maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
    if (vmu) {
        memset(&p, 0, sizeof p);
        strcpy(p.desc_short, "TORCS"); strcpy(p.desc_long, "TORCS settings and best laps"); strcpy(p.app_id, "TORCS");
        p.icon_cnt = 1; p.icon_data = icon; p.data = (uint8_t *)arg; p.data_len = sizeof(Save);
        static const uint16_t pal[4] = { 0xf123, 0xffff, 0xfd22, 0xf678 };
        memcpy(p.icon_pal, pal, sizeof pal);
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {                 /* a flag */
            int c = x < 4 ? 3 : y < 20 && x < 30 ? ((x - 4) / 4 + y / 4) & 1 ? 1 : 2 : 0;
            if (x & 1) icon[y * 16 + x / 2] |= c; else icon[y * 16 + x / 2] = c << 4;
        }
        int r = vmu_pkg_build(&p, &b, &n);
        if (r >= 0) r = vmufs_write(vmu, SAVEFILE, b, n, VMUFS_OVERWRITE);
        printf("TC save: %s, %d bytes\n", r < 0 ? "failed" : "ok", n);
        free(b);
    }
    saving = 0;
    return NULL;
}
static void autosave(void) {
    static Save s;
    if (!dirty || saving) return;
    dirty = 0; saving = 1; s = opt;
    if (!thd_create(1, vmu_write, &s)) saving = 0;
}

/* ----------------------------------------------------------- controllers */
typedef struct {
    int there;
    float steer, gas, brake;
    int hu, hd, back;                                      /* held */
    int up, down, left, right, a, b, x, y, start;          /* pressed since the last look */
    int again;                                             /* up .. right come from holding on */
    int higher, lower;                                     /* gears: only the pad, or the stick would shift by accident */
} Pad;
static Pad pads[TC_MAXHUMAN], any;
static int in_race(void);
static int feel_of(int k) { const int f = opt.feel[k >> 1] >> (k & 1) * 4 & 15; return f < 1 || f > 9 ? 5 : f; }
static void feel_set(int k, int f) { uint8_t *b = &opt.feel[k >> 1]; const int at = (k & 1) * 4; *b = (*b & ~(15 << at)) | f << at; dirty = 1; }
#ifdef TC_TOUR
static void tour(float dt);
static int touring;
#endif
static void read_pads(float dt) {
    static uint32_t old_[4];
    static int sx_[4], sy_[4], held_[4];
    static float long_[4], turn_[4];
    memset(&any, 0, sizeof any);
    for (int k = 0; k < TC_MAXHUMAN; k++) {
        Pad *p = &pads[k];
        memset(p, 0, sizeof *p);
        maple_device_t *d = maple_enum_dev(k, 0);
        cont_state_t *s = d && d->info.functions & MAPLE_FUNC_CONTROLLER ? (cont_state_t *)maple_dev_status(d) : NULL;
        if (!s) { old_[k] = ~0u; held_[k] = 0; turn_[k] = 0; continue; }
        p->there = 1;
        uint32_t b = s->buttons, n = b & ~old_[k];
        old_[k] = b;
        float x = s->joyx / 128.0f;
        x = fabsf(x) < .08f ? 0 : (x - (x > 0 ? .08f : -.08f)) / .92f;
        const int feel = feel_of(k);
        const float fine = .5f - .1f * (feel - 5);
        x *= 1 - fine + fine * fabsf(x);                   /* finer around the middle */
        const int way = !!(b & CONT_DPAD_RIGHT) - !!(b & CONT_DPAD_LEFT);
        if (way) {                                         /* the pad knows only all or nothing: when it shall be gentle, it takes a while */
            if (turn_[k] * way < 0) turn_[k] = 0;
            turn_[k] = feel < 5 ? clampf(turn_[k] + way * dt / (.12f * (5 - feel)), -1, 1) : way;
            x = turn_[k];
        } else turn_[k] = 0;
        p->steer = -clampf(x, -1, 1);
        p->gas = b & CONT_A ? 1 : s->rtrig / 255.0f;
        p->brake = b & CONT_B ? 1 : s->ltrig / 255.0f;
        p->back = !!(b & CONT_X); p->hu = !!(b & CONT_DPAD_UP); p->hd = !!(b & CONT_DPAD_DOWN);
        int sx = s->joyx < -60 ? -1 : s->joyx > 60, sy = s->joyy < -60 ? -1 : s->joyy > 60;
        p->up = (n & CONT_DPAD_UP) || (sy < 0 && sy_[k] >= 0); p->down = (n & CONT_DPAD_DOWN) || (sy > 0 && sy_[k] <= 0);
        p->left = (n & CONT_DPAD_LEFT) || (sx < 0 && sx_[k] >= 0); p->right = (n & CONT_DPAD_RIGHT) || (sx > 0 && sx_[k] <= 0);
        sx_[k] = sx; sy_[k] = sy;
        p->higher = (n & CONT_DPAD_UP) && !way; p->lower = (n & CONT_DPAD_DOWN) && !way;
        const int held = ((b & CONT_DPAD_UP) || sy < 0) | ((b & CONT_DPAD_DOWN) || sy > 0) << 1 | ((b & CONT_DPAD_LEFT) || sx < 0) << 2 | ((b & CONT_DPAD_RIGHT) || sx > 0) << 3;
        if (!held || held != held_[k] || in_race()) long_[k] = 0;
        else if ((long_[k] += dt) > .45f) { long_[k] -= .09f; p->again = 1; p->up = held & 1; p->down = held >> 1 & 1; p->left = held >> 2 & 1; p->right = held >> 3 & 1; }
        held_[k] = held;
        p->a = !!(n & CONT_A); p->b = !!(n & CONT_B); p->x = !!(n & CONT_X); p->y = !!(n & CONT_Y); p->start = !!(n & CONT_START);
    }
#ifdef TC_TOUR
    tour(1 / 60.0f);
#endif
    for (int k = 0; k < TC_MAXHUMAN; k++) { const Pad *p = &pads[k]; any.up |= p->up; any.down |= p->down; any.left |= p->left; any.right |= p->right; any.a |= p->a; any.b |= p->b; any.x |= p->x; any.y |= p->y; any.start |= p->start; any.again |= p->again; }
}

#ifdef TC_PROF
#include "dc_prof.h"
#else
#define prof_start() ((void)0)
#define prof_print(name) ((void)0)
#endif

/* ---------------------------------------------------------------- states */
enum { S_TITLE, S_MAIN, S_CARS, S_TRACK, S_OPTIONS, S_ABOUT, S_SETUP, S_SEASON, S_KEYS, S_RACE, S_PAUSE, S_PAUSEKEYS, S_RESULT };
static int state, row, practice, demo, champ;                /* champ: menus and races of the championship */
static int in_race(void) { return state == S_RACE; }
static int stopped(void) { return state == S_PAUSE || state == S_PAUSEKEYS; }
static float idle;
static Pic title, menupic;
static View views[MAXVIEW];
static int port_of[TC_MAXHUMAN] = { 0, 1, 2, 3 };           /* the controller of each player: free sockets between them do not matter */
/* who had a controller that is gone goes on with one that nobody uses; the settings go along */
static void find_pad(int *port, const int *all, int n) {
    if (pads[*port].there) return;
    for (int k = 0; k < TC_MAXHUMAN; k++) {
        int used = !pads[k].there;
        for (int i = 0; i < n; i++) used |= all[i] == k;
        if (used) continue;
        opt.who[k].manual = opt.who[*port].manual; opt.who[k].noaids = opt.who[*port].noaids; opt.who[k].view = opt.who[*port].view;
        *port = k;
        return;
    }
}
static int nviews, engines[TC_MAXCARS], places[TC_MAXCARS];
static float scales[TC_MAXCARS], ended;
static const TrackRec *here;
static float map0[2], mapk;
static int8_t line_[64][2];

/* ---------------------------------------------------------------- loading */
static const char *what_loads = "";
static float how_far;
static void draw_loading(void) {
    picture(&menupic, 0, 0, 640, 640, 0xffa0a0a0);
    box(0, 380, 640, 480, 0x00000000, 0xf0000000);
    text(32, 408, .9f, WHITE, "%s", what_loads);
    text(32, 444, .5f, PALE, "%s", T("wird geladen", "is loading"));
    box(32, 468, 608, 472, 0x60ffffff, 0x60ffffff);
    if (how_far > 0) box(32, 468, 32 + 576 * how_far, 472, 0xffc02820, 0xffc02820);
}
static void show(void (*what)(void)) { for (int i = 0; i < 3; i++) { pvr_wait_ready(); rd_frame(NULL, 0, 0, what); snd_poll(); } pvr_wait_ready(); }
static void loaded(float f) { how_far = f; pvr_wait_ready(); rd_frame(NULL, 0, 0, draw_loading); snd_poll(); }
static void load_picture(Pic *p, const char *name) { uint8_t *f = (uint8_t *)file_load(name, NULL); if (f) rd_picture(p, f); free(f); }
static int load_model(int car, uint32_t which) {
    char b[16];
    size_t n;
    snprintf(b, sizeof b, "CAR%02d.BIN", cars[car].file);
    uint8_t *f = (uint8_t *)file_load(b, &n);
    return f ? rd_model(car, f, n, which) : -1;
}
static void drop_models(void) { for (uint32_t i = 0; i < base.ncar; i++) rd_model(i, NULL, 0, 0); }
static void memory(const char *where) {
    struct mallinfo m = mallinfo();
    printf("TC memory %s: used %d KB, taken %d KB, video free %d KB\n", where, m.uordblks / 1024, m.arena / 1024, (int)pvr_mem_available() / 1024);
}

/* ------------------------------------------------------------------ race */
static uint32_t dice = 77;
static int roll(int n) { dice = dice * 1103515245 + 12345; return (dice >> 16) % n; }
/* others with cars of the same kind; when there are too few also other kinds */
static int choose_rivals(int want, const char *kind, float length, uint8_t *pick) {
    int order[64], n = base.nrobot < 64 ? base.nrobot : 64, k = 0;
    for (int i = 0; i < n; i++) order[i] = i;
    for (int i = n - 1; i > 0; i--) { int j = roll(i + 1), t = order[i]; order[i] = order[j]; order[j] = t; }
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n && k < want; i++) {
        const RobotRec *r = &robots[order[i]];
        /* these two keep up to 200 bytes for each metre: too much for the 22 km of spring */
        if (length > 10000 && (!strcmp(r->module, "berniw") || !strcmp(r->module, "inferno"))) continue;
        if (!strcmp(cars[r->car].category, kind) == !pass) pick[k++] = order[i];
    }
    return k;
}
static void view_places(int n) {
    for (int i = 0; i < n; i++) {
        View *v = &views[i];
        v->x0 = n > 2 && i & 1 ? 320 : 0; v->x1 = n > 2 ? v->x0 + 320 : 640;
        v->y0 = (n > 2 ? i > 1 : i) ? 256 : 0; v->y1 = n > 1 ? v->y0 + 224 : 480;
    }
}
static void race_end(void) {
    snd_race(NULL, 0, NULL, NULL);
    tc_race_end();
    rd_track(NULL, 0);
    drop_models();
    memory("after a race");
}
static int race_begin(void) {
    uint32_t paints[NCARFILE];
    int slot_car[TC_MAXCARS], slot_paint[TC_MAXCARS], n = 0;
    uint8_t pick[TC_MAXCARS];
    char b[24];
    const Season *q = &opt.season;
    const int quali = champ && !q->stage;
    const int humans = demo ? 0 : champ ? q->humans : opt.humans;
    const uint64_t t0 = timer_ms_gettime64();
    memset(paints, 0, sizeof paints);
    dice ^= (uint32_t)timer_us_gettime64();
    here = &tracks[demo ? roll(3) : champ ? season_place(q->at) : opt.track];
    if (champ) for (int i = 0; i < humans; i++) port_of[i] = q->who[i].port;
    static char what[64];
    snprintf(what, sizeof what, "%s%s", here->name, quali ? T(": Qualifikation", ": qualifying") : "");
    what_loads = what;
    snd_music(0);
    snd_race(NULL, 0, NULL, NULL);
    drop_models();
    how_far = 0;
    show(draw_loading);
    tc_loaded = loaded;
    memset(&tc_setup, 0, sizeof tc_setup);
    memset(tc_pads, 0, sizeof tc_pads);
    strcpy(tc_setup.category, here->category);
    strcpy(tc_setup.track, here->id);
    tc_setup.humans = humans;
    tc_setup.laps = demo ? 20 : practice ? 50 : quali ? 3 : champ ? q->laps : opt.laps;
    tc_setup.type = practice && !demo ? RM_TYPE_PRACTICE : RM_TYPE_RACE;
    tc_setup.skill = champ ? q->skill : opt.skill;
    int rivals = demo ? 6 : practice ? 0 : champ ? q->rivals : opt.rivals;
    if (rivals + humans > TC_MAXCARS) rivals = TC_MAXCARS - humans;
    if (!practice && rivals + humans < 1) rivals = 1;
    if (champ) memcpy(pick, q->robot, sizeof pick);
    else if (rivals) rivals = choose_rivals(rivals, cars[demo ? 0 : opt.who[port_of[0]].car].category, here->length, pick);
    tc_setup.rivals = rivals;
    if (champ && q->stage) { tc_setup.ngrid = rivals + humans; for (int i = 0; i < rivals + humans; i++) tc_setup.grid[i] = q->grid[i]; }
    for (int i = 0; i < rivals; i++) { strcpy(tc_setup.rival[i].module, robots[pick[i]].module); tc_setup.rival[i].index = robots[pick[i]].index; }
    for (int i = 0; i < humans; i++) {
        const auto *w = &opt.who[port_of[i]];
        strcpy(tc_setup.car[i], cars[champ ? q->who[i].car : w->car].id);
        snprintf(tc_setup.name[i], sizeof tc_setup.name[i], "%s %d", T("Spieler", "Player"), port_of[i] + 1);
        tc_setup.manual[i] = w->manual; tc_setup.noaids[i] = w->noaids;
    }
    for (n = 0; n < rivals + humans; n++) {
        const int d = tc_setup.ngrid ? tc_setup.grid[n] : n, i = d - rivals;
        slot_car[n] = i < 0 ? robots[pick[d]].car : champ ? q->who[i].car : opt.who[port_of[i]].car;
        slot_paint[n] = i < 0 ? robots[pick[d]].paint : champ ? q->who[i].paint : opt.who[port_of[i]].paint;
        paints[slot_car[n]] |= 1 << slot_paint[n];
    }
    snprintf(b, sizeof b, "TR%02d.BIN", here->file);
    size_t bytes;
    uint8_t *f = (uint8_t *)file_load(b, &bytes);
    if (!f || rd_track(f, bytes)) { printf("TC track %s failed\n", here->id); return -1; }
    for (uint32_t i = 0; i < base.ncar; i++) if (paints[i]) load_model(i, paints[i]);
    const uint64_t t1 = timer_ms_gettime64();
    memory("before the simulation");
    prof_start();
    int r = tc_race_start();
    prof_print("start");
    if (r) { printf("TC race on %s failed: %d\n", here->id, r); return -1; }
    for (int i = 0; i < ReInfo->s->_ncars; i++) { rd_slot(i, slot_car[i], slot_paint[i]); engines[i] = cars[slot_car[i]].engine; scales[i] = cars[slot_car[i]].rpmscale; }
    /* the line of the map: the same 64 places as in the catalogue */
    float p[64][2], lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };
    const tTrackSeg *s = ReInfo->track->seg->next;
    for (int i = 0; i < 64; i++) {
        float at = ReInfo->track->length * i / 64;
        while (s->lgfromstart + s->length < at) s = s->next;
        tTrkLocPos q;
        memset(&q, 0, sizeof q);
        q.seg = (tTrackSeg *)s; q.toStart = (at - s->lgfromstart) / (s->type == TR_STR ? 1 : s->radius); q.toRight = s->width / 2;
        RtTrackLocal2Global(&q, &p[i][0], &p[i][1], TR_TORIGHT);
        for (int k = 0; k < 2; k++) { lo[k] = fminf(lo[k], p[i][k]); hi[k] = fmaxf(hi[k], p[i][k]); }
    }
    for (int k = 0; k < 2; k++) map0[k] = (lo[k] + hi[k]) / 2;
    mapk = 2 / fmaxf(hi[0] - lo[0], hi[1] - lo[1]);
    for (int i = 0; i < 64; i++) for (int k = 0; k < 2; k++) line_[i][k] = (int8_t)((p[i][k] - map0[k]) * mapk * 120);
    nviews = demo ? 1 : humans;
    memset(views, 0, sizeof views);
    view_places(nviews);
    for (int i = 0; i < nviews; i++) {
        const tCarElt *c = demo ? &ReInfo->carList[0] : tc_human_car(i);
        views[i].car = c ? c->index : 0; views[i].mode = demo ? V_NEAR : opt.who[port_of[i]].view; views[i].yaw = c ? c->_yaw : 0;
    }
    tc_step = ReInfo->s->_ncars > 5 ? .004 : ReInfo->s->_ncars > 3 ? .003 : .002;
    ended = 0;
    memset(places, 0, sizeof places);
    memory("in the race");
    printf("TC race %s, %d players, %d rivals: files %d ms, simulation %d ms\n", here->id, humans, tc_setup.rivals, (int)(t1 - t0), (int)(timer_ms_gettime64() - t1));
    return 0;
}
static int in_pits(const tCarElt *c) {
    const tTrackOwnPit *p = c->_pit;
    if (!p || ReInfo->track->pits.type == TR_PIT_NONE) return 0;
    const tTrackSeg *s = c->_trkPos.seg;
    const int side = ReInfo->track->pits.side;
    if (!(s->raceInfo & TR_SPEEDLIMIT) && !((side == TR_LFT ? s->lside : s->rside) && ((side == TR_LFT ? s->lside : s->rside)->raceInfo & TR_SPEEDLIMIT))) return 0;
    return side == TR_LFT ? c->_trkPos.toLeft < 0 : c->_trkPos.toRight < 0;
}
static void simulate(float dt) {
    static float busy;
    for (int i = 0; i < tc_setup.humans; i++) {
        TcPad *t = &tc_pads[i];
        const Pad *p = &pads[port_of[i]];
        const tCarElt *c = tc_human_car(i);
        const float most = c ? 1 + .018f * fabsf(c->_speed_x) : 1, more = 1 + .08f * (feel_of(port_of[i]) - 5);           /* fast cars get less of it */
        t->steer = more > 1 ? clampf(p->steer * more, -most, most) : p->steer; t->gas = p->gas; t->brake = p->brake; t->up |= p->higher; t->down |= p->lower;
        t->limit = (p->hd && !tc_setup.manual[i]) || (c && !tc_setup.noaids[i] && in_pits(c));
    }
#ifdef TC_TOUR
    if (touring) for (int i = 0; i < tc_setup.humans; i++) tc_auto(i);
#endif
    uint64_t t = timer_us_gettime64();
    prof_start();
    tc_race_step(dt);
#ifdef TC_PROF
    prof_on = 0;
    { static int k; if (++k == 900) prof_print("race"); }
#endif
    float ms = (timer_us_gettime64() - t) / 1000.0f;
    /* when the many cars take too much of the time the steps get longer; up to 4 ms the simulation stays steady */
    busy += (ms / (dt * 1000 + .01f) - busy) * .03f;
    if (busy > .42f && tc_step < .0039) { tc_step += .0005; busy = .3f; printf("TC steps of %.1f ms\n", tc_step * 1000); }
    else if (busy < .12f && tc_step > .0021) { tc_step -= .0005; busy = .2f; }
}

/* ----------------------------------------------- over the picture: race */
static float speed_of(const tCarElt *c) { return fabsf(c->_speed_x) * (opt.mph ? 2.23694f : 3.6f); }
static void map_at(float x, float y, float size, int cars_too) {
    const float k = size / 240;
    const int8_t (*m)[2] = cars_too ? line_ : here->map;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < 64; i++) {
        const int8_t *a = m[i], *b = m[(i + 1) & 63];
        line(x + a[0] * k, y - a[1] * k, x + b[0] * k, y - b[1] * k, pass ? 2.2f : 5.5f, pass ? 0xfff0f0f0 : 0x90101418);
    }
    line(x + m[0][0] * k - 4, y - m[0][1] * k, x + m[0][0] * k + 4, y - m[0][1] * k, 4, RED);
    if (!cars_too) return;
    for (int i = ReInfo->s->_ncars - 1; i >= 0; i--) {
        const tCarElt *c = ReInfo->s->cars[i];
        const int human = c->_driverType == RM_DRV_HUMAN;
        if (c->_state & RM_CAR_STATE_NO_SIMU & ~RM_CAR_STATE_PIT) continue;
        dot(x + (c->_pos_X - map0[0]) * mapk * size / 2, y - (c->_pos_Y - map0[1]) * mapk * size / 2, human ? 5 : 3.5f, human ? colour[port_of[c->_driverIndex - 1]] : 0xff90a0b8);
    }
}
static void bar(float x, float y, float w, float k, uint32_t c) { box(x, y, x + w, y + 6, 0xa0202830, 0xa0202830); if (k > 0) box(x, y, x + w * fminf(k, 1), y + 6, c, c); }
static const char *german(const char *m) {
    static const struct { const char *en, *de; } words[] = { { "Can Pit", "Boxenstopp möglich" }, { "Pit Occupied", "Box besetzt" }, { "Drive Through Penalty", "Durchfahrtsstrafe" }, { "Stop And Go Penalty", "Stop-and-Go-Strafe" },
        { "Ready", "Bereit" }, { "Set", "Fertig" }, { "Go", "Los!" }, { "Finish", "Ziel" } };
    for (unsigned i = 0; i < sizeof words / sizeof *words; i++) if (!strcmp(m, words[i].en)) return T(words[i].de, words[i].en);
    return m;
}
static void wheel_dial(const tCarElt *c, float x, float y, float r) {            /* revs */
    const float redline = c->_enginerpmRedLine, most = c->_enginerpmMax > redline ? c->_enginerpmMax : redline * 1.05f, now = clampf(c->_enginerpm / most, 0, 1), red = redline / most;
    const int n = 26;
    for (int i = 0; i <= n; i++) {
        float k = (float)i / n, a = 2.4f - 4.8f * k, s = -sinf(a), q = -cosf(a);
        uint32_t col = k <= now ? k > red ? RED : GOLD : k > red ? 0x90a03028 : 0x90505860;
        line(x + s * r * .82f, y + q * r * .82f, x + s * r, y + q * r, 4, col);
    }
}
static void hud_of(int i) {
    const View *v = &views[i];
    const tCarElt *c = &ReInfo->carList[v->car];
    const int one = nviews == 1, n = ReInfo->s->_ncars, four = nviews > 2;
    /* television sets hide the edge */
    const float map = nviews == 4 ? 44 : 0, x0 = v->x0 + (v->x0 > 0 ? 10 + map : 26), x1 = v->x1 - (v->x1 < 640 ? 10 + map : 26), y0 = v->y0 + (v->y0 > 0 ? 6 : 18), y1 = v->y1 - (v->y1 > 470 ? 20 : 6), cx = (v->x0 + v->x1) / 2;
    const float k = one ? 1 : four ? .72f : .85f;
    char b[48], t[32];
    if (!one) box(x0, y0 + 2, x0 + 5, y0 + 22 * k + 2, colour[port_of[i]], colour[port_of[i]]);
    const float left = x0 + (one ? 0 : 11);
    if (practice) text(left, y0, .6f * k, WHITE, "%s %d", T("Runde", "Lap"), c->_laps < 1 ? 1 : c->_laps);
    else text(left, y0, .6f * k, WHITE, "%s %d/%d", T("Runde", "Lap"), (int)clampf(c->_laps, 1, ReInfo->s->_totLaps), ReInfo->s->_totLaps);
    clock_text(t, c->_curLapTime > 0 ? c->_curLapTime : 0);
    text(left, y0 + 25 * k, .5f * k, PALE, "%s", t);
    if (c->_bestLapTime > 0) { clock_text(t, c->_bestLapTime); text(left, y0 + 46 * k, .42f * k, GOLD, "%s %s", T("Beste", "Best"), t); }
    if (!practice) {
        snprintf(b, sizeof b, "%d", c->_pos); snprintf(t, sizeof t, "/%d", n);
        float w = text_width(1.3f * k, b), q = text_width(.6f * k, t);
        text(x1 - q - w - 2, y0 - 8 * k, 1.3f * k, WHITE, "%s", b);
        text(x1 - q, y0 + 14 * k, .6f * k, PALE, "%s", t);
    }
    /* speed, gear, revs, what is left */
    const char gear = c->_gear < 0 ? 'R' : c->_gear ? '0' + c->_gear : 'N';
    snprintf(b, sizeof b, "%d", (int)(speed_of(c) + .5f));
    if (one) {
        const float x = x1 - 62, y = y1 - 58;
        wheel_dial(c, x, y, 62);
        center(x, y - 34, 1.05f, WHITE, b); center(x, y + 6, .42f, PALE, opt.mph ? "mph" : "km/h");
        snprintf(t, sizeof t, "%c", gear); center(x, y + 24, .9f, GOLD, t);
        text(x1 - 212, y1 - 38, .38f, PALE, "%s", T("Tank", "Fuel")); bar(x1 - 212, y1 - 18, 72, c->_fuel / c->_tank, c->_fuel < 5 ? RED : 0xff60c0ff);
        text(x1 - 212, y1 - 72, .38f, PALE, "%s", T("Schaden", "Damage")); bar(x1 - 212, y1 - 52, 72, c->_dammage / 10000.0f, RED);
    } else {
        right(x1 - 26 * k, y1 - 40 * k, .95f * k, WHITE, b);
        text(x1 - 20 * k, y1 - 40 * k, .95f * k, GOLD, "%c", gear);
        bar(x1 - 96 * k, y1 - 6, 96 * k, c->_enginerpm / c->_enginerpmRedLine, c->_enginerpm > c->_enginerpmRedLine * .95f ? RED : GOLD);
        bar(x0, y1 - 6, 56 * k, c->_fuel / c->_tank, c->_fuel < 5 ? RED : 0xff60c0ff);
        bar(x0, y1 - 15, 56 * k, c->_dammage / 10000.0f, RED);
    }
    /* messages */
    float y = v->y0 + (one ? 150 : 72);
    if (c->_state & RM_CAR_STATE_FINISH) { snprintf(b, sizeof b, T("Im Ziel: Platz %d", "Finished: place %d"), c->_pos); center(cx, y, .9f * k, GOLD, b); }
    else if (c->_state & (RM_CAR_STATE_DNF | RM_CAR_STATE_ELIMINATED)) center(cx, y, .9f * k, RED, T("Ausgeschieden", "Out of the race"));
    else {
        float a = RtTrackSideTgAngleL((tTrkLocPos *)&c->_trkPos) - c->_yaw;
        NORM_PI_PI(a);
        if (fabsf(a) > 1.9f && c->_speed_x > 5) center(cx, y, .8f * k, RED, T("Falsche Richtung", "Wrong way"));
        for (int j = 2, q = 0; j < 4; j++) if (c->ctrl.msg[j][0] && (j == 3 || in_pits(c) || c->_state & RM_CAR_STATE_PIT)) center(cx, y + 34 * k + 26 * k * q++, .55f * k, j == 3 ? RED : PALE, german(c->ctrl.msg[j]));
        if (c->_fuel < 3) center(cx, y + 90 * k, .5f * k, RED, T("Kaum noch Benzin", "Nearly out of fuel"));
    }
    if (tc_bigmsg[0]) center(cx, v->y0 + (one ? 96 : 40), 1.5f * k, WHITE, german(tc_bigmsg));
}
static void hud_table(float x, float y, float size, int most) {
    for (int i = 0; i < ReInfo->s->_ncars && i < most; i++) {
        const tCarElt *c = ReInfo->s->cars[i];
        const int h = c->_driverType == RM_DRV_HUMAN;
        char b[24];
        snprintf(b, sizeof b, "%d  %.12s", i + 1, c->_name);
        text(x, y + i * size * 40, size, c->_state & RM_CAR_STATE_NO_SIMU & ~RM_CAR_STATE_PIT ? DIM : h ? colour[port_of[c->_driverIndex - 1]] : PALE, "%s", b);
    }
}
static void hud(void) {
    if (demo) {
        const tCarElt *c = &ReInfo->carList[views[0].car];
        center(320, 40, 1, WHITE, "TORCS"); center(320, 420, .6f, fmodf(idle, 1) < .6f ? WHITE : DIM, T("START drücken", "PRESS START"));
        text(30, 446, .4f, PALE, "%s   %s   %d km/h", here->name, c->_name, (int)(c->_speed_x * 3.6f));
        return;
    }
    for (int i = 0; i < nviews; i++) hud_of(i);
    if (nviews == 1) {
        map_at(88, 398, 116, 1);
        if (!practice && ReInfo->s->_ncars > 1) hud_table(26, 104, .42f, 8);
    } else {
        box(0, 224, 640, 256, 0xff141c28, 0xff0a0e14);
        if (nviews > 2) line(320, 0, 320, 480, 4, 0xff101620);
        text(26, 230, .5f, PALE, "%s", here->name);
        if (nviews == 3) { box(322, 257, 640, 480, 0xff141c28, 0xff202a3a); map_at(396, 366, 120, 1); hud_table(474, 270, .42f, 8); }
        else { const float x = nviews == 2 ? 430 : 320, s = nviews == 2 ? 92 : 84; box(x - s / 2 - 8, 240 - s / 2 - 8, x + s / 2 + 8, 240 + s / 2 + 8, 0xa0101620, 0xa0101620); map_at(x, 240, s, 1); }
    }
}
#define NPAUSE 4
static const char *pause_line(int i) { return i == 0 ? T("Weiter", "Continue") : i == 1 ? T("Neu starten", "Restart") : i == 2 ? T("Steuerung", "Controls") : T("Aufhören", "Quit"); }
static void draw_pause(void) {
    hud();
    box(180, 126, 460, 354, 0xe8182234, 0xe80a0e16);
    center(320, 134, .8f, WHITE, "PAUSE");
    for (int i = 0; i < NPAUSE; i++) {
        const float y = 178 + i * 36;
        if (i == row) box(192, y, 448, y + 33, 0xe0c02820, 0xe0801410);
        center(320, y + 3, .65f, i == row ? WHITE : PALE, pause_line(i));
    }
    for (int i = 0; i < nviews; i++) if (!pads[port_of[i]].there) {
        char b[64];
        snprintf(b, sizeof b, T("Controller von Spieler %d fehlt", "Controller of player %d is missing"), port_of[i] + 1);
        center(320, 328, .4f, GOLD, b);
        break;
    }
}
/* what the keys do, and how strongly each controller steers */
static void keys_table(float y) {
    static const char *const l[2][8][2] = { {
        { "Stick, Steuerkreuz links/rechts", "lenken" }, { "R oder A", "Gas" }, { "L oder B", "Bremse, im Stand rückwärts" }, { "X", "nach hinten sehen" }, { "Y", "andere Kamera" },
        { "Steuerkreuz oben/unten", "schalten (Handschaltung)" }, { "Steuerkreuz unten, Automatik", "Tempo für die Boxengasse" }, { "START", "Pause" } }, {
        { "Stick, D-pad left/right", "steer" }, { "R or A", "throttle" }, { "L or B", "brake, reverse when standing" }, { "X", "look back" }, { "Y", "other camera" },
        { "D-pad up/down", "shift (manual gears)" }, { "D-pad down, automatic gears", "pit lane speed" }, { "START", "pause" } } };
    box(40, y, 600, y + 220, 0xd8182028, 0xd80a0e14);
    for (int i = 0; i < 8; i++) { text(56, y + 6 + i * 26, .48f, GOLD, "%s", l[opt.lang][i][0]); text(330, y + 6 + i * 26, .48f, WHITE, "%s", l[opt.lang][i][1]); }
    text(40, y + 230, .5f, WHITE, "%s", T("Lenkempfindlichkeit: links/rechts am eigenen Controller", "Steering strength: left/right on your own controller"));
    for (int i = 0; i < TC_MAXHUMAN; i++) {
        const float x = 40 + i * 142;
        const int on = pads[i].there;
        char b[24];
        box(x, y + 258, x + 134, y + 314, on ? 0xe0c02820 : 0xb0202a38, on ? 0xe0801410 : 0xb0101620);
        snprintf(b, sizeof b, "%s %d", T("Spieler", "Player"), i + 1);
        if (on) box(x, y + 258, x + 134, y + 262, colour[i], colour[i]);
        center(x + 67, y + 262, .38f, on ? WHITE : DIM, b);
        if (on) snprintf(b, sizeof b, "<  %d  >", feel_of(i)); else snprintf(b, sizeof b, "%s", T("frei", "free"));
        center(x + 67, y + 281, .6f, on ? WHITE : DIM, b);
    }
}
static void draw_pausekeys(void) {
    hud();
    box(20, 40, 620, 440, 0xf0182234, 0xf00a0e16);
    center(320, 46, .7f, WHITE, T("Steuerung", "Controls"));
    keys_table(82);
    center(320, 408, .45f, PALE, T("B zurück", "B back"));
}

/* ------------------------------------------------------------------ menus */
static void frame_box(const char *name, const char *help) {
    picture_behind(&menupic, 0xff50545c);
    box(0, 0, 640, 62, 0xf0b01818, 0xf0601010);
    text(28, 16, .95f, WHITE, "%s", name);
    right(612, 24, .5f, 0xffffd0c8, "TORCS");
    text(28, 446, .42f, PALE, "%s", help);
}
static void draw_title(void) {
    picture(&title, 0, 0, 640, 480, WHITE);
    box(0, 400, 640, 480, 0x00000000, 0xd0000000);
    center(320, 421, .6f, fmodf(idle, 1.2f) < .8f ? WHITE : DIM, T("START drücken", "PRESS START"));
    center(320, 445, .4f, WHITE, "Dreamcast Port by Pascal Papara");
}
static void draw_keys(void) { frame_box(T("Steuerung", "Controls"), T("Steuerkreuz ändert    B zurück", "D-pad changes    B back")); keys_table(82); }
#define NMAIN 6
static void draw_main(void) {
    const char *l[NMAIN] = { T("Rennen", "Race"), T("Meisterschaft", "Championship"), T("Freies Training", "Practice"), T("Einstellungen", "Settings"), T("Steuerung", "Controls"), T("Über TORCS", "About TORCS") };
    int n = 0;
    frame_box(T("Hauptmenü", "Main menu"), T("A auswählen    B zurück", "A select    B back"));
    for (int i = 0; i < NMAIN; i++) {
        float y = 78 + i * 50;
        box(120, y, 520, y + 43, i == row ? 0xe0c02820 : 0xb0202a38, i == row ? 0xe0801410 : 0xb0101620);
        center(320, y + 6, .82f, i == row ? WHITE : PALE, l[i]);
    }
    for (int k = 0; k < TC_MAXHUMAN; k++) n += pads[k].there;
    char b[64];
    snprintf(b, sizeof b, T("%d Controller angeschlossen: 1 bis 4 Spieler", "%d controllers connected: 1 to 4 players"), n);
    if (n == 1) snprintf(b, sizeof b, "%s", T("1 Controller angeschlossen: 1 Spieler", "1 controller connected: 1 player"));
    center(320, 392, .5f, n > 1 ? GOLD : PALE, b);
}
static int joined[TC_MAXHUMAN], ready[TC_MAXHUMAN], part[TC_MAXHUMAN];             /* part: the line this player is on */
static int njoined(void) { int n = 0; for (int i = 0; i < TC_MAXHUMAN; i++) n += joined[i]; return n; }
static const char *const drives[2][3] = { { "Hinterrad", "Vorderrad", "Allrad" }, { "rear wheel", "front wheel", "four wheel" } };
static void draw_cars_menu(void) {
    frame_box(T("Spieler und Autos", "Players and cars"), T("A einsteigen und fertig    B zurück    Steuerkreuz wählt", "A join and ready    B back    D-pad chooses"));
    for (int i = 0; i < TC_MAXHUMAN; i++) {
        const float x = i * 160, cx = x + 80;
        if (i) line(x, 66, x, 440, 2, 0xff303a48);
        char b[32];
        snprintf(b, sizeof b, "%s %d", T("Spieler", "Player"), i + 1);
        center(cx, 72, .58f, joined[i] ? colour[i] : DIM, b);
        if (!joined[i]) { center(cx, 210, .5f, pads[i].there ? fmodf(idle, 1) < .6f ? WHITE : DIM : DIM, pads[i].there ? T("A drücken", "Press A") : T("frei", "free")); continue; }
        const auto *w = &opt.who[i];
        const CarRec *c = &cars[w->car];
        float s = .5f, q = text_width(s, c->name);
        if (q > 150) s *= 150 / q;
        center(cx, 226, s, WHITE, c->name);
        snprintf(b, sizeof b, "%d PS  %d kg", (int)c->power, (int)c->mass); if (opt.lang) snprintf(b, sizeof b, "%d hp  %d kg", (int)c->power, (int)c->mass);
        center(cx, 248, .36f, PALE, b);
        center(cx, 263, .36f, PALE, drives[opt.lang][c->drive]);
        const char *name[4] = { T("Auto", "Car"), T("Lackierung", "Paint"), T("Schaltung", "Gears"), T("Fahrhilfen", "Driving aids") };
        char val[4][24];
        snprintf(val[0], 24, "%d / %d", w->car + 1, (int)base.ncar); snprintf(val[1], 24, "%d / %d", w->paint + 1, c->npaint);
        snprintf(val[2], 24, "%s", w->manual ? T("Hand", "manual") : T("Automatik", "automatic")); snprintf(val[3], 24, "%s", w->noaids ? T("aus", "off") : T("an", "on"));
        for (int k = 0; k < 4; k++) {
            const float y = 284 + k * 30;
            const int on = part[i] == k && !ready[i];
            if (on) box(x + 6, y, x + 154, y + 28, 0xc0902018, 0xc0601410);
            text(x + 12, y + 1, .3f, on ? 0xffffd0c0 : DIM, "%s", name[k]);
            center(cx, y + 10, .42f, on ? WHITE : PALE, val[k]);
        }
        if (ready[i]) { box(x + 14, 408, x + 146, 434, 0xe0208038, 0xe0104820); center(cx, 410, .5f, WHITE, T("FERTIG", "READY")); }
    }
}
#define NTRACKROW 5
static const char *const kinds[2][3] = { { "Straßenkurs", "Oval", "Geländestrecke" }, { "Road course", "Oval", "Dirt track" } };
static int kind_of(const TrackRec *t) { return t->category[0] == 'r' ? 0 : t->category[0] == 'o' ? 1 : 2; }
static const char *const skills[2][4] = { { "Anfänger", "Amateur", "Halbprofi", "Profi" }, { "rookie", "amateur", "semi-pro", "pro" } };
static void draw_track(void) {
    const TrackRec *t = &tracks[opt.track];
    char b[64], q[24];
    here = t;
    frame_box(practice ? T("Freies Training", "Practice") : T("Rennen", "Race"), T("A losfahren    B zurück    Steuerkreuz wählt", "A start    B back    D-pad chooses"));
    box(24, 78, 330, 384, 0xb0182028, 0xb00a0e14);
    map_at(177, 232, 256, 0);
    { float s = .75f, w = text_width(s, t->name); if (w > 270) s *= 270 / w; text(346, 76 + (.75f - s) * 24, s, WHITE, "%s", t->name); }
    text(346, 106, .4f, PALE, "%s, %.0f m", kinds[opt.lang][kind_of(t)], (double)t->length);
    text(346, 124, .36f, DIM, "%s", t->author);
    if (opt.best[opt.track] > 0) { clock_text(q, opt.best[opt.track]); text(346, 142, .42f, GOLD, "%s %s", T("Bestzeit", "Best lap"), q); }
    const int fits = TC_MAXCARS - njoined();
    const char *name[NTRACKROW] = { T("Art", "Kind"), T("Strecke", "Track"), T("Runden", "Laps"), T("Gegner", "Rivals"), T("Können", "Skill") };
    char val[NTRACKROW][40];
    snprintf(val[0], 40, "%s", kinds[opt.lang][kind_of(t)]); snprintf(val[1], 40, "%s", t->name); snprintf(val[2], 40, "%d", opt.laps);
    snprintf(val[3], 40, "%d", opt.rivals > fits ? fits : opt.rivals); snprintf(val[4], 40, "%s", skills[opt.lang][opt.skill]);
    for (int i = 0, n = practice ? 2 : NTRACKROW; i < n; i++) {
        const float y = 172 + i * 43;
        box(346, y, 616, y + 39, i == row ? 0xe0c02820 : 0xb0202a38, i == row ? 0xe0801410 : 0xb0101620);
        text(356, y + 2, .34f, i == row ? 0xffffd0c0 : DIM, "%s", name[i]);
        float s = .55f, w = text_width(s, val[i]);
        if (w > 220) s *= 220 / w;
        center(481, y + 14, s, i == row ? WHITE : PALE, val[i]);
    }
    snprintf(b, sizeof b, T("%d Spieler", "%d players"), njoined());
    if (njoined() == 1) snprintf(b, sizeof b, "%s", T("1 Spieler", "1 player"));
    text(30, 390, .45f, PALE, "%s", b);
}
static void season_new(void) {
    Season *q = &opt.season;
    const int races = q->races, quali = q->quali;
    memset(q, 0, sizeof *q);
    q->races = races; q->quali = quali; q->stage = !quali; q->laps = opt.laps; q->skill = opt.skill; q->humans = opt.humans;
    q->rivals = opt.rivals > TC_MAXCARS - q->humans ? TC_MAXCARS - q->humans : opt.rivals;
    for (int i = 0; i < q->humans; i++) { const auto *w = &opt.who[port_of[i]]; q->who[i].port = port_of[i]; q->who[i].car = w->car; q->who[i].paint = w->paint; }
    if (q->rivals) q->rivals = choose_rivals(q->rivals, cars[q->who[0].car].category, 0, q->robot);
    for (int i = 0; i < TC_MAXCARS; i++) q->grid[i] = i;
    dirty = 1;
}
static const char *season_name(int d, char *b) {
    const Season *q = &opt.season;
    if (d < q->rivals) snprintf(b, 32, "%.18s", robots[q->robot[d]].name); else snprintf(b, 32, "%s %d", T("Spieler", "Player"), q->who[d - q->rivals].port + 1);
    return b;
}
static uint32_t season_colour(int d) { return d < opt.season.rivals ? PALE : colour[opt.season.who[d - opt.season.rivals].port]; }
static int season_order(uint8_t *o) {                      /* by points, then by races won */
    const Season *q = &opt.season;
    const int n = q->rivals + q->humans;
    for (int i = 0; i < n; i++) {
        int k = i;
        for (; k > 0 && (q->points[o[k - 1]] < q->points[i] || (q->points[o[k - 1]] == q->points[i] && q->wins[o[k - 1]] < q->wins[i])); k--) o[k] = o[k - 1];
        o[k] = i;
    }
    return n;
}
#define NSETUP 5
static int set_races = 5, set_quali = 1;
static void draw_setup(void) {
    frame_box(T("Neue Meisterschaft", "New championship"), T("A beginnen    B zurück    Steuerkreuz wählt", "A begin    B back    D-pad chooses"));
    const int fits = TC_MAXCARS - opt.humans;
    const char *name[NSETUP] = { T("Rennen", "Races"), T("Qualifikation", "Qualifying"), T("Runden je Rennen", "Laps in each race"), T("Gegner", "Rivals"), T("Können", "Skill") };
    char val[NSETUP][24];
    snprintf(val[0], 24, "%d", set_races); snprintf(val[1], 24, "%s", set_quali ? T("3 Runden", "3 laps") : T("keine", "none")); snprintf(val[2], 24, "%d", opt.laps);
    snprintf(val[3], 24, "%d", opt.rivals > fits ? fits : opt.rivals); snprintf(val[4], 24, "%s", skills[opt.lang][opt.skill]);
    for (int i = 0; i < NSETUP; i++) {
        const float y = 84 + i * 44;
        box(60, y, 580, y + 39, i == row ? 0xe0c02820 : 0xb0202a38, i == row ? 0xe0801410 : 0xb0101620);
        text(76, y + 7, .6f, i == row ? WHITE : PALE, "%s", name[i]);
        right(564, y + 7, .6f, i == row ? WHITE : PALE, val[i]);
    }
    box(60, 312, 580, 436, 0xb0182028, 0xb00a0e14);
    for (int i = 0; i < season_tracks(); i++) text(72 + i / 5 * 168, 317 + i % 5 * 23, .36f, i < set_races ? WHITE : 0xff485058, "%d  %.20s", i + 1, tracks[season_place(i)].name);
}
static void draw_season(void) {
    const Season *q = &opt.season;
    const int over = q->at >= q->races;
    uint8_t o[TC_MAXCARS];
    char b[64], c[32];
    const int n = season_order(o);
    frame_box(T("Meisterschaft", "Championship"), over ? T("A zum Hauptmenü", "A to the main menu") : T("A losfahren    B zurück    Y neue Meisterschaft", "A start    B back    Y new championship"));
    if (over) {
        box(24, 76, 616, 150, 0xd0a07010, 0xd0503808);
        center(320, 80, .5f, 0xffffe8b0, T("MEISTER", "CHAMPION"));
        center(320, 104, 1, WHITE, season_name(o[0], c));
    } else {
        here = &tracks[season_place(q->at)];
        box(24, 76, 300, 384, 0xb0182028, 0xb00a0e14);
        snprintf(b, sizeof b, T("Rennen %d von %d", "Race %d of %d"), q->at + 1, q->races);
        text(36, 82, .5f, GOLD, "%s", b);
        { float s = .62f, w = text_width(s, here->name); if (w > 250) s *= 250 / w; text(36, 104, s, WHITE, "%s", here->name); }
        text(36, 134, .38f, PALE, "%s, %.0f m", kinds[opt.lang][kind_of(here)], (double)here->length);
        map_at(162, 254, 190, 0);
        snprintf(b, sizeof b, T("Als Nächstes: %s", "Next: %s"), q->stage ? T("Rennen", "race") : T("Qualifikation", "qualifying"));
        text(36, 356, .42f, WHITE, "%s, %d %s", b, q->stage ? q->laps : 3, q->stage && q->laps == 1 ? T("Runde", "lap") : T("Runden", "laps"));
    }
    const float x0 = over ? 120 : 316, x1 = over ? 520 : 616, y0 = over ? 160 : 76;
    box(x0, y0, x1, y0 + 34 + n * 30, 0xb0182028, 0xb00a0e14);
    text(x0 + 12, y0 + 8, .36f, DIM, "%s", T("Wertung", "Standings")); right(x1 - 66, y0 + 8, .36f, DIM, T("Siege", "Wins")); right(x1 - 10, y0 + 8, .36f, DIM, T("Punkte", "Points"));
    for (int i = 0; i < n; i++) {
        const float y = y0 + 29 + i * 30;
        const uint32_t col = season_colour(o[i]);
        text(x0 + 12, y, .5f, col, "%d", i + 1); text(x0 + 40, y, .5f, col, "%s", season_name(o[i], c));
        snprintf(b, sizeof b, "%d", q->wins[o[i]]); right(x1 - 66, y, .5f, col, b);
        snprintf(b, sizeof b, "%d", q->points[o[i]]); right(x1 - 10, y, .5f, col, b);
    }
}
#define NOPTION 4
static void draw_options(void) {
    frame_box(T("Einstellungen", "Settings"), T("Steuerkreuz oder A ändert    B zurück", "D-pad or A changes    B back"));
    const char *name[NOPTION] = { T("Sprache", "Language"), T("Musik", "Music"), T("Geräusche", "Effects"), T("Geschwindigkeit", "Speed") };
    char val[NOPTION][24];
    snprintf(val[0], 24, "%s", T("Deutsch", "English")); snprintf(val[1], 24, "%d", opt.music); snprintf(val[2], 24, "%d", opt.effects); snprintf(val[3], 24, "%s", opt.mph ? "mph" : "km/h");
    for (int i = 0; i < NOPTION; i++) {
        const float y = 100 + i * 52;
        box(100, y, 540, y + 44, i == row ? 0xe0c02820 : 0xb0202a38, i == row ? 0xe0801410 : 0xb0101620);
        text(116, y + 9, .65f, i == row ? WHITE : PALE, "%s", name[i]);
        right(524, y + 9, .65f, i == row ? WHITE : PALE, val[i]);
    }
}
static void draw_about(void) {
    frame_box(T("Über TORCS", "About TORCS"), T("B zurück", "B back"));
    static const char *const l[2][12] = { {
        "The Open Racing Car Simulator 1.3.7", "von Eric Espié, Christophe Guionneau, Bernhard Wymann,", "Christos Dimitrakakis und vielen anderen  (torcs.org)", "",
        "Strecken, Autos und Bilder: Freie Kunst Lizenz (artlibre.org),", "E. Espié, B. Wymann, A. Sumner, C. Guionneau, C. Dimitrakakis,", "D. Schellhammer, E. M. Jaeger und andere. Musik: Bernhard Wymann.", "Kollisionen: SOLID 2.0, Gino van den Bergen.", "",
        "Dreamcast-Fassung 2026: Pascal Papara, mit KallistiOS.", "Freie Software: GPL. Den Quelltext gibt es bei", "github.com/phoenixkonsole/dreamcast" }, {
        "The Open Racing Car Simulator 1.3.7", "by Eric Espié, Christophe Guionneau, Bernhard Wymann,", "Christos Dimitrakakis and many others  (torcs.org)", "",
        "Tracks, cars and pictures: Free Art License (artlibre.org),", "E. Espié, B. Wymann, A. Sumner, C. Guionneau, C. Dimitrakakis,", "D. Schellhammer, E. M. Jaeger and others. Music: Bernhard Wymann.", "Collisions: SOLID 2.0 by Gino van den Bergen.", "",
        "Dreamcast version 2026: Pascal Papara, with KallistiOS.", "Free software: GPL. The source is at", "github.com/phoenixkonsole/dreamcast" } };
    box(24, 76, 616, 432, 0xc0182028, 0xc00a0e14);
    for (int i = 0; i < 12; i++) text(40, 86 + i * 28, i ? .44f : .62f, i ? PALE : WHITE, "%s", l[opt.lang][i]);
}
static const uint8_t prize[TC_MAXCARS] = { 10, 8, 6, 5, 4, 3, 2, 1 };                   /* as in champ.xml */
static tCarElt *final_[TC_MAXCARS];                        /* the order that counts for the championship */
static int was_quali;
static int driver_of(const tCarElt *c) { return tc_setup.ngrid ? tc_setup.grid[c->index] : c->index; }
static void season_result(void) {
    Season *q = &opt.season;
    const int n = ReInfo->s->_ncars;
    was_quali = !q->stage;
    for (int i = 0; i < n; i++) {                          /* behind each other: by the best lap, or at the finish, on the way, out */
        tCarElt *c = ReInfo->s->cars[i];
        auto rank = [](const tCarElt *c) { return was_quali ? c->_bestLapTime > 0 ? (float)c->_bestLapTime : 1e9f : c->_state & (RM_CAR_STATE_DNF | RM_CAR_STATE_ELIMINATED) ? 1.0f : 0.0f; };
        int k = i;
        for (; k > 0 && rank(final_[k - 1]) > rank(c); k--) final_[k] = final_[k - 1];
        final_[k] = c;
    }
    printf("TC championship %d of %d, %s:", q->at + 1, q->races, was_quali ? "qualifying" : "race");
    for (int i = 0; i < n; i++) {
        const int d = driver_of(final_[i]);
        if (was_quali) q->grid[i] = d; else { q->points[d] += prize[i]; q->wins[d] += !i; }
        printf(" %s %d,", final_[i]->_name, q->points[d]);
    }
    printf("\n");
    if (was_quali) q->stage = 1; else { q->at++; q->stage = !q->quali; for (int i = 0; i < TC_MAXCARS; i++) q->grid[i] = i; }
    dirty = 1;
}
static void draw_result(void) {
    const tSituation *s = ReInfo->s;
    char b[24], t[24];
    hud();
    box(30, 40, 610, 440, 0xe8182234, 0xe80a0e16);
    text(50, 50, .8f, WHITE, "%s", practice ? T("Training", "Practice") : champ && was_quali ? T("Qualifikation", "Qualifying") : T("Ergebnis", "Results"));
    right(590, 58, .5f, PALE, here->name);
    text(50, 92, .38f, DIM, "%s", T("Platz  Fahrer", "Place  Driver")); if (!champ || !was_quali) right(440, 92, .38f, DIM, T("Zeit", "Time")); right(590, 92, .38f, DIM, champ && !was_quali ? T("Punkte", "Points") : T("Beste Runde", "Best lap"));
    for (int i = 0; i < s->_ncars; i++) {
        const tCarElt *c = champ ? final_[i] : s->cars[i];
        const float y = 114 + i * 34;
        const uint32_t col = c->_driverType == RM_DRV_HUMAN ? colour[port_of[c->_driverIndex - 1]] : PALE;
        text(56, y, .55f, col, "%d", i + 1); text(98, y, .55f, col, "%.18s", c->_name);
        if (champ && was_quali) t[0] = 0;
        else if (c->_state & RM_CAR_STATE_DNF) snprintf(t, sizeof t, "%s", T("ausgeschieden", "out"));
        else if (practice || c->_laps < 1) snprintf(t, sizeof t, "%d %s", c->_laps > 0 ? c->_laps - 1 : 0, T("Runden", "laps"));
        else if (i && s->cars[0]->_laps > c->_laps) snprintf(t, sizeof t, "+%d %s", s->cars[0]->_laps - c->_laps, T("Rd.", "laps"));
        else if (i) snprintf(t, sizeof t, "+%.3f", (double)c->_timeBehindLeader);
        else clock_text(t, c->_curTime);
        right(440, y, .5f, col, t);
        if (champ && !was_quali) { snprintf(b, sizeof b, "+%d", prize[i]); right(590, y, .5f, col, b); }
        else if (c->_bestLapTime > 0) { clock_text(b, c->_bestLapTime); right(590, y, .5f, col, b); }
    }
    center(320, 408, .5f, WHITE, champ ? T("A weiter", "A continue") : T("A noch einmal        B zum Menü", "A once more        B to the menu"));
}

static void go(int s) { state = s; row = 0; idle = 0; }
static int shown_car[TC_MAXHUMAN];
static void car_views(void) {                              /* the cars of the players turn in their columns */
    nviews = 0;
    for (int i = 0; i < TC_MAXHUMAN; i++) if (joined[i]) {
        const int c = opt.who[i].car;
        if (!rd_has_model(c)) {
            int used = 0;
            for (int k = 0; k < TC_MAXHUMAN; k++) used |= k != i && joined[k] && shown_car[k] == shown_car[i];
            if (!used && shown_car[i] >= 0 && shown_car[i] != c) rd_model(shown_car[i], NULL, 0, 0);
            load_model(c, 0xff);
        } else if (shown_car[i] >= 0 && shown_car[i] != c) {
            int used = 0;
            for (int k = 0; k < TC_MAXHUMAN; k++) used |= k != i && joined[k] && (shown_car[k] == shown_car[i] || opt.who[k].car == shown_car[i]);
            if (!used) rd_model(shown_car[i], NULL, 0, 0);
        }
        shown_car[i] = c;
        View *v = &views[nviews++];
        memset(v, 0, sizeof *v);
        v->mode = V_SHOW; v->slot = c; v->paint = opt.who[i].paint; v->turn = idle * .7f + i * .8f;
        v->x0 = i * 160; v->x1 = v->x0 + 160; v->y0 = 96; v->y1 = 224;
    }
}
static void menu_scenery(int on) {
    static int is;
    if (on == is) return;
    is = on;
    if (on) load_picture(&menupic, "MENU.BIN"); else { rd_picture(&title, NULL); }
    if (on && !title.mem) load_picture(&title, "TITLE.BIN");
}
static void start_race(void) {
    rd_quality = .4f;                                      /* opens up within a second or two where there is time for it */
    dirty = 1;
    autosave();
    while (saving) thd_sleep(10);
    menu_scenery(0);
    if (race_begin()) { race_end(); menu_scenery(1); snd_music(1); go(S_TITLE); demo = 0; return; }
    go(S_RACE);
}
static void to_menu(int s) { demo = 0; menu_scenery(1); snd_music(1); go(s); }
static void keep_best(void) {
    for (int i = 0; i < tc_setup.humans; i++) {
        const tCarElt *c = tc_human_car(i);
        float *b = &opt.best[here - tracks];
        if (c && c->_bestLapTime > 1 && (*b <= 0 || c->_bestLapTime < *b)) { *b = (float)c->_bestLapTime; dirty = 1; }
    }
}

static void to_cars(void) {
    go(S_CARS);
    memset(joined, 0, sizeof joined); memset(ready, 0, sizeof ready); memset(part, 0, sizeof part);
    for (int i = 0; i < TC_MAXHUMAN; i++) { shown_car[i] = -1; joined[i] = pads[i].a || pads[i].start || pads[i].y; }
}
static int keys_step(void) {                               /* 1: done */
    for (int i = 0; i < TC_MAXHUMAN; i++) { const int d = pads[i].right - pads[i].left, f = feel_of(i); if (d && f + d >= 1 && f + d <= 9) feel_set(i, f + d); }
    return any.b || any.a || any.start;
}
static void menu_step(float dt) {
    if (any.up || any.down || any.left || any.right) snd_play(FX_MENU, 150);
    if (any.a || any.start) snd_play(FX_BEEP, 160);
    const int by = any.right - any.left;
    if (any.up || any.down || any.a || any.b || any.start || by) { if (state == S_TITLE) idle = 0; }
    switch (state) {
    case S_TITLE:
        if (any.start || any.a) { go(S_MAIN); break; }
        if (idle > 45) { demo = 1; practice = champ = 0; start_race(); }
        break;
    case S_MAIN:
        row = cycle(row, any.down - any.up, NMAIN);
        if (any.b) go(S_TITLE);
        else if (any.a || any.start) {
            const int r = row;
            champ = r == 1; practice = r == 2;
            if (champ && opt.season.races) go(S_SEASON);
            else if (r < 3) to_cars();
            else go(r == 3 ? S_OPTIONS : r == 4 ? S_KEYS : S_ABOUT);
        }
        break;
    case S_CARS: {
        int all = 1, n = 0;
        for (int i = 0; i < TC_MAXHUMAN; i++) {
            Pad *p = &pads[i];
            auto *w = &opt.who[i];
            if (joined[i] && !p->there) { joined[i] = ready[i] = 0; continue; }       /* pulled out: the others need not wait */
            if (!joined[i]) { if ((p->a || p->start) && idle > .1f) joined[i] = 1; if (p->b && !njoined()) { drop_models(); go(S_MAIN); row = practice ? 2 : champ; return; } continue; }
            n++;
            if (ready[i]) { if (p->b) ready[i] = 0; }
            else {
                part[i] = cycle(part[i], p->down - p->up, 4);
                const int d = p->right - p->left;
                if (d && !(p->again && part[i] > 1)) switch (part[i]) {
                case 0: w->car = cycle(w->car, d, base.ncar); w->paint %= cars[w->car].npaint; break;
                case 1: w->paint = cycle(w->paint, d, cars[w->car].npaint); break;
                case 2: w->manual ^= 1; break;
                default: w->noaids ^= 1;
                }
                if ((p->a || p->start) && idle > .1f) ready[i] = 1;
                else if (p->b) { joined[i] = 0; if (!njoined()) { drop_models(); go(S_MAIN); row = practice ? 2 : champ; return; } }
            }
            all &= ready[i];
        }
        if (n && all) {
            opt.humans = 0;
            for (int i = 0; i < TC_MAXHUMAN; i++) if (joined[i]) port_of[opt.humans++] = i;
            drop_models();
            go(champ ? S_SETUP : S_TRACK);
            row = !champ;
        } else car_views();
        break;
    }
    case S_TRACK: {
        row = cycle(row, any.down - any.up, practice ? 2 : NTRACKROW);
        if (by) switch (row) {
        case 0: { int k = kind_of(&tracks[opt.track]), t = opt.track; k = cycle(k, by, 3); for (t = 0; kind_of(&tracks[t]) != k; ) t++; opt.track = t; break; }
        case 1: opt.track = cycle(opt.track, by, base.ntrack); break;
        case 2: opt.laps = cycle(opt.laps - 1, by, 50) + 1; break;
        case 3: { const int most = TC_MAXCARS - njoined(); opt.rivals = cycle(opt.rivals > most ? most : opt.rivals, by, most + 1); break; }
        default: opt.skill = cycle(opt.skill, by, 4);
        }
        if (any.b) { go(S_CARS); memset(ready, 0, sizeof ready); for (int i = 0; i < TC_MAXHUMAN; i++) shown_car[i] = -1; }
        else if (any.a || any.start) start_race();
        break;
    }
    case S_SETUP: {
        const int most = TC_MAXCARS - opt.humans;
        row = cycle(row, any.down - any.up, NSETUP);
        if (set_races > season_tracks()) set_races = season_tracks();
        if (by) switch (row) {
        case 0: set_races = cycle(set_races - 1, by, season_tracks()) + 1; break;
        case 1: if (!any.again) set_quali ^= 1; break;
        case 2: opt.laps = cycle(opt.laps - 1, by, 50) + 1; break;
        case 3: opt.rivals = cycle(opt.rivals > most ? most : opt.rivals, by, most + 1); break;
        default: opt.skill = cycle(opt.skill, by, 4);
        }
        if (any.b) { go(S_CARS); memset(ready, 0, sizeof ready); for (int i = 0; i < TC_MAXHUMAN; i++) shown_car[i] = -1; }
        else if (any.a || any.start) { opt.season.races = set_races; opt.season.quali = set_quali; season_new(); go(S_SEASON); }
        break;
    }
    case S_SEASON: {
        const int over = opt.season.at >= opt.season.races;
        if (over ? any.a || any.b || any.start : any.b) { if (over) { memset(&opt.season, 0, sizeof opt.season); dirty = 1; } go(S_MAIN); row = 1; }
        else if (any.y && !over) to_cars();
        else if (any.a || any.start) {                     /* the controllers may be in other sockets than when this was saved */
            Season *q = &opt.season;
            int port[TC_MAXHUMAN];
            for (int i = 0; i < q->humans; i++) port[i] = q->who[i].port;
            for (int i = 0; i < q->humans; i++) { find_pad(&port[i], port, q->humans); q->who[i].port = port[i]; }
            start_race();
        }
        break;
    }
    case S_OPTIONS:
        row = cycle(row, any.down - any.up, NOPTION);
        if (any.a || (by && !(any.again && row % 3 == 0))) {
            if (row == 0) opt.lang ^= 1; else if (row == 3) opt.mph ^= 1;
            else { uint8_t *v = row == 1 ? &opt.music : &opt.effects; *v = any.a ? cycle(*v, 1, 11) : (int)clampf(*v + by, 0, 10); }
            snd_music_vol = opt.music; snd_fx_vol = opt.effects;
        }
        if (any.b || any.start) { dirty = 1; go(S_MAIN); row = 3; }
        break;
    case S_ABOUT:
        if (any.b || any.a || any.start) { go(S_MAIN); row = 5; }
        break;
    case S_KEYS:
        if (keys_step()) { go(S_MAIN); row = 4; }
        break;
    }
    (void)dt;
}
static void race_step(float dt) {
    if (state == S_PAUSE) {
        row = cycle(row, any.down - any.up, NPAUSE);
        if (any.start || any.b || (any.a && row == 0)) {
            for (int i = 0; i < nviews; i++) { find_pad(&port_of[i], port_of, nviews); if (champ) opt.season.who[i].port = port_of[i]; }
            state = S_RACE;
            return;
        }
        if (any.a && row == 2) { state = S_PAUSEKEYS; return; }
        if (any.a) { const int r = row; keep_best(); race_end(); if (r == 1) { start_race(); } else to_menu(champ ? S_SEASON : S_TRACK), row = 1; }
        return;
    }
    if (state == S_PAUSEKEYS) { if (keys_step()) state = S_PAUSE; return; }
    if (state == S_RESULT) {
        simulate(dt);
        if (idle < 1) return;
        if (champ) { if (any.a || any.b || any.start) { race_end(); to_menu(S_SEASON); } }
        else if (any.a || any.start) { race_end(); start_race(); } else if (any.b) { race_end(); to_menu(S_TRACK); row = 1; }
        return;
    }
    simulate(dt);
    if (demo) {
        static float turn;
        if ((turn += dt) > 8) { turn = 0; static const int how[4] = { V_SIDE, V_NEAR, V_FAR, V_BUMPER }; views[0].mode = how[roll(4)]; const tCarElt *c = ReInfo->s->cars[roll(ReInfo->s->_ncars)]; if (!(c->_state & RM_CAR_STATE_NO_SIMU)) { views[0].car = c->index; views[0].yaw = c->_yaw; } }
        if (any.a || any.start || any.b || idle > 90) { race_end(); to_menu(S_TITLE); }
        return;
    }
    int out = 0;
    for (int i = 0; i < nviews; i++) {
        if (pads[port_of[i]].y) opt.who[port_of[i]].view = views[i].mode = cycle(views[i].mode, 1, NVIEW);
        views[i].back = pads[port_of[i]].back;
        out += (ReInfo->carList[views[i].car]._state & RM_CAR_STATE_NO_SIMU & ~RM_CAR_STATE_PIT) != 0 || (ReInfo->carList[views[i].car]._state & RM_CAR_STATE_FINISH);
    }
    static char said[64];
    if (strcmp(said, tc_bigmsg)) { strcpy(said, tc_bigmsg); if (!strcmp(said, "Go")) snd_play(FX_GO, 230); else if (said[0]) snd_play(FX_BEEP, 220); }
    if (out == nviews || ReInfo->s->_raceState == RM_RACE_ENDED) ended += dt;
    if (ended > 4) { keep_best(); dirty = 1; if (champ) season_result(); go(S_RESULT); return; }
    static int had;                                        /* whose controller was there: when it goes, the race waits */
    int lost = 0;
    for (int i = 0; i < nviews; i++) { const int k = 1 << port_of[i]; if (pads[port_of[i]].there) had |= k; else if (had & k) { had &= ~k; lost = 1; } }
    if (any.start || lost) { state = S_PAUSE; row = 0; }
}

#ifdef TC_TOUR
#include "dc_tour.h"
#endif

static void *game(void *) {
    setvbuf(stdout, NULL, _IOLBF, 256);
    size_t n;
    uint8_t *b;
    vid_set_mode(vid_check_cable() == CT_VGA ? DM_640x480_VGA : DM_640x480_NTSC_IL, PM_RGB565);
    if (!(b = (uint8_t *)file_load("BASE.BIN", &n)) || memcmp(b, "DCB1", 4)) fail("BASE.BIN is missing");
    memcpy(&base, b, sizeof base);
    if (rd_init(b + base.letters)) fail("no video memory");
    snd_start((const BaseFile *)b);
    b = (uint8_t *)realloc(b, base.letters);               /* letters and sounds are where they belong */
    tracks = (const TrackRec *)(b + base.tracks); cars = (const CarRec *)(b + base.cars); robots = (const RobotRec *)(b + base.robots);
    memcpy(opt.magic, "TCS1", 4);
    opt.lang = flashrom_get_region() == FLASHROM_REGION_EUROPE ? 0 : 1;
    flashrom_syscfg_t cfg;
    if (!flashrom_get_syscfg(&cfg)) opt.lang = cfg.language != FLASHROM_LANG_GERMAN;
    opt.music = 7; opt.effects = 8; opt.laps = 3; opt.rivals = 5; opt.humans = 1;
    for (int i = 0; i < TC_MAXHUMAN; i++) { static const uint8_t first[TC_MAXHUMAN] = { 0, 3, 1, 5 }; opt.who[i].car = first[i]; }
    vmu_load();
    snd_music_vol = opt.music; snd_fx_vol = opt.effects;
    if (files_init()) fail("TEXTS.BIN is missing");
    files_idle = snd_poll;
    tc_os_init();
    to_menu(S_TITLE);
    memory("at the start");
    uint64_t last = timer_us_gettime64(), mark = last, busy = 0, sim = 0;
    int frames = 0, most = 0;
    for (;;) {
        uint64_t t = timer_us_gettime64();
        float dt = clampf((t - last) / 1e6f, .001f, .1f);
        last = t;
        idle += dt;
        const int was = state;
        read_pads(dt);
        const int racing = state >= S_RACE;
        if (racing) race_step(dt); else menu_step(dt);
        uint64_t u = timer_us_gettime64();
        if (state >= S_RACE) { const int on = !stopped(); snd_race(views, on ? nviews : 0, engines, scales); } else { snd_poll(); autosave(); }
        static void (*const what[])(void) = { draw_title, draw_main, draw_cars_menu, draw_track, draw_options, draw_about, draw_setup, draw_season, draw_keys, hud, draw_pause, draw_pausekeys, draw_result };
        pvr_wait_ready();
        uint64_t d = timer_us_gettime64();
        const int scene = state >= S_RACE ? nviews : state == S_CARS ? nviews : 0;
#ifdef TC_PROF
        prof_on = 1;
#endif
        rd_frame(views, scene, stopped() ? 0 : dt, what[state]);
        uint64_t e = timer_us_gettime64();
#ifdef TC_PROF
        prof_on = 0;
#endif
        sim += u - t; busy += e - d;
        if (state == S_RACE) {
            const float ms = ((u - t) + (e - d)) / 1000.0f, goal = nviews == 1 ? 15.5f : nviews == 2 ? 24 : 31;
            rd_quality = clampf(rd_quality + (ms > goal || stat_tris > 35000 ? -.02f : ms < goal * .85f ? .006f : 0), nviews == 1 ? .35f : nviews == 2 ? .2f : .05f, 1);
        }
        if (stat_tris > most) most = stat_tris;
        if ((was != S_RACE || dt == .1f) && state == S_RACE) { mark = e; frames = most = 0; busy = sim = 0; }        /* not what loading took */
        if (++frames == 240) {
            if (state >= S_RACE) printf("TC fps %.1f sim %.1f ms draw %.1f ms corners %d held %d soft %d cars %d step %.1f quality %.2f\n", 240e6 / (double)(e - mark), sim / 240e3, busy / 240e3, most, stat_corners, stat_soft, stat_cars, tc_step * 1000, (double)rd_quality);
            mark = e; frames = most = 0; busy = sim = 0;
        }
    }
}
int main(int, char **) {                                   /* the first thread has 64 KB of stack, and the robots want more */
    kthread_attr_t a;
    memset(&a, 0, sizeof a);
    a.stack_size = 384 * 1024; a.prio = PRIO_DEFAULT; a.label = "torcs";
    kthread_t *t = thd_create_ex(&a, game, NULL);
    if (!t) fail("no memory");
    thd_join(t, NULL);
    return 0;
}
