/* All parameter files come through here: first the ones made at run time, then the pack in memory, then the disk (PC).
   (c) 2026 Pascal Papara, GPL v3 */
#ifndef SDFILE_H
#define SDFILE_H
#include <stdio.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void sdfile_set(const char *name, const char *text);   /* text is copied; NULL removes the file */
void sdfile_pack(const void *data, size_t size);       /* SDX1 pack, stays owned by the caller; NULL takes it away */
const char *sdfile_find(const char *name, size_t *size);
FILE *sd_fopen(const char *name, const char *mode);
#ifdef __cplusplus
}
#endif
#endif
