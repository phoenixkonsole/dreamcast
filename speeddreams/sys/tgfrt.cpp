/* The part of the tgf library the race needs: log, folders, files in memory. (c) 2026 Pascal Papara, GPL v3 */
#include <map>
#include <string>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <tgf.h>
#include "sdfile.h"

static std::map<std::string, std::string> files;
#ifdef __DREAMCAST__
FILE *tc_open_file(const char *path);     /* torcs/sys/dc_files.cpp */
#endif

void sdfile_set(const char *name, const char *text) {
    if (text) files[name] = text;
    else files.erase(name);
}

/* tracks/circuit/x/../../../data/y is data/y */
static void straight(char *b, size_t most, const char *path) {
    size_t n = 0;
    while (*path) {
        size_t k = strcspn(path, "/");
        if (k == 2 && !strncmp(path, "..", 2)) {
            if (n) n--;
            while (n && b[n - 1] != '/') n--;
        } else if (k && !(k == 1 && *path == '.') && n + k + 2 < most) {
            memcpy(b + n, path, k);
            n += k;
            if (path[k]) b[n++] = '/';
        }
        path += k + (path[k] == '/');
    }
    b[n] = 0;
}

FILE *sd_fopen(const char *name, const char *mode) {
    char b[256];
    if (mode[0] != 'r') return nullptr;    /* nothing is written: saves have their own way */
    straight(b, sizeof b, name);
    auto it = files.find(b);
    if (it != files.end()) return fmemopen((void *)it->second.data(), it->second.size(), "r");
#ifdef __DREAMCAST__
    return tc_open_file(b);                /* the packed texts of the disc */
#else
    return fopen(b, mode);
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
