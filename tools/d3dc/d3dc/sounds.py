"""All sounds of the game in one file for the AICA.

dcsound.bnk (little endian, everything starts on a CD sector):
    'DCB1', count, then count entries sorted by hash:
        hash of the path without extension, sector, samples, rate
    per sound: the loudness curve (one byte per 1024 samples at 44.1 kHz,
    filled up to 32 bytes, for long sounds to a sector) and the ADPCM.

The curve belongs to lights that flicker with a sound. Decoding and encoding
is done by tools/gdicreator/wasm/adpcm.cpp, natively or as WebAssembly.
"""

from __future__ import annotations

import os
import struct
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor

SECTOR = 2048
# more samples than one AICA channel can hold: read from the disc while playing
LONG = 65534
FOLDER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "gdicreator", "wasm")


def sound_key(name: str) -> str:
    """without the extension, but only that: reload.st.ogg is not reload.ogg"""
    return os.path.splitext(name.replace("\\", "/").lower())[0]


def name_hash(name: str) -> int:
    """of a file name with its extension, as NameHash in engine/neo/sound/snd_dc.cpp"""
    return key_hash(sound_key(name))


def key_hash(key: str) -> int:
    h = 0x811c9dc5
    for c in key.encode("latin-1", "replace"):
        h = ((h ^ c) * 0x01000193) & 0xffffffff
    return h


def _native(tmp: str) -> str:
    exe = os.path.join(tmp, "adpcm")
    subprocess.run([os.environ.get("CXX", "c++"), "-O2", "-w", os.path.join(FOLDER, "adpcm.cpp"), "-o", exe], check=True)
    return exe


def test_wave() -> bytes:
    """half a second of a tone, 44.1 kHz, for tests"""
    import math
    pcm = struct.pack("<22050h", *(int(9000 * math.sin(i * .0627)) for i in range(22050)))
    return (struct.pack("<4sI8sIHHIIHH4sI", b"RIFF", 36 + len(pcm), b"WAVEfmt ", 16, 1, 1, 44100, 88200, 2, 16,
                        b"data", len(pcm)) + pcm)


def encode(files: list[bytes], jobs: int | None = None, progress=None) -> list[tuple[int, int, bytes, bytes]]:
    """(rate, samples, curve, ADPCM) for every file, rate 0 for unreadable ones"""
    jobs = jobs or os.cpu_count() or 1
    wasm = os.environ.get("ADPCM_WASM")
    parts, size = [[]], 0
    for i, data in enumerate(files):
        if size > 3_000_000:
            parts.append([])
            size = 0
        parts[-1].append(i)
        size += len(data)
    result: list = [None] * len(files)
    done = 0
    with tempfile.TemporaryDirectory() as tmp:
        exe = None if wasm else _native(tmp)

        def work(part):
            n = part[0] if part else 0
            src, dst = os.path.join(tmp, f"{n}.in"), os.path.join(tmp, f"{n}.out")
            with open(src, "wb") as f:
                for i in part:
                    f.write(struct.pack("<I", len(files[i])) + files[i])
            if wasm:
                from . import wasmtool
                code, log = wasmtool.run(wasm, ["adpcm", f"/t/{n}.in", f"/t/{n}.out"], {"/t": tmp})
                if code:
                    raise RuntimeError(f"adpcm: {log[-500:]}")
            else:
                subprocess.run([exe, src, dst], check=True)
            with open(dst, "rb") as f:
                out = f.read()
            os.remove(src)
            os.remove(dst)
            p = 0
            for i in part:
                rate, samples, curve = struct.unpack_from("<3I", out, p)
                p += 12
                end = p + curve + (samples + 1) // 2
                result[i] = (rate, samples, out[p:p + curve], out[p + curve:end])
                p = end
            return len(part)

        with ThreadPoolExecutor(jobs) as pool:
            for n in pool.map(work, [p for p in parts if p]):
                done += n
                if progress:
                    progress(done, len(files))
    return result


def _pad(data: bytes, to: int) -> bytes:
    return data + b"\0" * (-len(data) % to)


def write_bank(vfs, path: str, progress=None) -> dict:
    # the game asks for .wav and takes the .ogg if there is none
    names = {}
    for e in vfs.files("", (".ogg", ".wav")):
        key = sound_key(e.name)
        if key not in names or e.name.lower().endswith(".wav"):
            names[key] = e.name
    kept: dict[int, str] = {}
    for k in sorted(names):
        first = kept.setdefault(key_hash(k), k)
        if first != k:
            print(f"warning: the sound {names[k]} is left out, its hash is that of {names[first]}")
    keys = list(kept.values())
    sounds = encode([vfs.read(names[k]) or b"\0" for k in keys], progress=progress)
    failed = [names[k] for k, s in zip(keys, sounds) if not s[0]]
    good = [(k, s) for k, s in zip(keys, sounds) if s[0]]
    sector = (8 + 16 * len(good) + SECTOR - 1) // SECTOR
    entries, seconds, long = [], 0.0, 0
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "wb") as f:
        f.seek(sector * SECTOR)
        # in the order of the names: what belongs together is close on the disc
        for k, (rate, samples, curve, data) in sorted(good):
            entries.append((key_hash(k), sector, samples, rate))
            block = _pad(_pad(curve, SECTOR if samples > LONG else 32) + data, SECTOR)
            f.write(block)
            sector += len(block) // SECTOR
            seconds += samples / rate
            long += samples > LONG
        f.seek(0)
        f.write(struct.pack("<4sI", b"DCB1", len(good)) + b"".join(struct.pack("<4I", *e) for e in sorted(entries)))
    return {"sounds": len(good), "long": long, "seconds": seconds, "bytes": sector * SECTOR, "failed": failed}
