// Spielstand auf der Memory Card. Es gibt nur diese eine Datei; andere rührt das Spiel nie an.
#include "save.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dc/maple.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <kos.h>

namespace save {
namespace {
constexpr const char *FILE_NAME = "SPALTZEIT.SAV";
constexpr int BLOCK = 512, BLOCKS = 2;                  // Kopf, Bild und Inhalt

struct Stored { char magic[4]; uint8_t version, english; Mark mark; uint8_t sense, flip, spare[5]; };      // sense 0: aus Fassung 1.9 und älter, dort gab es das nicht
static_assert(sizeof(Stored) == 16);

semaphore_t wake = SEM_INITIALIZER(0);
mutex_t guard = MUTEX_INITIALIZER;
Data next;
bool wanted;
volatile Game::Notice now = Game::NO_NOTICE;

maple_device_t *memory(int k) { return maple_enum_type(k, MAPLE_FUNC_MEMCARD); }

bool read(maple_device_t *dev, Data &out) {
    void *raw = nullptr;
    int size = 0;
    if (vmufs_read(dev, FILE_NAME, &raw, &size) < 0 || !raw) return false;
    vmu_pkg_t pkg;
    memset(&pkg, 0, sizeof pkg);
    Stored s;
    // Prüfsumme, Kennung und Länge müssen stimmen, sonst gilt der Stand als nicht vorhanden
    const bool ok = size >= int(sizeof(vmu_hdr_t)) && !vmu_pkg_parse(static_cast<uint8_t *>(raw), size, &pkg) && pkg.data_len >= int(sizeof s) &&
                    pkg.data >= static_cast<uint8_t *>(raw) && pkg.data + sizeof s <= static_cast<uint8_t *>(raw) + size;
    if (ok) memcpy(&s, pkg.data, sizeof s);
    free(raw);
    if (!ok || memcmp(s.magic, "SPLT", 4) || s.version != 1) return false;
    out.mark = s.mark;
    out.english = s.english;
    out.handling = {uint8_t(s.sense >= 1 && s.sense <= Handling::MOST ? s.sense : Handling{}.sense), s.flip == 1};
    return true;
}

// Bild für die Verwaltung der Konsole: ein heller, gezackter Riss vor Nachtblau
void icon(uint8_t *d, uint16_t *palette) {
    static constexpr uint16_t colors[8] = {0xf013, 0xf024, 0xf146, 0xf269, 0xf49c, 0xf7cf, 0xfcff, 0xffff};
    memset(palette, 0, 32);
    memcpy(palette, colors, sizeof colors);
    memset(d, 0, 512);
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
        const float v = (y - 15.5f) / 15.5f, mid = 15.5f + 2.6f * ((y / 4) & 1 ? 1 : -1) * (1 - fabsf(v)) + (y % 4 - 1.5f) * ((y / 4) & 1 ? -.9f : .9f) * (1 - fabsf(v));
        const float wide = 4.2f * (1 - v * v) + .3f, off = fabsf(x - mid);
        const int c = off < wide * .45f ? 7 : off < wide ? 6 : int(clamp(5.5f - (off - wide) * .55f, 0, 5));
        d[y * 16 + x / 2] |= c << (x & 1 ? 0 : 4);
    }
}

Game::Notice write(const Data &d) {
    maple_device_t *dev = nullptr;
    // Zuerst die Karte, auf der schon ein Stand liegt, sonst die erste mit Platz
    bool any = false;
    for (int k = 0; maple_device_t *m = memory(k); ++k) {
        any = true;
        Data old;
        if (read(m, old)) { if (old == d) return Game::WRITTEN; dev = m; break; }
    }
    for (int k = 0; !dev; ++k) {
        maple_device_t *m = memory(k);
        if (!m) return any ? Game::CARD_FULL : Game::NO_CARD;
        if (vmufs_free_blocks(m) >= BLOCKS) dev = m;
    }
    Stored s{{'S', 'P', 'L', 'T'}, 1, d.english, d.mark, d.handling.sense, d.handling.flip, {}};
    static uint8_t picture[512];
    vmu_pkg_t pkg;
    memset(&pkg, 0, sizeof pkg);
    strcpy(pkg.desc_short, "SPALTZEIT");
    snprintf(pkg.desc_long, sizeof pkg.desc_long, d.mark.chapter ? "SPALTZEIT %s %d" : "SPALTZEIT", d.english ? "Chapter" : "Kapitel", d.mark.chapter);
    strcpy(pkg.app_id, "SPALTZEIT");
    pkg.icon_cnt = 1;
    icon(picture, pkg.icon_pal);
    pkg.icon_data = picture;
    pkg.data = reinterpret_cast<const uint8_t *>(&s);
    pkg.data_len = sizeof s;
    uint8_t *raw = nullptr;
    int size = 0;
    if (vmu_pkg_build(&pkg, &raw, &size) < 0 || !raw) return Game::WRITE_FAILED;
    // volle Blöcke, damit nichts Fremdes aus dem Speicher auf die Karte gerät
    uint8_t *whole = static_cast<uint8_t *>(calloc(BLOCKS, BLOCK));
    Game::Notice result = Game::WRITE_FAILED;
    if (whole && size <= BLOCKS * BLOCK) {
        memcpy(whole, raw, size);
        if (vmufs_write(dev, FILE_NAME, whole, BLOCKS * BLOCK, VMUFS_OVERWRITE) >= 0) {
            Data back;                                  // zurücklesen: nur was lesbar ist, gilt als gesichert
            if (read(dev, back) && back == d) result = Game::WRITTEN;
        }
    }
    free(whole);
    free(raw);
    return result;
}

void *work(void *) {
    for (;;) {
        sem_wait(&wake);
        mutex_lock(&guard);
        const bool go = wanted;
        const Data d = next;
        wanted = false;
        mutex_unlock(&guard);
        if (!go) continue;
        const Game::Notice r = write(d);
        printf("[spielstand] Kapitel %d, Karte %d, Abschnitt %d: %s\n", d.mark.chapter, d.mark.act, d.mark.stage, r == Game::WRITTEN ? "gesichert" : r == Game::CARD_FULL ? "Karte voll" : r == Game::NO_CARD ? "keine Karte" : "misslungen");
        mutex_lock(&guard);
        if (!wanted) now = r;
        mutex_unlock(&guard);
    }
    return nullptr;
}
}  // namespace

bool card() { return memory(0); }

bool load(Data &out) {
    for (int k = 0; maple_device_t *m = memory(k); ++k) if (read(m, out)) return true;
    return false;
}

void store(const Data &d) {
    static kthread_t *thread;
    if (!thread) {
        const kthread_attr_t attr{true, 32 * 1024, nullptr, PRIO_DEFAULT + 1, "Spielstand"};
        thread = thd_create_ex(&attr, work, nullptr);
        if (!thread) { now = Game::WRITE_FAILED; return; }
    }
    mutex_lock(&guard);
    next = d;
    wanted = true;
    now = Game::WRITING;
    mutex_unlock(&guard);
    sem_signal(&wake);
}

Game::Notice state() {
    const Game::Notice r = now;
    if (r > Game::WRITING || r == Game::NO_CARD) now = Game::NO_NOTICE;
    return r;
}
}
