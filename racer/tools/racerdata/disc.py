"""Everything that goes on the disc, from the data folder of Racer 0.5.

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.
"""
from __future__ import annotations

import os

from . import convert

SOUNDS = {"starter.wav": "START.WAV", "shift.wav": "SHIFT.WAV", "shift_miss.wav": "MISS.WAV"}
PLAIN = (".ini", ".crv")


def find(folder: str) -> str | None:
    """the folder with racer.ini and data/, at most two levels down"""
    todo = [folder]
    for _ in range(3):
        for d in todo:
            if os.path.isfile(os.path.join(d, "racer.ini")) and os.path.isdir(os.path.join(d, "data", "tracks")):
                return d
        todo = [e.path for d in todo if os.path.isdir(d) for e in os.scandir(d) if e.is_dir()]
    return None


def tracks(folder: str) -> list[str]:
    base = os.path.join(folder, "data", "tracks")
    return sorted((n for n in os.listdir(base) if os.path.isfile(os.path.join(base, n, "geometry.ini"))), key=str.lower)


def cars(folder: str) -> list[str]:
    base = os.path.join(folder, "data", "cars")
    return sorted((n for n in os.listdir(base) if n.lower() != "default" and os.path.isfile(os.path.join(base, n, "car.ini"))),
                  key=str.lower)


def build(folder: str, target: str, say=print, progress=lambda part: None) -> list[str]:
    """writes the files into target and returns their names"""
    names, t, c = [], tracks(folder), cars(folder)
    data = os.path.join(folder, "data")
    total = len(t) + len(c) + 1

    def put(name, content):
        where = os.path.join(target, *name.split("/"))
        os.makedirs(os.path.dirname(where), exist_ok=True)
        with open(where, "wb") as f:
            f.write(content)
        names.append(name)

    def read(*parts):
        with open(os.path.join(*parts), "rb") as f:
            return f.read()

    index, pictures = [], {}
    for kind, some, make in (("T", t, lambda p: convert.track(p)), ("C", c, lambda p: convert.car(p, os.path.join(data, "images")))):
        for n in some:
            short = f"{kind}{sum(i.startswith(kind) for i in index):02d}"
            path = os.path.join(data, "tracks" if kind == "T" else "cars", n)
            try:
                pack, tex, info = make(path)
            except (ValueError, OSError, KeyError, IndexError) as e:
                say(f"{n}: {e}")
                continue
            place = short if kind == "T" else f"data/cars/{short}"
            put(f"{place}/DATA.PAK", pack)
            put(f"{place}/DATA.TEX", tex)
            if kind == "T":
                pic = convert.Folder(path).read("preview.tga")
                if pic:
                    pictures[short] = pic
            else:
                files = convert.Folder(path)
                for name in list(files.names) + list(files.packed):
                    if name.endswith(PLAIN) and name != "views.ini":
                        put(f"{place}/{name}", files.read(name))
                for name in ("engine.wav", "skid.wav"):
                    wav = files.read(convert.Folder(path).ini("car.ini").text(
                        "engine.sample" if name == "engine.wav" else "car.skid.sample", name))
                    if wav:
                        put(f"{place}/{name}", convert.sound(wav))
            index.append(f"{short} {int(info.get('race', 0))} {info['name']}")
            say(f"{n}: {info['name']}")
            progress((len(index)) / total)
    if not any(i[0] == "T" for i in index) or not any(i[0] == "C" for i in index):
        raise ValueError("there is no track or no car in this folder")
    for name in ("racer.ini", "debug.ini"):
        put(name, read(folder, name) if os.path.isfile(os.path.join(folder, name)) else b"")
    # cars are based on this one
    base = os.path.join(data, "cars", "default", "car.ini")
    if os.path.isfile(base):
        put("data/cars/default/car.ini", read(base))
    for name, new in SOUNDS.items():
        if os.path.isfile(os.path.join(data, "audio", name)):
            put(new, convert.sound(read(data, "audio", name)))
    pack, tex = convert.common(data, pictures)
    put("COMMON.PAK", pack)
    put("COMMON.TEX", tex)
    put("INDEX.TXT", "".join(i + "\n" for i in index).encode("latin-1", "replace"))
    progress(1)
    return names
