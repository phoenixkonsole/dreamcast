// Disc reads in large aligned blocks, see dc_discio.cpp.
#ifndef DC_DISCIO_H
#define DC_DISCIO_H

#include <stdio.h>

struct DcDiscStats {
    unsigned filesOpened;
    unsigned blockReads;
    unsigned long long bytesRead;    // from the disc
    unsigned long long bytesServed;  // to the engine
};

#ifdef __cplusplus
extern "C" {
#endif
// fopen for the engine: read-only files on /cd go through the block cache
FILE *DC_fopen(const char *path, const char *mode);
#ifdef __cplusplus
}

// file number for fstat, also for streams on the block cache
int DC_FileDescriptor(FILE *fp);
// where a file of the disc index lies; false: not there or no index
bool DC_FileSectors(const char *path, unsigned *lba, unsigned *size);
// for other threads than the engine's: whole sectors, buffer 32 byte aligned
bool DC_ReadSectors(void *buffer, unsigned lba, unsigned count);
// before using KOS' file system on /cd: ends a stream that is kept open
void DC_ReleaseDisc();
DcDiscStats DC_DiscStats();
#endif

#if defined(DC_FRAMESTATS) && defined(__cplusplus)  // what was opened last, for the report of slow pictures
const int DC_OPENED = 256;
struct DcOpened {
    unsigned at;            // microseconds
    char name[60];
};
extern unsigned DC_numOpened;
extern DcOpened DC_opened[DC_OPENED];
void DC_NoteOpened(const char *name, int offset);
#endif

#endif
