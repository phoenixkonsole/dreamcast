"""Images of Saturn discs, made here: the creator reads them and puts them on Dreamcast discs."""
import os
import struct
import sys
import wave

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import GdData, read_iso  # noqa: E402  (also sets the path)

from creator import build, games, image, saturn  # noqa: E402

DATA, FIRST, SECOND = 40, 310, 20               # sectors of the data and of two pieces of music


def user(n):
    if n == 0:
        head = b"SEGA SEGASATURN SEGA TP T-999   T-99999G  V1.000" + b"20260101CD-1/1  " + b"UE        " + b" " * 6 + b"J" + b" " * 15
        return (head + b"A TEST: OF ALL".ljust(112)).ljust(2048, b"\0")
    return bytes([n]) * 2048


def raw(n, mode=1, form=8):
    head = saturn.SYNC + bytes((0, 2, n, mode))
    return (head + (bytes((0, 0, form, 0)) * 2 if mode == 2 else b"") + user(n)).ljust(2352, b"\xee")


def music(k, n):
    return bytes([k]) * (2352 * n)


def cue(folder, mode=1, form=8, one=False):
    folder.mkdir()
    data = b"".join(raw(n, mode, form) for n in range(DATA))
    if one:
        (folder / "Game.bin").write_bytes(data + music(9, 150) + music(1, FIRST) + music(2, SECOND))
        files = [("Game.bin", [(1, f"MODE{mode}/2352", None, 0), (2, "AUDIO", DATA, DATA + 150), (3, "AUDIO", None, DATA + 150 + FIRST)])]
    else:
        (folder / "Game (Track 1).bin").write_bytes(data)
        (folder / "Game (Track 2).bin").write_bytes(music(9, 150) + music(1, FIRST))
        (folder / "Game (Track 3).bin").write_bytes(music(2, SECOND))
        files = [("Game (Track 1).bin", [(1, f"MODE{mode}/2352", None, 0)]), ("Game (Track 2).bin", [(2, "AUDIO", 0, 150)]),
                 ("Game (Track 3).bin", [(3, "AUDIO", None, 0)])]

    def time(n):
        return f"{n // 4500:02d}:{n // 75 % 60:02d}:{n % 75:02d}"
    text = ""
    for name, tracks in files:
        text += f'FILE "{name}" BINARY\n'
        for number, kind, before, start in tracks:
            text += f"  TRACK {number:02d} {kind}\n" + (f"    INDEX 00 {time(before)}\n" if before is not None else "") + f"    INDEX 01 {time(start)}\n"
    (folder / "Game.cue").write_text(text)
    return folder


def toc(data):
    size, tracks, region, leadout, sectors = struct.unpack_from("<4xHBBII", data)
    return size, region, leadout, sectors, [struct.unpack_from("<BBBBIII", data, 144 + i * 16) for i in range(tracks)]


@pytest.mark.parametrize("one", (False, True))
def test_gdi(tmp_path, one):
    folder = cue(tmp_path / "game", one=one)
    assert games.detect(str(folder)) == (saturn, str(folder / "Game.cue")) == games.detect(str(folder / "Game.cue"))
    seen = []
    made = saturn.build(str(folder), str(tmp_path / "out"), ["gdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    out = tmp_path / "out" / "SaturnATestOfAll_GDI"
    assert made == [str(out / "disc.gdi")] and seen == sorted(seen) and seen[-1] == 1
    files = read_iso(GdData(out), image.GD_START)
    assert files["SATURN.DAT"][1] == b"".join(user(n) for n in range(DATA))
    size, region, leadout, sectors, tracks = toc(files["SATURN.TOC"][1])
    start = 150 + DATA + 150
    assert (size, region, leadout, sectors) == (2048, 4, start + FIRST + SECOND, DATA)
    assert tracks == [(1, 0x41, 1, 0, 150, DATA, 0), (2, 1, 0, 4, start, FIRST, 0), (3, 1, 0, 5, start + FIRST, SECOND, 0)]
    lines = (out / "disc.gdi").read_text().split("\n")
    assert lines[0] == "6" and lines[4].endswith(" 0 2352 track04.raw 0") and lines[5].endswith(" 0 2352 track05.raw 0")
    first, second = int(lines[4].split()[1]), int(lines[5].split()[1])
    assert first == image.GD_START + os.path.getsize(out / "track03.iso") // 2048 + 150 and second == first + FIRST
    assert int(lines[6].split()[1]) == second + 300 + 150
    assert (out / "track04.raw").read_bytes() == music(1, FIRST)
    assert (out / "track05.raw").read_bytes() == music(2, SECOND) + bytes(2352 * (300 - SECOND))      # a track has at least 4 seconds


def test_cdi(tmp_path):
    folder = cue(tmp_path / "game", 2)
    path, = saturn.build(str(folder), str(tmp_path), ["cdi"], line=lambda s: None)
    data = open(path, "rb").read()
    assert data[150 * 2352:][:FIRST * 2352] == music(1, FIRST)
    assert data[(150 + FIRST + 150) * 2352:][:SECOND * 2352] == music(2, SECOND)
    before, start = 150 + FIRST + 150 + 300, FIRST + 150 + 300 + 11400
    body = data[before * 2352 + 150 * 2336:]
    count = struct.unpack_from("<I", body, 8 + 16 * 2336 + 80)[0]            # sectors of the file system
    disc = b"".join(body[i * 2336 + 8:i * 2336 + 8 + 2048] for i in range(count))
    files = read_iso(disc, start)
    size, _, _, _, tracks = toc(files["SATURN.TOC"][1])
    assert size == 2048 and [t[3] for t in tracks] == [0, 1, 2] and tracks[0][2] == 2
    assert files["SATURN.DAT"][1] == b"".join(user(n) for n in range(DATA))
    descriptor = data[-struct.unpack("<I", data[-4:])[0]:]
    assert descriptor[0] == 2 and struct.unpack_from("<H", descriptor, 2)[0] == 2        # sessions, tracks in the first one
    found, at = [], 2                           # read the way cdirip and the emulators do
    for _ in range(2):
        count, at = struct.unpack_from("<H", descriptor, at)[0], at + 2
        for _ in range(count):
            assert descriptor[at:at + 24] == bytes(4) + b"\0\0\1\0\0\0\xff\xff\xff\xff" * 2
            at += 29 + descriptor[at + 28] + 19
            assert struct.unpack_from("<I", descriptor, at)[0] == 0x80000000
            gap, length, mode, lba, whole, kind = struct.unpack_from("<II6xI12xII16xI", descriptor, at + 14)
            found.append((mode, gap, length, lba, whole, kind))
            at += 14 + 58 + 34
            assert descriptor[at:at + 4] == b"\xff" * 4
            at += 4 + 78
        at += 13
    assert [t[0] for t in found] == [0, 0, 2] and [t[2] for t in found][:2] == [FIRST, 300] and found[1][3] == FIRST + 150
    assert all(t[4] == t[1] + t[2] for t in found) and [t[5] for t in found] == [2, 2, 1]


def test_tracks_for_cdrecord(tmp_path):
    made = saturn.build(str(cue(tmp_path / "game")), str(tmp_path / "out"), ["tracks"], line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["SaturnATestOfAll_audio01.raw", "SaturnATestOfAll_audio02.raw", "SaturnATestOfAll_data.iso"]
    assert [os.path.getsize(m) // 2352 for m in made[:2]] == [FIRST, 300]


def test_other_sectors_stay_whole(tmp_path):
    """films: sectors of the second form have more bytes, so all of them keep their subheader"""
    saturn.build(str(cue(tmp_path / "game", 2, 0x28)), str(tmp_path / "out"), ["gdi"], line=lambda s: None)
    files = read_iso(GdData(tmp_path / "out" / "SaturnATestOfAll_GDI"), image.GD_START)
    assert toc(files["SATURN.TOC"][1])[0] == 2336 and files["SATURN.DAT"][1][2336:4672] == raw(1, 2, 0x28)[16:]


def test_ccd_iso_and_wave(tmp_path):
    folder = tmp_path / "clone"
    folder.mkdir()
    (folder / "x.img").write_bytes(b"".join(raw(n) for n in range(DATA)) + music(1, FIRST))
    entry = "[Entry {}]\nSession=1\nPoint={}\nControl={}\nPLBA={}\n"
    (folder / "x.ccd").write_text("[CloneCD]\nVersion=3\n" + entry.format(0, "0xa2", "0x00", DATA + FIRST) + entry.format(1, "0x01", "0x04", 0)
                                  + entry.format(2, "0x02", "0x00", DATA) + "[TRACK 1]\nMODE=1\n")
    assert [(t.number, t.mode, t.fad, t.sectors) for t in saturn.read(str(folder / "x.ccd"))] == [(1, 1, 150, DATA), (2, 0, 150 + DATA, FIRST)]
    iso = tmp_path / "plain.iso"
    iso.write_bytes(b"".join(user(n) for n in range(DATA)))
    assert [(t.size, t.sectors) for t in saturn.read(str(iso))] == [(2048, DATA)]
    with wave.open(str(tmp_path / "song.wav"), "wb") as w:
        w.setparams((2, 2, 44100, 0, "NONE", ""))
        w.writeframes(music(3, FIRST))
    (tmp_path / "w.cue").write_text('FILE "plain.iso" BINARY\n TRACK 01 MODE1/2048\n  INDEX 01 00:00:00\nFILE "song.wav" WAVE\n TRACK 02 AUDIO\n  PREGAP 00:02:00\n  INDEX 01 00:00:00\n')
    saturn.build(str(tmp_path / "w.cue"), str(tmp_path / "out"), ["gdi"], line=lambda s: None)
    assert (tmp_path / "out" / "SaturnATestOfAll_GDI" / "track04.raw").read_bytes() == music(3, FIRST)


@pytest.mark.parametrize("one", (False, True))
def test_music_is_not_forgotten(tmp_path, one):
    """the file with the data was chosen in place of the sheet"""
    folder, said = cue(tmp_path / "in", one=one), []
    data = folder / ("Game.bin" if one else "Game (Track 1).bin")
    assert [t.mode for t in saturn.read(str(data))] == [1, 0, 0]
    saturn.build(str(data), str(tmp_path / "out"), ("gdi",), line=said.append)
    assert any("2" in s and "usi" in s for s in said)
    (folder / "Game.cue").unlink()
    (folder / "Other.cue").write_text('FILE "missing.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n')
    said.clear()
    if not one:
        saturn.build(str(data), str(tmp_path / "out2"), ("gdi",), line=said.append)
        assert any("CUE" in s for s in said)


def test_without_a_game(tmp_path):
    made = saturn.build("", str(tmp_path), line=lambda s: None)
    assert made == [str(tmp_path / "SaturnEmulator_GDI" / "disc.gdi"), str(tmp_path / "SaturnEmulator.cdi")]
    files = read_iso((tmp_path / "SaturnEmulator_GDI" / "track03.iso").read_bytes(), image.GD_START)
    assert not [n for n in files if n.startswith("SATURN.")]


def test_wrong_files(tmp_path):
    (tmp_path / "a.iso").write_bytes(bytes(100000))
    (tmp_path / "b.cue").write_text('FILE "gone.bin" BINARY\n TRACK 01 MODE1/2352\n  INDEX 01 00:00:00\n')
    (tmp_path / "c.cue").write_text("nonsense\n")
    for name in ("a.iso", "b.cue", "c.cue"):
        with pytest.raises(build.DataError):
            saturn.read(str(tmp_path / name))
    with pytest.raises(build.DataError, match="No image of a Saturn disc"):
        saturn.build(str(tmp_path), str(tmp_path / "out"))
    folder = cue(tmp_path / "game")
    (folder / "Game (Track 1).bin").write_bytes(b"".join(raw(n) for n in range(DATA)))
    with pytest.raises(build.Cancelled):
        saturn.build(str(folder), str(tmp_path / "out"), cancelled=lambda: True)
    assert os.listdir(tmp_path / "out") == []


def test_too_large_for_a_cd(tmp_path, monkeypatch):
    monkeypatch.setattr(image, "CD_END", image.CD_START + 100)
    said = []
    folder = cue(tmp_path / "game")
    assert len(saturn.build(str(folder), str(tmp_path / "out"), line=said.append)) == 1 and any("too large" in s for s in said)
    with pytest.raises(build.DataError, match="too large"):
        saturn.build(str(folder), str(tmp_path / "out"), ["cdi"], line=said.append)
