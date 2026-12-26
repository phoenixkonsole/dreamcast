#!/usr/bin/env python3
"""Names the places that SAM_PROFILE printed: profile.py LOG [ELF] [COUNT]"""
import bisect
import collections
import re
import subprocess
import sys

log = open(sys.argv[1], errors="replace").read()
elf = sys.argv[2] if len(sys.argv) > 2 else "build/sam/dc/sam.elf"
count = int(sys.argv[3]) if len(sys.argv) > 3 else 40
names = []
for line in subprocess.run(["sh-elf-nm", "-nC", elf], capture_output=True, text=True, check=True).stdout.splitlines():
    a = line.split(" ", 2)
    if len(a) == 3 and a[1] in "tTwW":
        names.append((int(a[0], 16) & 0xffffff, a[2]))
at = [n[0] for n in names]


def name(pc):
    return names[max(0, bisect.bisect_right(at, pc) - 1)][1][:90]


own, by = collections.Counter(), collections.defaultdict(collections.Counter)
for line in re.findall(r"\[PROF\]((?: [0-9a-f]+:[0-9a-f]+)+)", log):
    for a in line.split():
        pc, pr = (int(x, 16) for x in a.split(":"))
        own[name(pc)] += 1
        by[name(pc)][name(pr)] += 1
total = sum(own.values())
print(total, "samples")
for n, c in own.most_common(count):
    print(f"{100 * c / total:5.1f}% {n}   <- " + ", ".join(f"{m[:50]} {k}" for m, k in by[n].most_common(2) if m != n))
