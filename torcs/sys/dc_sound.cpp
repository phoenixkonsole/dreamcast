/* Engines, tyres, crashes, music. What is heard follows CarSoundData.cpp of TORCS. (c) 2026 Pascal Papara, GPL v3 */
#include "dc_kos.h"
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/stream.h>
#include <dc/sound/aica_comm.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <track.h>
#include <car.h>
#include <raceman.h>
#include "dc_sound.h"
#include "tc_race.h"

#define MAXSND 32
int snd_music_vol = 7, snd_fx_vol = 8;
static sfxhnd_t snd[MAXSND];
static int rate_of[MAXSND], nfx, nsnd;
typedef struct { int ch, s, last, lastf; } Loop;
#define NENGINE 6
static Loop engine[NENGINE], skid, road, grass;
static snd_stream_hnd_t stream = SND_STREAM_INVALID;
static file_t song = FILEHND_INVALID;
static uint32_t songbytes, songat, songrate;
static int playing;
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }

static void *music_more(snd_stream_hnd_t, int want, int *got) {
    static uint8_t b[32768] __attribute__((aligned(32)));
    int n = want < (int)sizeof b ? want : (int)sizeof b;
    for (int k = 0; k < n; ) {
        uint32_t m = songbytes - songat;
        if (m > (uint32_t)(n - k)) m = n - k;
        ssize_t r = fs_read(song, b + k, m);
        if (r <= 0) { memset(b + k, 0, n - k); break; }
        k += r; songat += r;
        if (songat >= songbytes) { songat = 0; fs_seek(song, 2048, SEEK_SET); }
    }
    *got = n;
    return b;
}
void snd_poll(void) { if (playing) { static int vol = -1; if (vol != snd_music_vol) snd_stream_volume(stream, (vol = snd_music_vol) * 22); snd_stream_poll(stream); } }
void snd_music(int on) {
    if (stream == SND_STREAM_INVALID || on == playing) return;
    if (on) {
        if (song == FILEHND_INVALID) {
            static uint8_t h[2048] __attribute__((aligned(32)));
            if ((song = fs_open("/cd/MUSIC.BIN", O_RDONLY)) == FILEHND_INVALID) return;
            if (fs_read(song, h, 2048) != 2048 || memcmp(h, "DCM1", 4)) { fs_close(song); song = FILEHND_INVALID; return; }
            memcpy(&songrate, h + 4, 4); memcpy(&songbytes, h + 8, 4);
        }
        snd_stream_start_adpcm(stream, songrate, 0);
        snd_stream_volume(stream, snd_music_vol * 22);
    } else snd_stream_stop(stream);
    playing = on;
}
static void loop_set(Loop *l, int s) {
    if (l->s == s && l->ch >= 0) return;
    if (l->ch < 0) l->ch = snd_sfx_chn_alloc(); else snd_sfx_stop(l->ch);
    l->s = s; l->last = 0; l->lastf = 0;
    if (l->ch < 0 || s < 0 || !snd[s]) return;
    sfx_play_data_t d;
    memset(&d, 0, sizeof d);
    d.chn = l->ch; d.idx = snd[s]; d.vol = 0; d.pan = 128; d.loop = 1; d.freq = rate_of[s];
    snd_sfx_play_ex(&d);
}
static void channel(Loop *l, float pitch, float vol, int pan) {
    int v = (int)(clampf(vol, 0, 1) * 25.5f * snd_fx_vol), f = l->s < 0 ? 0 : (int)(rate_of[l->s] * clampf(pitch, .1f, 6));
    if (l->ch < 0 || l->s < 0 || (!v && !l->last)) return;
    l->last = v; l->lastf = f;
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
    cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = l->ch;
    chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN;
    chan->freq = f; chan->vol = v; chan->pan = pan;
    snd_sh4_to_aica(tmp, cmd->size);
}
void snd_play(int fx, int vol) { if (fx < nfx && snd[fx] && snd_fx_vol) snd_sfx_play(snd[fx], vol * snd_fx_vol / 10, 128); }
void snd_start(const BaseFile *b) {
    const char *f = (const char *)b;
    const SoundRec *r = (const SoundRec *)(f + b->sounds);
    snd_stream_init();
    nfx = b->nfx; nsnd = b->nsound < MAXSND ? b->nsound : MAXSND;
    for (int i = 0; i < nsnd; i++) {
        rate_of[i] = r[i].rate;
        snd[i] = snd_sfx_load_raw_buf((char *)f + b->samples + r[i].at, r[i].bytes, r[i].rate, 16, 1);
        if (snd[i] == SFXHND_INVALID) { printf("TC sound %d failed\n", i); snd[i] = 0; }
    }
    for (int i = 0; i < NENGINE; i++) { engine[i].ch = -1; engine[i].s = -1; }
    skid.ch = road.ch = grass.ch = -1;
    loop_set(&skid, FX_SKID); loop_set(&road, FX_ROAD); loop_set(&grass, FX_GRASS);
    stream = snd_stream_alloc(music_more, 16384);
    printf("TC sound memory free: %d KB\n", (int)snd_mem_available() / 1024);
}
static float accel[TC_MAXCARS];
static void engine_of(int k, const tCarElt *c, const int *engines, const float *scales, float near, int pan) {
    const int i = c->index;
    loop_set(&engine[k], nfx + engines[i]);
    float a = accel[i] = accel[i] * .5f + .5f * (c->_accelCmd * .99f + .01f), r = c->_enginerpm / (c->_enginerpmRedLine + 1), lp = (.75f * r * r + .25f) * a + (1 - a) * .25f * r * r;
    const int out = c->_state & (RM_CAR_STATE_NO_SIMU & ~RM_CAR_STATE_PIT);
    channel(&engine[k], c->_enginerpm * scales[i] / 600, out ? 0 : near * (.35f + .65f * lp), pan);
}
void snd_race(const View *v, int n, const int *engines, const float *scales) {
    int used = 0;
    float sk = 0, rd = 0, gr = 0, skf = 1;
    static int gears[TC_MAXCARS];
    for (int i = 0; i < n; i++) {
        tCarElt *c = &ReInfo->carList[v[i].car];
        engine_of(used++, c, engines, scales, n > 2 ? .42f : n > 1 ? .55f : .62f, n > 2 ? i & 1 ? 200 : 56 : n > 1 ? i ? 170 : 86 : 128);
        if (c->_state & RM_CAR_STATE_NO_SIMU) continue;
        for (int w = 0; w < 4; w++) {
            const tTrackSeg *s = c->priv.wheel[w].seg;
            const char *m = s && s->surface ? s->surface->material : "";
            const float speed = c->pub.speed * .01f;
            if (strstr(m, "grass") || strstr(m, "sand") || strstr(m, "dirt") || strstr(m, "gravel") || strstr(m, "mud")) gr = fmaxf(gr, clampf(speed * 2.2f, 0, .8f));
            else {
                rd = fmaxf(rd, clampf(speed * .55f, 0, .5f));
                if (c->_skid[w] > .05f && c->_skid[w] - .05f > sk) { sk = c->_skid[w] - .05f; skf = .85f + .3f * clampf(c->pub.speed / 50, 0, 1); }
            }
        }
        if (c->_gear != gears[c->index]) { gears[c->index] = c->_gear; snd_play(FX_GEAR, 90); }
    }
    for (int i = 0; n && ReInfo && i < ReInfo->s->_ncars; i++) {                    /* crashes of all that are near */
        tCarElt *c = &ReInfo->carList[i];
        int hit = c->priv.collision;
        c->priv.collision = 0;
        if (!hit) continue;
        float d = 1e9f;
        for (int k = 0; k < n; k++) { const tCarElt *p = &ReInfo->carList[v[k].car]; d = fminf(d, hypotf(p->_pos_X - c->_pos_X, p->_pos_Y - c->_pos_Y)); }
        static uint64_t last;
        uint64_t t = timer_ms_gettime64();
        if (d > 60 || t - last < 130) continue;
        last = t;
        int vol = (int)(clampf(.35f + c->pub.speed * .02f, 0, 1) * (1 - d / 60) * 230);
        if (hit & 16) snd_play(FX_BOTTOM, vol / 2);
        if ((hit & 8) || !(hit & 1) || (hit & 2)) snd_play(FX_CRASH1 + (t / 130) % 3, vol);
    }
    /* the nearest others */
    for (int want = n && n < 3 ? 2 : 0, had = -1; want-- && used < NENGINE; ) {
        const tCarElt *me = &ReInfo->carList[v[0].car], *best = NULL;
        float bd = 70;
        for (int i = 0; i < ReInfo->s->_ncars; i++) {
            const tCarElt *c = &ReInfo->carList[i];
            int seen = i == had;
            for (int k = 0; k < n; k++) seen |= v[k].car == i;
            float d = hypotf(c->_pos_X - me->_pos_X, c->_pos_Y - me->_pos_Y);
            if (!seen && d < bd) { bd = d; best = c; }
        }
        if (!best) break;
        had = best->index;
        float side = (best->_pos_X - me->_pos_X) * sinf(me->_yaw) - (best->_pos_Y - me->_pos_Y) * cosf(me->_yaw);
        engine_of(used++, best, engines, scales, .5f * (1 - bd / 70), 128 + (int)clampf(side * 8, -90, 90));
    }
    for (; used < NENGINE; used++) channel(&engine[used], 1, 0, 128);
    channel(&skid, skf, clampf(sk * 1.1f, 0, .75f), 128);
    channel(&road, .6f + rd * 1.4f, rd * .7f, 128);
    channel(&grass, .8f + gr * .6f, gr * .7f, 128);
}
