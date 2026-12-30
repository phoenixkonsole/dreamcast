"""Names for the output of a program made with PROFILE=n:  profile.py nintendont.elf log.txt [lines]"""
import bisect, collections, subprocess, sys
elf, log = sys.argv[1:3]
names = []
for l in subprocess.run(["/opt/toolchains/dc/sh-elf/bin/sh-elf-nm", "-n", elf], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) == 3 and p[1] in "tT":
        names.append((int(p[0], 16), p[2]))
at = [n[0] for n in names]
hits, all_, jit, blocks, rsp, rblocks = collections.Counter(), 1, 0, [], 0, []
for l in open(log, errors="replace"):
    p = l.split()
    if p[:1] != ["PROF"] or len(p) < 3:
        continue
    if p[1] == "all":
        all_, jit = int(p[2]), int(p[4])
    elif p[1] == "rsp":
        rsp = int(p[2])
    elif p[1] == "rspblock":
        rblocks.append((int(p[3]), p[2], p[4]))
    elif p[1] == "block":
        blocks.append((p[2], int(p[3]), int(p[5][:-1]), bytes.fromhex("".join(p[6:]))))
    elif p[1] != "end":
        hits[names[bisect.bisect_right(at, int(p[1], 16)) - 1][1]] += int(p[2])
print("samples %d, translated programs %.1f %%, of the signal processor %.1f %%" % (all_, 100 * jit / all_, 100 * rsp / all_))
for c, pc, op in sorted(rblocks, reverse=True)[:16]:
    print("%5.1f %%  signal processor, %s (%s)" % (100 * c / all_, pc, op))
for n, c in hits.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 25):
    print("%5.1f %%  %s" % (100 * c / all_, n))
for pc, c, n, words in blocks if len(sys.argv) > 4 else ():     # with a fourth argument: the hottest blocks of the N64's program
    print("%5.1f %%  %s, %d instructions" % (100 * c / all_, pc, n))
    with open(sys.argv[4], "wb") as f:
        f.write(words)
    text = subprocess.run(["/opt/libdragon/bin/mips64-elf-objdump", "-D", "-b", "binary", "-m", "mips:4300", "-EB", "--adjust-vma=0xffffffff" + pc, sys.argv[4]], capture_output=True, text=True).stdout
    print("".join("        " + " ".join(l.split("\t")[2:]) + "\n" for l in text.splitlines()[7:]), end="")
