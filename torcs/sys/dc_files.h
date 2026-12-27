/* Files from the disc. (c) 2026 Pascal Papara, GPL v2 or later */
#ifndef DC_FILES_H
#define DC_FILES_H
#include <stdint.h>
#include <stddef.h>
extern void (*files_idle)(void);                            /* called while something long is read */
void *file_load(const char *name, size_t *size);            /* whole; 32-byte aligned; NULL: not there */
int files_init(void);                                       /* the texts of TORCS */
#endif
