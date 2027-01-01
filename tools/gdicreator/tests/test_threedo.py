"""Discs of the 3DO, made here: the creator finds them, takes the data out of raw sectors and puts them on Dreamcast discs."""
import os
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, threedo  # noqa: E402


def plain(n, sectors=4, blocks=None):
    head = bytearray(threedo.LABEL + bytes(2042))
    head[80:84] = (sectors if blocks is None else blocks).to_bytes(4, "big")
    return bytes(head) + b"".join(bytes((i * n + s) & 255 for i in range(2048)) for s in range(1, sectors))


def raw(data, mode):
    skip, out = {1: 16, 2: 24}[mode], b""
    for i in range(0, len(data), 2048):
        head = threedo.SYNC + bytes((0, 2, i // 2048, mode)) + bytes(skip - 16)
        out += head + data[i:i + 2048] + b"\xee" * (2352 - skip - 2048)
    return out


def disc(path):
    return read_iso(open(os.path.join(os.path.dirname(path), "track03.iso"), "rb").read(), image.GD_START)


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "discs"
    (f / "more").mkdir(parents=True)
    (f / "Beta_Game (Demo).iso").write_bytes(plain(1))
    (f / "alpha.bin").write_bytes(raw(plain(2), 1))
    (f / "alpha.cue").write_text('FILE "alpha.bin" BINARY\n  TRACK 01 MODE1/2352\n')
    (f / "more" / "Gamma.img").write_bytes(raw(plain(3), 2))
    (f / "other console.iso").write_bytes(bytes(32768) + b"\x01CD001" + bytes(4096))
    with zipfile.ZipFile(f / "packed.zip", "w") as z:
        z.writestr("dir/Delta|x.iso", plain(4, 5, 3))
        z.writestr("read me.txt", "no disc")
    return f


def test_all_kinds(folder, tmp_path):
    assert games.detect(str(folder)) == (threedo, str(folder))
    assert threedo.list_maps(str(folder)) == ["3DO/alpha", "3DO/Beta Game (Demo)", "3DO/Delta-x", "3DO/Gamma"]
    seen = []
    made = threedo.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "3DO.cdi"] and seen == sorted(seen) and seen[-1] == 1
    files = disc(made[0])
    assert files["GAMES.LST"][1] == b"GAME001.3DO|alpha\nGAME002.3DO|Beta Game (Demo)\nGAME003.3DO|Delta/x\nGAME004.3DO|Gamma\n"
    for name, data in (("GAME001.3DO", plain(2)), ("GAME002.3DO", plain(1)), ("GAME003.3DO", plain(4, 5, 3)[:3 * 2048]), ("GAME004.3DO", plain(3))):
        assert files[name][1] == data
    assert b"non-commercial" in files["LICENCE.TXT"][1] and b"GNU GENERAL PUBLIC LICENSE" in files["GPL2.TXT"][1]
    assert len(files["BOOT.ROM"][1]) == 128 * 1024
    assert sorted(os.listdir(tmp_path / "out")) == ["3DO.cdi", "3DO_GDI"]


def test_chosen_games_and_one(folder, tmp_path):
    made, = threedo.build(str(folder), str(tmp_path / "a"), ["gdi"], ["3DO/Beta Game (Demo)"], line=lambda s: None)
    assert os.path.basename(os.path.dirname(made)) == "3DO_BetaGame_GDI"
    assert disc(made)["GAMES.LST"][1] == b"GAME001.3DO|Beta Game (Demo)\n"
    for one in ("alpha.bin", "alpha.cue"):
        assert games.detect(str(folder / one)) == (threedo, str(folder / one))
        made, = threedo.build(str(folder / one), str(tmp_path / one), ["gdi"], line=lambda s: None)
        assert disc(made)["GAME001.3DO"][1] == plain(2)
    with pytest.raises(build.DataError, match="None of the chosen"):
        threedo.build(str(folder), str(tmp_path / "c"), maps=["3DO/nothing"])


def test_command_line(folder, tmp_path):
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--threedo", str(tmp_path / "o"), "--maps", "alpha,Gamma", "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert disc(r.stdout.strip())["GAMES.LST"][1] == b"GAME001.3DO|alpha\nGAME002.3DO|Gamma\n"


def test_wrong_files(tmp_path):
    (tmp_path / "a.iso").write_bytes(bytes(8192))
    (tmp_path / "b.zip").write_bytes(b"no archive")
    assert threedo.find(str(tmp_path)) is None
    for source in ("", str(tmp_path)):
        with pytest.raises(build.DataError, match="No disc of the 3DO"):
            threedo.build(source, str(tmp_path / "out"))
    (tmp_path / "c.iso").write_bytes(plain(1))
    with pytest.raises(build.Cancelled):
        threedo.build(str(tmp_path), str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []


def test_limits(tmp_path, monkeypatch):
    for n in range(4):
        (tmp_path / f"{n}.iso").write_bytes(plain(n, 400))
    said = []
    monkeypatch.setattr(threedo, "MOST", 3)
    monkeypatch.setattr(image, "CD_END", image.CD_START + 600)
    made = threedo.build(str(tmp_path), str(tmp_path / "out"), line=said.append)
    assert len(made) == 1 and any("room for 3" in s for s in said) and any("too large" in s for s in said)
    assert len([n for n in disc(made[0]) if n.startswith("GAME0")]) == 3
    with pytest.raises(build.DataError, match="too large"):
        threedo.build(str(tmp_path), str(tmp_path / "out"), ["cdi"], line=said.append)
