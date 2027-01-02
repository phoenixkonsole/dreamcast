"""The PlayStation emulator in playstation/, with any number of discs and programs of the player.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

Takes images of PlayStation discs (CUE with BIN or WAV files, CCD with IMG, a single ISO, BIN or IMG file),
homebrew programs (PS-X EXE, also inside ZIP files), or a folder with such files. Everything goes on one
Dreamcast disc: PS1.DAT holds the data tracks one after the other, PS1.TOC says what is where (see
playstation/sys/disc.h), and music stays what it is, tracks of the Dreamcast disc. With several discs
there is a list at the start, and the discs of one game can be changed while it runs. A disc without a
game asks for a CD of the PlayStation when it has started.
"""

from __future__ import annotations

import os
import re
import shutil
import struct
import tempfile
import wave
import zipfile
from typing import NamedTuple

from . import image, saturn
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr
from .saturn import RAW, SYNC, USER, Track

NAME = "PlayStation"
FOLDER = os.path.join(RESOURCES, "playstation")
NOTE = b"PlayStation software for Dreamcast. Do not distribute games without permission of their authors.\r\n"
FREE_NOTE = b"PlayStation emulator for Dreamcast. Free software: GPL, see LICENCE.TXT.\r\n"
SHEETS, IMAGES, PROGRAMS = (".cue", ".ccd"), (".iso", ".img", ".bin"), (".exe", ".psx", ".psexe", ".ps-exe")
MOST = 250                                      # see DISCS in playstation/sys/disc.h
MAGIC, LARGEST = b"PS-X EXE", 2 << 20
TRACKS = 99
SERIAL = re.compile(r"\b([A-Z]{4})[_-](\d{3})\.?(\d{2})")
PART = re.compile(r"[\s_]*[\(\[]?\b(?:disc|disk|cd)[\s_]*(\d)(?:\s*of\s*\d)?\b[\)\]]?", re.I)
BLOCK = 1024


class Disc(NamedTuple):
    path: str
    member: str                                 # a program inside a ZIP file, or ""
    title: str
    tracks: list                                # [] for a program


def _title(name: str) -> str:
    """the name of the file, as the letters of the console can show it"""
    name = re.sub(r"[_\s]+", " ", os.path.splitext(os.path.basename(name.replace("\\", "/")))[0]).strip()
    return name.encode("latin-1", "replace").decode("latin-1")[:39] or "?"


def _sector(track: Track, n: int) -> bytes:
    """the 2048 bytes of a sector"""
    with open(track.path, "rb") as f:
        f.seek(track.offset + n * track.size + saturn._user(track))
        return f.read(USER)


def _single(path: str) -> list[Track]:
    with open(path, "rb") as f:
        head = f.read(RAW)
        f.seek(16 * 2336 + 8)
        odd = f.read(6)[1:] == b"CD001"
    size, mode = (RAW, head[15]) if head.startswith(SYNC) else (2336, 2) if odd else (USER, 1)
    return [Track(1, mode, path, 0, size, 150, os.path.getsize(path) // size)]


def read(path: str) -> list[Track]:
    """the tracks of the image; DataError when it is none of a PlayStation disc"""
    ext = os.path.splitext(path)[1].lower()
    try:
        tracks = {".cue": saturn._cue, ".ccd": saturn._ccd}.get(ext, _single)(path)
    except (KeyError, IndexError, ValueError, UnboundLocalError, wave.Error, EOFError):
        raise DataError(tr("{} cannot be read.", os.path.basename(path)))
    head = _sector(tracks[0], 16) if tracks and tracks[0].mode in (1, 2) and tracks[0].sectors > 16 else b""
    if head[1:6] != b"CD001" or not head[8:40].startswith(b"PLAYSTATION"):
        raise DataError(tr("{} is not the image of a PlayStation disc.", os.path.basename(path)))
    for t in tracks:
        if t.sectors < 1 or t.offset < 0:
            raise DataError(tr("{} is incomplete.", os.path.basename(t.path)))
    return tracks


def _program(head: bytes) -> bool:
    if head[:8] != MAGIC or len(head) < 0x34:
        return False
    start, address, size = struct.unpack("<I", head[16:20])[0], *struct.unpack("<II", head[24:32])
    return 0 < size <= LARGEST and address & 0x1FFFFFFF < LARGEST and start & 0x1FFFFFFF < LARGEST


def _look(path: str) -> list[Disc]:
    low, found = path.lower(), []
    try:
        if low.endswith(PROGRAMS):
            with open(path, "rb") as f:
                if _program(f.read(64)):
                    found.append(Disc(path, "", _title(path), []))
        elif low.endswith(".zip"):
            with zipfile.ZipFile(path) as z:
                for i in z.infolist():
                    if i.filename.lower().endswith(PROGRAMS) and 2048 < i.file_size <= LARGEST + USER:
                        with z.open(i) as f:
                            if _program(f.read(64)):
                                found.append(Disc(path, i.filename, _title(i.filename), []))
        else:
            found.append(Disc(path, "", _title(path), read(path)))
    except (DataError, OSError, zipfile.BadZipFile, RuntimeError, NotImplementedError):
        return []
    return found


def _files(source: str) -> list[str]:
    if os.path.isfile(source):
        return [source]
    endings = SHEETS + IMAGES + PROGRAMS + (".zip",)
    return [os.path.join(folder, n) for folder, _, names in os.walk(source) for n in names if n.lower().endswith(endings)]


def discs(source: str) -> list[Disc]:
    """what is in a file or in a folder with its folders, sorted by title"""
    if os.path.isfile(source) and source.lower().endswith(IMAGES):
        source = saturn._sheet(source)          # only the sheet knows of the music
    files, found, used = _files(source), [], set()
    # a sheet comes first: the files that belong to it are no discs of their own
    for f in sorted(files, key=lambda n: (not n.lower().endswith(SHEETS), n.lower())):
        if os.path.realpath(f) in used:
            continue
        for d in _look(f):
            found.append(d)
            used.update(os.path.realpath(t.path) for t in d.tracks)
    return sorted(found, key=lambda d: d.title.lower())


def find(path: str) -> str | None:
    """the path itself if there is a disc or program in this file or folder"""
    if not os.path.isdir(path):
        return path if os.path.isfile(path) and discs(path) else None
    return path if any(_look(f) for f in _files(path)) else None


def list_maps(folder: str) -> list[str]:
    """the player can choose"""
    return list(dict.fromkeys("PlayStation/" + d.title.replace("/", "-") for d in discs(folder)))


def _both(n: int, form: str = "I") -> bytes:
    return struct.pack("<" + form, n) + struct.pack(">" + form, n)


def wrap(program: bytes) -> bytes:
    """a program as a small disc: an ISO 9660 image with SYSTEM.CNF and MAIN.EXE"""
    size = struct.unpack("<I", program[28:32])[0]
    body = program[USER:USER + size].ljust((size + USER - 1) // USER * USER, b"\0")
    program = program[:28] + struct.pack("<I", len(body)) + program[32:USER].ljust(USER - 32, b"\0") + body
    config = b"BOOT = cdrom:\\MAIN.EXE;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFF00\r\n"
    stack = struct.unpack("<I", program[48:52])[0]
    if stack:
        config = config.replace(b"801FFF00", b"%08X" % stack)

    def record(name: bytes, at: int, length: int, folder=False) -> bytes:
        r = b"\0" + _both(at) + _both(length) + bytes([126, 1, 1, 0, 0, 0, 0, 2 if folder else 0, 0, 0]) + _both(1, "H") + bytes([len(name)]) + name
        r += bytes(len(name) % 2 == 0)
        return bytes([len(r) + 1]) + r
    root, first = 20, 21
    sectors = first + 1 + len(program) // USER
    table = struct.pack("<BBIH2s", 1, 0, root, 1, b"\0\0"), struct.pack(">BBIH2s", 1, 0, root, 1, b"\0\0")
    head = (b"\x01CD001\x01\0" + b"PLAYSTATION".ljust(32) + b"PROGRAM".ljust(32) + bytes(8) + _both(sectors) + bytes(32) + _both(1, "H") + _both(1, "H")
            + _both(USER, "H") + _both(10) + struct.pack("<II", 18, 0) + struct.pack(">II", 19, 0) + record(b"\0", root, USER, True) + b" " * 623
            + (b"0" * 16 + b"\0") * 4 + b"\x01\0")
    folder = record(b"\0", root, USER, True) + record(b"\x01", root, USER, True) + record(b"MAIN.EXE;1", first + 1, len(program)) + record(b"SYSTEM.CNF;1", first, len(config))
    parts = [head, b"\xffCD001\x01", table[0], table[1], folder, config]
    return bytes(16 * USER) + b"".join(p.ljust(USER, b"\0") for p in parts) + program


def _serial(track: Track) -> str:
    """the product number, from the name of the program in SYSTEM.CNF"""
    head = _sector(track, 16)
    at, size = struct.unpack("<I", head[158:162])[0], struct.unpack("<I", head[166:170])[0]
    for s in range(min((size + USER - 1) // USER, 16)):
        data, i = _sector(track, at + s), 0
        while i < len(data) and data[i]:
            if data[i + 33:i + 33 + data[i + 32]].split(b";")[0].upper() == b"SYSTEM.CNF":
                m = SERIAL.search(_sector(track, struct.unpack("<I", data[i + 2:i + 6])[0]).decode("latin-1").upper())
                return f"{m[1]}-{m[2]}{m[3]}" if m else ""
            i += data[i]
    return ""


def _pal(track: Track, serial: str) -> bool:
    return b"Euro pe" in _sector(track, 4) or (len(serial) > 2 and serial[2] == "E")


def _copy(d: Disc, out, step) -> tuple[int, int, list, int]:
    """the data tracks of a disc. Returns the size of its sectors, their number, the tracks and the end of the disc"""
    data = [t for t in d.tracks if t.mode]
    size = USER if any(t.size == USER for t in data) or saturn._plain(data, lambda: step(0)) else 2336
    whole, done, entries = sum(t.sectors for t in data), 0, []
    for t in d.tracks:
        if not t.mode:
            entries.append([t.number, 0, 0, t.fad - 150, t.sectors, 0])
            continue
        entries.append([t.number, t.mode, 0, t.fad - 150, t.sectors, done])
        at = saturn._user(t) if size == USER else (0 if t.size == 2336 else 16)
        with open(t.path, "rb") as f:
            f.seek(t.offset)
            left = t.sectors
            while left:
                n = min(left, BLOCK)
                block = f.read(n * t.size)
                if len(block) < n * t.size:
                    raise DataError(tr("{} is incomplete.", os.path.basename(t.path)))
                out.write(block if t.size == size else b"".join(block[i + at:i + at + size] for i in range(0, len(block), t.size)))
                left -= n
                done += n
                step(done / whole)
    last = d.tracks[-1]
    return size, done, entries, last.fad - 150 + last.sectors


def convert(games: list[Disc], folder: str, step=lambda part: None, line=lambda text: None, most=TRACKS - 5):
    """Writes PS1.DAT. Returns the blocks of PS1.TOC for each disc and the music"""
    blocks, music, groups = [], [], {}
    names = [PART.sub("", d.title).strip().lower() for d in games]
    with open(os.path.join(folder, "PS1.DAT"), "wb") as out:
        for n, d in enumerate(games):
            step(n / len(games))
            at, serial, pal = out.tell() // USER, "", False
            if d.tracks:
                size, sectors, entries, end = _copy(d, out, lambda part: step((n + part) / len(games)))
                serial = _serial(d.tracks[0])
                pal = _pal(d.tracks[0], serial)
                songs = [t for t in d.tracks if not t.mode]
                if len(music) + len(songs) > most:
                    line(tr("There is no room for the music tracks of {}.", d.title))
                else:
                    for e in entries:
                        if not e[1]:
                            e[2] = len(music) + 1       # see native()
                            t = songs.pop(0)
                            music.append((t.path, t.offset, t.sectors))
            else:
                if d.member:
                    with zipfile.ZipFile(d.path) as z:
                        program = z.read(d.member)
                else:
                    with open(d.path, "rb") as f:
                        program = f.read()
                pal = b"Europe" in program[0x4C:0x100]
                data = wrap(program)
                out.write(data)
                size, sectors = USER, len(data) // USER
                end, entries = sectors + 150, [[1, 2, 0, 0, sectors, 0]]
            out.write(bytes(-out.tell() % USER))
            group = groups.setdefault(names[n], len(groups) + 1) if PART.search(d.title) and names.count(names[n]) > 1 else 0
            blocks.append((d.title, serial, at, sectors, end, size, pal, group, entries))
            line(tr("PlayStation disc: {}", d.title) if d.tracks else tr("PlayStation program: {}", d.title))
    return blocks, music


def toc(blocks, first: int) -> bytes:
    """PS1.TOC for a disc whose first track with music has this number"""
    out = [struct.pack("<4sHH40s", b"PSD1", len(blocks), 0, b"").ljust(USER, b"\0")]
    for title, serial, at, sectors, end, size, pal, group, entries in blocks:
        b = struct.pack("<40s12sIIIHBBI", title.encode("latin-1", "replace")[:39], serial.encode()[:11], at, sectors, end, size, len(entries), pal, group)
        for number, mode, native, lba, length, start in entries:
            b += struct.pack("<BBBBIII", number, mode, native + first - 1 if native else 0, 0, lba, length, start)
        out.append(b.ljust(USER, b"\0"))
    return b"".join(out)


def disc_name(games: list[Disc]) -> str:
    """for the files of the image"""
    if not games:
        return "PlayStationEmulator"
    names = {PART.sub("", re.sub(r"\(.*?\)|\[.*?\]", "", PART.sub("", d.title))).strip() for d in games}
    name = re.sub(r"[^A-Za-z0-9]+", "", names.pop().title())[:32] if len(names) == 1 else ""
    return "PlayStation" + name


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: an image, a program or a folder; "" makes the disc without a game"""
    games = discs(source) if source else []
    if source and not games:
        raise DataError(tr("Nothing for the PlayStation was found here. It can be CUE with BIN, CCD with IMG, an ISO file, a program (PS-X EXE), or a folder with such files."))
    if games and maps:
        games = [d for d in games if any(d.title.replace("/", "-") == m.split("/", 1)[-1] for m in maps)]
        if not games:
            raise DataError(tr("None of the chosen games is in the folder."))
    if len(games) > MOST:
        line(tr("The menu has room for {} games: the others are left out.", MOST))
        games = games[:MOST]
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="playstation-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, music, blocks = {}, [], []
        if games:
            text = tr("Reading the PlayStation software")
            step(0, text)
            blocks, music = convert(games, work, lambda part: step(.4 * part, text), line)
            files["PS1.DAT"] = os.path.join(work, "PS1.DAT")
            if music:
                line(tr("Music tracks: {}", len(music)))
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            program = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        files["LICENCE.TXT"] = os.path.join(FOLDER, "LICENCE.TXT")
        base = os.path.join(target, disc_name(games))
        formats, start, made = [f for f in FORMATS if f in formats], .4 if games else 0, []
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(start + (1 - start) * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            if games:                           # a GD-ROM has its music behind the data, a CD before
                files["PS1.TOC"] = toc(blocks, 4 if fmt == "gdi" else 1)
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "PLAYSTATION", NOTE if games else FREE_NOTE, music))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "PLAYSTATION", music))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "PLAYSTATION", music)
            except ValueError as e:
                if "too much data" not in str(e):
                    raise
                if fmt == formats[-1] and not made:
                    raise DataError(tr("This is too much for a CD-R. A GDI image has room for more, or choose fewer discs."))
                line(tr("This is too much for a CD-R. A GDI image has room for more, or choose fewer discs."))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
