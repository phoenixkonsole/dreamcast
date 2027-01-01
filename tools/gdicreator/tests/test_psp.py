"""Programs for PSPonDC, made here: the creator finds them in folders, archives and images and puts them on Dreamcast discs."""
import os
import struct
import subprocess
import sys
import zipfile
import zlib

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, psp  # noqa: E402

ELF = b"\x7fELF" + bytes(range(256)) * 9


def sfo(title):
    text = title.encode() + b"\0"
    return struct.pack("<4sIIII", b"\0PSF", 0x101, 36, 44, 1) + struct.pack("<HHIII", 0, 0x204, len(text), 128, 0) + b"TITLE\0\0\0" + text


def pbp(title, program=ELF):
    info = sfo(title)
    at = 40 + len(info)
    return struct.pack("<4sI8I", b"\0PBP", 0x10000, 40, at, at, at, at, at, at, at + len(program)) + info + program


def disc(path):
    return read_iso(open(os.path.join(os.path.dirname(path), "track03.iso"), "rb").read(), image.GD_START)


def iso_of(files, path):
    """an image of a disc of the PSP, and the same as CSO"""
    data = b"".join(image_bytes(files))
    path.write_bytes(data)
    index, parts, at, n = [], [], 24, (len(data) + 2047) // 2048
    at += (n + 1) * 4
    for i in range(n):
        block = data[i * 2048:i * 2048 + 2048].ljust(2048, b"\0")
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        packed = c.compress(block) + c.flush()
        plain = i % 7 == 3
        index.append(at | (1 << 31 if plain else 0))
        parts.append(block if plain else packed)
        at += len(parts[-1])
    index.append(at)
    path.with_suffix(".cso").write_bytes(b"CISO" + struct.pack("<IQIBBH", 24, n * 2048, 2048, 1, 0, 0) + struct.pack("<%dI" % len(index), *index) + b"".join(parts))


def image_bytes(files):
    import io
    out = io.BytesIO()
    image.Iso(files, 0, "PSP").write(out)
    return [out.getvalue()]


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "PSP" / "GAME"
    (f / "Ball" / "data").mkdir(parents=True)
    (f / "Ball" / "EBOOT.PBP").write_bytes(pbp("The Ball|2™"))
    (f / "Ball" / "data" / "Level one.dat").write_bytes(b"level")
    (f / "Ball" / "data" / "more.zip").write_bytes(b"its own")
    (f / "Ball%").mkdir()
    (f / "Ball%" / "EBOOT.PBP").write_bytes(pbp("The Ball|2™", b""))
    (f / "Bought").mkdir()
    (f / "Bought" / "EBOOT.PBP").write_bytes(pbp("Bought", b"~PSP" + bytes(500)))
    with zipfile.ZipFile(f / "packed.zip", "w") as z:
        z.writestr("Snake_1/eboot.pbp", pbp("蛇"))
        z.writestr("Snake_1/snd/a.wav", b"RIFF")
        z.writestr("read me.txt", "hello")
    return f


def test_memory_stick(folder, tmp_path):
    assert games.detect(str(folder)) == (psp, str(folder))
    assert psp.list_maps(str(folder)) == ["PSP/Snake 1", "PSP/The Ball-2"]
    seen, said = [], []
    made = psp.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=said.append)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "PSPonDC.cdi"] and seen == sorted(seen) and seen[-1] == 1
    assert any("Bought" in s and "encrypted" in s for s in said)
    files = disc(made[0])
    assert files["GAMES.LST"][1] == b"G001|eboot.pbp|Snake 1\nG002|EBOOT.PBP|The Ball/2\n"
    assert b"GNU GENERAL PUBLIC LICENSE" in files["LICENCE.TXT"][1]
    assert sorted(v[1] for n, v in files.items() if n.startswith("G002/")) == sorted([pbp("The Ball|2™"), b"level", b"its own"])
    raw = open(os.path.join(os.path.dirname(made[0]), "track03.iso"), "rb").read()
    assert b"Level one.dat" in raw and pbp("Bought", b"~PSP" + bytes(500)) not in raw
    assert sorted(os.listdir(tmp_path / "out")) == ["PSPonDC.cdi", "PSPonDC_GDI"]


def test_images(tmp_path):
    files = {"PSP_GAME/PARAM.SFO": sfo("Demo"), "PSP_GAME/SYSDIR/BOOT.BIN": ELF, "PSP_GAME/SYSDIR/EBOOT.BIN": b"~PSP" + bytes(3000),
             "PSP_GAME/SYSDIR/UPDATE/DATA.BIN": b"firmware" * 99, "PSP_GAME/USRDIR/MAP.DAT": bytes(range(250)) * 100, "UMD_DATA.BIN": b"id"}
    iso_of(files, tmp_path / "demo.iso")
    for name in ("demo.iso", "demo.cso"):
        source = str(tmp_path / name)
        assert games.detect(source) == (psp, source)
        made, = psp.build(source, str(tmp_path / name[-3:]), ["gdi"], line=lambda s: None)
        assert os.path.basename(os.path.dirname(made)) == "PSPonDCDemo_GDI"
        there = disc(made)
        assert there["GAMES.LST"][1] == b"G001|PSP_GAME/SYSDIR/BOOT.BIN|Demo\n"
        assert there["G001/PSP_GAME/USRDIR/MAP.DAT"][1] == files["PSP_GAME/USRDIR/MAP.DAT"] and there["G001/PSP_GAME/SYSDIR/BOOT.BIN"][1] == ELF
        assert not any("UPDATE" in n for n in there)


def test_encrypted_only(folder, tmp_path):
    only = str(folder / "Bought" / "EBOOT.PBP")
    assert games.detect(only) == (psp, only) and psp.list_maps(only) == []
    with pytest.raises(build.DataError, match="encrypted"):
        psp.build(only, str(tmp_path / "out"), line=lambda s: None)
    assert not (tmp_path / "out").exists()


def test_command_line(folder, tmp_path):
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--psp", str(tmp_path / "o"), "--maps", "The Ball-2", "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert disc(r.stdout.strip())["GAMES.LST"][1] == b"G001|EBOOT.PBP|The Ball/2\n"


def test_wrong_files(tmp_path):
    (tmp_path / "a.iso").write_bytes(bytes(40000))
    (tmp_path / "b.cso").write_bytes(b"CISO" + bytes(40000))
    (tmp_path / "c.zip").write_bytes(b"no archive")
    (tmp_path / "EBOOT.PBP").write_bytes(b"\0PBP")
    assert psp.find(str(tmp_path)) is None
    for source in ("", str(tmp_path)):
        with pytest.raises(build.DataError, match="No program for the PSP"):
            psp.build(source, str(tmp_path / "out"))
    (tmp_path / "download.pbp").write_bytes(pbp("One"))
    assert psp.list_maps(str(tmp_path)) == ["PSP/One"]
    with pytest.raises(build.Cancelled):
        psp.build(str(tmp_path), str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []


def test_limits(tmp_path, monkeypatch):
    for n in range(4):
        (tmp_path / str(n)).mkdir()
        (tmp_path / str(n) / "EBOOT.PBP").write_bytes(pbp(f"Number {n}", ELF + bytes(400 * 2048)))
    said = []
    monkeypatch.setattr(psp, "MOST", 3)
    monkeypatch.setattr(image, "CD_END", image.CD_START + 600)
    made = psp.build(str(tmp_path), str(tmp_path / "out"), line=said.append)
    assert len(made) == 1 and any("room for 3" in s for s in said) and any("too large" in s for s in said)
    assert len([n for n in disc(made[0]) if n.startswith("G00")]) == 3


def test_fonts(folder, tmp_path):
    """every disc has the free fonts, and they can be read: letters, widths and shadows"""
    made, = psp.build(str(folder), str(tmp_path / "out"), ["gdi"], line=lambda s: None)
    files = disc(made)
    assert b"SIL OPEN FONT LICENSE" in files["FONT/OFL.TXT"][1]
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "psp", "font"))
    import pgf
    for n in range(16):
        data = files["FONT/LTN%d.PGF" % n][1]
        assert b"Liberation" not in data                # a reserved name
        r = pgf.Reader(data)
        assert len(r.chars) % 2 == 0                    # intraFont reads this table without padding
        wide = {c: r.glyph(ord(c)) for c in " iWÄßжΩ€"}
        assert all(wide.values()) and wide["i"][3] < wide["W"][3] <= 127 * 16 and wide[" "][3] > 0
        im, left, top, *_ = wide["W"]
        assert max(im.tobytes()) == 255 and im.size[1] == top and im.size[0] < 24
        assert max(r.shadow(wide["W"])[0].tobytes()) > 60
        assert r.shadows[:3] == [0x20, 0x21, 0x22]          # letters, not numbers of glyphs
        assert r.glyph(0x3042) is None and r.glyph(0x200) is None


def test_own_fonts(folder, tmp_path):
    """those of the player take the place of ours, and only real ones with the right names"""
    own = tmp_path / "flash0" / "font"
    own.mkdir(parents=True)
    with pytest.raises(build.DataError, match="No fonts"):
        psp.build(str(folder), str(tmp_path / "out"), ["gdi"], fonts=str(own), line=lambda s: None)
    (own / "ltn0.pgf").write_bytes(b"\0\0\0\0PGF0 mine")
    (own / "JPN0.pgf").write_bytes(b"\0\0\0\0PGF0 Japanese")
    (own / "ltn1.pgf").write_bytes(b"something else")
    (own / "other.pgf").write_bytes(b"\0\0\0\0PGF0")
    said = []
    made, = psp.build(str(folder), str(tmp_path / "out"), ["gdi"], fonts=str(tmp_path / "flash0"), line=said.append)
    files = disc(made)
    assert files["FONT/LTN0.PGF"][1].endswith(b"mine") and files["FONT/JPN0.PGF"][1].endswith(b"Japanese")
    assert len(files["FONT/LTN1.PGF"][1]) > 10000 and "FONT/OTHER.PGF" not in files and "FONT/KR0.PGF" not in files
    assert any("jpn0.pgf, ltn0.pgf" in s for s in said)
