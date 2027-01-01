"""Programs of the Xbox, made here: the creator finds them in all their forms and puts them on Dreamcast discs."""
import io
import os
import struct
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, xbox, xdvdfs  # noqa: E402

BASE = 0x10000


def xbe(title, sections=(), rest=b""):
    """a header with a title and sections, and no code"""
    names = b"".join(n.encode() + b"\0" for n, _ in sections)
    table, at = 0x400, 0x1000
    head = bytearray(0x1000)
    head[:4] = b"XBEH"
    struct.pack_into("<II", head, 0x104, BASE, 0x1000)
    struct.pack_into("<III", head, 0x118, BASE + 0x200, len(sections), BASE + table)
    head[0x20C:0x20C + 2 * len(title)] = title.encode("utf-16-le")
    place, data = table + 56 * len(sections), b""
    head[place:place + len(names)] = names
    for i, (n, d) in enumerate(sections):
        struct.pack_into("<12xIII", head, table + 56 * i, at + len(data), len(d), BASE + place)
        place += len(n) + 1
        data += d
    return bytes(head) + data + rest


def iso(files, front=0):
    f = io.BytesIO()
    xdvdfs.write(f, files)
    return bytes(front) + f.getvalue()


def disc(path):
    return read_iso(open(os.path.join(os.path.dirname(path), "track03.iso"), "rb").read(), image.GD_START)


def tree(data):
    f = io.BytesIO(data)
    return {e.path: data[e.offset:e.offset + e.size] for e in xdvdfs.read_tree(f)}


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "programs"
    (f / "homebrew" / "data").mkdir(parents=True)
    (f / "homebrew" / "Default.XBE").write_bytes(xbe("My Brew|1"))
    (f / "homebrew" / "data" / "a.bin").write_bytes(b"a" * 5000)
    (f / "homebrew" / "tool.xbe").write_bytes(xbe("a part of it"))
    (f / "alone_game.xbe").write_bytes(xbe(""))
    (f / "disc.iso").write_bytes(iso({"default.xbe": xbe("Zeta"), "media/b.bin": b"b" * 3000, "empty": b""}, 0x2080000))
    (f / "other console.iso").write_bytes(bytes(32768) + b"\x01CD001" + bytes(40960))
    with zipfile.ZipFile(f / "packed.zip", "w") as z:
        z.writestr("dir/default.xbe", xbe("From a ZIP"))
        z.writestr("dir/sub/c.bin", b"c" * 10)
        z.writestr("dir/second.xbe", xbe("a part too"))
        z.writestr("read me.txt", "nothing")
    with zipfile.ZipFile(f / "packed2.zip", "w") as z:
        z.writestr("Nice Disc.iso", iso({"default.xbe": xbe("Zeta"), "d": b"d"}))
    return f


def test_all_kinds(folder, tmp_path):
    assert games.detect(str(folder)) == (xbox, str(folder))
    assert xbox.list_maps(str(folder)) == ["Xbox/alone game", "Xbox/From a ZIP", "Xbox/My Brew-1", "Xbox/Nice Disc", "Xbox/Zeta"]
    seen = []
    made = xbox.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "Xbox.cdi"] and seen == sorted(seen) and seen[-1] == 1
    files = disc(made[0])
    assert files["GAMES.LST"][1] == b"GAME001.XIS|alone game\nGAME002.XIS|From a ZIP\nGAME003.XIS|My Brew/1\nGAME004.XIS|Nice Disc\nGAME005.XIS|Zeta\n"
    found = [tree(files["GAME%03d.XIS" % i][1]) for i in range(1, 6)]
    assert found[0] == {"default.xbe": xbe("")}
    assert found[1] == {"default.xbe": xbe("From a ZIP"), "sub/c.bin": b"c" * 10, "second.xbe": xbe("a part too")}
    assert found[2] == {"Default.XBE": xbe("My Brew|1"), "data/a.bin": b"a" * 5000, "tool.xbe": xbe("a part of it")}
    assert found[3] == {"default.xbe": xbe("Zeta"), "d": b"d"}
    assert found[4] == {"default.xbe": xbe("Zeta"), "media/b.bin": b"b" * 3000, "empty": b""}
    assert len(files["GAME005.XIS"][1]) < 200000            # without what lies in front of it on the disc
    assert sorted(os.listdir(tmp_path / "out")) == ["Xbox.cdi", "Xbox_GDI"]


@pytest.mark.parametrize("packed", [False, True])
def test_arcade(tmp_path, packed):
    """the games of Xbox Live Arcade get the files that the start program has inside"""
    start = xbe("Xbox Live Arcade", [(".text", b"code"), ("arialuni", b"font" * 99), ("wave", b"waves"), ("sound", b"s"), ("dsp", b"dd"), ("uix", b"u" * 7), ("english", b"no")])
    data = iso({"Default.xbe": start, "one.xbe": xbe("One"), "two.xbe": xbe("Two", rest=b"arialuni.ttf"), "damaged.xbe": b"x"})
    source = tmp_path / ("disc.zip" if packed else "disc.iso")
    if packed:
        with zipfile.ZipFile(source, "w") as z:
            z.writestr("disc.iso", data)
    else:
        source.write_bytes(data)
    made, = xbox.build(str(source), str(tmp_path / "o"), ["gdi"], line=lambda s: None)
    files = disc(made)
    assert files["GAMES.LST"][1] == b"GAME001.XIS|One\nGAME002.XIS|Two\n"
    media = {"media/arialuni.ttf": b"font" * 99, "media/wave.xwb": b"waves", "media/sound.xsb": b"s", "media/dsstdfx.bin": b"dd", "media/default.uix": b"u" * 7}
    assert tree(files["GAME001.XIS"][1]) == {"default.xbe": xbe("One"), **media}
    assert tree(files["GAME002.XIS"][1]) == {"default.xbe": xbe("Two", rest=b"arialuni.ttf"), **media}


def test_free_font(tmp_path):
    """a program that asks for Microsoft's letters and does not have them gets free ones"""
    (tmp_path / "a.xbe").write_bytes(xbe("A", rest=bytes((1 << 20) - 0x1000 - 5) + b"arialuni.ttf"))      # across two blocks
    made, = xbox.build(str(tmp_path / "a.xbe"), str(tmp_path / "o"), ["gdi"], line=lambda s: None)
    assert os.path.basename(os.path.dirname(made)) == "Xbox_A_GDI"
    with open(os.path.join(xbox.FOLDER, "DejaVuSans.ttf"), "rb") as f:
        assert tree(disc(made)["GAME001.XIS"][1])["media/arialuni.ttf"] == f.read()
    assert b"Bitstream" in disc(made)["FONT.TXT"][1]


def test_chosen_titles(folder, tmp_path):
    made, = xbox.build(str(folder), str(tmp_path / "a"), ["gdi"], ["Xbox/My Brew-1"], line=lambda s: None)
    assert os.path.basename(os.path.dirname(made)) == "Xbox_MyBrew1_GDI"
    one = str(folder / "homebrew" / "Default.XBE")          # the program itself: what is beside it belongs to it
    assert games.detect(one) == (xbox, one)
    other, = xbox.build(one, str(tmp_path / "b"), ["gdi"], line=lambda s: None)
    assert disc(made)["GAME001.XIS"][1] == disc(other)["GAME001.XIS"][1]
    with pytest.raises(build.DataError, match="None of the chosen"):
        xbox.build(str(folder), str(tmp_path / "c"), maps=["Xbox/nothing"])


def test_same_title_twice(tmp_path):
    for n in "ab":
        (tmp_path / (n + ".xbe")).write_bytes(xbe("Same"))
    assert xbox.list_maps(str(tmp_path)) == ["Xbox/Same", "Xbox/Same (2)"]


def test_command_line(folder, tmp_path):
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--xbox", str(tmp_path / "o"), "--maps", "Zeta,alone game", "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert disc(r.stdout.strip())["GAMES.LST"][1] == b"GAME001.XIS|alone game\nGAME002.XIS|Zeta\n"


def test_wrong_files(tmp_path):
    (tmp_path / "a.iso").write_bytes(bytes(90000))
    (tmp_path / "b.zip").write_bytes(b"no archive")
    (tmp_path / "c.xbe").write_bytes(b"XBEH")
    assert xbox.find(str(tmp_path)) is None
    for source in ("", str(tmp_path)):
        with pytest.raises(build.DataError, match="No program of the Xbox"):
            xbox.build(source, str(tmp_path / "out"))
    (tmp_path / "d.xbe").write_bytes(xbe("D"))
    with pytest.raises(build.Cancelled):
        xbox.build(str(tmp_path), str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []


def test_limits(tmp_path, monkeypatch):
    for n in range(4):
        (tmp_path / f"{n}.xbe").write_bytes(xbe(f"T{n}", rest=bytes(800000)))
    said = []
    monkeypatch.setattr(xbox, "MOST", 3)
    monkeypatch.setattr(image, "CD_END", image.CD_START + 1000)
    made = xbox.build(str(tmp_path), str(tmp_path / "out"), line=said.append)
    assert len(made) == 1 and any("room for 3" in s for s in said) and any("too large" in s for s in said)
    monkeypatch.setattr(xbox, "LARGEST", 2000000)
    with pytest.raises(build.DataError, match="Together"):
        xbox.build(str(tmp_path), str(tmp_path / "out"))
    monkeypatch.setattr(xbox, "LARGEST", 500000)
    with pytest.raises(build.DataError, match="T0 is too large"):
        xbox.build(str(tmp_path), str(tmp_path / "out"))
