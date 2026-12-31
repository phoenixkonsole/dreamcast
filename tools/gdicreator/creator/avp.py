"""Aliens versus Predator (1999), from its three free demos.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the converter.

The programs in resources/avp come from the source code by Rebellion, which is
for non-commercial use only: they are programs of their own and no part of this
one. The unchanged archives of the demos come from archive.org straight to the
computer of the player; they are only read, never run.
"""

from __future__ import annotations

import multiprocessing
import os
import struct
import sys
import zipfile

from . import demo, image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "avp", "tools"))

NAME = "Aliens versus Predator"
FOLDER = os.path.join(RESOURCES, "avp")
NOTE = b"Aliens versus Predator DEMO for Dreamcast. Game by Rebellion, not for sale. Do not distribute: contains game data.\r\n"
DATA = "AvPDemos"                       # folder for what is downloaded
SERVER = "https://archive.org/download/"
DEMOS = (                               # file, address, size, SHA-256
    ("AliensVersusPredator-MarineDemo.zip", SERVER + "AliensVersusPredatorMarineDemo/AliensVersusPredator-MarineDemo.zip",
     60027665, "cd58e2a116f1a885eb88ce8287d0b398f3ea4f888a59a360a6c541fd4583b954"),
    ("AliensVersusPredator-AlienDemo.zip", SERVER + "AliensVersusPredatorAlienDemo/AliensVersusPredator-AlienDemo.zip",
     60875186, "83f819a961435050e1e5dcd6084bc40764a7977f533cdc721ad59c1d276ff99b"),
)
# The Predator demo of October 1998 is only there unpacked on the discs of two magazines. Just its files are read, not
# the whole disc: pieces of the image that start at a sector and may hold several files one after the other.
PREDATOR = "AliensVersusPredator-PredatorDemo.zip"
DISCS = (SERVER + "pcgamer-disc-4.7-jan-1999/PCGAMER%20Disc%204.7%20JAN%201999.iso", SERVER + "LEVEL0199R/LEVEL0199R.iso")
SECTOR = 2048
PIECES = (                              # first sector on each of the discs, size, SHA-256, files: first sector in the piece, size
    ((28690, 89577), 36748, "ea3e69e46776fd91ddffc1bc4fb7496c2fc7b3fa8973823e7bf4059c2fe7155d", (
        ("ENGLISH.txt", 0, 36748),)),
    ((28908, 89795), 6673020, "dbc00141da9c9d6b4bbb13bdff9400f7ae5ecd620dab035c9bf855e2e0cc95fc", (
        ("avp_huds/hnpcalien.rif", 0, 838560), ("avp_huds/hnpcmarine.RIF", 410, 2575672),
        ("avp_huds/pred_hud.RIF", 1668, 503244), ("avp_huds/predator.rif", 1914, 115256),
        ("avp_rifs/Invasion_P.RIF", 1971, 2636412),)),
    ((39000, 99887), 2678561, "ee83e9ee1dde5f45a407772bb8b4c80331c1214abe0456153a5527f3896e97e1", (
        ("fastfile/Common.FFL", 0, 2678561),)),
    ((40308, 108731), 429, "f33e5eb771082b2e141514cf3988716c3c13dc55ceca0341b86de875fa30ada3", (
        ("fastfile/ffinfo.txt", 0, 429),)),
    ((40309, 101195), 15432924, "46093e3f7291d1cf2494fe93717888acd7a71ca8210ed40384a30c528d0597b5", (
        ("fastfile/Snd15.FFL", 0, 1346080), ("fastfile/Snd25.FFL", 658, 215104), ("fastfile/Snd26.FFL", 764, 161948),
        ("fastfile/Snd27.FFL", 844, 143660), ("fastfile/Tex1.FFL", 915, 1826848), ("fastfile/Tex15.FFL", 1808, 1798820),
        ("fastfile/Tex25.FFL", 2687, 126336), ("fastfile/Tex28.FFL", 2749, 832272), ("fastfile/Tex29.FFL", 3156, 2530388),
        ("fastfile/Tex30.FFL", 4392, 374144), ("fastfile/Tex33.FFL", 4575, 344432), ("fastfile/Tex35.FFL", 4744, 144584),
        ("fastfile/Tex39.FFL", 4815, 159064), ("fastfile/Tex40.FFL", 4893, 5412060),)),
)
PROGRAMS = {"marine": "MARINE.BIN", "alien": "ALIEN.BIN", "predator": "PREDATOR.BIN"}      # the first one there starts, it can start the others
FULL = "This is the full version of Aliens versus Predator. Only the free demos work."
MARKS = {"avp_rifs/invasion.rif": "marine", "avp_rifs/invasion_a.rif": "alien", "avp_rifs/invasion_p.rif": "predator"}
WHOLE = ("avp_rifs/temple.rif", "avp_rifs/derelict.rif")


class Demo:
    """The files of a demo in a folder, or in its .zip"""

    def __init__(self, path: str, names: dict[str, str]):
        self.path, self.names = path, names         # name with / as in the folder of the demo: name as it is there
        low = {n.lower() for n in names}
        if low & set(WHOLE):
            raise DataError(tr(FULL))
        self.game = next(game for mark, game in MARKS.items() if mark in low)

    def read(self, name: str) -> bytes:
        if os.path.isdir(self.path):
            with open(os.path.join(self.path, self.names[name]), "rb") as f:
                return f.read()
        with zipfile.ZipFile(self.path) as z:
            return z.read(self.names[name])


def _below(names) -> list[dict[str, str]]:
    """the demos among these names with /, which may be in a folder: name in the demo, name here"""
    found = []
    for name in names:
        mark = next((m for m in MARKS if name.lower().endswith(m)), None)
        if mark and name.lower()[:-len(mark)][-1:] in ("", "/"):
            top = name[:-len(mark)]
            found.append({n[len(top):]: n for n in names if n.startswith(top)})
    return found


def demos(path: str) -> dict[str, Demo]:
    """marine, alien, predator: what is there in this folder, in folders in it, and in .zip files"""
    if not path:
        return {}
    if os.path.isfile(path):
        path = os.path.dirname(os.path.abspath(path))
    found, names = [], []
    for root, dirs, files in os.walk(path):
        depth = os.path.relpath(root, path).count(os.sep) + (os.path.relpath(root, path) != ".")
        if depth >= 3:
            dirs[:] = []
        for f in files:
            full = os.path.join(root, f)
            names.append(os.path.relpath(full, path).replace(os.sep, "/"))
            if f.lower().endswith(".zip") and depth < 2:
                try:
                    with zipfile.ZipFile(full) as z:
                        found += [Demo(full, d) for d in _below([i.filename for i in z.infolist() if not i.is_dir()])]
                except (zipfile.BadZipFile, OSError):
                    pass                # something else
    found += [Demo(path, d) for d in _below(names)]
    return {d.game: d for d in found}


def _predator(path: str, progress, line, cancelled):
    """makes the .zip of the Predator demo from pieces of a disc"""
    whole, done, parts = sum(piece[1] for piece in PIECES), 0, []
    for i, (sectors, size, sha256, _) in enumerate(PIECES):
        part = f"{path}.{i + 1}"
        parts.append(part)
        if not (os.path.isfile(part) and os.path.getsize(part) == size and demo._checksum(part, cancelled) == sha256):
            for url, sector in zip(DISCS, sectors):
                try:
                    demo._download(part, lambda got, text: progress((done + got * size) / whole, text), line, cancelled,
                                   (url,), size, sha256, sector * SECTOR)
                    break
                except DataError:
                    if url == DISCS[-1]:
                        raise
        done += size
    with zipfile.ZipFile(path + ".part", "w", zipfile.ZIP_DEFLATED) as z:
        for part, (_, _, _, files) in zip(parts, PIECES):
            with open(part, "rb") as f:
                for name, sector, size in files:
                    f.seek(sector * SECTOR)
                    z.writestr(name, f.read(size))
    os.replace(path + ".part", path)
    for part in parts:
        os.remove(part)


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the archives of the demos, downloaded when they are not there yet. accept( licence text ) asks."""
    data = os.path.join(folder, DATA)
    there = demos(data)
    if len(there) == len(PROGRAMS):
        return data
    if not accept(_read("LICENCE.TXT").decode("utf-8")):
        raise Cancelled()
    os.makedirs(data, exist_ok=True)
    pieces = sum(piece[1] for piece in PIECES)
    whole, done = sum(size for _, _, size, _ in DEMOS) + pieces, 0
    for name, url, size, sha256 in DEMOS:
        path = os.path.join(data, name)
        if not (os.path.isfile(path) and os.path.getsize(path) == size and demo._checksum(path, cancelled) == sha256):
            demo._download(path, lambda part, text: progress((done + part * size) / whole, text), line, cancelled, (url,), size, sha256)
        done += size
    if "predator" not in there:
        _predator(os.path.join(data, PREDATOR), lambda part, text: progress((done + part * pieces) / whole, text), line, cancelled)
    progress(1, tr("Done"))
    return data


def find(path: str) -> str | None:
    return path if demos(path) else None


def list_maps(folder: str) -> list[str]:
    return []           # each demo has one level


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def _convert(d: Demo, progress) -> dict[str, bytes]:
    from avpdata import convert
    try:
        with multiprocessing.get_context("spawn").Pool(max(1, min(os.cpu_count() or 1, 8))) as pool:
            return convert.convert(list(d.names), d.read, progress, pool)
    except convert.DataError as e:
        raise DataError(tr("The game data in {} is damaged.", d.path)) from e
    except (KeyError, ValueError, IndexError, struct.error, zipfile.BadZipFile) as e:
        raise DataError(tr("The game data in {} is damaged.", d.path)) from e


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder with one or more of the demos, "" downloads them and asks accept( licence )"""
    start = 0.0
    if not source:
        start = .5
        source = fetch(target, accept, lambda part, text: progress(start * part, text), line, cancelled)
    there = demos(source)
    if not there:
        raise DataError(tr("There is no demo of Aliens versus Predator in this folder."))
    os.makedirs(target, exist_ok=True)

    def step(a, b, text):
        def report(done, total=1):
            if cancelled():
                raise Cancelled()
            progress(min(a + (b - a) * done / max(total, 1), b), text)
        report(0, 1)
        return report
    games = [g for g in PROGRAMS if g in there]
    files = {"LICENCE.TXT": _read("LICENCE.TXT")}
    for i, game in enumerate(games):
        a, b = (start + (.9 - start) * k / len(games) for k in (i, i + 1))
        report = step(a, b, tr("Converting textures, models and sounds"))
        for name, data in _convert(there[game], lambda part, text: report(part)).items():
            files[game + "/" + name] = data
        files[PROGRAMS[game]] = _read(PROGRAMS[game])
    boot, ip_bin = files[PROGRAMS[games[0]]], _read("IP.BIN")
    base = os.path.join(target, "AliensVersusPredator")
    formats = [f for f in FORMATS if f in formats]
    made = []
    for n, fmt in enumerate(formats):
        part = .1 / len(formats)
        report = step(.9 + n * part, .9 + (n + 1) * part, tr("Writing {}", fmt.upper()))
        if fmt == "gdi":
            made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "AVP_DC", NOTE))
        elif fmt == "cdi":
            made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "AVP_DC"))
        else:
            made += image.write_cd_tracks(base, files, boot, ip_bin, report, "AVP_DC")
    progress(1, tr("Done"))
    return made
