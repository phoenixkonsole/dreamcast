import hashlib
import os
import struct
import sys
import wave
import zipfile
import zlib

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_creator import read_iso  # noqa: E402  (also sets the path)

from creator import build, demo, games, image, mohaa  # noqa: E402
from mohdata import installer, make, pack, paths, pk3, sounds, streams  # noqa: E402
from mohdata.figures import name_hash  # noqa: E402

TERMS = b"Read me\r\nLegal Information\r\nNo \x93copies\x94.\r\n"


def pak(folder, names, content=mohaa.VERSION, name="Pak0.pk3"):
    os.makedirs(folder, exist_ok=True)
    with zipfile.ZipFile(os.path.join(folder, name), "w") as z:
        for n in names:
            z.writestr(n, content)
    return str(folder)


def cabinets(files):
    """an archive of InstallShield 6 with the fields that the reader uses. files: name -> (content, packed?)"""
    data, entries, names = bytearray(512), b"", b""
    table, second = 64, 0
    base = 87 * len(files)
    for name, (content, packed) in files.items():
        offset = len(data)
        if packed:
            for at in range(0, len(content), 32768):
                c = zlib.compressobj(wbits=-15)
                part = c.compress(content[at:at + 32768]) + c.flush()
                data += struct.pack("<H", len(part)) + part
        else:
            data += content
        entry = bytearray(87)
        struct.pack_into("<HIIIIII16s", entry, 0, 4 if packed else 0, len(content), 0, len(data) - offset, 0, offset, 0,
                         hashlib.md5(content).digest())
        struct.pack_into("<IH", entry, 58, base + len(names), 0)
        struct.pack_into("<H", entry, 85, 1)
        entries += entry
        names += name.encode() + b"\0"
    at = 32
    head = bytearray(at + table)
    struct.pack_into("<4sIII", head, 0, b"ISc(", 0x01006000, 0, at)
    struct.pack_into("<I", head, at + 12, table)
    struct.pack_into("<II", head, at + 40, len(files), second)
    return {"DATA1.HDR": bytes(head) + entries + names, "DATA1.CAB": bytes(data)}


def disc(path, files):
    """an image with one folder. files: name -> content"""
    sector, body, at = 2048, bytearray(), 20
    root = bytearray()
    for name, content in files.items():
        name = (name + ";1").encode()
        entry = bytearray(33 + len(name) + (len(name) + 1) % 2)
        entry[0], entry[32] = len(entry), len(name)
        struct.pack_into("<I4xI", entry, 2, at + len(body) // sector, len(content))
        entry[33:33 + len(name)] = name
        if len(root) % sector + len(entry) > sector:
            root += bytes(-len(root) % sector)
        root += entry
        body += content + bytes(-len(content) % sector)
    head = bytearray(sector)
    head[:6] = b"\1CD001"
    struct.pack_into("<I4xI", head, 158, 18, len(root))
    path.write_bytes(bytes(16 * sector) + head + bytes(sector) + root.ljust(2 * sector, b"\0") + body)


def test_installer(tmp_path):
    big = os.urandom(50000) + bytes(50000)
    disc(tmp_path / "a.iso", {"README.TXT": TERMS, **cabinets({"Pak0.pk3": (big, True), "b.txt": (b"plain", False)})})
    with open(tmp_path / "a.iso", "rb") as f:
        iso = installer.Iso(f)
        assert iso.read("README.TXT") == TERMS
        cab, seen = installer.Cabinets(iso), []
        with open(tmp_path / "out", "wb") as out:
            cab.extract("PAK0.PK3", out, seen.append)
            cab.extract("b.txt", out)
        assert (tmp_path / "out").read_bytes() == big + b"plain" and len(seen) == 4
        cab.files["b.txt"] = cab.files["b.txt"][:4] + (bytes(16),) + cab.files["b.txt"][5:]
        with open(tmp_path / "out", "wb") as out, pytest.raises(ValueError):
            cab.extract("b.txt", out)
    (tmp_path / "b.iso").write_bytes(bytes(40000))
    with open(tmp_path / "b.iso", "rb") as f, pytest.raises(ValueError):
        installer.Iso(f)


def test_which_game(tmp_path):
    assert games.detect(pak(tmp_path / "demo" / "main", [mohaa.MAP])) == (mohaa, str(tmp_path / "demo" / "main"))
    assert games.detect(pak(tmp_path / "other", ["maps/q3dm1.bsp"])) == (None, str(tmp_path / "other"))
    with pytest.raises(build.DataError):
        games.detect(pak(tmp_path / "full", ["maps/m1l1.bsp"]))
    with pytest.raises(build.DataError):
        games.detect(pak(tmp_path / "later", [mohaa.MAP], b"EALA\x15\0\0\0"))


def test_archives(tmp_path):
    pak(tmp_path, ["A.txt", "b\\c.txt"], b"old")
    pak(tmp_path, ["a.TXT"], b"new", "Pak1.pk3")
    files = pk3.Files(str(tmp_path))
    assert files.read("a.txt") == b"new" and files.read("b/c.txt") == b"old" and "d" not in files
    with pytest.raises(ValueError):
        make.main(str(tmp_path), str(tmp_path / "out"))


def test_streams(tmp_path):
    pak(tmp_path, ["ubersound/ubersound.scr"], b'alias a sound/x/said.wav soundparms 1 maps "m3"\nalias b sound/x/other.wav maps "m1"\n')
    pak(tmp_path, ["ubersound/uberdialog.scr"], b"", "Pak1.pk3")
    (tmp_path / "deep").mkdir()
    for name in ("Said.wav", "other.wav"):
        with wave.open(str(tmp_path / "deep" / name), "wb") as w:
            w.setparams((1, 2, 22050, 0, "NONE", ""))
            w.writeframes(np.sin(np.arange(22050) * .1).__mul__(9000).astype("<i2").tobytes())
    files = pk3.Files(str(tmp_path))
    assert "sound/x/said.wav" in files and "x/said.wav" not in files
    data = streams.build(files, ["M3L3"], None)
    assert data[:4] == b"MOHV" and struct.unpack_from("<I", data, 4) == (1,)
    name, place, count = struct.unpack_from("<3I", data, 16)
    assert name == name_hash("sound/x/said") and place == 200 << 24 | 1 and count == 16000 and len(data) == 2048 * 5
    sound = [int(v) for v in np.sin(np.arange(3000) * .1) * 9000]
    assert streams.encode(sound) == sounds.adpcm([np.array(sound)])[0]      # both encoders agree


def test_disc(tmp_path, monkeypatch):
    def convert(source, out, step):
        os.makedirs(os.path.join(out, "main"))
        for name in make.FILES:
            with open(os.path.join(out, name), "wb") as f:
                f.write(name.encode())
        step(.2, .8)(1, 2)
        print("not for the window")
    monkeypatch.setattr(make, "main", convert)
    seen, lines = [], []
    made = mohaa.build(str(tmp_path), str(tmp_path / "out"), ["gdi", "cdi"], None, lambda p, t: seen.append(p), lines.append)
    assert [os.path.basename(m) for m in made] == ["disc.gdi", "MedalOfHonor.cdi"]
    assert seen == sorted(seen) and seen[-1] == 1 and not lines
    track = (tmp_path / "out/MedalOfHonor_GDI/track03.iso").read_bytes()
    files = {name: content for name, (_, content) in read_iso(track, image.GD_START).items()}
    assert files["1ST_READ.BIN"] and all(files[n].rstrip(b"\0") == n.encode() for n in make.FILES)
    assert sorted(os.listdir(tmp_path / "out")) == ["MedalOfHonor.cdi", "MedalOfHonor_GDI"]
    with pytest.raises(build.Cancelled):
        mohaa.build(str(tmp_path), str(tmp_path / "out"), cancelled=lambda: True)
    assert sorted(os.listdir(tmp_path / "out")) == ["MedalOfHonor.cdi", "MedalOfHonor_GDI"]


def test_demo(tmp_path, monkeypatch):
    disc(tmp_path / "source.iso", {"README.TXT": TERMS, **cabinets({n: (n.encode(), True) for n in (*mohaa.DATA, mohaa.MUSIC, "Voice.wav")})})
    source, asked = (tmp_path / "source.iso").read_bytes(), []

    def download(path, progress, line, cancelled, sources, size, checksum):
        assert sources == mohaa.SOURCES and checksum == mohaa.SHA256
        with open(path, "wb") as f:
            f.write(source)
    monkeypatch.setattr(demo, "_download", download)
    with pytest.raises(build.Cancelled):
        mohaa.fetch(str(tmp_path / "out"), lambda text: asked.append(text) or False)
    folder = tmp_path / "out" / "MohaaDemo"
    assert "No \u201ccopies\u201d." in asked[0] and "Read me" not in asked[0]
    assert os.listdir(folder) == [mohaa.DEMO]           # nothing is unpacked before
    assert mohaa.fetch(str(tmp_path / "out"), lambda text: True) == str(folder)
    assert sorted(os.listdir(folder)) == sorted([*mohaa.DATA, "License.txt", "sound"])
    assert sorted(os.listdir(folder / "sound")) == [mohaa.MUSIC, "voice.wav"]
    assert (folder / "Pak3.pk3").read_bytes() == b"Pak3.pk3"
    monkeypatch.setattr(demo, "_download", None)        # not a second time
    assert mohaa.fetch(str(tmp_path / "out"), None) == str(folder)


def test_scripts_without_comments():
    text = b'a "x // y" // z\r\n  // gone "\r\n//*** gone\r\n/* gone\r\nq */ b\r\nc /* d\r\ne\r\n*/\r\nf \x85 g\r\n'
    assert pack.without_comments(text) == b'a "x // y" // z\nb\nc\nf \x85 g\n'


def test_ways_of_the_enemies():
    end = b'\x11\0\0'
    # four letters, then back 4 for 10 more, two letters after it; then back 6 for 3 with one letter
    packed = bytes([17 + 4]) + b'abcd' + bytes([32 + 8, (3 << 2) | 2, 0]) + b'XY' + bytes([(2 << 5) | (5 << 2) | 1, 0]) + b'!' + end
    text = b'abcd' + b'abcdabcdab' + b'XY' + b'bcd'[:0]
    text += text[-6:-3] + b'!'
    data = b'CSVG' + struct.pack('<I', len(text)) + packed
    assert paths.unpacked(data) == text
    assert paths.unpacked(b'plain') == b'plain'
    with pytest.raises(ValueError):
        paths.unpacked(b'CSVG' + struct.pack('<I', 5) + packed)
    # a run longer than one byte can say
    long = bytes(range(256)) * 2
    assert paths.lzo(b'\0' + b'\0' + bytes([512 - 3 - 15 - 255]) + long + end) == long
