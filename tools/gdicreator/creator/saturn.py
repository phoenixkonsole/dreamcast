"""The Saturn emulator in saturn/ with a game of the player, or alone for the Saturn's own discs.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

Reads the image of a Saturn disc the player has made: CUE with its BIN or WAV
files, CCD with IMG, or a single ISO, BIN or IMG file. On the disc the data
track is one file, SATURN.DAT, sectors of 2048 bytes (or 2336 where the disc
uses other kinds of sectors), and music stays what it is: tracks of the
Dreamcast disc. SATURN.TOC says what is where, see saturn/sys/disc.h. A disc
without a game asks for a CD of the Saturn when it has started.
"""

from __future__ import annotations

import os
import re
import shutil
import struct
import tempfile
import wave
from typing import NamedTuple

from . import image
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "Saturn"
FOLDER = os.path.join(RESOURCES, "saturn")
NOTE = b"Saturn game for Dreamcast. Do not distribute: contains game data.\r\n"
FREE_NOTE = b"Saturn emulator for Dreamcast. Free software: GPL, see LICENCE.TXT.\r\n"
RAW, USER = 2352, 2048
HEAD, ENTRY = 144, 16                           # bytes in SATURN.TOC
SYNC = b"\0" + b"\xff" * 10 + b"\0"
MAGIC = b"SEGA SEGASATURN "
REGIONS = {"J": 1, "T": 2, "U": 4, "B": 5, "K": 6, "A": 10, "E": 12, "L": 13}
PAL = (10, 12, 13)
BLOCK = 1024                                    # sectors read at once


class Track(NamedTuple):
    number: int
    mode: int               # 0 music, 1, 2
    path: str
    offset: int             # in the file, of the first sector
    size: int               # of a sector in the file
    fad: int
    sectors: int


def _text(path: str) -> str:
    with open(path, "rb") as f:
        return f.read(1 << 20).decode("utf-8-sig", "replace")


def _beside(path: str, name: str) -> str:
    """a file the sheet names; names of other systems and other spellings are found as well"""
    folder, name = os.path.dirname(os.path.abspath(path)), name.replace("\\", "/").split("/")[-1]
    whole = os.path.join(folder, name)
    if os.path.isfile(whole):
        return whole
    for n in os.listdir(folder):
        if n.lower() == name.lower():
            return os.path.join(folder, n)
    data = [n for n in os.listdir(folder) if n.lower().endswith((".bin", ".img", ".iso"))]
    if len(data) == 1:                          # both files were renamed, only one can be meant
        return os.path.join(folder, data[0])
    raise DataError(tr("{} is missing, it belongs to {}.", name, os.path.basename(path)))


def _content(path: str) -> tuple[int, int]:
    """where the sectors start and how many bytes they have; WAVE files have a header"""
    if path.lower().endswith(".wav"):
        with open(path, "rb") as f:
            with wave.open(f) as w:
                if (w.getnchannels(), w.getsampwidth(), w.getframerate()) != (2, 2, 44100):
                    raise DataError(tr("{} is not music in CD quality.", os.path.basename(path)))
                size = w.getnframes() * 4
            f.seek(0)
            return f.read(4096).index(b"data") + 8, size
    return 0, os.path.getsize(path)


def _cue(path: str) -> list[Track]:
    late = 0                                    # a gap behind a track counts for the next one
    found, current, track = [], None, None      # [number, mode, sector size, file, index 1, start of the track in the file, pregap]
    for line in _text(path).splitlines():
        words = re.findall(r'"[^"]*"|\S+', line)
        key = words[0].upper() if words else ""
        if key == "FILE":
            if len(words) < 2 or words[-1].upper() not in ("BINARY", "WAVE"):
                raise DataError(tr("{}: this kind of file is not known: {}", os.path.basename(path), line.strip()))
            current = _beside(path, words[1].strip('"') if words[1][0] == '"' else " ".join(words[1:-1]))
        elif key == "TRACK":
            kind = words[2].upper()
            mode, _, size = kind.partition("/")
            if kind == "AUDIO":
                mode, size = 0, RAW
            elif mode in ("MODE1", "MODE2") and size in ("2048", "2336", "2352"):
                mode, size = int(mode[4]), int(size)
            else:
                raise DataError(tr("{}: this kind of track is not known: {}", os.path.basename(path), kind))
            track = [int(words[1]), mode, size, current, None, None, late]
            late = 0
            found.append(track)
        elif key in ("INDEX", "PREGAP", "POSTGAP") and track:
            m, s, f = map(int, words[-1].split(":"))
            at = (m * 60 + s) * 75 + f
            if key == "PREGAP":
                track[6] += at
            elif key == "POSTGAP":
                late = at
            else:
                if track[5] is None:
                    track[5] = at
                if int(words[1]) == 1:
                    track[4] = at
    found = [t for t in found if t[4] is not None and t[3]]
    out, base, done, last = [], 150, 0, None    # base: FAD of the start of the file
    for i, (number, mode, size, name, index, start, gap) in enumerate(found):
        if name != last:
            offset, length = _content(name)
            position, before, last = offset, 0, name      # sectors in one file can have different sizes
            base += done
            done = 0
        base += gap
        position += (index - before) * size if i and found[i - 1][3] == name and found[i - 1][2] == size else \
            (start - before) * (found[i - 1][2] if i and found[i - 1][3] == name else size) + (index - start) * size
        if i + 1 < len(found) and found[i + 1][3] == name:
            sectors = found[i + 1][5] - index
        else:
            sectors = (offset + length - position) // size
            done = index + sectors
        out.append(Track(number, mode, name, position, size, base + index, sectors))
        before = index
    return out


def _ccd(path: str) -> list[Track]:
    entries: dict[str, dict[str, int]] = {}
    section: dict[str, int] = {}
    for line in _text(path).splitlines():
        line = line.strip()
        if line.startswith("["):
            section = entries.setdefault(line.strip("[]").upper(), {})
        elif "=" in line:
            key, _, value = line.partition("=")
            try:
                section[key.strip().upper()] = int(value.strip(), 0)
            except ValueError:
                pass
    stem = os.path.splitext(os.path.basename(path))[0]
    img = _beside(path, stem + ".img")
    points = {e["POINT"]: e for k, e in entries.items() if k.startswith("ENTRY") and "POINT" in e and "PLBA" in e}
    numbers = sorted(p for p in points if 1 <= p <= 99)
    end = points[0xA2]["PLBA"] if 0xA2 in points else os.path.getsize(img) // RAW
    starts = [points[n]["PLBA"] for n in numbers] + [end]
    out = []
    for i, n in enumerate(numbers):
        mode = 0
        if points[n].get("CONTROL", 0) & 4:
            mode = entries.get(f"TRACK {n}", {}).get("MODE", 1) or 1
        out.append(Track(n, mode, img, starts[i] * RAW, RAW, starts[i] + 150, starts[i + 1] - starts[i]))
    return out


def _single(path: str) -> list[Track]:
    with open(path, "rb") as f:
        head = f.read(RAW)
    size, mode = USER, 1
    if head.startswith(SYNC):
        size, mode = RAW, head[15]
    elif head[8:24] == MAGIC:
        size, mode = 2336, 2
    return [Track(1, mode, path, 0, size, 150, os.path.getsize(path) // size)]


def _user(track: Track) -> int:
    """where the 2048 bytes of a sector start"""
    return {2048: 0, 2336: 8, 2352: 24 if track.mode == 2 else 16}[track.size]


def _boot(tracks: list[Track]) -> bytes:
    t = tracks[0] if tracks else None
    if not t or not t.mode or t.sectors < 16:
        return b""
    with open(t.path, "rb") as f:
        f.seek(t.offset + _user(t))
        return f.read(256)


def _sheet(path: str) -> str:
    """The CUE or CCD beside a file with data that belongs to it, else the file itself. Only the sheet knows of the music"""
    folder = os.path.dirname(os.path.abspath(path))
    for ending, reader in ((".cue", _cue), (".ccd", _ccd)):
        for n in sorted(os.listdir(folder)):
            if n.lower().endswith(ending):
                try:
                    tracks = reader(os.path.join(folder, n))
                    if tracks and os.path.samefile(tracks[0].path, path):
                        return os.path.join(folder, n)
                except (DataError, OSError, KeyError, IndexError, ValueError, UnboundLocalError, wave.Error, EOFError):
                    continue
    return path


def read(path: str) -> list[Track]:
    """the tracks of the image; DataError when it is none of a Saturn disc"""
    if not path.lower().endswith((".cue", ".ccd")):
        path = _sheet(path)
    ext = os.path.splitext(path)[1].lower()
    try:
        tracks = {".cue": _cue, ".ccd": _ccd}.get(ext, _single)(path)
    except (KeyError, IndexError, ValueError, UnboundLocalError, wave.Error, EOFError):
        raise DataError(tr("{} cannot be read.", os.path.basename(path)))
    if not _boot(tracks).startswith(MAGIC):
        raise DataError(tr("{} is not the image of a Saturn disc.", os.path.basename(path)))
    for t in tracks:
        if t.sectors < 1 or t.offset < 0:
            raise DataError(tr("{} is incomplete.", os.path.basename(t.path)))
    return tracks


def find(path: str) -> str | None:
    """the image itself, or the best one in a folder"""
    if os.path.isfile(path):
        names = [path]
    elif os.path.isdir(path):
        order = (".cue", ".ccd", ".iso", ".img", ".bin")
        names = [os.path.join(path, n) for n in sorted(os.listdir(path)) if n.lower().endswith(order)]
        names.sort(key=lambda n: order.index(os.path.splitext(n)[1].lower()))
    else:
        return None
    for n in names:
        try:
            read(n)
            return n
        except (DataError, OSError):
            continue
    return None


def list_maps(folder: str) -> list[str]:
    return []


def _region(boot: bytes) -> int:
    areas = [chr(c) for c in boot[0x40:0x4A] if chr(c) in REGIONS]
    for wanted in "JUE":
        if wanted in areas:
            return REGIONS[wanted]
    return REGIONS[areas[0]] if areas else 1


def title(boot: bytes) -> str:
    return re.sub(r"\s+", " ", boot[0x60:0xD0].decode("ascii", "replace")).strip()


def _plain(tracks: list[Track], step) -> bool:
    """2048 bytes of a sector are enough: no sector of the second form, no subheader a program could filter by"""
    for t in tracks:
        if t.mode != 2:
            continue
        with open(t.path, "rb") as f:
            f.seek(t.offset)
            for _ in range(0, t.sectors, BLOCK):
                step()
                block = f.read(t.size * BLOCK)
                at = 0 if t.size == 2336 else 16
                for i in range(0, len(block) - t.size + 1, t.size):
                    if block[i + at:i + at + 4] != b"\0\0\x08\0":
                        return False
    return True


def convert(path: str, folder: str, step=lambda part: None) -> tuple[dict[str, str], list[Track], bytes]:
    """Writes SATURN.DAT and SATURN.TOC. Returns the files, the music tracks and the head of the disc."""
    tracks = read(path)
    boot = _boot(tracks)
    data, music = [t for t in tracks if t.mode], [t for t in tracks if not t.mode]
    if any(t.size == USER for t in data):
        size = USER
    else:
        size = USER if _plain(data, lambda: step(0)) else 2336
    files = {n: os.path.join(folder, n) for n in ("SATURN.DAT", "SATURN.TOC")}
    whole, done, entries = sum(t.sectors for t in data), 0, []
    with open(files["SATURN.DAT"], "wb") as out:
        for t in tracks:
            if t.mode:
                entries.append((t.number, 0x41, t.mode, 0, t.fad, t.sectors, done))
                at = _user(t) if size == USER else (0 if t.size == 2336 else 16)
                with open(t.path, "rb") as f:
                    f.seek(t.offset)
                    left = t.sectors
                    while left:
                        n = min(left, BLOCK)
                        block = f.read(n * t.size)
                        if len(block) < n * t.size:
                            raise DataError(tr("{} is incomplete.", os.path.basename(t.path)))
                        if t.size == size:
                            out.write(block)
                        else:
                            out.write(b"".join(block[i + at:i + at + size] for i in range(0, len(block), t.size)))
                        left -= n
                        done += n
                        step(done / whole)
            else:
                entries.append((t.number, 0x01, 0, 0, t.fad, t.sectors, 0))      # see native()
    last = tracks[-1]
    head = struct.pack("<4sHBBII16s112s", b"SAT1", size, len(tracks), _region(boot), last.fad + last.sectors, whole,
                       boot[0x20:0x30], boot[0x60:0xD0])
    with open(files["SATURN.TOC"], "wb") as f:
        f.write(head + b"".join(struct.pack("<BBBBIII", *e) for e in entries))
    return files, music, boot


def native(toc: bytes, first: int) -> bytes:
    """SATURN.TOC for a disc whose first track with music has this number"""
    toc = bytearray(toc)
    for at in range(HEAD, len(toc), ENTRY):
        if toc[at + 1] == 0x01:
            toc[at + 3] = first
            first += 1
    return bytes(toc)


def disc_name(boot: bytes) -> str:
    """for the files of the image"""
    name = re.sub(r"[^A-Za-z0-9]+", "", title(boot).title())[:32]
    return "Saturn" + (name or re.sub(r"[^A-Za-z0-9]+", "", boot[0x20:0x2A].decode("ascii", "replace")))


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: image of a Saturn disc or its folder; "" makes the disc without a game"""
    path = find(source) if source else None
    if source and not path:
        raise DataError(tr("No image of a Saturn disc was found here. It can be CUE with BIN, CCD with IMG, or an ISO file."))
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="saturn-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, music, toc, base = {}, [], b"", "SaturnEmulator"
        if path:
            text = tr("Reading the Saturn disc")
            step(0, text)
            files, music, boot = convert(path, work, lambda part: step(.4 * part, text))
            music = [(t.path, t.offset, t.sectors) for t in music]
            with open(files["SATURN.TOC"], "rb") as f:
                toc = f.read()
            base = disc_name(boot)
            line(tr("Saturn disc: {}", title(boot)))
            if music:
                line(tr("Music tracks: {}", len(music)))
            else:
                line(tr("This image has no music tracks. If the game should have music, choose the CUE or CCD file with all files beside it."))
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            program = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        files["LICENCE.TXT"] = os.path.join(FOLDER, "LICENCE.TXT")
        base = os.path.join(target, base)
        formats, start = [f for f in FORMATS if f in formats], .4 if path else 0
        made = []
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(start + (1 - start) * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            if toc:                             # a GD-ROM has its music behind the data, a CD before
                files["SATURN.TOC"] = native(toc, 4 if fmt == "gdi" else 1)
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "SATURN", NOTE if path else FREE_NOTE, music))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "SATURN", music))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "SATURN", music)
            except ValueError as e:             # a Dreamcast CD holds a little less than one of the Saturn
                if "too much data" not in str(e):
                    raise
                if fmt == formats[-1] and not made:
                    raise DataError(tr("This game is too large for a CD-R. A GDI image has room for it."))
                line(tr("This game is too large for a CD-R. A GDI image has room for it."))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
