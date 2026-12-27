// GPL 2 or later, like the engine.
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/spu.h>
#include <arch/cache.h>
#include <fcntl.h>
#include <kos.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "moh_disc.h"
#include "moh_map.h"
#include "moh_stream.h"

namespace {
constexpr uint32_t kSector = 2048, kBlock = 14 * 1024, kLineBlock = 8 * 1024;
constexpr uint8_t kSilence = 0x80;
struct Ring {
    uint32_t memory[2], block;              // of the two halves, in bytes
    // the game writes these, "asked" last, ...
    const Stream *stream;
    int voice;
    volatile uint32_t asked, started, startTime;
    // ... and the thread these
    volatile uint32_t ready;
    uint32_t serial, next;
    Stream now;
} rings[kRings];
Stream *streams;
int count, file = -1;
uint32_t rates;
alignas(32) uint8_t buffer[kBlock];
alignas(8) uint8_t stack[8192];

uint32_t now() { return uint32_t(timer_ms_gettime64()); }

// One half of the ring, by DMA only: the store queues belong to the picture.
void fill(Ring &r) {
    uint32_t bytes = r.now.samples / 2, blocks = (bytes + r.block - 1) / r.block, at = r.next;
    int sides = r.now.stereo ? 2 : 1;
    if (r.now.music) at %= blocks;                      // round and round
    for (int side = 0; side < sides; ++side) {
        uint32_t from = (at * sides + side) * r.block, left = at < blocks ? bytes - at * r.block : 0;
        if (left > r.block) left = r.block;
        uint32_t whole = (left + kSector - 1) & ~(kSector - 1);
        if (left && discPull(file, r.now.sector * kSector + from, buffer, whole, DISC_STREAMS) != long(whole)) left = 0;
        memset(buffer + left, kSilence, r.block - left);
        dcache_purge_range(uintptr_t(buffer), r.block);
        spu_dma_transfer(buffer, r.memory[side] + (r.next & 1) * r.block, r.block, 1, nullptr, nullptr);
    }
    ++r.next;
}

void *reader(void *) {
    for (;;) {
        for (int i = kRings - 1; i >= 0; --i) {         // the music first: it must not stop
            Ring &r = rings[i];
            uint32_t asked = r.asked;
            if (asked != r.serial) {
                const Stream *s = r.stream;
                r.now = s ? *s : Stream{};
                if (r.asked != asked) continue;
                r.serial = asked;
                r.next = 0;
                if (!r.now.samples) continue;
                fill(r);
                if (r.asked == asked) fill(r);
                r.ready = asked;
            } else if (r.now.samples && r.started == asked && now() - r.startTime > 100) {
                bool second = snd_get_pos(r.voice) >= r.block * 2;
                if (second != bool(r.next & 1)) fill(r);
            }
        }
        discServe();
        thd_sleep(15);
    }
    return nullptr;
}
}

bool streamInit(const char *path) {
    struct { char mark[4]; uint32_t count, rates, block; } head;
    file = open(path, O_RDONLY);
    if (file < 0) return false;
    if (read(file, &head, sizeof(head)) != sizeof(head) || memcmp(head.mark, "MOHV", 4) || head.block != kBlock) return false;
    streams = static_cast<Stream *>(malloc(head.count * sizeof(Stream)));
    if (!streams || read(file, streams, head.count * sizeof(Stream)) != ssize_t(head.count * sizeof(Stream))) return false;
    rates = head.rates;
    for (int i = 0; i < kRings; ++i) {
        rings[i].block = i < kLines ? kLineBlock : kBlock;
        for (int side = 0; side < (i == kMusic ? 2 : 1); ++side) if (!(rings[i].memory[side] = snd_mem_malloc(rings[i].block * 2))) return false;
    }
    kthread_attr_t attr = {};
    attr.create_detached = true;
    attr.stack_size = sizeof(stack);
    attr.stack_ptr = stack;
    attr.prio = PRIO_DEFAULT - 1;           // before the game, but it mostly sleeps
    attr.label = "streams";
    if (!thd_create_ex(&attr, reader, nullptr)) return false;
    discThread = true;
    count = head.count;
    printf("[moh] %d voices and pieces of music on the disc\n", count);
    return true;
}

const Stream *streamFind(const char *name) {
    uint32_t hash = nameHash(name);
    int low = 0, high = count;
    while (low < high) {
        int middle = (low + high) / 2;
        if (streams[middle].hash < hash) low = middle + 1; else high = middle;
    }
    return low < count && streams[low].hash == hash ? &streams[low] : nullptr;
}

int streamRate(const Stream &s) { return s.music ? rates >> 16 : rates & 0xffff; }

void streamPlay(int ring, const Stream *stream, int voice) {
    Ring &r = rings[ring];
    if (!stream && !r.stream) return;
    r.stream = stream;
    r.voice = voice;
    r.asked = r.asked + 1;
}
bool streamReady(int ring) { const Ring &r = rings[ring]; return r.stream && r.ready == r.asked && r.started != r.asked; }
void streamStarted(int ring) { rings[ring].startTime = now(); rings[ring].started = rings[ring].asked; }
uint32_t streamMemory(int ring, int side) { return rings[ring].memory[side]; }
uint32_t streamSamples(int ring) { return rings[ring].block * 4; }
