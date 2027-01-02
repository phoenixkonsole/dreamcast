"""Discs and programs for the PlayStation emulator, made here: the creator reads them and puts them on Dreamcast discs."""
import os
import struct
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, playstation, saturn  # noqa: E402


def read_small(data):
    """the files of an image without long names"""
    lba, size = struct.unpack_from("<I", data, 16 * 2048 + 158)[0], struct.unpack_from("<I", data, 16 * 2048 + 166)[0]
    p, out = lba * 2048, {}
    while data[p] and p < lba * 2048 + size:
        r = data[p:p + data[p]]
        p += data[p]
        at, n = struct.unpack_from("<I", r, 2)[0], struct.unpack_from("<I", r, 10)[0]
        out[r[33:33 + r[32]].split(b";")[0].decode()] = data[at * 2048:at * 2048 + n]
    return out


def program(n, size=6000, area=b"North America area"):
    head = b"PS-X EXE" + bytes(8) + struct.pack("<IIII", 0x80010000, 0, 0x80010000, size) + bytes(16) + struct.pack("<I", 0x801FFF00) + bytes(24)
    return (head + b"Sony Computer Entertainment Inc. for " + area).ljust(2048, b"\0") + bytes((i * n) & 255 for i in range(size))


def raw(data, first=0, form2=()):
    """sectors of 2048 bytes as sectors of 2352, mode 2; those in form2 have 2324 bytes"""
    out = []
    for i in range(0, len(data), 2048):
        n = i // 2048
        form = 0x20 if n in form2 else 0
        out.append((saturn.SYNC + bytes([0, 0, 0, 2]) + bytes([0, 0, 8 | form, 0]) * 2 + data[i:i + 2048]).ljust(2352, b"\0"))
    return b"".join(out)


def cd(name=b"SLES_012.34", pal=True):
    """a disc whose program has this name"""
    data = bytearray(playstation.wrap(program(3)))
    if pal:
        data[4 * 2048 + 60:4 * 2048 + 67] = b"Euro pe"
    config = b"BOOT = cdrom:\\" + name + b";1\r\n"
    data[21 * 2048:21 * 2048 + 64] = config.ljust(64)
    return bytes(data)


def disc(path):
    return read_iso(open(os.path.join(os.path.dirname(path), "track03.iso"), "rb").read(), image.GD_START)


def entries(files):
    toc = files["PS1.TOC"][1]
    assert toc[:4] == b"PSD1"
    out = []
    for n in range(struct.unpack("<H", toc[4:6])[0]):
        b = toc[2048 * (n + 1):][:2048]
        title, serial, at, sectors, end, size, tracks, pal, group = struct.unpack("<40s12sIIIHBBI", b[:72])
        out.append((title.rstrip(b"\0").decode("latin-1"), serial.rstrip(b"\0").decode(), at, sectors, end, size, pal, group,
                    [struct.unpack("<BBBBIII", b[72 + 16 * i:88 + 16 * i]) for i in range(tracks)]))
    return out


def test_program_becomes_a_disc():
    exe = program(5, 5000)
    files = read_small(playstation.wrap(exe))
    assert files["MAIN.EXE"][2048:7048] == exe[2048:] and len(files["MAIN.EXE"]) == 2048 * 4
    assert struct.unpack("<I", files["MAIN.EXE"][28:32])[0] == 6144          # the emulator loads whole sectors only
    assert files["SYSTEM.CNF"].startswith(b"BOOT = cdrom:\\MAIN.EXE;1\r\n") and b"STACK = 801FFF00" in files["SYSTEM.CNF"]


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "ps"
    (f / "more").mkdir(parents=True)
    for n in (1, 2):
        (f / f"Quest (Disc {n}).bin").write_bytes(raw(cd(b"SLES_0123.%d" % n if n == 9 else b"SLES_012.3%d" % n)))
        (f / f"Quest (Disc {n}).cue").write_text(f'FILE "Quest (Disc {n}).bin" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n')
    (f / "more" / "Ball_Game.exe").write_bytes(program(7))
    (f / "more" / "setup.exe").write_bytes(b"MZ" + bytes(5000))
    with zipfile.ZipFile(f / "packed.zip", "w") as z:
        z.writestr("dir/Alpha.exe", program(9, 4096, b"Europe area"))
        z.writestr("read me.txt", "no game")
    return f


def test_folder(folder, tmp_path):
    assert games.detect(str(folder)) == (playstation, str(folder))
    assert playstation.list_maps(str(folder)) == ["PlayStation/Alpha", "PlayStation/Ball Game", "PlayStation/Quest (Disc 1)", "PlayStation/Quest (Disc 2)"]
    seen = []
    made = playstation.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "PlayStation.cdi"] and seen == sorted(seen) and seen[-1] == 1
    files = disc(made[0])
    a, b, q1, q2 = entries(files)
    data = files["PS1.DAT"][1]
    assert (a[0], a[6], a[7]) == ("Alpha", 1, 0) and (b[0], b[6], b[7]) == ("Ball Game", 0, 0)
    assert q1[7] == q2[7] != 0 and (q1[1], q2[1]) == ("SLES-01231", "SLES-01232") and q1[6] == 1
    assert data[a[2] * 2048:][:a[3] * 2048] == playstation.wrap(program(9, 4096, b"Europe area"))
    assert q2[5] == 2048 and data[q2[2] * 2048:][:q2[3] * 2048] == cd(b"SLES_012.32")
    assert b"OpenBIOS" in files["LICENCE.TXT"][1] and b"GNU LESSER GENERAL PUBLIC LICENSE" in files["LICENCE.TXT"][1]
    assert sorted(os.listdir(tmp_path / "out")) == ["PlayStation.cdi", "PlayStation_GDI"]


def test_chosen_ones_and_one(folder, tmp_path):
    made, = playstation.build(str(folder), str(tmp_path / "a"), ["gdi"], ["Quest (Disc 1)", "Quest (Disc 2)"], line=lambda s: None)
    assert os.path.basename(os.path.dirname(made)) == "PlayStationQuest_GDI" and len(entries(disc(made))) == 2
    one = str(folder / "more" / "Ball_Game.exe")
    assert games.detect(one) == (playstation, one)
    assert len(playstation.build(one, str(tmp_path / "b"), line=lambda s: None)) == 2
    with pytest.raises(build.DataError, match="None of the chosen"):
        playstation.build(str(folder), str(tmp_path / "c"), maps=["nothing"])
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--playstation", str(tmp_path / "o"), "--maps", "Alpha", "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert [e[0] for e in entries(disc(r.stdout.strip()))] == ["Alpha"]


def test_films_and_music(tmp_path):
    data = cd(b"SLUS_000.01", False)
    song = bytes(range(256)) * 147 * 5
    (tmp_path / "g.bin").write_bytes(raw(data, form2=(5,)) + song[:2352 * 7] + song[:2352 * 9])
    end = len(data) // 2048

    def at(n):
        return "%02d:%02d:%02d" % (n // 4500, n // 75 % 60, n % 75)
    (tmp_path / "g.cue").write_text(f'FILE "g.bin" BINARY\n TRACK 01 MODE2/2352\n  INDEX 01 00:00:00\n TRACK 02 AUDIO\n  PREGAP 00:02:00\n  INDEX 01 {at(end)}\n'
                                    f' TRACK 03 AUDIO\n  INDEX 00 {at(end + 7)}\n  INDEX 01 {at(end + 9)}\n')
    gdi, cdi = playstation.build(str(tmp_path / "g.bin"), str(tmp_path / "out"), line=lambda s: None)      # the sheet is found
    last = open(gdi).read().split("\n")[-2].split()       # behind the music the files come in one more track
    third, files_track = (open(os.path.join(os.path.dirname(gdi), n), "rb").read() for n in ("track03.iso", last[4]))
    gap = (int(last[1]) - image.GD_START) * 2048

    class Both:
        def __getitem__(self, s):
            return third[s] if s.start < len(third) else files_track[s.start - gap:s.stop - gap]
    files = read_iso(Both(), image.GD_START)
    e, = entries(files)
    assert e[1] == "SLUS-00001" and e[5] == 2336 and e[6] == 0 and e[4] == end + 150 + 16
    assert [(t[0], t[1], t[2], t[4], t[5]) for t in e[8]] == [(1, 2, 0, 0, end), (2, 0, 4, end + 150, 7), (3, 0, 5, end + 159, 7)]
    assert files["PS1.DAT"][1][:end * 2336] == b"".join(raw(data, form2=(5,))[i + 16:i + 2352] for i in range(0, end * 2352, 2352))
    assert open(os.path.join(os.path.dirname(gdi), "track04.raw"), "rb").read()[:2352 * 7] == song[:2352 * 7]
    assert os.path.getsize(cdi) > 0


def test_without_a_game_and_wrong_files(tmp_path):
    made = playstation.build("", str(tmp_path / "out"), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "PlayStationEmulator.cdi"] and "PS1.TOC" not in disc(made[0])
    bad = tmp_path / "bad"
    bad.mkdir()
    (bad / "a.iso").write_bytes(bytes(40 * 2048))
    (bad / "b.exe").write_bytes(b"PS-X EXE" + bytes(4096))
    (bad / "c.zip").write_bytes(b"no archive")
    assert playstation.find(str(bad)) is None
    with pytest.raises(build.DataError, match="Nothing for the PlayStation"):
        playstation.build(str(bad), str(tmp_path / "x"))
    (bad / "d.exe").write_bytes(program(1))
    with pytest.raises(build.Cancelled):
        playstation.build(str(bad), str(tmp_path / "x"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "x") == []


def test_limits(tmp_path, monkeypatch):
    for n in range(4):
        (tmp_path / f"{n}.exe").write_bytes(program(n, 400 * 2048))
    said = []
    monkeypatch.setattr(playstation, "MOST", 3)
    monkeypatch.setattr(image, "CD_END", image.CD_START + 600)
    made = playstation.build(str(tmp_path), str(tmp_path / "out"), line=said.append)
    assert len(made) == 1 and any("room for 3" in s for s in said) and any("too much for a CD-R" in s for s in said)
    assert len(entries(disc(made[0]))) == 3
