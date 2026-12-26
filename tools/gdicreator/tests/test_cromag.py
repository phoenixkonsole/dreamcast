import io
import os
import struct
import sys
import tarfile

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, cromag, games, image  # noqa: E402
from creator.build import RESOURCES  # noqa: E402

os.environ["PVRTEX_WASM"] = os.path.join(RESOURCES, "pvrtex.wasm")
os.environ["ADPCM_WASM"] = os.path.join(RESOURCES, "adpcm.wasm")


def game(path):
    for name, content in cromag.example().items():
        p = path / "Data" / name
        p.parent.mkdir(parents=True, exist_ok=True)
        if isinstance(content, bytes):
            p.write_bytes(content)
        else:
            content.save(p)
    return str(path)


def unpack(pack):
    assert pack[:4] == b"CMRP"
    entries = [struct.unpack_from("<48sII", pack, 8 + 56 * i) for i in range(struct.unpack_from("<I", pack, 4)[0])]
    assert all(at % 2048 == 0 for _, at, _ in entries)
    return {name.rstrip(b"\0").decode(): pack[at:at + size] for name, at, size in entries}


@pytest.fixture
def disc(tmp_path):
    source, seen = game(tmp_path / "a"), []
    assert games.detect(source) == (cromag, str(tmp_path / "a" / "Data"))
    made = cromag.build(source, str(tmp_path / "out"), progress=lambda p, t: seen.append(p), line=pytest.fail)
    assert [os.path.relpath(m, tmp_path / "out") for m in made] == [os.path.join("CroMagRally_GDI", "disc.gdi"), "CroMagRally.cdi"]
    assert sorted(os.listdir(tmp_path / "out")) == ["CroMagRally.cdi", "CroMagRally_GDI"]
    assert seen == sorted(seen) and seen[-1] == 1
    track = (tmp_path / "out/CroMagRally_GDI/track03.iso").read_bytes()
    return {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}


def test_disc(disc):
    assert disc["1ST_READ.BIN"] == cromag._read("1ST_READ.BIN")
    assert b"Pangea Software" in disc["LICENSE.TXT"] and b"Iliyas Jorio" in disc["LICENSE.TXT"]
    files = unpack(disc["CMR.PAK"])
    assert set(files) == set(cromag.example())
    magic, rate, samples, first, last = struct.unpack_from("<4s4I", files["Audio/Main/Engine.aiff"])
    assert (magic, rate, samples, first, last) == (b"CMSN", 22050, 320, 0, 320)
    magic, rate, size = struct.unpack_from("<4sII", files["Audio/ThemeSong.aiff"])
    assert (magic, rate, size) == (b"CMMU", 44100, 4096) and len(files["Audio/ThemeSong.aiff"]) == 2048 + size
    n, = struct.unpack_from(">I", files["Terrain/StoneAge_Desert.ter"])
    second = files["Terrain/StoneAge_Desert.ter"][n + 4:]
    assert struct.unpack_from(">I", second)[0] == len(second) - 4
    assert struct.unpack_from("<4s4H", second, 4) == (b"CMTX", 128, 128, 128, 128)
    # one colour: the picture is full with it
    assert np.frombuffer(second[36:44], "<u2").tolist() == [0xf81f] * 4
    assert files["Sprites/wallfont.png"][20] == 2


def test_strips():
    grid = [(y * 9 + x, y * 9 + x + 1, y * 9 + x + 9) for y in range(8) for x in range(8)]
    grid += [(y * 9 + x + 1, y * 9 + x + 10, y * 9 + x + 9) for y in range(8) for x in range(8)]
    out = [tuple(t) for t in cromag._strips(np.array(grid)).tolist()]

    def turned(t):
        k = t.index(min(t))
        return t[k:] + t[:k]
    assert sorted(map(turned, out)) == sorted(map(turned, grid))
    joined = sum(b[:2] in ((a[2], a[1]), (a[0], a[2])) for a, b in zip(out, out[1:]))
    assert joined > 90


def test_damaged(tmp_path):
    source = game(tmp_path / "a")
    model = tmp_path / "a/Data/Models/global.bg3d"
    model.write_bytes(model.read_bytes()[:900])
    with pytest.raises(build.DataError, match="Models/global.bg3d"):
        cromag.build(source, str(tmp_path / "out"))
    assert os.listdir(tmp_path / "out") == []
    with pytest.raises(build.DataError):
        cromag.build(str(tmp_path), str(tmp_path / "out"))
    with pytest.raises(build.DataError):
        cromag.build(source, str(tmp_path / "a/Data/out"))
    with pytest.raises(build.Cancelled):
        cromag.build(source, str(tmp_path / "no"), cancelled=lambda: True)


def test_download(tmp_path, monkeypatch):
    game(tmp_path / "CroMagRally-1")
    (tmp_path / "CroMagRally-1/LICENSE.md").write_text("the licence")
    (tmp_path / "CroMagRally-1/build.py").write_text("no data")
    whole = io.BytesIO()
    with tarfile.open(fileobj=whole, mode="w:gz") as tar:
        tar.add(tmp_path / "CroMagRally-1", "CroMagRally-1")
        evil = tarfile.TarInfo("CroMagRally-1/Data/../../../evil")
        tar.addfile(evil)
    monkeypatch.setattr(cromag.urllib.request, "urlopen", lambda *a, **k: io.BytesIO(whole.getvalue()))
    out = tmp_path / "out"
    with pytest.raises(build.DataError, match="checksum"):
        cromag.fetch(str(out), lambda text: True)
    monkeypatch.setattr(cromag, "DIGEST", cromag._digest(str(tmp_path / "CroMagRally-1/Data")))
    with pytest.raises(build.Cancelled):
        cromag.fetch(str(out), lambda text: False)
    assert os.listdir(out) == []
    asked = []
    found = cromag.fetch(str(out), lambda text: asked.append(text) or True)
    assert asked == ["the licence"] and found == str(out / "CroMagRally/Data")
    assert sorted(os.listdir(out / "CroMagRally")) == ["Data", "LICENSE.md"] and not (tmp_path / "evil").exists()
    monkeypatch.setattr(cromag.urllib.request, "urlopen", None)
    assert cromag.fetch(str(out), None) == found
