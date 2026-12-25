"""Serious Sam: The First Encounter, from the player's own copy or the demo.

(c) 2026 Pascal Papara. Licensed under the GPL v3. The game itself, the folders
engine/serious and sam, is a program of its own under the GPL v2.
"""

from __future__ import annotations

import os
import shutil
import sys
import tempfile
import zipfile

from . import image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path.insert(0, os.path.join(HERE, "..", "..", "sedc"))

NAME = "Serious Sam: The First Encounter"
FOLDER = os.path.join(RESOURCES, "sam")
NOTE = b"Serious Sam for Dreamcast. Do not distribute: contains game data.\r\n"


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
