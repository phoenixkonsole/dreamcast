"""The data of the game to the data folder of the disc: SAM.GRO, a zip without
compression, read straight from the disc."""
from __future__ import annotations

import os
import re
import struct
import zipfile
from concurrent.futures import ProcessPoolExecutor

from . import gamefiles, models, order, sounds, textures

# only for the editor, other games of the engine or not used on the console
SKIP = re.compile(r"^(thumbnails|movies|bin|temp|savegame|players|modelsmp/editor|models/editor/ska|models/skastudio)/"
                  r"|\.(tbn|sha|smc|bm|bs|ba|exe|dll|avi|mpg|url|vis|lwo|scr|pcx|tga|asf|bak|log)$"
                  # of the recorded games those that the title shows
                  r"|^demos/(?!auto-demo\d+(\.dem|tbn\.tex)$)", re.I)
# the engine reads the pixels of these itself (Particles.cpp)
GRADIENT = re.compile(r"gradient|heightmap|effects/heatmaps/|items/particles/star0[78]", re.I)


MUSIC = (".mp3", ".ogg")


def _job(a):
    name, data, limit, pixels, rate = a
    try:
        if name.lower().endswith(".tex"):
            return name, textures.convert(data, limit, pixels, mipmaps=not FLAT.search(name)), None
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
    if n.startswith(("textures/effects", "texturesmp/effects")):
        return min(normal, 128)
    return normal


# always seen in about their own size
FLAT = re.compile(r"^(fonts|levels|demos)/|/(interface|logo|computer|background|effects)/", re.I)


def convert(folder: str, out: str, levels: list[str] | None = None, texture: int = 256, rate: int = 16000,
            progress=None, jobs: int | None = None) -> dict:
    files = gamefiles.GameFiles(folder)
    names = [n for n in files.names() if not SKIP.search(n)]
    if levels:
        keep = {l.lower().removesuffix(".wld") for l in levels}
        names = [n for n in names if not n.lower().startswith("levels/")
                 or os.path.splitext(n[len("levels/"):])[0].lower() in keep]
    # a recorded game is of use only with its level
    there = {n.lower() for n in names}
    for n in [n for n in names if n.lower().endswith(".dem")]:
        found = re.search(rb"levels[\\/][^\0]{1,100}?\.wld", files.read(n), re.I)
        if not found or found[0].decode("latin-1").replace("\\", "/").lower() not in there:
            names = [m for m in names if not m.lower().startswith(os.path.splitext(n)[0].lower())]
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
        try:
            for i, (n, data, problem) in enumerate(pool.map(_job, work, chunksize=4)):
                done[n] = data
                if problem:
                    problems.append(f"{n}: {problem}")
                if progress:
                    progress(i + 1, len(work), n)
        except BaseException:
            pool.shutdown(cancel_futures=True)
            raise
        music = [n for n, data in done.items() if isinstance(data, list)]
        done.update(zip(music, sounds.pack_music([done[n] for n in music], jobs)))
        waves = [n for n, data in done.items() if data[:4] == b"RIFF"]
        done.update(zip(waves, sounds.pack([done[n] for n in waves], jobs)))
        for n in order.order(names, files.read):
            data = done[n] if n in done else files.read(n)
            info = zipfile.ZipInfo(n)
            if data[:4] == b"SADS":
                # music lies on the borders of the sectors
                fill = -(z.fp.tell() + 30 + len(n.encode()) + 4) % 2048
                info.extra = struct.pack("<HH", 0x5344, fill) + bytes(fill)
            z.writestr(info, data)
    return {"files": len(names), "bytes": os.path.getsize(path), "problems": problems,
            "levels": [n for n in names if n.lower().endswith(".wld")]}
