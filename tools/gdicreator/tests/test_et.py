import hashlib
import io
import os
import sys
import tarfile
import zipfile

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, demo, et, games, image  # noqa: E402
from etdata.simpler import corners, in_strips, simpler  # noqa: E402


def pak(folder, names, name="pak0.pk3"):
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, name)
    with zipfile.ZipFile(path, "w") as z:
        for n in names:
            z.writestr(n, b"x")
    return path


def installer(parts):
    """like the real one: a program for a shell with an archive behind it, in a ZIP"""
    packed = io.BytesIO()
    with tarfile.open(fileobj=packed, mode="w:gz") as t:
        for name, data in parts:
            i = tarfile.TarInfo("./" + name)
            i.size = len(data)
            t.addfile(i, io.BytesIO(data))
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as z:
        z.writestr("README.txt", b"read me")
        z.writestr("et.run", b"#".ljust(et.ARCHIVE, b" ") + packed.getvalue())
    return out.getvalue()


@pytest.fixture
def server(monkeypatch):
    asked = []

    def use(data):
        monkeypatch.setattr(et, "SIZE", len(data))
        monkeypatch.setattr(et, "SHA256", hashlib.sha256(data).hexdigest())

        def download(path, progress, line, cancelled, sources, size, sha256):
            asked.append(sources)
            with open(path, "wb") as f:
                f.write(data)
        monkeypatch.setattr(demo, "_download", download)
        return asked
    return use


def test_which_game(tmp_path):
    pak(tmp_path / "a" / "etmain", ["maps/oasis.bsp", "maps/fueldump.bsp"])
    pak(tmp_path / "a" / "etmain", ["maps/extra.bsp"], "mod.pk3")
    assert games.detect(str(tmp_path / "a")) == (et, str(tmp_path / "a" / "etmain"))
    assert et.list_maps(str(tmp_path / "a" / "etmain")) == ["maps/fueldump", "maps/oasis"]
    pak(tmp_path / "quake" / "baseq3", ["maps/q3dm1.bsp"])
    assert games.detect(str(tmp_path / "quake")) == (None, str(tmp_path / "quake"))
    (tmp_path / "bad").mkdir()
    (tmp_path / "bad" / "pak0.pk3").write_bytes(b"no archive")
    with pytest.raises(build.DataError):
        et.find(str(tmp_path / "bad"))


def test_disc(tmp_path):
    source, seen, said = os.path.dirname(pak(tmp_path / "a", ["maps/fueldump.bsp", "maps/oasis.bsp", "scripts/oasis.arena"])), [], []
    made = et.build(source, str(tmp_path / "out"), ["gdi"], ["maps/fueldump"], lambda p, t: seen.append(p), said.append)
    assert [os.path.relpath(m, tmp_path) for m in made] == [os.path.join("out", "EnemyTerritory_DC_GDI", "disc.gdi")]
    assert seen == sorted(seen) and seen[-1] == 1
    assert len(said) == 1 and "fueldump" in said[0]          # that is no level
    track = (tmp_path / "out/EnemyTerritory_DC_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert files["1ST_READ.BIN"]
    (tmp_path / "x.pk3").write_bytes(files["etmain/pak0.pk3"])
    assert len(files["etmain/pak0.pk3"]) % 2048 == 0         # the engine reads whole sectors
    names = zipfile.ZipFile(tmp_path / "x.pk3").namelist()
    assert "maps/fueldump.bsp" in names and "maps/oasis.bsp" not in names
    assert os.listdir(tmp_path / "out") == ["EnemyTerritory_DC_GDI"]


def test_download(tmp_path, server):
    content = [("etmain/" + p, open(pak(tmp_path / "a", ["maps/oasis.bsp"], p), "rb").read()) for p in et.PAKS]
    asked = server(installer([(et.LICENCE, b"Licence \x93A\x94"), *content, ("pb/other", b"no")]))
    out = str(tmp_path / "out")
    with pytest.raises(build.Cancelled):
        et.fetch(out, lambda text: False)
    assert et.find(out) is None
    folder = et.fetch(out, lambda text: text == "Licence “A”")          # does not download again
    assert asked == [et.SOURCES]
    assert sorted(os.listdir(folder)) == ["License.txt", *et.PAKS]
    assert open(os.path.join(folder, "pak1.pk3"), "rb").read() == content[1][1]
    assert et.fetch(out, None) == folder == et.find(out)


@pytest.mark.parametrize("parts", [
    [("etmain/" + p, b"data") for p in et.PAKS],                        # no licence to ask for
    [(et.LICENCE, b"Licence"), ("etmain/pak0.pk3", b"data")]])          # not everything
def test_unknown_installer(tmp_path, server, parts):
    server(installer(parts))
    with pytest.raises(build.DataError):
        et.fetch(str(tmp_path), lambda text: True)
    assert et.find(str(tmp_path)) is None


def test_cancel(tmp_path):
    source = os.path.dirname(pak(tmp_path / "a", ["maps/fueldump.bsp"]))
    with pytest.raises(build.Cancelled):
        et.build(source, str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []


def ball(n=12):
    a, b = np.meshgrid(np.linspace(0, np.pi, n), np.linspace(0, 2 * np.pi, 2 * n), indexing="ij")
    points = 50 * np.stack([np.sin(a) * np.cos(b), np.sin(a) * np.sin(b), np.cos(a)], -1).reshape(-1, 3)
    k = np.arange((n - 1) * 2 * n).reshape(n - 1, 2 * n)[:, :-1].reshape(-1)
    return points, np.stack([b, a], -1).reshape(-1, 2), np.concatenate([np.stack([k, k + 1, k + 2 * n], 1), np.stack([k + 1, k + 2 * n + 1, k + 2 * n], 1)])


def test_simpler_models():
    points, st, tris = ball()
    first, second = simpler(points[None], st, tris, (200, 80))
    assert 150 < len(first) <= 200 and 60 < len(second) <= 80
    assert set(second.reshape(-1).tolist()) <= set(first.reshape(-1).tolist())      # the engine draws the first points only
    for t in first, second:         # still about as large, and nothing is turned inside out
        a, b, c = points[t].transpose(1, 0, 2)
        volume = np.einsum("ij,ij->i", a, np.cross(b, c))
        assert abs(volume.sum() / 6) > .7 * 4 / 3 * np.pi * 50 ** 3
        assert min((volume > 0).mean(), (volume < 0).mean()) < .02


def test_strips():
    _, _, tris = ball()
    mixed = tris[np.random.default_rng(1).permutation(len(tris))]
    ordered = in_strips(mixed)
    assert sorted(map(tuple, ordered.tolist())) == sorted(map(tuple, tris.tolist()))
    assert corners(ordered) < 1.4 * len(tris) < 2.5 * len(tris) < corners(mixed)
