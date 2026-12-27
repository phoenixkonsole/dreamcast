import os
import struct
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, sodium  # noqa: E402


def disc(folder):
    return read_iso((folder / "SodiumNights_GDI" / "track03.iso").read_bytes(), image.GD_START)


def test_without_data(tmp_path):
    seen = []
    made = sodium.build("", str(tmp_path), ["cdi", "gdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert made == [str(tmp_path / "SodiumNights_GDI" / "disc.gdi"), str(tmp_path / "SodiumNights.cdi")]
    assert seen == sorted(seen) and seen[-1] == 1
    files = disc(tmp_path)
    assert struct.unpack_from("<5I", files["CATALOG.BIN"][1], 4) == (2, 3, 3, 8, 1)
    assert {"UI.BIN", "TRACK01.BIN", "CAR02.BIN", "CIV02.BIN", "WHEELS.BIN", "SONG00.BIN"} <= set(files) and "IP.BIN" not in files
    assert sorted(os.listdir(tmp_path)) == ["SodiumNights.cdi", "SodiumNights_GDI"]
    with pytest.raises(build.Cancelled):
        sodium.build("", str(tmp_path), cancelled=lambda: True)


def test_folder_of_the_player(tmp_path, monkeypatch):
    from sdata import make
    game = tmp_path / "game"
    game.mkdir()
    assert sodium.find(str(game)) is None
    with pytest.raises(build.DataError):
        sodium.build(str(game), str(tmp_path / "out"))
    with zipfile.ZipFile(game / "demo.zip", "w") as z:
        z.writestr("Tracks/TRACKB1001.lzc", b"JDLZ")
    assert games.detect(str(game)) == (sodium, str(game))
    with pytest.raises(build.DataError):                    # nothing but a name in it
        sodium.build(str(game), str(tmp_path / "out"), line=lambda s: None)
    seen = []
    monkeypatch.setattr(make, "make", lambda places, say, step, ready: seen.append(places) or step(1) or {**ready, "CATALOG.BIN": b"theirs"})
    sodium.build(str(game), str(tmp_path / "out"), ["gdi"], line=lambda s: None)
    files = disc(tmp_path / "out")
    assert seen == [[str(game)]] and files["CATALOG.BIN"][1] == b"theirs" and {"UI.BIN", "SONG00.BIN"} <= set(files)
