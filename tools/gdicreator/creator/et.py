"""Wolfenstein: Enemy Territory, the free game for several players by Splash Damage and id Software.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the engine.

The unchanged installer for Linux comes from a server of Splash Damage straight
to the computer of the player, who has to accept the licence in it. It is only
read, never run. A folder with the game or with its early test version, whose
only level is Fuel Dump, works as well.
"""

from __future__ import annotations

import os
import shutil
import sys
import tarfile
import tempfile
import zipfile
import zlib

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    for port in "rtcw", "et":
        sys.path.insert(0, os.path.join(HERE, "..", "..", "..", port, "tools"))

NAME = "Wolfenstein: Enemy Territory"
FOLDER = os.path.join(RESOURCES, "et")
NOTE = b"Wolfenstein: Enemy Territory for Dreamcast. Do not distribute: contains game data of id Software and Splash Damage.\r\n"
PAKS = ("pak0.pk3", "pak1.pk3", "pak2.pk3")
SOURCES = ("https://cdn.splashdamage.com/downloads/games/wet/et260b.x86_full.zip",)
SIZE = 275647724
SHA256 = "2a8fef8e8558efffcad658bb9a8b12df8740418b3514142350eba3b7641eb3e0"
ARCHIVE = 9455          # where in the installer the packed files start
LICENCE = "Docs/EULA_Wolfenstein_Enemy_Territory.txt"
LEVELS = ("battery", "fueldump", "goldrush", "oasis", "radar", "railgun")


def _unpack(path: str, data: str, accept, cancelled) -> None:
    """The licence comes before the game data in the archive."""
    accepted = False
    try:
        with zipfile.ZipFile(path) as z:
            name = next((n for n in z.namelist() if n.endswith(".run")), None)
            if not name:
                raise DataError(tr("The game data in {} is damaged.", path))
            with z.open(name) as f:
                f.read(ARCHIVE)
                with tarfile.open(fileobj=f, mode="r|gz") as tar:
                    for member in tar:
                        if cancelled():
                            raise Cancelled()
                        inner = member.name.removeprefix("./")
                        if inner == LICENCE:
                            text = tar.extractfile(member).read()
                            if not accept(text.decode("cp1252", "replace").replace("\r\n", "\n")):
                                raise Cancelled()
                            accepted = True
                            with open(os.path.join(data, "License.txt"), "wb") as out:
                                out.write(text)
                        elif inner.startswith("etmain/") and inner[7:] in PAKS:
                            if not accepted:
                                raise DataError(tr("The game data in {} is damaged.", path))
                            with tar.extractfile(member) as part, open(os.path.join(data, inner[7:] + ".part"), "wb") as out:
                                while block := part.read(1 << 20):
                                    if cancelled():
                                        raise Cancelled()
                                    out.write(block)
    except (zipfile.BadZipFile, tarfile.TarError, zlib.error, EOFError):
        raise DataError(tr("The game data in {} is damaged.", path)) from None
    if not all(os.path.isfile(os.path.join(data, p + ".part")) for p in PAKS):
        raise DataError(tr("The game data in {} is damaged.", path))
    for p in reversed(PAKS):        # the first one says that all are there
        os.replace(os.path.join(data, p + ".part"), os.path.join(data, p))


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the archives of the game, downloaded when they are not there yet. accept( licence text ) asks."""
    data = os.path.join(folder, "EnemyTerritory")
    if os.path.isfile(os.path.join(data, PAKS[0])):
        return data
    os.makedirs(data, exist_ok=True)
    path = os.path.join(data, "et260b.zip")
    if not (os.path.isfile(path) and os.path.getsize(path) == SIZE and demo._checksum(path, cancelled) == SHA256):
        demo._download(path, progress, line, cancelled, SOURCES, SIZE, SHA256)
    progress(.95, tr("Unpacking the game"))
    try:
        _unpack(path, data, accept, cancelled)
    finally:
        for p in PAKS:
            if os.path.isfile(old := os.path.join(data, p + ".part")):
                os.remove(old)
    os.remove(path)
    progress(1, tr("Done"))
    return data


def _names(folder: str) -> set[str]:
    """What the archives of the game in a folder hold; those of mods do not count."""
    names = set()
    for f in os.listdir(folder):
        if f.lower() in PAKS:
            try:
                with zipfile.ZipFile(os.path.join(folder, f)) as z:
                    names |= {n.lower() for n in z.namelist()}
            except zipfile.BadZipFile:
                raise DataError(tr("The game data in {} is damaged.", folder)) from None
    return names


def find(path: str) -> str | None:
    if os.path.isfile(path):
        path = os.path.dirname(os.path.abspath(path))
    for root, dirs, files in os.walk(path):
        if os.path.relpath(root, path).count(os.sep) >= 2:
            dirs[:] = []
        if any(f.lower() == PAKS[0] for f in files) and any(f"maps/{m}.bsp" in names for names in [_names(root)] for m in LEVELS):
            return root         # other games have a pak0.pk3, too, but not these levels
    return None


def list_maps(folder: str) -> list[str]:
    names = _names(folder)
    return ["maps/" + m for m in LEVELS if f"maps/{m}.bsp" in names]


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder with the game, "" downloads it and asks accept( licence )"""
    from etdata.convert import convert_pack
    start = 0.0
    if not source:
        start = .4
        source = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    os.makedirs(target, exist_ok=True)
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")

    def step(a, b, text):
        def report(done, total):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        report(0, 1)
        return report
    work = tempfile.mkdtemp(prefix="et-", dir=target)
    try:
        pak = os.path.join(work, PAKS[0])
        convert_pack(source, pak, None, step(start, .9, tr("Converting textures, models and sounds")),
                     lambda text: line(tr("Warning: {}", text)), levels=[os.path.basename(m) for m in maps or ()])
        files = {"etmain/" + PAKS[0]: pak}
        base = os.path.join(target, "EnemyTerritory_DC")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            part = .1 / len(formats)
            report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "ET_DC", NOTE))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "ET_DC"))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, "ET_DC")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
