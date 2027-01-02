import os
import struct
import sys
import zipfile

import numpy as np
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


class GdData:
    """the data tracks from sector 45000 on as one row of 2048 byte sectors, seen from the given sector"""

    def __init__(self, folder, start=45000):
        self.start, self.tracks = start, []
        for line in open(os.path.join(folder, "disc.gdi")).read().splitlines()[3:]:
            _, lba, kind, size, name, _ = line.split()
            if kind == "4":
                self.tracks.append((int(lba), np.memmap(os.path.join(folder, name), np.uint8, "r").reshape(-1, int(size))))

    def sector(self, lba):
        first, track = max((t for t in self.tracks if t[0] <= lba), key=lambda t: t[0])
        return track[lba - first]

    def __getitem__(self, s):
        a = self.start + s.start // 2048
        whole = b"".join(self.sector(n).tobytes() if len(self.sector(n)) == 2048
                         else self.sector(n)[16:2064].tobytes() for n in range(a, self.start + (s.stop + 2047) // 2048))
        return whole[s.start % 2048:][:s.stop - s.start]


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
    from creator import catalog, lang
    folder = os.path.dirname(os.path.abspath(lang.__file__))
    used = set()
    for path in [os.path.join(folder, f) for f in ("build.py", "image.py", "gui.py", "catalog.py", "demo.py", "tdm.py", "browser.py", "qrx.py", "games.py", "playstation.py", "sam.py", "cromag.py", "descent3.py", "et.py", "rtcw.py", "quake2.py", "avp.py", "purereality.py", "crazytaxi3.py", "sonicheroes.py", "kingpin.py", "renegade.py", "mohaa.py", "spearhead.py", "jedi.py", "jk2.py", "ja.py", "redline.py", "saturn.py", "neogeo.py", "cd32.py", "nintendont.py", "pcecd.py", "megadrive.py", "jaguar.py", "threedo.py", "sodium.py", "racer.py", "speeddreams.py")] + [os.path.join(folder, "..", "gdicreator.py")]:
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
    texts = [t for _, *names in catalog.GROUPS for t in names]
    for e in catalog.ENTRIES:
        texts += [e.short, e.text, *filter(None, (e.own, e.lists))]
    assert set(texts) <= set(lang.GERMAN)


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
    def mission(name, maps, info="", first=("startingmap.txt", "second\r\n"), without_cm=()):
        with zipfile.ZipFile(tmp_path / name, "w") as z:
            z.writestr("darkmod.txt", info)
            z.writestr(*first)
            for m in maps:
                for kind in ("proc", "map", *(() if m in without_cm else ("cm",))):
                    z.writestr(f"maps/{m}.{kind}", "")
        return str(tmp_path / name)
    new = mission("My Heist_0123456789abcdef.pk4", ["first", "second"], "Required TDM Version: v2.05")
    assert build.mission_name(new) == "my_heist" and build.check_mission(new) == "v2.05"
    assert build.check_mission(mission("old.pk4", ["a"], "Required TDM Version: 2.00")) == ""
    assert build._mission_maps([new]) == ["maps/second", "maps/first"]
    assert build.list_maps(found, [new]) == ["fms/training_mission", "fms/saintlucia", "fms/my_heist"]
    # newer missions name their maps in another file; a map without collision can't be played
    newer = mission("newer.pk4", ["one", "two", "zero"], first=("tdm_mapsequence.txt", "// x\nMission 1: two\nMission 2: one"))
    assert build._mission_maps([newer]) == ["maps/two", "maps/one", "maps/zero"]
    assert build._mission_maps([mission("half.pk4", ["second", "third"], without_cm=["second"])]) == ["maps/third"]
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


@pytest.fixture
def demo_server(tmp_path, monkeypatch):
    """a small installer like that of the demo, on servers that behave differently"""
    import hashlib
    import http.server
    import io
    import tarfile
    import threading
    from creator import demo
    packed = io.BytesIO()
    with tarfile.open(fileobj=packed, mode="w:gz") as tar:
        for name, content in (("License.txt", b"Terms \xa9\r\n"), ("../evil", b"x"), ("demo/demo00.pk4", os.urandom(300000)),
                              ("setup.sh", b"exit 1")):
            info = tarfile.TarInfo(name)
            info.size = len(content)
            tar.addfile(info, io.BytesIO(content))
    script = b"#!/bin/sh\nexit 1\n"
    whole = script + packed.getvalue()
    asked = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            start = int((self.headers["Range"] or "bytes=0-")[6:-1])
            asked.append((self.path, start))
            if self.path == "/gone":
                return self.send_error(503)
            body = whole[start:]
            self.send_response(206 if start else 200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write({"/short": body[:1000], "/wrong": bytes(len(body))}.get(self.path, body))

        def log_message(self, *args):
            pass
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    monkeypatch.setenv("no_proxy", "127.0.0.1")
    monkeypatch.setattr(demo, "SIZE", len(whole))
    monkeypatch.setattr(demo, "ARCHIVE", len(script))
    monkeypatch.setattr(demo, "SHA256", hashlib.sha256(whole).hexdigest())
    monkeypatch.setattr(demo, "BLOCK", 512)

    def sources(*names):
        monkeypatch.setattr(demo, "SOURCES", [f"http://127.0.0.1:{server.server_port}/{n}" for n in names])
    yield demo, sources, asked
    server.shutdown()


def test_demo_goes_on_at_the_next_server(tmp_path, demo_server):
    demo, sources, asked = demo_server
    sources("gone", "short", "good")
    seen = []
    data = demo.fetch(str(tmp_path / "d"), lambda text: seen.append(text) or True, line=lambda s: None)
    assert asked == [("/gone", 0), ("/short", 0), ("/good", 1000)]
    assert seen == ["Terms ©\n"]
    assert sorted(os.listdir(data)) == ["License.txt", "demo00.pk4"] and os.listdir(tmp_path / "d") == ["demo"]
    assert build.find_game(str(tmp_path / "d")) == data and os.listdir(tmp_path) == ["d"]
    assert demo.fetch(str(tmp_path / "d"), None) == data and len(asked) == 3       # there already


def test_demo_with_wrong_content_is_refused(tmp_path, demo_server):
    demo, sources, _ = demo_server
    sources("wrong")
    with pytest.raises(build.DataError):
        demo.fetch(str(tmp_path), lambda text: True, line=lambda s: None)
    assert os.listdir(tmp_path / "demo") == [] and os.listdir(tmp_path) == ["demo"]


def test_demo_needs_the_licence_and_can_be_cancelled(tmp_path, demo_server):
    demo, sources, asked = demo_server
    sources("good")
    with pytest.raises(build.Cancelled):
        demo.fetch(str(tmp_path), lambda text: True, line=lambda s: None, cancelled=lambda: len(asked) > 0)
    with pytest.raises(build.Cancelled):
        demo.fetch(str(tmp_path), lambda text: False, line=lambda s: None)
    assert os.listdir(tmp_path / "demo") == []


@pytest.mark.parametrize("marker", ["binary.conf", "Addon.conf"])
def test_marker_in_an_archive_does_not_hide_the_game(tmp_path, marker):
    """game00.pk4 of the full version holds binary.conf: the engine ignores an archive with it, and all archives become one"""
    from d3dc import lean, wasmtool
    from d3dc.vfs import GameVFS
    game, work = tmp_path / "base", tmp_path / "work"
    (work / "base").mkdir(parents=True)
    game.mkdir()
    with zipfile.ZipFile(game / "pak000.pk4", "w") as z:
        z.writestr("default.cfg", "// nothing\n")
    with zipfile.ZipFile(game / "game00.pk4", "w") as z:
        z.writestr(marker, "0\n")
        z.writestr("gamex86.dll", b"MZ")
    pack = work / "base" / "pak000.pk4"

    def log():
        return wasmtool.run(os.path.join(build.RESOURCES, "doomscript.wasm"), ["doom3", "+set", "fs_basepath", "/game", "+quit"], {"/game": str(work)})[1]
    build._slim_pack(GameVFS(str(game)), str(tmp_path / "overlay"), str(pack))
    assert zipfile.ZipFile(pack).namelist() == ["default.cfg"]
    assert "Loaded pk4" in log() and "Couldn't load default.cfg" not in log()
    with zipfile.ZipFile(pack, "a") as z:           # and that is what happened with it
        z.writestr(marker, "0\n")
    assert "Couldn't load default.cfg" in log()
    assert not lean.wanted(marker) and not lean.wanted(marker, True)


def test_full_version_without_the_patch_is_refused(tmp_path):
    from creator import lang
    lang.use("en")
    game = tmp_path / "base"
    game.mkdir()
    with zipfile.ZipFile(game / "pak000.pk4", "w") as z:
        z.writestr("script/weapon_base.script", "boolean WEAPON_ATTACK;")
        for ext in ("proc", "map", "cm"):
            z.writestr("maps/game/admin." + ext, "x")
    with pytest.raises(build.DataError, match="patch 1.3.1"):
        build.build(str(game), str(tmp_path / "out"))
    with zipfile.ZipFile(game / "pak005.pk4", "w") as z:       # the patch
        z.writestr("script/weapon_base.script", "boolean WEAPON_NETFIRING;")
    with pytest.raises(Exception) as e:                        # goes on, and finds the map to be none
        build.build(str(game), str(tmp_path / "out"))
    assert "1.3.1" not in str(e.value)


def test_script_functions_that_do_not_compile_are_left_out(tmp_path, monkeypatch):
    from creator import lang
    from d3dc import wasmtool
    runs = []

    def run(program, args, folders, env):
        runs.append(env["DC_LEAVE_OUT"])
        for bad in ("one", "two::init"):
            if bad not in env["DC_LEAVE_OUT"].split(","):
                return 1, f'DC_LEAVE_OUT {bad}: Unknown value "newer"\nError'
        with open(os.path.join(folders["/out"], "scripts.dcbin"), "wb") as f:
            f.write(b"compiled")
        return 0, ""
    monkeypatch.setattr(wasmtool, "run", run)
    lang.use("en")
    said = []
    build._compile_scripts(str(tmp_path), "base", str(tmp_path / "o"), said.append, True)
    assert runs == ["", "one", "one,two::init"]
    assert said[0] == 'Warning: The script function one is left out: Unknown value "newer"' and len(said) == 2
    assert (tmp_path / "o/script/tdm_main.script.dcbin").read_bytes() == b"compiled"
    monkeypatch.setattr(wasmtool, "run", lambda *a: (1, "Error: something else"))
    with pytest.raises(build.DataError):
        build._compile_scripts(str(tmp_path), "base", str(tmp_path / "o"), said.append, True)


def test_log_of_a_failed_build(tmp_path, monkeypatch):
    game, out = tmp_path / "game", tmp_path / "out"
    game.mkdir()
    out.mkdir()
    (game / "pak000.pk4").write_bytes(b"12345")

    def broken(source, target, line, **more):
        line("first step")
        raise SyntaxError("odd model")
    monkeypatch.setattr(build, "_build", broken)
    with pytest.raises(SyntaxError):
        build.build(str(game), str(out), line=lambda s: None)
    text = (out / build.LOG).read_text(encoding="utf-8")
    assert "pak000.pk4  5" in text and "first step" in text and "SyntaxError: odd model" in text and "in broken" in text


@pytest.fixture
def tdm_server(tmp_path, monkeypatch):
    """a release of two files on servers of which the first lacks one"""
    import hashlib
    import http.server
    import io
    import threading
    from creator import tdm
    packed = io.BytesIO()
    with zipfile.ZipFile(packed, "w") as z:
        z.writestr("LICENSE.txt", "Terms\r\n")
        z.writestr("TheDarkMod.exe", "x")
    content = {"tdm_shared_stuff.zip": packed.getvalue(), "tdm_base01.pk4": os.urandom(3000), "fms/a/a.pk4": os.urandom(5000)}
    asked = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            server, name = self.path[1:].split(tdm.RELEASE)
            asked.append((server, name))
            if server == "one" and name == "fms/a/a.pk4":
                return self.send_error(404)
            self.send_response(200)
            self.end_headers()
            self.wfile.write(content[name])

        def log_message(self, *args):
            pass
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    monkeypatch.setenv("no_proxy", "127.0.0.1")
    entry = lambda n: (hashlib.sha256(content[n]).hexdigest(), len(content[n]), n)
    monkeypatch.setattr(tdm, "SERVERS", [f"http://127.0.0.1:{server.server_port}/{n}" for n in ("one", "two")])
    monkeypatch.setattr(tdm, "SHARED", entry("tdm_shared_stuff.zip"))
    monkeypatch.setattr(tdm, "FILES", "\n".join("%s %d %s" % entry(n) for n in ("tdm_base01.pk4", "fms/a/a.pk4")))
    yield tdm, content, asked
    server.shutdown()


def test_dark_mod_download(tmp_path, tdm_server):
    tdm, content, asked = tdm_server
    folder, seen, parts = str(tmp_path / "t"), [], []
    with pytest.raises(build.Cancelled):
        tdm.fetch(folder, lambda text: False, line=lambda s: None)
    assert not os.path.exists(os.path.join(folder, "tdm_base01.pk4"))
    assert tdm.fetch(folder, lambda text: seen.append(text) or True, lambda p, t: parts.append(p), lambda s: None) == folder
    assert seen == ["Terms\n"] and parts == sorted(parts) and parts[-1] == 1
    assert asked[-2:] == [("one", "fms/a/a.pk4"), ("two", "fms/a/a.pk4")]
    assert open(os.path.join(folder, "fms", "a", "a.pk4"), "rb").read() == content["fms/a/a.pk4"]
    assert sorted(os.listdir(folder)) == ["LICENSE.txt", "fms", "tdm_base01.pk4"]
    assert build.is_tdm(build.find_game(folder)) and build._missions(folder)["a"]
    before = len(asked)
    assert tdm.fetch(folder, None, line=lambda s: None) == folder and len(asked) == before


def test_dark_mod_with_wrong_content_is_refused(tmp_path, tdm_server):
    tdm, content, _ = tdm_server
    content["tdm_base01.pk4"] = bytes(3000)
    with pytest.raises(build.DataError, match="Dark Mod"):
        tdm.fetch(str(tmp_path), lambda text: True, line=lambda s: None)
    assert not os.path.exists(tmp_path / "tdm_base01.pk4")


def test_dark_mod_list_is_complete():
    from creator import tdm
    files = tdm._files()
    assert len(files) == 62 and len({n for _, _, n in files}) == 62 and all(len(h) == 64 for h, _, _ in files)
    assert all(n.endswith(".pk4") and ".." not in n for _, _, n in files)


def test_spec_names_resources():
    """what lies directly in resources is named one by one in the spec, else the packages lack it"""
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    with open(os.path.join(here, "gdicreator.spec"), encoding="utf-8") as f:
        spec = f.read()
    top = os.path.join(here, "resources")
    assert [f for f in os.listdir(top) if os.path.isfile(os.path.join(top, f)) and f'"{f}"' not in spec] == []
