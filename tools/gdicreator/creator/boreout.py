"""Boreout DC, the arcade racer in boreout/, with roads, cars, sounds and music of a GameCube disc the player has.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

The game is complete without it. The creator downloads nothing for it; the player gives the image of the own disc as ISO, GCM,
RVZ or WIA. Nothing on it is run, and no program code of it is read.
"""

from __future__ import annotations

import os
import shutil
import struct
import sys
import tempfile

from . import image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path[:0] = [os.path.join(HERE, "..", "..", "..", game, "tools") for game in ("boreout", "sodium", "redline")]

NAME = "Boreout DC"
FOLDER = os.path.join(RESOURCES, "boreout")
NOTE = b"Boreout DC for Dreamcast. With the roads or cars of another game on it: do not distribute.\r\n"
KINDS = (".iso", ".gcm", ".rvz", ".wia")


def _fits(path: str) -> bool:
    from bdata.disc import Disc
    try:
        d = Disc(path)
    except (OSError, ValueError, struct.error, LookupError, EOFError):
        return False
    try:
        return any(k.lower().startswith("tracks/") and k.lower().endswith(".psw") for k in d.files)
    finally:
        d.close()


def find(path: str) -> str | None:
    """the image itself, or the one in a folder"""
    if os.path.isdir(path):
        try:
            files = [os.path.join(path, n) for n in sorted(os.listdir(path))]
        except OSError:
            return None
    else:
        files = [path]
    return next((f for f in files if f.lower().endswith(KINDS) and os.path.isfile(f) and _fits(f)), None)


def list_maps(folder: str) -> list[str]:
    return []           # everything fits


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: disc image of the player or its folder, "": only our own road and car"""
    from bdata import make
    disc = find(source) if source else None
    if source and not disc:
        raise DataError(tr("No disc image that {} can read was found here. It reads the GameCube version of Burnout as ISO, GCM or RVZ.", NAME))
    os.makedirs(target, exist_ok=True)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    text = tr("Converting the roads and the cars")
    step(0, text)
    if disc:
        try:
            data = make.make(disc, line, lambda part: step(.9 * part, text))
        except (ValueError, struct.error, LookupError, EOFError, OSError) as e:             # damaged or cut off
            raise DataError(f"{os.path.basename(disc)}: {e}") from e
    else:                                       # made before, with make -C boreout creator
        data = {n: _read(n) for n in sorted(os.listdir(FOLDER)) if n not in ("1ST_READ.BIN", "IP.BIN")}
    boot, ip_bin = (_read(n) for n in ("1ST_READ.BIN", "IP.BIN"))
    work = tempfile.mkdtemp(prefix="boreout-", dir=target)
    try:
        files = {}
        for name, b in data.items():
            files[name] = os.path.join(work, name)
            with open(files[name], "wb") as f:
                f.write(b)
        base = os.path.join(target, "BoreoutDC")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(.9 + .1 * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "BOREOUT", NOTE))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "BOREOUT"))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, "BOREOUT")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()
