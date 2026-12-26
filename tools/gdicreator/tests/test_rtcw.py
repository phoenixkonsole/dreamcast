import hashlib
import io
import os
import struct
import sys
import wave
import zipfile
import zlib

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, demo, games, image, rtcw  # noqa: E402
from rtcwdata import convert  # noqa: E402


def pak(folder, names):
    os.makedirs(folder)
    path = os.path.join(folder, "pak0.pk3")
    with zipfile.ZipFile(path, "w") as z:
        for n in names:
            z.writestr(n, b"x")
    return path


def installer(licence, archive):
    """like the real one: streams with their checksum behind them"""
    out, where = b"MZ" + bytes(98), []
    for data in (licence, archive):
        where.append(len(out))
        c = zlib.compressobj(wbits=-15)
        out += c.compress(data) + c.flush() + zlib.crc32(data).to_bytes(4, "little") + b"rest"
    return out, where


def test_which_game(tmp_path):
    pak(tmp_path / "a" / "demomain", ["maps/escape1.bsp"])
    assert games.detect(str(tmp_path / "a")) == (rtcw, str(tmp_path / "a" / "demomain"))
    pak(tmp_path / "quake" / "baseq3", ["maps/q3dm1.bsp"])
    assert games.detect(str(tmp_path / "quake")) == (None, str(tmp_path / "quake"))
    pak(tmp_path / "full" / "Main", ["maps/escape1.bsp", "maps/escape2.bsp"])
    with pytest.raises(build.DataError):
        games.detect(str(tmp_path / "full"))


def test_disc(tmp_path):
    source, seen = os.path.dirname(pak(tmp_path / "a", ["ui/test.txt", "maps/test.map"])), []
    made = rtcw.build(source, str(tmp_path / "out"), ["gdi"], None, lambda p, t: seen.append(p), pytest.fail)
    assert [os.path.relpath(m, tmp_path) for m in made] == [os.path.join("out", "Wolfenstein_GDI", "disc.gdi")]
    assert seen == sorted(seen) and seen[-1] == 1
    track = (tmp_path / "out/Wolfenstein_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert files["1ST_READ.BIN"]
    (tmp_path / "x.pk3").write_bytes(files["demomain/pak0.pk3"])
    assert len(files["demomain/pak0.pk3"]) % 2048 == 0       # the engine reads whole sectors
    assert zipfile.ZipFile(tmp_path / "x.pk3").namelist() == ["ui/test.txt"]
    assert os.listdir(tmp_path / "out") == ["Wolfenstein_GDI"]


def test_demo(tmp_path, monkeypatch):
    archive = open(pak(tmp_path / "a", ["maps/escape1.bsp"]), "rb").read()
    data, where = installer(b"Licence \x93A\x94", archive)
    monkeypatch.setattr(rtcw, "EDITIONS", (("first", 1, "", 0, 0), ("second", len(data), hashlib.sha256(data).hexdigest(), *where)))
    asked = []

    def download(path, progress, line, cancelled, sources, size, sha256):
        if sources == ("first",):
            raise build.DataError("not there")
        asked.append(sources)
        with open(path, "wb") as f:
            f.write(data)
    monkeypatch.setattr(demo, "_download", download)
    out = str(tmp_path / "out")
    with pytest.raises(build.Cancelled):
        rtcw.fetch(out, lambda text: False)
    folder = rtcw.fetch(out, lambda text: text == "Licence “A”")     # does not download again
    assert asked == [("second",)]
    assert sorted(os.listdir(folder)) == ["License.txt", "pak0.pk3"]
    assert open(os.path.join(folder, "pak0.pk3"), "rb").read() == archive
    assert rtcw.fetch(out, None) == folder == rtcw.find(out)


def test_cancel(tmp_path):
    source = os.path.dirname(pak(tmp_path / "a", ["ui/test.txt"]))
    with pytest.raises(build.Cancelled):
        rtcw.build(source, str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []


def wav(left, right=None, rate=22050):
    out = io.BytesIO()
    with wave.open(out, "wb") as w:
        w.setnchannels(1 if right is None else 2)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(np.array([left] if right is None else [left, right]).T.astype("<i2").tobytes())
    return out.getvalue()


def played(codes):
    """what the sound chip makes of it"""
    value, step, out = 0, 127, []
    for c in (n for b in codes for n in (b & 15, b >> 4)):
        change = min(step * (2 * (c & 7) + 1) >> 3, 32767)
        value = max(-32768, min(32767, value - change if c & 8 else value + change))
        step = max(127, min(24576, step * convert.ADPCM_STEPS[c & 7] >> 8))
        out.append(value)
    return np.array(out)


def test_sounds():
    t = np.arange(22050 * 4) / 22050
    low, high = 9000 * np.sin(t * 300 * 6.283), 3000 * np.sin(t * 8000 * 6.283)

    def parts(name, data):
        d = convert.chip_sound(name, data)
        kind, rate, sides, late, count, mouth = struct.unpack_from("<4sHBBII", d)
        assert kind == b"RTSD" and len(d) % 32 == 0
        return rate, sides, late, count, d[32 + -(-mouth // 32) * 32:]

    # as much as is needed: only high tones get 22 kHz, and only if one channel can play it at once
    assert parts("sound/world/a.wav", wav(low))[0] == 8000
    assert parts("sound/weapons/a.wav", wav(low[:22050] + high[:22050]))[0] == 22050
    assert parts("sound/world/a.wav", wav(low + high))[0] == 11025
    assert parts("sound/weapons/colt/a.wav", wav(low))[2] == 1
    rate, sides, late, count, data = parts("sound/weapons/a.wav", wav(low[:22050] + high[:22050]))
    assert (sides, late, count) == (1, 0, 22050)
    wrong = played(data)[:count] - low[:22050] - high[:22050]
    assert np.sqrt((wrong ** 2).mean()) < 900
    # music: both sides in blocks, and at 0 again at the end, because it goes on with the start
    rate, sides, late, count, data = parts("sound/music/a.wav", wav(low, high))
    assert (rate, sides) == (22050, 2) and len(data) % 8192 == 0
    for side, tone in enumerate((low, high)):
        codes = b"".join(data[i:i + 4096] for i in range(side * 4096, len(data), 8192))
        out = played(codes)
        assert out[count - 1] == out[-1] == 0
        assert np.sqrt(((out[:80000] - tone[:80000]) ** 2).mean()) < 900


def test_plain_sound():
    """et/tools/etdata/convert.py makes its sounds with it"""
    with wave.open(io.BytesIO(convert.sound(wav(np.zeros(2205), np.zeros(2205))))) as w:
        assert (w.getnchannels(), w.getframerate(), w.getnframes()) == (1, 11025, 1102)


def test_order(tmp_path):
    path = str(tmp_path / "a.pk3")
    names = ["z/unknown.txt", convert.ORDER[5], "a/unknown.wav", convert.ORDER[2].upper()]
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for n in names:
            z.writestr(n, n.encode() * 50, zipfile.ZIP_STORED if n.endswith(".wav") else None)
    convert.in_order(path)
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None
        assert [i.filename for i in sorted(z.infolist(), key=lambda i: i.header_offset)] == [names[3], names[1], names[0], names[2]]
        assert all(z.read(n) == n.encode() * 50 for n in names)
        assert z.getinfo("a/unknown.wav").compress_type == zipfile.ZIP_STORED
    assert os.listdir(tmp_path) == ["a.pk3"]
