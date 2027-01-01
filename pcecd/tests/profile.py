"""Where the program is: profile.py ELF LOG. The log is from a version built with PROFILE=n, see sys/main.c.
Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later."""
import collections, re, subprocess, sys
log = open(sys.argv[2], errors="replace").read()
total = int(re.search(r"PROF all (\d+)", log)[1])
at = [(int(a, 16), int(n)) for a, n in re.findall(r"PROF ([0-9a-f]{8}) (\d+)", log)]
out = subprocess.run(["sh-elf-addr2line", "-f", "-e", sys.argv[1]], input="\n".join("%x" % a for a, _ in at), text=True, capture_output=True).stdout.split("\n")
functions, lines = collections.Counter(), collections.Counter()
for i, (a, n) in enumerate(at):
    functions[out[i * 2]] += n
    lines[out[i * 2] + " " + out[i * 2 + 1].rsplit("/", 1)[-1]] += n
for c, k in (functions, 16), (lines, int(sys.argv[3]) if len(sys.argv) > 3 else 25):
    print("\n".join("%5.1f %% %s" % (100 * n / total, f) for f, n in c.most_common(k)), "\n")
