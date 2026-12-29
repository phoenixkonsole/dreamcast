// Exceptions without their tables in memory: they lie in SAM.EH on the disc (made by
// tools/unwind.py). This takes the place of the search in libgcc; the entries needed
// last stay, so an exception reads each function on its way once.
#ifdef __DREAMCAST__
#include <kos.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

extern "C" {

struct dwarf_eh_bases { void *tbase, *dbase, *func; };

enum { LARGEST = 384, KEPT = 32, SECTOR = 2048 };
static file_t file = FILEHND_INVALID;
static struct { char magic[4]; unsigned functions, first[510]; } head __attribute__((aligned(32)));
static struct { unsigned start, at; } page[256] __attribute__((aligned(32)));
static unsigned pageNow = ~0u;
static struct Kept { unsigned start, size; union { unsigned align; unsigned char data[LARGEST]; }; } kept[KEPT];
static unsigned next;
unsigned samUnwindReads;

static bool Read(void *to, unsigned at, unsigned size) {
    samUnwindReads++;
    return fs_seek(file, at, SEEK_SET) == (off_t)at && fs_read(file, to, size) == (ssize_t)size;
}

void Sam_UnwindInit(void) {
    file = fs_open("/cd/SAM.EH", O_RDONLY);
    if (file == FILEHND_INVALID || !Read(&head, 0, SECTOR) || memcmp(head.magic, "SAEH", 4)) {
        printf("[SAM] no SAM.EH: the first exception ends the program\n");
        head.functions = 0;
    }
}

// the variables as they are on the disc, for a new start (sam_restart.cpp)
unsigned char *Sam_FirstData(unsigned &at, unsigned &size) {
    extern unsigned char edata[];
    if (!head.functions) return NULL;
    at = head.first[509];
    size = head.first[508];
    if (at + size != (((unsigned)edata + 3) & ~3u)) return NULL;
    unsigned char *data = (unsigned char *)memalign(32, (size + 31) & ~31);
    if (data && !Read(data, head.first[507], size)) { free(data); data = NULL; }
    return data;
}

const void *_Unwind_Find_FDE(void *pc, struct dwarf_eh_bases *bases) {
    const unsigned at = (unsigned)pc;
    Kept *k = NULL;
    for (unsigned i = 0; i < KEPT && !k; ++i)
        if (at - kept[i].start < kept[i].size) k = &kept[i];
    if (!k) {
        const unsigned pages = (head.functions + 255) / 256;
        if (!pages || at < head.first[0]) return NULL;
        unsigned p = 0;
        while (p + 1 < pages && head.first[p + 1] <= at) p++;
        if (p != pageNow) {
            pageNow = ~0u;
            if (!Read(page, SECTOR * (1 + p), SECTOR)) return NULL;
            pageNow = p;
        }
        unsigned low = 0, high = 256;  // unused ones have the largest address
        while (high - low > 1) {
            const unsigned middle = (low + high) / 2;
            if (page[middle].start <= at) low = middle; else high = middle;
        }
        k = &kept[next];
        next = (next + 1) % KEPT;
        k->size = 0;
        if (!Read(k->data, page[low].at, LARGEST)) return NULL;
        k->start = page[low].start;
        memcpy(&k->size, k->data + 4, 4);
        if (at - k->start >= k->size) return NULL;
    }
    bases->tbase = bases->dbase = NULL;
    bases->func = (void *)k->start;
    unsigned cie;
    memcpy(&cie, k->data, 4);
    return k->data + 8 + cie;
}

// what else that part of libgcc has; the start code calls the first two
void __register_frame_info(const void *, void *) {}
void *__deregister_frame_info(const void *) { return NULL; }
void __register_frame_info_bases(const void *, void *, void *, void *) {}
void *__deregister_frame_info_bases(const void *) { return NULL; }
void __register_frame(void *) {}
void __deregister_frame(void *) {}
void __register_frame_table(void *) {}
void __register_frame_info_table(void *, void *) {}
void __register_frame_info_table_bases(void *, void *, void *, void *) {}

}
#endif
