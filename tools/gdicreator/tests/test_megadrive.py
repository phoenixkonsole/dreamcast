"""Cartridges and discs for the Mega Drive, made here: the creator finds them, turns them and puts them on Dreamcast discs."""
import os
import struct
import subprocess
import sys
import wave
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import GdData, read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, megadrive  # noqa: E402

DATA, FIRST, SECOND = 40, 310, 305               # sectors of the data and of two pieces of music


def cart(n, size=8192, mars=False):
    data = bytearray((i * n) & 255 for i in range(size))
    data[0x100:0x110] = b"SEGA 32X        " if mars else b"SEGA MEGA DRIVE "
    return bytes(data)


def smd(data):
    """the same as an image of the copier: blocks of 16 KB, the odd bytes first"""
    head = bytes((len(data) // 16384, 3, 0, 0, 0, 0, 0, 0, 0xAA, 0xBB, 6)).ljust(512, b"\0")
    return head + b"".join(data[i + 1:i + 16384:2] + data[i:i + 16384:2] for i in range(0, len(data), 16384))


def swapped(data):
    return b"".join(data[i:i + 2][::-1] for i in range(0, len(data), 2))


def user(n, mars=False):
    if n == 0:
        return (b"SEGADISCSYSTEM  " + (b"32X" if mars else b"")).ljust(2048, b"\0")
    return bytes([n]) * 2048


def disc(folder, name="Trip", mars=False):
    folder.mkdir(parents=True, exist_ok=True)
    raw = b"".join(b"\0" + b"\xff" * 10 + b"\0" + bytes((0, 2, n, 1)) + user(n, mars) + bytes(288) for n in range(DATA))
    (folder / (name + ".bin")).write_bytes(raw)
    for k, n in ((1, FIRST), (2, SECOND)):
        with wave.open(str(folder / f"{name} {k}.wav"), "wb") as w:
            w.setparams((2, 2, 44100, 0, "NONE", ""))
            w.writeframes(bytes([k]) * (2352 * n))
    (folder / (name + ".cue")).write_text(f'FILE "{name}.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n' + "".join(
        f'FILE "{name} {k}.wav" WAVE\n  TRACK 0{k + 1} AUDIO\n{"    PREGAP 00:02:00" + chr(10) if k == 1 else ""}    INDEX 01 00:00:00\n' for k in (1, 2)))
    return folder / (name + ".cue")


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "games"
    (f / "more").mkdir(parents=True)
    (f / "Beta_Game (PD).bin").write_bytes(cart(3))
    (f / "alpha.smd").write_bytes(smd(cart(5, 32768)))
    (f / "more" / "Cube.32x").write_bytes(cart(7, mars=True))
    (f / "wrong.bin").write_bytes(bytes(8192))
    with zipfile.ZipFile(f / "packed.zip", "w") as z:
        z.writestr("dir/Delta|x.md", cart(9, 8191))
        z.writestr("read me.txt", "no game")
    disc(f / "cd")
    disc(f / "cd32", "Zoom", True)
    return f


def contents(path):
    return read_iso(GdData(os.path.dirname(path)), image.GD_START)


def test_all_kinds(folder, tmp_path):
    assert games.detect(str(folder)) == (megadrive, str(folder))
    assert megadrive.list_maps(str(folder)) == ["MD/alpha", "MD/Beta Game (PD)", "32X/Cube", "MD/Delta-x", "CD/Trip", "CD32X/Zoom"]
    seen = []
    made = megadrive.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "MegaDrive.cdi"] and seen == sorted(seen) and seen[-1] == 1
    files = contents(made[0])
    assert files["GAMES.LST"][1] == (b"GAME001.MD|alpha\nGAME002.MD|Beta Game (PD)\nGAME003.32X|Cube\nGAME004.MD|Delta/x\n"
                                     b"DISC005.TOC|Trip\nDISC006.TOC|Zoom|x\n")
    for name, data in (("GAME001.MD", cart(5, 32768)), ("GAME002.MD", cart(3)), ("GAME003.32X", cart(7, mars=True)), ("GAME004.MD", cart(9, 8191) + b"\0")):
        assert files[name][1] == swapped(data), name
    assert files["DISC005.DAT"][1] == b"".join(user(n) for n in range(DATA))
    assert b"GNU GENERAL PUBLIC LICENSE" in files["LICENCE.TXT"][1] and b"SGDK" in files["LICENCE.TXT"][1]
    start = DATA + 150
    for name, first in (("DISC005.TOC", 4), ("DISC006.TOC", 6)):      # the music of both discs, one behind the other
        ident, tracks, end = struct.unpack_from("<4sII", files[name][1])
        assert (ident, tracks, end) == (b"MCD1", 3, start + FIRST + SECOND)
        assert [struct.unpack_from("<BBxxIIIB", files[name][1], 12 + i * 20) for i in range(3)] == [
            (1, 1, 0, DATA, 0, 0), (2, 0, start, FIRST, 0, first), (3, 0, start + FIRST, SECOND, 0, first + 1)]
    out = os.path.dirname(made[0])
    for n, k, size in ((4, 1, FIRST), (5, 2, SECOND), (6, 1, FIRST)):
        with open(os.path.join(out, f"track{n:02d}.raw"), "rb") as f:
            assert f.read(2352 * size) == bytes([k]) * (2352 * size)
    assert sorted(os.listdir(tmp_path / "out")) == ["MegaDrive.cdi", "MegaDrive_GDI"]


def test_one_game_and_chosen_ones(folder, tmp_path):
    one = str(folder / "alpha.smd")
    assert games.detect(one) == (megadrive, one)
    made, = megadrive.build(one, str(tmp_path / "a"), ["gdi"], line=lambda s: None)
    assert os.path.basename(os.path.dirname(made)) == "MegaDriveAlpha_GDI" and contents(made)["GAMES.LST"][1] == b"GAME001.MD|alpha\n"
    cue = str(folder / "cd" / "Trip.cue")
    for path in (cue, cue[:-3] + "bin"):             # the sheet beside it is found
        made, = megadrive.build(path, str(tmp_path / path[-3:]), ["gdi"], line=lambda s: None)     # contents() keeps files open: Windows then does not build there again
        assert struct.unpack_from("<4xI", contents(made)["DISC001.TOC"][1])[0] == 3
    made, = megadrive.build(str(folder), str(tmp_path / "c"), ["gdi"], ["32X/Cube", "Trip"], line=lambda s: None)
    assert contents(made)["GAMES.LST"][1] == b"GAME001.32X|Cube\nDISC002.TOC|Trip\n"
    with pytest.raises(build.DataError, match="None of the chosen"):
        megadrive.build(str(folder), str(tmp_path / "d"), maps=["CD/Cube"])


def test_command_line(folder, tmp_path):
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--megadrive", str(tmp_path / "o"), "--maps", "alpha,Cube", "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert contents(r.stdout.strip())["GAMES.LST"][1] == b"GAME001.MD|alpha\nGAME002.32X|Cube\n"


def test_wrong_files(tmp_path):
    (tmp_path / "a.bin").write_bytes(bytes(8192))
    (tmp_path / "b.zip").write_bytes(b"no archive")
    (tmp_path / "c.iso").write_bytes(b"SEGA SEGASATURN ".ljust(4096, b"\0"))
    (tmp_path / "d.cue").write_text("no sheet")
    (tmp_path / "e.cue").write_text('FILE "missing.bin" BINARY\n TRACK 01 MODE1/2352\n  INDEX 01 00:00:00\n')
    assert megadrive.find(str(tmp_path)) is None
    for source in ("", str(tmp_path)):
        with pytest.raises(build.DataError, match="No game of Mega Drive"):
            megadrive.build(source, str(tmp_path / "out"))
    (tmp_path / "f.md").write_bytes(cart(1))
    with pytest.raises(build.Cancelled):
        megadrive.build(str(tmp_path), str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []


def test_limits(tmp_path, monkeypatch):
    for n in range(4):
        (tmp_path / f"{n}.md").write_bytes(cart(n + 1, 400 * 2048))
    said = []
    monkeypatch.setattr(megadrive, "MOST", 3)
    monkeypatch.setattr(image, "CD_END", image.CD_START + 600)
    made = megadrive.build(str(tmp_path), str(tmp_path / "out"), line=said.append)
    assert len(made) == 1 and any("room for 3" in s for s in said) and any("too large" in s for s in said)
    with pytest.raises(build.DataError, match="too large"):
        megadrive.build(str(tmp_path), str(tmp_path / "out"), ["cdi"], line=said.append)
