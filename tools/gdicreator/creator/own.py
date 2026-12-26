"""Discs with the free games of this repository: nothing to convert, no data of others needed.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.
"""

from __future__ import annotations

import os

from . import image
from .build import FORMATS, RESOURCES, Cancelled
from .lang import tr


def build(key: str, name: str, target: str, formats, progress, cancelled) -> list[str]:
    """Everything in resources/KEY comes on the disc. name: of the images. Returns them."""
    folder = os.path.join(RESOURCES, key)
    files = {n: os.path.join(folder, n) for n in sorted(os.listdir(folder)) if n not in ("1ST_READ.BIN", "IP.BIN")}
    with open(os.path.join(folder, "1ST_READ.BIN"), "rb") as f:
        boot = f.read()
    with open(os.path.join(folder, "IP.BIN"), "rb") as f:
        ip_bin = f.read()
    os.makedirs(target, exist_ok=True)
    base, label = os.path.join(target, name), key.upper()
    formats = [f for f in FORMATS if f in formats]
    made = []
    for n, fmt in enumerate(formats):
        def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
            if cancelled():
                raise Cancelled()
            progress((n + done / max(total, 1)) / len(formats), text)
        report(0, 1)
        if fmt == "gdi":
            made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, label, name.encode() + b" for Dreamcast\r\n"))
        elif fmt == "cdi":
            made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, label))
        else:
            made += image.write_cd_tracks(base, files, boot, ip_bin, report, label)
    progress(1, tr("Done"))
    return made
