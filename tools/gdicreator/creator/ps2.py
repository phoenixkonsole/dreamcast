"""The PS2 emulator in ps2/, with homebrew and free demos of the player.

(c) 2027 Pascal Papara. Licensed under the GPL v3 like the program.

Takes a program for the PS2 (ELF), a ZIP file, an image of a disc (ISO) or a folder with any of them. A program keeps the
files that lie beside it. On the disc each has a folder Pnnn, and PS2.LST has FOLDER|PROGRAM|TITLE for the menu. With one
program the disc starts it at once. Images stay as they are: Pnnn/DISC.ISO.
"""

from __future__ import annotations

import os
import re
import shutil
import struct
import tempfile
import zipfile
from typing import NamedTuple

from . import image, ps2films
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "PS2"
FOLDER = os.path.join(RESOURCES, "ps2")
NOTE = b"PS2 homebrew for Dreamcast. Do not distribute programs without permission of their authors.\r\n"
MOST = 200                                      # programs in the menu, see ps2/sys/main.c
LARGEST = 9 << 30                               # an image: two layers of a DVD. What is empty or a film need not go on the disc
SECTOR = 2048
ROOM = (image.GD_END - image.GD_START - 4096) * SECTOR
SOURCES = {".c", ".h", ".o", ".a", ".s", ".cpp", ".ps2sdk", ".git", ".bak"}    # what programs never read


class Program(NamedTuple):
    path: str                                   # of the file, ZIP or image
    member: str                                 # the program inside of a ZIP file or an image, or ""
    title: str
    kind: str                                   # elf, zip, iso


def is_program(head: bytes) -> bool:
    """an ELF file for the processor of the PS2: MIPS, little endian, 32 bits, the R5900. Old programs say nothing (0)"""
    if len(head) < 52 or head[:6] != b"\x7fELF\x01\x01":
        return False
    what, machine = struct.unpack_from("<HH", head, 16)
    flags = struct.unpack_from("<I", head, 36)[0]
    return what == 2 and machine == 8 and (flags >> 16 & 255 == 0x92 or not flags)


def _clean(text: str) -> str:
    text = re.sub(r"[_\s]+", " ", text).strip().replace("|", "/")
    return text.encode("latin-1", "replace").decode("latin-1")[:40] or "?"


def _title(name: str, above: str = "") -> str:
    """the name of the file, or of its folder if the file has a name that says nothing"""
    stem = os.path.splitext(os.path.basename(name.replace("\\", "/")))[0]
    if above and stem.lower() in ("main", "boot", "a", "demo", "game", "start", "loader", "release", "packed", "ps2"):
        stem = above
    return _clean(stem)


def _directory(f, lba: int, size: int, joliet: bool = False):
    """entries of a folder of an ISO 9660 image: name, sector, size, is it a folder"""
    f.seek(lba * SECTOR)
    data = f.read(min(size, 1 << 20))
    for base in range(0, len(data), SECTOR):
        i = base
        while i + 33 < min(len(data), base + SECTOR) and data[i]:
            n = data[i + 32]
            raw = data[i + 33:i + 33 + n]
            name = raw.decode("utf-16-be" if joliet and n > 1 else "latin-1", "replace").split(";")[0]
            if n and name not in ("\0", "\1"):
                yield name, struct.unpack_from("<I", data, i + 2)[0], struct.unpack_from("<I", data, i + 10)[0], bool(data[i + 25] & 2)
            i += data[i]


def _in_image(f, path: str) -> tuple[int, int] | None:
    """where a file lies in an image: sector and size. Discs made on a PC have the real names in a second list, Joliet"""
    for sector in range(16, 20):
        f.seek(sector * SECTOR)
        head = f.read(SECTOR)
        if len(head) < SECTOR or head[1:6] != b"CD001" or head[0] not in (1, 2):
            return None
        place = struct.unpack_from("<I", head, 158)[0], struct.unpack_from("<I", head, 166)[0]
        for part in [p for p in re.split(r"[\\/]+", path) if p]:
            place = next(((lba, size) for name, lba, size, _ in _directory(f, *place, head[0] == 2) if name.lower() == part.lower()), None)
            if not place:
                break
        else:
            return place
    return None


def boot_file(path: str) -> str | None:
    """the program that the PS2 starts from this image"""
    with open(path, "rb") as f:
        place = _in_image(f, "SYSTEM.CNF")
        if not place:
            return None
        f.seek(place[0] * SECTOR)
        m = re.search(r"BOOT2\s*=\s*cdrom0?:[\\/]*([^;\s]+)", f.read(min(place[1], 4096)).decode("latin-1"), re.I)
        place = m and _in_image(f, m[1])
        if not place:
            return None
        f.seek(place[0] * SECTOR)
        return m[1].replace("\\", "/") if is_program(f.read(64)) else None


def _look(path: str) -> list[Program]:
    low, found = path.lower(), []
    above = os.path.basename(os.path.dirname(os.path.abspath(path)))
    try:
        if low.endswith(".zip"):
            if zipfile.is_zipfile(path):
                with zipfile.ZipFile(path) as z:
                    for i in z.infolist():
                        if i.filename.lower().endswith(".elf") and i.file_size <= 32 << 20:
                            with z.open(i) as f:
                                if is_program(f.read(64)):
                                    found.append(Program(path, i.filename, _title(i.filename, _title(path)), "zip"))
        elif low.endswith(".iso"):
            boot = boot_file(path)
            if boot and os.path.getsize(path) <= LARGEST:
                found.append(Program(path, boot, _title(path), "iso"))
        elif low.endswith(".elf"):
            with open(path, "rb") as f:
                if is_program(f.read(64)):
                    found.append(Program(path, "", _title(path, above), "elf"))
    except (OSError, zipfile.BadZipFile, RuntimeError, NotImplementedError, struct.error):
        return []                               # not readable, or with a password
    return found


def _files(source: str):
    if os.path.isfile(source):
        yield source
    for folder, folders, names in os.walk(source):
        folders.sort()
        for n in sorted(names):
            if n.lower().endswith((".elf", ".zip", ".iso")):
                yield os.path.join(folder, n)


def find(path: str) -> str | None:
    """the path itself if there is a program in this file or folder"""
    return path if any(_look(f) for f in _files(path)) else None


def programs(source: str) -> list[Program]:
    """the programs in a file or in a folder with its folders, sorted by title"""
    return sorted((p for f in _files(source) for p in _look(f)), key=lambda p: p.title.lower())


def list_maps(folder: str) -> list[str]:
    """the player can choose programs"""
    return list(dict.fromkeys("PS2/" + p.title.replace("/", "-") for p in programs(folder)))


def _wanted(name: str) -> bool:
    parts = name.lower().split("/")
    return all(p not in ("..", "") and not p.startswith(".") for p in parts) and os.path.splitext(parts[-1])[1] not in SOURCES \
        and len(name.encode("latin-1", "replace")) < 200 and max(map(len, parts)) < 110


def collect(program: Program, work: str, alone: bool = False, films: str = "own", line=lambda text: None, step=lambda part: None) -> tuple[dict, str]:
    """What belongs to a program: path on the disc -> file, and the name of the program among them. Other programs and
    images beside it are left out. alone: the player gave only this file. What lies beside it may be private and has no
    business on a disc, so nothing of that is taken. films: see build()"""
    if program.kind == "iso":
        if films != "original":
            short, table = os.path.join(work, "DISC.ISO"), os.path.join(work, "DISC.MAP")
            n, before, after = ps2films.shrink(program.path, short, table, step, films == "own")
            if films == "own" and n and after > ROOM:
                line(tr("{}: no room for the films, so they are cut", program.title))
                films = "short"
                n, before, after = ps2films.shrink(program.path, short, table, step)
            if films == "own":
                if not n and before - after < 32 << 20:
                    return {"DISC.ISO": program.path}, program.member
                if n:
                    line(tr("{}: {} films for the player of the emulator", program.title, n))
            else:
                line(tr("{}: {} films cut, {} MB instead of {} MB", program.title, n, -(-after >> 20), -(-before >> 20)))
            return {"DISC.ISO": short, "DISC.MAP": table}, program.member
        return {"DISC.ISO": program.path}, program.member
    files: dict[str, str] = {}
    if program.kind == "zip":
        top = program.member.rpartition("/")[0]
        with zipfile.ZipFile(program.path) as z:
            for n, i in enumerate(z.infolist()):
                name = i.filename[len(top) + 1 if top else 0:]
                if i.is_dir() or (top and not i.filename.startswith(top + "/")) or not _wanted(name):
                    continue
                if i.filename != program.member and name.lower().endswith((".elf", ".iso", ".zip")):
                    continue
                to = os.path.join(work, "%05d" % n)
                with z.open(i) as f, open(to, "wb") as o:
                    shutil.copyfileobj(f, o, 1 << 20)
                files[name] = to
        return files, program.member.rpartition("/")[2]
    base, size = os.path.dirname(os.path.abspath(program.path)), 0
    own = os.path.basename(program.path)
    if alone:
        return {own: program.path}, own
    for folder, folders, names in os.walk(base):
        folders[:] = sorted(f for f in folders if not f.startswith("."))
        for n in sorted(names):
            full = os.path.join(folder, n)
            name = os.path.relpath(full, base).replace(os.sep, "/")
            if name == own or not _wanted(name) or n.lower().endswith((".elf", ".iso", ".zip", ".gdi", ".cdi", ".7z", ".rar", ".gz")):
                continue
            size += os.path.getsize(full)
            files[name] = full
            if len(files) > 5000 or size > 300 << 20:
                raise DataError(tr("There are too many files beside {}. Put the program into a folder of its own.", own))
    files[own] = program.path
    return files, own


def disc_name(chosen: list[Program]) -> str:
    """for the files of the image"""
    if len(chosen) == 1:
        name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", chosen[0].title).title())[:32]
        if name:
            return "PS2" + name
    return "PS2Homebrew"


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, films: str = "own") -> list[str]:
    """Makes the images and returns them. source: a program, a ZIP file, an image or a folder. films in ISO
    images: "own": the emulator plays them itself, "short": they end at once, and empty space is left out, "original": the
    image stays as it is, and the program of the PS2 plays them, slowly"""
    chosen = programs(source) if source else []
    if not chosen:
        raise DataError(tr("No program for the PS2 was found here. It can be a file ending in ELF, a ZIP file or an ISO image with one, or a folder with such files."))
    if maps:
        chosen = [p for p in chosen if any(p.title.replace("/", "-") == m.split("/", 1)[-1] for m in maps)]
        if not chosen:
            raise DataError(tr("None of the chosen programs is in the folder."))
    if len(chosen) > MOST:
        line(tr("The menu has room for {} programs: the others are left out.", MOST))
        chosen = chosen[:MOST]
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="ps2-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, names = {}, []
        for i, p in enumerate(chosen):
            step(.3 * i / len(chosen), tr("Reading {}", p.title))
            folder, own = "P%03d" % (i + 1), os.path.join(work, "%03d" % i)
            os.mkdir(own)
            parts, start = collect(p, own, os.path.isfile(source), films, line,
                                   lambda part, i=i, p=p: step(.3 * (i + part) / len(chosen), tr("Reading {}", p.title)))
            files.update({folder + "/" + name: path for name, path in parts.items()})
            names.append("%s|%s|%s\n" % (folder, start, p.title))
            line(tr("PS2 program: {}, {} files", p.title, len(parts)))
            if p.kind == "elf" and os.path.isfile(source):
                line(tr("Only the program itself is taken. If it needs the files beside it, choose its folder."))
        files["PS2.LST"] = "".join(names).encode("latin-1", "replace")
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
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "PS2", NOTE))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "PS2"))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "PS2")
            except ValueError as e:
                if "too much data" not in str(e):
                    raise
                large = tr("These programs are too large for a Dreamcast disc. Choose fewer, or leave out the films.") if fmt == "gdi" \
                    else tr("These programs are too large for a CD-R. A GDI image has room for more, or choose fewer.")
                if fmt == formats[-1] and not made:
                    raise DataError(large)
                line(large)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
