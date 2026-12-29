#include "assets.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <kos/fs.h>
#include <malloc.h>

namespace {
struct Head { char magic[4]; uint32_t files, passing, block, size, most, room; };
struct Entry { char name[24]; uint32_t at, size; };
struct Pack {
    Entry *entry = nullptr;
    uint32_t files = 0, passing = 0, base = 0;
    uint8_t *block = nullptr;           // eigener Speicher, nur von der Disc
    const uint8_t *data = nullptr;
} packs[SHELVES];
// Ein fester Platz für das jeweilige Kapitel, so groß wie das größte. Würde er bei jedem Wechsel
// neu geholt, fände sich nach einigen Kapiteln kein so großes Stück mehr.
uint8_t *room = nullptr;
uint32_t roomSize = 0;

bool readAll(file_t f, uint8_t *to, size_t size, size_t &sofar, size_t total, void (*progress)(float)) {
    while (size) {
        const ssize_t n = fs_read(f, to, size > 131072 ? 131072 : size);
        if (n <= 0) return false;
        to += n; size -= n; sofar += n;
        if (progress) progress(float(sofar) / total);
    }
    return true;
}

bool load(Shelf shelf, Pack &p, file_t f, void (*pass)(const char *, const uint8_t *, size_t), void (*progress)(float)) {
    alignas(32) static uint8_t sector[2048];
    if (fs_read(f, sector, sizeof sector) != sizeof sector || memcmp(sector, "SPP2", 4)) return false;
    Head h;
    memcpy(&h, sector, sizeof h);
    if (!h.files || h.files > 400 || h.passing > h.files) return false;
    const size_t table = h.files * sizeof(Entry);
    p.entry = static_cast<Entry *>(malloc(table));
    if (!p.entry) return false;
    p.files = h.files;
    p.passing = h.passing;
    p.base = h.block;
    if (const uint8_t *all = static_cast<const uint8_t *>(fs_mmap(f))) {      // Romdisk: liegt schon im Speicher
        memcpy(p.entry, all + sizeof h, table);
        for (uint32_t k = 0; k < h.passing; ++k) pass(p.entry[k].name, all + p.entry[k].at, p.entry[k].size);
        p.data = all + h.block;
        return true;
    }
    fs_seek(f, sizeof h, SEEK_SET);
    if (fs_read(f, p.entry, table) != ssize_t(table)) return false;
    const size_t start = (sizeof h + table + 2047) & ~size_t(2047), total = h.block + h.size - start;
    size_t sofar = 0;
    fs_seek(f, start, SEEK_SET);
    uint8_t *buffer = static_cast<uint8_t *>(memalign(32, h.most + 32));
    bool ok = buffer;
    for (uint32_t k = 0; ok && k < h.passing; ++k) {
        const uint32_t next = k + 1 < h.files ? p.entry[k + 1].at : h.block, length = next - p.entry[k].at;
        ok = length <= h.most && readAll(f, buffer, length, sofar, total, progress);
        if (ok) pass(p.entry[k].name, buffer, p.entry[k].size);
    }
    free(buffer);
    if (!ok) return false;
    if (h.room) {
        room = static_cast<uint8_t *>(memalign(32, h.room + 32));
        roomSize = room ? h.room : 0;
    }
    if (shelf == CHAPTER && h.size <= roomSize) p.block = room;
    else p.block = static_cast<uint8_t *>(memalign(32, h.size + 32));
    p.data = p.block;
    return p.block && readAll(f, p.block, h.size, sofar, total, progress);
}
void release(Pack &p) {
    free(p.entry);
    if (p.block != room) free(p.block);
    p = Pack{};
}
}  // namespace

const uint8_t *asset(const char *name, size_t &size) {
    for (int s = SHELVES - 1; s >= 0; --s) for (uint32_t k = packs[s].passing; k < packs[s].files; ++k)
        if (!strcmp(packs[s].entry[k].name, name)) {
            size = packs[s].entry[k].size;
            return packs[s].data + packs[s].entry[k].at - packs[s].base;
        }
    return nullptr;
}

bool openPack(Shelf shelf, const char *name, void (*pass)(const char *, const uint8_t *, size_t), void (*progress)(float)) {
    Pack &p = packs[shelf];
    release(p);
    for (const char *root : {"/rd", "/cd"}) {
        char path[40];
        snprintf(path, sizeof path, "%s/%s.pak", root, name);
        for (int again = 0; again < 3; ++again) {      // Lesefehler: noch einmal ansetzen
            file_t f = fs_open(path, O_RDONLY);
            if (f == FILEHND_INVALID) break;
            const bool ok = load(shelf, p, f, pass, progress);
            fs_close(f);
            if (ok) return true;
            release(p);
        }
    }
    printf("[spaltzeit] Paket %s fehlt oder ist beschädigt\n", name);
    return false;
}
