"""Checks a finished program without game data: gdicreator --selftest"""

import os
import tempfile
from concurrent.futures import ProcessPoolExecutor


def _texture(path):
    import numpy as np
    from d3dc import pvr
    img = np.zeros((64, 64, 4)) + 255.0
    img[:32, :, 0] = 20
    return pvr.encode(img, path, "diffuse", pvr.TexturePolicy())["bytes"]


def _serious_sam(folder):
    """a game of one level, one sound and one piece of music, all made here"""
    import zipfile
    from d3dc import sounds
    from . import games, sam
    os.mkdir(folder)
    with zipfile.ZipFile(os.path.join(folder, "1_00c.gro"), "w") as z:
        z.writestr("Classes/Player.ecl", b"")
        z.writestr("Levels/Test.wld", b"Sounds\\\\Test.wav")
        z.writestr("Sounds/Test.wav", sounds.test_wave())
        z.writestr("Music/Test.mp3", sounds.test_wave())     # the decoder looks at the content
    assert games.detect(folder) == (sam, folder)
    problems = []
    made = sam.build(folder, folder + "-disc", line=problems.append)
    assert len(made) == 2 and not problems, (made, problems)


def _wolfenstein(folder):
    """an archive without levels: the converter starts and finds its parts"""
    import zipfile
    from . import rtcw
    os.mkdir(folder)
    with zipfile.ZipFile(os.path.join(folder, "pak0.pk3"), "w") as z:
        z.writestr("maps/test.txt", b"x")
    assert len(rtcw.build(folder, folder + "-disc")) == 2


def quake_pak(folder, files):
    """pak0.pak of Quake II with these files"""
    import struct
    os.makedirs(folder)
    entries, body = b"", b""
    for name, content in files.items():
        entries += struct.pack("<56s2i", name.encode(), 12 + len(body), len(content))
        body += content
    with open(os.path.join(folder, "pak0.pak"), "wb") as f:
        f.write(struct.pack("<4s2i", b"PACK", 12 + len(body), len(entries)) + body + entries)


def quake_files():
    """a picture, a sound and a text, all made here"""
    import io
    from PIL import Image
    from d3dc import sounds
    out = io.BytesIO()
    picture = Image.new("P", (16, 16), 3)
    picture.putpalette([i // 3 for i in range(768)])
    picture.save(out, "PCX")
    return {"pics/colormap.pcx": out.getvalue(), "pics/test.pcx": out.getvalue(), "sound/test.wav": sounds.test_wave(),
            "default.cfg": b"// nothing\n"}


def _quake(folder, game):
    quake_pak(folder, quake_files())
    problems = []
    assert len(game.build(folder, folder + "-disc", line=problems.append)) == 3 and not problems, problems


def _jedi(folder):
    """an archive without figures: the converter starts and finds its parts"""
    import zipfile
    from d3dc import sounds
    from . import jk2
    os.mkdir(folder)
    with zipfile.ZipFile(os.path.join(folder, "assets0.pk3"), "w") as z:
        z.writestr("sound/test.wav", sounds.test_wave())
        z.writestr("music/test.mp3", sounds.test_wave())
    problems = []
    assert len(jk2.build(folder, folder + "-disc", line=problems.append)) == 2 and not problems, problems


def _cromag(folder):
    """a model, a sound, a picture and a piece of ground, all made here"""
    from PIL import Image
    from . import cromag
    data = cromag.example()
    for name, content in data.items():
        path = os.path.join(folder, "Data", *name.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        if isinstance(content, Image.Image):
            content.save(path)
        else:
            with open(path, "wb") as f:
                f.write(content)
    assert len(cromag.build(folder, folder + "-disc")) == 2


def _enemy_territory(folder):
    """an archive whose level is none: the converter starts, finds its parts and says so"""
    import zipfile
    from . import et
    os.mkdir(folder)
    with zipfile.ZipFile(os.path.join(folder, "pak0.pk3"), "w") as z:
        z.writestr("maps/fueldump.bsp", b"x")
    said = []
    assert len(et.build(folder, folder + "-disc", line=said.append)) == 2 and len(said) == 1, said


def run():
    from . import avp, browser, build, catalog, cd32, crazytaxi3, descent3, dullsville, gamecube, image, ja, jaguar, jk2, kingpin, megadrive, mohaa, neogeo, nintendont, purereality, pcecd, qrx, quake2, racer, redline, renegade, rtcw, saturn, sodium, sonicheroes, spaltzeit, spearhead, speeddreams, stuntrally, threedo, torcs
    from d3dc import convert, sounds, wasmtool
    assert convert.cmd_engine and convert.cmd_render        # not the module of another game
    os.environ["PVRTEX_WASM"] = os.path.join(build.RESOURCES, "pvrtex.wasm")
    os.environ["ADPCM_WASM"] = os.path.join(build.RESOURCES, "adpcm.wasm")
    full, image.COMPACT = image.COMPACT, True       # 1.2 GB for each image is too much for the disk of a build machine
    with tempfile.TemporaryDirectory() as tmp:
        with ProcessPoolExecutor(max_workers=2) as ex:
            sizes = list(ex.map(_texture, [os.path.join(tmp, f"{i}.dt") for i in range(4)]))
        assert min(sizes) > 100 and len(set(sizes)) == 1, sizes
        rate, samples, _, data = sounds.encode([sounds.test_wave()])[0]
        assert (rate, samples, len(data)) == (22050, 11025, 5513), (rate, samples, len(data))
        # without game data the engine has to stop with a message of its own
        os.mkdir(os.path.join(tmp, "game"))
        for part in ("", "tdm"):
            code, log = wasmtool.run(os.path.join(build.RESOURCES, part, "doomscript.wasm"),
                                     ["doom3", "+set", "fs_basepath", "/game", "+set", "fs_savepath", "/game", "+quit"],
                                     {"/game": os.path.join(tmp, "game")})
            assert code == 1 and "default.cfg" in log, (part, code, log[-500:])
        boot, ip = build._boot(True)
        boot, ip = build._boot(False)
        assert len(browser.build(os.path.join(tmp, "browser"))) == 2
        assert len(qrx.build(os.path.join(tmp, "qrx"))) == 2
        assert all(descent3._read(name) for name in ("1ST_READ.BIN", "IP.BIN", *descent3.OVERLAYS))
        assert all(rtcw._read(name) for name in ("1ST_READ.BIN", "IP.BIN"))
        assert all(renegade._read(name) for name in ("1ST_READ.BIN", "IP.BIN"))
        assert all(game._read(name) for game in (jk2, ja) for name in ("1ST_READ.BIN", "IP.BIN"))
        from jkdata import installer as jedi_installer
        assert jedi_installer
        assert all(avp._read(name) for name in ("MARINE.BIN", "ALIEN.BIN", "PREDATOR.BIN", "IP.BIN", "LICENCE.TXT"))
        from avpdata import convert as avp_convert
        assert avp_convert.convert
        assert all(crazytaxi3._read(name) for name in ("1ST_READ.BIN", "IP.BIN", "NOTICE.TXT", "HINWEIS.TXT"))
        from ctdata import convert as ct_convert       # with all its parts, and miniaudio for the music
        assert ct_convert.convert and ct_convert.sound.adpcm([0, 1000, 0, -1000])
        assert all(sonicheroes._read(name) for name in ("1ST_READ.BIN", "IP.BIN", "NOTICE.TXT", "HINWEIS.TXT"))
        from shdata import archive as sh_archive, convert as sh_convert        # with all its parts
        assert sh_archive.Files and sh_convert.convert and sh_convert.bank.tex
        assert all(purereality._read(name) for name in ("1ST_READ.BIN", "IP.BIN", "NOTICE.TXT", "HINWEIS.TXT", *purereality.MUSIC))
        import numpy as np
        import alltag                                  # with the language of its world
        assert purereality._choose().make and len(alltag.pack(alltag.build(np.zeros((60, 60), "<i2"), (-1500, -1500), 50, (0, 0, 0), scene=True))) > 9000
        assert all(racer._read(name) for name in ("1ST_READ.BIN", "IP.BIN", "LICENSE"))
        from racerdata import convert as racer_convert, disc as racer_disc
        assert racer_convert.track and racer_disc.build
        assert all(speeddreams._read(name) for name in ("1ST_READ.BIN", "IP.BIN", "LICENCE.TXT"))
        from sddata import convert as sd_convert
        assert len(sd_convert.maps()) == 14 and sd_convert.letters() and sd_convert.base.encode
        from rendata import convert         # with all its parts
        assert len(convert.FILES) == 7
        assert all(game._read(name) for game in (mohaa, spearhead) for name in ("1ST_READ.BIN", "IP.BIN"))
        from mohdata import installer, make         # with all its parts
        assert installer and os.path.getsize(make.NAMES) > 1000
        assert all(os.path.getsize(make.names_of(level)) > 1000 for level, _, _ in make.SPEARHEAD)
        assert len(dullsville.build("", os.path.join(tmp, "own"))) == len(spaltzeit.build("", os.path.join(tmp, "own"))) == 2
        assert len(stuntrally.build("", os.path.join(tmp, "own"))) == 2
        assert len(torcs.build("", os.path.join(tmp, "torcs"))) == 2
        assert len(redline.build("", os.path.join(tmp, "redline"))) == 2
        assert len(cd32.build("", os.path.join(tmp, "cd32"))) == 2 and cd32.system()
        assert len(saturn.build("", os.path.join(tmp, "saturn"))) == 2
        with open(os.path.join(tmp, "test.z64"), "wb") as f:
            f.write(b"\x80\x37\x12\x40" + bytes(8188))
        with open(os.path.join(tmp, "test.dol"), "wb") as f:
            f.write(b"".join(n.to_bytes(4, "big") for n in [256] + [0] * 17 + [0x80003100] + [0] * 17 + [4096] + [0] * 19 + [0x80003100] + [0] * 7) + bytes(4096))
        assert len(gamecube.build(os.path.join(tmp, "test.dol"), os.path.join(tmp, "gamecube"))) == 2
        assert len(nintendont.build(os.path.join(tmp, "test.z64"), os.path.join(tmp, "nintendont"))) == 2
        assert len(neogeo.build("", os.path.join(tmp, "neogeo"))) == 2
        with open(os.path.join(tmp, "test.neo"), "wb") as f:        # its graphics go through neotiles.wasm
            f.write((b"NEO\1" + (131072).to_bytes(4, "little") * 3 + bytes(8) + (262144).to_bytes(4, "little")).ljust(4096, b"\0")
                    + bytes(256) + b"EN-OEG" + bytes(131072 * 3 - 262) + bytes(range(256)) * 1024)
        assert len(neogeo.build(os.path.join(tmp, "test.neo"), os.path.join(tmp, "neogeo"))) == 2
        with open(os.path.join(tmp, "test.pce"), "wb") as f:
            f.write(bytes(8192))
        assert len(pcecd.build("", os.path.join(tmp, "pcecd"))) == len(pcecd.build(os.path.join(tmp, "test.pce"), os.path.join(tmp, "pcecd"))) == 2
        with open(os.path.join(tmp, "test.md"), "wb") as f:
            f.write((bytes(256) + b"SEGA MEGA DRIVE ").ljust(8192, b"\0"))
        assert len(megadrive.build(os.path.join(tmp, "test.md"), os.path.join(tmp, "megadrive"))) == 2
        with open(os.path.join(tmp, "test.j64"), "wb") as f:
            f.write(bytes(0x400) + b"\4\4\4\4\0\x80\x20\0" + bytes(0x2000))
        assert len(jaguar.build(os.path.join(tmp, "test.j64"), os.path.join(tmp, "jaguar"))) == 2
        with open(os.path.join(tmp, "test.iso"), "wb") as f:
            f.write(threedo.LABEL + bytes(4 * 2048 - 6))
        assert len(threedo.build(os.path.join(tmp, "test.iso"), os.path.join(tmp, "threedo"))) == 2
        assert len(sodium.build("", os.path.join(tmp, "sodium"))) == 2
        assert len(catalog.entries()) == len(catalog.ENTRIES)
        from PIL import Image
        for e in catalog.entries():
            if os.path.isfile(e.picture):
                Image.open(e.picture).load()
        _wolfenstein(os.path.join(tmp, "rtcw"))
        _quake(os.path.join(tmp, "quake2"), quake2)
        _quake(os.path.join(tmp, "kingpin"), kingpin)
        _jedi(os.path.join(tmp, "jk2"))
        _enemy_territory(os.path.join(tmp, "et"))
        _serious_sam(os.path.join(tmp, "sam"))
        _cromag(os.path.join(tmp, "cromag"))
        image.write_cdi(os.path.join(tmp, "a.cdi"), {"demo/a.txt": b"x"}, boot, ip)
        image.COMPACT = full                        # one as the players get it
        image.write_gdi(os.path.join(tmp, "g"), {"demo/a.txt": b"x"}, boot, ip)
    print("selftest ok")
