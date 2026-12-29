#!/usr/bin/env python3
"""Turn the data of the demos of Jedi Outcast and Jedi Academy into data for the Dreamcast.

    convert.py /path/to/demo/assets0.pk3 OUT/demo/assets0.pk3 [-j N]

The result contains data of LucasArts and Raven: keep it to yourself.
GPL-3.0-or-later. Needs numpy and Pillow.
"""
import argparse
import os
import re
import struct
import zipfile
from concurrent.futures import ProcessPoolExecutor
from multiprocessing import get_context

from . import menus, models
from .level import level
from .textures import texture

PICTURES = (".tga", ".jpg", ".png")
KINDS = {".bsp": "level", ".glm": "figure", ".gla": "movements", ".md3": "thing"}
STORED = (".mdp", ".jkx", ".wav")        # the engine reads from the middle of .mdp; the others are packed already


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
        keep = models.shown(new, z.read) if kind == "figure" else ()
    try:
        if kind in ("picture", "solid"):
            return [(new, texture(data, texture_limit(name.lower()), kind == "solid"))]
        if kind == "level":
            return level(new, data)
        if kind == "figure":
            return models.figure(new, data, keep)
        if kind == "thing":
            return models.thing(new, data)
        if kind == "movements":
            return models.movements(new, data)
        return [(new, data)]
    except Exception as e:      # a damaged file must not stop the rest
        return [(None, f"{name}: {e}")]


def cut_out(z):
    """The pictures that are only drawn with their alpha. All others need their colors where it is 0 too: there it
    says where the skin has the color of the player, or what shines."""
    seen, solid = set(), set()
    for n in z.namelist():
        if n.lower().endswith(".shader"):
            text = re.sub(r"//[^\n]*|/\*.*?\*/", "", z.read(n).decode("latin-1"), flags=re.S).lower().replace("\\", "/")
            for stage in re.findall(r"\{([^{}]*)\}", text):
                maps = re.findall(r"^\s*(?:map|clampmap|oneshotclampmap)\s+([^\s$*]\S*)", stage, re.M)
                for a in re.findall(r"^\s*(?:clamp|oneshot)?animmap\s+\S+\s+(.*)$", stage, re.M):
                    maps += a.split()
                maps = {re.sub(r"\.\w+$", "", m) for m in maps}
                seen |= maps
                if not re.search(r"^\s*(alphafunc\b|blendfunc\s+(blend\b|gl_(one_minus_)?src_alpha\b))", stage, re.M):
                    solid |= maps
    return seen - solid


def plan(z):
    jobs, pictures = [], {}
    names = {n.lower() for n in z.namelist()}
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
        elif ext == ".md3" and re.search(r"_[123]\.md3$", low) and low[:-6] + ".md3" in names:
            continue        # far away: the triangles are not worth the memory
        elif re.search(r"^strings/\w+/(keynames|tier\w+|mp_\w+|multiplayer|siege|credits)\.str$", low):
            continue
        elif ext not in (".roq", ".mp3", ".ifr", ".ffe", ".bak"):
            jobs.append((i.filename, low, KINDS.get(ext, "copy")))
    cut = cut_out(z)
    flat = ("gfx/2d/", "gfx/mp/", "gfx/menus/", "gfx/hud/", "menu/", "fonts/", "ui/", "levelshots/")      # drawn with it without a shader
    return jobs + [(n, s + ".jkx", "picture" if s in cut or s.startswith(flat) else "solid") for s, n in pictures.items()]


def walls(z):
    """The shaders the levels use, their fogs too."""
    used = set()
    for n in z.namelist():
        if n.lower().endswith(".bsp"):
            data = z.read(n)
            for part in 1, 12:          # surfaces, fogs
                at, size = struct.unpack_from("<ii", data, 8 + 8 * part)
                used |= {data[i:i + 64].split(b"\0")[0].decode("latin-1").lower() for i in range(at, at + size, 72)}
    return used


def shaders(data, pictures, used):
    """No comments, no indentation; entries whose braces do not match are closed. The demos have
    shaders of the full game: those of which no picture exists or that no level uses are left out."""
    text = re.sub(r"//[^\n]*|/\*.*?\*/", "", data.decode("latin-1").replace("\r", ""), flags=re.S)
    text = re.sub(r"([{}])", r"\n\1\n", text)
    keep, entry, depth = [], [], 0
    for line in text.split("\n"):
        line = " ".join(line.split())
        if not line or depth and line.lower().startswith(("qer_", "q3map_")) and not line.lower().startswith("q3map_material"):
            continue
        entry.append(line)
        depth += (line == "{") - (line == "}")
        if depth <= 0 and line == "}":
            depth = 0
            body = "\n".join(entry).lower().replace("\\", "/")
            name = body.split()[0]
            maps = re.findall(r"^(?:map|clampmap|oneshotclampmap)\s+([^\s$*]\S*)", body, re.M)
            for a in re.findall(r"^(?:clamp|oneshot)?animmap\s+\S+\s+(.*)$", body, re.M):
                maps += a.split()
            maps += [a + "_rt" for a in re.findall(r"^skyparms\s+([^\s-]\S*)", body, re.M)]
            if name.startswith("textures/") and name not in used:
                pass
            elif not maps or any(re.sub(r"\.\w+$", "", m) in pictures for m in maps):
                keep += entry
            entry = []
    if entry:
        keep += entry + ["}"] * depth
    return ("\n".join(keep) + "\n").encode("latin-1")


TEXTS = r"menus_(yes|no|waitingforkey|entertochange|mylanguage)$"      # the only ones of the menus the engine asks for


def texts(name, data):
    """The texts are all in memory all the time, with a table entry each."""
    head, *entries = re.split(r"^(?=REFERENCE\s)", data.decode("latin-1"), flags=re.M)
    if name.endswith("/menus.str"):
        end = "ENDMARKER\n" if "ENDMARKER" in data.decode("latin-1") else ""
        entries = [e for e in entries if re.match(TEXTS, "menus_" + e.split()[1].lower())] + [end]
    if name.endswith("/briefings.str"):
        end = "ENDMARKER\n" if "ENDMARKER" in data.decode("latin-1") else ""
        entries = [e for e in entries if e.split()[1].lower() in ("none", "t1_sour", "t3_rift")] + [end]
    return (head + "".join(entries)).encode("latin-1")


def which(z):
    return "jk2" if "maps/demo.bsp" in {n.lower() for n in z.namelist()} else "ja"


def convert_pack(source, target, workers=None, report=lambda done, total: None, warn=print):
    with zipfile.ZipFile(source) as z:
        game = which(z)
        jobs = [(source, *j) for j in plan(z)]
        pictures = {os.path.splitext(j[2])[0] for j in jobs if j[3] in ("picture", "solid")}
        used = walls(z)
    os.makedirs(os.path.dirname(os.path.abspath(target)), exist_ok=True)
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as out, ProcessPoolExecutor(workers, get_context("spawn")) as pool:
        for n, result in enumerate(pool.map(one, jobs, chunksize=8)):
            for name, data in result:
                if name is None:
                    warn(data)
                else:
                    if name.endswith(".shader"):
                        data = shaders(data, pictures, used)
                    if name.endswith(".str"):
                        data = texts(name, data)
                    out.writestr(zipfile.ZipInfo(name, (2002, 1, 1, 0, 0, 0)), data, zipfile.ZIP_STORED if name.endswith(STORED) else zipfile.ZIP_DEFLATED)
            report(n + 1, len(jobs))
        for name, text in menus.files(game).items():
            out.writestr(zipfile.ZipInfo(name, (2002, 1, 1, 0, 0, 0)), text.encode("latin-1"), zipfile.ZIP_DEFLATED)
    size = os.path.getsize(target)          # whole sectors: a comment at the end
    with zipfile.ZipFile(target, "a") as out:
        out.comment = b" " * (-size % 2048)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("source")
    p.add_argument("target")
    p.add_argument("-j", type=int, default=None)
    a = p.parse_args()
    convert_pack(a.source, a.target, a.j)
