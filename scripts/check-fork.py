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


def check_cache(log, mixed=False, lod=False):
    """The mixed test replaces panel 4 with a non-mipmapped 512px panel."""
    sizes = dict.fromkeys(range(5), 23904)
    if lod:
        if "[material] mapping=1" not in log:
            raise ValueError("Missing material table")
        sizes.update(dict.fromkeys(range(16, 21), 7520))
    if mixed:
        sizes[4] = 67584
    pending, hits = set(), set()
    resident, seen = set(), set()
    loads = evictions = peak = 0
    for line in log.splitlines():
        if "[viewer] branches complete" in line:
            break
        request = re.search(r"\[stream\] prefetch room=(\d+)", line)
        if request:
            pending.add(int(request[1]))
        entered = re.search(r"\[portal\] entered room (\d+)", line)
        if entered:
            room = int(entered[1])
            if room in pending and room in resident:
                hits.add(room)
            pending.discard(room)
        if "[cache]" not in line:
            continue
        event = re.search(r"\[cache\] (ready|evict) room=(\d+) used=(\d+)(?: limit=(\d+))?", line)
        if not event:
            raise ValueError(f"Unexpected cache event {line}")
        action, room, used, limit = event.groups()
        room, used = int(room), int(used)
        if action == "ready":
            if room not in sizes or room in resident or limit != "98304":
                raise ValueError(f"Invalid load {line}")
            loads += 1
            resident.add(room)
            seen.add(room)
        else:
            if room not in resident:
                raise ValueError(f"Invalid eviction {line}")
            resident.remove(room)
            pending.discard(room)
            evictions += 1
        if used != sum(sizes[i] for i in resident) or used > 98304:
            raise ValueError(f"Invalid VRAM accounting {line}")
        peak = max(peak, used)
    if lod:
        if not set(range(5)) <= seen or not seen.intersection(range(16, 21)):
            raise ValueError("Expected five near materials and at least one distant material")
    elif seen != set(range(5)) or loads <= 5 or peak != 95616:
        raise ValueError("Expected five rooms, a full cache and a reload")
    if mixed and not hits:
        raise ValueError("No requested panel was resident before entry")
    return loads, evictions, peak


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--motion", action="store_true", help="verify the stair and jump route")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--mixed", action="store_true", help="check 512px room 4 and prefetch before entry")
    mode.add_argument("--cache", action="store_true", help="verify the five-panel 256px cache test")
    parser.add_argument("--lod", action="store_true", help="check the 128px distant panels")
    args = parser.parse_args()
    log = args.log.read_text(errors="replace")
    print("fps mean_ms p95_ms worst_ms")
    print("%.2f %.3f %.3f %.3f" % summarize(log))
    if args.motion:
        print("stairs jump landing")
        print("%.2f %.2f %.2f" % check_motion(log))
    if args.cache or args.mixed or args.lod:
        print("loads evictions peak_bytes")
        print(*check_cache(log, args.mixed, args.lod))
