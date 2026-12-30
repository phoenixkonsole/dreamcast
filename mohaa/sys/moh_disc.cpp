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

// The directory at the end of an archive, while the game loads: otherwise every file
// costs a way there and back, 1100 for the mission.
static struct { int file; long at, size; char *data; } directory = {-1, 0, 0, nullptr};
static bool directoryDone;

DiscUse discUse;
static struct { int jumps, kb, ms, longest; } uses[DISC_USES];
#ifdef __DREAMCAST__
#include <kos.h>
#include "../../dc/sys/dc_crash.h"
static constexpr long kReading = -99;
static mutex_t lock = MUTEX_INITIALIZER;
static struct { int fd; long at, bytes, got; } latest = {-1, 0, 0, 0};
const char *discLast() {
    static char text[96];
    const char *name = latest.fd < 0 ? "nothing" : "streams.dat";     // moh_stream.cpp opens that one
    for (int i = 0; i < count; ++i) if (files[i].fd == latest.fd) name = strrchr(files[i].path, '/') ? strrchr(files[i].path, '/') + 1 : files[i].path;
    if (latest.got == kReading) snprintf(text, sizeof(text), "%s %ld+%ld: reading", name, latest.at, latest.bytes);
    else snprintf(text, sizeof(text), "%s %ld+%ld: %ld", name, latest.at, latest.bytes, latest.got);
    return text;
}
long discPull(int fd, long at, void *to, long bytes, DiscUse use) {
    static int last = -1;
    static long end;
    const uint64_t began = timer_ms_gettime64();        // with the wait for the other thread
    mutex_lock(&lock);
    const bool jump = last != fd || end != at;
#ifdef MOH_DISC
    thd_sleep((jump ? 150 : 1) + bytes / 1024);
#endif
    latest = {fd, at, bytes, kReading};
    long got;
    // A drive fails now and then. Voices and music do without the piece, the rest is asked for again, for 5 s.
    for (int attempt = 1;; ++attempt) {
        got = lseek(fd, at, SEEK_SET) == at ? read(fd, to, bytes) : -1;
#ifdef MOH_BADDISC                                  // every so many readings fail, to try this
        static int readings;
        if (++readings % MOH_BADDISC < 2) got = -1;
#endif
        latest.got = got;
        if (got >= 0) break;
        printf("[disc] reading failed, attempt %d: %s\n", attempt, discLast());
        if (use == DISC_STREAMS && attempt == 2) break;
        if (attempt == 20) DC_CrashText("The disc cannot be read. Is it clean, or the\nmemory card of the GDEMU in order?");
        lseek(fd, 0, SEEK_SET);                     // KallistiOS ends its own reading ahead
        thd_sleep(attempt * 25);
    }
    last = fd;
    end = at + ((got + 2047) & ~2047l);
    mutex_unlock(&lock);
    const int ms = int(timer_ms_gettime64() - began);
    auto &u = uses[use];
    u.jumps += jump; u.kb += got > 0 ? got / 1024 : 0; u.ms += ms;
    if (ms > u.longest) u.longest = ms;
    return got;
}
#else
long discPull(int fd, long at, void *to, long bytes, DiscUse use) {        // MOH_DISCLOG: every reading
    static FILE *log = getenv("MOH_DISCLOG") ? fopen(getenv("MOH_DISCLOG"), "w") : nullptr;
    if (log) { fprintf(log, "%d %ld %ld %d\n", fd, at, bytes, use); fflush(log); }
    return lseek(fd, at, SEEK_SET) == at ? read(fd, to, bytes) : -1;
}
#endif
void discLog(const char *when) {
    static const char *const names[] = {"files", "movements", "voices and music", "movements ahead"};
    printf("[disc] %s:", when);
    for (int i = 0; i < DISC_USES; ++i) printf(" %s %d jumps %d KB %d ms, longest %d;", names[i], uses[i].jumps, uses[i].kb, uses[i].ms, uses[i].longest);
    printf("\n");
    memset(uses, 0, sizeof(uses));
}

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
static void settle();
size_t discRead(Disc &disc, void *to, size_t bytes) {
    settle();
    size_t done = 0;
    if (disc.at + long(bytes) > disc.size) bytes = disc.at < disc.size ? disc.size - disc.at : 0;
    while (done < bytes) {
        if (disc.file == directory.file && disc.at >= directory.at) {
            memcpy(static_cast<char *>(to) + done, directory.data + (disc.at - directory.at), bytes - done);
            disc.at += bytes - done;
            return bytes;
        }
        if (pieceFile != disc.file || disc.at < pieceAt || disc.at >= pieceAt + pieceSize) {
            long at = disc.at & ~2047l;
            pieceFile = -1;
            pieceSize = discPull(files[disc.file].fd, at, piece, discUse == DISC_ANIMS && long(bytes - done) + 4096 < kPiece ? (disc.at - at + long(bytes - done) + 2047) & ~2047l : kPiece, discUse);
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

bool discThread;
static struct { volatile bool asked; int file; long at, size; } ahead;
static void settle() {
#ifdef __DREAMCAST__
    while (ahead.asked) thd_sleep(1);
#endif
}
bool discAhead(const Disc &disc, long at, size_t bytes) {
    if (!discThread || ahead.asked) return false;
    const long from = at & ~2047l;
    ahead.file = disc.file;
    ahead.at = from;
    ahead.size = (at + long(bytes) - from + 2047) & ~2047l;
    if (ahead.size > kPiece) return false;
    pieceFile = -1;
    ahead.asked = true;
    return true;
}
bool discHas(const Disc &disc, long at, size_t bytes) {
    return !ahead.asked && pieceFile == disc.file && at >= pieceAt && at + long(bytes) <= pieceAt + pieceSize;
}
void discServe() {
    if (!ahead.asked) return;
    pieceSize = discPull(files[ahead.file].fd, ahead.at, piece, ahead.size, DISC_AHEAD);
    pieceAt = ahead.at;
    pieceFile = pieceSize > 0 ? ahead.file : -1;
    ahead.asked = false;
}

static void keepDirectory(Disc disc) {
    unsigned char end[22];                              // the last record: no comment behind it
    if (directoryDone || directory.data || disc.size < 22) return;
    disc.at = disc.size - 22;
    if (discRead(disc, end, 22) != 22 || memcmp(end, "PK\5\6", 4)) return;
    const long at = end[16] | end[17] << 8 | end[18] << 16 | long(end[19]) << 24, size = disc.size - at;
    if (at < 0 || size <= 0 || size > 256 * 1024) return;
    char *data = static_cast<char *>(malloc(size));
    disc.at = at;
    if (!data || discRead(disc, data, size) != size_t(size)) { free(data); return; }
    directory = {disc.file, at, size, data};
}
void discLoaded() {
    free(directory.data);
    directory = {-1, 0, 0, nullptr};
    directoryDone = true;
}

// the same for the archives (qcommon/ioapi.c)
extern "C" void fill_fopen_filefunc(zlib_filefunc_def *def) {
    def->zopen_file = [](voidpf, const char *path, int) -> voidpf {
        Disc disc;
        if (!path || !discOpen(disc, path)) return nullptr;
        keepDirectory(disc);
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
