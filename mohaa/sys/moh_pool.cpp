// One copy of every text and of equal data, for descriptions of figures. They
// stay until the program ends: the next map needs most of them again.
// GPL 2 or later, like the engine.
#include <cstdlib>
#include <cstring>
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"

struct Entry { Entry *next; unsigned hash; int size; };     // the data follows
static Entry *table[1024];
static char *room;
static int left;

static void *Find(const void *data, int size) {
    if (!size) return nullptr;
    unsigned h = 2166136261u;
    for (int i = 0; i < size; ++i) h = (h ^ static_cast<const unsigned char *>(data)[i]) * 16777619u;
    Entry *&first = table[(h ^ h >> 12) & 1023];
    for (Entry *e = first; e; e = e->next) if (e->hash == h && e->size == size && !memcmp(e + 1, data, size)) return e + 1;
    int need = sizeof(Entry) + ((size + 3) & ~3);
    if (need > left) {
        left = need > 16000 ? need : 16000;
        room = static_cast<char *>(malloc(left));
        if (!room) Com_Error(ERR_FATAL, "no memory for descriptions");
    }
    Entry *e = reinterpret_cast<Entry *>(room);
    room += need;
    left -= need;
    e->hash = h;
    e->size = size;
    e->next = first;
    first = e;
    memcpy(e + 1, data, size);
    return e + 1;
}

extern "C" const char *MOH_String(const char *text) { return static_cast<const char *>(Find(text, strlen(text) + 1)); }
extern "C" void *MOH_Record(const void *data, int size) { return Find(data, size); }
