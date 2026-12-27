#!/usr/bin/env python3
"""usage: profile.py ELF LOG [NUMBER] [NM]
What takes the time, by function, from the last whole PROF block of a log (make PROFILE=1)."""
import bisect
import collections
import re
import subprocess
import sys

elf, log = sys.argv[1:3]
number, nm = int(sys.argv[3]) if len(sys.argv) > 3 else 40, sys.argv[4] if len(sys.argv) > 4 else "sh-elf-nm"
syms = sorted((int(a, 16), n) for a, t, n in (v.split() for v in subprocess.check_output([nm, elf], text=True).splitlines()
                                             if len(v.split()) == 3) if t in "tT")
keys = [a for a, _ in syms]
blocks = re.findall(r"PROF (\d+) (\d+)\r?\n(.*?)PROF end", open(log, errors="replace").read(), re.S)
for total, frames, text in blocks[-1:]:
    c = collections.Counter()
    for a, n in re.findall(r"P (\w+) (\d+)", text):
        i = bisect.bisect_right(keys, int(a, 16) + 31) - 1
        c[syms[i][1]] += int(n)
    print(total, "samples", frames, "frames")
    for name, n in c.most_common(number):
        print(f"{100 * n / int(total):5.1f}% {name}")
