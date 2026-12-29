// PC only: who holds how much memory. Every block remembers its callers;
// MOH_Profile writes the totals, tools/memory.py turns addresses into names.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <execinfo.h>
#include <new>
#include <unistd.h>

extern "C" {
void *__real_malloc(size_t);
void __real_free(void *);
struct Head { unsigned size, magic; void *from[6]; };
static constexpr unsigned kMagic = 0x4d4f4831;
static Head *live[1 << 20];
static unsigned count, bytes, most;
void MOH_Profile(const char *file);

void *__wrap_malloc(size_t n) {
    static bool inside;
    Head *h = static_cast<Head *>(__real_malloc(n + sizeof(Head) + 4));
    if (!h) return nullptr;
    h->size = n; h->magic = kMagic;
    void *stack[8] = {};
    if (!inside) { inside = true; backtrace(stack, 8); inside = false; }
    memcpy(h->from, stack + 1, sizeof(h->from));
    if (count < sizeof(live) / sizeof(*live)) { live[count] = h; *reinterpret_cast<unsigned *>(reinterpret_cast<char *>(h + 1) + n) = count++; }
    else abort();
    bytes += n;
    if (bytes > most) most = bytes;
    static unsigned stop = ~0u;             // MOH_PEAK=bytes: the profile of the moment when so much is used
    if (stop == ~0u) stop = getenv("MOH_PEAK") ? atoi(getenv("MOH_PEAK")) : 0;
    if (stop && bytes >= stop) { stop = 0; MOH_Profile(getenv("MOH_PROFILE")); _exit(0); }
    return h + 1;
}
void __wrap_free(void *p) {
    if (!p) return;
    Head *h = static_cast<Head *>(p) - 1;
    if (h->magic != kMagic) { __real_free(p); return; }     // from a library
    unsigned at;
    memcpy(&at, static_cast<char *>(p) + h->size, 4);
    live[at] = live[--count];
    memcpy(reinterpret_cast<char *>(live[at] + 1) + live[at]->size, &at, 4);
    bytes -= h->size;
    h->magic = 0;
    __real_free(h);
}
void *__wrap_calloc(size_t a, size_t b) { void *p = __wrap_malloc(a * b); if (p) memset(p, 0, a * b); return p; }
void *__wrap_realloc(void *p, size_t n) {
    if (p && n <= (static_cast<Head *>(p) - 1)->size) {
        Head *h = static_cast<Head *>(p) - 1;
        memmove(static_cast<char *>(p) + n, static_cast<char *>(p) + h->size, 4);
        bytes -= h->size - n;
        h->size = n;
        return p;
    }
    void *q = __wrap_malloc(n);
    if (p && q) { size_t old = (static_cast<Head *>(p) - 1)->size; memcpy(q, p, old < n ? old : n); __wrap_free(p); }
    return q;
}
void MOH_Profile(const char *file) {
    FILE *f = fopen(file, "w");
    for (unsigned i = 0; i < count; ++i) {
        fprintf(f, "%u", live[i]->size);
        for (void *a : live[i]->from) fprintf(f, " %p", a);
        fputc('\n', f);
    }
    fclose(f);
    printf("[mem] blocks %u, bytes %u, at most %u\n", count, bytes, most);
}
}
void *operator new(size_t n) { return __wrap_malloc(n); }
void *operator new[](size_t n) { return __wrap_malloc(n); }
void operator delete(void *p) noexcept { __wrap_free(p); }
void operator delete[](void *p) noexcept { __wrap_free(p); }
void operator delete(void *p, size_t) noexcept { __wrap_free(p); }
void operator delete[](void *p, size_t) noexcept { __wrap_free(p); }
