"""The 3DO emulator in threedo/, with any number of discs of the player: homebrew, demo discs, own games.

Takes one disc image or a folder with images: .iso (2048 bytes a sector), .bin or .img with raw sectors of 2352 bytes,
.cue, also inside ZIP files. On the disc every game is a file GAMEnnn.3DO with 2048 bytes a sector, and GAMES.LST has
the titles for the menu. With one game the disc starts it at once. In the emulator discs are changed by a menu or by
opening the lid.
"""

from __future__ import annotations

import os
import re
import shutil
import tempfile
import zipfile
from typing import NamedTuple

from . import image
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "3DO"
FOLDER = os.path.join(RESOURCES, "threedo")
NOTE = b"3DO games for Dreamcast. Do not distribute games without permission of their authors.\r\n"
ENDINGS = (".iso", ".bin", ".img")
MOST = 200                                      # games in the menu, see threedo/sys/dc.h
SYNC = b"\0" + b"\xff" * 10 + b"\0"
LABEL = b"\x01ZZZZZ"                            # the volume header, at the start of the disc


class Disc(NamedTuple):
    path: str
    member: str                                 # inside a ZIP file, or ""
    title: str
    sectors: int
    size: int                                   # of a sector in the file
    skip: int                                   # bytes in front of its 2048


def layout(head: bytes) -> tuple[int, int] | None:
    """size of a sector and where its data begins, or None if this is no disc of the 3DO"""
    if head[:12] == SYNC:
        skip = 24 if head[15:16] == b"\x02" else 16
        return (2352, skip) if head[skip:skip + 6] == LABEL else None
    return (2048, 0) if head[:6] == LABEL else None


def _title(name: str) -> str:
    """the name of the file, as the letters of the console can show it"""
    name = re.sub(r"[_\s]+", " ", os.path.splitext(os.path.basename(name.replace("\\", "/")))[0]).strip()
    return name.replace("|", "/").encode("latin-1", "replace").decode("latin-1")[:40] or "?"


def _disc(head: bytes, size: int, path: str, member: str) -> list[Disc]:
    kind = layout(head)
    if not kind:
        return []
    skip, sectors = kind[1], size // kind[0]
    blocks = int.from_bytes(head[skip + 80:skip + 84], "big")          # what the volume header says; the rest is padding
    return [Disc(path, member, _title(member or path), min(sectors, blocks) if blocks else sectors, *kind)] if sectors else []


def _look(path: str) -> list[Disc]:
    low = path.lower()
    try:
        if low.endswith(ENDINGS):
            with open(path, "rb") as f:
                return _disc(f.read(256), os.path.getsize(path), path, "")
        if low.endswith(".zip") and zipfile.is_zipfile(path):
            found = []
            with zipfile.ZipFile(path) as z:
                for i in z.infolist():
                    if i.filename.lower().endswith(ENDINGS):
                        with z.open(i) as f:
                            found += _disc(f.read(256), i.file_size, path, i.filename)
            return found
    except (OSError, zipfile.BadZipFile, RuntimeError, NotImplementedError):
        pass                                    # not readable, or with a password
    return []


def _files(source: str):
    if os.path.isfile(source):
        if source.lower().endswith(".cue"):     # the first file it names
            with open(source, encoding="utf-8", errors="replace") as f:
                name = re.search(r'FILE\s+"([^"]+)"', f.read(65536))
            yield os.path.join(os.path.dirname(source), os.path.basename(name.group(1).replace("\\", "/"))) if name else source
        else:
            yield source
    for folder, folders, names in os.walk(source):
        folders.sort()
        for n in sorted(names):
            if n.lower().endswith(ENDINGS + (".zip",)):
                yield os.path.join(folder, n)


def find(path: str) -> str | None:
    """the path itself if there is a disc of the 3DO in this file or folder"""
    return path if any(_look(f) for f in _files(path)) else None


def discs(source: str) -> list[Disc]:
    """the games in a file or in a folder with its folders, sorted by title"""
    return sorted((d for f in _files(source) for d in _look(f)), key=lambda d: d.title.lower())


def list_maps(folder: str) -> list[str]:
    """the player can choose games"""
    return list(dict.fromkeys("3DO/" + d.title.replace("/", "-") for d in discs(folder)))


def convert(disc: Disc, target: str, step=lambda part: None):
    """writes the data of the sectors, without what a raw image has around them"""
    with (zipfile.ZipFile(disc.path).open(disc.member) if disc.member else open(disc.path, "rb")) as f, open(target, "wb") as out:
        left, at_once = disc.sectors, 1024
        while left:
            data = f.read(min(left, at_once) * disc.size)
            n = len(data) // disc.size
            if not n:
                raise DataError(tr("The image {} is incomplete.", disc.title))
            out.write(data[:n * 2048] if disc.size == 2048 else
                      b"".join(data[i + disc.skip:i + disc.skip + 2048] for i in range(0, n * disc.size, disc.size)))
            left -= n
            step(1 - left / disc.sectors)


def disc_name(games: list[Disc]) -> str:
    """for the files of the image"""
    if len(games) == 1:
        name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", games[0].title).title())[:32]
        if name:
            return "3DO_" + name
    return "3DO"


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: an image, a ZIP file or a folder"""
    games = discs(source) if source else []
    if not games:
        raise DataError(tr("No disc of the 3DO was found here. It can be an ISO, BIN or IMG file, a ZIP file, or a folder with such files."))
    if maps:
        games = [d for d in games if any(d.title.replace("/", "-") == m.split("/", 1)[-1] for m in maps)]
        if not games:
            raise DataError(tr("None of the chosen games is in the folder."))
    if len(games) > MOST:
        line(tr("The menu has room for {} games: the others are left out.", MOST))
        games = games[:MOST]
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="threedo-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, names = {}, []
        for i, disc in enumerate(games):
            name = "GAME%03d.3DO" % (i + 1)
            files[name] = os.path.join(work, name)
            convert(disc, files[name], lambda part, i=i, text=tr("Reading {}", disc.title): step(.3 * (i + part) / len(games), text))
            names.append("%s|%s\n" % (name, disc.title))
            line(tr("3DO game: {}", disc.title))
        files["GAMES.LST"] = "".join(names).encode("latin-1")
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            program = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        for name in ("BOOT.ROM", "KANJI.ROM", "LICENCE.TXT", "GPL2.TXT"):
            files[name] = os.path.join(FOLDER, name)
        base, made = os.path.join(target, disc_name(games)), []
        formats = [f for f in FORMATS if f in formats]
        too_large = tr("This is too large for a CD-R. A GDI image has room for more, or choose fewer games.")
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(.3 + .7 * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "3DO", NOTE))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "3DO"))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "3DO")
            except ValueError as e:
                if "too much data" not in str(e):
                    raise
                if fmt == formats[-1] and not made:
                    raise DataError(too_large)
                line(too_large)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
