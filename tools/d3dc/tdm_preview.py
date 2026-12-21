"""Inspect a local mission PK4 and export one or two static .proc areas."""
import argparse
from pathlib import Path
import re
from zipfile import ZipFile, BadZipFile

from area import encode_model
from d3dc.proc import parse_proc, area_stats


def maps(package):
    result = {}
    for info in package.infolist():
        name = info.filename.replace("\\", "/")
        if not re.fullmatch(r"maps/(?:[^/]+/)*[^/]+\.proc", name, re.I):
            continue
        key = name[5:-5].casefold()
        if key in result:
            raise ValueError(f"Ambiguous map name {key}")
        result[key] = info
    if not result:
        raise ValueError("No compiled maps/*.proc in this PK4")
    return result


def read_world(package, entries, name):
    key = name.casefold()
    if key not in entries:
        raise ValueError(f"Unknown map {name}")
    entry = entries[key]
    if entry.file_size > 64 * 1024 * 1024:
        raise ValueError("Compiled map exceeds the 64 MiB preview import limit")
    return parse_proc(package.read(entry))


def export(world, selections, folder):
    if not 1 <= len(selections) <= 2:
        raise ValueError("Select one or two areas")
    models = {m.name: m for m in world.areas()}
    blobs = []
    for number, x, y, z in selections:
        model = models.get(f"_area{int(number)}")
        blobs.append(encode_model(model, tuple(map(float, (x, y, z)))))
    # Never leave a stale second area from a previous mission.
    folder.mkdir(parents=True, exist_ok=False)
    for name, blob in zip(("area.bin", "area2.bin"), blobs):
        (folder / name).write_bytes(blob)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pk4", type=Path)
    parser.add_argument("--map", help="name from the map listing")
    parser.add_argument("--area", nargs=4, action="append", metavar=("ID", "X", "Y", "Z"))
    parser.add_argument("--out", type=Path, help="new directory for the viewer files")
    args = parser.parse_args()
    if bool(args.out) != bool(args.area) or (args.area and not args.map):
        parser.error("Export requires --map, --area and --out together")
    try:
        with ZipFile(args.pk4) as package:
            entries = maps(package)
            if not args.map:
                print(*sorted(entries), sep="\n")
                return
            world = read_world(package, entries, args.map)
        if args.area:
            export(world, args.area, args.out)
            return
        for row in area_stats(world):
            n = row["tris"]
            status = "fits" if 1 <= n <= 2400 else "outside budget"
            print(f"area {row['area']}  {n} triangles  {8 + 40*n} bytes  {status}")
    except (OSError, ValueError, BadZipFile, SyntaxError, IndexError, OverflowError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
