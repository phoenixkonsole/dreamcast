"""Whole races where the test driver gets to the finish by itself; and, wherever there is a ghost, every part of its way at its speed.

  drive_all.py FOLDER_OF_THE_TESTS FOLDER_OF_THE_DATA"""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

tests, data = sys.argv[1:]
BOTH = (0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 12, 13, 15)       # to the finish forwards and backwards
FORTH = (14, 17)                                         # only forwards
GHOSTS = (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15, 16, 17)
jobs = [("game_test", t, w) for t in BOTH for w in (0, 1)] + [("game_test", t, 0) for t in FORTH] + [("relay_test", t, w) for t in GHOSTS for w in (0, 1) if (t, w) != (4, 1)]


def run(job):
    name, track, way = job
    p = subprocess.run([os.path.join(tests, name), data, str(track), "1" if name == "game_test" else "0", str(way)], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    return p.returncode, p.stdout.rstrip()


with ThreadPoolExecutor(os.cpu_count()) as pool:
    bad = 0
    for code, text in pool.map(run, jobs):
        print(text, "" if code == 0 else "  <-- FAILED")
        bad += code != 0
print(f"{len(jobs) - bad} of {len(jobs)} drives fine")
sys.exit(bad > 0)
