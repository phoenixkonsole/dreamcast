/* The mixer: every program's voices are mixed to one 44.1 kHz stereo stream of the AICA. */
#include "kernel.h"
#include <dc/sound/sound.h>
#include <dc/sound/stream.h>
#include <string.h>
#include <malloc.h>

#define RATE 44100
#define CHUNK 512
struct QVoice {
    QVoice *next;
    int rate, chans, l, r, dead;
    QVoiceFn fn;
    void *user;
    uint32_t pos, step;                                 /* 16.16 in buf */
    int have;
    QProc *proc;
    int16_t *buf;
};
static QVoice *voices;
static mutex_t lock = MUTEX_INITIALIZER;
static snd_stream_hnd_t hnd = SND_STREAM_INVALID;
static int master = 80, muted;
int sound_voices;
static int32_t mixb[SND_STREAM_BUFFER_MAX_PCM8 / 8];
static int16_t outb[SND_STREAM_BUFFER_MAX_PCM8 / 4] __attribute__((aligned(32)));

static void mix_voice(QVoice *v, int32_t *m, int n)
{
    int l = v->l, r = v->r;
    while (n > 0) {
        uint32_t p = v->pos, end;
        if ((int)(p >> 16) >= v->have) {
            int got;
            p -= v->have << 16;
            got = v->fn(v->user, v->buf, CHUNK);
            if (got <= 0) { v->dead = 1; return; }
            v->have = got;
            if ((int)(p >> 16) >= got) p = 0;
        }
        end = v->have << 16;
        if (v->chans == 2)
            for (; n > 0 && p < end; n--, p += v->step, m += 2) {
                const int16_t *s = v->buf + (p >> 16) * 2;
                m[0] += (s[0] * l) >> 8; m[1] += (s[1] * r) >> 8;
            }
        else
            for (; n > 0 && p < end; n--, p += v->step, m += 2) {
                int s = v->buf[p >> 16];
                m[0] += (s * l) >> 8; m[1] += (s * r) >> 8;
            }
        v->pos = p;
    }
}
static void *fill(snd_stream_hnd_t h, int want, int *got)
{
    int n = want / 4, i, vol = muted ? 0 : master * 256 / 100;       /* want: bytes of stereo 16 bit */
    QVoice *v, **pp;
    (void)h;
    if (n > (int)(sizeof mixb / 8)) n = sizeof mixb / 8;
    *got = n * 4;
    if (!voices) { memset(outb, 0, n * 4); return outb; }
    memset(mixb, 0, n * 8);
    mutex_lock(&lock);
    for (v = voices; v; v = v->next) if (!v->dead) mix_voice(v, mixb, n);
    for (pp = &voices; (v = *pp); )
        if (v->dead == 2) { *pp = v->next; free(v->buf); free(v); sound_voices--; } else pp = &v->next;
    mutex_unlock(&lock);
    for (i = 0; i < n * 2; i++) {
        int32_t s = (mixb[i] * vol) >> 8;
        outb[i] = s > 32767 ? 32767 : s < -32768 ? -32768 : s;
    }
    return outb;
}
static void *thread(void *a)
{
    (void)a;
    for (;;) { snd_stream_poll(hnd); thd_sleep(15); }
    return NULL;
}
void sound_init(void)
{
    kthread_attr_t at = { .stack_size = 16384, .prio = 7, .label = "mixer" };
    if (snd_stream_init_ex(2, 16384) < 0) return;
    hnd = snd_stream_alloc(fill, 16384);
    if (hnd == SND_STREAM_INVALID) return;
    snd_stream_volume(hnd, 255);
    snd_stream_start(hnd, RATE, 1);
    thd_create_ex(&at, thread, NULL);
}
QVoice *qsnd_open(int rate, int chans, QVoiceFn fn, void *user)
{
    QVoice *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    v->buf = malloc(CHUNK * 2 * chans);
    if (!v->buf) { free(v); return NULL; }
    v->proc = proc_current(); v->rate = rate; v->chans = chans; v->fn = fn; v->user = user; v->l = v->r = 256;
    v->step = ((uint64_t)rate << 16) / RATE;
    mutex_lock(&lock); v->next = voices; voices = v; sound_voices++; mutex_unlock(&lock);
    return v;
}
void qsnd_volume(QVoice *v, int l, int r) { v->l = l; v->r = r; }
void qsnd_rate(QVoice *v, int rate) { v->rate = rate; v->step = ((uint64_t)rate << 16) / RATE; }
/* after this the voice's function is not called any more; the mixer frees the voice */
void qsnd_close(QVoice *v) { if (!v) return; mutex_lock(&lock); v->dead = 2; mutex_unlock(&lock); }
void qsnd_master(int p, int m) { master = p < 0 ? 0 : p > 100 ? 100 : p; muted = m; }
int qsnd_get_master(int *m) { if (m) *m = muted; return master; }

/* ------------------------------------------------------------------ files and beeps */
typedef struct { FILE *f; /* NULL: a beep */ int left, bits, chans, hz, n, total; } Play;
static int play_fn(void *u, int16_t *out, int frames)
{
    Play *p = u;
    int n, i, bytes = frames * p->chans * p->bits / 8;
    if (!p->f) {                                        /* a beep that fades */
        for (i = 0; i < frames && p->n < p->total; i++, p->n++)
            out[i] = ((p->n * p->hz * 2 / RATE) & 1 ? 9000 : -9000) * (p->total - p->n) / p->total;
        if (!i) free(p);
        return i;
    }
    if (bytes > p->left) bytes = p->left;
    n = bytes > 0 ? (int)fread(out, 1, bytes, p->f) : 0;
    p->left -= n;
    if (n <= 0) { fclose(p->f); free(p); return 0; }
    n = n * 8 / p->bits;
    if (p->bits == 8) for (i = n - 1; i >= 0; i--) out[i] = (((uint8_t *)out)[i] - 128) << 8;
    return n / p->chans;
}
static void reap_when_done(QVoice *v) { mutex_lock(&lock); if (v->dead == 1) v->dead = 2; mutex_unlock(&lock); }
static QVoice *mine[8];
static void keep(QVoice *v)
{
    int i;
    for (i = 0; i < 8; i++) if (mine[i] && mine[i]->dead == 1) { reap_when_done(mine[i]); mine[i] = NULL; }
    for (i = 0; i < 8; i++) if (!mine[i]) { mine[i] = v; return; }
}
int qsnd_play_wav(const char *path)
{
    uint8_t h[12], c[8], fm[16];
    Play *p;
    int rate = 0;
    char real[256];
    FILE *f = fopen(qrx_path(path, real, sizeof real), "rb");
    if (!f) return 0;
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { fclose(f); return 0; }
    p = calloc(1, sizeof *p);
    while (p && fread(c, 1, 8, f) == 8) {
        uint32_t n = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
        if (!memcmp(c, "fmt ", 4) && n >= 16) {
            if (fread(fm, 1, 16, f) != 16 || (fm[0] | fm[1] << 8) != 1) break;
            p->chans = fm[2]; rate = fm[4] | fm[5] << 8 | fm[6] << 16; p->bits = fm[14];
            fseek(f, (n - 16 + 1) & ~1u, SEEK_CUR);
        } else if (!memcmp(c, "data", 4)) {
            if (!rate || p->chans < 1 || p->chans > 2 || (p->bits != 8 && p->bits != 16)) break;
            p->f = f; p->left = n;
            QVoice *v = qsnd_open(rate, p->chans, play_fn, p);
            if (!v) break;
            keep(v);
            return 1;
        } else fseek(f, (n + 1) & ~1u, SEEK_CUR);
    }
    free(p); fclose(f);
    return 0;
}
void qsnd_beep(int hz, int ms)
{
    Play *p = calloc(1, sizeof *p);
    QVoice *v;
    if (!p) return;
    p->hz = hz; p->total = RATE / 1000 * ms; p->chans = 1; p->bits = 16;
    v = qsnd_open(RATE, 1, play_fn, p);
    if (v) keep(v); else free(p);
}
void sound_proc_gone(QProc *p)
{
    QVoice *v;
    mutex_lock(&lock);
    for (v = voices; v; v = v->next) if (v->proc == p && p) { v->dead = 2; v->proc = NULL; }
    mutex_unlock(&lock);
}
