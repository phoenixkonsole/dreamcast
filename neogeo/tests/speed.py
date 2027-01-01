"""python3 speed.py LOG...: what the lines of a program made with STATS=1 say about the speed of a game.
(c) 2026 Pascal Papara. GPL v2 or later."""
import re, sys
for name in sys.argv[1:]:
    text = open(name, encoding="latin-1").read()
    rows = [[int(x) for x in m] for m in re.findall(r"NEO \d+: (\d+) (\d+) (\d+) (\d+) (\d+) (\d+) (\d+) held (\d+)\r?\n", text)][2:]     # ms, computing, longest picture, left out, missing, bands, late, stops to load
    if not rows:
        print("%-28s no speed in the log: %s" % (name.split("/")[-1], text[-200:].replace("\n", " ")))
        continue
    n = len(rows)
    print("%-28s %3d s, speed %5.1f %%, pictures shown %5.1f %%, computing time %3d %% of it, at most %3d %%, longest picture %2d ms, tiles too late %d, gaps in the sound %d, stops to load %d" % (
        name.split("/")[-1].removesuffix(".log"), n, 100 * n * 1003 / sum(r[0] for r in rows), 100 - 100 * sum(r[3] for r in rows) / 60 / n, sum(r[1] for r in rows) / n / 10,
        max(r[1] for r in rows) / 10, max(r[2] for r in rows), sum(r[4] for r in rows), sum(r[6] for r in rows), rows[-1][7]))
