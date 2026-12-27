#!/usr/bin/env python3
"""profile.py torcs.elf log.txt: the functions with the most hits of sys/profile.inc. (c) 2026 Pascal Papara, GPL v3"""
import bisect
import collections
import subprocess
import sys

names = sorted((int(a, 16), n) for a, t, n in (x.split(None, 2) for x in subprocess.run(["sh-elf-nm", "-C", sys.argv[1]], capture_output=True, text=True).stdout.splitlines() if len(x.split(None, 2)) == 3) if t in "tTwW")
at, hits = [a for a, _ in names], collections.Counter()
for x in open(sys.argv[2], errors="replace"):
    w = x.split()
    if w[:2] == ["PROF", "begin"]:
        hits.clear()
        what = w[2]
    elif w[:2] == ["PROF", "end"]:
        total = sum(hits.values())
        print(what, total)
        for n, k in hits.most_common(28):
            print(f"  {k * 100 / total:5.1f} %  {n[:90]}")
    elif w[:1] == ["PROF"]:
        hits[names[bisect.bisect_right(at, int(w[1], 16) + 8) - 1][1]] += int(w[2])
