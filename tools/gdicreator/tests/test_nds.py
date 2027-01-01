"""Games for the Nintendo DS, made here: the creator knows them by their header and puts them on Dreamcast discs."""
import os
import struct
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, nds  # noqa: E402


def rom(n, size=8192, unit=0):
    head = bytearray(0x160)
    head[0x12] = unit
    struct.pack_into("<8I", head, 0x20, 0x200, 0x02000000, 0x02000000, 1024, 0x600, 0x02380000, 0x02380000, 512)
    struct.pack_into("<H", head, 0x15E, nds.crc16(head[:0x15E]))
    return bytes(head) + bytes((i * n) & 127 for i in range(size - 0x160))


def disc(path):
    return read_iso(open(os.path.join(os.path.dirname(path), "track03.iso"), "rb").read(), image.GD_START)


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "games"
    (f / "more").mkdir(parents=True)
    (f / "Beta_Game (PD).nds").write_bytes(rom(1))
    (f / "more" / "alpha.NDS").write_bytes(rom(2) + b"\xff" * 50000)
    (f / "wrong.nds").write_bytes(bytes(8192))
    (f / "only for the DSi.nds").write_bytes(rom(5, unit=3))
    (f / "cut off.nds").write_bytes(rom(6)[:0x400])
    with zipfile.ZipFile(f / "packed.zip", "w") as z:
        z.writestr("dir/Delta|x.nds", rom(4, 8190))
        z.writestr("read me.txt", "no game")
    return f


def test_sum_of_the_header():
    assert nds.crc16(b"123456789") == 0x4B37 and nds.crc16(b"") == 0xFFFF


def test_folder(folder, tmp_path):
    assert games.detect(str(folder)) == (nds, str(folder))
    assert nds.list_maps(str(folder)) == ["NDS/alpha", "NDS/Beta Game (PD)", "NDS/Delta-x"]
    seen = []
    made = nds.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "NintendoDS.cdi"] and seen == sorted(seen) and seen[-1] == 1
    files = disc(made[0])
    assert files["GAMES.LST"][1] == b"GAME001.NDS|alpha\nGAME002.NDS|Beta Game (PD)\nGAME003.NDS|Delta/x\n"
    alpha = files["GAME001.NDS"][1]                 # without its empty end
    assert alpha[:8192] == rom(2) and len(alpha) <= 8192 + 2048 and not alpha[8192:].strip(b"\xff")
    assert files["GAME002.NDS"][1] == rom(1) and files["GAME003.NDS"][1] == rom(4, 8190)
    assert b"GNU GENERAL PUBLIC LICENSE" in files["LICENCE.TXT"][1]
    assert sorted(os.listdir(tmp_path / "out")) == ["NintendoDS.cdi", "NintendoDS_GDI"]


def test_chosen_games_and_one(folder, tmp_path):
    made, = nds.build(str(folder), str(tmp_path / "a"), ["gdi"], ["NDS/Beta Game (PD)"], line=lambda s: None)
    assert os.path.basename(os.path.dirname(made)) == "NintendoDSBetaGame_GDI"
    assert disc(made)["GAMES.LST"][1] == b"GAME001.NDS|Beta Game (PD)\n"
    one = str(folder / "more" / "alpha.NDS")
    assert games.detect(one) == (nds, one)
    assert len(nds.build(one, str(tmp_path / "b"), line=lambda s: None)) == 2
    with pytest.raises(build.DataError):
        nds.build(str(folder), str(tmp_path / "c"), maps=["NDS/nothing"])


def test_command_line(folder, tmp_path):
    tool = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--nds", str(tmp_path / "o"), "--maps", "alpha,Delta-x", "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert disc(str(tmp_path / "o" / "NintendoDS_GDI" / "disc.gdi"))["GAMES.LST"][1] == b"GAME001.NDS|alpha\nGAME002.NDS|Delta/x\n"


def test_nothing_there_and_cancelled(tmp_path):
    assert nds.find(str(tmp_path)) is None
    for source in ("", str(tmp_path)):
        with pytest.raises(build.DataError):
            nds.build(source, str(tmp_path / "out"))
    (tmp_path / "a.nds").write_bytes(rom(1))
    with pytest.raises(build.Cancelled):
        nds.build(str(tmp_path), str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []


def test_too_many(tmp_path, monkeypatch):
    for i in range(5):
        (tmp_path / ("g%d.nds" % i)).write_bytes(rom(i + 1))
    monkeypatch.setattr(nds, "MOST", 3)
    said = []
    made = nds.build(str(tmp_path), str(tmp_path / "out"), ["gdi"], line=said.append)
    assert disc(made[0])["GAMES.LST"][1].count(b"\n") == 3 and any("3" in s for s in said)
