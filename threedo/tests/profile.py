"""Where the time goes: profile.py PROGRAM.elf LOG [lines]. The log comes from a build with PROFILE=n, see sys/main.c"""
import re, subprocess, sys
elf, log = sys.argv[1:3]
text = open(log, errors="replace").read()
total, heap = map(int, re.search(r"PROF all (\d+) heap (\d+)", text).groups())
syms = sorted((int(a, 16), n) for a, k, n in (l.split()[:3] for l in subprocess.run(["sh-elf-nm", elf], capture_output=True, text=True).stdout.splitlines() if len(l.split()) == 3) if k in "tTwW" and not n.startswith("."))
count = {"translated programs": heap}
for a, n in re.findall(r"PROF (8c[0-9a-f]{6}) (\d+)", text):
    a = int(a, 16) + 16
    name = next((s for at, s in reversed(syms) if at <= a), "?")
    count[name] = count.get(name, 0) + int(n)
for name, n in sorted(count.items(), key=lambda x: -x[1])[:int(sys.argv[3]) if len(sys.argv) > 3 else 25]:
    print("%5.1f %%  %s" % (100 * n / total, name))
