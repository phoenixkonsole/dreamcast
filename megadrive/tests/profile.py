# profile.py LOG ELF [lines]: names for the PROF lines of a build with PROFILE=n
import bisect, collections, re, subprocess, sys
t = open(sys.argv[1], errors='replace').read(); n = int(sys.argv[3]) if len(sys.argv) > 3 else 22
s = sorted((int(a, 16), b) for a, b in re.findall(r'^([0-9a-f]+) [tTwW] (\S+)', subprocess.check_output(['sh-elf-nm', sys.argv[2]], text=True), re.M)); k = [a for a, _ in s]
m = re.search(r'PROF all (\d+) jit (\d+) sub (\d+)(?: sh (\d+))?', t); a = int(m[1]); c = collections.Counter({'* main 68000': int(m[2]), '* sub 68000': int(m[3]), '* SH-2': int(m[4] or 0)})
for p, h in re.findall(r'PROF ([0-9a-f]{8}) (\d+)', t): c[s[bisect.bisect(k, int(p, 16) + 15) - 1][1]] += int(h)
print(a, ', '.join('%s %.1f' % (x, 100. * v / a) for x, v in c.most_common(n)))
