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
static uint32_t flat_start, flat_end, code_end, flat_asked;
static uint8_t *flat_mem;
static uint32_t fl32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void flat_begin(qwin *w, const uint8_t *b, uint32_t n)
{
    uint32_t pe, img, fixed, room, total, vid, a;
    const uint8_t *o;
    qw_flat_image = 0;
    if (n < 0x40 || b[0] != 'M' || b[1] != 'Z' || getenv("QRX_NOFLAT")) return;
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
}
static void flat_go(qwin *w)
{
    if (!qw_flat_image) return;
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
/* Games ask for a big block, and for a smaller one when there is none: better that than slow memory.
 * Room for pictures stays. A program that goes on asking gets it in the end. */
static int flat_tight(const qwin *w, uint32_t n)
{ return w->cpu.flat && !w->heap_limit && n >= 0x100000u && w->heap_top + n + 0x220000u > flat_end && flat_asked++ < 64; }
/* the heap leaves the piece: the rest of it is free memory again */
static void flat_full(qwin *w)
{
    uint32_t top = (w->heap_top + 0xFFFFu) & ~0xFFFFu;
    if (!qw_flat_image || qw_hole_lo != flat_end) return;
    x86_unflat(&w->cpu, "the heap is larger than that", w->heap_top);
    if (top >= flat_end) return;
    x86_unmap(&w->cpu, top, flat_end - top);
    if (realloc(flat_mem, top - qw_flat_image) != flat_mem) abort();            /* (qrx_realloc: a block that shrinks stays) */
    flat_end = top;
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
