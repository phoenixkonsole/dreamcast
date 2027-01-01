"""The Nintendo DS emulator in nds/, with any number of games of the player.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

Takes one game or a folder with games (.nds, also inside ZIP files). On the disc every game is a file GAMEnnn.NDS,
and GAMES.LST has the titles for the menu. With one game the disc starts it at once.
"""

from __future__ import annotations

import os
import re
import shutil
import struct
import tempfile
import zipfile
from typing import NamedTuple

from . import image
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "Nintendo DS"
FOLDER = os.path.join(RESOURCES, "nds")
NOTE = b"Nintendo DS games for Dreamcast. Do not distribute games without permission of their authors.\r\n"
ENDINGS = (".nds", ".srl")
MOST = 200                                      # games in the menu, see nds/sys/main.c
LARGEST = 512 << 20


class Rom(NamedTuple):
    path: str
    member: str                                 # inside a ZIP file, or ""
    title: str
    size: int


def crc16(data: bytes) -> int:
    """the sum the console itself makes over the first 350 bytes"""
    c = 0xFFFF
    for b in data:
        c ^= b
        for _ in range(8):
            c = c >> 1 ^ (0xA001 if c & 1 else 0)
    return c


def playable(head: bytes, size: int) -> bool:
    """whether this is the beginning of a game: where its two programs are, and the sum of the header"""
    if len(head) < 0x160 or size < 0x200:
        return False
    at9, _, to9, n9, at7, _, to7, n7 = struct.unpack_from("<8I", head, 0x20)
    if not (0 < n9 <= 4 << 20 and 0 < n7 <= 4 << 20 and to9 >> 24 == 2 and to7 >> 24 in (2, 3) and at9 + n9 <= size and at7 + n7 <= size):
        return False
    return head[0x12] != 3 and crc16(head[:0x15E]) == struct.unpack_from("<H", head, 0x15E)[0]      # 3: only for the DSi


def _title(name: str) -> str:
    """the name of the file, as the letters of the console can show it"""
    name = re.sub(r"[_\s]+", " ", os.path.splitext(os.path.basename(name.replace("\\", "/")))[0]).strip()
    return name.replace("|", "/").encode("latin-1", "replace").decode("latin-1")[:40] or "?"


def _look(path: str) -> list[Rom]:
    low, found = path.lower(), []
    try:
        if low.endswith(ENDINGS):
            with open(path, "rb") as f:
                size = os.path.getsize(path)
                if size <= LARGEST and playable(f.read(0x200), size):
                    found.append(Rom(path, "", _title(path), size))
        elif low.endswith(".zip") and zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as z:
                for i in z.infolist():
                    if i.filename.lower().endswith(ENDINGS) and i.file_size <= LARGEST:
                        with z.open(i) as f:
                            if playable(f.read(0x200), i.file_size):
                                found.append(Rom(path, i.filename, _title(i.filename), i.file_size))
    except (OSError, zipfile.BadZipFile, RuntimeError, NotImplementedError):
        return []                               # not readable, or with a password
    return found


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
    return list(dict.fromkeys("NDS/" + r.title.replace("/", "-") for r in roms(folder)))


def convert(rom: Rom, target: str):
    """writes the game without the empty end that most cartridges have"""
    if rom.member:
        with zipfile.ZipFile(rom.path) as z:
            data = z.read(rom.member)
    else:
        with open(rom.path, "rb") as f:
            data = f.read(LARGEST)
    short = data.rstrip(b"\xFF")
    with open(target, "wb") as f:
        f.write(data[:max(0x200, min(len(data), (len(short) + 2048) & ~2047))])


def disc_name(games: list[Rom]) -> str:
    """for the files of the image"""
    if len(games) == 1:
        name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", games[0].title).title())[:32]
        if name:
            return "NintendoDS" + name
    return "NintendoDS"


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: a ROM, a ZIP file or a folder"""
    games = roms(source) if source else []
    if not games:
        raise DataError(tr("No game of the Nintendo DS was found here. It can be a file ending in NDS, a ZIP file, or a folder with such files."))
    if maps:
        games = [r for r in games if any(r.title.replace("/", "-") == m.split("/", 1)[-1] for m in maps)]
        if not games:
            raise DataError(tr("None of the chosen games is in the folder."))
    if len(games) > MOST:
        line(tr("The menu has room for {} games: the others are left out.", MOST))
        games = games[:MOST]
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="nds-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, names = {}, []
        for i, rom in enumerate(games):
            step(.3 * i / len(games), tr("Reading {}", rom.title))
            name = "GAME%03d.NDS" % (i + 1)
            files[name] = os.path.join(work, name)
            convert(rom, files[name])
            names.append("%s|%s\n" % (name, rom.title))
            line(tr("Nintendo DS game: {}", rom.title))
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
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "NINTENDODS", NOTE))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "NINTENDODS"))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "NINTENDODS")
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
