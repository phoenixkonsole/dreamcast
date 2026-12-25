import gzip
import hashlib
import io
import os
import struct
import sys
import tarfile

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, demo, descent3, image  # noqa: E402


def hog(files):
    head = b"HOG2" + struct.pack("<II", len(files), 68 + 48 * len(files)) + b"\xff" * 56
    names = b"".join(struct.pack("<36sIII", n.encode(), 0, len(d), 0) for n, d in files.items())
    return head + names + b"".join(files.values())


def ogf(w, h, pixel=0x7c1f, levels=1):
    data = struct.pack("<3B", 0, 0, 122) + b"name\0" + bytes([levels]) + b"\0" * 9 + struct.pack("<HHBB", w, h, 16, 0)
    for m in range(levels):
        left = (w >> m) * (h >> m)
        while left:
            run = min(left, 250)
            data += struct.pack("<BH", run, pixel)
            left -= run
    return data


def wav(samples, rate=22050):
    pcm = (9000 * np.sin(np.arange(samples) * .06)).astype("<i2").tobytes()
    return struct.pack("<4sI8sIHHIIHH4sI", b"RIFF", 36 + len(pcm), b"WAVEfmt ", 16, 1, 1, rate, rate * 2, 2, 16,
                       b"data", len(pcm)) + pcm


def game():
    return {"d3demo.hog": hog({"Text.txt": b"old", "wall.ogf": ogf(64, 64, 0xfc1f, 3), "Menu.ogf": ogf(200, 100, 0xffff),
                               "short.wav": wav(4000), "long.wav": wav(100000)}),
            "extra13.hog": hog({"text.TXT": b"new"}),
            "d3-linux.hog": hog({"script.so": b"program", "small.ogf": ogf(16, 16)})}


@pytest.fixture
def folder(tmp_path):
    path = tmp_path / "game"
    path.mkdir()
    for name, data in game().items():
        (path / name.upper()).write_bytes(data)     # as copied from another system
    return str(path)


def directory(pack):
    magic, n, at, _ = struct.unpack_from("<4sIII", pack)
    assert magic == b"D3P1" and len(pack) % 2048 == 0
    entries = [struct.unpack_from("<5I", pack, at + 20 * i) for i in range(n)]
    assert entries == sorted(entries)
    return {h: rest for h, *rest in entries}


def test_disc(tmp_path, folder):
    seen = []
    made = descent3.build(folder, str(tmp_path / "out"), ["gdi", "cdi", "tracks"], progress=lambda p, t: seen.append(p))
    assert [os.path.relpath(m, tmp_path / "out") for m in made] == [
        os.path.join("Descent3_GDI", "disc.gdi"), "Descent3.cdi", "Descent3_audio.raw", "Descent3_data.iso"]
    assert seen == sorted(seen) and seen[-1] == 1
    track = (tmp_path / "out/Descent3_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert files["1ST_READ.BIN"] == descent3._read("1ST_READ.BIN") and set(files) == {
        "1ST_READ.BIN", "d3.pak", "DCFILES.IDX", "anarchy.ovl", "lan.ovl"}
    assert files["anarchy.ovl"] == descent3._read("anarchy.ovl")
    pack = files["d3.pak"]
    found = directory(pack)

    def entry(name):
        at, size, a, b = found[descent3.name_hash(name)]
        return pack[at:at + size], a, b & 15, b
    assert entry("text.txt")[0] == b"new"
    assert descent3.name_hash("script.so") not in found
    data, a, kind, b = entry("wall.ogf")
    assert kind == descent3.KIND_TEXTURE and a == 64 | 64 << 16 and b & descent3.MIPMAPS
    assert entry("small.ogf")[2] == descent3.KIND_TEXTURE
    assert entry("menu.ogf#")[1:3] == (200 | 100 << 16, descent3.KIND_PICTURE)
    assert entry("menu.ogf#1,0")[2] == descent3.KIND_TEXTURE and entry("menu.ogf")[2] == descent3.KIND_FILE
    data, a, kind, b = entry("short.wav")
    assert (a, kind, b >> 8 & 15, len(data)) == (4000, descent3.KIND_SOUND, 0, 2000)
    data, a, kind, b = entry("long.wav")
    assert (a, kind, b >> 8 & 15, len(data)) == (50000, descent3.KIND_SOUND, 1, 25000)


def test_long_sounds():
    for samples, halved, left in ((65534, 0, 65534), (66048, 0, 65534), (131072, 1, 65534), (402877, 2, 65534)):
        data, n = descent3.fit_sound(wav(samples))
        assert (n, struct.unpack_from("<I", data, 40)[0] // 2) == (halved, left)
    pcm = np.frombuffer(descent3.fit_sound(wav(100000))[0][44:], "<i2")
    assert np.abs(pcm[100:-100] - 9000 * np.sin(np.arange(50000)[100:-100] * .12)).max() < 300


def test_damaged_data(tmp_path, folder):
    with pytest.raises(build.DataError, match="missing|fehlt"):
        descent3.merge(str(tmp_path))
    with pytest.raises(build.DataError):
        descent3.read_hog(b"PK\3\4" + b"\0" * 100)
    with pytest.raises(build.DataError):
        descent3.read_hog(hog({"a": b"123456"})[:-1])
    with pytest.raises(build.DataError, match="bad.ogf"):
        descent3.convert({"bad.ogf": ogf(64, 64)[:-30]})
    with pytest.raises(build.Cancelled):
        descent3.build(folder, str(tmp_path), cancelled=lambda: True)


def test_demo(tmp_path, monkeypatch):
    """the installer: a script, behind it a .tar.gz in which every file is packed once more"""
    script = b"#!/bin/sh\nexit 1\n"
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w:gz") as tar:
        for name, data in {**game(), "run-demo.sh": b"no", "../evil.hog": b"no"}.items():
            info = tarfile.TarInfo("./" + descent3.DEMO_INSIDE + name)
            data = gzip.compress(data)
            info.size = len(data)
            tar.addfile(info, io.BytesIO(data))
    whole = script + out.getvalue()
    monkeypatch.setattr(descent3, "DEMO_ARCHIVE", len(script))
    monkeypatch.setattr(descent3, "DEMO_SHA256", hashlib.sha256(whole).hexdigest())
    asked = []

    def download(path, progress, line, cancelled, sources, size, sha256):
        asked.append((sources, size, sha256))
        with open(path, "wb") as f:
            f.write(whole)
    monkeypatch.setattr(demo, "_download", download)
    assert descent3.find(str(tmp_path)) is None
    data = descent3.fetch(str(tmp_path))
    assert descent3.find(str(tmp_path)) == descent3.find(data) == data
    assert sorted(os.listdir(data)) == sorted(descent3.ARCHIVES)
    assert descent3.merge(data)["text.txt"] == b"new"
    assert descent3.fetch(str(tmp_path)) == data and len(asked) == 1 and asked[0][2] == descent3.DEMO_SHA256
