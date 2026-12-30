"""Crazy Taxi 3: the questions before the download, and with CT3_DEMO=installer or unpacked folder a disc"""
import hashlib
import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, crazytaxi3, demo, games, image, lang  # noqa: E402

DEMO = os.environ.get("CT3_DEMO")


def test_find(tmp_path, monkeypatch):
    assert crazytaxi3.find("") is None and crazytaxi3.find(str(tmp_path)) is None
    media = tmp_path / "demo" / "media"
    media.mkdir(parents=True)
    for n in crazytaxi3.MARKS:
        (media / n).write_bytes(b"no model")
    assert games.detect(str(tmp_path / "demo")) == (crazytaxi3, str(media)) and crazytaxi3.find(str(media)) == str(media)
    with pytest.raises(build.DataError):                # files are missing
        crazytaxi3.build(str(media), str(tmp_path / "out"))
    with pytest.raises(build.DataError):
        crazytaxi3.build(str(tmp_path), str(tmp_path / "out"))
    monkeypatch.setattr(crazytaxi3, "SIZE", 5)
    (tmp_path / "other.exe").write_bytes(b"123456")
    assert crazytaxi3.find(str(tmp_path)) is None
    (tmp_path / "setup.exe").write_bytes(b"12345")      # its size, but nothing in it
    assert crazytaxi3.find(str(tmp_path)) == crazytaxi3.find(str(tmp_path / "setup.exe")) == str(tmp_path / "setup.exe")
    with pytest.raises(build.DataError):
        crazytaxi3.build(str(tmp_path / "setup.exe"), str(tmp_path / "out"), ["gdi"])


def test_download(tmp_path, monkeypatch):
    content, asked, loaded = b"installer", [], []
    monkeypatch.setattr(crazytaxi3, "SIZE", len(content))
    monkeypatch.setattr(crazytaxi3, "SHA256", hashlib.sha256(content).hexdigest())
    monkeypatch.setattr(crazytaxi3, "licence", lambda path: "SEGA")

    def download(path, progress, line, cancelled, sources, size, sha256):
        loaded.append(sources[0])
        with open(path, "wb") as f:
            f.write(content)
    monkeypatch.setattr(demo, "_download", download)
    out = str(tmp_path / "out")
    with pytest.raises(build.Cancelled):
        crazytaxi3.fetch(out, lambda text: False)
    assert not loaded and not os.path.exists(out)       # nothing before the player agrees
    with pytest.raises(build.Cancelled):                # nor anything made without the licence of Sega
        crazytaxi3.fetch(out, lambda text: asked.append(text) or text != "SEGA")
    assert loaded == [crazytaxi3.URL] and asked == [crazytaxi3.notice(), "SEGA"]
    path = crazytaxi3.fetch(out, lambda text: asked.append(text) or True)
    assert asked[2:] == ["SEGA"] and len(loaded) == 1 and crazytaxi3.fetch(out, None) == path


def test_notice():
    before = lang.current
    try:
        for code, word in (("en", "your responsibility"), ("de", "verantwortlich"), ):
            lang.use(code)
            assert word in crazytaxi3.notice()
    finally:
        lang.use(before)


@pytest.mark.skipif(not DEMO, reason="needs CT3_DEMO")
def test_disc(tmp_path):
    seen = []
    made = crazytaxi3.build(DEMO, str(tmp_path), ["gdi"], None, lambda p, t: seen.append(p))
    assert [os.path.relpath(m, tmp_path) for m in made] == [os.path.join("CrazyTaxi3Demo_GDI", "disc.gdi")]
    assert seen == sorted(seen) and seen[-1] == 1
    disc = {n.lower(): c for n, (_, c) in read_iso((tmp_path / "CrazyTaxi3Demo_GDI/track03.iso").read_bytes(), image.GD_START).items()}
    assert disc["1st_read.bin"] == crazytaxi3._read("1ST_READ.BIN") and b"Sega" in disc["notice.txt"]
    assert {"bank11.ctm", "things.cto", "fares.ctf", "music0.cta", "music1.cta", "title.cts", "world.ctc"} <= set(disc)
    assert not any(n.endswith((".exe", ".dll")) for n in disc)
