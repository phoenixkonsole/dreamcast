// GPL 2 or later, like the engine.
#include "moh_disc.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
extern "C" {
#include "zlib.h"
#include "../../engine/mohaa/code/qcommon/ioapi.h"
}

static constexpr long kPiece = 64 * 1024;
alignas(32) static char piece[kPiece];
static int pieceFile = -1;
static long pieceAt, pieceSize;
static struct { char path[128]; int fd; long size; } files[24];
static int count;

bool discOpen(Disc &disc, const char *path) {
    int i = 0;
    while (i < count && strcmp(files[i].path, path)) ++i;
    if (i == count) {
        if (count == 24 || strlen(path) >= sizeof(files[0].path)) { printf("[moh] Error: too many files or too long a path: %s\n", path); return false; }
        int fd = open(path, O_RDONLY);
        if (fd < 0) return false;
        strcpy(files[i].path, path);
        files[i].fd = fd;
        files[i].size = lseek(fd, 0, SEEK_END);
        ++count;
    }
    disc = {i, 0, files[i].size};
    return true;
}
size_t discRead(Disc &disc, void *to, size_t bytes) {
    size_t done = 0;
    if (disc.at + long(bytes) > disc.size) bytes = disc.at < disc.size ? disc.size - disc.at : 0;
    while (done < bytes) {
        if (pieceFile != disc.file || disc.at < pieceAt || disc.at >= pieceAt + pieceSize) {
            long at = disc.at & ~2047l;
            pieceFile = -1;
            if (lseek(files[disc.file].fd, at, SEEK_SET) != at) break;
            pieceSize = read(files[disc.file].fd, piece, kPiece);
            if (pieceSize <= disc.at - at) { pieceSize = 0; break; }
            pieceFile = disc.file;
            pieceAt = at;
        }
        size_t part = pieceAt + pieceSize - disc.at;
        if (part > bytes - done) part = bytes - done;
        memcpy(static_cast<char *>(to) + done, piece + (disc.at - pieceAt), part);
        disc.at += part;
        done += part;
    }
    return done;
}

// the same for the archives (qcommon/ioapi.c)
extern "C" void fill_fopen_filefunc(zlib_filefunc_def *def) {
    def->zopen_file = [](voidpf, const char *path, int) -> voidpf {
        Disc disc;
        if (!path || !discOpen(disc, path)) return nullptr;
        return new Disc(disc);
    };
    def->zread_file = [](voidpf, voidpf f, void *to, uLong bytes) -> uLong { return discRead(*static_cast<Disc *>(f), to, bytes); };
    def->zwrite_file = [](voidpf, voidpf, const void *, uLong) -> uLong { return 0; };
    def->ztell_file = [](voidpf, voidpf f) -> long { return static_cast<Disc *>(f)->at; };
    def->zseek_file = [](voidpf, voidpf f, uLong at, int from) -> long {
        Disc &disc = *static_cast<Disc *>(f);
        disc.at = long(at) + (from == ZLIB_FILEFUNC_SEEK_CUR ? disc.at : from == ZLIB_FILEFUNC_SEEK_END ? disc.size : 0);
        return 0;
    };
    def->zclose_file = [](voidpf, voidpf f) -> int { delete static_cast<Disc *>(f); return 0; };
    def->zerror_file = [](voidpf, voidpf) -> int { return 0; };
    def->opaque = nullptr;
}
