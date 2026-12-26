"""Command & Conquer: Renegade, from the free demo for several players.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

The unchanged installer comes from the Internet Archive straight to the
computer of the player, who has to accept the licence in it. It is a .zip
with a program in front: it is only read, never run.
"""

from __future__ import annotations

import os
import shutil
import sys
import tempfile
import zipfile

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "renegade", "tools"))

NAME = "Command & Conquer: Renegade"
FOLDER = os.path.join(RESOURCES, "renegade")
NOTE = b"C&C Renegade DEMO for Dreamcast. Do not distribute: contains game data of Electronic Arts.\r\n"
DEMO = "SetupReleasePCGamer.exe"
SIZE = 93445507
SHA256 = "f3d56b2b52cff38bc5c24536eba51bc8e3889f7b0993597cf7f3321430eeb067"
SOURCES = ("https://archive.org/download/SetupReleasePCGamer/" + DEMO,)
LEVEL = "c&c_under.mix"
DATA = ("ALWAYS.DAT", "ALWAYS.DBS", "C&C_UNDER.MIX", "MULTISPLASH01.TGA")
LICENCE = "FILE0003.DAT", b"YOU MUST READ"       # a window of the installer, and how the text in it begins


def _licence(window: bytes) -> str:
    start = window.find(LICENCE[1])
    if start < 0:
        raise DataError(tr("The demo could not be downloaded: {}", LICENCE[0]))
    return window[start:].split(b"\0")[0].decode("cp1252", "replace").replace("\r\n", "\n")


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the files of the demo, downloaded when they are not there yet. accept( licence text ) asks."""
    data = os.path.join(folder, "RenegadeDemo")
    if all(os.path.isfile(os.path.join(data, n)) for n in DATA):
        return data
    os.makedirs(data, exist_ok=True)
    path = os.path.join(data, DEMO)
    if not (os.path.isfile(path) and demo._checksum(path, cancelled) == SHA256):
        demo._download(path, progress, line, cancelled, SOURCES, SIZE, SHA256)
    with zipfile.ZipFile(path) as z:
        text = _licence(z.read(LICENCE[0]))
        if not accept(text):
            raise Cancelled()
        progress(.95, tr("Unpacking the demo"))
        with open(os.path.join(data, "License.txt"), "w", encoding="utf-8") as f:
            f.write(text)
        for name in DATA:
            target = os.path.join(data, name)
            with z.open(name) as source, open(target + ".part", "wb") as f:
                while block := source.read(demo.BLOCK):
                    if cancelled():
                        raise Cancelled()
                    f.write(block)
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
        names = {f.lower() for f in files}
        if "always.dat" not in names:
            continue
        if {n.lower() for n in DATA} <= names:
            return root
        if any(n.startswith(("c&c_", "m0", "m1")) and n.endswith(".mix") for n in names):
            raise DataError(tr("Only the free demo of Renegade for several players works, not another version."))
    return None


def list_maps(folder: str) -> list[str]:
    return []           # the demo has one map


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder with the demo, "" downloads it and asks accept( licence )"""
    from rendata import convert
    start = 0.0
    if not source:
        start = .3
        source = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    os.makedirs(target, exist_ok=True)
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")

    def step(a, b, text):
        def report(done, total=1):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        report(0, 1)
        return report
    work = tempfile.mkdtemp(prefix="renegade-", dir=target)
    try:
        convert.main(source, work, step=step(start, .9, tr("Converting textures, models and sounds")))
        files = {name: os.path.join(work, name) for name in convert.FILES}
        base = os.path.join(target, "Renegade")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            part = .1 / len(formats)
            report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "RENEGADE_DC", NOTE))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "RENEGADE_DC"))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, "RENEGADE_DC")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
