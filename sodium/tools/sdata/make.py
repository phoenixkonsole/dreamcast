#!/usr/bin/env python3
"""usage: make.py OUTDIR [folder, ZIP, installer or part .001 of it ...]
Writes everything Sodium Nights reads from its disc. What a game or demo brings is only taken from files the user has.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import os
import re
import struct
import sys

import numpy as np

if __name__ == "__main__":
    sys.path[0:0] = [os.path.dirname(os.path.dirname(os.path.abspath(__file__)))]
    __package__ = "sdata"
from . import bundle, cars, fx, pack, sound, town  # noqa: E402
from .city import City  # noqa: E402
from .source import Source  # noqa: E402

TITLES = {1001: "Harbour Ring", 1201: "Dead Straight"}        # our names for the races
SONG = "Night Shift"
CIVIL = ("taxi", "4dr_sedan", "suv", "panelvan", "hatchback", "minivan", "coupe", "bus")
COMMON = ("cars/textures.bin", "global/globalb.bun", "global/globala.bun", "global/ingameb.bun", "global/globalb.lzc")


def shown_name(name):
    return name if any(c.isdigit() for c in name) else name.title()


def town_entry(name, file, b) -> bytes:
    n, at, closed = struct.unpack_from("<I", b, 8)[0], struct.unpack_from("<I", b, 52)[0], struct.unpack_from("<I", b, 40)[0]
    p = [struct.unpack_from("<3f", b, at + 56 * k)[::2] for k in range(n)]
    long_ = sum(((p[i][0] - p[(i + 1) % n][0]) ** 2 + (p[i][1] - p[(i + 1) % n][1]) ** 2) ** .5 for i in range(n if closed else n - 1))
    q = [p[i * n // 96] for i in range(96)]
    lo, hi = [min(x[k] for x in q) for k in (0, 1)], [max(x[k] for x in q) for k in (0, 1)]
    size = max(max(hi[k] - lo[k] for k in (0, 1)) / 2, 1)
    m = b"".join(struct.pack("<2b", *(int((x[k] - (lo[k] + hi[k]) / 2) / size * 120) for k in (0, 1))) for x in q)
    return struct.pack("<32s16sfI", name.encode("latin1")[:31], file.encode(), long_, closed) + m


def car_entry(name, file, b) -> bytes:
    """which parts there are; the numbers of the car"""
    w = struct.unpack_from("<16I", b, 0)
    nmesh, nskin, num, meshes = w[2], w[7], w[8], w[10]
    have = {}
    for i in range(nmesh):
        part, kit = b[meshes + 16 * i], b[meshes + 16 * i + 1]
        have.setdefault(part, set()).add(kit)
    lists, counts = b"", []
    kits = have.get(2, set()) | {k for k in have.get(0, ()) if k >= 16} | {0}
    for s in (kits, have.get(5, set()) | {0}, have.get(6, set()) | {0}, have.get(7, set()) | {0}):
        s = sorted(s)[:32]
        lists += bytes(s).ljust(32, b"\0")
        counts.append(len(s))
    return struct.pack("<32s16s", name.encode("latin1")[:31], file.encode()) + lists + bytes(counts + [min(nskin, 255), 0, 0, 0]) + b[num:num + 292]


def _car(job):
    """for one process: a car, a car of the traffic or the rims"""
    kind, args = job
    return {"car": cars.pack_car, "civil": cars.pack_traffic, "rims": cars.pack_wheels}[kind](*args)


def lamps(c, t) -> list:
    """(x, y, z, r, colour) of what shines on the road: the street lamps (r 0) and the signs of light with their own colour"""
    out = [(x, y, z, 0, 0xFFFFE0B0) for x, y, z, _ in c.flares if np.hypot(t.pos[:, 0] - x, t.pos[:, 2] - z).min() < 60]
    colours, where = {}, {}
    for i, x in enumerate(t.things):
        s = x.shapes[0]
        near = np.hypot(t.pos[:, 0] - t.centre[i][0], t.pos[:, 2] - t.centre[i][2])
        k = int(near.argmin())
        if s is None or near[k] > 38 or not 1 < t.centre[i][1] - t.pos[k, 1] < 26:
            continue
        for j, key in enumerate(s.pics):
            p = c.pictures.get(int(key))
            q = s.tris[s.tex == j]
            if not p or p.mix != 2 or not len(q):
                continue
            if key not in colours:
                a = p.rgba().reshape(-1, 4).astype(float)
                w = a[:, :3].max(1) * a[:, 3] + 1e-6
                m = (a[:, :3] * w[:, None]).sum(0) / w.sum()
                colours[key] = m / max(m.max(), 1) * 255 if (a[:, :3].max(1) > 90).mean() > .03 else None
            if colours[key] is None:
                continue
            v = s.v[np.unique(q)] @ x.turn + x.at
            lo, hi = v.min(0), v.max(0)
            mid, size = (lo + hi) / 2, float((hi - lo).max())
            r, g, b = (int(z) for z in colours[key])
            at = tuple(np.round(mid / 3).astype(int))
            if .4 < size < 22 and at not in where:
                where[at] = 1
                out.append((float(mid[0]), float(mid[2]), float(mid[1]), min(max(size * .3, .5), 2.6), 0xFF000000 | r << 16 | g << 8 | b))
    return out


VOICES = "VOICE_E.BIN", "VOICE_D.BIN"          # made by tools/voice.py


def take(source, say=print, step=lambda part: None) -> dict | None:
    """everything of a game or demo; None if there is nothing we know"""
    out = {"towns": [], "cars": [], "civil": [], "files": {}, "songs": [], "rims": 0}
    common_b = source.one(r"global/globalb\.bun") or (lambda b: b and bundle.unpack(b))(source.one(r"global/globalb\.lzc"))
    if not common_b:
        return None
    numbers, common = cars.numbers(common_b), {}
    for f in COMMON:
        if b := source.one(f.replace(".", r"\.")):
            for p in bundle.pictures(b if b[:4] != b"JDLZ" else bundle.unpack(b)):
                common.setdefault(p.key, p)
    jobs = []
    for name in numbers:
        low = re.escape(name.lower())
        parts = [source.one(rf"cars/{low}/{f}\.bin") for f in ("geometry", "textures", "vinyls")]
        if name.lower() in CIVIL:
            if parts[0]:
                jobs.append(("civil", (name, parts[0], common, numbers[name])))
        elif all(parts) and sum(1 for _ in bundle.pictures(parts[2])) > 20 and len(out["cars"]) + sum(j[0] == "car" for j in jobs) < 8:
            jobs.append(("car", (name, shown_name(name), *parts, common, numbers[name])))
    rims = source.one(r"cars/wheels/geometry\.bin"), source.one(r"cars/wheels/textures\.bin")
    if all(rims):
        jobs.append(("rims", rims))
    say(f"{sum(j[0] == 'car' for j in jobs)} cars, {sum(j[0] == 'civil' for j in jobs)} cars of the traffic")
    step(.1)
    for (kind, args), b in zip(jobs, town.spread(_car, jobs, sound._nothing, None)):
        if kind == "rims":
            out["files"]["WHEELS.BIN"], out["rims"] = b[0], b[1]
            continue
        many = out["cars" if kind == "car" else "civil"]
        file = ("CAR%02d.BIN" if kind == "car" else "CIV%02d.BIN") % len(many)
        out["files"][file] = b
        many.append(car_entry(args[1] if kind == "car" else shown_name(args[0]), file, b))
    for i in range(len(out["cars"])):
        for level in range(4):
            if b := sound.engine(source, i % 4, level):
                out["files"][f"ENG{i:02d}{level}.BIN"] = b
    if b := sound.effects(source):
        out["files"]["SOUNDS.BIN"] = b
    out["files"] |= sound.turbos(source) | sound.around(source, len(source.names(r"tracks/trackb\d+\.lzc")))
    out["files"]["FX.BIN"] = fx.make(source)
    for title, b in sound.songs(source):
        out["songs"].append((title, b))
    races = source.names(r"tracks/trackb\d+\.lzc")
    for i, path in enumerate(races):
        step(.35 + .65 * i / len(races))
        n = int(re.search(r"(\d+)\.lzc$", path)[1])
        near = source.names(rf"tracks/streaml\d+r[a-z]_{n}\.bun")
        stream = source.one(re.escape(near[0].rsplit("/", 1)[-1][:-9]) + r"\.bun") if near else None
        if not stream:
            continue
        name = TITLES.get(n, f"Race {n}")
        say(f"city: {name}")
        more = [source.read(near[0]), source.one(rf"tracks/tex{n}track\.bin"), common_b]
        c = City(stream, source.read(path), [b for b in more if b])
        lost = {int(p) for x in c.things for y in x.shapes[:1] if y is not None for p in y.pics} - set(c.pictures)
        for other in source.names(r"tracks/streaml\d+r[a-z]\.bun") if lost else ():       # pictures that only another part of the city holds
            for p in bundle.pictures(source.read(other)):
                if p.key in lost:
                    c.pictures.setdefault(p.key, p)
        t = town.lap_of(c, n, say=say)
        sky = next((x for x in c.solids.values() if x.name == "SKYDOME"), None)
        b = pack.pack_town(t, name, lamps(c, t), sky)
        file = f"TRACK{len(out['towns']):02d}.BIN"
        out["files"][file] = b
        out["towns"].append(town_entry(name, file, b))
    return out if out["cars"] and out["towns"] else None


def catalog(p, song) -> tuple:
    songs, files = b"", {}
    for i, (title, b) in enumerate([song] + p["songs"]):
        songs += struct.pack("<32s16s", title.encode("latin1")[:31], b"SONG%02d.BIN" % i)
        files["SONG%02d.BIN" % i] = b
    return b"SNK1" + struct.pack("<7I", len(p["towns"]), len(p["cars"]), len(p["civil"]), max(p["rims"], 1), len(p["songs"]) + 1, 0, 0) + b"".join(p["towns"] + p["cars"] + p["civil"]) + songs, files


def has_data(place) -> bool:
    """is there a city we can read? Damaged archives count as none"""
    try:
        return bool(Source([place]).names(r"tracks/trackb\d+\.lzc"))
    except (OSError, ValueError, RuntimeError, NotImplementedError):
        return False


def _voice(name):
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../voice", name), "rb") as f:
        return f.read()


def make(places, say=print, step=lambda part: None, ready=None) -> dict:
    """ready: UI.BIN and SONG00.BIN when they were made before; they need a font of this computer and time"""
    p = take(Source(places), say, step) if places else None
    if p is None:
        if places:
            raise bundle.FormatError("no city and no car found in these files")
        from . import own
        p = own.take(say, step)
    p["files"].setdefault("FX.BIN", fx.make())
    c, songs = catalog(p, (SONG, ready["SONG00.BIN"]) if ready else sound.own_song())
    step(1)
    return {"CATALOG.BIN": c, "UI.BIN": ready["UI.BIN"] if ready else sound.own.ui(), **{n: ready[n] if ready else _voice(n) for n in VOICES}, **p["files"], **songs}


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    os.makedirs(sys.argv[1], exist_ok=True)
    for n, b in make(sys.argv[2:]).items():
        with open(os.path.join(sys.argv[1], n), "wb") as f:
            f.write(b)
        print(n, len(b))


if __name__ == "__main__":
    main()
