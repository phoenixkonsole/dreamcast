"""PSPonDC, the PSP emulator in psp/, with any number of programs of the player.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

Takes homebrew as it lies on a memory stick (folders with an EBOOT.PBP), discs as ISO or CSO, unpacked discs
(PSP_GAME/SYSDIR), all of it also inside ZIP files, one or a folder full of them. On the disc every program is a
folder Gnnn with its files under their own names, and GAMES.LST has "folder|program|title" for the menu.

Programs from shops are encrypted. They are named and left out: nothing in here or in the emulator decrypts them.
"""

from __future__ import annotations

import os
import re
import shutil
import struct
import tempfile
import zipfile
import zlib
from typing import NamedTuple

from . import image
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "PSPonDC"
FOLDER = os.path.join(RESOURCES, "psp")
NOTE = b"PSP programs for Dreamcast. Do not distribute programs without permission of their authors.\r\n"
IMAGES = (".iso", ".cso")
MOST = 300                                      # programs in the menu, see psp/sys/main.c
LONGEST = 63                                    # letters of the path of the program
ELF, LOCKED = b"\x7fELF", b"~PSP"
SYSDIR = "psp_game/sysdir/"
FONTS = ["LTN%d.PGF" % n for n in range(16)] + ["JPN0.PGF", "KR0.PGF"]      # as they are called in the firmware


class Place:
    """files of a folder, a ZIP file or the image of a disc, under names with /"""

    def __init__(self, path: str):
        self.path, self.names = path, {}        # name -> size

    def read(self, name: str, at: int = 0, size: int | None = None) -> bytes:
        raise NotImplementedError

    def copy(self, name: str, target: str):
        """writes the file to target"""
        with open(target, "wb") as f:
            at, size = 0, self.names[name]
            while at < size:
                part = self.read(name, at, min(1 << 20, size - at))
                if not part:
                    raise DataError(tr("{} cannot be read completely.", os.path.basename(self.path)))
                f.write(part)
                at += len(part)


class Folder(Place):
    def __init__(self, path: str):
        super().__init__(path)
        for folder, folders, names in os.walk(path):
            folders.sort()
            for n in sorted(names):
                full = os.path.join(folder, n)
                if os.path.isfile(full):
                    self.names[os.path.relpath(full, path).replace(os.sep, "/")] = os.path.getsize(full)

    def read(self, name, at=0, size=None):
        with open(os.path.join(self.path, name), "rb") as f:
            f.seek(at)
            return f.read(-1 if size is None else size)


class Single(Folder):
    """a PBP under another name, without the files beside it"""

    def __init__(self, path: str):
        Place.__init__(self, os.path.dirname(os.path.abspath(path)))
        self.names[os.path.basename(path)] = os.path.getsize(path)


class Zip(Place):
    def __init__(self, path: str):
        super().__init__(path)
        with zipfile.ZipFile(path) as z:
            for i in z.infolist():
                if not i.is_dir() and ".." not in i.filename.split("/") and not i.filename.startswith("/") and not i.flag_bits & 1:
                    self.names[i.filename] = i.file_size

    def read(self, name, at=0, size=None):
        with zipfile.ZipFile(self.path) as z, z.open(name) as f:
            f.seek(at)
            return f.read(-1 if size is None else size)

    def copy(self, name, target):
        with zipfile.ZipFile(self.path) as z, z.open(name) as f, open(target, "wb") as out:
            shutil.copyfileobj(f, out, 1 << 20)


class Disc(Place):
    """an image with sectors of 2048 bytes, as it is or packed as CSO"""

    def __init__(self, path: str):
        super().__init__(path)
        self.index, self.where = None, {}
        with open(path, "rb") as f:
            head = f.read(24)
            if head[:4] == b"CISO":
                total, self.block, _, self.shift = struct.unpack("<QIBB", head[8:22])
                if not 512 <= self.block <= 1 << 20 or total > 4 << 30:
                    raise ValueError("no CSO")
                n = total // self.block + 1
                raw = f.read(n * 4)
                self.index = struct.unpack("<%dI" % n, raw)
        volume = self._bytes(16 * 2048, 2048)
        if volume[1:6] != b"CD001":
            raise ValueError("no ISO 9660")
        self._folder(*struct.unpack_from("<I4xI", volume, 156 + 2), "", 0)

    def _bytes(self, at: int, size: int) -> bytes:
        with open(self.path, "rb") as f:
            if self.index is None:
                f.seek(at)
                return f.read(size)
            out, first = [], at // self.block
            for b in range(first, min((at + size - 1) // self.block + 1, len(self.index) - 1)):
                here, after = self.index[b], self.index[b + 1]
                f.seek((here & 0x7FFFFFFF) << self.shift)
                data = f.read(((after & 0x7FFFFFFF) - (here & 0x7FFFFFFF)) << self.shift)
                out.append(data[:self.block] if here >> 31 else zlib.decompressobj(-15).decompress(data, self.block))
            return b"".join(out)[at - first * self.block:][:size]

    def _folder(self, lba: int, size: int, path: str, depth: int):
        data, at = self._bytes(lba * 2048, min(size, 1 << 22)), 0
        while at < len(data) and depth < 16:
            n = data[at]
            if n < 34:                          # the rest of this sector is empty
                at = (at // 2048 + 1) * 2048
                continue
            start, length = struct.unpack_from("<I4xI", data, at + 2)
            name = data[at + 33:at + 33 + data[at + 32]]
            if name not in (b"\0", b"\1"):
                name = path + name.decode("latin-1").split(";")[0].rstrip(".")
                if data[at + 25] & 2:
                    self._folder(start, length, name + "/", depth + 1)
                else:
                    self.names[name], self.where[name] = length, start
            at += n

    def read(self, name, at=0, size=None):
        left = self.names[name] - at
        return self._bytes(self.where[name] * 2048 + at, left if size is None else min(size, left)) if left > 0 else b""


class Game(NamedTuple):
    place: Place
    folder: str                                 # in there, with / at the end, or ""
    program: str                                # below the folder
    title: str
    locked: bool


def _sfo(data: bytes, wanted: str = "TITLE") -> str:
    """a text of PARAM.SFO"""
    try:
        magic, _, keys, values, n = struct.unpack_from("<4sIIII", data)
        for i in range(n if magic == b"\0PSF" else 0):
            key, _, length, _, at = struct.unpack_from("<HHIII", data, 20 + i * 16)
            if data[keys + key:].split(b"\0", 1)[0] == wanted.encode():
                return data[values + at:values + at + length].split(b"\0", 1)[0].decode("utf-8", "replace")
    except struct.error:
        pass
    return ""


def _title(text: str, other: str) -> str:
    """the title as the letters of the console can show it, or the name of the folder or file"""
    for t in (text, other):
        t = re.sub(r"[_\s]+", " ", t.replace("™", "").replace("®", "").replace("’", "'")).strip()
        t = re.sub(r"[\x00-\x1f|]", "/", t).encode("latin-1", "replace").decode("latin-1")
        if t and t.count("?") * 3 <= len(t):
            return t[:47]
    return "?"


def _program(place: Place, name: str) -> tuple[bytes, str]:
    """the first bytes of the program, and its title when it is a PBP"""
    head = place.read(name, 0, 40)
    if head[:4] != b"\0PBP" or len(head) < 40:
        return head[:4], ""
    at = struct.unpack("<8I", head[8:])
    return place.read(name, at[6], 4), _sfo(place.read(name, at[0], min(max(at[1] - at[0], 0), 65536)))


def _games(place: Place) -> list[Game]:
    found, taken = [], []
    lower = {n.lower(): n for n in place.names}
    outer = os.path.splitext(os.path.basename(os.path.abspath(place.path)))[0]
    for name in sorted(place.names, key=lambda n: (n.count("/"), n.lower())):
        low = name.lower()
        folder = low[:low.rfind("/") + 1]
        if low.endswith(SYSDIR + "eboot.bin") or low.endswith(SYSDIR + "boot.bin"):
            folder = low[:low.rindex(SYSDIR)]
            if any(folder.startswith(t) for t in taken):
                continue
            best = locked = None
            for n in ("boot.bin", "eboot.bin"):            # the first one is often there without encryption, or empty
                real = lower.get(folder + SYSDIR + n)
                kind = place.read(real, 0, 4) if real else b""
                best, locked = (real, locked) if kind == ELF and not best else (best, locked or kind == LOCKED)
            sfo = lower.get(folder + "psp_game/param.sfo")
            title = _sfo(place.read(sfo, 0, 65536)) if sfo else ""
            real = best or name
        elif low.endswith("/eboot.pbp") or low == "eboot.pbp":
            if any(folder.startswith(t) for t in taken):
                continue
            real, (kind, title) = name, _program(place, name)
            best, locked = kind == ELF, kind == LOCKED
        else:
            continue
        if best or locked:                      # the second folder for the firmware 1.50 has no program
            taken.append(folder)
            inner = real[:len(folder)].rstrip("/").split("/")[-1]
            found.append(Game(place, real[:len(folder)], real[len(folder):], _title(title, inner or outer), not best))
    return found


def _open(path: str) -> list[Game]:
    low = path.lower()
    try:
        if low.endswith(".zip"):
            return _games(Zip(path)) if zipfile.is_zipfile(path) else []
        if low.endswith(IMAGES):
            return _games(Disc(path))
        if low.endswith(".pbp"):                # under another name, as downloads have
            place = Single(path)
            name, = place.names
            kind, title = _program(place, name)
            if kind in (ELF, LOCKED):
                return [Game(place, "", name, _title(title, os.path.splitext(name)[0]), kind == LOCKED)]
    except (OSError, ValueError, struct.error, zlib.error, zipfile.BadZipFile, RuntimeError, NotImplementedError):
        pass                                    # not readable, or of another console
    return []


def games(source: str) -> list[Game]:
    """the programs in a file or in a folder with its folders, sorted by title; also those that are encrypted"""
    low = os.path.basename(source).lower()
    if os.path.isfile(source) and low == "eboot.pbp":
        found = [g for g in _games(Folder(os.path.dirname(os.path.abspath(source)))) if not g.folder]
    elif os.path.isfile(source):
        found = _open(source)
    elif os.path.isdir(source):
        place = Folder(source)
        found = _games(place)
        inside = [g.folder for g in found]
        for n in place.names:                   # archives of a program belong to it
            if n.lower().endswith(IMAGES + (".zip", ".pbp")) and n.lower().split("/")[-1] != "eboot.pbp" and not any(n.startswith(i) for i in inside):
                found += _open(os.path.join(source, n))
    else:
        found = []
    return sorted(found, key=lambda g: g.title.lower())


def find(path: str) -> str | None:
    """the path itself if there is a program in this file or folder"""
    return path if games(path) else None


def _shown(g: Game) -> str:
    return g.title.replace("/", "-")


def list_maps(folder: str) -> list[str]:
    """the player can choose programs"""
    return list(dict.fromkeys("PSP/" + _shown(g) for g in games(folder) if not g.locked))


def disc_name(chosen: list[Game]) -> str:
    """for the files of the image"""
    if len(chosen) == 1:
        name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", chosen[0].title).title())[:32]
        if name:
            return "PSPonDC" + name
    return "PSPonDC"


def own_fonts(folder: str) -> dict[str, str]:
    """the fonts of the firmware in a folder of the player, name on the disc -> file"""
    found = {}
    for place, folders, names in os.walk(folder):
        folders.sort()
        for n in sorted(names):
            path = os.path.join(place, n)
            if n.upper() in FONTS and n.upper() not in found:
                with open(path, "rb") as f:
                    if f.read(8)[4:] == b"PGF0":
                        found[n.upper()] = path
    return found


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, fonts: str = "") -> list[str]:
    """Makes the images and returns them. source: an EBOOT.PBP, an ISO, CSO or ZIP file, or a folder.
    fonts: a folder with fonts of the player's own PSP, which take the place of the free ones"""
    chosen = games(source) if source else []
    if not chosen:
        raise DataError(tr("No program for the PSP was found here. It can be a folder with an EBOOT.PBP, an ISO, CSO or ZIP file, or a folder with such."))
    for g in chosen:
        if g.locked:
            line(tr("{} is encrypted and is left out.", g.title))
    chosen = [g for g in chosen if not g.locked]
    if not chosen:
        raise DataError(tr("These programs are encrypted, like all from shops. Only programs without encryption run: homebrew, and some demos."))
    if maps:
        chosen = [g for g in chosen if any(_shown(g) == m.split("/", 1)[-1] for m in maps)]
        if not chosen:
            raise DataError(tr("None of the chosen games is in the folder."))
    if len(chosen) > MOST:
        line(tr("The menu has room for {} games: the others are left out.", MOST))
        chosen = chosen[:MOST]
    letters = own_fonts(fonts) if fonts else {}
    if fonts and not letters:
        raise DataError(tr("No fonts of the PSP were found in this folder. They are called ltn0.pgf to ltn15.pgf, jpn0.pgf and kr0.pgf."))
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="psp-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, names = {}, []
        for i, g in enumerate(chosen):
            step(.3 * i / len(chosen), tr("Reading {}", g.title))
            if len(g.program) > LONGEST:
                line(tr("{} is left out: {}.", g.title, tr("the path of its program is too long")))
                continue
            name = "G%03d" % (i + 1)
            for n in g.place.names:
                rest = n[len(g.folder):]
                if not n.startswith(g.folder) or rest.lower().startswith(SYSDIR + "update/"):      # firmware, which is not needed
                    continue
                if isinstance(g.place, Folder):
                    files[name + "/" + rest] = os.path.join(g.place.path, n)
                else:
                    step(.3 * i / len(chosen), tr("Reading {}", g.title))
                    files[name + "/" + rest] = os.path.join(work, str(len(files)))
                    g.place.copy(n, files[name + "/" + rest])
            names.append("%s|%s|%s\n" % (name, g.program, g.title))
            line(tr("PSP program: {}", g.title))
        if not names:
            raise DataError(tr("None of the chosen games is in the folder."))
        files["GAMES.LST"] = "".join(names).encode("latin-1")
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            program = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        files["LICENCE.TXT"] = os.path.join(FOLDER, "LICENCE.TXT")
        for n in os.listdir(os.path.join(FOLDER, "FONT")):      # for programs that want those of the firmware; see psp/font
            files["FONT/" + n] = os.path.join(FOLDER, "FONT", n)
        for n, path in letters.items():
            files["FONT/" + n] = path
        if letters:
            line(tr("Fonts of your PSP: {}", ", ".join(n.lower() for n in letters)))
        base, made = os.path.join(target, disc_name(chosen)), []
        formats = [f for f in FORMATS if f in formats]
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(.3 + .7 * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "PSPONDC", NOTE))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "PSPONDC"))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "PSPONDC")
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
