"""PureReality: what it refuses, and with PUREREALITY_GAME=.pak or folder a disc"""
import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, lang, purereality  # noqa: E402

GAME = os.environ.get("PUREREALITY_GAME")


def test_find(tmp_path):
    assert purereality.find("") is None and purereality.find(str(tmp_path)) is None
    with pytest.raises(build.DataError):
        purereality.build(str(tmp_path), str(tmp_path / "out"))
    paks = tmp_path / "Mine" / "Content" / "Paks"
    paks.mkdir(parents=True)
    (paks / "Mine.pak").write_bytes(bytes(300) + purereality._choose().MAGIC + bytes(40))      # nothing in it
    assert games.detect(str(tmp_path)) == (purereality, str(tmp_path))
    assert purereality.list_maps(str(tmp_path)) == []
    with pytest.raises(build.DataError):
        purereality.build(str(tmp_path), str(tmp_path / "out"))


def test_encrypted(tmp_path, monkeypatch):
    c = purereality._choose()

    def closed(path):
        raise c.Encrypted("the list of files is encrypted")
    monkeypatch.setattr(c, "data_of", lambda path: [path])
    monkeypatch.setattr(c, "source", closed)
    before = lang.current
    try:
        lang.use("de")
        with pytest.raises(build.DataError, match="verschlüsselt"):
            purereality.build(str(tmp_path), str(tmp_path / "out"))
    finally:
        lang.use(before)


def test_notice():
    before = lang.current
    try:
        for code, word in (("en", "your responsibility"), ("de", "verantwortlich")):
            lang.use(code)
            assert word in " ".join(purereality.notice().replace("That is your responsibility", "your responsibility").split())
    finally:
        lang.use(before)


@pytest.mark.skipif(not GAME, reason="needs PUREREALITY_GAME")
def test_disc(tmp_path):
    seen = []
    levels = purereality.list_maps(GAME)
    with pytest.raises(build.DataError):
        purereality.build(GAME, str(tmp_path), ["gdi"], ["a", "b"])
    made = purereality.build(GAME, str(tmp_path), ["gdi"], levels[:1], lambda p, t: seen.append(p), lambda s: None)
    assert len(made) == 1 and seen == sorted(seen) and seen[-1] == 1
    disc = {n.lower(): c for n, (_, c) in read_iso(open(os.path.join(os.path.dirname(made[0]), "track03.iso"), "rb").read(), image.GD_START).items()}
    assert disc["1st_read.bin"] == purereality._read("1ST_READ.BIN") and disc["scene.prs"][:4] == b"PRS3"
    assert {"world.prb", "tag.prm", "nacht.prm", "kampf.prm", "notice.txt"} <= set(disc)
    with pytest.raises(build.Cancelled):
        purereality.build(GAME, str(tmp_path), ["gdi"], levels[:1], line=lambda s: None, cancelled=lambda: True)


def test_too_little_memory(tmp_path, monkeypatch):
    """It says so before it begins, and a level that is too large does not end in a crash"""
    monkeypatch.setattr(purereality, "find", lambda path: path)
    monkeypatch.setattr(purereality, "free_memory", lambda: int(1e9))
    with pytest.raises(purereality.DataError, match="1.0 GB"):
        purereality.build("game", str(tmp_path))

    class Full:
        Encrypted, Nothing, PakError = (type(n, (Exception,), {}) for n in ("Encrypted", "Nothing", "PakError"))

        def make(*_):
            raise MemoryError
    monkeypatch.setattr(purereality, "_choose", lambda: Full)
    with pytest.raises(purereality.DataError):
        purereality._convert(None, None, None)


def test_free_memory():
    free = purereality.free_memory()
    assert free is None or 1e7 < free < 1e14
