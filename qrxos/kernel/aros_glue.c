/* The AROS API's way to KallistiOS. */
#include "kernel.h"
#include <dirent.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>

static __thread void *tls;
static mutex_t forbid = RECURSIVE_MUTEX_INITIALIZER;
void *krn_tls(void) { return tls; }
void krn_set_tls(void *p) { tls = p; }
int krn_lock(void) { return irq_disable(); }
void krn_unlock(int s) { irq_restore(s); }
void krn_block(void *o, int ms) { genwait_wait(o, "aros", ms); }
void krn_wake(void *o) { genwait_wake_all(o); }
/* Forbid() keeps the other tasks that also Forbid() away; the desktop and the mixer go on */
void krn_forbid(void) { mutex_lock(&forbid); }
void krn_permit(void) { mutex_unlock(&forbid); }
kthread_t *qrx_thread(void *(*fn)(void *), void *arg, int stack, int prio);
int krn_thread(void *(*fn)(void *), void *arg, int stack, const char *name) { (void)name; return qrx_thread(fn, arg, stack, 0) != NULL; }
void *krn_malloc(size_t n) { return calloc(1, n); }
void krn_free(void *p) { free(p); }
FILE *krn_std(int out) { QProc *p = proc_current(); return p ? out ? p->std : p->in : out ? stdout : stdin; }
const char *krn_args(void) { QProc *p = proc_current(); return p && p->args0 ? p->args0 : ""; }
const char *krn_name(void) { QProc *p = proc_current(); return p ? p->name : "qrx"; }
void *krn_proc(void) { return proc_current(); }
QConsole *krn_con(void) { return qcon_current(); }
void krn_vbl(void) { vid_waitvbl(); }
unsigned long long krn_us(void) { return timer_us_gettime64(); }
int krn_time(long long *sec, int *usec)
{
    struct timeval tv;
    time_t t;
    struct tm tm;
    gettimeofday(&tv, NULL);
    t = tv.tv_sec;
    localtime_r(&t, &tm);
    *sec = t; if (usec) *usec = tv.tv_usec;
    return 1;
}
static void (*exit_fn)(void *), (*break_fn)(void *);
static void on_exit_(QProc *p) { if (exit_fn) exit_fn(p); }
static void on_break_(QProc *p) { if (break_fn) break_fn(p); }
void krn_on_exit(void (*fn)(void *)) { QProc *p = proc_current(); exit_fn = fn; if (p) p->on_exit = on_exit_; }
void krn_on_break(void (*fn)(void *)) { QProc *p = proc_current(); break_fn = fn; if (p) p->on_break = on_break_; }
int krn_exists(const char *path, int *dir, long *size, long long *mtime)
{
    char b[256];
    struct stat st;
    qrx_path(path, b, sizeof b);
    if (stat(b, &st) < 0) {
        DIR *d = opendir(b);                            /* the roots of the volumes have no entry */
        if (!d) return 0;
        closedir(d);
        if (dir) *dir = 1;
        if (size) *size = 0;
        if (mtime) *mtime = 0;
        return 1;
    }
    if (dir) *dir = S_ISDIR(st.st_mode);
    if (size) *size = st.st_size;
    if (mtime) *mtime = st.st_mtime;
    return 1;
}
void *krn_opendir(const char *p) { char b[256]; return opendir(qrx_path(p, b, sizeof b)); }
const char *krn_readdir(void *d, int *dir, long *size, long long *mtime)
{
    struct dirent *e;
    do e = readdir(d); while (e && (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")));
    if (!e) return NULL;
    *dir = e->d_type == DT_DIR; *size = *dir ? 0 : ((dirent_t *)e)->size; *mtime = ((dirent_t *)e)->time;
    return e->d_name;
}
void krn_closedir(void *d) { closedir(d); }
void krn_service(void *(*fn)(void *))
{
    kthread_attr_t at = { .stack_size = 8192, .prio = 7, .label = "timer.device", .create_detached = 1 };
    thd_create_ex(&at, fn, NULL);
}

/* ------------------------------------------------------------------ files on the disc
 * KOS reads files of the disc as a stream into 32-byte aligned memory. The rest of less than 32
 * bytes takes a way of its own that can wait forever; here the stream is ended before (a seek does
 * it) and the rest comes from the sector cache. Linked with --wrap=fs_read. */
#include <kos/mutex.h>
#include <kos/thread.h>
#include <kos/fs.h>
ssize_t __real_fs_read(file_t f, void *buf, size_t n);
/* A read may fail only for now: the drive's last DMA has not reported yet, or the disc has a scratch. Again then */
static ssize_t cd_try(file_t f, void *buf, size_t n)
{
    off_t pos = fs_tell(f);
    ssize_t r;
    int i;
    for (i = 0; (r = __real_fs_read(f, buf, n)) < 0 && i < 4; i++) { thd_sleep(5 << i); if (fs_seek(f, pos, SEEK_SET) < 0) break; }
    return r;
}
static ssize_t cd_read(file_t f, void *buf, size_t n)
{
    size_t left, tail;
    off_t pos;
    ssize_t r = 0, t;
    pos = fs_tell(f); left = fs_total(f);
    if (pos < 0 || left == (size_t)-1) return __real_fs_read(f, buf, n);
    left = left > (size_t)pos ? left - pos : 0;
    if (left > n) left = n;
    tail = left & 31;
    if (left > tail) { r = cd_try(f, buf, left - tail); if (r != (ssize_t)(left - tail)) return r; }
    if (!tail) return r;
    pos += r;
    fs_seek(f, pos ? pos - 1 : pos + 1, SEEK_SET);
    fs_seek(f, pos, SEEK_SET);
    t = cd_try(f, (char *)buf + r, tail);
    return t < 0 ? (r ? r : t) : r + t;
}
/* Small or unaligned reads otherwise cost the drive one command a sector: they are served from 16 KB read ahead */
#define RA_SIZE 16384
static uint8_t ra_buf[RA_SIZE] __attribute__((aligned(32)));
static file_t ra_f = -1;
static size_t ra_pos, ra_len;
static mutex_t ra_lock = MUTEX_INITIALIZER;
ssize_t __wrap_fs_read(file_t f, void *buf, size_t n)
{
    vfs_handler_t *h = fs_get_handler(f);
    size_t total, pos, done = 0;
    off_t at;
    if (!h || strcmp(h->nmmgr.pathname, "/cd") || !n) return __real_fs_read(f, buf, n);
    at = fs_tell(f); total = fs_total(f);
    if (at < 0 || total == (size_t)-1) return __real_fs_read(f, buf, n);    /* a directory */
    if (n >= RA_SIZE && !(((uintptr_t)buf | at) & 31)) return cd_read(f, buf, n);
    pos = at;
    mutex_lock(&ra_lock);
    while (done < n && pos < total) {
        size_t k;
        if (ra_f != f || pos < ra_pos || pos >= ra_pos + ra_len) {
            ssize_t r;
            ra_f = -1; ra_pos = pos & ~(size_t)2047;
            if (fs_seek(f, ra_pos, SEEK_SET) < 0 || (r = cd_read(f, ra_buf, RA_SIZE)) <= 0 || ra_pos + r <= pos) {
                fs_seek(f, pos, SEEK_SET);
                mutex_unlock(&ra_lock);
                return done ? (ssize_t)done : -1;
            }
            ra_len = r; ra_f = f;
        }
        k = ra_pos + ra_len - pos;
        if (k > n - done) k = n - done;
        memcpy((char *)buf + done, ra_buf + (pos - ra_pos), k);
        done += k; pos += k;
    }
    fs_seek(f, pos, SEEK_SET);
    mutex_unlock(&ra_lock);
    return done;
}
int __real_fs_close(file_t f);
int __wrap_fs_close(file_t f)
{
    mutex_lock(&ra_lock);
    if (ra_f == f) ra_f = -1;
    mutex_unlock(&ra_lock);
    return __real_fs_close(f);
}
