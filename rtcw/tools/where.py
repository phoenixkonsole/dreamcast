#!/usr/bin/env python3
"""Names for the addresses of a log made with "make WATCH=1": where.py rtcw.elf log [last]"""
import bisect, collections, os, subprocess, sys
profile = "-p" in sys.argv     # WATCH below 20: a list of the functions with their share
sys.argv = [a for a in sys.argv if a != "-p"]
elf, log = sys.argv[1:3]
nm = subprocess.run([os.environ.get("KOS_CC_BASE", "/opt/toolchains/dc/sh-elf") + "/bin/sh-elf-nm", "-n", elf], capture_output=True, text=True, check=True).stdout
syms = [(int(a, 16), n) for a, t, n in (l.split() for l in nm.split("\n") if len(l.split()) == 3) if t in "tT"]
at = [a for a, n in syms]
name = lambda a: syms[bisect.bisect_right(at, a) - 1][1].lstrip("_") if a >= at[0] else "?"
if profile:
    c = collections.Counter(name(int(a, 16)) for l in open(log, errors="replace") if l.startswith("[PC]") for a in l.split()[1:] if len(a) == 8 and a[:2] == "8c")
    for n, k in c.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 40):
        print(f"{100 * k / sum(c.values()):5.1f} %  {n}")
    sys.exit()
lines = [l.split()[1:] for l in open(log, errors="replace") if l.startswith("[AT]")]
for l in lines[-int(sys.argv[3]) if len(sys.argv) > 3 else 0:]:
    print(" < ".join(name(int(a, 16)) for a in l if len(a) == 8))
