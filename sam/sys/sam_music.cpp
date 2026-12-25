// Music, read from the disc while it plays. GNU GPL v2.
#ifdef _arch_dreamcast
#include <kos.h>
#undef LIST_HEAD
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/aica_comm.h>
#include <dc/spu.h>
#endif
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sam_music.h"
#include "sam_sound.h"

static const int SIDE = 2048, BLOCK = 2 * SIDE;

struct Header {
    char id[4];
    int rate, blocks;
};

#ifndef _arch_dreamcast

struct SamMusic {
    FILE *file;
    long offset;
    Header head;
    int block, used;  // the next to read, samples taken from `pcm`
    int history[2], step[2];
    short pcm[SIDE * 2 * 2];
};

void Sam_MusicRewind(SamMusic *m) {
    m->block = 0;
    m->used = SIDE * 2;
    m->history[0] = m->history[1] = 0;
    m->step[0] = m->step[1] = 127;
}

SamMusic *Sam_MusicOpen(const char *file, long offset) {
    FILE *f = fopen(file, "rb");
    if (!f) return NULL;
    Header h;
    if (fseek(f, offset, SEEK_SET) || fread(&h, sizeof(h), 1, f) != 1 || memcmp(h.id, "SADS", 4)) {
        fclose(f);
        return NULL;
    }
    SamMusic *m = new SamMusic;
    m->file = f;
    m->offset = offset;
    m->head = h;
    Sam_MusicRewind(m);
    return m;
}

void Sam_MusicClose(SamMusic *m) {
    if (!m) return;
    fclose(m->file);
    delete m;
}

int Sam_MusicDecode(SamMusic *m, void *to, int bytes) {
    int done = 0;
    while (done < bytes) {
        if (m->used == SIDE * 2) {
            unsigned char raw[BLOCK];
            if (m->block >= m->head.blocks) break;
            fseek(m->file, m->offset + SIDE + long(m->block) * BLOCK, SEEK_SET);
            if (fread(raw, BLOCK, 1, m->file) != 1) break;
            for (int side = 0; side < 2; ++side) {
                short one[SIDE * 2];
                Sam_UnpackSound(raw + side * SIDE, one, SIDE * 2, m->history[side], m->step[side]);
                for (int i = 0; i < SIDE * 2; ++i) m->pcm[i * 2 + side] = one[i];
            }
            ++m->block;
            m->used = 0;
        }
        int now = (SIDE * 2 - m->used) * 4;
        if (now > bytes - done) now = bytes - done;
        memcpy(static_cast<char *>(to) + done, m->pcm + m->used * 2, now);
        m->used += now / 4;
        done += now;
    }
    return done;
}

#else

// One ring for each side in the memory of the sound chip, filled half by half:
// 28 KB a side are nearly two seconds, so the disc has most of a second for each.
static const int RING = 32768 - 4096, HALF = RING / 2, HALF_BLOCKS = HALF / SIDE;
static const int SLOTS = 2;  // a piece fades out while the next one fades in

struct SamMusic {
    SamMusic *next;
    char path[64];
    long offset;
    Header head;
    file_t file;
    int slot;            // -1: not playing
    int block, half;     // the next to read and where to
    int first[2];        // the block each half starts with
    int silent;          // halves filled after the end
    int volume, pan;     // as the channels have them
    // set by the game
    volatile float left, right;
    volatile bool loop, done, close;
};

static SamMusic *list = NULL;
static mutex_t lock = MUTEX_INITIALIZER;
static semaphore_t wake = SEM_INITIALIZER(0);
static struct Slot {
    SamMusic *music;
    int channel[2];
    unsigned at;
} slots[SLOTS];
static unsigned char block[HALF_BLOCKS * BLOCK] __attribute__((aligned(32)));

static void Send(int id, uint32_t what, int freq, unsigned at, int volume, int pan) {
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
    memset(tmp, 0, sizeof(tmp));
    cmd->cmd = AICA_CMD_CHAN;
    cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
    cmd->cmd_id = id;
    chan->cmd = what;
    chan->base = at;
    chan->type = AICA_SM_ADPCM_LS;
    chan->length = chan->loopend = RING * 2;
    chan->loop = 1;
    chan->freq = freq;
    chan->vol = volume;
    chan->pan = pan;
    snd_sh4_to_aica(tmp, cmd->size);
}

static void Volume(SamMusic &m, bool send) {
    const float left = m.left, right = m.right, loud = left > right ? left : right;
    const int volume = loud >= 1 ? 255 : static_cast<int>(loud * 255);
    if (volume == m.volume) return;
    m.volume = volume;
    if (!send) return;
    const Slot &s = slots[m.slot];
    for (int i = 0; i < 2; ++i) Send(s.channel[i], AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL, 0, 0, volume, 0);
}

static void Fill(SamMusic &m) {
    int got = 0;
    m.first[m.half] = m.block;
    while (got < HALF_BLOCKS) {
        if (m.block >= m.head.blocks) {
            if (!m.loop) break;
            m.block = 0;
        }
        int n = m.head.blocks - m.block;
        if (n > HALF_BLOCKS - got) n = HALF_BLOCKS - got;
        fs_seek(m.file, m.offset + SIDE + m.block * BLOCK, SEEK_SET);
        if (fs_read(m.file, block + got * BLOCK, n * BLOCK) != n * BLOCK) memset(block + got * BLOCK, 0x80, n * BLOCK);
        m.block += n;
        got += n;
    }
    if (got < HALF_BLOCKS) memset(block + got * BLOCK, 0x80, (HALF_BLOCKS - got) * BLOCK);
    if (!got) ++m.silent;
    const Slot &s = slots[m.slot];
    for (int i = 0; i < HALF_BLOCKS; ++i) {
        for (int side = 0; side < 2; ++side) {
            spu_memload_sq(s.at + side * RING + m.half * HALF + i * SIDE, block + i * BLOCK + side * SIDE, SIDE);
        }
    }
    m.half ^= 1;
}

// where the driver on the sound chip keeps its channels (aica_cmd_iface.h of KallistiOS)
static const unsigned CHANNELS_AT = 0x020000;

static int Position(const Slot &s) {  // in bytes
    return (g2_read_32(SPU_RAM_UNCACHED_BASE + CHANNELS_AT + s.channel[0] * sizeof(aica_channel_t) + offsetof(aica_channel_t, pos)) & 0xffff) / 2;
}

static void Play(SamMusic &m) {
    int n = 0;
    while (n < SLOTS && (slots[n].music || !slots[n].at)) ++n;
    if (n == SLOTS) return;
    if (m.file < 0) m.file = fs_open(m.path, O_RDONLY);
    if (m.file < 0) {
        m.done = true;
        return;
    }
    Slot &s = slots[n];
    s.music = &m;
    m.slot = n;
    m.half = m.silent = 0;
    Fill(m);
    Fill(m);
    m.volume = -1;
    Volume(m, false);
    snd_sh4_to_aica_stop();
    for (int i = 0; i < 2; ++i) {
        Send(s.channel[i], AICA_CH_CMD_START | AICA_CH_START_DELAY, m.head.rate, s.at + i * RING, m.volume, i ? 255 : 0);
    }
    // the number is a set of channels here, of the first 32
    Send(1u << s.channel[0] | 1u << s.channel[1], AICA_CH_CMD_START | AICA_CH_START_SYNC, m.head.rate, s.at, m.volume, 0);
    snd_sh4_to_aica_start();
}

static void Stop(SamMusic &m) {
    if (m.slot < 0) return;
    Slot &s = slots[m.slot];
    // goes on from here if it is heard again
    m.block = m.first[Position(s) / HALF & 1];
    for (int i = 0; i < 2; ++i) Send(s.channel[i], AICA_CH_CMD_STOP, 0, 0, 0, 0);
    s.music = NULL;
    m.slot = -1;
}

static void *Thread(void *) {
    for (;;) {
        sem_wait_timed(&wake, 50);
        mutex_lock(&lock);
        SamMusic *all = list;
        mutex_unlock(&lock);
        // only this thread takes something out, new ones come in front
        for (SamMusic *m = all; m;) {
            SamMusic *next = m->next;
            const bool heard = !m->done && !m->close && (m->left > 0.015f || m->right > 0.015f);
            if (m->slot >= 0 && !heard) Stop(*m);
            if (m->close) {
                mutex_lock(&lock);
                SamMusic **p = &list;
                while (*p != m) p = &(*p)->next;
                *p = next;
                mutex_unlock(&lock);
                if (m->file >= 0) fs_close(m->file);
                free(m);
            }
            m = next;
        }
        mutex_lock(&lock);
        all = list;
        mutex_unlock(&lock);
        for (SamMusic *m = all; m; m = m->next) {
            if (m->done || m->close) continue;
            if (m->slot < 0) {
                if (m->left > 0.015f || m->right > 0.015f) Play(*m);
                continue;
            }
            Volume(*m, true);
            if (Position(slots[m->slot]) / HALF == m->half) continue;  // still playing
            if (m->silent >= 2) {
                Stop(*m);
                m->done = true;
            } else {
                Fill(*m);
            }
        }
    }
    return NULL;
}

bool Sam_MusicStart(void) {
    static int state = 0;
    if (state) return state > 0;
    state = -1;
    if (snd_init() < 0) return false;
    for (int i = 0; i < SLOTS; ++i) {
        slots[i].channel[0] = snd_sfx_chn_alloc();
        slots[i].channel[1] = snd_sfx_chn_alloc();
        slots[i].at = snd_mem_malloc(RING * 2);
    }
    kthread_attr_t attr;
    memset(&attr, 0, sizeof(attr));
    attr.create_detached = true;
    attr.stack_size = 24 * 1024;  // opening a file alone takes some buffers of 4 KB
    attr.prio = PRIO_DEFAULT - 1;
    attr.label = "music";
    if (thd_create_ex(&attr, Thread, NULL)) state = 1;
    return state > 0;
}

SamMusic *Sam_MusicOpen(const char *file, long offset) {
    if (!Sam_MusicStart() || strlen(file) >= sizeof(SamMusic().path)) return NULL;
    extern bool Sam_ReadArchive(const char *name, long at, void *to, long size);
    Header h;
    if (!Sam_ReadArchive(file, offset, &h, sizeof(h)) || memcmp(h.id, "SADS", 4)) return NULL;
    SamMusic *m = static_cast<SamMusic *>(calloc(1, sizeof(SamMusic)));
    if (!m) return NULL;
    strcpy(m->path, file);
    m->offset = offset;
    m->head = h;
    m->file = FILEHND_INVALID;
    m->slot = -1;
    mutex_lock(&lock);
    m->next = list;
    list = m;
    mutex_unlock(&lock);
    return m;
}

void Sam_MusicClose(SamMusic *m) {
    if (!m) return;
    m->close = true;
    sem_signal(&wake);
}

void Sam_MusicSet(SamMusic *m, float left, float right, bool loop) {
    m->left = left;
    m->right = right;
    m->loop = loop;
}

bool Sam_MusicDone(const SamMusic *m) { return m->done; }

#endif

int Sam_MusicRate(const SamMusic *m) { return m->head.rate; }
