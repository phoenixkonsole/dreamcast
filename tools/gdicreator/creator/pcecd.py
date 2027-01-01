"""The PC Engine CD emulator in pcecd/ with discs and HuCards of the player, or alone for the console's own CDs.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

Reads images of PC Engine and TurboGrafx CDs (CUE with BIN or WAV files, CCD with IMG, or a single ISO, BIN or IMG
file) and HuCards (.pce, .sgx, also inside ZIP files): one file, or a folder with any number of both. On the disc
the data tracks of a CD are one file, CDnnn.DAT, sectors of 2048 bytes, and music stays what it is: tracks of the
Dreamcast disc. CDnnn.TOC says what is where, see pcecd/sys/disc.h, and GAMES.LST has the titles for the menu. With
one game the disc starts it at once. No BIOS is needed. A disc without a game asks for a CD of the PC Engine.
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

NAME = "PC Engine CD"
FOLDER = os.path.join(RESOURCES, "pcecd")
NOTE = b"PC Engine games for Dreamcast. Do not distribute games without permission of their authors.\r\n"
FREE_NOTE = b"PC Engine CD emulator for Dreamcast. Free software: GPL, see LICENCE.TXT.\r\n"
MAGIC = b"PC Engine CD-ROM SYSTEM"
CARDS, SHEETS, DATA = (".pce", ".sgx"), (".cue", ".ccd"), (".iso", ".img", ".bin")
MOST = 200                                      # games in the menu, see pcecd/sys/main.c
LARGEST = 8 << 20                               # of a HuCard
BLOCK = 1024


class Game(NamedTuple):
    path: str
    member: str                                 # inside a ZIP file, or ""
    title: str
    kind: str                                   # H: HuCard, S: one for the SuperGrafx, C: CD


def _title(name: str) -> str:
    """the name of the file, as the letters of the console can show it"""
    name = re.sub(r"[_\s]+", " ", os.path.splitext(os.path.basename(name.replace("\\", "/")))[0]).strip()
    return name.replace("|", "/").encode("latin-1", "replace").decode("latin-1")[:40] or "?"


def _boot(tracks: list[saturn.Track]) -> bytes:
    """the sector that tells of a disc of the PC Engine: the second one of its first data track"""
    for t in tracks:
        if t.mode:
            with open(t.path, "rb") as f:
                f.seek(t.offset + t.size + saturn._user(t))
                return f.read(2048)
    return b""


def _single(path: str) -> list[saturn.Track]:
    with open(path, "rb") as f:
        head = f.read(16)
    size, mode = (saturn.RAW, head[15]) if head.startswith(saturn.SYNC) else (saturn.USER, 1)
    return [saturn.Track(2, mode, path, 0, size, 3590 + 150, os.path.getsize(path) // size)]      # the first track is music on these discs


def read(path: str) -> list[saturn.Track]:
    """the tracks of the image; DataError when it is none of a PC Engine disc"""
    if not path.lower().endswith(SHEETS):
        path = saturn._sheet(path)
    ext = os.path.splitext(path)[1].lower()
    try:
        tracks = {".cue": saturn._cue, ".ccd": saturn._ccd}.get(ext, _single)(path)
        good = _boot(tracks)[0x20:].startswith(MAGIC)
    except (KeyError, IndexError, ValueError, UnboundLocalError, wave.Error, EOFError):
        raise DataError(tr("{} cannot be read.", os.path.basename(path)))
    if not good:
        raise DataError(tr("{} is not the image of a PC Engine disc.", os.path.basename(path)))
    for t in tracks:
        if t.sectors < 1 or t.offset < 0:
            raise DataError(tr("{} is incomplete.", os.path.basename(t.path)))
    return tracks


def _files(source: str):
    if os.path.isfile(source):
        yield source
    for folder, folders, names in os.walk(source):
        folders.sort()
        for n in sorted(names):
            if n.lower().endswith(CARDS + SHEETS + DATA + (".zip",)):
                yield os.path.join(folder, n)


def _card(size: int) -> bool:
    return 0x2000 <= size <= LARGEST and size % 0x2000 in (0, 512)


def _super(path):                               # for the SuperGrafx: the file cannot tell, only its name
    return re.search(r"sgx|supergrafx", os.path.basename(path), re.I) is not None


def games(source: str) -> list[Game]:
    """the games in a file or in a folder with its folders, sorted by title"""
    found, taken = [], set()                    # taken: files that belong to a sheet
    paths = list(_files(source))
    for path in [p for p in paths if p.lower().endswith(SHEETS)] + [p for p in paths if p.lower().endswith(DATA)]:
        if os.path.realpath(path) in taken:
            continue
        try:
            tracks = read(path)
        except (DataError, OSError):
            continue
        files = {os.path.realpath(t.path) for t in tracks}
        if files & taken:                       # a second sheet for the same disc
            continue
        taken |= files
        found.append(Game(path, "", _title(path), "C"))
    for path in paths:
        low = path.lower()
        try:
            if low.endswith(CARDS):
                if _card(os.path.getsize(path)):
                    found.append(Game(path, "", _title(path), "S" if _super(low) else "H"))
            elif low.endswith(".zip") and zipfile.is_zipfile(path):
                with zipfile.ZipFile(path) as z:
                    found += [Game(path, i.filename, _title(i.filename), "S" if _super(i.filename) else "H")
                              for i in z.infolist() if i.filename.lower().endswith(CARDS) and _card(i.file_size)]
        except (OSError, zipfile.BadZipFile):
            continue
    return sorted(found, key=lambda g: g.title.lower())


def find(path: str) -> str | None:
    """the path itself if there is a game in this file or folder"""
    if os.path.isfile(path) and not path.lower().endswith(CARDS + SHEETS + DATA + (".zip",)):
        return None
    return path if (os.path.exists(path) and games(path)) else None


def list_maps(folder: str) -> list[str]:
    """the player can choose games"""
    return list(dict.fromkeys("PC Engine/" + g.title.replace("/", "-") for g in games(folder)))


def convert(path: str, stem: str, title: str, native: int, step=lambda part: None) -> tuple[bytes, list[saturn.Track]]:
    """Writes the data tracks to stem.DAT. Returns the index and the music; native: the first track of the disc for it"""
    tracks = read(path)
    boot = _boot(tracks)
    whole, done, entries, music = max(1, sum(t.sectors for t in tracks if t.mode)), 0, [], []
    with open(stem + ".DAT", "wb") as out:
        for t in tracks:
            if not t.mode:
                entries.append((t.number, 0, native + len(music), 0, t.fad - 150, t.sectors, 0))
                music.append(t)
                continue
            entries.append((t.number, 4, 0, 0, t.fad - 150, t.sectors, done))
            at, left = saturn._user(t), t.sectors
            with open(t.path, "rb") as f:
                f.seek(t.offset)
                while left:
                    n = min(left, BLOCK)
                    block = f.read(n * t.size)
                    if len(block) < n * t.size:
                        raise DataError(tr("{} is incomplete.", os.path.basename(t.path)))
                    out.write(block if t.size == 2048 else b"".join(block[i + at:i + at + 2048] for i in range(0, len(block), t.size)))
                    left -= n
                    done += n
                    step(done / whole)
    last, sgx = tracks[-1], _super(path)
    head = struct.pack("<4sBBHII64s16s", b"PCE1", len(tracks), sgx, 0, last.fad - 150 + last.sectors, done,
                       title.encode("latin-1", "replace")[:63], boot[0x6A:0x7A])
    return head + b"".join(struct.pack("<BBBBIII", *e) for e in entries), music


def disc_name(found: list[Game]) -> str:
    """for the files of the image"""
    if len(found) == 1:
        name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", found[0].title).title())[:32]
        if name:
            return "PCEngine" + name
    return "PCEngineGames" if found else "PCEngineCDEmulator"


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: an image, a HuCard, a ZIP file or a folder; "" makes the disc without a game"""
    found = games(source) if source else []
    if source and not found:
        raise DataError(tr("No game of the PC Engine was found here. It can be the image of a CD (CUE with BIN, CCD with IMG, or an ISO file), a HuCard ending in PCE or SGX, a ZIP file, or a folder with such files."))
    if maps:
        found = [g for g in found if any(g.title.replace("/", "-") == m.split("/", 1)[-1] for m in maps)]
        if not found:
            raise DataError(tr("None of the chosen games is in the folder."))
    if len(found) > MOST:
        line(tr("The menu has room for {} games: the others are left out.", MOST))
        found = found[:MOST]
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="pcecd-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, names, indexes, music = {}, [], {}, []
        for i, g in enumerate(found):
            text = tr("Reading {}", g.title)
            step(.4 * i / len(found), text)
            if g.kind == "C":
                name = "CD%03d" % (i + 1)
                index, tracks = convert(g.path, os.path.join(work, name), g.title, len(music) + 1,
                                        lambda part, i=i, text=text: step(.4 * (i + part) / len(found), text))
                if len(music) + len(tracks) > 94:
                    line(tr("{} is left out: a disc has room for 99 tracks.", g.title))
                    os.remove(os.path.join(work, name + ".DAT"))
                    continue
                indexes[name + ".TOC"], files[name + ".DAT"] = index, os.path.join(work, name + ".DAT")
                music += [(t.path, t.offset, t.sectors) for t in tracks]
                line(tr("CD: {}, music tracks: {}", g.title, len(tracks)))
            else:
                name = "GAME%03d.PCE" % (i + 1)
                if g.member:
                    with zipfile.ZipFile(g.path) as z:
                        files[name] = z.read(g.member)
                else:
                    files[name] = g.path
                line(tr("HuCard: {}", g.title))
            names.append("%s|%s|%s\n" % (g.kind, name, g.title))
        if found:
            files["GAMES.LST"] = "".join(names).encode("latin-1")
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            program = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        files["LICENCE.TXT"] = os.path.join(FOLDER, "LICENCE.TXT")
        base, made, start = os.path.join(target, disc_name(found)), [], .4 if found else 0
        formats = [f for f in FORMATS if f in formats]
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(start + (1 - start) * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            for name, index in indexes.items():  # a GD-ROM has its music behind the data, a CD before
                files[name] = native(index, 3 if fmt == "gdi" else 0)
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "PCENGINE", NOTE if found else FREE_NOTE, music))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "PCENGINE", music))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "PCENGINE", music)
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


def native(index: bytes, before: int) -> bytes:
    """the index for a disc that has so many other tracks before the music"""
    index = bytearray(index)
    for at in range(96, len(index), 16):
        if not index[at + 1] & 4:
            index[at + 2] += before
    return bytes(index)
