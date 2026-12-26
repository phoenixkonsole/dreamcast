"""Medal of Honor: Allied Assault Spearhead, from the free demo for several players.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

The demo lies on the CD of a magazine in the Internet Archive. Only its
installer is downloaded, straight to the computer of the player, who has to
accept the terms in it. It is only read, never run.
"""

from __future__ import annotations

import os
import tempfile
import zipfile

from . import demo, mohaa
from .build import RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "Medal of Honor: Spearhead"
FOLDER = os.path.join(RESOURCES, "spearhead")
NOTE = b"Medal of Honor: Spearhead DEMO for Dreamcast. Do not distribute: contains game data of Electronic Arts.\r\n"
DEMO = "MOHAA_Spearhead_Demo.exe"
FIRST, SIZE = 200105 * 2048, 149258920      # inside of the image of the CD
SHA256 = "c17e7be38212078bc2929a8f5644daef1bfd002d36e618a8653da55277a99012"
SOURCES = ("https://archive.org/download/PC_Gamer_Issue_118_January_2003_Disc_1/"
           "PC%20Gamer%20Issue%20118%20%28January%202003%29%20%28Disc%201%29.ISO",)
MAPS, VERSION = ("maps/dm/mp_malta_dm.bsp", "maps/obj/mp_druckkammern_tow.bsp"), b"EALA\x15\0\0\0"
DATA = ("pak1.pk3", "pak2.pk3")
LAST = "mp_malta_dm.mus"                # voices and music lie beside the archives; this comes last
# The text of the picture ui shows at the start (textures/mohmenu/legal_demo.jpg); License.txt of the installer is empty
TERMS = """Medal of Honor Allied Assault(tm) Spearhead Demo

This demo is intended for promotional purposes only,
and may not be sold, rented or reproduced by any party.

Any unauthorized use of this demo is prohibited by applicable law.
"""


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the archives and sounds of the demo, downloaded when they are not there yet. accept( terms ) asks."""
    from mohdata import installer
    data = os.path.join(folder, "SpearheadDemo")
    if all(os.path.isfile(os.path.join(data, n)) for n in (*DATA, os.path.join("sound", LAST))):
        return data
    if not accept(TERMS):
        raise Cancelled()
    os.makedirs(os.path.join(data, "sound"), exist_ok=True)
    path = os.path.join(data, DEMO)
    if not (os.path.isfile(path) and demo._checksum(path, cancelled) == SHA256):
        demo._download(path, progress, line, cancelled, SOURCES, SIZE, SHA256, FIRST)
    with open(os.path.join(data, "License.txt"), "w", encoding="utf-8") as out:
        out.write(TERMS)
    done = 0

    def step(size):
        nonlocal done
        if cancelled():
            raise Cancelled()
        done += size
        progress(min(.95 + .05 * done / (3 * SIZE), 1), tr("Unpacking the demo"))
    with tempfile.TemporaryFile(dir=data) as f:
        cabinets = installer.Cabinets(installer.setup(path, f, step))
        sounds = sorted((n for n in cabinets.files if n.endswith((".wav", ".mp3", ".mus")) and n == os.path.basename(n)),
                        key=lambda n: (n == LAST, n))
        for name in (*DATA, *sounds):
            target = os.path.join(data, "sound", name) if name in sounds else os.path.join(data, name)
            with open(target + ".part", "wb") as out:
                cabinets.extract(name, out, step)
            os.replace(target + ".part", target)
    os.remove(path)
    progress(1, tr("Done"))
    return data


def find(path: str) -> str | None:
    if os.path.isfile(path):
        path = os.path.dirname(os.path.abspath(path))
    for root, dirs, files in os.walk(path):
        if os.path.relpath(root, path).count(os.sep) >= 2:
            dirs[:] = []
        found = {}
        for name in files:
            if not name.lower().endswith(".pk3"):
                continue
            try:
                with zipfile.ZipFile(os.path.join(root, name)) as z:
                    for n in z.namelist():
                        if n.lower().startswith("maps/") and n.lower().endswith(".bsp"):
                            with z.open(n) as f:
                                found[n.lower()] = f.read(8)
            except (OSError, zipfile.BadZipFile):
                continue
        if "maps/e1l1.bsp" in found:
            raise DataError(tr("Only the free demo of {} works, not the full game.", NAME))
        if all(found.get(m) == VERSION for m in MAPS):
            return root
    return None


def list_maps(folder: str) -> list[str]:
    return []           # both maps fit on the disc


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER if name == "IP.BIN" else mohaa.FOLDER, name), "rb") as f:
        return f.read()     # the program is the same


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder with the demo, "" downloads it and asks accept( terms )"""
    from mohdata import make
    start = 0.0
    if not source:
        start = .4
        source = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    return mohaa.images(source, target, formats, progress, cancelled, start, make.SPEARHEAD_FILES, "Spearhead", "SPEARHEAD_DC", NOTE, _read)
