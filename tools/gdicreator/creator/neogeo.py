"""The Neo Geo emulator in neogeo/ with any number of games of the player, or alone for discs of the Neo Geo CD.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the program.

Takes files and folders: cartridges as .neo or as a set of ROMs (ZIP or a folder with p1, s1, m1, v1, c1, c2 ...), and
images of discs for the Neo Geo CD (CUE, CCD, ISO, BIN). On the disc each game is one file GAMEnnn.NGO, see
neogeo/sys/disc.c: the graphics are in the order of the PowerVR and packed in small blocks, equal blocks are there once.
The music of discs stays music: tracks of the Dreamcast disc. GAMES.LST has the titles for the menu.
"""

from __future__ import annotations

import functools
import os
import re
import shutil
import struct
import tempfile
import zipfile
from typing import NamedTuple

import numpy as np

from . import image, saturn
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

NAME = "Neo Geo"
FOLDER = os.path.join(RESOURCES, "neogeo")
NOTE = b"Neo Geo games for Dreamcast. Do not distribute games without permission of their authors.\r\n"
FREE_NOTE = b"Neo Geo emulator for Dreamcast. Free software: GPL, see LICENCE.TXT.\r\n"
IMAGES = (".cue", ".ccd", ".iso", ".img", ".bin")
MOST, TRACKS = 400, 95                          # games in the menu, see neogeo/sys/main.c; tracks a disc has room for
PAGE, BLOCK, USER = 32768, 4096, 2048
CODES = 256 + 26 + 24                           # see neogeo/sys/small.h
LARGEST = 160 << 20
ROOMY = 280                                     # pages of samples and graphics that are in the memory of the console in any case
FIX_KIND = {0x253: 1, 0x256: 1, 0x263: 1, 0x257: 2, 0x266: 2, 0x269: 2, 0x271: 2}     # how the letters change their bank
MARKS = (b"EN-OEG", b"NEO-GEO")


class Game(NamedTuple):
    path: str
    member: str                                 # a .neo inside a ZIP file, or the folder in it with the ROMs
    kind: str                                   # neo, set, cd
    title: str
    size: int


class Parts(NamedTuple):
    p: bytes
    s: bytes
    m: bytes
    v1: bytes
    v2: bytes
    c: bytes
    ngh: int


# ---- finding games

def _title(name: str) -> str:
    name = re.sub(r"[_\s]+", " ", os.path.splitext(os.path.basename(name.replace("\\", "/").rstrip("/")))[0]).strip()
    return name.replace("|", "/").encode("latin-1", "replace").decode("latin-1")[:36] or "?"


def role(name: str) -> tuple[str, int] | None:
    """what a ROM of a set is, by its name: mygame-c1.c1, 202-c1.bin, crom1.rom, m1, neo-epo.sp2 ..."""
    name = os.path.basename(name.replace("\\", "/")).lower()
    stem, _, ending = name.rpartition(".")
    if not stem:
        stem = ending
    if re.search(r"(^|[-_. ])(sfix|sm1|000-lo|sp-s2|uni-?bios)", stem):
        return None                             # belong to the console, not to the game
    for text in (ending, stem):
        m = re.fullmatch(r"(?:.*[-_. ])?(ep|sp|[psmvc])(?:rom)?[-_]?(\d{1,2})", text)
        if m:
            return {"ep": "p", "sp": "p"}.get(m[1], m[1]), int(m[2])
        m = re.fullmatch(r"(?:.*[-_. ])?([psmvc])rom", text)
        if m:
            return m[1], 1
    return None


def _set(names) -> dict[tuple[str, int], str] | None:
    found: dict[tuple[str, int], str] = {}
    for n in names:
        r = role(n)
        if r:
            found.setdefault(r, n)
    have = {k for k, _ in found}
    return found if "p" in have and ("s" in have or {"c", "m"} <= have) else None     # small demos have letters only


def _look_zip(path: str) -> list[Game]:
    out, folders = [], {}
    with zipfile.ZipFile(path) as z:
        for i in z.infolist():
            if i.is_dir() or not 0 < i.file_size <= LARGEST:
                continue
            if i.filename.lower().endswith(".neo"):
                with z.open(i) as f:
                    if f.read(4) == b"NEO\1":
                        out.append(Game(path, i.filename, "neo", _title(i.filename), i.file_size))
            else:
                folders.setdefault(os.path.dirname(i.filename), []).append(i)
        for folder, items in folders.items():
            s = _set([i.filename for i in items])
            if s:
                size = sum(i.file_size for i in items if i.filename in s.values())
                out.append(Game(path, folder + "/", "set", _title(folder if len(folders) > 1 and folder else path), size))
    return out


@functools.lru_cache(maxsize=64)
def tracks(path: str) -> tuple:
    """the tracks of the image of a disc for the Neo Geo CD; empty if it is none"""
    try:
        low = path.lower()
        t = saturn._cue(path) if low.endswith(".cue") else saturn._ccd(path) if low.endswith(".ccd") else saturn._single(path)
        if not t or not t[0].mode or _find(t[0], "IPL.TXT") is None or any(x.sectors < 1 or x.offset < 0 for x in t):
            return ()
        return tuple(t)
    except (DataError, OSError, KeyError, IndexError, ValueError, UnboundLocalError, struct.error, EOFError, saturn.wave.Error):
        return ()


def _sector(f, track, n: int) -> bytes:
    f.seek(track.offset + n * track.size + saturn._user(track))
    return f.read(USER)


def _find(track, name: str):
    """(sector, bytes) of a file in the main folder"""
    with open(track.path, "rb") as f:
        root = _sector(f, track, 16)
        if root[1:6] != b"CD001":
            return None
        at, size = struct.unpack_from("<I", root, 158)[0], struct.unpack_from("<I", root, 166)[0]
        for s in range(min((size + USER - 1) // USER, 64)):
            d, p = _sector(f, track, at + s), 0
            while p < len(d) and d[p]:
                if d[p + 33:p + 33 + d[p + 32]].split(b";")[0].decode("latin-1").upper() == name:
                    return struct.unpack_from("<I", d, p + 2)[0], struct.unpack_from("<I", d, p + 10)[0]
                p += d[p]
    return None


def _look(path: str) -> list[Game]:
    low = path.lower()
    try:
        if low.endswith(".neo"):
            with open(path, "rb") as f:
                return [Game(path, "", "neo", _title(path), os.path.getsize(path))] if f.read(4) == b"NEO\1" else []
        if low.endswith(".zip") and zipfile.is_zipfile(path):
            return _look_zip(path)
        if low.endswith(IMAGES) and os.path.getsize(path) > 17 * USER or low.endswith((".cue", ".ccd")):
            t = tracks(path)
            return [Game(path, "", "cd", _title(path), sum(x.sectors * USER if x.mode else x.sectors * 2352 for x in t))] if t else []
    except (OSError, zipfile.BadZipFile, RuntimeError, NotImplementedError):
        pass                                    # not readable, or with a password
    return []


def games(source: str) -> list[Game]:
    """the games in a file or in a folder with its folders, sorted by title"""
    out: list[Game] = []
    if os.path.isfile(source):
        sheet = source
        if source.lower().endswith((".iso", ".bin", ".img")):      # the sheet beside it knows the music
            sheet = next((os.path.join(os.path.dirname(source), n) for n in sorted(os.listdir(os.path.dirname(source) or "."))
                          if n.lower().endswith((".cue", ".ccd")) and any(os.path.samefile(t.path, source) for t in tracks(os.path.join(os.path.dirname(source), n))[:1])), source)
        return _look(sheet)
    for folder, folders, names in os.walk(source):
        folders.sort()
        used: set[str] = set()
        for n in sorted(names, key=lambda n: (not n.lower().endswith((".cue", ".ccd")), n)):
            path = os.path.join(folder, n)
            if n.lower().endswith((".neo", ".zip") + IMAGES) and os.path.realpath(path) not in used:
                found = _look(path)
                for g in found:
                    if g.kind == "cd":
                        used |= {os.path.realpath(t.path) for t in tracks(path)}
                out += found
        s = _set([n for n in names if os.path.realpath(os.path.join(folder, n)) not in used])
        if s:
            out.append(Game(folder, "", "set", _title(os.path.abspath(folder)), sum(os.path.getsize(os.path.join(folder, n)) for n in s.values())))
    return sorted(out, key=lambda g: g.title.lower())


def find(path: str) -> str | None:
    """the path itself if there is a game in this file or folder"""
    return path if path and games(path) else None


def list_maps(folder: str) -> list[str]:
    """the player can choose games"""
    return list(dict.fromkeys("Neo Geo/" + g.title.replace("/", "-") for g in games(folder)))


# ---- reading cartridges

def order_program(p: bytes) -> bytes:
    """the words in the order of .neo files, the half with the start first"""
    if p[0x100:0x107] == MARKS[1]:
        p = np.frombuffer(p[:len(p) & ~1], "<u2").byteswap().tobytes()
    if p[0x100:0x106] != MARKS[0] and len(p) >= 0x200000 and p[0x100100:0x100106] == MARKS[0]:
        p = p[0x100000:0x200000] + p[:0x100000] + p[0x200000:]
    return p


def _pair(a: bytes, b: bytes) -> bytes:
    n = max(len(a), len(b))
    out = np.zeros(2 * n, np.uint8)
    out[:2 * len(a):2], out[1:2 * len(b):2] = np.frombuffer(a, np.uint8), np.frombuffer(b, np.uint8)
    return out.tobytes()


def _parts(game: Game) -> Parts:
    if game.kind == "neo":
        if game.member:
            with zipfile.ZipFile(game.path) as z:
                data = z.read(game.member)
        else:
            with open(game.path, "rb") as f:
                data = f.read(LARGEST)
        sizes, at, out = struct.unpack_from("<6I", data, 4), 4096, []
        for n in sizes:
            out.append(data[at:at + n])
            at += n
        if at > len(data):
            raise DataError(tr("{} is incomplete.", os.path.basename(game.path)))
        return Parts(*out, struct.unpack_from("<I", data, 40)[0])
    if os.path.isdir(game.path):
        names = os.listdir(game.path)

        def get(n):
            with open(os.path.join(game.path, n), "rb") as f:
                return f.read(LARGEST)
        roles = _set(names)
    else:
        z = zipfile.ZipFile(game.path)
        get = z.read
        roles = _set([i.filename for i in z.infolist() if not i.is_dir() and os.path.dirname(i.filename) + "/" == game.member])
    kinds = {k: [n for (q, _), n in sorted(roles.items()) if q == k] for k in "psmvc"}
    p = b"".join(order_program(get(n)) if i == 0 else get(n) for i, n in enumerate(kinds["p"]))
    if any(n >= 20 for q, n in roles if q == "v"):              # two kinds of samples: v11, v12 and v21, v22
        v1 = b"".join(get(n) for (q, i), n in sorted(roles.items()) if q == "v" and i < 20)
        v2 = b"".join(get(n) for (q, i), n in sorted(roles.items()) if q == "v" and i >= 20)
    else:
        v1, v2 = b"".join(get(n) for n in kinds["v"]), b""
    c, planes = b"", {i: n for (q, i), n in roles.items() if q == "c"}
    for i in range(1, max(planes, default=0) + 1, 2):
        if i in planes and i + 1 in planes:
            c += _pair(get(planes[i]), get(planes[i + 1]))
    if not c:                                   # one file with all, already put together; or none
        c = (get(kinds["c"][0]) if planes else b"") or bytes(0x10000)
    s = b"".join(get(n) for n in kinds["s"]) or bytes(0x20000)
    m = b"".join(get(n) for n in kinds["m"]) or bytes(0x20000)
    return Parts(p, s, m, v1, v2, c, int.from_bytes(p[0x108:0x10A], "little") if len(p) > 0x110 else 0)


def check(p: Parts) -> str | None:
    """why a game cannot run"""
    if len(p.p) < 0x400 or not p.c:
        return tr("parts are missing")
    if p.p[0x100:0x106] != MARKS[0]:
        return tr("its program is encrypted or not for the Neo Geo")
    if len(p.p) > 0x500000 and p.ngh in (0x151, 0x251, 0x253, 0x256, 0x257) or p.ngh in (0x268, 0x269, 0x271):
        return tr("its cartridge has a chip for protection that this emulator does not know")
    return None


@functools.lru_cache(maxsize=1)
def _wasm():
    import wasmtime
    engine = wasmtime.Engine()
    module = wasmtime.Module.from_file(engine, os.path.join(RESOURCES, "neotiles.wasm"))
    store = wasmtime.Store(engine)
    return store, wasmtime.Instance(store, module, []).exports(store)


def _power(n: int) -> int:
    return 1 << max(n - 1, 0).bit_length()


def _codes(store, w, memory, places, c: bytes, count: int) -> bytes:
    """looks at some blocks, three times, and finds the codes for the small form"""
    for turn in range(3):
        w["plan"](store, turn == 0)
        chosen = range(turn, count, count // 768 + 1)
        for first in range(0, len(chosen), 256):
            part = chosen[first:first + 256]
            memory.write(store, b"".join(c[i * BLOCK:(i + 1) * BLOCK] for i in part), places["in"])
            w["learn"](store, len(part))
    w["plan"](store, 0)
    return bytes(memory.read(store, places["codes"], places["codes"] + CODES))


def _graphics(c: bytes, step, small=False):
    """the packed graphics, where each block is, the list of tiles with nothing in them, their number and the codes of the small form"""
    store, w = _wasm()
    memory, places = w["memory"], {k: w[k].value(store) for k in ("in", "out", "size", "empty", "codes")}
    tiles = _power(len(c) // 128)
    count, seen, out, table, empty, last = (len(c) + BLOCK - 1) // BLOCK, {}, bytearray(), [], bytearray(), 0
    c += bytes(-len(c) % BLOCK)
    codes = _codes(store, w, memory, places, c, count) if small else b""
    for first in range(0, count, 256):
        step(first / count)
        n = min(256, count - first)
        memory.write(store, c[first * BLOCK:(first + n) * BLOCK], places["in"])
        w["small_blocks" if small else "blocks"](store, n)
        sizes = struct.unpack("<%di" % n, memory.read(store, places["size"], places["size"] + 4 * n))
        packed = bytes(memory.read(store, places["out"], places["out"] + BLOCK * n))
        empty += memory.read(store, places["empty"], places["empty"] + 4 * n)
        for i, size in enumerate(sizes):
            block = packed[i * BLOCK:i * BLOCK + size]
            if block not in seen:
                out += bytes(-len(out) % 8)
                if len(out) % PAGE + size > PAGE:       # a block is in one page as a whole
                    out += bytes(-len(out) % PAGE)
                seen[block] = len(out) << 1 | (size < BLOCK)
                out += block
            table.append(seen[block])
    empty += b"\xff" * (max(tiles, 8) // 8 - len(empty))
    return bytes(out), table, bytes(empty), tiles, codes


def _head(kind: int, ngh: int, title: str, parts=((0, 0),) * 6, tiles=0, blocks=0, table=0, empty=0, pages=0, music=(), codes=b"") -> bytes:
    numbers = bytearray(100)
    for own, there in music:
        numbers[own] = there
    return struct.pack("<4s3I", b"NGO1", kind, ngh, FIX_KIND.get(ngh, 0)) + b"".join(struct.pack("<II", *p) for p in parts) + \
        struct.pack("<5I", tiles, blocks, table, empty, pages) + bytes(numbers) + title.encode("latin-1", "replace")[:47].ljust(48, b"\0") + codes


def convert(game: Game, target: str, step=lambda part: None):
    """writes a cartridge as one file"""
    p = _parts(game)
    wrong = check(p)
    if wrong:
        raise DataError(tr("{} is left out: {}.", game.title, wrong))
    graphics, table, empty, tiles, codes = _graphics(p.c, step)
    if (len(graphics) + len(p.v1) + len(p.v2)) // PAGE > ROOMY:
        # it does not fit into the memory: half the size takes longer to unpack, but that is much less than the disc needs
        graphics, table, empty, tiles, codes = _graphics(p.c, step, True)
    page, places = 1, []
    with open(target, "wb") as f:
        def put(data: bytes) -> int:
            nonlocal page
            here = page
            f.seek(page * PAGE)
            f.write(data + bytes(-len(data) % PAGE))
            page += (len(data) + PAGE - 1) // PAGE
            return here
        fix = p.s.ljust(_power(len(p.s)), b"\0")
        for data in (p.p, fix, p.m):
            places.append((put(data), len(data)))

        base = page + (len(table) * 4 + 4 + PAGE - 1) // PAGE + (len(empty) + PAGE - 1) // PAGE + sum((len(v) + PAGE - 1) // PAGE for v in (p.v1, p.v2))
        table = [t + (base * PAGE << 1) for t in table] + [0]
        table_at, empty_at = put(struct.pack("<%dI" % len(table), *table)), put(empty)
        for data in (p.v1, p.v2):
            places.append((put(data), len(data)))
        places.append((put(graphics), len(graphics)))
        f.seek(0)
        f.write(_head(1, p.ngh, game.title, places, tiles, len(table) - 1, table_at, empty_at, page, codes=codes).ljust(USER, b"\0"))
    return len(p.c), len(graphics)


def convert_disc(game: Game, target: str, step=lambda part: None):
    """writes the data track of a disc; returns the tracks with music"""
    t = tracks(game.path)
    data = t[0]
    with open(target, "wb") as out, open(data.path, "rb") as f:
        out.write(_head(2, 0, game.title).ljust(USER, b"\0"))
        f.seek(data.offset)
        left, at = data.sectors, saturn._user(data)
        while left:
            step(1 - left / data.sectors)
            n = min(left, 1024)
            block = f.read(n * data.size)
            if len(block) < n * data.size:
                raise DataError(tr("{} is incomplete.", os.path.basename(data.path)))
            out.write(block if data.size == USER else b"".join(block[i + at:i + at + USER] for i in range(0, len(block), data.size)))
            left -= n
    return [x for x in t if not x.mode]


# ---- the disc

def disc_name(chosen: list[Game]) -> str:
    """for the files of the image"""
    if len(chosen) == 1:
        name = re.sub(r"[^A-Za-z0-9]+", "", re.sub(r"\(.*?\)|\[.*?\]", "", chosen[0].title).title())[:32]
        if name:
            return "NeoGeo" + name
    return "NeoGeo" if chosen else "NeoGeoEmulator"


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: a game or a folder with games; "" makes the disc without games"""
    chosen = games(source) if source else []
    if source and not chosen:
        raise DataError(tr("No game of the Neo Geo was found here. It can be a .neo file, a ZIP file or folder with the ROMs of a cartridge, or a CUE, CCD or ISO file of a disc."))
    if maps:
        chosen = [g for g in chosen if any(g.title.replace("/", "-") == m.split("/", 1)[-1] for m in maps)]
        if not chosen:
            raise DataError(tr("None of the chosen games is in the folder."))
    if len(chosen) > MOST:
        line(tr("The menu has room for {} games: the others are left out.", MOST))
        chosen = chosen[:MOST]
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="neogeo-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    try:
        files, names, music, heads = {}, [], [], {}
        whole, done, problem = sum(g.size for g in chosen) or 1, 0, None
        for g in chosen:
            text = tr("Reading {}", g.title)

            def part(p, g=g, text=text):
                step(.5 * (done + p * g.size) / whole, text)
            part(0)
            name = "GAME%03d.NGO" % (len(names) + 1)
            path = os.path.join(work, name)
            try:
                if g.kind == "cd":
                    own = convert_disc(g, path, part)
                    if len(music) + len(own) > TRACKS:
                        line(tr("{}: there is no room for its music on this disc.", g.title))
                        own = []
                    heads[name] = (g, [(t.number, len(music) + i) for i, t in enumerate(own)])
                    music += [(t.path, t.offset, t.sectors) for t in own]
                    line(tr("Neo Geo CD: {}, {} music tracks", g.title, len(own)))
                else:
                    was, now = convert(g, path, part)
                    line(tr("Neo Geo cartridge: {}, graphics {} instead of {} MB", g.title, "%.1f" % (now / 1048576), "%.1f" % (was / 1048576)))
            except DataError as e:
                problem = e
                line(str(e))
                done += g.size
                continue
            files[name] = path
            names.append("%s|%s\n" % (name, g.title))
            done += g.size
        if chosen and not names:
            raise problem
        files["GAMES.LST"] = "".join(names).encode("latin-1")
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            program = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        files["LICENCE.TXT"] = os.path.join(FOLDER, "LICENCE.TXT")
        base, made = os.path.join(target, disc_name(chosen)), []
        formats, start = [f for f in FORMATS if f in formats], .5 if chosen else 0
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(start + (1 - start) * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            for name, (g, own) in heads.items():    # a GD-ROM has its music behind the data, a CD before
                with open(files[name], "r+b") as f:
                    f.write(_head(2, 0, g.title, music=[(a, b + (4 if fmt == "gdi" else 1)) for a, b in own]))
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program, ip_bin, report, "NEOGEO", NOTE if names else FREE_NOTE, music))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program, ip_bin, report, "NEOGEO", music))
                else:
                    made += image.write_cd_tracks(base, files, program, ip_bin, report, "NEOGEO", music)
            except ValueError as e:
                if "too much data" not in str(e):
                    raise
                if fmt == formats[-1] and not made:
                    raise DataError(tr("These games are too large for a CD-R. A GDI image has room for more, or choose fewer."))
                line(tr("These games are too large for a CD-R. A GDI image has room for more, or choose fewer."))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
