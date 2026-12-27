"""Redline Atlas, the racing game in redline/, with tracks, cars, sounds and music from games the player has.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

The game is complete without any of them. The creator downloads two free demos
or takes a folder of the player with games or .zip files. Nothing in them is run.
"""

from __future__ import annotations

import os
import shutil
import sys
import tempfile
import zipfile

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "redline", "tools"))

NAME = "Redline Atlas"
FOLDER = os.path.join(RESOURCES, "redline")
NOTE = b"Redline Atlas for Dreamcast. With tracks or cars of another game on it: do not distribute.\r\n"
KINDS = (".trk", ".col", ".frd", ".qfs", ".fsh", ".viv", ".geo", ".hrz", ".ini", ".bnk", ".mus", ".map", ".lin", ".asf",
         ".can", ".ffn", ".eng", ".ger")
FILMS = (".tgq", ".tgv", ".tqi", ".uv", ".uv2", ".mad", ".wve", ".dct", ".cmv")          # as in rdata/film.py
COMMON = ("UI.BIN", "MUSIC.BIN", "CHASE.BIN")
MOST = 1 << 30                          # bytes to unpack
# free demos for the PC, both plain archives: name here, address, size, SHA-256
DEMOS = (("nfs3demo.zip", "https://archive.org/download/need-for-speed-demo-coll-windows/nfs03demo.zip", 17251623,
          "f06e7a630f528d3f3b664fec37144f7a6f46cf0d8a1645e68b4943c7ada160c4"),
         ("nfs2demo.zip", "https://archive.org/download/NFS2SEA/NFS2SEA.EXE", 6691360,
          "6a5e737716d184699ae9d0df1deeb4d357a70fb3f94f5ba78d299a60d205c3e1"))
README, LEGAL = "setup/english/readme.txt", b"LEGAL\r\n====="      # the demos have no other terms of their maker


def _terms(path: str) -> str:
    with zipfile.ZipFile(path) as z:
        text = next((z.read(n) for n in z.namelist() if n.lower() == README), b"")
    start = text.find(LEGAL)
    if start < 0:
        raise DataError(tr("The demo could not be downloaded: {}", README))
    return ("Need for Speed III: Hot Pursuit, Need for Speed II Special Edition\n\n" +
            tr("The demos contain no licence by Electronic Arts, only this note:") + "\n\n" +
            text[start:].decode("cp1252", "replace").replace("\r\n", "\n").strip() + "\n")


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the demos, downloaded when they are not there yet. accept( terms ) asks."""
    data = os.path.join(folder, "RedlineDemos")
    seen = os.path.join(data, "License.txt")            # written once the player has accepted
    os.makedirs(data, exist_ok=True)
    whole, done = sum(d[2] for d in DEMOS), 0
    for name, url, size, sha256 in DEMOS:
        path = os.path.join(data, name)
        if not (os.path.isfile(path) and os.path.getsize(path) == size and demo._checksum(path, cancelled) == sha256):
            demo._download(path, lambda part, text, done=done, size=size: progress((done + part * size) / whole, text), line, cancelled,
                           (url,), size, sha256)
        done += size
    if not os.path.isfile(seen):
        text = _terms(os.path.join(data, DEMOS[0][0]))
        if not accept(text):
            raise Cancelled()
        with open(seen, "w", encoding="utf-8") as f:
            f.write(text)
    progress(1, tr("Done"))
    return data


def _zips(path: str) -> list[str]:
    """archives with tracks, cars or music, in the folder itself"""
    if os.path.isfile(path):
        names = [path]
    else:
        names = [os.path.join(path, n) for n in sorted(os.listdir(path))] if os.path.isdir(path) else []
    out = []
    for name in names:
        if name.lower().endswith(".zip"):
            try:
                with zipfile.ZipFile(name) as z:
                    if any(n.lower().endswith((".trk", ".frd", ".viv", ".geo", ".mus", ".asf") + FILMS) for n in z.namelist()):
                        out.append(name)
            except (OSError, zipfile.BadZipFile):
                continue
    return out


def _unpack(name: str, folder: str, cancelled):
    """only what the converter reads"""
    total = 0
    with zipfile.ZipFile(name) as z:
        for info in z.infolist():
            if cancelled():
                raise Cancelled()
            parts = [p for p in info.filename.replace("\\", "/").split("/") if p not in ("", ".")]
            if info.is_dir() or not parts or ".." in parts or ":" in info.filename or not parts[-1].lower().endswith(KINDS + FILMS):
                continue
            total += info.file_size
            if total > MOST:
                raise DataError(tr("This archive is too large: {}", name))
            target = os.path.join(folder, *parts)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with z.open(info) as a, open(target, "wb") as b:
                shutil.copyfileobj(a, b)


def find(path: str) -> str | None:
    from rdata import make
    if os.path.isfile(path):
        return path if _zips(path) else None
    return path if _zips(path) or make.has_data(path) else None


def list_maps(folder: str) -> list[str]:
    return []           # everything fits


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder or .zip with tracks and cars, "" downloads the demos and asks
    accept( terms ), or takes our own only when there is no accept"""
    from rdata import make
    start = 0
    if not source and accept:
        start, report_all = .4, progress
        source = fetch(target, accept, lambda part, text: report_all(start * part, text), line, cancelled)

        def progress(part, text):
            report_all(start + (1 - start) * part, text)
    if source and not find(source):
        raise DataError(tr("No tracks or cars that {} can read were found here. It reads those of Need for Speed II, II SE, III "
                           "and High Stakes for the PC.", NAME))
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="redline-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        folders, data = [], os.path.join(work, "disc")
        if source:
            text = tr("Unpacking the archives")
            step(0, text)
            for i, name in enumerate(_zips(source)):
                folders.append(os.path.join(work, f"zip{i}"))
                os.mkdir(folders[-1])
                try:
                    _unpack(name, folders[-1], cancelled)
                except (zipfile.BadZipFile, RuntimeError, NotImplementedError) as e:        # damaged, with a password
                    raise DataError(f"{os.path.basename(name)}: {e}")
            if os.path.isdir(source):
                folders.append(source)
        text = tr("Converting tracks and cars")
        names = make.build(data, folders, line, lambda part: step(.05 + .85 * part, text))
        files = {n: os.path.join(data, n) for n in names} | {n: os.path.join(FOLDER, n) for n in COMMON}
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            boot = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        base = os.path.join(target, "RedlineAtlas")
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(.9 + .1 * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "REDLINE", NOTE))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "REDLINE"))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, "REDLINE")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
