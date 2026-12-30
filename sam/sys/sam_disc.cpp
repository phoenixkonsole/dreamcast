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

static unsigned char *memory;  // of all of them

// 96 KB for something else until the next reading
unsigned char *Sam_DiscMemory(void) {
    for (int i = 0; i < BUFFERS; ++i) buffers[i].size = 0;
    return memory;
}

// A burnt disc in an old drive: what cannot be read at once often can a little later.
// All reading of the system goes through these two (--wrap in the Makefile).
static bool plain;       // without the mode in which the drive goes on by itself
unsigned samDiscAgain;   // how often something had to be read again

// SAM_DISC_FAIL=9 lets every ninth access fail, 1 all of them, to try this out
static bool Fails(void) {
    static unsigned count;
    static const char *const every = getenv("SAM_DISC_FAIL");
    return every && ++count % (atoi(every) > 0 ? atoi(every) : 1) == 0;
}

extern "C" {
int __real_cdrom_read_sectors_ex(void *buffer, uint32_t sector, size_t count, bool dma);
int __real_cdrom_stream_start(int sector, int count, bool dma);

int __wrap_cdrom_read_sectors_ex(void *buffer, uint32_t sector, size_t count, bool dma) {
    int error = ERR_SYS;
    for (int i = 0; i < 6; ++i) {
        if (i) {
            if (irq_inside_int()) break;
            samDiscAgain++;
            printf("[SAM] disc: sector %u, error %d, again\n", (unsigned)sector, error);
            thd_sleep(25 << i);
        }
        error = i < 5 && samDiscReads && Fails() ? ERR_SYS : __real_cdrom_read_sectors_ex(buffer, sector, count, dma && i < 4);
        if (error == ERR_OK) break;
    }
    return error;
}

int __wrap_cdrom_stream_start(int sector, int count, bool dma) {
    return plain ? ERR_SYS : __real_cdrom_stream_start(sector, count, dma);
}
}

extern void Sam_Stopped(const char *message);
extern void Sam_WaitPicture(void);

// Before anything else: is the disc there? The drive may still be busy after the start.
void Sam_WaitForDisc(void) {
    static unsigned char first[SECTOR] __attribute__((aligned(32)));
    for (int i = 0; i < 40; ++i) {
        const file_t f = fs_open("/cd/SAM.EH", O_RDONLY);
        const bool there = f != FILEHND_INVALID && fs_read(f, first, sizeof(first)) > 0;
        if (f != FILEHND_INVALID) fs_close(f);
        if (there) return;
        printf("[SAM] disc: not there yet\n");
        if (i == 2) Sam_WaitPicture();
        thd_sleep(250);
    }
    Sam_Stopped("The disc cannot be read. Clean it, or burn it\nagain at a lower speed.");
}

static long Raw(void *to, long at, long size) {
    samDiscReads++;
    samDiscBytes += size;
    const uint64_t start = timer_ms_gettime64();
    long n = -1;
    // SAM_DISC=1 makes an emulator as slow as a real drive: 150 ms to another place, 1 MB a second
    static const bool slow = getenv("SAM_DISC") != NULL;
    if (slow) thd_sleep((fs_tell(file) == at ? 1 : 150) + size / 1024);
    for (int i = 0; i < 6 && n < 0; ++i) {
        if (i) {                    // opened anew, so nothing is left of what went wrong
            samDiscAgain++;
            printf("[SAM] disc: %ld bytes at %ld, again\n", size, at);
            plain = true;
            fs_close(file);
            thd_sleep(100 * i);
            file = fs_open(fileName, O_RDONLY);
            if (file == FILEHND_INVALID) continue;
        }
        if (!Fails() && (fs_tell(file) == at || fs_seek(file, at, SEEK_SET) == at)) n = fs_read(file, to, size);
    }
    plain = false;
    // going on with holes in the data would only end in something nobody understands
    if (n < 0) Sam_Stopped("The disc cannot be read. Clean it, or burn it\nagain at a lower speed.");
    samDiscMs += (unsigned)(timer_ms_gettime64() - start);
    return n;
}

bool Sam_ReadArchive(const char *name, long at, void *to, long size) {
    if (name != fileName) {
        if (file != FILEHND_INVALID) fs_close(file);
        file = fs_open(name, O_RDONLY);
        fileName = file == FILEHND_INVALID ? NULL : name;
        if (!memory) memory = (unsigned char *)memalign(32, BUFFERS * BUFFER);
        for (int i = 0; i < BUFFERS; ++i) buffers[i].size = 0, buffers[i].data = memory + i * BUFFER;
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
    samDiscReads++;
    samDiscBytes += size;
    return file && fseek(file, at, SEEK_SET) == 0 && fread(to, 1, size, file) == (size_t)size;
}

#endif
