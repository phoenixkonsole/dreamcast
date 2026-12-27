// Packs what the game writes down for a saved game: 1.2 MB in 280000 fields, nearly all of them as in the
// last object of the same kind. So every field is compared with that one; what is new goes through three
// guesses at once (what came at this place, after these two bytes, after these three). The same code packs and
// unpacks. GPL 2 or later.
#pragma once
#include <stdint.h>
#include <string.h>
#pragma GCC optimize("O3")                         // the player waits for it

struct Packer {
    static constexpr int kSlots = 16384, kSame = 8192, kGuess = 8192, kAfter = 2048;
    uint32_t slots[kSlots];                         // the value of this field in the last object of this kind
    uint16_t same[kSame], kind[64][6], guess[3][kGuess], back[2][512];
    uint32_t ring[256];                             // the last new values: a place in the world stands in ten fields
    uint8_t far[kSlots];                            // how long ago the value of this field was new
    uint32_t after[kAfter], prev;                   // what followed this value the last time
    uint32_t outer[8][2], depth;
    int newest;
    uint8_t hinted[48];
    uint32_t hints;
    uint16_t right[128];
    int16_t weight[4][3];
    uint32_t low, range, code, place, field, before, history;       // before: the outcomes of the last fields
    uint64_t carry;
    int held;
    uint8_t cache;
    bool writes;
    int (*get)(void *);
    void (*put)(void *, uint8_t);
    void *with;

    void start(bool write, void (*p)(void *, uint8_t), int (*g)(void *), void *w) {
        memset(this, 0, sizeof(*this));
        tables();
        for (uint16_t &c : same) c = 60000;
        for (auto &k : kind) for (uint16_t &c : k) c = 32768;
        for (uint16_t &c : right) c = 50000;
        for (auto &t : back) for (uint16_t &c : t) c = 32768;
        for (auto &t : guess) for (uint16_t &c : t) c = 32768;
        for (auto &w : weight) for (int16_t &v : w) v = 90;
        writes = write; put = p; get = g; with = w;
        range = 0xffffffff;
        if (!write) for (int i = 0; i < 5; ++i) code = code << 8 | uint8_t(get(with));
    }
    void shift() {
        if (uint32_t(carry) < 0xff000000u || carry >> 32) {
            uint8_t up = uint8_t(carry >> 32), b = cache;
            for (;; b = 0xff) { put(with, uint8_t(b + up)); if (!held) break; --held; }
            cache = uint8_t(carry >> 24);
        } else ++held;
        carry = (carry & 0xffffff) << 8;
    }
    // chance: that the bit is 1, of 65536
    __attribute__((always_inline)) inline int bit(uint32_t chance, int b) {
        chance = chance < 32 ? 32 : chance > 65504 ? 65504 : chance;
        const uint32_t part = (range >> 16) * chance;
        if (writes) { if (b) range = part; else { carry += part; range -= part; } }
        else { b = code < part; if (b) range = part; else { code -= part; range -= part; } }
        while (range < 1u << 24) { range <<= 8; if (writes) shift(); else code = code << 8 | uint8_t(get(with)); }
        return b;
    }
    __attribute__((always_inline)) inline int learned(uint16_t &c, int b, int speed) {
        b = bit(c, b);
        if (b) c += (65535 - c) >> speed; else c -= c >> speed;
        return b;
    }
    int16_t stretched[256];                         // ln(p / (1 - p)) * 256
    uint16_t squashed[256];                         // and back
    void tables() {
        for (int i = 0; i < 256; ++i) {
            const float x = (i + 0.5f) / 256;
            stretched[i] = int16_t(256 * __builtin_logf(x / (1 - x)));
            squashed[i] = uint16_t(65535 / (1 + __builtin_expf(-(i - 128) / 16.f)));
        }
    }
    __attribute__((always_inline)) inline int stretch(int p) const { return stretched[p >> 8]; }
    __attribute__((always_inline)) inline int squash(int x) const {
        x = (x >> 4) + 128;
        return squashed[x < 0 ? 0 : x > 255 ? 255 : x];
    }
    uint32_t byte(uint32_t v, uint32_t at, int which) {
        const uint32_t h[3] = {at * 0x9e3779b1u, (history & 0xff) * 0x2f0b4c47u + which * 0x1f35bd1u, (history & 0xffffff) * 0x6f4f2a35u + 77};
        uint32_t n = 1;
        for (int i = 7; i >= 0; --i) {
            uint16_t *c[3];
            int s[3], sum = 0;
            for (int k = 0; k < 3; ++k) {
                c[k] = &guess[k][((h[k] >> 8) + n * 0x3d4d51cbu + (h[k] >> 20)) % kGuess];
                s[k] = stretch(*c[k]);
                sum += s[k] * weight[which][k];
            }
            const int p = squash(sum >> 8), b = bit(p, v >> i & 1), wrong = ((b << 16) - b - p) >> 4;
            for (int k = 0; k < 3; ++k) {
                weight[which][k] += (s[k] * wrong + (1 << 17)) >> 18;
                if (b) *c[k] += (65535 - *c[k]) >> 3; else *c[k] -= *c[k] >> 3;
            }
            n = n * 2 + b;
        }
        history = history << 8 | (n & 255);
        return n & 255;
    }
    void mark(int number) { field = number << 12; }
    void object(const char *name) {                 // the fields of one of these follow. Null: its end, back to those of the one it is in
        if (!name) { if (depth) { --depth; place = outer[depth & 7][0]; field = depth ? outer[depth & 7][1] : 0; } return; }
        outer[depth & 7][0] = place; outer[depth & 7][1] = field; ++depth;
        place = 5381;
        while (*name) place = place * 33 + uint8_t(*name++);
        field = 0;
    }
    bool known(uint16_t *k, uint32_t &v, uint8_t &d) {
        int at = 0;
        if (learned(k[3], v == ring[(newest - d) & 255], 4)) { v = ring[(newest - d) & 255]; return true; }
        if (writes) while (at < 256 && ring[(newest - at) & 255] != v) ++at;
        if (!learned(k[4], at < 256, 4)) return false;
        uint32_t n = 1;
        for (int i = 7; i >= 0; --i) n = n * 2 + learned(back[0][n], at >> i & 1, 4);
        d = uint8_t(n);
        v = ring[(newest - d) & 255];
        return true;
    }
    uint32_t word(uint32_t v, int bytes, uint32_t part) {
        const uint32_t h = (place + field * 0x9e3779b1u + part * 0x85ebca6bu) * 0xc2b2ae35u, n = h >> 18;
        uint32_t &s = slots[n];
        if (learned(same[(field * 7 + part ^ (before & 7) * 0x1555) % kSame], v == s, 4)) { before = before << 1; return prev = s; }
        uint16_t *k = kind[before & 63];
        before = before << 1 | 1;
        const uint32_t old = s;
        uint32_t &follows = after[(prev * 0x9e3779b1u + bytes) >> 21];
        if (learned(k[5], v == follows, 4)) v = follows;
        else if (learned(k[0], v == uint32_t(-654321), 4)) v = -654321;       // no object
        else if (learned(k[1], !v, 4)) v = 0;
        else if (bytes == 4 && learned(k[2], v - old - 1 < 256, 4)) v = old + 1 + byte(v - old - 1, 0x777, 0);
        else if (bytes == 4 && known(k, v, far[n])) ;
        else {
            uint32_t r = 0;
            for (int i = bytes - 1; i >= 0; --i) r = r << 8 | byte(v >> i * 8 & 255, i * 0x1234567 + bytes * 0x7654321 ^ (i < 3 ? r << 3 : 0), i);
            v = r;
            ring[++newest & 255] = v;
        }
        follows = v;
        s = v;
        return prev = v;
    }
    void hint(const void *data, uint32_t size) { if (size <= sizeof(hinted)) memcpy(hinted, data, hints = size); }
    void bytes(void *data, uint32_t size) {
        uint8_t *d = static_cast<uint8_t *>(data);
        if (!size) return;
        ++field;
        if (hints == size && size) {
            hints = 0;
            uint16_t &c = right[size / 4 + (field & 7) * 16];
            if (learned(c, writes && !memcmp(hinted, data, size), 4)) { memcpy(data, hinted, size); return; }
        }
        hints = 0;
        for (uint32_t part = 0; size; ++part) {
            const uint32_t n = size < 4 ? size : 4;
            uint32_t v = 0;
            if (writes) { memcpy(&v, d, n); word(v, n, part); }
            else { v = word(0, n, part); memcpy(d, &v, n); }
            d += n;
            size -= n;
        }
    }
    void end() { for (int i = 0; i < 6; ++i) shift(); }
};
