"""ROMs for Nintendon't, made here: the creator finds them, turns their bytes and puts them on Dreamcast discs."""
import os
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, nintendont  # noqa: E402


def rom(n, size=8192):
    return b"\x80\x37\x12\x40" + bytes((i * n) & 255 for i in range(size - 4))


def swapped(data, step):
    return b"".join(data[i:i + step][::-1] for i in range(0, len(data), step))


def disc(path):
    return read_iso(open(os.path.join(os.path.dirname(path), "track03.iso"), "rb").read(), image.GD_START)


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "roms"
    (f / "more").mkdir(parents=True)
    (f / "Beta_Game (PD).z64").write_bytes(rom(1))
    (f / "alpha.v64").write_bytes(swapped(rom(2), 2))
    (f / "more" / "Gamma.n64").write_bytes(swapped(rom(3), 4))
    (f / "wrong.z64").write_bytes(bytes(8192))
    with zipfile.ZipFile(f / "packed.zip", "w") as z:
        z.writestr("dir/Delta|x.z64", rom(4, 8190))
        z.writestr("read me.txt", "no game")
    return f


def test_all_orders_of_bytes(folder, tmp_path):
    assert games.detect(str(folder)) == (nintendont, str(folder))
    assert nintendont.list_maps(str(folder)) == ["N64/alpha", "N64/Beta Game (PD)", "N64/Delta-x", "N64/Gamma"]
    seen = []
    made = nintendont.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "Nintendont.cdi"] and seen == sorted(seen) and seen[-1] == 1
    files = disc(made[0])
    assert files["GAMES.LST"][1] == b"GAME001.N64|alpha\nGAME002.N64|Beta Game (PD)\nGAME003.N64|Delta/x\nGAME004.N64|Gamma\n"
    for name, data in (("GAME001.N64", rom(2)), ("GAME002.N64", rom(1)), ("GAME003.N64", rom(4, 8190) + bytes(2)), ("GAME004.N64", rom(3))):
        assert files[name][1] == swapped(data, 4)
    assert b"GNU GENERAL PUBLIC LICENSE" in files["LICENCE.TXT"][1]
    assert sorted(os.listdir(tmp_path / "out")) == ["Nintendont.cdi", "Nintendont_GDI"]


def test_chosen_games_and_one(folder, tmp_path):
    made, = nintendont.build(str(folder), str(tmp_path / "a"), ["gdi"], ["N64/Beta Game (PD)"], line=lambda s: None)
    assert os.path.basename(os.path.dirname(made)) == "NintendontBetaGame_GDI"
    assert disc(made)["GAMES.LST"][1] == b"GAME001.N64|Beta Game (PD)\n"
    one = str(folder / "alpha.v64")
    assert games.detect(one) == (nintendont, one)
    assert len(nintendont.build(one, str(tmp_path / "b"), line=lambda s: None)) == 2
    with pytest.raises(build.DataError, match="None of the chosen"):
        nintendont.build(str(folder), str(tmp_path / "c"), maps=["N64/nothing"])


def test_command_line(folder, tmp_path):
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--nintendont", str(tmp_path / "o"), "--maps", "alpha,Gamma", "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert disc(r.stdout.strip())["GAMES.LST"][1] == b"GAME001.N64|alpha\nGAME002.N64|Gamma\n"


def test_wrong_files(tmp_path):
    (tmp_path / "a.z64").write_bytes(bytes(8192))
    (tmp_path / "b.zip").write_bytes(b"no archive")
    assert nintendont.find(str(tmp_path)) is None
    for source in ("", str(tmp_path)):
        with pytest.raises(build.DataError, match="No game of the N64"):
            nintendont.build(source, str(tmp_path / "out"))
    (tmp_path / "c.z64").write_bytes(rom(1))
    with pytest.raises(build.Cancelled):
        nintendont.build(str(tmp_path), str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []


def test_limits(tmp_path, monkeypatch):
    for n in range(4):
        (tmp_path / f"{n}.z64").write_bytes(rom(n, 400 * 2048))
    said = []
    monkeypatch.setattr(nintendont, "MOST", 3)
    monkeypatch.setattr(image, "CD_END", image.CD_START + 600)
    made = nintendont.build(str(tmp_path), str(tmp_path / "out"), line=said.append)
    assert len(made) == 1 and any("room for 3" in s for s in said) and any("too large" in s for s in said)
    assert len([n for n in disc(made[0]) if n.startswith("GAME0")]) == 3
    with pytest.raises(build.DataError, match="too large"):
        nintendont.build(str(tmp_path), str(tmp_path / "out"), ["cdi"], line=said.append)
