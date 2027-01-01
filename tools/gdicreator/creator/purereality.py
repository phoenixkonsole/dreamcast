"""PureReality: a level of the player's own game with the Unreal Engine 4 as a place to live a day in.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the converter.

The program in resources/purereality, its people, texts and music are written for this project and hold nothing of any game. The game
is only read. What is encrypted stays so: the creator says it and stops.
"""

from __future__ import annotations

import os
import struct
import sys
import zlib

from . import image
from .build import FORMATS, FROZEN, HERE, RESOURCES, Cancelled, DataError
from .lang import tr

if not FROZEN:
    sys.path += [os.path.join(HERE, "..", "..", "..", "purereality", p) for p in ("convert", "scan", "vm", "demo")]

NAME = "PureReality"
FOLDER = os.path.join(RESOURCES, "purereality")
NOTE = b"PureReality for Dreamcast. Do not distribute: contains data of the game it was made from.\r\n"
MUSIC = ("TAG.PRM", "NACHT.PRM", "KAMPF.PRM")
NOTES = {"en": "NOTICE.TXT", "de": "HINWEIS.TXT"}
STEPS = {"search": "Looking for levels and people", "level": "Converting the level", "figures": "Converting people and their movements", "people": "Placing the people"}
NOTHING = {"level": "There is no level in this game that PureReality can read.",
           "figures": "There is no grown person with movements for standing and walking in this game. PureReality needs one.",
           "ground": "There is not enough ground to walk on in this level. Choose another one.",
           "room": "This level is too much for the memory of the Dreamcast. Choose another one."}


LEAST, GOOD = 1.5e9, 4e9                 # bytes of memory: below the first it cannot work, a large city needs nearly the second


def free_memory() -> int | None:
    """Bytes of memory that programs can still have, None if the system does not say"""
    try:
        if sys.platform == "win32":
            import ctypes

            class Status(ctypes.Structure):
                _fields_ = [("size", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [(n, ctypes.c_ulonglong) for n in ("all", "free", "all_page", "free_page", "all_virtual", "free_virtual", "more")]
            x = Status(size=ctypes.sizeof(Status))
            return int(x.free) if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(x)) else None
        with open("/proc/meminfo") as f:
            return next(int(row.split()[1]) * 1024 for row in f if row.startswith("MemAvailable"))
    except (OSError, ValueError, StopIteration, AttributeError):
        return None


def _choose():
    import choose                       # only when it is needed: it takes a moment
    return choose


def find(path: str) -> str | None:
    """the folder or file itself, when there is a game of this engine in it"""
    return path if path and _choose().data_of(path) else None


def _open(path):
    c = _choose()
    try:
        return c.source(c.data_of(path))
    except c.Encrypted as e:
        raise DataError(tr("This game is encrypted. PureReality does not open encrypted games.")) from e
    except (c.PakError, OSError, struct.error) as e:
        raise DataError(tr("PureReality cannot read this game: {}", e)) from e


def list_maps(folder: str) -> list[str]:
    try:
        source = _open(folder)
    except DataError:
        return []                       # build says why
    try:
        return _choose().levels(source)
    finally:
        source.close()


def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def notice() -> str:
    from . import lang
    return _read(NOTES.get(lang.current, NOTES["en"])).decode("utf-8").replace("\r\n", "\n")


def _convert(source, level, report) -> tuple[dict[str, bytes], str]:
    from . import lang
    c = _choose()
    try:
        files, name, _ = c.make(source, level, lang.current != "de", report)
        return files, name
    except c.Encrypted as e:
        raise DataError(tr("This game is encrypted. PureReality does not open encrypted games.")) from e
    except c.Nothing as e:
        raise DataError(tr(NOTHING[e.what])) from e
    except MemoryError as e:
        raise DataError(tr("The memory of this computer is not enough for this level. Close other programs or choose a smaller level.")) from e
    except (c.PakError, KeyError, ValueError, IndexError, struct.error, zlib.error, RecursionError) as e:
        raise DataError(tr("PureReality cannot read this game: {}", e)) from e


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: a .pak file or the folder of a game. maps: one level, or nothing for the largest"""
    if not find(source):
        raise DataError(tr("There is no game with the Unreal Engine 4 in this folder."))
    if maps and len(maps) > 1:
        raise DataError(tr("PureReality puts one level on a disc. Choose one."))
    free = free_memory()
    if free is not None and free < LEAST:
        raise DataError(tr("Only {} GB of memory are free, PureReality needs at least {}. Close other programs and try again.", f"{free / 1e9:.1f}", LEAST / 1e9))
    line(notice())
    if free is not None and free < GOOD:
        line(tr("Only {} GB of memory are free. Large levels need up to {}: if it becomes slow, close other programs.", f"{free / 1e9:.1f}", int(GOOD / 1e9)))
    os.makedirs(target, exist_ok=True)

    def report(part, what):
        if cancelled():
            raise Cancelled()
        progress(.9 * part, tr(STEPS[what]))
    game = _open(source)
    try:
        files, level = _convert(game, maps[0] if maps else None, report)
    finally:
        game.close()
    line(tr("Level: {}", level))
    files["NOTICE.TXT"] = _read("NOTICE.TXT")
    for name in MUSIC:
        files[name] = _read(name)
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")
    short = "".join(x for x in level.rsplit("/", 1)[-1] if x.isascii() and (x.isalnum() or x in "_-"))[:40]
    base = os.path.join(target, "PureReality-" + (short or "Level"))
    formats = [f for f in FORMATS if f in formats]
    made = []
    for n, fmt in enumerate(formats):
        part = .1 / len(formats)

        def step(done, total=1, start=.9 + n * part, text=tr("Writing {}", fmt.upper())):
            if cancelled():
                raise Cancelled()
            progress(min(start + part * done / max(total, 1), start + part), text)
        if fmt == "gdi":
            made.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, step, "PUREREALITY", NOTE))
        elif fmt == "cdi":
            made.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, step, "PUREREALITY"))
        else:
            made += image.write_cd_tracks(base, files, boot, ip_bin, step, "PUREREALITY")
    progress(1, tr("Done"))
    return made
