"""Nintendon't, the N64 emulator in nintendont/, with any number of games of the player.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

Takes one ROM or a folder with ROMs (.z64, .n64, .v64, also inside ZIP files), in any of the three orders of
bytes. On the disc every game is a file GAMEnnn.N64 whose words are in the order of the Dreamcast, and GAMES.LST
has the titles for the menu. With one game the disc starts it at once.
"""

from __future__ import annotations

import os
import re
import shutil
import tempfile
import zipfile
from typing import NamedTuple

import numpy as np

from . import image
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "Nintendon't"
FOLDER = os.path.join(RESOURCES, "nintendont")
NOTE = b"N64 games for Dreamcast. Do not distribute games without permission of their authors.\r\n"
ENDINGS = (".z64", ".n64", ".v64", ".rom")
MOST = 200                                      # games in the menu, see nintendont/sys/main.c
LARGEST = 64 << 20
ORDERS = {b"\x80\x37\x12\x40": ">u4", b"\x40\x12\x37\x80": "<u4", b"\x37\x80\x40\x12": "swapped"}


class Rom(NamedTuple):
    path: str
    member: str                                 # inside a ZIP file, or ""
    title: str
    size: int


def order(head: bytes) -> str | None:
    """how the words of a ROM are stored; some homebrew has other timings in its first word"""
    if head[:4] in ORDERS:
        return ORDERS[head[:4]]
    if len(head) < 4:
        return None
    return ">u4" if head[0] == 0x80 and head[1] in (0x37, 0x27) else "<u4" if head[3] == 0x80 and head[2] in (0x37, 0x27) else \
        "swapped" if head[1] == 0x80 and head[0] in (0x37, 0x27) else None


def _title(name: str) -> str:
    """the name of the file, as the letters of the console can show it"""
    name = re.sub(r"[_\s]+", " ", os.path.splitext(os.path.basename(name.replace("\\", "/")))[0]).strip()
    return name.replace("|", "/").encode("latin-1", "replace").decode("latin-1")[:40] or "?"


def _look(path: str) -> list[Rom]:
    low, found = path.lower(), []
    try:
        if low.endswith(ENDINGS):
            with open(path, "rb") as f:
                if order(f.read(4)):
                    found.append(Rom(path, "", _title(path), os.path.getsize(path)))
        elif low.endswith(".zip") and zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as z:
                for i in z.infolist():
                    if i.filename.lower().endswith(ENDINGS) and 4096 <= i.file_size <= LARGEST:
                        with z.open(i) as f:
                            if order(f.read(4)):
                                found.append(Rom(path, i.filename, _title(i.filename), i.file_size))
    except (OSError, zipfile.BadZipFile, RuntimeError, NotImplementedError):
        return []                               # not readable, or with a password
    return [r for r in found if 4096 <= r.size <= LARGEST]


def _files(source: str):
    if os.path.isfile(source):
        yield source
    for folder, folders, names in os.walk(source):
        folders.sort()
        for n in sorted(names):
            if n.lower().endswith(ENDINGS + (".zip",)):
                yield os.path.join(folder, n)


def find(path: str) -> str | None:
    """the path itself if there is a game in this file or folder"""
    return path if any(_look(f) for f in _files(path)) else None


def roms(source: str) -> list[Rom]:
    """the games in a file or in a folder with its folders, sorted by title"""
    return sorted((r for f in _files(source) for r in _look(f)), key=lambda r: r.title.lower())


def list_maps(folder: str) -> list[str]:
    """the player can choose games"""
    return list(dict.fromkeys("N64/" + r.title.replace("/", "-") for r in roms(folder)))


def convert(rom: Rom, target: str):
    """writes the ROM with its words in the order of the Dreamcast"""
    if rom.member:
        with zipfile.ZipFile(rom.path) as z:
            data = z.read(rom.member)
    else:
        with open(rom.path, "rb") as f:
            data = f.read(LARGEST)
    kind = order(data[:4])
    data += bytes(-len(data) % 4)
    if kind == "swapped":
        words = np.frombuffer(np.frombuffer(data, "<u2").byteswap().tobytes(), ">u4")
    else:
        words = np.frombuffer(data, kind)
    words.astype("<u4").tofile(target)


def disc_name(games: list[Rom]) -> str:
    """for the files of the image"""
    if len(games) == 1:
        name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", games[0].title).title())[:32]
        if name:
            return "Nintendont" + name
    return "Nintendont"


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: a ROM, a ZIP file or a folder"""
    games = roms(source) if source else []
    if not games:
        raise DataError(tr("No game of the N64 was found here. It can be a file ending in Z64, N64 or V64, a ZIP file, or a folder with such files."))
    if maps:
        games = [r for r in games if any(r.title.replace("/", "-") == m.split("/", 1)[-1] for m in maps)]
        if not games:
            raise DataError(tr("None of the chosen games is in the folder."))
    if len(games) > MOST:
        line(tr("The menu has room for {} games: the others are left out.", MOST))
        games = games[:MOST]
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="nintendont-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, names = {}, []
        for i, rom in enumerate(games):
            step(.3 * i / len(games), tr("Reading {}", rom.title))
            name = "GAME%03d.N64" % (i + 1)
            files[name] = os.path.join(work, name)
            convert(rom, files[name])
            names.append("%s|%s\n" % (name, rom.title))
            line(tr("N64 game: {}", rom.title))
        files["GAMES.LST"] = "".join(names).encode("latin-1")
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            program = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        files["LICENCE.TXT"] = os.path.join(FOLDER, "LICENCE.TXT")
        base, made = os.path.join(target, disc_name(games)), []
        formats = [f for f in FORMATS if f in formats]
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(.3 + .7 * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "NINTENDONT", NOTE))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "NINTENDONT"))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "NINTENDONT")
            except ValueError as e:
                if "too much data" not in str(e):
                    raise
                if fmt == formats[-1] and not made:
                    raise DataError(tr("These games are too large for a CD-R. A GDI image has room for more, or choose fewer."))
                line(tr("These games are too large for a CD-R. A GDI image has room for more, or choose fewer."))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
