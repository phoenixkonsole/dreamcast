"""the GDI images as they are made for players: 1.2 GB each, so all looks are at two of them"""
import os
import struct
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from creator import image  # noqa: E402
from test_creator import GdData, files, read_iso  # noqa: E402

BOOT = b"boot" * 999
IP = b"SEGA SEGAKATANA SEGA ENTERPRISES2BF2 CD-ROM1/1  JUE     E000F10 ".ljust(32768, b"\0")
SYNC = b"\0" + b"\xff" * 10 + b"\0"


def make(folder, music=()):
    seen = []
    old, image.COMPACT = image.COMPACT, False
    try:
        path = image.write_gdi(str(folder), files(), BOOT, IP, lambda done, whole: seen.append((done, whole)), music=music)
    finally:
        image.COMPACT = old
    assert all(a[0] <= b[0] for a, b in zip(seen, seen[1:])) and seen[-1][0] == pytest.approx(seen[-1][1], rel=.01)
    lines = [line.split() for line in open(path).read().splitlines()]
    assert lines[0] == [str(len(lines) - 1)] and [int(x[0]) for x in lines[1:]] == list(range(1, len(lines)))
    return {int(n): (int(lba), kind, size, os.path.join(folder, name)) for n, lba, kind, size, name, _ in lines[1:]}


def check(data):
    """the files, and the program as the last of them"""
    got = read_iso(data, 45000)
    got.pop(image.INDEX)
    assert {k: v[1] for k, v in got.items()} == {"1ST_READ.BIN": BOOT, **files()}
    lba, content = got["1ST_READ.BIN"]
    assert lba == max(v[0] for v in got.values()) and lba + image._align(len(content)) == 549150 - 150
    assert min(v[0] for v in got.values()) > 450000


def test_one_data_track(tmp_path):
    tracks = make(tmp_path)
    assert {n: t[:3] for n, t in tracks.items()} == {1: (0, "4", "2352"), 2: (450, "0", "2352"), 3: (45000, "4", "2352")}
    assert os.path.getsize(tracks[3][3]) == 1185760800          # as on every disc without music
    t = GdData(tmp_path)
    check(t)
    ip = t[0:32768]
    assert ip[0x20:0x30] == b"2BF2 GD-ROM1/1  "
    assert ip[0x100:0x10C] == b"TOC1" + struct.pack("<I", 45150)[:3] + b"\x41" + b"\xff" * 4 and ip[0x284:0x28C] == b"\xff" * 4 + bytes(4)
    # an empty sector from the tables, and one with data: as if each was made alone
    for lba, msf in ((45000, "100200"), (300000, "664200"), (549149, "c20374")):
        s = t.sector(lba)
        assert s[:12].tobytes() == SYNC and s[12:16].tobytes().hex() == msf + "01"
        alone = np.array(s)[None].copy()
        alone[:, 2064:] = 0
        assert (image._mode1(alone)[0] == s).all()


def test_checksum_and_correction():
    # sector 0 of a data CD with nothing in it, values of ECMA-130 programs
    s = np.zeros((1, 2352), np.uint8)
    s[0, 1:11], s[0, 13], s[0, 15] = 255, 2, 1
    image._mode1(s)
    e = 0
    for b in s[0, :2064].tolist():
        e ^= b
        for _ in range(8):
            e = (e >> 1) ^ (0xD8018001 if e & 1 else 0)
    assert s[0, 2064:2068].tobytes() == struct.pack("<I", e)

    def mul(a, b):
        r = 0
        while b:
            r ^= a if b & 1 else 0
            a = (a << 1) ^ (0x11D if a & 0x80 else 0)
            b >>= 1
        return r
    rng = np.random.default_rng(1)
    s[0, 16:2064] = rng.integers(0, 256, 2048)
    image._mode1(s)
    body = s[0, 12:].tolist()
    # P and Q words are zeros of both check polynomials, for the even and the odd bytes
    for odd in (0, 1):
        words = [[43 * m + n for m in range(26)] for n in range(43)]
        words += [[(44 * m + 43 * n) % 1118 for m in range(43)] + [1118 + n, 1144 + n] for n in range(26)]
        for w in words:
            v = [body[2 * i + odd] for i in w]
            plain = weighted = 0
            for x in v:
                plain ^= x
                weighted = mul(weighted, 2) ^ x
            assert plain == weighted == 0


def test_music_lies_before_the_files(tmp_path):
    sound = tmp_path / "m.bin"
    sound.write_bytes(b"\1\2\3\4" * (2352 // 4 * 330))
    tracks = make(tmp_path / "g", [(str(sound), 0, 310), (str(sound), 2352, 20)])
    assert [t[1] for t in tracks.values()] == ["4", "0", "4", "0", "0", "4"]
    size = {n: os.path.getsize(t[3]) // 2352 for n, t in tracks.items()}
    assert tracks[4][0] == 45000 + size[3] + 150 and size[3] >= 300
    assert tracks[5][0] == tracks[4][0] + 310 and size[5] == 300        # a track has at least 4 seconds
    assert tracks[6][0] == tracks[5][0] + 300 + 150 and tracks[6][0] + size[6] == 549150
    third, last = GdData(tmp_path / "g"), GdData(tmp_path / "g", tracks[6][0])
    check(third)
    assert third[0:18 * 2048] == last[0:18 * 2048]              # KallistiOS looks here
    toc = struct.unpack_from("<5I", third[0:4096], 0x104)
    assert toc == (45150 | 0x41 << 24, tracks[4][0] + 150 | 1 << 24, tracks[5][0] + 150 | 1 << 24,
                   tracks[6][0] + 150 | 0x41 << 24, 0xFFFFFFFF)


def test_says_that_the_disk_is_full(tmp_path, monkeypatch):
    monkeypatch.setattr(image, "COMPACT", False)
    monkeypatch.setattr(image.shutil, "disk_usage", lambda _: type("Usage", (), {"free": 10 ** 9}))
    with pytest.raises(OSError, match=r"1[.,]2 GB"):
        image.write_gdi(str(tmp_path), {"a.txt": b"x"}, b"\0" * 4096, b"\0" * 32768)
    assert not list(tmp_path.glob("track*"))
