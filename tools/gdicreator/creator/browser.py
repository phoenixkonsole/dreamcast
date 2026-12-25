"""A disc with the web browser of the folder browser/. Needs no game data.

(c) 2026 Pascal Papara. Licensed under the GPL v3. The browser itself is a
program of its own under the GPL v2.
"""

from __future__ import annotations

import os
import re

from . import image
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

FOLDER = os.path.join(RESOURCES, "browser")
START = "file:///ram/start.html"
FILES = ("default.css", "internal.css", "quirks.css", "adblock.css", "licence.html", "credits.html", "netsurf.png",
         "ui.bin", "page.bin", "page_font_licence.txt", "ads.bin", "ads_licence.txt", "quickjs_licence.txt", "Messages", "Messages.de", "start.en.html", "start.de.html")
NOTE = b"NetSurf for Dreamcast, GPL v2. Its source code is made by browser/build.sh of the project.\r\n"


def _read(folder: str, name: str) -> bytes:
    with open(os.path.join(folder, name), "rb") as f:
        return f.read()


def address(text: str) -> str:
    """the address of the home page as a person types it"""
    text = text.strip()
    if text and "://" not in text:
        text = "http://" + text
    if text and not re.fullmatch(r"(https?|file)://[!-~]+", text):
        raise DataError(tr("This is not an address of a web page: {}", text))
    return text or START


def certificates(only: bytes = b"") -> bytes:
    """the certificate authorities for https, without the comments between them. only: names, a pattern"""
    import certifi
    found = re.findall(rb'# Label: "' + only + rb'.*?(-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----)', _read("", certifi.where()), re.S)
    return b"\n".join(found) + b"\n"


def disc_files(homepage: str = "", folder: str = FOLDER) -> dict:
    files = {f"res/{n}": _read(folder, n) for n in FILES}
    files["res/ca.pem"] = certificates()
    files["res/ca-google.pem"] = certificates(b"(?:GTS Root|GlobalSign)")       # YouTube, saves memory
    options = {"homepage_url": address(homepage), "ca_bundle": "/cd/res/ca.pem", "accept_language": "en"}
    files["res/Choices"] = _read(folder, "Choices") + "".join(f"{k}:{v}\n" for k, v in options.items()).encode()
    return files


def build(target: str, formats=("gdi", "cdi"), homepage: str = "", progress=lambda part, text: None,
          cancelled=lambda: False, folder: str = FOLDER, extra: dict | None = None) -> list[str]:
    """Returns the images. extra: more files for the disc, for tests."""
    files = {**disc_files(homepage, folder), **(extra or {})}
    boot, ip_bin = _read(folder, "1ST_READ.BIN"), _read(folder, "IP.BIN")
    os.makedirs(target, exist_ok=True)
    base = os.path.join(target, "Browser")
    formats = [f for f in FORMATS if f in formats]
    results = []
    for n, fmt in enumerate(formats):
        def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
            if cancelled():
                raise Cancelled()
            progress((n + done / max(total, 1)) / len(formats), text)
        report(0, 1)
        if fmt == "gdi":
            results.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "BROWSER_DC", NOTE))
        elif fmt == "cdi":
            results.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "BROWSER_DC"))
        else:
            results += image.write_cd_tracks(base, files, boot, ip_bin, report, "BROWSER_DC")
    progress(1, tr("Done"))
    return results
