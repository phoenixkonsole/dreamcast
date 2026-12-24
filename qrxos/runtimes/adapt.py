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
# ---- Windows
tree('win32', {
    'qrxwin.h': [('#define QW_THUNK_MAX    4096u', '#define QW_THUNK_MAX    1536u'), ('#define QW_STACK_SIZE   0x00100000u', '#define QW_STACK_SIZE   0x00030000u'),
                 ('#define QW_WTEXT 4096', '#define QW_WTEXT 1024'), ('#define QW_MAXWND 512', '#define QW_MAXWND 160'), ('#define QW_MAXOBJ 2048', '#define QW_MAXOBJ 768'),
                 ('#define QW_MAXCLS 256', '#define QW_MAXCLS 96'), ('#define QW_MAXMENU 64', '#define QW_MAXMENU 40'), ('#define QW_MAXQ 512', '#define QW_MAXQ 256'),
                 ('#define QW_MAXMOD 64', '#define QW_MAXMOD 32')],
    'qrx_win32_main.c': [('static qwin g_w;', 'static qwin g_w;\n#define execvp(a, b) (-1)'), ('    w->be = &qw_headless;', '    { extern const qbackend qw_dc; w->be = script ? &qw_headless : &qw_dc; }')],
    'backend_headless.c': [('uint64_t qw_real_us(void) { struct', 'static uint64_t hl_real_us(void) { struct')],
    'sound_ec64.c': [('#if defined(__m68k64__)\n', '#include "sound_dc.h"\n#if defined(QRX_DC)\n'), ('#define MIX_RATE 48000u', '#define MIX_RATE 22050u'),
                     ('if (g_board < 0) g_board = R64(0) == BOARD_ID_MAGIC;', 'if (g_board < 0) g_board = dcs_open();'), ('R32(AUDIO_QUEUED)', 'dcs_queued()'),
                     ('    R64(AUDIO_ADDR) = (uint64_t)(uintptr_t)g_out;\n    R32(AUDIO_FRAMES) = n;\n    R32(AUDIO_GO) = 1;', '    dcs_put(g_out, n);')],
    'threads.c': [('#include <ucontext.h>', ''), ('#elif defined(__m68k64__)', '#elif defined(QRX_DC)\n#include "co_dc.h"\n#elif defined(__m68k64__)'),
                  ('#define QT_CSTACK (256u * 1024u)', '#define QT_CSTACK (64u * 1024u)'), ('#define QT_GUEST_STACK (1024u * 1024u)', '#define QT_GUEST_STACK (64u * 1024u)'),
                  ('if (!stack_bytes || stack_bytes < 64u * 1024u) stack_bytes', 'if (stack_bytes < 64u * 1024u || stack_bytes > 256u * 1024u) stack_bytes')],
    'compat.c': [('#elif defined(__linux__)\n    /* a host build', '#elif defined(QRX_DC)\n    { char cmd[120], err[160]; extern void *qrx_launch(const char *, const char *, void *, char *, int); extern void *qcon_current(void);\n    snprintf(cmd, sizeof cmd, "-P \\"%s\\"", p->file);\n    if (!qrx_launch("/cd/Runtimes/qrx-win32", cmd, qcon_current(), err, sizeof err)) { qw_log(w, "%s", err); return 0; }\n    p->started = 1; return 1; }\n#elif defined(__linux__)\n    /* a host build'),
                 ('"qrxp.%ld.%d", (long)getpid()', '"/ram/qrxp.%lx.%d", (long)(uintptr_t)&g_p'),
                 ('    if (!c || !*c) return REG_FILE_OLD;', '    return "/ram/" REG_FILE_OLD;'), ('#define MAXSYNC 1024', '#define MAXSYNC 256'),
                 ('static char g_atom[256][256];', 'static char g_atom[64][256];'), ('#define PROP_MAX 512', '#define PROP_MAX 128')],
    'files.c': [('#if !defined(__AROS__) && !defined(__m68k64__)', '#if !defined(__AROS__) && !defined(__m68k64__) && !defined(QRX_DC)'), ('#define QF_MAX 512', '#define QF_MAX 48'),
                # the disc cannot be written: a file that is not there is one of the RAM disk
                ('    host_path(rel, host, max);\n}', '    host_path(rel, host, max);\n    { struct stat st; const char *b = strrchr(host, \'/\'); if (!strncmp(host, "/cd/", 4) && b && b[1] && stat(host, &st)) { char t[256]; snprintf(t, sizeof t, "/ram/%s", b + 1); snprintf(host, max, "%s", t); } }\n}')],
    'com.c': [('#define EXP_MAX 4096', '#define EXP_MAX 128'), ('#define PRX_MAX 4096', '#define PRX_MAX 128'), ('#define TH_MAX 8192', '#define TH_MAX 512')],
    'extra.c': [('#define QW_MAXENV 128', '#define QW_MAXENV 40'), ('U("SetWindowPlacement", x_ok1, 2)', 'U("SetWindowPlacement", x_SetWindowPlacement, 2)'),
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
    'user.c': [('#define TV_MAX 4096', '#define TV_MAX 256'), ('#define LVX_ROWS 128', '#define LVX_ROWS 48'),
               ('static uint8_t g_vga[4][65536];', 'static uint8_t (*g_vga)[65536];'),
               ('x86_map_ext(C, 0xA0000u, 0x10000u, g_vga[k], 1);', 'if (!g_vga) g_vga = calloc(4, 65536);\n    if (g_vga) x86_map_ext(C, 0xA0000u, 0x10000u, g_vga[k], 1);')],
    'gdi.c': [('#define NDIB 4096u', '#define NDIB 128u')],
    'storage.c': [('#define SOBJ_MAX 1024', '#define SOBJ_MAX 64')],
})
for f in ('backend_dc.c', 'co_dc.h', 'sound_dc.h'):
    copy(here + '/' + f, 'win32/' + f)
