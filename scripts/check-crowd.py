"""Validate the original or scaled SH-4 crowd runs and summarize their serial log."""
import argparse
from pathlib import Path


MODES = ("fixed", "adaptive", "staggered")


def schedule(count, mode):
    groups = (2, 3, 4) if count == 9 else (3, 5, count-8)
    periods = (2, 2, 2) if mode == "fixed" else (2, 4, 6)
    poses = tuple(n*240//p for n, p in zip(groups, periods))
    # All three periods repeat within twelve ticks.
    if mode != "staggered":
        return (*poses, count)
    ticks = [0]*12
    start = 0
    for n, p in zip(groups, periods):
        for actor in range(start, start+n):
            for tick in range(-actor % p, 12, p):
                ticks[tick] += 1
        start += n
    return (*poses, max(ticks))


def check(log):
    results = {}
    for line in log.splitlines():
        if "[crowd] mode=" not in line:
            continue
        fields = dict(item.split("=") for item in line.split("[crowd] ")[1].split())
        mode = fields.pop("mode")
        row = {k: int(v) for k, v in fields.items()}
        count = row["actors"]
        if mode not in MODES or (count, mode) in results:
            raise ValueError(f"Unexpected run {count} {mode}")
        if count not in (9, 16, 32, 64) or row["frames"] != 240:
            raise ValueError(f"Unexpected workload in {mode}")
        if tuple(row[k] for k in ("near", "mid", "far", "peak")) != schedule(count, mode):
            raise ValueError(f"Incorrect pose schedule in {count} {mode}")
        if count != 9 and not row["triangles"] <= 240*row["scene_peak"] < 3600*240:
            raise ValueError(f"Invalid scene peak in {count} {mode}")
        if not (count*240 <= row["triangles"] < 3600*240 and
                0 < row["update_us"] <= row["total_us"] and
                0 < row["update_p95_us"] <= row["update_max_us"] <= row["max_us"] and
                0 < row["p95_us"] <= row["max_us"]):
            raise ValueError(f"Invalid measurements in {mode}")
        results[count, mode] = row
    sizes = (9,) if (9, "fixed") in results else (16, 32, 64)
    if list(results) != [(n, mode) for n in sizes for mode in MODES] or "[crowd] complete" not in log:
        raise ValueError("Incomplete crowd benchmark")
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    try:
        results = check(args.log.read_text(errors="replace"))
    except (ValueError, KeyError) as error:
        parser.error(str(error))
    print("actors mode fps poses peak update_mean_us update_p95_us update_max_us frame_p95_ms scene_peak")
    for (count, mode), r in results.items():
        fps = r["frames"]*1e6/r["total_us"]
        poses = r["near"]+r["mid"]+r["far"]
        print(count, mode, f"{fps:.2f}", poses, r["peak"], f"{r['update_us']/r['frames']:.1f}",
              r["update_p95_us"], r["update_max_us"], f"{r['p95_us']/1000:.3f}", r.get("scene_peak", "-"))
