/* Files of TORCS by their name, from archives in memory. (c) 2026 Pascal Papara, GPL v3 */
#pragma once
int tc_mount(const void *archive);                                      /* 0: done. The memory stays in use */
void tc_unmount(const void *archive);
const char *tc_in(const void *archive, const char *name, unsigned *size);
const char *tc_file(const char *name, unsigned *size);                  /* NULL: there is none */
