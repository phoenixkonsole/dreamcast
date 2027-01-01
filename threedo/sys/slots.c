/* States of the whole machine in the memory of the Dreamcast, packed: a game can be gone on with from there until the console is switched off.
 * They are about 1 MB each, a memory card has 100 KB. Packed as LZ4 does it: runs of bytes as they are, then a distance and a length. */
#include "slots.h"
#include "machine.h"
#include <stdlib.h>
#include <string.h>
#define BLOCK 65536
#define BLOCKS 60
struct slot slot[SLOTS]; static uint8_t *part[SLOTS][BLOCKS];
static uint8_t **out; static uint32_t at;
static int put(const uint8_t *s, uint32_t n) {
    while(n) {
        uint32_t b = at / BLOCK, o = at % BLOCK, k = BLOCK - o < n ? BLOCK - o : n;
        if(b >= BLOCKS || (!o && !(out[b] = malloc(BLOCK)))) return -1;
        memcpy(out[b] + o, s, k); s += k; n -= k; at += k;
    }
    return 0;
}
static int length(uint32_t n) { uint8_t b[64]; int k = 0; for(; n >= 255; n -= 255) { b[k++] = 255; if(k == 64) { if(put(b, k)) return -1; k = 0; } } b[k++] = n; return put(b, k); }
static int pack(const uint8_t *s, uint32_t n) {
    static uint32_t seen[1 << 13]; uint32_t i = 0, from = 0, step = 0; memset(seen, 255, sizeof seen);
    while(i + 12 < n) {                                          /* the state is words: looks at every fourth byte only */
        uint32_t v = *(const uint32_t *)(s + i), h = v * 2654435761u >> 19, c = seen[h], k; seen[h] = i;
        if(c == ~0u || i - c > 65535 || *(const uint32_t *)(s + c) != v) { i += 4 + (step++ >> 6 << 2); continue; }
        for(k = 4; i + k + 4 <= n && *(const uint32_t *)(s + c + k) == *(const uint32_t *)(s + i + k); k += 4);
        uint32_t l = i - from, m = k - 4; uint8_t t = (l < 15 ? l : 15) << 4 | (m < 15 ? m : 15), d[2] = { i - c, i - c >> 8 };
        if(put(&t, 1) || (l >= 15 && length(l - 15)) || put(s + from, l) || put(d, 2) || (m >= 15 && length(m - 15))) return -1;
        i += k; from = i; step = 0;
    }
    uint32_t l = n - from; uint8_t t = (l < 15 ? l : 15) << 4;
    return put(&t, 1) || (l >= 15 && length(l - 15)) || put(s + from, l) ? -1 : 0;
}
static inline uint32_t get(void) { uint32_t v = out[at / BLOCK][at % BLOCK]; at++; return v; }
static uint32_t more(uint32_t n) { uint32_t b; if(n == 15) do n += b = get(); while(b == 255); return n; }
static void unpack(uint8_t *d, uint32_t n) {
    uint8_t *e = d + n;
    for(;;) {
        uint32_t t = get(), l = more(t >> 4);
        while(l) { uint32_t o = at % BLOCK, k = BLOCK - o < l ? BLOCK - o : l; memcpy(d, out[at / BLOCK] + o, k); d += k; at += k; l -= k; }
        if(d >= e) return;
        uint32_t back = get(); back |= get() << 8; l = more(t & 15) + 4;
        const uint8_t *s = d - back; if(back >= l) { memcpy(d, s, l); d += l; } else while(l--) *d++ = *s++;
    }
}
void slot_free(int i) { for(int b = 0; b < BLOCKS; b++) { free(part[i][b]); part[i][b] = NULL; } memset(&slot[i], 0, sizeof slot[i]); }
static uint8_t *raw;                                     /* stays: between the packed blocks there would be no place for it again */
int slot_save(int i) {
    uint32_t n = machine_state_size(); slot_free(i);
    if(!raw && !(raw = malloc(n + 64))) return -1;
    n = machine_state_save(raw); out = part[i]; at = 0;
    if(pack(raw, n)) { slot_free(i); return -1; }
    slot[i].raw = n; slot[i].size = at; return 0;
}
int slot_load(int i) {
    if(!slot[i].raw) return -1;
    out = part[i]; at = 0; unpack(raw, slot[i].raw); return machine_state_load(raw, slot[i].raw);
}
