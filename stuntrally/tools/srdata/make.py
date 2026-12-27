#!/usr/bin/env python3
"""usage: make.py OUTDIR SOURCE TRACKS
What is on the disc, from the sources of Stunt Rally 2.7 (stuntrally) and its tracks (tracks). Both: GPL v3 and free licences.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import os
import re
import shutil
import struct
import sys
import xml.etree.ElementTree as ET
from multiprocessing import Pool

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, ".."), os.path.join(HERE, "../../../racekit/tools")]
from rk import disc  # noqa: E402
from srdata import cars, files, track  # noqa: E402

TRACKS = [
    ("For7-Blur", "Forest Blur", "Very fast forest road.", "Sehr schnelle Waldstraße."),
    ("Jng1-Curly", "Curly Jungle", "Simple, small, curly road in lush jungle.", "Einfache, kleine, kurvige Straße im dichten Dschungel."),
    ("Isl10-Treasure", "Treasure Island", "A track around and inside a pretty island.", "Rund um eine hübsche Insel und mittendurch."),
    ("Des11-PersianCity", "Persian City", "Short, nice, winding road around a Persian city.", "Kurze, schöne, gewundene Straße um eine persische Stadt."),
    ("Isl5-Shore", "Shore", "A track on an island's shore under a strange overcast sky.", "Am Ufer einer Insel unter einem seltsam gefärbten Himmel."),
    ("Atm3-Orange", "Orange Autumn", "Orange autumn forest in rain.", "Orangefarbener Herbstwald im Regen."),
    ("Grc2-Coast", "Greek Coast", "Bumpy, narrow track along a coast.", "Holprige, schmale Strecke an einer Küste."),
    ("Fin1-Lakes", "Finnish Lakes", "A track in Finland, with lakes.", "Eine Strecke in Finnland, mit Seen."),
    ("Sav5-LoopBasic", "First Loops", "Loops in the savannah, to learn them.", "Loopings in der Savanne, zum Üben."),
    ("Sav7-HighMadness", "High Madness", "Hilly savannah stunt track of fairytale beauty.", "Hügelige Stuntstrecke in einer märchenhaften Savanne."),
    ("Wnt11-Glacier", "Glacier", "Easy route through a stunning icy landscape with two caves.", "Leichter Weg durch eine eisige Landschaft mit zwei Höhlen."),
    ("Mrs1-Mars", "Mars", "Racing on the red planet.", "Rennen auf dem roten Planeten."),
    ("Vlc9-Craters", "Craters", "A very bumpy track near hot, burning craters.", "Sehr holprig, dicht an heißen, brennenden Kratern."),
    ("Cry1-CrystalMoon", "Crystal Moon", "Short track on the Crystal Moon with a jump.", "Kurze Strecke auf dem Kristallmond mit einem Sprung."),
    ("Mar1-Infinity", "Infinity", "Fast, winding and swaying: all of it is a pipe.", "Schnell, gewunden, schwingend: alles eine einzige Röhre."),
    ("Grc6-Halfpipes", "Halfpipes", "Glass pipes and views of a paradise.", "Glasröhren mit Blick auf ein Paradies."),
    ("Sur2-GreenStar", "Green Star", "Surreal track in space in the shape of a star.", "Unwirkliche Strecke im Weltraum in Form eines Sterns."),
    ("Spr1-Rise", "Spring Rise", "Short curvy track full of flowers in the middle of spring.", "Kurze, kurvige Strecke voller Blumen mitten im Frühling."),
]
CARS = [
    ("ES", "ES", "Rally car with four driven wheels.", "Rallyewagen mit Allradantrieb."), ("HI", "HI", "Compact, quick out of corners.", "Kompakt und flink aus den Kurven."),
    ("S8", "S8", "Rally coupe.", "Rallye-Coupé."), ("SX", "SX", "Strong and light.", "Stark und leicht."), ("XZ", "XZ", "Sports car with a lot of power.", "Sportwagen mit viel Kraft."),
    ("LK4", "LK4", "Heavy, calm, high off the ground.", "Schwer, ruhig, viel Bodenfreiheit."), ("U6", "U6", "Six wheels for any ground.", "Sechs Räder für jeden Boden."), ("UV", "UV", "Electric off-roader.", "Elektrischer Geländewagen."),
    ("BV", "BV", "Bike with wide wheels.", "Motorrad mit breiten Reifen."), ("MO", "MO", "Monster truck.", "Monstertruck."), ("U8", "U8", "Eight wheels, five tons.", "Acht Räder, fünf Tonnen."),
    ("V1", "V1", "Hovers above the ground.", "Schwebt über dem Boden."), ("O", "O", "A bouncing ball.", "Eine springende Kugel."),
]
CUPS = [("Beginners", "Einsteiger", "For7-Blur Jng1-Curly Isl10-Treasure"), ("Coast and City", "Küste und Stadt", "Isl5-Shore Des11-PersianCity Grc2-Coast"), ("Nature", "Natur", "Atm3-Orange Fin1-Lakes Spr1-Rise Wnt11-Glacier"),
        ("Stunts", "Stunts", "Sav5-LoopBasic Sav7-HighMadness Grc6-Halfpipes Mar1-Infinity"), ("Other Worlds", "Andere Welten", "Mrs1-Mars Vlc9-Craters Cry1-CrystalMoon Sur2-GreenStar")]
FLUID = (("density", 0), ("angDamp", 0), ("linDamp", 0), ("linDamp2", 0), ("heightDamp", 0), ("fDamage", 0), ("whMaxAngVel", 0), ("bumpFqX", 0), ("bumpFqY", 0), ("whForceLong", 0), ("whForceUp", 0), ("whSteerMul", 0), ("bumpAngle", 0), ("whSpinDamp", 0), ("bumpAmp", 0))
CHANGED = ("Isl5-Shore",)           # the road was moved after the ghosts were recorded: they go through the ground
_data = None


def _write(path, data):
    with open(path, "wb") as f:
        f.write(data)


def ghost(path):
    """RKs have time, place, turn five times a second; the time starts with the lap"""
    d = open(path, "rb").read()
    step = struct.unpack_from("<i", d, 4)[0]
    a = np.array([struct.unpack_from("<8f", d, o) for o in range(32, len(d) - step + 1, step)], np.float64)
    a[:, 0] -= a[0, 0]
    a = a[np.abs(a[:, 1:4]).sum(1) > .01]                # a few have pictures without a place
    t = np.append(np.arange(0, a[-1, 0], .2), a[-1, 0])
    k = np.clip(np.searchsorted(a[:, 0], t), 0, len(a) - 1)
    out = np.stack([np.interp(t, a[:, 0], a[:, i]) if i < 4 else a[k, i] for i in range(8)], 1)
    return out.astype("<f4").tobytes(), float(a[-1, 0])


def one_track(job):
    global _data
    n, key, out, source, tracks = job
    _data = _data or files.Data(source, tracks)
    s, (a, b, info) = track.make(_data, key)
    _write(f"{out}/T{n:02d}.TRK", a)
    _write(f"{out}/T{n:02d}.TEX", b)
    _write(f"{out}/T{n:02d}.PIC", disc.picture(Image.open(os.path.join(tracks, key, "preview/view.jpg")).convert("RGB")))
    par = [0.0, 0.0]
    for i, tail in enumerate(("", "_r")):
        g = os.path.join(source, "data/ghosts", key + tail + ".gho")
        if os.path.exists(g) and key not in CHANGED:
            data, par[i] = ghost(g)
            _write(f"{out}/T{n:02d}.GH{i}", data)
        elif key in CHANGED and i == 0:                  # one of our own instead: a clean lap of the test driver on the road as it is now
            data = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "shore.gh0"), "rb").read()
            par[i] = struct.unpack_from("<f", data, len(data) - 32)[0]
            _write(f"{out}/T{n:02d}.GH{i}", data)
    return n, s.road._sum[-1], par, f"{key}: {info['bytes'] // 1024} + {info['texbytes'] // 1024} KB, missing {sorted(s.missing)}"


def one_car(job):
    n, key, name, out, source = job
    _write(f"{out}/C{n:02d}.CAR", cars.convert(source, key, name))
    shutil.copyfile(os.path.join(source, "data/carsim/normal/cars", key + ".car"), f"{out}/C{n:02d}.PHY")
    kind = re.search(r"^sound\s*=\s*(\w+)", open(f"{out}/C{n:02d}.PHY", encoding="latin-1").read(), re.M)
    kind = kind[1] if kind else "engine"
    name = {"engine": "engine3", "electric": "electric3", "thruster": "thruster"}[kind]
    _write(f"{out}/C{n:02d}.SND", disc.sounds({0: disc.wav(os.path.join(source, "data/sounds/engines", name + ".wav"), loop=True, gain=.8)}))
    return n, cars.stats(source, key), f"car {key}"


def credits(source, tracks) -> str:
    out = ["STUNT RALLY for the Dreamcast", "", "Stunt Rally 2.7: (c) 2010-2022 Crystal Hammer (CryHam) and others, GPL v3 or later, https://stuntrally.tuxfamily.org/",
           "Driving physics from VDrift: (c) Joe Venzon and others, GPL v3 or later. Tracks: CryHam and others, GPL v3.", "Dreamcast version: (c) 2026 Pascal Papara, GPL v3. Models, pictures and sounds were converted and made smaller.", ""]

    def add(title, path):
        if os.path.exists(path):
            out.extend(["", "=" * 70, title, "=" * 70, open(path, encoding="utf-8", errors="replace").read().strip()])
    for key, *_ in CARS:
        add("Car " + key, os.path.join(source, "data/cars", key, "about.txt"))
    for base, _, names in sorted(os.walk(os.path.join(source, "data"))):
        part = os.path.relpath(base, os.path.join(source, "data"))
        if part.split("/")[0] in ("terrain", "road", "skies", "trees", "trees2", "trees-old", "rocks", "objects", "objects2", "objects0", "objectsC", "sounds", "fonts"):
            for n in sorted(names):
                if n.endswith(".txt"):
                    add(f"{part}/{n}", os.path.join(base, n))
    return "\r\n".join("\n".join(out).splitlines()) + "\r\n"


def main(out, source, tracks, only=None):
    os.makedirs(out, exist_ok=True)
    jobs = [(n, t[0], out, source, tracks) for n, t in enumerate(TRACKS) if not only or t[0] in only]
    entries, car_entries = [None] * len(TRACKS), [None] * len(CARS)
    with Pool() as pool:
        a, b = pool.imap_unordered(one_track, jobs), pool.imap_unordered(one_car, [(n, c[0], c[1], out, source) for n, c in enumerate(CARS)])
        for n, length, par, line in a:
            _, name, en, de = TRACKS[n]
            entries[n] = disc.track_entry(name, en, de, length, par, 1)
            print(line, flush=True)
        for n, st, line in b:
            _, name, en, de = CARS[n]
            car_entries[n] = disc.car_entry(name, en, de, *st)
            print(line, flush=True)
    if only:
        return
    keys = [t[0] for t in TRACKS]
    snd = os.path.join(source, "data/sounds")
    some = {disc.SKID: ("surface/tire_squeal_10", True), disc.ROLL: ("surface/gravel_10", True), disc.WIND: ("vehicle/wind", True), disc.WATER: ("fluids/water_cont", True), disc.HIT: ("crash/06", False), disc.CHECK: ("hud/check", False), disc.WRONG: ("hud/check_wrong", False),
            disc.LAP: ("hud/lap", False), disc.BEST: ("hud/lap_best", False), disc.BOOST: ("vehicle/boost", True), disc.BACK: ("hud/stage", False), disc.THING: ("hit/terrain3", False)}
    all_ = {**disc.own_sounds(), **{k: disc.wav(os.path.join(snd, n + ".wav"), loop=l) for k, (n, l) in some.items()}}
    _write(f"{out}/SOUNDS.BIN", disc.sounds(all_))
    _write(f"{out}/FONT.BIN", disc.font(os.path.join(source, "data/fonts/LiberationSans-BoldItalic.ttf"), 29))
    songs = (("DUST", 11, 126, [45, 45, 41, 43, 45, 45, 48, 43], {45}, [69, 72, 74, 76, 79, 81]), ("PIPES", 23, 138, [40, 43, 38, 45, 40, 43, 47, 45], {40, 45, 47}, [64, 67, 69, 71, 74, 76]))
    for i, (_, *p) in enumerate(songs):
        _write(f"{out}/SONG{i}.BIN", disc.song(*p))
    _write(f"{out}/CATALOG.BIN", disc.catalog(entries, car_entries, [disc.cup_entry(e, d, [keys.index(k) for k in t.split()]) for e, d, t in CUPS], [s[0] for s in songs]))
    fl = b""
    for e in ET.parse(os.path.join(source, "data/materials2/fluids.xml")).getroot().iter("fluid"):
        fl += struct.pack("<15f2i", *(float(e.get(k, d)) for k, d in FLUID), int(e.get("bWhForce", 0)), int(e.get("idParticles", 0)))
    _write(f"{out}/FLUIDS.BIN", fl)
    sim = os.path.join(source, "data/carsim/normal")
    for name, path in (("GRAVEL.TIR", "tires/gravel.tire"), ("ASPHALT.TIR", "tires/asphalt.tire"), ("SURFACES.CFG", "surfaces.cfg"), ("FIRST.SUS", "susp/first.susp")):
        shutil.copyfile(os.path.join(sim, path), f"{out}/{name}")
    shutil.copyfile(os.path.join(source, "License.txt"), f"{out}/LICENSE.TXT")
    open(f"{out}/CREDITS.TXT", "w", encoding="utf-8", newline="").write(credits(source, tracks))


if __name__ == "__main__":
    main(*sys.argv[1:4], sys.argv[4:] or None)
