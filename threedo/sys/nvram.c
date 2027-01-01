/* The memory of the 3DO that outlives switching off, 32 KB for all games together, as one file on the memory card. */
#include "dc.h"
#include "opera_mem.h"
#include "opera_nvram.h"
#include <dc/maple.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <kos.h>
#include <stdlib.h>
#include <string.h>
#define FILE_NAME "3DO_NVRAM"
int nvram_result;
static uint8_t saved[NVRAM_SIZE], copy[NVRAM_SIZE], packed[NVRAM_SIZE + NVRAM_SIZE / 64 + 16], icon[512]; static volatile int busy;

/* a byte below 128: so many + 1 bytes follow; from 128 on: so many - 125 times the byte that follows */
static int pack(const uint8_t *s, int n, uint8_t *d) {
    uint8_t *o = d; int i = 0, from = 0;
    while(i <= n) {
        int k = 1; while(i < n && i + k < n && k < 130 && s[i + k] == s[i]) k++;
        if(i == n || k >= 3) {
            while(from < i) { int m = i - from > 128 ? 128 : i - from; *o++ = m - 1; memcpy(o, s + from, m); o += m; from += m; }
            if(i == n) break;
            *o++ = k + 125; *o++ = s[i]; i += k; from = i;
        } else i += k;
    }
    return o - d;
}
static int unpack(const uint8_t *s, int n, uint8_t *d, int room) {
    const uint8_t *e = s + n; int o = 0;
    while(s < e && o < room) {
        int c = *s++, k = c < 128 ? c + 1 : c - 125; if(o + k > room || s >= e || (c < 128 && s + k > e)) return -1;
        if(c < 128) { memcpy(d + o, s, k); s += k; } else memset(d + o, *s++, k);
        o += k;
    }
    return o == room ? 0 : -1;
}
static maple_device_t *card(void **b, int *n) {
    maple_device_t *d, *first = NULL;
    for(int i = 0; (d = maple_enum_type(i, MAPLE_FUNC_MEMCARD)); i++) { if(!first) first = d; if(vmufs_read(d, FILE_NAME, b, n) >= 0 && *b) return d; }
    return first;
}
void nvram_load(void) {
    void *b = NULL; int n = 0; vmu_pkg_t p;
    opera_nvram_init(NVRAM, NVRAM_SIZE); card(&b, &n);
    if(b && !vmu_pkg_parse(b, n, &p) && !unpack(p.data, p.data_len, copy, NVRAM_SIZE)) { memcpy(NVRAM, copy, NVRAM_SIZE); printf("3DO memory: loaded\n"); }
    free(b); memcpy(saved, NVRAM, NVRAM_SIZE);
}
static void *save(void *a) {
    static vmu_pkg_t p; void *old = NULL; uint8_t *b = NULL; int n = 0, r = -1; maple_device_t *d = card(&old, &n); free(old);
    if(d) {
        memset(&p, 0, sizeof p); strcpy(p.desc_short, "3DO memory"); strcpy(p.desc_long, "3DO games: scores and saves"); strcpy(p.app_id, "3DODC");
        p.icon_pal[1] = 0xFFC2; p.icon_pal[2] = 0xF24A; p.icon_cnt = 1; p.icon_data = icon; p.data = packed; p.data_len = pack(copy, NVRAM_SIZE, packed);
        for(int y = 4; y < 28; y++) for(int x = 2; x < 14; x++) icon[y * 16 + x] = y < 11 || (y > 14 && y < 18) || y > 21 || x > 11 ? 0x11 : 0x22;
        if(vmu_pkg_build(&p, &b, &n) >= 0) r = vmufs_write(d, FILE_NAME, b, n, VMUFS_OVERWRITE);
        free(b);
    }
    nvram_result = r < 0 ? -1 : 1; busy = 0; return NULL;
}
void nvram_watch(int now) {
    static uint32_t last; static int quiet; static unsigned field; uint32_t sum = 0;
    if(!now && ++field % 30) return;
    if(busy) return;
    for(const uint32_t *p = (uint32_t *)NVRAM, *e = p + NVRAM_SIZE / 4; p < e; p++) sum = (sum << 5 | sum >> 27) ^ *p;
    if(!now && sum != last) { last = sum; quiet = 4; return; }                 /* the program is still writing */
    if(!now && (!quiet || --quiet)) return;
    if(!memcmp(saved, NVRAM, NVRAM_SIZE)) return;
    memcpy(copy, NVRAM, NVRAM_SIZE); memcpy(saved, copy, NVRAM_SIZE); busy = 1;
    if(!thd_create(1, save, NULL)) busy = 0;
}
