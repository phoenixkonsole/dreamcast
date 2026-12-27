"""Speed Dreams, the free racing simulator, with fourteen tracks and nine cars.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

The unchanged source archives of Speed Dreams 2.3.0 come from SourceForge straight to the computer of the
player. Only tracks, cars, drivers, sounds and pictures are unpacked; nothing in the archives is run.
"""

from __future__ import annotations

import os
import shutil
import sys
import tarfile
import tempfile

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path[:0] = [os.path.join(HERE, "..", "..", "..", d, "tools") for d in ("speeddreams", "torcs", "redline")]

NAME = "Speed Dreams"
FOLDER = os.path.join(RESOURCES, "speeddreams")
NOTE = b"Speed Dreams for Dreamcast. Free software: GPL, tracks and cars Free Art License or GPL. See LICENCE.TXT.\r\n"
PLACE = "https://downloads.sourceforge.net/project/speed-dreams/2.3.0/"
ARCHIVES = (                                    # name, bytes, SHA-256: cars, drivers, sounds and a track; thirteen more tracks
    ("speed-dreams-src-base-2.3.0-r8786.tar.xz", 250870100, "0d4c8cb3d1ebd4f62098d570058fdeeac9d578697d197d009d9ed2f9314004a4"),
    ("speed-dreams-src-hq-cars-and-tracks-2.3.0-r8786.tar.xz", 698564396, "593f96eaebb0e014526c5d42c35db7ab7bfda920af050ed3710fd8d1157fec9b"),
)
WANTED = ("data/data/", "data/tracks/", "data/cars/models/sc-", "data/cars/categories/", "data/drivers/usr_sc/")


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the tracks and cars, downloaded when they are not there yet. accept( licence text ) asks."""
    data = os.path.join(folder, "SpeedDreamsData")
    if there := find(data):
        return there
    if not accept(_read("LICENCE.TXT").decode("utf-8")):
        raise Cancelled()
    os.makedirs(folder, exist_ok=True)
    whole, done = sum(size for _, size, _ in ARCHIVES), 0
    paths = []
    for name, size, checksum in ARCHIVES:
        path = os.path.join(folder, name)
        if not (os.path.isfile(path) and demo._checksum(path, cancelled) == checksum):
            demo._download(path, lambda part, text: progress(.85 * (done + size * part) / whole, text), line, cancelled, (PLACE + name,), size, checksum)
        done += size
        paths.append(path)
    work = tempfile.mkdtemp(prefix="speeddreams-", dir=folder)
    try:
        for n, path in enumerate(paths):
            with open(path, "rb") as f, tarfile.open(fileobj=f, mode="r|xz") as t:
                for member in t:
                    if cancelled():
                        raise Cancelled()
                    progress(.85 + .15 * (n + min(f.tell() / ARCHIVES[n][1], 1)) / len(paths), tr("Unpacking the game"))
                    if member.isfile() and member.name.removeprefix("./").startswith(WANTED):
                        t.extract(member, work, filter="data")
        os.rename(work, data)                   # complete or not there at all
    except (tarfile.TarError, EOFError) as e:
        raise DataError(tr("Speed Dreams: {}", e)) from e
    finally:
        shutil.rmtree(work, ignore_errors=True)
    for path in paths:
        os.remove(path)
    progress(1, tr("Done"))
    return find(data) or data


def _complete(folder: str) -> bool:
    return all(os.path.isdir(os.path.join(folder, "data", *d.split("/"))) for d in ("tracks", "data/sound", "cars/models/sc-boxer-96", "drivers/usr_sc"))


def find(path: str) -> str | None:
    if os.path.isfile(path):
        path = os.path.dirname(os.path.abspath(path))
    if os.path.basename(os.path.normpath(path)) == "data" and _complete(os.path.dirname(os.path.abspath(path))):
        return os.path.dirname(os.path.abspath(path))
    if not os.path.isdir(path):
        return None
    return next((f for f in [path] + sorted(e.path for e in os.scandir(path) if e.is_dir()) if _complete(f)), None)


def list_maps(folder: str) -> list[str]:
    return []           # all tracks fit


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder with the unpacked archives, "" downloads them and asks accept( licence )"""
    from sddata import convert
    start = 0.0
    if not source:
        start = .7
        source = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    elif not (source := find(source)):
        raise DataError(tr("There is no Speed Dreams 2.3.0 in this folder: data/tracks, data/cars or data/drivers is missing."))
    os.makedirs(target, exist_ok=True)
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")

    def step(a, b, text):
        def report(done, total=1):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        report(0, 1)
        return report
    beside = os.path.dirname(os.path.abspath(source))       # the second archive can lie next to the first
    roots = [source] + sorted(e.path for e in os.scandir(beside) if e.is_dir() and e.path != os.path.abspath(source)
                              and e.name.startswith("speed-dreams-src-") and os.path.isdir(os.path.join(e.path, "data", "tracks")))
    work = tempfile.mkdtemp(prefix="speeddreams-", dir=target)
    try:
        try:
            names = convert.convert(roots, work, step=step(start, .95, tr("Converting cars and tracks")))
        except ValueError as e:
            raise DataError(tr("Speed Dreams: {}", e)) from e
        files = {name: os.path.join(work, name) for name in names}
        files["LICENCE.TXT"] = os.path.join(FOLDER, "LICENCE.TXT")
        base = os.path.join(target, "SpeedDreams")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            part = .05 / len(formats)
            report = step(.95 + n * part, .95 + (n + 1) * part, tr("Writing {}", fmt.upper()))
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "SPEEDDREAMS", NOTE))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "SPEEDDREAMS"))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, "SPEEDDREAMS")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
