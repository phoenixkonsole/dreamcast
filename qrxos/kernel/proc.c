/* Programs: each runs in threads of its own. Everything it takes - memory, files, windows, voices,
 * threads - is noted, and given back when it ends or is stopped. */
#include "kernel.h"
#include "qrx/qgl.h"
#include <arch/arch.h>
#include <arch/cache.h>
#include <dc/vblank.h>
#include <kos/dbgio.h>
#include <dc/scif.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <reent.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

static __thread QProc *me;
QProc *proc_list;
static mutex_t plock = MUTEX_INITIALIZER;
static int next_id = 1;

QProc *proc_current(void) { return me; }
uint32_t qrx_ms(void) { return (uint32_t)timer_ms_gettime64(); }
unsigned long long qrx_us(void) { return timer_us_gettime64(); }
void qrx_sleep(int ms) { if (ms > 0) thd_sleep(ms); else thd_pass(); }
void qrx_sync_code(void *p, size_t n) { dcache_wback_range((uintptr_t)p, n); icache_sync_range((uintptr_t)p, n); }
void *qrx_mutex_new(void) { mutex_t *m = qrx_malloc(sizeof *m); if (m) mutex_init(m, MUTEX_TYPE_RECURSIVE); return m; }
void qrx_mutex_lock(void *m) { mutex_lock(m); }
void qrx_mutex_unlock(void *m) { mutex_unlock(m); }
void qrx_mutex_free(void *m) { qrx_free(m); }
/* two threads at the serial port at once would lose its "ready" bit, and KallistiOS then switches it off */
void serial_write(const char *s)
{
    static mutex_t m = MUTEX_INITIALIZER;
    mutex_lock(&m); scif_write_buffer((const uint8_t *)s, (int)strlen(s), 1); mutex_unlock(&m);
}
void qrx_log(const char *fmt, ...)
{
    char b[256];
    va_list a;
    va_start(a, fmt); vsnprintf(b, sizeof b - 1, fmt, a); va_end(a);
    char t[272];
    strcat(b, "\n");
    if (input_debug) snprintf(t, sizeof t, "qrx: [%lu ms] %s", (unsigned long)qrx_ms(), b); else snprintf(t, sizeof t, "qrx: %s", b);
    serial_write(t);
}

/* ------------------------------------------------------------------ memory */
#define PAD(h) (16u << ((h)->size >> 24))                    /* bytes in front of the program's: 16, or the alignment */
/* Tests: what a program that ran out of memory holds, by size */
static void mem_report(QProc *p, size_t want)
{
    static struct { uint32_t size, n; } t[24];
    struct mallinfo mi = mallinfo();
    QAlloc *h;
    int i, k;
    if (p->mem_told) return;
    p->mem_told = 1;
    memset(t, 0, sizeof t);
    mutex_lock(&plock);
    for (h = p->mem.next; h != &p->mem; h = h->next) {
        uint32_t z = h->size & 0xFFFFFF;
        for (i = 0; i < 24 && t[i].n && t[i].size != z; i++) {}
        if (i == 24) { for (k = i = 0; k < 24; k++) if (t[k].size * t[k].n < t[i].size * t[i].n) i = k; if (t[i].size * t[i].n >= z) continue; t[i].n = 0; }
        t[i].size = z; t[i].n++;
    }
    mutex_unlock(&plock);
    qrx_log("no memory for %u bytes: the program has %u KB, the C library %u KB of %u KB", (unsigned)want, (unsigned)p->mem_used / 1024, (unsigned)mi.uordblks / 1024, (unsigned)mi.arena / 1024);
    for (i = 0; i < 24; i++) if (t[i].n) qrx_log("  %6u x %u", (unsigned)t[i].n, (unsigned)t[i].size);
}
/* a program that holds memory in advance: give() lets go of n bytes or more, called on the thread that says this */
void qrx_low_memory(int (*give)(size_t n)) { if (me) { me->give = give; me->giver = thd_get_current(); } }
static int proc_gives(size_t n)
{
    QProc *p = me;
    int (*f)(size_t) = p && p->giver == thd_get_current() ? p->give : NULL;
    int ok;
    if (!f) return 0;
    p->give = NULL; ok = f(n); p->give = f;
    return ok;
}
void *qrx_memalign(size_t al, size_t n)
{
    QProc *p = me;
    uint8_t *raw, *u;
    QAlloc *h;
    if (al < 16) al = 16;
    if (n >= 1u << 24) return NULL;
    if (!p) return memalign(al, n);
again:
    dbgio_disable();                                        /* (KallistiOS says every time that there is no more, at 57600 baud) */
    raw = al > 16 ? memalign(al, n + al) : malloc(n + 16);
    dbgio_enable();
    if (!raw && n >= 0x10000 && terminal_gives()) goto again;
    if (!raw && n < 0x30000 && proc_gives(n + al)) goto again;      /* (programs can do without the big ones) */
    if (!raw) { if (input_debug) mem_report(p, n); return NULL; }
    u = raw + (al > 16 ? al : 16);
    h = (QAlloc *)u - 1;
    h->size = n | (uint32_t)__builtin_ctz((u - raw) / 16) << 24;
    h->p = p;
    mutex_lock(&plock);
    h->next = p->mem.next; h->prev = &p->mem;
    h->next->prev = h; p->mem.next = h;
    p->mem_used += n;
    mutex_unlock(&plock);
    return u;
}
void *qrx_malloc(size_t n) { return qrx_memalign(16, n); }
static int ram(const void *p) { return (uintptr_t)p >= 0x8C000000 && (uintptr_t)p < _arch_mem_top && !((uintptr_t)p & 3); }
/* Pointers from the C library itself (getcwd and the like) have no note in front of them. */
static int noted(void *u)
{
    QAlloc *h = (QAlloc *)u - 1;
    return ram(h->next) && ram(h->prev) && ram(h->p) && h->next->prev == h && h->prev->next == h;
}
void qrx_free(void *u)
{
    QAlloc *h = (QAlloc *)u - 1;
    int own;
    if (!u) return;
    mutex_lock(&plock);
    own = noted(u);
    if (own) { h->next->prev = h->prev; h->prev->next = h->next; h->p->mem_used -= h->size & 0xFFFFFF; h->prev = h->next = NULL; }
    mutex_unlock(&plock);
    free(own ? (uint8_t *)u - PAD(h) : u);
}
/* For developers: the first block of the program whose neighbours or size were written over, or NULL */
void *qrx_heap_bad(uint32_t *size)
{
    QProc *p = me;
    QAlloc *h, *bad = NULL;
    if (!p) return NULL;
    mutex_lock(&plock);
    for (h = p->mem.next; h != &p->mem && !bad; h = h->next) {
        uint32_t n, sz, *raw;
        if ((uint32_t)h < 0x8C000000 || (uint32_t)h >= _arch_mem_top || ((uint32_t)h & 7) || h->p != p || h->next->prev != h) { bad = h; break; }
        n = h->size & 0xFFFFFF;
        raw = (uint32_t *)((uint8_t *)(h + 1) - (16u << (h->size >> 24)));
        sz = raw[-1] & ~7u;
        if (sz < n + 16 || sz > n + (16u << (h->size >> 24)) + 256 || !(((uint32_t *)((uint8_t *)raw + sz))[-1] & 1)) bad = h;
    }
    mutex_unlock(&plock);
    if (bad && size) *size = bad->size & 0xFFFFFF;
    return bad ? bad + 1 : NULL;
}
/* Where are n bytes in one piece, if the blocks that mine() knows went elsewhere? From the block from on; the
 * place with the fewest of them. Only a hint: other threads take and give memory at the same time. */
int qrx_heap_window(size_t n, void *from, int (*mine)(const void *u), uint8_t **lo, uint8_t **hi)
{
    uint8_t *p = (uint8_t *)from - 16 - 8, *top = sbrk(0), *w = NULL, *q;
    unsigned k = 0, best = ~0u, left = 200000;
    if (!noted(from)) return 0;
    n += 256;
    for (; p + 8 < top && left--; p = q) {
        uint32_t z = ((uint32_t *)p)[1] & ~7u;
        int used, last;
        if (z < 16 || p + z > top) return best != ~0u;
        q = p + z; last = q + 8 >= top;
        used = !last && (((uint32_t *)q)[1] & 1);
        if (used && !mine(p + 8 + 16)) { w = NULL; continue; }
        if (!w) { w = p; k = 0; }
        k += used;
        if (last) q = (uint8_t *)_arch_mem_top - 0x20000 > q ? (uint8_t *)_arch_mem_top - 0x20000 : q;      /* (what the heap may still grow by) */
        if (q > w && (size_t)(q - w) >= n) { if (k < best) { best = k; *lo = w; *hi = q; } w = NULL; }
        if (last) break;
    }
    return best != ~0u;
}
void *qrx_calloc(size_t a, size_t b)
{
    void *p;
    if (b && a > 0xFFFFFF / b) return NULL;
    p = qrx_malloc(a * b);
    if (p) memset(p, 0, a * b);
    return p;
}
void *qrx_realloc(void *u, size_t n)
{
    void *q;
    size_t old;
    if (!u) return qrx_malloc(n);
    if (!n) { qrx_free(u); return NULL; }
    if (!noted(u)) return realloc(u, n);
    old = ((QAlloc *)u - 1)->size & 0xFFFFFF;
    if (n <= old && (n > old / 2 || n > 65536)) {           /* it stays where it is; the C library takes back what is left */
        QAlloc *h = (QAlloc *)u - 1;
        unsigned pad = PAD(h);
        if (old - n < 4096) return u;
        mutex_lock(&plock);
        if (realloc((uint8_t *)u - pad, n + pad) != (uint8_t *)u - pad) arch_panic("realloc moved a block that shrank");
        h->size = n | (h->size & 0xFF000000u); h->p->mem_used -= old - n;
        mutex_unlock(&plock);
        return u;
    }
    q = qrx_malloc(n);
    if (!q) return NULL;
    memcpy(q, u, old < n ? old : n);
    qrx_free(u);
    return q;
}
size_t qrx_malloc_usable(void *u) { return u && noted(u) ? ((QAlloc *)u - 1)->size & 0xFFFFFF : 0; }
int qrx_posix_memalign(void **out, size_t al, size_t n) { *out = qrx_memalign(al, n); return *out ? 0 : ENOMEM; }
char *qrx_strdup(const char *s) { size_t n = strlen(s) + 1; char *d = qrx_malloc(n); return d ? memcpy(d, s, n) : NULL; }
char *qrx_strndup(const char *s, size_t m) { size_t n = strnlen(s, m); char *d = qrx_malloc(n + 1); if (d) { memcpy(d, s, n); d[n] = 0; } return d; }
int qrx_vasprintf(char **o, const char *fmt, va_list a)
{
    va_list b;
    int n;
    va_copy(b, a); n = vsnprintf(NULL, 0, fmt, b); va_end(b);
    *o = n < 0 ? NULL : qrx_malloc(n + 1);
    return *o ? vsnprintf(*o, n + 1, fmt, a) : -1;
}
int qrx_asprintf(char **o, const char *fmt, ...) { va_list a; int n; va_start(a, fmt); n = qrx_vasprintf(o, fmt, a); va_end(a); return n; }

void qrx_meminfo(uint32_t *freeb, uint32_t *total, uint32_t *vfree)
{
    struct mallinfo m = mallinfo();
    uint32_t top = _arch_mem_top - 65536 - (uint32_t)sbrk(0);
    if (freeb) *freeb = m.fordblks + top;
    if (total) *total = HW_MEMSIZE;
    if (vfree) *vfree = video_sheet_free();
}
int qrx_cpu_load(void)                                  /* from the time of the idle thread */
{
    static uint64_t t0, i0;
    static int load;
    uint64_t t = timer_us_gettime64(), i;
    if (t - t0 < 400000) return load;
    i = thd_get_cpu_time(thd_get_idle()) * 1000;       /* KOS counts milliseconds */
    if (t0) { load = 100 - (int)((i - i0) * 100 / (t - t0)); if (load < 0) load = 0; if (load > 100) load = 100; }
    t0 = t; i0 = i;
    return load;
}

/* ------------------------------------------------------------------ paths and files */
/* The CD file system of KallistiOS copies what is left of a path to the stack, where 127 characters fit, and
 * takes all characters from 0x80 on for three bytes long, even at the end: a letter with an accent as UTF-8 or
 * Latin-1 is written in three here, and a path that is too long ends (nothing on a disc has that name). */
static void cd_name(char *p, int n)
{
    char t[256];
    const uint8_t *s = (const uint8_t *)p;
    int k = 0, i;
    for (i = 0; *s && i < 120 && k + 4 < n && k + 4 < (int)sizeof t; i++) {
        int c = *s++;
        if (c >= 0xE0 && c < 0xF0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80) { t[k++] = c; t[k++] = *s++; t[k++] = *s++; continue; }
        if (c >= 0xC2 && c < 0xE0 && (s[0] & 0xC0) == 0x80) c = (c & 31) << 6 | (*s++ & 63);
        if (c < 0x80) t[k++] = c;
        else { t[k++] = 0xE0; t[k++] = 0x80 | c >> 6; t[k++] = 0x80 | (c & 63); }
    }
    memcpy(p, t, k); p[k] = 0;
}
char *qrx_path(const char *s, char *out, int n)
{
    static const struct { const char *amiga, *real; } vol[] = {
        { "sys:", "/cd/" }, { "qrx:", "/cd/" }, { "cd0:", "/cd/" }, { "c:", "/cd/C/" }, { "libs:", "/cd/Libs/" }, { "progdir:", NULL },
        { "ram:", "/ram/" }, { "t:", "/ram/" }, { "tmp:", "/ram/" }, { "vmu:", "/vmu/a1/" }, { "sd0:", "/sd/" }, { "pc:", "/pc/" }, { NULL, NULL } };
    char t[300], *d = t, *e = t + sizeof t - 2;
    const char *cwd = me && me->cwd[0] ? me->cwd : fs_getwd();
    int i;
    if (!strncmp(s, "/tmp/", 5)) { d += sprintf(d, "/ram/"); s += 5; }
    else if (s[0] == '/') ;
    else {
        for (i = 0; vol[i].amiga; i++) {
            size_t l = strlen(vol[i].amiga);
            if (strncasecmp(s, vol[i].amiga, l)) continue;
            if (vol[i].real) d += sprintf(d, "%s", vol[i].real);
            else if (me) { char *q; d += snprintf(d, 256, "%s", me->path); q = strrchr(t, '/'); if (q) d = q + 1; }
            s += l;
            break;
        }
        if (!vol[i].amiga) d += snprintf(d, 260, "%s/", cwd);
    }
    while (*s && d < e) *d++ = *s++;
    *d = 0;
    /* . and .. and double slashes */
    d = out; e = out + n - 1;
    for (s = t; *s; ) {
        const char *c;
        while (*s == '/') s++;
        for (c = s; *s && *s != '/'; s++) ;
        if (s == c || (s - c == 1 && *c == '.')) continue;
        if (s - c == 2 && c[0] == '.' && c[1] == '.') { while (d > out && *--d != '/') ; continue; }
        if (d + (s - c) + 1 >= e) break;
        *d++ = '/'; memcpy(d, c, s - c); d += s - c;
    }
    if (d == out) *d++ = '/';
    *d = 0;
    if (!strncmp(out, "/cd/", 4)) cd_name(out, n);
    return out;
}
FILE *qrx_fopen(const char *path, const char *mode)
{
    char b[256];
    FILE *f;
    int i;
    if (!strcmp(path, "*") || !strcasecmp(path, "CONSOLE:")) return me ? me->std : stdout;
    f = fopen(qrx_path(path, b, sizeof b), mode);
    if (f && me) for (i = 0; i < 24; i++) if (!me->files[i]) {
        me->files[i] = f;
        /* the drive answers once per frame at worst: fetch 8 KB at a time, to an address its DMA takes */
        if (mode[0] == 'r' && !strchr(mode, '+') && (me->fbuf[i] = memalign(32, 8192))) setvbuf(f, me->fbuf[i], _IOFBF, 8192);
        break;
    }
    return f;
}
int qrx_fclose(FILE *f)
{
    int i;
    if (!f) return EOF;
    if (me && (f == me->std || f == me->in)) return 0;
    void *b = NULL;
    if (me) for (i = 0; i < 24; i++) if (me->files[i] == f) { me->files[i] = NULL; b = me->fbuf[i]; me->fbuf[i] = NULL; break; }
    i = fclose(f);
    free(b);
    return i;
}
/* Large reads past the C library's buffer: aligned, in long runs of sectors. Its own way takes a disc
 * sector per frame, 120 KB a second. */
size_t qrx_fread(void *p, size_t size, size_t n, FILE *f)
{
    size_t want = size * n, got = 0;
    int fd;
    if (want < 4096 || !f || f->_cookie != f || (f->_flags & __SWR) || (fd = fileno(f)) < 0) return fread(p, size, n, f);
    if (f->_r > 0) {                                    /* what is in the buffer first */
        got = (size_t)f->_r < want ? (size_t)f->_r : want;
        got = fread(p, 1, got, f);
    }
    if (want - got >= 2048 && f->_r <= 0) {
        uint8_t *d = (uint8_t *)p + got, *b = NULL;
        int k = 0;
        long pos = ftell(f), off;
        lseek(fd, pos, SEEK_SET);
        off = pos & 2047;
        if (((uintptr_t)d & 31) || off) b = memalign(32, 65536);
        while (got < want) {
            size_t m = want - got;
            if (b) {                                    /* from a sector's start */
                lseek(fd, pos - off, SEEK_SET);
                if (m > 65536 - (size_t)off) m = 65536 - off;
                k = read(fd, b, (off + m + 2047) & ~2047);
                k = k - off < 0 ? 0 : (size_t)(k - off) > m ? (int)m : k - off;
                memcpy(d, b + off, k);
                pos += k; off = pos & 2047;
            } else { k = read(fd, d, m); pos += k > 0 ? k : 0; }
            if (k <= 0) break;
            got += k; d += k;
        }
        free(b);
        f->_flags &= ~__SOFF;
        f->_r = 0; f->_p = f->_bf._base;
        lseek(fd, pos, SEEK_SET);
        if (k <= 0) f->_flags |= __SEOF;
    } else if (got < want) got += fread((uint8_t *)p + got, 1, want - got, f);
    return got / size;
}
/* 0, 1 and 2 are the program's console; the others are the system's own numbers, moved by 3 */
int qrx_open(const char *path, int flags, ...)
{
    char b[256];
    int fd = open(qrx_path(path, b, sizeof b), flags, 0666), i;
    if (fd < 0) return -1;
    if (me) for (i = 0; i < 24; i++) if (me->fds[i] < 0) { me->fds[i] = fd; break; }
    return fd + 3;
}
int qrx_close(int fd)
{
    int i;
    if (fd < 3) return 0;
    if (me) for (i = 0; i < 24; i++) if (me->fds[i] == fd - 3) me->fds[i] = -1;
    return close(fd - 3);
}
ssize_t qrx_read(int fd, void *b, size_t n)
{
    if (fd < 3) { QConsole *c = qcon_current(); return c ? qcon_read(c, b, n) : 0; }
    return read(fd - 3, b, n);
}
ssize_t qrx_write(int fd, const void *b, size_t n)
{
    if (fd < 3) { QConsole *c = qcon_current(); return c ? qcon_write(c, b, n) : (ssize_t)n; }
    return write(fd - 3, b, n);
}
/* a program's own descriptors are KallistiOS' plus 3; its console streams are 0, 1 and 2 */
int qrx_fileno(FILE *f) { int fd = fileno(f); return f == stdin ? 0 : f == stdout ? 1 : f == stderr ? 2 : fd < 0 ? fd : fd + 3; }
off_t qrx_lseek(int fd, off_t o, int w) { if (fd < 3) { errno = ESPIPE; return -1; } return lseek(fd - 3, o, w); }
int qrx_fstat(int fd, struct stat *st)
{
    if (fd < 3) { memset(st, 0, sizeof *st); st->st_mode = S_IFCHR | 0666; return 0; }
    return fstat(fd - 3, st);
}
int qrx_ftruncate(int fd, off_t n) { struct stat st; (void)n; if (qrx_fstat(fd, &st) == 0 && st.st_size == n) return 0; errno = ENOSYS; return -1; }
ssize_t qrx_readlink(const char *p, char *b, size_t n) { (void)p; (void)b; (void)n; errno = EINVAL; return -1; }
int qrx_isatty(int fd) { return fd < 3; }
int qrx_stat(const char *p, struct stat *st)
{
    char b[256];
    int r = stat(qrx_path(p, b, sizeof b), st);
    if (!r && S_ISDIR(st->st_mode)) st->st_size = 0;    /* KallistiOS says -1 */
    return r;
}
int qrx_access(const char *p, int m) { struct stat st; (void)m; return qrx_stat(p, &st); }
int qrx_unlink(const char *p) { char b[256]; return unlink(qrx_path(p, b, sizeof b)); }
int qrx_mkdir(const char *p, mode_t m) { char b[256]; return mkdir(qrx_path(p, b, sizeof b), m); }
int qrx_rmdir(const char *p) { char b[256]; return rmdir(qrx_path(p, b, sizeof b)); }
int qrx_rename(const char *p, const char *q) { char b[256], c[256]; return rename(qrx_path(p, b, sizeof b), qrx_path(q, c, sizeof c)); }
void *qrx_opendir(const char *p) { char b[256]; return opendir(qrx_path(p, b, sizeof b)); }
int qrx_chdir(const char *p)
{
    char b[256];
    DIR *d = opendir(qrx_path(p, b, sizeof b));
    if (!d) { errno = ENOENT; return -1; }
    closedir(d);
    if (me) strcpy(me->cwd, b);
    return 0;
}
char *qrx_getcwd(char *b, size_t n) { if (!b) b = qrx_malloc(n = 256); if (b) snprintf(b, n, "%s", me ? me->cwd : "/cd"); return b; }

static int std_read(void *k, char *b, int n) { return qcon_read(k, b, n); }
static int std_write(void *k, const char *b, int n) { return qcon_write(k, b, n); }
static void use_console(QProc *p)
{
    if (p->std) stdout = stderr = p->std;
    if (p->in) stdin = p->in;
}

/* ------------------------------------------------------------------ the life of a program */
static int split(char *s, char **v, int max)
{
    int n = 0;
    while (*s && n < max) {
        char *d;
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        v[n++] = d = s;
        for (; *s && *s != ' ' && *s != '\t'; ) {
            if (*s == '"' || *s == '\'') { char q = *s++; while (*s && *s != q) *d++ = *s++; if (*s) s++; }
            else *d++ = *s++;
        }
        if (*s) s++;
        *d = 0;
    }
    return n;
}
static void cleanup(QProc *p)
{
    int i;
    QAlloc *h, *n;
    for (i = 0; i < 16; i++) if (p->threads[i]) thd_destroy(p->threads[i]);
    sound_proc_gone(p);
    midi_proc_gone(p);
    if (p->on_exit) p->on_exit(p);
    qgl_proc_gone(p);
    hg_proc_gone(p);
    qflat_proc_gone(p);
    video_proc_gone(p);
    thd_sleep(25);                                      /* the mixer lets go of the voices */
    for (i = 0; i < 24; i++) { if (p->files[i]) fclose(p->files[i]); free(p->fbuf[i]); if (p->fds[i] >= 0) close(p->fds[i]); }
    if (p->std) fclose(p->std);
    if (p->in) fclose(p->in);
    p->std = p->in = NULL;
    for (h = p->mem.next; h != &p->mem; h = n) { n = h->next; free((uint8_t *)(h + 1) - PAD(h)); }
    free(p->image);
    p->image = NULL;
    free(p->args); free(p->args0);
    p->args = p->args0 = NULL;
}
static void *run(void *a)
{
    QProc *p = a;
    char *argv[40];
    int argc, i;
    me = p;
    use_console(p);
    argv[0] = p->path;
    argc = 1 + split(p->args, argv + 1, 38);
    argv[argc] = NULL;
    if (!setjmp(p->quit)) {
        for (i = p->nctors; i-- > 0; ) if (p->ctors[i] && p->ctors[i] != (void (*)(void))-1) p->ctors[i]();
        for (i = 0; i < p->ninits; i++) if (p->inits[i]) p->inits[i]();
        p->code = p->entry(argc, argv);
    }
    if (p->std) fflush(p->std);
    stdin = &__sf[0]; stdout = &__sf[1]; stderr = &__sf[2];
    me = NULL;
    cleanup(p);
    p->done = 1;
    sem_signal(&p->sem);
    return NULL;
}
typedef struct { void *(*fn)(void *); void *arg; QProc *p; } Start;
static void *thread_start(void *a)
{
    Start s = *(Start *)a;
    void *r;
    int i;
    free(a);
    me = s.p;
    use_console(s.p);
    r = s.fn(s.arg);
    for (i = 0; i < 16; i++) if (s.p->threads[i] == thd_current) s.p->threads[i] = NULL;
    return r;
}
kthread_t *qrx_thread(void *(*fn)(void *), void *arg, int stack, int prio)
{
    kthread_attr_t at = { .stack_size = stack ? stack : 32768, .prio = prio ? prio : PRIO_DEFAULT, .create_detached = 1 };
    Start *s = malloc(sizeof *s);
    kthread_t *t;
    int i;
    if (!s) return NULL;
    s->fn = fn; s->arg = arg; s->p = me;
    if (me) { at.label = me->name; }
    i = irq_disable();
    t = thd_create_ex(&at, thread_start, s);
    if (t && me) { int k; for (k = 0; k < 16; k++) if (!me->threads[k]) { me->threads[k] = t; break; } }
    irq_restore(i);
    if (!t) free(s);
    return t;
}
void qrx_exit(int code)
{
    QProc *p = me;
    if (!p) { qrx_log("exit(%d) outside a program", code); thd_exit(NULL); }
    p->code = code;
    if (thd_current != p->thd) { p->broken = 1; thd_exit(NULL); }
    longjmp(p->quit, 1);
}
void qrx_abort(void) { qcon_printf(qcon_current(), "\n*** abort\n"); qrx_exit(134); }
void qrx_assert(const char *f, int l, const char *fn, const char *e)
{
    qcon_printf(qcon_current(), "\n*** %s:%d: %s: %s\n", f, l, fn ? fn : "", e);
    qrx_log("assert %s:%d %s", f, l, e);
    qrx_exit(134);
}

static int sniff(const char *path, char *kind, char *err, int errn)
{
    uint8_t h[64] = { 0 };
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) { snprintf(err, errn, "%s: file not found", path); return 0; }
    n = fread(h, 1, 64, f);
    fclose(f);
    if (n > 20 && !memcmp(h, "\177ELF", 4)) {
        int m = h[5] == 2 ? h[18] << 8 | h[19] : h[18] | h[19] << 8;
        if (m == 42) strcpy(kind, "SH-4");
        else if (m == 3) strcpy(kind, "Linux");
        else {
            snprintf(err, errn, m == 62 ? "a 64-bit x86 program: the Dreamcast runs 32-bit ones" : m == 20 ? "a PowerPC program (MorphOS, AmigaOS 4): not on the Dreamcast"
                     : "an ELF program for processor %d: there is no runtime for it", m);
            return 0;
        }
    } else if (n > 2 && h[0] == 'M' && h[1] == 'Z') strcpy(kind, "Windows");
    else if (n > 4 && !memcmp(h, "\0\0\3\363", 4)) strcpy(kind, "Amiga");
    else { snprintf(err, errn, "not a program"); return 0; }
    return 1;
}
QProc *qrx_launch(const char *path, const char *args, QConsole *con, char *err, int errn)
{
    char real[256], kind[12], rt[64];
    const char *load = real, *base;
    kthread_attr_t at = { .stack_size = 64 * 1024, .prio = PRIO_DEFAULT, .create_detached = 1 };
    QProc *p;
    int i;
    qrx_path(path, real, sizeof real);
    if (!sniff(real, kind, err, errn)) return NULL;
    p = calloc(1, sizeof *p);
    if (!p) { snprintf(err, errn, "not enough memory"); return NULL; }
    base = strrchr(real, '/'); base = base ? base + 1 : real;
    snprintf(p->name, sizeof p->name, "%s", base);
    strcpy(p->kind, kind);
    if (!args) args = "";
    if (strcmp(kind, "SH-4")) {                         /* a runtime runs it: PATH ARGS are its arguments */
        snprintf(rt, sizeof rt, "/cd/Runtimes/%s", !strcmp(kind, "Linux") ? "qrx-i386" : !strcmp(kind, "Windows") ? "qrx-win32" : "QRXOS3");
        load = rt;
        p->args = malloc(strlen(args) + strlen(real) + 4);
        if (p->args) sprintf(p->args, "\"%s\" %s", real, args);
        at.stack_size = 160 * 1024;
    } else p->args = strdup(args);
    snprintf(p->path, sizeof p->path, "%s", load);
    strcpy(p->cwd, con && con->cwd[0] ? con->cwd : "/cd");
    if (!con || con->lazy) { char *q; strcpy(p->cwd, real); q = strrchr(p->cwd, '/'); if (q && q != p->cwd) *q = 0; }
    p->con = con;
    p->mem.next = p->mem.prev = &p->mem;
    for (i = 0; i < 24; i++) p->fds[i] = -1;
    sem_init(&p->sem, 0);
    p->args0 = strdup(args);
    if (!p->args || !loader_load(p, load, err, errn)) { free(p->args); free(p->args0); free(p); return NULL; }
    if (con) {
        p->in = funopen(con, std_read, NULL, NULL, NULL);
        p->std = funopen(con, NULL, std_write, NULL, NULL);
        if (p->std) setvbuf(p->std, NULL, _IOLBF, 256);
    }
    mutex_lock(&plock);
    p->id = next_id++; p->next = proc_list; proc_list = p;
    mutex_unlock(&plock);
    at.label = p->name;
    if (con) con->running = p;
    i = irq_disable();
    p->thd = thd_create_ex(&at, run, p);
    irq_restore(i);
    if (!p->thd) { snprintf(err, errn, "not enough memory for the stack"); if (con) con->running = NULL; cleanup(p); p->done = p->waited = 1; return NULL; }
    qrx_log("%s [%s] started, image %lu KB", p->name, p->kind, (unsigned long)p->image_size / 1024);
    return p;
}
int qrx_wait(QProc *p)
{
    int code;
    while (!p->done) sem_wait_timed(&p->sem, 200);
    code = p->code;
    if (p->con && p->con->running == p) p->con->running = NULL;
    p->waited = 1;
    return code;
}
void proc_reap(void)                                    /* on the desktop's thread */
{
    QProc **pp, *p;
    mutex_lock(&plock);
    for (pp = &proc_list; (p = *pp); )
        if (p->done && p->waited) { *pp = p->next; qrx_log("%s ended: %d", p->name, p->code); sem_destroy(&p->sem); free(p); } else pp = &p->next;
    mutex_unlock(&plock);
}
int qrx_broken(void) { return me && me->broken; }
void qrx_break(QProc *p)
{
    p->broken = 1;
    if (p->on_break) p->on_break(p);
    if (p->con) sem_signal(&p->con->sem);
}
/* First as CTRL-C; a program that does not listen loses its threads */
static void *killer(void *a)
{
    int id = (int)(intptr_t)a, i;
    QProc *p;
    for (i = 0; i < 20; i++) {
        mutex_lock(&plock);
        for (p = proc_list; p && p->id != id; p = p->next) ;
        mutex_unlock(&plock);
        if (!p || p->done) return NULL;
        thd_sleep(50);
    }
    qrx_log("%s does not listen, stopped", p->name);
    qrx_lock();                                         /* not inside the window system */
    mutex_lock(&plock);                                 /* nor in the memory lists */
    if (!p->done) { thd_destroy(p->thd); p->killed = 1; }
    mutex_unlock(&plock);
    qrx_unlock();
    if (p->killed) { p->code = 137; cleanup(p); p->done = 1; sem_signal(&p->sem); }
    return NULL;
}
void qrx_kill(QProc *p) { qrx_break(p); thd_create(1, killer, (void *)(intptr_t)p->id); }
/* For developers: "prof" clears, "prof show" prints where the programs' threads were, 60 times a second */
static struct { uint32_t pc, pr; } prof[2048];
static volatile int nprof;
static uint32_t prof_base;
static void prof_tick(uint32_t code, void *d)
{
    irq_context_t *c = irq_get_context();
    QProc *p;
    (void)code; (void)d;
    if (nprof >= 2048 || thd_current == thd_get_idle()) return;
    for (p = proc_list; p; p = p->next) if (c && c->pc - (uint32_t)p->image < p->image_size) { prof_base = (uint32_t)p->image; break; }
    prof[nprof].pc = p ? c->pc - prof_base : c->pc; prof[nprof].pr = c->pr; nprof++;
}
/* the samples so far, for a program that knows its own code better (J86_STAT) */
int qrx_prof_at(int i, uint32_t *pc) { if (i >= nprof || i >= 2048) return 0; *pc = prof[i].pc; return 1; }
static int prof_thread(kthread_t *t, void *d)
{
    char l[360], *q = l;
    uint32_t *sp = (uint32_t *)t->context.r[15];
    int i, n = 0;
    (void)d;
    q += snprintf(q, 100, "THREAD %d %s state %d, waits for %s %p, PC %lx PR %lx, calls", (int)t->tid, t->label, t->state, t->wait_msg ? t->wait_msg : "-", t->wait_obj, (unsigned long)t->context.pc, (unsigned long)t->context.pr);
    for (i = 0; i < 400 && n < 16 && ((uint32_t)sp & 3) == 0; i++) {
        QProc *p;
        if (sp[i] > 0x8C010000 && sp[i] < 0x8C0E0000) { q += snprintf(q, 12, " %lx", (unsigned long)sp[i]); n++; }
        else for (p = proc_list; p; p = p->next) if (sp[i] - (uint32_t)p->image < p->image_size) { q += snprintf(q, 12, " +%lx", (unsigned long)(sp[i] - (uint32_t)p->image)); n++; break; }
    }
    strcpy(q, "\n"); serial_write(l);
    return 0;
}
void proc_prof(int show)
{
    static int on;
    int i;
    if (!on) { on = 1; nprof = 2048; vblank_handler_add(prof_tick, NULL); }
    if (!show) { nprof = 0; return; }
    thd_each(prof_thread, NULL);
    for (i = 0; i < nprof && i < 2048; i++) { char t[40]; snprintf(t, sizeof t, "PC %lx %lx\n", (unsigned long)prof[i].pc, (unsigned long)(prof[i].pr - prof_base)); serial_write(t); }
}
/* Startup: debug. Somebody who keeps the window system for seconds: where the threads are */
static void *watch(void *p)
{
    int said = 0;
    (void)p;
    for (;;) {
        thd_sleep(2000);
        if (qrx_trylock(3000)) { qrx_unlock(); said = 0; continue; }
        if (!said) { char l[60]; snprintf(l, sizeof l, "STUCK: the window system belongs to thread %d\n", video_owner()); serial_write(l); thd_each(prof_thread, NULL); }
        said = 1;
    }
    return NULL;
}
/* Startup: "profile N": the profile of the ten seconds from second N on, without a terminal */
static void *profile(void *p) { thd_sleep((int)(intptr_t)p * 1000); proc_prof(0); thd_sleep(10000); proc_prof(1); return NULL; }
void proc_profile(int s) { thd_create(1, profile, (void *)(intptr_t)s); }
void proc_watch(void) { thd_create(1, watch, NULL); }
void proc_init(void) { }
