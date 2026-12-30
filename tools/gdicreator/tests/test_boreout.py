import os
import struct
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import boreout, build, games, image  # noqa: E402

OWN = {"T00.BIN", "C00.BIN", "E00.BIN", "M00.BIN", "M01.BIN", "SOUNDS.BIN", "FRONT.BIN", "CATALOG.BIN"}


def disc(folder):
    return read_iso((folder / "BoreoutDC_GDI" / "track03.iso").read_bytes(), image.GD_START)


def gamecube(path, files):
    """a small disc with these files"""
    names, entries, body, at = b"\0", [], b"", 0x4000
    folders = sorted({"/".join(n.split("/")[:k]) for n in files for k in range(1, n.count("/") + 1)})
    rows = sorted([(f, None) for f in folders] + list(files.items()), key=lambda r: r[0].split("/"))
    for i, (name, data) in enumerate(rows):
        o, names = len(names), names + name.split("/")[-1].encode() + b"\0"
        if data is None:
            end = i + 2 + sum(n.startswith(name + "/") for n, _ in rows)
            parent = next((k + 1 for k, (n, _) in enumerate(rows) if n == name.rpartition("/")[0]), 0)
            entries.append(struct.pack(">3I", 1 << 24 | o, parent, end))
        else:
            entries.append(struct.pack(">3I", o, at + len(body), len(data)))
            body += data + bytes(-len(data) % 32)
    fst = struct.pack(">3I", 1 << 24, 0, len(entries) + 1) + b"".join(entries) + names
    b = bytearray(at)
    b[:6], b[0x1C:0x20] = b"GTEST1", b"\xC2\x33\x9F\x3D"
    struct.pack_into(">II", b, 0x424, 0x2000, len(fst))
    b[0x2000:0x2000 + len(fst)] = fst
    path.write_bytes(bytes(b) + body)


def test_without_data(tmp_path):
    seen = []
    made = boreout.build("", str(tmp_path), ["cdi", "gdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert made == [str(tmp_path / "BoreoutDC_GDI" / "disc.gdi"), str(tmp_path / "BoreoutDC.cdi")]
    assert seen == sorted(seen) and seen[-1] == 1
    files = disc(tmp_path)
    assert files["CATALOG.BIN"][1][:20] == b"BDK2" + struct.pack("<4I", 1, 1, 2, 0)
    assert OWN <= set(files) and "IP.BIN" not in files
    assert sorted(os.listdir(tmp_path)) == ["BoreoutDC.cdi", "BoreoutDC_GDI"]
    with pytest.raises(build.Cancelled):
        boreout.build("", str(tmp_path), cancelled=lambda: True)


def test_program_and_data_belong_together():
    here = os.path.join(os.path.dirname(boreout.__file__), "..", "resources", "boreout")
    read = lambda n: open(os.path.join(here, n), "rb").read()
    for name in ("T00.BIN", "C00.BIN", "CATALOG.BIN"):
        assert read(name)[:4] in read("1ST_READ.BIN"), name


def test_only_our_own_data_is_shipped():
    assert set(os.listdir(boreout.FOLDER)) == OWN | {"1ST_READ.BIN", "IP.BIN"}


def test_disc_of_the_player(tmp_path, monkeypatch):
    from bdata import make
    path = tmp_path / "in" / "disc.iso"
    path.parent.mkdir()
    gamecube(path, {"readme.txt": b"x"})
    assert boreout.find(str(path)) is None and boreout.find(str(path.parent)) is None
    with pytest.raises(build.DataError):
        boreout.build(str(path), str(tmp_path / "out"))
    gamecube(path, {"Tracks/eu2/eu2.PSW": bytes(4096), "Tracks/eu2/eu21gcn.sgd": bytes(64)})
    assert games.detect(str(path)) == (boreout, str(path)) and boreout.find(str(path.parent)) == str(path)
    with pytest.raises(build.DataError):                    # nothing but names on it
        boreout.build(str(path), str(tmp_path / "out"), line=lambda s: None)
    path.write_bytes(path.read_bytes()[:0x2010])            # cut off
    assert boreout.find(str(path)) is None
    gamecube(path, {"Tracks/eu2/eu2.PSW": b""})
    seen = []
    monkeypatch.setattr(make, "make", lambda disc, say, step: seen.append(disc) or step(1) or {"CATALOG.BIN": b"theirs"})
    boreout.build(str(path.parent), str(tmp_path / "out"), ["gdi"], line=lambda s: None)
    assert seen == [str(path)] and disc(tmp_path / "out")["CATALOG.BIN"][1] == b"theirs"
