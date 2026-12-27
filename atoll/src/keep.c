/* Atoll Nord: a mission on its way, small enough for a memory card. Everything that can change lies in a few pieces (demo_parts). Of each only
   what is not as at the start is written: how many bytes are the same, how many are not, those (as the difference); at last a short dictionary
   takes out what repeats. (c) 2026 Pascal Papara, GPL v3 */
#include <stdlib.h>
#include <string.h>
#include "demo.h"
#include "keep.h"
typedef struct { char id[4]; uint32_t key, sum, bytes, plain; int32_t level; } Head;
static uint32_t sum_of(const uint8_t *b, uint32_t n) { uint32_t h = 2166136261u; while (n--) h = (h ^ *b++) * 16777619u; return h; }
static uint32_t put_n(uint8_t *to, uint32_t at, uint32_t n) { while (n > 127) { to[at++] = (uint8_t)(n | 128); n >>= 7; } to[at++] = (uint8_t)n; return at; }
static int get_n(const uint8_t *b, uint32_t size, uint32_t *at, uint32_t *n) { *n = 0; for (int s = 0; s < 32; s += 7) { if (*at >= size) return -1; const uint8_t c = b[(*at)++]; *n |= (uint32_t)(c & 127) << s; if (c < 128) return 0; } return -1; }

/* flags for 8, then each a byte or 12 bits back and 4 bits length */
static uint32_t squeeze(const uint8_t *b, uint32_t n, uint8_t *to, uint32_t most) {
    static uint16_t last[4096], before[4096]; memset(last, 0, sizeof last); memset(before, 0, sizeof before); uint32_t at = 0, flags = 0; int bit = 8;       /* places + 1, the low 16 bits are enough to find the way back */
    for (uint32_t i = 0; i < n;) {
        if (bit == 8) { if (at + 18 > most) return 0; flags = at++; to[flags] = 0; bit = 0; }
        uint32_t best = 0, back = 0; if (i + 3 <= n) {
            const uint32_t h = (b[i] * 2654435761u ^ b[i + 1] * 40503u * 97 ^ b[i + 2] * 5501u) >> 7 & 4095; uint32_t p = last[h]; for (int t = 0; t < 24 && p; t++) { const uint32_t off = (i + 1 - p) & 0xffff; if (!off || off > 4095 || off > i) break; uint32_t l = 0; while (l < 18 && i + l < n && b[i + l] == b[i + l - off]) l++; if (l > best) { best = l; back = off; } const uint32_t q = before[p & 4095]; if (((p - q) & 0xffff) > 4095 || !q) break; p = q; }
        }
        const uint32_t l = best > 2 ? best : 1; if (best > 2) { to[flags] |= (uint8_t)(1 << bit); to[at++] = (uint8_t)back; to[at++] = (uint8_t)(back >> 8 << 4 | (best - 3)); } else to[at++] = b[i]; bit++;
        for (uint32_t k = 0; k < l; k++, i++) if (i + 3 <= n) { const uint32_t h = (b[i] * 2654435761u ^ b[i + 1] * 40503u * 97 ^ b[i + 2] * 5501u) >> 7 & 4095; const uint16_t p = (uint16_t)(i + 1); before[p & 4095] = last[h]; last[h] = p; }
    }
    return at;
}
static int stretch(const uint8_t *b, uint32_t n, uint8_t *to, uint32_t size) {
    uint32_t i = 0, at = 0; while (at < size) { if (i >= n) return -1; const uint8_t f = b[i++]; for (int k = 0; k < 8 && at < size; k++) { if (f >> k & 1) { if (i + 2 > n) return -1; const uint32_t back = b[i] | (uint32_t)(b[i + 1] >> 4) << 8, l = (b[i + 1] & 15u) + 3; i += 2; if (!back || back > at || at + l > size) return -1; for (uint32_t q = 0; q < l; q++, at++) to[at] = to[at - back]; } else { if (i >= n) return -1; to[at++] = b[i++]; } } } return 0;
}
int keep_pack(uint8_t *to, uint32_t most, int level) {
    Part p[NPART]; const int n = demo_parts(p); const uint32_t room = 160 << 10; uint8_t *b = malloc(room); if (!b) return 0; uint32_t at = 0;
    for (int k = 0; k < n; k++) {
        const uint8_t *now = p[k].at, *was = p[k].was; const uint32_t size = p[k].bytes; uint32_t i = 0;
#define CHANGED(j) (now[j] != (was ? was[j] : 0))
        while (i < size) {
            const uint32_t a = i; while (i < size && !CHANGED(i)) i++; const uint32_t c = i; while (i < size && (CHANGED(i) || (i + 1 < size && CHANGED(i + 1)) || (i + 2 < size && CHANGED(i + 2)))) i++; if (at + (i - c) + 12 > room) { free(b); return 0; }
            at = put_n(b, at, c - a); at = put_n(b, at, i - c); for (uint32_t j = c; j < i; j++) b[at++] = (uint8_t)(now[j] ^ (was ? was[j] : 0)); }
    }
    Head h = { { 'K', 'E', 'P', '1' }, demo_key(), 0, 0, at, level }; h.bytes = most > sizeof h ? squeeze(b, at, to + sizeof h, most - sizeof h) : 0; free(b); if (!h.bytes) return 0; h.sum = sum_of(to + sizeof h, h.bytes); memcpy(to, &h, sizeof h); return (int)(sizeof h + h.bytes);
}
static int head_of(const uint8_t *b, uint32_t size, Head *h) { if (size < sizeof *h) return -1; memcpy(h, b, sizeof *h); return memcmp(h->id, "KEP1", 4) || h->bytes > size - sizeof *h || h->plain > 160 << 10 || h->level < 0 || h->level > 2 || h->sum != sum_of(b + sizeof *h, h->bytes) ? -1 : 0; }
int keep_level(const uint8_t *b, uint32_t size) { Head h; return head_of(b, size, &h) ? -1 : h.level; }
int keep_unpack(const uint8_t *b, uint32_t size) {
    Head h; if (head_of(b, size, &h) || h.key != demo_key()) return -1; uint8_t *q = malloc(h.plain + 1); if (!q) return -1; int bad = stretch(b + sizeof h, h.bytes, q, h.plain); demo_start(h.level); Part p[NPART]; const int n = demo_parts(p); uint32_t at = 0;
    for (int k = 0; k < n && !bad; k++) { uint8_t *now = p[k].at; const uint8_t *was = p[k].was; if (was) memcpy(now, was, p[k].bytes); else memset(now, 0, p[k].bytes); for (uint32_t i = 0; i < p[k].bytes && !bad;) { uint32_t same, other; if (get_n(q, h.plain, &at, &same) || get_n(q, h.plain, &at, &other) || same > p[k].bytes - i || other > p[k].bytes - i - same || other > h.plain - at) { bad = -1; break; } i += same; for (uint32_t j = 0; j < other; j++) now[i++] ^= q[at++]; if (!same && !other) bad = -1; } }
    free(q); if (bad) { demo_start(h.level); return -1; } demo_loaded(); return 0;
}
