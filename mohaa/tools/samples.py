#!/usr/bin/env python3
"""samples.py mohgame.elf LOG [N]: functions by time, from a build with -DMOH_SAMPLE."""
import collections, re, subprocess, sys
text = open(sys.argv[2], errors='replace').read()
limit = int(sys.argv[3]) if len(sys.argv) > 3 else 25
for what, body in re.findall(r'\[sample\] (.+? \d+)\n(.*?)\[sample\] end', text, re.S):
    pairs = re.findall(r'([0-9a-f]{8}),([0-9a-f]{8})', body)
    every = sorted({a for p in pairs for a in p})
    out = subprocess.run(['sh-elf-addr2line', '-fCe', sys.argv[1], *every], capture_output=True, text=True).stdout.split('\n')
    name = {a: out[2 * i].replace('(anonymous namespace)::', '').split('(')[0] for i, a in enumerate(every)}
    print(f'{what}: {len(pairs)} samples')
    for title, key in ('at', lambda p: name[p[0]]), ('at < caller', lambda p: f'{name[p[0]]} < {name[p[1]]}'):
        print(' ', title)
        for k, n in collections.Counter(map(key, pairs)).most_common(limit):
            print(f'  {100 * n / len(pairs):5.1f} %  {k}')
