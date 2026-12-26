// (c) 2026 Pascal Papara. GPL v3 or later.
#include "ren_sound.h"
#include "ren_data.h"
#define Vec KosVec
#include <dc/sound/aica_comm.h>
#include <dc/sound/sound.h>
#include <dc/sound/stream.h>
#include <dc/spu.h>
#include <kos.h>
#undef Vec
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr int kEffects = 112;               // of 255: a fight is many of them at once
constexpr int kVoices = 40, kFirst = 8;             // the voices before belong to the music
constexpr int kEngines = 4, kSame = 2, kGap = 40, kQueue = 4, kMusicBuffer = 16384;
struct Sound { uint32_t offset, samples, rate, pad; } *sounds;
struct Voice { int sound, volume; uint32_t start, end; bool loop; } voices[kVoices];
int count, looped = -1, loopVoice = -1;
struct Engine { int owner, voice, volume, pan; float speed; } engines[kEngines];
int queue[kQueue], queued;
uint32_t spoken;                            // until when

struct Tune { uint32_t offset, bytes, rate, menu; } *tunes;
uint8_t *music, *half[2];
int tuneCount, tune = -1, side, musicVolume;
uint32_t musicAt;
bool musicMenu;
float duck = 1;
snd_stream_hnd_t stream = SND_STREAM_INVALID;
uint32_t memory;
Vec ear;
float right[2];

uint32_t now() { return uint32_t(timer_ms_gettime64()); }

void command(int voice, uint32_t what, int pan = 128, float speed = 1) {
    AICA_CMDSTR_CHANNEL(raw, cmd, chan);
    const Voice &v = voices[voice];
    const Sound &s = sounds[v.sound];
    cmd->cmd = AICA_CMD_CHAN;
    cmd->timestamp = 0;
    cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
    cmd->cmd_id = kFirst + voice;
    chan->cmd = what;
    chan->base = memory + s.offset;
    chan->type = AICA_SM_ADPCM;
    chan->length = chan->loopend = s.samples;
    chan->loop = v.loop;
    chan->loopstart = 0;
    chan->freq = uint32_t(s.rate * speed);
    chan->vol = v.volume;
    chan->pan = pan;
    snd_sh4_to_aica(raw, cmd->size);
}

int begin(int number, int volume, int pan, bool loop, float speed = 1) {
    if (number < 0 || number >= count || volume < 4) return -1;
    uint32_t time = now();
    int best = -1, quietest = volume + 1;
    // A shot sounds for a second and the next follows after a tenth, and every pellet of a shotgun hits something:
    // without a limit a fight overdrives the output. The oldest one makes room, unless all are louder.
    int same = 0, oldest = -1;
    if (!loop)
        for (int i = 0; i < kVoices; ++i) {
            const Voice &v = voices[i];
            if (v.sound != number || v.loop || int32_t(time - v.end) > 0) continue;
            if (time - v.start < kGap && v.volume >= volume - 4) return -1;     // the same moment
            ++same;
            if (v.volume <= volume + 20 && (oldest < 0 || int32_t(v.end - voices[oldest].end) < 0)) oldest = i;
        }
    if (same >= kSame) {
        if (oldest < 0) return -1;
        best = oldest;
    }
    for (int i = 0; i < kVoices && best < 0; ++i) {
        Voice &v = voices[i];
        if (v.sound >= 0 && !v.loop && int32_t(time - v.end) > 0) v.sound = -1;
        if (v.sound < 0) best = i;
    }
    for (int i = 0; i < kVoices && best < 0; ++i) if (!voices[i].loop && voices[i].volume < quietest) quietest = voices[i].volume;
    for (int i = 0; i < kVoices && best < 0; ++i) if (!voices[i].loop && voices[i].volume == quietest) best = i;
    if (best < 0) return -1;
    if (voices[best].sound >= 0) command(best, AICA_CH_CMD_STOP);
    voices[best] = {number, volume, time, time + sounds[number].samples * 1000 / sounds[number].rate + 20, loop};
    command(best, AICA_CH_CMD_START, pan, speed);
    return best;
}

int side_(Vec at, float &far) {
    Vec d = at - ear;
    far = length(d);
    return far > .5f ? 128 + int(110 * (d.x * right[0] + d.y * right[1]) / far) : 128;
}

// the next piece for the menu or the match
void nextTune() {
    for (int i = 1; i <= tuneCount; ++i) {
        int n = (tune + i + tuneCount) % tuneCount;
        if (bool(tunes[n].menu) == musicMenu) { tune = n; musicAt = 0; return; }
    }
    if (tune < 0) tune = 0;                 // only one kind is there
    musicAt = 0;
}

// Every piece starts and ends in silence, so one follows another without a new start of the chip.
void *moreMusic(snd_stream_hnd_t, int want, int *got) {
    uint8_t *to = half[side ^= 1];
    if (want > kMusicBuffer / 2) want = kMusicBuffer / 2;
    for (int done = 0; done < want;) {
        const Tune &t = tunes[tune];
        int part = int(t.bytes - musicAt) < want - done ? int(t.bytes - musicAt) : want - done;
        memcpy(to + done, music + t.offset + musicAt, part);
        done += part;
        musicAt += part;
        if (musicAt >= t.bytes) nextTune();
    }
    *got = want;
    return to;
}

// music.dat: "RENM", number, bytes, rate; per piece offset, bytes, rate, 1 for the menu; then 4 bit ADPCM. It stays in
// memory: the drive rests during a match.
bool musicLoad(const char *folder) {
    char path[96];
    snprintf(path, sizeof(path), "%s/music.dat", folder);
    struct { char mark[4]; uint32_t count, bytes, rate; } head;
    FILE *f = openLarge(path);
    if (!f) return false;
    bool good = fread(&head, 1, sizeof(head), f) == sizeof(head) && !memcmp(head.mark, "RENM", 4) && head.count && head.count < 40;
    if (good) {
        tunes = static_cast<Tune *>(malloc(head.count * sizeof(Tune)));
        music = static_cast<uint8_t *>(aligned_alloc(32, head.bytes));
        for (uint8_t *&h : half) h = static_cast<uint8_t *>(aligned_alloc(32, kMusicBuffer / 2));
        good = tunes && music && half[0] && half[1] && fread(tunes, sizeof(Tune), head.count, f) == head.count && fread(music, 1, head.bytes, f) == head.bytes;
    }
    fclose(f);
    if (!good) return false;
    stream = snd_stream_alloc(moreMusic, kMusicBuffer);
    if (stream == SND_STREAM_INVALID) return false;
    tuneCount = head.count;
    printf("[ren] %d pieces of music, %lu bytes\n", tuneCount, (unsigned long)head.bytes);
    return true;
}
}

bool soundInit(const char *folder) {
    for (Voice &v : voices) v.sound = -1;
    for (Engine &e : engines) e = {-1, -1, 0, 0, 1};
    char path[96];
    snprintf(path, sizeof(path), "%s/sounds.dat", folder);
    struct { char mark[4]; uint32_t count, bytes, pad; } head;
    FILE *f = openLarge(path);
    if (!f || snd_stream_init_ex(1, kMusicBuffer) < 0) { if (f) fclose(f); return false; }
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
    if (!musicLoad(folder)) printf("[ren] no music\n");
    return good;
}

void soundListener(Vec at, float yaw) { ear = at; right[0] = sinf(yaw); right[1] = -cosf(yaw); }

void soundPlay(int number, Vec at, float loud, float reach) {
    float far;
    int pan = side_(at, far);
    if (far > reach) return;
    float gain = loud * 4 / larger(4, far) * smaller(1, (reach - far) / (reach * .4f));
    begin(number, int(clamp(gain, 0, 1) * kEffects), pan, false);
}
void soundHere(int number, float loud) { begin(number, int(loud * kEffects), 128, false); }

void soundLoop(int number, float loud) {
    if (number == looped) return;
    if (loopVoice >= 0) { command(loopVoice, AICA_CH_CMD_STOP); voices[loopVoice].sound = -1; }
    looped = number;
    loopVoice = number < 0 ? -1 : begin(number, int(loud * kEffects), 128, true);
}

// the same announcement waits only once
void soundSay(int number) {
    for (int i = 0; i < queued; ++i) if (queue[i] == number) return;
    if (number >= 0 && number < count && queued < kQueue) queue[queued++] = number;
}

void soundEngine(int slot, int owner, int number, Vec at, float loud, float speed) {
    Engine &e = engines[slot];
    if (owner != e.owner) {
        if (e.voice >= 0) { command(e.voice, AICA_CH_CMD_STOP); voices[e.voice].sound = -1; }
        e = {-1, -1, 0, 0, 1};
        if (owner < 0) return;
    } else if (owner < 0) return;
    float far;
    int pan = side_(at, far), volume = int(clamp(loud * 6 / larger(6, far) * clamp((90 - far) / 40, 0, 1), 0, 1) * kEffects);
    if (e.voice < 0) {
        e.voice = begin(number, volume, pan, true, speed);
        if (e.voice >= 0) { e.owner = owner; e.volume = volume; e.pan = pan; e.speed = speed; }
        return;
    }
    if (abs(volume - e.volume) < 3 && abs(pan - e.pan) < 5 && fabsf(speed - e.speed) < .015f) return;
    e.volume = voices[e.voice].volume = volume; e.pan = pan; e.speed = speed;
    command(e.voice, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN | AICA_CH_UPDATE_SET_FREQ, pan, speed);
}

void soundFrame(float dt, bool menu, int loud) {
    const bool speaks = int32_t(now() - spoken) < 0;
    if (!speaks && queued) {
        int n = queue[0];
        memmove(queue, queue + 1, --queued * sizeof(int));
        if (begin(n, 200, 128, false) >= 0) spoken = now() + sounds[n].samples * 1000 / sounds[n].rate + 250;
    }
    if (!tuneCount) return;
    duck += clamp((speaks ? .45f : 1.f) - duck, -dt * 3, dt * 1.2f);
    int volume = int(loud * duck * (menu ? 22 : 11));       // in a match shots stay above
    if (menu != musicMenu || tune < 0 || (loud > 0) != (musicVolume > 0)) {
        if (musicVolume > 0) snd_stream_stop(stream);
        musicVolume = 0;
        if (menu != musicMenu || tune < 0) { musicMenu = menu; nextTune(); }
        if (loud > 0) {
            snd_stream_start_adpcm(stream, tunes[tune].rate, 0);
            snd_stream_volume(stream, musicVolume = volume);
        }
    }
    if (loud <= 0) return;
    if (volume != musicVolume) snd_stream_volume(stream, musicVolume = volume);
    snd_stream_poll(stream);
}
