#!/usr/bin/env python3
"""exports.py OUT.c exports.txt HEADER... : the table the loader binds programs to (kernel/loader.c)"""
import re
import sys

names = {}
for line in open(sys.argv[2]):
    for w in line.split('#')[0].split():
        n, _, t = w.partition('=')
        names[n] = t or n
for h in sys.argv[3:]:
    text = re.sub(r'/\*.*?\*/', ' ', open(h).read(), flags=re.S)
    text = text.replace('extern "C" {', '')
    text = re.sub(r'^\s*#.*$', '', text, flags=re.M)
    for stmt in re.sub(r'\{[^{}]*\}', '', text).split(';'):
        if 'typedef' in stmt or 'static' in stmt:
            continue
        m = re.search(r'(\w+)\s*\([^()]*(\([^()]*\)[^()]*)*\)\s*(__attribute__\(\(\w+\)\))?\s*$', stmt.strip())
        if m and '(' in stmt:
            names.setdefault(m.group(1), m.group(1))
        else:
            m = re.search(r'extern\s+struct\s+\w+\s*\*\s*(\w+)\s*$', stmt.strip())
            if m:
                names.setdefault(m.group(1), m.group(1))
for hidden in ('qgl_pending', 'qgl_render', 'qgl_window_gone', 'qgl_proc_gone'):
    names.pop(hidden, None)
items = sorted((('_' + n).encode(), '_' + t) for n, t in names.items())
with open(sys.argv[1], 'w') as f:
    f.write('/* made by tools/exports.py */\ntypedef struct { const char *name; void *addr; } QExport;\n')
    for i, (n, t) in enumerate(items):
        f.write(f'extern char s{i}[] __asm__("{t}");\n')
    f.write('const QExport qrx_exports[] = {\n')
    for i, (n, t) in enumerate(items):
        f.write(f'    {{ "{n.decode()}", s{i} }},\n')
    f.write(f'}};\nconst int qrx_nexports = {len(items)};\n')
print(len(items), 'exports')
