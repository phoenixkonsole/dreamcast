/* A racing game around rk_game.h: start, menus, controller, sound, eyes, what is written on the screen, memory card.
   (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/stream.h>
#include <dc/sound/aica_comm.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#include <dc/flashrom.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "rk_game.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
static void music_poll(void);
#define W(e, d) (opt.lang ? (d) : (e))
#define GOLD 0xffffb830
#define WHITE 0xffffffff
#define GREY 0xffa8b4c0
#define NVIEW 4

void *rk_load(const char *name, size_t *size, int must) {
    char path[40]; snprintf(path, sizeof path, "/cd/%s", name); file_t f = fs_open(path, O_RDONLY); if (f < 0) { if (must) printf("RK missing %s\n", path); return NULL; }
    size_t n = fs_total(f), got = 0; char *b = memalign(32, (n + 63) & ~31);
    for (int tries = 0; b && got < n;) {
        size_t k = n - got < 131072 ? n - got : 131072; ssize_t r = f < 0 ? -1 : fs_read(f, b + got, k);
        if (r > 0) { got += r; tries = 0; music_poll(); continue; }
        if (++tries > 8) break;                             /* the drive could not read: from there once more */
        printf("RK reads %s again from %d\n", path, (int)got); if (f >= 0) fs_close(f);
        thd_sleep(50 * tries); f = fs_open(path, O_RDONLY); if (f >= 0) fs_seek(f, got, SEEK_SET);
    }
    if (f >= 0) fs_close(f); if (!b || got != n) { printf("RK cannot read %s, %d bytes\n", path, (int)n); free(b); return NULL; }
    if (size) *size = n;
    return b;
}
static void fail(const char *why) { printf("RK failed: %s\n", why); vid_clear(120, 20, 20); bfont_draw_str(vram_s + 640 * 220 + 60, 640, 1, why); for (;;) thd_sleep(1000); }

/* ------------------------------------------------- what the player chose */
typedef struct { char magic[4]; uint8_t lang, music, effects, view, track, car, skin, laps, reverse, cup, miles, steering, option[8]; struct { uint32_t id; float lap; } best[64]; uint8_t medal[16]; } Save;
static Save opt = { .magic = { 'R', 'K', 'S', '1' }, .music = 7, .effects = 10, .laps = 2 };
static const Catalog *cat; static const TrackEntry *tracks; static const CarEntry *cars_; static const CupEntry *cups; static const SongEntry *songs; static int dirty; static volatile int saving;
static uint32_t name_id(const char *s, int k) { uint32_t h = 2166136261u + k; while (*s) h = (h ^ (uint8_t)*s++) * 16777619u; return h ? h : 1; }
static float *best_of(int t, int rev, int make) {
    uint32_t id = name_id(tracks[t].name, rev); for (int i = 0; i < 64; i++) if (opt.best[i].id == id) return &opt.best[i].lap;
    if (make) for (int i = 0; i < 64; i++) if (!opt.best[i].id) { opt.best[i].id = id; return &opt.best[i].lap; }
    return NULL;
}
static void vmu_load(void) {
    maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD); void *b = NULL; int n = 0; vmu_pkg_t p; if (!vmu || vmufs_read(vmu, game_info.savefile, &b, &n) < 0 || !b) return;
    if (vmu_pkg_parse(b, n, &p) == 0 && p.data_len >= (int)sizeof opt && !memcmp(p.data, "RKS1", 4)) {
        memcpy(&opt, p.data, sizeof opt); opt.lang &= 1; if (opt.music > 10) opt.music = 10;
        if (opt.effects > 10) opt.effects = 10;
        opt.view %= NVIEW; opt.steering %= 3; if (opt.track >= cat->ntrack) opt.track = 0;
        if (opt.car >= cat->ncar) opt.car = 0;
        opt.skin &= 7; if (opt.laps < 1 || opt.laps > 20) opt.laps = 2;
        opt.reverse &= 1; if (opt.cup >= cat->ncup) opt.cup = 0;
        for (int i = 0; i < game_info.noption; i++) if (opt.option[i] >= game_info.option[i].n) opt.option[i] = 0;
        printf("RK saved game loaded\n");
    }
    free(b);
}
static void *vmu_write(void *arg) {
    static uint8_t icon[512]; static vmu_pkg_t p; uint8_t *b = NULL; int n = 0; maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
    if (vmu) {
        memset(&p, 0, sizeof p); strncpy(p.desc_short, game_info.desc, 15); strncpy(p.desc_long, game_info.desc, 31); strncpy(p.app_id, game_info.appid, 15); p.icon_cnt = 1; p.icon_data = icon; p.data = arg; p.data_len = sizeof(Save); memset(icon, 0, sizeof icon);
        static const uint16_t pal[4] = { 0xf123, 0xffff, 0xffb3, 0xf678 }; memcpy(p.icon_pal, pal, sizeof pal);
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { float d = hypotf(x - 15.5f, y - 15.5f); int c = d < 15 && d > 10 ? 1 : d < 4 ? 2 : d <= 10 && ((int)(atan2f(y - 15.5f, x - 15.5f) * 2.55f + 20) & 1) ? 3 : 0; icon[y * 16 + x / 2] |= x & 1 ? c : c << 4; }    /* a wheel */
        int r = vmu_pkg_build(&p, &b, &n); if (r >= 0) r = vmufs_write(vmu, game_info.savefile, b, n, VMUFS_OVERWRITE);
        printf("RK save: %s, %d bytes\n", r < 0 ? "failed" : "ok", n); free(b);
    }
    saving = 0; return NULL;
}
static void autosave(void) { static Save s; if (!dirty || saving) return; dirty = 0; saving = 1; s = opt; if (!thd_create(1, vmu_write, &s)) saving = 0; }

/* --------------------------------------------------------------- sound: SOUNDS.BIN and Cnn.SND, RKS1: how many, then number, place, bytes, rate */
enum { S_SKID, S_ROLL, S_WIND, S_WATER, S_HIT, S_CHECK, S_WRONG, S_LAP, S_BEST, S_BEEP, S_GO, S_MENU, S_BOOST, S_BACK, S_THING, NSND };
static sfxhnd_t snd[NSND], motor; static int rate_of[NSND], motor_rate; static float motor_base = 3500;
typedef struct { int ch, rate, last; } Loop; static Loop l_motor = { .ch = -1 }, l_skid = { .ch = -1 }, l_roll = { .ch = -1 }, l_wind = { .ch = -1 }, l_water = { .ch = -1 }, l_boost = { .ch = -1 }, l_other = { .ch = -1 };
static snd_stream_hnd_t stream = SND_STREAM_INVALID; static uint8_t *songfile; static const uint8_t *song; static uint32_t songbytes, songat; static int songvol = -1, song_now = -1;
static void *music_cb(snd_stream_hnd_t h, int want, int *got) {
    static uint8_t b[32768] __attribute__((aligned(32))); (void)h; int n = want < (int)sizeof b ? want : (int)sizeof b; *got = n; if (!song) { memset(b, 0, n); return b; }
    for (int k = 0; k < n; ) { uint32_t m = songbytes - songat; if (m > (uint32_t)(n - k)) m = n - k; memcpy(b + k, song + songat, m); k += m; songat += m; if (songat >= songbytes) songat = 0; }
    return b;
}
static void music_poll(void) { if (stream != SND_STREAM_INVALID && song) snd_stream_poll(stream); }
static void music_play(int n) {
    if (n == song_now || n < 0 || n >= (int)cat->nsong || stream == SND_STREAM_INVALID) return;
    if (song) snd_stream_stop(stream);
    song = NULL; free(songfile); song_now = -1; char b[16]; snprintf(b, sizeof b, "SONG%d.BIN", n); songfile = rk_load(b, NULL, 1); if (!songfile) return;
    uint32_t rate; memcpy(&rate, songfile + 4, 4); memcpy(&songbytes, songfile + 8, 4); if (memcmp(songfile, "RLM1", 4) || songbytes < 64) { free(songfile); songfile = NULL; return; }
    song = songfile + 32; songat = 0; song_now = n; songvol = -1; snd_stream_start_adpcm(stream, rate, 0);
}
static void channel(Loop *l, float pitch, int vol, int pan) {
    if (l->ch < 0 || (vol <= 0 && l->last <= 0)) return;
    l->last = vol; vol = (vol < 0 ? 0 : vol) * opt.effects / 10; int freq = (int)(l->rate * pitch); if (freq > 44100) freq = 44100;
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan); cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = l->ch; chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL; chan->freq = freq; chan->vol = vol > 255 ? 255 : vol; chan->pan = pan; snd_sh4_to_aica(tmp, cmd->size);
}
static void loop_set(Loop *l, sfxhnd_t s, int rate) { if (l->ch < 0) l->ch = snd_sfx_chn_alloc(); else snd_sfx_stop(l->ch); l->rate = rate; l->last = 0; if (l->ch < 0 || !s) return; sfx_play_data_t d = { .chn = l->ch, .idx = s, .vol = 0, .pan = 128, .loop = 1, .freq = rate }; snd_sfx_play_ex(&d); }
static void sounds_from(const char *name, sfxhnd_t *to, int *rate, int n) {
    size_t size; char *f = rk_load(name, &size, 0); if (!f) return;
    const uint32_t *w = (const uint32_t *)f; for (uint32_t i = 0; !memcmp(f, "RKS1", 4) && i < w[1]; i++) { const uint32_t *r = w + 2 + 4 * i; if (r[0] >= (uint32_t)n) continue; sfxhnd_t h = snd_sfx_load_raw_buf(f + r[1], r[2], r[3], 16, 1); if (h == SFXHND_INVALID) { printf("RK no room for sound %d\n", (int)r[0]); continue; } if (to[r[0]]) snd_sfx_unload(to[r[0]]); to[r[0]] = h; rate[r[0]] = r[3]; }
    free(f);
}
static void sound_init(void) {
    snd_stream_init(); sounds_from("SOUNDS.BIN", snd, rate_of, NSND); loop_set(&l_skid, snd[S_SKID], rate_of[S_SKID]); loop_set(&l_roll, snd[S_ROLL], rate_of[S_ROLL]); loop_set(&l_wind, snd[S_WIND], rate_of[S_WIND]); loop_set(&l_water, snd[S_WATER], rate_of[S_WATER]); loop_set(&l_boost, snd[S_BOOST], rate_of[S_BOOST]);
    stream = snd_stream_alloc(music_cb, 16384); printf("RK sound memory free: %d KB\n", (int)snd_mem_available() / 1024);
}
static void sound_car(int car) {
    static int had = -1; if (had == car) return;
    had = car; char b[16]; loop_set(&l_motor, 0, 0); loop_set(&l_other, 0, 0); if (motor) snd_sfx_unload(motor);
    motor = 0; snprintf(b, sizeof b, "C%02d.SND", car); sounds_from(b, &motor, &motor_rate, 1); memcpy(&motor_base, cars_[car].more, 4); if (motor_base < 100) motor_base = 3500;
    if (motor) { loop_set(&l_motor, motor, motor_rate); loop_set(&l_other, motor, motor_rate); }
}
static void play(int s, int vol) { if (snd[s]) snd_sfx_play(snd[s], vol * opt.effects / 10, 128); }
static void sound_frame(const Shown *c, int n, int on) {
    static float load_; const CarState *p = n ? c[0].car : NULL; on = on && p; if (on) load_ += (p->gas - load_) * .2f;
    channel(&l_motor, on ? p->turns > 1 ? p->turns / motor_base : .8f + p->speed * .008f : 1, on ? (int)(42 + 46 * load_) : 0, 128);
    channel(&l_skid, on ? .8f + .2f * clampf(p->speed / 20, 0, 1) : 1, on ? (int)(p->skid * 95) : 0, 128); int touch = 0; for (int i = 0; on && i < p->nwheel; i++) touch += p->wheel[i].on;
    channel(&l_roll, on ? .6f + clampf(p->speed / 40, 0, .7f) : 1, on && touch ? (int)clampf(p->speed * 2.2f, 0, 75) : 0, 128); channel(&l_wind, on ? .7f + p->speed * .006f : 1, on ? (int)clampf((p->speed - 12) * 1.5f, 0, 90) : 0, 128);
    channel(&l_water, 1, on && p->inwater > .05f ? (int)clampf(30 + p->speed * 5, 0, 130) : 0, 128); channel(&l_boost, 1, on && p->boosting > 0 ? 150 : 0, 128);
    float near = 1e9f; const CarState *o = NULL; for (int i = 1; on && i < n; i++) if (c[i].ghost <= 0) { float d = 0; for (int k = 0; k < 3; k++) d += (c[i].car->pos[k] - cam[k]) * (c[i].car->pos[k] - cam[k]); if (d < near) { near = d; o = c[i].car; } }
    near = sqrtf(near); channel(&l_other, o ? o->turns / motor_base * .94f : 1, o && near < 70 ? (int)(90 * (1 - near / 70)) : 0, 128);
    int want = (on ? 115 : 150) * opt.music / 10; if (stream != SND_STREAM_INVALID && song) { if (want != songvol) snd_stream_volume(stream, songvol = want); snd_stream_poll(stream); }
}

/* ---------------------------------------------------------- controller */
typedef struct { float steer, gas, brake; int hand, boost, look, start, a, b, x, y, up, down, left, right, back; } Input; static Input in;
static void read_pad(void) {
    static uint32_t old = ~0u; static int sticky, stickx; memset(&in, 0, sizeof in); cont_state_t all = { 0 }, *s = &all; int found = 0;
    maple_device_t *dev; for (int i = 0; (dev = maple_enum_type(i, MAPLE_FUNC_CONTROLLER)); i++) {      /* whichever socket: all count as one */
        const cont_state_t *c = (const cont_state_t *)maple_dev_status(dev); if (!c) continue;
        found = 1; all.buttons |= c->buttons; if (abs(c->joyx) > abs(all.joyx)) all.joyx = c->joyx;
        if (abs(c->joyy) > abs(all.joyy)) all.joyy = c->joyy;
        if (c->ltrig > all.ltrig) all.ltrig = c->ltrig;
        if (c->rtrig > all.rtrig) all.rtrig = c->rtrig;
    }
    if (!found) return;
    uint32_t b = s->buttons, p = b & ~old; old = b; float x = s->joyx / 128.0f; x = fabsf(x) < .1f ? 0 : (x - (x > 0 ? .1f : -.1f)) / .9f; x *= opt.steering == 1 ? .2f + .8f * fabsf(x) : opt.steering == 2 ? 1 : .55f + .45f * fabsf(x);
    if (b & CONT_DPAD_LEFT) x = -1;
    if (b & CONT_DPAD_RIGHT) x = 1;
    in.steer = clampf(x, -1, 1); in.gas = s->rtrig / 255.0f; in.brake = s->ltrig / 255.0f; if (b & CONT_A) in.gas = 1;
    in.hand = !!(b & CONT_B); in.boost = !!(b & CONT_X); in.start = !!(p & CONT_START); in.a = !!(p & CONT_A); in.b = !!(p & CONT_B); in.x = !!(p & CONT_X); in.y = !!(p & CONT_Y); int sy = s->joyy < -60 ? -1 : s->joyy > 60, sx = s->joyx < -60 ? -1 : s->joyx > 60;
    in.up = (p & CONT_DPAD_UP) || (sy < 0 && sticky >= 0); in.down = (p & CONT_DPAD_DOWN) || (sy > 0 && sticky <= 0); in.left = (p & CONT_DPAD_LEFT) || (sx < 0 && stickx >= 0); in.right = (p & CONT_DPAD_RIGHT) || (sx > 0 && stickx <= 0); in.look = !!(b & CONT_DPAD_DOWN); in.back = !!(p & CONT_DPAD_UP); sticky = sy; stickx = sx;
}

/* ------------------------------------------------------------- loading */
static Pic shot; static uint8_t *trackfile; static char *carfile; static int track_now = -1, car_now = -1, skin_now = -1, shot_now = -1; static const char *loading_what = "";
static void loading(void) { picture(&shot, 0, 0, 640, 480, WHITE); box(0, 400, 640, 480, 0, 0xe0000000); text(24, 430, .8f, WHITE, "%s", loading_what); const char *l = W("Loading", "Lädt"); text(616 - text_width(.6f, l), 436, .6f, GOLD, "%s", l); }
static void show_loading(const char *what) { loading_what = what; nshown = 0; for (int i = 0; i < 3; i++) { pvr_wait_ready(); draw_frame(loading, 0, 0); music_poll(); } }
static void shot_for(int t) { if (shot_now == t) return; shot_now = t; char b[16]; snprintf(b, sizeof b, "T%02d.PIC", t); uint8_t *f = rk_load(b, NULL, 0); pvr_wait_ready(); pvr_wait_render_done(); if (f) { const uint16_t *h = (const uint16_t *)f; pic_load(&shot, f + 32, h[2], h[3], h[4]); } else pic_free(&shot); free(f); }
static int use_track(int t) {
    if (track_now == t) return 1;
    shot_for(t); show_loading(tracks[t].name); draw_drop_track(); free(trackfile); trackfile = NULL; track_now = -1; char b[16]; uint64_t t0 = timer_ms_gettime64(); snprintf(b, sizeof b, "T%02d.TRK", t); size_t n; trackfile = rk_load(b, &n, 1); snprintf(b, sizeof b, "T%02d.TEX", t); uint8_t *x = rk_load(b, NULL, 1); int r = trackfile && x ? draw_track(trackfile, x) : -9; free(x);
    if (r) { printf("RK track %d refused: %d\n", t, r); free(trackfile); trackfile = NULL; return 0; }
    track_now = t; printf("RK track %s: %d KB, %d blocks, %d trees, texture memory free %d KB, %d ms\n", trk->name, (int)n / 1024, (int)trk->n[K_BLOCK], (int)trk->n[K_TREE], (int)pvr_mem_available() / 1024, (int)(timer_ms_gettime64() - t0)); return 1;
}
static int use_car(int c, int skin) {
    if (car_now != c) { char b[16]; pvr_wait_ready(); pvr_wait_render_done(); model[0] = NULL; free(carfile); snprintf(b, sizeof b, "C%02d.CAR", c); carfile = rk_load(b, NULL, 1); car_now = c; skin_now = -1; }
    if (skin_now != skin) { if (draw_model(0, (const uint8_t *)carfile, skin)) { car_now = -1; return 0; } skin_now = skin; }
    sound_car(c); return 1;
}
static char *others[NSLOT], other_file[NSLOT][16];
static void use_others(void) {
    for (int i = 1; i < NSLOT; i++) {
        char b[16]; int skin = game_model(i, b, sizeof b); if (skin < 0) continue;
        if (strcmp(b, other_file[i])) { free(others[i]); others[i] = NULL; model[i] = NULL; snprintf(other_file[i], 16, "%s", b); int k; for (k = 1; k < i; k++) if (!strcmp(other_file[k], b) && others[k]) break; if (k < i) { size_t n = ((const CarHead *)others[k])->bytes; if ((others[i] = memalign(32, n))) memcpy(others[i], others[k], n); } else others[i] = rk_load(b, NULL, 1); }
        if (draw_model(i, (const uint8_t *)others[i], skin)) printf("RK no room for car %d\n", i);
    }
}

/* ------------------------------------------------------------ the eye */
static float eyeF[3], eyeU[3], eyeP[3], fov = 1, turntable; static int eye_new = 1;
static float len3(float *v) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + 1e-9f; for (int k = 0; k < 3; k++) v[k] /= l; return l; }
static void eye(const CarState *c, float dt, int back) {
    float f[3], u[3], to[3], from[3]; int touch = 0; for (int i = 0; i < c->nwheel; i++) touch += c->wheel[i].on; const int in_pipe = c->m[2][2] < .55f && touch > 1, free_ = c->round;
    for (int k = 0; k < 3; k++) { f[k] = c->way[k]; u[k] = free_ ? (k == 2) : c->m[2][k]; } if (!in_pipe && !free_) { u[0] *= .35f; u[1] *= .35f; u[2] = fmaxf(u[2], 0) + .35f; }
    len3(u); if (c->speed > 6 && !free_) { float s = clampf(c->speed * .02f, 0, .45f), v = c->vel[0] * f[0] + c->vel[1] * f[1] + c->vel[2] * f[2]; if (v > 0) for (int k = 0; k < 3; k++) f[k] = f[k] * (1 - s) + c->vel[k] / c->speed * s; }
    len3(f); if (eye_new) { memcpy(eyeF, f, 12); memcpy(eyeU, u, 12); eye_new = 0; }
    float a = clampf(dt * 7, 0, 1), b = clampf(dt * (in_pipe ? 9 : 5), 0, 1); for (int k = 0; k < 3; k++) { eyeF[k] += (f[k] - eyeF[k]) * a; eyeU[k] += (u[k] - eyeU[k]) * b; } len3(eyeF); len3(eyeU);
    fov += ((1.06f - clampf(c->speed, 0, 70) * .0045f - (c->boosting > 0 ? .07f : 0)) - fov) * clampf(dt * 3, 0, 1); const float r = model[0] ? clampf(model[0]->r, 1.2f, 4.5f) : 2.4f; const int v = opt.view;
    if (v >= 2 && !back) { float at = v == 2 ? .35f : r * .75f, up = v == 2 ? r * .36f : r * .18f; for (int k = 0; k < 3; k++) { float fw = c->round ? c->way[k] : c->m[0][k], uu = c->round ? k == 2 : c->m[2][k]; from[k] = c->pos[k] + fw * at + uu * (up + (c->round ? 1 : 0)); to[k] = from[k] + fw * 10 - uu * .5f; u[k] = uu; } draw_look(from, to, u, fov); return; }
    float far = r * (v ? 3.1f : 2.15f) + 1.2f, high = r * (v ? .95f : .62f) + .35f, s = back ? -1 : 1; for (int k = 0; k < 3; k++) { from[k] = c->pos[k] - eyeF[k] * far * s + eyeU[k] * high; to[k] = c->pos[k] + eyeF[k] * 4 * s + eyeU[k] * r * .34f; }
    rkHit h; float d[3], l, o[3]; for (int k = 0; k < 3; k++) { o[k] = c->pos[k] + eyeU[k] * .7f; d[k] = from[k] - o[k]; } l = len3(d); if (rk_ray(&world, o, d, l + .3f, &h) && (h.surf & RK_KIND) != RK_OBJECT) for (int k = 0; k < 3; k++) from[k] = o[k] + d[k] * fmaxf(h.d - .3f, .6f);
    if (!in_pipe) { float g = rk_ground(&world, from[0], from[1], NULL, NULL); if (g > -1e5f && from[2] < g + .55f && c->pos[2] > g - 2) from[2] = g + .55f; }
    memcpy(eyeP, from, 12); draw_look(from, to, eyeU, fov);
}

/* -------------------------------------------------------- the menus */
enum { ST_TITLE, ST_MENU, ST_CAR, ST_TRACK, ST_SETUP, ST_OPTIONS, ST_CONTROLS, ST_ABOUT, ST_RACE, ST_PAUSE, ST_RESULT, ST_CUP, ST_CUPEND };
static int state, sel, help, cup_on = -1, cup_at, cup_points, last_points; static float blink, waited; static CarState dummy; static float wrong_t, note_t; static char note[64]; static uint32_t note_c; static int new_best;
static void clock_text(char *b, float t) { int c = (int)(t * 100 + .5f); sprintf(b, "%d:%02d.%02d", c / 6000, c / 100 % 60, c % 100); }
static void bar_title(const char *t) { box(0, 0, 640, 62, 0xc0000000, 0x50000000); text(32, 14, 1.0f, WHITE, "%s", t); box(32, 54, 32 + text_width(1, t), 57, game_info.colour, game_info.colour); }
static void hint(const char *s) { box(0, 446, 640, 480, 0x60000000, 0xc0000000); center(320, 451, .5f, GREY, s); }
static void item(float y, int on, const char *a, const char *b) {
    if (on) box(28, y - 3, 372, y + 31, 0x90000000 | (game_info.colour & 0xffffff), 0x50000000 | (game_info.colour & 0xffffff));
    text(42, y, .72f, on ? WHITE : GREY, "%s", a); if (b) text(360 - text_width(.62f, b), y + 2, .62f, on ? GOLD : GREY, "%s", b);
}
static void wrapped(float x, float y, float wide, float size, uint32_t c, const char *s) {
    char l[100]; int n = 0; l[0] = 0; while (*s) { char w[40]; int k = 0; while (*s && *s != ' ' && k < 39) w[k++] = *s++; w[k] = 0; while (*s == ' ') s++; char t[142]; snprintf(t, sizeof t, "%s%s%s", l, n ? " " : "", w); if (text_width(size, t) > wide && n) { text(x, y, size, c, "%s", l); y += 38 * size; snprintf(l, sizeof l, "%s", w); } else snprintf(l, sizeof l, "%s", t); n = 1; } if (*l) text(x, y, size, c, "%s", l);
}
static const char *w_(Words w) { return opt.lang ? w.de : w.en; }
static void gauge(float x, float y, float w, const char *n, const char *v, float k) { text(x, y, .5f, GREY, "%s", n); text(x + w - text_width(.5f, v), y, .5f, WHITE, "%s", v); box(x, y + 22, x + w, y + 27, 0x80202830, 0x80202830); box(x, y + 22, x + w * clampf(k, .02f, 1), y + 27, game_info.colour, game_info.colour); }
static void controls(void) {
    static const Words what[] = { { "Throttle", "Gas" }, { "Brake, then backward", "Bremse, dann rückwärts" }, { "Steer", "Lenken" }, { "Hand brake", "Handbremse" }, { "Boost", "Schub" }, { "Change the view", "Blick wechseln" }, { "Look back", "Zurückschauen" }, { "Back to the last place", "Zurück zur letzten Stelle" }, { "Pause", "Pause" } },
        with[] = { { "R or A", "R oder A" }, { "L", "L" }, { "Stick or cross", "Stick oder Steuerkreuz" }, { "B", "B" }, { "X", "X" }, { "Y", "Y" }, { "Cross down", "Steuerkreuz runter" }, { "Cross up", "Steuerkreuz hoch" }, { "Start", "Start" } };
    bar_title(W("Controls", "Steuerung")); for (int i = 0; i < 9; i++) { text(42, 84 + i * 34, .62f, WHITE, "%s", w_(what[i])); text(320, 84 + i * 34, .62f, GOLD, "%s", w_(with[i])); }
    wrapped(42, 396, 560, .5f, GREY, W("On its roof the stick turns the car back. How it steers: Settings.", "Auf dem Dach dreht der Stick das Auto zurück. Wie es lenkt: Einstellungen.")); hint(W("B: back", "B: zurück"));
}
static void menu_overlay(void) {
    char b[96], t[24]; const TrackEntry *e = &tracks[opt.track]; const CarEntry *c = &cars_[opt.car];
    switch (state) {
    case ST_TITLE: center(320, 60, 2.0f, WHITE, game_info.title); center(320, 132, .8f, game_info.colour, w_(game_info.sub)); if (fmodf(blink, 1) < .65f) center(320, 380, .8f, GOLD, W("Press Start", "Start drücken")); center(320, 424, .5f, WHITE, "Dreamcast Port by Pascal Papara"); hint(w_(game_info.story)); break;
    case ST_MENU: { bar_title(game_info.title); const char *m[] = { W("Race", "Rennen"), W("Cup", "Pokal"), W("Car", "Auto"), W("Settings", "Einstellungen"), W("Controls", "Steuerung"), W("About", "Über das Spiel") }; for (int i = 0; i < 6; i++) item(110 + i * 44, sel == i, m[i], i == 2 ? c->name : i == 0 ? e->name : NULL); hint(W("Up, down: select   A: choose   B: back", "Hoch, runter: auswählen   A: öffnen   B: zurück")); break; }
    case ST_CAR: bar_title(W("Choose your car", "Auto wählen")); center(320, 78, .95f, GOLD, c->name); snprintf(b, sizeof b, "%d kg", (int)c->mass); gauge(32, 350, 130, W("Weight", "Gewicht"), b, c->mass / 5000); snprintf(b, sizeof b, "%d %s", (int)c->power, W("hp", "PS")); gauge(180, 350, 130, W("Power", "Leistung"), b, c->power / 1000); snprintf(b, sizeof b, "%d km/h", (int)c->top); gauge(328, 350, 130, W("Top", "Spitze"), b, c->top / 360); snprintf(b, sizeof b, "%.1f s", (double)c->accel); gauge(476, 350, 130, "0-100", b, 2 / fmaxf(c->accel, .1f)); wrapped(32, 398, 576, .5f, GREY, c->text[opt.lang]); hint(W("Left, right: car   Up, down: colour   A: take it   B: back", "Links, rechts: Auto   Hoch, runter: Farbe   A: nehmen   B: zurück")); break;
    case ST_TRACK: {
        bar_title(W("Choose a track", "Strecke wählen")); picture(&shot, 40, 86, 600, 366, WHITE); box(40, 316, 600, 366, 0, 0xd0000000); text(54, 330, .85f, WHITE, "%s", e->name); snprintf(b, sizeof b, "%.2f km", (double)(e->length / 1000)); text(588 - text_width(.65f, b), 336, .65f, GOLD, "%s", b); wrapped(42, 374, 556, .5f, GREY, e->text[opt.lang]);
        float *l = best_of(opt.track, 0, 0); if (l && *l > 0) { clock_text(t, *l); snprintf(b, sizeof b, "%s %s", W("Best lap", "Beste Runde"), t); text(54, 94, .55f, GOLD, "%s", b); } snprintf(b, sizeof b, "%d / %d", opt.track + 1, (int)cat->ntrack); text(588 - text_width(.55f, b), 94, .55f, WHITE, "%s", b); hint(W("Left, right: track   A: go on   B: back", "Links, rechts: Strecke   A: weiter   B: zurück")); break; }
    case ST_SETUP: {
        bar_title(e->name); snprintf(b, sizeof b, "%d", opt.laps); item(96, sel == 0, W("Start", "Start"), NULL); item(136, sel == 1, W("Laps", "Runden"), b); item(176, sel == 2, W("Direction", "Richtung"), opt.reverse ? W("Backward", "Rückwärts") : W("Forward", "Vorwärts"));
        for (int i = 0; i < game_info.noption; i++) item(216 + i * 40, sel == 3 + i, w_(game_info.option[i].name), w_(game_info.option[i].choice[opt.option[i]])); hint(W("Up, down: select   Left, right: change   A: start   B: back", "Hoch, runter: auswählen   Links, rechts: ändern   A: starten   B: zurück")); break; }
    case ST_OPTIONS: bar_title(W("Settings", "Einstellungen")); item(110, sel == 0, W("Language", "Sprache"), W("English", "Deutsch")); snprintf(b, sizeof b, "%d", opt.music); item(154, sel == 1, W("Music", "Musik"), b); snprintf(b, sizeof b, "%d", opt.effects); item(198, sel == 2, W("Sound", "Geräusche"), b); item(242, sel == 3, W("Speed in", "Tempo in"), opt.miles ? "mph" : "km/h"); { static const Words v[NVIEW] = { { "Behind", "Hinten" }, { "Far behind", "Weit hinten" }, { "Driver", "Fahrer" }, { "Bumper", "Stoßstange" } }; item(286, sel == 4, W("View", "Blick"), w_(v[opt.view])); } { static const Words v[3] = { { "Normal", "Normal" }, { "Gentle", "Sanft" }, { "Quick", "Direkt" } }; item(330, sel == 5, W("Steering", "Lenkung"), w_(v[opt.steering])); } hint(W("Up, down: select   Left, right: change   B: back", "Hoch, runter: auswählen   Links, rechts: ändern   B: zurück")); break;
    case ST_CONTROLS: controls(); break;
    case ST_ABOUT: bar_title(game_info.title); wrapped(40, 90, 560, .6f, WHITE, w_(game_info.story)); wrapped(40, 160, 560, .55f, GREY, W("Dreamcast version 2026 by Pascal Papara, GPL v3. Everybody whose cars, tracks, plants and sounds are in it is named in CREDITS.TXT on this disc.", "Dreamcast-Fassung 2026 von Pascal Papara, GPL v3. Alle, deren Autos, Strecken, Pflanzen und Töne darin stecken, nennt CREDITS.TXT auf dieser Disc.")); hint(W("B: back", "B: zurück")); break;
    case ST_CUP: { bar_title(W("Cup", "Pokal")); int from = opt.cup > 6 ? opt.cup - 6 : 0; for (int i = from; i < (int)cat->ncup && i < from + 8; i++) { static const char *m[4][2] = { { "", "" }, { "Bronze", "Bronze" }, { "Silver", "Silber" }, { "Gold", "Gold" } }; item(90 + (i - from) * 42, opt.cup == i, cups[i].name[opt.lang], m[opt.medal[i & 15] & 3][opt.lang]); } float y = 96; for (uint32_t i = 0; i < cups[opt.cup].n; i++, y += 30) text(396, y, .5f, WHITE, "%d  %s", (int)i + 1, tracks[cups[opt.cup].track[i]].name); hint(W("Up, down: select   A: start   B: back", "Hoch, runter: auswählen   A: starten   B: zurück")); break; }
    case ST_CUPEND: { const CupEntry *q = &cups[cup_on < 0 ? 0 : cup_on]; bar_title(q->name[opt.lang]); center(320, 140, 1, WHITE, W("The cup is over", "Der Pokal ist zu Ende")); snprintf(b, sizeof b, "%d %s", cup_points, W("points", "Punkte")); center(320, 200, 1.4f, GOLD, b); int m = opt.medal[(cup_on < 0 ? 0 : cup_on) & 15] & 3; center(320, 280, 1, WHITE, m == 3 ? "Gold" : m == 2 ? W("Silver", "Silber") : m ? "Bronze" : W("No medal this time", "Diesmal keine Medaille")); hint(W("A: go on", "A: weiter")); break; }
    }
}
static void say(const char *s, uint32_t c) { snprintf(note, sizeof note, "%s", s); note_c = c; note_t = 1.8f; }
static void hud(void) {
    const CarState *c = nshown ? shown[0].car : &dummy; char b[64], t[24]; clock_text(t, race.laptime); text(24, 16, .9f, WHITE, "%s", t); if (race.best > 0) { clock_text(t, race.best); text(24, 50, .55f, GOLD, "%s %s", W("Best", "Beste"), t); }
    if (race.ahead < 1e8f && fabsf(race.ahead) < 100) text(24, 74, .6f, race.ahead <= 0 ? 0xff60e070 : 0xffff7060, "%+.1f", (double)race.ahead);
    snprintf(b, sizeof b, "%s %d/%d", W("Lap", "Runde"), race.lap, race.laps); text(616 - text_width(.7f, b), 16, .7f, WHITE, "%s", b); if (race.checks) { snprintf(b, sizeof b, "%d/%d", race.check, race.checks); text(616 - text_width(.55f, b), 46, .55f, GREY, "%s", b); } if (race.cars > 1) { snprintf(b, sizeof b, "%s %d/%d", W("Place", "Platz"), race.place, race.cars); text(616 - text_width(.7f, b), 70, .7f, GOLD, "%s", b); }
    if (trk) { const float s = 116, x = 24, y = 340, k = s / trk->mapsize; picture(draw_map(), x, y, x + s, y + s, 0xd0ffffff); for (int i = nshown - 1; i >= 0; i--) dot(x + s / 2 + (shown[i].car->pos[0] - trk->mapx) * k, y + s / 2 - (shown[i].car->pos[1] - trk->mapy) * k, i ? 3.5f : 5, shown[i].ghost > 0 ? 0xffb0d8ff : i ? GOLD : 0xffff4030); if (gate.on) dot(x + s / 2 + (gate.pos[0] - trk->mapx) * k, y + s / 2 - (gate.pos[1] - trk->mapy) * k, 3, 0xff40c0ff); }
    float v = c->speed * (opt.miles ? 2.237f : 3.6f), x = 552, y = 412; for (int i = 0; i < 22; i++) { float a = 2.36f + i * .1955f, on = c->rpm * 22 > i; uint32_t q = i > 18 ? 0xffff4030 : i > 15 ? GOLD : WHITE; line(x + cosf(a) * 50, y + sinf(a) * 50, x + cosf(a) * 60, y + sinf(a) * 60, 5, on ? q : 0x70404850); }
    snprintf(b, sizeof b, "%d", (int)v); center(x, y - 30, 1.1f, WHITE, b); center(x, y + 8, .42f, GREY, opt.miles ? "mph" : "km/h"); if (c->turns > 1) { snprintf(b, sizeof b, "%s", race.count > 0 ? "N" : c->gear < 0 ? "R" : c->gear == 0 ? "N" : ""); if (c->gear > 0 && race.count <= 0) snprintf(b, sizeof b, "%d", c->gear); center(x, y + 24, .62f, GOLD, b); }
    if (c->boost > 0) { box(462, 462, 616, 468, 0x80202830, 0x80202830); box(462, 462, 462 + 154 * clampf(c->boost, 0, 1), 468, 0xff50a0ff, 0xff50a0ff); } game_bar(b, sizeof b); if (*b) text(470, 330, .55f, GREY, "%s", b);
    if (race.count > 0 && race.count <= 3) { snprintf(b, sizeof b, "%d", (int)race.count + 1); center(320, 130, 2.6f, GOLD, b); } else if (note_t > 0) center(320, 120, 1.1f, note_c, note);
    if (wrong_t > 0 && fmodf(blink * 2, 1) < .6f) center(320, 180, .9f, 0xffff5040, W("Wrong place", "Falsche Stelle"));
}
static void race_overlay(void) {
    hud(); char b[80], t[24];
    if (state == ST_PAUSE) { box(0, 0, 640, 480, 0x90000000, 0xb0000000); const char *m[] = { W("Go on", "Weiter"), W("Back to last place", "Zur letzten Stelle"), W("Start again", "Neu starten"), W("Controls", "Steuerung"), W("End race", "Rennen beenden") }; if (help) controls(); else { text(42, 90, 1, WHITE, "%s", W("Pause", "Pause")); for (int i = 0; i < 5; i++) item(150 + i * 44, sel == i, m[i], NULL); hint(W("Up, down: select   A: choose   B: go on", "Hoch, runter: auswählen   A: nehmen   B: weiter")); } }
    if (state == ST_RESULT) {
        box(120, 110, 520, 390, 0xd0101820, 0xd0202c3c); center(320, 124, 1, WHITE, tracks[race.track].name); float y = 176; if (race.cars > 1) { snprintf(b, sizeof b, "%s %d", W("Place", "Platz"), race.place); center(320, y, 1.1f, GOLD, b); y += 48; } clock_text(t, race.time); snprintf(b, sizeof b, "%s  %s", W("Time", "Zeit"), t); center(320, y, .75f, WHITE, b); clock_text(t, race.best); snprintf(b, sizeof b, "%s  %s", W("Best lap", "Beste Runde"), t); center(320, y + 34, .75f, new_best ? GOLD : WHITE, b);
        if (new_best) center(320, y + 66, .6f, GOLD, W("New record", "Neuer Rekord")); if (cup_on >= 0) { snprintf(b, sizeof b, "+%d   %s %d", last_points, W("Cup", "Pokal"), cup_points); center(320, y + 98, .7f, game_info.colour, b); } hint(cup_on >= 0 ? W("A: go on", "A: weiter") : W("A: again   B: menu", "A: noch einmal   B: Menü")); }
}

/* -------------------------------------------------------------- the race */
static int begin(int t) {
    race.track = t; race.car = opt.car; race.reverse = cup_on >= 0 ? 0 : opt.reverse && tracks[t].flags & 1; race.laps = cup_on >= 0 ? tracks[t].length > 2600 ? 1 : 2 : opt.laps; for (int i = 0; i < 8; i++) race.option[i] = opt.option[i];
    if (!use_car(opt.car, opt.skin) || !use_track(t)) return 0;
    char b[16]; snprintf(b, sizeof b, "C%02d.PHY", opt.car); int r = game_load(trackfile, b); if (r) { printf("RK game refused: %d\n", r); return 0; }
    use_others(); state = ST_RACE; draw_loose(-1); eye_new = 1; new_best = 0; note_t = 0; wrong_t = 0; if (cat->nsong) music_play(t % cat->nsong); struct mallinfo m = mallinfo(); printf("RK race: %s, memory used %d KB, texture memory free %d KB\n", tracks[t].name, (int)m.uordblks / 1024, (int)pvr_mem_available() / 1024); return 1;
}
static void leave(void) { cup_on = -1; nshown = 0; state = ST_MENU; sel = 0; gate.on = 0; turntable = 0; }
static int step_menu(int n) { if (in.up) sel = (sel + n - 1) % n; if (in.down) sel = (sel + 1) % n; if (in.up || in.down) play(S_MENU, 110); return in.right - in.left; }
static void menus(void) {
    if (in.a || in.b || in.start) play(S_MENU, 150);
    int go = in.a || in.start, d;
    switch (state) {
    case ST_TITLE: if (go) { state = ST_MENU; sel = 0; } break;
    case ST_MENU: step_menu(6); if (go) { static const uint8_t to[6] = { ST_TRACK, ST_CUP, ST_CAR, ST_OPTIONS, ST_CONTROLS, ST_ABOUT }; state = to[sel]; if (state != ST_CAR) sel = 0; } else if (in.b) state = ST_TITLE; break;
    case ST_CAR: d = in.right - in.left; if (d) { opt.car = (opt.car + d + cat->ncar) % cat->ncar; use_car(opt.car, opt.skin); play(S_MENU, 110); } d = in.down - in.up; if (d) { opt.skin = (opt.skin + d + 8) & 7; use_car(opt.car, opt.skin); play(S_MENU, 110); } if (go || in.b) { state = ST_MENU; sel = 2; dirty = 1; } break;
    case ST_TRACK: d = in.right - in.left; if (d) { opt.track = (opt.track + d + cat->ntrack) % cat->ntrack; play(S_MENU, 110); } shot_for(opt.track); if (go) { state = ST_SETUP; sel = 0; } else if (in.b) { state = ST_MENU; sel = 0; } break;
    case ST_SETUP: d = step_menu(3 + game_info.noption); if (d && sel == 1) opt.laps = (opt.laps - 1 + d + 10) % 10 + 1; if (d && sel == 2 && tracks[opt.track].flags & 1) opt.reverse ^= 1; if (d && sel > 2) { int n = game_info.option[sel - 3].n; opt.option[sel - 3] = (opt.option[sel - 3] + d + n) % n; } if (go) { cup_on = -1; dirty = 1; if (!begin(opt.track)) state = ST_TRACK; } else if (in.b) state = ST_TRACK; break;
    case ST_OPTIONS: d = step_menu(6); if (in.a) d = 1; if (d) { dirty = 1; if (sel == 0) opt.lang ^= 1; if (sel == 1) opt.music = (opt.music + d + 11) % 11; if (sel == 2) opt.effects = (opt.effects + d + 11) % 11; if (sel == 3) opt.miles ^= 1; if (sel == 4) opt.view = (opt.view + d + NVIEW) % NVIEW; if (sel == 5) opt.steering = (opt.steering + d + 3) % 3; } if (in.b || in.start) { state = ST_MENU; sel = 3; } break;
    case ST_CONTROLS: if (go || in.b) { state = ST_MENU; sel = 4; } break;
    case ST_ABOUT: if (go || in.b) { state = ST_MENU; sel = 5; } break;
    case ST_CUP: d = in.down - in.up; if (d && cat->ncup) { opt.cup = (opt.cup + d + cat->ncup) % cat->ncup; play(S_MENU, 110); } if (go && cat->ncup) { cup_on = opt.cup; cup_at = 0; cup_points = 0; dirty = 1; if (!begin(cups[cup_on].track[0])) leave(); } else if (in.b) { state = ST_MENU; sel = 1; } break;
    case ST_CUPEND: if (go || in.b) leave(); break;
    }
}
static void paused(void) {
    if (help) { if (in.a || in.b || in.start) { help = 0; play(S_MENU, 150); } return; }
    step_menu(5); if (in.b || in.start || (in.a && sel == 0)) { state = ST_RACE; return; }
    if (in.a) { if (sel == 1) { game_back(); eye_new = 1; state = ST_RACE; } else if (sel == 2) { game_start(); draw_loose(-1); eye_new = 1; new_best = 0; state = ST_RACE; } else if (sel == 3) { help = 1; play(S_MENU, 150); } else leave(); }
}
static void result(void) {
    if (!in.a && !in.start && !in.b) return;
    if (cup_on < 0) { if (in.b) leave(); else { game_start(); draw_loose(-1); eye_new = 1; new_best = 0; state = ST_RACE; } return; }
    const CupEntry *q = &cups[cup_on]; if (++cup_at < (int)q->n) { if (!begin(q->track[cup_at])) leave(); return; }
    int most = q->n * 10, m = cup_points >= most * .9f ? 3 : cup_points >= most * .7f ? 2 : cup_points >= most * .5f ? 1 : 0; if (m > opt.medal[cup_on & 15]) opt.medal[cup_on & 15] = m;
    dirty = 1; nshown = 0; gate.on = 0; state = ST_CUPEND;
}
static void drive(float dt) {
    static float turn; if (opt.steering == 1) turn += clampf(in.steer - turn, -3 * dt, 3 * dt); else turn = in.steer;      /* gentle: the cross turns the wheel slowly as well */
    Drive d = { .steer = turn, .gas = in.gas, .brake = in.brake, .hand = in.hand, .boost = in.boost };
#ifdef RK_TOUR
    extern void tour_drive(Drive *d, float dt); tour_drive(&d, dt);
#endif
    if (in.back && !race.finished) { game_back(); eye_new = 1; }
    const CarState *me = nshown ? shown[0].car : NULL; if (me && me->m[2][2] < .25f && me->speed < 3) d.flip = in.steer;      /* it lies on its side or roof: the stick turns it back */
    game_step(dt, &d); int e = race.events; if (e & EV_COUNT) play(S_BEEP, 125); if (e & EV_GO) { play(S_GO, 145); say(W("Go!", "Los!"), 0xff60e070); } if (e & EV_CHECK) play(S_CHECK, 150); if (e & EV_WRONG) { play(S_WRONG, 150); wrong_t = 1.5f; } if (e & EV_BACK) play(S_BACK, 160);
    static float hit_t; hit_t -= dt; if (e & EV_HIT && hit_t <= 0) { play(S_HIT, 150); hit_t = .25f; }
    if (e & EV_LAP) { char t[24]; clock_text(t, race.last); play(e & EV_BEST ? S_BEST : S_LAP, 220); say(t, e & EV_BEST ? GOLD : WHITE); if (e & EV_BEST) { float *b = best_of(race.track, race.reverse, 1); if (b && (*b <= 0 || race.best < *b)) { *b = race.best; dirty = 1; new_best = 1; } } }
    if (e & EV_FINISH) { waited = 0; last_points = race.points; if (cup_on >= 0) cup_points += race.points; }
    if (race.finished && (waited += dt) > 1.6f && state == ST_RACE) state = ST_RESULT;
}
#ifdef RK_TOUR
#include "rk_tour.h"
#endif
int main(void) {
    printf("RK %s\n", game_info.title); vid_set_mode(DM_640x480, PM_RGB565); size_t n; cat = rk_load("CATALOG.BIN", &n, 1); uint8_t *font = rk_load("FONT.BIN", NULL, 1); if (!cat || memcmp(cat->magic, "RKG1", 4) || !font) fail("The disc cannot be read");
    tracks = (const TrackEntry *)(cat + 1); cars_ = (const CarEntry *)(tracks + cat->ntrack); cups = (const CupEntry *)(cars_ + cat->ncar); songs = (const SongEntry *)(cups + cat->ncup); (void)songs;
    if (draw_init(font)) fail("No picture memory");
    free(font); int lang; if (flashrom_get_region() >= 0) { flashrom_syscfg_t c; if (!flashrom_get_syscfg(&c)) { lang = c.language; opt.lang = lang == FLASHROM_LANG_GERMAN; } }
    for (int i = 0; i < game_info.noption; i++) opt.option[i] = game_info.option[i].start;
    vmu_load(); sound_init(); if (game_init()) fail("Data for driving are missing");
    if (!use_car(opt.car, opt.skin)) fail("No car");
    if (cat->nsong) music_play(0);
    for (int k = 0; k < 3; k++) dummy.m[k][k] = 1;
    uint64_t was = timer_us_gettime64();
    for (;;) {
        pvr_wait_ready(); uint64_t t0 = timer_us_gettime64(); float dt = clampf((t0 - was) * 1e-6f, .001f, .1f); was = t0; blink += dt; if (blink > 1000) blink = 0; note_t -= dt; wrong_t -= dt; read_pad();
#ifdef RK_TOUR
        dt = tour(dt); t0 = timer_us_gettime64();
#endif
        if (state == ST_RACE || state == ST_RESULT) { drive(dt); if (state == ST_RESULT) result(); if (state == ST_RACE && in.start && !race.finished) { state = ST_PAUSE; sel = 0; } if (in.y) { opt.view = (opt.view + 1) % NVIEW; dirty = 1; } }
        else if (state == ST_PAUSE) paused();
        else menus();
        const int racing = state == ST_RACE || state == ST_PAUSE || state == ST_RESULT; uint64_t t1 = timer_us_gettime64();
        if (racing) {
            nshown = game_cars(shown, NSLOT); if (nshown) eye(shown[0].car, state == ST_PAUSE ? 0 : dt, in.look);
            if (state != ST_PAUSE) { int hit = draw_loose(dt); if (hit) play(S_THING, 60 + (hit * 4 > 140 ? 140 : hit * 4)); }
            if (state != ST_PAUSE) for (int i = 0; i < nshown; i++) if (shown[i].ghost <= 0) draw_effects(shown[i].car, i, dt);
            if (nshown && opt.view >= 2 && !in.look) { shown[0].ghost = 0; }
            memcpy(gate.pos, race.gate, 12); gate.r = clampf(race.gate[3], 3, 14); gate.on = race.gate[3] > 0 && !race.finished;
            sound_frame(shown, nshown, state != ST_PAUSE);
        } else {
            const CarHead *h = model[0]; turntable += dt * .5f; nshown = 0; gate.on = 0; if (h && (state == ST_CAR || state == ST_MENU || state == ST_TITLE)) {
                dummy.nwheel = h->nwheel; for (int i = 0; i < 8; i++) memcpy(dummy.wheel[i].pos, h->wheel[i], 12);
                shown[0] = (Shown){ &dummy, 0, 0 }; nshown = 1; float r = fmaxf(h->r, 1.7f) * (state == ST_MENU ? 2.8f : 2.3f), side = state == ST_MENU ? .85f : 0, f[3] = { cosf(turntable) * r, sinf(turntable) * r, h->r * .55f }, to[3] = { -sinf(turntable) * -side * h->r, cosf(turntable) * -side * h->r, state == ST_CAR ? -.3f * h->r : .0f }, up[3] = { 0, 0, 1 }; draw_look(f, to, up, 1.15f); }
            sound_frame(NULL, 0, 0); autosave();
        }
        draw_frame(racing ? race_overlay : menu_overlay, state == ST_PAUSE ? 0 : dt, racing);
        static uint32_t frames, us1, us2, tris; static uint64_t since; uint64_t t2 = timer_us_gettime64(); if (racing) { static float work; work += ((t2 - t0) * .001f - work) * .1f; detail = clampf(detail + clampf((work - 29) * .003f, -.006f, .02f), 1, 2.2f); } frames++; us1 += t1 - t0; us2 += t2 - t1; tris += stat_tris; if (t2 - since > 5000000) { if (since) printf("RK %d.%d frames a second, driving %d us, drawing %d us, %d triangles, detail %d\n", (int)(frames * 10000000ull / (t2 - since)) / 10, (int)(frames * 10000000ull / (t2 - since)) % 10, (int)(us1 / frames), (int)(us2 / frames), (int)(tris / frames), (int)(detail * 100)); frames = us1 = us2 = tris = 0; since = t2; }
    }
}
