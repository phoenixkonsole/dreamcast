#!/usr/bin/env python3
"""prof.py CONSOLE.log PROGRAM.elf-before-strip [N]: the samples of the kernel's "prof" by function and address"""
import collections
import re
import subprocess
import sys

log, elf = sys.argv[1], sys.argv[2]
top = int(sys.argv[3]) if len(sys.argv) > 3 else 25
# the loader's layout: all SHF_ALLOC sections one behind the other
base, total = {}, 0
for l in subprocess.run(['sh-elf-readelf', '-SW', elf], capture_output=True, text=True).stdout.splitlines():
    m = re.match(r'\s*\[\s*(\d+)\]\s+(\S*)\s+(\S+)\s+([0-9a-f]{8}) ([0-9a-f]+) ([0-9a-f]+) \S+\s+([A-Za-z]*)\s+\d+\s+\d+\s+(\d+)', l)
    if m and 'A' in m[7]:
        al = max(1, int(m[8]))
        total = (total + al - 1) & -al
        base[int(m[1])] = total
        total += int(m[6], 16)
syms = []
for l in subprocess.run(['sh-elf-readelf', '-sW', elf], capture_output=True, text=True).stdout.splitlines():
    f = l.split()
    if len(f) == 8 and f[3] == 'FUNC' and f[6].isdigit() and int(f[6]) in base:
        syms.append((base[int(f[6])] + int(f[1], 16), int(f[2]), f[7]))
syms.sort()


def name(a):
    for s, n, t in syms:
        if s <= a < s + max(n, 2):
            return t, a - s
    return ('kernel %x' % a if a > 0x8c000000 else '?', 0)


fn, at = collections.Counter(), collections.Counter()
for m in re.finditer(r'^PC ([0-9a-f]+) ([0-9a-f]+)', open(log, errors='replace').read(), re.M):
    t, o = name(int(m[1], 16))
    fn[t] += 1
    at[f'{t}+{o:x}'] += 1
n = sum(fn.values())
for t, k in fn.most_common(top):
    print(f'{k * 100 / max(1, n):5.1f}%  {t}')
print()
for t, k in at.most_common(top):
    print(f'{k:5d}  {t}')
