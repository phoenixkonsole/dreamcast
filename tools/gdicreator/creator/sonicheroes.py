"""Sonic Heroes, from its PC demo of 2004 or the own copy of the player.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the converter.

The program in resources/sonicheroes is written for this project and holds nothing of the game. The unchanged demo
comes from archive.org straight to the computer of the player; it is only read, never run.
"""

from __future__ import annotations

import concurrent.futures
import multiprocessing
import os
import shutil
import struct
import sys
import tempfile
import zipfile
import zlib

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path[:0] = [os.path.join(HERE, "..", "..", "..", *p) for p in (("sonicheroes", "tools"), ("racekit", "tools"))]

NAME = "Sonic Heroes"
FOLDER = os.path.join(RESOURCES, "sonicheroes")
NOTE = b"Viewer for files of the PC version of Sonic Heroes, for Dreamcast. Not by Sega. Do not distribute: contains game data.\r\n"
DATA = "SonicHeroesDemo"                # folder for what is downloaded
FILE, PROGRAM = "heroes_trial.zip", "heroes_trial.exe"
URL = "https://archive.org/download/heroes_trial/" + FILE
SIZE = 145862818
SHA256 = "1620aa3f28f5625aed40c0a56b615480e6425c42c6a34cf097f56409f5d443ae"
PROGRAM_SIZE = 162256416                # of the installer in it
MAGIC = b"SONICHEROESDAT\0\0"
NOTES = {"en": "NOTICE.TXT", "de": "HINWEIS.TXT"}
LANGUAGES = {"en": "e", "de": "g"}      # of menus and voices, where the game has them


def _is_game(path: str) -> bool:
    """the folder of an installed game: the demo keeps all in dvdroot.dat, the full version in the folder dvdroot"""
    packed = os.path.join(path, "dvdroot.dat")
    if os.path.isfile(packed):
        with open(packed, "rb") as f:
            return f.read(16) == MAGIC
    return any(os.path.isfile(os.path.join(path, "dvdroot", f"s{n:02d}.one")) for n in range(1, 30))


def _is_demo(path: str) -> bool:
    """only the known files: others may hold anything"""
    return path.lower().endswith((".exe", ".zip")) and os.path.isfile(path) and os.path.getsize(path) in (SIZE, PROGRAM_SIZE)


def find(path: str) -> str | None:
    if not path:
        return None
    if os.path.isfile(path):
        return path if _is_demo(path) else None
    if not os.path.isdir(path):
        return None
    inside = [os.path.join(path, f) for f in sorted(os.listdir(path))]
    return next((p for p in (path, *inside) if os.path.isdir(p) and _is_game(p)), None) or next(filter(_is_demo, inside), None)


def list_maps(folder: str) -> list[str]:
    """the levels of a full version; the demo has only one"""
    root = os.path.join(folder, "dvdroot")
    return [n for n in (f"s{i:02d}" for i in range(1, 100)) if os.path.isfile(os.path.join(root, n + ".one"))] if os.path.isdir(root) else []


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def notice() -> str:
    from . import lang
    return _read(NOTES.get(lang.current, NOTES["en"])).decode("utf-8").replace("\r\n", "\n")


def _unpack(path: str, folder: str) -> str:
    """the installer in the .zip, or itself"""
    if not path.lower().endswith(".zip"):
        return path
    with zipfile.ZipFile(path) as z:
        one = z.getinfo(PROGRAM)
        if one.file_size != PROGRAM_SIZE:
            raise ValueError(path)
        target = os.path.join(folder, PROGRAM)
        with z.open(one) as source, open(target, "wb") as out:
            shutil.copyfileobj(source, out, 1 << 20)
    return target


def licence(path: str) -> str:
    """the text of Sega in the installer"""
    from shdata import archive
    with tempfile.TemporaryDirectory() as room:
        return archive.licence(_unpack(path, room))


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The demo, downloaded when it is not there yet. accept( text ) asks twice: before the download, and with the licence in the installer"""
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
    except (ValueError, KeyError, zipfile.BadZipFile, zlib.error) as e:
        raise DataError(tr("The game data in {} is damaged.", path)) from e
    if not accept(text):
        raise Cancelled()
    with open(asked, "w", encoding="utf-8") as f:
        f.write(text)
    progress(1, tr("Done"))
    return path


def _convert(source: str, work: str, maps, progress, line) -> dict[str, str]:
    """name on the disc: file. They go to the disk one by one: a full version is too much for the memory"""
    from shdata import archive, convert, film
    from . import lang
    made = {}
    try:
        files = archive.Files(source if os.path.isdir(source) else _unpack(source, work))
        language = LANGUAGES.get(lang.current, "e")
        if film.found(set(files.names()), language) and not film.tool():
            line(tr("FFmpeg is not on this computer: the disc gets no films."))
        pool = concurrent.futures.ProcessPoolExecutor(max(1, min(os.cpu_count() or 1, 8)), multiprocessing.get_context("spawn"))
        try:
            for name, data in convert.convert(files, maps, pool, progress=progress, language=language):
                made[name] = os.path.join(work, name)
                with open(made[name], "wb") as f:
                    f.write(data)
        finally:
            pool.shutdown(cancel_futures=True)
    except (KeyError, ValueError, IndexError, struct.error, zlib.error, zipfile.BadZipFile) as e:
        raise DataError(tr("The game data in {} is damaged.", source)) from e
    return made


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: the demo as it was downloaded, or the folder of the game; "" downloads the demo and asks accept( text )"""
    start = 0.0
    if not source:
        start = .5
        source = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    found = find(source)
    if not found:
        raise DataError(tr("There is no Sonic Heroes for the PC in this folder, neither the demo nor the full version."))
    there = list_maps(found)
    chosen = [m.lower() for m in maps] if maps else None
    if chosen and there and set(chosen) - set(there):
        raise DataError(tr("There is no level {} in the game data.", ", ".join(sorted(set(chosen) - set(there)))))
    os.makedirs(target, exist_ok=True)

    def step(a, b, text):
        def report(done, total=1):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        return report
    work = tempfile.mkdtemp(prefix="sonicheroes-", dir=target)
    try:
        report = step(start, .9, tr("Converting textures, models and sounds"))
        report(0)
        files = _convert(found, work, chosen if there else None, report, line)
        files["NOTICE.TXT"] = os.path.join(FOLDER, "NOTICE.TXT")
        boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")
        base = os.path.join(target, "SonicHeroes")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            part = .1 / len(formats)
            report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "SONICHEROES", NOTE))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "SONICHEROES"))
                else:
                    made += image.write_cd_tracks(base, files, boot, ip_bin, report, "SONICHEROES")
            except ValueError as e:
                if "too much data" not in str(e):
                    raise
                if fmt == "gdi":
                    raise DataError(tr("This is too much for one disc. Take fewer titles.")) from None
                if fmt == formats[-1] and not made:
                    raise DataError(tr("This is too much for a CD-R. A GDI image has room for it.")) from None
                line(tr("This is too much for a CD-R. A GDI image has room for it."))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
