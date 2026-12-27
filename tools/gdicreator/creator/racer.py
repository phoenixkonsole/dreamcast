"""Racer, the car simulator by Ruud van Gaal.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

Racer is free for non-commercial use only and no part of this program: its
physics are in a program of its own for the console, resources/racer, and its
car and track come from racer.nl straight to the computer of the player, who
has to accept the terms.
"""

from __future__ import annotations

import os
import shutil
import sys
import tarfile
import tempfile

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "racer", "tools"))

NAME = "Racer"
FOLDER = os.path.join(RESOURCES, "racer")
NOTE = b"Racer for Dreamcast. (c) Ruud van Gaal, www.racer.nl. For non-commercial use only, see LICENCE.TXT.\r\n"
GAME = "rr_data0.5.0.tgz"
SIZE = 8197224
SHA256 = "f3e4cc84a324ee027d5d0c1cdd07771093a6290b965549012875c902b0b19483"
SOURCES = ("http://www.racer.nl/download/v050/" + GAME,)      # the checksum above tells whether it is the right file


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with car and track, downloaded when they are not there yet. accept( licence text ) asks."""
    data = os.path.join(folder, "RacerData")
    there = find(data)
    if there:
        return there
    if not accept(_read("LICENSE").decode("utf-8")):
        raise Cancelled()
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, GAME)
    if not (os.path.isfile(path) and demo._checksum(path, cancelled) == SHA256):
        demo._download(path, progress, line, cancelled, SOURCES, SIZE, SHA256)
    progress(.95, tr("Unpacking the game"))
    work = tempfile.mkdtemp(prefix="racer-", dir=folder)
    try:
        with tarfile.open(path) as t:
            t.extractall(work, filter="data")
        os.rename(work, data)               # complete or not there at all
    finally:
        shutil.rmtree(work, ignore_errors=True)
    os.remove(path)
    progress(1, tr("Done"))
    return find(data)


def find(path: str) -> str | None:
    from racerdata import disc
    if os.path.isfile(path):
        path = os.path.dirname(os.path.abspath(path))
    return disc.find(path)


def list_maps(folder: str) -> list[str]:
    return []           # all tracks fit


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder of Racer 0.5, "" downloads it and asks accept( licence )"""
    from racerdata import disc
    start = 0.0
    if not source:
        start = .4
        source = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    else:
        source = find(source)
        if not source:
            raise DataError(tr("There is no Racer 0.5 in this folder: racer.ini and data/tracks are missing."))
    os.makedirs(target, exist_ok=True)
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")

    def step(a, b, text):
        def report(done, total=1):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        report(0, 1)
        return report
    work = tempfile.mkdtemp(prefix="racer-", dir=target)
    try:
        try:
            names = disc.build(source, work, line, step(start, .9, tr("Converting cars and tracks")))
        except ValueError as e:
            raise DataError(tr("Racer: {}", e)) from e
        files = {name: os.path.join(work, *name.split("/")) for name in names}
        files["LICENCE.TXT"] = os.path.join(FOLDER, "LICENSE")
        base = os.path.join(target, "Racer")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            part = .1 / len(formats)
            report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "RACER", NOTE))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "RACER"))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, "RACER")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
