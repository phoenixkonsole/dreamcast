#!/usr/bin/env python3
"""profile.py LOG ELF: what PROFILE=n printed (sys/dcprofile.h), by the names of the functions"""
import re
import subprocess
import sys
from collections import Counter
names = [(int(a, 16), n) for a, t, n in (x.split() for x in subprocess.run(['/opt/toolchains/dc/sh-elf/bin/sh-elf-nm', '-n', sys.argv[2]], capture_output=True, text=True).stdout.splitlines() if len(x.split()) == 3) if t in 'tTwW']
text = open(sys.argv[1], 'rb').read().decode('latin-1')
every, jit = map(int, re.search(r'PROF all (\d+) jit (\d+)', text).groups())
sums = Counter({'(translated)': jit})
for a, n in re.findall(r'PROF (8c\w+) (\d+)', text):
    a = int(a, 16) + 15
    name = '?'
    for b, s in names:
        if b > a:
            break
        name = s
    sums[name] += int(n)
for n, c in sums.most_common(32):
    print(f'{100 * c / every:5.1f}  {n}')
