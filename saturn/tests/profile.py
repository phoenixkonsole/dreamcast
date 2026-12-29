#!/usr/bin/env python3
"""Shares of the functions from the lines "PROF address hits" of a program built with PROFILE=n.   profile.py saturn.elf log.txt"""
import collections
import re
import subprocess
import sys

elf, log = sys.argv[1:3]
text = open(log, errors="replace").read()
whole, jit, heap = map(int, re.search(r"PROF all (\d+) jit (\d+) heap (\d+)", text).groups())
hits = {int(a, 16): int(n) for a, n in re.findall(r"PROF ([0-9a-f]{8}) (\d+)", text)}
names = []
for line in subprocess.run(["/opt/toolchains/dc/sh-elf/bin/sh-elf-nm", "-n", elf], capture_output=True, text=True).stdout.splitlines():
    p = line.split()
    if len(p) == 3 and p[1] in "tTwW" and not p[2].startswith("."):
        names.append((int(p[0], 16), p[2]))
share = collections.Counter({"(translated, SH-2)": jit, "(translated, DSP and 68000)": heap})
for a, n in hits.items():
    share[next((name for at, name in reversed(names) if at <= a + 16), "?")] += n
for name, n in share.most_common(60):
    print(f"{100 * n / whole:5.1f} %  {name}")
