"""Return to Castle Wolfenstein, from the free demo for a single player.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the engine.

The unchanged installer comes from public servers straight to the computer of
the player, who has to accept the licence in it. It is only read, never run.
"""

from __future__ import annotations

import io
import os
import shutil
import sys
import tempfile
import zipfile

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "rtcw", "tools"))

NAME = "Return to Castle Wolfenstein"
FOLDER = os.path.join(RESOURCES, "rtcw")
NOTE = b"Return to Castle Wolfenstein DEMO for Dreamcast. Do not distribute: contains game data of id Software.\r\n"
PAK = "pak0.pk3"
# two editions of the demo with the same levels: addresses, size, SHA-256 and
# where in the installer the licence and the archive start
EDITIONS = (
    ("https://archive.org/download/WolfSPDemo/Wolf_SPDemo.exe", 118123521,
     "ec97a38a53c419a5ed02adb615a380f64980347b40ec9a7987a182d9b5ed9f5b", 116562, 5755370),
    ("https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/wolf/win32/wolf_spdemo.exe", 119639120,
     "bb92239488dc40459d68ecd8dffba7eda4824c41bd911e1483c85efe60eab035", 116553, 5807104),
)


def _inflate(data: bytes, at: int, out) -> None:
    from rtcwdata.unwise import inflate
    if not inflate(data, at, out):
        raise DataError(tr("The demo could not be downloaded: {}", tr("the checksum is wrong")))


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the archive of the demo, downloaded when it is not there yet. accept( licence text ) asks."""
    data = os.path.join(folder, "WolfensteinDemo")
    pak = os.path.join(data, PAK)
    if os.path.isfile(pak):
        return data
    os.makedirs(data, exist_ok=True)
    for n, (url, size, sha256, licence, archive) in enumerate(EDITIONS):
        path = os.path.join(data, f"demo{n + 1}.exe")
        try:
            if not (os.path.isfile(path) and os.path.getsize(path) == size and demo._checksum(path, cancelled) == sha256):
                demo._download(path, progress, line, cancelled, (url,), size, sha256)
            break
        except DataError:
            if n == len(EDITIONS) - 1:
                raise
    with open(path, "rb") as f:
        installer = f.read()
    text = io.BytesIO()
    _inflate(installer, licence, text)
    if not accept(text.getvalue().decode("cp1252", "replace").replace("\r\n", "\n")):
        raise Cancelled()
    progress(.95, tr("Unpacking the demo"))
    with open(os.path.join(data, "License.txt"), "wb") as f:
        f.write(text.getvalue())
    with open(pak + ".part", "wb") as f:
        _inflate(installer, archive, f)
    os.replace(pak + ".part", pak)
    for n in range(len(EDITIONS)):
        for end in ("", ".part"):
            if os.path.isfile(old := os.path.join(data, f"demo{n + 1}.exe{end}")):
                os.remove(old)
    progress(1, tr("Done"))
    return data


def find(path: str) -> str | None:
    if os.path.isfile(path):
        path = os.path.dirname(os.path.abspath(path))
    for root, dirs, files in os.walk(path):
        if os.path.relpath(root, path).count(os.sep) >= 2:
            dirs[:] = []
        name = next((f for f in files if f.lower() == PAK), None)
        if not name:
            continue
        try:
            with zipfile.ZipFile(os.path.join(root, name)) as z:
                names = {n.lower() for n in z.namelist()}
        except zipfile.BadZipFile:
            raise DataError(tr("The game data in {} is damaged.", root)) from None
        if "maps/escape1.bsp" in names:         # other games have a pak0.pk3, too
            if "maps/escape2.bsp" in names:
                raise DataError(tr("This is the full version of Return to Castle Wolfenstein. Only the free demo works."))
            return root
    return None


def list_maps(folder: str) -> list[str]:
    return []           # the levels follow each other


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder with the demo, "" downloads it and asks accept( licence )"""
    from rtcwdata.convert import convert_pack
    start = 0.0
    if not source:
        start = .3
        source = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    os.makedirs(target, exist_ok=True)
    name = next(f for f in os.listdir(source) if f.lower() == PAK)
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")

    def step(a, b, text):
        def report(done, total):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        report(0, 1)
        return report
    work = tempfile.mkdtemp(prefix="rtcw-", dir=target)
    try:
        pak = os.path.join(work, PAK)
        convert_pack(os.path.join(source, name), pak, None, step(start, .9, tr("Converting textures, models and sounds")),
                     lambda text: line(tr("Warning: {}", text)))
        files = {"demomain/" + PAK: pak}
        base = os.path.join(target, "Wolfenstein")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            part = .1 / len(formats)
            report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "RTCW_DC", NOTE))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "RTCW_DC"))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, "RTCW_DC")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
