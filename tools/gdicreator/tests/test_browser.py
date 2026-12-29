import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import browser, build, image, lang  # noqa: E402


@pytest.fixture(autouse=True)
def language():
    before = lang.current
    yield
    lang.use(before)


@pytest.mark.parametrize("code", ["de", "en"])
def test_disc(tmp_path, code):
    lang.use(code)          # the browser has both languages, no matter which one the creator uses
    seen = []
    made = browser.build(str(tmp_path), ["gdi", "cdi", "tracks"], progress=lambda p, t: seen.append(p))
    assert [os.path.relpath(m, tmp_path) for m in made] == [
        os.path.join("Browser_GDI", "disc.gdi"), "Browser.cdi", "Browser_audio.raw", "Browser_data.iso"]
    assert seen == sorted(seen) and seen[-1] == 1
    track = (tmp_path / "Browser_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    boot = open(os.path.join(browser.FOLDER, "1ST_READ.BIN"), "rb").read()
    assert files["1ST_READ.BIN"] == boot and track[:16] == b"SEGA SEGAKATANA "
    assert b"BROWSER_DC" in track[16 * 2048:17 * 2048]
    assert b"Start page" in files["res/start.en.html"] and b"Startseite" in files["res/start.de.html"]
    assert files["res/Messages"] != files["res/Messages.de"] and "res/german" not in files
    assert files["res/ca.pem"].count(b"BEGIN CERT") == files["res/ca.pem"].count(b"END CERT") > 50
    assert 4 <= files["res/ca-google.pem"].count(b"BEGIN CERT") < 20
    choices = dict(line.split(":", 1) for line in files["res/Choices"].decode().splitlines())
    assert choices["homepage_url"] == browser.START and choices["ca_bundle"] == "/cd/res/ca.pem"
    assert "res/report" not in files        # no log and no measurements on the discs of the player
    assert b"game data" not in (tmp_path / "Browser_GDI/track01.iso").read_bytes()


def test_homepage():
    assert browser.address(" example.com/a ") == "http://example.com/a"
    assert browser.address("https://example.com") == "https://example.com"
    assert b"homepage_url:http://example.com\n" in browser.disc_files("example.com")["res/Choices"]
    for bad in ("ftp://a.b", "http://a b", "http://a\nca_bundle:x"):
        with pytest.raises(build.DataError):
            browser.address(bad)


def test_cancel(tmp_path):
    with pytest.raises(build.Cancelled):
        browser.build(str(tmp_path), cancelled=lambda: True)
