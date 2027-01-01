"""Names for the output of a program made with PROFILE=n:  profile.py psp.elf log.txt [lines] [file for the hottest blocks of the program]"""
import bisect, collections, subprocess, sys
elf, log = sys.argv[1:3]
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
        if any(len(w) != 8 or set(w) - set("0123456789abcdef") for w in p[4:]):
            continue                                     # another thread has printed into this line
        blocks.append((p[2], int(p[3][:-1]), bytes.fromhex("".join(w[6:8] + w[4:6] + w[2:4] + w[:2] for w in p[4:]))))
    elif p[1].startswith("8c"):
        hits[names[bisect.bisect_right(at, int(p[1], 16)) - 1][1]] += int(p[2])
print("samples %d, translated programs %.1f %%" % (all_, 100 * jit / all_))
for n, c in hits.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 20):
    print("%5.1f %%  %s" % (100 * c / all_, n))
for pc, c, words in blocks:
    print("%5.1f %%  block %s" % (100 * c / all_, pc))
