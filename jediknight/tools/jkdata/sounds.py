"""All sounds in one file for the sound chip, and the music. GPL-3.0-or-later.

sound.bnk (little endian): "JKSB", count, then per sound, sorted by hash:
    hash of the path without extension, offset, samples, rate (16 bit), 1 if it is streamed (16 bit)
The offsets are whole sectors. A sound is a table for the lips and mono ADPCM; what is too long for a
channel of the chip is a file "SADS" as tools/sedc writes them for the music, with the table in the
header, from where the disc is read while it plays. The table has a byte for each 50 ms, -1 to 4, and is
filled up to 32 bytes."""
import os
import re
import struct
import sys
import zipfile
from concurrent.futures import ProcessPoolExecutor
from multiprocessing import get_context

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "tools", "sedc"))

LONGEST = 65472
SPEECH = 16000


def name_hash(name):
    h = 0x811c9dc5
    for c in os.path.splitext(name.replace("\\", "/").lower())[0].encode("latin-1", "replace"):
        h = ((h ^ c) * 0x01000193) & 0xffffffff
    return h


def wave(pcm, rate):
    pcm = pcm.tobytes()
    return struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(pcm), b"WAVE", b"fmt ", 16, 1, 1, rate, rate * 2, 2, 16,
                       b"data", len(pcm)) + pcm


def lips(pcm, rate):
    n = len(pcm) * 20 // rate + 1
    part = np.pad(pcm / 256, (0, n * (rate // 20 + 1) - len(pcm)))[:n * (rate // 20)].reshape(n, -1)
    loud = np.sqrt((part ** 2).mean(1))
    most = max(loud.max(), 1)
    return (np.searchsorted(np.array([.08, .3, .5, .75]) * most, loud, "right") - 1).astype("i1")


def one(job):
    """one file -> name, kind, waves"""
    from sedc import sounds
    source, name = job
    with zipfile.ZipFile(source) as z:
        data = z.read(name)
    low = name.lower()
    try:
        if low.startswith("music/"):
            return low, "music", sounds.music(data), b""
        import miniaudio
        s = miniaudio.decode(data, miniaudio.SampleFormat.SIGNED16, 1)
        pcm, rate = np.frombuffer(s.samples, "<i2").astype(np.float32), s.sample_rate
    except Exception as e:              # the demos have some empty and some broken files
        return low, "bad", str(e), b""
    if len(pcm) < 32:
        return low, "bad", "empty", b""
    seconds = len(pcm) / rate
    curve = np.where(lips(pcm, rate) == 0, 1, lips(pcm, rate)).astype("i1").tobytes()
    if seconds * 11025 > LONGEST:
        to = min(rate, SPEECH)
        out = np.clip(sounds.resample(pcm, rate, to), -32768, 32767).astype("<i2")
        out = np.concatenate([out, np.zeros(64 + -(len(out) + 64) % (sounds.SIDE * 2), "<i2")])
        return low, "stream", [wave(out, to)] * 2, curve
    to = min(rate, 22050 if seconds < 1.2 else 11025)
    out = np.clip(sounds.resample(pcm, rate, to), -32768, 32767).astype("<i2")[:LONGEST]
    return low, "sound", [wave(out, to)], curve


def build(source, outdir, workers=None, report=lambda done, total: None):
    from sedc import sounds
    with zipfile.ZipFile(source) as z:
        names = [i.filename for i in z.infolist() if re.match(r"(?i)(sound|music)/.*\.(wav|mp3)$", i.filename) and i.file_size
                 and not re.match(r"(?i)sound/chr_[def]/", i.filename)]         # the other languages
    with ProcessPoolExecutor(workers, get_context("spawn")) as pool:
        results = []
        for n, r in enumerate(pool.map(one, [(source, n) for n in names], chunksize=4)):
            results.append(r)
            report(n + 1, 2 * len(names))
    entries = {}
    short = [r for r in results if r[1] == "sound"]
    for (name, _, _, curve), data in zip(short, sounds.pack([r[2][0] for r in short], workers)):
        magic, rate, samples = struct.unpack_from("<4sII", data)
        if magic == b"SADP":
            entries[name_hash(name)] = (name, curve + b"\0" * (-len(curve) % 32) + data[12:], samples, rate, 0)
    long = [r for r in results if r[1] in ("music", "stream")]
    for (name, kind, _, curve), data in zip(long, sounds.pack_music([r[2] for r in long], workers)):
        rate = struct.unpack_from("<I", data, 4)[0]
        if kind == "music":
            target = os.path.join(outdir, os.path.splitext(name)[0] + ".sad")
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target, "wb") as f:
                f.write(data)
        else:
            data = data[:12] + curve[:2036].ljust(2036, b"\0") + data[2048:]
            entries[name_hash(name)] = (name, data, (len(data) // 4096) * 4096, rate, 1)
    head = struct.pack("<4sI", b"JKSB", len(entries))
    at = (len(head) + 16 * len(entries) + 2047) & ~2047
    table, body = {}, []
    for h, (_, data, samples, rate, stream) in sorted(entries.items(), key=lambda e: e[1][0]):     # neighbours stay together
        table[h] = struct.pack("<IIIHH", h, at, samples, rate, stream)
        data += b"\0" * (-len(data) % 2048)
        body.append(data)
        at += len(data)
    table = b"".join(table[h] for h in sorted(table))
    with open(os.path.join(outdir, "sound.bnk"), "wb") as f:
        f.write((head + table).ljust((len(head) + len(table) + 2047) & ~2047, b"\0"))
        f.writelines(body)
    report(2 * len(names), 2 * len(names))
    return len(entries)


if __name__ == "__main__":
    print(build(sys.argv[1], sys.argv[2]), "sounds")
