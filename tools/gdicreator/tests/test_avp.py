"""Aliens versus Predator: discs from small demos that are made here"""
import hashlib
import os
import struct
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import avp, build, demo, games, image  # noqa: E402
from avpdata import convert  # noqa: E402


def rim(w, h):
    """a picture as the demo has it: IFF with 8 bits for a dot, not packed"""
    def chunk(name, data):
        return name + struct.pack(">I", len(data)) + data + b"\0" * (len(data) & 1)
    head = struct.pack(">2H2h4BH2B2h", w, h, 0, 0, 8, 0, 0, 0, 0, 1, 1, w, h)
    palette = bytes(v for i in range(256) for v in (i, 255 - i, i // 2))
    rows = b"".join(bytes((x * 9 + y * 5) % 256 for x in range(w)) for y in range(h))
    planes = b"".join(bytes(sum((row[x + b] >> p & 1) << (7 - b) for b in range(8)) for x in range(0, w, 8))
                      for y in range(h) for row in [rows[y * w:y * w + w]] for p in range(8))
    body = chunk(b"BMHD", head) + chunk(b"CMAP", palette) + chunk(b"BODY", planes)
    return b"FORM" + struct.pack(">I", len(body) + 4) + b"ILBM" + body


def files(game):
    rif = b"REBINFF2" + struct.pack("<I", 12)
    folder, text, level = {"marine": ("fastfile", "MENGLISH.txt", "Invasion.RIF"), "alien": ("alienfastfile", "AENGLISH.txt", "Invasion_A.RIF"),
                           "predator": ("fastfile", "ENGLISH.txt", "Invasion_P.RIF")}[game]
    return {"avp_rifs/" + level: rif, folder + "/Tex1.FFL": convert.write_ffl({"graphics\\" + n + ".RIM": rim(32, 64) for n in
            ("wall", "Menus\\IntroFont", "Common\\Cloudy")}),
            folder + "/ffinfo.txt": b"1\r\n", text: b'"Text"\r\n' * sum(many for many, _ in convert.TEXTS[game]) + b"@", "AvP_Demo.exe": b"MZ"}


def write(folder, game):
    for name, data in files(game).items():
        path = os.path.join(folder, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)


def pack(path, game, inside=""):
    with zipfile.ZipFile(path, "w") as z:
        for name, data in files(game).items():
            z.writestr(inside + name, data)


def test_disc(tmp_path):
    source, out, seen = tmp_path / "in", tmp_path / "out", []
    write(str(source / "Marine Demo"), "marine")
    pack(str(source / "alien.zip"), "alien", "Alien/")
    write(str(source / "Predator"), "predator")
    (source / "other.zip").write_bytes(b"no archive")
    assert games.detect(str(source)) == (avp, str(source))
    made = avp.build(str(source), str(out), ["gdi", "cdi"], None, lambda p, t: seen.append(p))
    assert [os.path.relpath(m, out) for m in made] == [os.path.join("AliensVersusPredator_GDI", "disc.gdi"), "AliensVersusPredator.cdi"]
    assert seen == sorted(seen) and seen[-1] == 1
    disc = {n.lower(): c for n, (_, c) in read_iso((out / "AliensVersusPredator_GDI/track03.iso").read_bytes(), image.GD_START).items()}
    assert disc["1st_read.bin"] == disc["marine.bin"] == avp._read("MARINE.BIN") and disc["alien.bin"] == avp._read("ALIEN.BIN")
    assert disc["predator.bin"] == avp._read("PREDATOR.BIN") and {"predator/fastfile/tex1.ffl", "predator/english.txt"} <= set(disc)
    assert b"Rebellion" in disc["licence.txt"]
    assert {"marine/fastfile/tex1.ffl", "alien/alienfastfile/tex1.ffl", "marine/avp_rifs/invasion.rif", "marine/menglish.txt"} <= set(disc)
    assert not any(n.endswith(".exe") for n in disc)
    pictures = {n.lower(): v for n, v in convert.read_ffl(disc["marine/fastfile/tex1.ffl"]).items()}
    assert {"graphics\\wall.rim", "graphics\\common\\aa_font.rim"} <= set(pictures)
    assert len({v[:4] for v in pictures.values()}) == 1 and pictures["graphics\\wall.rim"][:4] != b"FORM"


def test_one_demo_and_wrong_ones(tmp_path):
    write(str(tmp_path / "alien"), "alien")
    assert list(avp.demos(str(tmp_path / "alien"))) == ["alien"]
    avp.build(str(tmp_path / "alien"), str(tmp_path / "out"), ["gdi"])
    disc = {n.lower(): c for n, (_, c) in read_iso((tmp_path / "out/AliensVersusPredator_GDI/track03.iso").read_bytes(), image.GD_START).items()}
    assert disc["1st_read.bin"] == avp._read("ALIEN.BIN") and "marine.bin" not in disc and "predator.bin" not in disc
    with pytest.raises(build.Cancelled):
        avp.build(str(tmp_path / "alien"), str(tmp_path / "no"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "no") == []
    os.mkdir(tmp_path / "empty")
    assert avp.find(str(tmp_path / "empty")) is None
    with pytest.raises(build.DataError):
        avp.build(str(tmp_path / "empty"), str(tmp_path / "no"))
    write(str(tmp_path / "full"), "marine")
    (tmp_path / "full/avp_rifs/temple.rif").write_bytes(b"")
    with pytest.raises(build.DataError, match="full version|Vollversion"):
        avp.find(str(tmp_path / "full"))
    write(str(tmp_path / "bad"), "marine")
    (tmp_path / "bad/fastfile/Tex1.FFL").write_bytes(b"RFFL" + b"\xff" * 40)
    with pytest.raises(build.DataError):
        avp.build(str(tmp_path / "bad"), str(tmp_path / "no"))


def test_download(tmp_path, monkeypatch):
    made = []
    for i, game in enumerate(("marine", "alien")):
        pack(str(tmp_path / game), game)
        data = (tmp_path / game).read_bytes()
        made.append((*avp.DEMOS[i][:2], len(data), hashlib.sha256(data).hexdigest()))
    monkeypatch.setattr(avp, "DEMOS", tuple(made))
    asked, pieces, magazine = [], [], b""       # the files of the Predator demo, each at a sector of the disc
    for name, data in files("predator").items():
        pieces.append(((len(magazine) // 2048, 7), len(data), hashlib.sha256(data).hexdigest(), ((name, 0, len(data)),)))
        magazine += data + bytes(-len(data) % 2048)
    monkeypatch.setattr(avp, "PIECES", tuple(pieces))

    def download(path, progress, line, cancelled, sources, size, sha256, first=0):
        progress(.5, "half")
        if sources[0] in avp.DISCS:
            assert first % 2048 == 0
            if sources[0] == avp.DISCS[0] and first == 0:
                raise build.DataError("not there")          # then the other one is asked
            with open(path, "wb") as f:
                f.write(magazine[first:first + size] if first != 7 * 2048 else magazine[:size])
            return
        asked.append(sources[0])
        with open(path, "wb") as f:
            f.write((tmp_path / ("marine" if "Marine" in path else "alien")).read_bytes())
    monkeypatch.setattr(demo, "_download", download)
    out, seen = str(tmp_path / "out"), []
    with pytest.raises(build.Cancelled):
        avp.fetch(out, lambda text: False)
    assert not asked and not os.path.exists(out)        # nothing before the player agrees
    got = avp.fetch(out, lambda text: "commercial purposes" in text, lambda p, t: seen.append(p))
    assert asked == [d[1] for d in made] and seen == sorted(seen) and set(avp.demos(got)) == {"marine", "alien", "predator"}
    assert sorted(os.listdir(got)) == sorted([made[0][0], made[1][0], avp.PREDATOR])        # and no pieces
    assert avp.fetch(out, None) == got
