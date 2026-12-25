// Reading from the archive on the disc. Some buffers in front of the drive, always
// filled from a whole sector on, so the small files next to each other come with one
// access. More than one: the level is read piece by piece between other files.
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
enum { SECTOR = 2048, BUFFER = 32 * 1024, BUFFERS = 3 };
static struct Buffer {
    unsigned char *data;
    long at, size;
} buffers[BUFFERS];  // the one used last comes first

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
        for (int i = 0; i < BUFFERS; ++i) {
            buffers[i].size = 0;
            if (!buffers[i].data) buffers[i].data = (unsigned char *)memalign(32, BUFFER);
        }
    }
    if (!fileName) return false;
    unsigned char *out = (unsigned char *)to;
    while (size > 0) {
        int which = 0;
        while (which < BUFFERS && !(at >= buffers[which].at && at < buffers[which].at + buffers[which].size)) ++which;
        const bool found = which < BUFFERS;
        if (!found) which = BUFFERS - 1;
        const Buffer b = buffers[which];
        if (found) {
            memmove(buffers + 1, buffers, which * sizeof(Buffer));
            buffers[0] = b;
            const long in = at - b.at;
            long n = b.size - in < size ? b.size - in : size;
            memcpy(out, b.data + in, n);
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
        memmove(buffers + 1, buffers, which * sizeof(Buffer));
        buffers[0] = b;
        buffers[0].at = at & ~(SECTOR - 1);
        buffers[0].size = Raw(b.data, buffers[0].at, BUFFER);
        if (buffers[0].size <= at - buffers[0].at) { buffers[0].size = 0; return false; }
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
    { static FILE *t = fopen("/tmp/claude-0/s/405857338981/scratchpad/acc.txt","w"); if (strstr(name,"SAM.GRO")) fprintf(t,"%ld %ld\n",at,size); fflush(t); }
    samDiscReads++;
    samDiscBytes += size;
    return file && fseek(file, at, SEEK_SET) == 0 && fread(to, 1, size, file) == (size_t)size;
}

#endif
