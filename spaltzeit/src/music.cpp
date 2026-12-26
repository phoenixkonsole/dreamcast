#include "music.h"
#include "adpcm.h"
#include <cstdio>
#include <cstring>
#include <kos.h>
#include <dc/sound/stream.h>

namespace music {
namespace {
constexpr int RATE = 22050, BUFFER = 16384;             // je Kanal in Byte: 0,37 s
constexpr int FADE = RATE;                              // eine Sekunde

struct Voice {
    const uint8_t *data = nullptr;
    uint32_t length = 0, at = 0;
    adpcm::State mid, side;
    int from = 0, to = 0;                               // Seitensignal, halbe Rate: dazwischen gerade
    int gain = 0;                                       // 0..FADE

    void start(const uint8_t *d) {
        *this = Voice{};
        if (!d || memcmp(d, "SPM1", 4)) return;
        data = d;
        memcpy(&length, d + 4, 4);
    }
    // Addiert n Paare; ramp ändert die Lautstärke je Abtastwert
    void mix(int *out, int n, int ramp) {
        const uint8_t *m = data + 8, *s = m + length / 2;
        for (int k = 0; k < n; ++k) {
            if (at == length) { at = 0; mid = side = {}; }
            if (!(at & 1)) {
                from = to;
                const uint32_t q = at >> 1;
                to = side.next(s[q >> 1] >> (q & 1) * 4 & 15);
            }
            const int c = mid.next(m[at >> 1] >> (at & 1) * 4 & 15), d = at & 1 ? to : (from + to) >> 1;
            ++at;
            gain += ramp;
            if (gain < 0) gain = 0; else if (gain > FADE) gain = FADE;
            const int g = gain * 256 / FADE;
            *out++ += (c + d) * g >> 8;
            *out++ += (c - d) * g >> 8;
        }
    }
};

Voice now, old;
mutex_t lock = MUTEX_INITIALIZER;
snd_stream_hnd_t stream = SND_STREAM_INVALID;
alignas(32) int16_t pcm[BUFFER];                        // höchstens BUFFER Byte je Kanal, zwei Kanäle
int sum[2048];
float want = 0;
int volume = 0;                                         // 0..256, folgt want in kleinen Schritten
Report seen;
uint64_t lastPoll;

void *fill(snd_stream_hnd_t, int need, int *got) {
    const uint64_t begin = timer_us_gettime64();
    if (need > int(sizeof pcm)) need = sizeof pcm;
    need &= ~31;
    const int pairs = need / 4;
    mutex_lock(&lock);
    for (int done = 0; done < pairs;) {
        const int n = pairs - done < 512 ? pairs - done : 512, target = int(want * 256);
        memset(sum, 0, n * 8);
        if (old.data) { old.mix(sum, n, -1); if (!old.gain) old.data = nullptr; }
        if (now.data) now.mix(sum, n, 1);
        volume += target > volume + 8 ? 8 : target < volume - 8 ? -8 : target - volume;
        for (int k = 0; k < n * 2; ++k) {
            int v = sum[k] * volume >> 8;
            v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
            pcm[done * 2 + k] = int16_t(v);
            if (v > seen.peak) seen.peak = v;
        }
        done += n;
    }
    ++seen.blocks;
    seen.micros += unsigned(timer_us_gettime64() - begin);
    mutex_unlock(&lock);
    *got = need;
    return pcm;
}

void *run(void *) {
    for (;;) {
        const uint64_t t = timer_us_gettime64();
        if (lastPoll && t - lastPoll > 180000) ++seen.late;     // dann wäre der halbe Puffer schon verbraucht
        lastPoll = t;
        snd_stream_poll(stream);
        thd_sleep(40);
    }
    return nullptr;
}
}  // namespace

bool init() {
    stream = snd_stream_alloc(fill, BUFFER);
    if (stream == SND_STREAM_INVALID) { printf("[musik] kein Tonstrom\n"); return false; }
    snd_stream_start(stream, RATE, 1);
    snd_stream_volume(stream, 255);
    kthread_t *t = thd_create(true, run, nullptr);
    if (t) thd_set_prio(t, PRIO_DEFAULT - 1);           // geht dem Bild vor, braucht aber fast nichts
    return t;
}

void play(const uint8_t *data, float level) {
    if (stream == SND_STREAM_INVALID) return;
    mutex_lock(&lock);
    want = level;
    if (data != now.data) {
        if (now.data && now.gain > old.gain) old = now;
        if (old.data == data && data) { const Voice v = old; old = now.data == data ? Voice{} : now; now = v; }       // zurück, solange es noch ausklingt
        else now.start(data);
        if (old.data == now.data) old = Voice{};
    }
    mutex_unlock(&lock);
}

void drop(const uint8_t *keep) {
    if (stream == SND_STREAM_INVALID) return;
    mutex_lock(&lock);
    old = Voice{};
    if (now.data != keep) now = Voice{};
    mutex_unlock(&lock);
}

Report report() {
    mutex_lock(&lock);
    const Report r = seen;
    seen = Report{};
    mutex_unlock(&lock);
    return r;
}
}  // namespace music
