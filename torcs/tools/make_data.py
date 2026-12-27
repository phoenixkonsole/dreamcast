#!/usr/bin/env python3
"""usage: make_data.py TORCS-1.3.7 OUTPUT [--only NAME,NAME]
Turns the free tracks and cars of TORCS into the files of the disc. TORCS-1.3.7: the unpacked source archive of torcs.sourceforge.net.
What is not under the Free Art License (corkscrew, kc-*, pw-*, p406, buggy, 155-DTM) stays out. (c) 2026 Pascal Papara, GPL v3."""
import hashlib
import os
import re
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

from tdata import cars, world  # noqa: E402

TRACKS = {
    "road": ("g-track-1", "g-track-2", "g-track-3", "e-track-1", "e-track-2", "e-track-3", "e-track-4", "e-track-6", "alpine-1", "alpine-2",
             "aalborg", "brondehach", "eroad", "forza", "ole-road-1", "ruudskogen", "spring", "street-1", "wheel-1", "wheel-2"),
    "oval": ("a-speedway", "b-speedway", "c-speedway", "d-speedway", "e-speedway", "e-track-5", "f-speedway", "g-speedway", "michigan"),
    "dirt": ("dirt-1", "dirt-2", "dirt-3", "dirt-4", "dirt-5", "dirt-6", "mixed-1", "mixed-2"),
}
CARS = ("car1-trb1", "car2-trb1", "car3-trb1", "car4-trb1", "car5-trb1", "car6-trb1", "car7-trb1", "car8-trb1", "car1-trb3",
        "car1-stock1", "car1-stock2", "car1-ow1", "acura-nsx-sz", "baja-bug")
ROBOTS = ("bt", "olethros", "berniw", "inferno")


def text(path):
    with open(path, encoding="latin-1") as f:
        return f.read()


def track_folder(root, name):
    for sub in ("", "road/", "oval/", "dirt/"):
        d = f"{root}/data/tracks/{sub}{name}"
        if os.path.isfile(f"{d}/{name}.xml"):
            return d
    raise SystemExit(f"no track {name}")


def first(x, key, default=""):
    m = re.search(r'name="%s"\s+(?:unit="[^"]*"\s+)?(?:in="[^"]*"\s+)?val="([^"]*)"' % key, x)
    return m[1] if m else default


def do_track(root, out, name, number):
    d = track_folder(root, name)
    x = text(f"{d}/{name}.xml")
    f = world.Finder([d, f"{root}/data/data/textures", f"{root}/data/data/objects"])
    data = world.pack(f"{d}/{first(x, '3d description')}", f, x, f.get(first(x, "background image", "background.png")), name)
    with open(f"{out}/TR{number:02d}.BIN", "wb") as o:
        o.write(data)


def do_car(root, out, name, number):
    d = f"{root}/data/cars/models/{name}"
    f = world.Finder([d, f"{root}/data/data/textures"])
    skins, robots = [f.get(name + ".rgb")], []
    for r in ROBOTS:
        rx = text(f"{root}/src/drivers/{r}/{r}.xml")
        for m in re.finditer(r'<section name="(\d+)">(.*?)</section>', rx, re.S):
            p = f"{root}/src/drivers/{r}/{m[1]}/{name}.rgb"
            if first(m[2], "car name") == name and os.path.isfile(p) and len(skins) < 8:
                skins.append(np.asarray(Image.open(p).convert("RGBA")))
                robots.append(f"{r}/{m[1]}")
    data = cars.pack(f"{d}/{name}.acc", f, skins, f.get("tex-wheel.rgb"), name)
    with open(f"{out}/CAR{number:02d}.BIN", "wb") as o:
        o.write(data)
    return name, robots


def main():
    root, out = sys.argv[1:3]
    only = sys.argv[sys.argv.index("--only") + 1].split(",") if "--only" in sys.argv else None
    os.makedirs(out, exist_ok=True)
    with ProcessPoolExecutor() as pool:
        jobs = [pool.submit(do_track, root, out, n, i) for i, n in enumerate(n for c in TRACKS.values() for n in c) if not only or n in only]
        jobs += [pool.submit(do_car, root, out, n, i) for i, n in enumerate(CARS) if not only or n in only]
        for j in jobs:
            try:
                r = j.result()
                if r:
                    print(*r)
            except Exception as e:  # noqa: BLE001
                import traceback
                traceback.print_exception(e)


if __name__ == "__main__":
    main()
