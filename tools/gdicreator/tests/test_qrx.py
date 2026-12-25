import base64
import os
import struct
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, image, lang, lha, qrx  # noqa: E402

# a catalog of Zune68 (AROS Public License), packed by the program lha: size, CRC, data
PACKED = 212, 56964, base64.b64decode(
    "AIJTl62Y78EHgFeBwESWXHARx6abbhw02o5NPsxEllqWkeIDwQdf228AzwNmOLfNtAA+QJkji4wzEefIV9hpW1dXcu6+jPZ6R8ip"
    "nYzx0Gyvajo1n0IRpzAEj+6MtPFU7wP1iggnhSTmD/06Zpysm1sNErWcxb+O5W76/SrHu1vG0bf+8U4KODrFAL5TjogFdNVmiA==")
HUNK = b"\0\0\x03\xf3" + bytes(28)
PE = b"MZ" + bytes(58) + struct.pack("<I", 64) + b"PE\0\0\x4c\x01" + bytes(40)
ELF = b"\x7fELF\x01\x01\x01" + bytes(9) + b"\x02\0\x03\0" + bytes(32)


@pytest.fixture(autouse=True)
def language():
    before = lang.current
    lang.use("en")
    yield
    lang.use(before)


def archive(files, level=0):
    """an .lha: path -> (method, packed data, size, CRC), or the contents, not packed"""
    out = b""
    for path, what in files.items():
        method, data, size, crc = what if isinstance(what, tuple) else (b"-lh0-", what, len(what), lha.crc16(what))
        folder, _, name = path.rpartition("/")
        name, folder = name.encode("latin-1"), folder.encode("latin-1").replace(b"/", b"\xff")
        if level == 0:
            name = path.encode("latin-1") + b"\0a comment"
            head = method + struct.pack("<IIIBBB", len(data), size, 0, 32, 0, len(name)) + name + struct.pack("<H", crc)
            out += bytes((len(head), sum(head) & 255)) + head + data
            continue
        extra = struct.pack("<HB", len(folder) + 3, 2) + folder + b"\0\0" if folder else b"\0\0"
        if level == 1:
            head = method + struct.pack("<IIIBBB", len(data) + len(extra) - 2, size, 0, 32, 1, len(name)) + name \
                + struct.pack("<HB", crc, 65)
            out += bytes((len(head) + 2, 0)) + head + extra + data
        else:
            extra = struct.pack("<HB", len(name) + 3, 1) + name + extra
            head = method + struct.pack("<IIIBBHB", len(data), size, 0, 32, 2, crc, 65) + extra
            out += struct.pack("<H", len(head) + 2) + head + data
    return out + b"\0"


def test_lha():
    size, crc, data = PACKED
    for level in (0, 1, 2):
        files = lha.unpack(archive({"Tool/Tool": HUNK, "Tool/a.catalog": (b"-lh5-", data, size, crc)}, level))
        assert files["Tool/Tool"] == HUNK and list(files) == ["Tool/Tool", "Tool/a.catalog"]
        assert files["Tool/a.catalog"].startswith(b"FORM") and len(files["Tool/a.catalog"]) == size
    for bad in (archive({"a": (b"-lh5-", data, size, crc ^ 1)}), archive({"a": (b"-lh5-", data[:60], size, crc)}),
                archive({"a": (b"-lh1-", data, size, crc)}), archive({"a": HUNK})[:-9], b"no archive at all, just text"):
        with pytest.raises(lha.LhaError):
            lha.unpack(bad)


@pytest.mark.parametrize("head, system, runs", [
    (HUNK, "amiga", True), (PE, "windows", True), (ELF, "linux", True), (b"MZ" + bytes(80), "windows", False),
    (PE.replace(b"PE\0\0\x4c\x01", b"PE\0\0\x64\x86"), "windows", False), (PE.replace(b"PE\0\0", b"NE\0\0"), "windows", False),
    (b"\x7fELF\x01\x02\x01" + bytes(9) + b"\0\x02\0\x14" + bytes(9), "amiga", False), (b"text", "", True), (b"MZ", "", True)])
def test_kind(head, system, runs):
    found, problem = qrx.program_kind(head)
    assert (found, not problem) == (system, runs)
    if problem:
        lang.use("de")
        assert lang.tr(problem) != problem      # there is a translation


def software(tmp_path):
    with zipfile.ZipFile(tmp_path / "game.zip", "w") as z:
        z.writestr("GAME.EXE", PE)
        z.writestr("data/../../a:b.dat", b"1")
        z.writestr("__MACOSX/x", b"2")
    (tmp_path / "tool.lha").write_bytes(archive({"Tool/Tool": HUNK, "Tool.info": b"icon", "Tool/Libs/a.library": HUNK}))
    os.makedirs(tmp_path / "mine/sub")
    (tmp_path / "mine/run").write_bytes(ELF)
    (tmp_path / "mine/sub/text").write_bytes(b"3")
    (tmp_path / "single.exe").write_bytes(PE)
    with zipfile.ZipFile(tmp_path / "setup.exe", "w") as z:
        z.writestr("DEMO.EXE", PE)
    return [("", str(tmp_path / n)) for n in ("game.zip", "tool.lha", "mine", "single.exe", "setup.exe")]


def test_disc(tmp_path):
    items, seen, lines = software(tmp_path), [], []
    made = qrx.build(str(tmp_path / "out"), ["gdi", "cdi", "tracks"], items, "debug; Windows/single.exe",
                     progress=lambda p, t: seen.append(p), line=lines.append)
    assert [os.path.relpath(m, tmp_path / "out") for m in made] == [
        os.path.join("QRXOSOne_GDI", "disc.gdi"), "QRXOSOne.cdi", "QRXOSOne_audio.raw", "QRXOSOne_data.iso"]
    assert seen == sorted(seen) and seen[-1] == 1 and len(lines) == 5
    track = (tmp_path / "out/QRXOSOne_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert files["1ST_READ.BIN"] == open(os.path.join(qrx.FOLDER, "1ST_READ.BIN"), "rb").read()
    assert b"QRX OS ONE" in track[:256] and b"QRXOSONE" in track[16 * 2048:17 * 2048]
    assert {"Runtimes/qrx-win32", "Runtimes/QRXOS3", "Runtimes/qrx-i386", "Windows/calc.exe"} <= files.keys()
    assert files["Windows/game/GAME.EXE"] == files["Windows/single.exe"] == files["Windows/setup/DEMO.EXE"] == PE
    assert files["Windows/game/data/a_b.dat"] == b"1" and not any("MACOSX" in n for n in files)
    assert files["Amiga/Tool/Tool"] == files["Amiga/Tool/Libs/a.library"] == HUNK
    assert files["Linux/mine/run"] == ELF and files["Linux/mine/sub/text"] == b"3"
    assert files["Startup"] == b"debug\n Windows/single.exe\n"


def test_choice(tmp_path):
    items = software(tmp_path)
    twice = qrx.payload([items[0], items[0], ("linux", items[1][1])])
    assert {"Windows/game/GAME.EXE", "Windows/game 2/GAME.EXE", "Linux/Tool/Tool"} <= twice.keys()
    (tmp_path / "CALC.EXE").write_bytes(PE)
    files = qrx.disc_files([("", str(tmp_path / "CALC.EXE"))])
    assert files["Windows/CALC.EXE"] == str(tmp_path / "CALC.EXE") and "Windows/calc.exe" not in files
    assert "Startup" not in files
    (tmp_path / "dos.exe").write_bytes(b"MZ" + bytes(80))
    said = []
    qrx.payload([("", str(tmp_path / "dos.exe"))], said.append)
    assert "Warning" in said[0] and "DOS" in said[0]


def test_errors(tmp_path):
    (tmp_path / "a.txt").write_bytes(b"text")
    (tmp_path / "a.lha").write_bytes(b"not an archive, but long enough")
    (tmp_path / "a.zip").write_bytes(b"not an archive")
    (tmp_path / "empty").mkdir()
    for name in ("a.txt", "a.lha", "a.zip", "empty", "missing"):
        with pytest.raises(build.DataError):
            qrx.payload([("", str(tmp_path / name))])
    with pytest.raises(build.DataError):
        qrx.build(str(tmp_path / "o"), folder=str(tmp_path))
    with pytest.raises(build.Cancelled):
        qrx.build(str(tmp_path / "o"), cancelled=lambda: True)
