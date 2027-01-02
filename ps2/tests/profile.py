"""profile.py ELF LOG...: what PROFILE printed, by function. Needs sh-elf-nm. (c) 2027 Pascal Papara. GPL v3 or later."""
import bisect, collections, re, subprocess, sys
names = []
for line in subprocess.run(["sh-elf-nm", "-n", sys.argv[1]], capture_output=True, text=True).stdout.splitlines():
    p = line.split()
    if len(p) == 3 and p[1] in "tTwW": names.append((int(p[0], 16), p[2].lstrip("_")))
at = [a for a, _ in names]
for log in sys.argv[2:]:
    by, guest, copies, ops, all_ = collections.Counter(), collections.Counter(), collections.Counter(), collections.Counter(), 0
    for line in open(log, errors="replace"):
        if m := re.search(r"PROF (\d+) samples, translated (\d+), other (\d+)", line):
            all_ = int(m[1]); by["(translated program)"] = int(m[2]); by["(elsewhere)"] = int(m[3])
        elif m := re.search(r"PROG ([0-9a-f]{8}) (\d+)", line):
            a = int(m[1], 16)
            if a >> 28 == 0xC: copies[names[bisect.bisect_right(at, a & ~(1 << 30)) - 1][1]] += int(m[2])
            else: guest[m[1]] += int(m[2])
        elif m := re.search(r"PROF op (\d+) (\d+)", line): ops[int(m[1])] = int(m[2])
        elif m := re.search(r"PROF ([0-9a-f]{8}) (\d+)", line): by[names[bisect.bisect_right(at, int(m[1], 16) + 32) - 1][1]] += int(m[2])
    print("==", log.split("/")[-1], all_, "samples")
    for name, n in by.most_common(22): print("%6.1f %% %s" % (100 * n / max(all_, 1), name))
    for name, n in guest.most_common(10): print("        %6.1f %% block %s%s of the program" % (100 * n / max(all_, 1), name[:-1] + "%x" % (int(name[-1], 16) & 14), " (wide)" if int(name[-1], 16) & 1 else ""))
    for name, n in copies.most_common(6): print("        %6.1f %% memcpy for %s" % (100 * n / max(all_, 1), name))
    if ops: print("        in C, thousands: " + ", ".join("%s%d %d" % (("", "special ", "mmi ")[k >> 6], k & 63, n // 1000) for k, n in ops.most_common(12)))
