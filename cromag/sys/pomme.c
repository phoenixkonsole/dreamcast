/* Files, resources and memory blocks as on the Mac. MIT licence.
 *
 * All data of the game lies in one archive on the disc, CMR.PAK: 'CMRP', count, then per
 * file its name (48 characters, ':' as '/'), where it starts and how long it is. */
#include <kos.h>
#include <Pomme.h>
#include "dc.h"

/* ---------------------------------------------------------- archive */
typedef struct { char name[48]; uint32_t off, size; } Entry;
static Entry *index_; static uint32_t count_; static file_t pak = FILEHND_INVALID;
static const char *const places[] = { "/cd/CMR.PAK", "/pc/CMR.PAK" }; static const char *place;

const char *dc_pak_path(void) { return place; }
bool dc_pak_init(void) {
    for (unsigned i = 0; i < 2 && pak == FILEHND_INVALID; i++) if ((pak = fs_open(place = places[i], O_RDONLY)) == FILEHND_INVALID) place = NULL;
    uint32_t h[2];
    if (!place || fs_read(pak, h, 8) != 8 || memcmp(h, "CMRP", 4) || h[1] > 2000) return false;
    count_ = h[1]; index_ = memalign(32, count_ * sizeof(Entry));
    return index_ && fs_read(pak, index_, count_ * sizeof(Entry)) == (ssize_t)(count_ * sizeof(Entry));
}
static bool find(const char *path, uint32_t *off, uint32_t *size, const char *suffix) {
    char n[64]; int k = 0;
    if (*path == ':') path++;
    for (; *path && k < 48; path++) n[k++] = *path == ':' ? '/' : *path;
    for (; *suffix && k < 48; suffix++) n[k++] = *suffix;
    n[k] = 0;
    for (uint32_t i = 0; i < count_; i++) if (!strncasecmp(index_[i].name, n, 48)) { *off = index_[i].off; *size = index_[i].size; return true; }
    return false;
}
bool dc_pak_find(const char *path, uint32_t *off, uint32_t *size) { return find(path, off, size, ""); }

/* ------------------------------------------------------------ files */
#define FILES 8
#define BUF 16384
#define PIECE 65536                                     /* the music needs the disc in between */
static struct File { bool used; uint32_t base, size, pos; } files[FILES];
static uint8_t buf[BUF] __attribute__((aligned(32))); static uint32_t buf_at, buf_len;

static bool raw(void *to, uint32_t at, uint32_t n) {
    uint8_t *d = to;
    for (int tries = 0; n;) {
        uint32_t m = n < PIECE ? n : PIECE;
        if (fs_seek(pak, at, SEEK_SET) != (off_t)at || fs_read(pak, d, m) != (ssize_t)m) {
            if (++tries > 5) return false;
            thd_sleep(200); continue;
        }
        d += m; at += m; n -= m;
    }
    return true;
}
static bool get(void *to, uint32_t at, uint32_t n) {
    uint8_t *d = to;
    while (n) {
        if (at >= buf_at && at < buf_at + buf_len) {
            uint32_t m = buf_at + buf_len - at; if (m > n) m = n;
            memcpy(d, buf + (at - buf_at), m); d += m; at += m; n -= m;
        } else if (n >= BUF) {
            uint32_t m = n & ~2047;
            if ((uintptr_t)d & 31) {                    /* the drive wants whole cache lines */
                m = BUF; buf_len = 0;
                if (!raw(buf, at, m)) return false;
                memcpy(d, buf, m);
            } else if (!raw(d, at, m)) return false;
            d += m; at += m; n -= m;
        } else {
            uint32_t start = at & ~2047;
            buf_len = 0;
            if (fs_seek(pak, start, SEEK_SET) != (off_t)start) return false;
            ssize_t r = fs_read(pak, buf, BUF);
            if (r <= (ssize_t)(at - start)) return false;
            buf_at = start; buf_len = r;
        }
    }
    return true;
}
OSErr FSMakeFSSpec(short v, long d, const char *path, FSSpec *s) {
    uint32_t o, n; (void)v; (void)d;
    memset(s, 0, sizeof *s); strncpy(s->cName, path, sizeof s->cName - 1);
    if (find(path, &o, &n, "") || find(path, &o, &n, ".rsrc")) return noErr;
    if (*path == ':' && !strchr(path + 1, ':')) return noErr;       /* a folder */
    printf("CM no file %s\n", path);
    return fnfErr;
}
OSErr FSpOpenDF(const FSSpec *s, char p, short *ref) {
    uint32_t o, n; (void)p;
    if (!find(s->cName, &o, &n, "")) return fnfErr;
    for (int i = 0; i < FILES; i++) if (!files[i].used) { files[i] = (struct File){ true, o, n, 0 }; *ref = i; return noErr; }
    return ioErr;
}
OSErr FSClose(short r) { files[r].used = false; return noErr; }
OSErr GetEOF(short r, long *n) { *n = files[r].size; return noErr; }
OSErr SetFPos(short r, short mode, long p) { files[r].pos = mode == fsFromLEOF ? files[r].size + p : mode == fsFromMark ? files[r].pos + p : (uint32_t)p; return noErr; }
OSErr FSRead(short r, long *n, Ptr to) {
    struct File *f = &files[r]; uint32_t left = f->size - f->pos, m = *n; bool end = m > left;
    if (end) m = left;
    if (!get(to, f->base + f->pos, m)) { *n = 0; return ioErr; }
    f->pos += m; *n = m;
    return end ? eofErr : noErr;
}
void dc_file_place(short r, uint32_t *off, uint32_t *size) { *off = files[r].base; *size = files[r].size; }

/* -------------------------------------------------------- resources */
static struct { uint8_t *map; uint32_t base, data; } res;       /* one file at a time */
static OSErr res_err;
OSErr ResError(void) { return res_err; }
short FSpOpenResFile(const FSSpec *s, char p) {
    uint32_t o, n, at = 0; uint8_t h[26 + 12 * 8], r[16]; (void)p;
    res_err = fnfErr;
    if (!find(s->cName, &o, &n, ".rsrc") || !get(h, o, sizeof h) || UnpackU32BE(h) != 0x00051607) return -1;
    for (int i = 0, k = UnpackU16BE(h + 24); i < k && i < 8; i++) if (UnpackU32BE(h + 26 + 12 * i) == 2) at = UnpackU32BE(h + 30 + 12 * i);
    if (!at || !get(r, o + at, 16)) return -1;
    if (res.map) free(res.map);
    uint32_t len = UnpackU32BE(r + 12);
    res.base = o + at; res.data = o + at + UnpackU32BE(r); res.map = malloc(len);
    if (!res.map || !get(res.map, res.base + UnpackU32BE(r + 4), len)) return -1;
    res_err = noErr;
    return 1000;
}
void CloseResFile(short r) { (void)r; free(res.map); res.map = NULL; }
Handle GetResource(ResType type, short id) {
    res_err = resNotFound;
    if (!res.map) return NULL;
    const uint8_t *types = res.map + UnpackU16BE(res.map + 24);
    for (int i = 0, n = (int16_t)UnpackU16BE(types) + 1; i < n; i++) {
        const uint8_t *t = types + 2 + 8 * i;
        if (UnpackU32BE(t) != type) continue;
        const uint8_t *r = types + UnpackU16BE(t + 6);
        for (int k = UnpackU16BE(t + 4) + 1; k--; r += 12) if (UnpackI16BE(r) == id) {
            uint32_t at = res.data + (UnpackU32BE(r + 4) & 0xffffff); uint8_t l[4];
            if (!get(l, at, 4)) return NULL;
            Handle h = NewHandle(UnpackU32BE(l));
            if (!h || !get(*h, at + 4, GetHandleSize(h))) return NULL;
            res_err = noErr;
            return h;
        }
    }
    return NULL;
}
void ReleaseResource(Handle h) { DisposeHandle(h); }

/* ---------------------------------------------------------- handles */
typedef struct { Ptr p; Size n; uint32_t pad[6]; } Block;
Handle NewHandle(Size n) {
    Block *b = malloc(sizeof *b);
    if (!b) return NULL;
    b->n = n; b->p = memalign(32, (n + 32) & ~31);
    if (!b->p) { free(b); return NULL; }
    return &b->p;
}
Handle NewHandleClear(Size n) { Handle h = NewHandle(n); if (h) memset(*h, 0, n); return h; }
Size GetHandleSize(Handle h) { return ((Block *)h)->n; }
void SetHandleSize(Handle h, Size n) {
    Block *b = (Block *)h; Ptr p = memalign(32, (n + 32) & ~31);
    if (!p) return;
    memcpy(p, b->p, n < b->n ? n : b->n); free(b->p); b->p = p; b->n = n;
}
void dc_sound_forget(void *);
void DisposeHandle(Handle h) { if (h) { if (((Block *)h)->n == 36) dc_sound_forget(*h); free(*h); free(h); } }

/* ------------------------------------------------------- big-endian */
int ByteswapInts(int size, int count, void *p) {
    if (size == 2) for (uint16_t *s = p, *e = s + count; s < e; s++) *s = __builtin_bswap16(*s);
    if (size == 4) for (uint32_t *s = p, *e = s + count; s < e; s++) *s = __builtin_bswap32(*s);
    return size * count;
}
int UnpackStructs(const char *format, int size, int count, void *to) {
    uint8_t *p = to; int all = size * count;
    while (count--) {
        uint8_t *const first = p;
        for (const char *f = format; *f; f++) {
            int n = 1;
            if (*f >= '0' && *f <= '9') { n = 0; while (*f >= '0' && *f <= '9') n = n * 10 + *f++ - '0'; }
            switch (*f) {
            case 'x': case 'b': case 'B': case 'c': case '?': p += n; break;
            case 'h': case 'H': ByteswapInts(2, n, p); p += 2 * n; break;
            case 'i': case 'I': case 'l': case 'L': case 'f': ByteswapInts(4, n, p); p += 4 * n; break;
            default: break;
            }
        }
        if (p - first != size) dc_fatal("UnpackStructs: a structure has another size");
    }
    return all;
}

/* ------------------------------------------------------------- time */
void Microseconds(UnsignedWide *t) { uint64_t u = timer_us_gettime64(); t->lo = u; t->hi = u >> 32; }
UInt32 TickCount(void) { return (UInt32)(timer_ms_gettime64() * 60 / 1000); }
void GetDateTime(unsigned long *s) { *s = rtc_unix_secs() + 2082844800u; }
_Noreturn void ExitToShell(void) { dc_save_flush(); arch_menu(); for (;;) thd_sleep(1000); }
