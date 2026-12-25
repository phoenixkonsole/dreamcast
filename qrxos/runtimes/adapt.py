#!/usr/bin/env python3
"""Copies QRX OS One's runtimes and fits them to the Dreamcast: 16 MB of memory, no process stack
of megabytes, the desktop's windows. Every change is an exact text that has to be found.

    adapt.py QRXOSONE OUTDIR
"""
import glob
import os
import sys

if len(sys.argv) != 3 or not os.path.isdir(sys.argv[1] + '/qrx-os-one'):
    sys.exit('Give the folder of QRX OS One: make QRXOSONE=/path/to/qrxosone')
src, out = sys.argv[1], sys.argv[2]
here = os.path.dirname(os.path.abspath(__file__))
x86 = glob.glob(src + '/qrx-os-one/*/x86-runtime-22.5.12')[0]


def copy(path, to, *subs, end=None):
    s = open(path, encoding='latin1').read()
    if end:
        s = s[:s.index(end)]
    for a, b in subs:
        if a not in s:
            sys.exit(f'{path}: the text to change is gone: {a!r}')
        s = s.replace(a, b)
    os.makedirs(os.path.dirname(f'{out}/{to}'), exist_ok=True)
    if not os.path.exists(f'{out}/{to}') or open(f'{out}/{to}', encoding='latin1').read() != s:
        open(f'{out}/{to}', 'w', encoding='latin1').write(s)


def tree(sub, changes):
    for f in sorted(glob.glob(f'{x86}/{sub}/*.[ch]')):
        n = os.path.basename(f)
        copy(f, f'{sub}/{n}', *changes.pop(n, []))
    if changes:
        sys.exit(f'{sub}: no file {list(changes)}')


# ---- the x86 interpreter
# the SH-4 reaches 60 bytes from a pointer in one instruction: what every x86 instruction touches comes first
hot = '''    uint32_t f_lo, f_lim;
    uint8_t *f_base;
    uint32_t left;                       /* instructions until the budget fault (32-bit: cheap on m68k) */
    uint32_t lbase;                      /* value of left when icount was last brought up to date */
'''
flags = '    uint32_t lf_res, lf_a, lf_b, lf_cf;\n'
tables = '''    uint32_t tlb_rtag[64], tlb_wtag[64];
    uint8_t *tlb_rptr[64], *tlb_wptr[64];
'''
# a page costs memory from the first use on: programs reserve megabytes they never touch
lazy = [
    ('void x86_free(x86cpu *c)\n{', '''static uint8_t x86_nothing[X86_PAGE_SIZE] __attribute__((aligned(32)));      /* what an unused page shows */
static unsigned x86_pages;
/* pages in texture memory, once the main memory runs out: never given back before the end */
#define PG_SPARE(m) (((uintptr_t)(m) & 0xFF000000u) == 0x84000000u)
static uint8_t *x86_spare;               /* free ones, each with the next in front */
#ifdef QRX_DC
extern void *qrx_spare_memory(size_t *n);
extern void qrx_meminfo(uint32_t *f, uint32_t *t, uint32_t *v);
static uint8_t *spare_page(void)
{
    uint8_t *m = x86_spare;
    size_t n;
    if (!m) {
        if (!(m = qrx_spare_memory(&n))) return NULL;
        for (; n >= X86_PAGE_SIZE; n -= X86_PAGE_SIZE, m += X86_PAGE_SIZE) { *(uint8_t **)m = x86_spare; x86_spare = m; }
        m = x86_spare;
    }
    x86_spare = *(uint8_t **)m;
    memset(m, 0, X86_PAGE_SIZE);
    return m;
}
static uint8_t *new_page(void)
{
    static unsigned n; static int scarce;
    uint8_t *m;
    if (!(n++ & 15)) { uint32_t f; qrx_meminfo(&f, NULL, NULL); scarce = f < 1024u * 1024u; }
    if (scarce && (m = spare_page())) return m;
    m = (uint8_t *)calloc(1, X86_PAGE_SIZE);
    return m ? m : spare_page();
}
#else
static uint8_t *new_page(void) { return (uint8_t *)calloc(1, X86_PAGE_SIZE); }
#endif
static void PG_FREE(x86page *p)
{
    if (p->mem == x86_nothing) return;
    x86_pages--;
    if (PG_SPARE(p->mem)) { *(uint8_t **)p->mem = x86_spare; x86_spare = p->mem; }
    else free(p->mem);
}
static void x86_full(void)
{
    static int said;
    if (!said++) fprintf(stderr, "qrx: the memory of the Dreamcast is full (%u KB of it are the program's own)\\n", x86_pages * (X86_PAGE_SIZE / 1024u));
}
static int pg_own(x86page *p)
{
    uint8_t *m;
    if (p->mem != x86_nothing) return 1;
    if (!(m = new_page())) { x86_full(); return 0; }
    p->mem = m; x86_pages++;
    return 1;
}
int x86_page_unused(const x86page *p) { return p->mem == x86_nothing; }
void x86_free(x86cpu *c)
{'''),
    ('if (!(c->dir[i][j].flags & X86_PG_EXT)) free(c->dir[i][j].mem);', 'if (!(c->dir[i][j].flags & X86_PG_EXT)) PG_FREE(&c->dir[i][j]);'),
    ('        if (!t->mem) {\n            t->mem = (uint8_t *)calloc(1, X86_PAGE_SIZE);\n            if (!t->mem) return 0;\n        }\n', '        if (!t->mem) { x86_unflat(c, "memory elsewhere", a); t->mem = x86_nothing; }\n'),
    ('if (t->mem && !(t->flags & X86_PG_EXT)) free(t->mem);', 'if (t->mem && !(t->flags & X86_PG_EXT)) PG_FREE(t);'),
    ('if (!(p->flags & X86_PG_EXT)) free(p->mem);', 'if (!(p->flags & X86_PG_EXT)) PG_FREE(p);'),
    ('{ x86page *p = pg(c, a); return p ? p->mem + (a & X86_PAGE_MASK) : NULL; }', '{ x86page *p = pg(c, a); return p && pg_own(p) ? p->mem + (a & X86_PAGE_MASK) : NULL; }'),
    ('        memcpy(p->mem + off, s, k);\n', '''        if (p->mem == x86_nothing) {
            uint32_t z = 0;
            while (z < k && !s[z]) z++;
            if (z == k) goto next;              /* zeros where zeros are */
            if (!pg_own(p)) return 0;
        }
        memcpy(p->mem + off, s, k);
    next:
'''),
    ('    if (!p) FAULT(c, X86_FAULT_PAGE, a, "read from unmapped memory");\n', '    if (!p) FAULT(c, X86_FAULT_PAGE, a, "read from unmapped memory");\n    if (p->mem == x86_nothing) return x86_nothing + (a & X86_PAGE_MASK);      /* reading does not use a page up */\n'),
    ('p ? "write to read-only memory" : "write to unmapped memory");\n', 'p ? "write to read-only memory" : "write to unmapped memory");\n    if (!pg_own(p)) FAULT(c, X86_FAULT_PAGE, a, "the memory of the Dreamcast is full");\n'),
    ('x86page *p = pg(c, a); if (!p) return 0; if (p->flags & X86_PG_CODE)', 'x86page *p = pg(c, a); if (!p || (!v && p->mem == x86_nothing)) return p != NULL; if (!pg_own(p)) return 0; if (p->flags & X86_PG_CODE)'),
]
tree('core', {
    'qrx86core.h': [(hot, ''), ('    int lf_op, lf_sz;\n', '    int16_t lf_op, lf_sz;\n'),
                    ('int      x86_push(x86cpu *c, uint32_t v);', '''/* flat memory: a program loaded where its memory really is (jit86.h). Pages put anywhere else end that */
#define X86_PG_TEXT 16u    /* code of a library, which nobody writes to */
void     x86_flat(x86cpu *c, uint32_t end);
void     x86_unflat(x86cpu *c, const char *why, uint32_t a);
void     x86_text(x86cpu *c, uint32_t a, uint32_t n, int change);
int      x86_push(x86cpu *c, uint32_t v);'''),
                    ('int      x86_push(x86cpu *c, uint32_t v);', '/* the host writes n bytes at a itself: translated code there goes */\nvoid     x86_host_writes(x86cpu *c, uint32_t a, uint32_t n);\nvoid     x86_page_moves(x86cpu *c, uint32_t a);\nint      x86_push(x86cpu *c, uint32_t v);'),
                    (flags, flags + '    /* the translator (jit86.h): its code reaches these */\n    int32_t j_left; uint32_t *j_tab, j_bail, j_link; struct j86_state *j_state; int j_off;\n    uint32_t j_r5; int flat;\n' + hot + '    uint32_t yield_left;\n    void (*yield_hook)(x86cpu *c);\n    int door, hostrun;\n'),
                    ('    x86page *dir[1024];\n', ''), (tables, ''),
                    ('    int door;\n    uint32_t (*door_alloc)', '    uint32_t (*door_alloc)'),
                    ('    void (*yield_hook)(x86cpu *c);       /* lets other guest threads run between door quanta */\n', ''),
                    ("    uint32_t yield_left;                /* without a door: instructions until yield_hook runs again */\n", ''),
                    ("    int hostrun;                        /* QRX OS One 64: x86 code runs on the host (board service 17), nothing else */\n", ''),
                    ('    uint64_t (*tsc_hook)(x86cpu *c);\n', '    uint64_t (*tsc_hook)(x86cpu *c);\n' + tables + '    x86page *dir[1024];\n')],
    'qrx86core.c': [
        ('uint32_t x86_rd32(x86cpu *c, uint32_t a) { return', 'uint32_t x86_rd32(x86cpu *c, uint32_t a) { if (!(a & 3)) { x86page *p = pg(c, a); return p ? *(uint32_t *)(void *)(p->mem + (a & X86_PAGE_MASK)) : 0; } return'),
        ('int x86_wr32(x86cpu *c, uint32_t a, uint32_t v) { return', 'int x86_wr32(x86cpu *c, uint32_t a, uint32_t v) { if (!(a & 3)) { x86page *p = pg(c, a); if (p && !(p->flags & X86_PG_CODE) && p->mem != x86_nothing && pg_own(p)) { *(uint32_t *)(void *)(p->mem + (a & X86_PAGE_MASK)) = v; return 1; } } return'),
        # what the translator has to hear about: pages that go, and code that changes
        ('static void tlb_flush(x86cpu *c) {', '''static void j86_page_lost(x86cpu *c, uint32_t a, x86page *p);
static void j86_written(x86cpu *c, uint32_t a, uint32_t n);
static int j86_holds(x86cpu *c, uint32_t a, uint32_t n, int kill);
static void j86_free(x86cpu *c);
void x86_host_writes(x86cpu *c, uint32_t a, uint32_t n) { if (c->j_state) j86_written(c, a, n); }
void x86_page_moves(x86cpu *c, uint32_t a) { x86page *p = c->dir[a >> 22]; if (p) j86_page_lost(c, a, p + ((a >> 12) & 1023u)); }
static void tlb_flush(x86cpu *c) {'''),
        ('    x86_jit_disable(c);\n    tlb_flush(c);', '    x86_jit_disable(c);\n    j86_free(c);\n    tlb_flush(c);'),
        ('        t->flags = (t->flags & X86_PG_EXT) | (writable', '        if (!writable && (t->flags & X86_PG_W)) j86_page_lost(c, a, t);\n        t->flags = (t->flags & (X86_PG_EXT | X86_PG_CODE | X86_PG_TEXT)) | (writable'),
        ('        if (t->mem && !(t->flags & X86_PG_EXT)) free(t->mem);\n', '        if (t->mem) j86_page_lost(c, a, t);\n        if (t->mem && !(t->flags & X86_PG_EXT)) free(t->mem);\n'),
        ('        t->mem = host + off;\n', '        if (host + off != (uint8_t *)(uintptr_t)a) x86_unflat(c, "memory of the display", a);\n        t->mem = host + off;\n'),
        ('        if (p) p->flags = (p->flags & X86_PG_EXT) | (writable', '        if (p && !writable && (p->flags & X86_PG_W)) j86_forget_page(c, a);\n        if (p) p->flags = (p->flags & (X86_PG_EXT | X86_PG_CODE)) | (writable'),
        ('        if (p) { if (!(p->flags & X86_PG_EXT)) free(p->mem);', '        if (p) { j86_page_lost(c, a, p); if (!(p->flags & X86_PG_EXT)) free(p->mem);'),
        ('static void j86_free(x86cpu *c);\n', 'static void j86_free(x86cpu *c);\nstatic int j86_code_left(x86cpu *c, uint32_t a, x86page *p);\nstatic void j86_forget_page(x86cpu *c, uint32_t a);\n'),
        ('    const uint8_t *s = (const uint8_t *)src;\n', '    const uint8_t *s = (const uint8_t *)src;\n    x86_host_writes(c, addr, n);\n'),
        ('if (!p) return 0; p->mem[a & X86_PAGE_MASK] = v; return 1; }', 'if (!p) return 0; if (p->flags & X86_PG_CODE) j86_written(c, a, 1); p->mem[a & X86_PAGE_MASK] = v; return 1; }'),
        ('''    c->tlb_wtag[i] = (a & ~X86_PAGE_MASK) | 1u;
''', '''    if ((p->flags & X86_PG_CODE) && (j86_holds(c, a, 4, 1), j86_code_left(c, a, p))) { return p->mem + (a & X86_PAGE_MASK); }
    c->tlb_wtag[i] = (a & ~X86_PAGE_MASK) | 1u;
'''),
        # REP MOVS and REP STOS, a page at a time
        ('    int rep = p->rep, iter = 0;\n', '''    int rep = p->rep, iter = 0;
    if (rep && p->asz == 32 && !(c->eflags & X86_DF) && (op == 0xA4 || op == 0xA5 || op == 0xAA || op == 0xAB)) {
        while (c->r[X86_ECX]) {
            uint32_t d = di_addr(c, p), k = X86_PAGE_SIZE - (d & X86_PAGE_MASK), i;
            x86page *q = pg(c, d), *f = NULL;
            uint8_t *to;
            if (op < 0xAA) {
                uint32_t s = si_addr(c, p), l = X86_PAGE_SIZE - (s & X86_PAGE_MASK);
                if (l < k) k = l;
                if (d - s < k || !(f = pg(c, s))) break;        /* the copy reads what it wrote */
            }
            k /= (uint32_t)n;
            if (k > c->r[X86_ECX]) k = c->r[X86_ECX];
            if (!k || !q || !(q->flags & X86_PG_W) || (q->flags & X86_PG_CODE) || !pg_own(q)) break;
            to = q->mem + (d & X86_PAGE_MASK);
            if (f) { memcpy(to, f->mem + (si_addr(c, p) & X86_PAGE_MASK), k * (uint32_t)n); c->r[X86_ESI] += k * (uint32_t)n; }
            else if (n == 1) memset(to, (int)(c->r[X86_EAX] & 0xFF), k);
            else if (n == 4) for (i = 0; i < k; i++) st32(to + i * 4, c->r[X86_EAX]);
            else for (i = 0; i < k; i++) st16(to + i * 2, (uint16_t)c->r[X86_EAX]);
            c->r[X86_EDI] += k * (uint32_t)n; c->r[X86_ECX] -= k;
        }
        if (!c->r[X86_ECX]) return;
    }
'''),
        ('static int run_loop(x86cpu *c, uint32_t stop_eip, int single)', '#include "fast86.h"\n#include "jit86.h"\n#if defined(__sh__) && !defined(QRX_NO_JIT86)\n#define RUN86 jit86\n#else\n#define RUN86 fast86\n#endif\nstatic int run_loop(x86cpu *c, uint32_t stop_eip, int single)'),
        # little-endian words at even addresses in one access; the SH-4 faults on odd ones
        ('X86_INLINE uint32_t ld32(const uint8_t *q) { uint32_t v; memcpy(&v, q, 4); return v; }', 'X86_INLINE uint32_t ld32(const uint8_t *q) { uint32_t v; if (!((uintptr_t)q & 3)) return *(const uint32_t *)q; memcpy(&v, q, 4); return v; }'),
        ('X86_INLINE void st32(uint8_t *q, uint32_t v) { memcpy(q, &v, 4); }', 'X86_INLINE void st32(uint8_t *q, uint32_t v) { if (!((uintptr_t)q & 3)) *(uint32_t *)q = v; else memcpy(q, &v, 4); }'),
        ('''            c->left--;                        /* counts the instruction: before exec_one, never wraps */
''', '''#ifndef QRX_NO_FAST86
            {
                uint32_t n = c->left, k;
                if (c->yield_hook && c->yield_left < n) n = c->yield_left;
                if ((k = RUN86(c, stop_eip, n))) {
                    c->left -= k;
                    if (c->yield_hook) c->yield_left -= k;
                    if (c->eip == stop_eip) break;
                    if (k == n) continue;
                }
            }
#endif
            c->left--;                        /* counts the instruction: before exec_one, never wraps */
''')] + lazy,
})
for f in ('fast86.h', 'jit86.h', 'jit86dec.h', 'jit86gen.h', 'sh4emit.h'):
    copy(here + '/' + f, 'core/' + f)
tree('qmath', {})
for f in glob.glob(x86 + '/qmath/include/*'):
    copy(f, 'qmath/include/' + os.path.basename(f))
# ---- Linux i386
tree('linux', {
    'qrx86linux.c': [
                     ('c->cpu.jit = NULL;', 'c->cpu.jit = NULL; c->cpu.j_state = NULL;'),
                     ('        r = read(f->hfd, h, k);\n', '        x86_host_writes(&p->cpu, buf + done, k);\n        r = read(f->hfd, h, k);\n'),
                     ('        { uint32_t x; for (x = 0; x < len; x += X86_PAGE_SIZE) memset', '        x86_host_writes(c, base, len);\n        { uint32_t x; for (x = 0; x < len; x += X86_PAGE_SIZE) memset'),('#define LX_STACK_SIZE (2u * 1024u * 1024u)', '#define LX_STACK_SIZE (128u * 1024u)'),
                     ('#define LX_PIPE_MAX 65536u', '#define LX_PIPE_MAX 16384u'),
                     # the kernel's struct termios has 36 bytes; 60 overwrote the caller's stack in glibc's tcgetattr()
                     ('for (i = 0; i < 60; i++) x86_wr8(c, a3 + i, 0);', 'for (i = 0; i < 36; i++) x86_wr8(c, a3 + i, 0); x86_wr8(c, a3 + 23, 1); x86_wr8(c, a3 + 21, 4); x86_wr8(c, a3 + 19, 8); x86_wr8(c, a3 + 17, 3);'),
                     ('x86_wr16(c, a3, 24); x86_wr16(c, a3 + 2, 80);', '{ int cols, rows; qcon_size(qcon_current(), &cols, &rows); x86_wr16(c, a3, rows); x86_wr16(c, a3 + 2, cols); }'),
                     ('if (a2 == 0x5402u || a2 == 0x5403u || a2 == 0x5404u) return 0;', 'if (a2 == 0x5402u || a2 == 0x5403u || a2 == 0x5404u) { qcon_raw(qcon_current(), !(x86_rd32(c, a3 + 12) & 2)); return 0; }'),
                     ('if (a2 == 0x540Fu) {', 'if (a2 == 0x5410u) return 0;\n        if (a2 == 0x540Fu) {'),
                     # processes share read-only pages, see share_dc.h
                     ('static const char *load_elf(', '#include "share_dc.h"\nstatic const char *load_elf('),
                     ('    if (!x86_map(&p->cpu, lo, hi - lo, 1)) return "out of memory";', '    for (i = 0; i < phnum; i++) { uint32_t a, e, o = le32(b + phoff + i * 32 + 4) - le32(b + phoff + i * 32 + 8); if (seg_pages(b, phoff, phnum, i, &a, &e)) x86_map_ext(&p->cpu, a + bias, e - a, (uint8_t *)b + a + o, 0); }\n    if (!x86_map(&p->cpu, lo, hi - lo, 1)) return "out of memory";'),
                     ('b = slurp(hp, &n);', 'b = prog_get(hp, &n);'), ('ib = slurp(ihp, &in);', 'ib = prog_get(ihp, &in);'),
                     ('{ free(b); return "not an ELF file"; }', '{ prog_put(b); return "not an ELF file"; }'),
                     ('interp, sizeof(interp));\n    free(b);', 'interp, sizeof(interp));\n    prog_put(b);'), ('NULL, 0);\n        free(ib);', 'NULL, 0);\n        prog_put(ib);'),
                     ('            if (!s->mem) continue;\n', '            if (!s->mem) continue;\n            { extern int x86_page_unused(const x86page *); if (x86_page_unused(s)) { x86_map(&c->cpu, a, X86_PAGE_SIZE, (s->flags & X86_PG_W) != 0); continue; } }\n            if (s->flags & X86_PG_EXT) { x86_map_ext(&c->cpu, a, X86_PAGE_SIZE, s->mem, 0); continue; }\n'),
                     ('x86_protect(c, a, l, (a3 & 2u) != 0);', 'if (a3 & 2u) own_pages(c, a, l);\n        x86_protect(c, a, l, (a3 & 2u) != 0);'),
                     ('#include "qrx_x11.h"', '#include "qrx_x11.h"\n#include <qrx/qrx.h>')],
    'qrx_x11.c': [('#ifdef __AROS__\n#include "qrx_x11_aros.h"\n#else', '#ifdef __QRXOS__\n#include "qrx_x11_dc.h"\n#else'),
                  ('#define QXX_LIMIT (1024u * 1024u)', '#define QXX_LIMIT (512u * 1024u)')],
    'qrx_i386_main.c': [('"TERM=dumb"', '"TERM=ansi"')],
})
copy(here + '/qrx_x11_dc.h', 'linux/qrx_x11_dc.h')
copy(here + '/share_dc.h', 'linux/share_dc.h')
# ---- Windows
def late(decl, name, dims):
    """'static DECL NAME[DIMS];' becomes memory taken at the first use; indexing and sizeof stay as they are"""
    return (f'static {decl} {name}{dims};', f'''static {decl} (*{name}_p){dims};
static __typeof__({name}_p) {name}_get(void)
{{
    if (!{name}_p && !({name}_p = calloc(1, sizeof *{name}_p))) {{ fprintf(stderr, "qrx-win32: the memory of the Dreamcast is full\\n"); exit(20); }}
    return {name}_p;
}}
#define {name} (*{name}_get())''')


tree('win32', {
    'hle.c': [('} else trace_on = w->trace;', '} else trace_on = 0;'), ('''        if (w->trace && idx < QW_THUNK_MAX) {''', '''        if (w->trace && idx < QW_THUNK_MAX && qrx_ms() >= (unsigned)w->trace) {'''), ('#include <stdlib.h>\n', '#include <stdlib.h>\n#include <qrx/qrx.h>\n'),
             # flat memory
             ('uint32_t qw_hole_lo, qw_hole_hi;\n', 'uint32_t qw_hole_lo, qw_hole_hi;\n#include "flat_dc.h"\n'),
             ('        w->heap_top = qw_hole_hi;\n        if (w->heap_mapped', '        flat_full(w);\n        w->heap_top = qw_hole_hi;\n        if (w->heap_mapped'),
             ('fresh:\n', 'fresh:\n    if (flat_tight(w, n)) return 0;\n    if ((a = flat_extra(w, n))) goto got;\n'),
             ('    if (!a) return;\n    for (pp = &g_hash', '    if (!a || flat_extra_free(w, a)) return;\n    for (pp = &g_hash'),
             ('    if (w->heap_limit || n <= QW_SMALL_MAX) return qw_alloc(w, n);', '    if (w->heap_limit || n <= QW_SMALL_MAX || (w->cpu.flat && (w->heap_top + n + 32u <= qw_hole_lo || flat_can(n)))) return qw_alloc(w, n);'),
             ('    c->hle_base = QW_THUNK_BASE;', '    flat_begin(w, b, (uint32_t)n);\n    c->hle_base = QW_THUNK_BASE;'),
             ('    w->rand_seed = 1;\n', '    flat_heap(w);\n    w->rand_seed = 1;\n'),
             ('    free(b);\n    qw_file_hold(path); ', '    if (qw_flat_image) flat_code(b, qw_flat_image);\n    free(b);\n    qw_file_hold(path); '),
             ('for (h = QW_MODBASE_IMG; h < QW_THUNK_BASE;', 'for (h = QW_MODBASE_IMG; h < 0x7F000000u;'), ('k32 < QW_THUNK_BASE;', 'k32 < 0x7F000000u;'),
             ('    /* SetEnv QRX86_HOST 1 in', '    flat_go(w);\n    /* SetEnv QRX86_HOST 1 in'),
             ('const uint32_t pp = 0x00020000u;', 'const uint32_t pp = qw_at.param;'), ('const uint32_t ld = 0x00022000u;', 'const uint32_t ld = qw_at.ldr;')],
    'pe.c': [('    base = pref;\n    if (!is_dll) {', '''    base = pref;
    if (qw_flat_image && rel_size) {
        extern uint32_t qw_hole_lo;
        if (!is_dll) base = qw_flat_image;
        else if (w->heap_top + size + 0x20000u <= qw_hole_lo && (base = qw_alloc(w, size + 0x10000u))) base = (base + 0xFFFFu) & ~0xFFFFu;
        else base = 0;
    }
    if (qw_flat_image && rel_size && base) {
        if (!is_dll && size > qw_flat_room) return NULL;
    } else if (base = pref, !is_dll) {'''),
             ('        if (rsz && rp) x86_write_mem(c, base + va, b + rp, rsz);\n', '        if (rsz && rp) x86_write_mem(c, base + va, b + rp, rsz);\n        if (is_dll && (le32(s + 36) & 0xA0000000u) == 0x20000000u) x86_text(c, base + va, vsz, 0);\n')],

    'qrxwin.h': [('#define QW_THUNK_BASE   0x7F000000u', '''/* the places of the system's own data; flat_dc.h moves them */
extern struct qw_places { uint32_t thunk, data, stack_top, stack_size, teb, peb, param, ldr, thunks; } qw_at;
extern uint32_t qw_flat_image, qw_flat_room;
struct qwin; uint32_t qw_flat_free(void *w);
#define QW_THUNK_BASE   qw_at.thunk'''), ('#define QW_DATA_BASE    0x00010000u', '#define QW_DATA_BASE    qw_at.data'),
                 ('#define QW_STACK_TOP    0x00300000u', '#define QW_STACK_TOP    qw_at.stack_top'), ('#define QW_STACK_SIZE   0x00100000u', '#define QW_STACK_SIZE   qw_at.stack_size'),
                 ('#define QW_TEB          0x7FFDE000u', '#define QW_TEB          qw_at.teb'), ('#define QW_PEB          0x7FFD0000u', '#define QW_PEB          qw_at.peb'),
                 ('#define QW_THUNK_MAX    4096u', '#define QW_THUNK_MAX    1536u'), 
                 ('#define QW_WTEXT 4096', '#define QW_WTEXT 1024'), ('#define QW_MAXWND 512', '#define QW_MAXWND 112'), ('    qmenu menu[QW_MAXMENU];', '    qmenu *menu;'), ('#define QW_MAXOBJ 2048', '#define QW_MAXOBJ 768'),
                 ('#define QW_MAXCLS 256', '#define QW_MAXCLS 96'), ('#define QW_MAXMENU 64', '#define QW_MAXMENU 40'), ('#define QW_MAXQ 512', '#define QW_MAXQ 256'),
                 ('#define QW_MAXMOD 64', '#define QW_MAXMOD 32')],
    'qrx_win32_main.c': [('        else if (!strcmp(argv[i], "-vv")) w->verbose = 2;', '        else if (!strcmp(argv[i], "-vv")) w->verbose = 2;\n        else if (!strcmp(argv[i], "-fps")) setenv("QRX_FPS", "1", 1);'),
             ('        else if (!strcmp(argv[i], "-T")) w->trace = 1;', '        else if (!strcmp(argv[i], "-T")) w->trace = 1;\n        else if (!strcmp(argv[i], "--trace-from") && i + 1 < argc) w->trace = atoi(argv[++i]);     /* ms since the start of the machine */'), ('static qwin g_w;', 'static qwin g_w;\n#define execvp(a, b) (-1)'), ('    w->be = &qw_headless;', '    { extern const qbackend qw_dc; w->be = script ? &qw_headless : &qw_dc; }')],
    'backend_headless.c': [('uint64_t qw_real_us(void) { struct', 'static uint64_t hl_real_us(void) { struct')],
    'sound_ec64.c': [('#if defined(__m68k64__)\n', '#include "sound_dc.h"\n#if defined(QRX_DC)\n'), ('#define MIX_RATE 48000u', '#define MIX_RATE 22050u'),
                     ('    case 4:\n        q[14] =', '    case 4:\n        qw_ec64_mix(w);                         /* programs wait for a position in a loop that calls nothing else */\n        q[14] ='),
                     ('    memset(L, 0, n * sizeof L[0]);', '    if (n < 128) return;\n    mix_page = 1;\n    memset(L, 0, n * sizeof L[0]);'),
                     # one look at the page table for a page of samples
                     ('static inline int32_t sample(', 'static uint32_t mix_page = 1;\nstatic uint8_t *mix_mem;\nstatic inline int32_t sample('),
                     ('    uint8_t *p = x86_host_ptr(&w->cpu, a);\n    if (!p) return 0;', '    if ((a & ~X86_PAGE_MASK) != mix_page) { mix_page = a & ~X86_PAGE_MASK; mix_mem = x86_host_ptr(&w->cpu, mix_page); }\n    uint8_t *p = mix_mem + (a & X86_PAGE_MASK);\n    if (!mix_mem) return 0;'),
                     ('if (g_board < 0) g_board = R64(0) == BOARD_ID_MAGIC;', 'if (g_board < 0) g_board = dcs_open();'), ('R32(AUDIO_QUEUED)', 'dcs_queued()'),
                     ('    R64(AUDIO_ADDR) = (uint64_t)(uintptr_t)g_out;\n    R32(AUDIO_FRAMES) = n;\n    R32(AUDIO_GO) = 1;', '    dcs_put(g_out, n);')],
    'threads.c': [# the stacks of threads that have ended are free again, and so are their places when there is no other
                  ('    uint32_t id, start, param, teb, exit_code;', '    uint32_t id, start, param, teb, exit_code, stack;'),
                  ('    if (i >= QT_MAX) return -1;\n    t = &g_t[i];', '''    for (k = 1; k < QT_MAX; k++) if (g_t[k].used && g_t[k].done && k != g_cur) {
        t = &g_t[k];
        if (t->cstack) { free(t->cstack); t->cstack = NULL; qw_free(w, t->stack); qw_free(w, t->teb); t->stack = t->teb = 0; }
        if (i >= QT_MAX) i = k;
    }
    if (i >= QT_MAX) return -1;
    t = &g_t[i];'''),
                  ('    int i;\n    qthread *t;\n    uint32_t stack, teb, top;', '    int i, k;\n    qthread *t;\n    uint32_t stack, teb, top;'),
                  ('{ free(t->cstack); t->cstack = NULL; return -1; }', '{ free(t->cstack); t->cstack = NULL; qw_free(w, stack); qw_free(w, teb); return -1; }\n    t->stack = stack;'),
                  ('#include <ucontext.h>', ''), ('#elif defined(__m68k64__)', '#elif defined(QRX_DC)\n#include "co_dc.h"\n#elif defined(__m68k64__)'),
                  ('#define QT_CSTACK (256u * 1024u)', '#define QT_CSTACK (64u * 1024u)'), ('#define QT_GUEST_STACK (1024u * 1024u)', '#define QT_GUEST_STACK (256u * 1024u)'),
                  ('if (!stack_bytes || stack_bytes < 64u * 1024u) stack_bytes', 'if (stack_bytes < 64u * 1024u || stack_bytes > 256u * 1024u) stack_bytes')],
    'compat.c': [('#elif defined(__linux__)\n    /* a host build', '#elif defined(QRX_DC)\n    { char cmd[120], err[160]; extern void *qrx_launch(const char *, const char *, void *, char *, int); extern void *qcon_current(void);\n    snprintf(cmd, sizeof cmd, "-P \\"%s\\"", p->file);\n    if (!qrx_launch("/cd/Runtimes/qrx-win32", cmd, qcon_current(), err, sizeof err)) { qw_log(w, "%s", err); return 0; }\n    p->started = 1; return 1; }\n#elif defined(__linux__)\n    /* a host build'),
                 ('"qrxp.%ld.%d", (long)getpid()', '"/ram/qrxp.%lx.%d", (long)(uintptr_t)&g_p'),
                 ('    if (!c || !*c) return REG_FILE_OLD;', '    return "/ram/" REG_FILE_OLD;'), ('#define MAXSYNC 1024', '#define MAXSYNC 256'),
                 ('static char g_atom[256][256];', 'static char g_atom[64][256];'), ('#define PROP_MAX 512', '#define PROP_MAX 128'), late('char', 'g_known', '[REG_KEYS][160]'), ('x.st_dev == y.st_dev && x.st_ino == y.st_ino;', '!strcmp(a, b);          /* the Dreamcast numbers no files */'),
                 ('} g_cd;\n', '} *g_cd_p;\nstatic __typeof__(g_cd_p) g_cd_get(void) { if (!g_cd_p) g_cd_p = calloc(1, sizeof *g_cd_p); return g_cd_p; }\n#define g_cd (*g_cd_get())\n'),
                 ('    WR32(p + 8, 256u << 20); WR32(p + 12, 192u << 20);', '    WR32(p + 8, 16u << 20); WR32(p + 12, qw_flat_free(w));        /* a small PC of 1996: programs take what is said to be free */'),
                 ('    WR32(p + 16, 1024u << 20); WR32(p + 20, 900u << 20);', '    WR32(p + 16, 64u << 20); WR32(p + 20, 48u << 20);')],
    'files.c': [('#if !defined(__AROS__) && !defined(__m68k64__)', '#if !defined(__AROS__) && !defined(__m68k64__) && !defined(QRX_DC)'), ('#define QF_MAX 512', '#define QF_MAX 48'), ('    char dir[1024], pat[256];', '    char dir[400], pat[256];'), ('    char host[1100]; ', '    char host[400]; '),
                # the disc cannot be written: a file that is not there is one of the RAM disk
                ('    host_path(rel, host, max);\n}', '    host_path(rel, host, max);\n    { struct stat st; const char *b = strrchr(host, \'/\'); if (!strncmp(host, "/cd/", 4) && b && b[1] && stat(host, &st)) { char t[256]; snprintf(t, sizeof t, "/ram/%s", b + 1); snprintf(host, max, "%s", t); } }\n}')],
    'com.c': [('#define EXP_MAX 4096', '#define EXP_MAX 128'), ('#define PRX_MAX 4096', '#define PRX_MAX 128'), ('#define TH_MAX 8192', '#define TH_MAX 512')],
    'extra.c': [('#define QW_MAXENV 128', '#define QW_MAXENV 40'), ('static char g_env[QW_MAXENV][1024];', 'static char g_env[QW_MAXENV][256];'), ('U("SetWindowPlacement", x_ok1, 2)', 'U("SetWindowPlacement", x_SetWindowPlacement, 2)'),
                # Notepad asks for a file's title, and the file dialogs exist as Unicode functions too (cancelled at once)
                ('const qhle qw_extra[] = {', '''FN(x_GetFileTitleW) {
    uint32_t p = a[0], b = a[0], i;
    for (; x86_rd16(C, p); p += 2) { uint32_t c = x86_rd16(C, p); if (c == '\\\\' || c == '/' || c == ':') b = p + 2; }
    if (a[2] <= (p - b) / 2) return (p - b) / 2 + 1;
    for (i = 0; i <= p - b; i += 2) x86_wr16(C, a[1] + i, x86_rd16(C, b + i));
    return 0;
}
/* Notepad shows its window with this call only */
FN(x_SetWindowPlacement) {
    const qhle *mv = qw_find_hle("user32", "MoveWindow"), *sh = qw_find_hle("user32", "ShowWindow");
    uint32_t b[16], l = x86_rd32(C, a[1] + 28), t = x86_rd32(C, a[1] + 32), r = x86_rd32(C, a[1] + 36), d = x86_rd32(C, a[1] + 40);
    memset(b, 0, sizeof b);
    if (mv && (int32_t)(r - l) > 0 && (int32_t)(d - t) > 0) {
        b[0] = a[0]; b[1] = l; b[2] = t; b[3] = r - l; b[4] = d - t; b[5] = 1;
        if (b[3] > 620) b[3] = 620;
        if (b[4] > 420) b[4] = 420;
        mv->fn(w, b);
    }
    b[0] = a[0]; b[1] = x86_rd32(C, a[1] + 8);
    if (sh) sh->fn(w, b);
    return 1;
}
const qhle qw_extra[] = {
    { "comdlg32", "GetFileTitleW", 3, x_GetFileTitleW }, { "comdlg32", "GetOpenFileNameW", 1, x_ok0 }, { "comdlg32", "GetSaveFileNameW", 1, x_ok0 },
    { "comdlg32", "ChooseFontW", 1, x_ok0 }, { "comdlg32", "PrintDlgW", 1, x_ok0 }, { "comdlg32", "PageSetupDlgW", 1, x_ok0 },
    { "comdlg32", "FindTextW", 1, x_ok0 }, { "comdlg32", "ReplaceTextW", 1, x_ok0 },''')], 'dplay.c': [('#define DP_QUEUE_MAX 2048', '#define DP_QUEUE_MAX 64')],
    'modern.c': [('static char names[1024][SH_PATH];', 'static char names[128][SH_PATH];'), ('names, 1024);', 'names, 128);')],
    # the status bar places itself at the bottom of its parent and shows its parts' texts
    'kernel.c': [('    if (!a[0] && (a[2] & 0x2000u)) return va_note', '    if (a[0]) { extern uint32_t qw_flat_commit(qwin *, uint32_t, uint32_t); uint32_t r = qw_flat_commit(w, a[0], n); if (r) return r; }\n    if (!a[0] && (a[2] & 0x3000u) == 0x2000u) { extern uint32_t qw_flat_reserve(qwin *, uint32_t); uint32_t r = qw_flat_reserve(w, n); if (r) return r; }\n    if (!a[0] && (a[2] & 0x2000u)) return va_note'),
                 ('FN(k_VirtualProtect) { if (a[3])', 'FN(k_VirtualProtect) { if (a[2] & 0xCCu) x86_text(C, a[0], a[1], 1); if (a[3])'),
                 ('p < QW_THUNK_BASE + 0x01000000u', 'p < QW_THUNK_BASE + qw_at.thunks'), ('QW_THUNK_BASE + 0x01000000u - p', 'QW_THUNK_BASE + qw_at.thunks - p'),
                 ('q < QW_THUNK_BASE + 0x01000000u', 'q < QW_THUNK_BASE + qw_at.thunks'), ('< QW_THUNK_BASE + 0x01000000u)) base', '< QW_THUNK_BASE + qw_at.thunks)) base'),
                 ("static const wchar16 st[] = { 'S', 'T', 'A', 'T', 'I', 'C', 0 };", "static const wchar16 st[] = { 'm','s','c','t','l','s','_','s','t','a','t','u','s','b','a','r','3','2', 0 };"),
                 ('cls = qw_alloc(w, 16), rc = qw_alloc(w, 16), b[16], h;', 'cls = qw_alloc(w, 48), rc = qw_alloc(w, 16), b[16], h;'), ('qw_wr_wstr(w, cls, st, 8);', 'qw_wr_wstr(w, cls, st, 20);'),
                 ('    b[0] = 0x00020000u;                               /* WS_EX_STATICEDGE */\n', '')],
    'user.c': [('static struct { uint32_t h; int n; int32_t right[16]; } sb[4];', 'static struct { uint32_t h; int n; int32_t right[16]; wchar16 text[16][64]; } sb[4];'),
               ('    case 0x0002: if (t >= 0) sb[t].h = 0; break;                       /* WM_DESTROY */', '''    case 0x0002: if (t >= 0) sb[t].h = 0; break;                       /* WM_DESTROY */
    case 0x0005: {                                                    /* WM_SIZE, also sent by the parent */
        qwnd *p = x ? W(w, x->parent) : NULL;
        if (p && !(x->style & 8u) && (x->x != 0 || x->y != p->ch - 20 || x->cw != p->cw || x->ch != 20)) {
            x->nl = x->nr = x->nt = x->nb = 0;
            x->x = 0; x->y = p->ch - 20; x->cw = p->cw; x->ch = 20;
            win_invalidate(w, x, 1);
        }
        return 0; }
    case 0x000F: {                                                    /* WM_PAINT */
        uint32_t ps = qw_alloc(w, 64);
        uint32_t dc = qw_call(w, qw_thunk(w, "user32", "BeginPaint"), 2, a[0], ps, 0, 0);
        qdc *d = DCP(w, dc);
        if (d && x) {
            int l = 0, k, n = t >= 0 && sb[t].n ? sb[t].n : 1;
            gdi_fill(d, 0, 0, x->cw, x->ch, sys_color(15));
            for (k = 0; k < n; k++) {
                int r = t >= 0 && sb[t].n && sb[t].right[k] >= 0 && sb[t].right[k] < x->cw ? sb[t].right[k] : x->cw;
                const wchar16 *s = t >= 0 && sb[t].text[k][0] ? sb[t].text[k] : k ? NULL : x->text;
                int rc[4] = { l + 4, 3, r - 2, x->ch - 1 };
                gdi_frame3d(d, l, 2, r, x->ch, 1, 1);
                d->textcol = 0; d->bkmode = 1;
                if (s) gdi_drawtext(d, s, wlen16(s), rc, 0x24);
                l = r + 2;
            }
        }
        qw_call(w, qw_thunk(w, "user32", "EndPaint"), 2, a[0], ps, 0, 0);
        qw_free(w, ps);
        return 0; }
    case 0x0400 + 1: case 0x0400 + 11: {                              /* SB_SETTEXT A/W */
        uint32_t k = a[2] & 0xFF;
        if (t < 0 || k > 15) return 0;
        memset(sb[t].text[k], 0, sizeof sb[t].text[k]);
        if (a[3] >= 0x10000u) {
            if (a[1] == 0x0400 + 11) qw_rd_wstr(w, a[3], sb[t].text[k], 64);
            else { char c[64]; qw_rd_str(w, a[3], c, 64); a2w(sb[t].text[k], c, 64); }
        }
        if (x) win_invalidate(w, x, 1);
        return 1; }'''),
               ('    case 0x0400 + 1: case 0x0400 + 11: case 0x0400 + 8:', '    case 0x0400 + 8:'),
               # as Windows does with its largest track size: a sizable window is not larger than the screen
               ('        n->x = x + n->nl; n->y = y + n->nt;\n        n->cw = cx - n->nl - n->nr; n->ch = cy - n->nt - n->nb;\n    } else {', '''        if (style & 0x00040000u) { if (cx > 636) { cx = 636; x = 0; } if (cy > 440) { cy = 440; y = 0; } }
        n->x = x + n->nl; n->y = y + n->nt;
        n->cw = cx - n->nl - n->nr; n->ch = cy - n->nt - n->nb;
    } else {'''),
               ('    if (*ow > mxw) *ow = mxw;', '    if (x->style & 0x00040000u) { if (mxw > 636) mxw = 636; if (mxh > 440) mxh = 440; }\n    if (*ow > mxw) *ow = mxw;'),
               late('tvitem', 'g_tv', '[TV_MAX]'),
               # the menus take their memory with the first one
               ('i >= QW_MAXMENU || !w->menu[i].used', 'i >= QW_MAXMENU || !w->menu || !w->menu[i].used'),
               ('    for (i = 1; i < QW_MAXMENU; i++) if (!w->menu[i].used)', '    if (!w->menu && !(w->menu = calloc(QW_MAXMENU, sizeof(qmenu)))) return 0;\n    for (i = 1; i < QW_MAXMENU; i++) if (!w->menu[i].used)'),
               # a window's picture (four bytes a pixel) is there from the first drawing on
               ('    if (!(style & WS_CHILD)) surf_resize(&n->surf, n->cw, n->ch);\n', ''), ('{ surf_resize(&x->surf, x->cw, x->ch); if (x->be', '{ if (x->surf.pix) surf_resize(&x->surf, x->cw, x->ch); if (x->be'),
               # a handle is not given out again at once: Full Tilt destroys its splash window a second time, by then the main window had that handle
               ('''    for (i = 1; i < QW_MAXWND; i++)
        if (!w->wnd[i].used || w->wnd[i].destroyed) {
            free(w->wnd[i].extra);
''', '''    static int last;
    int k;
    for (i = 1; i < QW_MAXWND; i++) if (w->wnd[i].used && w->wnd[i].destroyed) { free(w->wnd[i].surf.pix); w->wnd[i].surf.pix = NULL; }
    for (k = 1; k < QW_MAXWND; k++)
        if (i = 1 + (last + k - 1) % (QW_MAXWND - 1), !w->wnd[i].used || w->wnd[i].destroyed) {
            last = i;
            free(w->wnd[i].extra);
'''),
               # the screen as it is
               ('case 0: return 1024; case 1: return 768; ', 'case 0: return 640; case 1: return 480; '), ('case 78: return 1024; case 79: return 768; ', 'case 78: return 640; case 79: return 480; '),
               ('WR32(a[1] + 12, 1024); WR32(a[1] + 16, 768);', 'WR32(a[1] + 12, 640); WR32(a[1] + 16, 480);'), ('WR32(r + 8, 1024); WR32(r + 12, 768);', 'WR32(r + 8, 640); WR32(r + 12, 480);'), ('static int ml_starts[8192], ml_lens[8192];', late('int', 'ml_starts', '[8192]')[1] + '\n' + late('int', 'ml_lens', '[8192]')[1]),
               ('    static uint8_t raw[65536];', '    static uint8_t (*raw_p)[65536];\n    if (!raw_p && !(raw_p = calloc(1, sizeof *raw_p))) return 0;\n#define raw (*raw_p)'),
               (' g_lvx[LVX_MAX];', ' (*g_lvx_p)[LVX_MAX];\nstatic __typeof__(g_lvx_p) g_lvx_get(void) { if (!g_lvx_p) g_lvx_p = calloc(1, sizeof *g_lvx_p); return g_lvx_p; }\n#define g_lvx (*g_lvx_get())'),
               ('#define TV_MAX 4096', '#define TV_MAX 256'), ('#define LVX_ROWS 128', '#define LVX_ROWS 48'),
               ('static uint8_t g_vga[4][65536];', 'static uint8_t (*g_vga)[65536];'),
               ('x86_map_ext(C, 0xA0000u, 0x10000u, g_vga[k], 1);', 'if (!g_vga) g_vga = calloc(4, 65536);\n    if (g_vga) x86_map_ext(C, 0xA0000u, 0x10000u, g_vga[k], 1);')],
    'gdi.c': [('    if (!n) return;\n    if (s->pix) {', '    { extern int qw_flat_picture(int, int); if (!n && qw_flat_picture(w, h)) n = (uint32_t *)calloc((size_t)w * (size_t)h, 4); }\n    if (!n) return;\n    if (s->pix) {'),
              ('    if (d && d->bitmap) dib_sync(w, d->bitmap);', '''    if (d && d->win && d->s) {            /* DirectDraw may have taken the window's picture away: backend_dc.c */
        qwnd *t = win_top(w, W(w, d->win));
        qw_gdi_used = 1;
        if (t && d->s == &t->surf && !t->surf.pix) surf_resize(&t->surf, t->cw, t->ch);
    }
    if (d && d->bitmap) dib_sync(w, d->bitmap);'''), ('void surf_resize(qsurf *s, int w, int h)\n{', 'int qw_gdi_used;\nvoid surf_resize(qsurf *s, int w, int h)\n{'), ('case 8: return 1024; case 10: return 768;', 'case 8: return 640; case 10: return 480;'), ('#define NDIB 4096u', '#define NDIB 128u'), late('qdib', 'g_dib', '[NDIB]')],
    'dx.c': [('        for (k = 0; k < 256; k++) WR32(s->pal_mirror + k * 4, DXO(s->pal).ent[k]);', '''        {
            uint32_t *h = (uint32_t *)(void *)x86_host_ptr(C, s->pal_mirror);          /* mostly the colours are the same as before */
            if (!h || (uint8_t *)h + 1023 != x86_host_ptr(C, s->pal_mirror + 1023) || memcmp(h, DXO(s->pal).ent, 1024))
                for (k = 0; k < 256; k++) WR32(s->pal_mirror + k * 4, DXO(s->pal).ent[k]);
        }'''),
             ('    if (w->verbose) flip_stat(w);', '    if (w->verbose || getenv("QRX_FPS")) flip_stat(w);'),
             ('        qw_log(w, "Flips: %u in 5 s', '        fprintf(stderr, "Flips: %u in 5 s'),
             ('g_flip_hist[4], g_flip_hist[5]);', 'g_flip_hist[4], g_flip_hist[5], ({ extern void qrx_meminfo(uint32_t *, uint32_t *, uint32_t *); uint32_t fr, to, vi; qrx_meminfo(&fr, &to, &vi); (unsigned long)fr / 1024; }));'),
             ('100 %u, more %u",\n               g_flip_n', '100 %u, more %u; %lu KB free\\n",\n               g_flip_n'),
             ('        if (n > framen) { free(frame);', '''        if (C->flat && x86_is_mapped(C, prim->mem) && x86_host_ptr(C, prim->mem) == (uint8_t *)(uintptr_t)prim->mem) {       /* the picture as it is */
            if (!pal) { int i; for (i = 0; i < 256; i++) grey[i] = (uint32_t)i * 0x010101u; pal = grey; }
            w->be->present8(w, t, (const uint8_t *)(uintptr_t)prim->mem, prim->pitch, pal, prim->sw, prim->sh);
            return;
        }
        if (n > framen) { free(frame);'''), ('#define DX_CHUNK 1024', '#define DX_CHUNK 8'), ('if (prim->drawn[2] > prim->drawn[0] && (prim->drawn[2] <= cx', 'if (prim->drawn[2] > prim->drawn[0] && ((prim->drawn[2] - prim->drawn[0] == cw && prim->drawn[3] - prim->drawn[1] == ch) || prim->drawn[2] <= cx'), ('!dd->exclusive && prim->sw >= 1024)', '!dd->exclusive && prim->sw >= 640 && t->cw < prim->sw)'), ('#define DX_MAX 32768', '#define DX_MAX 4096'), ('dd->exclusive ? 640 : 1024; dd->mh = dd->exclusive ? 480 : 768;', '640; dd->mh = 480;'), late('char', 'g_names', '[NIFACES][VMAX][64]')],
    'mcifile.c': [late('mfdev', 'g_mf', '[MF_N]')],
    'storage.c': [('#define SOBJ_MAX 1024', '#define SOBJ_MAX 64')],
})
for f in ('backend_dc.c', 'flat_dc.h', 'co_dc.h', 'sound_dc.h'):
    copy(here + '/' + f, 'win32/' + f)
# ---- AmigaOS 3.x (QRXOS3 without MorphOS, PowerPC, MUI, SDL and the AmigaOS 4 classes)
q3, ec = src + '/tools/qrxppc/', src + '/upstream/armithlon/2.6/engine/'
gone = ('usergroup tinygl powersdl powersdl_mixer sdl2 sdl2_image sdl2_mixer sdl2_ttf ixemul xadmaster objdata openssl4 openssl3 '
        'multimedia reggae_audio_output reggae_memory_stream reggae_file_stream reggae_rawaudio jfif png vorbisfile fluidsynth '
        'ttengine z openurl charsets screennotify').split()
chip = 'extern uint8_t *qrx_dc_chip(uint32_t a, uint32_t n);\n'
os3 = {
    'qrx_mos.h': [('(96u * 1024u * 1024u)', '(2u * 1024u * 1024u)'), ('#define QRX_MOS_STACK_SIZE (2048u * 1024u)', 'extern uint32_t qrx_dc_stack;       /* the main program\'s: qrx-os3.c */\n#define QRX_MOS_STACK_SIZE qrx_dc_stack'),
                  ('MAX_FILES 64u', 'MAX_FILES 32u'), ('MAX_LOCKS 256u', 'MAX_LOCKS 64u'), ('MAX_ASSIGNS 32u', 'MAX_ASSIGNS 24u'),
                  ('MAX_LIBS 160u', 'MAX_LIBS 112u'), ('MAX_EXTRA 64u', 'MAX_EXTRA 48u'), ('MAX_TASKS 128u', 'MAX_TASKS 16u')],
    'qrx_mos.c': [('8u * 1024u * 1024u', '1024u * 1024u'), ('#define PERM_SIZE (1024u * 1024u)', '#define PERM_SIZE (192u * 1024u)'),
                  ('callstat[4096]', 'callstat[64]'), ('i < 4096; i++)\n            if (callstat', 'i < 64; i++)\n            if (callstat'),
                  ('>> 20 & 4095u, n;\n    for (n = 0; n < 4096; n++, h = (h + 1) & 4095u)', '>> 20 & 63u, n;\n    for (n = 0; n < 64; n++, h = (h + 1) & 63u)'),
                  ('int qrx_mos_env_on(', chip + 'int qrx_mos_env_on('),
                  ('    if (!qrx_mos_valid(m, a, 4))\n        return 0;\n    p = m->mem + a;', '    p = m->mem + a;\n    if (!qrx_mos_valid(m, a, 4) && !(p = qrx_dc_chip(a, 4)))\n        return 0;'),
                  ('    if (!qrx_mos_valid(m, a, 2))\n        return 0;\n    return (uint16_t)', '    if (!qrx_mos_valid(m, a, 2)) {\n        const uint8_t *p = qrx_dc_chip(a, 2);\n        return p ? (uint16_t)(p[0] << 8 | p[1]) : 0;\n    }\n    return (uint16_t)'),
                  ('    if (!qrx_mos_valid(m, a, 1))\n        return 0;\n    return m->mem[a];', '    if (!qrx_mos_valid(m, a, 1)) {\n        const uint8_t *p = qrx_dc_chip(a, 1);\n        return p ? *p : 0;\n    }\n    return m->mem[a];'),
                  ('    if (!qrx_mos_valid(m, a, 4))\n        return;\n    p = m->mem + a;', '    p = m->mem + a;\n    if (!qrx_mos_valid(m, a, 4) && !(p = qrx_dc_chip(a, 4)))\n        return;'),
                  ('    if (!qrx_mos_valid(m, a, 2))\n        return;\n', '    if (!qrx_mos_valid(m, a, 2)) {\n        uint8_t *p = qrx_dc_chip(a, 2);\n        if (p) p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v;\n        return;\n    }\n'),
                  ('    if (qrx_mos_valid(m, a, 1))\n        m->mem[a] = v;', '    uint8_t *p = qrx_mos_valid(m, a, 1) ? m->mem + a : qrx_dc_chip(a, 1);\n    if (p) *p = v;'),
                  ('        if (stack_size < 64u * 1024u)\n            stack_size = 64u * 1024u;', '        if (stack_size < 24u * 1024u)\n            stack_size = 24u * 1024u;')],
    'qrx_mos_libs.c': [(f'    &qrx_mos_{n}_lib,\n', '') for n in gone] +
                      [('    &qrx_mos_muimaster_lib,   /* Zune: only in QRX OS One */\n', ''), ('    &qrx_mos_maggie_lib,        /* qrx_os3_maggie.c */\n', '')],
    'qrx_mos_icon.c': [('#define MAX_PARTS 512', '#define MAX_PARTS 48')],
    # AROS' own "%iu": the size of a pointer
    'qrx_mos_exec.c': [("        if (c == 'l' || c == 'L') {\n            lng = 1;", "        if (c == 'l' || c == 'L' || (c == 'i' && strchr(\"duxX\", qrx_mos_rd8(m, p)) && qrx_mos_rd8(m, p))) {\n            lng = 1;"),
                       ("        while (c == 'l' || c == 'L' ||", "        while ((c == 'i' && qrx_mos_rd8(m, p) && strchr(\"duxX\", qrx_mos_rd8(m, p))) || c == 'l' || c == 'L' ||")],
    # a path that names a file system of this machine ("/ram/x") is not the parent of the drawer
    'qrx_mos_dos.c': [('    const char *colon = strchr(amiga, \':\');\n\n    /* Unix devices', '''    const char *colon = strchr(amiga, ':');
    static const char *const own[] = { "/cd", "/ram", "/vmu", "/sd", "/pc", NULL };
    int k;
    for (k = 0; own[k]; k++) {
        size_t n = strlen(own[k]);
        if (!strncasecmp(amiga, own[k], n) && (!amiga[n] || amiga[n] == '/')) {
            snprintf(out, size, "%s", amiga);
            return 1;
        }
    }

    /* Unix devices'''), ('#define MAX_PIPES 32', '#define MAX_PIPES 4')],
    'qrx_mos_ahi.c': [('#include <string.h>', '#include <string.h>\n#include "../win32/sound_dc.h"'), ('#define OUT_HZ 48000u', '#define OUT_HZ 22050u'),
                      ('#if defined(__AROS__) && defined(__m68k64__)', '#if 1'), ('#define BOARD_Q(off) (*(volatile uint64_t *)(0xFFFFFFFF00000000UL + (off)))\n', ''),
                      ('#define BOARD_L(off) (*(volatile uint32_t *)(0xFFFFFFFF00000000UL + (off)))\n', ''),
                      ('static uint32_t stage[4096] __attribute__((aligned(16)));\n', ''),
                      ('board = !getenv("QRX_MOS_NOAUDIO") && BOARD_Q(0) == BOARD_MAGIC && BOARD_L(AUDIO_RATE) == OUT_HZ;', 'board = dcs_open();'),
                      ('BOARD_L(AUDIO_QUEUED)', 'dcs_queued()'),
                      ('''        uint32_t done = 0;
        while (done < n) {
            uint32_t k = n - done < 4096u ? n - done : 4096u, i, took;
            for (i = 0; i < k; i++)
                stage[i] = f[done + i];       /* (big-endian guest: the ring's word as is) */
            BOARD_Q(AUDIO_ADDR) = (uint64_t)(uintptr_t)stage;
            BOARD_L(AUDIO_FRAMES) = k;
            BOARD_L(AUDIO_GO) = 1;
            took = BOARD_L(AUDIO_GO);
            done += took;
            if (took < k)
                break;                          /* the ring is full: later */
        }
''', '''        uint32_t done = RING - dcs_queued();
        if (done > n) done = n;
        dcs_put(f, done);
'''), ('#define MAX_REQ 64', '#define MAX_REQ 16'), ('n < 4096u ? 4096u : n', 'n < 512u ? 512u : n')],
    'qrx_os3_audio.c': [('#define OUT_HZ 48000u', '#define OUT_HZ 22050u'), ('#define LEAD 4800u ', '#define LEAD 3000u '), ('#define CHUNK 4800u', '#define CHUNK 1500u')],
    'qrx-os3.c': [('int main(int argc, char **argv)', '''uint32_t qrx_dc_stack = 64u * 1024u;
/* the stack the program's icon asks for (struct DiskObject: do_StackSize at 74) */
static uint32_t icon_stack(const char *path, uint32_t have, uint32_t most)
{
    char name[300];
    uint8_t b[78];
    FILE *f;
    snprintf(name, sizeof name, "%s.info", path);
    if ((f = fopen(name, "rb"))) {
        if (fread(b, 1, 78, f) == 78 && b[0] == 0xE3 && b[1] == 0x10) {
            uint32_t want = (uint32_t)b[74] << 24 | b[75] << 16 | b[76] << 8 | b[77];
            if (want > most) want = most;
            if (want > have) have = (want + 4095u) & ~4095u;
        }
        fclose(f);
    }
    return have;
}
int main(int argc, char **argv)'''),
                  ('uint32_t mem_mb = QRX_MOS_DEFAULT_MEM >> 20;', 'uint32_t mem_mb = 0;'),
                  # without --mem: by the size of the program, less if there is not that much
                  ('    if (mem_mb < 8 ||', '    if (!mem_mb)\n        mem_mb = size < 100000 ? 2 : size < 400000 ? 4 : 8;\n    if (mem_mb >= 8) qrx_dc_stack = 512u * 1024u;\n    else if (mem_mb >= 4) qrx_dc_stack = 128u * 1024u;\n    qrx_dc_stack = icon_stack(path, qrx_dc_stack, mem_mb << 18);\n    if (mem_mb < 8 ||'), ('    st = qrx_mos_init(&m, mem_mb << 20);\n', '''    while ((st = qrx_mos_init(&m, mem_mb << 20)) != QRX_MOS_OK && mem_mb > 1)
        mem_mb /= 2;
'''),
                  ('mem_mb < 8 ||', 'mem_mb < 1 ||'), ('--mem must be 8..2048', '--mem must be at least 1'), ('char args[4096]', 'static char args[1024]'),
                  ('    for (i = 0; i < nassigns; i++) {\n        char name[64];', '''    {   /* the volumes and assigns of this machine */
        static const char *const own[][2] = { { "SYS", "/cd" }, { "RAM", "/ram" }, { "T", "/ram" }, { "VMU", "/vmu/a1" }, { "SD0", "/sd" }, { "PC", "/pc" },
            { "LIBS", "/cd/Amiga/Libs" }, { "C", "/cd/Amiga/C" }, { "S", "/cd/Amiga/S" }, { "FONTS", "/cd/Amiga/Fonts" }, { "ENV", "/ram" }, { "DEVS", "/cd/Amiga/Devs" } };
        for (i = 0; i < (int)(sizeof own / sizeof own[0]); i++)
            qrx_mos_assign(&m, own[i][0], own[i][1]);
    }
    for (i = 0; i < nassigns; i++) {\n        char name[64];'''),
                  ('mount_handler[512], mount_startup[1024]', 'mount_handler[256], mount_startup[256]')],
    'qrx_os3.c': [('        case -636:     /* CacheClearU */\n        case -642:     /* CacheClearE */\n', '        case -636:     /* CacheClearU */\n        case -642: {   /* CacheClearE */\n            void qrx_code_all_written(void);\n            qrx_code_all_written();\n            }\n'),
                  ('    if (m->mem_size < CHIP_HI || getenv("QRX_OS3_NOCHIPS") ||\n        qrx_mos_alloc_abs(m, CHIP_LO, CHIP_HI - CHIP_LO) != CHIP_LO)\n        return;\n', ''),
                  ('o->cpu.amiga_chips = !getenv("QRX_OS3_NOBLITTER");', 'o->cpu.amiga_chips = 0;'), ('memcpy(m->mem + 0xDFF004u, b, 4);', '(void)b;'),
                  ('    memcpy(m->mem + 0xDFE000u, m->mem + 0xDFF000u, 0x200u);\n', ''), ('o->cpu.ac68080 = !getenv("QRX_OS3_NO68080");', 'o->cpu.ac68080 = 0;')],
    'qrx_mos_gui.c': [
                      # colour tables lie in the program's memory, high byte first
                      ('        LoadRGB32(vp, (const ULONG *)G(QRX_A(1)));', '''        for (t = QRX_A(1); (n = RD32(t) >> 16) != 0;) {
            uint32_t i = RD32(t) & 0xFFFFu;
            for (t += 4; n--; t += 12) SetRGB32(vp, i++, RD32(t), RD32(t + 4), RD32(t + 8));
        }'''),
                      ('        LoadRGB4(vp, (UWORD *)G(QRX_A(1)), (WORD)QRX_D(0));', '''    {
        uint32_t i;
        for (i = 0; i < QRX_D(0); i++) {
            unsigned c = RD16(QRX_A(1) + i * 2);
            SetRGB4(vp, i, c >> 8 & 15, c >> 4 & 15, c & 15);
        }
    }'''),
                      ('        GetRGB32(cm, QRX_D(0), QRX_D(1), (ULONG *)G(QRX_A(1)));', '''    {
        uint32_t i, j;
        ULONG v[3];
        for (i = 0; i < QRX_D(1); i++) {
            GetRGB32(cm, QRX_D(0) + i, 1, v);
            for (j = 0; j < 3; j++) WR32(QRX_A(1) + i * 12 + j * 4, v[j]);
        }
    }'''),
                      ('    ht[n].ti_Tag = SA_ErrorCode;\n', '''    {
        uint32_t k, t, c = 0, z = 0;
        for (k = 0; k < n; k++)
            if (ht[k].ti_Tag == SA_Colors32 && ht[k].ti_Data) {
                for (t = z = (uint32_t)((uint8_t *)ht[k].ti_Data - m->mem); qrx_mos_valid(m, t, 4) && (c = RD32(t) >> 16); t += 4 + c * 12) ;
                free(c32);
                if ((c32 = (ULONG *)malloc(t - z + 4)))
                    for (c = 0; c <= (t - z) / 4; c++) {
                        c32[c] = RD32(z + c * 4);
                    }
                ht[k].ti_Data = (IPTR)c32;
            }
    }
    ht[n].ti_Tag = SA_ErrorCode;
'''),
                      ('static uint32_t open_screen(qrx_mos_t *m, uint32_t ns, uint32_t tags)\n{\n', 'static uint32_t open_screen(qrx_mos_t *m, uint32_t ns, uint32_t tags)\n{\n    ULONG *c32 = NULL;\n'),
                      ('    free(cs);\n    if (errstore)', '    free(cs);\n    free(c32);\n    if (errstore)'),
                      ('    { -588, "EasyRequestArgs", i_easyrequestargs, 0 },', '''    { -588, "EasyRequestArgs", i_easyrequestargs, 0 },
    { -594, "BuildEasyRequestArgs", i_buildeasy, 0 },
    { -600, "SysReqHandler", i_sysreq, 0 },
    { -372, "FreeSysRequest", i_freesysreq, 0 },
    { -474, "QueryOverscan", i_queryoverscan, 0 },'''),
                      ('static uint32_t g_getrgb32(qrx_mos_t *m)', '''static uint32_t g_getrgb4(qrx_mos_t *m)
{
    struct ColorMap *cm = host_cm(m, QRX_A(0));
    return cm ? (uint32_t)GetRGB4(cm, (LONG)QRX_D(0)) : 0xFFFFFFFFu;
}
static uint32_t g_askfont(qrx_mos_t *m)
{
    uint32_t f = RD32(QRX_A(1) + 52), ta = QRX_A(0);
    WR32(ta, f ? RD32(f + 10) : 0);
    WR32(ta + 4, f ? RD32(f + 20) : 0);         /* YSize, Style, Flags */
    return 0;
}
/* the requester is answered while it is built: SysReqHandler tells the answer */
static uint32_t easy_win, easy_answer;
static uint32_t i_easyrequestargs(qrx_mos_t *m);
static uint32_t i_buildeasy(qrx_mos_t *m)
{
    easy_answer = i_easyrequestargs(m);
    if (!easy_win) easy_win = qrx_mos_perm(m, 256, 4);
    return easy_win;
}
static uint32_t i_sysreq(qrx_mos_t *m) { (void)m; return easy_answer; }
static uint32_t i_freesysreq(qrx_mos_t *m) { (void)m; return 0; }
static uint32_t i_queryoverscan(qrx_mos_t *m)
{
    uint32_t id = QRX_A(0), r = QRX_A(1);
    if (!qrx_mos_valid(m, r, 8)) return 0;
    WR32(r, 0);
    WR32(r + 4, (id & 0x8000u ? 639u : 319u) << 16 | (id & 4u ? 479u : 239u));
    return 1;
}
static uint32_t g_getrgb32(qrx_mos_t *m)'''),
                      ('    { -900, "GetRGB32", g_getrgb32, 0 },', '    { -900, "GetRGB32", g_getrgb32, 0 },\n    { -582, "GetRGB4", g_getrgb4, 0 },\n    { -474, "AskFont", g_askfont, 0 },\n    { -480, "AddFont", g_nop, 0 },\n    { -486, "RemFont", g_nop, 0 },'),
('#ifdef __AROS__', '#if 1'), ('#define MAX_OBJ 2048', '#define MAX_OBJ 512'),
                      # a buffer smaller than the structure gets the part that fits (HippoPlayer asks for 40 bytes)
                      ('static uint32_t g_getdisplayinfodata(qrx_mos_t *m)', 'static uint32_t displayinfodata(qrx_mos_t *m)'),
                      ('    { -756, "GetDisplayInfoData", g_getdisplayinfodata', '    { -756, "GetDisplayInfoData", g_displayinfopart'),
                      ('    { -444, "RemoveGList", i_removeglist, 0 },', '    { -444, "RemoveGList", i_removeglist, 0 },\n    { -228, "RemoveGadget", i_removegadget, 0 },'),
                      ('/* the program\'s string gadgets from guest gadget g on (count, -1 all): their text to the host */', '''static uint32_t i_removegadget(qrx_mos_t *m)
{
    struct Window *w = host_win(m, QRX_A(0));
    struct Gadget *g = host_gad(m, QRX_A(1));
    return w && g ? (uint32_t)RemoveGList(w, g, 1) : (uint32_t)-1;
}
/* the program\'s string gadgets from guest gadget g on (count, -1 all): their text to the host */'''),
                      ('static uint32_t g_writepixel(qrx_mos_t *m)', '''static uint32_t g_cleareol(qrx_mos_t *m)
{
    RP_OR_RET(rp);
    ULONG pen = GetAPen(rp);
    LONG y = rp->cp_y - rp->TxBaseline, r = rp->BitMap ? (LONG)GetBitMapAttr(rp->BitMap, BMA_WIDTH) - 1 : -1;
    if (r < rp->cp_x) return 0;
    SetAPen(rp, GetBPen(rp));
    RectFill(rp, rp->cp_x, y, r, y + rp->TxHeight - 1);
    SetAPen(rp, pen);
    return 0;
}
static uint32_t g_writepixel(qrx_mos_t *m)'''),
                      ('static const qrx_mos_func_t graphics_funcs[] = {', '''static uint32_t g_displayinfopart(qrx_mos_t *m)
{
    uint32_t buf = QRX_A(1), size = QRX_D(0), r;
    uint8_t keep[160];
    if (size >= sizeof keep || !qrx_mos_valid(m, buf, size + sizeof keep))
        return displayinfodata(m);
    memcpy(keep, m->mem + buf + size, sizeof keep);
    qrx_mos_setreg(m, QRX_MOS_EH_D(0), sizeof keep);
    r = displayinfodata(m);
    memcpy(m->mem + buf + size, keep, sizeof keep);
    return r > size ? size : r;
}
static const qrx_mos_func_t graphics_funcs[] = {
    { -42, "ClearEOL", g_cleareol, 0 },''')],
}
# ReAction, BOOPSI, datatypes and Picasso96, sockets
os3['qrx_mos_socket.c'] = [('            h->ss_family = AF_UNIX;', '            h->ss_family = 255;'), ('AF_UNIX', '255'), ('        case 0x0200: *hn = SO_REUSEPORT; return 1;\n', ''),
    ('    if (hl == SOL_SOCKET && hn == SO_LINGER && D(3) >= 8) {', '    if (0) {\n        struct linger { int l_onoff, l_linger; };'),
    ('        ioctl((int)fd, FIONREAD, &n);', '        { static uint8_t peek[2048]; int k = (int)recv((int)fd, peek, sizeof peek, MSG_PEEK | MSG_DONTWAIT); n = k > 0 ? k : 0; }'),
    ('getservbyname(name, proto[0] ? proto : NULL)', 'dc_service(name, 0)'), ('getservbyport((int)htons((uint16_t)D(0)), proto[0] ? proto : NULL)', 'dc_service(NULL, (uint16_t)D(0))'),
    ('static uint32_t put_servent(', '''struct servent { const char *s_name; int s_port; const char *s_proto; };
static struct servent *dc_service(const char *name, unsigned port)
{
    static const struct { const char *n; uint16_t p; } known[] = { { "http", 80 }, { "https", 443 }, { "ftp", 21 }, { "telnet", 23 }, { "ssh", 22 }, { "smtp", 25 }, { "domain", 53 }, { "pop3", 110 }, { "imap", 143 }, { "ntp", 123 }, { "irc", 6667 } };
    static struct servent s;
    unsigned i;
    for (i = 0; i < sizeof known / sizeof known[0]; i++)
        if (name ? !strcasecmp(name, known[i].n) : port == known[i].p) {
            s.s_name = known[i].n; s.s_port = htons(known[i].p); s.s_proto = "tcp";
            return &s;
        }
    return NULL;
}
static uint32_t put_servent('''),]
os3['qrx_os4_png.c'] = [('#include <zlib.h>', '#include "dc_inflate.h"')]
for n in ('qrx_mos_exec.c qrx_mos_native.c qrx_mos_stubs.c qrx_mos_math.c qrx_mos_iffparse.c qrx_mos_datatypes.c qrx_mos_rexxbridge.c '
          'qrx_os3_bridge.c qrx_os4_boopsi.c qrx_os4_reaction.c qrx_os4_gfx.c qrx_os4_ilbm.c qrx_os4_jpeg.c qrx_os3_math.c qrx_os3_ocs.c qrx_os3_libs68.c qrx_os3_handler.c').split():
    os3.setdefault(n, [])
# the translator has to hear where the libraries write what may be code
os3['qrx_mos_exec.c'] += [('static uint32_t f_copymem(qrx_mos_t *m)\n', 'void qrx_code_written(uint32_t a, uint32_t n);\nvoid qrx_code_all_written(void);\nstatic uint32_t f_copymem(qrx_mos_t *m)\n'),
                       ('    if (n && qrx_mos_valid(m, src, n) && qrx_mos_valid(m, dst, n))\n        qrx_mos_copy(m->mem + dst', '    if (n && qrx_mos_valid(m, src, n) && qrx_mos_valid(m, dst, n))\n        qrx_code_written(dst, n), qrx_mos_copy(m->mem + dst')]
os3['qrx_mos_dos.c'] += [('    if (!len)\n        return 0;\n    if (n + 1 > len) {', '    if (!len) { set_err(m, ERROR_LINE_TOO_LONG); return 0; }     /* getcwd() asks this way how long it is */\n    if (n + 1 > len) {')]
os3['qrx_mos_dos.c'] += [('static uint32_t d_read(qrx_mos_t *m)\n', 'void qrx_code_written(uint32_t a, uint32_t n);\nstatic uint32_t d_read(qrx_mos_t *m)\n'),
                      ('    if (len && f->ungot >= 0) {\n        m->mem[buf]', '    qrx_code_written(buf, len);\n    if (len && f->ungot >= 0) {\n        m->mem[buf]'),
                      ('        return 0;\n    if (args_left(m, QRX_D(1))) {\n        uint32_t k = 0;\n        for (; k < (uint32_t)total', '        return 0;\n    qrx_code_written(buf, (uint32_t)total);\n    if (args_left(m, QRX_D(1))) {\n        uint32_t k = 0;\n        for (; k < (uint32_t)total')]
os3['qrx_mos.c'] += [('uint32_t qrx_mos_alloc(qrx_mos_t *m, uint32_t size, uint32_t flags)\n{\n', 'void qrx_code_written(uint32_t a, uint32_t n);\nuint32_t qrx_mos_alloc(qrx_mos_t *m, uint32_t size, uint32_t flags)\n{\n'),
                     ('            if (flags & MEMF_CLEAR)\n                memset(m->mem + cur + HDR', '            qrx_code_written(cur, bsize);      /* what was there before is over */\n            if (flags & MEMF_CLEAR)\n                memset(m->mem + cur + HDR')]
# a class library starts its clipboard process while it is opened: the wait inside that call lets the others run
os3['qrx_mos.c'] += [('    uint32_t top = m->ext_magic ? 1u : 0u, depth = m->depth;', '    uint32_t top = m->ext_magic && !m->cpu68_run ? 1u : 0u, depth = m->depth;'),
                     ('    if (m->cpu68_run || m->ntasks < 2 || depth <= top', '    if (m->ntasks < 2 || depth <= top')]
# intuition's other classes (the scroll bars and models are kept, not shown)
os3['qrx_os4_boopsi.c'] += [('    qrx_os4_reaction_init(m);\n}', '''    new_class(m, "propgclass", classes[B_GADGET].cl, 24, entry0 + 4u * B_BUTTON, B_BUTTON);
    new_class(m, "strgclass", classes[B_GADGET].cl, 0, entry0 + 4u * B_BUTTON, B_BUTTON);
    new_class(m, "groupgclass", classes[B_GADGET].cl, 0, entry0 + 4u * B_BUTTON, B_BUTTON);
    new_class(m, "frameiclass", classes[B_IMAGE].cl, 0, entry0 + 4u * B_SYSI, B_SYSI);
    new_class(m, "fillrectclass", classes[B_IMAGE].cl, 0, entry0 + 4u * B_SYSI, B_SYSI);
    new_class(m, "itexticlass", classes[B_IMAGE].cl, 0, entry0 + 4u * B_SYSI, B_SYSI);
    new_class(m, "icclass", root, 0, entry0 + 4u * B_POINTER, B_POINTER);
    new_class(m, "modelclass", root, 0, entry0 + 4u * B_POINTER, B_POINTER);
    qrx_os4_reaction_init(m);
}''')]
os3['qrx_os3_bridge.c'] += [('!strcmp(nm, "gadgetclass") || !strcmp(nm, "buttongclass") ||', '!strcmp(nm, "gadgetclass") || !strcmp(nm, "buttongclass") || '
    '!strcmp(nm, "propgclass") || !strcmp(nm, "strgclass") || !strcmp(nm, "groupgclass") || !strcmp(nm, "frameiclass") || !strcmp(nm, "fillrectclass") || '
    '!strcmp(nm, "itexticlass") || !strcmp(nm, "icclass") || !strcmp(nm, "modelclass") ||')]
# programs that look for a Vampire's instructions with a tc_TrapCode of their own
os3['qrx_os3.c'] += [('        qrx_mos_stop(m, "68k: instruction %04x %04x at 0x%08x is not supported",', '        if (trap_code(m, qrx_mos_rd16(m, (uint32_t)c->fault_pc) >> 12 == 15 ? 11u : 4u, (uint32_t)c->fault_pc)) return QRX_PPC_OK;\n'
    '        qrx_mos_stop(m, "68k: instruction %04x %04x at 0x%08x is not supported",')]
# the usual way to share a port between windows: open without IDCMP, set UserPort, ModifyIDCMP()
os3['qrx_mos_gui.c'] += [('    if (QRX_D(0) && !o->b) {\n', '    if (QRX_D(0) && !o->b && RD32(o->guest + 86)) { o->b = RD32(o->guest + 86); o->flags |= OF_USERPORT; }\n    if (QRX_D(0) && !o->b) {\n')]
# menus a program made of its own structures, without GadTools
os3['qrx_mos_gui.c'] += [('static uint32_t gt_createmenus(qrx_mos_t *m)\n{', """/* Menus the program made itself: rebuilt here, and brought up to date whenever it sets them */
typedef struct { struct MenuItem i; struct IntuiText t; } own_item;
static struct MenuItem *own_items(qrx_mos_t *m, uint32_t g, int deep)
{
    struct MenuItem *first = NULL, **to = &first;
    int n = 0;
    for (; g && n < 200; g = RD32(g), n++) {
        gobj_t *o = find_guest(m, K_ITEM, g);
        own_item *h;
        uint32_t t;
        if (!qrx_mos_valid(m, g, GITEM_SIZE)) break;
        if (o && !(o->flags & OF_IMPORT)) break;
        if (!o) {
            if (!(h = (own_item *)calloc(1, sizeof *h))) break;
            if (!(o = add_obj(m, K_ITEM, g, h))) { free(h); break; }
            o->flags |= OF_IMPORT;
        }
        h = (own_item *)o->host;
        h->i.LeftEdge = (WORD)RD16(g + 4); h->i.TopEdge = (WORD)RD16(g + 6); h->i.Width = (WORD)RD16(g + 8); h->i.Height = (WORD)RD16(g + 10);
        h->i.Flags = RD16(g + 12); h->i.MutualExclude = (LONG)RD32(g + 14); h->i.Command = (BYTE)qrx_mos_rd8(m, g + 26); h->i.NextSelect = MENUNULL;
        t = RD32(g + 18); h->i.ItemFill = NULL; h->i.NextItem = NULL;
        if ((h->i.Flags & ITEMTEXT) && t && qrx_mos_valid(m, t, 20)) { h->t.IText = (UBYTE *)G(RD32(t + 12)); if (h->t.IText) h->i.ItemFill = &h->t; }
        h->i.SubItem = deep ? own_items(m, RD32(g + 28), 0) : NULL;
        *to = &h->i; to = &h->i.NextItem;
    }
    return first;
}
static struct Menu *own_menus(qrx_mos_t *m, uint32_t g)
{
    struct Menu *first = NULL, **to = &first;
    int n = 0;
    for (; g && n < 32; g = RD32(g), n++) {
        gobj_t *o = find_guest(m, K_MENU, g);
        struct Menu *h;
        if (!qrx_mos_valid(m, g, GMENU_SIZE)) break;
        if (o && !(o->flags & OF_IMPORT)) return n ? first : (struct Menu *)o->host;    /* GadTools made it */
        if (!o) {
            if (!(h = (struct Menu *)calloc(1, sizeof *h))) break;
            if (!(o = add_obj(m, K_MENU, g, h))) { free(h); break; }
            o->flags |= OF_IMPORT;
        }
        h = (struct Menu *)o->host;
        h->LeftEdge = (WORD)RD16(g + 4); h->TopEdge = (WORD)RD16(g + 6); h->Width = (WORD)RD16(g + 8); h->Height = (WORD)RD16(g + 10);
        h->Flags = RD16(g + 12); h->MenuName = RD32(g + 14) ? (STRPTR)G(RD32(g + 14)) : (STRPTR)""; h->NextMenu = NULL;
        h->FirstItem = own_items(m, RD32(g + 18), 1);
        *to = h; to = &h->NextMenu;
    }
    return first;
}

static uint32_t gt_createmenus(qrx_mos_t *m)
{"""),
    ('    struct Menu *h = host_menu(m, QRX_A(1));\n    if (!w || !h)\n        return 0;\n    return SetMenuStrip', '    struct Menu *h = own_menus(m, QRX_A(1));\n    if (!w || !h)\n        return 0;\n    return SetMenuStrip'),
    ('    struct Menu *h = host_menu(m, QRX_A(1));\n    if (!w || !h)\n        return 0;\n    return ResetMenuStrip', '    struct Menu *h = own_menus(m, QRX_A(1));\n    if (!w || !h)\n        return 0;\n    return ResetMenuStrip')]
os3['qrx_mos_gui.c'] += [('        if (!(h = import_gadget(m, g)))\n            break;', '        if (!(h = import_gadget(m, g)))\n            continue;                     /* the program draws that one itself */')]
for n, c in os3.items():
    copy(q3 + n, 'os3/' + n, *c)
copy(q3 + 'qrx_mos_os3libs.c', 'os3/qrx_mos_os3libs.c', end='/* ------------------------------------------------------------------ z.library */')    # needs zlib
for f in glob.glob(q3 + '*.h') + glob.glob(ec + 'include/*.h') + glob.glob(ec + 'full68k/*.h'):
    if os.path.basename(f) != 'qrx_mos.h':
        copy(f, 'os3/' + os.path.basename(f))
copy(ec + 'full68k/qrx68100ec64.c', 'os3/qrx68100ec64.c',
     ('_longjmp(', 'longjmp('), ('_setjmp(', 'setjmp('), ('#include <setjmp.h>', '#include <setjmp.h>\n' + chip.strip()),
     ('    if (a >= c->ram_size || n > c->ram_size - a) { c->fault_addr', '    if (a >= c->ram_size || n > c->ram_size - a) { uint8_t *p = a < 0x1000000u ? qrx_dc_chip((uint32_t)a, n) : NULL; if (p) return p; c->fault_addr'),
     ('        unsigned __int128 r;\n', '        uint64_t r;\n'),
     ('            r = is_signed ? (unsigned __int128)((__int128)(int64_t)src * (int64_t)c->d[dl])\n                          : (unsigned __int128)src * c->d[dl];\n', '            unimpl(x);\n'),
     ('(uint64_t)(r >> 64)', '0'),
     # the common instructions on a way of their own, and what the translator has to hear about
     ('static void code_written(qec64_cpu *c, uint64_t a, unsigned n)\n{\n', 'void qrx_code_written(uint32_t a, uint32_t n);\nstatic void code_written(qec64_cpu *c, uint64_t a, unsigned n)\n{\n    qrx_code_written((uint32_t)a, n); return;\n'),
     ('enum qec64_status qec64_run(qec64_cpu *c, uint64_t max)', '#include "fast68.h"\n#include "jit68.h"\n#if defined(__sh__) && !defined(QRX_NO_JIT68)\n#define RUN68 jit68\n#else\n#define RUN68 fast68\n#endif\nenum qec64_status qec64_run(qec64_cpu *c, uint64_t max)'),
     ('        if (c->waiting) return QEC64_WAITING;\n        c->budget--;', '''        if (c->waiting) return QEC64_WAITING;
#ifndef QRX_NO_FAST68
        if (!c->m64) {
            unsigned n = RUN68(c, c->budget > 1000000u ? 1000000u : (unsigned)c->budget);
            c->budget -= n; c->instructions += n;
            if (!c->budget) break;
        }
#endif
        c->budget--;'''))
for f in ('dc_inflate.h', 'fast68.h', 'jit68.h', 'jit68gen.h', 'sh4emit.h'):
    copy(here + '/' + f, 'os3/' + f)
copy(here + '/os3_dc.c', 'os3/os3_dc.c')
