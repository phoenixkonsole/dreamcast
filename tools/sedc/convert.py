#!/usr/bin/env python3
"""Serious Sam: The First Encounter for the Dreamcast: the data of your own
copy to the data folder of the disc.

  tools/sedc/convert.py GAME_FOLDER OUT [--levels NAME ...] [--texture 128] [--rate 11025]

OUT gets SAM.GRO (a zip without compression, read straight from the disc). The
result contains data of the game: keep it to yourself."""
from __future__ import annotations

import argparse
import os
import re
import struct
import sys
import zipfile
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sedc import gamefiles, models, sounds, textures  # noqa: E402

# only for the editor, other games of the engine or not used on the console
SKIP = re.compile(r"^(thumbnails|demos|movies|bin|temp|savegame|players|modelsmp/editor|models/editor/ska|models/skastudio)/"
                  r"|\.(tbn|sha|smc|bm|bs|ba|exe|dll|dem|avi|mpg|url|vis|lwo|scr|pcx|tga|asf|bak|log)$", re.I)
# the engine reads the pixels of these itself (Particles.cpp)
GRADIENT = re.compile(r"gradient|heightmap|effects/heatmaps/|items/particles/star0[78]", re.I)


MUSIC = (".mp3", ".ogg")


def _job(a):
    name, data, limit, pixels, rate = a
    try:
        if name.lower().endswith(".tex"):
            return name, textures.convert(data, limit, pixels), None
        if name.lower().endswith(".mdl"):
            hand = "models/weapons/" in name.lower()
            # Sam himself is only seen in mirrors
            sam = name.lower().startswith("models/player/")
            return name, models.convert(data, 700 if hand else 250 if sam else 400, 4 if sam else 2, fine=hand), None
        if name.lower().endswith(MUSIC):
            return name, sounds.music(data), None
        return name, sounds.convert(data, rate), None
    except Exception as e:
        return name, b"" if name.lower().endswith(MUSIC) else data, f"{type(e).__name__}: {e}"


def limit_of(name: str, normal: int) -> int:
    n = name.lower()
    if n.startswith("fonts/") or "/interface/" in n or "/logo/" in n:
        return 256
    if n.startswith(("models", "textures/effects", "texturesmp/effects")):
        return min(normal, 128)
    return normal


def convert(folder: str, out: str, levels: list[str] | None = None, texture: int = 128, rate: int = 16000,
            progress=None, jobs: int | None = None) -> dict:
    files = gamefiles.GameFiles(folder)
    names = [n for n in files.names() if not SKIP.search(n)]
    if levels:
        keep = {l.lower().removesuffix(".wld") for l in levels}
        names = [n for n in names if not n.lower().startswith("levels/")
                 or os.path.splitext(n[len("levels/"):])[0].lower() in keep]
    bases = set()
    for n in names:
        if n.lower().endswith(".tex"):
            try:
                base = textures.read(files.read(n)).base
            except ValueError:
                continue
            if base:
                bases.add(base.replace("\\", "/").lower())
    work, problems, done = [], [], {}
    for n in names:
        if n.lower().endswith((".tex", ".wav", ".mdl", *MUSIC)):
            work.append((n, files.read(n), limit_of(n, texture), n.lower() in bases or bool(GRADIENT.search(n)), rate))
    os.makedirs(out, exist_ok=True)
    path = os.path.join(out, "SAM.GRO")
    with zipfile.ZipFile(path, "w", zipfile.ZIP_STORED) as z, ProcessPoolExecutor(jobs) as pool:
        for i, (n, data, problem) in enumerate(pool.map(_job, work, chunksize=4)):
            done[n] = data
            if problem:
                problems.append(f"{n}: {problem}")
            if progress:
                progress(i + 1, len(work), n)
        music = [n for n, data in done.items() if isinstance(data, list)]
        done.update(zip(music, sounds.pack_music([done[n] for n in music], jobs)))
        waves = [n for n, data in done.items() if data[:4] == b"RIFF"]
        done.update(zip(waves, sounds.pack([done[n] for n in waves], jobs)))
        # folder by folder, as the game asks for them
        for n in names:
            data = done[n] if n in done else files.read(n)
            info = zipfile.ZipInfo(n)
            if data[:4] == b"SADS":
                # music lies on the borders of the sectors
                fill = -(z.fp.tell() + 30 + len(n.encode()) + 4) % 2048
                info.extra = struct.pack("<HH", 0x5344, fill) + bytes(fill)
            z.writestr(info, data)
    return {"files": len(names), "bytes": os.path.getsize(path), "problems": problems,
            "levels": [n for n in names if n.lower().endswith(".wld")]}


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("game")
    p.add_argument("out")
    p.add_argument("--levels", nargs="*")
    p.add_argument("--texture", type=int, default=128, help="largest side of a texture (default 128)")
    p.add_argument("--rate", type=int, default=16000, help="samples per second of the sounds")
    a = p.parse_args()

    def show(i, n, name):
        if i % 100 == 0 or i == n:
            print(f"{i}/{n} {name}", flush=True)
    r = convert(a.game, a.out, a.levels, a.texture, a.rate, show)
    print(f"{r['files']} files, {r['bytes'] >> 20} MB, levels: {', '.join(r['levels']) or 'none'}")
    for problem in r["problems"]:
        print("not converted:", problem)
    return 0


if __name__ == "__main__":
    sys.exit(main())
