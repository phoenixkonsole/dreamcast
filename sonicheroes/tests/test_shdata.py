"""python -m pytest sonicheroes/tests; with HEROES=installer of the demo or folder of the game also against the real files"""
import io
import os
import re
import shutil
import struct
import subprocess
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools"))
import convert as _  # noqa: E402,F401  (sets the path)
from shdata import archive, bank, collision, convert, event, film, hints, motion, objects, play, rows, rules, rw, screens, sound, story, ways  # noqa: E402

GAME = os.environ.get("HEROES")
real = pytest.mark.skipif(not GAME, reason="HEROES is not set")
V = 0x1400ffff


def chunk(kind, data):
    return struct.pack("<3I", kind, len(data), V) + data


def packed(data):
    """PRS that only holds bytes as they are"""
    out = bytearray()
    for i in range(0, len(data), 8):
        part = data[i:i + 8]
        out += bytes([(1 << len(part)) - 1 | (2 << len(part)) & 255]) + part if len(part) < 7 else bytes([(1 << len(part)) - 1]) + part
        if len(part) < 7:
            return bytes(out) + b"\0\0"
    return bytes(out) + b"\2\0\0" if len(data) % 8 == 0 else bytes(out) + b"\1\0\0"


def test_prs():
    assert archive.prs(packed(b"abc")) == b"abc"
    assert archive.prs(packed(b"abcdefgh")) == b"abcdefgh"
    assert archive.prs(bytes([0b10010011]) + b"ab\xfe\0\0") == b"ababab"      # two as they are, then four from two before
    for bad in (b"", b"\xff", b"\2\xff\xff", bytes([0, 0xfe])):
        with pytest.raises(ValueError):
            archive.prs(bad)


def one(files):
    names = b"".join(n.encode().ljust(64, b"\0") for n in files).ljust(256 * 64, b"\0")
    body = chunk(1, names) + b"".join(struct.pack("<3I", i, len(packed(d)), V) + packed(d) for i, d in enumerate(files.values()))
    return struct.pack("<3I", 0, len(body), V) + body


def test_one():
    data = one({"A.DFF": b"hello", "B.TXD": b"12345678"})
    assert archive.one(data) == [("A.DFF", b"hello"), ("B.TXD", b"12345678")]
    with pytest.raises(ValueError):
        archive.one(data[:-3])


def container(files):
    n = len(files)
    out = b"SONICHEROESDAT\0\0" + struct.pack("<4I", n, 0x420, 0x2420, 0x4420)
    at = np.cumsum([0] + [len(d) for d in files.values()])[:-1]
    out = (out + struct.pack(f"<{n}I", *at)).ljust(0x420, b"\0")
    out += b"".join(f.rsplit("/", 1)[1].encode().ljust(32, b"\0") for f in files).ljust(0x2000, b"\0")
    out += b"".join(("dvdroot\\" + f.rsplit("/", 1)[0] + "\\").encode().ljust(32, b"\0") for f in files).ljust(0x2000, b"\0")
    return out + b"".join(files.values())


def test_container_and_installer(tmp_path):
    dat = container({"bgm/a.adx": b"one", "x/b.one": b"PRS " + packed(b"two")})
    head = bytearray(b"MZ".ljust(60, b"\0") + struct.pack("<I", 64) + b"PE\0\0" + struct.pack("<HHIIIHH", 0x14c, 1, 0, 0, 0, 0, 0))
    head += b".text\0\0\0" + struct.pack("<4I", 0, 0, 512, 512) + bytes(16)
    exe = bytes(head).ljust(1024, b"\0") + struct.pack("<I", 7)
    for name, data in (("dvdroot.dat", dat), ("bgm.dat", container({"bgm/c.adx": b"3"}))):
        exe += data + name.encode() + b"\0" + struct.pack("<3I", len(name) + 1, len(data), 7)
    (tmp_path / "setup.exe").write_bytes(exe)
    f = archive.Files(str(tmp_path / "setup.exe"))
    assert f.names() == ["bgm/a.adx", "bgm/c.adx", "x/b.one"] and f.read("x/b.one") == b"two"
    with pytest.raises(ValueError):
        archive.installer(io.BytesIO(exe[:-1]))
    with pytest.raises(ValueError):
        archive.Files(str(tmp_path))                    # a folder without the game
    (tmp_path / "dvdroot" / "Textures").mkdir(parents=True)
    (tmp_path / "dvdroot" / "Textures" / "S01.txd").write_bytes(b"x")
    assert archive.Files(str(tmp_path)).names() == ["textures/s01.txd"]


@pytest.mark.parametrize("name", ["../a", "a\\..\\..\\b", "c:\\x", ""])
def test_names_stay_inside(name):
    with pytest.raises(ValueError):
        archive.safe(name)


def material(name):
    text = [chunk(2, n.ljust(4, b"\0")) for n in (name, b"")]
    t = chunk(6, chunk(1, struct.pack("<I", 0x1106)) + b"".join(text) + chunk(3, b""))
    return chunk(7, chunk(1, struct.pack("<I4B2I3f", 0, 255, 128, 0, 255, 0, 1, 1, 1, 1)) + t + chunk(3, b""))


def bsp():
    pos = np.array([[0, 0, 0], [10, 0, 0], [10, 0, 10], [0, 0, 10]], "<f4")
    uv = np.array([[0, 0], [1, 0], [1, 1], [0, 1]], "<f4")
    tris = np.array([[0, 0, 1, 2], [0, 0, 2, 3]], "<u2")
    part = struct.pack("<3I6f2I", 0, 2, 4, *[0] * 8) + pos.tobytes() + bytes([255] * 16) + uv.tobytes() + tris.tobytes()
    head = struct.pack("<I3f6I6f", 1, 0, 0, 0, 2, 4, 0, 1, 0, 0x4001000d, *[0] * 6)
    return chunk(11, chunk(1, head) + chunk(8, chunk(1, struct.pack("<Ii", 1, -1)) + material(b"wood")) + chunk(9, chunk(1, part) + chunk(3, b"")))


def test_level_becomes_bank():
    m, = rw.level(bsp())
    assert m.tris.tolist() == [[0, 1, 2], [0, 2, 3]] and m.materials[0].name == "wood" and m.materials[0].colour == (255, 128, 0, 255)
    p = rw.Picture("wood", np.full((8, 8, 4), 255, "u1"), 0x11, False)
    b = bank.Bank({"wood": p})
    b.add("s01_on_03", convert.level_parts("S01_ON_03", [m], b.have), 3)
    back = read_bank(b.write())
    assert len(back) == 1 and back[0][0] == "s01_on_03" and back[0][1] == 3
    assert sorted(map(tuple, np.rint(np.concatenate(back[0][2])).astype(int).tolist())) == sorted([(0, 0, 0), (10, 0, 0), (10, 0, 10), (0, 0, 0), (10, 0, 10), (0, 0, 10)])


def read_bank(data, whole=False):
    """[(name, part, triangles)], read as bank.py says; whole: a dictionary with everything"""
    assert data[:4] == b"SHM2"
    np_, nm, nb, nt, nv, ni, size, moves, bones, extras, shapes = struct.unpack_from("<11I", data, 4)
    at, r = 64 + 12 * np_, {}
    for name, form, n in (("meshes", "<24s4f4I2H3I", nm), ("moves", "<2If104s", moves), ("blocks", "<5f2I2H", nb), ("batches", "<HBBI4H", nt), ("bones", "<iI12f", bones),
                          ("extras", "<3bB4B4B", extras), ("shapes", "<3h", shapes)):
        r[name] = [struct.unpack_from(form, data, at + struct.calcsize(form) * i) for i in range(n)]
        at += struct.calcsize(form) * n
    at += -at % 4
    v = np.frombuffer(data, "<i2", nv * 6, at).reshape(-1, 6)
    index = np.frombuffer(data, "<u2", ni, at + 12 * nv)
    end = at + 12 * nv + 2 * ni
    assert len(data) == end + -end % 32 + size
    for i in range(np_):
        place, w, h, _, _ = struct.unpack_from("<I4H", data, 64 + 12 * i)
        assert place % 32 == 0 and place < size and w == h and w in (8, 16, 32, 64, 128, 256)
    out = []
    for name, _, _, _, _, first, count, area, bone, nbones, nshapes, extra, shape, _ in r["meshes"]:
        tris = []
        assert bone + nbones <= bones and (extra == 0xffffffff or extra + sum(b[7] for b in r["blocks"][first:first + count]) <= extras)
        assert not nshapes or count == 1 and shape + nshapes * r["blocks"][first][7] <= shapes
        for x, y, z, _, scale, corner, batch, corners, n in r["blocks"][first:first + count]:
            assert corners <= 32767
            for pic, kind, _, start, length, move, shine, much in r["batches"][batch:batch + n]:
                assert (pic == 0xffff or pic < np_) and kind < 5 and length > 2 and move <= moves and (shine < np_ or shine == 0xffff and not much)
                row = []
                for k in index[start:start + length]:
                    assert k & 0x7fff < corners
                    row.append(corner + int(k & 0x7fff))
                    if len(row) > 2 and len(set(row[-3:])) == 3:       # a corner that comes twice: the row bends there
                        tris.append(v[row[-3:], :3] * scale + (x, y, z))
                    if k & 0x8000:
                        row = []
                assert not row
        out.append((name.split(b"\0")[0].decode(), area, tris))
    r["models"] = out
    return r if whole else out


def test_moves_shapes_and_bones():
    pos, tris = np.array([[0, 0, 0], [4, 0, 0], [0, 4, 0.]]), np.array([[0, 1, 2]])
    white = np.full((8, 8, 4), 255, "u1")
    b = bank.Bank({n: rw.Picture(n, white, 0x11, False) for n in ("a", "a.1", "a.2", "sky")}, 128, convert.ALONE)
    extra = np.zeros((3, 12), "u1")
    extra[:, 3], extra[:, 8] = 255, 255
    b.add("m", [bank.Part(pos, pos[:, :2] / 4, np.ones((3, 4)), tris, "a", bank.SOLID, extra, [pos * 2], bank.turns(60, [("a.1", 1), ("a.2", 30)]), ("sky", .5))], 0,
          [(-1, 7, np.eye(4))])
    r = read_bank(b.write(), True)
    kind, n, length, keys = r["moves"][0]
    a, t, c, u = struct.unpack_from("<4H", keys)
    assert (kind, n, length, t, u) == (2, 2, 60, 1, 30) and a != c
    assert r["batches"][0][5] == 1 and r["batches"][0][7] == 128
    assert r["bones"][0][:2] == (-1, 7) and len(r["extras"]) == 3
    scale = r["blocks"][0][4]
    assert sorted(tuple(round(q * scale) for q in x) for x in r["shapes"]) == [(0, 0, 0), (0, 8, 0), (8, 0, 0)]


def test_motion():
    t = np.array([0, 1, 2.])
    q = np.array([[0, 0, 0, 1], [0, 1, 0, 0], [0, 0, 0, 1.]])
    data = motion.write([("run", motion.bones(rw.Motion(2., [(t, q, np.array([[0, 0, 0], [0, 5, 0], [0, 0, -10.]]))])))])
    name, length, bones, first, size, kind, _ = struct.unpack_from("<24sf2If2I", data, 16)
    assert name.rstrip(b"\0") == b"run" and (length, bones, first, size, kind) == (2, 1, 0, 10, 0)
    k = np.frombuffer(data, motion.KEY, 3, 16 + 48 + 8)
    assert k["t"].tolist() == [0, 32768, 65535] and k["q"][1].tolist() == [0, 32767, 0, 0] and k["p"][2].tolist() == [0, 0, -32767]
    kind, length, size, (one,) = motion.shapes([[(0, 1, .5), (1, 0, 1.5)]])
    assert (kind, length, size) == (1, 2, 1) and one["q"][:, 0].tolist() == [0, 32767, 0] and one["t"].tolist() == [0, 16384, 65535]


def placement(rows):
    data, more = bytearray(0x21000), bytearray()
    for i, (at, turn, what, numbers) in enumerate(rows):
        struct.pack_into(">3f3iI", data, 48 * i, *at, *turn, 0x22009)
        struct.pack_into(">4B2H", data, 48 * i + 0x28, what >> 8, what & 255, 0, 9, 0, i)
        data[0x18000 + 36 * i + 4:0x18000 + 36 * i + 4 + len(numbers)] = numbers
    return bytes(data + more)


def test_things_stand_where_they_should():
    data = placement([((100, 5, -20), (0, 16384, 0), 0x0003, struct.pack(">2H2f", 0x100, 3, 40, 0)), ((1, 2, 3), (0, 0, 0), 0x0082, b""), ((0, 9, 0), (0, 0, 0), 0x7777, b"")])
    all_ = objects.read(data)
    assert [t.what for t in all_] == [3, 0x82, 0x7777] and all_[0].reach == 1000
    objects.show(all_, 1)
    assert not all_[1].parts and not all_[2].parts
    r = objects.rings(objects.Thing(0, (100, 5, -20), (0, 16384, 0), 0, 0, 3, 0, 1000, struct.pack(">2H2f", 1, 3, 40, 0).ljust(32, b"\0")))
    assert np.allclose([p.matrix[3, :3] for p in r], [(100, 5, -20), (120, 5, -20), (140, 5, -20)])      # a quarter to the left: +z is +x now
    models, moves = objects.used(all_)
    out = objects.write(all_, {m: i for i, m in enumerate(models)}, {}, objects.lights(b""))
    n, parts, lamps = struct.unpack_from("<3I", out, 4)
    assert out[:4] == b"SHO2" and len(out) == 32 + 72 * n + 92 * parts + 36 * lamps and n == 3
    with pytest.raises(ValueError):
        objects.read(data[:-1])


def test_a_flip_book_lies_in_a_row():
    """the viewer counts on from its first picture: what comes after it there is shown"""
    all_ = objects.read(placement([((1, 2, 3), (0, 0, 0), 0x0183, struct.pack(">i2f", 2, 100, 1))]))
    objects.show(all_, 1)
    models, _ = objects.used(all_)
    assert len(models) == len(set(models))
    wing = next(p for p in all_[0].parts if p.row > 1)
    at = models.index(wing.model)
    assert [m[1][-2:] for m in models[at:at + wing.row]] == [f"{i + 1:02}" for i in range(45)]


def test_ruins_rise_or_sink_when_somebody_comes():
    def thing(y, first, link=7, flags=0, kind=5, data=None):
        return objects.Thing(0, (0, y, 0), (0, 0, 0), flags, 1, kind, link, 4700, (data or struct.pack(">i2f", 0, first, .1)).ljust(32, b"\0"))
    box = thing(200, 0, kind=8, data=struct.pack(">3f", 600, 500, 40))
    up, down = (objects.ruin(thing(y, first), [box])[0] for y, first in ((100, -50), (-450, -60)))
    assert up.way == down.way == objects.RUIN and up.numbers[0] == -150 and down.numbers[0] == 390 and np.isclose(up.numbers[1], .1)
    assert up.numbers[2:5] == (0, 200, 0)
    n = int(-up.numbers[5])                             # half the box, in 4 units
    assert np.float32(n) == n and [n & 255, n >> 8 & 255, n >> 16] == [150, 125, 10]
    assert objects.ruin(thing(100, -50, 0), [box])[0].numbers[5] == 4700      # no such place: whoever is near
    assert objects.ruin(thing(100, 100), [box])[0].way == objects.ruin(thing(100, -50, flags=0x100), [box])[0].way == objects.STILL


def test_shadows_lie_on_the_ground():
    flat = lambda x, y, z: struct.pack(">3f", x, y, z)  # noqa: E731
    head = struct.pack(">4I", 40 + 32 + 36, 0, 40, 72) + flat(0, 0, 0) + struct.pack(">f", 9) + struct.pack(">4H", 1, 1, 3, 1)
    land = head + struct.pack(">6H3f2I", 0, 1, 2, 0, 0, 0, 0, 2 ** -.5, -2 ** -.5, 0, 0) + flat(-99, -99, -99) + flat(-99, 99, 99) + flat(99, 99, 99)
    under = convert.below(land)
    y, up = under(np.array([0, 50, 20.]))
    assert abs(y - 20) < 1e-3 and np.allclose(up, (0, 2 ** -.5, -2 ** -.5)) and under(np.array([0, 5, 20.])) is None and under(np.array([500, 50, 0.])) is None
    t = objects.Thing(0, (0, 50, 20), (0, 0, 0), 0, 0, 3, 0, 1000, bytes(32))
    objects.show([t], 1)
    objects.shadows([t], under)
    ring, dark = t.parts
    assert dark.shadow and abs(dark.numbers[0] - .88) < 1e-3 and dark.numbers[1] == 300
    assert np.allclose(dark.matrix[1, :3], up) and np.allclose(dark.matrix[3, :3], np.array((0, 20, 20)) + .4 * np.array(up))
    assert np.allclose(dark.numbers[2:5], objects.SHADE)
    assert len(convert.shade("sd_e_sc", 12, 12)[0]) == 2


def test_sparks():
    head = bytes([0x11, 255, 3, 2, 8, 15, 0x40, 1, 10, 20, 30, 40, 1, 2, 255, 0])
    raw = head + struct.pack(">8hI4h15f", 5, 20, 30, 4, 900, 0, -50, 0, 4, 1, 2, 3, 4, *range(15)).ljust(88, b"\0") + b"EF_x"
    s = objects.Spray.read(bytes(128) + raw.ljust(128, b"\0"), 1)
    assert (s.form, s.sheet, s.many, s.first, s.last, s.wait, s.most, s.life) == (1, 1, (3, 2), 8, 15, 5, 20, (30, 4)) and s.flags == 0x4001 and s.pic == "ef_x" and s.how == s.LIGHT
    assert s.keep == .9 and s.fall == -.05 and s.change == (1, 2, -1, 0) and s.roll == (1, 2, 3, 4) and s.box == (2, 3, 4) and s.size == (11, 12, 13, 14)
    assert len(s.write(7)) == 144 and struct.unpack_from("<3H", s.write(7)) == (7, 1, 2)
    with pytest.raises(ValueError):
        objects.Spray.read(raw, 1)


def test_shadows_under_the_feet():
    t = objects.Thing(0, (0, 20, 0), (0, 0, 0), 0, 0x15, 0x10, 0, 1000, struct.pack(">4B2h2f", 0, 0, 1, 0, 50, 30, 60, 0).ljust(32, b"\0"))
    objects.show([t], 1)
    objects.shadows([t], lambda at: (at[1] - 5, np.array((0, 1., 0))))
    body, *feet = [p for p in t.parts if p.shadow]
    assert body.bone == 0 and [p.bone for p in feet] == [1106, 1108] and all(p.model[2] == (4, 4) for p in feet)
    assert len({round(float(p.matrix[3, 1]), 3) for p in (body, *feet)}) == 3       # they do not lie in one another


def test_numbers_of_the_program():
    """invented tables in an invented program are found, and nothing in noise"""
    noise = np.random.default_rng(3).integers(0, 256, 1 << 18, np.uint8).tobytes()
    assert play.rainbow(noise) is None and play.numbers(noise) is None and play.rainbow(b"") is None and play.numbers(bytes(5000)) is None
    colours = play.own_rainbow()
    assert len(colours) == play.STEPS and max(colours) < 1 << 15
    wheel = np.rint(np.clip(np.abs((np.arange(play.STEPS)[:, None] / 15 + (0, 4, 2)) % 6 - 3) - 1, 0, 1) * 31).astype(int)
    colours = [int(a | b << 5 | c << 10) for a, b, c in wheel]
    lines = [[7] + [float(i + k) for i in range(8)] + [.5, 1, 2, 4, 8, .25] + [.5] * 18 for k in range(3)]
    data = noise[:1001] + struct.pack(f"<{len(colours)}H", *colours) + noise[:777] + b"".join(struct.pack("<i32f", *r) for r in lines) + noise[:999]
    assert play.rainbow(data) == colours
    got = play.numbers(data)
    assert len(got) == 1 and np.allclose(got[0], [lines[i] for i in (0, 2, 1)]) and [len(r) for r in play.FALLBACK] == [33] * 3
    assert play.numbers(data[:-990 - 132]) is None      # cut off


def made_up_rules(values):
    """a program in which these values are where the rules look for them: what a rule does not fix is zero"""
    code, data, base = b"", b"", 0x400000
    for name, own, how in rules.ROWS:
        if name not in values:
            continue
        v, kind = values[name], rules.pattern(how)[1]
        if kind in "bhi":
            value = struct.pack("<i", int(v))[:rules.SIZE.get(kind, 4)]
        elif kind in "fr":
            value = struct.pack("<f", 1 / v if kind == "r" else v)
        else:
            value, data = struct.pack("<I", base + 0x10000 + len(data)), data + struct.pack("<f", v * v if kind == "s" else v)
        for word in how.split():
            code += bytes(int(word[1:] or 1)) if word[0] == "*" else value if word[0] == "<" else bytes.fromhex(word)
        code += b"\xcc" * 16
    code += bytes(-len(code) % 16)
    lengths = [v for n, v in values.items() if n.startswith("cam_")]
    if lengths:
        table = b"".join(struct.pack("<fi", v, i) for i, v in enumerate(lengths[:5]))
        data += table + table + struct.pack("<fi", lengths[5], 5)
    head = bytearray(1024)
    head[:2] = b"MZ"
    struct.pack_into("<I", head, 60, 64)
    head[64:68] = b"PE\0\0"
    struct.pack_into("<H", head, 70, 2)
    struct.pack_into("<H", head, 84, 224)
    struct.pack_into("<I", head, 64 + 52, base)
    for i, (at, size, there, flags) in enumerate(((0x1000, len(code), 1024, 0x60000020), (0x10000, len(data), 1024 + len(code), 0x40000040))):
        struct.pack_into("<4I12xI", head, 64 + 24 + 224 + 40 * i + 8, size, at, size, there, flags)
    return bytes(head) + code + data


def test_values_are_read_or_our_own():
    """made-up values are found again, each of them; what is not there once, or cannot be, is left out"""
    made = {n: max(float(round(v * 1.5)), 1.) if v > 0 and v == int(v) else v * 1.5 for n, v in rules.OWN.items()}
    made["bonus_quick"] = 120.                          # has only one byte
    for name in made:
        if name.startswith("cam_"):
            continue
        program = made_up_rules({name: made[name]})
        got = rules.single(program)[name]
        assert abs(got - made[name]) < 1e-4 * abs(made[name]), name
    assert rules.single(made_up_rules({"pawn_run": 200., "fast_time": 1., "loose_fall": float("nan")})) == {}       # that is none
    cams = {n: v for n, v in made.items() if n.startswith("cam_")}
    assert rules.found(made_up_rules(cams)) == cams
    some = {n: made[n] for n in ("fast_time", "pawn_run", "rings_a", "blast_end")}
    program = made_up_rules(some)
    told, lost = rules.write([b"", program])            # the time of an attack does not come alone
    assert told.decode().split() == ["rings_a", "6", "fast_time", "1200", "pawn_run", "1.875"] and len(lost) == len(rules.OWN) - 3
    assert rules.write([])[0] == b"" and rules.found(b"MZ") == {} and rules.found(bytes(5000)) == {} and rules.found(program[:200]) == {}
    twice = bytearray(made_up_rules({**some, "sure_time": 1000.}))      # the same place two times: nobody knows which one counts
    row = twice[1024:1024 + 13]
    at = twice.index(b"\xcc" * 13)
    twice[at:at + 13] = row
    assert "rings_a" not in rules.found(bytes(twice)) and "sure_time" in rules.found(bytes(twice))
    noise = np.random.default_rng(5).integers(0, 256, 1 << 16, np.uint8).tobytes()
    assert rules.found(program[:1024] + noise) == {}


def test_the_viewer_has_the_same_values():
    text = open(os.path.join(os.path.dirname(__file__), "../viewer/values.h")).read()
    assert {n: float(v) for n, v in re.findall(r"X\((\w+), (-?[\d.]+)\)", text)} == rules.OWN
    used = "".join(open(os.path.join(os.path.dirname(__file__), "../viewer", n)).read() for n in ("play.h", "arms.h", "boss.h", "menu.h", "viewer.c"))
    behind = {"rings_b", "rings_c", "worth_b", "alba_b_hp", "alba_c_hp", "cam_b", "cam_c", "cam_d", "cam_e", "cam_f"}        # reached from the first of their kind
    assert set(re.findall(r"of_game\.(\w+)", used)) == set(rules.OWN) - behind


def test_pawns_stay_on_the_ground():
    """it goes over small steps, but not over an edge"""
    t = objects.Thing(0, (100, 10, 50), (0, 16384, 0), 0, 0x15, 0x10, 0, 1000, struct.pack(">4B2h2f", 0, 0, 1, 0, 50, 30, 60, 0).ljust(32, b"\0"))
    objects.show([t], 1)
    w = t.walker
    assert np.allclose(w.head, (100, 10, 50, 16384, 110, 150, 30, 0), atol=1e-3) and w.arm == 1 and len(t.parts) == 1

    def near(x, z, far):
        return lambda p: (0 if p[0] < 100 else 4 if p[0] < 150 else -200, (0, 1, 0))
    w.walk(near)
    h = w.heights.reshape(w.side, w.side)
    x = 100 + (np.arange(w.side) - w.side // 2) * w.step
    assert (h[:, x < 100] == -80).all() and (h[:, (x >= 100) & (x < 150)] == -48).all() and (h[:, x >= 150] == -32768).all()
    move = {m: i for i, m in enumerate(w.MOTIONS)}
    out = objects.write([t], {p.model: 0 for p in t.parts}, move, objects.lights(b""))
    n = struct.unpack_from("<7I", out, 4)
    at = 32 + 72 + 92 + 36 * n[2]
    assert n[3:] == (1, w.side ** 2 + 1, 0, 0) and struct.unpack_from("<8f9H", out, at)[8:] == (0, 1, 1, 2, 3, 4, 5, 6, 7) and len(out) == at + 68 + 2 * n[4]


def test_pictures_in_a_row():
    name = lambda x: x.encode().ljust(32, b"\0")  # noqa: E731
    one_ = struct.pack("<I", 60).ljust(0x208, b"\0") + name("Sea.1") + name("sea") + struct.pack("<4H", 1, 1, 30, 2) + b"\xff" * 4
    assert objects.steps(one_ + b"\xff" * 4) == {"sea.1": (60, [("sea.1", 1), ("sea.2", 30)])}


def test_collision():
    t = struct.pack(">6H3f2I", 0, 1, 2, 65535, 65535, 65535, 0, 1, 0, 0x100, 0)
    p = struct.pack(">9f", 0, 0, 0, 0, 0, 1, 1, 0, 0)
    data = struct.pack(">4I4f4H", 40 + 68, 40, 40, 72, 0, 0, 0, 1, 1, 1, 3, 0) + t + p
    pos, tris, n, k = collision.read(data)
    assert tris.tolist() == [[0, 1, 2]] and n.tolist() == [[0, 1, 0]] and k.tolist() == [0x100] and pos[2].tolist() == [1, 0, 0]
    assert len(convert.ground(data)) == 16 + 36 + 24
    with pytest.raises(ValueError):
        collision.read(data[:-1])


def test_sound():
    s = np.rint(8000 * np.sin(np.arange(4000) / 20)).astype("<i2")
    wave = struct.pack("<2H2I2H", 1, 1, 22050, 44100, 2, 16).ljust(28, b"\0") + struct.pack("<I", 8000) + s.tobytes()
    data = struct.pack("<4I", 1, 32, len(wave), 64).ljust(32, b"\0") + struct.pack("<4B3I", 2, 9, 0, 0, 0, 0, 0).ljust(32, b"\0") + wave
    (n, rate, got, flags), = sound.sounds(data)
    assert (n, rate, flags) == (9, 22050, (0, 0)) and (got[:, 0] == s).all()
    out = sound.pack(data)
    assert struct.unpack_from("<2I3H2B", out, 16) == (0, 4000, 22050, 1, 9, 0, 0)
    c = np.frombuffer(out, "u1", 2000, 32)
    assert noise(played(np.stack((c & 15, c >> 4), 1).ravel()), s.astype(float)) < .05


def played(codes, back=None, times=0):
    """what the sound chip makes of them; back: goes on there, so often"""
    value, step, out = 0, 127, []
    for c in codes.tolist() + (codes.tolist()[back:] * times if times else []):
        d = step * (2 * (c & 7) + 1) >> 3
        value = max(-32768, value - d) if c & 8 else min(32767, value + d)
        step = min(max(step * sound.STEPS[c & 7] >> 8, 127), 24576)
        out.append(value)
    return np.array(out, float)


def noise(got, want):
    return np.sqrt(((got - want) ** 2).mean() / (want ** 2).mean())


def camera(mode=11, whom=7, slot=3, shape=3, **more):
    r = bytearray(ways.SIZE)
    struct.pack_into(">5I", r, 0, mode, 30, whom, slot, shape)
    struct.pack_into(">3f3i3f", r, 20, 1, 2, 3, 0, more.get("turn", 0), 0, 10, 20, 30)
    struct.pack_into(">2f", r, 124, 60, 25)
    return bytes(r)


def test_cameras():
    data = camera(slot=1) + camera(slot=9, turn=16384) + camera(mode=0) + camera(whom=7 | 2 << 8) + camera(shape=2) + camera(whom=2)
    got = ways.cameras(data)
    assert [(r[1], r[2], r[6]) for r in got] == [(9, 7, 0), (3, 7, 2), (3, 4, 0), (1, 7, 0)]             # more important ones first; the strong one is the third here
    assert {len(r) for r in got} == {132}
    place, axes = np.frombuffer(got[0], "<f4", 3, 8), np.frombuffer(got[0], "<f4", 9, 20).reshape(3, 3)
    assert place.tolist() == [1, 2, 3] and np.allclose(axes @ axes.T, np.eye(3), atol=1e-6) and abs(axes[0, 0]) < 1e-6
    with pytest.raises(ValueError):
        ways.cameras(data[:-1])


def program(points, places=2):
    """a made up program: a list of ways, their heads and their points"""
    base, start = 0x400000, 512
    body = bytearray(4096)
    for i in range(places):
        struct.pack_into("<I", body, 4 * i, base + 0x1000 + 64 + 16 * i)
        struct.pack_into("<HHf2I", body, 64 + 16 * i, 1, len(points), sum(np.linalg.norm(np.diff(points, axis=0), axis=1)), base + 0x1000 + 256, 0x401234)
    for i, p in enumerate(points):
        struct.pack_into("<2hf3f", body, 256 + 20 * i, 0, 0, 0, *p)
    head = bytearray(start)
    head[:2] = b"MZ"
    struct.pack_into("<I", head, 60, 128)
    head[128:132] = b"PE\0\0"
    struct.pack_into("<H", head, 134, 1)
    struct.pack_into("<H", head, 148, 96)
    struct.pack_into("<I", head, 180, base)
    struct.pack_into("<4I", head, 128 + 24 + 96 + 8, 4096, 0x1000, 4096, start)
    return bytes(head + body)


def test_loops():
    points = [(0, 0, 0), (0, 0, -100), (0, 30, -180), (0, 80, -230)]
    p, t, n = np.array([[-500, 0, -500], [500, 0, -500], [0, 0, 500.]]), np.array([[0, 1, 2]]), np.array([[0, 1, 0.]])
    exe = program(points)
    got = ways.loops(exe, (p, t, n))
    assert len(got) == 2 and np.allclose(got[0][0], points)
    along = np.gradient(got[0][0], axis=0)
    assert np.allclose((got[0][1] * along).sum(1), 0, atol=1e-6) and np.allclose(np.linalg.norm(got[0][1], axis=1), 1)
    assert ways.loops(exe, (p + [0, 900, 0], t, n)) == []                      # of another level
    for broken in (b"", b"MZ", exe[:300], exe[:700], bytes(5000), exe[1:]):
        assert ways.loops(broken, (p, t, n)) == []
    out = ways.write(ways.cameras(camera()), got)
    assert struct.unpack_from("<4s3I", out) == (b"SHW1", 1, 2, 8) and len(out) == 16 + 132 + 2 * 16 + 8 * 28
    assert abs(struct.unpack_from("<f", out, 16 + 132 + 8)[0] - np.linalg.norm(np.diff(points, axis=0), axis=1).sum()) < 1e-3


def test_loops_and_rails_are_told_apart():
    flat, a = np.array([[0, 0, 0.], [0, 0, -100], [0, 5, -200]]), np.linspace(0, 2 * np.pi, 24)
    over = np.stack((a, 50 - 50 * np.cos(a), -50 * np.sin(a)), 1)

    def way(p, turn=0):
        out = np.zeros(len(p), ways.POINT)
        out["p"], out["turn"][:, 1] = p, np.asarray(turn) * (32767 / np.pi)
        return out
    heads = [(7, way(over, np.arctan2(np.sin(a), np.cos(a))))] * 4 + [(9, way(flat))] * 3 + [(5, way(flat))]
    assert ways._sorts(heads) == (7, 9)
    up = np.tile([0, 1., 0], (3, 1))
    out = ways.write([], [(flat, up, False), (flat, up, True)])
    assert [struct.unpack_from("<2I2f", out, 16 + 16 * i)[3] for i in range(2)] == [0, 1]
    assert np.allclose(np.frombuffer(out, "<f4", 21, 48 + 84).reshape(3, 7)[:, :3], flat)


def test_voices_are_found_or_silent():
    t = [0x3000 + 10 * i + k for k in range(10) for i in range(12)]
    got = sound.voices(b"\1" * 7 + struct.pack("<120i", *t) + bytes(9))
    assert got == [[0x3000 + 10 * i + k for i in (t, t + 2, t + 1) for k in range(10)] for t in (0, 3, 6, 9)]         # there: fast, strong, flying
    assert sound.voices(struct.pack("<120i", *t)[:-4]) is None and sound.voices(b"") is None


def test_rows_hold_all_triangles():
    """each triangle once, whatever they are; a fan and a band need few corners"""
    def back(row):
        out, one = [], []
        for v in row:
            one.append(v & 0x7fff)
            if len(one) > 2 and len(set(one[-3:])) == 3:
                out.append(tuple(sorted(one[-3:])))
            if v & rows.END:
                assert len(one) > 2
                one = []
        assert not one
        return sorted(out)
    rng = np.random.default_rng(5)
    for n in range(300):
        t = [tuple(rng.choice(rng.integers(3, 20), 3, False).tolist()) for _ in range(n % 40)]
        assert back(rows.rows(t)) == sorted(tuple(sorted(x)) for x in t)
    assert rows.rows([(1, 1, 2)]) == []
    assert len(rows.rows([(i, i + 1, i + 2) for i in range(50)])) == 52 and len(rows.rows([(0, i, i + 1) for i in range(1, 31)])) <= 60


def told():
    """an invented program: five stories and marks for ten levels and nine bosses"""
    row, out, n = [(1, 0), (0, 2), (0, 3), (1, 9), (0, 16), (2, 0)], b"", 0
    for kind, which in (*row * 4, (1, 50), (0, 36), (2, 0)):
        out += struct.pack("<3I", n, kind, which)
        n += 1
    points = b"".join(struct.pack("<I16h", i, *[100 * k + i for _ in range(4) for k in (1, 2, 3, 4)]) for i in range(2, 12))
    seconds = b"".join(struct.pack("<I32B", i, *[b for _ in range(4) for k in (4, 3, 2, 1) for b in (k, i)]) for i in range(16, 25))
    return b"\5" * 12 + out + b"\1" * 40 + points + b"\xff" * 20 + seconds + b"\xff" * 50


def test_story_and_marks():
    assert [story.level(n) for n in (1, 2, 15, 16, 24, 25, 26, 36)] == [None, "S01", "S14", "S20", "S28", "S29", None, "S31"]
    program = told()
    order = story.order(program)
    assert order and len(order) == 5 and order[0] == [0, "S01", "S02", 9, "S20"] and order[4] == [50, "S31"]
    points, seconds = story.marks(program)
    assert len(points) == 10 and points["S01"] == (102, 202, 302, 402) * 4 and len(seconds) == 9 and seconds["S20"] == (256, 196, 136, 76) * 4
    text, whole = story.write([b"", program], ["S01", "S20"], {"E0009"}, [0])
    lines = text.decode().splitlines()
    assert whole and lines[0] == "team 0 S01 E0009 S20" and lines[-2].startswith("rank S01 102 202") and lines[-1].startswith("time S20 256 196") and len(lines) == 3
    text, whole = story.write([bytes(3000)], ["S02", "S01"], {"E0000"}, [0, 3])
    assert not whole and text == b"team 0 S02 S01\nteam 3 S02 S01\n"
    for cut in range(0, len(program) - 400, 97):        # broken ones end nowhere
        story.order(program[:cut]), story.marks(program[:cut])


def test_teams_of_which_all_is_there():
    names = {f"playmodel/{k}_{x}.one" for who in play.CAST[:2] for k in who for x in ("dff", "anm")}
    assert play.there(names) == [0, 1] and play.there(names - {"playmodel/so_anm.one"}) == [1] and play.there(set()) == []
    assert all(len(set(who)) == 3 for who in play.CAST) and len({k for who in play.CAST for k in who}) == 12
    own = ["xx_" + m for m in ("run", "jump")]
    assert play.motion_of(own, 0, "run") == "xx_run" and play.motion_of(own, 0, "no such one") is None


def test_where_the_teams_begin():
    """a table of 36 numbers a row, known by its build"""
    row = lambda n, turn=0x8000: struct.pack("<I", n) + b"".join(struct.pack("<3f4i", 10 * n, t, -5, turn, 0, t % 3, 30 * t) for t in range(5))
    program = bytes(500) + struct.pack("<I", 2) * 3 + b"".join(map(row, range(2, 20))) + bytes(300)
    found = story.starts(program)
    assert list(found)[:2] == ["S01", "S02"] and len(found) == 18 and found["S02"][4] == (30, 4, -5, 0x8000, 1, 120)
    assert story.starts(b"".join(map(row, range(2, 9)))) == {} and story.starts(b"".join(row(n, 1 << 20) for n in range(2, 20))) == {}
    told = story.write([program], ["s01"], set(), [0])[0].decode()
    assert "\nfrom S01 20 0 -5 32768 0 0 20 1 -5 32768 1 30 " in told and "from S02" not in told


def test_each_team_has_things_and_motions_of_its_own():
    names = {f"s01_{n}.bin" for n in objects.FILES}
    assert [objects.files(names, "s01", t)[2][1] for t in range(4)] == [f"s01_p{t + 1}.bin" for t in range(4)] and {len(objects.files(names, "s01", t)) for t in range(4)} == {3}
    own = ["om_atc_a", "om_dash_push", "om_atc_gun", "om_atc_01"]
    assert [play.motion_of(own, 2, m, "om") for m in ("atc", "atc_2", "atc_3")] == own[:3] and play.motion_of(own, 2, "atc") == own[3]
    assert set(play.EXACT) < set(play.MODEL) and all(set(x) <= set(play.MOTIONS) for x in play.EXACT.values())


def test_films():
    names = {"movie/e0104_gc.sfd", "movie/s1_eng.sfd", "movie/s1_jp.sfd", "movie/other.sfd", "bgm/e0105_gc.sfd"}
    assert film.found(names, "e") == {"E0104": "movie/e0104_gc.sfd", "OPENING": "movie/s1_eng.sfd"} and film.found(names, "j")["OPENING"] == "movie/s1_jp.sfd"
    px = np.zeros((256, 256, 3), "u1")
    px[:, 128:] = 255, 0, 0
    data, _ = film.picture(px)
    assert len(data) == 18432
    book, index = np.frombuffer(data, "<u2", 1024).reshape(256, 4), np.frombuffer(data, "u1", 16384, 2048)

    def spread(x):
        return sum((x >> b & 1) << 2 * b for b in range(7))
    for x, y in ((3, 100), (70, 5), (127, 127), (0, 0)):
        assert set(book[index[spread(y) | spread(x) << 1]].tolist()) == {0xf800 if x >= 64 else 0}


@pytest.mark.skipif(not shutil.which("ffmpeg"), reason="ffmpeg is not there")
def test_a_film_becomes_one_of_ours(tmp_path):
    path = str(tmp_path / "a.avi")
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc=size=320x240:rate=30:duration=2", "-f", "lavfi", "-i", "sine=440:duration=2", path], check=True)
    data = film.convert(path, map)
    n, fps, rate, w, h, channels = struct.unpack_from("<6I", data, 4)
    assert data[:4] == b"SHF1" and (fps, rate) == (film.FPS, film.RATE) and (w, h) == (640, 480) and channels in (1, 2)
    assert 29 <= n <= 31 and len(data) == 2048 + n * film.FRAME
    sounds = b"".join(data[2048 + i * film.FRAME + 18432:][:film.EACH * channels // 2] for i in range(5, n - 5))
    assert len(set(sounds)) > 10                        # not silent
    (tmp_path / "b.sfd").write_bytes(b"no film")
    assert film.convert(str(tmp_path / "b.sfd"), map) is None


def test_screens():
    p = screens.Play()
    p.faces = [[([(0, 0, 0, 0), (64, 0, 0, 0), (64, 32, 0, 0), (0, 32, 0, 0)], (255, 128, 0, 255), "a")]]
    p.things, p.ticks, p.labels = [0], 20, [("In", 0, 5), ("Out", 5, 20)]
    p.keys = [(0, 0, ((1, 0, 0, 1, 10, -20), (1, 1, 1, 1), (0, 0, 0, 0))), (5, 0, None)]
    out = screens.write([("ONE", p)], {"a": np.full((32, 64, 4), 255, "u1"), "b": np.zeros((32, 64, 4), "u1")})
    n = struct.unpack_from("<4s8I", out)
    assert n[:8] == (b"SHD1", 1, 1, 2, 1, 1, 4, 2) and n[8] == 2 * 64 * 32
    keys = 48 + 12 + 40 + 2 * 16 + 8 + 8 + 4 * 20
    assert len(out) == (keys + 72 + 31) // 32 * 32 + n[8]
    assert struct.unpack_from("<2H6f2I", out, keys) == (0, 0, 1, 0, 0, -1, 10, 20, 0xffffffff, 0) and struct.unpack_from("<2H", out, keys + 36) == (5, 0x8000)
    row = np.frombuffer(out, np.dtype([("p", "<f4", 4), ("c", "<u4")]), 4, keys - 80)
    assert row["p"][:, :2].tolist() == [[0, 0], [64, 0], [0, 32], [64, 32]] and row["p"][0, 2:].tolist() == [0, 1] and row["c"][0] == 0xffff8000
    for broken in (b"", bytes(400), struct.pack("<3I", 0x1b1, 9, V) + bytes(60)):
        with pytest.raises((ValueError, struct.error)):
            screens.play(broken)


class _Files(dict):
    names = dict.keys
    read = dict.__getitem__


def test_hints():
    from types import SimpleNamespace as T
    from PIL import Image
    a = np.zeros((52, 64, 3), "u1")                     # two rows of letters 8 wide; each row ends with a red dot more
    for y in (0, 26):
        a[y, [*range(0, 57, 8), 57]] = 255, 0, 0
        a[y + 4:y + 20, 3:55] = 255
    png = io.BytesIO()
    Image.fromarray(a).save(png, "PNG")
    font = hints.letters(_Files({"font/a_euascii00.met": b"METRICS2\r\na.png\r\n2\r\n", "font/a.png": png.getvalue()}))
    assert list(font) == [chr(32 + i) for i in range(14)] and all(v.shape == (26, 8) for v in font.values())
    rows_ = (7, 0, 0, 90), (7, 2, 3, 0xffffffff), (7, 2, 12, 60), (7, 4, 15, 50), (9, 1, 0, 50)
    said = hints.texts(b"".join(struct.pack("<2H2I", *r) for r in rows_) + bytes(12) + b"!!\0##\\n\\,$%\0&'\0((\0")
    assert said[:3] == [(7, 0, 90, "!!"), (7, 2, 0xffffffff, "##\n,$%"), (7, 2, 60, "&'")]
    ball = T(list=0, kind=4, data=struct.pack(">2H", 7, 0) + bytes(28), flags=0, turn=(0, 0, 0), place=(1, 2, 3))
    box = T(list=0, kind=0x56, data=struct.pack(">2HI3f", 0, 7, 2, 10, 20, 30) + bytes(12), flags=0, turn=(0, 16384, 0), place=(4, 5, 6))
    where = hints.spots([ball, box, T(list=1, kind=4, data=bytes(32), flags=0, turn=(0, 0, 0), place=(0, 0, 0))])
    assert [w[3:] for w in where] == [(7, False), (7, True)] and where[1][1] == (10, 20, 30)
    out = hints.write(said, font, where)
    letters, texts, places, size, high = struct.unpack_from("<5I", out, 4)
    assert out[:4] == b"SHT1" and (texts, places, high) == (3, 2, 128) and len(out) == 24 + 4 * letters + 8 * texts + 32 * places + size + 65536
    told = [struct.unpack_from("<H2B2H", out, 24 + 4 * letters + 8 * i) for i in range(3)]
    assert [t[1] for t in told] == [0, 1, 1] and told[1][3] == 30 + 4 * len("##\n,$%")       # the third of a team in the file is the one who flies
    assert hints.write(said, font, []) is None and hints.write(said, {}, where) is None


@real
def test_real_hints(files):
    font = hints.letters(files)
    assert font["W"].shape[1] > 2 * font["i"].shape[1] and "\xff" in font and len(font) > 210
    things = [t for i, n in objects.files(files.names(), "s01") for t in objects.read(files.read(n), i)]
    for k in "efgis":
        said = hints.texts(files.read(f"font/hint001{k}.bin"))
        assert len(said) > 1000 and hints.write(said, font, hints.spots(things))[:4] == b"SHT1"
    said = hints.texts(files.read("font/hint001e.bin"))
    assert (4, 2, 200, "Let's line up sideways from here on!") in said and len(hints.spots(things)) > 25


def test_the_viewer_counts_motions_in_the_same_way():
    text = open(os.path.join(os.path.dirname(__file__), "../viewer/play.h")).read()
    assert len(re.search(r"I_BRAKE, I_RAIL, I_WIN, I_SECOND, I_THIRD, I_KICK, I_HANG, I_HANG_ON, MOVES \};", text)[0]) and len(re.search(r"enum \{ (I_[^}]*), MOVES \}", text)[1].split(",")) == len(play.MOTIONS)


def test_sounds_of_the_team_are_found_or_silent():
    out = sound.pick(lambda n: b"", set())
    picked = len(sound.PICKED); n = picked + 3 * (sound.VOICES + len(sound.SAID))
    assert struct.unpack_from("<4s3I", out) == (b"SHS1", n, 0, 0) and out[16:] == bytes(16 * n)
    out = sound.pick(lambda n: struct.pack(">H2Bb7x", sound.PICKED[0], 1, 4, 0), {"se_a_tbl.bin"})     # its bank is missing
    assert out[16:] == bytes(16 * n)
    names = re.search(r"enum \{ (S_[^}]*), VOICE, MORE_SAID = VOICE \+ 30, SOUNDS = MORE_SAID \+ 63 \}", open(os.path.join(os.path.dirname(__file__), "../viewer/play.h")).read())
    assert len(names[1].split(",")) == picked and len(sound.SAID) == 21       # the viewer counts them in the same way
    known = {"S_RING": 0x1004, "S_SPRING": 0x1000, "S_THREE": 0x1003, "S_PANEL": 0x101d, "S_DASHRING": 0x101e, "S_CHECK": 0x1024, "S_MARK": 0xe015, "S_SPRING_B": 0x1001, "S_SPRING_C": 0x1002}
    order = [n.strip() for n in names[1].split(",")]
    assert {n: sound.PICKED[order.index(n)] for n in known} == known      # each as it is heard in a recording of the game


def adx_of(frames, rate=22050):
    """as short as can be: a click at the beginning of each frame"""
    return struct.pack(">HH4BIIH", 0x8000, 32, 3, 18, 4, 1, rate, 32 * frames, 500).ljust(36, b"\0") + (struct.pack(">H", 2000) + b"\x70" + bytes(15)) * frames


def test_what_they_say_from_the_big_file():
    """a table in the program says which entry is for whom; the strong one comes before the one who flies there"""
    near = [0x3000 + 20 * i + k for k in range(10) for i in range(12)]
    near = [0x3000 + k if i == 0 else 0x3000 + 10 * i + k for k in range(10) for i in range(12)]
    far = [-1] * 1068
    for who in range(12):
        far[12 * (0x1a - 10) + who] = who
        far[12 * (0x30 - 10) + who] = 12 + who
    program = bytes(64) + struct.pack("<1188i", *near, *far) + bytes(64)
    got = sound.said(program)
    assert [t[0x1a, i] for t in got for i in range(3)] == [0, 2, 1, 3, 5, 4, 6, 8, 7, 9, 11, 10] and got[1][0x2e, 0] == -1 and sound.said(program[:3000]) is None
    parts, head, body = [adx_of(10 + i) for i in range(24)], [], b""
    for p in parts:
        head.append(struct.pack("<2I", 2048 + len(body), len(p)))
        body += p
    big = (b"AFS\0" + struct.pack("<I", 24) + b"".join(head)).ljust(2048, b"\0") + body
    assert len(sound.afs(big)) == 24 and sound.afs(big)[3] == (struct.unpack("<2I", head[3]))
    for broken in (b"AFX\0" + big[4:], big[:-100], big[:100]):
        with pytest.raises(ValueError):
            sound.afs(broken)
    out = sound.pick(lambda n: big, {"bgm/sh_voice_e.afs"}, language="g", more=got[1])      # no German ones: the English
    at = len(sound.PICKED) + 3 * sound.VOICES
    rows = [struct.unpack_from("<I2HB", out, 16 + 16 * (at + i)) for i in range(63)]
    hurt, mark = rows[:3], rows[3 * sound.SAID.index(0x30):][:3]
    assert [r[1] for r in hurt + mark] == [int(32 * (10 + k) * 16000 / 22050) // 2 * 2 for k in (3, 5, 4, 15, 17, 16)] and {r[2] for r in hurt} == {16000}
    assert sum(r[1] > 0 for r in rows) == 6 and sound._slower(np.ones(100), 8000)[1] == 8000
    assert np.allclose(sound._slower(np.ones(44100), 44100)[0], 1, atol=.1)


def test_music_goes_on_without_a_click(monkeypatch):
    t = np.arange(40000)
    s = 8000 * np.sin(t / 20) * (.2 + np.abs(np.sin(t / 3000)))
    s[33000:] = 0
    monkeypatch.setattr(sound, "adx", lambda data: (8000, s[:, None]))
    monkeypatch.setattr(sound, "adx_loop", lambda data: (5000, 33000))
    way = sound.music_channel(b"", 0)
    out = sound.music_file(way, None)
    mark, rate, size, channels, again = struct.unpack_from("<4s4I", out)
    assert (mark, rate, channels) == (b"SHA2", 8000, 1) and 2 * (size - again) == 28000 and again * 2 >= 5000
    c = np.frombuffer(out, "u1", size, 32)
    c = np.stack((c & 15, c >> 4), 1).ravel()
    want = np.concatenate((s[:33000], *[s[5000:33000]] * 10))
    p = played(c, 2 * again, 9)
    assert noise(p, want[:len(p)]) < .06 and noise(p[-28000:], want[len(p) - 28000:len(p)]) < .06     # after going back nine times it still sounds the same


def test_broken_sounds():
    with pytest.raises(ValueError):
        sound.sounds(struct.pack("<4I", 9, 32, 0, 64))


def test_disc_names():
    used = set()
    assert [convert.disc_name(n, ".SHA", used) for n in ("sound/bank3e.pac", "a/longername.x", "b/longernames.x")] == ["BANK3E.SHA", "LONGERNA.SHA", "LONGERN1.SHA"]


@pytest.fixture(scope="module")
def files():
    return archive.Files(GAME)


@real
def test_real_level(files):
    """what comes out has the triangles of the original, where they were"""
    key = convert.levels(files)[0]
    data, missing = convert.level(files, key)
    assert not missing
    back = {n: (a, t) for n, a, t in read_bank(data)}
    total = 0
    for name, d in archive.one(files.read(key + ".one")):
        if not name.lower().endswith(".bsp"):
            continue
        want = np.concatenate([m.pos[m.tris] for m in rw.level(d)])
        area, got = back[name.lower()[:-4]]
        assert area == int(name[-6:-4])
        flat = np.linalg.norm(np.cross(want[:, 1] - want[:, 0], want[:, 2] - want[:, 0]), axis=1) < .5
        assert len(want) - flat.sum() <= len(got) <= len(want)
        a, b = np.stack(got).reshape(-1, 3), want.reshape(-1, 3)
        near = np.ptp(b, 0).max() / 64000 + .01         # corners have 16 bits
        assert np.abs(a.min(0) - b.min(0)).max() < near and np.abs(a.max(0) - b.max(0)).max() < near
        total += len(got)
    assert total > 10000


@real
def test_real_models(files):
    for n in ("playmodel/so_dff.one", "en_pawn.one", "comobj.one"):
        got, missing = convert.models(files, n, rw.pictures(files.read("textures/obj_common.txd")))
        assert len(read_bank(got)) == sum(m.lower().endswith(".dff") for m, _ in archive.one(files.read(n)))


@real
@pytest.mark.skipif(not shutil.which("ffmpeg"), reason="ffmpeg is not there")
def test_real_music(files):
    """another decoder hears the same"""
    n = min((n for n in files.names() if n.endswith(".adx")), key=lambda n: len(files.read(n)))
    rate, got = sound.adx(files.read(n))
    raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-f", "adx", "-i", "pipe:0", "-f", "s16le", "pipe:1"], input=files.read(n), capture_output=True, check=True).stdout
    want = np.frombuffer(raw, "<i2").reshape(-1, got.shape[1]).astype(float)
    m = min(len(want), len(got))
    assert m > rate and abs(len(want) - len(got)) < 64
    assert np.abs(want[:m] - got[:m]).mean() < .02 * np.abs(want).mean()


@real
def test_real_collision(files):
    for n in files.names():
        if n.endswith(".cl"):
            p, t, normal, _ = collision.read(files.read(n))
            g = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
            g /= np.maximum(np.linalg.norm(g, axis=1), 1e-9)[:, None]
            assert (np.einsum("ij,ij->i", g, normal) > .99).mean() > .99


@real
def test_real_motions_fit(files):
    """each motion of a figure finds a model with as many bones, and begins and ends on time"""
    for who in ("so", "kn", "ta"):
        r = read_bank(convert.models(files, f"playmodel/{who}_dff.one", {})[0], True)
        bones = {m[9] for m in r["meshes"]}
        data = convert.motions(files, f"playmodel/{who}_anm.one")
        n, tracks, keys = struct.unpack_from("<3I", data, 4)
        assert n > 40
        track = np.frombuffer(data, "<u4", 2 * tracks, 16 + 48 * n).reshape(-1, 2)
        t = np.frombuffer(data, motion.KEY, keys, 16 + 48 * n + 8 * tracks)["t"].astype(int)
        assert (t[track[:, 0]] == 0).all() and (t[track[:, 0] + track[:, 1] - 1] == 65535).mean() > .99
        assert {struct.unpack_from("<24sf2I", data, 16 + 48 * i)[2] for i in range(n)} <= bones


@real
def test_real_things(files):
    """every thing of the level is there with all its numbers, and what is not shown is known"""
    key = convert.levels(files)[0]
    shared = rw.pictures(files.read("textures/obj_common.txd"))
    what, own, moves, missing, unknown = convert.things(files, key, {**shared, **rw.pictures(files.read(f"textures/{key}.txd")), **rw.pictures(files.read(objects.SHADOW))})
    n, parts, lamps, walkers, heights, sprays, springs = struct.unpack_from("<7I", what, 4)
    assert (walkers, sprays, springs) == (47, 4, 14) and len(what) == 32 + 72 * n + 92 * parts + 36 * lamps + 68 * walkers + 2 * heights + 144 * sprays + 24 * springs
    models = len(read_bank(own))
    raw = [t for i, f in objects.files(files.names(), key) for t in objects.read(files.read(f), i)]
    assert n == len(raw) > 1000 and not missing and not unknown and lamps == 16
    for i, t in enumerate(raw):
        r = struct.unpack_from("<3f3iI4B2HI32s", what, 32 + 72 * i)
        assert r[:3] == t.place and r[3:6] == t.turn and r[8] << 8 | r[9] == t.what and r[14] == t.data
        assert r[12] or t.what in objects.HIDDEN or t.flags & 4
    for i in range(parts):
        p = struct.unpack_from("<8H", what, 32 + 72 * n + 92 * i)
        assert p[2] < 2 or [int(m[0][-2:]) for m in read_bank(own)[p[0]:p[0] + p[2]]] == list(range(1, p[2] + 1))
        assert p[0] + p[2] <= models and p[1] < models and max(p[3:4 if p[7] else 5]) <= struct.unpack_from("<I", moves, 4)[0] and p[6] < lamps


@real
def test_real_team(files):
    """all three can do everything, and nothing in the file points beyond its end"""
    models, moves, data, missing, found = convert.team(files, {n: p for f in files.names() if re.fullmatch(r"(textures|playmodel)/(?!s\d\d).*\.txd", f) for n, p in rw.pictures(files.read(f)).items()})
    count = len(read_bank(models))
    colours, numbers, sprays, motions = struct.unpack_from("<4I", data, 4)
    at = 20 + 2 * (colours + colours % 2)
    assert data[:4] == b"SHP1" and (colours, numbers, motions) == (play.STEPS, 33, len(play.MOTIONS)) and set(missing) <= {"ef_solid"}
    assert len(data) == at + 3 * 132 + 144 * sprays + 8 * motions
    assert all(struct.unpack_from("<H", data, at + 396 + 144 * i)[0] < count for i in range(sprays))
    table = np.frombuffer(data, "<u2", 4 * motions, len(data) - 8 * motions).reshape(4, -1)
    assert table.max() == struct.unpack_from("<I", moves, 4)[0] and (table[:3] > 0).mean() > .9
    assert any(play.numbers(p) for p in files.programs())
    speeds = np.frombuffer(data, "<f4", 99, at).reshape(3, 33)
    assert (speeds[:, 4] > 1).all() and speeds[0, 4] >= speeds[1:, 4].max()


@real
def test_real_values(files):
    """the demo has all of them, and none is the same by chance alone: what we chose differs"""
    told, lost = rules.write(files.programs())
    got = {n: float(v) for n, v in (line.split() for line in told.decode().splitlines())}
    assert not lost and list(got) and sum(got[n] != v for n, v in rules.OWN.items()) > 80


@real
def test_real_ways(files):
    cams = ways.cameras(files.read("s01_cam.bin"))
    assert sum(not c[6] or c[6] & 1 for c in cams) == 316 and len(cams) == 373          # those of the first team, and of all
    data, note = convert.led(files, "s01")
    assert not note and data[:4] == b"SHW1" and struct.unpack_from("<3I", data, 4)[:2] == (373, 15)
    first, points, length, _ = struct.unpack_from("<2I2f", data, 16 + 373 * 132)
    assert first == 0 and points > 10 and 200 < length < 5000


@real
def test_real_sounds_of_the_team(files):
    data = sound.pick(files.read, set(files.names()))
    count, size = struct.unpack_from("<2I", data, 4)
    heads = [struct.unpack_from("<I2HB", data, 16 + 16 * i) for i in range(count)]
    assert all(500 < n <= 65534 and 4000 < rate <= 44100 and loud for _, n, rate, loud in heads[:len(sound.PICKED)])
    assert count == len(sound.PICKED) + 30 + 3 * len(sound.SAID) and not any(n for _, n, _, _ in heads[-3 * len(sound.SAID):])      # the demo has no file of voices
    assert len(data) == 16 + 16 * count + size and size < 700 << 10                 # sound memory has 2 MB


@real
def test_real_voices(files):
    teams = next(v for v in map(sound.voices, files.programs()) if v)
    numbers = teams[0]
    assert len(teams) == 4 and len(set(sum(teams, []))) == 120
    data = sound.pick(files.read, set(files.names()), spoken=numbers)
    count, size = struct.unpack_from("<2I", data, 4)
    assert all(struct.unpack_from("<I2HB", data, 16 + 16 * i)[1] > 500 for i in range(len(sound.PICKED) + 30)) and size < 1 << 20


@real
def test_real_screens(files):
    """every scene the viewer asks for is there, and nothing points beyond its end"""
    one = archive.one
    want = {"title": {"LOGO": [], "TITLE": []}, "stage": {"STAGE": ["In", "Loop", "Out"]},
            "over": {"RING": [], "ZANKI": ["Speed", "Fly", "Power"], "FCHG": ["SF", "FP", "PS"], "SFA": ["Zero", "Before", "Loop", "On"], "FLYMETER": [], "LVUP": ["Lv1", "Lv2", "Lv3"],
                     "PAUSE": ["Normal", "n01", "n02", "n03", "n04", "Normal02", "Set", "s01", "s02", "s03"], "PAUSE_TEXT": ["03", "04", "07", "08"], "RESULT": list("ABCDE")}}
    for kind, data in ("title", screens.title(files, one)), ("over", screens.over(files, one)), ("stage", screens.stage(files, one, "s01")):
        pics, scenes, labels, things, faces, corners, keys, size = struct.unpack_from("<8I", data, 4)
        at = 48 + 12 * pics
        names = [data[at + 40 * scenes + 16 * i:][:12].split(b"\0")[0].decode() for i in range(labels)]
        for i in range(scenes):
            name, first, count, thing, many, key, steps, ticks = struct.unpack_from("<12s7I", data, at + 40 * i)
            have = names[first:first + count]
            assert set(want[kind].pop(name.split(b"\0")[0].decode(), [])) <= set(have) and thing + many <= things and key + steps <= keys and ticks
        assert not want[kind]
        for i in range(faces):
            pic, n, first = struct.unpack_from("<2HI", data, at + 40 * scenes + 16 * labels + 8 * things + 8 * i)
            assert (pic < pics or pic == 0xffff) and first + n <= corners
        assert size < 3 << 20


def ninja(ticks, eye, goal, roll, angle):
    """a camera ride as in the game: four lists, then where they are"""
    lists = [struct.pack(f"<{len(k) * 4}I", *[x for t, *p in k for x in (t, *struct.unpack("<3I", struct.pack("<3f", *p)))]) for k in (eye, goal)]
    lists += [b"".join(struct.pack("<2i", *r) for r in k) for k in (roll, angle)]
    at, places = 12, []
    for x in lists:
        places.append(at)
        at += len(x)
    return struct.pack("<2I2H", at, ticks, 0x189, 4) + b"".join(lists) + struct.pack("<8I", *places, *map(len, (eye, goal, roll, angle)))


def test_camera_ride():
    line = [(t, t * .5, 3., -t) for t in range(0, 60)] + [(t, 29.5, 3., -59. + t) for t in range(60, 101)]
    ticks, (eye, goal, roll, angle) = event.ride(ninja(101, line, [(0, 1, 2, 3)], [(0, 65000), (50, 200)], [(0, 9909), (50, 9909), (100, 9909)]))
    assert ticks == 101 and len(eye) < 6 and np.allclose([np.interp(t, eye[:, 0], eye[:, 1]) for t in (10, 59, 90)], [5, 29.5, 29.5], atol=.05)
    assert goal.tolist() == [[0, 1, 2, 3]] and roll[:, 1].tolist() == [65000, 65736] and angle[:, :2].tolist() == [[0, 9909], [100, 9909]]
    good = ninja(5, [(0, 0, 0, 0)], [(0, 1, 2, 3)], [(0, 0)], [(0, 0)])
    for broken in (good[:-4], b"\xff" * 12 + good[12:]):
        with pytest.raises((ValueError, struct.error)):
            event.ride(broken)


def made_up_program(language_tables):
    """a program with the plan of the scenes, where their voices begin, and the texts"""
    base, text, out = 0x401000, {}, bytearray(64)
    def put(b):
        at = len(out)
        out.extend(b + bytes(-len(b) % 4))
        return base + at
    plans = [(t, 100 * t + n, 2 + n, n & 1) for t in range(3) for n in range(1, 7)]
    events = [e for _, e, _, _ in plans]
    for s in language_tables:
        text[s] = [(e, k, put(f"{s} {e} {k}".encode() + b"\0")) for e in [0, *events] for k in range(3)]
    put(struct.pack("<72i", *[x for r in plans for x in r]) + b"\xff" * 16)
    put(struct.pack("<38I", *[x for i, e in enumerate([0, *events]) for x in (e, 100 + 7 * i)]) + bytes(8))
    for s in language_tables:
        put(struct.pack(f"<{3 * len(text[s])}I", *[x for r in text[s] for x in r]) + b"\xff" * 8 + bytes(4))
    first = put(b"SNG_EV10.adx\0")
    put(struct.pack("<4I", 0, first, put(b"SNG_STG03.adx\0"), 0))
    pe = bytearray(0x200)
    pe[:2] = b"MZ"
    struct.pack_into("<I", pe, 60, 0x80)
    pe[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<H", pe, 0x86, 1)
    struct.pack_into("<H", pe, 0x94, 0xe0)
    struct.pack_into("<I", pe, 0x80 + 52, 0x400000)
    struct.pack_into("<4I", pe, 0x80 + 24 + 0xe0 + 8, len(out), 0x1000, len(out), 0x200)
    return bytes(pe) + bytes(out), plans


def test_scenes_in_the_program():
    program, plans = made_up_program("efgijks")
    assert event.plan(program) == plans and event.plan(b"") == [] and event.texts(b"abc") == {}
    assert event.texts(program, "g")[101, 2] == b"g 101 2" and event.texts(program, "s")[0, 0] == b"s 0 0"
    assert event.texts(made_up_program("e")[0], "g")[101, 2] == b"e 101 2"
    assert event.first_voices(program, {e for _, e, _, _ in plans})[101] == 149 and event.first_voices(program, set()) == {}
    assert event.songs(program) == [None, "sng_ev10.adx", "sng_stg03.adx"] and event.songs(b"") == []


def test_script_of_a_scene():
    d = bytearray(45444)
    struct.pack_into("<3f", d, 0, 1, 2, 3)
    struct.pack_into("<5h", d, 0x150 + 32, 0, 30, 5, 7, 90)
    struct.pack_into("<5h", d, 0x150, 1, 5, 3, 2, 0)
    struct.pack_into("<10h", d, 0x2150 + 2560 * 2, 1, 0, 4, 1, -1, 1, 0, 8, 2, 3)
    assert event.script(bytes(d)) == ((1, 2, 3), [[1, 5, 3, 2, 0], [0, 30, 5, 7, 90]], [(0, 4, 2, 1, -1), (0, 8, 2, 2, 3)])
    with pytest.raises(ValueError):
        event.script(bytes(100))
    assert event.found({"event0102_scean00.one", "event0102_scean01.one", "x/event0003_scean00.one", "event0102.txd"}) == {
        102: {0: "event0102_scean00.one", 1: "event0102_scean01.one"}, 3: {0: "x/event0003_scean00.one"}}
    assert [event._role(n) for n in ("SONIC.DFF", "E_ROUGE_HEAD.DFF", "TAILS_MABUTA01.DFF", "AMY_CHEEK.DMA", "ROCK.DFF")] == [(0, "body"), (5, "head"), (2, "lid"), (6, "cheek"), (-1, "other")]


def test_bosses_are_told():
    told = story.write([], ["s01", "s20"], set(), [0], {}, {"S20": "BS_EGGHA", "S26": "BS_KINGP"})[0].decode().split("\n")
    assert "boss S20 BS_EGGHA" in told and not any("S26" in x for x in told)          # only for levels that are there
    assert sorted(n for v in story.BOSSES.values() for n in v) == ["S20", "S23", "S26", "S27", "S28"]
