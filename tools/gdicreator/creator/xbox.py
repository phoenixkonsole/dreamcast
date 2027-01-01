"""The Xbox emulator in xbox/, with any number of programs of the player: homebrew, demo discs, own games.

Takes a disc image (.iso, .xiso), a folder with a default.xbe, a single program (.xbe), a ZIP file with one of these, or a
folder with any of them. On the disc every title is an image GAMEnnn.XIS, made anew without the padding that the discs of
the Xbox have, and GAMES.LST has the titles for the menu. With one title the disc starts it at once.

The disc of Xbox Live Arcade holds several games. They need files that its own start program carries inside and would
unpack to the hard disk; each game gets them here as files of its image (see ARCADE).
"""

from __future__ import annotations

import os
import re
import shutil
import struct
import tempfile
import zipfile
from typing import NamedTuple

from . import image, xdvdfs
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "Xbox"
FOLDER = os.path.join(RESOURCES, "xbox")
NOTE = b"Xbox programs for Dreamcast. Do not distribute games without permission of their authors.\r\n"
IMAGES = (".iso", ".xiso")
MOST = 100                                      # titles in the menu, see xbox/sys/main.c
LARGEST = (image.GD_END - image.GD_START) * 2048
START = "default.xbe"
FONT = "media/arialuni.ttf"                     # not free: who has no such file gets another font in its place
# the sections of the start program of Xbox Live Arcade, and the files its games look for
ARCADE = {"arialuni": FONT, "wave": "media/wave.xwb", "sound": "media/sound.xsb", "dsp": "media/dsstdfx.bin", "uix": "media/default.uix"}


class Title(NamedTuple):
    name: str
    files: dict                                 # path on the disc -> what xdvdfs.write() takes; or with packed: nothing
    packed: tuple = ()                          # (ZIP file, its members to unpack, the one to look at then)


class _Program:
    """the header of an XBE: its title and its sections"""

    def __init__(self, f, size: int):
        start = f.tell()
        head = f.read(0x178)
        if len(head) < 0x178 or head[:4] != b"XBEH":
            raise ValueError("no program of the Xbox")
        base, headers = struct.unpack_from("<II", head, 0x104)
        certificate, count, table = struct.unpack_from("<III", head, 0x118)
        head += f.read(min(max(headers, 0x178), 1 << 20, size) - 0x178)
        self.title, self.sections, self.start, self.head = "", {}, start, head
        at = certificate - base
        if 0 < at <= len(head) - 92:
            self.title = head[at + 12:at + 92].decode("utf-16-le", "replace").split("\0")[0]
        for i in range(min(count, 1000)):
            at = table - base + i * 56
            if not 0 < at <= len(head) - 56:
                break
            where, length, name = struct.unpack_from("<12xIII", head, at)
            at = name - base
            if 0 < at < len(head):
                self.sections[head[at:at + 32].split(b"\0")[0].decode("latin-1")] = (where, length)


def _clean(name: str) -> str:
    """a title as the letters of the console can show it"""
    name = re.sub(r"[_\s\x00-\x1f]+", " ", name).strip()
    return name.replace("|", "/").encode("latin-1", "replace").decode("latin-1")[:40]


def _title(program: _Program | None, path: str) -> str:
    name = os.path.basename(path.replace("\\", "/").rstrip("/"))
    return program and _clean(program.title) or _clean(os.path.splitext(name)[0] if name.lower().endswith((*IMAGES, ".xbe", ".zip")) else name) or "?"


def _program(source) -> _Program | None:
    try:
        if isinstance(source, xdvdfs.Part):
            with open(source.path, "rb") as f:
                f.seek(source.offset)
                return _Program(f, source.size)
        with open(source, "rb") as f:
            return _Program(f, os.path.getsize(source))
    except (OSError, ValueError):
        return None


def _mentions(source, text: bytes) -> bool:
    """the program has this text somewhere"""
    path, at, left = (source.path, source.offset, source.size) if isinstance(source, xdvdfs.Part) else (source, 0, os.path.getsize(source))
    with open(path, "rb") as f:
        f.seek(at)
        tail = b""
        while left > 0:
            block = f.read(min(left, 1 << 20))
            if not block:
                break
            if text in tail + block:
                return True
            tail, left = block[-len(text):], left - len(block)
    return False


def _titles(files: dict, path: str) -> list[Title]:
    """the titles of one disc or folder. files: path on the disc -> the path of a file or a part of one"""
    start = next((n for n in files if n.lower() == START), None)
    program = start and _program(files[start])
    if not program:
        return []
    others = [n for n in sorted(files) if "/" not in n and n.lower().endswith(".xbe") and n != start]
    if others and "arialuni" in program.sections:
        source = files[start]
        where, offset = (source.path, source.offset) if isinstance(source, xdvdfs.Part) else (source, 0)
        media = {ARCADE[s]: xdvdfs.Part(where, offset + o, n) for s, (o, n) in program.sections.items() if s in ARCADE}
        found = [Title(_title(_program(files[n]), n), {START: files[n], **media}) for n in others if _program(files[n])]
        if found:
            return found
    return [Title(_title(program, path), files)]


def _image(path: str) -> list[Title]:
    with open(path, "rb") as f:
        if xdvdfs.find_start(f) is None:
            return []
        entries = xdvdfs.read_tree(f)
    return _titles({e.path: xdvdfs.Part(path, e.offset, e.size) for e in entries}, path)


def _folder(path: str) -> list[Title]:
    files = {}
    for folder, folders, names in os.walk(path):
        folders.sort()
        for n in sorted(names):
            full = os.path.join(folder, n)
            if os.path.isfile(full):
                files[os.path.relpath(full, path).replace(os.sep, "/")] = full
    return _titles(files, path)


def _packed(path: str) -> list[Title]:
    """what is in a ZIP file. It is only unpacked when the disc is made"""
    found = []
    with zipfile.ZipFile(path) as z:
        names = [i for i in z.infolist() if not i.is_dir()]
        for i in names:
            low = i.filename.lower()
            if low.endswith(IMAGES) and i.file_size > 33 * 2048:
                with z.open(i) as f:
                    f.seek(32 * 2048)
                    if f.read(20) == xdvdfs.MAGIC:
                        found.append(Title(_title(None, i.filename), {}, (path, (i.filename,), i.filename)))
            elif low.endswith(".xbe"):
                folder = i.filename[:-len(START)] if low.rsplit("/", 1)[-1] == START else None
                if folder is None and any(o.filename.lower() == (i.filename.rsplit("/", 1)[0] + "/" if "/" in i.filename else "").lower() + START for o in names):
                    continue                    # belongs to the default.xbe beside it
                with z.open(i) as f:
                    try:
                        program = _Program(f, i.file_size)
                    except ValueError:
                        continue
                members = tuple(o.filename for o in names if o.filename.startswith(folder)) if folder is not None else (i.filename,)
                found.append(Title(_title(program, i.filename if folder is None else folder or path), {}, (path, members, i.filename if folder is None else folder)))
    return found


def _look(path: str) -> list[Title]:
    low = path.lower()
    try:
        if os.path.isdir(path):
            return _folder(path)
        if low.endswith(IMAGES):
            return _image(path)
        if low.endswith(".xbe"):
            program = _program(path)
            return [Title(_title(program, path), {START: path})] if program else []
        if low.endswith(".zip") and zipfile.is_zipfile(path):
            return _packed(path)
    except (OSError, ValueError, zipfile.BadZipFile, RuntimeError, NotImplementedError):
        pass                                    # not readable, or with a password
    return []


def _places(source: str):
    """the files and folders in which a title can be"""
    if os.path.isfile(source):
        folder, name = os.path.split(source)
        yield folder or "." if name.lower() == START else source        # the whole folder belongs to this program
    for folder, folders, names in os.walk(source):
        folders.sort()
        if any(n.lower() == START for n in names):
            folders.clear()
            yield folder
            continue
        for n in sorted(names):
            if n.lower().endswith((*IMAGES, ".xbe", ".zip")):
                yield os.path.join(folder, n)


def find(path: str) -> str | None:
    """the path itself if there is a program of the Xbox in this file or folder"""
    return path if any(_look(p) for p in _places(path)) else None


def titles(source: str) -> list[Title]:
    """what can be played in a file or in a folder with its folders, sorted; each name is there once"""
    out, seen = [], {}
    for t in sorted((t for p in _places(source) for t in _look(p)), key=lambda t: t.name.lower()):
        seen[t.name] = seen.get(t.name, 0) + 1
        out.append(t if seen[t.name] == 1 else t._replace(name="%s (%d)" % (t.name[:34], seen[t.name])))
    return out


def list_maps(folder: str) -> list[str]:
    """the player can choose titles"""
    return ["Xbox/" + t.name.replace("/", "-") for t in titles(folder)]


def _unpack(title: Title, folder: str) -> Title:
    """a title out of a ZIP file"""
    path, members, look = title.packed
    with zipfile.ZipFile(path) as z:
        if sum(z.getinfo(m).file_size for m in members) > 2 * LARGEST:
            raise DataError(tr("{} is too large for a disc of the Dreamcast.", title.name))
        for m in members:
            z.extract(m, folder)                # does not leave the folder, whatever the name is
    at = os.path.join(folder, *[p for p in look.split("/") if p])
    found = _look(at)
    if not found:
        raise DataError(tr("The image {} is incomplete.", title.name))
    return Title(title.name, found[0].files) if len(found) == 1 else title._replace(files={"": found})


def _size(files: dict) -> int:
    return sum(v.size if isinstance(v, xdvdfs.Part) else os.path.getsize(v) for v in files.values())


def convert(title: Title, target: str, step=lambda part: None):
    """writes the image of one title"""
    files = dict(title.files)
    if FONT not in {n.lower() for n in files} and _mentions(files[next(n for n in files if n.lower() == START)], b"arialuni.ttf"):
        files[FONT] = os.path.join(FOLDER, "DejaVuSans.ttf")
    done, whole = 0, max(_size(files), 1)

    def more(n):
        nonlocal done
        done += n
        step(done / whole)
    with open(target, "wb") as f:
        xdvdfs.write(f, files, more)


def disc_name(games: list[Title]) -> str:
    """for the files of the image"""
    if len(games) == 1:
        name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", games[0].name).title())[:32]
        if name:
            return "Xbox_" + name
    return "Xbox"


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: an image, a program, a ZIP file or a folder"""
    games = titles(source) if source else []
    if not games:
        raise DataError(tr("No program of the Xbox was found here. It can be a disc image (.iso, .xiso), a folder with a default.xbe, an .xbe file, "
                           "a ZIP file, or a folder with any of them."))
    if maps:
        games = [t for t in games if any(t.name.replace("/", "-") == m.split("/", 1)[-1] for m in maps)]
        if not games:
            raise DataError(tr("None of the chosen games is in the folder."))
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="xbox-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        todo = []
        for i, t in enumerate(games):
            step(.1 * i / len(games), tr("Reading {}", t.name))
            if t.packed:
                t = _unpack(t, os.path.join(work, "zip%d" % i))
            todo += t.files[""] if "" in t.files else [t]
        games = todo
        if len(games) > MOST:
            line(tr("The menu has room for {} games: the others are left out.", MOST))
            games = games[:MOST]
        for t in games:
            if _size(t.files) > LARGEST:
                raise DataError(tr("{} is too large for a disc of the Dreamcast.", t.name))
        if sum(_size(t.files) for t in games) > LARGEST:
            raise DataError(tr("Together the games are too large for a disc of the Dreamcast. Choose fewer games."))
        files, names = {}, []
        for i, t in enumerate(games):
            name = "GAME%03d.XIS" % (i + 1)
            files[name] = os.path.join(work, name)
            convert(t, files[name], lambda part, i=i, text=tr("Reading {}", t.name): step(min(.1 + .2 * (i + part) / len(games), .3), text))
            names.append("%s|%s\n" % (name, t.name))
            line(tr("Xbox program: {}", t.name))
        files["GAMES.LST"] = "".join(names).encode("latin-1")
        files["FONT.TXT"] = os.path.join(FOLDER, "FONT.TXT")      # the licence of the font that convert() may add
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            program = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        base, made = os.path.join(target, disc_name(games)), []
        formats = [f for f in FORMATS if f in formats]
        too_large = tr("This is too large for a CD-R. A GDI image has room for more, or choose fewer games.")
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(.3 + .7 * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "XBOX", NOTE))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "XBOX"))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "XBOX")
            except ValueError as e:
                if "too much data" not in str(e):
                    raise
                if fmt == formats[-1] and not made:
                    raise DataError(too_large)
                line(too_large)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
