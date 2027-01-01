/* Opera's drive can also play the part of an optical drive emulator that lists a folder of the host. There is no folder
 * here: these stand in for the few functions of libretro-common it calls, and every list is empty. */
#ifndef COMPAT_NOFILES_H
#define COMPAT_NOFILES_H
#include <boolean.h>
#include <stddef.h>
#include <stdint.h>
#define PATH_MAX_LENGTH 16
#define RETRO_VFS_FILE_ACCESS_READ 1
#define RETRO_VFS_FILE_ACCESS_WRITE 2
#define RETRO_VFS_FILE_ACCESS_READ_WRITE 3
#define RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING 4
#define RETRO_VFS_FILE_ACCESS_HINT_NONE 0
#define RETRO_VFS_SEEK_POSITION_START 0
#define RETRO_VFS_SEEK_POSITION_END 2
#define RARCH_DIRECTORY 2
#define RARCH_PLAIN_FILE 3
typedef struct RFILE RFILE;
struct string_list_elem { char *data; void *userdata; union { int i; } attr; };
struct string_list { struct string_list_elem *elems; size_t size, cap; };
static inline RFILE *filestream_open(const char *n, unsigned m, unsigned h) { (void)n; (void)m; (void)h; return NULL; }
static inline int filestream_close(RFILE *f) { (void)f; return 0; }
static inline int64_t filestream_read(RFILE *f, void *p, int64_t n) { (void)f; (void)p; (void)n; return -1; }
static inline int64_t filestream_write(RFILE *f, const void *p, int64_t n) { (void)f; (void)p; (void)n; return -1; }
static inline int64_t filestream_seek(RFILE *f, int64_t o, int w) { (void)f; (void)o; (void)w; return -1; }
static inline int64_t filestream_tell(RFILE *f) { (void)f; return -1; }
static inline int64_t filestream_get_size(RFILE *f) { (void)f; return 0; }
static inline int filestream_flush(RFILE *f) { (void)f; return 0; }
static inline struct string_list *dir_list_new(const char *d, const char *e, bool a, bool b, bool c, bool r) { (void)d; (void)e; (void)a; (void)b; (void)c; (void)r; return NULL; }
static inline bool dir_list_sort(struct string_list *l, bool d) { (void)l; (void)d; return false; }
static inline void dir_list_free(struct string_list *l) { (void)l; }
static inline bool path_is_absolute(const char *p) { return p[0] == '/'; }
static inline size_t path_parent_dir(char *p, size_t n) { (void)n; p[0] = 0; return 0; }
static inline const char *path_basename(const char *p) { return p; }
static inline size_t fill_pathname_join(char *o, const char *d, const char *p, size_t n) { (void)d; (void)p; if(n) o[0] = 0; return 0; }
#endif
