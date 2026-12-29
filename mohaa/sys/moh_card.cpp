// GPL 2 or later, like the engine. After the one of the port of Jedi Knight in this project.
#include <kos.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "moh_card.h"

namespace {
constexpr char kGame[] = "MOHAA_M3L3_S", kSettings[] = "MOHAA_CONFIG";      // the most a card can take: 12 letters
struct { const uint8_t *data; int size; char label[33]; const char *name; } job;
char label[33], news[80];
volatile bool busy, told;

void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(news, sizeof(news), fmt, ap);
    va_end(ap);
    printf("[moh] card: %s\n", news);
    told = true;
}

maple_device_t *card(int n) { return maple_enum_type(n, MAPLE_FUNC_MEMCARD); }

bool entryOf(maple_device_t *d, const char *name, vmu_dir_t &found) {
    vmu_dir_t *dir = nullptr;
    int n = 0;
    bool there = false;
    if (vmufs_readdir(d, &dir, &n) < 0) return false;
    for (int i = 0; i < n; ++i) if (dir[i].filetype && !strncmp(dir[i].filename, name, 12)) { found = dir[i]; there = true; }
    free(dir);
    return there;
}

void look() {
    vmu_dir_t e;
    label[0] = 0;
    for (int i = 0; maple_device_t *d = card(i); ++i) {
        static uint8_t block[512] __attribute__((aligned(32)));
        if (!entryOf(d, kGame, e) || vmu_block_read(d, e.firstblk, block) != MAPLE_EOK) continue;
        memcpy(label, block + 16, 32);                      // the head of a file: 16 letters, then these
        for (int k = 31; k >= 0 && (label[k] == ' ' || !label[k]); --k) label[k] = 0;
        return;
    }
}

void icon(uint16_t *colours, uint8_t *dots) {               // a white star on olive
    colours[1] = 0xf452; colours[2] = 0xffff; colours[3] = 0xf341;
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
        static const signed char ring[10][2] = {{0, -13}, {3, -4}, {12, -4}, {5, 2}, {8, 11}, {0, 5}, {-8, 11}, {-5, 2}, {-12, -4}, {-3, -4}};
        bool in = false;
        const int px = x - 16, py = y - 16;
        for (int i = 0, k = 9; i < 10; k = i++) {
            const int ax = ring[i][0], ay = ring[i][1], bx = ring[k][0], by = ring[k][1];
            if ((ay > py) != (by > py) && px < float(bx - ax) * (py - ay) / (by - ay) + ax) in = !in;
        }
        dots[y * 16 + x / 2] |= (in ? 2 : !x || !y || x == 31 || y == 31 ? 3 : 1) << (x & 1 ? 0 : 4);
    }
}

void store() {
    const bool game = job.name == kGame;
    const char *failed = game ? "Not saved" : "Settings not saved";
    static uint8_t dots[512];
    vmu_pkg_t p = {};
    uint8_t *file = nullptr;
    int bytes = 0, most = -1;
    memset(dots, 0, sizeof(dots));
    strcpy(p.desc_short, "Medal of Honor");
    strncpy(p.desc_long, job.label, 32);
    strcpy(p.app_id, "MOHAA");
    p.icon_cnt = 1;
    icon(p.icon_pal, dots);
    p.icon_data = dots;
    p.data = const_cast<uint8_t *>(job.data);
    p.data_len = job.size;
    if (vmu_pkg_build(&p, &file, &bytes) < 0 || !file) { say("%s: not enough memory", failed); return; }
    const int need = (bytes + 511) / 512;
    for (int pass = 0; pass < 2; ++pass) for (int i = 0; maple_device_t *d = card(i); ++i) {       // first where it already is
        vmu_dir_t e;
        const bool old = entryOf(d, job.name, e);
        const int room = vmufs_free_blocks(d) + (old ? e.filesize : 0);
        if (old != !pass) continue;
        if (room > most) most = room;
        if (room < need || vmufs_write(d, job.name, file, bytes, VMUFS_OVERWRITE) < 0) continue;
        free(file);
        if (game) look();
        say("%s on memory card %c%d", game ? "Saved" : "Settings saved", 'A' + d->port, d->unit);
        return;
    }
    free(file);
    if (most < 0) say("%s: no memory card", failed);
    else if (most < need) say("%s: %d free blocks needed, %d there", failed, need, most);
    else say("%s: the memory card did not take it", failed);
}

uint8_t *read(const char *name, int &size) {
    while (busy) thd_sleep(10);
    for (int i = 0; maple_device_t *d = card(i); ++i) {
        vmu_dir_t e;
        void *file = nullptr;
        int n = 0;
        vmu_pkg_t p;
        if (!entryOf(d, name, e) || vmufs_read_dirent(d, &e, &file, &n) < 0) continue;
        if (vmu_pkg_parse(static_cast<uint8_t *>(file), n, &p) < 0) { free(file); continue; }
        size = p.data_len;
        memmove(file, p.data, size);
        return static_cast<uint8_t *>(file);
    }
    return nullptr;
}

void *work(void *) {
    if (job.data) store(); else look();
    job.data = nullptr;
    busy = false;
    return nullptr;
}

void start() {
    kthread_attr_t a = {};
    a.create_detached = true;
    a.stack_size = 12288;
    a.prio = PRIO_DEFAULT;
    a.label = "card";
    busy = true;
    if (!thd_create_ex(&a, work, nullptr)) work(nullptr);
}
}

void cardLook() { if (!busy) start(); }
const char *cardLabel() { return busy ? "" : label; }
bool cardBusy() { return busy; }

void cardWrite(const uint8_t *data, int size, const char *name) {
    if (busy) return;
    job.data = data;
    job.size = size;
    job.name = kGame;
    strncpy(job.label, name, 32);
    start();
}

void settingsWrite(const void *data, int size) {
    static uint8_t copy[64];
    if (busy || size > int(sizeof(copy))) return;
    memcpy(copy, data, size);
    job.data = copy;
    job.size = size;
    job.name = kSettings;
    strncpy(job.label, "Settings", 32);
    start();
}

bool settingsRead(void *data, int size) {
    int there = 0;
    uint8_t *file = read(kSettings, there);
    const bool good = file && there == size;
    if (good) memcpy(data, file, size);
    free(file);
    return good;
}

uint8_t *cardRead(int &size) { return read(kGame, size); }

bool cardSaid(char *text, int size) {
    if (!told) return false;
    strncpy(text, news, size - 1);
    text[size - 1] = 0;
    told = false;
    return true;
}
