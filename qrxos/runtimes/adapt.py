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


def copy(path, to, *subs):
    s = open(path, encoding='latin1').read()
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
tree('core', {
    'qrx86core.h': [(hot, ''), (flags, flags + hot + '    uint32_t yield_left;\n    void (*yield_hook)(x86cpu *c);\n    int door, hostrun;\n'),
                    ('    x86page *dir[1024];\n', ''), (tables, ''),
                    ('    int door;\n    uint32_t (*door_alloc)', '    uint32_t (*door_alloc)'),
                    ('    void (*yield_hook)(x86cpu *c);       /* lets other guest threads run between door quanta */\n', ''),
                    ("    uint32_t yield_left;                /* without a door: instructions until yield_hook runs again */\n", ''),
                    ("    int hostrun;                        /* QRX OS One 64: x86 code runs on the host (board service 17), nothing else */\n", ''),
                    ('    uint64_t (*tsc_hook)(x86cpu *c);\n', '    uint64_t (*tsc_hook)(x86cpu *c);\n' + tables + '    x86page *dir[1024];\n')],
})
tree('qmath', {})
for f in glob.glob(x86 + '/qmath/include/*'):
    copy(f, 'qmath/include/' + os.path.basename(f))
# ---- Linux i386
tree('linux', {
    'qrx86linux.c': [('#define LX_STACK_SIZE (2u * 1024u * 1024u)', '#define LX_STACK_SIZE (128u * 1024u)'),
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
                     ('            if (!s->mem) continue;\n', '            if (!s->mem) continue;\n            if (s->flags & X86_PG_EXT) { x86_map_ext(&c->cpu, a, X86_PAGE_SIZE, s->mem, 0); continue; }\n'),
                     ('x86_protect(c, a, l, (a3 & 2u) != 0);', 'if (a3 & 2u) own_pages(c, a, l);\n        x86_protect(c, a, l, (a3 & 2u) != 0);'),
                     ('#include "qrx_x11.h"', '#include "qrx_x11.h"\n#include <qrx/qrx.h>')],
    'qrx_x11.c': [('#ifdef __AROS__\n#include "qrx_x11_aros.h"\n#else', '#ifdef __QRXOS__\n#include "qrx_x11_dc.h"\n#else'),
                  ('#define QXX_LIMIT (1024u * 1024u)', '#define QXX_LIMIT (512u * 1024u)')],
    'qrx_i386_main.c': [('"TERM=dumb"', '"TERM=ansi"')],
})
copy(here + '/qrx_x11_dc.h', 'linux/qrx_x11_dc.h')
copy(here + '/share_dc.h', 'linux/share_dc.h')
