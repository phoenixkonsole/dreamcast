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
#include "moh_stream.h"

extern "C" void MOH_SaveWrite(const void *data, size_t size);
extern "C" void MOH_SaveRead(void *data, size_t size);
extern "C" void SV_SoundCallback(int entity, int channel, const char *name);

namespace {
constexpr int kVoices = 40, kAll = kVoices + kLines, kReports = 16;   // the last ones speak, from the disc
struct Sound { uint32_t hash, offset, samples, rate; } *sounds;
struct Voice { const Sound *sound; SoundPlace place; uint32_t end; bool loop, wanted; int volume, pan; } voices[kAll];
Sound said[kLines];
struct Music { const Stream *stream, *next; float gain, volume; int volumeSet; bool playing; } music[2];   // the music, the surroundings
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
        int line = voice - kVoices;
        chan->base = line < 0 ? memory + v.sound->offset : streamMemory(line, 0);
        chan->type = line < 0 ? AICA_SM_ADPCM : AICA_SM_ADPCM_LS;
        chan->length = chan->loopend = line < 0 ? v.sound->samples : streamSamples(line);
        chan->loop = v.loop || line >= 0;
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
    if (voice >= kVoices) streamPlay(voice - kVoices, nullptr, 0);
}

float everything = 1;
constexpr float kEffects = 0.6f;           // a fight is many sounds at once: louder than this, the chip cuts them off
void mix(const SoundPlace &p, int &volume, int &pan, float loudest = kEffects) {
    // with several players the one who is closest hears it
    const Listener *who = listeners;
    Vec d = p.at - who->at;
    for (int i = 1; i < listening; ++i) { Vec o = p.at - listeners[i].at; if (dot(o, o) < dot(d, d)) { d = o; who = &listeners[i]; } }
    float distance = sqrtf(dot(d, d)), nearest = p.nearest > 1 ? p.nearest : 1, farthest = p.farthest > nearest ? p.farthest : 8000;
    float gain = distance <= nearest ? 1 : distance >= farthest ? 0 : nearest / distance;
    if (distance > farthest * 0.75f && gain > 0) gain *= (farthest - distance) / (farthest * 0.25f);
    if (nearest >= 9999) { gain = 1; distance = 0; }                    // everywhere in the level
    volume = int(255 * fminf(1, gain * p.volume) * loudest * everything);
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

// Someone speaks. What the disc does not bring in time is not said.
void say(const Stream *s, const SoundPlace &place) {
    int volume, pan, best = -1, quietest = 1000;
    mix(place, volume, pan, 1);             // above the shots
    for (int i = kVoices; i < kAll; ++i) {
        const Voice &v = voices[i];
        if (v.sound && v.place.entity == place.entity && v.place.channel == place.channel) stop(i);
        if (!v.sound) { if (quietest >= 0) { best = i; quietest = -1; } }
        else if (v.volume < quietest) { best = i; quietest = v.volume; }
    }
    if (volume < 2 || best < 0 || quietest > volume) return;
    stop(best);
    said[best - kVoices] = {s->hash, 0, s->samples, uint32_t(streamRate(*s))};
    voices[best] = {&said[best - kVoices], place, now() + 1500, false, true, volume, pan};
    streamPlay(best - kVoices, s, best);
}

void musicCommand(int which, uint32_t what, int volume) {
    AICA_CMDSTR_CHANNEL(raw, cmd, chan);
    const Stream *s = music[which].stream;
    int ring = kMusic + which, sides = s->stereo ? 2 : 1;
    if (sides == 2) snd_sh4_to_aica_stop();             // both at once
    for (int side = 0; side < sides; ++side) {
        cmd->cmd = AICA_CMD_CHAN;
        cmd->timestamp = 0;
        cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
        cmd->cmd_id = kAll + which * 2 + side;
        chan->cmd = what;
        chan->base = streamMemory(ring, side);
        chan->type = AICA_SM_ADPCM_LS;
        chan->length = chan->loopend = streamSamples(ring);
        chan->loop = 1;
        chan->loopstart = 0;
        chan->freq = streamRate(*s);
        chan->vol = volume;
        chan->pan = sides == 1 ? 128 : side ? 255 : 0;
        snd_sh4_to_aica(raw, cmd->size);
    }
    if (sides == 2) snd_sh4_to_aica_start();
}

void change(int which, const Stream *to) { music[which].next = to; }

// Fades between two pieces, and starts what the disc has brought.
void musicTick(int which, float loudness, float seconds) {
    Music &m = music[which];
    bool leaves = !m.stream || !m.next || m.stream->sector != m.next->sector;
    if (m.stream && leaves && (m.gain -= seconds * 1.5f) <= 0) {
        if (m.playing) musicCommand(which, AICA_CH_CMD_STOP, 0);
        streamPlay(kMusic + which, nullptr, 0);
        m.stream = nullptr;
    }
    if (!m.stream && m.next) {
        m.stream = m.next;
        m.gain = 0;
        m.playing = false;
        streamPlay(kMusic + which, m.stream, kAll + which * 2);
    }
    if (!m.stream) return;
    if (!leaves) m.stream = m.next;             // the volume may be another
    if (m.playing && !leaves) m.gain = fminf(1, m.gain + seconds * 1.5f);
    int volume = int(255 * fmaxf(0, fminf(1, m.gain * loudness * m.volume * m.stream->volume / 200.f)));
    if (streamReady(kMusic + which)) {
        musicCommand(which, AICA_CH_CMD_START, volume);
        streamStarted(kMusic + which);
        m.playing = true;
    } else if (m.playing && volume != m.volumeSet) musicCommand(which, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL, volume);
    m.volumeSet = volume;
}
}

void soundVolume(float volume, float ofMusic) {
    static uint32_t before;
    uint32_t time = now();
    float seconds = fminf(0.1f, (time - before) * 0.001f);
    before = time;
    everything = volume;
    musicTick(0, volume * ofMusic * 0.9f, seconds);     // 0.9: s_musicvolume of the original
    musicTick(1, volume, seconds);
}
void soundMusic(const char *file) { change(0, file ? streamFind(file) : nullptr); music[0].volume = 1; }
void soundAround(const char *file, float volume) { change(1, file ? streamFind(file) : nullptr); music[1].volume = volume; }

bool soundOpen(const char *path) { return snd_init() >= 0 && streamInit(path); }

bool soundInit(const char *path) {
    struct { char mark[4]; uint32_t count, bytes, pad; } head;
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

void (*soundTold)(const char *, const SoundPlace &, uint32_t);

void soundReset() {
    for (int i = 0; i < kAll; ++i) stop(i);
    for (Report &r : reports) r.used = false;
}

void soundArchive(bool loading) {
    const uint32_t time = now();
    for (Report &r : reports) {
        if (loading) { MOH_SaveRead(&r, sizeof(r)); r.end += time; continue; }
        Report copy = r;
        copy.end -= time;
        if (!r.used) memset(static_cast<void *>(&copy), 0, sizeof(copy));
        MOH_SaveWrite(&copy, sizeof(copy));
    }
}

void soundStart(const char *file, const SoundPlace &place, bool report) {
    const Sound *s = find(file);
    const Stream *line = s ? nullptr : streamFind(file);
#ifdef MOH_SOUNDLOG
    if (line) printf("[sound] %d says %s\n", place.entity, file);
    if (!s && !line) printf("[sound] missing: %s\n", file);
#endif
    if (soundTold) soundTold(file, place, line ? uint32_t(line->samples * 1000.f / streamRate(*line)) : s ? uint32_t(s->samples * 1000.f / s->rate) : 0);
    if (s) begin(s, place, false);
    if (line) say(line, place);
    if (!report) return;
    for (Report &r : reports) if (!r.used) {
        r = {now() + (s ? uint32_t(s->samples * 1000.f / s->rate) : line ? uint32_t(line->samples * 1000.f / streamRate(*line)) + 200 : 1500), place.entity, place.channel, {}, true};
        strncpy(r.name, file, sizeof(r.name) - 1);
        return;
    }
    SV_SoundCallback(place.entity, place.channel, file);
}

void soundStop(int entity, int channel) {
    for (int i = 0; i < kAll; ++i) {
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

void soundTick(const Ears *ears, int number, Vec (*where)(int entity)) {
    uint32_t time = now();
    listening = number;
    for (int i = 0; i < number; ++i) listeners[i] = {ears[i].at, {sinf(ears[i].yaw * float(M_PI) / 180), -cosf(ears[i].yaw * float(M_PI) / 180)}};
    for (int i = 0; i < kAll; ++i) {
        Voice &v = voices[i];
        if (!v.sound) continue;
        int volume, pan;
        if (i >= kVoices) v.place.at = where(v.place.entity);          // people walk while they speak
        mix(v.place, volume, pan, i < kVoices ? kEffects : 1);
        if (i >= kVoices && streamReady(i - kVoices)) {
            v.volume = volume;
            v.pan = pan;
            v.end = time + uint32_t(v.sound->samples * 1000.f / v.sound->rate) + 20;
            command(i, AICA_CH_CMD_START);
            streamStarted(i - kVoices);
        }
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
