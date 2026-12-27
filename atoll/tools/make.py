#!/usr/bin/env python3
"""usage: make.py OUTDIR [1ST_READ.BIN] [FOLDER or level.pak ...] [--only NAME]
Writes the files of the disc to OUTDIR/data and, with the program, atoll.cdi and gdi/disc.gdi.
FOLDER: an installed PC game with levels of CryEngine 2, such as Crysis or its demo. Only land and sea are taken from it."""
import os
import shutil
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [here, os.path.join(here, "../../tools/gdicreator")]
from atoll import art, cry, sounds, world  # noqa: E402

MOST = 9                    # islands on a disc


def main(argv):
    only = None
    if "--only" in argv:
        i = argv.index("--only")
        only = argv[i + 1].lower()
        del argv[i:i + 2]
    if not argv:
        sys.exit(__doc__)
    out, rest = argv[0], argv[1:]
    boot = rest.pop(0) if rest and rest[0].upper().endswith("1ST_READ.BIN") else None
    data = {"ART.BIN": art.make(), **sounds.make()}
    h, cell = world.own()
    islands = [world.pack("Atoll Nord", h, cell)]
    for place in rest:
        found = cry.find(place)
        if not found:
            sys.exit(f"{place}: no level.pak found")
        for name, path in found:
            if only and name.lower() != only:
                continue
            if len(islands) == MOST:
                print(f"{name}: left out, a disc holds {MOST} islands; choose one with --only")
                continue
            try:
                land, unit, sea = cry.read_level(path)
                h, cell = world.fit(land, unit)
                islands.append(world.pack(name, h[::-1] - sea, cell))     # their north is up, ours is at the first line
                print(f"{name}: {(len(h) - 1) * cell / 1000:g} km a side, a height every {cell:g} m")
            except (cry.FormatError, world.NoLand) as e:
                print(f"{name}: left out, {e}")
    if rest and len(islands) == 1:
        sys.exit("No level could be used.")
    data |= {f"ISLAND{i}.BIN": b for i, b in enumerate(islands)}
    folder = os.path.join(out, "data")
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    for name, b in data.items():
        with open(os.path.join(folder, name), "wb") as f:
            f.write(b)
    if boot:
        from creator import image
        ip = bytearray(open(os.path.join(here, "../../tools/gdicreator/resources/IP.BIN"), "rb").read())
        ip[0x80:0x100] = b"ATOLL NORD".ljust(128)
        note = b"Atoll Nord for Dreamcast. With the land of another game on it: do not distribute.\r\n"
        program = open(boot, "rb").read()
        shutil.rmtree(os.path.join(out, "gdi"), ignore_errors=True)
        print(image.write_cdi(os.path.join(out, "atoll.cdi"), data, program, bytes(ip), label="ATOLL"))
        print(image.write_gdi(os.path.join(out, "gdi"), data, program, bytes(ip), label="ATOLL", note=note))


main(sys.argv[1:])
