/* Sodium Nights: start, menus, garage, controller, sound, memory card. (c) 2026 Pascal Papara, GPL v3 */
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
#include "render.h"
#include "lang.h"
KOS_INIT_FLAGS(INIT_DEFAULT);
#define AMBER 0xffffa028
#define ICE 0xff50d8ff
#define WHITE 0xffffffff
#define GREY 0xffa0a8b8

static void music_poll(void);
static file_t open_cd(const char *name) { char path[40]; snprintf(path, sizeof path, "/cd/%s", name); return fs_open(path, O_RDONLY); }
static int read_all(file_t f, void *to, size_t n) { size_t got = 0; while (got < n) { size_t k = n - got < 131072 ? n - got : 131072; ssize_t r = fs_read(f, (char *)to + got, k); if (r <= 0) return -1; got += r; music_poll(); } return 0; }
static void *load(const char *name, size_t *size) {
    file_t f = open_cd(name); if (f < 0) { printf("SN no %s\n", name); return NULL; }
    size_t n = fs_total(f); char *b = memalign(32, (n + 63) & ~31); if (b && read_all(f, b, n)) { free(b); b = NULL; }
    fs_close(f); if (!b) printf("SN cannot read %s\n", name); else if (size) *size = n;
    return b;
}
/* What is big has a place of its own for good. Taken and given back between the small things, the memory fell to pieces: after a race a car found no room, after another city the first one. */
typedef struct { uint8_t *at; size_t most; } Room;
static Room townroom, carroom, songroom, bedroom;
static void *load_to(const Room *r, const char *name, size_t *size) {
    file_t f = open_cd(name); if (f < 0) { printf("SN no %s\n", name); return NULL; }
    const size_t n = fs_total(f); const int ok = r->at && n <= r->most && !read_all(f, r->at, n); fs_close(f); if (!ok) { printf("SN cannot read %s\n", name); return NULL; }
    *size = n; return r->at;
}
static void room_for(Room *r, const char *name) { file_t f = open_cd(name); if (f < 0) return; if ((size_t)fs_total(f) > r->most) r->most = fs_total(f); fs_close(f); }
static int make_room(void) {
    uint32_t pictures = 0; char b[24];
    for (int i = 0; i < (int)catalog->ntown; i++) {
        TownHead h; file_t f = open_cd(town_entry(i)->file); if (f < 0) continue;
        if (!read_all(f, &h, sizeof h) && h.texdata <= (size_t)fs_total(f) && h.texbytes <= (size_t)fs_total(f)) { if (h.texdata > townroom.most) townroom.most = h.texdata; if (h.texbytes > pictures) pictures = h.texbytes; }
        fs_close(f);
    }
    for (int i = 0; i < (int)catalog->ncar; i++) room_for(&carroom, car_entry(i)->file);
    for (int i = 0; i < (int)catalog->nsong; i++) room_for(&songroom, song_entry(i)->file);
    for (int i = 0; i < 2; i++) { snprintf(b, sizeof b, "AMB%02d.BIN", i); room_for(&bedroom, b); }
    Room *const all[] = { &townroom, &carroom, &songroom, &bedroom }; for (int i = 0; i < 4; i++) if (all[i]->most && !(all[i]->at = memalign(32, all[i]->most + 64)) && i < 2) return -1;      /* without a song or the air of the city one can still race */
    return render_room(pictures);
}
static void fail(const char *why) { printf("SN failed: %s\n", why); vid_clear(120, 20, 20); bfont_draw_str(vram_s + 640 * 220 + 60, 640, 1, why); for (;;) thd_sleep(1000); }

/* ------------------------------------------------- what the player has */
#define NEVENTS 12
typedef struct { const char *name; uint8_t mode, laps, reverse, traffic, rivals, level, track; uint16_t prize; } Night;      /* track: which of the open or of the closed ones */
static const Night nights[NEVENTS] = {
    { "First Light", M_CIRCUIT, 1, 0, 0, 3, 0, 0, 1500 }, { "Warm Tyres", M_CIRCUIT, 2, 0, 1, 3, 0, 0, 2000 }, { "Quarter Past", M_DRAG, 1, 0, 0, 3, 0, 0, 2000 }, { "Sideways", M_DRIFT, 1, 0, 0, 0, 0, 0, 2500 },
    { "Last Man Out", M_KNOCKOUT, 3, 0, 1, 3, 1, 0, 3000 }, { "Clockwork", M_TRIAL, 1, 0, 0, 0, 1, 0, 3000 }, { "Against the Grain", M_CIRCUIT, 2, 1, 1, 3, 1, 0, 3500 }, { "Long Straight", M_DRAG, 2, 0, 1, 3, 2, 0, 4000 },
    { "Smoke Signals", M_DRIFT, 1, 1, 0, 0, 2, 0, 4500 }, { "Rush Hour", M_CIRCUIT, 3, 0, 1, 3, 2, 0, 5500 }, { "No Mercy", M_KNOCKOUT, 3, 1, 1, 3, 3, 0, 7000 }, { "Sodium King", M_CIRCUIT, 4, 0, 1, 3, 3, 0, 12000 } };
#define NOWN 8
typedef struct { char magic[4]; uint32_t cash; uint8_t done, car, lang, music, effects, manual, view, started, track, mode, laps, reverse, traffic, rivals, level, song; uint32_t own[NOWN]; Build build[NOWN]; struct { uint32_t id; float lap; } best[16]; uint8_t quiet, blur, feel, more; } Save;      /* quiet: nobody calls; blur: 0 light, 1 full, 2 off; feel of the stick: 0 normal, 1 soft, 2 direct */
static Save opt = { .magic = { 'S', 'N', 'S', '1' }, .cash = 3000, .music = 7, .effects = 10, .laps = 2, .traffic = 1, .rivals = 3 };
static int dirty; static volatile int saving;
#define SAVEFILE "SODIUM.S"
static uint32_t id_of(const char *s, int more) { uint32_t h = 2166136261u ^ (uint32_t)more; while (*s) h = (h ^ (uint8_t)*s++) * 16777619u; return h ? h : 1; }
static const uint32_t paints[] = { 0xb01018, 0xe05808, 0xf0c010, 0x40a020, 0x087860, 0x1058c0, 0x182878, 0x502090, 0xc03080, 0xe8e8ec, 0x909498, 0x404448, 0x101214, 0x703010, 0x20b0c8, 0xb0e020 };
#define NPAINT ((int)(sizeof paints / sizeof *paints))
static Build *build_of(int car) { return &opt.build[car % NOWN]; }
static int owned(int car) { return opt.own[car % NOWN] == id_of(car_entry(car)->name, 0); }
static void fresh(int car) { Build b = { .car = car, .rim = 1, .paint = paints[(car * 5 + 1) % NPAINT], .stripe = 0xffffff }; *build_of(car) = b; opt.own[car % NOWN] = id_of(car_entry(car)->name, 0); }
static void vmu_load(void) {
    maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD); void *b = NULL; int n = 0; vmu_pkg_t p;
    if (!vmu || vmufs_read(vmu, SAVEFILE, &b, &n) < 0 || !b) return;
    if (vmu_pkg_parse(b, n, &p) == 0 && p.data_len >= (int)offsetof(Save, quiet) && !memcmp(p.data, "SNS1", 4)) {
        memcpy(&opt, p.data, p.data_len < (int)sizeof opt ? p.data_len : (int)sizeof opt); opt.quiet &= 1; opt.blur %= 3; opt.feel %= 3; opt.lang %= NLANG; opt.music %= 11; opt.effects %= 11; opt.manual &= 1; opt.view %= NVIEW; opt.done = opt.done > NEVENTS ? NEVENTS : opt.done; opt.mode %= NMODE; opt.reverse &= 1; opt.traffic &= 1; opt.rivals = opt.rivals > 3 ? 3 : opt.rivals; opt.level &= 3; if (opt.laps < 1 || opt.laps > 9) opt.laps = 2;
        if (opt.track >= catalog->ntown) opt.track = 0;
        if (opt.car >= catalog->ncar) opt.car = 0;
        if (opt.song > catalog->nsong) opt.song = 0;
        if (opt.cash > 9999999) opt.cash = 9999999;
        for (int i = 0; i < NOWN; i++) for (int k = 0; k < NUPGRADE; k++) opt.build[i].up[k] &= 3;
        printf("SN saved game loaded\n");
    }
    free(b);
}
static void *vmu_write(void *arg) {
    static uint8_t icon[512]; static vmu_pkg_t p; uint8_t *b = NULL; int n = 0; maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
    if (vmu) {
        memset(&p, 0, sizeof p); strcpy(p.desc_short, "Sodium Nights"); strcpy(p.desc_long, "Sodium Nights"); strcpy(p.app_id, "SODIUMNIGHTS"); p.icon_cnt = 1; p.icon_data = icon; p.data = arg; p.data_len = sizeof(Save);
        static const uint16_t pal[4] = { 0xf113, 0xffa2, 0xffee, 0xf445 }; memcpy(p.icon_pal, pal, sizeof pal);
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { float d = hypotf(x - 19, y - 8); int c = d < 3 ? 2 : d < 6 ? 1 : (x > 7 && x < 10 && y > 6) || (y > 5 && y < 8 && x > 7 && x < 17) ? 3 : 0; if (x & 1) icon[y * 16 + x / 2] |= c; else icon[y * 16 + x / 2] = c << 4; }      /* a street lamp */
        int r = vmu_pkg_build(&p, &b, &n); if (r >= 0) r = vmufs_write(vmu, SAVEFILE, b, n, VMUFS_OVERWRITE);
        printf("SN save: %s, %d bytes\n", r < 0 ? "failed" : "ok", n); free(b);
    }
    saving = 0; return NULL;
}
static void autosave(void) { static Save s; if (!dirty || saving) return; dirty = 0; saving = 1; s = opt; if (!thd_create(1, vmu_write, &s)) saving = 0; }
static float *best_of(int t, int rev, int make) { uint32_t id = id_of(town_entry(t)->name, rev); for (int i = 0; i < 16; i++) if (opt.best[i].id == id) return &opt.best[i].lap; if (make) for (int i = 0; i < 16; i++) if (!opt.best[i].id) { opt.best[i].id = id; return &opt.best[i].lap; } return NULL; }

/* --------------------------------------------------------------- sound */
enum { SND_ENGINE, SND_SKID, SND_WIND, SND_CRASH, SND_BEEP, SND_GO, SND_MENU, SND_LAP, SND_SIREN, SND_RADIO, SND_COIN, SND_THUD, SND_NITRO, SND_SHIFT, SND_SCRAPE, SND_BLOW, SND_NITROHIT, SND_TURBO, SND_DRIFT, SND_SLIDE, SND_ROAD, SND_HUM, SND_PASS, SND_KNOCK, SND_BIN, NSND };       /* the first twelve are ours */
#define NOWNSND 12
#define SND_RATE 22050
static sfxhnd_t snd[NSND]; static int rate_of[NSND], base_of[NSND];
typedef struct { int ch; sfxhnd_t s; int rate; } Loop; static Loop l_engine[NHUMAN][2] = { { { .ch = -1 }, { .ch = -1 } }, { { .ch = -1 }, { .ch = -1 } } }, l_skid = { .ch = -1 }, l_wind = { .ch = -1 }, l_nitro = { .ch = -1 }, l_scrape = { .ch = -1 }, l_other = { .ch = -1 }, l_drift = { .ch = -1 }, l_slide = { .ch = -1 }, l_road = { .ch = -1 }, l_hum = { .ch = -1 }, l_turbo[NHUMAN] = { { .ch = -1 }, { .ch = -1 } };
enum { NCALL = 17 }; static sfxhnd_t blow[NHUMAN][4], calls[NCALL]; static int blow_rate[NHUMAN][4], blow_base[NHUMAN][4], turbo_of[NHUMAN], calls_of = -1;
static sfxhnd_t car_snd[NHUMAN][2]; static int car_rate[NHUMAN][2], car_base[NHUMAN][2], sound_car[NHUMAN] = { -1, -1 };
static snd_stream_hnd_t stream = SND_STREAM_INVALID; static const uint8_t *song; static uint32_t songbytes, songat; static int songvol = -1, song_now = -1;
static void *music_cb(snd_stream_hnd_t h, int want, int *got) {
    static uint8_t b[32768] __attribute__((aligned(32))); (void)h; int n = want < (int)sizeof b ? want : (int)sizeof b; if (!song) { memset(b, 0, n); *got = n; return b; }
    for (int k = 0; k < n; ) { uint32_t m = songbytes - songat; if (m > (uint32_t)(n - k)) m = n - k; memcpy(b + k, song + songat, m); k += m; songat += m; if (songat >= songbytes) songat = 0; }
    *got = n; return b;
}
/* two more streams from the memory: the air of the city, and single places beside the road */
typedef struct { snd_stream_hnd_t h; uint8_t *file; const uint8_t *from; uint32_t bytes, at; int vol, now; } Air; static Air bed = { SND_STREAM_INVALID, NULL, NULL, 0, 0, -1, -1 }, spot = { SND_STREAM_INVALID, NULL, NULL, 0, 0, -1, -1 };
static void *air_cb(snd_stream_hnd_t h, int want, int *got) {
    static uint8_t b[16384] __attribute__((aligned(32))); Air *a = h == bed.h ? &bed : &spot; int n = want < (int)sizeof b ? want : (int)sizeof b; *got = n; if (!a->from) { memset(b, 0, n); return b; }
    for (int k = 0; k < n; ) { uint32_t m = a->bytes - a->at; if (m > (uint32_t)(n - k)) m = n - k; memcpy(b + k, a->from + a->at, m); k += m; a->at += m; if (a->at >= a->bytes) a->at = 0; }
    return b;
}
static void air_stop(Air *a) { if (a->from) snd_stream_stop(a->h); a->from = NULL; a->now = a->vol = -1; }
static void air_start(Air *a, const uint8_t *from, uint32_t bytes, uint32_t rate, int now) { air_stop(a); if (a->h == SND_STREAM_INVALID || bytes < 4096) return; a->from = from; a->bytes = bytes & ~31u; a->at = 0; a->now = now; snd_stream_start_adpcm(a->h, rate, 0); snd_stream_volume(a->h, a->vol = 0); }
static void air_volume(Air *a, int vol) { vol = clampf(vol * opt.effects / 10, 0, 255); if (!a->from) return; if (vol != a->vol) snd_stream_volume(a->h, a->vol = vol); snd_stream_poll(a->h); }
static void music_poll(void) { if (stream != SND_STREAM_INVALID && song) snd_stream_poll(stream); if (bed.from) snd_stream_poll(bed.h); if (spot.from) snd_stream_poll(spot.h); }
static void music_play(int n) {
    if (n == song_now || n < 0 || n >= (int)catalog->nsong || stream == SND_STREAM_INVALID) return;
    if (song) snd_stream_stop(stream);
    song = NULL; song_now = -1; size_t size; uint8_t *songfile = load_to(&songroom, song_entry(n)->file, &size); if (!songfile) return;
    uint32_t rate; memcpy(&rate, songfile + 4, 4); memcpy(&songbytes, songfile + 8, 4); if (size < 96 || memcmp(songfile, "RLM1", 4) || songbytes < 64 || songbytes > size - 32) return;
    song = songfile + 32; songat = 0; song_now = n; songvol = -1; snd_stream_start_adpcm(stream, rate, 0);
}
static void channel_at(Loop *l, float pitch, int vol, int pan) {
    static int last[64]; if (l->ch < 0 || (vol <= 0 && last[l->ch & 63] <= 0)) return;
    last[l->ch & 63] = vol; if (vol < 0) vol = 0;
    vol = vol * opt.effects / 10; AICA_CMDSTR_CHANNEL(tmp, cmd, chan); cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = l->ch;
    chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL; chan->freq = (int)(l->rate * pitch); chan->vol = vol > 255 ? 255 : vol; chan->pan = pan; snd_sh4_to_aica(tmp, cmd->size);
}
static void loop_set(Loop *l, sfxhnd_t s, int rate) {
    if (l->ch < 0) { if (!s) return; l->ch = snd_sfx_chn_alloc(); } else snd_sfx_stop(l->ch);
    l->s = s; l->rate = rate; if (l->ch < 0 || !s) return;
    sfx_play_data_t d = { .chn = l->ch, .idx = s, .vol = 0, .pan = 128, .loop = 1, .freq = rate }; snd_sfx_play_ex(&d);
}
static void sounds_from(const char *name, sfxhnd_t *to, int *rate, int *base, int n) {
    size_t size; char *f = load(name, &size); if (!f) return;
    uint32_t many; memcpy(&many, f + 4, 4); const SoundRec *r = (const SoundRec *)(f + 8);
    if (size > 8 && !memcmp(f, "SNS1", 4) && many < 64 && 8 + many * sizeof *r <= size) for (uint32_t i = 0; i < many; i++, r++) {
        if (r->id >= (uint32_t)n || r->at > size || r->bytes > size - r->at || r->at & 31) continue;
        sfxhnd_t h = snd_sfx_load_raw_buf(f + r->at, r->bytes, r->rate & 0xffff, r->rate >> 31 ? 4 : 16, 1); if (h == SFXHND_INVALID) { printf("SN no room for sound %d\n", (int)r->id); continue; }
        if (to[r->id]) snd_sfx_unload(to[r->id]);
        to[r->id] = h; rate[r->id] = r->rate & 0xffff; base[r->id] = r->loop;
    }
    free(f);
}
static int points(size_t size) { const uint32_t *w = (const uint32_t *)spot.file; if (!w[1] || w[1] > 14) return 0; for (uint32_t i = 0; i < w[1]; i++) if (w[3 + 2 * i] > size - 128 || w[4 + 2 * i] > size - 128 - w[3 + 2 * i]) return 0; return 1; }
/* the voice: our own, spoken by a machine before, in the language of the player */
static const struct { const char *s; uint8_t call, vol; } called[] = { { "GO", 3, 220 }, { "LAST LAP", 4, 210 }, { "BEST LAP", 5, 200 }, { "PLACE 1", 6, 220 }, { "PLACE 2", 7, 210 }, { "PLACE 3", 8, 210 }, { "PLACE 4", 9, 210 }, { "YOU ARE OUT", 10, 210 }, { " CARS LEFT", 11, 200 }, { "PERFECT START", 13, 210 }, { "FINISH", 16, 210 } };
static float hush;
static void call(int n, int vol) {
    if (opt.quiet || g.attract) return;
    if (calls_of != opt.lang) { int r[NCALL] = { 0 }, b[NCALL] = { 0 }; calls_of = opt.lang; sounds_from(opt.lang == GERMAN ? "VOICE_D.BIN" : "VOICE_E.BIN", calls, r, b, NCALL); }
    if (calls[n]) { snd_sfx_play(calls[n], vol * opt.effects / 10, 128); hush = 1.1f; }
}
static void calling(float dt) {
    static uint32_t heard; static float rest, wrong; hush -= dt; rest -= dt; if (g.attract) { heard = g.said; return; }
    if (g.events & E_BEEP && g.count >= 1 && g.count < 4) call(3 - (int)g.count, 200);
    if (g.said != heard) { heard = g.said; const char *s = NULL; for (int h = 0; h < g.party && !s; h++) if (g.message[h] > 0) s = g.text[h]; for (unsigned i = 0; s && i < sizeof called / sizeof *called; i++) if (!strcmp(s, called[i].s) || (called[i].s[0] == ' ' && strstr(s, called[i].s))) { call(called[i].call, called[i].vol); rest = 2.5f; break; } }
    if (g.events & E_STYLE && rest < 0) for (int h = 0; h < g.party; h++) if (g.award[h] > 1.7f) { if (!strcmp(g.what[h], "ENDLESS SLIDE")) { call(14, 200); rest = 9; } else if (!strcmp(g.what[h], "CLOSE CALL, HEAD ON")) { call(15, 200); rest = 9; } }
    const Car *c = &cars[0]; wrong = g.state == S_DRIVE && c->vf > 5 && !c->done && (sinf(c->yaw) * dirx[c->seg] + cosf(c->yaw) * dirz[c->seg]) * g.dir < -.35f ? wrong + dt : 0; if (wrong > .8f && rest < 0) { call(12, 210); rest = 6; }
}
static void turbo_for(int h, const Build *b) {           /* the sound follows the stage and the engine */
    const int want = b && b->up[U_TURBO] ? b->up[U_TURBO] * 10 + (b->car * 2 + b->up[U_ENGINE]) % 5 : 0; if (want == turbo_of[h]) return;
    loop_set(&l_turbo[h], 0, 0); for (int i = 0; i < 4; i++) if (blow[h][i]) { snd_sfx_unload(blow[h][i]); blow[h][i] = 0; }
    turbo_of[h] = want; if (!want) return; char n[24]; snprintf(n, sizeof n, "TURB%02d.BIN", want); sounds_from(n, blow[h], blow_rate[h], blow_base[h], 4); loop_set(&l_turbo[h], blow[h][0], blow_rate[h][0]);
}
static void city_air(int n) { static int have = -1; if (have == n) return; have = n; air_stop(&bed); air_stop(&spot); size_t size; char b[24]; snprintf(b, sizeof b, "AMB%02d.BIN", n & 1); bed.file = load_to(&bedroom, b, &size); uint32_t w[2]; if (!bed.file) return; memcpy(w, bed.file + 4, 8); if (size < 96 || memcmp(bed.file, "RLM1", 4) || w[1] > size - 32) return; air_start(&bed, bed.file + 32, w[1], w[0], 0); }
static void sound_init(char *ui) {
    snd_stream_init(); const uint32_t *t = (const uint32_t *)(ui + 8); char *body = ui + 128 + 224 + 512 * 512 * 2;
    for (int i = 0; i < NOWNSND; i++) { rate_of[i] = SND_RATE; if (i == SND_SIREN || i == SND_RADIO) continue; if ((snd[i] = snd_sfx_load_raw_buf(body + t[2 * i], t[2 * i + 1], SND_RATE, 16, 1)) == SFXHND_INVALID) snd[i] = 0; }
    sounds_from("SOUNDS.BIN", snd, rate_of, base_of, NSND); loop_set(&l_other, snd[SND_ENGINE], SND_RATE); loop_set(&l_skid, snd[SND_SKID], rate_of[SND_SKID]); loop_set(&l_wind, snd[SND_WIND], rate_of[SND_WIND]); loop_set(&l_nitro, snd[SND_NITRO], rate_of[SND_NITRO]); loop_set(&l_scrape, snd[SND_SCRAPE], rate_of[SND_SCRAPE]);
    loop_set(&l_drift, snd[SND_DRIFT], rate_of[SND_DRIFT]); loop_set(&l_slide, snd[SND_SLIDE], rate_of[SND_SLIDE]); loop_set(&l_road, snd[SND_ROAD], rate_of[SND_ROAD]); loop_set(&l_hum, snd[SND_HUM], rate_of[SND_HUM]);
    stream = snd_stream_alloc(music_cb, 16384); bed.h = snd_stream_alloc(air_cb, 8192); spot.h = snd_stream_alloc(air_cb, 8192);
    size_t n; spot.file = load("POINTS.BIN", &n); if (spot.file && (n < 128 || memcmp(spot.file, "SNP1", 4) || !points(n))) { free(spot.file); spot.file = NULL; }
    printf("SN sound memory free: %d KB\n", (int)snd_mem_available() / 1024);
}
static void sound_for(int h, int car, int level) {
    const int want = car < 0 ? -1 : car * 4 + level; if (want == sound_car[h] && l_engine[h][0].s) return;
    sound_car[h] = want; for (int i = 0; i < 2; i++) { loop_set(&l_engine[h][i], 0, 0); if (car_snd[h][i]) { snd_sfx_unload(car_snd[h][i]); car_snd[h][i] = 0; } }
    if (car >= 0) { char b[24]; snprintf(b, sizeof b, "ENG%02d%d.BIN", car, level); sounds_from(b, car_snd[h], car_rate[h], car_base[h], 2); }
    if (car_snd[h][0]) for (int i = 0; i < 2; i++) loop_set(&l_engine[h][i], car_snd[h][i], car_rate[h][i]); else { loop_set(&l_engine[h][0], snd[SND_ENGINE], SND_RATE); car_base[h][0] = 3000; }
}
static void play(int s, int vol) { if (snd[s]) snd_sfx_play(snd[s], vol * opt.effects / 10, 128); }
static void sound_frame(void) {
    static const struct { uint16_t e; uint8_t s, vol; } map[] = { { E_CRASH, SND_CRASH, 180 }, { E_THUD, SND_THUD, 160 }, { E_BEEP, SND_BEEP, 190 }, { E_GO, SND_GO, 220 }, { E_LAP, SND_LAP, 190 }, { E_OUT, SND_LAP, 170 }, { E_CASH, SND_COIN, 200 }, { E_SHIFT, SND_SHIFT, 120 }, { E_NITRO, SND_NITROHIT, 190 }, { E_BLOWN, SND_BLOW, 220 }, { E_PERFECT, SND_COIN, 110 }, { E_MENU, SND_MENU, 170 } };
    for (unsigned i = 0; i < sizeof map / sizeof *map; i++) if ((g.events & map[i].e) && !(g.attract && map[i].e != E_MENU && map[i].e != E_CASH)) play(map[i].s, map[i].vol);
    static float gas_[NHUMAN]; static int turn_; for (int h = 0; h < g.party && !g.attract; h++) { const Car *p = &cars[h]; if (p->b.up[U_TURBO] && gas_[h] > .5f && (p->gas < .2f || (h == 0 && g.events & E_SHIFT)) && p->rpm > p->s.n->red * .55f) { const int k = 1 + turn_++ % 3; if (blow[h][k]) snd_sfx_play(blow[h][k], 150 * opt.effects / 10, g.party > 1 ? h ? 170 : 86 : 128); else play(SND_TURBO, 130); gas_[h] = 0; } gas_[h] += clampf(p->gas - gas_[h], -1, .06f); }
    if (g.events & E_KNOCK && !g.attract) { play(++turn_ & 1 ? SND_KNOCK : SND_BIN, 190); if (!snd[SND_KNOCK]) play(SND_THUD, 110); }
    const int on = !g.attract && (g.state == S_GRID || g.state == S_DRIVE || g.state == S_FINISH); float skid = 0, wind = 0, burn = 0, scrape = 0, slide = 0, road = 0, longest = 0; static float load_[NHUMAN];
    for (int h = 0; h < NHUMAN; h++) {
        const Car *p = &cars[h]; const int here = on && h < g.party; if (!here) { channel_at(&l_engine[h][0], 1, 0, 128); channel_at(&l_engine[h][1], 1, 0, 128); channel_at(&l_turbo[h], 1, 0, 128); continue; }
        load_[h] += (p->gas - load_[h]) * (p->gas > load_[h] ? .3f : .1f); const int pan = g.party > 1 ? h ? 170 : 86 : 128; const float v = fabsf(p->vf), k = g.party > 1 ? .75f : 1;
        for (int i = 0; i < 2; i++) { float pitch = clampf(p->rpm / (car_base[h][i] ? car_base[h][i] : 3500), .2f, 3.2f); channel_at(&l_engine[h][i], pitch, l_engine[h][i].s ? (int)(k * (i ? 26 + 84 * load_[h] : 74 + 26 * (1 - load_[h]))) : 0, pan); }
        const float spin = clampf(p->rpm / p->s.n->red, 0, 1.1f); channel_at(&l_turbo[h], .55f + .6f * spin, (int)(k * 85 * load_[h] * spin * spin), pan);
        if (fabsf(p->slip) > .16f && p->ground && v > 7 && snd[SND_DRIFT]) { slide = fmaxf(slide, clampf(fabsf(p->slip) * 2.4f, 0, 1) * fminf(1, .35f + p->skid)); longest = fmaxf(longest, p->drifttime); } else skid = fmaxf(skid, p->skid);
        if (p->ground) road = fmaxf(road, v);
        wind = fmaxf(wind, clampf((v - 14) * 1.7f, 0, 110)); burn = fmaxf(burn, p->burn); scrape = fmaxf(scrape, p->scrape);
    }
    static float gap_[NCAR]; for (int i = 0; on && i < NCAR; i++) { const Car *c = &cars[i]; if (i < g.party || !c->on) { gap_[i] = 0; continue; } const float d = gap_to(&cars[0], c), rel = fabsf(c->vf * c->way - cars[0].vf * g.dir); if (d * gap_[i] < 0 && fabsf(d) < 12 && fabsf(c->lat - cars[0].lat) < 6 && rel > 13) { const float s = (c->lat - cars[0].lat) * g.dir; if (snd[SND_PASS]) snd_sfx_play(snd[SND_PASS], (int)clampf(rel * 4, 60, 190) * opt.effects / 10, s > 0 ? 190 : 66); } gap_[i] = d; }
    static float slide_; slide_ += (slide - slide_) * .3f; const float deep = clampf((longest - 1) * .7f, 0, 1); channel_at(&l_drift, .92f + .16f * slide_, on ? (int)(slide_ * (125 - 50 * deep)) : 0, 128); channel_at(&l_slide, 1, on ? (int)(slide_ * 110 * deep) : 0, 128);
    channel_at(&l_road, clampf(.55f + road * .012f, .5f, 1.5f), on ? (int)clampf(road * 1.5f, 0, 62) : 0, 128); channel_at(&l_hum, clampf(.6f + road * .009f, .5f, 1.4f), on ? (int)clampf((road - 16) * 1.3f, 0, 48) : 0, 128);
    air_volume(&bed, on ? 90 : 0); if (spot.file && town) {  /* one of its places every 160 m, by turns left and right of the road */
        const uint32_t *w = (const uint32_t *)spot.file; const int n = (int)(cars[0].along / 160); const float d = fabsf(cars[0].along - (n + .5f) * 160); const int k = (n * 5 + g.town * 3) % w[1]; if (on && d < 78 && spot.now != n) air_start(&spot, spot.file + 128 + w[3 + 2 * k], w[4 + 2 * k], w[2], n);
        if (spot.from) { static int side_; const int side = ((n & 1) ? 1 : -1) * g.dir; if (side != side_ || spot.vol < 1) { side_ = side; snd_stream_pan(spot.h, side > 0 ? 190 : 66, side > 0 ? 190 : 66); } air_volume(&spot, on ? (int)(240 * clampf(1.15f - d / 78, 0, 1)) : 0); }
    }
    float near = 1e9f, rpm = 0; if (on) for (int i = g.party; i < NCAR; i++) if (cars[i].on && !cars[i].civil) { float d = hypotf(cars[i].x - cars[0].x, cars[i].z - cars[0].z); if (d < near) { near = d; rpm = cars[i].rpm; } }
    channel_at(&l_other, clampf(rpm / 3000, .3f, 3), near < 50 ? (int)(60 * (1 - near / 50)) : 0, 128); channel_at(&l_skid, 1, on ? (int)(skid * 125) : 0, 128); channel_at(&l_wind, 1, on ? (int)wind : 0, 128); channel_at(&l_nitro, 1, on ? (int)(burn * 130) : 0, 128); channel_at(&l_scrape, 1, on ? (int)(scrape * 120) : 0, 128);
    int want = (on ? 120 : 170) * opt.music / 10; if (hush > 0) want = want * 6 / 10; if (stream != SND_STREAM_INVALID && song) { if (want != songvol) snd_stream_volume(stream, songvol = want); snd_stream_poll(stream); }
}

/* ---------------------------------------------------------- controller */
#define NPORT 4
static Input pads[NHUMAN], one; static int there[NHUMAN], port[NHUMAN] = { 0, 1 };      /* one: all of them together; port: the socket a player sits at */
static void read_pads(void) {
    static uint32_t old_[NPORT]; static int sticky_[NPORT], stickx_[NPORT]; static Input raw[NPORT]; int on[NPORT], any = 0; memset(&one, 0, sizeof one);
    for (int k = 0; k < NPORT; k++) {
        Input *in = &raw[k]; memset(in, 0, sizeof *in); maple_device_t *dev = maple_enum_dev(k, 0); cont_state_t *s = dev && dev->info.functions & MAPLE_FUNC_CONTROLLER ? (cont_state_t *)maple_dev_status(dev) : NULL; on[k] = s != NULL; if (!s) { old_[k] = ~0u; continue; }
        any = 1; uint32_t b = s->buttons, p = b & ~old_[k]; old_[k] = b; float x = s->joyx / 128.0f; x = fabsf(x) < 0.1f ? 0 : (x - (x > 0 ? 0.1f : -0.1f)) / 0.9f; x *= opt.feel == 2 ? 1 : opt.feel ? fabsf(x) : 0.5f + 0.5f * fabsf(x); if (b & CONT_DPAD_LEFT) x = -1;
        if (b & CONT_DPAD_RIGHT) x = 1;
        in->steer = clampf(x, -1, 1); in->gas = s->rtrig / 255.0f; in->brake = s->ltrig / 255.0f; in->nitro = !!(b & CONT_A); in->hand = !!(b & CONT_B); in->down_shift = !!(p & CONT_X); in->up_shift = !!(p & CONT_Y); in->look = !!(b & CONT_DPAD_DOWN); in->view = !!(p & CONT_DPAD_UP); in->start = !!(p & CONT_START); in->a = !!(p & CONT_A); in->b = !!(p & CONT_B); in->x = !!(p & CONT_X); in->y = !!(p & CONT_Y);
        int sy = s->joyy < -60 ? -1 : s->joyy > 60, sx = s->joyx < -60 ? -1 : s->joyx > 60; in->up = (p & CONT_DPAD_UP) || (sy < 0 && sticky_[k] >= 0); in->down = (p & CONT_DPAD_DOWN) || (sy > 0 && sticky_[k] <= 0); in->left = (p & CONT_DPAD_LEFT) || (sx < 0 && stickx_[k] >= 0); in->right = (p & CONT_DPAD_RIGHT) || (sx > 0 && stickx_[k] <= 0); sticky_[k] = sy; stickx_[k] = sx;
        if (fabsf(in->steer) > fabsf(one.steer)) one.steer = in->steer;
        one.gas = fmaxf(one.gas, in->gas); one.brake = fmaxf(one.brake, in->brake); one.nitro |= in->nitro; one.hand |= in->hand; one.up_shift |= in->up_shift; one.down_shift |= in->down_shift; one.look |= in->look; one.view |= in->view;
        one.start |= in->start; one.a |= in->a; one.b |= in->b; one.x |= in->x; one.y |= in->y; one.up |= in->up; one.down |= in->down; one.left |= in->left; one.right |= in->right;
    }
    if (g.attract) { int n = 0, free_ = 0; for (int k = 0; k < NPORT; k++) if (on[k] && n < NHUMAN) port[n++] = k; for (; n < NHUMAN; n++) { for (int i = 0; i < n; i++) if (port[i] == free_) { free_++; i = -1; } port[n] = free_; } }      /* the first two that are plugged in play */
    else for (int h = 0; h < NHUMAN; h++) if (!on[port[h]]) for (int k = 0; k < NPORT; k++) if (on[k] && k != port[!h]) { port[h] = k; break; }      /* plugged in again somewhere else */
    for (int h = 0; h < NHUMAN; h++) { pads[h] = raw[port[h]]; there[h] = on[port[h]]; }
    if (!g.attract && g.party == 1) { pads[0] = one; there[0] = any; }      /* who plays alone may take any of them */
}

/* ------------------------------------------------------------- loading */
static const char *loading_what = "";
static void logo(float x, float y, float k) { slab(x - 172 * k, y + 50 * k, x + 176 * k, y + 54 * k, 4, 0x00ffa028, AMBER); text(x - text_width(1.5f * k, "SODIUM") / 2 - 24 * k, y - 14 * k, 1.5f * k, AMBER, "SODIUM"); text(x - text_width(1.0f * k, "N I G H T S") / 2 + 44 * k, y + 56 * k, 1.0f * k, WHITE, "N I G H T S"); }
static void loading(void) { logo(320, 170, 1); center(320, 330, .6f, WHITE, loading_what); center(320, 360, .42f, AMBER, "LOADING"); }
static void show_loading(const char *what) { loading_what = what; for (int i = 0; i < 3; i++) { pvr_wait_ready(); render_frame(loading, 0, 0); music_poll(); } pvr_wait_ready(); pvr_wait_render_done(); }
static uint8_t *townfile; static int town_now = -1; static file_t townat;
static int more(void *to, uint32_t n) { return read_all(townat, to, n); }
static int use_town(int n) {
    if (town_now == n && townfile) return 1;
    show_loading(town_entry(n)->name); render_drop_town(); townfile = NULL; town_now = -1; TownHead h; if ((townat = open_cd(town_entry(n)->file)) < 0) return 0;
    const uint32_t size = fs_total(townat); int ok = 0;
    if (!read_all(townat, &h, sizeof h) && !memcmp(h.magic, "SNT1", 4) && h.size <= size && h.texdata > sizeof h && h.texdata <= h.size && h.texdata <= townroom.most) { townfile = townroom.at; memcpy(townfile, &h, sizeof h); ok = !read_all(townat, townfile + sizeof h, h.texdata - sizeof h) && !town_check(townfile, size) && !render_town(townfile, more); }
    fs_close(townat); if (!ok) { printf("SN city %d refused\n", n); render_drop_town(); townfile = NULL; return 0; }
    town_now = g.town = n; printf("SN city %s: %d KB, %d places, %d things, %d textures, texture memory free %d KB\n", town->name, (int)h.texdata / 1024, nnode, (int)town->nthing, (int)town->ntex, (int)pvr_mem_available() / 1024); return 1;
}
static Build held[NRACER]; static int holds[NRACER], held_civil[NCAR], held_rim[NRACER]; static size_t carsize; static int carfile_of = -1;
static const uint8_t *car_file(int car) { if (carfile_of == car) return carroom.at; carfile_of = -1; const uint8_t *f = load_to(&carroom, car_entry(car)->file, &carsize); if (f) carfile_of = car; return f; }
static uint8_t *rimfile; static size_t rimsize;
static void use_rim(int slot, int rim) {
    const uint32_t *w = (const uint32_t *)rimfile; if (!w || rimsize < 2048 || memcmp(w, "SNW1", 4) || !w[1] || w[1] > 64) return;
    rim %= w[1]; if (held_rim[slot] == rim + 1) return;
    uint32_t at = w[2 + 2 * rim], n = w[3 + 2 * rim]; if (at & 31 || at > rimsize || n > rimsize - at || render_rim(slot, rimfile + at, n)) { printf("SN rim %d refused\n", rim); held_rim[slot] = 0; return; } held_rim[slot] = rim + 1;
}
static int same_shape(const Build *a, const Build *b) { return a->car == b->car && a->kit == b->kit && a->hood == b->hood && a->spoiler == b->spoiler && a->roof == b->roof; }
static int use_car(int slot, const Build *b) {           /* only what is other than before */
    use_rim(slot, b->rim); if (holds[slot] && same_shape(b, &held[slot])) { if (b->vinyl != held[slot].vinyl || b->paint != held[slot].paint || b->stripe != held[slot].stripe) { const uint8_t *f = car_file(b->car); if (f) render_paint(slot, f, b); } held[slot] = *b; return 1; }
    const uint8_t *f = car_file(b->car); holds[slot] = 0; if (!f || render_car(slot, f, carsize, b)) { printf("SN car %d refused\n", b->car); return 0; } held[slot] = *b; holds[slot] = 1; return 1;
}

/* --------------------------------------------------------------- races */
static uint32_t dice = 12345; static int roll(int n) { dice = dice * 1103515245 + 12345; return n > 0 ? (int)((dice >> 16) % n) : 0; }
enum { S_TITLE, S_MAIN, S_NIGHTS, S_CARS, S_TUNE, S_QUICK, S_DUO, S_OPT, S_KEYS }; static int keys_open, let_go;
static int menu, pick, from_menu, night = -1, settled, won, paid, styled; static float goal_time; static int goal_points; static uint8_t duo[2]; static float menu_t, warn_t; static const char *warning = "";
static int find_town(int closed) { for (int i = 0; i < (int)catalog->ntown; i++) if (!!town_entry(i)->closed == closed) return i; return -1; }
static const CarNum *num[NRACER]; static Build grid[NRACER];
static void rival_build(Build *b, int level, int salt) {
    const int car = roll(catalog->ncar); const CarEntry *e = car_entry(car); memset(b, 0, sizeof *b); b->car = car; b->paint = paints[roll(NPAINT)]; b->stripe = paints[roll(NPAINT)]; b->vinyl = roll(e->nvinyl ? e->nvinyl : 1); b->rim = 1 + roll(catalog->nrim); b->neon = level || roll(2) ? 1 + roll(8) : 0;
    if (e->nkit) b->kit = e->kits[roll(e->nkit)]; if (e->nhood) b->hood = e->hoods[roll(e->nhood)]; if (e->nspoiler) b->spoiler = e->spoilers[roll(e->nspoiler)];
    for (int k = 0; k < NUPGRADE; k++) b->up[k] = clampf(level + (roll(3) == 0) - (roll(3) == 0), 0, 3); b->up[U_NITRO] = level > 0 ? level : salt & 1;
}
static void begin(int attract, int rivals) {             /* the cars of the players are in grid[] already */
    render_smear(0);
    show_loading(town_entry(opt.track)->name); if (!use_town(opt.track)) { night = -1; menu = S_MAIN; g.attract = 1; return; }
    g.town = opt.track; g.attract = attract; if (attract) { g.party = 1; for (int i = 0; i < NRACER; i++) rival_build(&grid[i], 1, i); rivals = 3; }
    const int n = g.party + rivals > NRACER ? NRACER : g.party + rivals; dice ^= (uint32_t)timer_us_gettime64(); if (!attract) for (int i = g.party; i < n; i++) rival_build(&grid[i], (int)g.level, i);
    for (int c = 0; c < (int)catalog->ncar; c++) for (int i = 0; i < n; i++) if (grid[i].car == c) use_car(i, &grid[i]);      /* each file once */
    for (int i = 0; i < n; i++) num[i] = &car_entry(grid[i].car)->num;
    static const CarNum *civil[NCIVIL]; int nciv = 0; if (g.traffic) for (int i = 0; i < NCIVIL && catalog->ncivil; i++) { const int k = roll(catalog->ncivil), slot = NRACER + i; if (held_civil[slot] == 0 || roll(3) == 0) { size_t s; uint8_t *f = load(civil_entry(k)->file, &s); held_civil[slot] = f && !render_civil(slot, f, s, roll(4)) ? k + 1 : 0; free(f); } civil[i] = &civil_entry(held_civil[slot] ? held_civil[slot] - 1 : 0)->num; nciv++; }
    render_reset(); game_start(grid, num, n, civil, nciv); g.view = opt.view; g.look = 0; settled = won = paid = styled = 0;
    if (!attract) { for (int h = 0; h < g.party; h++) sound_for(h, grid[h].car, grid[h].up[U_ENGINE]), turbo_for(h, &grid[h]); if (g.party < 2) sound_for(1, -1, 0), turbo_for(1, NULL); city_air(g.town); goal_time = par_time(&cars[0].s) * (1.16f - .035f * g.level); goal_points = (int)(town->closed ? 9000 + 5000 * g.level : 6000); if (catalog->nsong) music_play(opt.song ? opt.song - 1 : catalog->nsong > 1 ? 1 + roll(catalog->nsong - 1) : 0); }
    render_smear(!attract && g.party < 2 && g.blur > 1);
    printf("SN start: %s, mode %d, %d cars, texture memory free %d KB, goal %.1f s\n", town->name, g.mode, n, (int)pvr_mem_available() / 1024, (double)goal_time);
}
static void begin_night(int n) {
    const Night *e = &nights[n]; night = n; const int open = e->mode == M_DRAG; int t = find_town(!open); if (t < 0) t = 0;
    opt.track = t; g.party = 1; g.mode = e->mode; g.laps = e->laps; g.reverse = e->reverse; g.traffic = e->traffic; g.level = e->level; grid[0] = *build_of(opt.car); grid[0].manual = opt.manual; begin(0, e->rivals);
}
static void begin_quick(int players) {
    night = -1; g.party = players; g.mode = opt.mode; g.laps = opt.laps; g.reverse = opt.reverse; g.traffic = opt.traffic; g.level = opt.level;
    for (int h = 0; h < players; h++) { int c = players > 1 ? duo[h] % catalog->ncar : opt.car; if (owned(c)) grid[h] = *build_of(c); else grid[h] = (Build){ .car = c, .rim = 1 + h, .paint = paints[(c * 5 + 3) % NPAINT], .up = { [U_NITRO] = 1 } }; if (players > 1) { if (h) grid[h].paint = paints[(c * 5 + 6) % NPAINT]; memcpy(grid[h].up, (uint8_t[NUPGRADE]){ 1, 1, 1, 1, 1, 1, 1 }, NUPGRADE); } grid[h].manual = opt.manual; } begin(0, opt.rivals);
}
/* the garage: one car on a floor of our own */
static Build shown;
static void show_car(const Build *b) { shown = *b; render_smear(0); pvr_wait_ready(); pvr_wait_render_done(); use_car(0, b); memset(cars, 0, sizeof cars); Car *c = &cars[0]; c->on = 1; c->b = *b; c->s = spec_of(&car_entry(b->car)->num, b); g.attract = 1; g.state = S_MENU; }
static int in_garage(void) { return g.attract && menu >= S_MAIN; }
static void to_menu(int m) { menu = m; pick = 0; menu_t = 0; night = m == S_NIGHTS ? opt.done < NEVENTS ? opt.done : NEVENTS - 1 : -1; g.party = 1; if (m == S_TITLE) { g.mode = M_CIRCUIT; g.laps = 9; g.traffic = 1; g.level = 1; g.reverse = 0; opt.track = find_town(1) < 0 ? 0 : find_town(1); begin(1, 3); } else { if (!opt.started) opt.car = opt.car % catalog->ncar; Build b = *build_of(opt.car); if (!owned(opt.car)) { b = (Build){ .car = opt.car, .rim = 1, .paint = paints[(opt.car * 5 + 1) % NPAINT], .stripe = 0xffffff }; } show_car(&b); } if (catalog->nsong) music_play(0); }
static void settle(void) {
    if (settled) return;
    settled = 1; const Car *c = &cars[0]; styled = (int)c->style; if (night >= 0) {
        const Night *e = &nights[night]; won = c->place == 1; if (g.mode == M_TRIAL) won = town->closed ? c->best > 0 && c->best <= goal_time : c->finish > 0 && c->finish <= goal_time; if (g.mode == M_DRIFT) won = styled >= goal_points; if (g.mode == M_KNOCKOUT) won = won && !c->out;
        if (won) { paid = e->prize; if (opt.done == night) opt.done++; } else paid = e->prize / (g.ncar > 1 && c->place == 2 && !c->out ? 5 : 12);
    } else if (g.party == 1) paid = g.ncar > 1 && c->place == 1 ? 600 + 200 * (int)g.level : 150;
    if (g.party == 1) { paid += styled / 12; opt.cash += paid; g.events |= E_CASH; } if (g.party == 1 && c->best > 0) { float *b = best_of(g.town, g.reverse, 1); if (b && (!*b || c->best < *b)) *b = c->best; } dirty = 1;
}

/* --------------------------------------------------------------- menus */
enum { R_PAINT, R_VINYL, R_STRIPE, R_KIT, R_HOOD, R_SPOILER, R_ROOF, R_RIM, R_NEON, R_UP, NROW = R_UP + NUPGRADE };
static const char *const rows_[NROW] = { "Paint", "Vinyl", "Vinyl colour", "Body kit", "Hood", "Spoiler", "Roof", "Rims", "Neon", "Engine", "Turbo", "Gearbox", "Tyres", "Brakes", "Weight", "Nitrous" };
static const char *const modes[NMODE] = { "CIRCUIT", "KNOCKOUT", "TIME TRIAL", "DRIFT", "DRAG" }, *const hints[NMODE] = { "First over the line", "The last of each lap is out", "Against the clock", "Points for going sideways", "Straight ahead, shift right" };
static const uint16_t prices[NROW] = { 200, 400, 200, 900, 500, 500, 500, 700, 600, 2200, 2400, 1400, 1300, 1000, 1500, 1600 };
static Build trial; static int choice;                   /* what is shown in the garage but not yet bought */
static int cycle(int v, int by, int n) { return n < 1 ? 0 : (v + by % n + n) % n; }
static int step_list(int now, const uint8_t *l, int n, int by) { if (n < 1) return 0; int i = 0; while (i < n && l[i] != now) i++; if (i == n) i = 0; return l[cycle(i, by, n)]; }
static int row_price(int r) { const Build *b = build_of(opt.car); if (r >= R_UP) { int l = b->up[r - R_UP]; return l < 3 ? prices[r] * (l + 1) : 0; } return prices[r]; }
static int changed(int r) { const Build *a = build_of(opt.car), *b = &trial; switch (r) { case R_PAINT: return a->paint != b->paint; case R_VINYL: return a->vinyl != b->vinyl; case R_STRIPE: return a->stripe != b->stripe; case R_KIT: return a->kit != b->kit; case R_HOOD: return a->hood != b->hood; case R_SPOILER: return a->spoiler != b->spoiler; case R_ROOF: return a->roof != b->roof; case R_RIM: return a->rim != b->rim; case R_NEON: return a->neon != b->neon; default: return a->up[r - R_UP] < 3; } }
static void alter(int r, int by) {
    const CarEntry *e = car_entry(trial.car); Build *b = &trial; int i;
    switch (r) {
        case R_PAINT: case R_STRIPE: { uint32_t *p = r == R_PAINT ? &b->paint : &b->stripe; for (i = 0; i < NPAINT && paints[i] != *p; i++) { } *p = paints[cycle(i == NPAINT ? 0 : i, by, NPAINT)]; break; }
        case R_VINYL: b->vinyl = cycle(b->vinyl, by, e->nvinyl); break; case R_KIT: b->kit = step_list(b->kit, e->kits, e->nkit, by); break; case R_HOOD: b->hood = step_list(b->hood, e->hoods, e->nhood, by); break; case R_SPOILER: b->spoiler = step_list(b->spoiler, e->spoilers, e->nspoiler, by); break; case R_ROOF: b->roof = step_list(b->roof, e->roofs, e->nroof, by); break;
        case R_RIM: b->rim = cycle(b->rim, by, catalog->nrim); break; case R_NEON: b->neon = cycle(b->neon, by, 9); break; default: break;
    }
}
static const char *row_value(int r, char *s) {
    const Build *b = &trial; switch (r) { case R_PAINT: case R_STRIPE: return ""; case R_VINYL: if (!b->vinyl) return "none"; sprintf(s, "style %d", b->vinyl); return s; case R_KIT: if (!b->kit) return "stock"; sprintf(s, b->kit >= WIDEKIT ? "wide body %d" : "style %d", b->kit >= WIDEKIT ? b->kit - WIDEKIT + 1 : b->kit); return s; case R_HOOD: case R_SPOILER: case R_ROOF: { int k = r == R_HOOD ? b->hood : r == R_SPOILER ? b->spoiler : b->roof; if (!k) return "stock"; sprintf(s, "style %d", k); return s; } case R_RIM: if (!b->rim) return "stock"; sprintf(s, "style %d", b->rim); return s; case R_NEON: return b->neon ? "on" : "off"; default: if (!b->up[r - R_UP]) return "stock"; sprintf(s, "level %d", b->up[r - R_UP]); return s; }
}
static void panel(float x0, float y0, float x1, float y1) { box(x0, y0, x1, y1, 0xb0080a12, 0xd0030408); line(x0, y0, x1, y0, 2, AMBER); }
static void foot(const char *s) { slab(0, 446, 640, 470, 0, 0xc0000000, 0x40000000); text(40, 449, .42f, 0xffd0d8e8, "%s", s); }
static void cash(void) { char b[24]; sprintf(b, "$ %d", (int)opt.cash); text(606 - text_width(.62f, b), 22, .62f, 0xff70ff90, "%s", b); }
static void heading(const char *s) { slab(0, 18, 330, 52, 14, 0xe0000000, 0x00000000); text(40, 17, .9f, AMBER, "%s", s); }
static void item(float x, float y, float w, int on, const char *l, const char *v, int spin) { if (on) slab(x - 10, y - 1, x + w, y + 20, 6, 0xd0a04808, 0x30a04808); text(x, y, .48f, on ? WHITE : GREY, "%s", l); if (v) { float q = text_width(.48f, v); text(x + w - 18 - q, y, .48f, on ? WHITE : 0xffc8d0e0, "%s", v); if (on && spin) { text(x + w - 34 - q, y, .48f, AMBER, "<"); text(x + w - 12, y, .48f, AMBER, ">"); } } }
static void bar(float x, float y, const char *l, float v, float was) { text(x, y, .38f, GREY, "%s", l); slab(x, y + 17, x + 170, y + 23, 2, 0x80303848, 0x80303848); slab(x, y + 17, x + 170 * clampf(v, 0, 1), y + 23, 2, 0xff803808, AMBER); if (v > was + .002f) slab(x + 170 * was, y + 17, x + 170 * clampf(v, 0, 1), y + 23, 2, 0xff40ff80, 0xff40ff80); }
static void sheet(const Build *b, float x, float y) { Spec s = spec_of(&car_entry(b->car)->num, b), o = spec_of(&car_entry(b->car)->num, owned(b->car) ? build_of(b->car) : b); char t[24]; panel(x - 14, y - 10, x + 190, y + 100); sprintf(t, "%d km/h", (int)(s.top * 3.6f)); bar(x, y, "top speed", (s.top - 45) / 55, (o.top - 45) / 55); text(x + 172 - text_width(.38f, t), y, .38f, WHITE, "%s", t); bar(x, y + 32, "acceleration", s.accel / 16, o.accel / 16); bar(x, y + 64, "grip", (s.grip - .7f) / .55f, (o.grip - .7f) / .55f); }
static const char *result_name(int i, char *b) { if (i < g.party) { if (g.party == 1) return "You"; sprintf(b, "Player %d", i + 1); return b; } sprintf(b, "Rival %d", i - g.party + 1); return b; }
static void results(void) {
    char b[64]; panel(120, 60, 520, 400); center(320, 74, .9f, AMBER, night >= 0 ? won ? "NIGHT PASSED" : "NOT TONIGHT" : g.party == 1 && g.ncar > 1 && cars[0].place == 1 ? "YOU WIN" : "RESULTS"); float y = 128;
    for (int k = 0; k < g.ncar; k++) { int i = g.order[k]; const Car *c = &cars[i]; char n[24]; uint32_t col = i < g.party ? WHITE : GREY; text(150, y, .5f, k ? col : AMBER, "%d", k + 1); text(184, y, .5f, col, "%s", result_name(i, n)); if (c->out) strcpy(b, "out"); else if (g.mode == M_DRIFT) sprintf(b, "%d", (int)c->style); else if (c->done) clock_text(b, c->finish); else strcpy(b, "-"); text(490 - text_width(.5f, b), y, .5f, col, "%s", b); y += 26; }
    y += 8; if (g.mode == M_TRIAL && cars[0].best > 0) { clock_text(b, cars[0].best); text(150, y, .46f, GREY, "best lap"); text(490 - text_width(.46f, b), y, .46f, WHITE, "%s", b); y += 24; }
    if (night >= 0 && (g.mode == M_TRIAL || g.mode == M_DRIFT)) { if (g.mode == M_DRIFT) sprintf(b, "%d", goal_points); else clock_text(b, goal_time); text(150, y, .46f, GREY, "goal"); text(490 - text_width(.46f, b), y, .46f, ICE, "%s", b); y += 24; }
    if (g.party == 1) { sprintf(b, "%d", styled); text(150, y, .46f, GREY, "style"); text(490 - text_width(.46f, b), y, .46f, ICE, "%s", b); y += 24; sprintf(b, "+$ %d", paid); text(150, y, .56f, GREY, "prize"); text(490 - text_width(.56f, b), y, .56f, 0xff70ff90, "%s", b); }
    foot(night >= 0 && won ? "A next    B back" : "A again    B back");
}
static void keys_page(void) {
    static const char *const k[][2] = { { "Stick, left and right", "steer" }, { "R", "throttle" }, { "L", "brake, backwards" }, { "A", "nitrous" }, { "B", "handbrake, to slide" }, { "Y", "gear up" }, { "X", "gear down" }, { "Up", "camera" }, { "Down", "look back" }, { "START", "pause" } };
    heading("CONTROLS"); panel(60, 66, 580, 396); for (int i = 0; i < 10; i++) { float y = 80 + i * 28; text(84, y, .5f, AMBER, "%s", k[i][0]); text(320, y, .5f, WHITE, "%s", k[i][1]); }
    text(84, 366, .42f, GREY, "X and Y only with gears set to manual"); foot("B back");
}
static void overlay(void) {
    char b[64]; if (!g.attract) {
        if (g.state == S_FINISH && g.count > 2) { results(); return; }
        if (g.state == S_PAUSE && keys_open) { box(0, 0, 640, 480, 0xc0000000, 0xc0000000); keys_page(); return; }
        hud(); if (g.state == S_PAUSE) { static const char *const p[] = { "Go on", "Again", "Controls", "Leave" }; box(0, 0, 640, 480, 0x90000000, 0x90000000); panel(210, 150, 430, 330); center(320, 162, .8f, AMBER, "PAUSE"); for (int i = 0; i < 4; i++) item(240, 208 + i * 28, 170, pick == i, p[i], NULL, 0); for (int h = 0; h < g.party; h++) if (!there[h] && g.party > 1) { sprintf(b, "Controller %d is missing", port[h] + 1); center(320, 340 + h * 24, .5f, 0xffff5040, b); } } return;
    }
    if (menu == S_TITLE) { box(0, 0, 640, 200, 0xc0000000, 0x00000000); logo(320, 64, 1.25f); if (fmodf(menu_t, 1.2f) < .8f) center(320, 380, .7f, WHITE, "PRESS START"); center(320, 424, .44f, WHITE, "A Dreamcast game by Pascal Papara"); center(320, 446, .36f, GREY, "2026 Pascal Papara  -  free software, GPL v3"); return; }
    if (menu != S_NIGHTS || 1) cash();
    switch (menu) {
    case S_MAIN: { static const char *const p[] = { "NIGHTS", "QUICK RACE", "TWO PLAYERS", "GARAGE", "OPTIONS" }, *const q[] = { "12 races through the dark, for cash and names", "Your car, your rules", "Side by side on one screen", "Paint, parts and power", "Language, sound, controls" }; logo(170, 40, .72f); for (int i = 0; i < 5; i++) { float y = 170 + i * 42; if (pick == i) slab(20, y - 3, 330, y + 32, 10, 0xe0a04808, 0x00a04808); text(pick == i ? 48 : 40, y, .76f, pick == i ? WHITE : GREY, "%s", p[i]); } text(40, 398, .42f, ICE, "%s", q[pick]); foot("A choose    B back"); break; }
    case S_NIGHTS: { heading("NIGHTS"); panel(24, 66, 330, 436); for (int i = 0; i < NEVENTS; i++) { const Night *e = &nights[i]; int open = i <= opt.done; float y = 76 + i * 29.5f; if (i == night) slab(26, y - 2, 330, y + 24, 6, 0xd0a04808, 0x30a04808); text(40, y, .46f, i == night ? open ? WHITE : 0xffb0b8c8 : open ? 0xffd0d8e8 : 0xff505868, "%d  %s", i + 1, word(e->name)); if (i < opt.done) { line(300, y + 12, 305, y + 18, 3, 0xff70ff90); line(305, y + 18, 315, y + 5, 3, 0xff70ff90); } }
        const Night *e = &nights[night]; panel(350, 250, 620, 436); text(366, 258, .62f, WHITE, "%s", e->name); text(366, 286, .5f, AMBER, "%s", modes[e->mode]); text(366, 310, .40f, GREY, "%s", hints[e->mode]); int t = find_town(e->mode != M_DRAG); if (t < 0) t = 0; text(366, 334, .42f, WHITE, "%s", town_entry(t)->name); if (e->mode == M_CIRCUIT || e->mode == M_TRIAL) text(366, 356, .42f, GREY, "%s %d", word("Laps"), e->laps); text(366, 392, .6f, 0xff70ff90, "$ %d", e->prize); if (night > opt.done) text(500, 396, .5f, 0xffff5040, "LOCKED"); else if (night < opt.done) text(500, 396, .46f, 0xff70ff90, "done"); foot("A drive    Y garage    B back"); break; }
    case S_CARS: { const CarEntry *e = car_entry(choice); heading("GARAGE"); text(40, 62, .72f, WHITE, "%s", e->name); if (owned(choice)) text(40, 92, .46f, 0xff70ff90, "yours"); else if (!opt.started) text(40, 92, .46f, ICE, "Choose your first car"); else text(40, 92, .5f, 0xff70ff90, "$ %d", 9000 + choice * 1500); sheet(&shown, 430, 320); foot(owned(choice) ? "left and right: car    A tune    B back" : "left and right: car    A buy    B back"); break; }
    case S_TUNE: { heading(car_entry(opt.car)->name); panel(24, 60, 286, 438); for (int r = 0; r < NROW; r++) { char v[24]; float y = 66 + r * 22.8f; const char *w = row_value(r, v); item(38, y, 236, pick == r, rows_[r], w, r < R_UP); if (r == R_PAINT || r == R_STRIPE) box(236, y + 2, 254, y + 17, 0xff000000 | (r == R_PAINT ? trial.paint : trial.stripe), 0xff000000 | (r == R_PAINT ? trial.paint : trial.stripe)); } sheet(&trial, 430, 320); if (changed(pick)) { sprintf(b, "$ %d", row_price(pick)); text(430, 284, .6f, row_price(pick) > (int)opt.cash ? 0xffff5040 : 0xff70ff90, "%s", b); } foot("left and right: change    A buy    B back"); break; }
    case S_QUICK: case S_DUO: { const int duo_ = menu == S_DUO; heading(duo_ ? "TWO PLAYERS" : "QUICK RACE"); panel(24, 66, 350, 356); static const char *const level[] = { "easy", "normal", "hard", "NIGHTS" }; const TownEntry *t = town_entry(opt.track); const char *w[10]; char n1[8], n2[8]; sprintf(n1, "%d", opt.laps); sprintf(n2, "%d", opt.rivals); w[0] = t->name; w[1] = modes[opt.mode]; w[2] = n1; w[3] = opt.reverse ? "reverse" : "normal"; w[4] = opt.traffic ? "on" : "off"; w[5] = n2; w[6] = level[opt.level]; w[7] = duo_ ? car_entry(duo[0])->name : opt.song ? song_entry(opt.song - 1)->name : "any"; w[8] = duo_ ? car_entry(duo[1])->name : NULL; static const char *const l[] = { "Track", "Mode", "Laps", "Direction", "Traffic", "Rivals", "Level" };
        const int n = duo_ ? 10 : 9; for (int i = 0; i < n; i++) item(40, 76 + i * 27, 296, pick == i, i < 7 ? l[i] : i == n - 1 ? "START" : duo_ ? i == 7 ? "Car" : "Car 2" : "Song", i == n - 1 ? NULL : w[i], 1); text(40, 366, .42f, ICE, "%s", hints[opt.mode]); minimap(t, 490, 150, 170, 0); float *q = best_of(opt.track, opt.reverse, 0); if (q && *q > 0) { clock_text(b, *q); text(430, 244, .42f, GREY, "best lap"); text(520, 243, .46f, WHITE, "%s", b); } foot("left and right: change    A start    B back"); break; }
    case S_OPT: { heading("OPTIONS"); panel(24, 66, 350, 342); static const char *const l[] = { "Language", "Music", "Effects", "Voice", "Blur", "Gears", "Camera", "Steering", "Controls" }, *const cam_[] = { "near", "far", "bumper" }; char m[8], e[8]; sprintf(m, "%d", opt.music); sprintf(e, "%d", opt.effects); const char *w[] = { "ENGLISH", m, e, opt.quiet ? "off" : "on", (const char *[]){ "light", "full", "off" }[opt.blur], opt.manual ? "manual" : "automatic", cam_[opt.view % 3], (const char *[]){ "normal", "soft", "direct" }[opt.feel], NULL }; for (int i = 0; i < 9; i++) item(40, 78 + i * 28, 296, pick == i, l[i], w[i], 1); foot("A change    B back"); break; }
    case S_KEYS: keys_page(); break;
    }
    if (warn_t > 0) { const float h = text_width(.5f, warning) / 2 + 20; box(480 - h, 66, 480 + h, 100, 0xf0301010, 0xf0200808); center(480, 72, .5f, 0xffff6050, warning); }
}
static void warn(const char *s) { warning = s; warn_t = 2; }
static void show_choice(void) { Build b; if (owned(choice)) b = *build_of(choice); else b = (Build){ .car = choice, .rim = 1, .paint = paints[(choice * 5 + 1) % NPAINT], .stripe = 0xffffff }; show_car(&b); }
static void menu_frame(Input *in, float dt) {
    menu_t += dt; warn_t -= dt; const int down = in->down - in->up, side = in->right - in->left; int go = in->a || in->start; if (down || side || go || in->b || in->y) g.events |= E_MENU;
    if (in_garage()) { showyaw += dt * .22f; showfar = menu == S_TUNE ? 5.8f : 6.6f; if (menu == S_TUNE) { static const float view[NROW] = { 2.4f, 1.5f, 1.5f, .5f, .4f, 2.7f, 2.2f, 1.3f, 2.2f, .5f, .5f, 2.2f, 1.2f, 1.2f, 2.0f, 2.8f }; showyaw = wrap(showyaw + wrap(view[pick] + .25f * sinf(menu_t * .5f) - showyaw) * fminf(1, dt * 3)); } }
    switch (menu) {
    case S_TITLE: if (go) { if (!opt.started) { to_menu(S_CARS); choice = opt.car; show_choice(); } else to_menu(S_MAIN); } break;
    case S_MAIN: pick = cycle(pick, down, 5); if (in->b) to_menu(S_TITLE); else if (go) { from_menu = pick; if (pick == 0) to_menu(S_NIGHTS); else if (pick == 1) { menu = S_QUICK; pick = 8; } else if (pick == 2) { if (!there[0] || !there[1]) warn("A second controller is needed"); else { menu = S_DUO; pick = 9; duo[0] = opt.car; if (duo[1] >= catalog->ncar) duo[1] = 0; } } else if (pick == 3) { menu = S_CARS; choice = opt.car; show_choice(); } else { menu = S_OPT; pick = 0; } } break;
    case S_NIGHTS: night = cycle(night, down, NEVENTS); if (go) { if (night <= opt.done) { begin_night(night); return; } warn("LOCKED"); } else if (in->y) { menu = S_CARS; choice = opt.car; show_choice(); from_menu = 0; } else if (in->b) { to_menu(S_MAIN); } break;
    case S_CARS: if (side && catalog->ncar > 1) { choice = cycle(choice, side, catalog->ncar < NOWN ? catalog->ncar : NOWN); show_choice(); }
        if (go) { if (!owned(choice)) { int p = opt.started ? 9000 + choice * 1500 : 0; if ((int)opt.cash < p) { warn("Not enough cash"); break; } opt.cash -= p; fresh(choice); opt.started = 1; g.events |= E_CASH; } opt.car = choice; dirty = 1; trial = *build_of(choice); show_car(&trial); menu = S_TUNE; pick = 0; }
        else if (in->b) { if (!opt.started) to_menu(S_TITLE); else { to_menu(from_menu == 0 ? S_NIGHTS : S_MAIN); if (from_menu) pick = 3; } } break;
    case S_TUNE: if (down) { if (changed(pick) && pick < R_UP) { trial = *build_of(opt.car); show_car(&trial); } pick = cycle(pick, down, NROW); trial = *build_of(opt.car); if (pick >= R_UP && trial.up[pick - R_UP] < 3) trial.up[pick - R_UP]++; }
        if (side && pick < R_UP) { alter(pick, side); show_car(&trial); }
        if (go) { if (changed(pick)) { int p = row_price(pick); if ((int)opt.cash < p) warn("Not enough cash"); else { opt.cash -= p; g.events |= E_CASH; *build_of(opt.car) = trial; dirty = 1; if (pick >= R_UP && trial.up[pick - R_UP] < 3) trial.up[pick - R_UP]++; } } }
        else if (in->b) { trial = *build_of(opt.car); show_car(&trial); menu = S_CARS; choice = opt.car; } break;
    case S_QUICK: case S_DUO: {
        const int n = menu == S_DUO ? 10 : 9; pick = cycle(pick, down, n); int by = side ? side : in->a && pick < n - 1; if (by) { switch (pick) { case 0: opt.track = cycle(opt.track, by, catalog->ntown); break; case 1: opt.mode = cycle(opt.mode, by, NMODE); break; case 2: opt.laps = cycle(opt.laps - 1, by, 9) + 1; break; case 3: opt.reverse ^= 1; break; case 4: opt.traffic ^= 1; break; case 5: opt.rivals = cycle(opt.rivals, by, menu == S_DUO ? 3 : 4); break; case 6: opt.level = cycle(opt.level, by, 4); break; case 7: if (menu == S_DUO) duo[0] = cycle(duo[0], by, catalog->ncar); else opt.song = cycle(opt.song, by, catalog->nsong + 1); break; case 8: duo[1] = cycle(duo[1], by, catalog->ncar); break; }
            if (pick < 2) { const int closed = town_entry(opt.track)->closed; if (!closed && (opt.mode == M_CIRCUIT || opt.mode == M_KNOCKOUT)) { if (pick) { int t = find_town(1); if (t >= 0) opt.track = t; } else opt.mode = M_DRAG; } if (closed && opt.mode == M_DRAG) { int t = find_town(0); if (pick && t >= 0) opt.track = t; else opt.mode = pick ? M_CIRCUIT : M_CIRCUIT; } } dirty = 1; }
        if (in->start || (in->a && pick == n - 1)) { begin_quick(menu == S_DUO ? 2 : 1); return; } if (in->b) { int d = menu == S_DUO; to_menu(S_MAIN); pick = d ? 2 : 1; } break; }
    case S_KEYS: if (go || in->b) { menu = S_OPT; pick = 8; } break;
    case S_OPT: { pick = cycle(pick, down, 9); int by = side ? side : in->a; if (pick == 8 && in->a) { menu = S_KEYS; break; } if (by && pick < 8) { switch (pick) { case 0: opt.lang = lang = cycle(opt.lang, by, NLANG); break; case 1: opt.music = cycle(opt.music, by, 11); break; case 2: opt.effects = cycle(opt.effects, by, 11); break; case 3: opt.quiet ^= 1; break; case 4: opt.blur = cycle(opt.blur, by, 3); g.blur = (opt.blur + 1) % 3; break; case 5: opt.manual ^= 1; break; case 6: opt.view = cycle(opt.view, by, NVIEW); break; case 7: opt.feel = cycle(opt.feel, by, 3); break; } dirty = 1; } if (in->b || in->start) { menu = S_MAIN; pick = 4; } break; }
    }
}
static void after_race(void) { if (night >= 0) { int k = night; to_menu(S_NIGHTS); if (!won) night = k; } else { const int d = g.party > 1; to_menu(d ? S_DUO : S_QUICK); pick = d ? 9 : 8; } }

int main(void) {
    vid_set_mode(DM_640x480, PM_RGB565); bfont_draw_str(vram_s + 640 * 228 + 220, 640, 1, "SODIUM NIGHTS"); printf("SN start (RA start)\n");
    char *ui = load("UI.BIN", NULL); if (!ui || memcmp(ui, "RLU2", 4)) fail("Cannot read UI.BIN from the CD");
    size_t cs; catalog = load("CATALOG.BIN", &cs); if (!catalog || memcmp(catalog->magic, "SNK1", 4) || !catalog->ntown || !catalog->ncar || sizeof *catalog + catalog->ntown * sizeof(TownEntry) + (catalog->ncar + catalog->ncivil) * sizeof(CarEntry) + catalog->nsong * sizeof(FileEntry) > cs) fail("Cannot read CATALOG.BIN from the CD");
    if (render_init((uint8_t *)ui) < 0) fail("Not enough video memory");
    flashrom_syscfg_t sys; if (flashrom_get_syscfg(&sys) >= 0 && sys.language == FLASHROM_LANG_GERMAN) opt.lang = GERMAN;
    vmu_load(); lang = opt.lang; g.dir = 1; g.blur = (opt.blur + 1) % 3; sound_init(ui); free(ui); { size_t n; uint8_t *f = load("FX.BIN", &n); if (render_fx(f, n)) printf("SN no FX.BIN\n"); free(f); } if (make_room()) fail("Not enough memory"); rimfile = load("WHEELS.BIN", &rimsize); to_menu(S_TITLE); if (!town) fail("Cannot read the city from the CD");
    printf("SN ready: %d cities, %d cars, %d civil, %d rims, %d songs\n", (int)catalog->ntown, (int)catalog->ncar, (int)catalog->ncivil, (int)catalog->nrim, (int)catalog->nsong); malloc_stats();
    uint64_t last = timer_us_gettime64(), mark = last, busy = 0, worst = 0; int frames = 0, maxt = 0, most = 0, was = S_DRIVE;
    for (;;) {
        uint64_t t = timer_us_gettime64(); float dt = clampf((t - last) * 1e-6f, 0, 0.1f); last = t; read_pads(); g.events = 0; Input in = one;
#ifdef SN_TOUR
        static float tt = 1e9f; static int step = SN_TOUR - 2; const float len = step < 6 ? 4 : 22; tt += dt; there[0] = there[1] = 1;
        if (tt > len) {
            tt = 0; step++; printf("SN step %d\n", step); opt.cash = 25000; opt.manual = 0;
            if (step == 0) to_menu(S_TITLE); else if (step == 1) { if (!owned(0)) fresh(0); opt.started = 1; opt.car = 0; dirty = 1; to_menu(S_MAIN); } else if (step == 2) { opt.done = 3; to_menu(S_NIGHTS); } else if (step == 3) { menu = S_CARS; choice = catalog->ncar - 1; show_choice(); }
            else if (step == 4) { trial = *build_of(0); opt.car = 0; const CarEntry *e = car_entry(0); trial.vinyl = 3; trial.kit = e->nkit > 2 ? e->kits[2] : 0; trial.spoiler = e->nspoiler > 1 ? e->spoilers[1] : 0; trial.rim = 5; trial.neon = 1; trial.up[U_NITRO] = 2; trial.up[U_ENGINE] = 1; *build_of(0) = trial; show_car(&trial); menu = S_TUNE; pick = R_VINYL; }
            else if (step == 5) { to_menu(S_QUICK); } else { static const uint8_t md[] = { M_CIRCUIT, M_DRAG, M_DRIFT, M_CIRCUIT, M_KNOCKOUT }; int k = (step - 6) % 5; opt.lang = lang = k & 1; opt.mode = md[k]; opt.track = md[k] == M_DRAG && find_town(0) >= 0 ? find_town(0) : find_town(1); opt.laps = 2; opt.reverse = k == 4; opt.traffic = k != 1; opt.level = 1; opt.rivals = k == 3 ? 2 : 3; opt.view = k == 2 ? V_FAR : V_CHASE; duo[1] = catalog->ncar - 1; begin_quick(k == 3 ? 2 : 1); g.count = 1.8f; }
        }
        memset(&in, 0, sizeof in); if (!g.attract) for (int h = 0; h < g.party; h++) autopilot(&cars[h], &pads[h]);
        if (step == 8) pads[0].hand = fmodf(tt, 5) > 4.2f;
        if (step == 6 && tt > 19 && g.state == S_DRIVE) { g.state = S_FINISH; g.count = 1.9f; }
#endif
        if (g.attract) { menu_frame(&in, dt); if (g.attract && !in_garage()) { Input none[NHUMAN]; memset(none, 0, sizeof none); uint32_t e = g.events; if (g.state == S_GRID && g.count > 1.2f) g.count = 1.2f; game_drive(none, dt); g.events = e; } }
        else if (g.state == S_PAUSE && keys_open) { if (in.a || in.b || in.start) { keys_open = 0; g.events |= E_MENU; } }
        else if (g.state == S_PAUSE) { pick = cycle(pick, in.down - in.up, 4); if (in.down || in.up || in.a || in.b) g.events |= E_MENU; if (in.start || in.b || (in.a && pick == 0)) { g.state = was; let_go = 1; } else if (in.a && pick == 1) { if (night >= 0) begin_night(night); else begin_quick(g.party); } else if (in.a && pick == 2) keys_open = 1; else if (in.a) after_race(); }
        else {
            g.look = 0; for (int h = 0; h < g.party; h++) g.look |= pads[h].look << h;
            if (pads[0].view || (g.party > 1 && pads[1].view)) { g.view = opt.view = cycle(g.view, 1, NVIEW); dirty = 1; }
            Input each[NHUMAN]; memcpy(each, pads, sizeof each); if (let_go) { let_go = one.nitro || one.hand; for (int h = 0; h < NHUMAN; h++) each[h].nitro = each[h].hand = 0; }      /* the button that chose is not nitrous */
            game_drive(each, dt); const int gone = !there[0] || (g.party > 1 && !there[1]);
            if (g.state == S_FINISH && g.count > 2) { settle(); if (in.a || in.start) { if (night >= 0 && won) after_race(); else if (night >= 0) begin_night(night); else begin_quick(g.party); } else if (in.b) after_race(); }
            else if ((in.start || gone) && g.state != S_FINISH) { was = g.state; g.state = S_PAUSE; pick = 0; }
        }
        sound_frame(); calling(dt); if (g.attract) autosave();
        uint64_t a = timer_us_gettime64(); pvr_wait_ready(); uint64_t b = timer_us_gettime64(); render_frame(overlay, g.state == S_PAUSE ? 0 : dt, in_garage() ? 2 : 1); uint64_t used = (a - t) + (timer_us_gettime64() - b); if (!in_garage()) render_time(used); busy += used; if (used > worst) worst = used;
        if (stat_tris > maxt) maxt = stat_tris;
        if (stat_corners > most) most = stat_corners;
        if (++frames == 240) { printf("SN fps %.1f cpu %.1f ms worst %.1f triangles %d corners %d km/h %.0f lap %d place %d\n", 240e6 / (double)(t - mark), (double)busy / 240e3, (double)worst / 1e3, maxt, most, (double)cars[0].vf * 3.6, cars[0].lap, cars[0].place); mark = t; busy = worst = 0; frames = maxt = most = 0; }
    }
}
