import hashlib
import io
import os
import struct
import sys
import zipfile
import zlib

import numpy as np
import pytest
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, demo, games, image, ja, jk2  # noqa: E402
from d3dc import sounds  # noqa: E402
from jkdata import convert, installer, models, textures  # noqa: E402

LICENCE = b"Licence \x93A\x94\r\n" * 9


def pak(folder, names):
    os.makedirs(folder)
    path = os.path.join(folder, "assets0.pk3")
    with zipfile.ZipFile(path, "w") as z:
        for n in names:
            z.writestr(n, sounds.test_wave() if n.endswith((".wav", ".mp3")) else b"x")
    return path


def cabinet(files):
    """like the real ones: a program with a cabinet, whose blocks need the block before"""
    data, blocks, last = b"".join(files.values()), b"", b""
    parts = [data[i:i + 32768] for i in range(0, len(data), 32768)]
    for part in parts:
        c = zlib.compressobj(wbits=-15, zdict=last) if last else zlib.compressobj(wbits=-15)
        packed, last = b"CK" + c.compress(part) + c.flush(), part
        blocks += struct.pack("<IHH", 0, len(packed), len(part)) + packed
    names, at = b"", 0
    for name, content in files.items():
        names += struct.pack("<IIHHHH", len(content), at, 0, 0, 0, 0) + name.encode() + b"\0"
        at += len(content)
    head = struct.pack("<4sIIIIIBBHHHHH", b"MSCF", 0, 0, 0, 44, 0, 3, 1, 1, len(files), 0, 0, 0)
    return b"MZ" + b"MSCF\0\0\0\0" + bytes(90) + head + struct.pack("<IHH", 44 + len(names), len(parts), 1) + names + blocks


def shield(files):
    """data1.hdr, data2.cab"""
    folders = sorted({os.path.dirname(n) for n in files})
    texts, body, rows = b"\0", bytes(512), []

    def text(s):
        nonlocal texts
        texts += s.encode() + b"\0"
        return len(texts) - len(s) - 1
    base = 4 * len(folders)
    places = [text(f.replace("/", "\\")) for f in folders]
    for name, content in files.items():
        packed = b""
        for i in range(0, len(content), 32768):
            c = zlib.compressobj(wbits=-15)
            part = c.compress(content[i:i + 32768]) + c.flush()
            packed += struct.pack("<H", len(part)) + part
        rows.append((len(content), len(packed), len(body), hashlib.md5(content).digest(), text(os.path.basename(name)), folders.index(os.path.dirname(name))))
        body += packed
    second = base + len(texts)
    table = b"".join(struct.pack("<I", base + p) for p in places) + texts
    for size, packed, offset, md5, name, folder in rows:
        table += (struct.pack("<HIIIIII16s", 4, size, 0, packed, 0, offset, 0, md5).ljust(58, b"\0") + struct.pack("<IH", base + name, folder)).ljust(85, b"\0") + struct.pack("<H", 2)
    head = struct.pack("<4sIII", b"ISc(", 0x100600c, 0, 512).ljust(512, b"\0")
    head += (bytes(12) + struct.pack("<I", 64) + bytes(12) + struct.pack("<I8xII", len(folders), len(files), second)).ljust(64, b"\0")
    return head + table, body


def test_which_game(tmp_path):
    pak(tmp_path / "a" / "GameData" / "demo", ["maps/demo.bsp"])
    assert games.detect(str(tmp_path / "a")) == (jk2, str(tmp_path / "a" / "GameData" / "demo"))
    pak(tmp_path / "b", ["maps/t1_sour.bsp", "maps/t3_rift.bsp"])
    assert games.detect(str(tmp_path / "b")) == (ja, str(tmp_path / "b"))
    pak(tmp_path / "c", ["maps/yavin1.bsp", "maps/t1_sour.bsp"])
    with pytest.raises(build.DataError):
        games.detect(str(tmp_path / "c"))
    pak(tmp_path / "d", ["maps/ffa_bespin.bsp"])
    assert games.detect(str(tmp_path / "d"))[0] is None


@pytest.mark.parametrize("game", [jk2, ja])
def test_disc(tmp_path, game, monkeypatch):
    monkeypatch.setenv("ADPCM_WASM", os.path.join(build.RESOURCES, "adpcm.wasm"))
    source = os.path.dirname(pak(tmp_path / "a", ["ext_data/test.txt", "sound/a.wav", "music/b.mp3"]))
    seen = []
    made = game.build(source, str(tmp_path / "out"), ["gdi"], None, lambda p, t: seen.append(p), pytest.fail)
    folder = game.GAME.short + "_GDI"
    assert [os.path.relpath(m, tmp_path) for m in made] == [os.path.join("out", folder, "disc.gdi")]
    assert seen == sorted(seen) and seen[-1] == 1
    files = {n: c for n, (_, c) in read_iso((tmp_path / "out" / folder / "track03.iso").read_bytes(), image.GD_START).items()}
    assert files["1ST_READ.BIN"] and files["demo/music/b.sad"][:4] == b"SADS"
    assert files["demo/sound.bnk"][:8] == b"JKSB\1\0\0\0"
    assert len(files["demo/assets0.pk3"]) % 2048 == 0       # the engine reads whole sectors
    assert "ext_data/test.txt" in zipfile.ZipFile(io.BytesIO(files["demo/assets0.pk3"])).namelist()
    assert os.listdir(tmp_path / "out") == [folder]


@pytest.mark.parametrize("game", [jk2, ja])
def test_demo(tmp_path, monkeypatch, game):
    noise = np.random.default_rng(1).bytes(70000)
    names = ["maps/demo.bsp", "maps/t1_sour.bsp"][game is ja]
    archive = open(pak(tmp_path / "a", [names]), "rb").read()
    files = {game.GAME.licence: LICENCE, "x/noise": noise, game.GAME.pak: archive}
    if game is ja:
        head, body = shield(files)
        files = {"Disk1\\data1.hdr": head, "Disk1\\data1.cab": b"ISc(", "Disk1\\data2.cab": body}
    data = cabinet(files)
    monkeypatch.setattr(game.GAME, "size", len(data))
    monkeypatch.setattr(game.GAME, "sha256", hashlib.sha256(data).hexdigest())
    asked = []

    def download(path, progress, line, cancelled, sources, size, sha256):
        asked.append(sources)
        with open(path, "wb") as f:
            f.write(data)
    monkeypatch.setattr(demo, "_download", download)
    out = str(tmp_path / "out")
    with pytest.raises(build.Cancelled):
        game.fetch(out, lambda text: False)
    folder = game.fetch(out, lambda text: text == "Licence “A”\n" * 9)      # does not download again
    assert len(asked) == 1 and sorted(os.listdir(folder)) == ["License.txt", "assets0.pk3"]
    assert open(os.path.join(folder, "assets0.pk3"), "rb").read() == archive
    assert game.fetch(out, None) == folder == game.find(out)


def test_damaged_cabinet():
    data = cabinet({"a": bytes(50000), "b": b"x" * 40000})
    out = io.BytesIO()
    installer.Cabinet(io.BytesIO(data)).extract({"b": out})
    assert out.getvalue() == b"x" * 40000
    with pytest.raises((ValueError, struct.error, zlib.error)):
        installer.Cabinet(io.BytesIO(data[:-20])).extract({"b": io.BytesIO()})
    with pytest.raises(ValueError):
        installer.Cabinet(io.BytesIO(b"MZ" + bytes(1000)))


def test_coarser():
    """a bent sheet: fewer triangles, the corners at the seam stay"""
    n = 12
    x, y = np.meshgrid(np.arange(n), np.arange(n))
    xyz = np.stack([x.ravel(), y.ravel(), np.sin(x.ravel() / 4)], 1).astype(float)
    a = (np.arange(n - 1)[:, None] * n + np.arange(n - 1)).ravel()
    tris = np.concatenate([np.stack([a, a + 1, a + n], 1), np.stack([a + 1, a + n + 1, a + n], 1)])
    seam = x.ravel() == 0
    few = models.coarser(xyz, xyz[:, :2] / n, [(0,)] * n * n, tris, seam, 60)
    assert len(few) <= 80 and set(np.flatnonzero(seam)) <= set(few.ravel())
    a, b = xyz[few[:, 1], :2] - xyz[few[:, 0], :2], xyz[few[:, 2], :2] - xyz[few[:, 0], :2]
    area = np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]).sum() / 2
    assert area == pytest.approx((n - 1) ** 2, rel=.02)


def sheet(n):
    """a flat sheet of n x n places with a hill in the middle: places, triangles"""
    x, y = np.meshgrid(np.arange(n), np.arange(n))
    x, y = x.ravel() * 4., y.ravel() * 4.
    c = (n - 1) * 2
    a = (np.arange(n - 1)[:, None] * n + np.arange(n - 1)).ravel()
    return (np.stack([x, y, 12 * np.exp(-((x - c) ** 2 + (y - c) ** 2) / 60)], 1),
            np.concatenate([np.stack([a, a + 1, a + n], 1), np.stack([a + 1, a + n + 1, a + n], 1)]))


def test_thing():
    """a thing with triangles that nobody misses: its header, its indexes and those of the coarser levels fit"""
    xyz, tris = sheet(14)
    n = len(xyz)
    body = [bytes(68), tris.astype("<i4").tobytes(), (xyz[:, :2] / 60).astype("<f4").tobytes(),
            np.concatenate([np.round(xyz * 64), np.zeros((n, 1))], 1).astype("<i2").tobytes()]
    at = [108 + sum(map(len, body[:k])) for k in range(5)]
    surface = struct.pack("<4s64s10i", b"IDP3", b"sheet", 0, 1, 1, n, len(tris), at[1], at[0], at[2], at[3], at[4]) + b"".join(body)
    head = struct.pack("<4si64s9i", b"IDP3", 15, b"sheet", 0, 1, 0, 1, 0, 108, 108, 108, 108 + len(surface))
    data = models.thing("models/map_objects/sheet.md3", head + surface)[0][1]
    s = struct.unpack_from("<4s64s10i", data, 108)
    count, few = s[5], s[6]
    index = np.frombuffer(data, "<u2", few * 3, 108 + s[7])
    assert 0 < few < len(tris) and index.max() < count and s[7] + 6 * few <= s[9]
    place = [x for x in struct.unpack_from("<2i", s[1], 56) if x]
    assert place
    for x in place:
        _, back, used, size, off = struct.unpack_from("<4if", data, 108 + x)
        assert back == x and size < 3 * few and off > 0
        assert np.frombuffer(data, "<u2", size, 108 + x + 20).max() < used <= count


def test_figure():
    """a weapon with one surface that gets simpler and one that does not: every level finds its corners"""
    xyz, tris = sheet(12)
    surfaces, at = [], 0
    for k, (p, t) in enumerate(((xyz, tris), (xyz[[0, 1, 12]], np.array([[0, 1, 2]])))):
        v = np.zeros(len(p), np.dtype([("n", "<f4", 3), ("xyz", "<f4", 3), ("bones", "<u4"), ("w", "u1", 4)]))
        v["xyz"], v["n"][:, 2] = p, 1
        t, st = t.astype("<i4").tobytes(), (p[:, :2] / 48).astype("<f4").tobytes()
        end = 40 + len(t) + v.nbytes + len(st) + 4
        surfaces.append(struct.pack("<10i", 0, k, 0, len(p), 40 + len(t), len(t) // 12, 40, 1, end - 4, end) + t + v.tobytes() + st + bytes(4))
    lod = struct.pack("<3i", 12 + sum(map(len, surfaces)), 8, 8 + len(surfaces[0])) + b"".join(surfaces)
    head = struct.pack("<4si64s64s7i", b"2LGM", 6, b"w", b"w", 0, 1, 1, 164, 2, 164, 164 + len(lod))
    data = models.figure("models/weapons2/w/w.glm", head + lod)[0][1]
    lods, at, _, _, end = struct.unpack_from("<5i", data, 144)
    assert lods == 3 and end == len(data)
    counts = []
    for _ in range(lods):
        row = []
        for k in range(2):
            q = at + 4 + struct.unpack_from("<i", data, at + 4 + 4 * k)[0]
            s = struct.unpack_from("<10i", data, q)
            assert s[1] == k and q + s[2] == 0 and q + s[4] + 20 * s[3] <= len(data)
            assert np.frombuffer(data, "<u2", 3 * s[5], q + s[6]).max() < s[3]
            row.append(s[5])
        counts.append(row)
        at += struct.unpack_from("<i", data, at)[0]
    assert at == end and counts[0][0] > counts[1][0] >= counts[2][0] and [c[1] for c in counts] == [1, 1, 1]


def test_hand_of_a_dressed_figure():
    """clothes that are not worn are left out, but not what the light saber hangs on"""
    names, surfaces, tree = ("coat", "hat", "*r_hand"), [], b""
    p = np.array([[0, 0, 0], [8, 0, 0], [0, 8, 0]], "f4")
    for k, n in enumerate(names):
        v = np.zeros(3, np.dtype([("n", "<f4", 3), ("xyz", "<f4", 3), ("bones", "<u4"), ("w", "u1", 4)]))
        v["xyz"], v["n"][:, 2] = p, 1
        body = struct.pack("<3i", 0, 1, 2) + v.tobytes() + bytes(24) + bytes(4)
        surfaces.append(struct.pack("<10i", 0, k, 0, 3, 52, 1, 40, 1, 36 + len(body), 40 + len(body)) + body)
        tree += n.encode().ljust(64, b"\0") + struct.pack("<I", 0) + bytes(64) + struct.pack("<3i", 0, -1, 0)
    size = len(surfaces[0])
    lod = struct.pack("<4i", 16 + 3 * size, *(12 + k * size for k in range(3))) + b"".join(surfaces)
    head = struct.pack("<4si64s64s7i", b"2LGM", 6, b"f", b"f", 0, 1, 1, 164 + len(tree), 3, 164, 164 + len(tree) + len(lod))
    data = models.figure("models/players/f/model.glm", head + tree + lod, {"coat"})[0][1]
    at = struct.unpack_from("<i", data, 148)[0]
    rows = [struct.unpack_from("<10i", data, at + 4 + struct.unpack_from("<i", data, at + 4 + 4 * k)[0]) for k in range(3)]
    assert [(s[3], s[5]) for s in rows] == [(3, 1), (0, 0), (3, 1)]


def test_alpha_nobody_announced():
    """a .tga with alpha whose end says there is none"""
    pixels = np.zeros((16, 16, 4), "u1")
    pixels[4:12, 4:12, 3] = 255
    tga = struct.pack("<3B5x4H2B", 0, 0, 2, 0, 0, 16, 16, 32, 0) + pixels.tobytes()
    tga += struct.pack("<H", 495) + bytes(493) + struct.pack("<2I", len(tga), 0) + b"TRUEVISION-XFILE.\0"
    p = np.frombuffer(textures.texture(tga, 16), "<u2", 256, struct.calcsize("<4sHHHHBBBB"))
    assert (p == 0).sum() == 192


def test_colors_without_alpha(tmp_path):
    """a skin whose alpha only says where the color of the player goes keeps its colors, a grating is cut out;
    the fog of a level stays"""
    p = np.zeros((200, 200, 4), "u1")
    p[..., :3] = 200, 150, 100
    f = io.BytesIO()
    Image.fromarray(p).save(f, "png")
    head = struct.calcsize("<4sHHHHBBBB")
    r = [np.frombuffer(textures.texture(f.getvalue(), 128, solid), "<u2", 4, head) for solid in (False, True)]
    assert not r[0].any() and (r[1] >> 10 & 31 > 20).all()
    path = tmp_path / "a.pk3"
    level = bytearray(8 + 18 * 8)
    struct.pack_into("<2i", level, 8 + 8 * 12, len(level), 72)
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("shaders/a.shader", """skin
{
{
map skin
}
{
map skin
blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
}
}
grate
{
{
map grate.tga
alphaFunc GE128
}
}""")
        z.writestr("maps/a.bsp", bytes(level) + b"textures/fogs/Blue".ljust(72, b"\0"))
    with zipfile.ZipFile(path) as z:
        assert convert.cut_out(z) == {"grate"}
        assert "textures/fogs/blue" in convert.walls(z)


def test_cancel(tmp_path):
    source = os.path.dirname(pak(tmp_path / "a", ["ui/test.txt"]))
    with pytest.raises(build.Cancelled):
        jk2.build(source, str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []
