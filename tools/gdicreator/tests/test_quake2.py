"""Quake II and Kingpin: the demos, and discs from small games that are made here"""
import hashlib
import io
import os
import struct
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, demo, games, image, kingpin, quake2, selftest  # noqa: E402

BOTH = pytest.mark.parametrize("game", (quake2, kingpin), ids=lambda g: g.KEY)


def pak(folder, names):
    selftest.quake_pak(str(folder), names)
    return str(folder)


@BOTH
def test_which_game(tmp_path, game):
    folder = pak(tmp_path / "a" / "data", {game.ONE: b"x"})
    assert games.detect(str(tmp_path / "a")) == (game, folder)
    assert games.detect(os.path.join(folder, "pak0.pak")) == (game, folder)
    pak(tmp_path / "quake", {"maps/e1m1.bsp": b"x"})
    assert games.detect(str(tmp_path / "quake")) == (None, str(tmp_path / "quake"))
    pak(tmp_path / "full", {game.ONE: b"x", game.FULL: b"x"})
    with pytest.raises(build.DataError):
        games.detect(str(tmp_path / "full"))
    (tmp_path / "broken").mkdir()
    (tmp_path / "broken" / "pak0.pak").write_bytes(b"PACK")
    assert games.detect(str(tmp_path / "broken"))[0] is None


@BOTH
def test_disc(tmp_path, game):
    source, seen = pak(tmp_path / "a", selftest.quake_files()), []
    made = game.build(source, str(tmp_path / "out"), ["gdi"], None, lambda p, t: seen.append(p), pytest.fail)
    assert [os.path.relpath(m, tmp_path) for m in made] == [os.path.join("out", game.TARGET + "_GDI", "disc.gdi"), os.path.join("out", game.TARGET + "_PC")]
    assert seen == sorted(seen) and seen[-1] == 1
    track = (tmp_path / "out" / (game.TARGET + "_GDI") / "track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert files["1ST_READ.BIN"]
    data = files["data.q2d"]
    magic, count = struct.unpack_from("<4si", data)
    entries = {n: data[at * 2048:at * 2048 + size] for n, at, size in struct.iter_unpack("<3I", data[2048:2048 + count * 12])}
    from q2data.convert import fnv
    assert magic == b"Q2D1" and len(entries[fnv("palette.bin")]) == 768
    assert entries[fnv("sound/test.wav")][:4] == b"RTSD" and fnv("pics/test.rtx") in entries
    assert entries[fnv("default.cfg")] == b"// nothing\n"
    assert sorted(os.listdir(tmp_path / "out")) == [game.TARGET + "_GDI", game.TARGET + "_PC"]
    folder = tmp_path / "out" / (game.TARGET + "_PC")
    assert sorted(os.listdir(folder)) == sorted(["GPL-2.txt", "GPL-3.txt", "README.txt", "SDL2.dll", "SDL2.txt", "data.q2d", "online.txt", game.KEY + ".exe", game.KEY + ".x86_64"])
    assert (folder / "data.q2d").read_bytes() == data
    assert (folder / "online.txt").read_bytes() == files["online.txt"]
    assert (folder / (game.KEY + ".exe")).read_bytes()[:2] == b"MZ" and os.access(folder / (game.KEY + ".x86_64"), os.X_OK)


def test_own_meeting_point(tmp_path):
    (tmp_path / "out").mkdir()
    (tmp_path / "out" / "online.txt").write_bytes(b"meet games.example.org\n")
    quake2.build(pak(tmp_path / "a", selftest.quake_files()), str(tmp_path / "out"), ["gdi"])
    track = (tmp_path / "out" / "Quake2_GDI" / "track03.iso").read_bytes()
    for content in ({n: c for n, (_, c) in read_iso(track, image.GD_START).items()}["online.txt"],
                    (tmp_path / "out" / "Quake2_PC" / "online.txt").read_bytes()):
        assert content == b"meet games.example.org\n"


@BOTH
def test_demo(tmp_path, monkeypatch, game):
    """a program with a .zip behind it; what is a program in it stays out"""
    out, inside = io.BytesIO(), game.INSIDE
    out.write(b"MZ" + bytes(98))
    pak(tmp_path / "a", {game.ONE: b"x"})
    archive = (tmp_path / "a" / "pak0.pak").read_bytes()
    with zipfile.ZipFile(out, "a") as z:
        z.writestr(game.LICENCE, ("before it\r\n" if game.FROM else "") + game.FROM + " the terms\r\n")
        for name, content in (("pak0.pak", archive), ("Players/a.txt", b"a"), ("gamex86.dll", b"no"), ("../bad.txt", b"no")):
            z.writestr(inside.title() + name, content)
        z.writestr("other/b.txt", b"no")
    data, asked = out.getvalue(), []
    monkeypatch.setattr(game, "SIZE", len(data))
    monkeypatch.setattr(game, "SHA256", hashlib.sha256(data).hexdigest())

    def download(path, progress, line, cancelled, sources, size, sha256):
        asked.append(sources)
        with open(path, "wb") as f:
            f.write(data)
    monkeypatch.setattr(demo, "_download", download)
    target = str(tmp_path / "out")
    with pytest.raises(build.Cancelled):
        game.fetch(target, lambda text: False)
    folder = game.fetch(target, lambda text: text.strip() == (game.FROM + " the terms").strip())    # does not download again
    assert asked == [game.SOURCES]
    assert sorted(os.path.relpath(os.path.join(r, n), folder) for r, _, names in os.walk(folder) for n in names) \
        == sorted(["License.txt", "pak0.pak", os.path.join("players", "a.txt")])
    assert (tmp_path / "out" / game.DATA / "pak0.pak").read_bytes() == archive
    assert game.fetch(target, None) == folder == game.find(target)


@BOTH
def test_broken_and_cancel(tmp_path, game):
    with pytest.raises(build.DataError):            # without its colours
        game.build(pak(tmp_path / "b", {"default.cfg": b"x"}), str(tmp_path / "out"))
    with pytest.raises(build.Cancelled):
        game.build(pak(tmp_path / "a", selftest.quake_files()), str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []
