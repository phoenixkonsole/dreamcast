/* The part of the tgf library the race needs: log, folders, files in memory. (c) 2026 Pascal Papara, GPL v3 */
#include <map>
#include <string>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <tgf.h>
#include "sdfile.h"

static std::map<std::string, std::string> files;
static const unsigned char *pack;

void sdfile_set(const char *name, const char *text) {
    if (text) files[name] = text;
    else files.erase(name);
}

/* "SDX1", count, then count times {name offset, data offset, size} sorted by name; offsets from the start */
void sdfile_pack(const void *data, size_t) { pack = data && !memcmp(data, "SDX1", 4) ? (const unsigned char *)data : nullptr; }

const char *sdfile_find(const char *name, size_t *size) {
    while (!strncmp(name, "./", 2)) name += 2;
    auto it = files.find(name);
    if (it != files.end()) { *size = it->second.size(); return it->second.data(); }
    if (!pack) return nullptr;
    const unsigned *h = (const unsigned *)pack;
    int lo = 0, hi = (int)h[1] - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        const unsigned *e = h + 2 + m * 3;
        int c = strcmp(name, (const char *)pack + e[0]);
        if (!c) { *size = e[2]; return (const char *)pack + e[1]; }
        if (c < 0) hi = m - 1; else lo = m + 1;
    }
    return nullptr;
}

FILE *sd_fopen(const char *name, const char *mode) {
    size_t n;
    if (mode[0] != 'r') return nullptr;    /* nothing is written: saves have their own way */
    if (const char *p = sdfile_find(name, &n)) return n ? fmemopen((void *)p, n, "r") : nullptr;
#ifdef __DREAMCAST__
    return nullptr;
#else
    return fopen(name, mode);
#endif
}

const char *GfLocalDir() { return ""; }
const char *GfDataDir() { return ""; }
int GfDirCreate(const char *) { return GF_DIR_CREATED; }
char *GfFileGetDirName(const char *path) {
    char *d = strdup(path), *s = strrchr(d, '/');
    *(s ? s : d) = 0;
    return d;
}

GfLogger::GfLogger() : _bfHdrCols(0), _pStream(stderr), _nLvlThresh(0), _bNeedsHeader(false) {}
GfLogger::GfLogger(const std::string &n, FILE *f, int l, unsigned h) : _strName(n), _bfHdrCols(h), _pStream(f), _nLvlThresh(l), _bNeedsHeader(false) {}
GfLogger::~GfLogger() {}
static struct DefLog : GfLogger { DefLog() : GfLogger("Default", stderr) {} } deflog;
GfLogger *GfPLogDefault = &deflog;
GfLogger *GfLogger::instance(const std::string &) { return GfPLogDefault; }
void GfLogger::fatal(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vfprintf(stderr, fmt, a);
    va_end(a);
    abort();
}
