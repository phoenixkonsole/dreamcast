import io
import os
import struct
import sys
import urllib.request
import zlib

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)
from test_mohaa import cabinets, pak  # noqa: E402

from creator import build, demo, games, image, mohaa, spearhead  # noqa: E402
from mohdata import convert, installer, looks, make, pack  # noqa: E402


def program(files):
    """like the installer of the demo: a packed stream with a program, in it a cabinet with one folder"""
    whole, table = b"".join(files.values()), b""
    at = 0
    for name, content in files.items():
        table += struct.pack("<IIHHHH", len(content), at, 0, 0, 0, 0) + b"\\Disk1\\" + name.lower().encode() + b"\0"
        at += len(content)
    blocks, last = [], b""
    for i in range(0, len(whole), 32768):
        c = zlib.compressobj(wbits=-15, zdict=last) if last else zlib.compressobj(wbits=-15)
        last = whole[i:i + 32768]
        part = b"CK" + c.compress(last) + c.flush()
        blocks.append(struct.pack("<IHH", 0, len(part), len(last)) + part)
    start = 44 + len(table)
    head = b"MSCF" + struct.pack("<IIIIIBBHHHHH", 0, 0, 0, 44, 0, 3, 1, 1, len(files), 0, 0, 0) + struct.pack("<IHH", start, len(blocks), 1)
    c = zlib.compressobj(wbits=-15)
    inner = bytes(installer.CABINET) + head + table + b"".join(blocks) + b"after"
    return bytes(installer.STREAM) + c.compress(inner) + c.flush() + b"end"


PARTS = {n: (n.encode() * 3000, True) for n in (*spearhead.DATA, spearhead.LAST, "Voice.wav")}


def test_installer(tmp_path):
    noise = os.urandom(90000)
    data = program({"DATA1.HDR": b"head", "DATA1.CAB": noise + noise[:70000]})
    (tmp_path / "a.exe").write_bytes(data)
    out, seen = io.BytesIO(), []
    parts = installer.setup(str(tmp_path / "a.exe"), out, seen.append)
    assert parts.read("DATA1.HDR") == b"head" and parts.read("DATA1.CAB") == noise + noise[:70000]
    assert sum(seen) == len(data) - installer.STREAM
    for broken in (data[:-60000], bytes(200000)):
        (tmp_path / "b.exe").write_bytes(broken)
        with pytest.raises(ValueError):
            installer.setup(str(tmp_path / "b.exe"), io.BytesIO())


def test_demo(tmp_path, monkeypatch):
    source, asked = program(cabinets(PARTS)), []

    def download(path, progress, line, cancelled, sources, size, checksum, first):
        assert (sources, size, checksum, first) == (spearhead.SOURCES, spearhead.SIZE, spearhead.SHA256, spearhead.FIRST)
        with open(path, "wb") as f:
            f.write(source)
    monkeypatch.setattr(demo, "_download", download)
    with pytest.raises(build.Cancelled):
        spearhead.fetch(str(tmp_path / "out"), lambda text: asked.append(text) or False)
    assert "may not be sold" in asked[0] and not (tmp_path / "out").exists()       # nothing is downloaded before
    folder = tmp_path / "out" / "SpearheadDemo"
    assert spearhead.fetch(str(tmp_path / "out"), lambda text: True) == str(folder)
    assert sorted(os.listdir(folder)) == sorted([*spearhead.DATA, "License.txt", "sound"])
    assert sorted(os.listdir(folder / "sound")) == sorted([spearhead.LAST, "voice.wav"])
    assert (folder / "pak2.pk3").read_bytes() == PARTS["pak2.pk3"][0]
    monkeypatch.setattr(demo, "_download", None)        # not a second time
    assert spearhead.fetch(str(tmp_path / "out"), None) == str(folder)


def test_part_of_a_file(tmp_path, monkeypatch):
    """only the installer is taken out of the image of the CD, also after an interruption"""
    import hashlib
    whole, asked = os.urandom(50000), []
    want = whole[1000:41000]

    class Answer(io.BytesIO):
        status = 206

    def urlopen(request, timeout, context):
        first, last = map(int, request.get_header("Range")[6:].split("-"))
        asked.append((first, last))
        return Answer(whole[first:last + 1])
    monkeypatch.setattr(urllib.request, "urlopen", urlopen)
    path = str(tmp_path / "a.exe")
    (tmp_path / "a.exe.part").write_bytes(want[:7000])
    demo._download(path, lambda *a: None, lambda s: None, lambda: False, ("http://x/a",), 40000, hashlib.sha256(want).hexdigest(), 1000)
    assert (tmp_path / "a.exe").read_bytes() == want and asked == [(8000, 40999)]
    Answer.status = 200
    with pytest.raises(build.DataError):
        demo._download(path, lambda *a: None, lambda s: None, lambda: False, ("http://x/a",), 40000, "", 1000)


def test_which_game(tmp_path):
    names = ["maps/DM/MP_Malta_DM.bsp", "maps/obj/MP_Druckkammern_TOW.bsp"]
    found = pak(tmp_path / "demo" / "demota", names, spearhead.VERSION, "pak1.pk3")
    assert games.detect(found) == (spearhead, found) == games.detect(str(tmp_path / "demo"))
    assert games.detect(pak(tmp_path / "one", names[:1], spearhead.VERSION))[0] is None
    with pytest.raises(build.DataError):
        games.detect(pak(tmp_path / "full", [*names, "maps/e1l1.bsp"], spearhead.VERSION))
    assert mohaa.find(found) is None


def test_disc(tmp_path, monkeypatch):
    def convert(source, out, step):
        for name in make.SPEARHEAD_FILES:
            os.makedirs(os.path.dirname(os.path.join(out, name)), exist_ok=True)
            with open(os.path.join(out, name), "wb") as f:
                f.write(name.encode())
    monkeypatch.setattr(make, "main", convert)
    made = spearhead.build(str(tmp_path), str(tmp_path / "out"), ["gdi", "cdi"])
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "Spearhead.cdi"]
    track = (tmp_path / "out/Spearhead_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert files["1ST_READ.BIN"] and all(files[n].rstrip(b"\0") == n.encode() for n in make.SPEARHEAD_FILES)


def flat_map():
    """two squares side by side on one wall and one on another, seen from one leaf"""
    parts = {n: b"" for n in range(28)}
    verts, surfaces, indexes = [], b"", b""
    for n, (x, z) in enumerate(((0, 0), (64, 0), (0, 512))):
        for a, b in ((0, 0), (64, 0), (0, 64), (64, 64)):
            verts.append(np.array([x + a, b, z, (x + a) / 64, b / 64, 0, 0, 0, 0, 1], "<f4").tobytes() + b"\xff" * 4)
        surfaces += struct.pack("<12i", 0, 0, 1, 4 * n, 4, 6 * n, 6, 0, 0, 0, 0, 0).ljust(108, b"\0")
        indexes += np.array([0, 1, 2, 2, 1, 3], "<i4").tobytes()
    parts[3], parts[4], parts[5] = surfaces, b"".join(verts), indexes
    parts[7] = np.array([0, 1, 2, 1], "<i4").tobytes()
    parts[8] = np.array([0, 0, *[0] * 6, 0, 4, *[0] * 6], "<i4").tobytes()
    parts[14] = struct.pack("<6f4i", *[0] * 6, 0, 3, 0, 0) + struct.pack("<6f4i", *[0] * 6, 3, 0, 0, 0)
    return convert.assembled(b"EALA" + struct.pack("<2i", 21, 0), parts)


def test_joined():
    data = convert.joined(flat_map())
    parts = [data[at:at + size] for at, size in convert.lumps(data)]
    assert len(parts[3]) == 2 * 108 and len(parts[4]) == 10 * 44        # two corners are shared
    first, count = struct.unpack_from("<2i", parts[14], 24)
    assert (first, count) == (0, 2) and struct.unpack_from("<2i", parts[14], 64) == (0, 0)
    leaf = struct.unpack_from("<16i", parts[8])
    assert leaf[8:10] == (0, 2) and np.frombuffer(parts[7], "<i4").tolist() == [0, 1]
    points = np.frombuffer(parts[4], "<f4").reshape(-1, 11)[:, :3]
    corners = points[np.frombuffer(parts[5], "<i4")[:12]].reshape(-1, 3, 3)
    assert np.linalg.norm(np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]), axis=1).sum() / 2 == 2 * 64 * 64


def test_things_on_the_map():
    text = ('{\n"classname" "worldspawn"\n}\n{\n"classname" "light"\n"target" "a"\n}\n{\n"classname" "info_notnull"\n"targetname" "a"\n}\n'
            '{\n"classname" "info_notnull"\n"targetname" "b"\n}\n{\n"classname" "ai_german_elite_sentry"\n}\n')
    out = pack.lean_entities(text)
    assert out.count("{") == 2 and '"b"' in out and "worldspawn" in out and out.endswith("\0")


def test_end_of_the_round():
    text = "\nAxisWon:\n\tspawnset\nend\n\nDo_Axis_Colonel_End:\n\twait 8\n\tteamwin axis\nend\nother:\nend\n"
    out = make.changed("maps/obj/mp_druckkammern_tow.scr", text)
    assert "teamwin axis\nend" in out and "spawnset" not in out and "other:" in out
    assert make.changed("maps/dm/mp_malta_dm.scr", text) == text
    with pytest.raises(ValueError):
        make.changed("maps/obj/mp_druckkammern_tow.scr", "main:\nend\n")


class Pictures(dict):
    def read(self, name):
        return self[name]


class Now:
    def submit(self, function, *arguments):
        return function(*arguments)


def test_room_for_textures():
    noise = np.random.default_rng(1).integers(0, 255, (256, 256, 3), "u1")
    file = io.BytesIO()
    convert.Image.fromarray(noise).save(file, "TGA")
    files = Pictures({f"{name}.tga": file.getvalue() for name in ("near", "far", "weapon", "hidden")})
    seen = {"near": [0, 0, 0, 0, 10, 900, 0, 0, 0], "far": [0, 10, 900, 10, 0, 0, 0, 0, 0]}
    textures = convert.Textures(files, {}, Now(), 40000, seen)
    numbers = [textures.get("near"), textures.get("far"), textures.get("weapon", 128), textures.get("hidden")]
    textures.finish(lambda done, total: None)
    assert [textures.info[n][0] for n in numbers] == [256, 64, 128, 32]
    assert sum(map(len, textures.blobs)) <= 40000 + 32 * 4


@pytest.mark.parametrize("level", [level for level, _, _ in make.SPEARHEAD])
def test_looks(level):
    table = looks.read(level)
    assert len(table) > 100 and all(len(shares) == 9 for shares in table.values())
