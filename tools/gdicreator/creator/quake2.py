"""Quake II, from the free demo.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the converter.

The unchanged installer comes from public servers straight to the computer of
the player, who has to accept the licence in it. It is a program with a .zip
behind it: it is only read, never run. kingpin.py shares what is here.
"""

from __future__ import annotations

import os
import shutil
import struct
import sys
import tempfile
import zipfile

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "quake2", "tools"))

NAME = "Quake II"
KEY = "quake2"
NOTE = b"Quake II DEMO for Dreamcast. Do not distribute: contains game data of id Software.\r\n"
PAK = "pak0.pak"
FILE = "q2-314-demo-x86.exe"
SOURCES = ("https://deponie.yamagi.org/quake2/idstuff/" + FILE,
           "https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/quake2/" + FILE)
SIZE = 39015499
SHA256 = "7ace5a43983f10d6bdc9d9b6e17a1032ba6223118d389bd170df89b945a04a1e"
DATA = "Quake2Demo"                     # folder for what is downloaded
INSIDE = "install/data/baseq2/"         # where the game is in the installer
LICENCE, FROM = "license.txt", ""       # and its licence, from this line on
ONE, FULL = "maps/demo1.bsp", "maps/base1.bsp"      # a level of the demo, and one that only the whole game has
WRONG = "This is the full version of Quake II. Only the free demo works."
TARGET, VOLUME = "Quake2", "QUAKE2_DC"
ONLINE = "online.txt"                   # where games in the internet are found, see quake2/online/README.md
SKIP = (".dll", ".exe", ".bmp", ".ico")


def unpack(game, installer: str, folder: str, accept, progress, cancelled) -> None:
    """The game out of the installer; the archive comes last, so that a folder with it is complete."""
    try:
        with zipfile.ZipFile(installer) as z:
            names = {i.filename.lower().replace("\\", "/"): i for i in z.infolist() if not i.is_dir()}
            text = z.read(names[game.LICENCE])
            shown = text.decode("cp1252", "replace").replace("\r\n", "\n")
            at = shown.find(game.FROM)
            if at < 0:
                raise KeyError(game.FROM)
            if not accept(shown[at:].lstrip()):
                raise Cancelled()
            with open(os.path.join(folder, "License.txt"), "wb") as f:
                f.write(text)
            wanted = [n for n in names if n.startswith(game.INSIDE) and ".." not in n.split("/") and ":" not in n
                      and not n.endswith(SKIP)]
            wanted.sort(key=lambda n: (n == game.INSIDE + PAK, n))
            whole, done = sum(names[n].file_size for n in wanted), 0
            if not wanted or wanted[-1] != game.INSIDE + PAK:
                raise KeyError(PAK)
            for n in wanted:
                path = os.path.join(folder, *n[len(game.INSIDE):].split("/"))
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with z.open(names[n]) as f, open(path + ".part", "wb") as out:
                    while block := f.read(demo.BLOCK):
                        if cancelled():
                            raise Cancelled()
                        out.write(block)
                        done += len(block)
                        progress(.95 + .05 * done / whole, tr("Unpacking the demo"))
                os.replace(path + ".part", path)
    except (zipfile.BadZipFile, KeyError) as e:
        raise DataError(tr("The demo could not be downloaded: {}", e)) from None


def fetch_demo(game, folder, accept, progress, line, cancelled) -> str:
    data = os.path.join(folder, game.DATA)
    if os.path.isfile(os.path.join(data, PAK)):
        return data
    os.makedirs(data, exist_ok=True)
    installer = os.path.join(data, "demo.exe")
    if not (os.path.isfile(installer) and os.path.getsize(installer) == game.SIZE and demo._checksum(installer, cancelled) == game.SHA256):
        demo._download(installer, progress, line, cancelled, game.SOURCES, game.SIZE, game.SHA256)
    unpack(game, installer, data, accept, progress, cancelled)
    os.remove(installer)
    progress(1, tr("Done"))
    return data


def _names(path: str) -> set[str]:
    with open(path, "rb") as f:
        magic, at, size = struct.unpack("<4s2i", f.read(12))
        if magic != b"PACK" or at < 0 or size < 0:
            raise ValueError(path)
        f.seek(at)
        return {n.split(b"\0")[0].decode("latin-1").lower() for n, _ in struct.iter_unpack("<56s8s", f.read(size // 64 * 64))}


def find_demo(game, path: str) -> str | None:
    if os.path.isfile(path):
        path = os.path.dirname(os.path.abspath(path))
    for root, dirs, files in os.walk(path):
        if os.path.relpath(root, path).count(os.sep) >= 3:
            dirs[:] = []
        name = next((f for f in files if f.lower() == PAK), None)
        if not name:
            continue
        try:
            names = _names(os.path.join(root, name))
        except (struct.error, ValueError):
            continue                    # other games have a pak0.pak, too
        if game.FULL in names:
            raise DataError(tr(game.WRONG))
        if game.ONE in names:
            return root
    return None


def read(game, name: str) -> bytes:
    with open(os.path.join(RESOURCES, game.KEY, name), "rb") as f:
        return f.read()


def online(target: str) -> str:
    """online.txt of the player in the folder of the images, else the one that comes with the creator"""
    own = os.path.join(target, ONLINE)
    return own if os.path.isfile(own) else os.path.join(RESOURCES, KEY, ONLINE)


def program_for_pcs(game, target: str, data: str, net: str) -> str:
    """a folder with the same game for Windows and Linux: they play together with the console"""
    folder = os.path.join(target, game.TARGET + "_PC")
    os.makedirs(folder, exist_ok=True)
    with zipfile.ZipFile(os.path.join(RESOURCES, game.KEY, "pc.zip")) as z:
        for i in z.infolist():
            path = z.extract(i, folder)
            os.chmod(path, i.external_attr >> 16 & 0o777 or 0o644)
    shutil.copyfile(net, os.path.join(folder, ONLINE))
    shutil.move(data, os.path.join(folder, "data.q2d"))
    return folder


def build_disc(game, source, target, formats, progress, line, cancelled, accept) -> list[str]:
    from q2data.convert import convert_folder
    start = 0.0
    if not source:
        start = .3
        source = game.fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    os.makedirs(target, exist_ok=True)
    boot, ip_bin = game._read("1ST_READ.BIN"), game._read("IP.BIN")

    def step(a, b, text):
        def report(done, total):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        report(0, 1)
        return report
    work = tempfile.mkdtemp(prefix=game.KEY + "-", dir=target)
    try:
        data = os.path.join(work, "data.q2d")
        try:
            convert_folder(source, data, None, step(start, .9, tr("Converting textures, models and sounds")),
                           lambda text: line(tr("Warning: {}", text)))
        except (KeyError, ValueError, struct.error) as e:
            raise DataError(tr("The game data in {} is damaged.", source)) from e
        net = online(target)
        files = {"data.q2d": data, ONLINE: net}
        base = os.path.join(target, game.TARGET)
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            part = .1 / len(formats)
            report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, game.VOLUME, game.NOTE))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, game.VOLUME))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, game.VOLUME)
        made.append(program_for_pcs(game, target, data, net))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made


# ---- the same names in every game
_this = sys.modules[__name__]


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the archive of the demo, downloaded when it is not there yet. accept( licence text ) asks."""
    return fetch_demo(_this, folder, accept, progress, line, cancelled)


def find(path: str) -> str | None:
    return find_demo(_this, path)


def list_maps(folder: str) -> list[str]:
    return []           # the levels follow each other


def _read(name: str) -> bytes:
    return read(_this, name)


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder with the demo, "" downloads it and asks accept( licence )"""
    return build_disc(_this, source, target, formats, progress, line, cancelled, accept)
