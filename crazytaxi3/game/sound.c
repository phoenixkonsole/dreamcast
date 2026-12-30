/* Sounds in the memory of the sound chip, music from the disc. (c) 2026 Pascal Papara, GPL v3 */
#include <dc/sound/aica_comm.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/sound.h>
#include <dc/sound/stream.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#define PIECE 16384
typedef struct { uint32_t place, samples; uint16_t rate, bits; } SoundRec;
static sfxhnd_t sound[S_MOTOR + 1]; static uint32_t rate[S_MOTOR + 1]; static float long_[S_MOTOR + 1];
static snd_stream_hnd_t stream = SND_STREAM_INVALID; static file_t song = FILEHND_INVALID; static uint32_t song_rate, song_bytes, song_at; static volatile int playing = -1; static int ready;
/* a thread reads ahead: the disc is slow, and pictures must not wait for it */
#define AHEAD (8 * PIECE)
static uint8_t ahead_[AHEAD] __attribute__((aligned(32))); static volatile uint32_t in_, out_; static volatile int reads;
static uint8_t piece_[PIECE * 2] __attribute__((aligned(32)));
static int voice[4], voices; static uint64_t quiet;                                    /* what is to be said, and until when somebody speaks */
static int motor[2] = { -1, -1 };

static void fill(void) {
    uint32_t part = PIECE;
    if (part > song_bytes - song_at) part = song_bytes - song_at;
    if (part > AHEAD - in_ % AHEAD) part = AHEAD - in_ % AHEAD;
    ssize_t n = part ? fs_read(song, ahead_ + in_ % AHEAD, part) : 0;
    if (n > 0) { in_ += n; song_at += n; }
    if (song_at >= song_bytes || n <= 0) { fs_seek(song, 16, SEEK_SET); song_at = 0; }    /* once more */
}

static void *reader(void *p) {
    (void)p;
    for (;;) {
        if (playing >= 0 && in_ - out_ <= AHEAD - PIECE) { reads = 1; if (playing >= 0) fill(); reads = 0; } else thd_sleep(20);
    }
    return NULL;
}

static void *more(snd_stream_hnd_t h, int wanted, int *got) {
    (void)h;
    if (wanted > (int)sizeof piece_) wanted = sizeof piece_;
    for (int n = 0; n < wanted;) {
        uint32_t part = wanted - n, have = in_ - out_;
        if (!have) { memset(piece_ + n, 0x80, wanted - n); break; }                      /* the thread is late: silence */
        if (part > have) part = have;
        if (part > AHEAD - out_ % AHEAD) part = AHEAD - out_ % AHEAD;
        memcpy(piece_ + n, ahead_ + out_ % AHEAD, part);
        n += part; out_ += part;
    }
    *got = wanted;
    return piece_;
}

void sound_init(void) {
    snd_stream_init();
    uint32_t size, *h = load("SOUNDS.CTA", &size);
    if (memcmp(h, "CTA1", 4) || h[1] < S_MOTOR + 1 || 16 + h[1] * sizeof(SoundRec) + h[2] != size) stop("not sounds:", "SOUNDS.CTA");
    const SoundRec *r = (const SoundRec *)(h + 4);
    const uint8_t *data = (const uint8_t *)(r + h[1]);
    for (int i = 0; i <= S_MOTOR; i++) {
        uint32_t bytes = r[i].samples * r[i].bits / 8;
        void *copy = memalign(32, (bytes + 63) & ~31);
        if (!copy) stop("not enough memory for", "sounds");
        memcpy(copy, data + r[i].place, bytes);
        sound[i] = snd_sfx_load_raw_buf(copy, bytes, r[i].rate, r[i].bits, 1);
        free(copy);
        if (sound[i] == SFXHND_INVALID) stop("no room for", "sounds");
        rate[i] = r[i].rate; long_[i] = r[i].samples / (float)r[i].rate;
    }
    free(h);
    stream = snd_stream_alloc(more, PIECE);
    ready = 1;
    thd_create(1, reader, NULL);
    printf("CT3 sounds: %lu KB\n", (unsigned long)size >> 10);
}

void sound_poll(void) {
    if (!ready) return;
    if (playing >= 0) snd_stream_poll(stream);
    uint64_t t = timer_ms_gettime64();
    if (voices && t > quiet) {
        int n = voice[0]; memmove(voice, voice + 1, --voices * sizeof *voice);
        snd_sfx_play(sound[n], 255, 128);
        quiet = t + (uint64_t)(long_[n] * 1000) + 150;
    }
}

void sound_play(int n, int volume, int pan) { if (ready) snd_sfx_play(sound[n], volume, pan); }

void sound_at(int n, const float *at, int volume) {
    float d = eye_to(at), x = at[0] - pos[0], z = at[2] - pos[2], side = (z * sinf(yaw) - x * cosf(yaw)) / fmaxf(40, hypotf(x, z));
    volume = volume * fminf(1, 220 / fmaxf(d, 1));
    if (volume > 6) sound_play(n, volume, 128 + side * 100);
}

void sound_say(int n) {
    if (voices == 4) return;
    for (int i = 0; i < voices; i++) if (voice[i] == n) return;
    voice[voices++] = n;
}

static void change(int ch, uint32_t freq, int volume) {
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
    memset(tmp, 0, sizeof tmp);
    cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = ch;
    chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL;
    chan->freq = freq; chan->vol = volume;
    snd_sh4_to_aica(tmp, cmd->size);
}

void sound_engine(int on, float gas, float v) {
    if (!ready) return;
    if (!on) { for (int i = 0; i < 2; i++) if (motor[i] >= 0) { snd_sfx_stop(motor[i]); snd_sfx_chn_free(motor[i]); motor[i] = -1; } return; }
    v = fabsf(v);
    static const float gear[] = { 0, 90, 190, 320, 480, 1e9f };
    int g = 0; while (v > gear[g + 1]) g++;
    float turns = g > 3 ? .55f + (v - 480) * .001f : .35f + .65f * (v - gear[g]) / (gear[g + 1] - gear[g]) * (g ? .7f : 1) + (g ? .15f : 0);     /* 0 to 1 */
    if (v < 5) turns = gas * .5f;
    for (int i = 0; i < 2; i++) {
        int n = S_IDLE + i, volume = i ? 40 + 60 * gas : fmaxf(20, 90 - 90 * turns);
        uint32_t f = rate[n] * (i ? .6f + turns * .9f : .9f + turns);
        if (i && v < 5 && gas < .1f) volume = 0;
        if (motor[i] < 0) {
            motor[i] = snd_sfx_chn_alloc();
            if (motor[i] < 0) continue;
            sfx_play_data_t d = { .chn = motor[i], .idx = sound[n], .vol = volume, .pan = 128, .loop = 1, .freq = f };
            snd_sfx_play_ex(&d);
        } else change(motor[i], f, volume);
    }
}

void sound_music(int n) {
    if (!ready || n == playing) return;
    int was = playing; playing = -1;
    while (reads) thd_sleep(5);
    if (was >= 0) { snd_stream_stop(stream); fs_close(song); song = FILEHND_INVALID; }
    if (n < 0) return;
    char name[24]; uint32_t head[4];
    snprintf(name, sizeof name, "/cd/MUSIC%d.CTA", n);
    song = fs_open(name, O_RDONLY);
    if (song == FILEHND_INVALID) return;                /* a disc without music */
    if (fs_read(song, head, 16) != 16 || memcmp(head, "CTA1", 4)) { fs_close(song); song = FILEHND_INVALID; return; }
    song_rate = head[1]; song_bytes = head[2]; song_at = in_ = out_ = 0;
    for (int i = 0; i < 4; i++) fill();
    playing = n;
    snd_stream_start_adpcm(stream, song_rate, 0);
    snd_stream_volume(stream, 150);
}
