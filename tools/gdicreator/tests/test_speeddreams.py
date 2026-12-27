import hashlib
import io
import os
import tarfile

import pytest
from test_creator import read_iso  # also sets the path

from creator import build, demo, games, image, speeddreams

NEEDED = ("data/tracks/circuit/espie/espie.xml", "data/data/sound/engine-1.wav", "data/cars/models/sc-boxer-96/sc-boxer-96.xml", "data/drivers/usr_sc/usr_sc.xml")


def archive(path, names):
    with tarfile.open(path, "w:xz") as t:
        for n in names:
            m = tarfile.TarInfo(n)
            m.size = 4
            t.addfile(m, io.BytesIO(b"test"))
    return os.path.getsize(path), hashlib.sha256(path.read_bytes()).hexdigest()


def sample(path):
    for n in NEEDED:
        (path / n).parent.mkdir(parents=True, exist_ok=True)
        (path / n).write_bytes(b"test")
    return str(path)


def test_disc(tmp_path, monkeypatch):
    from sddata import convert
    data, seen, roots = sample(tmp_path / "a" / "speed-dreams-src-base-2.3.0-r8786"), [], []
    (tmp_path / "a" / "speed-dreams-src-hq-cars-and-tracks-2.3.0-r8786" / "data" / "tracks").mkdir(parents=True)
    assert games.detect(str(tmp_path / "a")) == (speeddreams, data)
    assert speeddreams.find(os.path.join(data, "data")) == data and speeddreams.find(str(tmp_path)) is None

    def work(folders, out, step):
        roots.extend(folders)
        with open(os.path.join(out, "BASE.BIN"), "wb") as f:
            f.write(b"DCB1")
        step(1, 1)
        return ["BASE.BIN"]
    monkeypatch.setattr(convert, "convert", work)
    out = tmp_path / "out"
    made = speeddreams.build(str(tmp_path / "a"), str(out), ["gdi", "cdi"], None, lambda p, t: seen.append(p))
    assert [os.path.relpath(m, out) for m in made] == [os.path.join("SpeedDreams_GDI", "disc.gdi"), "SpeedDreams.cdi"]
    assert len(roots) == 2 and seen == sorted(seen) and seen[-1] == 1
    files = {n: c for n, (_, c) in read_iso((out / "SpeedDreams_GDI/track03.iso").read_bytes(), image.GD_START).items()}
    assert files["1ST_READ.BIN"] == speeddreams._read("1ST_READ.BIN") and files["BASE.BIN"] == b"DCB1" and b"Free Art" in files["LICENCE.TXT"]
    assert sorted(os.listdir(out)) == ["SpeedDreams.cdi", "SpeedDreams_GDI"]
    with pytest.raises(build.Cancelled):
        speeddreams.build(data, str(tmp_path / "no"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "no") == []
    with pytest.raises(build.DataError):
        speeddreams.build(str(out), str(tmp_path / "no"))


def test_download(tmp_path, monkeypatch):
    size, checksum = archive(tmp_path / "base", [*NEEDED, "src/main.cpp", "data/cars/models/xx-other/a.xml"])
    size2, checksum2 = archive(tmp_path / "hq", ["data/tracks/road/auriac/auriac.xml", "../data/tracks/outside.xml"])
    monkeypatch.setattr(speeddreams, "ARCHIVES", (("base", size, checksum), ("hq", size2, checksum2)))
    asked, seen = [], []

    def download(path, progress, line, cancelled, sources, size, sha256):
        asked.append(sources[0])
        progress(1, "")
        with open(path, "wb") as f:
            f.write((tmp_path / os.path.basename(path)).read_bytes())
    monkeypatch.setattr(demo, "_download", download)
    out = str(tmp_path / "out")
    with pytest.raises(build.Cancelled):
        speeddreams.fetch(out, lambda text: False)
    assert not asked and not os.path.exists(out)            # nothing before the player agrees
    got = speeddreams.fetch(out, lambda text: "GNU General" in text, lambda part, text: seen.append(part))
    assert asked == [speeddreams.PLACE + "base", speeddreams.PLACE + "hq"] and os.listdir(out) == ["SpeedDreamsData"] and seen == sorted(seen)
    found = sorted(os.path.relpath(os.path.join(r, f), got).replace(os.sep, "/") for r, _, fs in os.walk(got) for f in fs)
    assert found == sorted([*NEEDED, "data/tracks/road/auriac/auriac.xml"])
    assert speeddreams.fetch(out, None) == got == speeddreams.find(out)
    with pytest.raises(build.DataError):                    # a damaged archive leaves nothing behind
        monkeypatch.setattr(demo, "_download", lambda path, *a: open(path, "wb").close())
        speeddreams.fetch(str(tmp_path / "bad"), lambda text: True)
    assert not os.path.exists(tmp_path / "bad" / "SpeedDreamsData")
