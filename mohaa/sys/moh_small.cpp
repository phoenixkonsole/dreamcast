// The game takes and gives back hundreds of small pieces in every step, and KallistiOS locks a mutex for
// each. While it plays they come from pages of one size, in a few instructions. Not while it loads:
// then there are four times as many for a moment, and their pages would stay.
// The linker sends malloc and free here (game.mk, --wrap).
// GPL 2 or later, like the engine.
#include <kos.h>
#include <malloc.h>
#include <unistd.h>
#include <cstdint>
#include <cstring>

namespace {
constexpr unsigned kPage = 4096, kSlab = 8 * kPage, kMost = 64;
constexpr uintptr_t kRam = 0x8c000000;
struct Free { Free *next; };
uint8_t sizes[8192];                        // for each page of the memory: 0 or the size of its pieces / 8
Free *spare[kMost / 8 + 1];
char *fresh[kMost / 8 + 1], *stop[kMost / 8 + 1], *slab, *slabStop;

unsigned kind(const void *p) { const uintptr_t at = (uintptr_t(p) - kRam) / kPage; return at < sizeof(sizes) ? sizes[at] : 0; }
}

extern "C" {
void *__real_malloc(size_t);
void __real_free(void *);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
#ifdef MOH_DIRTY
// EXTRA=-DMOH_DIRTY: memory is never clean, neither new nor given back. In Flycast it starts as zeros,
// on the console with what was there before: whoever counts on zeros works only here.
static void *cleanMalloc(size_t);
static void cleanFree(void *);
static size_t room(void *p) { const unsigned k = kind(p); return k ? k * 8 : malloc_usable_size(p); }
void *__wrap_malloc(size_t n) {
    void *p = cleanMalloc(n);
    if (p) memset(p, 0xc5, room(p));
    return p;
}
void __wrap_free(void *p) {
    if (p) memset(p, 0xd6, room(p));
    cleanFree(p);
}
void MOH_dirty() {                          // everything that is free when the program starts
    uint8_t *from = static_cast<uint8_t *>(sbrk(0)), *to = reinterpret_cast<uint8_t *>(_arch_mem_top - THD_KERNEL_STACK_SIZE - 4096);
    printf("[dirty] %u KB\n", unsigned(to - from) / 1024);
    memset(from, 0xe7, to - from);
    void *p = __real_malloc(1 << 20);       // begins with what KallistiOS had already asked for
    if (p) memset(p, 0xe7, 1 << 20);
    __real_free(p);
}
void MOH_stacks() {                         // how much of each stack was never used, the lowest since the start
    thd_each([](kthread_t *t, void *) {
        const uint32_t *p = static_cast<const uint32_t *>(t->stack);
        const size_t size = t->stack_size / 4;
        size_t n = size > 1000 ? 16 : 1;    // the first ones are not clean: from the memory's own list
        while (p && n + 1 < size && p[n] == p[n + 1]) ++n;
        printf("[stack] %s: %u of %u bytes free\n", t->label, unsigned(n * 4), unsigned(size * 4));
        return 0;
    }, nullptr);
}
#define __wrap_malloc cleanMalloc
#define __wrap_free cleanFree
#define FRESH static
#else
#define FRESH
#endif
unsigned MOH_smallPages, MOH_smallUsed;
bool MOH_smallOn;

FRESH void *__wrap_malloc(size_t n) {
    if (n > kMost || !MOH_smallOn) return __real_malloc(n);
    const unsigned k = n ? (n + 7) / 8 : 1;
    const irq_mask_t old = irq_disable();
    Free *p = spare[k];
    if (p) spare[k] = p->next;
    else {
        if (fresh[k] == stop[k]) {
            if (slab == slabStop) {
                irq_restore(old);
                char *more = static_cast<char *>(memalign(kPage, kSlab));
                irq_disable();
                if (!more) { irq_restore(old); return __real_malloc(n); }
                slab = more; slabStop = more + kSlab;       // another thread may have done the same: then its rest is lost, once
            }
            sizes[(uintptr_t(slab) - kRam) / kPage] = k;
            fresh[k] = slab;
            stop[k] = slab + kPage / (k * 8) * (k * 8);
            slab += kPage;
            ++MOH_smallPages;
        }
        p = reinterpret_cast<Free *>(fresh[k]);
        fresh[k] += k * 8;
    }
    MOH_smallUsed += k * 8;
    irq_restore(old);
    return p;
}

FRESH void __wrap_free(void *p) {
    const unsigned k = kind(p);
    if (!k) { __real_free(p); return; }
    const irq_mask_t old = irq_disable();
    static_cast<Free *>(p)->next = spare[k];
    spare[k] = static_cast<Free *>(p);
    MOH_smallUsed -= k * 8;
    irq_restore(old);
}

void *__wrap_calloc(size_t a, size_t b) {
    if (!MOH_smallOn || a > kMost || b > kMost || a * b > kMost) return __real_calloc(a, b);
    void *p = __wrap_malloc(a * b);
    if (p) memset(p, 0, a * b);
    return p;
}

void *__wrap_realloc(void *p, size_t n) {
    if (!p) return __wrap_malloc(n);
    const unsigned k = kind(p);
    if (!k) return __real_realloc(p, n);
    if (n && n <= k * 8) return p;
    void *q = n ? __wrap_malloc(n) : nullptr;
    if (q) memcpy(q, p, k * 8);
    if (q || !n) __wrap_free(p);
    return q;
}
}
