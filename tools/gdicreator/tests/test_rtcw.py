import hashlib
import os
import sys
import zipfile
import zlib

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, demo, games, image, rtcw  # noqa: E402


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
