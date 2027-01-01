"""The Atari Jaguar emulator in jaguar/ with modules, programs and CDs of the player.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

Takes one file or a folder: modules and programs (.j64, .jag, .rom, .bin, .cof, .abs, also inside ZIP files) and
images of CDs (.cue, .cdi). On the disc every module or program is a file as it was, every CD a file .JCD, and
GAMES.LST has the titles for the menu. With one of them the disc starts it at once.

A CD of the Jaguar has only audio tracks, in two or more sessions; data is
stored as if it were music. So an image must know its sessions: CUE with
"REM SESSION" (as Redump and others write them) or CDI. On the Dreamcast
disc it is one file, NAME.JCD: 2048 bytes saying what is where, then the
sectors of 2352 bytes, see jaguar/sys/jag.h.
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
from .saturn import _beside, _content, _text

NAME = "Atari Jaguar"
FOLDER = os.path.join(RESOURCES, "jaguar")
NOTE = b"Atari Jaguar programs for Dreamcast. Do not distribute them without permission of their authors.\r\n"
ENDINGS = (".j64", ".jag", ".rom", ".bin", ".cof", ".abs")
IMAGES = (".cue", ".cdi")
MOST = 300                                      # in the menu, see GAMES in jaguar/sys/dc.h
LARGEST = (6 << 20) + 0x2000                    # what the memory of the Dreamcast has room for
RAW = 2352
GAP = 11400                                     # sectors from the end of a session to the first track of the next one
BLOCK = 512
MARK = b"ATARI APPROVED DATA HEADER ATRI "


class Track(NamedTuple):
    number: int
    session: int
    path: str
    offset: int             # in the file, of the first sector
    lba: int
    sectors: int


def _cue(path: str) -> list[Track]:
    session, disc, name, found = 1, None, None, []         # [number, session, file, first index, index 1, position on the disc]
    for line in _text(path).splitlines():
        words = re.findall(r'"[^"]*"|\S+', line)
        key = " ".join(words[:2]).upper() if words and words[0].upper() == "REM" else words[0].upper() if words else ""
        if key == "REM SESSION":
            session = int(words[2])
        elif key == "REM INDEX" and " ".join(words[3:5]).upper() == "DISC LBA":
            disc = int(words[5])
        elif key == "FILE":
            name = _beside(path, words[1].strip('"') if words[1][0] == '"' else " ".join(words[1:-1]))
        elif key == "TRACK":
            if words[2].upper() != "AUDIO" and not words[2].endswith("2352"):
                raise DataError(tr("{}: this kind of track is not known: {}", os.path.basename(path), words[2]))
            found.append([int(words[1]), session, name, None, None, disc])
            disc = None
        elif key == "INDEX" and found:
            m, s, f = map(int, words[-1].split(":"))
            at = (m * 60 + s) * 75 + f
            if found[-1][3] is None:
                found[-1][3] = at
            if int(words[1]) == 1:
                found[-1][4] = at
    found = [t for t in found if t[4] is not None]
    out, base, last = [], 0, None                          # base: position on the disc of sector 0 of the file
    for i, (number, session, name, first, index, disc) in enumerate(found):
        offset, length = _content(name)
        if last is None:
            base = -index
        elif name != last[2] or session != last[1]:
            base = out[-1].lba + out[-1].sectors + (GAP if session != last[1] else index - first) - index
        if disc is not None:
            base = disc - index
        after = found[i + 1] if i + 1 < len(found) and found[i + 1][2] == name else None
        end = after[3] if after else length // RAW
        out.append(Track(number, session, name, offset + index * RAW, base + index, end - index))
        last = (number, session, name)
    return out


def _cdi(path: str) -> list[Track]:
    """an image of DiscJuggler"""
    size = os.path.getsize(path)
    with open(path, "rb") as f:
        f.seek(size - 8)
        version, at = struct.unpack("<II", f.read(8))
        if version not in (0x80000004, 0x80000005, 0x80000006) or not 8 < at <= size:
            raise ValueError("no CDI")
        f.seek(size - at if version == 0x80000006 else at)
        head = f.read(min(1 << 20, size))
    at = 0

    def take(kind: str) -> int:
        nonlocal at
        value, = struct.unpack_from("<" + kind, head, at)
        at += struct.calcsize(kind)
        return value
    out, position, number = [], 0, 0
    for session in range(1, take("H") + 1):
        for _ in range(take("H")):
            if take("I"):
                at += 8
            at += 24
            name = take("B")
            at += name + 19
            if take("I") == 0x80000000:
                at += 8
            at += 2
            gap, sectors = take("I"), take("I")
            at += 6
            take("I")
            at += 12
            start, total = take("I"), take("I")
            at += 16
            kind = take("I")
            bytes_ = {0: 2048, 1: 2336, 2: 2352, 3: 2368, 4: 2448}.get(kind, RAW)
            at += 29
            if version != 0x80000004:
                at += 5
                if take("I") == 0xFFFFFFFF:
                    at += 78
            number += 1
            if bytes_ != RAW:
                raise DataError(tr("{}: this kind of track is not known: {}", os.path.basename(path), bytes_))
            out.append(Track(number, session, path, position + gap * RAW, start + gap - 150, sectors))          # its count begins with the first pause
            position += total * RAW
        at += 12 if version == 0x80000004 else 13
    return out


def read(path: str) -> list[Track]:
    """the tracks of the image; DataError when no Jaguar would start it"""
    name, ext = os.path.basename(path), os.path.splitext(path)[1].lower()
    try:
        tracks = {".cue": _cue, ".cdi": _cdi}[ext](path)
    except (KeyError, IndexError, ValueError, struct.error, EOFError):
        raise DataError(tr("{} cannot be read.", name))
    second = next((t for t in tracks if t.session == 2), None)
    if not second:
        raise DataError(tr("{} has no second session. An image of a Jaguar CD must be CUE with sessions, or CDI.", name))
    for t in tracks:
        if t.sectors < 1 or t.offset + t.sectors * RAW > os.path.getsize(t.path):
            raise DataError(tr("{} is incomplete.", name))
    with open(second.path, "rb") as f:
        f.seek(second.offset)
        head = f.read(32 * RAW)
    if MARK not in head and MARK not in swapped(head):
        raise DataError(tr("{} is not the image of a Jaguar CD.", name))
    return tracks


def swapped(data: bytes) -> bytes:
    out = bytearray(data)
    out[0::2], out[1::2] = data[1::2], data[0::2]
    return bytes(out)


def convert(path: str, target: str, step=lambda part: None) -> int:
    """Writes the JCD. Returns its size"""
    tracks = read(path)
    second = next(t for t in tracks if t.session == 2)
    with open(second.path, "rb") as f:                     # some images have the two bytes of all words exchanged
        f.seek(second.offset)
        turned = MARK in f.read(32 * RAW)
    last, at, table = tracks[-1], 0, b""
    for t in tracks:
        table += struct.pack("<BBHIII", t.number, t.session, 0, t.lba, t.sectors, at)
        at += t.sectors
    head = struct.pack("<4sIII", b"JCD1", len(tracks), last.lba + last.sectors, 0) + table
    done = 0
    with open(target, "wb") as out:
        out.write(head.ljust(2048, b"\0"))
        for t in tracks:
            with open(t.path, "rb") as f:
                f.seek(t.offset)
                left = t.sectors
                while left:
                    n = min(left, BLOCK)
                    block = f.read(n * RAW)
                    out.write(swapped(block) if turned else block)
                    left -= n
                    done += n
                    step(done / at)
    return 2048 + at * RAW


class Item(NamedTuple):
    path: str
    member: str                                 # inside a ZIP file, or ""
    title: str
    size: int
    cd: bool


def _title(name: str) -> str:
    """the name of the file, as the letters of the console can show it"""
    name = re.sub(r"[_\s]+", " ", os.path.splitext(os.path.basename(name.replace("\\", "/")))[0]).strip()
    return name.replace("|", "/").encode("latin-1", "replace").decode("latin-1")[:40] or "?"


def program(name: str, size: int, head: bytes) -> int:
    """2: a module or program of the Jaguar, 1: may be one without a header, 0: not. head: the first 9 KB"""
    ext = os.path.splitext(name)[1].lower()
    if not 64 <= size <= LARGEST:
        return 0

    def long(at: int) -> int:
        return int.from_bytes(head[at:at + 4], "big")
    if size >= 0x2000 and (long(0x400) == 0x04040404 or (long(0x2400) == 0x04040404 and size > 0x2600)):
        return 2                                # a module: how the console reads it, the start behind it
    if head[:2] == b"\x60\x1b" and long(0x16) < 0xA00000 and 0 < long(2) + long(6) <= size:
        return 2                                # ABS
    if head[:2] == b"\x60\x1a" and (head[0x1C:0x20] == b"JAGR" or long(2) + long(6) <= size) and ext != ".rom":
        return 2                                # with a loader's header, or as for the ST
    if head[:2] == b"\x01\x50" and long(0x24) < 0xA00000:
        return 2                                # COFF
    if ext in (".j64", ".jag"):
        return 2 if any(head) else 0
    if ext == ".rom":
        return 2 if 0x800000 <= long(0x404) < 0x800000 + size and size >= 0x2000 else 0
    return 1 if ext in (".bin", ".cof", ".abs") and size <= 2 << 20 and any(head[:64]) else 0


def _look(path: str) -> list[tuple[int, Item]]:
    low, found = path.lower(), []
    try:
        if low.endswith(ENDINGS):
            size = os.path.getsize(path)
            with open(path, "rb") as f:
                found.append((program(path, size, f.read(0x2408)), Item(path, "", _title(path), size, False)))
        elif low.endswith(IMAGES):
            tracks = read(path)
            found.append((2, Item(path, "", _title(path), 2048 + RAW * sum(t.sectors for t in tracks), True)))
        elif low.endswith(".zip") and zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as z:
                for i in z.infolist():
                    if i.filename.lower().endswith(ENDINGS) and i.file_size <= LARGEST:
                        with z.open(i) as f:
                            found.append((program(i.filename, i.file_size, f.read(0x2408)), Item(path, i.filename, _title(i.filename), i.file_size, False)))
    except (OSError, zipfile.BadZipFile, RuntimeError, NotImplementedError, DataError):
        return []                               # not readable, with a password, or the CD of something else
    return [f for f in found if f[0]]


def _files(source: str):
    if os.path.isfile(source):
        yield source
    for folder, folders, names in os.walk(source):
        folders.sort()
        parts = set()                           # what belongs to an image is no program
        for n in names:
            if n.lower().endswith(".cue"):
                try:
                    parts |= {os.path.basename(m.strip('"')).lower() for m in re.findall(r'(?im)^\s*FILE\s+("[^"]*"|\S+)', _text(os.path.join(folder, n)))}
                except (OSError, DataError):
                    pass
        for n in sorted(names):
            if n.lower().endswith(ENDINGS + IMAGES + (".zip",)) and n.lower() not in parts:
                yield os.path.join(folder, n)


def find(path: str) -> str | None:
    """the path itself if something in this file or folder is certainly for the Jaguar"""
    return path if any(sure == 2 for f in _files(path) for sure, _ in _look(f)) else None


def items(source: str) -> list[Item]:
    """modules, programs and CDs in a file or in a folder with its folders, sorted by title"""
    return sorted((i for f in _files(source) for _, i in _look(f)), key=lambda i: i.title.lower())


def list_maps(folder: str) -> list[str]:
    """the player can choose games"""
    return list(dict.fromkeys("Jaguar/" + i.title.replace("/", "-") for i in items(folder)))


def disc_name(games: list[Item]) -> str:
    """for the files of the image"""
    name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", games[0].title).title())[:32] if len(games) == 1 else ""
    return "Jaguar" + name


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: a module, a program, the image of a CD, a ZIP file or a folder"""
    if source and os.path.isfile(source) and source.lower().endswith(IMAGES):
        read(source)                            # tells what is wrong with it
    games = items(source) if source else []
    if not games:
        raise DataError(tr("Nothing for the Jaguar was found here. It can be a file ending in J64, JAG, ROM, BIN, COF or ABS, a CD as CUE or CDI, a ZIP file, or a folder with such files."))
    if maps:
        games = [g for g in games if any(g.title.replace("/", "-") == m.split("/", 1)[-1] for m in maps)]
        if not games:
            raise DataError(tr("None of the chosen games is in the folder."))
    if len(games) > MOST:
        line(tr("The menu has room for {} games: the others are left out.", MOST))
        games = games[:MOST]
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="jaguar-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, names = {}, []
        for i, g in enumerate(games):
            step(.4 * i / len(games), tr("Reading {}", g.title))
            name = "GAME%03d.%s" % (i + 1, "JCD" if g.cd else os.path.splitext(g.member or g.path)[1][1:].upper())
            if g.cd:
                files[name] = os.path.join(work, name)
                convert(g.path, files[name], lambda part, i=i, g=g: step(.4 * (i + part) / len(games), tr("Reading {}", g.title)))
                line(tr("Jaguar CD: {}", g.title))
            else:
                files[name] = g.path
                if g.member:
                    files[name] = os.path.join(work, name)
                    with zipfile.ZipFile(g.path) as z, open(files[name], "wb") as f:
                        f.write(z.read(g.member))
                line(tr("Jaguar program: {}", g.title))
            names.append("%s|%s\n" % (name, g.title))
        files["GAMES.LST"] = "".join(names).encode("latin-1")
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            boot = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        files["LICENCE.TXT"] = os.path.join(FOLDER, "LICENCE.TXT")
        base, made = os.path.join(target, disc_name(games)), []
        formats = [f for f in FORMATS if f in formats]
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(.4 + .6 * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "JAGUAR", NOTE))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "JAGUAR"))
                else:
                    made += image.write_cd_tracks(base, files, boot, ip_bin, report, "JAGUAR")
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
