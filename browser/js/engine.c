/* QuickJS as one file of NetSurf, with its own memory management
 * (c) 2026 Pascal Papara, MIT licence as QuickJS */
#pragma GCC optimize ("wrapv")
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wredundant-decls"
#pragma GCC diagnostic ignored "-Wstrict-prototypes"
#pragma GCC diagnostic ignored "-Wmissing-prototypes"
#pragma GCC diagnostic ignored "-Wmissing-declarations"
#pragma GCC diagnostic ignored "-Wnested-externs"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wcast-align"
#pragma GCC diagnostic ignored "-Wwrite-strings"
#pragma GCC diagnostic ignored "-Wuninitialized"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#undef small    /* NetSurf defines it for the whole program */
#define CONFIG_VERSION "2025-09-13"
#include "quickjs.c"
#include "engine.h"

/*
 * All memory of a page comes from here. Small blocks of 25 sizes are cut from
 * pieces of 16 KB and never joined again; to free everything only the pieces
 * and the large blocks have to go. That is faster than malloc(), which has to
 * lock, and a page can not leave anything behind.
 */
#define PIECE 16384
#define SMALL 256               /* the largest small block, with its head */
/* blocks have an address of 8 n + 4 or 8 n, the word before is the size */

struct mem_large {
    struct mem_large *next, *prev;
    uint32_t pad, size;
};

struct js_mem {
    void *free[SMALL / 8 + 1];
    char *at, *end;
    struct mem_piece { struct mem_piece *next; uint32_t pad; } *pieces;
    struct mem_large large;
};

#undef malloc
#undef free
#undef realloc

static no_inline void *mem_more(struct js_mem *m, unsigned n)
{
    struct mem_piece *p;
    uint32_t *b;

    if (m->end - m->at < (ptrdiff_t)n * 8) {
        /* what is left over goes to the free blocks */
        unsigned rest = (m->end - m->at) / 8;
        if (rest >= 2) {
            b = (uint32_t *)m->at;
            b[0] = rest * 8;
            *(void **)(b + 1) = m->free[rest];
            m->free[rest] = b + 1;
        }
        p = malloc(PIECE);
        if (p == NULL) {
            m->at = m->end = NULL;
            return NULL;
        }
        p->next = m->pieces;
        m->pieces = p;
        m->at = (char *)(p + 1);
        m->end = (char *)p + PIECE - 8;
    }
    b = (uint32_t *)m->at;
    m->at += n * 8;
    b[0] = n * 8;
    return b + 1;
}

static void *mem_malloc(JSMallocState *s, size_t size)
{
    struct js_mem *m = s->opaque;
    void *b;

    if (unlikely(s->malloc_size + size > s->malloc_limit))
        return NULL;
    if (likely(size <= SMALL - 4)) {
        unsigned n = (size + 4 + 7) / 8;
        b = m->free[n];
        if (likely(b != NULL))
            m->free[n] = *(void **)b;
        else if ((b = mem_more(m, n)) == NULL)
            return NULL;
        s->malloc_size += n * 8;
    } else {
        struct mem_large *l;
        size = (size + 7) & ~7;
        l = malloc(sizeof(*l) + size);
        if (l == NULL)
            return NULL;
        l->size = size + sizeof(*l);
        l->next = m->large.next;
        l->prev = &m->large;
        l->next->prev = l;
        m->large.next = l;
        s->malloc_size += l->size;
        b = l + 1;
    }
    s->malloc_count++;
    return b;
}

static void mem_free(JSMallocState *s, void *b)
{
    struct js_mem *m = s->opaque;
    uint32_t size;

    if (b == NULL)
        return;
    size = ((uint32_t *)b)[-1];
    s->malloc_count--;
    s->malloc_size -= size;
    if (likely(size <= SMALL)) {
        *(void **)b = m->free[size / 8];
        m->free[size / 8] = b;
    } else {
        struct mem_large *l = (struct mem_large *)b - 1;
        l->next->prev = l->prev;
        l->prev->next = l->next;
        free(l);
    }
}

static size_t mem_usable(const void *b)
{
    uint32_t size = b ? ((const uint32_t *)b)[-1] : 0;
    return size == 0 ? 0 : size <= SMALL ? size - 4 : size - sizeof(struct mem_large);
}

static void *mem_realloc(JSMallocState *s, void *b, size_t size)
{
    size_t old;
    void *n;

    if (b == NULL)
        return size ? mem_malloc(s, size) : NULL;
    if (size == 0) {
        mem_free(s, b);
        return NULL;
    }
    old = mem_usable(b);
    if (size <= old && size > old / 2)
        return b;
    if (old > SMALL && size > SMALL) {
        struct mem_large *l = (struct mem_large *)b - 1, *g;
        size = (size + 7) & ~7;
        if (s->malloc_size + size - old > s->malloc_limit)
            return NULL;
        g = realloc(l, sizeof(*l) + size);
        if (g == NULL)
            return NULL;
        s->malloc_size += size + sizeof(*g) - g->size;
        g->size = size + sizeof(*g);
        g->next->prev = g->prev->next = g;
        return g + 1;
    }
    n = mem_malloc(s, size);
    if (n == NULL)
        return NULL;
    memcpy(n, b, size < old ? size : old);
    mem_free(s, b);
    return n;
}

static const JSMallocFunctions mem_functions = {
    mem_malloc, mem_free, mem_realloc, mem_usable
};

JSRuntime *js_engine_new(void)
{
    struct js_mem *m = calloc(1, sizeof(*m));
    JSRuntime *rt;

    if (m == NULL)
        return NULL;
    m->large.next = m->large.prev = &m->large;
    rt = JS_NewRuntime2(&mem_functions, m);
    if (rt == NULL)
        free(m);
    return rt;
}

void js_engine_drop(JSRuntime *rt)
{
    struct js_mem *m = rt->malloc_state.opaque;
    struct mem_piece *p;
    struct mem_large *l;
#ifdef JS_JIT
    struct list_head *el;

    list_for_each(el, &rt->gc_obj_list) {
        JSGCObjectHeader *h = list_entry(el, JSGCObjectHeader, link);
        if (h->gc_obj_type == JS_GC_OBJ_TYPE_FUNCTION_BYTECODE)
            js_jit_free(rt, (JSFunctionBytecode *)h);
    }
#endif
    while ((l = m->large.next) != &m->large) {
        m->large.next = l->next;
        free(l);
    }
    while ((p = m->pieces) != NULL) {
        m->pieces = p->next;
        free(p);
    }
    free(m);
}

size_t js_engine_memory(JSRuntime *rt)
{
    return rt->malloc_state.malloc_size;
}

int js_engine_only_ref(JSValueConst v)
{
    JSObject *p = JS_VALUE_GET_OBJ(v);
    return p->header.ref_count == 1 && p->shape->prop_count == 0;
}

void js_engine_jit(bool on)
{
#ifdef JS_JIT
    js_jit_on = on;
#endif
}

void js_engine_tell(JSRuntime *rt)
{
    printf("JS: memory %u KB", (unsigned)(js_engine_memory(rt) / 1024));
#ifdef JS_JIT
    printf(", %s: %d functions translated, %d not, %d KB, now %u KB, %d wrong guesses",
           js_jit_on ? "JIT" : "no JIT", js_jit_stat[0], js_jit_stat[3], js_jit_stat[1] / 1024,
           (unsigned)jit_memory / 1024, js_jit_stat[2]);
#endif
    printf("\n");
}
