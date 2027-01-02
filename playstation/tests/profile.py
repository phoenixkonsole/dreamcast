"""profile.py ELF LOG: names for what PROFILE=n has printed, the most expensive functions first"""
import bisect, os, re, subprocess, sys
elf, log = sys.argv[1:3]
sym = []
for l in subprocess.run([os.environ.get("KOS_CC_BASE", "") + "/bin/sh-elf-nm", "-C", elf], capture_output=True, text=True).stdout.splitlines():
    a = l.split(None, 2)
    if len(a) == 3 and a[1] in "tTwW":
        sym.append((int(a[0], 16), a[2]))
sym.sort()
keys, sums, total = [s[0] for s in sym], {}, 1
for l in open(log, errors="replace"):
    if m := re.search(r"PROF all (\d+) jit (\d+) heap (\d+)", l):
        total = int(m[1])
        print(f"compiled code {int(m[2]) * 100 / total:.1f} %, elsewhere {int(m[3]) * 100 / total:.1f} %, {total} samples")
    elif m := re.match(r"PROF ([0-9a-f]{8}) (\d+)", l):
        # a sample can lie in the 16 bytes before a function
        n = sym[max(bisect.bisect(keys, int(m[1], 16) + 8) - 1, 0)][1]
        sums[n] = sums.get(n, 0) + int(m[2])
for n, k in sorted(sums.items(), key=lambda s: -s[1])[:int(sys.argv[3]) if len(sys.argv) > 3 else 40]:
    print(f"{k * 100 / total:5.1f} % {n}")
