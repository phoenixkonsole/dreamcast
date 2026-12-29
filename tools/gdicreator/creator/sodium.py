"""Sodium Nights, the street racing game in sodium/, with city, cars, sounds and song of a demo the player has.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

The game is complete without it. The creator downloads nothing for it; the player gives a folder with the demo, unpacked or
as the archive it came in, also in parts. Nothing in it is run.
"""

from __future__ import annotations

import os
import shutil
import sys
import tempfile

from . import image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path[:0] = [os.path.join(HERE, "..", "..", "..", game, "tools") for game in ("sodium", "redline")]

NAME = "Sodium Nights"
FOLDER = os.path.join(RESOURCES, "sodium")
NOTE = b"Sodium Nights for Dreamcast. With the city or cars of another game on it: do not distribute.\r\n"


def find(path: str) -> str | None:
    from sdata import make
    return path if make.has_data(path) else None


def list_maps(folder: str) -> list[str]:
    return []           # everything fits


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: folder or archive with the demo, "": only our own city and cars"""
    from sdata import make
    from sdata.bundle import FormatError
    if source and not find(source):
        raise DataError(tr("No city that {} can read was found here. It reads the PC demo of Need for Speed Underground.", NAME))
    os.makedirs(target, exist_ok=True)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    text = tr("Converting the city and the cars")
    step(0, text)
    try:
        if source:
            data = make.make([source], line, lambda part: step(.9 * part, text), {n: _read(n) for n in ("UI.BIN", "SONG00.BIN", *make.VOICES)})
        else:                                   # made before, with make -C sodium creator
            data = {n: _read(n) for n in sorted(os.listdir(FOLDER)) if n not in ("1ST_READ.BIN", "IP.BIN")}
    except (FormatError, RuntimeError, NotImplementedError) as e:           # damaged, with a password
        raise DataError(f"{os.path.basename(source)}: {e}")
    boot, ip_bin = (_read(n) for n in ("1ST_READ.BIN", "IP.BIN"))
    work = tempfile.mkdtemp(prefix="sodium-", dir=target)
    try:
        files = {}
        for name, b in data.items():
            files[name] = os.path.join(work, name)
            with open(files[name], "wb") as f:
                f.write(b)
        base = os.path.join(target, "SodiumNights")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(.9 + .1 * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "SODIUM", NOTE))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "SODIUM"))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, "SODIUM")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()
