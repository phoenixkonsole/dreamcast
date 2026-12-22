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
// before using KOS' file system on /cd: ends a stream that is kept open
void DC_ReleaseDisc();
DcDiscStats DC_DiscStats();
#endif

#endif
