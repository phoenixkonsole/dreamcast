"""The output of a program made with PROFILE=1, with names: profile.py LOG xbox.elf [which, -1 is the last]"""
import bisect, collections, re, subprocess, sys
text = open(sys.argv[1], errors="replace").read()
part = re.findall(r"PROFILE (\d+)\s(.*?)PROFILE end", text, re.S)
n, body = part[int(sys.argv[3]) if len(sys.argv) > 3 else -1]
names = sorted((int(l.split()[0], 16), l.split()[-1]) for l in subprocess.run(["sh-elf-nm", sys.argv[2]], capture_output=True, text=True).stdout.splitlines() if l.split()[1] in "tT" and not l.split()[-1].startswith((".L", "L_")))
at = [a for a, _ in names]
own, blocks = collections.Counter(), collections.Counter()
for kind, a, c in re.findall(r"(P[OT]) ([0-9a-f]+) (\d+)", body):
    if kind == "PO":
        own[names[max(0, bisect.bisect_right(at, int(a, 16) + 31) - 1)][1]] += int(c)
    else:
        blocks[a] += int(c)
n = max(int(n), 1)
print(f"{n} samples, {100 * sum(blocks.values()) / n:.0f} % in code of the recompiler")
for k, c in own.most_common(28):
    print(f"  {100 * c / n:5.1f} %  {k}")
print("  blocks:", ", ".join(f"{k} {100 * c / n:.1f}" for k, c in blocks.most_common(24)))
ops = sorted(((int(c), a) for a, c in re.findall(r"PI ([0-9a-f]+) (\d+)", body)), reverse=True)
print("  by the interpreter (1xx: 0f xx):", ", ".join(f"{a} {c}" for c, a in ops[:30]))
