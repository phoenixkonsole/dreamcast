/* RAM: - files in small blocks. KallistiOS keeps a file in one piece and moves all of it when it grows, which
 * needs up to twice its size in a row: with a game in memory that ends at a few hundred KB. This takes the place
 * of its fs_ramdisk.c (same functions, so the library's is not linked). One directory, as there. */
#include "kernel.h"
#include <kos/fs.h>
#include <kos/mutex.h>
#include <kos/fs_ramdisk.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define BLK 8192u
typedef struct RFile { struct RFile *next; char *name; uint8_t **b; uint32_t nb, cap0, size; int use, wr; } RFile;
typedef struct { RFile *f, *at; uint32_t pos; int mode, dir; dirent_t de; } RFd;
static RFile *files;
static mutex_t mx = MUTEX_INITIALIZER;

static const char *base(const char *n) { while (*n == '/') n++; return n; }
static RFile *find(const char *n) { RFile *f; for (f = files; f && strcasecmp(f->name, n); f = f->next) ; return f; }
static void empty(RFile *f)
{
    uint32_t i;
    for (i = 0; i < f->nb; i++) free(f->b[i]);
    free(f->b); f->b = NULL; f->nb = f->cap0 = f->size = 0;
}
/* room for `size` bytes; the first block grows, so that small files stay small */
static uint32_t room(RFile *f, uint32_t size)
{
    uint32_t n = (size + BLK - 1) / BLK, c;
    if (!size) return 0;
    if (n > ((f->nb + 15) & ~15u) || !f->b) {
        uint8_t **b = realloc(f->b, ((n + 15) & ~15u) * sizeof *b);
        if (!b) return f->nb > 1 ? f->nb * BLK : f->cap0;
        f->b = b;
    }
    for (c = 512; c < size && c < BLK; c <<= 1) ;
    if (f->cap0 < c) {
        uint8_t *p = realloc(f->nb ? f->b[0] : NULL, c);
        if (!p) return f->cap0;
        f->b[0] = p; f->cap0 = c;
        if (!f->nb) f->nb = 1;
    }
    while (f->nb < n) { if (!(f->b[f->nb] = malloc(BLK))) break; f->nb++; }
    return f->nb > 1 ? f->nb * BLK : f->cap0;
}
static void *r_open(vfs_handler_t *v, const char *fn, int mode)
{
    int wr = (mode & O_MODE_MASK) != O_RDONLY;
    RFile *f = NULL;
    RFd *d;
    (void)v;
    fn = base(fn);
    mutex_lock_scoped(&mx);
    if (mode & O_DIR ? wr || *fn : !*fn) { errno = *fn ? ENOENT : EISDIR; return NULL; }
    if (!(d = calloc(1, sizeof *d))) { errno = ENOMEM; return NULL; }
    d->mode = mode;
    if (mode & O_DIR) { d->dir = 1; d->at = files; return d; }
    if (!(f = find(fn))) {
        if (!wr || strchr(fn, '/')) { free(d); errno = ENOENT; return NULL; }
        if (!(f = calloc(1, sizeof *f)) || !(f->name = strdup(fn))) { free(f); free(d); errno = ENOMEM; return NULL; }
        f->next = files; files = f;
    } else if (f->use && (f->wr || wr)) { free(d); errno = EBUSY; return NULL; }
    f->use++; f->wr = wr;
    if (wr && (mode & O_TRUNC)) empty(f);
    d->f = f;
    if (wr && (mode & O_APPEND)) d->pos = f->size;
    return d;
}
static int r_close(void *h)
{
    RFd *d = h;
    mutex_lock_scoped(&mx);
    if (d->f && !--d->f->use) d->f->wr = 0;
    free(d);
    return 0;
}
#define FILE_FD() RFd *d = h; mutex_lock_scoped(&mx); if (d->dir) { errno = EBADF; return -1; }
static ssize_t r_read(void *h, void *buf, size_t n)
{
    size_t k, done = 0;
    FILE_FD();
    if (d->pos >= d->f->size) return 0;
    if (n > d->f->size - d->pos) n = d->f->size - d->pos;
    for (; done < n; done += k, d->pos += k) {
        k = BLK - d->pos % BLK;
        if (k > n - done) k = n - done;
        memcpy((uint8_t *)buf + done, d->f->b[d->pos / BLK] + d->pos % BLK, k);
    }
    return n;
}
static ssize_t r_write(void *h, const void *buf, size_t n)
{
    size_t k, done = 0;
    uint32_t cap;
    FILE_FD();
    if ((d->mode & O_MODE_MASK) == O_RDONLY) { errno = EBADF; return -1; }
    if (!n) return 0;
    cap = room(d->f, d->pos + n);
    if (cap <= d->pos) { errno = ENOSPC; return -1; }
    if (n > cap - d->pos) n = cap - d->pos;
    for (; done < n; done += k, d->pos += k) {
        k = BLK - d->pos % BLK;
        if (k > n - done) k = n - done;
        memcpy(d->f->b[d->pos / BLK] + d->pos % BLK, (const uint8_t *)buf + done, k);
    }
    if (d->f->size < d->pos) d->f->size = d->pos;
    return n;
}
static off_t r_seek(void *h, off_t o, int wh)
{
    long long p;
    FILE_FD();
    p = (wh == SEEK_CUR ? d->pos : wh == SEEK_END ? d->f->size : 0) + (long long)o;
    if (p < 0 || wh < 0 || wh > 2) { errno = EINVAL; return -1; }
    return d->pos = p > d->f->size ? d->f->size : p;        /* as KallistiOS has it: never behind the end */
}
static off_t r_tell(void *h) { FILE_FD(); return d->pos; }
static size_t r_total(void *h) { FILE_FD(); return d->f->size; }
static const dirent_t *r_readdir(void *h)
{
    RFd *d = h;
    RFile *f;
    mutex_lock_scoped(&mx);
    if (!d->dir) { errno = EBADF; return NULL; }
    for (f = files; f && f != d->at; f = f->next) ;         /* it may be gone by now */
    if (!f) return NULL;
    d->at = f->next;
    strncpy(d->de.name, f->name, sizeof d->de.name - 1);
    d->de.size = f->size;
    return &d->de;
}
static int r_rewind(void *h) { RFd *d = h; mutex_lock_scoped(&mx); if (!d->dir) { errno = EBADF; return -1; } d->at = files; return 0; }
static int r_unlink(vfs_handler_t *v, const char *fn)
{
    RFile **p, *f;
    (void)v;
    mutex_lock_scoped(&mx);
    if (!(f = find(base(fn)))) { errno = ENOENT; return -1; }
    if (f->use) { errno = EBUSY; return -1; }
    for (p = &files; *p != f; p = &(*p)->next) ;
    *p = f->next;
    empty(f); free(f->name); free(f);
    return 0;
}
static void fill(struct stat *st, const RFile *f)
{
    memset(st, 0, sizeof *st);
    st->st_dev = 'r' | 'a' << 8 | 'm' << 16;
    st->st_mode = f ? S_IFREG | 0666 : S_IFDIR | 0777;
    st->st_size = f ? (off_t)f->size : -1;
    st->st_nlink = f ? 1 : 2;
    st->st_blksize = 1024; st->st_blocks = f ? (f->size + 1023) / 1024 : 0;
}
static int r_stat(vfs_handler_t *v, const char *fn, struct stat *st, int flag)
{
    RFile *f;
    (void)v; (void)flag;
    fn = base(fn);
    mutex_lock_scoped(&mx);
    if (!*fn) { fill(st, NULL); return 0; }
    if (!(f = find(fn))) { errno = ENOENT; return -1; }
    fill(st, f);
    return 0;
}
static int r_fstat(void *h, struct stat *st) { RFd *d = h; mutex_lock_scoped(&mx); fill(st, d->f); return 0; }
static int r_fcntl(void *h, int cmd, va_list ap)
{
    (void)ap;
    if (cmd == F_GETFL) return ((RFd *)h)->mode;
    if (cmd == F_SETFL || cmd == F_GETFD || cmd == F_SETFD) return 0;
    errno = EINVAL;
    return -1;
}
/* only what lies in one block is in one piece */
static void *r_mmap(void *h) { RFd *d = h; return d->dir || d->f->nb != 1 ? NULL : d->f->b[0]; }

static vfs_handler_t vh = {
    .nmmgr = { "/ram", 0, 0x00010000, 0, NMMGR_TYPE_VFS, NMMGR_LIST_INIT },
    .open = r_open, .close = r_close, .read = r_read, .write = r_write, .seek = r_seek, .tell = r_tell, .total = r_total,
    .readdir = r_readdir, .unlink = r_unlink, .mmap = r_mmap, .stat = r_stat, .fcntl = r_fcntl, .rewinddir = r_rewind, .fstat = r_fstat
};
void fs_ramdisk_init(void) { nmmgr_handler_add(&vh.nmmgr); }
void fs_ramdisk_shutdown(void) { nmmgr_handler_remove(&vh.nmmgr); }
int fs_ramdisk_attach(const char *fn, void *obj, size_t size) { (void)fn; (void)obj; (void)size; errno = ENOSYS; return -1; }
int fs_ramdisk_detach(const char *fn, void **obj, size_t *size) { (void)fn; (void)obj; (void)size; errno = ENOSYS; return -1; }
