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
#include "career.h"
#include "film.h"
#include "lang.h"
#include "radio.h"
#include <dc/flashrom.h>
KOS_INIT_FLAGS(INIT_DEFAULT);

static void music_poll(void);
static void *load_if(const char *name, size_t *size, int must) {
    char path[40]; snprintf(path, sizeof path, "/cd/%s", name);
    file_t f = fs_open(path, O_RDONLY); if (f < 0) { if (must) printf("RA missing %s\n", path); return NULL; }
    size_t n = fs_total(f), got = 0; char *b = memalign(32, (n + 63) & ~31);
    while (b && got < n) { size_t k = n - got < 131072 ? n - got : 131072; ssize_t r = fs_read(f, b + got, k); if (r <= 0) break; got += r; music_poll(); }
    fs_close(f);
    if (!b || got != n) { printf("RA cannot read %s\n", path); free(b); return NULL; }
    if (size) *size = n;
    return b;
}
static void *load(const char *name, size_t *size) { return load_if(name, size, 1); }
static void fail(const char *why) {
    printf("RA failed: %s\n", why); vid_clear(120, 20, 20); bfont_draw_str(vram_s + 640 * 220 + 60, 640, 1, why);
    for (;;) thd_sleep(1000);
}

/* ------------------------------------------------- what the player chose */
typedef struct { char magic[4]; uint8_t track, car, skin, mode, laps, time, reverse, view; struct { uint32_t id; float lap; } best[40];
    uint8_t traffic, police, song, chase_car; Career career;
    uint8_t lang, novoice, nodriver, music, effects, nodials, rain, mirror; uint8_t feel, more[3]; } Save;      /* up to best[] as in the first version, RAS1; up to career RAS2; up to mirror RAS3. feel of the stick: 0 normal, 1 soft, 2 direct */
static Save opt = { .magic = { 'R', 'A', 'S', '4' }, .laps = 3, .traffic = 1, .music = 10, .effects = 10 };
static int dirty, back_at = -1;                          /* back_at: the track the menus stand on */
static uint32_t name_id(int t, int rev) { return text_id(track_entry(t)->name, rev); }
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
    if (vmu_pkg_parse(b, n, &p) == 0 && p.data_len >= (int)offsetof(Save, traffic) && !memcmp(p.data, "RAS", 3)) {
        char v = ((const char *)p.data)[3]; int size = v == '1' ? offsetof(Save, traffic) : v == '2' ? offsetof(Save, lang) : v == '3' ? offsetof(Save, feel) : sizeof opt; if (p.data_len < size) { free(b); return; }
        memcpy(&opt, p.data, size); opt.magic[3] = '4'; opt.feel %= 3; opt.lang %= NLANG; opt.novoice &= 1; opt.nodriver &= 1; opt.nodials &= 1; opt.rain &= 1; opt.mirror %= 3; if (opt.music > 10) opt.music = 10;
        if (opt.effects > 10) opt.effects = 10;
        Career *c = &opt.career; if (c->nown > NOWN) c->nown = 0;
        if (c->sel >= c->nown) c->sel = 0;
        if (c->event >= NEVENT) c->event = 0;
        for (int i = 0; i < NEVENT; i++) if (c->medal[i] > 3) c->medal[i] = 0;
        for (int i = 0; i < c->nown; i++) for (int k = 0; k < NUP; k++) if (c->own[i].up[k] > 3) c->own[i].up[k] = 3;
        opt.traffic %= 3; opt.police &= 1; if (opt.song > catalog->nsong) opt.song = 0;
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
enum { SND_ENGINE, SND_SKID, SND_WIND, SND_CRASH, SND_BEEP, SND_GO, SND_MENU, SND_LAP, SND_SIREN, SND_RADIO, SND_COIN, SND_THUD, SND_THREE, SND_TWO, SND_ONE, SND_AROUND, SND_RAIN, SND_FLAT, SND_HELI, SND_BOOM, NSND };
#define NOWNSND 12                                       /* so many are ours; the count and the surroundings come from a game or not at all */
#define SND_RATE 22050
static sfxhnd_t snd[NSND]; static int rate_of[NSND];
typedef struct { int ch; sfxhnd_t s; int rate; } Loop; static Loop l_engine = { .ch = -1 }, l_roll = { .ch = -1 }, l_skid = { .ch = -1 }, l_wind = { .ch = -1 }, l_siren = { .ch = -1 }, l_around = { .ch = -1 }, l_other = { .ch = -1 }, l_rain = { .ch = -1 }, l_heli = { .ch = -1 };
static sfxhnd_t car_snd[2]; static int car_rate[2], sound_car = -1, sound_track = -1;    /* the engine of an imported car: under load, rolling */
static snd_stream_hnd_t stream = SND_STREAM_INVALID; static uint8_t *songfile; static const uint8_t *song; static uint32_t songbytes, songat; static int songvol = -1, song_now = -1;
static void *music_cb(snd_stream_hnd_t h, int want, int *got) {
    static uint8_t b[32768] __attribute__((aligned(32))); (void)h; int n = want < (int)sizeof b ? want : (int)sizeof b;
    if (!song) { memset(b, 0, n); *got = n; return b; }
    for (int k = 0; k < n; ) { uint32_t m = songbytes - songat; if (m > (uint32_t)(n - k)) m = n - k; memcpy(b + k, song + songat, m); k += m; songat += m; if (songat >= songbytes) songat = 0; }
    *got = n; return b;
}
static void music_poll(void) { if (stream != SND_STREAM_INVALID && song) snd_stream_poll(stream); }
static void music_play(int n) {
    if (n == song_now || n < 0 || n >= (int)catalog->nsong || stream == SND_STREAM_INVALID) return;
    if (song) snd_stream_stop(stream);
    song = NULL; free(songfile); song_now = -1; songfile = load(song_entry(n)->file, NULL); if (!songfile) return;
    uint32_t rate; memcpy(&rate, songfile + 4, 4); memcpy(&songbytes, songfile + 8, 4); if (memcmp(songfile, "RLM1", 4) || songbytes < 64) { free(songfile); songfile = NULL; return; }
    song = songfile + 32; songat = 0; song_now = n; songvol = -1; snd_stream_start_adpcm(stream, rate, 0); printf("RA song %s\n", song_entry(n)->name);
}
#define NLOOP 9
static Loop *const loops[NLOOP] = { &l_engine, &l_roll, &l_skid, &l_wind, &l_siren, &l_around, &l_other, &l_rain, &l_heli };
static void film_sound(const void *data, uint32_t bytes, uint32_t rate) {
    static const uint8_t *film; if (stream == SND_STREAM_INVALID) return;
    if (song) snd_stream_stop(stream);
    if (!data && !film) return;
    song = film = data; free(songfile); songfile = NULL; song_now = -1; songat = 0; songbytes = bytes; songvol = -1; if (data) { snd_stream_start_adpcm(stream, rate, 0); snd_stream_volume(stream, 20 * opt.music); }
}
static void channel_at(Loop *l, float pitch, int vol, int pan) {
    static int last[64]; if (l->ch < 0 || (vol <= 0 && last[l->ch & 63] <= 0)) return;
    last[l->ch & 63] = vol; if (vol < 0) vol = 0;
    vol = vol * opt.effects / 10;
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
    cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = l->ch;
    chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL; chan->freq = (int)(l->rate * pitch); chan->vol = vol > 255 ? 255 : vol; chan->pan = pan;
    snd_sh4_to_aica(tmp, cmd->size);
}
static void channel(Loop *l, float pitch, int vol) { channel_at(l, pitch, vol, 128); }
static void loop_set(Loop *l, sfxhnd_t s, int rate) {     /* another sound on the same channel */
    if (l->ch < 0) l->ch = snd_sfx_chn_alloc(); else snd_sfx_stop(l->ch);
    l->s = s; l->rate = rate; if (l->ch < 0 || !s) return;
    sfx_play_data_t d = { .chn = l->ch, .idx = s, .vol = 0, .pan = 128, .loop = 1, .freq = rate }; snd_sfx_play_ex(&d);
}
/* RLS1: puts what is in the file to its place */
static void sounds_from(const char *name, sfxhnd_t *to, int *rate, int n) {
    size_t size; char *f = load_if(name, &size, 0); if (!f) return;
    uint32_t many; memcpy(&many, f + 4, 4); const SoundRec *r = (const SoundRec *)(f + 8);
    if (size > 8 && !memcmp(f, "RLS1", 4) && many < 64 && 8 + many * sizeof *r <= size) for (uint32_t i = 0; i < many; i++, r++) {
        if (r->id >= (uint32_t)n || r->at + r->bytes > size || (r->at & 31 && r->at & 3)) continue;
        sfxhnd_t h = snd_sfx_load_raw_buf(f + r->at, r->bytes, r->rate, 16, 1); if (h == SFXHND_INVALID) { printf("RA no room for sound %d\n", (int)r->id); continue; }
        if (to[r->id]) snd_sfx_unload(to[r->id]);
        to[r->id] = h; rate[r->id] = r->rate;
    }
    free(f);
}
static void sound_init(char *ui) {
    snd_stream_init(); const uint32_t *t = (const uint32_t *)(ui + 8); char *body = ui + 128 + 224 + 512 * 512 * 2;
    for (int i = 0; i < NOWNSND; i++) { rate_of[i] = SND_RATE; if ((snd[i] = snd_sfx_load_raw_buf(body + t[2 * i], t[2 * i + 1], SND_RATE, 16, 1)) == SFXHND_INVALID) { printf("RA sound %d failed\n", i); snd[i] = 0; } }
    sounds_from("SOUNDS.BIN", snd, rate_of, NSND);
    loop_set(&l_engine, snd[SND_ENGINE], SND_RATE); loop_set(&l_other, snd[SND_ENGINE], SND_RATE); loop_set(&l_skid, snd[SND_SKID], rate_of[SND_SKID]); loop_set(&l_wind, snd[SND_WIND], rate_of[SND_WIND]); loop_set(&l_siren, snd[SND_SIREN], rate_of[SND_SIREN]);
    sounds_from("RAIN.BIN", snd, rate_of, NSND); if (snd[SND_RAIN]) loop_set(&l_rain, snd[SND_RAIN], rate_of[SND_RAIN]);
    if (snd[SND_HELI]) loop_set(&l_heli, snd[SND_HELI], rate_of[SND_HELI]);
    stream = snd_stream_alloc(music_cb, 16384); printf("RA sound memory free: %d KB\n", (int)snd_mem_available() / 1024);
}
static void sound_for(int car, int track) {              /* what belongs to this car and this track; -1: ours */
    char b[24];
    if (car != sound_car) {
        sound_car = car; loop_set(&l_engine, 0, 0); if (l_roll.ch >= 0) loop_set(&l_roll, 0, 0);
        for (int i = 0; i < 2; i++) if (car_snd[i]) { snd_sfx_unload(car_snd[i]); car_snd[i] = 0; }
        if (car >= 0) { snprintf(b, sizeof b, "ENG%02d.BIN", car); sounds_from(b, car_snd, car_rate, 2); }
        if (car_snd[0]) { loop_set(&l_engine, car_snd[0], car_rate[0]); if (car_snd[1]) loop_set(&l_roll, car_snd[1], car_rate[1]); } else loop_set(&l_engine, snd[SND_ENGINE], SND_RATE);
    }
    if (track != sound_track) {
        sound_track = track; if (l_around.ch >= 0) loop_set(&l_around, 0, 0);
        if (snd[SND_AROUND]) { snd_sfx_unload(snd[SND_AROUND]); snd[SND_AROUND] = 0; }
        snprintf(b, sizeof b, "AMB%02d.BIN", track); sounds_from(b, snd, rate_of, NSND); if (snd[SND_AROUND]) loop_set(&l_around, snd[SND_AROUND], rate_of[SND_AROUND]);
    }
}
static void play(int s, int vol) { if (snd[s]) snd_sfx_play(snd[s], vol * opt.effects / 10, 128); }
/* one spoken line after the other; each comes from the main memory when its turn is */
static char *speech; static uint32_t nspeech; static sfxhnd_t voice; static float voice_left; static int voices_said;
static void speech_load(void) {
    size_t size; speech = load_if("SPEECH.BIN", &size, 0); if (!speech) return;
    memcpy(&nspeech, speech + 4, 4); const SpeechRec *r = (const SpeechRec *)(speech + 8); int bad = size < 8 || memcmp(speech, "RLV1", 4) || nspeech > 2000 || 8 + nspeech * sizeof *r > size;
    for (uint32_t i = 0; !bad && i < nspeech; i++) bad = r[i].at & 3 || r[i].at > size || r[i].bytes > size - r[i].at || r[i].bytes > 32760 || r[i].rate < 4000;
    if (bad) { free(speech); speech = NULL; nspeech = 0; }
    printf("RA %d spoken lines\n", (int)nspeech);
}
static void speak(float dt) {
    if (voice && (voice_left -= dt) > 0) return;
    if (voice) { snd_sfx_unload(voice); voice = 0; }
    int l = radio_take(), many = 0, k; if (l < 0 || !speech || opt.novoice || !opt.effects) return;
    const SpeechRec *r = (const SpeechRec *)(speech + 8), *first = NULL; for (uint32_t i = 0; i < nspeech; i++) if (r[i].line == l) { if (!many++) first = &r[i]; }
    if (!many) return;
    k = (int)((uint32_t)timer_us_gettime64() / 64 % many); voice = snd_sfx_load_raw_buf(speech + first[k].at, first[k].bytes, first[k].rate, 4, 1); if (voice == SFXHND_INVALID) { voice = 0; return; }
    voice_left = first[k].bytes * 2.0f / first[k].rate + .12f; snd_sfx_play(voice, 250 * opt.effects / 10, 128); voices_said++;
#ifdef RA_TOUR
    printf("RA says %d (%d)\n", l, k);
#endif
}
/* what several players hear: every engine from its side, else what is loudest for one of them */
static void sound_party(int on) {
    static Loop third = { .ch = -1 }, fourth = { .ch = -1 }; static Loop *const engine[NHUMAN] = { &l_engine, &l_other, &third, &fourth }; float skid = 0, wind = 0, siren = 0, wings = 0; const int n = g.party;
    for (int h = 0; h < NHUMAN; h++) {
        if (h >= n || !on) { channel(engine[h], 1, 0); continue; }
        if (engine[h]->ch < 0) loop_set(engine[h], snd[SND_ENGINE], SND_RATE);
        const Car *p = &cars[watched(h)]; const float v = fabsf(p->vf); channel_at(engine[h], (.45f + 1.25f * p->rpm) * (1 + h * .035f), (int)((80 + p->gas * 60) * (n > 2 ? .62f : .78f)), n > 2 ? h & 1 ? 200 : 56 : h ? 168 : 88);
        skid = fmaxf(skid, p->skid); wind = fmaxf(wind, clampf((v - 15) * 1.2f + (p->rough && p->ground ? v * 2 : 0), 0, 100));
        for (int i = COP; i < NCAR; i++) if (cars[i].on && cars[i].siren > 0) siren = fmaxf(siren, 1 - hypotf(cars[i].x - p->x, cars[i].z - p->z) / 220);
        if (heli.on) wings = fmaxf(wings, 1 - hypotf(hypotf(heli.x - p->x, heli.z - p->z), heli.y - p->y) / 260);
    }
    channel(&l_roll, 1, 0); channel(&l_skid, 1, on ? (int)(skid * 110) : 0); channel(&l_wind, 1, on ? (int)(wind * .7f) : 0); channel(&l_siren, 1, on ? (int)(80 * siren) : 0); channel(&l_around, 1, on ? 50 : 0); channel(&l_rain, 1, on && g.rain ? 95 : 0); channel(&l_heli, 1, on ? (int)(120 * wings) : 0);
}
static void sound_frame(void) {
    static const struct { uint16_t e; uint8_t s, vol; } map[] = { { E_CRASH, SND_CRASH, 140 }, { E_THUD, SND_THUD, 150 }, { E_GO, SND_GO, 220 }, { E_LAP, SND_LAP, 200 }, { E_OUT, SND_LAP, 170 }, { E_COP, SND_RADIO, 200 }, { E_FLAT, SND_FLAT, 220 }, { E_BOOM, SND_BOOM, 250 }, { E_COIN, SND_COIN, 200 }, { E_MENU, SND_MENU, 170 } };
    for (unsigned i = 0; i < sizeof map / sizeof *map; i++) if ((g.events & map[i].e) && !(g.attract && map[i].e != E_MENU && map[i].e != E_COIN)) play(map[i].s, map[i].vol);
    if (!g.attract && g.events & E_THREE && snd[SND_THREE]) play(SND_THREE, 230);
    if (!g.attract && g.events & E_BEEP) { int s = (int)g.count == 2 ? SND_TWO : SND_ONE; if (snd[s]) play(s, 230); else play(SND_BEEP, 200); }
    static int were; const int several = g.party && !g.attract; if (several || were) sound_party(several && (g.state == S_GRID || g.state == S_DRIVE || g.state == S_FINISH)); were = several;
    const Car *p = &cars[0]; int on = !g.attract && (g.state == S_GRID || g.state == S_DRIVE || g.state == S_FINISH); float v = fabsf(p->vf); static float load_; load_ += (p->gas - load_) * (p->gas > load_ ? .3f : .08f);
    if (!several) {
    if (car_snd[0]) {
        float pitch = 0.16f + 2.0f * p->rpm, k = car_snd[1] ? sqrtf(load_) : 1; channel(&l_engine, pitch, on ? (int)((60 + 60 * load_) * k) : 0); channel(&l_roll, pitch, on && car_snd[1] ? (int)(110 * sqrtf(1 - load_)) : 0);
    } else channel(&l_engine, 0.45f + 1.25f * p->rpm, on ? 80 + (int)(p->gas * 60) : 0);
    channel(&l_skid, 1, on ? (int)(p->skid * 120) : 0);
    channel(&l_wind, 0.7f + v * 0.008f, on ? (int)clampf((v - 15) * 1.2f + (p->rough && p->ground ? v * 2 : 0), 0, 100) : 0);
    float near = 1e9f, cop = 1e9f, rpm = 0;
    for (int i = 0; i < NCAR && on && !g.attract; i++) if (cars[i].on) { float d = hypotf(cars[i].x - p->x, cars[i].z - p->z); if (i && d < near && cars[i].role != R_CIVIL) { near = d; rpm = cars[i].rpm; } if (cars[i].siren > 0 && d < cop) cop = d; }
    channel(&l_other, 0.42f + 1.2f * rpm, near < 60 ? (int)(70 * (1 - near / 60)) : 0);
    channel(&l_siren, 1, cop < 220 ? (int)((g.mode == M_PATROL ? 55 : 130) * (1 - cop / 220)) : 0);
    channel(&l_around, 1, on && !g.attract ? 60 : 0); channel(&l_rain, 1, on && g.rain ? g.view == V_COCKPIT ? 130 : 95 : 0);
    { float d = heli.on ? hypotf(hypotf(heli.x - p->x, heli.z - p->z), heli.y - p->y) : 1e9f; channel(&l_heli, 1, on && d < 260 ? (int)(135 * (1 - d / 260)) : 0); }
    }
    int want = (g.state == S_PAUSE ? 60 : on ? voice ? 70 : 105 : 160) * opt.music / 10;
    if (stream != SND_STREAM_INVALID && song) { if (want != songvol) snd_stream_volume(stream, songvol = want); snd_stream_poll(stream); }
}

/* ---------------------------------------------------------- controller */
static Input pads[NHUMAN]; static int there[NHUMAN];     /* one for each socket */
static void read_pads(void) {
    static uint32_t old_[NHUMAN]; static int sticky_[NHUMAN], stickx_[NHUMAN];
    for (int k = 0; k < NHUMAN; k++) {
        Input *in = &pads[k]; memset(in, 0, sizeof *in); maple_device_t *dev = maple_enum_dev(k, 0); cont_state_t *s = dev && dev->info.functions & MAPLE_FUNC_CONTROLLER ? (cont_state_t *)maple_dev_status(dev) : NULL;
        there[k] = s != NULL; if (!s) { old_[k] = ~0u; continue; }
        int sticky = sticky_[k], stickx = stickx_[k]; uint32_t b = s->buttons, p = b & ~old_[k]; old_[k] = b; float x = s->joyx / 128.0f;
        x = fabsf(x) < 0.1f ? 0 : (x - (x > 0 ? 0.1f : -0.1f)) / 0.9f; x *= opt.feel == 2 ? 1 : opt.feel ? fabsf(x) : 0.55f + 0.45f * fabsf(x);
        if (b & CONT_DPAD_LEFT) x = -1;
        if (b & CONT_DPAD_RIGHT) x = 1;
        in->steer = clampf(x, -1, 1); in->gas = s->rtrig / 255.0f; in->brake = s->ltrig / 255.0f;
        if (b & CONT_A) in->gas = 1;
        in->hand = !!(b & CONT_B); in->look = !!(b & CONT_X); in->start = !!(p & CONT_START); in->a = !!(p & CONT_A); in->b = !!(p & CONT_B); in->y = !!(p & CONT_Y);
        in->lay = !!(p & CONT_DPAD_DOWN); in->call = !!(p & CONT_DPAD_UP);
        int sy = s->joyy < -60 ? -1 : s->joyy > 60, sx = s->joyx < -60 ? -1 : s->joyx > 60;
        in->up = (p & CONT_DPAD_UP) || (sy < 0 && sticky >= 0); in->down = (p & CONT_DPAD_DOWN) || (sy > 0 && sticky <= 0); in->left = (p & CONT_DPAD_LEFT) || (sx < 0 && stickx >= 0); in->right = (p & CONT_DPAD_RIGHT) || (sx > 0 && stickx <= 0);
        sticky_[k] = sy; stickx_[k] = sx;
    }
}
#ifdef RA_TOUR                                           /* fingers for the way through the menus of several players */
static float press_t = -1; static int press_n;
static void tour_press(float dt) {
    static const struct { uint8_t pad, key; } press[] = { { 0, 'd' }, { 1, 'd' }, { 0, 'a' }, { 0, 'a' }, { 0, 'a' }, { 1, 'a' }, { 1, 'u' }, { 1, 'r' }, { 0, 'l' }, { 0, 'y' }, { 2, 'a' }, { 2, 'b' }, { 0, 'a' }, { 0, 's' }, { 1, 's' }, { 1, 's' }, { 0, 'd' }, { 0, 'd' }, { 1, 'r' }, { 0, 's' } };
    if (press_t < 0) return;
    for (int k = 0; k < NHUMAN; k++) { memset(&pads[k], 0, sizeof *pads); there[k] = k < 3; }
    if ((press_t += dt) < .4f || press_n >= (int)(sizeof press / sizeof *press)) return;
    press_t = 0; Input *p = &pads[press[press_n].pad]; switch (press[press_n++].key) { case 'a': p->a = 1; break; case 'b': p->b = 1; break; case 'y': p->y = 1; break; case 's': p->start = 1; break; case 'u': p->up = 1; break; case 'd': p->down = 1; break; case 'l': p->left = 1; break; default: p->right = 1; }
}
#endif
static void read_input(Input *in) {                      /* one player may take any of them */
    read_pads(); memset(in, 0, sizeof *in);
#ifdef RA_TOUR
    tour_press(1 / 60.0f);
#endif

    for (int k = 0; k < NHUMAN; k++) {
        const Input *p = &pads[k]; if (fabsf(p->steer) > fabsf(in->steer)) in->steer = p->steer;
        in->gas = fmaxf(in->gas, p->gas); in->brake = fmaxf(in->brake, p->brake); in->hand |= p->hand; in->look |= p->look; in->start |= p->start; in->a |= p->a; in->b |= p->b; in->y |= p->y; in->up |= p->up; in->down |= p->down; in->left |= p->left; in->right |= p->right; in->lay |= p->lay; in->call |= p->call;
    }
}

/* ------------------------------------------------------------- loading */
static const char *loading_what = "";
static Pic title;
static void loading(void) { if (carpic[P_PHOTO].mem) { picture(&carpic[P_PHOTO], 0, 0, 640, 480, 0xffffffff); box(0, 380, 640, 480, 0x00000000, 0xe0000000); text(24, 420, .8f, 0xffffffff, "%s", loading_what); text(616 - text_width(.6f, "LOADING"), 426, .6f, 0xffffb830, "LOADING"); return; } center(320, 200, 1.1f, 0xffffffff, loading_what); center(320, 246, .6f, 0xffffb830, "LOADING"); }
static void show_loading(const char *what) { loading_what = what; for (int i = 0; i < 3; i++) { pvr_wait_ready(); render_frame(loading, 0, 0); music_poll(); } pvr_wait_ready(); pvr_wait_render_done(); }
static void show_title(void) { picture(&title, 0, 0, 640, 480, 0xffffffff); }
static char *card; static const char *sheet[NLANG];       /* SHOWnn.BIN of the car: the file stays for its data sheet */
static int pics_from(char *f, size_t size, Pic *to, int n) {
    const PicHead *h = (const PicHead *)f; const PicRec *r = (const PicRec *)(h + 1); if (size < sizeof *h || memcmp(h->magic, "RLP1", 4) || h->npic > 16 || sizeof *h + h->npic * sizeof *r > size || h->text > size || h->textbytes > size - h->text || (h->textbytes && f[h->text + h->textbytes - 1])) return -1;
    for (int i = 0; i < n; i++) {
        if (i >= (int)h->npic || !r[i].side) { pic_free(&to[i]); continue; }
        uint32_t s = r[i].side, need = (r[i].kind & 3) == 2 ? s * s * 2 : 2048 + s * s / 4; if (s < 8 || s > 512 || s & (s - 1) || r[i].kind > 6 || r[i].at & 31 || r[i].at > size || need > size - r[i].at || pic_load(&to[i], f + r[i].at, s, r[i].kind)) pic_free(&to[i]);
    }
    return 0;
}
static int shown_car = -1, flight_now; static float *flights_; static uint32_t nflight; static const float *flight_pts[12]; static int flight_n[12]; static float flight_s[12];
static void show_for(int car) {                          /* photo, dashboard and data sheet of this car */
    if (car == shown_car) return;
    char b[24]; size_t size; shown_car = car; pvr_wait_ready(); pvr_wait_render_done(); free(card); sheet[0] = sheet[1] = NULL; snprintf(b, sizeof b, "SHOW%02d.BIN", car); card = car < 0 ? NULL : load_if(b, &size, 0);
    if (!card || pics_from(card, size, carpic, NCARPIC)) { for (int i = 0; i < NCARPIC; i++) pic_free(&carpic[i]); free(card); card = NULL; return; }
    const PicHead *h = (const PicHead *)card; highest = h->revs; const char *t = card + h->text, *e = t + h->textbytes; if (t < e && *t) { sheet[0] = t; t += strlen(t) + 1; sheet[1] = t < e && *t ? t : sheet[0]; }
}
static void flights_for(int track) {                     /* of the camera before the start */
    char b[24]; size_t size; snprintf(b, sizeof b, "CAM%02d.BIN", track); free(flights_); nflight = 0; flights_ = load_if(b, &size, 0); if (!flights_) return;
    const uint32_t *w = (const uint32_t *)flights_; size_t at; if (size < 8 || memcmp(w, "RLK1", 4) || w[1] > 12 || (at = 8 + 8 * w[1]) > size) return;
    for (uint32_t i = 0; i < w[1]; i++) { uint32_t n = w[2 + 2 * i]; if (n < 2 || n > 5000 || at + n * 24 > size) return; flight_n[i] = n; flight_s[i] = clampf(((const float *)flights_)[3 + 2 * i], 1, 12); flight_pts[i] = (const float *)((const char *)flights_ + at); at += n * 24; nflight = i + 1; }
}
static uint8_t *trackfile;
static int use_track(int n) {
    if (back_at == n && trackfile) return 1;
    show_loading(track_entry(n)->name); render_drop_track(); free(trackfile); trackfile = NULL; back_at = -1;
    size_t size; uint8_t *f = load(track_entry(n)->file, &size);
    if (!f) return 0;
    if (track_check(f, size) || render_track(f) < 0) { printf("RA track %d refused\n", n); render_drop_track(); free(f); return 0; }
    trackfile = f; back_at = n; g.track = n; flights_for(n);
    { char b[24]; size_t k; snprintf(b, sizeof b, "SKY%02d.BIN", n); char *s = load_if(b, &k, 0); if (!s || pics_from(s, k, skypic, NSKY)) for (int i = 0; i < NSKY; i++) pic_free(&skypic[i]); free(s); }
    printf("RA track %s: %d KB, %d nodes, %d blocks, %d textures, texture memory free: %d KB\n", trk->name, (int)size / 1024, nnode, (int)trk->nblock, (int)trk->ntex, (int)pvr_mem_available() / 1024);
    return 1;
}
static const CarEntry *held[NCAR]; static int held_skin[NCAR];        /* what the slots hold already */
static int use_model(int slot, const CarEntry *e, int skin) {
    if (held[slot] == e && held_skin[slot] == skin && models[slot].h) return 1;
    size_t size; CarHead *h = load(e->file, &size); held[slot] = NULL;
    if (h && (size < sizeof *h || memcmp(h->magic, "RLC3", 4) || !h->nskin)) { free(h); h = NULL; }
    if (render_car(slot, h, skin)) return 0;
    held[slot] = e; held_skin[slot] = skin; return 1;
}
static uint32_t dice = 12345; static int roll(int n) { dice = dice * 1103515245 + 12345; return (dice >> 16) % n; }
static int book = -1; static Event ev; static Spec my_spec; static int won, medal, paid;       /* book: the event of the Road Book that is driven */
static const Owned *my_car(int *n) {                     /* the car chosen in the garage; n: its place in the catalogue */
    const Career *c = &opt.career; *n = -1; if (!c->nown) return NULL;
    for (int k = 0; k < c->nown; k++) { int o = (c->sel + k) % c->nown; for (int i = 0; i < (int)catalog->ncar; i++) if (text_id(car_entry(i)->name, 0) == c->own[o].id) { *n = i; return &c->own[o]; } }
    return NULL;                                         /* none of them is on this disc */
}
static Spec spec_of(const CarEntry *e, int slot) { const CarHead *h = models[slot].h; return (Spec){ e->mass, e->top, e->accel, e->grip, h ? h->half[2] * 2 : 4.4f, h ? fminf(h->half[0] * 2, 2.6f) : 1.8f, h ? &h->phys : NULL }; }
static int flying; static float fly_t;
/* several players before one screen */
static struct { int in[NHUMAN], ready[NHUMAN], role[NHUMAN], car[NHUMAN], skin[NHUMAN], view[NHUMAN], mode, rivals; int n, port[NHUMAN]; } crew = { .rivals = 2 };
static int together;                                     /* the menus and the race are for several */
static const CarEntry *crew_entry(int k) { int n = crew.role[k] == R_COP ? catalog->npolice : 0; return n ? police_entry(crew.car[k] % n) : car_entry(crew.car[k] % catalog->ncar); }
static int crew_count(int *police) { int n = 0, p = 0; for (int k = 0; k < NHUMAN; k++) if (crew.in[k]) { n++; p += crew.role[k] == R_COP; } if (police) *police = p; return n; }
static void begin_party(void) {
    static Spec s[NCAR]; static int model[NCAR], skin[NCAR]; int police, n = 0; crew_count(&police); dice ^= (uint32_t)timer_us_gettime64(); memset(s, 0, sizeof s); memset(g.who, 0, sizeof g.who); pvr_wait_ready(); pvr_wait_render_done();
    for (int k = 0; k < NHUMAN; k++) if (crew.in[k]) { crew.port[n] = k; g.who[n].role = crew.role[k]; g.who[n].view = crew.view[k]; n++; }
    crew.n = n; int racers = n - police, all = racers + (crew.rivals ? crew.rivals : racers ? 0 : 2); if (all > NRACER) all = NRACER;      /* the police needs somebody */
    g.party = n; g.attract = 0; g.mode = police ? M_RACE : crew.mode; g.laps = opt.laps; g.reverse = opt.reverse; g.time = opt.time; g.rain = opt.rain; g.traffic = opt.traffic; g.police = opt.police && !police; g.level = 0; book = -1;
    float top = 0, accel = 0, grip = 0; int many = 0;
    for (int h = 0; h < n; h++) { const int i = party_car(h), k = crew.port[h]; const CarEntry *e = crew_entry(k); model[i] = crew.role[k] == R_COP ? 0 : crew.car[k] % catalog->ncar; skin[i] = crew.role[k] == R_COP && catalog->npolice ? 0 : crew.skin[k]; if (!use_model(i, e, skin[i])) printf("RA car %s not loaded\n", e->file); s[i] = spec_of(e, i); if (crew.role[k] == R_RACER) { top += s[i].top; accel += s[i].accel; grip += s[i].grip; many++; } }
    if (many) { top /= many; accel /= many; grip /= many; }
    for (int i = racers; i < all; i++) {                 /* rivals of about their speed */
        int c = roll(catalog->ncar); for (int k = 0; k < 8 && many && fabsf(car_entry(c)->top - top) > 14; k++) c = roll(catalog->ncar);
        model[i] = c; skin[i] = roll(4); use_model(i, car_entry(c), skin[i]); s[i] = spec_of(car_entry(c), i); if (many) { s[i].top += (top - s[i].top) * .6f; s[i].accel += (accel - s[i].accel) * .6f; s[i].grip += (grip - s[i].grip) * .6f; }
    }
    float best = 0, quick = 0; for (int i = 0; i < all; i++) { best = fmaxf(best, s[i].top); quick = fmaxf(quick, s[i].accel); }
    for (int h = 0; h < n; h++) if (g.who[h].role == R_COP) { Spec *q = &s[party_car(h)]; q->top = fmaxf(q->top, best * 1.08f); q->accel = fmaxf(q->accel, quick * 1.08f); q->grip = fmaxf(q->grip, 1.1f); }      /* fast enough to catch anybody */
    if (g.traffic && catalog->ncivil) for (int i = CIVIL; i < CIVIL + (g.traffic > 1 ? NCIVIL : 3); i++) { const CarEntry *e = civil_entry(roll(catalog->ncivil)); if (held[i] && roll(3)) e = held[i]; int k = held[i] == e ? held_skin[i] : roll(4); use_model(i, e, k); s[i] = spec_of(e, i); }
    if (g.police && catalog->npolice) for (int i = COP; i < COP + NPATROL; i++) { const CarEntry *e = police_entry((i - COP) % catalog->npolice); use_model(i, e, 0); s[i] = spec_of(e, i); s[i].top = fmaxf(e->top, best * 1.04f); s[i].accel = fmaxf(e->accel, quick); }
    if (g.rain) for (int i = 0; i < NCAR; i++) s[i].grip *= .82f;
    render_reset(); game_start(s, model, skin, all); radio_reset(); flying = 0; g.view = V_CHASE; won = paid = medal = 0; sound_for(-1, g.track);
    if (opt.song) music_play(opt.song - 1); else { static int next = 1; int songs = catalog->nsong; if (songs > 2) { if (++next >= songs) next = 2; music_play(next); } else music_play(police && songs > 1 ? 1 : 0); }
    printf("RA start: %s, %d players, %d of them police, %d racers, texture memory free: %d KB\n", trk->name, n, police, all, (int)pvr_mem_available() / 1024);
}
/* starts a race; attract: the console drives behind the menus */
static void begin(int attract) {
    static Spec s[NCAR]; static int model[NCAR], skin[NCAR]; int mode = book >= 0 && !attract ? ev.mode : opt.mode, n = !attract && (mode == M_TRIAL || mode == M_GETAWAY) ? 1 : !attract && mode == M_PATROL ? 1 + NOFFENDER : attract == 2 ? 1 : NRACER, mine = opt.car;
    const Owned *own = NULL; if (book >= 0 && !attract) { own = my_car(&mine); if (!own) mine = opt.car; }
    if (together && !attract) { begin_party(); return; }
    g.party = 0; dice ^= (uint32_t)timer_us_gettime64(); memset(s, 0, sizeof s);
    pvr_wait_ready(); pvr_wait_render_done();
    g.attract = attract; g.mode = attract ? M_RACE : mode; g.laps = attract ? 99 : book >= 0 ? ev.laps : opt.laps; g.reverse = attract ? 0 : book >= 0 ? ev.reverse : opt.reverse; g.time = book >= 0 && !attract ? ev.time : opt.time; g.rain = book >= 0 && !attract ? ev.rain : opt.rain; g.car = mine;
    g.traffic = attract ? 0 : book >= 0 ? ev.traffic : opt.traffic; g.police = attract ? 0 : book >= 0 ? ev.police : opt.police || mode == M_GETAWAY; g.level = book >= 0 && !attract ? ev.level : 0;
    const CarEntry *me = car_entry(mine); int duty = !attract && mode == M_PATROL;
    for (int i = 0; i < n; i++) {
        /* rivals of about the same speed as the player's car */
        int c = i || attract == 1 ? roll(catalog->ncar) : mine;
        for (int k = 0; k < 8 && i && fabsf(car_entry(c)->top - me->top) > 14; k++) c = roll(catalog->ncar);
        const CarEntry *e = i == 0 && duty ? police_entry(catalog->npolice - 1) : car_entry(c);
        skin[i] = i ? roll(4) : duty ? 0 : own ? own->skin : opt.skin; model[i] = c; if (!use_model(i, e, skin[i])) printf("RA car %s not loaded\n", e->file);
        s[i] = spec_of(e, i);
        if (i == 0 && own && !duty) { Spec q = career_spec(e, own); q.len = s[0].len; q.wid = s[0].wid; q.p = s[0].p; s[0] = q; }
        if (i == 0 && duty) { s[0].top = fmaxf(s[0].top, me->top * 1.1f); s[0].accel = fmaxf(s[0].accel, me->accel * 1.1f); s[0].grip = fmaxf(s[0].grip, 1.1f); }
        if (i) { s[i].top += (s[0].top - s[i].top) * 0.6f; s[i].accel += (s[0].accel - s[i].accel) * 0.6f; s[i].grip += (s[0].grip - s[i].grip) * 0.6f; }
    }
    my_spec = s[0];
    if (g.traffic && mode != M_TRIAL && catalog->ncivil) for (int i = CIVIL; i < CIVIL + (g.traffic > 1 ? NCIVIL : 3); i++) { const CarEntry *e = civil_entry(roll(catalog->ncivil)); if (held[i] && roll(3)) e = held[i]; int k = held[i] == e ? held_skin[i] : roll(4); use_model(i, e, k); s[i] = spec_of(e, i); }
    if (g.police && mode != M_TRIAL && mode != M_PATROL && catalog->npolice) for (int i = COP; i < COP + NPATROL; i++) { const CarEntry *e = police_entry((i - COP) % catalog->npolice); use_model(i, e, 0); s[i] = spec_of(e, i); s[i].top = fmaxf(e->top, s[0].top * 1.04f); s[i].accel = fmaxf(e->accel, s[0].accel); }
    if (g.rain) { for (int i = 0; i < NCAR; i++) s[i].grip *= .82f; my_spec.grip *= .82f; }        /* a wet road */
    if (attract != 1) show_for(duty ? -1 : mine);
    render_reset(); game_start(s, model, skin, n); radio_reset(); flying = 0; g.view = attract ? V_FAR : opt.view == V_COCKPIT && !carpic[P_DASH].mem ? V_BUMPER : opt.view; won = 0;
    if (!attract && nflight) { flight_now = (flight_now + 1) % nflight; flying = 1; fly_t = 0; } paid = 0; medal = 0;
    if (!attract) {
        sound_for(duty ? -1 : mine, g.track); int many = catalog->nsong, hunted = mode == M_GETAWAY || mode == M_PATROL; static int next = 1;
        if (opt.song) music_play(opt.song - 1); else if (many > 2) { if (++next >= many) next = 2; music_play(next); } else music_play(hunted && many > 1 ? 1 : 0);
    }
    printf("RA start: %s, mode %d, %d cars, traffic %d, police %d, texture memory free: %d KB\n", trk->name, g.mode, n, g.traffic, g.police, (int)pvr_mem_available() / 1024);
}

/* --------------------------------------------------------------- menus */
#define PALE 0xffc0c8d0
#define GOLD 0xffffb830
static const char *const mode_name[] = { "RACE", "KNOCKOUT", "TIME TRIAL", "GETAWAY", "PATROL" }, *const mode_text[] = { "Six cars, first over the line wins", "The last car of every lap is out", "Alone against the clock and your ghost", "The police is after you. Stay free, earn points", "You are the police. Stop four speeders in time" };
static const char *const traffic_name[] = { "NONE", "SOME", "HEAVY" }, *const up_name[] = { "ENGINE", "TYRES", "GEARS" };
static const uint32_t medal_colour[] = { 0xff505860, 0xffc87838, 0xffc8d0d8, 0xffffc830 }; static const char *const medal_name[] = { "NO MEDAL", "BRONZE", "SILVER", "GOLD" };
enum { S_MAIN = 20, S_BOOK, S_GARAGE, S_OPTIONS, S_CREW, S_RULES, S_KEYS }; static int keys_open;
static int data_sheet, film_pick; static int play_film(int n);
static const char *const time_name[] = { "DAY", "DUSK", "NIGHT" };
static float menu_t; static int pick, menu;              /* menu: S_TITLE, S_TRACK, S_CAR, S_SETUP */
static void frame_box(const char *title, const char *help) {
    box(0, 0, 640, 66, 0xd0101620, 0x90101620); line(0, 66, 640, 66, 2, GOLD); text(32, 16, .95f, 0xffffffff, "%s", title);
    box(0, 438, 640, 480, 0x90101620, 0xe0101620); text(32, 446, .5f, PALE, "%s", help);
}
static void fit(float x, float y, float size, float room, uint32_t c, const char *s) { float w = text_width(size, s); if (w > room) { y += 20 * size * (1 - room / w); size *= room / w; } text(x, y, size, c, "%s", s); }
static void bar(float x, float y, const char *name, float k) { fit(x, y, .5f, 124, PALE, name); box(x + 130, y + 6, x + 300, y + 14, 0x80303840, 0x80303840); box(x + 130, y + 6, x + 130 + 170 * clampf(k, .03f, 1), y + 14, GOLD, 0xffff7020); }
static int garage_car, garage_row;
static void draw_book(void) {
    const Career *c = &opt.career; char b[48]; int n = c->event, ch = n / PERCHAPTER, points = career_points(c), open = points >= career_need(ch); Event e = career_event(n, catalog->ntrack);
    frame_box("ROAD BOOK", "A drive    Y garage    B back    left and right: chapter"); sprintf(b, "%d", (int)c->money); text(610 - text_width(.7f, b), 20, .7f, 0xff80e0a0, "%s", b);
    for (int i = 0; i < NCHAPTER; i++) { float x = 24 + i * 99; int o = points >= career_need(i), m = 0; for (int k = 0; k < PERCHAPTER; k++) m += c->medal[i * PERCHAPTER + k]; box(x, 78, x + 93, 116, i == ch ? 0xe0c03818 : 0xb0101620, i == ch ? 0xe0802010 : 0xb0101620); if (o) sprintf(b, "%d  %d/12", i + 1, m); else sprintf(b, "%d  LOCKED", i + 1); center(x + 46, 84, .44f, i == ch || o ? 0xffffffff : 0xff808890, b); }
    box(24, 124, 370, 428, 0xb0101620, 0xb0101620); box(382, 124, 616, 428, 0xb0101620, 0xb0101620);
    for (int i = 0; i < PERCHAPTER; i++) {
        int k = ch * PERCHAPTER + i; Event q = career_event(k, catalog->ntrack); float y = 132 + i * 74; if (k == n) box(24, y - 4, 370, y + 66, 0xc0c03818, 0xc0802010);
        dot(50, y + 30, 13, medal_colour[c->medal[k]]); text(76, y + 2, .66f, k == n ? 0xffffffff : PALE, "%s", q.title); text(76, y + 32, .46f, k == n ? 0xffffffff : PALE, "%s", mode_name[q.mode]); text(206, y + 32, .46f, k == n ? 0xffffffff : PALE, "%s", time_name[q.time]); if (q.rain) text(286, y + 32, .46f, 0xff80b8ff, "RAIN");
    }
    if (!open) { center(499, 220, .7f, 0xffffffff, "LOCKED"); sprintf(b, "needs %d points", career_need(ch)); center(499, 256, .5f, PALE, b); sprintf(b, "you have %d", points); center(499, 280, .5f, PALE, b); return; }
    minimap(track_entry(e.track), 499, 206, 140, 0); center(499, 286, .52f, 0xffffffff, track_entry(e.track)->name);
    sprintf(b, "%s%s%s", e.reverse ? "reverse  " : "", e.traffic ? e.traffic > 1 ? "heavy traffic  " : "traffic  " : "", e.police && e.mode < M_GETAWAY ? "police" : ""); center(499, 316, .42f, 0xffff9070, b);
    if (e.mode != M_TRIAL) center(499, 338, .36f, PALE, career_goal(&e, NULL, b, sizeof b)); else center(499, 338, .4f, PALE, "Beat the lap time");
    sprintf(b, "PRIZE  %d", e.prize); center(499, 364, .5f, GOLD, b); int m; const Owned *o = my_car(&m); center(499, 394, .46f, 0xffffffff, o ? car_entry(m)->name : "choose a car first");
}
static void draw_garage(void) {
    const Career *c = &opt.career; char b[40]; const CarEntry *e = car_entry(garage_car); int o = career_owns(c, text_id(e->name, 0)); frame_box("GARAGE", o >= 0 ? "A choose or buy    Y paint    B back    left and right: car" : "A buy    B back    left and right: car");
    sprintf(b, "%d", (int)c->money); text(610 - text_width(.7f, b), 20, .7f, 0xff80e0a0, "%s", b);
    box(0, 276, 640, 438, 0x40101620, 0xd0101620); text(32, 286, 1.0f, 0xffffffff, "%s", e->name); text(32, 324, .45f, PALE, "%d of %d", garage_car + 1, (int)catalog->ncar);
    Spec s = o >= 0 ? career_spec(e, &c->own[o]) : (Spec){ e->mass, e->top, e->accel, e->grip, 0, 0 };
    fit(32, 350, .45f, 112, PALE, "TOP SPEED"); box(150, 358, 290, 366, 0x80303840, 0x80303840); box(150, 358, 150 + 140 * clampf((s.top - 40) / 60, .03f, 1), 366, GOLD, 0xffff7020);
    fit(32, 376, .45f, 112, PALE, "POWER"); box(150, 384, 290, 392, 0x80303840, 0x80303840); box(150, 384, 150 + 140 * clampf((s.accel - 3) / 8, .03f, 1), 392, GOLD, 0xffff7020);
    text(32, 402, .45f, PALE, "GRIP"); box(150, 410, 290, 418, 0x80303840, 0x80303840); box(150, 410, 150 + 140 * clampf((s.grip - .7f) / .6f, .03f, 1), 418, GOLD, 0xffff7020);
    if (o < 0) { if (c->nown) sprintf(b, "%d", car_price(e)); else strcpy(b, "FREE"); text(350, 330, .6f, PALE, c->nown ? "PRICE" : "YOUR FIRST CAR"); text(350, 360, 1.1f, c->nown && (int)c->money < car_price(e) ? 0xffff7060 : 0xff80e0a0, "%s", b); return; }
    for (int i = 0; i < 1 + NUP; i++) {
        float y = 290 + i * 36; if (i == garage_row) box(330, y - 3, 624, y + 30, 0xc0c03818, 0xc0802010);
        if (!i) { text(346, y, .56f, 0xffffffff, "%s", c->sel == o ? "YOUR CAR" : "DRIVE THIS ONE"); continue; }
        int l = c->own[o].up[i - 1], p = upgrade_price(e, l); text(346, y, .56f, i == garage_row ? 0xffffffff : PALE, "%s", up_name[i - 1]);
        for (int k = 0; k < 3; k++) box(452 + k * 20, y + 8, 468 + k * 20, y + 22, k < l ? GOLD : 0x80505860, k < l ? 0xffff7020 : 0x80505860);
        if (p) sprintf(b, "%d", p); else strcpy(b, "FULL"); text(616 - text_width(.5f, b), y + 2, .5f, p && (int)c->money < p ? 0xffff7060 : 0xffffffff, "%s", b);
    }
}
static void draw_sheet(void) {
    const char *t = sheet[lang]; int n = 0; if (carpic[P_PHOTO].mem) picture(&carpic[P_PHOTO], 0, 0, 640, 480, 0xff585c68); frame_box("DATA SHEET", "B back    left and right: car"); box(24, 84, 616, 424, 0xa0101620, 0xa0101620);
    while (*t && n < 16) {
        char b[80]; const char *e = strchr(t, '\n'); int l = e ? (int)(e - t) : (int)strlen(t); if (l > 79) l = 79;
        memcpy(b, t, l); b[l] = 0; char *v = strchr(b, '\t'); if (v) *v++ = 0; else v = b;
        if (!n) text(40, 90, .8f, GOLD, "%s", b); else { float y = 106 + n * 21; text(40, y, .46f, PALE, "%s", b); text(300, y, .48f, 0xffffffff, "%s", v); }
        n++; if (!e) break; t = e + 1;
    }
}
static void draw_options(void) {
    char m[8], e[8]; int nf = catalog->nfilm; frame_box("OPTIONS", "A change    B back"); box(80, 90, 560, 420, 0xc0101620, 0xc0101620); snprintf(m, sizeof m, "%d", opt.music); snprintf(e, sizeof e, "%d", opt.effects); const char *none = "NOT ON THIS DISC";
    const char *name[] = { "LANGUAGE", "SPEECH", "CO-DRIVER", "MUSIC VOLUME", "SOUND VOLUME", "DIALS", "MIRROR", "FILM", "STEERING", "CONTROLS" }, *val[] = { "ENGLISH", speech ? opt.novoice ? "OFF" : "ON" : none, speech ? opt.nodriver ? "OFF" : "ON" : none, m, e, dialpic[0].mem ? opt.nodials ? "OUR OWN" : "OF THE GAME" : "OUR OWN", opt.mirror ? opt.mirror > 1 ? "OFF" : "ALWAYS" : "FROM INSIDE", nf ? film_entry(film_pick % nf)->name : none, (const char *[]){ "NORMAL", "SOFT", "DIRECT" }[opt.feel], "" };
    for (int i = 0; i < 10; i++) { float y = 96 + i * 32; if (i == pick) box(80, y - 1, 560, y + 30, 0xc0c03818, 0xc0802010); text(104, y + 2, .6f, i == pick ? 0xffffffff : PALE, "%s", name[i]); text(536 - text_width(.6f, val[i]), y + 2, .6f, 0xffffffff, "%s", val[i]); }
}
static void draw_keys(void) {
    static const char *const k[][2] = { { "STICK, LEFT AND RIGHT", "STEER" }, { "R OR A", "THROTTLE" }, { "L", "BRAKE, BACKWARDS" }, { "B", "HANDBRAKE, TO SLIDE" }, { "X", "LOOK BACK" }, { "Y", "CAMERA" }, { "DOWN", "POLICE: SPIKES" }, { "UP", "POLICE: HELICOPTER" }, { "START", "PAUSE" } };
    frame_box("CONTROLS", "B back"); box(50, 90, 590, 420, 0xd0101620, 0xd0101620); for (int i = 0; i < 9; i++) { float y = 100 + i * 35; fit(70, y, .56f, 236, GOLD, k[i][0]); fit(320, y, .56f, 256, 0xffffffff, k[i][1]); }
}
static void draw_crew(void) {
    frame_box("WHO PLAYS", "A join, ready   B back   up: side   left: car   Y paint"); char b[40];
    for (int k = 0; k < NHUMAN; k++) {
        const float x = 24 + (k & 1) * 302, y = 80 + (k >> 1) * 178; const uint32_t c = player_colour(k); box(x, y, x + 290, y + 170, crew.in[k] ? 0xd0101620 : 0x80101620, crew.in[k] ? 0xd0181f2c : 0x80101620); box(x, y, x + 6, y + 170, c, c);
        sprintf(b, "CONTROLLER %d", k + 1); text(x + 18, y + 6, .5f, c, "%s", b);
        if (!there[k]) { center(x + 148, y + 76, .5f, 0xff707880, "NOT CONNECTED"); continue; }
        if (!crew.in[k]) { center(x + 148, y + 72, .66f, fmodf(menu_t, 1.2f) < .8f ? 0xffffffff : 0xff808890, "PRESS A"); continue; }
        const int police = crew.role[k] == R_COP; const CarEntry *e = crew_entry(k); if (crew.ready[k]) text(x + 278 - text_width(.5f, "READY"), y + 6, .5f, 0xff80e0a0, "READY");
        box(x + 14, y + 34, x + 146, y + 62, police ? 0x60303840 : 0xe0c03818, police ? 0x60303840 : 0xe0802010); box(x + 150, y + 34, x + 282, y + 62, police ? 0xe02850d0 : 0x60303840, police ? 0xe0183080 : 0x60303840);
        center(x + 80, y + 37, .5f, police ? 0xff808890 : 0xffffffff, "RACER"); center(x + 216, y + 37, .5f, police ? 0xffffffff : 0xff808890, "POLICE");
        fit(x + 18, y + 68, .62f, police ? 260 : 190, 0xffffffff, e->name); if (!police) text(x + 278 - text_width(.4f, "PAINT 1"), y + 74, .4f, PALE, "PAINT %d", crew.skin[k] + 1);
        const float v[3] = { (e->top - 40) / 60, (e->accel - 3) / 8, (e->grip - .7f) / .6f }; static const char *const what[3] = { "TOP SPEED", "POWER", "GRIP" };
        for (int i = 0; i < 3; i++) { const float q = y + 98 + i * 22; fit(x + 18, q, .4f, 96, PALE, what[i]); box(x + 120, q + 5, x + 276, q + 12, 0x80303840, 0x80303840); box(x + 120, q + 5, x + 120 + 156 * clampf(v[i], .03f, 1), q + 12, GOLD, 0xffff7020); }
    }
}
#define NRULE 10
static void draw_rules(void) {
    char laps[8], riv[8]; int police; crew_count(&police); frame_box(police ? "CHASE" : "RACE", "A change, or start    B back"); box(100, 76, 540, 432, 0xc0101620, 0xc0101620); sprintf(laps, "%d", opt.laps); sprintf(riv, "%d", crew.rivals);
    const char *name[NRULE] = { "MODE", "RIVALS", "LAPS", "DIRECTION", "LIGHT", "WEATHER", "TRAFFIC", "POLICE", "MUSIC", "START" };
    const char *val[NRULE] = { police ? "CHASE" : mode_name[crew.mode], crew.rivals ? riv : "NONE", !police && crew.mode == M_KNOCKOUT ? "-" : laps, opt.reverse ? "REVERSE" : "FORWARD", time_name[opt.time], opt.rain ? "RAIN" : "DRY", traffic_name[opt.traffic], police ? "PLAYERS" : opt.police ? "ON" : "OFF", opt.song ? song_entry(opt.song - 1)->name : "AUTOMATIC", "" };
    for (int i = 0; i < NRULE; i++) { float y = 80 + i * 32 + (i == NRULE - 1) * 3; if (i == pick) box(100, y - 1, 540, y + 29, 0xc0c03818, 0xc0802010); text(124, y, .62f, i == pick ? 0xffffffff : PALE, "%s", name[i]); text(516 - text_width(.62f, val[i]), y, .62f, 0xffffffff, "%s", val[i]); }
    center(320, 406, .44f, PALE, police ? "Enough arrests before one is through" : crew.mode == M_KNOCKOUT ? "The last car of every lap is out" : "First over the line wins");
}
static void draw_menu(void) {
    char b[40];
    if (menu == S_TITLE) {
        box(0, 96, 640, 232, 0x00101620, 0xb0101620); box(0, 232, 640, 250, 0xb0101620, 0x00101620);
        center(320, 104, 2.5f, 0xffffffff, "REDLINE"); center(320, 184, 1.1f, GOLD, "A T L A S"); line(150, 206, 218, 206, 3, 0xffff3020); line(422, 206, 490, 206, 3, 0xffff3020);
        if (fmodf(menu_t, 1.2f) < .8f) center(320, 372, .8f, 0xffffffff, "PRESS START");
        center(320, 420, .5f, 0xffffffff, "A Dreamcast game by Pascal Papara");
        center(320, 446, .42f, PALE, "2026 Pascal Papara  -  free software, GPL v3");
    } else if (menu == S_TRACK) {
        frame_box("CHOOSE A TRACK", "A choose    B back    up and down"); box(24, 84, 340, 422, 0xb0101620, 0xb0101620); box(356, 84, 616, 422, 0xb0101620, 0xb0101620);
        int n = catalog->ntrack, top = (int)clampf(opt.track - 4, 0, n > 9 ? n - 9 : 0);
        for (int i = top; i < n && i < top + 9; i++) { float y = 94 + (i - top) * 36; if (i == opt.track) box(24, y - 2, 340, y + 32, 0xc0c03818, 0xc0802010); text(40, y + 2, .66f, i == opt.track ? 0xffffffff : PALE, "%s", track_entry(i)->name); }
        const TrackEntry *t = track_entry(opt.track); minimap(t, 486, 206, 196, 0);
        text(376, 322, .55f, 0xffffffff, "%.1f km", (double)t->length / 1000); text(376, 346, .45f, PALE, "%s", t->origin);
        float *l = best_of(opt.track, 0, 0); if (l) { clock_text(b, *l); text(376, 372, .5f, 0xff80e0a0, "BEST LAP  %s", b); }
    } else if (menu == S_CAR) {
        if (data_sheet && sheet[0]) { draw_sheet(); return; }
        frame_box("CHOOSE A CAR", sheet[0] ? "A choose   B back   Y data sheet   left, right: car   up, down: paint" : "A choose    B back    left and right: car    up and down: paint"); const CarEntry *c = car_entry(opt.car);
        box(0, 296, 640, 438, 0x00101620, 0xd0101620); text(32, 316, 1.2f, 0xffffffff, "%s", c->name); text(32, 366, .5f, PALE, "%.0f kg   %.0f km/h", (double)c->mass, (double)c->top * 3.6);
        text(32, 392, .45f, PALE, "%s", c->origin); text(190, 392, .45f, PALE, "%d of %d", opt.car + 1, (int)catalog->ncar);
        if (models[0].h) { const Phys *q = &models[0].h->phys; text(32, 412, .45f, PALE, "%s WHEEL DRIVE   %d GEARS", q->front_drive > .9f ? "FRONT" : q->front_drive > .05f ? "FOUR" : "REAR", (int)q->ngear); }
        bar(310, 330, "TOP SPEED", (c->top - 40) / 60); bar(310, 358, "ACCELERATION", (c->accel - 3) / 8); bar(310, 386, "GRIP", (c->grip - .7f) / .6f);
    } else if (menu == S_SETUP) {
        frame_box("RACE", "A change, or start    B back"); box(100, 80, 540, 430, 0xc0101620, 0xc0101620); int m = opt.mode;
        const char *name[] = { "MODE", "LAPS", "DIRECTION", "LIGHT", "WEATHER", "TRAFFIC", "POLICE", "MUSIC", "START" };
        const char *val[] = { mode_name[m], b, opt.reverse ? "REVERSE" : "FORWARD", time_name[opt.time], opt.rain ? "RAIN" : "DRY", m == M_TRIAL ? "-" : traffic_name[opt.traffic], m == M_TRIAL ? "-" : m == M_GETAWAY ? "ON" : m == M_PATROL ? "YOU" : opt.police ? "ON" : "OFF", opt.song ? song_entry(opt.song - 1)->name : "AUTOMATIC", "" };
        sprintf(b, m == M_RACE || m == M_GETAWAY ? "%d" : "-", opt.laps);
        for (int i = 0; i < 9; i++) { float y = 86 + i * 34 + (i == 8) * 4; if (i == pick) box(100, y - 2, 540, y + 31, 0xc0c03818, 0xc0802010); text(124, y, .66f, i == pick ? 0xffffffff : PALE, "%s", name[i]); text(516 - text_width(.66f, val[i]), y, .66f, 0xffffffff, "%s", val[i]); }
        center(320, 396, .5f, PALE, mode_text[m]);
    } else if (menu == S_MAIN) {
        const char *name[] = { "ROAD BOOK", "SINGLE RACE", "MULTIPLAYER", "OPTIONS" }, *what[] = { "24 events, prize money and a garage", "Any car, any track, five modes", "Two to four before one screen, racers and police", "Language, sound, films, controls" };
        center(320, 60, 1.6f, 0xffffffff, "REDLINE"); center(320, 112, .7f, GOLD, "A T L A S");
        for (int i = 0; i < 4; i++) { float y = 144 + i * 72; box(130, y, 510, y + 66, i == pick ? 0xe0c03818 : 0xb0101620, i == pick ? 0xe0802010 : 0xb0101620); center(320, y + 3, .9f, i == pick ? 0xffffffff : PALE, name[i]); center(320, y + 41, .42f, i == pick ? 0xffffffff : PALE, what[i]); }
        box(0, 438, 640, 480, 0x90101620, 0xe0101620); text(32, 446, .5f, PALE, "A choose    B back");
    } else if (menu == S_BOOK) draw_book();
    else if (menu == S_GARAGE) draw_garage();
    else if (menu == S_OPTIONS) draw_options(); else if (menu == S_KEYS) draw_keys();
    else if (menu == S_CREW) draw_crew();
    else if (menu == S_RULES) draw_rules();
}
static void draw_party_results(void) {
    char b[48]; box(90, 40, 550, 440, 0xe0101620, 0xf0101620); line(90, 40, 550, 40, 3, GOLD); int first = -1; for (int h = 0; h < g.party; h++) if (cars[g.who[h].car].place == 1 && g.who[h].role == R_RACER) first = h;
    if (g.cops) center(320, 50, 1.0f, g.busted ? 0xff70a0ff : 0xffffffff, g.busted ? "THE POLICE WINS" : "THE RACERS WIN"); else if (first >= 0) { sprintf(b, "PLAYER %d WINS", first + 1); center(320, 50, 1.0f, player_colour(first), b); } else center(320, 50, 1.0f, 0xffffffff, "A RIVAL WINS");
    int k = 0; for (int p = 1; p <= g.ncar; p++) for (int i = 0; i < g.ncar; i++) if (cars[i].place == p) {
        const Car *c = &cars[i]; const float y = 100 + k++ * 31; const uint32_t q = c->human ? player_colour(c->human - 1) : PALE; if (c->human) sprintf(b, "PLAYER %d", c->human); else snprintf(b, sizeof b, "%s", car_entry(c->model)->name);
        text(116, y, .56f, q, "%d", p); text(150, y, .56f, q, "%s", b); if (c->tickets) { char t[24]; sprintf(t, "CAUGHT %d", c->tickets); text(330, y + 3, .42f, 0xffff8070, "%s", t); }
        if (c->out) sprintf(b, "LAP %d", c->out - 1); else if (c->done) clock_text(b, c->finish); else strcpy(b, "..."); text(526 - text_width(.56f, b), y, .56f, q, "%s", b);
    }
    for (int h = 0; h < g.party; h++) if (g.who[h].role == R_COP) { const float y = 104 + k++ * 29; box(116, y + 6, 130, y + 20, 0xffff3028, 0xff3868ff); sprintf(b, "PLAYER %d", h + 1); text(150, y, .56f, player_colour(h), "%s", b); sprintf(b, "ARRESTS  %d", g.who[h].arrests); text(526 - text_width(.56f, b), y, .56f, player_colour(h), "%s", b); }
    center(320, 414, .5f, PALE, "A again     B back");
}
static void draw_results(void) {
    char b[48]; box(110, 70, 530, 430, 0xd0101620, 0xe0101620); line(110, 70, 530, 70, 3, GOLD); int p = cars[0].place, m = g.mode;
    center(320, 80, 1.1f, 0xffffffff, m == M_TRIAL ? "TIME TRIAL" : m == M_GETAWAY ? g.busted ? "CAUGHT" : "YOU GOT AWAY" : m == M_PATROL ? g.busted ? "TIME IS UP" : "ROAD IS CLEAR" : g.busted ? "LICENCE GONE" : cars[0].out ? "KNOCKED OUT" : p == 1 ? "YOU WIN" : "FINISHED");
    if (m == M_GETAWAY || m == M_PATROL) {
        text(150, 150, .7f, PALE, "POINTS"); sprintf(b, "%d", (int)g.score); text(490 - text_width(.9f, b), 146, .9f, GOLD, "%s", b);
        text(150, 196, .6f, PALE, m == M_PATROL ? "STOPPED" : "TIME"); if (m == M_PATROL) sprintf(b, "%d of %d", g.stopped, g.ncar - 1); else clock_text(b, g.t); text(490 - text_width(.6f, b), 196, .6f, 0xffffffff, "%s", b);
        if (m == M_PATROL) { text(150, 234, .6f, PALE, "TIME LEFT"); sprintf(b, "%d s", (int)g.left); text(490 - text_width(.6f, b), 234, .6f, 0xffffffff, "%s", b); }
    } else for (int k = 1; k <= g.ncar; k++) for (int i = 0; i < g.ncar; i++) if (cars[i].place == k) {
        float y = 92 + k * 35; uint32_t c = i ? PALE : GOLD; text(136, y, .58f, c, "%d", k); text(172, y, .58f, c, "%s", i ? car_entry(cars[i].model)->name : "YOU");
        if (cars[i].out) sprintf(b, "LAP %d", cars[i].out - (g.mode == M_KNOCKOUT)); else if (cars[i].done) clock_text(b, cars[i].finish); else strcpy(b, "...");
        text(508 - text_width(.58f, b), y, .58f, c, "%s", b);
    }
    if (cars[0].best > 0 && m != M_PATROL) { clock_text(b, cars[0].best); text(136, 338, .5f, 0xff80e0a0, "BEST LAP  %s%s", b, g.newbest ? "   NEW RECORD" : ""); }
    if (book >= 0) { dot(150, 382, 13, medal_colour[medal]); text(174, 368, .66f, medal_colour[medal] | 0xff000000, "%s", medal_name[medal]); sprintf(b, "+ %d", paid); if (paid) text(508 - text_width(.7f, b), 366, .7f, 0xff80e0a0, "%s", b); }
    center(320, 402, .5f, PALE, "A again     B back");
}
static void settle(void) {                               /* once, when a race of the Road Book is over */
    if (book < 0 || won) return;
    won = 1; Spec s = my_spec; medal = career_medal(&ev, &s); paid = career_pay(&opt.career, book, &ev, medal); dirty = 1; if (paid) g.events |= E_COIN;
    printf("RA event %d: medal %d, paid %d, money %d\n", book, medal, paid, (int)opt.career.money);
}
static int gone_pad;                                     /* its cable came out */
static const char *const pause_item[] = { "CONTINUE", "RESTART", "CONTROLS", "MENU" };
static void overlay(void) {
    if (g.attract) { draw_menu(); return; }
    if (book >= 0 && g.state == S_GRID && !flying) { char b[48]; box(0, 84, 640, 134, 0x90101620, 0x90101620); center(320, 86, .6f, GOLD, ev.title); center(320, 110, .44f, 0xffffffff, career_goal(&ev, &my_spec, b, sizeof b)); }
    if (g.party) { hud_party(); if (g.state == S_FINISH && g.count > 2.2f) draw_party_results(); }
    else if (g.state == S_FINISH && g.count > 2.2f) draw_results(); else hud();
    if (g.state == S_PAUSE && keys_open) draw_keys(); else if (g.state == S_PAUSE) { box(200, 130, 440, 384, 0xe0101620, 0xe0101620); line(200, 130, 440, 130, 3, GOLD); if (gone_pad) { char b[40]; box(120, 88, 520, 124, 0xe0601010, 0xe0401010); sprintf(b, "CONTROLLER %d IS MISSING", gone_pad); center(320, 92, .6f, 0xffffffff, b); } center(320, 142, .9f, 0xffffffff, "PAUSE"); for (int i = 0; i < 4; i++) { float y = 196 + i * 44; if (i == pick) box(200, y - 5, 440, y + 34, 0xc0c03818, 0xc0802010); center(320, y, .72f, i == pick ? 0xffffffff : PALE, pause_item[i]); } }
}
static void to_menu(int m) {
    music_play(0);
    menu = m; pick = 0; menu_t = 0; if (!g.attract || back_at < 0) { if (back_at < 0 && !use_track(0)) fail("Cannot read a track from the CD"); begin(1); } g.view = V_FAR; }
static void show_car(int n, int skin, int first) {       /* a car stands at the side of the start */
    if (first) { int c = opt.car, k = opt.skin; opt.car = n; opt.skin = skin; begin(2); opt.car = c; opt.skin = k; g.view = V_SHOW; }
    else { show_for(n); pvr_wait_ready(); pvr_wait_render_done(); use_model(0, car_entry(n), skin); cars[0].s = spec_of(car_entry(n), 0); }      /* the old description is gone */
}
static int cycle(int v, int by, int n) { return (v + by + n) % n; }
static int skip_film(void) { Input in; read_input(&in); return in.a || in.b || in.start; }
static int play_film(int n) {
    char b[40]; for (int i = 0; i < NLOOP; i++) channel(loops[i], 1, 0);
    snprintf(b, sizeof b, "/cd/%s", film_entry(n)->file); int e = film_play(b, skip_film, film_sound, music_poll); music_play(0); return e;
}
static void menu_frame(const Input *in, float dt) {
    int go = in->a || in->start, side = in->right - in->left, down = in->down - in->up; menu_t += dt; showyaw += dt * 0.6f;
    if (go || side || down || in->b) g.events |= E_MENU;
    switch (menu) {
    case S_TITLE: if (go) { menu = S_MAIN; pick = 0; } break;
    case S_MAIN:
        pick = cycle(pick, down, 4); together = 0;
        if (go && pick == 3) { menu = S_OPTIONS; pick = 0; } else if (go && pick) { together = pick == 2; menu = S_TRACK; book = -1; } else if (go) menu = S_BOOK; else if (in->b) menu = S_TITLE;
        break;
    case S_KEYS: if (go || in->b) { menu = S_OPTIONS; pick = 9; } break;
    case S_OPTIONS: {
        pick = cycle(pick, down, 10); int by = side ? side : in->a, nf = catalog->nfilm; if (in->b || in->start) { menu = S_MAIN; pick = 3; if (dirty) autosave(); break; }
        if (pick == 9 && in->a) menu = S_KEYS;
        if (!by || pick == 9) break;
        switch (pick) {
            case 0: opt.lang = lang = cycle(opt.lang, by, NLANG); break; case 1: opt.novoice ^= 1; break; case 2: opt.nodriver ^= 1; codriver = !opt.nodriver; break;
            case 3: opt.music = cycle(opt.music, by, 11); break; case 4: opt.effects = cycle(opt.effects, by, 11); break; case 5: opt.nodials ^= 1; game_dials = !opt.nodials; break;
            case 6: mirror_mode = opt.mirror = cycle(opt.mirror, by, 3); break;
            case 7: if (nf && side) film_pick = cycle(film_pick % nf, side, nf); else if (nf) play_film(film_pick % nf); break;
            case 8: opt.feel = cycle(opt.feel, by, 3); break;
        }
        dirty = 1; break; }
    case S_BOOK: {
        Career *c = &opt.career; int n = c->event; if (side) n = cycle(n / PERCHAPTER, side, NCHAPTER) * PERCHAPTER + n % PERCHAPTER;
        c->event = cycle(n, down, NEVENT); int m; const Owned *o = my_car(&m);
        if (in->b) { menu = S_MAIN; pick = 0; } else if (in->y || (go && !o)) { garage_car = m >= 0 ? m : 0; garage_row = 0; menu = S_GARAGE; show_car(garage_car, o ? o->skin : 0, 1); }
        else if (go && career_points(c) >= career_need(c->event / PERCHAPTER)) {
            book = c->event; ev = career_event(book, catalog->ntrack); g.time = ev.time; dirty = 1; autosave();
            if (use_track(ev.track)) { show_loading(ev.title); begin(0); } else { book = -1; to_menu(S_BOOK); }
        }
        break; }
    case S_GARAGE: {
        Career *c = &opt.career; const CarEntry *e = car_entry(garage_car); int o = career_owns(c, text_id(e->name, 0));
        if (side) { garage_car = cycle(garage_car, side, catalog->ncar); garage_row = 0; o = career_owns(c, text_id(car_entry(garage_car)->name, 0)); show_car(garage_car, o >= 0 ? c->own[o].skin : 0, 0); }
        else if (down && o >= 0) garage_row = cycle(garage_row, down, 1 + NUP);
        else if (go && o < 0) { if (career_buy(c, e)) { g.events |= E_COIN; dirty = 1; } }
        else if (go && garage_row == 0) { c->sel = o; dirty = 1; menu = S_BOOK; begin(1); }
        else if (go) { uint8_t *l = &c->own[o].up[garage_row - 1]; int p = upgrade_price(e, *l); if (p && (int)c->money >= p) { c->money -= p; (*l)++; g.events |= E_COIN; dirty = 1; } }
        else if (in->y && o >= 0) { c->own[o].skin = cycle(c->own[o].skin, 1, models[0].h ? models[0].h->nskin : 1); dirty = 1; show_car(garage_car, c->own[o].skin, 0); }
        else if (in->b) { menu = S_BOOK; begin(1); }
        break; }
    case S_TRACK:
        opt.track = cycle(opt.track, down, catalog->ntrack);
        if (go && together) { if (use_track(opt.track)) { memset(crew.ready, 0, sizeof crew.ready); begin(1); menu = S_CREW; } else { opt.track = 0; to_menu(S_TITLE); } }
        else if (go) { if (use_track(opt.track)) { menu = S_CAR; show_car(opt.car, opt.skin, 1); } else { opt.track = 0; to_menu(S_TITLE); } } else if (in->b) { menu = S_MAIN; pick = 1 + together; }
        break;
    case S_CAR:
        if (data_sheet && sheet[0]) { if (in->b || in->y || go) data_sheet = 0; if (side) { opt.car = cycle(opt.car, side, catalog->ncar); opt.skin = 0; show_car(opt.car, 0, 0); if (!sheet[0]) data_sheet = 0; } break; }
        if (in->y && sheet[0]) { data_sheet = 1; break; }
        if (side) { opt.car = cycle(opt.car, side, catalog->ncar); opt.skin = 0; }
        if (down) opt.skin = cycle(opt.skin, down, models[0].h ? models[0].h->nskin : 1);
        if (side || down) show_car(opt.car, opt.skin, 0);
        if (go) { menu = S_SETUP; pick = 8; } else if (in->b) { begin(1); menu = S_TRACK; }
        break;
    case S_CREW: {                                       /* everybody chooses at the same time */
        int n = 0, all = 1, start = 0, back = 0;
        for (int k = 0; k < NHUMAN; k++) {
            const Input *p = &pads[k]; if (!there[k]) { crew.in[k] = 0; continue; }
            if (!crew.in[k]) { if (p->a || p->start) { crew.in[k] = 1; crew.ready[k] = 0; if (!crew.car[k]) crew.car[k] = roll(catalog->ncar); } else if (p->b) back = 1; all &= !crew.in[k]; continue; }
            n++; const int by = p->right - p->left, police = crew.role[k] == R_COP && catalog->npolice;
            if (crew.ready[k]) { if (p->b) crew.ready[k] = 0; else if (p->a || p->start) start = 1; } else if (p->b) { crew.in[k] = 0; n--; }
            else {
                if (p->up || p->down) crew.role[k] = crew.role[k] == R_COP ? R_RACER : R_COP;
                else if (by) { crew.car[k] = cycle(crew.car[k] % (police ? catalog->npolice : catalog->ncar), by, police ? catalog->npolice : catalog->ncar); crew.skin[k] = 0; }
                if (p->y) crew.skin[k] = cycle(crew.skin[k], 1, 4);
                if (p->a || p->start) crew.ready[k] = 1;
            }
            all &= !crew.in[k] || crew.ready[k];
        }
        if (back && !n) menu = S_TRACK; else if (start && all && n > 1) { menu = S_RULES; pick = NRULE - 1; }
        break; }
    case S_RULES: {
        pick = cycle(pick, down, NRULE); int by = side ? side : in->a && pick < NRULE - 1;
        if (by) switch (pick) {
            case 0: crew.mode = crew.mode == M_RACE ? M_KNOCKOUT : M_RACE; break; case 1: crew.rivals = cycle(crew.rivals, by, 5); break; case 2: opt.laps = cycle(opt.laps - 1, by, 9) + 1; break; case 3: opt.reverse ^= 1; break; case 4: g.time = opt.time = cycle(opt.time, by, NTIME); break;
            case 5: g.rain = opt.rain ^= 1; break; case 6: opt.traffic = cycle(opt.traffic, by, 3); break; case 7: opt.police ^= 1; break; case 8: opt.song = cycle(opt.song, by, catalog->nsong + 1); break;
        }
        if (in->start || (in->a && pick == NRULE - 1)) { dirty = 1; show_loading(track_entry(opt.track)->name); begin(0); } else if (in->b) { memset(crew.ready, 0, sizeof crew.ready); menu = S_CREW; }
        break; }
    case S_SETUP: {
        pick = cycle(pick, down, 9); int by = side ? side : in->a && pick < 8;
        if (by) switch (pick) {
            case 0: opt.mode = cycle(opt.mode, by, NMODE); break; case 1: opt.laps = cycle(opt.laps - 1, by, 9) + 1; break; case 2: opt.reverse ^= 1; break; case 3: g.time = opt.time = cycle(opt.time, by, NTIME); break;
            case 4: g.rain = opt.rain ^= 1; break; case 5: opt.traffic = cycle(opt.traffic, by, 3); break; case 6: opt.police ^= 1; break; case 7: opt.song = cycle(opt.song, by, catalog->nsong + 1); break;
        }
        if (in->start || (in->a && pick == 8)) { dirty = 1; show_loading(track_entry(opt.track)->name); begin(0); } else if (in->b) menu = S_CAR;
        break; }
    }
}

static void after_race(void) { if (book >= 0) { book = -1; to_menu(S_BOOK); } else if (together) { to_menu(S_RULES); pick = NRULE - 1; } else { to_menu(S_SETUP); show_car(opt.car, opt.skin, 1); } }

#ifdef RA_TOUR                                           /* the console plays for all */
static void tour_pads(Input *each) {
    memset(each, 0, sizeof(Input) * NHUMAN);
    for (int h = 0; h < g.party; h++) {
        const Car *c = &cars[g.who[h].car], *b = NULL; float may = fast[c->seg] * (.95f - .05f * h), w; pilot(c, g.dir, h * 1.2f - 1.5f, may, 1, &each[h].steer, &each[h].gas, &each[h].brake); if (g.who[h].role != R_COP) continue;
        for (int i = 0; i < g.ncar; i++) if (offender(i) && !cars[i].done && (!b || fabsf(gap_to(c, &cars[i])) < fabsf(gap_to(c, b)))) b = &cars[i];
        if (!b) continue;
        float gap = gap_to(c, b), want = fminf(fast[c->seg], fmaxf(b->vf, 0) + clampf((gap - 8 - h) * .6f, -8, 60)); if (gap < 0) want = fmaxf(want, 6);
        pilot(c, g.dir, fabsf(gap) < 40 ? b->lat + (h & 1 ? 1.5f : -1.5f) : 0, want, 1, &each[h].steer, &w, &w); each[h].gas = c->vf < want; each[h].brake = clampf((c->vf - want - 1) * .3f, 0, 1); if (g.t > 6 && fmodf(g.t + h * 5, 18) < .02f) each[h].lay = each[h].call = 1;
    }
}
static void tour_crew(int n, const char *roles) { memset(crew.in, 0, sizeof crew.in); for (int k = 0; k < n; k++) { crew.in[k] = 1; crew.role[k] = roles[k] == 'p' ? R_COP : R_RACER; crew.car[k] = catalog->ncar - 1 - k; crew.skin[k] = k; crew.view[k] = k == 2 ? V_FAR : V_CHASE; } together = 1; }
#endif

int main(void) {
    vid_set_mode(DM_640x480, PM_RGB565); bfont_draw_str(vram_s + 640 * 228 + 220, 640, 1, "REDLINE ATLAS"); printf("RA start\n");
    char *ui = load("UI.BIN", NULL); if (!ui || memcmp(ui, "RLU2", 4)) fail("Cannot read UI.BIN from the CD");
    catalog = load("CATALOG.BIN", NULL); if (!catalog || memcmp(catalog->magic, "RLK3", 4) || !catalog->ntrack || !catalog->ncar || !catalog->nsong) fail("Cannot read CATALOG.BIN from the CD");
    if (render_init((uint8_t *)ui) < 0) fail("Not enough video memory");
    { size_t n; char *f = load_if("TITLE.BIN", &n, 0); if (f && !pics_from(f, n, &title, 1)) for (int i = 0; i < 3; i++) { pvr_wait_ready(); render_frame(show_title, 0, 0); } free(f); }
    { size_t n; char *f = load_if("DIALS.BIN", &n, 0); if (f) pics_from(f, n, dialpic, NDIAL); free(f); f = load_if("FX.BIN", &n, 0); if (f) { Pic two[2] = { fxpic, spikepic }; pics_from(f, n, two, 2); fxpic = two[0]; spikepic = two[1]; } free(f); f = load_if("FONT.BIN", &n, 0); if (f && n >= 224 + 512 * 512 * 2) render_font((uint8_t *)f); free(f); f = load_if("WORDS.BIN", &n, 0); if (f) lang_words(f, n); }
    flashrom_syscfg_t sys; if (flashrom_get_syscfg(&sys) >= 0 && sys.language == FLASHROM_LANG_GERMAN) opt.lang = GERMAN;
    vmu_load(); lang = opt.lang; codriver = !opt.nodriver; game_dials = !opt.nodials; mirror_mode = opt.mirror; speech_load(); sound_init(ui); free(ui); if (!opt.career.nown) opt.career.money = 0; g.dir = 1; if (catalog->nfilm) play_film(0);
    { size_t n; CarHead *h = load_if("HELI.BIN", &n, 0); if (h && (n < sizeof *h || memcmp(h->magic, "RLC3", 4))) { free(h); h = NULL; } if (h) render_car(HELI, h, 0); }
    to_menu(S_TITLE); pvr_wait_ready(); pvr_wait_render_done(); pic_free(&title);
    printf("RA ready: %d tracks, %d cars, %d civil, %d police, %d songs\n", (int)catalog->ntrack, (int)catalog->ncar, (int)catalog->ncivil, (int)catalog->npolice, (int)catalog->nsong); malloc_stats();
    uint64_t last = timer_us_gettime64(), mark = last, busy = 0, worst = 0; int frames = 0, maxq = 0, most = 0, was = S_DRIVE;
    for (;;) {
        uint64_t t = timer_us_gettime64(); float dt = clampf((t - last) * 1e-6f, 0, 0.1f); last = t; Input in; read_input(&in); g.events = 0;
#ifdef RA_TOUR                                           /* make TOUR=1: shows every menu, then drives every track by itself, for pictures and measuring */
        static float tt = 21; static int step = RA_TOUR - 2; const float len = step < 7 ? 2.5f : step == 8 ? 14 : step > 8 && step < 14 ? 24 : 14; tt += dt;
        if (step < 0 || tt > len) {
            if (step == 8) printf("RA by hand: %d players, %d police, %d laps, menu %d\n", g.party, g.cops, g.laps, menu);
            press_t = -1; tt = 0; step++; int n = catalog->ntrack; printf("RA step %d\n", step); book = -1;
            if (step == 0) to_menu(S_TITLE); else if (step == 1) { menu = S_MAIN; pick = 0; } else if (step == 2) { menu = S_BOOK; if (!opt.career.nown) career_buy(&opt.career, car_entry(0)); opt.career.money = 12500; opt.career.medal[0] = 3; opt.career.medal[1] = 2; opt.career.event = 1; }
            else if (step == 3) { menu = S_GARAGE; garage_car = 0; garage_row = 1; show_car(0, 0, 1); } else if (step == 4) { begin(1); menu = S_TRACK; opt.track = n - 1; }
            else if (step == 5) { use_track(opt.track); menu = S_CAR; opt.car = catalog->ncar - 1; show_car(opt.car, 0, 1); } else if (step == 6) { menu = S_SETUP; pick = 0; opt.mode = M_GETAWAY; }
            else if (step == 7) { book = 0; ev = career_event(0, catalog->ntrack); use_track(ev.track); begin(0); g.count = .5f; }      /* and its end, below */
            else if (step == 8) { opt.lang = lang = ENGLISH; press_t = 0; press_n = 0; memset(&crew, 0, sizeof crew); crew.rivals = 2; opt.laps = 3; to_menu(S_MAIN); }
            else if (step < 14) { static const char *const who[] = { "rr", "rp", "rrp", "rprp", "rrrr" }; const int m = step - 9; opt.lang = lang = m & 1 ? GERMAN : ENGLISH; tour_crew((int)strlen(who[m]), who[m]); crew.rivals = m == 1 ? 0 : 2; opt.track = n - 1 - m % n; opt.time = m == 3 ? D_NIGHT : m == 1 ? D_DUSK : D_DAY; opt.rain = m == 2; opt.traffic = 1; opt.police = 1; opt.laps = 2; use_track(opt.track); begin(0); g.count = 2.5f; }
            else { together = 0; int k = step - 14; data_sheet = 0; opt.lang = lang = k & 1 ? ENGLISH : GERMAN; static const uint8_t md[] = { M_GETAWAY, M_PATROL, M_RACE, M_GETAWAY, M_KNOCKOUT, M_TRIAL }; opt.track = n - 1 - k / 2 % n; opt.car = (k + catalog->ncar - 1) % catalog->ncar; opt.time = k % NTIME; opt.rain = k % 5 == 2 || k % 5 == 4; mirror_mode = k & 1; opt.mode = md[k % 6]; opt.traffic = 2; opt.police = 1; opt.view = k % 7 == 6 ? V_BUMPER : V_CHASE; use_track(opt.track); begin(0); g.count = 1.5f; }
        }
        if (step != 8) memset(&in, 0, sizeof in);
        if (step == 1 && tt > 1.2f && menu == S_MAIN) { menu = S_OPTIONS; pick = 6; }
        if (step > 8 && step < 14 && tt > 20 && g.party && g.state == S_DRIVE) { g.state = S_FINISH; g.count = 1.5f; }
        if (step == 5 && tt > 1.2f && sheet[0]) data_sheet = 1;
        if (step > 7 && !flying && !g.attract && carpic[P_DASH].mem && fmodf(tt, 6) > 3) g.view = V_COCKPIT; else if (step > 7 && !flying && g.view == V_COCKPIT) g.view = V_CHASE;
        if (step == 7 && !flying && tt > 7 && g.state == S_DRIVE) { g.state = S_FINISH; g.count = 0; cars[0].done = 1; cars[0].finish = g.t; cars[0].place = 1; for (int i = 1; i < g.ncar; i++) cars[i].place = i + 1; }
        if (step == 7 && tt > 11.5f && !g.attract) in.b = 1;
        if (step >= 7 && !g.party) { pilot(&cars[0], g.dir, 0, fast[cars[0].seg] * .95f, 1, &in.steer, &in.gas, &in.brake); }
#endif
        if (g.attract) { menu_frame(&in, dt); if (g.attract && g.view != V_SHOW) { Input none = { 0 }; uint32_t e = g.events; if (g.count > 1.2f && g.state == S_GRID) g.count = 1.2f; game_drive(&none, dt); g.events = e; } }
        else if (g.state == S_PAUSE && keys_open) { if (in.a || in.b || in.start) { keys_open = 0; g.events |= E_MENU; } }
        else if (g.state == S_PAUSE) {
            pick = cycle(pick, in.down - in.up, 4); if (in.down || in.up || in.a || in.b) g.events |= E_MENU;
            if (in.start || in.b || (in.a && pick == 0)) g.state = was; else if (in.a && pick == 1) begin(0); else if (in.a && pick == 2) keys_open = 1; else if (in.a) after_race();
        } else {
            if (flying) {                                /* once round the car, then the lights */
                fly_t += dt; g.view = V_FLIGHT; render_flight(flight_pts[flight_now], flight_n[flight_now], fly_t / flight_s[flight_now]);
                if (fly_t > flight_s[flight_now] || in.a || in.b || in.start) { flying = 0; g.view = opt.view == V_COCKPIT && !carpic[P_DASH].mem ? V_BUMPER : opt.view; memset(&in, 0, sizeof in); }
            } else {
            if (g.party) {
                static Input each[NHUMAN]; static const uint8_t after[] = { V_FAR, V_CHASE, V_BUMPER }; gone_pad = 0;
                for (int h = 0; h < g.party; h++) { const int k = crew.port[h]; each[h] = pads[k]; if (!there[k]) gone_pad = k + 1; if (each[h].y) g.who[h].view = crew.view[k] = after[g.who[h].view % 3]; }
#ifdef RA_TOUR
                gone_pad = 0; tour_pads(each);
#endif
                game_drive(each, dt); if (gone_pad && g.state != S_FINISH) in.start = 1;
            } else {
            if (in.y) { opt.view = cycle(g.view, 1, NVIEW); if (opt.view == V_COCKPIT && !carpic[P_DASH].mem) opt.view = V_CHASE; g.view = opt.view; }
            game_drive(&in, dt); }
            }
            if (!g.party && g.events & E_LAP && cars[0].best > 0) { float *b = best_of(g.track, g.reverse, 1); if (b && (!*b || cars[0].best < *b)) { *b = cars[0].best; g.newbest = 1; dirty = 1; } }
            if (book >= 0 && g.mode == M_TRIAL && g.state == S_DRIVE && cars[0].lap > ev.laps) { g.state = S_FINISH; g.count = 0; }
            if (g.state == S_FINISH && g.count > 2.2f) { settle(); if (in.a || in.start) begin(0); else if (in.b) after_race(); }
            else if (in.start && g.state != S_FINISH) { was = g.state; g.state = S_PAUSE; pick = 0; }
        }
        if (!flying && g.state != S_PAUSE) radio_frame(dt);
        speak(dt); sound_frame(); if (g.attract) autosave();
        uint64_t a = timer_us_gettime64(); pvr_wait_ready(); uint64_t b = timer_us_gettime64();
        render_frame(overlay, g.state == S_PAUSE ? 0 : dt, 1);
        uint64_t used = (a - t) + (timer_us_gettime64() - b); busy += used; if (used > worst) worst = used;
        if (stat_quads > maxq) maxq = stat_quads;
        if (stat_corners > most) most = stat_corners;
        if (++frames == 240) { printf("RA fps %.1f cpu %.1f ms worst %.1f quads %d corners %d KB v %.0f lap %d place %d\n", 240e6 / (double)(t - mark), (double)busy / 240e3, (double)worst / 1e3, maxq, most / 1024, (double)cars[0].vf, cars[0].lap, cars[0].place); mark = t; busy = worst = 0; frames = maxq = most = 0; }
    }
}
