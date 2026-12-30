"""python -m pytest sonicheroes/tests; with HEROES=installer of the demo or folder of the game also against the real files"""
import io
import os
import shutil
import struct
import subprocess
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools"))
import convert as _  # noqa: E402,F401  (sets the path)
from shdata import archive, bank, collision, convert, rw, sound  # noqa: E402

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


def read_bank(data):
    """[(name, part, triangles)], read as bank.py says"""
    np_, nm, nb, nt, nv, ni, size = struct.unpack_from("<7I", data, 4)
    at = 32 + 12 * np_
    meshes = [struct.unpack_from("<24s4f4I", data, at + 56 * i) for i in range(nm)]
    at += 56 * nm
    blocks = [struct.unpack_from("<5f2I2H", data, at + 32 * i) for i in range(nb)]
    at += 32 * nb
    batches = [struct.unpack_from("<HBBIHH", data, at + 12 * i) for i in range(nt)]
    at += 12 * nt
    v = np.frombuffer(data, "<i2", nv * 6, at).reshape(-1, 6)
    index = np.frombuffer(data, "<u2", ni, at + 12 * nv)
    end = at + 12 * nv + 2 * ni
    assert len(data) == end + -end % 32 + size
    for i in range(np_):
        place, w, h, _, _ = struct.unpack_from("<I4H", data, 32 + 12 * i)
        assert place % 32 == 0 and place < size and w == h and w in (8, 16, 32, 64, 128, 256)
    out = []
    for name, _, _, _, _, first, count, area, _ in meshes:
        tris = []
        for x, y, z, _, scale, corner, batch, corners, n in blocks[first:first + count]:
            assert corners <= 32767
            for pic, kind, _, start, length, _ in batches[batch:batch + n]:
                assert (pic == 0xffff or pic < np_) and kind < 4 and length > 2
                row = []
                for k in index[start:start + length]:
                    assert k & 0x7fff < corners
                    row.append(corner + int(k & 0x7fff))
                    if len(row) > 2:
                        tris.append(v[row[-3:], :3] * scale + (x, y, z))
                    if k & 0x8000:
                        row = []
                assert not row
        out.append((name.split(b"\0")[0].decode(), area, tris))
    return out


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
    (n, rate, got), = sound.sounds(data)
    assert (n, rate) == (9, 22050) and (got == s).all()
    out = sound.pack(data)
    assert struct.unpack_from("<2I4H", out, 16) == (0, 4000, 22050, 4, 9, 0)
    with pytest.raises(ValueError):
        sound.sounds(data[:-1])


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
