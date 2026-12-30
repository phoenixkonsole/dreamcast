"""Crazy Taxi 3, from its free PC demo of 2004.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the converter.

The program in resources/crazytaxi3 is written for this project and holds nothing of the demo. The unchanged installer
of the demo comes from archive.org straight to the computer of the player; it is only read, never run.
"""

from __future__ import annotations

import concurrent.futures
import multiprocessing
import os
import struct
import sys
import tempfile
import zlib

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path[:0] = [os.path.join(HERE, "..", "..", "..", *p) for p in (("crazytaxi3", "tools"), ("racekit", "tools"), ("jediknight", "tools"))]

NAME = "Crazy Taxi 3"
FOLDER = os.path.join(RESOURCES, "crazytaxi3")
NOTE = b"Test of a converter with the PC demo of Crazy Taxi 3, for Dreamcast. Not by Sega. Do not distribute: contains game data.\r\n"
DATA = "CrazyTaxi3Demo"                 # folder for what is downloaded
FILE = "crazytaxi3_demo.exe"
URL = "https://archive.org/download/SEGAPCDemo/SEGA%20PC%20Demo/" + FILE
SIZE = 102382577
SHA256 = "b13b53abc779d83fe5b5af527133bd8e905af1088046b6ca5bc390d2f96f2941"
MARKS = ("bank11.mdl", "bank11.art", "fcvsel.bin")
NOTES = {"en": "NOTICE.TXT", "de": "HINWEIS.TXT"}


def _folder(path: str) -> str | None:
    """the folder media of an unpacked demo: this one, or in it"""
    for p in (path, os.path.join(path, "media")):
        if all(os.path.isfile(os.path.join(p, m)) for m in MARKS):
            return p
    return None


def _installer(path: str) -> str | None:
    """only the known file: others may hold anything"""
    files = [path] if os.path.isfile(path) else [os.path.join(path, f) for f in sorted(os.listdir(path))] if os.path.isdir(path) else []
    return next((f for f in files if f.lower().endswith(".exe") and os.path.isfile(f) and os.path.getsize(f) == SIZE), None)


def find(path: str) -> str | None:
    return (_folder(path) if os.path.isdir(path) else None) or _installer(path) if path else None


def list_maps(folder: str) -> list[str]:
    return []


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def notice() -> str:
    from . import lang
    return _read(NOTES.get(lang.current, NOTES["en"])).decode("utf-8").replace("\r\n", "\n")


def licence(installer: str) -> str:
    """the text of Sega in the installer, which is in Japanese"""
    from ctdata import convert
    with tempfile.TemporaryDirectory() as room:
        return convert.licence(installer, room)


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The installer, downloaded when it is not there yet. accept( text ) asks twice: before the download, and with the licence in the installer"""
    path = os.path.join(folder, DATA, FILE)
    asked = os.path.join(folder, DATA, "licence.txt")
    whole = os.path.isfile(path) and os.path.getsize(path) == SIZE and demo._checksum(path, cancelled) == SHA256
    if whole and os.path.isfile(asked):
        return path
    if not whole:
        if not accept(notice()):
            raise Cancelled()
        os.makedirs(os.path.dirname(path), exist_ok=True)
        demo._download(path, progress, line, cancelled, (URL,), SIZE, SHA256)
    try:
        text = licence(path)
    except (ValueError, KeyError, struct.error, zlib.error) as e:
        raise DataError(tr("The game data in {} is damaged.", path)) from e
    if not accept(text):
        raise Cancelled()
    with open(asked, "w", encoding="utf-8") as f:
        f.write(text)
    progress(1, tr("Done"))
    return path


def _convert(source: str, unpacked, converted) -> dict[str, bytes]:
    from ctdata import convert
    try:
        with tempfile.TemporaryDirectory() as room:
            media = source if os.path.isdir(source) else convert.unpack(source, room, unpacked)

            def read(name):
                with open(os.path.join(media, name), "rb") as f:
                    return f.read()
            pool = concurrent.futures.ProcessPoolExecutor(max(1, min(os.cpu_count() or 1, 8)), multiprocessing.get_context("spawn"))
            try:
                return convert.convert(read, pool=pool, progress=converted)
            finally:
                pool.shutdown(cancel_futures=True)
    except FileNotFoundError as e:
        raise DataError(tr("A file of the demo is missing: {}", os.path.basename(str(e.filename)))) from e
    except (KeyError, ValueError, IndexError, struct.error, zlib.error) as e:
        raise DataError(tr("The game data in {} is damaged.", source)) from e


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: the installer, its folder, or the unpacked demo; "" downloads it and asks accept( text )"""
    start = 0.0
    if not source:
        start = .4
        source = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    found = find(source)
    if not found:
        raise DataError(tr("There is no demo of Crazy Taxi 3 in this folder."))
    os.makedirs(target, exist_ok=True)

    def step(a, b, text):
        def report(done, total=1):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        return report
    middle = start if os.path.isdir(found) else start + .25 * (.9 - start)
    files = _convert(found, lambda part: step(start, middle, tr("Unpacking the demo"))(part), lambda part: step(middle, .9, tr("Converting textures, models and sounds"))(part))
    files["NOTICE.TXT"] = _read("NOTICE.TXT")
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")
    base = os.path.join(target, "CrazyTaxi3Demo")
    formats = [f for f in FORMATS if f in formats]
    made = []
    for n, fmt in enumerate(formats):
        part = .1 / len(formats)
        report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
        if fmt == "gdi":
            made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "CT3_DEMO", NOTE))
        elif fmt == "cdi":
            made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "CT3_DEMO"))
        else:
            made += image.write_cd_tracks(base, files, boot, ip_bin, report, "CT3_DEMO")
    progress(1, tr("Done"))
    return made
