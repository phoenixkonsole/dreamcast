#!/usr/bin/env python3
"""Sum up the samples of a PROFILE=1 build by function.

    dc/tools/profile.py build/prof/doom3.elf flycast.log [FROM [TO]]

FROM and TO are texts in the log that limit the range, for example
"map: loading render world" and "10 game frames run". Needs sh-elf-nm.
"""
import bisect
import collections
import subprocess
import sys


def main():
    elf, log = sys.argv[1:3]
    start = sys.argv[3] if len(sys.argv) > 3 else None
    stop = sys.argv[4] if len(sys.argv) > 4 else None
    syms = []
    for line in subprocess.run(["sh-elf-nm", "-nC", elf], capture_output=True, text=True, check=True).stdout.splitlines():
        addr, kind, name = line.split(" ", 2)
        if kind in "tTwW":
            syms.append((int(addr, 16), name))
    addrs = [a for a, _ in syms]

    def name(pc):
        i = bisect.bisect_right(addrs, pc) - 1
        return syms[i][1] if i >= 0 else "?"

    own, pairs, waits, total = collections.Counter(), collections.Counter(), collections.Counter(), 0
    active = start is None
    for line in open(log, errors="replace"):
        if start and start in line:
            active = True
        if stop and active and stop in line:
            break
        if active and line.startswith("[WAIT]"):
            waits[" < ".join(name(int(a, 16)).split("(")[0] for a in line.split()[1:24])] += 1
        if active and line.startswith("[PC]"):
            for sample in line.split()[1:]:
                pc, _, pr = sample.partition("/")
                if not pr:
                    continue
                f, g = name(int(pc, 16)), name(int(pr, 16))
                own[f] += 1
                pairs[f, g] += 1
                total += 1
    print(f"{total} samples, about {total / 100:.0f} s")
    for f, n in own.most_common(30):
        callers = ", ".join(f"{g} {c * 100 // n}%" for (x, g), c in pairs.most_common() if x == f and g != f)[:150]
        print(f"{100 * n / total:5.1f}% {f[:70]:70} < {callers}")
    for stack, n in waits.most_common(12):
        print(f"waited about {n / 4:.1f} s: {stack}")


if __name__ == "__main__":
    main()
