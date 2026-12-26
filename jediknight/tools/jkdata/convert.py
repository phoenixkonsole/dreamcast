#!/usr/bin/env python3
"""Turn the data of the demos of Jedi Outcast and Jedi Academy into data for the Dreamcast.

    convert.py /path/to/demo/assets0.pk3 OUT/demo/assets0.pk3 [-j N]

The result contains data of LucasArts and Raven: keep it to yourself.
GPL-2.0-or-later. Needs numpy and Pillow.
"""
import argparse
import os
import re
import zipfile
from concurrent.futures import ProcessPoolExecutor

from . import menus
from .textures import texture

PICTURES = (".tga", ".jpg", ".png")


def texture_limit(name):
    if name.startswith(("menu/", "gfx/2d/", "gfx/menus/", "gfx/hud/", "fonts/", "levelshots/")):
        return 256
    if name.startswith("models/players/"):
        return 128
    if name.startswith(("models/", "gfx/")):
        return 64
    return 128


def one(job):
    path, name, new, kind = job
    with zipfile.ZipFile(path) as z:
        data = z.read(name)
    try:
        if kind == "picture":
            return [(new, texture(data, texture_limit(name.lower())))]
        return [(new, data)]
    except Exception as e:      # a damaged file must not stop the rest
        return [(None, f"{name}: {e}")]


def plan(z):
    jobs, pictures = [], {}
    for i in z.infolist():
        low = i.filename.lower()
        stem, ext = os.path.splitext(low)
        if i.is_dir() or i.file_size == 0:
            continue
        if ext in PICTURES:
            if stem not in pictures or ext == ".jpg":
                pictures[stem] = i.filename
        elif low.startswith("ui/") and low not in menus.KEEP:
            continue
        elif ext not in (".roq", ".mp3", ".ifr", ".ffe", ".bak"):
            jobs.append((i.filename, low, "copy"))
    return jobs + [(n, s + ".jkx", "picture") for s, n in pictures.items()]


def which(z):
    return "jk2" if "maps/demo.bsp" in {n.lower() for n in z.namelist()} else "ja"


def convert_pack(source, target, workers=None, report=lambda done, total: None, warn=print):
    with zipfile.ZipFile(source) as z:
        game = which(z)
        jobs = [(source, *j) for j in plan(z)]
    os.makedirs(os.path.dirname(os.path.abspath(target)), exist_ok=True)
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as out, ProcessPoolExecutor(workers) as pool:
        for n, result in enumerate(pool.map(one, jobs, chunksize=8)):
            for name, data in result:
                if name is None:
                    warn(data)
                else:
                    out.writestr(zipfile.ZipInfo(name, (2002, 1, 1, 0, 0, 0)), data, zipfile.ZIP_DEFLATED)
            report(n + 1, len(jobs))
        for name, text in menus.files(game).items():
            out.writestr(zipfile.ZipInfo(name, (2002, 1, 1, 0, 0, 0)), text.encode("latin-1"), zipfile.ZIP_DEFLATED)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("source")
    p.add_argument("target")
    p.add_argument("-j", type=int, default=None)
    a = p.parse_args()
    convert_pack(a.source, a.target, a.j)
