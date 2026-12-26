import importlib.util
import os
import struct
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, redline  # noqa: E402

spec = importlib.util.spec_from_file_location("rdata_files", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "redline", "tests", "test_rdata.py"))
own = importlib.util.module_from_spec(spec)
spec.loader.exec_module(own)            # writes tracks and cars in the formats of the games


def disc(folder):
    return read_iso((folder / "RedlineAtlas_GDI" / "track03.iso").read_bytes(), image.GD_START)


def test_without_data(tmp_path):
    seen = []
    made = redline.build("", str(tmp_path), ["cdi", "gdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert made == [str(tmp_path / "RedlineAtlas_GDI" / "disc.gdi"), str(tmp_path / "RedlineAtlas.cdi")]
    assert seen == sorted(seen) and seen[-1] == 1
    files = disc(tmp_path)
    assert struct.unpack_from("<II", files["CATALOG.BIN"][1], 4) == (3, 3)
    assert {"UI.BIN", "MUSIC.BIN", "CHASE.BIN", "CIVIL02.BIN", "POLICE00.BIN", "TRACK02.BIN", "CAR02.BIN"} <= set(files) and "TRACK03.BIN" not in files
    assert sorted(os.listdir(tmp_path)) == ["RedlineAtlas.cdi", "RedlineAtlas_GDI"]
    with pytest.raises(build.Cancelled):
        redline.build("", str(tmp_path), cancelled=lambda: True)


def test_folder_with_archive(tmp_path):
    game = tmp_path / "game"
    own.write(game / "tracks", 4)
    (game / "fast").mkdir()
    (game / "fast" / "car.viv").write_bytes(own.viv({"car.fce": own.fce(False), "car00.tga": own.tga(128)}))
    own.write(tmp_path / "x" / "gamedata" / "trk009", 3)
    (tmp_path / "x" / "gamedata" / "trk009" / "siren.bnk").write_bytes(own.bnk([own.wave(800)]))
    (tmp_path / "x" / "gamedata" / "trk009" / "a.asf").write_bytes(own.piece(100, 1))
    with zipfile.ZipFile(game / "demo.zip", "w") as z:
        for n in os.listdir(tmp_path / "x" / "gamedata" / "trk009"):
            z.write(tmp_path / "x" / "gamedata" / "trk009" / n, "gamedata/trk009/" + n)
        z.writestr("../../outside.frd", b"x")
        z.writestr("setup.exe", b"x")
        z.writestr("fedata/sci20.ffn", own.ffn({72: (8, 10, 2), 105: (3, 10, 2)}))
        z.writestr("speech/english/copspch.bnk", own.bnk([own.wave(3000, False)] * 9))
    assert games.detect(str(game)) == (redline, str(game))
    redline.build(str(game), str(tmp_path / "out"), ["gdi"], line=lambda s: None)
    files = disc(tmp_path / "out")
    assert struct.unpack_from("<II", files["CATALOG.BIN"][1], 4) == (5, 4)
    assert {"SOUNDS.BIN", "SONG02.BIN", "FONT.BIN", "SPEECH.BIN"} <= set(files)
    assert not list(tmp_path.rglob("outside.frd"))
    redline.build(str(game / "demo.zip"), str(tmp_path / "zip"), ["gdi"], line=lambda s: None)
    assert struct.unpack_from("<II", disc(tmp_path / "zip")["CATALOG.BIN"][1], 4) == (4, 3)


def test_nothing_to_read(tmp_path):
    (tmp_path / "a.txt").write_text("x")
    assert redline.find(str(tmp_path)) is None
    with pytest.raises(build.DataError):
        redline.build(str(tmp_path), str(tmp_path / "out"))
