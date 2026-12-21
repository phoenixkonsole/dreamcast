"""Validate the serial log and aggregate Dreamcast frame timings."""
import argparse
import re
from collections import defaultdict
from pathlib import Path


def summarize(log):
    if log.count("[bench] complete") != 1 or re.search(
            r"MISMATCH|ASSERTION FAILURE|Sys_Error:|Out of memory|bad_alloc|Flycast has stopped", log):
        raise ValueError("Incomplete benchmark, changed vertices or engine failure")
    checks = re.findall(r"\[bench\] vertices (hall|bay) ([\da-f]{8}) OK", log)
    rows = defaultdict(list)
    for name in ("hall", "bay"):
        hashes = [h for scene, h in checks if name == scene]
        if len(hashes) != 4 or len(set(hashes)) != 1 or hashes[0] == "811c9dc5":
            raise ValueError(f"{name}: missing, empty or inconsistent vertex output")
    pattern = (r"\[bench\] (menu|hall|bay) (base|fast) n=(\d+) total_us=(\d+) "
               r"p95_us=(\d+) max_us=(\d+) draw_us=(\d+)")
    for scene, mode, *fields in re.findall(pattern, log):
        n, total, p95, worst, draw = map(int, fields)
        if n != 90 or not 0 < draw <= total or not 0 < p95 <= worst:
            raise ValueError(f"{scene}: invalid timing")
        rows[scene, mode].append((total, p95, worst, draw))
    result = []
    for scene in ("menu", "hall", "bay"):
        for mode in (("fast",) if scene == "menu" else ("base", "fast")):
            group = rows[scene, mode]
            if len(group) != (1 if scene == "menu" else 2):
                raise ValueError(f"{scene}/{mode}: unexpected sample count")
            total, p95, worst, draw = zip(*group)
            n = 90 * len(group)
            result.append((scene, mode, n, 1e6*n/sum(total), sum(total)/n/1000,
                           max(p95)/1000, max(worst)/1000, sum(draw)/n/1000))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    print("scene mode frames fps mean_ms max_p95_ms worst_ms draw_ms")
    for row in summarize(args.log.read_text(errors="replace")):
        print("%s %s %d %.2f %.3f %.3f %.3f %.3f" % row)
