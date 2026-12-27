/* The sound channels of the Mac on the AICA, and the music from the disc. MIT licence.
 *
 * Effects are Yamaha ADPCM as the converter writes them: 'CMSN', rate, samples, start and
 * end of the loop (no loop if both are 0), 12 bytes unused, data. They stay in the memory
 * of the sound chip. Music: 'CMMU', rate, bytes, filled up to 2048 bytes, then stereo. */
#include <kos.h>
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/stream.h>
#include <dc/sound/aica_comm.h>
#include <Pomme.h>
#include "dc.h"

void dc_file_place(short, uint32_t *, uint32_t *);

typedef struct { char magic[4]; uint32_t rate, samples, start, end; sfxhnd_t sfx; uint32_t pad[3]; } Effect;     /* 36 bytes */
struct SndChannel { int ch; bool music, busy, loop, paused; const Effect *fx; int freq, left, right; uint64_t until, stopped; };

/* ------------------------------------------------------------ music */
#define RING 131072
#define STEP 16384
static uint8_t ring[RING] __attribute__((aligned(32)));
static volatile uint32_t rin, rout; static snd_stream_hnd_t stream = SND_STREAM_INVALID;
static struct { volatile uint32_t base, size, rate; volatile int wanted, loop, volume, hold; } song;
static mutex_t song_lock = MUTEX_INITIALIZER; static int late;

static void *music_data(snd_stream_hnd_t h, int want, int *got) {
    static uint8_t b[32768] __attribute__((aligned(32))); (void)h;
    int n = want < (int)sizeof b ? want : (int)sizeof b, have = rin - rout, m = have < n ? have : n, w = rout % RING, a = RING - w < m ? RING - w : m;
    memcpy(b, ring + w, a); memcpy(b + a, ring, m - a); rout += m;
    if (m < n) { memset(b + m, 0x80, n - m); late++; }
    *got = n;
    return b;
}
static void *music_thread(void *arg) {
    file_t f = fs_open(dc_pak_path(), O_RDONLY); int now = 0, vol = -1; uint32_t pos = 0; bool on = false;
    static uint8_t in[STEP] __attribute__((aligned(32))); (void)arg;
    for (;;) {
        mutex_lock(&song_lock);
        int want = song.wanted; uint32_t base = song.base, size = song.size, rate = song.rate; bool loop = song.loop; int v = song.hold ? 0 : song.volume;
#ifdef CM_QUIET
        v = 0;
#endif

        mutex_unlock(&song_lock);
        if (want != now) { if (on) snd_stream_stop(stream); on = false; now = want; pos = 0; rin = rout = 0; vol = -1; }
        if (!size) { thd_sleep(20); continue; }
        if (on) { if (v != vol) snd_stream_volume(stream, vol = v); snd_stream_poll(stream); }
        if (pos < size && RING - (rin - rout) >= STEP) {
            uint32_t n = size - pos < STEP ? size - pos : STEP; ssize_t r = -1;
            if (fs_seek(f, base + pos, SEEK_SET) == (off_t)(base + pos)) r = fs_read(f, in, STEP);
            if (r < (ssize_t)n) { thd_sleep(100); continue; }
            uint32_t w = rin % RING, a = RING - w < n ? RING - w : n;
            memcpy(ring + w, in, a); memcpy(ring, in + a, n - a); rin += n; pos += n;
            if (pos >= size && loop) pos = 0;
        } else thd_sleep(20);
        if (!on && (rin - rout >= STEP * 4 || pos >= size)) { snd_stream_start_adpcm(stream, rate, 1); snd_stream_volume(stream, vol = v); on = true; }
        if (on && pos >= size && rin == rout) { snd_stream_stop(stream); on = false; mutex_lock(&song_lock); if (song.wanted == now) song.size = 0; mutex_unlock(&song_lock); }
    }
    return NULL;
}
OSErr SndStartFilePlay(SndChannelPtr c, short ref, short a, long b, Ptr p, void *s, FilePlayCompletionUPP u, Boolean async) {
    uint32_t off, size, h[4]; (void)c; (void)a; (void)b; (void)p; (void)s; (void)u; (void)async; long n = 12;
    dc_file_place(ref, &off, &size);
    if (FSRead(ref, &n, (Ptr)h) || memcmp(h, "CMMU", 4)) return badFileFormat;
    mutex_lock(&song_lock);
    song.base = off + 2048; song.rate = h[1]; song.size = h[2]; song.wanted++; song.loop = 0; song.hold = 0;
    mutex_unlock(&song_lock);
    return noErr;
}
OSErr SndStopFilePlay(SndChannelPtr c, Boolean now) { (void)c; (void)now; mutex_lock(&song_lock); song.size = 0; song.wanted++; mutex_unlock(&song_lock); return noErr; }

/* ---------------------------------------------------------- effects */
void dc_sound_init(void) {
    snd_stream_init();
    stream = snd_stream_alloc(music_data, 16384);
    kthread_t *t = stream == SND_STREAM_INVALID ? NULL : thd_create(1, music_thread, NULL);
    if (t) thd_set_prio(t, PRIO_DEFAULT - 1); else printf("CM no music\n");
}
SndListHandle Pomme_SndLoadFileAsResource(short ref) {
    long n = 0; Effect e;
    GetEOF(ref, &n);
    uint8_t *b = memalign(32, (n + 31) & ~31);
    if (!b) return NULL;
    if (FSRead(ref, &n, (Ptr)b) || memcmp(b, "CMSN", 4)) { free(b); return NULL; }
    memset(&e, 0, sizeof e); memcpy(&e, b, 20);
    e.sfx = snd_sfx_load_raw_buf((char *)b + 32, n - 32, e.rate, 4, 1);
    free(b);
    if (e.sfx == SFXHND_INVALID) printf("CM no sound memory, %lu free\n", (unsigned long)snd_mem_available());
    Handle h = NewHandle(sizeof e); if (h) memcpy(*h, &e, sizeof e);
    return h;
}
void dc_sound_forget(void *p) { Effect *e = p; if (!memcmp(e->magic, "CMSN", 4) && e->sfx != SFXHND_INVALID) snd_sfx_unload(e->sfx); e->magic[0] = 0; }

OSErr SndNewChannel(SndChannelPtr *c, short synth, long init, SndCallBackProcPtr cb) {
    (void)synth; (void)cb;
    *c = calloc(1, sizeof **c); (*c)->ch = -1; (*c)->freq = 0x10000; (*c)->left = (*c)->right = 256;
    if (init == initStereo) (*c)->music = true;
    else if (((*c)->ch = snd_sfx_chn_alloc()) < 0) return -1;
    return noErr;
}
OSErr SndDisposeChannel(SndChannelPtr c, Boolean now) { (void)now; if (c->ch >= 0) { snd_sfx_stop(c->ch); snd_sfx_chn_free(c->ch); } free(c); return noErr; }

static void loudness(const struct SndChannel *c, int *vol, int *pan) {
    int l = c->left, r = c->right, m = l > r ? l : r;
    *vol = c->paused ? 0 : m * 224 / 256;             /* four engines and the music together stay below the limit */ if (*vol > 255) *vol = 255;
    float q = m <= 0 ? 1 : (float)(l < r ? l : r) / m; int s = q < 0.006f ? 15 : (int)(-2 * log2f(q) + 0.5f);      /* 3 dB each */
    *pan = l > r ? 128 - 8 * s : 128 + 8 * s; if (*pan > 255) *pan = 255;
}
static void update(const struct SndChannel *c, uint32_t what) {
    if (c->ch < 0 || !c->busy || !c->fx) return;
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan); int v, p; loudness(c, &v, &p);
    memset(tmp, 0, sizeof tmp);
    cmd->cmd = AICA_CMD_CHAN; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = c->ch;
    chan->cmd = AICA_CH_CMD_UPDATE | what; chan->freq = (uint64_t)c->fx->rate * c->freq >> 16; chan->vol = v; chan->pan = p;
    snd_sh4_to_aica(tmp, cmd->size);
}
OSErr SndChannelStatus(SndChannelPtr c, short n, SCStatusPtr s) {
    (void)n;
    if (c->busy && !c->loop && !c->paused && timer_ms_gettime64() > c->until) c->busy = false;
    s->scChannelBusy = c->music ? song.size != 0 : c->busy; s->scChannelPaused = c->paused;
    return noErr;
}
OSErr SndDoImmediate(SndChannelPtr c, const SndCommand *m) {
    uint64_t now = timer_ms_gettime64();
    switch (m->cmd) {
    case quietCmd: if (c->busy) { snd_sfx_stop(c->ch); c->busy = false; } c->freq = 0x10000; break;
    case volumeCmd:
        c->left = m->param2 & 0xffff; c->right = m->param2 >> 16 & 0xffff;
        if (c->music) { int v = (c->left + c->right) / 2; song.volume = v > 255 ? 255 : v; }
        else update(c, AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN);
        break;
    case bufferCmd: {
        const Effect *e = (const Effect *)m->ptr;
        if (c->ch < 0 || e->sfx == SFXHND_INVALID) break;
        c->fx = e; c->busy = true; c->paused = false; c->loop = e->end > e->start; c->freq = 0x10000; c->until = now + e->samples * 1000 / e->rate + 30;
        sfx_play_data_t d = { .chn = c->ch, .idx = e->sfx, .loop = c->loop, .freq = e->rate, .loopstart = e->start, .loopend = e->end };
        loudness(c, &d.vol, &d.pan); snd_sfx_play_ex(&d);
        break;
    }
    case rateMultiplierCmd:
        if (!c->fx || m->param2 == c->freq || m->param2 <= 0) break;
        if (c->busy && now < c->until) c->until = now + (c->until - now) * c->freq / m->param2;
        c->freq = m->param2; update(c, AICA_CH_UPDATE_SET_FREQ);
        break;
    case pommeSetLoopCmd: if (c->music) song.loop = m->param1; break;
    case pommePausePlaybackCmd: case pommeResumePlaybackCmd: {
        bool p = m->cmd == pommePausePlaybackCmd;
        if (c->music) { song.hold = p; break; }
        if (p != c->paused) { c->paused = p; if (p) c->stopped = now; else c->until += now - c->stopped; update(c, AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN); }
        break;
    }
    default: break;
    }
    return noErr;
}
