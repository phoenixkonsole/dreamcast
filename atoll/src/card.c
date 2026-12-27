/* Atoll Nord: the mission on the memory card. (c) 2026 Pascal Papara, GPL v3 */
#include <kos.h>
#include <dc/vmu_fb.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "card.h"
#include "keep.h"
#define NAME "ATOLLNRD.001"
#define MOST (96 << 10)
static int level_ = -1; static volatile int state; static uint64_t told; static kthread_t *writer; static uint8_t *file; static int size;
static maple_device_t *card(int n) { return maple_enum_type(n, MAPLE_FUNC_MEMCARD); }
static uint8_t *fetch(uint32_t *n) {                     /* the first one that can be used, on any card */
    for (int k = 0; k < 8; k++) { maple_device_t *v = card(k); if (!v) break; void *b = NULL; int l = 0; if (vmufs_read(v, NAME, &b, &l) < 0 || !b) continue; vmu_pkg_t p; if (l > 128 && vmu_pkg_parse(b, (size_t)l, &p) >= 0 && keep_level(p.data, (uint32_t)p.data_len) >= 0) { uint8_t *q = malloc((size_t)p.data_len); if (q) { memcpy(q, p.data, (size_t)p.data_len); *n = (uint32_t)p.data_len; free(b); return q; } } free(b); } return NULL;
}
void card_wait(void) { if (writer) { thd_join(writer, NULL); writer = NULL; } }
int card_look(void) { card_wait(); uint32_t n; uint8_t *b = fetch(&n); level_ = b ? keep_level(b, n) : -1; free(b); return level_; }
int card_there(void) { return level_; }
int card_read(void) { card_wait(); uint32_t n; uint8_t *b = fetch(&n); if (!b) return -1; const int bad = keep_unpack(b, n); printf("AN card: %d bytes read, %s\n", (int)n, bad ? "not for this mission" : "goes on"); free(b); return bad; }
static void *writes(void *x) {
    (void)x; int done = 0; const int blocks = (size + 511) / 512; for (int k = 0; k < 8 && !done; k++) {
        maple_device_t *v = card(k); if (!v) break; int had = 0; vmu_dir_t *dir = NULL; int n = 0; if (vmufs_readdir(v, &dir, &n) >= 0) for (int i = 0; i < n; i++) if (!strncmp(dir[i].filename, NAME, 12)) had = dir[i].filesize; free(dir); const int left = vmufs_free_blocks(v); if (left < 0 || left + had < blocks) continue; done = vmufs_write(v, NAME, file, size, VMUFS_OVERWRITE) >= 0; }
    printf("AN card: %d blocks, %s\n", blocks, done ? "written" : "not written"); free(file); file = NULL; told = timer_ms_gettime64(); state = done ? 2 : -1; return NULL;
}
void card_write(int level) {
    if (state == 1) return; if (!card(0)) { printf("AN card: none\n"); return; } card_wait(); uint8_t *b = malloc(MOST); if (!b) return; const int n = keep_pack(b, MOST, level); if (!n) { free(b); printf("AN card: too much to save\n"); return; }
    static uint8_t icon[512]; for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { const int d = (x - 15) * (x - 15) + (y - 13) * (y - 13), c = y > 22 ? 2 + (x + y) % 5 / 4 : d < 36 ? 4 : d < 60 ? 5 : 1; if (x & 1) icon[y * 16 + x / 2] |= (uint8_t)c; else icon[y * 16 + x / 2] = (uint8_t)(c << 4); }
    vmu_pkg_t p = { .desc_short = "ATOLL NORD", .desc_long = "Atoll Nord: the mission so far", .app_id = "ATOLLNORD", .icon_cnt = 1, .icon_pal = { 0, 0xf135, 0xf28a, 0xf5bc, 0xffe8, 0xffa4 }, .icon_data = icon, .data_len = n, .data = b };
    if (vmu_pkg_build(&p, &file, &size) < 0) { free(b); printf("AN card: cannot be packed\n"); return; } free(b); state = 1; level_ = level; writer = thd_create(0, writes, NULL); if (!writer) { free(file); file = NULL; state = 0; }
}
int card_state(void) { if (state && state != 1 && timer_ms_gettime64() - told > 2500) state = 0; return state; }
