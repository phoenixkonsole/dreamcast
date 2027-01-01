"""Programs for the GameCube, made here: the creator finds them, takes their files and puts them on Dreamcast discs."""
import os
import shutil
import struct
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, fat, games, gamecube, image  # noqa: E402


def dol(n, size=4096, start=0x80003100, to=0x80003100):
    w = [0] * 64
    w[0], w[18], w[36], w[56] = 256, to, size, start
    return struct.pack(">64I", *w) + bytes([n]) * size


def elf(n, size=4000, machine=20, order=b"\2"):
    parts = struct.pack(">8I", 1, 116, 0x80003100, 0x80003100, size, size, 5, 32) + struct.pack(">8I", 1, 116 + size, 0x80010000, 0x80010000, 8, 99, 6, 32)
    head = b"\x7fELF\x01" + order + b"\1".ljust(10, b"\0") + struct.pack(">HHIIIIIHHHHHH", 2, machine, 1, 0x80003104, 52, 0, 0, 52, 32, 2, 0, 0, 0)
    return head + parts + bytes([n]) * size + b"datadata"


def disc_image(n, files, gap=0):
    """an image with a program and files, all in the root folder. gap: bytes between the files"""
    program = dol(n)
    start, names, entries = 0x2440, b"", struct.pack(">III", 1 << 24, 0, len(files) + 1)
    table = start + len(program) + 2047 & ~2047
    at, body = table + 2048 + gap, {}
    for name, data in files.items():
        entries += struct.pack(">III", len(names), at, len(data))
        names += name.encode() + b"\0"
        body[at] = data
        at = (at + len(data) + gap + 2047) & ~2047
    o = bytearray(at)
    o[:6], o[0x1C:0x20] = b"GTSE01", b"\xc2\x33\x9f\x3d"
    o[0x420:0x42C] = struct.pack(">III", start, table, len(entries + names))
    o[start:start + len(program)] = program
    o[table:table + len(entries + names)] = entries + names
    for k, data in body.items():
        o[k:k + len(data)] = data
    return bytes(o)


def read_image(data):
    """name -> content"""
    start, table, n = struct.unpack_from(">III", data, 0x420)
    count = struct.unpack_from(">I", data, table + 8)[0]
    assert gamecube.is_dol(data[start:start + 256], len(data) - start)
    out, names = {}, table + count * 12
    for i in range(1, count):
        name, at, size = struct.unpack_from(">III", data, table + i * 12)
        out[data[names + name:data.index(0, names + name)].decode()] = data[at:at + size]
    return out


def read_card(data):
    """path -> content of a FAT16 image, read by its long names"""
    size, per, reserved, fats, root, small, _, per_fat = struct.unpack_from("<HBHBHHBH", data, 11)
    assert (size, fats, data[510:512]) == (512, 2, b"\x55\xaa") and data[reserved * 512:(reserved + per_fat) * 512] == data[(reserved + per_fat) * 512:(reserved + 2 * per_fat) * 512]
    base = (reserved + 2 * per_fat) * 512
    first = base + root * 32
    total = small or struct.unpack_from("<I", data, 32)[0]
    assert total * 512 == len(data) and 4085 <= (len(data) - first) // (per * 512) < 65525

    def chain(k):
        out = b""
        while 2 <= k < 0xFFF0:
            out += data[first + (k - 2) * per * 512:first + (k - 1) * per * 512]
            k = struct.unpack_from("<H", data, reserved * 512 + k * 2)[0]
        return out

    def folder(d, way):
        out, long = {}, b""
        for e in (d[i:i + 32] for i in range(0, len(d), 32)):
            if not e[0]:
                break
            if e[11] == 15:
                long = e[1:11] + e[14:26] + e[28:32] + long
                continue
            name = long.decode("utf-16-le").split("\0")[0] if long else (e[:8].decode().rstrip() + "." + e[8:11].decode().rstrip()).strip(".")
            long, k, n = b"", *struct.unpack_from("<HI", e, 26)
            if e[11] & 16:
                if name not in ("", ".") and e[0] != 46:
                    out.update(folder(chain(k), way + name + "/"))
            else:
                out[way + name] = chain(k)[:n]
        return out
    return folder(data[base:first], "")


def disc(path):
    return {n.upper(): v for n, v in read_iso(open(os.path.join(os.path.dirname(path), "track03.iso"), "rb").read(), image.GD_START).items()}


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "programs"
    (f / "zebra" / "data").mkdir(parents=True)
    (f / "alpha").mkdir()
    (f / "zebra" / "main.dol").write_bytes(dol(1))
    (f / "zebra" / "main.elf").write_bytes(elf(1))
    (f / "zebra" / "data" / "A long song.raw").write_bytes(b"la la" * 500)
    (f / "zebra" / "main.c").write_bytes(b"source")
    (f / "zebra" / ".private").write_bytes(b"no")
    (f / "alpha" / "Old_One.ELF").write_bytes(elf(2))
    (f / "alpha" / "pc.elf").write_bytes(elf(3, machine=3))
    (f / "alpha" / "wrong.dol").write_bytes(dol(3, start=0x80200000))
    with zipfile.ZipFile(f / "packed.zip", "w") as z:
        z.writestr("apps/Bar/boot.dol", dol(4))
        z.writestr("apps/Bar/gfx.bin", b"pixels")
        z.writestr("top/../../evil.bin", b"out")
    (f / "Space.iso").write_bytes(disc_image(5, {"a.txt": b"text"}))
    (f / "other.iso").write_bytes(bytes(40000))
    return f


def test_folder(folder, tmp_path):
    assert games.detect(str(folder)) == (gamecube, str(folder))
    titles = gamecube.list_maps(str(folder))
    assert len(titles) == 4 and {"GameCube/Space", "GameCube/Old One", "GameCube/zebra"} < set(titles)
    seen = []
    made = gamecube.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "GameCubeHomebrew.cdi"] and seen == sorted(seen) and seen[-1] == 1
    files = disc(made[0])
    lines = files["GC.LST"][1].decode().splitlines()
    where = {x.split("|")[2]: x.split("|")[:2] for x in lines}
    assert len(where) == 4 and where["Space"][1] == "DISC.ISO"
    zebra, old, game = (where[t][0] for t in ("zebra", "Old One", "Space"))
    assert files[zebra + "/MAIN.DOL"][1] == dol(1) and files[old + "/MAIN.DOL"][1] == gamecube.elf_to_dol(elf(2))
    assert read_image(files[game + "/DISC.ISO"][1]) == {"a.txt": b"text"}
    assert read_card(files[zebra + "/SD.IMG"][1]) == {"data/A long song.raw": b"la la" * 500}
    packed = next(f for t, (f, _) in where.items() if t not in ("zebra", "Old One", "Space"))
    assert read_card(files[packed + "/SD.IMG"][1]) == {"apps/Bar/gfx.bin": b"pixels"}
    assert b"GNU GENERAL PUBLIC LICENSE" in files["LICENCE.TXT"][1]
    assert sorted(os.listdir(tmp_path / "out")) == ["GameCubeHomebrew.cdi", "GameCubeHomebrew_GDI"]


def test_one_file_takes_nothing_from_beside_it(folder, tmp_path):
    one, said = str(folder / "zebra" / "main.dol"), []
    assert games.detect(one) == (gamecube, one)
    made, = gamecube.build(one, str(tmp_path / "b"), ["gdi"], line=said.append)
    assert [n for n in disc(made) if n.startswith("G0")] == ["G001/MAIN.DOL"]
    assert any("choose its folder" in s for s in said)
    for name in ("packed.zip", "Space.iso"):
        assert games.detect(str(folder / name))[0] is gamecube
        assert len(gamecube.build(str(folder / name), str(tmp_path / name), line=said.append)) == 2
    assert games.detect(str(folder / "other.iso"))[0] is not gamecube


def test_elf():
    made = gamecube.elf_to_dol(elf(7))
    w = struct.unpack(">64I", made[:256])
    assert w[56] == 0x80003104 and w[18] == 0x80003100 and w[18 + 7] == 0x80010000 and made[w[0]:w[0] + 4000] == b"\7" * 4000 and made[w[7]:w[7] + 8] == b"datadata"
    for bad in (elf(1, machine=8), elf(1, order=b"\1"), elf(1)[:60], b"", b"\x7fELF"):
        assert gamecube.elf_to_dol(bad) is None


def test_large_image_loses_its_gaps(tmp_path, monkeypatch):
    files = {"one.bin": b"1" * 3000, "two.bin": b"2" * 10, "empty": b"", "three": bytes(range(256)) * 20}
    (tmp_path / "Big.gcm").write_bytes(disc_image(6, files, gap=100000))
    monkeypatch.setattr(gamecube, "LARGE", 100000)
    made, = gamecube.build(str(tmp_path / "Big.gcm"), str(tmp_path / "out"), ["gdi"], line=lambda s: None)
    data = disc(made)["G001/DISC.ISO"][1]
    assert len(data) < 40000 and read_image(data) == files


def test_card(tmp_path):
    files = {"README.TXT": b"short", "a file with a very long name.text": b"x" * 70000, "deep/er/Still deeper/x": b"y", "deep/empty.bin": b"",
             "Same name 1.txt": b"1", "Same name 2.txt": b"2", "exactly13char": b"13", **{"many/file number %03d.bin" % i: bytes([i]) for i in range(200)}}
    have = {}
    for i, (n, data) in enumerate(files.items()):
        (tmp_path / str(i)).write_bytes(data)
        have[n] = str(tmp_path / str(i))
    card = tmp_path / "card.img"
    fat.write(str(card), have)
    assert read_card(card.read_bytes()) == files
    if shutil.which("fsck.fat"):
        assert subprocess.run(["fsck.fat", "-n", str(card)], capture_output=True).returncode == 0
    if shutil.which("mcopy"):
        r = subprocess.run(["mcopy", "-i", str(card), "::/many/file number 007.bin", "-"], capture_output=True)
        assert r.stdout == b"\7"


def test_command_line(folder, tmp_path):
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(folder), "--gamecube", str(tmp_path / "o"), "--maps", "Space,zebra", "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert disc(r.stdout.strip().splitlines()[-1])["GC.LST"][1] == b"G001|DISC.ISO|Space\nG002|MAIN.DOL|zebra\n"


def test_wrong_files(folder, tmp_path):
    bad = tmp_path / "bad"
    bad.mkdir()
    (bad / "a.elf").write_bytes(b"\x7fELF")
    (bad / "a.dol").write_bytes(bytes(5000))
    (bad / "b.zip").write_bytes(b"no archive")
    (bad / "c.gcm").write_bytes(disc_image(1, {})[:0x2450])
    assert gamecube.find(str(bad)) is None
    for source in ("", str(bad)):
        with pytest.raises(build.DataError, match="No program for the GameCube"):
            gamecube.build(source, str(tmp_path / "out"))
    with pytest.raises(build.DataError, match="None of the chosen"):
        gamecube.build(str(folder), str(tmp_path / "out"), maps=["GameCube/nothing"])
    with pytest.raises(build.Cancelled):
        gamecube.build(str(folder), str(tmp_path / "out"), cancelled=lambda: True)
    assert not os.path.exists(tmp_path / "out") or os.listdir(tmp_path / "out") == []


def test_limits(tmp_path, monkeypatch):
    for n in range(4):
        (tmp_path / f"{n}.dol").write_bytes(dol(n, size=800000))
    said = []
    monkeypatch.setattr(gamecube, "MOST", 3)
    monkeypatch.setattr(image, "CD_END", image.CD_START + 900)
    made = gamecube.build(str(tmp_path), str(tmp_path / "out"), line=said.append)
    assert len(made) == 1 and any("room for 3" in s for s in said) and any("too large" in s for s in said)
    with pytest.raises(build.DataError, match="too large"):
        gamecube.build(str(tmp_path), str(tmp_path / "out"), ["cdi"], line=said.append)


def test_what_belongs_to_a_program(tmp_path):
    """a program learns its own place on the card, and keeps images which are its data"""
    library = bytearray(dol(6))
    library[256:264] = b"\x48\0\0\x1c_arg"
    library[264:288] = bytes(24)
    with zipfile.ZipFile(tmp_path / "x.zip", "w") as z:
        z.writestr("apps/Bird Watch/default.dol", bytes(library))
        z.writestr("apps/Bird Watch/data.iso", b"not a disc of the GameCube")
        z.writestr("apps/Bird Watch/doom.wad", b"IWAD1234")
        z.writestr("apps/Bird Watch/channel.wad", b"\0\0\0\x20Is\0\0")
        z.writestr("apps/Bird Watch/game.iso", disc_image(5, {}))
        z.writestr("other/game.iso", disc_image(5, {}))
    assert gamecube.list_maps(str(tmp_path)) == ["GameCube/Bird Watch"]
    files = disc(gamecube.build(str(tmp_path), str(tmp_path / "out"), ["gdi"], line=lambda s: None)[0])
    assert sorted(read_card(files["G001/SD.IMG"][1])) == ["apps/Bird Watch/data.iso", "apps/Bird Watch/doom.wad", "apps/Bird Watch/game.iso"]
    with zipfile.ZipFile(tmp_path / "x.zip") as z:
        z.extractall(tmp_path / "y")
    assert sorted(os.path.relpath(p.path, tmp_path) for p in gamecube.programs(str(tmp_path / "y"))) == ["y/apps/Bird Watch/default.dol", "y/other/game.iso"]
    made = files["G001/MAIN.DOL"][1]
    assert gamecube.is_dol(made[:256], len(made)) and made[260:264] == b"_arg"
    magic, at, size = struct.unpack_from(">4sII", made, 264)
    place, to, n = next(p for p in gamecube._parts(made[:256])[0] if p[1] == at)
    assert magic == b"_arg" and made[place:place + size] == b"sd:/apps/Bird Watch/default.dol\0" and n >= size
    assert gamecube.with_path(dol(1), "a.dol") == dol(1) and gamecube.with_path(made, "b.dol") == made
