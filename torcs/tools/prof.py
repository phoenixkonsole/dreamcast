#!/usr/bin/env python3
"""usage: prof.py ELF LOG   - the functions that took the most time, from a program built with TC_PROF"""
import bisect
import collections
import subprocess
import sys
sym = []
for l in subprocess.run(["sh-elf-nm", "-C", "--defined-only", sys.argv[1]], capture_output=True, text=True).stdout.splitlines():
    a, t, n = l.split(" ", 2)
    if t in "tTwW":
        sym.append((int(a, 16), n))
sym.sort()
at, count = [s[0] for s in sym], collections.Counter()
for l in open(sys.argv[2], errors="replace"):
    w = l.split()
    if l.startswith("PROF end"):
        n = sum(count.values())
        for f, k in count.most_common(38):
            print(f"{100 * k / max(n, 1):5.1f} %  {k:6}  {f[:110]}")
        count.clear()
    elif l.startswith("PROF"):
        print("--", " ".join(w[1:]))
    elif l.startswith("P ") and len(w) == 3:
        i = bisect.bisect_right(at, int(w[1], 16) + 16) - 1
        count[sym[max(i, 0)][1]] += int(w[2])
