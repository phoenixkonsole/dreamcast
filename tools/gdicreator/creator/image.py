"""Dreamcast disc images: ISO 9660 file system, GDI and CDI.

(c) 2026 Pascal Papara. Licensed under the GPL v3.

GDI is the image of a GD-ROM, for emulators and optical drive emulators. A
GD-ROM cannot be burned: its data starts at sector 45000. The layout is the
one of GDIbuilder by Sappharad (https://github.com/Sappharad/GDIbuilder), but
no code of it is in here. CDI is a CD in two
sessions (MIL-CD), which a Dreamcast boots from a CD-R: four seconds of
silence, then the data at sector 11702 with a scrambled 1ST_READ.BIN.

The layout of the CDI descriptor follows mkdcdisc, MIT license, copyright (C)
2022-2026 Simulant and contributors (https://www.simulant.dev/). The
scrambling is Marcus Comstedt's, as in KallistiOS (utils/scramble).
"""

from __future__ import annotations

import hashlib
import os
import shutil
import struct
import time

import numpy as np

from .lang import tr

SECTOR = 2048
GD_START, GD_END = 45000, 549150        # high-density area of a GD-ROM
CD_START = 11702                        # second session after 302 audio sectors
CD_END = 359844 - 2                     # 80 minute CD-R; the drive adds run-out sectors
AUDIO_SECTORS = 302
INDEX = "DCFILES.IDX"                   # see scripts/disc_index.py


def _align(n: int) -> int:
    return (n + SECTOR - 1) // SECTOR


def path_hash(path: str) -> int:
    h = 0x811C9DC5
    for c in path.lower().encode("latin-1", "replace"):
        h = ((h ^ c) * 0x01000193) & 0xFFFFFFFF
    return h


# ------------------------------------------------------------------ ISO 9660

class _Dir:
    def __init__(self, name="", parent=None):
        self.name, self.parent = name, parent
        self.dirs: dict[str, _Dir] = {}
        self.files: dict[str, int] = {}     # name -> index into the contents
        self.lba = self.size = 0
        self.iso = b"\0"


def _both(fmt: str, v: int) -> bytes:
    return struct.pack("<" + fmt, v) + struct.pack(">" + fmt, v)


def _iso_names(names: list[str], is_dir: bool) -> dict[str, bytes]:
    """unique 8.3 names; the engine and KallistiOS use the long ones"""
    def clean(s):
        return "".join(c if c.isascii() and (c.isalnum() or c == "_") else "_" for c in s.upper())
    used: set[str] = set()
    out = {}
    for name in sorted(names, key=str.lower):
        stem, _, ext = name.rpartition(".") if "." in name and not is_dir else (name, "", "")
        stem, ext = clean(stem) or "_", clean(ext)[:3]
        short, n = stem[:8], 0
        while f"{short}.{ext}" in used:
            n += 1
            short = f"{stem[:7 - len(str(n))]}_{n}"
        used.add(f"{short}.{ext}")
        out[name] = short.encode() if is_dir else f"{short}.{ext};1".encode()
    return out


def _record(iso: bytes, lba: int, size: int, is_dir: bool, when: bytes, name: str | None, root: bool = False) -> bytes:
    # Rock Ridge: long name, and the mode that makes Linux show it
    extra = b"SP\x07\x01\xbe\xef\x00" if root else b""
    extra += b"PX\x24\x01" + _both("I", 0o40555 if is_dir else 0o100444) + _both("I", 1) + _both("I", 0) + _both("I", 0)
    if name is not None:
        long = name.encode("latin-1", "replace")
        extra += b"NM" + bytes((5 + len(long), 1, 0)) + long
    pad = b"\0" if len(iso) % 2 == 0 else b""
    length = 33 + len(iso) + len(pad) + len(extra)
    length += length % 2
    if length > 255:
        raise ValueError(f"file name too long for the disc: {name}")
    rec = bytes((length, 0)) + _both("I", lba) + _both("I", size) + when + bytes((2 if is_dir else 0, 0, 0)) \
        + _both("H", 1) + bytes((len(iso),)) + iso + pad + extra
    return rec.ljust(length, b"\0")


def _pack_records(records: list[bytes]) -> bytes:
    """a record must not cross a sector border"""
    out = bytearray()
    for r in records:
        left = SECTOR - len(out) % SECTOR
        if len(r) > left:
            out += bytes(left)
        out += r
    return bytes(out) + bytes(-len(out) % SECTOR)


def _digest(source) -> bytes:
    h = hashlib.sha1()
    if isinstance(source, bytes):
        h.update(source)
    else:
        with open(source, "rb") as f:
            while block := f.read(1 << 20):
                h.update(block)
    return h.digest()


class Iso:
    """files: path on the disc -> bytes or path of a file. Files with the same
    content (map segments share a lot) are stored once. last: name of the file
    behind all others; end: sector where the files end, right behind the
    directories without it."""

    def __init__(self, files: dict, base: int, label: str = "DOOM3_DC", ip_bin: bytes = b"", last: str = "", end: int = 0):
        self.base, self.label, self.ip_bin = base, label, ip_bin
        files = dict(files)
        with_index = bool(ip_bin)
        if with_index:
            files[INDEX] = bytes(8 + 12 * (len(files) + 1))
        sizes = {p: len(s) if isinstance(s, bytes) else os.path.getsize(s) for p, s in files.items()}
        same_size: dict[int, int] = {}
        for n in sizes.values():
            same_size[n] = same_size.get(n, 0) + 1
        self.contents: list[list] = []      # source, size, lba
        known: dict = {}
        self.root = _Dir()
        self.paths: list[tuple[str, int]] = []
        for path in sorted(files, key=lambda p: (p.count("/") > 0, p.lower())):
            size = sizes[path]
            key = (size, _digest(files[path])) if same_size[size] > 1 and path != INDEX else path
            if key not in known:
                known[key] = len(self.contents)
                self.contents.append([files[path], size, 0])
            d = self.root
            *folders, name = path.split("/")
            for f in folders:
                d = d.dirs.setdefault(f, _Dir(f, d))
            d.files[name] = known[key]
            self.paths.append((path, known[key]))
        self.order = sorted(range(len(self.contents)), key=lambda c: (last, c) in self.paths)
        self._layout(end)
        if with_index:
            entries = sorted((path_hash(p), self.contents[c][2], self.contents[c][1]) for p, c in self.paths)
            if len({e[0] for e in entries}) != len(entries):
                raise ValueError("two file names with the same hash")
            self.contents[known[INDEX]][0] = b"DCX1" + struct.pack("<I", len(entries)) \
                + b"".join(struct.pack("<III", *e) for e in entries)

    def _layout(self, end: int):
        self.dirs, level = [self.root], [self.root]
        while level:
            following = []
            for d in level:
                d.names = _iso_names(list(d.dirs), True)
                d.file_names = _iso_names(list(d.files), False)
                for name in sorted(d.dirs, key=lambda n: d.names[n]):
                    d.dirs[name].iso = d.names[name]
                    following.append(d.dirs[name])
            self.dirs += following
            level = following
        self.time = time.gmtime()
        self.when = bytes((self.time[0] - 1900, *self.time[1:6], 0))
        self.path_size = len(self._path_table("<"))
        lba = self.base + 18 + 2 * _align(self.path_size)
        for d in self.dirs:
            d.size = len(self._dir_data(d))     # does not depend on the sectors
            d.lba = lba
            lba += d.size // SECTOR
        self.head = lba - self.base             # sectors up to the first file
        self.body = sum(_align(c[1]) for c in self.contents)
        lba = max(lba, end - self.body)
        for c in map(self.contents.__getitem__, self.order):
            c[2] = lba
            lba += _align(c[1])
        self.sectors = lba - self.base

    def _path_table(self, order: str) -> bytes:
        number = {id(d): i + 1 for i, d in enumerate(self.dirs)}
        out = b""
        for d in self.dirs:
            out += bytes((len(d.iso), 0)) + struct.pack(order + "IH", d.lba, number[id(d.parent or d)]) + d.iso
            out += b"\0" * (len(d.iso) % 2)
        return out

    def _dir_data(self, d: _Dir) -> bytes:
        up = d.parent or d
        records = [_record(b"\0", d.lba, d.size, True, self.when, None, d is self.root),
                   _record(b"\1", up.lba, up.size, True, self.when, None)]
        children = [(d.names[n], n, s.lba, s.size, True) for n, s in d.dirs.items()]
        children += [(d.file_names[n], n, self.contents[c][2], self.contents[c][1], False) for n, c in d.files.items()]
        records += [_record(iso, lba, size, is_dir, self.when, name)
                    for iso, name, lba, size, is_dir in sorted(children)]
        return _pack_records(records)

    def _volume(self) -> bytes:
        date = time.strftime("%Y%m%d%H%M%S00", self.time).encode() + b"\0"
        never = b"0" * 16 + b"\0"
        text = lambda s, n: s.encode("ascii").ljust(n)[:n]
        table = self.base + 18
        v = b"\1CD001\1\0" + text("", 32) + text(self.label, 32) + bytes(8) + _both("I", self.sectors) + bytes(32)
        v += _both("H", 1) + _both("H", 1) + _both("H", SECTOR) + _both("I", self.path_size)
        v += struct.pack("<II", table, 0) + struct.pack(">II", table + _align(self.path_size), 0)
        r = self.root
        v += bytes((34, 0)) + _both("I", r.lba) + _both("I", r.size) + self.when + b"\2\0\0" + _both("H", 1) + b"\1\0"
        v += text("", 128) + text("", 128) + text("", 128) + text("DOOM 3 DREAMCAST IMAGE CREATOR", 128)
        v += text("", 37 * 3) + date + date + never + never + b"\1\0"
        return v.ljust(SECTOR, b"\0")

    def write(self, f, progress=None):
        """progress( sectors written, all sectors ) after every block"""
        self.write_head(f)
        self.write_files(f, progress)

    def write_head(self, f):
        head = self.ip_bin.ljust(16 * SECTOR, b"\0")
        if len(head) != 16 * SECTOR:
            raise ValueError("IP.BIN has the wrong size")
        f.write(head + self._volume() + b"\xffCD001\1".ljust(SECTOR, b"\0"))
        for order in "<>":
            t = self._path_table(order)
            f.write(t + bytes(-len(t) % SECTOR))
        for d in self.dirs:
            f.write(self._dir_data(d))

    def write_files(self, f, progress=None):
        for source, size, lba in map(self.contents.__getitem__, self.order):
            left = size
            if isinstance(source, bytes):
                f.write(source)
                left = 0
            else:
                with open(source, "rb") as src:
                    while left > 0:
                        block = src.read(min(left, 1 << 22))
                        if not block:
                            raise OSError(f"{source} changed while it was read")
                        f.write(block)
                        left -= len(block)
                        if progress:
                            progress(lba - self.base + (size - left) // SECTOR, self.sectors)
            f.write(bytes(-size % SECTOR))
            if progress:
                progress(lba - self.base + _align(size), self.sectors)


# ------------------------------------------------------------------ scramble

def scramble(data: bytes) -> bytes:
    """order of the 32 byte slices of 1ST_READ.BIN on a CD"""
    seed = len(data) & 0xFFFF
    out = []
    pos, left, chunk = 0, len(data), 2048 * 1024
    while chunk >= 32:
        while left >= chunk:
            n = chunk // 32
            order = list(range(n))
            sequence = []
            for i in range(n - 1, -1, -1):
                seed = (seed * 2109 + 9273) & 0x7FFF
                x = (((seed + 0xC000) & 0xFFFF) * i) >> 16
                order[i], order[x] = order[x], order[i]
                sequence.append(order[i])
            slices = np.frombuffer(data, np.uint8, chunk, pos).reshape(n, 32)
            out.append(slices[sequence].tobytes())
            pos += chunk
            left -= chunk
        chunk >>= 1
    return b"".join(out) + data[pos:]


# ------------------------------------------------------------- CD-ROM sectors

def _tables():
    edc = np.zeros(256, np.uint32)
    forward, back = np.zeros(256, np.uint8), np.zeros(256, np.uint8)
    for i in range(256):
        e = i
        for _ in range(8):
            e = (e >> 1) ^ (0xD8018001 if e & 1 else 0)
        edc[i] = e
        j = (i << 1) ^ (0x11D if i & 0x80 else 0)
        forward[i] = j
        back[i ^ j] = i
    return edc, forward, back


EDC, ECC_F, ECC_B = _tables()


def _edc(block: np.ndarray) -> np.ndarray:
    e = np.zeros(len(block), np.uint32)
    for column in block.T:
        e = (e >> 8) ^ EDC[(e ^ column) & 0xFF]
    return e.astype("<u4").view(np.uint8).reshape(-1, 4)


def _parity(data: np.ndarray, major: int, minor: int, step: int, inc: int) -> np.ndarray:
    size = major * minor
    index = (np.arange(major) >> 1) * step + (np.arange(major) & 1)
    a = np.zeros((len(data), major), np.uint8)
    b = np.zeros_like(a)
    for _ in range(minor):
        v = data[:, index]
        index = (index + inc) % size
        a ^= v
        b ^= v
        a = ECC_F[a]
    a = ECC_B[ECC_F[a] ^ b]
    return np.concatenate((a, a ^ b), axis=1)


def xa_sectors(data: bytes) -> bytes:
    """mode 2 form 1 sectors from the subheader on (2336 bytes each)"""
    user = np.frombuffer(data, np.uint8).reshape(-1, SECTOR)
    s = np.zeros((len(user), 4 + 2336), np.uint8)       # with the header, which counts as zero here
    s[:, 6] = s[:, 10] = 9                              # data, end of record
    s[:, 12:12 + SECTOR] = user
    columns = np.asfortranarray(s[:, 4:12 + SECTOR])    # read column by column
    s[:, 2060:2064] = _edc(columns)
    s[:, 2064:2236] = _parity(s, 86, 24, 2, 86)
    s[:, 2236:2340] = _parity(s, 52, 43, 86, 88)
    return s[:, 4:].tobytes()


def _gap_sector() -> bytes:
    s = np.zeros((1, 2336), np.uint8)
    s[0, 2] = s[0, 6] = 0x20                            # form 2, empty
    s[0, 2332:] = _edc(s[:, :2332])[0]
    return s.tobytes()


# --------------------------------------------------------------------- images

GAME_NOTE = b"Doom 3 for Dreamcast. Do not distribute: contains game data.\r\n"


GAP = 150                               # sectors of silence before a track
SHORTEST = 300                          # sectors a track needs


def _music_size(sectors: int) -> int:
    return max(sectors, SHORTEST)


def _copy_music(f, track, step):
    """track: file, place of the first sector in it, sectors; a short one is filled up with silence"""
    path, offset, sectors = track
    with open(path, "rb") as src:
        src.seek(offset)
        left = sectors * 2352
        while left:
            block = src.read(min(left, 2352 * 1024))
            if not block:
                raise OSError(f"{path} changed while it was read")
            f.write(block)
            left -= len(block)
            step(len(block) / 2352)
    f.write(bytes((_music_size(sectors) - sectors) * 2352))


def _with_music(progress, sectors: int, music):
    """progress of the data track and the function that counts the music on"""
    whole, done = sectors + sum(t[2] for t in music), [0.0]

    def step(n):
        done[0] += n
        if progress:
            progress(int(done[0]), whole)
    return (lambda now, _: progress(int(done[0]) + now, whole)) if progress and music else progress, step


def cd_start(music=()) -> int:
    """first sector of the data on a CD; music lies in the first session, and is all of it when there is some"""
    if not music:
        return CD_START
    return sum(_music_size(t[2]) for t in music) + GAP * (len(music) - 1) + CD_START - AUDIO_SECTORS


GDI_SIZE = 1_190_000_000
COMPACT = bool(os.environ.get("DC_COMPACT_GDI"))    # for tests: without filling and error correction, enough for Flycast


def _mode1(sectors: np.ndarray) -> np.ndarray:
    """completes whole sectors (sync, header and data are there) with checksum and error correction"""
    columns = np.asfortranarray(sectors[:, :2064])
    sectors[:, 2064:2068] = _edc(columns)
    sectors[:, 2076:2248] = _parity(sectors[:, 12:], 86, 24, 2, 86)
    sectors[:, 2248:2352] = _parity(sectors[:, 12:], 52, 43, 86, 88)
    return sectors


def _address(lba: int, n: int) -> np.ndarray:
    """minute, second and frame of n sectors, as in their headers"""
    at = np.arange(lba + 150, lba + 150 + n)
    msf = np.stack((at // 4500, at // 75 % 60, at % 75), 1)
    return msf // 10 * 16 + msf % 10


class _RawWriter:
    """a data track with sectors of 2352 bytes, as copies of real discs have it; takes the 2048 bytes of each"""
    BATCH = 1024 * SECTOR
    empty = None

    def __init__(self, f, lba: int):
        self.f, self.rest, self.lba = f, bytearray(), lba

    def write(self, data: bytes):
        self.rest += data
        while len(self.rest) >= self.BATCH:
            self._out(self.BATCH)

    def _out(self, size: int):
        n = size // SECTOR
        s = np.zeros((n, 2352), np.uint8)
        s[:, 1:11], s[:, 15] = 255, 1
        s[:, 12:15] = _address(self.lba, n)
        s[:, 16:16 + SECTOR] = np.frombuffer(bytes(self.rest[:size]), np.uint8).reshape(n, SECTOR)
        self.f.write(_mode1(s).tobytes())
        del self.rest[:size]
        self.lba += n

    def fill(self, lba: int, progress=lambda n: None):
        """empty sectors up to this one. Checksum and correction of a sum are the sum of both, so tables do."""
        self._out(len(self.rest))
        if self.empty is None:
            s = np.zeros((3 * 256 + 1, 2352), np.uint8)
            s[np.arange(768), 12 + np.arange(768) // 256] = np.arange(768) % 256
            s[768, 1:11], s[768, 15] = 255, 1
            _RawWriter.empty = _mode1(s)
        while self.lba < lba:
            n = min(lba - self.lba, 2048)
            a = _address(self.lba, n)
            self.f.write((self.empty[a[:, 0]] ^ self.empty[256 + a[:, 1]] ^ self.empty[512 + a[:, 2]] ^ self.empty[768]).tobytes())
            self.lba += n
            progress(n)


def _gd_ip_bin(ip_bin: bytes, tracks) -> bytes:
    """for a GD-ROM, with the table of its tracks from the third on. tracks: (sector, data or not)"""
    b = bytearray(ip_bin.ljust(16 * SECTOR, b"\0"))
    if b[0x25:0x2B] == b"CD-ROM":
        b[0x25:0x27] = b"GD"
    entries = [struct.pack("<I", lba + 150 | (0x41 if data else 1) << 24) for lba, data in tracks]
    b[0x100:0x104 + 97 * 4] = b"TOC1" + b"".join(entries).ljust(97 * 4, b"\xff")
    return bytes(b)


def write_gdi(folder: str, files: dict, boot: bytes, ip_bin: bytes, progress=None, label: str = "DOOM3_DC",
              note: bytes = GAME_NOTE, music=()) -> str:
    """music: tracks (file, place in it, sectors), from track 4 on. As on the
    discs of Sega and in the images of GDIbuilder, which drive emulators and
    the BIOS expect: the program is the last file, 150 sectors before the end
    of the disc, all tracks have their full length, and behind music follows
    one more data track with the files. That one begins with the directories
    again, as KallistiOS looks for them in the last data track."""
    os.makedirs(folder, exist_ok=True)
    for old in os.listdir(folder):              # of an earlier build, maybe with more tracks or other names
        if old.startswith("track") and old[5:7].isdigit() and old[7:] in (".iso", ".raw", ".bin"):
            os.remove(os.path.join(folder, old))
    if not COMPACT and shutil.disk_usage(folder).free < GDI_SIZE:
        raise OSError(tr("Not enough free space: a GDI image takes 1.2 GB. Choose another folder, or only the CDI image."))
    if len(music) > 95:
        raise ValueError("too many tracks for a GD-ROM")

    def disc(ip_bin):
        return Iso({"1ST_READ.BIN": boot, **files}, GD_START, label, ip_bin, "1ST_READ.BIN", 0 if COMPACT and not music else GD_END - GAP)
    iso = disc(ip_bin)
    data = GD_END - GAP - iso.body - iso.head if music else GD_START
    starts, at = [], data - GAP - sum(_music_size(t[2]) for t in music)
    for t in music:
        starts.append(at)
        at += _music_size(t[2])
    if (starts[0] - GAP - 300 if music else GD_END - GAP - iso.body) < GD_START + iso.head:
        raise ValueError("too much data for a GD-ROM")
    iso.ip_bin = _gd_ip_bin(ip_bin, [(GD_START, True), *((lba, False) for lba in starts), *([(data, True)] if music else [])])
    low = Iso({"README.TXT": note}, 0, label)
    first = max(300, low.sectors)               # a track has at least 4 seconds
    kind = "4 2048" if COMPACT else "4 2352"
    end = ".iso" if COMPACT else ".bin"
    lines = [f"1 0 {kind} track01{end} 0", f"2 {first + 150} 0 2352 track02.raw 0", f"3 {GD_START} {kind} track03{end} 0"]

    whole = (iso.body + sum(t[2] for t in music)) * 8 + GD_END - GD_START
    done = [0.0]

    def step(n):                                # an empty sector takes an eighth of the time
        done[0] += n
        if progress:
            progress(int(done[0]), whole)

    def write(name, lba, until, parts):
        with open(os.path.join(folder, name + end), "wb") as f:
            out = f if COMPACT else _RawWriter(f, lba)

            def fill(to):
                if COMPACT:                     # a hole in the file
                    f.truncate(max(f.seek(0, 2), (to - lba) * SECTOR))
                    f.seek(0, 2)
                else:
                    out.fill(to, step)
            for part in parts:
                part(out, fill)
            if not COMPACT or until != GD_END:
                fill(until)

    def content(out, fill):
        fill(GD_START + iso.sectors - iso.body)
        before = done[0]

        def report(now, _):
            now = now - (iso.sectors - iso.body)
            step(before + now * 8 - done[0])
        iso.write_files(out, report)

    def head(out, _):
        iso.write_head(out)
    write("track01", 0, first, [lambda out, _: low.write(out)])
    with open(os.path.join(folder, "track02.raw"), "wb") as f:
        f.write(bytes(300 * 2352))
    write("track03", GD_START, starts[0] - GAP if music else GD_END, [head] if music else [head, content])
    for n, (t, lba) in enumerate(zip(music, starts), 4):
        with open(os.path.join(folder, f"track{n:02d}.raw"), "wb") as f:
            _copy_music(f, t, lambda k: step(k * 8))
        lines.append(f"{n} {lba} 0 2352 track{n:02d}.raw 0")
    if music:
        n = len(music) + 4
        write(f"track{n:02d}", data, GD_END, [head, content])
        lines.append(f"{n} {data} {kind} track{n:02d}{end} 0")
    path = os.path.join(folder, "disc.gdi")
    with open(path, "w", newline="\r\n") as f:
        f.write("\n".join([str(len(lines)), *lines]) + "\n")
    return path


def cd_iso(files: dict, boot: bytes, ip_bin: bytes, label: str = "DOOM3_DC", start: int = CD_START) -> Iso:
    iso = Iso({"1ST_READ.BIN": scramble(boot), **files}, start, label, ip_bin)
    if start + iso.sectors > CD_END:
        raise ValueError("too much data for a CD-R")
    return iso


def write_cd_tracks(base: str, files: dict, boot: bytes, ip_bin: bytes, progress=None,
                    label: str = "DOOM3_DC", music=()) -> list[str]:
    """the two tracks for cdrecord/wodim and similar programs; with music one for each piece and the data"""
    audio, data = [base + "_audio.raw"], base + "_data.iso"
    iso = cd_iso(files, boot, ip_bin, label, cd_start(music))
    report, step = _with_music(progress, iso.sectors, music)
    if music:
        audio = [f"{base}_audio{n:02d}.raw" for n in range(1, len(music) + 1)]
        for name, t in zip(audio, music):
            with open(name, "wb") as f:
                _copy_music(f, t, step)
    else:
        with open(audio[0], "wb") as f:
            f.write(bytes(AUDIO_SECTORS * 2352))
    with open(data, "wb") as f:
        iso.write(f, report)
    return [*audio, data]


class _XaWriter:
    """takes 2048 byte sectors, writes them with error correction"""
    BATCH = 1024 * SECTOR

    def __init__(self, f):
        self.f, self.rest, self.count = f, bytearray(), 0

    def write(self, data: bytes):
        self.rest += data
        while len(self.rest) >= self.BATCH:
            self._out(self.BATCH)

    def _out(self, n: int):
        self.f.write(xa_sectors(bytes(self.rest[:n])))
        del self.rest[:n]
        self.count += n // SECTOR

    def finish(self):
        if self.rest:
            self._out(len(self.rest))


def _track_header(tracks: int, name: str) -> bytes:
    marker = b"\x00\x00\x01\x00\x00\x00\xff\xff\xff\xff"
    return marker * 2 + b"\xab\x00\x10" + bytes((tracks, 32)) + name.encode("ascii", "replace")[:32].ljust(32, b"\0") \
        + bytes(11) + struct.pack("<IIIII", 2, 0, 0x80000000, 360000, 0x980000)


def _track(session: int, number: int, audio: bool, lba: int, length: int) -> bytes:
    """number: counted from 0 over both sessions"""
    mode, whole = 0 if audio else 2, length + 150
    d = struct.pack("<HII6xIIIIII16xIIBII12xIB", 2, 150, length, mode, 0, session, number, lba, whole,
                    2 if audio else 1, 0 if audio else 4, 0, whole, 0, 0, 0)
    d += b"\xff" * 8 + struct.pack("<IIIII42xI12xB5xBBI", 1, 0x80, 2, 0x10, 44100, 0xFFFFFFFF, mode, 0, 0, lba)
    return d


def write_cdi(path: str, files: dict, boot: bytes, ip_bin: bytes, progress=None, label: str = "DOOM3_DC", music=()) -> str:
    start = cd_start(music)
    iso = cd_iso(files, boot, ip_bin, label, start)
    report, step = _with_music(progress, iso.sectors, music)
    lengths = [_music_size(t[2]) for t in music] or [AUDIO_SECTORS]
    name = os.path.basename(path)
    with open(path, "wb") as f:
        for t in music:
            f.write(bytes(GAP * 2352))
            _copy_music(f, t, step)
        if not music:
            f.write(bytes((GAP + AUDIO_SECTORS) * 2352))
        f.write(_gap_sector() * 150)
        xa = _XaWriter(f)
        iso.write(xa, report)
        xa.finish()
        assert xa.count == iso.sectors
        end = start + 4500 + 2250 + 150 + iso.sectors
        count = len(lengths) + 1
        d, at = b"\2" + struct.pack("<BHI", 0, len(lengths), 0), 0
        for n, length in enumerate(lengths):
            d += _track_header(count, name) + _track(0, n, True, at, length)
            if n + 1 < len(lengths):        # the last 12 bytes belong to the end of a session
                d = d[:-12] + bytes(4)
            at += length + GAP
        d += struct.pack("<BHI", 0, 1, 0) + _track_header(count, name) + _track(1, count - 1, False, start, iso.sectors)
        d += struct.pack("<BHI", 0, 0, 0) + _track_header(count, name)
        d += struct.pack("<IB32sBII13xIBII3xI", end, 32, iso.label.encode().ljust(32), 0, 1, 1, 0, 0, 0, 0, 0x80000006)
        f.write(d + struct.pack("<I", len(d) + 4))
    return path
