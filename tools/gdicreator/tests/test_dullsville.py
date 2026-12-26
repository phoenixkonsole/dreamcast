"""The discs of Dullsville Drift.

New files for resources/dullsville/ after a change of the game: "make" in dullsville/, then copy
1ST_READ.BIN and data/{TEX,SFX,MUS??}.BIN from build/dullsville/. IP.BIN stays.
"""
import os
import struct
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, dullsville, image  # noqa: E402


def test_discs(tmp_path):
    seen = []
    made = dullsville.build("", str(tmp_path), ["gdi", "cdi", "tracks"], progress=lambda p, t: seen.append(p))
    assert [os.path.relpath(m, tmp_path) for m in made] == [
        os.path.join("DullsvilleDrift_GDI", "disc.gdi"), "DullsvilleDrift.cdi", "DullsvilleDrift_audio.raw", "DullsvilleDrift_data.iso"]
    assert seen == sorted(seen) and seen[-1] == 1
    assert os.path.getsize(made[1]) < 700 << 20             # fits on a CD-R
    track = (tmp_path / "DullsvilleDrift_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert track[:16] == b"SEGA SEGAKATANA " and track[0x80:0x100].strip() == b"DULLSVILLE"
    assert set(dullsville.FILES) | {"1ST_READ.BIN"} <= set(files)
    for name in ("1ST_READ.BIN", *dullsville.FILES):
        assert files[name] == dullsville._read(name)


def test_songs():
    """the head of every song tells its real length"""
    for name in dullsville.FILES[2:]:
        song = dullsville._read(name)
        magic, rate, size, chunks = struct.unpack("<4sIII", song[:16])
        assert magic == b"DDM1" and 8000 <= rate <= 44100 and len(song) == 32768 + size and chunks == -(-size // 32768)


def test_cancel(tmp_path):
    with pytest.raises(build.Cancelled):
        dullsville.build("", str(tmp_path), cancelled=lambda: True)
