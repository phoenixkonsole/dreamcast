"""Everything that goes on the disc, from the data folder of Racer 0.5.

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.
"""
from __future__ import annotations

import os
import wave

from . import convert, ini

SOUNDS = {"starter.wav": "START.WAV", "shift.wav": "SHIFT.WAV", "shift_miss.wav": "MISS.WAV"}
PLAIN = (".ini", ".crv")
OTHER = ("wind", "turbo", "whine", "gear", "skid", "horn", "bov", "shift")       # sounds of a car that are not the engine


def find(folder: str) -> str | None:
    """the folder with racer.ini and data/, at most two levels down"""
    todo = [folder]
    for _ in range(3):
        for d in todo:
            if os.path.isfile(os.path.join(d, "racer.ini")) and os.path.isdir(os.path.join(d, "data", "tracks")):
                return d
        todo = [e.path for d in todo if os.path.isdir(d) for e in os.scandir(d) if e.is_dir()]
    return None


def _has(folder: str, name: str) -> bool:
    return os.path.isdir(folder) and name in (n.lower() for n in os.listdir(folder))


def tracks(folder: str) -> list[str]:
    base = os.path.join(folder, "data", "tracks")
    return sorted((n for n in os.listdir(base) if _has(os.path.join(base, n), "geometry.ini")), key=str.lower)


def cars(folder: str) -> list[str]:
    base = os.path.join(folder, "data", "cars")
    return sorted((n for n in os.listdir(base) if n.lower() != "default" and _has(os.path.join(base, n), "car.ini")),
                  key=str.lower)


def plain(data: bytes) -> bytes:
    return ini.write(ini.parse(data)).encode("latin-1")


def engine_sound(car: ini.Ini, has) -> tuple[str, float]:
    """Later versions mix several sounds; this is the one that covers most of what the driver uses"""
    found = []

    def look(group, path):
        for name, v in group.items():
            if isinstance(v, ini.Ini):
                look(v, f"{path}.{name}".lower())
        if group.text("sample") and group.num("natural") > 0 and group.num("max") > 0 and has(group.text("sample")) \
                and not any(n in path + "." + group.text("sample").lower() for n in OTHER):
            covers = min(group.num("max"), 7000) - max(group.num("min"), 2000)
            found.append(("decel" not in path, "accel" in path, covers, group.text("sample"), group.num("natural")))
    look(car, "")
    return max(found)[3:] if found else ("", 0)


def settings(data: bytes, base: ini.Ini, has=lambda name: True) -> bytes:
    """car.ini, with what would stop the engine of version 0.5: later versions forgave more"""
    car = ini.parse(data)

    def num(path, default=0.0):
        return car.num(path, base.num(path, default))

    def put(path, value):
        *way, last = path.split(".")
        here = car
        for name in way:
            if not isinstance(here.get(name), ini.Ini):
                here[name] = ini.Ini()
            here = here[name]
        here[last] = f"{value:g}"
    name, rpm = engine_sound(car, has)
    if name and not has(car.text("engine.sample") or "no engine"):
        put("engine.sample_rpm", rpm)
        car["engine"]["sample"] = name
    if num("engine.inertia.engine") <= 0:
        put("engine.inertia.engine", .1)
    # the starter has to win against the engine brake, or the engine never runs
    need = num("engine.braking_coeff") * num("engine.start_rpm") / 60 * 1.3 + 10
    if num("engine.starter_torque") < need:
        put("engine.starter_torque", need)
    return ini.write(car).encode("latin-1")


def build(folder: str, target: str, say=print, progress=lambda part: None) -> list[str]:
    """writes the files into target and returns their names"""
    names, t, c = [], tracks(folder), cars(folder)
    data = os.path.join(folder, "data")
    total = len(t) + len(c) + 1
    default = os.path.join(data, "cars", "default", "car.ini")          # cars are based on this one
    base = ini.parse(open(default, "rb").read() if os.path.isfile(default) else b"")

    def put(name, content):
        where = os.path.join(target, *name.split("/"))
        os.makedirs(os.path.dirname(where), exist_ok=True)
        with open(where, "wb") as f:
            f.write(content)
        names.append(name)

    def read(*parts):
        with open(os.path.join(*parts), "rb") as f:
            return f.read()

    index, pictures, spare = [], {}, {}                 # spare: sounds for cars that come without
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
                has = lambda name: files.read(name) is not None
                car = ini.parse(settings(files.read("car.ini"), base, has))
                for name in list(files.names) + list(files.packed):
                    if name.endswith(PLAIN) and name != "views.ini":
                        put(f"{place}/{name}", settings(files.read(name), base, has) if name == "car.ini" else plain(files.read(name)))
                for name in ("engine.wav", "skid.wav"):
                    wav = files.read(car.text("engine.sample" if name == "engine.wav" else "car.skid.sample", name)) or \
                        files.read(name)
                    try:
                        wav = convert.sound(wav) if wav else None
                    except (ValueError, EOFError, wave.Error):          # packed in a way of its own
                        wav = None
                    wav = wav or spare.get(name)
                    if wav:
                        spare.setdefault(name, wav)
                        put(f"{place}/{name}", wav)
            index.append(f"{short} {int(info.get('race', 0))} {info['name']}")
            say(f"{n}: {info['name']}")
            progress((len(index)) / total)
    if not any(i[0] == "T" for i in index) or not any(i[0] == "C" for i in index):
        raise ValueError("there is no track or no car in this folder")
    for name in ("racer.ini", "debug.ini"):
        put(name, read(folder, name) if os.path.isfile(os.path.join(folder, name)) else b"")
    if base:
        put("data/cars/default/car.ini", ini.write(base).encode("latin-1"))
    for name, new in SOUNDS.items():
        if os.path.isfile(os.path.join(data, "audio", name)):
            put(new, convert.sound(read(data, "audio", name)))
    pack, tex = convert.common(data, pictures)
    put("COMMON.PAK", pack)
    put("COMMON.TEX", tex)
    put("INDEX.TXT", "".join(i + "\n" for i in index).encode("latin-1", "replace"))
    progress(1)
    return names
