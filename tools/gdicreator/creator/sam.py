"""Serious Sam: The First Encounter, from the player's own copy or the demo.

(c) 2026 Pascal Papara. Licensed under the GPL v3. The game itself, the folders
engine/serious and sam, is a program of its own under the GPL v2.
"""

from __future__ import annotations

import os
import re
import shutil
import struct
import sys
import tempfile
import zipfile
import zlib

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path.insert(0, os.path.join(HERE, "..", "..", "sedc"))

NAME = "Serious Sam: The First Encounter"
FOLDER = os.path.join(RESOURCES, "sam")
NOTE = b"Serious Sam for Dreamcast. Do not distribute: contains game data.\r\n"

# the demo for Windows: a program with a cabinet file behind it, only read, never run
DEMO = "SeriousSamDemo.exe"
DEMO_SIZE = 82531165
DEMO_SHA256 = "029ec109adba4445e8c4365c88230c03fdad6abf98262a14c6fe88efdd686cd0"
DEMO_CABINET = 168554           # where the cabinet starts
DEMO_SOURCES = ("https://archive.org/download/SeriousSamDemo/" + DEMO,)
DEMO_FOLDER = "SeriousSamDemo"
DEMO_LICENCE = "DEMO-LICENCE.txt"       # the text the installer shows
# what the game needs; the rest is the program for Windows and other languages
DEMO_FILES = re.compile(r"Disk1/([^/]+\.gro|(?:Levels|Demos|Data|Scripts|Controls)/.+)", re.I)


def _names(folder: str) -> list[str]:
    """all files of the archives and the folders beside them"""
    from sedc.gamefiles import GameFiles
    try:
        return GameFiles(folder).names()
    except zipfile.BadZipFile:
        raise DataError(tr("The game data in {} is damaged.", folder)) from None


def find(path: str) -> str | None:
    if os.path.isfile(path):
        path = os.path.dirname(os.path.abspath(path))
    for root, dirs, files in os.walk(path):
        if os.path.relpath(root, path).count(os.sep) >= 2:
            dirs[:] = []
        if not any(f.lower().endswith(".gro") for f in files):
            continue
        names = {n.lower() for n in _names(root)}
        if any(n.startswith("levels/levelsmp/") for n in names):
            raise DataError(tr("This is Serious Sam: The Second Encounter. Only The First Encounter works."))
        if "classes/player.ecl" in names and any(n.endswith(".wld") for n in names):
            return root
    return None


def _cabinet(f, start: int, wanted, progress=lambda part: None, cancelled=lambda: False):
    """Writes the files of a cabinet for which wanted( name ) gives a path. MSZIP only, one folder."""
    f.seek(start)
    head = f.read(36)
    magic, first, folders, count, flags = struct.unpack("<4s12xI6xHHH4x", head[:36]) if len(head) == 36 else (b"",) * 5
    if magic != b"MSCF" or folders != 1 or flags:
        raise ValueError("cabinet")
    data, blocks, method = struct.unpack("<IHH", f.read(8))
    if method & 15 != 1:
        raise ValueError("cabinet: compression")
    f.seek(start + first)
    names, files = f.read(data - first), []
    at = 0
    for _ in range(count):
        size, position, folder = struct.unpack_from("<IIH", names, at)
        end = names.index(b"\0", at + 16)
        path = wanted(names[at + 16:end].decode("latin-1").replace("\\", "/").lstrip("/"))
        if folder:
            raise ValueError("cabinet: folder")
        if path:
            files.append((position, size, path))
        at = end + 1
    files.sort()
    f.seek(start + data)
    done, last, out = 0, b"", None
    try:
        for block in range(blocks):
            if cancelled():
                raise Cancelled()
            _, packed, size = struct.unpack("<IHH", f.read(8))
            body = f.read(packed)
            if body[:2] != b"CK":
                raise ValueError("cabinet: block")
            last = zlib.decompressobj(-15, zdict=last).decompress(body[2:])     # goes on from the block before
            if len(last) != size:
                raise ValueError("cabinet: block")
            while files and files[0][0] < done + size:
                position, length, path = files[0]
                if out is None:
                    os.makedirs(os.path.dirname(path), exist_ok=True)
                    out = open(path, "wb")
                out.write(last[max(position - done, 0):position + length - done])
                if position + length > done + size:
                    break                       # goes on in the next block
                out.close()
                out = None
                files.pop(0)
            done += size
            progress((block + 1) / blocks)
    finally:
        if out:
            out.close()
    if files:
        raise ValueError("cabinet: end")


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the demo, downloaded when it isn't there yet. The licence counts from the
    download on, so accept( licence text ) asks the player before it."""
    target = os.path.join(folder, DEMO_FOLDER)
    if os.path.isdir(target):
        if find(target):
            return target
        raise DataError(tr("There is something else in {}. Please choose another folder.", target))
    text = _read(DEMO_LICENCE)
    if not accept(text.decode("utf-8")):
        raise Cancelled()
    os.makedirs(folder, exist_ok=True)
    installer = os.path.join(folder, DEMO)
    if not (os.path.isfile(installer) and demo._checksum(installer, cancelled) == DEMO_SHA256):
        demo._download(installer, progress, line, cancelled, DEMO_SOURCES, DEMO_SIZE, DEMO_SHA256)
    message = tr("Unpacking the demo")
    progress(.95, message)
    work = tempfile.mkdtemp(prefix="sam-", dir=folder)
    try:
        inside = os.path.join(work, DEMO_FOLDER)

        def wanted(name):
            m = DEMO_FILES.fullmatch(name)
            return os.path.join(inside, *m[1].split("/")) if m and ".." not in m[1].split("/") else None
        try:
            with open(installer, "rb") as f:
                _cabinet(f, DEMO_CABINET, wanted, lambda part: progress(.95 + .05 * part, message), cancelled)
        except (ValueError, struct.error, zlib.error) as e:
            raise DataError(tr("The demo could not be downloaded: {}", e)) from None
        with open(os.path.join(inside, "License.txt"), "wb") as f:
            f.write(text)
        os.rename(inside, target)       # complete or not there at all
    finally:
        shutil.rmtree(work, ignore_errors=True)
    os.remove(installer)
    progress(1, tr("Done"))
    return target


def list_maps(game: str) -> list[str]:
    return [os.path.splitext(n)[0] for n in _names(game)
            if n.lower().startswith("levels/") and n.lower().endswith(".wld")]


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def build(source: str, target: str, formats=("gdi", "cdi"), maps: list[str] | None = None,
          progress=lambda part, text: None, line=print, cancelled=lambda: False) -> list[str]:
    from sedc.convert import convert
    if os.path.abspath(target).startswith(os.path.abspath(source) + os.sep) or \
            os.path.abspath(target) == os.path.abspath(source):
        raise DataError(tr("Please choose an output folder outside the game data."))
    every = list_maps(source)
    chosen = [m for m in every if not maps or m in maps or m.rsplit("/", 1)[-1] in maps]
    if not chosen:
        raise DataError(tr("None of the chosen maps is in the data."))
    os.makedirs(target, exist_ok=True)
    os.environ["PVRTEX_WASM"] = os.path.join(RESOURCES, "pvrtex.wasm")
    os.environ["ADPCM_WASM"] = os.path.join(RESOURCES, "adpcm.wasm")

    def step(a, b, text):
        def report(done, total, name=""):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b, 1), text)
        report(0, 1)
        return report
    work = tempfile.mkdtemp(prefix="sam-", dir=target)
    try:
        levels = None if len(chosen) == len(every) else [m.split("/", 1)[1] for m in chosen]
        result = convert(source, work, levels, progress=step(0, .8, tr("Converting textures, models and sounds")))
        for problem in result["problems"]:
            line(tr("Warning: {}", problem))
        files = {"SAM.GRO": os.path.join(work, "SAM.GRO"), "SAM.EH": _read("SAM.EH")}
        boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")
        base = os.path.join(target, "SeriousSam")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            part = .2 / len(formats)
            report = step(.8 + n * part, .8 + (n + 1) * part, tr("Writing {}", fmt.upper()))
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "SAM_DC", NOTE))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "SAM_DC"))
                else:
                    made += image.write_cd_tracks(base, files, boot, ip_bin, report, "SAM_DC")
            except ValueError:
                raise DataError(tr("This does not fit on the disc. Please choose fewer maps.")) from None
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
