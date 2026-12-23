import os
import struct
import sys
import zipfile

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from creator import build, image  # noqa: E402

IP = bytes(32768)


def read_iso(data, base):
    """path -> content, by the long names, as the engine and KallistiOS look them up"""
    at = lambda lba, n: data[(lba - base) * 2048:(lba - base) * 2048 + n]
    pvd = data[16 * 2048:17 * 2048]
    assert pvd[:6] == b"\1CD001"
    out = {}

    def walk(lba, size, prefix):
        block = at(lba, size)
        for start in range(0, size, 2048):
            p = start
            while p < start + 2048 and block[p]:
                r = block[p:p + block[p]]
                p += block[p]
                if r[33:33 + r[32]] in (b"\0", b"\1"):
                    continue
                e = r[33 + r[32] + (r[32] % 2 == 0):]
                while e[:2] != b"NM":
                    e = e[e[2]:]
                name = prefix + e[5:e[2]].decode()
                child, n = struct.unpack_from("<I", r, 2)[0], struct.unpack_from("<I", r, 10)[0]
                assert struct.unpack_from(">I", r, 6)[0] == child
                walk(child, n, name + "/") if r[25] & 2 else out.__setitem__(name, (child, at(child, n)))
    walk(struct.unpack_from("<I", pvd, 158)[0], struct.unpack_from("<I", pvd, 166)[0], "")
    return out


def files(n=150):
    f = {f"demo/maps/a_long_file_name_{i}.dcb": bytes((i % 256,)) * (i * 37) for i in range(n)}
    return {**f, "demo/same1.proc": b"p" * 5000, "demo/same2.proc": b"p" * 5000, "demo/empty": b""}


def test_gdi_contents_and_index(tmp_path):
    want = {"1ST_READ.BIN": b"boot" * 999, **files()}
    gdi = image.write_gdi(str(tmp_path / "g"), files(), b"boot" * 999, IP)
    data = (tmp_path / "g" / "track03.iso").read_bytes()
    got = read_iso(data, 45000)
    index = got.pop(image.INDEX)[1]
    assert {k: v[1] for k, v in got.items()} == want
    assert got["demo/same1.proc"][0] == got["demo/same2.proc"][0]      # stored once
    n = struct.unpack_from("<I", index, 4)[0]
    table = {e[0]: e[1:] for e in struct.iter_unpack("<III", index[8:])}
    assert n == len(table) == len(want) + 1
    for k, (lba, content) in got.items():
        assert table[image.path_hash(k)] == (lba, len(content))
    assert open(gdi).read().splitlines()[3] == "3 45000 4 2048 track03.iso 0"


def test_cdi_holds_the_same_files(tmp_path):
    boot = bytes(range(256)) * 300 + b"rest"
    path = image.write_cdi(str(tmp_path / "a.cdi"), files(20), boot, IP)
    raw = open(path, "rb").read()
    size, = struct.unpack("<I", raw[-4:])
    head = raw[-size:]
    assert head[0] == 2 and struct.unpack_from("<I", head, len(head) - 8)[0] == 0x80000006
    start = 452 * 2352 + 150 * 2336
    body = raw[start:len(raw) - size]
    assert len(body) % 2336 == 0
    data = b"".join(body[i + 8:i + 2056] for i in range(0, len(body), 2336))
    got = read_iso(data, 11702)
    assert got["demo/maps/a_long_file_name_7.dcb"][1] == bytes((7,)) * 259
    assert got["1ST_READ.BIN"][1] != boot and sorted(got["1ST_READ.BIN"][1]) == sorted(boot)


def test_scramble_known_order():
    # values of KallistiOS' utils/scramble
    assert image.scramble(b"short") == b"short"
    data = b"".join(bytes((i,)) * 32 for i in range(8))
    assert [image.scramble(data)[i * 32] for i in range(8)] == EXPECTED


EXPECTED = [0, 5, 3, 7, 4, 1, 6, 2]


def test_find_game(tmp_path):
    with pytest.raises(build.DataError):
        build.find_game(str(tmp_path))
    for name in ("Doom 3/d3xp", "Doom 3/base"):
        d = tmp_path / name
        d.mkdir(parents=True)
        with zipfile.ZipFile(d / "pak000.pk4", "w") as z:
            for m in ("mc_underground", "mars_city1", "zz_test", "mp/d3dm1"):
                z.writestr(f"maps/game/{m}.proc", "x")
                z.writestr(f"maps/game/{m}.map", "x")
    game = build.find_game(str(tmp_path))
    assert os.path.basename(game) == "base"
    assert build.list_maps(game) == ["maps/game/mars_city1", "maps/game/mc_underground", "maps/game/zz_test"]


def test_split_into_discs(tmp_path):
    names = [f"maps/game/m{i}" for i in range(4)]
    for n in names:
        for end in (".dcw", "_seg0.map"):
            p = tmp_path / "base" / (n + end)
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(n.encode() * 20000)
    discs = build._split(str(tmp_path), "base", names, 0, 300, b"b", IP)
    assert len(discs) == 2
    assert "base/maps/game/m0_seg0.map" in discs[0] and "base/maps/game/m0.dcw" not in discs[1]
    assert sum(f"base/{n}.dcw" in d for d in discs for n in names) == 4
    assert discs[1]["base/dcworld/start.txt"].startswith(b"game/m")


def test_selftest():
    if not os.path.exists(os.path.join(build.RESOURCES, "1ST_READ.BIN")):
        pytest.skip("resources not built")
    from creator import selftest
    selftest.run()


def test_every_text_is_translated():
    import ast
    from creator import lang
    folder = os.path.dirname(os.path.abspath(lang.__file__))
    used = set()
    for path in [os.path.join(folder, f) for f in ("build.py", "gui.py")] + [os.path.join(folder, "..", "gdicreator.py")]:
        with open(path, encoding="utf-8") as f:
            tree = ast.parse(f.read())
        for node in ast.walk(tree):
            if isinstance(node, ast.Constant) and isinstance(node.value, str):
                used.add(node.value)
                assert not set(node.value) & set("äöüßÄÖÜ"), node.value
            if isinstance(node, ast.Call) and getattr(node.func, "id", "") == "tr" \
                    and isinstance(node.args[0], ast.Constant):
                assert node.args[0].value in lang.GERMAN, node.args[0].value
    assert set(lang.GERMAN) <= used, set(lang.GERMAN) - used
    for en, de in lang.GERMAN.items():
        assert en.count("{}") == de.count("{}")


def test_language_of_messages(tmp_path):
    from creator import lang
    try:
        for code, word in (("de", "keine Spieldaten"), ("en", "no game data")):
            lang.use(code)
            with pytest.raises(build.DataError, match=word):
                build.find_game(str(tmp_path))
        assert lang.converter_line("83 animierte Modelle: 2.3 MB, größtes 0.1 MB") \
            == "83 animated models: 2.3 MB, largest 0.1 MB"
    finally:
        lang.use("en")


def test_the_dark_mod_missions(tmp_path):
    """archives of the game and of one mission as one file system, the mission wins"""
    from d3dc.vfs import PAKS, GameVFS
    game = tmp_path / "darkmod"
    for name, content in (("tdm_base01.pk4", {"a.txt": "game", "b.txt": "game"}),
                          ("fms/saintlucia/s.pk4", {"a.txt": "other"}),
                          ("fms/training_mission/t.pk4", {"a.txt": "mission"})):
        (game / name).parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(game / name, "w") as z:
            for k, v in content.items():
                z.writestr(k, v)
    (game / "fms" / "empty").mkdir()
    found = build.find_game(str(tmp_path))
    assert found == str(game) and build.is_tdm(found)
    assert build.list_maps(found) == ["fms/training_mission", "fms/saintlucia"]
    # missions that the player adds
    def mission(name, maps, info=""):
        with zipfile.ZipFile(tmp_path / name, "w") as z:
            z.writestr("darkmod.txt", info)
            z.writestr("startingmap.txt", "second\r\n")
            for m in maps:
                z.writestr(f"maps/{m}.proc", "")
                z.writestr(f"maps/{m}.map", "")
        return str(tmp_path / name)
    new = mission("My Heist_0123456789abcdef.pk4", ["first", "second"], "Required TDM Version: v2.05")
    assert build.mission_name(new) == "my_heist" and build.check_mission(new) == "v2.05"
    assert build.check_mission(mission("old.pk4", ["a"], "Required TDM Version: 2.00")) == ""
    assert build._mission_maps([new]) == ["maps/second", "maps/first"]
    assert build.list_maps(found, [new]) == ["fms/training_mission", "fms/saintlucia", "fms/my_heist"]
    (tmp_path / "text.pk4").write_text("no archive")
    for bad in (mission("nomap.pk4", []), str(tmp_path / "text.pk4")):
        with pytest.raises(build.DataError):
            build.check_mission(bad)
    source = tmp_path / "source"
    source.mkdir()
    (source / PAKS).write_text("\n".join([str(game / "tdm_base01.pk4"), *build._missions(found)["training_mission"]]))
    vfs = GameVFS(str(source))
    assert (vfs.read("a.txt"), vfs.read("b.txt"), vfs.flavour) == (b"mission", b"game", "tdm")
    assert not vfs.exists(PAKS)
    vfs.close()
