#!/usr/bin/env python3
"""usage: make_data.py OUTPUT SPEED-DREAMS-FOLDER [MORE FOLDERS] [--only NAME,NAME] [--base]
Turns the tracks and cars of Speed Dreams 2.3.0 into the files of the disc. The folders: the unpacked source archives (base, hq, more-hq).
The files are those of the TORCS port and its tools make them (torcs/tools/tdata); here is only what is different in Speed Dreams.
(c) 2026 Pascal Papara, GPL v3."""
import os
import re
import sys
from concurrent.futures import ProcessPoolExecutor
from types import SimpleNamespace

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")
sys.path.insert(0, os.environ.get("TORCS_TOOLS") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../torcs/tools"))
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

from tdata import ac3d, cars, texts, world  # noqa: E402

CARS = ("sc-boxer-96", "sc-cavallo-360", "sc-deckard-conejo", "sc-fmc-gt4", "sc-kanagawa-z35gts", "sc-kongei-kk8s", "sc-lynx-220", "sc-murasama-nsx", "sc-spirit-300")
ROBOT = "usr_sc"
PAINTS = 6
NOT_A_PAINT = re.compile(r"-(int|preview|rpm|speed|n|shadow)$")


def text(path):
    with open(path, encoding="latin-1") as f:
        return f.read()


def first(x, key, default=""):
    m = re.search(r'name="%s"\s+(?:unit="[^"]*"\s+)?(?:in="[^"]*"\s+)?val="([^"]*)"' % re.escape(key), x)
    return m[1] if m else default


def data_dirs(roots):
    """an archive is unpacked with or without its own top folder"""
    out = []
    for r in roots:
        inside = [r] + sorted(os.path.join(r, n) for n in os.listdir(r))
        out += [os.path.join(d, "data") for d in inside if os.path.isdir(os.path.join(d, "data", "tracks")) or os.path.isdir(os.path.join(d, "data", "cars"))]
    if not out:
        raise SystemExit("this is not Speed Dreams: no folder data/tracks")
    return list(dict.fromkeys(out))


def find_tracks(dirs):
    """(category, name, folder), sorted; espie first because it is in the smallest archive"""
    out = {}
    for d in dirs:
        base = os.path.join(d, "tracks")
        for cat in sorted(os.listdir(base)) if os.path.isdir(base) else ():
            for n in sorted(os.listdir(f"{base}/{cat}")) if os.path.isdir(f"{base}/{cat}") else ():
                f = f"{base}/{cat}/{n}"
                if os.path.isfile(f"{f}/{n}.xml") and any(x.endswith(".acc") for x in os.listdir(f)):
                    out.setdefault((cat, n), f)
    return [(c, n, f) for (c, n), f in out.items()]


def do_track(dirs, out, name, folder, number):
    x = text(f"{folder}/{name}.xml")
    f = world.Finder([folder] + [p for d in dirs for p in (f"{d}/data/textures", f"{d}/data/objects") if os.path.isdir(p)])
    data = world.pack(f"{folder}/{first(x, '3d description', name + '.acc')}", f, x, f.get(first(x, "background image", "background.png")), name)
    with open(f"{out}/TR{number:02d}.BIN", "wb") as o:
        o.write(data)


def body(model, name):
    """the car itself; driver, seats and dashboard have pictures of their own"""
    parts = [p for p in ac3d.load(model) if len(p.pos)]
    return [p for p in parts if p.texture.lower().startswith(name) and not NOT_A_PAINT.search(p.texture.lower().rsplit(".", 1)[0])] or parts


def paints_of(d, name):
    """the pictures a car can have: its own, the variants, those of the drivers; and which driver has which"""
    folder, drivers = f"{d}/cars/models/{name}", f"{d}/drivers/{ROBOT}"
    files, who = [f"{folder}/{name}.png"], {}
    listed = text(f"{drivers}/{ROBOT}.xml")
    for m in re.finditer(r'<section name="(\d+)">(.*?)</section>', listed, re.S):
        if first(m[2], "car name") != name:
            continue
        p = f"{drivers}/{m[1]}/{name}.png"
        if os.path.isfile(p) and len(files) < PAINTS:
            files.append(p)
            who[int(m[1])] = len(files) - 1
        else:
            who[int(m[1])] = 0
    for n in sorted(os.listdir(folder)):
        if n.startswith(name + "-") and n.endswith(".png") and not NOT_A_PAINT.search(n[:-4]) and len(files) < PAINTS:
            files.append(f"{folder}/{n}")
    return files, who


def do_car(d, out, name, number):
    folder = f"{d}/cars/models/{name}"
    f = world.Finder([folder, f"{d}/data/textures"])
    skins = [np.asarray(Image.open(p).convert("RGBA")) for p in paints_of(d, name)[0]]
    wheel = f.get("wheel3d.png")
    wheel = wheel[:, :wheel.shape[0]]           # the rim at four speeds; the tread beside it is left out
    cars.ac3d = SimpleNamespace(load=lambda p: body(p, name))
    data = cars.pack(f"{folder}/{name}.acc", f, skins, wheel, name)
    with open(f"{out}/CAR{number:02d}.BIN", "wb") as o:
        o.write(data)


def collect(dirs, tracks):
    """every text the race reads, by the name it is asked for"""
    out, d = {}, dirs[0]

    def add(name, path):
        out[name] = texts.small(text(path)).encode("latin-1")
    for n in os.listdir(f"{d}/data/tracks"):
        if n.endswith(".xml"):
            add(f"data/tracks/{n}", f"{d}/data/tracks/{n}")
    for cat, n, folder in tracks:
        add(f"tracks/{cat}/{n}/{n}.xml", f"{folder}/{n}.xml")
    for c in CARS:
        add(f"cars/models/{c}/{c}.xml", f"{d}/cars/models/{c}/{c}.xml")
        k = re.search(r'name="category"[^>]*val="([^"]*)"', out[f"cars/models/{c}/{c}.xml"].decode("latin-1"))[1]
        add(f"cars/categories/{k}.xml", f"{d}/cars/categories/{k}.xml")
    base, names = f"{d}/drivers/{ROBOT}", {n for _, n, _ in tracks} | {"default"}
    for folder, _, files in os.walk(base):
        for n in files:
            stem, ext = os.path.splitext(n)
            rel = os.path.relpath(os.path.join(folder, n), base).replace(os.sep, "/")
            if ext == ".xml" and (folder == base or stem == "skill" or stem in names) or ext == ".dat" and any(stem.startswith(t + "_") for t in names):
                if ext == ".xml":
                    add(f"drivers/{ROBOT}/{rel}", os.path.join(folder, n))
                else:
                    with open(os.path.join(folder, n), "rb") as f:
                        out[f"drivers/{ROBOT}/{rel}"] = f.read()
    return out


def main():
    a = sys.argv[1:]
    only = None
    if "--only" in a:
        i = a.index("--only")
        only = a[i + 1].split(",")
        del a[i:i + 2]
    basis = "--base" in a
    a = [x for x in a if x != "--base"]
    out, dirs = a[0], data_dirs(a[1:])
    os.makedirs(out, exist_ok=True)
    tracks = find_tracks(dirs)
    with open(f"{out}/TEXTS.BIN", "wb") as f:
        f.write(texts.pack(collect(dirs, tracks)))
    bad = 0
    with ProcessPoolExecutor() as pool:
        jobs = [] if basis else [pool.submit(do_track, dirs, out, n, f, i) for i, (_, n, f) in enumerate(tracks) if not only or n in only]
        jobs += [] if basis else [pool.submit(do_car, dirs[0], out, n, i) for i, n in enumerate(CARS) if not only or n in only]
        for j in jobs:
            try:
                j.result()
            except Exception as e:  # noqa: BLE001
                import traceback
                traceback.print_exception(e)
                bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(main())
