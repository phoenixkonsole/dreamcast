/* Start, controller, sound and the main loop. Everything is loaded from the CD at the start,
   afterwards the drive stays quiet. */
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
static int ch_engine = -1, ch_skid = -1, ch_boost = -1, ch_siren = -1;
static snd_stream_hnd_t stream = SND_STREAM_INVALID;
static char *music; static size_t musicsize, musicpos;

static void *music_cb(snd_stream_hnd_t h, int want, int *got) {
    (void)h;
    if (musicpos >= musicsize) musicpos = 0;
    size_t n = musicsize - musicpos;
    if (n > (size_t)want) n = want;
    void *p = music + musicpos; musicpos += n; *got = n;
    return p;
}
static void channel(int ch, int rate, int vol) {
    if (ch < 0) return;
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
    cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = ch;
    chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL;
    chan->freq = rate; chan->vol = vol; chan->pan = 128;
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
    ch_engine = looped(SND_ENGINE); ch_skid = looped(SND_SKID); ch_boost = looped(SND_BOOST); ch_siren = looped(SND_SIREN);
    if (!(music = load("MUSIC.BIN", &musicsize))) return;
    stream = snd_stream_alloc(music_cb, 16384);
    if (stream != SND_STREAM_INVALID) { snd_stream_start_adpcm(stream, SND_RATE, 0); snd_stream_volume(stream, 150); }
    else printf("DD no stream\n");
}
static void sound_frame(void) {
    const Car *p = &cars[0];
    static float rev;
    static const struct { uint32_t e; uint8_t s, vol; } map[] = {
        { E_CRASH, SND_CRASH, 255 }, { E_WRECK, SND_CRASH, 170 }, { E_HIT, SND_HIT, 190 }, { E_PICK, SND_PICK, 200 }, { E_BEEP, SND_BEEP, 210 },
        { E_GO, SND_GO, 210 }, { E_CHECK, SND_CHECK, 200 }, { E_WHOOSH, SND_WHOOSH, 230 }, { E_WIN, SND_WIN, 230 }, { E_LOSE, SND_LOSE, 230 }, { E_MENU, SND_MENU, 180 }, { E_LAND, SND_HIT, 150 }, { E_SPLASH, SND_SPLASH, 240 }, { E_BOOST, SND_IGNITE, 255 }, { E_PED, SND_BOING, 230 }, { E_TOASTY, SND_TOASTY, 240 }, { E_POP, SND_POP, 230 } };
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++) if (g.events & map[i].e) snd_sfx_play(snd[map[i].s], map[i].vol, 128);
    /* five gears: the pitch falls back with every one */
    static const float top[6] = { 0, 16, 30, 46, 64, 96 };
    float v = fabsf(p->vf); int gear = 1;
    while (gear < 5 && v > top[gear]) gear++;
    float want = 0.55f + 0.95f * (v - top[gear - 1] * 0.55f) / (top[gear] - top[gear - 1] * 0.55f) + (p->ground ? 0 : 0.25f);
    if (v < 2) want = 0.4f + p->gas * 0.7f;
    rev += (want - rev) * 0.2f;
    int quiet = g.state == S_PAUSE || p->wreck > 0;
    float slow = 0.6f + 0.4f * g.slow;
    channel(ch_engine, (int)(SND_RATE * rev * slow), quiet ? 0 : g.state == S_TITLE ? 40 : 75 + (int)(p->gas * 55));
    float skid = p->ground && !quiet ? clampf((fabsf(p->vl) - 3) * 0.12f, 0, 1) : 0;
    channel(ch_skid, (int)(SND_RATE * slow), (int)(skid * 110));
    channel(ch_boost, (int)(SND_RATE * (p->boosting ? 1.25f : 0.7f) * slow), quiet ? 0 : p->boosting ? 200 : (int)clampf(v * 0.8f, 0, 70));
    float near = 1e9f;
    if (g.state == S_PLAY && g.heat >= 1) for (int i = FIRSTP; i < FIRSTT; i++) if (cars[i].kind && cars[i].wreck <= 0) near = fminf(near, hypotf(cars[i].x - p->x, cars[i].z - p->z));
    channel(ch_siren, (int)(SND_RATE * slow), near < 200 ? (int)(150 - near * 0.75f) : 0);
    if (stream != SND_STREAM_INVALID) snd_stream_poll(stream);
}

/* ---------------------------------------------------------- controller */
static void read_input(Input *in) {
    static uint32_t old;
    memset(in, 0, sizeof *in);
    maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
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
    in->boost = !!(b & CONT_A); in->hand = !!(b & CONT_B); in->back = !!(b & CONT_X);
    in->start = !!(p & CONT_START); in->a = !!(p & CONT_A); in->b = !!(p & CONT_B); in->y = !!(p & CONT_Y);
    static int stick;
    int sy = s->joyy < -60 ? -1 : s->joyy > 60 ? 1 : 0;
    in->up = (p & CONT_DPAD_UP) || (sy < 0 && stick >= 0); in->down = (p & CONT_DPAD_DOWN) || (sy > 0 && stick <= 0);
    stick = sy;
    static int side;
    int sx = s->joyx < -60 ? -1 : s->joyx > 60 ? 1 : 0;
    in->left = (p & CONT_DPAD_LEFT) || (sx < 0 && side >= 0); in->right = (p & CONT_DPAD_RIGHT) || (sx > 0 && side <= 0);
    side = sx;
}

/* -------------------------------------------------------- memory card */
#define SAVEFILE "DULLDRIFT.S"
static volatile int saving;
static void vmu_load(void) {
    maple_device_t *vmu = maple_enum_type(0, MAPLE_FUNC_MEMCARD); void *b = NULL; int n = 0; vmu_pkg_t p; Save s;
    if (!vmu) { printf("DD no memory card\n"); return; }
    if (vmufs_read(vmu, SAVEFILE, &b, &n) < 0 || !b) { printf("DD nothing saved\n"); return; }
    if (vmu_pkg_parse(b, n, &p) == 0 && p.data_len >= (int)sizeof s) { memcpy(&s, p.data, sizeof s); printf("DD saved game %s\n", game_load(&s) ? "loaded" : "refused"); }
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
    printf("DD ready\n");
    malloc_stats();
    uint64_t last = timer_us_gettime64(), mark = last, busy = 0, worst = 0; int frames = 0, maxq = 0, state = -1;
    for (;;) {
        uint64_t now = timer_us_gettime64(); float dt = (now - last) * 1e-6f; last = now;
        Input in; read_input(&in);
#ifdef DD_TOUR                                    /* make TOUR=1: stands at every sight for the pictures */
        {
            static const float at[][5] = { { 485, 350, 0, 0, 3 }, { 805, 510, 0, 0, 3 }, { 880, 474, 0, 0, 3 }, { 880, 509, PI, 1, 4 }, { 880, 509, PI, 2, 4 }, { 804, 530, 0, 3, 14 }, { 1140, RUNZ, 1.57f, 0, 3 }, { 300, -20, 1.5f, 0, 3 },
                { 1190, 30, 0.8f, 0, 3 }, { 0, 0, 0, 4, 3 }, { 645, 195, 0, 0, 3 }, { 330, 645, 1.57f, 0, 3 }, { 0, 0, 0, 6, 14 }, { 0, 0, 0, 5, 14 }, { 818, 336, 0, 7, 5 }, { 818, 326, 0, 8, 9 } };
            enum { NSPOT = sizeof at / sizeof at[0] };
            static int k = 0; static int first = 1; static float t = 99; t += dt; Car *c = &cars[0];
            if (first || t > at[k][4]) {
                first = 0; t = 0; k = (k + NSPOT - 1) % NSPOT; printf("DD spot %d\n", k); g.state = S_PLAY; int e = (int)at[k][3];
                game_start(e == 4 ? G_HILL : e == 5 || e == 6 ? G_SPRINT : G_FREE); g.autopilot = e == 5 || e == 6; g.msgt = 0;
                if (e < 4 || e > 6) { c->x = at[k][0]; c->z = at[k][1]; c->yaw = g.camyaw = at[k][2]; c->y = groundy(c->x, c->z, street_y(c->x, c->z) + 1); }
                if (e == 1 || e == 2) { g.paint = e == 1 ? 2 : 4; g.stripe = 1; c->model = e == 1 ? M_COUPE : M_MUSCLE; c->color = paints[g.paint]; c->stripe = stripes[g.stripe]; g.shop = 0; }
                if (e == 3) g.heat = 3.5f;
            }
            if (at[k][3] == 5 || at[k][3] == 6) for (int i = at[k][3] == 6; i <= NRIVAL; i++) if (cars[i].boost < 2 || t < 0.1f) cars[i].boost = 100;
            if (at[k][3] >= 7 && t < 0.1f) for (int i = 0; i < NPED; i++) {
                int e8 = at[k][3] == 8; peds[i] = (Ped){ .state = i < 6 ? PD_WALK : PD_OFF, .kind = (i + e8 * 5) % 6, .ci = 5, .cj = 2, .side = 3, .dir = e8 ? -1 : 1, .s = e8 ? 126 - i * 14 : 138.5f - (i % 3) * 0.6f, .d = 17.6f + (e8 ? 0 : (i - 2.5f) * 1.1f), .d0 = 17.6f, .speed = 0.4f, .phase = i, .color = i ? 0xffe85038 + i * 0x181830 : 0xffa8a098, .color2 = 0xff38a0a8, .hop = 9, .yaw = 2.6f }; peds[i].x = 5 * CELL + peds[i].d; peds[i].z = 3 * CELL - peds[i].s;
            }
            if (at[k][3] == 8) { c->vx = c->vf = 0; c->vz = 13; c->yaw = 0; } else
            if (g.mode == G_FREE) { c->vx = c->vy = c->vz = 0; c->wreck = 0; c->safe = 0; g.slow = 1; c->yaw = at[k][2]; if (at[k][3] == 3) { g.bust = 0; } }
        }
#endif
        game_frame(&in, dt);
        sound_frame();
        autosave(dt);
        uint64_t a = timer_us_gettime64();
        pvr_wait_ready();
        uint64_t b = timer_us_gettime64();
        render_frame();
        uint64_t used = (a - now) + (timer_us_gettime64() - b);
        busy += used; if (used > worst) worst = used;
        if (stat_quads > maxq) maxq = stat_quads;
        if (g.state != state) { state = g.state; printf("DD state %d mode %d\n", g.state, g.mode); }
        if (++frames == 300) {
            printf("DD fps %.1f cpu %.1f ms worst %.1f quads %d at %.0f %.0f v %.0f\n", 300e6 / (double)(now - mark), (double)busy / 300e3, (double)worst / 1e3, maxq,
                   (double)cars[0].x, (double)cars[0].z, (double)cars[0].vf);
            mark = now; busy = worst = 0; frames = maxq = 0;
        }
    }
}
