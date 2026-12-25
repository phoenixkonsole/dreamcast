import io
import os
import struct
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, sam  # noqa: E402
from d3dc import sounds  # noqa: E402


def game(folder, names):
    os.makedirs(folder)
    with zipfile.ZipFile(os.path.join(folder, "1_00c.gro"), "w") as z:
        for n in names:
            z.writestr(n, sounds.test_wave() if n.endswith((".wav", ".mp3")) else b"Sounds/B.wav" if n.endswith(".wld") else b"x")
    return str(folder)


NAMES = ("Classes/Player.ecl", "Levels/One.wld", "Levels/Two.wld", "Sounds/A.wav", "Sounds/B.wav", "Music/M.mp3")


def test_which_game(tmp_path):
    found = game(tmp_path / "a" / "Sam", NAMES)
    assert games.detect(str(tmp_path / "a")) == (sam, found)
    assert sam.list_maps(found) == ["Levels/One", "Levels/Two"]
    (tmp_path / "doom" / "base").mkdir(parents=True)
    assert games.detect(str(tmp_path / "doom")) == (None, str(tmp_path / "doom"))
    with pytest.raises(build.DataError):
        games.detect(game(tmp_path / "b", ("Classes/Player.ecl", "Levels/LevelsMP/1_1.wld")))


def test_disc(tmp_path):
    source, seen = game(tmp_path / "a", NAMES), []
    made = sam.build(source, str(tmp_path / "out"), ["gdi"], ["Levels/Two"], lambda p, t: seen.append(p), pytest.fail)
    assert [os.path.relpath(m, tmp_path) for m in made] == [os.path.join("out", "SeriousSam_GDI", "disc.gdi")]
    assert seen == sorted(seen) and seen[-1] == 1
    track = (tmp_path / "out/SeriousSam_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert files["1ST_READ.BIN"] and files["SAM.EH"]
    z = zipfile.ZipFile(io.BytesIO(files["SAM.GRO"]))
    assert "Levels/One.wld" not in z.namelist()
    # the sound of the level lies next to it
    assert z.namelist().index("Sounds/B.wav") == z.namelist().index("Levels/Two.wld") + 1
    assert z.read("Sounds/B.wav")[:4] == b"SADP"
    music = z.getinfo("Music/M.mp3")
    name, extra = struct.unpack_from("<HH", files["SAM.GRO"], music.header_offset + 26)
    start = music.header_offset + 30 + name + extra
    assert start % 2048 == 0 and files["SAM.GRO"][start:start + 4] == b"SADS"
    assert os.listdir(tmp_path / "out") == ["SeriousSam_GDI"]


def test_cancel_and_wrong_folder(tmp_path):
    source = game(tmp_path / "a", NAMES)
    with pytest.raises(build.Cancelled):
        sam.build(source, str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []
    with pytest.raises(build.DataError):
        sam.build(source, source)


def test_base_of_an_effect(tmp_path):
    """The engine computes water from the pixels of another texture: that one must stay as it is."""
    from sedc import convert
    head = b"TVER" + struct.pack("<i", 4)
    pixels = head + b"TDAT" + struct.pack("<I5i", 0, 32, 32, 1, 0, 1) + b"FRMS" + bytes(32 * 32 * 3)
    name = b"Textures\\Base.tex"
    water = head + b"TDAT" + struct.pack("<I5i", 0, 64, 64, 1, 0, 1) + b"FXDT" + bytes(8) + \
        b"BAST" + b"DFNM" + struct.pack("<i", len(name)) + name
    folder = tmp_path / "a"
    folder.mkdir()
    with zipfile.ZipFile(folder / "1_00c.gro", "w") as z:
        z.writestr("Textures/Water.tex", water)
        z.writestr("Textures/Base.tex", pixels)
    convert.convert(str(folder), str(tmp_path / "out"), jobs=1)
    z = zipfile.ZipFile(tmp_path / "out/SAM.GRO")
    assert b"FRMS" in z.read("Textures/Base.tex") and b"DCTX" not in z.read("Textures/Base.tex")
