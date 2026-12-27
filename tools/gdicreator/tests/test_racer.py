import hashlib
import io
import os
import sys
import tarfile

import pytest

here = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [here, os.path.join(here, "..", "..", "..", "racer", "tests")]
from test_creator import read_iso  # noqa: E402  (also sets the path)

import sample  # noqa: E402
from creator import build, demo, games, image, racer  # noqa: E402


def test_disc(tmp_path):
    data, seen, said = sample.write(str(tmp_path / "a" / "racer0.5.0")), [], []
    assert games.detect(str(tmp_path / "a")) == (racer, data)
    out = tmp_path / "out"
    made = racer.build(str(tmp_path / "a"), str(out), ["gdi", "cdi"], None, lambda p, t: seen.append(p), said.append)
    assert [os.path.relpath(m, out) for m in made] == [os.path.join("Racer_GDI", "disc.gdi"), "Racer.cdi"]
    assert seen == sorted(seen) and seen[-1] == 1 and said == ["ring: Test Ring", "box: Box"]
    files = {n: c for n, (_, c) in read_iso((out / "Racer_GDI/track03.iso").read_bytes(), image.GD_START).items()}
    assert files["1ST_READ.BIN"] == racer._read("1ST_READ.BIN") and b"NON-COMMERCIAL" in files["LICENCE.TXT"]
    assert files["INDEX.TXT"] == b"T00 1 Test Ring\nC00 0 Box\n"
    assert sorted(os.listdir(out)) == ["Racer.cdi", "Racer_GDI"]
    with pytest.raises(build.Cancelled):
        racer.build(data, str(tmp_path / "no"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "no") == []
    with pytest.raises(build.DataError):
        racer.build(str(tmp_path / "out"), str(tmp_path / "no"))


def test_download(tmp_path, monkeypatch):
    sample.write(str(tmp_path / "in" / "racer0.5.0"))
    packed = io.BytesIO()
    with tarfile.open(fileobj=packed, mode="w:gz") as t:
        t.add(tmp_path / "in" / "racer0.5.0", "racer0.5.0")
    monkeypatch.setattr(racer, "SHA256", hashlib.sha256(packed.getvalue()).hexdigest())
    asked = []

    def download(path, progress, line, cancelled, sources, size, sha256):
        asked.append(sources)
        with open(path, "wb") as f:
            f.write(packed.getvalue())
    monkeypatch.setattr(demo, "_download", download)
    out = str(tmp_path / "out")
    with pytest.raises(build.Cancelled):
        racer.fetch(out, lambda text: False)
    assert not asked and not os.path.exists(out)        # nothing before the player agrees
    got = racer.fetch(out, lambda text: "NON-COMMERCIAL" in text)
    assert asked == [racer.SOURCES] and os.listdir(out) == ["RacerData"]
    assert racer.fetch(out, None) == got == racer.find(out)
