/* Start, controller, sound and the main loop. Everything but the music is loaded from the CD at the start. */
#include <kos.h>
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/stream.h>
#include <dc/sound/aica_comm.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "render.h"
#define DD_SOUNDS
#include "assets.h"

KOS_INIT_FLAGS(INIT_DEFAULT);

static void *load(const char *name, size_t *size) {
    char path[32]; sprintf(path, "/cd/%s", name);
    file_t f = fs_open(path, O_RDONLY);
    if (f < 0) { printf("DD missing %s\n", path); return NULL; }
    size_t n = fs_total(f); char *b = memalign(32, (n + 31) & ~31);
    size_t got = 0;
    while (b && got < n) { ssize_t r = fs_read(f, b + got, n - got); if (r <= 0) break; got += r; }
    fs_close(f);
    if (got != n) { printf("DD cannot read %s\n", path); free(b); return NULL; }
    if (size) *size = n;
    return b;
}
static void fail(const char *why) {
    printf("DD failed: %s\n", why);
    vid_clear(120, 20, 20);
    bfont_draw_str(vram_s + 640 * 220 + 60, 640, 1, why);
    for (;;) thd_sleep(1000);
}

/* --------------------------------------------------------------- sound */
static sfxhnd_t snd[NSND];
static int ch_engine = -1, ch_skid = -1, ch_boost = -1, ch_siren = -1, ch_hum = -1, ch_voice[NVOICE];
static snd_stream_hnd_t stream = SND_STREAM_INVALID;

/* The songs come from the CD while the game runs: a thread keeps a ring full, the sound driver empties it.
   The files are described in tools/make_music.py. A song goes on where it was left. */
#define RING 131072
#define HEAD 32768
#define CHUNK 32768
static uint8_t ring[RING] __attribute__((aligned(32)));
static volatile uint32_t rin, rout;             /* bytes ever written and read */
static volatile int dj_want = -1, dj_have = -1; static volatile uint32_t dj_rate, dj_first;      /* first: position of rout = 0 */
static uint32_t left_at[NSONG];                 /* where to go on */
static void ring_put(const uint8_t *b, uint32_t n) { for (uint32_t i = 0; i < n; i++) ring[(rin + i) % RING] = b[i]; rin += n; }
static void *disc_jockey(void *arg) {
    static uint8_t top[HEAD] __attribute__((aligned(32))); file_t f = -1; uint32_t pos = 0, size = 0; int cur = -1;
    for (;;) {
        if (dj_want != cur) {                   /* the stream stands still now */
            char name[24]; cur = dj_want; rin = rout = 0; size = 0;
            if (f >= 0) { fs_close(f); f = -1; }
            if (cur < 0) { dj_have = cur; continue; }
            sprintf(name, "/cd/MUS%02d.BIN", cur); f = fs_open(name, O_RDONLY);
            if (f >= 0 && fs_read(f, top, HEAD) == HEAD && !memcmp(top, "DDM1", 4)) {
                memcpy((void *)&dj_rate, top + 4, 4); memcpy(&size, top + 8, 4);
                uint32_t k = size ? left_at[cur] % (size + 32) / CHUNK : 0; if (k * CHUNK >= size) k = 0;
                pos = k * CHUNK; dj_first = pos; fs_seek(f, HEAD + pos, SEEK_SET); ring_put(top + 64 + 32 * k, 32);
            } else printf("DD no song %s\n", name);
        }
        if (!size) { dj_have = cur; thd_sleep(30); continue; }
        uint32_t n = size - pos, w = rin % RING;
        if (n > 16384) n = 16384;
        if (n > RING - w) n = RING - w;
        if (rin - rout + n > RING) { dj_have = cur; thd_sleep(20); continue; }
        ssize_t r = fs_read(f, ring + w, n);
        if (r <= 0) { printf("DD cannot read song %d at %d\n", cur, (int)pos); thd_sleep(300); fs_seek(f, HEAD + pos, SEEK_SET); continue; }
        rin += r; pos += r;
        if (pos >= size) { pos = 0; fs_seek(f, HEAD, SEEK_SET); while (rin - rout + 32 > RING && dj_want == cur) thd_sleep(10); if (dj_want == cur) ring_put(top + 32, 32); }
        if (rin - rout > 40000) dj_have = cur;
    }
    return arg;
}
static int starved;
static void *music_cb(snd_stream_hnd_t h, int want, int *got) {
    static uint8_t b[32768] __attribute__((aligned(32))); (void)h;
    int n = want < (int)sizeof b ? want : (int)sizeof b, have = rin - rout, m = have < n ? have : n, w = rout % RING, a = RING - w < m ? RING - w : m;
    memcpy(b, ring + w, a); memcpy(b + a, ring, m - a); rout += m;
    if (m < n) { memset(b + m, 0x80, n - m); starved++; }      /* the CD is late: silence */
    *got = n;
    return b;
}
static void music_frame(float dt) {
    static enum { QUIET, FADE, LOAD, PLAY } st; static int now = -1; static float vol, late; static int sent = -1;
    if (stream == SND_STREAM_INVALID) return;
    int want = song_wanted(); float full = g.state == S_PAUSE ? 70 : g.state == S_INTRO ? 120 : 150;
    late = want != now ? late + dt : 0;
    switch (st) {
    case QUIET: if (want != now) { now = want; if (now >= 0) { dj_want = now; st = LOAD; } } break;
    case PLAY:  vol = fminf(full, vol + 500 * dt); if (vol > full) vol = full; if (late > 0.15f) st = FADE; break;
    case FADE:
        if ((vol -= 600 * dt) > 0) break;
        vol = 0; snd_stream_stop(stream); left_at[now] = dj_first + rout; now = want; dj_want = now; st = now < 0 ? QUIET : LOAD;
        break;
    case LOAD:
        if (dj_have != now) break;
        if (want != now) { now = want; dj_want = now; if (now < 0) st = QUIET; break; }
        if (rin == rout) { st = QUIET; break; }                 /* there is no such song */
        printf("DD song %d from %d s at %d Hz\n", now, (int)(dj_first * 2 / dj_rate), (int)dj_rate);
        snd_stream_start_adpcm(stream, dj_rate, 0); snd_stream_volume(stream, 0); sent = 0; vol = 0; st = PLAY;
        break;
    }
    if (st == PLAY || st == FADE) { if ((int)vol != sent) snd_stream_volume(stream, sent = (int)vol); snd_stream_poll(stream); }
}
static int panned(float p) { return clampf(128 + p * 120, 8, 248); }        /* -1 left .. 1 right */
static void channel(int ch, int rate, int vol, float pan) {
    static struct { int rate, vol, pan; } was[64]; int p = panned(pan);
    if (ch < 0 || (was[ch].vol == vol && (!vol || (abs(was[ch].rate - rate) < 40 && abs(was[ch].pan - p) < 3)))) return;      /* nothing new */
    was[ch].rate = rate; was[ch].vol = vol; was[ch].pan = p;
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
    cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = ch;
    chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL;
    chan->freq = rate; chan->vol = vol; chan->pan = p;
    snd_sh4_to_aica(tmp, cmd->size);
}
static int looped(int s) {
    int ch = snd_sfx_chn_alloc();
    sfx_play_data_t d = { .chn = ch, .idx = snd[s], .vol = 0, .pan = 128, .loop = 1, .freq = SND_RATE };
    snd_sfx_play_ex(&d);
    return ch;
}
static void sound_init(void) {
    char *b = load("SFX.BIN", NULL);
    if (!b) return;
    snd_stream_init();
    for (int i = 0; i < NSND; i++) if ((snd[i] = snd_sfx_load_raw_buf(b + sndinfo[i].off, sndinfo[i].size, SND_RATE, 16, 1)) == SFXHND_INVALID) printf("DD sound %d failed\n", i);
    free(b);
    ch_engine = looped(SND_ENGINE); ch_skid = looped(SND_SKID); ch_boost = looped(SND_BOOST); ch_siren = looped(SND_SIREN); ch_hum = looped(SND_HUM); for (int i = 0; i < NVOICE; i++) ch_voice[i] = looped(SND_ENGINE);
    stream = snd_stream_alloc(music_cb, 16384);
    if (stream == SND_STREAM_INVALID || !thd_create(1, disc_jockey, NULL)) { printf("DD no stream\n"); stream = SND_STREAM_INVALID; }
}
static void sound_frame(float dt) {
    const Car *p = &cars[0];
    static float rev;
    static const struct { uint32_t e; uint8_t s, vol; } map[] = {
        { E_CRASH, SND_CRASH, 255 }, { E_WRECK, SND_CRASH, 170 }, { E_HIT, SND_HIT, 190 }, { E_PICK, SND_PICK, 200 }, { E_BEEP, SND_BEEP, 210 },
        { E_GO, SND_GO, 210 }, { E_CHECK, SND_CHECK, 200 }, { E_WHOOSH, SND_WHOOSH, 230 }, { E_WIN, SND_WIN, 230 }, { E_LOSE, SND_LOSE, 230 }, { E_MENU, SND_MENU, 180 }, { E_LAND, SND_HIT, 150 }, { E_SPLASH, SND_SPLASH, 240 }, { E_BOOST, SND_IGNITE, 255 }, { E_PED, SND_BOING, 230 }, { E_TOASTY, SND_TOASTY, 240 }, { E_POP, SND_POP, 230 },
        { E_GLASS, SND_GLASS, 255 }, { E_HORN, SND_HORN, 200 }, { E_DING, SND_DING, 220 }, { E_TUNE, SND_TUNE, 170 }, { E_SHIFT, SND_SHIFT, 220 },
        { E_STOMP, SND_STOMP, 255 }, { E_ROAR, SND_ROAR, 255 }, { E_GROAN, SND_GROAN, 210 }, { E_ZAP, SND_ZAP, 210 }, { E_YAWN, SND_YAWN, 240 } };
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (g.events & ~g.placed & map[i].e) snd_sfx_play(snd[map[i].s], map[i].vol, 128);
        for (int k = 0, n = 0; k < g.nnoise && n < 2; k++) if (g.noise[k].e & map[i].e) {                 /* left or right, near or far */
            float v, q; hear(g.noise[k].x, g.noise[k].z, map[i].e & (E_STOMP | E_ROAR | E_ZAP) ? 70 : 38, &v, &q); int vol = map[i].vol * v; if (vol > 8) { snd_sfx_play(snd[map[i].s], vol, panned(q)); n++; }
        }
    }
    float want = revs(p);
    rev += (want - rev) * 0.2f;
    int quiet = g.state == S_PAUSE || g.state == S_INTRO || g.state == S_MAP || g.state == S_KEYS || g.state == S_LOBBY || p->wreck > 0;
    float slow = 0.6f + 0.4f * g.slow;
    int away = g.state == S_INTRO && intro.scene == IN_DRIVE;                       /* only the stolen one is heard */
    if (away) rev = 0.6f + fminf(intro.carv, 30) * 0.035f;
    float own = g.nh > 2 ? -0.5f : g.nh == 2 ? -0.35f : 0;                          /* where the windows are, or one ear for each */
    channel(ch_engine, (int)(SND_RATE * rev * slow), away ? 130 : quiet ? 0 : g.state == S_TITLE ? 40 : 75 + (int)(p->gas * 55), own);
    float skid = 0, wind = 0, boost = 0, sp = 0, bp = 0; int off = g.state == S_PAUSE || g.state == S_INTRO || g.state == S_MAP || g.state == S_KEYS || g.state == S_LOBBY;
    for (int k = 0; k < g.nh; k++) {                                                    /* the loudest of the players */
        const Car *c = &cars[k]; if (off || c->wreck > 0) continue;
        float q = c->ground ? clampf((fabsf(c->vl) - 3) * 0.12f, 0, 1) : 0, side = g.nh > 2 ? (k & 1 ? 0.5f : -0.5f) : g.nh == 2 ? (k ? 0.35f : -0.35f) : 0, w = c->boosting ? 200 : clampf(fabsf(c->vf) * 0.8f, 0, 70);
        if (q > skid) { skid = q; sp = side; }
        if (w > wind) { wind = w; bp = side; boost = c->boosting; }
    }
    channel(ch_skid, (int)(SND_RATE * slow), away && intro.t > 0.5f && intro.t < 1.5f ? 120 : (int)(skid * 110), sp);
    channel(ch_boost, (int)(SND_RATE * (boost ? 1.25f : 0.7f) * slow), (int)wind, bp);
    engines(dt);
    for (int k = 0; k < NVOICE; k++) channel(ch_voice[k], (int)(SND_RATE * clampf(voices[k].rate, 0.2f, 2.5f) * slow), off ? 0 : (int)(voices[k].vol * (g.state == S_TITLE ? 40 : 105)), voices[k].pan);
    float loud = 0, pan = 0, l, q;                                                      /* the nearest siren */
    if (g.state == S_PLAY) for (int i = FIRSTP; i < NCAR; i++) {
        const Car *c = &cars[i]; int fire = c->model == M_FIRE; if (!c->kind || c->wreck > 0 || !(fire || (i < FIRSTT && g.heat >= 1))) continue;
        hear(c->x, c->z, fire ? 40 : 60, &l, &q); if (l > loud) { loud = l; pan = q; }
    }
    channel(ch_siren, (int)(SND_RATE * slow), loud > 0.06f ? (int)(150 * loud) : 0, pan);
    loud = pan = 0; int beam = 0;
    if (g.state == S_PLAY && weird.kind == W_UFO) for (int i = 0; i < NSAUCER; i++) { const Saucer *o = &weird.s[i]; if (!o->on) continue; hear(o->x, o->z, 35, &l, &q); if (l > loud) { loud = l; pan = q; beam = o->beam > 0; } }
    channel(ch_hum, (int)(SND_RATE * (beam ? 1.4f : 0.9f)), loud > 0.05f ? (int)((beam ? 150 : 90) * loud) : 0, pan);
    music_frame(dt);
}

/* ---------------------------------------------------------- controller */
static void read_input(Input *in, int n) {      /* the n-th controller, whatever socket it is in */
    static uint32_t was[NPLAYER]; static int sticks[NPLAYER], sides[NPLAYER];
#define old was[n]
#define stick sticks[n]
#define side sides[n]
    memset(in, 0, sizeof *in);
    maple_device_t *dev = maple_enum_type(n, MAPLE_FUNC_CONTROLLER);
    cont_state_t *s = dev ? (cont_state_t *)maple_dev_status(dev) : NULL;
    if (!s) { old = ~0u; return; }
    uint32_t b = s->buttons, p = b & ~old; old = b;
    float x = s->joyx / 128.0f;
    if (fabsf(x) < 0.12f) x = 0; else x = (x - (x > 0 ? 0.12f : -0.12f)) / 0.88f;
    x = x * (0.55f + 0.45f * fabsf(x));                         /* finer in the middle */
    if (b & CONT_DPAD_LEFT) x = -1;
    if (b & CONT_DPAD_RIGHT) x = 1;
    in->steer = clampf(x, -1, 1);
    in->gas = s->rtrig / 255.0f; in->brake = s->ltrig / 255.0f;
    in->x = !!(p & CONT_X); in->boost = !!(b & CONT_A); in->hand = !!(b & CONT_B); in->back = !!(b & CONT_X); in->shift = !!(p & CONT_A);
    static int pulled[NPLAYER]; int r = s->rtrig > (pulled[n] ? 60 : 110);
    if (g.pedals) {                                             /* for sticks without triggers and thumbs without patience */
        in->gas = !!(b & CONT_A); in->brake = !!(b & CONT_X); in->boost = s->rtrig > 60; in->back = s->ltrig > 60; in->shift = r && !pulled[n];
    }
    pulled[n] = r;
    in->start = !!(p & CONT_START); in->a = !!(p & CONT_A); in->b = !!(p & CONT_B); in->y = !!(p & CONT_Y);
    int sy = s->joyy < -60 ? -1 : s->joyy > 60 ? 1 : 0;
    in->radio = !!(p & CONT_DPAD_UP) - !!(p & CONT_DPAD_DOWN);
    in->up = (p & CONT_DPAD_UP) || (sy < 0 && stick >= 0); in->down = (p & CONT_DPAD_DOWN) || (sy > 0 && stick <= 0);
    stick = sy;
    int sx = s->joyx < -60 ? -1 : s->joyx > 60 ? 1 : 0;
    in->left = (p & CONT_DPAD_LEFT) || (sx < 0 && side >= 0); in->right = (p & CONT_DPAD_RIGHT) || (sx > 0 && side <= 0);
    side = sx;
#undef old
#undef stick
#undef side
}

/* -------------------------------------------------------- memory card */
#define SAVEFILE "DULLDRIFT.S"
static volatile int saving;
static void vmu_load(void) {
    maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD); void *b = NULL; int n = 0; vmu_pkg_t p; Save s;
    if (!vmu) { printf("DD no memory card\n"); return; }
    if (vmufs_read(vmu, SAVEFILE, &b, &n) < 0 || !b) { printf("DD nothing saved\n"); return; }
    if (vmu_pkg_parse(b, n, &p) == 0 && p.data_len >= 64) { memset(&s, 0, sizeof s); memcpy(&s, p.data, p.data_len < (int)sizeof s ? p.data_len : (int)sizeof s); printf("DD saved game %s\n", game_load(&s) ? "loaded" : "refused"); }
    else printf("DD saved game unreadable\n");
    free(b);
}
static void *vmu_write(void *arg) {             /* a thread, so the game goes on */
    static uint8_t icon[512]; static vmu_pkg_t p; uint8_t *b = NULL; int n = 0;
    maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
    if (vmu) {
        memset(&p, 0, sizeof p); strcpy(p.desc_short, "Dullsville"); strcpy(p.desc_long, "Dullsville Drift"); strcpy(p.app_id, "DULLDRIFT");
        p.icon_cnt = 1; p.icon_data = icon; p.data = arg; p.data_len = sizeof(Save);
        static const uint16_t pal[6] = { 0xf6cf, 0xf112, 0xffff, 0xf744, 0xfd73, 0xf98a }; memcpy(p.icon_pal, pal, sizeof pal);
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {         /* a cup of coffee */
            int w = 11 - y / 6, d = abs(x - 15), in = y >= 5 && y < 29 && d <= w, c = 0;
            if (in) c = d == w || y == 5 || y == 28 ? 1 : y < 9 ? 3 : y > 13 && y < 22 ? 4 : 2;
            icon[y * 16 + x / 2] |= x & 1 ? c : c << 4;
            if (!(x & 1)) icon[y * 16 + x / 2] = c << 4;
        }
        int r = vmu_pkg_build(&p, &b, &n); if (r >= 0) r = vmufs_write(vmu, SAVEFILE, b, n, VMUFS_OVERWRITE);
        printf("DD save: %s, %d bytes\n", r < 0 ? "failed" : "ok", n);
        free(b);
    }
    saving = 0;
    return NULL;
}
static void autosave(float dt) {                /* a moment after the last change */
    static float wait = -1; static Save s;
    if (g.dirty) { g.dirty = 0; wait = 1.5f; }
    if (wait < 0 || saving || (wait -= dt) > 0) return;
    wait = -1; saving = 1; game_save(&s);
    if (!thd_create(1, vmu_write, &s)) saving = 0;
}

int main(void) {
    vid_set_mode(DM_640x480, PM_RGB565);
    bfont_draw_str(vram_s + 640 * 228 + 236, 640, 1, "DULLSVILLE");
    printf("DD start\n");
    void *tex = load("TEX.BIN", NULL);
    if (!tex) fail("Cannot read TEX.BIN from the CD");
    game_init();
    if (render_init(tex) < 0) fail("Not enough video memory");
    free(tex);
    sound_init();
    vmu_load();
#ifndef DD_TOUR
    if (!g.seen) intro_start(IN_HALL, 0);
#endif
    printf("DD ready\n");
    malloc_stats();
    uint64_t last = timer_us_gettime64(), mark = last, busy = 0, worst = 0, think = 0; int frames = 0, maxq = 0, state = -1;
    for (;;) {
        uint64_t now = timer_us_gettime64(); float dt = (now - last) * 1e-6f; last = now;
        Input in; read_input(&in, 0); for (int k = 1; k < NPLAYER; k++) read_input(&pads[k], k);
        static int plugged; int plugs = 0; while (plugs < NPLAYER && maple_enum_type(plugs, MAPLE_FUNC_CONTROLLER)) plugs++;
        if (plugs < plugged && g.state == S_PLAY) in.start = 1;      /* somebody pulled a plug: wait */
        plugged = plugs;
#ifdef DD_TOUR                                    /* make TOUR=1: stands at every sight for the pictures */
        {
            /* x, z, yaw, seconds, hour, what: 0 a sight, 1 the map, 2 the lobby, 3 players n, event e; 4 one player, event e; 5 workshop */
            static const struct { float x, z, yaw, len, tod; int what, e, n; } at[] = {
                { 805, 510, 0, 5, .15f, 0, 0, 0 }, { 805, 510, 0, 5, .39f, 0, 0, 0 }, { 805, 510, 0, 5, .42f, 0, 0, 0 }, { 805, 510, 0, 5, .6f, 0, 0, 0 }, { 645, 195, 0, 5, .6f, 0, 0, 0 }, { 300, -20, 1.5f, 5, .39f, 0, 0, 0 }, { 1190, 30, .8f, 5, .6f, 0, 0, 0 }, { 330, 645, 1.57f, 5, .95f, 0, 0, 0 },
                { 0, 0, 0, 6, .6f, 1, 5, 0 }, { 0, 0, 0, 6, .6f, 1, 24, 0 }, { 0, 0, 0, 6, .6f, 2, 0, 0 }, { 0, 0, 0, 14, 0, 3, 4, 2 }, { 0, 0, 0, 14, 0, 3, 5, 3 }, { 0, 0, 0, 14, 0, 3, 8, 4 }, { 0, 0, 0, 12, 0, 3, 13, 4 },
                { 0, 0, 0, 16, 0, 4, 13, 0 }, { 0, 0, 0, 22, 0, 4, 26, 0 }, { 0, 0, 0, 12, 0, 4, 1, 0 }, { 0, 0, 0, 16, 0, 4, 9, 0 }, { 880, 509, PI, 5, .6f, 5, 0, 0 }, { 805, 510, 0, 5, .6f, 6, M_FIRE, 0 }, { 805, 510, 0, 5, .15f, 6, M_FIRE, 0 }, { 805, 510, 0, 5, .15f, 6, M_TANKER, 0 },
                { 0, 0, 0, 8, .42f, 7, 0, 0 }, { 0, 0, 0, 8, 0, 8, 9, 0 }, { 0, 0, 0, 8, 0, 9, 4, 4 }, { 0, 0, 0, 14, 0, 4, 18, 0 },
                { 805, 330, 0, 20, .42f, 10, W_UFO, 0 }, { 805, 330, 0, 20, .30f, 10, W_NEWT, 0 }, { 805, 330, 0, 20, .52f, 10, W_SLOTH, 0 }, { 805, 330, 0, 20, .60f, 10, W_ZOMBIE, 0 }, { 805, 330, 0, 20, .15f, 10, W_SLOTH, 0 } };
            enum { NSPOT = sizeof at / sizeof at[0] };
            static int k = -1; static float t = 99; t += dt; Car *c = &cars[0];
            int skip = in.y; memset(&in, 0, sizeof in);
            if (k < 0 || skip || t > at[k].len) {
                k = (k + 1) % NSPOT; t = 0; printf("DD spot %d\n", k); int w = at[k].what, e = at[k].e;
                game_title(); g.autopilot = 0; g.msgt = 0;
                if (w == 0 || w == 5 || w == 6 || w == 10) { game_start(G_FREE); g.msgt = 0; g.tod = at[k].tod; c->x = at[k].x; c->z = at[k].z; c->yaw = g.camyaw = at[k].yaw; c->y = groundy(c->x, c->z, street_y(c->x, c->z) + 1); if (w == 5) g.shop = 0; if (w == 10) weird_start(e); }
                if (w == 1) { g.state = S_MAP; g.from = S_TITLE; g.menu = e; g.tod = .6f; event_route(e); }
                if (w == 2) { g.state = S_LOBBY; for (int i = 0; i < 4; i++) { g.join[i] = i < 3; g.pad[i] = i; g.coat[i] = i * 2; } }
                if (w == 7) g.tod = at[k].tod;
                if (w == 8) { g.autopilot = 1; event_start(e); g.state = S_RESULT; g.won3 = 3; cars[0].pts = 18250; g.count = 0; }
                if (w == 3 || w == 9) { g.nh = at[k].n; for (int i = 0; i < g.nh; i++) { cars[i].model = i; cars[i].color = paints[i * 2]; cars[i].stripe = stripes[1]; cars[i].neon = neons[i + 1]; } g.autopilot = 1; event_start(e); if (w == 9) { g.state = S_RESULT; g.count = 0; for (int i = 0; i < 4; i++) { cars[i].place = 4 - i; cars[i].finish = i ? 71.3f - i : 9999; } } }
                if (w == 4) { g.autopilot = 1; event_start(e); }
            }
            if (at[k].what == 6) { Car *o = &cars[FIRSTT]; o->kind = K_TRAFFIC; o->model = at[k].e; o->x = 797 + 6; o->z = 527; o->y = groundy(o->x, o->z, c->y + 1); o->yaw = 0.9f; o->vx = o->vz = o->vf = 0; o->wreck = 0; o->color = at[k].e == M_FIRE ? 0xffe02818 : 0xffe8e8f0; o->stripe = at[k].e == M_FIRE ? 0xfff8f8f8 : 0xff2868c8; }
            if (at[k].what == 10) { int n = (int)(t / 2.5f); static int was; if (n != was && weird.kind == W_NEWT) { was = n; float a = (n % 3 - 1) * 0.12f, r = 62; c->x = weird.n.x + r * sinf(a + weird.n.yaw); c->z = weird.n.z + r * cosf(a + weird.n.yaw); } float x, z; if (weird_where(&x, &z)) c->yaw = atan2f(x - c->x, z - c->z); c->vx = c->vy = c->vz = 0; c->wreck = 0; c->safe = 1.05f; }
            else if (g.mode == G_FREE && g.state == S_PLAY) { c->vx = c->vy = c->vz = 0; c->wreck = 0; c->safe = 0; g.slow = 1; c->yaw = at[k].yaw; }
            if (at[k].what != 10) weird.wait = 99;
            if (g.state == S_PLAY && g.mode != G_FREE) g.limit = fmaxf(g.limit, 9);
        }
#endif
        game_frame(&in, dt);
        sound_frame(dt);
        autosave(dt);
        uint64_t a = timer_us_gettime64();
        pvr_wait_ready();
        uint64_t b = timer_us_gettime64();
        render_frame();
        uint64_t used = (a - now) + (timer_us_gettime64() - b);
        think += a - now; busy += used; if (used > worst) worst = used;
        if (stat_quads > maxq) maxq = stat_quads;
        if (g.state != state) { state = g.state; printf("DD state %d mode %d\n", g.state, g.mode); }
        if (++frames == 300) {
            printf("DD fps %.1f cpu %.1f ms (game %.1f) worst %.1f quads %d at %.0f %.0f v %.0f gaps %d\n", 300e6 / (double)(now - mark), (double)busy / 300e3, (double)think / 300e3, (double)worst / 1e3, maxq,
                   (double)cars[0].x, (double)cars[0].z, (double)cars[0].vf, starved);
            mark = now; busy = worst = think = 0; frames = maxq = 0;
        }
    }
}
