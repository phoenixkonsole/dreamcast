#!/usr/bin/env python3
"""Turn the data of Quake II into data for the Dreamcast.

    convert.py /path/to/baseq2 OUT/data.q2d [-j N]

The folder holds pak0.pak of the demo or of the game. Textures become twiddled PowerVR2 textures
with a VQ code book, levels and models get a form the machine can draw at once, sounds become ADPCM
for the sound chip. All goes into one archive in the order in which the levels are loaded. The
result contains data of id Software: keep it to yourself. GPL-3.0-or-later. Needs numpy and Pillow.
"""
import argparse
import os
import re
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np

from . import levels, models, music, sounds, textures
from .order import KINGPIN, ORDER

SECTOR = 2048
PICTURES = (".pcx", ".wal", ".tga")
DROP = (".lst", ".dat", ".cin", ".dll", ".so", ".exe", ".txt", ".doc", ".html", ".ico", ".bmp", ".zip")


def fnv(name):
    h = 2166136261
    for c in name.lower().replace("\\", "/").encode("latin-1"):
        h = (h ^ c) * 16777619 & 0xffffffff
    return h


# ------------------------------------------------------------------ the source
class Source:
    """The files of a game folder: archives, higher numbers win, and loose files."""
    def __init__(self, folder):
        self.files = {}
        entries = sorted(os.listdir(folder), key=lambda n: (len(n), n.lower()))
        for n in entries:
            if re.fullmatch(r"pak\d+\.pak", n.lower()):
                self.pak(os.path.join(folder, n))
        for root, dirs, files in os.walk(folder):
            for n in files:
                path = os.path.join(root, n)
                low = os.path.relpath(path, folder).replace(os.sep, "/").lower()
                if not low.endswith(".pak") and not low.startswith(("save/", "scrnshot/")):
                    self.files[low] = path, 0, os.path.getsize(path)

    def pak(self, path):
        whole = os.path.getsize(path)
        with open(path, "rb") as f:
            magic, at, size = struct.unpack("<4s2i", f.read(12))
            if magic != b"PACK" or at < 0 or size < 0 or at + size > whole:
                raise ValueError(f"{path} is damaged")
            f.seek(at)
            for name, start, length in struct.iter_unpack("<56s2i", f.read(size // 64 * 64)):
                if start < 0 or length < 0 or start + length > whole:
                    raise ValueError(f"{path} is damaged")
                self.files[name.split(b"\0")[0].decode("latin-1").lower().replace("\\", "/")] = path, start, length

    def read(self, name):
        path, at, size = self.files[name]
        with open(path, "rb") as f:
            f.seek(at)
            return f.read(size)


def wal(data):
    """(name, w, h, indexes)"""
    name, w, h, at = struct.unpack_from("<32s3I", data)
    if w > 1024 or h > 1024 or at + w * h > len(data):
        raise ValueError("not a WAL")
    return w, h, np.frombuffer(data, "u1", w * h, at).reshape(h, w)


# ---------------------------------------------------------------------- files
def convert(job):
    """([(name, data)], [(name of a sound, samples, rate)], warnings)"""
    name, data, more = job
    base, ext = os.path.splitext(name)
    warn = []
    try:
        if ext in PICTURES:
            wall = name.startswith("textures/")
            if ext == ".wal":
                p = textures.paletted(wal(data)[2], more, False)
            elif ext == ".pcx":
                p = textures.paletted(textures.pcx(data)[0], more, name.startswith("pics/"))
            else:
                p = textures.tga(data)
                if name.startswith("models/") and p[..., 3].min() >= 64:
                    p[..., 3] = 255     # not holes but how much it shines
            how = textures.wall if wall else textures.picture if name.startswith("pics/") else textures.sky if name.startswith("env/") \
                else textures.skin
            return [(base + ".rtx", how(p))], [], warn
        if ext == ".bsp":
            return levels.level(name, data, more, warn.append), [], warn
        if ext == ".md2":
            return [(name, models.md2(data))], [], warn
        if ext == ".mdx":
            return [(name, models.mdx(data, name, more)), (base + ".anm", models.movements(data))], [], warn
        if ext == ".nav":
            return [(name, models.nav(data))], [], warn
        if ext == ".piece":
            return [("music/" + os.path.basename(base) + ".mus", music.piece(more, int(base[-1]) - 1))], [], warn
        if ext == ".wav" and name.startswith("music/"):
            return [(base + ".mus", music.own(data))], [], warn
        if ext == ".wav":
            d, samples, rate = sounds.sound(name, data)
            return [(name, d)], [(name, samples, rate)], warn
    except Exception as e:
        return [], [], [f"{name}: {type(e).__name__}: {e}"]
    return [(name, data)], [], warn


def size_of(source, name):
    """of a wall texture"""
    for ext in (".wal", ".tga"):
        file = f"textures/{name}{ext}"
        if file in source.files:
            data = source.read(file)
            return struct.unpack_from("<2I", data, 32) if ext == ".wal" else struct.unpack_from("<2H", data, 12)
    return 64, 64


def write(path, files, order):
    """files: name -> data; order: names, also several times"""
    seen, all_names = {}, list(order) + sorted(set(files) - set(order))
    for n in files:
        if seen.setdefault(fnv(n), n) != n:
            raise ValueError(f"{n} and {seen[fnv(n)]} look the same")
    entries, at = [], 1 + (len(all_names) * 12 + SECTOR - 1) // SECTOR
    for n in all_names:
        entries.append((fnv(n), at, len(files[n])))
        at += (len(files[n]) + SECTOR - 1) // SECTOR
    with open(path, "wb") as f:
        def put(data):
            f.write(data)
            f.write(bytes(-len(data) % SECTOR))
        put(struct.pack("<4si", b"Q2D1", len(entries)))
        put(b"".join(struct.pack("<3I", *e) for e in sorted(entries)))
        for n in all_names:
            put(files[n])


def convert_folder(folder, target, jobs=None, progress=lambda done, total: None, line=print, change=None):
    """Converts a game folder. progress may raise to stop. change( Source ) may add or remove files."""
    with ProcessPoolExecutor(jobs) as pool:
        try:
            return _convert(Source(folder), target, pool, progress, line, change)
        except BaseException:
            pool.shutdown(wait=False, cancel_futures=True)
            raise


def _convert(source, target, pool, progress, line, change):
    if change:
        change(source)
    palette = textures.pcx(source.read("pics/colormap.pcx"))[1]
    if not palette:
        raise ValueError("pics/colormap.pcx has no colours")
    names = [n for n in sorted(source.files) if not n.endswith(DROP) and n != "pics/colormap.pcx"]
    have = set(names)
    # a TGA wins over a PCX or WAL of the same name
    names = [n for n in names if not (n.endswith((".pcx", ".wal")) and n[:-4] + ".tga" in have)]
    sizes = {}
    near = {}               # pictures by the last part of their name, for models that name a place that is not there
    for n in names:
        if n.startswith("models/") and n.endswith((".tga", ".pcx")):
            near.setdefault(n.rsplit("/", 1)[1][:-4], []).append(n)

    def jobs():
        for i in (1, 2, 3):
            yield f"music/piece{i}.piece", b"", "kingpin" if own else "quake2"
        for n in names:
            data = source.read(n)
            more = near if n.endswith(".mdx") else palette
            if own and n.endswith(".pcx"):
                more = data[-768:] if len(data) > 897 and data[-769] == 12 else palette
            if n.endswith(".bsp"):
                more = {}
                for t in levels.names(data):
                    if t not in sizes:
                        sizes[t] = size_of(source, t)
                    more[t] = sizes[t]
            yield n, data, more
    own = "maps/sr1.bsp" in have        # the pictures of Kingpin have colours of their own
    names.sort(key=lambda n: not n.endswith(".bsp"))        # the long ones first
    files, heard = {"palette.bin": palette}, []
    total = len(names) + 3
    for done, (made, sound, warnings) in enumerate(pool.map(convert, jobs(), chunksize=2)):
        progress(done, total)
        for w in warnings:
            line(w)
        files.update(made)
        heard += sound
    files["sounds.bin"] = b"".join(struct.pack("<IiHH", fnv(n), samples, rate, 0) for n, samples, rate in heard)
    files["big.bin"] = struct.pack("<I", max([len(d) for n, d in files.items() if n.endswith((".bsp", ".qdw"))] or [0]))
    write(target, files, ["big.bin"] + [n for n in (KINGPIN if "maps/sr1.bsp" in files else ORDER) if n in files and n != "big.bin"])
    progress(total, total)
    return len(files), os.path.getsize(target)


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("source")
    p.add_argument("target")
    p.add_argument("-j", type=int, default=None)
    a = p.parse_args()
    files, size = convert_folder(a.source, a.target, a.j, line=lambda text: print("warning:", text, file=sys.stderr))
    print(f"{files} files, {size / 1048576:.1f} MB")
