"""Names for the output of a program made with PROFILE=n:  profile.py nds.elf log.txt [lines]"""
import bisect, collections, subprocess, sys
elf, log = sys.argv[1:3]
most = int(sys.argv[3]) if len(sys.argv) > 3 else 25
names = []
for l in subprocess.run(["/opt/toolchains/dc/sh-elf/bin/sh-elf-nm", "-n", elf], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) == 3 and p[1] in "tT":
        names.append((int(p[0], 16), p[2]))
at = [n[0] for n in names]
hits, all_, jit, blocks = collections.Counter(), 1, 0, []
for l in open(log, errors="replace"):
    p = l.split()
    if p[:1] != ["PROF"] or len(p) < 3:
        continue
    if p[1] == "all":
        all_, jit = int(p[2]), int(p[4])
    elif p[1] == "block":
        blocks.append("%s %.1f%s" % (p[2], 100 * int(p[3]) / all_, " " + p[4] if len(p) > 4 else ""))
    else:
        hits[names[bisect.bisect_right(at, int(p[1], 16)) - 1][1]] += int(p[2])
print("samples %d, translated programs %.1f %%" % (all_, 100 * jit / all_))
print("  " + ", ".join(blocks[:most]))
for n, c in hits.most_common(most):
    print("%5.1f %%  %s" % (100 * c / all_, n))
