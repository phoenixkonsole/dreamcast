/* Files and folders of the disc. (c) 2026 Pascal Papara. GPL v3 or later. */
#ifndef FILE_H
#define FILE_H
typedef struct File File; typedef struct Dir Dir;
extern const char *plat_fonts;                      /* the folder with LTN0.PGF to LTN15.PGF */
File *file_open(const char *path); int file_read(File *f, void *to, int n); void file_seek(File *f, unsigned at); unsigned file_size(File *f); void file_close(File *f);
Dir *dir_open(const char *path); const char *dir_next(Dir *d, int *folder, unsigned *size); void dir_close(Dir *d);      /* NULL: no more */
#endif
