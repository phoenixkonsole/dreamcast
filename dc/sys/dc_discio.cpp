// Disc reads in large aligned blocks.
//
// The file system (OpenOSFile) and minizip open files with DC_fopen. Files on
// /cd opened read-only get a stdio stream whose reads are served from a small
// shared cache of 32 KB blocks.
//
// Why: idFile and minizip read through newlib stdio in 1 KB pieces, often
// after a seek. KOS' iso9660 driver then sends one GD-ROM command per sector,
// which gives about 120 KB/s in Flycast. A read of whole sectors into a
// 32 byte aligned buffer becomes a single multi-sector DMA transfer instead.
// Files on an ISO 9660 disc start on a sector boundary, so a block at a
// multiple of 32 KB in the file is also sector aligned on the disc.

//
// scripts/disc_index.py puts an index of all files (hash of the path, first
// sector, size) on the disc. With it opening a file, or finding that it does
// not exist, needs no directory search on the disc, and blocks are read by
// sector without KOS' file system. Without the index everything goes through
// KOS.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1  // fopencookie
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dc/cdrom.h>

#include "dc_discio.h"

#ifdef DC_FRAMESTATS       // for the report of slow pictures in dc_world.cpp
#include <arch/timer.h>
volatile unsigned DC_readUs;
unsigned DC_numOpened;
DcOpened DC_opened[DC_OPENED];

void DC_NoteOpened(const char *name, int offset) {
    DcOpened &o = DC_opened[DC_numOpened++ % DC_OPENED];
    o.at = (unsigned)timer_us_gettime64();
    snprintf(o.name, sizeof(o.name), offset < 0 ? "%s" : "%s at %d", name, offset);
}
#endif

namespace {

const int BLOCK = 32 * 1024;
const int NUM_BLOCKS = 4;  // shared by all open files: 128 KB

struct DiscFile {
    FILE *fp;
    DiscFile *next;
    int fd;        // -1: read by sector
    unsigned lba;
    unsigned id;  // cache key: the same for every open of one path
    long size;
    long pos;
};

// A cached region of a file. It starts on a sector boundary; its length
// depends on the access: small random reads fetch little, sequential reads
// fetch a whole block.
struct Block {
    unsigned file;  // 0 = empty
    long start;
    int length;
    unsigned lastUse;
    unsigned char *data;  // 32 byte aligned, BLOCK bytes
};

const int SECTOR = 2048;

struct IndexEntry {
    unsigned hash, lba, size;
};
IndexEntry *fileIndex;
unsigned indexCount;
bool indexTried;
const unsigned INDEX_ID = 0x80000000u;  // cache keys of indexed files

void loadIndex() {
    indexTried = true;
    FILE *f = fopen("/cd/DCFILES.IDX", "rb");
    if (!f) return;
    char magic[4];
    unsigned count;
    if (fread(magic, 4, 1, f) == 1 && fread(&count, 4, 1, f) == 1 &&
        memcmp(magic, "DCX1", 4) == 0 && count > 0 && count < 100000) {
        fileIndex = static_cast<IndexEntry *>(malloc(count * sizeof(IndexEntry)));
        if (fileIndex && fread(fileIndex, sizeof(IndexEntry), count, f) == count) {
            indexCount = count;
        } else {
            free(fileIndex);
            fileIndex = nullptr;
        }
    }
    fclose(f);
    printf("[DC] disc index: %u files\n", indexCount);
}

// Reads by sector use CD streams: KOS sees the end of a plain read command
// only at the next vertical blank, that of a stream request at once. A
// sequential reader keeps its stream, so the drive can read ahead.
unsigned streamNext;  // next sector
unsigned streamLeft;  // sectors, 0: no stream

void stopStream() {
    if (streamLeft) cdrom_stream_stop(false);
    streamLeft = 0;
}

// the sound thread reads as well
mutex_t driveMutex = MUTEX_INITIALIZER;

#ifdef DC_FRAMESTATS
struct ReadTimer {
    const uint64_t begin = timer_us_gettime64();
    ~ReadTimer() { DC_readUs += (unsigned)(timer_us_gettime64() - begin); }
};
#endif

bool readSectors(void *buffer, unsigned lba, unsigned count, unsigned ahead) {
#ifdef DC_FRAMESTATS
    ReadTimer timed;
#endif
    mutex_lock_scoped(&driveMutex);
    if (streamLeft < count || streamNext != lba) {
        stopStream();
        if (cdrom_stream_start(lba + 150, ahead, true) == ERR_OK) {
            streamNext = lba;
            streamLeft = ahead;
        }
    }
    if (streamLeft) {
        if (cdrom_stream_request(buffer, count * SECTOR, true) == ERR_OK) {
            streamNext += count;
            streamLeft -= count;
            if (!streamLeft) cdrom_stream_stop(false);
            return true;
        }
        stopStream();
    }
    for (int tries = 0; tries < 3; ++tries) {
        if (cdrom_read_sectors_ex(buffer, lba + 150, count, true) == ERR_OK) return true;
    }
    return false;
}

// path is relative to /cd/
const IndexEntry *findInIndex(const char *path) {
    unsigned hash = 0x811c9dc5u;
    char last = '/';
    for (; *path; ++path) {
        char c = *path == '\\' ? '/' : *path;
        if (c == '/' && last == '/') continue;
        last = c;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        hash = (hash ^ static_cast<unsigned char>(c)) * 0x01000193u;
    }
    unsigned lo = 0, hi = indexCount;
    while (lo < hi) {
        const unsigned mid = (lo + hi) / 2;
        if (fileIndex[mid].hash < hash) lo = mid + 1;
        else hi = mid;
    }
    return lo < indexCount && fileIndex[lo].hash == hash ? &fileIndex[lo] : nullptr;
}
const int MIN_READ = 2 * SECTOR;

Block blocks[NUM_BLOCKS];
unsigned char *blockMemory;
DiscFile *openFiles;
unsigned nextFileId = 1;

// minizip reopens the pk4 for every file it reads, so the cached blocks
// belong to the path and stay valid after close (the disc is read-only)
struct PathId {
    char *path;
    unsigned id;
    PathId *next;
};
PathId *pathIds;

unsigned idForPath(const char *path) {
    for (PathId *p = pathIds; p; p = p->next) {
        if (strcmp(p->path, path) == 0) return p->id;
    }
    PathId *p = new PathId{strdup(path), nextFileId++, pathIds};
    pathIds = p;
    return p->id;
}
unsigned useCounter;
DcDiscStats stats;

bool initCache() {
    if (blockMemory) return true;
    void *mem = nullptr;
    if (posix_memalign(&mem, 32, BLOCK * NUM_BLOCKS) != 0) return false;
    blockMemory = static_cast<unsigned char *>(mem);
    for (int i = 0; i < NUM_BLOCKS; ++i) blocks[i].data = blockMemory + i * BLOCK;
    return true;
}

Block *getBlock(DiscFile *f, long pos, size_t wanted) {
    Block *victim = &blocks[0];
    bool sequential = false;
    const long start = pos & ~long(SECTOR - 1);
    for (Block &b : blocks) {
        if (b.file == f->id && pos >= b.start && pos < b.start + b.length) {
            b.lastUse = ++useCounter;
            return &b;
        }
        if (b.file == f->id && b.start + b.length == start) sequential = true;
        if (b.file == 0 || b.lastUse < victim->lastUse) victim = &b;
    }
    long want = sequential ? BLOCK : (pos - start) + long(wanted);
    want = (want + SECTOR - 1) & ~long(SECTOR - 1);
    if (want < MIN_READ) want = MIN_READ;
    if (want > BLOCK) want = BLOCK;
    if (want > f->size - start) want = f->size - start;
    if (want <= 0) return nullptr;
    victim->file = 0;
    int got = 0;
    if (f->fd < 0) {
        const unsigned lba = f->lba + start / SECTOR;
        const unsigned count = (want + SECTOR - 1) / SECTOR;
        const unsigned ahead = sequential ? (f->size - start + SECTOR - 1) / SECTOR : count;
        if (readSectors(victim->data, lba, count, ahead)) got = want;
    }
    else if (lseek(f->fd, start, SEEK_SET) != start) return nullptr;
    // KOS reads 32 byte aligned buffers through a CD stream and fetches a
    // rest of less than 32 bytes with a 32 byte stream request, which in
    // Flycast never completes when the stream has exactly 32 bytes left
    // (a 2036 byte file hung). So read the multiple of 32 first, then move
    // the position away and back, which ends the stream, and the rest comes
    // from KOS' sector cache.
    const long body = f->fd < 0 ? 0 : want & ~31L;
    while (got < body) {
        const ssize_t n = read(f->fd, victim->data + got, body - got);
        if (n <= 0) break;
        got += n;
    }
    if (f->fd >= 0 && got == body && want > body) {
        lseek(f->fd, start + got + 1, SEEK_SET);
        lseek(f->fd, start + got, SEEK_SET);
        while (got < want) {
            const ssize_t n = read(f->fd, victim->data + got, want - got);
            if (n <= 0) break;
            got += n;
        }
    }
    if (got <= 0) return nullptr;
    stats.blockReads++;
    stats.bytesRead += got;
    victim->file = f->id;
    victim->start = start;
    victim->length = got;
    victim->lastUse = ++useCounter;
    return victim;
}

ssize_t readFn(void *cookie, char *out, size_t n) {
    DiscFile *f = static_cast<DiscFile *>(cookie);
    size_t done = 0;
    while (done < n && f->pos < f->size) {
        Block *b = getBlock(f, f->pos, n - done);
        if (!b) {
            if (done == 0) {
                errno = EIO;
                return -1;
            }
            break;
        }
        const long inBlock = f->pos - b->start;
        size_t chunk = b->length - inBlock;
        if (chunk > n - done) chunk = n - done;
        memcpy(out + done, b->data + inBlock, chunk);
        done += chunk;
        f->pos += chunk;
    }
    stats.bytesServed += done;
    return done;
}

int seekFn(void *cookie, off_t *offset, int whence) {
    DiscFile *f = static_cast<DiscFile *>(cookie);
    long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? f->pos : f->size;
    const long target = base + *offset;
    if (target < 0) {
        errno = EINVAL;
        return -1;
    }
    f->pos = target;
    *offset = target;
    return 0;
}

int closeFn(void *cookie) {
    DiscFile *f = static_cast<DiscFile *>(cookie);
    for (DiscFile **link = &openFiles; *link; link = &(*link)->next) {
        if (*link == f) {
            *link = f->next;
            break;
        }
    }
    if (f->fd >= 0) close(f->fd);
    else {
        mutex_lock_scoped(&driveMutex);
        if (streamLeft && streamNext >= f->lba && streamNext < f->lba + (f->size + SECTOR - 1) / SECTOR) stopStream();
    }
    delete f;
    return 0;
}

bool readOnly(const char *mode) {
    return mode[0] == 'r' && !strchr(mode, '+');
}

}  // namespace

extern "C" FILE *DC_fopen(const char *path, const char *mode) {
    if (!path || !mode || strncmp(path, "/cd/", 4) != 0 || !readOnly(mode) || !initCache()) {
        return fopen(path, mode);
    }
    if (!indexTried) loadIndex();
    int fd = -1;
    unsigned lba = 0, id;
    long size = -1;
    if (fileIndex) {
        const IndexEntry *entry = findInIndex(path + 4);
        if (!entry) {
            errno = ENOENT;
            return nullptr;
        }
        lba = entry->lba;
        size = entry->size;
        id = INDEX_ID + (entry - fileIndex);
    } else {
        fd = open(path, O_RDONLY);
        if (fd < 0) return nullptr;
        struct stat st;
        if (fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) {
            close(fd);
            errno = EISDIR;
            return nullptr;
        }
        size = lseek(fd, 0, SEEK_END);
        if (size < 0) {
            close(fd);
            return fopen(path, mode);
        }
        id = idForPath(path);
    }
    DiscFile *f = new DiscFile{nullptr, nullptr, fd, lba, id, size, 0};
    cookie_io_functions_t io = {readFn, nullptr, seekFn, closeFn};
    FILE *fp = fopencookie(f, "r", io);
    if (!fp) {
        if (fd >= 0) close(fd);
        delete f;
        return nullptr;
    }
    // the cache already buffers, a stdio buffer would only copy twice
    setvbuf(fp, nullptr, _IONBF, 0);
    f->fp = fp;
    f->next = openFiles;
    openFiles = f;
    stats.filesOpened++;
#ifdef DC_FRAMESTATS
    DC_NoteOpened(path + 4, -1);
#endif
    return fp;
}

bool DC_FileSectors(const char *path, unsigned *lba, unsigned *size) {
    if (strncmp(path, "/cd/", 4) != 0) return false;
    if (!indexTried) loadIndex();
    const IndexEntry *entry = fileIndex ? findInIndex(path + 4) : nullptr;
    if (!entry) return false;
    *lba = entry->lba;
    *size = entry->size;
    return true;
}

bool DC_ReadSectors(void *buffer, unsigned lba, unsigned count) {
    return readSectors(buffer, lba, count, count);
}

void DC_ReleaseDisc() {
    mutex_lock_scoped(&driveMutex);
    stopStream();
}

int DC_FileDescriptor(FILE *fp) {
    // streams from fopencookie have no file number of their own
    for (DiscFile *f = openFiles; f; f = f->next) {
        if (f->fp == fp) return f->fd;
    }
    return fileno(fp);
}

DcDiscStats DC_DiscStats() {
    return stats;
}
