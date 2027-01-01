"""Programs for the PS2, made here: the creator finds them, takes their files and puts them on Dreamcast discs."""
import os
import struct
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, ps2  # noqa: E402


def elf(n, flags=0x20924001, machine=8, size=5000):
    return (b"\x7fELF\x01\x01".ljust(16, b"\0") + struct.pack("<HHIIIII", 2, machine, 1, 0x100000, 52, 0, flags)).ljust(size, bytes([n]))


def iso(files):
    """a small ISO 9660 image, without folders"""
    def entry(name, lba, size, folder=0):
        e = bytearray(33) + name + (b"" if len(name) & 1 else b"\0")
        e[0] = len(e)
        struct.pack_into("<I", e, 2, lba)
        struct.pack_into("<I", e, 10, size)
        e[25], e[32] = folder * 2, len(name)
        return bytes(e)
    root, body, lba = entry(b"\0", 18, 2048, 1) + entry(b"\1", 18, 2048, 1), b"", 19
    for name, data in files.items():
        root += entry(name.encode(), lba + len(body) // 2048, len(data))
        body += data.ljust(-(-len(data) // 2048) * 2048, b"\0")
    head = bytearray(2048)
    head[:6] = b"\1CD001"
    head[156:190] = entry(b"\0", 18, 2048, 1)
    return bytes(16 * 2048) + bytes(head) + bytes(2048) + root.ljust(2048, b"\0") + body


def disc(path):
    return read_iso(open(os.path.join(os.path.dirname(path), "track03.iso"), "rb").read(), image.GD_START)


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "programs"
    (f / "zebra" / "data").mkdir(parents=True)
    (f / "alpha").mkdir()
    (f / "zebra" / "main.elf").write_bytes(elf(1))
    (f / "zebra" / "data" / "song.raw").write_bytes(b"la la")
    (f / "zebra" / "main.c").write_bytes(b"source")
    (f / "zebra" / ".private").write_bytes(b"no")
    (f / "alpha" / "Old_One.ELF").write_bytes(elf(2, flags=0))
    (f / "alpha" / "linux.elf").write_bytes(elf(3, flags=0x70001007))
    (f / "alpha" / "pc.elf").write_bytes(elf(3, machine=3))
    with zipfile.ZipFile(f / "packed.zip", "w") as z:
        z.writestr("top/Bar.elf", elf(4))
        z.writestr("top/gfx/a.bin", b"pixels")
        z.writestr("top/../../evil.bin", b"out")
        z.writestr("readme.txt", "beside")
    (f / "Game.iso").write_bytes(iso({"SYSTEM.CNF;1": b"BOOT2 = cdrom0:\\SLES_000.01;1\r\nVER = 1.0\r\n", "SLES_000.01;1": elf(5)}))
    (f / "other.iso").write_bytes(iso({"README.TXT;1": b"a disc of another kind"}))
    return f


def test_folder(folder, tmp_path):
    assert games.detect(str(folder)) == (ps2, str(folder))
    assert ps2.list_maps(str(folder)) == ["PS2/Bar", "PS2/Game", "PS2/Old One", "PS2/zebra"]
    seen = []
    made = ps2.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "PS2Homebrew.cdi"] and seen == sorted(seen) and seen[-1] == 1
    files = disc(made[0])
    assert files["PS2.LST"][1] == b"P001|Bar.elf|Bar\nP002|SLES_000.01|Game\nP003|Old_One.ELF|Old One\nP004|main.elf|zebra\n"
    assert {n for n in files if n.startswith("P0")} == {"P001/BAR.ELF", "P001/GFX/A.BIN", "P002/DISC.ISO", "P003/OLD_ONE.ELF", "P004/MAIN.ELF", "P004/DATA/SONG.RAW"} \
        or {n.lower() for n in files if n.startswith("P0")} == {"p001/bar.elf", "p001/gfx/a.bin", "p002/disc.iso", "p003/old_one.elf", "p004/main.elf", "p004/data/song.raw"}
    assert b"GNU GENERAL PUBLIC LICENSE" in files["LICENCE.TXT"][1]
    assert sorted(os.listdir(tmp_path / "out")) == ["PS2Homebrew.cdi", "PS2Homebrew_GDI"]


def test_one_file_takes_nothing_from_beside_it(folder, tmp_path):
    one, said = str(folder / "zebra" / "main.elf"), []
    assert games.detect(one) == (ps2, one)
    made, = ps2.build(one, str(tmp_path / "b"), ["gdi"], line=said.append)
    assert [n.lower() for n in disc(made) if n.startswith("P0")] == ["p001/main.elf"]
    assert any("choose its folder" in s for s in said)
    for name in ("packed.zip", "Game.iso"):
        assert games.detect(str(folder / name))[0] is ps2
        assert len(ps2.build(str(folder / name), str(tmp_path / name), line=said.append)) == 2
    assert games.detect(str(folder / "other.iso"))[0] is not ps2


def test_command_line(folder, tmp_path):
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--ps2", str(tmp_path / "o"), "--maps", "Bar,zebra", "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert disc(r.stdout.strip().splitlines()[-1])["PS2.LST"][1] == b"P001|Bar.elf|Bar\nP002|main.elf|zebra\n"


def test_wrong_files(folder, tmp_path):
    bad = tmp_path / "bad"
    bad.mkdir()
    (bad / "a.elf").write_bytes(b"\x7fELF")
    (bad / "b.zip").write_bytes(b"no archive")
    (bad / "c.iso").write_bytes(bytes(40000))
    (bad / "d.iso").write_bytes(iso({"SYSTEM.CNF;1": b"BOOT2 = cdrom0:\\NOTHING.ELF;1"}))
    assert ps2.find(str(bad)) is None
    for source in ("", str(bad)):
        with pytest.raises(build.DataError, match="No program for the PS2"):
            ps2.build(source, str(tmp_path / "out"))
    with pytest.raises(build.DataError, match="None of the chosen"):
        ps2.build(str(folder), str(tmp_path / "out"), maps=["PS2/nothing"])
    with pytest.raises(build.Cancelled):
        ps2.build(str(folder), str(tmp_path / "out"), cancelled=lambda: True)
    assert not os.path.exists(tmp_path / "out") or os.listdir(tmp_path / "out") == []


def test_limits(tmp_path, monkeypatch):
    for n in range(4):
        (tmp_path / f"{n}.elf").write_bytes(elf(n, size=400 * 2048))
    said = []
    monkeypatch.setattr(ps2, "MOST", 3)
    monkeypatch.setattr(image, "CD_END", image.CD_START + 700)
    made = ps2.build(str(tmp_path), str(tmp_path / "out"), line=said.append)
    assert len(made) == 1 and any("room for 3" in s for s in said) and any("too large" in s for s in said)
    with pytest.raises(build.DataError, match="too large"):
        ps2.build(str(tmp_path), str(tmp_path / "out"), ["cdi"], line=said.append)
