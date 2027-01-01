"""python -m pytest purereality/scan/tests   -- all files are made here, no game needed"""
import os
import struct
import sys
import zlib

import pytest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import ue4scan  # noqa: E402
from package import NET, Package, find_scripts  # noqa: E402
from pak import Encrypted, Pak, PakError  # noqa: E402

P = struct.pack


def text(s):
    return P("<i", len(s) + 1) + s.encode() + b"\0"


def record(offset, data, full, method, version, blocks, secret=0):
    out = P("<qqqI", offset, len(data), full, method) + (bytes(8) if version == 1 else b"") + bytes(20)
    if version >= 3:
        if method:
            out += P("<I", len(blocks)) + b"".join(P("<qq", *b) for b in blocks)
        out += P("<BI", secret, 65536)
    return out


def make_pak(path, files, version, packed=False, secret=0, method=b"Zlib"):
    body, index, coded, places = b"", b"", b"", {}
    for name, full in files.items():
        data = zlib.compress(full) if packed else full
        head = 53 + 20 if packed else 53 if version >= 3 else 56 if version == 1 else 48
        at = len(body)
        base = 0 if version >= 5 else at
        r = record(at, data, len(full), int(packed), version, [(base + head, base + head + len(data))], secret)
        assert len(r) == head
        body += r + data
        index += text(name) + r
        places[name] = len(coded)
        coded += P("<III", 7 << 29 | packed << 23 | secret << 22 | packed << 6 | 32, at, len(full)) + (P("<I", len(data)) if packed else b"")
    mount = text("../../../Game/")
    if version >= 10:
        folders = P("<i", 1) + text("/") + P("<i", len(files)) + b"".join(text(n) + P("<i", places[n]) for n in files)
        head = mount + P("<iQI", len(files), 0, 0) + P("<Iqq", 1, len(body), len(folders)) + bytes(20) + P("<i", len(coded)) + coded + P("<i", 0)
        body += folders
        index = head
    else:
        index = mount + P("<i", len(files)) + index
    end = (bytes(16) if version >= 7 else b"") + (P("<B", 0) if version >= 4 else b"") + P("<Iiqq", 0x5A6F12E1, version, len(body), len(index)) + bytes(20)
    if version >= 8:
        end += method.ljust(32, b"\0") + bytes(128)
    path.write_bytes(body + index + end)
    return path


def make_function(code, memory, flags=0, front=b"\x11" * 23):
    return front + P("<ii", memory, len(code)) + code + P("<I", flags) + (bytes(2) if flags & NET else b"") + bytes(8)


def make_package(functions):
    names = ["None", "/Script/Engine", "/Script/MyGame", "/Script/CoreUObject", "Class", "Package", "Function", "BlueprintGeneratedClass", "Hero", "Fight", "Hero_C", *functions]
    n = {s: P("<ii", i, 0) for i, s in enumerate(names)}
    imports = [("/Script/CoreUObject", "Package", 0, "/Script/MyGame"), ("/Script/CoreUObject", "Class", -1, "Hero"), ("/Script/CoreUObject", "Function", -2, "Fight"),
               ("/Script/CoreUObject", "Package", 0, "/Script/Engine"), ("/Script/CoreUObject", "Class", -4, "BlueprintGeneratedClass"), ("/Script/CoreUObject", "Package", 0, "/Script/CoreUObject"),
               ("/Script/CoreUObject", "Class", -6, "Function")]
    bodies = [bytes(10)] + list(functions.values())
    name_part = b"".join(text(s) + bytes(4) for s in names)
    import_part = b"".join(n[a] + n[b] + P("<i", c) + n[d] for a, b, c, d in imports)
    start = 28 + 9 + 12 + 8 + 16
    total = start + len(name_part) + len(import_part) + 104 * len(bodies)
    head = P("<IiiiiiI", 0x9E2A83C1, -7, 0, 0, 0, 0, total)[:28] + text("None") + P("<Iii", 0x80000000, len(names), start) + bytes(8)
    export_at = start + len(name_part) + len(import_part)
    head += P("<iiii", len(bodies), export_at, len(imports), start + len(name_part))
    assert len(head) == start
    exports, at = b"", total
    for i, b in enumerate(bodies):
        exports += P("<iiii", -7 if i else -5, 0, 0, 1 if i else 0) + n[names[10 + i]] + P("<Iqq", 0, len(b), at) + bytes(104 - 44)
        at += len(b)
    return head + name_part + import_part + exports, b"".join(bodies)


CODE = b"\x1b" * 40 + b"\x04\x0b\x53"


@pytest.mark.parametrize("version", [1, 2, 3, 4, 5, 7, 8, 11])
@pytest.mark.parametrize("packed", [False, True])
def test_pak(tmp_path, version, packed):
    if packed and version < 3:
        pytest.skip("blocks came with version 3")
    files = {"a.txt": b"hello " * 50, "b.bin": bytes(range(256))}
    p = Pak(str(make_pak(tmp_path / "x.pak", files, version, packed)))
    assert {k: p.read(k) for k in p.entries} == {"Game/" + k: v for k, v in files.items()}
    p.close()


def test_secret_and_unknown_are_left_alone(tmp_path):
    p = Pak(str(make_pak(tmp_path / "x.pak", {"a": b"abc"}, 11, secret=1)))
    with pytest.raises(Encrypted):
        p.read("Game/a")
    p.close()
    p = Pak(str(make_pak(tmp_path / "y.pak", {"a": b"abc"}, 11, True, method=b"Oodle")))
    with pytest.raises(PakError, match="Oodle"):
        p.read("Game/a")
    p.close()
    whole = make_pak(tmp_path / "z.pak", {"a": b"abc"}, 8).read_bytes()
    (tmp_path / "z.pak").write_bytes(whole[:-205] + b"\1" + whole[-204:])
    with pytest.raises(Encrypted):
        Pak(str(tmp_path / "z.pak"))


def test_damaged(tmp_path):
    whole = make_pak(tmp_path / "x.pak", {"a": b"abc" * 99}, 11, True).read_bytes()
    head, _ = make_package({"F": make_function(CODE, 60)})
    for i in range(0, len(whole), 3):
        (tmp_path / "d.pak").write_bytes(whole[:i] + b"\xff\xff\xff\x7f" + whole[i + 4:])
        try:
            p = Pak(str(tmp_path / "d.pak"))
            for name in p.entries:
                p.read(name)
        except PakError:
            pass
    for i in range(0, len(head), 3):
        try:
            Package(head[:i] + b"\xff\xff\xff\x7f" + head[i + 4:])
        except PakError:
            pass


@pytest.mark.parametrize("flags", [0, NET])
@pytest.mark.parametrize("memory", [25, 43, 90])
def test_script(flags, memory):
    s, = find_scripts("F", make_function(CODE, memory, flags))
    assert (s.code, s.memory, s.flags) == (CODE, memory, flags)
    assert find_scripts("F", make_function(b"", 0, flags))[0].code == b""
    assert find_scripts("F", b"\x11" * 60) == []


@pytest.mark.parametrize("loose", [False, True])
def test_scan(tmp_path, loose, capsys):
    head, rest = make_package({"Run": make_function(CODE, 60), "Sign": make_function(b"", 0)})
    files = {"Hero.uasset": head, "Hero.uexp": rest, "Bad.uasset": b"nothing here"}
    if loose:
        for k, v in files.items():
            (tmp_path / k).write_bytes(v)
    else:
        make_pak(tmp_path / "x.pak", files, 11, True)
    r = ue4scan.scan([str(tmp_path)])
    t = r["total"]
    assert (t["packages"], t["read"], t["blueprints"], t["functions"], t["with_code"], t["code"], t["loaded"]) == (2, 1, 1, 2, 1, len(CODE), 60)
    assert r["own_functions"] == {"MyGame.Hero.Fight": 1} and r["own_classes"] == {"MyGame.Hero": 1}
    assert r["kinds"] == {"BlueprintGeneratedClass": [1, len(head) + len(rest)]} and r["problems"] == {"not a package": 1}
    ue4scan.show(r, 5)
    assert "MyGame.Hero.Fight" in capsys.readouterr().out


def test_one_file(tmp_path):
    """Up to 4.15 the objects are in the .uasset itself."""
    head, rest = make_package({"Run": make_function(CODE, 60)})
    (tmp_path / "Hero.uasset").write_bytes(head + rest)
    r = ue4scan.scan([str(tmp_path)])
    assert (r["total"]["code"], r["problems"]) == (len(CODE), {})
