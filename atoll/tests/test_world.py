"""python -m pytest atoll/tests; CRY_LEVELS=folder checks the levels of a game you have as well"""
import os
import struct
import sys
import zipfile

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
from atoll import cry, world  # noqa: E402


def terrain(units=128, unit=2, table=4, version=22, side=None):
    """a small level as the engine writes it, made from a formula"""
    per, sector = units // table, units * unit // table
    side = side or per + 1
    out = b"".join(struct.pack("<I", n) + bytes(n * each) for n, each in ((3, 332), (2, 260), (1, 260)))
    depth, errors = table.bit_length() - 1, bytes(4 * (per.bit_length() - 1))

    def node(x, y, size, level):
        leaf = level == depth
        b = struct.pack("<I6fB2f2I", 5, x, y, 0, x + size, y + size, 9, 0, 10. if leaf else 0, .5 if leaf else 0, side if leaf else 0, 2)
        if leaf:
            at = np.arange(side) * sector // (side - 1) // unit
            b += np.array([[x // unit + i + 3 * (y // unit + j) for j in at] for i in at], "<u2").tobytes()
        b += errors + b"\1\2"
        if not leaf:
            for i in range(4):
                b += node(x + (i & 1) * size // 2, y + (i >> 1) * size // 2, size // 2, level + 1)
        return b
    out += node(0, 0, units * unit, 0)
    return struct.pack("<6i2f", version, 32 + len(out), units, unit, sector, table, 1 / 64, 20.) + out


@pytest.mark.parametrize("side", (33, 17, 2))
def test_reads_what_the_engine_writes(side):
    land, unit, sea = cry.read_terrain(terrain(side=side))
    y, x = np.mgrid[0:129, 0:129]
    assert (unit, sea) == (2, 20) and np.allclose(land, 10 + .5 * (x + 3 * y))


def test_damaged_files(tmp_path):
    good = terrain()
    with pytest.raises(cry.FormatError, match="version 23"):
        cry.read_terrain(terrain(version=23))
    for n in (0, 20, 40, 900, 5000, len(good) - 1500):
        with pytest.raises(cry.FormatError):
            cry.read_terrain(good[:n])
    rng = np.random.default_rng(1)
    for _ in range(300):                                    # whatever happens, no other error
        b = bytearray(good)
        for i in rng.integers(0, 2400, 6):
            b[i] = rng.integers(256)
        try:
            cry.read_terrain(bytes(b))
        except cry.FormatError:
            pass
    (tmp_path / "level.pak").write_bytes(b"PK\3\4 nothing")
    with pytest.raises(cry.FormatError):
        cry.read_level(str(tmp_path / "level.pak"))


def test_finds_levels(tmp_path):
    folder = tmp_path / "Game" / "Levels" / "Somewhere"
    folder.mkdir(parents=True)
    with zipfile.ZipFile(folder / "Level.pak", "w") as z:
        z.writestr("Terrain\\heightmap.dat", terrain())
    (name, path), = cry.find(str(tmp_path))
    assert name == "Somewhere" and cry.read_level(path)[1] == 2


def check(b):
    magic, n, cell, scale, sea, masts, machines = struct.unpack_from("<4sI3f2I", b)
    low, x, z = struct.unpack_from("<3f", b, 52)
    assert magic == b"ATL1" and masts == world.MASTS and 5 <= machines <= 48
    at = 64
    p = [(x, z)] + [struct.unpack_from("<2f", b, at + 8 * i) for i in range(masts)]
    at += 8 * masts + 16 * machines
    h = np.frombuffer(b, "<u2", (n + 1) ** 2, at).reshape(n + 1, n + 1) * scale + low
    assert at + 2 * (n + 1) ** 2 == len(b)
    for x, z in p:                                          # nobody starts in the sea
        assert h[int(z / cell), int(x / cell)] > 0
    d = [np.hypot(a[0] - b[0], a[1] - b[1]) for i, a in enumerate(p) for b in p[:i]]
    assert min(d) > 30
    return h


def test_own_island():
    h, cell = world.own()
    land = check(world.pack("Atoll Nord", h, cell)) > 0
    assert .1 < land.mean() < .5 and not land[0].any() and not land[:, -1].any()


def test_steep_on_all_sides():
    h = np.full((9, 9), 5, np.float32)
    h[4, 4] = 25
    slope = world._walk(h, 4.)[1]
    assert slope[4, 4] == slope[3, 4] == slope[5, 4] == slope[4, 3] == slope[4, 5] == 5 and slope[3, 3] == 0


def test_sea_only():
    with pytest.raises(world.NoLand):
        world.pack("Sea", np.full((129, 129), -5, np.float32), 4.)


@pytest.mark.skipif("CRY_LEVELS" not in os.environ, reason="CRY_LEVELS: folder with levels")
def test_real_levels():
    levels = cry.find(os.environ["CRY_LEVELS"])
    assert levels
    for name, path in levels:
        land, unit, sea = cry.read_level(path)
        raw = os.path.join(os.path.dirname(path), "raw.u16")   # the heights as the editor keeps them, if you have them
        if os.path.exists(raw):
            r = np.fromfile(raw, "<u2").reshape(len(land) - 1, -1).T / 64
            off = np.abs(land[:-1, :-1] - r)
            print(name, "median error", np.median(off), "mean", off.mean(), "above 5 m:", (off > 5).mean())
            # the engine thins out sectors itself, most of all at cliffs, so the mean is not nothing
            assert np.median(off) < .03 and off.mean() < .2 and (off > 5).mean() < .003
        check(world.pack(name, *(lambda h, c: (h[::-1] - sea, c))(*world.fit(land, unit))))
