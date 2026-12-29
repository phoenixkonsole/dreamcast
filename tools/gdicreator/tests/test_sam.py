import hashlib
import io
import os
import struct
import sys
import zipfile
import zlib

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, demo, games, image, sam  # noqa: E402
from d3dc import sounds  # noqa: E402


def game(folder, names):
    os.makedirs(folder)
    with zipfile.ZipFile(os.path.join(folder, "1_00c.gro"), "w") as z:
        for n in names:
            z.writestr(n, sounds.test_wave() if n.endswith((".wav", ".mp3")) else b"Sounds/B.wav" if n.endswith(".wld") else b"x")
    return str(folder)


NAMES = ("Classes/Player.ecl", "Levels/One.wld", "Levels/Two.wld", "Sounds/A.wav", "Sounds/B.wav", "Music/M.mp3")


def test_which_game(tmp_path):
    found = game(tmp_path / "a" / "Sam", NAMES)
    assert games.detect(str(tmp_path / "a")) == (sam, found)
    assert sam.list_maps(found) == ["Levels/One", "Levels/Two"]
    (tmp_path / "doom" / "base").mkdir(parents=True)
    assert games.detect(str(tmp_path / "doom")) == (None, str(tmp_path / "doom"))
    with pytest.raises(build.DataError):
        games.detect(game(tmp_path / "b", ("Classes/Player.ecl", "Levels/LevelsMP/1_1.wld")))


def test_disc(tmp_path):
    source, seen = game(tmp_path / "a", NAMES), []
    made = sam.build(source, str(tmp_path / "out"), ["gdi"], ["Levels/Two"], lambda p, t: seen.append(p), pytest.fail)
    assert [os.path.relpath(m, tmp_path) for m in made] == [os.path.join("out", "SeriousSam_GDI", "disc.gdi")]
    assert seen == sorted(seen) and seen[-1] == 1
    track = (tmp_path / "out/SeriousSam_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert files["1ST_READ.BIN"] and files["SAM.EH"]
    z = zipfile.ZipFile(io.BytesIO(files["SAM.GRO"]))
    assert "Levels/One.wld" not in z.namelist()
    # the sound of the level lies next to it
    assert z.namelist().index("Sounds/B.wav") == z.namelist().index("Levels/Two.wld") + 1
    assert z.read("Sounds/B.wav")[:4] == b"SADP"
    music = z.getinfo("Music/M.mp3")
    name, extra = struct.unpack_from("<HH", files["SAM.GRO"], music.header_offset + 26)
    start = music.header_offset + 30 + name + extra
    assert start % 2048 == 0 and files["SAM.GRO"][start:start + 4] == b"SADS"
    assert os.listdir(tmp_path / "out") == ["SeriousSam_GDI"]


def test_cancel_and_wrong_folder(tmp_path):
    source = game(tmp_path / "a", NAMES)
    with pytest.raises(build.Cancelled):
        sam.build(source, str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []
    with pytest.raises(build.DataError):
        sam.build(source, source)


def test_base_of_an_effect(tmp_path):
    """The engine computes water from the pixels of another texture: that one must stay as it is."""
    from sedc import convert
    head = b"TVER" + struct.pack("<i", 4)
    pixels = head + b"TDAT" + struct.pack("<I5i", 0, 32, 32, 1, 0, 1) + b"FRMS" + bytes(32 * 32 * 3)
    name = b"Textures\\Base.tex"
    water = head + b"TDAT" + struct.pack("<I5i", 0, 64, 64, 1, 0, 1) + b"FXDT" + bytes(8) + \
        b"BAST" + b"DFNM" + struct.pack("<i", len(name)) + name
    folder = tmp_path / "a"
    folder.mkdir()
    with zipfile.ZipFile(folder / "1_00c.gro", "w") as z:
        z.writestr("Textures/Water.tex", water)
        z.writestr("Textures/Base.tex", pixels)
    convert.convert(str(folder), str(tmp_path / "out"), jobs=1)
    z = zipfile.ZipFile(tmp_path / "out/SAM.GRO")
    assert b"FRMS" in z.read("Textures/Base.tex") and b"DCTX" not in z.read("Textures/Base.tex")


def test_recorded_games(tmp_path):
    """The title plays them, but only those for one player and with their level on the disc."""
    from sedc import convert
    folder = tmp_path / "a"
    game(folder, NAMES)
    (folder / "Demos").mkdir()
    for name, level in (("Auto-Demo0001", b"One"), ("Auto-Demo0002", b"Two"), ("Auto-DemoMP0001", b"Two"), ("mine", b"Two")):
        (folder / "Demos" / (name + ".dem")).write_bytes(b"DEMO\0\0DFNM" + bytes(4) + b"Levels\\" + level + b".wld\0")
    convert.convert(str(folder), str(tmp_path / "out"), ["Two"], jobs=1)
    z = zipfile.ZipFile(tmp_path / "out/SAM.GRO")
    assert [n for n in z.namelist() if n.startswith("Demos/")] == ["Demos/Auto-Demo0002.dem"]


@pytest.mark.parametrize("shape", [(64, 64), (64, 128)])
def test_mipmaps(shape, monkeypatch):
    """The smallest first, and each level the picture in half the size."""
    import numpy as np
    from sedc import textures
    monkeypatch.setenv("PVRTEX_WASM", os.path.join(build.RESOURCES, "pvrtex.wasm"))
    img = np.zeros((*shape, 4), np.uint8)
    img[..., 3] = 255
    img[:shape[0] // 2, :, 0] = 255         # red above
    img[shape[0] // 2:, :, 2] = 255         # blue below
    data = textures.pack(img, "RGB565", True)
    n = max(shape)
    w, h, form, vq, mipmaps, size = struct.unpack_from("<HHBBHI", data)
    assert (w, h, form, vq, mipmaps) == (n, n, textures.FORMATS["RGB565"], 1, 1) and size == len(data) - 12
    book, at, side = np.frombuffer(data, "<u2", 1024, 12).reshape(256, 4), 12 + 2048 + 1, 1
    while side <= n // 2:
        level = np.frombuffer(data, np.uint8, side * side, at)
        if side >= 4:       # the first quarter lies above on the left, the last one below on the right
            above, below = book[level[side * side // 16]], book[level[-side * side // 16]]
            assert (above >> 11 > 24).all() and (below & 31 > 24).all(), side
        at += side * side
        side *= 2
    assert len(data) - at < 32


def cabinet(files):
    """MSZIP: each block of 32 KB goes on from the one before"""
    whole, names, blocks, last = b"".join(files.values()), b"", [], None
    position = 0
    for name, data in files.items():
        names += struct.pack("<IIHHHH", len(data), position, 0, 0, 0, 0) + name.encode() + b"\0"
        position += len(data)
    for i in range(0, len(whole), 32768):
        block = whole[i:i + 32768]
        z = zlib.compressobj(9, zlib.DEFLATED, -15, zdict=last) if last else zlib.compressobj(9, zlib.DEFLATED, -15)
        packed = b"CK" + z.compress(block) + z.flush()
        blocks.append(struct.pack("<IHH", 0, len(packed), len(block)) + packed)
        last = block
    data = 44 + len(names)
    return struct.pack("<4sIIIIIBBHHHHH", b"MSCF", 0, data + sum(map(len, blocks)), 0, 44, 0, 3, 1, 1, len(files), 0, 0, 0) \
        + struct.pack("<IHH", data, len(blocks), 1) + names + b"".join(blocks)


def test_demo(tmp_path, monkeypatch):
    game(tmp_path / "a", NAMES)
    gro = (tmp_path / "a/1_00c.gro").read_bytes()
    level = os.urandom(20000) * 5       # over several blocks, repeats from the block before
    whole = b"MZ program" + cabinet({
        "\\Disk1\\1_00c_demo.gro": gro, "\\Disk1\\Setup.exe": b"no", "\\Disk1\\Levels\\KarnakDemo.wld": level,
        "\\Disk1\\Demos\\..\\..\\..\\evil": b"no", "\\Disk1\\Locales\\deu\\T.gro": b"no", "\\Disk1\\Data\\Empty": b"",
        "\\Disk1\\Demos\\Auto-Demo0001.dem": b"recorded"})
    monkeypatch.setattr(sam, "DEMO_CABINET", 10)
    monkeypatch.setattr(sam, "DEMO_SHA256", hashlib.sha256(whole).hexdigest())
    asked, answer = [], [whole]

    def download(path, progress, line, cancelled, sources, size, sha256):
        asked.append(sha256)
        with open(path, "wb") as f:
            f.write(answer[0])
    monkeypatch.setattr(demo, "_download", download)
    folder = str(tmp_path / "new")
    with pytest.raises(build.Cancelled):
        sam.fetch(folder, lambda text: False)
    assert not asked and not os.path.exists(folder)         # the licence counts from the download on
    answer[0] = whole[:-40]                                 # nothing half unpacked stays
    with pytest.raises(build.DataError):
        sam.fetch(folder, lambda text: True)
    assert os.listdir(folder) == [sam.DEMO]
    answer[0], texts = whole, []
    data = sam.fetch(folder, lambda text: texts.append(text) or True)
    assert "LIMITED USE SOFTWARE LICENSE AGREEMENT" in texts[0]
    assert os.listdir(folder) == [sam.DEMO_FOLDER] and sam.find(folder) == data
    got = {os.path.relpath(os.path.join(r, n), data).replace(os.sep, "/") for r, _, ns in os.walk(data) for n in ns}
    assert got == {"1_00c_demo.gro", "Levels/KarnakDemo.wld", "Data/Empty", "Demos/Auto-Demo0001.dem", "License.txt"}
    with open(os.path.join(data, "Levels", "KarnakDemo.wld"), "rb") as f:
        assert f.read() == level
    assert sam.fetch(folder, pytest.fail) == data and len(asked) == 2      # already there
    os.remove(os.path.join(data, "1_00c_demo.gro"))
    with pytest.raises(build.DataError):
        sam.fetch(folder, pytest.fail)
