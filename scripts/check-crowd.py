"""Validate the three SH-4 crowd runs and summarize their serial log."""
import argparse
from pathlib import Path


def check(log):
    expected = {"fixed": (240, 360, 480, 9), "adaptive": (240, 180, 160, 9),
                "staggered": (240, 180, 160, 3)}
    results = {}
    for line in log.splitlines():
        if "[crowd] mode=" not in line:
            continue
        fields = dict(item.split("=") for item in line.split("[crowd] ")[1].split())
        mode = fields.pop("mode")
        if mode not in expected or mode in results:
            raise ValueError(f"Unexpected run {mode}")
        row = {k: int(v) for k, v in fields.items()}
        if (row["actors"], row["frames"]) != (9, 240):
            raise ValueError(f"Unexpected workload in {mode}")
        if tuple(row[k] for k in ("near", "mid", "far", "peak")) != expected[mode]:
            raise ValueError(f"Incorrect pose schedule in {mode}")
        if not (9*240 <= row["triangles"] < 3600*240 and
                0 < row["update_us"] <= row["total_us"] and
                0 < row["update_p95_us"] <= row["update_max_us"] <= row["max_us"] and
                0 < row["p95_us"] <= row["max_us"]):
            raise ValueError(f"Invalid measurements in {mode}")
        results[mode] = row
    if list(results) != list(expected) or "[crowd] complete" not in log:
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
    print("mode fps poses peak update_mean_us update_p95_us update_max_us frame_p95_ms")
    for mode, r in results.items():
        fps = r["frames"]*1e6/r["total_us"]
        poses = r["near"]+r["mid"]+r["far"]
        print(mode, f"{fps:.2f}", poses, r["peak"], f"{r['update_us']/r['frames']:.1f}",
              r["update_p95_us"], r["update_max_us"], f"{r['p95_us']/1000:.3f}")
