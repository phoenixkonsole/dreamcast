"""Dullsville Drift, a racing game of its own from the folder dullsville/. Needs no game data.

(c) 2026 Pascal Papara. Licensed under the GPL v3.

resources/dullsville/ holds what "make" in dullsville/ writes; tests/test_dullsville.py names the steps.
"""

from __future__ import annotations

import os

from . import image
from .build import FORMATS, RESOURCES, Cancelled
from .lang import tr

NAME = "Dullsville Drift"
FOLDER = os.path.join(RESOURCES, "dullsville")
FILES = ("TEX.BIN", "SFX.BIN", *(f"MUS{n:02d}.BIN" for n in range(10)))
LABEL = "DULLSVILLE"
NOTE = b"Dullsville Drift for Dreamcast\r\n"


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source, maps and accept are those of the other games and not needed here."""
    files = {name: _read(name) for name in FILES}
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")
    os.makedirs(target, exist_ok=True)
    base = os.path.join(target, "DullsvilleDrift")
    formats = [f for f in FORMATS if f in formats]
    made = []
    for n, fmt in enumerate(formats):
        def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
            if cancelled():
                raise Cancelled()
            progress((n + done / max(total, 1)) / len(formats), text)
        report(0, 1)
        if fmt == "gdi":
            made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, LABEL, NOTE))
        elif fmt == "cdi":
            made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, LABEL))
        else:
            made += image.write_cd_tracks(base, files, boot, ip_bin, report, LABEL)
    progress(1, tr("Done"))
    return made
