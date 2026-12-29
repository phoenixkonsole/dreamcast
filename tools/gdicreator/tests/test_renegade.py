import hashlib
import io
import os
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, demo, games, image, renegade  # noqa: E402


def folder(path, names=renegade.DATA):
    os.makedirs(path)
    for n in names:
        (path / n).write_bytes(n.encode())
    return str(path)


def test_which_game(tmp_path):
    data = folder(tmp_path / "a" / "RenegadeDemo")
    assert games.detect(str(tmp_path / "a")) == (renegade, data)
    folder(tmp_path / "full" / "Data", ["always.dat", "M01.mix", "C&C_Field.mix"])
    with pytest.raises(build.DataError):
        games.detect(str(tmp_path / "full"))


def test_disc(tmp_path, monkeypatch):
    from rendata import convert

    def main(source, target, part="", step=None):
        for i, name in enumerate(convert.FILES):
            step(i / 6)
            with open(os.path.join(target, name), "wb") as f:
                f.write(name.encode() * 400)
    monkeypatch.setattr(convert, "main", main)
    source, seen = folder(tmp_path / "a"), []
    made = renegade.build(source, str(tmp_path / "out"), ["gdi", "cdi"], None, lambda p, t: seen.append(p), pytest.fail)
    assert [os.path.relpath(m, tmp_path / "out") for m in made] == [os.path.join("Renegade_GDI", "disc.gdi"), "Renegade.cdi"]
    assert seen == sorted(seen) and seen[-1] == 1
    track = (tmp_path / "out/Renegade_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert files["1ST_READ.BIN"] == renegade._read("1ST_READ.BIN")
    assert all(files[n].startswith(n.encode() * 400) for n in convert.FILES)
    assert sorted(os.listdir(tmp_path / "out")) == ["Renegade.cdi", "Renegade_GDI"]
    with pytest.raises(build.Cancelled):
        renegade.build(source, str(tmp_path / "no"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "no") == []


def test_demo(tmp_path, monkeypatch):
    whole = io.BytesIO()
    whole.write(b"MZ a program")
    with zipfile.ZipFile(whole, "a") as z:
        z.writestr("FILE0003.DAT", b"\1\2window\0YOU MUST READ \x93this\x94\0more")
        for n in (*renegade.DATA, "RENEGADEDEMO.EXE"):
            z.writestr(n, n)
    data = whole.getvalue()
    monkeypatch.setattr(renegade, "SHA256", hashlib.sha256(data).hexdigest())
    asked = []

    def download(path, progress, line, cancelled, sources, size, sha256):
        asked.append(sources)
        with open(path, "wb") as f:
            f.write(data)
    monkeypatch.setattr(demo, "_download", download)
    out = str(tmp_path / "out")
    with pytest.raises(build.Cancelled):
        renegade.fetch(out, lambda text: False)
    assert renegade.find(out) is None
    got = renegade.fetch(out, lambda text: text == "YOU MUST READ “this”")      # does not download again
    assert asked == [renegade.SOURCES]
    assert sorted(os.listdir(got)) == sorted([*renegade.DATA, "License.txt"])
    assert renegade.fetch(out, None) == got == renegade.find(out)


def test_music(tmp_path):
    """own recordings replace the built-in pieces of their kind; everything ends in silence"""
    import struct
    import wave
    import numpy as np
    from rendata import music
    os.makedirs(tmp_path / "Music")
    tone = (np.sin(np.arange(22050 * 3) * .1) * 9000).astype("<i2").tobytes()
    for name in ("My menu.wav", "Battle.wav"):
        with wave.open(str(tmp_path / "Music" / name), "wb") as w:
            w.setparams((1, 2, 22050, 0, "NONE", ""))
            w.writeframes(tone)
    (tmp_path / "Music" / "broken.mp3").write_bytes(b"no music")
    seen = []
    music.write(str(tmp_path), str(tmp_path / "music.dat"), seen.append)
    data = (tmp_path / "music.dat").read_bytes()
    mark, count, size, _ = struct.unpack_from("<4s3I", data)
    assert (mark, count, len(data)) == (b"RENM", 2, 16 + 2 * 16 + size)
    assert [struct.unpack_from("<4I", data, 16 + 16 * i)[2:] for i in range(2)] == [(22050, 0), (22050, 1)]
    assert seen == sorted(seen) and seen[-1] == 1
    factor = (230, 230, 230, 230, 307, 409, 512, 614)
    for i in range(count):
        at, length, _, _ = struct.unpack_from("<4I", data, 16 + 16 * i)
        value, step, loudest = 0, 127, 0
        for byte in data[16 + 16 * count + at:][:length]:
            for c in (byte & 15, byte >> 4):
                change = step * (2 * (c & 7) + 1) >> 3
                value = value - change if c & 8 else value + change
                step = max(127, min(24576, step * factor[c & 7] >> 8))
                loudest = max(loudest, abs(value))
        assert abs(value) < 100 and 3000 < loudest < 32000
