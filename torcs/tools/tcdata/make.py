"""python3 tools/tcdata/make.py OUT TORCS [NAME...]: TORCS as files for the console.

TORCS is the folder of torcs-1.3.7 with data and src. NAME: only these tracks and cars.
OUT gets COMMON.BIN (list of all, texts, sounds, pictures of the menu), TRACKnn.BIN and CARnn.BIN.

(c) 2026 Pascal Papara, GPL v3
"""
from __future__ import annotations

import os
import sys
from concurrent.futures import ProcessPoolExecutor, as_completed
from pathlib import Path

if __package__ in (None, ""):
    here = Path(__file__).resolve().parent
    sys.path[:0] = [str(here.parent), str(here.parents[2] / "redline/tools")]
    __package__ = "tcdata"
    import tcdata  # noqa: F401

from . import arc, car, tex, world  # noqa: E402

SOUNDS = {"skid": "skid_tyres.wav", "road": "road-ride.wav", "grass": "out_of_road.wav", "gravel": "out_of_road-3.wav", "scrape": "skid_metal.wav",
          "axle": "axle.wav", "turbo": "turbo1.wav", "backfire": "backfire.wav", "crash1": "crash1.wav", "crash2": "crash2.wav", "crash3": "crash3.wav",
          "crash4": "crash4.wav", "crash5": "crash5.wav", "crash6": "crash6.wav", "bottom": "bottom_crash.wav", "gear": "gear_change1.wav"}
LOOPS = {"skid", "road", "grass", "gravel", "scrape", "axle", "turbo"}
SPLASH = ("splash-main.png", "splash-qrtrk.png", "splash-qrdrv.png", "splash-result.png")
MOST = 99


class Cancelled(Exception):
    pass


def _one(what, root, name, cache):
    os.environ["OMP_NUM_THREADS"] = "1"
    if cache:
        tex.CACHE = Path(cache)
    source = world.Source(root)
    return world.build(source, name) if what == "track" else car.build(source, name)


def common(source: world.Source, tracks: list, cars: list) -> bytes:
    """everything that stays in memory. tracks, cars: (file on the disc, name, info)"""
    entries = {}
    lines = [f"T|{file}|{i['file']}|{i['title']}|{i['category']}|{i['length']:.0f}|{name}" for file, name, i in tracks]
    lines += [f"C|{file}|{name}|{i['title']}|{i['category']}|{i['drive']}|{i['mass']}" for file, name, i in cars]
    entries["catalog"] = ("\n".join(x.encode("ascii", "replace").decode() for x in lines) + "\n").encode() + b"\0"
    entries["drivers/human/car.xml"] = source.xml(source.root / "src/drivers/human/car.xml")
    for b in range(car.BOTS):
        entries[f"drivers/bt/{b}/default.xml"] = source.xml(source.root / f"src/drivers/bt/{b}/default.xml")
    used = {i["category"] for _, _, i in cars}
    for f in sorted((source.root / "data/cars/categories").glob("*/*.xml")):
        if f.stem in used:
            entries[f"categories/{f.name}"] = source.xml(f)
    for k, f in SOUNDS.items():
        p = source.root / "data/data/sound" / f
        if p.is_file():
            entries[f"sound/{k}"] = car.sound(p, 40000 if k in LOOPS else 30000, 24000)
    pictures = []
    for f in SPLASH:
        px = source.picture(f)
        pictures.append(tex.encode(px[..., :] if px is not None else world.np.zeros((8, 8, 4), world.np.uint8) + 40, 512, False, False))
    for _, name, _ in tracks:
        p = world.preview(source, name)
        pictures.append(p or tex.encode(world.np.zeros((8, 8, 4), world.np.uint8), 128, False, True))
    entries["pictures"] = tex.book(pictures)
    return arc.pack(entries)


def make(root, out, only=(), cache=None, progress=lambda part, text: None, cancelled=lambda: False, workers=None) -> dict:
    """converts all and returns what is on the disc; progress gets 0..1 and what is done"""
    root, out = Path(root), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    if cache:
        Path(cache).mkdir(parents=True, exist_ok=True)
        tex.CACHE = Path(cache)
    source = world.Source(root)
    unknown = set(only) - set(source.tracks) - set(source.cars)
    if unknown:
        raise ValueError("TORCS has no " + ", ".join(sorted(unknown)))
    order = {"road": 0, "oval": 1, "dirt": 2}
    tracks = [t for t in source.tracks if not only or t in only]
    cars = [c for c in source.cars if not only or c in only]
    if not tracks or not cars:
        raise ValueError("at least one track and one car are needed")
    if len(tracks) > MOST or len(cars) > MOST:
        raise ValueError("too many tracks or cars")
    jobs, done = [("track", t) for t in tracks] + [("car", c) for c in cars], {}
    os.environ["OMP_NUM_THREADS"] = "1"                 # as many processes as there are processors are enough
    with ProcessPoolExecutor(workers or min(os.cpu_count() or 1, 8)) as pool:
        waiting = {pool.submit(_one, what, str(root), name, str(cache) if cache else None): (what, name) for what, name in jobs}
        try:
            for f in as_completed(waiting):
                if cancelled():
                    raise Cancelled()
                what, name = waiting[f]
                data, info = f.result()
                part = out / f"{what}-{name}.part"
                part.write_bytes(data)
                done[what, name] = info
                progress(len(done) / (len(jobs) + 1), name)
        except BaseException:
            pool.shutdown(wait=False, cancel_futures=True)
            raise
    tracks.sort(key=lambda t: (order.get(done["track", t]["category"], 3), done["track", t]["title"].lower()))
    free = ("car1-", "car2-", "car3-", "car4-", "car5-", "car6-", "car7-", "car8-")
    cars.sort(key=lambda c: (not c.startswith(free), done["car", c]["category"].lower(), c))
    lists = []
    for what, names in (("track", tracks), ("car", cars)):
        some = []
        for i, name in enumerate(names):
            file = f"{what.upper()}{i:02d}.BIN"
            (out / f"{what}-{name}.part").replace(out / file)
            some.append((file, name, done[what, name]))
        lists.append(some)
    (out / "COMMON.BIN").write_bytes(common(source, *lists))
    progress(1.0, "")
    return {"tracks": lists[0], "cars": lists[1]}


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    result = make(sys.argv[2], sys.argv[1], sys.argv[3:], os.environ.get("TC_CACHE"), lambda p, t: print(f"{p * 100:3.0f} % {t}", flush=True))
    for kind in result.values():
        for file, name, info in kind:
            print(file, name, {k: v for k, v in info.items() if k != "file"})
    return 0


if __name__ == "__main__":
    sys.exit(main())
