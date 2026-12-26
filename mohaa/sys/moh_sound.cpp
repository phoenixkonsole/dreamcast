// GPL 2 or later, like the engine.
#include <dc/sound/aica_comm.h>
#include <dc/sound/sound.h>
#include <dc/spu.h>
#include <kos.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "moh_disc.h"
#include "moh_sound.h"

extern "C" void SV_SoundCallback(int entity, int channel, const char *name);

namespace {
constexpr int kVoices = 40, kReports = 16;
struct Sound { uint32_t hash, offset, samples, rate; } *sounds;
struct Voice { const Sound *sound; SoundPlace place; uint32_t end; bool loop, wanted; int volume, pan; } voices[kVoices];
struct Report { uint32_t end; int entity, channel; char name[64]; bool used; } reports[kReports];
int count;
uint32_t memory;
struct Listener { Vec at; float right[2]; } listeners[4];
int listening = 1;

const Sound *find(const char *file) {
    uint32_t hash = nameHash(file);
    int low = 0, high = count;
    while (low < high) {
        int middle = (low + high) / 2;
        if (sounds[middle].hash < hash) low = middle + 1; else high = middle;
    }
    return low < count && sounds[low].hash == hash ? &sounds[low] : nullptr;
}

uint32_t now() { return uint32_t(timer_ms_gettime64()); }

void command(int voice, uint32_t what) {
    AICA_CMDSTR_CHANNEL(raw, cmd, chan);
    const Voice &v = voices[voice];
    cmd->cmd = AICA_CMD_CHAN;
    cmd->timestamp = 0;
    cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
    cmd->cmd_id = voice;
    chan->cmd = what;
    if (v.sound) {
        chan->base = memory + v.sound->offset;
        chan->type = AICA_SM_ADPCM;
        chan->length = chan->loopend = v.sound->samples;
        chan->loop = v.loop;
        chan->loopstart = 0;
        chan->freq = uint32_t(v.sound->rate * (v.place.pitch > 0.1f ? v.place.pitch : 1));
        chan->vol = v.volume;
        chan->pan = v.pan;
    }
    snd_sh4_to_aica(raw, cmd->size);
}

void stop(int voice) {
    if (!voices[voice].sound) return;
    command(voice, AICA_CH_CMD_STOP);
    voices[voice].sound = nullptr;
}

float everything = 1;
void mix(const SoundPlace &p, int &volume, int &pan) {
    // with several players the one who is closest hears it
    const Listener *who = listeners;
    Vec d = p.at - who->at;
    for (int i = 1; i < listening; ++i) { Vec o = p.at - listeners[i].at; if (dot(o, o) < dot(d, d)) { d = o; who = &listeners[i]; } }
    float distance = sqrtf(dot(d, d)), nearest = p.nearest > 1 ? p.nearest : 1, farthest = p.farthest > nearest ? p.farthest : 8000;
    float gain = distance <= nearest ? 1 : distance >= farthest ? 0 : nearest / distance;
    if (distance > farthest * 0.75f && gain > 0) gain *= (farthest - distance) / (farthest * 0.25f);
    if (nearest >= 9999) { gain = 1; distance = 0; }                    // everywhere in the level
    volume = int(255 * gain * p.volume * everything);
    if (volume > 255) volume = 255;
    // left and right only mean something when all look at one picture
    pan = distance > 8 && listening == 1 ? 128 + int(110 * (d.x * who->right[0] + d.y * who->right[1]) / distance) : 128;
}

void begin(const Sound *s, const SoundPlace &place, bool loop) {
    int volume, pan, best = -1, quietest = 1000;
    mix(place, volume, pan);
    uint32_t time = now();
    for (int i = 0; i < kVoices; ++i) {
        Voice &v = voices[i];
        if (!loop && v.sound && !v.loop && place.channel && v.place.entity == place.entity && v.place.channel == place.channel) stop(i);
        if (!v.sound) { if (quietest >= 0) { best = i; quietest = -1; } }
        else if (v.volume < quietest) { best = i; quietest = v.volume; }
    }
    if (volume < 2 || best < 0 || quietest > volume) return;
    stop(best);
    float pitch = place.pitch > 0.1f ? place.pitch : 1;
    voices[best] = {s, place, time + uint32_t(s->samples * 1000.f / (s->rate * pitch)) + 20, loop, true, volume, pan};
    command(best, AICA_CH_CMD_START);
}
}

void soundVolume(float volume) { everything = volume; }

bool soundInit(const char *path) {
    struct { char mark[4]; uint32_t count, bytes, pad; } head;
    if (snd_init() < 0) return false;
    Disc f;
    if (!discOpen(f, path)) return false;
    constexpr uint32_t kPiece = 32768;
    char *piece = static_cast<char *>(aligned_alloc(32, kPiece));
    bool good = piece && discRead(f, &head, sizeof(head)) == sizeof(head) && !memcmp(head.mark, "MOHS", 4);
    if (good) {
        sounds = static_cast<Sound *>(malloc(head.count * sizeof(Sound)));
        memory = snd_mem_malloc(head.bytes);
        good = sounds && memory && discRead(f, sounds, head.count * sizeof(Sound)) == head.count * sizeof(Sound);
        for (uint32_t done = 0; good && done < head.bytes; done += kPiece) {
            uint32_t part = head.bytes - done < kPiece ? head.bytes - done : kPiece;
            good = discRead(f, piece, part) == part;
            spu_memload_sq(memory + done, piece, part);
        }
        if (good) count = head.count;
    }
    free(piece);
    printf("[moh] %d sounds, %lu bytes\n", count, (unsigned long)(good ? head.bytes : 0));
    return good;
}

void soundStart(const char *file, const SoundPlace &place, bool report) {
    const Sound *s = find(file);
#ifdef MOH_SOUNDLOG
    if (!s) printf("[sound] missing: %s\n", file);
#endif
    if (s) begin(s, place, false);
    if (!report) return;
    for (Report &r : reports) if (!r.used) {
        r = {now() + (s ? uint32_t(s->samples * 1000.f / s->rate) : 1500), place.entity, place.channel, {}, true};
        strncpy(r.name, file, sizeof(r.name) - 1);
        return;
    }
    SV_SoundCallback(place.entity, place.channel, file);
}

void soundStop(int entity, int channel) {
    for (int i = 0; i < kVoices; ++i) {
        const Voice &v = voices[i];
        if (v.sound && !v.loop && v.place.entity == entity && v.place.channel == channel) stop(i);
    }
}

void soundLoop(const char *file, const SoundPlace &place) {
    const Sound *s = find(file);
    if (!s) return;
    for (Voice &v : voices) if (v.sound == s && v.loop && v.place.entity == place.entity) { v.place = place; v.wanted = true; return; }
    begin(s, place, true);
}

void soundTick(const Ears *ears, int number) {
    uint32_t time = now();
    listening = number;
    for (int i = 0; i < number; ++i) listeners[i] = {ears[i].at, {sinf(ears[i].yaw * float(M_PI) / 180), -cosf(ears[i].yaw * float(M_PI) / 180)}};
    for (int i = 0; i < kVoices; ++i) {
        Voice &v = voices[i];
        if (!v.sound) continue;
        int volume, pan;
        mix(v.place, volume, pan);
        if (v.loop ? !v.wanted || volume < 2 : int32_t(time - v.end) > 0) { stop(i); continue; }
        v.wanted = false;
        if (volume == v.volume && abs(pan - v.pan) < 4) continue;
        v.volume = volume;
        v.pan = pan;
        command(i, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN);
    }
    for (Report &r : reports) if (r.used && int32_t(time - r.end) > 0) {
        r.used = false;
        SV_SoundCallback(r.entity, r.channel, r.name);
    }
}
