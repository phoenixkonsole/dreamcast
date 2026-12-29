#!/usr/bin/env python3
"""memory.py PROGRAM PROFILE: memory by function, from the PC test (moh_profile.cpp)."""
import collections, subprocess, sys
rows = [l.split() for l in open(sys.argv[2])]
addresses = sorted({a for r in rows for a in r[1:] if a not in ('(nil)', '0')})
out = subprocess.run(['addr2line', '-fCe', sys.argv[1], *addresses], capture_output=True, text=True).stdout.split('\n')
name = {a: (out[2 * i].split('(')[0], out[2 * i + 1].split('/')[-1]) for i, a in enumerate(addresses)}
plain = ('Z_', 'Hunk_', '__wrap', 'operator', 'MEM_', 'CopyString', 'SV_Malloc', 'SV_Hunk', 'malloc', 'BLAlloc', 'TIKI_Alloc', 'TIKI_Cached', 'Skel_Alloc', 'Class::operator', 'gi', 'UI_', 'G_AllocateE', 'Com_Alloc', 'S_Malloc')
total, blocks = collections.Counter(), collections.Counter()
for r in rows:
    names = [name.get(a, ('?', '?')) for a in r[1:]]
    use = [n for n in names if not n[0].startswith(plain) and n[0] not in ('??', '?')
           and 'Alloc' not in n[0] and 'esize' not in n[0]][:2] or names[:1]
    key = ' < '.join(f'{f} {w}' for f, w in use)
    total[key] += int(r[0]); blocks[key] += 1
print(sum(total.values()), 'bytes in', len(rows), 'blocks')
for key, n in total.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 45):
    print(f'{n:9} {blocks[key]:6}  {key}')
