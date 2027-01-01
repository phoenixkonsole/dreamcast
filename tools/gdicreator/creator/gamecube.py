"""The GameCube emulator in gamecube/, with homebrew and free demos of the player.

(c) 2027 Pascal Papara. Licensed under the GPL v3 like the program.

Takes a program for the GameCube (DOL, or ELF, which becomes a DOL), a ZIP file, an image of a disc (ISO, GCM) or a folder
with any of them. Homebrew keeps its files on an SD card: the folder of a program becomes the image of one. On the disc each
has a folder Gnnn, and GC.LST has FOLDER|PROGRAM|TITLE for the menu. With one program the disc starts it at once.
"""

from __future__ import annotations

import os
import re
import shutil
import struct
import tempfile
import zipfile
from typing import NamedTuple

from . import fat, image
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "GameCube"
FOLDER = os.path.join(RESOURCES, "gamecube")
NOTE = b"GameCube homebrew for Dreamcast. Do not distribute programs without permission of their authors.\r\n"
MOST = 200                                      # programs in the menu, see gamecube/sys/main.c
CARD = 600 << 20                                # most for an SD card
LARGE = 640 << 20                               # images above this are put together anew, without the gaps
MEMORY = 24 << 20
PATH_AT = 0x80001800                            # behind the handlers of the exceptions, before the system's own values
SOURCES = {".c", ".h", ".o", ".a", ".s", ".d", ".cpp", ".hpp", ".map", ".git", ".bak"}    # what programs never read
ENDINGS = (".dol", ".elf", ".zip", ".iso", ".gcm")
OTHERS = (".dol", ".elf", ".gdi", ".cdi", ".7z", ".rar", ".tar.gz", ".tar.xz", ".exe")


class Program(NamedTuple):
    path: str                                   # of the file, ZIP or image
    member: str                                 # the program inside of a ZIP file, or ""
    title: str
    kind: str                                   # dol, zip, iso


def _parts(head: bytes):
    """of a DOL: place in the file, address, size"""
    w = struct.unpack(">64I", head[:256])
    return [(w[i], w[18 + i], w[36 + i]) for i in range(18) if w[36 + i]], w[56]


def is_dol(head: bytes, size: int) -> bool:
    """a program whose parts are in the file and in the memory of the GameCube"""
    if len(head) < 256 or any(head[0xE4:0x100]):
        return False
    parts, start = _parts(head)
    return bool(parts) and all(at >= 256 and at + n <= size and 0x80000000 <= to & ~0x40000000 and (to & 0x3FFFFFFF) + n <= MEMORY for at, to, n in parts) \
        and any(to <= start < to + n for _, to, n in parts)


def elf_to_dol(data: bytes) -> bytes | None:
    """the parts of an ELF file for the PowerPC that are loaded, as a DOL"""
    if len(data) < 52 or data[:6] != b"\x7fELF\x01\x02" or data[16:20] != b"\0\2\0\x14":
        return None
    start, table = struct.unpack_from(">II", data, 24)
    step, count = struct.unpack_from(">HH", data, 42)
    text, rest = [], []
    try:
        for i in range(count):
            kind, at, to, _, n, _, flags = struct.unpack_from(">7I", data, table + i * step)
            if kind == 1 and n:
                (text if flags & 1 else rest).append((to | 0x80000000, data[at:at + n]))
    except struct.error:
        return None
    if len(text) > 7 or len(rest) > 11:
        return None
    head, body = [0] * 64, b""
    for k, (to, part) in list(enumerate(text)) + list(enumerate(rest, 7)):
        part += bytes(-len(part) % 32)
        head[k], head[18 + k], head[36 + k] = 256 + len(body), to, len(part)
        body += part
    head[56] = start | 0x80000000
    made = struct.pack(">64I", *head) + body
    return made if is_dol(made, len(made)) else None


def with_path(data: bytes, name: str) -> bytes:
    """Tells a program where on the card it is, as the loaders for homebrew do: many look for their files beside themselves. The
    library libogc leaves a place for it behind its first instruction; the text goes into memory that nobody uses"""
    parts, start = _parts(data)
    at = next((at + start - to for at, to, n in parts if to <= start < to + n - 32), 0)
    if data[at + 4:at + 8] != b"_arg" or data[at + 8:at + 12] != bytes(4):
        return data
    w, text = list(struct.unpack(">64I", data[:256])), b"sd:/" + name.encode("utf-8") + b"\0\0"
    free = next((i for i in range(7, 18) if not w[36 + i]), None)
    if free is None or len(text) > 1024:
        return data
    data = bytearray(data + bytes(-len(data) % 32))
    struct.pack_into(">4sII", data, at + 8, b"_arg", PATH_AT, len(text) - 1)
    w[free], w[18 + free], w[36 + free] = len(data), PATH_AT, len(text) + 31 & ~31
    data[:256] = struct.pack(">64I", *w)
    return bytes(data) + text + bytes(-len(text) % 32)


def _clean(text: str) -> str:
    text = re.sub(r"[_\s]+", " ", text).strip().replace("|", "/")
    return text.encode("latin-1", "replace").decode("latin-1")[:40] or "?"


def _title(name: str, above: str = "") -> str:
    """the name of the file, or of its folder if the file has a name that says nothing"""
    stem = os.path.splitext(os.path.basename(name.replace("\\", "/")))[0]
    if above and stem.lower() in ("main", "boot", "a", "demo", "game", "start", "loader", "release", "default", "gc", "gamecube", "main.gc"):
        stem = above
    return _clean(stem)


def _fits(name: str, f, size: int) -> bool:
    if name.lower().endswith(".elf"):
        return size <= 64 << 20 and elf_to_dol(f.read()) is not None
    return is_dol(f.read(256), size)


def is_disc(path: str) -> bool:
    """an image of a disc for the GameCube whose program is there"""
    with open(path, "rb") as f:
        head = f.read(0x440)
        if len(head) < 0x440 or head[0x1C:0x20] != b"\xc2\x33\x9f\x3d":
            return False
        at = struct.unpack_from(">I", head, 0x420)[0]
        f.seek(at)
        return is_dol(f.read(256), os.path.getsize(path) - at)


def _belongs(name: str, there) -> bool:
    """an image in the folder of a program that is there as loaders want it: its data, even if it could be started itself"""
    return name.lower().endswith((".iso", ".gcm")) and any(n.lower() in ("boot.dol", "default.dol", "boot.elf") for n in there)


def _look(path: str) -> list[Program]:
    low, found = path.lower(), []
    above = os.path.basename(os.path.dirname(os.path.abspath(path)))
    try:
        if low.endswith(".zip"):
            if zipfile.is_zipfile(path):
                with zipfile.ZipFile(path) as z:
                    for i in z.infolist():
                        if i.filename.lower().endswith((".dol", ".elf")):
                            with z.open(i) as f:
                                if _fits(i.filename, f, i.file_size):
                                    found.append(Program(path, i.filename, _title(i.filename, os.path.basename(os.path.dirname(i.filename)) or _title(path)), "zip"))
        elif low.endswith((".iso", ".gcm")):
            if is_disc(path):
                found.append(Program(path, "", _title(path, above), "iso"))
        elif low.endswith((".dol", ".elf")):
            with open(path, "rb") as f:
                if _fits(path, f, os.path.getsize(path)):
                    found.append(Program(path, "", _title(path, above), "dol"))
    except (OSError, zipfile.BadZipFile, RuntimeError, NotImplementedError, struct.error):
        return []                               # not readable, or with a password
    both = {os.path.splitext(p.member or p.path)[0].lower() for p in found if (p.member or p.path).lower().endswith(".dol")}
    return [p for p in found if not (p.member.lower().endswith(".elf") and p.member[:-4].lower() in both)]


def _files(source: str):
    if os.path.isfile(source):
        yield source
    for folder, folders, names in os.walk(source):
        folders.sort()
        there = {n.lower() for n in names}
        for n in sorted(names):
            low = n.lower()
            if low.endswith(ENDINGS) and not _belongs(n, names) and not (low.endswith(".elf") and low[:-4] + ".dol" in there):      # the same once more
                yield os.path.join(folder, n)


def find(path: str) -> str | None:
    """the path itself if there is a program in this file or folder"""
    return path if any(_look(f) for f in _files(path)) else None


def programs(source: str) -> list[Program]:
    """the programs in a file or in a folder with its folders, sorted by title"""
    return sorted((p for f in _files(source) for p in _look(f)), key=lambda p: p.title.lower())


def list_maps(folder: str) -> list[str]:
    """the player can choose programs"""
    return list(dict.fromkeys("GameCube/" + p.title.replace("/", "-") for p in programs(folder)))


def _wanted(name: str) -> bool:
    parts = name.lower().split("/")
    return all(p not in ("..", "") and not p.startswith(".") for p in parts) and os.path.splitext(parts[-1])[1] not in SOURCES \
        and not name.lower().endswith(OTHERS) and max(map(len, parts)) < 200 and not re.search(r'[\x00-\x1f"*:<>?\\|]', name)


def _data(path: str, name: str, there=()) -> bool:
    """not a disc or a program of its own, but something the program reads: some keep all they have in a data.iso"""
    low = name.lower()
    if _belongs(name, there):
        return True
    if low.endswith((".iso", ".gcm")):
        return not is_disc(path)
    if low.endswith(".zip"):
        if not zipfile.is_zipfile(path):
            return True
        with zipfile.ZipFile(path) as z:
            return not any(n.lower().endswith(ENDINGS) for n in z.namelist())
    if low.endswith(".wad"):                    # of Doom, not of the Wii
        with open(path, "rb") as f:
            return f.read(4) in (b"IWAD", b"PWAD")
    return True


def pack_disc(path: str, target: str, check=lambda: None):
    """An image without the gaps between its files: a whole one is larger than a disc of the Dreamcast"""
    with open(path, "rb") as f, open(target, "wb") as o:
        head = bytearray(f.read(0x440))
        start, table, n = struct.unpack_from(">III", head, 0x420)
        f.seek(start)
        end = max(at + k for at, _, k in _parts(f.read(256))[0])
        f.seek(table)
        names = bytearray(f.read(n))
        count = struct.unpack_from(">I", names, 8)[0]
        if count * 12 > len(names):
            raise ValueError("no table of files")
        own = sorted((struct.unpack_from(">II", names, i * 12 + 4), i) for i in range(count) if not names[i * 12])
        f.seek(0)
        o.write(head)
        f.seek(0x440)
        at, new, done = 0x440, {}, 0

        def copy(size):
            while size > 0:
                check()
                b = f.read(min(size, 1 << 20))
                if not b:
                    return
                o.write(b)
                size -= len(b)
        copy(start + end - at)                  # the loader and the program stay where they are
        place = o.tell() + 2047 & ~2047
        table_at, place = place, place + len(names) + 2047 & ~2047
        for (at, size), i in own:
            if (at, size) not in new:
                new[at, size] = place
                f.seek(at)
                o.seek(place)
                copy(size)
                place = place + size + 2047 & ~2047
            struct.pack_into(">I", names, i * 12 + 4, new[at, size])
            done += size
        o.seek(table_at)
        o.write(names)
        o.seek(0x424)
        o.write(struct.pack(">I", table_at))
        o.seek(0, 2)
        o.truncate(max(o.tell(), place))


def collect(program: Program, work: str, source: str, alone: bool, check=lambda: None) -> tuple[dict, str, int]:
    """What belongs to a program: path on the disc -> file, the name of the program among them, and how many files its card has.
    The card: of a ZIP file everything that is in it, else the folder of the program right below source, or source itself if there
    is only this program. A file alone gets no card: what lies beside it may be private and has no business on a disc"""
    if program.kind == "iso":
        if os.path.getsize(program.path) <= LARGE:
            return {"DISC.ISO": program.path}, "DISC.ISO", 0
        to = os.path.join(work, "disc")
        pack_disc(program.path, to, check)
        return {"DISC.ISO": to}, "DISC.ISO", 0
    files: dict[str, str] = {}
    own, size = os.path.join(work, "program"), 0
    if program.kind == "zip":
        with zipfile.ZipFile(program.path) as z:
            data, name = z.read(program.member), program.member
            for n, i in enumerate(z.infolist()):
                if i.is_dir() or not _wanted(i.filename):
                    continue
                size += i.file_size
                if size > CARD:
                    raise DataError(tr("There are too many files beside {}. Put the program into a folder of its own.", program.title))
                to = os.path.join(work, "%05d" % n)
                with z.open(i) as f, open(to, "wb") as o:
                    shutil.copyfileobj(f, o, 1 << 20)
                if _data(to, i.filename, [os.path.basename(n) for n in z.namelist() if os.path.dirname(n) == os.path.dirname(i.filename)]):
                    files[i.filename] = to
    else:
        with open(program.path, "rb") as f:
            data = f.read()
        base, name = None, ""
        if not alone:
            way = os.path.relpath(os.path.abspath(program.path), os.path.abspath(source)).split(os.sep)
            base = os.path.join(source, way[0]) if len(way) > 1 and len(programs(source)) > 1 else source if len(programs(source)) == 1 else None
        if base:
            name = os.path.relpath(os.path.abspath(program.path), os.path.abspath(base)).replace(os.sep, "/")
        for folder, folders, names in os.walk(base) if base else ():
            folders[:] = sorted(f for f in folders if not f.startswith("."))
            for n in sorted(names):
                full = os.path.join(folder, n)
                own_name = os.path.relpath(full, base).replace(os.sep, "/")
                if not _wanted(own_name) or not _data(full, own_name, names):
                    continue
                size += os.path.getsize(full)
                files[own_name] = full
                if len(files) > 5000 or size > CARD:
                    raise DataError(tr("There are too many files beside {}. Put the program into a folder of its own.", program.title))
    with open(own, "wb") as o:
        data = elf_to_dol(data) or data
        o.write(with_path(data, name) if files else data)
    parts = {"MAIN.DOL": own}
    if files:
        parts["SD.IMG"] = os.path.join(work, "card")
        fat.write(parts["SD.IMG"], files, check=check)
    return parts, "MAIN.DOL", len(files)


def disc_name(chosen: list[Program]) -> str:
    """for the files of the image"""
    if len(chosen) == 1:
        name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", chosen[0].title).title())[:32]
        if name:
            return "GameCube" + name
    return "GameCubeHomebrew"


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: a program, a ZIP file, an image or a folder"""
    chosen = programs(source) if source else []
    if not chosen:
        raise DataError(tr("No program for the GameCube was found here. It can be a DOL or ELF file, a ZIP file with one, an image of a disc ending in ISO or GCM, or a folder with such files."))
    if maps:
        chosen = [p for p in chosen if any(p.title.replace("/", "-") == m.split("/", 1)[-1] for m in maps)]
        if not chosen:
            raise DataError(tr("None of the chosen programs is in the folder."))
    if len(chosen) > MOST:
        line(tr("The menu has room for {} programs: the others are left out.", MOST))
        chosen = chosen[:MOST]
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="gamecube-", dir=target)

    def check():
        if cancelled():
            raise Cancelled()

    def step(part, text):
        check()
        progress(min(part, 1), text)
    try:
        files, names = {}, []
        for i, p in enumerate(chosen):
            step(.3 * i / len(chosen), tr("Reading {}", p.title))
            folder, own = "G%03d" % (i + 1), os.path.join(work, "%03d" % i)
            os.mkdir(own)
            parts, start, count = collect(p, own, source, os.path.isfile(source), check)
            files.update({folder + "/" + name: path for name, path in parts.items()})
            names.append("%s|%s|%s\n" % (folder, start, p.title))
            line(tr("GameCube program: {}, {} files on its SD card", p.title, count))
            if p.kind == "dol" and os.path.isfile(source):
                line(tr("Only the program itself is taken. If it needs the files beside it, choose its folder."))
        files["GC.LST"] = "".join(names).encode("latin-1", "replace")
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
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "GAMECUBE", NOTE))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "GAMECUBE"))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "GAMECUBE")
            except ValueError as e:
                if "too much data" not in str(e):
                    raise
                if fmt == formats[-1] and not made:
                    raise DataError(tr("These programs are too large for a CD-R. A GDI image has room for more, or choose fewer."))
                line(tr("These programs are too large for a CD-R. A GDI image has room for more, or choose fewer."))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
