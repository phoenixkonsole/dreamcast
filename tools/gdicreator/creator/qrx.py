"""A disc with QRX OS One for Dreamcast (the folder qrxos/ of the project) and the player's own Windows, Amiga and
Linux programs. Needs no game data.

(c) 2026 Pascal Papara. Licensed under the GPL v3.
"""

from __future__ import annotations

import os
import re
import struct
import zipfile

from . import image, lha
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

FOLDER = os.path.join(RESOURCES, "qrx")
SYSTEMS = {"windows": "Windows", "amiga": "Amiga", "linux": "Linux"}       # folder on the disc, SYS:
ARCHIVES = (".zip", ".lha", ".lzh")
NOTE = b"QRX OS One for Dreamcast. Do not distribute images with software that you may not pass on.\r\n"
SKIP = ("thumbs.db", ".ds_store", "desktop.ini", "__macosx")


def program_kind(head: bytes) -> tuple[str, str]:
    """(system, problem) of a program by its first bytes; ("", "") for other files"""
    if head[:4] == b"\0\0\x03\xf3":
        return "amiga", ""
    if head[:2] == b"MZ" and len(head) >= 64:
        at, = struct.unpack_from("<I", head, 60)
        mark = head[at:at + 6]
        if mark[:4] == b"PE\0\0":
            return "windows", "" if mark[4:6] == b"\x4c\x01" else "a Windows program for another processor"
        return "windows", "a 16-bit Windows program" if mark[:2] == b"NE" else "a DOS program"
    if head[:4] == b"\x7fELF" and len(head) >= 20:
        machine = int.from_bytes(head[18:20], "big" if head[5] == 2 else "little")
        if machine == 3:
            return "linux", ""
        if machine == 20:
            return "amiga", "a program for PowerPC"
        return "linux", "a Linux program for another processor"
    return "", ""


def _head(source) -> bytes:
    if isinstance(source, bytes):
        return source[:4096]
    with open(source, "rb") as f:
        return f.read(4096)


def _unzip(path: str) -> dict:
    with zipfile.ZipFile(path) as z:
        files = {}
        for i in z.infolist():
            if i.is_dir():
                continue
            if i.flag_bits & 1:
                raise DataError(tr("{} has a password.", os.path.basename(path)))
            files[i.filename] = z.read(i)
        return files


def _clean(path: str) -> str:
    """a path inside an archive as a path below a folder of the disc"""
    parts = [p for p in re.split(r"[/\\]", path) if p not in ("", ".", "..")]
    return "/".join(re.sub(r'[\0-\x1f:*?"<>|]', "_", p)[:100] for p in parts)


def _self_extracting(path: str) -> bool:
    """an .exe that is a zip archive with a program in it: there is no hard disk to unpack it to"""
    if not path.lower().endswith(".exe") or not zipfile.is_zipfile(path):
        return False
    with zipfile.ZipFile(path) as z:
        return any(n.lower().endswith(".exe") for n in z.namelist())


def load(path: str) -> tuple[str, dict]:
    """(name of the folder for it, or "" for a single file; path -> contents or file) of a file, folder or archive"""
    path = os.path.abspath(path)
    name = os.path.basename(path)
    if os.path.isdir(path):
        files = {}
        for root, dirs, names in os.walk(path):
            dirs.sort()
            for n in names:
                full = os.path.join(root, n)
                files[os.path.relpath(full, path)] = full
        folder = name
    elif not os.path.isfile(path):
        raise DataError(tr("{} does not exist.", path))
    elif name.lower().endswith(ARCHIVES) or _self_extracting(path):
        try:
            with open(path, "rb") as f:
                files = lha.unpack(f.read()) if name.lower().endswith((".lha", ".lzh")) else _unzip(path)
        except (lha.LhaError, zipfile.BadZipFile, struct.error, IndexError, NotImplementedError, EOFError) as e:
            raise DataError(tr("{} could not be unpacked: {}", name, e)) from None
        folder = os.path.splitext(name)[0]
    else:
        return "", {_clean(name): path}
    clean, seen = {}, set()
    for p, source in files.items():
        p = _clean(p)
        if p and p.lower() not in seen and not any(part.lower() in SKIP for part in p.split("/")):
            seen.add(p.lower())             # the names on the disc do not differ in upper and lower case only
            clean[p] = source
    files = clean
    if not files:
        raise DataError(tr("There is no file in {}.", name))
    # an archive with one folder: this folder is the program, its icon beside it is not needed
    tops = {p.split("/", 1)[0] for p in files if "/" in p}
    loose = [p for p in files if "/" not in p]
    if not os.path.isdir(path) and len(tops) == 1 and all(p.lower() == next(iter(tops)).lower() + ".info" for p in loose):
        folder = next(iter(tops))
        files = {p.split("/", 1)[1]: s for p, s in files.items() if "/" in p}
    return _clean(folder) or "Program", files


def examine(files: dict) -> tuple[str, list[str]]:
    """the system most of the programs are for, and what does not run"""
    count, problems = {}, []
    for path, source in files.items():
        system, problem = program_kind(_head(source))
        if system and not problem:
            count[system] = count.get(system, 0) + 1
        elif problem:
            count.setdefault(system, 0)
            problems.append(tr("{} is {}, QRX OS One does not run it.", path, tr(problem)))
    best = max(count, key=lambda s: (count[s], s == "windows"), default="")
    return best, problems if best and not count[best] else []


def payload(items, line=lambda text: None) -> dict:
    """items: (system or "" to find out, file, folder or archive). Returns path on the disc -> contents or file."""
    out: dict = {}
    taken: set[str] = set()
    for system, path in items:
        folder, files = load(path)
        found, problems = examine(files)
        system = system or found
        if not system:
            raise DataError(tr("There is no program for Windows, the Amiga or Linux in {}.", os.path.basename(path)))
        for p in problems[:3]:
            line(tr("Warning: {}", p))
        base = f"{SYSTEMS[system]}/{folder}" if folder else SYSTEMS[system]
        if folder:
            n, first = 2, base
            while base.lower() in taken:
                base = f"{first} {n}"
                n += 1
            taken.add(base.lower())
        for p, source in files.items():
            out[f"{base}/{p}"] = source
        line(f"{os.path.basename(path)} -> SYS:{base}" + ("" if folder else f"/{next(iter(files))}"))
    return out


def system_files(folder: str = FOLDER) -> dict:
    try:
        with zipfile.ZipFile(os.path.join(folder, "sys.zip")) as z:
            return {n: z.read(n) for n in z.namelist() if not n.endswith("/")}
    except FileNotFoundError:
        raise DataError(tr("QRX OS One is not part of this copy of the program.")) from None


def disc_files(items=(), startup: str = "", folder: str = FOLDER, line=lambda text: None) -> dict:
    files = system_files(folder)
    known = {p.lower(): p for p in files}
    for path, source in payload(items, line).items():
        old = known.get(path.lower())
        if old:                                     # the player's own file replaces the one of the system
            del files[old]
        known[path.lower()] = path
        files[path] = source
    if startup:
        files["Startup"] = (startup.replace(";", "\n").strip() + "\n").encode("latin-1", "replace")
    return files


def build(target: str, formats=("gdi", "cdi"), items=(), startup: str = "", progress=lambda part, text: None,
          cancelled=lambda: False, line=lambda text: None, folder: str = FOLDER) -> list[str]:
    """Returns the images."""
    progress(0, tr("Reading the programs"))
    files = disc_files(items, startup, folder, line)
    with open(os.path.join(folder, "1ST_READ.BIN"), "rb") as f:
        boot = f.read()
    with open(os.path.join(folder, "IP.BIN"), "rb") as f:
        ip_bin = f.read()
    if cancelled():
        raise Cancelled()
    os.makedirs(target, exist_ok=True)
    base = os.path.join(target, "QRXOSOne")
    formats = [f for f in FORMATS if f in formats]
    results = []
    for n, fmt in enumerate(formats):
        def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
            if cancelled():
                raise Cancelled()
            progress((n + done / max(total, 1)) / len(formats), text)
        report(0, 1)
        try:
            if fmt == "gdi":
                results.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "QRXOSONE", NOTE))
            elif fmt == "cdi":
                results.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "QRXOSONE"))
            else:
                results += image.write_cd_tracks(base, files, boot, ip_bin, report, "QRXOSONE")
        except ValueError as e:
            raise DataError(tr("The disc could not be made: {}", e)) from None
    progress(1, tr("Done"))
    return results
