"""The emulator of Mega Drive, Mega CD and 32X in megadrive/, with any number of games of the player.

(c) 2026 Pascal Papara. Licensed under the GPL v2 or later like the program.

Takes one file or a folder with cartridges (.md, .gen, .bin, .smd, .32x, also inside ZIP files) and images of
Mega CD discs (CUE with BIN or WAV, CCD with IMG, ISO). On the disc a cartridge is a file GAMEnnn.MD or
GAMEnnn.32X whose words are in the order of the Dreamcast. A disc is DISCnnn.DAT, the sectors of its data, and
DISCnnn.TOC, which says what is where, see CdDisc in megadrive/sys/cd.h; its music stays what it is: tracks of
the Dreamcast disc. GAMES.LST has the titles for the menu. With one game the disc starts it at once; discs can
be changed in the menu of the emulator. No BIOS and no firmware of the consoles is needed or taken.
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

import numpy as np

from . import image, saturn
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "Mega Drive"
FOLDER = os.path.join(RESOURCES, "megadrive")
NOTE = b"Mega Drive, Mega CD and 32X games for Dreamcast. Do not distribute games without permission of their authors.\r\n"
CARTS = (".md", ".gen", ".bin", ".smd", ".32x", ".68k", ".sgd")
SHEETS = (".cue", ".ccd")
DISCS = SHEETS + (".iso", ".img", ".bin")
MOST = 400                                      # games in the menu, see megadrive/sys/dc_main.c
LARGEST = 12 << 20
MD, CD, MARS = 0, 1, 2                          # bits, as in megadrive/sys/md.h
KINDS = {0: "MD", 1: "CD", 2: "32X", 3: "CD32X"}
DISC_HEADS = (b"SEGADISCSYSTEM", b"SEGABOOTDISC", b"SEGADISC", b"SEGADATADISC")


class Game(NamedTuple):
    path: str
    member: str                                 # inside a ZIP file, or ""
    title: str
    size: int
    kind: int


def _title(name: str) -> str:
    """the name of the file, as the letters of the console can show it"""
    name = re.sub(r"[_\s]+", " ", os.path.splitext(os.path.basename(name.replace("\\", "/")))[0]).strip()
    return name.replace("|", "/").encode("latin-1", "replace").decode("latin-1")[:40] or "?"


def _interleaved(name: str, size: int, head: bytes) -> bool:
    """an image of the copier Super Magic Drive"""
    return size % 16384 == 512 and (name.lower().endswith(".smd") or head[8:11] == b"\xaa\xbb\x06")


def _plain(data: bytes) -> bytes:
    """blocks of 16 KB, the odd bytes before the even ones"""
    blocks = np.frombuffer(data[512:], "u1").reshape(-1, 2, 8192)
    return np.stack((blocks[:, 1], blocks[:, 0]), 2).tobytes()


def cart_kind(name: str, size: int, head: bytes) -> int | None:
    """MD or MARS when this is a cartridge; head: its first 17 KB"""
    if not 512 <= size <= LARGEST:
        return None
    if _interleaved(name, size, head):
        head = _plain(head[:512 + 16384].ljust(512 + 16384, b"\0"))
    if b"MARS CHECK MODE" in head[0x3C0:0x3E0] or head[0x100:0x108] == b"SEGA 32X" or name.lower().endswith(".32x"):
        return MARS
    if b"SEGA" in head[0x100:0x110] or (name.lower().endswith((".md", ".gen", ".smd", ".sgd")) and head[0] == 0 and head[4] == 0):
        return MD
    return None


def _disc(path: str) -> list[saturn.Track]:
    """the tracks of the image; DataError when it is none of a Mega CD disc"""
    ending = os.path.splitext(path)[1].lower()
    try:
        tracks = {".cue": saturn._cue, ".ccd": saturn._ccd}.get(ending, saturn._single)(path)
    except (KeyError, IndexError, ValueError, UnboundLocalError, wave.Error, EOFError):
        raise DataError(tr("{} cannot be read.", os.path.basename(path)))
    if not saturn._boot(tracks).startswith(DISC_HEADS):
        raise DataError(tr("{} is not the image of a Mega CD disc.", os.path.basename(path)))
    for t in tracks:
        if t.sectors < 1 or t.offset < 0:
            raise DataError(tr("{} is incomplete.", os.path.basename(t.path)))
    return tracks


def _disc_game(path: str) -> Game | None:
    try:
        tracks = _disc(path)
    except (DataError, OSError):
        return None
    with open(tracks[0].path, "rb") as f:
        f.seek(tracks[0].offset + saturn._user(tracks[0]))
        head = f.read(0x200)
    mars = b"32X" in head[:0x20] or b"32X" in head[0x100:0x1A0]      # nothing official says so, but all of them do somewhere here
    return Game(path, "", _title(path), sum(t.sectors for t in tracks) * 2048, CD | (MARS if mars else 0))


def _look(path: str) -> list[Game]:
    low, found = path.lower(), []
    try:
        if low.endswith(DISCS):
            sheet = saturn._sheet(path) if not low.endswith(SHEETS) else path
            g = _disc_game(sheet)
            if g:
                return [g]
        if low.endswith(CARTS):
            with open(path, "rb") as f:
                kind = cart_kind(path, os.path.getsize(path), f.read(512 + 16384))
            if kind is not None:
                found.append(Game(path, "", _title(path), os.path.getsize(path), kind))
        elif low.endswith(".zip") and zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as z:
                for i in z.infolist():
                    if i.filename.lower().endswith(CARTS) and i.file_size <= LARGEST:
                        with z.open(i) as f:
                            kind = cart_kind(i.filename, i.file_size, f.read(512 + 16384))
                        if kind is not None:
                            found.append(Game(path, i.filename, _title(i.filename), i.file_size, kind))
    except (OSError, zipfile.BadZipFile, RuntimeError, NotImplementedError):
        return []                               # not readable, or with a password
    return found


def _files(source: str):
    if os.path.isfile(source):
        yield source
    for folder, folders, names in os.walk(source):
        folders.sort()
        for n in sorted(names, key=lambda n: (not n.lower().endswith(SHEETS), n)):
            if n.lower().endswith(CARTS + DISCS + (".zip",)):
                yield os.path.join(folder, n)


def find(path: str) -> str | None:
    """the path itself if there is a game in this file or folder"""
    return path if any(_look(f) for f in _files(path)) else None


def games(source: str) -> list[Game]:
    """the games in a file or in a folder with its folders, sorted by title; a disc counts once, not each of its files"""
    found, parts = {}, set()
    for f in _files(source):
        if os.path.realpath(f) in parts:
            continue
        for g in _look(f):
            found.setdefault((os.path.realpath(g.path), g.member), g)
            if g.kind & CD:
                parts.update(os.path.realpath(t.path) for t in _disc(g.path))
    return sorted(found.values(), key=lambda g: g.title.lower())


def _choice(g: Game) -> str:
    return KINDS[g.kind] + "/" + g.title.replace("/", "-")


def list_maps(folder: str) -> list[str]:
    """the player can choose games"""
    return list(dict.fromkeys(_choice(g) for g in games(folder)))


def convert_cart(game: Game, target: str):
    if game.member:
        with zipfile.ZipFile(game.path) as z:
            data = z.read(game.member)
    else:
        with open(game.path, "rb") as f:
            data = f.read(LARGEST + 1)
    if _interleaved(game.member or game.path, len(data), data[:16]):
        data = _plain(data)
    np.frombuffer(data + bytes(len(data) & 1), ">u2").astype("<u2").tofile(target)


def convert_disc(game: Game, dat: str, step=lambda part: None) -> tuple[list, int, list]:
    """Writes the sectors of data. Returns the tracks as (number, data, lba, sectors, first), the end of the disc and the music."""
    tracks, entries, music, done = _disc(game.path), [], [], 0
    whole = sum(t.sectors for t in tracks if t.mode)
    with open(dat, "wb") as out:
        for t in tracks:
            if not t.mode:
                entries.append((t.number, 0, t.fad - 150, t.sectors, 0))
                music.append((t.path, t.offset, t.sectors))
                continue
            entries.append((t.number, 1, t.fad - 150, t.sectors, done))
            at, left = saturn._user(t), t.sectors
            with open(t.path, "rb") as f:
                f.seek(t.offset)
                while left:
                    n = min(left, saturn.BLOCK)
                    block = f.read(n * t.size)
                    if len(block) < n * t.size:
                        raise DataError(tr("{} is incomplete.", os.path.basename(t.path)))
                    if t.size == 2048:
                        out.write(block)
                    else:
                        out.write(np.frombuffer(block, "u1").reshape(n, t.size)[:, at:at + 2048].tobytes())
                    left -= n
                    done += n
                    step(done / whole)
    return entries, tracks[-1].fad - 150 + tracks[-1].sectors, music


def toc(entries: list, end: int, first: int) -> bytes:
    """DISCnnn.TOC for a Dreamcast disc where the first music of this one has that number"""
    out = struct.pack("<4sII", b"MCD1", len(entries), end)
    for number, data, lba, sectors, place in entries:
        out += struct.pack("<BBxxIIIBxxx", number, data, lba, sectors, place, 0 if data else first)
        first += not data
    return out.ljust(2048, b"\0")


def disc_name(chosen: list[Game]) -> str:
    """for the files of the image"""
    if len(chosen) == 1:
        name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", chosen[0].title).title())[:32]
        if name:
            return "MegaDrive" + name
    return "MegaDrive"


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: a game, a ZIP file or a folder"""
    chosen = games(source) if source else []
    if not chosen:
        raise DataError(tr("No game of Mega Drive, Mega CD or 32X was found here. It can be a file ending in MD, GEN, BIN, SMD or 32X, a ZIP file, the image of a disc as CUE, CCD or ISO, or a folder with such files."))
    if maps:
        names = {m.split("/", 1)[-1] for m in maps if not m.startswith(tuple(k + "/" for k in KINDS.values()))}
        chosen = [g for g in chosen if _choice(g) in maps or _choice(g).split("/", 1)[1] in names]
        if not chosen:
            raise DataError(tr("None of the chosen games is in the folder."))
    if len(chosen) > MOST:
        line(tr("The menu has room for {} games: the others are left out.", MOST))
        chosen = chosen[:MOST]
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="megadrive-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, names, tocs, music = {}, [], [], []
        for i, g in enumerate(chosen):
            def reading(part, i=i, text=tr("Reading {}", g.title)):
                step(.3 * (i + part) / len(chosen), text)
            reading(0)
            if g.kind & CD:
                name = "DISC%03d" % (i + 1)
                files[name + ".DAT"] = os.path.join(work, name + ".DAT")
                entries, end, tracks = convert_disc(g, files[name + ".DAT"], reading)
                if len(music) + len(tracks) > 95:
                    raise DataError(tr("These discs have more than 95 tracks of music together. Choose fewer."))
                tocs.append((name + ".TOC", entries, end, len(music)))
                music += tracks
                name += ".TOC"
            else:
                name = "GAME%03d%s" % (i + 1, ".32X" if g.kind & MARS else ".MD")
                files[name] = os.path.join(work, name)
                convert_cart(g, files[name])
            names.append("%s|%s%s\n" % (name, g.title, "|x" if g.kind == CD | MARS else ""))
            line(tr("{} game: {}", KINDS[g.kind], g.title))
        files["GAMES.LST"] = "".join(names).encode("latin-1")
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            program = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        files["LICENCE.TXT"] = os.path.join(FOLDER, "LICENCE.TXT")
        base, made = os.path.join(target, disc_name(chosen)), []
        formats = [f for f in FORMATS if f in formats]
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(.3 + .7 * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            for name, entries, end, before in tocs:      # a GD-ROM has its music behind the data, a CD before
                files[name] = toc(entries, end, (4 if fmt == "gdi" else 1) + before)
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "MEGADRIVE", NOTE, music))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "MEGADRIVE", music))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "MEGADRIVE", music)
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
