"""Programs and CDs for the Jaguar emulator, made here: the creator finds them and puts them on Dreamcast discs."""
import os
import struct
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, jaguar  # noqa: E402


def module(n, size=0x4000):
    return bytes([n]) * 0x400 + b"\4\4\4\4\0\x80\x20\0" + bytes((i * n) & 255 for i in range(size - 0x408))


def coff():
    return (b"\1\x50" + bytes(0x16) + bytes(8) + struct.pack(">II", 0x1C, 0x4000)).ljust(400, b"\1")


def disc(path):
    return read_iso(open(os.path.join(os.path.dirname(path), "track03.iso"), "rb").read(), image.GD_START)


def cd(folder, name, swap=False, sessions=2):
    """audio tracks in sessions, as CUE with one BIN for each"""
    data = [bytes([1]) * jaguar.RAW * 20, (b"\0" * 64 + jaguar.MARK).ljust(jaguar.RAW * 30, b"\2"), bytes([3]) * jaguar.RAW * 10][:sessions + 1]
    cue = ""
    for i, d in enumerate(data):
        cue += ("REM SESSION %02d\n" % (min(i, sessions - 1) + 1)) + 'FILE "%s %d.bin" BINARY\n  TRACK %02d AUDIO\n    INDEX 01 00:00:00\n' % (name, i + 1, i + 1)
        (folder / ("%s %d.bin" % (name, i + 1))).write_bytes(jaguar.swapped(d) if swap else d)
    (folder / (name + ".cue")).write_text(cue)
    return data


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "jag"
    (f / "more").mkdir(parents=True)
    (f / "Beta_Game (PD).j64").write_bytes(module(1))
    (f / "alpha.rom").write_bytes(module(2))
    (f / "more" / "Gamma.cof").write_bytes(coff())
    (f / "wrong.rom").write_bytes(bytes(0x4000))
    with zipfile.ZipFile(f / "packed.zip", "w") as z:
        z.writestr("dir/Delta|x.jag", module(4))
        z.writestr("read me.txt", "no game")
    return f


def test_modules_and_programs(folder, tmp_path):
    assert games.detect(str(folder)) == (jaguar, str(folder))
    assert jaguar.list_maps(str(folder)) == ["Jaguar/alpha", "Jaguar/Beta Game (PD)", "Jaguar/Delta-x", "Jaguar/Gamma"]
    seen = []
    made = jaguar.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "Jaguar.cdi"] and seen == sorted(seen) and seen[-1] == 1
    files = disc(made[0])
    assert files["GAMES.LST"][1] == b"GAME001.ROM|alpha\nGAME002.J64|Beta Game (PD)\nGAME003.JAG|Delta/x\nGAME004.COF|Gamma\n"
    for name, data in (("GAME001.ROM", module(2)), ("GAME002.J64", module(1)), ("GAME003.JAG", module(4)), ("GAME004.COF", coff())):
        assert files[name][1] == data
    assert b"GNU GENERAL PUBLIC LICENSE" in files["LICENCE.TXT"][1]
    assert sorted(os.listdir(tmp_path / "out")) == ["Jaguar.cdi", "Jaguar_GDI"]


def test_chosen_ones_and_one(folder, tmp_path):
    made, = jaguar.build(str(folder), str(tmp_path / "a"), ["gdi"], ["Jaguar/Beta Game (PD)"], line=lambda s: None)
    assert os.path.basename(os.path.dirname(made)) == "JaguarBetaGame_GDI"
    one = str(folder / "alpha.rom")
    assert games.detect(one) == (jaguar, one)
    assert len(jaguar.build(one, str(tmp_path / "b"), line=lambda s: None)) == 2
    with pytest.raises(build.DataError, match="None of the chosen"):
        jaguar.build(str(folder), str(tmp_path / "c"), maps=["Jaguar/nothing"])


@pytest.mark.parametrize("swap", [False, True])
def test_several_cds(tmp_path, swap):
    """for the change of the CD: all of them in one list, whichever order their bytes have"""
    (tmp_path / "in").mkdir()
    data = cd(tmp_path / "in", "Part 1", swap)
    cd(tmp_path / "in", "Part 2")
    assert games.detect(str(tmp_path / "in"))[0] is jaguar
    assert jaguar.list_maps(str(tmp_path / "in")) == ["Jaguar/Part 1", "Jaguar/Part 2"]         # and not the BIN files
    made, = jaguar.build(str(tmp_path / "in"), str(tmp_path / "out"), ["gdi"], line=lambda s: None)
    files = disc(made)
    assert files["GAMES.LST"][1] == b"GAME001.JCD|Part 1\nGAME002.JCD|Part 2\n"
    jcd = files["GAME001.JCD"][1]
    assert jcd == files["GAME002.JCD"][1] and jcd[2048:] == jaguar.swapped(b"".join(data))        # words as the Dreamcast reads them
    magic, count, end, _ = struct.unpack_from("<4sIII", jcd)
    tracks = [struct.unpack_from("<BBHIII", jcd, 16 + 16 * i) for i in range(count)]
    assert magic == b"JCD1" and [t[:2] for t in tracks] == [(1, 1), (2, 2), (3, 2)]
    assert [t[3:] for t in tracks] == [(0, 20, 0), (20 + jaguar.GAP, 30, 20), (50 + jaguar.GAP, 10, 50)] and end == 60 + jaguar.GAP


def test_command_line(folder, tmp_path):
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--jaguar", str(tmp_path / "o"), "--maps", "alpha,Gamma", "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert disc(r.stdout.strip())["GAMES.LST"][1] == b"GAME001.ROM|alpha\nGAME002.COF|Gamma\n"


def test_wrong_files(tmp_path):
    (tmp_path / "a.rom").write_bytes(bytes(0x4000))
    (tmp_path / "b.zip").write_bytes(b"no archive")
    (tmp_path / "c.bin").write_bytes(b"\1" * 5000)                   # may be a program without a header, but nobody can tell
    assert jaguar.find(str(tmp_path)) is None and games.detect(str(tmp_path))[0] is not jaguar
    assert jaguar.list_maps(str(tmp_path)) == ["Jaguar/c"]
    os.remove(tmp_path / "c.bin")
    for source in ("", str(tmp_path)):
        with pytest.raises(build.DataError, match="Nothing for the Jaguar"):
            jaguar.build(source, str(tmp_path / "out"))
    cd(tmp_path, "music", sessions=1)
    with pytest.raises(build.DataError, match="no second session"):
        jaguar.build(str(tmp_path / "music.cue"), str(tmp_path / "out"))
    (tmp_path / "d.j64").write_bytes(module(1))
    with pytest.raises(build.Cancelled):
        jaguar.build(str(tmp_path), str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []


def test_limits(tmp_path, monkeypatch):
    for n in range(4):
        (tmp_path / f"{n}.j64").write_bytes(module(n + 1, 400 * 2048))
    said = []
    monkeypatch.setattr(jaguar, "MOST", 3)
    monkeypatch.setattr(image, "CD_END", image.CD_START + 600)
    made = jaguar.build(str(tmp_path), str(tmp_path / "out"), line=said.append)
    assert len(made) == 1 and any("room for 3" in s for s in said) and any("too large" in s for s in said)
    with pytest.raises(build.DataError, match="too large"):
        jaguar.build(str(tmp_path), str(tmp_path / "out"), ["cdi"], line=said.append)
