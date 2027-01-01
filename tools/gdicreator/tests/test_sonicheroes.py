"""Sonic Heroes: what is taken for the game, the questions before the download, and with HEROES=demo (.zip, .exe or folder) a disc"""
import hashlib
import os
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, demo, games, image, lang, sonicheroes  # noqa: E402

DEMO = os.environ.get("HEROES")
AGREEMENT = "PLEASE READ THE FOLLOWING END USER LICENSE AGREEMENT \r\n(c) Sega, Attn. Legal Department."


def installer(path):
    path.write_bytes(b"MZ" + bytes(600) + AGREEMENT.encode("utf-16-le") + bytes(90))
    return path.stat().st_size


def test_find(tmp_path, monkeypatch):
    assert sonicheroes.find("") is None and sonicheroes.find(str(tmp_path)) is None
    game = tmp_path / "games" / "SONICHEROES"
    (game / "dvdroot").mkdir(parents=True)
    assert sonicheroes.find(str(game)) is None
    for n in ("s01.one", "s03.one"):
        (game / "dvdroot" / n).write_bytes(b"no level")
    for place in (game, tmp_path / "games"):            # the folder, or the one around it
        assert games.detect(str(place)) == (sonicheroes, str(game))
    assert sonicheroes.list_maps(str(game)) == ["s01", "s03"]
    with pytest.raises(build.DataError, match="s02"):
        sonicheroes.build(str(game), str(tmp_path / "out"), ["gdi"], ["s01", "S02"])
    with pytest.raises(build.DataError):                # files are missing
        sonicheroes.build(str(game), str(tmp_path / "out"), ["gdi"])
    assert os.listdir(tmp_path / "out") == []           # nothing stays behind


def test_find_demo(tmp_path, monkeypatch):
    (tmp_path / "dvdroot.dat").write_bytes(b"something else" * 9)
    assert sonicheroes.find(str(tmp_path)) is None
    (tmp_path / "dvdroot.dat").write_bytes(sonicheroes.MAGIC)
    assert sonicheroes.find(str(tmp_path)) == str(tmp_path) and sonicheroes.list_maps(str(tmp_path)) == []
    os.remove(tmp_path / "dvdroot.dat")
    (tmp_path / "other.exe").write_bytes(b"MZ other")
    assert sonicheroes.find(str(tmp_path)) is None
    monkeypatch.setattr(sonicheroes, "PROGRAM_SIZE", installer(tmp_path / "setup.exe"))
    assert sonicheroes.find(str(tmp_path)) == sonicheroes.find(str(tmp_path / "setup.exe")) == str(tmp_path / "setup.exe")
    with pytest.raises(build.DataError):                # its size, but nothing in it
        sonicheroes.build(str(tmp_path / "setup.exe"), str(tmp_path / "out"), ["gdi"])
    with pytest.raises(build.DataError):
        sonicheroes.build(str(tmp_path / "other.exe"), str(tmp_path / "out"), ["gdi"])


def test_download(tmp_path, monkeypatch):
    monkeypatch.setattr(sonicheroes, "PROGRAM_SIZE", installer(tmp_path / "demo.exe"))
    with zipfile.ZipFile(tmp_path / "demo.zip", "w") as z:
        z.write(tmp_path / "demo.exe", sonicheroes.PROGRAM)
    content, asked, loaded = (tmp_path / "demo.zip").read_bytes(), [], []
    monkeypatch.setattr(sonicheroes, "SIZE", len(content))
    monkeypatch.setattr(sonicheroes, "SHA256", hashlib.sha256(content).hexdigest())

    def download(path, progress, line, cancelled, sources, size, sha256):
        loaded.append(sources[0])
        with open(path, "wb") as f:
            f.write(content)
    monkeypatch.setattr(demo, "_download", download)
    out, sega = str(tmp_path / "out"), AGREEMENT.replace("\r\n", "\n")
    with pytest.raises(build.Cancelled):
        sonicheroes.fetch(out, lambda text: False)
    assert not loaded and not os.path.exists(out)       # nothing before the player agrees
    with pytest.raises(build.Cancelled):                # nor anything made without the licence of Sega
        sonicheroes.fetch(out, lambda text: asked.append(text) or text != sega)
    assert loaded == [sonicheroes.URL] and asked == [sonicheroes.notice(), sega]
    path = sonicheroes.fetch(out, lambda text: asked.append(text) or True)
    assert asked[2:] == [sega] and len(loaded) == 1 and sonicheroes.fetch(out, None) == path == sonicheroes.find(os.path.dirname(path))


def test_notice():
    before = lang.current
    try:
        for code, word in (("en", "your responsibility"), ("de", "verantwortlich")):
            lang.use(code)
            assert word in sonicheroes.notice()
    finally:
        lang.use(before)


def test_one_program():
    """the prebuilt program takes everything that the converter writes values for"""
    program = sonicheroes._read("1ST_READ.BIN")
    assert all(n in program for n in (b"RULES.TXT", b"GAME.TXT", b"TITLE.SHD"))
    assert b"PLAY.TXT" not in program                   # not the one for tests


@pytest.mark.skipif(not DEMO, reason="needs HEROES")
@pytest.mark.parametrize("code", ("en", "de"))
def test_disc(tmp_path, code):
    seen, before = [], lang.current
    try:
        lang.use(code)
        made = sonicheroes.build(DEMO, str(tmp_path), ["gdi", "cdi"], None, lambda p, t: seen.append(p))
    finally:
        lang.use(before)
    assert sorted(os.listdir(tmp_path)) == ["SonicHeroes.cdi", "SonicHeroes_GDI"]
    assert [os.path.relpath(m, tmp_path) for m in made] == [os.path.join("SonicHeroes_GDI", "disc.gdi"), "SonicHeroes.cdi"]
    assert seen == sorted(seen) and seen[-1] == 1
    disc = {n.lower(): c for n, (_, c) in read_iso((tmp_path / "SonicHeroes_GDI/track03.iso").read_bytes(), image.GD_START).items()}
    assert disc["1st_read.bin"] == sonicheroes._read("1ST_READ.BIN") and b"Sega" in disc["notice.txt"]
    assert {"s01.shm", "s01.shb", "s01.shc", "s01.sho", "team.shm", "team.shn", "title.shd", "play.shd", "game.txt", "rules.txt"} <= set(disc)
    assert not any(n.endswith((".exe", ".dll")) for n in disc)
