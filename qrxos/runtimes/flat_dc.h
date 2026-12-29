/* Flat memory for Windows programs (included by hle.c; what it is: jit86.h).
 * A program that can be relocated gets one piece of the Dreamcast's memory: its image first, then the
 * system's data, the stack and the heap, all at the addresses where they really are. When the heap is
 * full, what is left of the piece goes back and the heap goes on at QW_HEAP_BASE, with tested accesses. */
#include <malloc.h>
#define FLAT_KEEP (2500u * 1024)        /* for the runtime: translated code, pictures, sounds, files */
#define FLAT_STACK 0x40000u
#define FLAT_SYS 0x18000u               /* the pages below */
struct qw_places qw_at = { 0x7F000000u, 0x00010000u, 0x00300000u, 0x00100000u, 0x7FFDE000u, 0x7FFD0000u, 0x00020000u, 0x00022000u, 0x01000000u };
uint32_t qw_flat_image, qw_flat_room;   /* where the image goes, and how much it may be; 0: ordinary memory */
int qw_mmx;                             /* --mmx: say that the CPU has MMX and SSE */
int qw_paged;                           /* --paged: no flat memory. Slower, but every free page of the machine is the program's */
static uint32_t flat_start, flat_end, code_end, flat_asked;
static uint8_t *flat_mem;
static qwin *flat_w;
int qw_flat_give(size_t n);
static uint32_t fl32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void flat_begin(qwin *w, const uint8_t *b, uint32_t n)
{
    uint32_t pe, img, fixed, room, total, vid, a;
    const uint8_t *o;
    qw_flat_image = 0;
    if (n < 0x40 || b[0] != 'M' || b[1] != 'Z' || qw_paged) return;
    pe = fl32(b + 0x3C);
    if (n < 0x200 || pe > n - 0x100 || memcmp(b + pe, "PE\0\0", 4)) return;
    o = b + pe + 24;
    if (!fl32(o + 140) || !fl32(o + 136)) return;               /* it can only be where it wants to be */
    img = (fl32(o + 56) + 0xFFFFu) & ~0xFFFFu;
    fixed = img + FLAT_SYS + FLAT_STACK;
    qrx_meminfo(&room, &total, &vid);
    if (img > 0x800000u || room < fixed + FLAT_KEEP + 0x80000u) return;
    room = (room - FLAT_KEEP) & ~0xFFFFu;
    for (flat_mem = NULL; room >= fixed + 0x80000u && !(flat_mem = (uint8_t *)memalign(0x10000, room)); room -= 0x20000u) {}
    if (!flat_mem) return;
    memset(flat_mem, 0, room);
    a = (uint32_t)(uintptr_t)flat_mem & 0x1FFFFFFFu;            /* the same memory, cached too, below 2 GB */
    if (!x86_map_ext(&w->cpu, a, room, (uint8_t *)(uintptr_t)a, 1)) { free(flat_mem); return; }
    qw_flat_image = a; qw_flat_room = img;
    a += img;
    qw_at.data = a; qw_at.param = a + 0x10000u; qw_at.ldr = a + 0x12000u; qw_at.teb = a + 0x14000u; qw_at.peb = a + 0x16000u; qw_at.thunk = a + 0x17000u;
    qw_at.thunks = 0x1000u;
    a += FLAT_SYS;
    qw_at.stack_size = FLAT_STACK; qw_at.stack_top = a + FLAT_STACK;
    flat_start = a + FLAT_STACK; flat_end = qw_flat_image + room;
}
/* behind the other settings of the heap */
static void flat_heap(qwin *w)
{
    if (!qw_flat_image) return;
    w->heap_top = w->heap_mapped = flat_start;
    qw_hole_lo = flat_end; qw_hole_hi = QW_HEAP_BASE;           /* it goes on there */
    flat_w = w; qrx_low_memory(qw_flat_give);
}
static void flat_go(qwin *w)
{
    if (!qw_flat_image) { x86_pack(&w->cpu); qrx_low_memory(x86_pack_give); return; }
    x86_flat(&w->cpu, (code_end + X86_PAGE_MASK) & ~X86_PAGE_MASK);
    if (w->verbose) { uint32_t f, a, v; qrx_meminfo(&f, &a, &v); qw_log(w, "flat memory: image %08x, code up to %08x, heap %08x-%08x; %lu KB left besides", qw_flat_image, code_end, w->heap_top, flat_end, (unsigned long)f / 1024); }
}
/* what GlobalMemoryStatus says: programs take that much, and it should be fast memory */
uint32_t qw_flat_free(void *p)
{
    qwin *w = (qwin *)p;
    uint32_t n = w->cpu.flat ? qw_hole_lo - w->heap_top : 0;
    return n > 0x280000u ? (n - 0x140000u) & ~0xFFFFu : 9u << 20;
}
/* the end of the piece goes back to the system */
static void flat_cut(qwin *w, uint32_t top)
{
    x86_unmap(&w->cpu, top, flat_end - top);
    if (realloc(flat_mem, top - qw_flat_image) != flat_mem) abort();            /* (qrx_realloc: a block that shrinks stays) */
    flat_end = top;
}
/* the runtime or the system needs memory (qrx_low_memory) */
int qw_flat_give(size_t n)
{
    uint32_t low = (flat_w->heap_top + 0x4FFFFu) & ~0xFFFFu, top;
    if (!qw_flat_image || qw_hole_lo != flat_end || flat_w->heap_limit || flat_end <= low || flat_end - low < n) return 0;
    top = (flat_end - (uint32_t)n - 0x40000u) & ~0xFFFFu;
    flat_cut(flat_w, top > low ? top : low);
    qw_hole_lo = flat_end;
    return 1;
}
/* for the picture of a window; when DirectDraw has the whole screen, its pictures need the memory more */
int qw_flat_picture(int pw, int ph)
{
    int i;
    if (!qw_flat_image) return x86_pack_room((size_t)pw * (size_t)ph * 4 + 4096);
    for (i = 0; flat_w && i < QW_MAXWND; i++) if (flat_w->wnd[i].used && flat_w->wnd[i].fs_w > 0) return 0;
    /* and the program needs to have some left: outside of the piece everything is several times slower */
    if (!flat_w || flat_end < flat_w->heap_top + (size_t)pw * (size_t)ph * 4 + 0xC0000u) return 0;
    return qw_flat_give((size_t)pw * (size_t)ph * 4 + 4096);
}
/* Address space without memory, as the C library's heap takes it: 4 MB, of which it uses a little. That
 * little is a block above the piece, at its real address again; whatever is needed behind it are pages
 * from elsewhere, and the end of flat memory. */
#define FLAT_RESERVE 0x50000u
static uint32_t res_at, res_n;
uint32_t qw_flat_reserve(qwin *w, uint32_t n)
{
    static int done;
    uint32_t a, had = flat_end;
    uint8_t *p, *lower[8];
    int low = 0;
    if (!w->cpu.flat || done || n < 0x400000u || qw_hole_lo != flat_end || w->heap_limit || w->heap_top + 0x180000u > flat_end) return 0;
    done = 1;
    flat_cut(w, flat_end - FLAT_RESERVE - 0x30000u);             /* (room to find an aligned place) */
    qw_hole_lo = flat_end;
    for (;;) {
        p = (uint8_t *)memalign(0x10000, FLAT_RESERVE); a = (uint32_t)(uintptr_t)p & 0x1FFFFFFFu;
        if (!p || a >= flat_end || low == 8) break;
        lower[low++] = p; p = NULL;                             /* the rest would lie across the piece */
    }
    if (p && a < flat_end) { free(p); p = NULL; }
    while (low) free(lower[--low]);
    if (!p || !x86_map_ext(&w->cpu, a, FLAT_RESERVE, (uint8_t *)(uintptr_t)a, 1)) { if (w->verbose) qw_log(w, "no place for a reservation above %08x: %08x", had, a); free(p); return 0; }
    memset(p, 0, FLAT_RESERVE);
    res_at = a; res_n = n;
    return a;
}
/* memory for a part of it: 0 it is no part */
uint32_t qw_flat_commit(qwin *w, uint32_t a, uint32_t n)
{
    uint32_t p;
    if (!res_n || a - res_at >= res_n) return 0;
    for (p = a & ~X86_PAGE_MASK; p < a + n && p - res_at < res_n; p += X86_PAGE_SIZE) if (!x86_is_mapped(&w->cpu, p) && !x86_map(&w->cpu, p, X86_PAGE_SIZE, 1)) return 0;
    return a & ~X86_PAGE_MASK;
}
/* The piece is full, but there is other memory: a big block can be there, also at its real address. */
#define FLAT_SPARE 0x90000u
static struct { uint32_t a; void *p; } extra[16];
static int flat_fits(uint32_t n)
{
    uint32_t f, t, v;
    void *p;
    qrx_meminfo(&f, &t, &v);
    if (f < n + FLAT_SPARE || !(p = memalign(X86_PAGE_SIZE, n + X86_PAGE_SIZE))) return 0;
    free(p);
    return 1;
}
static int flat_can(uint32_t n)
{
    int i, whole = 0, gone = 0;
    if (n < 0x8000u || extra[15].p) return 0;
    if (flat_fits(n)) return 1;
    /* While DirectDraw has the whole screen nobody sees the pictures of the windows (1 MB for 640 x 400), and they are
     * drawn again when they are needed. Doom 95 needs that memory: without it all of it gets several times slower. */
    for (i = 0; flat_w && i < QW_MAXWND; i++) if (flat_w->wnd[i].used && flat_w->wnd[i].fs_w > 0) whole = 1;
    for (i = 1; whole && i < QW_MAXWND; i++) if (flat_w->wnd[i].used && flat_w->wnd[i].surf.pix) { free(flat_w->wnd[i].surf.pix); flat_w->wnd[i].surf.pix = NULL; gone = 1; }
    return gone && flat_fits(n);
}
static uint32_t flat_extra(qwin *w, uint32_t n)
{
    void *lower[6];
    int i, low = 0;
    uint32_t a;
    if (!w->cpu.flat || w->heap_limit || w->heap_top + n + 32u <= qw_hole_lo || !flat_can(n)) return 0;
    for (i = 0; extra[i].p; i++) {}
    n = (n + X86_PAGE_MASK) & ~X86_PAGE_MASK;
    /* writes below the piece are slow, as the program's code is below its data: better a place above */
    while ((extra[i].p = memalign(X86_PAGE_SIZE, n)) && ((uint32_t)(uintptr_t)extra[i].p & 0x1FFFFFFFu) < flat_start && low < 6) lower[low++] = extra[i].p;
    if (!extra[i].p && low) extra[i].p = lower[--low];
    while (low) free(lower[--low]);
    if (!extra[i].p) return 0;
    extra[i].a = a = (uint32_t)(uintptr_t)extra[i].p & 0x1FFFFFFFu;
    if (x86_is_mapped(&w->cpu, a) || x86_is_mapped(&w->cpu, a + n - 1) || (res_n && a < res_at + res_n && res_at < a + n) || !x86_map_ext(&w->cpu, a, n, (uint8_t *)(uintptr_t)a, 1)) { free(extra[i].p); extra[i].p = NULL; return 0; }
    memset(extra[i].p, 0, n);                                    /* (new memory of the heap is zero) */
    return a;
}
/* Games ask for a big block, and for a smaller one when there is none: better that than slow memory, and
 * room for pictures stays. The first question does not show it, so that one gets what there is. */
static int flat_tight(const qwin *w, uint32_t n)
{
    static uint32_t last;
    uint32_t f, a, v, room;
    if (!w->cpu.flat || w->heap_limit || n < 0x100000u || flat_asked >= 64) return 0;
    qrx_meminfo(&f, &a, &v);
    room = flat_end - w->heap_top;
    if (flat_asked && n < last ? n + 0x220000u > room : n > room && n + 0x100000u > room + f) { flat_asked++; last = n; return 1; }
    return 0;
}
/* the heap leaves the piece: the rest of it is free memory again */
static void flat_full(qwin *w)
{
    uint32_t top = (w->heap_top + 0xFFFFu) & ~0xFFFFu;
    if (!qw_flat_image || qw_hole_lo != flat_end) return;
    x86_unflat(&w->cpu, "the heap is larger than that", w->heap_top);
    if (top < flat_end) flat_cut(w, top);
}
/* the end of the code at the start of an image */
static void flat_code(const uint8_t *b, uint32_t base)
{
    uint32_t pe = fl32(b + 0x3C), i;
    const uint8_t *s = b + pe + 24 + (b[pe + 20] | b[pe + 21] << 8);
    for (i = 0; i < b[pe + 6]; i++, s += 40) if (fl32(s + 36) & 0x20000020u) {
        uint32_t n = fl32(s + 8), raw = fl32(s + 16), end = base + fl32(s + 12) + (n > raw ? n : raw);       /* (Watcom writes only one of them) */
        if (end > code_end) code_end = end;
    }
}
static int flat_extra_free(qwin *w, uint32_t a)
{
    qblk **pp, *b;
    int i;
    for (i = 0; i < 16 && !(extra[i].p && extra[i].a == a); i++) {}
    if (i == 16) return 0;
    for (pp = &g_hash[hb(a)]; (b = *pp); pp = &b->next) if (b->a == a) {
        *pp = b->next;
        qw_heap_live -= b->n; qw_heap_frees++;
        g_cls_live[b->n <= QW_SMALL_MAX ? b->n / 16u : QW_SMALL_MAX / 16u + 1u]--;
        x86_unmap(&w->cpu, a, b->n);
        free(b);
        break;
    }
    free(extra[i].p); extra[i].p = NULL;
    return 1;
}
