/* All parameter files come through here: first the ones made at run time, then the packed texts of the disc or the folder on the PC.
   (c) 2026 Pascal Papara, GPL v3 */
#ifndef SDFILE_H
#define SDFILE_H
#include <stdio.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void sdfile_set(const char *name, const char *text);   /* text is copied; NULL removes the file */
FILE *sd_fopen(const char *name, const char *mode);
#ifdef __cplusplus
}
#endif
#endif
