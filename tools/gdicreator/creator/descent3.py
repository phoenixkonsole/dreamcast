"""Descent 3 for the Dreamcast: turns the data of the demo into one file.

d3.pak (little endian):
    'D3P1', number of entries, position of the directory, 0
    directory: hash of the name (FNV-1a, lower case), position, size, a, b
        sorted by hash; b = kind | flags
    KIND_FILE     as in the archive
    KIND_TEXTURE  for the PVR, twiddled, small levels first; VQ with the code
                  book in front. a = width | height << 16
    KIND_SOUND    ADPCM for the AICA, a = samples, bits 8..11 of b: how often
                  the rate of 22050 Hz was halved
    KIND_PICTURE  no data; a picture of any other size, a as with textures. The
                  file has the pixels; name#column,row are textures of its tiles
                  and name#sCOLUMN,ROW smaller ones for a briefing's effect

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the engine.
"""

from __future__ import annotations

import gzip
import io
import os
import struct
import tarfile
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

from . import demo, image
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr

KIND_FILE, KIND_TEXTURE, KIND_SOUND, KIND_PICTURE = 0, 1, 2, 3
VQ, MIPMAPS, HOLES = 0x10, 0x20, 0x40
ARGB1555, RGB565, ARGB4444 = 0, 1, 2            # b bits 8..11
NAME = "Descent 3"
PACK = "d3.pak"
OVERLAYS = ("anarchy.ovl", "lan.ovl")            # loaded for a network game, made for exactly this 1ST_READ.BIN
# later ones win
ARCHIVES = ("d3demo.hog", "extra13.hog", "d3-linux.hog")
# scripts of other systems (they are part of the program) and tools
SKIP = (".so", ".dll", ".dylib", ".ifr", ".loc")
SMALLEST_VQ = 64
LONGEST = 65534                 # samples a channel of the AICA plays
FOLDER = os.path.join(RESOURCES, "descent3")
NOTE = b"Descent 3 for Dreamcast, GPL v3. The game data belongs to its owners: not for distribution.\r\n"

# the demo for Linux: a shell script with a .tar.gz behind it, only read, never run
DEMO = "descent3-demo.run"
DEMO_SIZE = 45118289
DEMO_SHA256 = "9304dff200a062bb5bd1fa69517b5cc6c19db0a63c06b2084f05c98c9eca786c"
DEMO_ARCHIVE = 5873             # where the .tar.gz starts
DEMO_SOURCES = ("https://updates.lokigames.com/loki_demos/" + DEMO,
                "https://mirrors.dotsrc.org/lokigames/updates/loki_demos/" + DEMO)
DEMO_INSIDE = "data/demos/descent3_demo/"


def name_hash(name: str) -> int:
    h = 0x811c9dc5
    for c in name.lower().encode("latin-1", "replace"):
        h = ((h ^ c) * 0x01000193) & 0xffffffff
    return h


def read_hog(data: bytes) -> dict[str, bytes]:
    if data[:4] != b"HOG2":
        raise DataError(tr("This is not an archive of Descent 3."))
    count, position = struct.unpack_from("<II", data, 4)
    files = {}
    for i in range(count):
        entry = 68 + 48 * i
        name = data[entry:entry + 36].split(b"\0")[0].decode("latin-1")
        size = struct.unpack_from("<I", data, entry + 40)[0]
        if not name or position + size > len(data):
            raise DataError(tr("This archive of Descent 3 is damaged."))
        files[name.lower()] = data[position:position + size]
        position += size
    return files


# ------------------------------------------------------------- pictures

def read_ogf(data: bytes, at: int = 0) -> tuple[list[np.ndarray], bool, int]:
    """Levels as 16 bit pixels, whether they are ARGB4444, and where the picture ends."""
    skip, _, kind = struct.unpack_from("<3B", data, at)
    at += 3
    if kind in (121, 122, 123):
        at = data.index(b"\0", at) + 1
    elif kind in (124, 125, 127):
        at += 35
    else:
        raise ValueError(f"picture of type {kind}")
    levels = 1
    if kind in (121, 122, 123, 124):
        levels = max(data[at], 1)
        at += 1
    width, height, _, _ = struct.unpack_from("<HHBB", data, at + 9)
    at += 15 + skip
    result = []
    for m in range(levels):
        w, h = width >> m, height >> m
        pixels, runs, count, total = [], [], 0, w * h
        while count < total:
            run = data[at] or 1
            if run > 250:
                raise ValueError("damaged picture")
            pixels.append(data[at + 1] | data[at + 2] << 8)
            runs.append(run)
            count += run
            at += 3
        p = np.repeat(np.array(pixels, np.uint16), runs)[:total].reshape(h, w)
        if kind not in (121, 122):
            p = np.where(p == 0x07e0, 0, 0x8000 | (p >> 1 & 0x7fe0) | (p & 31)).astype(np.uint16)
        result.append(p)
    return result, kind == 121, at


def to_rgba(p: np.ndarray, is4444: bool) -> np.ndarray:
    p = p.astype(np.uint32)
    if is4444:
        channels = [(p >> s & 15) * 17 for s in (8, 4, 0, 12)]
    else:
        # rounded up: pvrtex cuts off, the result would be one step darker
        channels = [((p >> s & 31) * 255 + 30) // 31 for s in (10, 5, 0)] + [(p >> 15) * 255]
    return np.stack(channels, -1).astype(np.uint8)


def fill_holes(rgba: np.ndarray) -> np.ndarray:
    """Gives the holes the colour next to them, filtering mixes it in at the edge."""
    colour, known = rgba[:, :, :3].astype(np.float32), rgba[:, :, 3] > 0
    if known.all() or not known.any():
        return rgba
    for _ in range(4):
        total, n = np.zeros_like(colour), np.zeros(known.shape, np.float32)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            k = np.roll(known, (dy, dx), (0, 1))
            total += np.roll(colour, (dy, dx), (0, 1)) * k[:, :, None]
            n += k
        new = ~known & (n > 0)
        colour[new] = total[new] / n[new][:, None]
        known = known | new
    out = rgba.copy()
    out[:, :, :3] = colour
    return out


def _twiddle(size: int) -> np.ndarray:
    y, x = np.mgrid[0:size, 0:size]
    pos = np.zeros((size, size), np.uint32)
    for b in range(10):
        pos |= ((y >> b) & 1).astype(np.uint32) << (2 * b) | ((x >> b) & 1).astype(np.uint32) << (2 * b + 1)
    return pos


def pack_pixels(rgba: np.ndarray, fmt: int) -> np.ndarray:
    r, g, b, a = (rgba[:, :, i].astype(np.uint32) for i in range(4))
    if fmt == RGB565:
        v = r >> 3 << 11 | g >> 2 << 5 | b >> 3
    elif fmt == ARGB4444:
        v = a >> 4 << 12 | r >> 4 << 8 | g >> 4 << 4 | b >> 4
    else:
        v = (a > 127).astype(np.uint32) << 15 | r >> 3 << 10 | g >> 3 << 5 | b >> 3
    return v.astype(np.uint16)


def _half(rgba: np.ndarray) -> np.ndarray:
    """the next smaller level; a hole stays one if most of it is"""
    v = rgba.astype(np.float32)
    a = v[:, :, 3:] / 255
    s = v.shape[0] // 2
    total = lambda x: x.reshape(s, 2, s, 2, -1).sum((1, 3))
    weight = total(a)
    rgb = np.where(weight > 0, total(v[:, :, :3] * a) / np.maximum(weight, 1e-6), total(v[:, :, :3]) / 4)
    return np.concatenate([rgb, weight * 255 / 4], -1).round().astype(np.uint8)


def encode_texture(rgba: np.ndarray, is4444: bool, mipmaps: bool) -> tuple[bytes, int, int]:
    """A square picture with a power of two as its size. Returns data, a, b."""
    size = rgba.shape[0]
    alpha = rgba[:, :, 3]
    fmt = RGB565 if alpha.min() == 255 else ARGB4444 if is4444 else ARGB1555
    flags = KIND_TEXTURE | fmt << 8 | (MIPMAPS if mipmaps else 0) | (HOLES if alpha.min() < 16 else 0)
    if fmt == ARGB1555:
        rgba = fill_holes(rgba)
    if size < SMALLEST_VQ:
        levels = [rgba]
        while mipmaps and levels[-1].shape[0] > 1:
            levels.append(_half(levels[-1]))
        out = [b"\0" * 6] if mipmaps else []
        for level in reversed(levels):
            flat = np.zeros(level.shape[0] ** 2, np.uint16)
            flat[_twiddle(level.shape[0]).ravel()] = pack_pixels(level, fmt).ravel()
            out.append(flat.tobytes())
        return b"".join(out), size | size << 16, flags
    from PIL import Image
    from d3dc import wasmtool
    with tempfile.TemporaryDirectory() as tmp:
        Image.fromarray(rgba if fmt != RGB565 else rgba[:, :, :3]).save(os.path.join(tmp, "in.png"))
        command = ["pvrtex", "-i", "/t/in.png", "-o", "/t/out.dt", "-f", ("ARGB1555", "RGB565", "ARGB4444")[fmt], "-c"]
        command += (["small"] if size < 128 else []) + (["-m"] if mipmaps else [])
        code, log = wasmtool.run(os.environ["PVRTEX_WASM"], command, {"/t": tmp})
        path = os.path.join(tmp, "out.dt")
        if code or not os.path.exists(path):
            raise RuntimeError(f"pvrtex: {log.strip()[-500:]}")
        with open(path, "rb") as f:
            data = f.read()
    _, _, version, extra, last, _, w, h, kind = struct.unpack_from("<4sI4BHHI", data)
    if version or extra or w != size or h != size or not kind & 1 << 30:
        raise RuntimeError("pvrtex made something unexpected")
    fmt = {0: ARGB1555, 1: RGB565, 2: ARGB4444}[kind >> 27 & 7]
    codes = last + 1
    short = 256 - codes                         # missing code book entries, multiple of 4
    drop = short % 4
    payload = data[32:32 + codes * 8 + (size * size // 3 + 1 if mipmaps else size * size // 4)]
    payload = b"\0" * (8 * drop) + payload
    short -= drop
    return payload, size | size << 16, flags & ~0xf00 | VQ | fmt << 8 | short // 4 << 16


def read_oaf(data: bytes) -> tuple[bytes, list[tuple[list[np.ndarray], bool]]]:
    """an animation: its header (always in the newer form) and its pictures"""
    if data[0] == 127:
        count, time, at = data[2], data[3:7], 7
    else:
        count, time, at = data[0], data[5:9], 17
    frames = []
    for _ in range(count):
        levels, is4444, at = read_ogf(data, at)
        frames.append((levels, is4444))
    return bytes((127, 1, count)) + time, frames


def fit_sound(data: bytes) -> tuple[bytes, int]:
    """a .wav with 22050 Hz that a channel can play: long ones get half or a quarter of the rate.
    Returns the .wav, still marked as 22050 Hz, and how often the rate was halved"""
    at, fmt, pcm = 12, b"", None
    while at + 8 <= len(data):
        kind, size = struct.unpack_from("<4sI", data, at)
        if kind == b"fmt ":
            fmt = data[at + 8:at + 24]
        elif kind == b"data":
            pcm = data[at + 8:at + 8 + size]
        at += 8 + size + (size & 1)
    if len(fmt) < 16 or pcm is None or struct.unpack("<HHIIHH", fmt) != (1, 1, 22050, 44100, 2, 16) \
            or len(pcm) // 2 <= LONGEST:
        return data, 0
    x = np.frombuffer(pcm[:len(pcm) & ~1], "<i2").astype(np.float64)
    halved = 0
    n = np.arange(-24, 25)
    low = np.sinc(n * .47) * np.hanning(51)[1:-1]
    low /= low.sum()
    # a tenth more than fits loses its end instead of its treble
    while len(x) > LONGEST * 1.1 and halved < 2:
        x = np.convolve(x, low, "same")[::2]
        halved += 1
    if len(x) > LONGEST:
        x = x[:LONGEST].copy()
        x[-2000:] *= np.linspace(1, 0, 2000)
    pcm = np.clip(np.rint(x), -32768, 32767).astype("<i2").tobytes()
    return struct.pack("<4sI8sI", b"RIFF", 36 + len(pcm), b"WAVEfmt ", 16) + fmt + struct.pack("<4sI", b"data", len(pcm)) + pcm, halved


# ----------------------------------------------------------------- pack

def _square(p: np.ndarray) -> bool:
    h, w = p.shape
    return w == h and 8 <= w <= 1024 and not w & (w - 1)


def add_tiles(name: str, p: np.ndarray, pictures: list, result: dict) -> None:
    """the way bm_CreateChunkedBitmap and CreateBmpStretch of the engine cut"""
    h, w = p.shape
    size = next((s for s in (32, 64) if min(w, h) <= s), 128)
    for mark, s in (("", size), ("s", 64)) if name.endswith("bw.ogf") else (("", size),):
        for y in range(0, h, s):
            for x in range(0, w, s):
                tile = np.zeros((s, s), np.uint16)
                part = p[y:y + s, x:x + s]
                tile[:part.shape[0], :part.shape[1]] = part
                pictures.append((f"{name}#{mark}{x // s},{y // s}", [tile], False))
    holes = HOLES if (p < 0x8000).any() else 0
    result[name + "#"] = b"", w | h << 16, KIND_PICTURE | ARGB1555 << 8 | holes


def convert(files: dict[str, bytes], progress=lambda done, total, text: None, cancelled=lambda: False) -> dict[str, tuple[bytes, int, int]]:
    """name -> data, a, b of the directory"""
    os.environ.setdefault("PVRTEX_WASM", os.path.join(RESOURCES, "pvrtex.wasm"))
    os.environ.setdefault("ADPCM_WASM", os.path.join(RESOURCES, "adpcm.wasm"))
    from d3dc import sounds
    result: dict[str, tuple[bytes, int, int]] = {}
    pictures = []
    waves = []
    for name, data in files.items():
        kind = os.path.splitext(name)[1]
        try:
            if kind == ".oaf":
                head, frames = read_oaf(data)
                result[name] = head, 0, KIND_FILE
                for i, (levels, is4444) in enumerate(frames):
                    if not _square(levels[0]):
                        raise DataError(tr("Cannot convert {}", name))
                    pictures.append((f"{name}#{i}", levels, is4444))
            elif kind == ".ogf":
                levels, is4444, _ = read_ogf(data)
                if _square(levels[0]):
                    pictures.append((name, levels, is4444))
                else:
                    result[name] = data, 0, KIND_FILE
                    if not is4444:
                        add_tiles(name, levels[0], pictures, result)
            elif kind == ".wav":
                waves.append(name)
            elif kind not in SKIP:
                result[name] = data, 0, KIND_FILE
        except (ValueError, IndexError, struct.error):
            raise DataError(tr("Cannot convert {}", name)) from None
    total = len(pictures) + len(waves)

    def one(item):
        if cancelled():
            raise Cancelled()
        name, levels, is4444 = item
        return name, encode_texture(to_rgba(levels[0], is4444), is4444, len(levels) > 1)

    with ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        for n, (name, value) in enumerate(pool.map(one, pictures)):
            result[name] = value
            progress(n, total, tr("Converting textures"))
    for i in range(0, len(waves), 32):
        if cancelled():
            raise Cancelled()
        part = waves[i:i + 32]
        fitting = [fit_sound(files[n]) for n in part]
        for name, (_, halved), (rate, samples, _, adpcm) in zip(part, fitting, sounds.encode([w for w, _ in fitting])):
            if rate != 22050 or samples > LONGEST:
                raise DataError(tr("Cannot convert {}", name))
            result[name] = adpcm, samples, KIND_SOUND | halved << 8
        progress(len(pictures) + i, total, tr("Converting sounds"))
    return result


def write_pack(entries: dict[str, tuple[bytes, int, int]]) -> bytes:
    hashes = {name_hash(n) for n in entries}
    if len(hashes) != len(entries):
        raise DataError("two files with the same hash")
    # the order on the disc: neighbours in the name are often used together
    out, where = bytearray(b"\0" * 2048), []
    for name in sorted(entries, key=lambda n: (os.path.splitext(n.split("#")[0])[1], n)):
        data, a, b = entries[name]
        step = 2048 if len(data) > 32768 else 32
        out += b"\0" * (-len(out) % step)
        # a file that fits into a sector does not cross its end
        if len(data) <= 2048 and len(out) // 2048 != (len(out) + max(len(data), 1) - 1) // 2048:
            out += b"\0" * (-len(out) % 2048)
        where.append((name_hash(name), len(out), len(data), a, b))
        out += data
    out += b"\0" * (-len(out) % 2048)
    struct.pack_into("<4sIII", out, 0, b"D3P1", len(where), len(out), 0)
    for entry in sorted(where):
        out += struct.pack("<5I", *entry)
    return bytes(out) + b"\0" * (-len(out) % 2048)


# ----------------------------------------------------------------- demo

def _unpack(data: bytes) -> dict[str, bytes]:
    """the archives in the installer; every file in it is packed once more"""
    found = {}
    with tarfile.open(fileobj=io.BytesIO(data[DEMO_ARCHIVE:]), mode="r|gz") as tar:
        for member in tar:
            name = member.name.removeprefix("./").removeprefix(DEMO_INSIDE)
            if member.isfile() and name in ARCHIVES:
                found[name] = gzip.decompress(tar.extractfile(member).read())
    return found


def fetch(folder: str, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the archives of the demo, downloaded when they are not there yet."""
    data = os.path.join(folder, "Descent3Demo")
    if all(os.path.isfile(os.path.join(data, n)) for n in ARCHIVES):
        return data
    os.makedirs(data, exist_ok=True)
    path = os.path.join(data, DEMO)
    if not (os.path.isfile(path) and demo._checksum(path, cancelled) == DEMO_SHA256):
        demo._download(path, progress, line, cancelled, DEMO_SOURCES, DEMO_SIZE, DEMO_SHA256)
    progress(.95, tr("Unpacking the demo"))
    with open(path, "rb") as f:
        found = _unpack(f.read())
    for name in ARCHIVES:
        if cancelled():
            raise Cancelled()
        if name not in found:
            raise DataError(tr("The demo could not be downloaded: {}", name))
        target = os.path.join(data, name)
        with open(target + ".part", "wb") as f:
            f.write(found[name])
        os.replace(target + ".part", target)
    os.remove(path)
    progress(1, tr("Done"))
    return data


def find(folder: str) -> str | None:
    """the folder with the archives, the given one or one in it"""
    for path in (folder, os.path.join(folder, "Descent3Demo")):
        try:
            if set(ARCHIVES) <= {n.lower() for n in os.listdir(path)}:
                return path
        except OSError:
            pass
    return None


def list_maps(folder: str) -> list[str]:
    return []           # the demo has one level for a single player


def merge(folder: str) -> dict[str, bytes]:
    names = {n.lower(): n for n in os.listdir(folder)}
    files: dict[str, bytes] = {}
    for archive in ARCHIVES:
        if archive not in names:
            raise DataError(tr("{} is missing in this folder.", archive))
        with open(os.path.join(folder, names[archive]), "rb") as f:
            files.update(read_hog(f.read()))
    return files


# ----------------------------------------------------------------- disc

def _read(name: str) -> bytes:
    with open(os.path.join(FOLDER, name), "rb") as f:
        return f.read()


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    """Makes the images and returns them. source: folder with the demo, "" downloads it. maps: the demo has one level"""
    start = 0.0
    if not source:
        start = .3
        source = fetch(target, lambda part, text: progress(start * part, text), line, cancelled)
    boot, ip_bin = _read("1ST_READ.BIN"), _read("IP.BIN")
    entries = convert(merge(source), lambda n, total, text: progress(start + (.9 - start) * n / max(total, 1), text), cancelled)
    files = {PACK: write_pack(entries), **{name: _read(name) for name in OVERLAYS}}
    os.makedirs(target, exist_ok=True)
    base = os.path.join(target, "Descent3")
    formats = [f for f in FORMATS if f in formats]
    results = []
    for n, fmt in enumerate(formats):
        def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
            if cancelled():
                raise Cancelled()
            progress(.9 + .1 * (n + done / max(total, 1)) / len(formats), text)
        report(0, 1)
        if fmt == "gdi":
            results.append(image.write_gdi(base + "_GDI", files, boot, ip_bin, report, "DESCENT3_DC", NOTE))
        elif fmt == "cdi":
            results.append(image.write_cdi(base + ".cdi", files, boot, ip_bin, report, "DESCENT3_DC"))
        else:
            results += image.write_cd_tracks(base, files, boot, ip_bin, report, "DESCENT3_DC")
    progress(1, tr("Done"))
    return results
