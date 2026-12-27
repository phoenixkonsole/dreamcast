#!/usr/bin/env python3
"""Writes the files of the disc to OUT/data and, with the program, atoll.cdi and gdi/disc.gdi.

PLACE: folder of an installed PC game made with CryEngine 2, such as Crysis or its demo, or one of its .pak files. Land and sea of the
levels come along; models, tools, scripts and logic only if you choose them; with --demo the mission of the demo for the demo mode."""
import argparse
import os
import shutil
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [here, os.path.join(here, "../../tools/gdicreator")]
from atoll import art, content, cry, demo, flow, paks, shapes, sounds, world  # noqa: E402

MOST = 9                    # islands on a disc


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("out")
    a.add_argument("place", nargs="*")
    a.add_argument("--boot", help="the program, 1ST_READ.BIN")
    a.add_argument("--only", help="only this level")
    for what in ("models", "tools", "scripts"):
        a.add_argument("--" + what, default="", help=f"{what} to take along: parts of names or patterns with *, with commas between")
    a.add_argument("--logic", help="XML with a <FlowGraph> to run instead of our own")
    a.add_argument("--demo", action="store_true", help="the mission of the demo, from its own files; takes some minutes")
    o = a.parse_args()
    out, rest, boot, only = o.out, o.place, o.boot, o.only and o.only.lower()
    wanted = {k: [w for w in getattr(o, k).split(",") if w] for k in ("models", "tools", "scripts")}
    if (any(wanted.values()) or o.demo) and not rest:
        a.error("there is nothing to choose from without a PLACE")
    graph = None
    if o.logic:
        with open(o.logic, "rb") as f:
            graph = f.read()
    data = {"ART.BIN": art.make(), **sounds.make()}
    try:
        data |= content.make(paks.Files(*rest) if any(wanted.values()) else None, wanted["models"], wanted["tools"], wanted["scripts"], graph)
    except flow.FormatError as e:
        sys.exit(f"{o.logic}: {e}")
    h, cell = world.own()
    islands = [world.pack("Atoll Nord", h, cell)]
    for place in rest:
        found = cry.find(place)
        if not found and not any(wanted.values()):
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
    if rest and len(islands) == 1 and not any(wanted.values()):
        sys.exit("No level could be used.")
    if o.demo:
        try:
            if not sounds.can_speak():
                print("ffmpeg is not installed: the mission will have no voices, only what they say in writing")
            with shapes.workers() as w:
                data |= demo.Demo(paks.Files(*rest)).make(lambda f, *x: w.map(f, *x, chunksize=1 if f.__name__ == "_cut" else 4))
        except (cry.FormatError, KeyError) as e:
            sys.exit(f"The mission could not be read: {e}")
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
        note = b"Atoll Nord for Dreamcast. With parts of another game on it: do not distribute.\r\n"
        program = open(boot, "rb").read()
        shutil.rmtree(os.path.join(out, "gdi"), ignore_errors=True)
        print(image.write_cdi(os.path.join(out, "atoll.cdi"), data, program, bytes(ip), label="ATOLL"))
        print(image.write_gdi(os.path.join(out, "gdi"), data, program, bytes(ip), label="ATOLL", note=note))


main()
