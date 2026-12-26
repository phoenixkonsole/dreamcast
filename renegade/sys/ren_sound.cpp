// (c) 2026 Pascal Papara. GPL v3 or later.
#include "ren_sound.h"
#include "ren_data.h"
#define Vec KosVec
#include <dc/sound/aica_comm.h>
#include <dc/sound/sound.h>
#include <dc/spu.h>
#include <kos.h>
#undef Vec
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr int kVoices = 32;
struct Sound { uint32_t offset, samples, rate, pad; } *sounds;
struct Voice { int sound, volume; uint32_t end; bool loop; } voices[kVoices];
int count, looped = -1, loopVoice = -1;
uint32_t memory;
Vec ear;
float right[2];

uint32_t now() { return uint32_t(timer_ms_gettime64()); }

void command(int voice, uint32_t what, int pan = 128) {
    AICA_CMDSTR_CHANNEL(raw, cmd, chan);
    const Voice &v = voices[voice];
    const Sound &s = sounds[v.sound];
    cmd->cmd = AICA_CMD_CHAN;
    cmd->timestamp = 0;
    cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
    cmd->cmd_id = voice;
    chan->cmd = what;
    chan->base = memory + s.offset;
    chan->type = AICA_SM_ADPCM;
    chan->length = chan->loopend = s.samples;
    chan->loop = v.loop;
    chan->loopstart = 0;
    chan->freq = s.rate;
    chan->vol = v.volume;
    chan->pan = pan;
    snd_sh4_to_aica(raw, cmd->size);
}

int begin(int number, int volume, int pan, bool loop) {
    if (number < 0 || number >= count || volume < 4) return -1;
    uint32_t time = now();
    int best = -1, quietest = volume + 1;
    for (int i = 0; i < kVoices; ++i) {
        Voice &v = voices[i];
        if (v.sound >= 0 && !v.loop && int32_t(time - v.end) > 0) v.sound = -1;
        if (v.sound < 0) { best = i; break; }
        if (!v.loop && v.volume < quietest) { best = i; quietest = v.volume; }
    }
    if (best < 0) return -1;
    if (voices[best].sound >= 0) command(best, AICA_CH_CMD_STOP);
    voices[best] = {number, volume, time + sounds[number].samples * 1000 / sounds[number].rate + 20, loop};
    command(best, AICA_CH_CMD_START, pan);
    return best;
}
}

bool soundInit(const char *folder) {
    for (Voice &v : voices) v.sound = -1;
    char path[96];
    snprintf(path, sizeof(path), "%s/sounds.dat", folder);
    struct { char mark[4]; uint32_t count, bytes, pad; } head;
    FILE *f = openLarge(path);
    if (!f || snd_init() < 0) { if (f) fclose(f); return false; }
    constexpr uint32_t kPiece = 32768;
    char *piece = static_cast<char *>(aligned_alloc(32, kPiece));
    bool good = piece && fread(&head, 1, sizeof(head), f) == sizeof(head) && !memcmp(head.mark, "RENS", 4) && head.count < 400;
    if (good) {
        sounds = static_cast<Sound *>(malloc(head.count * sizeof(Sound)));
        memory = snd_mem_malloc(head.bytes);
        good = sounds && memory && fread(sounds, sizeof(Sound), head.count, f) == head.count;
        for (uint32_t done = 0; good && done < head.bytes; done += kPiece) {
            uint32_t part = head.bytes - done < kPiece ? head.bytes - done : kPiece;
            good = fread(piece, 1, part, f) == part;
            spu_memload_sq(memory + done, piece, (part + 31) & ~31u);
        }
        if (good) count = head.count;
    }
    free(piece);
    fclose(f);
    printf("[ren] %d sounds, %lu bytes\n", count, (unsigned long)(good ? head.bytes : 0));
    return good;
}

void soundListener(Vec at, float yaw) { ear = at; right[0] = sinf(yaw); right[1] = -cosf(yaw); }

void soundPlay(int number, Vec at, float loud, float reach) {
    Vec d = at - ear;
    float far = length(d);
    if (far > reach) return;
    float gain = loud * 4 / larger(4, far) * smaller(1, (reach - far) / (reach * .4f));
    int pan = far > .5f ? 128 + int(110 * (d.x * right[0] + d.y * right[1]) / far) : 128;
    begin(number, int(clamp(gain, 0, 1) * 230), pan, false);
}
void soundHere(int number, float loud) { begin(number, int(loud * 230), 128, false); }

void soundLoop(int number, float loud) {
    if (number == looped) return;
    if (loopVoice >= 0) { command(loopVoice, AICA_CH_CMD_STOP); voices[loopVoice].sound = -1; }
    looped = number;
    loopVoice = number < 0 ? -1 : begin(number, int(loud * 230), 128, true);
}
