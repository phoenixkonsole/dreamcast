"""Validate the scripted fork run and print emulated frame times."""
import argparse
import re
from pathlib import Path


def summarize(log):
    path = [int(x) for x in re.findall(r"\[portal\] entered room (\d+)", log)]
    doors = re.findall(r"\[portal\] door (\d+) (open|closed)", log)
    timings = re.findall(r"\[fork\] n=(\d+) total_us=(\d+) p95_us=(\d+) max_us=(\d+)", log)
    if (path != [1, 3, 4, 3, 1, 0, 2, 3, 4, 3, 2, 0]
            or doors != [("0", "closed"), ("0", "open")]
            or log.count("[viewer] branches complete") != 1
            or "[portal] unavailable" in log or len(timings) != 1):
        raise ValueError("Missing or unexpected transitions, door events or timing record")
    frames, total, p95, worst = map(int, timings[0])
    if frames != 645 or not 0 < p95 <= worst <= total <= frames * worst:
        raise ValueError("Invalid fork timings")
    return frames * 1e6 / total, total / frames / 1000, p95 / 1000, worst / 1000


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    print("fps mean_ms p95_ms worst_ms")
    print("%.2f %.3f %.3f %.3f" % summarize(args.log.read_text(errors="replace")))
