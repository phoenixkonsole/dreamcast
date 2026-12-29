// Sound effects on the channels of the sound chip. GNU GPL v2.
#ifdef _arch_dreamcast
#include <kos.h>
#undef LIST_HEAD
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/aica_comm.h>
#include <dc/spu.h>
#endif
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include "sam_music.h"
#include "sam_sound.h"

void Sam_UnpackSound(const unsigned char *from, short *to, int samples, int &history, int &step) {
    static const int next[8] = {230, 230, 230, 230, 307, 409, 512, 614};
    for (int i = 0; i < samples; ++i) {
        const int n = from[i / 2] >> (i & 1) * 4;
        int diff = (1 + 2 * (n & 7)) * step >> 3;
        if (diff > 32767) diff = 32767;
        history += n & 8 ? -diff : diff;
        history = history < -32768 ? -32768 : history > 32767 ? 32767 : history;
        step = step * next[n & 7] >> 8;
        step = step < 127 ? 127 : step > 24576 ? 24576 : step;
        to[i] = history;
    }
}

#ifdef _arch_dreamcast

static const int CHANNELS = 40;  // of 64; the music takes two
static const int MAX_WANTED = 128;

struct Voice {
    unsigned serial, at;
    int samples, from, rate, volume, pan;
    bool loop;
};
static Voice wanted[MAX_WANTED];
static int wantedCount = 0;
static struct Channel {
    int number;
    Voice v;  // serial 0: silent
} channels[CHANNELS];

static bool Start(void) {
    static int state = 0;
    if (!state) {
        state = snd_init() < 0 ? -1 : 1;
        Sam_MusicStart();
        for (int i = 0; i < CHANNELS; ++i) channels[i].number = snd_sfx_chn_alloc();
    }
    return state > 0;
}

unsigned Sam_SoundAlloc(int bytes) {
    return Start() ? snd_mem_malloc(bytes) : 0;
}

void Sam_SoundUpload(unsigned at, const void *data, int bytes) {
    spu_memload_sq(at, const_cast<void *>(data), bytes);
}

static void Command(int channel, uint32_t what, const Voice &v) {
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
    memset(tmp, 0, sizeof(tmp));
    cmd->cmd = AICA_CMD_CHAN;
    cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
    cmd->cmd_id = channel;
    chan->cmd = what;
    chan->base = v.at + v.from / 2;
    chan->type = AICA_SM_ADPCM;
    chan->length = v.samples - v.from;
    chan->loop = v.loop;
    chan->loopend = v.samples - v.from;
    chan->freq = v.rate;
    chan->vol = v.volume;
    chan->pan = v.pan;
    snd_sh4_to_aica(tmp, cmd->size);
}

static void Stop(Channel &c) {
    if (!c.v.serial) return;
    Command(c.number, AICA_CH_CMD_STOP, c.v);
    c.v.serial = 0;
}

void Sam_SoundFree(unsigned at) {
    if (!at) return;
    for (int i = 0; i < CHANNELS; ++i) if (channels[i].v.at == at) Stop(channels[i]);
    snd_mem_free(at);
}

void Sam_VoicesBegin(void) { wantedCount = 0; }

// The chip makes one side quieter in steps of 3 dB, from the middle 8 numbers of KallistiOS each.
static int Pan(float left, float right) {
    const float loud = left > right ? left : right, quiet = left > right ? right : left;
    int n = quiet < loud * 0.007f ? 15 : static_cast<int>(20 / 3.0f * log10f(loud / quiet) + 0.5f);
    if (n > 15) n = 15;
    return left > right ? 0x7f - n * 8 : 0x80 + n * 8;
}

void Sam_Voice(unsigned serial, unsigned at, int samples, int from, bool loop, float rate, float left, float right) {
    const float loud = left > right ? left : right;
    if (!at || loud < 0.004f || wantedCount == MAX_WANTED) return;
    Voice &v = wanted[wantedCount++];
    v.serial = serial;
    v.at = at;
    v.samples = samples;
    // after a pause or too many louder ones it goes on where it was
    v.from = loop || from < 0 || from >= samples ? 0 : from & ~3;
    v.loop = loop;
    v.rate = static_cast<int>(rate);
    v.volume = Sam_ChipVolume(loud);
    v.pan = Pan(left, right);
}

static int Louder(const void *a, const void *b) {
    return static_cast<const Voice *>(b)->volume - static_cast<const Voice *>(a)->volume;
}

void Sam_VoicesEnd(void) {
    if (!Start()) return;
    if (wantedCount > CHANNELS) {
        qsort(wanted, wantedCount, sizeof(Voice), Louder);
        wantedCount = CHANNELS;
    }
    bool playing[MAX_WANTED] = {false};
    for (int i = 0; i < CHANNELS; ++i) {
        Channel &c = channels[i];
        if (!c.v.serial) continue;
        int k = 0;
        while (k < wantedCount && wanted[k].serial != c.v.serial) ++k;
        if (k == wantedCount) { Stop(c); continue; }
        playing[k] = true;
        uint32_t change = 0;
        if (abs(wanted[k].rate - c.v.rate) * 128 > c.v.rate) change |= AICA_CH_UPDATE_SET_FREQ;
        if (wanted[k].volume != c.v.volume) change |= AICA_CH_UPDATE_SET_VOL;
        if (wanted[k].pan != c.v.pan) change |= AICA_CH_UPDATE_SET_PAN;
        if (!change) continue;
        if (!(change & AICA_CH_UPDATE_SET_FREQ)) wanted[k].rate = c.v.rate;
        wanted[k].from = c.v.from;
        c.v = wanted[k];
        Command(c.number, AICA_CH_CMD_UPDATE | change, c.v);
    }
    for (int k = 0, i = 0; k < wantedCount; ++k) {
        if (playing[k]) continue;
        while (i < CHANNELS && (channels[i].v.serial || channels[i].number < 0)) ++i;
        if (i == CHANNELS) break;
        channels[i].v = wanted[k];
        Command(channels[i].number, AICA_CH_CMD_START, wanted[k]);
    }
}
#endif
