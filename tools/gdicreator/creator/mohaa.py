"""Medal of Honor: Allied Assault, from the free demo for a single player.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

The unchanged CD image comes from the Internet Archive straight to the
computer of the player, who has to accept the terms in it. Its installer is
only read, never run.
"""

from __future__ import annotations

import contextlib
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
    sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "mohaa", "tools"))

NAME = "Medal of Honor: Allied Assault"
FOLDER = os.path.join(RESOURCES, "mohaa")
NOTE = b"Medal of Honor: Allied Assault DEMO for Dreamcast. Do not distribute: contains game data of Electronic Arts.\r\n"
DEMO = "EA_MOHAA_SP_Demo.iso"
SIZE = 186415104
SHA256 = "91164ed9ac3341dd2f0b524964870468af7c75b60b7ea83222afdf6f42a7c548"
SOURCES = ("https://archive.org/download/ea-mohaa-sp-demo/" + DEMO,)
MAP, VERSION = "maps/m3l3.bsp", b"2015\x12\0\0\0"
DATA = tuple(f"Pak{i}.pk3" for i in range(8))
MUSIC = "mus_06a_mystery.mp3"           # voices and music lie beside the archives; this comes last
TERMS = "README.TXT", b"Legal Information"      # the demo has no other licence


def _terms(text: bytes) -> str:
    start = text.find(TERMS[1])
    if start < 0:
        raise DataError(tr("The demo could not be downloaded: {}", TERMS[0]))
    return "Medal of Honor Allied Assault(tm) Demo\n\n" + text[start:].decode("cp1252", "replace").replace("\r\n", "\n").strip() + "\n"


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the archives and sounds of the demo, downloaded when they are not there yet. accept( terms ) asks."""
    from mohdata import installer
    data = os.path.join(folder, "MohaaDemo")
    if all(os.path.isfile(os.path.join(data, n)) for n in (*DATA, os.path.join("sound", MUSIC))):
        return data
    os.makedirs(data, exist_ok=True)
    path = os.path.join(data, DEMO)
    if not (os.path.isfile(path) and demo._checksum(path, cancelled) == SHA256):
        demo._download(path, progress, line, cancelled, SOURCES, SIZE, SHA256)
    with open(path, "rb") as f:
        disc = installer.Iso(f)
        text = _terms(disc.read(TERMS[0]))
        if not accept(text):
            raise Cancelled()
        with open(os.path.join(data, "License.txt"), "w", encoding="utf-8") as out:
            out.write(text)
        cabinets, done = installer.Cabinets(disc), 0

        def step(size):
            nonlocal done
            if cancelled():
                raise Cancelled()
            done += size
            progress(min(.95 + .05 * done / SIZE, 1), tr("Unpacking the demo"))
        sounds = sorted((os.path.basename(n) for n in cabinets.files if n.endswith((".wav", ".mp3"))), key=lambda n: (n == MUSIC, n))
        os.makedirs(os.path.join(data, "sound"), exist_ok=True)
        for name in (*DATA, *sounds):
            target = os.path.join(data, "sound", name) if name in sounds else os.path.join(data, name)
            with open(target + ".part", "wb") as out:
                cabinets.extract(name, out, step)
            os.replace(target + ".part", target)
    os.remove(path)
    progress(1, tr("Done"))
    return data


def find(path: str) -> str | None:
    if os.path.isfile(path):
        path = os.path.dirname(os.path.abspath(path))
    for root, dirs, files in os.walk(path):
        if os.path.relpath(root, path).count(os.sep) >= 2:
            dirs[:] = []
        for name in files:
            if not name.lower().endswith(".pk3"):
                continue
            try:
                with zipfile.ZipFile(os.path.join(root, name)) as z:
                    names = {n.lower(): n for n in z.namelist()}
                    if MAP in names:
                        with z.open(names[MAP]) as f:
                            if f.read(8) == VERSION:
                                return root
                    elif "maps/m1l1.bsp" not in names:
                        continue
            except (OSError, zipfile.BadZipFile):
                continue
            raise DataError(tr("Only the free demo of Medal of Honor: Allied Assault works, not the full game."))
    return None


def list_maps(folder: str) -> list[str]:
    return []           # the demo has one level


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder with the demo, "" downloads it and asks accept( terms )"""
    from mohdata import make
    start = 0.0
    if not source:
        start = .4
        source = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    return images(source, target, formats, progress, cancelled, start, make.FILES, "MedalOfHonor", "MOHAA_DC", NOTE, _read)


def images(source, target, formats, progress, cancelled, start, names, title, label, note, _read) -> list[str]:
    """also for Spearhead. start: the part of the progress already done, names: the files on the disc"""
    from mohdata import make
    os.makedirs(target, exist_ok=True)
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")

    def step(a, b, text):
        def report(done, total=1):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        report(0, 1)
        return report
    work = tempfile.mkdtemp(prefix="mohaa-", dir=target)
    try:
        text = tr("Converting textures, models and sounds")
        with contextlib.redirect_stdout(io.StringIO()):
            make.main(source, work, step=lambda a, b: step(start + (.9 - start) * a, start + (.9 - start) * b, text))
        files = {name: os.path.join(work, *name.split("/")) for name in names}
        base = os.path.join(target, title)
        formats = [f for f in FORMATS if f in formats]
        made = []
        for n, fmt in enumerate(formats):
            part = .1 / len(formats)
            report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
            if fmt == "gdi":
                made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, label, note))
            elif fmt == "cdi":
                made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, label))
            else:
                made += image.write_cd_tracks(base, files, boot, ip_bin, report, label)
    except (ValueError, zipfile.BadZipFile) as e:
        raise DataError(str(e))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
