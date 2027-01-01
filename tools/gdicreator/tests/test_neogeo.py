"""Cartridges and discs for the Neo Geo emulator, made here: the creator finds them, packs their graphics and puts them on Dreamcast discs."""
import os
import random
import struct
import subprocess
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import GdData, read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, neogeo  # noqa: E402

PAGE = 32768


def program(size=131072, swapped=True):
    p = bytearray(random.Random(1).randbytes(size))
    p[0x100:0x107], p[0x108:0x10A] = b"NEO-GEO", b"\x01\x23"
    return b"".join(p[i:i + 2][::-1] for i in range(0, size, 2)) if swapped else bytes(p)


def tile(n):
    """16 rows with 16 points, 0 to 15"""
    r = random.Random(n)
    return [[0] * 16] * 16 if n % 5 == 0 else [[(x * y + n) & 15 if n % 3 else r.randrange(16) for x in range(16)] for y in range(16)]


def graphics(count):
    """as in the ROMs: the right half first, in each row one byte for each bit of the colour"""
    out = bytearray()
    for n in range(count):
        t = tile(n)
        for half in (8, 0):
            for row in t:
                out += bytes(sum((row[half + x] >> bit & 1) << x for x in range(8)) for bit in (0, 2, 1, 3))
    return bytes(out)


def neo(p, s, m, v1, v2, c, ngh=0x123):
    return (b"NEO\1" + struct.pack("<6I", *map(len, (p, s, m, v1, v2, c))) + bytes(12) + struct.pack("<I", ngh)).ljust(4096, b"\0") + p + s + m + v1 + v2 + c


def unpack(d, i):
    o = bytearray()

    def more(n):
        nonlocal i
        if n == 15:
            while True:
                i += 1
                n += d[i - 1]
                if d[i - 1] != 255:
                    break
        return n
    while True:
        t, i = d[i], i + 1
        n = more(t >> 4)
        o += d[i:i + n]
        i += n
        if len(o) >= 4096:
            return bytes(o)
        back, i = d[i] | d[i + 1] << 8, i + 2
        for _ in range(more(t & 15) + 4):
            o.append(o[-back])


def twiddled(data):
    """a tile as the PowerVR reads it"""
    def at(x, y):
        n = sum((y >> b & 1) << 2 * b | (x >> b & 1) << 2 * b + 1 for b in range(4))
        return data[n >> 1] >> 4 * (n & 1) & 15
    return [[at(x, y) for x in range(16)] for y in range(16)]


def unpack_small(d, i, bits):
    """the other form, with the codes of the cartridge; the same as neogeo/sys/small.c"""
    def codes(part):
        code, out = 0, {}
        for n in range(1, 12):
            for sign, k in enumerate(part):
                if k == n:
                    out[n, code] = sign
                    code += 1
            code <<= 1
        assert code == 1 << 12                      # every sequence of bits means something
        return out
    at = i * 8

    def take(n):
        nonlocal at
        v = sum((d[(at + k) >> 3] >> ((at + k) & 7) & 1) << k for k in range(n))
        at += n
        return v

    def sign(table):
        n = code = 0
        while (n, code) not in table:
            n, code = n + 1, code << 1 | take(1)
        return table[n, code]
    signs, far, o = codes(bits[:282]), codes(bits[282:]), bytearray()
    while len(o) < 4096:
        s = sign(signs)
        if s < 256:
            o.append(s)
            continue
        s -= 256
        n = 2 + (s if s < 8 else ((2 + (s & 1)) << (s // 2 - 2)) + take(s // 2 - 2))
        s = sign(far)
        back = 1 + (s if s < 4 else ((2 + (s & 1)) << (s // 2 - 1)) + take(s // 2 - 1))
        for _ in range(n):
            o.append(o[-back])
    assert len(o) == 4096
    return bytes(o)


def look(d):
    """the parts of a converted cartridge"""
    h = struct.unpack_from("<4s3I12I5I", d)
    assert h[0] == b"NGO1" and h[1] == 1 and h[20] * PAGE == len(d)
    parts = [d[h[4 + 2 * i] * PAGE:][:h[5 + 2 * i]] for i in range(6)]
    tiles, blocks, table, empty = h[16:20]
    return h, parts, struct.unpack_from("<%dI" % blocks, d, table * PAGE), d[empty * PAGE:][:tiles // 8]


def disc(path):
    return read_iso(GdData(os.path.dirname(path)), image.GD_START)


def cd(folder, form="cue"):
    """a disc with IPL.TXT and two pieces of music"""
    folder.mkdir()
    image_ = bytearray(40 * 2048)
    image_[16 * 2048:16 * 2048 + 6] = b"\1CD001"
    struct.pack_into("<I4xI", image_, 16 * 2048 + 158, 20, 2048)
    at = 20 * 2048
    for name, lba, size in ((b"\0", 20, 2048), (b"IPL.TXT;1", 21, 20)):
        n = 33 + len(name) + (len(name) + 1) % 2
        image_[at], image_[at + 32], image_[at + 33:at + 33 + len(name)] = n, len(name), name
        struct.pack_into("<I4xI", image_, at + 2, lba, size)
        at += n
    image_[21 * 2048:21 * 2048 + 20] = b"MAIN.PRG,0,0\r\n\x1a".ljust(20, b"\0")
    (folder / "Game.iso").write_bytes(image_)
    (folder / "2.bin").write_bytes(b"\2" * 2352 * 310)
    (folder / "3.bin").write_bytes(b"\3" * 2352 * 320)
    if form == "cue":
        (folder / "Game.cue").write_text('FILE "Game.iso" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n' + "".join(
            f'FILE "{n}.bin" BINARY\n  TRACK 0{n} AUDIO\n    INDEX 01 00:00:00\n' for n in (2, 3)))
    return bytes(image_)


def test_cartridge(tmp_path):
    """every part comes back, every tile in the order of the PowerVR"""
    s, m, v = (random.Random(9).randbytes(n) for n in (131072, 65536, 100000))
    c = graphics(700)
    path = tmp_path / "My_Game.neo"
    path.write_bytes(neo(program(), s, m, v, b"", c))
    game, = neogeo.games(str(path))
    neogeo.convert(game, str(tmp_path / "x"))
    d = (tmp_path / "x").read_bytes()
    h, parts, table, empty = look(d)
    assert parts[0] == program() and parts[1] == s and parts[2] == m and parts[3] == v
    assert h[2] == 0x123 and h[16] == 1024 and d.find(b"My Game\0") > 0
    for n in range(700):
        assert empty[n >> 3] >> (n & 7) & 1 == (n % 5 == 0)
        if n % 5:
            t = table[n >> 5]
            block = unpack(d, t >> 1) if t & 1 else d[t >> 1:][:4096]
            assert twiddled(block[(n & 31) * 128:][:128]) == tile(n), n
    assert all(empty[n >> 3] >> (n & 7) & 1 for n in range(700, 1024))


def test_large_cartridge(tmp_path, monkeypatch):
    """what does not fit into the memory of the console is packed in the small form"""
    monkeypatch.setattr(neogeo, "ROOMY", -1)
    c = graphics(700)
    path = tmp_path / "Large.neo"
    path.write_bytes(neo(program(), bytes(131072), bytes(65536), bytes(1000), b"", c))
    game, = neogeo.games(str(path))
    neogeo.convert(game, str(tmp_path / "x"))
    d = (tmp_path / "x").read_bytes()
    _, _, table, empty = look(d)
    bits = d[232:232 + neogeo.CODES]
    assert all(bits)
    for n in range(700):
        assert empty[n >> 3] >> (n & 7) & 1 == (n % 5 == 0)
    for b in range(0, 21, 4):
        t = table[b]
        block = unpack_small(d, t >> 1, bits) if t & 1 else None
        for n in range(b * 32, b * 32 + 32):
            if n % 5:
                line = block[(n & 31) * 128:][:128] if t & 1 else d[(t >> 1) + (n & 31) * 128:][:128]
                points = [[line[y * 8 + (x >> 1)] >> (x & 1) * 4 & 15 for x in range(16)] for y in range(16)] if t & 1 else twiddled(line)
                assert points == tile(n), n


def test_sets(tmp_path):
    """a folder and a ZIP file with ROMs, with several ways to name them, and what belongs to a console stays out"""
    c = graphics(64)
    rom = {"p1.p1": program(), "s1.s1": b"s" * 131072, "m1.m1": b"m" * 65536, "v1.v1": b"v" * 5000, "c1.c1": c[::2], "c2.c2": c[1::2]}
    (tmp_path / "in" / "one").mkdir(parents=True)
    for n, data in rom.items():
        (tmp_path / "in" / "one" / ("202-" + n)).write_bytes(data)
    (tmp_path / "in" / "one" / "sfix.sfix").write_bytes(b"x" * 131072)
    with zipfile.ZipFile(tmp_path / "in" / "Two.zip", "w") as z:
        for n, data in rom.items():
            z.writestr("two-" + n[:2] + ".bin", data)
    letters = tmp_path / "in" / "letters"                               # no graphics but letters
    letters.mkdir()
    (letters / "202-p1.bin").write_bytes(program())
    (letters / "202-s1.bin").write_bytes(b"s" * 131072)
    folder = str(tmp_path / "in")
    assert games.detect(folder) == (neogeo, folder)
    assert neogeo.list_maps(folder) == ["Neo Geo/letters", "Neo Geo/one", "Neo Geo/Two"]
    for g in neogeo.games(folder):
        p = neogeo._parts(g)
        assert p.p[0x100:0x106] == b"EN-OEG" and p.s == b"s" * 131072 and neogeo.check(p) is None
        assert g.title == "letters" or (p.c == c and p.m == b"m" * 65536 and p.v1 == b"v" * 5000)
    made, = neogeo.build(folder, str(tmp_path / "out"), ["gdi"], ["Neo Geo/one", "Neo Geo/Two"], line=lambda s: None)
    files = disc(made)
    assert files["GAMES.LST"][1] == b"GAME001.NGO|one\nGAME002.NGO|Two\n"
    assert look(files["GAME001.NGO"][1])[1][1] == b"s" * 131072 and b"GNU GENERAL PUBLIC LICENSE" in files["LICENCE.TXT"][1]


@pytest.mark.parametrize("fmt", ("gdi", "cdi"))
def test_disc_with_music(tmp_path, fmt):
    data = cd(tmp_path / "cd")
    for source in (tmp_path / "cd", tmp_path / "cd" / "Game.cue", tmp_path / "cd" / "Game.iso"):
        assert [len(neogeo.tracks(g.path)) for g in neogeo.games(str(source))] == [3]
    made, = neogeo.build(str(tmp_path / "cd"), str(tmp_path / "out"), [fmt], line=lambda s: None)
    if fmt == "gdi":
        f = disc(made)["GAME001.NGO"][1]
        lines = [x.split() for x in open(made).read().splitlines()[1:]]
        for own, there in ((2, f[84 + 2]), (3, f[84 + 3])):             # the table of the music
            track, = [x for x in lines if int(x[0]) == there]
            with open(os.path.join(os.path.dirname(made), track[4]), "rb") as t:
                assert track[2] == "0" and bytes([own]) * 23520 in t.read()
        assert f[:4] == b"NGO1" and f[4] == 2 and f[2048:] == data
    else:
        whole = open(made, "rb").read()
        assert whole.count(b"\2" * 2352 * 300) and whole.count(b"\3" * 2352 * 300) and b"MAIN.PRG,0,0" in whole


def test_emulator_alone_and_command_line(tmp_path):
    made = neogeo.build("", str(tmp_path / "a"), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "NeoGeoEmulator.cdi"] and disc(made[0])["GAMES.LST"][1] == b""
    (tmp_path / "g.neo").write_bytes(neo(program(), b"s" * 131072, b"m" * 65536, b"", b"", graphics(32)))
    tool = os.path.join(os.path.dirname(os.path.abspath(build.__file__)), "..", "gdicreator.py")
    r = subprocess.run([sys.executable, tool, str(tmp_path / "g.neo"), "--neogeo", str(tmp_path / "o"), "--gdi"], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert disc(r.stdout.strip())["GAMES.LST"][1] == b"GAME001.NGO|g\n"


def test_wrong_files(tmp_path):
    (tmp_path / "a.neo").write_bytes(b"no game")
    (tmp_path / "b.zip").write_bytes(b"no archive")
    (tmp_path / "c.iso").write_bytes(bytes(2048 * 40))
    assert neogeo.find(str(tmp_path)) is None
    with pytest.raises(build.DataError, match="No game of the Neo Geo"):
        neogeo.build(str(tmp_path), str(tmp_path / "out"))
    good = neo(program(), b"s" * 131072, b"m" * 65536, b"", b"", graphics(32))
    (tmp_path / "short.neo").write_bytes(good[:-5000])
    with pytest.raises(build.DataError, match="incomplete"):
        neogeo.build(str(tmp_path), str(tmp_path / "out"), line=lambda s: None)
    (tmp_path / "coded.neo").write_bytes(neo(bytes(131072), b"s" * 131072, b"m" * 65536, b"", b"", graphics(32)))
    (tmp_path / "good.neo").write_bytes(good)
    said = []
    made, = neogeo.build(str(tmp_path), str(tmp_path / "out"), ["gdi"], line=said.append)
    assert disc(made)["GAMES.LST"][1] == b"GAME001.NGO|good\n" and sum("left out" in s for s in said) == 1
    with pytest.raises(build.Cancelled):
        neogeo.build(str(tmp_path), str(tmp_path / "out2"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out2") == []
