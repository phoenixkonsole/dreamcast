"""CDs and programs for the Amiga, made here: the creator finds them, builds CDs that boot and puts them on Dreamcast discs."""
import os
import struct
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import GdData, read_iso  # noqa: E402  (also sets the path)

from creator import build, cd32, games, image, lha, saturn  # noqa: E402

PROGRAM = cd32.HUNK + struct.pack(">7I", 0, 1, 0, 0, 1, 0x3E9, 1) + b"\x4e\x75\x4e\x71" + struct.pack(">I", 0x3F2) + bytes(64)


def disc(path):
    return read_iso(GdData(os.path.dirname(path)), image.GD_START)


def amiga_cd(path, title="GAME"):
    with open(path, "wb") as f:
        image.Iso({"CD32.TM": b"tm", "S/Startup-Sequence": b"game\n", "game": PROGRAM + title.encode()}, 0, title).write(f)


def listing(data):
    """the list as the console reads it: cd32/sys/dc.h"""
    magic, n = struct.unpack_from("<4sI", data)
    assert magic == b"CD32"
    at, out = 8, []
    for _ in range(n):
        title, file, leadout, size, count, hands, fast, ntsc, _ = struct.unpack_from("<48s12sIHHBBBB", data, at)
        at += 72
        tracks = [struct.unpack_from("<4B3I", data, at + 16 * i) for i in range(count)]
        at += 16 * count
        out.append((title.rstrip(b"\0").decode("latin-1"), file.rstrip(b"\0").decode(), leadout, size, hands, fast, ntsc, tracks))
    assert at == len(data)
    return out


@pytest.fixture
def folder(tmp_path):
    f = tmp_path / "amiga"
    f.mkdir()
    amiga_cd(f / "First.iso")
    with zipfile.ZipFile(f / "Second_Game.zip", "w") as z:
        z.writestr("Second/Second", PROGRAM)
        z.writestr("Second/Second.info", bytes(48) + b"\3" + bytes(20))
        z.writestr("Second/data/level1", b"level")
    with zipfile.ZipFile(f / "windows.zip", "w") as z:
        z.writestr("a.exe", b"MZ" + bytes(100))
    with open(f / "other.iso", "wb") as g:                      # a CD of another system
        image.Iso({"README.TXT": b"x"}, 0, "PC").write(g)
    return f


def test_a_folder_with_cds_and_archives(folder, tmp_path):
    assert games.detect(str(folder)) == (cd32, str(folder))
    assert cd32.list_maps(str(folder)) == ["CD32/First", "CD32/Second Game"]
    (folder / "CD32.INI").write_text("[Second_Game.zip]\ntitle = The Second\npad = mouse\nmemory = 4\ntv = ntsc\n")
    seen = []
    made = cd32.build(str(folder), str(tmp_path / "out"), ["gdi", "cdi"], progress=lambda p, t: seen.append(p), line=lambda s: None)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "CD32Collection.cdi"] and seen == sorted(seen) and seen[-1] == 1
    files = disc(made[0])
    one, two = listing(files["CD32.LST"][1])
    assert one[:2] + one[3:7] == ("First", "D001.DAT", 2048, cd32.PAD, 3, 0) and two[:2] + two[3:7] == ("The Second", "D002.DAT", 2048, cd32.MOUSE, 1, 1)
    assert one[7] == [(1, 4, 1, 0, 0, 0, one[2])] and len(files["D001.DAT"][1]) == one[2] * 2048
    assert files["D001.DAT"][1] == (folder / "First.iso").read_bytes()
    inner = read_iso(files["D002.DAT"][1], 0)                      # the CD the creator made boots into the program
    script = inner["S/STARTUP-SEQUENCE"][1] if "S/STARTUP-SEQUENCE" in inner else next(d for p, (_, d) in inner.items() if p.upper().endswith("STARTUP-SEQUENCE"))
    assert b'CD "SYS:Second"\n"Second"\n' in script
    for name in ("AROS.ROM", "AROS.EXT"):
        assert len(files[name][1]) == 0x80000
    assert b"AROS PUBLIC LICENSE" in files["LICENCE.TXT"][1].upper()
    made, = cd32.build(str(folder), str(tmp_path / "b"), ["gdi"], ["CD32/First"], line=lambda s: None)
    assert [d[0] for d in listing(disc(made)["CD32.LST"][1])] == ["First"] and os.path.basename(os.path.dirname(made)) == "CD32First_GDI"


def test_music_stays_music(tmp_path):
    amiga_cd(tmp_path / "data.iso")
    sectors = os.path.getsize(tmp_path / "data.iso") // 2048
    (tmp_path / "a.bin").write_bytes(b"\1\2" * (1176 * 400))
    (tmp_path / "b.bin").write_bytes(b"\3\4" * (1176 * 500))
    (tmp_path / "Two.cue").write_text('FILE "data.iso" BINARY\n TRACK 01 MODE1/2048\n  INDEX 01 00:00:00\n'
                                      'FILE "a.bin" BINARY\n TRACK 02 AUDIO\n  PREGAP 00:02:00\n  INDEX 01 00:00:00\n'
                                      'FILE "b.bin" BINARY\n TRACK 03 AUDIO\n  INDEX 01 00:00:00\n')
    assert cd32.sources(str(tmp_path)) == [str(tmp_path / "Two.cue")]          # not the ISO once more
    made = cd32.build(str(tmp_path), str(tmp_path / "out"), ["gdi", "cdi"], line=lambda s: None)
    (title, _, leadout, _, _, _, _, tracks), = listing(disc(made[0])["CD32.LST"][1])
    assert title == "Two" and leadout == sectors + 150 + 900
    assert tracks == [(1, 4, 1, 0, 0, 0, sectors), (2, 0, 0, 4, sectors + 150, 0, 400), (3, 0, 0, 5, sectors + 550, 0, 500)]
    names = sorted(os.listdir(os.path.dirname(made[0])))
    assert any("track04" in n for n in names) and any("track05" in n for n in names)


def test_choice_of_the_program():
    files = {"Game/Game": PROGRAM * 9, "Game/Install": PROGRAM * 99, "Game/libs/x.library": PROGRAM * 99, "Game/readme": b"x"}
    assert cd32.program(files, "Game") == "Game/Game"
    assert cd32.program({"a": b"text"}, "a") is None
    assert cd32._assigns({"G/Game": b"\0Data1:gfx/ship\0Libs:x.library\0", "G/gfx/ship": b""}, "G/Game") == [("Data1", "G")]
    script = cd32.startup({"G/Game": PROGRAM + b"bLtZ", "G/libs/own.library": b""}, "G/Game").decode()
    assert "C:OpenWB\n" in script and 'Assign "Libs:" "SYS:G/libs" ADD' in script


def test_errors_and_the_empty_disc(tmp_path):
    lines = []
    with pytest.raises(build.DataError):
        cd32.build(str(tmp_path), str(tmp_path / "out"), line=lines.append)
    assert cd32.find(str(tmp_path / "missing")) is None and cd32.find(str(tmp_path)) is None
    made, = cd32.build("", str(tmp_path / "out"), ["gdi"], line=lines.append)
    assert listing(disc(made)["CD32.LST"][1]) == [] and "CD32Emulator_GDI" in made
    (tmp_path / "s.bin").write_bytes(saturn.MAGIC + bytes(2048 * 20))
    assert games.detect(str(tmp_path / "s.bin"))[0] is saturn
    with pytest.raises(build.Cancelled):
        cd32.build("", str(tmp_path / "c"), ["gdi"], cancelled=lambda: True)


def test_what_the_system_brings_along():
    names = {n.lower() for n in cd32.system()}
    assert {"libs/asl.library", "libs/reqtools.library", "libs/amos.library", "c/assign", "c/wbrun"} <= names
    assert cd32.OPEN_WB[:4] == cd32.HUNK and len(cd32.OPEN_WB) % 4 == 0


def test_a_folder_spelled_in_two_ways_is_one(tmp_path):
    files = {"Game/Game": PROGRAM, "game/data/one": b"1", "GAME/Data/two": b"2", "Game.info": b"i", "game/GAME": PROGRAM * 2}
    assert cd32.same_case(files) == {"Game/Game": PROGRAM * 2, "Game/data/one": b"1", "Game/data/two": b"2", "Game.info": b"i"}
    assert cd32.make_disc(files, str(tmp_path / "x.iso"), "Game") == "Game/Game"


def a_slave(version=17, kick="", table=False, name=b"Demo"):
    """a slave as WHDLoad's include file describes it, in the one hunk of a program"""
    head = bytearray(b"\x70\xff\x4e\x75WHDLOADS" + struct.pack(">HHIIHHH", version, 0, 0x80000, 0, 0, 52, 0) + b"\0\x59" + struct.pack(">i", 0x80000))
    head += struct.pack(">HHH", 57, 0, 0)
    texts = b"data\0" + name + b"\0"
    at = 52 + len(texts)
    head += struct.pack(">HIHH", (at + 20 if table else at) if kick else 0, 0, 0xFFFF if table else 0, 0) + texts + kick.encode() + b"\0"
    if table:
        head += bytes(at + 20 - len(head)) + struct.pack(">HH", 0x1234, at) + b"\0\0"
    return cd32.HUNK + bytes(28) + bytes(head) + bytes(60)


def an_icon(*lines):
    return b"\xe3\x10" + bytes(76) + struct.pack(">I", 4 * len(lines) + 4) + b"".join(struct.pack(">I", len(t) + 1) + t.encode() + b"\0" for t in lines)


def whdload_archive(path):
    """an archive like WHDLoad's: one file, not packed"""
    name, data = b"WHDLoad\\C\\WHDLoad", PROGRAM
    head = b"-lh0-" + struct.pack("<IIIBBB", len(data), len(data), 0, 0x20, 0, len(name)) + name + struct.pack("<H", lha.crc16(data))
    path.write_bytes(bytes([len(head), sum(head) & 255]) + head + data + b"\0")


def test_slaves_of_whdload(tmp_path):
    s = cd32.Slave(a_slave())
    assert (s.version, s.chip, s.extra, s.folder, s.title, s.kickstart) == (17, 0x80000, 0x80000, "data", "Demo", "")
    assert cd32.Slave(a_slave(kick="40068.a1200")).kickstart == cd32.Slave(a_slave(kick="40068.a1200", table=True)).kickstart == "40068.a1200"
    assert cd32.Slave(a_slave(9) + b"34005.a500\0").kickstart == "34005.a500"
    files = {"Demo/Demo.slave": a_slave(), "Demo/DemoAGA.Slave": a_slave(), "Demo/data/b.adf": b"2", "Demo/data/A.adf": b"1",
             "Demo/Demo.info": an_icon("SLAVE=demo.slave", "(NTSC)", "Custom1=3", "Data=data", "ButtonWait", "ExecuteStartup=x"),
             "Demo/AGA.info": an_icon("Slave=DemoAGA.Slave", "Novbrmove")}
    assert cd32.whd_start(files) == ("Demo/Demo.slave", ["custom1=\"3\"", "data=\"data\"", "buttonwait"])
    assert cd32.whd_start(files, "Demo/DemoAGA.Slave") == ("Demo/DemoAGA.Slave", ["novbrmove"])
    assert cd32.whd_start({"x.slave": a_slave()}) == ("x.slave", [])
    made = cd32.whd_disc(dict(files), b"tool")
    assert (made["Demo/data/Disk.1"], made["Demo/data/Disk.2"], made["C/WHDLoad"]) == (b"1", b"2", b"tool")
    assert b'C:WHDLoad "Demo.slave" PRELOAD SPLASHDELAY=50 SAVEPATH="RAM:Saves" custom1="3"' in made["S/Startup-Sequence"]
    with pytest.raises(build.DataError, match="34005"):
        cd32.whd_disc({"x.slave": a_slave(kick="34005.a500")}, b"tool")


def test_a_disc_with_whdload(tmp_path, monkeypatch):
    folder, out, lines = tmp_path / "in", tmp_path / "out", []
    folder.mkdir()
    for name, kick in (("Demo", ""), ("Old", "34005.a500")):
        with zipfile.ZipFile(folder / f"{name}.zip", "w") as z:
            z.writestr(f"{name}/{name}.slave", a_slave(kick=kick))
            z.writestr(f"{name}/data/Disk.1", b"floppy")
    monkeypatch.setattr(cd32.urllib.request, "urlopen", lambda *a, **k: (_ for _ in ()).throw(OSError("no network")))
    with pytest.raises(build.DataError):
        cd32.build(str(folder), str(out), ["gdi"], line=lines.append)
    assert any("no network" in t for t in lines)
    whdload_archive(folder / cd32.WHDLOAD)                          # beside the files: nothing is downloaded
    assert [os.path.basename(p) for p in cd32.sources(str(folder))] == ["Demo.zip", "Old.zip"]
    made, = cd32.build(str(folder), str(out), ["gdi"], line=lines.append)
    assert [d[0] for d in listing(disc(made)["CD32.LST"][1])] == ["Demo"] and any("34005" in t for t in lines)
    inner = {k.upper(): d for k, (_, d) in read_iso(disc(made)["D001.DAT"][1], 0).items()}
    assert inner["C/WHDLOAD"] == PROGRAM and b'CD "SYS:Demo"' in inner["S/STARTUP-SEQUENCE"]


def test_hundreds_of_titles(tmp_path):
    """more than one page: by the alphabet, each with a file of its own; 999 is the end"""
    folder = tmp_path / "many"
    folder.mkdir()
    for i in range(150):
        amiga_cd(folder / f"{'zyxcba'[i % 6]}{i}.iso", f"T{i}")
    amiga_cd(folder / "7up.iso")
    (folder / "CD32.INI").write_text("[c3.iso]\ntitle = \u00c4pfel\n", "utf-8")
    made, = cd32.build(str(folder), str(tmp_path / "out"), ["gdi"], line=lambda t: None)
    files = disc(made)
    entries = listing(files["CD32.LST"][1])
    titles = [e[0] for e in entries]
    assert len(titles) == 151 and titles[0] == "7up" and titles[1][0] == "a" and titles[-1][0] == "z"
    assert titles.index("\u00c4pfel") < titles.index(next(t for t in titles if t[0] == "b"))
    assert [e[1] for e in entries] == [f"D{i:03d}.DAT" for i in range(1, 152)] and all(e[1] in files for e in entries)
    assert b"T149" in files[entries[titles.index("a149")][1]][1]
    with pytest.raises(build.DataError, match="999"):
        cd32.build([str(folder / "7up.iso")] * 1000, str(tmp_path / "out"), ["gdi"], line=lambda t: None)
