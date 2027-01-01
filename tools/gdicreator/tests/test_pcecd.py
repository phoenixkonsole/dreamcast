"""Images of PC Engine discs and HuCards, made here: the creator reads them and puts them on Dreamcast discs."""
import os
import struct
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import GdData, read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, pcecd, saturn  # noqa: E402

FIRST, DATA, LAST = 310, 40, 320                # sectors: music, data, music


def user(n):
    return (b"\0" * 32 + pcecd.MAGIC).ljust(106, b"\0").ljust(2048, b" ") if n == 1 else bytes([n]) * 2048


def raw(n):
    return (saturn.SYNC + bytes((0, 2, n, 1)) + user(n)).ljust(2352, b"\xee")


def music(k, n):
    return bytes([k]) * (2352 * n)


def time(n):
    return f"{n // 4500:02d}:{n // 75 % 60:02d}:{n % 75:02d}"


def cd(folder, name="Test CD"):
    """track 1 is music, 2 the data after a pause of 3 seconds, 3 music, as on the discs of the console"""
    folder.mkdir(exist_ok=True)
    (folder / f"{name}.bin").write_bytes(music(1, FIRST) + music(0, 225) + b"".join(raw(n) for n in range(DATA)) + music(0, 150) + music(3, LAST))
    second = FIRST + 225
    third = second + DATA + 150
    (folder / f"{name}.cue").write_text(
        f'FILE "{name}.bin" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n  TRACK 02 MODE1/2352\n    INDEX 00 {time(FIRST)}\n    INDEX 01 {time(second)}\n'
        f"  TRACK 03 AUDIO\n    INDEX 00 {time(second + DATA)}\n    INDEX 01 {time(third)}\n")
    return folder, second, third


def toc(data):
    magic, count, sgx, _, sectors, stored = struct.unpack_from("<4sBBHII", data)
    assert magic == b"PCE1" and len(data) == 96 + 16 * count
    return sgx, sectors, stored, data[16:80].rstrip(b"\0").decode("latin-1"), [struct.unpack_from("<BBBBIII", data, 96 + i * 16) for i in range(count)]


def quiet(text):
    pass


def test_gdi_with_a_cd(tmp_path):
    folder, second, third = cd(tmp_path / "game")
    assert games.detect(str(folder)) == (pcecd, str(folder))
    seen = []
    made = pcecd.build(str(folder), str(tmp_path / "out"), ["gdi"], progress=lambda p, t: seen.append(p), line=quiet)
    out = tmp_path / "out" / "PCEngineTestCd_GDI"
    assert made == [str(out / "disc.gdi")] and seen == sorted(seen) and seen[-1] == 1
    files = read_iso(GdData(out), image.GD_START)
    assert files["CD001.DAT"][1] == b"".join(user(n) for n in range(DATA)) and files["GAMES.LST"][1] == b"C|CD001|Test CD\n"
    assert toc(files["CD001.TOC"][1]) == (0, third + LAST, DATA, "Test CD", [
        (1, 0, 4, 0, 0, FIRST, 0), (2, 4, 0, 0, second, DATA, 0), (3, 0, 5, 0, third, LAST, 0)])
    assert (out / "track04.raw").read_bytes() == music(1, FIRST) and (out / "track05.raw").read_bytes() == music(3, LAST)
    assert sorted(os.listdir(tmp_path / "out")) == [out.name]


def test_several_games(tmp_path):
    folder, _, _ = cd(tmp_path / "games", "B Disc")
    cd(folder / "more", "Super (SGX)")
    (folder / "A_card.pce").write_bytes(bytes([7]) * 0x4000)
    (folder / "z.sgx").write_bytes(bytes(512) + bytes(0x2000))
    (folder / "broken.pce").write_bytes(bytes(1000))
    with zipfile.ZipFile(folder / "pack.zip", "w") as z:
        z.writestr("dir/Zipped.pce", bytes([9]) * 0x2000)
        z.writestr("Two (SGX).pce", bytes(0x2000))
        z.writestr("readme.txt", "x")
    assert pcecd.list_maps(str(folder)) == ["PC Engine/A card", "PC Engine/B Disc", "PC Engine/Super (SGX)", "PC Engine/Two (SGX)", "PC Engine/z", "PC Engine/Zipped"]
    said = []
    made = pcecd.build(str(folder), str(tmp_path / "out"), line=said.append)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "PCEngineGames.cdi"] and len(said) == 6
    files = read_iso(GdData(tmp_path / "out" / "PCEngineGames_GDI"), image.GD_START)
    assert files["GAMES.LST"][1].decode().split("\n") == ["H|GAME001.PCE|A card", "C|CD002|B Disc", "C|CD003|Super (SGX)", "S|GAME004.PCE|Two (SGX)", "S|GAME005.PCE|z", "H|GAME006.PCE|Zipped", ""]
    assert files["GAME001.PCE"][1] == bytes([7]) * 0x4000 and files["GAME006.PCE"][1] == bytes([9]) * 0x2000
    sgx, _, _, _, tracks = toc(files["CD003.TOC"][1])
    assert sgx == 1 and [t[2] for t in tracks] == [6, 0, 7]      # the music of the second CD is behind that of the first
    pcecd.build(str(folder), str(tmp_path / "one"), ["gdi"], ["PC Engine/A card"], line=quiet)
    assert "CD002.DAT" not in read_iso(GdData(tmp_path / "one" / "PCEngineACard_GDI"), image.GD_START)
    with pytest.raises(build.DataError, match="None of the chosen"):
        pcecd.build(str(folder), str(tmp_path / "c"), maps=["PC Engine/nothing"])


def test_music_comes_first_on_a_cdr(tmp_path):
    folder, _, _ = cd(tmp_path / "game")
    path, = pcecd.build(str(folder), str(tmp_path / "out"), ["cdi"], line=quiet)
    data = open(path, "rb").read()
    assert data[150 * 2352:][:FIRST * 2352] == music(1, FIRST)
    at = data.index(b"PCE1\3")                  # in one sector with the rest of its entries
    assert [t[2] for t in (struct.unpack_from("<BBBBIII", data, at + 96 + i * 16) for i in range(3))] == [1, 0, 2]


def test_without_a_game(tmp_path):
    made = pcecd.build("", str(tmp_path), line=quiet)
    assert made == [str(tmp_path / "PCEngineCDEmulator_GDI" / "disc.gdi"), str(tmp_path / "PCEngineCDEmulator.cdi")]
    files = read_iso((tmp_path / "PCEngineCDEmulator_GDI" / "track03.iso").read_bytes(), image.GD_START)
    assert "GAMES.LST" not in files and "LICENCE.TXT" in files


def test_command_line(tmp_path):
    folder, _, _ = cd(tmp_path / "game")
    (folder / "card.pce").write_bytes(bytes(0x2000))
    tool = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--pcecd", str(tmp_path / "o"), "--maps", "card", "--gdi", "--lang", "en"], capture_output=True, text=True)
    assert r.returncode == 0 and r.stdout.strip() == str(tmp_path / "o" / "PCEngineCard_GDI" / "disc.gdi"), r.stderr


def test_what_is_wrong(tmp_path, monkeypatch):
    (tmp_path / "other.cue").write_text('FILE "other.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n')
    (tmp_path / "other.bin").write_bytes(b"".join((saturn.SYNC + bytes((0, 2, n, 1))).ljust(2352, b"x") for n in range(4)))
    assert pcecd.find(str(tmp_path)) is None
    with pytest.raises(build.DataError, match="not the image of a PC Engine disc"):
        pcecd.read(str(tmp_path / "other.cue"))
    with pytest.raises(build.DataError, match="No game of the PC Engine"):
        pcecd.build(str(tmp_path), str(tmp_path / "out"))
    for n in range(3):
        (tmp_path / f"{n}.pce").write_bytes(bytes(0x2000))
    monkeypatch.setattr(pcecd, "MOST", 2)
    said = []
    pcecd.build(str(tmp_path), str(tmp_path / "out"), ["gdi"], line=said.append)
    assert any("room for 2 games" in s for s in said)
    with pytest.raises(build.Cancelled):
        pcecd.build(str(tmp_path), str(tmp_path / "gone"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "gone") == []
