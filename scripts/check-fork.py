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


def check_motion(log):
    samples = re.findall(r"\[motion\] stairs_centiunits=(-?\d+) jump_centiunits=(-?\d+) "
                         r"final_centiunits=(-?\d+)", log)
    if len(samples) != 1:
        raise ValueError("Expected one motion record from the stair route")
    stairs, jump, final = map(int, samples[0])
    if abs(stairs-2400) > 10 or not 2900 <= jump <= 3100 or abs(final) > 10:
        raise ValueError("Incorrect stair height, jump apex or landing")
    return stairs/100, jump/100, final/100


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--motion", action="store_true", help="verify the stair and jump route")
    args = parser.parse_args()
    log = args.log.read_text(errors="replace")
    print("fps mean_ms p95_ms worst_ms")
    print("%.2f %.3f %.3f %.3f" % summarize(log))
    if args.motion:
        print("stairs jump landing")
        print("%.2f %.2f %.2f" % check_motion(log))
