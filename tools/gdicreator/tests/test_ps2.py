"""Programs for the PS2, made here: the creator finds them, takes their files and puts them on Dreamcast discs."""
import os
import struct
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, ps2, ps2films  # noqa: E402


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


def test_names_in_joliet(tmp_path):
    """the first list of the disc has mangled names, the second the real ones"""
    data = bytearray(iso({"SYSTEM.CNF;1": b"BOOT2 = cdrom0:\\SLES_000.01;1\r\n", "SLES_000.01;1": elf(5)}))
    place = {n: struct.unpack_from("<I", data, data.index(n) - 31)[0] for n in (b"SYSTEM.CNF;1", b"SLES_000.01;1")}
    data = data.replace(b"SLES_000.01;1", b"SLES_000_01;1", 1)
    root, last = bytearray(), len(data) // 2048
    for name, lba in place.items():
        e = bytearray(33) + name.decode().encode("utf-16-be") + b"\0"
        struct.pack_into("<I", e, 2, lba)
        struct.pack_into("<I", e, 10, 2048)
        e[0], e[32] = len(e), len(name) * 2
        root += e
    second = bytearray(2048)
    second[:6] = b"\2CD001"
    struct.pack_into("<I", second, 158, last)
    struct.pack_into("<I", second, 166, 2048)
    data[17 * 2048:18 * 2048] = second
    (tmp_path / "x.iso").write_bytes(bytes(data) + bytes(root).ljust(2048, b"\0"))
    assert ps2.boot_file(str(tmp_path / "x.iso")) == "SLES_000.01"


def packet(kind, body):
    return b"\0\0\1" + bytes([kind]) + struct.pack(">H", len(body)) + body


def pss(pictures, sound=300):
    """a film as Sony's tools make it, with nonsense for pictures"""
    o = b"\0\0\1\xba\x44" + bytes(8) + b"\xf8" + packet(0xBB, bytes(9))
    for g in range(pictures):
        o += packet(0xE0, b"\x80\0\0" + (b"\0\0\1\xb3" + bytes([g & 127] * 8) + b"\0\0\1\xb8\0\0\1\0" + b"picture" * 500))
        head = b"SShd" + struct.pack("<I", 24) + bytes(24) + b"SSbd" + struct.pack("<I", pictures * sound) if not g else b""
        o += packet(0xBD, b"\x80\0\0" + b"\xff\xa0\0\0" + head + b"s" * sound)
    return o + b"\0\0\1\xb9"


def ea(pictures):
    def piece(name, body):
        body = body.ljust(-(-(len(body) + 8) // 128) * 128 - 8, b"\0")
        return name + struct.pack("<I", len(body) + 8) + body
    o = piece(b"SCHl", b"PT\0\0\x06\x01e\x85\x03" + (pictures * 1000).to_bytes(3, "big") + b"\xff") \
        + piece(b"MPCh", b"\0\0\1\xb3\0\0\1\0" + b"p" * 3000) + piece(b"SCCl", struct.pack("<I", pictures))
    for g in range(1, pictures):
        o += piece(b"SCDl", struct.pack("<I", 1000)) + piece(b"MPCh", b"\0\0\1\0" + b"p" * 3000)
    return o + piece(b"SCEl", b"")


def unfold(short, table):
    """the image as the emulator sees it, and the films behind it"""
    n, total, films = struct.unpack_from("<III", table, 4)
    assert table[:4] == b"P2M1" and len(table) == 16 + (n + films) * 12
    o, end, rows = bytearray(total * 2048), 0, list(struct.iter_unpack("<III", table[16:]))
    for first, count, at in rows[:n]:
        assert first >= end and count
        o[first * 2048:(first + count) * 2048] = short[at * 2048:(at + count) * 2048]
        end = first + count
    assert end <= total
    return bytes(o), {first: short[at * 2048:at * 2048 + size] for first, size, at in rows[n:]}


WHOLE = {"SYSTEM.CNF;1": b"BOOT2 = cdrom0:\\SLES_000.01;1\r\n", "A.PSS;1": pss(200), "SLES_000.01;1": elf(5), "B.MPC;1": ea(100), "EMPTY.DAT;1": bytes(99999),
         "SHORT.PSS;1": pss(3), "OTHER.BIK;1": b"BIKi" + b"other" * 99999}


@pytest.mark.parametrize("keep", [False, True])
def test_films(tmp_path, keep):
    (tmp_path / "g.iso").write_bytes(iso(WHOLE))
    films, before, after = ps2films.shrink(str(tmp_path / "g.iso"), str(tmp_path / "s"), str(tmp_path / "m"), keep=keep)
    short = (tmp_path / "s").read_bytes()
    lost = 50000 + (0 if keep else len(WHOLE["A.PSS;1"]) + len(WHOLE["B.MPC;1"]) - 150000)
    assert films == 2 and before == len(iso(WHOLE)) and after == len(short) < before - lost + 150000 * keep
    seen, behind = unfold(short, (tmp_path / "m").read_bytes())
    old, new = ({n: struct.unpack_from("<I", d, d.index(n.encode()) - 31)[0] for n in WHOLE} for d in (iso(WHOLE), seen))
    assert old == new                           # nothing has moved
    assert behind == ({old[n]: WHOLE[n] for n in ("A.PSS;1", "B.MPC;1")} if keep else {})
    sizes = {lba: size for _, lba, size in ps2films._files(seen)}
    for name, data in WHOLE.items():
        got = seen[old[name] * 2048:old[name] * 2048 + sizes[old[name]]]
        if name == "A.PSS;1":
            assert got.endswith(b"\0\0\1\xb9") and got.count(b"\0\0\1\0") == ps2films.STAY and got.count(b"\0\0\1\xb7") == 1
            assert got[5000:20000] == data[5000:20000]
        elif name == "B.MPC;1":
            assert got[:8] == b"SCHl\x80\0\0\0" and got.count(b"\0\0\1\0") == ps2films.STAY and got[-128:-124] == b"SCEl"
        else:
            assert got == data
    for bad in (b"", b"\0\0\1\xba\x44", pss(1), pss(99)[:3000], b"SCHl\0\0\0\0" + bytes(99), b"SCHl\xff\xff\xff\xff" + bytes(99)):
        assert ps2films.cut_pss(bad) is None and ps2films.cut_ea(bad) is None


@pytest.mark.parametrize("whole, table, lines", [(1, 0, 8), (0, 1, 0)])
def test_black(whole, table, lines):
    """pictures of 32 x 32 points, of every kind"""
    def picture(kind, size, structure=3):
        flags = structure << 16 | whole << 14 | table << 11
        return b"\0\0\1\0" + bytes([0, kind << 3 | 7, 255, 248]) + b"\0\0\1\xb5\x8f\xff" + flags.to_bytes(3, "big") + b"\0\0\1\1" + b"xx" * size + b"\0\0\1\2" + b"yy" * size
    begin = b"\0\0\1\xb3\x02\x00\x20\x13\xff\xff\xe0\x18" + b"\0\0\1\xb5\x14" + bytes([0x42 | lines, 0, 1, 0, 0])
    film = begin + picture(1, 90) + picture(2, 90) + picture(3, 2) + picture(2, 90) + b"\0\0\1\xb7"
    out = bytearray(b"--" + film[:50] + b"--" + film[50:] + b"--")
    ps2films._blacken(out, [(2, 52), (54, len(out) - 2)])
    got = bytes(out[2:52] + out[54:-2])
    assert len(got) == len(film) and out[52:54] == out[:2] == out[-2:] == b"--" and b"xx" not in got and b"yy" not in got
    assert got.startswith(begin) and got.count(b"\0\0\1\0") == 4 and got.count(b"\0\0\1\1") == got.count(b"\0\0\1\2") == 4 and b"\0\0\1\xb7" in got
    i = got.index(b"\0\0\1\1") + 4
    want = "000100" + ("11" if whole else "110") + "11111" + "0" + "0001111" + ("0110" if table else "10")
    assert format(int.from_bytes(got[i:i + 4], "big"), "032b").startswith(want)
    for other in (begin + picture(1, 90, 1) + b"\0\0\1\xb7", begin + picture(1, 1) + b"\0\0\1\xb7", picture(1, 90)):      # fields, no room, no size
        out = bytearray(other)
        ps2films._blacken(out, [(0, len(out))])
        assert out == other


def test_film_modes(tmp_path, monkeypatch):
    film, rest = pss(200), {"SYSTEM.CNF;1": WHOLE["SYSTEM.CNF;1"], "SLES_000.01;1": elf(5)}
    (tmp_path / "Game.iso").write_bytes(iso({**rest, "A.PSS;1": film}))
    (tmp_path / "Plain.iso").write_bytes(iso(rest))
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")

    def made(name, *more):
        r = subprocess.run([sys.executable, tool, str(tmp_path / name), "--ps2", str(tmp_path / "-".join(("out", name, *more))), *more, "--gdi", "--lang", "en"], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        files = disc(r.stdout.strip().splitlines()[-1])
        return files["P001/DISC.ISO"][1], files.get("P001/DISC.MAP", (0, b""))[1], r.stderr
    image_, table, said = made("Game.iso")
    assert "1 films for the player" in said and list(unfold(image_, table)[1].values()) == [film]
    image_, table, said = made("Game.iso", "--films", "short")
    assert "Game: 1 films cut, 1 MB instead of 1 MB" in said and not unfold(image_, table)[1] and len(image_) < len(film) // 4
    image_, table, said = made("Game.iso", "--films", "original")
    assert image_ == (tmp_path / "Game.iso").read_bytes() and not table
    monkeypatch.setattr(ps2, "ROOM", len(film))
    said = []
    made_, = ps2.build(str(tmp_path / "Game.iso"), str(tmp_path / "small"), ["gdi"], line=said.append)
    assert any("no room for the films" in s for s in said) and len(disc(made_)["P001/DISC.ISO"][1]) < len(film) // 4
    image_, table, said = made("Plain.iso")     # nothing for the player in it
    assert image_ == (tmp_path / "Plain.iso").read_bytes() and not table
