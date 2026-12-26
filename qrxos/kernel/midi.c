/* A General MIDI synthesizer on the voices of the AICA. The sounds are computed after the start (no sample
 * data on the disc) and lie in the sound memory, about 500 KB; the SH-4 only sets pitch and volume a hundred
 * times a second. The songs of all programs share its 16 channels. qmidi_song_* plays Standard MIDI Files. */
#include "kernel.h"
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/aica_comm.h>
#include <dc/spu.h>
#include <malloc.h>
#include <math.h>
#include <string.h>

#define VOICES 24
#define TICK 10                                         /* ms */
#define PI2 6.2831853f

/* ------------------------------------------------------------------ the sounds */
typedef struct { uint32_t addr; uint16_t start, end; uint16_t period; } Sample;        /* period 0: a drum, played once at 22050 Hz */
enum { W_PIANO, W_EPIANO, W_BELL, W_ORGAN, W_REED, W_NYLON, W_STEEL, W_DIST, W_BASS, W_SLAP, W_STRING, W_CHOIR, W_BRASS, W_SAX, W_CLARI,
       W_FLUTE, W_SQUARE, W_SAW, W_PAD, W_N };
/* amplitude of the harmonic h: h^-slope * exp(-h * dark), even harmonics times even; the attack goes from dark0 to dark1 */
static const struct { float slope, dark0, dark1, even; uint8_t attack, loop, chorus; float drive; } recipe[W_N] = {
    [W_PIANO] = { 1.0, .04, .22, .8, 40, 8, 1, 0 },   [W_EPIANO] = { 1.3, .10, .9, .5, 32, 1, 0, 0 },  [W_BELL] = { 0, 0, 0, 1, 0, 4, 0, 0 },
    [W_ORGAN] = { 0, 0, 0, 1, 0, 32, 1, 0 },           [W_REED] = { .7, .10, .10, .6, 0, 32, 1, 0 },    [W_NYLON] = { 1.2, .06, .45, .9, 32, 1, 0, 0 },
    [W_STEEL] = { .8, .03, .25, .9, 40, 8, 1, 0 },     [W_DIST] = { .9, .03, .05, 1, 0, 32, 1, 6 },     [W_BASS] = { 1.1, .10, .40, .7, 16, 1, 0, 0 },
    [W_SLAP] = { .7, .02, .22, .9, 16, 1, 0, 0 },      [W_STRING] = { 1.0, .07, .07, 1, 0, 48, 2, 0 },  [W_CHOIR] = { 0, 0, 0, 1, 0, 48, 2, 0 },
    [W_BRASS] = { .6, .30, .11, 1, 12, 16, 1, 0 },     [W_SAX] = { .5, .20, .15, .8, 8, 1, 0, 0 },      [W_CLARI] = { .8, .12, .12, .12, 0, 1, 0, 0 },
    [W_FLUTE] = { 2.0, .30, .30, .9, 0, 16, 1, 0 },    [W_SQUARE] = { 1.0, .02, .02, 0, 0, 32, 1, 0 },  [W_SAW] = { 1.0, .02, .02, 1, 0, 32, 1, 0 },
    [W_PAD] = { 1.2, .15, .15, 1, 0, 48, 2, 0 },
};
static const struct { uint8_t top, harm, period; } range[3] = { { 50, 40, 128 }, { 72, 16, 64 }, { 127, 5, 32 } };    /* fewer harmonics for high notes */
enum { D_KICK, D_SNARE, D_CLAP, D_HAT, D_OPEN, D_TOM, D_CRASH, D_RIDE, D_STICK, D_BELL, D_SHAKER, D_CONGA, D_N };
static const uint16_t drum_ms[D_N] = { 260, 240, 200, 60, 420, 420, 1300, 900, 45, 220, 80, 230 };
static Sample wave[W_N][3], drum[D_N];
static float sintab[1024];
static float sn(float turns) { return sintab[(int)(turns * 1024.f) & 1023]; }
static uint32_t rnd_s = 12345;
static float rnd(void) { rnd_s = rnd_s * 1664525u + 1013904223u; return (int32_t)rnd_s * (1.f / 2147483648.f); }

static int put(Sample *s, float *f, int n, float peak)      /* scales, stores in the sound memory */
{
    int16_t *b = memalign(32, (n * 2 + 31) & ~31);
    float m = 1e-6f;
    int i;
    if (!b) return 0;
    for (i = 0; i < n; i++) if (fabsf(f[i]) > m) m = fabsf(f[i]);
    m = peak / m;
    for (i = 0; i < n; i++) b[i] = (int)(f[i] * m);
    s->addr = snd_mem_malloc((n * 2 + 31) & ~31);
    if (s->addr) spu_memload(s->addr, b, (n * 2 + 31) & ~31);
    free(b);
    return s->addr != 0;
}
static float partial(int w, int h, float dark)
{
    static const float organ[9] = { 0, 1, .8f, .55f, .4f, 0, .3f, 0, .22f };
    if (w == W_ORGAN) return h < 9 ? organ[h] : 0;
    if (w == W_CHOIR) {                                 /* "ah": formants around the 3rd and 5th harmonic of the middle range */
        float a = h - 2.6f, b = h - 5.f;
        return .9f * expf(-a * a * .5f) + .45f * expf(-b * b * .8f) + (h == 1 ? .7f : 0);
    }
    return powf(h, -recipe[w].slope) * expf(-h * dark) * (h & 1 ? 1.f : recipe[w].even);
}
static int make_wave(int w, int r)
{
    static const float bell[5][3] = { { 1, 1, 0 }, { 2, .5f, 0 }, { 2.75f, .55f, 0 }, { 5.5f, .35f, 0 }, { 8.25f, .15f, 0 } };
    int per = range[r].period, na = recipe[w].attack * per, nl = recipe[w].loop * per, n = na + nl, h, i, k;
    float *f = calloc(n, sizeof *f);
    int ok;
    if (!f) return 0;
    if (w == W_BELL) {
        for (h = 0; h < 5 && (h < 3 || r < 2); h++) for (i = 0; i < n; i++) f[i] += bell[h][1] * sn(bell[h][0] * i / per);
    } else for (h = 1; h <= range[r].harm; h++) {
        float a0 = partial(w, h, recipe[w].dark0), a1 = partial(w, h, recipe[w].dark1), ph = (h * 0.618f), da = na ? (a1 - a0) / na : 0;
        for (k = 0; k <= recipe[w].chorus; k++) {       /* the voices of the chorus beat a whole number of times in the loop */
            int cyc = h * recipe[w].loop + (k == 1 ? (h + 1) / 2 : k == 2 ? -((h + 2) / 3) : 0);
            uint32_t p = (uint32_t)(int32_t)((ph + k * .37f * h) * 65536.f) << 16, st = (uint32_t)((uint64_t)cyc * 4294967296ull / nl);
            float a = na ? a0 : a1, g = k ? .7f : 1.f;
            if (a0 < .001f && a1 < .001f) break;
            for (i = 0; i < n; i++, p += st) { f[i] += a * g * sintab[p >> 22]; if (i < na) a += da; }
        }
    }
    if (recipe[w].drive > 0) {                          /* the amplifier of the guitar */
        float m = 0;
        for (i = 0; i < n; i++) if (fabsf(f[i]) > m) m = fabsf(f[i]);
        m = recipe[w].drive / m;
        for (i = 0; i < n; i++) { float x = f[i] * m; f[i] = x / (1.f + fabsf(x)); }
    }
    wave[w][r].start = na; wave[w][r].end = n; wave[w][r].period = per;
    ok = put(&wave[w][r], f, n, w == W_DIST || w == W_SQUARE ? 9000.f : 14000.f);
    free(f);
    return ok;
}
static int make_drum(int d)
{
    int n = drum_ms[d] * 22050 / 1000, i, ok;
    float *f = calloc(n, sizeof *f), lp = 0, lp2 = 0, ph = 0, ph2 = 0;
    if (!f) return 0;
    for (i = 0; i < n; i++) {
        float t = i / 22050.f, w = rnd(), hp, x = 0, end = i > n - 200 ? (n - i) / 200.f : 1.f;
        lp += (w - lp) * .35f; hp = w - lp; lp2 += (hp - lp2) * .6f;
        switch (d) {
        case D_KICK: ph += (48 + 130 * expf(-t * 38)) / 22050.f; x = sn(ph) * expf(-t * 13) + .25f * lp * expf(-t * 250); break;
        case D_SNARE: ph += (185 + 90 * expf(-t * 60)) / 22050.f; ph2 += 331 / 22050.f; x = (.55f * sn(ph) + .25f * sn(ph2)) * expf(-t * 24) + .75f * (hp * .7f + lp * .5f) * expf(-t * 17); break;
        case D_CLAP: { float q = t < .03f ? fmodf(t, .01f) : t - .03f; x = (lp2 + lp * .5f) * expf(-q * (t < .03f ? 180 : 24)); break; }
        case D_HAT: x = (hp - lp2 * .5f) * expf(-t * 70); break;
        case D_OPEN: x = (hp - lp2 * .5f) * expf(-t * 9); break;
        case D_TOM: ph += (100 + 60 * expf(-t * 18)) / 22050.f; x = sn(ph) * expf(-t * 8.5f) + .12f * lp * expf(-t * 60); break;
        case D_CRASH: x = (hp * .8f + lp * .25f + .06f * (sn(t * 3127) + sn(t * 4493) + sn(t * 5519))) * expf(-t * 3.2f); break;
        case D_RIDE: x = .35f * hp * expf(-t * 6) + .16f * (sn(t * 2947) + sn(t * 4271) + sn(t * 5813) + sn(t * 7411)) * expf(-t * 4.5f); break;
        case D_STICK: x = (sn(t * 1750) + .6f * sn(t * 2610)) * expf(-t * 110); break;
        case D_BELL: x = ((sn(t * 562) > 0 ? .5f : -.5f) + (sn(t * 845) > 0 ? .5f : -.5f)) * expf(-t * 17); break;
        case D_SHAKER: x = hp * (t < .015f ? t / .015f : expf(-(t - .015f) * 55)); break;
        case D_CONGA: ph += (210 + 50 * expf(-t * 40)) / 22050.f; x = sn(ph) * expf(-t * 19) + .15f * lp * expf(-t * 120); break;
        }
        f[i] = x * end;
    }
    drum[d].start = 0; drum[d].end = n; drum[d].period = 0;
    ok = put(&drum[d], f, n, 20000.f);
    free(f);
    return ok;
}

/* ------------------------------------------------------------------ the instruments: attack and release in ms, fall in ms to the half */
typedef struct { uint8_t wave; uint8_t gain; int8_t shift; uint16_t attack, half; uint8_t hold; uint16_t release; } Inst;    /* hold: percent of the level that stays */
static const Inst group[16] = {
    { W_PIANO, 105, 0, 0, 700, 0, 160 },   { W_BELL, 80, 0, 0, 450, 0, 300 },     { W_ORGAN, 75, 0, 8, 0, 100, 50 },     { W_STEEL, 90, 0, 0, 600, 0, 120 },
    { W_BASS, 125, 0, 0, 900, 0, 70 },     { W_STRING, 80, 0, 60, 0, 100, 200 },  { W_STRING, 80, 0, 90, 0, 100, 250 },  { W_BRASS, 85, 0, 25, 900, 75, 80 },
    { W_SAX, 75, 0, 20, 0, 100, 70 },      { W_FLUTE, 95, 0, 30, 0, 100, 90 },    { W_SAW, 65, 0, 4, 0, 100, 80 },       { W_PAD, 80, 0, 220, 0, 100, 500 },
    { W_PAD, 80, 0, 60, 1500, 40, 500 },   { W_STEEL, 85, 0, 0, 350, 0, 120 },    { W_BELL, 80, 0, 0, 250, 0, 200 },     { W_PAD, 60, 0, 100, 0, 100, 300 },
};
static const struct { uint8_t prog; Inst i; } single[] = {
    { 4, { W_EPIANO, 110, 0, 0, 700, 0, 150 } },  { 5, { W_EPIANO, 105, 0, 0, 600, 0, 150 } }, { 6, { W_STEEL, 80, 0, 0, 400, 0, 60 } },  { 7, { W_SLAP, 80, 0, 0, 350, 0, 50 } },
    { 12, { W_EPIANO, 105, 0, 0, 150, 0, 120 } }, { 13, { W_EPIANO, 105, 0, 0, 80, 0, 80 } },  { 15, { W_STEEL, 85, 0, 0, 300, 0, 150 } },
    { 20, { W_REED, 80, 0, 40, 0, 100, 80 } },    { 21, { W_REED, 80, 0, 25, 0, 100, 60 } },   { 22, { W_REED, 80, 0, 20, 0, 100, 60 } }, { 23, { W_REED, 80, 0, 25, 0, 100, 60 } },
    { 24, { W_NYLON, 110, 0, 0, 500, 0, 120 } },  { 26, { W_NYLON, 105, 0, 0, 450, 0, 100 } }, { 28, { W_STEEL, 85, 0, 0, 70, 0, 40 } },
    { 29, { W_DIST, 78, 0, 3, 0, 100, 60 } },     { 30, { W_DIST, 82, 0, 2, 0, 100, 60 } },    { 31, { W_BELL, 70, 12, 0, 500, 0, 150 } },
    { 36, { W_SLAP, 110, 0, 0, 600, 0, 60 } },    { 37, { W_SLAP, 110, 0, 0, 600, 0, 60 } },   { 38, { W_SAW, 90, 0, 0, 700, 30, 60 } },  { 39, { W_SQUARE, 90, 0, 0, 800, 30, 60 } },
    { 45, { W_NYLON, 100, 0, 0, 110, 0, 90 } },   { 46, { W_NYLON, 105, 0, 0, 600, 0, 250 } }, { 47, { W_BASS, 125, 0, 0, 260, 0, 250 } },
    { 52, { W_CHOIR, 90, 0, 90, 0, 100, 250 } },  { 53, { W_CHOIR, 90, 0, 60, 0, 100, 200 } }, { 54, { W_CHOIR, 85, 0, 40, 0, 100, 200 } }, { 55, { W_BRASS, 95, 0, 0, 180, 0, 150 } },
    { 68, { W_REED, 70, 0, 25, 0, 100, 60 } },    { 69, { W_REED, 70, 0, 25, 0, 100, 60 } },   { 70, { W_REED, 75, 0, 25, 0, 100, 60 } }, { 71, { W_CLARI, 90, 0, 25, 0, 100, 70 } },
    { 80, { W_SQUARE, 65, 0, 3, 0, 100, 60 } },   { 85, { W_CHOIR, 85, 0, 30, 0, 100, 120 } }, { 91, { W_CHOIR, 80, 0, 200, 0, 100, 500 } },
    { 105, { W_SLAP, 90, 0, 0, 180, 0, 80 } },    { 109, { W_REED, 80, 0, 25, 0, 100, 60 } },  { 110, { W_STRING, 80, 0, 40, 0, 100, 120 } }, { 111, { W_REED, 80, 0, 15, 0, 100, 60 } },
    { 116, { W_BASS, 125, 0, 0, 200, 0, 150 } },  { 117, { W_BASS, 120, 0, 0, 140, 0, 120 } }, { 118, { W_BASS, 115, 0, 0, 120, 0, 100 } },
};
/* notes 35 to 81 of the drum channel: sound, speed in percent, volume */
static const struct { uint8_t d, speed, gain; } kit[47] = {
    { D_KICK, 88, 125 }, { D_KICK, 100, 125 }, { D_STICK, 80, 90 }, { D_SNARE, 100, 105 }, { D_CLAP, 100, 90 }, { D_SNARE, 115, 105 }, { D_TOM, 72, 110 }, { D_HAT, 100, 60 },
    { D_TOM, 84, 110 }, { D_HAT, 85, 60 }, { D_TOM, 100, 110 }, { D_OPEN, 100, 60 }, { D_TOM, 118, 110 }, { D_TOM, 138, 110 }, { D_CRASH, 100, 80 }, { D_TOM, 160, 110 },
    { D_RIDE, 100, 70 }, { D_CRASH, 82, 80 }, { D_BELL, 180, 50 }, { D_HAT, 130, 60 }, { D_CRASH, 135, 70 }, { D_BELL, 100, 60 }, { D_CRASH, 115, 80 }, { D_CLAP, 60, 60 },
    { D_RIDE, 92, 70 }, { D_CONGA, 150, 90 }, { D_CONGA, 115, 90 }, { D_CONGA, 125, 90 }, { D_CONGA, 105, 90 }, { D_CONGA, 80, 90 }, { D_TOM, 210, 90 }, { D_TOM, 165, 90 },
    { D_BELL, 145, 55 }, { D_BELL, 105, 55 }, { D_SHAKER, 80, 60 }, { D_SHAKER, 120, 60 }, { 0, 0, 0 }, { 0, 0, 0 }, { D_SHAKER, 60, 60 }, { D_SHAKER, 45, 60 },
    { D_STICK, 115, 90 }, { D_STICK, 140, 85 }, { D_STICK, 100, 85 }, { D_CONGA, 210, 60 }, { D_CONGA, 170, 60 }, { D_BELL, 240, 45 }, { D_BELL, 230, 45 },
};

/* ------------------------------------------------------------------ the voices */
typedef struct {
    int hw, on, chan, note, held, sust;
    const Sample *s;
    Inst in;
    float env, rate, level;                             /* rate: Hz times period at the note itself */
    int age, last_vol, last_freq, last_pan;
} Voice;
static Voice voice[VOICES];
static struct { uint8_t prog, vol, expr, pan, pedal, rpn_l, rpn_h, mod; float bend, range; } chan[16];
static mutex_t lock = MUTEX_INITIALIZER;
static semaphore_t wake = SEM_INITIALIZER(0);
static volatile int state;
static int device_vol = 256, clock_n;                   /* state 1: ready, -1: no room in the sound memory */
static QProc *user;
struct QMidiSong {
    QMidiSong *next;
    uint8_t *data;
    int len, ntrk, division, playing, loop;
    struct { const uint8_t *p, *start, *end; uint32_t due; uint8_t run, over; } t[32];
    double pos, per_ms;                                 /* in ticks */
    uint32_t ms, total_ms;
    QProc *proc;
};
static QMidiSong *song_list;

static void hw_cmd(int hw, uint32_t cmd, const Voice *v, int freq, int vol, int pan)
{
    AICA_CMDSTR_CHANNEL(tmp, c, d);
    c->cmd = AICA_CMD_CHAN; c->timestamp = 0; c->size = AICA_CMDSTR_CHANNEL_SIZE; c->cmd_id = hw;
    d->cmd = cmd;
    if (v) {
        d->base = v->s->addr; d->type = AICA_SM_16BIT; d->length = v->s->end;
        d->loop = v->s->period != 0; d->loopstart = v->s->start; d->loopend = v->s->end;
    }
    d->freq = freq; d->vol = vol; d->pan = pan;
    snd_sh4_to_aica(tmp, c->size);
}
static void quiet(Voice *v) { if (v->on) { hw_cmd(v->hw, AICA_CH_CMD_STOP, NULL, 0, 0, 0); v->on = 0; } }
static void levels(const Voice *v, int *freq, int *vol, int *pan)
{
    float f = v->rate, a;
    int c = v->chan, m, mute, p;
    if (v->s->period) {
        float b = chan[c].bend * chan[c].range;
        if (chan[c].mod > 8) b += sn((clock_n * TICK % 180) / 180.f) * chan[c].mod * (.5f / 127);
        if (b != 0) f *= powf(2.f, b / 12);
    }
    m = qsnd_get_master(&mute);
    a = chan[c].vol * chan[c].expr * (1.f / (127 * 127));
    a = a * a * v->level * v->env * (mute ? 0 : m) * device_vol * (255.f / 25600);
    p = 128 + (chan[c].pan - 64) * 2;
    *freq = f; *vol = a > 255 ? 255 : (int)(a + .5f); *pan = p < 0 ? 0 : p > 255 ? 255 : p;
}
static void note_on(int c, int n, int vel)
{
    Voice *v = NULL;
    int i, f, vol, pan, d = 0;
    float g = vel / 127.f;
    if (c == 9 && (n < 35 || n > 81 || !kit[n - 35].speed)) return;
    for (i = 0; i < VOICES; i++) {
        Voice *q = &voice[i];
        if (q->on && c == 9 && q->chan == 9 && (n == 42 || n == 44) && q->s == &drum[D_OPEN]) quiet(q);
        if (q->on && q->chan == c && q->note == n && c != 9) { q->held = q->sust = 0; if (q->in.release > 60) q->in.release = 60; }
    }
    for (i = 0; i < VOICES && !v; i++) if (!voice[i].on) v = &voice[i];
    if (!v) {                                           /* the quietest one that is let go, else the oldest */
        float best = 1e9f;
        for (i = 0; i < VOICES; i++) {
            float s = voice[i].env * voice[i].level * (voice[i].held ? 4.f : 1.f) - voice[i].age * .0002f;
            if (s < best) { best = s; v = &voice[i]; }
        }
        quiet(v);
    }
    memset((char *)v + sizeof v->hw, 0, sizeof *v - sizeof v->hw);
    v->chan = c; v->note = n; v->held = 1; v->env = 1;
    if (c == 9) {
        v->s = &drum[kit[n - 35].d]; d = 1;
        v->rate = 22050 * kit[n - 35].speed / 100; v->level = g * g * kit[n - 35].gain * (1.f / 128);
    } else {
        int r = 0;
        v->in = group[chan[c].prog >> 3];
        for (i = 0; i < (int)(sizeof single / sizeof single[0]); i++) if (single[i].prog == chan[c].prog) v->in = single[i].i;
        n += v->in.shift;
        while (r < 2 && n > range[r].top) r++;
        v->s = &wave[v->in.wave][r];
        v->rate = 440.f * powf(2.f, (n - 69) / 12.f) * v->s->period;
        v->level = g * g * v->in.gain * (.62f / 128);
        if (v->in.attack) v->env = v->in.attack > TICK ? (float)TICK / v->in.attack : .5f;
        else if (v->in.half && n > 60) v->in.half = v->in.half * 60 / n * 60 / n;        /* high strings fall faster */
    }
    levels(v, &f, &vol, &pan);
    v->on = 1; v->last_freq = f; v->last_vol = vol; v->last_pan = pan;
    v->held = !d;
    hw_cmd(v->hw, AICA_CH_CMD_START, v, f, vol, pan);
}
static void step_voice(Voice *v)
{
    int f, vol, pan;
    uint32_t cmd = 0;
    v->age += TICK;
    if (!v->s->period) { if (v->age * (v->rate / 1000.f) > v->s->end + 100) { quiet(v); return; } }
    else if (!v->held && !v->sust) { v->env *= 1.f - (float)TICK * 2.3f / (v->in.release + TICK * 2.3f); if (v->env * v->level < .004f) { quiet(v); return; } }
    else if (v->in.attack > TICK && v->age <= v->in.attack) v->env = (float)v->age / v->in.attack;
    else if (v->in.half) {
        float hold = v->in.hold / 100.f;
        if (v->age <= v->in.attack + TICK && v->env < 1) v->env = 1;
        v->env = hold + (v->env - hold) * (1.f - .693f * TICK / v->in.half);
        if (v->env * v->level < .004f) { quiet(v); return; }
    } else v->env = 1;
    levels(v, &f, &vol, &pan);
    if (f != v->last_freq) cmd |= AICA_CH_UPDATE_SET_FREQ;
    if (vol != v->last_vol) cmd |= AICA_CH_UPDATE_SET_VOL;
    if (pan != v->last_pan) cmd |= AICA_CH_UPDATE_SET_PAN;
    if (cmd) hw_cmd(v->hw, AICA_CH_CMD_UPDATE | cmd, NULL, f, vol, pan);
    v->last_freq = f; v->last_vol = vol; v->last_pan = pan;
}
static void controllers(int c) { chan[c].expr = 127; chan[c].pedal = 0; chan[c].bend = 0; chan[c].range = 2; chan[c].mod = 0; chan[c].rpn_l = chan[c].rpn_h = 127; }
static void reset(void)
{
    int i;
    for (i = 0; i < VOICES; i++) quiet(&voice[i]);
    for (i = 0; i < 16; i++) { controllers(i); chan[i].prog = 0; chan[i].vol = 100; chan[i].pan = 64; }
}
static void message(uint32_t m)
{
    int c = m & 15, a = m >> 8 & 127, b = m >> 16 & 127, i;
    switch (m >> 4 & 15) {
    case 9: if (b) { note_on(c, a, b); break; }         /* fall through: speed 0 lets go */
    case 8: for (i = 0; i < VOICES; i++) if (voice[i].on && voice[i].chan == c && voice[i].note == a && voice[i].held) { voice[i].held = 0; voice[i].sust = chan[c].pedal; } break;
    case 0xB:
        if (a == 1) chan[c].mod = b;
        else if (a == 7) chan[c].vol = b;
        else if (a == 10) chan[c].pan = b;
        else if (a == 11) chan[c].expr = b;
        else if (a == 64) { chan[c].pedal = b >= 64; if (b < 64) for (i = 0; i < VOICES; i++) if (voice[i].chan == c) voice[i].sust = 0; }
        else if (a == 100) chan[c].rpn_l = b;
        else if (a == 101) chan[c].rpn_h = b;
        else if (a == 98 || a == 99) chan[c].rpn_l = chan[c].rpn_h = 127;
        else if (a == 6 && !chan[c].rpn_l && !chan[c].rpn_h) chan[c].range = b;
        else if (a == 120) { for (i = 0; i < VOICES; i++) if (voice[i].chan == c) quiet(&voice[i]); }
        else if (a == 121) controllers(c);
        else if (a == 123) { for (i = 0; i < VOICES; i++) if (voice[i].chan == c) { voice[i].held = 0; voice[i].sust = chan[c].pedal; } }
        break;
    case 0xC: chan[c].prog = a; break;
    case 0xE: chan[c].bend = ((b << 7 | a) - 8192) * (1.f / 8192); break;
    }
}

/* ------------------------------------------------------------------ Standard MIDI Files */
static uint32_t vlq(const uint8_t **p, const uint8_t *e) { uint32_t v = 0; int i; for (i = 0; i < 4 && *p < e; i++) { uint8_t b = *(*p)++; v = v << 7 | (b & 127); if (!(b & 128)) break; } return v; }
static void song_rewind(QMidiSong *s)
{
    int i;
    s->pos = 0; s->ms = 0;
    s->per_ms = s->division & 0x8000 ? (256 - (s->division >> 8)) * (s->division & 255) / 1000. : s->division / 500.;
    for (i = 0; i < s->ntrk; i++) { s->t[i].p = s->t[i].start; s->t[i].run = 0; s->t[i].over = s->t[i].p >= s->t[i].end; if (!s->t[i].over) s->t[i].due = vlq(&s->t[i].p, s->t[i].end); }
}
/* plays the next event; 0 when none is due until the tick `until` */
static int song_event(QMidiSong *s, double until, int silent)
{
    int i, k = -1;
    uint8_t st;
    const uint8_t *p, *e;
    uint32_t n;
    for (i = 0; i < s->ntrk; i++) if (!s->t[i].over && (k < 0 || s->t[i].due < s->t[k].due)) k = i;
    if (k < 0 || s->t[k].due > until) return 0;
    p = s->t[k].p; e = s->t[k].end;
    if (p >= e) { s->t[k].over = 1; return 1; }
    if (silent && s->t[k].due > s->pos) { s->total_ms += (uint32_t)((s->t[k].due - s->pos) / s->per_ms * 16); s->pos = s->t[k].due; }    /* 1/16 ms while measuring */
    st = *p & 128 ? *p++ : s->t[k].run;
    if (st == 0xFF && p < e) {
        uint8_t type = *p++;
        n = vlq(&p, e);
        if (n > (uint32_t)(e - p)) n = e - p;
        if (type == 0x2F) s->t[k].over = 1;
        if (type == 0x51 && n >= 3 && !(s->division & 0x8000)) { uint32_t us = p[0] << 16 | p[1] << 8 | p[2]; if (us) s->per_ms = s->division * 1000. / us; }
        p += n;
    } else if (st == 0xF0 || st == 0xF7) { n = vlq(&p, e); p += n > (uint32_t)(e - p) ? (uint32_t)(e - p) : n; }
    else if (st < 0x80) { s->t[k].over = 1; return 1; }
    else {
        int two = (st & 0xF0) != 0xC0 && (st & 0xF0) != 0xD0;
        if (p + 1 + two > e) { s->t[k].over = 1; return 1; }
        s->t[k].run = st;
        if (!silent) message(st | p[0] << 8 | (two ? p[1] : 0) << 16);
        p += 1 + two;
    }
    s->t[k].p = p;
    if (p >= e) s->t[k].over = 1; else s->t[k].due += vlq(&s->t[k].p, e);
    return 1;
}
static void song_tick(QMidiSong *s, int ms)
{
    int i, over = 1;
    s->ms += ms;
    s->pos += ms * s->per_ms;
    while (song_event(s, s->pos, 0)) ;
    for (i = 0; i < s->ntrk; i++) if (!s->t[i].over) over = 0;
    if (over) { if (s->loop) song_rewind(s); else s->playing = 0; }
}
static void *thread(void *a)
{
    uint64_t t0 = timer_ms_gettime64();
    (void)a;
    for (;;) {
        int i, busy = 0, n;
        uint64_t now;
        QMidiSong *s;
        mutex_lock(&lock);
        now = timer_ms_gettime64();
        n = now - t0;
        if (n >= TICK) {
            if (n > 100) n = 100;                       /* held up by something: do not play it all at once */
            t0 = now;
            for (s = song_list; s; s = s->next) if (s->playing) song_tick(s, n - n % TICK);
            for (; n >= TICK; n -= TICK) { clock_n++; for (i = 0; i < VOICES; i++) if (voice[i].on) step_voice(&voice[i]); }
            t0 -= n;
        }
        for (i = 0; i < VOICES; i++) busy |= voice[i].on;
        for (s = song_list; s; s = s->next) busy |= s->playing;
        mutex_unlock(&lock);
        if (busy) thd_sleep(TICK / 2); else { sem_wait(&wake); t0 = timer_ms_gettime64(); }
    }
    return NULL;
}
static void *make(void *a)
{
    int i, k, ok = 1;
    for (i = 0; i < 1024; i++) sintab[i] = sinf(PI2 * i / 1024);
    for (i = 0; i < D_N && ok; i++) ok = make_drum(i);
    for (i = 0; i < W_N && ok; i++) for (k = 0; k < 3 && ok; k++) ok = make_wave(i, k);
    for (i = 0; i < VOICES && ok; i++) if ((voice[i].hw = snd_sfx_chn_alloc()) < 0) ok = 0;
    if (ok) reset(); else dbglog(DBG_ERROR, "midi: no room for the sounds\n");
    thd_set_prio(thd_current, 6);
    state = ok ? 1 : -1;
    return ok ? thread(a) : NULL;
}
/* The sounds are made right after the start, beside the desktop: a large program leaves no memory for it later. */
void midi_init(void)
{
    kthread_attr_t at = { .create_detached = true, .stack_size = 8192, .prio = 11, .label = "midi" };
    if (!thd_create_ex(&at, make, NULL)) state = -1;
}
static int ready(void) { while (!state) thd_sleep(20); return state > 0; }
int qmidi_open(void) { return ready(); }
void qmidi_short(uint32_t m) { if (!ready()) return; mutex_lock(&lock); user = proc_current(); message(m); mutex_unlock(&lock); sem_signal(&wake); }
void qmidi_reset(void) { if (state <= 0) return; mutex_lock(&lock); reset(); mutex_unlock(&lock); }
void qmidi_volume(int v) { device_vol = v < 0 ? 0 : v > 256 ? 256 : v; }

QMidiSong *qmidi_song_open(const char *path)
{
    char real[256];
    FILE *f = fopen(qrx_path(path, real, sizeof real), "rb");
    QMidiSong *s = NULL;
    uint8_t *d = NULL;
    long n = 0, at, l;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n > 22 && n < 2 << 20) d = malloc(n);
    if (d && fread(d, 1, n, f) == (size_t)n) s = calloc(1, sizeof *s);
    fclose(f);
    at = d && n > 32 && !memcmp(d, "RIFF", 4) ? 20 : 0;    /* .rmi */
    if (!s || memcmp(d + at, "MThd", 4) || !(s->division = d[at + 12] << 8 | d[at + 13]) || !ready()) { free(s); free(d); return NULL; }
    s->data = d; s->len = n;
    for (at += 8 + (d[at + 6] << 8 | d[at + 7]); at + 8 <= n && s->ntrk < 32; at += 8 + l) {
        l = (long)((uint32_t)d[at + 4] << 24 | d[at + 5] << 16 | d[at + 6] << 8 | d[at + 7]);
        if (l < 0 || l > n - at - 8) l = n - at - 8;
        if (memcmp(d + at, "MTrk", 4)) continue;
        s->t[s->ntrk].start = d + at + 8; s->t[s->ntrk].end = d + at + 8 + l; s->ntrk++;
    }
    song_rewind(s);
    while (song_event(s, 1e18, 1)) ;
    s->total_ms /= 16;
    song_rewind(s);
    s->proc = proc_current();
    mutex_lock(&lock); s->next = song_list; song_list = s; mutex_unlock(&lock);
    return s;
}
void qmidi_song_play(QMidiSong *s, int on, int loop)
{
    int i;
    mutex_lock(&lock);
    if (on) { for (i = 0; i < s->ntrk && s->t[i].over; i++) ; if (i == s->ntrk) song_rewind(s); }
    else if (s->playing) for (i = 0; i < 16; i++) message(0xB0 | i | 120 << 8);
    s->playing = on; s->loop = loop;
    mutex_unlock(&lock);
    sem_signal(&wake);
}
/* only forwards and back to the start; the notes on the way are not played, but what sets up the channels is */
void qmidi_song_seek(QMidiSong *s, uint32_t ms)
{
    int was;
    mutex_lock(&lock);
    was = s->playing; s->playing = 0;
    reset();
    song_rewind(s);
    while (s->ms + TICK <= ms) {
        int v = device_vol, i;
        device_vol = 0; song_tick(s, TICK); device_vol = v;
        for (i = 0; i < VOICES; i++) quiet(&voice[i]);
        for (i = 0; i < s->ntrk && s->t[i].over; i++) ;
        if (i == s->ntrk) break;
    }
    s->playing = was;
    mutex_unlock(&lock);
}
/* for "play" and the desktop: one song at a time, a second call with NULL stops it */
int midi_play_file(const char *path)
{
    static QMidiSong *cur;
    qmidi_song_close(cur);
    cur = path ? qmidi_song_open(path) : NULL;
    if (!cur) return 0;
    mutex_lock(&lock); cur->proc = NULL; reset(); mutex_unlock(&lock);
    qmidi_song_play(cur, 1, 0);
    return 1;
}
int qmidi_song_state(QMidiSong *s, uint32_t *ms, uint32_t *total) { if (ms) *ms = s->ms; if (total) *total = s->total_ms; return s->playing; }
void qmidi_song_close(QMidiSong *s)
{
    QMidiSong **p;
    int i;
    if (!s) return;
    mutex_lock(&lock);
    for (p = &song_list; *p; p = &(*p)->next) if (*p == s) { *p = s->next; break; }
    if (s->playing) for (i = 0; i < 16; i++) message(0xB0 | i | 120 << 8);
    mutex_unlock(&lock);
    free(s->data); free(s);
}
void midi_proc_gone(QProc *p)
{
    QMidiSong *s, *n;
    if (state <= 0 || !p) return;
    for (s = song_list; s; s = n) { n = s->next; if (s->proc == p) qmidi_song_close(s); }
    if (user == p) { qmidi_reset(); device_vol = 256; user = NULL; }
}
