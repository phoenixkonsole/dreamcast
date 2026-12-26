/* Redline Atlas: start, menus, controller, sound, memory card. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/stream.h>
#include <dc/sound/aica_comm.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#include <stdlib.h>
#include <string.h>
#include "render.h"
KOS_INIT_FLAGS(INIT_DEFAULT);

static void *load(const char *name, size_t *size) {
    char path[40]; snprintf(path, sizeof path, "/cd/%s", name);
    file_t f = fs_open(path, O_RDONLY); if (f < 0) { printf("RA missing %s\n", path); return NULL; }
    size_t n = fs_total(f), got = 0; char *b = memalign(32, (n + 63) & ~31);
    while (b && got < n) { ssize_t r = fs_read(f, b + got, n - got); if (r <= 0) break; got += r; }
    fs_close(f);
    if (!b || got != n) { printf("RA cannot read %s\n", path); free(b); return NULL; }
    if (size) *size = n;
    return b;
}
static void fail(const char *why) {
    printf("RA failed: %s\n", why); vid_clear(120, 20, 20); bfont_draw_str(vram_s + 640 * 220 + 60, 640, 1, why);
    for (;;) thd_sleep(1000);
}

/* ------------------------------------------------- what the player chose */
typedef struct { char magic[4]; uint8_t track, car, skin, mode, laps, time, reverse, view; struct { uint32_t id; float lap; } best[40]; } Save;
static Save opt = { .magic = { 'R', 'A', 'S', '1' }, .laps = 3 };
static int dirty, back_at = -1;                          /* back_at: the track the menus stand on */
static uint32_t name_id(int t, int rev) { uint32_t h = 2166136261u + rev; for (const char *s = track_entry(t)->name; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u; return h | 1; }
static float *best_of(int t, int rev, int make) {
    uint32_t id = name_id(t, rev);
    for (int i = 0; i < 40; i++) if (opt.best[i].id == id) return &opt.best[i].lap;
    if (make) for (int i = 0; i < 40; i++) if (!opt.best[i].id) { opt.best[i].id = id; return &opt.best[i].lap; }
    return NULL;
}
#define SAVEFILE "REDLINE.S"
static volatile int saving;
static void vmu_load(void) {
    maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD); void *b = NULL; int n = 0; vmu_pkg_t p;
    if (!vmu || vmufs_read(vmu, SAVEFILE, &b, &n) < 0 || !b) return;
    if (vmu_pkg_parse(b, n, &p) == 0 && p.data_len >= (int)sizeof opt && !memcmp(p.data, "RAS1", 4)) {
        memcpy(&opt, p.data, sizeof opt);
        if (opt.track >= catalog->ntrack) opt.track = 0;
        if (opt.car >= catalog->ncar) opt.car = 0;
        opt.mode %= NMODE; opt.time %= NTIME; opt.reverse &= 1; opt.view %= NVIEW; if (opt.laps < 1 || opt.laps > 9) opt.laps = 3;
        printf("RA saved game loaded\n");
    }
    free(b);
}
static void *vmu_write(void *arg) {
    static uint8_t icon[512]; static vmu_pkg_t p; uint8_t *b = NULL; int n = 0; maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
    if (vmu) {
        memset(&p, 0, sizeof p); strcpy(p.desc_short, "Redline"); strcpy(p.desc_long, "Redline Atlas"); strcpy(p.app_id, "REDLINEATLAS");
        p.icon_cnt = 1; p.icon_data = icon; p.data = arg; p.data_len = sizeof(Save);
        static const uint16_t pal[4] = { 0xf123, 0xffff, 0xff32, 0xf678 }; memcpy(p.icon_pal, pal, sizeof pal);
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {                 /* a rev counter */
            float d = hypotf(x - 15.5f, y - 17), a = atan2f(x - 15.5f, 17 - y); int c = d < 15 && d > 11 && fabsf(a) < 2.3f ? a > 1.1f ? 2 : 1 : fabsf((x - 15.5f) * .8f + (y - 17) * .6f) < 1.2f && d < 10 && x > 14 && y < 19 ? 2 : 0;
            if (x & 1) icon[y * 16 + x / 2] |= c; else icon[y * 16 + x / 2] = c << 4;
        }
        int r = vmu_pkg_build(&p, &b, &n); if (r >= 0) r = vmufs_write(vmu, SAVEFILE, b, n, VMUFS_OVERWRITE);
        printf("RA save: %s, %d bytes\n", r < 0 ? "failed" : "ok", n); free(b);
    }
    saving = 0; return NULL;
}
static void autosave(void) { static Save s; if (!dirty || saving) return; dirty = 0; saving = 1; s = opt; if (!thd_create(1, vmu_write, &s)) saving = 0; }

/* --------------------------------------------------------------- sound */
enum { SND_ENGINE, SND_SKID, SND_WIND, SND_CRASH, SND_BEEP, SND_GO, SND_MENU, SND_LAP, NSND };
#define SND_RATE 22050
static sfxhnd_t snd[NSND]; static int ch_engine = -1, ch_skid = -1, ch_wind = -1;
static snd_stream_hnd_t stream = SND_STREAM_INVALID; static const uint8_t *song; static uint32_t songbytes, songat; static int songvol = -1;
static void *music_cb(snd_stream_hnd_t h, int want, int *got) {
    static uint8_t b[32768] __attribute__((aligned(32))); (void)h; int n = want < (int)sizeof b ? want : (int)sizeof b;
    for (int k = 0; k < n; ) { uint32_t m = songbytes - songat; if (m > (uint32_t)(n - k)) m = n - k; memcpy(b + k, song + songat, m); k += m; songat += m; if (songat >= songbytes) songat = 0; }
    *got = n; return b;
}
static void channel(int ch, int rate, int vol) {
    if (ch < 0) return;
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
    cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = ch;
    chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL; chan->freq = rate; chan->vol = vol; chan->pan = 128;
    snd_sh4_to_aica(tmp, cmd->size);
}
static int looped(int s) { int ch = snd_sfx_chn_alloc(); sfx_play_data_t d = { .chn = ch, .idx = snd[s], .vol = 0, .pan = 128, .loop = 1, .freq = SND_RATE }; snd_sfx_play_ex(&d); return ch; }
static void sound_init(char *ui) {
    snd_stream_init(); const uint32_t *t = (const uint32_t *)(ui + 104); char *body = ui + 256 + 512 * 256 * 2;
    for (int i = 0; i < NSND; i++) if ((snd[i] = snd_sfx_load_raw_buf(body + t[2 * i], t[2 * i + 1], SND_RATE, 16, 1)) == SFXHND_INVALID) printf("RA sound %d failed\n", i);
    ch_engine = looped(SND_ENGINE); ch_skid = looped(SND_SKID); ch_wind = looped(SND_WIND);
    uint8_t *m = load("MUSIC.BIN", NULL); if (!m) return;
    uint32_t rate; memcpy(&rate, m + 4, 4); memcpy(&songbytes, m + 8, 4); song = m + 32;
    stream = snd_stream_alloc(music_cb, 16384); if (stream != SND_STREAM_INVALID) snd_stream_start_adpcm(stream, rate, 0);
}
static void sound_frame(void) {
    static const struct { uint16_t e; uint8_t s, vol; } map[] = { { E_CRASH, SND_CRASH, 230 }, { E_BEEP, SND_BEEP, 200 }, { E_GO, SND_GO, 220 }, { E_LAP, SND_LAP, 200 }, { E_OUT, SND_LAP, 170 }, { E_MENU, SND_MENU, 170 } };
    for (unsigned i = 0; i < sizeof map / sizeof *map; i++) if ((g.events & map[i].e) && !(g.attract && map[i].e != E_MENU)) snd_sfx_play(snd[map[i].s], map[i].vol, 128);
    const Car *p = &cars[0]; int on = g.state == S_GRID || g.state == S_DRIVE || g.state == S_FINISH; float v = fabsf(p->vf);
    channel(ch_engine, (int)(SND_RATE * (0.45f + 1.25f * p->rpm)), on ? 80 + (int)(p->gas * 60) : 0);
    channel(ch_skid, SND_RATE, on ? (int)(p->skid * 120) : 0);
    channel(ch_wind, (int)(SND_RATE * (0.7f + v * 0.008f)), on ? (int)clampf((v - 15) * 1.8f + (p->rough && p->ground ? v * 2 : 0), 0, 120) : 0);
    int want = g.state == S_PAUSE ? 60 : on ? 105 : 160;
    if (stream != SND_STREAM_INVALID) { if (want != songvol) snd_stream_volume(stream, songvol = want); snd_stream_poll(stream); }
}

/* ---------------------------------------------------------- controller */
static void read_input(Input *in) {
    static uint32_t old; static int sticky, stickx;
    memset(in, 0, sizeof *in);
    maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *s = dev ? (cont_state_t *)maple_dev_status(dev) : NULL;
    if (!s) { old = ~0u; return; }
    uint32_t b = s->buttons, p = b & ~old; old = b; float x = s->joyx / 128.0f;
    x = fabsf(x) < 0.1f ? 0 : (x - (x > 0 ? 0.1f : -0.1f)) / 0.9f; x *= 0.55f + 0.45f * fabsf(x);
    if (b & CONT_DPAD_LEFT) x = -1;
    if (b & CONT_DPAD_RIGHT) x = 1;
    in->steer = clampf(x, -1, 1); in->gas = s->rtrig / 255.0f; in->brake = s->ltrig / 255.0f;
    if (b & CONT_A) in->gas = 1;
    in->hand = !!(b & CONT_B); in->look = !!(b & CONT_X); in->start = !!(p & CONT_START); in->a = !!(p & CONT_A); in->b = !!(p & CONT_B); in->y = !!(p & CONT_Y);
    int sy = s->joyy < -60 ? -1 : s->joyy > 60, sx = s->joyx < -60 ? -1 : s->joyx > 60;
    in->up = (p & CONT_DPAD_UP) || (sy < 0 && sticky >= 0); in->down = (p & CONT_DPAD_DOWN) || (sy > 0 && sticky <= 0); in->left = (p & CONT_DPAD_LEFT) || (sx < 0 && stickx >= 0); in->right = (p & CONT_DPAD_RIGHT) || (sx > 0 && stickx <= 0);
    sticky = sy; stickx = sx;
}

/* ------------------------------------------------------------- loading */
static const char *loading_what = "";
static void loading(void) { center(320, 200, 1.1f, 0xffffffff, loading_what); center(320, 246, .6f, 0xffffb830, "LOADING"); }
static void show_loading(const char *what) { loading_what = what; for (int i = 0; i < 3; i++) { pvr_wait_ready(); render_frame(loading, 0, 0); if (stream != SND_STREAM_INVALID) snd_stream_poll(stream); } pvr_wait_ready(); pvr_wait_render_done(); }
static uint8_t *trackfile;
static int use_track(int n) {
    if (back_at == n && trackfile) return 1;
    show_loading(track_entry(n)->name); render_drop_track(); free(trackfile); trackfile = NULL; back_at = -1;
    size_t size; uint8_t *f = load(track_entry(n)->file, &size);
    if (!f) return 0;
    if (track_check(f, size) || render_track(f) < 0) { printf("RA track %d refused\n", n); render_drop_track(); free(f); return 0; }
    trackfile = f; back_at = n; g.track = n;
    printf("RA track %s: %d KB, %d nodes, %d blocks, %d textures, texture memory free: %d KB\n", trk->name, (int)size / 1024, nnode, (int)trk->nblock, (int)trk->ntex, (int)pvr_mem_available() / 1024);
    return 1;
}
static int use_car(int slot, int n, int skin) {
    size_t size; CarHead *h = load(car_entry(n)->file, &size);
    if (h && (size < sizeof *h || memcmp(h->magic, "RLC1", 4) || !h->nskin)) { free(h); h = NULL; }
    return render_car(slot, h, skin) == 0;
}
static uint32_t dice = 12345; static int roll(int n) { dice = dice * 1103515245 + 12345; return (dice >> 16) % n; }
/* starts a race; attract: the console drives behind the menus */
static void begin(int attract) {
    Spec s[NCAR]; int model[NCAR], skin[NCAR], n = opt.mode == M_TRIAL && !attract ? 1 : NCAR;
    dice ^= (uint32_t)timer_us_gettime64();
    pvr_wait_ready(); pvr_wait_render_done();
    for (int i = 0; i < n; i++) {
        /* rivals of about the same speed as the player's car */
        int c = i || attract == 1 ? roll(catalog->ncar) : opt.car; const CarEntry *me = car_entry(opt.car);
        for (int k = 0; k < 8 && i && fabsf(car_entry(c)->top - me->top) > 14; k++) c = roll(catalog->ncar);
        skin[i] = i ? roll(8) : opt.skin; model[i] = c; if (!use_car(i, c, skin[i])) printf("RA car %d not loaded\n", c);
        const CarEntry *e = car_entry(c); const CarHead *h = models[i].h;
        s[i] = (Spec){ e->mass, e->top, e->accel, e->grip, h ? h->half[2] * 2 : 4.4f, h ? fminf(h->half[0] * 2, 2.1f) : 1.8f };
        if (i) { s[i].top += (me->top - s[i].top) * 0.6f; s[i].accel += (me->accel - s[i].accel) * 0.6f; s[i].grip += (me->grip - s[i].grip) * 0.6f; }
    }
    g.attract = attract; g.mode = attract ? M_RACE : opt.mode; g.laps = attract ? 99 : opt.laps; g.reverse = attract ? 0 : opt.reverse; g.time = opt.time; g.car = opt.car;
    render_reset(); game_start(s, model, skin, n); g.view = attract ? V_FAR : opt.view;
    printf("RA start: %s, mode %d, %d cars, texture memory free: %d KB\n", trk->name, g.mode, n, (int)pvr_mem_available() / 1024);
}

/* --------------------------------------------------------------- menus */
#define PALE 0xffc0c8d0
#define GOLD 0xffffb830
static const char *const mode_name[] = { "RACE", "KNOCKOUT", "TIME TRIAL" }, *const mode_text[] = { "Six cars, first over the line wins", "The last car of every lap is out", "Alone against the clock and your ghost" };
static const char *const time_name[] = { "DAY", "DUSK", "NIGHT" };
static float menu_t; static int pick, menu;              /* menu: S_TITLE, S_TRACK, S_CAR, S_SETUP */
static void frame_box(const char *title, const char *help) {
    box(0, 0, 640, 66, 0xd0101620, 0x90101620); line(0, 66, 640, 66, 2, GOLD); text(32, 16, .95f, 0xffffffff, "%s", title);
    box(0, 438, 640, 480, 0x90101620, 0xe0101620); text(32, 446, .5f, PALE, "%s", help);
}
static void bar(float x, float y, const char *name, float k) { text(x, y, .5f, PALE, "%s", name); box(x + 130, y + 6, x + 300, y + 14, 0x80303840, 0x80303840); box(x + 130, y + 6, x + 130 + 170 * clampf(k, .03f, 1), y + 14, GOLD, 0xffff7020); }
static void draw_menu(void) {
    char b[40];
    if (menu == S_TITLE) {
        box(0, 96, 640, 232, 0x00101620, 0xb0101620); box(0, 232, 640, 250, 0xb0101620, 0x00101620);
        center(320, 104, 2.5f, 0xffffffff, "REDLINE"); center(320, 184, 1.1f, GOLD, "A T L A S"); line(150, 206, 218, 206, 3, 0xffff3020); line(422, 206, 490, 206, 3, 0xffff3020);
        if (fmodf(menu_t, 1.2f) < .8f) center(320, 372, .8f, 0xffffffff, "PRESS START");
        center(320, 446, .42f, PALE, "2026 Pascal Papara  -  free software, GPL v3");
    } else if (menu == S_TRACK) {
        frame_box("CHOOSE A TRACK", "A choose    B back    up and down"); box(24, 84, 340, 422, 0xb0101620, 0xb0101620); box(356, 84, 616, 422, 0xb0101620, 0xb0101620);
        int n = catalog->ntrack, top = (int)clampf(opt.track - 4, 0, n > 9 ? n - 9 : 0);
        for (int i = top; i < n && i < top + 9; i++) { float y = 94 + (i - top) * 36; if (i == opt.track) box(24, y - 2, 340, y + 32, 0xc0c03818, 0xc0802010); text(40, y + 2, .66f, i == opt.track ? 0xffffffff : PALE, "%s", track_entry(i)->name); }
        const TrackEntry *t = track_entry(opt.track); minimap(t, 486, 206, 196, 0);
        text(376, 322, .55f, 0xffffffff, "%.1f km", (double)t->length / 1000); text(376, 346, .45f, PALE, "%s", t->origin);
        float *l = best_of(opt.track, 0, 0); if (l) { clock_text(b, *l); text(376, 372, .5f, 0xff80e0a0, "BEST LAP  %s", b); }
    } else if (menu == S_CAR) {
        frame_box("CHOOSE A CAR", "A choose    B back    left and right: car    up and down: paint"); const CarEntry *c = car_entry(opt.car);
        box(0, 296, 640, 438, 0x00101620, 0xd0101620); text(32, 316, 1.2f, 0xffffffff, "%s", c->name); text(32, 366, .5f, PALE, "%.0f kg   %.0f km/h", (double)c->mass, (double)c->top * 3.6);
        text(32, 392, .45f, PALE, "%s      %d of %d", c->origin, opt.car + 1, (int)catalog->ncar);
        bar(310, 330, "TOP SPEED", (c->top - 40) / 60); bar(310, 358, "ACCELERATION", (c->accel - 3) / 8); bar(310, 386, "GRIP", (c->grip - .7f) / .6f);
    } else if (menu == S_SETUP) {
        frame_box("RACE", "A change, or start    B back"); box(110, 100, 530, 420, 0xc0101620, 0xc0101620);
        const char *name[] = { "MODE", "LAPS", "DIRECTION", "LIGHT", "START" }, *val[] = { mode_name[opt.mode], b, opt.reverse ? "REVERSE" : "FORWARD", time_name[opt.time], "" };
        sprintf(b, opt.mode == M_RACE ? "%d" : "-", opt.laps);
        for (int i = 0; i < 5; i++) { float y = 122 + i * 46 + (i == 4) * 10; if (i == pick) box(110, y - 5, 530, y + 35, 0xc0c03818, 0xc0802010); text(134, y, .72f, i == pick ? 0xffffffff : PALE, "%s", name[i]); text(506 - text_width(.72f, val[i]), y, .72f, 0xffffffff, "%s", val[i]); }
        center(320, 382, .5f, PALE, mode_text[opt.mode]);
    }
}
static void draw_results(void) {
    char b[24]; box(120, 70, 520, 420, 0xd0101620, 0xe0101620); line(120, 70, 520, 70, 3, GOLD); int p = cars[0].place;
    center(320, 82, 1.1f, 0xffffffff, g.mode == M_TRIAL ? "TIME TRIAL" : cars[0].out ? "KNOCKED OUT" : p == 1 ? "YOU WIN" : "FINISHED");
    for (int k = 1; k <= g.ncar; k++) for (int i = 0; i < g.ncar; i++) if (cars[i].place == k) {
        float y = 100 + k * 38; uint32_t c = i ? PALE : GOLD; text(146, y, .62f, c, "%d", k); text(186, y, .62f, c, "%s", i ? car_entry(cars[i].model)->name : "YOU");
        if (cars[i].out) sprintf(b, "LAP %d", cars[i].out - 1); else if (cars[i].done) clock_text(b, cars[i].finish); else strcpy(b, "...");
        text(500 - text_width(.62f, b), y, .62f, c, "%s", b);
    }
    if (cars[0].best > 0) { clock_text(b, cars[0].best); text(146, 366, .52f, 0xff80e0a0, "BEST LAP  %s%s", b, g.newbest ? "   NEW RECORD" : ""); }
    center(320, 392, .5f, PALE, "A again     B menu");
}
static const char *const pause_item[] = { "CONTINUE", "RESTART", "MENU" };
static void overlay(void) {
    if (g.attract) { draw_menu(); return; }
    if (g.state == S_FINISH && g.count > 2.2f) draw_results(); else hud();
    if (g.state == S_PAUSE) { box(200, 130, 440, 340, 0xe0101620, 0xe0101620); line(200, 130, 440, 130, 3, GOLD); center(320, 142, .9f, 0xffffffff, "PAUSE"); for (int i = 0; i < 3; i++) { float y = 196 + i * 44; if (i == pick) box(200, y - 5, 440, y + 34, 0xc0c03818, 0xc0802010); center(320, y, .72f, i == pick ? 0xffffffff : PALE, pause_item[i]); } }
}
static void to_menu(int m) { menu = m; pick = 0; menu_t = 0; if (!g.attract || back_at < 0) { if (back_at < 0 && !use_track(0)) fail("Cannot read a track from the CD"); begin(1); } g.view = V_FAR; }
static void show_car(int first) {                        /* the chosen car stands at the side of the start */
    if (first) { begin(2); g.view = V_SHOW; for (int i = 1; i < g.ncar; i++) cars[i].out = 1; }
    else { pvr_wait_ready(); pvr_wait_render_done(); use_car(0, opt.car, opt.skin); }
}
static int cycle(int v, int by, int n) { return (v + by + n) % n; }
static void menu_frame(const Input *in, float dt) {
    int go = in->a || in->start, side = in->right - in->left, down = in->down - in->up; menu_t += dt; showyaw += dt * 0.6f;
    if (go || side || down || in->b) g.events |= E_MENU;
    switch (menu) {
    case S_TITLE: if (go) menu = S_TRACK; break;
    case S_TRACK:
        opt.track = cycle(opt.track, down, catalog->ntrack);
        if (go) { if (use_track(opt.track)) { menu = S_CAR; show_car(1); } else { opt.track = 0; to_menu(S_TITLE); } } else if (in->b) menu = S_TITLE;
        break;
    case S_CAR:
        if (side) { opt.car = cycle(opt.car, side, catalog->ncar); opt.skin = 0; }
        if (down) opt.skin = cycle(opt.skin, down, models[0].h ? models[0].h->nskin : 1);
        if (side || down) show_car(0);
        if (go) { menu = S_SETUP; pick = 4; } else if (in->b) { begin(1); menu = S_TRACK; }
        break;
    case S_SETUP: {
        pick = cycle(pick, down, 5); int by = side ? side : in->a && pick < 4;
        if (by) { if (pick == 0) opt.mode = cycle(opt.mode, by, NMODE); if (pick == 1) opt.laps = cycle(opt.laps - 1, by, 9) + 1; if (pick == 2) opt.reverse ^= 1; if (pick == 3) g.time = opt.time = cycle(opt.time, by, NTIME); }
        if (in->start || (in->a && pick == 4)) { dirty = 1; show_loading(track_entry(opt.track)->name); begin(0); } else if (in->b) menu = S_CAR;
        break; }
    }
}

int main(void) {
    vid_set_mode(DM_640x480, PM_RGB565); bfont_draw_str(vram_s + 640 * 228 + 220, 640, 1, "REDLINE ATLAS"); printf("RA start\n");
    char *ui = load("UI.BIN", NULL); if (!ui || memcmp(ui, "RLU1", 4)) fail("Cannot read UI.BIN from the CD");
    catalog = load("CATALOG.BIN", NULL); if (!catalog || memcmp(catalog->magic, "RLK1", 4) || !catalog->ntrack || !catalog->ncar) fail("Cannot read CATALOG.BIN from the CD");
    if (render_init((uint8_t *)ui) < 0) fail("Not enough video memory");
    vmu_load(); sound_init(ui); free(ui); g.dir = 1; to_menu(S_TITLE);
    printf("RA ready: %d tracks, %d cars\n", (int)catalog->ntrack, (int)catalog->ncar); malloc_stats();
    uint64_t last = timer_us_gettime64(), mark = last, busy = 0, worst = 0; int frames = 0, maxq = 0, was = S_DRIVE;
    for (;;) {
        uint64_t t = timer_us_gettime64(); float dt = clampf((t - last) * 1e-6f, 0, 0.1f); last = t; Input in; read_input(&in); g.events = 0;
#ifdef RA_TOUR                                           /* make TOUR=1: shows every menu, then drives every track by itself, for pictures and measuring */
        static float tt; static int step = -1; const float len = step < 4 ? 3 : 11; tt += dt;
        if (step < 0 || tt > len) {
            tt = 0; step++; int n = catalog->ntrack; printf("RA step %d\n", step);
            if (step == 0) to_menu(S_TITLE); else if (step == 1) { menu = S_TRACK; opt.track = n - 1; } else if (step == 2) { use_track(opt.track); menu = S_CAR; opt.car = catalog->ncar - (catalog->ncar > 4 ? 2 : 1); show_car(1); } else if (step == 3) menu = S_SETUP;
            else { int k = step - 4; opt.track = n - 1 - k / 3 % n; opt.car = (k + 3) % catalog->ncar; opt.time = k % NTIME; opt.mode = k % 5 == 4 ? M_KNOCKOUT : M_RACE; opt.view = k % 7 == 6 ? V_BUMPER : V_CHASE; use_track(opt.track); begin(0); g.count = 1.5f; }
        }
        memset(&in, 0, sizeof in);
        if (step >= 4) { int s = (cars[0].seg + g.dir * (3 + (int)(cars[0].vf * .08f)) + nnode) % nnode; float e = wrap(atan2f(node[s].p[0] - cars[0].x, node[s].p[2] - cars[0].z) - cars[0].yaw); in.steer = clampf(e * 3, -1, 1); in.gas = cars[0].vf < 36 || fabsf(e) < .05f; in.brake = fabsf(e) > .35f && cars[0].vf > 22; in.hand = fabsf(e) > .25f && cars[0].vf > 18; }
#endif
        if (g.attract) { menu_frame(&in, dt); if (g.attract && g.view != V_SHOW) { Input none = { 0 }; uint32_t e = g.events; if (g.count > 1.2f && g.state == S_GRID) g.count = 1.2f; game_drive(&none, dt); g.events = e; } }
        else if (g.state == S_PAUSE) {
            pick = cycle(pick, in.down - in.up, 3); if (in.down || in.up) g.events |= E_MENU;
            if (in.start || (in.a && pick == 0)) g.state = was; else if (in.a && pick == 1) begin(0); else if (in.a) to_menu(S_SETUP), show_car(1);
        } else {
            if (in.y) { opt.view = g.view = cycle(g.view, 1, NVIEW); }
            game_drive(&in, dt);
            if (g.events & E_LAP && cars[0].best > 0) { float *b = best_of(g.track, g.reverse, 1); if (b && (!*b || cars[0].best < *b)) { *b = cars[0].best; g.newbest = 1; dirty = 1; } }
            if (g.state == S_FINISH && g.count > 2.2f) { if (in.a || in.start) begin(0); else if (in.b) { to_menu(S_SETUP); show_car(1); } }
            else if (in.start && g.state != S_FINISH) { was = g.state; g.state = S_PAUSE; pick = 0; }
        }
        sound_frame(); if (g.attract) autosave();
        uint64_t a = timer_us_gettime64(); pvr_wait_ready(); uint64_t b = timer_us_gettime64();
        render_frame(overlay, g.state == S_PAUSE ? 0 : dt, 1);
        uint64_t used = (a - t) + (timer_us_gettime64() - b); busy += used; if (used > worst) worst = used;
        if (stat_quads > maxq) maxq = stat_quads;
        if (++frames == 240) { printf("RA fps %.1f cpu %.1f ms worst %.1f quads %d v %.0f lap %d place %d\n", 240e6 / (double)(t - mark), (double)busy / 240e3, (double)worst / 1e3, maxq, (double)cars[0].vf, cars[0].lap, cars[0].place); mark = t; busy = worst = 0; frames = maxq = 0; }
    }
}
