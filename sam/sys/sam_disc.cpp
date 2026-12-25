// Reading from the archive on the disc. One buffer in front of the drive, always
// filled from a whole sector on, so the small files next to each other come with one access.
#ifdef __DREAMCAST__
#include <kos.h>
#include <malloc.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned samDiscReads, samDiscBytes, samDiscMs;  // for the status line

#ifdef __DREAMCAST__

static file_t file = FILEHND_INVALID;
static const char *fileName;
static unsigned char *buffer;
static long bufferAt, bufferSize;
enum { SECTOR = 2048, BUFFER = 32 * 1024 };

static long Raw(void *to, long at, long size) {
    samDiscReads++;
    samDiscBytes += size;
    const uint64_t start = timer_ms_gettime64();
    long n = -1;
    if (fs_tell(file) == at || fs_seek(file, at, SEEK_SET) == at) n = fs_read(file, to, size);
    samDiscMs += (unsigned)(timer_ms_gettime64() - start);
    return n;
}

bool Sam_ReadArchive(const char *name, long at, void *to, long size) {
    if (name != fileName) {
        if (file != FILEHND_INVALID) fs_close(file);
        file = fs_open(name, O_RDONLY);
        fileName = file == FILEHND_INVALID ? NULL : name;
        bufferSize = 0;
        if (!buffer) buffer = (unsigned char *)memalign(32, BUFFER);
    }
    if (!fileName) return false;
    unsigned char *out = (unsigned char *)to;
    while (size > 0) {
        long in = at - bufferAt;
        if (in >= 0 && in < bufferSize) {
            long n = bufferSize - in < size ? bufferSize - in : size;
            memcpy(out, buffer + in, n);
            out += n, at += n, size -= n;
            continue;
        }
        // whole sectors straight to their place
        if (at % SECTOR == 0 && ((size_t)out & 31) == 0 && size >= BUFFER) {
            long n = size & ~(SECTOR - 1);
            if (Raw(out, at, n) != n) return false;
            out += n, at += n, size -= n;
            continue;
        }
        bufferAt = at & ~(SECTOR - 1);
        bufferSize = Raw(buffer, bufferAt, BUFFER);
        if (bufferSize <= at - bufferAt) { bufferSize = 0; return false; }
    }
    return true;
}

#else

bool Sam_ReadArchive(const char *name, long at, void *to, long size) {
    static FILE *file;
    static const char *fileName;
    if (name != fileName) {
        if (file) fclose(file);
        file = fopen(name, "rb");
        fileName = file ? name : NULL;
    }
    samDiscReads++;
    samDiscBytes += size;
    return file && fseek(file, at, SEEK_SET) == 0 && fread(to, 1, size, file) == (size_t)size;
}

#endif
