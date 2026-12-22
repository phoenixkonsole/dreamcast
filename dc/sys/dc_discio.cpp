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

#include "dc_discio.h"

namespace {

const int BLOCK = 32 * 1024;
const int NUM_BLOCKS = 4;  // shared by all open files: 128 KB

struct DiscFile {
    FILE *fp;
    DiscFile *next;
    int fd;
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
    if (want <= 0 || lseek(f->fd, start, SEEK_SET) != start) return nullptr;
    victim->file = 0;
    int got = 0;
    // KOS reads 32 byte aligned buffers through a CD stream and fetches a
    // rest of less than 32 bytes with a 32 byte stream request, which in
    // Flycast never completes when the stream has exactly 32 bytes left
    // (a 2036 byte file hung). So read the multiple of 32 first, then move
    // the position away and back, which ends the stream, and the rest comes
    // from KOS' sector cache.
    const long body = want & ~31L;
    while (got < body) {
        const ssize_t n = read(f->fd, victim->data + got, body - got);
        if (n <= 0) break;
        got += n;
    }
    if (got == body && want > body) {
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
    close(f->fd);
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
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return nullptr;
    struct stat st;
    long size = -1;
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
    DiscFile *f = new DiscFile{nullptr, nullptr, fd, idForPath(path), size, 0};
    cookie_io_functions_t io = {readFn, nullptr, seekFn, closeFn};
    FILE *fp = fopencookie(f, "r", io);
    if (!fp) {
        close(fd);
        delete f;
        return nullptr;
    }
    // the cache already buffers, a stdio buffer would only copy twice
    setvbuf(fp, nullptr, _IONBF, 0);
    f->fp = fp;
    f->next = openFiles;
    openFiles = f;
    stats.filesOpened++;
    return fp;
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
